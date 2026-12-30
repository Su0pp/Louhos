import QtQuick
import Louhos

// How Minecraft's window opens. mode: auto, windowed, fullscreen, or "" for what Settings says.
Column {
    id: root
    property string mode
    property int w
    property int h
    property bool inherits: false // offers ""
    signal saved(var values) // { mode, width, height }
    spacing: 8
    readonly property var sizes: [[1280, 720], [1600, 900], [1920, 1080], [2560, 1440]]
        .filter(s => s[0] <= Screen.width * Screen.devicePixelRatio && s[1] <= Screen.height * Screen.devicePixelRatio || s[0] === 1280)

    Segmented {
        anchors.right: parent.right
        options: (root.inherits ? [{ value: "", text: qsTr("As in Settings") }] : []).concat([{ value: "auto", text: qsTr("Minecraft decides") }, { value: "windowed", text: qsTr("Windowed") }, { value: "fullscreen", text: qsTr("Fullscreen") }])
        value: root.mode
        onPicked: v => root.saved({ mode: v, width: v === "windowed" && !root.w ? 1280 : root.w, height: v === "windowed" && !root.h ? 720 : root.h })
    }
    Row {
        visible: root.mode === "windowed"
        anchors.right: parent.right
        spacing: 8
        Segmented {
            anchors.verticalCenter: parent.verticalCenter
            options: root.sizes.map(s => ({ value: s.join("x"), text: s.join(" × ") }))
            value: root.w + "x" + root.h
            onPicked: v => { const s = v.split("x").map(Number); root.saved({ mode: root.mode, width: s[0], height: s[1] }) }
        }
        component Size: SettingField {
            width: 76
            leftPadding: 8; rightPadding: 8
            horizontalAlignment: TextInput.AlignHCenter
            validator: IntValidator { bottom: 1; top: 16384 }
        }
        Size { value: root.w > 0 ? root.w : ""; placeholderText: qsTr("Width"); onSaved: t => root.saved({ mode: root.mode, width: Number(t) || 0, height: root.h }) }
        Size { value: root.h > 0 ? root.h : ""; placeholderText: qsTr("Height"); onSaved: t => root.saved({ mode: root.mode, width: root.w, height: Number(t) || 0 }) }
    }
}
