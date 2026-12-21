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

On Linux or WSLg, install the SDL2, SDL2_mixer, FreeType and libpng development packages and pkg-config. The first run compiles the viewer. The source folder must include `zm_zod.ff`, `zm_zod_patch.ff`, `zm_patch.ff`, `core_common.ff`, `zm_common.ff`, `en_core_ui.ff`, the corresponding map and core packages, shared streams, `snd/all/zm_common.all.sabl` and `snd/all/zm_zod.all.sabl`. The staged Android folder also works for the viewer. Use the complete installation for `tests/pc.sh`.

```bash
zone="/path/to/Call of Duty Black Ops III/zone"
bash tests/viewer.sh "$zone"
```

Click or press Enter to start. Use WASD and the mouse, hold left Shift to sprint and press Space to jump.

| Solo action | Control |
| --- | --- |
| Fire, aim, reload | Left click, hold right click, R |
| Melee | V |
| Transform at a basin, return to your body or take the revealed Summoning Key | E |
| Beast melee or electric attack | V or left click. Only melee breaks the chained truck crate |
| Buy Quick Revive | Turn right into the gap past the truck in the starting alley. Face the machine and press E with 500 points |
| Open a gate | Face the gate and press E when you have the displayed points |
| Choose a practice start | Left or right arrow before starting or after death |
| Buy the RK5 or refill it | Face the chalk on the right wall beyond the truck and press E |
| Switch weapons after purchase | Q or mouse wheel |
| Buy reserve ammo for the current weapon | B, costs 500 points |
| Pause, resume or exit | Esc pauses. Enter or click resumes. Esc in a menu exits |
| Restart after death | Enter |

Rounds continue while you survive. The default alley start uses paid gates. Junction, Canals, Waterfront, Footlight and Subway practice starts begin fresh matches with gates open. The practice selector lets you test combat locally while work on connecting routes continues. Pressing Tab from a menu resets the match and opens exploration mode. Keys 1 through 4 return to the initial spawns in that mode. F switches to a free camera with Q and E for descent and ascent. T toggles textures. Tab returns to the solo menu.

The local navigation grid and shadow atlas follow the player. Some obstacles still lack collision. A guard prevents movement over gaps with no supporting surface within 90 units below the player, which can also block intentional drops.

```bash
# Test the Summoning Key, combat, earned drops, two gate purchases, the Canals route and five practice starts
SDL_AUDIODRIVER=dummy bash tests/viewer.sh "$zone" --solo-test

# Test four starts, jumps, landings, 16 walking routes and the truck approach without a display
bash tests/viewer.sh "$zone" --walk-test

# Check texture toggling, walking and spawn reset, then time 120 frames in a hidden window
bash tests/viewer.sh "$zone" --smoke

# Six local PNG captures with Mesa software rendering
bash tests/viewer.sh "$zone" ../build/bo3z/linux/zod
```

The solo test walks to the first basin, pauses during the transformation, tries a ranged attack on the crate and breaks it with melee. It checks the return position and the spent basin, walks back to the truck, takes the key and checks restart. The CPU test waits for the automatic return after 1,500 simulation ticks.

The solo test earns more than 2,000 points from combat, pauses with a drop on the ground, resumes and walks into it. Its type varies with the shuffle. Separate tests exercise each callback, including the two reserve ammo pools, doubled melee and Nuke points, effect expiry and restart. The model captures and combined HUD check use explicitly placed drops.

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

The first command produces `../build/bo3z/BO3Z-Solo-arm64.apk`, a standalone probe and a static CPU test. The second command produces a separate x86_64 APK for a PC emulator. Both APKs include the C++ solo simulation and GLES renderer. Neither command installs anything.

### Prepare the local game directory

Use Python 3.9 or later with an English Steam installation of the supported build. Choose a fresh output directory outside Steam and outside the repository. Allow about 4 GB for the prepared files.

```powershell
python -B prepare.py "D:\SteamLibrary\steamapps\common\Call of Duty Black Ops III\zone" "..\build\bo3z\BO3Z-Zone"
```

The script reads the map and shared XPAK indices, copies the required compressed streams into smaller archives and copies six fastfiles, two index packages and both Zombies sound banks. Textures, meshes and audio retain their original encoding. For older folders, check that both `zm_zod_patch.ff` and `zm_patch.ff` are present. Copy any missing files from the same Steam installation, including `snd/all/zm_zod.all.sabl`. Put the sound bank directly beside `zm_common.all.sabl` in the prepared folder. Keep the entire folder private.

On first launch, select the prepared directory in Android's folder picker. The app remembers the read permission. A complete local Steam `zone` directory with seekable files also works as input. Loading and menu text use the Android UI while the scene opens. The match renders at 1280 × 720. The single-screen layout targets the upper display.

| Gamepad | Action |
| --- | --- |
| Start | Start solo, pause, resume or restart after death |
| Left and right sticks | Move and look |
| Left stick click, A | Sprint, jump |
| LT, RT | Aim, fire |
| D-pad left or right | Choose a start before playing or after death |
| X | Interact with the basin, exit Beast Mode, take the key, reload, buy a perk or weapon, or open a gate |
| RB, Y | Interact, switch owned weapons |
| B or right stick click | Melee |
| LB or D-pad up | Refill reserve ammo for 500 points |
| Select | Reopen the folder picker |

The physical controller layout and analog ranges have not been verified on a Thor.

## Compare CPUs on the PC

After building with `--arm-test`, use Linux or WSL with `qemu-aarch64` available. Rebuild both sides after editing the native sources.

```bash
BO3Z_QEMU=qemu-aarch64 bash tests/pc.sh "$zone"
```

The desktop test uses a surfaceless GLES context and reads pixels back from Mesa. The ARM64 CPU test runs under QEMU without a graphics driver. It checks the local model and animation data, spawns enemies, fires and reloads the Bloodhound, checks the ordered reload sound events, waits for a lethal attack and restarts. The script compares counts and fingerprints of the sampled textures, world and actor geometry, HUD images and typeface. Desktop and ARM64 summaries go to `../build/bo3z/linux/`.

## Android emulator smoke test

Use a disposable x86_64 Android emulator on the PC. The latest test used API 33, host graphics and a prepared folder in Documents. Confirm that the folder choice persists on relaunch. Start solo, fire once, reload and verify 8 rounds loaded and 31 in reserve. Pause, resume, move, wait for game over and restart. Verify that health returns to 100 and ammo to 8/32. Check the BO3Z log for 31 successful SoundPool loads. A silent emulator can verify loading only. On a fresh match, walk to the basin on the left, use X, approach the chained crate on the truck, press B, then X to return. Walk back and press X at the key. Confirm the HUD shows the key and restarting clears it. In a new solo run, walk to Quick Revive, press X and check that the score falls to zero. Let zombies down the player, watch the ring and verify that shooting is possible again at 100 HP. The next down without another purchase should end the match.

`probe.py` is a separate device utility. Leave it out of PC-only sessions. The automated PC tests always supply a host probe.
