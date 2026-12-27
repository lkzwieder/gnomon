import QtQuick

// The room behind the instrument: a deep wash, three slow colour fields, a
// faint dot grid and a vignette. Painted once per size or theme change.
Item {
    id: root
    property color baseColor: "#1f1f28"
    property color deepColor: "#111116"
    property color inkColor: "#dcd7ba"
    property color accentColor: "#dcd7ba"
    property bool lightMode: false
    property var chartColors: []

    onBaseColorChanged: canvas.requestPaint()
    onDeepColorChanged: canvas.requestPaint()
    onInkColorChanged: canvas.requestPaint()
    onAccentColorChanged: canvas.requestPaint()
    onLightModeChanged: canvas.requestPaint()
    onChartColorsChanged: canvas.requestPaint()
    onWidthChanged: canvas.requestPaint()
    onHeightChanged: canvas.requestPaint()

    Canvas {
        id: canvas
        anchors.fill: parent
        onPaint: {
            let ctx = getContext("2d")
            let w = root.width
            let h = root.height
            ctx.clearRect(0, 0, w, h)
            if (w < 2 || h < 2)
                return
            let span = Math.max(w, h)
            function rgba(c, a) { return Qt.rgba(c.r, c.g, c.b, a) }

            let base = ctx.createLinearGradient(0, 0, w * 0.85, h)
            base.addColorStop(0, root.deepColor)
            base.addColorStop(0.48, root.baseColor)
            base.addColorStop(1, root.deepColor)
            ctx.fillStyle = base
            ctx.fillRect(0, 0, w, h)

            let p = root.chartColors
            let strength = root.lightMode ? 0.075 : 0.15
            function glow(gx, gy, gr, color, alpha) {
                if (!color)
                    return
                let grad = ctx.createRadialGradient(gx, gy, 0, gx, gy, gr)
                grad.addColorStop(0, rgba(color, alpha))
                grad.addColorStop(0.45, rgba(color, alpha * 0.36))
                grad.addColorStop(1, rgba(color, 0))
                ctx.fillStyle = grad
                ctx.beginPath()
                ctx.arc(gx, gy, gr, 0, Math.PI * 2)
                ctx.fill()
            }
            if (p && p.length >= 8) {
                glow(w * 0.16, h * 0.20, span * 0.46, p[2], strength)
                glow(w * 0.84, h * 0.18, span * 0.38, p[1], strength * 0.85)
                glow(w * 0.58, h * 1.02, span * 0.46, p[0], strength * 0.7)
            }
            glow(w * 0.48, h * 0.50, span * 0.42, root.accentColor, root.lightMode ? 0.035 : 0.075)

            // A faint dot field gives the glass something to sit on.
            ctx.fillStyle = rgba(root.inkColor, root.lightMode ? 0.075 : 0.10)
            let step = Math.max(36, Math.round(span / 32))
            for (let y = step * 0.5; y < h; y += step) {
                for (let x = step * 0.5; x < w; x += step) {
                    ctx.beginPath()
                    ctx.arc(x, y, 0.85, 0, Math.PI * 2)
                    ctx.fill()
                }
            }

            // One thin diagonal sheen.
            let sheen = ctx.createLinearGradient(w * 0.12, h, w * 0.92, 0)
            sheen.addColorStop(0.0, rgba(root.inkColor, 0))
            sheen.addColorStop(0.46, rgba(root.inkColor, 0))
            sheen.addColorStop(0.50, rgba(root.inkColor, root.lightMode ? 0.05 : 0.035))
            sheen.addColorStop(0.54, rgba(root.inkColor, 0))
            sheen.addColorStop(1.0, rgba(root.inkColor, 0))
            ctx.fillStyle = sheen
            ctx.fillRect(0, 0, w, h)

            let vignette = ctx.createLinearGradient(0, h * 0.62, 0, h)
            vignette.addColorStop(0, rgba(root.deepColor, 0))
            vignette.addColorStop(1, rgba(root.deepColor, root.lightMode ? 0.18 : 0.55))
            ctx.fillStyle = vignette
            ctx.fillRect(0, 0, w, h)
        }
    }
}
