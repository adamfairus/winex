#include "platform/PlatformBridge.h"
#include "fs/AsyncDirLoader.h"
#include "fs/DriveMonitor.h"

#include <QClipboard>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMimeData>
#include <QMimeDatabase>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QThreadPool>
#include <QTimeZone>
#include <QUrl>
#include <algorithm>
#include <cmath>

#ifdef Q_OS_UNIX
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#ifdef Q_OS_LINUX
#include <sys/xattr.h>
#endif

namespace winex {

namespace {

QString formatByteCountWithSeparators(qint64 bytes) {
    return QLocale::c().toString(bytes);
}

QString formatLongWinDate(qint64 ms) {
    if (ms <= 0) return QStringLiteral("Unavailable");
    return QLocale::c().toString(QDateTime::fromMSecsSinceEpoch(ms), QStringLiteral("dddd, dd MMMM yyyy, HH:mm:ss"));
}

QString formatDurationHms(double seconds) {
    if (seconds <= 0.0 || std::isnan(seconds)) return QString();
    const qint64 total = static_cast<qint64>(std::llround(seconds));
    const qint64 h = total / 3600;
    const qint64 m = (total % 3600) / 60;
    const qint64 s = total % 60;
    return QStringLiteral("%1:%2:%3")
        .arg(h, 2, 10, QLatin1Char('0'))
        .arg(m, 2, 10, QLatin1Char('0'))
        .arg(s, 2, 10, QLatin1Char('0'));
}

bool isSafeDesktopId(const QString &desktopId) {
    if (desktopId.isEmpty() || !desktopId.endsWith(QStringLiteral(".desktop"))) return false;
    if (desktopId.contains(QLatin1Char('/')) || desktopId.contains(QLatin1Char('\\')) ||
        desktopId.contains(QStringLiteral("..")) || desktopId.contains(QChar(0))) {
        return false;
    }
    return true;
}

QString shellSingleQuote(const QString &s) {
    QString escaped = s;
    escaped.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
    return QLatin1Char('\'') + escaped + QLatin1Char('\'');
}

bool isShellProgram(const QString &program) {
    const QString base = QFileInfo(program).fileName().toLower();
    return base == QStringLiteral("sh") || base == QStringLiteral("bash") ||
           base == QStringLiteral("dash") || base == QStringLiteral("zsh") ||
           base == QStringLiteral("fish") || base == QStringLiteral("ash");
}

bool waitProcessCancelable(QProcess &proc, const std::atomic<bool> &shuttingDown, int timeoutMs,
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

QString resolveOpensWith(const QString &path, bool isDir) {
    if (isDir) return QStringLiteral("File Explorer (WinEx)");
    QMimeDatabase db;
    const QMimeType mime = db.mimeTypeForFile(path);
    if (!mime.isValid()) return QStringLiteral("Default Application");

    QString desktopId;
    QFile mf(QDir::homePath() + QStringLiteral("/.config/mimeapps.list"));
    if (mf.open(QIODevice::ReadOnly | QIODevice::Text)) {
        bool inDef = false;
        while (!mf.atEnd()) {
            const QString line = QString::fromUtf8(mf.readLine()).trimmed();
            if (line.startsWith(QLatin1Char('['))) {
                inDef = (line == QStringLiteral("[Default Applications]"));
                continue;
            }
            if (inDef && line.startsWith(mime.name() + QLatin1Char('='))) {
                desktopId = line.mid(mime.name().size() + 1).split(QLatin1Char(';'), Qt::SkipEmptyParts).value(0).trimmed();
                if (!desktopId.isEmpty()) break;
            }
        }
    }
    if (desktopId.isEmpty()) {
        QProcess proc;
        proc.start(QStringLiteral("xdg-mime"), {QStringLiteral("query"), QStringLiteral("default"), mime.name()});
        if (proc.waitForFinished(1500) && proc.exitCode() == 0) {
            desktopId = QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
        }
    }
    if (!isSafeDesktopId(desktopId)) return QStringLiteral("Default Application");

    const QStringList searchDirs = {
        QDir::homePath() + QStringLiteral("/.local/share/applications"),
        QDir::homePath() + QStringLiteral("/.local/share/flatpak/exports/share/applications"),
        QStringLiteral("/usr/local/share/applications"),
        QStringLiteral("/usr/share/applications"),
        QStringLiteral("/var/lib/flatpak/exports/share/applications"),
    };
    for (const QString &dir : searchDirs) {
        QFile f(dir + QLatin1Char('/') + desktopId);
        if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
            while (!f.atEnd()) {
                const QString line = QString::fromUtf8(f.readLine()).trimmed();
                if (line.startsWith(QStringLiteral("Name="))) {
                    return line.mid(5).trimmed();
                }
            }
        }
    }
    return desktopId.endsWith(QStringLiteral(".desktop")) ? desktopId.chopped(8) : desktopId;
}

QString detailedTypeOfFile(const FileEntry &e, const QString &path) {
    if (e.isDir) return QStringLiteral("File folder");
    QMimeDatabase db;
    const QMimeType mime = db.mimeTypeForFile(path);
    const QString extSuffix = e.extension.isEmpty() ? QString() : QStringLiteral(" (.%1)").arg(e.extension);
    if (mime.isValid() && !mime.comment().isEmpty()) {
        if (!e.extension.isEmpty()) {
            return QStringLiteral("%1 - %2%3").arg(e.extension.toUpper(), mime.comment(), extSuffix);
        }
        return mime.comment();
    }
    return e.typeDescription + extSuffix;
}

QString firstNonEmpty(const QJsonObject &obj, const QStringList &keys) {
    for (const QString &k : keys) {
        if (obj.contains(k)) {
            const QJsonValue v = obj.value(k);
            if (v.isArray()) {
                QStringList parts;
                for (const QJsonValue &el : v.toArray()) {
                    const QString s = el.toVariant().toString().trimmed();
                    if (!s.isEmpty()) parts.append(s);
                }
                if (!parts.isEmpty()) return parts.join(QStringLiteral("; "));
            } else {
                const QString s = v.toVariant().toString().trimmed();
                if (!s.isEmpty() && s != QStringLiteral("0000:00:00 00:00:00")) return s;
            }
        }
    }
    return QString();
}

QString formatExifDateToWin(const QString &raw, bool assumeUtc = false) {
    if (raw.isEmpty() || raw.startsWith(QStringLiteral("0000"))) return QString();
    QString s = raw.trimmed();
    if (s.size() >= 10 && s.at(4) == QLatin1Char(':') && s.at(7) == QLatin1Char(':')) {
        s[4] = QLatin1Char('-');
        s[7] = QLatin1Char('-');
    }
    const bool hasOffset = s.endsWith(QLatin1Char('Z')) ||
                           (s.size() >= 20 && (s.at(19) == QLatin1Char('+') || s.at(19) == QLatin1Char('-')));
    QDateTime dt;
    if (hasOffset) {
        dt = QDateTime::fromString(s, Qt::ISODate);
    } else {
        dt = QDateTime::fromString(s.left(19), QStringLiteral("yyyy-MM-dd HH:mm:ss"));
        if (dt.isValid()) {
            dt.setTimeZone(assumeUtc ? QTimeZone::utc() : QTimeZone::systemTimeZone());
        }
    }
    if (!dt.isValid()) return raw;
    return dt.toLocalTime().toString(QStringLiteral("dd/MM/yyyy HH:mm"));
}

QVariantMap makeDetailRow(const QString &label, const QString &value,
                          const QString &editKey = QString(), bool isRating = false) {
    return {
        {QStringLiteral("label"), label},
        {QStringLiteral("value"), value},
        {QStringLiteral("editKey"), editKey},
        {QStringLiteral("editable"), !editKey.isEmpty()},
        {QStringLiteral("isRating"), isRating},
    };
}

QVariantMap makeSection(const QString &title, const QVariantList &rows) {
    return {
        {QStringLiteral("title"), title},
        {QStringLiteral("rows"), rows},
    };
}

} // namespace

PlatformBridge::PlatformBridge(QObject *parent)
    : QObject(parent) {
    m_pool.setMaxThreadCount(2);
    if (QClipboard *cb = QGuiApplication::clipboard()) {
        connect(cb, &QClipboard::dataChanged, this, &PlatformBridge::clipboardChanged);
    }
}

PlatformBridge::~PlatformBridge() {
    m_shuttingDown.store(true, std::memory_order_relaxed);
    m_pool.clear();
    m_pool.waitForDone();
}

bool PlatformBridge::isHyprland() const {
    return !qEnvironmentVariableIsEmpty("HYPRLAND_INSTANCE_SIGNATURE");
}

QString PlatformBridge::homePath() const {
    return QDir::homePath();
}

QString PlatformBridge::userName() const {
    return qEnvironmentVariable("USER", qEnvironmentVariable("USERNAME", QStringLiteral("user")));
}

void PlatformBridge::copyFilesToClipboard(const QStringList &paths, bool isCut) {
    if (paths.isEmpty()) return;
    m_lastClipboardPaths = paths;
    m_lastClipboardCut = isCut;

    if (QClipboard *cb = QGuiApplication::clipboard()) {
        auto *mime = new QMimeData();
        QList<QUrl> urls;
        QByteArray gnomePayload = isCut ? "cut" : "copy";
        for (const QString &p : paths) {
            const QUrl u = QUrl::fromLocalFile(p);
            urls.append(u);
            gnomePayload.append('\n');
            gnomePayload.append(u.toEncoded());
        }
        mime->setUrls(urls);
        mime->setData(QStringLiteral("x-special/gnome-copied-files"), gnomePayload);
        mime->setData(QStringLiteral("application/x-kde-cutselection"), isCut ? "1" : "0");
        cb->setMimeData(mime);
    }
    emit clipboardChanged();
}

bool PlatformBridge::hasClipboardFiles() const {
    return !readClipboardFiles().value(QStringLiteral("paths")).toStringList().isEmpty();
}

bool PlatformBridge::clipboardIsCut() const {
    return readClipboardFiles().value(QStringLiteral("isCut")).toBool();
}

QVariantMap PlatformBridge::readClipboardFiles() const {
    QStringList paths;
    bool isCut = false;

    bool hasAnyClipboardData = false;
    if (const QClipboard *cb = QGuiApplication::clipboard()) {
        if (const QMimeData *mime = cb->mimeData()) {
            hasAnyClipboardData = !mime->formats().isEmpty();
            if (mime->hasFormat(QStringLiteral("x-special/gnome-copied-files"))) {
                const QList<QByteArray> lines = mime->data(QStringLiteral("x-special/gnome-copied-files")).split('\n');
                if (!lines.isEmpty()) {
                    isCut = (lines.first().trimmed() == "cut");
                    for (int i = 1; i < lines.size(); ++i) {
                        const QUrl u = QUrl::fromEncoded(lines.at(i).trimmed());
                        if (u.isLocalFile()) paths.append(u.toLocalFile());
                    }
                }
            }
            if (paths.isEmpty() && mime->hasUrls()) {
                for (const QUrl &u : mime->urls()) {
                    if (u.isLocalFile()) paths.append(u.toLocalFile());
                }
                if (mime->hasFormat(QStringLiteral("application/x-kde-cutselection"))) {
                    isCut = (mime->data(QStringLiteral("application/x-kde-cutselection")).trimmed() == "1");
                }
            }
        }
    }

    if (paths.isEmpty() && !hasAnyClipboardData && !m_lastClipboardPaths.isEmpty()) {
        paths = m_lastClipboardPaths;
        isCut = m_lastClipboardCut;
    }

    return {
        {QStringLiteral("paths"), paths},
        {QStringLiteral("isCut"), isCut},
    };
}

void PlatformBridge::copyTextToClipboard(const QString &text) {
    m_lastClipboardPaths.clear();
    m_lastClipboardCut = false;
    if (QClipboard *cb = QGuiApplication::clipboard()) {
        cb->setText(text);
    }
    emit clipboardChanged();
}

void PlatformBridge::copyPathsAsText(const QStringList &paths) {
    QStringList quoted;
    quoted.reserve(paths.size());
    for (const QString &p : paths) {
        quoted.append(QStringLiteral("\"%1\"").arg(p));
    }
    copyTextToClipboard(quoted.join(QLatin1Char('\n')));
}

bool PlatformBridge::openFile(const QString &path) {
    if (QProcess::startDetached(QStringLiteral("xdg-open"), {path})) {
        return true;
    }
    return QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

bool PlatformBridge::openInTerminal(const QString &dirPath) {
    const QString target = QDir(dirPath).exists() ? dirPath : QDir::homePath();

    struct TermSpec {
        const char *bin;
        QStringList args;
    };
    const QVector<TermSpec> terms = {
        {"ghostty", {QStringLiteral("--working-directory=") + target}},
        {"kitty", {QStringLiteral("--directory"), target}},
        {"alacritty", {QStringLiteral("--working-directory"), target}},
        {"foot", {QStringLiteral("--working-directory"), target}},
        {"wezterm", {QStringLiteral("start"), QStringLiteral("--cwd"), target}},
        {"konsole", {QStringLiteral("--workdir"), target}},
        {"gnome-terminal", {QStringLiteral("--working-directory=") + target}},
        {"x-terminal-emulator", {}},
    };

    for (const TermSpec &t : terms) {
        const QString exe = QStandardPaths::findExecutable(QLatin1String(t.bin));
        if (!exe.isEmpty()) {
            if (QProcess::startDetached(exe, t.args, target)) {
                return true;
            }
        }
    }
    return false;
}

QVariantMap PlatformBridge::inspectProperties(const QString &path) const {
    QFileInfo fi(path);
    const QString absPath = fi.absoluteFilePath();
    const FileEntry e = AsyncDirLoader::buildEntry(absPath, fi.fileName());

    qint64 sizeOnDisk = e.size;
    qint64 createdMs = e.createdMs;
    qint64 modifiedMs = e.modifiedMs;
    qint64 accessedMs = fi.lastRead().toMSecsSinceEpoch();
    bool isReadOnly = false;

#ifdef Q_OS_UNIX
    const QByteArray native = QFile::encodeName(absPath);
    struct stat st{};
    if (::stat(native.constData(), &st) == 0) {
        sizeOnDisk = static_cast<qint64>(st.st_blocks) * 512LL;
        accessedMs = static_cast<qint64>(st.st_atim.tv_sec) * 1000LL +
                     static_cast<qint64>(st.st_atim.tv_nsec) / 1000000LL;
        isReadOnly = ((st.st_mode & 0200) == 0);
    }
#ifdef STATX_BTIME
    struct statx stx{};
    if (::statx(AT_FDCWD, native.constData(), 0, STATX_BTIME | STATX_MTIME | STATX_ATIME | STATX_BLOCKS, &stx) == 0) {
        if (stx.stx_mask & STATX_BTIME) {
            createdMs = static_cast<qint64>(stx.stx_btime.tv_sec) * 1000LL +
                        static_cast<qint64>(stx.stx_btime.tv_nsec) / 1000000LL;
        }
        if (stx.stx_mask & STATX_BLOCKS) {
            sizeOnDisk = static_cast<qint64>(stx.stx_blocks) * 512LL;
        }
    }
#endif
#endif

    const QString sizeFull = e.isDir
        ? QStringLiteral("Calculating...")
        : QStringLiteral("%1 (%2 bytes)").arg(DriveMonitor::formatBytes(e.size), formatByteCountWithSeparators(e.size));
    const QString diskFull = e.isDir
        ? QStringLiteral("Calculating...")
        : QStringLiteral("%1 (%2 bytes)").arg(DriveMonitor::formatBytes(sizeOnDisk), formatByteCountWithSeparators(sizeOnDisk));

    const int mode = static_cast<int>(e.permissionsOctal & 0777);
    QString customThumbUrl;
    if (!e.customIconPath.isEmpty()) {
        const QString b64 = QString::fromLatin1(
            e.customIconPath.toUtf8().toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
        customThumbUrl = QStringLiteral("image://thumb/b64/%1?m=%2").arg(b64).arg(e.customIconMtimeMs);
    }

    return {
        {QStringLiteral("name"), e.name},
        {QStringLiteral("baseName"), baseNameWithoutExtension(e.name, e.isDir)},
        {QStringLiteral("extension"), e.extension},
        {QStringLiteral("path"), absPath},
        {QStringLiteral("location"), fi.absolutePath()},
        {QStringLiteral("typeDescription"), e.typeDescription},
        {QStringLiteral("typeOfFile"), detailedTypeOfFile(e, absPath)},
        {QStringLiteral("opensWith"), resolveOpensWith(absPath, e.isDir)},
        {QStringLiteral("iconKind"), e.iconKind},
        {QStringLiteral("hasCustomIcon"), !customThumbUrl.isEmpty()},
        {QStringLiteral("thumbnailUrl"), customThumbUrl},
        {QStringLiteral("isDir"), e.isDir},
        {QStringLiteral("isSymlink"), e.isSymlink},
        {QStringLiteral("symlinkTarget"), e.isSymlink ? fi.symLinkTarget() : QString()},
        {QStringLiteral("size"), e.size},
        {QStringLiteral("sizeOnDisk"), sizeOnDisk},
        {QStringLiteral("sizeText"), sizeFull},
        {QStringLiteral("sizeOnDiskText"), diskFull},
        {QStringLiteral("createdText"), formatLongWinDate(createdMs)},
        {QStringLiteral("modifiedText"), formatLongWinDate(modifiedMs)},
        {QStringLiteral("accessedText"), formatLongWinDate(accessedMs)},
        {QStringLiteral("isReadOnly"), isReadOnly},
        {QStringLiteral("isHidden"), e.isHidden},
        {QStringLiteral("canToggleHidden"), AsyncDirLoader::supportsDosHiddenAttr(absPath)},
        {QStringLiteral("permissionsText"), e.permissionsText},
        {QStringLiteral("permissionsOctal"), mode},
        {QStringLiteral("permissionsOctalString"), QString::number(mode, 8).rightJustified(3, QLatin1Char('0'))},
        {QStringLiteral("owner"), fi.owner()},
        {QStringLiteral("group"), fi.group()},
    };
}

void PlatformBridge::calculateFolderSizeAsync(const QString &path) {
    m_pool.start([this, path]() {
        qint64 totalBytes = 0;
        int files = 0;
        int folders = 0;
        QDirIterator it(path, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                        QDirIterator::Subdirectories);
        while (it.hasNext()) {
            if (m_shuttingDown.load(std::memory_order_relaxed)) return;
            it.next();
            const QFileInfo fi = it.fileInfo();
            if (fi.isSymLink()) continue;
            if (fi.isDir()) {
                ++folders;
            } else {
                ++files;
                totalBytes += fi.size();
            }
        }
        emit folderSizeCalculated(path, totalBytes, files, folders);
    });
}

void PlatformBridge::inspectMediaDetailsAsync(const QString &path) {
    m_pool.start([this, path]() {
        if (m_shuttingDown.load(std::memory_order_relaxed)) return;
        QFileInfo fi(path);
        const QString absPath = fi.absoluteFilePath();
        const FileEntry entry = AsyncDirLoader::buildEntry(absPath, fi.fileName());
        const QVariantMap baseProps = inspectProperties(absPath);

        // 1. Run exiftool -j -api LargeFileSupport=1 -- <absPath>
        QJsonObject exifObj;
        const QString exifExe = QStandardPaths::findExecutable(QStringLiteral("exiftool"));
        if (!exifExe.isEmpty() && !entry.isDir) {
            QProcess p;
            p.start(exifExe, {QStringLiteral("-j"), QStringLiteral("-api"), QStringLiteral("LargeFileSupport=1"), QStringLiteral("--"), absPath});
            QByteArray outBuf;
            if (waitProcessCancelable(p, m_shuttingDown, 8000, &outBuf) &&
                p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0) {
                const QJsonDocument doc = QJsonDocument::fromJson(outBuf);
                if (doc.isArray() && !doc.array().isEmpty()) {
                    exifObj = doc.array().first().toObject();
                }
            }
        }
        if (m_shuttingDown.load(std::memory_order_relaxed)) return;

        // 2. Run ffprobe for Video/Audio streams
        QJsonObject probeFormat;
        QJsonObject videoStream;
        QJsonObject audioStream;
        const QString ffprobeExe = QStandardPaths::findExecutable(QStringLiteral("ffprobe"));
        if (!ffprobeExe.isEmpty() && (entry.iconKind == QStringLiteral("video") || entry.iconKind == QStringLiteral("audio"))) {
            QProcess p;
            p.start(ffprobeExe, {
                QStringLiteral("-v"), QStringLiteral("quiet"),
                QStringLiteral("-print_format"), QStringLiteral("json"),
                QStringLiteral("-show_format"), QStringLiteral("-show_streams"),
                QStringLiteral("-i"), absPath
            });
            QByteArray outBuf;
            if (waitProcessCancelable(p, m_shuttingDown, 8000, &outBuf) &&
                p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0) {
                const QJsonDocument doc = QJsonDocument::fromJson(outBuf);
                if (doc.isObject()) {
                    const QJsonObject root = doc.object();
                    probeFormat = root.value(QStringLiteral("format")).toObject();
                    for (const QJsonValue &sv : root.value(QStringLiteral("streams")).toArray()) {
                        const QJsonObject s = sv.toObject();
                        const QString type = s.value(QStringLiteral("codec_type")).toString();
                        const int attached = s.value(QStringLiteral("disposition")).toObject().value(QStringLiteral("attached_pic")).toInt();
                        if (type == QStringLiteral("video") && attached == 0 && videoStream.isEmpty()) {
                            videoStream = s;
                        } else if (type == QStringLiteral("audio") && audioStream.isEmpty()) {
                            audioStream = s;
                        }
                    }
                }
            }
        }
        if (m_shuttingDown.load(std::memory_order_relaxed)) return;

        const QJsonObject formatTags = probeFormat.value(QStringLiteral("tags")).toObject();
        auto pickMeta = [&](const QStringList &exifKeys, const QStringList &ffKeys) -> QString {
            const QString a = firstNonEmpty(exifObj, exifKeys);
            if (!a.isEmpty()) return a;
            return firstNonEmpty(formatTags, ffKeys);
        };

        const bool isMediaEditable = !entry.isDir && (entry.iconKind == QStringLiteral("video") ||
                                                      entry.iconKind == QStringLiteral("audio") ||
                                                      entry.iconKind == QStringLiteral("image"));

        QVariantList sections;

        // Description section (matches Windows 11 Details tab)
        if (!entry.isDir) {
            const QString titleVal = pickMeta({QStringLiteral("Title"), QStringLiteral("ItemListTitle")},
                                              {QStringLiteral("title"), QStringLiteral("TITLE")});
            const QString subtitleVal = pickMeta({QStringLiteral("Subtitle"), QStringLiteral("Headline")},
                                                 {QStringLiteral("subtitle")});
            const QString ratingVal = firstNonEmpty(exifObj, {QStringLiteral("Rating")});
            const QString tagsVal = pickMeta({QStringLiteral("Category"), QStringLiteral("Subject"), QStringLiteral("Keywords"), QStringLiteral("XPKeywords")},
                                             {QStringLiteral("keywords")});
            const QString commentVal = pickMeta({QStringLiteral("Comment"), QStringLiteral("Description"), QStringLiteral("XPComment")},
                                                {QStringLiteral("comment"), QStringLiteral("description")});

            QVariantList descRows;
            descRows.append(makeDetailRow(QStringLiteral("Title"), titleVal, isMediaEditable ? QStringLiteral("title") : QString()));
            descRows.append(makeDetailRow(QStringLiteral("Subtitle"), subtitleVal, isMediaEditable ? QStringLiteral("subtitle") : QString()));
            descRows.append(makeDetailRow(QStringLiteral("Rating"), ratingVal, QString(), true));
            descRows.append(makeDetailRow(QStringLiteral("Tags"), tagsVal, isMediaEditable ? QStringLiteral("tags") : QString()));
            descRows.append(makeDetailRow(QStringLiteral("Comments"), commentVal, isMediaEditable ? QStringLiteral("comments") : QString()));
            sections.append(makeSection(QStringLiteral("Description"), descRows));
        }

        // Video section
        if (entry.iconKind == QStringLiteral("video")) {
            const double durSec = probeFormat.value(QStringLiteral("duration")).toString().toDouble();
            const int width = videoStream.value(QStringLiteral("width")).toInt(exifObj.value(QStringLiteral("ImageWidth")).toInt());
            const int height = videoStream.value(QStringLiteral("height")).toInt(exifObj.value(QStringLiteral("ImageHeight")).toInt());
            const qint64 vRate = videoStream.value(QStringLiteral("bit_rate")).toString().toLongLong();
            const qint64 tRate = probeFormat.value(QStringLiteral("bit_rate")).toString().toLongLong();

            QString fpsText;
            const QString fpsStr = videoStream.value(QStringLiteral("avg_frame_rate")).toString();
            const QStringList fpsParts = fpsStr.split(QLatin1Char('/'));
            if (fpsParts.size() == 2 && fpsParts[1].toDouble() > 0.0) {
                const double fps = fpsParts[0].toDouble() / fpsParts[1].toDouble();
                fpsText = QStringLiteral("%1 frames/second").arg(QString::number(fps, 'f', 2));
            } else {
                const QString exFps = firstNonEmpty(exifObj, {QStringLiteral("VideoFrameRate")});
                if (!exFps.isEmpty()) fpsText = exFps + QStringLiteral(" frames/second");
            }

            QVariantList vRows;
            vRows.append(makeDetailRow(QStringLiteral("Length"), durSec > 0 ? formatDurationHms(durSec) : firstNonEmpty(exifObj, {QStringLiteral("Duration")})));
            vRows.append(makeDetailRow(QStringLiteral("Frame width"), width > 0 ? QString::number(width) : QString()));
            vRows.append(makeDetailRow(QStringLiteral("Frame height"), height > 0 ? QString::number(height) : QString()));
            vRows.append(makeDetailRow(QStringLiteral("Data rate"), vRate > 0 ? QStringLiteral("%1kbps").arg(vRate / 1000) : QString()));
            vRows.append(makeDetailRow(QStringLiteral("Total bitrate"), tRate > 0 ? QStringLiteral("%1kbps").arg(tRate / 1000) : QString()));
            vRows.append(makeDetailRow(QStringLiteral("Frame rate"), fpsText));
            sections.append(makeSection(QStringLiteral("Video"), vRows));
        }

        // Audio section
        if (entry.iconKind == QStringLiteral("video") || entry.iconKind == QStringLiteral("audio")) {
            const qint64 aRate = audioStream.value(QStringLiteral("bit_rate")).toString().toLongLong();
            const int ch = audioStream.value(QStringLiteral("channels")).toInt(exifObj.value(QStringLiteral("AudioChannels")).toInt());
            int sr = audioStream.value(QStringLiteral("sample_rate")).toString().toInt();
            if (sr <= 0) sr = exifObj.value(QStringLiteral("AudioSampleRate")).toInt();
            QString chText;
            if (ch == 1) chText = QStringLiteral("1 (mono)");
            else if (ch == 2) chText = QStringLiteral("2 (stereo)");
            else if (ch > 2) chText = QString::number(ch);

            QVariantList aRows;
            if (entry.iconKind == QStringLiteral("audio")) {
                const double durSec = probeFormat.value(QStringLiteral("duration")).toString().toDouble();
                aRows.append(makeDetailRow(QStringLiteral("Length"), durSec > 0 ? formatDurationHms(durSec) : firstNonEmpty(exifObj, {QStringLiteral("Duration")})));
            }
            aRows.append(makeDetailRow(QStringLiteral("Bit rate"), aRate > 0 ? QStringLiteral("%1kbps").arg(aRate / 1000) : QString()));
            aRows.append(makeDetailRow(QStringLiteral("Channels"), chText));
            aRows.append(makeDetailRow(QStringLiteral("Audio sample rate"), sr > 0 ? QStringLiteral("%1 kHz").arg(QString::number(sr / 1000.0, 'f', 3)) : QString()));
            sections.append(makeSection(QStringLiteral("Audio"), aRows));
        }

        // Image section
        if (entry.iconKind == QStringLiteral("image")) {
            const int w = exifObj.value(QStringLiteral("ImageWidth")).toInt();
            const int h = exifObj.value(QStringLiteral("ImageHeight")).toInt();
            const QString dateTaken = formatExifDateToWin(firstNonEmpty(exifObj, {QStringLiteral("DateTimeOriginal"), QStringLiteral("CreateDate")}));
            QVariantList iRows;
            iRows.append(makeDetailRow(QStringLiteral("Date taken"), dateTaken, QStringLiteral("date_taken")));
            iRows.append(makeDetailRow(QStringLiteral("Dimensions"), (w > 0 && h > 0) ? QStringLiteral("%1 x %2").arg(w).arg(h) : QString()));
            iRows.append(makeDetailRow(QStringLiteral("Width"), w > 0 ? QStringLiteral("%1 pixels").arg(w) : QString()));
            iRows.append(makeDetailRow(QStringLiteral("Height"), h > 0 ? QStringLiteral("%1 pixels").arg(h) : QString()));
            iRows.append(makeDetailRow(QStringLiteral("Camera maker"), firstNonEmpty(exifObj, {QStringLiteral("Make")})));
            iRows.append(makeDetailRow(QStringLiteral("Camera model"), firstNonEmpty(exifObj, {QStringLiteral("Model")})));
            sections.append(makeSection(QStringLiteral("Image"), iRows));
        }

        // Media & Origin sections (for video/audio/image)
        if (isMediaEditable) {
            const QString artist = pickMeta({QStringLiteral("Artist"), QStringLiteral("Author"), QStringLiteral("Creator")},
                                            {QStringLiteral("artist"), QStringLiteral("ARTIST")});
            QString year = pickMeta({QStringLiteral("Year"), QStringLiteral("ContentCreateDate"), QStringLiteral("ReleaseDate")},
                                    {QStringLiteral("date"), QStringLiteral("year")});
            if (year.size() > 4 && year.at(0).isDigit() && year.at(3).isDigit()) {
                year = year.left(4);
            }
            const QString genre = pickMeta({QStringLiteral("Genre")}, {QStringLiteral("genre"), QStringLiteral("GENRE")});

            QVariantList mRows;
            mRows.append(makeDetailRow(QStringLiteral("Contributing artists"), artist, QStringLiteral("artist")));
            mRows.append(makeDetailRow(QStringLiteral("Year"), year, QStringLiteral("year")));
            mRows.append(makeDetailRow(QStringLiteral("Genre"), genre, QStringLiteral("genre")));
            sections.append(makeSection(QStringLiteral("Media"), mRows));

            const QString keysCreated = firstNonEmpty(exifObj, {QStringLiteral("CreationDate")});
            const QString qtCreated = firstNonEmpty(exifObj, {QStringLiteral("CreateDate"), QStringLiteral("MediaCreateDate"), QStringLiteral("TrackCreateDate")});
            const QString mediaCreatedFmt = !keysCreated.isEmpty() ? formatExifDateToWin(keysCreated, false) : formatExifDateToWin(qtCreated, true);
            QVariantList oRows;
            oRows.append(makeDetailRow(QStringLiteral("Directors"), firstNonEmpty(exifObj, {QStringLiteral("Director")})));
            oRows.append(makeDetailRow(QStringLiteral("Producers"), firstNonEmpty(exifObj, {QStringLiteral("Producer")})));
            oRows.append(makeDetailRow(QStringLiteral("Writers"), firstNonEmpty(exifObj, {QStringLiteral("Writer")})));
            oRows.append(makeDetailRow(QStringLiteral("Publisher"), firstNonEmpty(exifObj, {QStringLiteral("Publisher")})));
            oRows.append(makeDetailRow(QStringLiteral("Content provider"), firstNonEmpty(exifObj, {QStringLiteral("ContentProvider")})));
            oRows.append(makeDetailRow(QStringLiteral("Media created"), mediaCreatedFmt, QStringLiteral("media_created")));
            oRows.append(makeDetailRow(QStringLiteral("Encoded by"), pickMeta({QStringLiteral("Encoder"), QStringLiteral("EncodedBy")}, {QStringLiteral("encoder")})));
            oRows.append(makeDetailRow(QStringLiteral("Author URL"), firstNonEmpty(exifObj, {QStringLiteral("AuthorURL"), QStringLiteral("URL")})));
            sections.append(makeSection(QStringLiteral("Origin"), oRows));
        }

        // File section (always present in Windows Explorer Details tab)
        QVariantList fRows;
        fRows.append(makeDetailRow(QStringLiteral("Name"), baseProps.value(QStringLiteral("name")).toString()));
        fRows.append(makeDetailRow(QStringLiteral("Item type"), baseProps.value(QStringLiteral("typeDescription")).toString()));
        fRows.append(makeDetailRow(QStringLiteral("Folder path"), baseProps.value(QStringLiteral("location")).toString()));
        fRows.append(makeDetailRow(QStringLiteral("Date created"), baseProps.value(QStringLiteral("createdText")).toString()));
        fRows.append(makeDetailRow(QStringLiteral("Date modified"), baseProps.value(QStringLiteral("modifiedText")).toString()));
        fRows.append(makeDetailRow(QStringLiteral("Size"), baseProps.value(QStringLiteral("sizeText")).toString()));
        fRows.append(makeDetailRow(QStringLiteral("Owner"), baseProps.value(QStringLiteral("owner")).toString()));
        fRows.append(makeDetailRow(QStringLiteral("Permissions"), baseProps.value(QStringLiteral("permissionsText")).toString()));
        sections.append(makeSection(QStringLiteral("File"), fRows));

        emit mediaDetailsReady(path, sections);
    });
}

bool PlatformBridge::saveMediaDetails(const QString &path, const QVariantMap &changes, QString *outError) {
    if (changes.isEmpty()) return true;
    const QString exifExe = QStandardPaths::findExecutable(QStringLiteral("exiftool"));
    if (exifExe.isEmpty()) {
        const QString err = QStringLiteral("exiftool is not installed.");
        if (outError) *outError = err;
        emit metadataSaved(path, false, err);
        return false;
    }

    const QString absPath = QFileInfo(path).absoluteFilePath();
    const bool wasHidden = AsyncDirLoader::hasDosHiddenAttr(absPath);

    QStringList args;
    args << QStringLiteral("-overwrite_original")
         << QStringLiteral("-P") // preserve filesystem mtime
         << QStringLiteral("-api") << QStringLiteral("LargeFileSupport=1");
    const int baseArgCount = args.size();

    const QString ext = QFileInfo(absPath).suffix().toLower();
    const bool isVideo = (ext == QStringLiteral("mp4") || ext == QStringLiteral("mov") || ext == QStringLiteral("m4v"));

    for (auto it = changes.cbegin(); it != changes.cend(); ++it) {
        const QString key = it.key();
        const QString val = it.value().toString().trimmed();

        if (key == QStringLiteral("title")) {
            args << (QStringLiteral("-Title=") + val);
        } else if (key == QStringLiteral("subtitle")) {
            args << (QStringLiteral("-Subtitle=") + val);
        } else if (key == QStringLiteral("comments")) {
            args << (QStringLiteral("-Comment=") + val) << (QStringLiteral("-Description=") + val);
        } else if (key == QStringLiteral("artist")) {
            args << (QStringLiteral("-Artist=") + val);
        } else if (key == QStringLiteral("year")) {
            args << (QStringLiteral("-Year=") + val);
            if (isVideo) args << (QStringLiteral("-ContentCreateDate=") + val);
        } else if (key == QStringLiteral("genre")) {
            args << (QStringLiteral("-Genre=") + val);
        } else if (key == QStringLiteral("tags")) {
            QStringList tags;
            for (const QString &rawTag : val.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
                const QString t = rawTag.trimmed();
                if (!t.isEmpty()) tags << t;
            }
            if (isVideo) {
                args << (QStringLiteral("-Microsoft:Category=") + val);
            }
            if (tags.isEmpty()) {
                args << QStringLiteral("-XMP:Subject=");
                if (!isVideo) args << QStringLiteral("-IPTC:Keywords=") << QStringLiteral("-XPKeywords=");
            } else {
                if (!isVideo) args << (QStringLiteral("-XPKeywords=") + val);
                // Repeated "=" replaces the list; "=" + "+=" keeps old values and appends duplicates.
                for (const QString &t : tags) {
                    args << (QStringLiteral("-XMP:Subject=") + t);
                    if (!isVideo) args << (QStringLiteral("-IPTC:Keywords=") + t);
                }
            }
        } else if (key == QStringLiteral("media_created") || key == QStringLiteral("date_taken")) {
            // Accept "dd/MM/yyyy HH:mm" or "yyyy-MM-dd HH:mm:ss" or ISO
            QDateTime dt = QDateTime::fromString(val, QStringLiteral("dd/MM/yyyy HH:mm"));
            if (!dt.isValid()) dt = QDateTime::fromString(val, QStringLiteral("dd/MM/yyyy HH:mm:ss"));
            if (!dt.isValid()) dt = QDateTime::fromString(val, QStringLiteral("yyyy-MM-dd HH:mm:ss"));
            if (!dt.isValid()) dt = QDateTime::fromString(val, QStringLiteral("yyyy-MM-dd HH:mm"));
            if (!dt.isValid()) dt = QDateTime::fromString(val, Qt::ISODate);
            if (!dt.isValid()) {
                const QString err = QStringLiteral("Invalid date format (use DD/MM/YYYY HH:mm or YYYY-MM-DD HH:mm:ss).");
                if (outError) *outError = err;
                emit metadataSaved(path, false, err);
                return false;
            }
            const QString exifLocal = dt.toString(QStringLiteral("yyyy:MM:dd HH:mm:ss"));
            const QString exifUtc = dt.toUTC().toString(QStringLiteral("yyyy:MM:dd HH:mm:ss"));
            if (isVideo) {
                args << (QStringLiteral("-QuickTime:CreateDate=") + exifUtc)
                     << (QStringLiteral("-QuickTime:MediaCreateDate=") + exifUtc)
                     << (QStringLiteral("-Keys:CreationDate=") + dt.toString(Qt::ISODate));
            } else {
                args << (QStringLiteral("-EXIF:DateTimeOriginal=") + exifLocal)
                     << (QStringLiteral("-EXIF:CreateDate=") + exifLocal);
            }
        }
    }

    if (args.size() == baseArgCount) {
        const QString err = QStringLiteral("No supported metadata fields specified.");
        if (outError) *outError = err;
        emit metadataSaved(path, false, err);
        return false;
    }

    args << QStringLiteral("--") << absPath;

    QProcess proc;
    proc.start(exifExe, args);
    // Large multi-GB video files on HDD can take well over 15s to rewrite safely.
    const bool finished = proc.waitForFinished(600000);
    if (!finished || proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
        if (!finished && proc.state() != QProcess::NotRunning) {
            proc.kill();
            proc.waitForFinished(3000);
        }
        // With -overwrite_original, the original file stays untouched on failure; clean up partial tmp file.
        QFile::remove(absPath + QStringLiteral("_exiftool_tmp"));
        const QString err = QString::fromUtf8(proc.readAllStandardError()).trimmed();
        const QString msg = !finished
            ? QStringLiteral("Timed out while writing metadata.")
            : (err.isEmpty() ? QStringLiteral("Failed to write metadata.") : err);
        if (outError) *outError = msg;
        emit metadataSaved(path, false, msg);
        return false;
    }

    bool hiddenRestored = true;
    if (wasHidden) {
        hiddenRestored = setHidden(absPath, true);
    }

    emit metadataSaved(path, true, hiddenRestored
        ? QStringLiteral("Properties updated")
        : QStringLiteral("Properties updated (warning: could not restore NTFS Hidden attribute)"));
    return true;
}

bool PlatformBridge::removePersonalMetadata(const QString &path) {
    const QString exifExe = QStandardPaths::findExecutable(QStringLiteral("exiftool"));
    if (exifExe.isEmpty()) {
        emit metadataSaved(path, false, QStringLiteral("exiftool is not installed."));
        return false;
    }
    const QString absPath = QFileInfo(path).absoluteFilePath();
    const bool wasHidden = AsyncDirLoader::hasDosHiddenAttr(absPath);
    QProcess proc;
    proc.start(exifExe, {
        QStringLiteral("-overwrite_original"),
        QStringLiteral("-P"),
        QStringLiteral("-api"), QStringLiteral("LargeFileSupport=1"),
        QStringLiteral("-Title="),
        QStringLiteral("-Subtitle="),
        QStringLiteral("-Comment="),
        QStringLiteral("-Description="),
        QStringLiteral("-Artist="),
        QStringLiteral("-Genre="),
        QStringLiteral("-XMP:Subject="),
        QStringLiteral("-IPTC:Keywords="),
        QStringLiteral("-XPKeywords="),
        QStringLiteral("--"),
        absPath
    });
    const bool finished = proc.waitForFinished(600000);
    const bool ok = finished && proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0;
    QString msg;
    if (!ok) {
        if (!finished && proc.state() != QProcess::NotRunning) {
            proc.kill();
            proc.waitForFinished(3000);
        }
        QFile::remove(absPath + QStringLiteral("_exiftool_tmp"));
        const QString err = QString::fromUtf8(proc.readAllStandardError()).trimmed();
        msg = !finished
            ? QStringLiteral("Timed out while removing metadata.")
            : (err.isEmpty() ? QStringLiteral("Failed to remove metadata") : err);
    } else {
        bool hiddenRestored = true;
        if (wasHidden) {
            hiddenRestored = setHidden(absPath, true);
        }
        msg = hiddenRestored
            ? QStringLiteral("Personal metadata removed")
            : QStringLiteral("Personal metadata removed (warning: could not restore NTFS Hidden attribute)");
    }
    emit metadataSaved(path, ok, msg);
    return ok;
}

bool PlatformBridge::setPermissionsOctal(const QString &path, int octalMode) {
#ifdef Q_OS_UNIX
    const QByteArray native = QFile::encodeName(QDir::cleanPath(path));
    struct stat lst{};
    if (::lstat(native.constData(), &lst) != 0 || S_ISLNK(lst.st_mode)) {
        return false;
    }
    const mode_t mode = (lst.st_mode & static_cast<mode_t>(07000)) | static_cast<mode_t>(octalMode & 0777);
    if (::chmod(native.constData(), mode) == 0) {
        emit fileAttributesChanged(QFileInfo(path).absolutePath());
        return true;
    }
    return false;
#else
    Q_UNUSED(path);
    Q_UNUSED(octalMode);
    return false;
#endif
}

bool PlatformBridge::setReadOnly(const QString &path, bool readOnly) {
#ifdef Q_OS_UNIX
    const QByteArray native = QFile::encodeName(QDir::cleanPath(path));
    struct stat st{};
    if (::lstat(native.constData(), &st) != 0 || S_ISLNK(st.st_mode)) return false;
    mode_t mode = st.st_mode & static_cast<mode_t>(07777);
    if (readOnly) {
        mode &= ~static_cast<mode_t>(0222);
    } else {
        mode |= 0200;
    }
    if (::chmod(native.constData(), mode) == 0) {
        emit fileAttributesChanged(QFileInfo(path).absolutePath());
        return true;
    }
    return false;
#else
    Q_UNUSED(path);
    Q_UNUSED(readOnly);
    return false;
#endif
}

bool PlatformBridge::setHidden(const QString &path, bool hidden) {
#ifdef Q_OS_LINUX
    const QByteArray native = QFile::encodeName(path);
    unsigned char dosByte = 0;
    if (::lgetxattr(native.constData(), "system.dos_attrib", &dosByte, sizeof(dosByte)) == 1) {
        if (hidden) dosByte |= 0x02u;
        else dosByte &= static_cast<unsigned char>(~0x02u);
        if (::lsetxattr(native.constData(), "system.dos_attrib", &dosByte, sizeof(dosByte), 0) == 0) {
            emit fileAttributesChanged(QFileInfo(path).absolutePath());
            return true;
        }
    }
    quint32 ntfsLe = 0;
    if (::lgetxattr(native.constData(), "system.ntfs_attrib", &ntfsLe, sizeof(ntfsLe)) == 4) {
        if (hidden) ntfsLe |= 0x02u;
        else ntfsLe &= ~0x02u;
        if (::lsetxattr(native.constData(), "system.ntfs_attrib", &ntfsLe, sizeof(ntfsLe), 0) == 0) {
            emit fileAttributesChanged(QFileInfo(path).absolutePath());
            return true;
        }
    }
#else
    Q_UNUSED(path);
    Q_UNUSED(hidden);
#endif
    return false;
}

QString PlatformBridge::formatSize(qint64 bytes) const {
    return DriveMonitor::formatBytes(bytes);
}

QString PlatformBridge::formatExactBytes(qint64 bytes) const {
    return formatByteCountWithSeparators(bytes);
}

QString PlatformBridge::baseNameWithoutExtension(const QString &name, bool isDir) const {
    if (isDir) return name;
    const int dot = name.lastIndexOf(QLatin1Char('.'));
    return (dot > 0) ? name.left(dot) : name;
}

QVariantMap PlatformBridge::inspectMultipleProperties(const QStringList &paths) const {
    int fileCount = 0;
    int folderCount = 0;
    qint64 directBytes = 0;
    qint64 directDisk = 0;
    QSet<QString> types;
    QSet<QString> parents;
    int readOnlyCount = 0;
    int hiddenCount = 0;
    int canToggleHiddenCount = 0;

    for (const QString &p : paths) {
        const QVariantMap one = inspectProperties(p);
        if (one.value(QStringLiteral("isDir")).toBool()) {
            ++folderCount;
        } else {
            ++fileCount;
            directBytes += one.value(QStringLiteral("size")).toLongLong();
            directDisk += one.value(QStringLiteral("sizeOnDisk")).toLongLong();
        }
        types.insert(one.value(QStringLiteral("typeDescription")).toString());
        parents.insert(one.value(QStringLiteral("location")).toString());
        if (one.value(QStringLiteral("isReadOnly")).toBool()) ++readOnlyCount;
        if (one.value(QStringLiteral("isHidden")).toBool()) ++hiddenCount;
        if (one.value(QStringLiteral("canToggleHidden")).toBool()) ++canToggleHiddenCount;
    }

    const QString typeSummary = (types.size() == 1)
        ? QStringLiteral("All of type %1").arg(*types.cbegin())
        : QStringLiteral("Multiple Types");
    const QString locSummary = (parents.size() == 1)
        ? QStringLiteral("All in %1").arg(*parents.cbegin())
        : QStringLiteral("Multiple Locations");

    const QString batchKey = paths.join(QLatin1Char('|'));
    const QString sizeStr = (folderCount > 0)
        ? QStringLiteral("Calculating...")
        : QStringLiteral("%1 (%2 bytes)").arg(DriveMonitor::formatBytes(directBytes), formatByteCountWithSeparators(directBytes));
    const QString diskStr = (folderCount > 0)
        ? QStringLiteral("Calculating...")
        : QStringLiteral("%1 (%2 bytes)").arg(DriveMonitor::formatBytes(directDisk), formatByteCountWithSeparators(directDisk));

    return {
        {QStringLiteral("batchKey"), batchKey},
        {QStringLiteral("count"), paths.size()},
        {QStringLiteral("fileCount"), fileCount},
        {QStringLiteral("folderCount"), folderCount},
        {QStringLiteral("summaryTitle"), QStringLiteral("%1 Files, %2 Folders").arg(fileCount).arg(folderCount)},
        {QStringLiteral("typeOfFile"), typeSummary},
        {QStringLiteral("location"), locSummary},
        {QStringLiteral("sizeText"), sizeStr},
        {QStringLiteral("sizeOnDiskText"), diskStr},
        {QStringLiteral("hasFolders"), folderCount > 0},
        {QStringLiteral("isReadOnly"), readOnlyCount == paths.size() && !paths.isEmpty()},
        {QStringLiteral("isHidden"), hiddenCount == paths.size() && !paths.isEmpty()},
        {QStringLiteral("canToggleHidden"), canToggleHiddenCount == paths.size() && !paths.isEmpty()},
    };
}

void PlatformBridge::calculateMultipleSizesAsync(const QStringList &paths) {
    const QString batchKey = paths.join(QLatin1Char('|'));
    m_pool.start([this, paths, batchKey]() {
        if (m_shuttingDown.load(std::memory_order_relaxed)) return;
        qint64 totalBytes = 0;
        qint64 totalDisk = 0;
        int files = 0;
        int folders = 0;

        auto accumFile = [&](const QFileInfo &fi) {
            ++files;
            totalBytes += fi.size();
#ifdef Q_OS_UNIX
            struct stat st{};
            if (::stat(QFile::encodeName(fi.absoluteFilePath()).constData(), &st) == 0) {
                totalDisk += static_cast<qint64>(st.st_blocks) * 512LL;
            } else {
                totalDisk += fi.size();
            }
#else
            totalDisk += fi.size();
#endif
        };

        for (const QString &p : paths) {
            if (m_shuttingDown.load(std::memory_order_relaxed)) return;
            QFileInfo fi(p);
            if (!fi.exists() || fi.isSymLink()) continue;
            if (fi.isDir()) {
                ++folders;
                QDirIterator it(p, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                                QDirIterator::Subdirectories);
                while (it.hasNext()) {
                    if (m_shuttingDown.load(std::memory_order_relaxed)) return;
                    it.next();
                    const QFileInfo c = it.fileInfo();
                    if (!c.exists() || c.isSymLink()) continue;
                    if (c.isDir()) ++folders;
                    else accumFile(c);
                }
            } else {
                accumFile(fi);
            }
        }
        if (m_shuttingDown.load(std::memory_order_relaxed)) return;
        emit multipleSizesCalculated(batchKey, totalBytes, totalDisk, files, folders);
    });
}

void PlatformBridge::inspectMultipleMediaDetailsAsync(const QStringList &paths) {
    const QString batchKey = paths.join(QLatin1Char('|'));
    m_pool.start([this, paths, batchKey]() {
        if (m_shuttingDown.load(std::memory_order_relaxed)) return;
        QStringList mediaPaths;
        bool anyVideo = false;
        bool anyImage = false;
        for (const QString &p : paths) {
            if (m_shuttingDown.load(std::memory_order_relaxed)) return;
            QFileInfo fi(p);
            const FileEntry e = AsyncDirLoader::buildEntry(fi.absoluteFilePath(), fi.fileName());
            if (!e.isDir && (e.iconKind == QStringLiteral("image") ||
                             e.iconKind == QStringLiteral("video") ||
                             e.iconKind == QStringLiteral("audio"))) {
                mediaPaths.append(fi.absoluteFilePath());
                if (e.iconKind == QStringLiteral("video")) anyVideo = true;
                if (e.iconKind == QStringLiteral("image")) anyImage = true;
            }
        }

        if (mediaPaths.isEmpty()) {
            emit multipleMediaDetailsReady(batchKey, {});
            return;
        }

        QHash<QString, QSet<QString>> observed;
        const QString exifExe = QStandardPaths::findExecutable(QStringLiteral("exiftool"));
        if (!exifExe.isEmpty()) {
            constexpr int kChunk = 32;
            for (int start = 0; start < mediaPaths.size(); start += kChunk) {
                if (m_shuttingDown.load(std::memory_order_relaxed)) return;
                const int end = qMin(mediaPaths.size(), start + kChunk);
                QStringList args = {
                    QStringLiteral("-j"), QStringLiteral("-fast"),
                    QStringLiteral("-api"), QStringLiteral("LargeFileSupport=1"),
                    QStringLiteral("-charset"), QStringLiteral("filename=UTF8"),
                    QStringLiteral("-Title"), QStringLiteral("-Subtitle"),
                    QStringLiteral("-Category"), QStringLiteral("-Subject"), QStringLiteral("-Keywords"), QStringLiteral("-XPKeywords"),
                    QStringLiteral("-Comment"), QStringLiteral("-Description"),
                    QStringLiteral("-Artist"), QStringLiteral("-Creator"),
                    QStringLiteral("-Year"), QStringLiteral("-ContentCreateDate"),
                    QStringLiteral("-Genre"),
                    QStringLiteral("-DateTimeOriginal"), QStringLiteral("-CreateDate"), QStringLiteral("-CreationDate"),
                    QStringLiteral("--"),
                };
                for (int i = start; i < end; ++i) {
                    args.append(mediaPaths.at(i));
                }
                QProcess proc;
                proc.start(exifExe, args);
                QByteArray outBuf;
                if (waitProcessCancelable(proc, m_shuttingDown, 15000, &outBuf) &&
                    proc.exitStatus() == QProcess::NormalExit &&
                    (proc.exitCode() == 0 || proc.exitCode() == 1)) {
                    const QJsonDocument doc = QJsonDocument::fromJson(outBuf);
                    for (const QJsonValue &v : doc.array()) {
                        const QJsonObject o = v.toObject();
                        observed[QStringLiteral("title")].insert(firstNonEmpty(o, {QStringLiteral("Title")}));
                        observed[QStringLiteral("subtitle")].insert(firstNonEmpty(o, {QStringLiteral("Subtitle")}));
                        observed[QStringLiteral("tags")].insert(firstNonEmpty(o, {QStringLiteral("Category"), QStringLiteral("Subject"), QStringLiteral("XPKeywords"), QStringLiteral("Keywords")}));
                        observed[QStringLiteral("comments")].insert(firstNonEmpty(o, {QStringLiteral("Comment"), QStringLiteral("Description")}));
                        observed[QStringLiteral("artist")].insert(firstNonEmpty(o, {QStringLiteral("Artist"), QStringLiteral("Creator")}));
                        QString yr = firstNonEmpty(o, {QStringLiteral("ContentCreateDate"), QStringLiteral("Year")});
                        if (yr.size() >= 4) yr = yr.left(4);
                        observed[QStringLiteral("year")].insert(yr);
                        observed[QStringLiteral("genre")].insert(firstNonEmpty(o, {QStringLiteral("Genre")}));
                        if (anyImage) {
                            observed[QStringLiteral("date_taken")].insert(
                                formatExifDateToWin(firstNonEmpty(o, {QStringLiteral("DateTimeOriginal"), QStringLiteral("CreateDate")}), false));
                        }
                        if (anyVideo) {
                            const QString kc = firstNonEmpty(o, {QStringLiteral("CreationDate")});
                            const QString qc = firstNonEmpty(o, {QStringLiteral("CreateDate")});
                            observed[QStringLiteral("media_created")].insert(
                                !kc.isEmpty() ? formatExifDateToWin(kc, false) : formatExifDateToWin(qc, true));
                        }
                    }
                }
            }
        }
        if (m_shuttingDown.load(std::memory_order_relaxed)) return;

        auto multiRow = [&](const QString &label, const QString &key) -> QVariantMap {
            const QSet<QString> vals = observed.value(key);
            QString displayVal;
            QString placeholder;
            if (vals.size() == 1) {
                displayVal = *vals.cbegin();
            } else if (vals.size() > 1) {
                placeholder = QStringLiteral("(multiple values)");
            }
            QVariantMap row = makeDetailRow(label, displayVal, key);
            row.insert(QStringLiteral("placeholder"), placeholder);
            return row;
        };

        QVariantList sections;
        sections.append(makeSection(QStringLiteral("Description (applies to %1 media files)").arg(mediaPaths.size()), {
            multiRow(QStringLiteral("Title"), QStringLiteral("title")),
            multiRow(QStringLiteral("Subtitle"), QStringLiteral("subtitle")),
            multiRow(QStringLiteral("Tags"), QStringLiteral("tags")),
            multiRow(QStringLiteral("Comments"), QStringLiteral("comments")),
        }));
        sections.append(makeSection(QStringLiteral("Media"), {
            multiRow(QStringLiteral("Contributing artists"), QStringLiteral("artist")),
            multiRow(QStringLiteral("Year"), QStringLiteral("year")),
            multiRow(QStringLiteral("Genre"), QStringLiteral("genre")),
        }));

        QVariantList originRows;
        if (anyImage) originRows.append(multiRow(QStringLiteral("Date taken"), QStringLiteral("date_taken")));
        if (anyVideo) originRows.append(multiRow(QStringLiteral("Media created"), QStringLiteral("media_created")));
        if (!originRows.isEmpty()) {
            sections.append(makeSection(QStringLiteral("Origin"), originRows));
        }

        emit multipleMediaDetailsReady(batchKey, sections);
    });
}

bool PlatformBridge::saveMultipleMediaDetails(const QStringList &paths, const QVariantMap &changes, QString *outError) {
    if (paths.isEmpty() || changes.isEmpty()) return true;
    int updated = 0;
    QString lastErr;
    for (const QString &p : paths) {
        QFileInfo fi(p);
        const FileEntry e = AsyncDirLoader::buildEntry(fi.absoluteFilePath(), fi.fileName());
        if (e.isDir || (e.iconKind != QStringLiteral("image") &&
                        e.iconKind != QStringLiteral("video") &&
                        e.iconKind != QStringLiteral("audio"))) {
            continue;
        }
        QVariantMap perFileChanges = changes;
        if (e.iconKind != QStringLiteral("image")) {
            perFileChanges.remove(QStringLiteral("date_taken"));
        }
        if (e.iconKind != QStringLiteral("video")) {
            perFileChanges.remove(QStringLiteral("media_created"));
        }
        if (perFileChanges.isEmpty()) continue;

        QString err;
        if (saveMediaDetails(fi.absoluteFilePath(), perFileChanges, &err)) {
            ++updated;
        } else {
            lastErr = err;
        }
    }
    const bool ok = updated > 0 && lastErr.isEmpty();
    const QString msg = ok
        ? QStringLiteral("Updated metadata on %1 file(s)").arg(updated)
        : (lastErr.isEmpty() ? QStringLiteral("No editable media files selected.") : lastErr);
    if (outError && !ok) *outError = msg;
    emit multipleMetadataSaved(paths, ok, msg);
    return ok;
}

bool PlatformBridge::removeMultiplePersonalMetadata(const QStringList &paths) {
    int count = 0;
    int failed = 0;
    for (const QString &p : paths) {
        if (removePersonalMetadata(p)) ++count;
        else ++failed;
    }
    const bool ok = (count > 0 && failed == 0);
    const QString msg = ok
        ? QStringLiteral("Removed metadata from %1 file(s)").arg(count)
        : (count > 0
            ? QStringLiteral("Removed metadata from %1 file(s), but %2 failed").arg(count).arg(failed)
            : QStringLiteral("Failed to remove metadata"));
    emit multipleMetadataSaved(paths, ok, msg);
    return ok;
}

bool PlatformBridge::setMultipleReadOnly(const QStringList &paths, bool readOnly) {
    bool allOk = true;
    for (const QString &p : paths) {
        if (!setReadOnly(p, readOnly)) allOk = false;
    }
    return allOk;
}

bool PlatformBridge::setMultipleHidden(const QStringList &paths, bool hidden) {
    bool allOk = true;
    for (const QString &p : paths) {
        if (!setHidden(p, hidden)) allOk = false;
    }
    return allOk;
}

namespace {

struct DesktopAppInfo {
    QString desktopId;
    QString name;
    QString comment;
    QString exec;
    QStringList mimeTypes;
    bool terminal = false;
    bool noDisplay = false;
    bool hidden = false;
};

QStringList desktopAppDirs() {
    return {
        QDir::homePath() + QStringLiteral("/.local/share/applications"),
        QDir::homePath() + QStringLiteral("/.local/share/flatpak/exports/share/applications"),
        QStringLiteral("/usr/local/share/applications"),
        QStringLiteral("/usr/share/applications"),
        QStringLiteral("/var/lib/flatpak/exports/share/applications"),
    };
}

bool parseDesktopFile(const QString &filePath, const QString &desktopId, DesktopAppInfo &out) {
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return false;

    bool inDesktopEntry = false;
    out = DesktopAppInfo{};
    out.desktopId = desktopId;

    while (!f.atEnd()) {
        const QString line = QString::fromUtf8(f.readLine()).trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) continue;
        if (line.startsWith(QLatin1Char('['))) {
            inDesktopEntry = (line == QStringLiteral("[Desktop Entry]"));
            continue;
        }
        if (!inDesktopEntry) continue;
        const int eq = line.indexOf(QLatin1Char('='));
        if (eq <= 0) continue;
        const QString key = line.left(eq).trimmed();
        const QString val = line.mid(eq + 1).trimmed();

        if (key == QStringLiteral("Name") && out.name.isEmpty()) out.name = val;
        else if (key == QStringLiteral("Comment") && out.comment.isEmpty()) out.comment = val;
        else if (key == QStringLiteral("Exec")) out.exec = val;
        else if (key == QStringLiteral("MimeType")) out.mimeTypes = val.split(QLatin1Char(';'), Qt::SkipEmptyParts);
        else if (key == QStringLiteral("Terminal")) out.terminal = (val.compare(QStringLiteral("true"), Qt::CaseInsensitive) == 0);
        else if (key == QStringLiteral("NoDisplay")) out.noDisplay = (val.compare(QStringLiteral("true"), Qt::CaseInsensitive) == 0);
        else if (key == QStringLiteral("Hidden")) out.hidden = (val.compare(QStringLiteral("true"), Qt::CaseInsensitive) == 0);
    }
    return !out.name.isEmpty() && !out.exec.isEmpty() && !out.hidden;
}

QString queryDefaultDesktopId(const QString &mimeName) {
    if (mimeName.isEmpty()) return QString();
    // Check ~/.config/mimeapps.list first for fast/reliable readback
    const QString mimeAppsPath = QDir::homePath() + QStringLiteral("/.config/mimeapps.list");
    QFile mf(mimeAppsPath);
    if (mf.open(QIODevice::ReadOnly | QIODevice::Text)) {
        bool inDef = false;
        while (!mf.atEnd()) {
            const QString line = QString::fromUtf8(mf.readLine()).trimmed();
            if (line.startsWith(QLatin1Char('['))) {
                inDef = (line == QStringLiteral("[Default Applications]"));
                continue;
            }
            if (inDef && line.startsWith(mimeName + QLatin1Char('='))) {
                const QString rhs = line.mid(mimeName.size() + 1).trimmed();
                const QString first = rhs.split(QLatin1Char(';'), Qt::SkipEmptyParts).value(0).trimmed();
                if (!first.isEmpty()) return first;
            }
        }
    }

    const QString xdgMime = QStandardPaths::findExecutable(QStringLiteral("xdg-mime"));
    if (!xdgMime.isEmpty()) {
        QProcess proc;
        proc.start(xdgMime, {QStringLiteral("query"), QStringLiteral("default"), mimeName});
        if (proc.waitForFinished(1500) && proc.exitCode() == 0) {
            return QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
        }
    }
    return QString();
}

QStringList splitExecTokens(const QString &execLine) {
    QStringList tokens;
    QString cur;
    bool inSingle = false;
    bool inDouble = false;
    bool escape = false;
    for (const QChar ch : execLine) {
        if (escape) { cur.append(ch); escape = false; continue; }
        if (ch == QLatin1Char('\\') && !inSingle) { escape = true; continue; }
        if (ch == QLatin1Char('\'') && !inDouble) { inSingle = !inSingle; continue; }
        if (ch == QLatin1Char('"') && !inSingle) { inDouble = !inDouble; continue; }
        if (ch.isSpace() && !inSingle && !inDouble) {
            if (!cur.isEmpty()) { tokens.append(cur); cur.clear(); }
            continue;
        }
        cur.append(ch);
    }
    if (!cur.isEmpty()) tokens.append(cur);
    return tokens;
}

bool updateMimeAppsList(const QString &mimeName, const QString &desktopId) {
    const QString cfgDir = QDir::homePath() + QStringLiteral("/.config");
    QDir().mkpath(cfgDir);
    const QString filePath = cfgDir + QStringLiteral("/mimeapps.list");

    QStringList lines;
    {
        QFile in(filePath);
        if (in.open(QIODevice::ReadOnly | QIODevice::Text)) {
            while (!in.atEnd()) {
                lines.append(QString::fromUtf8(in.readLine()).trimmed());
            }
        }
    }

    int defStart = -1;
    int defEnd = lines.size();
    for (int i = 0; i < lines.size(); ++i) {
        if (lines[i] == QStringLiteral("[Default Applications]")) {
            defStart = i;
        } else if (defStart >= 0 && lines[i].startsWith(QLatin1Char('['))) {
            defEnd = i;
            break;
        }
    }

    const QString entry = QStringLiteral("%1=%2").arg(mimeName, desktopId);
    if (defStart < 0) {
        if (!lines.isEmpty() && !lines.last().isEmpty()) lines.append(QString());
        lines.append(QStringLiteral("[Default Applications]"));
        lines.append(entry);
    } else {
        bool replaced = false;
        for (int i = defStart + 1; i < defEnd; ++i) {
            if (lines[i].startsWith(mimeName + QLatin1Char('='))) {
                lines[i] = entry;
                replaced = true;
                break;
            }
        }
        if (!replaced) {
            lines.insert(defEnd, entry);
        }
    }

    QSaveFile out(filePath);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Text)) return false;
    const QByteArray payload = (lines.join(QLatin1Char('\n')) + QLatin1Char('\n')).toUtf8();
    if (out.write(payload) != payload.size()) {
        out.cancelWriting();
        return false;
    }
    return out.commit();
}

} // namespace

