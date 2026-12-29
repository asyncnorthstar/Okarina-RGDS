#!/bin/sh
# Cross-build BananaOS with NDK Clang and an arm64 Debian 12 sysroot.
#   sh tools/linux/build.sh [out-dir]     player, guest, driver and installer
#   sh tools/linux/build.sh --image       prepare the sysroot image (once)
#   sh tools/linux/build.sh --check       exit 3 if the cross-build is unavailable
set -eu
cd "$(dirname "$0")/../.."
image=${OKARINA_LINUX_IMAGE:-localhost/okarina-linux-arm64:12}
case "${1:-}" in
  --image) exec podman build --arch arm64 -t "$image" -f tools/linux/Containerfile tools/linux ;;
  --check)
    for tool in glslangValidator qemu-aarch64 readelf; do
      command -v "$tool" >/dev/null || { echo "build-linux: missing $tool" >&2; exit 3; }
    done
    [ -f build/linux-vulkan/sysroot/.ready ] || podman image exists "$image" ||
      { echo "build-linux: no sysroot or image $image" >&2; exit 3; }
    exit 0 ;;
esac
# Concurrent app tests share the sysroot and the Linux output directory.
mkdir -p build
exec 9>build/.linux-build.lock
flock 9
# Use the player's sysroot, compiler and link flags for both installer helpers.
bin=${1:-build/linux-arm64}
set -- "$bin" "$image" "$bin"
. tools/linux/vulkan/release.sh
compile() {
  # shellcheck disable=SC2086
  $CXX -std=c++20 -Wall -Wextra -Werror -fno-exceptions -fno-rtti "$@" \
    $GAME_LDFLAGS -static-libstdc++ -static-libgcc -Wl,--no-undefined
}
# The standalone installer draws through DRM even before unpacking the loader.
sh tools/launcher-fonts.sh "$bin"
compile -O2 -ffunction-sections -fdata-sections -Wl,--gc-sections -s \
  -Iapp/jni -Iapp/linux -I"$bin" -o "$bin/okarina-ui" app/linux/launcher_ui.cpp app/linux/message.cpp \
  app/linux/message_show.cpp app/linux/text.cpp app/linux/launcher.cpp app/linux/kms.cpp app/linux/drm_ops.cpp \
  app/linux/evdev.cpp -ldrm
compile -O2 -DROMTOOL_NO_MAIN -Iapp/linux -Iromtool/src -o "$bin/okarina-import" \
  app/linux/import_main.cpp app/linux/import_cache.cpp romtool/src/romtool.cpp -lpthread
# Check the actual AArch64 code, including the NEON ETC1 decoder.
compile -O2 -Iruntime/pica -Itests/pica -o "$bin/t_texture" tests/pica/t_texture.cpp runtime/pica/*.cpp
arm64() {
  qemu-aarch64 "$lib/ld-linux-aarch64.so.1" \
    --library-path "$bin/vulkan:$lib:$sys/usr/lib/aarch64-linux-gnu:$sys/lib/aarch64-linux-gnu" "$@"
}
arm64 "$bin/t_texture"
arm64 "$bin/okarina-import" 2>&1 | head -n 1
grep -aq 'player mode: a draw the renderer cannot make is left out' "$bin/okarina-linux" ||
  { echo "build-linux: missing player mode" >&2; exit 1; }
arm64 "$bin/okarina-linux" --help | head -n 1
arm64 "$bin/okarina-linux" --files /tmp --image c --romfs /r:0:1 --card /dev/null 2>&1 |
  grep '^FAIL kms: /dev/null has no KMS resources'
echo "build-linux: $bin/okarina-linux $bin/okarina-import"
