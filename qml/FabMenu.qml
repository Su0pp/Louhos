import QtQuick
import QtQuick.Controls
import Louhos

// M3 Expressive FAB menu: the button turns into a close button and its choices slide out.
Item {
    id: root
    signal blank
    signal modpack
    signal bringIn
    width: 56; height: 56

    Rectangle {
        id: button
        anchors.fill: parent
        radius: area.pressed || menu.opened ? 28 : Theme.radiusLg
        color: menu.opened ? Theme.secondary : Theme.secondaryContainer
        activeFocusOnTab: true
        border.width: activeFocus ? 2 : 0
        border.color: Theme.primary
        Keys.onReturnPressed: menu.open()
        Keys.onSpacePressed: menu.open()
        Accessible.role: Accessible.ButtonMenu
        Accessible.name: qsTr("Add an instance")
        Behavior on radius { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial } }
        Behavior on color { ColorAnimation { duration: Theme.durEffects } }
        Text {
            anchors.centerIn: parent
            text: Icons.plus; font.family: Theme.iconFont; font.pixelSize: 26
            color: menu.opened ? Theme.bgDark : Theme.secondaryContainerText
            rotation: menu.opened ? 45 : 0
            Behavior on rotation { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial } }
        }
        MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: menu.opened ? menu.close() : menu.open() }
        TipM3 { visible: area.containsMouse && !menu.opened; text: qsTr("Add an instance"); x: parent.width + 8; y: 14 }
    }

    Popup {
        id: menu
        x: root.width + 10
        y: 0
        padding: 0
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
        background: null
        contentItem: Column {
            spacing: 4
            Repeater {
                model: [{ icon: Icons.cube, text: qsTr("New instance"), go: root.blank }, { icon: Icons.box, text: qsTr("Modpack"), go: root.modpack }, { icon: Icons.importIn, text: qsTr("Import from another launcher"), go: root.bringIn }]
                Rectangle {
                    id: item
                    required property var modelData
                    required property int index
                    width: line.width + 48; height: 56; radius: 28
                    color: Theme.secondaryContainer
                    activeFocusOnTab: true
                    focus: index === 0
                    border.width: activeFocus ? 2 : 0
                    border.color: Theme.primary
                    function pick() { menu.close(); modelData.go() }
                    Keys.onReturnPressed: pick()
                    Keys.onSpacePressed: pick()
                    Accessible.role: Accessible.MenuItem
                    Accessible.name: modelData.text
                    Rectangle { anchors.fill: parent; radius: 28; color: Theme.secondaryContainerText; opacity: over.containsMouse ? Theme.hoverOpacity : 0 }
                    Row {
                        id: line
                        anchors.centerIn: parent
                        spacing: 12
                        Text { anchors.verticalCenter: parent.verticalCenter; text: item.modelData.icon; font.family: Theme.iconFont; font.pixelSize: 21; color: Theme.secondaryContainerText }
                        Label { anchors.verticalCenter: parent.verticalCenter; text: item.modelData.text; font.pixelSize: Theme.textLg; font.weight: Font.Medium; color: Theme.secondaryContainerText }
                    }
                    MouseArea { id: over; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: item.pick() }
                    // one after the other
                    transform: Translate { id: shift; x: -30 }
                    opacity: 0
                    SequentialAnimation {
                        running: menu.visible
                        PropertyAction { target: item; property: "opacity"; value: 0 }
                        PauseAnimation { duration: item.index * 40 }
                        ParallelAnimation {
                            NumberAnimation { target: item; property: "opacity"; from: 0; to: 1; duration: Theme.durEffects }
                            NumberAnimation { target: shift; property: "x"; from: -30; to: 0; duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial }
                        }
                    }
                }
            }
        }
    }
}
