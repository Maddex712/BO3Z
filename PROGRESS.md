# Progress log

## 2026-12-20 • Truck bed and ambient shading

The truck's rain decal covered the bed with an opaque surface. The loader now treats the rain shell as an overlay and skips it when there is no usable color map. This removes 10,332 extra triangle instances from the opaque pass across the map. The rain effect itself still needs a shader.

The renderer now samples 119 additional occlusion maps alongside the base color or mask. These affect ambient light and leave direct lamps alone. Mask and occlusion textures use one channel on the GPU. The loader also preserves secondary tints when it resolves a mask by name. Android and desktop both completed the key pickup with these changes. Some materials, including the truck's wooden side boards, still lack detail.

The current animation count is 19 distinct source clips. Both Beast arms share the raise, sprint and lunge clips. The Android startup log now reports the loaded HUD and scene texture counts.

## 2026-12-20 • Beast Mode and the Summoning Key

**The opening alley quest now works on desktop and in the PC Android emulator.** The player can transform at the basin, smash the chained crate on the truck, return to the starting spot and collect the Summoning Key. The Android gamepad run ended with 100 HP, two charges and 8/32 ammo.

- Startup executes 2,076 instructions. The interpreter runs the initial player assignments in `_zm_altbody_beast.gsc` up to the first thread launch, four functions that spend or replenish mana and charges, and the key hide and reveal functions in `zm_zod_quest.gsc`. Native code schedules the 25-second timer, handles combat and return, and records the pickup. The rest of the quest and Beast threads are incomplete.
- The loader finds 15 basins. Solo starts with three charges and restores one per round up to three. A spent basin stays inactive until the next round. Smashing the crate removes the crate and chains from drawing, collision and shadows. Restart restores both objects. The desktop start and restart frames matched pixel for pixel.
- Support for long animation clips lets both Beast arms use their 358-frame idles. The renderer also plays the key's original idle animation. The key glow is approximate and arm poses can clip. The emulator loaded all 31 sound clips, including four from the map bank. Add `snd/all/zm_zod.all.sabl` beside the common bank in older prepared folders.
- The desktop run tested pause, rejected an electric attack on the crate and completed the melee route. CPU tests exercised the automatic return after 1,500 ticks. ARM64 under QEMU matched desktop counts and sampled fingerprints. Testing remains PC-only. Grappling, switches and rituals are still missing.

## 2026-12-20 • Four collectible power-ups, round tallies and lighting

**The desktop solo run earned its first drop in round three.** The player started with 500 points, reached 2,600 through 21 kills, paused, resumed and walked over the drop. Separate runs collected Nuke and Insta-Kill. The two-gate Canals route still passed using points from combat.

- Startup now executes 2,039 instructions. The interpreter runs the shared power-up variable declarations in `zm_patch.ff` and the four registration exports in `zm_zod_patch.ff`. These supply model names, callback identifiers, the 2,000-point increment, the four-drop round cap and 30-second effect durations. The shared startup stops before FX setup. Native code handles the score threshold, randomized bag, collection and effects. The original score monitor and full effect handlers still need to run.
- The four rotating meshes and their occlusion textures come from the map. The gold material and green lighting use approximate shaders. The round HUD now stacks the individual tally strokes through round five. Tests check both reserve pools for Max Ammo, overlapping timers, doubled melee and Nuke points, Insta-Kill against a high-health target, expiry, pause and reset.
- The renderer uses 1,364 scene textures. A model-level fallback now finds the Beast basin atlas across multiple parts. Other variants include the weathered teak spelling in the image directory, baskets, a broom and scissor gates. The loader finds 45 neon and 23 other emissive material bindings. Triangle instances with a color, mask or occlusion map rose from 31,566,823 to 31,860,983 of 36,327,555. Those counts include inferred variants. Some buildings and props remain untextured.
- The PC Android emulator loaded 27 sound clips, fired, reloaded to 8/31 and paused. The desktop run also tested walking, jumping, the RK5, Quick Revive, gate purchases, five district starts and restart. Both APK signatures verified. These runs do not measure physical Thor performance. Older prepared folders need the matching `zm_patch.ff` from the same installation.

