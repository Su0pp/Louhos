import QtQuick
import Louhos

Dialog_ {
    id: root
    signal created(string id)
    title: qsTr("New instance")
    property string version
    property string type: "release"
    property int art: 0
    property string colour: "blue"

    function start() {
        Core.versions.search = ""
        Core.versions.kind = "release"
        version = Core.versions.latestRelease
        type = "release"
        art = Math.floor(Math.random() * Icons.art.length)
        colour = Icons.colours[Math.floor(Math.random() * Icons.colours.length)]
        name.text = ""
        open()
        name.forceActiveFocus()
        if (Core.versions.error) Core.versions.refresh()
    }
    function finish() {
        if (!version) return
        const id = Core.instances.create(name.text.trim() || name.placeholderText, version, type, art, colour)
        if (id) { close(); created(id) }
    }
    Connections { target: Core.versions; function onLoaded() { if (root.opened && !root.version) root.version = Core.versions.latestRelease } }

    contentItem: Column {
        width: 560
        spacing: 16
        Row {
            spacing: 18
            Tile { width: 88; height: 88; art: root.art; colour: root.colour }
            Field {
                id: name
                width: 560 - 88 - 18
                anchors.verticalCenter: parent.verticalCenter
                placeholderText: root.version ? "Minecraft " + root.version : qsTr("Name")
                maximumLength: 80
                onAccepted: root.finish()
            }
        }
        LookPicker { width: 560; art: root.art; colour: root.colour; onPicked: (a, c) => { root.art = a; root.colour = c } }
        VersionPicker { width: 560; version: root.version; onPicked: (v, t) => { root.version = v; root.type = t } }
        Row {
            anchors.right: parent.right
            spacing: 8
            M3Button { style: "text"; text: qsTr("Cancel"); onClicked: root.close() }
            M3Button { enabled: root.version !== ""; text: qsTr("Create"); onClicked: root.finish() }
        }
    }
}
