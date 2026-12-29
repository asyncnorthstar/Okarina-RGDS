#!/bin/sh
# Savestates without RENAME_EXCHANGE: Android's shared storage (FUSE) answers
# renameat2's exchange with EINVAL, and the app's states live there. OOT3D_STATE_NO_EXCHANGE=1
# takes the guest's other way on the host (runtime/hle/state.cpp, no_exchange):
#   replace   a second save into the same <dir> replaces the first (its frame in meta.txt), with
#             neither <dir>.old nor <dir>.tmp left though the app had put its picture.ppm into the
#             first, and the new state loads; the same with the exchange
#   killed    a save killed between its two renames (<dir>.old, no <dir>): the next load puts the
#             old state back and loads it; the same before a save, which then replaces it
#   foreign   an unmarked, nonempty <dir>.old stays in place. The save is refused by
#             name and the old state stays at <dir>
# Usage: sh tests/guest/state_fuse.sh [guest-binary] [fixture-dir]
# Prints "STATE-FUSE: PASS <n> checks" or what failed and "STATE-FUSE: FAIL".
set -u
cd "$(dirname "$0")/../.."
G=${1:-build/guest/guest}
FX=${2:-build/fixtures/guest}
T=${STATE_DIR:-build/state-fuse}
rm -rf "$T"
mkdir -p "$T"
IMG=$FX/t_state_kinds.elf
fail=0
checks=0
ok() { checks=$((checks + 1)); }
bad() { echo "FAIL: $*"; fail=1; }
guest() { OOT3D_STATE_NO_EXCHANGE=1 sh tools/run-guest.sh "$IMG" 30 "$G" --gx-hash 1 "$@"; }
frame_of() { sed -n 's/^frame \([0-9]*\).*/\1/p' "$1/meta.txt" 2>/dev/null | head -n 1; }
saved() { grep -aq "^guest: STATE saved at frame $2 " "$1"; }
loaded() { grep -aq '^guest: STATE loaded from ' "$1"; }

# --- replace -------------------------------------------------------------------------------------
guest --save-dir "$T/sd1" --state-save-at 1 "$T/s" >"$T/a.log" 2>&1
saved "$T/a.log" 1 && ok || { bad "no first save: $(grep -a 'STATE\|STOP' "$T/a.log" | head -n 2)"; echo "STATE-FUSE: FAIL"; exit 1; }
[ -n "$(frame_of "$T/s")" ] && ok || bad "meta.txt names no frame: $(head -n 3 "$T/s/meta.txt" 2>/dev/null)"
first=$(frame_of "$T/s")
echo picture >"$T/s/picture.ppm"  # the app's (app/jni/state_picture.h): the old state goes with it
guest --save-dir "$T/sd2" --state-save-at 2 "$T/s" >"$T/b.log" 2>&1
saved "$T/b.log" 2 && ok || bad "the second save into the same dir was refused: $(grep -a 'STATE' "$T/b.log" | head -n 2)"
[ "$(frame_of "$T/s")" != "$first" ] && ok || bad "the second save did not replace the first (frame $(frame_of "$T/s"))"
[ ! -e "$T/s.old" ] && [ ! -e "$T/s.tmp" ] && ok || bad "s.old or s.tmp left: $(ls -d "$T"/s.* 2>/dev/null)"
guest --save-dir "$T/sd3" --state-load "$T/s" >"$T/c.log" 2>&1
loaded "$T/c.log" && ok || bad "the replaced state does not load: $(grep -a 'STATE\|FAIL' "$T/c.log" | head -n 2)"
echo picture >"$T/s/picture.ppm"
sh tools/run-guest.sh "$IMG" 30 "$G" --gx-hash 1 --save-dir "$T/sd2b" --state-save-at 2 "$T/s" >"$T/b2.log" 2>&1
saved "$T/b2.log" 2 && [ ! -e "$T/s.tmp" ] && [ ! -e "$T/s/picture.ppm" ] && ok ||
  bad "a save over a state with a picture, by the exchange: s.tmp or the old picture left"

# --- killed: <dir>.old and no <dir> --------------------------------------------------------------
before=$(frame_of "$T/s")
mv "$T/s" "$T/s.old"
guest --save-dir "$T/sd4" --state-load "$T/s" >"$T/d.log" 2>&1
grep -aq '^guest: STATE .* put back from ' "$T/d.log" && ok || bad "the load did not put s.old back: $(grep -a 'STATE' "$T/d.log" | head -n 2)"
loaded "$T/d.log" && [ "$(frame_of "$T/s")" = "$before" ] && [ ! -e "$T/s.old" ] && ok ||
  bad "after the put-back the old state is not loaded at s (s.old left: $([ -e "$T/s.old" ] && echo yes || echo no))"
