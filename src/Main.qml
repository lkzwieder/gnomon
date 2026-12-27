import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1440
    height: 900
    minimumWidth: 1100
    minimumHeight: 720
    visible: true
    title: "Gnomon"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property bool lightMode: theme.light
    readonly property bool compact: height < 800
    readonly property string languageTag: translator.language
    readonly property var dateLocale: Qt.locale(languageTag === "da" ? "da-DK" : languageTag === "ar" ? "ar-AE" : languageTag)
    readonly property color deepColor: lightMode ? Qt.darker(theme.background, 1.045)
                                                : (theme.colors.darker_background || Qt.darker(theme.background, 1.22))
    readonly property color raisedColor: Qt.lighter(theme.background, lightMode ? 1.04 : 1.13)
    readonly property color panelFill: lightMode ? Qt.rgba(1, 1, 1, 0.58)
                                                  : Qt.rgba(raisedColor.r, raisedColor.g, raisedColor.b, 0.78)
    readonly property color panelBorder: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, lightMode ? 0.24 : 0.16)
    readonly property color inkColor: theme.foreground
    readonly property color dimColor: theme.colors.muted || theme.colors.dark_foreground || Qt.darker(theme.foreground, 1.5)
    readonly property color accentColor: theme.accent
    readonly property color dangerColor: theme.colors.bright_red || theme.colors.red
    readonly property int appRowHeight: compact ? 35 : 43

    // Data colours follow the palette, not fixed hex values, so a theme switch
    // repaints the arcs, bars and legend together.
    readonly property var chartColors: {
        let c = theme.colors
        if (lightMode) {
            return [c.cyan || c.blue, c.magenta || c.blue, c.blue, c.green, c.yellow || c.orange,
                    c.orange || c.yellow, c.red, c.muted || c.dark_foreground || c.blue]
        }
        return [c.bright_cyan || c.cyan, c.bright_magenta || c.magenta || c.purple, c.bright_blue || c.blue,
                c.bright_green || c.green, c.bright_yellow || c.yellow, c.orange || c.yellow,
                c.bright_red || c.red, c.muted || c.light_foreground || c.blue]
    }

    property double nowMs: backend.clockMs()
    property bool zen: false
    property string selectedApp: ""

    function colorAt(index) {
        let list = chartColors
        if (!list || list.length === 0)
            return accentColor
        let i = ((index % list.length) + list.length) % list.length
        return list[i]
    }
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
    function clockDuration(seconds) {
        let s = Math.max(0, Math.floor(seconds))
        return pad2(Math.floor(s / 3600)) + ":" + pad2(Math.floor((s % 3600) / 60)) + ":" + pad2(s % 60)
    }
    function percentText(seconds, total) {
        return Math.round(seconds / Math.max(1, total) * 100) + "%"
    }
    function selectStep(delta) {
        let ids = []
        for (let i = 0; i < backend.apps.length; ++i) {
            if (backend.apps[i].id !== "__other")
                ids.push(backend.apps[i].id)
        }
        if (ids.length === 0)
            return
        let idx = ids.indexOf(selectedApp)
        if (idx === -1)
            idx = delta > 0 ? 0 : ids.length - 1
        else
            idx = (idx + delta + ids.length) % ids.length
        selectedApp = ids[idx]
    }
    function toggleAppSelection(appId) {
        selectedApp = selectedApp === appId ? "" : appId
    }
    function selectRow(index) {
        if (index < 0 || index >= backend.apps.length)
            return
        let id = backend.apps[index].id
        if (id === "__other")
            selectedApp = ""
        else
            toggleAppSelection(id)
    }

    readonly property string dateText: {
        let _ = languageTag
        return dateLocale.toString(new Date(nowMs), "dddd d MMMM")
    }
    readonly property string clockText: dateLocale.toString(new Date(nowMs), "HH:mm")
    readonly property string dateTimeText: dateText + "  ·  " + clockText

    readonly property var selectedInfo: {
        if (selectedApp === "")
            return null
        for (let i = 0; i < backend.apps.length; ++i) {
            if (backend.apps[i].id === selectedApp)
                return backend.apps[i]
        }
        let seconds = 0
        let name = ""
        let category = ""
        for (let j = 0; j < backend.timeline.length; ++j) {
            if (backend.timeline[j].app === selectedApp) {
                seconds += backend.timeline[j].seconds
                name = backend.timeline[j].name
                category = backend.timeline[j].category
            }
        }
        if (seconds > 0)
            return { id: selectedApp, name: name, category: category, seconds: seconds }
        return null
    }
    readonly property string selectedName: selectedInfo ? selectedInfo.name : ""
    readonly property string selectedCategory: selectedInfo ? selectedInfo.category : ""
    readonly property real selectedSeconds: selectedInfo ? selectedInfo.seconds : 0
    readonly property string selectedPercent: selectedInfo ? percentText(selectedSeconds, backend.todaySeconds) : ""

    readonly property string nowTitle: {
        if (backend.liveActive)
            return backend.currentApp
        if (!backend.trackerOnline)
            return qsTr("Tracker offline")
        if (backend.idle)
            return qsTr("Away from the screen")
        return qsTr("No focused window")
    }
    readonly property string nowDetail: {
        if (backend.liveActive)
            return backend.currentAppCategory + " · " + qsTr("holding focus")
        if (!backend.trackerOnline)
            return qsTr("Start it with: systemctl --user enable --now gnomon-tracker")
        if (backend.idle)
            return qsTr("The clock pauses while you are gone.")
        return qsTr("Focus a window to start measuring.")
    }
    readonly property string nowClock: backend.liveActive ? clockDuration(backend.currentSeconds) : "--:--:--"
    readonly property string emptyHint: backend.trackerOnline
                                             ? qsTr("Focus a window and the tracker will fill this space.")
                                             : qsTr("The tracker is not running. Start it with: systemctl --user enable --now gnomon-tracker")
    readonly property string peakText: backend.peakHour >= 0 ? pad2(backend.peakHour) + ":00" : "—"
    readonly property string longestText: backend.longestSessionSec > 0 ? compactDuration(backend.longestSessionSec) : "—"

    Timer {
        interval: 1000
        running: win.visible
        repeat: true
        onTriggered: win.nowMs = backend.clockMs()
    }

    Shortcut { sequence: "?"; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "F1"; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Q"; enabled: !help.opened; onActivated: Qt.quit() }
    Shortcut { sequence: "Space"; enabled: !help.opened; onActivated: win.zen = !win.zen }
    Shortcut { sequence: "Up"; enabled: !help.opened; onActivated: win.selectStep(-1) }
    Shortcut { sequence: "Down"; enabled: !help.opened; onActivated: win.selectStep(1) }
    Shortcut {
        sequence: "Escape"
        enabled: !help.opened
        onActivated: {
            if (win.selectedApp !== "")
                win.selectedApp = ""
            else if (win.zen)
                win.zen = false
        }
    }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        AuroraBackground {
            anchors.fill: parent
            baseColor: theme.background
            deepColor: win.deepColor
            inkColor: win.inkColor
            accentColor: win.accentColor
            lightMode: win.lightMode
            chartColors: win.chartColors
        }

        // A handful of slow dust motes, hidden on light themes.
        Item {
            anchors.fill: parent
            visible: !win.lightMode
            Repeater {
                model: [
                    { x: 0.08, y: 0.24, size: 2, c: 0, dur: 5200 },
                    { x: 0.92, y: 0.18, size: 1.5, c: 1, dur: 6400 },
                    { x: 0.74, y: 0.64, size: 2, c: 2, dur: 7200 },
                    { x: 0.28, y: 0.78, size: 1.5, c: 4, dur: 5800 },
                    { x: 0.56, y: 0.12, size: 1.5, c: 0, dur: 6800 },
                    { x: 0.14, y: 0.58, size: 1.2, c: 2, dur: 6100 }
                ]
                delegate: Rectangle {
                    required property var modelData
                    x: parent.width * modelData.x
                    y: parent.height * modelData.y
                    width: modelData.size
                    height: width
                    radius: width / 2
                    color: win.colorAt(modelData.c)
                    opacity: 0
                    SequentialAnimation on opacity {
                        loops: Animation.Infinite
                        running: !win.lightMode
                        NumberAnimation { from: 0.05; to: 0.62; duration: modelData.dur; easing.type: Easing.InOutSine }
                        NumberAnimation { from: 0.62; to: 0.05; duration: modelData.dur; easing.type: Easing.InOutSine }
                    }
                }
            }
        }

        // Normal dashboard.
        ColumnLayout {
            visible: !win.zen
            anchors.fill: parent
            anchors.leftMargin: 28
            anchors.rightMargin: 28
            anchors.topMargin: win.compact ? 14 : 20
            anchors.bottomMargin: win.compact ? 14 : 20
            spacing: win.compact ? 10 : 14

            RowLayout {
                id: topBar
                Layout.fillWidth: true
                Layout.preferredHeight: win.compact ? 40 : 44
                spacing: 12

                Logomark {
                    Layout.preferredWidth: win.compact ? 30 : 34
                    Layout.preferredHeight: win.compact ? 30 : 34
                    inkColor: win.dimColor
                    accentColor: win.accentColor
                }
                ColumnLayout {
                    spacing: 0
                    Label {
                        text: "GNOMON"
                        color: win.inkColor
                        font.family: "Adwaita Sans"
                        font.pixelSize: win.compact ? 18 : 21
                        font.bold: true
                        font.letterSpacing: 5
                    }
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("LIGHT AND SHADOW OF YOUR DAY")
                        color: win.dimColor
                        font.pixelSize: 9
                        font.bold: true
                        font.letterSpacing: 1.9
                        elide: Text.ElideRight
                    }
                }
                Item { Layout.fillWidth: true }

                Rectangle {
                    Layout.preferredHeight: 28
                    Layout.preferredWidth: statusRow.implicitWidth + 26
                    radius: height / 2
                    color: Qt.rgba(win.inkColor.r, win.inkColor.g, win.inkColor.b, 0.035)
                    border.width: 1
                    border.color: backend.trackerOnline
                                  ? Qt.rgba(win.accentColor.r, win.accentColor.g, win.accentColor.b, 0.4)
                                  : Qt.rgba(win.dangerColor.r, win.dangerColor.g, win.dangerColor.b, 0.55)

                    RowLayout {
                        id: statusRow
                        anchors.centerIn: parent
                        spacing: 8
                        Rectangle {
                            Layout.preferredWidth: 7
                            Layout.preferredHeight: 7
                            Layout.alignment: Qt.AlignVCenter
                            radius: 4
                            color: backend.trackerOnline ? win.accentColor : win.dangerColor
                            SequentialAnimation on opacity {
                                loops: Animation.Infinite
                                running: backend.trackerOnline
                                NumberAnimation { from: 1.0; to: 0.22; duration: 900; easing.type: Easing.InOutSine }
                                NumberAnimation { from: 0.22; to: 1.0; duration: 900; easing.type: Easing.InOutSine }
                            }
                        }
                        Label {
                            text: backend.trackerOnline ? qsTr("LIVE") : qsTr("TRACKER OFFLINE")
                            color: backend.trackerOnline ? win.accentColor : win.dangerColor
                            font.family: "JetBrains Mono Nerd Font"
                            font.pixelSize: 10
                            font.bold: true
                            font.letterSpacing: 1.3
                        }
                    }
                }

                ColumnLayout {
                    spacing: 0
                    Label {
                        Layout.alignment: Qt.AlignRight
                        Layout.fillWidth: true
                        text: win.dateText
                        color: win.inkColor
                        font.family: "Adwaita Sans"
                        font.pixelSize: 12
                        font.bold: true
                        horizontalAlignment: Text.AlignRight
                        elide: Text.ElideRight
                    }
                    Label {
                        Layout.alignment: Qt.AlignRight
                        Layout.fillWidth: true
                        text: win.clockText
                        color: win.accentColor
                        font.family: "JetBrains Mono Nerd Font"
                        font.pixelSize: 11
                        horizontalAlignment: Text.AlignRight
                    }
                }

                Rectangle {
                    Layout.preferredWidth: 28
                    Layout.preferredHeight: 28
                    radius: 14
                    color: "transparent"
                    border.width: 1
                    border.color: Qt.rgba(win.inkColor.r, win.inkColor.g, win.inkColor.b, 0.22)
                    Label {
                        anchors.centerIn: parent
                        text: "?"
                        color: win.dimColor
                        font.family: "JetBrains Mono Nerd Font"
                        font.pixelSize: 13
                        font.bold: true
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: help.opened ? help.close() : help.open()
                    }
                }
            }

            RowLayout {
                id: heroRow
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: win.compact ? 10 : 14

                Rectangle {
                    id: dialPanel
                    Layout.fillHeight: true
                    Layout.preferredWidth: Math.min(heroRow.width * 0.46, heroRow.height * 0.99)
                    Layout.minimumWidth: 360
                    color: win.panelFill
                    radius: theme.radius
                    border.width: 1
                    border.color: win.panelBorder
                    clip: true

                    RowLayout {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.leftMargin: 18
                        anchors.rightMargin: 18
                        anchors.topMargin: win.compact ? 12 : 16
                        spacing: 8

                        Label {
                            text: qsTr("TODAY'S ORBIT")
                            color: win.accentColor
                            font.pixelSize: 10
                            font.bold: true
                            font.letterSpacing: 1.9
                        }
                        Item { Layout.fillWidth: true }
                        Label {
                            text: qsTr("24 H")
                            color: win.dimColor
                            font.family: "JetBrains Mono Nerd Font"
                            font.pixelSize: 10
                            font.letterSpacing: 1.2
                        }
                    }

                    GaugeDial {
                        id: dial
                        objectName: "dial"
                        anchors.fill: parent
                        anchors.margins: 4
                        chartColors: win.chartColors
                        segments: backend.timeline
                        totalSeconds: backend.todaySeconds
                        nowMs: win.nowMs
                        selectedApp: win.selectedApp
                        inkColor: win.inkColor
                        dimColor: win.dimColor
                        accentColor: win.accentColor
                        deepColor: win.deepColor
                        liveActive: backend.liveActive
                        idle: backend.idle
                        trackerOnline: backend.trackerOnline
                        currentApp: backend.currentApp
                        onAppClicked: function(app) { win.toggleAppSelection(app) }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: win.compact ? 10 : 14

                    Rectangle {
                        id: nowCard
                        Layout.fillWidth: true
                        Layout.preferredHeight: win.compact ? 100 : 128
                        color: win.panelFill
                        radius: theme.radius
                        border.width: 1
                        border.color: win.panelBorder
                        clip: true

                        RowLayout {
                            anchors.fill: parent
                            anchors.margins: win.compact ? 16 : 20
                            spacing: 14

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: win.compact ? 2 : 4

                                RowLayout {
                                    spacing: 8
                                    Rectangle {
                                        Layout.preferredWidth: 8
                                        Layout.preferredHeight: 8
                                        Layout.alignment: Qt.AlignVCenter
                                        radius: 4
                                        color: backend.liveActive ? win.accentColor
                                                                   : (backend.trackerOnline ? win.dimColor : win.dangerColor)
                                        SequentialAnimation on opacity {
                                            loops: Animation.Infinite
                                            running: backend.liveActive
                                            NumberAnimation { from: 1.0; to: 0.25; duration: 800; easing.type: Easing.InOutSine }
                                            NumberAnimation { from: 0.25; to: 1.0; duration: 800; easing.type: Easing.InOutSine }
                                        }
                                    }
                                    Label {
                                        text: qsTr("NOW")
                                        color: win.accentColor
                                        font.pixelSize: 10
                                        font.bold: true
                                        font.letterSpacing: 2.2
                                    }
                                }
                                Label {
                                    objectName: "currentApp"
                                    Layout.fillWidth: true
                                    text: win.nowTitle
                                    color: backend.trackerOnline ? win.inkColor : win.dangerColor
                                    font.family: "Adwaita Sans"
                                    font.pixelSize: win.compact ? 22 : 28
                                    font.bold: true
                                    elide: Text.ElideRight
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: win.nowDetail
                                    color: win.dimColor
                                    font.family: backend.liveActive ? "Adwaita Sans" : "JetBrains Mono Nerd Font"
                                    font.pixelSize: win.compact ? 10 : 11
                                    wrapMode: Text.Wrap
                                    maximumLineCount: 2
                                    elide: Text.ElideRight
                                }
                            }

                            ColumnLayout {
                                Layout.alignment: Qt.AlignVCenter
                                spacing: 0

                                Label {
                                    objectName: "currentClock"
                                    Layout.alignment: Qt.AlignRight
                                    text: win.nowClock
                                    color: backend.liveActive ? win.accentColor : win.dimColor
                                    font.family: "JetBrains Mono Nerd Font"
                                    font.pixelSize: win.compact ? 26 : 36
                                    font.bold: true
                                }
                                Label {
                                    Layout.alignment: Qt.AlignRight
                                    text: qsTr("IN FOCUS")
                                    color: win.dimColor
                                    font.pixelSize: 9
                                    font.bold: true
                                    font.letterSpacing: 1.7
                                }
                            }

                            PulseBars {
                                Layout.preferredWidth: 86
                                Layout.preferredHeight: 26
                                Layout.alignment: Qt.AlignBottom
                                visible: !win.compact && backend.trackerOnline
                                active: backend.liveActive
                                barColor: win.accentColor
                            }
                        }
                    }

                    Rectangle {
                        id: appsPanel
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.minimumHeight: 180
                        color: win.panelFill
                        radius: theme.radius
                        border.width: 1
                        border.color: win.panelBorder
                        clip: true

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: win.compact ? 14 : 18
                            spacing: 6

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Label {
                                    text: qsTr("WHERE THE DAY GOES")
                                    color: win.accentColor
                                    font.pixelSize: 10
                                    font.bold: true
                                    font.letterSpacing: 1.9
                                    elide: Text.ElideRight
                                }
                                Item { Layout.fillWidth: true }
                                Label {
                                    text: backend.appCount > 0 ? qsTr("%n apps", "", backend.appCount) : ""
                                    color: win.dimColor
                                    font.family: "JetBrains Mono Nerd Font"
                                    font.pixelSize: 10
                                }
                            }

                            Item {
                                Layout.fillWidth: true
                                Layout.fillHeight: true

                            ListView {
                                id: appList
                                objectName: "appList"
                                anchors.fill: parent
                                clip: true
                                spacing: 2
                                interactive: false
                                model: backend.apps

                                delegate: Rectangle {
                                    id: appRow
                                    required property int index
                                    required property var modelData
                                    property bool rowHovered: false
                                    width: appList.width
                                    height: win.appRowHeight
                                    radius: Math.min(4, theme.radius)
                                    color: modelData.id === win.selectedApp
                                           ? Qt.rgba(win.accentColor.r, win.accentColor.g, win.accentColor.b, 0.11)
                                           : (rowHovered ? Qt.rgba(win.inkColor.r, win.inkColor.g, win.inkColor.b, 0.045) : "transparent")

                                    Rectangle {
                                        anchors.left: parent.left
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 3
                                        height: parent.height - 14
                                        radius: 1
                                        color: win.colorAt(appRow.modelData.colorIndex)
                                    }

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 14
                                        anchors.rightMargin: 4
                                        spacing: 10

                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 0
                                            Label {
                                                Layout.fillWidth: true
                                                text: appRow.modelData.name
                                                color: appRow.modelData.id === win.selectedApp ? win.accentColor : win.inkColor
                                                font.family: "Adwaita Sans"
                                                font.pixelSize: win.compact ? 14 : 15
                                                font.bold: true
                                                elide: Text.ElideRight
                                            }
                                            Label {
                                                Layout.fillWidth: true
                                                text: appRow.modelData.category
                                                color: win.dimColor
                                                font.pixelSize: 9
                                                font.bold: true
                                                font.letterSpacing: 1.2
                                                elide: Text.ElideRight
                                            }
                                        }
                                        Label {
                                            text: win.compactDuration(appRow.modelData.seconds)
                                            color: win.inkColor
                                            opacity: 0.9
                                            font.family: "JetBrains Mono Nerd Font"
                                            font.pixelSize: win.compact ? 11 : 12
                                        }
                                        Label {
                                            Layout.preferredWidth: win.compact ? 34 : 40
                                            horizontalAlignment: Text.AlignRight
                                            text: win.percentText(appRow.modelData.seconds, backend.todaySeconds)
                                            color: win.accentColor
                                            font.family: "JetBrains Mono Nerd Font"
                                            font.pixelSize: win.compact ? 10 : 11
                                        }
                                    }

                                    Rectangle {
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.bottom: parent.bottom
                                        anchors.leftMargin: 14
                                        anchors.rightMargin: 4
                                        height: 1.5
                                        color: Qt.rgba(win.inkColor.r, win.inkColor.g, win.inkColor.b, 0.07)
                                        Rectangle {
                                            width: parent.width * Math.min(1, appRow.modelData.seconds / Math.max(1, backend.todaySeconds))
                                            height: parent.height
                                            color: win.colorAt(appRow.modelData.colorIndex)
                                            opacity: 0.9
                                        }
                                    }

                                    MouseArea {
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        preventStealing: true
                                        cursorShape: Qt.PointingHandCursor
                                        onEntered: appRow.rowHovered = true
                                        onExited: appRow.rowHovered = false
                                        onClicked: win.selectRow(appRow.index)
                                    }
                                }
                            }

                            // Empty state: say what the tracker is doing, not just nothing.
                            Column {
                                visible: backend.apps.length === 0
                                anchors.centerIn: parent
                                width: Math.min(parent.width - 20, 430)
                                spacing: 8
                                Label {
                                    width: parent.width
                                    horizontalAlignment: Text.AlignHCenter
                                    wrapMode: Text.Wrap
                                    text: qsTr("No screen time logged today yet")
                                    color: win.inkColor
                                    font.family: "Adwaita Sans"
                                    font.pixelSize: 18
                                    font.bold: true
                                }
                                Label {
                                    width: parent.width
                                    horizontalAlignment: Text.AlignHCenter
                                    wrapMode: Text.Wrap
                                    text: win.emptyHint
                                    color: win.dimColor
                                    font.family: "JetBrains Mono Nerd Font"
                                    font.pixelSize: 11
                                }
                            }
                            }

                            Item {
                                id: categoryBlock
                                Layout.fillWidth: true
                                Layout.preferredHeight: visible ? (win.compact ? 42 : 52) : 0
                                visible: backend.categories.length > 0
                                clip: true

                                ColumnLayout {
                                    anchors.fill: parent
                                    spacing: 6

                                    Item {
                                        Layout.fillWidth: true
                                        Layout.preferredHeight: 7
                                        clip: true
                                        Row {
                                            id: categoryRow
                                            width: parent.width
                                            height: parent.height
                                            spacing: 2
                                            Repeater {
                                                model: backend.categories
                                                delegate: Rectangle {
                                                    required property var modelData
                                                    width: Math.max(3, (categoryRow.width - Math.max(0, backend.categories.length - 1) * 2)
                                                                       * modelData.seconds / Math.max(1, backend.todaySeconds))
                                                    height: categoryRow.height
                                                    radius: Math.min(3, theme.radius)
                                                    color: win.colorAt(modelData.colorIndex)
                                                }
                                            }
                                        }
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 12
                                        Repeater {
                                            model: Math.min(3, backend.categories.length)
                                            delegate: RowLayout {
                                                required property int index
                                                spacing: 5
                                                Rectangle {
                                                    Layout.preferredWidth: 6
                                                    Layout.preferredHeight: 6
                                                    Layout.alignment: Qt.AlignVCenter
                                                    radius: 3
                                                    color: win.colorAt(backend.categories[index].colorIndex)
                                                }
                                                Label {
                                                    text: backend.categories[index].name + " "
                                                          + win.percentText(backend.categories[index].seconds, backend.todaySeconds)
                                                    color: win.dimColor
                                                    font.pixelSize: 10
                                                    elide: Text.ElideRight
                                                }
                                            }
                                        }
                                        Item { Layout.fillWidth: true }
                                        Label {
                                            text: qsTr("CATEGORIES")
                                            color: win.dimColor
                                            font.pixelSize: 9
                                            font.bold: true
                                            font.letterSpacing: 1.5
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            Rectangle {
                id: bottomPanel
                Layout.fillWidth: true
                Layout.preferredHeight: win.compact ? 140 : 166
                color: win.panelFill
                radius: theme.radius
                border.width: 1
                border.color: win.panelBorder

                RowLayout {
                    anchors.fill: parent
                    anchors.margins: win.compact ? 14 : 18
                    spacing: 18

                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.preferredWidth: Math.max(420, bottomPanel.width * 0.62)
                        Layout.minimumWidth: 360
                        spacing: 4

                        Label {
                            text: qsTr("RHYTHM OF SEVEN DAYS")
                            color: win.accentColor
                            font.pixelSize: 10
                            font.bold: true
                            font.letterSpacing: 1.9
                        }

                        WeekBars {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            week: backend.week
                            dateLocale: win.dateLocale
                            chartColors: win.chartColors
                            inkColor: win.inkColor
                            dimColor: win.dimColor
                            accentColor: win.accentColor
                        }
                    }

                    Rectangle {
                        Layout.preferredWidth: 1
                        Layout.fillHeight: true
                        color: win.panelBorder
                        opacity: 0.8
                    }

                    RowLayout {
                        Layout.preferredWidth: Math.min(430, Math.max(290, win.width * 0.30))
                        Layout.maximumWidth: Layout.preferredWidth
                        Layout.fillHeight: true
                        spacing: 14

                        MetricTile {
                            caption: qsTr("PEAK HOUR")
                            value: win.peakText
                            inkColor: win.inkColor
                            dimColor: win.dimColor
                            accentColor: win.accentColor
                        }
                        MetricTile {
                            caption: qsTr("LONG SESSION")
                            value: win.longestText
                            inkColor: win.inkColor
                            dimColor: win.dimColor
                            accentColor: win.accentColor
                        }
                        MetricTile {
                            caption: qsTr("SWITCHES")
                            value: backend.switches > 0 ? backend.switches.toString() : "0"
                            inkColor: win.inkColor
                            dimColor: win.dimColor
                            accentColor: win.accentColor
                        }
                    }
                }
            }
        }

        // Immersion: the same day, with everything but the instrument and the
        // now-line removed. Space enters and leaves; Escape clears selection.
        Item {
            id: zenLayer
            objectName: "zenLayer"
            anchors.fill: parent
            visible: win.zen
            opacity: win.zen ? 1 : 0

            AuroraBackground {
                anchors.fill: parent
                baseColor: theme.background
                deepColor: win.deepColor
                inkColor: win.inkColor
                accentColor: win.accentColor
                lightMode: win.lightMode
                chartColors: win.chartColors
            }

            Label {
                anchors.top: parent.top
                anchors.topMargin: win.compact ? 20 : 26
                anchors.horizontalCenter: parent.horizontalCenter
                text: win.dateTimeText
                color: win.dimColor
                font.family: "JetBrains Mono Nerd Font"
                font.pixelSize: 12
                font.letterSpacing: 1.4
            }

            GaugeDial {
                id: zenDial
                anchors.fill: parent
                anchors.margins: win.compact ? 6 : 10
                chartColors: win.chartColors
                segments: backend.timeline
                totalSeconds: backend.todaySeconds
                nowMs: win.nowMs
                selectedApp: win.selectedApp
                inkColor: win.inkColor
                dimColor: win.dimColor
                accentColor: win.accentColor
                deepColor: win.deepColor
                liveActive: backend.liveActive
                idle: backend.idle
                trackerOnline: backend.trackerOnline
                currentApp: backend.currentApp
                onAppClicked: function(app) { win.toggleAppSelection(app) }
            }

            Rectangle {
                visible: win.selectedInfo !== null
                anchors.left: parent.left
                anchors.bottom: parent.bottom
                anchors.leftMargin: 30
                anchors.bottomMargin: 28
                width: 360
                height: 96
                color: win.panelFill
                radius: theme.radius
                border.width: 1
                border.color: win.panelBorder

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 16
                    spacing: 2
                    Label {
                        text: qsTr("SELECTED APP")
                        color: win.accentColor
                        font.pixelSize: 9
                        font.bold: true
                        font.letterSpacing: 1.8
                    }
                    Label {
                        Layout.fillWidth: true
                        text: win.selectedName
                        color: win.inkColor
                        font.family: "Adwaita Sans"
                        font.pixelSize: 23
                        font.bold: true
                        elide: Text.ElideRight
                    }
                    Label {
                        Layout.fillWidth: true
                        text: win.selectedCategory + "  ·  " + win.compactDuration(win.selectedSeconds)
                              + "  ·  " + win.selectedPercent
                        color: win.dimColor
                        font.family: "JetBrains Mono Nerd Font"
                        font.pixelSize: 11
                        elide: Text.ElideRight
                    }
                }
            }

            Label {
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.rightMargin: 30
                anchors.bottomMargin: 30
                text: win.selectedInfo !== null ? qsTr("Esc clears the app · Space leaves immersion")
                                               : qsTr("Space or Esc leaves immersion")
                color: win.dimColor
                font.family: "JetBrains Mono Nerd Font"
                font.pixelSize: 11
            }
        }
    }

    Popup {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        width: 510
        modal: true
        focus: true
        padding: 24
        closePolicy: Popup.CloseOnEscape
        // The sheet is part of the instrument, not a floating Material chip;
        // it opens at once and stays crisp under the offscreen inspector too.
        enter: Transition {}
        exit: Transition {}
        background: Rectangle {
            color: Qt.rgba(win.deepColor.r, win.deepColor.g, win.deepColor.b, 0.98)
            border.color: Qt.rgba(win.accentColor.r, win.accentColor.g, win.accentColor.b, 0.35)
            border.width: 1
            radius: theme.radius
        }

        ColumnLayout {
            width: 460
            spacing: 12
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                text: qsTr("SHORTCUTS")
                color: win.accentColor
                font.pixelSize: 10
                font.bold: true
                font.letterSpacing: 2.2
                Layout.bottomMargin: 2
            }
            Repeater {
                model: [
                    { keys: "↑  ↓", action: qsTr("Choose an app and isolate its time") },
                    { keys: "Space", action: qsTr("Enter or leave immersion") },
                    { keys: "Esc", action: qsTr("Clear the chosen app, or leave immersion") },
                    { keys: "?", action: qsTr("Show or hide these shortcuts") },
                    { keys: "F1", action: qsTr("Show or hide these shortcuts") },
                    { keys: "Q", action: qsTr("Quit") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 20
                    Label {
                        Layout.preferredWidth: 70
                        text: modelData.keys
                        color: win.accentColor
                        font.family: "JetBrains Mono Nerd Font"
                        font.bold: true
                        font.pixelSize: 12
                    }
                    Label {
                        Layout.fillWidth: true
                        text: modelData.action
                        color: win.inkColor
                        font.pixelSize: 13
                        wrapMode: Text.Wrap
                    }
                }
            }
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: win.panelBorder
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Gnomon measures focused apps in the background with gnomon-tracker.service. No window titles are stored.")
                color: win.dimColor
                font.pixelSize: 11
            }
        }
    }
}
