#!/bin/sh
# Inject host writeback errors only on the synthetic output file. strace counts
# matching calls per thread. The helper closes the undo source before the writer.
set -eu
cd "$(dirname "$0")/../.."
G=${1:-build/guest/guest}
FX=${2:-build/fixtures/guest}
command -v strace >/dev/null || { echo "skip  late write errors: no strace"; exit 0; }
mkdir -p "${STATE_DIR:-build/save-late}"
T=$(mktemp -d "${STATE_DIR:-build/save-late}/run.XXXXXX")
T=$(realpath "$T")
fail() { echo "FAIL: $* ($T)"; tail -n 8 "$T/log"; exit 1; }
inject() {
  path=$1 injection=$2
  shift 2
  rc=0
  strace -f -q -P "$path" -o "$T/trace" -e trace=pwrite64,fsync,close,sync_file_range \
    -e inject="$injection" "$@" >"$T/log" 2>&1 || rc=$?
  grep -q INJECTED "$T/trace" || fail "missed $injection on $path"
}

printf 'kill first\n' >"$T/seed"
for fault in close fsync parent-close parent-fsync; do
  sd="$T/$fault"
  mkdir -p "$sd/savedata"
  cp "$T/seed" "$sd/savedata/read.bin"
  case "$fault" in
    parent-*) target=$sd nth=2 ;;
    close) target=$sd/savedata/read.bin nth=2 ;;
    fsync) target=$sd/savedata/read.bin nth=1 ;;
  esac
  inject "$target" "${fault#parent-}:error=EIO:when=$nth" sh tools/run-guest.sh "$FX/t_fs_save_kill_first.elf" 30 "$G" \
    --save-dir "$sd" --measure 1
  [ "$rc" = 3 ] && grep -q '^guest: STOP ControlArchive commit ' "$T/log" ||
    fail "commit did not stop on $fault"
  case "$fault" in
    parent-*) grep -q 'after commit rename' "$T/log" || fail "missed final parent sync" ;;
    *) grep -q 'cannot write .*read.bin' "$T/log" || fail "missed archive write" ;;
  esac
  if grep -q '^guest: SAVE .* durable ' "$T/log"; then fail "false durable commit"; fi
  cmp "$T/seed" "$sd/savedata.undo/read.bin"
  sh tools/run-guest.sh "$FX/smoke.elf" 30 "$G" --save-dir "$sd" >"$T/log" 2>&1
  cmp "$T/seed" "$sd/savedata/read.bin"
  [ ! -e "$sd/savedata.undo" ] || fail "undo not recovered"
done

mkdir -p "$T/sd/savedata"
printf 'prior' >"$T/sd/savedata/big.bin"
set -- sh tools/run-guest.sh "$FX/f_boundary_draw.elf" 30 "$G" --title usa --frames 3
"$@" --save-dir "$T/sd" --state-save-at 1 "$T/slot" >"$T/log" 2>&1 || [ "$?" = 4 ]
cp -r "$T/slot" "$T/prior"
truncate -s 300000 "$T/sd/savedata/big.bin"
for fault in exchange:fsync exchange:close fallback:fsync fallback:close \
             sync_file_range:EIO sync_file_range:EINVAL fsync:EIO close:EIO close:EINTR \
             sync_file_range:ENOSYS sync_file_range:EOPNOTSUPP sync_file_range:EINTR fsync:EINTR; do
  case "$fault" in
    exchange:*|fallback:*)
      export OOT3D_STATE_NO_EXCHANGE=0
      if [ "${fault%:*}" = fallback ]; then export OOT3D_STATE_NO_EXCHANGE=1; fi
      # place_refusal closes the parent once while resolving the absent .tmp path.
      nth=1
      if [ "${fault#*:}" = close ]; then nth=2; fi
      target=$T injection="${fault#*:}:error=EIO:when=$nth"
      ;;
    *)
      target=$T/slot.tmp/savedata/big.bin injection="${fault%:*}:error=${fault#*:}:when=1"
      ;;
  esac
  inject "$target" "$injection" "$@" --save-dir "$T/sd" --state-save-at 2 "$T/slot"
  [ "$rc" = 4 ] || fail "unexpected exit on $fault"
  case "$fault" in
    *:ENOSYS|*:EOPNOTSUPP|sync_file_range:EINTR|fsync:EINTR)
      grep -q '^guest: STATE saved at frame 2 ' "$T/log" || fail "$fault"
      grep -Eq 'fsync\(.*= 0$' "$T/trace" || fail "missing final fsync"
      if [ "$fault" = sync_file_range:EINTR ]; then
        grep -Eq 'sync_file_range\(.*= 0$' "$T/trace" || fail "missing retry"
      fi
      cmp "$T/sd/savedata/big.bin" "$T/slot/savedata/big.bin"
      ;;
    *)
      if grep -q '^guest: STATE saved ' "$T/log"; then fail "false success on $fault"; fi
      if [ "$target" = "$T" ]; then
        grep -Fq "STATE refused at frame 2: cannot sync $T:" "$T/log" || fail "$fault"
      else
        grep -q '^guest: STATE refused at frame 2: .*big.bin' "$T/log" || fail "$fault"
        [ "$(grep -c 'close(' "$T/trace")" = 1 ] || fail "close count on $fault"
      fi
      diff -r "$T/prior" "$T/slot"
      mkdir "$T/load-$fault"
      "$@" --save-dir "$T/load-$fault" --state-load "$T/slot" >"$T/log" 2>&1 || [ "$?" = 4 ]
      grep -q '^guest: STATE loaded from .*: frame 1,' "$T/log" || fail "restart after $fault"
      cmp "$T/prior/savedata/big.bin" "$T/load-$fault/savedata/big.bin"
      ;;
  esac
done
echo "SAVE-LATE: PASS prior save and slot recovered, unsupported range sync and interrupted calls handled"
