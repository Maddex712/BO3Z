# Build and test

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

On Linux or WSLg, add SDL2, FreeType and libpng development headers, pkg-config, and either fonts-urw-base35 or fonts-dejavu-core. The first run compiles the viewer. Subsequent runs reuse it when its source has not changed. Solo also reads `core_common.ff` and `core_common.xpak` for the burst pistol.

```bash
zone="/path/to/Call of Duty Black Ops III/zone"
bash tests/viewer.sh "$zone"
```

Click or press Enter to start. Use WASD and the mouse, hold left Shift to sprint and press Space to jump.

| Solo action | Control |
| --- | --- |
| Fire, aim, reload | Left click, hold right click, R |
| Melee | V |
| Buy the RK5 or refill it | Face the chalk on the right wall beyond the truck and press E |
| Switch weapons after purchase | Q or mouse wheel |
| Buy reserve ammo for the current weapon | B, costs 500 points |
| Pause, resume or exit | Esc pauses. Enter or click resumes. Esc in a menu exits |
| Restart after death | Enter |

Rounds continue while you survive. Moving outside the alley for four seconds returns you to spawn. Pressing Tab from a menu resets the match and opens exploration mode. Keys 1 through 4 return to the initial spawns in that mode. F switches to a free camera with Q and E for descent and ascent. T toggles textures. Tab returns to the solo menu.

Props and local shadows stay anchored to the first spawn. Some obstacles still lack collision. A guard prevents movement over gaps with no supporting surface within 90 units below the player, which can also block intentional drops.

```bash
# Test solo combat, weapons, death, restart and SDL events in a hidden window
SDL_AUDIODRIVER=dummy bash tests/viewer.sh "$zone" --solo-test

# Test four starts, jumps, landings, 16 walking routes and the truck approach without a display
bash tests/viewer.sh "$zone" --walk-test

# Check texture toggling, walking and spawn reset, then time 120 frames in a hidden window
bash tests/viewer.sh "$zone" --smoke

# Six local PNG captures with Mesa software rendering
bash tests/viewer.sh "$zone" ../build/bo3z/linux/zod
```

Use a dedicated output directory. The capture run replaces view0.png through view5.png in it. Setting `BO3Z_SOLO_CAPTURE` to a dedicated directory also saves named frames during `--solo-test`. Keep captured game imagery local.

Check the renderer name printed at startup. If WSLg selects llvmpipe on an NVIDIA system with Mesa's D3D12 driver installed, the following settings were used for the GPU test.

```bash
MESA_D3D12_DEFAULT_ADAPTER_NAME=NVIDIA GALLIUM_DRIVER=d3d12 \
MESA_LOADER_DRIVER_OVERRIDE=d3d12 LD_LIBRARY_PATH=/usr/lib/wsl/lib \
bash tests/viewer.sh "$zone" --smoke
```

## Android builds on Windows

Use Python 3, a JDK with `javac` on PATH, Android SDK platform 34, build-tools 34.0.0 and NDK 29.0.14206865. Set `BO3Z_SDK` to your SDK directory if it differs from `../.tools/android-sdk`. The builder uses a local Android debug key or creates a development key in the output directory. It verifies the APK signature after signing.

```powershell
python -B build.py --arm-test
python -B build.py --pc-emulator
```

The first command builds the ARM64 Asset Lab APK, standalone probe and a static CPU test. The CPU test loads the map and actors. The NDK also compiles the solo simulation and renderer. The interactive match currently runs only on PC. The second command puts the x86_64 APK and probe in a separate subdirectory. Neither command installs anything.

## Compare CPUs on the PC

After building with `--arm-test`, use Linux or WSL with `qemu-aarch64` available. Rebuild both sides after editing the native sources.

```bash
BO3Z_QEMU=qemu-aarch64 bash tests/pc.sh "$zone"
```

The desktop test uses a surfaceless GLES context and reads pixels back from Mesa. The ARM64 test uses the same C++ archive and script readers under QEMU without a graphics driver. The script compares each map's counts and a fingerprint of sampled RGBA bytes, vertex positions and triangle indices. Desktop and ARM64 summaries go to `../build/bo3z/linux/`.

## Android emulator smoke test

Use a disposable x86_64 Android emulator on the PC. The last check used API 33 with a limited local fixture under Documents. Open **Choose zone folder**, select that directory, load a map, rotate a model, browse in both directions and toggle textures. Switch to a second map and check the displayed counts. A reduced fixture will show missing shared references. Remove the fixture after the test.

`probe.py` is a separate device utility. Leave it out of PC-only sessions. The automated PC tests always supply a host probe.
