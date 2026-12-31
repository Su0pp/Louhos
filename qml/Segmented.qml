import QtQuick
import Louhos

// M3 Expressive connected buttons: the chosen one is fully round.
Row {
    id: root
    property var options: [] // [{ value, text, icon }]
    property bool compact: false // only the chosen one keeps its words
    property var value
    property int pad: 32 // around the words
    signal picked(var value)
    spacing: 3
    Repeater {
        model: root.options
        Rectangle {
            required property var modelData
            readonly property bool on: root.value === modelData.value
            readonly property bool small: root.compact && !on && !!modelData.icon
            width: small ? 44 : label.implicitWidth + root.pad
            Accessible.role: Accessible.RadioButton
            Accessible.name: modelData.text
            Accessible.checked: on
            height: 38
            radius: on ? height / 2 : area.pressed ? 4 : Theme.radiusSm
            color: on ? Theme.primary : area.containsMouse ? Theme.surfaceContainerHighest : Theme.surfaceContainerHigh
            Behavior on radius { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial } }
            Behavior on color { ColorAnimation { duration: Theme.durEffects } }
            Label {
                id: label
                anchors.centerIn: parent
                text: parent.small ? parent.modelData.icon : parent.modelData.text
                font.family: parent.small ? Theme.iconFont : Theme.font
                font.pixelSize: parent.small ? 18 : Theme.textMd
                font.weight: Font.Medium
                color: parent.on ? Theme.primaryText : Theme.textVariant
            }
            TipM3 { visible: parent.small && area.containsMouse; text: parent.modelData.text }
            MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.picked(parent.modelData.value) }
        }
    }
}
