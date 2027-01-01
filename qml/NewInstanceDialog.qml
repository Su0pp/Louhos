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
    property string picture // a file, instead of the glyph

    function start() {
        Core.versions.search = ""
        Core.versions.kind = "release"
        version = Core.versions.latestRelease
        type = "release"
        art = Math.floor(Math.random() * Icons.art.length)
        colour = Icons.colours[Math.floor(Math.random() * Icons.colours.length)]
        picture = ""
        name.text = ""
        loader.set("", "")
        fast.on = false
        open()
        name.forceActiveFocus()
        if (Core.versions.error) Core.versions.refresh()
    }
    function finish() {
        if (!version || !loader.ready) return
        const id = Core.instances.create(name.text.trim() || name.placeholderText, version, type, art, colour, loader.kind, loader.version)
        if (!id) return
        if (picture) Core.instances.usePicture(id, picture)
        if (Core.shareNew) Core.share(id, Core.shareNew)
        if (fast.visible && fast.on) Core.modrinth.addPerformance(id)
        close()
        created(id)
    }
    Connections { target: Core.instances; function onPictureChosen(path) { if (root.opened) root.picture = path } }
    Connections { target: Core.versions; function onLoaded() { if (root.opened && !root.version) root.version = Core.versions.latestRelease } }

    contentItem: Column {
        width: 560
        spacing: 16
        Row {
            spacing: 18
            Tile { width: 88; height: 88; art: root.art; colour: root.colour; picture: root.picture }
            Column {
                width: 560 - 88 - 18
                anchors.verticalCenter: parent.verticalCenter
                spacing: 12
                Field {
                    id: name
                    width: parent.width
                    placeholderText: root.version ? "Minecraft " + root.version : qsTr("Name")
                    maximumLength: 80
                    onAccepted: root.finish()
                }
                Item {
                    width: parent.width
                    height: 36
                    LookPicker { anchors.verticalCenter: parent.verticalCenter; glyphs: false; art: root.art; colour: root.colour; onPicked: (a, c) => { root.colour = c; root.picture = "" } }
                    M3Button { anchors { right: parent.right; verticalCenter: parent.verticalCenter } style: "tonal"; icon: Icons.image; text: qsTr("Picture"); onClicked: Core.instances.choosePicture() }
                }
            }
        }
        LookPicker { width: 560; colours: false; art: root.picture ? -1 : root.art; colour: root.colour; onPicked: (a, c) => { root.art = a; root.picture = "" } }
        VersionPicker { width: 560; version: root.version; onPicked: (v, t) => { root.version = v; root.type = t } }
        LoaderPicker { id: loader; width: 560; game: root.version }
        Item {
            visible: loader.kind !== ""
            width: 560; height: 44
            Label { y: 3; text: qsTr("Add performance mods"); font.pixelSize: 14; font.weight: Font.Medium }
            Label { y: 24; width: 480; elide: Text.ElideRight; font.pixelSize: Theme.textSm; color: Theme.textVariant; text: (loader.kind === "forge" ? qsTr("Embeddium, FerriteCore, Entity Culling and others") : qsTr("Sodium, Lithium, FerriteCore and others")) + qsTr(", as far as they're out for this version") }
            Switch_ { id: fast; anchors { right: parent.right; verticalCenter: parent.verticalCenter } on: false; onToggled: on = !on; Accessible.name: qsTr("Add performance mods") }
        }
        Row {
            anchors.right: parent.right
            spacing: 8
            M3Button { style: "text"; text: qsTr("Cancel"); onClicked: root.close() }
            M3Button { enabled: root.version !== "" && loader.ready; text: qsTr("Create"); onClicked: root.finish() }
        }
    }
}
