#!/bin/sh
# tests/rom: the ROM stage of the full gate (tools/preflight.sh; not an area of tests/run.sh).
# It needs the owner's ROM, which is never in git, and prints only lines and counts, never the
# game's bytes or frames (AGENTS.md §1; every frame stays under build/).
#
#   1. the real program, 60 frames: exit 4 and `guest: END after 60 frames`
#   2. tools/golden-check.sh against $HOST_SET (default build/golden/title-host/)
#   3. tools/golden-check.sh --device: the RG DS's frames in $DEVICE_FRAMES against the device set
#      ($DEVICE_SET, default build/golden/title-device-d33/). Both need Vulkan renderer.txt.
#   4. the run checks in tests/rom/checks/<name>.sh. A check gets the paths
#      in its environment (ELF, GUEST, ROM, OUT: its own empty directory) and prints, last, the
#      line its first `# expect: <line>` comment names; anything else is a FAIL. A check that
#      cannot run (an input outside the repository is missing) exits 0 with the last line
#      `skip <why>`: a named skip.
#
# Set PREFLIGHT_REFERENCES=1 to include both golden sets, route-compare-title and
# state-same-menu. HOST_SET, DEVICE_FRAMES, REF or SAVE selects just that comparison.
#
# The ROM names its region by its product code (usa CTR-P-AQEE, eur AQEP, jpn
# AQEJ); a check gets it as REGION. The default stays the USA dump. ROM=<file> alone is enough (its
# RomFS range comes from `romtool romfs-range`), and ROM_IMPORT=<dir> names the directory holding
# that region's code.elf (default $BUILD/import, the USA's). A check's comment lines:
#   # expect: <line>          what a USA run prints last
#   # expect-eur: <line>      the same for REGION=eur (also expect-jpn); without one a check that
#                             is not `us-only` must print the `# expect:` line in every region
#   # us-only: <why>          the check rests on the USA dump's facts (frame-timed .input
#                             recordings, US addresses, counts of its files): a named skip elsewhere
#   The goldens of part 2 are the USA title's frames: a named skip in another region.
#
# Without the ROM file every part is one named skip. With it, a missing build/import/code.elf
# (a worktree: the uncommitted symlink to the main checkout's build/import) is a FAIL.
# Usage: sh tests/rom/run.sh                  the stage
#        sh tests/rom/run.sh --checks-only    part 4 alone, no ROM needed (ROM_CHECKS=<dir> to
#                                             run another directory's checks; tests/tools does)
# Prints "ROM STAGE: PASS", "ROM STAGE: SKIPPED" (no ROM or all checks skipped) or "ROM STAGE: FAIL" (exit 1).
set -eu
cd "$(dirname "$0")/../.."
BUILD=${BUILD:-build}
ROM=${ROM:-"$PWD/romfile/Legend of Zelda, The - Ocarina of Time 3D (USA) (En,Fr,Es) (Rev 1).cci:0x2fd800:0x1c00c3f0"}
ROMFILE=${ROM%:*:*}
if [ -f "$ROMFILE" ]; then ROM=$(sh tools/rom-range.sh "$ROM") || exit 1; ROMFILE=${ROM%:*:*}; fi
IMPORT=${ROM_IMPORT:-$BUILD/import}
REGION=usa
if [ -f "$ROMFILE" ]; then
  # NCSD partition 0's offset (word at 0x120, in 0x200 units), then the NCCH product code at +0x150
  pc=$(dd if="$ROMFILE" bs=1 skip=$((0x120)) count=4 2>/dev/null | od -An -tu4 | tr -d ' ')
  code=$(dd if="$ROMFILE" bs=1 skip=$((pc * 512 + 0x150)) count=10 2>/dev/null | tr -d '\0')
  case $code in
    CTR-P-AQEE) REGION=usa ;;
    CTR-P-AQEP) REGION=eur ;;
    CTR-P-AQEJ) REGION=jpn ;;
    *) echo "FAIL: the ROM's product code is [$code], not CTR-P-AQEE, AQEP or AQEJ"; echo "ROM STAGE: FAIL"; exit 1 ;;
  esac
