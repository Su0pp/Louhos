import QtQuick
import QtQuick.Controls
import Louhos

// Minecraft's own multiplayer list, and how those servers are doing right now.
Item {
    id: root
    property var game: ({})
    readonly property var servers: Core.servers
    readonly property bool idle: game.state_ === "idle"
    readonly property string instanceId: game.instanceId || ""
    function look() { if (!visible || !instanceId) return; if (servers.instance === instanceId) servers.look(); else servers.instance = instanceId }
    onVisibleChanged: look()
    onInstanceIdChanged: look()
    onIdleChanged: if (idle) look() // Minecraft may have changed it

    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusLgx
        color: list.count ? "transparent" : Theme.surfaceContainerLow
        ListView {
            id: list
            anchors.fill: parent
            clip: true
            interactive: false
            boundsBehavior: Flickable.StopAtBounds
            spacing: 3
            bottomMargin: 96
            model: root.servers
            ScrollBar.vertical: ScrollBarM3 {}
            WheelScroller { flick: list }
            delegate: Item {
                id: row
                required property int index
                required property string name
                required property string address
                required property string icon
                required property bool asking
                required property bool on
                required property string motd
                required property int online
                required property int max
                required property var names
                required property int ms
                required property string version
                required property string problem
                readonly property bool first: index === 0
                readonly property bool last: index === list.count - 1
                width: list.width
                height: 84
                Rectangle { visible: row.first || row.last; anchors.fill: parent; radius: Theme.radiusLgx; color: Theme.surfaceContainerLow }
                Rectangle { anchors { fill: parent; topMargin: row.first ? 20 : 0; bottomMargin: row.last ? 20 : 0 } radius: Theme.radiusXs; color: Theme.surfaceContainerLow }
                Item {
                    id: pic
                    x: 12; width: 56; height: 56
                    anchors.verticalCenter: parent.verticalCenter
                    Rectangle { visible: face.status !== Image.Ready; anchors.fill: parent; radius: Theme.radiusMd; color: Theme.surfaceContainerHighest
                                Text { anchors.centerIn: parent; text: Icons.server; font.family: Theme.iconFont; font.pixelSize: 26; color: Theme.dark5 } }
                    RoundedImage { id: face; anchors.fill: parent; path: row.icon }
                }
                Column {
                    anchors { left: pic.right; leftMargin: 14; right: state_.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    spacing: 3
                    Label { width: parent.width; text: row.name; font.pixelSize: 14; font.weight: Font.Medium; elide: Text.ElideRight }
                    Label { width: parent.width; font.pixelSize: Theme.textSm; color: Theme.textVariant; elide: Text.ElideRight; maximumLineCount: 1; textFormat: row.on ? Text.StyledText : Text.PlainText
                            text: row.on ? row.motd.replace(/<br>/g, "  ") || row.address : row.problem || (row.asking ? qsTr("Asking") : row.address) }
                    Label { width: parent.width; font.pixelSize: Theme.textSm; color: Theme.dark5; elide: Text.ElideRight
                            text: row.on && row.names.length ? qsTr("Online: %1").arg(row.names.slice(0, 4).join(", ")) + (row.online > Math.min(4, row.names.length) ? qsTr(" and %1 more").arg(row.online - Math.min(4, row.names.length)) : "") : row.on ? row.address : "" }
                }
                Row {
                    id: state_
                    anchors { right: buttons.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                    spacing: 8
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 3
                        Label { anchors.right: parent.right; font.pixelSize: 14; font.weight: Font.Medium; color: row.on ? Theme.green : row.asking ? Theme.dark5 : Theme.red
                                text: row.on ? (row.online < 0 ? qsTr("Online") : row.max < 0 ? row.online : qsTr("%1 of %2").arg(row.online.toLocaleString(Qt.locale("en"), "f", 0)).arg(row.max.toLocaleString(Qt.locale("en"), "f", 0))) : row.asking ? "" : qsTr("Offline") }
                        Row {
                            visible: row.on
                            anchors.right: parent.right
                            Label { width: Math.min(implicitWidth, list.width > 900 ? 240 : 100); elide: Text.ElideRight; font.pixelSize: Theme.textSm; color: Theme.dark5; text: row.version }
                            Label { visible: row.ms >= 0; font.pixelSize: Theme.textSm; color: Theme.dark5; text: (row.version ? "  ·  " : "") + qsTr("%1 ms").arg(row.ms) }
                        }
                    }
                }
                Row {
                    id: buttons
                    anchors { right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
                    IconButton { visible: row.names.length > 0; icon: Icons.people; tip: qsTr("Who's online"); onClicked: { who.title = row.name; who.names = row.names; who.online = row.online; who.open() } }
                    IconButton { enabled: root.idle; icon: Icons.pencil; tip: qsTr("Change"); onClicked: edit.start(row.index, row.name, row.address) }
                    IconButton { enabled: root.idle; icon: Icons.trash; tip: qsTr("Take off the list"); onClicked: { gone.row = row.index; gone.name = row.name; gone.address = row.address; gone.open() } }
                    IconButton { visible: Core.accounts.count > 0 && Format.canJoin(root.game); enabled: root.idle; icon: Icons.play; iconColor: Theme.primary; tip: qsTr("Play here"); onClicked: Core.join(root.instanceId, row.address) }
                }
            }
        }
        Label {
            visible: list.count === 0
            anchors.centerIn: parent
            width: Math.min(400, parent.width - 40)
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            lineHeight: 1.2
            color: Theme.textVariant
            text: root.servers.damaged ? qsTr("Minecraft's list of servers can't be read, so Louhos leaves it alone.") : qsTr("No servers yet. This is the same list as Multiplayer in Minecraft.")
        }
    }
    AddButton { visible: !root.servers.damaged; enabled: root.idle; text: qsTr("Add a server"); onClicked: edit.start(-1, "", "") }

    Dialog_ {
        id: edit
        property int row: -1
        function start(r, n, a) { row = r; name.text = n; address.text = a; open(); (r < 0 ? address : name).forceActiveFocus() }
        function done() { if (!ok.enabled) return; close(); root.servers.save(row, name.text, address.text) }
        title: row < 0 ? qsTr("Add a server") : qsTr("Change the server")
        contentItem: Column {
            spacing: 12
            Field { id: address; width: 400; maximumLength: 260; placeholderText: qsTr("Address, like play.example.net"); onAccepted: edit.done() }
            Field { id: name; width: 400; maximumLength: 80; placeholderText: qsTr("Name, if you like"); onAccepted: edit.done() }
            Row {
                anchors.right: parent.right
                topPadding: 6
                spacing: 8
                M3Button { style: "text"; text: qsTr("Cancel"); onClicked: edit.close() }
                M3Button { id: ok; enabled: address.text.trim() !== "" && root.servers.usable(address.text); text: qsTr("Save"); onClicked: edit.done() }
            }
        }
    }
    Dialog_ {
        id: gone
        property int row
        property string name
        property string address
        title: qsTr("Take it off the list?")
        contentItem: Column {
            spacing: 24
            Label { width: 400; wrapMode: Text.Wrap; lineHeight: 1.2; color: Theme.textVariant; text: qsTr("%1 (%2) also disappears from Multiplayer in Minecraft. You can add it again by its address.").arg(gone.name).arg(gone.address) }
            Row {
                anchors.right: parent.right
                spacing: 8
                M3Button { style: "text"; text: qsTr("Cancel"); onClicked: gone.close() }
                M3Button { style: "danger"; text: qsTr("Take off"); onClicked: { gone.close(); root.servers.remove(gone.row) } }
            }
        }
    }
    Dialog_ {
        id: who
        property var names: []
        property int online
        contentItem: Column {
            spacing: 16
            Flickable {
                id: all
                width: 400
                height: Math.min(contentHeight, 300)
                contentHeight: flow.height
                clip: true
                interactive: false
                ScrollBar.vertical: ScrollBarM3 {}
                WheelScroller { flick: all }
                Flow {
                    id: flow
                    width: parent.width - 10
                    spacing: 6
                    Repeater {
                        model: who.names
                        Rectangle { required property string modelData; width: n.implicitWidth + 24; height: 32; radius: 16; color: Theme.surfaceContainerHighest
                                    Label { id: n; anchors.centerIn: parent; text: parent.modelData; font.pixelSize: Theme.textMd } }
                    }
                }
            }
            Label { visible: who.online > who.names.length; width: 400; wrapMode: Text.Wrap; font.pixelSize: Theme.textSm; color: Theme.textVariant; text: qsTr("The server names only some of the %1 who are there.").arg(who.online) }
            M3Button { anchors.right: parent.right; style: "text"; text: qsTr("Close"); onClicked: who.close() }
        }
    }
}
