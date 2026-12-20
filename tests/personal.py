"""Offline CLI adapter tests with real mpv decoding generated tones."""

import argparse
import json
import os
import shutil
import shlex
import socket
import time
from pathlib import Path
from fixture import oracle, ROOT
from flow import Session


def target_exe(path, exe, simulated):
    if simulated:
        tool = shutil.which("qemu-mipsel")
        assert tool
        path.write_text(
            "#!/bin/sh\nexport PATH="
            + shlex.quote(str(Path(tool).parent))
            + ":$PATH\nexec "
            + shlex.join([str(ROOT / "tools/qemu.sh"), str(exe)])
            + ' "$@"\n'
        )
        path.chmod(0o755)
    else:
        path.symlink_to(Path(exe).resolve())


def prepare(s, adapter, mips):
    data = s.root / "userdata"
    (data / "config.json").write_text('{"appId":"simulation","mode":"cli"}')
    (data / "song.mp3").symlink_to(ROOT / "build/samples/song.mp3")
    (data / "cover").write_text(s.url + "/files/tide.png")
    cli = s.root / "cli"
    pkg = cli / "node_modules/@music163/ncm-cli"
    (pkg / "dist").mkdir(parents=True)
    (pkg / "package.json").write_text('{"main":"dist/index.js"}')
    (pkg / "dist/index.js").symlink_to(ROOT / "tests/cli.cjs")
    shutil.copy(ROOT / "cli/setup.cjs", cli)
    target_exe(cli / "node", shutil.which("node"), False)
    target_exe(cli / "mpv", adapter, mips)
    target_exe(
        cli / "mpv-core",
        ROOT / "build/mpv-libs/bin/mpv" if mips else shutil.which("mpv"),
        mips,
    )


def no_orphans(s):
    children = s.root / "userdata/children"
    if not children.exists():
        return
    deadline = time.monotonic() + 1.5
    for pid in children.read_text().splitlines():
        while Path("/proc", pid).exists() and time.monotonic() < deadline:
            time.sleep(0.03)
        assert not Path("/proc", pid).exists(), ("remaining child", pid)


def interrupt_player(data):
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as ipc:
        ipc.settimeout(2)
        ipc.connect(str(data / "mpv.sock"))
        ipc.sendall(b'{"command":["quit"]}\n')


