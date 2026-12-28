"""Overlap two copies of each driver in a disposable checkout."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def overlap(script, *args, **settings):
    env = dict(os.environ, BUILD="build", ROM="missing", **settings)
    processes = []
    try:
        for tag, other in (("first", "second"), ("second", "first")):
            processes.append(subprocess.Popen(
                ["timeout", "8", "sh", script, *args], cwd=root, env=dict(env, TAG=tag, OTHER=other),
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True))
        for process in processes:
            output = process.communicate(timeout=10)[0]
            if process.returncode:
                raise SystemExit(f"{script} failed: {output}")
        if (root / "first").read_text() == (root / "second").read_text():
            raise SystemExit(f"{script} reused a working directory")
    finally:
        for process in processes:
            if process.poll() is None:
                process.terminate()
                process.wait()


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    for script in ("tests/lib.sh", "tests/run.sh", "tests/rom/run.sh"):
        (root / script).parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(script, root / script)
    (root / "build").mkdir()
    (root / "build/romtool").touch(mode=0o755)
    # Both writers have opened their logs before either prints its verdict.
    barrier = """
echo "$dir" >"$TAG"
while [ ! -s "$OTHER" ]; do sleep 0.02; done
"""
    (root / "checks").mkdir()
    (root / "checks/same.sh").write_text('# expect: done\ndir=$OUT\n' + barrier + """
if [ "$TAG" = first ]; then
  echo "long diagnostic from the first check"
  echo done
  touch written
else
  while [ ! -e written ]; do sleep 0.02; done
  echo done
  # The first writer must not leave a suffix after our verdict.
  printf 'done\n' | cmp - "$OUT.txt" || exit 1
fi
""")
    overlap("tests/rom/run.sh", "--checks-only", ROM_CHECKS="checks", ROM_STAGE_DIR="stage")
    for marker in ("first", "second"):
        (root / marker).unlink()
    (root / "tests/probe").mkdir()
    (root / "tests/probe/run.sh").write_text("""
. tests/lib.sh
dir=$FIX
mkdir -p "$FIX/par"
echo "$TAG" >"$FIX/par/job"
""" + barrier + """
[ "$(cat "$FIX/par/job")" = "$TAG" ]
area_done probe
""")
    overlap("tests/run.sh", AREA_LIST="probe", AREA_ROOT="tests")

    # A worker killed before it can publish anything must fail the area promptly.
    result = subprocess.run(["sh", "-ec", """
. tests/pica/jobs.sh
J=$1
fail=0
sh -c 'kill -TERM $$' >"$J/interrupted.out" 2>&1 &
pj_track interrupted "$!"
pj_join interrupted
: >"$J/empty.out" &
pj_track empty "$!"
pj_join empty
exit "$fail"
""", "sh", tmp], timeout=5, capture_output=True, text=True)
    if (result.returncode != 1 or "FAIL: tests/pica block interrupted exited" not in result.stdout
            or "FAIL: tests/pica block empty exited without a result" not in result.stdout):
        raise SystemExit(f"interrupted or empty worker: {result}")

    # Exercise the same process-group deadline as the real area with a short limit.
    result = subprocess.run(["sh", "-c", """
. tests/pica/jobs.sh
pj_supervise 1 sh -c 'kill -STOP $$; sleep 60'
"""], timeout=10, capture_output=True, text=True)
    if result.returncode not in (124, 137) or "FAIL: tests/pica workers exceeded" not in result.stdout:
        raise SystemExit(f"stopped worker: {result}")

    # A later success in the same chain cannot hide a failure after PASS or an empty log.
    guest = root / "tests/guest"
    guest.mkdir()
    for name in ("save_kill_syscalls", "save_kill", "save_lock", "save_helper"):
        (guest / f"{name}.sh").write_text("echo 'SAVE: PASS'\n")
    chain = Path("tests/guest/state-chain.sh").resolve()

    def run_chain():
        return subprocess.run(["sh", chain, str(os.getpid()), "syscalls"], cwd=root,
                              env=dict(os.environ, FIX=tmp, BUILD="build"), timeout=5,
                              capture_output=True, text=True)

    result = run_chain()
    if result.returncode:
        raise SystemExit(f"successful chain: {result}")
    (guest / "save_kill.sh").write_text("echo 'SAVE-KILL-SYNTH: PASS'\nexit 7\n")
    (guest / "save_lock.sh").write_text("")
    result = run_chain()
    if (result.returncode != 1 or "save_kill.sh exited 7" not in result.stdout
            or "save_lock.sh produced no output" not in result.stdout):
        raise SystemExit(f"failed chain: {result}")

print("ISOLATION CHECK: PASS")
