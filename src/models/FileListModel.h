#pragma once

#include "core/FileEntry.h"

#include <QAbstractListModel>
#include <QHash>
#include <QSet>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>

namespace winex {

struct ColumnSpec {
    QString key;
    QString label;
    int width = 120;
    bool rightAlign = false;
};

class FileListModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int totalCount READ totalCount NOTIFY modelStatsChanged)
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY selectionChanged)
    Q_PROPERTY(qint64 selectedBytes READ selectedBytes NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedBytesText READ selectedBytesText NOTIFY selectionChanged)
    Q_PROPERTY(QString sortBy READ sortBy WRITE setSortBy NOTIFY sortGroupChanged)
    Q_PROPERTY(bool sortAscending READ sortAscending WRITE setSortAscending NOTIFY sortGroupChanged)
    Q_PROPERTY(QString groupBy READ groupBy WRITE setGroupBy NOTIFY sortGroupChanged)
    Q_PROPERTY(bool groupAscending READ groupAscending WRITE setGroupAscending NOTIFY sortGroupChanged)
    Q_PROPERTY(QString filterText READ filterText WRITE setFilterText NOTIFY filterChanged)
    Q_PROPERTY(bool showExtensions READ showExtensions WRITE setShowExtensions NOTIFY displayOptionsChanged)
    Q_PROPERTY(QStringList extraColumns READ extraColumns WRITE setExtraColumns NOTIFY extraColumnsChanged)
    Q_PROPERTY(QVariantList activeColumns READ activeColumnsVariant NOTIFY extraColumnsChanged)
    Q_PROPERTY(QVariantList allDetailDefinitions READ allDetailDefinitions CONSTANT)

public:
    enum Roles {
        NameRole = Qt::UserRole + 1,
        DisplayNameRole,
        PathRole,
        ExtensionRole,
        TypeRole,
        IconKindRole,
        SizeRole,
        SizeTextRole,
        ModifiedMsRole,
        ModifiedTextRole,
        CreatedMsRole,
        PermissionsTextRole,
        PermissionsOctalRole,
        IsDirRole,
        IsSymlinkRole,
        IsHiddenRole,
        HasThumbnailRole,
        ThumbnailUrlRole,
        GroupLabelRole,
        SelectedRole,
        IsGroupHeaderRole,
        GroupCountRole,
        GroupCollapsedRole,
        TagsRole,
        DateTakenMsRole,
        DateTakenTextRole,
        MediaCreatedMsRole,
        MediaCreatedTextRole,
        YearRole,
        ArtistsRole,
        GenreRole,
        TitleRole,
        DimensionsRole,
        DurationSecRole,
        DurationTextRole,
        RatingRole,
        ColumnValuesRole
    };

    explicit FileListModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    void clearEntries();
    void appendEntries(const QVector<FileEntry> &batch);
    void finishBatchLoad();
    void applyMetadataBatch(const QVector<MediaMetadataUpdate> &updates);

    int totalCount() const { return m_filteredIndices.size(); }
    int selectedCount() const { return m_selectedPaths.size(); }
    qint64 selectedBytes() const;
    QString selectedBytesText() const;

    QString sortBy() const { return m_sortBy; }
    void setSortBy(const QString &sortBy);

    bool sortAscending() const { return m_sortAscending; }
    void setSortAscending(bool asc);

    QString groupBy() const { return m_groupBy; }
    void setGroupBy(const QString &groupBy);

    bool groupAscending() const { return m_groupAscending; }
    void setGroupAscending(bool asc);

    QString filterText() const { return m_filterText; }
    void setFilterText(const QString &text);

    bool showExtensions() const { return m_showExtensions; }
    void setShowExtensions(bool show);

    // Persisted serialized columns (compatible with old "tags,year" and new "name:272,modified:136,...")
    QStringList extraColumns() const;
    void setExtraColumns(const QStringList &serialized);

    QVariantList activeColumnsVariant() const;
    QVariantList allDetailDefinitions() const;

    Q_INVOKABLE bool hasExtraColumn(const QString &colKey) const;
    Q_INVOKABLE void toggleExtraColumn(const QString &colKey);
    Q_INVOKABLE void setColumnWidth(const QString &colKey, int width);
    Q_INVOKABLE int autoFitColumnWidth(const QString &colKey);
    Q_INVOKABLE void applyChooseDetails(const QVariantList &selectedColumns);
    Q_INVOKABLE QVariantList chooseDetailsItems() const;

    Q_INVOKABLE void toggleSort(const QString &column);
    Q_INVOKABLE void toggleGroupCollapsed(const QString &groupLabel);

    Q_INVOKABLE void selectOnly(int row);
    Q_INVOKABLE void toggleSelect(int row);
    Q_INVOKABLE void selectRange(int fromRow, int toRow);
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE void selectByPaths(const QStringList &paths);
    Q_INVOKABLE int restoreSelection(const QStringList &paths, const QString &focusedPath = QString());
    Q_INVOKABLE bool isPathSelected(const QString &path) const;
    Q_INVOKABLE QString pathAt(int row) const;
    Q_INVOKABLE QStringList selectedPaths() const;
    Q_INVOKABLE QVariantMap primarySelectedItem() const;
    Q_INVOKABLE QVariantMap itemAt(int row) const;
    Q_INVOKABLE int rowForPath(const QString &path) const;
    Q_INVOKABLE QVariantList groupedGridRows(int columns) const;

    // Keyboard navigation & type-ahead API
    Q_INVOKABLE int focusedRow() const { return m_focusedRow; }
    Q_INVOKABLE int firstSelectableRow() const;
    Q_INVOKABLE int lastSelectableRow() const;
    Q_INVOKABLE int moveSelection(int delta, bool extendRange);
    Q_INVOKABLE int moveGridVertical(int direction, int columns, bool extendRange);
    Q_INVOKABLE int jumpToEdge(bool toEnd, bool extendRange);
    Q_INVOKABLE int findRowByPrefix(const QString &prefix) const;

