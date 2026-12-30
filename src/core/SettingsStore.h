#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace winex {

struct FolderViewState {
    QString viewMode = QStringLiteral("details");
    QString sortBy = QStringLiteral("name");
    bool sortAscending = true;
    QString groupBy = QStringLiteral("none");
    bool groupAscending = true;
    QStringList extraColumns;       // ordered active columns; supports "key:width" entries (e.g. "name:280,modified:136,type:130,size:88,tags:118")
};

class SettingsStore : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString theme READ theme WRITE setTheme NOTIFY settingsChanged)
    Q_PROPERTY(bool micaGlass READ micaGlass WRITE setMicaGlass NOTIFY settingsChanged)
    Q_PROPERTY(double micaOpacity READ micaOpacity WRITE setMicaOpacity NOTIFY settingsChanged)
    Q_PROPERTY(bool showHidden READ showHidden WRITE setShowHidden NOTIFY settingsChanged)
    Q_PROPERTY(bool showExtensions READ showExtensions WRITE setShowExtensions NOTIFY settingsChanged)
    Q_PROPERTY(bool showDetailsPane READ showDetailsPane WRITE setShowDetailsPane NOTIFY settingsChanged)
    Q_PROPERTY(bool showCheckboxes READ showCheckboxes WRITE setShowCheckboxes NOTIFY settingsChanged)
    Q_PROPERTY(bool compactMode READ compactMode WRITE setCompactMode NOTIFY settingsChanged)
    Q_PROPERTY(QStringList pinnedFolders READ pinnedFolders NOTIFY pinnedFoldersChanged)

public:
    explicit SettingsStore(const QString &dbPath = QString(), QObject *parent = nullptr);
    ~SettingsStore() override;

    QString theme() const;
    void setTheme(const QString &theme);

    bool micaGlass() const;
    void setMicaGlass(bool enabled);

    double micaOpacity() const;
    void setMicaOpacity(double opacity);

    bool showHidden() const;
    void setShowHidden(bool show);

    bool showExtensions() const;
    void setShowExtensions(bool show);

    bool showDetailsPane() const;
    void setShowDetailsPane(bool show);

    bool showCheckboxes() const;
    void setShowCheckboxes(bool show);

    bool compactMode() const;
    void setCompactMode(bool compact);

    QStringList pinnedFolders() const;
    Q_INVOKABLE bool pinFolder(const QString &path);
    Q_INVOKABLE bool unpinFolder(const QString &path);
    Q_INVOKABLE bool isPinned(const QString &path) const;

    FolderViewState folderViewState(const QString &folderPath) const;
    void saveFolderViewState(const QString &folderPath, const FolderViewState &state);

    Q_INVOKABLE QVariantMap folderViewStateMap(const QString &folderPath) const;
    Q_INVOKABLE void saveFolderViewStateMap(const QString &folderPath, const QVariantMap &map);

    Q_INVOKABLE void recordRecentFolder(const QString &folderPath);
    Q_INVOKABLE QStringList recentFolders(int limit = 12) const;

signals:
    void settingsChanged();
    void pinnedFoldersChanged();

private:
    void initSchema();
    void seedDefaultsIfEmpty();
    QString getKV(const QString &key, const QString &fallback) const;
    void setKV(const QString &key, const QString &value);

    QString m_connectionName;
    QString m_dbPath;

    QString m_theme = QStringLiteral("dark");
    bool m_micaGlass = false;
    double m_micaOpacity = 0.88;
    bool m_showHidden = false;
    bool m_showExtensions = true;
    bool m_showDetailsPane = false;
    bool m_showCheckboxes = false;
    bool m_compactMode = false;
    QStringList m_pinnedFolders;
};

} // namespace winex
