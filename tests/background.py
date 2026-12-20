"""Q2 source, full-screen child, mock firmware and real MIPS playback on loopback."""

import os
import json
import socket
import subprocess
import sys
import time
from pathlib import Path
from types import SimpleNamespace
from card import (
    INPUT,
    AUDIO,
    DIM,
    FOLDER,
    device_command,
    frame,
    no_orphans,
    oracle,
    ROOT,
)

base = "/tmp/q2-netease"
pid, listener, control, state, art, out, volume, lock = [
    Path(base + suffix)
    for suffix in (
        "",
        ".screen.sock",
        ".sock",
        ".state",
        ".state.jpg",
        ".out",
        ".player",
        ".lock",
    )
]
player = Path("/tmp/q2-player")
paths = (
    pid,
    listener,
    control,
    state,
    art,
    out,
    volume,
    lock,
    player,
    INPUT,
    AUDIO,
    DIM,
)


def status():
    return dict(line.split("=", 1) for line in state.read_text().splitlines())


def test(s, root, check_handoff=None):
    if any(os.path.lexists(item) for item in paths):
        raise RuntimeError("test endpoints are busy")
    cmd = device_command(
        s,
        SimpleNamespace(
            binary=root / "q2-netease",
            adapter=root / "cli/mpv",
            player=root / "cli/mpv-core",
            assets=root / "assets",
        ),
    )
    data = s.root / "userdata"
    (data / "cover").write_text(s.url + "/files/cover.jpg")
    tokens = data / ".config/ncm-cli/tokens.enc.json"
    tokens.parent.mkdir(parents=True)
    tokens.write_text("test")
    (s.root / "caps").write_text("source player dim game wifihold")
    player.write_text("owner=none\nvolume=41\n")
    out.write_text("plughw:0,0 h41\n")
    audio = s.root / "audio"
    display = s.root / "display"
    service = None
    child = None
    channel = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM)

    def wait(check, timeout=9):
        until = time.monotonic() + timeout
        while time.monotonic() < until:
            if service:
                assert service.poll() is None, service.returncode
            try:
                if check():
                    return
            except (OSError, ValueError, IndexError, KeyError, AssertionError):
                pass
            time.sleep(0.035)
        raise AssertionError(
            (check.__code__.co_firstlineno, status() if state.exists() else None)
        )

    def open_screen():
        nonlocal child
        env = dict(os.environ, Q2_POPUP="test")
        env.pop("Q2_URI", None)
        child = subprocess.Popen(cmd, env=env)
        wait(lambda: INPUT.exists())
        assert child.poll() is None

    def key(code):
        for action in ("d", "u"):
            channel.sendto(f"k {action} {code}".encode(), str(INPUT))

    def tap(x, y):
        for action in ("d", "u"):
            channel.sendto(f"t {action} {x} {y}".encode(), str(INPUT))

    def media(msg):
        channel.sendto(msg.encode(), str(control))

    def sound():
        size = audio.stat().st_size if audio.exists() else 0
        wait(lambda: audio.stat().st_size > size + 44100)

    def hidden():
        assert child.wait(timeout=3) == 0
        assert not INPUT.exists() and display.read_text().split()[1] == "0"
        frozen = display.read_bytes()
        sound()
        assert display.read_bytes() == frozen and not AUDIO.exists()

    try:
        open_screen()
        time.sleep(2.15)
        key(170)
        assert child.wait(timeout=3) == 0 and not INPUT.exists()
        open_screen()
        service = subprocess.Popen([*cmd, "--source"])
        wait(lambda: pid.exists() and int(pid.read_text()) == service.pid)
        wait(
            lambda: status()["wifi_hold"] == "1"
            and frame(s.root).getpixel((340, 26)) == (255, 72, 102)
        )
        subprocess.run([*cmd, "--source"], timeout=4, check=True)
        assert int(pid.read_text()) == service.pid
        print(
            "Offline Back and direct full-screen launch before service startup passed",
            flush=True,
        )
        key(218)
        wait(lambda: frame(s.root).getpixel((10, 62)) == (255, 81, 101))
        key(218)
        sound()
        wait(lambda: status().get("cover", "0") != "0")
        assert status()["state"] == "playing" and status()["title"] == "潮汐来信"
        assert art.read_bytes()[:2] == b"\xff\xd8"
        time.sleep(0.15)
        sleeve = frame(s.root).crop((16, 25, 167, 176)).tobytes()
        channel.sendto(b"w 16", str(INPUT))
        wait(lambda: volume.read_text().splitlines()[1] == "volume 43")
        print(
            "Source launch, singleton, system metadata, JPEG and wheel passed",
            flush=True,
        )
        key(170)
        key(170)
        key(170)
        hidden()
        assert status()["wifi_hold"] == "1"
        if check_handoff:
            check_handoff(channel, root)
        wait(lambda: int(status()["position"]) > 600)
        open_screen()
        wait(lambda: int(display.read_text().split()[0]) > 1)
        time.sleep(0.25)
        FOLDER.mkdir(exist_ok=True, parents=True)
        restored = frame(s.root)
        restored.save(FOLDER / "restored.png")
        assert restored.crop((16, 25, 167, 176)).tobytes() == sleeve
        assert (data / "playcalls").read_text().splitlines() == ["1"]
        child.terminate()
        hidden()
        print(
            "Home Back, background audio, reattach without replay and long Back passed",
            flush=True,
        )
        media("s")
        wait(lambda: status()["state"] == "paused", 1.45)
        assert (s.root / "dac").read_text().splitlines()[-1] == "c0044d1f 1"
        paused = audio.stat().st_size
        media("s")
        media("S4000")
        wait(lambda: status()["position"] == "4000")
        assert paused == audio.stat().st_size
        media("P")
        sound()
        media("P")
        media("p")
        wait(lambda: status()["state"] == "paused")
        media("p")
        sound()
        print(
            "Yield to local music, release before paused, seek and resume passed",
            flush=True,
        )
        media("n")
        wait(
            lambda: status().get("title") == "星河入海"
            and status()["state"] == "playing"
        )
        sound()
        media("b")
        wait(
            lambda: status().get("title") == "潮汐来信"
            and status()["state"] == "playing"
        )
        sound()
        out.write_text("plug:bluealsa 40\n")
        wait(
            lambda: (s.root / "devices").read_text().splitlines()[-1] == "plug:bluealsa"
        )
        sound()
        out.write_text("usb h42\n")
        wait(lambda: (s.root / "devices").read_text().splitlines()[-1] == "plughw:3,0")
        sound()
        media("S6400")
        wait(
            lambda: status().get("title") == "星河入海"
            and status()["state"] == "playing"
        )
        sound()
        print(
            "Background skip, previous, output switches and natural advance passed",
            flush=True,
        )
        open_screen()
        wait(lambda: int(display.read_text().split()[0]) > 0)
        key(170)
        wait(lambda: frame(s.root).getpixel((340, 26)) == (255, 72, 102))
        tap(348, 25)
        wait(lambda: frame(s.root).getpixel((340, 26)) != (255, 72, 102))
        for target in (320, 999):
            tap(115, 68)
            wait(
                lambda: json.loads((data / "prefs.json").read_text()).get("cliRate")
                == target
            )
        tap(110, 249)
        assert child.wait(timeout=4) == 0
        wait(lambda: status() == {"state": "stopped", "wifi_hold": "0"})
        assert not INPUT.exists() and not art.exists()
        open_screen()
        wait(
            lambda: status()["wifi_hold"] == "1"
            and frame(s.root).getpixel((340, 26)) == (255, 72, 102)
        )
        (data / "inline").touch()
        tap(82, 230)
        wait(lambda: frame(s.root).getpixel((10, 62)) == (255, 81, 101))
        frame(s.root).save(FOLDER / "heartbeat-entry.png")
        tap(253, 23)
        wait(
            lambda: status().get("title") == "星河入海"
            and status()["state"] == "playing"
        )
        sound()
        assert (data / "seeds").read_text().strip() == f"{1:032x}"
        assert (data / "requests").read_text().splitlines()[-1] == "999"
        key(170)
        wait(lambda: frame(s.root).getpixel((10, 106)) == (255, 81, 101))
        frame(s.root).save(FOLDER / "heartbeat.png")
        key(170)
        key(170)
        key(170)
        hidden()
        media("n")
        wait(
            lambda: status().get("title") == "潮汐来信"
            and status()["state"] == "playing"
        )
        sound()
        print(
            "Touch heartbeat, inline favorites, background skip and PCM passed",
            flush=True,
        )
        service.terminate()
        assert service.wait(3) == 0
        assert not any(
            f.exists() for f in (pid, control, listener, art, state, INPUT, volume)
        )
        no_orphans(s)
        print("Stop, shutdown and child cleanup passed", flush=True)
    finally:
        channel.close()
        for proc in (child, service):
            if proc and proc.poll() is None:
                proc.terminate()
                try:
                    proc.wait(4)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.wait()
        for item in paths:
            item.unlink(missing_ok=True)


if __name__ == "__main__":
    with oracle() as server:
        test(
            server,
            Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "build/package/.netease",
        )
