#include "WfovContrastProcessor.h"

#include "interfaces/IImageService.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QTextStream>
#include <QtDebug>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <vector>

#include <opencv2/imgproc.hpp>
#include "../core/CalibrationSession.h"
#include "../core/SessionOutputMirror.h"

namespace {

constexpr int kChartThreshold = 80;

constexpr int kRoiOffsetX = -8;
constexpr int kRoiOffsetY = 41;
constexpr int kRoiWidth = 28;
constexpr int kRoiHeight = 14;

double averageValues(const std::deque<double>& values)
{
    if (values.empty())
        return 0.0;

    double sum = 0.0;
    for (double value : values)
        sum += value;

    return sum / static_cast<double>(values.size());
}

QJsonArray valuesToJson(const std::deque<double>& values)
{
    QJsonArray result;
    for (double value : values)
        result.append(value);

    return result;
}

QJsonObject rectToJson(const QRect& rect)
{
    QJsonObject result;
    result.insert(QStringLiteral("x"), rect.x());
    result.insert(QStringLiteral("y"), rect.y());
    result.insert(QStringLiteral("width"), rect.width());
    result.insert(QStringLiteral("height"), rect.height());
    return result;
}

double percentileU8(const cv::Mat& roi, double percentile)
{
    if (roi.empty() || roi.type() != CV_8UC1)
        return 0.0;

    std::vector<uchar> values;
    values.reserve(static_cast<std::size_t>(roi.total()));

    for (int row = 0; row < roi.rows; ++row) {
        const uchar* pixels = roi.ptr<uchar>(row);

        for (int column = 0; column < roi.cols; ++column) {
            if (pixels[column] != 0)
                values.push_back(pixels[column]);
        }
    }

    if (values.empty())
        return 0.0;

    percentile = std::clamp(percentile, 0.0, 100.0);

    const std::size_t index =
        static_cast<std::size_t>(
            std::round(
                (percentile / 100.0) *
                static_cast<double>(values.size() - 1)));

    std::nth_element(
        values.begin(),
        values.begin() + index,
        values.end());

    return static_cast<double>(values[index]);
}

bool writeTextFile(const QString& path, const QString& contents)
{
    QSaveFile file(path);

    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        qWarning() << "[WfovContrastProcessor] Cannot open output file:"
                   << path << file.errorString();
        return false;
    }

    const QByteArray bytes = contents.toUtf8();

    if (file.write(bytes) != bytes.size()) {
        qWarning() << "[WfovContrastProcessor] Failed writing output file:"
                   << path << file.errorString();
        file.cancelWriting();
        return false;
    }

    if (!file.commit()) {
        qWarning() << "[WfovContrastProcessor] Failed committing output file:"
                   << path << file.errorString();
        return false;
    }

    return true;
}

} // namespace

WfovContrastProcessor::WfovContrastProcessor(
    std::shared_ptr<imaging::IImageService> imageService,
    QObject* parent)
    : QObject(parent),
      m_imageService(std::move(imageService))
{
    qDebug() << "[WfovContrastProcessor] Constructing";
    qDebug() << "[WfovContrastProcessor] Image service valid:"
             << (m_imageService != nullptr);

    if (!m_imageService)
        return;

    const bool connected = QObject::connect(
        m_imageService.get(),
        &imaging::IImageService::wideFrameReady,
        this,
        &WfovContrastProcessor::onWideFrameReady);

    qDebug() << "[WfovContrastProcessor] wideFrameReady connected:"
             << connected;
}

int WfovContrastProcessor::requiredFrameCount() const
{
    return kRequiredFrameCount;
}

int WfovContrastProcessor::validFrameCount() const
{
    return m_validFrameCount;
}

bool WfovContrastProcessor::measuring() const
{
    return m_measuring;
}

bool WfovContrastProcessor::measurementReady() const
{
    return m_measurementReady;
}

bool WfovContrastProcessor::saved() const
{
    return m_saved;
}

