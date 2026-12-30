import QtQuick

// Crisp vector Fluent 2 UI glyphs rendered via Canvas so icons look identical
// on every Linux desktop / Hyprland setup without relying on external icon fonts.
Item {
    id: root
    property string name: ""
    property color color: Theme.textPrimary
    property real strokeWidth: 1.5
    implicitWidth: 16
    implicitHeight: 16

    onNameChanged: canvas.requestPaint()
    onColorChanged: canvas.requestPaint()
    onWidthChanged: canvas.requestPaint()
    onHeightChanged: canvas.requestPaint()
    onVisibleChanged: if (visible) canvas.requestPaint()

    Canvas {
        id: canvas
        anchors.fill: parent

        onPaint: {
            var ctx = getContext("2d")
            ctx.reset()
            ctx.clearRect(0, 0, width, height)
            var w = width
            var h = height
            var s = Math.min(w, h)
            var u = s / 16.0
            ctx.strokeStyle = root.color
            ctx.fillStyle = root.color
            ctx.lineWidth = Math.max(1.2, root.strokeWidth * u)
            ctx.lineCap = "round"
            ctx.lineJoin = "round"

            var n = root.name
            if (n === "back") {
                ctx.beginPath()
                ctx.moveTo(13*u, 8*u); ctx.lineTo(3.5*u, 8*u)
                ctx.moveTo(7.5*u, 3.8*u); ctx.lineTo(3.2*u, 8*u); ctx.lineTo(7.5*u, 12.2*u)
                ctx.stroke()
            } else if (n === "forward") {
                ctx.beginPath()
                ctx.moveTo(3*u, 8*u); ctx.lineTo(12.5*u, 8*u)
                ctx.moveTo(8.5*u, 3.8*u); ctx.lineTo(12.8*u, 8*u); ctx.lineTo(8.5*u, 12.2*u)
                ctx.stroke()
            } else if (n === "up") {
                ctx.beginPath()
                ctx.moveTo(8*u, 13*u); ctx.lineTo(8*u, 3.5*u)
                ctx.moveTo(3.8*u, 7.5*u); ctx.lineTo(8*u, 3.2*u); ctx.lineTo(12.2*u, 7.5*u)
                ctx.stroke()
            } else if (n === "refresh") {
                ctx.beginPath()
                ctx.arc(8*u, 8*u, 4.8*u, -0.35*Math.PI, 1.35*Math.PI, false)
                ctx.stroke()
                ctx.beginPath()
                ctx.moveTo(11.8*u, 2.5*u); ctx.lineTo(12.5*u, 5.8*u); ctx.lineTo(9.2*u, 5.8*u)
                ctx.stroke()
            } else if (n === "search") {
                ctx.beginPath()
                ctx.arc(7*u, 7*u, 4.2*u, 0, Math.PI * 2)
                ctx.stroke()
                ctx.beginPath()
                ctx.moveTo(10.2*u, 10.2*u); ctx.lineTo(13.5*u, 13.5*u)
                ctx.stroke()
            } else if (n === "plus") {
                ctx.beginPath()
                ctx.moveTo(8*u, 3*u); ctx.lineTo(8*u, 13*u)
                ctx.moveTo(3*u, 8*u); ctx.lineTo(13*u, 8*u)
                ctx.stroke()
            } else if (n === "close") {
                ctx.beginPath()
                ctx.moveTo(4*u, 4*u); ctx.lineTo(12*u, 12*u)
                ctx.moveTo(12*u, 4*u); ctx.lineTo(4*u, 12*u)
                ctx.stroke()
            } else if (n === "minimize") {
                ctx.beginPath()
                ctx.moveTo(3*u, 8.5*u); ctx.lineTo(13*u, 8.5*u)
                ctx.stroke()
            } else if (n === "maximize") {
                ctx.strokeRect(3.5*u, 3.5*u, 9*u, 9*u)
            } else if (n === "chevron_right") {
                ctx.beginPath()
                ctx.moveTo(6*u, 4*u); ctx.lineTo(10.2*u, 8*u); ctx.lineTo(6*u, 12*u)
                ctx.stroke()
            } else if (n === "chevron_down") {
                ctx.beginPath()
                ctx.moveTo(4*u, 6*u); ctx.lineTo(8*u, 10.2*u); ctx.lineTo(12*u, 6*u)
                ctx.stroke()
            } else if (n === "chevron_up") {
                ctx.beginPath()
                ctx.moveTo(4*u, 10*u); ctx.lineTo(8*u, 5.8*u); ctx.lineTo(12*u, 10*u)
                ctx.stroke()
            } else if (n === "cut") {
                ctx.beginPath()
                ctx.arc(4.8*u, 11.8*u, 2*u, 0, Math.PI * 2)
                ctx.stroke()
                ctx.beginPath()
                ctx.arc(11.2*u, 11.8*u, 2*u, 0, Math.PI * 2)
                ctx.stroke()
                ctx.beginPath()
                ctx.moveTo(6.1*u, 10.2*u); ctx.lineTo(11.5*u, 2.8*u)
                ctx.moveTo(9.9*u, 10.2*u); ctx.lineTo(4.5*u, 2.8*u)
                ctx.stroke()
            } else if (n === "copy") {
                ctx.strokeRect(5.5*u, 4.5*u, 7.5*u, 9*u)
                ctx.beginPath()
                ctx.moveTo(5.5*u, 11.5*u); ctx.lineTo(3.2*u, 11.5*u); ctx.lineTo(3.2*u, 2.5*u); ctx.lineTo(10.5*u, 2.5*u); ctx.lineTo(10.5*u, 4.5*u)
                ctx.stroke()
            } else if (n === "paste") {
                ctx.strokeRect(3.5*u, 3.8*u, 9*u, 10.2*u)
                ctx.strokeRect(5.8*u, 2.2*u, 4.4*u, 2.2*u)
                ctx.beginPath()
                ctx.moveTo(5.8*u, 7.8*u); ctx.lineTo(10.2*u, 7.8*u)
                ctx.moveTo(5.8*u, 10.5*u); ctx.lineTo(10.2*u, 10.5*u)
                ctx.stroke()
            } else if (n === "rename") {
                ctx.strokeRect(2.2*u, 4.5*u, 11.6*u, 7*u)
                ctx.beginPath()
                ctx.moveTo(10.5*u, 2.4*u); ctx.lineTo(10.5*u, 13.6*u)
                ctx.moveTo(9*u, 2.4*u); ctx.lineTo(12*u, 2.4*u)
                ctx.moveTo(9*u, 13.6*u); ctx.lineTo(12*u, 13.6*u)
                ctx.stroke()
            } else if (n === "delete") {
                ctx.beginPath()
                ctx.moveTo(2.8*u, 4.5*u); ctx.lineTo(13.2*u, 4.5*u)
                ctx.moveTo(6*u, 4.5*u); ctx.lineTo(6*u, 2.8*u); ctx.lineTo(10*u, 2.8*u); ctx.lineTo(10*u, 4.5*u)
                ctx.moveTo(4.2*u, 4.5*u); ctx.lineTo(4.8*u, 13.5*u); ctx.lineTo(11.2*u, 13.5*u); ctx.lineTo(11.8*u, 4.5*u)
                ctx.moveTo(6.8*u, 7*u); ctx.lineTo(6.8*u, 11*u)
                ctx.moveTo(9.2*u, 7*u); ctx.lineTo(9.2*u, 11*u)
                ctx.stroke()
            } else if (n === "sort") {
                ctx.beginPath()
                ctx.moveTo(5.5*u, 3*u); ctx.lineTo(5.5*u, 13*u)
                ctx.moveTo(3.2*u, 5.5*u); ctx.lineTo(5.5*u, 3*u); ctx.lineTo(7.8*u, 5.5*u)
                ctx.moveTo(10.5*u, 13*u); ctx.lineTo(10.5*u, 3*u)
                ctx.moveTo(8.2*u, 10.5*u); ctx.lineTo(10.5*u, 13*u); ctx.lineTo(12.8*u, 10.5*u)
                ctx.stroke()
            } else if (n === "view_list" || n === "view") {
                ctx.beginPath()
                ctx.moveTo(2.8*u, 4*u); ctx.lineTo(13.2*u, 4*u)
                ctx.moveTo(2.8*u, 8*u); ctx.lineTo(13.2*u, 8*u)
                ctx.moveTo(2.8*u, 12*u); ctx.lineTo(13.2*u, 12*u)
                ctx.stroke()
            } else if (n === "view_grid") {
                ctx.strokeRect(2.8*u, 2.8*u, 4.2*u, 4.2*u)
                ctx.strokeRect(9*u, 2.8*u, 4.2*u, 4.2*u)
                ctx.strokeRect(2.8*u, 9*u, 4.2*u, 4.2*u)
                ctx.strokeRect(9*u, 9*u, 4.2*u, 4.2*u)
            } else if (n === "details_pane") {
                ctx.strokeRect(2.2*u, 3*u, 11.6*u, 10*u)
                ctx.beginPath()
                ctx.moveTo(9.5*u, 3*u); ctx.lineTo(9.5*u, 13*u)
                ctx.stroke()
            } else if (n === "more") {
                var r = 1.15 * u
                ctx.beginPath(); ctx.arc(3.5*u, 8*u, r, 0, Math.PI*2); ctx.fill()
                ctx.beginPath(); ctx.arc(8*u, 8*u, r, 0, Math.PI*2); ctx.fill()
                ctx.beginPath(); ctx.arc(12.5*u, 8*u, r, 0, Math.PI*2); ctx.fill()
            } else if (n === "home") {
                ctx.beginPath()
                ctx.moveTo(2.5*u, 7.8*u); ctx.lineTo(8*u, 2.8*u); ctx.lineTo(13.5*u, 7.8*u)
                ctx.moveTo(4*u, 6.8*u); ctx.lineTo(4*u, 13.2*u); ctx.lineTo(12*u, 13.2*u); ctx.lineTo(12*u, 6.8*u)
                ctx.stroke()
            } else if (n === "pc") {
                ctx.strokeRect(2.5*u, 3*u, 11*u, 7.6*u)
                ctx.beginPath()
                ctx.moveTo(6.2*u, 10.6*u); ctx.lineTo(5.6*u, 13.2*u)
                ctx.moveTo(9.8*u, 10.6*u); ctx.lineTo(10.4*u, 13.2*u)
                ctx.moveTo(4.5*u, 13.2*u); ctx.lineTo(11.5*u, 13.2*u)
                ctx.stroke()
            } else if (n === "pin") {
                ctx.beginPath()
                ctx.moveTo(5.5*u, 3*u); ctx.lineTo(10.5*u, 3*u)
                ctx.lineTo(9.8*u, 8.2*u); ctx.lineTo(12*u, 9.8*u); ctx.lineTo(4*u, 9.8*u); ctx.lineTo(6.2*u, 8.2*u); ctx.closePath()
                ctx.stroke()
                ctx.beginPath()
                ctx.moveTo(8*u, 9.8*u); ctx.lineTo(8*u, 13.8*u)
                ctx.stroke()
            } else if (n === "undo") {
                ctx.beginPath()
                ctx.moveTo(4*u, 6*u); ctx.lineTo(10*u, 6*u)
                ctx.arc(10*u, 9*u, 3*u, -Math.PI/2, Math.PI/2, false)
                ctx.lineTo(6*u, 12*u)
                ctx.moveTo(6.5*u, 3.5*u); ctx.lineTo(3.8*u, 6*u); ctx.lineTo(6.5*u, 8.5*u)
                ctx.stroke()
            } else if (n === "terminal") {
                ctx.strokeRect(2.2*u, 3*u, 11.6*u, 10*u)
                ctx.beginPath()
                ctx.moveTo(4.5*u, 6*u); ctx.lineTo(7*u, 8*u); ctx.lineTo(4.5*u, 10*u)
                ctx.moveTo(8.2*u, 10*u); ctx.lineTo(11.2*u, 10*u)
                ctx.stroke()
            } else if (n === "check") {
                ctx.beginPath()
                ctx.moveTo(3.2*u, 8.4*u); ctx.lineTo(6.5*u, 11.6*u); ctx.lineTo(12.8*u, 4.6*u)
                ctx.stroke()
            } else if (n === "drive") {
                ctx.strokeRect(2.2*u, 5*u, 11.6*u, 6.2*u)
                ctx.beginPath()
                ctx.moveTo(4.2*u, 8.1*u); ctx.lineTo(9*u, 8.1*u)
                ctx.stroke()
                ctx.beginPath()
                ctx.arc(11.4*u, 8.1*u, 0.9*u, 0, Math.PI*2); ctx.fill()
            } else if (n === "sun") {
                ctx.beginPath(); ctx.arc(8*u, 8*u, 3*u, 0, Math.PI*2); ctx.stroke()
                for (var i = 0; i < 8; ++i) {
                    var ang = i * Math.PI / 4
                    ctx.beginPath()
                    ctx.moveTo(8*u + Math.cos(ang)*4.8*u, 8*u + Math.sin(ang)*4.8*u)
                    ctx.lineTo(8*u + Math.cos(ang)*6.3*u, 8*u + Math.sin(ang)*6.3*u)
                    ctx.stroke()
                }
            } else if (n === "properties") {
                ctx.beginPath(); ctx.arc(8*u, 8*u, 5.5*u, 0, Math.PI*2); ctx.stroke()
                ctx.beginPath()
                ctx.moveTo(8*u, 7.2*u); ctx.lineTo(8*u, 11.2*u)
                ctx.stroke()
                ctx.beginPath(); ctx.arc(8*u, 5.1*u, 0.8*u, 0, Math.PI*2); ctx.fill()
            } else if (n === "eject") {
                ctx.beginPath()
                ctx.moveTo(8*u, 3.2*u); ctx.lineTo(12.6*u, 9.2*u); ctx.lineTo(3.4*u, 9.2*u); ctx.closePath()
                ctx.stroke()
                ctx.beginPath()
                ctx.moveTo(3.4*u, 12.2*u); ctx.lineTo(12.6*u, 12.2*u)
                ctx.stroke()
            } else if (n === "archive") {
                ctx.strokeRect(2.5*u, 3.5*u, 11*u, 9.5*u)
                ctx.beginPath()
                ctx.moveTo(2.5*u, 6.8*u); ctx.lineTo(13.5*u, 6.8*u)
                ctx.moveTo(8*u, 6.8*u); ctx.lineTo(8*u, 11*u)
                ctx.stroke()
            } else if (n === "eye") {
                ctx.beginPath()
                ctx.moveTo(2*u, 8*u)
                ctx.quadraticCurveTo(8*u, 3*u, 14*u, 8*u)
                ctx.quadraticCurveTo(8*u, 13*u, 2*u, 8*u)
                ctx.stroke()
                ctx.beginPath(); ctx.arc(8*u, 8*u, 1.8*u, 0, Math.PI*2); ctx.fill()
            }
        }
    }
}
