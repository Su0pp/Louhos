import QtQuick
import QtQuick.Controls
import Louhos

// Going back to the mods there were before a change.
Dialog_ {
    id: root
    property var game: ({})
    property string chosen
    readonly property var entries: Core.history.entries
    readonly property var entry: entries.find(e => e.id === chosen)
    readonly property bool otherVersion: !!entry && entry.version !== game.version
    title: qsTr("Undo changes")
    function start(g) { game = g; Core.history.instance = g.instanceId; Core.history.refresh(); chosen = entries.length ? entries[0].id : ""; open() }

    contentItem: Column {
        spacing: 16
        Label { width: 520; wrapMode: Text.Wrap; lineHeight: 1.2; color: Theme.textVariant; text: qsTr("Mods, resource packs and shaders go back to what they were at that time. Worlds and the mods' own settings stay as they are.") }
        Rectangle {
            width: 520
            height: root.entries.length ? Math.min(290, list.contentHeight + 12) : 110
            radius: Theme.radiusLgx
            color: Theme.surfaceContainerLow
            ListView {
                id: list
                anchors.fill: parent
                anchors.margins: 6
                clip: true
                interactive: false
                boundsBehavior: Flickable.StopAtBounds
                model: root.entries
                ScrollBar.vertical: ScrollBarM3 {}
                WheelScroller { flick: list }
                delegate: Rectangle {
                    id: row
                    required property var modelData
                    readonly property bool on: root.chosen === modelData.id
                    width: list.width
                    height: 54
                    radius: on ? 27 : Theme.radiusMd
                    color: on ? Theme.primaryContainer : area.containsMouse ? Theme.surfaceContainerHigh : "transparent"
                    Column {
                        anchors { left: parent.left; leftMargin: 18; right: when.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                        spacing: 2
                        Label { width: parent.width; elide: Text.ElideRight; text: row.modelData.why; font.pixelSize: 14; font.weight: row.on ? Font.Medium : Font.Normal; color: row.on ? Theme.primaryContainerText : Theme.textColor }
                        Label { width: parent.width; elide: Text.ElideRight; font.pixelSize: Theme.textSm; color: Theme.textVariant
                                text: Format.versionLine(row.modelData.version, row.modelData.loader, "") + ", " + (row.modelData.mods === 1 ? qsTr("1 mod") : qsTr("%1 mods").arg(row.modelData.mods)) }
                    }
                    Label { id: when; anchors { right: parent.right; rightMargin: 20; verticalCenter: parent.verticalCenter } text: Qt.formatDateTime(row.modelData.when, "d MMM HH:mm"); font.pixelSize: Theme.textSm; color: Theme.textVariant }
                    MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.chosen = row.modelData.id }
                }
            }
            Label { visible: root.entries.length === 0; anchors.centerIn: parent; width: parent.width - 40; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; color: Theme.textVariant; text: qsTr("Nothing to undo yet. Each time you add, update or remove something, what was there before is kept here.") }
        }
        Label { visible: root.otherVersion; width: 520; wrapMode: Text.Wrap; lineHeight: 1.2; font.pixelSize: Theme.textSm; color: Theme.yellow; text: qsTr("This also goes back to Minecraft %1. Worlds you've opened in a newer version may not open in it; their backups are in Worlds.").arg(root.entry ? root.entry.version : "") }
        Row {
            anchors.right: parent.right
            spacing: 8
            M3Button { style: "text"; text: qsTr("Close"); onClicked: root.close() }
            M3Button { enabled: !!root.entry && root.game.state_ === "idle"; text: qsTr("Go back"); onClicked: { root.close(); Core.history.restore(root.chosen) } }
        }
    }
}
