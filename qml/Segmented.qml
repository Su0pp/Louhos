import QtQuick
import Louhos

// M3 Expressive connected buttons: the chosen one is fully round.
Row {
    id: root
    property var options: [] // [{ value, text }]
    property var value
    signal picked(var value)
    spacing: 3
    Repeater {
        model: root.options
        Rectangle {
            required property var modelData
            readonly property bool on: root.value === modelData.value
            width: label.implicitWidth + 32
            height: 38
            radius: on ? height / 2 : area.pressed ? 4 : Theme.radiusSm
            color: on ? Theme.primary : area.containsMouse ? Theme.surfaceContainerHighest : Theme.surfaceContainerHigh
            Behavior on radius { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial } }
            Behavior on color { ColorAnimation { duration: Theme.durEffects } }
            Label {
                id: label
                anchors.centerIn: parent
                text: parent.modelData.text
                font.weight: Font.Medium
                color: parent.on ? Theme.primaryText : Theme.textVariant
            }
            MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.picked(parent.modelData.value) }
        }
    }
}
