import QtQuick
import QtQuick.Controls
import Louhos

Item {
    id: root
    property string instanceId
    property string tab: "mod" // mod, resourcepack, shader, datapack (from worlds), worlds, servers, schematics, shots, log, settings
    readonly property bool mods: tab === "mod" && !!game.loader
    property string worldName // whose data packs are shown
    readonly property bool contentTab: ["mod", "resourcepack", "shader", "datapack"].includes(tab)
    // contentTab may not have caught up yet when this runs
    onTabChanged: if (["mod", "resourcepack", "shader", "datapack"].includes(tab)) Core.content.kind = tab
                  else if (tab === "schematics" && instanceId) { if (Core.schematics.instance === instanceId) Core.schematics.refresh(); else Core.schematics.instance = instanceId }
    property bool browsing: false
    property var game: ({})
    signal back
    signal packWanted(var game)
    property var findings: []
    Connections { target: Core; function onCrashChanged(id) { if (id === root.instanceId) root.findings = Core.crash(id) } }
    signal deleteWanted(string id)
    signal copyWanted(string id)
    signal exportWanted(string id)
    signal groupWanted(string id)
    signal askName(string title, string words, string now, string action, var then)

    // Keeps showing the last one while fading out.
    function load() { if (instanceId) { const g = Core.instances.get(instanceId); if (g.instanceId) game = g } }
    onInstanceIdChanged: { load(); browsing = false; if (instanceId && tab === "datapack") tab = "worlds"; if (instanceId) { Core.content.instance = instanceId; Core.worlds.instance = instanceId; Core.shots.instance = instanceId; Core.modSets.instance = instanceId; Core.hunt.instance = instanceId; if (tab === "schematics") Core.schematics.instance = instanceId; findings = Core.crash(instanceId) } }
    Connections { target: Core.instances; function onInstanceChanged(id) { if (id === root.instanceId) root.load() } }
    readonly property string state_: game.state_ || "idle"
    readonly property bool idle: state_ === "idle"
    readonly property bool hunting: !!game.hunting || (Core.hunt.reading && Core.hunt.instance === instanceId)
    readonly property bool free: idle && !hunting // to change its mods
    Connections { target: Core.hunt; function onFinished(id) { if (id === root.instanceId) { root.browsing = false; root.tab = "mod" } } }

    BrowsePage {
        id: browse
        anchors.fill: parent
        z: 2
        visible: root.browsing
        game: root.game
        world: root.worldName
        onBack: root.browsing = false
    }
    Item {
    id: main
    anchors.fill: parent
    visible: !root.browsing
    IconButton { x: 18; y: 18; icon: Icons.back; tip: qsTr("Library"); onClicked: root.back() }

    Tile { id: tile; x: 30; y: 70; width: 112; height: 112; art: root.game.iconIndex || 0; colour: root.game.colour || "blue"; picture: root.game.picture || ""; busy: root.state_ === "preparing" }
    Column {
        anchors { left: tile.right; leftMargin: 22; right: play.left; rightMargin: 20; verticalCenter: tile.verticalCenter }
        spacing: 6
        Label { width: parent.width; text: root.game.name || ""; font.pixelSize: 30; font.weight: Font.Medium; elide: Text.ElideRight }
        Label { width: parent.width; text: Format.versionLine(root.game.version, root.game.loader, root.game.loaderVersion); font.pixelSize: Theme.textLg; color: Theme.textVariant; elide: Text.ElideRight }
        Label {
            width: parent.width
            elide: Text.ElideRight
            color: root.state_ === "running" ? Theme.green : Theme.dark5
            text: root.state_ === "running" ? (root.game.status || qsTr("Running")) : root.state_ === "preparing" ? Format.progress(root.game)
                : Format.played(root.game.lastPlayed, root.game.playSeconds || 0)
        }
    }
    PlayButton {
        id: play
        wide: true
        anchors { right: parent.right; rightMargin: 28; verticalCenter: tile.verticalCenter }
        gameState: root.state_
        onClicked: root.idle ? Core.play(root.instanceId) : Core.stop(root.instanceId)
    }
    ProgressLine {
        id: line
        visible: root.state_ === "preparing"
        anchors { left: tile.left; right: play.right; top: tile.bottom; topMargin: 14 }
        value: root.game.progress === undefined ? -1 : root.game.progress
    }

    Item {
        id: bar
        anchors { left: tile.left; right: play.right; top: line.bottom; topMargin: 16 }
        height: 40
        Segmented {
            anchors.verticalCenter: parent.verticalCenter
            compact: bar.width < 950
            pad: 25
            options: [{ value: "mod", text: qsTr("Mods"), icon: Icons.puzzle }, { value: "resourcepack", text: qsTr("Resource packs"), icon: Icons.brush }, { value: "shader", text: qsTr("Shaders"), icon: Icons.shader },
                      { value: "worlds", text: qsTr("Worlds"), icon: Icons.world }, { value: "servers", text: qsTr("Servers"), icon: Icons.server }, { value: "schematics", text: qsTr("Schematics"), icon: Icons.blueprint }, { value: "shots", text: qsTr("Screenshots"), icon: Icons.image }, { value: "log", text: qsTr("Log"), icon: Icons.logText }, { value: "settings", text: qsTr("Settings"), icon: Icons.settings }]
            value: root.tab === "datapack" ? "worlds" : root.tab
            onPicked: v => root.tab = v
        }
        Row {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            IconButton { visible: root.contentTab && root.tab !== "datapack"; enabled: root.free; icon: Icons.undo; tip: qsTr("Undo changes"); onClicked: historyDialog.start(root.game) }
            IconButton { visible: root.tab === "servers"; icon: Icons.refresh; tip: qsTr("Ask again"); onClicked: Core.servers.look() }
            IconButton { icon: Icons.folder; tip: qsTr("Open its folder"); onClicked: root.contentTab ? Core.content.openFolder() : root.tab === "worlds" ? Core.worlds.openFolder() : root.tab === "schematics" ? Core.schematics.openFolder() : root.tab === "shots" ? Core.shots.openFolder() : Core.instances.openFolder(root.instanceId) }
            IconButton { visible: root.mods; enabled: root.free; icon: Icons.speed; tip: qsTr("Add performance mods"); onClicked: Core.modrinth.addPerformance(root.instanceId) }
            IconButton { id: more; icon: Icons.more; tip: extras.opened ? "" : qsTr("More"); onClicked: extras.opened ? extras.close() : extras.at(more, more.width - extras.width, more.height + 4) }
        }
        PopMenu {
            id: extras
            parent: Overlay.overlay
            closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
            rows: [{ text: qsTr("Make a copy"), icon: Icons.copy, value: "copy", off: !root.free }, { text: qsTr("Export as a modpack"), icon: Icons.export_, value: "export", off: root.hunting },
                   { text: qsTr("Check and repair files"), icon: Icons.repair, value: "repair", off: !root.idle },
                   { text: qsTr("Find the broken mod"), icon: Icons.search, value: "hunt", off: !root.free || !root.game.loader }, { line: true }, { text: qsTr("Move to Trash"), icon: Icons.trash, value: "trash", danger: true, off: !root.idle }]
            onPicked: v => { if (v === "copy") root.copyWanted(root.instanceId); else if (v === "export") root.exportWanted(root.instanceId); else if (v === "repair") Core.repair(root.instanceId); else if (v === "hunt") huntDialog.start(root.instanceId); else root.deleteWanted(root.instanceId) }
        }
    }

    Item {
        id: worldBar
        visible: root.tab === "datapack"
        anchors { left: tile.left; leftMargin: -8; right: play.right; top: bar.bottom; topMargin: visible ? 10 : 0 }
        height: visible ? 42 : 0
        IconButton { id: toWorlds; anchors.verticalCenter: parent.verticalCenter; icon: Icons.back; tip: qsTr("Worlds"); onClicked: root.tab = "worlds" }
        Label { anchors { left: toWorlds.right; leftMargin: 6; right: parent.right; verticalCenter: parent.verticalCenter } elide: Text.ElideRight; text: qsTr("Data packs of %1").arg(root.worldName); font.pixelSize: Theme.textLg; font.weight: Font.Medium }
    }
    HuntPanel {
        visible: root.tab === "mod" && root.hunting
        anchors { left: tile.left; right: play.right; top: bar.bottom; topMargin: 12; bottom: parent.bottom; bottomMargin: 24 }
        game: root.game
        onVersionsWanted: m => content.versions(m)
        onLogWanted: root.tab = "log"
    }
    ContentTab {
        id: content
        visible: root.contentTab && !(root.tab === "mod" && root.hunting)
        anchors { left: tile.left; right: play.right; top: worldBar.bottom; topMargin: 12; bottom: parent.bottom }
        game: root.game
        onBrowse: kind => { root.browsing = true; browse.start(kind) }
        onLoaderWanted: versionDialog.start()
        onPackWanted: root.packWanted(root.game)
        onAskName: (t, w, n, a, f) => root.askName(t, w, n, a, f)
    }
    WorldsTab {
        visible: root.tab === "worlds"
        anchors { left: tile.left; right: play.right; top: bar.bottom; topMargin: 12; bottom: parent.bottom }
        game: root.game
        onPacksWanted: (folder, name) => { root.worldName = name; Core.content.world = folder; root.tab = "datapack" }
        onTrashWanted: (folder, name) => { worldDialog.folder = folder; worldDialog.name = name; worldDialog.open() }
    }
    ServersTab {
        visible: root.tab === "servers"
        anchors { left: tile.left; right: play.right; top: bar.bottom; topMargin: 12; bottom: parent.bottom }
        game: root.game
    }
    SchematicsTab {
        visible: root.tab === "schematics"
        anchors { left: tile.left; right: play.right; top: bar.bottom; topMargin: 12; bottom: parent.bottom }
        game: root.game
        onLitematicaWanted: { root.browsing = true; browse.find("mod", "Litematica") }
        onAskName: (t, w, n, a, f) => root.askName(t, w, n, a, f)
    }
    ShotsTab {
        instanceId: root.instanceId
        visible: root.tab === "shots"
        anchors { left: tile.left; right: play.right; top: bar.bottom; topMargin: 12; bottom: parent.bottom }
        onOpened: row => viewer.start(row)
    }
    CrashCard {
        id: card
        readonly property bool shown: root.tab === "log" && root.findings.length > 0
        opacity: root.tab === "log" ? 1 : 0
        enabled: root.tab === "log"
        anchors { left: tile.left; right: play.right; top: bar.bottom; topMargin: 12 }
        findings: root.tab === "log" ? root.findings : []
        game: root.game
        onSearch: what => { root.browsing = true; browse.find("mod", what) }
        onSettingsWanted: root.tab = "settings"
        onHuntWanted: huntDialog.start(root.instanceId)
        hunting: root.hunting
    }
    LogPanel {
        visible: root.tab === "log"
        anchors { left: tile.left; right: play.right; top: card.shown ? card.bottom : bar.bottom; topMargin: 12; bottom: parent.bottom; bottomMargin: 24 }
        instanceId: root.game.instanceId || ""
        onShareWanted: l => shareDialog.start(l)
    }

    Flickable {
        id: settings
        visible: root.tab === "settings"
        anchors { left: tile.left; right: play.right; top: bar.bottom; topMargin: 12; bottom: parent.bottom }
        contentHeight: form.height + 28
        clip: true
        interactive: false
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBarM3 {}
        WheelScroller { flick: settings; chain: true }
        Column {
            id: form
            width: parent.width
            spacing: 3
            function set(key, value) { const o = {}; o[key] = value; Core.instances.update(root.game.instanceId, o) }

            SettingRow {
                first: true
                title: qsTr("Name")
                SettingField { width: 300; maximumLength: 80; value: root.game.name || ""; onSaved: t => { if (t.trim()) form.set("name", t) } }
            }
            SettingRow {
                id: versionRow
                property int asked: 0
                Connections { target: Core.loaders; function onNewestChanged() { ++versionRow.asked } }
                readonly property string newer: { asked; return settings.visible && root.game.loader ? Core.loaders.newer(root.game.loader, root.game.version, root.game.loaderVersion) : "" }
                title: qsTr("Version and mod loader")
                detail: newer ? qsTr("%1 %2 is out, this instance has %3.").arg(Core.loaders.title(root.game.loader)).arg(newer).arg(root.game.loaderVersion) + (root.game.pack ? " " + qsTr("The modpack was made with the one it has.") : "") : qsTr("Mods made for another version may not work.")
                Row {
                spacing: 8
                M3Button { visible: versionRow.newer !== ""; enabled: root.free; text: qsTr("Update"); onClicked: content.updateLoader(versionRow.newer) }
                M3Button { enabled: root.free; style: "tonal"; icon: Icons.pencil; text: (root.game.version || "") + (root.game.loader ? ", " + Core.loaders.title(root.game.loader) : ""); onClicked: versionDialog.start() }
                }
            }
            SettingRow {
                visible: !!root.game.pack
                title: qsTr("Modpack version")
                detail: qsTr("From Modrinth")
                M3Button { enabled: root.free; style: "tonal"; icon: Icons.box; text: qsTr("Change"); onClicked: root.packWanted(root.game) }
            }
            SettingRow {
                title: qsTr("Look")
                M3Button { style: "tonal"; icon: root.game.picture ? Icons.image : Icons.art[root.game.iconIndex || 0]; text: qsTr("Change"); onClicked: lookDialog.open() }
            }
            SettingRow {
                title: qsTr("Group")
                detail: qsTr("Its heading in the library")
                M3Button { style: "tonal"; icon: Icons.tag; text: root.game.group || qsTr("None"); onClicked: root.groupWanted(root.instanceId) }
            }
            SettingRow {
                title: qsTr("Game settings in common")
                detail: root.game.share ? qsTr("What you change here while playing goes for every instance that shares it, and the other way round.") : qsTr("Pick what this instance shares with others.")
                ShareChooser { share: root.game.share || ""; onSaved: s => Core.share(root.instanceId, s) }
            }
            SettingRow {
                title: qsTr("Memory")
                detail: root.game.memoryMb > 0 ? Format.memory(root.game.memoryMb) : qsTr("%1, as set in Settings").arg(Format.memory(Core.defaultMemoryMb))
                Row {
                    spacing: 6
                    MemoryField { anchors.verticalCenter: parent.verticalCenter; amount: root.game.memoryMb > 0 ? root.game.memoryMb : Core.defaultMemoryMb; onSaved: mb => form.set("memoryMb", mb) }
                    IconButton { anchors.verticalCenter: parent.verticalCenter; enabled: root.game.memoryMb > 0; icon: Icons.refresh; tip: qsTr("Use the default"); onClicked: form.set("memoryMb", 0) }
                }
            }
            SettingRow {
                title: qsTr("Window")
                detail: Format.windowNote(root.game.window || "")
                WindowChooser {
                    inherits: true
                    mode: root.game.window || ""
                    w: root.game.width || 0
                    h: root.game.height || 0
                    onSaved: v => Core.instances.update(root.game.instanceId, { window: v.mode, width: v.width, height: v.height })
                }
            }
            component Choice: Segmented {
                property string key
                options: [{ value: "", text: qsTr("As in Settings") }, { value: "on", text: qsTr("On") }, { value: "off", text: qsTr("Off") }]
                value: root.game[key] || ""
                onPicked: v => form.set(key, v)
            }
            SettingRow {
                visible: Core.hasVulkan(root.game.version || "")
                title: qsTr("Graphics")
                detail: root.game.graphics ? Format.graphicsNote(root.game.graphics) : Format.graphicsNote(Core.graphics)
                Choice { key: "graphics"; options: [{ value: "", text: qsTr("As in Settings") }, { value: "game", text: qsTr("As in Minecraft") }, { value: "opengl", text: "OpenGL" }, { value: "vulkan", text: "Vulkan" }] }
            }
            SettingRow {
                visible: Core.installed("gamemoderun") || !!root.game.gameMode
                title: "GameMode"
                detail: root.game.gameMode ? "" : Core.gameMode ? qsTr("On in Settings") : qsTr("Off in Settings")
                Choice { key: "gameMode" }
            }
            SettingRow {
                visible: Core.installed("mangohud") || !!root.game.mangoHud
                title: "MangoHud"
                detail: root.game.mangoHud ? "" : Core.mangoHud ? qsTr("On in Settings") : qsTr("Off in Settings")
                Choice { key: "mangoHud" }
            }
            SettingRow {
                visible: Core.cards.length > 1 || !["", "auto"].includes(root.game.gpu || "")
                title: qsTr("Graphics card")
                CardChooser { inherits: true; value: root.game.gpu || ""; onSaved: v => form.set("gpu", v) }
            }
            SettingRow {
                title: qsTr("Java arguments")
                SettingField { width: 340; mono: true; value: root.game.javaArgs || ""; placeholderText: "-XX:+UseZGC"; onSaved: t => form.set("javaArgs", t) }
            }
            SettingRow {
                title: qsTr("Wrapper command")
                detail: qsTr("Runs Minecraft through another program.")
                SettingField { width: 340; mono: true; value: root.game.wrapper || ""; placeholderText: "gamescope -f --"; onSaved: t => form.set("wrapper", t) }
            }
            SettingRow {
                last: true
                title: qsTr("Java")
                detail: qsTr("Empty uses the one this version asks for.")
                SettingField { width: 340; mono: true; value: root.game.javaPath || ""; placeholderText: "/usr/lib/jvm/default/bin/java"; onSaved: t => form.set("javaPath", t) }
            }
        }
    }

    }
    Dialog_ {
        id: lookDialog
        title: qsTr("Look")
        contentItem: Column {
            spacing: 18
            Row {
                spacing: 16
                Tile { width: 72; height: 72; art: root.game.iconIndex || 0; colour: root.game.colour || "blue"; picture: root.game.picture || "" }
                M3Button { anchors.verticalCenter: parent.verticalCenter; style: "tonal"; icon: Icons.image; text: qsTr("Choose a picture"); onClicked: Core.instances.pickPicture(root.instanceId) }
            }
            LookPicker { width: 420; art: root.game.picture ? -1 : root.game.iconIndex || 0; colour: root.game.colour || "blue"; onPicked: (a, c) => Core.instances.update(root.instanceId, { iconIndex: a < 0 ? root.game.iconIndex : a, colour: c, picture: "" }) }
            M3Button { anchors.right: parent.right; text: qsTr("Done"); onClicked: lookDialog.close() }
        }
    }
    Dialog_ {
        id: versionDialog
        property string choice
        property string type
        title: qsTr("Version and mod loader")
        readonly property var check: Core.modCheck
        readonly property bool changes: choice !== root.game.version || loader.kind !== root.game.loader
        readonly property bool modded: !!root.game.loader && loader.kind !== ""
        function look() { if (opened) check.look(root.instanceId, changes && modded ? choice : "", loader.kind) }
        onChangesChanged: look()
        onChoiceChanged: look()
        onOpened: look()
        function start() {
            Core.versions.search = ""
            choice = root.game.version
            type = root.game.type
            loader.set(root.game.loader, root.game.loaderVersion)
            open()
        }
        contentItem: Column {
            spacing: 16
            VersionPicker { width: 560; version: versionDialog.choice; onPicked: (v, t) => { versionDialog.choice = v; versionDialog.type = t } }
            LoaderPicker { id: loader; width: 560; game: versionDialog.choice; onKindChanged: versionDialog.look() }
            Rectangle {
                id: report
                readonly property var c: versionDialog.check
                visible: versionDialog.changes && versionDialog.modded && (c.busy || c.total > 0)
                width: 560
                height: verdict.height + 28
                radius: Theme.radiusLgx
                color: Theme.surfaceContainerLow
                Column {
                    id: verdict
                    anchors { left: parent.left; leftMargin: 18; right: bring.left; rightMargin: 14; verticalCenter: parent.verticalCenter }
                    spacing: 4
                    function names(l) { return l.slice(0, 6).join(", ") + (l.length > 6 ? qsTr(" and %1 more").arg(l.length - 6) : "") }
                    Label {
                        width: parent.width; wrapMode: Text.Wrap; font.pixelSize: 14; font.weight: Font.Medium
                        text: report.c.busy ? qsTr("Checking your mods") : report.c.error ? report.c.error
                            : report.c.ready === report.c.total ? qsTr("All %1 mods have a version for this").arg(report.c.total) : qsTr("%1 of %2 mods have a version for this").arg(report.c.ready).arg(report.c.total)
                    }
                    Label { visible: !report.c.busy && !report.c.error && report.c.missing.length > 0; width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.15; color: Theme.yellow; text: qsTr("Not yet: %1").arg(verdict.names(report.c.missing)) }
                    Label { visible: !report.c.busy && !report.c.error && report.c.unknown.length > 0; width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.15; color: Theme.textVariant; text: qsTr("Can't tell: %1").arg(verdict.names(report.c.unknown)) }
                    Label { visible: bring.visible; width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.15; color: Theme.textVariant; font.pixelSize: Theme.textSm
                            text: bring.on ? qsTr("The mods change along, and those without a version are switched off. You can undo it.") : qsTr("The mods stay as they are.") }
                }
                Switch_ { id: bring; visible: !report.c.busy && !report.c.error && (report.c.ready > 0 || report.c.missing.length > 0); anchors { right: parent.right; rightMargin: 18; verticalCenter: parent.verticalCenter } on: true; onToggled: on = !on; Accessible.name: qsTr("Change the mods along") }
            }
            Item {
                visible: Core.worlds.count > 0
                width: 560; height: 32
                Label { anchors.verticalCenter: parent.verticalCenter; width: 480; wrapMode: Text.Wrap; color: Theme.textVariant; text: qsTr("Back up the worlds first. Older versions can't open a world once a newer one has.") }
                Switch_ { id: safe; anchors { right: parent.right; verticalCenter: parent.verticalCenter } on: true; onToggled: on = !on; Accessible.name: qsTr("Back up the worlds first") }
            }
            Row {
                anchors.right: parent.right
                spacing: 8
                M3Button { style: "text"; text: qsTr("Cancel"); onClicked: versionDialog.close() }
                M3Button {
                    enabled: loader.ready && !(report.visible && report.c.busy) && (versionDialog.choice !== root.game.version || loader.kind !== root.game.loader || loader.version !== root.game.loaderVersion)
                    text: qsTr("Change")
                    onClicked: { Core.change(root.instanceId, { version: versionDialog.choice, type: versionDialog.type, loader: loader.kind, loaderVersion: loader.version }, safe.on && Core.worlds.count > 0 && versionDialog.choice !== root.game.version, bring.visible && bring.on); versionDialog.close() }
                }
            }
        }
    }
    HistoryDialog { id: historyDialog }
    HuntDialog { id: huntDialog }
    ShareLogDialog { id: shareDialog }
    ShotViewer { id: viewer }
    Dialog_ {
        id: worldDialog
        property string folder
        property string name
        title: qsTr("Move to Trash?")
        contentItem: Column {
            spacing: 24
            Label { width: 400; wrapMode: Text.Wrap; lineHeight: 1.2; color: Theme.textVariant; text: qsTr("%1 goes to the Trash. Backups you have of it stay here.").arg(worldDialog.name) }
            Row {
                anchors.right: parent.right
                spacing: 8
                M3Button { style: "text"; text: qsTr("Cancel"); onClicked: worldDialog.close() }
                M3Button { style: "danger"; text: qsTr("Move to Trash"); onClicked: { worldDialog.close(); Core.worlds.trash(worldDialog.folder) } }
            }
        }
    }
}
