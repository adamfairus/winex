import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: root
    modal: true
    anchors.centerIn: Overlay.overlay
    width: 440
    padding: 20
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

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
            text: "Customize this folder"
            color: Theme.textPrimary
            font.pixelSize: 16
            font.weight: Font.DemiBold
        }

        Text {
            Layout.fillWidth: true
            text: "Quick templates for \"" + Tabs.currentTitle + "\" (saved per folder):"
            color: Theme.textSecondary
            font.pixelSize: 12
            elide: Text.ElideRight
        }

        // One-click Windows Explorer folder optimization presets
        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            FluentButton {
                Layout.fillWidth: true
                text: "General"
                onClicked: {
                    Tabs.fileModel.extraColumns = []
                    Tabs.fileModel.groupBy = "none"
                    Tabs.fileModel.sortBy = "name"
                    Tabs.fileModel.sortAscending = true
                }
            }
            FluentButton {
                Layout.fillWidth: true
                text: "Pictures (Tags)"
                onClicked: {
                    Tabs.fileModel.extraColumns = ["tags", "date_taken", "dimensions"]
                    Tabs.fileModel.groupBy = "tags"
                    Tabs.fileModel.sortBy = "date_taken"
                    Tabs.fileModel.sortAscending = true
                }
            }
            FluentButton {
                Layout.fillWidth: true
                text: "Videos (Media)"
                onClicked: {
                    Tabs.fileModel.extraColumns = ["media_created", "tags", "year", "length"]
                    Tabs.fileModel.groupBy = "tags"
                    Tabs.fileModel.sortBy = "media_created"
                    Tabs.fileModel.sortAscending = true
                }
            }
        }

        Rectangle { Layout.fillWidth: true; height: 1; color: Theme.divider }

        Text {
            text: "Visible metadata columns (Details view):"
            color: Theme.textSecondary
            font.pixelSize: 12
        }

        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 12
            rowSpacing: 4

            Repeater {
                model: [
                    { key: "tags", label: "Tags" },
                    { key: "date_taken", label: "Date taken" },
                    { key: "media_created", label: "Media created" },
                    { key: "year", label: "Year" },
                    { key: "artists", label: "Contributing artists" },
                    { key: "genre", label: "Genre" },
                    { key: "length", label: "Length" },
                    { key: "dimensions", label: "Dimensions" },
                    { key: "title", label: "Title" }
                ]

                Rectangle {
                    Layout.fillWidth: true
                    height: 30
                    radius: Theme.radiusSmall
                    color: cMa.containsMouse ? Theme.subtleHover : "transparent"
                    readonly property bool isOn: Tabs.fileModel.hasExtraColumn(modelData.key) && Tabs.fileModel.activeColumns.length > 0

                    Row {
                        anchors.fill: parent
                        anchors.leftMargin: 6
                        spacing: 8
                        Rectangle {
                            width: 16; height: 16; radius: 3
                            anchors.verticalCenter: parent.verticalCenter
                            color: isOn ? Theme.accent : "transparent"
                            border.width: 1
                            border.color: isOn ? Theme.accent : Theme.strongBorder
                            FluentIcons {
                                anchors.centerIn: parent; visible: isOn
                                name: "check"; width: 11; height: 11
                                color: Theme.isDark ? "#000000" : "#FFFFFF"; strokeWidth: 2.0
                            }
                        }
                        Text {
                            text: modelData.label
                            color: Theme.textPrimary
                            font.pixelSize: 12
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }

                    MouseArea {
                        id: cMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onClicked: Tabs.fileModel.toggleExtraColumn(modelData.key)
                    }
                }
            }
        }

        Rectangle { Layout.fillWidth: true; height: 1; color: Theme.divider }

        RowLayout {
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            FluentButton { text: "Done"; primary: true; width: 88; onClicked: root.close() }
        }
    }
}
