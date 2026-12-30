import QtQuick
import QtQuick.Controls

Popup {
    id: root
    padding: 4
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    background: Rectangle {
        color: Theme.flyoutBg
        radius: Theme.radiusLarge
        border.width: 1
        border.color: Theme.strongBorder
    }

    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; duration: 110 }
        NumberAnimation { property: "y"; from: root.y - 6; to: root.y; duration: 110; easing.type: Easing.OutCubic }
    }
}
