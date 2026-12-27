import QtQuick
import QtQuick.Controls

// Twenty-four hours wrapped around one ring. Every tracked span is an arc,
// coloured by app; the marker is the present moment. Hovering an arc names it,
// clicking selects the app in the rest of the dashboard.
Item {
    id: root
    property var chartColors: []
    property var segments: []
    property real totalSeconds: 0
    property double nowMs: Date.now()
    property string selectedApp: ""
    property color inkColor: "#dcd7ba"
    property color dimColor: "#727169"
    property color accentColor: "#dcd7ba"
    property color deepColor: "#111116"
    property bool liveActive: false
    property bool idle: false
    property bool trackerOnline: false
    property string currentApp: ""

    property string hoveredApp: ""
    property string hoveredName: ""
    property real hoveredSeconds: 0
    property real hoveredX: 0
    property real hoveredY: 0
    signal appClicked(string app)

    readonly property real outerR: Math.min(width, height) * 0.40
    readonly property real ringW: Math.max(14, outerR * 0.085)
    readonly property real ringR: outerR - ringW * 0.55 - 6
    readonly property real centerFont: Math.max(34, Math.min(64, Math.min(width, height) * 0.105))

    function pad2(value) {
        return value < 10 ? "0" + value : "" + value
    }

    function compactDuration(seconds) {
        if (seconds <= 0)
            return "0m"
        if (seconds < 60)
            return qsTr("<1m")
        let hours = Math.floor(seconds / 3600)
        let minutes = Math.floor((seconds % 3600) / 60)
        if (hours > 0)
            return hours + "h " + pad2(minutes) + "m"
        return minutes + "m"
    }

    readonly property string nowLabel: {
        if (liveActive)
            return qsTr("Now: %1").arg(currentApp)
        if (idle)
            return qsTr("Away from the screen")
        if (trackerOnline)
            return qsTr("No focused window")
        return qsTr("Tracker offline")
    }

    onSegmentsChanged: canvas.requestPaint()
    onSelectedAppChanged: canvas.requestPaint()
    onNowMsChanged: canvas.requestPaint()
    onChartColorsChanged: canvas.requestPaint()
    onAccentColorChanged: canvas.requestPaint()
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
            if (w < 40 || h < 40)
                return
            let cx = w / 2
            let cy = h / 2
            let outer = root.outerR
            let ring = root.ringR
            let ringWidth = root.ringW
            let pi = Math.PI
            let tau = Math.PI * 2
            function rgba(c, a) { return Qt.rgba(c.r, c.g, c.b, a) }

            // Light pooled behind the hub.
            let glow = ctx.createRadialGradient(cx, cy, ring * 0.15, cx, cy, ring * 1.18)
            glow.addColorStop(0, rgba(root.accentColor, 0.14))
            glow.addColorStop(0.55, rgba(root.accentColor, 0.035))
            glow.addColorStop(1, rgba(root.accentColor, 0))
            ctx.fillStyle = glow
            ctx.beginPath()
            ctx.arc(cx, cy, ring * 1.18, 0, tau)
            ctx.fill()

            // Thin orbital guides.
            ctx.strokeStyle = rgba(root.inkColor, 0.10)
            ctx.lineWidth = 1
            ctx.beginPath()
            ctx.arc(cx, cy, outer + 1, 0, tau)
            ctx.stroke()
            ctx.strokeStyle = rgba(root.inkColor, 0.07)
            ctx.beginPath()
            ctx.arc(cx, cy, ring - ringWidth * 0.85, 0, tau)
            ctx.stroke()

            // Empty day track under the arcs.
            ctx.beginPath()
            ctx.arc(cx, cy, ring, 0, tau)
            ctx.strokeStyle = rgba(root.inkColor, 0.075)
            ctx.lineWidth = ringWidth + 2
            ctx.stroke()

            // Hour ticks: quarter days longer, with four labels.
            for (let hour = 0; hour < 24; ++hour) {
                let angle = -pi / 2 + (hour / 24) * tau
                let major = hour % 6 === 0
                let r1 = outer - (major ? 7 : 2)
                let r2 = outer + (major ? 7 : 4)
                ctx.beginPath()
                ctx.moveTo(cx + Math.cos(angle) * r1, cy + Math.sin(angle) * r1)
                ctx.lineTo(cx + Math.cos(angle) * r2, cy + Math.sin(angle) * r2)
                ctx.strokeStyle = rgba(major ? root.accentColor : root.inkColor, major ? 0.62 : 0.28)
                ctx.lineWidth = major ? 1.6 : 1
                ctx.stroke()
            }
            ctx.font = "500 " + Math.max(9, Math.min(12, ring * 0.05)) + "px 'JetBrains Mono Nerd Font', monospace"
            ctx.textAlign = "center"
            ctx.textBaseline = "middle"
            ctx.fillStyle = rgba(root.inkColor, 0.55)
            let labels = ["00", "06", "12", "18"]
            for (let li = 0; li < 4; ++li) {
                let labelAngle = -pi / 2 + (li * 6 / 24) * tau
                let labelRadius = outer + Math.max(16, ring * 0.07)
                ctx.fillText(labels[li], cx + Math.cos(labelAngle) * labelRadius, cy + Math.sin(labelAngle) * labelRadius)
            }

            // The day's arcs. Unselected apps step back, the chosen one glows.
            if (root.chartColors.length < 8)
                return
            let arcs = root.segments
            for (let pass = 0; pass < 2; ++pass) {
                for (let i = 0; i < arcs.length; ++i) {
                    let seg = arcs[i]
                    let chosen = root.selectedApp !== "" && seg.app === root.selectedApp
                    if ((pass === 0) === chosen)
                        continue
                    let startFrac = Math.max(0, Math.min(1, seg.startFrac))
                    let endFrac = Math.max(0, Math.min(1, seg.endFrac))
                    if (endFrac <= startFrac)
                        continue
                    let a0 = -pi / 2 + startFrac * tau
                    let a1 = -pi / 2 + endFrac * tau
                    let color = root.chartColors[Math.abs(seg.colorIndex) % root.chartColors.length]
                    let dimmed = root.selectedApp !== "" && !chosen
                    ctx.globalAlpha = dimmed ? 0.22 : 0.96
                    ctx.strokeStyle = color
                    ctx.lineWidth = ringWidth * (chosen ? 1.2 : 1)
                    ctx.shadowColor = color
                    ctx.shadowBlur = dimmed ? 0 : (chosen ? 24 : 10)
                    ctx.beginPath()
                    if (endFrac - startFrac > 0.9995)
                        ctx.arc(cx, cy, ring, 0, tau)
                    else
                        ctx.arc(cx, cy, ring, a0, a1)
                    ctx.stroke()
                }
            }
            ctx.globalAlpha = 1
            ctx.shadowBlur = 0

            // The present moment.
            let now = new Date(root.nowMs)
            let nowFrac = (now.getHours() * 3600 + now.getMinutes() * 60 + now.getSeconds() + now.getMilliseconds() / 1000) / 86400
            let nowAngle = -pi / 2 + nowFrac * tau
            let markInner = ring - ringWidth * 0.95
            let markOuter = outer + Math.min(14, ring * 0.09)
            ctx.strokeStyle = root.accentColor
            ctx.lineWidth = 2
            ctx.shadowColor = root.accentColor
            ctx.shadowBlur = 18
            ctx.beginPath()
            ctx.moveTo(cx + Math.cos(nowAngle) * markInner, cy + Math.sin(nowAngle) * markInner)
            ctx.lineTo(cx + Math.cos(nowAngle) * markOuter, cy + Math.sin(nowAngle) * markOuter)
            ctx.stroke()
            ctx.fillStyle = root.accentColor
            ctx.beginPath()
            ctx.arc(cx + Math.cos(nowAngle) * (markOuter + 3), cy + Math.sin(nowAngle) * (markOuter + 3), 3.2, 0, tau)
            ctx.fill()
            ctx.shadowBlur = 0
        }
    }

    MouseArea {
        id: pointer
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton
        preventStealing: true

        function locate(x, y) {
            let dx = x - root.width / 2
            let dy = y - root.height / 2
            let dist = Math.sqrt(dx * dx + dy * dy)
            if (dist < root.ringR - root.ringW * 0.75 || dist > root.ringR + root.ringW * 0.75)
                return null
            let angle = Math.atan2(dy, dx) + Math.PI / 2
            let frac = ((angle / (Math.PI * 2)) % 1 + 1) % 1
            let arcs = root.segments
            for (let i = 0; i < arcs.length; ++i) {
                if (frac >= arcs[i].startFrac && frac <= arcs[i].endFrac)
                    return arcs[i]
            }
            return null
        }

        onPositionChanged: function(mouse) {
            let seg = locate(mouse.x, mouse.y)
            if (seg) {
                root.hoveredApp = seg.app
                root.hoveredName = seg.name
                root.hoveredSeconds = seg.seconds
                root.hoveredX = mouse.x
                root.hoveredY = mouse.y
            } else {
                root.hoveredApp = ""
            }
        }
        onExited: root.hoveredApp = ""
        onClicked: function(mouse) {
            let seg = locate(mouse.x, mouse.y)
            if (seg)
                root.appClicked(seg.app)
        }
    }

    // The hub: total time, caption, and who holds the screen right now.
    Column {
        anchors.centerIn: parent
        width: Math.min(root.width * 0.56, root.ringR * 1.62)
        spacing: Math.max(4, root.centerFont * 0.10)

        Label {
            objectName: "todayTotal"
            anchors.horizontalCenter: parent.horizontalCenter
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: root.compactDuration(root.totalSeconds)
            color: root.inkColor
            font.family: "JetBrains Mono Nerd Font"
            font.pixelSize: root.centerFont
            font.bold: true
            elide: Text.ElideRight
        }
        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: qsTr("ON SCREEN TODAY")
            color: root.accentColor
            opacity: 0.88
            font.pixelSize: 10
            font.bold: true
            font.letterSpacing: 2.2
            elide: Text.ElideRight
        }
        Item { width: 1; height: Math.max(2, root.centerFont * 0.06) }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 7
            Rectangle {
                width: 7
                height: 7
                radius: 4
                anchors.verticalCenter: parent.verticalCenter
                color: root.liveActive ? root.accentColor : Qt.rgba(root.dimColor.r, root.dimColor.g, root.dimColor.b, 0.8)
                opacity: root.liveActive ? 0.95 : 0.5
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, parent.parent.width - 16)
                text: root.nowLabel
                color: root.liveActive ? root.inkColor : root.dimColor
                font.family: "JetBrains Mono Nerd Font"
                font.pixelSize: 12
                elide: Text.ElideRight
            }
        }
    }

    // Hover card, placed beside the pointer rather than at a fixed corner.
    Rectangle {
        visible: root.hoveredApp !== ""
        x: Math.min(root.width - width - 8, Math.max(8, root.hoveredX + 16))
        y: Math.min(root.height - height - 8, Math.max(8, root.hoveredY - height - 12))
        width: hoverLabel.implicitWidth + 22
        height: 30
        radius: Math.min(4, theme.radius)
        color: Qt.rgba(root.deepColor.r, root.deepColor.g, root.deepColor.b, 0.96)
        border.color: Qt.rgba(root.accentColor.r, root.accentColor.g, root.accentColor.b, 0.35)
        border.width: 1
        Label {
            id: hoverLabel
            anchors.centerIn: parent
            text: root.hoveredName + "  ·  " + root.compactDuration(root.hoveredSeconds)
            color: root.inkColor
            font.family: "JetBrains Mono Nerd Font"
            font.pixelSize: 12
        }
    }
}