QString WfovContrastProcessor::statusText() const
{
    return m_statusText;
}

double WfovContrastProcessor::leftGlobalContrastPercent() const
{
    return m_leftGlobalContrastPercent;
}

double WfovContrastProcessor::rightGlobalContrastPercent() const
{
    return m_rightGlobalContrastPercent;
}

double WfovContrastProcessor::globalContrastPercent() const
{
    return m_globalContrastPercent;
}

double WfovContrastProcessor::leftLinearContrastPercent() const
{
    return m_leftLinearContrastPercent;
}

double WfovContrastProcessor::rightLinearContrastPercent() const
{
    return m_rightLinearContrastPercent;
}

double WfovContrastProcessor::linearContrastPercent() const
{
    return m_linearContrastPercent;
}

void WfovContrastProcessor::setOutputDirectory(
    const QString& outputDirectory)
{
    m_outputDirectory = QDir::cleanPath(outputDirectory.trimmed());

    qInfo() << "[WfovContrastProcessor] Output directory set to:"
            << m_outputDirectory;
}

void WfovContrastProcessor::startMeasurement()
{
    qDebug() << "[WfovContrastProcessor] Starting measurement";

    m_leftGlobalHistory.clear();
    m_rightGlobalHistory.clear();
    m_leftLinearHistory.clear();
    m_rightLinearHistory.clear();

    m_validFrameCount = 0;
    m_processingFrame = false;

    clearResults();

    setSaved(false);
    setMeasurementReady(false);
    setMeasuring(true);

    setStatus(
        QStringLiteral("Collecting frame 0/%1")
            .arg(kRequiredFrameCount));

    emit validFrameCountChanged();

    if (m_imageService) {
        m_imageService->stopWideVideo();
        m_imageService->setWideExposure(5000.0);
        m_imageService->startWideVideo();
        m_imageService->setWideMeasurementActive(true);
    }
}

void WfovContrastProcessor::resetMeasurement()
{
    qDebug() << "[WfovContrastProcessor] Resetting measurement";

    if (m_imageService)
        m_imageService->setWideMeasurementActive(false);

    m_leftGlobalHistory.clear();
    m_rightGlobalHistory.clear();
    m_leftLinearHistory.clear();
    m_rightLinearHistory.clear();

    m_validFrameCount = 0;
    m_processingFrame = false;

    clearResults();

    setMeasuring(false);
    setMeasurementReady(false);
    setSaved(false);
    setStatus(QStringLiteral("Waiting for live contrast preview"));

    emit validFrameCountChanged();
}

void WfovContrastProcessor::confirmAndSave()
{
    qDebug() << "[WfovContrastProcessor] Confirm and save";

    if (!m_measurementReady) {
        setStatus(QStringLiteral("Complete a measurement before saving"));
        return;
    }

    if (saveMeasurement()) {
        setSaved(true);
        setStatus(QStringLiteral("Measurement saved"));
    } else {
        setSaved(false);
        setStatus(QStringLiteral("Failed to save measurement"));
    }
}

