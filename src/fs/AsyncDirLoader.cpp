#include "fs/AsyncDirLoader.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QSet>
#include <QThreadPool>
#include <QUrl>

#ifdef Q_OS_UNIX
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#ifdef Q_OS_LINUX
#include <sys/xattr.h>
#endif

namespace winex {

namespace {

QString classifyIconKind(bool isDir, const QString &ext, bool isExec) {
    if (isDir) return QStringLiteral("folder");

    static const QSet<QString> kImages = {
        QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"),
        QStringLiteral("webp"), QStringLiteral("gif"), QStringLiteral("bmp"),
        QStringLiteral("svg"), QStringLiteral("ico"), QStringLiteral("avif"),
        QStringLiteral("heic"), QStringLiteral("heif"), QStringLiteral("tif"),
        QStringLiteral("tiff")
    };
    static const QSet<QString> kVideos = {
        QStringLiteral("mp4"), QStringLiteral("mkv"), QStringLiteral("mov"),
        QStringLiteral("m4v"), QStringLiteral("webm"), QStringLiteral("avi"),
        QStringLiteral("wmv"), QStringLiteral("flv"), QStringLiteral("ts")
    };
    static const QSet<QString> kAudio = {
        QStringLiteral("mp3"), QStringLiteral("flac"), QStringLiteral("opus"),
        QStringLiteral("ogg"), QStringLiteral("wav"), QStringLiteral("m4a"),
        QStringLiteral("aac"), QStringLiteral("wma")
    };
    static const QSet<QString> kArchives = {
        QStringLiteral("zip"), QStringLiteral("7z"), QStringLiteral("rar"),
        QStringLiteral("tar"), QStringLiteral("gz"), QStringLiteral("bz2"),
        QStringLiteral("xz"), QStringLiteral("zst"), QStringLiteral("iso")
    };
    static const QSet<QString> kCode = {
        QStringLiteral("cpp"), QStringLiteral("cc"), QStringLiteral("c"),
        QStringLiteral("h"), QStringLiteral("hpp"), QStringLiteral("rs"),
        QStringLiteral("py"), QStringLiteral("js"), QStringLiteral("ts"),
        QStringLiteral("tsx"), QStringLiteral("jsx"), QStringLiteral("qml"),
        QStringLiteral("json"), QStringLiteral("yaml"), QStringLiteral("yml"),
        QStringLiteral("toml"), QStringLiteral("xml"), QStringLiteral("html"),
        QStringLiteral("css"), QStringLiteral("sh"), QStringLiteral("ps1"),
        QStringLiteral("lua"), QStringLiteral("go"), QStringLiteral("java"),
        QStringLiteral("cmake")
    };
    static const QSet<QString> kText = {
        QStringLiteral("txt"), QStringLiteral("md"), QStringLiteral("log"),
        QStringLiteral("ini"), QStringLiteral("cfg"), QStringLiteral("conf"),
        QStringLiteral("csv"), QStringLiteral("rtf")
    };

    if (kImages.contains(ext)) return QStringLiteral("image");
    if (kVideos.contains(ext)) return QStringLiteral("video");
    if (kAudio.contains(ext)) return QStringLiteral("audio");
    if (ext == QStringLiteral("pdf")) return QStringLiteral("pdf");
    if (kArchives.contains(ext)) return QStringLiteral("archive");
    if (kCode.contains(ext)) return QStringLiteral("code");
    if (kText.contains(ext)) return QStringLiteral("text");
    if (isExec || ext == QStringLiteral("exe") || ext == QStringLiteral("appimage") || ext == QStringLiteral("desktop")) {
        return QStringLiteral("exe");
    }
    return QStringLiteral("file");
}

QString friendlyTypeDescription(bool isDir, const QString &ext, const QString &iconKind) {
    if (isDir) return QStringLiteral("File folder");
    if (ext.isEmpty()) return iconKind == QStringLiteral("exe") ? QStringLiteral("Application") : QStringLiteral("File");
    if (ext == QStringLiteral("md")) return QStringLiteral("Markdown Document");
    if (ext == QStringLiteral("txt")) return QStringLiteral("Text Document");
    if (ext == QStringLiteral("pdf")) return QStringLiteral("PDF Document");
    if (ext == QStringLiteral("mp4") || ext == QStringLiteral("mkv") || ext == QStringLiteral("mov")) {
        return ext.toUpper() + QStringLiteral(" Video");
    }
    if (ext == QStringLiteral("mp3") || ext == QStringLiteral("flac") || ext == QStringLiteral("opus")) {
        return ext.toUpper() + QStringLiteral(" Audio");
    }
    if (ext == QStringLiteral("zip") || ext == QStringLiteral("7z") || ext == QStringLiteral("tar")) {
        return QStringLiteral("Compressed (%1)").arg(ext.toUpper());
    }
    return ext.toUpper() + QStringLiteral(" File");
}

QString formatPermissions(quint32 mode) {
    QString out;
    out.reserve(9);
    static const quint32 bits[9] = {0400, 0200, 0100, 0040, 0020, 0010, 0004, 0002, 0001};
    static const char chars[9] = {'r', 'w', 'x', 'r', 'w', 'x', 'r', 'w', 'x'};
    for (int i = 0; i < 9; ++i) {
        out.append((mode & bits[i]) ? QLatin1Char(chars[i]) : QLatin1Char('-'));
    }
    return out;
}

bool isSupportedFolderIconExt(const QString &ext) {
    static const QSet<QString> kIconExts = {
        QStringLiteral("ico"), QStringLiteral("png"), QStringLiteral("jpg"),
        QStringLiteral("jpeg"), QStringLiteral("webp"), QStringLiteral("svg"),
        QStringLiteral("bmp"), QStringLiteral("gif"), QStringLiteral("icns"),
        QStringLiteral("tif"), QStringLiteral("tiff"), QStringLiteral("avif")
    };
    return kIconExts.contains(ext);
}

QString decodeIniBytes(const QByteArray &raw) {
    const int n = raw.size();
    if (n == 0) return QString();

    const auto b0 = static_cast<unsigned char>(raw[0]);
    const auto b1 = (n >= 2) ? static_cast<unsigned char>(raw[1]) : 0;
    const auto b2 = (n >= 3) ? static_cast<unsigned char>(raw[2]) : 0;

    auto decodeUtf16 = [&](int start, bool littleEndian) {
        const int units = (n - start) / 2;
        QString out;
        out.reserve(units);
        for (int i = 0; i < units; ++i) {
            const auto lo = static_cast<unsigned char>(raw[start + i * 2]);
            const auto hi = static_cast<unsigned char>(raw[start + i * 2 + 1]);
            const char16_t ch = littleEndian
                ? static_cast<char16_t>(lo | (hi << 8))
                : static_cast<char16_t>((lo << 8) | hi);
            if (ch != 0) out.append(QChar(ch));
        }
        return out;
    };

    if (n >= 2 && b0 == 0xFF && b1 == 0xFE) {
        return decodeUtf16(2, true);
    }
    if (n >= 2 && b0 == 0xFE && b1 == 0xFF) {
        return decodeUtf16(2, false);
    }
    if (n >= 3 && b0 == 0xEF && b1 == 0xBB && b2 == 0xBF) {
        return QString::fromUtf8(raw.constData() + 3, n - 3);
    }
    // Heuristic for BOM-less UTF-16LE ASCII INI files
    if (n >= 4 && b0 != 0 && b1 == 0 && raw[2] != 0 && raw[3] == 0) {
        return decodeUtf16(0, true);
    }
    return QString::fromUtf8(raw);
}

bool fastReadableFile(const QString &path) {
#ifdef Q_OS_UNIX
    const QByteArray native = QFile::encodeName(path);
    return ::access(native.constData(), R_OK) == 0;
#else
    return QFileInfo::exists(path);
#endif
}

QString verifyImageIconFile(const QString &candidatePath) {
    const QString cleaned = QDir::cleanPath(candidatePath);
    QFileInfo fi(cleaned);
    if (fi.exists() && fi.isFile() && isSupportedFolderIconExt(fi.suffix().toLower())) {
        return cleaned;
    }

    // Case-insensitive filename fallback in the same parent directory (e.g. Folder.ico vs folder.ico on Linux FS)
    const QString parentPath = fi.path();
    const QString wantedName = fi.fileName();
    if (wantedName.isEmpty() || !QDir(parentPath).exists()) {
        return QString();
    }
    const QStringList entries = QDir(parentPath).entryList(QDir::Files | QDir::Hidden | QDir::System);
    for (const QString &entry : entries) {
        if (entry.compare(wantedName, Qt::CaseInsensitive) == 0) {
            const QString matched = parentPath + QLatin1Char('/') + entry;
            QFileInfo mfi(matched);
            if (mfi.isFile() && isSupportedFolderIconExt(mfi.suffix().toLower())) {
                return QDir::cleanPath(matched);
            }
        }
    }
    return QString();
}

QString resolveIconSpecToFile(const QString &dirPath, QString rawSpec, bool stripIndexSuffix) {
    rawSpec = rawSpec.trimmed();
    if (rawSpec.isEmpty()) return QString();

    if (rawSpec.size() >= 2 && rawSpec.startsWith(QLatin1Char('"')) && rawSpec.endsWith(QLatin1Char('"'))) {
        rawSpec = rawSpec.mid(1, rawSpec.size() - 2).trimmed();
    }

    if (stripIndexSuffix) {
        const int comma = rawSpec.lastIndexOf(QLatin1Char(','));
        if (comma > 0) {
            bool ok = false;
            rawSpec.mid(comma + 1).trimmed().toInt(&ok);
            if (ok) {
                rawSpec = rawSpec.left(comma).trimmed();
            }
        }
    }

    if (rawSpec.size() >= 2 && rawSpec.startsWith(QLatin1Char('"')) && rawSpec.endsWith(QLatin1Char('"'))) {
        rawSpec = rawSpec.mid(1, rawSpec.size() - 2).trimmed();
    }
    if (rawSpec.isEmpty()) return QString();

    // Skip Windows environment variable system paths (e.g. %SystemRoot%\system32\SHELL32.dll)
    if (rawSpec.contains(QLatin1Char('%'))) {
        return QString();
    }

    if (rawSpec.startsWith(QStringLiteral("file://"), Qt::CaseInsensitive)) {
        const QUrl u(rawSpec);
        if (u.isLocalFile()) {
            rawSpec = u.toLocalFile();
        }
    }

    rawSpec.replace(QLatin1Char('\\'), QLatin1Char('/'));

    // Quick extension pre-check before touching the filesystem
    const int dot = rawSpec.lastIndexOf(QLatin1Char('.'));
    if (dot < 0 || dot + 1 >= rawSpec.size()) {
        return QString();
    }
    const QString ext = rawSpec.mid(dot + 1).toLower();
    if (!isSupportedFolderIconExt(ext)) {
        return QString();
    }

    // 1. Absolute POSIX path
    if (rawSpec.startsWith(QLatin1Char('/'))) {
        return verifyImageIconFile(rawSpec);
    }

    // 2. Windows drive-letter path (e.g. G:/x/Putri Meiryanti/1.ico on mounted NTFS drive)
    if (rawSpec.size() >= 3 && rawSpec[0].isLetter() && rawSpec[1] == QLatin1Char(':') && rawSpec[2] == QLatin1Char('/')) {
        const QString winRel = rawSpec.mid(3);
        const QStringList segs = dirPath.split(QLatin1Char('/'), Qt::SkipEmptyParts);
        // Try mounting prefixes of dirPath (e.g. /mnt/Media, /run/media/user/Vol, /)
        const int maxPrefix = static_cast<int>(segs.size());
        for (int depth = maxPrefix; depth >= 1; --depth) {
            QString root;
            for (int i = 0; i < depth; ++i) {
                root += QLatin1Char('/') + segs.at(i);
            }
            const QString found = verifyImageIconFile(root + QLatin1Char('/') + winRel);
            if (!found.isEmpty()) return found;
        }
        // Fallback: same filename inside dirPath (e.g. folder moved across paths/drives)
        const QString baseName = QFileInfo(winRel).fileName();
        if (!baseName.isEmpty()) {
            const QString found = verifyImageIconFile(dirPath + QLatin1Char('/') + baseName);
            if (!found.isEmpty()) return found;
        }
        return QString();
    }

    // 3. Relative path inside dirPath
    while (rawSpec.startsWith(QStringLiteral("./"))) {
        rawSpec = rawSpec.mid(2);
    }
    return verifyImageIconFile(dirPath + QLatin1Char('/') + rawSpec);
}

} // namespace

AsyncDirLoader::AsyncDirLoader(QObject *parent)
    : QObject(parent) {
    m_pool.setMaxThreadCount(2);
    qRegisterMetaType<QVector<winex::FileEntry>>("QVector<winex::FileEntry>");
}

AsyncDirLoader::~AsyncDirLoader() {
    cancel();
    m_pool.clear();
    m_pool.waitForDone(5000);
}

void AsyncDirLoader::cancel() {
    m_generation.fetch_add(1, std::memory_order_relaxed);
}

bool AsyncDirLoader::isHiddenName(const QString &name) {
    if (name.startsWith(QLatin1Char('.'))) {
        return true;
    }
    // Windows NTFS/FAT system & metadata entries (hidden on Windows, visible on Linux without leading '.')
    if (name.startsWith(QLatin1Char('$')) && name.size() > 1) {
        return true;
    }
    const QString lower = name.toLower();
    static const QSet<QString> kWinHiddenExact = {
        QStringLiteral("$recycle.bin"),
        QStringLiteral("system volume information"),
        QStringLiteral("recycler"),
        QStringLiteral("recycled"),
        QStringLiteral("pagefile.sys"),
        QStringLiteral("hiberfil.sys"),
        QStringLiteral("swapfile.sys"),
        QStringLiteral("dumpstack.log.tmp"),
        QStringLiteral("bootmgr"),
        QStringLiteral("bootnxt"),
        QStringLiteral("thumbs.db"),
        QStringLiteral("desktop.ini"),
        QStringLiteral("ehthumbs.db"),
        QStringLiteral("ehthumbs_vista.db"),
        QStringLiteral("config.msi"),
        QStringLiteral("msocache"),
        QStringLiteral("found.000"),
    };
    return kWinHiddenExact.contains(lower);
}

bool AsyncDirLoader::hasDosHiddenAttr(const QString &fullPath) {
#ifdef Q_OS_LINUX
    const QByteArray nativePath = QFile::encodeName(fullPath);
    unsigned char dosByte = 0;
    if (::lgetxattr(nativePath.constData(), "system.dos_attrib", &dosByte, sizeof(dosByte)) == 1) {
        // Check ONLY FILE_ATTRIBUTE_HIDDEN (0x02). Never treat FILE_ATTRIBUTE_SYSTEM (0x04) alone as hidden,
        // because Windows sets +S on customized folders so Explorer reads their desktop.ini!
        return (dosByte & 0x02u) != 0;
    }
    quint32 ntfsLe = 0;
    if (::lgetxattr(nativePath.constData(), "system.ntfs_attrib", &ntfsLe, sizeof(ntfsLe)) == 4) {
        return (ntfsLe & 0x02u) != 0;
    }
#else
    Q_UNUSED(fullPath);
#endif
    return false;
}

bool AsyncDirLoader::supportsDosHiddenAttr(const QString &fullPath) {
#ifdef Q_OS_LINUX
    const QByteArray nativePath = QFile::encodeName(fullPath);
    unsigned char dosByte = 0;
    if (::lgetxattr(nativePath.constData(), "system.dos_attrib", &dosByte, sizeof(dosByte)) == 1) {
        return true;
    }
    quint32 ntfsLe = 0;
    if (::lgetxattr(nativePath.constData(), "system.ntfs_attrib", &ntfsLe, sizeof(ntfsLe)) == 4) {
        return true;
    }
#else
    Q_UNUSED(fullPath);
#endif
    return false;
}

bool AsyncDirLoader::isHiddenEntry(const QString &fullPath, const QString &name) {
    return isHiddenName(name) || hasDosHiddenAttr(fullPath);
}

QString AsyncDirLoader::resolveFolderIcon(const QString &dirPath) {
    if (dirPath.isEmpty()) return QString();

    // 1. Windows desktop.ini ([.ShellClassInfo] -> IconResource / IconFile)
    static const QStringList kDesktopIniNames = {
        QStringLiteral("desktop.ini"),
        QStringLiteral("Desktop.ini"),
        QStringLiteral("DESKTOP.INI"),
    };
    for (const QString &iniName : kDesktopIniNames) {
        const QString iniPath = dirPath + QLatin1Char('/') + iniName;
        if (!fastReadableFile(iniPath)) continue;

        QFile f(iniPath);
        if (!f.open(QIODevice::ReadOnly)) continue;
        const QString text = decodeIniBytes(f.read(65536));

        bool inShellSection = false;
        QString iconResource;
        QString iconFile;
        const QStringList lines = text.split(QLatin1Char('\n'));
        for (QString line : lines) {
            line = line.trimmed();
            if (line.isEmpty() || line.startsWith(QLatin1Char(';')) || line.startsWith(QLatin1Char('#'))) {
                continue;
            }
            if (line.startsWith(QLatin1Char('[')) && line.endsWith(QLatin1Char(']'))) {
                const QString sec = line.mid(1, line.size() - 2).trimmed();
                inShellSection = (sec.compare(QStringLiteral(".ShellClassInfo"), Qt::CaseInsensitive) == 0);
                continue;
            }
            if (!inShellSection) continue;
            const int eq = line.indexOf(QLatin1Char('='));
            if (eq <= 0) continue;
            const QString key = line.left(eq).trimmed();
            const QString val = line.mid(eq + 1).trimmed();
            if (key.compare(QStringLiteral("IconResource"), Qt::CaseInsensitive) == 0 && iconResource.isEmpty()) {
                iconResource = val;
            } else if (key.compare(QStringLiteral("IconFile"), Qt::CaseInsensitive) == 0 && iconFile.isEmpty()) {
                iconFile = val;
            }
        }

        if (!iconResource.isEmpty()) {
            const QString resolved = resolveIconSpecToFile(dirPath, iconResource, true);
            if (!resolved.isEmpty()) return resolved;
        }
        if (!iconFile.isEmpty()) {
            const QString resolved = resolveIconSpecToFile(dirPath, iconFile, true);
            if (!resolved.isEmpty()) return resolved;
        }
        break;
    }

    // 2. KDE / FreeDesktop .directory ([Desktop Entry] -> Icon)
    const QString dotDirPath = dirPath + QStringLiteral("/.directory");
    if (fastReadableFile(dotDirPath)) {
        QFile f(dotDirPath);
        if (f.open(QIODevice::ReadOnly)) {
            const QString text = decodeIniBytes(f.read(65536));
            bool inDesktopEntry = false;
            const QStringList lines = text.split(QLatin1Char('\n'));
            for (QString line : lines) {
                line = line.trimmed();
                if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) continue;
                if (line.startsWith(QLatin1Char('[')) && line.endsWith(QLatin1Char(']'))) {
                    const QString sec = line.mid(1, line.size() - 2).trimmed();
                    inDesktopEntry = (sec == QStringLiteral("Desktop Entry"));
                    continue;
                }
                if (!inDesktopEntry) continue;
                const int eq = line.indexOf(QLatin1Char('='));
                if (eq <= 0) continue;
                const QString key = line.left(eq).trimmed();
                if (key == QStringLiteral("Icon")) {
                    const QString val = line.mid(eq + 1).trimmed();
                    const QString resolved = resolveIconSpecToFile(dirPath, val, false);
                    if (!resolved.isEmpty()) return resolved;
                    break;
                }
            }
        }
    }

