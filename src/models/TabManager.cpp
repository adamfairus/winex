#include "models/TabManager.h"
#include "core/SettingsStore.h"
#include "fs/AsyncDirLoader.h"
#include "fs/SearchEngine.h"
#include "media/MetadataLoader.h"
#include "models/FileListModel.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QProcess>

namespace winex {

TabManager::TabManager(SettingsStore *settings,
                       AsyncDirLoader *loader,
                       SearchEngine *search,
                       MetadataLoader *metadataLoader,
                       QObject *parent)
    : QObject(parent)
    , m_settings(settings)
    , m_loader(loader)
    , m_search(search)
    , m_metaLoader(metadataLoader)
    , m_model(new FileListModel(this)) {

    m_model->setShowExtensions(m_settings ? m_settings->showExtensions() : true);

    connect(m_loader, &AsyncDirLoader::batchReady, this, [this](quint64 gen, const QVector<FileEntry> &batch) {
        if (gen != m_activeLoadGen) return;
        m_model->appendEntries(batch);
        if (m_metaLoader) {
            QVector<MetadataRequestItem> reqs;
            reqs.reserve(batch.size());
            for (const FileEntry &e : batch) {
                if (!e.isDir && (e.iconKind == QStringLiteral("image") ||
                                 e.iconKind == QStringLiteral("video") ||
                                 e.iconKind == QStringLiteral("audio"))) {
                    reqs.append({e.path, e.iconKind, e.size, e.modifiedMs});
                }
            }
            if (!reqs.isEmpty()) {
                m_metaLoader->loadForItems(gen, reqs);
            }
        }
    });
    if (m_metaLoader) {
        connect(m_metaLoader, &MetadataLoader::metadataBatchReady, this,
                [this](quint64 gen, const QVector<MediaMetadataUpdate> &updates) {
            if (gen != m_activeLoadGen) return;
            m_model->applyMetadataBatch(updates);
        });
    }
    connect(m_loader, &AsyncDirLoader::loadFinished, this, [this](quint64 gen, int, const QString &error) {
        if (gen != m_activeLoadGen) return;
        m_model->finishBatchLoad();
        int restoredRow = -1;
        if (!m_pendingSelectPaths.isEmpty() || !m_pendingFocusPath.isEmpty()) {
            restoredRow = m_model->restoreSelection(m_pendingSelectPaths, m_pendingFocusPath);
            m_pendingSelectPaths.clear();
            m_pendingFocusPath.clear();
        }
        m_loading = false;
        m_loadError = error;
        emit loadingChanged();
        if (restoredRow >= 0) {
            emit selectionRestored(restoredRow);
        }
    });

    connect(m_search, &SearchEngine::batchFound, this, [this](quint64 gen, const QVector<FileEntry> &batch) {
        if (gen != m_activeSearchGen) return;
        m_model->appendEntries(batch);
    });
    connect(m_search, &SearchEngine::searchFinished, this, [this](quint64 gen, int) {
        if (gen != m_activeSearchGen) return;
        m_model->finishBatchLoad();
        m_loading = false;
        emit loadingChanged();
    });

    connect(m_model, &FileListModel::sortGroupChanged, this, &TabManager::persistCurrentFolderView);

    if (m_settings) {
        connect(m_settings, &SettingsStore::settingsChanged, this, [this]() {
            m_model->setShowExtensions(m_settings->showExtensions());
            if (!isVirtualPage() && searchQuery().isEmpty()) {
                refresh();
            }
        });
    }

    m_watchDebounce.setSingleShot(true);
    m_watchDebounce.setInterval(250);
    connect(&m_watchDebounce, &QTimer::timeout, this, [this]() {
        if (!isVirtualPage() && searchQuery().isEmpty()) {
            refresh();
        }
    });
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString &) {
        // Our own mutations already refreshed synchronously; skip the duplicate debounce refresh.
        if (QDateTime::currentMSecsSinceEpoch() < m_ignoreWatcherUntilMs) return;
        m_watchDebounce.start();
    });

    openTab(QStringLiteral("winex://thispc"), true);
}

