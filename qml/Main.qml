import QtQuick
import QtQuick.Controls
import Louhos

ApplicationWindow {
    id: win
    width: 1120
    height: 740
    minimumWidth: 780
    minimumHeight: 560
    visible: !Core.quiet
    title: "Louhos"
    color: Theme.bgDark

    property string page: "library"
    property string openId // the instance being looked at
    property bool comeBack: false // hidden for a game, as set in Settings

    function openInstance(id, tab) { page = "library"; openId = id; if (tab) instancePage.tab = tab }

    function trash(id) { confirm.instanceId = id; confirm.name = Core.instances.get(id).name; confirm.open() }
    function group(id) {
        const now = Core.instances.get(id).group
        nameDialog.ask(qsTr("Group"), qsTr("Instances with the same group are together in the library. Leave it empty for none."), now, qsTr("Save"), library.groups.filter(g => g !== now), true, g => Core.instances.update(id, { group: g }))
    }
    function home() { page = "library"; openId = "" }

    Binding { target: Theme; property: "pal"; value: ColorScheme.colors }
    Binding { target: ColorScheme; property: "mode"; value: Core.colourMode }
    Binding { target: ColorScheme; property: "screenName"; value: win.screen ? win.screen.name : "" }
    Component.onCompleted: ColorScheme.refresh()

    // A running game keeps Louhos alive in the background so its playtime and log aren't lost.
    onClosing: close => {
        if (Core.running > 0) { close.accepted = false; win.hide() }
        else Qt.quit()
    }
    Connections {
        target: Core
        function onRunningChanged() { if (Core.running > 0 || win.visible) return; if (win.comeBack) { win.comeBack = false; win.show() } else Qt.quit() }
        function onGameShown() {
            if (Core.whilePlaying === "keep" || !win.visible) return
            win.comeBack = Core.whilePlaying === "hide"
            win.hide()
        }
        function onNeedWindow() { if (!win.visible) { win.comeBack = false; win.show(); win.requestActivate() } }
        function onOpenInstance(id) { win.openInstance(id) }
        function onClashFound(id, pairs, world, server) { clashDialog.start(id, pairs, world, server) }
        function onShowWindow() { win.comeBack = false; win.show(); win.raise(); win.requestActivate() }
        function onMessage(text, error, instanceId) {
            snack.target = instanceId
            snack.show(text, error, instanceId ? qsTr("See why") : "")
        }
    }
    Connections {
        target: Core.packs
        function onCreated() { if (win.page === "modpacks") win.home() } // a file opened there: its progress is in the library
    }
    Connections {
        target: Core.accounts
        function onSignedIn(name) { snack.show(qsTr("Signed in as %1").arg(name), false) }
    }
    Shortcut { sequence: "Ctrl+N"; onActivated: { win.page = "library"; newDialog.start() } }
    Shortcut { sequence: "Ctrl+,"; onActivated: win.page = "settings" }
    Shortcut { sequence: "Escape"; enabled: win.page === "modpacks" || win.page === "import"; onActivated: win.home() }
    Shortcut { sequence: "Escape"; enabled: win.openId !== "" && win.page === "library"; onActivated: if (instancePage.browsing) instancePage.browsing = false; else if (instancePage.tab === "datapack") instancePage.tab = "worlds"; else win.openId = "" }
    Shortcut { sequence: "Ctrl+Q"; onActivated: win.close() }

    component RailItem: Item {
        id: item
        property string icon
        property string text
        property string to
        readonly property bool on: win.page === to || (to === "library" && (win.page === "modpacks" || win.page === "import")) || (to === "settings" && win.page === "storage")
        width: rail.width
        height: 64
        activeFocusOnTab: true
        Keys.onReturnPressed: go()
        Keys.onSpacePressed: go()
        Accessible.role: Accessible.PageTab
        Accessible.name: text
        function go() { if (on && to === "library") win.openId = ""; win.page = to }
        Rectangle {
            id: pill
            anchors.horizontalCenter: parent.horizontalCenter
            y: 4
            width: item.on ? 60 : railArea.containsMouse ? 52 : 40
            height: 34
            radius: 17
            color: item.on ? Theme.primaryContainer : railArea.containsMouse ? Theme.alpha(Theme.textColor, Theme.hoverOpacity) : "transparent"
            border.width: item.activeFocus ? 2 : 0
            border.color: Theme.primary
            Behavior on width { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial } }
            Behavior on color { ColorAnimation { duration: Theme.durEffects } }
            Text {
                anchors.centerIn: parent
                text: item.icon
                font.family: Theme.iconFont
                font.pixelSize: 21
                color: item.on ? Theme.primaryContainerText : Theme.textVariant
            }
        }
        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            y: 42
            text: item.text
            font.pixelSize: Theme.textSm
            font.weight: item.on ? Font.Medium : Font.Normal
            color: item.on ? Theme.textColor : Theme.textVariant
        }
        MouseArea { id: railArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: item.go() }
    }

    Column {
        id: rail
        width: 92
        y: 16
        spacing: 8
        FabMenu {
            anchors.horizontalCenter: parent.horizontalCenter
            onBlank: { win.home(); newDialog.start() }
            onModpack: { win.page = "modpacks"; packPage.start("modpack") }
            onBringIn: { win.page = "import"; Core.packs.scan() }
        }
        Item { width: 1; height: 8 }
        RailItem { icon: Icons.cube; text: qsTr("Library"); to: "library" }
        RailItem { icon: Icons.shirt; text: qsTr("Skins"); to: "skins" }
        RailItem { icon: Icons.chart; text: qsTr("Stats"); to: "stats" }
        RailItem { icon: Icons.account; text: qsTr("Accounts"); to: "accounts" }
        RailItem { icon: Icons.settings; text: qsTr("Settings"); to: "settings" }
    }

    Rectangle {
        id: sheet
        anchors { left: rail.right; right: parent.right; top: parent.top; bottom: parent.bottom; margins: 10; leftMargin: 0 }
        radius: Theme.radiusXl
        color: Theme.bg
        clip: true

        component PageFade: Behavior { NumberAnimation { duration: Theme.durEffects } }
        LibraryPage {
            id: library
            anchors.fill: parent
            opacity: win.page === "library" && !win.openId ? 1 : 0
            visible: opacity > 0
            PageFade on opacity {}
            onOpened: id => win.openInstance(id)
            onNewWanted: newDialog.start()
            onSignInWanted: win.page = "accounts"
            onCopyWanted: id => copyDialog.start(id)
            onExportWanted: id => exportDialog.start(id)
            onGroupWanted: id => win.group(id)
            onDeleteWanted: id => win.trash(id)
        }
        InstancePage {
            id: instancePage
            anchors.fill: parent
            instanceId: win.openId
            opacity: win.page === "library" && win.openId ? 1 : 0
            visible: opacity > 0
            PageFade on opacity {}
            onBack: win.openId = ""
            onPackWanted: game => packDialog.change(game)
            onDeleteWanted: id => win.trash(id)
            onCopyWanted: id => copyDialog.start(id)
            onExportWanted: id => exportDialog.start(id)
            onGroupWanted: id => win.group(id)
            onAskName: (t, w, n, a, f) => nameDialog.ask(t, w, n, a, [], false, f)
        }
        BrowsePage {
            id: packPage
            anchors.fill: parent
            opacity: win.page === "modpacks" ? 1 : 0
            visible: opacity > 0
            PageFade on opacity {}
            onBack: win.home()
            onPackWanted: (id, name, icon) => packDialog.start(id, name, icon)
        }
        ImportPage {
            anchors.fill: parent
            opacity: win.page === "import" ? 1 : 0
            visible: opacity > 0
            PageFade on opacity {}
            onBack: win.home()
        }
        SkinsPage {
            anchors.fill: parent
            opacity: win.page === "skins" ? 1 : 0
            visible: opacity > 0
            PageFade on opacity {}
            onSignInWanted: win.page = "accounts"
            onRenameWanted: (file, name) => nameDialog.ask(qsTr("Rename the skin"), "", name, qsTr("Save"), [], false, n => Core.skins.rename(file, n))
        }
        StatsPage {
            anchors.fill: parent
            opacity: win.page === "stats" ? 1 : 0
            visible: opacity > 0
            PageFade on opacity {}
            onOpened: id => win.openInstance(id)
        }
        AccountsPage {
            anchors.fill: parent
            opacity: win.page === "accounts" ? 1 : 0
            visible: opacity > 0
            PageFade on opacity {}
        }
        SettingsPage {
            anchors.fill: parent
            opacity: win.page === "settings" ? 1 : 0
            visible: opacity > 0
            PageFade on opacity {}
            onStorageWanted: { win.page = "storage"; Core.storage.scan() }
        }
        StoragePage {
            anchors.fill: parent
            opacity: win.page === "storage" ? 1 : 0
            visible: opacity > 0
            PageFade on opacity {}
            onBack: win.page = "settings"
            onOpened: id => win.openInstance(id)
        }
        Snackbar {
            id: snack
            property string target
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 20
            z: 10
            onTriggered: win.openInstance(target, "log")
        }
    }

    // A modpack file dropped anywhere but on a list of mods
    DropArea {
        anchors.fill: parent
        z: -1
        keys: ["text/uri-list"]
        onEntered: d => { d.accepted = d.hasUrls && d.urls.some(u => u.toString().toLowerCase().endsWith(".mrpack")) }
        onDropped: d => { win.home(); Core.packs.installUrls(d.urls); d.accept(Qt.CopyAction) }
    }
    Shortcut { sequence: "Escape"; enabled: win.page === "storage"; onActivated: win.page = "settings" }
    AskName { id: nameDialog }
    CopyDialog { id: copyDialog }
    ClashDialog { id: clashDialog }
    ExportDialog { id: exportDialog }
    PackDialog { id: packDialog; onInstalling: win.home() }
    NewInstanceDialog { id: newDialog; onCreated: id => win.openInstance(id, "mod") }

    Dialog_ {
        id: confirm
        property string instanceId
        property string name
        title: qsTr("Move to Trash?")
        contentItem: Column {
            spacing: 24
            Label {
                width: 400
                wrapMode: Text.Wrap
                lineHeight: 1.2
                color: Theme.textVariant
                text: qsTr("%1 goes to the Trash with its worlds, screenshots and settings. You can restore the folder from there.").arg(confirm.name)
            }
            Row {
                anchors.right: parent.right
                spacing: 8
                M3Button { style: "text"; text: qsTr("Cancel"); onClicked: confirm.close() }
                M3Button {
                    style: "danger"; text: qsTr("Move to Trash")
                    onClicked: {
                        confirm.close()
                        if (Core.instances.trash(confirm.instanceId)) { win.openId = ""; snack.show(qsTr("%1 is in the Trash").arg(confirm.name), false) }
                    }
                }
            }
        }
    }
}
