import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// One quiet number in the week strip: a short accent stroke, a caption, a value.
Item {
    id: root
    property string caption: ""
    property string value: ""
    property color inkColor: "#dcd7ba"
    property color dimColor: "#727169"
    property color accentColor: "#dcd7ba"
    Layout.fillWidth: true
    Layout.fillHeight: true

    ColumnLayout {
        anchors.fill: parent
        spacing: 3

        Rectangle {
            Layout.preferredWidth: 18
            Layout.preferredHeight: 2
            color: root.accentColor
            opacity: 0.85
        }
        Label {
            Layout.fillWidth: true
            text: root.caption
            color: root.dimColor
            font.pixelSize: 9
            font.bold: true
            font.letterSpacing: 1.2
            elide: Text.ElideRight
        }
        Item { Layout.fillHeight: true }
        Label {
            Layout.fillWidth: true
            text: root.value
            color: root.inkColor
            font.family: "JetBrains Mono Nerd Font"
            font.pixelSize: 25
            font.bold: true
            elide: Text.ElideRight
        }
    }
}
