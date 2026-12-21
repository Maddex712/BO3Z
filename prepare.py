"""Stage a private, read-only subset of a local Steam zone directory for Android."""
import argparse
import contextlib
from pathlib import Path
import shutil
import struct


def tables(source):
    header = source.read(120)
    if header[:4] != b"KAPI" or header[6:8] != b"\x0a\x00":
        raise ValueError("Expected PC XPAK v10")
    return [struct.unpack_from("<Q", header, i)[0] for i in (32, 48, 56, 96, 104, 112)]


DETECTIVE = (b"c_zom_detective_viewhands", b"i_viewarm_zom_zod_detective_main_c",
             b"i_viewarm_zom_zod_detective_watch_c", b"i_c_zom_zod_detective_jacket1_dry_c",
             b"i_c_zom_zod_detective_jacket2_dry_c")


RITUAL = (b"i_c_zom_zod_magician_shoes_c", b"i_c_gen_arm_short_skin_c",
          b"i_c_gen_insidemouth_teeth_c", b"i_c_gen_eye_blue_c",
          b"i_c_zom_zod_detective_pants1_clean_c", b"i_c_zom_zod_detective_pants2_clean_c",
          b"i_the_detective_shoes_c", b"i_the_detective_handcuffs_g", b"i_the_detective_fedora_c")


def references(path):
    with path.open("rb") as f:
        _, _, _, count, offset, size = tables(f)
        if count > 150000 or size > 64 << 20:
            raise ValueError("Oversized metadata")
        f.seek(offset)
        index = f.read(size)
    pos = 0
    for _ in range(count):
        key, n = struct.unpack_from("<QQ", index, pos)
        pos += 16
        if n > 65536 or pos + n > len(index):
            raise ValueError("Invalid metadata record")
        record = index[pos:pos+n]
        if path.stem == "zm_zod" or b"i_wpn_t7_pistol_triton_base_" in record or any(
                part in record for part in DETECTIVE + RITUAL):
            yield key
        pos += n


def stage(zone, dest):
    if dest.resolve().is_relative_to(zone.resolve()) or dest.exists():
        raise ValueError("Choose a new output directory outside the Steam installation")
    files = [zone / name for name in ("core_common.ff", "zm_zod.ff", "zm_common.ff",
             "en_core_ui.ff", "snd/all/zm_common.all.sabl", "snd/all/zm_zod.all.sabl", "core_common.xpak", "zm_zod.xpak")]
    for f in files:
        if not f.is_file():
            raise FileNotFoundError(f)
    needed = set(references(files[-1])) | set(references(files[-2]))
    for name in ("zm_zod_patch.ff", "zm_patch.ff"):
        files.append(zone / name)
        if not files[-1].is_file():
            raise FileNotFoundError(files[-1])
    rows = []
    for path in sorted(zone.glob("*.xpak")):
        with path.open("rb") as src:
            start, count, offset, *_ = tables(src)
            if count > 1 << 20:
                raise ValueError("Oversized package directory")
            src.seek(offset)
            for key, loc, packed in struct.iter_unpack("<QQQ", src.read(count * 24)):
                if key in needed:
                    size = packed & 0x00ffffffffffffff
                    if size > 128 << 20 or start + loc + size > path.stat().st_size:
                        raise ValueError("Invalid stream object")
                    rows.append((path, start + loc, key, size))
                    needed.remove(key)
    if needed:
        raise ValueError(f"{len(needed)} missing shared objects")
    dest.mkdir(parents=True)
    # Preserve the original map and core indices. Only the backing data
    # archive is compacted. No mesh, image or sound is re-encoded.
    with contextlib.ExitStack() as stack:
        sources = {p: stack.enter_context(p.open("rb")) for p in {r[0] for r in rows}}
        # Some Android file providers fail with individual files above 2 GiB.
        start_row = 0
        while start_row < len(rows):
            stop, total = start_row, 0
            while stop < len(rows) and total + rows[stop][3] <= 512 << 20:
                total += rows[stop][3]
                stop += 1
            write_archive(dest / f"alley_{start_row:05}.xpak", rows[start_row:stop], sources)
            start_row = stop
    for src in files:
        shutil.copyfile(src, dest / src.name)
    print(f"Verified {len(rows)} object ranges. Staged {sum(p.stat().st_size for p in dest.iterdir())} bytes.")
    print("For local use only. Keep this directory private.")


def write_archive(path, rows, sources):
    with path.open("xb") as out:
        head = bytearray(128)
        head[:8] = b"KAPI\x00\x00\x0a\x00"
        start = (128 + len(rows)*24 + 127) & ~127
        struct.pack_into("<Q", head, 32, start)
        struct.pack_into("<QQ", head, 48, len(rows), 128)
        out.write(head)
        cursor = 0
        for _, _, key, size in rows:
            out.write(struct.pack("<QQQ", key, cursor, size))
            cursor += size
        out.seek(start)
        for path, offset, _, size in rows:
            src = sources[path]
            src.seek(offset)
            payload = src.read(size)
            if len(payload) != size:
                raise IOError("Short read")
            out.write(payload)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("zone", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    stage(args.zone, args.output)
