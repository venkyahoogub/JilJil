#pragma once

#include "interfaces/IImageService.h"
#include "services/BaslerImageService.h"

#include <memory>

namespace imaging {

class BaslerWfovImageService final : public IImageService
{
    Q_OBJECT

public:
    explicit BaslerWfovImageService(
        std::shared_ptr<BaslerImageService> baslerImageService,
        QObject* parent = nullptr);

    void configure(const QJsonObject& settings) override;

    void startVideo() override;
    void stopVideo() override;

    void startWideVideo() override;
    void stopWideVideo() override;

    void setWideMeasurementActive(bool active) override;
    void setWideExposure(double exposureUs, double gain = 0.0) override;

    void updateImages(
        const QPixmap& left,
        const QPixmap& right,
        const QPixmap& wide) override;

    void clearNfovImages(const QPixmap& wide) override;

    void getImagePair(
        IImageService::Caller caller = IImageService::Caller::Unknown,
        int index = 0) override;

    void getWideImage(
        IImageService::Caller caller = IImageService::Caller::Unknown,
        int index = 0) override;

private slots:
    void onBaslerImageReady(const QPixmap& pixmap);

private:
    std::shared_ptr<BaslerImageService> m_baslerImageService;
    bool m_wideMeasurementActive{false};
};

} // namespace imaging