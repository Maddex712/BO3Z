# Open Ops 3

Open Ops 3 runs the original *Call of Duty: Black Ops III* Zombies on ARM64 Android using files from your own Steam copy. The app opens the original Zombies menus and supports solo play on the AYN Odin 3 and AYN Thor.

**[Open Ops 3 0.3](https://github.com/Maddex712/Open-Ops-3/releases/tag/v0.3)** · Download **OpenOps3.apk** under Assets on the release page. GitHub’s source archives contain the separate BO3Z prototype.

## What’s playable

Ten maps have loaded into solo gameplay on the Thor: Shadows of Evil, Der Eisendrache, Nacht der Untoten, Verrückt, Shi No Numa, Kino der Toten, Ascension, Shangri-La, Moon and Origins. Kino der Toten reached over 100 FPS in a short Odin 3 run with the frame-rate limit raised. Performance varies by map and device, and heavier maps can fall below 60 FPS on the Thor.

The launcher gives you direct access to Play, Game files, Options, and Maps and Workshop. Graphics settings and the active driver are visible before launch. Open Ops 3 focuses on solo Zombies. Workshop item compatibility varies.

## Latest launcher improvements

- **Storage management:** View storage usage, available space and game-file categories.
- **Per-map graphics presets:** Configure graphics settings independently for each map. Resolution and FPS limits remain global.
- **Controller remapping:** Customize button assignments, swap triggers and restore defaults.
- **Save management:** Back up, restore and undo save changes.
- **Game file verification and repair:** Verify installed game files and access repair tools.
- **Direct-launch shortcut:** Launch directly from the Android home screen.

The animated OPIII background remains throughout the launcher.

### Testing status

- All 29 host tests passed.
- Launcher screenshots use simulated game data.
- The rebuilt private APK still requires handheld testing.
- Multiplayer and Workshop compatibility remain unverified.
- No public APK is available.

## Launcher options

| Where | What you can do |
| --- | --- |
| **Options → Display** | Set the animated OPIII background to Moving, Still, or Plain. Add a **Play OPIII** shortcut on supported Android launchers. |
| **Maps and Workshop** | Sign in to Steam to browse, subscribe to, and download Zombies maps and mods. Restart the game after installing a map. |
| **Options → Driver** | Browse driver releases and download a ZIP from GitHub. Select it after download. |
| **Options → Maps** | Choose a graphics preset for each installed Zombies map. Frame rate, 3D resolution, and settings that require a restart remain global. |
| **Options → Controls** | Swap gamepad buttons in pairs and exchange the left and right triggers. |
| **Options → Saves** | Export local player data to a ZIP, restore a backup, or undo the last restore. |
| **Options → Storage** | See disk usage by category and map. Check listed game files and repair them with verified replacements from your own copy. |

## Setup

1. Use an ARM64 device running Android 10 or later. Plan for about 30 GB of free storage to start with one map, and more for additional maps.
2. Under **Game files**, choose `CoDBlkOps3_Exe` from your Mac Steam copy. Choose the Windows Steam installation’s `zone` folder, then select the Zombies maps you own and want to copy. The `video` folder is optional.
3. On Odin 3 and Thor, select the compatible Turnip build under **Options → Driver**. If you already have the matching driver ZIP, you can import it there.
4. Select **Play**, then choose Zombies and your map from the game menu. In the launcher, use the D-pad to move, **A** to select, **B** to go back, and **Start** to launch from Home.

If a map is missing, check **Game files** for imports and **Options → Storage** for verification and repair. If the game stops, the launcher can show the last error and **Options → Advanced** has the log.

## BO3Z source

This repository contains the standalone Shadows of Evil prototype for Android and Linux. Its controls, file requirements and build steps are documented separately. [Prototype guide](https://github.com/Maddex712/Open-Ops-3/blob/b55bf0cfa514c372b6534b86b828161d019cfc50/README.md#what-you-need) · [Developer build guide](TESTING.md)
