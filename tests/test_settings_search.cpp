#include "core/SettingsStore.h"
#include "fs/SearchEngine.h"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

class SettingsSearchTest : public QObject {
    Q_OBJECT

private slots:
    void perFolderViewPersistence() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString db = tmp.path() + QStringLiteral("/state.db");

        {
            winex::SettingsStore store(db);
            store.setTheme(QStringLiteral("light"));
            store.setMicaGlass(true);
            store.pinFolder(tmp.path());

            winex::FolderViewState st;
            st.viewMode = QStringLiteral("large");
            st.sortBy = QStringLiteral("modified");
            st.sortAscending = false;
            st.groupBy = QStringLiteral("type");
            store.saveFolderViewState(QStringLiteral("/mnt/Media/Photos"), st);
        }

        // Reopen DB to prove durability
        winex::SettingsStore reopened(db);
        QCOMPARE(reopened.theme(), QStringLiteral("light"));
        QCOMPARE(reopened.micaGlass(), true);
        QVERIFY(reopened.isPinned(tmp.path()));

        const auto loaded = reopened.folderViewState(QStringLiteral("/mnt/Media/Photos"));
        QCOMPARE(loaded.viewMode, QStringLiteral("large"));
        QCOMPARE(loaded.sortBy, QStringLiteral("modified"));
        QCOMPARE(loaded.sortAscending, false);
        QCOMPARE(loaded.groupBy, QStringLiteral("type"));
    }

    void recursiveSearchWithExtensionFilter() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        QVERIFY(QDir().mkpath(tmp.path() + QStringLiteral("/a/b")));

        for (const QString &rel : {QStringLiteral("/alpha.txt"), QStringLiteral("/a/report_01.md"), QStringLiteral("/a/b/report_02.txt")}) {
            QFile f(tmp.path() + rel);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("x");
        }

        winex::SearchEngine search;
        QVector<winex::FileEntry> found;
        connect(&search, &winex::SearchEngine::batchFound, &search, [&](quint64, const QVector<winex::FileEntry> &b) {
            found.append(b);
        });

        QSignalSpy finSpy(&search, &winex::SearchEngine::searchFinished);
        search.startSearch(tmp.path(), QStringLiteral("report ext:txt"), false);
        QVERIFY(finSpy.wait(5000));

        QCOMPARE(found.size(), 1);
        QCOMPARE(found.first().name, QStringLiteral("report_02.txt"));
    }
};

QTEST_MAIN(SettingsSearchTest)
#include "test_settings_search.moc"