QString TabManager::titleForPath(const QString &path) {
    if (path == QStringLiteral("winex://home")) return QStringLiteral("Home");
    if (path == QStringLiteral("winex://thispc")) return QStringLiteral("This PC");
    if (path == QStringLiteral("winex://trash")) return QStringLiteral("Recycle Bin");
    if (path == QStringLiteral("/")) return QStringLiteral("Linux Root (/)");
    const QString name = QFileInfo(path).fileName();
    return name.isEmpty() ? path : name;
}

QString TabManager::iconForPath(const QString &path) {
    if (path == QStringLiteral("winex://home")) return QStringLiteral("home");
    if (path == QStringLiteral("winex://thispc")) return QStringLiteral("pc");
    if (path == QStringLiteral("winex://trash")) return QStringLiteral("trash");
    return QStringLiteral("folder");
}

QVariantList TabManager::tabsVariant() const {
    QVariantList out;
    out.reserve(m_tabs.size());
    for (int i = 0; i < m_tabs.size(); ++i) {
        const TabState &t = m_tabs.at(i);
        out.append(QVariantMap{
            {QStringLiteral("id"), t.id},
            {QStringLiteral("path"), t.path},
            {QStringLiteral("title"), t.title},
            {QStringLiteral("iconKind"), t.iconKind},
            {QStringLiteral("active"), i == m_activeIndex},
        });
    }
    return out;
}

int TabManager::openTab(const QString &path, bool activate) {
    QString normalized = path.trimmed();
    if (normalized.isEmpty()) normalized = QDir::homePath();
    if (!normalized.startsWith(QStringLiteral("winex://"))) {
        if (normalized == QStringLiteral("~")) normalized = QDir::homePath();
        else if (normalized.startsWith(QStringLiteral("~/"))) normalized = QDir::homePath() + normalized.mid(1);
        normalized = QDir::cleanPath(normalized);
    }

    TabState tab;
    tab.id = QStringLiteral("tab_%1").arg(++m_tabCounter);
    tab.path = normalized;
    tab.title = titleForPath(normalized);
    tab.iconKind = iconForPath(normalized);

    m_tabs.append(tab);
    const int idx = m_tabs.size() - 1;
    emit tabsChanged();

    if (activate || m_activeIndex < 0) {
        setActiveIndex(idx);
    }
    return idx;
}

void TabManager::closeTab(int index) {
    if (index < 0 || index >= m_tabs.size()) return;
    if (m_tabs.size() == 1) {
        navigate(QStringLiteral("winex://thispc"));
        return;
    }
    const bool closingActive = (index == m_activeIndex);
    const int prevActive = m_activeIndex;
    if (!closingActive) {
        saveCurrentTabSelection();
    }
    m_tabs.removeAt(index);
    if (m_activeIndex >= m_tabs.size()) {
        m_activeIndex = m_tabs.size() - 1;
    } else if (m_activeIndex > index) {
        --m_activeIndex;
    }
    emit tabsChanged();
    if (closingActive || m_activeIndex != prevActive) {
        emit activeTabChanged();
    }
    if (closingActive) {
        if (m_activeIndex >= 0 && m_activeIndex < m_tabs.size()) {
            setPendingRestoreForPath(m_tabs.at(m_activeIndex), m_tabs.at(m_activeIndex).path, QString(), false);
        }
        loadActiveTabContent();
    }
}

void TabManager::moveTab(int fromIndex, int toIndex) {
    if (fromIndex < 0 || fromIndex >= m_tabs.size() ||
        toIndex < 0 || toIndex >= m_tabs.size() ||
        fromIndex == toIndex) {
        return;
    }
    const TabState moved = m_tabs.takeAt(fromIndex);
    m_tabs.insert(toIndex, moved);
    if (m_activeIndex == fromIndex) {
        m_activeIndex = toIndex;
    } else if (fromIndex < m_activeIndex && toIndex >= m_activeIndex) {
        --m_activeIndex;
    } else if (fromIndex > m_activeIndex && toIndex <= m_activeIndex) {
        ++m_activeIndex;
    }
    emit tabsChanged();
    emit activeTabChanged();
}

