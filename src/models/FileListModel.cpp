#include "models/FileListModel.h"
#include "core/NaturalSort.h"
#include "fs/DriveMonitor.h"

#include <QDateTime>
#include <QUrl>
#include <algorithm>

namespace winex {

namespace {

QString formatExplorerDate(qint64 ms) {
    if (ms <= 0) return QString();
    return QDateTime::fromMSecsSinceEpoch(ms).toString(QStringLiteral("dd/MM/yyyy HH:mm"));
}

QString formatGroupDay(qint64 ms) {
    if (ms <= 0) return QStringLiteral("Unspecified");
    return QDateTime::fromMSecsSinceEpoch(ms).toString(QStringLiteral("dd/MM/yyyy"));
}

QString thumbnailUrlForEntry(const FileEntry &e) {
    if (!e.hasThumbnail) return QString();
    const QString &thumbPath = e.customIconPath.isEmpty() ? e.path : e.customIconPath;
    const qint64 thumbMtime = e.customIconPath.isEmpty() ? e.modifiedMs : e.customIconMtimeMs;
    const QString b64 = QString::fromLatin1(
        thumbPath.toUtf8().toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
    return QStringLiteral("image://thumb/b64/%1?m=%2").arg(b64).arg(thumbMtime);
}

double extractLeadingNumber(const QString &s, bool *ok = nullptr) {
    QString num;
    bool seenDot = false;
    for (const QChar ch : s) {
        if (ch.isDigit()) num.append(ch);
        else if (ch == QLatin1Char('.') && !seenDot) { num.append(ch); seenDot = true; }
        else if (!num.isEmpty()) break;
    }
    if (num.isEmpty()) {
        if (ok) *ok = false;
        return 0.0;
    }
    return num.toDouble(ok);
}

} // namespace

const QVector<ColumnSpec> &FileListModel::catalog() {
    static const QVector<ColumnSpec> kCatalog = {
        {QStringLiteral("name"), QStringLiteral("Name"), 272, false},
        {QStringLiteral("modified"), QStringLiteral("Date modified"), 136, false},
        {QStringLiteral("type"), QStringLiteral("Type"), 130, false},
        {QStringLiteral("size"), QStringLiteral("Size"), 92, true},
        {QStringLiteral("track_number"), QStringLiteral("#"), 56, true},
        {QStringLiteral("album"), QStringLiteral("Album"), 150, false},
        {QStringLiteral("album_artist"), QStringLiteral("Album artist"), 140, false},
        {QStringLiteral("audio_sample_rate"), QStringLiteral("Audio sample rate"), 120, false},
        {QStringLiteral("bit_rate"), QStringLiteral("Bit rate"), 96, true},
        {QStringLiteral("camera_maker"), QStringLiteral("Camera maker"), 120, false},
        {QStringLiteral("camera_model"), QStringLiteral("Camera model"), 130, false},
        {QStringLiteral("channels"), QStringLiteral("Channels"), 90, false},
        {QStringLiteral("comments"), QStringLiteral("Comments"), 180, false},
        {QStringLiteral("artists"), QStringLiteral("Contributing artists"), 145, false},
        {QStringLiteral("data_rate"), QStringLiteral("Data rate"), 96, true},
        {QStringLiteral("accessed"), QStringLiteral("Date accessed"), 136, false},
        {QStringLiteral("created"), QStringLiteral("Date created"), 136, false},
        {QStringLiteral("date_taken"), QStringLiteral("Date taken"), 136, false},
        {QStringLiteral("dimensions"), QStringLiteral("Dimensions"), 110, false},
        {QStringLiteral("directors"), QStringLiteral("Directors"), 130, false},
        {QStringLiteral("encoded_by"), QStringLiteral("Encoded by"), 130, false},
        {QStringLiteral("extension"), QStringLiteral("File extension"), 96, false},
        {QStringLiteral("frame_height"), QStringLiteral("Frame height"), 96, true},
        {QStringLiteral("frame_rate"), QStringLiteral("Frame rate"), 100, true},
        {QStringLiteral("frame_width"), QStringLiteral("Frame width"), 96, true},
        {QStringLiteral("genre"), QStringLiteral("Genre"), 110, false},
        {QStringLiteral("length"), QStringLiteral("Length"), 82, true},
        {QStringLiteral("media_created"), QStringLiteral("Media created"), 136, false},
        {QStringLiteral("owner"), QStringLiteral("Owner"), 100, false},
        {QStringLiteral("permissions"), QStringLiteral("Permissions"), 104, false},
        {QStringLiteral("producers"), QStringLiteral("Producers"), 130, false},
        {QStringLiteral("publisher"), QStringLiteral("Publisher"), 130, false},
        {QStringLiteral("rating"), QStringLiteral("Rating"), 88, false},
        {QStringLiteral("subtitle"), QStringLiteral("Subtitle"), 140, false},
        {QStringLiteral("tags"), QStringLiteral("Tags"), 120, false},
        {QStringLiteral("title"), QStringLiteral("Title"), 160, false},
        {QStringLiteral("total_bitrate"), QStringLiteral("Total bitrate"), 104, true},
        {QStringLiteral("year"), QStringLiteral("Year"), 76, false},
    };
    return kCatalog;
}

const ColumnSpec *FileListModel::findSpec(const QString &key) {
    for (const ColumnSpec &c : catalog()) {
        if (c.key == key) return &c;
    }
    return nullptr;
}

bool FileListModel::isMetadataField(const QString &key) {
    return key != QStringLiteral("name") &&
           key != QStringLiteral("modified") &&
           key != QStringLiteral("type") &&
           key != QStringLiteral("size") &&
           key != QStringLiteral("created") &&
           key != QStringLiteral("accessed") &&
           key != QStringLiteral("owner") &&
           key != QStringLiteral("permissions") &&
           key != QStringLiteral("extension") &&
           key != QStringLiteral("none");
}

FileListModel::FileListModel(QObject *parent)
    : QAbstractListModel(parent) {
    ensureDefaultColumns();
}

void FileListModel::ensureDefaultColumns() {
    if (!m_activeColumns.isEmpty()) return;
    for (const QString &k : {QStringLiteral("name"), QStringLiteral("modified"), QStringLiteral("type"), QStringLiteral("size")}) {
        if (const ColumnSpec *sp = findSpec(k)) {
            m_activeColumns.append(*sp);
        }
    }
}

void FileListModel::ensureColumnVisible(const QString &key) {
    if (key.isEmpty() || key == QStringLiteral("none")) return;
    for (const ColumnSpec &c : m_activeColumns) {
        if (c.key == key) return;
    }
    if (const ColumnSpec *sp = findSpec(key)) {
        m_activeColumns.append(*sp);
        emit extraColumnsChanged();
    }
}

int FileListModel::rowCount(const QModelIndex &parent) const {
    if (parent.isValid()) return 0;
    return m_rows.size();
}

QHash<int, QByteArray> FileListModel::roleNames() const {
    return {
        {NameRole, "name"},
        {DisplayNameRole, "displayName"},
        {PathRole, "path"},
        {ExtensionRole, "extension"},
        {TypeRole, "typeDescription"},
        {IconKindRole, "iconKind"},
        {SizeRole, "size"},
        {SizeTextRole, "sizeText"},
        {ModifiedMsRole, "modifiedMs"},
        {ModifiedTextRole, "modifiedText"},
        {CreatedMsRole, "createdMs"},
        {PermissionsTextRole, "permissionsText"},
        {PermissionsOctalRole, "permissionsOctal"},
        {IsDirRole, "isDir"},
        {IsSymlinkRole, "isSymlink"},
        {IsHiddenRole, "isHidden"},
        {HasThumbnailRole, "hasThumbnail"},
        {ThumbnailUrlRole, "thumbnailUrl"},
        {GroupLabelRole, "groupLabel"},
        {SelectedRole, "selected"},
        {IsGroupHeaderRole, "isGroupHeader"},
        {GroupCountRole, "groupCount"},
        {GroupCollapsedRole, "groupCollapsed"},
        {TagsRole, "tags"},
        {DateTakenMsRole, "dateTakenMs"},
        {DateTakenTextRole, "dateTakenText"},
        {MediaCreatedMsRole, "mediaCreatedMs"},
        {MediaCreatedTextRole, "mediaCreatedText"},
        {YearRole, "year"},
        {ArtistsRole, "artists"},
        {GenreRole, "genre"},
        {TitleRole, "title"},
        {DimensionsRole, "dimensions"},
        {DurationSecRole, "durationSec"},
        {DurationTextRole, "durationText"},
        {RatingRole, "rating"},
        {ColumnValuesRole, "columnValues"},
    };
}

QString FileListModel::fieldDisplayText(const FileEntry &e, const QString &key) const {
    if (key == QStringLiteral("name")) return formatEntryDisplayName(e);
    if (key == QStringLiteral("modified")) return formatExplorerDate(e.modifiedMs);
    if (key == QStringLiteral("created")) return formatExplorerDate(e.createdMs);
    if (key == QStringLiteral("accessed")) return formatExplorerDate(e.accessedMs);
    if (key == QStringLiteral("type")) return e.typeDescription;
    if (key == QStringLiteral("size")) return e.isDir ? QString() : DriveMonitor::formatBytes(e.size);
    if (key == QStringLiteral("extension")) return e.extension.isEmpty() ? QString() : (QLatin1Char('.') + e.extension);
    if (key == QStringLiteral("owner")) return e.owner;
    if (key == QStringLiteral("permissions")) return e.permissionsText;
    if (key == QStringLiteral("tags")) return e.tags;
    if (key == QStringLiteral("date_taken")) return formatExplorerDate(e.dateTakenMs);
    if (key == QStringLiteral("media_created")) return formatExplorerDate(e.mediaCreatedMs);
    if (key == QStringLiteral("year")) return e.year;
    if (key == QStringLiteral("artists")) return e.artists;
    if (key == QStringLiteral("genre")) return e.genre;
    if (key == QStringLiteral("title")) return e.title;
    if (key == QStringLiteral("dimensions")) return e.dimensions;
    if (key == QStringLiteral("length")) return e.durationText;
    if (key == QStringLiteral("rating")) return e.rating > 0 ? QString(e.rating, QLatin1Char('*')) : QString();
    return e.extraMeta.value(key).toString();
}

QVariantMap FileListModel::entryColumnValues(const FileEntry &e) const {
    QVariantMap out;
    for (const ColumnSpec &c : m_activeColumns) {
        out.insert(c.key, fieldDisplayText(e, c.key));
    }
    return out;
}

QVariant FileListModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size()) {
        return {};
    }

