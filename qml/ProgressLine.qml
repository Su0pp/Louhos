import QtQuick
import Louhos

// M3 Expressive progress: thick and rounded; slides back and forth when the end isn't known.
Item {
    id: root
    property real value: -1
    implicitHeight: 8
    clip: true
    Rectangle { anchors.fill: parent; radius: 4; color: Theme.primaryContainer }
    Rectangle {
        visible: root.value >= 0
        width: Math.max(8, parent.width * root.value); height: parent.height; radius: 4
        color: Theme.primary
        Behavior on width { NumberAnimation { duration: 160 } }
    }
    Rectangle {
        id: slide
        visible: root.value < 0
        width: parent.width * 0.3; height: parent.height; radius: 4
        color: Theme.primary
        SequentialAnimation on x {
            running: slide.visible && root.visible
            loops: Animation.Infinite
            NumberAnimation { from: 0; to: root.width * 0.7; duration: 900; easing.type: Easing.InOutCubic }
            NumberAnimation { from: root.width * 0.7; to: 0; duration: 900; easing.type: Easing.InOutCubic }
        }
    }
}
