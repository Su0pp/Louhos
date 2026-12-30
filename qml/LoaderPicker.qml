import QtQuick
import QtQuick.Controls
import Louhos

// Mod loader and its version for one Minecraft version.
Item {
    id: root
    property string game
    property string kind      // "" = no mods
    property string version
    readonly property bool ready: kind === "" || version !== ""
    readonly property var list: Core.loaders
    implicitHeight: 38

    function look() { version = ""; list.look(kind, game); Qt.callLater(settle) }
    function settle() { if (kind && list.kind === kind && !version) version = list.best }
    // Starts from a choice made earlier and keeps its version.
    function set(k, v) { kind = k; version = v; if (k) list.look(k, game) }
    onGameChanged: if (kind) look()
    Connections { target: root.list; function onChanged() { root.settle() } }

    Segmented {
        id: kinds
        options: [{ value: "", text: qsTr("No mods") }, { value: "fabric", text: "Fabric" }, { value: "neoforge", text: "NeoForge" }, { value: "forge", text: "Forge" }, { value: "quilt", text: "Quilt" }]
        value: root.kind
        onPicked: v => { if (v !== root.kind) { root.kind = v; root.look() } }
    }
    M3Button {
        id: button
        visible: root.kind !== "" && root.version !== ""
        anchors.right: parent.right
        width: Math.min(implicitWidth, parent.width - kinds.width - 8)
        clip: true
        height: 38
        style: "tonal"
        text: root.version
        onClicked: menu.open()
        Popup {
            id: menu
            x: button.width - width
            y: -height - 6
            width: 240
            height: Math.min(260, rows.contentHeight + 12)
            padding: 6
            focus: true // Escape closes this, not the dialog around it
            background: Rectangle { radius: Theme.radiusLg; color: Theme.surfaceContainerHighest }
            contentItem: ListView {
                id: rows
                clip: true
                interactive: false
                boundsBehavior: Flickable.StopAtBounds
                model: root.list
                ScrollBar.vertical: ScrollBarM3 {}
                WheelScroller { flick: rows }
                delegate: Rectangle {
                    id: row
                    required property string version
                    required property bool stable
                    readonly property bool on: version === root.version
                    width: rows.width; height: 36
                    radius: on ? 18 : Theme.radiusSm
                    color: on ? Theme.primaryContainer : area.containsMouse ? Theme.alpha(Theme.textColor, Theme.hoverOpacity) : "transparent"
                    Label { x: 14; width: parent.width - 28; anchors.verticalCenter: parent.verticalCenter; text: row.version; elide: Text.ElideRight; color: row.on ? Theme.primaryContainerText : row.stable ? Theme.textColor : Theme.dark5 }
                    MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: { root.version = row.version; menu.close() } }
                }
            }
        }
    }
    Label {
        visible: root.kind !== "" && root.version === ""
        anchors { left: kinds.right; leftMargin: 14; right: parent.right; verticalCenter: parent.verticalCenter }
        horizontalAlignment: Text.AlignRight
        wrapMode: Text.Wrap
        maximumLineCount: 2
        elide: Text.ElideRight
        font.pixelSize: Theme.textSm
        color: root.list.error ? Theme.red : Theme.textVariant
        text: root.list.busy ? qsTr("Loading") : root.list.error
    }
}