void TabManager::detachTab(int index) {
    if (m_tabs.size() <= 1 || index < 0 || index >= m_tabs.size()) {
        return;
    }
    const QString path = m_tabs.at(index).path;
    const QString exe = QCoreApplication::applicationFilePath();
    if (!exe.isEmpty() && QProcess::startDetached(exe, {path})) {
        closeTab(index);
    }
}

void TabManager::setActiveIndex(int index) {
    if (index < 0 || index >= m_tabs.size() || index == m_activeIndex) return;
    saveCurrentTabSelection();
    m_activeIndex = index;
    emit tabsChanged();
    emit activeTabChanged();
    setPendingRestoreForPath(m_tabs.at(m_activeIndex), m_tabs.at(m_activeIndex).path, QString(), false);
    loadActiveTabContent();
}

void TabManager::nextTab() {
    if (m_tabs.size() <= 1) return;
    setActiveIndex((m_activeIndex + 1) % m_tabs.size());
}

void TabManager::prevTab() {
    if (m_tabs.size() <= 1) return;
    setActiveIndex((m_activeIndex - 1 + m_tabs.size()) % m_tabs.size());
}

QString TabManager::currentPath() const {
    return (m_activeIndex >= 0 && m_activeIndex < m_tabs.size()) ? m_tabs.at(m_activeIndex).path : QString();
}

QString TabManager::currentTitle() const {
    return (m_activeIndex >= 0 && m_activeIndex < m_tabs.size()) ? m_tabs.at(m_activeIndex).title : QString();
}

QString TabManager::viewMode() const {
    return (m_activeIndex >= 0 && m_activeIndex < m_tabs.size()) ? m_tabs.at(m_activeIndex).viewMode : QStringLiteral("details");
}

void TabManager::setViewMode(const QString &mode) {
    if (m_activeIndex < 0 || m_activeIndex >= m_tabs.size()) return;
    if (m_tabs[m_activeIndex].viewMode == mode) return;
    m_tabs[m_activeIndex].viewMode = mode;
    persistCurrentFolderView();
    emit activeTabChanged();
}

QString TabManager::searchQuery() const {
    return (m_activeIndex >= 0 && m_activeIndex < m_tabs.size()) ? m_tabs.at(m_activeIndex).searchQuery : QString();
}

bool TabManager::isVirtualPage() const { return searchQuery().isEmpty() && currentPath().startsWith(QStringLiteral("winex://")); }
bool TabManager::isHome() const { return searchQuery().isEmpty() && currentPath() == QStringLiteral("winex://home"); }
bool TabManager::isThisPc() const { return searchQuery().isEmpty() && currentPath() == QStringLiteral("winex://thispc"); }
bool TabManager::isTrash() const { return searchQuery().isEmpty() && currentPath() == QStringLiteral("winex://trash"); }

bool TabManager::canGoBack() const {
    return m_activeIndex >= 0 && !m_tabs.at(m_activeIndex).backStack.isEmpty();
}

bool TabManager::canGoForward() const {
    return m_activeIndex >= 0 && !m_tabs.at(m_activeIndex).forwardStack.isEmpty();
}

bool TabManager::canGoUp() const {
    const QString p = currentPath();
    if (p.isEmpty() || p == QStringLiteral("winex://home") || p == QStringLiteral("winex://thispc")) return false;
    return true;
}

QVariantList TabManager::breadcrumbs() const {
    QVariantList crumbs;
    const QString p = currentPath();
    if (p == QStringLiteral("winex://home")) {
        crumbs.append(QVariantMap{{QStringLiteral("label"), QStringLiteral("Home")}, {QStringLiteral("path"), p}});
        return crumbs;
    }
    if (p == QStringLiteral("winex://thispc")) {
        crumbs.append(QVariantMap{{QStringLiteral("label"), QStringLiteral("This PC")}, {QStringLiteral("path"), p}});
        return crumbs;
    }
    if (p == QStringLiteral("winex://trash")) {
        crumbs.append(QVariantMap{{QStringLiteral("label"), QStringLiteral("Recycle Bin")}, {QStringLiteral("path"), p}});
        return crumbs;
    }

    crumbs.append(QVariantMap{{QStringLiteral("label"), QStringLiteral("This PC")}, {QStringLiteral("path"), QStringLiteral("winex://thispc")}});
    crumbs.append(QVariantMap{{QStringLiteral("label"), QStringLiteral("/")}, {QStringLiteral("path"), QStringLiteral("/")}});

    const QStringList parts = p.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    QString accum;
    for (const QString &part : parts) {
        accum += QLatin1Char('/') + part;
        crumbs.append(QVariantMap{{QStringLiteral("label"), part}, {QStringLiteral("path"), accum}});
    }
    return crumbs;
}