## 2026-12-20 • District script continuations, Quick Revive and earned gate purchases

**One continuous PC test now earns both entry fees.** It starts with 500 points, reaches round 3 with 14 kills and 1,780 points, pays 750 at Junction and 1,000 at Canals and crosses the second gate with 30 points. A separate attempt with 500 still fails at the first gate.

- The interpreter keeps the suspended helper and caller frames for each district. Gate purchases resume the original bytecode, including the secondary flag query, array construction, wait for both connections and the final field assignment. Tests cover flags set early, interrupts, unrelated events, repeated events and fresh matches. The host supplies flag events and interprets an endon as unwinding the helper. More of the shared script runtime is still needed.
- Quick Revive uses the map entity, three mesh parts, original color maps, four HUD images and two revive clips. The original perk price export returns 500 with a solo host binding. Buying, the five-second recovery, crowd retreat, two seconds of protection and a three-use limit are native approximations. The machine stays visible after the limit. The original drinking and downed weapon sequences are missing.
- The starting alley's path rebuild caused 190 ms and 148 ms stalls on a 470-step desktop simulation probe. Pursuit now uses the old grid while the replacement expands seven cells per tick. The same probe measured 16.4 ms worst after the change. In the separate 480-step round-three run the simulation took 8.32 ms at the 99th percentile and 9.73 ms worst. These are simulation times without drawing. Street lights retain shadow atlas rows, and the shadow pass reuses its program and framebuffer.
- Both Android APKs built and verified. The x86_64 PC emulator loaded 21 sounds, walked to the machine, paid with X, recovered to 100 HP, fired and eventually died. The desktop test also paused mid-recovery and restarted after death. The ten-map desktop and emulated ARM64 CPU checks matched. The physical Thor remains untested.

## 2026-12-20 • Map startup scripts and district play

**The solo test walks from the starting alley through Junction into Canals.** The game no longer sends the player back to the alley after four seconds. The two gates use the map's interaction points, costs, scissor gate mesh and connection flags. The test checks that the first gate stays closed at 500 points, then grants the exact prices of 750 and 1,000 points to isolate each purchase from scoring. A separate combat run reached round 3 with 14 kills.

- A bounded interpreter runs selected GSC and CSC exports from the player's map patch. It handles local variables, entity lookups, array iteration, branches and a subset of function and thread calls. The run executed 1,817 instructions, registered 159 directed links and 23 trigger pairs, enumerated four district entities and reached three gate waits. Startup signals zone readiness through a native binding. Gate purchases update the native graph. The VM records the waits but cannot resume those threads yet. The [PC v1c opcode reference](https://github.com/ate47/atian-cod-tools/blob/main/src/core/acts/tools/gsc/opcodes/gsc_opcodes_t7_1c.hpp) helped identify instructions.
- Read 62 player volumes, 119 spawn markers and 15 door triggers. The local navigation grid follows the player. Practice starts use nearby connected floors with gates open. Movement and enemy attacks passed at Junction, Canals, Waterfront, Footlight and Subway. These starts do not establish continuous access to every area.
- Expanded prop coverage to 59,063 of 63,640 placements. Collision caches detailed nearby props in tiles. A large origin-relative brush created a false wall across Junction. The loader excludes the inferred inline model range from static collision until those models have entity transforms. Some objects still lack collision.
- Added mask blending, occlusion shading, brick variants, 45 materials with neon emission maps and fixture glass lighting. The renderer refreshes nearby lights and shadows as the player moves. It reads eight omni lights and 105 candle or fire positions. Exposure, effect light intensity and falloff remain approximate. About 87% of drawable triangle instances have a color, mask or occlusion binding. This metric includes inferred variants and does not measure visual correctness.
- Built signed ARM64 and x86_64 APKs. In the PC Android emulator, gamepad input selected Junction and restarted in Canals after death. Enemies attacked in both. No physical device was used. Existing prepared folders need the matching Steam `zm_zod_patch.ff`.

