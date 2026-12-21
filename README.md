# BO3Z

BO3Z is an experimental native C++ project for Black Ops III Zombies. It reads a local Steam installation. The first playable build runs on PC. The long-term target is ARM64 on the AYN Thor.

**Shadows of Evil • Solo survival in the starting alley • PC prototype**

[Progress log](PROGRESS.md) · [Build and test](TESTING.md) · [Next milestone](#next-milestone)

Start with the Bloodhound, survive successive waves, earn points and pick up the RK5 from the wall beyond the truck. The map, character meshes, weapon models and textures come from local game files. The movement, combat, navigation, animations and sounds are new implementations. The original game scripts do not execute. See [PC setup and controls](TESTING.md#shadows-of-evil-viewer).

The separate Android Asset Lab 0.2-dev app opens a local `zone` folder using the system file picker. Choose a map to view individual rigid meshes and textures. Drag to rotate, use L1 and R1 to browse, or tap **Change map** to switch. The app opens files read-only and needs no network permission. No game data is included.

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
| Android UI | The x86_64 emulator opened a reduced two-map fixture and switched between maps, models and textures |

## Next milestone

Extend navigation past the starting alley, stream props and collision, and connect the barricades and doors to map logic. The rest of the map, quests, perks and special enemies are outside the current playable area. Lighting is approximate, some textures are missing, and the procedural poses can clip. PC tests give no indication of Thor performance.

## Source guide

- [Archive reader](native/zone.cpp) reads fastfile directories and finds shared XPAK objects.
- [World loader](native/world.cpp) checks map geometry and reconstructs nearby placements.
- [Character movement](native/walk.cpp) handles ground contact, wall sliding, steps and jumps.
- [Solo simulation](native/solo.cpp) handles pursuit, combat, points and round progression.
- [Actor renderer](native/actors.cpp) poses the character and weapon meshes.
- [Scene renderer](native/scene.cpp) draws the map, prop materials and shadows with OpenGL ES 3.
- [Script reader](native/scripts.cpp) validates v1c metadata and follows includes in memory.
- [GLES preview](native/draw.cpp) draws the selected mesh or decoded texture.
- [Android activity](android/Lab.java) manages folder selection, controls and the preview surface.
- [PC integration test](tests/steam.cpp) measures the local installation without changing it.

Keep Steam files, screenshots of game assets, generated binaries, signing material and personal paths out of this repository. The bundled [LZ4](third_party/lz4/LICENSE) and [bcdec](third_party/bcdec.h) sources retain their upstream notices.
