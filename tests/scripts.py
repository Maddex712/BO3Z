"""Exercise the native module parser with generated metadata and no executable code."""
from pathlib import Path
from struct import pack, pack_into
import subprocess
import sys
import tempfile
import zlib


def record(suffix, *, offset=72, name=None):
    path = b"scripts/zm/zm_test." + suffix + b"\0"
    blob = bytearray(72)
    blob[:8] = b"\x80GSC\r\n\0\x1c"
    blob += name or path
    pack_into("<III", blob, 12, len(blob), len(blob), len(blob))
    pack_into("<II", blob, 32, len(blob), len(blob))
    pack_into("<I", blob, 52, offset)
    return pack("<qI4xq", -1, len(blob), -1) + path + blob


def patch(data):
    header = bytearray(0x248)
    pack_into("<8sIBBBB", header, 0, b"TAff0000", 0x251, 0, 1, 0, 0)
    pack_into("<Q", header, 0x90, len(data))
    # Force boundaries inside the pointer fields, name, magic and payload.
    for pos in range(0, len(data), 7):
        block = data[pos:pos + 7]
        buf = zlib.compress(block)
        header += pack("<IIII", len(buf), len(block), len(buf), len(header)) + buf
    return header


server, client = record(b"gsc"), record(b"csc")
cases = [
    (server + client, None),
    (server + client + record(b"gsc")[:-5], "Truncated script payload"),
    (server + client + server, "Duplicate module"),
    (server, "Missing script dependency"),
    (server + record(b"csc", offset=4096), "Invalid module path"),
    (server + record(b"csc", name=b"elsewhere\0"), "Mismatched T7 module"),
]
with tempfile.TemporaryDirectory() as tmp:
    filename = Path(tmp) / "synthetic.ff"
    for i, (data, error) in enumerate(cases):
        filename.write_bytes(patch(data))
        result = subprocess.run([sys.argv[1], "--script-test", filename], timeout=10,
                                capture_output=True, text=True)
        if result.returncode != int(error is not None) or (error and error not in result.stderr):
            raise RuntimeError(f"Script case {i} failed: {result.returncode} {result.stderr}")
    print(f"{len(cases)} script checks passed")
