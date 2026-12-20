#!/bin/bash
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
sysroot=$("$root/build/cross/toolchain/bin/mipsel-q2-linux-gnu-gcc" -print-sysroot)
exec qemu-mipsel -cpu P5600 -L "$sysroot" -E LD_LIBRARY_PATH="$root/build/mips-libs/lib:$root/build/mpv-libs/lib" "$@"
