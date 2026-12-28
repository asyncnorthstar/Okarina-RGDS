#!/bin/sh
# Compare accepted frames locally. Game images stay out of git. The ROM stage
# runs this check when the owner has provided a set (tests/rom/run.sh).
#
# Usage: sh tools/golden-check.sh [--make] [golden-dir] [capture-dir]
#        sh tools/golden-check.sh --device <frames-dir> [set-dir]   (the device set, below)
#   golden-dir   holding top-<n>.png, bottom-<n>.png and renderer.txt (one line:
#                "Vulkan device <name>" as reported by pica-replay). Default: <main checkout>/build/golden/
#                title-host, where the main checkout is the parent of git's common dir, so a
#                worktree finds the one set (the images are never in git). Pass a path to use
#                another set.
#   --make       write a new set into golden-dir (which must hold none yet) from this host's
#                renderer instead of comparing: top-<n>.png, bottom-<n>.png, renderer.txt. The
#                owner accepts it by looking; an existing set is never rewritten.
#   capture-dir  an existing --capture recording to reuse; without it the real program is
#                recorded afresh (1001 frames, a few minutes) into a temporary directory
# Needs: $BUILD/guest/guest (cmake --build builds it), $BUILD/pica-replay and
#        $BUILD/import/code.elf. BUILD (default build, relative to this checkout) names the
#        build directory, so a scratch build is checked with its own guest and ELF.
#        Environment: ROM overrides the ROM argument, TOL the tolerance, PICA_REPLAY the replay
#        tool (default $BUILD/pica-replay). Temporary files (a 1001-frame capture is large) go
#        under $BUILD/, not /tmp, which may lack space.
#
# Each set belongs to one Vulkan device. The device name includes the API prefix so a
# set from a different backend cannot match even on the same GPU. Compare both screens
# per channel at TOL (default 0). The boot now takes 16 extra frames, so set entries
# 120, 250 and 600 correspond to frames 136, 266 and 616 at the default SHIFT.
# Prints one last line:
#   golden: PASS <n> images, max difference <d> (tolerance <t>)
#   golden: FAIL frame <f> <top|bottom>: <p> pixels over tolerance <t>, max difference <d>
#   golden: MADE <n> images and renderer.txt in <dir> on "<renderer>"     (--make; exit 0)
#   golden: ERROR <what>            (the check could not run, or the renderers differ; exit 2)
# Exit 0 pass, 1 differs, 2 could not run.
set -eu
cd "$(dirname "$0")/.."
MAKE=0
if [ "${1:-}" = "--make" ]; then MAKE=1; shift; fi
err() { echo "golden: ERROR $*"; exit 2; }
BUILD=${BUILD:-build}
# Scratch space inside the build directory: /tmp may lack room for the capture.
mkdir -p "$BUILD" 2>/dev/null || err "cannot create $BUILD"
COMMON=$(git rev-parse --git-common-dir 2>/dev/null) || err "not a git checkout (the golden set is found through git's common directory)"
MAIN=$(cd "$COMMON/.." && pwd)