def run(args):
    with oracle() as s:
        prepare(s, args.adapter, args.mips)
        data = s.root / "userdata"
        (data / "source").write_text(s.url + "/files/song.mp3")
        s.drop = 1
        with Session(s, args.binary) as app:
            app.wait(qr=801, waiting=False)
            app.wait(page="home")
            app.key()
            app.wait(page="songs", count=5, pending=False)
            app.tap(120, 113)
            app.wait(toast="暂无播放权限", queue=0)
            (data / "timeout").touch()
            app.tap(130, 70)
            app.wait(page="details", phase="playing", lines=7, art=320)
            assert (data / "playcalls").read_text().splitlines() == ["1", "1"]
            print("CLI daemon startup timeout retried once", flush=True)
            deadline = time.monotonic() + 4
            while len(s.ranges) < 2 and time.monotonic() < deadline:
                time.sleep(0.05)
            assert any(start > 0 for _, start in s.ranges), s.ranges
            (data / "source").unlink()
            print("CLI login, HTTPS and mpv network recovery passed", flush=True)
            app.key(171)
            p = app.wait(phase="paused")
            time.sleep(0.3)
            assert p["position"] == app.event()["position"]
            app.open_queue()
            app.tap(187, 245)
            p = app.wait(phase="paused", position=(187 - 22) * p["duration"] // 331)
            assert p["position"] >= 4000, p
            assert app.event("screen").getpixel((161, 252)) == (255, 81, 101)
            app.key(170)
            app.wait(page="details")
            calls = (data / "playcalls").read_bytes()
            pos = app.event()["position"]
            for rate in (320, 999, 1999, 128):
                app.tap(142, 273)
                app.wait(page="details", rate=rate, phase="paused", position=pos)
            for case in ("unsupported", "late", "ok"):
                if case != "ok":
                    (data / case).touch()
                for order in (2, 3):
                    app.tap(36, 273)
                    app.wait(page="details", order=order, phase="paused", position=pos)
                app.tap(36, 273)
                if case == "unsupported":
                    app.wait(toast="当前 CLI 未提供心动模式")
                elif case == "late":
                    app.tap(36, 273)
                    time.sleep(1.15)
                else:
                    app.wait(order=4, queue=3, phase="paused", position=pos)
                    assert (data / "seeds").read_text().splitlines()[-1] == f"{1:032x}"
                    app.tap(36, 273)
                app.wait(order=0, page="details", queue=5, position=pos, phase="paused")
                if case != "ok":
                    (data / case).unlink()
            assert calls == (data / "playcalls").read_bytes()
            print(
                "Player heartbeat from current track, cancellation, rollback and CLI quality passed",
                flush=True,
            )
            app.key(171)
            app.wait(phase="playing")
            app.tap(87, 273)
            app.wait(page="details", liked=True)
            app.tap(87, 273)
            app.wait(liked=False)
            (data / "stall").touch()
            app.key(223)
            app.wait(index=3, phase="playing")
            deadline = time.monotonic() + 3
            while not (data / "stalled").exists() and time.monotonic() < deadline:
                time.sleep(0.05)
            assert (data / "stalled").exists()
            app.key(222)
            app.wait(index=0, phase="playing", lines=7, timeout=4)
            app.key(223)
            app.wait(index=3, phase="playing", lines=7)
            app.wait(page="details")
            app.open_queue()
            app.tap(347, 252)
            app.wait(index=4, phase="playing")
            print("CLI pause, seek, favorites, skip and EOF passed", flush=True)
            app.tap(139, 245)
            time.sleep(0.3)
            last = app.wait(index=4, phase="playing")["position"]
            assert last > 2500
            calls = data / "playcalls"
            before = len(calls.read_text().splitlines())
            app.key(171)
            p = app.wait(phase="paused")
            interrupt_player(data)
            time.sleep(0.4)
            app.tap(210, 245)
            last = (210 - 22) * p["duration"] // 331
            app.wait(phase="paused", position=last)
            assert app.event("screen").getpixel((199, 252)) == (255, 81, 101)
            assert len(calls.read_text().splitlines()) == before
            app.key(171)
            deadline = time.monotonic() + 8
            while (
                len(calls.read_text().splitlines()) == before
                and time.monotonic() < deadline
            ):
                time.sleep(0.05)
            resumed = app.wait(index=4, phase="playing")
            assert resumed["position"] >= last, resumed
            assert calls.read_text().splitlines()[before:] == ["5"]
            interrupt_player(data)
            app.wait(index=4, phase="idle", playingError="连接中断，点播放重试")
            assert calls.read_text().splitlines()[before:] == ["5"]
            app.key(171)
            app.wait(index=4, phase="playing")
            print(
                "CLI interruption, position recovery and retry limit passed", flush=True
            )
            app.key(170)
            app.wait(page="details")
            app.key(170)
            app.key(170)
            app.tap(76, 192)
            app.wait(title="我喜欢的音乐", count=31, pending=False)
            app.event("w -240")
            app.key()
            app.wait(offset=30, count=3, pending=False)
            app.key()
            app.wait(phase="playing", liked=True, song=f"{31:032x}")
            app.key(170)
            for case, error in [
                ("unsupported", "当前 CLI 未提供心动模式"),
                ("empty", "暂时没有心动推荐"),
                ("blocked", "心动推荐暂无可播歌曲"),
            ]:
                (data / case).touch()
                app.tap(248, 22)
                app.wait(title="心动模式", error=error, queue=2, song=f"{31:032x}")
                app.key(170)
                (data / case).unlink()
            (data / "late").touch()
            app.tap(248, 22)
            app.wait(title="心动模式", pending=True)
            app.key(170)
            (data / "late").unlink()
            app.wait(title="我喜欢的音乐", queue=2)
            app.tap(248, 22)
            app.wait(
                page="details",
                phase="playing",
                song=f"{4:032x}",
                index=1,
                queue=4,
                recommended=True,
            )
            assert (data / "seeds").read_text().splitlines()[-1] == f"{31:032x}"
            app.key(223)
            app.wait(phase="playing", liked=True, recommended=False, song=f"{1:032x}")
            app.key(170)
            app.key(170)
            app.key(170)
            print(
                "CLI heartbeat, unavailable, empty, cancellation, seed and skip passed",
                flush=True,
            )
            app.tap(85, 238)
            app.wait(page="lists", count=31, pending=False)
            app.event("w -240")
            app.key()
            app.wait(page="lists", offset=30, count=32, pending=False)
            app.event("w -248")
            app.key()
            app.wait(page="lists", offset=60, count=2, pending=False)
            app.key(170)
            app.tap(270, 238)
            app.wait(page="lists", count=1, pending=False)
            app.key()
            app.wait(page="songs", count=31)
            calls = (data / "calls").read_text()
            app.event("w -240")
            app.key()
            app.wait(offset=30, count=3, pending=False)
            assert (data / "calls").read_text() == calls + "playlist 30\n"
            app.key(170)
            app.key(170)
            (data / "play-json").touch()
            app.tap(280, 192)
            app.wait(page="songs", count=4)
            app.key()
            app.wait(phase="playing", radio=True)
            app.key(170)
            app.key(170)
            app.tap(349, 25)
            app.wait(page="settings")
            app.wait(rate=128)
            before = (data / "requests").read_text()
            for rate in (320, 999, 1999, 128, 320):
                app.key()
                app.wait(rate=rate, toast="下次播放时生效")
            assert (data / "requests").read_text() == before
            app.key(170)
            app.key(223)
            app.wait(phase="playing", song=f"{5:032x}")
            assert (data / "requests").read_text().splitlines()[-1] == "320"
            print(
                "All four CLI bitrate settings and next-track request passed",
                flush=True,
            )
        no_orphans(s)
        assert (data / ".cli-app").read_text() == "simulation"
        (data / "private.pem").unlink()
        with Session(s, args.binary) as app:
            app.wait(page="home", rate=320)
            app.tap(297, 25)
            app.wait(page="search")
            app.event("text 等待")
            app.tap(332, 25)
            app.wait(pending=True)
            time.sleep(0.2)
            app.key(170)
            app.key(170)
            app.wait(page="home")
            app.key()
            app.wait(count=5, pending=False, timeout=3)
            app.key(170)
            app.tap(297, 25)
            app.event("text 等待")
            app.tap(332, 25)
            app.wait(pending=True)
            time.sleep(0.25)
            t = time.monotonic()
        assert time.monotonic() - t < 3
        no_orphans(s)
        with Session(s, args.binary) as app:
            app.wait(page="home")
            app.tap(297, 25)
            app.event("text 大歌单")
            app.tap(332, 25)
            app.wait(page="songs", pending=False, count=31)
            app.event("w -240")
            app.key()
            app.wait(offset=30, count=32, pending=False)
            app.key(170)
            app.key(170)
            app.tap(297, 25)
            app.event("text 缺少编号")
            app.tap(332, 25)
            app.wait(page="songs", pending=False, count=1)
            before = (data / "calls").read_text().count("lyrics5")
            app.key()
            app.wait(page="details", phase="playing", lines=2)
            assert (data / "calls").read_text().count("lyrics5") == before + 1
            for mode in (2, 3, 4):
                app.tap(36, 273)
                app.wait(order=mode, page="details", song=f"{5:032x}")
            app.key(223)
            app.wait(order=4, phase="playing", song=f"{4:032x}", recommended=True)
            app.key(171)
            pos = app.wait(phase="paused")["position"]
            app.tap(36, 273)
            app.wait(
                order=0,
                phase="paused",
                position=pos,
                index=1,
                queue=2,
                song=f"{4:032x}",
            )
            app.key(222)
            app.wait(phase="playing", index=0, song=f"{5:032x}")
            print(
                "Heartbeat next track and original queue restore without restart passed",
                flush=True,
            )
            app.key(170)
            app.key(170)
            app.key(170)
            app.tap(297, 25)
            app.event("text 编号不符")
            app.tap(332, 25)
            app.wait(page="songs", pending=False, count=1)
            app.key()
            app.wait(playingError="缺少官方播放编号", phase="idle")
            print("CLI large list, missing and mismatched song IDs passed", flush=True)
        no_orphans(s)
        with Session(s, args.binary) as app:
            app.wait(page="home")
            app.tap(349, 25)
            app.tap(136, 199)
            app.wait(page="logout")
            app.tap(255, 213)
            app.wait(page="login", qr=801)
        no_orphans(s)
        assert not s.errors, s.errors
        print("CLI pagination, FM, saved session, logout and cancellation passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("binary")
    parser.add_argument("adapter")
    parser.add_argument("--mips", action="store_true")
    run(parser.parse_args())