void WfovContrastProcessor::onWideFrameReady(const QImage& image)
{
    if (image.isNull() || m_processingFrame)
        return;

    // Keep the completed 50-frame result visible until the user resets
    // or starts a new measurement.
    if (!m_measuring && m_measurementReady)
        return;

    // Avoid spending time processing every camera frame.
    if (m_lastFrameProcessTimer.isValid() &&
        m_lastFrameProcessTimer.elapsed() < 75) {
        return;
    }

    m_processingFrame = true;
    m_lastFrameProcessTimer.restart();

    // Record whether this frame belongs to the deliberate 50-frame
    // measurement. A queued live-preview frame must not count toward
    // a measurement that starts while that frame is waiting to process.
    const bool measurementFrame = m_measuring;
    const QImage frameCopy = image.copy();

    QTimer::singleShot(0, this, [this, frameCopy, measurementFrame]() {
        FrameResult result;

        if (!processFrame(frameCopy, result)) {
            m_processingFrame = false;

            if (measurementFrame && m_measuring) {
                setStatus(
                    QStringLiteral(
                        "Target not found - adjust camera or chart"));
            } else if (!m_measuring && !m_measurementReady) {
                setStatus(
                    QStringLiteral(
                        "Live preview: target not found - adjust camera or chart"));
            }

            return;
        }

        // A live preview uses the latest valid frame. It does not add
        // samples to the saved measurement history.
        if (!measurementFrame || !m_measuring) {
            if (m_measuring || m_measurementReady) {
                m_processingFrame = false;
                return;
            }

            m_lastFrameResult = result;

            m_leftGlobalContrastPercent =
                result.leftGlobal * 100.0;
            m_rightGlobalContrastPercent =
                result.rightGlobal * 100.0;
            m_globalContrastPercent =
                result.globalAverage * 100.0;

            m_leftLinearContrastPercent =
                result.leftLinear * 100.0;
            m_rightLinearContrastPercent =
                result.rightLinear * 100.0;
            m_linearContrastPercent =
                result.linearAverage * 100.0;

            emit resultsChanged();

            m_processingFrame = false;
            setStatus(
                QStringLiteral(
                    "Live contrast preview - press Calculate Contrast "
                    "to measure 50 frames"));
            return;
        }

        m_lastFrameResult = result;

        m_leftGlobalHistory.push_back(result.leftGlobal);
        m_rightGlobalHistory.push_back(result.rightGlobal);
        m_leftLinearHistory.push_back(result.leftLinear);
        m_rightLinearHistory.push_back(result.rightLinear);

        while (m_leftGlobalHistory.size() > kRequiredFrameCount)
            m_leftGlobalHistory.pop_front();

        while (m_rightGlobalHistory.size() > kRequiredFrameCount)
            m_rightGlobalHistory.pop_front();

        while (m_leftLinearHistory.size() > kRequiredFrameCount)
            m_leftLinearHistory.pop_front();

        while (m_rightLinearHistory.size() > kRequiredFrameCount)
            m_rightLinearHistory.pop_front();

        ++m_validFrameCount;

        m_leftGlobalContrastPercent =
            averageValues(m_leftGlobalHistory) * 100.0;
        m_rightGlobalContrastPercent =
            averageValues(m_rightGlobalHistory) * 100.0;
        m_globalContrastPercent =
            (m_leftGlobalContrastPercent +
             m_rightGlobalContrastPercent) / 2.0;

        m_leftLinearContrastPercent =
            averageValues(m_leftLinearHistory) * 100.0;
        m_rightLinearContrastPercent =
            averageValues(m_rightLinearHistory) * 100.0;
        m_linearContrastPercent =
            (m_leftLinearContrastPercent +
             m_rightLinearContrastPercent) / 2.0;

        emit validFrameCountChanged();
        emit resultsChanged();

        m_processingFrame = false;

        if (m_validFrameCount >= kRequiredFrameCount) {
            if (m_imageService)
                m_imageService->setWideMeasurementActive(false);

            setMeasuring(false);
            setMeasurementReady(true);
            setStatus(QStringLiteral("Measurement complete"));

            qDebug()
                << "[WfovContrastProcessor] Measurement complete"
                << "linear contrast:" << m_linearContrastPercent;
        } else {
            setStatus(
                QStringLiteral("Collecting frame %1/%2")
                    .arg(m_validFrameCount)
                    .arg(kRequiredFrameCount));
        }
    });
}

