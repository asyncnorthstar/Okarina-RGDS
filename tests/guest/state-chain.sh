#!/bin/sh
# One of two independent chains started by tests/guest/run.sh under timeout.
set -eu
parent=$1
failed=0
st() {  # <output file> <STATE_DIR> <script> <args...>
  o=$1 d=$2
  shift 2
  kill -0 "$parent" 2>/dev/null || exit 1
  rc=0
  STATE_DIR="$d" sh "$@" >"$o" 2>&1 </dev/null || rc=$?
  if [ "$rc" -ne 0 ]; then
    echo "FAIL: $1 exited $rc"
    failed=1
  elif [ ! -s "$o" ]; then
    echo "FAIL: $1 produced no output"
    failed=1
  fi
}

case $2 in
  services)
    if [ -x "$BUILD/pica-live" ] && [ -x "$BUILD/pica-replay" ] && [ -e "$FIX/guest/f_boundary_draw.elf" ]; then
      st "$FIX/state-frames.txt" "$FIX/state-frames" tests/guest/state_frames.sh "$FIX/guest/guest" "$FIX/guest" "$BUILD"
    fi
    st "$FIX/state-services.txt" "$FIX/state-services" tests/guest/state_services.sh "$FIX/guest/guest" "$FIX/guest"
    st "$FIX/state.txt" "$FIX/state-test" tests/guest/state.sh "$FIX/guest/guest" 1 "$FIX/guest"
    st "$FIX/state-hostile.txt" "$FIX/state-hostile" tests/guest/state_hostile.sh "$FIX/guest/guest" "$FIX/guest"
    st "$FIX/state-live.txt" "$FIX/state-live" tests/guest/state_live.sh "$FIX/guest/guest" "$FIX/guest"
    st "$FIX/state-fuse.txt" "$FIX/state-fuse" tests/guest/state_fuse.sh "$FIX/guest/guest" "$FIX/guest"
    st "$FIX/save-kill-first.txt" "$FIX/save-kill-first" tests/guest/save_kill_first.sh "$FIX/guest/guest" "$FIX/guest"
    st "$FIX/save-quit.txt" "$FIX/save-quit" tests/guest/save_quit.sh "$FIX/save-quit" "$FIX/guest" "$BUILD/app/t_app"
    st "$FIX/save-late.txt" "$FIX/save-late" tests/guest/save_late.sh "$FIX/guest/guest" "$FIX/guest"
    st "$FIX/save-order.txt" "$FIX/save-order" tests/guest/save_order.sh "$FIX/guest/guest" "$FIX/guest"
    st "$FIX/save-stop-drain.txt" "$FIX/save-stop-drain" tests/guest/save_stop_drain.sh "$FIX/guest/guest" "$FIX/guest"
    ;;
  syscalls)
    st "$FIX/save-kill-syscalls.txt" "$FIX/save-kill-syscalls" tests/guest/save_kill_syscalls.sh "$FIX/guest/guest" "$FIX/guest"
    if [ -x "$BUILD/pica-live" ] && [ -x "$BUILD/pica-replay" ] && [ -e "$FIX/guest/f_boundary_draw.elf" ]; then
      st "$FIX/state-behind.txt" "$FIX/state-behind" tests/guest/state_behind.sh "$FIX/guest/guest" "$FIX/guest" "$BUILD"
    fi
    st "$FIX/save-kill.txt" "$FIX/save-kill" tests/guest/save_kill.sh "$FIX/guest/guest" "$FIX/guest"
    st "$FIX/save-lock.txt" "$FIX/save-lock" tests/guest/save_lock.sh "$FIX/guest/guest" "$FIX/guest"
    st "$FIX/save-helper.txt" "$FIX/save-helper" tests/guest/save_helper.sh "$FIX/guest/guest" "$FIX/guest"
    ;;
  *) echo "FAIL: unknown savestate chain $2"; exit 1 ;;
esac
exit "$failed"
