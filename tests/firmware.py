"""Optional live handoff test with Q2 Pod's host firmware fixtures."""

import ctypes as C
import time

import background as app
import test_source as pod
from fixture import oracle, ROOT
from test_addon import CardGame, ap
from test_addon_wifi import Link, DOWN_MS


def test_direct_launch(fw):
    game = CardGame(fw, snake=(ROOT / "packaging/q2app").read_bytes())
    link = Link(fw, game.world)
    link.poll(0)
    assert not ap(fw).a[0].launched
    link.poll(1, 500)
    assert ap(fw).a[0].launched and not game.on()
    assert fw.fn("addon_games_last", C.c_int)() == 0
    fw.fn("addon_open", C.c_int, C.c_void_p, C.c_void_p)(0, None)
    assert game.on() == game.PID and fw.var("wheel_raw", C.c_int).value == 1
    game.world.files[b"/tmp/q2-snake"] = b"1234"
    game.exited = True
    game.poll()
    assert not game.on() and ap(fw).a[0].launched
    link.poll(0)
    link.poll(0, DOWN_MS + 1)
    assert not ap(fw).a[0].launched
    link.poll(1)
    assert ap(fw).a[0].launched


def test_home_and_handoff(fw):
    def handoff(channel, root):
        # The stock fixtures use a generic source slot called fm. Link that
        # slot to the release service's real status file and datagrams.
        host = pod.Source(fw, fm=(root / "q2app").read_bytes(), pause_after=None)
        pod.on_top(fw, b"home_page")

        def sendto(fd, data, n, flags, to, *_):
            if C.string_at(to + 2) == pod.FM_SOCK:
                channel.sendto(C.string_at(data, n), str(app.control))
            return n

        def sleep(ms, *_):
            time.sleep(ms / 1000)
            host.world.ms += ms
            host.state(b"fm", app.state.read_bytes())

        fw.mock("fw_sendto", sendto)
        fw.mock("sleep_ms", sleep)
        host.heard(b"fm", app.state.read_bytes())
        assert pod.owner(fw) == 4 and (1, 1, 0) in host.holds()
        assert pod.src_(fw).title.decode() == "潮汐来信"
        assert host.world.files[b"/tmp/q2-fm.out"].strip() == b"plughw:0,0 h40"
        for target in ("paused", "playing"):
            pod.key(fw, pod.KEY_PLAY)
            until = time.monotonic() + 2
            while time.monotonic() < until and app.status()["state"] != target:
                time.sleep(0.02)
            assert app.status()["state"] == target
            host.heard(b"fm", app.state.read_bytes())
        time.sleep(0.85)
        before = host.world.ms
        fw.fn("ringnav_start_player", C.c_int)()
        assert pod.owner(fw) == 1 and host.world.ms - before < 1500
        assert app.status()["state"] == "paused"
        print(
            "Firmware HOME keys passed, local handoff in", host.world.ms - before, "ms"
        )
        channel.sendto(b"P", str(app.control))
        time.sleep(0.9)

    with oracle() as server:
        app.test(server, ROOT / "build/package/.netease", handoff)
