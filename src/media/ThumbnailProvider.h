#pragma once

#include <QCache>
#include <QImage>
#include <QMutex>
#include <QQuickAsyncImageProvider>
#include <QThreadPool>
#include <atomic>
#include <memory>

namespace winex {

class ThumbnailProvider : public QQuickAsyncImageProvider {
public:
    ThumbnailProvider();
    ~ThumbnailProvider() override;

    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &requestedSize) override;
    static QImage loadImageBestFrame(const QString &filePath, int targetSize);
    static QImage extractAudioCoverArt(const QString &filePath, int targetSize);

    struct SharedState {
        QMutex cacheMutex;
        QCache<QString, QImage> memCache{512};
        std::atomic<bool> shuttingDown{false};
    };

private:
    QThreadPool m_pool;
    std::shared_ptr<SharedState> m_state;
    QString m_diskCacheDir;
};

} // namespace winex
