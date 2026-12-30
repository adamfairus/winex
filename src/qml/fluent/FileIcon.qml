import QtQuick

// Authentic Windows 11-styled vector file & folder icons (sharp at 16px..256px)
Item {
    id: root
    property string iconKind: "file"
    property string extension: ""
    property bool isSymlink: false

    implicitWidth: 24
    implicitHeight: 24

    onIconKindChanged: canvas.requestPaint()
    onExtensionChanged: canvas.requestPaint()
    onWidthChanged: canvas.requestPaint()
    onHeightChanged: canvas.requestPaint()
    onVisibleChanged: if (visible) canvas.requestPaint()

    Canvas {
        id: canvas
        anchors.fill: parent

        function roundedRect(ctx, x, y, w, h, r) {
            ctx.beginPath()
            ctx.moveTo(x + r, y)
            ctx.lineTo(x + w - r, y)
            ctx.quadraticCurveTo(x + w, y, x + w, y + r)
            ctx.lineTo(x + w, y + h - r)
            ctx.quadraticCurveTo(x + w, y + h, x + w - r, y + h)
            ctx.lineTo(x + r, y + h)
            ctx.quadraticCurveTo(x, y + h, x, y + h - r)
            ctx.lineTo(x, y + r)
            ctx.quadraticCurveTo(x, y, x + r, y)
            ctx.closePath()
        }

        onPaint: {
            var ctx = getContext("2d")
            ctx.reset()
            var s = Math.min(width, height)
            var ox = (width - s) / 2
            var oy = (height - s) / 2
            var u = s / 24.0

            if (root.iconKind === "folder") {
                // Windows 11 iconic warm two-tone yellow folder
                // Back tab
                ctx.fillStyle = "#D99B06"
                ctx.beginPath()
                ctx.moveTo(ox + 2*u, oy + 5.5*u)
                ctx.quadraticCurveTo(ox + 2*u, oy + 4*u, ox + 3.5*u, oy + 4*u)
                ctx.lineTo(ox + 9.2*u, oy + 4*u)
                ctx.lineTo(ox + 11.2*u, oy + 6.2*u)
                ctx.lineTo(ox + 20.5*u, oy + 6.2*u)
                ctx.quadraticCurveTo(ox + 22*u, oy + 6.2*u, ox + 22*u, oy + 7.7*u)
                ctx.lineTo(ox + 22*u, oy + 19*u)
                ctx.quadraticCurveTo(ox + 22*u, oy + 20.5*u, ox + 20.5*u, oy + 20.5*u)
                ctx.lineTo(ox + 3.5*u, oy + 20.5*u)
                ctx.quadraticCurveTo(ox + 2*u, oy + 20.5*u, ox + 2*u, oy + 19*u)
                ctx.closePath()
                ctx.fill()

                // Front bright gradient flap
                var grad = ctx.createLinearGradient(0, oy + 7*u, 0, oy + 20.5*u)
                grad.addColorStop(0.0, "#FFE074")
                grad.addColorStop(1.0, "#F5B82E")
                ctx.fillStyle = grad
                roundedRect(ctx, ox + 2*u, oy + 7.8*u, 20*u, 12.7*u, 1.8*u)
                ctx.fill()

                // Subtle top edge highlight
                ctx.fillStyle = "rgba(255,255,255,0.35)"
                ctx.fillRect(ox + 3*u, oy + 8.1*u, 18*u, 0.7*u)
                return
            }

            // Document sheet base
            var px = ox + 4.2*u
            var py = oy + 2.2*u
            var pw = 15.6*u
            var ph = 19.6*u
            var fold = 4.5*u

            ctx.fillStyle = Theme.isDark ? "#E9ECEF" : "#FFFFFF"
            ctx.beginPath()
            ctx.moveTo(px + 1.5*u, py)
            ctx.lineTo(px + pw - fold, py)
            ctx.lineTo(px + pw, py + fold)
            ctx.lineTo(px + pw, py + ph - 1.5*u)
            ctx.quadraticCurveTo(px + pw, py + ph, px + pw - 1.5*u, py + ph)
            ctx.lineTo(px + 1.5*u, py + ph)
            ctx.quadraticCurveTo(px, py + ph, px, py + ph - 1.5*u)
            ctx.lineTo(px, py + 1.5*u)
            ctx.quadraticCurveTo(px, py, px + 1.5*u, py)
            ctx.closePath()
            ctx.fill()

            ctx.strokeStyle = "rgba(0,0,0,0.18)"
            ctx.lineWidth = Math.max(0.8, 0.8*u)
            ctx.stroke()

            // Folded corner
            ctx.fillStyle = "#C8CFD6"
            ctx.beginPath()
            ctx.moveTo(px + pw - fold, py)
            ctx.lineTo(px + pw - fold, py + fold)
            ctx.lineTo(px + pw, py + fold)
            ctx.closePath()
            ctx.fill()

            // Accent badge strip per file kind
            var badgeColor = "#607D8B"
            var label = root.extension.toUpperCase().slice(0, 4)
            if (root.iconKind === "image") { badgeColor = "#0EA5E9"; if (!label) label = "IMG" }
            else if (root.iconKind === "video") { badgeColor = "#8B5CF6"; if (!label) label = "VID" }
            else if (root.iconKind === "audio") { badgeColor = "#EC4899"; if (!label) label = "AUD" }
            else if (root.iconKind === "pdf") { badgeColor = "#DC2626"; label = "PDF" }
            else if (root.iconKind === "archive") { badgeColor = "#D97706"; if (!label) label = "ZIP" }
            else if (root.iconKind === "code") { badgeColor = "#10B981"; if (!label) label = "CODE" }
            else if (root.iconKind === "text") { badgeColor = "#3B82F6"; if (!label) label = "TXT" }
            else if (root.iconKind === "exe") { badgeColor = "#0284C7"; if (!label) label = "APP" }

            // Badge bar
            ctx.fillStyle = badgeColor
            roundedRect(ctx, px + 1.8*u, py + ph - 7.2*u, pw - 3.6*u, 5.2*u, 1.2*u)
            ctx.fill()

            // Decorative text lines on top half
            ctx.fillStyle = "#94A3B8"
            ctx.fillRect(px + 2.5*u, py + 6.5*u, pw - 7.5*u, 1.1*u)
            ctx.fillRect(px + 2.5*u, py + 9.0*u, pw - 5.2*u, 1.1*u)

            if (s >= 28 && label.length > 0) {
                ctx.fillStyle = "#FFFFFF"
                ctx.font = "bold " + Math.round(3.4 * u) + "px sans-serif"
                ctx.textAlign = "center"
                ctx.textBaseline = "middle"
                ctx.fillText(label, px + pw / 2, py + ph - 4.5*u)
            }
        }
    }
}
