#include "core/SettingsStore.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QUuid>

namespace winex {

namespace {

QString defaultDbPath() {
    const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dataDir);
    return dataDir + QStringLiteral("/winex_state.db");
}

} // namespace

SettingsStore::SettingsStore(const QString &dbPath, QObject *parent)
    : QObject(parent)
    , m_connectionName(QStringLiteral("winex_settings_") + QUuid::createUuid().toString(QUuid::Id128))
    , m_dbPath(dbPath.isEmpty() ? defaultDbPath() : dbPath) {
    QFileInfo fi(m_dbPath);
    QDir().mkpath(fi.absolutePath());

    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    db.setDatabaseName(m_dbPath);
    if (db.open()) {
        initSchema();
        seedDefaultsIfEmpty();

        m_theme = getKV(QStringLiteral("theme"), QStringLiteral("dark"));
        const bool defaultMica = !qEnvironmentVariableIsEmpty("HYPRLAND_INSTANCE_SIGNATURE");
        m_micaGlass = getKV(QStringLiteral("micaGlass"), defaultMica ? QStringLiteral("1") : QStringLiteral("0")) == QStringLiteral("1");
        m_micaOpacity = getKV(QStringLiteral("micaOpacity"), QStringLiteral("0.88")).toDouble();
        m_showHidden = getKV(QStringLiteral("showHidden"), QStringLiteral("0")) == QStringLiteral("1");
        m_showExtensions = getKV(QStringLiteral("showExtensions"), QStringLiteral("1")) == QStringLiteral("1");
        m_showDetailsPane = getKV(QStringLiteral("showDetailsPane"), QStringLiteral("0")) == QStringLiteral("1");
        m_showCheckboxes = getKV(QStringLiteral("showCheckboxes"), QStringLiteral("0")) == QStringLiteral("1");
        m_compactMode = getKV(QStringLiteral("compactMode"), QStringLiteral("0")) == QStringLiteral("1");

        QSqlQuery q(db);
        q.exec(QStringLiteral("SELECT path FROM pinned_folders ORDER BY position ASC"));
        while (q.next()) {
            m_pinnedFolders.append(q.value(0).toString());
        }
    }
}

