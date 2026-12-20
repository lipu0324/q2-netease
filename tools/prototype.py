"""Package the offline touchscreen demo as one portable HTML file."""

import base64
import json
import re
from pathlib import Path

root = Path(__file__).resolve().parents[1]
source = root / "design"
assets = root / "build/assets"


def png(path):
    return "data:image/png;base64," + base64.b64encode(path.read_bytes()).decode(
        "ascii"
    )


def bundle():
    data = {
        "tide": png(root / "tests/tide.png"),
        "dusk": png(root / "assets/dusk.png"),
        "pinyin": (assets / "pinyin.txt").read_text(),
    }
    license_text = (assets / "licenses/pinyin-data.txt").read_text()
    asset_js = (
        f"/* pinyin-data\n{license_text} */\nconst assets = "
        + json.dumps(data, ensure_ascii=False)
        + ";"
    )
    output = (source / "index.html").read_text()
    output = output.replace(
        '<link rel="stylesheet" href="theme.css">',
        "<style>" + (source / "theme.css").read_text() + "</style>",
    )
    for name in ("assets.js", "sound.js", "player.js"):
        code = asset_js if name == "assets.js" else (source / name).read_text()
        output = output.replace(
            f'<script src="{name}"></script>', "<script>" + code + "</script>"
        )
    config = (root / "CMakeLists.txt").read_text()
    version = re.search(r"project\(q2-netease VERSION ([0-9.]+)", config)[1]
    path = root / "dist" / f"q2-netease-v{version}-preview.html"
    path.parent.mkdir(exist_ok=True)
    path.write_text(output)
    print("Offline prototype", path.name, path.stat().st_size, "bytes")


if __name__ == "__main__":
    bundle()
