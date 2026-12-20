#!/bin/bash
# Local playback backend required by ncm-cli. Use the firmware's FFmpeg ABI.
set -euo pipefail
cd "$(dirname "$0")/.."
root=$PWD
prefix=$PWD/build/mpv-libs
export PATH="$PWD/build/cross/toolchain/bin:$PATH"
tn=mipsel-q2-linux-gnu
while read -r digest archive url; do
    dst="build/vendor/${archive%.tgz}"
    file="build/dl/$archive"
    if [[ ! -f "$file" ]]; then curl -fsSL --retry 3 "$url" -o "$file"; fi
    echo "$digest  $file" | sha256sum -c
    if [[ ! -d "$dst" ]]; then
        mkdir -p "$dst"
        tar -xzf "$file" -C "$dst" --strip-components=1
    fi
done < tools/mpv.lock
mkdir -p "$prefix"/{lib/pkgconfig,include}
cat >build/meson-mips.ini <<EOF
[binaries]
c = '$tn-gcc'
cpp = '$tn-g++'
ar = '$tn-ar'
strip = '$tn-strip'
pkg-config = 'pkg-config'
[host_machine]
system = 'linux'
cpu_family = 'mips'
cpu = 'mips32r2'
endian = 'little'
[properties]
needs_exe_wrapper = true
pkg_config_libdir = '$prefix/lib/pkgconfig'
[built-in options]
c_link_args = ['-Wl,-rpath-link,$prefix/lib', '-Wl,-rpath-link,$root/build/mips-libs/lib','-static-libgcc']
cpp_link_args = ['-Wl,-rpath-link,$prefix/lib', '-static-libstdc++', '-static-libgcc']
EOF
meson_build() {
    local name=$1
    shift
    local dir=build/mpv-$name
    if [[ ! -f "$dir/build.ninja" ]]; then
        python3 -m mesonbuild.mesonmain setup --prefix="$prefix" --cross-file=build/meson-mips.ini \
            --buildtype=minsize --default-library=static -Dauto_features=disabled --wrap-mode=nofallback \
            "$dir" "build/vendor/$name" "$@"
    fi
    ninja -C "$dir" -j"${JOBS:-8}" install
}
if [[ ! -f "$prefix/lib/libfreetype.a" ]]; then
    cmake -S build/vendor/freetype -B build/mpv-ft -G Ninja -DCMAKE_TOOLCHAIN_FILE="$PWD/tools/mips.cmake" \
        -DCMAKE_INSTALL_PREFIX="$prefix" -DCMAKE_BUILD_TYPE=MinSizeRel -DBUILD_SHARED_LIBS=OFF \
        -DFT_DISABLE_ZLIB=ON -DFT_DISABLE_PNG=ON -DFT_DISABLE_HARFBUZZ=ON -DFT_DISABLE_BROTLI=ON -DFT_DISABLE_BZIP2=ON
    cmake --build build/mpv-ft -j8 --target install
fi
meson_build fribidi -Ddocs=false -Dtests=false -Dbin=false
meson_build harfbuzz -Dtests=disabled -Dutilities=disabled
meson_build ass -Drequire-system-font-provider=false
stock=$(python3 - <<'PY'
import runpy
t=runpy.run_path('tools/toolchain.py')['thirdparty']
print(t.build('ffmpeg',{}))
PY
)
stock=$(echo "$stock" | tail -n1)
for lib in libavcodec libavfilter libavresample libavformat libavutil libswresample libswscale; do
    cp -au "$stock/usr/lib/$lib.so"* "$prefix/lib/"
    cp -r "$stock/usr/include/$lib" "$prefix/include/"
    sed "s@=/usr@=$prefix@g" "$stock/usr/lib/pkgconfig/$lib.pc" > "$prefix/lib/pkgconfig/$lib.pc"
done
if ! grep -q pipe_output build/vendor/mpv/audio/out/ao_pcm.c; then
    patch -d build/vendor/mpv -p1 <tools/mpv-fifo.patch
fi
meson_build mpv -Dgl=disabled -Dgpl=false -Dbuild-date=false -Diconv=enabled -Dc_link_args="-Wl,-rpath-link,$prefix/lib,-rpath-link,$root/build/mips-libs/lib -static-libgcc -L$prefix/lib -l:libstdc++.a -latomic"
