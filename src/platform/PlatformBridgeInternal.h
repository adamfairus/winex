#pragma once

#include "core/FileEntry.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QLocale>
#include <QMimeDatabase>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QTimeZone>
#include <QVariantMap>
#include <atomic>
#include <cmath>
#include <utility>

namespace winex::platform_detail {

inline QString formatByteCountWithSeparators(qint64 bytes) {
    return QLocale::c().toString(bytes);
}

inline QString formatLongWinDate(qint64 ms) {
    if (ms <= 0) return QStringLiteral("Unavailable");
    return QLocale::c().toString(QDateTime::fromMSecsSinceEpoch(ms), QStringLiteral("dddd, dd MMMM yyyy, HH:mm:ss"));
}

inline QString formatDurationHms(double seconds) {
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

inline bool isSafeDesktopId(const QString &desktopId) {
    if (desktopId.isEmpty() || !desktopId.endsWith(QStringLiteral(".desktop"))) return false;
    if (desktopId.contains(QLatin1Char('/')) || desktopId.contains(QLatin1Char('\\')) ||
        desktopId.contains(QStringLiteral("..")) || desktopId.contains(QChar(0))) {
        return false;
    }
    return true;
}

inline QString shellSingleQuote(const QString &s) {
    QString escaped = s;
    escaped.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
    return QLatin1Char('\'') + escaped + QLatin1Char('\'');
}

inline bool isShellProgram(const QString &program) {
    const QString base = QFileInfo(program).fileName().toLower();
    return base == QStringLiteral("sh") || base == QStringLiteral("bash") ||
           base == QStringLiteral("dash") || base == QStringLiteral("zsh") ||
           base == QStringLiteral("fish") || base == QStringLiteral("ash");
}

inline bool waitProcessCancelable(QProcess &proc, const std::atomic<bool> &shuttingDown, int timeoutMs,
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

inline QString resolveOpensWith(const QString &path, bool isDir) {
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

inline QString detailedTypeOfFile(const FileEntry &e, const QString &path) {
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

inline QString firstNonEmpty(const QJsonObject &obj, const QStringList &keys) {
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

inline QString formatExifDateToWin(const QString &raw, bool assumeUtc = false) {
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

inline QVariantMap makeDetailRow(const QString &label, const QString &value,
                          const QString &editKey = QString(), bool isRating = false) {
    return {
        {QStringLiteral("label"), label},
        {QStringLiteral("value"), value},
        {QStringLiteral("editKey"), editKey},
        {QStringLiteral("editable"), !editKey.isEmpty()},
        {QStringLiteral("isRating"), isRating},
    };
}

inline QVariantMap makeSection(const QString &title, const QVariantList &rows) {
    return {
        {QStringLiteral("title"), title},
        {QStringLiteral("rows"), rows},
    };
}

} // namespace winex::platform_detail
