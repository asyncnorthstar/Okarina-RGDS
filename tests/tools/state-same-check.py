"""Check saved audio boundaries and the ROM verdicts without a game image."""

import os
from pathlib import Path
import struct
import subprocess
import tempfile
import wave


def state(frame, blocks):
    # docs/savestate.md, SCHED (runtime/hle/state.h): frame and cumulative DSP block count.
    header = struct.pack("<8sIIQ", b"OOT3DSST", 5, frame, 0)
    sched = struct.pack("<40xII16x", frame, blocks)
    return header + struct.pack("<II", 7, len(sched)) + sched + bytes(8)


def sound(path, blocks):
    with wave.open(str(path), "wb") as wav:
        wav.setparams((2, 2, 32728, 0, "NONE", ""))
        for value in blocks:
            wav.writeframes(bytes([value]) * 160 * 2 * 2)


guest = """set -eu
case " $* " in
  *" --state-load "*) tag=l; dir=l.state ;;
  *" --frames 30 "*) tag=b; dir=state ;;
  *) tag=a; dir=a.state ;;
esac
mkdir "$WORK/$dir"
cp "$tag.bin" "$WORK/$dir/guest.bin"
if [ -f "$tag.wav" ]; then cp "$tag.wav" "$WORK/$tag.wav"; fi
cat "$tag.log"
exit 4
"""

verdict = """set -eu
count=$3 bytes=640 rc=0
case "$FAULT" in
  exit) rc=7 ;;
  short) count=$(($3 - 1)) ;;
  empty) bytes=0 ;;
esac
echo "STATE: SAME $1 saved at $2, loaded to $3: $count GX fingerprints, 0 lines, the states at $3 equal (2 records), $bytes bytes of sound"
exit "$rc"
"""

with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    (root / "tools").mkdir()
    (root / "tests/rom").mkdir(parents=True)
    (root / "tests/rom/lib.sh").write_bytes(Path("tests/rom/lib.sh").read_bytes())
    (root / "out").mkdir()
    (root / "save/savedata").mkdir(parents=True)
    (root / "save/savedata/save00.bin").touch()
    for path in ("tools/state-same.sh", "tools/rom-range.sh", "tools/recording.sh"):
        (root / path).write_bytes(Path(path).read_bytes())
    (root / "tools/run-guest.sh").write_text(guest)
    env = dict(PATH=os.defpath, WORK="work", OUT="out", SAVE="save", ROM="a.bin:0:1",
               IMAGE="a.bin", BUILD=".", GUEST="build/guest/guest", REGION="usa")
    (root / "guest").mkdir()
    (root / "guest/guest").touch()

    def check(cmd, code, message, fault=""):
        result = subprocess.run(["sh", *cmd], cwd=root, env=dict(env, FAULT=fault), text=True,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=10)
        if result.returncode != code or message not in result.stdout:
            raise SystemExit(f"{cmd} {fault}: expected {code} and {message}, got "
                             f"{result.returncode}\n{result.stdout}")

    # The guest can mix more blocks between the save point and END. B saves after
    # block 2 and ends after 3. A and L both save after 4 and end after 5.
    for tag, start, end, saved, total in (("a", 0, 60, 4, 5), ("b", 0, 30, 2, 3), ("l", 30, 60, 4, 5)):
        (root / f"{tag}.bin").write_bytes(state(end, saved))
        lines = ["guest: enter test" if start == 0 else "guest: STATE loaded from work/state"]
        lines.extend(f"guest: gx frame {k}" for k in range(start, end))
        lines.extend([f"guest: STATE saved at frame {end} to work", f"dsp: {total} audio frames",
                      f"guest: END after {end} frames"])
        (root / f"{tag}.log").write_text("\n".join(lines) + "\n")
    run = ["tools/state-same.sh", "title", "30", "60"]
    sound(root / "a.wav", [1, 2, 3, 4, 5])
    sound(root / "l.wav", [3, 4, 5])
    check(run, 0, "1920 bytes of sound")
    for blocks in ([4, 5], [], [9, 4, 5]):
        sound(root / "l.wav", blocks)
        check(run, 1, "STATE: DIFF title sound")
    (root / "l.wav").unlink()
    check(run, 1, "STATE: DIFF title sound")
    sound(root / "l.wav", [3, 4, 5])
    sound(root / "a.wav", [2, 3, 4, 5])
    check(run, 1, "STATE: DIFF title sound")

    # An empty suffix cannot prove that the loaded process produced sound.
    (root / "b.bin").write_bytes(state(30, 5))
    sound(root / "a.wav", [1, 2, 3, 4, 5])
    sound(root / "l.wav", [])
    check(run, 1, "STATE: DIFF title sound")

    (root / "tools/state-same.sh").write_text(verdict)
    for name, route in (("state-same", "title 30/60"), ("state-same-menu", "menu 1250/1550")):
        script = [Path(f"tests/rom/checks/{name}.sh").resolve()]
        extra = ", title 700/760 SAME, sword 4000/4600 SAME" if name == "state-same" else ""
        check(script, 0, f"state-same: {route} SAME{extra}\n")
        for fault in ("exit", "short", "empty"):
            check(script, 1, f"{route} (exit", fault)

print("STATE-SAME CHECK: PASS")