    return QString();
}

FileEntry AsyncDirLoader::buildEntry(const QString &fullPath, const QString &name) {
    FileEntry e;
    e.name = name;
    e.path = fullPath;
    e.isHidden = isHiddenEntry(fullPath, name);

#ifdef Q_OS_LINUX
    struct statx lstx{};
    const QByteArray nativePath = QFile::encodeName(fullPath);
    constexpr unsigned int kMask = STATX_BASIC_STATS | STATX_BTIME;
    if (::statx(AT_FDCWD, nativePath.constData(), AT_SYMLINK_NOFOLLOW, kMask, &lstx) == 0) {
        e.isSymlink = S_ISLNK(lstx.stx_mode);
        struct statx stx = lstx;
        if (e.isSymlink) {
            struct statx targetStx{};
            if (::statx(AT_FDCWD, nativePath.constData(), 0, kMask, &targetStx) == 0) {
                stx = targetStx;
            }
        }
        e.isDir = S_ISDIR(stx.stx_mode);
        e.size = e.isDir ? 0 : static_cast<qint64>(stx.stx_size);
        e.modifiedMs = static_cast<qint64>(stx.stx_mtime.tv_sec) * 1000LL +
                       static_cast<qint64>(stx.stx_mtime.tv_nsec) / 1000000LL;
        if (stx.stx_mask & STATX_BTIME) {
            e.createdMs = static_cast<qint64>(stx.stx_btime.tv_sec) * 1000LL +
                          static_cast<qint64>(stx.stx_btime.tv_nsec) / 1000000LL;
        } else {
            e.createdMs = static_cast<qint64>(stx.stx_ctime.tv_sec) * 1000LL +
                          static_cast<qint64>(stx.stx_ctime.tv_nsec) / 1000000LL;
        }
        e.accessedMs = static_cast<qint64>(stx.stx_atime.tv_sec) * 1000LL +
                       static_cast<qint64>(stx.stx_atime.tv_nsec) / 1000000LL;
        e.permissionsOctal = static_cast<quint32>(stx.stx_mode & 07777);
        e.permissionsText = formatPermissions(e.permissionsOctal);
        e.isExecutable = !e.isDir && !S_ISLNK(stx.stx_mode) && ((stx.stx_mode & 0111) != 0);
        e.owner = QFileInfo(fullPath).owner();
    }
#elif defined(Q_OS_UNIX)
    struct stat lst{};
    const QByteArray nativePath = QFile::encodeName(fullPath);
    if (::lstat(nativePath.constData(), &lst) == 0) {
        e.isSymlink = S_ISLNK(lst.st_mode);
        struct stat st = lst;
        if (e.isSymlink) {
            struct stat targetSt{};
            if (::stat(nativePath.constData(), &targetSt) == 0) {
                st = targetSt;
            }
        }
        e.isDir = S_ISDIR(st.st_mode);
        e.size = e.isDir ? 0 : static_cast<qint64>(st.st_size);
        e.modifiedMs = static_cast<qint64>(st.st_mtim.tv_sec) * 1000LL +
                       static_cast<qint64>(st.st_mtim.tv_nsec) / 1000000LL;
        e.createdMs = static_cast<qint64>(st.st_ctim.tv_sec) * 1000LL +
                      static_cast<qint64>(st.st_ctim.tv_nsec) / 1000000LL;
        e.accessedMs = static_cast<qint64>(st.st_atim.tv_sec) * 1000LL +
                       static_cast<qint64>(st.st_atim.tv_nsec) / 1000000LL;
        e.permissionsOctal = static_cast<quint32>(st.st_mode & 07777);
        e.permissionsText = formatPermissions(e.permissionsOctal);
        e.isExecutable = !e.isDir && !S_ISLNK(st.st_mode) && ((st.st_mode & 0111) != 0);
        e.owner = QFileInfo(fullPath).owner();
    }
#else
    QFileInfo fi(fullPath);
    e.isDir = fi.isDir();
    e.isSymlink = fi.isSymLink();
    e.size = e.isDir ? 0 : fi.size();
    e.modifiedMs = fi.lastModified().toMSecsSinceEpoch();
    e.createdMs = fi.birthTime().isValid() ? fi.birthTime().toMSecsSinceEpoch() : e.modifiedMs;
    e.isExecutable = fi.isExecutable();
#endif

    if (!e.isDir) {
        const int dot = name.lastIndexOf(QLatin1Char('.'));
        if (dot > 0 && dot + 1 < name.size()) {
            e.extension = name.mid(dot + 1).toLower();
        }
    }

    e.iconKind = classifyIconKind(e.isDir, e.extension, e.isExecutable);
    e.typeDescription = friendlyTypeDescription(e.isDir, e.extension, e.iconKind);
    if (e.isDir) {
        const QString customIcon = resolveFolderIcon(fullPath);
        if (!customIcon.isEmpty()) {
            e.customIconPath = customIcon;
            e.customIconMtimeMs = QFileInfo(customIcon).lastModified().toMSecsSinceEpoch();
            e.hasThumbnail = true;
        }
    } else {
        e.hasThumbnail = (e.iconKind == QStringLiteral("image") ||
                          e.iconKind == QStringLiteral("video") ||
                          e.iconKind == QStringLiteral("audio"));
    }
    return e;
}

