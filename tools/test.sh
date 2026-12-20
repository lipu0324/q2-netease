#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode="${1:-host}"
dir="$PWD/build/$mode"
case "$mode" in
    host|sanitize)
        dir="$PWD/build/desktop-$mode"
        export UBSAN_OPTIONS=halt_on_error=1
        "$dir/check-client"
        "$dir/check-graphics" "$PWD/build/assets/noto.otf"
        python3 tests/fixture.py "$dir/check-client"
        python3 tests/media.py "$dir/check-media"
        python3 tests/flow.py "$dir/q2-netease"
        python3 tests/personal.py "$dir/q2-netease" "$dir/mpv-adapter"
        python3 tests/desktop.py "$dir/q2-netease"
        ;;
    mips)
        for name in q2-netease check-client check-media check-graphics; do
            printf '#!/bin/bash\nexec %q %q "$@"\n' "$PWD/tools/qemu.sh" "$dir/$name" >"$dir/run-$name"
            chmod +x "$dir/run-$name"
        done
        "$dir/run-check-client"
        "$dir/run-check-graphics" "$PWD/build/assets/noto.otf"
        python3 tests/fixture.py "$dir/run-check-client"
        python3 tests/media.py "$dir/run-check-media"
        python3 tests/flow.py "$dir/run-q2-netease"
        python3 tests/personal.py "$dir/run-q2-netease" "$dir/mpv-adapter" --mips
        ;;
    release)
        build/cross/toolchain/bin/mipsel-q2-linux-gnu-gcc -std=gnu11 -Ibuild/mips-libs/include \
            -shared -fPIC -O2 -Wall -Wextra tests/hardware.c -o build/hardware.so
        python3 tests/release.py
        ;;
    *)
        echo "Usage: $0 host|sanitize|mips|release" >&2
        exit 2
        ;;
esac
