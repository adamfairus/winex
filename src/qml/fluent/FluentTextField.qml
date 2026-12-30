import QtQuick
import QtQuick.Controls

TextField {
    id: root
    color: Theme.textPrimary
    placeholderTextColor: Theme.textTertiary
    selectionColor: Theme.accent
    selectedTextColor: Theme.isDark ? "#000000" : "#FFFFFF"
    font.pixelSize: 13
    leftPadding: 10
    rightPadding: 10
    topPadding: 5
    bottomPadding: 5

    background: Rectangle {
        radius: Theme.radiusSmall
        color: root.activeFocus ? Theme.inputFocusBg : Theme.inputBg
        border.width: 1
        border.color: root.activeFocus ? Theme.accent : Theme.border

        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.leftMargin: 1
            anchors.rightMargin: 1
            height: root.activeFocus ? 2 : 1
            radius: 1
            color: root.activeFocus ? Theme.accent : Theme.strongBorder
        }
    }
}
