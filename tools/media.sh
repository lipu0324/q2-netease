#!/bin/bash
# Build just the in-process demuxers/decoders. There are no FFmpeg network or file protocols.
set -eu
cd "$(dirname "$0")/.."
root=$PWD
target=${1:-host}
dest=$root/build/$target-libs
flags=(--disable-x86asm)
if [[ $target == mips ]]; then
    flags=(--enable-cross-compile --arch=mipsel --target-os=linux --cpu=mips32r2
        --cross-prefix="$root/build/cross/toolchain/bin/mipsel-q2-linux-gnu-" --disable-asm
        --extra-cflags="-mfp64 -mnan=2008 -mabs=2008 -march=mips32r2 -I$dest/include"
        --extra-ldflags="-L$dest/lib")
fi
mkdir -p "build/$target-media"
cd "build/$target-media"
"$root/build/vendor/media/configure" --prefix="$dest" "${flags[@]}" \
    --disable-everything --disable-programs --disable-doc --disable-network --disable-autodetect \
    --disable-avdevice --disable-avfilter --disable-debug --disable-pthreads --disable-iconv \
    --enable-small --enable-zlib --enable-swscale --enable-swresample \
    --enable-decoder=mp3float,aac,flac,alac,pcm_s16le,pcm_s24le,mjpeg,png \
    --enable-parser=mpegaudio,aac,flac --enable-demuxer=mp3,mov,aac,flac,wav
make -j"${JOBS:-10}" install
