#!/bin/sh
# Launch via BananaOS's 3DS shelf for the game clocks.
set -eu
cd /data/okarina/replay/vk21/sequence
export XDG_CACHE_HOME="$PWD" XDG_RUNTIME_DIR="$PWD"
exec >inst-progress.log 2>&1
gpu=/sys/class/devfreq/fde60000.gpu
sample() {
  echo "$1 $(cat "$gpu/governor") $(cat "$gpu/cur_freq") $(cat /sys/class/thermal/thermal_zone0/temp) $(cat /sys/class/thermal/cooling_device*/cur_state | tr '\n' ' ') $(grep MemAvailable /proc/meminfo)"
}
trial() {
  sample "$1"
  LD_LIBRARY_PATH="$PWD/../lib" VK_DRIVER_FILES="$PWD/../lib/pan.json" \
      PAN_I_WANT_A_BROKEN_VULKAN_DRIVER=1 ./boss-vk sequence "$2" >"$1.log"
  test "$(grep -c '^frame ' "$1.log")" = 180
  sample end
}
trial inst-cache1 cache
trial inst-vk-inst1 vk-inst
trial inst-vk-inst2 vk-inst
trial inst-cache2 cache
export VERIFY=1
trial inst-verify-stream stream
trial inst-verify-cache cache
trial inst-verify-vk-inst vk-inst
echo finished
