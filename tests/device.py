"""Use --host PATH for the PC-only test harness. No game files needed."""
from pathlib import Path
from struct import pack, pack_into
import os
import subprocess
import tempfile
import uuid
import zlib
import sys
import argparse

parser = argparse.ArgumentParser()
target = parser.add_mutually_exclusive_group(required=True)
target.add_argument("--host", type=Path)
target.add_argument("--device", action="store_true", help="Explicitly enable adb testing")
args = parser.parse_args()

root = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from probe import test_file
adb = os.environ.get("ADB", str(root / ".tools/platform-tools/adb.exe"))
remote = "/data/local/tmp/t7probe_" + uuid.uuid4().hex
probe = root / "build/bo3z/t7probe"


def fastfile(version):
    data = bytearray({0x251: 0x248, 0x265: 0x638}[version])
    pack_into("<8sIBBBB", data, 0, b"TAff0000", version, 0, 1, 0, 0)
    directory = bytearray(48)
    pack_into("<I", directory, 0, 2)
    pack_into("<I", directory, 32, 3)
    directory += pack("<QQ", 0, 0xffffffffffffffff) + b"map\0"
    for kind in (9, 9, 24):
        directory += pack("<IIQ", kind, 0, 0xffffffffffffffff)
    for part in (directory[:11], directory[11:67], directory[67:]):
        buf = zlib.compress(part)
        data += pack("<IIII", len(buf), len(part), len(buf)+3, len(data)) + buf + bytes(3)
    return data


def packfile():
    # A 7x5 partial-block image, red across the top, blue along the bottom.
    red = pack("<HHI", 0xf800, 0, 0)
    blue = pack("<HHI", 0x001f, 0, 0)
    data = bytearray(256)
    def group(commands):
        b = bytearray(128)
        pack_into("<I", b, 0, len(commands))
        for i, (codec, content) in enumerate(commands):
            pack_into("<I", b, 8+i*4, codec << 24 | len(content))
            b += content
        return b + bytes(-len(b) % 128)

    # Literal-only valid LZ4 blocks alongside uncompressed commands.
    data += group([(3, b"\x80"+red), (0, red)])
    data += group([(3, b"\xf0\x01"+blue*2)])
    data += group([(0, bytes.fromhex("ffff000000000000")+red)])
    table = len(data)
    data += pack("<QQQ", 101, 0, 512) + pack("<QQQ", 102, 512, 256)
    idx = len(data)
    for key, w, h, fmt, n in [(101, 7, 5, "BC1", 32), (102, 4, 4, "BC3", 16)]:
        props = f"name: test{key}\nwidth: {h}\nheight: {w}\nformat: {fmt}\nsize0: {n}\n".encode()
        data += pack("<QQ", key, len(props)) + props
    pack_into("<4sHH", data, 0, b"KAPI", 0, 10)
    pack_into("<7Q", data, 16, len(data), 2, 256, table-256, 2, table, idx-table)
    pack_into("<3Q", data, 96, 2, idx, len(data)-idx)
    return data


def changed(data, pos, fmt, val):
    copy = bytearray(data)
    pack_into(fmt, copy, pos, val)
    return copy


def run(*args, check=True):
    return subprocess.run([adb, *args], check=check, text=True, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, timeout=45)


ff = fastfile(0x251)
xp = packfile()
binary = bytearray(xp)
binary[120:125] = b"\x1a\x1b\r\n\x00"
cases = [
    ("split.ff", ff, 0, 0, "3 blocks read   /   2 asset types"),
    ("new.ff", fastfile(0x265), 0, 0, "2 strings   /   3 asset records"),
    ("image.xpak", xp, 0, 0, "35 pixels matched | first ff0000ff | last 0000ffff"),
    ("binary.xpak", binary, 0, 0, "35 pixels matched"),
    ("other.xpak", xp, 1, 0, "16 pixels matched | first ff0000ff | last ff0000ff"),
    ("eof.xpak", xp, 2, 1, "End of texture list"),
    ("wrong.ff", bytes(32), 0, 1, "Choose a T7"),
    ("truncated.ff", ff[:-4], 0, 1, "Range exceeds"),
    ("codec.ff", changed(ff, 13, "B", 8), 0, 1, "Only zlib"),
    ("encrypted.ff", changed(ff, 15, "B", 1), 0, 1, "Encrypted"),
    ("corrupt.ff", changed(ff, 0x258, "B", 0), 0, 1, "Invalid zlib"),
    ("oversize.ff", changed(ff, 0x24c, "I", 0xffffffff), 0, 1, "block length"),
    ("wrong.xpak", changed(xp, 6, "H", 11), 0, 1, "Expected a T7"),
    ("overflow.xpak", changed(xp, 56, "Q", 2**64-1), 0, 1, "Range exceeds"),
    ("commands.xpak", changed(xp, 256, "I", 31), 0, 1, "command count"),
    ("short.xpak", xp[:-1], 0, 1, "Range exceeds"),
    ("compressed.xpak", changed(xp, 384, "B", 0xf0), 0, 1, "Corrupt LZ4"),
]
with tempfile.TemporaryDirectory() as tmp:
    for name, data, *_ in cases:
        (Path(tmp)/name).write_bytes(data)
    if args.host is None:
        run("shell", "mkdir", remote)
    try:
        if args.host is None:
            run("push", str(probe), remote+"/t7probe")
            run("shell", "chmod", "700", remote+"/t7probe")
            run("push", tmp+"/.", remote+"/")
        for name, _, image, code, expected in cases:
            if args.host is None:
                test = run("shell", remote+"/t7probe", remote+"/"+name, str(image), check=False)
            else:
                test = subprocess.run([args.host,Path(tmp)/name,str(image)],timeout=45,text=True,
                                      stdout=subprocess.PIPE,stderr=subprocess.STDOUT)
            if test.returncode != code or expected not in test.stdout:
                raise RuntimeError(f"{name} returned {test.returncode}: {test.stdout}")
            print("PASS", name, test.stdout.strip().splitlines()[-1])
        for item in ("split.ff", "binary.xpak"):
            if test_file(Path(tmp)/item,local_probe=args.host):
                raise RuntimeError(f"Remote read failed for {item}")
        print(len(cases)+2, "checks passed")
    finally:
        if args.host is None:
            for name in ["t7probe"]+[case[0] for case in cases]:
                run("shell","rm","-f",remote+"/"+name)
            run("shell","rmdir",remote)
