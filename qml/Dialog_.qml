import QtQuick
import QtQuick.Controls
import Louhos

Popup {
    id: root
    property string title
    parent: Overlay.overlay
    anchors.centerIn: parent
    modal: true
    focus: true // so Escape reaches it
    padding: 24
    topPadding: 24 + (title ? 44 : 0)
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    Overlay.modal: Rectangle { color: Theme.alpha(Theme.bgDark, 0.6) }
    background: Rectangle {
        radius: Theme.radiusXl
        color: Theme.surfaceContainer
        Label { x: 24; y: 22; width: parent.width - 48; elide: Text.ElideRight; text: root.title; font.pixelSize: Theme.textTitle; font.weight: Font.Medium }
    }
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.durEffects }
        NumberAnimation { property: "scale"; from: 0.92; to: 1; duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: 120 } }
}
