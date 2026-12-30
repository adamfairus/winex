import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: root
    visible: FileOps.conflictPending
    modal: true
    anchors.centerIn: Overlay.overlay
    width: 460
    padding: 20
    closePolicy: Popup.NoAutoClose
    onVisibleChanged: {
        if (visible) applyAllBox.checked = false
    }

    background: Rectangle {
        color: Theme.dialogBg
        radius: Theme.radiusLarge
        border.width: 1
        border.color: Theme.strongBorder
    }

    ColumnLayout {
        width: parent.width
        spacing: 14

        Text {
            text: "Replace or Skip Files"
            color: Theme.textPrimary
            font.pixelSize: 16
            font.weight: Font.DemiBold
        }

        Text {
            Layout.fillWidth: true
            text: "The destination already has an item at:\n" + FileOps.conflictDest
            color: Theme.textSecondary
            font.pixelSize: 13
            wrapMode: Text.WrapAnywhere
        }

        CheckBox {
            id: applyAllBox
            text: "Do this for all current conflicts"
            contentItem: Text {
                text: applyAllBox.text
                color: Theme.textPrimary
                font.pixelSize: 13
                leftPadding: applyAllBox.indicator.width + 8
                verticalAlignment: Text.AlignVCenter
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 8

            FluentButton {
                Layout.fillWidth: true
                text: "Replace the file in the destination"
                primary: true
                onClicked: FileOps.resolveConflict("replace", applyAllBox.checked)
            }
            FluentButton {
                Layout.fillWidth: true
                text: "Skip this file"
                onClicked: FileOps.resolveConflict("skip", applyAllBox.checked)
            }
            FluentButton {
                Layout.fillWidth: true
                text: "Keep both files (rename copy)"
                onClicked: FileOps.resolveConflict("keep_both", applyAllBox.checked)
            }
            FluentButton {
                Layout.fillWidth: true
                text: "Cancel operation"
                onClicked: FileOps.resolveConflict("cancel", true)
            }
        }
    }
}
