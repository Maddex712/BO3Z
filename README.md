# BO3Z · Shadows of Evil

Play solo Zombies with a native C++ runtime for Android ARM64 and Linux. BO3Z uses the map, models, animations and sounds from your own Steam installation of *Call of Duty: Black Ops III*. It runs offline and targets the AYN Thor.

**This is a playable prototype.** Survive waves, earn points, buy the RK5, open gates and collect power-ups. Become the Beast to reach the Summoning Key, grapple onto the Junction balcony, power Quick Revive and open five mechanical staircases. Complete the magician’s and detective’s rituals to collect two Gateworms.

The Footlight and Waterfront rituals are unfinished. Pack-a-Punch, the Mystery Box, most perks and some enemies are missing. The sacrifices use their original animations. Some ritual effects are missing. Some electrical boxes respond to shocks without powering a device. Some routes have gaps in collision, some materials lack textures and lighting is approximate. Physical Thor performance and controls are unverified.

[Download source](https://github.com/Maddex712/BO3Z/archive/refs/heads/main.zip) · [Build guide](TESTING.md) · [Controls](#controls) · [First match](#first-match)

## Current work: the original game on Android

*December 24, 2026.* Work on the prototype below is paused. The focus is now a static recompilation: the Mac version of Black Ops III from the owner's Steam copy is converted ahead of time into native ARM64 code, and the parts that belong to macOS are replaced with Android ones. It builds on the MIT-licensed bo3mac project and uses DXVK for graphics. The app is called Open Ops 3.

**Running on the AYN Thor**

- All ten zombies maps in the owner's copy load from the game's own menus and play with correct colors: Shadows of Evil, Der Eisendrache, Nacht der Untoten, Verrückt, Shi No Numa, Kino der Toten, Ascension, Shangri-La, Moon and Origins.
- Frame rates at 1920x1080 output with the 3D scene at 80 % (1536x864), limited to 60, standing still with zombies attacking, after the first minute or two:

| Map | Frames per second |
| --- | --- |
| Nacht der Untoten | about 60 |
| Ascension | about 60 |
| Kino der Toten | 54 to 55 |
| Moon | 50 to 53 |
| Verrückt | 47 to 55, dips to 38 |
| Der Eisendrache | 45 to 48 |
| Shi No Numa | 40 to 51 |
| Origins | 38 to 46 |
| Shangri-La | 36 to 44 |
| Shadows of Evil | 32 to 43 |

- Every map is slower right after it starts, 22 to 34 on the big ones, and a hot device slows down further.
- The big maps are limited by the processor, not the graphics chip. That is the next speed work.

**First run on the AYN Odin 3**

- Kino der Toten starts and draws correctly. It ran at 104 to 108 frames per second over half a minute with the frame rate limit raised. No other map has been tried there yet.
- The Turnip graphics driver needed a small fix, because this device describes its screen buffers in a newer way.

**In the app**

- Setup for the owner's game files, and options for display, graphics, driver, controls and sound.
- A Steam page that signs in by QR code and fetches owned maps and Workshop items. It is built and passes its tests on a PC, but nobody has signed in with it yet.

**Not tested yet:** long sessions, high rounds, running through whole maps, playing with other people, and sound judged by ear on every map.

There is nothing to download for this version. The converted engine is made from the game's own program, so neither it nor any game file is in this repository. Everything from here on describes the earlier prototype, whose source is in this repository.

## What you need

- The English Steam version of Black Ops III with Zombies installed. The loader supports build `24784313`. Other revisions may fail to load.
- **Android** requires Android 10 or later, OpenGL ES 3.0, a controller and about 4 GB free for the prepared game folder. Use the ARM64 build on a handheld or the x86_64 build in a PC emulator.
- **Desktop** requires Linux or WSLg, a mouse and keyboard, and the [desktop build tools](TESTING.md#shadows-of-evil-viewer).

The download contains source code. Build the app locally and keep your game data private.

## Setup

**Updating an older prepared folder?** Run [prepare.py](TESTING.md#prepare-the-local-game-directory) again with a new output folder to include the shared textures for the lawyer and the detective’s partner. Players using the full Steam `zone` directory can keep using it.

### Android

1. [Build the APK on Windows](TESTING.md#android-builds-on-windows). Install the APK for your processor.
2. [Prepare the game folder](TESTING.md#prepare-the-local-game-directory) from Steam's `zone` directory. Copy the entire resulting `BO3Z-Zone` folder into Documents on Android.
3. Open BO3Z, choose `BO3Z-Zone` and grant folder access. Press **Start** when the map appears. Use **Select** to choose a different folder.

### Desktop

From the extracted repository, run the following in Bash with your installation path. The first launch compiles the viewer.

```bash
bash tests/viewer.sh "/path/to/Call of Duty Black Ops III/zone"
```

Click or press **Enter** to start. The desktop viewer also accepts a prepared `BO3Z-Zone` folder.

## First match

**Starting Alley** begins with the Bloodhound and 500 points. Face the chalk outline on the right wall beyond the truck to buy the RK5. Earn 750 points to open the first gate into Junction. Walk over glowing drops to collect Max Ammo, Double Points, Insta-Kill or Nuke.

**Quick Revive** — Use the basin on the left of the alley to become the Beast. Turn right toward the yellow electrical box beside the blue machine. Aim at the box and press **RT** or **left click** when you see **Shock**. Its light turns green. Press **X** or **E** to return to your body, then walk to the blue machine to buy Quick Revive for 500 points. Power stays on until the match ends.

**Summoning Key** — While you’re the Beast, melee the chained crate on the truck. Return to your body, walk back to the truck and interact with the floating key. You start with three transformations. Each lasts up to 25 seconds. You recover one charge per round and can use each basin once per round.

**Junction grapple** — Cross the open gate as the Beast, turn back toward the alley and look up at the gargoyle beside the fire escape. Press **LT** or **right click** when the hook appears. If the pull cannot clear the railing, back away and try again.

**Magician’s stairs** — From the balcony, climb both flights of the fire escape. Go through the magician’s room and follow the upper passage back toward Starting Alley. Shock the yellow box at the foot of the far steps. Return to your body, turn toward the back of the alley and wait for the metal steps to rise before climbing.

**Fountain Pen** — As the Beast, cross into Junction and follow the right side of the street. Shock the yellow box at the crane base. The crane keeps moving if you leave, so you can turn back and grapple to the balcony on the same charge.

**Keeper ambush** — As a human, look down at the open pen case in the broken crate beside the railing. Reload first. Press **X** or **E** to take the pen and watch both sides of the street for two red Keepers. Climb the stairs from Starting Alley, face the candlelit table in the magician’s room and interact again to place the pen.

**Magician’s ritual** — Bring the Summoning Key and place the Fountain Pen on the table. Press **X** or **E** again to begin. Stay in the room for 20 seconds and keep moving to avoid the Keepers. If you leave, return before the countdown expires or restart at the table. Wait for the key to return, then face the table and press **X** or **E** to collect the Gateworm.

**Canals** — Use the upper basin, cross the bridge and take the metal stairs down. Shock the yellow power box at the dead end. Double back past the base of the stairs and follow the bend under the bridge to the open grate. Face the crate and press **B** or **V** to smash it. Return to human form and retrace your steps from the basin. Press **X** or **E** to take the Detective Badge, then watch both ends of the canal for Keepers.

**Ruby Rabbit** — From the upper Canals basin, cross the bridge and grapple to the gargoyle above the left balcony. Follow the rear stairs down two floors and shock the yellow box near the front entrance. As a human, climb the new outside stairs and go up one floor inside. Face the ritual table and press **X** or **E** to place the badge. With the Summoning Key, interact again and defend the room for 20 seconds. Watch the balconies and both staircases. Once the key returns, take the Gateworm from the table.

**Practice** — Before starting, choose Junction, Canals, Waterfront, Footlight or Subway to play with gates open. Choose Starting Alley for normal gate prices.

## Controls

| Action | Android gamepad | Desktop |
| --- | --- | --- |
| Start, resume or restart after death | Start | Enter or click |
| Pause | Start | Esc |
| Choose a starting area | D-pad left or right | Left or right arrow |
| Move and look | Left and right sticks | WASD and mouse |
| Sprint and jump | Left stick click and A | Left Shift and Space |
| Aim and shoot | LT and RT | Right and left mouse buttons |
| Reload | X | R |
| Interact, buy, transform or return | X or RB | E |
| Melee | B or right stick click | V |
| Grapple and shock as the Beast | LT and RT | Right and left mouse buttons |
| Switch weapons | Y | Q or mouse wheel |
| Refill reserve ammo for 500 points | LB or D-pad up | B |

On desktop, press **Esc** in a menu to exit. **Tab** from a menu resets the match and opens exploration mode. Press **Tab** again to return.

## Troubleshooting

- **Missing files or sound** — Prepare a new folder from one Steam installation. Keep both `zm_common.all.sabl` and `zm_zod.all.sabl` beside the fastfiles in the prepared folder.
- **Folder moved** — Press Select and choose the folder containing `zm_zod.ff` directly.
- **Slow desktop rendering** — Check the renderer printed at launch. See the [WSLg graphics settings](TESTING.md#shadows-of-evil-viewer) if it shows `llvmpipe`.

BO3Z includes [LZ4](third_party/lz4/LICENSE) and [bcdec](third_party/bcdec.h). No Steam game data is included.
