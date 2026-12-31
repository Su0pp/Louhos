import QtQuick
import QtQuick.Controls
import Louhos

// Versions to pick from. model: { id, title, detail, date, odd }
Rectangle {
    id: root
    property var model: []
    property string picked
    property string message
    signal chosen(string id)
    radius: Theme.radiusLgx
    color: Theme.surfaceContainerLow
    ListView {
        id: list
        anchors.fill: parent
        anchors.margins: 6
        clip: true
        interactive: false
        boundsBehavior: Flickable.StopAtBounds
        model: root.model
        function find() { const i = root.model.findIndex(v => v.id === root.picked); if (i >= 0) positionViewAtIndex(i, ListView.Contain) }
        onCountChanged: Qt.callLater(find)
        Connections { target: root; function onPickedChanged() { Qt.callLater(list.find) } }
        ScrollBar.vertical: ScrollBarM3 {}
        WheelScroller { flick: list }
        delegate: Rectangle {
            id: row
            required property var modelData
            readonly property bool on: root.picked === modelData.id
            width: list.width
            height: 48
            radius: on ? 24 : Theme.radiusMd
            color: on ? Theme.primaryContainer : area.containsMouse || activeFocus ? Theme.surfaceContainerHigh : "transparent"
            activeFocusOnTab: true
            Keys.onReturnPressed: root.chosen(modelData.id)
            Keys.onSpacePressed: root.chosen(modelData.id)
            Accessible.role: Accessible.RadioButton
            Accessible.name: modelData.title
            Accessible.checked: on
            Column {
                anchors { left: parent.left; leftMargin: 18; right: date.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                spacing: 1
                Label { width: parent.width; elide: Text.ElideRight; text: row.modelData.title; font.pixelSize: 14; font.weight: row.on ? Font.Medium : Font.Normal; color: row.on ? Theme.primaryContainerText : Theme.textColor }
                Label { width: parent.width; elide: Text.ElideRight; text: row.modelData.detail; font.pixelSize: Theme.textSm; color: row.modelData.odd ? Theme.yellow : Theme.textVariant }
            }
            Label { id: date; anchors { right: parent.right; rightMargin: 20; verticalCenter: parent.verticalCenter } text: row.modelData.date; font.pixelSize: Theme.textSm; color: Theme.textVariant }
            MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.chosen(row.modelData.id) }
        }
    }
    Label { visible: list.count === 0; anchors.centerIn: parent; width: parent.width - 40; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; color: Theme.textVariant; text: root.message }
}
