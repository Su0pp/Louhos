import QtQuick
import Louhos

// M3 switch.
Rectangle {
    id: root
    property bool on: false
    signal toggled
    width: 48; height: 28; radius: 14
    color: on ? Theme.primary : Theme.surfaceContainerHighest
    border.width: activeFocus ? 2 : on ? 0 : 2
    border.color: activeFocus ? Theme.textColor : Theme.outline
    activeFocusOnTab: true
    Keys.onReturnPressed: toggled()
    Keys.onSpacePressed: toggled()
    Accessible.role: Accessible.CheckBox
    Accessible.checked: on
    Behavior on color { ColorAnimation { duration: Theme.durEffects } }
    Rectangle {
        readonly property int size: area.pressed ? 24 : root.on ? 20 : 14
        width: size; height: size; radius: size / 2
        x: (root.on ? 34 : 14) - size / 2
        anchors.verticalCenter: parent.verticalCenter
        color: root.on ? Theme.primaryText : Theme.outline
        Behavior on x { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial } }
        Behavior on width { NumberAnimation { duration: Theme.durEffects } }
        Behavior on height { NumberAnimation { duration: Theme.durEffects } }
    }
    MouseArea { id: area; anchors.fill: parent; anchors.margins: -6; cursorShape: Qt.PointingHandCursor; onClicked: root.toggled() }
}
