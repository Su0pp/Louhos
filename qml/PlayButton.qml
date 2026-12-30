import QtQuick
import Louhos

// Play, or what's going on instead: cancel while getting ready (with a progress ring), stop while running.
Rectangle {
    id: root
    property string gameState: "idle"
    property real progress: -1
    property bool wide: false
    readonly property bool idle: gameState === "idle"
    readonly property color ink: idle ? Theme.primaryText : gameState === "running" ? Theme.bgDark : Theme.primaryContainerText
    signal clicked
    implicitHeight: wide ? 56 : 44
    implicitWidth: wide ? row.implicitWidth + 48 : implicitHeight
    radius: area.pressed ? Theme.radiusMd : idle ? height / 2 : Theme.radiusLg
    color: idle ? Theme.primary : gameState === "running" ? Theme.green : Theme.primaryContainer
    scale: area.pressed ? 0.95 : 1
    activeFocusOnTab: true
    border.width: activeFocus ? 2 : 0
    border.color: Theme.textColor
    Keys.onReturnPressed: clicked()
    Keys.onSpacePressed: clicked()
    Accessible.role: Accessible.Button
    Accessible.name: label.text
    Behavior on radius { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial } }
    Behavior on scale { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial } }
    Behavior on color { ColorAnimation { duration: Theme.durEffects } }

    Rectangle { anchors.fill: parent; radius: parent.radius; color: root.ink; opacity: area.containsMouse ? Theme.hoverOpacity : 0 }
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 10
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: root.idle ? Icons.play : root.gameState === "running" ? Icons.stop : Icons.close
            font.family: Theme.iconFont
            font.pixelSize: root.wide ? 24 : 22
            color: root.ink
        }
        Label {
            id: label
            visible: root.wide
            anchors.verticalCenter: parent.verticalCenter
            text: root.idle ? qsTr("Play") : root.gameState === "running" ? qsTr("Stop") : qsTr("Cancel")
            font.pixelSize: 17
            font.weight: Font.Medium
            color: root.ink
        }
    }
    MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.clicked() }
}