# --device compares cropped screenshots named <frame>-<screen>-device.png.
# Both directories need renderer.txt containing "Vulkan device <name>" from
# the device log. No host probe or replay is needed. The set must also have
# frames.txt containing "shift 16" for the current boot timing.
if [ "${1:-}" = "--device" ]; then
  [ "$MAKE" -eq 0 ] || err "--make and --device do not go together"
  DEV=${2:-}
  [ -n "$DEV" ] && [ -d "$DEV" ] || err "--device needs the directory of the device's frames"
  SET=${3:-$MAIN/build/golden/title-device-d33}
  # The device set was taken at frames 120/250/600 before D33 (round 154); since then the same
  # moments of the boot are 136/266/616. Until the set is re-taken on the device, comparing is
  # comparing wrong frames: refuse (a set whose frames.txt says 'shift 16' is current).
  [ "$(sed -n 's/^shift //p' "$SET/frames.txt" 2>/dev/null | head -n 1)" = "16" ] ||
    err "the device set $SET holds the pre-D33 frames 120/250/600 (now 136/266/616): re-take it on the device and write 'shift 16' to $SET/frames.txt; not compared"
  for dir in "$SET" "$DEV"; do
    grep -q '^Vulkan device .' "$dir/renderer.txt" 2>/dev/null ||
      err "$dir/renderer.txt must name the Vulkan device that produced these images"
  done
  cmp -s "$DEV/renderer.txt" "$SET/renderer.txt" ||
    err "refusing to compare across renderers ($DEV/renderer.txt differs from $SET/renderer.txt)"
  TOL=${TOL:-0}
  max=0
  WORK=$(mktemp -d "$BUILD/golden-check.XXXXXX") || err "cannot make a temporary directory in $BUILD"
  trap 'rm -rf "$WORK"' EXIT
  for f in 136 266 616; do
    for s in top bottom; do
      a=$DEV/$f-$s-device.png; b=$SET/$f-$s-device.png
      for g in "$a" "$b"; do [ -e "$g" ] || err "missing $g"; done
      # The device's crops are RGB, which pica-replay's reader refuses; app/screen-check.py reads
      # RGB and RGBA. At 0,0 in both directions, so each image must fit the other: equal sizes.
      rc=0
      python3 app/screen-check.py "$a" "$b" 0 0 "$TOL" >"$WORK/cmp.log" 2>&1 &&
        python3 app/screen-check.py "$b" "$a" 0 0 "$TOL" >>"$WORK/cmp.log" 2>&1 || rc=$?
      line=$(grep -m 1 '^SCREEN CHECK: FAIL' "$WORK/cmp.log" || true)
      if [ "$rc" -eq 0 ]; then
        d=$(sed -n 's/^SCREEN CHECK: PASS max \([0-9]*\),.*/\1/p' "$WORK/cmp.log" | head -n 1)
        [ -n "$d" ] || err "compare frame $f $s (device): no verdict from app/screen-check.py"
        if [ "$d" -gt "$max" ]; then max=$d; fi
      elif [ -n "$line" ]; then
        echo "golden: FAIL frame $f $s (device): ${line#SCREEN CHECK: FAIL }"
        exit 1
      else
        err "compare frame $f $s (device): $(head -n 1 "$WORK/cmp.log")"
      fi
    done
  done
  echo "golden: PASS 6 device images, max difference $max (tolerance $TOL)"
  exit 0
fi
GOLD=${1:-$MAIN/build/golden/title-host}
CAP=${2:-}
TOL=${TOL:-0}
PR=${PICA_REPLAY:-$BUILD/pica-replay}
FRAMES="120 250 600"
SHIFT=${SHIFT:-16}
ROM=${ROM:-"$PWD/romfile/Legend of Zelda, The - Ocarina of Time 3D (USA) (En,Fr,Es) (Rev 1).cci:0x2fd800:0x1c00c3f0"}
ROM=$(sh tools/rom-range.sh "$ROM") || exit 2   # a plain file gets its range from romtool (item 145)

GUEST=$BUILD/guest/guest
ELF=${IMAGE:-$BUILD/import/code.elf}   # IMAGE: another region's code.elf (item 145)
for f in "$PR" "$GUEST" "$ELF"; do
  [ -e "$f" ] || err "missing $f"
done

WORK=$(mktemp -d "$BUILD/golden-check.XXXXXX") || err "cannot make a temporary directory in $BUILD"
trap 'rm -rf "$WORK"' EXIT

# A 1x1 clear probes the Vulkan device before the expensive guest run.
rc=0
"$PR" clear "$WORK/probe.png" 1 1 000000FF 000000FF >"$WORK/probe.log" 2>&1 || rc=$?
[ "$rc" -eq 0 ] || err "the renderer probe ended with exit $rc: $(tail -n 1 "$WORK/probe.log")"
HOSTR=$(sed -n 's/^pica-replay: \(Vulkan device ..*\)$/\1/p' "$WORK/probe.log" | head -n 1)
[ -n "$HOSTR" ] || err "the replay did not name its Vulkan device"