QString PlatformBridge::mimeTypeForFile(const QString &path) const {
    QMimeDatabase db;
    const QMimeType mime = db.mimeTypeForFile(path);
    return mime.isValid() ? mime.name() : QStringLiteral("application/octet-stream");
}

QVariantList PlatformBridge::listApplicationsForFile(const QString &path) const {
    QMimeDatabase db;
    const QMimeType mime = db.mimeTypeForFile(path);
    const QString mimeName = mime.isValid() ? mime.name() : QString();
    QSet<QString> matchMimes;
    if (!mimeName.isEmpty()) {
        matchMimes.insert(mimeName);
        for (const QString &anc : mime.allAncestors()) {
            if (anc != QStringLiteral("application/octet-stream")) {
                matchMimes.insert(anc);
            }
        }
    }

    const QString defaultId = queryDefaultDesktopId(mimeName);

    QHash<QString, DesktopAppInfo> seen;
    for (const QString &dirPath : desktopAppDirs()) {
        QDir dir(dirPath);
        if (!dir.exists()) continue;
        const QStringList files = dir.entryList({QStringLiteral("*.desktop")}, QDir::Files);
        for (const QString &fn : files) {
            if (seen.contains(fn)) continue;
            DesktopAppInfo info;
            if (parseDesktopFile(dir.filePath(fn), fn, info)) {
                seen.insert(fn, info);
            }
        }
    }

    struct Candidate {
        DesktopAppInfo app;
        bool isDefault = false;
        bool isRecommended = false;
    };
    QVector<Candidate> list;
    list.reserve(seen.size());

    for (auto it = seen.cbegin(); it != seen.cend(); ++it) {
        const DesktopAppInfo &app = it.value();
        const bool isDef = (!defaultId.isEmpty() && app.desktopId == defaultId);
        bool rec = isDef;
        if (!rec) {
            for (const QString &mt : app.mimeTypes) {
                if (matchMimes.contains(mt)) {
                    rec = true;
                    break;
                }
            }
        }
        if (app.noDisplay && !rec) continue;
        list.append({app, isDef, rec});
    }

    std::sort(list.begin(), list.end(), [](const Candidate &a, const Candidate &b) {
        if (a.isDefault != b.isDefault) return a.isDefault;
        if (a.isRecommended != b.isRecommended) return a.isRecommended;
        return a.app.name.compare(b.app.name, Qt::CaseInsensitive) < 0;
    });

    QVariantList out;
    out.reserve(list.size());
    for (const Candidate &c : list) {
        out.append(QVariantMap{
            {QStringLiteral("desktopId"), c.app.desktopId},
            {QStringLiteral("name"), c.app.name},
            {QStringLiteral("comment"), c.app.comment},
            {QStringLiteral("exec"), c.app.exec},
            {QStringLiteral("terminal"), c.app.terminal},
            {QStringLiteral("isDefault"), c.isDefault},
            {QStringLiteral("isRecommended"), c.isRecommended},
        });
    }
    return out;
}

