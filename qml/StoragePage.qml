import QtQuick
import QtQuick.Controls
import Louhos

// What takes up space, and what can go.
Item {
    id: root
    signal back
    signal opened(string id)
    readonly property var s: Core.storage
    readonly property var parts: [{ key: "mods", text: qsTr("Mods"), colour: Theme.magenta }, { key: "worlds", text: qsTr("Worlds"), colour: Theme.green }, { key: "backups", text: qsTr("Backups"), colour: Theme.teal },
                                  { key: "shots", text: qsTr("Screenshots"), colour: Theme.yellow }, { key: "other", text: qsTr("Other"), colour: Theme.dark5 }]
    readonly property var chosen: [down, logs, undo].filter(c => c.on && c.size > 0)
    readonly property real sum: chosen.reduce((a, c) => a + c.size, 0)

    IconButton { id: backButton; x: 18; y: 18; icon: Icons.back; tip: qsTr("Settings"); onClicked: root.back() }
    Column {
        anchors { left: backButton.right; leftMargin: 10; verticalCenter: backButton.verticalCenter }
        spacing: 1
        Label { text: qsTr("Disk space"); font.pixelSize: 18; font.weight: Font.Medium }
        Label { font.pixelSize: Theme.textSm; color: Theme.textVariant; text: root.s.total > 0 ? qsTr("Louhos uses %1, and %2 is free").arg(Format.size(root.s.total)).arg(Format.size(root.s.free)) : qsTr("Adding it up") }
    }
    ProgressLine { visible: root.s.busy; anchors { right: parent.right; rightMargin: 28; verticalCenter: backButton.verticalCenter } width: 160 }

    component Spare: SettingRow {
        id: spare
        property string key
        readonly property real size: root.s.spare[key] || 0
        property bool on: true
        Row {
            spacing: 16
            Label { anchors.verticalCenter: parent.verticalCenter; text: Format.size(spare.size); font.pixelSize: 14; font.weight: Font.Medium; color: spare.size > 0 ? Theme.textColor : Theme.dark5 }
            Switch_ { anchors.verticalCenter: parent.verticalCenter; enabled: spare.size > 0; opacity: enabled ? 1 : 0.4; on: spare.on && spare.size > 0; Accessible.name: spare.title; onToggled: spare.on = !spare.on }
        }
    }
    component Head2: Label { topPadding: 18; bottomPadding: 9; leftPadding: 4; font.pixelSize: 14; font.weight: Font.Medium; color: Theme.textVariant }

    Flickable {
        id: flick
        anchors { left: parent.left; right: parent.right; top: backButton.bottom; bottom: parent.bottom; leftMargin: 28; rightMargin: 28; topMargin: 4 }
        contentHeight: rows.height + 28
        clip: true
        interactive: false
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBarM3 {}
        WheelScroller { flick: flick }
        Column {
            id: rows
            width: parent.width
            Head2 { text: qsTr("Can go") }
            Column {
                width: parent.width
                spacing: 3
                Spare { id: down; key: "downloads"; first: true; title: qsTr("Downloads nothing uses"); detail: qsTr("Minecraft versions, libraries and Java that no instance needs any more. They're downloaded again if one does.") }
                Spare { id: logs; key: "logs"; title: qsTr("Old logs and crash reports"); detail: qsTr("The newest log of each instance stays.") }
                Spare { id: undo; key: "undo"; on: false; title: qsTr("What Undo keeps"); detail: qsTr("Older versions of mods. Without them, changes made so far can't be undone.") }
                SettingRow {
                    last: true
                    title: root.sum > 0 ? qsTr("%1 chosen").arg(Format.size(root.sum)) : qsTr("Nothing chosen")
                    M3Button { enabled: !root.s.busy && root.sum > 0; text: root.s.cleaning ? qsTr("Cleaning up") : qsTr("Clean up"); onClicked: root.s.clean(root.chosen.map(c => c.key)) }
                }
            }
            Head2 { text: qsTr("Instances") }
            Flow {
                width: parent.width
                spacing: 16
                bottomPadding: 10
                leftPadding: 4
                Repeater {
                    model: root.parts
                    Row {
                        id: key
                        required property var modelData
                        spacing: 7
                        Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 10; height: 10; radius: 5; color: key.modelData.colour }
                        Label { text: key.modelData.text; font.pixelSize: Theme.textSm; color: Theme.textVariant }
                    }
                }
            }
            Column {
                width: parent.width
                spacing: 3
                Repeater {
                    id: list
                    model: root.s.instances
                    Item {
                        id: row
                        required property var modelData
                        required property int index
                        readonly property bool first: index === 0
                        readonly property bool last: index === list.count - 1
                        width: rows.width
                        height: 66
                        Rectangle { visible: row.first || row.last; anchors.fill: parent; radius: Theme.radiusLgx; color: Theme.surfaceContainerLow }
                        Rectangle { anchors { fill: parent; topMargin: row.first ? 20 : 0; bottomMargin: row.last ? 20 : 0 } radius: Theme.radiusXs; color: Theme.surfaceContainerLow }
                        Label { x: 20; y: 13; width: parent.width - 160; elide: Text.ElideRight; text: row.modelData.name; font.pixelSize: 14; font.weight: Font.Medium }
                        Label { anchors { right: parent.right; rightMargin: 20 } y: 13; text: Format.size(row.modelData.size); font.pixelSize: 14; color: Theme.textVariant }
                        Row {
                            x: 20; y: 42
                            spacing: 2
                            Repeater {
                                model: root.parts
                                Rectangle {
                                    required property var modelData
                                    readonly property real share: root.s.instances[0].size > 0 ? row.modelData[modelData.key] / root.s.instances[0].size : 0
                                    visible: share > 0.002
                                    width: Math.max(4, share * (row.width - 56))
                                    height: 8
                                    radius: 4
                                    color: modelData.colour
                                    HoverHandler { id: over }
                                    TipM3 { visible: over.hovered; text: modelData.text + ", " + Format.size(row.modelData[modelData.key]) }
                                }
                            }
                        }
                        MouseArea { anchors.fill: parent; z: -1; cursorShape: Qt.PointingHandCursor; onClicked: root.opened(row.modelData.id) }
                    }
                }
            }
            Head2 { text: qsTr("In common") }
            Column {
                width: parent.width
                spacing: 3
                Repeater {
                    model: [{ key: "assets", text: qsTr("Sounds, music and languages") }, { key: "libraries", text: qsTr("Libraries and mod loaders") }, { key: "java", text: qsTr("Java") }, { key: "versions", text: qsTr("Minecraft itself") }]
                    SettingRow {
                        required property var modelData
                        required property int index
                        first: index === 0
                        last: index === 3
                        title: modelData.text
                        Label { text: Format.size(root.s.common[modelData.key] || 0); font.pixelSize: 14; color: Theme.textVariant }
                    }
                }
            }
        }
    }
}