SettingsStore::~SettingsStore() {
    {
        QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
        if (db.isOpen()) {
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(m_connectionName);
}

void SettingsStore::initSchema() {
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery q(db);
    q.exec(QStringLiteral("PRAGMA journal_mode=WAL"));
    q.exec(QStringLiteral(
        "CREATE TABLE IF NOT EXISTS kv_settings ("
        "  key TEXT PRIMARY KEY,"
        "  value TEXT NOT NULL"
        ")"));
    q.exec(QStringLiteral(
        "CREATE TABLE IF NOT EXISTS pinned_folders ("
        "  path TEXT PRIMARY KEY,"
        "  position INTEGER NOT NULL"
        ")"));
    q.exec(QStringLiteral(
        "CREATE TABLE IF NOT EXISTS folder_views ("
        "  path TEXT PRIMARY KEY,"
        "  view_mode TEXT NOT NULL,"
        "  sort_by TEXT NOT NULL,"
        "  sort_asc INTEGER NOT NULL,"
        "  group_by TEXT NOT NULL,"
        "  group_asc INTEGER NOT NULL,"
        "  extra_columns TEXT NOT NULL DEFAULT ''"
        ")"));
    // Migrate older databases cleanly if extra_columns column doesn't exist yet
    q.exec(QStringLiteral("ALTER TABLE folder_views ADD COLUMN extra_columns TEXT NOT NULL DEFAULT ''"));
    q.exec(QStringLiteral(
        "CREATE TABLE IF NOT EXISTS recent_folders ("
        "  path TEXT PRIMARY KEY,"
        "  visited_ms INTEGER NOT NULL"
        ")"));
}

void SettingsStore::seedDefaultsIfEmpty() {
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery q(db);
    q.exec(QStringLiteral("SELECT COUNT(*) FROM pinned_folders"));
    if (q.next() && q.value(0).toInt() > 0) {
        return;
    }

    if (getKV(QStringLiteral("pins_seeded"), QStringLiteral("0")) == QStringLiteral("1")) {
        return;
    }

    const QString home = QDir::homePath();
    const QStringList candidates = {
        QStandardPaths::writableLocation(QStandardPaths::DesktopLocation),
        QStandardPaths::writableLocation(QStandardPaths::DownloadLocation),
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),
        QStandardPaths::writableLocation(QStandardPaths::PicturesLocation),
        QStandardPaths::writableLocation(QStandardPaths::MusicLocation),
        QStandardPaths::writableLocation(QStandardPaths::MoviesLocation),
    };

    int pos = 0;
    QSqlQuery ins(db);
    ins.prepare(QStringLiteral("INSERT OR IGNORE INTO pinned_folders (path, position) VALUES (?, ?)"));
    for (const QString &dir : candidates) {
        if (!dir.isEmpty() && dir != home && QDir(dir).exists()) {
            ins.addBindValue(QDir::cleanPath(dir));
            ins.addBindValue(pos++);
            ins.exec();
        }
    }
    if (pos == 0) {
        ins.addBindValue(home);
        ins.addBindValue(0);
        ins.exec();
    }
    setKV(QStringLiteral("pins_seeded"), QStringLiteral("1"));
}

QString SettingsStore::getKV(const QString &key, const QString &fallback) const {
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery q(db);
    q.prepare(QStringLiteral("SELECT value FROM kv_settings WHERE key = ?"));
    q.addBindValue(key);
    if (q.exec() && q.next()) {
        return q.value(0).toString();
    }
    return fallback;
}

void SettingsStore::setKV(const QString &key, const QString &value) {
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery q(db);
    q.prepare(QStringLiteral("INSERT OR REPLACE INTO kv_settings (key, value) VALUES (?, ?)"));
    q.addBindValue(key);
    q.addBindValue(value);
    q.exec();
}

QString SettingsStore::theme() const { return m_theme; }
void SettingsStore::setTheme(const QString &theme) {
    const QString normalized = (theme == QStringLiteral("light")) ? QStringLiteral("light") : QStringLiteral("dark");
    if (m_theme == normalized) return;
    m_theme = normalized;
    setKV(QStringLiteral("theme"), m_theme);
    emit settingsChanged();
}

bool SettingsStore::micaGlass() const { return m_micaGlass; }
void SettingsStore::setMicaGlass(bool enabled) {
    if (m_micaGlass == enabled) return;
    m_micaGlass = enabled;
    setKV(QStringLiteral("micaGlass"), enabled ? QStringLiteral("1") : QStringLiteral("0"));
    emit settingsChanged();
}

double SettingsStore::micaOpacity() const { return m_micaOpacity; }
void SettingsStore::setMicaOpacity(double opacity) {
    const double clamped = qBound(0.45, opacity, 1.0);
    if (qFuzzyCompare(m_micaOpacity, clamped)) return;
    m_micaOpacity = clamped;
    setKV(QStringLiteral("micaOpacity"), QString::number(clamped, 'f', 2));
    emit settingsChanged();
}

bool SettingsStore::showHidden() const { return m_showHidden; }
void SettingsStore::setShowHidden(bool show) {
    if (m_showHidden == show) return;
    m_showHidden = show;
    setKV(QStringLiteral("showHidden"), show ? QStringLiteral("1") : QStringLiteral("0"));
    emit settingsChanged();
}

bool SettingsStore::showExtensions() const { return m_showExtensions; }
void SettingsStore::setShowExtensions(bool show) {
    if (m_showExtensions == show) return;
    m_showExtensions = show;
    setKV(QStringLiteral("showExtensions"), show ? QStringLiteral("1") : QStringLiteral("0"));
    emit settingsChanged();
}

bool SettingsStore::showDetailsPane() const { return m_showDetailsPane; }
void SettingsStore::setShowDetailsPane(bool show) {
    if (m_showDetailsPane == show) return;
    m_showDetailsPane = show;
    setKV(QStringLiteral("showDetailsPane"), show ? QStringLiteral("1") : QStringLiteral("0"));
    emit settingsChanged();
}

bool SettingsStore::showCheckboxes() const { return m_showCheckboxes; }
void SettingsStore::setShowCheckboxes(bool show) {
    if (m_showCheckboxes == show) return;
    m_showCheckboxes = show;
    setKV(QStringLiteral("showCheckboxes"), show ? QStringLiteral("1") : QStringLiteral("0"));
    emit settingsChanged();
}

bool SettingsStore::compactMode() const { return m_compactMode; }
void SettingsStore::setCompactMode(bool compact) {
    if (m_compactMode == compact) return;
    m_compactMode = compact;
    setKV(QStringLiteral("compactMode"), compact ? QStringLiteral("1") : QStringLiteral("0"));
    emit settingsChanged();
}

QStringList SettingsStore::pinnedFolders() const { return m_pinnedFolders; }

bool SettingsStore::pinFolder(const QString &path) {
    const QString clean = QDir::cleanPath(path);
    if (clean.isEmpty() || m_pinnedFolders.contains(clean)) {
        return false;
    }
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    int nextPos = m_pinnedFolders.size();
    {
        QSqlQuery maxQ(db);
        if (maxQ.exec(QStringLiteral("SELECT COALESCE(MAX(position), -1) + 1 FROM pinned_folders")) && maxQ.next()) {
            nextPos = maxQ.value(0).toInt();
        }
    }
    QSqlQuery q(db);
    q.prepare(QStringLiteral("INSERT OR REPLACE INTO pinned_folders (path, position) VALUES (?, ?)"));
    q.addBindValue(clean);
    q.addBindValue(nextPos);
    if (!q.exec()) {
        return false;
    }
    m_pinnedFolders.append(clean);
    emit pinnedFoldersChanged();
    return true;
}

bool SettingsStore::unpinFolder(const QString &path) {
    const QString clean = QDir::cleanPath(path);
    if (!m_pinnedFolders.contains(clean)) {
        return false;
    }
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery q(db);
    q.prepare(QStringLiteral("DELETE FROM pinned_folders WHERE path = ?"));
    q.addBindValue(clean);
    if (!q.exec()) {
        return false;
    }
    m_pinnedFolders.removeAll(clean);
    emit pinnedFoldersChanged();
    return true;
}

bool SettingsStore::isPinned(const QString &path) const {
    return m_pinnedFolders.contains(QDir::cleanPath(path));
}

FolderViewState SettingsStore::folderViewState(const QString &folderPath) const {
    FolderViewState state;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery q(db);
    q.prepare(QStringLiteral("SELECT view_mode, sort_by, sort_asc, group_by, group_asc, extra_columns FROM folder_views WHERE path = ?"));
    q.addBindValue(QDir::cleanPath(folderPath));
    if (q.exec() && q.next()) {
        state.viewMode = q.value(0).toString();
        state.sortBy = q.value(1).toString();
        state.sortAscending = q.value(2).toInt() != 0;
        state.groupBy = q.value(3).toString();
        state.groupAscending = q.value(4).toInt() != 0;
        const QString cols = q.value(5).toString();
        if (!cols.isEmpty()) {
            state.extraColumns = cols.split(QLatin1Char(','), Qt::SkipEmptyParts);
        }
    }
    return state;
}

void SettingsStore::saveFolderViewState(const QString &folderPath, const FolderViewState &state) {
    if (folderPath.isEmpty()) return;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery q(db);
    q.prepare(QStringLiteral(
        "INSERT OR REPLACE INTO folder_views (path, view_mode, sort_by, sort_asc, group_by, group_asc, extra_columns) "
        "VALUES (?, ?, ?, ?, ?, ?, ?)"));
    q.addBindValue(QDir::cleanPath(folderPath));
    q.addBindValue(state.viewMode);
    q.addBindValue(state.sortBy);
    q.addBindValue(state.sortAscending ? 1 : 0);
    q.addBindValue(state.groupBy);
    q.addBindValue(state.groupAscending ? 1 : 0);
    q.addBindValue(state.extraColumns.join(QLatin1Char(',')));
    q.exec();
}

QVariantMap SettingsStore::folderViewStateMap(const QString &folderPath) const {
    const FolderViewState st = folderViewState(folderPath);
    return {
        {QStringLiteral("viewMode"), st.viewMode},
        {QStringLiteral("sortBy"), st.sortBy},
        {QStringLiteral("sortAscending"), st.sortAscending},
        {QStringLiteral("groupBy"), st.groupBy},
        {QStringLiteral("groupAscending"), st.groupAscending},
    };
}

void SettingsStore::saveFolderViewStateMap(const QString &folderPath, const QVariantMap &map) {
    FolderViewState st = folderViewState(folderPath);
    if (map.contains(QStringLiteral("viewMode"))) st.viewMode = map.value(QStringLiteral("viewMode")).toString();
    if (map.contains(QStringLiteral("sortBy"))) st.sortBy = map.value(QStringLiteral("sortBy")).toString();
    if (map.contains(QStringLiteral("sortAscending"))) st.sortAscending = map.value(QStringLiteral("sortAscending")).toBool();
    if (map.contains(QStringLiteral("groupBy"))) st.groupBy = map.value(QStringLiteral("groupBy")).toString();
    if (map.contains(QStringLiteral("groupAscending"))) st.groupAscending = map.value(QStringLiteral("groupAscending")).toBool();
    saveFolderViewState(folderPath, st);
}

void SettingsStore::recordRecentFolder(const QString &folderPath) {
    const QString clean = QDir::cleanPath(folderPath);
    if (clean.isEmpty() || clean.startsWith(QStringLiteral("winex://"))) {
        return;
    }
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery q(db);
    q.prepare(QStringLiteral("INSERT OR REPLACE INTO recent_folders (path, visited_ms) VALUES (?, ?)"));
    q.addBindValue(clean);
    q.addBindValue(QDateTime::currentMSecsSinceEpoch());
    q.exec();
}

QStringList SettingsStore::recentFolders(int limit) const {
    QStringList out;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery q(db);
    q.prepare(QStringLiteral("SELECT path FROM recent_folders ORDER BY visited_ms DESC LIMIT ?"));
    q.addBindValue(limit);
    if (q.exec()) {
        while (q.next()) {
            const QString p = q.value(0).toString();
            if (QDir(p).exists()) {
                out.append(p);
            }
        }
    }
    return out;
}

} // namespace winex
