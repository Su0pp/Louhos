import QtQuick
import QtQuick.Controls
import Louhos

// What a schematic takes to build, to tick off.
Dialog_ {
    id: root
    readonly property var m: Core.materials
    readonly property int left: m.rows.length - m.gathered
    title: qsTr("Materials for %1").arg(m.name)
    function start(instance, file) { m.look(instance, file); open() }
    onClosed: m.close()
    contentItem: Column {
        spacing: 16
        Item {
            width: 560
            height: 30
            Label {
                anchors.verticalCenter: parent.verticalCenter
                color: Theme.textVariant
                text: root.m.busy ? qsTr("Counting the blocks") : root.m.rows.length === 0 ? "" : root.left === 0 ? qsTr("You have everything") : qsTr("%1 of %2 gathered").arg(root.m.gathered).arg(root.m.rows.length)
            }
            Rectangle {
                visible: root.m.rows.length > 0
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                width: 220; height: 8; radius: 4
                color: Theme.surfaceContainerHighest
                Rectangle { height: 8; radius: 4; width: parent.width * root.m.gathered / Math.max(1, root.m.rows.length); color: root.left === 0 ? Theme.green : Theme.primary; Behavior on width { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.OutCubic } } }
            }
        }
        Rectangle {
            width: 560
            height: Math.min(400, (root.parent ? root.parent.height : 740) - 270)
            radius: Theme.radiusLgx
            color: Theme.surfaceContainerLow
            ListView {
                id: list
                anchors { fill: parent; margins: 6 }
                clip: true
                interactive: false
                boundsBehavior: Flickable.StopAtBounds
                // Only a new schematic makes a new list, so ticking one off doesn't jump back to the top
                model: root.m.rows.length
                ScrollBar.vertical: ScrollBarM3 {}
                WheelScroller { flick: list }
                delegate: Rectangle {
                    id: row
                    required property int index
                    readonly property var it: root.m.rows[index] || ({})
                    readonly property bool done: !!it.done
                    function flip() { root.m.setDone(it.id, !done) }
                    width: list.width
                    height: 46
                    radius: Theme.radiusMd
                    color: area.containsMouse ? Theme.surfaceContainerHigh : "transparent"
                    border.width: activeFocus ? 2 : 0
                    border.color: Theme.primary
                    activeFocusOnTab: true
                    Keys.onSpacePressed: flip()
                    Keys.onReturnPressed: flip()
                    Accessible.role: Accessible.CheckBox
                    Accessible.name: (it.name || "") + ", " + (it.stack || "")
                    Accessible.checked: done
                    Rectangle {
                        id: box
                        x: 12; width: 22; height: 22; anchors.verticalCenter: parent.verticalCenter
                        radius: row.done ? 11 : 7
                        color: row.done ? Theme.primary : "transparent"
                        border.width: row.done ? 0 : 2
                        border.color: Theme.outline
                        Behavior on radius { NumberAnimation { duration: Theme.durFastSpatial } }
                        Text { visible: row.done; anchors.centerIn: parent; text: Icons.check; font.family: Theme.iconFont; font.pixelSize: 15; color: Theme.primaryText }
                    }
                    Label { anchors { left: box.right; leftMargin: 14; right: amount.left; rightMargin: 12; verticalCenter: parent.verticalCenter } elide: Text.ElideRight; text: row.it.name || ""; font.pixelSize: 14; opacity: row.done ? 0.5 : 1 }
                    Row {
                        id: amount
                        anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter }
                        spacing: 10
                        opacity: row.done ? 0.5 : 1
                        Label { visible: text !== String(row.it.count); anchors.verticalCenter: parent.verticalCenter; text: row.it.stack || ""; font.pixelSize: Theme.textSm; color: Theme.textVariant }
                        Label { anchors.verticalCenter: parent.verticalCenter; text: Format.count(row.it.count || 0); font.pixelSize: 14; font.weight: Font.Medium }
                    }
                    MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: row.flip() }
                }
            }
            Label { visible: text !== ""; anchors.centerIn: parent; width: parent.width - 60; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; lineHeight: 1.2; color: Theme.textVariant; text: root.m.error ? root.m.error : !root.m.busy && root.m.rows.length === 0 ? qsTr("There are no blocks in it.") : "" }
        }
        Item {
            width: 560
            height: 40
            M3Button { visible: root.m.gathered > 0; style: "text"; text: qsTr("Start over"); onClicked: root.m.clear() }
            Row {
                anchors.right: parent.right
                spacing: 8
                M3Button { visible: root.m.rows.length > 0; style: "tonal"; icon: copied.running ? Icons.check : Icons.copy; text: copied.running ? qsTr("Copied") : qsTr("Copy the list"); onClicked: { Core.copyText(root.m.text()); copied.restart() } }
                M3Button { text: qsTr("Done"); onClicked: root.close() }
            }
            Timer { id: copied; interval: 1800 }
        }
    }
}
