#!/bin/sh
# tests/pica: runtime/pica and pica-replay on command lists and recordings we wrote.
# Run by tests/run.sh, or alone: sh tests/pica/run.sh
. "$(dirname "$0")/../lib.sh"

# Prefer Mesa's CPU driver for reproducible headless draws. Respect an explicit ICD.
if [ -z "${VK_DRIVER_FILES:-}${VK_ICD_FILENAMES:-}" ]; then
  for driver in "/usr/share/vulkan/icd.d/lvp_icd.$(uname -m).json" /usr/share/vulkan/icd.d/lvp_icd.json; do
    if [ -f "$driver" ]; then export VK_DRIVER_FILES="$driver"; break; fi
  done
fi
# Several captures render concurrently.
export LP_NUM_THREADS=${LP_NUM_THREADS:-2}

# runtime/pica on command lists we wrote by hand (tests/pica/pica_test.h):
# each tests/pica/t_<name>.cpp is built as $BUILD/pica/t_<name>; it must exit 0 with the last
# line "PASS <name>" and no FAIL. No program at all is a failure too. tests/pica/v_<name>.cpp
# also exercises the Vulkan renderer or its player-side caches.

# The independent blocks below (each with its own files under $FIX) run at once as background jobs,
# each one's output in $J/<name>.out and its exit code in $J/<name>.rc; they are printed and judged
# at the end in the order of the file. A block that reads another's recording waits for its
# .rc first (pj_need).
PR="$BUILD/pica-replay"
J=$FIX/par; rm -rf "$J"; mkdir -p "$J"
pj_need() { for n in "$@"; do while [ ! -e "$J/$n.rc" ]; do sleep 0.1; done; done; }
pj_join() { # pj_join <name>: its lines in place; a failed block fails the area
  pj_need "$1"; cat "$J/$1.out"; pj_rc=$(cat "$J/$1.rc")
  if [ "$pj_rc" -ne 0 ]; then
    fail=1; grep -q '^FAIL' "$J/$1.out" || echo "FAIL: tests/pica block $1 exited $pj_rc"
  fi
}
{ ( fail=0  # job tests
cpu=0; vk=0
for src in tests/pica/t_*.cpp tests/pica/v_*.cpp; do
  [ -e "$src" ] || continue
  tname=$(basename "$src" .cpp); short=${tname#?_}
  case "$tname" in t_*) cpu=$((cpu + 1));; v_*) vk=$((vk + 1));; esac
  set +e
  out=$("$BUILD/pica/$tname" 2>&1); prc=$?
  set -e
  if [ "$prc" -eq 0 ] && [ "$(printf '%s\n' "$out" | tail -n 1)" = "PASS $short" ] &&
     ! printf '%s\n' "$out" | grep -q 'FAIL'; then
    echo "ok:   pica test $short"
  else
    echo "FAIL: pica test $short (exit $prc):"; printf '%s\n' "$out" | tail -5 | sed 's/^/      /'; fail=1
  fi
done

[ "$cpu" -gt 0 ] && [ "$vk" -gt 0 ] || { echo "FAIL: missing PICA tests"; fail=1; }

# Link the player's replay path, including the fast command decoder.
if c++ -std=c++20 -Wall -Wextra -Werror -fno-exceptions -fno-rtti \
    -DBOSS_GAME -DBOSS_REPLAY -DPLUS_VULKAN -DLIVE_CATALOG \
    -Itools/linux/vulkan -Iruntime/pica -Iruntime/pica/replay tests/pica/vulkan-session.cpp \
    runtime/pica/replay/pipeline.cpp runtime/pica/replay/replay.cpp \
    runtime/pica/replay/profile.cpp runtime/pica/replay/hud.cpp \
    runtime/pica/pica.cpp "$BUILD/libpica.a" -o "$FIX/vulkan-session" &&
    "$FIX/vulkan-session" "$FIX/vulkan-session.bin"; then
  echo "ok:   Vulkan session, TextureCopy and panel restore"
else
  echo "FAIL: Vulkan session"
  fail=1
fi

exit "$fail" ) >"$J/tests.out" 2>&1 && echo 0 >"$J/tests.rc.tmp" || echo $? >"$J/tests.rc.tmp"; mv "$J/tests.rc.tmp" "$J/tests.rc"; } &
{ ( fail=0  # job clear
# Two exact clears in a Vulkan render pass. The independent golden and the
# one-pixel tolerance probes come from make-png.py.
rm -f "$FIX/replay-clear.png"
set +e
"$PR" clear "$FIX/replay-clear.png" 4 4 336699FF CC9966FF >"$FIX/replay-clear.txt" 2>&1; prc=$?
"$PR" compare "$FIX/replay-clear.png" tests/pica/golden/clear-4x4.png 0 >"$FIX/replay-golden.txt" 2>&1; pgc=$?
set -e
if [ "$prc" -eq 0 ] && [ "$pgc" -eq 0 ] && grep -q '^pica-replay: Vulkan device .' "$FIX/replay-clear.txt" &&
   grep -qx 'pica-replay: SAME max difference 0 (tolerance 0)' "$FIX/replay-golden.txt"; then
  echo "ok:   pica-replay clears an image on Vulkan and it equals the synthetic golden"
else
  echo "FAIL: pica-replay clear (exit $prc) or its compare with the golden (exit $pgc):"
  cat "$FIX/replay-clear.txt" "$FIX/replay-golden.txt" | sed 's/^/      /'; fail=1
fi
genfix "$FIX/replay-off3.png" python3 tests/pica/make-png.py "$FIX/replay-off3.png" 4 4 336699FF CC9966FF --pixel 2 1 366699FF
genfix "$FIX/replay-off2.png" python3 tests/pica/make-png.py "$FIX/replay-off2.png" 4 4 336699FF CC9966FF --pixel 2 1 356699FF
genfix "$FIX/replay-zip.png" python3 tests/pica/make-png.py "$FIX/replay-zip.png" 4 4 336699FF CC9966FF --compressed
set +e
"$PR" compare tests/pica/golden/clear-4x4.png "$FIX/replay-off3.png" 2 >"$FIX/replay-off3.txt" 2>&1; p3=$?
"$PR" compare tests/pica/golden/clear-4x4.png "$FIX/replay-off2.png" 2 >"$FIX/replay-off2.txt" 2>&1; p2=$?
"$PR" compare tests/pica/golden/clear-4x4.png "$FIX/replay-zip.png" 0 >"$FIX/replay-zip.txt" 2>&1; pz=$?
set -e
if [ "$p3" -eq 1 ] && grep -qx 'pica-replay: DIFFER at x=2 y=1 R 51 vs 54 (tolerance 2)' "$FIX/replay-off3.txt" &&
   grep -qx 'pica-replay: DIFFER pixels 1 max difference 3 (tolerance 2)' "$FIX/replay-off3.txt" &&
   [ "$p2" -eq 0 ] && grep -qx 'pica-replay: SAME max difference 2 (tolerance 2)' "$FIX/replay-off2.txt"; then
  echo "ok:   pica-replay compare fails one pixel past the tolerance and passes at it"
else
  echo "FAIL: pica-replay compare (exit $p3 past, $p2 at the tolerance):"
  cat "$FIX/replay-off3.txt" "$FIX/replay-off2.txt" | sed 's/^/      /'; fail=1
fi
if [ "$pz" -eq 2 ] && grep -qx "pica-replay: FAIL $FIX/replay-zip.png: a compressed deflate block: only stored blocks are read" "$FIX/replay-zip.txt"; then
  echo "ok:   pica-replay refuses a PNG with compressed data by name"
else
  echo "FAIL: pica-replay read a compressed PNG (exit $pz):"; sed 's/^/      /' "$FIX/replay-zip.txt"; fail=1
fi

# pica-replay replay (card 060-b) on synthetic recordings that
# tests/pica/make-capture.py writes, which also prints what the replay must print: the memory
# line from its own image of VRAM and the linear heap, and the last line. Each recording's last
# line is pinned here as well, with its exit: END 0, STOP 3, a malformed recording 2 (a named
# FAIL, never a crash).
exit "$fail" ) >"$J/clear.out" 2>&1 && echo 0 >"$J/clear.rc.tmp" || echo $? >"$J/clear.rc.tmp"; mv "$J/clear.rc.tmp" "$J/clear.rc"; } &
{ ( fail=0  # job replays
nrep=0; brep=""; kinds=""
for case in "end|0|pica: END after 4 frames" \
            "draw|3|pica: STOP COLOR_OPERATION (0x100) frame 2" \
            "transfer|3|pica: STOP GX DisplayTransfer 64x16 to 64x16 flags 0x00001001 frame 1" \
            "fbinfo|3|pica: STOP FBINFO top format 0x00000122 frame 1" \
            "texcopy|0|pica: END after 4 frames" \
            "texcopy-flags|3|pica: STOP GX TextureCopy size 0x300 in 0x00010005 out 0x00020004 flags 0x00000004 frame 1" \
            "texcopy-fbinfo|3|pica: STOP FBINFO top format 0x00000122 frame 1" \
            "texcopy-overlap|3|pica: STOP GX TextureCopy 0x1F200000+0x390 to 0x1F200380+0x460 frame 1" \
            "texcopy-into-drawn|3|pica: STOP GX TextureCopy into render targets not flushed frame 3" \
            "outside|3|pica: STOP MEMORY 0x08000000+0x8 outside VRAM and the linear heap frame 1" \
            "after-invalidate|3|pica: STOP FRAMEBUFFER_INVALIDATE (0x110) after draws that follow a FLUSH frame 2" \
            "after-read|3|pica: STOP GX DisplayTransfer read of 0x18100000+0x4B000 in render targets drawn into after a FLUSH frame 3" \
            "bad-header|2|pica-replay: FAIL capture.bin: the header is not \"PICACAP\", version 1, first frame at 16" \
            "bad-offset|2|pica-replay: FAIL frame 3: index offset 0x434, the frame before ends at 0x430" \
            "bad-type|2|pica-replay: FAIL frame 2 record 0: unknown type 9" \
            "cut|2|pica-replay: FAIL frame 1 record 0: size 140" \
            "bad-list|2|pica-replay: FAIL frame 2 record 4: LIST 0x14000208+0x20, but GX ProcessCommandList names LIST 0x14000200+0x20" \
            "missing|2|pica-replay: FAIL frame 2 record 2: GX FlushCacheRegions is not followed by the records it causes"; do
  kind=${case%%|*}; kinds="$kinds $kind"
  rm -f "$FIX/rec-$kind.ok" "$FIX/rec-$kind.bad"
  ( rest=${case#*|}; want=${rest%%|*}; last=${rest#*|}
  rm -rf "$FIX/rec-$kind"
  genfix "$FIX/rec-$kind" python3 tests/pica/make-capture.py "$FIX/rec-$kind" "$kind" >"$FIX/rec-$kind.want"
  set +e
  "$PR" replay "$FIX/rec-$kind" >"$FIX/rec-$kind.got" 2>&1; rc=$?
  set -e
  if [ "$rc" -eq "$want" ] && cmp -s "$FIX/rec-$kind.want" "$FIX/rec-$kind.got" &&
     [ "$(tail -n 1 "$FIX/rec-$kind.got")" = "$last" ]; then
    : >"$FIX/rec-$kind.ok"
  else
    { echo "      $kind: exit $rc, want $want:"; sed 's/^/        /' "$FIX/rec-$kind.got"; } >"$FIX/rec-$kind.bad"
  fi ) &
done
wait
for kind in $kinds; do
  if [ -e "$FIX/rec-$kind.ok" ]; then
    nrep=$((nrep + 1))
  else
    brep="$brep $kind"; cat "$FIX/rec-$kind.bad" 2>/dev/null || echo "      $kind: no result"
  fi
done
if [ "$nrep" -eq 18 ]; then
  echo "ok:   pica-replay replays 18 synthetic recordings: two ENDs, ten named STOPs, six named FAILs"
else
  echo "FAIL: pica-replay replay:$brep"; fail=1
fi
# A TextureCopy copies alpha as it is, and one that read a colour buffer
# whose alpha a draw with lighting off left unknown stopped by name (A292). With
# lighting off source 1 is (0, 0, 0, 0) (ORACLE-NOTE: docs/oracle/combiner-sources-disabled.md
# section 1), the alpha is written and known, and the same recording replays to its END.
exit "$fail" ) >"$J/replays.out" 2>&1 && echo 0 >"$J/replays.rc.tmp" || echo $? >"$J/replays.rc.tmp"; mv "$J/replays.rc.tmp" "$J/replays.rc"; } &
{ ( fail=0  # job texcopy-alpha
rm -rf "$FIX/rec-texcopy-alpha"
genfix "$FIX/rec-texcopy-alpha" python3 tests/pica/make-capture.py "$FIX/rec-texcopy-alpha" texcopy-alpha >/dev/null
set +e
"$PR" replay "$FIX/rec-texcopy-alpha" >"$FIX/rec-texcopy-alpha.got" 2>&1; rc=$?
set -e
if [ "$rc" -eq 0 ] && [ "$(tail -n 1 "$FIX/rec-texcopy-alpha.got")" = "pica: END after 4 frames" ] &&
   ! grep -aq 'STOP\|FAIL' "$FIX/rec-texcopy-alpha.got"; then
  echo "ok:   pica-replay replays a TextureCopy of a buffer drawn with lighting off to its END"
else
  echo "FAIL: pica-replay texcopy-alpha (exit $rc):"; sed 's/^/      /' "$FIX/rec-texcopy-alpha.got"; fail=1
fi
# The renderer's part of a savestate is refused by its own reason while
# a colour buffer was drawn into since the last FRAMEBUFFER_FLUSH (Pipeline::save_refusal), before
# frame 3 of after-read (frame 2 draws after its FLUSH and ends with neither FLUSH nor
# INVALIDATE). Without that check the save was still refused, but by finish()'s stop case, and
# no test told the two apart; nothing is written either way.
exit "$fail" ) >"$J/texcopy-alpha.out" 2>&1 && echo 0 >"$J/texcopy-alpha.rc.tmp" || echo $? >"$J/texcopy-alpha.rc.tmp"; mv "$J/texcopy-alpha.rc.tmp" "$J/texcopy-alpha.rc"; } &
{ ( fail=0; pj_need replays  # job savestate
rm -f "$FIX/rec-after-read.state" "$FIX/rec-after-read.state.tmp"
set +e
"$PR" digest "$FIX/rec-after-read" --save 3 "$FIX/rec-after-read.state" >"$FIX/rec-after-read.save" 2>&1; src=$?
set -e
if [ "$src" -eq 2 ] && [ ! -e "$FIX/rec-after-read.state" ] && [ ! -e "$FIX/rec-after-read.state.tmp" ] &&
   grep -qx 'pica-replay: FAIL renderer state: a colour buffer drawn into since the last FRAMEBUFFER_FLUSH is not stored' "$FIX/rec-after-read.save"; then
  echo "ok:   the renderer's part of a savestate is refused while a colour buffer is drawn into after a FLUSH"
else
  echo "FAIL: pica-replay digest --save over an unflushed draw (exit $src):"; sed 's/^/      /' "$FIX/rec-after-read.save"; fail=1
fi
# A frame boundary alone does not write back a FLUSH. Saving does, so a transfer after
# the next unflushed draw still sees the first triangle, including after a restore.
rec="$FIX/rec-after-read"
rc=0
"$PR" digest "$rec/split" >"$rec.plain" || rc=$?
if [ "$rc" -eq 3 ] && tail -n 1 "$rec.want" | cmp -s "$rec.plain" - &&
   "$PR" digest "$rec/first" >"$rec.first" && grep -q '^frame 3 ' "$rec.first" &&
   "$PR" digest "$rec/split" --save 3 "$rec.split.state" >"$rec.split" &&
   "$PR" digest "$rec/resume" --load "$rec.split.state" >"$rec.resume" &&
   tail -n 2 "$rec.split" | cmp -s "$rec.first" - &&
   tail -n 2 "$rec.resume" | cmp -s "$rec.first" -; then
  echo "ok:   the transfer reads the saved FLUSH before and after restoring"
else
  echo "FAIL: transfer after saving between draws"; cat "$rec.plain" "$rec.first" "$rec.split" "$rec.resume"; fail=1
fi
exit "$fail" ) >"$J/savestate.out" 2>&1 && echo 0 >"$J/savestate.rc.tmp" || echo $? >"$J/savestate.rc.tmp"; mv "$J/savestate.rc.tmp" "$J/savestate.rc"; } &

{ ( fail=0; pj_need triangle  # job vkfail
# No driver: an internal failure in a draw must never become an omitted draw or a guest STOP.
longdir="$FIX"; seg=$(printf 'd%.0s' $(seq 1 100))
for i in 1 2 3 4 5 6; do longdir="$longdir/$seg"; done
set +e
VK_DRIVER_FILES=/nonexistent VK_ICD_FILENAMES=/nonexistent "$PR" replay "$FIX/rec-triangle" >"$FIX/vkfail.got" 2>&1; vrc=$?
VK_DRIVER_FILES=/nonexistent VK_ICD_FILENAMES=/nonexistent "$BUILD/pica/v_leftout" vkfail >"$FIX/player-fail.got" 2>&1; frc=$?
"$PR" replay "$longdir" >"$FIX/rec-long.got" 2>&1; lrc=$?
set -e
if [ "$vrc" -eq 2 ] && grep -q '^pica-replay: FAIL Vulkan: frame 2: .' "$FIX/vkfail.got" &&
   [ "$frc" -eq 0 ] && grep -qx 'PASS leftout vkfail' "$FIX/player-fail.got" &&
   [ "$lrc" -eq 2 ] && [ "$(tail -n 1 "$FIX/rec-long.got")" = "pica-replay: FAIL $longdir: cannot open capture.bin and index.bin" ]; then
  echo "ok:   missing Vulkan driver fails by name even in player mode; long paths are uncut"
else
  echo "FAIL: Vulkan failure (exit $vrc, player $frc) or long path (exit $lrc)"
  cat "$FIX/vkfail.got" "$FIX/player-fail.got" "$FIX/rec-long.got"; fail=1
fi
# The screens (card 067-b): the game's three kinds of DisplayTransfer from tiled buffers we
# filled, and the two screens' images at the end of frame 1 equal, at tolerance 0, the ones
# tests/pica/make-capture.py computes on its own (D14: a synthetic golden, written at test time).
exit "$fail" ) >"$J/vkfail.out" 2>&1 && echo 0 >"$J/vkfail.rc.tmp" || echo $? >"$J/vkfail.rc.tmp"; mv "$J/vkfail.rc.tmp" "$J/vkfail.rc"; } &
{ ( fail=0  # job screens
rm -rf "$FIX/rec-screens"
genfix "$FIX/rec-screens" python3 tests/pica/make-capture.py "$FIX/rec-screens" screens >"$FIX/rec-screens.want"
set +e
"$PR" replay "$FIX/rec-screens" 1 "$FIX/rec-screens/top.png" "$FIX/rec-screens/bottom.png" \
  >"$FIX/rec-screens.got" 2>&1; rc=$?
"$PR" compare "$FIX/rec-screens/top.png" "$FIX/rec-screens/want-top.png" 0 >"$FIX/rec-top.txt" 2>&1; ct=$?
"$PR" compare "$FIX/rec-screens/bottom.png" "$FIX/rec-screens/want-bottom.png" 0 >"$FIX/rec-bottom.txt" 2>&1; cb=$?
set -e
if [ "$rc" -eq 0 ] && cmp -s "$FIX/rec-screens.want" "$FIX/rec-screens.got" && [ "$ct" -eq 0 ] &&
   [ "$cb" -eq 0 ] && [ "$(tail -n 1 "$FIX/rec-screens.got")" = "pica: END after 4 frames" ]; then
  echo "ok:   pica-replay transfers and presents both screens of a synthetic recording exactly"
else
  echo "FAIL: pica-replay screens (exit $rc, compares $ct $cb):"
  cat "$FIX/rec-screens.got" "$FIX/rec-top.txt" "$FIX/rec-bottom.txt" | sed 's/^/      /'; fail=1
fi
# Native resolution (PICA_REPLAY_NATIVE=1): the same
# recording's screens, from memory (no buffer is drawn), as presented: 640x384 and 640x480, each
# the 1x golden taken up nearest (tests/pica/png-upscale.py checks every pixel on its own).
set +e
PICA_REPLAY_NATIVE=1 "$PR" replay "$FIX/rec-screens" 1 "$FIX/rec-screens/native-top.png" \
  "$FIX/rec-screens/native-bottom.png" >"$FIX/rec-native.got" 2>&1; rc=$?
python3 tests/pica/png-upscale.py "$FIX/rec-screens/want-top.png" "$FIX/rec-screens/native-top.png" \
  >"$FIX/rec-native-top.txt" 2>&1; ct=$?
python3 tests/pica/png-upscale.py "$FIX/rec-screens/want-bottom.png" "$FIX/rec-screens/native-bottom.png" \
  >"$FIX/rec-native-bottom.txt" 2>&1; cb=$?
set -e
if [ "$rc" -eq 0 ] && [ "$ct" -eq 0 ] && [ "$cb" -eq 0 ] &&
   grep -qx "png-upscale: SAME 640x384 from 400x240" "$FIX/rec-native-top.txt" &&
   grep -qx "png-upscale: SAME 640x480 from 320x240" "$FIX/rec-native-bottom.txt" &&
   [ "$(tail -n 1 "$FIX/rec-native.got")" = "pica: END after 4 frames" ]; then
  echo "ok:   PICA_REPLAY_NATIVE=1: both screens at the panels' size (640x384, 640x480), each the 1x picture up nearest"
else
  echo "FAIL: pica-replay native screens (exit $rc, checks $ct $cb):"
  cat "$FIX/rec-native.got" "$FIX/rec-native-top.txt" "$FIX/rec-native-bottom.txt" | sed 's/^/      /'; fail=1
fi
# PICA_REPLAY_NATIVE=2 holds the same
# recording's screens at twice their size, 800x480 and 640x480, each the 1x golden up nearest.
set +e
PICA_REPLAY_NATIVE=2 "$PR" replay "$FIX/rec-screens" 1 "$FIX/rec-screens/twice-top.png" \
  "$FIX/rec-screens/twice-bottom.png" >"$FIX/rec-twice.got" 2>&1; rc=$?
python3 tests/pica/png-upscale.py "$FIX/rec-screens/want-top.png" "$FIX/rec-screens/twice-top.png" \
  >"$FIX/rec-twice-top.txt" 2>&1; ct=$?
python3 tests/pica/png-upscale.py "$FIX/rec-screens/want-bottom.png" "$FIX/rec-screens/twice-bottom.png" \
  >"$FIX/rec-twice-bottom.txt" 2>&1; cb=$?
set -e
if [ "$rc" -eq 0 ] && [ "$ct" -eq 0 ] && [ "$cb" -eq 0 ] &&
   grep -qx "png-upscale: SAME 800x480 from 400x240" "$FIX/rec-twice-top.txt" &&
   grep -qx "png-upscale: SAME 640x480 from 320x240" "$FIX/rec-twice-bottom.txt" &&
   [ "$(tail -n 1 "$FIX/rec-twice.got")" = "pica: END after 4 frames" ]; then
  echo "ok:   PICA_REPLAY_NATIVE=2: both screens at twice their size (800x480, 640x480), each the 1x picture up nearest"
else
  echo "FAIL: pica-replay twice screens (exit $rc, checks $ct $cb):"
  cat "$FIX/rec-twice.got" "$FIX/rec-twice-top.txt" "$FIX/rec-twice-bottom.txt" | sed 's/^/      /'; fail=1
fi
# `pica-replay frames <dir> <from> <to> digest`, the per-frame picture check of a
# speed change: the same recording through a Session prints, for frame 1, the crc32 of each
# screen's pixels that tests/pica/png-crc.py reads on its own from the golden PNGs above, the
# timed frames' stage line and the replay's END.
set +e
"$PR" frames "$FIX/rec-screens" 1 3 digest >"$FIX/rec-frames.got" 2>&1; rc=$?
set -e
want="frame 1 top $(python3 tests/pica/png-crc.py "$FIX/rec-screens/want-top.png") bottom $(python3 tests/pica/png-crc.py "$FIX/rec-screens/want-bottom.png")"
if [ "$rc" -eq 0 ] && grep -qx "$want" "$FIX/rec-frames.got" &&
   grep -q '^pica-replay: frames 1-3: ms parse .* us per draw ' "$FIX/rec-frames.got" &&
   [ "$(tail -n 1 "$FIX/rec-frames.got")" = "pica: END after 4 frames" ]; then
  echo "ok:   pica-replay frames prints each frame's screen crc32s as the PNGs hold them"
else
  echo "FAIL: pica-replay frames (exit $rc), want [$want]:"; sed 's/^/      /' "$FIX/rec-frames.got"; fail=1
fi
# The triangles (card 072-b, D14): two draws into the bottom screen's buffer, one in its vertices'
# colours and one in a combiner constant, transferred and presented; the bottom screen at the end
# of frame 3 equals, within 2 per channel, the one tests/pica/make-capture.py computes on its own
# (pixel centres inside or outside, colours interpolated; llvmpipe measured 0), the top screen
# (nothing drawn) exactly. The memory line is not compared: it holds the renderer's interpolated bytes.
exit "$fail" ) >"$J/screens.out" 2>&1 && echo 0 >"$J/screens.rc.tmp" || echo $? >"$J/screens.rc.tmp"; mv "$J/screens.rc.tmp" "$J/screens.rc"; } &
{ ( fail=0  # job triangle
rm -rf "$FIX/rec-triangle"
genfix "$FIX/rec-triangle" python3 tests/pica/make-capture.py "$FIX/rec-triangle" triangle >"$FIX/rec-triangle.want"
set +e
"$PR" replay "$FIX/rec-triangle" 3 "$FIX/rec-triangle/top.png" "$FIX/rec-triangle/bottom.png" \
  >"$FIX/rec-triangle.got" 2>&1; rc=$?
"$PR" compare "$FIX/rec-triangle/bottom.png" "$FIX/rec-triangle/want-bottom.png" 2 >"$FIX/rec-tri-b.txt" 2>&1; cb=$?
"$PR" compare "$FIX/rec-triangle/top.png" "$FIX/rec-triangle/want-top.png" 0 >"$FIX/rec-tri-t.txt" 2>&1; ct=$?
set -e
if [ "$rc" -eq 0 ] && grep -v '^pica-replay: memory ' "$FIX/rec-triangle.got" | cmp -s "$FIX/rec-triangle.want" - &&
   [ "$cb" -eq 0 ] && [ "$ct" -eq 0 ] && [ "$(tail -n 1 "$FIX/rec-triangle.got")" = "pica: END after 4 frames" ]; then
  echo "ok:   pica-replay draws a vertex-colour and a constant-colour triangle like the synthetic golden"
else
  echo "FAIL: pica-replay triangle (exit $rc, compares $cb $ct):"
  cat "$FIX/rec-triangle.got" "$FIX/rec-tri-b.txt" "$FIX/rec-tri-t.txt" | sed 's/^/      /'; fail=1
fi
# Both modes rasterize the lower screen at 2x. Replicating guest pixels
# would put the constant triangle's sloping edges in the wrong places.
for mode in 1 2; do
  if PICA_REPLAY_NATIVE=$mode "$PR" replay "$FIX/rec-triangle" 3 \
      "$FIX/rec-triangle/native-top.png" "$FIX/rec-triangle/native-bottom.png" \
      >"$FIX/rec-tri-native-$mode.got" 2>&1 &&
      python3 tests/pica/native-triangle.py "$FIX/rec-triangle/native-bottom.png"; then
    echo "ok:   PICA_REPLAY_NATIVE=$mode rasterizes the triangle at 640x480"
  else
    echo "FAIL: pica-replay triangle at PICA_REPLAY_NATIVE=$mode"
    cat "$FIX/rec-tri-native-$mode.got"; fail=1
  fi
done
# Front-face culling (FACECULLING_CONFIG 1, "Front Face (Counter Clockwise)", GPU_Internal
# Registers - 3dbrew.html; D14): the triangles above with the second one's winding reversed; the
# counter-clockwise first is culled and the clockwise second drawn, so the bottom screen differs
# from the golden when neither, both or the other one is culled (or the value stops).
exit "$fail" ) >"$J/triangle.out" 2>&1 && echo 0 >"$J/triangle.rc.tmp" || echo $? >"$J/triangle.rc.tmp"; mv "$J/triangle.rc.tmp" "$J/triangle.rc"; } &
{ ( fail=0  # job cull
rm -rf "$FIX/rec-cull"
genfix "$FIX/rec-cull" python3 tests/pica/make-capture.py "$FIX/rec-cull" cull >"$FIX/rec-cull.want"
set +e
"$PR" replay "$FIX/rec-cull" 3 "$FIX/rec-cull/top.png" "$FIX/rec-cull/bottom.png" \
  >"$FIX/rec-cull.got" 2>&1; rc=$?
"$PR" compare "$FIX/rec-cull/bottom.png" "$FIX/rec-cull/want-bottom.png" 2 >"$FIX/rec-cull-b.txt" 2>&1; cb=$?
set -e
if [ "$rc" -eq 0 ] && grep -v '^pica-replay: memory ' "$FIX/rec-cull.got" | cmp -s "$FIX/rec-cull.want" - &&
   [ "$cb" -eq 0 ] && [ "$(tail -n 1 "$FIX/rec-cull.got")" = "pica: END after 4 frames" ]; then
  echo "ok:   pica-replay culls the counter-clockwise triangle with FACECULLING_CONFIG 1, like the synthetic golden"
else
  echo "FAIL: pica-replay cull (exit $rc, compare $cb):"
  cat "$FIX/rec-cull.got" "$FIX/rec-cull-b.txt" | sed 's/^/      /'; fail=1
fi
# The textured quads (card 074-b, D14): six texture formats in VRAM and the linear heap through
# units 0 and 2, three wraps and a mipmap level, then a texture overwritten by a MEMORY record and
# one by a DisplayTransfer and both drawn again (the texture cache dropping them, A153); the bottom
# screen at the end of frame 3 equals, within 1 per channel, the one tests/pica/make-capture.py
# computes with its own decoders (nearest filters at texel centres; llvmpipe measured 0).
exit "$fail" ) >"$J/cull.out" 2>&1 && echo 0 >"$J/cull.rc.tmp" || echo $? >"$J/cull.rc.tmp"; mv "$J/cull.rc.tmp" "$J/cull.rc"; } &
{ ( fail=0  # job textured
rm -rf "$FIX/rec-textured"
genfix "$FIX/rec-textured" python3 tests/pica/make-capture.py "$FIX/rec-textured" textured >"$FIX/rec-textured.want"
set +e
"$PR" replay "$FIX/rec-textured" 3 "$FIX/rec-textured/top.png" "$FIX/rec-textured/bottom.png" \
  >"$FIX/rec-textured.got" 2>&1; rc=$?
"$PR" compare "$FIX/rec-textured/bottom.png" "$FIX/rec-textured/want-bottom.png" 1 >"$FIX/rec-tex-b.txt" 2>&1; cb=$?
set -e
if [ "$rc" -eq 0 ] && grep -v '^pica-replay: memory ' "$FIX/rec-textured.got" | cmp -s "$FIX/rec-textured.want" - &&
   [ "$cb" -eq 0 ] && [ "$(tail -n 1 "$FIX/rec-textured.got")" = "pica: END after 4 frames" ]; then
  echo "ok:   pica-replay draws textured quads like the synthetic golden, also after their memory changes"
else
  echo "FAIL: pica-replay textured (exit $rc, compare $cb):"
  cat "$FIX/rec-textured.got" "$FIX/rec-tex-b.txt" | sed 's/^/      /'; fail=1
fi
# The same with frame 3's texture overwritten by a TextureCopy with gaps
# instead of a DisplayTransfer; the texture cache drops it as well, and the quad drawn again shows
# the copied texels where make-capture.py's own byte-by-byte copy put them.
exit "$fail" ) >"$J/textured.out" 2>&1 && echo 0 >"$J/textured.rc.tmp" || echo $? >"$J/textured.rc.tmp"; mv "$J/textured.rc.tmp" "$J/textured.rc"; } &
{ ( fail=0  # job textured-tc
rm -rf "$FIX/rec-textured-tc"
genfix "$FIX/rec-textured-tc" python3 tests/pica/make-capture.py "$FIX/rec-textured-tc" textured-texcopy >"$FIX/rec-textured-tc.want"
set +e
"$PR" replay "$FIX/rec-textured-tc" 3 "$FIX/rec-textured-tc/top.png" "$FIX/rec-textured-tc/bottom.png" \
  >"$FIX/rec-textured-tc.got" 2>&1; rc=$?
"$PR" compare "$FIX/rec-textured-tc/bottom.png" "$FIX/rec-textured-tc/want-bottom.png" 1 >"$FIX/rec-tex-tc-b.txt" 2>&1; cb=$?
set -e
if [ "$rc" -eq 0 ] && grep -v '^pica-replay: memory ' "$FIX/rec-textured-tc.got" | cmp -s "$FIX/rec-textured-tc.want" - &&
   [ "$cb" -eq 0 ] && [ "$(tail -n 1 "$FIX/rec-textured-tc.got")" = "pica: END after 4 frames" ]; then
  echo "ok:   pica-replay draws a texture a TextureCopy overwrote with its new texels"
else
  echo "FAIL: pica-replay textured-texcopy (exit $rc, compare $cb):"
  cat "$FIX/rec-textured-tc.got" "$FIX/rec-tex-tc-b.txt" | sed 's/^/      /'; fail=1
fi
exit "$fail" ) >"$J/textured-tc.out" 2>&1 && echo 0 >"$J/textured-tc.rc.tmp" || echo $? >"$J/textured-tc.rc.tmp"; mv "$J/textured-tc.rc.tmp" "$J/textured-tc.rc"; } &
# A texture that a TextureCopy of the bottom buffer lies in, drawn into that buffer before the
# copy, after it and after a second one. Compare both the picture and memory.
{ ( fail=0  # job textured-copy
rm -rf "$FIX/rec-textured-copy"
genfix "$FIX/rec-textured-copy" python3 tests/pica/make-capture.py "$FIX/rec-textured-copy" textured-copy >"$FIX/rec-textured-copy.want"
set +e
"$PR" replay "$FIX/rec-textured-copy" 3 "$FIX/rec-textured-copy/top.png" "$FIX/rec-textured-copy/bottom.png" \
  >"$FIX/rec-textured-copy.got" 2>&1; rc=$?
"$PR" compare "$FIX/rec-textured-copy/bottom.png" "$FIX/rec-textured-copy/want-bottom.png" 0 >"$FIX/rec-tex-copy-b.txt" 2>&1; cb=$?
if [ "$rc" -eq 0 ] && cmp -s "$FIX/rec-textured-copy.want" "$FIX/rec-textured-copy.got" && [ "$cb" -eq 0 ]; then
  echo "ok:   pica-replay draws a texture a render target was copied into, and memory holds the copy at the end"
else
  echo "FAIL: pica-replay textured-copy (exit $rc, compare $cb):"
  cat "$FIX/rec-textured-copy.want" "$FIX/rec-textured-copy.got" "$FIX/rec-tex-copy-b.txt" | sed 's/^/      /'; fail=1
fi
set -e
# The fragment operations (card 075, D14): seven overlapping triangles with the depth test and
# write, four kinds of blend with BLEND_COLOR, the alpha test keeping one triangle and discarding
# another (whose depth would hide a later one), and the colour write mask; the bottom screen at
# the end of frame 3 equals, within 2 per channel, the one tests/pica/make-capture.py computes on
# its own (llvmpipe measured 0).
exit "$fail" ) >"$J/textured-copy.out" 2>&1 && echo 0 >"$J/textured-copy.rc.tmp" || echo $? >"$J/textured-copy.rc.tmp"; mv "$J/textured-copy.rc.tmp" "$J/textured-copy.rc"; } &
{ ( fail=0  # job fragment
rm -rf "$FIX/rec-fragment"
genfix "$FIX/rec-fragment" python3 tests/pica/make-capture.py "$FIX/rec-fragment" fragment >"$FIX/rec-fragment.want"
set +e
"$PR" replay "$FIX/rec-fragment" 3 "$FIX/rec-fragment/top.png" "$FIX/rec-fragment/bottom.png" \
  >"$FIX/rec-fragment.got" 2>&1; rc=$?
"$PR" compare "$FIX/rec-fragment/bottom.png" "$FIX/rec-fragment/want-bottom.png" 2 >"$FIX/rec-frag-b.txt" 2>&1; cb=$?
set -e
if [ "$rc" -eq 0 ] && grep -v '^pica-replay: memory ' "$FIX/rec-fragment.got" | cmp -s "$FIX/rec-fragment.want" - &&
   [ "$cb" -eq 0 ] && [ "$(tail -n 1 "$FIX/rec-fragment.got")" = "pica: END after 4 frames" ]; then
  echo "ok:   pica-replay draws blended, alpha-tested and depth-tested triangles like the synthetic golden"
else
  echo "FAIL: pica-replay fragment (exit $rc, compare $cb):"
  cat "$FIX/rec-fragment.got" "$FIX/rec-frag-b.txt" | sed 's/^/      /'; fail=1
fi
# Repeated geometry with five different uniforms, blended in order.
exit "$fail" ) >"$J/fragment.out" 2>&1 && echo 0 >"$J/fragment.rc.tmp" || echo $? >"$J/fragment.rc.tmp"; mv "$J/fragment.rc.tmp" "$J/fragment.rc"; } &
{ ( fail=0  # job repeats
rm -rf "$FIX/rec-repeats"
genfix "$FIX/rec-repeats" python3 tests/pica/make-capture.py "$FIX/rec-repeats" repeats >"$FIX/rec-repeats.want"
set +e
"$PR" replay "$FIX/rec-repeats" 3 "$FIX/rec-repeats/top.png" "$FIX/rec-repeats/bottom.png" \
  >"$FIX/rec-repeats.got" 2>&1; rc=$?
"$PR" compare "$FIX/rec-repeats/bottom.png" "$FIX/rec-repeats/want-bottom.png" 2 >>"$FIX/rec-repeats.got" 2>&1; cb=$?
"$PR" frames "$FIX/rec-repeats" 0 3 >>"$FIX/rec-repeats.got" 2>&1; cf=$?
set -e
if [ "$rc" -eq 0 ] && [ "$cb" -eq 0 ] && [ "$cf" -eq 0 ] &&
   grep -q '^pica-replay: frames 0-3: ms .* (5 draws: ' "$FIX/rec-repeats.got"; then
  echo "ok:   pica-replay draws five repetitions with independent vertex uniforms"
else
  echo "FAIL: pica-replay repeats (exit $rc, compare $cb, frames $cf):"
  sed 's/^/      /' "$FIX/rec-repeats.got"; fail=1
fi
# The blend equations (BLEND_FUNC bits 0-2 and 8-10, D14): Subtract, Reverse subtract (the
# game's boss-room value among them), Minimum and Maximum, RGB and alpha apart, over a plain
# draw and over the background, then a draw that shows the alpha they left; the bottom screen at
# the end of frame 3 equals, within 2 per channel, the one tests/pica/make-capture.py computes on
# its own (llvmpipe measured 0). Every equation as Add, or the RGB equation on both halves,
# changes it.
exit "$fail" ) >"$J/repeats.out" 2>&1 && echo 0 >"$J/repeats.rc.tmp" || echo $? >"$J/repeats.rc.tmp"; mv "$J/repeats.rc.tmp" "$J/repeats.rc"; } &
{ ( fail=0  # job equation
rm -rf "$FIX/rec-equation"
genfix "$FIX/rec-equation" python3 tests/pica/make-capture.py "$FIX/rec-equation" equation >"$FIX/rec-equation.want"
set +e
"$PR" replay "$FIX/rec-equation" 3 "$FIX/rec-equation/top.png" "$FIX/rec-equation/bottom.png" \
  >"$FIX/rec-equation.got" 2>&1; rc=$?
"$PR" compare "$FIX/rec-equation/bottom.png" "$FIX/rec-equation/want-bottom.png" 2 >"$FIX/rec-eq-b.txt" 2>&1; cb=$?
set -e
if [ "$rc" -eq 0 ] && grep -v '^pica-replay: memory ' "$FIX/rec-equation.got" | cmp -s "$FIX/rec-equation.want" - &&
   [ "$cb" -eq 0 ] && [ "$(tail -n 1 "$FIX/rec-equation.got")" = "pica: END after 4 frames" ]; then
  echo "ok:   pica-replay draws the blend equations, RGB and alpha apart, like the synthetic golden"
else
  echo "FAIL: pica-replay equation (exit $rc, compare $cb):"
  cat "$FIX/rec-equation.got" "$FIX/rec-eq-b.txt" | sed 's/^/      /'; fail=1
fi
# The fog (card 076, D14): two quads in a combiner constant through fog mode 5, one with Z flip,
# their depth running 0 to 1 across the buffer, with a fog table of our own sent through
# FOG_LUT_INDEX and two of the DATA ids; the bottom screen at the end of frame 3 equals, within 2
# per channel, the one tests/pica/make-capture.py computes on its own (the table read at each
# pixel centre's depth, ledger A158, A159; llvmpipe measured 1), the top screen exactly.
exit "$fail" ) >"$J/equation.out" 2>&1 && echo 0 >"$J/equation.rc.tmp" || echo $? >"$J/equation.rc.tmp"; mv "$J/equation.rc.tmp" "$J/equation.rc"; } &
{ ( fail=0  # job fog
rm -rf "$FIX/rec-fog"
genfix "$FIX/rec-fog" python3 tests/pica/make-capture.py "$FIX/rec-fog" fog >"$FIX/rec-fog.want"
set +e
"$PR" replay "$FIX/rec-fog" 3 "$FIX/rec-fog/top.png" "$FIX/rec-fog/bottom.png" \
  >"$FIX/rec-fog.got" 2>&1; rc=$?
"$PR" compare "$FIX/rec-fog/bottom.png" "$FIX/rec-fog/want-bottom.png" 2 >"$FIX/rec-fog-b.txt" 2>&1; cb=$?
"$PR" compare "$FIX/rec-fog/top.png" "$FIX/rec-fog/want-top.png" 0 >"$FIX/rec-fog-t.txt" 2>&1; ct=$?
set -e
if [ "$rc" -eq 0 ] && grep -v '^pica-replay: memory ' "$FIX/rec-fog.got" | cmp -s "$FIX/rec-fog.want" - &&
   [ "$cb" -eq 0 ] && [ "$ct" -eq 0 ] && [ "$(tail -n 1 "$FIX/rec-fog.got")" = "pica: END after 4 frames" ]; then
  echo "ok:   pica-replay draws two depth-graded quads through a fog table like the synthetic golden"
else
  echo "FAIL: pica-replay fog (exit $rc, compares $cb $ct):"
  cat "$FIX/rec-fog.got" "$FIX/rec-fog-b.txt" "$FIX/rec-fog-t.txt" | sed 's/^/      /'; fail=1
fi
# The orientation (card 077, A162-A164): an "L" and a 16x16 texture whose texels all differ, drawn
# into the bottom screen's buffer, transferred and presented. The bottom screen at the end of
# frame 3 equals, exactly, the image tests/pica/make-capture.py paints in the screen's own axes
# (the L upright, the texture upright and unmirrored, memory row 0 at the top), and the memory
# line equals the one its own rasterizer gives (window row y in memory row 319 - y): a mirror,
# turn or transposition anywhere from the vertices to the PNG changes one or the other.
exit "$fail" ) >"$J/fog.out" 2>&1 && echo 0 >"$J/fog.rc.tmp" || echo $? >"$J/fog.rc.tmp"; mv "$J/fog.rc.tmp" "$J/fog.rc"; } &
{ ( fail=0  # job orient
rm -rf "$FIX/rec-orient"
genfix "$FIX/rec-orient" python3 tests/pica/make-capture.py "$FIX/rec-orient" orient >"$FIX/rec-orient.want"
set +e
"$PR" replay "$FIX/rec-orient" 3 "$FIX/rec-orient/top.png" "$FIX/rec-orient/bottom.png" \
  >"$FIX/rec-orient.got" 2>&1; rc=$?
"$PR" compare "$FIX/rec-orient/bottom.png" "$FIX/rec-orient/want-bottom.png" 0 >"$FIX/rec-ori-b.txt" 2>&1; cb=$?
"$PR" compare "$FIX/rec-orient/top.png" "$FIX/rec-orient/want-top.png" 0 >"$FIX/rec-ori-t.txt" 2>&1; ct=$?
set -e
if [ "$rc" -eq 0 ] && cmp -s "$FIX/rec-orient.want" "$FIX/rec-orient.got" && [ "$cb" -eq 0 ] &&
   [ "$ct" -eq 0 ] && [ "$(tail -n 1 "$FIX/rec-orient.got")" = "pica: END after 4 frames" ]; then
  echo "ok:   pica-replay shows an L and a texture upright and unmirrored on the bottom screen"
else
  echo "FAIL: pica-replay orient (exit $rc, compares $cb $ct):"
  cat "$FIX/rec-orient.got" "$FIX/rec-ori-b.txt" "$FIX/rec-ori-t.txt" | sed 's/^/      /'; fail=1
fi
# These quads align with guest pixels. The memory checksums remain at guest resolution.
set +e
PICA_REPLAY_NATIVE=1 "$PR" replay "$FIX/rec-orient" 3 "$FIX/rec-orient/native-top.png" \
  "$FIX/rec-orient/native-bottom.png" >"$FIX/rec-ori-native.got" 2>&1; rc=$?
python3 tests/pica/png-upscale.py "$FIX/rec-orient/want-bottom.png" "$FIX/rec-orient/native-bottom.png" \
  >"$FIX/rec-ori-native-b.txt" 2>&1; cb=$?
python3 tests/pica/png-upscale.py "$FIX/rec-orient/want-top.png" "$FIX/rec-orient/native-top.png" \
  >"$FIX/rec-ori-native-t.txt" 2>&1; ct=$?
grep -v '^pica-replay: wrote ' "$FIX/rec-orient.want" >"$FIX/rec-ori-native.want"
grep -v '^pica-replay: wrote ' "$FIX/rec-ori-native.got" | cmp -s "$FIX/rec-ori-native.want" -; cl=$?
set -e
if [ "$rc" -eq 0 ] && [ "$cb" -eq 0 ] && [ "$ct" -eq 0 ] && [ "$cl" -eq 0 ] &&
   grep -qx "png-upscale: SAME 640x480 from 320x240" "$FIX/rec-ori-native-b.txt" &&
   grep -qx "png-upscale: SAME 640x384 from 400x240" "$FIX/rec-ori-native-t.txt"; then
  echo "ok:   PICA_REPLAY_NATIVE=1: the orientation images at panel resolution are the 1x golden up nearest, memory the 1x bytes"
else
  echo "FAIL: pica-replay native orient (exit $rc, checks $cb $ct, log $cl):"
  cat "$FIX/rec-ori-native.got" "$FIX/rec-ori-native-b.txt" "$FIX/rec-ori-native-t.txt" | sed 's/^/      /'; fail=1
fi
# The same draws with PICA_REPLAY_NATIVE=2 (the bottom at 2/1 as at native 1,
# the top at twice its size, 800x480): both the 1x goldens up nearest, memory the 1x bytes.
set +e
PICA_REPLAY_NATIVE=2 "$PR" replay "$FIX/rec-orient" 3 "$FIX/rec-orient/twice-top.png" \
  "$FIX/rec-orient/twice-bottom.png" >"$FIX/rec-ori-twice.got" 2>&1; rc=$?
python3 tests/pica/png-upscale.py "$FIX/rec-orient/want-bottom.png" "$FIX/rec-orient/twice-bottom.png" \
  >"$FIX/rec-ori-twice-b.txt" 2>&1; cb=$?
python3 tests/pica/png-upscale.py "$FIX/rec-orient/want-top.png" "$FIX/rec-orient/twice-top.png" \
  >"$FIX/rec-ori-twice-t.txt" 2>&1; ct=$?
grep -v '^pica-replay: wrote ' "$FIX/rec-ori-twice.got" | cmp -s "$FIX/rec-ori-native.want" -; cl=$?
set -e
if [ "$rc" -eq 0 ] && [ "$cb" -eq 0 ] && [ "$ct" -eq 0 ] && [ "$cl" -eq 0 ] &&
   grep -qx "png-upscale: SAME 640x480 from 320x240" "$FIX/rec-ori-twice-b.txt" &&
   grep -qx "png-upscale: SAME 800x480 from 400x240" "$FIX/rec-ori-twice-t.txt"; then
  echo "ok:   PICA_REPLAY_NATIVE=2: the orientation images at double resolution are the 1x golden up nearest, memory the 1x bytes"
else
  echo "FAIL: pica-replay twice orient (exit $rc, checks $cb $ct, log $cl):"
  cat "$FIX/rec-ori-twice.got" "$FIX/rec-ori-twice-b.txt" "$FIX/rec-ori-twice-t.txt" | sed 's/^/      /'; fail=1
fi
exit "$fail" ) >"$J/orient.out" 2>&1 && echo 0 >"$J/orient.rc.tmp" || echo $? >"$J/orient.rc.tmp"; mv "$J/orient.rc.tmp" "$J/orient.rc"; } &
{ ( fail=0  # job mask
rm -rf "$FIX/rec-mask"
genfix "$FIX/rec-mask" python3 tests/pica/make-capture.py "$FIX/rec-mask" mask >"$FIX/rec-mask.want"

if "$PR" replay "$FIX/rec-mask" 3 "$FIX/rec-mask/top.png" "$FIX/rec-mask/bottom.png" >"$FIX/rec-mask.got" &&
   "$PR" compare "$FIX/rec-mask/bottom.png" "$FIX/rec-mask/want-bottom.png" 0; then
  echo "ok:   colour write masks match the synthetic golden"
else
  echo "FAIL: mask"; cat "$FIX/rec-mask.got"; fail=1
fi
exit "$fail" ) >"$J/mask.out" 2>&1 && echo 0 >"$J/mask.rc.tmp" || echo $? >"$J/mask.rc.tmp"; mv "$J/mask.rc.tmp" "$J/mask.rc"; } &

{ ( fail=0; pj_need fragment equation mask textured textured-copy orient triangle texcopy-alpha repeats fog textured-tc cull  # job digest
# Draw counts and Vulkan shader reuse. A change of fixed state alone (blend or mask)
# keeps the stages. Switching alpha tests and texture units changes fragment code.
check_draws() {
  rec=$1; draws=$2; fragments=$3; flushes=$4
  pairs="$FIX/$rec.pairs"; log="$FIX/$rec.frames"
  : >"$pairs"
  if PICA_REPLAY_PAIR_LOG="$pairs" PICA_REPLAY_LINK_LOG=1 "$PR" frames "$FIX/rec-$rec" 0 3 >"$log" 2>&1 &&
     grep -Fxq "pica-replay: frames 0-3: draws $draws Vulkan draws, 1 loads, $flushes flushes" "$log" &&
     [ "$(grep -c '^pica-replay: link vert ' "$log")" -eq 1 ] &&
     [ "$(grep -c '^pica-replay: link frag ' "$log")" -eq "$fragments" ] &&
     [ "$(grep -Ec '^pair [0-9a-f]{16} instances 0 fragment [0-9a-f]{16} in ' "$pairs")" -eq "$draws" ] &&
     [ "$(sort -u "$pairs" | wc -l)" -eq "$fragments" ]; then
    echo "ok:   Vulkan draw counts and shader reuse ($rec)"
  else
    echo "FAIL: Vulkan draw counts or shaders ($rec)"; cat "$log" "$pairs"; fail=1
  fi
}
check_draws fragment 7 2 1
check_draws equation 8 1 1
check_draws mask 3 1 1
check_draws textured 13 3 2
check_draws orient 3 1 1
check_draws repeats 5 1 1

# Match frame digests across the fast and word-by-word command decoders.
for rec in fragment equation mask textured textured-copy orient triangle texcopy-alpha repeats fog textured-tc cull; do
  if PICA_REPLAY_WORDS=0 "$PR" digest "$FIX/rec-$rec" >"$FIX/$rec.digest" &&
     PICA_REPLAY_WORDS=1 "$PR" digest "$FIX/rec-$rec" >"$FIX/$rec.words" &&
     grep -q '^frame 3 top [0-9A-F]\{8\} bottom [0-9A-F]\{8\}$' "$FIX/$rec.digest" &&
     cmp -s "$FIX/$rec.digest" "$FIX/$rec.words"; then
    echo "ok:   Vulkan frame digests agree for both decoders ($rec)"
  else
    echo "FAIL: frame digests ($rec)"; cat "$FIX/$rec.digest" "$FIX/$rec.words"; fail=1
  fi
done
# Save after the draws and resume for the final transfer.
if "$PR" digest "$FIX/rec-orient" --save 3 "$FIX/orient.state" >"$FIX/orient.save" &&
   "$PR" digest "$FIX/rec-orient/resume" --load "$FIX/orient.state" >"$FIX/orient.load" &&
   grep '^frame 3 ' "$FIX/orient.digest" >"$FIX/orient.last" &&
   grep '^frame ' "$FIX/orient.load" | cmp -s "$FIX/orient.last" -; then
  echo "ok:   restored Vulkan session reproduces the final screen digests"
else
  echo "FAIL: renderer state round trip"; cat "$FIX/orient.save" "$FIX/orient.load"; fail=1
fi
exit "$fail" ) >"$J/digest.out" 2>&1 && echo 0 >"$J/digest.rc.tmp" || echo $? >"$J/digest.rc.tmp"; mv "$J/digest.rc.tmp" "$J/digest.rc"; } &
{ ( fail=0; pj_need replays  # job capture-check
if python3 tests/capture-check.py "$FIX/rec-end" | grep -qx 'CAPTURE CHECK: PASS 4 frames, 19 records'; then
  echo "ok:   the synthetic recording passes the capture's first reader"
else
  echo "FAIL: tests/capture-check.py refuses tests/pica/make-capture.py's recording"; fail=1
fi

# --- Host checks ---------------------------------------------------------
# (1) runtime/pica/pica_names.inc is exactly what the generator makes from the saved
# page (a hand edit of one of the ~740 ids no test pins would otherwise pass). The control: the
# same table with one name changed must differ, so that the comparison can fail.
# The generator reads the saved 3dbrew page, which the public mirror does not carry
# (tools/publish/public-paths.txt); there both checks are a named skip.
exit "$fail" ) >"$J/capture-check.out" 2>&1 && echo 0 >"$J/capture-check.rc.tmp" || echo $? >"$J/capture-check.rc.tmp"; mv "$J/capture-check.rc.tmp" "$J/capture-check.rc"; } &
{ ( fail=0  # job names
if [ ! -f "docs/reference/GPU_Internal Registers - 3dbrew.html" ]; then
  echo "skip pica-names: the saved page docs/reference/GPU_Internal Registers - 3dbrew.html is not in this checkout"
else
  if python3 tools/gen-pica-names.py | cmp -s - runtime/pica/pica_names.inc; then
    echo "ok:   pica_names.inc equals tools/gen-pica-names.py's output"
  else
    echo "FAIL: runtime/pica/pica_names.inc differs from python3 tools/gen-pica-names.py (hand edit, or a page change)"; fail=1
  fi
  if python3 tools/gen-pica-names.py | sed 's/"TEXUNIT0_ADDR2"/"TEXUNIT0_ADDR9"/' 2>/dev/null | cmp -s - runtime/pica/pica_names.inc; then
    echo "FAIL: the names-table comparison cannot fail (a renamed id compares equal)"; fail=1
  else
    echo "ok:   the names-table comparison fails on a renamed id"
  fi
fi
# (2) The PNG reader refuses a wrong chunk CRC (each critical chunk) and a
# wrong Adler-32, by name. The damaged files come from tests/pica/corrupt-png.py.
exit "$fail" ) >"$J/names.out" 2>&1 && echo 0 >"$J/names.rc.tmp" || echo $? >"$J/names.rc.tmp"; mv "$J/names.rc.tmp" "$J/names.rc"; } &
{ ( fail=0  # job png-crc
genfix "$FIX/png-base.png" python3 tests/pica/make-png.py "$FIX/png-base.png" 4 4 336699FF CC9966FF
nbad=0; bbad=""
for kind in crc-ihdr crc-idat crc-iend adler; do
  python3 tests/pica/corrupt-png.py "$FIX/png-base.png" "$FIX/png-$kind.png" "$kind"
  case $kind in adler) wantmsg='the Adler-32 checksum is missing or does not match' ;; *) wantmsg="a chunk's CRC does not match" ;; esac
  set +e
  "$PR" compare tests/pica/golden/clear-4x4.png "$FIX/png-$kind.png" 0 >"$FIX/png-$kind.txt" 2>&1; pk=$?
  set -e
  if [ "$pk" -eq 2 ] && grep -qx "pica-replay: FAIL $FIX/png-$kind.png: $wantmsg" "$FIX/png-$kind.txt"; then
    nbad=$((nbad + 1))
  else
    bbad="$bbad $kind"
  fi
done
if [ "$nbad" -eq 4 ]; then
  echo "ok:   pica-replay refuses a wrong chunk CRC (three chunks) and a wrong Adler-32 by name"
else
  echo "FAIL: pica-replay read a PNG with a damaged checksum:$bbad"; fail=1
fi
# (3) A MEMORY record that starts before, crosses or lies past the end of VRAM or
# of the linear heap is a named STOP (a weakened bound would overflow the replay's image).
# tests/pica/make-capture-edge.py writes it and prints what the replay must print.
exit "$fail" ) >"$J/png-crc.out" 2>&1 && echo 0 >"$J/png-crc.rc.tmp" || echo $? >"$J/png-crc.rc.tmp"; mv "$J/png-crc.rc.tmp" "$J/png-crc.rc"; } &
{ ( fail=0  # job edge
nedge=0; bedge=""
for kind in vram-over vram-past vram-below linear-over linear-past linear-below; do
  rm -rf "$FIX/edge-$kind"
  genfix "$FIX/edge-$kind" python3 tests/pica/make-capture-edge.py "$FIX/edge-$kind" "$kind" >"$FIX/edge-$kind.want"
  set +e
  "$PR" replay "$FIX/edge-$kind" >"$FIX/edge-$kind.got" 2>&1; er=$?
  set -e
  if [ "$er" -eq 3 ] && cmp -s "$FIX/edge-$kind.want" "$FIX/edge-$kind.got" &&
     tail -n 1 "$FIX/edge-$kind.got" | grep -q '^pica: STOP MEMORY 0x[0-9A-F]*+0x[0-9A-F]* outside VRAM and the linear heap frame 1$'; then
    nedge=$((nedge + 1))
  else
    bedge="$bedge $kind"
  fi
done
if [ "$nedge" -eq 6 ]; then
  echo "ok:   pica-replay stops on records that cross or lie past the ends of VRAM and the linear heap"
else
  echo "FAIL: pica-replay on edge recordings:$bedge"; fail=1
fi
# (4) The FAIL branches of the test scripts (tests/run.sh, tests/lib.sh, tests/*/run.sh) print
# with `tail -n 2 a b`: the old form `tail -2 a b` is refused by this host's tail, and then
# `set -e` ended the suite at the first FAIL it reported.
exit "$fail" ) >"$J/edge.out" 2>&1 && echo 0 >"$J/edge.rc.tmp" || echo $? >"$J/edge.rc.tmp"; mv "$J/edge.rc.tmp" "$J/edge.rc"; } &
{ ( fail=0  # job tail-lint
if grep -nE 'tail -[0-9]+ +"[^"]*" +"' tests/run.sh tests/lib.sh tests/*/run.sh >/dev/null; then
  echo "FAIL: a test script has a multi-file 'tail -N a b' (use tail -n N)"; fail=1
else
  echo "ok:   no FAIL branch of tests/run.sh, tests/lib.sh or tests/*/run.sh uses a multi-file 'tail -N'"
fi
# (5) runtime/pica's tests also run built with AddressSanitizer and UBSan, so that a
# read one word past a list (which a plain build only notices at a page boundary) is a failure.
# A host whose compiler has no sanitizer runtime says so; it does not pass silently.
exit "$fail" ) >"$J/tail-lint.out" 2>&1 && echo 0 >"$J/tail-lint.rc.tmp" || echo $? >"$J/tail-lint.rc.tmp"; mv "$J/tail-lint.rc.tmp" "$J/tail-lint.rc"; } &
{ ( fail=0  # job asan
if echo 'int main() { return 0; }' | c++ -x c++ -fsanitize=address,undefined - -o "$FIX/asan-probe" >/dev/null 2>&1; then
  # Start with an empty output tree. Only compiler outputs can come from ccache.
  rm -rf "$FIX/asan"; mkdir -p "$FIX/asan/obj"; nsan=0; bsan=""
  # runtime/pica/replay/shaderlist.cpp reads RomFS bytes: t_shaderlist runs it
  # under the sanitizers too.
  SANFLAGS="-std=c++20 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-exceptions -fno-rtti -I runtime/pica -I runtime/pica/replay -I tests/pica"
  SANSRC="runtime/pica/*.cpp runtime/pica/replay/shaderlist.cpp"
  export SANFLAGS FIX
  set +e
  ls $SANSRC | xargs -P "$(sh tools/jobs.sh)" -I{} sh -c \
    'o=$FIX/asan/obj/$(basename {} .cpp); sh tools/compile.sh c++ $SANFLAGS -c {} -o "$o.o" >"$o.txt" 2>&1'
  ls tests/pica/t_*.cpp | xargs -P "$(sh tools/jobs.sh)" -I{} sh -c \
    't=$(basename {} .cpp);
     { sh tools/compile.sh c++ $SANFLAGS -c {} -o "$FIX/asan/$t.o" &&
       c++ $SANFLAGS "$FIX/asan/$t.o" "$FIX"/asan/obj/*.o -o "$FIX/asan/$t"; } >"$FIX/asan/$t.txt" 2>&1'
  set -e
  for src in $SANSRC; do
    o="$FIX/asan/obj/$(basename "$src" .cpp)"
    [ -e "$o.o" ] || { echo "      $src did not compile:"; head -n 8 "$o.txt" | sed 's/^/      /'; }
  done
  for src in tests/pica/t_*.cpp; do
    tname=$(basename "$src" .cpp)
    set +e
    [ -x "$FIX/asan/$tname" ] && "$FIX/asan/$tname" >>"$FIX/asan/$tname.txt" 2>&1; sc=$?
    set -e
    if [ "$sc" -eq 0 ] && [ "$(tail -n 1 "$FIX/asan/$tname.txt")" = "PASS ${tname#t_}" ]; then
      nsan=$((nsan + 1))
    else
      bsan="$bsan $tname"; sed 's/^/      /' "$FIX/asan/$tname.txt" | tail -n 8
    fi
  done
  if [ -z "$bsan" ] && [ "$nsan" -gt 0 ]; then
    echo "ok:   the $nsan pica tests pass built with AddressSanitizer and UBSan"
  else
    echo "FAIL: pica tests under the sanitizers:$bsan"; fail=1
  fi
else
  echo "skip  pica sanitizer run: this compiler has no -fsanitize=address,undefined runtime"
fi
# --- End of host checks ---------------------------------------------------------------
# --- Regression checks ---------------------------
# (1) Guards of replay.cpp that no recording hit (tests/pica/make-capture-guards.py writes each
# and prints the last line pica-replay must end with): MEMORY records one byte over, one byte past,
# one byte below or exactly fitting the ends of VRAM and the linear heap (place()), a DisplayTransfer
# whose output overlaps or only touches its input, framebuffer-info entry index 1 and 2, the top
# screen's AB with a right framebuffer of its own, AB on the bottom screen, DMA size 2 and 3, a
# framebuffer that fits for one row or for all 400/320, and a screenshot of the last frame, of the
# frame after it and of one far past it. Exit 0 for END, 3 for a STOP, 2 for a FAIL.
exit "$fail" ) >"$J/asan.out" 2>&1 && echo 0 >"$J/asan.rc.tmp" || echo $? >"$J/asan.rc.tmp"; mv "$J/asan.rc.tmp" "$J/asan.rc"; } &
{ ( fail=0  # job guards
GK=$FIX/guards; rm -rf "$GK"; mkdir -p "$GK"
ngk=0; bgk=""; kinds=""; nstart=0
for kind in $(python3 tests/pica/make-capture-guards.py list); do
  kinds="$kinds $kind"; nstart=$((nstart + 1)); [ $((nstart % 8)) -ne 0 ] || wait
  ( case $kind in shot-last) sarg=3;; shot-end) sarg=4;; shot-past) sarg=9;; *) sarg="";; esac
  want=$(python3 tests/pica/make-capture-guards.py "$GK/$kind" "$kind")
  case $want in "pica: END "*) wrc=0;; "pica: STOP "*) wrc=3;; *) wrc=2;; esac
  set +e
  if [ -n "$sarg" ]; then
    "$PR" replay "$GK/$kind" "$sarg" "$GK/$kind-top.png" "$GK/$kind-bottom.png" >"$GK/$kind.got" 2>&1; grc=$?
  else
    "$PR" replay "$GK/$kind" >"$GK/$kind.got" 2>&1; grc=$?
  fi
  set -e
  if [ "$grc" -eq "$wrc" ] && [ "$(tail -n 1 "$GK/$kind.got")" = "$want" ] &&
     { [ "$kind" != shot-last ] || { [ -s "$GK/$kind-top.png" ] && [ -s "$GK/$kind-bottom.png" ]; }; }; then
    : >"$GK/$kind.ok"
  else
    echo "      $kind: exit $grc, want $wrc, last line [$(tail -n 1 "$GK/$kind.got")], want [$want]" >"$GK/$kind.bad"
  fi ) &
done
wait
for kind in $kinds; do
  if [ -e "$GK/$kind.ok" ]; then
    ngk=$((ngk + 1))
  else
    bgk="$bgk $kind"; cat "$GK/$kind.bad" 2>/dev/null || echo "      $kind: no result"
  fi
done
if [ "$ngk" -eq 31 ]; then
  echo "ok:   pica-replay's guards: place() at both ends, transfer overlap, FBINFO fields, row bounds, screenshot frame (31 recordings)"
else
  echo "FAIL: pica-replay guard recordings ($ngk of 31):$bgk"; fail=1
fi
# (2) The PNG reader compares all 32 bits of the Adler-32 (the existing damaged file
# flips its last byte, this one its first).
genfix "$GK/png-base.png" python3 tests/pica/make-png.py "$GK/png-base.png" 4 4 336699FF CC9966FF
python3 tests/pica/corrupt-png.py "$GK/png-base.png" "$GK/png-adler-high.png" adler-high
set +e
"$PR" compare tests/pica/golden/clear-4x4.png "$GK/png-adler-high.png" 0 >"$GK/png-adler-high.txt" 2>&1; ahc=$?
set -e
if [ "$ahc" -eq 2 ] && grep -qx "pica-replay: FAIL $GK/png-adler-high.png: the Adler-32 checksum is missing or does not match" "$GK/png-adler-high.txt"; then
  echo "ok:   pica-replay refuses a PNG whose Adler-32 differs in its high half only"
else
  echo "FAIL: pica-replay read a PNG with a damaged high half of the Adler-32 (exit $ahc)"; fail=1
fi
# (3) The check of this file's FAIL branches saw only
# double-quoted file arguments. This one sees any two or more arguments of a `tail -N` (quoted
# or not) outside comments; its control lines must be seen, and the legal forms must not be.
exit "$fail" ) >"$J/guards.out" 2>&1 && echo 0 >"$J/guards.rc.tmp" || echo $? >"$J/guards.rc.tmp"; mv "$J/guards.rc.tmp" "$J/guards.rc"; } &
{ ( fail=0  # job tail-multi
t=tail
tail_multi() { grep -vE '^[[:space:]]*#' | sed -E 's/[0-9]*[<>]+&?[^ ]*//g' | grep -E 'tail -[0-9]+( +("[^"]*"|[^ "|;&<>()]+)){2,}'; }
tm_ok=1
for bad in "$t -2 \$a \$b" "$t -2 \"\$a\" \$b" "$t -2 \$a \"\$b\"" "$t -2 \"\$a\" \"\$b\"" "x; $t -3 a b; y"; do
  printf '%s\n' "$bad" | tail_multi >/dev/null || { tm_ok=0; echo "      not seen: $bad"; }
done
for good in "$t -2 \$a" "$t -n 2 \$a \$b" "x | $t -2" "$t -2 \"\$a\"; fail=1" "$t -2 \$a 2>&1" "# $t -2 a b"; do
  printf '%s\n' "$good" | tail_multi >/dev/null && { tm_ok=0; echo "      seen: $good"; }
done
if [ "$tm_ok" -eq 1 ] && ! cat tests/run.sh tests/lib.sh tests/*/run.sh | tail_multi >/dev/null; then
  echo "ok:   no line of tests/run.sh, tests/lib.sh or tests/*/run.sh has a multi-file 'tail -N' (quoted or not); the check sees both forms"
else
  echo "FAIL: a test script has a multi-file 'tail -N' (use tail -n N), or the check cannot see one"; fail=1
fi

exit "$fail" ) >"$J/tail-multi.out" 2>&1 && echo 0 >"$J/tail-multi.rc.tmp" || echo $? >"$J/tail-multi.rc.tmp"; mv "$J/tail-multi.rc.tmp" "$J/tail-multi.rc"; } &
wait
pj_join tests
pj_join clear
pj_join replays
pj_join texcopy-alpha
pj_join savestate
pj_join vkfail
pj_join screens
pj_join triangle
pj_join cull
pj_join textured
pj_join textured-tc
pj_join textured-copy
pj_join fragment
pj_join repeats
pj_join equation
pj_join fog
pj_join orient
pj_join mask
pj_join digest
pj_join capture-check
pj_join names
pj_join png-crc
pj_join edge
pj_join tail-lint
pj_join asan
pj_join guards
pj_join tail-multi
area_done pica
