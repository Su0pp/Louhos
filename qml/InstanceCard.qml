import QtQuick
import Louhos

Item {
    id: cell
    property string instanceId
    property var game: Core.instances.get(instanceId)
    readonly property string state_: game.state_ || "idle"
    readonly property bool preparing: state_ === "preparing"
    signal opened
    signal menuWanted(var item, real x, real y)
    height: 142
    // Keeps showing the last while it's going away
    Connections { target: Core.instances; function onInstanceChanged(id) { if (id === cell.instanceId) { const g = Core.instances.get(id); if (g.instanceId) cell.game = g } } }

    Rectangle {
        anchors.fill: parent
        anchors.margins: 6
        radius: area.pressed ? Theme.radiusLg : Theme.radiusXl
        color: area.containsMouse ? Theme.surfaceContainerHigh : Theme.surfaceContainer
        border.width: activeFocus ? 2 : 0
        border.color: Theme.primary
        activeFocusOnTab: true
        Keys.onReturnPressed: cell.opened()
        Keys.onMenuPressed: cell.menuWanted(cell, 40, 60)
        Accessible.role: Accessible.Button
        Accessible.name: cell.game.name || ""
        Behavior on radius { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial } }
        Behavior on color { ColorAnimation { duration: Theme.durEffects } }
        MouseArea {
            id: area
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            cursorShape: Qt.PointingHandCursor
            onClicked: m => m.button === Qt.RightButton ? cell.menuWanted(area, m.x, m.y) : cell.opened()
        }

        Tile { id: tile; x: 18; y: 18; art: cell.game.iconIndex || 0; colour: cell.game.colour || "blue"; picture: cell.game.picture || ""; busy: cell.preparing }
        Column {
            anchors { left: tile.right; leftMargin: 14; right: play.left; rightMargin: 10; verticalCenter: tile.verticalCenter }
            spacing: 4
            Label { width: parent.width; text: cell.game.name || ""; font.pixelSize: 17; font.weight: Font.Medium; elide: Text.ElideRight }
            Label { width: parent.width; text: (cell.game.version || "") + (cell.game.loader ? ", " + Core.loaders.title(cell.game.loader) : ""); color: Theme.textVariant; elide: Text.ElideRight }
        }
        PlayButton {
            id: play
            anchors { right: parent.right; rightMargin: 16; verticalCenter: tile.verticalCenter }
            gameState: cell.state_
            onClicked: gameState === "idle" ? Core.play(cell.instanceId) : Core.stop(cell.instanceId)
        }
        ProgressLine {
            visible: cell.preparing
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 20; bottomMargin: 10 }
            implicitHeight: 6
            value: cell.game.progress === undefined ? -1 : cell.game.progress
        }
        Label {
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 20; bottomMargin: cell.preparing ? 20 : 12 }
            font.pixelSize: Theme.textSm
            color: cell.state_ === "running" ? Theme.green : Theme.dark5
            elide: Text.ElideRight
            text: cell.preparing ? Format.progress(cell.game) : cell.state_ === "running" ? (cell.game.status || qsTr("Running")) : Format.played(cell.game.lastPlayed, cell.game.playSeconds || 0)
        }
    }
}
