import QtQuick
import Louhos

// Gigabytes, typed or from a preset. "6", "6.5" and "6144 MB" all work.
Column {
    id: root
    property int amount // MB
    signal saved(int mb)
    spacing: 6

    function parse(t) {
        const m = /^\s*(\d+(?:[.,]\d+)?)\s*(g|m)?/i.exec(t)
        if (!m) return 0
        const n = Number(m[1].replace(",", "."))
        // Nobody means 6144 gigabytes.
        const mb = (m[2] || "").toLowerCase() === "m" || (!m[2] && n >= 256) ? n : n * 1024
        return Math.round(Math.max(512, Math.min(mb, 1048576)))
    }
    function show(mb) { return String(Number((mb / 1024).toFixed(2))) }

    Row {
        spacing: 8
        Segmented {
            anchors.verticalCenter: parent.verticalCenter
            options: [4, 6, 8, 10, 12].filter(g => g * 1024 <= Core.systemMemoryMb || g === 4).map(g => ({ value: g * 1024, text: String(g) }))
            value: root.amount
            onPicked: v => root.saved(v)
        }
        SettingField {
            id: field
            width: 104
            rightPadding: 40
            value: root.show(root.amount)
            Accessible.name: qsTr("Memory in gigabytes")
            onSaved: t => { const mb = root.parse(t); if (mb && mb !== root.amount) root.saved(mb); else text = value }
            Label { anchors { right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter } text: "GB"; color: Theme.textVariant }
        }
    }
    Label {
        visible: root.amount > Core.systemMemoryMb * 0.85
        anchors.right: parent.right
        font.pixelSize: Theme.textSm
        color: Theme.yellow
        text: root.amount > Core.systemMemoryMb ? qsTr("More than this computer has") : qsTr("Leaves little for everything else")
    }
}
