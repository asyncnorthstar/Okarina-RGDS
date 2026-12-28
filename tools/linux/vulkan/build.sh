#!/bin/sh
# From the repository root. Set CC for a Linux cross toolchain.
set -eu
src=tools/linux/vulkan
out=${VK_OUT:-build/vk}
mkdir -p "$out"
test "$#" = 0 || { echo "usage: build.sh" >&2; exit 2; }
glslangValidator -V "$src/panel.comp" --vn panel -o "$out/panel.h"
glslangValidator -V "$src/panel.vert" --vn vertex -o "$out/vertex.h"
glslangValidator -V "$src/panel.frag" --vn fragment -o "$out/fragment.h"
${CC:-cc} -O2 -Wall -Wextra -Werror -I"$out" "$src/panel.c" -l:libvulkan.so.1 -o "$out/panel-vk"
${CC:-cc} -O2 -Wall -Wextra -Werror "$src/boss-vk.c" -l:libvulkan.so.1 -o "$out/boss-vk"
