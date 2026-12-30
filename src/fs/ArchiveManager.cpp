#include "fs/ArchiveManager.h"
#include "fs/FileOperations.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QMutexLocker>
#include <QProcess>
#include <QStandardPaths>
#include <QThreadPool>
#include <QUuid>

namespace winex {

namespace {

bool hasArchiveSuffix(const QString &lower) {
    static const QStringList kExts = {
        QStringLiteral(".zip"),
        QStringLiteral(".7z"),
        QStringLiteral(".tar"),
        QStringLiteral(".tar.gz"),
        QStringLiteral(".tgz"),
        QStringLiteral(".tar.xz"),
        QStringLiteral(".txz"),
        QStringLiteral(".tar.bz2"),
        QStringLiteral(".tbz2"),
        QStringLiteral(".tar.zst"),
        QStringLiteral(".tzst"),
        QStringLiteral(".rar"),
    };
    for (const QString &ext : kExts) {
        if (lower.endsWith(ext)) return true;
    }
    return false;
}

QString stripArchiveExtension(const QString &fileName) {
    const QString lower = fileName.toLower();
    static const QStringList kCompound = {
        QStringLiteral(".tar.gz"), QStringLiteral(".tar.xz"),
        QStringLiteral(".tar.bz2"), QStringLiteral(".tar.zst"),
    };
    for (const QString &ext : kCompound) {
        if (lower.endsWith(ext)) return fileName.left(fileName.size() - ext.size());
    }
    const int dot = fileName.lastIndexOf(QLatin1Char('.'));
    return (dot > 0) ? fileName.left(dot) : (fileName + QStringLiteral("_extracted"));
}

const char *kPyZipExtractScript = R"PY(
import os, stat, sys, zipfile
archive_path, dest_dir = sys.argv[1], sys.argv[2]
os.makedirs(dest_dir, exist_ok=True)
real_dest = os.path.realpath(dest_dir)

def has_symlink_component(base, rel_path):
    cur = base
    parts = [p for p in rel_path.replace("\\", "/").split("/") if p and p != "."]
    for p in parts:
        cur = os.path.join(cur, p)
        if os.path.islink(cur):
            return True
    return False

with zipfile.ZipFile(archive_path, 'r') as zf:
    infos = zf.infolist()
    total = max(1, len(infos))
    for i, info in enumerate(infos, 1):
        mode = info.external_attr >> 16
        if stat.S_ISLNK(mode):
            raise RuntimeError("Blocked symlink entry in archive: " + info.filename)
        norm_rel = os.path.normpath(info.filename)
        if os.path.isabs(info.filename) or norm_rel == ".." or norm_rel.startswith(".." + os.sep):
            raise RuntimeError("Blocked unsafe archive path: " + info.filename)
        if has_symlink_component(real_dest, info.filename):
            raise RuntimeError("Blocked extraction through existing symlink: " + info.filename)
        target = os.path.realpath(os.path.join(real_dest, info.filename))
        if not (target == real_dest or target.startswith(real_dest + os.sep)):
            raise RuntimeError("Blocked unsafe archive path: " + info.filename)
        zf.extract(info, real_dest)
        print(f"PROGRESS|{i}|{total}|{info.filename}", flush=True)
)PY";

const char *kPyZipCompressScript = R"PY(
import os, sys, zipfile
dest_zip = os.path.abspath(sys.argv[1])
sources = sys.argv[2:]
items = []

def on_walk_error(err):
    raise err

for src in sources:
    src = os.path.abspath(src)
    if not os.path.exists(src):
        raise FileNotFoundError("Source path does not exist: " + src)
    base_dir = os.path.dirname(src)
    if os.path.isdir(src):
        for root, dirs, files in os.walk(src, onerror=on_walk_error):
            if not dirs and not files:
                items.append((root, os.path.relpath(root, base_dir) + "/"))
            for fn in files:
                full = os.path.join(root, fn)
                items.append((full, os.path.relpath(full, base_dir)))
    elif os.path.isfile(src):
        items.append((src, os.path.basename(src)))
    else:
        raise RuntimeError("Unsupported source entry: " + src)

total = max(1, len(items))
tmp_zip = dest_zip + f".tmp.{os.getpid()}"
try:
    with zipfile.ZipFile(tmp_zip, 'w', compression=zipfile.ZIP_DEFLATED) as zf:
        for i, (full, arcname) in enumerate(items, 1):
            if arcname.endswith("/") and os.path.isdir(full):
                zf.writestr(arcname, b"")
            else:
                zf.write(full, arcname)
            print(f"PROGRESS|{i}|{total}|{arcname}", flush=True)
    os.replace(tmp_zip, dest_zip)
except Exception:
    try:
        if os.path.exists(tmp_zip):
            os.remove(tmp_zip)
    except OSError:
        pass
    raise
)PY";