    const DisplayRow &row = m_rows.at(index.row());
    if (row.isGroupHeader) {
        switch (role) {
        case IsGroupHeaderRole: return true;
        case GroupLabelRole: return row.groupLabel;
        case GroupCountRole: return row.groupCount;
        case GroupCollapsedRole: return m_collapsedGroups.contains(row.groupLabel);
        case NameRole:
        case DisplayNameRole:
            return row.groupLabel;
        case ColumnValuesRole:
            return QVariantMap{};
        default:
            return {};
        }
    }

    const FileEntry &e = m_entries.at(row.entryIndex);
    switch (role) {
    case NameRole: return e.name;
    case DisplayNameRole: return formatEntryDisplayName(e);
    case PathRole: return e.path;
    case ExtensionRole: return e.extension;
    case TypeRole: return e.typeDescription;
    case IconKindRole: return e.iconKind;
    case SizeRole: return e.size;
    case SizeTextRole: return e.isDir ? QString() : DriveMonitor::formatBytes(e.size);
    case ModifiedMsRole: return e.modifiedMs;
    case ModifiedTextRole: return formatExplorerDate(e.modifiedMs);
    case CreatedMsRole: return e.createdMs;
    case PermissionsTextRole: return e.permissionsText;
    case PermissionsOctalRole: return e.permissionsOctal;
    case IsDirRole: return e.isDir;
    case IsSymlinkRole: return e.isSymlink;
    case IsHiddenRole: return e.isHidden;
    case HasThumbnailRole: return e.hasThumbnail;
    case ThumbnailUrlRole:
        return thumbnailUrlForEntry(e);
    case GroupLabelRole: return row.groupLabel;
    case SelectedRole: return m_selectedPaths.contains(e.path);
    case IsGroupHeaderRole: return false;
    case GroupCountRole: return 0;
    case GroupCollapsedRole: return false;
    case TagsRole: return e.tags;
    case DateTakenMsRole: return e.dateTakenMs;
    case DateTakenTextRole: return formatExplorerDate(e.dateTakenMs);
    case MediaCreatedMsRole: return e.mediaCreatedMs;
    case MediaCreatedTextRole: return formatExplorerDate(e.mediaCreatedMs);
    case YearRole: return e.year;
    case ArtistsRole: return e.artists;
    case GenreRole: return e.genre;
    case TitleRole: return e.title;
    case DimensionsRole: return e.dimensions;
    case DurationSecRole: return e.durationSec;
    case DurationTextRole: return e.durationText;
    case RatingRole: return e.rating;
    case ColumnValuesRole: return entryColumnValues(e);
    default: return {};
    }
}

