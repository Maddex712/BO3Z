<p align="center"><img src="docs/images/opiii.svg" width="220" alt="Open Ops 3 wordmark"></p>

<h1 align="center">Open Ops 3</h1>

<p align="center">Play solo <em>Call of Duty: Black Ops III</em> Zombies on Android with your own Steam copy.</p>

<p align="center">
  <a href="https://github.com/Maddex712/Open-Ops-3/stargazers"><img src="https://img.shields.io/github/stars/Maddex712/Open-Ops-3?label=Stars&amp;logo=github" alt="Stars"></a>
  <a href="https://github.com/Maddex712/Open-Ops-3/releases"><img src="https://img.shields.io/github/downloads/Maddex712/Open-Ops-3/total?label=Downloads&amp;color=brightgreen" alt="Downloads"></a>
  <a href="https://github.com/Maddex712/Open-Ops-3/releases/latest"><img src="https://img.shields.io/github/v/release/Maddex712/Open-Ops-3?label=Release" alt="Latest release"></a>
</p>

<p align="center">
  <a href="https://github.com/Maddex712/Open-Ops-3/releases/latest/download/OpenOps3.apk"><img src="https://img.shields.io/badge/Download-OpenOps3.apk-ffa833?style=for-the-badge&amp;logo=android&amp;logoColor=white" alt="Download Open Ops 3 APK"></a>
</p>

<p align="center">
  <a href="#setup">Setup</a> ·
  <a href="#controls">Controls</a> ·
  <a href="#maps-and-workshop">Maps and Workshop</a> ·
  <a href="#performance">Performance</a> ·
  <a href="#updating">Updating</a> ·
  <a href="https://github.com/Maddex712/Open-Ops-3/releases/latest">Release notes</a>
</p>

Install your owned game and DLC directly from Steam on the handheld, browse Workshop maps, and save a solo match mid-round. Use **Map library** to jump into a map, mark favorites, or check your best rounds. **Continue Playing** loads your latest saved round.

## Setup

You’ll need a 64-bit ARM device running **Android 10 or later**, a controller, and a Steam copy of *Black Ops III* that includes Zombies. Open Ops 3 runs on the **AYN Odin 3** and **AYN Thor**. The APK contains no game files.

