"""Drive the real 375×320 UI with Q2 wheel, touch and key datagrams."""

import argparse
import json
import os
import subprocess
import time
from pathlib import Path
from PIL import Image
import zxingcpp
from fixture import oracle, ROOT


class Session:
    def __init__(self, server, binary):
        self.server = server
        self.p = subprocess.Popen(
            [binary, "--headless", "--fixture", server.url],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            env=dict(
                os.environ,
                Q2_APP_DIR=str(server.root),
                NO_PROXY="127.0.0.1",
                no_proxy="127.0.0.1",
            ),
        )
        self.folder = ROOT / "build/screens"
        self.folder.mkdir(exist_ok=True, parents=True)

    def __enter__(self):
        return self

    def __exit__(self, *args):
        if self.p.poll() is None:
            self.event("quit")
            assert self.p.wait(5) == 0

    def event(self, e="state"):
        self.p.stdin.write((e + "\n").encode())
        self.p.stdin.flush()
        if e == "screen":
            return Image.frombytes("RGB", (375, 320), self.p.stdout.read(375 * 320 * 3))
        return json.loads(self.p.stdout.readline())

    def wait(self, timeout=15, **kw):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            s = self.event()
            if all(s.get(k) == v for k, v in kw.items()):
                return s
            time.sleep(0.07)
        raise AssertionError((kw, s))

    def tap(self, x, y):
        self.event(f"t d {x} {y}")
        return self.event(f"t u {x} {y}")

    def swipe(self, x, y, end_x, end_y):
        self.event(f"t d {x} {y}")
        return self.event(f"t u {end_x} {end_y}")

    def open_queue(self):
        self.swipe(182, 278, 183, 95)
        self.wait(page="queue")

    def key(self, n=218):
        self.event(f"k d {n}")
        return self.event(f"k u {n}")

    def shot(self, name):
        image = self.event("screen")
        image.save(self.folder / (name + ".png"))
        return image


