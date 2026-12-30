#include "media/ThumbnailProvider.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QMutexLocker>
#include <QProcess>
#include <QRunnable>
#include <QSet>
#include <QStandardPaths>
#include <QUrl>
#include <QUrlQuery>
#include <QUuid>

namespace winex {

namespace {

bool isVideoExtension(const QString &ext) {
    static const QSet<QString> kVideos = {
        QStringLiteral("mp4"), QStringLiteral("mkv"), QStringLiteral("mov"),
        QStringLiteral("m4v"), QStringLiteral("webm"), QStringLiteral("avi"),
        QStringLiteral("wmv"), QStringLiteral("flv"), QStringLiteral("ts")
    };
    return kVideos.contains(ext);
}

bool isAudioExtension(const QString &ext) {
    static const QSet<QString> kAudio = {
        QStringLiteral("mp3"), QStringLiteral("flac"), QStringLiteral("opus"),
        QStringLiteral("ogg"), QStringLiteral("wav"), QStringLiteral("m4a"),
        QStringLiteral("aac"), QStringLiteral("wma")
    };
    return kAudio.contains(ext);
}

bool isMultiFrameIconExtension(const QString &ext) {
    return ext == QStringLiteral("ico") || ext == QStringLiteral("icns");
}

bool waitThumbProcess(QProcess &proc, int timeoutMs,
                      const std::atomic<bool> *shuttingDown,
                      const std::atomic<bool> *cancelled,
                      QByteArray *stdoutOut = nullptr) {
    int waited = 0;
    while (waited < timeoutMs) {
        if ((shuttingDown && shuttingDown->load(std::memory_order_relaxed)) ||
            (cancelled && cancelled->load(std::memory_order_relaxed))) {
            if (proc.state() != QProcess::NotRunning) {
                proc.kill();
                proc.waitForFinished(1000);
            }
            return false;
        }
        if (proc.waitForFinished(100)) {
            if (stdoutOut) stdoutOut->append(proc.readAllStandardOutput());
            (void)proc.readAllStandardError();
            return true;
        }
        if (stdoutOut) stdoutOut->append(proc.readAllStandardOutput());
        (void)proc.readAllStandardError();
        waited += 100;
    }
    if (proc.state() != QProcess::NotRunning) {
        proc.kill();
        proc.waitForFinished(1000);
    }
    return false;
}

QImage extractAudioCoverArtImpl(const QString &filePath, int targetSize,
                                const std::atomic<bool> *shuttingDown,
                                const std::atomic<bool> *cancelled,
                                bool *outDefinitiveNoCover) {
    if (outDefinitiveNoCover) *outDefinitiveNoCover = false;
    const QString ffmpegExe = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpegExe.isEmpty()) return QImage();

    const int clampedTarget = qBound(24, targetSize, 1024);
    QProcess proc;
    proc.start(ffmpegExe, {
        QStringLiteral("-nostdin"),
        QStringLiteral("-v"), QStringLiteral("error"),
        QStringLiteral("-i"), QFileInfo(filePath).absoluteFilePath(),
        QStringLiteral("-map"), QStringLiteral("0:v:0"),
        QStringLiteral("-frames:v"), QStringLiteral("1"),
        QStringLiteral("-vf"), QStringLiteral("scale='min(%1,iw)':'min(%1,ih)':force_original_aspect_ratio=decrease").arg(clampedTarget),
        QStringLiteral("-f"), QStringLiteral("image2pipe"),
        QStringLiteral("-vcodec"), QStringLiteral("png"),
        QStringLiteral("-")
    });
    QByteArray bytes;
    if (!waitThumbProcess(proc, 8000, shuttingDown, cancelled, &bytes)) {
        return QImage();
    }
    if (proc.exitStatus() != QProcess::NormalExit) {
        return QImage();
    }
    if (proc.exitCode() != 0 || bytes.isEmpty()) {
        // ffmpeg completed normally and reported no attached cover stream
        if (outDefinitiveNoCover) *outDefinitiveNoCover = true;
        return QImage();
    }
    QImage img;
    if (!img.loadFromData(bytes, "PNG") || img.isNull()) {
        if (outDefinitiveNoCover) *outDefinitiveNoCover = true;
        return QImage();
    }
    return img;
}

void saveImageAtomically(const QImage &img, const QString &diskPath) {
    const QString tmpOut = diskPath + QStringLiteral(".tmp.") + QUuid::createUuid().toString(QUuid::Id128) + QStringLiteral(".png");
    if (img.save(tmpOut, "PNG")) {
        if (!QFile::rename(tmpOut, diskPath)) {
            QFile::remove(tmpOut);
        }
    } else {
        QFile::remove(tmpOut);
    }
}

class ThumbnailResponse;

struct ResponseBridge {
    QMutex mutex;
    ThumbnailResponse *target = nullptr;
    std::atomic<bool> cancelled{false};
};

class ThumbnailResponse : public QQuickImageResponse {
public:
    explicit ThumbnailResponse(QImage img, QString err = QString())
        : m_image(std::move(img))
        , m_error(std::move(err)) {}

