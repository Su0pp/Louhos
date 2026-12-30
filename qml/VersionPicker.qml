import QtQuick
import QtQuick.Controls
import QtQuick.Window
import Louhos

Column {
    id: root
    property string version
    property string type
    signal picked(string version, string type)
    spacing: 12

    Item {
        width: parent.width
        height: 44
        Segmented {
            id: kinds
            anchors.verticalCenter: parent.verticalCenter
            options: [{ value: "release", text: qsTr("Releases") }, { value: "snapshot", text: qsTr("Snapshots") }, { value: "old", text: qsTr("Alpha and beta") }]
            value: Core.versions.kind
            onPicked: v => Core.versions.kind = v
        }
        Field {
            anchors { left: kinds.right; leftMargin: 12; right: parent.right }
            icon: Icons.search
            placeholderText: qsTr("Search")
            id: search
            Connections { target: Core.versions; function onFilterChanged() { if (search.text !== Core.versions.search) search.text = Core.versions.search } }
            onTextEdited: Core.versions.search = text
        }
    }
    Rectangle {
        width: parent.width
        height: Math.max(88, Math.min(220, Window.height - 475)) // small tiled windows
        radius: Theme.radiusLgx
        color: Theme.surfaceContainerLow
        ListView {
            id: list
            anchors.fill: parent
            anchors.margins: 6
            clip: true
            interactive: false
            boundsBehavior: Flickable.StopAtBounds
            model: Core.versions
            ScrollBar.vertical: ScrollBarM3 {}
            WheelScroller { flick: list }
            delegate: Rectangle {
                id: row
                required property string versionId
                required property string type
                required property string date
                readonly property bool on: root.version === versionId
                width: list.width
                height: 40
                radius: on ? 20 : Theme.radiusMd
                color: on ? Theme.primaryContainer : area.containsMouse ? Theme.surfaceContainerHigh : "transparent"
                Label { x: 16; anchors.verticalCenter: parent.verticalCenter; text: row.versionId; font.pixelSize: 14; font.weight: row.on ? Font.Medium : Font.Normal; color: row.on ? Theme.primaryContainerText : Theme.textColor }
                Label { anchors { right: parent.right; rightMargin: 20; verticalCenter: parent.verticalCenter } text: row.date; font.pixelSize: Theme.textSm; color: Theme.textVariant }
                MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.picked(row.versionId, row.type) }
            }
        }
        Column {
            visible: list.count === 0
            anchors.centerIn: parent
            width: parent.width - 60
            spacing: 10
            Label {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                color: Theme.textVariant
                text: Core.versions.busy ? qsTr("Loading versions") : Core.versions.error || qsTr("No version matches")
            }
            M3Button { visible: Core.versions.error; anchors.horizontalCenter: parent.horizontalCenter; style: "tonal"; icon: Icons.refresh; text: qsTr("Try again"); onClicked: Core.versions.refresh() }
        }
    }
}
