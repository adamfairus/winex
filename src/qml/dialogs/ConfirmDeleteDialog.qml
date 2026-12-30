import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: root
    modal: true
    anchors.centerIn: Overlay.overlay
    width: 420
    padding: 20
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    property var targetPaths: []
    signal confirmed(var paths)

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
            text: "Delete permanently?"
            color: Theme.textPrimary
            font.pixelSize: 16
            font.weight: Font.DemiBold
        }

        Text {
            Layout.fillWidth: true
            text: targetPaths.length === 1
                ? ("Are you sure you want to permanently delete this item?\n" + targetPaths[0])
                : ("Are you sure you want to permanently delete these " + targetPaths.length + " items? This cannot be undone.")
            color: Theme.textSecondary
            font.pixelSize: 13
            wrapMode: Text.WrapAnywhere
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Item { Layout.fillWidth: true }
            FluentButton { text: "Cancel"; width: 92; onClicked: root.close() }
            FluentButton {
                text: "Delete"
                danger: true
                width: 92
                onClicked: {
                    var p = root.targetPaths
                    root.close()
                    root.confirmed(p)
                }
            }
        }
    }
}
