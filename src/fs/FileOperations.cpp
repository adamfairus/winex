#include "fs/FileOperations.h"
#include "core/UndoStack.h"
#include "fs/DriveMonitor.h"
#include "fs/TrashManager.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QThreadPool>

#ifdef Q_OS_UNIX
#include <sys/stat.h>
#endif

namespace winex {

namespace {

QString joinPath(const QString &dir, const QString &name) {
    const QString clean = QDir::cleanPath(dir);
    if (clean == QStringLiteral("/")) return QStringLiteral("/") + name;
    return clean + QLatin1Char('/') + name;
}

bool pathExistsOrSymlink(const QString &p) {
    QFileInfo fi(QDir::cleanPath(p));
    return fi.exists() || fi.isSymLink();
}

bool isSameFilesystemEntry(const QString &a, const QString &b) {
    const QString cleanA = QDir::cleanPath(a);
    const QString cleanB = QDir::cleanPath(b);
    if (cleanA == cleanB) return true;
#ifdef Q_OS_UNIX
    struct stat sa{};
    struct stat sb{};
    if (::lstat(QFile::encodeName(cleanA).constData(), &sa) == 0 &&
        ::lstat(QFile::encodeName(cleanB).constData(), &sb) == 0) {
        return sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino;
    }
#endif
    const QString canonA = QFileInfo(cleanA).canonicalFilePath();
    const QString canonB = QFileInfo(cleanB).canonicalFilePath();
    return !canonA.isEmpty() && canonA == canonB;
}

bool isSelfOrDescendantDir(const QString &srcDir, const QString &destDir) {
    const QString cleanSrc = QDir::cleanPath(srcDir);
    const QString cleanDest = QDir::cleanPath(destDir);
    if (cleanDest == cleanSrc || cleanDest.startsWith(cleanSrc + QLatin1Char('/'))) {
        return true;
    }
    const QString canonSrc = QFileInfo(cleanSrc).canonicalFilePath();
    const QString canonDest = QFileInfo(cleanDest).canonicalFilePath();
    if (!canonSrc.isEmpty() && !canonDest.isEmpty()) {
        if (canonDest == canonSrc || canonDest.startsWith(canonSrc + QLatin1Char('/'))) {
            return true;
        }
    }
    return false;
}

bool isSpecialNonRegularFile(const QString &path) {
#ifdef Q_OS_UNIX
    struct stat st{};
    if (::lstat(QFile::encodeName(QDir::cleanPath(path)).constData(), &st) == 0) {
        return !S_ISREG(st.st_mode) && !S_ISDIR(st.st_mode) && !S_ISLNK(st.st_mode);
    }
#else
    Q_UNUSED(path);
#endif
    return false;
}

qint64 calculatePathBytes(const QString &path) {
    const QString clean = QDir::cleanPath(path);
    QFileInfo fi(clean);
    if (!fi.exists() || fi.isSymLink()) return 0;
    if (!fi.isDir()) return fi.size();
    qint64 total = 0;
    QDirIterator it(clean, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        total += it.fileInfo().size();
    }
    return total;
}

bool removeAnyPath(const QString &rawPath, QString &error) {
    const QString path = QDir::cleanPath(rawPath);
    if (path.isEmpty() || path == QStringLiteral("/")) {
        error = QStringLiteral("Refusing to delete invalid path: %1").arg(rawPath);
        return false;
    }
    QFileInfo fi(path);
    if (!fi.exists() && !fi.isSymLink()) return true;
    if (fi.isDir() && !fi.isSymLink()) {
        if (!QDir(path).removeRecursively()) {
            error = QStringLiteral("Failed to delete folder: %1").arg(path);
            return false;
        }
        return true;
    }
    if (!QFile::remove(path)) {
        error = QStringLiteral("Failed to delete file: %1").arg(path);
        return false;
    }
    return true;
}

QString formatEta(qint64 seconds) {
    if (seconds <= 0) return QStringLiteral("Calculating...");
    if (seconds < 60) return QStringLiteral("About %1 seconds").arg(seconds);
    const qint64 mins = seconds / 60;
    const qint64 secs = seconds % 60;
    return QStringLiteral("About %1m %2s").arg(mins).arg(secs);
}

} // namespace

FileOperations::FileOperations(TrashManager *trash, UndoStack *undo, QObject *parent)
    : QObject(parent)
    , m_trash(trash)
    , m_undo(undo) {
    m_pool.setMaxThreadCount(1);
}

FileOperations::~FileOperations() {
    cancelCurrent();
    m_pool.clear();
    m_pool.waitForDone(5000);
}

void FileOperations::setConflictResolver(std::function<ConflictResolution(const QString &, const QString &)> resolver) {
    QMutexLocker lk(&m_waitMutex);
    m_conflictResolver = std::move(resolver);
}

QString FileOperations::uniqueSiblingPath(const QString &desiredPath) {
    if (!pathExistsOrSymlink(desiredPath)) {
        return desiredPath;
    }
    QFileInfo fi(desiredPath);
    const QString dir = fi.absolutePath();
    const bool isDir = fi.isDir();
    const QString name = fi.fileName();
    QString base = name;
    QString ext;
    if (!isDir) {
        const int dot = name.lastIndexOf(QLatin1Char('.'));
        if (dot > 0) {
            base = name.left(dot);
            ext = name.mid(dot);
        }
    }
    int n = 2;
    QString candidate;
    do {
        candidate = joinPath(dir, QStringLiteral("%1 (%2)%3").arg(base).arg(n++).arg(ext));
    } while (pathExistsOrSymlink(candidate));
    return candidate;
}

QString FileOperations::createFolder(const QString &parentDir, const QString &preferredName) {
    const QString desired = joinPath(parentDir, preferredName);
    const QString target = uniqueSiblingPath(desired);
    if (!QDir().mkpath(target)) {
        emit operationError(QStringLiteral("Could not create folder: %1").arg(target));
        return QString();
    }
    if (m_undo) {
        UndoRecord rec;
        rec.kind = UndoRecord::Kind::NewFolder;
        rec.description = QStringLiteral("New Folder");
        rec.items.append({QString(), target});
        m_undo->push(rec);
    }
    emit directoryMutated(QDir::cleanPath(parentDir));
    return target;
}

QString FileOperations::createTextFile(const QString &parentDir, const QString &preferredName) {
    const QString desired = joinPath(parentDir, preferredName);
    const QString target = uniqueSiblingPath(desired);
    QFile f(target);
    if (!f.open(QIODevice::WriteOnly)) {
        emit operationError(QStringLiteral("Could not create file: %1").arg(target));
        return QString();
    }
    f.close();
    if (m_undo) {
        UndoRecord rec;
        rec.kind = UndoRecord::Kind::NewFile;
        rec.description = QStringLiteral("New File");
        rec.items.append({QString(), target});
        m_undo->push(rec);
    }
    emit directoryMutated(QDir::cleanPath(parentDir));
    return target;
}

bool FileOperations::renameItem(const QString &oldPath, const QString &newName, QString *outNewPath) {
    const QString trimmed = newName.trimmed();
    if (trimmed.isEmpty() || trimmed.contains(QLatin1Char('/')) || trimmed == QStringLiteral(".") || trimmed == QStringLiteral("..")) {
        emit operationError(QStringLiteral("Invalid file name: %1").arg(newName));
        return false;
    }

    const QString cleanOld = QDir::cleanPath(oldPath);
    QFileInfo oldInfo(cleanOld);
    const QString parent = oldInfo.absolutePath();
    const QString newPath = joinPath(parent, trimmed);
    if (cleanOld == QDir::cleanPath(newPath)) {
        if (outNewPath) *outNewPath = newPath;
        return true;
    }
    if (pathExistsOrSymlink(newPath) && !isSameFilesystemEntry(cleanOld, newPath)) {
        emit operationError(QStringLiteral("An item named \"%1\" already exists.").arg(trimmed));
        return false;
    }
    if (!QFile::rename(cleanOld, newPath)) {
        emit operationError(QStringLiteral("Failed to rename \"%1\".").arg(oldInfo.fileName()));
        return false;
    }
    if (m_undo) {
        UndoRecord rec;
        rec.kind = UndoRecord::Kind::Rename;
        rec.description = QStringLiteral("Rename");
        rec.items.append({cleanOld, newPath});
        m_undo->push(rec);
    }
    if (outNewPath) *outNewPath = newPath;
    emit directoryMutated(parent);
    return true;
}

void FileOperations::copyItems(const QStringList &sources, const QString &destDir) {
    runBatch(BatchKind::Copy, sources, destDir);
}

void FileOperations::moveItems(const QStringList &sources, const QString &destDir) {
    runBatch(BatchKind::Move, sources, destDir);
}

void FileOperations::trashItems(const QStringList &paths) {
    runBatch(BatchKind::Trash, paths, QString());
}

void FileOperations::deletePermanently(const QStringList &paths) {
    runBatch(BatchKind::PermanentDelete, paths, QString());
}

void FileOperations::togglePause() {
    const bool nowPaused = !m_paused.load();
    m_paused.store(nowPaused);
    if (!nowPaused) {
        QMutexLocker lk(&m_waitMutex);
        m_pauseCond.wakeAll();
    }
    emit progressChanged();
}

void FileOperations::cancelCurrent() {
    m_cancelled.store(true);
    m_paused.store(false);
    {
        QMutexLocker lk(&m_waitMutex);
        m_pendingResolution = {ConflictAction::Cancel, true};
        m_resolutionReady = true;
        m_conflictPending = false;
        m_pauseCond.wakeAll();
        m_conflictCond.wakeAll();
    }
    emit conflictChanged();
    emit progressChanged();
}

void FileOperations::resolveConflict(const QString &action, bool applyToAll) {
    ConflictAction act = ConflictAction::Skip;
    if (action == QStringLiteral("replace")) act = ConflictAction::Replace;
    else if (action == QStringLiteral("keep_both")) act = ConflictAction::KeepBoth;
    else if (action == QStringLiteral("cancel")) act = ConflictAction::Cancel;

    {
        QMutexLocker lk(&m_waitMutex);
        m_pendingResolution = {act, applyToAll};
        m_resolutionReady = true;
        m_conflictPending = false;
        m_conflictCond.wakeAll();
    }
    emit conflictChanged();
}

void FileOperations::waitIfPaused() {
    QMutexLocker lk(&m_waitMutex);
    while (m_paused.load() && !m_cancelled.load()) {
        m_pauseCond.wait(&m_waitMutex, 200);
    }
}

ConflictResolution FileOperations::askConflict(const QString &src, const QString &dst) {
    {
        QMutexLocker lk(&m_waitMutex);
        if (m_conflictResolver) {
            return m_conflictResolver(src, dst);
        }
        m_conflictPending = true;
        m_conflictSrc = src;
        m_conflictDst = dst;
        m_resolutionReady = false;
    }
    emit conflictChanged();

    QMutexLocker lk(&m_waitMutex);
    while (!m_resolutionReady && !m_cancelled.load()) {
        m_conflictCond.wait(&m_waitMutex, 200);
    }
    return m_cancelled.load() ? ConflictResolution{ConflictAction::Cancel, true} : m_pendingResolution;
}

void FileOperations::updateProgress(const QString &title, const QString &current, int itemsDone, int itemsTotal,
                                    qint64 bytesDone, qint64 bytesTotal, qint64 startMs) {
    const qint64 elapsedMs = qMax<qint64>(1, QDateTime::currentMSecsSinceEpoch() - startMs);
    const double speed = (static_cast<double>(bytesDone) * 1000.0) / static_cast<double>(elapsedMs);
    const qint64 remainingBytes = qMax<qint64>(0, bytesTotal - bytesDone);
    const qint64 etaSec = (speed > 1.0) ? static_cast<qint64>(remainingBytes / speed) : 0;

    {
        QMutexLocker lk(&m_stateMutex);
        m_title = title;
        m_currentFile = current;
        m_itemsDone = itemsDone;
        m_itemsTotal = itemsTotal;
        m_bytesDone = bytesDone;
        m_bytesTotal = bytesTotal;
        m_speedText = bytesTotal > 0 ? (DriveMonitor::formatBytes(static_cast<qint64>(speed)) + QStringLiteral("/s")) : QString();
        m_etaText = bytesTotal > 0 ? formatEta(etaSec) : QString();
    }
    emit progressChanged();
}

bool FileOperations::copyFileChunked(const QString &src, const QString &dst, qint64 &bytesDone, qint64 totalBytes,
                                     qint64 startMs, int itemsDone, int itemsTotal, QString &error) {
    if (isSpecialNonRegularFile(src)) {
        error = QStringLiteral("Cannot copy special file %1").arg(src);
        return false;
    }
    if (QFileInfo(dst).isSymLink()) {
        error = QStringLiteral("Refusing to overwrite symlink %1").arg(dst);
        return false;
    }
    QFile in(src);
    if (!in.open(QIODevice::ReadOnly)) {
        error = QStringLiteral("Cannot read %1").arg(src);
        return false;
    }
    QFile out(dst);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        error = QStringLiteral("Cannot write %1").arg(dst);
        return false;
    }

