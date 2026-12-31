import QtQuick
import Louhos

// Before looking for the mod that breaks the game.
Dialog_ {
    id: root
    property string instanceId
    title: qsTr("Find the broken mod")
    function start(id) { instanceId = id; safe.on = true; open() }
    contentItem: Column {
        spacing: 20
        Label {
            width: 480; wrapMode: Text.Wrap; lineHeight: 1.25; color: Theme.textVariant
            text: qsTr("Louhos switches half of your mods off, and you start Minecraft to see if the problem is still there. Each answer rules out about half of the mods. With 100 mods it takes around 8 starts.")
        }
        Rectangle {
            width: 480
            height: care.height + 32
            radius: Theme.radiusLgx
            color: Theme.tertiaryContainer
            Text { x: 18; y: 16; text: Icons.world; font.family: Theme.iconFont; font.pixelSize: 20; color: Theme.tertiary }
            Label { id: care; x: 52; y: 16; width: parent.width - 72; wrapMode: Text.Wrap; lineHeight: 1.2; text: qsTr("Try it in a new world. A world you open without some of its mods loses their blocks and items for good.") }
        }
        Item {
            visible: Core.worlds.count > 0
            width: 480; height: 32
            Label { anchors.verticalCenter: parent.verticalCenter; width: 410; wrapMode: Text.Wrap; color: Theme.textVariant; text: qsTr("Back up the worlds first") }
            Switch_ { id: safe; anchors { right: parent.right; verticalCenter: parent.verticalCenter } on: true; onToggled: on = !on; Accessible.name: qsTr("Back up the worlds first") }
        }
        Row {
            anchors.right: parent.right
            spacing: 8
            M3Button { style: "text"; text: qsTr("Cancel"); onClicked: root.close() }
            M3Button { text: qsTr("Begin"); onClicked: { root.close(); Core.startHunt(root.instanceId, safe.on && Core.worlds.count > 0) } }
        }
    }
}
