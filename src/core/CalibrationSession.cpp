#include "CalibrationSession.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <QRegularExpression>

namespace calibration {
namespace {

struct SessionState {
    QMutex mutex;
    QString id;
    QString device;
    QString root;
};

SessionState& state()
{
    static SessionState value;
    return value;
}

bool validDeviceNumber(const QString& value)
{
    static const QRegularExpression expression(QStringLiteral("^[A-Za-z0-9]+$"));
    return expression.match(value).hasMatch();
}

bool createNewSessionLocked(
    SessionState& current,
    const QString& deviceNumber,
    QString* errorMessage)
{
    const QString device = deviceNumber.trimmed();

    if (!validDeviceNumber(device)) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Enter a numeric device number.");
        }
        return false;
    }

    const QString timestamp =
        QDateTime::currentDateTime().toString(
            QStringLiteral("yyyyMMdd_HHmmss_zzz"));

    const QString id =
        timestamp + QStringLiteral("_") + device;

    const QString root =
        QDir(QStringLiteral("C:/calibration")).filePath(id);

    if (QFileInfo::exists(root)) {
        if (errorMessage) {
            *errorMessage =
                QStringLiteral("A session with this ID already exists. Try again.");
        }
        return false;
    }

    QDir calibrationRoot(QStringLiteral("C:/calibration"));
    if (!calibrationRoot.mkpath(id)) {
        if (errorMessage) {
            *errorMessage =
                QStringLiteral("Could not create session folder: %1").arg(root);
        }
        return false;
    }

    const QString apps =
        QDir(root).filePath(QStringLiteral("apps"));

    if (!QDir().mkpath(apps)) {
        if (errorMessage) {
            *errorMessage =
                QStringLiteral("Could not create session apps folder: %1").arg(apps);
        }
        return false;
    }

    current.id = id;
    current.device = device;
    current.root = root;

    if (errorMessage) {
        errorMessage->clear();
    }
    return true;
}

} // namespace

bool CalibrationSession::beginOrReuse(
    const QString& deviceNumber,
    QString* errorMessage)
{
    SessionState& current = state();
    QMutexLocker lock(&current.mutex);

    const QString device = deviceNumber.trimmed();

    if (!validDeviceNumber(device)) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Enter a numeric device number.");
        }
        return false;
    }

    if (!current.id.isEmpty()) {
        if (current.device == device) {
            if (errorMessage) {
                errorMessage->clear();
            }
            return true;
        }

        if (errorMessage) {
            *errorMessage = QStringLiteral(
                "A session for device %1 is already active. "
                "Use New Session to switch devices.")
                                .arg(current.device);
        }
        return false;
    }

    return createNewSessionLocked(current, device, errorMessage);
}

bool CalibrationSession::startNew(
    const QString& deviceNumber,
    QString* errorMessage)
{
    SessionState& current = state();
    QMutexLocker lock(&current.mutex);
    return createNewSessionLocked(current, deviceNumber, errorMessage);
}

bool CalibrationSession::isActive()
{
    SessionState& current = state();
    QMutexLocker lock(&current.mutex);
    return !current.id.isEmpty();
}

QString CalibrationSession::sessionId()
{
    SessionState& current = state();
    QMutexLocker lock(&current.mutex);
    return current.id;
}

QString CalibrationSession::deviceNumber()
{
    SessionState& current = state();
    QMutexLocker lock(&current.mutex);
    return current.device;
}

QString CalibrationSession::sessionRoot()
{
    SessionState& current = state();
    QMutexLocker lock(&current.mutex);
    return current.root;
}

QString CalibrationSession::appsRoot()
{
    SessionState& current = state();
    QMutexLocker lock(&current.mutex);

    if (current.root.isEmpty()) {
        return {};
    }

    return QDir(current.root).filePath(QStringLiteral("apps"));
}

QString CalibrationSession::outputDirectory(const QString& stepFolder)
{
    static const QRegularExpression safeFolder(
        QStringLiteral("^[A-Za-z0-9_-]+$"));

    if (!safeFolder.match(stepFolder).hasMatch()) {
        return {};
    }

    SessionState& current = state();
    QMutexLocker lock(&current.mutex);

    if (current.root.isEmpty()) {
        return {};
    }

    const QString path =
        QDir(current.root)
            .filePath(QStringLiteral("apps/") + stepFolder);

    if (!QDir().mkpath(path)) {
        return {};
    }

    return QDir(path).absolutePath();
}

std::filesystem::path CalibrationSession::scopedOutputDirectory(
    const std::filesystem::path& configuredPath)
{
    const QString folder =
        QString::fromStdString(configuredPath.filename().string());

    const QString path = outputDirectory(folder);
    if (path.isEmpty()) {
        return {};
    }

    return std::filesystem::path(path.toStdString());
}

} // namespace calibration