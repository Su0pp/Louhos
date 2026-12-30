import QtQuick
import Louhos

// A player's face, or a first letter until it's known.
Item {
    id: root
    property string path
    property string name
    width: 32; height: 32
    Rectangle {
        visible: !face.visible
        anchors.fill: parent
        radius: width * 0.28
        color: Theme.primary
        Label { anchors.centerIn: parent; text: root.name.charAt(0).toUpperCase(); color: Theme.primaryText; font.pixelSize: root.width * 0.5; font.weight: Font.Medium }
    }
    RoundedImage { id: face; anchors.fill: parent; path: root.path; roundness: 28 }
}
