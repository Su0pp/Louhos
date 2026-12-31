import QtQuick
import Louhos

// In place of the mods while looking for the one that breaks the game.
Rectangle {
    id: root
    property var game: ({})
    readonly property var hunt: Core.hunt
    readonly property bool idle: game.state_ === "idle"
    readonly property var found: hunt.found
    readonly property string names: found.map(f => f.name).join(qsTr(" and "))
    readonly property string now: hunt.reading ? "reading" : hunt.verdict ? hunt.verdict : !idle ? "running" : hunt.played ? "ask" : "ready"
    signal versionsWanted(var mod)
    signal logWanted
    // Mods that can't do without the ones found
    readonly property string along: found.filter(f => f.along.length > 0).map(f => { const l = f.along; return (l.length > 3 ? qsTr("%1 other mods need %2 and go off with it.").arg(l.length) : l.length > 1 ? qsTr("%1 need %2 and go off with it.").arg(l.join(", ")) : qsTr("%1 needs %2 and goes off with it.").arg(l[0])).arg(f.name) }).join(" ")
    radius: Theme.radiusLgx
    color: Theme.surfaceContainerLow

    Column {
        anchors { centerIn: parent; verticalCenterOffset: -28 }
        width: Math.min(520, parent.width - 48)
        spacing: root.height > 330 ? 16 : 10
        Rectangle {
            visible: root.height > 330
            anchors.horizontalCenter: parent.horizontalCenter
            width: 64; height: 64
            radius: root.now === "ask" ? 20 : 32
            color: root.now === "mods" ? Theme.primaryContainer : Theme.secondaryContainer
            Behavior on radius { NumberAnimation { duration: Theme.durFastSpatial } }
            Text { anchors.centerIn: parent; text: root.now === "mods" ? Icons.puzzle : Icons.search; font.family: Theme.iconFont; font.pixelSize: 28; color: root.now === "mods" ? Theme.primaryContainerText : Theme.secondaryContainerText }
        }
        Label {
            width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; font.pixelSize: 22; font.weight: Font.Medium
            text: root.now === "reading" ? qsTr("Reading your mods")
                : root.now === "ready" ? qsTr("Start %1 of about %2").arg(root.hunt.step).arg(root.hunt.step + root.hunt.left - 1)
                : root.now === "running" ? qsTr("Is the problem there?")
                : root.now === "ask" ? qsTr("Was the problem there?")
                : root.now === "none" ? qsTr("It isn't one of the mods")
                : root.now === "gone" ? qsTr("The problem didn't come up")
                : root.now === "unclear" ? qsTr("No clear answer")
                : root.found.length === 1 ? qsTr("It's %1").arg(root.names) : qsTr("%1 don't get along").arg(root.names)
        }
        Label {
            visible: text !== ""
            width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; lineHeight: 1.25; color: Theme.textVariant
            text: root.now === "ready" ? qsTr("%1 of %2 mods are on. Start Minecraft, see if the problem is there, then close it.").arg(root.hunt.on).arg(root.hunt.total)
                : root.now === "running" ? qsTr("Close Minecraft when you know.")
                : root.now === "ask" ? (root.hunt.crashed ? qsTr("Minecraft stopped with an error. If that's the problem you're after, it was there.") : qsTr("%1 of %2 mods were on.").arg(root.hunt.on).arg(root.hunt.total))
                : root.now === "none" ? qsTr("It was there with all of them off too. The log may say more, and Check and repair in the menu checks Minecraft's own files. Your mods are on again.")
                : root.now === "gone" ? qsTr("Not even with all the mods on. If it comes and goes, look again when it's back.")
                : root.now === "unclear" ? qsTr("It seems to take several mods together, among them %1. Your mods are on again.").arg(root.names)
                : root.now === "mods" ? (root.found.length === 1 ? qsTr("The problem was there with this mod, and gone without it. Your mods are on again.") : qsTr("The problem only comes when they're on together, so switching one off is enough. Your mods are on again.")) + (root.along ? " " + root.along : "") : ""
        }
        ProgressLine { visible: root.now === "reading"; anchors.horizontalCenter: parent.horizontalCenter; width: 220 }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 8
            M3Button { visible: root.now === "ready"; icon: Icons.play; text: qsTr("Start Minecraft"); onClicked: Core.play(root.game.instanceId) }
            M3Button { visible: root.now === "ask"; text: qsTr("It was there"); onClicked: root.hunt.answer(true) }
            M3Button { visible: root.now === "ask"; style: "tonal"; text: qsTr("It was gone"); onClicked: root.hunt.answer(false) }
            M3Button { visible: root.now === "ask"; style: "text"; text: qsTr("Start it again"); onClicked: Core.play(root.game.instanceId) }
            M3Button { visible: root.now === "mods" && root.found.length === 1; enabled: root.idle; text: qsTr("Switch it off"); onClicked: root.hunt.stop([root.found[0].file]) }
            M3Button { visible: root.now === "mods" && root.found.length === 1 && root.found[0].project !== ""; enabled: root.idle; style: "tonal"; text: qsTr("Try another version"); onClicked: { const m = root.found[0]; root.hunt.stop(); root.versionsWanted(m) } }
            M3Button { visible: root.now === "none"; style: "tonal"; text: qsTr("Open the log"); onClicked: root.logWanted() }
        }
        // Two or more that don't get along
        Repeater {
            model: root.now === "mods" && root.found.length > 1 ? root.found : []
            M3Button {
                required property var modelData
                anchors.horizontalCenter: parent.horizontalCenter
                enabled: root.idle
                style: "tonal"
                text: qsTr("Switch off %1").arg(modelData.name)
                onClicked: root.hunt.stop([modelData.file])
            }
        }
    }
    Row {
        visible: root.now !== "reading" && root.now !== "running"
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 18 }
        spacing: 8
        M3Button { visible: root.hunt.step > 1; style: "text"; icon: Icons.undo; text: qsTr("Back to the last question"); onClicked: root.hunt.back() }
        M3Button { style: "text"; text: root.hunt.verdict ? qsTr("Keep everything on") : qsTr("Stop looking"); onClicked: root.hunt.stop() }
    }
}
