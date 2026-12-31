import QtQuick
import QtQuick.Controls
import Louhos

// How much was played, and what Minecraft counted.
Item {
    id: root
    signal opened(string id)
    readonly property var stats: Core.stats
    readonly property var played: stats.played
    readonly property var counted: stats.counted
    readonly property bool narrow: width < 860
    property string worldName
    onVisibleChanged: if (visible) stats.look()

    Label { id: heading; x: 28; y: 26; text: qsTr("Stats"); font.pixelSize: 28; font.weight: Font.Medium }
    Segmented {
        anchors { right: parent.right; rightMargin: 28; verticalCenter: heading.verticalCenter }
        options: [{ value: "week", text: qsTr("7 days") }, { value: "month", text: qsTr("30 days") }, { value: "year", text: qsTr("12 months") }, { value: "all", text: qsTr("All time") }]
        value: root.stats.range
        onPicked: v => root.stats.range = v
    }

    component Tile_: Rectangle {
        property string value
        property string text
        property string note
        height: 92
        radius: Theme.radiusLgx
        color: Theme.surfaceContainerLow
        Column {
            anchors { left: parent.left; right: parent.right; margins: 18; verticalCenter: parent.verticalCenter }
            spacing: 3
            Label { width: parent.width; elide: Text.ElideRight; text: parent.parent.value; font.pixelSize: 22; font.weight: Font.Medium }
            Label { width: parent.width; elide: Text.ElideRight; text: parent.parent.text; font.pixelSize: Theme.textSm; color: Theme.textVariant }
        }
    }
    // Names with an amount, and how it compares to the most
    component Ranking: Rectangle {
        id: ranking
        property string title
        property var rows: [] // [{ name, amount, shown, id }]
        property string empty
        readonly property real most: rows.length ? Math.max(1, rows[0].amount) : 1
        height: 56 + (rows.length ? rows.length * 40 : 40) + 8
        radius: Theme.radiusLgx
        color: Theme.surfaceContainerLow
        Label { x: 20; y: 18; text: ranking.title; font.pixelSize: Theme.textLg; font.weight: Font.Medium }
        Label { visible: ranking.rows.length === 0; x: 20; y: 56; text: ranking.empty; color: Theme.textVariant }
        Column {
            y: 52
            x: 8
            width: parent.width - 16
            Repeater {
                model: ranking.rows
                Rectangle {
                    id: line
                    required property var modelData
                    width: parent.width
                    height: 40
                    radius: Theme.radiusMd
                    color: area.containsMouse ? Theme.surfaceContainerHigh : "transparent"
                    Label { id: name; x: 12; y: 6; width: parent.width - amount.width - 36; elide: Text.ElideRight; text: line.modelData.name; color: line.modelData.gone ? Theme.textVariant : Theme.textColor }
                    Label { id: amount; anchors { right: parent.right; rightMargin: 12 } y: 6; text: line.modelData.shown; color: Theme.textVariant }
                    Rectangle { x: 12; y: 29; width: parent.width - 24; height: 4; radius: 2; color: Theme.surfaceContainerHighest
                        Rectangle { height: 4; radius: 2; width: Math.max(4, parent.width * line.modelData.amount / ranking.most); color: Theme.primary } }
                    MouseArea { id: area; anchors.fill: parent; enabled: !!line.modelData.id; hoverEnabled: enabled; cursorShape: Qt.PointingHandCursor; onClicked: root.opened(line.modelData.id) }
                }
            }
        }
    }

    Flickable {
        id: flick
        anchors { left: parent.left; right: parent.right; top: heading.bottom; bottom: parent.bottom; margins: 28; topMargin: 20; bottomMargin: 0 }
        contentHeight: body.height + 28
        clip: true
        interactive: false
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBarM3 {}
        WheelScroller { flick: flick; chain: true }
        Column {
            id: body
            width: parent.width
            spacing: 10

            Row {
                id: tiles
                width: parent.width
                spacing: 10
                readonly property real each: (width - 30) / 4
                Tile_ { width: tiles.each; value: root.played.total ? Format.duration(root.played.total) : "0 h"; text: qsTr("Played") }
                Tile_ { width: tiles.each; value: root.played.days; text: root.played.days === 1 ? qsTr("Day played") : qsTr("Days played") }
                Tile_ { width: tiles.each; value: root.played.longest ? Format.duration(root.played.longest) : "0 h"; text: root.played.longestDay ? qsTr("Most, %1").arg(root.played.longestDay) : qsTr("Longest day") }
                Tile_ { width: tiles.each; value: root.played.streak; text: qsTr("Days in a row") }
            }

            Rectangle {
                id: chart
                readonly property var bars: root.played.bars
                readonly property real most: Math.max(60, ...bars.map(b => b.seconds))
                property int over: -1
                width: parent.width
                height: 230
                radius: Theme.radiusLgx
                color: Theme.surfaceContainerLow
                Label { x: 20; y: 16; text: chart.over >= 0 && chart.over < chart.bars.length ? chart.bars[chart.over].tip : root.stats.reading ? qsTr("Reading older logs") : ["week", "month"].includes(root.stats.range) ? qsTr("By day") : qsTr("By month"); font.pixelSize: Theme.textLg; font.weight: Font.Medium }
                Label { anchors { right: parent.right; rightMargin: 20 } y: 18; color: Theme.textVariant
                        text: chart.over >= 0 && chart.over < chart.bars.length ? (chart.bars[chart.over].seconds ? Format.duration(chart.bars[chart.over].seconds) : qsTr("Not played")) : root.played.total ? qsTr("%1 at most").arg(Format.duration(chart.most)) : "" }
                Label { visible: !root.played.bars.some(b => b.seconds > 0) && !root.stats.reading; anchors.centerIn: parent; text: qsTr("Nothing played in this time"); color: Theme.textVariant }
                Row {
                    id: columns
                    anchors { left: parent.left; right: parent.right; top: parent.top; bottom: parent.bottom; leftMargin: 20; rightMargin: 20; topMargin: 50; bottomMargin: 14 }
                    readonly property real each: width / Math.max(1, chart.bars.length)
                    Repeater {
                        model: chart.bars
                        Item {
                            id: bar
                            required property var modelData
                            required property int index
                            width: columns.each
                            height: columns.height
                            Rectangle {
                                anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 24 }
                                width: Math.min(44, Math.max(3, parent.width - (chart.bars.length > 20 ? 5 : 12)))
                                height: bar.modelData.seconds > 0 ? Math.max(4, (parent.height - 24) * bar.modelData.seconds / chart.most) : 2
                                radius: Math.min(width / 2, height / 2, 8)
                                color: bar.modelData.seconds <= 0 ? Theme.surfaceContainerHighest : chart.over === bar.index ? Theme.primaryContainerText : Theme.primary
                                Behavior on height { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.OutCubic } }
                            }
                            // With many of them, only some have room for their name
                            Label {
                                visible: chart.bars.length <= 12 || (chart.bars.length - 1 - bar.index) % (chart.bars.length > 24 ? 3 : 2) === 0
                                anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom }
                                text: bar.modelData.label; font.pixelSize: Theme.textSm; color: chart.over === bar.index ? Theme.textColor : Theme.textVariant
                            }
                            MouseArea { anchors.fill: parent; hoverEnabled: true; onEntered: chart.over = bar.index; onExited: if (chart.over === bar.index) chart.over = -1 }
                        }
                    }
                }
            }
            Label {
                visible: root.stats.range === "all" && root.played.undated > 60
                width: parent.width; leftPadding: 20; rightPadding: 20; wrapMode: Text.Wrap; font.pixelSize: Theme.textSm; color: Theme.textVariant
                text: qsTr("%1 of it is from before Louhos kept count by day, so it's only in the totals.").arg(Format.duration(root.played.undated))
            }
            Row {
                width: parent.width
                spacing: 10
                Ranking { width: (parent.width - 10) / 2; title: qsTr("Instances"); empty: qsTr("None played"); rows: root.played.instances.slice(0, 8).map(i => ({ name: i.name, amount: i.seconds, shown: Format.duration(i.seconds), id: i.id, gone: !i.id })) }
                Ranking { width: (parent.width - 10) / 2; title: qsTr("Versions"); empty: qsTr("None played"); rows: root.played.versions.slice(0, 8).map(i => ({ name: i.name, amount: i.seconds, shown: Format.duration(i.seconds) })) }
            }

            Item {
                width: parent.width
                height: 60
                Label { y: 22; text: qsTr("In your worlds"); font.pixelSize: 20; font.weight: Font.Medium }
                Row {
                    anchors.right: parent.right
                    y: 14
                    spacing: 6
                    M3Button {
                        style: "tonal"; icon: Icons.cube
                        text: { const n = root.stats.instance ? Core.instances.get(root.stats.instance).name || "" : qsTr("All instances"); return n.length > 26 ? n.slice(0, 25) + "…" : n }
                        onClicked: { which.rows = [{ value: "", text: qsTr("All instances") }].concat(Core.instances.list().map(id => { const g = Core.instances.get(id); return { value: id, text: g.name, detail: Format.versionLine(g.version, g.loader, "") } })); which.chosen = [root.stats.instance]; which.open() }
                    }
                    M3Button {
                        visible: root.stats.instance !== ""
                        style: "tonal"; icon: Icons.world
                        text: root.stats.world ? (root.worldName.length > 22 ? root.worldName.slice(0, 21) + "…" : root.worldName) : qsTr("All worlds")
                        onClicked: { whichWorld.rows = [{ value: "", text: qsTr("All worlds") }].concat(root.stats.worldsOf(root.stats.instance)); whichWorld.chosen = [root.stats.world]; whichWorld.open() }
                    }
                }
            }
            Rectangle {
                visible: !root.counted.worlds
                width: parent.width; height: 90; radius: Theme.radiusLgx; color: Theme.surfaceContainerLow
                Label { anchors.centerIn: parent; text: root.stats.counting ? qsTr("Adding it up") : qsTr("No world here has statistics yet."); color: Theme.textVariant }
            }
            Grid {
                id: numbers
                visible: !!root.counted.worlds
                width: parent.width
                columns: 4
                spacing: 10
                readonly property real each: (width - 30) / 4
                readonly property var c: root.counted
                Tile_ { width: numbers.each; value: Format.duration(numbers.c.time || 0); text: numbers.c.worlds === 1 ? qsTr("In 1 world") : qsTr("In %1 worlds").arg(numbers.c.worlds) }
                Tile_ { width: numbers.each; value: Format.distance(numbers.c.distance || 0); text: qsTr("Travelled") }
                Tile_ { width: numbers.each; value: Format.count(numbers.c.mined || 0); text: qsTr("Blocks mined") }
                Tile_ { width: numbers.each; value: Format.count(numbers.c.crafted || 0); text: qsTr("Things crafted") }
                Tile_ { width: numbers.each; value: Format.count(numbers.c.mobs || 0); text: qsTr("Mobs killed") }
                Tile_ { width: numbers.each; value: Format.count(numbers.c.deaths || 0); text: qsTr("Deaths") }
                Tile_ { width: numbers.each; value: Format.count(numbers.c.jumps || 0); text: qsTr("Jumps") }
                Tile_ { width: numbers.each; value: numbers.c.deaths ? Format.duration(numbers.c.time / numbers.c.deaths) : qsTr("No deaths"); text: qsTr("Between deaths") }
            }
            Grid {
                id: tops
                visible: !!root.counted.worlds
                width: parent.width
                columns: root.narrow ? 2 : 3
                spacing: 10
                Repeater {
                    model: [["mined", qsTr("Most mined")], ["crafted", qsTr("Most crafted")], ["used", qsTr("Most used")], ["killed", qsTr("Most killed")], ["killed_by", qsTr("Killed by")], ["moved", qsTr("Ways of travel")]]
                    Ranking {
                        required property var modelData
                        width: (tops.width - (tops.columns - 1) * 10) / tops.columns
                        title: modelData[1]
                        empty: qsTr("Nothing")
                        rows: (root.counted.lists ? root.counted.lists[modelData[0]] : []).map(r => ({ name: r.name, amount: r.count, shown: modelData[0] === "moved" ? Format.distance(r.count) : Format.count(r.count) }))
                    }
                }
            }
        }
    }
    PickDialog { id: which; title: qsTr("Whose worlds"); onPicked: v => root.stats.count(v) }
    PickDialog { id: whichWorld; title: qsTr("Which world"); onPicked: v => { root.worldName = (rows.find(r => r.value === v) || {}).text || ""; root.stats.count(root.stats.instance, v) } }
}
