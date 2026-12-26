# Developer guide

Run commands from the repository root. Build output lives in `../build/bo3z` so the checkout stays source-only. Give separate checkouts different parent directories.

## PC tests

Linux or WSL needs Bash, GCC and G++ with C++20 support, Python 3, zlib development headers, EGL, GLES 3 and Mesa software rendering. These commands use the local host and do not invoke adb.

```bash
# Generated data only
bash tests/pc.sh

# Full read-only integration test
zone="/path/to/Call of Duty Black Ops III/zone"
bash tests/pc.sh "$zone"

# Restrict map rendering and script checks to one map
bash tests/pc.sh "$zone" zm_zod
```

The test scans the top level of the supplied folder. Keep the shared XPAKs and the core, Zombies and map patch fastfiles together. An incomplete fixture can show some objects while failing the zero-missing-references check.

## Shadows of Evil viewer

The world loader currently supports the observed Steam build 24784313 version of `zm_zod.ff`. It checks the header, array sizes and bounds before drawing. Other revisions may fail these checks. Keep the complete local Zombies zone folder available, including shared packages.

On Linux or WSLg, install the SDL2, SDL2_mixer, FreeType and libpng development packages and pkg-config. The first run compiles the viewer. The source folder must include `zm_zod.ff`, `zm_zod_patch.ff`, `zm_patch.ff`, `core_common.ff`, `zm_common.ff`, `en_core_ui.ff`, the corresponding map and core packages, shared streams, `snd/all/zm_common.all.sabl` and `snd/all/zm_zod.all.sabl`. The staged Android folder also works for the viewer. Use the complete installation for `tests/pc.sh`.

```bash
zone="/path/to/Call of Duty Black Ops III/zone"
bash tests/viewer.sh "$zone"
```

