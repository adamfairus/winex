#include "media/MetadataLoader.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QTimeZone>
#include <QUuid>
#include <cmath>

namespace winex {

namespace {

QString defaultMetaCachePath() {
    const QString cacheDir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    QDir().mkpath(cacheDir);
    return cacheDir + QStringLiteral("/metadata_cache_v3.db");
}

void ensureSchema(QSqlDatabase &db) {
    QSqlQuery q(db);
    q.exec(QStringLiteral("PRAGMA journal_mode=WAL"));
    q.exec(QStringLiteral(
        "CREATE TABLE IF NOT EXISTS media_meta_cache ("
        "  path TEXT PRIMARY KEY,"
        "  size INTEGER NOT NULL,"
        "  modified_ms INTEGER NOT NULL,"
        "  tags TEXT NOT NULL,"
        "  date_taken_ms INTEGER NOT NULL,"
        "  media_created_ms INTEGER NOT NULL,"
        "  year TEXT NOT NULL,"
        "  artists TEXT NOT NULL,"
        "  genre TEXT NOT NULL,"
        "  title TEXT NOT NULL,"
        "  dimensions TEXT NOT NULL,"
        "  duration_text TEXT NOT NULL,"
        "  duration_sec REAL NOT NULL,"
        "  rating INTEGER NOT NULL,"
        "  extra_json TEXT NOT NULL DEFAULT '{}'"
        ")"));
}

QString pickJsonString(const QJsonObject &obj, const QStringList &keys) {
    for (const QString &k : keys) {
        if (!obj.contains(k)) continue;
        const QJsonValue v = obj.value(k);
        if (v.isArray()) {
            QStringList parts;
            for (const QJsonValue &el : v.toArray()) {
                const QString s = el.toVariant().toString().trimmed();
                if (!s.isEmpty()) parts.append(s);
            }
            if (!parts.isEmpty()) return parts.join(QStringLiteral("; "));
        } else {
            const QString s = v.toVariant().toString().trimmed();
            if (!s.isEmpty() && s != QStringLiteral("0000:00:00 00:00:00")) {
                return s;
            }
        }
    }
    return QStringLiteral("");
}

qint64 parseExifDateMs(const QString &raw, bool assumeUtc) {
    if (raw.isEmpty() || raw.startsWith(QStringLiteral("0000"))) return 0;
    QString s = raw.trimmed();
    if (s.size() >= 10 && s.at(4) == QLatin1Char(':') && s.at(7) == QLatin1Char(':')) {
        s[4] = QLatin1Char('-');
        s[7] = QLatin1Char('-');
    }

    const bool hasOffset = s.endsWith(QLatin1Char('Z')) ||
                           (s.size() >= 20 && (s.at(19) == QLatin1Char('+') || s.at(19) == QLatin1Char('-')));
    if (hasOffset) {
        const QDateTime dt = QDateTime::fromString(s, Qt::ISODate);
        if (dt.isValid()) return dt.toMSecsSinceEpoch();
    }

    const QString core = s.left(19);
    QDateTime dt = QDateTime::fromString(core, QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    if (!dt.isValid()) dt = QDateTime::fromString(core, QStringLiteral("yyyy-MM-ddTHH:mm:ss"));
    if (!dt.isValid()) return 0;

    if (assumeUtc) {
        dt.setTimeZone(QTimeZone::utc());
    } else {
        dt.setTimeZone(QTimeZone::systemTimeZone());
    }
    return dt.toMSecsSinceEpoch();
}

double parseDurationSeconds(const QString &raw) {
    if (raw.isEmpty()) return 0.0;
    bool ok = false;
    const double direct = raw.toDouble(&ok);
    if (ok && direct >= 0.0) return direct;

    const QStringList parts = raw.split(QLatin1Char(':'));
    if (parts.size() == 3) {
        return parts[0].toDouble() * 3600.0 + parts[1].toDouble() * 60.0 + parts[2].toDouble();
    }
    if (parts.size() == 2) {
        return parts[0].toDouble() * 60.0 + parts[1].toDouble();
    }
    if (raw.endsWith(QStringLiteral(" s"))) {
        return raw.left(raw.size() - 2).trimmed().toDouble();
    }
    return 0.0;
}

QString formatDurationHms(double secs) {
    if (secs <= 0.0 || std::isnan(secs)) return QString();
    const qint64 total = static_cast<qint64>(std::llround(secs));
    const qint64 h = total / 3600;
    const qint64 m = (total % 3600) / 60;
    const qint64 s = total % 60;
    return QStringLiteral("%1:%2:%3")
        .arg(h, 2, 10, QLatin1Char('0'))
        .arg(m, 2, 10, QLatin1Char('0'))
        .arg(s, 2, 10, QLatin1Char('0'));
}

MediaMetadataUpdate parseExifObject(const QJsonObject &obj, const QString &iconKind) {
    MediaMetadataUpdate u;
    u.path = obj.value(QStringLiteral("SourceFile")).toString();

    u.tags = pickJsonString(obj, {
        QStringLiteral("Microsoft:Category"),
        QStringLiteral("XMP:Subject"),
        QStringLiteral("XMP-dc:Subject"),
        QStringLiteral("IFD0:XPKeywords"),
        QStringLiteral("IPTC:Keywords"),
        QStringLiteral("QuickTime:Category"),
        QStringLiteral("ItemList:Keywords"),
        QStringLiteral("Category"),
        QStringLiteral("Subject"),
        QStringLiteral("XPKeywords"),
        QStringLiteral("Keywords"),
    });

    if (iconKind == QStringLiteral("image")) {
        const QString rawTaken = pickJsonString(obj, {
            QStringLiteral("ExifIFD:DateTimeOriginal"),
            QStringLiteral("EXIF:DateTimeOriginal"),
            QStringLiteral("DateTimeOriginal"),
            QStringLiteral("ExifIFD:CreateDate"),
            QStringLiteral("XMP:DateCreated"),
        });
        u.dateTakenMs = parseExifDateMs(rawTaken, false);
    } else {
        const QString rawKeys = pickJsonString(obj, {
            QStringLiteral("Keys:CreationDate"),
            QStringLiteral("UserData:DateTimeOriginal"),
        });
        if (!rawKeys.isEmpty()) {
            u.mediaCreatedMs = parseExifDateMs(rawKeys, false);
        } else {
            const QString rawQt = pickJsonString(obj, {
                QStringLiteral("QuickTime:CreateDate"),
                QStringLiteral("QuickTime:MediaCreateDate"),
                QStringLiteral("CreateDate"),
            });
            u.mediaCreatedMs = parseExifDateMs(rawQt, true);
        }
    }

    QString rawYear = pickJsonString(obj, {
        QStringLiteral("ItemList:ContentCreateDate"),
        QStringLiteral("ItemList:Year"),
        QStringLiteral("QuickTime:Year"),
        QStringLiteral("ID3v2_3:Year"),
        QStringLiteral("ID3v2_4:RecordingTime"),
        QStringLiteral("Vorbis:Date"),
        QStringLiteral("ContentCreateDate"),
        QStringLiteral("Year"),
        QStringLiteral("ReleaseDate"),
    });
    if (rawYear.size() >= 4 && rawYear.at(0).isDigit() && rawYear.at(3).isDigit()) {
        u.year = rawYear.left(4);
    }

    u.artists = pickJsonString(obj, {
        QStringLiteral("ItemList:Artist"),
        QStringLiteral("IFD0:Artist"),
        QStringLiteral("QuickTime:Artist"),
        QStringLiteral("XMP-dc:Creator"),
        QStringLiteral("XMP:Creator"),
        QStringLiteral("ID3v2_3:Artist"),
        QStringLiteral("Vorbis:Artist"),
        QStringLiteral("Artist"),
        QStringLiteral("Creator"),
        QStringLiteral("Author"),
    });

    u.genre = pickJsonString(obj, {
        QStringLiteral("ItemList:Genre"),
        QStringLiteral("QuickTime:Genre"),
        QStringLiteral("ID3v2_3:Genre"),
        QStringLiteral("Vorbis:Genre"),
        QStringLiteral("Genre"),
    });

    u.title = pickJsonString(obj, {
        QStringLiteral("ItemList:Title"),
        QStringLiteral("QuickTime:Title"),
        QStringLiteral("XMP-dc:Title"),
        QStringLiteral("XMP:Title"),
        QStringLiteral("IFD0:Title"),
        QStringLiteral("ID3v2_3:Title"),
        QStringLiteral("Vorbis:Title"),
    });

    const QString rawDur = pickJsonString(obj, {
        QStringLiteral("QuickTime:Duration"),
        QStringLiteral("Matroska:Duration"),
        QStringLiteral("Composite:Duration"),
        QStringLiteral("Duration"),
    });
    u.durationSec = parseDurationSeconds(rawDur);
    u.durationText = formatDurationHms(u.durationSec);

    const QString wStr = pickJsonString(obj, {
        QStringLiteral("File:ImageWidth"),
        QStringLiteral("Track1:ImageWidth"),
        QStringLiteral("QuickTime:ImageWidth"),
        QStringLiteral("ImageWidth"),
    });
    const QString hStr = pickJsonString(obj, {
        QStringLiteral("File:ImageHeight"),
        QStringLiteral("Track1:ImageHeight"),
        QStringLiteral("QuickTime:ImageHeight"),
        QStringLiteral("ImageHeight"),
    });
    if (!wStr.isEmpty() && !hStr.isEmpty()) {
        u.dimensions = QStringLiteral("%1 x %2").arg(wStr, hStr);
    }

    u.rating = pickJsonString(obj, {QStringLiteral("XMP:Rating"), QStringLiteral("Rating")}).toInt();

    // Extended Windows Explorer properties
    auto putIf = [&](const QString &k, const QString &val) {
        if (!val.isEmpty()) u.extraMeta.insert(k, val);
    };
    putIf(QStringLiteral("frame_width"), wStr);
    putIf(QStringLiteral("frame_height"), hStr);
    putIf(QStringLiteral("track_number"), pickJsonString(obj, {
        QStringLiteral("ItemList:TrackNumber"), QStringLiteral("ID3v2_3:Track"),
        QStringLiteral("Vorbis:TrackNumber"), QStringLiteral("TrackNumber"), QStringLiteral("Track")
    }));
    putIf(QStringLiteral("album"), pickJsonString(obj, {
        QStringLiteral("ItemList:Album"), QStringLiteral("ID3v2_3:Album"),
        QStringLiteral("Vorbis:Album"), QStringLiteral("Album")
    }));
    putIf(QStringLiteral("album_artist"), pickJsonString(obj, {
        QStringLiteral("ItemList:AlbumArtist"), QStringLiteral("ID3v2_3:Band"),
        QStringLiteral("Vorbis:AlbumArtist"), QStringLiteral("AlbumArtist")
    }));
    putIf(QStringLiteral("subtitle"), pickJsonString(obj, {
        QStringLiteral("ItemList:Subtitle"), QStringLiteral("XMP:Subtitle"), QStringLiteral("Subtitle")
    }));
    putIf(QStringLiteral("comments"), pickJsonString(obj, {
        QStringLiteral("ItemList:Comment"), QStringLiteral("ItemList:Description"),
        QStringLiteral("IFD0:XPComment"), QStringLiteral("QuickTime:Comment"),
        QStringLiteral("Comment"), QStringLiteral("Description")
    }));
    putIf(QStringLiteral("camera_maker"), pickJsonString(obj, {QStringLiteral("IFD0:Make"), QStringLiteral("Make")}));
    putIf(QStringLiteral("camera_model"), pickJsonString(obj, {QStringLiteral("IFD0:Model"), QStringLiteral("Model")}));
    putIf(QStringLiteral("frame_rate"), pickJsonString(obj, {
        QStringLiteral("Track1:VideoFrameRate"), QStringLiteral("QuickTime:VideoFrameRate"), QStringLiteral("VideoFrameRate")
    }));
    putIf(QStringLiteral("total_bitrate"), pickJsonString(obj, {
        QStringLiteral("Composite:AvgBitrate"), QStringLiteral("AvgBitrate")
    }));
    putIf(QStringLiteral("bit_rate"), pickJsonString(obj, {
        QStringLiteral("MPEG:AudioBitrate"), QStringLiteral("QuickTime:AudioBitrate"), QStringLiteral("AudioBitrate")
    }));
    putIf(QStringLiteral("data_rate"), pickJsonString(obj, {
        QStringLiteral("QuickTime:VideoBitrate"), QStringLiteral("VideoBitrate")
    }));
    putIf(QStringLiteral("channels"), pickJsonString(obj, {
        QStringLiteral("Track2:AudioChannels"), QStringLiteral("QuickTime:AudioChannels"), QStringLiteral("AudioChannels")
    }));
    putIf(QStringLiteral("audio_sample_rate"), pickJsonString(obj, {
        QStringLiteral("Track2:AudioSampleRate"), QStringLiteral("QuickTime:AudioSampleRate"), QStringLiteral("AudioSampleRate")
    }));
    putIf(QStringLiteral("directors"), pickJsonString(obj, {QStringLiteral("Director"), QStringLiteral("ItemList:Director")}));
    putIf(QStringLiteral("producers"), pickJsonString(obj, {QStringLiteral("Producer"), QStringLiteral("ItemList:Producer")}));
    putIf(QStringLiteral("publisher"), pickJsonString(obj, {QStringLiteral("Publisher"), QStringLiteral("ItemList:Publisher")}));
    putIf(QStringLiteral("encoded_by"), pickJsonString(obj, {QStringLiteral("ItemList:Encoder"), QStringLiteral("Encoder"), QStringLiteral("EncodedBy")}));

    return u;
}

} // namespace

MetadataLoader::MetadataLoader(const QString &cacheDbPath, QObject *parent)
    : QObject(parent)
    , m_dbPath(cacheDbPath.isEmpty() ? defaultMetaCachePath() : cacheDbPath) {
    m_pool.setMaxThreadCount(2);
    qRegisterMetaType<QVector<winex::MediaMetadataUpdate>>("QVector<winex::MediaMetadataUpdate>");
}

MetadataLoader::~MetadataLoader() {
    m_shuttingDown.store(true, std::memory_order_relaxed);
    cancel();
    m_pool.clear();
    m_pool.waitForDone(5000);
}

void MetadataLoader::cancel() {
    m_activeGen.fetch_add(1, std::memory_order_relaxed);
}

void MetadataLoader::invalidatePath(const QString &path) {
    QMutexLocker lk(&m_dbMutex);
    const QString conn = QStringLiteral("winex_meta_inv_") + QUuid::createUuid().toString(QUuid::Id128);
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), conn);
        db.setDatabaseName(m_dbPath);
        if (db.open()) {
            ensureSchema(db);
            QSqlQuery q(db);
            q.prepare(QStringLiteral("DELETE FROM media_meta_cache WHERE path = ?"));
            q.addBindValue(QDir::cleanPath(path));
            q.exec();
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(conn);
}

void MetadataLoader::loadForItems(quint64 generation, const QVector<MetadataRequestItem> &items) {
    m_activeGen.store(generation, std::memory_order_relaxed);
    if (items.isEmpty()) return;

    m_pool.start([this, generation, items]() {
        if (m_activeGen.load(std::memory_order_relaxed) != generation) return;

        QVector<MediaMetadataUpdate> cachedUpdates;
        QVector<MetadataRequestItem> misses;
        misses.reserve(items.size());

        {
            QMutexLocker lk(&m_dbMutex);
            const QString conn = QStringLiteral("winex_meta_rd_") + QUuid::createUuid().toString(QUuid::Id128);
            {
                QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), conn);
                db.setDatabaseName(m_dbPath);
                if (db.open()) {
                    ensureSchema(db);
                    QSqlQuery q(db);
                    q.prepare(QStringLiteral(
                        "SELECT size, modified_ms, tags, date_taken_ms, media_created_ms, "
                        "year, artists, genre, title, dimensions, duration_text, duration_sec, rating, extra_json "
                        "FROM media_meta_cache WHERE path = ?"));
                    for (const MetadataRequestItem &it : items) {
                        q.bindValue(0, it.path);
                        if (q.exec() && q.next() &&
                            q.value(0).toLongLong() == it.size &&
                            q.value(1).toLongLong() == it.modifiedMs) {
                            MediaMetadataUpdate u;
                            u.path = it.path;
                            u.tags = q.value(2).toString();
                            u.dateTakenMs = q.value(3).toLongLong();
                            u.mediaCreatedMs = q.value(4).toLongLong();
                            u.year = q.value(5).toString();
                            u.artists = q.value(6).toString();
                            u.genre = q.value(7).toString();
                            u.title = q.value(8).toString();
                            u.dimensions = q.value(9).toString();
                            u.durationText = q.value(10).toString();
                            u.durationSec = q.value(11).toDouble();
                            u.rating = q.value(12).toInt();
                            const QJsonDocument extraDoc = QJsonDocument::fromJson(q.value(13).toString().toUtf8());
                            if (extraDoc.isObject()) u.extraMeta = extraDoc.object().toVariantMap();
                            cachedUpdates.append(u);
                        } else {
                            misses.append(it);
                        }
                        q.finish();
                    }
                    db.close();
                } else {
                    misses = items;
                }
            }
            QSqlDatabase::removeDatabase(conn);
        }

        if (!cachedUpdates.isEmpty() && m_activeGen.load(std::memory_order_relaxed) == generation) {
            emit metadataBatchReady(generation, cachedUpdates);
        }

        if (misses.isEmpty() || m_activeGen.load(std::memory_order_relaxed) != generation) {
            return;
        }

        const QString exifExe = QStandardPaths::findExecutable(QStringLiteral("exiftool"));
        if (exifExe.isEmpty()) return;

        QHash<QString, MetadataRequestItem> byPath;
        for (const MetadataRequestItem &m : misses) byPath.insert(m.path, m);

        constexpr int kChunk = 24;
        for (int start = 0; start < misses.size(); start += kChunk) {
            if (m_shuttingDown.load(std::memory_order_relaxed) ||
                m_activeGen.load(std::memory_order_relaxed) != generation) {
                return;
            }

            const int end = qMin(misses.size(), start + kChunk);
            QStringList args = {
                QStringLiteral("-j"),
                QStringLiteral("-G1"),
                QStringLiteral("-fast"),
                QStringLiteral("-api"), QStringLiteral("LargeFileSupport=1"),
                QStringLiteral("-charset"), QStringLiteral("filename=UTF8"),
                QStringLiteral("-DateTimeOriginal"), QStringLiteral("-CreateDate"),
                QStringLiteral("-CreationDate"), QStringLiteral("-MediaCreateDate"),
                QStringLiteral("-Subject"), QStringLiteral("-Keywords"),
                QStringLiteral("-Category"), QStringLiteral("-XPKeywords"),
                QStringLiteral("-Year"), QStringLiteral("-ContentCreateDate"), QStringLiteral("-ReleaseDate"),
                QStringLiteral("-Artist"), QStringLiteral("-Author"), QStringLiteral("-Creator"),
                QStringLiteral("-Album"), QStringLiteral("-AlbumArtist"), QStringLiteral("-TrackNumber"), QStringLiteral("-Track"),
                QStringLiteral("-Genre"), QStringLiteral("-Subtitle"), QStringLiteral("-Comment"), QStringLiteral("-Description"), QStringLiteral("-XPComment"),
                QStringLiteral("-ItemList:Title"), QStringLiteral("-QuickTime:Title"), QStringLiteral("-XMP:Title"), QStringLiteral("-IFD0:Title"),
                QStringLiteral("-Duration"), QStringLiteral("-ImageWidth"), QStringLiteral("-ImageHeight"),
                QStringLiteral("-VideoFrameRate"), QStringLiteral("-AvgBitrate"), QStringLiteral("-AudioBitrate"), QStringLiteral("-VideoBitrate"),
                QStringLiteral("-AudioChannels"), QStringLiteral("-AudioSampleRate"),
                QStringLiteral("-Make"), QStringLiteral("-Model"),
                QStringLiteral("-Director"), QStringLiteral("-Producer"), QStringLiteral("-Publisher"), QStringLiteral("-Encoder"), QStringLiteral("-EncodedBy"),
                QStringLiteral("-Rating"),
                QStringLiteral("--"),
            };
            args.reserve(args.size() + (end - start));
            for (int i = start; i < end; ++i) {
                args.append(misses.at(i).path);
            }

            QProcess proc;
            proc.start(exifExe, args);

            int waitedMs = 0;
            bool finishedOk = false;
            QByteArray stdoutBuf;
            while (waitedMs < 25000) {
                if (m_shuttingDown.load(std::memory_order_relaxed) ||
                    m_activeGen.load(std::memory_order_relaxed) != generation) {
                    proc.kill();
                    proc.waitForFinished(1000);
                    return;
                }
                if (proc.waitForFinished(100)) {
                    stdoutBuf.append(proc.readAllStandardOutput());
                    (void)proc.readAllStandardError();
                    finishedOk = (proc.exitStatus() == QProcess::NormalExit &&
                                  (proc.exitCode() == 0 || proc.exitCode() == 1));
                    break;
                }
                stdoutBuf.append(proc.readAllStandardOutput());
                (void)proc.readAllStandardError();
                waitedMs += 100;
            }
            if (!finishedOk) {
                if (proc.state() != QProcess::NotRunning) {
                    proc.kill();
                    proc.waitForFinished(1000);
                }
                continue;
            }
            if (m_shuttingDown.load(std::memory_order_relaxed) ||
                m_activeGen.load(std::memory_order_relaxed) != generation) {
                return;
            }

            const QJsonDocument doc = QJsonDocument::fromJson(stdoutBuf);
            if (!doc.isArray()) continue;

            QVector<MediaMetadataUpdate> parsed;
            const QJsonArray arr = doc.array();
            parsed.reserve(arr.size());
            for (const QJsonValue &val : arr) {
                const QJsonObject obj = val.toObject();
                const QString sp = obj.value(QStringLiteral("SourceFile")).toString();
                const auto it = byPath.constFind(sp);
                const QString kind = (it != byPath.cend()) ? it->iconKind : QString();
                parsed.append(parseExifObject(obj, kind));
            }

            if (!parsed.isEmpty()) {
                QMutexLocker lk(&m_dbMutex);
                const QString conn = QStringLiteral("winex_meta_wr_") + QUuid::createUuid().toString(QUuid::Id128);
                {
                    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), conn);
                    db.setDatabaseName(m_dbPath);
                    if (db.open()) {
                        ensureSchema(db);
                        db.transaction();
                        QSqlQuery ins(db);
                        ins.prepare(QStringLiteral(
                            "INSERT OR REPLACE INTO media_meta_cache "
                            "(path, size, modified_ms, tags, date_taken_ms, media_created_ms, "
                            "year, artists, genre, title, dimensions, duration_text, duration_sec, rating, extra_json) "
                            "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"));
                        auto nonNull = [](const QString &s) { return s.isNull() ? QStringLiteral("") : s; };
                        for (const MediaMetadataUpdate &u : parsed) {
                            const auto it = byPath.constFind(u.path);
                            if (it == byPath.cend()) continue;
                            ins.bindValue(0, nonNull(u.path));
                            ins.bindValue(1, it->size);
                            ins.bindValue(2, it->modifiedMs);
                            ins.bindValue(3, nonNull(u.tags));
                            ins.bindValue(4, u.dateTakenMs);
                            ins.bindValue(5, u.mediaCreatedMs);
                            ins.bindValue(6, nonNull(u.year));
                            ins.bindValue(7, nonNull(u.artists));
                            ins.bindValue(8, nonNull(u.genre));
                            ins.bindValue(9, nonNull(u.title));
                            ins.bindValue(10, nonNull(u.dimensions));
                            ins.bindValue(11, nonNull(u.durationText));
                            ins.bindValue(12, u.durationSec);
                            ins.bindValue(13, u.rating);
                            ins.bindValue(14, QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(u.extraMeta)).toJson(QJsonDocument::Compact)));
                            ins.exec();
                            ins.finish();
                        }
                        db.commit();
                        db.close();
                    }
                }
                QSqlDatabase::removeDatabase(conn);

                if (m_activeGen.load(std::memory_order_relaxed) == generation) {
                    emit metadataBatchReady(generation, parsed);
                }
            }
        }
    });
}

} // namespace winex