    explicit ThumbnailResponse(std::shared_ptr<ResponseBridge> bridge)
        : m_bridge(std::move(bridge)) {
        QMutexLocker lk(&m_bridge->mutex);
        m_bridge->target = this;
    }

    ~ThumbnailResponse() override {
        if (m_bridge) {
            m_bridge->cancelled.store(true, std::memory_order_relaxed);
            QMutexLocker lk(&m_bridge->mutex);
            m_bridge->target = nullptr;
        }
    }

    QQuickTextureFactory *textureFactory() const override {
        return m_image.isNull() ? nullptr : QQuickTextureFactory::textureFactoryForImage(m_image);
    }

    QString errorString() const override {
        return m_error;
    }

    void deliver(QImage img, QString err = QString()) {
        m_image = std::move(img);
        m_error = std::move(err);
        emit finished();
    }

    void cancel() override {
        if (m_bridge) {
            m_bridge->cancelled.store(true, std::memory_order_relaxed);
        }
    }

private:
    QImage m_image;
    QString m_error;
    std::shared_ptr<ResponseBridge> m_bridge;
};

void deliverToBridge(const std::shared_ptr<ResponseBridge> &bridge, QImage img, const QString &err) {
    if (!bridge) return;
    QMutexLocker lk(&bridge->mutex);
    if (!bridge->target) return;
    QMetaObject::invokeMethod(bridge->target, [bridge, img = std::move(img), err]() mutable {
        ThumbnailResponse *resp = nullptr;
        {
            QMutexLocker lk2(&bridge->mutex);
            resp = bridge->target;
        }
        if (resp) {
            resp->deliver(std::move(img), err);
        }
    }, Qt::QueuedConnection);
}

class ThumbnailTask : public QRunnable {
public:
    ThumbnailTask(std::shared_ptr<ResponseBridge> bridge,
                  QString filePath,
                  QString cacheKey,
                  QString diskPath,
                  int targetSize,
                  std::shared_ptr<ThumbnailProvider::SharedState> state)
        : m_bridge(std::move(bridge))
        , m_filePath(std::move(filePath))
        , m_cacheKey(std::move(cacheKey))
        , m_diskPath(std::move(diskPath))
        , m_targetSize(targetSize)
        , m_state(std::move(state)) {
        setAutoDelete(true);
    }