bool PlatformBridge::openWithApplication(const QString &path, const QString &desktopId) {
    if (path.isEmpty() || !isSafeDesktopId(desktopId)) return false;
    DesktopAppInfo info;
    bool found = false;
    for (const QString &dirPath : desktopAppDirs()) {
        const QString full = dirPath + QLatin1Char('/') + desktopId;
        if (QFileInfo::exists(full) && parseDesktopFile(full, desktopId, info)) {
            found = true;
            break;
        }
    }
    if (!found) return false;

    const QString absPath = QFileInfo(path).absoluteFilePath();
    const QString fileUrl = QUrl::fromLocalFile(absPath).toString();
    const QStringList rawTokens = splitExecTokens(info.exec);
    if (rawTokens.isEmpty()) return false;

    const QString program = rawTokens.first();
    const bool shellExec = isShellProgram(program);
    QStringList args;
    bool usedPlaceholder = false;
    for (int i = 1; i < rawTokens.size(); ++i) {
        QString tok = rawTokens[i];
        if (tok == QStringLiteral("%f") || tok == QStringLiteral("%F")) {
            args.append(absPath);
            usedPlaceholder = true;
        } else if (tok == QStringLiteral("%u") || tok == QStringLiteral("%U")) {
            args.append(fileUrl);
            usedPlaceholder = true;
        } else if (tok == QStringLiteral("%i") || tok == QStringLiteral("%c") || tok == QStringLiteral("%k") ||
                   tok == QStringLiteral("%d") || tok == QStringLiteral("%D") || tok == QStringLiteral("%n") ||
                   tok == QStringLiteral("%N") || tok == QStringLiteral("%v") || tok == QStringLiteral("%m")) {
            continue;
        } else {
            if (tok.contains(QStringLiteral("%f")) || tok.contains(QStringLiteral("%u"))) {
                if (shellExec) {
                    // Prevent shell command injection when a .desktop entry wraps sh -c "... %f ..."
                    tok.replace(QStringLiteral("'%f'"), shellSingleQuote(absPath));
                    tok.replace(QStringLiteral("\"%f\""), shellSingleQuote(absPath));
                    tok.replace(QStringLiteral("%f"), shellSingleQuote(absPath));
                    tok.replace(QStringLiteral("'%u'"), shellSingleQuote(fileUrl));
                    tok.replace(QStringLiteral("\"%u\""), shellSingleQuote(fileUrl));
                    tok.replace(QStringLiteral("%u"), shellSingleQuote(fileUrl));
                } else {
                    tok.replace(QStringLiteral("%f"), absPath);
                    tok.replace(QStringLiteral("%u"), fileUrl);
                }
                usedPlaceholder = true;
            }
            args.append(tok);
        }
    }
    if (!usedPlaceholder) {
        args.append(absPath);
    }

    if (info.terminal) {
        const QStringList terms = {QStringLiteral("ghostty"), QStringLiteral("kitty"), QStringLiteral("alacritty"),
                                   QStringLiteral("foot"), QStringLiteral("konsole"), QStringLiteral("x-terminal-emulator")};
        for (const QString &t : terms) {
            const QString exe = QStandardPaths::findExecutable(t);
            if (!exe.isEmpty()) {
                QStringList tArgs;
                tArgs << QStringLiteral("-e") << program << args;
                if (QProcess::startDetached(exe, tArgs, QFileInfo(absPath).absolutePath())) {
                    return true;
                }
            }
        }
        return false;
    }

    return QProcess::startDetached(program, args, QFileInfo(absPath).absolutePath());
}

