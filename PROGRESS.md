# Progress log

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
