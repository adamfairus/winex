#include "core/UndoStack.h"
#include "fs/TrashManager.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#ifdef Q_OS_UNIX
#include <sys/stat.h>
#endif

namespace winex {

namespace {

bool pathExistsOrSymlink(const QString &path) {
    QFileInfo fi(QDir::cleanPath(path));
    return fi.exists() || fi.isSymLink();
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

bool copyRecursively(const QString &rawSrc, const QString &rawDst, QString &error) {
    const QString src = QDir::cleanPath(rawSrc);
    const QString dst = QDir::cleanPath(rawDst);
    if (isSpecialNonRegularFile(src)) {
        error = QStringLiteral("Refusing to copy special file: %1").arg(src);
        return false;
    }
    QFileInfo srcInfo(src);
    if (srcInfo.isSymLink()) {
        if (!QFile::link(srcInfo.readSymLink(), dst)) {
            error = QStringLiteral("Failed to copy symlink: %1").arg(src);
            return false;
        }
        return true;
    }
    if (srcInfo.isDir()) {
        if (pathExistsOrSymlink(dst)) {
            error = QStringLiteral("Destination already exists: %1").arg(dst);
            return false;
        }
        QDir dstDir;
        if (!dstDir.mkpath(dst)) {
            error = QStringLiteral("Failed to create directory: %1").arg(dst);
            return false;
        }
        QDir dir(src);
        const QFileInfoList entries = dir.entryInfoList(
            QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
        for (const QFileInfo &child : entries) {
            if (!copyRecursively(child.filePath(), dst + QLatin1Char('/') + child.fileName(), error)) {
                QDir(dst).removeRecursively();
                return false;
            }
        }
        return true;
    }
    if (pathExistsOrSymlink(dst)) {
        error = QStringLiteral("Destination already exists: %1").arg(dst);
        return false;
    }
    if (!QFile::copy(src, dst)) {
        error = QStringLiteral("Failed to copy file: %1").arg(src);
        return false;
    }
    return true;
}

bool removePath(const QString &rawPath, QString &error) {
    const QString path = QDir::cleanPath(rawPath);
    if (path.isEmpty() || path == QStringLiteral("/")) {
        error = QStringLiteral("Refusing to remove invalid path: %1").arg(rawPath);
        return false;
    }
    QFileInfo info(path);
    if (!info.exists() && !info.isSymLink()) {
        return true;
    }
    if (info.isDir() && !info.isSymLink()) {
        QDir dir(path);
        if (!dir.removeRecursively()) {
            error = QStringLiteral("Failed to remove directory: %1").arg(path);
            return false;
        }
        return true;
    }
    if (!QFile::remove(path)) {
        error = QStringLiteral("Failed to remove file: %1").arg(path);
        return false;
    }
    return true;
}

bool movePath(const QString &rawSrc, const QString &rawDst, QString &error) {
    const QString src = QDir::cleanPath(rawSrc);
    const QString dst = QDir::cleanPath(rawDst);
    if (pathExistsOrSymlink(dst)) {
        error = QStringLiteral("Destination already exists: %1").arg(dst);
        return false;
    }
    if (QFile::rename(src, dst)) {
        return true;
    }
    if (!copyRecursively(src, dst, error)) {
        return false;
    }
    return removePath(src, error);
}

} // namespace

UndoStack::UndoStack(TrashManager *trashManager, QObject *parent)
    : QObject(parent)
    , m_trash(trashManager) {}

void UndoStack::push(const UndoRecord &record) {
    m_undo.append(record);
    if (m_undo.size() > kMaxHistory) {
        m_undo.removeFirst();
    }
    m_redo.clear();
    emit stackChanged();
}

void UndoStack::clear() {
    m_undo.clear();
    m_redo.clear();
    emit stackChanged();
}

QString UndoStack::undoLabel() const {
    if (m_undo.isEmpty()) return QString();
    return QStringLiteral("Undo ") + m_undo.last().description;
}

QString UndoStack::redoLabel() const {
    if (m_redo.isEmpty()) return QString();
    return QStringLiteral("Redo ") + m_redo.last().description;
}

bool UndoStack::undo() {
    if (m_undo.isEmpty()) return false;

    const UndoRecord rec = m_undo.takeLast();
    UndoRecord redoRec;
    UndoRecord remainingRec;
    QString error;
    if (!applyUndo(rec, redoRec, remainingRec, error)) {
        if (!remainingRec.items.isEmpty()) {
            m_undo.append(remainingRec);
        }
        if (!redoRec.items.isEmpty()) {
            m_redo.append(redoRec);
        }
        emit stackChanged();
        emit operationFailed(error);
        return false;
    }

    m_redo.append(redoRec);
    emit stackChanged();
    emit operationApplied(QStringLiteral("Undid %1").arg(rec.description));
    return true;
}

bool UndoStack::redo() {
    if (m_redo.isEmpty()) return false;

    const UndoRecord rec = m_redo.takeLast();
    UndoRecord undoRec;
    UndoRecord remainingRec;
    QString error;
    if (!applyRedo(rec, undoRec, remainingRec, error)) {
        if (!remainingRec.items.isEmpty()) {
            m_redo.append(remainingRec);
        }
        if (!undoRec.items.isEmpty()) {
            m_undo.append(undoRec);
        }
        emit stackChanged();
        emit operationFailed(error);
        return false;
    }

    m_undo.append(undoRec);
    emit stackChanged();
    emit operationApplied(QStringLiteral("Redid %1").arg(rec.description));
    return true;
}

bool UndoStack::applyUndo(const UndoRecord &rec, UndoRecord &redoRec, UndoRecord &remainingRec, QString &error) {
    redoRec.kind = rec.kind;
    redoRec.description = rec.description;
    remainingRec.kind = rec.kind;
    remainingRec.description = rec.description;

    auto recordRemainingReverse = [&](int failedIdx) {
        for (int j = 0; j <= failedIdx; ++j) {
            remainingRec.items.append(rec.items.at(j));
        }
    };

    switch (rec.kind) {
    case UndoRecord::Kind::Rename:
    case UndoRecord::Kind::Move:
        for (int i = rec.items.size() - 1; i >= 0; --i) {
            const auto &p = rec.items.at(i);
            if (!movePath(p.dst, p.src, error)) {
                recordRemainingReverse(i);
                return false;
            }
            redoRec.items.append({p.src, p.dst});
        }
        return true;

    case UndoRecord::Kind::Copy:
    case UndoRecord::Kind::NewFolder:
    case UndoRecord::Kind::NewFile:
        for (int i = rec.items.size() - 1; i >= 0; --i) {
            const auto &p = rec.items.at(i);
            bool removed = false;
            if (m_trash && pathExistsOrSymlink(p.dst)) {
                QString trashName;
                removed = m_trash->moveToTrash(p.dst, &trashName, &error);
            } else {
                removed = removePath(p.dst, error);
            }
            if (!removed) {
                recordRemainingReverse(i);
                return false;
            }
            redoRec.items.append(p);
        }
        return true;

    case UndoRecord::Kind::Trash:
        if (!m_trash) {
            error = QStringLiteral("TrashManager unavailable");
            remainingRec.items = rec.items;
            return false;
        }
        for (int i = rec.items.size() - 1; i >= 0; --i) {
            const auto &p = rec.items.at(i);
            // p.src = original path, p.dst = trash entry name
            QString restoredPath;
            if (!m_trash->restoreFromTrash(p.dst, &restoredPath, &error)) {
                recordRemainingReverse(i);
                return false;
            }
            redoRec.items.append({restoredPath, QString()});
        }
        return true;
    }
    return false;
}

bool UndoStack::applyRedo(const UndoRecord &rec, UndoRecord &undoRec, UndoRecord &remainingRec, QString &error) {
    undoRec.kind = rec.kind;
    undoRec.description = rec.description;
    remainingRec.kind = rec.kind;
    remainingRec.description = rec.description;

    auto recordRemainingForward = [&](int failedIdx) {
        for (int j = failedIdx; j < rec.items.size(); ++j) {
            remainingRec.items.append(rec.items.at(j));
        }
    };

    switch (rec.kind) {
    case UndoRecord::Kind::Rename:
    case UndoRecord::Kind::Move:
        for (int i = 0; i < rec.items.size(); ++i) {
            const auto &p = rec.items.at(i);
            if (!movePath(p.src, p.dst, error)) {
                recordRemainingForward(i);
                return false;
            }
            undoRec.items.append(p);
        }
        return true;

    case UndoRecord::Kind::Copy:
        for (int i = 0; i < rec.items.size(); ++i) {
            const auto &p = rec.items.at(i);
            if (!copyRecursively(p.src, p.dst, error)) {
                recordRemainingForward(i);
                return false;
            }
            undoRec.items.append(p);
        }
        return true;

    case UndoRecord::Kind::NewFolder:
        for (int i = 0; i < rec.items.size(); ++i) {
            const auto &p = rec.items.at(i);
            if (pathExistsOrSymlink(p.dst)) {
                error = QStringLiteral("Destination already exists: %1").arg(p.dst);
                recordRemainingForward(i);
                return false;
            }
            if (!QDir().mkpath(p.dst)) {
                error = QStringLiteral("Failed to recreate folder: %1").arg(p.dst);
                recordRemainingForward(i);
                return false;
            }
            undoRec.items.append(p);
        }
        return true;

    case UndoRecord::Kind::NewFile:
        for (int i = 0; i < rec.items.size(); ++i) {
            const auto &p = rec.items.at(i);
            if (pathExistsOrSymlink(p.dst)) {
                error = QStringLiteral("Destination already exists: %1").arg(p.dst);
                recordRemainingForward(i);
                return false;
            }
            QFile f(p.dst);
            if (!f.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
                error = QStringLiteral("Failed to recreate file: %1").arg(p.dst);
                recordRemainingForward(i);
                return false;
            }
            f.close();
            undoRec.items.append(p);
        }
        return true;

    case UndoRecord::Kind::Trash:
        if (!m_trash) {
            error = QStringLiteral("TrashManager unavailable");
            remainingRec.items = rec.items;
            return false;
        }
        for (int i = 0; i < rec.items.size(); ++i) {
            const auto &p = rec.items.at(i);
            QString trashName;
            if (!m_trash->moveToTrash(p.src, &trashName, &error)) {
                recordRemainingForward(i);
                return false;
            }
            undoRec.items.append({p.src, trashName});
        }
        return true;
    }
    return false;
}

} // namespace winex
