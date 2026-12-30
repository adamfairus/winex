#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>

namespace winex {

struct TrashItem {
    QString trashName;
    QString trashFilePath;
    QString originalPath;
    QString deletionDate;
    qint64 size = 0;
    bool isDir = false;
};

class TrashManager : public QObject {
    Q_OBJECT

public:
    explicit TrashManager(const QString &trashRootOverride = QString(), QObject *parent = nullptr);

    QString trashRoot() const { return m_trashRoot; }
    QString filesDir() const { return m_trashRoot + QStringLiteral("/files"); }
    QString infoDir() const { return m_trashRoot + QStringLiteral("/info"); }

    bool moveToTrash(const QString &sourcePath, QString *outTrashName = nullptr, QString *outError = nullptr);
    bool restoreFromTrash(const QString &trashName, QString *outRestoredPath = nullptr, QString *outError = nullptr);
    bool deleteFromTrash(const QString &trashName, QString *outError = nullptr);
    bool emptyTrash(QString *outError = nullptr);
    QVector<TrashItem> listItems() const;

    Q_INVOKABLE QVariantList listItemsVariant() const;
    Q_INVOKABLE bool restoreItem(const QString &trashName);
    Q_INVOKABLE bool deleteItemPermanently(const QString &trashName);
    Q_INVOKABLE bool emptyAll();

signals:
    void trashChanged();
    void trashError(const QString &message);

private:
    bool ensureDirs(QString *outError = nullptr) const;
    QString uniqueTrashName(const QString &baseName) const;

    QString m_trashRoot;
};

} // namespace winex
