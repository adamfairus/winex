import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: root
    color: Theme.canvasBg

    property var recentList: []
    Component.onCompleted: recentList = Settings.recentFolders(12)

    Connections {
        target: Tabs
        function onActiveTabChanged() {
            if (Tabs.isHome) {
                root.recentList = Settings.recentFolders(12)
            }
        }
    }

    ScrollView {
        anchors.fill: parent
        anchors.margins: 22
        clip: true
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ScrollBar.vertical: FluentScrollBar {}

        Column {
            width: root.width - 44
            spacing: 24

            // Quick Access Pinned Folders
            Column {
                width: parent.width
                spacing: 12

                RowLayout {
                    width: parent.width
                    spacing: 8
                    Text {
                        text: "Quick access"
                        color: Theme.textPrimary
                        font.pixelSize: 14
                        font.weight: Font.DemiBold
                    }
                    Rectangle { Layout.fillWidth: true; height: 1; color: Theme.divider }
                }

                Flow {
                    width: parent.width
                    spacing: 10

                    Repeater {
                        model: Settings.pinnedFolders

                        Rectangle {
                            width: 220; height: 60
                            radius: Theme.radiusMedium
                            color: pinMa.containsMouse ? Theme.subtleHover : "transparent"
                            border.width: 1
                            border.color: pinMa.containsMouse ? Theme.strongBorder : Theme.border

                            RowLayout {
                                anchors.fill: parent
                                anchors.margins: 10
                                spacing: 10

                                FileIcon { iconKind: "folder"; width: 34; height: 34 }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Text {
                                        Layout.fillWidth: true
                                        text: {
                                            var p = modelData.split("/")
                                            return p[p.length - 1] || modelData
                                        }
                                        color: Theme.textPrimary
                                        font.pixelSize: 13
                                        font.weight: Font.Medium
                                        elide: Text.ElideRight
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        text: modelData
                                        color: Theme.textTertiary
                                        font.pixelSize: 11
                                        elide: Text.ElideMiddle
                                    }
                                }

                                FluentIcons { name: "pin"; width: 12; height: 12; color: Theme.textTertiary }
                            }

                            MouseArea {
                                id: pinMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: Tabs.navigate(modelData)
                            }
                        }
                    }
                }
            }

            // Recent Folders
            Column {
                width: parent.width
                spacing: 10
                visible: root.recentList.length > 0

                RowLayout {
                    width: parent.width
                    spacing: 8
                    Text {
                        text: "Recent folders"
                        color: Theme.textPrimary
                        font.pixelSize: 14
                        font.weight: Font.DemiBold
                    }
                    Rectangle { Layout.fillWidth: true; height: 1; color: Theme.divider }
                }

                Column {
                    width: parent.width
                    spacing: 2

                    Repeater {
                        model: root.recentList

                        Rectangle {
                            width: parent.width
                            height: 36
                            radius: Theme.radiusSmall
                            color: recMa.containsMouse ? Theme.subtleHover : "transparent"

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 10
                                spacing: 10

                                FileIcon { iconKind: "folder"; width: 18; height: 18 }
                                Text {
                                    text: {
                                        var p = modelData.split("/")
                                        return p[p.length - 1] || modelData
                                    }
                                    color: Theme.textPrimary
                                    font.pixelSize: 13
                                    Layout.preferredWidth: 220
                                    elide: Text.ElideRight
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: modelData
                                    color: Theme.textTertiary
                                    font.pixelSize: 11
                                    elide: Text.ElideMiddle
                                }
                            }

                            MouseArea {
                                id: recMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: Tabs.navigate(modelData)
                            }
                        }
                    }
                }
            }
        }
    }
}
