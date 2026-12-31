#!/bin/sh
# Run the host binaries in source order. The random fragment programs can
# compile alongside the vertex programs. Keep the report in source order.
set -eu
bin=$1
logs=$2

run_program() {
  short=${1#?_}
  rc=0
  "$bin/$1" >"$logs/$1.log" 2>&1 || rc=$?
  if [ "$rc" -eq 0 ] && [ "$(tail -n 1 "$logs/$1.log")" = "PASS $short" ] &&
     ! grep -q 'FAIL' "$logs/$1.log"; then
    echo "ok:   pica test $short"
  else
    echo "FAIL: pica test $short (exit $rc):"
    tail -n 5 "$logs/$1.log" | sed 's/^/      /'
    return 1
  fi
}

fragment=
if [ -z "${AREA_SERIAL:-}" ] && [ "$(nproc)" -ge 2 ] &&
   [ "$(sh tools/jobs.sh)" -ge 2 ] && [ -f tests/pica/v_fragment.cpp ]; then
  run_program v_fragment >"$logs/v_fragment.verdict" 2>&1 &
  fragment=$!
fi

fail=0 cpu=0 vk=0
set -- tests/pica/t_*.cpp tests/pica/v_*.cpp
for src do
  [ -e "$src" ] || continue
  name=${src##*/}; name=${name%.cpp}
  case "$name" in t_*) cpu=$((cpu + 1));; v_*) vk=$((vk + 1));; esac
  if [ "$name" = v_fragment ] && [ -n "$fragment" ]; then continue; fi
  run_program "$name" >"$logs/$name.verdict" 2>&1 || fail=1
done
if [ -n "$fragment" ]; then
  wait "$fragment" || fail=1
fi
for src do
  [ -e "$src" ] || continue
  name=${src##*/}; name=${name%.cpp}
  if [ -s "$logs/$name.verdict" ]; then
    cat "$logs/$name.verdict"
  else
    echo "FAIL: pica test $name exited without a result"
    fail=1
  fi
done
[ "$cpu" -gt 0 ] && [ "$vk" -gt 0 ] || { echo "FAIL: missing PICA tests"; fail=1; }
exit "$fail"
