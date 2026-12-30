#include "fs/TrashManager.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTextStream>
#include <QUrl>

#ifdef Q_OS_UNIX
#include <sys/stat.h>
#endif

namespace winex {

namespace {

bool pathExistsOrSymlink(const QString &path) {
    QFileInfo fi(QDir::cleanPath(path));
    return fi.exists() || fi.isSymLink();
}

bool isValidTrashName(const QString &name) {
    if (name.isEmpty() || name == QStringLiteral(".") || name == QStringLiteral("..")) {
        return false;
    }
    if (name.contains(QLatin1Char('/')) || name.contains(QChar(0))) {
        return false;
    }
    return true;
}

bool isSafeAbsoluteRestorePath(const QString &path) {
    if (path.isEmpty() || !path.startsWith(QLatin1Char('/')) || path.contains(QChar(0))) {
        return false;
    }
    const QStringList parts = path.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if (parts.isEmpty()) return false;
    for (const QString &seg : parts) {
        if (seg == QStringLiteral("..") || seg == QStringLiteral(".")) {
            return false;
        }
    }
    return true;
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

bool copyRecursiveLocal(const QString &rawSrc, const QString &rawDst, QString *error) {
    const QString src = QDir::cleanPath(rawSrc);
    const QString dst = QDir::cleanPath(rawDst);
    if (isSpecialNonRegularFile(src)) {
        if (error) *error = QStringLiteral("Cannot copy special file %1").arg(src);
        return false;
    }
    QFileInfo info(src);
    if (info.isSymLink()) {
        if (!QFile::link(info.readSymLink(), dst)) {
            if (error) *error = QStringLiteral("Cannot copy symlink %1").arg(src);
            return false;
        }
        return true;
    }
    if (info.isDir()) {
        if (!QDir().mkpath(dst)) {
            if (error) *error = QStringLiteral("Cannot create dir %1").arg(dst);
            return false;
        }
        QDir dir(src);
        const QFileInfoList children = dir.entryInfoList(
            QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
        for (const QFileInfo &c : children) {
            if (!copyRecursiveLocal(c.filePath(), dst + QLatin1Char('/') + c.fileName(), error)) {
                QDir(dst).removeRecursively();
                return false;
            }
        }
        return true;
    }
    if (pathExistsOrSymlink(dst)) {
        if (error) *error = QStringLiteral("Destination already exists: %1").arg(dst);
        return false;
    }
    if (!QFile::copy(src, dst)) {
        if (error) *error = QStringLiteral("Cannot copy file %1").arg(src);
        return false;
    }
    return true;
}

bool removeRecursiveLocal(const QString &rawPath, QString *error) {
    const QString path = QDir::cleanPath(rawPath);
    if (path.isEmpty() || path == QStringLiteral("/")) {
        if (error) *error = QStringLiteral("Refusing to remove invalid path: %1").arg(rawPath);
        return false;
    }
    QFileInfo info(path);
    if (!info.exists() && !info.isSymLink()) return true;
    if (info.isDir() && !info.isSymLink()) {
        if (!QDir(path).removeRecursively()) {
            if (error) *error = QStringLiteral("Cannot remove directory %1").arg(path);
            return false;
        }
        return true;
    }
    if (!QFile::remove(path)) {
        if (error) *error = QStringLiteral("Cannot remove file %1").arg(path);
        return false;
    }
    return true;
}

bool moveAcrossDevices(const QString &rawSrc, const QString &rawDst, QString *error) {
    const QString src = QDir::cleanPath(rawSrc);
    const QString dst = QDir::cleanPath(rawDst);
    if (pathExistsOrSymlink(dst)) {
        if (error) *error = QStringLiteral("Destination already exists: %1").arg(dst);
        return false;
    }
    if (QFile::rename(src, dst)) {
        return true;
    }
    if (!copyRecursiveLocal(src, dst, error)) {
        removeRecursiveLocal(dst, nullptr);
        return false;
    }
    if (!removeRecursiveLocal(src, error)) {
        return false;
    }
    return true;
}

QString encodeTrashPath(const QString &path) {
    // FreeDesktop Trash spec: percent-encode bytes except unreserved and '/'
    const QByteArray encoded = QUrl::toPercentEncoding(path, "/");
    return QString::fromUtf8(encoded);
}

QString decodeTrashPath(const QString &encoded) {
    return QUrl::fromPercentEncoding(encoded.toUtf8());
}

} // namespace

TrashManager::TrashManager(const QString &trashRootOverride, QObject *parent)
    : QObject(parent) {
    if (!trashRootOverride.isEmpty()) {
        m_trashRoot = QDir::cleanPath(trashRootOverride);
    } else {
        const QString dataHome = qEnvironmentVariable("XDG_DATA_HOME",
                                                      QDir::homePath() + QStringLiteral("/.local/share"));
        m_trashRoot = QDir::cleanPath(dataHome + QStringLiteral("/Trash"));
    }
}

bool TrashManager::ensureDirs(QString *outError) const {
    QDir dir;
    if (!dir.mkpath(filesDir()) || !dir.mkpath(infoDir())) {
        if (outError) {
            *outError = QStringLiteral("Failed to initialize Trash directory at %1").arg(m_trashRoot);
        }
        return false;
    }
    return true;
}

QString TrashManager::uniqueTrashName(const QString &baseName) const {
    QString candidate = baseName;
    int counter = 2;
    while (pathExistsOrSymlink(filesDir() + QLatin1Char('/') + candidate) ||
           pathExistsOrSymlink(infoDir() + QLatin1Char('/') + candidate + QStringLiteral(".trashinfo"))) {
        const int dot = baseName.lastIndexOf(QLatin1Char('.'));
        if (dot > 0) {
            candidate = baseName.left(dot) + QStringLiteral(".%1").arg(counter++) + baseName.mid(dot);
        } else {
            candidate = baseName + QStringLiteral(".%1").arg(counter++);
        }
    }
    return candidate;
}

bool TrashManager::moveToTrash(const QString &sourcePath, QString *outTrashName, QString *outError) {
    if (!ensureDirs(outError)) {
        return false;
    }

    const QString cleanSource = QDir::cleanPath(sourcePath);
    if (cleanSource.isEmpty() || cleanSource == QStringLiteral("/")) {
        if (outError) *outError = QStringLiteral("Invalid path for Trash: %1").arg(sourcePath);
        return false;
    }

    QFileInfo srcInfo(cleanSource);
    if (!srcInfo.exists() && !srcInfo.isSymLink()) {
        if (outError) *outError = QStringLiteral("Source path does not exist: %1").arg(sourcePath);
        return false;
    }
    if (srcInfo.fileName().isEmpty()) {
        if (outError) *outError = QStringLiteral("Invalid file name for Trash: %1").arg(sourcePath);
        return false;
    }

    const QString absPath = srcInfo.absoluteFilePath();
    const QString trashName = uniqueTrashName(srcInfo.fileName());
    const QString infoPath = infoDir() + QLatin1Char('/') + trashName + QStringLiteral(".trashinfo");
    const QString dstPath = filesDir() + QLatin1Char('/') + trashName;

    QFile infoFile(infoPath);
    if (!infoFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        if (outError) *outError = QStringLiteral("Cannot write trashinfo: %1").arg(infoPath);
        return false;
    }
    bool infoWriteOk = false;
    {
        QTextStream ts(&infoFile);
        ts << "[Trash Info]\n";
        ts << "Path=" << encodeTrashPath(absPath) << "\n";
        ts << "DeletionDate=" << QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss")) << "\n";
        ts.flush();
        infoWriteOk = (ts.status() == QTextStream::Ok) && infoFile.flush() && (infoFile.error() == QFileDevice::NoError);
    }
    infoFile.close();
    if (!infoWriteOk || infoFile.error() != QFileDevice::NoError) {
        QFile::remove(infoPath);
        if (outError) *outError = QStringLiteral("Failed to write trashinfo: %1").arg(infoPath);
        return false;
    }

    if (!moveAcrossDevices(absPath, dstPath, outError)) {
        QFile::remove(infoPath);
        removeRecursiveLocal(dstPath, nullptr);
        return false;
    }

    if (outTrashName) {
        *outTrashName = trashName;
    }
    emit trashChanged();
    return true;
}

bool TrashManager::restoreFromTrash(const QString &trashName, QString *outRestoredPath, QString *outError) {
    if (!isValidTrashName(trashName)) {
        if (outError) *outError = QStringLiteral("Invalid trash entry name: %1").arg(trashName);
        return false;
    }
    const QString infoPath = infoDir() + QLatin1Char('/') + trashName + QStringLiteral(".trashinfo");
    const QString filePath = filesDir() + QLatin1Char('/') + trashName;

    QFile infoFile(infoPath);
    if (!infoFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        if (outError) *outError = QStringLiteral("Missing trashinfo for %1").arg(trashName);
        return false;
    }

    QString originalPath;
    QTextStream ts(&infoFile);
    while (!ts.atEnd()) {
        const QString line = ts.readLine().trimmed();
        if (line.startsWith(QStringLiteral("Path="))) {
            originalPath = decodeTrashPath(line.mid(5));
            break;
        }
    }
    infoFile.close();

    if (!isSafeAbsoluteRestorePath(originalPath)) {
        if (outError) *outError = QStringLiteral("Invalid trashinfo path for %1").arg(trashName);
        return false;
    }
    originalPath = QDir::cleanPath(originalPath);

    QFileInfo origInfo(originalPath);
    if (!QDir().mkpath(origInfo.absolutePath())) {
        if (outError) *outError = QStringLiteral("Cannot recreate parent folder: %1").arg(origInfo.absolutePath());
        return false;
    }

    QString targetPath = originalPath;
    if (pathExistsOrSymlink(targetPath)) {
        const QString dirPath = origInfo.absolutePath();
        const QString base = origInfo.completeBaseName();
        const QString ext = origInfo.suffix();
        int n = 2;
        do {
            const QString candidateName = ext.isEmpty()
                ? QStringLiteral("%1 (%2)").arg(base).arg(n++)
                : QStringLiteral("%1 (%2).%3").arg(base).arg(n++).arg(ext);
            targetPath = dirPath + QLatin1Char('/') + candidateName;
        } while (pathExistsOrSymlink(targetPath));
    }

    if (!moveAcrossDevices(filePath, targetPath, outError)) {
        return false;
    }

    QFile::remove(infoPath);
    if (outRestoredPath) {
        *outRestoredPath = targetPath;
    }
    emit trashChanged();
    return true;
}

bool TrashManager::deleteFromTrash(const QString &trashName, QString *outError) {
    if (!isValidTrashName(trashName)) {
        if (outError) *outError = QStringLiteral("Invalid trash entry name: %1").arg(trashName);
        return false;
    }
    const QString infoPath = infoDir() + QLatin1Char('/') + trashName + QStringLiteral(".trashinfo");
    const QString filePath = filesDir() + QLatin1Char('/') + trashName;
    if (!removeRecursiveLocal(filePath, outError)) {
        return false;
    }
    if (pathExistsOrSymlink(infoPath) && !QFile::remove(infoPath)) {
        if (outError) *outError = QStringLiteral("Cannot remove trashinfo %1").arg(infoPath);
        return false;
    }
    emit trashChanged();
    return true;
}

bool TrashManager::emptyTrash(QString *outError) {
    const auto items = listItems();
    for (const TrashItem &item : items) {
        if (!deleteFromTrash(item.trashName, outError)) {
            return false;
        }
    }
    // Also clean any orphaned entries left in files/ or info/
    QDir fdir(filesDir());
    if (fdir.exists()) {
        for (const QFileInfo &fi : fdir.entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot)) {
            if (!removeRecursiveLocal(fi.filePath(), outError)) {
                return false;
            }
        }
    }
    QDir idir(infoDir());
    if (idir.exists()) {
        for (const QFileInfo &fi : idir.entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot)) {
            if (!removeRecursiveLocal(fi.filePath(), outError)) {
                return false;
            }
        }
    }
    emit trashChanged();
    return true;
}

QVector<TrashItem> TrashManager::listItems() const {
    QVector<TrashItem> out;
    QDir idir(infoDir());
    if (!idir.exists()) {
        return out;
    }

    const QFileInfoList infoFiles = idir.entryInfoList({QStringLiteral("*.trashinfo")}, QDir::Files);
    for (const QFileInfo &fi : infoFiles) {
        const QString name = fi.fileName().chopped(10); // strip ".trashinfo"
        const QString storedPath = filesDir() + QLatin1Char('/') + name;
        QFileInfo storedInfo(storedPath);
        if (!storedInfo.exists() && !storedInfo.isSymLink()) {
            continue;
        }

        TrashItem item;
        item.trashName = name;
        item.trashFilePath = storedPath;
        item.isDir = storedInfo.isDir();
        item.size = item.isDir ? 0 : storedInfo.size();

        QFile f(fi.filePath());
        if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            while (!ts.atEnd()) {
                const QString line = ts.readLine().trimmed();
                if (line.startsWith(QStringLiteral("Path="))) {
                    item.originalPath = decodeTrashPath(line.mid(5));
                } else if (line.startsWith(QStringLiteral("DeletionDate="))) {
                    item.deletionDate = line.mid(13);
                }
            }
        }
        out.append(item);
    }
    return out;
}

