#!/bin/bash
# Build from the app root. Q2_POD can point at a non-sibling firmware checkout.
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-host}
jobs="${JOBS:-8}"
python3 tools/prepare.py
case "$mode" in
    host|sanitize)
        [[ -f build/host-libs/lib/libavformat.a ]] || bash tools/media.sh host
        flags=(-G Ninja -DQ2_TESTING=ON -DCMAKE_BUILD_TYPE=Debug)
        if [[ $mode == sanitize ]]; then
            flags+=("-DCMAKE_CXX_FLAGS=-fsanitize=address,undefined -fno-omit-frame-pointer -no-pie")
        fi
        cmake -S . -B "build/desktop-$mode" "${flags[@]}"
        cmake --build "build/desktop-$mode" -j"$jobs"
        ;;
    mips|release)
        python3 tools/target-libs.py
        [[ -f build/mips-libs/lib/libavformat.a ]] || bash tools/media.sh mips
        test_mode=ON
        if [[ $mode == release ]]; then test_mode=OFF; fi
        cmake -S . -B "build/$mode" -G Ninja -DCMAKE_TOOLCHAIN_FILE=tools/mips.cmake \
            -DCMAKE_BUILD_TYPE=MinSizeRel -DQ2_TESTING="$test_mode"
        cmake --build "build/$mode" -j"$jobs"
        bash tools/mpv.sh
        if [[ $mode == release ]]; then
            bash tools/node.sh
            npm --prefix cli ci --ignore-scripts --omit=dev --no-audit --no-fund
            python3 tools/package.py
        fi
        ;;
    *)
        echo "Usage: $0 host|sanitize|mips|release" >&2
        exit 2
        ;;
esac