void TabManager::navigate(const QString &rawPath) {
    if (m_activeIndex < 0) return;

    QString target = rawPath.trimmed();
    if (target.isEmpty()) return;
    if (!target.startsWith(QStringLiteral("winex://"))) {
        if (target == QStringLiteral("~")) target = QDir::homePath();
        else if (target.startsWith(QStringLiteral("~/"))) target = QDir::homePath() + target.mid(1);
        target = QDir::cleanPath(target);
        if (!QDir(target).exists()) {
            m_loadError = QStringLiteral("Cannot find \"%1\". Check the spelling and try again.").arg(target);
            emit loadingChanged();
            return;
        }
    }

    saveCurrentTabSelection();

    TabState &tab = m_tabs[m_activeIndex];
    const QString prevPath = tab.path;
    if (tab.path != target) {
        // If entering a direct child of prevPath and prevPath had no saved selection, record the entered child
        const QString enteredChild = directChildAlongPath(prevPath, target);
        if (!enteredChild.isEmpty() && !tab.savedSelections.contains(prevPath)) {
            tab.savedSelections.insert(prevPath, SavedSelection{{enteredChild}, enteredChild});
        }
        if (!tab.path.isEmpty()) {
            tab.backStack.append(tab.path);
        }
        tab.forwardStack.clear();
        tab.path = target;
        tab.title = titleForPath(target);
        tab.iconKind = iconForPath(target);
    }
    tab.searchQuery.clear();

    if (target == prevPath) {
        setPendingRestoreForPath(tab, target, QString(), false);
    } else if (!directChildAlongPath(target, prevPath).isEmpty()) {
        // Navigating up to an ancestor (Up button / Alt+Up / Backspace / Breadcrumb): select the child we came from
        setPendingRestoreForPath(tab, target, prevPath, true);
    } else {
        m_pendingSelectPaths.clear();
        m_pendingFocusPath.clear();
    }

    if (m_settings && !target.startsWith(QStringLiteral("winex://"))) {
        m_settings->recordRecentFolder(target);
    }

    emit tabsChanged();
    emit activeTabChanged();
    loadActiveTabContent();
}

void TabManager::goBack() {
    if (!canGoBack()) return;
    saveCurrentTabSelection();
    TabState &tab = m_tabs[m_activeIndex];
    const QString prevPath = tab.path;
    tab.forwardStack.append(tab.path);
    tab.path = tab.backStack.takeLast();
    tab.title = titleForPath(tab.path);
    tab.iconKind = iconForPath(tab.path);
    tab.searchQuery.clear();
    setPendingRestoreForPath(tab, tab.path, prevPath, false);
    emit tabsChanged();
    emit activeTabChanged();
    loadActiveTabContent();
}

void TabManager::goForward() {
    if (!canGoForward()) return;
    saveCurrentTabSelection();
    TabState &tab = m_tabs[m_activeIndex];
    const QString prevPath = tab.path;
    tab.backStack.append(tab.path);
    tab.path = tab.forwardStack.takeLast();
    tab.title = titleForPath(tab.path);
    tab.iconKind = iconForPath(tab.path);
    tab.searchQuery.clear();
    setPendingRestoreForPath(tab, tab.path, prevPath, false);
    emit tabsChanged();
    emit activeTabChanged();
    loadActiveTabContent();
}

