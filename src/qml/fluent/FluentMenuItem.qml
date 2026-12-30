import QtQuick

Rectangle {
    id: root
    property string text: ""
    property string shortcutText: ""
    property string iconName: ""
    property bool checked: false
    property bool enabledState: true
    property bool danger: false

    signal triggered()

    implicitWidth: 210
    implicitHeight: 32
    radius: Theme.radiusSmall
    opacity: enabledState ? 1.0 : 0.4
    color: {
        if (!enabledState) return "transparent"
        if (ma.pressed) return Theme.subtlePressed
        if (ma.containsMouse) return Theme.subtleHover
        return "transparent"
    }

    Row {
        anchors.fill: parent
        anchors.leftMargin: 10
        anchors.rightMargin: 10
        spacing: 10

        Item {
            width: 16; height: 16
            anchors.verticalCenter: parent.verticalCenter

            FluentIcons {
                anchors.fill: parent
                visible: root.checked || root.iconName.length > 0
                name: root.checked ? "check" : root.iconName
                color: root.danger ? Theme.driveLowSpace : (root.checked ? Theme.accent : Theme.textPrimary)
            }
        }

        Text {
            text: root.text
            color: root.danger ? Theme.driveLowSpace : Theme.textPrimary
            font.pixelSize: 13
            elide: Text.ElideRight
            width: parent.width - 16 - (shortcutLbl.visible ? shortcutLbl.implicitWidth + 16 : 0) - 10
            anchors.verticalCenter: parent.verticalCenter
        }

        Text {
            id: shortcutLbl
            visible: root.shortcutText.length > 0
            text: root.shortcutText
            color: Theme.textTertiary
            font.pixelSize: 11
            anchors.verticalCenter: parent.verticalCenter
        }
    }

    MouseArea {
        id: ma
        anchors.fill: parent
        hoverEnabled: true
        enabled: root.enabledState
        cursorShape: Qt.PointingHandCursor
        onClicked: root.triggered()
    }
}
