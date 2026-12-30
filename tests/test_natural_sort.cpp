#include "core/NaturalSort.h"

#include <QtTest>
#include <algorithm>

class NaturalSortTest : public QObject {
    Q_OBJECT

private slots:
    void numericOrdering() {
        QStringList items = {
            QStringLiteral("file10.txt"),
            QStringLiteral("file2.txt"),
            QStringLiteral("file1.txt"),
            QStringLiteral("file20.txt"),
            QStringLiteral("file3.txt"),
        };
        std::sort(items.begin(), items.end(), [](const QString &a, const QString &b) {
            return winex::naturalCompare(a, b) < 0;
        });
        const QStringList expected = {
            QStringLiteral("file1.txt"),
            QStringLiteral("file2.txt"),
            QStringLiteral("file3.txt"),
            QStringLiteral("file10.txt"),
            QStringLiteral("file20.txt"),
        };
        QCOMPARE(items, expected);
    }

    void caseInsensitiveAndTieBreak() {
        QVERIFY(winex::naturalCompare(QStringLiteral("alpha"), QStringLiteral("Beta")) < 0);
        QVERIFY(winex::naturalCompare(QStringLiteral("IMG_001.jpg"), QStringLiteral("img_2.jpg")) < 0);
        QVERIFY(winex::naturalCompare(QStringLiteral("01.png"), QStringLiteral("1.png")) < 0);
        QCOMPARE(winex::naturalCompare(QStringLiteral("same.txt"), QStringLiteral("same.txt")), 0);
    }

    void multiSegmentNumbers() {
        QVERIFY(winex::naturalCompare(QStringLiteral("v1.2.10"), QStringLiteral("v1.10.2")) < 0);
        QVERIFY(winex::naturalCompare(QStringLiteral("2026-11-2"), QStringLiteral("2026-11-10")) < 0);
    }
};

QTEST_MAIN(NaturalSortTest)
#include "test_natural_sort.moc"
