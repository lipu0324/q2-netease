import os
import sys
import time
import subprocess
from array import array
from fixture import oracle

with oracle() as s:

    def play(ext, mode="normal", code=0):
        name = "song." + ext
        pcm = s.root / "output.raw"
        pcm.unlink(missing_ok=True)
        result = subprocess.run(
            [
                sys.argv[1],
                str(s.root / "assets/ca.pem"),
                s.url,
                name,
                str((s.media / name).stat().st_size),
                str(pcm),
                mode,
            ],
            capture_output=True,
            text=True,
            timeout=35,
            env=dict(os.environ, NO_PROXY="127.0.0.1", no_proxy="127.0.0.1"),
        )
        assert result.returncode == code, (name, mode, result.returncode, result.stderr)
        if code or mode == "cancel":
            return
        samples = array("h", pcm.read_bytes())
        assert max(samples) > 500 and min(samples) < -500
        played, pos, retries = map(int, result.stdout.split())
        print(
            ext,
            mode,
            len(samples) // 2,
            "frames",
            played,
            "ms",
            retries,
            "retries",
            flush=True,
        )
        assert abs(played - len(samples) * 500 / 44100) < 2
        if mode == "trial":
            assert len(samples) == 2 * 2 * 44100
        elif mode == "pause":
            assert 1000 < played < 2000 and pos > 8700
        else:
            assert abs(played - 9000) < 100
        return samples

    for ext in ("mp3", "flac", "m4a", "wav", "aac"):
        normal = play(ext)
        s.drop = 1
        recovered = play(ext, "resume")
        assert recovered == normal, ext
        if ext == "mp3":
            s.no_range = True
            s.drop = 1
            assert play(ext, "no-range") == normal
            s.no_range = False
    play("mp3", "trial")
    play("mp3", "pause")
    s.drop = 6
    play("mp3", "failed", 3)
    s.drop = 0
    s.delay = 6
    start = time.monotonic()
    play("mp3", "cancel")
    assert time.monotonic() - start < 2.8
    assert any(n > 0 for _, n in s.ranges)
    print("media suite passed")