## 2026-12-20 • Android solo and original Steam animations

**The Android launcher now opens solo Shadows of Evil.** The ARM64 and x86_64 APKs use the same C++ simulation and renderer. [Build, local game preparation and controls](TESTING.md#android-builds-on-windows)

- Decoded two walks, an attack and a death from the Zombies fastfile. The 105-joint enemy skeleton drives the mesh and the head target. The Detective's 110-joint hand skeleton uses the original first-person tracks for the Bloodhound and RK5. The two weapons have separate joint palettes for moving parts.
- Read the packed vertex normals for world surfaces, props, weapons and characters. Skinning rotates normals with their vertices. Lighting, exposure, attachment placement, aiming offsets and animation timing still need work.
- Read 19 HUD textures and the Refrigerator Deluxe typeface from the game. The layout and menu are native. The sound bank supplies 19 FLAC clips. Reload sound events come from the weapon animation tracks. The Bloodhound currently uses the shared pistol decay sound. Unmapped events, including the round cue, remain silent.
- Staged local assets for PC testing with 27,779 unique stream references. The APK and public repository contain no game data.

### Checks on PC

The Android API 33 emulator loaded the saved folder and rendered the starting alley. Injected gamepad key events exercised starting, firing, reloading, pausing, resuming and restarting. The player moved down the street, took damage and died. Android reported success for all 19 sound loads. No audible output or physical controls were tested.

The desktop solo test reached round 3 with 14 kills. The desktop and ARM64 CPU runs matched on all ten installed Zombies maps, including 54,488 actor vertices, 579 decoded poses and 19 HUD images on Shadows of Evil. Both CPU tests checked the reload event sequence and a lethal attack followed by a reset. The walking routes and truck approach passed.

Testing remains on PC. Original scripts, the complete map and exact gameplay balance are still pending. The earlier asset-inspector, procedural animation and synthesized audio notes below describe older builds.

## 2026-12-20 • First playable solo rounds on PC

**Shadows of Evil now opens at a solo start screen.** Survive in the starting alley with the Bloodhound, buy the RK5 from the chalk outline on the right wall beyond the truck, or use Tab from a menu to explore. The prototype runs locally in C++ with SDL2 and OpenGL ES 3. [Setup and controls](TESTING.md#shadows-of-evil-viewer)

### What comes from the Steam installation

- The local map supplies the environment, initial player positions, four enemy entrance markers and the burst pistol purchase location. The geometry and images for two bodies, two heads, first-person hands, the Bloodhound, the RK5 and the chalk outline come from local map and shared packages. The seven models contain 52,291 vertices.
- The renderer uses the original skin weights for the zombie bodies. New procedural poses animate walking, swiping, flinching, falling, aiming and reloading. Several material assignments are inferred. The hands and fallen bodies can intersect other geometry.

### What the prototype implements

- A 60 Hz simulation handles hits, headshots, melee, points, ammo, reloading, buying and switching weapons, damage, recovery, round transitions and restarting. Shot traces test the collision geometry. Sound cues are synthesized locally.
- Enemies follow a shortest path to the player on an alley grid. The four markers behind the barricades project to three distinct reachable entry points. Moving beyond the grid for four seconds returns the player to the spawn.
- The original scripts, animations, sound banks and exact round balance are still missing. Doors, the wider districts, quests, perks and special enemies remain future work. Only PC has the interactive match. The Android app remains an asset inspector.

### PC verification

The hidden-window test used normal input commands to finish two rounds with 14 kills and enter round 3. Separate routes tested pause and resume, an idle death, pursuit after moving and jumping, restart, emptying and reloading the cylinder, buying ammo, walking to the RK5 wall, firing a three-shot burst and switching both ways. SDL event injection checked the menu, mouse look, firing, jumping, reloading and pausing. The test used dummy audio for the mixer. Audible output and physical input have not been evaluated.

Three 120-frame samples of the combat view averaged 53.0, 48.5 and 61.3 FPS at 1280 × 720 in hidden WSLg windows on an RTX 5090. The second ran during other checks. These short samples do not establish sustained performance. The desktop and emulated ARM64 CPU tests agreed on the geometry fingerprint including the actor vertices, skin weights and indices. The 16 walking routes, truck approach and all ten Zombies archive checks passed.

## 2026-12-20 • Walking the Shadows of Evil starting alley

The PC viewer now starts on foot. A 120 Hz movement loop handles gravity, sliding, steps, jumps and head clearance. The loader reads 56,833 collision brushes and 467,002 points. It accepts 33,609 vertical prisms whose upper and lower outlines and bounds agree. The solid and player clip flags are inferred. The walker also checks triangles from the static map and selected props.

Prop submeshes now use material references for their level of detail. The loader follows shared color slots when name matches agree and uses some approximate texture variants. The truck body fits inside its placement bounds but falls short of one edge. Allowing a contained mesh with sufficient extent on every axis restored it. The viewer loads 4,618 of 5,033 nearby placements and uploads 581 textures, up from 296. Of 3,785,632 drawable triangle instances, 2,165,530 have a texture binding. This count includes approximate matches and says nothing about the percentage of the screen covered.

The renderer casts directional shadows and builds shadow maps for up to 12 lamps near spawn. It also uses ambient occlusion, material tints and alpha cutouts. The light colors and intensities are approximations. Original baked lighting, the sky, some storefronts, shared textures and effects remain unresolved.

### PC verification

- All four starts settled on the street, jumped and landed. The 16 walking routes checked the floor, progress down the alley, the south wall and a storefront. A separate diagonal approach checked sliding and stopping at the truck.
- Synthetic tests covered a thin wall, sliding, step height, head clearance, jumping, landing and an unsupported edge. The guard at missing floors can block drops over 90 units. Sloped collision brushes and obstacles outside the starting neighborhood still need work.
- Six GPU captures passed the image variation checks. The launcher verified texture toggling, walking and an identical frame after a spawn reset. A 120-frame walk and jump averaged 65.3 FPS at 1280 × 720 in a hidden WSLg window on an RTX 5090. This short sample measures the viewer only.
- The desktop and emulated ARM64 runs matched on the geometry fingerprint and sample counts. All 218,992 package references across the ten installed Zombies maps resolved. All testing for this update ran on PC.

## 2026-12-20 • Shadows of Evil in world space

**Status** — A free camera now renders the starting alley on PC. Work is limited to Zombies. The Android app remains the asset inspector.

The loader reads the retail map's position, attribute and index streams separately. Each surface supplies a byte offset into the position stream and another into the attribute stream. Adding the correct base vertex to each local triangle index produced exact minimum and maximum bounds for all 12,659 surfaces. The fixed world contains 12,600 of those surfaces and 1,417,655 triangles. The remaining 59 surfaces need separate transforms.

The map contains four initial spawn points. The preview camera starts 60 units above the first. The loader reads 63,672 placement records and selects 5,033 within 1,250 units of that spawn. It resolves a subset of the model directory and shared LOD references, checks submesh ranges and compares transformed model bounds against the placement. 4,617 instances passed and 416 were skipped.

### PC verification

- The Linux OpenGL ES viewer rendered six 1280 × 720 views with Mesa llvmpipe. The street, arch, lamps, gates, crates, debris and parts of vehicles are visible. The capture test checks for variation across each frame and between views.
- A separate hidden-window run verified that toggling textures and moving the camera changed the image. Returning to the same spawn reproduced the original pixels.
- The NDK ARM64 CPU test under QEMU and the desktop run agreed on the geometry fingerprint and placement counts. The other nine installed Zombies maps retained their archive and sample checks.

### Open problems

- The tested zone revision uses fixed table offsets. Other revisions and maps need separate verification.
- Of 569 world materials, 139 resolved via inline color slots. Another 100 used name matches and 56 used variant names. The remaining 274 have no color match. The renderer uses neutral shading or omits unsupported overlays. Most prop materials still need per-surface texture bindings.
- Lighting uses a preview shader, fixture locations and screen-space ambient occlusion. Original baked lighting, sky, reflections and effects are missing. Some windows, storefronts and vehicles have visible holes.
- Prop loading covers the spawn neighborhood. Stream the appropriate placements as the camera moves and resolve the remaining model references before treating distant views as representative.
- Collision, player simulation, script execution and Zombies rounds remain unimplemented.

## 2026-12-20 • Native archive and rendering tests

**Status** — Asset Lab 0.2-dev. PC-only verification with Steam build 24784313. No gameplay or physical-device verification in this pass.

The key finding was that a map's XPAK can reference data stored in other packages. Indexing the full folder by object key and preferring the selected map's own payload resolved every primary reference on this installation. A missing count with a partial folder can indicate absent shared files.

### Full installation

Scanned 68 fastfile directories and 104 XPAKs. The 218,992 references below include shared objects counted once per reference. The texture and mesh columns count candidates in the package metadata. Only three textures and three supported rigid meshes per map were sampled for rendering. Samples can repeat across maps.

| Map | References | Missing | Textures | Mesh entries | Server modules | Client modules |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `zm_asylum` | 18832 | 0 | 11896 | 6904 | 382 | 240 |
| `zm_castle` | 29348 | 0 | 18250 | 11059 | 423 | 272 |
| `zm_cosmodrome` | 23115 | 0 | 15128 | 7968 | 394 | 243 |
| `zm_moon` | 24221 | 0 | 16132 | 8057 | 414 | 248 |
| `zm_prototype` | 12606 | 0 | 7210 | 5376 | 383 | 241 |
| `zm_sumpf` | 17581 | 0 | 10710 | 6793 | 385 | 241 |
| `zm_temple` | 19061 | 0 | 11668 | 7338 | 407 | 248 |
| `zm_theater` | 25614 | 0 | 16690 | 8903 | 395 | 246 |
| `zm_tomb` | 20941 | 0 | 12762 | 8131 | 434 | 269 |
| `zm_zod` | 27673 | 0 | 16775 | 10848 | 422 | 268 |

### Verification

- All 19 archive, transfer and rendering checks and six script metadata cases passed on generated data.
- Mesa llvmpipe returned the expected RGBA pixels for all 30 sampled texture draws. All 30 rigid model samples produced visible pixels and changed with rotation.
- The Android NDK ARM64 test under QEMU matched the x86_64 desktop reference counts, script statistics and per-map sample fingerprints.
- An API 33 x86_64 emulator opened a temporary subset for `zm_prototype` and `zm_zod`. Folder selection, map changes, touch rotation, L1/R1 browsing and texture display worked. The temporary data disk was removed after the test.
- The ARM64 APK passed signature verification. Its UI and GPU path remain untested on ARM hardware.

### Known limits

The fastfile reader checks directories and streams script patches. It does not reconstruct the full scene. The rigid mesh parser accepts a subset of single-stream layouts only. It skips skinning and complex surfaces. Materials and world transforms are still missing.

For `zm_zod`, 27,884 of 52,886 import records matched a script export by namespace and name. A symbol match alone cannot establish executable behavior. The code does not implement a VM or bind native engine calls.

### Next checks

1. Identify a small set of placed static objects and verify their source positions, orientation and scale.
2. Match those objects to their materials and verify the same scene in desktop GLES and the Android emulator.
3. Classify unresolved imports and document the engine services required for a local map startup.

For each new entry, record the build, test environment, observed results, limitations and next check. Keep hardware measurements separate from emulation.
