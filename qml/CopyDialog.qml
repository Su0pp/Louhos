import QtQuick
import Louhos

Dialog_ {
    id: root
    property var game: ({})
    title: qsTr("Copy %1").arg(game.name || "")
    function start(id) { game = Core.instances.get(id); name.text = qsTr("%1 (copy)").arg(game.name); worlds.on = true; shots.on = false; open(); name.selectAll(); name.forceActiveFocus() }
    function go() { close(); Core.packs.copy(game.instanceId, name.text, worlds.on, shots.on) }
    component Choice: Item {
        id: choice
        property string text
        property alias on: toggle.on
        width: 420; height: 34
        Label { anchors.verticalCenter: parent.verticalCenter; text: choice.text; font.pixelSize: 14 }
        Switch_ { id: toggle; anchors { right: parent.right; verticalCenter: parent.verticalCenter } onToggled: on = !on; Accessible.name: choice.text }
    }
    contentItem: Column {
        spacing: 14
        Label { width: 420; wrapMode: Text.Wrap; lineHeight: 1.2; color: Theme.textVariant; text: qsTr("The copy has the same version, mods and settings, and goes its own way from there.") }
        Field { id: name; width: 420; maximumLength: 80; onAccepted: root.go() }
        Choice { id: worlds; text: qsTr("With its worlds") }
        Choice { id: shots; text: qsTr("With its screenshots") }
        Row {
            anchors.right: parent.right
            spacing: 8
            M3Button { style: "text"; text: qsTr("Cancel"); onClicked: root.close() }
            M3Button { text: qsTr("Copy"); onClicked: root.go() }
        }
    }
}