Install [**OpenOps3.apk**](https://github.com/Maddex712/Open-Ops-3/releases/latest/download/OpenOps3.apk), then install from Steam or import the game files you already have.

### Install from Steam

The English base game includes **Shadows of Evil**. It downloads about 30 GB and takes about 35 GB on disk. Start with **40 GB free** for the base game. For DLC, check the space estimate in the app.

1. On the handheld, open **Game files → Install from Steam**.
2. On your phone, open Steam Guard in the **Steam** mobile app. Scan the QR code and approve sign-in with the account that owns the game.
3. Choose **Black Ops III + owned DLC** to include your owned Zombies maps or **Base game only** to save space. If you own only the base game, choose **Install** next to **Black Ops III**.
4. When **Game files ready** appears, choose **Done**.

You can leave the Steam screen while it downloads. To pause a download, select it and choose **Pause**. To continue, open **Account** and choose **Resume**.

### Import from a PC

In **Game files**, select `CoDBlkOps3_Exe` from your Mac Steam copy. Choose the `zone` folder from your Windows Steam installation and select the Zombies maps you own. The `video` folder is optional.

### Start a match

Open **Map library → Shadows of Evil → Start solo** to jump into the base map. Choose **Play** to open the game’s Zombies menus.

On a fresh install, the Odin 3 and Thor automatically select the included **Turnip 26.3.3** driver. If you imported another driver and the game stops at launch, return to **Options → Driver**, select the included Turnip driver, and launch again.

## Controls

| Where | Control | Action |
| --- | --- | --- |
| Launcher | **D-pad**, **A**, **B** | Move, select, or go back |
| Launcher Home | **Start** | Launch the game |
| In a match | **Back** | Open the Open Ops 3 pause menu |
| Saved round or solo match launched from Map library | **Start** or **Esc** | Open the Open Ops 3 pause menu |

Choose **Resume** or press **Back** again to keep playing. To give yourself a few seconds to get ready, set **Options → Controls → Resume countdown** before launching.

### Saving a round

Open the pause menu, choose **Save and leave**, and pick one of three slots. Wait for the launcher to return before closing the app. To return to a round, choose **Continue Playing** or pick a slot from **Play**. Use **Start normally** to go to the game menus.

- **Round autosave** in **Options → Controls** uses a separate slot at each detected round start. Some custom maps use different round scripts.
- **Quick save and load** uses its own slot. In **Options → Controls**, choose **Select + RB/LB** or **Select + Y/X**. The first shortcut saves and the second loads. Loading replaces the current match after confirmation.
- To move a round, select it in **Saves and backups** and choose **Export backup**. Use **Import backup** on the other device with a backup you created. Keep the same version of the map installed on both devices.

## Maps and Workshop

**Shadows of Evil** comes with the base game. You can also install **Der Eisendrache** and the eight **Zombies Chronicles** maps you own, including **Kino der Toten** and **Origins**. In **Maps and Workshop → Account**, choose **Install missing maps**, or use the **Maps** tab to choose individual maps.

<details>
<summary>Zombies Chronicles maps</summary>

Nacht der Untoten, Verrückt, Shi No Numa, Kino der Toten, Ascension, Shangri-La, Moon, and Origins.

</details>

1. Open **Maps and Workshop → Workshop** and sign in to the Steam account that owns *Black Ops III*.
2. Select a map or mod and choose **Download**. Use **Subscribe** to add it to your Steam subscriptions too.
3. Restart the game to use the installed map.

Workshop compatibility varies by item. Check the listing for required DLC or other Workshop items, and leave at least **4 GB free** after the download. Open Ops 3 can prepare shared Workshop files from standard Zombies.

## Launcher options

| Where | What you can do |
| --- | --- |
| **Display** | Adjust picture size, adaptive 3D resolution, spatial upscaling, thermal protection, battery saver, and the OPIII background. Enable **Reduce light flashes** and relaunch to soften sudden brightness jumps. |
| **Driver** | Browse driver releases, download a ZIP and select the driver. |
| **Maps** | Choose a graphics preset per map. Frame rate, 3D resolution and other launch settings stay global. |
| **Controls** | Adjust mappings, gyro aiming, auto sprint, save shortcuts, round timer and zombie counter. The counter shows active enemies when a map doesn’t report pending spawns. |
| **Advanced** | Enable **Handheld monitor** to see FPS, frame times, battery and available GPU readings. |
| **Saves** | Export local player data, restore a ZIP backup or undo the last restore. |
| **Storage** | See disk usage by category or map. Verify files and repair them with matching files from your own copy. |

## Updating

Starting in v0.4.6, the launcher shows a prompt when it finds a newer stable release. Choose **Download** to start the update or **Later** to snooze that version for 24 hours.

To check manually, close the game and select **Update app** on the launcher or initial setup screen. Allow Open Ops 3 to install apps if Android asks. The launcher checks the APK and its signing certificate before Android prompts you to install it.

You can also install the [latest APK](https://github.com/Maddex712/Open-Ops-3/releases/latest/download/OpenOps3.apk) over your current copy to keep your game files, settings, and saves.

## Performance

Use **Options → Display → Frame rate limit** to select a rate your device can hold. Start at **60 FPS** on the Odin 3 or Thor, then check a busy area in the map you play.

- **Lower the cost of the 3D scene.** Under **Display**, try one step lower in **3D resolution**. This reduces the resolution of the scene while keeping menus and HUD at the selected picture size.
- **Tune a heavy map separately.** Open **Options → Maps** and select the **Performance** preset for that map. Try it in an open sightline, such as looking down Easy Street toward Junction in Shadows of Evil.
- **Reduce the full picture size.** If you still want a lighter workload, set **Display → Picture size** to **1280 × 720**. Select **Spatial upscaling → Natural** if you prefer its look when the game is scaled to fit.

Turn on **Options → Advanced → Handheld monitor** to check FPS and frame times. Compare settings from the same spot and camera angle.

## Troubleshooting

- **Steam can’t confirm ownership.** Check that **Account** shows the account that owns the game, then select **Retry** or **Check Steam licence again**. Direct Steam installation requires ownership on that account. Steam Family Sharing cannot verify ownership for direct installation.
- **A map is missing.** Check **Game files** for imports or use **Options → Storage** to verify and repair your files.
- **The game stops.** Check the launcher’s last error or open **Options → Advanced** for the log. Include your version, device, and map when [reporting an issue](https://github.com/Maddex712/Open-Ops-3/issues).

## BO3Z prototype source

This repository’s source archives contain the standalone Shadows of Evil prototype for Android and Linux. For Open Ops 3 on Android, use the APK under [Releases](https://github.com/Maddex712/Open-Ops-3/releases/latest). The [BO3Z prototype guide](https://github.com/Maddex712/Open-Ops-3/blob/b55bf0cfa514c372b6534b86b828161d019cfc50/README.md#what-you-need) and [developer build guide](TESTING.md) cover the source in this repository.
