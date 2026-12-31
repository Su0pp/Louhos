import QtQuick
import Louhos

// One version of a mod, resource pack or shader instead of the newest, and keeping it.
Dialog_ {
    id: root
    property string instanceId
    property string kind
    property string project
    property string current // the version that's there, if any
    property bool wasLocked
    property string chosen
    property bool all: false // also those for other Minecraft versions
    readonly property var from: Core.modVersions
    readonly property var list: from.project === project ? from.list : []
    readonly property var shown: all ? list : list.filter(v => v.fits || v.id === current)
    readonly property int tall: Math.max(104, Math.min(210, ((parent ? parent.height : 740) - 320) / 2))

    function start(instance, k, p, name, have, locked) {
        instanceId = instance; kind = k; project = p; title = name; current = have; wasLocked = locked
        chosen = ""; all = false; keep.on = locked
        from.look(instance, k, p)
        open()
        settle()
    }
    function settle() {
        if (!list.length || chosen) return
        if (current && list.some(v => v.id === current)) { pick(current); return }
        const best = list.find(v => v.fits && v.stable) || list.find(v => v.fits)
        if (best) pick(best.id)
        else all = true
    }
    function pick(id) {
        chosen = id
        // An older one that isn't kept would be updated again right away.
        const newer = list.findIndex(v => v.fits && v.stable), at = list.findIndex(v => v.id === id)
        keep.on = id === current ? wasLocked : newer >= 0 && at > newer
    }
    Connections { target: root.from; enabled: root.opened; function onChanged() { root.settle() } }

    contentItem: Column {
        width: 580
        spacing: 12
        VersionRows {
            width: 580
            height: root.tall
            picked: root.chosen
            message: root.from.busy ? qsTr("Loading versions") : root.from.error || qsTr("None for this Minecraft version")
            model: root.shown.map(v => ({ id: v.id, title: v.number + (v.type === "beta" ? qsTr(" (beta)") : v.type === "alpha" ? qsTr(" (alpha)") : "") + (v.id === root.current ? qsTr(", installed") : ""),
                                          detail: v.fits ? v.name : qsTr("For Minecraft %1").arg(v.games), odd: !v.fits, date: v.date }))
            onChosen: id => root.pick(id)
        }
        Changelog { width: 580; height: root.tall; ids: root.opened ? Format.since(root.list, root.current, root.chosen) : [] }
        Item {
            width: 580
            height: 44
            Column {
                anchors { left: parent.left; leftMargin: 4; right: keep.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                spacing: 2
                Label { text: qsTr("Keep this version"); font.pixelSize: 14; font.weight: Font.Medium }
                Label { width: parent.width; elide: Text.ElideRight; font.pixelSize: Theme.textSm; color: Theme.textVariant; text: qsTr("Update all leaves it alone until you change it here") }
            }
            Switch_ { id: keep; anchors { right: parent.right; rightMargin: 4; verticalCenter: parent.verticalCenter } Accessible.name: qsTr("Keep this version"); onToggled: on = !on }
        }
        Item {
            width: 580
            height: 40
            Row {
                spacing: 0
                IconButton { icon: Icons.web; tip: qsTr("Its page on Modrinth"); onClicked: Core.modrinth.openPage(root.project) }
                M3Button { visible: root.list.some(v => !v.fits); style: "text"; text: root.all ? qsTr("Only for this Minecraft") : qsTr("Show all"); onClicked: root.all = !root.all }
            }
            Row {
                anchors.right: parent.right
                spacing: 8
                M3Button { style: "text"; text: qsTr("Cancel"); onClicked: root.close() }
                M3Button {
                    readonly property bool same: root.chosen === root.current
                    enabled: root.chosen !== "" && !Core.modrinth.updating && (!same || keep.on !== root.wasLocked)
                    text: root.current === "" ? qsTr("Install") : same ? qsTr("Save") : qsTr("Change")
                    onClicked: { root.close(); if (same) Core.content.setLocked(root.project, keep.on); else Core.modrinth.use(root.instanceId, root.kind, root.project, root.chosen, keep.on) }
                }
            }
        }
    }
}
