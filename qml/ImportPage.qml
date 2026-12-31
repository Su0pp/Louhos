import QtQuick
import QtQuick.Controls
import Louhos

// Instances of other launchers on this computer.
Item {
    id: root
    signal back
    readonly property var packs: Core.packs

    IconButton { id: backButton; x: 18; y: 18; icon: Icons.back; tip: qsTr("Library"); onClicked: root.back() }
    Column {
        anchors { left: backButton.right; leftMargin: 10; right: other.left; rightMargin: 12; verticalCenter: backButton.verticalCenter }
        spacing: 1
        Label { text: qsTr("Import"); font.pixelSize: 18; font.weight: Font.Medium }
        Label { width: parent.width; elide: Text.ElideRight; font.pixelSize: Theme.textSm; color: Theme.textVariant; text: qsTr("Worlds, mods and settings are copied. The originals stay as they are.") }
    }
    M3Button { id: other; anchors { right: parent.right; rightMargin: 28; verticalCenter: backButton.verticalCenter } style: "tonal"; icon: Icons.folder; text: qsTr("Another folder"); onClicked: root.packs.pickFolder() }

    ListView {
        id: list
        anchors { left: parent.left; leftMargin: 28; right: parent.right; rightMargin: 28; top: backButton.bottom; topMargin: 16; bottom: parent.bottom }
        clip: true
        interactive: false
        boundsBehavior: Flickable.StopAtBounds
        spacing: 6
        bottomMargin: 24
        model: root.packs.found
        ScrollBar.vertical: ScrollBarM3 {}
        WheelScroller { flick: list }
        delegate: Rectangle {
            id: row
            required property int index
            required property var modelData
            property var game: Core.instances.get(modelData.instance)
            readonly property bool busy: modelData.imported && game.state_ === "preparing"
            Connections { target: Core.instances; enabled: row.modelData.imported; function onInstanceChanged(id) { if (id === row.modelData.instance) row.game = Core.instances.get(id) } }
            width: list.width
            height: 88
            radius: Theme.radiusLgx
            color: Theme.surfaceContainerLow
            Tile { id: tile; x: 16; width: 56; height: 56; anchors.verticalCenter: parent.verticalCenter; art: row.modelData.icon; colour: row.modelData.colour; picture: row.modelData.picture }
            Column {
                anchors { left: tile.right; leftMargin: 16; right: button.left; rightMargin: 14; verticalCenter: parent.verticalCenter }
                spacing: row.busy ? 5 : 3
                Label { width: parent.width; text: row.modelData.name; font.pixelSize: Theme.textLg; font.weight: Font.Medium; elide: Text.ElideRight }
                Label { width: parent.width; text: row.modelData.line; color: Theme.textVariant; elide: Text.ElideRight }
                Label { visible: row.busy; width: parent.width; elide: Text.ElideRight; font.pixelSize: Theme.textSm; color: Theme.primary; text: Format.progress(row.game) }
                ProgressLine { visible: row.busy; width: parent.width; implicitHeight: 6; value: row.game.progress === undefined ? -1 : row.game.progress }
                Label {
                    visible: !row.busy
                    width: parent.width; elide: row.modelData.note ? Text.ElideRight : Text.ElideMiddle; font.pixelSize: Theme.textSm
                    color: row.modelData.note ? Theme.yellow : Theme.dark5
                    text: row.modelData.note || qsTr("%1, %2").arg(row.modelData.launcher).arg(row.modelData.folder)
                }
            }
            M3Button {
                id: button
                anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter }
                width: 116
                enabled: row.busy || !row.modelData.imported
                style: row.modelData.imported ? "tonal" : "filled"
                text: row.busy ? qsTr("Stop") : row.modelData.imported ? qsTr("Imported") : qsTr("Import")
                onClicked: row.busy ? Core.stop(row.modelData.instance) : root.packs.import(row.index)
            }
        }
    }
    Label {
        visible: list.count === 0
        anchors.centerIn: list
        width: Math.min(420, list.width - 40)
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        lineHeight: 1.2
        color: Theme.textVariant
        text: qsTr("No instances of Prism Launcher, MultiMC or the official launcher were found. If yours are somewhere unusual, pick their folder.")
    }
}
