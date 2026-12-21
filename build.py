"""Build the ARM64 APK and standalone probe with the local Android toolchain."""
import os
import argparse
from pathlib import Path
import shutil
import subprocess
import tempfile
import zipfile

src = Path(__file__).resolve().parent
parser = argparse.ArgumentParser()
parser.add_argument("--pc-emulator", action="store_true", help="Build a separate x86_64 APK")
parser.add_argument("--arm-test", action="store_true", help="Build the static ARM64 CPU test for QEMU")
options = parser.parse_args()
emulator = options.pc_emulator
if options.arm_test and emulator:
    parser.error("--arm-test requires the ARM64 build")
abi = "x86_64" if emulator else "arm64-v8a"
arch = "x86_64" if emulator else "aarch64"
out = src.parent / "build/bo3z"
if emulator:
    out = out / "x86_64"
sdk = Path(os.environ.get("BO3Z_SDK", src.parent / ".tools/android-sdk"))
ndk = sdk / "ndk/29.0.14206865/toolchains/llvm/prebuilt/windows-x86_64/bin"
tools = sdk / "build-tools/34.0.0"
platform = sdk / "platforms/android-34/android.jar"
jdk = Path(shutil.which("javac")).resolve().parent
key = Path.home() / ".android/debug.keystore"
out.mkdir(parents=True, exist_ok=True)


def run(*args):
    subprocess.run([str(x) for x in args], cwd=src, check=True)


def java(classpath, name, *args):
    run(jdk/"java.exe", "-cp", tools/"lib"/classpath, name, *args)


with tempfile.TemporaryDirectory(dir=out) as work:
    tmp = Path(work)
    common = [f"--target={arch}-linux-android29", "-fPIC", "-O2", "-fvisibility=hidden"]
    cxx = [ndk/"clang++.exe", *common, "-std=c++20", "-Wall", "-Wextra", "-Werror",
           "-isystem", "third_party"]
    run(ndk/"clang.exe", *common, "-c", "third_party/lz4/lz4.c", "-o", tmp/"lz4.o")
    gameplay = ("world", "scene", "walk", "solo", "actors", "retail", "play")
    for name in ("zone", "draw", "scripts", *gameplay):
        run(*cxx, "-c", f"native/{name}.cpp", "-o", tmp/f"{name}.o")
    if options.arm_test:
        run(*cxx, "-static", "-DBO3Z_CPU_ONLY", "-I", "native", "tests/steam.cpp",
            *(tmp/f"{s}.o" for s in ("zone","scripts","world","retail","walk","solo","lz4")),
            "-lz", "-o", out/"steam-arm64")
    link = [tmp/"zone.o", tmp/"draw.o", tmp/"scripts.o", tmp/"lz4.o", "-static-libstdc++", "-lz",
            "-lGLESv3", "-lEGL", "-Wl,--no-undefined", "-Wl,-z,max-page-size=16384"]
    run(*cxx, "native/probe.cpp", *link, "-o", out/"t7probe")
    run(*cxx, "-shared", "native/android.cpp", *(tmp/f"{s}.o" for s in gameplay), *link,
        "-llog", "-o", tmp/"libbo3z.so")
    run(ndk/"llvm-strip.exe", "--strip-unneeded", tmp/"libbo3z.so")
    run(jdk/"javac.exe", "-encoding", "UTF-8", "-parameters", "--release", "11", "-classpath", platform,
        "-d", tmp, "android/Lab.java", "android/Play.java")
    java("d8.jar", "com.android.tools.r8.D8", "--min-api", 29, "--lib", platform,
         "--output", tmp, *sorted(tmp.rglob("*.class")))
    raw = tmp/"base.apk"
    run(tools/"aapt2.exe", "link", "-I", platform, "--manifest", "android/AndroidManifest.xml",
        "-o", raw)
    with zipfile.ZipFile(raw, "a", compression=zipfile.ZIP_DEFLATED) as z:
        z.write(tmp/"classes.dex", "classes.dex")
        z.write(tmp/"libbo3z.so", f"lib/{abi}/libbo3z.so")
        z.write(src/"third_party/lz4/LICENSE", "assets/licenses/lz4.txt")
        z.write(src/"third_party/bcdec.h", "assets/licenses/bcdec.h")
    run(tools/"zipalign.exe", "-f", "4", raw, tmp/"aligned.apk")
    if not key.exists():
        key = out/"local-debug.jks"
        if not key.exists():
            run(jdk/"keytool.exe", "-genkeypair", "-keystore", key, "-storepass", "android",
                "-keypass", "android", "-alias", "androiddebugkey", "-keyalg", "RSA",
                "-validity", "3650", "-dname", "CN=Android Debug")
    apk = out/("BO3Z-Solo-x86_64.apk" if emulator else "BO3Z-Solo-arm64.apk")
    signer = ["apksigner.jar", "com.android.apksigner.ApkSignerTool"]
    java(*signer, "sign", "--ks", key, "--ks-pass", "pass:android", "--ks-key-alias",
         "androiddebugkey", "--out", apk, tmp/"aligned.apk")
    java(*signer, "verify", "--verbose", apk)
    print(apk)
