import QtQuick
import QtQuick.Controls
import QtQuick.Window
import Louhos

// Which version of a modpack to install.
Dialog_ {
    id: root
    property string project
    property string icon
    property string instanceId // set when changing one that's installed
    property string current
    property string version
    readonly property var packs: Core.packs
    signal installing

    function change(game) { instanceId = game.instanceId; current = game.packVersion; project = game.pack; title = game.name; version = ""; packs.look(project); open() }
    function start(id, name, pic) { instanceId = ""; current = ""; icon = pic || ""; project = id; title = name; version = ""; packs.look(id); open() }
    function settle() {
        if (version || !packs.versions.length) return
        const good = packs.versions.find(v => v.stable)
        version = (good || packs.versions[0]).id
    }
    Connections { target: root.packs; function onVersionsChanged() { root.settle() } }

    contentItem: Column {
        width: 520
        spacing: 16
        Rectangle {
            width: 520
            height: Math.max(150, Math.min(264, Window.height - 260))
            radius: Theme.radiusLgx
            color: Theme.surfaceContainerLow
            ListView {
                id: list
                anchors.fill: parent
                anchors.margins: 6
                clip: true
                interactive: false
                boundsBehavior: Flickable.StopAtBounds
                model: root.packs.versions
                ScrollBar.vertical: ScrollBarM3 {}
                WheelScroller { flick: list }
                delegate: Rectangle {
                    id: row
                    required property var modelData
                    readonly property bool on: root.version === modelData.id
                    width: list.width
                    height: 52
                    radius: on ? 26 : Theme.radiusMd
                    color: on ? Theme.primaryContainer : area.containsMouse ? Theme.surfaceContainerHigh : "transparent"
                    Column {
                        anchors { left: parent.left; leftMargin: 18; right: date.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                        spacing: 2
                        Label { width: parent.width; elide: Text.ElideRight; text: row.modelData.name + (row.modelData.stable ? "" : qsTr(" (beta)")) + (row.modelData.id === root.current ? qsTr(", installed") : ""); font.pixelSize: 14; font.weight: row.on ? Font.Medium : Font.Normal; color: row.on ? Theme.primaryContainerText : Theme.textColor }
                        Label { width: parent.width; elide: Text.ElideRight; text: "Minecraft " + row.modelData.games + (row.modelData.loaders ? ", " + row.modelData.loaders : ""); font.pixelSize: Theme.textSm; color: Theme.textVariant }
                    }
                    Label { id: date; anchors { right: parent.right; rightMargin: 20; verticalCenter: parent.verticalCenter } text: row.modelData.date; font.pixelSize: Theme.textSm; color: Theme.textVariant }
                    MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.version = row.modelData.id }
                }
            }
            Label { visible: list.count === 0; anchors.centerIn: parent; width: parent.width - 40; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; color: Theme.textVariant; text: root.packs.busy ? qsTr("Loading versions") : root.packs.error }
        }
        Label { visible: root.instanceId !== ""; width: 520; wrapMode: Text.Wrap; font.pixelSize: Theme.textSm; color: Theme.textVariant; text: qsTr("Worlds are backed up first. Mods you added and settings you changed stay as they are, and replaced files go to the Trash.") }
        Row {
            anchors.right: parent.right
            spacing: 8
            M3Button { style: "text"; text: qsTr("Cancel"); onClicked: root.close() }
            M3Button { enabled: root.version !== "" && root.version !== root.current; text: root.instanceId ? qsTr("Change") : qsTr("Install"); onClicked: { root.close(); if (root.instanceId) root.packs.update(root.instanceId, root.version); else { root.packs.install(root.project, root.title, root.version, root.icon); root.installing() } } }
        }
    }
}
