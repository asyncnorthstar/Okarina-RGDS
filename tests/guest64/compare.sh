#!/bin/sh
# Compare a synthetic program on both guests. Matching errors do not prove that
# the program reached its check. Require the outcome declared by tests/guest.
# Usage: sh tests/guest64/compare.sh <name> <fixture dir> <32-bit guest> <64-bit guest> <work dir> [shared 32-bit logs]
# Prints "SAME <name> <exit>" or "DIFF <name> ...".
set -eu
. tests/guest/save_dir.sh
t=$1 fx=$2 g32=$3 g64=$4 w=$5/$1
refs=${6:-}
src=tests/guest/$t.c
fail() { echo "DIFF $t: $*"; exit 0; }  # run.sh counts the verdicts after xargs
rm -rf "$w"
mkdir -p "$w/a" "$w/b"

title=usa
case $t in *-eur|*-jpn) title=${t##*-} ;; esac
set -- --title "$title"
# run-one only passes input scripts for s_ and f_ and a tree for f_.
case $t in
  t_*) [ ! -e "tests/guest/$t.input" ] || refs= ;;
  s_*|f_*) ;;
  *) refs= ;;
esac
case $t in
  interp|interp-eur|interp-jpn) set -- "$@" --lever 1024 ;;
  boots) set -- "$@" --boots 33 ;;
  t_fs_save_handles) ulimit -n 64 ;;
esac
[ ! -e "tests/guest/$t.input" ] || set -- "$@" --input-script "tests/guest/$t.input"
romfs="$fx/romfs.bin:0x1000:0x1800"
seed=
if [ -f "$src" ]; then
  if grep -q '^// romfs: tree$' "$src"; then
    romfs="$fx/romfs-tree.bin:$(cat "$fx/romfs-tree.range")"
    case $t in
      f_*) [ "$(sed -n '2p' "$src")" = "// romfs: tree" ] || refs= ;;
      *) refs= ;;
    esac
  fi
  if grep -q '^// save-' "$src"; then seed=1; fi
fi
set -- "$@" --romfs "$romfs"

expected=0
name=${t#?_}
sample=
case $t in
  b_*|f_*)
    frames=$(sed -n '1s|^// frames: \([0-9][0-9]*\)$|\1|p' "$src")
    [ -n "$frames" ] || fail "missing frame limit in $src"
    set -- "$@" --frames "$frames"
    expected=4
    # Give both guests the same sample before the first frame.
    case $t in
      b_apt_boundary) sample="0 0 0 event=home" ;;
      b_apt_boundary_sleep) sample="0 0 0 event=sleep"; name=apt_boundary ;;
      b_hid_boundary) sample="0x009 0x00C9007B 1" ;;
      b_hid_record) sample="0x001 0 0 cpad=0,80" ;;
      b_*) fail "missing boundary sample" ;;
    esac ;;
  t_poll_yield-eur|t_poll_yield-jpn) name=poll_yield ;;
  interp-eur|interp-jpn) name=interp ;;
  s_*|c_*)
    reason=$(sed -n '1s|^// expect-stop: ||p' "$src")
    case $t in
      s_*) expected=3; [ -n "$reason" ] || fail "missing STOP reason in $src" ;;
      c_*) expected=139 ;;
    esac ;;
  stop) expected=3; reason="unimplemented svc 0x02 QueryMemory at site 0x00100000" ;;
  smoke-nostack) expected=2 ;;
esac

