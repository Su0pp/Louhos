import QtQuick
import Louhos

// A field for a saved value: follows it, except while you type.
Field {
    id: root
    property string value
    signal saved(string text)
    text: ""
    Component.onCompleted: text = value
    onValueChanged: if (!activeFocus) text = value
    onEditingFinished: { if (text !== value) saved(text); if (!activeFocus) text = value }
    Keys.onEscapePressed: { text = value; focus = false }
}
