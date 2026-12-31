import QtQuick
import QtQuick.Controls
import Louhos

// One thing out of a list that can be long, or several. rows: [{ value, text, detail }]
Dialog_ {
    id: root
    property var rows: []
    property bool several: false
    property var chosen: []
    property string empty
    property string action: qsTr("Done")
    signal picked(var value) // the value, or a list of them with several
    contentItem: Column {
        spacing: 18
        Rectangle {
            width: 440
            height: root.rows.length ? Math.min(330, list.contentHeight + 12) : 90
            radius: Theme.radiusLgx
            color: Theme.surfaceContainerLow
            ListView {
                id: list
                anchors { fill: parent; margins: 6 }
                clip: true
                interactive: false
                boundsBehavior: Flickable.StopAtBounds
                model: root.rows
                ScrollBar.vertical: ScrollBarM3 {}
                WheelScroller { flick: list }
                delegate: Rectangle {
                    id: row
                    required property var modelData
                    readonly property bool on: root.chosen.includes(modelData.value)
                    function pick() {
                        if (root.several) root.chosen = on ? root.chosen.filter(v => v !== modelData.value) : root.chosen.concat([modelData.value])
                        else { root.close(); root.picked(modelData.value) }
                    }
                    width: list.width
                    height: 50
                    radius: on ? 25 : Theme.radiusMd
                    color: on ? Theme.primaryContainer : area.containsMouse ? Theme.surfaceContainerHigh : "transparent"
                    border.width: activeFocus ? 2 : 0
                    border.color: Theme.primary
                    activeFocusOnTab: true
                    Keys.onReturnPressed: pick()
                    Keys.onSpacePressed: pick()
                    Accessible.role: root.several ? Accessible.CheckBox : Accessible.RadioButton
                    Accessible.name: modelData.text
                    Accessible.checked: on
                    Column {
                        anchors { left: parent.left; leftMargin: 18; right: mark.left; rightMargin: 10; verticalCenter: parent.verticalCenter }
                        Label { width: parent.width; elide: Text.ElideRight; text: row.modelData.text; font.pixelSize: 14; font.weight: row.on ? Font.Medium : Font.Normal; color: row.on ? Theme.primaryContainerText : Theme.textColor }
                        Label { visible: text !== ""; width: parent.width; elide: Text.ElideRight; text: row.modelData.detail || ""; font.pixelSize: Theme.textSm; color: Theme.textVariant }
                    }
                    Text { id: mark; anchors { right: parent.right; rightMargin: 18; verticalCenter: parent.verticalCenter } opacity: row.on ? 1 : 0; text: Icons.check; font.family: Theme.iconFont; font.pixelSize: 18; color: Theme.primaryContainerText }
                    MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: row.pick() }
                }
            }
            Label { visible: root.rows.length === 0; anchors.centerIn: parent; text: root.empty; color: Theme.textVariant }
        }
        Row {
            anchors.right: parent.right
            spacing: 8
            M3Button { style: "text"; text: qsTr("Cancel"); onClicked: root.close() }
            M3Button { visible: root.several; enabled: root.chosen.length > 0; text: root.action; onClicked: { root.close(); root.picked(root.chosen) } }
        }
    }
}
