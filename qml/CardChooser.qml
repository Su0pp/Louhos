import QtQuick
import QtQuick.Controls
import Louhos

// Which graphics card Minecraft draws with. value: auto, a card's slot, or "" for what Settings says.
M3Button {
    id: root
    property string value
    property bool inherits: false // offers ""
    readonly property var card: Core.cards.find(c => c.slot === value)
    signal saved(string value)
    function short_(s) { return s.length > 34 ? s.slice(0, 33) + "…" : s }
    style: "tonal"
    text: card ? short_(card.name) : value === "" ? qsTr("As in Settings") : value === "auto" ? qsTr("Automatic") : qsTr("Not there any more")
    onClicked: menu.opened ? menu.close() : menu.at(root, root.width - menu.width, root.height + 4)
    PopMenu {
        id: menu
        parent: Overlay.overlay
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        width: 340
        rows: (root.inherits ? [{ text: qsTr("As in Settings"), value: "" }] : []).concat([{ text: qsTr("Automatic"), value: "auto" }], Core.cards.map(c => ({ text: root.short_(c.name), value: c.slot })))
            .map(r => { r.on = r.value === root.value; return r })
        onPicked: v => root.saved(v)
    }
}
