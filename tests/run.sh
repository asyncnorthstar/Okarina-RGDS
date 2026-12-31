#!/bin/sh
# The fixture test gate: runs against synthetic fixtures only (no game data).
#
# A thin driver over one script per area, tests/<area>/run.sh, each on the shared prelude
# tests/lib.sh. Usage: sh tests/run.sh [area...]; no area selects the full list.
# Each area ends with "AREA <area>: PASS"; an area that fails, or exits 0 without that line,
# fails the gate. The verdict line below is what tools/preflight.sh looks for.
#
# PREFLIGHT_AREAS limits concurrent areas (AREA_SERIAL=1: one after the other); their output is printed in the
# order above, each area's block with a "time  area <name>: <s> s" line, so each area
# reports its own elapsed time even when it finishes early.
set -eu
cd "$(dirname "$0")/.."

ALL="romtool pica docs app builder builder-apk guest guest64 boundary tools site"
# The fast stage can request a subset of app or the guest's save-on-quit test.
subsets="app-android app-launcher app-linux-build app-save-quit"
# The driver's own test (tests/tools) runs it over stub areas: AREA_ROOT holds <area>/run.sh
# in place of tests/, AREA_LIST names them in place of ALL.
if [ -n "${AREA_LIST:-}" ]; then ALL=$AREA_LIST; subsets=; fi
ROOT=${AREA_ROOT:-tests}
requested=$#
[ "$requested" -gt 0 ] || set -- $ALL

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
trap 'exit 130' INT TERM HUP

t_all=$(date +%s)
fail=0
todo=""
for a in "$@"; do
  case " $ALL $subsets " in
    *" $a "*) ;;
    *) echo "FAIL: tests/run.sh: no area named '$a' (areas: $ALL${subsets:+ $subsets})"; fail=1; continue ;;
  esac
  case " $todo " in *" $a "*) ;; *) todo="$todo $a" ;; esac
done
unset GUEST_FIXTURE_ROOT
case " $todo " in
  *" guest "*) case " $todo " in *" guest64 "*) export GUEST_FIXTURE_ROOT="$tmp" ;; esac ;;
esac
case "${PREFLIGHT_AREAS:-1}" in
  *[!0-9]*|0*) echo "FAIL: PREFLIGHT_AREAS must be a positive integer"; exit 2 ;;
esac
# Each area has its own output files. Let xargs reap the workers and fill each
# free slot immediately. A worker that dies cannot leave us polling a missing file.
limit=${PREFLIGHT_AREAS:-0}
[ -z "${AREA_SERIAL:-}" ] || limit=1
# Start the long areas first when Full has a limited number of slots. Keep
# explicit selections, stub lists, the serial order and reporting unchanged.
queue=$todo
if [ "$requested" -eq 0 ] && [ -z "${AREA_LIST:-}" ] && [ "$limit" -gt 1 ]; then
  queue=
  for a in app guest pica guest64 builder-apk tools $todo; do
    case " $queue " in *" $a "*) continue ;; esac
    case " $todo " in *" $a "*) queue="$queue $a" ;; esac
  done
fi
if [ -n "$queue" ]; then
  # Restore signals inherited from background jobs or nohup for the guest and pty tests.
  # shellcheck disable=SC2086
  printf '%s\n' $queue | xargs -P "$limit" -n 1 sh -ec '
    root=$1 tmp=$2 subsets=$3 area=$4
    t0=$(date +%s)
    rc=0
    case " $subsets " in
      *" $area "*) set -- "$root/app/run.sh" "$area" ;;
      *) set -- "$root/$area/run.sh" ;;
    esac
    env --default-signal=HUP,INT,QUIT sh "$@" >"$tmp/$area.out" 2>&1 </dev/null || rc=$?
    echo "$rc $(( $(date +%s) - t0 ))" >"$tmp/$area.result"
  ' sh "$ROOT" "$tmp" "$subsets" || fail=1
fi

for a in $todo; do
  if ! read -r rc seconds <"$tmp/$a.result"; then
    echo "FAIL: no result for $ROOT/$a/run.sh"; fail=1; continue
  fi
  cat "$tmp/$a.out"
  echo "time  area $a: $seconds s"
  if [ "$rc" -ne 0 ]; then
    echo "FAIL: $ROOT/$a/run.sh exited $rc"; fail=1
  elif [ "$(tail -n 1 "$tmp/$a.out")" != "AREA $a: PASS" ]; then
    echo "FAIL: $ROOT/$a/run.sh exited 0 without its verdict line"; fail=1
  fi
done

echo "time  all areas: $(($(date +%s) - t_all)) s"
[ "$fail" -eq 0 ] && echo "ROMTOOL TESTS: PASS" || { echo "ROMTOOL TESTS: FAIL"; exit 1; }
