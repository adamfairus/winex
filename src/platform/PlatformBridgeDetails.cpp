#include "platform/PlatformBridge.h"
#include "platform/PlatformBridgeInternal.h"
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

using namespace platform_detail;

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



} // namespace winex