void TabManager::goUp() {
    const QString p = currentPath();
    if (p == QStringLiteral("/") || p == QStringLiteral("winex://trash")) {
        navigate(QStringLiteral("winex://thispc"));
        return;
    }
    if (p.startsWith(QStringLiteral("winex://"))) return;
    QDir d(p);
    if (d.cdUp()) {
        navigate(d.absolutePath());
    } else {
        navigate(QStringLiteral("winex://thispc"));
    }
}

void TabManager::refresh() {
    saveCurrentTabSelection();
    if (m_activeIndex >= 0 && m_activeIndex < m_tabs.size()) {
        setPendingRestoreForPath(m_tabs.at(m_activeIndex), m_tabs.at(m_activeIndex).path, QString(), false);
    }
    loadActiveTabContent();
}

void TabManager::saveCurrentTabSelection() {
    if (m_activeIndex < 0 || m_activeIndex >= m_tabs.size()) return;
    TabState &tab = m_tabs[m_activeIndex];
    if (tab.path.isEmpty() || tab.path.startsWith(QStringLiteral("winex://"))) return;

    const QStringList selPaths = m_model->selectedPaths();
    QString focusPath = m_model->pathAt(m_model->focusedRow());
    if (focusPath.isEmpty() && !selPaths.isEmpty()) {
        focusPath = selPaths.first();
    }

    if (!selPaths.isEmpty() || !focusPath.isEmpty()) {
        tab.savedSelections.insert(tab.path, SavedSelection{selPaths, focusPath});
    } else if (!m_loading) {
        tab.savedSelections.remove(tab.path);
    }
}

QString TabManager::directChildAlongPath(const QString &ancestorDir, const QString &descendantPath) {
    if (ancestorDir.isEmpty() || descendantPath.isEmpty() ||
        ancestorDir.startsWith(QStringLiteral("winex://")) ||
        descendantPath.startsWith(QStringLiteral("winex://"))) {
        return QString();
    }
    const QString anc = QDir::cleanPath(ancestorDir);
    const QString desc = QDir::cleanPath(descendantPath);
    if (anc == desc) return QString();

    if (anc == QStringLiteral("/")) {
        if (!desc.startsWith(QLatin1Char('/')) || desc.size() <= 1) return QString();
        const int slash = desc.indexOf(QLatin1Char('/'), 1);
        return (slash > 0) ? desc.left(slash) : desc;
    }

    const QString prefix = anc + QLatin1Char('/');
    if (!desc.startsWith(prefix)) return QString();
    const QString rel = desc.mid(prefix.size());
    const int slash = rel.indexOf(QLatin1Char('/'));
    const QString seg = (slash > 0) ? rel.left(slash) : rel;
    return seg.isEmpty() ? QString() : (prefix + seg);
}

void TabManager::setPendingRestoreForPath(const TabState &tab,
                                          const QString &targetPath,
                                          const QString &fromPath,
                                          bool preferChild) {
    m_pendingSelectPaths.clear();
    m_pendingFocusPath.clear();
    if (targetPath.isEmpty() || targetPath.startsWith(QStringLiteral("winex://"))) {
        return;
    }

    const QString child = directChildAlongPath(targetPath, fromPath);
    const auto it = tab.savedSelections.constFind(targetPath);
    const bool hasSaved = (it != tab.savedSelections.cend()) &&
                          (!it->selectedPaths.isEmpty() || !it->focusedPath.isEmpty());

    if (preferChild && !child.isEmpty()) {
        m_pendingSelectPaths = {child};
        m_pendingFocusPath = child;
    } else if (hasSaved) {
        m_pendingSelectPaths = it->selectedPaths;
        m_pendingFocusPath = it->focusedPath;
    } else if (!child.isEmpty()) {
        m_pendingSelectPaths = {child};
        m_pendingFocusPath = child;
    }
}

