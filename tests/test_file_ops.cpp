#include "core/SettingsStore.h"
#include "core/UndoStack.h"
#include "fs/ArchiveManager.h"
#include "fs/AsyncDirLoader.h"
#include "fs/FileOperations.h"
#include "fs/SearchEngine.h"
#include "fs/TrashManager.h"
#include "media/MetadataLoader.h"
#include "media/ThumbnailProvider.h"
#include "models/FileListModel.h"
#include "models/TabManager.h"
#include "platform/PlatformBridge.h"

#include <QBuffer>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSignalSpy>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

class FileOpsTest : public QObject {
    Q_OBJECT

private slots:
    void createRenameUndoRedo() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());

        winex::TrashManager trash(tmp.path() + QStringLiteral("/Trash"));
        winex::UndoStack undo(&trash);
        winex::FileOperations ops(&trash, &undo);

        const QString folder = ops.createFolder(tmp.path(), QStringLiteral("Photos"));
        QVERIFY(QDir(folder).exists());
        QVERIFY(undo.canUndo());

        QString renamed;
        QVERIFY(ops.renameItem(folder, QStringLiteral("Media"), &renamed));
        QVERIFY(!QDir(folder).exists());
        QVERIFY(QDir(renamed).exists());

        // Undo rename
        QVERIFY(undo.undo());
        QVERIFY(QDir(folder).exists());
        QVERIFY(!QDir(renamed).exists());

        // Redo rename
        QVERIFY(undo.redo());
        QVERIFY(QDir(renamed).exists());
    }

    void trashRestoreAndUndo() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());

        winex::TrashManager trash(tmp.path() + QStringLiteral("/Trash"));
        winex::UndoStack undo(&trash);
        winex::FileOperations ops(&trash, &undo);

        const QString file = tmp.path() + QStringLiteral("/note.txt");
        {
            QFile f(file);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("hello winex");
        }

        QSignalSpy doneSpy(&ops, &winex::FileOperations::operationCompleted);
        ops.trashItems({file});
        QVERIFY(doneSpy.wait(5000));
        QCoreApplication::processEvents();

        QVERIFY(!QFile::exists(file));
        QCOMPARE(trash.listItems().size(), 1);
        QVERIFY(undo.canUndo());

        // Undo Trash restores the file back to original path
        QVERIFY(undo.undo());
        QVERIFY(QFile::exists(file));
        QCOMPARE(trash.listItems().size(), 0);
    }

    void copyConflictKeepBothAndReplace() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());

        const QString srcDir = tmp.path() + QStringLiteral("/src");
        const QString dstDir = tmp.path() + QStringLiteral("/dst");
        QVERIFY(QDir().mkpath(srcDir));
        QVERIFY(QDir().mkpath(dstDir));

        const QString srcFile = srcDir + QStringLiteral("/data.txt");
        const QString dstFile = dstDir + QStringLiteral("/data.txt");
        {
            QFile f(srcFile);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("NEW_DATA");
        }
        {
            QFile f(dstFile);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("OLD_DATA");
        }

        winex::TrashManager trash(tmp.path() + QStringLiteral("/Trash"));
        winex::UndoStack undo(&trash);
        winex::FileOperations ops(&trash, &undo);

        // KeepBoth resolution
        ops.setConflictResolver([](const QString &, const QString &) {
            return winex::ConflictResolution{winex::ConflictAction::KeepBoth, false};
        });
        QSignalSpy doneSpy(&ops, &winex::FileOperations::operationCompleted);
        ops.copyItems({srcFile}, dstDir);
        QVERIFY(doneSpy.wait(5000));
        QVERIFY(QFile::exists(dstDir + QStringLiteral("/data (2).txt")));

        // Replace resolution
        ops.setConflictResolver([](const QString &, const QString &) {
            return winex::ConflictResolution{winex::ConflictAction::Replace, false};
        });
        doneSpy.clear();
        ops.copyItems({srcFile}, dstDir);
        QVERIFY(doneSpy.wait(5000));

        QFile check(dstFile);
        QVERIFY(check.open(QIODevice::ReadOnly));
        QCOMPARE(check.readAll(), QByteArray("NEW_DATA"));
    }

    void keyboardNavTypeAheadAndColumnResize() {
        winex::FileListModel model;
        QVector<winex::FileEntry> entries;
        for (const QString &name : {QStringLiteral("aespa"), QStringLiteral("HEARTS2HEARTS"), QStringLiteral("IVE"), QStringLiteral("NewJeans")}) {
            winex::FileEntry e;
            e.name = name;
            e.path = QStringLiteral("/tmp/") + name;
            e.isDir = true;
            e.typeDescription = QStringLiteral("File folder");
            entries.append(e);
        }
        model.appendEntries(entries);

        // Move down from unselected -> row 0 ("aespa")
        QCOMPARE(model.moveSelection(1, false), 0);
        QCOMPARE(model.selectedPaths(), QStringList{QStringLiteral("/tmp/aespa")});

        // Shift+Down -> range 0..1
        QCOMPARE(model.moveSelection(1, true), 1);
        QCOMPARE(model.selectedPaths().size(), 2);

        // Type-ahead prefix search
        QCOMPARE(model.findRowByPrefix(QStringLiteral("he")), 1);
        QCOMPARE(model.findRowByPrefix(QStringLiteral("new")), 3);

        // Jump to edge
        QCOMPARE(model.jumpToEdge(true, false), 3);
        QCOMPARE(model.jumpToEdge(false, false), 0);

        // Column width & auto-fit
        model.setColumnWidth(QStringLiteral("name"), 340);
        QVERIFY(model.extraColumns().contains(QStringLiteral("name:340")));
        const int fitted = model.autoFitColumnWidth(QStringLiteral("name"));
        QVERIFY(fitted >= 64 && fitted <= 520);
    }

    void multiFileBatchMetadataEdit() {
        if (QStandardPaths::findExecutable(QStringLiteral("exiftool")).isEmpty()) {
            QSKIP("exiftool not installed");
        }
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());

        QStringList imgs;
        for (int i = 1; i <= 2; ++i) {
            const QString p = tmp.path() + QStringLiteral("/pic_%1.jpg").arg(i);
            QImage img(16, 16, QImage::Format_RGB32);
            img.fill(Qt::blue);
            QVERIFY(img.save(p, "JPEG"));
            imgs.append(p);
        }

        winex::PlatformBridge bridge;
        const QVariantMap summary = bridge.inspectMultipleProperties(imgs);
        QCOMPARE(summary.value(QStringLiteral("count")).toInt(), 2);
        QCOMPARE(summary.value(QStringLiteral("fileCount")).toInt(), 2);

        QString err;
        const bool saved = bridge.saveMultipleMediaDetails(imgs, {
            {QStringLiteral("tags"), QStringLiteral("04")},
            {QStringLiteral("artist"), QStringLiteral("katarinabluu")},
        }, &err);
        QVERIFY2(saved, qPrintable(err));

        // Read back via inspectMultipleMediaDetailsAsync and confirm shared values!
        QSignalSpy spy(&bridge, &winex::PlatformBridge::multipleMediaDetailsReady);
        bridge.inspectMultipleMediaDetailsAsync(imgs);
        QVERIFY(spy.wait(8000));
        const QVariantList sections = spy.first().at(1).toList();
        QVERIFY(!sections.isEmpty());

        QString foundTags, foundArtist;
        for (const QVariant &sv : sections) {
            for (const QVariant &rv : sv.toMap().value(QStringLiteral("rows")).toList()) {
                const QVariantMap r = rv.toMap();
                if (r.value(QStringLiteral("editKey")).toString() == QStringLiteral("tags")) foundTags = r.value(QStringLiteral("value")).toString();
                if (r.value(QStringLiteral("editKey")).toString() == QStringLiteral("artist")) foundArtist = r.value(QStringLiteral("value")).toString();
            }
        }
        QCOMPARE(foundTags, QStringLiteral("04"));
        QCOMPARE(foundArtist, QStringLiteral("katarinabluu"));
    }

    void mediaTagSaveReplacesInsteadOfAppending() {
        if (QStandardPaths::findExecutable(QStringLiteral("exiftool")).isEmpty()) {
            QSKIP("exiftool not installed");
        }
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString p = tmp.path() + QStringLiteral("/tags.jpg");
        QImage img(16, 16, QImage::Format_RGB32);
        img.fill(Qt::blue);
        QVERIFY(img.save(p, "JPEG"));

        winex::PlatformBridge bridge;
        QString err;
        QVERIFY2(bridge.saveMediaDetails(p, {{QStringLiteral("tags"), QStringLiteral("26; 12 - Desember")}}, &err), qPrintable(err));
        QVERIFY2(bridge.saveMediaDetails(p, {{QStringLiteral("tags"), QStringLiteral("12 - Desember")}}, &err), qPrintable(err));

        auto readTag = [&p](const QString &field) {
            QProcess proc;
            proc.start(QStringLiteral("exiftool"), {QStringLiteral("-j"), QStringLiteral("-") + field, QStringLiteral("--"), p});
            if (!proc.waitForFinished(8000)) return QStringList{};
            const QJsonObject obj = QJsonDocument::fromJson(proc.readAllStandardOutput()).array().first().toObject();
            const QJsonValue v = obj.value(field);
            QStringList out;
            if (v.isArray()) {
                for (const QJsonValue &item : v.toArray()) out << item.toVariant().toString();
            } else if (!v.isUndefined()) {
                out << v.toVariant().toString();
            }
            return out;
        };

        QCOMPARE(readTag(QStringLiteral("Subject")), QStringList{QStringLiteral("12 - Desember")});
        QCOMPARE(readTag(QStringLiteral("Keywords")), QStringList{QStringLiteral("12 - Desember")});
        QCOMPARE(readTag(QStringLiteral("XPKeywords")), QStringList{QStringLiteral("12 - Desember")});

        QVERIFY2(bridge.saveMediaDetails(p, {{QStringLiteral("tags"), QString()}}, &err), qPrintable(err));
        QVERIFY(readTag(QStringLiteral("Subject")).isEmpty());
        QVERIFY(readTag(QStringLiteral("Keywords")).isEmpty());
        QVERIFY(readTag(QStringLiteral("XPKeywords")).isEmpty());
    }

    void removePersonalMetadataClearsAllFields() {
        if (QStandardPaths::findExecutable(QStringLiteral("exiftool")).isEmpty()) {
            QSKIP("exiftool not installed");
        }
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString p = tmp.path() + QStringLiteral("/private.jpg");
        QImage img(16, 16, QImage::Format_RGB32);
        img.fill(Qt::green);
        QVERIFY(img.save(p, "JPEG"));

        winex::PlatformBridge bridge;
        QString err;
        QVERIFY2(bridge.saveMediaDetails(p, {
            {QStringLiteral("tags"), QStringLiteral("alpha; beta")},
            {QStringLiteral("title"), QStringLiteral("Secret Title")},
            {QStringLiteral("artist"), QStringLiteral("Secret Artist")},
            {QStringLiteral("comments"), QStringLiteral("Secret Comment")},
        }, &err), qPrintable(err));

        QVERIFY(bridge.removePersonalMetadata(p));

        QProcess proc;
        proc.start(QStringLiteral("exiftool"), {
            QStringLiteral("-j"),
            QStringLiteral("-Title"), QStringLiteral("-Artist"),
            QStringLiteral("-Comment"), QStringLiteral("-Description"),
            QStringLiteral("-XMP:Subject"), QStringLiteral("-IPTC:Keywords"),
            QStringLiteral("-XPKeywords"), QStringLiteral("--"), p
        });
        QVERIFY(proc.waitForFinished(8000));
        const QJsonObject obj = QJsonDocument::fromJson(proc.readAllStandardOutput()).array().first().toObject();
        for (const QString &field : {QStringLiteral("Title"), QStringLiteral("Artist"),
                                     QStringLiteral("Comment"), QStringLiteral("Description"),
                                     QStringLiteral("Subject"), QStringLiteral("Keywords"),
                                     QStringLiteral("XPKeywords")}) {
            QVERIFY2(!obj.contains(field), qPrintable(field + QStringLiteral(" still present after removePersonalMetadata")));
        }
    }

    void archiveCompressListAndExtract() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());

        const QString srcFolder = tmp.path() + QStringLiteral("/bundle");
        QVERIFY(QDir().mkpath(srcFolder));
        const QString docPath = srcFolder + QStringLiteral("/hello.txt");
        {
            QFile f(docPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("winex archive test payload\nline 2\n");
        }

        winex::ArchiveManager archives;
        const QString zipPath = archives.defaultZipPath({srcFolder});
        QVERIFY(zipPath.endsWith(QStringLiteral("/bundle.zip")));
        QVERIFY(archives.isArchivePath(zipPath));

        QSignalSpy doneSpy(&archives, &winex::ArchiveManager::archiveCompleted);
        archives.compressToZip({srcFolder}, zipPath);
        QVERIFY(doneSpy.wait(8000));
        QVERIFY(QFileInfo::exists(zipPath));

        const QStringList entries = archives.listArchiveEntries(zipPath, 20);
        QVERIFY(!entries.isEmpty());
        QVERIFY(entries.contains(QStringLiteral("bundle/hello.txt")));

        const QString extractDest = tmp.path() + QStringLiteral("/extracted");
        doneSpy.clear();
        archives.extractArchive(zipPath, extractDest, true);
        QVERIFY(doneSpy.wait(8000));

        QFile restored(extractDest + QStringLiteral("/bundle/hello.txt"));
        QVERIFY(restored.open(QIODevice::ReadOnly));
        QCOMPARE(restored.readAll(), QByteArray("winex archive test payload\nline 2\n"));
    }

    void openWithAndQuickLookPreview() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());

        const QString txtPath = tmp.path() + QStringLiteral("/sample.md");
        {
            QFile f(txtPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("# Hello WinEx\nSecond line\nThird line");
        }
        const QString pngPath = tmp.path() + QStringLiteral("/swatch.png");
        {
            QImage img(64, 32, QImage::Format_ARGB32);
            img.fill(Qt::green);
            QVERIFY(img.save(pngPath, "PNG"));
        }

        winex::PlatformBridge bridge;
        const QVariantMap txtPrev = bridge.readFilePreview(txtPath);
        QCOMPARE(txtPrev.value(QStringLiteral("kind")).toString(), QStringLiteral("text"));
        QCOMPARE(txtPrev.value(QStringLiteral("lineCount")).toInt(), 3);
        QVERIFY(txtPrev.value(QStringLiteral("textContent")).toString().contains(QStringLiteral("Hello WinEx")));

        const QVariantMap imgPrev = bridge.readFilePreview(pngPath);
        QCOMPARE(imgPrev.value(QStringLiteral("kind")).toString(), QStringLiteral("image"));
        QCOMPARE(imgPrev.value(QStringLiteral("width")).toInt(), 64);
        QCOMPARE(imgPrev.value(QStringLiteral("height")).toInt(), 32);

        QVERIFY(!bridge.mimeTypeForFile(txtPath).isEmpty());
        // listApplicationsForFile returns valid list without crashing even on headless WSL
        const QVariantList apps = bridge.listApplicationsForFile(txtPath);
        Q_UNUSED(apps);
    }

    void focusedPrimarySelectionAndTabSortGroupSync() {
        // 1. primarySelectedItem() must return the focused item in multi-selection
        winex::FileListModel model;
        QVector<winex::FileEntry> entries;
        for (const QString &name : {QStringLiteral("alpha.txt"), QStringLiteral("beta.txt"), QStringLiteral("gamma.txt")}) {
            winex::FileEntry e;
            e.name = name;
            e.path = QStringLiteral("/tmp/") + name;
            e.typeDescription = QStringLiteral("Text Document");
            entries.append(e);
        }
        model.appendEntries(entries);
        model.selectOnly(0);
        model.moveSelection(2, true); // Shift-select 0..2, focused row = 2
        QCOMPARE(model.selectedCount(), 3);
        QCOMPARE(model.primarySelectedItem().value(QStringLiteral("name")).toString(), QStringLiteral("gamma.txt"));

        // 2. TabManager must emit sortGroupChanged() when switching folders with different persisted groupBy
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString dirA = tmp.path() + QStringLiteral("/dirA");
        const QString dirB = tmp.path() + QStringLiteral("/dirB");
        QVERIFY(QDir().mkpath(dirA));
        QVERIFY(QDir().mkpath(dirB));

        winex::SettingsStore settings(tmp.path() + QStringLiteral("/state.db"));
        winex::FolderViewState stA;
        stA.viewMode = QStringLiteral("large");
        stA.groupBy = QStringLiteral("type");
        settings.saveFolderViewState(dirA, stA);

        winex::FolderViewState stB;
        stB.viewMode = QStringLiteral("details");
        stB.groupBy = QStringLiteral("none");
        settings.saveFolderViewState(dirB, stB);

        winex::AsyncDirLoader loader;
        winex::SearchEngine search;
        winex::TabManager tabs(&settings, &loader, &search);

        QSignalSpy sgSpy(tabs.fileModel(), &winex::FileListModel::sortGroupChanged);
        tabs.navigate(dirA);
        QCOMPARE(tabs.fileModel()->groupBy(), QStringLiteral("type"));
        QVERIFY(sgSpy.count() >= 1);

        sgSpy.clear();
        tabs.navigate(dirB);
        QCOMPARE(tabs.fileModel()->groupBy(), QStringLiteral("none"));
        QVERIFY(sgSpy.count() >= 1);
    }

    void tabReorderPreservesActiveTab() {
        QTemporaryDir td;
        QVERIFY(td.isValid());
        winex::SettingsStore settings(td.path() + QStringLiteral("/settings.db"));
        winex::AsyncDirLoader loader;
        winex::SearchEngine search;
        winex::TabManager tabs(&settings, &loader, &search);

        // Initial tab 0 is winex://thispc
        QCOMPARE(tabs.currentPath(), QStringLiteral("winex://thispc"));
        const QString d1 = td.path() + QStringLiteral("/one");
        const QString d2 = td.path() + QStringLiteral("/two");
        QVERIFY(QDir().mkpath(d1));
        QVERIFY(QDir().mkpath(d2));

        tabs.openTab(d1, true);   // index 1 (active)
        tabs.openTab(d2, false);  // index 2
        QCOMPARE(tabs.activeIndex(), 1);
        QCOMPARE(tabs.currentPath(), d1);

        // Move active tab from 1 -> 2
        tabs.moveTab(1, 2);
        QCOMPARE(tabs.activeIndex(), 2);
        QCOMPARE(tabs.currentPath(), d1);
        QCOMPARE(tabs.tabsVariant().at(0).toMap().value(QStringLiteral("path")).toString(), QStringLiteral("winex://thispc"));
        QCOMPARE(tabs.tabsVariant().at(1).toMap().value(QStringLiteral("path")).toString(), d2);
        QCOMPARE(tabs.tabsVariant().at(2).toMap().value(QStringLiteral("path")).toString(), d1);

        // Move inactive tab 0 -> 2 (active tab shifts 2 -> 1)
        tabs.moveTab(0, 2);
        QCOMPARE(tabs.activeIndex(), 1);
        QCOMPARE(tabs.currentPath(), d1);
    }

    void customFolderIconAndMultiFrameIco() {
        QTemporaryDir td;
        QVERIFY(td.isValid());

        // Helper to write a valid 2-frame PNG-inside-ICO file: 16x16 red + 128x128 blue
        auto writeTwoFrameIco = [](const QString &icoPath) -> bool {
            QByteArray png16, png128;
            {
                QImage i16(16, 16, QImage::Format_ARGB32);
                i16.fill(Qt::red);
                QBuffer buf(&png16);
                buf.open(QIODevice::WriteOnly);
                if (!i16.save(&buf, "PNG")) return false;
            }
            {
                QImage i128(128, 128, QImage::Format_ARGB32);
                i128.fill(Qt::blue);
                QBuffer buf(&png128);
                buf.open(QIODevice::WriteOnly);
                if (!i128.save(&buf, "PNG")) return false;
            }

            QFile f(icoPath);
            if (!f.open(QIODevice::WriteOnly)) return false;
            QDataStream ds(&f);
            ds.setByteOrder(QDataStream::LittleEndian);
            // ICONDIR header: reserved=0, type=1 (ICO), count=2
            ds << quint16(0) << quint16(1) << quint16(2);
            const quint32 off0 = 6 + 2 * 16;
            const quint32 off1 = off0 + static_cast<quint32>(png16.size());
            // Entry 0: 16x16
            ds << quint8(16) << quint8(16) << quint8(0) << quint8(0)
               << quint16(1) << quint16(32) << quint32(png16.size()) << off0;
            // Entry 1: 128x128
            ds << quint8(128) << quint8(128) << quint8(0) << quint8(0)
               << quint16(1) << quint16(32) << quint32(png128.size()) << off1;
            f.write(png16);
            f.write(png128);
            return true;
        };

        // 1. UTF-16LE BOM desktop.ini with relative album-cover.ico
        const QString albumDir = td.path() + QStringLiteral("/Album1");
        QVERIFY(QDir().mkpath(albumDir));
        const QString icoPath = albumDir + QStringLiteral("/album-cover.ico");
        QVERIFY(writeTwoFrameIco(icoPath));
        {
            const QString iniText = QStringLiteral("[.ShellClassInfo]\r\nIconResource=album-cover.ico,0\r\nIconFile=album-cover.ico\r\n");
            QByteArray utf16;
            utf16.append('\xFF');
            utf16.append('\xFE');
            for (const QChar ch : iniText) {
                const ushort u = ch.unicode();
                utf16.append(static_cast<char>(u & 0xFF));
                utf16.append(static_cast<char>((u >> 8) & 0xFF));
            }
            QFile ini(albumDir + QStringLiteral("/desktop.ini"));
            QVERIFY(ini.open(QIODevice::WriteOnly));
            ini.write(utf16);
        }

        const winex::FileEntry albumEntry = winex::AsyncDirLoader::buildEntry(albumDir, QStringLiteral("Album1"));
        QVERIFY(albumEntry.isDir);
        QVERIFY(albumEntry.hasThumbnail);
        QCOMPARE(albumEntry.customIconPath, QDir::cleanPath(icoPath));

        // Verify ThumbnailProvider picks the 128x128 blue frame (not 16x16 red) when requesting 128px
        const QImage highRes = winex::ThumbnailProvider::loadImageBestFrame(icoPath, 128);
        QVERIFY(!highRes.isNull());
        QCOMPARE(highRes.width(), 128);
        QCOMPARE(highRes.pixelColor(64, 64), QColor(Qt::blue));

        // 2. Windows absolute drive path desktop.ini fallback to local icon file
        const QString winAbsDir = td.path() + QStringLiteral("/WinDrive");
        QVERIFY(QDir().mkpath(winAbsDir));
        const QString localIco = winAbsDir + QStringLiteral("/1.ico");
        QVERIFY(writeTwoFrameIco(localIco));
        {
            QFile ini(winAbsDir + QStringLiteral("/desktop.ini"));
            QVERIFY(ini.open(QIODevice::WriteOnly));
            ini.write("[.ShellClassInfo]\r\nIconResource=G:\\x\\Moved\\1.ico,0\r\n");
        }
        QCOMPARE(winex::AsyncDirLoader::resolveFolderIcon(winAbsDir), QDir::cleanPath(localIco));

        // 3. Windows system DLL desktop.ini must be ignored cleanly
        const QString sysDir = td.path() + QStringLiteral("/SysDll");
        QVERIFY(QDir().mkpath(sysDir));
        {
            QFile ini(sysDir + QStringLiteral("/desktop.ini"));
            QVERIFY(ini.open(QIODevice::WriteOnly));
            ini.write("[.ShellClassInfo]\r\nIconResource=%SystemRoot%\\system32\\SHELL32.dll,4\r\n");
        }
        QVERIFY(winex::AsyncDirLoader::resolveFolderIcon(sysDir).isEmpty());

        // 4. KDE / FreeDesktop .directory file
        const QString kdeDir = td.path() + QStringLiteral("/KdeFolder");
        QVERIFY(QDir().mkpath(kdeDir));
        const QString coverPng = kdeDir + QStringLiteral("/cover.png");
        {
            QImage img(64, 64, QImage::Format_ARGB32);
            img.fill(Qt::green);
            QVERIFY(img.save(coverPng, "PNG"));
            QFile dd(kdeDir + QStringLiteral("/.directory"));
            QVERIFY(dd.open(QIODevice::WriteOnly));
            dd.write("[Desktop Entry]\nIcon=./cover.png\n");
        }
        QCOMPARE(winex::AsyncDirLoader::resolveFolderIcon(kdeDir), QDir::cleanPath(coverPng));

        // 5. FileListModel exposes thumbnailUrl pointing to the custom icon path
        winex::FileListModel model;
        model.appendEntries({albumEntry});
        QVERIFY(model.data(model.index(0), winex::FileListModel::HasThumbnailRole).toBool());
        const QString url = model.data(model.index(0), winex::FileListModel::ThumbnailUrlRole).toString();
        QVERIFY(url.startsWith(QStringLiteral("image://thumb/b64/")));
    }

    void navigationRestoresSelectionAndFocus() {
        QTemporaryDir td;
        QVERIFY(td.isValid());

        const QString root = td.path() + QStringLiteral("/KPOP");
        const QString aespa = root + QStringLiteral("/aespa");
        const QString bm = root + QStringLiteral("/BABYMONSTER");
        const QString dodree = root + QStringLiteral("/dodree");
        const QString ive = root + QStringLiteral("/IVE");
        QVERIFY(QDir().mkpath(aespa));
        QVERIFY(QDir().mkpath(bm));
        QVERIFY(QDir().mkpath(dodree));
        QVERIFY(QDir().mkpath(ive));

        const QString song1 = bm + QStringLiteral("/01_sheesh.flac");
        const QString song2 = bm + QStringLiteral("/02_drip.flac");
        for (const QString &sp : {song1, song2}) {
            QFile f(sp);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("audio");
        }

        winex::SettingsStore settings(td.path() + QStringLiteral("/settings.db"));
        winex::AsyncDirLoader loader;
        winex::SearchEngine search;
        winex::TabManager tabs(&settings, &loader, &search);

        auto waitLoad = [&]() {
            QTRY_VERIFY_WITH_TIMEOUT(!tabs.isLoading(), 5000);
        };

        // 1. Open KPOP, select BABYMONSTER, enter BABYMONSTER, select 02_drip.flac
        tabs.navigate(root);
        waitLoad();
        const int bmRow = tabs.fileModel()->rowForPath(bm);
        QVERIFY(bmRow >= 0);
        tabs.fileModel()->selectOnly(bmRow);
        QCOMPARE(tabs.fileModel()->selectedPaths(), QStringList{bm});

        tabs.navigate(bm);
        waitLoad();
        const int song2Row = tabs.fileModel()->rowForPath(song2);
        QVERIFY(song2Row >= 0);
        tabs.fileModel()->selectOnly(song2Row);

        // 2. Go Back -> must restore selection AND focus on BABYMONSTER
        QSignalSpy restoredSpy(&tabs, &winex::TabManager::selectionRestored);
        tabs.goBack();
        waitLoad();
        QCOMPARE(tabs.currentPath(), root);
        QCOMPARE(tabs.fileModel()->selectedPaths(), QStringList{bm});
        QCOMPARE(tabs.fileModel()->focusedRow(), tabs.fileModel()->rowForPath(bm));
        QCOMPARE(restoredSpy.count(), 1);
        QCOMPARE(restoredSpy.first().at(0).toInt(), tabs.fileModel()->rowForPath(bm));

        // Pressing Right (+1) must advance from BABYMONSTER -> dodree (not jump to index 0)
        const int nextRow = tabs.fileModel()->moveSelection(1, false);
        QCOMPARE(tabs.fileModel()->pathAt(nextRow), dodree);

        // 3. Go Forward -> must restore 02_drip.flac inside BABYMONSTER
        tabs.goForward();
        waitLoad();
        QCOMPARE(tabs.currentPath(), bm);
        QCOMPARE(tabs.fileModel()->selectedPaths(), QStringList{song2});
        QCOMPARE(tabs.fileModel()->focusedRow(), tabs.fileModel()->rowForPath(song2));

        // 4. Jump directly to IVE and Go Up -> must select IVE in KPOP
        tabs.navigate(ive);
        waitLoad();
        tabs.goUp();
        waitLoad();
        QCOMPARE(tabs.currentPath(), root);
        QCOMPARE(tabs.fileModel()->selectedPaths(), QStringList{ive});
        QCOMPARE(tabs.fileModel()->focusedRow(), tabs.fileModel()->rowForPath(ive));

        // 5. Refresh -> preserves IVE selection & focus
        tabs.refresh();
        waitLoad();
        QCOMPARE(tabs.fileModel()->selectedPaths(), QStringList{ive});
        QCOMPARE(tabs.fileModel()->focusedRow(), tabs.fileModel()->rowForPath(ive));
    }

    void audioEmbeddedCoverArtThumbnail() {
        if (QStandardPaths::findExecutable(QStringLiteral("ffmpeg")).isEmpty()) {
            QSKIP("ffmpeg not installed");
        }
        QTemporaryDir td;
        QVERIFY(td.isValid());

        const QString coverPng = td.path() + QStringLiteral("/cover.png");
        {
            QImage cover(64, 64, QImage::Format_RGB32);
            cover.fill(QColor(220, 40, 40));
            QVERIFY(cover.save(coverPng, "PNG"));
        }

        const QString flacWithArt = td.path() + QStringLiteral("/with_art.flac");
        const QString flacNoArt = td.path() + QStringLiteral("/no_art.flac");
        {
            QProcess p;
            p.start(QStringLiteral("ffmpeg"), {
                QStringLiteral("-y"), QStringLiteral("-v"), QStringLiteral("error"),
                QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"), QStringLiteral("anullsrc=r=44100:cl=mono"),
                QStringLiteral("-i"), coverPng,
                QStringLiteral("-t"), QStringLiteral("0.1"),
                QStringLiteral("-map"), QStringLiteral("0:a"), QStringLiteral("-map"), QStringLiteral("1:v"),
                QStringLiteral("-c:a"), QStringLiteral("flac"), QStringLiteral("-c:v"), QStringLiteral("png"),
                QStringLiteral("-disposition:v:0"), QStringLiteral("attached_pic"),
                flacWithArt
            });
            QVERIFY(p.waitForFinished(10000));
            QCOMPARE(p.exitCode(), 0);
        }
        {
            QProcess p;
            p.start(QStringLiteral("ffmpeg"), {
                QStringLiteral("-y"), QStringLiteral("-v"), QStringLiteral("error"),
                QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"), QStringLiteral("anullsrc=r=44100:cl=mono"),
                QStringLiteral("-t"), QStringLiteral("0.1"),
                QStringLiteral("-c:a"), QStringLiteral("flac"),
                flacNoArt
            });
            QVERIFY(p.waitForFinished(10000));
            QCOMPARE(p.exitCode(), 0);
        }

        const winex::FileEntry entry = winex::AsyncDirLoader::buildEntry(flacWithArt, QStringLiteral("with_art.flac"));
        QCOMPARE(entry.iconKind, QStringLiteral("audio"));
        QVERIFY(entry.hasThumbnail);

        const QImage extracted = winex::ThumbnailProvider::extractAudioCoverArt(flacWithArt, 128);
        QVERIFY(!extracted.isNull());
        QCOMPARE(extracted.width(), 64);
        QCOMPARE(extracted.height(), 64);
        QVERIFY(extracted.pixelColor(32, 32).red() > 200);

        const QImage none = winex::ThumbnailProvider::extractAudioCoverArt(flacNoArt, 128);
        QVERIFY(none.isNull());
    }

    void hiddenEntryNameAndPropertiesFallback() {
        QTemporaryDir td;
        QVERIFY(td.isValid());

        const QString normalFile = td.path() + QStringLiteral("/song.opus");
        const QString dotFile = td.path() + QStringLiteral("/.release_date");
        const QString deskIni = td.path() + QStringLiteral("/desktop.ini");
        for (const QString &p : {normalFile, dotFile, deskIni}) {
            QFile f(p);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("x");
        }

        QVERIFY(!winex::AsyncDirLoader::isHiddenEntry(normalFile, QStringLiteral("song.opus")));
        QVERIFY(winex::AsyncDirLoader::isHiddenEntry(dotFile, QStringLiteral(".release_date")));
        QVERIFY(winex::AsyncDirLoader::isHiddenEntry(deskIni, QStringLiteral("desktop.ini")));

        winex::PlatformBridge bridge;
        const QVariantMap props = bridge.inspectProperties(normalFile);
        QVERIFY(!props.value(QStringLiteral("isHidden")).toBool());
        // On tmpfs/btrfs/ext4 (no NTFS system.dos_attrib), canToggleHidden must safely be false
        QVERIFY(!props.value(QStringLiteral("canToggleHidden")).toBool());
    }

    void groupedGridVerticalArrowNavigation() {
        winex::FileListModel model;
        model.setGroupBy(QStringLiteral("name"));
        QVector<winex::FileEntry> entries;
        for (const QString &name : {
                QStringLiteral("Apple"), QStringLiteral("Banana"),
                QStringLiteral("Igloo"), QStringLiteral("Jungle"), QStringLiteral("Mango"), QStringLiteral("Ocean"),
                QStringLiteral("Zebra")}) {
            winex::FileEntry e;
            e.name = name;
            e.path = QStringLiteral("/mnt/Data/Library/") + name;
            e.isDir = true;
            entries.append(e);
        }
        model.appendEntries(entries);

        // Select Apple (col 0 of A-H, gridColumns=8)
        const int appleRow = model.rowForPath(QStringLiteral("/mnt/Data/Library/Apple"));
        QVERIFY(appleRow >= 0);
        model.selectOnly(appleRow);

        // Down -> must land on Igloo (col 0 of I-P), NOT jump straight to Zebra
        const int down1 = model.moveGridVertical(1, 8, false);
        QCOMPARE(model.pathAt(down1), QStringLiteral("/mnt/Data/Library/Igloo"));

        // Down again -> Zebra (col 0 of Q-Z)
        const int down2 = model.moveGridVertical(1, 8, false);
        QCOMPARE(model.pathAt(down2), QStringLiteral("/mnt/Data/Library/Zebra"));

        // Up -> back to Igloo
        const int up1 = model.moveGridVertical(-1, 8, false);
        QCOMPARE(model.pathAt(up1), QStringLiteral("/mnt/Data/Library/Igloo"));

        // Move right to Ocean (col 3 of I-P), then Up -> clamps to Banana (col 1 of A-H)
        const int oceanRow = model.rowForPath(QStringLiteral("/mnt/Data/Library/Ocean"));
        model.selectOnly(oceanRow);
        const int upFromOcean = model.moveGridVertical(-1, 8, false);
        QCOMPARE(model.pathAt(upFromOcean), QStringLiteral("/mnt/Data/Library/Banana"));
    }

    void nonFaststartMp4MetadataAndMultiRowCache() {
        if (QStandardPaths::findExecutable(QStringLiteral("ffmpeg")).isEmpty() ||
            QStandardPaths::findExecutable(QStringLiteral("exiftool")).isEmpty()) {
            QSKIP("ffmpeg or exiftool not available");
        }

        QTemporaryDir td;
        QVERIFY(td.isValid());

        const QString trailingMoovMp4 = td.path() + QStringLiteral("/'Strategy' trailing_moov.mp4");
        const QString faststartMp4 = td.path() + QStringLiteral("/faststart.mp4");

        // Non-faststart MP4 (default ffmpeg layout: mdat first, moov at end of file)
        {
            QProcess p;
            p.start(QStringLiteral("ffmpeg"), {
                QStringLiteral("-y"), QStringLiteral("-v"), QStringLiteral("error"),
                QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"), QStringLiteral("color=c=blue:s=64x64:d=0.1"),
                QStringLiteral("-c:v"), QStringLiteral("libx264"), QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"),
                QStringLiteral("-metadata"), QStringLiteral("date=2024"),
                QStringLiteral("-metadata"), QStringLiteral("creation_time=2024-12-06T15:17:38Z"),
                trailingMoovMp4
            });
            QVERIFY(p.waitForFinished(15000));
            QCOMPARE(p.exitCode(), 0);
        }
        // Faststart MP4 (moov before mdat)
        {
            QProcess p;
            p.start(QStringLiteral("ffmpeg"), {
                QStringLiteral("-y"), QStringLiteral("-v"), QStringLiteral("error"),
                QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"), QStringLiteral("color=c=red:s=64x64:d=0.1"),
                QStringLiteral("-c:v"), QStringLiteral("libx264"), QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"),
                QStringLiteral("-movflags"), QStringLiteral("+faststart"),
                QStringLiteral("-metadata"), QStringLiteral("date=2025"),
                QStringLiteral("-metadata"), QStringLiteral("creation_time=2025-06-15T05:20:10Z"),
                faststartMp4
            });
            QVERIFY(p.waitForFinished(15000));
            QCOMPARE(p.exitCode(), 0);
        }

        const QString cacheDb = td.path() + QStringLiteral("/meta_test.db");
        winex::MetadataLoader loader(cacheDb);

        auto buildReq = [](const QString &path) {
            const QFileInfo fi(path);
            winex::MetadataRequestItem r;
            r.path = path;
            r.iconKind = QStringLiteral("video");
            r.size = fi.size();
            r.modifiedMs = fi.lastModified().toMSecsSinceEpoch();
            return r;
        };
        const QVector<winex::MetadataRequestItem> reqs = {buildReq(trailingMoovMp4), buildReq(faststartMp4)};

        // First load: cold miss -> runs exiftool with -fast and caches BOTH rows
        QSignalSpy spy(&loader, &winex::MetadataLoader::metadataBatchReady);
        loader.loadForItems(1, reqs);
        QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 1, 15000);

        const auto updates1 = spy.at(0).at(1).value<QVector<winex::MediaMetadataUpdate>>();
        QCOMPARE(updates1.size(), 2);

        winex::FileListModel model;
        model.setGroupBy(QStringLiteral("year"));
        model.appendEntries({
            winex::AsyncDirLoader::buildEntry(trailingMoovMp4, QFileInfo(trailingMoovMp4).fileName()),
            winex::AsyncDirLoader::buildEntry(faststartMp4, QFileInfo(faststartMp4).fileName()),
        });
        model.applyMetadataBatch(updates1);

        const int rowTrailing = model.rowForPath(trailingMoovMp4);
        const int rowFast = model.rowForPath(faststartMp4);
        QVERIFY(rowTrailing >= 0);
        QVERIFY(rowFast >= 0);
        QCOMPARE(model.data(model.index(rowTrailing), winex::FileListModel::YearRole).toString(), QStringLiteral("2024"));
        QVERIFY(model.data(model.index(rowTrailing), winex::FileListModel::MediaCreatedMsRole).toLongLong() > 0);
        QCOMPARE(model.data(model.index(rowFast), winex::FileListModel::YearRole).toString(), QStringLiteral("2025"));

        // Verify both items are grouped into 2024 and 2025 (no "Unspecified" group)
        QStringList groupHeaders;
        for (int r = 0; r < model.rowCount(); ++r) {
            if (model.data(model.index(r), winex::FileListModel::IsGroupHeaderRole).toBool()) {
                groupHeaders.append(model.data(model.index(r), winex::FileListModel::GroupLabelRole).toString());
            }
        }
        QVERIFY(groupHeaders.contains(QStringLiteral("2024")));
        QVERIFY(groupHeaders.contains(QStringLiteral("2025")));
        QVERIFY(!groupHeaders.contains(QStringLiteral("Unspecified")));

        // Verify SQLite cache actually persisted BOTH rows (even with empty optional tags/genre/artist)
        {
            const QString conn = QStringLiteral("test_meta_check");
            {
                QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), conn);
                db.setDatabaseName(cacheDb);
                QVERIFY(db.open());
                QSqlQuery q(db);
                QVERIFY(q.exec(QStringLiteral("SELECT COUNT(*) FROM media_meta_cache")));
                QVERIFY(q.next());
                QCOMPARE(q.value(0).toInt(), 2);
                db.close();
            }
            QSqlDatabase::removeDatabase(conn);
        }

        // Second load: warm SQLite cache must return BOTH rows in a single cached batch
        spy.clear();
        loader.loadForItems(2, reqs);
        QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 1, 5000);
        const auto updates2 = spy.at(0).at(1).value<QVector<winex::MediaMetadataUpdate>>();
        QCOMPARE(updates2.size(), 2);
        QHash<QString, QString> cachedYears;
        for (const auto &u : updates2) cachedYears.insert(u.path, u.year);
        QCOMPARE(cachedYears.value(trailingMoovMp4), QStringLiteral("2024"));
        QCOMPARE(cachedYears.value(faststartMp4), QStringLiteral("2025"));
    }

    void exiftoolNewlineFilenameNoCommandExecution() {
        if (QStandardPaths::findExecutable(QStringLiteral("exiftool")).isEmpty()) {
            QSKIP("exiftool not installed");
        }
        QTemporaryDir td;
        QVERIFY(td.isValid());

        const QString pwnMarker = td.path() + QStringLiteral("/pwned.txt");
        const QString hexCmd = QStringLiteral("touch %1").arg(pwnMarker).toUtf8().toHex();
        const QString evilName = QStringLiteral("x\n-if\nsystem(pack('H*','%1'))\n.jpg").arg(hexCmd);
        const QString evilPath = td.path() + QLatin1Char('/') + evilName;
        {
            QImage img(8, 8, QImage::Format_RGB32);
            img.fill(Qt::red);
            QVERIFY(img.save(evilPath, "JPEG"));
        }

        // 1. MetadataLoader must pass paths via argv after '--', never executing embedded -if options
        winex::MetadataLoader loader(td.path() + QStringLiteral("/evil_meta.db"));
        const QFileInfo fi(evilPath);
        winex::MetadataRequestItem req;
        req.path = evilPath;
        req.iconKind = QStringLiteral("image");
        req.size = fi.size();
        req.modifiedMs = fi.lastModified().toMSecsSinceEpoch();

        QSignalSpy metaSpy(&loader, &winex::MetadataLoader::metadataBatchReady);
        loader.loadForItems(1, {req});
        QTest::qWait(1500);
        QVERIFY2(!QFileInfo::exists(pwnMarker), "MetadataLoader allowed exiftool newline option injection!");

        // 2. PlatformBridge::inspectMultipleMediaDetailsAsync must also be safe
        winex::PlatformBridge bridge;
        QSignalSpy multiSpy(&bridge, &winex::PlatformBridge::multipleMediaDetailsReady);
        bridge.inspectMultipleMediaDetailsAsync({evilPath});
        QVERIFY(multiSpy.wait(8000));
        QVERIFY2(!QFileInfo::exists(pwnMarker), "PlatformBridge allowed exiftool newline option injection!");
    }

    void fileOpsSymlinkAliasReplaceRollbackAndRelativeSymlink() {
        QTemporaryDir td;
        QVERIFY(td.isValid());

        const QString realDir = td.path() + QStringLiteral("/real");
        const QString linkDir = td.path() + QStringLiteral("/link_to_real");
        QVERIFY(QDir().mkpath(realDir));
        QVERIFY(QFile::link(realDir, linkDir));

        const QString fileInReal = realDir + QStringLiteral("/precious.txt");
        {
            QFile f(fileInReal);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("DO_NOT_LOSE");
        }

        winex::TrashManager trash(td.path() + QStringLiteral("/Trash"));
        winex::UndoStack undo(&trash);
        winex::FileOperations ops(&trash, &undo);
        ops.setConflictResolver([](const QString &, const QString &) {
            return winex::ConflictResolution{winex::ConflictAction::Replace, false};
        });

        // 1. Moving via symlink alias onto the same underlying file must be a no-op (never self-delete!)
        QSignalSpy doneSpy(&ops, &winex::FileOperations::operationCompleted);
        ops.moveItems({linkDir + QStringLiteral("/precious.txt")}, realDir);
        QVERIFY(doneSpy.wait(5000));
        QVERIFY(QFileInfo::exists(fileInReal));
        {
            QFile f(fileInReal);
            QVERIFY(f.open(QIODevice::ReadOnly));
            QCOMPARE(f.readAll(), QByteArray("DO_NOT_LOSE"));
        }

        // 2. Replace when source cannot be read must restore the pre-existing destination intact
        const QString otherDir = td.path() + QStringLiteral("/other");
        QVERIFY(QDir().mkpath(otherDir));
        const QString missingSrc = otherDir + QStringLiteral("/precious.txt");
        QSignalSpy errSpy(&ops, &winex::FileOperations::operationError);
        ops.copyItems({missingSrc}, realDir);
        QVERIFY(errSpy.wait(5000));
        QVERIFY(QFileInfo::exists(fileInReal));
        {
            QFile f(fileInReal);
            QVERIFY(f.open(QIODevice::ReadOnly));
            QCOMPARE(f.readAll(), QByteArray("DO_NOT_LOSE"));
        }

        // 3. Copying a relative symlink must preserve the relative target (readSymLink, not absolute)
        const QString relLink = otherDir + QStringLiteral("/rel.link");
        QVERIFY(QFile::link(QStringLiteral("../real/precious.txt"), relLink));
        doneSpy.clear();
        ops.copyItems({relLink}, realDir);
        QVERIFY(doneSpy.wait(5000));
        QCOMPARE(QFileInfo(realDir + QStringLiteral("/rel.link")).readSymLink(),
                 QStringLiteral("../real/precious.txt"));
    }

    void undoStackSafetyNoSilentMergeNoTruncateAndTrashUndo() {
        QTemporaryDir td;
        QVERIFY(td.isValid());

        winex::TrashManager trash(td.path() + QStringLiteral("/Trash"));
        winex::UndoStack undo(&trash);
        winex::FileOperations ops(&trash, &undo);

        // 1. Folder rename/move undo must NOT silently merge when original name was recreated
        const QString origFolder = ops.createFolder(td.path(), QStringLiteral("Projects"));
        {
            QFile f(origFolder + QStringLiteral("/old.txt"));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("old");
        }
        QString movedFolder;
        QVERIFY(ops.renameItem(origFolder, QStringLiteral("Projects_old"), &movedFolder));

        // Recreate "Projects" with new content
        QVERIFY(QDir().mkpath(origFolder));
        {
            QFile f(origFolder + QStringLiteral("/new.txt"));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("new");
        }
        QVERIFY(!undo.undo());
        QVERIFY(QFileInfo::exists(movedFolder + QStringLiteral("/old.txt")));
        QVERIFY(!QFileInfo::exists(origFolder + QStringLiteral("/old.txt")));
        QVERIFY(QFileInfo::exists(origFolder + QStringLiteral("/new.txt")));

        // 2. Undo NewFile moves modified file to Trash (not permanent delete), and Redo refuses to truncate existing file
        const QString createdFile = ops.createTextFile(td.path(), QStringLiteral("draft.txt"));
        {
            QFile f(createdFile);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write("important user text");
        }
        QVERIFY(undo.undo());
        QVERIFY(!QFileInfo::exists(createdFile));
        QCOMPARE(trash.listItems().size(), 1);

        // User creates a new file with the same name; Redo must NOT truncate it
        {
            QFile f(createdFile);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("do not wipe me");
        }
        QVERIFY(!undo.redo());
        {
            QFile f(createdFile);
            QVERIFY(f.open(QIODevice::ReadOnly));
            QCOMPARE(f.readAll(), QByteArray("do not wipe me"));
        }
    }

    void trashManagerTraversalBrokenSymlinkAndChmodSymlinkSafety() {
        QTemporaryDir td;
        QVERIFY(td.isValid());

        winex::TrashManager trash(td.path() + QStringLiteral("/Trash"));
        QString err;

        // 1. Traversal names must be rejected
        QVERIFY(!trash.restoreFromTrash(QStringLiteral("../escape"), nullptr, &err));
        QVERIFY(!trash.deleteFromTrash(QStringLiteral(".."), &err));
        QVERIFY(!trash.deleteFromTrash(QStringLiteral("sub/item"), &err));

        // 2. Crafted relative Path= in .trashinfo must be rejected
        QVERIFY(QDir().mkpath(trash.filesDir()));
        QVERIFY(QDir().mkpath(trash.infoDir()));
        {
            QFile f(trash.filesDir() + QStringLiteral("/evil"));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("x");
            QFile info(trash.infoDir() + QStringLiteral("/evil.trashinfo"));
            QVERIFY(info.open(QIODevice::WriteOnly));
            info.write("[Trash Info]\nPath=../../outside.txt\nDeletionDate=2026-01-01T00:00:00\n");
        }
        QVERIFY(!trash.restoreFromTrash(QStringLiteral("evil"), nullptr, &err));

        // 3. Two broken symlinks with same name get distinct trash names and restore doesn't overwrite broken symlink
        const QString d1 = td.path() + QStringLiteral("/d1");
        const QString d2 = td.path() + QStringLiteral("/d2");
        QVERIFY(QDir().mkpath(d1));
        QVERIFY(QDir().mkpath(d2));
        const QString b1 = d1 + QStringLiteral("/broken.link");
        const QString b2 = d2 + QStringLiteral("/broken.link");
        QVERIFY(QFile::link(td.path() + QStringLiteral("/nonexistent_1"), b1));
        QVERIFY(QFile::link(td.path() + QStringLiteral("/nonexistent_2"), b2));

        QString tn1, tn2;
        QVERIFY(trash.moveToTrash(b1, &tn1, &err));
        QVERIFY(trash.moveToTrash(b2, &tn2, &err));
        QVERIFY(tn1 != tn2);

        // Place another broken symlink at b1 before restoring tn1 -> must disambiguate to "broken (2).link"
        QVERIFY(QFile::link(td.path() + QStringLiteral("/keep_this_broken"), b1));
        QString restored;
        QVERIFY(trash.restoreFromTrash(tn1, &restored, &err));
        QVERIFY(restored != b1);
        QCOMPARE(QFileInfo(b1).readSymLink(), td.path() + QStringLiteral("/keep_this_broken"));

        // 4. PlatformBridge::setReadOnly / setPermissionsOctal must refuse symlinks (not chmod target)
        const QString targetFile = td.path() + QStringLiteral("/secret.txt");
        {
            QFile f(targetFile);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("secret");
        }
        const QString symToSecret = td.path() + QStringLiteral("/sym_secret.txt");
        QVERIFY(QFile::link(targetFile, symToSecret));
        winex::PlatformBridge bridge;
        QVERIFY(!bridge.setReadOnly(symToSecret, true));
        QVERIFY(!bridge.setPermissionsOctal(symToSecret, 0444));
        QVERIFY(QFileInfo(targetFile).isWritable());
    }

    void tabManagerVirtualSearchInactiveCloseAndModelInvariants() {
        QTemporaryDir td;
        QVERIFY(td.isValid());

        const QString dirA = td.path() + QStringLiteral("/dirA");
        const QString dirB = td.path() + QStringLiteral("/dirB");
        QVERIFY(QDir().mkpath(dirA));
        QVERIFY(QDir().mkpath(dirB));
        {
            QFile f(dirA + QStringLiteral("/alpha.txt"));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("hello");
        }

        winex::SettingsStore settings(td.path() + QStringLiteral("/s2.db"));
        winex::AsyncDirLoader loader;
        winex::SearchEngine search;
        winex::TabManager tabs(&settings, &loader, &search);

        // 1. Searching from This PC must flip isVirtualPage/isThisPc to false so UI shows results
        QVERIFY(tabs.isThisPc());
        QVERIFY(tabs.isVirtualPage());
        tabs.runSearch(QStringLiteral("winex_nonexistent_query_xyz"));
        QVERIFY(!tabs.isThisPc());
        QVERIFY(!tabs.isVirtualPage());
        tabs.clearSearch();
        QVERIFY(tabs.isThisPc());
        QVERIFY(tabs.isVirtualPage());

        // 2. Closing an inactive tab must NOT wipe/reload the active tab
        tabs.navigate(dirA);
        QTRY_VERIFY_WITH_TIMEOUT(!tabs.isLoading(), 5000);
        QCOMPARE(tabs.fileModel()->totalCount(), 1);
        tabs.openTab(dirB, false); // background tab at index 1
        QCOMPARE(tabs.activeIndex(), 0);
        QSignalSpy resetSpy(tabs.fileModel(), &QAbstractItemModel::modelReset);
        tabs.closeTab(1); // close inactive tab
        QCOMPARE(resetSpy.count(), 0);
        QCOMPARE(tabs.fileModel()->totalCount(), 1);

        // 3. Collapsing a group or filtering must prune hidden items from selectedCount()
        winex::FileListModel model;
        model.setGroupBy(QStringLiteral("name"));
        QVector<winex::FileEntry> entries;
        for (const QString &n : {QStringLiteral("_underscore.txt"), QStringLiteral("Alpha.txt"), QStringLiteral("Zebra.txt")}) {
            winex::FileEntry e;
            e.name = n;
            e.path = QStringLiteral("/tmp/") + n;
            e.size = 100;
            e.durationSec = (n == QStringLiteral("Alpha.txt")) ? 100.0
                          : (n == QStringLiteral("Zebra.txt") ? (100.0 + 6e-11) : (100.0 + 1.2e-10));
            entries.append(e);
        }
        model.appendEntries(entries);

        // Name grouping must place "Other" (_underscore.txt) AFTER "Q - Z", not before it
        QStringList groupHeaders;
        for (int r = 0; r < model.rowCount(); ++r) {
            if (model.data(model.index(r), winex::FileListModel::IsGroupHeaderRole).toBool()) {
                groupHeaders.append(model.data(model.index(r), winex::FileListModel::GroupLabelRole).toString());
            }
        }
        QCOMPARE(groupHeaders, (QStringList{QStringLiteral("A - H"), QStringLiteral("Q - Z"), QStringLiteral("Other")}));

        // Select Alpha.txt, then collapse "A - H" -> selectedCount must become 0 (no phantom selection)
        const int alphaRow = model.rowForPath(QStringLiteral("/tmp/Alpha.txt"));
        QVERIFY(alphaRow >= 0);
        model.selectOnly(alphaRow);
        QCOMPARE(model.selectedCount(), 1);
        model.toggleGroupCollapsed(QStringLiteral("A - H"));
        QCOMPARE(model.selectedCount(), 0);
        QCOMPARE(model.selectedBytes(), 0);

        // Uncollapse and check focus-only restoreSelection doesn't promote focus to selected
        model.toggleGroupCollapsed(QStringLiteral("A - H"));
        const int focusRow = model.restoreSelection({}, QStringLiteral("/tmp/Alpha.txt"));
        QCOMPARE(focusRow, model.rowForPath(QStringLiteral("/tmp/Alpha.txt")));
        QCOMPARE(model.selectedCount(), 0);

        // Strict weak ordering check on length sort with values within qFuzzyCompare epsilon
        model.setGroupBy(QStringLiteral("none"));
        model.setSortBy(QStringLiteral("length"));
        QCOMPARE(model.totalCount(), 3);
    }

    void desktopIniQuotedDeepMountBrokenSymlinkAndPinOrder() {
        QTemporaryDir td;
        QVERIFY(td.isValid());

        // 1. Whole-spec quoted IconResource="folder.ico,0"
        const QString quotedDir = td.path() + QStringLiteral("/Quoted");
        QVERIFY(QDir().mkpath(quotedDir));
        const QString qIco = quotedDir + QStringLiteral("/folder.ico");
        {
            QImage img(32, 32, QImage::Format_ARGB32);
            img.fill(Qt::yellow);
            QVERIFY(img.save(qIco, "PNG"));
            QFile ini(quotedDir + QStringLiteral("/desktop.ini"));
            QVERIFY(ini.open(QIODevice::WriteOnly));
            ini.write("[.ShellClassInfo]\r\nIconResource=\"folder.ico,0\"\r\n");
        }
        QCOMPARE(winex::AsyncDirLoader::resolveFolderIcon(quotedDir), QDir::cleanPath(qIco));

        // 2. Deep 4+ segment mount path (/.../run/media/user/USB/Album) resolving E:\Icons\a.png
        const QString volRoot = td.path() + QStringLiteral("/run/media/user/USB");
        const QString iconsDir = volRoot + QStringLiteral("/Icons");
        const QString albumDir = volRoot + QStringLiteral("/Album");
        QVERIFY(QDir().mkpath(iconsDir));
        QVERIFY(QDir().mkpath(albumDir));
        const QString volIcon = iconsDir + QStringLiteral("/a.png");
        {
            QImage img(32, 32, QImage::Format_ARGB32);
            img.fill(Qt::cyan);
            QVERIFY(img.save(volIcon, "PNG"));
            QFile ini(albumDir + QStringLiteral("/desktop.ini"));
            QVERIFY(ini.open(QIODevice::WriteOnly));
            ini.write("[.ShellClassInfo]\r\nIconResource=E:\\Icons\\a.png,0\r\n");
        }
        QCOMPARE(winex::AsyncDirLoader::resolveFolderIcon(albumDir), QDir::cleanPath(volIcon));

        // 3. Broken symlink without extension must NOT be classified as executable ("exe")
        const QString brokenSym = td.path() + QStringLiteral("/dangling_link");
        QVERIFY(QFile::link(td.path() + QStringLiteral("/does_not_exist"), brokenSym));
        const winex::FileEntry brokenEntry = winex::AsyncDirLoader::buildEntry(brokenSym, QStringLiteral("dangling_link"));
        QVERIFY(brokenEntry.isSymlink);
        QVERIFY(!brokenEntry.isExecutable);
        QVERIFY(brokenEntry.iconKind != QStringLiteral("exe"));

        // 4. SettingsStore unpin + pin preserves deterministic order across reload
        const QString dbPath = td.path() + QStringLiteral("/pins.db");
        {
            winex::SettingsStore st(dbPath);
            QVERIFY(st.pinFolder(td.path() + QStringLiteral("/p1")));
            QVERIFY(st.pinFolder(td.path() + QStringLiteral("/p2")));
            QVERIFY(st.pinFolder(td.path() + QStringLiteral("/p3")));
            QVERIFY(st.unpinFolder(td.path() + QStringLiteral("/p1")));
            QVERIFY(st.pinFolder(td.path() + QStringLiteral("/p4")));
        }
        {
            winex::SettingsStore st2(dbPath);
            const QStringList pins = st2.pinnedFolders();
            const int idx2 = pins.indexOf(QDir::cleanPath(td.path() + QStringLiteral("/p2")));
            const int idx3 = pins.indexOf(QDir::cleanPath(td.path() + QStringLiteral("/p3")));
            const int idx4 = pins.indexOf(QDir::cleanPath(td.path() + QStringLiteral("/p4")));
            QVERIFY(idx2 >= 0 && idx3 > idx2 && idx4 > idx3);
        }
    }
};

QTEST_MAIN(FileOpsTest)
#include "test_file_ops.moc"
