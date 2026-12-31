import QtQuick
import QtQuick.Controls
import Louhos

// Mods, resource packs and shaders of an instance, or the data packs of a world.
Item {
    id: root
    property var game: ({})
    signal browse(string kind)
    signal loaderWanted
    signal packWanted
    property var newerPack: ({})
    readonly property string instanceId: game.instanceId || ""
    function look() { newerPack = Core.packs.newer(instanceId); Core.packs.check(instanceId) }
    onInstanceIdChanged: look()
    Connections { target: Core.packs; function onNewerChanged(id) { if (id === root.instanceId) root.newerPack = Core.packs.newer(id) } }
    readonly property var content: Core.content
    readonly property bool mods: content.kind === "mod"
    readonly property bool needsLoader: mods && !game.loader
    readonly property string what: mods ? qsTr("mods") : content.kind === "shader" ? qsTr("shaders") : content.kind === "datapack" ? qsTr("data packs") : qsTr("resource packs")

    Rectangle {
        id: pack
        visible: root.mods && !!root.newerPack.id
        width: parent.width
        height: visible ? 56 : 0
        radius: Theme.radiusLgx
        color: Theme.secondaryContainer
        Text { x: 20; anchors.verticalCenter: parent.verticalCenter; text: Icons.box; font.family: Theme.iconFont; font.pixelSize: 20; color: Theme.secondary }
        Label { anchors { left: parent.left; leftMargin: 54; right: go.left; rightMargin: 10; verticalCenter: parent.verticalCenter } elide: Text.ElideRight; text: qsTr("Version %1 of this modpack is out").arg(root.newerPack.name || ""); font.pixelSize: 14; font.weight: Font.Medium }
        M3Button { id: go; enabled: root.game.state_ === "idle"; anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter } text: qsTr("Update modpack"); onClicked: root.packWanted() }
    }
    // A modpack comes with the loader it was tried with, so that isn't suggested there.
    property int asked: 0
    Connections { target: Core.loaders; function onNewestChanged() { ++root.asked } }
    readonly property string newerLoader: { asked; const v = mods && visible && game.loader && !game.pack ? Core.loaders.newer(game.loader, game.version, game.loaderVersion) : ""; return v && Core.remembered("skipLoader/" + game.loader, "") !== v ? v : "" }
    Rectangle {
        id: loaderNews
        anchors.top: pack.bottom
        anchors.topMargin: pack.visible && visible ? 8 : 0
        visible: root.newerLoader !== ""
        width: parent.width
        height: visible ? 56 : 0
        radius: Theme.radiusLgx
        color: Theme.surfaceContainerHigh
        Text { x: 20; anchors.verticalCenter: parent.verticalCenter; text: Icons.puzzle; font.family: Theme.iconFont; font.pixelSize: 20; color: Theme.primary }
        Label { anchors { left: parent.left; leftMargin: 54; right: take.left; rightMargin: 10; verticalCenter: parent.verticalCenter } elide: Text.ElideRight; text: qsTr("%1 %2 is out, this instance has %3").arg(Core.loaders.title(root.game.loader || "")).arg(root.newerLoader).arg(root.game.loaderVersion || ""); font.pixelSize: 14; font.weight: Font.Medium }
        M3Button { id: take; enabled: root.game.state_ === "idle"; anchors { right: skip.left; rightMargin: 2; verticalCenter: parent.verticalCenter } style: "tonal"; text: qsTr("Update"); onClicked: root.updateLoader(root.newerLoader) }
        IconButton { id: skip; anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter } icon: Icons.close; tip: qsTr("Skip this version"); onClicked: { Core.remember("skipLoader/" + root.game.loader, root.newerLoader); ++root.asked } }
    }
    function updateLoader(v) { Core.change(instanceId, { version: game.version, type: game.type, loader: game.loader, loaderVersion: v }, false) }
    Rectangle {
        id: banner
        anchors.top: loaderNews.bottom
        anchors.topMargin: pack.visible || loaderNews.visible ? 8 : 0
        visible: root.content.updates > 0 || Core.modrinth.updating
        width: parent.width
        height: visible ? 56 : 0
        radius: Theme.radiusLgx
        color: Theme.tertiaryContainer
        Text { x: 20; anchors.verticalCenter: parent.verticalCenter; text: Icons.update; font.family: Theme.iconFont; font.pixelSize: 20; color: Theme.tertiary }
        Label {
            x: 54; anchors.verticalCenter: parent.verticalCenter
            text: Core.modrinth.updating ? qsTr("Updating") : root.content.updates === 1 ? qsTr("1 update") : qsTr("%1 updates").arg(root.content.updates)
            font.pixelSize: 14; font.weight: Font.Medium
        }
        ProgressLine { visible: Core.modrinth.updating; anchors { right: parent.right; rightMargin: 20; verticalCenter: parent.verticalCenter } width: 180 }
        M3Button { id: every; visible: !Core.modrinth.updating; anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter } text: qsTr("Update all"); onClicked: Core.modrinth.updateAll() }
        M3Button { visible: !Core.modrinth.updating; anchors { right: every.left; rightMargin: 4; verticalCenter: parent.verticalCenter } style: "text"; text: qsTr("What's new"); onClicked: root.showUpdates() }
    }
    function showUpdates() {
        const out = []
        for (let i = 0; i < content.count; ++i) {
            const at = content.index(i, 0), d = r => content.data(at, 256 + r)
            if (d(11) && !d(8)) out.push({ project: d(5), name: d(2), from: d(3), to: d(6), have: d(10), next: d(11) })
        }
        updatesDialog.start(out)
    }
    UpdatesDialog { id: updatesDialog }
    VersionsDialog { id: versionsDialog }
    function versions(mod) { versionsDialog.start(instanceId, "mod", mod.project, mod.name, mod.versionId, false) }
    ContentView { id: view; words: search.text; Component.onCompleted: of(Core.content) }
    // Another instance or tab starts with everything
    Connections { target: root.content; function onPlaceChanged() { search.text = ""; view.show = "all" } }
    Item {
        id: tools
        visible: root.content.count > 0
        anchors { left: parent.left; right: parent.right; top: banner.bottom; topMargin: visible && (banner.visible || pack.visible || loaderNews.visible) ? 8 : 0 }
        height: visible ? 44 : 0
        Field { id: search; anchors { left: parent.left; right: sort.left; rightMargin: 8 } icon: Icons.search; placeholderText: qsTr("Search %1").arg(root.what); Keys.onEscapePressed: e => { if (text) text = ""; else e.accepted = false } }
        M3Button {
            id: sort
            readonly property var names: ({ all: qsTr("All"), on: qsTr("Switched on"), off: qsTr("Switched off"), newer: qsTr("With an update"), locked: qsTr("Kept at a version"), unknown: qsTr("Not from Modrinth"), spare: qsTr("No longer needed"), clash: qsTr("Don't go together") })
            readonly property var counts: root.content.sorts
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            style: view.show === "all" ? "text" : "tonal"
            icon: Icons.filter
            text: names[view.show]
            onClicked: sorts.opened ? sorts.close() : sorts.at(sort, sort.width - sorts.width, sort.height + 4)
        }
        PopMenu {
            id: sorts
            parent: Overlay.overlay
            closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
            width: 270
            rows: ["all"].concat(root.content.switches ? ["on", "off"] : [], ["newer", "locked", "unknown"], root.mods ? ["spare", "clash"] : [])
                .map(s => ({ text: qsTr("%1 (%2)").arg(sort.names[s]).arg(sort.counts[s] || 0), value: s, on: view.show === s, off: s !== "all" && !sort.counts[s] }))
            onPicked: v => view.show = v
        }
    }
    Rectangle {
        anchors { left: parent.left; right: parent.right; top: tools.bottom; topMargin: tools.visible ? 8 : banner.visible ? 10 : 0; bottom: parent.bottom }
        radius: Theme.radiusLgx
        color: drop.containsDrag ? Theme.primaryContainer : root.content.count ? "transparent" : Theme.surfaceContainerLow
        Behavior on color { ColorAnimation { duration: Theme.durEffects } }
        DropArea {
            id: drop
            anchors.fill: parent
            enabled: !root.needsLoader
            keys: ["text/uri-list"]
            onDropped: d => { root.content.addFiles(d.urls); d.accept(Qt.CopyAction) }
        }
        ListView {
            id: list
            visible: !drop.containsDrag
            anchors.fill: parent
            clip: true
            interactive: false
            boundsBehavior: Flickable.StopAtBounds
            spacing: 3
            bottomMargin: 96 // room for the button
            model: view
            ScrollBar.vertical: ScrollBarM3 {}
            WheelScroller { flick: list }
            delegate: Item {
                id: row
                required property int index
                required property string file
                required property bool on
                required property string name
                required property string version
                required property string icon
                required property string project
                required property string newer
                required property bool fits
                required property bool locked
                required property bool spare
                required property string versionId
                required property int place
                required property string clash
                required property bool lowest
                readonly property bool packs: root.content.kind === "resourcepack"
                readonly property bool first: index === 0
                readonly property bool last: index === list.count - 1
                width: list.width
                height: 64
                Rectangle { visible: row.first || row.last; anchors.fill: parent; radius: Theme.radiusLgx; color: Theme.surfaceContainerLow }
                Rectangle { anchors { fill: parent; topMargin: row.first ? 20 : 0; bottomMargin: row.last ? 20 : 0 } radius: Theme.radiusXs; color: Theme.surfaceContainerLow }
                ProjectIcon { id: pic; x: 12; width: 42; height: 42; anchors.verticalCenter: parent.verticalCenter; source: row.icon; kind: root.content.kind; opacity: row.on || !root.content.switches ? 1 : 0.4 }
                Column {
                    anchors { left: pic.right; leftMargin: 14; right: buttons.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    spacing: 3
                    opacity: row.on || !root.content.switches ? 1 : 0.5
                    Label { width: parent.width; text: row.name; font.pixelSize: 14; font.weight: Font.Medium; elide: Text.ElideRight }
                    Row {
                        width: parent.width
                        spacing: 5
                        Text { id: kept; visible: row.locked; anchors.verticalCenter: parent.verticalCenter; text: Icons.lock; font.family: Theme.iconFont; font.pixelSize: 13; color: Theme.textVariant }
                        Label {
                            width: parent.width - (kept.visible ? kept.width + 5 : 0); font.pixelSize: Theme.textSm; elide: Text.ElideRight
                            color: row.clash && row.on ? Theme.red : row.newer && !row.locked ? Theme.tertiary : row.fits ? Theme.textVariant : Theme.yellow
                            text: row.clash && row.on ? qsTr("Doesn't work with %1").arg(row.clash) : (row.newer && row.locked ? qsTr("%1 is kept, %2 is out").arg(row.version).arg(row.newer) : row.newer ? qsTr("%1 to %2").arg(row.version).arg(row.newer) : row.fits ? row.version || row.file
                                : row.packs ? qsTr("Made for another Minecraft version, so parts of it may look wrong")
                                : qsTr("%1, not made for %2").arg(row.version).arg(Format.versionLine(root.game.version, root.game.loader, ""))) + (row.spare ? qsTr("  ·  a library nothing here needs") : "")
                        }
                    }
                }
                Row {
                    id: buttons
                    anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter }
                    spacing: 6
                    IconButton { visible: row.packs && row.on && view.show === "all" && search.text === "" && !(row.place === 0 && row.lowest); enabled: root.game.state_ === "idle" && row.place > 0; icon: Icons.up; tip: qsTr("Over the one above"); onClicked: root.content.move(row.file, true) }
                    IconButton { visible: row.packs && row.on && view.show === "all" && search.text === "" && !(row.place === 0 && row.lowest); enabled: root.game.state_ === "idle" && !row.lowest; icon: Icons.down; tip: qsTr("Under the one below"); onClicked: root.content.move(row.file, false) }
                    IconButton { visible: row.newer !== "" && !row.locked; enabled: !Core.modrinth.updating; icon: Icons.update; iconColor: Theme.tertiary; tip: qsTr("Update"); onClicked: Core.modrinth.update(row.project) }
                    IconButton { visible: row.project !== ""; icon: Icons.tag; tip: qsTr("Versions and what changed"); onClicked: versionsDialog.start(root.instanceId, root.content.kind, row.project, row.name, row.versionId, row.locked) }
                    IconButton { icon: Icons.trash; tip: qsTr("Move to Trash"); onClicked: root.content.remove(row.file) }
                    Switch_ { visible: root.content.switches; enabled: root.mods || root.game.state_ === "idle"; opacity: enabled ? 1 : 0.4; anchors.verticalCenter: parent.verticalCenter; on: row.on; Accessible.name: row.name; onToggled: root.content.setEnabled(row.file, !row.on) }
                }
            }
        }
        Column {
            visible: list.count === 0 || drop.containsDrag
            anchors.centerIn: parent
            width: Math.min(400, parent.width - 40)
            spacing: 16
            Label {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                lineHeight: 1.2
                color: Theme.textVariant
                text: drop.containsDrag ? qsTr("Drop to add")
                    : root.content.busy ? ""
                    : root.content.count > 0 ? qsTr("Nothing matches")
                    : root.needsLoader ? qsTr("Mods need a mod loader, and this instance has none.")
                    : qsTr("No %1 yet. Add some from Modrinth, or drop files here.").arg(root.what)
            }
            M3Button { visible: root.mods && root.content.count === 0 && !root.needsLoader && !root.content.busy && !drop.containsDrag; anchors.horizontalCenter: parent.horizontalCenter; style: "tonal"; icon: Icons.speed; text: qsTr("Add performance mods"); onClicked: Core.modrinth.addPerformance(root.instanceId) }
            M3Button { visible: root.needsLoader && !root.content.busy; enabled: root.game.state_ === "idle"; anchors.horizontalCenter: parent.horizontalCenter; style: "tonal"; text: qsTr("Pick a mod loader"); onClicked: root.loaderWanted() }
        }
    }

    signal askName(string title, string words, string now, string action, var then)
    SetsButton {
        visible: root.mods && (root.content.count > 0 || some)
        anchors { left: parent.left; bottom: parent.bottom; bottomMargin: 22 }
        idle: root.game.state_ === "idle"
        onAskName: (t, w, n, a, f) => root.askName(t, w, n, a, f)
    }
    AddButton { visible: !root.needsLoader; text: qsTr("Add %1").arg(root.what); onClicked: root.browse(root.content.kind) }
}