    auto cleanupPartial = [&]() {
        out.close();
        QFile::remove(dst);
    };

    constexpr qint64 kChunk = 256 * 1024;
    QByteArray buf;
    buf.resize(kChunk);
    qint64 lastEmit = 0;

    while (!in.atEnd()) {
        waitIfPaused();
        if (m_cancelled.load()) {
            cleanupPartial();
            error = QStringLiteral("Operation cancelled");
            return false;
        }
        const qint64 n = in.read(buf.data(), kChunk);
        if (n < 0) {
            cleanupPartial();
            error = QStringLiteral("Read error on %1").arg(src);
            return false;
        }
        if (n > 0) {
            if (out.write(buf.constData(), n) != n) {
                cleanupPartial();
                error = QStringLiteral("Write error on %1").arg(dst);
                return false;
            }
            bytesDone += n;
            const qint64 now = QDateTime::currentMSecsSinceEpoch();
            if (now - lastEmit >= 80) {
                lastEmit = now;
                updateProgress(operationTitle(), QFileInfo(src).fileName(), itemsDone, itemsTotal, bytesDone, totalBytes, startMs);
            }
        }
    }
    if (!out.flush() || out.error() != QFileDevice::NoError) {
        cleanupPartial();
        error = QStringLiteral("Flush error on %1").arg(dst);
        return false;
    }
    out.setPermissions(in.permissions());
    out.close();
    if (out.error() != QFileDevice::NoError) {
        QFile::remove(dst);
        error = QStringLiteral("Close error on %1").arg(dst);
        return false;
    }
    return true;
}