bool PlatformBridge::setDefaultApplicationForFile(const QString &path, const QString &desktopId) {
    if (path.isEmpty() || !isSafeDesktopId(desktopId)) return false;
    const QString mimeName = mimeTypeForFile(path);
    if (mimeName.isEmpty()) return false;

    bool ok = false;
    const QString xdgMime = QStandardPaths::findExecutable(QStringLiteral("xdg-mime"));
    if (!xdgMime.isEmpty()) {
        QProcess proc;
        proc.start(xdgMime, {QStringLiteral("default"), desktopId, mimeName});
        ok = proc.waitForFinished(4000) && proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0;
    }
    if (!ok) {
        ok = updateMimeAppsList(mimeName, desktopId);
    } else {
        // Also keep ~/.config/mimeapps.list consistent when xdg-mime succeeded
        (void)updateMimeAppsList(mimeName, desktopId);
    }
    if (ok) {
        emit defaultAppChanged(path, mimeName, desktopId);
    }
    return ok;
}

QVariantMap PlatformBridge::readFilePreview(const QString &path, qint64 maxBytes) const {
    QFileInfo fi(path);
    const QString absPath = fi.absoluteFilePath();
    const FileEntry e = AsyncDirLoader::buildEntry(absPath, fi.fileName());
    const QString mime = mimeTypeForFile(absPath);

    QVariantMap out{
        {QStringLiteral("path"), absPath},
        {QStringLiteral("name"), e.name},
        {QStringLiteral("extension"), e.extension},
        {QStringLiteral("iconKind"), e.iconKind},
        {QStringLiteral("isDir"), e.isDir},
        {QStringLiteral("mimeType"), mime},
        {QStringLiteral("typeDescription"), e.typeDescription},
        {QStringLiteral("sizeText"), e.isDir ? QStringLiteral("Folder") : DriveMonitor::formatBytes(e.size)},
        {QStringLiteral("modifiedText"), QDateTime::fromMSecsSinceEpoch(e.modifiedMs).toString(QStringLiteral("dd/MM/yyyy HH:mm"))},
        {QStringLiteral("fileUrl"), QUrl::fromLocalFile(absPath).toString()},
        {QStringLiteral("width"), 0},
        {QStringLiteral("height"), 0},
        {QStringLiteral("textContent"), QString()},
        {QStringLiteral("lineCount"), 0},
        {QStringLiteral("truncated"), false},
    };

    if (e.isDir) {
        out.insert(QStringLiteral("kind"), QStringLiteral("folder"));
        return out;
    }

    if (e.iconKind == QStringLiteral("image")) {
        QImageReader reader(absPath);
        reader.setAutoTransform(true);
        const QSize sz = reader.size();
        out.insert(QStringLiteral("kind"), QStringLiteral("image"));
        out.insert(QStringLiteral("width"), sz.isValid() ? sz.width() : 0);
        out.insert(QStringLiteral("height"), sz.isValid() ? sz.height() : 0);
        return out;
    }

    if (e.iconKind == QStringLiteral("video")) {
        out.insert(QStringLiteral("kind"), QStringLiteral("video"));
        return out;
    }

    if (e.iconKind == QStringLiteral("audio")) {
        out.insert(QStringLiteral("kind"), QStringLiteral("audio"));
        return out;
    }

    if (e.iconKind == QStringLiteral("archive")) {
        out.insert(QStringLiteral("kind"), QStringLiteral("archive"));
        return out;
    }

    const bool looksText = (e.iconKind == QStringLiteral("text") ||
                            e.iconKind == QStringLiteral("code") ||
                            mime.startsWith(QStringLiteral("text/")) ||
                            mime == QStringLiteral("application/json") ||
                            mime == QStringLiteral("application/xml") ||
                            mime == QStringLiteral("application/javascript") ||
                            mime == QStringLiteral("application/x-shellscript") ||
                            mime == QStringLiteral("application/toml") ||
                            mime == QStringLiteral("application/x-yaml"));

    if (looksText) {
        QFile f(absPath);
        if (f.open(QIODevice::ReadOnly)) {
            const QByteArray raw = f.read(qMax<qint64>(1024, maxBytes));
            const bool truncated = (fi.size() > raw.size());
            // Reject binary blobs containing NUL bytes
            if (!raw.contains('\0')) {
                const QString text = QString::fromUtf8(raw);
                const int lines = text.isEmpty() ? 0 : (text.count(QLatin1Char('\n')) + 1);
                out.insert(QStringLiteral("kind"), QStringLiteral("text"));
                out.insert(QStringLiteral("textContent"), text);
                out.insert(QStringLiteral("lineCount"), lines);
                out.insert(QStringLiteral("truncated"), truncated);
                return out;
            }
        }
    }

    out.insert(QStringLiteral("kind"), QStringLiteral("other"));
    return out;
}

} // namespace winex
