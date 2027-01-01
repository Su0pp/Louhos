import QtQuick
import QtQuick.Controls
import Louhos

Item {
    id: root
    signal opened(string id)
    signal newWanted
    signal signInWanted
    signal copyWanted(string id)
    signal exportWanted(string id)
    signal groupWanted(string id)
    signal deleteWanted(string id)

    Label {
        id: heading
        x: 28; y: 26
        text: qsTr("Library")
        font.pixelSize: 28
        font.weight: Font.Medium
    }

    AccountMenu {
        visible: !hint.visible
        anchors { right: parent.right; rightMargin: 28; verticalCenter: heading.verticalCenter }
        z: 1
        onManage: root.signInWanted()
        onAdd: { root.signInWanted(); Core.accounts.signIn() }
    }

    // Shown until somebody signs in
    Rectangle {
        id: hint
        visible: Core.accounts.count === 0 && Core.instances.count > 0
        anchors { left: parent.left; right: parent.right; top: heading.bottom; margins: 28; topMargin: 18 }
        height: visible ? 60 : 0
        radius: Theme.radiusLgx
        color: Theme.surfaceContainerLow
        Text { x: 20; anchors.verticalCenter: parent.verticalCenter; text: Icons.account; font.family: Theme.iconFont; font.pixelSize: 20; color: Theme.secondary }
        Label {
            anchors { left: parent.left; leftMargin: 54; right: signIn.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
            wrapMode: Text.Wrap
            text: qsTr("Nobody is signed in, so Minecraft starts in its demo mode.")
            color: Theme.textVariant
        }
        M3Button { id: signIn; anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter } style: "tonal"; text: qsTr("Sign in"); onClicked: root.signInWanted() }
    }

    // ---- Which instances, in which order, under which heading
    property string sort: Core.remembered("sort", "played")
    property var folded: String(Core.remembered("folded", "")).split("\n").filter(x => x)
    property var sections: []
    readonly property bool grouped: sections.some(s => s.name !== "")
    readonly property var groups: { sections; return allGroups() }
    function all() { const l = []; for (const id of Core.instances.list()) l.push(Core.instances.get(id)); return l }
    function allGroups() { return [...new Set(all().map(g => g.group).filter(g => g))].sort((a, b) => a.localeCompare(b)) }
    function arrange() {
        const time = d => d && !isNaN(d.getTime()) ? d.getTime() : 0
        const by = { played: (a, b) => Math.max(time(b.lastPlayed), time(b.created)) - Math.max(time(a.lastPlayed), time(a.created)), made: (a, b) => time(b.created) - time(a.created),
                     most: (a, b) => b.playSeconds - a.playSeconds, name: (a, b) => a.name.localeCompare(b.name) }
        const words = search.text.toLowerCase().split(" ").filter(w => w)
        const some = all().filter(g => { const t = (g.name + " " + g.version + " " + (g.loader ? Core.loaders.title(g.loader) : "") + " " + g.group).toLowerCase(); return words.every(w => t.includes(w)) })
        some.sort(by[sort] || by.played)
        const names = [...new Set(some.map(g => g.group))].sort((a, b) => a === "" ? 1 : b === "" ? -1 : a.localeCompare(b))
        const now = names.map(n => ({ name: n, ids: some.filter(g => g.group === n).map(g => g.instanceId) }))
        if (JSON.stringify(now) !== JSON.stringify(sections)) sections = now
    }
    function fold(name) { folded = folded.includes(name) ? folded.filter(f => f !== name) : folded.concat([name]); Core.remember("folded", folded.join("\n")) }
    onSortChanged: { Core.remember("sort", sort); arrange() }
    Component.onCompleted: arrange()
    Connections { target: Core.instances; function onCountChanged() { root.arrange() } function onInstanceChanged() { root.arrange() } }
    Shortcut { sequence: "Ctrl+F"; enabled: root.visible && search.visible; onActivated: search.forceActiveFocus() }

    Row {
        visible: Core.instances.count > 1
        anchors { left: heading.right; leftMargin: 26; verticalCenter: heading.verticalCenter }
        spacing: 6
        Field {
            id: search
            width: Math.max(150, Math.min(300, root.width - 560))
            icon: Icons.search
            placeholderText: qsTr("Search")
            Accessible.name: qsTr("Search the library")
            onTextChanged: root.arrange()
            Keys.onEscapePressed: e => { if (text) text = ""; else { focus = false; e.accepted = false } }
        }
        IconButton { id: order; anchors.verticalCenter: parent.verticalCenter; icon: Icons.sort; tip: qsTr("Sort"); onClicked: sortMenu.at(order, 0, order.height + 6) }
    }
    PopMenu {
        id: sortMenu
        rows: [{ value: "played", text: qsTr("Last played") }, { value: "most", text: qsTr("Most played") }, { value: "name", text: qsTr("Name") }, { value: "made", text: qsTr("Newest") }].map(r => { r.on = r.value === root.sort; return r })
        onPicked: v => root.sort = v
    }
    PopMenu {
        id: menu
        property string instanceId
        property var game: ({})
        width: 230
        rows: { const idle = game.state_ === "idle"; return [{ text: qsTr("Play"), icon: Icons.play, value: "play", off: !idle }, { text: qsTr("Open its folder"), icon: Icons.folder, value: "folder" },
               { text: qsTr("Make a copy"), icon: Icons.copy, value: "copy", off: !idle || !!game.hunting }, { text: qsTr("Export as a modpack"), icon: Icons.export_, value: "export", off: !!game.hunting }, { text: game.group ? qsTr("Change the group") : qsTr("Put in a group"), icon: Icons.tag, value: "group" }, { line: true },
               { text: qsTr("Move to Trash"), icon: Icons.trash, value: "trash", danger: true, off: !idle }] }
        onPicked: v => {
            if (v === "play") Core.play(instanceId)
            else if (v === "folder") Core.instances.openFolder(instanceId)
            else if (v === "copy") root.copyWanted(instanceId)
            else if (v === "export") root.exportWanted(instanceId)
            else if (v === "group") root.groupWanted(instanceId)
            else root.deleteWanted(instanceId)
        }
    }

    Flickable {
        id: grid
        anchors { left: parent.left; right: parent.right; top: hint.visible ? hint.bottom : heading.bottom; bottom: parent.bottom; leftMargin: 22; rightMargin: 14; topMargin: 14 }
        clip: true
        contentHeight: stack.height + 20
        readonly property int columns: Math.max(1, Math.floor((width - 8) / (width > 1400 ? 350 : 300)))
        readonly property int cell: Math.floor((width - 8) / columns)
        boundsBehavior: Flickable.StopAtBounds
        interactive: false
        ScrollBar.vertical: ScrollBarM3 {}
        WheelScroller { flick: grid }
        Column {
            id: stack
            width: parent.width
            Repeater {
                model: root.sections
                Column {
                    id: section
                    required property var modelData
                    readonly property bool shut: root.grouped && root.folded.includes(modelData.name || "-") && !search.text
                    width: stack.width
                    Rectangle {
                        id: title
                        visible: root.grouped
                        x: 6
                        width: bar.width + 26
                        height: 40
                        radius: 20
                        color: over.containsMouse ? Theme.alpha(Theme.textColor, Theme.hoverOpacity) : "transparent"
                        border.width: activeFocus ? 2 : 0
                        border.color: Theme.primary
                        activeFocusOnTab: visible
                        Keys.onReturnPressed: root.fold(section.modelData.name || "-")
                        Keys.onSpacePressed: root.fold(section.modelData.name || "-")
                        Accessible.role: Accessible.Button
                        Accessible.name: section.modelData.name || qsTr("Without a group")
                        Row {
                            id: bar
                            x: 10
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 8
                            Text { anchors.verticalCenter: parent.verticalCenter; text: Icons.chevronDown; rotation: section.shut ? -90 : 0; font.family: Theme.iconFont; font.pixelSize: 20; color: Theme.textVariant
                                   Behavior on rotation { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial } } }
                            Label { anchors.verticalCenter: parent.verticalCenter; text: section.modelData.name || qsTr("Without a group"); font.pixelSize: 15; font.weight: Font.Medium }
                            Label { anchors.verticalCenter: parent.verticalCenter; text: section.modelData.ids.length; color: Theme.dark5 }
                        }
                        MouseArea { id: over; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.fold(section.modelData.name || "-") }
                    }
                    Grid {
                        visible: !section.shut
                        columns: grid.columns
                        bottomPadding: root.grouped ? 12 : 0
                        Repeater {
                            model: section.shut ? [] : section.modelData.ids
                            InstanceCard {
                                required property string modelData
                                instanceId: modelData
                                width: grid.cell
                                onOpened: root.opened(instanceId)
                                onMenuWanted: (item, x, y) => { menu.instanceId = instanceId; menu.game = game; menu.at(item, x, y) }
                            }
                        }
                    }
                }
            }
        }
    }
    Label { visible: Core.instances.count > 0 && root.sections.length === 0; anchors.centerIn: grid; text: qsTr("Nothing fits %1").arg(search.text); color: Theme.textVariant }

    Column {
        visible: Core.instances.count === 0
        anchors.centerIn: parent
        spacing: 16
        Tile { anchors.horizontalCenter: parent.horizontalCenter; width: 120; height: 120; art: 0; colour: "blue" }
        Label { anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("Nothing here yet"); font.pixelSize: Theme.textTitle; font.weight: Font.Medium }
        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 380
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            lineHeight: 1.2
            color: Theme.textVariant
            text: qsTr("An instance is its own copy of Minecraft, with its own version, worlds and settings.")
        }
        M3Button { anchors.horizontalCenter: parent.horizontalCenter; icon: Icons.plus; text: qsTr("New instance"); onClicked: root.newWanted() }
    }
}
