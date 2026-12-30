import QtQuick
import Louhos

// An instance's picture: a glyph on a scalloped M3 Expressive shape, which turns while getting ready.
Item {
    id: root
    property int art: 0
    property string colour: "blue"
    property bool busy: false
    property string picture // shown instead, when there is one
    readonly property bool pictured: photo.status === Image.Ready
    readonly property color accent: Icons.colour(colour)
    implicitWidth: 72
    implicitHeight: 72

    RoundedImage { id: photo; anchors.fill: parent; anchors.margins: root.width * 0.03; path: root.picture }
    Canvas {
        id: shape
        visible: !root.pictured
        anchors.fill: parent
        antialiasing: true
        property color fill: Qt.tint(Theme.surfaceContainerHigh, Theme.alpha(root.accent, 0.26))
        onFillChanged: requestPaint()
        onWidthChanged: requestPaint()
        onPaint: {
            const c = getContext("2d"), r = width / 2, n = 9
            c.reset()
            c.beginPath()
            for (let i = 0; i <= 180; ++i) {
                const a = i / 180 * 2 * Math.PI, d = r * (0.93 + 0.065 * Math.cos(n * a))
                c.lineTo(r + d * Math.sin(a), r - d * Math.cos(a))
            }
            c.closePath()
            c.fillStyle = fill
            c.fill()
        }
        NumberAnimation on rotation {
            running: root.busy && root.visible && !root.pictured
            from: 0; to: 360; duration: 9000; loops: Animation.Infinite
            onRunningChanged: if (!running) settle.restart()
        }
        NumberAnimation {
            id: settle
            target: shape; property: "rotation"; to: Math.round(shape.rotation / 40) * 40
            duration: Theme.durSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveSpatial
        }
    }
    Text {
        visible: !root.pictured
        anchors.centerIn: parent
        text: Icons.art[root.art] || Icons.art[0]
        font.family: Theme.iconFont
        font.pixelSize: root.width * 0.46
        color: root.accent
    }
}
