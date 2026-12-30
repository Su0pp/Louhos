import QtQuick
import QtQuick.Controls
import Louhos

Item {
    id: root
    signal opened(string id)
    signal newWanted
    signal signInWanted

    Label {
        id: heading
        x: 28; y: 26
        text: qsTr("Library")
        font.pixelSize: 28
        font.weight: Font.Medium
    }

    AccountMenu {
        visible: !hint.visible
        anchors { right: parent.right; rightMargin: 28; verticalCenter: heading.verticalCenter }
        z: 1
        onManage: root.signInWanted()
        onAdd: { root.signInWanted(); Core.accounts.signIn() }
    }

    // Shown until somebody signs in
    Rectangle {
        id: hint
        visible: Core.accounts.count === 0 && Core.instances.count > 0
        anchors { left: parent.left; right: parent.right; top: heading.bottom; margins: 28; topMargin: 18 }
        height: visible ? 60 : 0
        radius: Theme.radiusLgx
        color: Theme.surfaceContainerLow
        Text { x: 20; anchors.verticalCenter: parent.verticalCenter; text: Icons.account; font.family: Theme.iconFont; font.pixelSize: 20; color: Theme.secondary }
        Label {
            anchors { left: parent.left; leftMargin: 54; right: signIn.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
            wrapMode: Text.Wrap
            text: qsTr("Nobody is signed in, so Minecraft starts in its demo mode.")
            color: Theme.textVariant
        }
        M3Button { id: signIn; anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter } style: "tonal"; text: qsTr("Sign in"); onClicked: root.signInWanted() }
    }

    GridView {
        id: grid
        anchors { left: parent.left; right: parent.right; top: hint.visible ? hint.bottom : heading.bottom; bottom: parent.bottom; leftMargin: 22; rightMargin: 14; topMargin: 14 }
        clip: true
        readonly property int columns: Math.max(1, Math.floor((width - 8) / 300))
        cellWidth: Math.floor((width - 8) / columns)
        cellHeight: 142
        bottomMargin: 20
        boundsBehavior: Flickable.StopAtBounds
        interactive: false
        model: Core.instances
        ScrollBar.vertical: ScrollBarM3 {}
        WheelScroller { flick: grid }
        move: Transition { NumberAnimation { properties: "x,y"; duration: Theme.durSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveSpatial } }
        moveDisplaced: move
        displaced: move
        removeDisplaced: move

        delegate: Item {
            id: cell
            required property string instanceId
            required property string name
            required property string version
            required property string colour
            required property int iconIndex
            required property var lastPlayed
            required property var playSeconds
            required property string state_
            required property real progress
            required property string status
            required property string loader
            required property string picture
            readonly property bool preparing: state_ === "preparing"
            width: grid.cellWidth
            height: grid.cellHeight

            Rectangle {
                id: card
                anchors.fill: parent
                anchors.margins: 6
                radius: area.pressed ? Theme.radiusLg : Theme.radiusXl
                color: area.containsMouse ? Theme.surfaceContainerHigh : Theme.surfaceContainer
                border.width: activeFocus ? 2 : 0
                border.color: Theme.primary
                activeFocusOnTab: true
                Keys.onReturnPressed: root.opened(cell.instanceId)
                Accessible.role: Accessible.Button
                Accessible.name: cell.name
                Behavior on radius { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial } }
                Behavior on color { ColorAnimation { duration: Theme.durEffects } }
                MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.opened(cell.instanceId) }

                Tile { id: tile; x: 18; y: 18; art: cell.iconIndex; colour: cell.colour; picture: cell.picture; busy: cell.preparing }
                Column {
                    anchors { left: tile.right; leftMargin: 14; right: play.left; rightMargin: 10; verticalCenter: tile.verticalCenter }
                    spacing: 4
                    Label { width: parent.width; text: cell.name; font.pixelSize: 17; font.weight: Font.Medium; elide: Text.ElideRight }
                    Label { width: parent.width; text: Format.versionLine(cell.version, cell.loader, ""); color: Theme.textVariant; elide: Text.ElideRight }
                }
                PlayButton {
                    id: play
                    anchors { right: parent.right; rightMargin: 16; verticalCenter: tile.verticalCenter }
                    gameState: cell.state_
                    onClicked: gameState === "idle" ? Core.play(cell.instanceId) : Core.stop(cell.instanceId)
                }
                ProgressLine {
                    visible: cell.preparing
                    anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 20; bottomMargin: 14 }
                    implicitHeight: 6
                    value: cell.progress
                }
                Label {
                    visible: !cell.preparing
                    anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 20; bottomMargin: 12 }
                    font.pixelSize: Theme.textSm
                    color: cell.state_ === "running" ? Theme.green : Theme.dark5
                    elide: Text.ElideRight
                    text: cell.state_ === "running" ? (cell.status || qsTr("Running")) : Format.played(cell.lastPlayed, cell.playSeconds)
                }
            }
        }
    }

    Column {
        visible: Core.instances.count === 0
        anchors.centerIn: parent
        spacing: 16
        Tile { anchors.horizontalCenter: parent.horizontalCenter; width: 120; height: 120; art: 0; colour: "blue" }
        Label { anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("Nothing here yet"); font.pixelSize: Theme.textTitle; font.weight: Font.Medium }
        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 380
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            lineHeight: 1.2
            color: Theme.textVariant
            text: qsTr("An instance is its own copy of Minecraft, with its own version, worlds and settings.")
        }
        M3Button { anchors.horizontalCenter: parent.horizontalCenter; icon: Icons.plus; text: qsTr("New instance"); onClicked: root.newWanted() }
    }
}
