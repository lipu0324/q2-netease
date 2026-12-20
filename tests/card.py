"""Exercise the uninstrumented release ELF using a simulated Q2 framebuffer and PCM."""

import argparse
from array import array
import math
import json
import os
from pathlib import Path
import socket
import subprocess
import time
import wave
import zxingcpp
from PIL import Image
from fixture import ROOT, oracle
from personal import prepare, no_orphans

INPUT = Path("/tmp/q2-netease.input.sock")
AUDIO = Path("/tmp/q2-netease.audio")
VOLUME = Path("/tmp/q2-netease.volume")
DIM = Path("/tmp/q2-netease.dim")
FOLDER = ROOT / "build/screens/card"


def tones(path):
    with wave.open(str(path), "wb") as f:
        f.setnchannels(2)
        f.setframerate(44100)
        f.setsampwidth(2)
        for hz in (330, 660, 990):
            block = array("h")
            for x in range(44100):
                a = int(2400 * math.sin(2 * math.pi * hz * x / 44100))
                block.extend((a, a))
            f.writeframes(block.tobytes() * 3)


def frequency(blob):
    a = array("h", blob)[::2]
    assert len(a) > 4410 and max(a) > 600
    return round(44100 * sum(i < 0 <= j for i, j in zip(a, a[1:])) / len(a))


def frame(root):
    status = (root / "display").read_text().split()
    assert len(status) == 2
    raw = (root / "fb").read_bytes()
    pos = int(status[1]) * 336 * 4
    physical = Image.frombytes(
        "RGB", (336, 375), raw[pos : pos + 375 * 336 * 4], "raw", "BGRX"
    )
    return physical.crop((0, 0, 320, 375)).transpose(Image.Transpose.ROTATE_90)


def device_command(s, args):
    prepare(s, args.adapter, True)
    if args.assets:
        for name in ("noto.otf", "dusk.png", "pinyin.txt"):
            target = s.root / "assets" / name
            target.unlink()
            target.symlink_to(args.assets.resolve() / name)
    # The source is a WAV in three frequency bands, never a real song.
    path = s.root / "userdata/song.mp3"
    path.unlink()
    tones(path)
    if args.player:
        from personal import target_exe

        (s.root / "cli/mpv-core").unlink()
        target_exe(s.root / "cli/mpv-core", args.player, True)
    return [
        ROOT / "tools/qemu.sh",
        "-E",
        "LD_PRELOAD=" + str(ROOT / "build/hardware.so"),
        "-E",
        "Q2_SIM_DIR=" + str(s.root),
        "-E",
        "Q2_APP_DIR=" + str(s.root),
        args.binary,
    ]


