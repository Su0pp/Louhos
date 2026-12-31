import QtQuick
import QtQuick.Controls
import Louhos

// What has a newer version, what's new in it, and which to update.
Dialog_ {
    id: root
    property var rows: [] // { project, name, from, to, have, next }
    property var skip: ({})
    property int at: 0
    readonly property var from: Core.modVersions
    readonly property var now: rows[at] || ({})
    readonly property var picked: rows.filter(r => !skip[r.project])
    readonly property int tall: Math.max(110, Math.min(230, ((parent ? parent.height : 740) - 230) / 2))
    title: rows.length === 1 ? qsTr("1 update") : qsTr("%1 updates").arg(rows.length)
    function start(list) { rows = list; skip = {}; at = 0; open(); look() }
    function look() { if (now.project) from.look(Core.content.instance, Core.content.kind, now.project) }
    onAtChanged: look()

    contentItem: Column {
        width: 580
        spacing: 12
        ListView {
            id: list
            width: 580
            height: Math.min(contentHeight, root.tall)
            clip: true
            interactive: false
            boundsBehavior: Flickable.StopAtBounds
            spacing: 3
            model: root.rows
            ScrollBar.vertical: ScrollBarM3 {}
            WheelScroller { flick: list }
            delegate: Rectangle {
                id: row
                required property int index
                required property var modelData
                readonly property bool on: root.at === index
                width: list.width
                height: 50
                radius: Theme.radiusMd
                color: on ? Theme.secondaryContainer : area.containsMouse || activeFocus ? Theme.surfaceContainerHigh : Theme.surfaceContainerLow
                activeFocusOnTab: true
                Keys.onReturnPressed: root.at = index
                Accessible.role: Accessible.Button
                Accessible.name: modelData.name
                MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.at = row.index }
                Column {
                    anchors { left: parent.left; leftMargin: 18; right: use.left; rightMargin: 14; verticalCenter: parent.verticalCenter }
                    spacing: 1
                    Label { width: parent.width; elide: Text.ElideRight; text: row.modelData.name; font.pixelSize: 14; font.weight: Font.Medium; color: row.on ? Theme.secondaryContainerText : Theme.textColor }
                    Label { width: parent.width; elide: Text.ElideMiddle; font.pixelSize: Theme.textSm; color: row.on ? Theme.secondaryContainerText : Theme.textVariant; text: qsTr("%1 to %2").arg(row.modelData.from).arg(row.modelData.to) }
                }
                Switch_ { id: use; anchors { right: parent.right; rightMargin: 18; verticalCenter: parent.verticalCenter } on: !root.skip[row.modelData.project]; Accessible.name: row.modelData.name
                          onToggled: { const s = Object.assign({}, root.skip); s[row.modelData.project] = on; root.skip = s } }
            }
        }
        Changelog {
            width: 580
            height: root.tall
            ids: !root.opened || !root.now.project ? [] : root.from.project === root.now.project && root.from.list.length ? Format.since(root.from.list, root.now.have, root.now.next) : root.from.busy ? [] : [root.now.next]
        }
        Row {
            anchors.right: parent.right
            topPadding: 6
            spacing: 8
            M3Button { style: "text"; text: qsTr("Cancel"); onClicked: root.close() }
            M3Button { enabled: root.picked.length > 0 && !Core.modrinth.updating; text: root.picked.length === root.rows.length ? qsTr("Update all") : qsTr("Update %1").arg(root.picked.length); onClicked: { root.close(); Core.modrinth.updateSome(root.picked.map(r => r.project)) } }
        }
    }
}
