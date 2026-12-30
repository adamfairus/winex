#include "fs/DriveMonitor.h"

#include <QtTest>

using namespace winex;

// Sample output shape of `gio mount -li` while an MTP phone is connected.
static const char *kGioListing = R"(Drive(0): MidasForce SSD 128GB
  Type: GProxyDrive (GProxyVolumeMonitorUDisks2)
  Volume(0): Master
    Type: GProxyVolume (GProxyVolumeMonitorUDisks2)
    Mount(0): Master -> file:///mnt/Master
      Type: GProxyMount (GProxyVolumeMonitorUDisks2)
Drive(1): Pixel 8
  Type: GProxyDrive (GProxyVolumeMonitorMTP)
  Volume(0): Pixel 8
    Type: GProxyVolume (GProxyVolumeMonitorMTP)
    activation_root=mtp://USB%20Pixel_8/
    default_location=mtp://USB%20Pixel_8/
    Mount(0): Pixel 8 -> mtp://USB%20Pixel_8/
      Type: GProxyMount (GProxyVolumeMonitorMTP)
Drive(2): Tablet
  Type: GProxyDrive (GProxyVolumeMonitorMTP)
  Volume(0): Tablet
    Type: GProxyVolume (GProxyVolumeMonitorMTP)
    activation_root=mtp://TABLET_XYZ/
    default_location=mtp://TABLET_XYZ/
)";

class DriveMonitorTest : public QObject {
    Q_OBJECT

private slots:
    void parsesMountableMtpVolume() {
        const QVector<DriveInfo> drives = DriveMonitor::parseGvfsMtpListing(QString::fromUtf8(kGioListing));
        QCOMPARE(drives.size(), 2);

        const DriveInfo &phone = drives.at(0);
        QVERIFY(phone.isMtp);
        QVERIFY(phone.isRemovable);
        QCOMPARE(phone.fsType, QStringLiteral("MTP"));
        QCOMPARE(phone.name, QStringLiteral("Pixel 8"));
        QCOMPARE(phone.device, QStringLiteral("mtp://USB%20Pixel_8/"));
        QVERIFY(phone.isMounted);
        QVERIFY(phone.canEject);
    }

    void parsesUnmountedMtpVolume() {
        const QVector<DriveInfo> drives = DriveMonitor::parseGvfsMtpListing(QString::fromUtf8(kGioListing));
        QCOMPARE(drives.size(), 2);

        const DriveInfo &tablet = drives.at(1);
        QVERIFY(tablet.isMtp);
        QCOMPARE(tablet.name, QStringLiteral("Tablet"));
        QCOMPARE(tablet.device, QStringLiteral("mtp://TABLET_XYZ/"));
        QVERIFY(!tablet.isMounted);
        QVERIFY(!tablet.canEject);
        QVERIFY(tablet.mountPath.isEmpty());
    }

    void ignoresNonMtpVolumes() {
        const QVector<DriveInfo> drives = DriveMonitor::parseGvfsMtpListing(QString::fromUtf8(kGioListing));
        for (const DriveInfo &d : drives) {
            QVERIFY(d.isMtp);
            QVERIFY(!d.device.startsWith(QStringLiteral("file://")));
        }
    }

    void emptyListingYieldsNoDrives() {
        QVERIFY(DriveMonitor::parseGvfsMtpListing(QString()).isEmpty());
        QVERIFY(DriveMonitor::parseGvfsMtpListing(QStringLiteral("garbage\nnot a listing\n")).isEmpty());
    }
};

QTEST_MAIN(DriveMonitorTest)
#include "test_drive_monitor.moc"
