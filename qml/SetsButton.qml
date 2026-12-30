import QtQuick
import QtQuick.Controls
import Louhos

// The set of mods in use, and the menu to change it.
Rectangle {
    id: root
    property bool idle: true
    readonly property var sets: Core.modSets
    readonly property bool some: sets.names.length > 0
    signal askName(string title, string words, string now, string action, var then)
    width: line.width + 40
    height: 56
    radius: menu.opened || area.pressed ? Theme.radiusMd : Theme.radiusLg
    color: menu.opened || area.containsMouse ? Theme.surfaceContainerHighest : Theme.surfaceContainerHigh
    border.width: activeFocus ? 2 : 0
    border.color: Theme.primary
    activeFocusOnTab: true
    Keys.onReturnPressed: menu.open()
    Keys.onSpacePressed: menu.open()
    Accessible.role: Accessible.ButtonMenu
    Accessible.name: some ? qsTr("Mod set: %1").arg(sets.current) : qsTr("Mod sets")
    Behavior on radius { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial } }
    Behavior on color { ColorAnimation { duration: Theme.durEffects } }
    Row {
        id: line
        anchors.centerIn: parent
        spacing: 10
        Text { anchors.verticalCenter: parent.verticalCenter; text: Icons.layers; font.family: Theme.iconFont; font.pixelSize: 20; color: Theme.textVariant }
        Label { anchors.verticalCenter: parent.verticalCenter; width: Math.min(implicitWidth, 200); elide: Text.ElideRight; text: root.sets.current || qsTr("Mod sets"); font.pixelSize: 14; font.weight: Font.Medium }
        Text { anchors.verticalCenter: parent.verticalCenter; text: Icons.chevronDown; rotation: 180; font.family: Theme.iconFont; font.pixelSize: 18; color: Theme.textVariant }
    }
    MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: menu.opened ? menu.close() : menu.open() }

    PopMenu {
        id: menu
        y: -height - 6
        width: 270
        transformOrigin: Popup.BottomLeft
        rows: root.sets.names.map(n => ({ text: n, value: ["use", n], on: n === root.sets.current, off: !root.idle && n !== root.sets.current }))
            .concat(root.some ? [{ line: true }] : [], [{ text: qsTr("New set"), icon: Icons.plus, value: ["new"] }],
                    root.some ? [{ text: qsTr("Rename this one"), icon: Icons.pencil, value: ["rename"] }] : [],
                    root.sets.names.filter(n => root.sets.names.length === 1 || n !== root.sets.current).map(n => ({ text: qsTr("Delete %1").arg(n), icon: Icons.trash, value: ["remove", n] })))
        onPicked: v => {
            if (v[0] === "use") root.sets.use(v[1])
            else if (v[0] === "remove") root.sets.remove(v[1])
            else if (v[0] === "rename") root.askName(qsTr("Rename the set"), "", root.sets.current, qsTr("Rename"), n => root.sets.rename(root.sets.current, n))
            else root.askName(qsTr("New set of mods"), (root.some ? qsTr("It starts with the mods that are on now.") : qsTr("A set remembers which mods are on. The new one starts with those that are on now, which are also kept as a set called Standard.")) + " " + qsTr("Switch mods on and off as you like; the set in use remembers it."),
                              "", qsTr("Create"), n => root.sets.create(n, qsTr("Standard")))
        }
    }
}
