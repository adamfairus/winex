#pragma once

#include <QMetaType>
#include <QString>
#include <QVariantMap>
#include <QtGlobal>

namespace winex {

struct FileEntry {
    QString name;
    QString path;
    QString extension;       // lowercase without dot, empty for folders
    QString typeDescription; // e.g. "File folder", "JPG File", "MP4 Video"
    QString mimeType;
    QString iconKind;        // "folder", "image", "video", "audio", "pdf", "archive", "code", "text", "exe", "file"
    QString permissionsText; // e.g. "rwxr-xr-x"
    QString owner;
    qint64 size = 0;         // bytes (0 for directories)
    qint64 modifiedMs = 0;   // epoch ms
    qint64 createdMs = 0;    // epoch ms
    qint64 accessedMs = 0;   // epoch ms
    quint32 permissionsOctal = 0;
    bool isDir = false;
    bool isSymlink = false;
    bool isHidden = false;
    bool isExecutable = false;
    bool hasThumbnail = false;
    QString customIconPath;       // resolved folder custom icon (desktop.ini / .directory)
    qint64 customIconMtimeMs = 0; // mtime of customIconPath for thumbnail cache invalidation

    // Embedded media metadata (populated asynchronously via MetadataLoader + SQLite cache)
    QString tags;
    qint64 dateTakenMs = 0;
    qint64 mediaCreatedMs = 0;
    QString year;
    QString artists;
    QString genre;
    QString title;
    QString dimensions;
    QString durationText;
    double durationSec = 0.0;
    int rating = 0;

    // Extended Windows Explorer properties dictionary:
    // track_number, album, album_artist, audio_sample_rate, bit_rate, camera_maker, camera_model,
    // channels, comments, data_rate, directors, encoded_by, frame_height, frame_rate, frame_width,
    // producers, publisher, subtitle, total_bitrate
    QVariantMap extraMeta;
};

struct MediaMetadataUpdate {
    QString path;
    QString tags;
    qint64 dateTakenMs = 0;
    qint64 mediaCreatedMs = 0;
    QString year;
    QString artists;
    QString genre;
    QString title;
    QString dimensions;
    QString durationText;
    double durationSec = 0.0;
    int rating = 0;
    QVariantMap extraMeta;
};

} // namespace winex

Q_DECLARE_METATYPE(winex::FileEntry)
Q_DECLARE_METATYPE(winex::MediaMetadataUpdate)
