import QtQuick
import QtQuick.Controls
import Louhos

Item {
    id: root
    readonly property var accounts: Core.accounts
    Label { id: heading; x: 28; y: 26; text: qsTr("Accounts"); font.pixelSize: 28; font.weight: Font.Medium }

    Column {
        anchors { left: parent.left; right: parent.right; top: heading.bottom; margins: 28; topMargin: 20 }
        spacing: 20

        Column {
            width: Math.min(parent.width, 680)
            spacing: 3
            Repeater {
                id: list
                model: root.accounts
                SettingRow {
                    id: row
                    required property int index
                    required property string uuid
                    required property string name
                    required property string head
                    leading: Head { width: 40; height: 40; path: row.head; name: row.name }
                    readonly property bool on: root.accounts.current === uuid
                    first: index === 0
                    last: index === list.count - 1
                    title: name
                    detail: on ? qsTr("Plays as this account") : ""
                    Row {
                        spacing: 6
                        M3Button { visible: !row.on; style: "tonal"; text: qsTr("Use"); onClicked: root.accounts.current = row.uuid }
                        IconButton { icon: Icons.signOut; tip: qsTr("Sign out"); onClicked: root.accounts.signOut(row.uuid) }
                    }
                }
            }
        }

        Rectangle {
            width: Math.min(parent.width, 680)
            height: box.height + 48
            radius: Theme.radiusXl
            color: Theme.surfaceContainerLow
            Column {
                id: box
                x: 24; y: 24
                width: parent.width - 48
                spacing: 16
                Label {
                    width: parent.width
                    text: root.accounts.signingIn ? root.accounts.step : root.accounts.count ? qsTr("Add another account") : qsTr("Sign in with Microsoft")
                    font.pixelSize: 18
                    font.weight: Font.Medium
                    wrapMode: Text.Wrap
                }
                Label {
                    width: parent.width
                    wrapMode: Text.Wrap
                    lineHeight: 1.2
                    color: Theme.textVariant
                    text: root.accounts.signingIn ? qsTr("If no page opened, copy the address and open it in a browser on this computer.")
                        : qsTr("Your browser opens Microsoft's own page. Louhos never sees your password, and keeps the sign-in in your keyring.")
                }
                ProgressLine { visible: root.accounts.signingIn; width: parent.width }
                Rectangle {
                    visible: root.accounts.error !== ""
                    width: parent.width
                    height: problem.height + 28
                    radius: Theme.radiusLg
                    color: Theme.errorContainerColor
                    Text { x: 16; y: 13; text: Icons.alert; font.family: Theme.iconFont; font.pixelSize: 18; color: Theme.red }
                    Label { id: problem; x: 46; y: 14; width: parent.width - 62; wrapMode: Text.Wrap; lineHeight: 1.2; text: root.accounts.error }
                }
                Row {
                    spacing: 8
                    M3Button { visible: !root.accounts.signingIn; icon: Icons.account; text: qsTr("Sign in"); onClicked: root.accounts.signIn() }
                    M3Button { visible: root.accounts.signingIn; style: "tonal"; text: qsTr("Cancel"); onClicked: root.accounts.cancelSignIn() }
                    M3Button { visible: root.accounts.signInUrl !== ""; style: "text"; icon: Icons.copy; text: qsTr("Copy the address"); onClicked: Core.copyText(root.accounts.signInUrl) }
                }
            }
        }
    }
}