signals:
    void modelStatsChanged();
    void selectionChanged();
    void sortGroupChanged();
    void filterChanged();
    void displayOptionsChanged();
    void extraColumnsChanged();

private:
    struct DisplayRow {
        bool isGroupHeader = false;
        int entryIndex = -1;
        QString groupLabel;
        int groupCount = 0;
    };

    void ensureDefaultColumns();
    void ensureColumnVisible(const QString &key);
    void rebuildDisplayRows();
    void applySelectionSet(const QSet<QString> &nextSet);
    QString fieldDisplayText(const FileEntry &e, const QString &key) const;
    QString computeGroupLabel(const FileEntry &e) const;
    int groupRank(const FileEntry &e) const;
    bool compareEntries(int ia, int ib) const;
    QString formatEntryDisplayName(const FileEntry &e) const;
    QVariantMap entryToMap(const FileEntry &e) const;
    QVariantMap entryColumnValues(const FileEntry &e) const;
    static const QVector<ColumnSpec> &catalog();
    static const ColumnSpec *findSpec(const QString &key);
    static bool isMetadataField(const QString &key);

    QVector<FileEntry> m_entries;
    QHash<QString, int> m_pathToEntryIndex;
    QVector<int> m_filteredIndices;
    QVector<DisplayRow> m_rows;
    QSet<QString> m_selectedPaths;
    QSet<QString> m_collapsedGroups;
    int m_anchorRow = -1;
    int m_focusedRow = -1;

    QString m_sortBy = QStringLiteral("name");
    bool m_sortAscending = true;
    QString m_groupBy = QStringLiteral("none");
    bool m_groupAscending = true;
    QString m_filterText;
    bool m_showExtensions = true;
    QVector<ColumnSpec> m_activeColumns;
};

} // namespace winex
