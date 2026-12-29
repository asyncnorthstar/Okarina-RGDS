#!/bin/sh
# Use host Vulkan if present. A Linux cross-build also provides the
# platform-independent Vulkan headers on hosts with only a loader.
set -eu
out=$1
src=tools/linux/vulkan
cc=${CC:-cc}
mkdir -p "$out"
if ! command -v glslangValidator >/dev/null; then
  echo 'skip: Vulkan display test needs glslangValidator'
  exit 0
fi
for stage in vert frag; do
  glslangValidator --quiet -V "$src/compose.$stage" --vn "compose_$stage" -o "$out/compose.$stage.inc"
done
set -- -idirafter build/linux-vulkan/usr/include
if ! "$cc" "$@" -x c - -l:libvulkan.so.1 -o "$out/probe" >/dev/null 2>&1 <<'EOF'
#include <vulkan/vulkan.h>
int main(void) { return 0; }
EOF
then
  echo 'skip: Vulkan display test needs Vulkan headers and loader'
  exit 0
fi
"$cc" "$@" -std=gnu11 -Wall -Wextra -Werror -Wno-unused-function -O2 \
  -DBOSS_GAME -DBOSS_REPLAY -DPLUS_VULKAN -DLIVE_CATALOG -DPLUS_HUD \
  -I"$src" -I"$out" -Itests/tools -ffunction-sections -fdata-sections -Wl,--gc-sections \
  tests/tools/vulkan-display.c -l:libvulkan.so.1 -lm -o "$out/check"
"$out/check"

# The player needs a single graphics device. Keep this test off hardware.
for driver in "/usr/share/vulkan/icd.d/lvp_icd.$(uname -m).json" /usr/share/vulkan/icd.d/lvp_icd.json; do
  if [ -f "$driver" ]; then
    set -- "$@" -DBOSS_GAME -DBOSS_REPLAY -DPLUS_VULKAN -DLIVE_CATALOG \
      -I"$src" -I"$out" -Itests/tools -Itests/pica -Iruntime/pica -Iruntime/pica/replay \
      -ffunction-sections -fdata-sections
    "$cc" "$@" -std=gnu11 -DOKARINA_DISPLAY_BACKEND='"vulkan-offscreen.h"' \
      -c "$src/boss-vk.c" -o "$out/boss.o"
    "${CXX:-c++}" "$@" -std=c++20 -Wall -Wextra -Werror -fno-exceptions -fno-rtti \
      tests/tools/vulkan-empty.cpp "$src/replay-native.cpp" runtime/pica/replay/pipeline.cpp \
      runtime/pica/replay/replay.cpp runtime/pica/pica.cpp "$out/boss.o" \
      "${BUILD:-build}/libpica_vk.a" "${BUILD:-build}/libpica.a" \
      -Wl,--gc-sections -l:libvulkan.so.1 -o "$out/empty"
    for mode in empty player diagnostic backend depth; do
      (cd "$out" && VK_DRIVER_FILES="$driver" VK_ICD_FILENAMES="$driver" KEEP_COMMANDS=1 \
        SECOND_COMMAND=1 SUBMIT_FIRST=1 OVERLAP=1 DEFER_IDLE=1 REUSE_STATE=1 \
        ./empty "$mode" >"$mode.log")
      grep -Fx "ok:   Vulkan draw handling $mode" "$out/$mode.log"
    done
    # Run each boot in a fresh process with one private application cache.
    echo '#version 450
void main() { gl_Position = vec4(0,0,0,1); }' >"$out/boot.vert"
    echo '#version 450
layout(location=0) out vec4 colour;
void main() { colour = vec4(1); }' >"$out/boot.frag"
    for stage in vert frag; do
      glslangValidator --quiet -V "$out/boot.$stage" --vn "boot_$stage" -o "$out/boot.$stage.inc"
    done
    set -- "$@" -DPLAY_PREPARE -Iapp/jni
    "$cc" "$@" -std=gnu11 -DOKARINA_DISPLAY_BACKEND='"vulkan-offscreen.h"' \
      -c "$src/boss-vk.c" -o "$out/boot.o"
    "${CXX:-c++}" "$@" -std=c++20 -Wall -Wextra -Werror -pthread \
      tests/tools/vulkan-boot.cpp "$out/boot.o" -Wl,--gc-sections -l:libvulkan.so.1 -o "$out/boot"
    cache=$(mktemp -d "$out/cache.XXXXXX")
    for mode in cancel cold warm; do
      (cd "$cache" && VK_DRIVER_FILES="$driver" VK_ICD_FILENAMES="$driver" KEEP_COMMANDS=1 \
        SECOND_COMMAND=1 PACK_VERTEX=1 VK_PARALLEL_BOOT=1 VK_BOOT_WORKERS=2 \
        XDG_CACHE_HOME="$PWD" timeout 30 ../boot "$mode")
    done
    exit 0
  fi
done
echo 'skip: Vulkan empty pass test needs Lavapipe'
