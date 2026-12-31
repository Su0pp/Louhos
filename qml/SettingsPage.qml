import QtQuick
import QtQuick.Controls
import Louhos

Item {
    signal storageWanted
    Label { id: heading; x: 28; y: 26; text: qsTr("Settings"); font.pixelSize: 28; font.weight: Font.Medium }
    Flickable {
        id: flick
        anchors { left: parent.left; right: parent.right; top: heading.bottom; bottom: parent.bottom; margins: 28; topMargin: 20; bottomMargin: 0 }
        contentHeight: rows.height + 28
        clip: true
        interactive: false
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBarM3 {}
        WheelScroller { flick: flick; chain: true }
        Column {
            id: rows
            width: parent.width
            spacing: 3
            SettingRow {
                first: true
                title: qsTr("Memory for each game")
                detail: qsTr("%1 of the %2 in this computer. An instance can have its own amount.").arg(Format.memory(Core.defaultMemoryMb)).arg(Format.memory(Math.round(Core.systemMemoryMb / 1024) * 1024))
                MemoryField { amount: Core.defaultMemoryMb; onSaved: mb => Core.defaultMemoryMb = mb }
            }
            SettingRow {
                title: qsTr("Minecraft's window")
                detail: Format.windowNote(Core.defaultWindow.mode) || qsTr("An instance can have its own.")
                WindowChooser { mode: Core.defaultWindow.mode; w: Core.defaultWindow.width; h: Core.defaultWindow.height; onSaved: v => Core.defaultWindow = v }
            }
            SettingRow {
                title: qsTr("While Minecraft runs")
                detail: Core.whilePlaying === "hide" ? qsTr("Louhos hides once the game's window opens, and comes back afterwards.")
                      : Core.whilePlaying === "close" ? qsTr("Louhos' window closes once the game's opens. It counts your playtime in the background until then.") : qsTr("Louhos stays where it is.")
                Segmented {
                    options: [{ value: "keep", text: qsTr("Stay open") }, { value: "hide", text: qsTr("Hide") }, { value: "close", text: qsTr("Close") }]
                    value: Core.whilePlaying
                    onPicked: v => Core.whilePlaying = v
                }
            }
            SettingRow {
                title: qsTr("Graphics")
                detail: qsTr("For Minecraft 26.2 and newer. ") + Format.graphicsNote(Core.graphics)
                Segmented { options: [{ value: "game", text: qsTr("As in Minecraft") }, { value: "opengl", text: "OpenGL" }, { value: "vulkan", text: "Vulkan" }]; value: Core.graphics; onPicked: v => Core.graphics = v }
            }
            SettingRow {
                readonly property bool there: Core.installed("gamemoderun")
                title: "GameMode"
                detail: there ? qsTr("Asks the system for full speed while Minecraft runs") : qsTr("Asks the system for full speed while Minecraft runs. Install GameMode first (the package is called gamemode).")
                Switch_ { enabled: parent.parent.there || on; opacity: enabled ? 1 : 0.4; on: Core.gameMode; Accessible.name: "GameMode"; onToggled: Core.gameMode = !Core.gameMode }
            }
            SettingRow {
                readonly property bool there: Core.installed("mangohud")
                title: "MangoHud"
                detail: there ? qsTr("Shows frames per second and more over the game") : qsTr("Shows frames per second and more over the game. Install MangoHud first (the package is called mangohud).")
                Switch_ { enabled: parent.parent.there || on; opacity: enabled ? 1 : 0.4; on: Core.mangoHud; Accessible.name: "MangoHud"; onToggled: Core.mangoHud = !Core.mangoHud }
            }
            SettingRow {
                visible: Core.cards.length > 1 || Core.gpu !== "auto"
                title: qsTr("Graphics card")
                detail: Core.gpu === "auto" ? qsTr("The system decides, usually for the one your screen is on.") : ""
                CardChooser { value: Core.gpu; onSaved: v => Core.gpu = v }
            }
            SettingRow {
                title: qsTr("Show it on Discord")
                detail: qsTr("Your version or modpack, and how long you've been playing")
                Switch_ { on: Core.discordOn; Accessible.name: qsTr("Show it on Discord"); onToggled: Core.discordOn = !Core.discordOn }
            }
            SettingRow {
                visible: Core.discordOn
                title: qsTr("Show which server")
                detail: Core.discordServer ? qsTr("Your friends see the server's address. Bare IP addresses are never shown.") : qsTr("Says only that you're on a server.")
                Switch_ { on: Core.discordServer; Accessible.name: qsTr("Show which server"); onToggled: Core.discordServer = !Core.discordServer }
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
                title: qsTr("New instances share")
                detail: qsTr("Game settings they have in common. You can change it for each one.")
                ShareChooser { share: Core.shareNew; onSaved: s => Core.shareNew = s }
            }
            SettingRow {
                title: qsTr("Disk space")
                detail: qsTr("What takes up space, and what can go")
                M3Button { style: "tonal"; icon: Icons.disk; text: qsTr("Have a look"); onClicked: storageWanted() }
            }
            SettingRow {
                title: qsTr("Games and files")
                detail: Core.dataDir
                M3Button { style: "tonal"; icon: Icons.folder; text: qsTr("Open"); onClicked: Core.openDataFolder() }
            }
            SettingRow { last: true; title: "Louhos " + Core.appVersion; detail: qsTr("Not an official Minecraft product. Not approved by or associated with Mojang or Microsoft.") }
        }
    }
}
