#!/bin/sh
# Run every blit assertion and save the sharp frames for app/screen-check.py.
# The scaled comparison must match the host Vulkan output exactly at 1.6x
# (top, y=48) and 2.0x (bottom), and reject the wrong size or position.
# Usage: sh tests/app/check-screen.sh <g_blit> <scratch dir>    Prints "SCREEN-CHECK CHECK: PASS".
set -eu
cd "$(dirname "$0")/../.."
G=${1:?usage: check-screen.sh <g_blit> <scratch dir>}
OUT=${2:?usage: check-screen.sh <g_blit> <scratch dir>}
mkdir -p "$OUT"
rm -f "$OUT"/sharp-*.png "$OUT"/host-*.png
if ! timeout -s KILL 60 "$G" "$OUT" >"$OUT/g_blit.txt" 2>&1 ||
   [ "$(tail -n 1 "$OUT/g_blit.txt")" != "PASS blit" ]; then
  echo "SCREEN-CHECK CHECK: FAIL g_blit"
  cat "$OUT/g_blit.txt"
  exit 1
fi
bad=0
want() {  # want PASS|FAIL <screen-check arguments...>
  w=$1; shift
  got=$(python3 "$SC" "$@" 2>&1 || true)
  case "$got" in
    "SCREEN CHECK: $w "*) ;;
    *) echo "want $w: screen-check.py $*"; echo "  got: $got"; bad=1 ;;
  esac
}
S=$OUT
SC=${SCREEN_CHECK:-app/screen-check.py}  # a scratch copy for revert experiments
want PASS "$S/sharp-400.png" "$S/host-400.png" 0 48 0 --size 640x384
want PASS "$S/sharp-320.png" "$S/host-320.png" 0 0 0 --size 640x480
want FAIL "$S/sharp-400.png" "$S/host-400.png" 0 48 1
want FAIL "$S/sharp-400.png" "$S/host-400.png" 0 47 1 --size 640x384
want FAIL "$S/sharp-400.png" "$S/host-400.png" 0 0 1 --size 640x480
want FAIL "$S/sharp-320.png" "$S/host-320.png" 0 0 1 --size 641x480
want FAIL "$S/sharp-400.png" "$S/host-400.png" 0 48 1 --size 640x
[ "$bad" -eq 0 ] || { echo "SCREEN-CHECK CHECK: FAIL"; exit 1; }
echo "SCREEN-CHECK CHECK: PASS"
