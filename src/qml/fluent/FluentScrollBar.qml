import QtQuick
import QtQuick.Controls

ScrollBar {
    id: control
    hoverEnabled: true
    active: hovered || pressed
    orientation: Qt.Vertical
    implicitWidth: hovered || pressed ? 10 : 6
    padding: 2

    Behavior on implicitWidth { NumberAnimation { duration: 120 } }

    contentItem: Rectangle {
        radius: width / 2
        color: control.pressed
            ? Theme.textSecondary
            : (control.hovered ? Theme.textTertiary : Qt.rgba(Theme.textTertiary.r, Theme.textTertiary.g, Theme.textTertiary.b, 0.55))
        opacity: control.size < 1.0 ? 1.0 : 0.0
    }

    background: Rectangle {
        color: "transparent"
    }
}
