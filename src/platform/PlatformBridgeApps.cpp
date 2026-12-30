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
