import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: root
    color: Theme.sidebarBg

    property int metaRev: 0
    readonly property var selectedItem: (metaRev >= 0 && Tabs.fileModel.selectedCount === 1) ? Tabs.fileModel.primarySelectedItem() : ({})
    readonly property bool hasSingle: Tabs.fileModel.selectedCount === 1 && selectedItem.path !== undefined

    Connections {
        target: Tabs.fileModel
        function onDataChanged() { root.metaRev++ }
        function onModelStatsChanged() { root.metaRev++ }
    }

    Rectangle {
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        width: 1
        color: Theme.divider
    }

    ScrollView {
        anchors.fill: parent
        anchors.margins: 16
        clip: true
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ScrollBar.vertical: FluentScrollBar {}

        Column {
            width: root.width - 32
            spacing: 14

            // Preview area
            Rectangle {
                width: parent.width
                height: 170
                radius: Theme.radiusLarge
                color: Theme.cardBg
                border.width: 1
                border.color: Theme.border

                Image {
                    id: previewImg
                    anchors.fill: parent
                    anchors.margins: 10
                    visible: root.hasSingle && !!root.selectedItem.hasThumbnail && status === Image.Ready && implicitWidth > 0
                    source: (root.hasSingle && !!root.selectedItem.hasThumbnail) ? (root.selectedItem.thumbnailUrl + "&s=320") : ""
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                    cache: true
                    smooth: true
                    mipmap: true
                }

                FileIcon {
                    anchors.centerIn: parent
                    visible: root.hasSingle && !previewImg.visible
                    width: 84; height: 84
                    iconKind: root.hasSingle ? root.selectedItem.iconKind : "folder"
                    extension: root.hasSingle ? root.selectedItem.extension : ""
                }

                Column {
                    anchors.centerIn: parent
                    spacing: 8
                    visible: !root.hasSingle

                    FileIcon {
                        anchors.horizontalCenter: parent.horizontalCenter
                        iconKind: "folder"
                        width: 56; height: 56
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: Tabs.fileModel.selectedCount > 1
                            ? (Tabs.fileModel.selectedCount + " items selected")
                            : Tabs.currentTitle
                        color: Theme.textSecondary
                        font.pixelSize: 13
                    }
                }
            }

            // Title & type
            Column {
                width: parent.width
                spacing: 4
                visible: root.hasSingle

                Text {
                    width: parent.width
                    text: root.selectedItem.name || ""
                    color: Theme.textPrimary
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                    wrapMode: Text.WrapAnywhere
                }
                Text {
                    width: parent.width
                    text: root.selectedItem.typeDescription || ""
                    color: Theme.textSecondary
                    font.pixelSize: 12
                }
            }

            Rectangle { width: parent.width; height: 1; color: Theme.divider; visible: root.hasSingle }

            // Metadata key-value rows
            Column {
                width: parent.width
                spacing: 10
                visible: root.hasSingle

                component MetaRow: Column {
                    property string label: ""
                    property string value: ""
                    width: parent.width
                    spacing: 2
                    visible: value.length > 0
                    Text { text: label; color: Theme.textTertiary; font.pixelSize: 11 }
                    Text { text: value; color: Theme.textPrimary; font.pixelSize: 13; width: parent.width; wrapMode: Text.WrapAnywhere }
                }

                MetaRow { label: "Size"; value: root.selectedItem.sizeText || (root.selectedItem.isDir ? "Folder" : "") }
                MetaRow { label: "Date modified"; value: root.selectedItem.modifiedText || "" }
                MetaRow { label: "Date taken"; value: root.selectedItem.dateTakenText || "" }
                MetaRow { label: "Media created"; value: root.selectedItem.mediaCreatedText || "" }
                MetaRow { label: "Tags"; value: root.selectedItem.tags || "" }
                MetaRow { label: "Contributing artists"; value: root.selectedItem.artists || "" }
                MetaRow { label: "Year"; value: root.selectedItem.year || "" }
                MetaRow { label: "Genre"; value: root.selectedItem.genre || "" }
                MetaRow { label: "Length"; value: root.selectedItem.durationText || "" }
                MetaRow { label: "Dimensions"; value: root.selectedItem.dimensions || "" }
                MetaRow { label: "Permissions"; value: root.selectedItem.permissionsText || "" }
                MetaRow { label: "Location"; value: root.selectedItem.path || "" }
            }

            // Multi-select summary
            Column {
                width: parent.width
                spacing: 6
                visible: Tabs.fileModel.selectedCount > 1

                Text {
                    text: "Total size: " + Tabs.fileModel.selectedBytesText
                    color: Theme.textPrimary
                    font.pixelSize: 13
                }
            }
        }
    }
}
