import QtQuick
import Louhos

Item {
    Label { id: heading; x: 28; y: 26; text: qsTr("Settings"); font.pixelSize: 28; font.weight: Font.Medium }
    Column {
        anchors { left: parent.left; right: parent.right; top: heading.bottom; margins: 28; topMargin: 20 }
        spacing: 3
        SettingRow {
            first: true
            title: qsTr("Memory for each game")
            detail: qsTr("%1 of the %2 in this computer. An instance can have its own amount.").arg(Format.memory(Core.defaultMemoryMb)).arg(Format.memory(Math.round(Core.systemMemoryMb / 1024) * 1024))
            MemoryField { amount: Core.defaultMemoryMb; onSaved: mb => Core.defaultMemoryMb = mb }
        }
        SettingRow {
            title: qsTr("Colours")
            detail: Core.colourMode === "tokyonight" ? qsTr("Tokyo Night")
                  : ColorScheme.fromWallpaper ? qsTr("Tokyo Night, turned towards your wallpaper") : qsTr("No wallpaper was found, so this is Tokyo Night. It's read from NewShell or hyprpaper.")
            Segmented {
                options: [{ value: "tokyonight", text: qsTr("Tokyo Night") }, { value: "wallpaper", text: qsTr("Wallpaper") }]
                value: Core.colourMode
                onPicked: v => Core.colourMode = v
            }
        }
        SettingRow {
            title: qsTr("Games and files")
            detail: Core.dataDir
            M3Button { style: "tonal"; icon: Icons.folder; text: qsTr("Open"); onClicked: Core.openDataFolder() }
        }
        SettingRow { last: true; title: "Louhos " + Core.appVersion; detail: qsTr("Not an official Minecraft product. Not approved by or associated with Mojang or Microsoft.") }
    }
}
