import QtQuick
import QtQuick.Controls
import Louhos

// An instance as a modpack file, to give to someone else.
Dialog_ {
    id: root
    property var game: ({})
    property var chosen: ({}) // path -> on
    readonly property var pack: Core.packExport
    title: qsTr("Export %1").arg(game.name || "")
    function start(id) {
        game = Core.instances.get(id)
        chosen = {}
        name.text = game.name; version.text = "1.0"; words.text = ""; loose.on = true
        pack.look(id)
        open()
        name.forceActiveFocus()
    }
    function isOn(x) { return chosen[x.path] === undefined ? x.on : chosen[x.path] }
    function flip(x) { const c = Object.assign({}, chosen); c[x.path] = !isOn(x); chosen = c }

    contentItem: Column {
        spacing: 14
        Row {
            spacing: 10
            Field { id: name; width: 390; maximumLength: 80; placeholderText: qsTr("Name") }
            Field { id: version; width: 140; maximumLength: 32; placeholderText: qsTr("Version") }
        }
        Field { id: words; width: 540; maximumLength: 256; placeholderText: qsTr("A few words about it, if you like") }
        Rectangle {
            width: 540
            height: mods.height + 28
            radius: Theme.radiusLgx
            color: Theme.surfaceContainerLow
            Column {
                id: mods
                anchors { left: parent.left; leftMargin: 18; right: loose.visible ? loose.left : parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
                spacing: 4
                Label {
                    width: parent.width; wrapMode: Text.Wrap; font.pixelSize: 14; font.weight: Font.Medium
                    text: root.pack.busy ? qsTr("Looking for your files on Modrinth") : root.pack.error ? root.pack.error : root.pack.linked + root.pack.loose.length === 0 ? qsTr("No mods, resource packs or shaders")
                        : root.pack.linked === 1 ? qsTr("1 file is on Modrinth and goes in as a link") : qsTr("%1 files are on Modrinth and go in as links").arg(root.pack.linked)
                }
                Label {
                    visible: !root.pack.busy && root.pack.loose.length > 0
                    width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.15; color: Theme.textVariant
                    readonly property var names: root.pack.loose.map(p => p.split("/").pop())
                    text: (loose.on ? qsTr("Put inside, as they aren't on Modrinth: %1") : qsTr("Left out, as they aren't on Modrinth: %1")).arg(names.slice(0, 5).join(", ") + (names.length > 5 ? qsTr(" and %1 more").arg(names.length - 5) : ""))
                }
            }
            Switch_ { id: loose; visible: !root.pack.busy && root.pack.loose.length > 0; anchors { right: parent.right; rightMargin: 18; verticalCenter: parent.verticalCenter } on: true; onToggled: on = !on; Accessible.name: qsTr("Put the other files in") }
        }
        Label { visible: list.count > 0; topPadding: 4; text: qsTr("From its folder"); font.pixelSize: 14; font.weight: Font.Medium }
        ListView {
            id: list
            visible: count > 0
            width: 540
            height: Math.min(contentHeight, 200, Math.max(87, (root.parent ? root.parent.height : 740) - 440))
            clip: true
            interactive: false
            boundsBehavior: Flickable.StopAtBounds
            spacing: 3
            model: root.pack.extras
            ScrollBar.vertical: ScrollBarM3 {}
            WheelScroller { flick: list }
            delegate: Rectangle {
                id: row
                required property int index
                required property var modelData
                width: list.width
                height: 42
                radius: Theme.radiusMd
                color: Theme.surfaceContainerLow
                Text { x: 18; anchors.verticalCenter: parent.verticalCenter; text: row.modelData.folder ? Icons.folder : Icons.logText; font.family: Theme.iconFont; font.pixelSize: 18; color: Theme.textVariant }
                Label { anchors { left: parent.left; leftMargin: 50; right: size.left; rightMargin: 10; verticalCenter: parent.verticalCenter } elide: Text.ElideMiddle; text: row.modelData.path; font.pixelSize: 14 }
                Label { id: size; anchors { right: sw.left; rightMargin: 14; verticalCenter: parent.verticalCenter } text: Format.size(row.modelData.size); font.pixelSize: Theme.textSm; color: Theme.textVariant }
                Switch_ { id: sw; anchors { right: parent.right; rightMargin: 18; verticalCenter: parent.verticalCenter } on: root.isOn(row.modelData); Accessible.name: row.modelData.path; onToggled: root.flip(row.modelData) }
            }
        }
        Row {
            anchors.right: parent.right
            spacing: 8
            M3Button { style: "text"; text: qsTr("Cancel"); onClicked: root.close() }
            M3Button {
                enabled: !root.pack.busy && !root.pack.writing && name.text.trim() !== ""
                text: root.pack.writing ? qsTr("Saving") : qsTr("Save the file")
                onClicked: { root.close(); root.pack.save(name.text, version.text, words.text, root.pack.extras.filter(x => root.isOn(x)).map(x => x.path), loose.on) }
            }
        }
    }
}