const char *kPyZipListScript = R"PY(
import sys, zipfile
archive_path, limit = sys.argv[1], int(sys.argv[2])
with zipfile.ZipFile(archive_path, 'r') as zf:
    for info in zf.infolist()[:limit]:
        print(info.filename)
)PY";

bool verifyAndMoveStagingTree(const QString &stagingRoot, const QString &targetRoot, QString &error) {
    const QString realStage = QFileInfo(stagingRoot).canonicalFilePath();
    if (realStage.isEmpty()) {
        error = QStringLiteral("Invalid staging directory.");
        return false;
    }

    // First verify no extracted symlinks escape stagingRoot
    QDirIterator checkIt(stagingRoot, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                         QDirIterator::Subdirectories);
    while (checkIt.hasNext()) {
        checkIt.next();
        const QFileInfo fi = checkIt.fileInfo();
        if (fi.isSymLink()) {
            const QString canon = fi.canonicalFilePath();
            if (canon.isEmpty() || !(canon == realStage || canon.startsWith(realStage + QLatin1Char('/')))) {
                error = QStringLiteral("Blocked unsafe symlink in archive: %1").arg(fi.fileName());
                return false;
            }
        }
    }

    // Move files/dirs from stagingRoot into targetRoot without following pre-existing symlinks
    if (!QDir().mkpath(targetRoot)) {
        error = QStringLiteral("Unable to create destination folder: %1").arg(targetRoot);
        return false;
    }
    auto moveDir = [&](auto &&self, const QString &srcDir, const QString &dstDir) -> bool {
        if (QFileInfo(dstDir).isSymLink()) {
            error = QStringLiteral("Blocked extraction into existing symlink: %1").arg(dstDir);
            return false;
        }
        if (!QDir().mkpath(dstDir)) {
            error = QStringLiteral("Unable to create folder: %1").arg(dstDir);
            return false;
        }
        QDir d(srcDir);
        const QFileInfoList entries = d.entryInfoList(
            QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
        for (const QFileInfo &c : entries) {
            const QString dstPath = dstDir + QLatin1Char('/') + c.fileName();
            if (QFileInfo(dstPath).isSymLink()) {
                error = QStringLiteral("Blocked overwriting existing symlink: %1").arg(dstPath);
                return false;
            }
            if (c.isDir() && !c.isSymLink()) {
                if (!self(self, c.filePath(), dstPath)) return false;
            } else {
                if (QFileInfo::exists(dstPath)) {
                    QFile::remove(dstPath);
                }
                if (!QFile::rename(c.filePath(), dstPath)) {
                    error = QStringLiteral("Failed to move extracted entry to %1").arg(dstPath);
                    return false;
                }
            }
        }
        return true;
    };

    return moveDir(moveDir, stagingRoot, targetRoot);
}

} // namespace

ArchiveManager::ArchiveManager(QObject *parent)
    : QObject(parent) {
    m_pool.setMaxThreadCount(1);
}

ArchiveManager::~ArchiveManager() {
    cancelCurrent();
    m_pool.clear();
    m_pool.waitForDone(5000);
}

QString ArchiveManager::title() const {
    QMutexLocker lk(&m_mutex);
    return m_title;
}

QString ArchiveManager::currentEntry() const {
    QMutexLocker lk(&m_mutex);
    return m_currentEntry;
}

double ArchiveManager::progress() const {
    QMutexLocker lk(&m_mutex);
    return m_progress;
}

void ArchiveManager::setState(const QString &title, const QString &entry, double prog) {
    {
        QMutexLocker lk(&m_mutex);
        m_title = title;
        m_currentEntry = entry;
        m_progress = prog;
    }
    emit progressChanged();
}

bool ArchiveManager::isArchivePath(const QString &path) const {
    return hasArchiveSuffix(QFileInfo(path).fileName().toLower());
}

QString ArchiveManager::defaultExtractDir(const QString &archivePath) const {
    QFileInfo fi(archivePath);
    const QString stem = stripArchiveExtension(fi.fileName());
    return QDir::cleanPath(fi.absolutePath() + QLatin1Char('/') + stem);
}

