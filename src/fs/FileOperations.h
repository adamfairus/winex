#pragma once

#include <QMutex>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QThreadPool>
#include <QVariantMap>
#include <QWaitCondition>
#include <atomic>
#include <functional>

namespace winex {

class TrashManager;
class UndoStack;

enum class ConflictAction {
    Replace,
    Skip,
    KeepBoth,
    Cancel
};

struct ConflictResolution {
    ConflictAction action = ConflictAction::Skip;
    bool applyToAll = false;
};

class FileOperations : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY progressChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY progressChanged)
    Q_PROPERTY(QString operationTitle READ operationTitle NOTIFY progressChanged)
    Q_PROPERTY(QString currentFile READ currentFile NOTIFY progressChanged)
    Q_PROPERTY(int itemsDone READ itemsDone NOTIFY progressChanged)
    Q_PROPERTY(int itemsTotal READ itemsTotal NOTIFY progressChanged)
    Q_PROPERTY(qint64 bytesDone READ bytesDone NOTIFY progressChanged)
    Q_PROPERTY(qint64 bytesTotal READ bytesTotal NOTIFY progressChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString speedText READ speedText NOTIFY progressChanged)
    Q_PROPERTY(QString etaText READ etaText NOTIFY progressChanged)
    Q_PROPERTY(bool conflictPending READ conflictPending NOTIFY conflictChanged)
    Q_PROPERTY(QString conflictSource READ conflictSource NOTIFY conflictChanged)
    Q_PROPERTY(QString conflictDest READ conflictDest NOTIFY conflictChanged)

public:
    explicit FileOperations(TrashManager *trash, UndoStack *undo, QObject *parent = nullptr);
    ~FileOperations() override;

    // Synchronous quick operations
    Q_INVOKABLE QString createFolder(const QString &parentDir, const QString &preferredName = QStringLiteral("New folder"));
    Q_INVOKABLE QString createTextFile(const QString &parentDir, const QString &preferredName = QStringLiteral("New Text Document.txt"));
    Q_INVOKABLE bool renameItem(const QString &oldPath, const QString &newName, QString *outNewPath = nullptr);

    // Async batch operations
    Q_INVOKABLE void copyItems(const QStringList &sources, const QString &destDir);
    Q_INVOKABLE void moveItems(const QStringList &sources, const QString &destDir);
    Q_INVOKABLE void trashItems(const QStringList &paths);
    Q_INVOKABLE void deletePermanently(const QStringList &paths);

    // Transfer controls
    Q_INVOKABLE void togglePause();
    Q_INVOKABLE void cancelCurrent();
    Q_INVOKABLE void resolveConflict(const QString &action, bool applyToAll);

    // Test hook for deterministic conflict handling
    void setConflictResolver(std::function<ConflictResolution(const QString &, const QString &)> resolver);

    bool busy() const { return m_busy.load(); }
    bool paused() const { return m_paused.load(); }
    QString operationTitle() const;
    QString currentFile() const;
    int itemsDone() const;
    int itemsTotal() const;
    qint64 bytesDone() const;
    qint64 bytesTotal() const;
    double progress() const;
    QString speedText() const;
    QString etaText() const;

    bool conflictPending() const;
    QString conflictSource() const;
    QString conflictDest() const;

    static QString uniqueSiblingPath(const QString &desiredPath);

signals:
    void progressChanged();
    void conflictChanged();
    void operationCompleted(const QString &summary);
    void operationError(const QString &message);
    void directoryMutated(const QString &dirPath);

private:
    enum class BatchKind { Copy, Move, Trash, PermanentDelete };

    void runBatch(BatchKind kind, const QStringList &sources, const QString &destDir);
    ConflictResolution askConflict(const QString &src, const QString &dst);
    void waitIfPaused();
    bool copyFileChunked(const QString &src, const QString &dst, qint64 &bytesDone, qint64 totalBytes,
                         qint64 startMs, int itemsDone, int itemsTotal, QString &error);
    bool copyTreeChunked(const QString &src, const QString &dst, qint64 &bytesDone, qint64 totalBytes,
                         qint64 startMs, int itemsDone, int itemsTotal, QString &error);
    void updateProgress(const QString &title, const QString &current, int itemsDone, int itemsTotal,
                        qint64 bytesDone, qint64 bytesTotal, qint64 startMs);

    TrashManager *m_trash = nullptr;
    UndoStack *m_undo = nullptr;
    QThreadPool m_pool;

    std::atomic<bool> m_busy{false};
    std::atomic<bool> m_paused{false};
    std::atomic<bool> m_cancelled{false};

    mutable QMutex m_stateMutex;
    QString m_title;
    QString m_currentFile;
    int m_itemsDone = 0;
    int m_itemsTotal = 0;
    qint64 m_bytesDone = 0;
    qint64 m_bytesTotal = 0;
    QString m_speedText;
    QString m_etaText;

    mutable QMutex m_waitMutex;
    QWaitCondition m_pauseCond;
    QWaitCondition m_conflictCond;
    bool m_conflictPending = false;
    QString m_conflictSrc;
    QString m_conflictDst;
    ConflictResolution m_pendingResolution;
    bool m_resolutionReady = false;
    std::function<ConflictResolution(const QString &, const QString &)> m_conflictResolver;
};

} // namespace winex
