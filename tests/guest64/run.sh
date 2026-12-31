#!/bin/sh
# tests/guest64: the 64-bit guest (runtime/guest64/jit.cpp translates the game's code) against the
# 32-bit guest, which runs it as it is: both under qemu on this host, no game data.
# Run by tests/run.sh, or alone: sh tests/guest64/run.sh      RANDOM_SEEDS=<n>: more programs
. "$(dirname "$0")/../lib.sh"
. tests/guest64/verdict.sh
seeds=${RANDOM_SEEDS:-40}
case "$seeds" in
  0*|*[!0-9]*) echo "FAIL: RANDOM_SEEDS must be a positive integer"; exit 2 ;;
esac
W="$FIX/guest64"
NDK=${ANDROID_NDK:-$HOME/Tools/android-sdk/ndk/27.2.12479018}
if [ ! -x "$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/clang" ] || ! command -v qemu-arm >/dev/null 2>&1 ||
   ! command -v qemu-aarch64 >/dev/null 2>&1 || ! unshare -Urpf true 2>/dev/null; then
  echo "skip  64-bit guest: no NDK, qemu-arm, qemu-aarch64 or user namespaces on this runner (no check was run)"
  area_done guest64
  exit 0
fi
mkdir -p "$W"
# Each guest and its working files stay private to this area.
if sh tools/build-guest.sh "$W" >"$W/build.txt" 2>&1 && sh tools/build-guest64.sh "$W" >>"$W/build.txt" 2>&1 &&
   guest_fixtures "$W/elf" >>"$W/build.txt" 2>&1; then
  echo "ok:   both guests and the synthetic programs build"
else
  echo "FAIL: 64-bit guest: a build failed"; tail -n 20 "$W/build.txt" | sed 's/^/      /'; fail=1
  area_done guest64
fi
G32="$W/guest"; G64="$W/guest64"

expect 0 "what the translator does not know ends the run by name" python3 tests/guest64/stops.py "$G64" "$W/stops"

# Both guests can fail identically. Swap in a failed assertion, a different
# STOP and a program that needs more frames before it prints PASS.
mkdir "$W/bad"
cp "$W/elf/romfs.bin" "$W/bad/"
for pair in t_arbiter:x_fail s_thread_return:stop f_boundary_draw:f_dsp_frame_count; do
  t=${pair%:*}
  cp "$W/elf/${pair#*:}.elf" "$W/bad/$t.elf"
  result=$(sh tests/guest64/compare.sh "$t" "$W/bad" "$G32" "$G64" "$W/negative")
  case "$result" in
    "DIFF $t: "*) echo "ok:   comparison rejects ${pair#*:} as $t on both guests" ;;
    *) echo "FAIL: comparison accepted ${pair#*:} as $t: $result"; fail=1 ;;
  esac
done

# A late failure invalidates a shared result even if the program printed PASS.
mkdir "$W/ref-test"
echo "$W/" >"$W/ref-test/root"
echo 137 >"$W/ref-test/guest-t_arbiter.rc"
echo "debug: PASS arbiter" >"$W/ref-test/guest-t_arbiter.txt"
result=$(sh tests/guest64/compare.sh t_arbiter "$W/elf" "$G32" "$G64" "$W/negative" "$W/ref-test")
case "$result" in
  "DIFF t_arbiter: $G32: exit 137, expected 0:"*) echo "ok:   comparison rejects a killed reference guest" ;;
  *) echo "FAIL: wrong result for a killed reference guest: $result"; fail=1 ;;
esac

# The comparison above deliberately substitutes other programs and must
# always run both guests. For the unmodified shared fixtures, the 32-bit
# logs are usable only if the two areas built the same executable.
refs=
if [ -n "${GUEST_FIXTURE_ROOT:-}" ] && cmp -s "$G32" "$GUEST_FIXTURE_ROOT/native/guest"; then
  refs=$GUEST_FIXTURE_ROOT/native
  echo "ok:   32-bit guest binaries match, reusing completed runs of the common programs"
