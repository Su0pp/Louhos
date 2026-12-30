import QtQuick
import Louhos

// Label and explanation on the left, a control on the right.
Item {
    id: root
    property string title
    property string detail
    property bool first: false
    property bool last: false
    default property alias control: slot.data
    property alias leading: before.data // a picture at the start
    width: parent ? parent.width : 400
    height: Math.max(72, texts.height + 28, slot.height + 28)
    // M3 Expressive list: one group, round on the outside
    Rectangle { visible: root.first || root.last; anchors.fill: parent; radius: Theme.radiusLgx; color: Theme.surfaceContainerLow }
    Rectangle {
        anchors { fill: parent; topMargin: root.first ? Theme.radiusLgx : 0; bottomMargin: root.last ? Theme.radiusLgx : 0 }
        radius: Theme.radiusXs
        color: Theme.surfaceContainerLow
    }
    Item { id: before; x: 18; anchors.verticalCenter: parent.verticalCenter; width: childrenRect.width; height: childrenRect.height }
    Column {
        id: texts
        anchors { left: parent.left; leftMargin: before.width > 0 ? before.width + 34 : 20; right: slot.left; rightMargin: 20; verticalCenter: parent.verticalCenter }
        spacing: 3
        Label { width: parent.width; text: root.title; font.pixelSize: 14; font.weight: Font.Medium; elide: Text.ElideRight }
        Label { visible: text; width: parent.width; text: root.detail; wrapMode: Text.Wrap; font.pixelSize: Theme.textSm; color: Theme.textVariant }
    }
    Item {
        id: slot
        anchors { right: parent.right; rightMargin: 18; verticalCenter: parent.verticalCenter }
        width: childrenRect.width
        height: childrenRect.height
    }
}
