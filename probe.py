"""Give a single ARM64 test process read-only access to one local archive."""
import argparse
import os
from pathlib import Path
import subprocess
import uuid

root = Path(__file__).resolve().parent.parent
adb = os.environ.get("ADB", str(root / ".tools/platform-tools/adb.exe"))


def test_file(file, image=0, *, local_probe=None):
    file = Path(file)
    remote = "/data/local/tmp/t7_" + uuid.uuid4().hex
    with Path(file).open("rb") as src:
        size = os.fstat(src.fileno()).st_size
        if local_probe is None:
            subprocess.run([adb, "push", root/"build/bo3z/t7probe", remote], check=True,
                           stdout=subprocess.DEVNULL)
        try:
            if local_probe is None:
                subprocess.run([adb,"shell","chmod","700",remote], check=True)
                cmd = [adb,"shell","-T",remote]
            else:
                cmd = [local_probe]
            cmd += [f"pipe:{size}",str(int(image))]
            with subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as proc:
                try:
                    sent = 0
                    for line in proc.stdout:
                        if not line.startswith(b"READ "):
                            print(line.decode("utf-8","replace").rstrip())
                            continue
                        _, start, length = line.split()
                        start, length = int(start), int(length)
                        if not (0 <= start <= size and 0 < length <= min(262144,size-start)):
                            raise ValueError("Invalid block request")
                        sent += length
                        if sent > 256 * 1024**2:
                            raise ValueError("Single-probe read budget exceeded")
                        src.seek(start)
                        buf = src.read(length)
                        if len(buf) != length:
                            raise IOError("Source changed during read")
                        # Windows adb shell stdin treats Ctrl-Z as EOF and folds CRLF.
                        # Keep the byte-range protocol binary safe on every host.
                        wire = buf.replace(b"\x1b",b"\x1b;").replace(b"\x1a",b"\x1b:").replace(b"\r",b"\x1b-")
                        if local_probe is not None:
                            # Model the two transformations observed on adb.exe.
                            transformed = wire.split(b"\x1a",1)[0].replace(b"\r\n",b"\n")
                            if wire != transformed:
                                raise ValueError("Unsafe Windows transfer")
                        proc.stdin.write(wire)
                        proc.stdin.flush()
                    print(f"{file.name}: read {sent:,} / {size:,} bytes")
                    return proc.wait(timeout=20)
                finally:
                    if proc.poll() is None:
                        proc.kill()
        finally:
            if local_probe is None:
                subprocess.run([adb,"shell","rm","-f",remote],check=True)


if __name__ == "__main__":
    arg = argparse.ArgumentParser(description=__doc__)
    arg.add_argument("file",type=Path)
    arg.add_argument("--image",default=0,type=int)
    args = arg.parse_args()
    raise SystemExit(test_file(args.file, args.image))
