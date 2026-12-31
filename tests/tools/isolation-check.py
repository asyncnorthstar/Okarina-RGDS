"""Overlap two copies of each driver in a disposable checkout."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time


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

    # Full starts both long areas first. Output and serial execution stay in the
    # documented order. Each long area must see the other before it can finish.
    areas = "romtool pica docs app builder builder-apk guest guest64 boundary tools site".split()
    jobs = root / "area-stubs"
    for area in areas:
        script = jobs / area / "run.sh"
        script.parent.mkdir(parents=True)
        script.write_text(f'echo {area} >>starts\n' + """
if [ -z "${AREA_SERIAL:-}" ]; then
  for i in $(seq 100); do [ "$(wc -l < starts)" -ge 2 ] && break; sleep 0.02; done
fi
""" + f'echo "AREA {area}: PASS"\n')
    for serial in ("", "1"):
        (root / "starts").write_text("")
        env = dict(os.environ, AREA_ROOT=str(jobs), AREA_SERIAL=serial, PREFLIGHT_AREAS="2")
        env.pop("AREA_LIST", None)
        run = subprocess.run(["sh", "tests/run.sh"], cwd=root, env=env, timeout=10,
                             capture_output=True, text=True, check=True)
        starts = (root / "starts").read_text().splitlines()
        reported = [line.split()[1][:-1] for line in run.stdout.splitlines() if line.startswith("AREA ")]
        if reported != areas or (starts != areas if serial else set(starts[:2]) != {"app", "guest"}):
            raise SystemExit(f"unexpected schedule: {serial=} {starts=} {reported=}")

    # The long check may overlap the serial queue only after the two lever runs.
    scripts = root / "jobs with spaces"
    scripts.mkdir()
    (root / "nproc").write_text('#!/bin/sh\necho "$CPUS"\n')
    (root / "nproc").chmod(0o755)
    (scripts / "panel-lever.sh").write_text("# expect: panel\ntouch panel\necho panel\n")
    (scripts / "record-replay.sh").write_text("""# expect: replay
if [ "$PARALLEL" = yes ]; then
  for i in $(seq 100); do [ -e started ] && break; sleep 0.02; done
  [ -e started ] || exit 3
else
  [ ! -e started ] || exit 4
fi
touch replay
echo replay
""")
    (scripts / "state-same-frames.sh").write_text("""# expect: frames
[ -e panel ] || exit 5
echo once >>started
if [ "$PARALLEL" = yes ]; then
  for i in $(seq 100); do [ -e replay ] && break; sleep 0.02; done
fi
[ -e replay ] || exit 6
case "$FAULT" in
  skip) echo 'skip missing input' ;;
  exit) echo frames; exit 7 ;;
  killed) kill -TERM $$ ;;
  empty) ;;
  *) echo frames ;;
esac
""")
    for cpus, serial, fault in [(4, "", f) for f in ("", "skip", "exit", "killed", "empty")] + [
            (4, "1", ""), (2, "", "")]:
        for marker in ("panel", "started", "replay"):
            (root / marker).unlink(missing_ok=True)
        env = dict(PATH=f"{root}:{os.defpath}", ROM="missing", ROM_CHECKS=str(scripts),
                   AREA_SERIAL=serial, CPUS=str(cpus), FAULT=fault,
                   PARALLEL="yes" if cpus >= 4 and not serial else "no")
        result = subprocess.run(["sh", "tests/rom/run.sh", "--checks-only"], cwd=root,
                                env=env, text=True, capture_output=True, timeout=10)
        failed = fault in ("exit", "killed", "empty")
        verdict = "FAIL" if failed else "PASS"
        if (result.returncode != int(failed) or not result.stdout.endswith(f"ROM STAGE: {verdict}\n")
                or (root / "started").read_text() != "once\n"
                or "ok:   ROM check record-replay: replay" not in result.stdout
                or (failed and "FAIL: ROM check state-same-frames" not in result.stdout)
                or (fault == "skip" and "3 executed, 1 skipped" not in result.stdout)):
            raise SystemExit(f"ROM schedule {cpus=} {serial=} {fault=}: {result}")

    # timeout gives the live renderer its own process group. Interrupting
    # the driver must also stop that group before the stage is discarded.
    (scripts / "record-replay.sh").unlink()
    (scripts / "state-same-frames.sh").write_text("""# expect: frames
timeout 6 sh -c '
  trap "touch stopped; exit 0" TERM
  touch rendering
  while :; do sleep 0.1; done
'
echo frames
""")
    env.update(CPUS="4", AREA_SERIAL="", ROM_STAGE_DIR="cancel-stage")
    with subprocess.Popen(["sh", "tests/rom/run.sh", "--checks-only"], cwd=root, env=env,
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True) as stage:
        for _ in range(150):
            if (root / "rendering").is_file():
                break
            time.sleep(0.02)
        stage.terminate()
        output = stage.communicate(timeout=10)[0]
        if (stage.returncode != 130 or any((root / "cancel-stage").iterdir())
                or "ROM STAGE: PASS" in output):
            raise SystemExit(f"interrupted ROM stage: {stage.returncode} {output}")
        for _ in range(100):
            if (root / "stopped").is_file():
                break
            time.sleep(0.02)
        else:
            raise SystemExit("interrupted ROM stage left its renderer running")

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

    # Share only the finished build. Each consumer owns its writable files.
    guest = root / "tests/guest"
    guest.mkdir()
    (root / "tests/guest64").mkdir()
    (guest / "build.sh").write_text("""
set -eu
mkdir -p "$1"
echo build >>count
echo original >"$1/test.elf"
if [ -n "${PARTIAL:-}" ]; then exit 7; fi
touch "$1/romfs.bin" "$1/romfs-tree.bin" "$1/romfs-tree.range"
""")
    for area in ("guest", "guest64"):
        (root / f"tests/{area}/run.sh").write_text("""
. tests/lib.sh
guest_fixtures "$FIX/elf"
test -e "$FIX/elf/romfs.bin" && test -e "$FIX/elf/romfs-tree.bin" && test -e "$FIX/elf/romfs-tree.range" || exit 1
test "$(cat "$FIX/elf/test.elf")" = original
echo changed >"$FIX/elf/test.elf"
test "$(cat "$GUEST_FIXTURE_ROOT/programs/test.elf")" = original
area_done "$(basename "$(dirname "$0")")"
""")
    # Two parallel consumers, then the opposite order in a new serial run.
    # A failed build never publishes its partial output for the next area.
    for workers, areas, partial, builds in ((2, "guest guest64", "", 1),
                                            (1, "guest64 guest", "", 2),
                                            (1, "guest guest64", "yes", 4)):
        env = dict(os.environ, PREFLIGHT_AREAS=str(workers), PARTIAL=partial, BUILD="build")
        env.pop("AREA_SERIAL", None)
        result = subprocess.run(["sh", "tests/run.sh", *areas.split()], cwd=root, env=env, timeout=10,
                                capture_output=True, text=True)
        if (result.returncode != int(bool(partial)) or (root / "count").read_text().count("build") != builds
                or (partial and "AREA guest" in result.stdout)):
            raise SystemExit(f"shared guest programs: {result}")

    # A later success in the same chain cannot hide a failure after PASS or an empty log.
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