void FileListModel::clearEntries() {
    beginResetModel();
    m_entries.clear();
    m_pathToEntryIndex.clear();
    m_filteredIndices.clear();
    m_rows.clear();
    m_selectedPaths.clear();
    m_collapsedGroups.clear();
    m_anchorRow = -1;
    m_focusedRow = -1;
    endResetModel();
    emit modelStatsChanged();
    emit selectionChanged();
}

void FileListModel::appendEntries(const QVector<FileEntry> &batch) {
    if (batch.isEmpty()) return;
    m_entries.reserve(m_entries.size() + batch.size());
    for (const FileEntry &e : batch) {
        const int idx = m_entries.size();
        m_entries.append(e);
        m_pathToEntryIndex.insert(e.path, idx);
    }
    rebuildDisplayRows();
}

void FileListModel::finishBatchLoad() {
    rebuildDisplayRows();
}

void FileListModel::applyMetadataBatch(const QVector<MediaMetadataUpdate> &updates) {
    if (updates.isEmpty()) return;
    bool anyUpdated = false;
    for (const MediaMetadataUpdate &u : updates) {
        const auto it = m_pathToEntryIndex.constFind(u.path);
        if (it == m_pathToEntryIndex.cend()) continue;
        FileEntry &e = m_entries[*it];
        e.tags = u.tags;
        e.dateTakenMs = u.dateTakenMs;
        e.mediaCreatedMs = u.mediaCreatedMs;
        e.year = u.year;
        e.artists = u.artists;
        e.genre = u.genre;
        e.title = u.title;
        e.dimensions = u.dimensions;
        e.durationText = u.durationText;
        e.durationSec = u.durationSec;
        e.rating = u.rating;
        e.extraMeta = u.extraMeta;
        anyUpdated = true;
    }
    if (!anyUpdated) return;

    if (isMetadataField(m_sortBy) || isMetadataField(m_groupBy)) {
        rebuildDisplayRows();
    } else if (!m_rows.isEmpty()) {
        emit dataChanged(index(0), index(m_rows.size() - 1), {
            TagsRole, DateTakenMsRole, DateTakenTextRole, MediaCreatedMsRole, MediaCreatedTextRole,
            YearRole, ArtistsRole, GenreRole, TitleRole, DimensionsRole, DurationSecRole,
            DurationTextRole, RatingRole, ColumnValuesRole
        });
    }
}

QString FileListModel::formatEntryDisplayName(const FileEntry &e) const {
    if (e.isDir || m_showExtensions || e.extension.isEmpty()) {
        return e.name;
    }
    const int dot = e.name.lastIndexOf(QLatin1Char('.'));
    if (dot > 0) {
        return e.name.left(dot);
    }
    return e.name;
}

QString FileListModel::computeGroupLabel(const FileEntry &e) const {
    if (m_groupBy == QStringLiteral("none")) return QString();

    if (m_groupBy == QStringLiteral("name")) {
        if (e.name.isEmpty()) return QStringLiteral("Other");
        const QChar ch = e.name.at(0).toUpper();
        if (ch.isDigit()) return QStringLiteral("0-9");
        if (ch >= QLatin1Char('A') && ch <= QLatin1Char('H')) return QStringLiteral("A - H");
        if (ch >= QLatin1Char('I') && ch <= QLatin1Char('P')) return QStringLiteral("I - P");
        if (ch >= QLatin1Char('Q') && ch <= QLatin1Char('Z')) return QStringLiteral("Q - Z");
        return QStringLiteral("Other");
    }

    if (m_groupBy == QStringLiteral("modified") || m_groupBy == QStringLiteral("created") || m_groupBy == QStringLiteral("accessed")) {
        const qint64 ms = (m_groupBy == QStringLiteral("created")) ? e.createdMs
                        : (m_groupBy == QStringLiteral("accessed") ? e.accessedMs : e.modifiedMs);
        if (ms <= 0) return QStringLiteral("Unspecified");
        const QDate today = QDate::currentDate();
        const QDate d = QDateTime::fromMSecsSinceEpoch(ms).date();
        const qint64 days = d.daysTo(today);
        if (days <= 0) return QStringLiteral("Today");
        if (days == 1) return QStringLiteral("Yesterday");
        if (days <= 7) return QStringLiteral("Earlier this week");
        if (days <= 30) return QStringLiteral("Earlier this month");
        if (d.year() == today.year()) return QStringLiteral("Earlier this year");
        return QStringLiteral("A long time ago");
    }

    if (m_groupBy == QStringLiteral("size")) {
        if (e.isDir) return QStringLiteral("Folders");
        if (e.size == 0) return QStringLiteral("Empty (0 KB)");
        if (e.size < 16 * 1024) return QStringLiteral("Tiny (0 - 16 KB)");
        if (e.size < 1024 * 1024) return QStringLiteral("Small (16 KB - 1 MB)");
        if (e.size < 128 * 1024 * 1024) return QStringLiteral("Medium (1 - 128 MB)");
        if (e.size < 1024LL * 1024 * 1024) return QStringLiteral("Large (128 MB - 1 GB)");
        return QStringLiteral("Huge (> 1 GB)");
    }

    if (m_groupBy == QStringLiteral("date_taken")) {
        return formatGroupDay(e.dateTakenMs);
    }
    if (m_groupBy == QStringLiteral("media_created")) {
        return formatGroupDay(e.mediaCreatedMs);
    }

    // Generic grouping for ALL remaining 38 Windows Explorer properties!
    const QString v = fieldDisplayText(e, m_groupBy).trimmed();
    return v.isEmpty() ? QStringLiteral("Unspecified") : v;
}

int FileListModel::groupRank(const FileEntry &e) const {
    if (m_groupBy == QStringLiteral("modified") || m_groupBy == QStringLiteral("created") || m_groupBy == QStringLiteral("accessed")) {
        const qint64 ms = (m_groupBy == QStringLiteral("created")) ? e.createdMs
                        : (m_groupBy == QStringLiteral("accessed") ? e.accessedMs : e.modifiedMs);
        if (ms <= 0) return 6;
        const QDate today = QDate::currentDate();
        const QDate d = QDateTime::fromMSecsSinceEpoch(ms).date();
        const qint64 days = d.daysTo(today);
        if (days <= 0) return 0;
        if (days == 1) return 1;
        if (days <= 7) return 2;
        if (days <= 30) return 3;
        if (d.year() == today.year()) return 4;
        return 5;
    }
    if (m_groupBy == QStringLiteral("size")) {
        if (e.isDir) return 0;
        if (e.size == 0) return 1;
        if (e.size < 16 * 1024) return 2;
        if (e.size < 1024 * 1024) return 3;
        if (e.size < 128 * 1024 * 1024) return 4;
        if (e.size < 1024LL * 1024 * 1024) return 5;
        return 6;
    }
    if (m_groupBy == QStringLiteral("type")) {
        return e.isDir ? 0 : 1;
    }
    if (m_groupBy == QStringLiteral("name")) {
        return (computeGroupLabel(e) == QStringLiteral("Other")) ? 1 : 0;
    }
    return (computeGroupLabel(e) == QStringLiteral("Unspecified")) ? 1 : 0;
}

