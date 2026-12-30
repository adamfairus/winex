import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root
    property string statusMessage: ""
    property int trashCount: 0
    height: Theme.statusBarHeight
    color: Theme.statusBarBg

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: 1
        color: Theme.divider
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 8
        spacing: 12

        Text {
            text: {
                if (Tabs.isLoading) return "Loading..."
                if (Tabs.isThisPc) return Drives.drives.length + " drives"
                if (Tabs.isTrash) return root.trashCount + " items in Recycle Bin"
                return Tabs.fileModel.totalCount + (Tabs.fileModel.totalCount === 1 ? " item" : " items")
            }
            color: Theme.textSecondary
            font.pixelSize: 11
        }

        Rectangle {
            visible: Tabs.fileModel.selectedCount > 0
            width: 1; height: 12; color: Theme.divider
        }

        Text {
            visible: Tabs.fileModel.selectedCount > 0
            text: {
                var c = Tabs.fileModel.selectedCount
                var sz = Tabs.fileModel.selectedBytesText
                return c + (c === 1 ? " item selected" : " items selected") + (Tabs.fileModel.selectedBytes > 0 ? ("   " + sz) : "")
            }
            color: Theme.textSecondary
            font.pixelSize: 11
        }

        Text {
            visible: root.statusMessage.length > 0
            text: "|  " + root.statusMessage
            color: Theme.accent
            font.pixelSize: 11
            elide: Text.ElideRight
            Layout.fillWidth: true
        }

        Item { Layout.fillWidth: true; visible: root.statusMessage.length === 0 }

        // Windows 11 bottom-right quick view toggles (Details / Large Icons)
        Row {
            spacing: 2
            visible: !Tabs.isVirtualPage

            FluentButton {
                iconName: "view_list"
                iconSize: 13
                width: 24; height: 22
                active: Tabs.viewMode === "details"
                onClicked: Tabs.viewMode = "details"
            }
            FluentButton {
                iconName: "view_grid"
                iconSize: 13
                width: 24; height: 22
                active: Tabs.viewMode !== "details"
                onClicked: Tabs.viewMode = "large"
            }
        }
    }
}