bool WfovContrastProcessor::processFrame(
    const QImage& image,
    FrameResult& result) const
{
    const cv::Mat gray = imageToGrayMat(image);

    if (gray.empty()) {
        qWarning()
            << "[WfovContrastProcessor] Gray image conversion failed";
        return false;
    }

    QRect chartRect;
    if (!findChartRect(gray, chartRect)) {
        qWarning() << "[WfovContrastProcessor] Chart not found";
        return false;
    }

    QRect squareRect;
    if (!findDarkSquare(gray, chartRect, squareRect)) {
        qWarning() << "[WfovContrastProcessor] Dark square not found";
        return false;
    }

    QRect roiRect;
    if (!findMeasurementRoi(gray, squareRect, roiRect)) {
        qWarning() << "[WfovContrastProcessor] Measurement ROI not found";
        return false;
    }

    const cv::Rect fullRoi(
        roiRect.x(),
        roiRect.y(),
        roiRect.width(),
        roiRect.height());

    if (fullRoi.x < 0 ||
        fullRoi.y < 0 ||
        fullRoi.x + fullRoi.width > gray.cols ||
        fullRoi.y + fullRoi.height > gray.rows) {
        qWarning() << "[WfovContrastProcessor] Measurement ROI out of bounds";
        return false;
    }

    const cv::Mat roi = gray(fullRoi);

    const int leftWidth = roiRect.width() / 2;
    const int rightWidth = roiRect.width() - leftWidth;

    if (leftWidth <= 0 || rightWidth <= 0)
        return false;

    const cv::Mat roiLeft =
        roi(cv::Rect(0, 0, leftWidth, roiRect.height()));

    const cv::Mat roiRight =
        roi(cv::Rect(leftWidth, 0, rightWidth, roiRect.height()));

    cv::Mat croppedLeft;
    cv::Mat croppedRight;
    QRect leftLocalRect;
    QRect rightLocalRect;

    if (!shrinkwrapCrop(roiLeft, croppedLeft, leftLocalRect)) {
        qWarning() << "[WfovContrastProcessor] Left ROI crop failed";
        return false;
    }

    if (!shrinkwrapCrop(roiRight, croppedRight, rightLocalRect)) {
        qWarning() << "[WfovContrastProcessor] Right ROI crop failed";
        return false;
    }

    result.leftGlobal = globalContrastPercentile(croppedLeft);
    result.rightGlobal = globalContrastPercentile(croppedRight);
    result.globalAverage =
        (result.leftGlobal + result.rightGlobal) / 2.0;

    result.leftLinear =
        averageLinearMichelsonContrast(croppedLeft, false);
    result.rightLinear =
        averageLinearMichelsonContrast(croppedRight, true);
    result.linearAverage =
        (result.leftLinear + result.rightLinear) / 2.0;

    result.chartRect = chartRect;
    result.squareRect = squareRect;

    result.leftRoiRect =
        QRect(
            roiRect.x() + leftLocalRect.x(),
            roiRect.y() + leftLocalRect.y(),
            leftLocalRect.width(),
            leftLocalRect.height());

    result.rightRoiRect =
        QRect(
            roiRect.x() + leftWidth + rightLocalRect.x(),
            roiRect.y() + rightLocalRect.y(),
            rightLocalRect.width(),
            rightLocalRect.height());

    result.rawImage = image.copy();
    result.leftRoiImage = matToGrayImage(croppedLeft);
    result.rightRoiImage = matToGrayImage(croppedRight);

    return !result.rawImage.isNull() &&
           !result.leftRoiImage.isNull() &&
           !result.rightRoiImage.isNull();
}