fi
export REGION
CHECKS=${ROM_CHECKS:-tests/rom/checks}
references=${PREFLIGHT_REFERENCES:-0}
# Only the menu route starts with the owner's save. Other routes need a fresh save.
menu_save=${SAVE:-}
unset SAVE
# ROM_STAGE_DIR is a parent directory. Checks in one run share only their own cache.
stage=${ROM_STAGE_DIR:-$BUILD/rom-stage}
mkdir -p "$stage"
W=$(mktemp -d "$stage/run.XXXXXX")
frames_pid=
cleanup() {
  if [ -n "$frames_pid" ]; then
    # timeout creates another process group for pica-live. Stop the worker's
    # private session, or just the child if it has yet to exec setsid.
    pkill -TERM -s "$frames_pid" || kill -TERM "$frames_pid" 2>/dev/null || :
    wait "$frames_pid" 2>/dev/null || :
  fi
  rm -rf "$W"
}
trap cleanup EXIT
trap 'exit 130' INT TERM HUP
fail=0

check_result() {
  name=$1 want=$2 rc=$3 elapsed=$4
  out=$W/check-$name
  if [ "$elapsed" -gt "$longest" ]; then
    longest=$elapsed slowest=$name
  fi
  last=$(tail -n 1 "$out.txt")
  if [ -z "$want" ]; then
    echo "FAIL: ROM check $name has no '# expect: <line>' comment"; fail=1
  elif [ "$rc" -eq 0 ] && [ "$last" != "${last#skip }" ]; then
    case ${last#skip } in
      *[![:space:]]*) skipped=$((skipped + 1)); echo "skip  ROM check $name: ${last#skip }" ;;
      *) echo "FAIL: ROM check $name skipped without a reason"; fail=1 ;;
    esac
  elif [ "$rc" -eq 0 ] && [ "$last" = "$want" ]; then
    echo "ok:   ROM check $name: $want"
  else
    echo "FAIL: ROM check $name (exit $rc): last line [$last], want [$want]"; fail=1
  fi
}

