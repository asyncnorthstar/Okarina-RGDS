#!/bin/bash
# Count Vulkan shader pairs in the encounter and optionally check the restore.
set -euo pipefail
if (( $# > 1 )) || [[ $# == 1 && $1 != --check-state ]]; then
  echo "usage: $0 [--check-state]" >&2
  exit 2
fi
src=tools/linux/vulkan
d=build/vk/fight
mkdir -p "$d"
cmake --build build --target pica-replay
loader=$(sed -n 's/^VULKAN_LOADER:FILEPATH=//p' build/CMakeCache.txt)
test -f "$loader"
${CXX:-c++} -std=c++20 -O2 -Wall -Wextra -Werror -fno-rtti -fno-exceptions \
  -I"$src" -Iruntime/pica -Iruntime/pica/replay -x c++ "$src/catalogue.inc" \
  -x none build/libpica_vk.a build/libpica.a "$loader" -o "$d/catalogue"
cap=build/vk/encounter
"$d/catalogue" "$cap/state/renderer.bin" "$cap"/cap/{capture,index}.bin >"$d/renderer.log"
grep '^pair ' "$d/renderer.log" >"$d/pairs.txt"
if (( $# )); then
  exec bash "$src/check-state.sh"
fi
