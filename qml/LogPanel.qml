import QtQuick
import QtQuick.Controls
import Louhos

// What the game prints, or printed last time.
Item {
    id: root
    property string instanceId
    property string file // an older one, or empty for what's printed now
    property string fileName
    signal shareWanted(var log)
    readonly property var log: !instanceId ? null : file ? Core.openLog(instanceId, file) : Core.log(instanceId)
    readonly property bool filtered: view.words !== "" || view.level !== "all"
    onInstanceIdChanged: { file = ""; search.text = ""; view.level = "all" }
    onFileChanged: { list.follow = file === ""; if (file) Qt.callLater(list.positionViewAtBeginning); else list.toEnd() }

    LogView { id: view; words: search.text }
    Binding { target: view; property: "log"; value: root.log; when: !!root.log; restoreMode: Binding.RestoreNone }

    Item {
        id: tools
        width: parent.width
        height: 44
        Field { id: search; anchors { left: parent.left; right: levels.left; rightMargin: 12 } icon: Icons.search; placeholderText: qsTr("Search the log"); Keys.onEscapePressed: e => { if (text) text = ""; else e.accepted = false } }
        Segmented {
            id: levels
            anchors { right: buttons.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
            options: [{ value: "all", text: qsTr("All") }, { value: "warn", text: qsTr("Warnings") }, { value: "error", text: qsTr("Errors") }]
            value: view.level
            onPicked: v => view.level = v
        }
        Row {
            id: buttons
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            IconButton { id: older; icon: Icons.clock; iconColor: root.file ? Theme.primary : Theme.textVariant; tip: files.opened ? "" : qsTr("Older logs"); onClicked: { files.found = Core.logFiles(root.instanceId); files.at(older, older.width - files.width, older.height + 4) } }
            IconButton { enabled: !!root.log && root.log.count > 0; icon: Icons.clipboard; tip: qsTr("Copy the log"); onClicked: root.log.copyAll() }
            IconButton { enabled: !!root.log && root.log.count > 0; icon: Icons.share; tip: qsTr("Share with a link"); onClicked: root.shareWanted(root.log) }
        }
    }
    PopMenu {
        id: files
        property var found: []
        parent: Overlay.overlay
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        width: 280
        rows: [{ text: qsTr("Printed now"), value: { file: "" }, on: root.file === "" }].concat(found.length ? [{ line: true }] : [],
              found.map(f => ({ text: qsTr("%1, %2").arg(f.name).arg(Qt.formatDateTime(f.date, "d MMM HH:mm")), value: f, on: root.file === f.file })))
        onPicked: v => { root.fileName = v.file ? qsTr("%1, %2").arg(v.name).arg(Qt.formatDateTime(v.date, "d MMM HH:mm")) : ""; root.file = v.file }
    }
    Rectangle {
        id: which
        visible: root.file !== ""
        anchors { left: parent.left; right: parent.right; top: tools.bottom; topMargin: visible ? 8 : 0 }
        height: visible ? 46 : 0
        radius: Theme.radiusLgx
        color: Theme.surfaceContainerLow
        Label { anchors { left: parent.left; leftMargin: 20; right: now.left; rightMargin: 10; verticalCenter: parent.verticalCenter } elide: Text.ElideRight; text: root.fileName; font.weight: Font.Medium }
        M3Button { id: now; anchors { right: parent.right; rightMargin: 5; verticalCenter: parent.verticalCenter } height: 36; style: "text"; text: qsTr("Back to now"); onClicked: root.file = "" }
    }
    Rectangle {
        anchors { left: parent.left; right: parent.right; top: which.bottom; topMargin: 8; bottom: parent.bottom }
        radius: Theme.radiusLgx
        color: Theme.bgDark
        ListView {
            id: list
            property bool follow: true
            function toEnd() { Qt.callLater(positionViewAtEnd) }
            anchors.fill: parent
            anchors.margins: 14
            clip: true
            interactive: false
            boundsBehavior: Flickable.StopAtBounds
            reuseItems: true
            // Not kept up to date behind another tab
            property int place: -1
            model: null
            function wake() {
                if (!root.visible) { place = follow ? -1 : indexAt(0, contentY + 2); model = null; return }
                model = view
                if (follow) toEnd(); else if (place >= 0) positionViewAtIndex(place, ListView.Beginning)
            }
            Component.onCompleted: wake()
            onCountChanged: if (follow) toEnd()
            onVisibleChanged: wake()
            onContentYChanged: if (logBar.pressed || wheel.pressedOrMoving) follow = atYEnd
            ScrollBar.vertical: ScrollBarM3 { id: logBar }
            WheelScroller {
                id: wheel
                flick: list
                readonly property bool pressedOrMoving: moving.running
                Timer { id: moving; interval: 400 }
                onWheeled: { list.follow = false; moving.restart() }
            }
            delegate: Text {
                required property string line
                required property string level
                width: list.width - 10
                text: line
                textFormat: Text.PlainText
                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                font.family: Theme.monoFont
                font.pixelSize: Theme.textSm
                lineHeight: 1.25
                color: level === "error" ? Theme.red : level === "warn" ? Theme.yellow : Theme.fgDark
            }
        }
        Label {
            visible: view.count === 0
            anchors.centerIn: parent
            color: Theme.dark5
            text: root.log && root.log.count > 0 ? (view.words ? qsTr("Nothing in the log matches") : view.level === "error" ? qsTr("No errors") : qsTr("No warnings or errors")) : qsTr("What Minecraft prints shows up here. Logs from before are behind the clock.")
        }
    }
}
