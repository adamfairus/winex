#pragma once

#include <QObject>
#include <QString>
#include <QVector>

namespace winex {

class TrashManager;

struct UndoRecord {
    enum class Kind {
        Rename,
        Move,
        Copy,
        NewFolder,
        NewFile,
        Trash
    };

    struct PathPair {
        QString src;
        QString dst;
    };

    Kind kind = Kind::Rename;
    QString description;
    QVector<PathPair> items;
};

class UndoStack : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY stackChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY stackChanged)
    Q_PROPERTY(QString undoLabel READ undoLabel NOTIFY stackChanged)
    Q_PROPERTY(QString redoLabel READ redoLabel NOTIFY stackChanged)

public:
    explicit UndoStack(TrashManager *trashManager, QObject *parent = nullptr);

    void push(const UndoRecord &record);
    void clear();

    bool canUndo() const { return !m_undo.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }
    QString undoLabel() const;
    QString redoLabel() const;

    Q_INVOKABLE bool undo();
    Q_INVOKABLE bool redo();

signals:
    void stackChanged();
    void operationApplied(const QString &message);
    void operationFailed(const QString &error);

private:
    bool applyUndo(const UndoRecord &rec, UndoRecord &redoRec, UndoRecord &remainingRec, QString &error);
    bool applyRedo(const UndoRecord &rec, UndoRecord &undoRec, UndoRecord &remainingRec, QString &error);

    TrashManager *m_trash = nullptr;
    QVector<UndoRecord> m_undo;
    QVector<UndoRecord> m_redo;
    static constexpr int kMaxHistory = 64;
};

} // namespace winex
