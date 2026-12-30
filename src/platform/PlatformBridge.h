#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QThreadPool>
#include <QVariantList>
#include <QVariantMap>
#include <atomic>

namespace winex {

class PlatformBridge : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool hasClipboardFiles READ hasClipboardFiles NOTIFY clipboardChanged)
    Q_PROPERTY(bool clipboardIsCut READ clipboardIsCut NOTIFY clipboardChanged)
    Q_PROPERTY(bool isHyprland READ isHyprland CONSTANT)
    Q_PROPERTY(QString homePath READ homePath CONSTANT)
    Q_PROPERTY(QString userName READ userName CONSTANT)

public:
    explicit PlatformBridge(QObject *parent = nullptr);
    ~PlatformBridge() override;

    bool hasClipboardFiles() const;
    bool clipboardIsCut() const;
    bool isHyprland() const;
    QString homePath() const;
    QString userName() const;

    Q_INVOKABLE void copyFilesToClipboard(const QStringList &paths, bool isCut);
    Q_INVOKABLE QVariantMap readClipboardFiles() const;
    Q_INVOKABLE void copyTextToClipboard(const QString &text);
    Q_INVOKABLE void copyPathsAsText(const QStringList &paths);

    Q_INVOKABLE bool openFile(const QString &path);
    Q_INVOKABLE bool openInTerminal(const QString &dirPath);
    Q_INVOKABLE QString mimeTypeForFile(const QString &path) const;
    Q_INVOKABLE QVariantList listApplicationsForFile(const QString &path) const;
    Q_INVOKABLE bool openWithApplication(const QString &path, const QString &desktopId);
    Q_INVOKABLE bool setDefaultApplicationForFile(const QString &path, const QString &desktopId);
    Q_INVOKABLE QVariantMap readFilePreview(const QString &path, qint64 maxBytes = 131072) const;

    Q_INVOKABLE QVariantMap inspectProperties(const QString &path) const;
    Q_INVOKABLE QVariantMap inspectMultipleProperties(const QStringList &paths) const;
    Q_INVOKABLE void calculateFolderSizeAsync(const QString &path);
    Q_INVOKABLE void calculateMultipleSizesAsync(const QStringList &paths);
    Q_INVOKABLE void inspectMediaDetailsAsync(const QString &path);
    Q_INVOKABLE void inspectMultipleMediaDetailsAsync(const QStringList &paths);
    Q_INVOKABLE bool saveMediaDetails(const QString &path, const QVariantMap &changes, QString *outError = nullptr);
    Q_INVOKABLE bool saveMultipleMediaDetails(const QStringList &paths, const QVariantMap &changes, QString *outError = nullptr);
    Q_INVOKABLE bool removePersonalMetadata(const QString &path);
    Q_INVOKABLE bool removeMultiplePersonalMetadata(const QStringList &paths);
    Q_INVOKABLE bool setPermissionsOctal(const QString &path, int octalMode);
    Q_INVOKABLE bool setReadOnly(const QString &path, bool readOnly);
    Q_INVOKABLE bool setMultipleReadOnly(const QStringList &paths, bool readOnly);
    Q_INVOKABLE bool setHidden(const QString &path, bool hidden);
    Q_INVOKABLE bool setMultipleHidden(const QStringList &paths, bool hidden);

    Q_INVOKABLE QString formatSize(qint64 bytes) const;
    Q_INVOKABLE QString formatExactBytes(qint64 bytes) const;
    Q_INVOKABLE QString baseNameWithoutExtension(const QString &name, bool isDir) const;

signals:
    void clipboardChanged();
    void folderSizeCalculated(const QString &path, qint64 totalBytes, int fileCount, int folderCount);
    void multipleSizesCalculated(const QString &batchKey, qint64 totalBytes, qint64 totalDiskBytes, int fileCount, int folderCount);
    void mediaDetailsReady(const QString &path, const QVariantList &sections);
    void multipleMediaDetailsReady(const QString &batchKey, const QVariantList &sections);
    void metadataSaved(const QString &path, bool ok, const QString &message);
    void multipleMetadataSaved(const QStringList &paths, bool ok, const QString &message);
    void defaultAppChanged(const QString &path, const QString &mimeType, const QString &desktopId);
    void fileAttributesChanged(const QString &parentDir);

private:
    QThreadPool m_pool;
    std::atomic<bool> m_shuttingDown{false};
    QStringList m_lastClipboardPaths;
    bool m_lastClipboardCut = false;
};

} // namespace winex
