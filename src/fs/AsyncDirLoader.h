#pragma once

#include "core/FileEntry.h"

#include <QObject>
#include <QString>
#include <QThreadPool>
#include <QVector>
#include <atomic>

namespace winex {

class AsyncDirLoader : public QObject {
    Q_OBJECT

public:
    explicit AsyncDirLoader(QObject *parent = nullptr);
    ~AsyncDirLoader() override;

    quint64 loadDirectory(const QString &path, bool showHidden);
    void cancel();

    static bool isHiddenName(const QString &name);
    static bool hasDosHiddenAttr(const QString &fullPath);
    static bool supportsDosHiddenAttr(const QString &fullPath);
    static bool isHiddenEntry(const QString &fullPath, const QString &name);
    static QString resolveFolderIcon(const QString &dirPath);
    static FileEntry buildEntry(const QString &fullPath, const QString &name);

signals:
    void batchReady(quint64 generation, const QVector<winex::FileEntry> &batch);
    void loadFinished(quint64 generation, int totalCount, const QString &error);

private:
    QThreadPool m_pool;
    std::atomic<quint64> m_generation{0};
};

} // namespace winex