bool WfovContrastProcessor::findChartRect(
    const cv::Mat& gray,
    QRect& chartRect) const
{
    if (gray.empty() || gray.channels() != 1)
        return false;

    cv::Mat binary;

    cv::threshold(
        gray,
        binary,
        kChartThreshold,
        255,
        cv::THRESH_BINARY);

    const cv::Mat kernel =
        cv::getStructuringElement(
            cv::MORPH_RECT,
            cv::Size(9, 9));

    cv::morphologyEx(
        binary,
        binary,
        cv::MORPH_CLOSE,
        kernel);

    cv::morphologyEx(
        binary,
        binary,
        cv::MORPH_OPEN,
        kernel);

    std::vector<std::vector<cv::Point>> contours;

    cv::findContours(
        binary,
        contours,
        cv::RETR_EXTERNAL,
        cv::CHAIN_APPROX_SIMPLE);

    if (contours.empty())
        return false;

    const auto largest =
        std::max_element(
            contours.begin(),
            contours.end(),
            [](const auto& lhs, const auto& rhs) {
                return cv::contourArea(lhs) < cv::contourArea(rhs);
            });

    const double area = cv::contourArea(*largest);
    const double imageArea =
        static_cast<double>(gray.cols) *
        static_cast<double>(gray.rows);

    if (area <= 0.01 * imageArea)
        return false;

    const cv::Rect rect = cv::boundingRect(*largest);

    chartRect = QRect(
        rect.x,
        rect.y,
        rect.width,
        rect.height);

    return !chartRect.isEmpty();
}

bool WfovContrastProcessor::findDarkSquare(
    const cv::Mat& gray,
    const QRect& chartRect,
    QRect& squareRect) const
{
    if (gray.empty() || chartRect.isEmpty())
        return false;

    const cv::Rect chart(
        chartRect.x(),
        chartRect.y(),
        chartRect.width(),
        chartRect.height());

    if (chart.x < 0 ||
        chart.y < 0 ||
        chart.x + chart.width > gray.cols ||
        chart.y + chart.height > gray.rows) {
        return false;
    }

    cv::Mat binary;

    cv::threshold(
        gray(chart).clone(),
        binary,
        0,
        255,
        cv::THRESH_BINARY_INV | cv::THRESH_OTSU);

    const cv::Mat kernel =
        cv::getStructuringElement(
            cv::MORPH_RECT,
            cv::Size(3, 3));

    cv::morphologyEx(
        binary,
        binary,
        cv::MORPH_CLOSE,
        kernel);

    cv::morphologyEx(
        binary,
        binary,
        cv::MORPH_OPEN,
        kernel);

    std::vector<std::vector<cv::Point>> contours;

    cv::findContours(
        binary,
        contours,
        cv::RETR_EXTERNAL,
        cv::CHAIN_APPROX_SIMPLE);

    const int reference =
        std::min(chartRect.width(), chartRect.height());

    const double minimumSize = reference * 0.05;
    const double maximumSize = reference * 0.30;

    double bestScore = 0.0;
    QRect bestRect;

    for (const auto& contour : contours) {
        const double area = cv::contourArea(contour);

        if (area < 50.0)
            continue;

        const cv::Rect rect = cv::boundingRect(contour);

        if (!(rect.width > minimumSize &&
              rect.width < maximumSize &&
              rect.height > minimumSize &&
              rect.height < maximumSize)) {
            continue;
        }

        const double aspect =
            static_cast<double>(rect.width) /
            std::max(1.0, static_cast<double>(rect.height));

        if (!(aspect > 0.7 && aspect < 1.4))
            continue;

        const double score =
            area * (1.0 - std::abs(1.0 - aspect));

        if (score > bestScore) {
            bestScore = score;

            bestRect = QRect(
                chartRect.x() + rect.x,
                chartRect.y() + rect.y,
                rect.width,
                rect.height);
        }
    }

    if (bestRect.isEmpty())
        return false;

    squareRect = bestRect;
    return true;
}

bool WfovContrastProcessor::findMeasurementRoi(
    const cv::Mat& gray,
    const QRect& squareRect,
    QRect& roiRect) const
{
    if (gray.empty() || squareRect.isEmpty())
        return false;

    if (gray.cols < kRoiWidth || gray.rows < kRoiHeight)
        return false;

    const int requestedX = squareRect.x() + kRoiOffsetX;
    const int requestedY =
        squareRect.y() + squareRect.height() + kRoiOffsetY;

    if (squareRect.width() > gray.cols * 0.7 ||
        squareRect.height() > gray.rows * 0.7) {
        return false;
    }

    const int x =
        std::clamp(requestedX, 0, gray.cols - kRoiWidth);

    const int y =
        std::clamp(requestedY, 0, gray.rows - kRoiHeight);

    roiRect = QRect(x, y, kRoiWidth, kRoiHeight);
    return !roiRect.isEmpty();
}

