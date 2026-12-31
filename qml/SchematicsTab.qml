import QtQuick
import QtQuick.Controls
import Louhos

// Schematics of an instance, for Litematica and Create.
Item {
    id: root
    property var game: ({})
    signal litematicaWanted
    signal askName(string title, string words, string now, string action, var then)
    readonly property var all: Core.schematics

    Rectangle {
        id: banner
        visible: !root.all.usable && !root.all.busy && root.all.count > 0
        width: parent.width
        height: visible ? 56 : 0
        radius: Theme.radiusLgx
        color: Theme.tertiaryContainer
        Text { x: 20; anchors.verticalCenter: parent.verticalCenter; text: Icons.puzzle; font.family: Theme.iconFont; font.pixelSize: 20; color: Theme.tertiary }
        Label { anchors { left: parent.left; leftMargin: 54; right: get.visible ? get.left : parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter } elide: Text.ElideRight; text: qsTr("No mod here reads schematics"); font.pixelSize: 14; font.weight: Font.Medium }
        M3Button { id: get; visible: !!root.game.loader; enabled: root.game.state_ === "idle" && !root.game.hunting; anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter } text: qsTr("Find Litematica"); onClicked: root.litematicaWanted() }
    }
    Rectangle {
        anchors { left: parent.left; right: parent.right; top: banner.bottom; topMargin: banner.visible ? 10 : 0; bottom: parent.bottom }
        radius: Theme.radiusLgx
        color: drop.containsDrag ? Theme.primaryContainer : root.all.count ? "transparent" : Theme.surfaceContainerLow
        Behavior on color { ColorAnimation { duration: Theme.durEffects } }
        DropArea { id: drop; anchors.fill: parent; keys: ["text/uri-list"]; onDropped: d => { root.all.add(d.urls); d.accept(Qt.CopyAction) } }
        ListView {
            id: list
            visible: !drop.containsDrag
            anchors.fill: parent
            clip: true
            interactive: false
            boundsBehavior: Flickable.StopAtBounds
            spacing: 3
            bottomMargin: 96
            model: root.all
            ScrollBar.vertical: ScrollBarM3 {}
            WheelScroller { flick: list }
            delegate: Item {
                id: row
                required property int index
                required property string file
                required property string name
                required property string folder
                required property string author
                required property string picture
                required property string dimensions
                required property real blocks
                required property string size
                required property string ending
                readonly property bool first: index === 0
                readonly property bool last: index === list.count - 1
                width: list.width
                height: 76
                Rectangle { visible: row.first || row.last; anchors.fill: parent; radius: Theme.radiusLgx; color: Theme.surfaceContainerLow }
                Rectangle { anchors { fill: parent; topMargin: row.first ? 20 : 0; bottomMargin: row.last ? 20 : 0 } radius: Theme.radiusXs; color: Theme.surfaceContainerLow }
                Rectangle {
                    id: pic
                    x: 12; width: 52; height: 52; anchors.verticalCenter: parent.verticalCenter
                    radius: Theme.radiusMd
                    color: Theme.surfaceContainerHighest
                    Text { visible: !row.picture; anchors.centerIn: parent; text: Icons.layers; font.family: Theme.iconFont; font.pixelSize: 24; color: Theme.textVariant }
                    Image { visible: !!row.picture; anchors { fill: parent; margins: 3 } source: row.picture; sourceSize: Qt.size(128, 128); fillMode: Image.PreserveAspectFit; asynchronous: true }
                }
                Column {
                    anchors { left: pic.right; leftMargin: 14; right: buttons.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    spacing: 3
                    Label { width: parent.width; elide: Text.ElideRight; text: (row.folder ? row.folder + " / " : "") + row.name; font.pixelSize: 14; font.weight: Font.Medium }
                    Label {
                        width: parent.width; elide: Text.ElideRight; font.pixelSize: Theme.textSm; color: Theme.textVariant
                        text: [row.dimensions, row.blocks > 0 ? qsTr("%1 blocks").arg(Format.count(row.blocks)) : "", row.author ? qsTr("by %1").arg(row.author) : "", row.ending === "litematic" ? "" : "." + row.ending, row.size].filter(s => s).join("  ·  ")
                    }
                }
                Row {
                    id: buttons
                    anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    spacing: 2
                    IconButton { icon: Icons.checklist; tip: qsTr("Materials"); onClicked: materials.start(root.game.instanceId, row.file) }
                    IconButton { icon: Icons.copy; tip: qsTr("Copy to other instances"); onClicked: targets.start(row.file, row.name) }
                    IconButton { icon: Icons.pencil; tip: qsTr("Rename"); onClicked: { const f = row.file; root.askName(qsTr("Rename the schematic"), "", row.name, qsTr("Rename"), n => root.all.rename(f, n)) } }
                    IconButton { icon: Icons.trash; tip: qsTr("Move to Trash"); onClicked: root.all.trash(row.file) }
                }
            }
        }
        Column {
            visible: root.all.count === 0 || drop.containsDrag
            anchors.centerIn: parent
            width: Math.min(420, parent.width - 40)
            spacing: 16
            Label {
                width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; lineHeight: 1.2; color: Theme.textVariant
                text: drop.containsDrag ? qsTr("Drop to add") : root.all.busy ? "" : qsTr("No schematics yet. The ones you save with Litematica or Create show up here, and you can add files.")
            }
            M3Button { visible: !root.all.usable && !root.all.busy && !!root.game.loader && !drop.containsDrag; enabled: root.game.state_ === "idle" && !root.game.hunting; anchors.horizontalCenter: parent.horizontalCenter; style: "tonal"; icon: Icons.puzzle; text: qsTr("Find Litematica"); onClicked: root.litematicaWanted() }
        }
    }
    MaterialsDialog { id: materials }
    AddButton { text: qsTr("Add schematics"); onClicked: root.all.pickFile() }
    PickDialog {
        id: targets
        property string file
        several: true
        action: qsTr("Copy")
        empty: qsTr("There are no other instances.")
        function start(f, name) {
            file = f
            title = qsTr("Copy %1 to").arg(name)
            chosen = []
            rows = Core.instances.list().filter(id => id !== root.game.instanceId).map(id => { const g = Core.instances.get(id); return { value: id, text: g.name, detail: Format.versionLine(g.version, g.loader, "") } })
            open()
        }
        onPicked: v => root.all.copyTo(file, v)
    }
}
