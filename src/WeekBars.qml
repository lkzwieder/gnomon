import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Seven pillars, oldest on the left and today on the right. Heights animate
// when a new day lands or the window wakes up with fresh data.
Item {
    id: root
    property var week: []
    property var dateLocale: Qt.locale()
    property var chartColors: []
    property color inkColor: "#dcd7ba"
    property color dimColor: "#727169"
    property color accentColor: "#dcd7ba"
    property color faintColor: "#363646"

    readonly property real maxSeconds: {
        let top = 1
        for (let i = 0; i < week.length; ++i) {
            if (week[i].seconds > top)
                top = week[i].seconds
        }
        return top
    }

    function compactDuration(seconds) {
        if (seconds <= 0)
            return ""
        let hours = Math.floor(seconds / 3600)
        let minutes = Math.floor((seconds % 3600) / 60)
        if (hours > 0)
            return hours + "h " + (minutes < 10 ? "0" : "") + minutes + "m"
        return Math.max(1, Math.floor(seconds / 60)) + "m"
    }

    Canvas {
        id: grid
        anchors.fill: parent
        onPaint: {
            let ctx = getContext("2d")
            ctx.clearRect(0, 0, width, height)
            for (let row = 1; row <= 4; ++row) {
                let y = Math.round(height * row / 5) + 0.5
                ctx.strokeStyle = Qt.rgba(root.inkColor.r, root.inkColor.g, root.inkColor.b, 0.065)
                ctx.lineWidth = 1
                ctx.beginPath()
                ctx.moveTo(0, y)
                ctx.lineTo(width, y)
                ctx.stroke()
            }
        }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        Repeater {
            model: root.week
            delegate: Item {
                id: dayCell
                required property var modelData
                required property int index
                Layout.fillWidth: true
                Layout.fillHeight: true

                readonly property color barColor: modelData.isToday
                    ? root.accentColor
                    : (root.chartColors.length > 2 ? root.chartColors[2] : root.accentColor)
                readonly property real plotHeight: Math.max(12, height - 40)
                readonly property real barHeight: modelData.seconds > 0
                    ? Math.max(5, plotHeight * modelData.seconds / root.maxSeconds)
                    : 2

                Label {
                    anchors.top: parent.top
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: root.compactDuration(modelData.seconds)
                    visible: text.length > 0
                    color: modelData.isToday ? root.inkColor : root.dimColor
                    opacity: 0.82
                    font.family: "JetBrains Mono Nerd Font"
                    font.pixelSize: 10
                    elide: Text.ElideRight
                    width: Math.min(implicitWidth, parent.width - 4)
                    horizontalAlignment: Text.AlignHCenter
                }

                Rectangle {
                    id: track
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: dayLabel.top
                    anchors.bottomMargin: 5
                    width: Math.min(26, Math.max(8, parent.width * 0.42))
                    height: dayCell.plotHeight
                    radius: Math.min(4, theme.radius)
                    color: Qt.rgba(root.inkColor.r, root.inkColor.g, root.inkColor.b, 0.035)
                    border.color: Qt.rgba(root.inkColor.r, root.inkColor.g, root.inkColor.b, 0.06)
                    border.width: 1
                }

                Rectangle {
                    id: halo
                    anchors.horizontalCenter: track.horizontalCenter
                    anchors.bottom: track.bottom
                    width: track.width + 8
                    height: bar.height
                    radius: Math.min(6, theme.radius)
                    color: Qt.rgba(dayCell.barColor.r, dayCell.barColor.g, dayCell.barColor.b, dayCell.modelData.isToday ? 0.16 : 0.08)
                }

                Rectangle {
                    id: bar
                    objectName: "weekBar" + dayCell.index
                    anchors.horizontalCenter: track.horizontalCenter
                    anchors.bottom: track.bottom
                    anchors.bottomMargin: 2
                    width: track.width
                    height: Math.max(2, dayCell.barHeight - 2)
                    radius: Math.min(3, theme.radius)
                    gradient: Gradient {
                        GradientStop {
                            position: 0.0
                            color: dayCell.modelData.isToday ? dayCell.barColor : Qt.lighter(dayCell.barColor, 1.18)
                        }
                        GradientStop {
                            position: 1.0
                            color: Qt.rgba(dayCell.barColor.r, dayCell.barColor.g, dayCell.barColor.b, 0.22)
                        }
                    }

                    Rectangle {
                        anchors.top: parent.top
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.topMargin: 1
                        height: 2
                        radius: 1
                        color: Qt.rgba(1, 1, 1, dayCell.modelData.isToday ? 0.55 : 0.28)
                    }
                }

                Label {
                    id: dayLabel
                    anchors.bottom: parent.bottom
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: dayCell.modelData.isToday ? qsTr("Today") : root.dateLocale.toString(new Date(dayCell.modelData.atMs), "ddd")
                    color: dayCell.modelData.isToday ? root.accentColor : root.dimColor
                    font.family: "Adwaita Sans"
                    font.pixelSize: 11
                    font.bold: dayCell.modelData.isToday
                    font.letterSpacing: 0.6
                }
            }
        }
    }
}