fi
# Every program must reach its expected outcome as well as match the other guest.
(cd "$W/elf" && ls ./*.elf) | sed 's|^\./||; s|\.elf$||' |
  xargs -P "$(nproc)" -I{} sh tests/guest64/compare.sh {} "$W/elf" "$G32" "$G64" "$W/cmp" "$refs" >"$W/cmp.txt"
n=$(grep -c '^SAME ' "$W/cmp.txt" || true); all=$(ls "$W"/elf/*.elf | wc -l)
if [ "$n" -eq "$all" ] && [ "$n" -gt 400 ]; then echo "ok:   $n synthetic programs reached their expected outcomes on both guests"
else echo "FAIL: $n of $all synthetic programs passed comparison"; grep -v '^SAME ' "$W/cmp.txt" | sed 's/^/      /' | head -n 20; fail=1; fi

# Random code: registers, flags with Q and GE, VFP registers and the FPSCR after each block; memory
# too for the kinds memory and flags.
for kind in words memory flags; do
  seq 1 "$seeds" | xargs -P "$(nproc)" -I{} sh tests/guest64/random.sh "$kind" {} "$G32" "$G64" "$W/random" >"$W/random.txt"
  n=$(grep -c '^SAME ' "$W/random.txt" || true)
  if [ "$n" -eq "$seeds" ]; then echo "ok:   $n random programs ($kind): the same registers, flags, FPSCR and memory"
  else echo "FAIL: $n of $seeds random programs ($kind) the same"; grep -v '^SAME ' "$W/random.txt" | sed 's/^/      /' | head -n 10; fail=1; fi
done

# A common early exit would leave equal prefixes on both architectures.
head -n 1200 "$W/random/words-1/a.txt" >"$W/prefix"
if complete_trace 3000 "$W/prefix"; then
  echo "FAIL: a truncated random trace was accepted"; fail=1
fi

# Each of the four savestate suites owns its saves and logs.
state() {  # <label> <verdict> <script> <args...>
  label=$1; verdict=$2; s=$3; shift 3
  if GUEST_SAVE_DIR="$W/$s.save" STATE_DIR="$W/$s" sh "tests/guest/$s.sh" "$G64" "$@" >"$W/$s.txt" 2>&1 && grep -q "^$verdict: PASS" "$W/$s.txt"; then
    echo "ok:   savestates, $label ($(grep "^$verdict: PASS" "$W/$s.txt" | cut -d' ' -f3-))"
  else
    echo "FAIL: savestates, $label"; tail -n 10 "$W/$s.txt" | sed 's/^/      /'; return 1
  fi
}
services() { state "services at the selected frames" STATE-SERVICES state_services "$W/elf"; }
pid=
if [ -z "${AREA_SERIAL:-}" ] && [ "$(nproc)" -ge 2 ]; then
  services &
  pid=$!
else
  services || fail=1
fi
state "a program split at every frame" STATE state 1 "$W/elf" || fail=1
state "damaged states refused" STATE-HOSTILE state_hostile "$W/elf" || fail=1
state "a load over the player's saves" STATE-LIVE state_live "$W/elf" || fail=1
if [ -n "$pid" ]; then wait "$pid" || fail=1; fi

# Reject a state of the other guest because the 32-bit image is patched.
if sh tools/run-guest.sh "$W/elf/t_state_kinds.elf" 30 "$G32" --gx-hash 1 --save-dir "$W/o32" \
     --state-save-at 2 "$W/state32" >"$W/o32.txt" 2>&1 &&
   [ -s "$W/state32/guest.bin" ] && [ -s "$W/state32/meta.txt" ] &&
   grep -aq '^guest: STATE saved at frame 2 ' "$W/o32.txt" &&
   grep -axq 'debug: PASS state_kinds' "$W/o32.txt" &&
   grep -axq 'guest: EXIT ExitProcess' "$W/o32.txt"; then
  rc=0
  sh tools/run-guest.sh "$W/elf/t_state_kinds.elf" 30 "$G64" --gx-hash 1 --save-dir "$W/o64" \
    --state-load "$W/state32" >"$W/o64.txt" 2>&1 || rc=$?
  echo 'guest: FAIL state-load: cannot open <dir>/guest.bin' >"$W/missing.txt"
  if wrong_image "$rc" "$W/o64.txt" && ! wrong_image 2 "$W/missing.txt"; then
    echo "ok:   a savestate of the 32-bit guest is refused before the program runs"
  else
    echo "FAIL: a savestate of the 32-bit guest: exit $rc"; tail -n 3 "$W/o64.txt"; fail=1
  fi
else
  echo "FAIL: 32-bit guest did not save a complete state"; tail -n 3 "$W/o32.txt"; fail=1
fi
area_done guest64
