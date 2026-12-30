import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root
    visible: FileOps.busy
    width: 420
    height: 144
    radius: Theme.radiusLarge
    color: Theme.dialogBg
    border.width: 1
    border.color: Theme.strongBorder

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            Text {
                Layout.fillWidth: true
                text: FileOps.operationTitle + (FileOps.paused ? " (Paused)" : "")
                color: Theme.textPrimary
                font.pixelSize: 14
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }
            FluentButton {
                text: FileOps.paused ? "Resume" : "Pause"
                onClicked: FileOps.togglePause()
            }
            FluentButton {
                iconName: "close"
                width: 28; height: 28
                onClicked: FileOps.cancelCurrent()
            }
        }

        Text {
            Layout.fillWidth: true
            text: "Item: " + FileOps.currentFile
            color: Theme.textSecondary
            font.pixelSize: 12
            elide: Text.ElideMiddle
        }

        // Windows 11 progress bar
        Rectangle {
            Layout.fillWidth: true
            height: 8
            radius: 4
            color: Theme.isDark ? "#3A3A3A" : "#E0E0E0"
            clip: true

            Rectangle {
                width: Math.max(8, parent.width * FileOps.progress)
                height: parent.height
                radius: 4
                color: FileOps.paused ? "#F59E0B" : Theme.accent
                Behavior on width { NumberAnimation { duration: 90 } }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Text {
                text: FileOps.itemsDone + " / " + FileOps.itemsTotal + " items" + (FileOps.speedText ? ("  |  " + FileOps.speedText) : "")
                color: Theme.textSecondary
                font.pixelSize: 11
            }
            Item { Layout.fillWidth: true }
            Text {
                text: FileOps.etaText
                color: Theme.textTertiary
                font.pixelSize: 11
            }
        }
    }
}