    void run() override {
        if (m_state->shuttingDown.load(std::memory_order_relaxed)) {
            return;
        }
        if (!m_bridge || m_bridge->cancelled.load(std::memory_order_relaxed)) {
            deliverToBridge(m_bridge, QImage(), QStringLiteral("cancelled"));
            return;
        }

        QImage img;
        QFileInfo diskInfo(m_diskPath);
        if (diskInfo.exists()) {
            if (diskInfo.size() > 0) {
                img.load(m_diskPath);
            } else {
                QFile::remove(m_diskPath);
            }
        }

        bool cacheNegative = false;
        if (img.isNull() && QFileInfo::exists(m_filePath)) {
            const QString ext = QFileInfo(m_filePath).suffix().toLower();
            if (isVideoExtension(ext)) {
                const QString tmpOut = m_diskPath + QStringLiteral(".tmp.") +
                                       QUuid::createUuid().toString(QUuid::Id128) + QStringLiteral(".png");
                QProcess proc;
                // -m prefers embedded cover art (matching Adam's Dolphin setup), fallback to frame
                proc.start(QStringLiteral("ffmpegthumbnailer"), {
                    QStringLiteral("-i"), QFileInfo(m_filePath).absoluteFilePath(),
                    QStringLiteral("-o"), tmpOut,
                    QStringLiteral("-s"), QString::number(m_targetSize),
                    QStringLiteral("-m")
                });
                const bool finished = waitThumbProcess(proc, 10000, &m_state->shuttingDown, &m_bridge->cancelled);
                if (finished && proc.exitStatus() == QProcess::NormalExit &&
                    proc.exitCode() == 0 && QFileInfo(tmpOut).size() > 0) {
                    if (img.load(tmpOut) && !img.isNull()) {
                        if (!QFile::rename(tmpOut, m_diskPath)) {
                            QFile::remove(tmpOut);
                        }
                    } else {
                        QFile::remove(tmpOut);
                    }
                } else {
                    QFile::remove(tmpOut);
                }
            } else if (isAudioExtension(ext)) {
                bool definitiveNoCover = false;
                img = extractAudioCoverArtImpl(m_filePath, m_targetSize,
                                               &m_state->shuttingDown, &m_bridge->cancelled,
                                               &definitiveNoCover);
                if (!img.isNull()) {
                    saveImageAtomically(img, m_diskPath);
                } else if (definitiveNoCover) {
                    cacheNegative = true;
                }
            } else {
                img = ThumbnailProvider::loadImageBestFrame(m_filePath, m_targetSize);
                if (!img.isNull()) {
                    saveImageAtomically(img, m_diskPath);
                }
            }
        }

        if (m_state->shuttingDown.load(std::memory_order_relaxed)) {
            return;
        }
        if (!img.isNull() || cacheNegative) {
            QMutexLocker lk(&m_state->cacheMutex);
            m_state->memCache.insert(m_cacheKey, new QImage(img), 1);
        }

        const QString err = img.isNull() ? QStringLiteral("thumbnail unavailable") : QString();
        deliverToBridge(m_bridge, std::move(img), err);
    }

private:
    std::shared_ptr<ResponseBridge> m_bridge;
    QString m_filePath;
    QString m_cacheKey;
    QString m_diskPath;
    int m_targetSize;
    std::shared_ptr<ThumbnailProvider::SharedState> m_state;
};

} // namespace

ThumbnailProvider::ThumbnailProvider()
    : m_state(std::make_shared<SharedState>()) {
    m_pool.setMaxThreadCount(qBound(2, QThread::idealThreadCount() / 2, 4));
    const QString cacheBase = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    m_diskCacheDir = cacheBase + QStringLiteral("/thumbs");
    QDir().mkpath(m_diskCacheDir);
}

ThumbnailProvider::~ThumbnailProvider() {
    m_state->shuttingDown.store(true, std::memory_order_relaxed);
    m_pool.clear();
    m_pool.waitForDone();
}

