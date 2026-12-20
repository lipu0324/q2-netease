#!/bin/bash
# Cross-build the upstream CLI's runtime with the device's ABI.
set -eu
cd "$(dirname "$0")/.."
root=$PWD
ver=18.20.8
sha=36a7bf1a76d62ce4badd881ee5974a323c70e1d8d19165732684e145632460d9
archive=build/dl/node.tar.xz
if [[ ! -f $archive ]]; then
    curl -fLSs --retry 3 "https://nodejs.org/dist/v$ver/node-v$ver.tar.xz" -o "$archive"
fi
echo "$sha  $archive" | sha256sum -c
[[ -d build/node-v$ver ]] || tar -C build -xf "$archive"
export PATH="$root/build/cross/toolchain/bin:$PATH"
export CC=mipsel-q2-linux-gnu-gcc CXX=mipsel-q2-linux-gnu-g++
export AR=mipsel-q2-linux-gnu-ar RANLIB=mipsel-q2-linux-gnu-ranlib
export CC_host=gcc CXX_host=g++ AR_host=ar
export CXXFLAGS="-mfp64 -mnan=2008 -mabs=2008"
export CFLAGS="$CXXFLAGS"
cd "build/node-v$ver"
# V8 MIPS32 uses a signed 32-bit immediate. Resolve the ambiguous null operand.
sed -i 's/Operand(static_cast<int64_t>(0))/Operand(static_cast<int32_t>(0))/' deps/v8/src/compiler/backend/mips/code-generator-mips.cc
./configure --dest-cpu=mipsel --dest-os=linux --cross-compiling \
    --with-mips-arch-variant=r2 --with-mips-fpu-mode=fp64 --with-mips-float-abi=hard \
    --openssl-no-asm --with-intl=small-icu --without-npm --without-corepack --without-inspector --partly-static --ninja
# V8 host tools must have the target's pointer width, including their ICU objects.
sed -i 's/-m64/-m32/g' out/Release/obj.host/tools/icu/*.ninja
sed -i 's@asm/x64/@asm/ia32/@g' out/Release/obj.host/tools/v8_gypfiles/v8_base_without_compiler.ninja
# Use the generic little-endian 32-bit configuration for the target.
sed -i "s@linux-x86_64/no-asm@linux-elf/no-asm@g; s/-m64 /-mabi=32 /g" out/Release/obj/deps/openssl/*.ninja
sed -i "/^libs =/s/$/ -l:libatomic.a/" out/Release/obj/deps/openssl/openssl-cli.ninja
sed -i "s/ -latomic/ -l:libatomic.a/g" out/Release/obj/node*.ninja
ninja -w dupbuild=warn -C out/Release -j"${JOBS:-10}" node
