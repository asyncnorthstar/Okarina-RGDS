#!/bin/sh
# A standalone build puts everything under vulkan/. The package builder
# sources this script with a separate player directory and reuses the toolchain.
# The host NDK provides Clang and LLD. Only the guest uses the Android ABI.
set -eu
out=$1/vulkan
player=${3:-$out}
deps=$PWD/build/linux-vulkan
sys=$deps/sysroot
ndk=${ANDROID_NDK:-$HOME/Tools/android-sdk/ndk/27.2.12479018}/toolchains/llvm/prebuilt/linux-x86_64
mkdir -p "$out" "$sys"
python3 tools/linux/vulkan/deps.py "$deps"
if [ ! -f "$sys/.ready" ]; then
  podman run --rm --arch arm64 "$2" tar cf - lib usr/include usr/lib/gcc \
    usr/lib/aarch64-linux-gnu usr/lib/ld-linux-aarch64.so.1 >"$deps/sysroot.tar"
  tar xf "$deps/sysroot.tar" -C "$sys"
  rm -f "$deps/sysroot.tar"
  touch "$sys/.ready"
fi
lib=$deps/usr/lib/aarch64-linux-gnu
base="--target=aarch64-linux-gnu --sysroot=$sys --gcc-toolchain=$sys/usr -I$sys/usr/include/libdrm -idirafter $deps/usr/include"
export CC="$ndk/bin/clang $base" CXX="$ndk/bin/clang++ $base"
export GAME_LDFLAGS="-fuse-ld=lld -Wl,--allow-shlib-undefined -L$lib $lib/libc.so.6"
# No ROM-specific catalogue in a distribution build.
unset PLAY_ROM PLAY_CATALOG PLAY_RECIPES
PLUS_VULKAN=1 TUNE_PLUS=1 LINUX_PLAYER="$player" bash tools/linux/vulkan/game-build.sh
BOSS_GAME=1 sh tools/build-guest.sh "$player"
cp "$player/guest" "$player/libguest.so"
cp "$deps/usr/share/vulkan/icd.d/panfrost_icd.json" "$out/pan.json"
cp "$deps/NOTICES.txt" "$out/"
. tools/linux/vulkan/libraries.sh
for f in $vulkan_libs; do cp -L "$lib/$f" "$out/"; done
