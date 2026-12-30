#include "fs/DriveMonitor.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QThreadPool>
#include <QTimer>
#include <algorithm>
#include <unistd.h>

namespace winex {

namespace {

bool isVirtualFs(const QString &fsType, const QString &mountPoint) {
    static const QSet<QString> ignoredFs = {
        QStringLiteral("proc"), QStringLiteral("sysfs"), QStringLiteral("devtmpfs"),
        QStringLiteral("devpts"), QStringLiteral("tmpfs"), QStringLiteral("cgroup"),
        QStringLiteral("cgroup2"), QStringLiteral("pstore"), QStringLiteral("securityfs"),
        QStringLiteral("debugfs"), QStringLiteral("tracefs"), QStringLiteral("configfs"),
        QStringLiteral("fusectl"), QStringLiteral("mqueue"), QStringLiteral("hugetlbfs"),
        QStringLiteral("autofs"), QStringLiteral("overlay"), QStringLiteral("squashfs"),
        QStringLiteral("ramfs"), QStringLiteral("efivarfs"), QStringLiteral("bpf"),
        QStringLiteral("nsfs"), QStringLiteral("binfmt_misc"), QStringLiteral("fuse.portal"),
    };
    if (ignoredFs.contains(fsType.toLower())) {
        return true;
    }
    if (mountPoint.startsWith(QStringLiteral("/snap/")) ||
        mountPoint.startsWith(QStringLiteral("/boot")) ||
        mountPoint.startsWith(QStringLiteral("/proc")) ||
        mountPoint.startsWith(QStringLiteral("/sys")) ||
        mountPoint.startsWith(QStringLiteral("/dev")) ||
        mountPoint.startsWith(QStringLiteral("/run/credentials")) ||
        mountPoint.startsWith(QStringLiteral("/run/user")) ||
        mountPoint.startsWith(QStringLiteral("/usr/lib/wsl")) ||
        mountPoint.startsWith(QStringLiteral("/mnt/wsl")) ||
        mountPoint.startsWith(QStringLiteral("/var/lib/docker")) ||
        mountPoint.startsWith(QStringLiteral("/var/lib/containerd")) ||
        mountPoint.startsWith(QStringLiteral("/usr/src/")) ||
        mountPoint.startsWith(QStringLiteral("/lib/modules/")) ||
        mountPoint == QStringLiteral("/init")) {
        return true;
    }
    return false;
}

QString friendlyDriveName(const QStorageInfo &st) {
    const QString root = st.rootPath();
    if (root == QStringLiteral("/")) {
        return QStringLiteral("Linux Root (/)");
    }
    const QString label = st.name().trimmed();
    if (!label.isEmpty() && label != root) {
        return QStringLiteral("%1 (%2)").arg(label, root);
    }
    // WSL /mnt/c, /mnt/d -> Local Disk (C:)
    if (root.startsWith(QStringLiteral("/mnt/")) && root.size() == 6 && root.at(5).isLetter()) {
        return QStringLiteral("Local Disk (%1:)").arg(root.at(5).toUpper());
    }
    const QString base = QFileInfo(root).fileName();
    return base.isEmpty() ? root : QStringLiteral("%1 (%2)").arg(base, root);
}

struct LsblkEntry {
    QString path;
    QString label;
    QString mountPoint;
    QString fsType;
    QString tran;
    QString type;
    qint64 size = 0;
    bool removable = false;
    bool hotplug = false;
};

void collectLsblkRecursive(const QJsonArray &arr, bool parentUsb, bool parentRm, QVector<LsblkEntry> &out) {
    for (const QJsonValue &v : arr) {
        const QJsonObject o = v.toObject();
        const QString tran = o.value(QStringLiteral("tran")).toString().toLower();
        const bool rm = o.value(QStringLiteral("rm")).toBool() || o.value(QStringLiteral("rm")).toInt() != 0 || parentRm;
        const bool hotplug = o.value(QStringLiteral("hotplug")).toBool() || o.value(QStringLiteral("hotplug")).toInt() != 0;
        const bool isUsb = (tran == QStringLiteral("usb")) || parentUsb || hotplug;

        LsblkEntry e;
        e.path = o.value(QStringLiteral("path")).toString();
        if (e.path.isEmpty()) {
            const QString name = o.value(QStringLiteral("name")).toString();
            if (!name.isEmpty()) e.path = QStringLiteral("/dev/") + name;
        }
        e.label = o.value(QStringLiteral("label")).toString().trimmed();
        e.mountPoint = o.value(QStringLiteral("mountpoint")).toString().trimmed();
        e.fsType = o.value(QStringLiteral("fstype")).toString().trimmed();
        e.tran = isUsb ? QStringLiteral("usb") : tran;
        e.type = o.value(QStringLiteral("type")).toString().toLower();
        e.size = o.value(QStringLiteral("size")).toVariant().toLongLong();
        e.removable = rm || isUsb;
        e.hotplug = hotplug || isUsb;
        out.append(e);

        const QJsonArray kids = o.value(QStringLiteral("children")).toArray();
        if (!kids.isEmpty()) {
            collectLsblkRecursive(kids, isUsb, rm, out);
        }
    }
}

QVector<LsblkEntry> probeBlockDevices() {
    QVector<LsblkEntry> out;
    const QString lsblk = QStandardPaths::findExecutable(QStringLiteral("lsblk"));
    if (lsblk.isEmpty()) return out;

    QProcess p;
    p.start(lsblk, {
        QStringLiteral("-J"), QStringLiteral("-b"),
        QStringLiteral("-o"), QStringLiteral("NAME,PATH,LABEL,MOUNTPOINT,SIZE,FSTYPE,RM,TRAN,HOTPLUG,TYPE")
    });
    if (!p.waitForFinished(1200) || p.exitCode() != 0) return out;

    const QJsonDocument doc = QJsonDocument::fromJson(p.readAllStandardOutput());
    if (!doc.isObject()) return out;
    collectLsblkRecursive(doc.object().value(QStringLiteral("blockdevices")).toArray(), false, false, out);
    return out;
}

QString parentBlockDisk(const QString &partDevice) {
    // /dev/sdb1 -> /dev/sdb ; /dev/nvme0n1p1 -> /dev/nvme0n1
    static const QRegularExpression nvmeRe(QStringLiteral("^(/dev/(?:nvme\\d+n\\d+|mmcblk\\d+))p\\d+$"));
    const auto m1 = nvmeRe.match(partDevice);
    if (m1.hasMatch()) return m1.captured(1);

    static const QRegularExpression sdRe(QStringLiteral("^(/dev/[a-z]+)\\d+$"));
    const auto m2 = sdRe.match(partDevice);
    if (m2.hasMatch()) return m2.captured(1);
    return partDevice;
}

bool waitDriveProcess(QProcess &proc, const std::atomic<bool> &shuttingDown, int timeoutMs,
                      QByteArray *stdoutOut, QByteArray *stderrOut);

void sortDrives(QVector<DriveInfo> &drives) {
    std::sort(drives.begin(), drives.end(), [](const DriveInfo &a, const DriveInfo &b) {
        if (a.isSystem != b.isSystem) return a.isSystem;
        if (a.isMounted != b.isMounted) return a.isMounted;
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
}

bool isGvfsTarget(const QString &id) {
    return id.startsWith(QStringLiteral("mtp://")) ||
           id.startsWith(QStringLiteral("file:///run/user/")) ||
           id.startsWith(QStringLiteral("/run/user/")) ||
           id.contains(QStringLiteral("/gvfs/"));
}

// gio needs a URI, not a filesystem path.
QString gioTarget(const QString &id) {
    if (id.startsWith(QLatin1Char('/'))) return QStringLiteral("file://") + id;
    return id;
}

bool runGio(const QStringList &args, const std::atomic<bool> &shuttingDown, int timeoutMs,
            QString *outStr = nullptr, QString *errStr = nullptr) {
    const QString gio = QStandardPaths::findExecutable(QStringLiteral("gio"));
    if (gio.isEmpty()) {
        if (errStr) *errStr = QStringLiteral("gio (gvfs) is not installed.");
        return false;
    }
    QProcess p;
    p.start(gio, args);
    QByteArray o, e;
    const bool finished = waitDriveProcess(p, shuttingDown, timeoutMs, &o, &e);
    if (outStr) *outStr = QString::fromUtf8(o).trimmed();
    if (errStr) *errStr = QString::fromUtf8(e).trimmed();
    return finished && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
}

// MTP phones/cameras are not block devices: they never show up in lsblk/QStorageInfo.
// They are exposed by gvfsd-mtp, so list them through `gio mount -li`.
// `gio mount -li` reports MTP mounts as `mtp://SERIAL/`, not as a file path.
// gvfs-fuse exposes the real path at $XDG_RUNTIME_DIR/gvfs/mtp:host=SERIAL.
QString gvfsFusePathFor(const QString &uri, const QString &defaultLocation) {
    QString base = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (base.isEmpty()) base = QStringLiteral("/run/user/%1").arg(::getuid());
    const QString userGvfs = base + QStringLiteral("/gvfs");

    const QString source = !uri.isEmpty() ? uri : defaultLocation;
    if (source.isEmpty()) return QString();

    // "mtp://SERIAL/" -> "mtp:host=SERIAL"
    QString dirName;
    const int schemeEnd = source.indexOf(QStringLiteral("://"));
    if (schemeEnd > 0) {
        QString scheme = source.left(schemeEnd);
        QString rest = source.mid(schemeEnd + 3);
        while (rest.endsWith(QLatin1Char('/'))) rest.chop(1);
        // Strip optional userinfo (user@host) keeping the host.
        const int at = rest.lastIndexOf(QLatin1Char('@'));
        if (at >= 0) rest = rest.mid(at + 1);
        const int slash = rest.indexOf(QLatin1Char('/'));
        if (slash >= 0) rest = rest.left(slash);
        if (scheme == QStringLiteral("mtp")) {
            dirName = QStringLiteral("mtp:host=") + rest;
        } else {
            dirName = scheme + QLatin1Char(':') + QStringLiteral("host=") + rest;
        }
    } else if (source.startsWith(QLatin1Char('/'))) {
        return QFileInfo::exists(source) ? source : QString();
    }
    if (dirName.isEmpty()) return QString();
    const QString candidate = userGvfs + QLatin1Char('/') + dirName;
    return QFileInfo::exists(candidate) ? candidate : QString();
}

QVector<DriveInfo> probeGvfsMtp(const std::atomic<bool> &shuttingDown) {
    const QString gio = QStandardPaths::findExecutable(QStringLiteral("gio"));
    if (gio.isEmpty()) return {};

    QProcess p;
    p.start(gio, {QStringLiteral("mount"), QStringLiteral("-li")});
    QByteArray outBytes;
    if (!waitDriveProcess(p, shuttingDown, 4000, &outBytes, nullptr)) return {};
    return DriveMonitor::parseGvfsMtpListing(QString::fromUtf8(outBytes));
}

QVector<DriveInfo> parseGvfsMtpImpl(const QString &text) {
    QVector<DriveInfo> out;
    struct Vol { QString name, monitor, uri, mountUri, defaultLoc; };
    QVector<Vol> vols;
    Vol cur;
    bool hasCur = false;
    auto flush = [&]() {
        if (hasCur) vols.append(cur);
        cur = Vol();
        hasCur = false;
    };

    static const QRegularExpression volRe(QStringLiteral("^\\s*Volume\\(.*?\\):\\s*(.+)$"));
    static const QRegularExpression typeRe(QStringLiteral("^\\s*Type:\\s*GProxyVolume\\s*\\(([^)]*)\\)"));
    static const QRegularExpression arrowRe(QStringLiteral("^\\s*Mount\\(.*?\\):.*->\\s*(\\S+)\\s*$"));
    static const QRegularExpression actRe(QStringLiteral("^\\s*activation_root=(\\S+)\\s*$"));
    static const QRegularExpression defRe(QStringLiteral("^\\s*default_location=(\\S+)\\s*$"));

    const QStringList lines = text.split(u'\n');
    for (const QString &line : lines) {
        const auto mv = volRe.match(line);
        if (mv.hasMatch()) { flush(); cur.name = mv.captured(1).trimmed(); hasCur = true; continue; }
        if (!hasCur) continue;
        const auto mt = typeRe.match(line);
        if (mt.hasMatch()) { cur.monitor = mt.captured(1); continue; }
        const auto ma = arrowRe.match(line);
        if (ma.hasMatch()) { cur.mountUri = ma.captured(1); continue; }
        const auto mr = actRe.match(line);
        if (mr.hasMatch()) { cur.uri = mr.captured(1); continue; }
        const auto md = defRe.match(line);
        if (md.hasMatch()) { cur.defaultLoc = md.captured(1); continue; }
    }
    flush();

    for (const Vol &v : vols) {
        if (!v.monitor.contains(QStringLiteral("mtp"), Qt::CaseInsensitive)) continue;
        DriveInfo d;
        d.isMtp = true;
        d.isRemovable = true;
        d.fsType = QStringLiteral("MTP");
        d.name = v.name.isEmpty() ? QStringLiteral("Portable Device") : v.name;
        // gio reports an MTP volume as mounted when a Mount(...) line appears.
        d.isMounted = !v.mountUri.isEmpty();
        d.mountPath = d.isMounted ? gvfsFusePathFor(v.mountUri, v.defaultLoc) : QString();
        // Keep a stable gio URI for mount/unmount regardless of mount state.
        d.device = !v.uri.isEmpty() ? v.uri : v.defaultLoc;
        if (d.device.isEmpty()) d.device = v.mountUri;
        if (d.device.isEmpty()) continue;
        d.canEject = d.isMounted;
        out.append(d);
    }
    return out;
}

bool waitDriveProcess(QProcess &proc, const std::atomic<bool> &shuttingDown, int timeoutMs,
                      QByteArray *stdoutOut = nullptr, QByteArray *stderrOut = nullptr) {
    int waited = 0;
    while (waited < timeoutMs) {
        if (shuttingDown.load(std::memory_order_relaxed)) {
            if (proc.state() != QProcess::NotRunning) {
                proc.kill();
                proc.waitForFinished(1000);
            }
            return false;
        }
        if (proc.waitForFinished(100)) {
            if (stdoutOut) stdoutOut->append(proc.readAllStandardOutput());
            if (stderrOut) stderrOut->append(proc.readAllStandardError());
            return true;
        }
        if (stdoutOut) stdoutOut->append(proc.readAllStandardOutput());
        if (stderrOut) stderrOut->append(proc.readAllStandardError());
        waited += 100;
    }
    if (proc.state() != QProcess::NotRunning) {
        proc.kill();
        proc.waitForFinished(1000);
    }
    return false;
}

} // namespace

DriveMonitor::DriveMonitor(QObject *parent)
    : QObject(parent) {
    m_pool.setMaxThreadCount(2);
    refresh();
    // Poll so hot-plugged USB/MTP devices appear without user action.
    m_autoRefresh.setInterval(4000);
    connect(&m_autoRefresh, &QTimer::timeout, this, &DriveMonitor::refresh);
    m_autoRefresh.start();
}

DriveMonitor::~DriveMonitor() {
    m_autoRefresh.stop();
    m_shuttingDown.store(true, std::memory_order_relaxed);
    m_pool.clear();
    m_pool.waitForDone();
}

static QVector<DriveInfo> buildDriveList(const std::atomic<bool> &shuttingDown) {
    QVector<DriveInfo> result;
    QSet<QString> seenMounts;
    QSet<QString> seenDevices;

    const QVector<LsblkEntry> blkEntries = probeBlockDevices();
    QHash<QString, LsblkEntry> blkByDev;
    QHash<QString, LsblkEntry> blkByMount;
    for (const LsblkEntry &be : blkEntries) {
        if (!be.path.isEmpty()) blkByDev.insert(be.path, be);
        if (!be.mountPoint.isEmpty()) blkByMount.insert(QDir::cleanPath(be.mountPoint), be);
    }

    QList<QStorageInfo> volumes = QStorageInfo::mountedVolumes();
    std::stable_sort(volumes.begin(), volumes.end(), [](const QStorageInfo &a, const QStorageInfo &b) {
        const QString ra = QDir::cleanPath(a.rootPath());
        const QString rb = QDir::cleanPath(b.rootPath());
        if ((ra == QStringLiteral("/")) != (rb == QStringLiteral("/"))) {
            return ra == QStringLiteral("/");
        }
        return ra.size() < rb.size();
    });
    for (const QStorageInfo &st : volumes) {
        if (!st.isValid() || !st.isReady()) continue;
        const QString mount = QDir::cleanPath(st.rootPath());
        if (seenMounts.contains(mount)) continue;

        const QString fsType = QString::fromUtf8(st.fileSystemType());
        if (isVirtualFs(fsType, mount)) continue;
        if (st.bytesTotal() <= 0) continue;

        const QString devPath = QString::fromUtf8(st.device());
        // Deduplicate Btrfs subvolumes on the same underlying block device (e.g. /home, /var/log, /var/cache/pacman/pkg sharing /dev/mapper/root with /)
        if (fsType.compare(QStringLiteral("btrfs"), Qt::CaseInsensitive) == 0 &&
            mount != QStringLiteral("/") &&
            !devPath.isEmpty() && seenDevices.contains(devPath)) {
            continue;
        }

        seenMounts.insert(mount);

        DriveInfo d;
        d.mountPath = mount;
        d.device = devPath;
        d.fsType = fsType;
        d.name = friendlyDriveName(st);
        d.totalBytes = st.bytesTotal();
        d.freeBytes = st.bytesAvailable();
        d.usedBytes = qMax<qint64>(0, d.totalBytes - d.freeBytes);
        d.usedRatio = d.totalBytes > 0 ? static_cast<double>(d.usedBytes) / static_cast<double>(d.totalBytes) : 0.0;
        d.isSystem = (mount == QStringLiteral("/"));
        d.isMounted = true;
        d.isRemovable = mount.startsWith(QStringLiteral("/run/media/")) || mount.startsWith(QStringLiteral("/media/"));

        if (blkByDev.contains(d.device)) {
            const LsblkEntry &be = blkByDev.value(d.device);
            if (be.removable || be.hotplug) d.isRemovable = true;
            if (!be.label.isEmpty() && d.name.startsWith(QFileInfo(mount).fileName())) {
                d.name = QStringLiteral("%1 (%2)").arg(be.label, mount);
            }
        } else if (blkByMount.contains(mount)) {
            const LsblkEntry &be = blkByMount.value(mount);
            if (be.removable || be.hotplug) d.isRemovable = true;
        }
        d.canEject = d.isRemovable && d.device.startsWith(QStringLiteral("/dev/"));
        d.isLowSpace = (d.usedRatio >= 0.90);
        if (!d.device.isEmpty()) seenDevices.insert(d.device);
        result.append(d);
    }

    // Also include unmounted removable USB partitions detected via lsblk (great for Omarchy!)
    for (const LsblkEntry &be : blkEntries) {
        if (!be.removable || !be.mountPoint.isEmpty()) continue;
        if (be.fsType.isEmpty() || be.fsType == QStringLiteral("swap") || be.fsType == QStringLiteral("crypto_LUKS")) continue;
        if (be.type != QStringLiteral("part") && be.type != QStringLiteral("disk")) continue;
        if (be.path.isEmpty() || seenDevices.contains(be.path)) continue;

        DriveInfo d;
        d.device = be.path;
        d.fsType = be.fsType;
        d.mountPath = QString();
        d.name = be.label.isEmpty()
            ? QStringLiteral("USB Drive (%1)").arg(QFileInfo(be.path).fileName())
            : QStringLiteral("%1 (%2)").arg(be.label, QFileInfo(be.path).fileName());
        d.totalBytes = be.size;
        d.freeBytes = 0;
        d.usedBytes = 0;
        d.usedRatio = 0.0;
        d.isRemovable = true;
        d.isSystem = false;
        d.isMounted = false;
        d.canEject = true;
        result.append(d);
    }

    // MTP phones / cameras exposed by gvfsd-mtp (never in lsblk)
    for (const DriveInfo &mtp : probeGvfsMtp(shuttingDown)) {
        if (shuttingDown.load(std::memory_order_relaxed)) break;
        result.append(mtp);
    }

    // Sort: Root first, then mounted drives, then unmounted USB drives
    sortDrives(result);
    return result;
}

void DriveMonitor::refresh() {
    if (m_shuttingDown.load(std::memory_order_relaxed)) return;
    if (m_refreshing.exchange(true, std::memory_order_acq_rel)) return; // probe still running

    m_pool.start([this]() {
        const QVector<DriveInfo> result = buildDriveList(m_shuttingDown);
        if (m_shuttingDown.load(std::memory_order_relaxed)) {
            m_refreshing.store(false, std::memory_order_release);
            return;
        }
        QMetaObject::invokeMethod(this, [this, result]() {
            m_refreshing.store(false, std::memory_order_release);
            if (m_shuttingDown.load(std::memory_order_relaxed)) return;
            m_drives = result;
            emit drivesChanged();
        }, Qt::QueuedConnection);
    });
}

void DriveMonitor::mountDevice(const QString &devicePath) {
    if (devicePath.isEmpty()) return;
    if (isGvfsTarget(devicePath)) {
        m_pool.start([this, devicePath]() {
            if (m_shuttingDown.load(std::memory_order_relaxed)) return;
            QString out, err;
            const bool ok = runGio({QStringLiteral("mount"), gioTarget(devicePath)}, m_shuttingDown, 20000, &out, &err);
            if (m_shuttingDown.load(std::memory_order_relaxed)) return;
            QString mountedAt;
            for (const DriveInfo &d : probeGvfsMtp(m_shuttingDown)) {
                if (d.isMounted && d.device == devicePath) {
                    mountedAt = d.mountPath;
                    break;
                }
            }
            QMetaObject::invokeMethod(this, [this, ok, out, err, devicePath, mountedAt]() {
                if (m_shuttingDown.load(std::memory_order_relaxed)) return;
                refresh();
                emit driveActionFinished(ok,
                    ok ? (out.isEmpty() ? QStringLiteral("Mounted %1").arg(devicePath) : out)
                       : (err.isEmpty() ? QStringLiteral("Failed to mount %1").arg(devicePath) : err),
                    mountedAt);
            }, Qt::QueuedConnection);
        });
        return;
    }
    m_pool.start([this, devicePath]() {
        if (m_shuttingDown.load(std::memory_order_relaxed)) return;
        const QString udisks = QStandardPaths::findExecutable(QStringLiteral("udisksctl"));
        if (udisks.isEmpty()) {
            emit driveActionFinished(false, QStringLiteral("udisksctl (udisks2) is not installed."), QString());
            return;
        }
        QProcess p;
        p.start(udisks, {QStringLiteral("mount"), QStringLiteral("-b"), devicePath, QStringLiteral("--no-user-interaction")});
        QByteArray outBytes, errBytes;
        const bool finished = waitDriveProcess(p, m_shuttingDown, 12000, &outBytes, &errBytes);
        if (m_shuttingDown.load(std::memory_order_relaxed)) return;
        const bool ok = finished && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
        const QString out = QString::fromUtf8(outBytes).trimmed();
        const QString err = QString::fromUtf8(errBytes).trimmed();

        QString mountedAt;
        static const QRegularExpression re(QStringLiteral("at\\s+(.+?)\\.?$"));
        const auto m = re.match(out);
        if (m.hasMatch()) mountedAt = m.captured(1).trimmed();

        QMetaObject::invokeMethod(this, [this, ok, out, err, mountedAt, devicePath]() {
            if (m_shuttingDown.load(std::memory_order_relaxed)) return;
            refresh();
            if (ok) {
                emit driveActionFinished(true, out.isEmpty() ? QStringLiteral("Mounted %1").arg(devicePath) : out, mountedAt);
            } else {
                emit driveActionFinished(false, err.isEmpty() ? QStringLiteral("Failed to mount %1").arg(devicePath) : err, QString());
            }
        }, Qt::QueuedConnection);
    });
}

void DriveMonitor::unmountDevice(const QString &devicePath) {
    if (devicePath.isEmpty()) return;
    if (isGvfsTarget(devicePath)) {
        m_pool.start([this, devicePath]() {
            if (m_shuttingDown.load(std::memory_order_relaxed)) return;
            QString out, err;
            const bool ok = runGio({QStringLiteral("mount"), QStringLiteral("-u"), gioTarget(devicePath)}, m_shuttingDown, 20000, &out, &err);
            if (m_shuttingDown.load(std::memory_order_relaxed)) return;
            QMetaObject::invokeMethod(this, [this, ok, out, err, devicePath]() {
                if (m_shuttingDown.load(std::memory_order_relaxed)) return;
                refresh();
                emit driveActionFinished(ok,
                    ok ? (out.isEmpty() ? QStringLiteral("Unmounted %1").arg(devicePath) : out)
                       : (err.isEmpty() ? QStringLiteral("Failed to unmount %1").arg(devicePath) : err),
                    QString());
            }, Qt::QueuedConnection);
        });
        return;
    }
    m_pool.start([this, devicePath]() {
        if (m_shuttingDown.load(std::memory_order_relaxed)) return;
        const QString udisks = QStandardPaths::findExecutable(QStringLiteral("udisksctl"));
        if (udisks.isEmpty()) {
            emit driveActionFinished(false, QStringLiteral("udisksctl (udisks2) is not installed."), QString());
            return;
        }
        QProcess p;
        p.start(udisks, {QStringLiteral("unmount"), QStringLiteral("-b"), devicePath, QStringLiteral("--no-user-interaction")});
        QByteArray outBytes, errBytes;
        const bool finished = waitDriveProcess(p, m_shuttingDown, 12000, &outBytes, &errBytes);
        if (m_shuttingDown.load(std::memory_order_relaxed)) return;
        const bool ok = finished && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
        const QString out = QString::fromUtf8(outBytes).trimmed();
        const QString err = QString::fromUtf8(errBytes).trimmed();

        QMetaObject::invokeMethod(this, [this, ok, out, err, devicePath]() {
            if (m_shuttingDown.load(std::memory_order_relaxed)) return;
            refresh();
            emit driveActionFinished(ok,
                ok ? (out.isEmpty() ? QStringLiteral("Unmounted %1").arg(devicePath) : out)
                   : (err.isEmpty() ? QStringLiteral("Failed to unmount %1").arg(devicePath) : err),
                QString());
        }, Qt::QueuedConnection);
    });
}

void DriveMonitor::ejectDevice(const QString &devicePath, const QString &mountPath) {
    if (isGvfsTarget(devicePath) || (!mountPath.isEmpty() && mountPath.startsWith(QStringLiteral("/run/user/")))) {
        const QString target = isGvfsTarget(devicePath) ? gioTarget(devicePath)
                             : (!mountPath.isEmpty() ? gioTarget(mountPath) : gioTarget(devicePath));
        m_pool.start([this, target]() {
            if (m_shuttingDown.load(std::memory_order_relaxed)) return;
            QString out, err;
            bool ok = runGio({QStringLiteral("mount"), QStringLiteral("-e"), target}, m_shuttingDown, 20000, &out, &err);
            if (!ok) ok = runGio({QStringLiteral("mount"), QStringLiteral("-u"), target}, m_shuttingDown, 20000, &out, &err);
            if (m_shuttingDown.load(std::memory_order_relaxed)) return;
            QMetaObject::invokeMethod(this, [this, ok, out, err]() {
                if (m_shuttingDown.load(std::memory_order_relaxed)) return;
                refresh();
                emit driveActionFinished(ok,
                    ok ? (out.isEmpty() ? QStringLiteral("Disconnected portable device") : out)
                       : (err.isEmpty() ? QStringLiteral("Failed to disconnect portable device") : err),
                    QString());
            }, Qt::QueuedConnection);
        });
        return;
    }
    Q_UNUSED(mountPath);
    if (devicePath.isEmpty()) return;
    m_pool.start([this, devicePath]() {
        if (m_shuttingDown.load(std::memory_order_relaxed)) return;
        const QString udisks = QStandardPaths::findExecutable(QStringLiteral("udisksctl"));
        if (udisks.isEmpty()) {
            emit driveActionFinished(false, QStringLiteral("udisksctl (udisks2) is not installed."), QString());
            return;
        }

        // Step 1: unmount partition
        QProcess um;
        um.start(udisks, {QStringLiteral("unmount"), QStringLiteral("-b"), devicePath, QStringLiteral("--no-user-interaction")});
        QByteArray umErrBytes;
        const bool umFinished = waitDriveProcess(um, m_shuttingDown, 12000, nullptr, &umErrBytes);
        if (m_shuttingDown.load(std::memory_order_relaxed)) return;
        const bool umOk = umFinished && um.exitStatus() == QProcess::NormalExit && um.exitCode() == 0;
        const QString umErr = QString::fromUtf8(umErrBytes).trimmed();
        if (!umOk && !umErr.contains(QStringLiteral("not mounted"), Qt::CaseInsensitive)) {
            QMetaObject::invokeMethod(this, [this, umErr, devicePath]() {
                if (m_shuttingDown.load(std::memory_order_relaxed)) return;
                refresh();
                emit driveActionFinished(false, umErr.isEmpty() ? QStringLiteral("Failed to unmount %1").arg(devicePath) : umErr, QString());
            }, Qt::QueuedConnection);
            return;
        }

        // Step 2: power-off parent USB disk (best effort — some card readers only support unmount)
        const QString diskDev = parentBlockDisk(devicePath);
        QProcess po;
        po.start(udisks, {QStringLiteral("power-off"), QStringLiteral("-b"), diskDev, QStringLiteral("--no-user-interaction")});
        const bool poFinished = waitDriveProcess(po, m_shuttingDown, 10000);
        if (m_shuttingDown.load(std::memory_order_relaxed)) return;
        const bool poOk = poFinished && po.exitStatus() == QProcess::NormalExit && po.exitCode() == 0;

        QMetaObject::invokeMethod(this, [this, devicePath, poOk]() {
            if (m_shuttingDown.load(std::memory_order_relaxed)) return;
            refresh();
            emit driveActionFinished(true,
                poOk ? QStringLiteral("Safe to remove %1").arg(QFileInfo(devicePath).fileName())
                     : QStringLiteral("Unmounted %1").arg(QFileInfo(devicePath).fileName()),
                QString());
        }, Qt::QueuedConnection);
    });
}

QVariantList DriveMonitor::drivesVariant() const {
    QVariantList out;
    out.reserve(m_drives.size());
    for (const DriveInfo &d : m_drives) {
        const QString summary = d.isMtp
            ? (d.isMounted ? QStringLiteral("Portable device • Connected")
                           : QStringLiteral("Portable device • Click to open"))
            : (d.isMounted
                ? QStringLiteral("%1 free of %2").arg(formatBytes(d.freeBytes), formatBytes(d.totalBytes))
                : QStringLiteral("%1 (%2) • Not mounted").arg(formatBytes(d.totalBytes), d.fsType.toUpper()));

        out.append(QVariantMap{
            {QStringLiteral("name"), d.name},
            {QStringLiteral("mountPath"), d.mountPath},
            {QStringLiteral("device"), d.device},
            {QStringLiteral("fsType"), d.fsType},
            {QStringLiteral("totalBytes"), d.totalBytes},
            {QStringLiteral("freeBytes"), d.freeBytes},
            {QStringLiteral("usedBytes"), d.usedBytes},
            {QStringLiteral("usedRatio"), d.usedRatio},
            {QStringLiteral("summaryText"), summary},
            {QStringLiteral("isRemovable"), d.isRemovable},
            {QStringLiteral("isSystem"), d.isSystem},
            {QStringLiteral("isLowSpace"), d.isLowSpace},
            {QStringLiteral("isMounted"), d.isMounted},
            {QStringLiteral("canEject"), d.canEject},
            {QStringLiteral("isMtp"), d.isMtp},
        });
    }
    return out;
}

QVector<DriveInfo> DriveMonitor::parseGvfsMtpListing(const QString &text) {
    return parseGvfsMtpImpl(text);
}

QString DriveMonitor::formatBytes(qint64 bytes) {
    if (bytes < 0) return QString();
    static const char *kUnits[] = {"B", "KB", "MB", "GB", "TB", "PB"};
    double val = static_cast<double>(bytes);
    int unit = 0;
    while (val >= 1024.0 && unit < 5) {
        val /= 1024.0;
        ++unit;
    }
    if (unit == 0) {
        return QStringLiteral("%1 B").arg(bytes);
    }
    const int decimals = (val >= 100.0) ? 0 : ((val >= 10.0) ? 1 : 2);
    return QStringLiteral("%1 %2").arg(QString::number(val, 'f', decimals), QLatin1String(kUnits[unit]));
}

} // namespace winex
