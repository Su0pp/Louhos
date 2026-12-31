import QtQuick
import QtQuick.Controls
import Louhos

// The skins kept here, and what the account wears.
Item {
    id: root
    signal signInWanted
    signal renameWanted(string file, string name)
    readonly property var skins: Core.skins
    readonly property bool signedIn: Core.accounts.count > 0
    property string chosen
    property string name
    property bool slim
    function choose(file, n, s) { chosen = file; name = n; slim = s }
    onVisibleChanged: if (visible) skins.look()
    Connections { target: root.skins; function onAdded(file) { root.chosen = file } }

    Label { id: heading; x: 28; y: 26; text: qsTr("Skins"); font.pixelSize: 28; font.weight: Font.Medium }

    DropArea {
        id: drop
        anchors.fill: parent
        keys: ["text/uri-list"]
        onEntered: d => { d.accepted = d.hasUrls && d.urls.some(u => u.toString().toLowerCase().endsWith(".png")) }
        onDropped: d => { root.skins.add(d.urls); d.accept(Qt.CopyAction) }
    }

    Rectangle {
        id: stage
        anchors { left: parent.left; leftMargin: 28; top: heading.bottom; topMargin: 20; bottom: parent.bottom; bottomMargin: 24 }
        width: Math.min(300, root.width * 0.34)
        radius: Theme.radiusXl
        color: drop.containsDrag ? Theme.primaryContainer : Theme.surfaceContainerLow
        SkinView {
            id: figure
            anchors { left: parent.left; right: parent.right; top: parent.top; bottom: foot.top; margins: 16 }
            skin: root.chosen
            slim: root.slim
            cape: root.skins.cape
            yaw: -25
            pitch: 8
            Accessible.role: Accessible.Graphic
            Accessible.name: root.name
        }
        MouseArea {
            anchors.fill: figure
            enabled: root.chosen !== ""
            cursorShape: !enabled ? Qt.ArrowCursor : pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
            property real px
            property real py
            onPressed: m => { px = m.x; py = m.y }
            onPositionChanged: m => { figure.yaw += (m.x - px) * 0.7; figure.pitch += (m.y - py) * 0.3; px = m.x; py = m.y }
        }
        Label { visible: root.chosen === ""; anchors.centerIn: figure; width: parent.width - 48; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; lineHeight: 1.2; color: Theme.textVariant; text: qsTr("Add a skin, or drop its picture here.") }
        Column {
            id: foot
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 20 }
            spacing: 12
            visible: root.chosen !== ""
            Label { width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: root.name; font.pixelSize: 17; font.weight: Font.Medium }
            Segmented {
                anchors.horizontalCenter: parent.horizontalCenter
                options: [{ value: false, text: qsTr("Wide arms") }, { value: true, text: qsTr("Slim arms") }]
                value: root.slim
                onPicked: v => root.skins.setSlim(root.chosen, v)
            }
            M3Button {
                readonly property bool now: root.skins.known && root.skins.worn === root.chosen && root.skins.wornSlim === root.slim
                width: parent.width
                enabled: root.signedIn ? !root.skins.busy && !now : true
                style: root.signedIn ? "filled" : "tonal"
                text: !root.signedIn ? qsTr("Sign in to wear it") : root.skins.busy ? qsTr("One moment") : now ? qsTr("You're wearing it") : qsTr("Wear it")
                onClicked: root.signedIn ? root.skins.wear(root.chosen) : root.signInWanted()
            }
        }
    }

    Flickable {
        id: flick
        anchors { left: stage.right; leftMargin: 24; right: parent.right; rightMargin: 20; top: stage.top; bottom: parent.bottom }
        contentHeight: body.height + 100
        clip: true
        interactive: false
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBarM3 {}
        WheelScroller { flick: flick }

        component Card: Rectangle {
            id: card
            property bool picked: false
            property bool worn: false
            property string label
            default property alias inside: holder.data
            readonly property bool hovered: area.containsMouse || more.hovered
            property alias more: more.data
            signal clicked
            width: 128; height: 184
            radius: area.pressed ? Theme.radiusMd : Theme.radiusLgx
            color: picked ? Theme.secondaryContainer : area.containsMouse ? Theme.surfaceContainerHigh : Theme.surfaceContainerLow
            border.width: activeFocus ? 2 : 0
            border.color: Theme.primary
            activeFocusOnTab: true
            Keys.onReturnPressed: clicked()
            Keys.onSpacePressed: clicked()
            Accessible.role: Accessible.Button
            Accessible.name: label
            Behavior on color { ColorAnimation { duration: Theme.durEffects } }
            Behavior on radius { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial } }
            Item { id: holder; anchors { fill: parent; margins: 12; bottomMargin: 38 } }
            Label { anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 12 } horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: card.label; font.pixelSize: Theme.textSm; font.weight: Font.Medium; color: card.picked ? Theme.secondaryContainerText : Theme.textVariant }
            MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: card.clicked() }
            Rectangle { visible: card.worn; x: 10; y: 10; width: 24; height: 24; radius: 12; color: Theme.green; Text { anchors.centerIn: parent; text: Icons.check; font.family: Theme.iconFont; font.pixelSize: 15; color: Theme.bgDark } }
            Column { id: more; readonly property bool hovered: hover.hovered; visible: card.hovered || card.activeFocus; anchors { right: parent.right; top: parent.top; margins: 4 } HoverHandler { id: hover } }
        }

        Column {
            id: body
            width: parent.width - 12
            spacing: 14
            Rectangle {
                visible: root.skins.error !== ""
                width: parent.width
                height: problem.height + 28
                radius: Theme.radiusLg
                color: Theme.errorContainerColor
                Text { x: 16; y: 13; text: Icons.alert; font.family: Theme.iconFont; font.pixelSize: 18; color: Theme.red }
                Label { id: problem; x: 46; y: 14; width: parent.width - 170; wrapMode: Text.Wrap; lineHeight: 1.2; text: root.skins.error }
                M3Button { anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter } height: 36; style: "text"; text: qsTr("Try again"); onClicked: root.skins.look(true) }
            }
            Flow {
                width: parent.width
                spacing: 10
                Repeater {
                    model: root.skins
                    Card {
                        id: card
                        required property int index
                        required property string file
                        required property string name
                        required property bool slim
                        required property bool on
                        label: name
                        picked: root.chosen === file
                        worn: on
                        function show() { root.choose(file, name, slim) }
                        onClicked: show()
                        // What's chosen follows changes; at first it's the one being worn, or the newest.
                        onNameChanged: if (picked) show()
                        onSlimChanged: if (picked) show()
                        onPickedChanged: if (picked) show()
                        onOnChanged: if (on) show()
                        Component.onCompleted: if (picked || on || root.chosen === "") show()
                        Component.onDestruction: if (picked) root.choose("", "", false)
                        SkinView { anchors.fill: parent; skin: card.file; slim: card.slim; yaw: -25; pitch: 8 }
                        more: [
                            IconButton { icon: Icons.pencil; tip: qsTr("Rename"); onClicked: root.renameWanted(card.file, card.name) },
                            IconButton { icon: Icons.trash; tip: qsTr("Move to Trash"); onClicked: root.skins.remove(card.file) }
                        ]
                    }
                }
            }
            Label { visible: root.skins.count === 0; width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.2; color: Theme.textVariant; text: qsTr("Skins you add are kept here, and so is the one you're wearing when you change it.") }
            Label { visible: root.skins.known; topPadding: 12; text: qsTr("Capes"); font.pixelSize: 18; font.weight: Font.Medium }
            Label { visible: root.skins.known && root.skins.capes.length === 0; width: parent.width; wrapMode: Text.Wrap; color: Theme.textVariant; text: qsTr("This account has no capes.") }
            Flow {
                visible: root.skins.known && root.skins.capes.length > 0
                enabled: !root.skins.busy
                width: parent.width
                spacing: 10
                Card {
                    height: 160
                    label: qsTr("None")
                    worn: root.skins.cape === "" && !root.skins.capes.some(c => c.on)
                    onClicked: if (!worn) root.skins.wearCape("")
                    Text { anchors.centerIn: parent; text: Icons.close; font.family: Theme.iconFont; font.pixelSize: 30; color: Theme.dark5 }
                }
                Repeater {
                    model: root.skins.capes
                    Card {
                        id: cape
                        required property var modelData
                        height: 160
                        label: modelData.name
                        worn: modelData.on
                        onClicked: if (!worn) root.skins.wearCape(modelData.id)
                        SkinView { anchors.fill: parent; capeOnly: true; cape: cape.modelData.file; yaw: 180 }
                    }
                }
            }
        }
    }
    AddButton { anchors.rightMargin: 28; text: qsTr("Add a skin"); onClicked: root.skins.pickFile() }
}
