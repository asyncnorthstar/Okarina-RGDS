#!/bin/bash
# Build the Vulkan player with glslang and SPIRV-Tools for the target.
set -eu
src=tools/linux/vulkan
out=${LINUX_PLAYER:-${VK_OUT:-build/vk/play}}
mkdir -p "$out/obj"
# Use the developer renderer so an unsupported draw invalidates a trial.
flags=(-DBOSS_GAME -DBOSS_REPLAY -O2 -Wall -Wextra -Werror
       -I"$src" -Iapp/jni -Iapp/linux -Iruntime/pica -Iruntime/pica/replay)
if [[ -n ${LINUX_PLAYER:-} ]]; then flags+=(-DOOT3D_PLAYER_MODE=1); fi
if [[ ${TUNE_PLUS:-0} == 1 ]]; then
  flags+=(-O3 -mcpu=cortex-a55 -flto=thin)
  GAME_LDFLAGS="-flto=thin ${GAME_LDFLAGS:-}"
fi
files=("$src/replay-native.cpp" app/jni/{app,motion_core,input_core}.cpp
       app/linux/{evdev,main,kms,platform_linux,log_ring,drm_ops,cli,motion_iio,audio_alsa,alsa_ops,text,message,message_show}.cpp
       runtime/pica/*.cpp)
files+=(runtime/pica/replay/{replay,profile,pipeline,kept,hud,shaderlist}.cpp)
flags+=(-DPLUS_VULKAN -ffunction-sections -fdata-sections)
GAME_LDFLAGS="-Wl,--gc-sections ${GAME_LDFLAGS:-}"
for stage in vert frag; do
  glslangValidator --quiet -V "$src/compose.$stage" --vn "compose_$stage" -o "$out/compose.$stage.inc"
done
if [[ -n ${LINUX_PLAYER:-} ]]; then
  # Only the host needs Cairo. Never read a game image to build the player.
  "${HOSTCXX:-c++}" -std=c++20 -O2 -Wall -Wextra -Werror "$src/hud-art.cpp" \
    -l:libcairo.so.2 -o "$out/hud-art"
  "$out/hud-art" >"$out/hud-art.inc"
  flags+=(-DPLUS_HUD)
  flags+=(-DLIVE_CATALOG)
  files+=("$src/live-catalog.cpp")
fi
if [[ -n ${PLAY_ROM:-} ]]; then
  if [[ -n ${PLAY_CATALOG:-} || -n ${PLAY_RECIPES:-} ]]; then
    echo "PLAY_ROM generates its own catalogue" >&2
    exit 1
  fi
  PLAY_CATALOG="$out/rom-catalog"
  python3 "$src/rom-recipes.py" "$PLAY_ROM" "$PLAY_CATALOG"
fi
if [[ -n ${PLAY_CATALOG:-} ]]; then
  [[ -z ${PLAY_RECIPES:-} ]] || { echo "Choose PLAY_CATALOG or PLAY_RECIPES" >&2; exit 1; }
  python3 "$src/recipes.py" --precompile --catalog "$PLAY_CATALOG" > "$out/recipes.inc"
elif [[ -n ${PLAY_RECIPES:-} ]]; then
  python3 "$src/recipes.py" "$PLAY_RECIPES" > "$out/recipes.inc"
else
  echo 'static const BootRecipe recipes[] = {};' > "$out/recipes.inc"
fi
sh tools/launcher-fonts.sh "$out"
flags+=(-DPLAY_PREPARE -I"$out")
files+=("$src/play-shader.cpp" app/linux/launcher.cpp)
GAME_LDFLAGS="${GAME_LDFLAGS:-} -lglslang -lglslang-default-resource-limits -lSPIRV -lSPIRV-Tools-opt -lSPIRV-Tools"
objects=()
pids=()
join_batch() {
  local pid
  for pid in "${pids[@]}"; do wait "$pid"; done
  pids=()
}
jobs=$(sh tools/jobs.sh)
for file in "${files[@]}"; do
  obj="$out/obj/${file//\//_}.o"
  objects+=("$obj")
  sh tools/compile.sh ${CXX:-g++} "${flags[@]}" -std=c++20 -fno-exceptions -fno-rtti -c "$file" -o "$obj" &
  pids+=("$!")
  if (( ${#pids[@]} >= jobs )); then join_batch; fi
done
join_batch
sh tools/compile.sh ${CC:-gcc} "${flags[@]}" -Wno-unused-function -c "$src/boss-vk.c" -o "$out/native.o"
${CXX:-g++} -o "$out/okarina-linux" "$out/native.o" "${objects[@]}" ${GAME_LDFLAGS:-} \
  -static-libstdc++ -static-libgcc -Wl,--no-undefined -ldrm -lasound -lpthread -lm -l:libvulkan.so.1
