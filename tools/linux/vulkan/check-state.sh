#!/bin/bash
# Compare every displayed frame after restoration with the boot replay.
set -euo pipefail
d=build/vk/fight
awk '$1 == "frame" && $2 >= 7501 { print }' build/vk/encounter/renderer.log >"$d/boot.digest"
grep '^frame ' "$d/renderer.log" >"$d/restored.digest"
diff -u "$d/boot.digest" "$d/restored.digest"
echo "Identical Vulkan screen digests after restore"