bool FileOperations::copyTreeChunked(const QString &src, const QString &dst, qint64 &bytesDone, qint64 totalBytes,
                                     qint64 startMs, int itemsDone, int itemsTotal, QString &error) {
    QFileInfo fi(QDir::cleanPath(src));
    if (fi.isSymLink()) {
        if (!QFile::link(fi.readSymLink(), dst)) {
            error = QStringLiteral("Failed to create symlink: %1").arg(dst);
            return false;
        }
        return true;
    }
    if (fi.isDir()) {
        const bool existedBefore = pathExistsOrSymlink(dst);
        if (!QDir().mkpath(dst)) {
            error = QStringLiteral("Cannot create folder %1").arg(dst);
            return false;
        }
        QDir dir(src);
        const QFileInfoList children = dir.entryInfoList(
            QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
        for (const QFileInfo &c : children) {
            if (m_cancelled.load()) {
                if (!existedBefore) QDir(dst).removeRecursively();
                error = QStringLiteral("Operation cancelled");
                return false;
            }
            if (!copyTreeChunked(c.filePath(), dst + QLatin1Char('/') + c.fileName(),
                                 bytesDone, totalBytes, startMs, itemsDone, itemsTotal, error)) {
                if (!existedBefore) QDir(dst).removeRecursively();
                return false;
            }
        }
        return true;
    }
    return copyFileChunked(src, dst, bytesDone, totalBytes, startMs, itemsDone, itemsTotal, error);
}

void FileOperations::runBatch(BatchKind kind, const QStringList &sources, const QString &destDir) {
    if (sources.isEmpty()) return;
    bool expected = false;
    if (!m_busy.compare_exchange_strong(expected, true)) {
        emit operationError(QStringLiteral("Another file operation is currently in progress."));
        return;
    }

    m_cancelled.store(false);
    m_paused.store(false);

    QString title;
    switch (kind) {
    case BatchKind::Copy: title = QStringLiteral("Copying %1 item(s)").arg(sources.size()); break;
    case BatchKind::Move: title = QStringLiteral("Moving %1 item(s)").arg(sources.size()); break;
    case BatchKind::Trash: title = QStringLiteral("Recycling %1 item(s)").arg(sources.size()); break;
    case BatchKind::PermanentDelete: title = QStringLiteral("Deleting %1 item(s)").arg(sources.size()); break;
    }

    const QString cleanDest = QDir::cleanPath(destDir);
    updateProgress(title, QStringLiteral("Preparing..."), 0, sources.size(), 0, 0, QDateTime::currentMSecsSinceEpoch());

    m_pool.start([this, kind, title, sources, cleanDest]() {
        const qint64 startMs = QDateTime::currentMSecsSinceEpoch();
        qint64 totalBytes = 0;
        if (kind == BatchKind::Copy || kind == BatchKind::Move) {
            for (const QString &s : sources) {
                totalBytes += calculatePathBytes(s);
            }
        }

        qint64 bytesDone = 0;
        int done = 0;
        const int total = sources.size();
        bool hasApplyAll = false;
        ConflictAction applyAllAction = ConflictAction::Skip;

        UndoRecord undoRec;
        undoRec.description = title;
        if (kind == BatchKind::Copy) undoRec.kind = UndoRecord::Kind::Copy;
        else if (kind == BatchKind::Move) undoRec.kind = UndoRecord::Kind::Move;
        else if (kind == BatchKind::Trash) undoRec.kind = UndoRecord::Kind::Trash;

        QSet<QString> mutatedDirs;
        if (!cleanDest.isEmpty()) mutatedDirs.insert(cleanDest);

        QString lastError;

        for (const QString &rawSrc : sources) {
            waitIfPaused();
            if (m_cancelled.load()) break;

            const QString src = QDir::cleanPath(rawSrc);
            QFileInfo srcInfo(src);
            mutatedDirs.insert(srcInfo.absolutePath());
            updateProgress(title, srcInfo.fileName(), done, total, bytesDone, totalBytes, startMs);

            if (kind == BatchKind::Trash) {
                QString trashName;
                QString err;
                if (m_trash && m_trash->moveToTrash(src, &trashName, &err)) {
                    undoRec.items.append({src, trashName});
                } else {
                    lastError = err;
                }
                ++done;
                continue;
            }

            if (kind == BatchKind::PermanentDelete) {
                QString err;
                if (!removeAnyPath(src, err)) {
                    lastError = err;
                }
                ++done;
                continue;
            }

            // Copy or Move
            QString target = joinPath(cleanDest, srcInfo.fileName());

            // Prevent moving/copying a directory into itself (including via symlinks)
            if (srcInfo.isDir() && !srcInfo.isSymLink() && isSelfOrDescendantDir(src, cleanDest)) {
                lastError = QStringLiteral("Cannot copy/move folder \"%1\" into itself.").arg(srcInfo.fileName());
                ++done;
                continue;
            }

            // Same item Copy -> automatically "Keep Both"; Same item Move -> no-op (also checks symlinks & NTFS case-insensitivity)
            QString replaceBackup;
            if (kind == BatchKind::Copy && isSameFilesystemEntry(target, src)) {
                target = uniqueSiblingPath(target);
            } else if (kind == BatchKind::Move && isSameFilesystemEntry(target, src)) {
                ++done;
                continue;
            } else if (pathExistsOrSymlink(target)) {
                ConflictAction action = applyAllAction;
                if (!hasApplyAll) {
                    const ConflictResolution res = askConflict(src, target);
                    action = res.action;
                    if (res.applyToAll) {
                        hasApplyAll = true;
                        applyAllAction = action;
                    }
                }
                if (action == ConflictAction::Cancel) {
                    m_cancelled.store(true);
                    break;
                }
                if (action == ConflictAction::Skip) {
                    ++done;
                    continue;
                }
                if (action == ConflictAction::KeepBoth) {
                    target = uniqueSiblingPath(target);
                } else if (action == ConflictAction::Replace) {
                    // Stage existing target safely instead of deleting eagerly before transfer completes
                    replaceBackup = uniqueSiblingPath(target + QStringLiteral(".winex-replace-bak"));
                    if (!QFile::rename(target, replaceBackup)) {
                        lastError = QStringLiteral("Failed to back up existing target before replace: %1").arg(target);
                        replaceBackup.clear();
                        ++done;
                        continue;
                    }
                }
            }

            QString err;
            bool transferSucceeded = false;
            bool ok = false;
            if (kind == BatchKind::Move) {
                if (QFile::rename(src, target)) {
                    transferSucceeded = true;
                    ok = true;
                    bytesDone += calculatePathBytes(target);
                } else {
                    transferSucceeded = copyTreeChunked(src, target, bytesDone, totalBytes, startMs, done, total, err);
                    if (transferSucceeded) {
                        ok = removeAnyPath(src, err);
                    }
                }
            } else {
                transferSucceeded = copyTreeChunked(src, target, bytesDone, totalBytes, startMs, done, total, err);
                ok = transferSucceeded;
            }

            if (!replaceBackup.isEmpty()) {
                if (transferSucceeded) {
                    // Once target holds the complete transferred tree, never roll it back even if src cleanup failed partially
                    QString cleanupErr;
                    removeAnyPath(replaceBackup, cleanupErr);
                } else {
                    QString rollbackErr;
                    if (pathExistsOrSymlink(target)) {
                        removeAnyPath(target, rollbackErr);
                    }
                    QFile::rename(replaceBackup, target);
                }
            }

            if (ok) {
                undoRec.items.append({src, target});
            } else if (!err.isEmpty()) {
                lastError = err;
            }
            ++done;
            updateProgress(title, srcInfo.fileName(), done, total, bytesDone, totalBytes, startMs);
        }

        if (m_undo && !undoRec.items.isEmpty() && kind != BatchKind::PermanentDelete) {
            QMetaObject::invokeMethod(m_undo, [undo = m_undo, undoRec]() {
                undo->push(undoRec);
            }, Qt::QueuedConnection);
        }

        m_busy.store(false);
        emit progressChanged();

        for (const QString &d : mutatedDirs) {
            emit directoryMutated(d);
        }

        if (!lastError.isEmpty()) {
            emit operationError(lastError);
        } else if (m_cancelled.load()) {
            emit operationCompleted(QStringLiteral("Operation cancelled"));
        } else {
            emit operationCompleted(QStringLiteral("Completed: %1").arg(title));
        }
    });
}

QString FileOperations::operationTitle() const {
    QMutexLocker lk(&m_stateMutex);
    return m_title;
}

QString FileOperations::currentFile() const {
    QMutexLocker lk(&m_stateMutex);
    return m_currentFile;
}

int FileOperations::itemsDone() const {
    QMutexLocker lk(&m_stateMutex);
    return m_itemsDone;
}

int FileOperations::itemsTotal() const {
    QMutexLocker lk(&m_stateMutex);
    return m_itemsTotal;
}

qint64 FileOperations::bytesDone() const {
    QMutexLocker lk(&m_stateMutex);
    return m_bytesDone;
}

qint64 FileOperations::bytesTotal() const {
    QMutexLocker lk(&m_stateMutex);
    return m_bytesTotal;
}

double FileOperations::progress() const {
    QMutexLocker lk(&m_stateMutex);
    if (m_bytesTotal > 0) {
        return qBound(0.0, static_cast<double>(m_bytesDone) / static_cast<double>(m_bytesTotal), 1.0);
    }
    if (m_itemsTotal > 0) {
        return qBound(0.0, static_cast<double>(m_itemsDone) / static_cast<double>(m_itemsTotal), 1.0);
    }
    return 0.0;
}

QString FileOperations::speedText() const {
    QMutexLocker lk(&m_stateMutex);
    return m_speedText;
}

QString FileOperations::etaText() const {
    QMutexLocker lk(&m_stateMutex);
    return m_etaText;
}

bool FileOperations::conflictPending() const {
    QMutexLocker lk(&m_waitMutex);
    return m_conflictPending;
}

QString FileOperations::conflictSource() const {
    QMutexLocker lk(&m_waitMutex);
    return m_conflictSrc;
}

QString FileOperations::conflictDest() const {
    QMutexLocker lk(&m_waitMutex);
    return m_conflictDst;
}

} // namespace winex
