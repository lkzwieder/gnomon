import QtQuick

// A small equalizer that only breathes while a live span is open.
Item {
    id: root
    property bool active: false
    property color barColor: "#dcd7ba"
    width: 92
    height: 26
    opacity: active ? 1 : 0.42

    Row {
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        spacing: 3
        Repeater {
            model: [7, 14, 9, 20, 12, 24, 8, 17, 11, 22, 6, 15, 10, 19, 8, 13, 6, 16]
            delegate: Rectangle {
                required property int index
                required property var modelData
                width: 2.5
                height: modelData
                radius: 1
                color: root.barColor
                opacity: 0.8
                SequentialAnimation on height {
                    loops: Animation.Infinite
                    running: root.active
                    NumberAnimation {
                        from: modelData * 0.55
                        to: Math.min(26, modelData * 1.25 + (index % 3) * 2)
                        duration: 520 + (index % 5) * 90
                        easing.type: Easing.InOutSine
                    }
                    NumberAnimation {
                        from: Math.min(26, modelData * 1.25 + (index % 3) * 2)
                        to: modelData * 0.55
                        duration: 480 + (index % 4) * 110
                        easing.type: Easing.InOutSine
                    }
                }
            }
        }
    }
}