QVariantList TrashManager::listItemsVariant() const {
    QVariantList list;
    const auto items = listItems();
    for (const TrashItem &it : items) {
        list.append(QVariantMap{
            {QStringLiteral("trashName"), it.trashName},
            {QStringLiteral("trashFilePath"), it.trashFilePath},
            {QStringLiteral("originalPath"), it.originalPath},
            {QStringLiteral("deletionDate"), it.deletionDate},
            {QStringLiteral("size"), it.size},
            {QStringLiteral("isDir"), it.isDir},
        });
    }
    return list;
}

bool TrashManager::restoreItem(const QString &trashName) {
    QString err;
    if (!restoreFromTrash(trashName, nullptr, &err)) {
        emit trashError(err.isEmpty() ? QStringLiteral("Failed to restore item from Recycle Bin.") : err);
        return false;
    }
    return true;
}

bool TrashManager::deleteItemPermanently(const QString &trashName) {
    QString err;
    if (!deleteFromTrash(trashName, &err)) {
        emit trashError(err.isEmpty() ? QStringLiteral("Failed to delete item from Recycle Bin.") : err);
        return false;
    }
    return true;
}

bool TrashManager::emptyAll() {
    QString err;
    if (!emptyTrash(&err)) {
        emit trashError(err.isEmpty() ? QStringLiteral("Failed to empty Recycle Bin.") : err);
        return false;
    }
    return true;
}

} // namespace winex
