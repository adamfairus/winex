#pragma once

#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVector>

namespace winex {

class AsyncDirLoader;
class FileListModel;
class MetadataLoader;
class SearchEngine;
class SettingsStore;

struct SavedSelection {
    QStringList selectedPaths;
    QString focusedPath;
};

struct TabState {
    QString id;
    QString path;
    QString title;
    QString iconKind;
    QStringList backStack;
    QStringList forwardStack;
    QHash<QString, SavedSelection> savedSelections;
    QString viewMode = QStringLiteral("details");
    QString searchQuery;
};

class TabManager : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList tabs READ tabsVariant NOTIFY tabsChanged)
    Q_PROPERTY(int activeIndex READ activeIndex WRITE setActiveIndex NOTIFY activeTabChanged)
    Q_PROPERTY(QString currentPath READ currentPath NOTIFY activeTabChanged)
    Q_PROPERTY(QString currentTitle READ currentTitle NOTIFY activeTabChanged)
    Q_PROPERTY(QString viewMode READ viewMode WRITE setViewMode NOTIFY activeTabChanged)
    Q_PROPERTY(QString searchQuery READ searchQuery NOTIFY activeTabChanged)
    Q_PROPERTY(bool isVirtualPage READ isVirtualPage NOTIFY activeTabChanged)
    Q_PROPERTY(bool isHome READ isHome NOTIFY activeTabChanged)
    Q_PROPERTY(bool isThisPc READ isThisPc NOTIFY activeTabChanged)
    Q_PROPERTY(bool isTrash READ isTrash NOTIFY activeTabChanged)
    Q_PROPERTY(bool isLoading READ isLoading NOTIFY loadingChanged)
    Q_PROPERTY(QString loadError READ loadError NOTIFY loadingChanged)
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY activeTabChanged)
    Q_PROPERTY(bool canGoForward READ canGoForward NOTIFY activeTabChanged)
    Q_PROPERTY(bool canGoUp READ canGoUp NOTIFY activeTabChanged)
    Q_PROPERTY(QVariantList breadcrumbs READ breadcrumbs NOTIFY activeTabChanged)
    Q_PROPERTY(winex::FileListModel *fileModel READ fileModel CONSTANT)

public:
    explicit TabManager(SettingsStore *settings,
                        AsyncDirLoader *loader,
                        SearchEngine *search,
                        MetadataLoader *metadataLoader = nullptr,
                        QObject *parent = nullptr);

    QVariantList tabsVariant() const;
    int activeIndex() const { return m_activeIndex; }
    void setActiveIndex(int index);

    QString currentPath() const;
    QString currentTitle() const;
    QString viewMode() const;
    void setViewMode(const QString &mode);
    QString searchQuery() const;

    bool isVirtualPage() const;
    bool isHome() const;
    bool isThisPc() const;
    bool isTrash() const;
    bool isLoading() const { return m_loading; }
    QString loadError() const { return m_loadError; }

    bool canGoBack() const;
    bool canGoForward() const;
    bool canGoUp() const;
    QVariantList breadcrumbs() const;

    FileListModel *fileModel() const { return m_model; }

    Q_INVOKABLE int openTab(const QString &path = QStringLiteral("winex://thispc"), bool activate = true);
    Q_INVOKABLE void closeTab(int index);
    Q_INVOKABLE void moveTab(int fromIndex, int toIndex);
    Q_INVOKABLE void detachTab(int index);
    Q_INVOKABLE void nextTab();
    Q_INVOKABLE void prevTab();

    Q_INVOKABLE void navigate(const QString &path);
    Q_INVOKABLE void goBack();
    Q_INVOKABLE void goForward();
    Q_INVOKABLE void goUp();
    Q_INVOKABLE void refresh();

    Q_INVOKABLE void runSearch(const QString &query);
    Q_INVOKABLE void clearSearch();
    Q_INVOKABLE QStringList subDirectories(const QString &dirPath) const;

public slots:
    void onDirectoryMutated(const QString &dirPath);

signals:
    void tabsChanged();
    void activeTabChanged();
    void loadingChanged();
    void selectionRestored(int row);

private:
    void loadActiveTabContent();
    void saveCurrentTabSelection();
    void setPendingRestoreForPath(const TabState &tab, const QString &targetPath, const QString &fromPath, bool preferChild);
    static QString directChildAlongPath(const QString &ancestorDir, const QString &descendantPath);
    void updateWatcher(const QString &path);
    void persistCurrentFolderView();
    static QString titleForPath(const QString &path);
    static QString iconForPath(const QString &path);

    SettingsStore *m_settings = nullptr;
    AsyncDirLoader *m_loader = nullptr;
    SearchEngine *m_search = nullptr;
    MetadataLoader *m_metaLoader = nullptr;
    FileListModel *m_model = nullptr;

    QFileSystemWatcher m_watcher;
    QTimer m_watchDebounce;
    qint64 m_ignoreWatcherUntilMs = 0;

    QVector<TabState> m_tabs;
    int m_activeIndex = -1;
    quint64 m_activeLoadGen = 0;
    quint64 m_activeSearchGen = 0;
    bool m_loading = false;
    bool m_restoringFolderView = false;
    QString m_loadError;
    int m_tabCounter = 0;
    QStringList m_pendingSelectPaths;
    QString m_pendingFocusPath;
};

} // namespace winex