QImage ThumbnailProvider::loadImageBestFrame(const QString &filePath, int targetSize) {
    const int clampedTarget = qBound(16, targetSize, 1024);
    const QString ext = QFileInfo(filePath).suffix().toLower();

    QImageReader reader(filePath);
    reader.setAutoTransform(true);

    if (isMultiFrameIconExtension(ext)) {
        const int count = reader.imageCount();
        if (count > 1) {
            int bestIdx = -1;
            int bestDim = -1;
            bool bestMeetsTarget = false;

            for (int i = 0; i < count; ++i) {
                if (!reader.jumpToImage(i)) continue;
                const QSize sz = reader.size();
                if (!sz.isValid()) continue;
                const int dim = qMax(sz.width(), sz.height());
                const bool meets = (dim >= clampedTarget);

                if (bestIdx < 0) {
                    bestIdx = i;
                    bestDim = dim;
                    bestMeetsTarget = meets;
                } else if (meets && !bestMeetsTarget) {
                    bestIdx = i;
                    bestDim = dim;
                    bestMeetsTarget = true;
                } else if (meets && bestMeetsTarget) {
                    // Prefer smallest frame that still meets/exceeds targetSize (ties prefer later/higher-bpp entry)
                    if (dim <= bestDim) {
                        bestIdx = i;
                        bestDim = dim;
                    }
                } else if (!bestMeetsTarget) {
                    // All frames smaller than targetSize so far: pick largest available
                    if (dim >= bestDim) {
                        bestIdx = i;
                        bestDim = dim;
                    }
                }
            }

            if (bestIdx >= 0 && reader.jumpToImage(bestIdx)) {
                QImage img = reader.read();
                if (!img.isNull() && (img.width() > clampedTarget || img.height() > clampedTarget)) {
                    img = img.scaled(clampedTarget, clampedTarget, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                }
                return img;
            }
        }
    }

    const QSize orig = reader.size();
    if (orig.isValid() && (orig.width() > clampedTarget || orig.height() > clampedTarget)) {
        reader.setScaledSize(orig.scaled(clampedTarget, clampedTarget, Qt::KeepAspectRatio));
    }
    return reader.read();
}

QImage ThumbnailProvider::extractAudioCoverArt(const QString &filePath, int targetSize) {
    return extractAudioCoverArtImpl(filePath, targetSize, nullptr, nullptr, nullptr);
}

QQuickImageResponse *ThumbnailProvider::requestImageResponse(const QString &id, const QSize &requestedSize) {
    // id format: b64/<base64url-encoded-utf8-path>?m=<mtime>&s=<size>
    QString rawPart = id;
    QString mtimeTag;
    int targetSize = qMax(requestedSize.width(), requestedSize.height());
    if (targetSize <= 0) targetSize = 192;
    targetSize = qBound(24, targetSize, 512);

    const int qIdx = id.indexOf(QLatin1Char('?'));
    if (qIdx >= 0) {
        rawPart = id.left(qIdx);
        QUrlQuery query(id.mid(qIdx + 1));
        mtimeTag = query.queryItemValue(QStringLiteral("m"));
        const int s = query.queryItemValue(QStringLiteral("s")).toInt();
        if (s > 0) targetSize = qBound(24, s, 512);
    }

    QString filePath;
    if (rawPart.startsWith(QStringLiteral("b64/"))) {
        const QByteArray b64 = rawPart.mid(4).toLatin1();
        filePath = QString::fromUtf8(QByteArray::fromBase64(b64, QByteArray::Base64UrlEncoding));
    } else {
        filePath = QUrl::fromPercentEncoding(rawPart.toUtf8());
        if (!filePath.startsWith(QLatin1Char('/')) && QFileInfo::exists(QLatin1Char('/') + filePath)) {
            filePath.prepend(QLatin1Char('/'));
        }
    }

    const QString keySource = filePath + QLatin1Char('|') + mtimeTag + QLatin1Char('|') + QString::number(targetSize);
    const QString hash = QString::fromLatin1(
        QCryptographicHash::hash(keySource.toUtf8(), QCryptographicHash::Sha256).toHex());

    {
        QMutexLocker lk(&m_state->cacheMutex);
        if (QImage *cached = m_state->memCache.object(hash)) {
            const QString err = cached->isNull() ? QStringLiteral("thumbnail unavailable") : QString();
            auto *resp = new ThumbnailResponse(*cached, err);
            QMetaObject::invokeMethod(resp, [resp]() { emit resp->finished(); }, Qt::QueuedConnection);
            return resp;
        }
    }

    auto bridge = std::make_shared<ResponseBridge>();
    auto *resp = new ThumbnailResponse(bridge);
    const QString diskPath = m_diskCacheDir + QLatin1Char('/') + hash + QStringLiteral(".png");
    m_pool.start(new ThumbnailTask(std::move(bridge), filePath, hash, diskPath, targetSize, m_state));
    return resp;
}

} // namespace winex