quint64 AsyncDirLoader::loadDirectory(const QString &path, bool showHidden) {
    const quint64 gen = m_generation.fetch_add(1, std::memory_order_relaxed) + 1;
    const QString cleanPath = QDir::cleanPath(path);

    m_pool.start([this, gen, cleanPath, showHidden]() {
        if (m_generation.load(std::memory_order_relaxed) != gen) {
            return;
        }

        constexpr int kBatchSize = 256;
        QVector<FileEntry> batch;
        batch.reserve(kBatchSize);
        int totalCount = 0;

#ifdef Q_OS_UNIX
        const QByteArray nativeDir = QFile::encodeName(cleanPath);
        DIR *dir = ::opendir(nativeDir.constData());
        if (!dir) {
            emit loadFinished(gen, 0, QStringLiteral("Cannot open directory: %1").arg(cleanPath));
            return;
        }

        const bool isRoot = (cleanPath == QStringLiteral("/"));
        struct dirent *ent = nullptr;
        while ((ent = ::readdir(dir)) != nullptr) {
            if (m_generation.load(std::memory_order_relaxed) != gen) {
                ::closedir(dir);
                return;
            }
            const char *dname = ent->d_name;
            if (dname[0] == '.' && (dname[1] == '\0' || (dname[1] == '.' && dname[2] == '\0'))) {
                continue;
            }
            const QString name = QFile::decodeName(dname);
            const QString fullPath = isRoot ? (QStringLiteral("/") + name)
                                            : (cleanPath + QLatin1Char('/') + name);
            if (!showHidden && isHiddenEntry(fullPath, name)) {
                continue;
            }
            batch.append(buildEntry(fullPath, name));
            ++totalCount;

            if (batch.size() >= kBatchSize) {
                emit batchReady(gen, batch);
                batch.clear();
                batch.reserve(kBatchSize);
            }
        }
        ::closedir(dir);
#else
        QDir dir(cleanPath);
        if (!dir.exists()) {
            emit loadFinished(gen, 0, QStringLiteral("Directory does not exist: %1").arg(cleanPath));
            return;
        }
        QDir::Filters filters = QDir::AllEntries | QDir::NoDotAndDotDot | QDir::System;
        if (showHidden) filters |= QDir::Hidden;
        const QFileInfoList entries = dir.entryInfoList(filters, QDir::NoSort);
        for (const QFileInfo &fi : entries) {
            if (m_generation.load(std::memory_order_relaxed) != gen) return;
            batch.append(buildEntry(fi.filePath(), fi.fileName()));
            ++totalCount;
            if (batch.size() >= kBatchSize) {
                emit batchReady(gen, batch);
                batch.clear();
            }
        }
#endif

        if (!batch.isEmpty() && m_generation.load(std::memory_order_relaxed) == gen) {
            emit batchReady(gen, batch);
        }
        if (m_generation.load(std::memory_order_relaxed) == gen) {
            emit loadFinished(gen, totalCount, QString());
        }
    });

    return gen;
}

} // namespace winex
