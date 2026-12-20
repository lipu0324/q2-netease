"""Boot the SDL UI in a display-less environment and close it as the window system would."""

import os
import subprocess
import sys
import time
from fixture import oracle

with oracle() as s:
    env = dict(
        os.environ,
        Q2_APP_DIR=str(s.root),
        SDL_VIDEODRIVER="dummy",
        SDL_AUDIODRIVER="dummy",
        NO_PROXY="127.0.0.1",
        no_proxy="127.0.0.1",
    )
    app = subprocess.Popen([sys.argv[1], "--fixture", s.url], env=env)
    try:
        deadline = time.monotonic() + 18
        while time.monotonic() < deadline:
            assert app.poll() is None
            if any(op == "user/profile/get/v2" for op, _ in s.calls):
                break
            time.sleep(0.08)
        else:
            raise AssertionError("SDL client did not reach home")
        time.sleep(0.2)
    finally:
        app.terminate()
        assert app.wait(4) == 0
    print("SDL event loop, authorization and clean shutdown passed")