bool FileListModel::compareEntries(int ia, int ib) const {
    const FileEntry &a = m_entries.at(ia);
    const FileEntry &b = m_entries.at(ib);

    if (m_groupBy == QStringLiteral("none")) {
        if (a.isDir != b.isDir) {
            return a.isDir;
        }
    } else {
        const QString ga = computeGroupLabel(a);
        const QString gb = computeGroupLabel(b);
        if (ga != gb) {
            const bool aUnspec = (ga == QStringLiteral("Unspecified"));
            const bool bUnspec = (gb == QStringLiteral("Unspecified"));
            if (aUnspec != bUnspec) {
                return !aUnspec;
            }
            const int ra = groupRank(a);
            const int rb = groupRank(b);
            if (ra != rb) {
                if (m_groupBy == QStringLiteral("modified") || m_groupBy == QStringLiteral("created") ||
                    m_groupBy == QStringLiteral("accessed") || m_groupBy == QStringLiteral("size")) {
                    return m_groupAscending ? (ra < rb) : (ra > rb);
                }
                return ra < rb;
            }
            if (m_groupBy == QStringLiteral("date_taken") || m_groupBy == QStringLiteral("media_created")) {
                const qint64 ma = (m_groupBy == QStringLiteral("date_taken")) ? a.dateTakenMs : a.mediaCreatedMs;
                const qint64 mb = (m_groupBy == QStringLiteral("date_taken")) ? b.dateTakenMs : b.mediaCreatedMs;
                const QDate da = QDateTime::fromMSecsSinceEpoch(ma).date();
                const QDate db = QDateTime::fromMSecsSinceEpoch(mb).date();
                if (da != db) {
                    return m_groupAscending ? (da < db) : (da > db);
                }
            }
            const int cmp = naturalCompare(ga, gb);
            return m_groupAscending ? (cmp < 0) : (cmp > 0);
        }
    }

    int cmp = 0;
    if (m_sortBy == QStringLiteral("modified")) {
        if (a.modifiedMs != b.modifiedMs) cmp = (a.modifiedMs < b.modifiedMs) ? -1 : 1;
    } else if (m_sortBy == QStringLiteral("created")) {
        if (a.createdMs != b.createdMs) cmp = (a.createdMs < b.createdMs) ? -1 : 1;
    } else if (m_sortBy == QStringLiteral("accessed")) {
        if (a.accessedMs != b.accessedMs) cmp = (a.accessedMs < b.accessedMs) ? -1 : 1;
    } else if (m_sortBy == QStringLiteral("size")) {
        if (a.size != b.size) cmp = (a.size < b.size) ? -1 : 1;
    } else if (m_sortBy == QStringLiteral("date_taken")) {
        if ((a.dateTakenMs > 0) != (b.dateTakenMs > 0)) return a.dateTakenMs > 0;
        if (a.dateTakenMs != b.dateTakenMs) cmp = (a.dateTakenMs < b.dateTakenMs) ? -1 : 1;
    } else if (m_sortBy == QStringLiteral("media_created")) {
        if ((a.mediaCreatedMs > 0) != (b.mediaCreatedMs > 0)) return a.mediaCreatedMs > 0;
        if (a.mediaCreatedMs != b.mediaCreatedMs) cmp = (a.mediaCreatedMs < b.mediaCreatedMs) ? -1 : 1;
    } else if (m_sortBy == QStringLiteral("length")) {
        const double da = std::isnan(a.durationSec) ? 0.0 : a.durationSec;
        const double db = std::isnan(b.durationSec) ? 0.0 : b.durationSec;
        if ((da > 0.0) != (db > 0.0)) return da > 0.0;
        if (da != db) cmp = (da < db) ? -1 : 1;
    } else if (m_sortBy == QStringLiteral("rating")) {
        if (a.rating != b.rating) cmp = (a.rating < b.rating) ? -1 : 1;
    } else if (m_sortBy == QStringLiteral("track_number") ||
               m_sortBy == QStringLiteral("frame_width") ||
               m_sortBy == QStringLiteral("frame_height") ||
               m_sortBy == QStringLiteral("frame_rate") ||
               m_sortBy == QStringLiteral("bit_rate") ||
               m_sortBy == QStringLiteral("data_rate") ||
               m_sortBy == QStringLiteral("total_bitrate") ||
               m_sortBy == QStringLiteral("audio_sample_rate")) {
        const QString sa = fieldDisplayText(a, m_sortBy);
        const QString sb = fieldDisplayText(b, m_sortBy);
        if (sa.isEmpty() != sb.isEmpty()) return !sa.isEmpty();
        bool oka = false, okb = false;
        const double na = extractLeadingNumber(sa, &oka);
        const double nb = extractLeadingNumber(sb, &okb);
        oka = oka && !std::isnan(na);
        okb = okb && !std::isnan(nb);
        if (oka != okb) return oka;
        if (oka && okb && na != nb) cmp = (na < nb) ? -1 : 1;
        else cmp = naturalCompare(sa, sb);
    } else if (m_sortBy != QStringLiteral("name")) {
        const QString sa = fieldDisplayText(a, m_sortBy);
        const QString sb = fieldDisplayText(b, m_sortBy);
        if (sa.isEmpty() != sb.isEmpty()) return !sa.isEmpty();
        cmp = naturalCompare(sa, sb);
    }

    if (cmp == 0) {
        cmp = naturalCompare(a.name, b.name);
    }
    return m_sortAscending ? (cmp < 0) : (cmp > 0);
}