QString ArchiveManager::defaultZipPath(const QStringList &sources) const {
    if (sources.isEmpty()) return QString();
    QFileInfo first(QDir::cleanPath(sources.first()));
    const QString parentDir = first.absolutePath();
    QString base;
    if (sources.size() == 1) {
        base = first.isDir() ? first.fileName() : first.completeBaseName();
        if (base.isEmpty()) base = first.fileName();
    } else {
        base = QFileInfo(parentDir).fileName();
        if (base.isEmpty()) base = QStringLiteral("Archive");
    }
    return FileOperations::uniqueSiblingPath(parentDir + QLatin1Char('/') + base + QStringLiteral(".zip"));
}

QStringList ArchiveManager::listArchiveEntries(const QString &archivePath, int maxEntries) const {
    const QFileInfo fi(archivePath);
    if (!fi.exists() || !fi.isFile()) return {};
    const QString absArchive = fi.absoluteFilePath();
    const QString lower = fi.fileName().toLower();
    QStringList out;

    auto collectLines = [&](const QByteArray &raw) {
        const QList<QByteArray> lines = raw.split('\n');
        for (const QByteArray &line : lines) {
            const QString s = QString::fromUtf8(line).trimmed();
            if (!s.isEmpty()) {
                out.append(s);
                if (out.size() >= maxEntries) break;
            }
        }
    };

    if (lower.endsWith(QStringLiteral(".zip"))) {
        const QString py = QStandardPaths::findExecutable(QStringLiteral("python3"));
        if (!py.isEmpty()) {
            QProcess p;
            p.start(py, {QStringLiteral("-c"), QString::fromUtf8(kPyZipListScript), absArchive, QString::number(maxEntries)});
            if (p.waitForFinished(5000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0) {
                collectLines(p.readAllStandardOutput());
                return out;
            }
        }
        const QString unzip = QStandardPaths::findExecutable(QStringLiteral("unzip"));
        if (!unzip.isEmpty()) {
            QProcess p;
            p.start(unzip, {QStringLiteral("-Z1"), absArchive});
            if (p.waitForFinished(5000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0) {
                collectLines(p.readAllStandardOutput());
                return out;
            }
        }
    }

    if (lower.contains(QStringLiteral(".tar")) || lower.endsWith(QStringLiteral(".tgz")) ||
        lower.endsWith(QStringLiteral(".txz")) || lower.endsWith(QStringLiteral(".tbz2")) ||
        lower.endsWith(QStringLiteral(".tzst"))) {
        const QString tar = QStandardPaths::findExecutable(QStringLiteral("tar"));
        if (!tar.isEmpty()) {
            QProcess p;
            p.start(tar, {QStringLiteral("-tf"), absArchive});
            if (p.waitForFinished(5000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0) {
                collectLines(p.readAllStandardOutput());
                return out;
            }
        }
    }

    if (lower.endsWith(QStringLiteral(".rar"))) {
        const QString unrar = QStandardPaths::findExecutable(QStringLiteral("unrar"));
        if (!unrar.isEmpty()) {
            QProcess p;
            p.start(unrar, {QStringLiteral("lb"), QStringLiteral("--"), absArchive});
            if (p.waitForFinished(5000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0) {
                collectLines(p.readAllStandardOutput());
                return out;
            }
        }
    }

    const QString bsdtar = QStandardPaths::findExecutable(QStringLiteral("bsdtar"));
    if (!bsdtar.isEmpty()) {
        QProcess p;
        p.start(bsdtar, {QStringLiteral("-tf"), absArchive});
        if (p.waitForFinished(5000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0) {
            collectLines(p.readAllStandardOutput());
            return out;
        }
    }

    QString sevenZ = QStandardPaths::findExecutable(QStringLiteral("7z"));
    if (sevenZ.isEmpty()) sevenZ = QStandardPaths::findExecutable(QStringLiteral("7zz"));
    if (!sevenZ.isEmpty()) {
        QProcess p;
        p.start(sevenZ, {QStringLiteral("l"), QStringLiteral("-slt"), QStringLiteral("--"), absArchive});
        if (p.waitForFinished(5000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0) {
            const QList<QByteArray> lines = p.readAllStandardOutput().split('\n');
            bool pastHeader = false;
            for (const QByteArray &line : lines) {
                const QString s = QString::fromUtf8(line).trimmed();
                if (s == QStringLiteral("----------")) { pastHeader = true; continue; }
                if (pastHeader && s.startsWith(QStringLiteral("Path = "))) {
                    const QString entry = s.mid(7).trimmed();
                    if (!entry.isEmpty()) {
                        out.append(entry);
                        if (out.size() >= maxEntries) break;
                    }
                }
            }
            return out;
        }
    }
    return out;
}

void ArchiveManager::cancelCurrent() {
    m_cancelled.store(true);
}

void ArchiveManager::extractArchive(const QString &archivePath, const QString &destDir, bool openWhenDone) {
    if (m_busy.exchange(true)) {
        emit archiveError(QStringLiteral("Another archive operation is already in progress."));
        return;
    }
    m_cancelled.store(false);

    const QString cleanArchive = QFileInfo(archivePath).absoluteFilePath();
    const QString targetDir = destDir.trimmed().isEmpty() ? defaultExtractDir(cleanArchive) : QDir::cleanPath(destDir.trimmed());
    const QString fileName = QFileInfo(cleanArchive).fileName();

    setState(QStringLiteral("Extracting %1").arg(fileName), QStringLiteral("Preparing..."), 0.0);

    m_pool.start([this, cleanArchive, targetDir, fileName, openWhenDone]() {
        bool ok = false;
        QString errMsg;

        const QFileInfo arcInfo(cleanArchive);
        if (!arcInfo.exists() || !arcInfo.isFile()) {
            errMsg = QStringLiteral("Archive does not exist: %1").arg(cleanArchive);
        } else {
            const QString lower = fileName.toLower();
            QString exe;
            QStringList args;
            bool parsePythonProgress = false;
            bool useStaging = false;
            QString stagingDir;

            const QString py = QStandardPaths::findExecutable(QStringLiteral("python3"));
            const QString unzip = QStandardPaths::findExecutable(QStringLiteral("unzip"));
            const QString bsdtar = QStandardPaths::findExecutable(QStringLiteral("bsdtar"));
            const QString tar = QStandardPaths::findExecutable(QStringLiteral("tar"));
            QString sevenZ = QStandardPaths::findExecutable(QStringLiteral("7z"));
            if (sevenZ.isEmpty()) sevenZ = QStandardPaths::findExecutable(QStringLiteral("7zz"));
            const QString unrar = QStandardPaths::findExecutable(QStringLiteral("unrar"));

            const QString stagingParent = QFileInfo(targetDir).absolutePath();
            auto prepareStaging = [&]() -> bool {
                stagingDir = stagingParent + QStringLiteral("/.winex-extract-") + QUuid::createUuid().toString(QUuid::Id128);
                if (!QDir().mkpath(stagingDir)) {
                    errMsg = QStringLiteral("Unable to create extraction staging folder: %1").arg(stagingDir);
                    return false;
                }
                useStaging = true;
                return true;
            };

            if (lower.endsWith(QStringLiteral(".zip"))) {
                if (!py.isEmpty()) {
                    if (!QDir().mkpath(targetDir)) {
                        errMsg = QStringLiteral("Unable to create destination folder: %1").arg(targetDir);
                    } else {
                        exe = py;
                        args = {QStringLiteral("-c"), QString::fromUtf8(kPyZipExtractScript), cleanArchive, targetDir};
                        parsePythonProgress = true;
                    }
                } else if (!unzip.isEmpty() && prepareStaging()) {
                    exe = unzip;
                    args = {QStringLiteral("-o"), cleanArchive, QStringLiteral("-d"), stagingDir};
                } else if (!bsdtar.isEmpty() && prepareStaging()) {
                    exe = bsdtar;
                    args = {QStringLiteral("-xf"), cleanArchive, QStringLiteral("-C"), stagingDir};
                } else if (!sevenZ.isEmpty() && prepareStaging()) {
                    exe = sevenZ;
                    args = {QStringLiteral("x"), QStringLiteral("-y"), QStringLiteral("-o") + stagingDir, QStringLiteral("--"), cleanArchive};
                }
            } else if (lower.contains(QStringLiteral(".tar")) || lower.endsWith(QStringLiteral(".tgz")) ||
                       lower.endsWith(QStringLiteral(".txz")) || lower.endsWith(QStringLiteral(".tbz2")) ||
                       lower.endsWith(QStringLiteral(".tzst"))) {
                if (!tar.isEmpty() && prepareStaging()) {
                    exe = tar;
                    args = {QStringLiteral("-xvf"), cleanArchive, QStringLiteral("-C"), stagingDir};
                } else if (!bsdtar.isEmpty() && prepareStaging()) {
                    exe = bsdtar;
                    args = {QStringLiteral("-xvf"), cleanArchive, QStringLiteral("-C"), stagingDir};
                }
            } else if (lower.endsWith(QStringLiteral(".7z"))) {
                if (!sevenZ.isEmpty() && prepareStaging()) {
                    exe = sevenZ;
                    args = {QStringLiteral("x"), QStringLiteral("-y"), QStringLiteral("-o") + stagingDir, QStringLiteral("--"), cleanArchive};
                } else if (!bsdtar.isEmpty() && prepareStaging()) {
                    exe = bsdtar;
                    args = {QStringLiteral("-xf"), cleanArchive, QStringLiteral("-C"), stagingDir};
                }
            } else if (lower.endsWith(QStringLiteral(".rar"))) {
                if (!unrar.isEmpty() && prepareStaging()) {
                    exe = unrar;
                    args = {QStringLiteral("x"), QStringLiteral("-o+"), QStringLiteral("--"), cleanArchive, stagingDir + QLatin1Char('/')};
                } else if (!sevenZ.isEmpty() && prepareStaging()) {
                    exe = sevenZ;
                    args = {QStringLiteral("x"), QStringLiteral("-y"), QStringLiteral("-o") + stagingDir, QStringLiteral("--"), cleanArchive};
                } else if (!bsdtar.isEmpty() && prepareStaging()) {
                    exe = bsdtar;
                    args = {QStringLiteral("-xf"), cleanArchive, QStringLiteral("-C"), stagingDir};
                }
            }

            if (exe.isEmpty() && errMsg.isEmpty()) {
                errMsg = QStringLiteral("No extractor tool installed for %1 (install unzip, p7zip, or libarchive).").arg(fileName);
            } else if (!exe.isEmpty()) {
                QProcess proc;
                proc.start(exe, args);
                if (!proc.waitForStarted(5000)) {
                    errMsg = QStringLiteral("Failed to launch %1").arg(exe);
                } else {
                    QByteArray buf;
                    QByteArray errBuf;
                    while (proc.state() != QProcess::NotRunning) {
                        if (m_cancelled.load()) {
                            proc.kill();
                            proc.waitForFinished(2000);
                            errMsg = QStringLiteral("Extraction cancelled.");
                            break;
                        }
                        proc.waitForReadyRead(100);
                        buf.append(proc.readAllStandardOutput());
                        errBuf.append(proc.readAllStandardError());
                        int nl = -1;
                        while ((nl = buf.indexOf('\n')) >= 0) {
                            const QString line = QString::fromUtf8(buf.left(nl)).trimmed();
                            buf.remove(0, nl + 1);
                            if (parsePythonProgress && line.startsWith(QStringLiteral("PROGRESS|"))) {
                                const QStringList parts = line.split(QLatin1Char('|'));
                                if (parts.size() >= 4) {
                                    const double cur = parts[1].toDouble();
                                    const double tot = qMax(1.0, parts[2].toDouble());
                                    setState(QStringLiteral("Extracting %1").arg(fileName), parts[3], cur / tot);
                                }
                            } else if (!line.isEmpty()) {
                                setState(QStringLiteral("Extracting %1").arg(fileName), line, -1.0);
                            }
                        }
                    }
                    errBuf.append(proc.readAllStandardError());
                    if (!m_cancelled.load()) {
                        if (proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0) {
                            if (useStaging) {
                                ok = verifyAndMoveStagingTree(stagingDir, targetDir, errMsg);
                            } else {
                                ok = true;
                            }
                        } else {
                            const QString stderrStr = QString::fromUtf8(errBuf).trimmed();
                            errMsg = stderrStr.isEmpty() ? QStringLiteral("Extraction failed (exit %1)").arg(proc.exitCode()) : stderrStr;
                        }
                    }
                }
            }
            if (useStaging && !stagingDir.isEmpty()) {
                QDir(stagingDir).removeRecursively();
            }
        }

        m_busy.store(false);
        setState(QString(), QString(), 0.0);

        if (ok) {
            emit directoryMutated(QFileInfo(targetDir).absolutePath());
            emit directoryMutated(targetDir);
            emit archiveCompleted(QStringLiteral("Extracted to %1").arg(QFileInfo(targetDir).fileName()),
                                  targetDir, openWhenDone);
        } else {
            emit archiveError(errMsg);
        }
    });
}

void ArchiveManager::compressToZip(const QStringList &sources, const QString &destZipPath) {
    if (sources.isEmpty()) return;
    if (m_busy.exchange(true)) {
        emit archiveError(QStringLiteral("Another archive operation is already in progress."));
        return;
    }
    m_cancelled.store(false);

    const QString zipOut = destZipPath.trimmed().isEmpty() ? defaultZipPath(sources) : QDir::cleanPath(destZipPath.trimmed());
    const QString zipName = QFileInfo(zipOut).fileName();

    setState(QStringLiteral("Compressing to %1").arg(zipName), QStringLiteral("Scanning files..."), 0.0);

    m_pool.start([this, sources, zipOut, zipName]() {
        bool ok = false;
        QString errMsg;

        const QString py = QStandardPaths::findExecutable(QStringLiteral("python3"));
        const QString zipBin = QStandardPaths::findExecutable(QStringLiteral("zip"));

        QString exe;
        QStringList args;
        QString workDir;
        bool parsePythonProgress = false;

        if (!py.isEmpty()) {
            exe = py;
            args << QStringLiteral("-c") << QString::fromUtf8(kPyZipCompressScript) << zipOut;
            for (const QString &s : sources) args << QFileInfo(QDir::cleanPath(s)).absoluteFilePath();
            parsePythonProgress = true;
        } else if (!zipBin.isEmpty()) {
            exe = zipBin;
            workDir = QFileInfo(QDir::cleanPath(sources.first())).absolutePath();
            args << QStringLiteral("-r") << QStringLiteral("--") << zipOut;
            for (const QString &s : sources) {
                const QString fn = QFileInfo(QDir::cleanPath(s)).fileName();
                if (!fn.isEmpty()) args << (QStringLiteral("./") + fn);
            }
        } else {
            errMsg = QStringLiteral("Neither python3 nor zip is installed.");
        }

        if (!exe.isEmpty()) {
            QProcess proc;
            if (!workDir.isEmpty()) proc.setWorkingDirectory(workDir);
            proc.start(exe, args);
            if (!proc.waitForStarted(5000)) {
                errMsg = QStringLiteral("Failed to launch %1").arg(exe);
            } else {
                QByteArray buf;
                QByteArray errBuf;
                while (proc.state() != QProcess::NotRunning) {
                    if (m_cancelled.load()) {
                        proc.kill();
                        proc.waitForFinished(2000);
                        QFile::remove(zipOut);
                        errMsg = QStringLiteral("Compression cancelled.");
                        break;
                    }
                    proc.waitForReadyRead(100);
                    buf.append(proc.readAllStandardOutput());
                    errBuf.append(proc.readAllStandardError());
                    int nl = -1;
                    while ((nl = buf.indexOf('\n')) >= 0) {
                        const QString line = QString::fromUtf8(buf.left(nl)).trimmed();
                        buf.remove(0, nl + 1);
                        if (parsePythonProgress && line.startsWith(QStringLiteral("PROGRESS|"))) {
                            const QStringList parts = line.split(QLatin1Char('|'));
                            if (parts.size() >= 4) {
                                const double cur = parts[1].toDouble();
                                const double tot = qMax(1.0, parts[2].toDouble());
                                setState(QStringLiteral("Compressing to %1").arg(zipName), parts[3], cur / tot);
                            }
                        } else if (!line.isEmpty()) {
                            setState(QStringLiteral("Compressing to %1").arg(zipName), line, -1.0);
                        }
                    }
                }
                errBuf.append(proc.readAllStandardError());
                if (!m_cancelled.load()) {
                    if (proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0 && QFileInfo::exists(zipOut)) {
                        ok = true;
                    } else {
                        QFile::remove(zipOut);
                        const QString stderrStr = QString::fromUtf8(errBuf).trimmed();
                        errMsg = stderrStr.isEmpty() ? QStringLiteral("Compression failed (exit %1)").arg(proc.exitCode()) : stderrStr;
                    }
                }
            }
        }

        m_busy.store(false);
        setState(QString(), QString(), 0.0);

        if (ok) {
            emit directoryMutated(QFileInfo(zipOut).absolutePath());
            emit archiveCompleted(QStringLiteral("Created %1").arg(zipName), zipOut, false);
        } else {
            emit archiveError(errMsg);
        }
    });
}

} // namespace winex
