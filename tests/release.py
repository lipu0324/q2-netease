"""Smoke-test the extracted SD archive, including the real MIPS Node and CLI."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile
from fixture import ROOT


def run(package):
    package = package.resolve()
    assert (
        hashlib.sha256(package.read_bytes()).hexdigest()
        == package.with_suffix(".zip.sha256").read_text().split()[0]
    )
    with tempfile.TemporaryDirectory(prefix="card-release-") as folder:
        with zipfile.ZipFile(package) as archive:
            for item in archive.infolist():
                rel = Path(item.filename)
                assert rel.parts[0] == ".netease" and ".." not in rel.parts
                assert "userdata" not in rel.parts
                assert (
                    not item.filename.endswith((".pem", ".key"))
                    or item.filename == ".netease/assets/ca.pem"
                )
                path = Path(archive.extract(item, folder))
                path.chmod((item.external_attr >> 16) & 0o777)
        app = Path(folder) / ".netease"
        license_file = app / "assets/licenses/q2-netease.txt"
        assert license_file.read_bytes() == (ROOT / "LICENSE").read_bytes()
        manifest = (app / "q2app").read_text().splitlines()
        assert {
            "source=1",
            "player=1",
            "seek=1",
            "row=streaming",
            "game=1",
            "wifi=1",
        }.issubset(manifest)
        assert not any(k.startswith("audio=") for k in manifest)
        subprocess.run(["/bin/sh", "-n", app / "run"], check=True)
        cli = app / "cli"
        data = app / "userdata"
        data.mkdir(mode=0o700)
        template = json.loads((app / "config.example.json").read_text())
        assert template == {"mode": "cli", "appId": "YOUR_APP_ID"}
        env = {
            **os.environ,
            "HOME": str(data),
            "NODE_EXTRA_CA_CERTS": str(app / "assets/ca.pem"),
            "Q2_MPV": str(cli / "mpv-core"),
            "PATH": str(cli) + ":" + os.environ["PATH"],
        }
        env.pop("NODE_OPTIONS", None)
        env.pop("NODE_PATH", None)

        def command(*args):
            result = subprocess.run(
                [ROOT / "tools/qemu.sh", *args],
                env=env,
                stdout=subprocess.PIPE,
                timeout=65,
                cwd=app,
                check=True,
            )
            return result.stdout.decode()

        assert command(cli / "node", "--version").strip() == "v18.20.8"
        assert command(cli / "mpv-core", "--version").startswith("mpv 0.35.1")
        cli_args = [
            cli / "node",
            "--max-old-space-size=24",
            "--max-semi-space-size=1",
            "--no-opt",
            "--optimize-for-size",
        ]
        official = cli / "node_modules/@music163/ncm-cli/dist/index.js"
        assert command(*cli_args, official, "--version").strip() == "0.1.7"
        print("Packaged player, Node and CLI versions passed", flush=True)
        (data / "config.json").write_text(json.dumps({"appId": "q2-test-only"}))
        subprocess.run(
            [
                "openssl",
                "genpkey",
                "-algorithm",
                "RSA",
                "-pkeyopt",
                "rsa_keygen_bits:2048",
                "-out",
                data / "private.pem",
            ],
            check=True,
            stderr=subprocess.DEVNULL,
        )
        for key in ("appId", "privateKey"):
            assert not command(*cli_args, cli / "setup.cjs", key)
        (data / "private.pem").unlink()
        # Exercise the shipped option parser without signing in or requesting media.
        reply = json.loads(
            command(*cli_args, official, "play", "--song", "--bitrate", "999")
        )
        assert reply["success"] is False and "登录" in reply["message"]
        print(
            "Packaged CLI accepted play --song --bitrate 999 before login", flush=True
        )
        status = json.loads(command(*cli_args, official, "login", "--check"))
        assert status["success"] is False and "未登录" in status["message"]
        print(
            "Packaged official CLI configured with temporary key and checked signed-out state",
            flush=True,
        )
        subprocess.run(
            [
                sys.executable,
                ROOT / "tests/card.py",
                app / "q2-netease",
                cli / "mpv",
                "--player",
                cli / "mpv-core",
                "--assets",
                app / "assets",
            ],
            check=True,
        )
        subprocess.run([sys.executable, ROOT / "tests/background.py", app], check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "archive", nargs="?", type=Path, default=ROOT / "dist/q2-netease-v0.4.3.zip"
    )
    run(parser.parse_args().archive)
