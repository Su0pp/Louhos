import QtQuick
import Louhos

// Puts a log on mclo.gs, after asking.
Dialog_ {
    id: root
    property var log
    readonly property var now: Core.sharedLog
    title: now.url ? qsTr("Your link") : qsTr("Share the log?")
    function start(l) { log = l; if (!now.busy) Core.forgetSharedLog(); open() }
    contentItem: Column {
        spacing: 18
        Label {
            width: 440; wrapMode: Text.Wrap; lineHeight: 1.2
            color: root.now.error ? Theme.red : Theme.textVariant
            text: root.now.error ? root.now.error : root.now.url ? qsTr("Paste it wherever you're asking for help.")
                : qsTr("The log goes to mclo.gs, a site for Minecraft logs. Anyone with the link can read it. IP addresses and your user name in folders are taken out, but your player name, mods and chat stay in.")
        }
        Field { id: link; visible: !!root.now.url; width: 440; readOnly: true; mono: true; text: root.now.url || "" }
        Row {
            anchors.right: parent.right
            spacing: 8
            M3Button { style: "text"; text: root.now.url ? qsTr("Close") : qsTr("Cancel"); onClicked: root.close() }
            M3Button { visible: !!root.now.url; style: "tonal"; icon: Icons.web; text: qsTr("Open"); onClicked: Core.openUrl(root.now.url) }
            M3Button { visible: !!root.now.url; icon: Icons.copy; text: copied.running ? qsTr("Copied") : qsTr("Copy"); onClicked: { link.selectAll(); link.copy(); copied.restart() } Timer { id: copied; interval: 1500 } }
            M3Button { visible: !root.now.url; enabled: !root.now.busy; text: root.now.busy ? qsTr("Sharing") : root.now.error ? qsTr("Try again") : qsTr("Share"); onClicked: Core.shareLog(root.log) }
        }
    }
}
