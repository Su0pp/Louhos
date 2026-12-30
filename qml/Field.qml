import QtQuick
import QtQuick.Controls
import Louhos

// M3 filled text field.
TextField {
    id: root
    property string icon
    property bool mono: false
    implicitHeight: 44
    leftPadding: icon ? 44 : 16
    rightPadding: 16
    verticalAlignment: TextInput.AlignVCenter
    color: Theme.textColor
    placeholderTextColor: Theme.dark5
    selectionColor: Theme.primary
    selectedTextColor: Theme.primaryText
    font.family: mono ? Theme.monoFont : Theme.font
    font.pixelSize: mono ? Theme.textMd : 14
    selectByMouse: true
    background: Rectangle {
        radius: root.activeFocus ? Theme.radiusMd : height / 2
        color: Theme.surfaceContainerHighest
        border.width: root.activeFocus ? 2 : 0
        border.color: Theme.primary
        Behavior on radius { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial } }
        Text {
            x: 16
            anchors.verticalCenter: parent.verticalCenter
            text: root.icon
            font.family: Theme.iconFont
            font.pixelSize: 18
            color: Theme.textVariant
        }
    }
}
