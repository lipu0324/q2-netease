#!/bin/bash
# Build a disposable, networkless MIPS system. Never mount the image on the host.
set -euo pipefail
cd "$(dirname "$0")/../.."
root=$PWD
vm="$root/build/vm"
pkg="$root/build/package/.netease"
cc="$root/build/cross/toolchain/bin/mipsel-q2-linux-gnu-"
export ARCH=mips CROSS_COMPILE="$cc"
version=5.10.258
kernel="$vm/linux-$version"
mkdir -p "$vm"
if [[ ! -d "$kernel" ]]; then
    echo "9e7ccb1efc5796e6f8398b778a8b25f7e227e7c54ef5caf6377b8c37d66fb4e5  build/cross/dl/linux-$version.tar.xz" | sha256sum -c
    tar -xJf "build/cross/dl/linux-$version.tar.xz" -C "$vm"
fi
if [[ ! -f "$kernel/vmlinux" || tests/vm/kernel.config -nt "$kernel/vmlinux" ]]; then
    make -C "$kernel" KCONFIG_ALLCONFIG="$root/tests/vm/kernel.config" allnoconfig
    make -C "$kernel" -j16 vmlinux
fi
busy=$(python3 - <<'PY' | tail -1
import runpy
print(runpy.run_path("tools/toolchain.py")["thirdparty"].build("busybox",{})/"bin/busybox")
PY
)
sysroot=$("${cc}gcc" -print-sysroot)
tmp=$(mktemp -d "$vm/guest.XXXXXXXX")
trap 'rm -rf "$tmp"' EXIT
g="$tmp/root"
mkdir -p "$g"/{bin,dev,proc,sys,tmp,card,lib,etc,account,test/cli/node_modules/@music163/ncm-cli/dist,test/userdata}
cp -aL "$pkg" "$g/card/.netease"
cp "$busy" "$g/bin/busybox"
for name in sh cat which env ls uname id; do ln -s busybox "$g/bin/$name";done
echo 'root:x:0:0:root:/:/bin/sh' >"$g/etc/passwd"
echo 'player:x:1000:1000:player:/account:/bin/sh' >>"$g/etc/passwd"
echo 'player:x:1000:' >"$g/etc/group"
echo '127.0.0.1 localhost' >"$g/etc/hosts"
for lib in ld-linux-mipsn8.so.1 libc.so.6 libm.so.6 librt.so.1 libdl.so.2 libpthread.so.0 \
           libresolv.so.2 libnss_files.so.2 libnss_dns.so.2 libgcc_s.so.1; do
    cp -L "$sysroot/lib/$lib" "$g/lib/"
done
for lib in libssl.so.1.1 libcrypto.so.1.1 libasound.so.2 libz.so.1 libcurl.so.4;do
    cp -L "build/mips-libs/lib/$lib" "$g/lib/"
done
cp -L build/mpv-libs/lib/*.so.[0-9] build/mpv-libs/lib/*.so.[0-9][0-9] "$g/lib/"
"${cc}strip" "$g"/lib/*.so.*
checks=${Q2_VM_CLI_CHECKS:-1}
[[ "$checks" =~ ^[123]$ ]] || { echo "Q2_VM_CLI_CHECKS must be 1..3" >&2;exit 2; }
reserve=${Q2_VM_RESERVE_MIB:-0}
[[ "$reserve" =~ ^([0-9]|[1-5][0-9]|6[0-4])$ ]] || { echo "Q2_VM_RESERVE_MIB must be 0..64" >&2;exit 2; }
"${cc}gcc" -Wall -O2 -Wl,-z,noexecstack -DRESERVE_MIB="$reserve" -DCLI_CHECKS="$checks" tests/vm/init.c -o "$g/init"
"${cc}gcc" -Wall -O2 -fPIC -shared -Ibuild/mips-libs/include tests/hardware.c -o "$g/hw.so"
ln -s /card/.netease/assets "$g/test/assets"
for name in node mpv mpv-core;do ln -s "/card/.netease/cli/$name" "$g/test/cli/$name";done
cp cli/setup.cjs "$g/test/cli/"
echo '{"main":"dist/index.js"}' >"$g/test/cli/node_modules/@music163/ncm-cli/package.json"
cp tests/cli.cjs "$g/test/cli/node_modules/@music163/ncm-cli/dist/index.js"
: >"$g/test/userdata/cover"
if [[ ! -f build/samples/song.mp3 ]]; then
    PYTHONPATH="tests${PYTHONPATH:+:$PYTHONPATH}" python3 -c 'from fixture import test_media; test_media()'
fi
cp build/samples/song.mp3 "$g/test/userdata/"
echo '{"appId":"vm-only","mode":"cli"}' >"$g/account/config.json"
openssl genpkey -algorithm RSA -pkeyopt rsa_keygen_bits:2048 -out "$g/account/private.pem" 2>/dev/null
cp "$g"/account/* "$g/test/userdata"
truncate -s 192M "$tmp/system.ext2"
mkfs.ext2 -q -F -d "$g" "$tmp/system.ext2"
for name in /account /account/private.pem /test/userdata /test/userdata/private.pem;do
    debugfs -w -R "set_inode_field $name uid 1000" "$tmp/system.ext2" 2>/dev/null
done
timeout 390 qemu-system-mipsel -M malta -cpu P5600 -m 128 \
    -nodefaults -nographic -no-reboot -monitor none -serial stdio -nic none \
    -object rng-random,id=entropy,filename=/dev/urandom -device virtio-rng-pci,rng=entropy \
    -drive file="$tmp/system.ext2",format=raw,if=none,id=disk -device virtio-blk-pci,drive=disk \
    -kernel "$kernel/vmlinux" -append "root=/dev/vda rw console=ttyS0,115200 init=/init panic=2" \
    | tee "$vm/console.log"
grep -q "VM PASSED" "$vm/console.log"
