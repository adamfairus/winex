#pragma once

#include <QObject>
#include <QString>
#include <QThreadPool>
#include <QTimer>
#include <QVariantList>
#include <atomic>

namespace winex {

struct DriveInfo {
    QString name;
    QString mountPath;
    QString device;
    QString fsType;
    qint64 totalBytes = 0;
    qint64 freeBytes = 0;
    qint64 usedBytes = 0;
    double usedRatio = 0.0;
    bool isRemovable = false;
    bool isSystem = false;
    bool isLowSpace = false; // > 90% used -> Windows 11 red capacity bar
    bool isMounted = true;
    bool canEject = false;
    bool isMtp = false;      // gvfs/MTP portal (phone, camera) — not a block device
    QString gvfsUri;         // e.g. mtp://SERIAL/  for gio mount/unmount
};

class DriveMonitor : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList drives READ drivesVariant NOTIFY drivesChanged)

public:
    explicit DriveMonitor(QObject *parent = nullptr);
    ~DriveMonitor() override;

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void mountDevice(const QString &devicePath);
    Q_INVOKABLE void unmountDevice(const QString &devicePath);
    Q_INVOKABLE void ejectDevice(const QString &devicePath, const QString &mountPath = QString());

    QVector<DriveInfo> drives() const { return m_drives; }
    QVariantList drivesVariant() const;

    static QString formatBytes(qint64 bytes);
    // Parses `gio mount -li` output for MTP volumes (phones/cameras).
    static QVector<DriveInfo> parseGvfsMtpListing(const QString &text);

signals:
    void drivesChanged();
    void driveActionFinished(bool ok, const QString &message, const QString &mountedPath);

private:
    QThreadPool m_pool;
    std::atomic<bool> m_shuttingDown{false};
    QVector<DriveInfo> m_drives;
    QTimer m_autoRefresh;
    std::atomic<bool> m_refreshing{false};
};

} // namespace winex
