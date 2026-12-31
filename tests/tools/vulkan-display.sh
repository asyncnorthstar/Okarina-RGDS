#!/bin/sh
# Use host Vulkan if present. A Linux cross-build also provides the
# platform-independent Vulkan headers on hosts with only a loader.
set -eu
out=$1
build=${BUILD:-build}
cc=${CC:-cc}
mkdir -p "$out"
if ! command -v glslangValidator >/dev/null; then
  echo 'skip: Vulkan display test needs glslangValidator'
  exit 0
fi
set -- -idirafter build/linux-vulkan/usr/include
if ! "$cc" "$@" -x c - -l:libvulkan.so.1 -o "$out/probe" >/dev/null 2>&1 <<'EOF'
#include <vulkan/vulkan.h>
int main(void) { return 0; }
EOF
then
  echo 'skip: Vulkan display test needs Vulkan headers and loader'
  exit 0
fi
sh tests/tools/build-vulkan.sh vulkan-display
vk=$(cd "$build/tools" && pwd -P)
"$vk/vulkan-display"

# The player needs a single graphics device. Keep this test off hardware.
for driver in "/usr/share/vulkan/icd.d/lvp_icd.$(uname -m).json" /usr/share/vulkan/icd.d/lvp_icd.json; do
  if [ -f "$driver" ]; then
    sh tests/tools/build-vulkan.sh vulkan-empty vulkan-boot
    for mode in empty player diagnostic backend depth; do
      (cd "$out" && VK_DRIVER_FILES="$driver" VK_ICD_FILENAMES="$driver" KEEP_COMMANDS=1 \
        SECOND_COMMAND=1 SUBMIT_FIRST=1 OVERLAP=1 DEFER_IDLE=1 REUSE_STATE=1 \
        "$vk/vulkan-empty" "$mode" >"$mode.log")
      grep -Fx "ok:   Vulkan draw handling $mode" "$out/$mode.log"
    done
    # Run each boot in a fresh process with one private application cache.
    cache=$(mktemp -d "$out/cache.XXXXXX")
    for mode in cancel cold warm; do
      (cd "$cache" && VK_DRIVER_FILES="$driver" VK_ICD_FILENAMES="$driver" KEEP_COMMANDS=1 \
        SECOND_COMMAND=1 PACK_VERTEX=1 VK_PARALLEL_BOOT=1 VK_BOOT_WORKERS=2 \
        XDG_CACHE_HOME="$PWD" timeout 30 "$vk/vulkan-boot" "$mode")
    done
    exit 0
  fi
done
echo 'skip: Vulkan empty pass test needs Lavapipe'
