"""Exercise the ROM save test and its kill harness with a synthetic guest."""

import os
from pathlib import Path
import shutil
import subprocess
import tempfile


check = Path("tests/rom/checks/save-kill.sh")
stub = r"""set -eu
shift 3
at=$OOT3D_FS_KILL_AT
mode=cold
while [ $# -gt 0 ]; do
  case $1 in
    --save-dir) sd=$2 ;;
    --frames) frames=$2 ;;
    --state-save-at) mode=save frame=$2 state=$3; shift ;;
    --state-load) mode=load state=$2 ;;
    --input-script) [ "$2" = docs/input/save-files.input ] ;;
    --romfs) ;;
    *) exit 2 ;;
  esac
  shift 2
done
echo "$frames $at $mode" >>"$OUT/calls"
if [ "$frames" = 60 ]; then
  mkdir -p "$sd/savedata"
  if [ "$at" != 0 ]; then
    step='recover aside'
    [ "$at" = 1 ] || step=recovered
    [ "$FAULT" != recovery-step ] || step=write
    echo "guest: FS KILL $at $step"
    [ "$FAULT" != recovery-exit ] || exit 3
    exit 137
  fi
  rmdir "$sd/savedata.undo" 2>/dev/null || true
  [ "$FAULT" != short-reader ] || { echo 'guest: END after 59 frames'; exit 4; }
  echo 'guest: END after 60 frames'
  [ "$FAULT" != reader-exit ] || exit 137
  [ "$FAULT" != wrong-end ] || echo 'guest: END after 61 frames'
  [ "$FAULT" != restart-exit ] || [ "${sd##*/}" != rk ] || exit 3
  exit 4
fi
[ "$frames" = 3000 ] && [ -z "$(ls -A "$sd")" ] || exit 2
mkdir "$sd/savedata"
if [ "$mode" = save ] && [ "$FAULT" != no-save ]; then
  mkdir -p "$state/savedata"
  echo state >"$state/guest.bin"
  [ "$FAULT" != dirty ] || echo data >"$state/savedata/file"
  [ "$FAULT" = late-save ] || echo "guest: STATE saved at frame $frame to $state: synthetic"
elif [ "$mode" = load ]; then
  [ -s "$state/guest.bin" ] || exit 2
  [ "$FAULT" = no-load ] || echo "guest: STATE loaded from $state: frame 900, synthetic"
fi
case "$at" in
  1) step='open for writing' ;;
  2) step='set size' ;;
  3) step=write ;;
  4) step='undo copied' ;;
  5) step='undo in place' ;;
  6) step=applied ;;
  7) step='commit synced' ;;
  8) step=committed ;;
  9) step='undo removed' ;;
esac
if [ "$at" -ge 5 ] && [ "$at" -le 7 ]; then mkdir "$sd/savedata.undo"; fi
if [ "$at" -ge 8 ]; then truncate -s 5340 "$sd/savedata/save00.bin"; fi
if [ "$at" = 10 ]; then
  echo 'guest: END after 3000 frames'
  [ "$FAULT" != writer-exit ] || exit 3
  exit 4
fi
[ "$FAULT" != wrong-step ] || step=write
echo "guest: FS KILL $at $step"
[ "$FAULT" != late-save ] || echo "guest: STATE saved at frame $frame to $state: synthetic"
[ "$FAULT" != kill-exit ] || exit 3
exit 137
"""

with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    (root / "tools").mkdir()
    shutil.copyfile("tools/save-kill.sh", root / "tools/save-kill.sh")
    (root / "tools/run-guest.sh").write_text(stub)

    def run(fault):
        out = root / fault
        out.mkdir()
        env = dict(PATH=os.defpath, OUT=str(out), FAULT=fault, ELF="test.elf", ROM="synthetic", GUEST="test")
        return subprocess.run(["sh", check.resolve()], cwd=root, env=env, text=True, timeout=10,
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT)

    result = run("ok")
    calls = ["60 0 cold"]
    for step in range(1, 11):
        mode = "save" if step == 1 else "cold" if step == 10 else "load"
        calls.append(f"3000 {step} {mode}")
        if step in (5, 6, 7):
            calls.extend(["60 1 cold", "60 0 cold", "60 2 cold", "60 0 cold"])
        calls.append("60 0 cold")
    if result.returncode or result.stdout.strip() != "save-kill: PASS 9 steps, 1 commits, 6 recovery kills":
        raise SystemExit(f"unexpected save test result\n{result.stdout}")
    if (root / "ok/calls").read_text().splitlines() != calls:
        raise SystemExit("wrong checkpoint, kill sequence or cold restart")

    faults = {
        "reader-exit": "next0.log (exit 137)",
        "wrong-end": "END after 61 frames",
        "short-reader": "END after 59 frames",
        "restart-exit": "rn5.1.log (exit 3)",
        "no-save": "did not save",
        "late-save": "did not save",
        "dirty": "nonempty archive",
        "no-load": "did not load",
        "wrong-step": "expected 'open for writing'",
        "kill-exit": "exit 3, not 137",
        "recovery-step": "unexpected recovery step 1",
        "recovery-exit": "exit 3, not 137",
        "writer-exit": "w10.log (exit 3)",
    }
    for fault, detail in faults.items():
        result = run(fault)
        if result.returncode != 1 or "SAVE-KILL: FAIL" not in result.stdout or detail not in result.stdout:
            raise SystemExit(f"{fault}: expected a named failure, got {result.returncode}\n{result.stdout}")

    # A pass line from the harness cannot override a failing exit code.
    (root / "tools/save-kill.sh").write_text("""
mkdir -p "$1/sd/savedata"
truncate -s 5340 "$1/sd/savedata/save00.bin"
echo 'SAVE-KILL: PASS 9 steps, 1 commits, 6 recovery kills'
exit 7
""")
    result = run("harness-exit")
    if result.returncode != 1 or "exit 7" not in result.stdout:
        raise SystemExit(f"unexpected harness verdict\n{result.stdout}")

print("SAVE-KILL CHECK: PASS")
