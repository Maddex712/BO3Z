# Open Ops 3

**[Download Open Ops 3 v0.3.3 for Android](https://github.com/Maddex712/Open-Ops-3/releases/download/v0.3.3/OpenOps3.apk)** · [Release notes](https://github.com/Maddex712/Open-Ops-3/releases/tag/v0.3.3) · [Setup](#setup)

Play solo *Call of Duty: Black Ops III* Zombies on ARM64 Android using your own Steam files. Open Ops 3 runs the original Zombies menus and solo matches on handhelds including the AYN Odin 3 and AYN Thor.

## Setup

You’ll need Android 10 or later, an ARM64 device, a controller and about 30 GB of free space for one map. Allow more space for additional maps. The APK includes no game files.

1. Install **OpenOps3.apk**. Open **Game files** and choose `CoDBlkOps3_Exe` from your Mac Steam copy.
2. Choose the `zone` folder from your Windows Steam installation and select the Zombies maps you own. The `video` folder is optional.
3. On Odin 3 and Thor, open **Options → Driver** and select the included Turnip build for Adreno 7xx and 8xx.
4. Select **Play**, then choose Zombies and a map. In the launcher, use the **D-pad** to move, **A** to select, **B** to go back and **Start** to launch from Home.

## Updating

Close the game and select **Update app** on the main menu or initial setup screen. Choose **Download** and allow installs from Open Ops 3 if Android asks. The launcher checks the APK and its signing certificate before Android prompts you to install it.

If your version has no **Update app** button, install the APK above over your current copy. Keep Open Ops 3 installed to preserve your files, settings and saves.

## Maps and Workshop

Solo maps include Shadows of Evil, Der Eisendrache, Nacht der Untoten, Verrückt, Shi No Numa, Kino der Toten, Ascension, Shangri-La, Moon and Origins. Performance varies by map and device. Heavier maps can fall below 60 FPS on the Thor.

1. Open **Maps and Workshop** and sign in to the Steam account that owns Black Ops III.
2. Choose a map or mod. Select **Download** under its title to install it on this device without subscribing. Choose **Subscribe** if you also want it in your Steam subscriptions.
3. Restart the game after installing a map. Workshop compatibility varies by item.

**Workshop map requirements** include files from both **Der Eisendrache** and **Zombies Chronicles**. Leave at least 4 GB free after the download.

If your licence shows **Unconfirmed**, check the **Account** tab. Select **Check Steam licence again** or retry **Download**. The launcher checks your Steam library if the initial licence information is incomplete. Steam must confirm direct ownership. Family-shared copies don’t qualify.

## Launcher options

| Where | What you can do |
| --- | --- |
| **Options → Display** | Set the animated OPIII background to Moving, Still, or Plain. Add a **Play OPIII** shortcut on supported Android launchers. |
| **Options → Driver** | Browse driver releases and download a ZIP from GitHub. Select it after download. |
| **Options → Maps** | Choose a graphics preset for each installed Zombies map. Frame rate, 3D resolution, and settings that require a restart remain global. |
| **Options → Controls** | Swap gamepad buttons in pairs and exchange the left and right triggers. |
| **Options → Saves** | Export local player data to a ZIP, restore a backup, or undo the last restore. |
| **Options → Storage** | See disk usage by category and map. Check listed game files and repair them with verified replacements from your own copy. |

If a map is missing, check **Game files** for imports and **Options → Storage** for verification and repair. If the game stops, the launcher can show the last error and **Options → Advanced** has the log.

## BO3Z source

GitHub’s source archives contain the separate Shadows of Evil prototype for Android and Linux. For the Android launcher, download **OpenOps3.apk** above. Its controls, file requirements and build steps are documented separately. [Prototype guide](https://github.com/Maddex712/Open-Ops-3/blob/b55bf0cfa514c372b6534b86b828161d019cfc50/README.md#what-you-need) · [Developer build guide](TESTING.md)
