import QtQuick
import QtQuick.Controls
import Louhos

// Modrinth, showing only what fits the instance.
Item {
    id: root
    property var game: ({})
    property string kind: "mod"
    property string world // the one data packs are for
    signal back
    signal packWanted(string project, string name, string icon)
    readonly property bool wide: width >= 1150 // room for the filters beside the list
    function find(k, what) { start(k); store.clearFilters(); search.text = what; store.query = what }
    readonly property bool packs: kind === "modpack"
    readonly property var store: Core.modrinth

    function start(k) { kind = k; store.open(game.instanceId || "", k); list.contentY = 0; search.forceActiveFocus() }

    IconButton { id: backButton; x: 18; y: 18; icon: Icons.back; tip: qsTr("Back"); onClicked: root.back() }
    Column {
        anchors { left: backButton.right; leftMargin: 10; verticalCenter: backButton.verticalCenter }
        spacing: 1
        Label { text: root.packs ? qsTr("Modpacks") : root.kind === "mod" ? qsTr("Add mods") : root.kind === "shader" ? qsTr("Add shaders") : root.kind === "datapack" ? qsTr("Add data packs") : qsTr("Add resource packs"); font.pixelSize: 18; font.weight: Font.Medium }
        Label {
            font.pixelSize: Theme.textSm
            color: Theme.textVariant
            text: root.packs ? qsTr("Each one becomes an instance of its own") : root.kind === "datapack" ? qsTr("For the world %1, Minecraft %2").arg(root.world).arg(root.game.version || "") : qsTr("For %1: Minecraft %2%3").arg(root.game.name || "").arg(root.game.version || "").arg(root.kind === "mod" && root.game.loader ? ", " + Core.loaders.title(root.game.loader) : "")
        }
    }
    M3Button { visible: root.packs; anchors { right: parent.right; rightMargin: 28; verticalCenter: backButton.verticalCenter } style: "tonal"; icon: Icons.folder; text: qsTr("Open a file"); onClicked: Core.packs.pickFile() }
    Field {
        id: search
        anchors { left: parent.left; right: filterButton.visible ? filterButton.left : side.visible ? side.left : parent.right; top: backButton.bottom; margins: 28; topMargin: 14; rightMargin: filterButton.visible ? 8 : side.visible ? 16 : 28 }
        icon: Icons.search
        placeholderText: qsTr("Search Modrinth")
        onTextEdited: root.store.query = text
        Connections { target: root.store; function onQueryChanged() { if (search.text !== root.store.query) search.text = root.store.query } }
    }
    M3Button {
        id: filterButton
        visible: !root.wide
        anchors { right: parent.right; rightMargin: 28; verticalCenter: search.verticalCenter }
        style: root.store.filtering ? "tonal" : "text"
        icon: Icons.filter
        text: root.store.filtering ? qsTr("Filters, %1").arg(root.store.filtering) : qsTr("Filters")
        onClicked: filterDialog.open()
    }
    Rectangle {
        id: side
        visible: root.wide
        anchors { right: parent.right; rightMargin: 28; top: search.top; bottom: parent.bottom; bottomMargin: 24 }
        width: 320
        radius: Theme.radiusLgx
        color: Theme.surfaceContainerLow
        Flickable {
            id: sideFlick
            anchors { fill: parent; margins: 20; rightMargin: 8; bottomMargin: 8 }
            clip: true
            interactive: false
            boundsBehavior: Flickable.StopAtBounds
            contentHeight: sidePanel.y + sidePanel.height + 12
            ScrollBar.vertical: ScrollBarM3 {}
            WheelScroller { flick: sideFlick }
            Label { anchors.verticalCenter: clear.verticalCenter; text: qsTr("Filters"); font.pixelSize: 18; font.weight: Font.Medium }
            M3Button { id: clear; anchors.right: sidePanel.right; height: 34; opacity: enabled ? 1 : 0; enabled: root.store.filtering > 0; style: "text"; text: qsTr("Clear"); onClicked: root.store.clearFilters() }
            FilterPanel { id: sidePanel; y: 48; width: parent.width - 14; versions: root.packs; visible: side.visible }
        }
    }
    Dialog_ {
        id: filterDialog
        title: qsTr("Filters")
        contentItem: Column {
            spacing: 18
            Flickable {
                id: dialogFlick
                width: 480
                height: Math.min(dialogPanel.height, (filterDialog.parent ? filterDialog.parent.height : 740) - 220)
                contentHeight: dialogPanel.height
                clip: true
                interactive: false
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBarM3 {}
                WheelScroller { flick: dialogFlick }
                FilterPanel { id: dialogPanel; width: 464; versions: root.packs }
            }
            Row {
                anchors.right: parent.right
                spacing: 8
                M3Button { visible: root.store.filtering > 0; style: "text"; text: qsTr("Clear"); onClicked: root.store.clearFilters() }
                M3Button { text: root.store.busy || root.store.error ? qsTr("Show") : qsTr("Show %1").arg(Format.count(root.store.total)); onClicked: filterDialog.close() }
            }
        }
    }
    ListView {
        id: list
        anchors { left: search.left; right: side.visible ? side.left : parent.right; rightMargin: side.visible ? 16 : 28; top: search.bottom; topMargin: 14; bottom: parent.bottom }
        clip: true
        interactive: false
        boundsBehavior: Flickable.StopAtBounds
        spacing: 6
        bottomMargin: 24
        model: root.store
        ScrollBar.vertical: ScrollBarM3 {}
        WheelScroller { flick: list }
        onContentYChanged: if (contentY > contentHeight - height * 2) root.store.loadMore()
        delegate: Rectangle {
            id: row
            required property string project
            required property string title
            required property string text
            required property string author
            required property string icon
            required property var downloads
            required property string progress
            width: list.width
            height: 88
            radius: Theme.radiusLgx
            color: hover.hovered ? Theme.surfaceContainer : Theme.surfaceContainerLow
            Behavior on color { ColorAnimation { duration: Theme.durEffects } }
            HoverHandler { id: hover }
            ProjectIcon { id: pic; x: 16; width: 56; height: 56; anchors.verticalCenter: parent.verticalCenter; source: row.icon; kind: root.kind; surround: row.color }
            Column {
                anchors { left: pic.right; leftMargin: 16; right: buttons.left; rightMargin: 14; verticalCenter: parent.verticalCenter }
                spacing: 4
                Row {
                    width: parent.width
                    spacing: 8
                    Label { id: name; width: Math.min(implicitWidth, parent.width); text: row.title; font.pixelSize: Theme.textLg; font.weight: Font.Medium; elide: Text.ElideRight }
                    Label { anchors.baseline: name.baseline; width: Math.max(0, parent.width - name.width - 8); text: qsTr("%1, %2 downloads").arg(row.author).arg(Format.big(row.downloads)); font.pixelSize: Theme.textSm; color: Theme.dark5; elide: Text.ElideRight }
                }
                Label { width: parent.width; text: row.text; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; color: Theme.textVariant; lineHeight: 1.1 }
            }
            Row {
                id: buttons
                anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter }
                spacing: 4
                IconButton { icon: Icons.web; tip: qsTr("Its page on Modrinth"); onClicked: root.store.openPage(row.project) }
                IconButton { visible: !root.packs; enabled: row.progress !== "installing"; icon: Icons.tag; tip: qsTr("Pick a version"); onClicked: pickVersion.start(root.game.instanceId, root.kind, row.project, row.title, "", false) }
                M3Button {
                    width: 116
                    enabled: row.progress === ""
                    style: row.progress === "" ? "filled" : "tonal"
                    text: row.progress === "installed" ? qsTr("Installed") : row.progress === "installing" ? qsTr("Installing") : qsTr("Install")
                    onClicked: root.packs ? root.packWanted(row.project, row.title, row.icon) : root.store.install(row.project)
                }
            }
        }
        footer: Item {
            width: list.width
            height: root.store.busy ? 40 : 0
            ProgressLine { visible: root.store.busy; anchors.centerIn: parent; width: 180 }
        }
    }
    Column {
        visible: list.count === 0 && !root.store.busy
        anchors.centerIn: list
        width: Math.min(420, list.width - 40)
        spacing: 14
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            color: Theme.textVariant
            text: root.store.error || (root.store.filtering ? qsTr("Nothing matches all of the filters.") : root.packs ? qsTr("No modpack matches") : qsTr("Nothing on Modrinth fits. Newer Minecraft versions can take a while to get their mods."))
        }
        M3Button { visible: root.store.error === "" && root.store.filtering > 0; anchors.horizontalCenter: parent.horizontalCenter; style: "tonal"; text: qsTr("Clear the filters"); onClicked: root.store.clearFilters() }
        M3Button { visible: root.store.error !== ""; anchors.horizontalCenter: parent.horizontalCenter; style: "tonal"; icon: Icons.refresh; text: qsTr("Try again"); onClicked: root.store.retry() }
    }
    VersionsDialog { id: pickVersion }
}
