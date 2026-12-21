# BO3Z

BO3Z is an experimental native Android project for exploring Black Ops III Zombies with a local Steam installation. The long-term target is ARM64 on the AYN Thor.

**0.2-dev • Asset Lab • No playable rounds yet**

[Progress log](PROGRESS.md) · [Build and test](TESTING.md) · [Next milestone](#next-milestone)

The Android app opens a local `zone` folder using the system file picker. Choose a map to view individual rigid meshes and textures. Drag to rotate, use L1 and R1 to browse, or tap **Change map** to switch. The app opens files read-only and needs no network permission. No game data is included.

## What works

| Area | Latest evidence |
| --- | --- |
| Package lookup | All 218,992 primary XPAK references resolved across the 10 installed maps |
| Graphics | 30 sampled texture draws checked against decoded pixels and 30 rigid mesh samples drawn at two angles on desktop GLES |
| Scripts | Both client and server include graphs load for every tested map |
| ARM64 | The Android NDK CPU test under QEMU matched the desktop counts and sampled data fingerprints |
| Android UI | The x86_64 emulator opened a reduced two-map fixture and switched between maps, models and textures |

## Next milestone

Place a verified group of objects at their actual map coordinates and check their material assignments. The current viewer shows isolated models with neutral shading. The project still needs world rendering, collision, script execution, native engine calls, AI and gameplay. No Thor performance or playability conclusions can be drawn from these PC tests.

## Source guide

- [Archive reader](native/zone.cpp) reads fastfile directories and finds shared XPAK objects.
- [Script reader](native/scripts.cpp) validates v1c metadata and follows includes in memory.
- [GLES preview](native/draw.cpp) draws the selected mesh or decoded texture.
- [Android activity](android/Lab.java) manages folder selection, controls and the preview surface.
- [PC integration test](tests/steam.cpp) measures the local installation without changing it.

Keep Steam files, screenshots of game assets, generated binaries, signing material and personal paths out of this repository. The bundled [LZ4](third_party/lz4/LICENSE) and [bcdec](third_party/bcdec.h) sources retain their upstream notices.
