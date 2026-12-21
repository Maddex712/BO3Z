# BO3Z

BO3Z is an experimental native C++ port targeting the AYN Thor. It reads assets from a local Black Ops III Steam installation. Development is limited to solo Zombies.

**Shadows of Evil • Solo survival, Beast Mode and the Summoning Key • Android ARM64 and PC**

[Progress log](PROGRESS.md) · [Build and test](TESTING.md) · [Next milestone](#next-milestone)

Start with the Bloodhound, survive successive waves, earn points and pick up the RK5 from the wall beyond the truck. Earn 750 points to open the first gate into Junction. For practice, pick Junction, Canals, Waterfront, Footlight or Subway with the arrow keys or D-pad before starting. Practice starts have open gates. Android launches directly into the solo prototype. Choose your prepared folder once, then press **Start**. See [Android setup and controls](TESTING.md#android-builds-on-windows) or [PC setup](TESTING.md#shadows-of-evil-viewer).

**Try the Summoning Key route.** Approach the basin on the left of the starting alley. Use **E / X** to become the Beast, then approach the chained crate on the truck and use **V / B** to smash it. Use **E / X** to return to your body. Walk back to the truck and use **E / X** to take the key. The first control is keyboard, the second is gamepad.

The map, characters, weapons, animations, HUD images, typeface and sound clips come from the player's Steam files. A small interpreter runs selected original server and client startup exports from `zm_zod_patch.ff`. It also resumes three district threads on gate events, runs Quick Revive’s price function and executes four power-up registrations. The shared `zm_patch.ff` supplies drop settings. The Beast uses player charge and mana functions from the map patch, and the key uses its original hide and reveal scripts. Older prepared folders also need `snd/all/zm_zod.all.sabl` copied into the folder alongside the common sound bank. The resulting zone links and triggers feed the native simulation. Combat, navigation, HUD layout and lighting still use native implementations. The APK contains no game data and requests no network access.

**Testing is PC-only so far.** The Android game runs in a PC emulator. Physical Thor controls, frame rate, thermals and memory use have yet to be measured.

## What works

| Area | Latest evidence |
| --- | --- |
| Shadows of Evil | Verified bounds for 12,659 surfaces and rendered six camera views on PC |
| Solo | A scripted input run cleared rounds 1 and 2. Other runs exercised death, restart, the wall buy, reloading and switching weapons |
| Power-ups | Walk over Max Ammo, Double Points, Insta-Kill and Nuke drops. The two timed effects can overlap. The drop order and effects use native logic |
| Beast Mode | 15 map basins, three initial solo charges and a 25-second timer. The starting alley transformation, melee lock, return and key collection passed on desktop and in the PC Android emulator |
| Quick Revive | Walk to the machine in the starting alley, face it and press E or X with 500 points. Automatic recovery passed on desktop and Android in the PC emulator |
| Movement | Jumped and landed at all four spawns, tested 16 walking routes and checked stops at the wall, storefront and truck |
| Props | 59,063 of 63,640 map placements passed the current checks. Nearby detailed prop collision is cached in tiles |
| Materials and lighting | 1,483 scene textures. Original occlusion maps shade materials alongside color or mask textures. Shadows follow the player. Light sources include street fixtures and 113 map light or effect positions |
| Package lookup | All 218,992 primary XPAK references resolved across the 10 installed maps |
| Graphics | 30 sampled texture draws checked against decoded pixels and 30 rigid mesh samples drawn at two angles on desktop GLES |
| Scripts | Startup executes 2,076 instructions. The interpreter also runs the Beast charge and mana functions and key reveal during play. All three district waits resume in PC tests |
| ARM64 | The Android NDK CPU test under QEMU matched the desktop counts and sampled data fingerprints |
| Android | The x86_64 PC emulator opened the local folder, loaded Junction and ran solo gameplay with Android gamepad key events |
| Animation and sound | 19 distinct XAnim clips drive enemies, first-person weapons, Beast arms and the key. The mixer reads FLAC clips from the common and map banks and uses animation events for reload sounds |

## Next milestone

Extend the script interpreter to more gameplay systems, verify the remaining routes between districts and handle barricades. The alley through Junction into Canals and combat at five separate district starts have PC tests. The Summoning Key route reaches the pickup. Grappling, powering switches, rituals, the Mystery Box, other perks and special enemies still need work. Lighting is approximate, some textures are missing, and some poses and weapon attachments can clip. PC tests give no indication of Thor performance.

## Source guide

- [Archive reader](native/zone.cpp) reads fastfile directories and finds shared XPAK objects.
- [World loader](native/world.cpp) checks map geometry and reconstructs map placements.
- [Character movement](native/walk.cpp) handles ground contact, wall sliding, steps and jumps.
- [Solo simulation](native/solo.cpp) handles pursuit, combat, points and round progression.
- [Actor renderer](native/actors.cpp) poses the character and weapon meshes.
- [Scene renderer](native/scene.cpp) draws the map, prop materials and shadows with OpenGL ES 3.
- [Script interpreter](native/scripts.cpp) validates v1c metadata, resolves includes and executes selected map startup exports.
- [GLES preview](native/draw.cpp) draws the selected mesh or decoded texture.
- [Steam asset reader](native/retail.cpp) decodes animation tracks, sound events, HUD images, the font and the sound bank directory.
- [Android activity](android/Play.java) handles folder selection, gamepad input, sound and display.
- [Android runtime](native/play.cpp) connects Android to the same simulation and renderer as the desktop viewer.
- [Local preparation tool](prepare.py) stages a smaller game folder for Android.
- [PC integration test](tests/steam.cpp) measures the local installation without changing it.

Keep Steam files, screenshots of game assets, generated binaries, signing material and personal paths out of this repository. The bundled [LZ4](third_party/lz4/LICENSE) and [bcdec](third_party/bcdec.h) sources retain their upstream notices.
