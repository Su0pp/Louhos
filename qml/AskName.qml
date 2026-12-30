import QtQuick
import Louhos

// Asks for one name, with others to pick from.
Dialog_ {
    id: root
    property string text
    property string action: qsTr("Save")
    property bool empty: false // nothing is an answer too
    property var picks: []
    property var then: null
    function ask(t, words, now, act, choices, mayBeEmpty, f) { title = t; text = words; field.text = now; action = act; picks = choices; empty = mayBeEmpty; then = f; open(); field.selectAll(); field.forceActiveFocus() }
    function done(name) { if (!name.trim() && !empty) return; close(); then(name.trim()) }
    contentItem: Column {
        spacing: 18
        Label { visible: root.text !== ""; width: 400; wrapMode: Text.Wrap; lineHeight: 1.2; color: Theme.textVariant; text: root.text }
        Field { id: field; width: 400; maximumLength: 60; Accessible.name: root.title; onAccepted: root.done(text) }
        Flow {
            visible: root.picks.length > 0
            width: 400
            spacing: 6
            Repeater {
                model: root.picks
                M3Button { required property string modelData; height: 36; style: "tonal"; text: modelData; onClicked: root.done(modelData) }
            }
        }
        Row {
            anchors.right: parent.right
            spacing: 8
            M3Button { style: "text"; text: qsTr("Cancel"); onClicked: root.close() }
            M3Button { enabled: root.empty || field.text.trim() !== ""; text: root.action; onClicked: root.done(field.text) }
        }
    }
}