run_checks() {
  discovered=0 executed=0 skipped=0 longest=0 slowest=
  # Start the two graphics modes after the last lever replay. The remaining
  # queue still has a single writer for each shared romtool cache entry.
  early=
  if [ -z "${AREA_SERIAL:-}" ] && [ "$(nproc)" -ge 4 ] &&
     command -v setsid >/dev/null && command -v pkill >/dev/null &&
     [ -f "$CHECKS/panel-lever.sh" ] && [ -f "$CHECKS/state-same-frames.sh" ]; then
    early=$CHECKS/state-same-frames.sh
  fi
  set --
  for c in "$CHECKS"/*.sh; do
    [ -f "$c" ] && [ "$c" != "$early" ] || continue
    if [ "$references" != 1 ]; then
      case "$c" in
        "$CHECKS/route-compare-title.sh") [ -n "${REF:-}" ] || continue ;;
        "$CHECKS/state-same-menu.sh") [ -n "$menu_save" ] || continue ;;
      esac
    fi
    set -- "$@" "$c"
    if [ "$c" = "$CHECKS/panel-lever.sh" ] && [ -n "$early" ]; then
      set -- "$@" "$early"
    fi
  done
  for c do
    name=$(basename "$c" .sh); discovered=$((discovered + 1))
    want=$(sed -n 's/^# expect: //p' "$c" | head -n 1)
    own=$(sed -n "s/^# expect-$REGION: //p" "$c" | head -n 1)
    [ "$REGION" = usa ] || [ -z "$own" ] || want=$own
    only=$(sed -n 's/^# us-only: //p' "$c" | head -n 1)
    if [ -n "$only" ] && [ "$REGION" != usa ] && [ -z "$own" ]; then
      skipped=$((skipped + 1))
      echo "skip  ROM check $name: US-only: $only ($REGION)"; continue
    fi
    out="$W/check-$name"; mkdir "$out"
    executed=$((executed + 1))
    started=$(date +%s)
    set -- env --default-signal=HUP,INT,QUIT IMAGE="$IMPORT/code.elf" ELF="$IMPORT/code.elf" \
      GUEST="$BUILD/guest/guest" ROM="$ROM" OUT="$out" ROM_LEVER_CONTROL="$W/lever-control"
    if [ "$name" = state-same-menu ]; then
      set -- "$@" SAVE="$menu_save"
    fi
    if [ "$c" = "$early" ]; then
      frames_want=$want
      # Record the finish time in the worker. A title-only run can end
      # long before the queue reaches wait.
      "$@" setsid sh -c '
        rc=0
        sh "$1" || rc=$?
        echo "$(( $(date +%s) - $2 ))" >"$OUT.seconds"
        exit "$rc"
      ' sh "$c" "$started" >"$out.txt" 2>&1 </dev/null &
      frames_pid=$!
      continue
    fi
    rc=0
    "$@" sh "$c" >"$out.txt" 2>&1 || rc=$?
    check_result "$name" "$want" "$rc" "$(( $(date +%s) - started ))"
  done
  if [ -n "$frames_pid" ]; then
    rc=0
    wait "$frames_pid" || rc=$?
    frames_pid=
    if ! read -r elapsed <"$W/check-state-same-frames.seconds"; then
      echo "FAIL: ROM check state-same-frames worker exited without a result (exit $rc)"
      fail=1
    else
      check_result state-same-frames "$frames_want" "$rc" "$elapsed"
    fi
  fi
  if [ "$discovered" -eq 0 ]; then
    echo "FAIL: no ROM checks found in $CHECKS"
    fail=1
  fi
  [ -z "$slowest" ] || echo "time  slowest ROM check $slowest: $longest s"
  echo "note  ROM region: $REGION"
  echo "note  ROM checks: $discovered in $CHECKS"
  # A script that skips itself was executed. A region exclusion was not.
  echo "note  ROM check scripts: $executed executed, $skipped skipped"
  if [ "$fail" -ne 0 ]; then
    echo "ROM STAGE: FAIL"
    exit 1
  elif [ "$skipped" -eq "$discovered" ]; then
    echo "skip  ROM stage: all $discovered checks in $CHECKS skipped, no check coverage"
    echo "ROM STAGE: SKIPPED"
  else
    echo "ROM STAGE: PASS"
  fi
}

if [ "${1:-}" = --checks-only ]; then
  run_checks
  exit 0
fi

if [ ! -f "$ROMFILE" ]; then
  echo "skip  ROM stage: no ROM at $ROMFILE"
  echo "ROM STAGE: SKIPPED"
  exit 0
fi
for f in "$IMPORT/code.elf" "$BUILD/guest/guest" "$BUILD/pica-replay"; do
  [ -e "$f" ] || { echo "FAIL: the ROM stage needs $f (code.elf: romtool elf, or in a worktree the symlink build/import to the main checkout's)"; fail=1; }
done
[ "$fail" -eq 0 ] || { echo "ROM STAGE: FAIL"; exit 1; }

# 1. The real program, 60 frames, a fresh save directory.
mkdir "$W/save60"
rc=0
sh tools/run-guest.sh "$IMPORT/code.elf" 60 "$BUILD/guest/guest" --romfs "$ROM" \
  --save-dir "$W/save60" --frames 60 >"$W/run60.txt" 2>&1 || rc=$?
last=$(grep -a '^guest: ' "$W/run60.txt" | tail -n 1)
if [ "$rc" -eq 4 ] && [ "$last" = "guest: END after 60 frames" ]; then
  echo "ok:   the real program runs 60 frames: guest: END after 60 frames"
else
  echo "FAIL: the real program's 60 frames (exit $rc): $last"; fail=1
fi

# 2. The host goldens. A set that is missing or was made on another renderer cannot be compared:
#    a named skip (golden-check says why), never a pass.
if [ "$references" = 1 ] || [ -n "${HOST_SET:-}" ]; then
  rc=0
  if [ "$REGION" = usa ]; then
    BUILD=$BUILD PICA_REPLAY=$BUILD/pica-replay sh tools/golden-check.sh "${HOST_SET:-}" >"$W/golden-host.txt" 2>&1 || rc=$?
  else
    echo "golden: ERROR missing golden for the $REGION title (the set is the USA title's frames)" >"$W/golden-host.txt"; rc=2
  fi
  last=$(tail -n 1 "$W/golden-host.txt")
  case "$rc:$last" in
    "0:golden: PASS "*) echo "ok:   host goldens: ${last#golden: }" ;;
    "2:golden: ERROR missing golden"*|"2:golden: ERROR refusing to compare across renderers")
      echo "skip  host goldens: ${last#golden: ERROR }" ;;
    *) echo "FAIL: host goldens (exit $rc): $last"; fail=1 ;;
  esac
fi

# 3. The device goldens: the RG DS's frames, brought by a device round, against the device set.
if [ -n "${DEVICE_FRAMES:-}" ]; then
  rc=0
  BUILD=$BUILD sh tools/golden-check.sh --device "$DEVICE_FRAMES" "${DEVICE_SET:-}" \
    >"$W/golden-device.txt" 2>&1 || rc=$?
  last=$(tail -n 1 "$W/golden-device.txt")
  case "$rc:$last" in
    "0:golden: PASS "*) echo "ok:   device goldens: ${last#golden: }" ;;
    *) echo "FAIL: device goldens (exit $rc): $last"; fail=1 ;;
  esac
elif [ "$references" = 1 ]; then
  echo "skip  device goldens: no DEVICE_FRAMES given (the RG DS's <frame>-<top|bottom>-device.png)"
fi

# 4. The run checks.
run_checks