bool WfovContrastProcessor::shrinkwrapCrop(
    const cv::Mat& roi,
    cv::Mat& cropped,
    QRect& localRect) const
{
    if (roi.empty())
        return false;

    cv::Mat binary;

    cv::threshold(
        roi,
        binary,
        0,
        175,
        cv::THRESH_BINARY_INV | cv::THRESH_OTSU);

    std::vector<std::vector<cv::Point>> contours;

    cv::findContours(
        binary,
        contours,
        cv::RETR_EXTERNAL,
        cv::CHAIN_APPROX_SIMPLE);

    int minX = roi.cols;
    int minY = roi.rows;
    int maxX = 0;
    int maxY = 0;
    bool found = false;

    for (const auto& contour : contours) {
        if (cv::contourArea(contour) < 2.0)
            continue;

        const cv::Rect rect = cv::boundingRect(contour);

        minX = std::min(minX, rect.x);
        minY = std::min(minY, rect.y);
        maxX = std::max(maxX, rect.x + rect.width);
        maxY = std::max(maxY, rect.y + rect.height);
        found = true;
    }

    if (!found || minX >= maxX || minY >= maxY)
        return false;

    const cv::Rect cropRect(
        minX,
        minY,
        maxX - minX,
        maxY - minY);

    cropped = roi(cropRect).clone();

    localRect = QRect(
        minX,
        minY,
        cropRect.width,
        cropRect.height);

    return !cropped.empty();
}

double WfovContrastProcessor::michelsonContrast(
    const cv::Mat& roi) const
{
    if (roi.empty())
        return 0.0;

    double minimum = 0.0;
    double maximum = 0.0;

    cv::minMaxLoc(roi, &minimum, &maximum);

    const double denominator =
        std::max(maximum + minimum, 1.0e-9);

    return (maximum - minimum) / denominator;
}

double WfovContrastProcessor::globalContrastPercentile(
    const cv::Mat& roi) const
{
    if (roi.empty() || roi.type() != CV_8UC1)
        return 0.0;

    const double low = percentileU8(roi, 1.0);
    const double high = percentileU8(roi, 99.0);

    if (high <= 0.0)
        return 0.0;

    return std::clamp((high - low) / high, 0.0, 1.0);
}

double WfovContrastProcessor::averageLinearMichelsonContrast(
    const cv::Mat& roi,
    bool horizontal) const
{
    if (roi.empty())
        return 0.0;

    std::vector<double> values;

    if (horizontal) {
        for (int row = 0; row < roi.rows; ++row)
            values.push_back(michelsonContrast(roi.row(row)));
    } else {
        for (int column = 0; column < roi.cols; ++column)
            values.push_back(michelsonContrast(roi.col(column)));
    }

    if (values.size() <= 2)
        return 0.0;

    double sum = 0.0;

    for (std::size_t index = 1;
         index + 1 < values.size();
         ++index) {
        sum += values[index];
    }

    return sum / static_cast<double>(values.size() - 2);
}

cv::Mat WfovContrastProcessor::imageToGrayMat(
    const QImage& image) const
{
    if (image.isNull())
        return {};

    const QImage gray =
        image.convertToFormat(QImage::Format_Grayscale8);

    return cv::Mat(
        gray.height(),
        gray.width(),
        CV_8UC1,
        const_cast<uchar*>(gray.bits()),
        gray.bytesPerLine()).clone();
}

QImage WfovContrastProcessor::matToGrayImage(
    const cv::Mat& mat) const
{
    if (mat.empty() || mat.type() != CV_8UC1)
        return {};

    QImage image(
        mat.data,
        mat.cols,
        mat.rows,
        static_cast<int>(mat.step),
        QImage::Format_Grayscale8);

    return image.copy();
}

