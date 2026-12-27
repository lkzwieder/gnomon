import QtQuick

// A small sundial: the half sun, its horizon, and the gnomon's long shadow.
Item {
    id: root
    property color inkColor: "#dcd7ba"
    property color accentColor: "#dcd7ba"
    width: 34
    height: 34

    onInkColorChanged: canvas.requestPaint()
    onAccentColorChanged: canvas.requestPaint()

    Canvas {
        id: canvas
        anchors.fill: parent
        onPaint: {
            let ctx = getContext("2d")
            let w = root.width
            let h = root.height
            ctx.clearRect(0, 0, w, h)
            let cx = w * 0.48
            let cy = h * 0.52
            let r = Math.min(w, h) * 0.38
            function rgba(c, a) { return Qt.rgba(c.r, c.g, c.b, a) }

            ctx.strokeStyle = rgba(root.inkColor, 0.55)
            ctx.lineWidth = 1.2
            ctx.beginPath()
            ctx.arc(cx, cy, r, -Math.PI * 0.95, Math.PI * 0.95)
            ctx.stroke()

            ctx.strokeStyle = rgba(root.accentColor, 0.95)
            ctx.lineWidth = 1.6
            ctx.beginPath()
            ctx.arc(cx, cy, r * 0.62, Math.PI, Math.PI * 2)
            ctx.stroke()

            ctx.fillStyle = root.accentColor
            ctx.beginPath()
            ctx.arc(cx, cy, r * 0.34, Math.PI, Math.PI * 2)
            ctx.closePath()
            ctx.fill()

            ctx.strokeStyle = root.accentColor
            ctx.lineWidth = 1.8
            ctx.beginPath()
            ctx.moveTo(cx, cy)
            ctx.lineTo(cx + r * 1.02, cy + r * 0.92)
            ctx.stroke()

            ctx.fillStyle = root.inkColor
            ctx.beginPath()
            ctx.arc(cx - r * 0.92, cy + r * 0.72, 1.3, 0, Math.PI * 2)
            ctx.fill()
        }
    }
}
