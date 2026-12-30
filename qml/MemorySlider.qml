import QtQuick
import QtQuick.Controls
import Louhos

// M3 Expressive slider: thick track, thin handle.
Slider {
    id: root
    property int amount // follows the saved value, except while dragging
    Component.onCompleted: value = amount
    onAmountChanged: if (!pressed) value = amount
    from: 1024
    to: Math.max(2048, Math.floor(Core.systemMemoryMb / 1024) * 1024)
    stepSize: 512
    snapMode: Slider.SnapAlways
    implicitWidth: 260
    implicitHeight: 44
    readonly property real at: visualPosition * (availableWidth - 4)
    background: Item {
        anchors.fill: parent
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(0, root.at - 6); height: 16; radius: 8
            color: Theme.primary
        }
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            x: root.at + 10
            width: Math.max(0, parent.width - x); height: 16; radius: 8
            color: Theme.primaryContainer
        }
    }
    handle: Rectangle {
        x: root.at + (4 - width) / 2
        anchors.verticalCenter: parent.verticalCenter
        width: root.pressed ? 2 : 4; height: 40; radius: 2
        color: Theme.primary
        Behavior on width { NumberAnimation { duration: Theme.durEffects } }
    }
}
