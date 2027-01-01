import QtQuick
import QtQuick.Controls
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
    readonly property int tall: Math.max(110, Math.min(230, ((parent ? parent.height : 740) - (instanceId ? 260 : 210)) / 2))
    signal installing

    function change(game) { instanceId = game.instanceId; current = game.packVersion; project = game.pack; title = game.name; version = ""; packs.look(project); open() }
    function start(id, name, pic) { instanceId = ""; current = ""; icon = pic || ""; project = id; title = name; version = ""; packs.look(id); open() }
    function settle() {
        if (version || !packs.versions.length) return
        // For the version and loader that were looked for, if it's a new one
        const f = instanceId ? {} : Core.modrinth.filters
        const fits = v => (!f.version || v.games.split(", ").includes(f.version)) && (!f.loader || !v.loaders || v.loaders.toLowerCase().split(", ").includes(f.loader))
        const good = packs.versions.find(v => v.stable && fits(v)) || packs.versions.find(fits) || packs.versions.find(v => v.stable)
        version = (good || packs.versions[0]).id
    }
    Connections { target: root.packs; function onVersionsChanged() { root.settle() } }

    contentItem: Column {
        width: 560
        spacing: 12
        VersionRows {
            width: 560
            height: root.tall
            picked: root.version
            message: root.packs.busy ? qsTr("Loading versions") : root.packs.error
            model: root.packs.versions.map(v => ({ id: v.id, title: v.name + (v.stable ? "" : qsTr(" (beta)")) + (v.id === root.current ? qsTr(", installed") : ""), detail: "Minecraft " + v.games + (v.loaders ? ", " + v.loaders : ""), date: v.date }))
            onChosen: id => root.version = id
        }
        Changelog { width: 560; height: root.tall; ids: root.opened ? Format.since(root.packs.versions, root.current, root.version) : [] }
        Label { visible: root.instanceId !== ""; width: 560; wrapMode: Text.Wrap; font.pixelSize: Theme.textSm; color: Theme.textVariant; text: qsTr("Worlds are backed up first. Mods you added and settings you changed stay as they are, and replaced files go to the Trash.") }
        Row {
            anchors.right: parent.right
            spacing: 8
            M3Button { style: "text"; text: qsTr("Cancel"); onClicked: root.close() }
            M3Button { enabled: root.version !== "" && root.version !== root.current; text: root.instanceId ? qsTr("Change") : qsTr("Install"); onClicked: { root.close(); if (root.instanceId) root.packs.update(root.instanceId, root.version); else { root.packs.install(root.project, root.title, root.version, root.icon); root.installing() } } }
        }
    }
}
