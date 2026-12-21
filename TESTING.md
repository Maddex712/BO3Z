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

## Android builds on Windows

Use Python 3, a JDK with `javac` on PATH, Android SDK platform 34, build-tools 34.0.0 and NDK 29.0.14206865. Set `BO3Z_SDK` to your SDK directory if it differs from `../.tools/android-sdk`. The builder uses a local Android debug key or creates a development key in the output directory. It verifies the APK signature after signing.

```powershell
python -B build.py --arm-test
python -B build.py --pc-emulator
```

The first command builds the ARM64 APK, standalone probe and a static CPU test. The second puts the x86_64 APK and probe in a separate subdirectory. Neither command installs anything.

## Compare CPUs on the PC

After building with `--arm-test`, use Linux or WSL with `qemu-aarch64` available. Rebuild both sides after editing the native sources.

```bash
BO3Z_QEMU=qemu-aarch64 bash tests/pc.sh "$zone"
```

The desktop test uses a surfaceless GLES context and reads pixels back from Mesa. The ARM64 test uses the same C++ archive and script readers under QEMU without a graphics driver. The script compares each map's counts and a fingerprint of sampled RGBA bytes, vertex positions and triangle indices. Desktop and ARM64 summaries go to `../build/bo3z/linux/`.

## Android emulator smoke test

Use a disposable x86_64 Android emulator on the PC. The last check used API 33 with a limited local fixture under Documents. Open **Choose zone folder**, select that directory, load a map, rotate a model, browse in both directions and toggle textures. Switch to a second map and check the displayed counts. A reduced fixture will show missing shared references. Remove the fixture after the test.

`probe.py` is a separate device utility. Leave it out of PC-only sessions. The automated PC tests always supply a host probe.
