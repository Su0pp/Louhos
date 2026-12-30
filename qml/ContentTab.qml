import QtQuick
import QtQuick.Controls
import Louhos

// Mods, resource packs and shaders of an instance.
Item {
    id: root
    property var game: ({})
    signal browse(string kind)
    signal loaderWanted
    readonly property var content: Core.content
    readonly property bool mods: content.kind === "mod"
    readonly property bool needsLoader: mods && !game.loader
    readonly property string what: mods ? qsTr("mods") : content.kind === "shader" ? qsTr("shaders") : qsTr("resource packs")

    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusLgx
        color: drop.containsDrag ? Theme.primaryContainer : list.count ? "transparent" : Theme.surfaceContainerLow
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
            model: root.content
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
                readonly property bool first: index === 0
                readonly property bool last: index === list.count - 1
                width: list.width
                height: 64
                Rectangle { visible: row.first || row.last; anchors.fill: parent; radius: Theme.radiusLgx; color: Theme.surfaceContainerLow }
                Rectangle { anchors { fill: parent; topMargin: row.first ? 20 : 0; bottomMargin: row.last ? 20 : 0 } radius: Theme.radiusXs; color: Theme.surfaceContainerLow }
                ProjectIcon { id: pic; x: 12; width: 42; height: 42; anchors.verticalCenter: parent.verticalCenter; source: row.icon; kind: root.content.kind; opacity: row.on ? 1 : 0.4 }
                Column {
                    anchors { left: pic.right; leftMargin: 14; right: buttons.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    spacing: 3
                    opacity: row.on ? 1 : 0.5
                    Label { width: parent.width; text: row.name; font.pixelSize: 14; font.weight: Font.Medium; elide: Text.ElideRight }
                    Label { width: parent.width; text: row.version || row.file; font.pixelSize: Theme.textSm; color: Theme.textVariant; elide: Text.ElideMiddle }
                }
                Row {
                    id: buttons
                    anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter }
                    spacing: 6
                    IconButton { visible: row.project !== ""; icon: Icons.web; tip: qsTr("Its page on Modrinth"); onClicked: Core.modrinth.openPage(row.project) }
                    IconButton { icon: Icons.trash; tip: qsTr("Move to Trash"); onClicked: root.content.remove(row.file) }
                    Switch_ { visible: root.mods; anchors.verticalCenter: parent.verticalCenter; on: row.on; Accessible.name: row.name; onToggled: root.content.setEnabled(row.file, !row.on) }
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
                    : root.needsLoader ? qsTr("Mods need a mod loader, and this instance has none.")
                    : qsTr("No %1 yet. Add some from Modrinth, or drop files here.").arg(root.what)
            }
            M3Button { visible: root.needsLoader && !root.content.busy; enabled: root.game.state_ === "idle"; anchors.horizontalCenter: parent.horizontalCenter; style: "tonal"; text: qsTr("Pick a mod loader"); onClicked: root.loaderWanted() }
        }
    }

    // M3 extended floating action button
    Rectangle {
        visible: !root.needsLoader
        anchors { right: parent.right; bottom: parent.bottom; bottomMargin: 22 }
        width: label.width + 48; height: 56
        radius: area.pressed ? 28 : Theme.radiusLg
        color: Theme.primaryContainer
        activeFocusOnTab: true
        border.width: activeFocus ? 2 : 0
        border.color: Theme.primary
        Keys.onReturnPressed: root.browse(root.content.kind)
        Keys.onSpacePressed: root.browse(root.content.kind)
        Accessible.role: Accessible.Button
        Accessible.name: qsTr("Add %1").arg(root.what)
        Behavior on radius { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial } }
        Rectangle { anchors.fill: parent; radius: parent.radius; color: Theme.primaryContainerText; opacity: area.containsMouse ? Theme.hoverOpacity : 0 }
        Row {
            id: label
            anchors.centerIn: parent
            spacing: 10
            Text { anchors.verticalCenter: parent.verticalCenter; text: Icons.plus; font.family: Theme.iconFont; font.pixelSize: 22; color: Theme.primaryContainerText }
            Label { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Add %1").arg(root.what); font.pixelSize: Theme.textLg; font.weight: Font.Medium; color: Theme.primaryContainerText }
        }
        MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.browse(root.content.kind) }
    }
}
