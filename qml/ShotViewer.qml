import QtQuick
import QtQuick.Controls
import Louhos

// One screenshot over the whole window.
Popup {
    id: root
    property int row: 0
    readonly property var shots: Core.shots
    function start(r) { row = r; open() }
    function step(d) { row = Math.max(0, Math.min(shots.count - 1, row + d)) }
    parent: Overlay.overlay
    width: parent ? parent.width : 0
    height: parent ? parent.height : 0
    modal: true
    focus: true
    padding: 0
    background: Rectangle { color: Theme.alpha(Theme.bgDark, 0.94) }
    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.durEffects } }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: 120 } }
    Connections { target: root.shots; enabled: root.opened; function onLoaded() { if (root.shots.count === 0) root.close(); else root.step(0); pic.reload() } }

    contentItem: Item {
        focus: true
        Keys.onLeftPressed: root.step(-1)
        Keys.onRightPressed: root.step(1)
        Keys.onDeletePressed: root.shots.trash(root.row)
        Keys.onPressed: e => { if (e.matches(StandardKey.Copy)) { root.shots.copy(root.row); e.accepted = true } }
        MouseArea { anchors.fill: parent; onClicked: root.close() }
        Image {
            id: pic
            function reload() { source = Qt.binding(() => root.opened ? "file://" + root.shots.path(root.row).split("/").map(encodeURIComponent).join("/") : "") }
            anchors { fill: parent; margins: 28; topMargin: 76; bottomMargin: 28 }
            fillMode: Image.PreserveAspectFit
            asynchronous: true
            cache: false
            source: root.opened ? "file://" + root.shots.path(root.row).split("/").map(encodeURIComponent).join("/") : ""
        }
        Label { x: 28; y: 28; text: root.opened ? qsTr("%1  ·  %2 of %3").arg(root.shots.date(root.row)).arg(root.row + 1).arg(root.shots.count) : ""; font.pixelSize: Theme.textLg }
        Row {
            anchors { right: parent.right; rightMargin: 20; top: parent.top; topMargin: 16 }
            spacing: 2
            IconButton { enabled: root.row > 0; icon: Icons.back; tip: qsTr("Newer"); onClicked: root.step(-1) }
            IconButton { enabled: root.row < root.shots.count - 1; icon: Icons.forward; tip: qsTr("Older"); onClicked: root.step(1) }
            IconButton { icon: Icons.copy; tip: qsTr("Copy (Ctrl+C)"); onClicked: root.shots.copy(root.row) }
            IconButton { icon: Icons.web; tip: qsTr("Open in your image viewer"); onClicked: root.shots.open(root.row) }
            IconButton { icon: Icons.trash; tip: qsTr("Move to Trash (Delete)"); onClicked: root.shots.trash(root.row) }
            IconButton { icon: Icons.close; tip: qsTr("Close"); onClicked: root.close() }
        }
    }
}