run() {
  side=$1 guest=$2
  shift 2
  d=$w/$side
  # run-one.sh uses the same USA row, input, frame limit and save setup
  # for these cases. Keep the two verdicts independent. Special programs,
  # including the regional controls and boundary samples, always run here.
  root=$d/
  log=$d/log
  if [ "$side" = a ] && [ -n "$refs" ] && [ -f "$refs/guest-$t.rc" ]; then
    read -r rc <"$refs/guest-$t.rc" || fail "missing native status"
    read -r root <"$refs/root" || fail "missing native root"
    log=$refs/guest-$t.txt
    [ -s "$log" ] || fail "missing native log"
  else
    save=$d/save
    if [ -n "$seed" ]; then save=$(FIX="$d" save_dir "$t" "$src"); fi
    set -- sh tools/run-guest.sh "$fx/$t.elf" 60 "$guest" "$@" --save-dir "$save"
    if [ -n "$sample" ]; then
      # shellcheck disable=SC2086
      set -- timeout -s KILL 120 "${BUILD:-build}/boundary/t_input" live "$d/input.bin" \
        $sample -- "$@" --boundary "$d/input.bin"
    fi
    rc=0
    "$@" >"$d/log" 2>&1 || rc=$?
    if [ -n "$sample" ]; then
      [ "$rc" -eq 0 ] && grep -aqx 't_input: command exit 4' "$d/log" ||
        fail "$guest: boundary reader exited $rc: $(tail -n 1 "$d/log")"
      rc=4
    fi
  fi
  [ "$rc" -eq "$expected" ] || fail "$guest: exit $rc, expected $expected: $(tail -n 1 "$log")"
  # Keep the relative file name in OpenFile errors. Only the two private roots differ.
  LC_ALL=C awk -v root="$root" '
    /^guest: (patch|net|record|MEASURE|SAVE)|^qemu|^Segmentation|^Speicher/ { next }
    /^guest: (boundary |STOP OpenFile: )/ && (at = index($0, root)) {
      $0 = substr($0, 1, at-1) substr($0, at+length(root))
    }
    { print }
  ' "$log" >"$d/lines"
}

a=$w/a/lines b=$w/b/lines
compare() {
  run a "$g32" "$@"
  run b "$g64" "$@"
  # Native Thumb reaches the thread return. The translator stops at the entry.
  if [ "$t" = s_thread_return_thumb ]; then
    grep -aq '^guest: STOP jit: Thumb code at ' "$b" || fail "missing Thumb STOP"
  elif ! cmp -s "$a" "$b"; then
    fail "logs differ: $(diff "$a" "$b" | grep '^[<>]' | head -n 2 | cut -c1-160 | tr '\n' ' ')"
  fi
}

case $t in
  t_poll_yield-eur|t_poll_yield-jpn)
    # Check the refusal separately, then exercise the actual regional poll loop.
    expected=2
    compare --title usa --romfs "$romfs"
    grep -aFxq "guest: FAIL patch: poll yield: the movie thread's branch is not this image's (USA Rev 1's code.elf only)" "$a" &&
      ! grep -aq '^guest: enter' "$a" || fail "wrong-region poll loop was not refused before entry"
    expected=0 ;;
esac
compare "$@"
# The exits and logs now agree, apart from the named Thumb STOP above.
case $t in
  stop|s_*|c_*)
    stop=$(grep -a '^guest: STOP ' "$a" | head -n 1)
    case $stop in *"$reason"*) ;; *) fail "wanted STOP containing '$reason', got '$stop'" ;; esac
    if [ "$expected" -eq 139 ]; then
      case $stop in
        "guest: STOP data abort at pc "*" (guest code), address "*" (SIGSEGV)") ;;
        *) fail "expected a guest data abort, got '$stop'" ;;
      esac
    fi
    ! grep -aqE '^debug: (PASS|FAIL)' "$a" "$b" || fail "unexpected test verdict before STOP" ;;
  smoke-nostack)
    grep -aq '^guest: FAIL load: no usable PT_GNU_STACK' "$a" || fail "missing stack error" ;;
  x_fail)
    grep -aq '^debug: FAIL x_fail.c:' "$a" && ! grep -aq '^debug: PASS' "$a" ||
      fail "negative control did not fail as expected" ;;
  *)
    if grep -aqE '^(debug: FAIL|guest: (FAIL|STOP))' "$a"; then
      fail "unexpected failure: $(grep -aE 'FAIL|STOP' "$a" | head -n 1)"
    fi
    case $t in
      smoke) want='debug: smoke: ok' ;;
      panel|panel-eur|panel-jpn) want='debug: panel: site 2 y' ;;
      *) want="debug: PASS $name" ;;
    esac
    grep -aFxq "$want" "$a" || fail "missing '$want'"
    if [ "$expected" -eq 4 ]; then
      grep -aFxq "guest: END after $frames frames" "$a" || fail "did not reach frame $frames"
    fi ;;
esac
echo "SAME $t $expected"
