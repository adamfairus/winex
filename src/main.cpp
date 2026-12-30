#include "core/SettingsStore.h"
#include "core/UndoStack.h"
#include "fs/ArchiveManager.h"
#include "fs/AsyncDirLoader.h"
#include "fs/DriveMonitor.h"
#include "fs/FileOperations.h"
#include "fs/SearchEngine.h"
#include "fs/TrashManager.h"
#include "media/MetadataLoader.h"
#include "media/ThumbnailProvider.h"
#include "models/FileListModel.h"
#include "models/TabManager.h"
#include "platform/PlatformBridge.h"

#include <QCommandLineParser>
#include <QDir>
#include <QFont>
#include <QGuiApplication>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include <QUrl>

int main(int argc, char *argv[]) {
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("winex"));
    app.setApplicationDisplayName(QStringLiteral("File Explorer"));
    app.setOrganizationName(QStringLiteral("winex"));
    #ifdef WINEX_VERSION
    app.setApplicationVersion(QStringLiteral(WINEX_VERSION));
#else
    app.setApplicationVersion(QStringLiteral("0.1.0"));
#endif

    // Clean Segoe UI / Inter fallback typography
    QFont defaultFont(QStringLiteral("Segoe UI Variable"));
    defaultFont.setFamilies({QStringLiteral("Segoe UI Variable"), QStringLiteral("Segoe UI"),
                             QStringLiteral("Inter"), QStringLiteral("Noto Sans")});
    defaultFont.setPixelSize(13);
    app.setFont(defaultFont);

    QQuickStyle::setStyle(QStringLiteral("Basic"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Windows 11 File Explorer for Linux (Omarchy / Hyprland)"));
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption screenshotOpt(QStringLiteral("screenshot"),
                                     QStringLiteral("Capture window screenshot to file and exit"),
                                     QStringLiteral("file"));
    QCommandLineOption viewOpt(QStringLiteral("view"), QStringLiteral("Initial view mode"), QStringLiteral("mode"));
    QCommandLineOption sortOpt(QStringLiteral("sort"), QStringLiteral("Initial sort-by mode"), QStringLiteral("by"));
    QCommandLineOption groupOpt(QStringLiteral("group"), QStringLiteral("Initial group-by mode"), QStringLiteral("by"));
    QCommandLineOption colsOpt(QStringLiteral("columns"), QStringLiteral("Comma-separated extra metadata columns"), QStringLiteral("cols"));
    QCommandLineOption propsOpt(QStringLiteral("properties"), QStringLiteral("Open properties dialog for file"), QStringLiteral("path"));
    QCommandLineOption propsTabOpt(QStringLiteral("properties-tab"), QStringLiteral("Initial properties tab index (0=General,1=Security,2=Details)"), QStringLiteral("index"));
    QCommandLineOption bgMenuOpt(QStringLiteral("demo-bg-menu"), QStringLiteral("Open background context menu with optional submenu"), QStringLiteral("submenu"));
    QCommandLineOption chooseDetailsOpt(QStringLiteral("demo-choose-details"), QStringLiteral("Open Choose Details dialog"));
    QCommandLineOption quickLookOpt(QStringLiteral("demo-quicklook"), QStringLiteral("Open Quick Look preview for file"), QStringLiteral("path"));
    QCommandLineOption openWithOpt(QStringLiteral("demo-openwith"), QStringLiteral("Open Open With dialog for file"), QStringLiteral("path"));
    parser.addOption(screenshotOpt);
    parser.addOption(viewOpt);
    parser.addOption(sortOpt);
    parser.addOption(groupOpt);
    parser.addOption(colsOpt);
    parser.addOption(propsOpt);
    parser.addOption(propsTabOpt);
    parser.addOption(bgMenuOpt);
    parser.addOption(chooseDetailsOpt);
    parser.addOption(quickLookOpt);
    parser.addOption(openWithOpt);
    parser.addPositionalArgument(QStringLiteral("path"), QStringLiteral("Optional initial directory to open"));
    parser.process(app);

    winex::SettingsStore settings;
    winex::TrashManager trash;
    winex::UndoStack undoStack(&trash);
    winex::DriveMonitor drives;
    winex::AsyncDirLoader loader;
    winex::SearchEngine search;
    winex::MetadataLoader metaLoader;
    winex::ArchiveManager archives;
    winex::FileOperations fileOps(&trash, &undoStack);
    winex::TabManager tabManager(&settings, &loader, &search, &metaLoader);
    winex::PlatformBridge platform;

    QObject::connect(&fileOps, &winex::FileOperations::directoryMutated,
                     &tabManager, &winex::TabManager::onDirectoryMutated);
    QObject::connect(&archives, &winex::ArchiveManager::directoryMutated,
                     &tabManager, &winex::TabManager::onDirectoryMutated);
    QObject::connect(&platform, &winex::PlatformBridge::fileAttributesChanged,
                     &tabManager, &winex::TabManager::onDirectoryMutated);
    QObject::connect(&platform, &winex::PlatformBridge::metadataSaved,
                     &metaLoader, [&metaLoader, &tabManager](const QString &path, bool ok, const QString &) {
        if (ok) {
            metaLoader.invalidatePath(path);
            tabManager.refresh();
        }
    });
    QObject::connect(&platform, &winex::PlatformBridge::multipleMetadataSaved,
                     &metaLoader, [&metaLoader, &tabManager](const QStringList &paths, bool ok, const QString &) {
        if (ok) {
            for (const QString &p : paths) metaLoader.invalidatePath(p);
            tabManager.refresh();
        }
    });
    QObject::connect(&undoStack, &winex::UndoStack::operationApplied,
                     &tabManager, [&tabManager](const QString &) { tabManager.refresh(); });

    const QStringList args = parser.positionalArguments();
    if (!args.isEmpty()) {
        const QString rawArg = args.first();
        if (rawArg.startsWith(QStringLiteral("winex://"))) {
            tabManager.navigate(rawArg);
        } else {
            const QString initial = QDir::cleanPath(QFileInfo(rawArg).absoluteFilePath());
            if (QDir(initial).exists()) {
                tabManager.navigate(initial);
            }
        }
    }

    if (parser.isSet(viewOpt)) {
        tabManager.setViewMode(parser.value(viewOpt));
    }
    if (parser.isSet(sortOpt)) {
        tabManager.fileModel()->setSortBy(parser.value(sortOpt));
    }
    if (parser.isSet(groupOpt)) {
        tabManager.fileModel()->setGroupBy(parser.value(groupOpt));
    }
    if (parser.isSet(colsOpt)) {
        tabManager.fileModel()->setExtraColumns(parser.value(colsOpt).split(QLatin1Char(','), Qt::SkipEmptyParts));
    }

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("thumb"), new winex::ThumbnailProvider());

    engine.rootContext()->setContextProperty(QStringLiteral("Settings"), &settings);
    engine.rootContext()->setContextProperty(QStringLiteral("Trash"), &trash);
    engine.rootContext()->setContextProperty(QStringLiteral("Undo"), &undoStack);
    engine.rootContext()->setContextProperty(QStringLiteral("Drives"), &drives);
    engine.rootContext()->setContextProperty(QStringLiteral("Archives"), &archives);
    engine.rootContext()->setContextProperty(QStringLiteral("FileOps"), &fileOps);
    engine.rootContext()->setContextProperty(QStringLiteral("Tabs"), &tabManager);
    engine.rootContext()->setContextProperty(QStringLiteral("Search"), &search);
    engine.rootContext()->setContextProperty(QStringLiteral("Platform"), &platform);

    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed, &app,
        []() { QCoreApplication::exit(-1); }, Qt::QueuedConnection);
    engine.loadFromModule(QStringLiteral("WinEx"), QStringLiteral("Main"));

    if (!engine.rootObjects().isEmpty()) {
        QObject *rootObj = engine.rootObjects().first();
        if (parser.isSet(propsOpt)) {
            const QString target = parser.value(propsOpt);
            const int tabIdx = parser.isSet(propsTabOpt) ? parser.value(propsTabOpt).toInt() : 0;
            QTimer::singleShot(350, rootObj, [rootObj, target, tabIdx]() {
                QMetaObject::invokeMethod(rootObj, "openPropertiesWithTab",
                                          Q_ARG(QVariant, target), Q_ARG(QVariant, tabIdx));
            });
        }
        if (parser.isSet(bgMenuOpt)) {
            const QString sub = parser.value(bgMenuOpt);
            QTimer::singleShot(450, rootObj, [rootObj, sub]() {
                QMetaObject::invokeMethod(rootObj, "openBgContextMenuDemo", Q_ARG(QVariant, sub));
            });
        }
        if (parser.isSet(chooseDetailsOpt)) {
            QTimer::singleShot(450, rootObj, [rootObj]() {
                QMetaObject::invokeMethod(rootObj, "openChooseDetailsDemo");
            });
        }
        if (parser.isSet(quickLookOpt)) {
            const QString target = parser.value(quickLookOpt);
            QTimer::singleShot(500, rootObj, [rootObj, target]() {
                QMetaObject::invokeMethod(rootObj, "openQuickLookDemo", Q_ARG(QVariant, target));
            });
        }
        if (parser.isSet(openWithOpt)) {
            const QString target = parser.value(openWithOpt);
            QTimer::singleShot(500, rootObj, [rootObj, target]() {
                QMetaObject::invokeMethod(rootObj, "openOpenWithDemo", Q_ARG(QVariant, target));
            });
        }
        if (parser.isSet(screenshotOpt)) {
            const QString outFile = parser.value(screenshotOpt);
            if (auto *win = qobject_cast<QQuickWindow *>(rootObj)) {
                QTimer::singleShot(2200, win, [win, outFile, &app]() {
                    const QImage img = win->grabWindow();
                    img.save(outFile);
                    app.quit();
                });
            }
        }
    }

    return app.exec();
}
