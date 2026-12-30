#include <QFileInfo>
#include <QImage>
#include <QProcess>
#include <QTemporaryDir>
#include <QtTest>

class SmokeTest : public QObject {
    Q_OBJECT

private slots:
    void launchesAndCapturesWindow() {
        const QString exe = qEnvironmentVariable("WINEX_BIN");
        QVERIFY2(!exe.isEmpty(), "WINEX_BIN not set");
        QVERIFY2(QFileInfo::exists(exe), qPrintable(exe));

        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString shot = tmp.path() + QStringLiteral("/smoke.png");

        QProcess proc;
        proc.start(exe, {QStringLiteral("--screenshot"), shot});
        QVERIFY2(proc.waitForFinished(15000), "winex launch timed out");
        QCOMPARE(proc.exitStatus(), QProcess::NormalExit);
        QCOMPARE(proc.exitCode(), 0);

        QFileInfo fi(shot);
        QVERIFY2(fi.exists() && fi.size() > 1024, qPrintable("Screenshot missing/empty: " + shot));
        const QImage img(shot);
        QVERIFY2(!img.isNull(), "Screenshot is not a valid image");
        QVERIFY(img.width() >= 640);
        QVERIFY(img.height() >= 320);
    }
};

QTEST_MAIN(SmokeTest)
#include "test_smoke.moc"
