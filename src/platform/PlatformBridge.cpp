#include "platform/PlatformBridge.h"
#include "platform/PlatformBridgeInternal.h"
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


} // namespace winex
