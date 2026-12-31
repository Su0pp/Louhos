import QtQuick
import QtQuick.Controls
import Louhos

Item {
    id: root
    property var game: ({})
    readonly property var worlds: Core.worlds
    Binding { target: Core.worlds; property: "sizes"; value: root.visible }
    readonly property bool idle: game.state_ === "idle"
    signal packsWanted(string folder, string name)
    signal trashWanted(string folder, string name)

    Rectangle {
        id: auto
        width: parent.width
        height: 64
        radius: Theme.radiusLgx
        color: Theme.surfaceContainerLow
        Column {
            anchors { left: parent.left; leftMargin: 20; right: keep.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
            spacing: 3
            Label { width: parent.width; text: qsTr("Back up after playing"); font.pixelSize: 14; font.weight: Font.Medium; elide: Text.ElideRight }
            Label { width: parent.width; font.pixelSize: Theme.textSm; color: Theme.textVariant; elide: Text.ElideRight
                    text: root.game.backupKeep > 0 ? qsTr("Keeps the newest %1 of each world. Ones you make yourself always stay.").arg(root.game.backupKeep) : qsTr("Only the worlds you played") }
        }
        Segmented {
            id: keep
            anchors { right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
            options: [{ value: 0, text: qsTr("Off") }, { value: 3, text: "3" }, { value: 5, text: "5" }, { value: 10, text: "10" }]
            value: root.game.backupKeep || 0
            onPicked: v => Core.instances.update(root.game.instanceId, { backupKeep: v })
        }
    }
    Rectangle {
        anchors { left: parent.left; right: parent.right; top: auto.bottom; topMargin: 10; bottom: parent.bottom }
        radius: Theme.radiusLgx
        color: drop.containsDrag ? Theme.primaryContainer : list.count ? "transparent" : Theme.surfaceContainerLow
        DropArea { id: drop; anchors.fill: parent; enabled: root.idle; keys: ["text/uri-list"]; onDropped: d => { root.worlds.add(d.urls); d.accept(Qt.CopyAction) } }
        ListView {
            id: list
            visible: !drop.containsDrag
            anchors.fill: parent
            clip: true
            interactive: false
            boundsBehavior: Flickable.StopAtBounds
            spacing: 3
            bottomMargin: 96
            model: root.worlds
            ScrollBar.vertical: ScrollBarM3 {}
            WheelScroller { flick: list }
            delegate: Item {
                id: row
                required property int index
                required property string folder
                required property string name
                required property string mode
                required property string version
                required property string icon
                required property var played
                required property string size
                required property int backupCount
                required property bool gone
                readonly property bool first: index === 0
                readonly property bool last: index === list.count - 1
                width: list.width
                height: 76
                Rectangle { visible: row.first || row.last; anchors.fill: parent; radius: Theme.radiusLgx; color: Theme.surfaceContainerLow }
                Rectangle { anchors { fill: parent; topMargin: row.first ? 20 : 0; bottomMargin: row.last ? 20 : 0 } radius: Theme.radiusXs; color: Theme.surfaceContainerLow }
                Item {
                    id: pic
                    x: 12; width: 52; height: 52
                    anchors.verticalCenter: parent.verticalCenter
                    opacity: row.gone ? 0.5 : 1
                    Rectangle { visible: face.status !== Image.Ready; anchors.fill: parent; radius: Theme.radiusMd; color: Theme.surfaceContainerHighest
                                Text { anchors.centerIn: parent; text: Icons.world; font.family: Theme.iconFont; font.pixelSize: 26; color: Theme.dark5 } }
                    RoundedImage { id: face; anchors.fill: parent; path: row.icon }
                }
                Column {
                    anchors { left: pic.right; leftMargin: 14; right: buttons.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    spacing: 3
                    Label { width: parent.width; text: row.name; font.pixelSize: 14; font.weight: Font.Medium; elide: Text.ElideRight }
                    Label {
                        width: parent.width; font.pixelSize: Theme.textSm; color: Theme.textVariant; elide: Text.ElideRight
                        text: row.gone ? qsTr("The world is gone, its backups are left") : [row.mode, row.version, row.size].filter(s => s).join("  ·  ")
                    }
                    Label { visible: !row.gone && row.played && !isNaN(row.played.getTime()); width: parent.width; font.pixelSize: Theme.textSm; color: Theme.dark5; elide: Text.ElideRight; text: visible ? qsTr("Played %1").arg(Format.day(row.played)) : "" }
                }
                Row {
                    id: buttons
                    anchors { right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
                    spacing: 4
                    M3Button { visible: row.backupCount > 0; anchors.verticalCenter: parent.verticalCenter; height: 36; style: "text"; text: row.backupCount === 1 ? qsTr("1 backup") : qsTr("%1 backups").arg(row.backupCount); onClicked: backups.start(row.folder, row.name) }
                    IconButton { visible: !row.gone && Format.hasDataPacks(root.game.version); icon: Icons.layers; tip: qsTr("Data packs"); onClicked: root.packsWanted(row.folder, row.name) }
                    IconButton { visible: !row.gone; enabled: root.idle; icon: Icons.archive; tip: qsTr("Back up now"); onClicked: root.worlds.backup(row.folder) }
                    IconButton { visible: !row.gone; enabled: root.idle; icon: Icons.trash; tip: qsTr("Move to Trash"); onClicked: root.trashWanted(row.folder, row.name) }
                    IconButton { visible: !row.gone && root.worlds.canOpen && Core.accounts.count > 0; enabled: root.idle; icon: Icons.play; iconColor: Theme.primary; tip: qsTr("Play this world"); onClicked: Core.play(root.game.instanceId, row.folder) }
                }
            }
        }
        Label {
            visible: list.count === 0 || drop.containsDrag
            anchors.centerIn: parent
            width: Math.min(400, parent.width - 40)
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            lineHeight: 1.2
            color: Theme.textVariant
            text: drop.containsDrag ? qsTr("Drop to add") : root.worlds.busy ? "" : qsTr("No worlds yet. Make one in Minecraft, or drop a zip or folder of one here.")
        }
    }
    AddButton { enabled: root.idle; text: qsTr("Add a world"); onClicked: root.worlds.pickFile() }

    Dialog_ {
        id: backups
        property string folder
        property string name
        property var entries: []
        property string sure // the one asked about
        function start(f, n) { folder = f; name = n; sure = ""; reload(); open() }
        function reload() { entries = root.worlds.backups(folder); if (!entries.length) close() }
        title: qsTr("Backups of %1").arg(name)
        Connections { target: root.worlds; enabled: backups.opened; function onLoaded() { backups.reload() } }
        contentItem: Column {
            spacing: 16
            ListView {
                id: files
                width: 540
                height: Math.min(contentHeight, 336)
                clip: true
                interactive: false
                boundsBehavior: Flickable.StopAtBounds
                spacing: 3
                model: backups.entries
                ScrollBar.vertical: ScrollBarM3 {}
                WheelScroller { flick: files }
                delegate: Rectangle {
                    id: file
                    required property var modelData
                    width: files.width
                    height: 60
                    radius: Theme.radiusMd
                    color: Theme.surfaceContainerHigh
                    Column {
                        anchors { left: parent.left; leftMargin: 16; right: acts.left; rightMargin: 10; verticalCenter: parent.verticalCenter }
                        spacing: 2
                        Label { width: parent.width; elide: Text.ElideRight; text: file.modelData.date; font.pixelSize: 14; font.weight: Font.Medium }
                        Label { width: parent.width; elide: Text.ElideRight; font.pixelSize: Theme.textSm; color: Theme.textVariant; text: qsTr("%1, %2").arg(file.modelData.kind).arg(file.modelData.size) }
                    }
                    Row {
                        id: acts
                        anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                        spacing: 4
                        IconButton { icon: Icons.trash; tip: qsTr("Move to Trash"); onClicked: root.worlds.removeBackup(backups.folder, file.modelData.file) }
                        M3Button {
                            readonly property bool asked: backups.sure === file.modelData.file
                            enabled: root.idle
                            style: asked ? "filled" : "tonal"
                            text: asked ? qsTr("Yes, restore") : qsTr("Restore")
                            onClicked: if (asked) { root.worlds.restore(backups.folder, file.modelData.file); backups.close() } else backups.sure = file.modelData.file
                        }
                    }
                }
            }
            Label { width: 540; wrapMode: Text.Wrap; font.pixelSize: Theme.textSm; color: Theme.textVariant; text: qsTr("Restoring moves the world as it is now to the Trash.") }
            M3Button { anchors.right: parent.right; style: "text"; text: qsTr("Close"); onClicked: backups.close() }
        }
    }
}
