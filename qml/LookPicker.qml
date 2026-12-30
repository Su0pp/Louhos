import QtQuick
import Louhos

// Glyph and colour of an instance.
Column {
    id: root
    property int art: 0
    property string colour: "blue"
    property bool colours: true
    property bool glyphs: true
    signal picked(int art, string colour)
    spacing: 10
    Flow {
        visible: root.glyphs
        width: parent.width
        spacing: 3
        Repeater {
            model: Icons.art
            IconButton {
                required property int index
                required property string modelData
                size: 32
                iconSize: 18
                icon: modelData
                checked: root.art === index
                onClicked: root.picked(index, root.colour)
            }
        }
    }
    Row {
        visible: root.colours
        spacing: 8
        Repeater {
            model: Icons.colours
            Rectangle {
                required property string modelData
                readonly property bool on: root.colour === modelData
                width: 30; height: 30
                radius: on ? 10 : 15
                color: Icons.colour(modelData)
                Behavior on radius { NumberAnimation { duration: Theme.durFastSpatial } }
                Text { anchors.centerIn: parent; visible: parent.on; text: Icons.check; font.family: Theme.iconFont; font.pixelSize: 18; color: Theme.bgDark }
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.picked(root.art, parent.modelData) }
            }
        }
    }
}
