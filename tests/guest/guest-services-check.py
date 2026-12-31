"""Inject failures into real synthetic service runs in a private test tree."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile


# The guest still runs for every audio case. Change only the restored recording.
runner = """set -eu
case "$FAULT:$*" in
  timeout:*" --state-save-at 2 "*) echo TEST_FAULT timeout; exit 137 ;;
  missing:*" --state-save-at 2 "*) echo TEST_FAULT missing; exit 4 ;;
esac
sh "$REAL_RUNNER" "$@" || exit $?
case "$FAULT:$*" in
  audio:*" --state-load "*|format:*" --state-load "*)
    while [ "$1" != --audio-out ]; do shift; done
    python3 - "$2" "$FAULT" <<'EOF'
from pathlib import Path
import struct, sys
path = Path(sys.argv[1])
data = bytearray(path.read_bytes())
first = path.name.endswith(".1.wav")
if sys.argv[2] == "audio":
    if first:
        data = data[:44] + data[-4:]  # Keep just the last stereo sample.
    else:
        del data[44:44+640]  # A whole block missing, with a matching WAV header.
        struct.pack_into("<I", data, 4, len(data) - 8)
        struct.pack_into("<I", data, 40, len(data) - 44)
elif first:
    data[24] ^= 1  # Wrong sample rate.
else:
    data[-1] ^= 1
path.write_bytes(data)
EOF
    ;;
esac
"""

guest, fixtures, parent = map(Path, sys.argv[1:])
with tempfile.TemporaryDirectory(dir=parent) as tmp:
    tree = Path(tmp)
    (tree / "tools").mkdir()
    (tree / "tools/run-guest.sh").write_text(runner)
    (tree / "tests/guest").mkdir(parents=True)
    for name in ("state_services.sh", "save_dir.sh", "f_apt_notify.c", "f_apt_notify.input", "t_dsp_mix_pcm.c"):
        path = Path("tests/guest") / name
        (tree / path).write_bytes(path.read_bytes())
    env = dict(os.environ, REAL_RUNNER=str(Path("tools/run-guest.sh").resolve()), STATE_DIR="work")
    failures = []
    cases = {
        "f_apt_notify": {"": ("STATE-SERVICES: PASS 7 splits",),
                         "timeout": ("save at frame 2 (exit 137)",),
                         "missing": ("save at frame 2 (exit 4)",)},
        "t_dsp_mix_pcm": {"": ("STATE-SERVICES: PASS 2 splits",),
                          "audio": ("incomplete DSP blocks", "bytes of sound, expected"),
                          "format": ("invalid WAV header", "samples after the load differ")},
    }
    for program, variants in cases.items():
        for fault, messages in variants.items():
            result = subprocess.run(["sh", "tests/guest/state_services.sh", guest.resolve(), fixtures.resolve(), program],
                                    cwd=tree, env=dict(env, FAULT=fault), text=True, timeout=60,
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            if fault:
                ok = result.returncode == 1 and result.stdout.endswith("STATE-SERVICES: FAIL\n")
            else:
                ok = result.returncode == 0 and result.stdout.endswith(messages[0] + "\n")
            if not ok or not all(message in result.stdout for message in messages):
                failures.append(f"{program} {fault or 'control'} exited {result.returncode}\n{result.stdout}")
    if failures:
        raise SystemExit("\n".join(failures))
print("GUEST-SERVICES CHECK: PASS")
