"""Fetch source archives into build/ and prepare runtime assets."""

import fcntl
import hashlib
from pathlib import Path
import shutil
import subprocess
import tarfile
import unicodedata

root = Path(__file__).resolve().parents[1]
build = root / "build"
assets = build / "assets"
for folder in (build / "dl", build / "vendor", assets / "licenses"):
    folder.mkdir(parents=True, exist_ok=True)
# Serialize first-time extraction. FreeType memory maps the font, so never
# truncate an asset in use by a running desktop or QEMU session.
lock = (build / "prepare.lock").open("a")
fcntl.flock(lock, fcntl.LOCK_EX)
for line in (root / "tools/downloads.lock").read_text().splitlines():
    digest, name, url = line.split()
    path = build / "dl" / name
    if not path.exists():
        subprocess.run(
            ["curl", "-fLSs", "--retry", "3", url, "-o", str(path) + ".part"],
            check=True,
        )
        Path(str(path) + ".part").replace(path)
    if hashlib.sha256(path.read_bytes()).hexdigest() != digest:
        raise SystemExit(f"{name} checksum mismatch")
    if ".tar." not in name:
        target = assets / ("licenses/Noto-OFL.txt" if name == "noto-license" else name)
        if (
            not target.exists()
            or hashlib.sha256(target.read_bytes()).hexdigest() != digest
        ):
            partial = target.with_suffix(".part")
            shutil.copyfile(path, partial)
            partial.replace(target)
        continue
    target = build / "vendor" / name.split(".")[0]
    if (target / ".digest").exists() and (target / ".digest").read_text() == digest:
        continue
    if target.exists():
        shutil.rmtree(target)
    with tarfile.open(path) as f:
        (top,) = {m.name.split("/")[0] for m in f}
        f.extractall(build / "vendor", filter="data")
        (build / "vendor" / top).rename(target)
    (target / ".digest").write_text(digest)

art = assets / "dusk.png"
source = root / "assets/dusk.png"
if not art.exists() or art.read_bytes() != source.read_bytes():
    tmp = art.with_suffix(".part")
    shutil.copyfile(source, tmp)
    tmp.replace(art)
vendor = build / "vendor"
for src, name in [
    ("pinyin/LICENSE", "pinyin-data"),
    ("jsoncpp/LICENSE", "JsonCpp"),
    ("freetype/docs/FTL.TXT", "FreeType"),
    ("media/COPYING.LGPLv2.1", "FFmpeg"),
]:
    shutil.copyfile(vendor / src, assets / "licenses" / (name + ".txt"))
notice = (vendor / "qrcode/cpp/qrcodegen.cpp").read_text().split("*/", 1)[0] + "*/\n"
(assets / "licenses/qrcodegen.txt").write_text(notice)

# Group homophones by T9 sequence and spelling. GB2312's first level comes first.
lookup = {}
for row in (vendor / "pinyin/pinyin.txt").read_text().splitlines():
    if not row.startswith("U+"):
        continue
    cp, syllables = row.split()[:2]
    han = chr(int(cp[2:-1], 16))
    if not 0x4E00 <= ord(han) <= 0x9FFF:
        continue
    for word in syllables.split(","):
        word = (
            unicodedata.normalize("NFD", word)
            .replace("u\u0308", "v")
            .encode("ascii", "ignore")
            .decode()
        )
        if word and word.isalpha():
            lookup.setdefault(word, set()).add(han)


def rank(c):
    try:
        return c.encode("gb2312")
    except UnicodeEncodeError:
        return b"\xff" + c.encode()


with (assets / "pinyin.part").open("w") as output:
    for key, chars in sorted(lookup.items()):
        print(key, "".join(sorted(chars, key=rank)), file=output)
(assets / "pinyin.part").replace(assets / "pinyin.txt")
