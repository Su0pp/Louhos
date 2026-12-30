import QtQuick
import QtQuick.Controls
import Louhos

// A menu of a few things to pick. rows: [{ text, icon, value, on, danger, off, line }], line: only a line.
Popup {
    id: root
    property var rows: []
    signal picked(var value)
    width: 250
    padding: 6
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
    // Opens where the mouse is, inside the window
    function at(item, px, py) {
        const p = item.mapToItem(parent, px, py)
        x = Math.max(8, Math.min(p.x, parent.width - width - 8))
        y = p.y + implicitHeight > parent.height - 8 ? Math.max(8, p.y - implicitHeight) : p.y
        open()
    }
    background: Rectangle { radius: Theme.radiusLgx; color: Theme.surfaceContainerHigh; border.width: 1; border.color: Theme.outlineVariant }
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.durEffects }
        NumberAnimation { property: "scale"; from: 0.9; to: 1; duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: 100 } }
    contentItem: Column {
        id: list
        spacing: 2
        Repeater {
            model: root.rows
            Rectangle {
                id: row
                required property var modelData
                readonly property bool can: !modelData.line && !modelData.off
                readonly property color ink: modelData.danger ? Theme.red : modelData.on ? Theme.primaryContainerText : Theme.textColor
                function pick() { if (can) { root.close(); root.picked(modelData.value) } }
                width: root.availableWidth
                height: modelData.line ? 9 : 42
                opacity: modelData.off ? 0.4 : 1
                radius: modelData.on ? 21 : Theme.radiusMd
                color: modelData.on ? Theme.primaryContainer : can && (over.containsMouse || activeFocus) ? Theme.alpha(Theme.textColor, Theme.hoverOpacity) : "transparent"
                activeFocusOnTab: can
                Keys.onReturnPressed: pick()
                Keys.onSpacePressed: pick()
                Accessible.role: Accessible.MenuItem
                Accessible.name: modelData.text || ""
                Rectangle { visible: !!row.modelData.line; anchors.verticalCenter: parent.verticalCenter; x: 12; width: parent.width - 24; height: 1; color: Theme.outlineVariant }
                Text { id: pic; visible: !!row.modelData.icon; x: 14; anchors.verticalCenter: parent.verticalCenter; text: row.modelData.icon || ""; font.family: Theme.iconFont; font.pixelSize: 18; color: row.modelData.danger ? Theme.red : row.modelData.on ? row.ink : Theme.textVariant }
                Label { anchors { left: parent.left; leftMargin: pic.visible ? 46 : 16; right: tick.left; rightMargin: 8; verticalCenter: parent.verticalCenter } text: row.modelData.text || ""; elide: Text.ElideRight; font.pixelSize: 14; font.weight: row.modelData.on ? Font.Medium : Font.Normal; color: row.ink }
                Text { id: tick; anchors { right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter } text: row.modelData.on ? Icons.check : ""; font.family: Theme.iconFont; font.pixelSize: 17; color: row.ink }
                MouseArea { id: over; anchors.fill: parent; enabled: row.can; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: row.pick() }
            }
        }
    }
}