void WfovContrastProcessor::clearResults()
{
    m_leftGlobalContrastPercent = 0.0;
    m_rightGlobalContrastPercent = 0.0;
    m_globalContrastPercent = 0.0;

    m_leftLinearContrastPercent = 0.0;
    m_rightLinearContrastPercent = 0.0;
    m_linearContrastPercent = 0.0;

    m_lastFrameResult = FrameResult{};

    emit resultsChanged();
}

void WfovContrastProcessor::setStatus(const QString& status)
{
    if (m_statusText == status)
        return;

    m_statusText = status;
    emit statusTextChanged();
}

void WfovContrastProcessor::setMeasuring(bool value)
{
    if (m_measuring == value)
        return;

    m_measuring = value;
    emit measuringChanged();
}

void WfovContrastProcessor::setMeasurementReady(bool value)
{
    if (m_measurementReady == value)
        return;

    m_measurementReady = value;
    emit measurementReadyChanged();
}

void WfovContrastProcessor::setSaved(bool value)
{
    if (m_saved == value)
        return;

    m_saved = value;
    emit savedChanged();
}

bool WfovContrastProcessor::saveMeasurement() const
{
    if (m_lastFrameResult.rawImage.isNull() ||
        m_lastFrameResult.leftRoiImage.isNull() ||
        m_lastFrameResult.rightRoiImage.isNull()) {
        qWarning()
            << "[WfovContrastProcessor] Cannot save: measurement images "
               "are missing";
        return false;
    }

    const QString date =
    QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd"));

    const QString timestamp =
        QDateTime::currentDateTime().toString(QStringLiteral("HH_mm_ss"));

    const QString sessionOutputDirectory =
    calibration::CalibrationSession::outputDirectory(
        QStringLiteral("wfovContrastAnalysis"));

    if (sessionOutputDirectory.isEmpty()) {
        return false;
    }

    QDir baseDirectory(sessionOutputDirectory);

    if (!baseDirectory.mkpath(QStringLiteral("."))) {
        return false;
    }

    QDir folder;

    if (!folder.mkpath(m_outputDirectory)) {
        qWarning()
            << "[WfovContrastProcessor] Cannot create output directory:"
            << m_outputDirectory;
        return false;
    }

    folder.setPath(m_outputDirectory);

    const QDateTime now = QDateTime::currentDateTime();

    const QString rawName =
        QStringLiteral("Raw_%1.png").arg(timestamp);
    const QString leftName =
        QStringLiteral("Stripes_Left_%1.png").arg(timestamp);
    const QString rightName =
        QStringLiteral("Stripes_Right_%1.png").arg(timestamp);
    const QString jsonName =
        QStringLiteral("CaptureData_%1.json").arg(timestamp);
    const QString csvName =
        QStringLiteral("CaptureData_%1.csv").arg(timestamp);

    const QString rawPath = folder.filePath(rawName);
    const QString leftPath = folder.filePath(leftName);
    const QString rightPath = folder.filePath(rightName);

    if (!m_lastFrameResult.rawImage.save(rawPath, "PNG")) {
        qWarning() << "[WfovContrastProcessor] Failed saving:" << rawPath;
        return false;
    }

    if (!m_lastFrameResult.leftRoiImage.save(leftPath, "PNG")) {
        qWarning() << "[WfovContrastProcessor] Failed saving:" << leftPath;
        return false;
    }

    if (!m_lastFrameResult.rightRoiImage.save(rightPath, "PNG")) {
        qWarning() << "[WfovContrastProcessor] Failed saving:" << rightPath;
        return false;
    }

    QJsonObject root;

    root.insert(
        QStringLiteral("date"),
        now.date().toString(Qt::ISODate));

    root.insert(
        QStringLiteral("time"),
        now.time().toString(QStringLiteral("HH:mm:ss.zzz")));

    root.insert(
        QStringLiteral("unix_timestamp"),
        now.toSecsSinceEpoch());

    root.insert(
        QStringLiteral("valid_frame_count"),
        m_validFrameCount);

    root.insert(
        QStringLiteral("left_global_contrast_percent"),
        m_leftGlobalContrastPercent);

    root.insert(
        QStringLiteral("right_global_contrast_percent"),
        m_rightGlobalContrastPercent);

    root.insert(
        QStringLiteral("global_contrast_percent"),
        m_globalContrastPercent);

    root.insert(
        QStringLiteral("left_linear_contrast_percent"),
        m_leftLinearContrastPercent);

    root.insert(
        QStringLiteral("right_linear_contrast_percent"),
        m_rightLinearContrastPercent);

    root.insert(
        QStringLiteral("linear_contrast_percent"),
        m_linearContrastPercent);

    root.insert(
        QStringLiteral("left_global_history"),
        valuesToJson(m_leftGlobalHistory));

    root.insert(
        QStringLiteral("right_global_history"),
        valuesToJson(m_rightGlobalHistory));

    root.insert(
        QStringLiteral("left_linear_history"),
        valuesToJson(m_leftLinearHistory));

    root.insert(
        QStringLiteral("right_linear_history"),
        valuesToJson(m_rightLinearHistory));

    QJsonObject locations;

    locations.insert(
        QStringLiteral("chart"),
        rectToJson(m_lastFrameResult.chartRect));

    locations.insert(
        QStringLiteral("tracking_square"),
        rectToJson(m_lastFrameResult.squareRect));

    locations.insert(
        QStringLiteral("left_roi"),
        rectToJson(m_lastFrameResult.leftRoiRect));

    locations.insert(
        QStringLiteral("right_roi"),
        rectToJson(m_lastFrameResult.rightRoiRect));

    root.insert(QStringLiteral("locations"), locations);
    root.insert(QStringLiteral("raw_image"), rawName);
    root.insert(QStringLiteral("left_roi_image"), leftName);
    root.insert(QStringLiteral("right_roi_image"), rightName);

    const QString jsonPath = folder.filePath(jsonName);
    const QByteArray jsonBytes =
        QJsonDocument(root).toJson(QJsonDocument::Indented);

    QSaveFile jsonFile(jsonPath);

    if (!jsonFile.open(QIODevice::WriteOnly) ||
        jsonFile.write(jsonBytes) != jsonBytes.size() ||
        !jsonFile.commit()) {
        qWarning() << "[WfovContrastProcessor] Failed saving:"
                   << jsonPath << jsonFile.errorString();
        jsonFile.cancelWriting();
        return false;
    }

    QString csvContents;
    QTextStream csv(&csvContents);

    csv << "Metric,Value\n";
    csv << "Left Global Contrast (%),"
        << m_leftGlobalContrastPercent << "\n";
    csv << "Right Global Contrast (%),"
        << m_rightGlobalContrastPercent << "\n";
    csv << "Average Global Contrast (%),"
        << m_globalContrastPercent << "\n";
    csv << "Left Linear Contrast (%),"
        << m_leftLinearContrastPercent << "\n";
    csv << "Right Linear Contrast (%),"
        << m_rightLinearContrastPercent << "\n";
    csv << "Average Linear Contrast (%),"
        << m_linearContrastPercent << "\n";
    csv << "Valid Frames," << m_validFrameCount << "\n";

    if (!writeTextFile(folder.filePath(csvName), csvContents))
        return false;

    qInfo() << "[WfovContrastProcessor] Measurement saved to:"
            << m_outputDirectory;

    const QString datedFolderName =
    QFileInfo(folder.absolutePath()).fileName();

    if (!calibration::SessionOutputMirror::mirrorDirectory(
            folder.absolutePath(),
            datedFolderName)) {
        qWarning() << "[WFOV] Original output saved, but session mirror failed.";
    }

    return true;
}