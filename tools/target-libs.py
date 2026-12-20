"""Assemble a link and QEMU test prefix. None of these DSOs ship in the ZIP."""

from pathlib import Path
import os
import subprocess
import runpy

root = Path(__file__).resolve().parents[1]
tp = runpy.run_path(str(root / "tools/toolchain.py"))["thirdparty"]
prefix = root / "build/mips-libs"
done = {}
for name in ("openssl", "curl"):
    tp.build(name, done)
for name in ("zlib", "openssl", "curl"):
    for directory in ("include", "lib"):
        dest = prefix / directory
        dest.mkdir(parents=True, exist_ok=True)
        subprocess.run(
            ["cp", "-au", str(done[name] / "usr" / directory) + "/.", dest], check=True
        )
alsa = root / "build/mips-alsa"
alsa.mkdir(parents=True, exist_ok=True)
env = dict(os.environ, PATH=str(tp.toolchain()) + ":" + os.environ["PATH"])
if not (prefix / "lib/libasound.so").exists():
    subprocess.run(
        [
            root / "build/vendor/alsa/configure",
            "--host=" + tp.TRIPLE,
            "--prefix=" + str(prefix),
            "--disable-static",
            "--disable-python",
            "--disable-ucm",
            "--disable-topology",
        ],
        cwd=alsa,
        env=env,
        check=True,
    )
    subprocess.run(["make", "-j" + tp.JOBS, "install"], cwd=alsa, env=env, check=True)