void TabManager::runSearch(const QString &query) {
    if (m_activeIndex < 0) return;
    const QString trimmed = query.trimmed();
    TabState &tab = m_tabs[m_activeIndex];
    tab.searchQuery = trimmed;
    emit activeTabChanged();

    if (trimmed.isEmpty()) {
        loadActiveTabContent();
        return;
    }

    m_activeLoadGen = 0;
    m_loader->cancel();
    m_search->cancel();
    if (m_metaLoader) m_metaLoader->cancel();
    m_model->clearEntries();

    const QString root = tab.path.startsWith(QStringLiteral("winex://")) ? QDir::homePath() : tab.path;
    m_loading = true;
    m_loadError.clear();
    emit loadingChanged();
    m_activeSearchGen = m_search->startSearch(root, trimmed, m_settings && m_settings->showHidden());
}

void TabManager::clearSearch() {
    if (m_activeIndex < 0) return;
    if (m_tabs[m_activeIndex].searchQuery.isEmpty()) return;
    m_tabs[m_activeIndex].searchQuery.clear();
    m_activeSearchGen = 0;
    m_search->cancel();
    emit activeTabChanged();
    loadActiveTabContent();
}

QStringList TabManager::subDirectories(const QString &dirPath) const {
    if (dirPath.startsWith(QStringLiteral("winex://"))) return {};
    QDir d(dirPath);
    QDir::Filters f = QDir::Dirs | QDir::NoDotAndDotDot;
    if (m_settings && m_settings->showHidden()) f |= QDir::Hidden;
    return d.entryList(f, QDir::Name | QDir::IgnoreCase);
}

void TabManager::onDirectoryMutated(const QString &dirPath) {
    if (!isVirtualPage() && QDir::cleanPath(currentPath()) == QDir::cleanPath(dirPath)) {
        m_ignoreWatcherUntilMs = QDateTime::currentMSecsSinceEpoch() + 500;
        refresh();
    }
}

void TabManager::updateWatcher(const QString &path) {
    const QStringList existing = m_watcher.directories();
    if (!existing.isEmpty()) {
        m_watcher.removePaths(existing);
    }
    if (!path.isEmpty() && !path.startsWith(QStringLiteral("winex://")) && QDir(path).exists()) {
        m_watcher.addPath(path);
    }
}

void TabManager::persistCurrentFolderView() {
    if (m_restoringFolderView || !m_settings || m_activeIndex < 0) return;
    const QString p = currentPath();
    if (p.isEmpty() || p.startsWith(QStringLiteral("winex://"))) return;

    FolderViewState st;
    st.viewMode = m_tabs.at(m_activeIndex).viewMode;
    st.sortBy = m_model->sortBy();
    st.sortAscending = m_model->sortAscending();
    st.groupBy = m_model->groupBy();
    st.groupAscending = m_model->groupAscending();
    st.extraColumns = m_model->extraColumns();
    m_settings->saveFolderViewState(p, st);
}

void TabManager::loadActiveTabContent() {
    if (m_activeIndex < 0 || m_activeIndex >= m_tabs.size()) return;
    TabState &tab = m_tabs[m_activeIndex];

    m_activeLoadGen = 0;
    m_activeSearchGen = 0;
    m_loader->cancel();
    m_search->cancel();
    if (m_metaLoader) m_metaLoader->cancel();
    m_model->clearEntries();
    m_loadError.clear();

    if (!tab.searchQuery.isEmpty()) {
        runSearch(tab.searchQuery);
        return;
    }

    if (tab.path.startsWith(QStringLiteral("winex://"))) {
        updateWatcher(QString());
        m_loading = false;
        emit loadingChanged();
        return;
    }

    // Apply persisted per-folder view state (keep signals live so QML Sort/Group/Columns bindings stay in sync!)
    if (m_settings) {
        const FolderViewState st = m_settings->folderViewState(tab.path);
        tab.viewMode = st.viewMode;
        m_restoringFolderView = true;
        m_model->setSortBy(st.sortBy);
        m_model->setSortAscending(st.sortAscending);
        m_model->setGroupBy(st.groupBy);
        m_model->setGroupAscending(st.groupAscending);
        m_model->setExtraColumns(st.extraColumns);
        m_restoringFolderView = false;
        emit activeTabChanged();
    }

    updateWatcher(tab.path);
    m_loading = true;
    emit loadingChanged();
    m_activeLoadGen = m_loader->loadDirectory(tab.path, m_settings && m_settings->showHidden());
}

} // namespace winex
