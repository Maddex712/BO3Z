# BO3Z

BO3Z is an experimental native C++ port targeting the AYN Thor. It reads assets from a local Black Ops III Steam installation. Development is limited to solo Zombies.

**Shadows of Evil • Solo survival in the starting alley • Android ARM64 and PC**

[Progress log](PROGRESS.md) · [Build and test](TESTING.md) · [Next milestone](#next-milestone)

Start with the Bloodhound, survive successive waves, earn points and pick up the RK5 from the wall beyond the truck. Android launches directly into the solo prototype. Choose your prepared folder once, then press **Start**. See [Android setup and controls](TESTING.md#android-builds-on-windows) or [PC setup](TESTING.md#shadows-of-evil-viewer).

The map, characters, weapons, animations, HUD images, typeface and sound clips come from the player's Steam files. The engine supplies the lighting, HUD layout, movement, combat and navigation. Original game scripts do not execute. The APK contains no game data and requests no network access.

**Testing is PC-only so far.** The Android game runs in a PC emulator. Physical Thor controls, frame rate, thermals and memory use have yet to be measured.

## What works

| Area | Latest evidence |
| --- | --- |
| Shadows of Evil | Verified bounds for 12,659 surfaces and rendered six camera views on PC |
| Solo | A scripted input run cleared rounds 1 and 2. Other runs exercised death, restart, the wall buy, reloading and switching weapons |
| Movement | Jumped and landed at all four spawns, tested 16 walking routes and checked stops at the wall, storefront and truck |
| Props | 4,618 of 5,033 placements within 1,250 map units of the first spawn passed the current checks |
| Materials and lighting | 581 uploaded textures, directional shadows and shadows from nearby street lights |
| Package lookup | All 218,992 primary XPAK references resolved across the 10 installed maps |
| Graphics | 30 sampled texture draws checked against decoded pixels and 30 rigid mesh samples drawn at two angles on desktop GLES |
| Scripts | Both client and server include graphs load for every tested map |
| ARM64 | The Android NDK CPU test under QEMU matched the desktop counts and sampled data fingerprints |
| Android | The x86_64 PC emulator opened the local folder, loaded the alley and ran solo gameplay with Android gamepad key events |
| Animation and sound | Twelve XAnim clips drive enemies and first-person weapons. The mixer reads FLAC clips from the Zombies bank and uses animation events for reload sounds |

## Next milestone

Extend navigation past the starting alley, stream props and collision, and connect the barricades and doors to map logic. The rest of the map, quests, perks and special enemies are outside the current playable area. Lighting is approximate, some textures are missing, and some poses and weapon attachments can clip. PC tests give no indication of Thor performance.

## Source guide

- [Archive reader](native/zone.cpp) reads fastfile directories and finds shared XPAK objects.
- [World loader](native/world.cpp) checks map geometry and reconstructs nearby placements.
- [Character movement](native/walk.cpp) handles ground contact, wall sliding, steps and jumps.
- [Solo simulation](native/solo.cpp) handles pursuit, combat, points and round progression.
- [Actor renderer](native/actors.cpp) poses the character and weapon meshes.
- [Scene renderer](native/scene.cpp) draws the map, prop materials and shadows with OpenGL ES 3.
- [Script reader](native/scripts.cpp) validates v1c metadata and follows includes in memory.
- [GLES preview](native/draw.cpp) draws the selected mesh or decoded texture.
- [Steam asset reader](native/retail.cpp) decodes animation tracks, sound events, HUD images, the font and the sound bank directory.
- [Android activity](android/Play.java) handles folder selection, gamepad input, sound and display.
- [Android runtime](native/play.cpp) connects Android to the same simulation and renderer as the desktop viewer.
- [Local preparation tool](prepare.py) stages a smaller game folder for Android.
- [PC integration test](tests/steam.cpp) measures the local installation without changing it.

Keep Steam files, screenshots of game assets, generated binaries, signing material and personal paths out of this repository. The bundled [LZ4](third_party/lz4/LICENSE) and [bcdec](third_party/bcdec.h) sources retain their upstream notices.
