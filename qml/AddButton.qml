import QtQuick
import Louhos

// M3 extended floating action button, at the bottom right of whatever it's in.
Rectangle {
    id: root
    property string text
    property string icon: Icons.plus
    signal clicked
    anchors { right: parent.right; bottom: parent.bottom; bottomMargin: 22 }
    width: line.width + 48; height: 56
    radius: area.pressed ? 28 : Theme.radiusLg
    color: Theme.primaryContainer
    opacity: enabled ? 1 : 0.5
    activeFocusOnTab: true
    border.width: activeFocus ? 2 : 0
    border.color: Theme.primary
    Keys.onReturnPressed: clicked()
    Keys.onSpacePressed: clicked()
    Accessible.role: Accessible.Button
    Accessible.name: text
    Behavior on radius { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial } }
    Rectangle { anchors.fill: parent; radius: parent.radius; color: Theme.primaryContainerText; opacity: area.containsMouse ? Theme.hoverOpacity : 0 }
    Row {
        id: line
        anchors.centerIn: parent
        spacing: 10
        Text { anchors.verticalCenter: parent.verticalCenter; text: root.icon; font.family: Theme.iconFont; font.pixelSize: 22; color: Theme.primaryContainerText }
        Label { anchors.verticalCenter: parent.verticalCenter; text: root.text; font.pixelSize: Theme.textLg; font.weight: Font.Medium; color: Theme.primaryContainerText }
    }
    MouseArea { id: area; anchors.fill: parent; enabled: root.enabled; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.clicked() }
}
