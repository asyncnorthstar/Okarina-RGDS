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
  -DBOSS_GAME -DBOSS_REPLAY -DPLUS_VULKAN -DOKARINA_VK_DISPLAY -DLIVE_CATALOG \
  -I"$src" -I"$out" -Itests/tools -ffunction-sections -fdata-sections -Wl,--gc-sections \
  tests/tools/vulkan-display.c -l:libvulkan.so.1 -lm -o "$out/check"
"$out/check"