mv "$T/s" "$T/s.old"
guest --save-dir "$T/sd5" --state-save-at 1 "$T/s" >"$T/e.log" 2>&1
grep -aq '^guest: STATE .* put back from ' "$T/e.log" && saved "$T/e.log" 1 && [ "$(frame_of "$T/s")" = "$first" ] &&
  [ ! -e "$T/s.old" ] && ok || bad "a save after a killed one: $(grep -a 'STATE' "$T/e.log" | head -n 3)"

# Simulate a kill before marker creation and after marker removal. The exchange
# leaves the old state at .tmp for cleanup, the two-rename fallback at .old.
for gap in mkdir exchange fallback; do
  slot=$T/$gap
  cp -R "$T/s" "$slot" || exit 1
  work=$slot.tmp
  if [ "$gap" = fallback ]; then work=$slot.old; fi
  mkdir "$work" || exit 1
  if [ "$gap" != mkdir ]; then
    touch "$work/OOT3DSST" && unlink "$work/OOT3DSST" || exit 1
  fi
  no_exchange=1
  if [ "$gap" = exchange ]; then no_exchange=0; fi
  OOT3D_STATE_NO_EXCHANGE=$no_exchange sh tools/run-guest.sh "$IMG" 30 "$G" --gx-hash 1 \
    --save-dir "$slot.sd" --state-save-at 2 "$slot" >"$slot.log" 2>&1
  saved "$slot.log" 2 && [ "$(frame_of "$slot")" = 2 ] && [ ! -e "$slot.tmp" ] &&
    [ ! -e "$slot.old" ] && ok || bad "$gap: empty work directory blocked replacement"
  guest --save-dir "$slot.load" --state-load "$slot" >"$slot.load.log" 2>&1
  grep -aq '^guest: STATE loaded from .*: frame 2,' "$slot.load.log" && ok ||
    bad "$gap: replacement did not load at frame 2"
done

# A refusal must preserve both the previous state and every unowned file.
cp -R "$T/s" "$T/foreign" || exit 1
mkdir "$T/foreign.tmp" || exit 1
echo mine >"$T/foreign.tmp/guest.bin"
guest --save-dir "$T/foreign.sd" --state-save-at 2 "$T/foreign" >"$T/foreign.log" 2>&1
grep -aq '^guest: STATE refused at frame 2: .*foreign.tmp exists and is not a state' "$T/foreign.log" &&
  [ "$(cat "$T/foreign.tmp/guest.bin")" = mine ] && diff -r "$T/s" "$T/foreign" && ok ||
  bad "unmarked nonempty work directory or the previous state was changed"
guest --save-dir "$T/reload" --state-load "$T/foreign" >"$T/reload.log" 2>&1
loaded "$T/reload.log" && ok || bad "the previous state did not load after refusal"

cp -R "$T/s" "$T/target" || exit 1
ln -s target "$T/link.tmp" || exit 1
guest --save-dir "$T/link.sd" --state-save-at 2 "$T/link" >"$T/link.log" 2>&1
grep -aq '^guest: STATE refused at frame 2: .*link.tmp exists and is not a state' "$T/link.log" &&
  [ -L "$T/link.tmp" ] && diff -r "$T/s" "$T/target" && ok || bad "followed a staging symlink"

# --- foreign: a <dir>.old that is not a state ----------------------------------------------------
mkdir "$T/s.old"
echo mine >"$T/s.old/keep.txt"
before=$(frame_of "$T/s")
guest --save-dir "$T/sd6" --state-save-at 2 "$T/s" >"$T/f.log" 2>&1
grep -aq "^guest: STATE refused at frame 2: .*s.old exists and is not a state" "$T/f.log" && ok ||
  bad "a foreign s.old was not refused by name: $(grep -a 'STATE' "$T/f.log" | head -n 2)"
[ "$(cat "$T/s.old/keep.txt" 2>/dev/null)" = mine ] && [ "$(frame_of "$T/s")" = "$before" ] && [ ! -e "$T/s.tmp" ] && ok ||
  bad "the foreign s.old or the old state was changed, or s.tmp left"

if [ "$fail" -eq 0 ]; then echo "STATE-FUSE: PASS $checks checks"; else echo "STATE-FUSE: FAIL"; fi
[ "$fail" -eq 0 ]
