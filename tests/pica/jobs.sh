# Bound the whole process group, including stopped workers and their children.
pj_supervise() {
  pj_status=0
  timeout --kill-after=5 "$@" || pj_status=$?
  case $pj_status in
    124|137) echo "FAIL: tests/pica workers exceeded the time limit ($1) or were killed" ;;
  esac
  return "$pj_status"
}

# Only the parent waits for workers. A signal or an early exit is a result too.
pj_jobs=
pj_track() {
  pj_jobs="$pj_jobs $1:$2"
}

pj_join() {
  for pj_job in $pj_jobs; do
    case $pj_job in "$1:"*)
      pj_rc=0
      wait "${pj_job#*:}" || pj_rc=$?
      cat "$J/$1.out" || fail=1
      if [ "$pj_rc" -ne 0 ]; then
        echo "FAIL: tests/pica block $1 exited $pj_rc"
        fail=1
      elif ! grep -Eq '^(ok:|skip )' "$J/$1.out"; then
        echo "FAIL: tests/pica block $1 exited without a result"
        fail=1
      fi
      return ;;
    esac
  done
  echo "FAIL: no tests/pica worker for $1"
  fail=1
}