def run(binary):
    with oracle() as s:
        config = s.root / "userdata/config.json"
        config.rename(config.with_suffix(".bak"))
        with Session(s, binary) as app:
            app.wait(page="setup")
            app.shot("setup")
            config.with_suffix(".bak").rename(config)
            app.key()
            app.wait(qr=801, waiting=False)
            image = app.shot("login")
            code = zxingcpp.read_barcode(image)
            assert code and code.text == "https://example.invalid/music"
            app.wait(qr=802)
            app.wait(page="home")
            app.shot("home")
            print("scanned QR and authorized", flush=True)
        s.token = "renewed"
        with Session(s, binary) as app:
            app.wait(page="home")
            app.key()
            app.wait(page="songs", pending=False, count=7)
            assert any(op.endswith("refresh/v2") for op, _ in s.calls)
            app.shot("daily")
            app.key()
            app.wait(page="details", phase="playing", art=320, lines=5)
            app.key()
            app.wait(page="playing")
            cover = app.shot("playing")
            app.key(171)
            p = app.wait(phase="paused")
            assert cover.tobytes() == app.event("screen").tobytes()
            for x, y in [(348, 22), (186, 247), (187, 282), (1, 1), (374, 319)]:
                for page in ("lyrics", "details", "playing"):
                    app.tap(x, y)
                    app.wait(page=page, phase="paused", position=p["position"])
                assert cover.tobytes() == app.event("screen").tobytes()
            for page in ("details", "lyrics", "playing"):
                app.swipe(30, 125, 220, 116)
                app.wait(page=page)
            app.open_queue()
            app.tap(186, 252)
            assert app.wait(position=(186 - 22) * 9000 // 331)["phase"] == "paused"
            app.key(170)
            app.wait(page="playing")
            app.key(171)
            app.wait(phase="playing")
            app.key()
            app.wait(page="lyrics")
            app.shot("lyrics")
            app.open_queue()
            app.key(170)
            app.wait(page="lyrics")
            app.swipe(212, 127, 30, 130)
            app.wait(page="details")
            before = app.shot("details")
            app.wait(page="details", lyricRow=3, scrolling=False, timeout=4)
            after = app.event("screen")
            assert (
                before.crop((0, 0, 165, 320)).tobytes()
                == after.crop((0, 0, 165, 320)).tobytes()
            )
            assert (
                before.crop((169, 0, 375, 320)).tobytes()
                != after.crop((169, 0, 375, 320)).tobytes()
            )
            app.tap(87, 273)
            app.wait(page="details", liked=True)
            app.tap(87, 273)
            app.wait(page="details", liked=False)
            app.key(171)
            pos = app.wait(phase="paused")["position"]
            for rate in (999, 128, 192, 320):
                app.tap(142, 273)
                app.wait(page="details", rate=rate, position=pos, phase="paused")
            for order, count in [(2, 7), (3, 7), (4, 3), (0, 7)]:
                app.tap(36, 273)
                app.wait(
                    page="details",
                    order=order,
                    queue=count,
                    position=pos,
                    song="0",
                    phase="paused",
                )
            app.key(171)
            app.wait(phase="playing")
            print(
                "Details mode cycle, quality and uninterrupted track passed", flush=True
            )
            app.key()
            app.wait(page="playing")
            assert app.event("w 16")["volume"] == 32
            assert cover.tobytes() == app.event("screen").tobytes()
            print(
                "three player views, tap, both swipes, center, heart and wheel passed",
                flush=True,
            )
            app.key(223)
            app.wait(phase="playing", song="1", art=320)
            app.key(222)
            app.wait(phase="playing", song="0")
            app.key(170)
            app.wait(page="songs", phase="playing")
            app.tap(104, 291)
            app.wait(page="details", phase="playing")
            app.swipe(30, 125, 220, 116)
            app.wait(page="lyrics")
            app.swipe(180, 90, 180, 282)
            app.wait(page="songs", phase="playing")
            app.tap(339, 113)
            app.wait(queue=8)
            app.tap(343, 293)
            app.wait(page="queue", queue=8)
            app.tap(341, 112)
            app.wait(queue=7)
            app.tap(300, 23)
            app.wait(order=1)
            app.tap(300, 23)
            app.wait(order=2)
            app.tap(300, 23)
            app.wait(order=3)
            app.tap(300, 23)
            app.wait(order=0)
            app.key(170)
            app.key(170)
            app.wait(page="home")
            app.tap(76, 192)
            app.wait(page="songs", title="我喜欢的音乐", count=2, pending=False)
            s.failures["song/play/intelligence/get"] = 404
            app.tap(253, 23)
            app.wait(page="songs", title="心动模式", error="暂时没有心动推荐", queue=7)
            app.key(170)
            app.event("w 8")
            app.wait(cursor=-1)
            app.shot("heartbeat-focus")
            app.key()
            app.wait(
                page="details",
                phase="playing",
                song="4",
                queue=3,
                index=1,
                recommended=True,
            )
            app.open_queue()
            app.shot("heartbeat-queue")
            app.key(170)
            app.key(170)
            app.wait(page="songs", title="心动模式")
            app.key(170)
            app.wait(title="我喜欢的音乐")
            app.key(170)
            print(
                "Official IoT heartbeat, wheel, filtering, rollback and player entry passed",
                flush=True,
            )
            app.event("w -24")
            app.key()
            app.wait(page="lists", pending=False, count=2)
            app.key()
            app.wait(page="songs", count=31)
            app.event("w -240")
            app.key()
            app.wait(offset=30, pending=False, count=4)
            app.key(170)
            app.key(170)
            app.tap(270, 238)
            app.wait(page="lists", count=1, pending=False)
            app.key(170)
            app.tap(297, 25)
            app.wait(page="search")
            for x, y in [(302, 157), (302, 157), (300, 204), (60, 203)]:
                app.tap(x, y)
            assert "feng" in app.event()["hint"]
            app.shot("keyboard")
            app.tap(62, 108)
            assert app.event()["text"] == "风"
            app.tap(331, 26)
            app.wait(page="songs", count=2)
            app.key(170)
            app.key(170)
            app.tap(349, 25)
            app.wait(page="settings")
            app.key()
            app.wait(rate=999)
            app.key(170)
            app.tap(282, 192)
            app.wait(page="songs", count=4)
            app.event("w -16")
            app.key()
            app.wait(page="details", radio=True, queue=6, phase="playing")
            app.key(223)
            app.wait(index=3, phase="playing")
            app.open_queue()
            app.wait(page="queue", toast="")
            app.shot("queue")
            app.tap(348, 24)
            app.wait(queue=0, page="songs")
            print(
                "queue, radio, search, favorites, quality, navigation passed",
                flush=True,
            )
        with Session(s, binary) as app:
            app.wait(page="home", rate=999, history=1)
            s.failures["recommend/songlist/get/v2"] = 300
            app.key()
            app.wait(error="应用未获此接口权限")
            app.key()
            app.wait(page="songs", pending=False, count=7)
            app.event("w -40")
            app.key()
            app.wait(phase="playing", trial=True, duration=2000)
            app.wait(phase="idle", trial=False)
            app.key(170)
            app.key(170)
            app.tap(349, 25)
            app.wait(page="settings", toast="")
            app.shot("settings")
            app.tap(136, 199)
            app.wait(page="logout")
            s.expire = True
            app.tap(255, 213)
            app.wait(page="login", history=0, qr=800)
            s.expire = False
            app.key()
            app.wait(qr=801, waiting=False)
        starts = [b for b in s.reports if b["action"] == "startplay"]
        ends = [b for b in s.reports if b["action"] == "play"]
        assert any(b.get("alg") == "heartbeat-test" for b in starts)
        assert len(starts) == len(ends) > 2, (len(starts), len(ends))
        assert all(0 < b["time"] <= 9 for b in ends)
        assert any(b.get("isAudition") == 1 and b["time"] <= 2 for b in ends)
        assert all(
            b["id"] == e["id"] and b["startLogTime"] == e["startLogTime"]
            for b, e in zip(starts, ends)
        )
        print(
            "passed", len(s.calls), "requests", len(starts), "paired playback records"
        )


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("binary")
    run(parser.parse_args().binary)
