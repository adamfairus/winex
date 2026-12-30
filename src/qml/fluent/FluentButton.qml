import QtQuick

Rectangle {
    id: root
    property string iconName: ""
    property string text: ""
    property bool active: false
    property bool primary: false
    property bool danger: false
    property bool dropdown: false
    property string tooltipText: ""
    property bool enabledState: true
    property int iconSize: 15
    property int horizontalPadding: text.length > 0 ? 10 : 7

    signal clicked()

    implicitWidth: contentRow.implicitWidth + horizontalPadding * 2
    implicitHeight: 30
    radius: Theme.radiusSmall
    opacity: enabledState ? 1.0 : 0.42

    color: {
        if (primary) return mouseArea.pressed ? Qt.darker(Theme.accentButtonBg, 1.1) : (mouseArea.containsMouse ? Qt.lighter(Theme.accentButtonBg, 1.06) : Theme.accentButtonBg)
        if (danger) return mouseArea.pressed ? Qt.darker(Theme.dangerBg, 1.1) : (mouseArea.containsMouse ? Theme.dangerHoverBg : Theme.dangerBg)
        if (active) return mouseArea.containsMouse ? Theme.selectedHoverBg : Theme.selectedBg
        if (!enabledState) return "transparent"
        if (mouseArea.pressed) return Theme.subtlePressed
        if (mouseArea.containsMouse) return Theme.subtleHover
        return "transparent"
    }

    border.width: (primary || active) ? 1 : 0
    border.color: primary ? Qt.rgba(1, 1, 1, 0.12) : Theme.border

    Behavior on color { ColorAnimation { duration: 90 } }

    Row {
        id: contentRow
        anchors.centerIn: parent
        spacing: 6

        FluentIcons {
            visible: root.iconName.length > 0
            name: root.iconName
            width: root.iconSize
            height: root.iconSize
            anchors.verticalCenter: parent.verticalCenter
            color: root.primary ? Theme.accentButtonText : (root.danger ? "#FFFFFF" : Theme.textPrimary)
        }

        Text {
            visible: root.text.length > 0
            text: root.text
            color: root.primary ? Theme.accentButtonText : (root.danger ? "#FFFFFF" : Theme.textPrimary)
            font.pixelSize: 13
            font.weight: root.primary ? Font.DemiBold : Font.Normal
            anchors.verticalCenter: parent.verticalCenter
        }

        FluentIcons {
            visible: root.dropdown
            name: "chevron_down"
            width: 11
            height: 11
            anchors.verticalCenter: parent.verticalCenter
            color: root.primary ? Theme.accentButtonText : Theme.textSecondary
        }
    }

    MouseArea {
        id: mouseArea
        anchors.fill: parent
        hoverEnabled: true
        enabled: root.enabledState
        cursorShape: Qt.PointingHandCursor
        onClicked: root.clicked()
    }
}