void FileListModel::rebuildDisplayRows() {
    QString prevFocusedPath;
    if (m_focusedRow >= 0 && m_focusedRow < m_rows.size() && !m_rows.at(m_focusedRow).isGroupHeader) {
        const int ei = m_rows.at(m_focusedRow).entryIndex;
        if (ei >= 0 && ei < m_entries.size()) {
            prevFocusedPath = m_entries.at(ei).path;
        }
    }

    beginResetModel();

    m_filteredIndices.clear();
    m_filteredIndices.reserve(m_entries.size());
    const QString flt = m_filterText.trimmed().toLower();
    for (int i = 0; i < m_entries.size(); ++i) {
        if (flt.isEmpty() || m_entries.at(i).name.toLower().contains(flt)) {
            m_filteredIndices.append(i);
        }
    }

    std::stable_sort(m_filteredIndices.begin(), m_filteredIndices.end(),
                     [this](int ia, int ib) { return compareEntries(ia, ib); });

    m_rows.clear();
    if (m_groupBy == QStringLiteral("none")) {
        m_rows.reserve(m_filteredIndices.size());
        for (int idx : m_filteredIndices) {
            DisplayRow r;
            r.isGroupHeader = false;
            r.entryIndex = idx;
            m_rows.append(r);
        }
    } else {
        int i = 0;
        const int n = m_filteredIndices.size();
        while (i < n) {
            const QString label = computeGroupLabel(m_entries.at(m_filteredIndices.at(i)));
            int j = i + 1;
            while (j < n && computeGroupLabel(m_entries.at(m_filteredIndices.at(j))) == label) {
                ++j;
            }
            DisplayRow hdr;
            hdr.isGroupHeader = true;
            hdr.groupLabel = label;
            hdr.groupCount = j - i;
            m_rows.append(hdr);

            if (!m_collapsedGroups.contains(label)) {
                for (int k = i; k < j; ++k) {
                    DisplayRow item;
                    item.isGroupHeader = false;
                    item.entryIndex = m_filteredIndices.at(k);
                    item.groupLabel = label;
                    m_rows.append(item);
                }
            }
            i = j;
        }
    }

    QSet<QString> livePaths;
    livePaths.reserve(m_rows.size());
    for (const DisplayRow &r : m_rows) {
        if (!r.isGroupHeader && r.entryIndex >= 0 && r.entryIndex < m_entries.size()) {
            livePaths.insert(m_entries.at(r.entryIndex).path);
        }
    }
    m_selectedPaths.intersect(livePaths);

    if (!prevFocusedPath.isEmpty()) {
        const int newRow = rowForPath(prevFocusedPath);
        m_focusedRow = newRow;
        m_anchorRow = newRow;
    } else if (m_focusedRow >= m_rows.size()) {
        m_focusedRow = -1;
        m_anchorRow = -1;
    }

    endResetModel();
    emit modelStatsChanged();
    emit selectionChanged();
}

void FileListModel::setSortBy(const QString &sortBy) {
    if (m_sortBy == sortBy) return;
    m_sortBy = sortBy;
    ensureColumnVisible(sortBy);
    rebuildDisplayRows();
    emit sortGroupChanged();
}

void FileListModel::setSortAscending(bool asc) {
    if (m_sortAscending == asc) return;
    m_sortAscending = asc;
    rebuildDisplayRows();
    emit sortGroupChanged();
}

void FileListModel::setGroupBy(const QString &groupBy) {
    if (m_groupBy == groupBy) return;
    m_groupBy = groupBy;
    m_collapsedGroups.clear();
    ensureColumnVisible(groupBy);
    rebuildDisplayRows();
    emit sortGroupChanged();
}

void FileListModel::setGroupAscending(bool asc) {
    if (m_groupAscending == asc) return;
    m_groupAscending = asc;
    rebuildDisplayRows();
    emit sortGroupChanged();
}

void FileListModel::setFilterText(const QString &text) {
    if (m_filterText == text) return;
    m_filterText = text;
    rebuildDisplayRows();
    emit filterChanged();
}

void FileListModel::setShowExtensions(bool show) {
    if (m_showExtensions == show) return;
    m_showExtensions = show;
    if (!m_rows.isEmpty()) {
        emit dataChanged(index(0), index(m_rows.size() - 1), {DisplayNameRole, ColumnValuesRole});
    }
    emit displayOptionsChanged();
}

QStringList FileListModel::extraColumns() const {
    QStringList out;
    out.reserve(m_activeColumns.size());
    for (const ColumnSpec &c : m_activeColumns) {
        out.append(QStringLiteral("%1:%2").arg(c.key).arg(c.width));
    }
    return out;
}

void FileListModel::setExtraColumns(const QStringList &serialized) {
    QVector<ColumnSpec> next;
    bool hasExplicitBase = false;
    for (const QString &tok : serialized) {
        const QStringList parts = tok.split(QLatin1Char(':'));
        const QString key = parts.first().trimmed();
        if (key == QStringLiteral("name")) hasExplicitBase = true;
    }

    if (!hasExplicitBase) {
        // Legacy format ("tags,date_taken") -> keep default base columns first, then append extras
        for (const QString &k : {QStringLiteral("name"), QStringLiteral("modified"), QStringLiteral("type"), QStringLiteral("size")}) {
            if (const ColumnSpec *sp = findSpec(k)) next.append(*sp);
        }
    }

    QSet<QString> seen;
    for (const ColumnSpec &c : next) seen.insert(c.key);

    for (const QString &tok : serialized) {
        const QStringList parts = tok.split(QLatin1Char(':'));
        const QString key = parts.first().trimmed();
        if (key.isEmpty() || seen.contains(key)) continue;
        if (const ColumnSpec *sp = findSpec(key)) {
            ColumnSpec c = *sp;
            if (parts.size() >= 2) {
                const int w = parts.at(1).toInt();
                if (w >= 40 && w <= 900) c.width = w;
            }
            next.append(c);
            seen.insert(key);
        }
    }

    if (next.isEmpty()) {
        m_activeColumns.clear();
        ensureDefaultColumns();
    } else {
        m_activeColumns = std::move(next);
    }

    emit extraColumnsChanged();
    if (!m_rows.isEmpty()) {
        emit dataChanged(index(0), index(m_rows.size() - 1), {ColumnValuesRole});
    }
    emit sortGroupChanged();
}

QVariantList FileListModel::activeColumnsVariant() const {
    QVariantList out;
    out.reserve(m_activeColumns.size());
    for (const ColumnSpec &c : m_activeColumns) {
        out.append(QVariantMap{
            {QStringLiteral("key"), c.key},
            {QStringLiteral("label"), c.label},
            {QStringLiteral("width"), c.width},
            {QStringLiteral("rightAlign"), c.rightAlign},
        });
    }
    return out;
}

QVariantList FileListModel::allDetailDefinitions() const {
    QVariantList out;
    out.reserve(catalog().size());
    for (const ColumnSpec &c : catalog()) {
        out.append(QVariantMap{
            {QStringLiteral("key"), c.key},
            {QStringLiteral("label"), c.label},
            {QStringLiteral("width"), c.width},
            {QStringLiteral("rightAlign"), c.rightAlign},
        });
    }
    return out;
}

