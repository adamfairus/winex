#pragma once

#include "core/FileEntry.h"

#include <QMutex>
#include <QObject>
#include <QString>
#include <QThreadPool>
#include <QVector>
#include <atomic>

namespace winex {

class SearchEngine : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool searching READ searching NOTIFY searchingChanged)

public:
    explicit SearchEngine(QObject *parent = nullptr);
    ~SearchEngine() override;

    quint64 startSearch(const QString &rootPath, const QString &query, bool includeHidden, int maxResults = 5000);
    void cancel();
    bool searching() const { return m_searching.load(); }

signals:
    void searchingChanged();
    void batchFound(quint64 generation, const QVector<winex::FileEntry> &batch);
    void searchFinished(quint64 generation, int totalFound);

private:
    QThreadPool m_pool;
    QMutex m_stateMutex;
    std::atomic<quint64> m_generation{0};
    std::atomic<bool> m_searching{false};
};

} // namespace winex
