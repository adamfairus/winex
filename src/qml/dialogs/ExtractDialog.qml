import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: root
    modal: true
    anchors.centerIn: Overlay.overlay
    width: 480
    height: 248
    padding: 0
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    property string archivePath: ""
    property bool openWhenDone: true

    function openForArchive(path) {
        if (!path) return
        archivePath = path
        destField.text = Archives.defaultExtractDir(path)
        openWhenDone = true
        open()
        destField.forceActiveFocus()
        destField.selectAll()
    }

    background: Rectangle {
        color: Theme.dialogBg
        radius: Theme.radiusLarge
        border.width: 1
        border.color: Theme.strongBorder
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Title bar
        Rectangle {
            Layout.fillWidth: true
            height: 44
            color: Theme.tabBarBg
            radius: Theme.radiusLarge
            Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom; height: 8; color: Theme.tabBarBg }
            Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom; height: 1; color: Theme.divider }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 8
                spacing: 8

                FluentIcons { name: "archive"; width: 16; height: 16; color: Theme.accent }
                Text {
                    Layout.fillWidth: true
                    text: "Extract Compressed (Zipped) Folders"
                    color: Theme.textPrimary
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }
                FluentButton { iconName: "close"; iconSize: 11; width: 28; height: 28; onClicked: root.close() }
            }
        }

        // Body
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: 18
            spacing: 12

            Text {
                Layout.fillWidth: true
                text: "Files will be extracted to this folder:"
                color: Theme.textPrimary
                font.pixelSize: 13
            }

            FluentTextField {
                id: destField
                Layout.fillWidth: true
                Layout.preferredHeight: 34
                onAccepted: {
                    Archives.extractArchive(root.archivePath, destField.text, root.openWhenDone)
                    root.close()
                }
            }

            Row {
                spacing: 8
                Rectangle {
                    width: 16; height: 16; radius: 3
                    anchors.verticalCenter: parent.verticalCenter
                    color: root.openWhenDone ? Theme.accent : "transparent"
                    border.width: 1
                    border.color: root.openWhenDone ? Theme.accent : Theme.strongBorder
                    FluentIcons {
                        anchors.centerIn: parent
                        visible: root.openWhenDone
                        name: "check"
                        width: 11; height: 11
                        color: Theme.isDark ? "#000000" : "#FFFFFF"
                        strokeWidth: 2.0
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.openWhenDone = !root.openWhenDone
                    }
                }
                Text {
                    text: "Show extracted files when complete"
                    color: Theme.textPrimary
                    font.pixelSize: 12
                    anchors.verticalCenter: parent.verticalCenter
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.openWhenDone = !root.openWhenDone
                    }
                }
            }
        }

        // Footer
        Rectangle {
            Layout.fillWidth: true
            height: 52
            color: Theme.tabBarBg
            Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; height: 1; color: Theme.divider }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 14
                spacing: 8
                Item { Layout.fillWidth: true }
                FluentButton {
                    text: "Extract"
                    primary: true
                    width: 96
                    enabledState: destField.text.trim().length > 0
                    onClicked: {
                        Archives.extractArchive(root.archivePath, destField.text, root.openWhenDone)
                        root.close()
                    }
                }
                FluentButton {
                    text: "Cancel"
                    width: 82
                    onClicked: root.close()
                }
            }
        }
    }
}