QVariantList FileListModel::chooseDetailsItems() const {
    // Windows Explorer Choose Details ordering: checked columns first (in active order), then unchecked alphabetically
    QVariantList out;
    QSet<QString> activeSet;
    for (const ColumnSpec &c : m_activeColumns) {
        activeSet.insert(c.key);
        out.append(QVariantMap{
            {QStringLiteral("key"), c.key},
            {QStringLiteral("label"), c.label},
            {QStringLiteral("width"), c.width},
            {QStringLiteral("checked"), true},
            {QStringLiteral("locked"), c.key == QStringLiteral("name")},
        });
    }
    QVector<ColumnSpec> unchecked;
    for (const ColumnSpec &c : catalog()) {
        if (!activeSet.contains(c.key)) unchecked.append(c);
    }
    std::sort(unchecked.begin(), unchecked.end(), [](const ColumnSpec &a, const ColumnSpec &b) {
        return a.label.compare(b.label, Qt::CaseInsensitive) < 0;
    });
    for (const ColumnSpec &c : unchecked) {
        out.append(QVariantMap{
            {QStringLiteral("key"), c.key},
            {QStringLiteral("label"), c.label},
            {QStringLiteral("width"), c.width},
            {QStringLiteral("checked"), false},
            {QStringLiteral("locked"), false},
        });
    }
    return out;
}

void FileListModel::applyChooseDetails(const QVariantList &selectedColumns) {
    QVector<ColumnSpec> next;
    QSet<QString> seen;

    for (const QVariant &v : selectedColumns) {
        const QVariantMap m = v.toMap();
        if (!m.value(QStringLiteral("checked"), true).toBool()) continue;
        const QString key = m.value(QStringLiteral("key")).toString();
        if (key.isEmpty() || seen.contains(key)) continue;
        if (const ColumnSpec *sp = findSpec(key)) {
            ColumnSpec c = *sp;
            const int w = m.value(QStringLiteral("width")).toInt();
            if (w >= 40 && w <= 900) c.width = w;
            next.append(c);
            seen.insert(key);
        }
    }

    if (!seen.contains(QStringLiteral("name"))) {
        if (const ColumnSpec *sp = findSpec(QStringLiteral("name"))) {
            next.prepend(*sp);
        }
    }

    m_activeColumns = std::move(next);
    emit extraColumnsChanged();
    if (!m_rows.isEmpty()) {
        emit dataChanged(index(0), index(m_rows.size() - 1), {ColumnValuesRole});
    }
    emit sortGroupChanged();
}

bool FileListModel::hasExtraColumn(const QString &colKey) const {
    for (const ColumnSpec &c : m_activeColumns) {
        if (c.key == colKey) return true;
    }
    return false;
}

void FileListModel::toggleExtraColumn(const QString &colKey) {
    if (colKey == QStringLiteral("name")) return; // Name column is always required
    for (int i = 0; i < m_activeColumns.size(); ++i) {
        if (m_activeColumns.at(i).key == colKey) {
            m_activeColumns.removeAt(i);
            emit extraColumnsChanged();
            if (!m_rows.isEmpty()) emit dataChanged(index(0), index(m_rows.size() - 1), {ColumnValuesRole});
            emit sortGroupChanged();
            return;
        }
    }
    if (const ColumnSpec *sp = findSpec(colKey)) {
        m_activeColumns.append(*sp);
        emit extraColumnsChanged();
        if (!m_rows.isEmpty()) emit dataChanged(index(0), index(m_rows.size() - 1), {ColumnValuesRole});
        emit sortGroupChanged();
    }
}

void FileListModel::setColumnWidth(const QString &colKey, int width) {
    const int clamped = qBound(48, width, 760);
    for (ColumnSpec &c : m_activeColumns) {
        if (c.key == colKey) {
            if (c.width == clamped) return;
            c.width = clamped;
            emit extraColumnsChanged();
            emit sortGroupChanged();
            return;
        }
    }
}

int FileListModel::autoFitColumnWidth(const QString &colKey) {
    const ColumnSpec *sp = findSpec(colKey);
    int maxChars = sp ? sp->label.size() : 6;
    const int sampleLimit = qMin(m_entries.size(), 400);
    for (int i = 0; i < sampleLimit; ++i) {
        const QString txt = fieldDisplayText(m_entries.at(i), colKey);
        maxChars = qMax(maxChars, static_cast<int>(txt.size()));
    }
    const int extraPad = (colKey == QStringLiteral("name")) ? 56 : 32;
    const int computed = qBound(64, maxChars * 8 + extraPad, 520);
    setColumnWidth(colKey, computed);
    return computed;
}

void FileListModel::toggleSort(const QString &column) {
    if (m_sortBy == column) {
        setSortAscending(!m_sortAscending);
    } else {
        m_sortBy = column;
        m_sortAscending = (column != QStringLiteral("modified") && column != QStringLiteral("size"));
        rebuildDisplayRows();
        emit sortGroupChanged();
    }
}

void FileListModel::toggleGroupCollapsed(const QString &groupLabel) {
    if (m_collapsedGroups.contains(groupLabel)) {
        m_collapsedGroups.remove(groupLabel);
    } else {
        m_collapsedGroups.insert(groupLabel);
    }
    rebuildDisplayRows();
}

void FileListModel::applySelectionSet(const QSet<QString> &nextSet) {
    if (nextSet == m_selectedPaths) return;

    int minRow = -1;
    int maxRow = -1;
    for (int i = 0; i < m_rows.size(); ++i) {
        if (m_rows.at(i).isGroupHeader) continue;
        const QString &p = m_entries.at(m_rows.at(i).entryIndex).path;
        if (m_selectedPaths.contains(p) != nextSet.contains(p)) {
            if (minRow < 0) minRow = i;
            maxRow = i;
        }
    }

    m_selectedPaths = nextSet;
    if (minRow >= 0 && maxRow >= minRow) {
        emit dataChanged(index(minRow), index(maxRow), {SelectedRole});
    }
    emit selectionChanged();
}

void FileListModel::selectOnly(int row) {
    if (row < 0 || row >= m_rows.size() || m_rows.at(row).isGroupHeader) return;
    m_anchorRow = row;
    m_focusedRow = row;
    QSet<QString> next;
    next.insert(m_entries.at(m_rows.at(row).entryIndex).path);
    applySelectionSet(next);
}

