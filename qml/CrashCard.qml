import QtQuick
import Louhos

// What probably went wrong, above the log.
Rectangle {
    id: root
    property var findings: []
    property var game: ({})
    signal search(string what)
    signal settingsWanted
    signal huntWanted
    property bool hunting: false
    visible: findings.length > 0
    height: visible ? Math.min(box.height, 260) + 32 : 0
    radius: Theme.radiusLgx
    color: Theme.errorContainerColor
    clip: true
    Flickable {
        id: flick
        anchors { fill: parent; margins: 16 }
        contentHeight: box.height
        interactive: false
        clip: true
        WheelScroller { flick: flick; chain: true }
        Column {
            id: box
            width: parent.width
            spacing: 14
            Repeater {
                model: root.findings
                Item {
                    id: item
                    required property var modelData
                    readonly property string act: modelData.action
                    width: box.width
                    height: Math.max(texts.height, 40)
                    Text { id: mark; x: 4; y: 1; text: Icons.alert; font.family: Theme.iconFont; font.pixelSize: 20; color: Theme.red }
                    Column {
                        id: texts
                        anchors { left: mark.right; leftMargin: 14; right: button.visible ? button.left : parent.right; rightMargin: 14 }
                        spacing: 3
                        Label { width: parent.width; wrapMode: Text.Wrap; text: item.modelData.title; font.pixelSize: Theme.textLg; font.weight: Font.Medium }
                        Label { width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.15; text: item.modelData.text; color: Theme.textVariant }
                    }
                    M3Button {
                        id: button
                        visible: item.act !== "" && !(root.hunting && ["disable", "search", "hunt"].includes(item.act))
                        enabled: root.game.state_ === "idle"
                        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                        style: "tonal"
                        text: item.act === "hunt" ? qsTr("Look for it") : item.act === "search" ? qsTr("Find it") : item.act === "disable" ? qsTr("Switch it off") : item.act === "repair" ? qsTr("Check and repair")
                            : item.act === "java" ? qsTr("Use the right Java") : qsTr("Open settings")
                        onClicked: {
                            if (item.act === "hunt") root.huntWanted()
                            else if (item.act === "search") root.search(item.modelData.value)
                            else if (item.act === "disable") Core.disableMod(root.game.instanceId, item.modelData.value)
                            else if (item.act === "repair") Core.repair(root.game.instanceId)
                            else if (item.act === "java") Core.instances.update(root.game.instanceId, { javaPath: "" })
                            else root.settingsWanted()
                        }
                    }
                }
            }
        }
    }
}