def test(s, args):
    proc = subprocess.Popen(device_command(s, args))
    audio = s.root / "audio"
    p = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM)

    def wait(condition, timeout=10):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            assert proc.poll() is None, ("app terminated", proc.returncode)
            try:
                if condition():
                    return
            except (OSError, IndexError, ValueError, AssertionError):
                pass
            time.sleep(0.04)
        raise AssertionError("device response timeout")

    def send(text):
        p.sendto(text.encode(), str(INPUT))

    def key(k):
        send(f"k d {k}")
        send(f"k u {k}")

    def tap(x, y):
        send(f"t d {x} {y}")
        send(f"t u {x} {y}")

    def shot(name):
        image = frame(s.root)
        image.save(FOLDER / (name + ".png"))
        return image

    def qr():
        code = zxingcpp.read_barcode(frame(s.root))
        return code and code.text == "https://example.invalid/cli"

    def pages():
        return int((s.root / "display").read_text().split()[0])

    try:
        wait(lambda: INPUT.exists() and qr())
        shot("login")
        start = pages()
        wait(lambda: pages() > start and not qr())
        time.sleep(0.32)
        home = shot("home")
        for name, x, y in [
            ("settings", 348, 25),
            ("keyboard", 297, 25),
            ("playlists", 100, 282),
            ("favorites", 81, 230),
            ("radio", 281, 230),
        ]:
            start = pages()
            tap(x, y)
            if name == "keyboard":
                for kx, ky in [(302, 157), (302, 157), (300, 204), (60, 203)]:
                    tap(kx, ky)
                wait(lambda: pages() >= start + 5)
            elif name == "settings":
                wait(lambda: pages() > start)
            else:
                wait(lambda: frame(s.root).getpixel((10, 62)) == (255, 81, 101))
            shot(name)
            if name == "playlists":
                start = pages()
                key(218)
                wait(
                    lambda: pages() >= start + 2
                    and frame(s.root).getpixel((10, 62)) == (255, 81, 101)
                )
                shot("tracks")
                key(170)
                time.sleep(0.16)
            key(170)
            wait(lambda: frame(s.root).tobytes() == home.tobytes())
        print(
            "Release framebuffer rotation, padded stride and readable QR passed",
            flush=True,
        )
        start = pages()
        key(218)
        wait(lambda: pages() >= start + 2)
        shot("daily")
        (s.root / "caps").write_text("audio20 dim volume")
        key(218)
        wait(lambda: (s.root / "caps-read").exists())
        time.sleep(0.35)
        assert not AUDIO.exists(), "audio20 is not audio2"
        (s.root / "caps").write_text("game\tdim audio2\nvolume")
        key(171)
        wait(lambda: AUDIO.read_text() == "game")
        AUDIO.write_text("plughw:0,0")
        wait(lambda: VOLUME.read_text() == "?")
        send("w 16")
        time.sleep(0.15)
        assert VOLUME.read_text() == "?", "never set a guessed level"
        print(
            "Release firmware capabilities and initial volume query passed", flush=True
        )
        wait(lambda: audio.stat().st_size >= 44100 * 2)
        f1 = frequency(audio.read_bytes()[-44100:])
        assert abs(f1 - 330) < 8, f1
        send("t d 182 106")
        time.sleep(0.65)
        send("t u 182 106")
        wait(lambda: DIM.exists(), 2)
        send("t d 182 106")
        send("t u 182 106")
        wait(lambda: not DIM.exists(), 2)
        time.sleep(1.5)
        entry = shot("entry")
        key(218)
        wait(lambda: frame(s.root).tobytes() != entry.tobytes())
        time.sleep(0.25)
        cover = shot("playing")
        send("v 40 h40")
        send("w 16")
        wait(lambda: VOLUME.read_text() == "42")
        key(171)
        time.sleep(0.25)
        pause = audio.stat().st_size
        time.sleep(0.3)
        assert pause == audio.stat().st_size
        assert cover.tobytes() == frame(s.root).tobytes()
        tap(186, 282)
        wait(lambda: frame(s.root).tobytes() != cover.tobytes())
        time.sleep(0.3)
        words = shot("lyrics")
        tap(348, 22)
        wait(lambda: frame(s.root).tobytes() != words.tobytes())
        details = shot("details")
        sleeve = (16, 25, 167, 176)
        assert entry.crop(sleeve).tobytes() == details.crop(sleeve).tobytes()
        assert entry.crop(sleeve).tobytes() != cover.crop(sleeve).tobytes()
        tap(87, 273)
        wait(lambda: frame(s.root).getpixel((87, 273)) == (255, 81, 101))
        shot("loved")
        data = s.root / "userdata"
        for rate in (320, 999, 1999, 128):
            tap(142, 273)
            wait(
                lambda: json.loads((data / "prefs.json").read_text())["cliRate"] == rate
            )
        for order in (2, 3):
            tap(36, 273)
            wait(
                lambda: json.loads((data / "prefs.json").read_text())["order"] == order
            )
        tap(36, 273)
        wait(
            lambda: (data / "seeds").exists()
            and frame(s.root).getpixel((26, 273)) == (255, 81, 101)
        )
        time.sleep(2.35)
        shot("details-heartbeat")
        tap(36, 273)
        wait(lambda: json.loads((data / "prefs.json").read_text())["order"] == 0)
        assert audio.stat().st_size == pause
        print(
            "Release details quality and four modes without resuming paused playback passed",
            flush=True,
        )
        key(218)
        wait(lambda: frame(s.root).tobytes() == cover.tobytes())
        print(
            "Release cover, lyrics, split view, heart and exact cover return passed",
            flush=True,
        )
        send("t d 180 282")
        send("t u 180 90")
        wait(lambda: frame(s.root).getpixel((26, 252)) == (255, 81, 101))
        shot("queue")
        send("t d 142 252")
        send("t u 266 252")
        wait(lambda: frame(s.root).getpixel((249, 252)) == (255, 81, 101), 3)
        assert audio.stat().st_size == pause
        key(170)
        wait(lambda: frame(s.root).tobytes() == cover.tobytes())
        key(170)
        wait(lambda: frame(s.root).getpixel((10, 62)) == (255, 81, 101))
        shot("mini")
        key(170)
        wait(lambda: frame(s.root).getpixel((340, 26)) == (255, 72, 102))
        shot("home-mini")
        tap(104, 291)
        wait(
            lambda: frame(s.root).crop(sleeve).tobytes() == entry.crop(sleeve).tobytes()
        )
        key(218)
        wait(lambda: frame(s.root).tobytes() == cover.tobytes())
        time.sleep(0.6)
        key(171)
        wait(lambda: audio.stat().st_size >= pause + 44100 * 3)
        f2 = frequency(audio.read_bytes()[-44100:])
        assert abs(f2 - 990) < 8, (f1, f2)
        print(
            "Release backlight, ALSA partial writes, volume feedback and paused seek",
            f1,
            "->",
            f2,
            "Hz",
            flush=True,
        )
        key(218)
        time.sleep(0.15)
        shot("lyrics-end")
        key(223)
        seen = []

        def switch_output():
            seen.append(AUDIO.read_text())
            return seen[-1] == "game"

        wait(switch_output)
        assert "music" not in seen, "stock queue resumed between tracks"
        previous = audio.stat().st_size
        AUDIO.write_text("plug:bluealsa 40")
        wait(lambda: audio.stat().st_size > previous + 44100)
        assert (s.root / "devices").read_text().splitlines() == [
            "plughw:0,0",
            "plug:bluealsa",
        ]
        assert 150 < max(array("h", audio.read_bytes()[-22048:])) < 220
        send("v 55 h55")
        previous = audio.stat().st_size
        wait(lambda: audio.stat().st_size > previous + 44100)
        assert 2000 < max(array("h", audio.read_bytes()[-22048:])) < 2500
        print(
            "Release skip retained ownership and Bluetooth software gain passed",
            flush=True,
        )
        key(223)
        wait(switch_output)
        previous = audio.stat().st_size
        AUDIO.write_text("usb h55")
        wait(lambda: audio.stat().st_size > previous + 44100)
        assert (s.root / "devices").read_text().splitlines()[-1] == "plughw:3,0"
        assert (s.root / "retries").read_text().splitlines() == [
            "busy",
            "params",
            "wait",
            "recover",
        ]
        assert 2000 < max(array("h", audio.read_bytes()[-22048:])) < 2500
        print(
            "Release USB selection and ALSA EBUSY, EAGAIN, EPIPE recovery passed",
            flush=True,
        )
        proc.terminate()
        assert proc.wait(4) == 0
        assert (s.root / "display").read_text().split()[1] == "0"
        assert not INPUT.exists()
        assert AUDIO.read_text() == "music"
        assert (s.root / "dac").read_text().splitlines() == [
            "c0044d1b 0",
            "c0044d1f 0",
            "c0044d1f 1",
        ]
        no_orphans(s)
        print("Release DAC, framebuffer restore, signal exit and cleanup passed")
    except Exception:
        if (s.root / "display").exists():
            shot("failure")
        raise
    finally:
        p.close()
        if proc.poll() is None:
            proc.terminate()
            try:
                proc.wait(4)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()
        for path in (INPUT, AUDIO, VOLUME, DIM):
            path.unlink(missing_ok=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("binary", nargs="?", default="build/release/q2-netease")
    parser.add_argument("adapter", nargs="?", default="build/release/mpv-adapter")
    parser.add_argument("--player")
    parser.add_argument("--assets", type=Path)
    args = parser.parse_args()
    FOLDER.mkdir(parents=True, exist_ok=True)
    if any(os.path.lexists(path) for path in (INPUT, AUDIO, VOLUME, DIM)):
        raise RuntimeError("a card session is already using the test endpoints")
    with oracle() as server:
        test(server, args)