void FileListModel::toggleSelect(int row) {
    if (row < 0 || row >= m_rows.size() || m_rows.at(row).isGroupHeader) return;
    const QString p = m_entries.at(m_rows.at(row).entryIndex).path;
    if (m_selectedPaths.contains(p)) {
        m_selectedPaths.remove(p);
    } else {
        m_selectedPaths.insert(p);
    }
    m_anchorRow = row;
    m_focusedRow = row;
    emit dataChanged(index(row), index(row), {SelectedRole});
    emit selectionChanged();
}

void FileListModel::selectRange(int fromRow, int toRow) {
    if (m_rows.isEmpty()) return;
    const int anchor = (fromRow >= 0) ? fromRow : (m_anchorRow >= 0 ? m_anchorRow : 0);
    const int lo = qBound(0, qMin(anchor, toRow), m_rows.size() - 1);
    const int hi = qBound(0, qMax(anchor, toRow), m_rows.size() - 1);
    QSet<QString> next;
    next.reserve(hi - lo + 1);
    for (int r = lo; r <= hi; ++r) {
        if (!m_rows.at(r).isGroupHeader) {
            next.insert(m_entries.at(m_rows.at(r).entryIndex).path);
        }
    }
    m_focusedRow = qBound(0, toRow, m_rows.size() - 1);
    applySelectionSet(next);
}

int FileListModel::firstSelectableRow() const {
    for (int i = 0; i < m_rows.size(); ++i) {
        if (!m_rows.at(i).isGroupHeader) return i;
    }
    return -1;
}

int FileListModel::lastSelectableRow() const {
    for (int i = m_rows.size() - 1; i >= 0; --i) {
        if (!m_rows.at(i).isGroupHeader) return i;
    }
    return -1;
}

int FileListModel::moveSelection(int delta, bool extendRange) {
    if (m_rows.isEmpty() || delta == 0) return -1;
    int start = m_focusedRow;
    if (start < 0 || start >= m_rows.size()) {
        const int first = firstSelectableRow();
        if (first >= 0) selectOnly(first);
        return first;
    }

    const int dir = (delta > 0) ? 1 : -1;
    int remaining = qAbs(delta);
    int cur = start;
    int lastValid = start;

    while (remaining > 0) {
        int next = cur + dir;
        while (next >= 0 && next < m_rows.size() && m_rows.at(next).isGroupHeader) {
            next += dir;
        }
        if (next < 0 || next >= m_rows.size()) {
            break;
        }
        cur = next;
        lastValid = cur;
        --remaining;
    }

    if (lastValid >= 0 && lastValid < m_rows.size() && !m_rows.at(lastValid).isGroupHeader) {
        if (extendRange) selectRange(m_anchorRow >= 0 ? m_anchorRow : start, lastValid);
        else selectOnly(lastValid);
        return lastValid;
    }
    return start;
}

int FileListModel::moveGridVertical(int direction, int columns, bool extendRange) {
    if (m_rows.isEmpty() || direction == 0) return -1;
    const int cols = qMax(1, columns);
    if (cols == 1) {
        return moveSelection(direction > 0 ? 1 : -1, extendRange);
    }

    QVector<QVector<int>> visualRows;
    int i = 0;
    const int n = m_rows.size();
    while (i < n) {
        if (m_rows.at(i).isGroupHeader) {
            ++i;
            continue;
        }
        QVector<int> vr;
        vr.reserve(cols);
        while (i < n && !m_rows.at(i).isGroupHeader && vr.size() < cols) {
            vr.append(i);
            ++i;
        }
        if (!vr.isEmpty()) {
            visualRows.append(std::move(vr));
        }
    }
    if (visualRows.isEmpty()) return -1;

    int curVr = -1;
    int curCol = -1;
    if (m_focusedRow >= 0 && m_focusedRow < m_rows.size()) {
        for (int r = 0; r < visualRows.size(); ++r) {
            const int c = visualRows.at(r).indexOf(m_focusedRow);
            if (c >= 0) {
                curVr = r;
                curCol = c;
                break;
            }
        }
    }

    if (curVr < 0) {
        const int first = visualRows.first().first();
        selectOnly(first);
        return first;
    }

    const int nextVr = curVr + (direction > 0 ? 1 : -1);
    if (nextVr < 0 || nextVr >= visualRows.size()) {
        return m_focusedRow;
    }

    const QVector<int> &targetVisualRow = visualRows.at(nextVr);
    const int nextCol = qMin(curCol, static_cast<int>(targetVisualRow.size()) - 1);
    const int targetRow = targetVisualRow.at(nextCol);
    if (extendRange) selectRange(m_anchorRow >= 0 ? m_anchorRow : m_focusedRow, targetRow);
    else selectOnly(targetRow);
    return targetRow;
}

int FileListModel::jumpToEdge(bool toEnd, bool extendRange) {
    const int target = toEnd ? lastSelectableRow() : firstSelectableRow();
    if (target < 0) return -1;
    if (extendRange && m_anchorRow >= 0) selectRange(m_anchorRow, target);
    else selectOnly(target);
    return target;
}

int FileListModel::findRowByPrefix(const QString &prefix) const {
    const QString needle = prefix.trimmed().toLower();
    if (needle.isEmpty() || m_rows.isEmpty()) return -1;

    const int n = m_rows.size();
    const int start = (m_focusedRow >= 0 && needle.size() == 1) ? ((m_focusedRow + 1) % n) : 0;
    for (int offset = 0; offset < n; ++offset) {
        const int r = (start + offset) % n;
        if (m_rows.at(r).isGroupHeader) continue;
        const FileEntry &e = m_entries.at(m_rows.at(r).entryIndex);
        if (e.name.toLower().startsWith(needle)) {
            return r;
        }
    }
    return -1;
}

void FileListModel::selectAll() {
    QSet<QString> next;
    next.reserve(m_rows.size());
    for (const DisplayRow &r : m_rows) {
        if (!r.isGroupHeader) {
            next.insert(m_entries.at(r.entryIndex).path);
        }
    }
    applySelectionSet(next);
}

void FileListModel::clearSelection() {
    if (m_selectedPaths.isEmpty()) return;
    m_anchorRow = -1;
    applySelectionSet({});
}

void FileListModel::selectByPaths(const QStringList &paths) {
    QSet<QString> next(paths.begin(), paths.end());
    int lastMatched = -1;
    for (int i = 0; i < m_rows.size(); ++i) {
        if (!m_rows.at(i).isGroupHeader && next.contains(m_entries.at(m_rows.at(i).entryIndex).path)) {
            lastMatched = i;
        }
    }
    if (lastMatched >= 0) {
        m_focusedRow = lastMatched;
        m_anchorRow = lastMatched;
    }
    applySelectionSet(next);
}

