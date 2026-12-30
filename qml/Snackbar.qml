import QtQuick
import Louhos

// M3 snackbar with an optional action.
Rectangle {
    id: root
    property bool isError: false
    property string action
    property bool shown: false
    signal triggered

    function show(text, error, actionText) {
        msg.text = text
        isError = error
        action = actionText || ""
        shown = true
        timer.interval = error ? 12000 : 5000
        timer.restart()
    }
    width: Math.min(parent.width - 48, Math.min(620, Math.ceil(measure.advanceWidth) + 44 + buttons.width))
    height: Math.max(52, msg.height + 28)
    radius: Theme.radiusLg
    color: isError ? Theme.errorContainerColor : Theme.surfaceContainerHighest
    opacity: shown ? 1 : 0
    visible: opacity > 0
    transform: Translate { y: root.shown ? 0 : 24; Behavior on y { NumberAnimation { duration: Theme.durSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveSpatial } } }
    Behavior on opacity { NumberAnimation { duration: Theme.durEffects } }
    Timer { id: timer; onTriggered: if (hover.containsMouse) restart(); else root.shown = false }
    MouseArea { id: hover; anchors.fill: parent; hoverEnabled: true }
    TextMetrics { id: measure; font: msg.font; text: msg.text }
    Label {
        id: msg
        x: 18
        width: root.width - 18 - buttons.width - 10
        anchors.verticalCenter: parent.verticalCenter
        wrapMode: Text.Wrap
        lineHeight: 1.15
        maximumLineCount: 5
        elide: Text.ElideRight
    }
    Row {
        id: buttons
        anchors.right: parent.right
        anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        M3Button { visible: root.action; style: "text"; text: root.action; height: 36; onClicked: { root.shown = false; root.triggered() } }
        IconButton { size: 36; iconSize: 16; icon: Icons.close; onClicked: root.shown = false }
    }
}
