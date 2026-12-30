#pragma once

#include "core/FileEntry.h"

#include <QMutex>
#include <QObject>
#include <QString>
#include <QThreadPool>
#include <QVector>
#include <atomic>

namespace winex {

struct MetadataRequestItem {
    QString path;
    QString iconKind;
    qint64 size = 0;
    qint64 modifiedMs = 0;
};

class MetadataLoader : public QObject {
    Q_OBJECT

public:
    explicit MetadataLoader(const QString &cacheDbPath = QString(), QObject *parent = nullptr);
    ~MetadataLoader() override;

    void loadForItems(quint64 generation, const QVector<MetadataRequestItem> &items);
    void cancel();
    void invalidatePath(const QString &path);

signals:
    void metadataBatchReady(quint64 generation, const QVector<winex::MediaMetadataUpdate> &updates);

private:
    QString m_dbPath;
    QMutex m_dbMutex;
    QThreadPool m_pool;
    std::atomic<quint64> m_activeGen{0};
    std::atomic<bool> m_shuttingDown{false};
};

} // namespace winex