int FileListModel::restoreSelection(const QStringList &paths, const QString &focusedPath) {
    QSet<QString> wanted(paths.begin(), paths.end());
    if ((wanted.isEmpty() && focusedPath.isEmpty()) || m_rows.isEmpty()) {
        return -1;
    }

    QSet<QString> valid;
    int firstSelectedRow = -1;
    int exactFocusedRow = -1;
    for (int i = 0; i < m_rows.size(); ++i) {
        if (m_rows.at(i).isGroupHeader) continue;
        const QString &p = m_entries.at(m_rows.at(i).entryIndex).path;
        if (wanted.contains(p)) {
            valid.insert(p);
            if (firstSelectedRow < 0) firstSelectedRow = i;
        }
        if (!focusedPath.isEmpty() && p == focusedPath) {
            exactFocusedRow = i;
        }
    }

    const int targetRow = (exactFocusedRow >= 0) ? exactFocusedRow : firstSelectedRow;
    if (targetRow < 0) {
        return -1;
    }

    m_anchorRow = targetRow;
    m_focusedRow = targetRow;
    applySelectionSet(valid);
    return targetRow;
}

bool FileListModel::isPathSelected(const QString &path) const {
    return m_selectedPaths.contains(path);
}

QString FileListModel::pathAt(int row) const {
    if (row < 0 || row >= m_rows.size() || m_rows.at(row).isGroupHeader) {
        return QString();
    }
    return m_entries.at(m_rows.at(row).entryIndex).path;
}

QStringList FileListModel::selectedPaths() const {
    QStringList out;
    out.reserve(m_selectedPaths.size());
    for (const DisplayRow &r : m_rows) {
        if (!r.isGroupHeader) {
            const QString &p = m_entries.at(r.entryIndex).path;
            if (m_selectedPaths.contains(p)) {
                out.append(p);
            }
        }
    }
    return out;
}

qint64 FileListModel::selectedBytes() const {
    qint64 total = 0;
    for (const FileEntry &e : m_entries) {
        if (!e.isDir && m_selectedPaths.contains(e.path)) {
            total += e.size;
        }
    }
    return total;
}

QString FileListModel::selectedBytesText() const {
    return DriveMonitor::formatBytes(selectedBytes());
}

QVariantMap FileListModel::entryToMap(const FileEntry &e) const {
    return {
        {QStringLiteral("name"), e.name},
        {QStringLiteral("displayName"), formatEntryDisplayName(e)},
        {QStringLiteral("path"), e.path},
        {QStringLiteral("extension"), e.extension},
        {QStringLiteral("typeDescription"), e.typeDescription},
        {QStringLiteral("iconKind"), e.iconKind},
        {QStringLiteral("size"), e.size},
        {QStringLiteral("sizeText"), e.isDir ? QString() : DriveMonitor::formatBytes(e.size)},
        {QStringLiteral("modifiedMs"), e.modifiedMs},
        {QStringLiteral("modifiedText"), formatExplorerDate(e.modifiedMs)},
        {QStringLiteral("createdText"), formatExplorerDate(e.createdMs)},
        {QStringLiteral("permissionsText"), e.permissionsText},
        {QStringLiteral("permissionsOctal"), e.permissionsOctal},
        {QStringLiteral("isDir"), e.isDir},
        {QStringLiteral("isSymlink"), e.isSymlink},
        {QStringLiteral("isHidden"), e.isHidden},
        {QStringLiteral("selected"), m_selectedPaths.contains(e.path)},
        {QStringLiteral("hasThumbnail"), e.hasThumbnail},
        {QStringLiteral("thumbnailUrl"), thumbnailUrlForEntry(e)},
        {QStringLiteral("tags"), e.tags},
        {QStringLiteral("dateTakenText"), formatExplorerDate(e.dateTakenMs)},
        {QStringLiteral("mediaCreatedText"), formatExplorerDate(e.mediaCreatedMs)},
        {QStringLiteral("year"), e.year},
        {QStringLiteral("artists"), e.artists},
        {QStringLiteral("genre"), e.genre},
        {QStringLiteral("title"), e.title},
        {QStringLiteral("dimensions"), e.dimensions},
        {QStringLiteral("durationText"), e.durationText},
        {QStringLiteral("rating"), e.rating},
    };
}

QVariantMap FileListModel::primarySelectedItem() const {
    if (m_focusedRow >= 0 && m_focusedRow < m_rows.size() && !m_rows.at(m_focusedRow).isGroupHeader) {
        const FileEntry &fe = m_entries.at(m_rows.at(m_focusedRow).entryIndex);
        if (m_selectedPaths.contains(fe.path)) {
            return entryToMap(fe);
        }
    }
    for (const DisplayRow &r : m_rows) {
        if (!r.isGroupHeader) {
            const FileEntry &e = m_entries.at(r.entryIndex);
            if (m_selectedPaths.contains(e.path)) {
                return entryToMap(e);
            }
        }
    }
    return {};
}

QVariantMap FileListModel::itemAt(int row) const {
    if (row < 0 || row >= m_rows.size() || m_rows.at(row).isGroupHeader) {
        return {};
    }
    return entryToMap(m_entries.at(m_rows.at(row).entryIndex));
}

int FileListModel::rowForPath(const QString &path) const {
    for (int i = 0; i < m_rows.size(); ++i) {
        if (!m_rows.at(i).isGroupHeader && m_entries.at(m_rows.at(i).entryIndex).path == path) {
            return i;
        }
    }
    return -1;
}

QVariantList FileListModel::groupedGridRows(int columns) const {
    QVariantList visualRows;
    const int cols = qMax(1, columns);

    int i = 0;
    const int n = m_rows.size();
    while (i < n) {
        const DisplayRow &r = m_rows.at(i);
        if (r.isGroupHeader) {
            visualRows.append(QVariantMap{
                {QStringLiteral("isGroupHeader"), true},
                {QStringLiteral("groupLabel"), r.groupLabel},
                {QStringLiteral("groupCount"), r.groupCount},
                {QStringLiteral("groupCollapsed"), m_collapsedGroups.contains(r.groupLabel)},
            });
            ++i;
            continue;
        }

        QVariantList slice;
        slice.reserve(cols);
        while (i < n && !m_rows.at(i).isGroupHeader && slice.size() < cols) {
            QVariantMap itemMap = entryToMap(m_entries.at(m_rows.at(i).entryIndex));
            itemMap.insert(QStringLiteral("modelRow"), i);
            slice.append(itemMap);
            ++i;
        }
        visualRows.append(QVariantMap{
            {QStringLiteral("isGroupHeader"), false},
            {QStringLiteral("items"), slice},
        });
    }
    return visualRows;
}

} // namespace winex
