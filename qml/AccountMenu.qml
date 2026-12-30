import QtQuick
import QtQuick.Controls
import Louhos

// Who's playing, and the menu to change that.
Item {
    id: root
    readonly property var accounts: Core.accounts
    signal manage
    signal add
    width: button.width
    height: 44

    Rectangle {
        id: button
        width: line.width + 22
        height: parent.height
        radius: menu.opened || area.pressed ? Theme.radiusMd : height / 2
        color: menu.opened ? Theme.surfaceContainerHighest : area.containsMouse ? Theme.surfaceContainerHigh : Theme.surfaceContainer
        activeFocusOnTab: true
        border.width: activeFocus ? 2 : 0
        border.color: Theme.primary
        function pick() { if (root.accounts.count === 0) root.add(); else if (menu.opened) menu.close(); else menu.open() }
        Keys.onReturnPressed: pick()
        Keys.onSpacePressed: pick()
        Accessible.role: Accessible.ButtonMenu
        Accessible.name: root.accounts.count ? qsTr("Playing as %1").arg(root.accounts.currentName) : qsTr("Sign in")
        Behavior on radius { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial } }
        Behavior on color { ColorAnimation { duration: Theme.durEffects } }
        Row {
            id: line
            x: 7
            anchors.verticalCenter: parent.verticalCenter
            spacing: 10
            Head { visible: root.accounts.count > 0; width: 30; height: 30; path: root.accounts.currentHead; name: root.accounts.currentName }
            Text { visible: root.accounts.count === 0; leftPadding: 8; anchors.verticalCenter: parent.verticalCenter; text: Icons.account; font.family: Theme.iconFont; font.pixelSize: 19; color: Theme.textColor }
            Label { anchors.verticalCenter: parent.verticalCenter; width: Math.min(implicitWidth, 180); elide: Text.ElideRight; text: root.accounts.count ? root.accounts.currentName : qsTr("Sign in"); font.pixelSize: 14; font.weight: Font.Medium }
            Text {
                visible: root.accounts.count > 0
                anchors.verticalCenter: parent.verticalCenter
                text: Icons.chevronDown; font.family: Theme.iconFont; font.pixelSize: 18; color: Theme.textVariant
                rotation: menu.opened ? 180 : 0
                Behavior on rotation { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial } }
            }
        }
        MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: button.pick() }
    }

    component Entry: Rectangle {
        id: entry
        property string text
        property string icon
        property bool on: false
        default property alias extra: slot.data
        signal picked
        width: list.width
        height: 52
        radius: on ? 26 : Theme.radiusMd
        color: on ? Theme.primaryContainer : over.containsMouse || activeFocus ? Theme.alpha(Theme.textColor, Theme.hoverOpacity) : "transparent"
        activeFocusOnTab: true
        Keys.onReturnPressed: picked()
        Keys.onSpacePressed: picked()
        Accessible.role: Accessible.MenuItem
        Accessible.name: text
        Item { id: slot; x: 12; width: 32; height: 32; anchors.verticalCenter: parent.verticalCenter
               Text { visible: entry.icon !== ""; anchors.centerIn: parent; text: entry.icon; font.family: Theme.iconFont; font.pixelSize: 20; color: Theme.textVariant } }
        Label { anchors { left: slot.right; leftMargin: 12; right: tick.left; rightMargin: 8; verticalCenter: parent.verticalCenter } text: entry.text; elide: Text.ElideRight; font.pixelSize: 14; font.weight: entry.on ? Font.Medium : Font.Normal; color: entry.on ? Theme.primaryContainerText : Theme.textColor }
        Text { id: tick; anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter } text: entry.on ? Icons.check : ""; font.family: Theme.iconFont; font.pixelSize: 18; color: Theme.primaryContainerText }
        MouseArea { id: over; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: entry.picked() }
    }

    Popup {
        id: menu
        x: root.width - width
        y: root.height + 6
        width: 280
        padding: 6
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
        transformOrigin: Popup.TopRight
        background: Rectangle { radius: Theme.radiusLgx; color: Theme.surfaceContainerHigh }
        enter: Transition {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.durEffects }
            NumberAnimation { property: "scale"; from: 0.9; to: 1; duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial }
        }
        exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: 100 } }
        contentItem: Column {
            id: list
            spacing: 2
            Repeater {
                model: root.accounts
                Entry {
                    id: who
                    required property string uuid
                    required property string name
                    required property string head
                    text: name
                    on: root.accounts.current === uuid
                    onPicked: { root.accounts.current = uuid; menu.close() }
                    Head { path: who.head; name: who.name }
                }
            }
            Rectangle { x: 12; width: parent.width - 24; height: 1; color: Theme.outlineVariant }
            Entry { text: qsTr("Add an account"); icon: Icons.plus; onPicked: { menu.close(); root.add() } }
            Entry { text: qsTr("Manage accounts"); icon: Icons.account; onPicked: { menu.close(); root.manage() } }
        }
    }
}
