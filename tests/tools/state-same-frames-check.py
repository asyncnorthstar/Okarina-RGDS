"""Check the real ROM test's routes and verdicts with a synthetic state-same.sh."""

import os
from pathlib import Path
import subprocess
import tempfile


check = Path("tests/rom/checks/state-same-frames.sh")
stub = """set -eu
mkdir "$WORK"
echo "$*" >>"$OUT/calls"
count=$(($3 - $2 + 1))
records=
if [ "$4" = capture ]; then records=", $count frame records equal"; fi
rc=0
case "$FAULT:$1:$4" in
  exit:sword:capture) rc=7 ;;
  short:title:boundary) count=$((count - 1)) ;;
  missing:title:capture) records= ;;
esac
echo "STATE: SAME $1 $4 saved at $2, loaded to $3: $3 GX fingerprints, 0 lines, the states at $3 equal (2 records), 8 bytes of sound$records, $count pictures from frame $2 equal"
exit "$rc"
"""

with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    (root / "tools").mkdir()
    (root / "tools/state-same.sh").write_text(stub)
    (root / check).parent.mkdir(parents=True)
    (root / check).write_bytes(check.read_bytes())
    (root / "tests/rom/lib.sh").write_bytes(Path("tests/rom/lib.sh").read_bytes())

    def run(region, fault=""):
        out = root / (fault or region)
        out.mkdir()
        (out / "calls").touch()
        env = dict(PATH=os.defpath, REGION=region, FAULT=fault, OUT=str(out),
                   ROM="synthetic", GUEST="build/guest/guest")
        if region == "jpn":
            env["AREA_SERIAL"] = "1"
        return subprocess.run(["sh", check], cwd=root, env=env, text=True, timeout=10,
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT)

    for region in ("usa", "eur", "jpn"):
        result = run(region)
        routes = [("title", 30, 60)]
        if region == "usa":
            routes.append(("sword", 4000, 4600))
        cases = [(r, n, m, mode) for r, n, m in routes for mode in ("capture", "boundary")]
        calls = (root / region / "calls").read_text().splitlines()
        expected = [f"{r} {n} {m} {mode}" for r, n, m, mode in cases]
        verdict = ", ".join(f"{r} {n}/{m} {mode} SAME" for r, n, m, mode in cases)
        if (result.returncode or sorted(calls) != sorted(expected)
                or not result.stdout.endswith(f"state-same-frames: {verdict}\n")):
            raise SystemExit(f"{region}: unexpected runs {calls} or verdict\n{result.stdout}")

    for fault, details in [("exit", "sword 4000/4600 capture (exit 7)"),
                           ("short", "title 30/60 boundary"),
                           ("missing", "title 30/60 capture")]:
        result = run("usa", fault)
        if result.returncode != 1 or details not in result.stdout:
            raise SystemExit(f"{fault}: expected a named failure, got {result.returncode}\n{result.stdout}")

print("STATE-SAME-FRAMES CHECK: PASS")
