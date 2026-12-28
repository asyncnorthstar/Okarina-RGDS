# Savestates of the real program as it runs on the RG DS (docs/savestate.md):
# tools/state-same.sh in its two modes. capture: the loaded run's recording starts at frame N
# and holds the uninterrupted recording's frame records N..M byte for byte, and replayed from the
# renderer's part (pica-replay digest --save/--load) its pictures are the uninterrupted ones.
# boundary: the three runs under pica-live as the app runs the guest, the save asking it for the
# renderer's part, the loaded run's pictures (a digest of both screens per frame) the
# uninterrupted run's from frame N on. The title route at 30 and the sword route at 4000 (after
# the first save file and five anchors, the circle pad in motion), as tests/rom/checks/state-same.sh.
# expect: state-same-frames: title 30/60 capture SAME, title 30/60 boundary SAME, sword 4000/4600 capture SAME, sword 4000/4600 boundary SAME
# expect-eur: state-same-frames: title 30/60 capture SAME, title 30/60 boundary SAME
# expect-jpn: state-same-frames: title 30/60 capture SAME, title 30/60 boundary SAME
# Other regions: docs/input/sword.input is a frame-timed recording of the USA title, so
# the sword case runs for USA only; the title route has no input and runs in every region.
set -eu
build=$(dirname "$(dirname "$GUEST")")
out=

run_mode() {
  WORK="$OUT/$r-$n-$1" BUILD=$build ROM=$ROM env --default-signal=HUP,INT,QUIT \
    sh tools/state-same.sh "$r" "$n" "$m" "$1" >"$OUT/$r-$n-$1.txt" 2>&1
}

check_mode() {
  mode=$1 rc=$2 count=$((m - n + 1))
  last=$(tail -n 1 "$OUT/$r-$n-$mode.txt")
  records=
  [ "$mode" != capture ] || records=", $count frame records equal"
  case "$rc:$last" in
    "0:STATE: SAME $r $mode saved at $n, loaded to $m: $m GX fingerprints, "*"$records, $count pictures from frame $n equal")
      out="$out${out:+, }$r $n/$m $mode SAME" ;;
    *) echo "$r $n/$m $mode (exit $rc): $last"; exit 1 ;;
  esac
  rm -rf "$OUT/$r-$n-$mode"
}

route() {
  r=$1 n=$2 m=$3
  capture=0 boundary=0
  # Independent work directories and guests. Reap both before checking either verdict.
  if [ "$(nproc)" -ge 2 ] && [ -z "${AREA_SERIAL:-}" ]; then
    run_mode capture &
    pid=$!
    run_mode boundary || boundary=$?
    wait "$pid" || capture=$?
  else
    run_mode capture || capture=$?
    run_mode boundary || boundary=$?
  fi
  check_mode capture "$capture"
  check_mode boundary "$boundary"
}

route title 30 60
[ "${REGION:-usa}" != usa ] || route sword 4000 4600
echo "state-same-frames: $out"
