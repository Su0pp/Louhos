import QtQuick
import Louhos

// A project's picture from Modrinth, or a glyph when there's none (or Qt can't read WebP here).
Rectangle {
    id: root
    property string source
    property string kind: "mod"
    property color surround: Theme.surfaceContainerLow // what it sits on
    width: 48; height: 48
    layer.enabled: opacity < 1 // fades as one picture
    radius: Theme.radiusMd
    color: Theme.surfaceContainerHighest
    Text {
        visible: pic.status !== Image.Ready
        anchors.centerIn: parent
        text: root.kind === "modpack" ? Icons.box : root.kind === "shader" ? Icons.shader : root.kind === "resourcepack" ? Icons.brush : root.kind === "datapack" ? Icons.layers : Icons.puzzle
        font.family: Theme.iconFont
        font.pixelSize: root.width * 0.5
        color: Theme.dark5
    }
    Image {
        id: pic
        anchors.fill: parent
        source: root.source
        sourceSize: Qt.size(96, 96)
        fillMode: Image.PreserveAspectCrop
        asynchronous: true
        visible: status === Image.Ready
    }
    // Rounds the picture's corners by covering them.
    Rectangle { visible: pic.visible; anchors.fill: parent; anchors.margins: -6; radius: root.radius + 6; color: "transparent"; border.width: 6; border.color: root.surround }
}