if [ "$MAKE" -eq 1 ]; then
  for f in $FRAMES; do
    for s in top bottom; do
      [ ! -e "$GOLD/$s-$f.png" ] || err "$GOLD/$s-$f.png exists; --make never rewrites a set"
    done
  done
  [ ! -e "$GOLD/renderer.txt" ] || err "$GOLD/renderer.txt exists; --make never rewrites a set"
else
  for f in $FRAMES; do
    for s in top bottom; do [ -e "$GOLD/$s-$f.png" ] || err "missing golden $GOLD/$s-$f.png"; done
  done
  [ -e "$GOLD/renderer.txt" ] || err "$GOLD/renderer.txt is missing: the set does not name its Vulkan device"
  SETR=$(cat "$GOLD/renderer.txt")
  if [ "$SETR" != "$HOSTR" ]; then
    echo "golden: renderer mismatch: the set $GOLD was made on \"$SETR\", this host renders on \"$HOSTR\"; a set holds one renderer's pixels"
    echo "golden: make a separate set with sh tools/golden-check.sh --make <new-dir> and have the owner inspect it before use"
    err "refusing to compare across renderers"
  fi
fi

if [ -z "$CAP" ]; then
  CAP=$WORK/capture
  rc=0
  sh tools/run-guest.sh "$ELF" 900 "$GUEST" --romfs "$ROM" \
    --save-dir "$WORK/save" --frames 1001 --capture "$CAP" >"$WORK/guest.log" 2>&1 || rc=$?
  [ "$rc" -eq 4 ] || { tail -n 3 "$WORK/guest.log"; err "the guest ended with exit $rc, not END after 1001 frames (4)"; }
fi

max=0
for f in $FRAMES; do
  rc=0
  "$PR" replay "$CAP" "$((f + SHIFT))" "$WORK/top-$f.png" "$WORK/bottom-$f.png" >"$WORK/replay-$f.log" 2>&1 || rc=$?
  [ "$rc" -eq 0 ] || { tail -n 2 "$WORK/replay-$f.log"; err "the replay for frame $((f + SHIFT)) ended with exit $rc"; }
  if [ "$MAKE" -eq 1 ]; then
    mkdir -p "$GOLD"
    cp "$WORK/top-$f.png" "$GOLD/top-$f.png"
    cp "$WORK/bottom-$f.png" "$GOLD/bottom-$f.png"
    continue
  fi
  for s in top bottom; do
    rc=0
    "$PR" compare "$WORK/$s-$f.png" "$GOLD/$s-$f.png" "$TOL" >"$WORK/cmp.log" 2>&1 || rc=$?
    if [ "$rc" -eq 0 ]; then
      d=$(sed -n 's/^pica-replay: SAME max difference \([0-9]*\) .*/\1/p' "$WORK/cmp.log")
      if [ "${d:-0}" -gt "$max" ]; then max=$d; fi
    elif [ "$rc" -eq 1 ]; then
      n=$(sed -n 's/^pica-replay: DIFFER pixels \([0-9]*\) max difference \([0-9]*\) .*/\1 \2/p' "$WORK/cmp.log")
      if [ -n "$n" ]; then
        echo "golden: FAIL frame $f (ours $((f + SHIFT))) $s: ${n% *} pixels over tolerance $TOL, max difference ${n#* }"
      else
        echo "golden: FAIL frame $f $s: $(sed -n 's/^pica-replay: DIFFER //p' "$WORK/cmp.log" | head -n 1)"
      fi
      exit 1
    else
      err "compare frame $f $s: $(head -n 1 "$WORK/cmp.log")"
    fi
  done
done
if [ "$MAKE" -eq 1 ]; then
  printf '%s\n' "$HOSTR" >"$GOLD/renderer.txt"
  echo "golden: MADE 6 images and renderer.txt in $GOLD on \"$HOSTR\" (not accepted until the owner looks)"
  exit 0
fi
echo "golden: PASS 6 images, max difference $max (tolerance $TOL)"
