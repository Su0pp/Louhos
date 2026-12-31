import QtQuick
import QtQuick.Controls
import Louhos

Item {
    id: root
    signal opened(int row)
    property string instanceId
    property string seen // reading pictures takes long, so only once they're looked at
    function look() { if (visible) seen = instanceId }
    onVisibleChanged: look()
    onInstanceIdChanged: look()
    readonly property var shots: Core.shots
    GridView {
        id: grid
        anchors.fill: parent
        anchors.margins: -5
        clip: true
        interactive: false
        boundsBehavior: Flickable.StopAtBounds
        bottomMargin: 24
        readonly property int columns: Math.max(2, Math.floor(width / 250))
        cellWidth: Math.floor(width / columns)
        cellHeight: Math.round((cellWidth - 10) * 9 / 16) + 10
        model: root.seen !== "" && root.seen === root.instanceId ? root.shots : null
        ScrollBar.vertical: ScrollBarM3 {}
        WheelScroller { flick: grid }
        delegate: Item {
            id: cell
            required property int index
            required property string path
            required property string date
            width: grid.cellWidth
            height: grid.cellHeight
            activeFocusOnTab: true
            Keys.onReturnPressed: root.opened(index)
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Screenshot, %1").arg(date)
            Rectangle { anchors.fill: parent; anchors.margins: 5; radius: Theme.radiusLg; color: Theme.surfaceContainerLow; border.width: cell.activeFocus ? 2 : 0; border.color: Theme.primary }
            RoundedImage {
                anchors.fill: parent
                anchors.margins: cell.activeFocus ? 8 : 5
                path: cell.path
                roundness: 11
                scale: area.pressed ? 0.97 : 1
                Behavior on scale { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial } }
            }
            Rectangle {
                visible: area.containsMouse
                anchors { left: parent.left; bottom: parent.bottom; margins: 13 }
                width: when.width + 20; height: 26; radius: 13
                color: Theme.alpha(Theme.bgDark, 0.8)
                Label { id: when; anchors.centerIn: parent; text: cell.date; font.pixelSize: Theme.textSm }
            }
            MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.opened(cell.index) }
        }
    }
    Rectangle {
        visible: root.shots.count === 0
        anchors.fill: parent
        radius: Theme.radiusLgx
        color: Theme.surfaceContainerLow
        Label { anchors.centerIn: parent; text: qsTr("No screenshots yet. F2 in Minecraft takes one."); color: Theme.textVariant }
    }
}
