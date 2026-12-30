#pragma once

#include <QMutex>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QThreadPool>
#include <QVariantList>
#include <atomic>

namespace winex {

class ArchiveManager : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY progressChanged)
    Q_PROPERTY(QString title READ title NOTIFY progressChanged)
    Q_PROPERTY(QString currentEntry READ currentEntry NOTIFY progressChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)

public:
    explicit ArchiveManager(QObject *parent = nullptr);
    ~ArchiveManager() override;

    bool busy() const { return m_busy.load(); }
    QString title() const;
    QString currentEntry() const;
    double progress() const;

    Q_INVOKABLE bool isArchivePath(const QString &path) const;
    Q_INVOKABLE QString defaultExtractDir(const QString &archivePath) const;
    Q_INVOKABLE QString defaultZipPath(const QStringList &sources) const;
    Q_INVOKABLE QStringList listArchiveEntries(const QString &archivePath, int maxEntries = 80) const;

    Q_INVOKABLE void extractArchive(const QString &archivePath, const QString &destDir, bool openWhenDone = false);
    Q_INVOKABLE void compressToZip(const QStringList &sources, const QString &destZipPath = QString());
    Q_INVOKABLE void cancelCurrent();

signals:
    void progressChanged();
    void archiveCompleted(const QString &summary, const QString &outputPath, bool openWhenDone);
    void archiveError(const QString &message);
    void directoryMutated(const QString &dirPath);

private:
    void setState(const QString &title, const QString &entry, double prog);

    QThreadPool m_pool;
    std::atomic<bool> m_busy{false};
    std::atomic<bool> m_cancelled{false};
    mutable QMutex m_mutex;
    QString m_title;
    QString m_currentEntry;
    double m_progress = 0.0;
};

} // namespace winex
