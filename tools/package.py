"""Package an allow-list of app files, never an existing SD card or HOME."""

import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import stat
import subprocess
import sys
import zipfile

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build"
DIST = ROOT / "dist"
NAME = "q2-netease"
VERSION = "0.4.3"
POD = Path(os.getenv("Q2_POD", ROOT.parent / "q2-pod"))
PREFIX = BUILD / "cross/toolchain/bin/mipsel-q2-linux-gnu-"
MODULES = ROOT / "cli/node_modules"
STAGE = BUILD / "package/.netease"
EXE = {NAME, "cli/mpv", "cli/mpv-core", "cli/node"}


def copy(src, rel):
    dst = STAGE / rel
    dst.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(src, dst)
    if str(rel) in EXE:
        subprocess.run([str(PREFIX) + "strip", "--strip-all", dst], check=True)
        dst.chmod(0o755)
        check_elf(dst)
    else:
        dst.chmod(0o644)


def check_elf(path):
    desc = subprocess.check_output(
        [str(PREFIX) + "readelf", "-hAldV", path],
        text=True,
        env=dict(os.environ, LC_ALL="C"),
    )
    for word in (
        "ELF32",
        "little endian",
        "mips32r2",
        "nan2008",
        "o32",
        "/lib/ld-linux-mipsn8.so.1",
    ):
        if word not in desc:
            raise SystemExit(f"{path}: missing ABI flag {word}")
    deps = re.findall(r"Shared library: \[(.*?)\]", desc)
    allowed = {
        "ld-linux-mipsn8.so.1",
        "libc.so.6",
        "libm.so.6",
        "libdl.so.2",
        "librt.so.1",
        "libpthread.so.0",
        "libcrypto.so.1.1",
        "libcurl.so.4",
        "libasound.so.2",
        "libz.so.1",
        "libavformat.so.58",
        "libavcodec.so.58",
        "libavutil.so.56",
        "libavfilter.so.7",
        "libswscale.so.5",
        "libswresample.so.3",
    }
    if set(deps) - allowed or "RPATH" in desc or "RUNPATH" in desc:
        raise SystemExit(f"{path}: unexpected runtime dependencies {deps}")
    if any(int(x) > 28 for x in re.findall(r"GLIBC_2\.(\d+)", desc)):
        raise SystemExit(f"{path}: requires newer glibc")
    if path.name == NAME and b"--fixture" in path.read_bytes():
        raise SystemExit("Do not distribute a test build")


def modules():
    # Use the exact dependency graph installed by npm ci. Exclude test corpora,
    # coverage, foreign ffprobe executables and editor/build files.
    locked = json.loads((ROOT / "cli/package-lock.json").read_text())["packages"]
    count = 0
    for folder, pkg in locked.items():
        if not folder:
            continue
        root = ROOT / "cli" / folder
        if json.loads((root / "package.json").read_text())["version"] != pkg["version"]:
            raise SystemExit("Run npm ci with the checked-in lockfile")
        count += 1
        for f in root.rglob("*"):
            if f.is_symlink() or not f.is_file():
                continue
            rel = f.relative_to(root)
            if any(
                d
                in {
                    "test",
                    "tests",
                    "__tests__",
                    "fixtures",
                    "coverage",
                    "benchmark",
                    "benchmarks",
                    "examples",
                    "docs",
                    "doc",
                    "node_modules",
                    "demo",
                    "demos",
                }
                or d.startswith(".")
                for d in rel.parts
            ):
                continue
            license = f.name.lower().startswith(
                ("license", "licence", "copying", "copyright", "notice")
            )
            if not license and f.suffix not in {".js", ".json", ".mjs", ".cjs"}:
                continue
            if "ffprobe-static" in root.parts and rel.parts[0] == "bin":
                continue
            if f.read_bytes()[:4] in (b"\x7fELF", b"MZ\x90\x00"):
                raise SystemExit(f"unexpected native module {f.name}")
            copy(f, Path("cli") / folder / rel)
    print(count, "locked npm packages")


def package():
    if STAGE.exists():
        shutil.rmtree(STAGE)
    DIST.mkdir(exist_ok=True)
    copy(ROOT / "packaging/q2app", "q2app")
    copy(ROOT / "packaging/run", "run")
    copy(ROOT / "packaging/config.example.json", "config.example.json")
    copy(BUILD / "release/q2-netease", NAME)
    copy(BUILD / "release/mpv-adapter", "cli/mpv")
    copy(BUILD / "mpv-libs/bin/mpv", "cli/mpv-core")
    copy(BUILD / "node-v18.20.8/out/Release/node", "cli/node")
    copy(ROOT / "cli/setup.cjs", "cli/setup.cjs")
    for name in ("noto.otf", "ca.pem", "pinyin.txt", "dusk.png"):
        copy(BUILD / "assets" / name, Path("assets") / name)
    for name in (
        "FFmpeg",
        "FreeType",
        "JsonCpp",
        "Noto-OFL",
        "pinyin-data",
        "qrcodegen",
    ):
        rel = Path("assets/licenses") / (name + ".txt")
        copy(BUILD / rel, rel)
    for filename, src in {
        "Node.js": "node-v18.20.8/LICENSE",
        "mpv": "vendor/mpv/Copyright",
        "mpv-LGPL": "vendor/mpv/LICENSE.LGPL",
        "libass": "vendor/ass/COPYING",
        "FriBidi": "vendor/fribidi/COPYING",
        "HarfBuzz": "vendor/harfbuzz/COPYING",
    }.items():
        copy(BUILD / src, "assets/licenses/" + filename + ".txt")
    copy(ROOT / "LICENSE", "assets/licenses/q2-netease.txt")
    copy(ROOT / "packaging/NOTICE.txt", "assets/licenses/NOTICE.txt")
    modules()
    out = DIST / (NAME + "-v" + VERSION + ".zip")
    temporary = out.with_suffix(".zip.part")
    with zipfile.ZipFile(
        temporary, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9
    ) as z:
        for file in sorted(STAGE.rglob("*")):
            if not file.is_file():
                continue
            name = file.relative_to(STAGE.parent).as_posix()
            if len(name.encode()) >= 360 or re.search(r'[<>:"\\|?*]', name):
                raise SystemExit("Invalid FAT path " + name)
            entry = zipfile.ZipInfo(name, (2026, 1, 1, 0, 0, 0))
            entry.create_system = 3
            entry.external_attr = (stat.S_IFREG | (file.stat().st_mode & 0o777)) << 16
            z.writestr(
                entry,
                file.read_bytes(),
                compress_type=zipfile.ZIP_DEFLATED,
                compresslevel=9,
            )
    subprocess.run(
        [
            sys.executable,
            POD / "tools/check_app.py",
            NAME,
            temporary,
            "--keep",
            "userdata",
        ],
        check=True,
    )
    with zipfile.ZipFile(temporary) as z:
        assert z.testzip() is None
        print(
            len(z.infolist()),
            "files,",
            sum(f.file_size for f in z.infolist()),
            "unpacked bytes",
        )
    temporary.replace(out)
    digest = hashlib.sha256(out.read_bytes()).hexdigest()
    out.with_suffix(".zip.sha256").write_text(f"{digest}  {out.name}\n")
    print(out.name, out.stat().st_size, "bytes", digest)


if __name__ == "__main__":
    package()
