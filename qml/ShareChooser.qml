import QtQuick
import Louhos

// Which game settings are in common with other instances: any of the three.
Row {
    id: root
    property string share
    signal saved(string share)
    spacing: 3
    Repeater {
        model: [{ value: "controls", text: qsTr("Controls") }, { value: "video", text: qsTr("Video and sound") }, { value: "servers", text: qsTr("Server list") }]
        Rectangle {
            id: chip
            required property var modelData
            readonly property bool on: root.share.split(",").includes(modelData.value)
            function flip() { const l = root.share.split(",").filter(x => x && x !== modelData.value); if (!on) l.push(modelData.value); root.saved(l.join(",")) }
            width: line.width + 28
            height: 38
            radius: on ? 19 : area.pressed ? 4 : Theme.radiusSm
            color: on ? Theme.secondaryContainer : area.containsMouse ? Theme.surfaceContainerHighest : Theme.surfaceContainerHigh
            border.width: activeFocus ? 2 : 0
            border.color: Theme.primary
            activeFocusOnTab: true
            Keys.onSpacePressed: flip()
            Keys.onReturnPressed: flip()
            Accessible.role: Accessible.CheckBox
            Accessible.name: modelData.text
            Accessible.checked: on
            Behavior on radius { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial } }
            Behavior on color { ColorAnimation { duration: Theme.durEffects } }
            Row {
                id: line
                anchors.centerIn: parent
                spacing: 7
                Text { visible: chip.on; anchors.verticalCenter: parent.verticalCenter; text: Icons.check; font.family: Theme.iconFont; font.pixelSize: 16; color: Theme.secondaryContainerText }
                Label { anchors.verticalCenter: parent.verticalCenter; text: chip.modelData.text; font.weight: Font.Medium; color: chip.on ? Theme.secondaryContainerText : Theme.textVariant }
            }
            MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: chip.flip() }
        }
    }
}
