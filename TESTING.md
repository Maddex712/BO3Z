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

On Linux or WSLg, add SDL2 and libpng development headers to the PC prerequisites. The first run compiles the viewer. Subsequent runs reuse it when its source has not changed.

```bash
zone="/path/to/Call of Duty Black Ops III/zone"
bash tests/viewer.sh "$zone"
```

Move with WASD, look with the mouse and use Q or E to descend or ascend. Hold left Shift to fly faster. Keys 1 through 4 return to the four initial spawns. T toggles textures and Esc closes the viewer. The camera passes through walls. Prop selection stays anchored to the first spawn.

```bash
# Hidden window on the desktop display
bash tests/viewer.sh "$zone" --smoke

# Six local PNG captures with Mesa software rendering
bash tests/viewer.sh "$zone" ../build/bo3z/linux/zod
```

Use a dedicated output directory. The capture run replaces view0.png through view5.png in it. Keep captured game imagery local.

## Android builds on Windows

Use Python 3, a JDK with `javac` on PATH, Android SDK platform 34, build-tools 34.0.0 and NDK 29.0.14206865. Set `BO3Z_SDK` to your SDK directory if it differs from `../.tools/android-sdk`. The builder uses a local Android debug key or creates a development key in the output directory. It verifies the APK signature after signing.

```powershell
python -B build.py --arm-test
python -B build.py --pc-emulator
```

The first command builds the ARM64 Asset Lab APK, standalone probe and a static CPU test. The world loader is in the CPU test and the scene renderer is compile-checked by the NDK. The interactive world viewer currently runs only on PC. The second command puts the x86_64 APK and probe in a separate subdirectory. Neither command installs anything.

## Compare CPUs on the PC

After building with `--arm-test`, use Linux or WSL with `qemu-aarch64` available. Rebuild both sides after editing the native sources.

```bash
BO3Z_QEMU=qemu-aarch64 bash tests/pc.sh "$zone"
```

The desktop test uses a surfaceless GLES context and reads pixels back from Mesa. The ARM64 test uses the same C++ archive and script readers under QEMU without a graphics driver. The script compares each map's counts and a fingerprint of sampled RGBA bytes, vertex positions and triangle indices. Desktop and ARM64 summaries go to `../build/bo3z/linux/`.

## Android emulator smoke test

Use a disposable x86_64 Android emulator on the PC. The last check used API 33 with a limited local fixture under Documents. Open **Choose zone folder**, select that directory, load a map, rotate a model, browse in both directions and toggle textures. Switch to a second map and check the displayed counts. A reduced fixture will show missing shared references. Remove the fixture after the test.

`probe.py` is a separate device utility. Leave it out of PC-only sessions. The automated PC tests always supply a host probe.
