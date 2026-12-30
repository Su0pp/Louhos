import QtQuick
import QtQuick.Controls
import Louhos

Item {
    id: root
    property string instanceId
    property string tab: "mod" // mod, resourcepack, shader, log, settings
    readonly property bool contentTab: tab !== "log" && tab !== "settings"
    onTabChanged: if (contentTab) Core.content.kind = tab
    property bool browsing: false
    property var game: ({})
    signal back
    signal deleteWanted(string id)

    // Keeps showing the last one while fading out.
    function load() { if (instanceId) { const g = Core.instances.get(instanceId); if (g.instanceId) game = g } }
    onInstanceIdChanged: { load(); browsing = false; if (instanceId) Core.content.instance = instanceId }
    Connections { target: Core.instances; function onInstanceChanged(id) { if (id === root.instanceId) root.load() } }
    readonly property string state_: game.state_ || "idle"
    readonly property bool idle: state_ === "idle"

    BrowsePage {
        id: browse
        anchors.fill: parent
        z: 2
        visible: root.browsing
        game: root.game
        onBack: root.browsing = false
    }
    Item {
    id: main
    anchors.fill: parent
    visible: !root.browsing
    IconButton { x: 18; y: 18; icon: Icons.back; tip: qsTr("Library"); onClicked: root.back() }

    Tile { id: tile; x: 30; y: 70; width: 112; height: 112; art: root.game.iconIndex || 0; colour: root.game.colour || "blue"; busy: root.state_ === "preparing" }
    Column {
        anchors { left: tile.right; leftMargin: 22; right: play.left; rightMargin: 20; verticalCenter: tile.verticalCenter }
        spacing: 6
        Label { width: parent.width; text: root.game.name || ""; font.pixelSize: 30; font.weight: Font.Medium; elide: Text.ElideRight }
        Label { width: parent.width; text: Format.versionLine(root.game.version, root.game.loader, root.game.loaderVersion); font.pixelSize: Theme.textLg; color: Theme.textVariant; elide: Text.ElideRight }
        Label {
            width: parent.width
            elide: Text.ElideRight
            color: root.state_ === "running" ? Theme.green : Theme.dark5
            text: root.state_ === "running" ? (root.game.status || qsTr("Running")) : root.state_ === "preparing" ? root.game.status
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
            options: [{ value: "mod", text: qsTr("Mods") }, { value: "resourcepack", text: qsTr("Resource packs") }, { value: "shader", text: qsTr("Shaders") }, { value: "log", text: qsTr("Log") }, { value: "settings", text: qsTr("Settings") }]
            value: root.tab
            onPicked: v => root.tab = v
        }
        Row {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            IconButton { visible: root.tab === "log"; enabled: log.count > 0; icon: Icons.copy; tip: qsTr("Copy the log"); onClicked: log.model.copyAll() }
            IconButton { icon: Icons.folder; tip: qsTr("Open its folder"); onClicked: root.contentTab ? Core.content.openFolder() : Core.instances.openFolder(root.instanceId) }
            IconButton { enabled: root.idle; icon: Icons.repair; tip: qsTr("Check and repair files"); onClicked: Core.repair(root.instanceId) }
            IconButton { enabled: root.idle; icon: Icons.trash; tip: qsTr("Move to Trash"); onClicked: root.deleteWanted(root.instanceId) }
        }
    }

    ContentTab {
        visible: root.contentTab
        anchors { left: tile.left; right: play.right; top: bar.bottom; topMargin: 12; bottom: parent.bottom }
        game: root.game
        onBrowse: kind => { root.browsing = true; browse.start(kind) }
        onLoaderWanted: versionDialog.start()
    }
    Rectangle {
        visible: root.tab === "log"
        anchors { left: tile.left; right: play.right; top: bar.bottom; topMargin: 12; bottom: parent.bottom; bottomMargin: 24 }
        radius: Theme.radiusLgx
        color: Theme.bgDark
        ListView {
            id: log
            property bool follow: true
            anchors.fill: parent
            anchors.margins: 14
            clip: true
            interactive: false
            boundsBehavior: Flickable.StopAtBounds
            reuseItems: true
            model: root.instanceId || root.game.instanceId ? Core.log(root.instanceId || root.game.instanceId) : null
            onModelChanged: { follow = true; Qt.callLater(positionViewAtEnd) }
            onCountChanged: if (follow) Qt.callLater(positionViewAtEnd)
            onContentYChanged: if (logBar.pressed || wheel.pressedOrMoving) follow = atYEnd
            ScrollBar.vertical: ScrollBarM3 { id: logBar }
            WheelScroller {
                id: wheel
                flick: log
                readonly property bool pressedOrMoving: moving.running
                Timer { id: moving; interval: 400 }
                onWheeled: { log.follow = false; moving.restart() }
            }
            delegate: Text {
                required property string line
                required property string level
                width: log.width - 10
                text: line
                textFormat: Text.PlainText
                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                font.family: Theme.monoFont
                font.pixelSize: Theme.textSm
                lineHeight: 1.25
                color: level === "error" ? Theme.red : level === "warn" ? Theme.yellow : Theme.fgDark
            }
        }
        Label { visible: log.count === 0; anchors.centerIn: parent; text: qsTr("What Minecraft prints shows up here"); color: Theme.dark5 }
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
                title: qsTr("Version and mod loader")
                detail: qsTr("Back up your worlds before going to an older version. Mods made for another one may not work.")
                M3Button { enabled: root.idle; style: "tonal"; icon: Icons.pencil; text: (root.game.version || "") + (root.game.loader ? ", " + Core.loaders.title(root.game.loader) : ""); onClicked: versionDialog.start() }
            }
            SettingRow {
                title: qsTr("Look")
                M3Button { style: "tonal"; icon: Icons.art[root.game.iconIndex || 0]; text: qsTr("Change"); onClicked: lookDialog.open() }
            }
            SettingRow {
                title: qsTr("Memory")
                detail: root.game.memoryMb > 0 ? Format.memory(root.game.memoryMb) : qsTr("%1, as set in Settings").arg(Format.memory(Core.defaultMemoryMb))
                Row {
                    spacing: 6
                    MemorySlider { amount: root.game.memoryMb > 0 ? root.game.memoryMb : Core.defaultMemoryMb; onMoved: form.set("memoryMb", value) }
                    IconButton { anchors.verticalCenter: parent.verticalCenter; enabled: root.game.memoryMb > 0; icon: Icons.refresh; tip: qsTr("Use the default"); onClicked: form.set("memoryMb", 0) }
                }
            }
            SettingRow {
                title: qsTr("Window size")
                detail: qsTr("Empty lets Minecraft decide.")
                Row {
                    spacing: 8
                    component Size: SettingField {
                        property string key
                        width: 96
                        horizontalAlignment: TextInput.AlignHCenter
                        validator: IntValidator { bottom: 0; top: 16384 }
                        value: root.game[key] > 0 ? root.game[key] : ""
                        onSaved: t => form.set(key, Number(t) || 0)
                    }
                    Size { key: "width"; placeholderText: qsTr("Width") }
                    Size { key: "height"; placeholderText: qsTr("Height") }
                }
            }
            SettingRow {
                title: qsTr("Java arguments")
                SettingField { width: 340; mono: true; value: root.game.javaArgs || ""; placeholderText: "-XX:+UseZGC"; onSaved: t => form.set("javaArgs", t) }
            }
            SettingRow {
                title: qsTr("Wrapper command")
                detail: qsTr("Runs Minecraft through another program.")
                SettingField { width: 340; mono: true; value: root.game.wrapper || ""; placeholderText: "gamemoderun"; onSaved: t => form.set("wrapper", t) }
            }
            SettingRow {
                last: true
                title: qsTr("Java")
                detail: qsTr("Empty uses the one Mojang picked for this version.")
                SettingField { width: 340; mono: true; value: root.game.javaPath || ""; placeholderText: "/usr/lib/jvm/default/bin/java"; onSaved: t => form.set("javaPath", t) }
            }
        }
    }

    }
    Dialog_ {
        id: lookDialog
        title: qsTr("Look")
        contentItem: LookPicker { width: 400; art: root.game.iconIndex || 0; colour: root.game.colour || "blue"; onPicked: (a, c) => Core.instances.update(root.instanceId, { iconIndex: a, colour: c }) }
    }
    Dialog_ {
        id: versionDialog
        property string choice
        property string type
        title: qsTr("Version and mod loader")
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
            LoaderPicker { id: loader; width: 560; game: versionDialog.choice }
            Row {
                anchors.right: parent.right
                spacing: 8
                M3Button { style: "text"; text: qsTr("Cancel"); onClicked: versionDialog.close() }
                M3Button {
                    enabled: loader.ready && (versionDialog.choice !== root.game.version || loader.kind !== root.game.loader || loader.version !== root.game.loaderVersion)
                    text: qsTr("Change")
                    onClicked: { Core.instances.update(root.instanceId, { version: versionDialog.choice, type: versionDialog.type, loader: loader.kind, loaderVersion: loader.version }); versionDialog.close() }
                }
            }
        }
    }
}
