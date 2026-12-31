import QtQuick
import Louhos

// Minecraft wasn't started, because some of the mods say they don't work together.
Dialog_ {
    id: root
    property string instanceId
    property var pairs: []
    property string world
    property string server
    property bool several: false
    title: several ? qsTr("Some mods don't work together") : qsTr("Two mods don't work together")
    function start(id, list, w, s) { instanceId = id; several = list.length > 1; world = w; server = s; pairs = list; open() }
    // What's off can't be in the way of another either
    function off(file) { Core.switchOff(instanceId, file); pairs = pairs.filter(p => p.oneFile !== file && p.otherFile !== file) }
    contentItem: Column {
        spacing: 18
        Label {
            width: 500; wrapMode: Text.Wrap; lineHeight: 1.25; color: Theme.textVariant
            text: root.pairs.length ? qsTr("Minecraft would stop with an error, so it wasn't started. Switch one of them off, or look for another version in the Mods tab.") : qsTr("That's sorted. Minecraft can start now.")
        }
        Repeater {
            model: root.pairs.slice(0, 3)
            Rectangle {
                id: pair
                required property var modelData
                function short_(s) { return s.length > 22 ? s.slice(0, 21) + "…" : s }
                width: 500
                height: words.height + 80
                radius: Theme.radiusLgx
                color: Theme.surfaceContainerLow
                Label { id: words; x: 18; y: 16; width: parent.width - 36; wrapMode: Text.Wrap; font.pixelSize: 14; font.weight: Font.Medium; text: qsTr("%1 doesn't work with %2").arg(pair.modelData.one).arg(pair.modelData.other) }
                Row {
                    anchors { left: parent.left; leftMargin: 14; bottom: parent.bottom; bottomMargin: 14 }
                    spacing: 8
                    M3Button { style: "tonal"; text: qsTr("Switch off %1").arg(pair.short_(pair.modelData.one)); onClicked: root.off(pair.modelData.oneFile) }
                    M3Button { style: "tonal"; text: qsTr("Switch off %1").arg(pair.short_(pair.modelData.other)); onClicked: root.off(pair.modelData.otherFile) }
                }
            }
        }
        Label { visible: root.pairs.length > 3; text: qsTr("And %1 more").arg(root.pairs.length - 3); color: Theme.textVariant }
        Row {
            anchors.right: parent.right
            spacing: 8
            M3Button { style: "text"; text: qsTr("Cancel"); onClicked: root.close() }
            M3Button { style: root.pairs.length ? "text" : "filled"; text: root.pairs.length ? qsTr("Start anyway") : qsTr("Start Minecraft"); onClicked: { root.close(); Core.playAnyway(root.instanceId, root.world, root.server) } }
        }
    }
}
