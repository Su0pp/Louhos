import QtQuick
import Louhos

// What to look for on Modrinth besides the words.
Column {
    id: root
    readonly property var store: Core.modrinth
    readonly property var chosen: store.filters
    property bool versions: false // can be picked here; an instance has its own
    spacing: 20

    component Chip: Rectangle {
        id: chip
        property string text
        property bool on: false
        signal clicked
        width: Math.min(words.implicitWidth + (on ? 44 : 26), root.width)
        height: 34
        radius: on ? 17 : area.pressed ? 4 : Theme.radiusSm
        color: on ? Theme.primaryContainer : area.containsMouse ? Theme.surfaceContainerHighest : Theme.surfaceContainerHigh
        border.width: activeFocus ? 2 : 0
        border.color: Theme.primary
        activeFocusOnTab: true
        Keys.onReturnPressed: clicked()
        Keys.onSpacePressed: clicked()
        Accessible.role: Accessible.CheckBox
        Accessible.name: text
        Accessible.checked: on
        Behavior on radius { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial } }
        Behavior on color { ColorAnimation { duration: Theme.durEffects } }
        Text { visible: chip.on; x: 11; anchors.verticalCenter: parent.verticalCenter; text: Icons.check; font.family: Theme.iconFont; font.pixelSize: 15; color: Theme.primaryContainerText }
        Label { id: words; x: chip.on ? 31 : 13; width: parent.width - x - 10; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideRight; text: chip.text; font.weight: chip.on ? Font.Medium : Font.Normal; color: chip.on ? Theme.primaryContainerText : Theme.textVariant }
        MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: chip.clicked() }
    }
    component Group: Column {
        property string title
        default property alias inside: flow.data
        width: root.width
        spacing: 10
        Label { text: parent.title; font.pixelSize: 14; font.weight: Font.Medium }
        Flow { id: flow; width: parent.width; spacing: 6 }
    }

    Group {
        title: qsTr("Order")
        Repeater {
            model: [{ value: "", text: qsTr("Best match") }, { value: "downloads", text: qsTr("Downloads") }, { value: "follows", text: qsTr("Followers") }, { value: "newest", text: qsTr("Newest") }, { value: "updated", text: qsTr("Updated") }]
            Chip { required property var modelData; text: modelData.text; on: (root.chosen.sort || "") === modelData.value; onClicked: root.store.setFilter("sort", modelData.value) }
        }
    }
    Group {
        visible: root.versions
        title: qsTr("Minecraft version")
        Repeater {
            // The newest few, and the one picked from the whole list
            model: { Core.versions.latestRelease; if (!root.versions || !root.visible) return []; const l = Core.versions.releases().slice(0, 5), v = root.chosen.version; return v && !l.includes(v) ? [v].concat(l) : l }
            Chip { required property string modelData; text: modelData; on: root.chosen.version === modelData; onClicked: root.store.setFilter("version", on ? "" : modelData) }
        }
        Chip { text: qsTr("Others"); onClicked: { which.rows = Core.versions.releases().map(v => ({ value: v, text: v })); which.chosen = [root.chosen.version || ""]; which.open() } }
    }
    Repeater {
        model: root.store.groups
        Group {
            id: group
            required property var modelData
            title: modelData.title
            Repeater {
                model: group.modelData.options
                Chip {
                    required property var modelData
                    readonly property string key: group.modelData.key
                    text: modelData.text
                    on: key === "categories" ? (root.chosen.categories || []).includes(modelData.value) : root.chosen[key] === modelData.value
                    onClicked: key === "categories" ? root.store.toggleCategory(modelData.value) : root.store.setFilter(key, on ? "" : modelData.value)
                }
            }
        }
    }
    PickDialog { id: which; title: qsTr("Minecraft version"); onPicked: v => root.store.setFilter("version", v) }
}
