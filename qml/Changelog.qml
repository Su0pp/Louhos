import QtQuick
import QtQuick.Controls
import Louhos

// What the makers say changed in these versions.
Rectangle {
    id: root
    property var ids: [] // newest first
    readonly property var from: Core.modVersions
    onIdsChanged: { from.read(ids); flick.contentY = 0 }
    radius: Theme.radiusLgx
    color: Theme.surfaceContainerLow
    Flickable {
        id: flick
        anchors { fill: parent; margins: 6; leftMargin: 18; topMargin: 12; bottomMargin: 12 }
        contentHeight: words.height
        clip: true
        interactive: false
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBarM3 {}
        WheelScroller { flick: flick }
        Label {
            id: words
            width: parent.width - 16
            wrapMode: Text.Wrap
            textFormat: Text.MarkdownText
            lineHeight: 1.15
            color: Theme.textColor
            linkColor: Theme.primary
            text: root.ids.length ? root.from.notes : ""
            onLinkActivated: l => Core.openUrl(l)
            HoverHandler { cursorShape: words.hoveredLink ? Qt.PointingHandCursor : Qt.ArrowCursor }
        }
    }
    Label { visible: words.text === ""; anchors.centerIn: parent; color: Theme.textVariant; text: root.from.reading ? qsTr("Loading what changed") : root.ids.length ? "" : qsTr("Pick a version to read about it") }
}