See [controls and gameplay](https://github.com/Maddex712/Open-Ops-3/blob/b55bf0cfa514c372b6534b86b828161d019cfc50/README.md#controls). In exploration mode, keys 1 through 4 return to the initial spawns. F switches to a free camera with Q and E for descent and ascent. T toggles textures.

### Run desktop checks

```bash
# Exercise Beast Mode, the key, the Junction grapple, combat, gates and practice starts
SDL_AUDIODRIVER=dummy bash tests/viewer.sh "$zone" --solo-test

# Test four starts, jumps, landings, 16 walking routes and the truck approach without a display
bash tests/viewer.sh "$zone" --walk-test

# Check texture toggling, walking and spawn reset, then time 120 frames in a hidden window
bash tests/viewer.sh "$zone" --smoke

# Six local PNG captures with Mesa software rendering
bash tests/viewer.sh "$zone" ../build/bo3z/linux/zod
```

Use a dedicated output directory. The capture run replaces view0.png through view5.png in it. Setting `BO3Z_SOLO_CAPTURE` to a dedicated directory also saves named frames during `--solo-test`. Keep captured game imagery local.

Check the renderer name printed at startup. If WSLg selects llvmpipe on an NVIDIA system with Mesa's D3D12 driver installed, try forcing the hardware driver for this command.

```bash
MESA_D3D12_DEFAULT_ADAPTER_NAME=NVIDIA GALLIUM_DRIVER=d3d12 \
MESA_LOADER_DRIVER_OVERRIDE=d3d12 LD_LIBRARY_PATH=/usr/lib/wsl/lib \
bash tests/viewer.sh "$zone" --smoke
```

## Android builds on Windows

Use Python 3, a JDK with `javac` on PATH, Android SDK platform 34, build-tools 34.0.0 and NDK 29.0.14206865. Set `BO3Z_SDK` to your SDK directory if it differs from `../.tools/android-sdk`. The builder uses a local Android debug key or creates a development key in the output directory. It verifies the APK signature after signing.

```powershell
$env:BO3Z_SDK = "$env:LOCALAPPDATA\Android\Sdk"
python -B build.py
```

The ARM64 APK is written to `../build/bo3z/BO3Z-Solo-arm64.apk`. To also build the static ARM64 CPU test, use `--arm-test`. For a PC Android emulator, build the separate x86_64 APK instead.

```powershell
python -B build.py --pc-emulator
```

The emulator APK is written to `../build/bo3z/x86_64/BO3Z-Solo-x86_64.apk`. The builder leaves installation to you. Keep the same signing key when updating an installed copy.

### Prepare the local game directory

Use Python 3.9 or later with an English Steam installation of the supported build. Choose a fresh output directory outside Steam and outside the repository. Allow about 4 GB for the prepared files.

```powershell
python -B prepare.py "D:\SteamLibrary\steamapps\common\Call of Duty Black Ops III\zone" "..\build\bo3z\BO3Z-Zone"
```

The script reads the map and shared XPAK indices, copies the required compressed streams into smaller archives and copies six fastfiles, two index packages and both Zombies sound banks. Textures, meshes and audio retain their original encoding. If you have an older folder, run the script again into a new directory so it includes the shared clothing, shoe, handcuff and fedora textures for both rituals. Select that directory on the next launch. Keep the entire folder private.

On first launch, select the prepared directory in Android's folder picker. The app remembers the read permission. A complete local Steam `zone` directory with seekable files also works as input. Loading and menu text use the Android UI while the scene opens. The match renders at 1280 × 720. The single-screen layout targets the upper display.

See [controller mappings](https://github.com/Maddex712/Open-Ops-3/blob/b55bf0cfa514c372b6534b86b828161d019cfc50/README.md#controls). To use a keyboard in the Android emulator, move with WASD and look with IJKL.

## Compare CPUs on the PC

After building with `--arm-test`, use Linux or WSL with `qemu-aarch64` available. Rebuild both sides after editing the native sources.

```bash
BO3Z_QEMU=qemu-aarch64 bash tests/pc.sh "$zone"
```

The desktop test uses a surfaceless GLES context and reads pixels back from Mesa. The ARM64 CPU test runs under QEMU without a graphics driver. It checks the local model and animation data, spawns enemies, fires and reloads the Bloodhound, checks the ordered reload sound events, waits for a lethal attack and restarts. The script compares counts and fingerprints of the sampled textures, world and actor geometry, HUD images and typeface. Desktop and ARM64 summaries go to `../build/bo3z/linux/`.

## Android emulator smoke test

Use an x86_64 Android emulator with OpenGL ES 3 and a prepared game folder in Documents. Check that the folder choice persists on relaunch and that the map opens without missing assets. Inspect the `BO3Z` log for sound loading errors.

Try the [first match routes](https://github.com/Maddex712/Open-Ops-3/blob/b55bf0cfa514c372b6534b86b828161d019cfc50/README.md#first-match). Before powering the alley box, check that the machine refuses a purchase without deducting points. After the shock, verify that the dial moves and the hum fades as you leave. Match log entries 23–27 (zero-based) show the high sound bits, grapple index (−1 when inactive), eye height, transformer volume and loop cue. Check that pausing freezes movement and Beast time. After returning to the basin, confirm the original body position and ammo count.

For the Junction crane, pause during the swing and resume. Verify that the case appears after impact and only a human can take it. Android state entry 20 reports 5 for pickup, 6 for placement, 7 for starting the ritual, 8 for taking the Gateworm and 9 for a missing Summoning Key. Entry 22 holds the Summoning Key in bit 0, Fountain Pen in bit 1, magician’s Gateworm in bit 2, Detective Badge in bit 3 and detective’s Gateworm in bit 4. Placing the pen should clear only bit 1. A fresh match should reset the crane and all five bits.

In Canals, use Beast melee at the open grate and pause during the break. Resume and verify that the badge appears after three animation frames. Only a human can take it. Android state entry 20 reports 10 for either action, with the prompt determined by entry 19. Collect the badge before the pen and repeat in reverse order. The two ambushes should each spawn two Keepers in their own district.

For the Ruby Rabbit route, start with the badge at the upper basin. Use the west grapple, descend both rear staircases and shock the switch at the entrance. Return to the basin, enter by the new stairs and walk upstairs to the pedestal. Android entry 20 should report 11. Placing the badge should clear inventory bit 3 and leave the magician’s ritual unchanged. Start with the key, defend the room, then take the second Gateworm. The automated route tests pickup and table access separately. The table run starts at the basin with the badge and supplies the key after checking the missing-key prompt.

Check the magician’s room from both entrances. Entry 28 reports the defense percentage, −1 when idle, −2 during the ending animation or −3 during a failed attempt. Entry 29 reports seconds left to return. Pause during the defense and verify that progress, damage and enemy spawns freeze. After a failure the pen should stay on the table for a retry. After success the key should return and the Gateworm should be collectible once.

Check that the lawyer appears after the key opens. The Gateworm appears briefly before it becomes collectible. Match entries 11, 23 and 30 carry sound events 0–31, 32–63 and 64–95. Entry 31 selects the key or Gateworm loop and reads −1 while silent. Check that the loop stops on pause, failure, pickup and reset. The `BO3Z` log reports the duration in milliseconds for streams that exceed SoundPool’s decoded buffer.

Keep Steam files, extracted data, captures, build outputs, signing keys and personal paths out of the repository.
