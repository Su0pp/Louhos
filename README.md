<p align="center">
  <img src="data/icons/louhos.svg" width="96" alt="Louhos icon">
</p>

<h1 align="center">Louhos</h1>

<p align="center">
  A Minecraft: Java Edition launcher for Linux in Tokyo Night colours, with Material&nbsp;3 Expressive
  shapes and motion.<br>
  Built with C++, Qt&nbsp;6 and QML. <i>Louhos</i> is Finnish for "quarry".
</p>

<p align="center">
  <a href="https://github.com/Su0pp/Louhos/actions/workflows/build.yml"><img src="https://github.com/Su0pp/Louhos/actions/workflows/build.yml/badge.svg" alt="Build"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0-blue.svg" alt="License: GPL-3.0"></a>
</p>

Louhos is a personal, non-commercial, open-source project in early development. It needs a Microsoft
account that owns Minecraft: Java Edition. Without one, only Minecraft's own demo mode starts.

## Features

- Separate instances, each with its own Minecraft version, worlds and settings
- Releases, snapshots, and the old alpha and beta versions from Mojang's version list
- Fabric, NeoForge, Forge (Minecraft 1.7.2 and newer) and Quilt, in the version you pick
- Mods, resource packs and shaders from [Modrinth](https://modrinth.com), showing only what fits the instance and
  installing the other mods they need
- Turning mods off and on, removing them, and dropping in files of your own, which are looked up on Modrinth by checksum
- Modpacks from Modrinth or from an `.mrpack` file, each as an instance of its own with the modpack's picture. Moving to
  another version of the modpack keeps the mods you added and the settings you changed
- Any version of a mod, resource pack or shader, and keeping it there while the others are updated
- What changed in new versions of mods and modpacks, as their makers wrote it, before you update
- Searching the mods of an instance, and showing only those that are off, have an update, didn't come from Modrinth or
  are libraries nothing needs any more
- Updates for mods, resource packs and shaders, one at a time or all together. Replaced files go to the Trash, and mods
  that aren't made for the instance's Minecraft version are marked
- A library with search, sorting and groups, and copies of instances, with or without their worlds
- Controls, video and sound settings and the server list in common between the instances you choose
- Sets of mods to switch between, and a set of well-known performance mods to add to an instance
- Before changing Minecraft version, a check of which mods have a version for it. They can change along, with the others switched off
- Undo for the mods, resource packs and shaders of an instance: what was there before each of the last 15 changes is kept
- Importing instances from Prism Launcher, MultiMC and the official launcher, with worlds, mods and settings. They are
  copied; the originals aren't changed
- Worlds with their size, mode and version: back them up, restore them, add one from a zip or folder, or start Minecraft
  right in one (1.20 and newer). Backups are ordinary zip files, and can be made automatically after playing and before
  changing Minecraft version
- Data packs from Modrinth for each world (Minecraft 1.13 and newer)
- Exporting an instance as an `.mrpack`. Files on Modrinth go in as links, and you choose what else to put in
- Minecraft's own list of servers: who's online, how many players there are and how far away the server is; adding,
  changing and removing servers, and starting right on one (Minecraft 1.6 and newer)
- A collection of skins with a preview that turns, putting one on, and choosing between the capes your account owns
- Showing your capes from OptiFine, MinecraftCapes, LabyMod and Cosmetica next to them, if you switch that on
- Screenshots, with a viewer
- After a crash, what probably went wrong and a button that helps: finding a missing mod, switching off a broken one,
  changing the memory
- Finding the mod behind a problem: Louhos switches half of the mods off, you say whether the problem is still there, and
  so on until one is left, or two that don't get along
- Switches for [GameMode](https://github.com/FeralInteractive/gamemode) and
  [MangoHud](https://github.com/flightlessmango/MangoHud), and a choice of graphics card if there's more than one, for all
  instances or each one. GameMode and MangoHud have to be installed
- Your own picture for an instance, or one of the built-in looks
- The Java version each Minecraft version asks for, downloaded from Mojang (or from nixpkgs on NixOS)
- Every downloaded game file checked against its published checksum where there is one, and a repair button that checks them again
- Sign-in with Microsoft in your browser. With more than one account, you switch between them on the library page
- Minecraft in a window of the size you choose or fullscreen, for all instances or each one
- Hiding or closing Louhos' window while you play
- A page that shows what takes up disk space, and removes downloads no instance uses any more
- Memory, Java arguments, wrapper command (such as `gamemoderun`) and Java for each instance
- Colours from the wallpaper set by NewShell or hyprpaper, or plain Tokyo Night
- Instances in [Pelihalli](https://github.com/Su0pp/Pelihalli)'s library, and starting them from scripts or shortcuts
- The game's log with search and filters for warnings and errors, older logs and crash reports, and sharing one with a link
- What you're playing on Discord: the version or modpack, alone or on a server, and for how long. Showing which server
  is a separate setting that starts switched off
- Playtime, and starting offline once a version is installed and you have signed in

## Roadmap

- [x] **1. The basics:** instances, downloads, Java, Microsoft sign-in
- [x] **2. Mods:** Fabric, NeoForge, Forge and Quilt; finding and installing mods, shaders and resource packs
      from Modrinth, with the other mods they need
- [x] **3. Modpacks:** installing them from Modrinth, updating mods, importing instances from Prism Launcher
      and the official launcher
- [x] **4. Around the game:** worlds and backups, screenshots, help with reading crashes, updating a whole modpack
- [x] **5. Integration:** starting instances from [Pelihalli](https://github.com/Su0pp/Pelihalli), colours from the wallpaper
- [x] **6. Safer updates:** checking mods before changing Minecraft version, undo, window size and fullscreen, hiding Louhos while playing
- [x] **7. More instances, less work:** copying an instance, searching, sorting and grouping the library, the same game
      settings in several instances, sets of mods to switch together, a set of performance mods, a page for disk space
- [x] **8. Sharing:** exporting an instance as an `.mrpack`, data packs, searching the log and sharing it, showing what
      you play on Discord
- [x] **9. NixOS:** a flake, with the Java and libraries Minecraft needs there
- [x] **10. Optimisation:** less work for the processor when opening an instance and while a game runs
- [x] **11. Your player:** skins, the capes your account owns, and a server list with who's online
- [x] **12. More say over mods:** picking and keeping versions, reading what changed before updating, search and filters
- [x] **13. Trouble and speed:** finding the mod that breaks the game, switches for GameMode, MangoHud and the graphics card
- [ ] **14. Looking back:** a page with playtime and Minecraft's own statistics, and a tab for schematics

## Starting an instance from elsewhere

```sh
louhos --launch my-world    # play it
louhos --show my-world      # open its page
```

The name is that of the instance's folder. When Louhos isn't open yet, `--launch` keeps its window hidden, unless there's
something to download or to tell you, and Louhos closes when the game ends. Pelihalli uses the same commands.

## Sign-in and privacy

Signing in opens Microsoft's own page in your browser, so Louhos never sees your password. It asks for one
permission, Xbox Live sign-in (`XboxLive.signin`), and for staying signed in (`offline_access`). These are used to:

1. get a Minecraft access token for the game to start with
2. read your Minecraft profile (player name and ID), which also shows whether the account owns the game

The sign-in is kept in your desktop's keyring, or in a file only you can read if there is no keyring. It is sent
only to Microsoft, Xbox Live and Minecraft services. Louhos has no server of its own and collects no data. Mod
searches, and the checksums of installed mods when looking for updates, go to Modrinth without your account. The faces of
accounts come from their public skins at Mojang.
Capes from other places are off until you switch them on, on the Skins page. OptiFine is then sent your player name, and
MinecraftCapes, LabyMod and Cosmetica your player ID, each time you start Louhos and open that page. OptiFine's address has no
encryption. Your sign-in isn't sent to any of them.

Sharing a log sends it to [mclo.gs](https://mclo.gs), only after you confirm it, and anyone with the link can read it.
What you're playing goes to the Discord app on your own computer; switch it off in Settings. The name you gave the
instance is never sent, and neither are servers' bare IP addresses.
Opening an instance's Servers tab asks each server on the list how it's doing, as Minecraft's own list does, so those
servers see your IP address.
Signing out in Louhos deletes the sign-in from your computer. You can also remove Louhos' access at
[account.live.com/consent/Manage](https://account.live.com/consent/Manage).

## Dependencies

| | Arch | Debian / Ubuntu |
|---|---|---|
| Qt 6.4 or newer | `qt6-base qt6-declarative` | `qt6-base-dev qt6-declarative-dev` and the `qml6-module-qtquick*` modules below |
| libarchive | `libarchive` | `libarchive-dev` |
| libsecret (optional) | `libsecret` | `libsecret-1-dev` |
| Qt image formats (optional, for mod pictures in WebP) | `qt6-imageformats` | `qt6-image-formats-plugins` |
| CMake 3.21+, a C++20 compiler, pkg-config | `cmake base-devel` | `cmake build-essential pkg-config` |

On Ubuntu, running it also needs `qml6-module-qtquick qml6-module-qtquick-window qml6-module-qtquick-controls
qml6-module-qtquick-templates qml6-module-qtquick-layouts qml6-module-qtqml-workerscript`.

Without libsecret, build with `-DLOUHOS_WITH_KEYRING=OFF`.

Opening files and folders uses the system's file picker through `xdg-desktop-portal`.

Fonts: **JetBrainsMono Nerd Font** (`ttf-jetbrains-mono-nerd` on Arch) is required for the icons. Text uses
**Google Sans** and falls back to your default font.

Minecraft 1.12 and older also need `xorg-xrandr` on some systems. Louhos supports 64-bit x86 only.

## Installing

```sh
git clone https://github.com/Su0pp/Louhos.git
cd Louhos
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build -j$(nproc)
./build/louhos                  # try it
sudo cmake --install build      # install it
```

### NixOS

Add Louhos to your system's flake. The address is that of the archive, since Nix can't read this repository's SHA-256 git
history, so `github:Su0pp/Louhos` doesn't work:

```nix
{
  inputs.louhos.url = "https://github.com/Su0pp/Louhos/archive/refs/heads/main.tar.gz";

  # in your system's modules, with specialArgs = { inherit inputs; }:
  environment.systemPackages = [ inputs.louhos.packages.x86_64-linux.default ];
}
```

`nix flake update louhos` brings a newer one. Run it too if Nix says the hash of the archive doesn't match, which happens
after the repository has changed. To try it without installing:

```sh
nix run https://github.com/Su0pp/Louhos/archive/refs/heads/main.tar.gz
```

In a folder you cloned, use `nix build path:.` and `nix develop path:.`.

Mojang's Java and the libraries Minecraft expects aren't made for NixOS, so the package brings Java 8, 17, 21 and 25 from
nixpkgs, and the libraries, and gives them to the game. `nix-ld` isn't needed. Graphics drivers come from your system
(`hardware.graphics.enable`). If a mod needs a library that isn't there:

```nix
louhos.override { extraLibraries = [ pkgs.libGLU ]; }
```

For the GameMode switch, set `programs.gamemode.enable = true;` in your system's configuration. For MangoHud, add
`pkgs.mangohud` to your packages.

## Where things are kept

| Path | Contents |
|---|---|
| `~/.local/share/louhos/instances/` | Your instances. The game's folder is `minecraft/` inside each one, world backups are in `backups/`, and what Undo needs is in `.history/` |
| `~/.local/share/louhos/shared/` | Game settings instances have in common |
| `~/.local/share/louhos/{versions,loaders,libraries,assets,java}/` | Downloaded files, shared by all instances |
| `~/.config/louhos/louhos.conf` | Settings |

`LOUHOS_DATA_DIR` moves the first two somewhere else.

If you close the window while a game is running, Louhos stays in the background until the game ends.

## Tests

```sh
cmake -S . -B build-tests -DLOUHOS_TESTS=ON
cmake --build build-tests -j$(nproc)
ctest --test-dir build-tests --output-on-failure
```

They use a stand-in server on your own computer and temporary folders.

## License

Louhos is free software, released under the [GNU General Public License v3.0](LICENSE) or (at your option) any
later version.

---

**NOT AN OFFICIAL MINECRAFT PRODUCT. NOT APPROVED BY OR ASSOCIATED WITH MOJANG OR MICROSOFT.**
