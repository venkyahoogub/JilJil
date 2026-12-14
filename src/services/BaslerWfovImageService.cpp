#include "BaslerWfovImageService.h"

#include "interfaces/IBaslerImageService.h"

#include <QImage>

#include <utility>

namespace imaging {

BaslerWfovImageService::BaslerWfovImageService(
    std::shared_ptr<BaslerImageService> baslerImageService,
    QObject* parent)
    : IImageService(parent),
      m_baslerImageService(std::move(baslerImageService))
{
    if (!m_baslerImageService)
        return;

    QObject::connect(
        m_baslerImageService.get(),
        &::IBaslerImageService::imageReady,
        this,
        &BaslerWfovImageService::onBaslerImageReady);
}

void BaslerWfovImageService::configure(const QJsonObject&)
{
}

void BaslerWfovImageService::startVideo()
{
}

void BaslerWfovImageService::stopVideo()
{
}

void BaslerWfovImageService::startWideVideo()
{
}

void BaslerWfovImageService::stopWideVideo()
{
}

void BaslerWfovImageService::setWideMeasurementActive(bool active)
{
    m_wideMeasurementActive = active;
}

void BaslerWfovImageService::setWideExposure(double exposureUs, double gain)
{
    Q_UNUSED(gain);

    if (m_baslerImageService)
        m_baslerImageService->setExposure(exposureUs);
}

void BaslerWfovImageService::updateImages(
    const QPixmap& left,
    const QPixmap& right,
    const QPixmap& wide)
{
    m_leftImage = left;
    m_rightImage = right;
    m_wideImage = wide;

    emit imagesReady(left, right);

    if (!wide.isNull()) {
        emit wideFramePixmapReady(wide);
        emit wideFrameReady(
            wide.toImage().convertToFormat(QImage::Format_Grayscale8));
    }
}

void BaslerWfovImageService::clearNfovImages(const QPixmap& wide)
{
    m_wideImage = wide;
}

void BaslerWfovImageService::getImagePair(
    IImageService::Caller caller,
    int index)
{
    Q_UNUSED(caller);
    Q_UNUSED(index);
}

void BaslerWfovImageService::getWideImage(
    IImageService::Caller caller,
    int index)
{
    Q_UNUSED(caller);
    Q_UNUSED(index);

    if (m_wideImage.isNull())
        return;

    emit wideFramePixmapReady(m_wideImage);
    emit wideFrameReady(
        m_wideImage.toImage().convertToFormat(QImage::Format_Grayscale8));
}

void BaslerWfovImageService::onBaslerImageReady(const QPixmap& pixmap)
{
    if (pixmap.isNull())
        return;

    m_wideImage = pixmap;

    emit wideFramePixmapReady(pixmap);
    emit wideFrameReady(
        pixmap.toImage().convertToFormat(QImage::Format_Grayscale8));
}

} // namespace imaging