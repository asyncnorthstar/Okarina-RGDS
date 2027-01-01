"""Exercise the real preflight driver with disposable gates and no Git or SDK."""

import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


errors = []
with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    env = dict(HOME=tmp, PATH=str(root / "bin") + os.pathsep + os.defpath,
               CI="1", PREFLIGHT_CPUS="0", OKARINA_JOBS="1")

    def stub(name, body="exit 0"):
        path = root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text("#!/bin/sh\n" + body + "\n")
        path.chmod(0o755)

    def check(name, code, *args, message=None, **changes):
        run = subprocess.run(["sh", "tools/preflight.sh", *args], cwd=root,
                             env=dict(env, **changes), timeout=15, text=True,
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        last = run.stdout.rstrip().split("\n")[-1]
        if (run.returncode != code or last.startswith("PREFLIGHT: PASS") != (code == 0)
                or (code == 1 and last != "PREFLIGHT: FAIL")):
            errors.append(f"{name}: expected exit {code}, got {run.returncode}\n{run.stdout}")
        if message and message not in run.stdout:
            errors.append(f"{name}: missing {message!r}\n{run.stdout}")
        return last

    stub("bin/cmake", "touch build-started")
    stub("bin/git", 'exit "${GIT_EXIT:-0}"')
    stub("tools/test-areas.sh", 'echo "${AREAS-docs}"\nexit "${SELECT_EXIT:-0}"')
    stub("tools/guard-repo.sh", 'if [ "$1" = --history ]; then echo "HISTORY GUARD: ok"; '
                               'else echo "${GUARD-GUARD: ok}"; fi')
    stub("tests/pica/sanitizer-probe.sh", 'echo "${PROBE-ok:   PICA sanitizer runtime}"\nexit "${PROBE_EXIT:-0}"')
    stub("tests/run.sh", '[ "${PREFLIGHT_SHADER_CACHE:-}" = "${EXPECTED_CACHE:-}" ] || exit 8\n'
                         '[ "${PREFLIGHT_GLSLANG_ID:+yes}" = "${EXPECTED_CACHE:+yes}" ] || exit 8\n'
                         'echo "${VERDICT-ROMTOOL TESTS: PASS}"\nexit "${TEST_EXIT:-0}"')
    stub("tests/rom/run.sh", 'echo "skip  ROM stage: no ROM"\necho "ROM STAGE: SKIPPED"')
    for script in ("tools/preflight.sh", "tools/preflight-shaders.py", "tools/jobs.sh"):
        shutil.copyfile(script, root / script)

    check("silent build with no executables", 1)
    for program in ("romtool", "pica-replay", "pica-live"):
        stub("build/" + program)
    marker = root / ".rc"
    marker.write_text("keep")
    last = check("missing SDK and ROM", 0)
    if not all(s in last for s in ("PREFLIGHT: PASS (skipped:", "app APK build", "ROM stage")):
        errors.append(f"missing named skips in {last}")
    if not marker.exists() or marker.read_text() != "keep":
        errors.append("preflight changed the checkout's .rc without an APK build")

    started = root / "build-started"
    started.unlink()
    check("full stops on sanitizer failure", 1, PROBE_EXIT="1")
    check("fast stops on sanitizer failure", 1, "--fast", AREAS="pica docs", PROBE_EXIT="1")
    check("missing sanitizer verdict", 1, PROBE="")
    if started.exists():
        errors.append("preflight started the build before checking the sanitizer runtime")
    check("docs need no sanitizer or cache", 0, "--fast", CI="", PROBE_EXIT="1", PREFLIGHT_SHADER_CACHE="/inherited")
    check("optional sanitizer unavailable", 0, PROBE="skip  pica sanitizer run: not installed")
    check("local cache disabled", 0, CI="", PREFLIGHT_SHADER_CACHE="0")
    cache = root / "build/preflight-shaders"
    check("unknown compiler", 0, CI="", message="continuing without a shader cache")
    # Change an independent shared library, then the compiler in place.
    stub("bin/compiler")
    stub("bin/ldd", 'echo "  libtest.so => $HOME/library file (0xabcd)"')
    for folder in ("build", "other build"):
        (root / folder).mkdir(exist_ok=True)
        (root / folder / "CMakeCache.txt").write_text(f"GLSLANG_VALIDATOR:FILEPATH={root}/bin/compiler\n")

    def compiler_id():
        return subprocess.check_output([sys.executable, "tools/preflight-shaders.py", "build"],
                                       cwd=root, env=env, text=True).strip()

    (root / "library file").write_text("first")
    first = compiler_id()
    (root / "library file").write_text("second")
    second = compiler_id()
    stub("bin/compiler", "exit 1")
    if len({first, second, compiler_id()}) != 3:
        errors.append("shader cache missed a compiler or library update")
    if cache.exists():
        errors.append("CI, docs or a disabled cache created the local shader directory")
    cache.touch()
    check("unavailable cache", 0, CI="", message="continuing without a shader cache")
    cache.unlink()
    check("local shader cache", 0, CI="", EXPECTED_CACHE=str(cache))
    if not cache.is_dir():
        errors.append("missing local shader directory")
    for program in ("romtool", "pica-replay", "pica-live"):
        stub("other build/" + program)
    check("fast PICA shader cache", 0, "--fast", CI="", AREAS="docs pica", BUILD="other build",
          EXPECTED_CACHE=str(root / "other build/preflight-shaders"))

    check("empty index diff", 0, "--fast")
    check("extra argument", 2, "--fast", "extra")
    check("invalid build parallelism", 2, "--fast", OKARINA_JOBS="bad")
    check("failed git diff", 2, "--fast", GIT_EXIT="1")
    check("missing path list", 2, "--fast", FAST_PATHS="missing")
    check("failed area selection", 2, "--fast", SELECT_EXIT="1")
    check("empty area selection", 2, "--fast", AREAS="")
    check("missing verdict", 1, "--fast", VERDICT="")
    check("misleading verdict", 1, "--fast", VERDICT="ROMTOOL TESTS: PASS\nfailed later")
    check("wrong guard", 1, "--fast", GUARD="HISTORY GUARD: ok")
    check("nonzero despite PASS", 1, "--fast", TEST_EXIT="3")

    sdk = "Tools/android-sdk/"
    compiler = sdk + "ndk/27.2.12479018/toolchains/llvm/prebuilt/linux-x86_64/bin/"
    stub(compiler + "aarch64-linux-android34-clang++")
    stub(compiler + "armv7a-linux-androideabi34-clang++")
    stub(sdk + "build-tools/35.0.0/aapt2")
    stub(sdk + "platforms/android-34/android.jar")
    stub("build/guest/guest")
    stub("app/build.sh", 'mkdir -p "$1" && cd "$1" || exit 1\n'
                         'printf %s "${APK_DATA-stub}" >oot3d.apk\n'
                         'echo "APP BUILD: PASS $PWD/oot3d.apk"\nexit "${APK_EXIT:-0}"')
    stub("tests/rom/run.sh", 'echo "ROM STAGE: ${RESULT:-PASS}"')
    if check("full stage", 0) != "PREFLIGHT: PASS" or not (root / "build/app/oot3d.apk").exists():
        errors.append("expected full coverage including the APK")
    last = check("skip: in fixture output", 0,
                 VERDICT="skip: cross-build: missing sysroot\nROMTOOL TESTS: PASS")
    if "skipped: cross-build" not in last:
        errors.append(f"missing cross-build skip in {last}")
    check("failed APK despite PASS", 1, APK_EXIT="4")
    check("empty APK despite PASS", 1, APK_DATA="")
    check("failed ROM verdict with exit zero", 1, RESULT="FAIL")
    check("ROM skipped without a reason", 1, RESULT="SKIPPED")

    # Run the real ROM stage on a synthetic European header and a stub guest.
    for script in ("tests/rom/run.sh", "tools/rom-range.sh"):
        shutil.copyfile(script, root / script)
    if "ROM stage" not in check("no local ROM", 0):
        errors.append("missing ROM must remain a named skip")
    (root / "eur.img").write_bytes(bytes(0x150) + b"CTR-P-AQEP")
    env["ROM"] = "eur.img:0:1"
    stub("build/import/code.elf")
    stub("tools/run-guest.sh", 'echo "guest: END after 60 frames"\nexit "${GUEST_EXIT:-4}"')
    check("missing suite", 1)
    stub("tests/rom/checks/us.sh", "# expect: ok\n# us-only: USA input\nexit 1")
    last = check("all checks region-specific", 0)
    if "ROM stage" not in last or "ROM check us" not in last:
        errors.append(f"missing skipped coverage in {last}")
    check("earlier guest failure despite all checks skipped", 1, GUEST_EXIT="1")
    stub("tests/rom/checks/local.sh", "# expect: ok\necho ok")
    last = check("one applicable check", 0)
    if "ROM stage" in last or "ROM check us" not in last:
        errors.append(f"wrong mixed coverage in {last}")
    stub("tests/rom/checks/local.sh", "# expect: ok\necho 'skip unavailable'\nexit 1")
    check("nonzero exit despite skip text", 1)

    # Optional reference checks must stay out of the default run, even when
    # their data is present. Record which scripts the real ROM stage starts.
    (root / "usa.img").write_bytes(bytes(0x150) + b"CTR-P-AQEE")
    env["ROM"] = "usa.img:0:1"
    stub("tests/rom/checks/us.sh", '# expect: ok\n[ -z "${SAVE:-}" ] && echo ok')
    stub("tests/rom/checks/local.sh", "# expect: ok\necho ok")
    stub("tools/golden-check.sh", 'if [ "$1" = --device ]; then echo device; else echo host; fi >>ran\n'
                                  'echo "golden: PASS stub"')
    stub("tests/rom/checks/route-compare-title.sh", "# expect: ok\necho title >>ran\necho ok")
    stub("tests/rom/checks/state-same-menu.sh", '# expect: ok\necho "menu:$SAVE" >>ran\necho ok')

    def references(expected, **settings):
        ran = root / "ran"
        ran.write_text("")
        last = check(f"reference checks {settings}", 0, **settings)
        actual = ran.read_text().splitlines()
        if actual != expected or last != "PREFLIGHT: PASS":
            errors.append(f"{settings}: expected {expected}, got {actual} and {last}")

    references([])
    references(["host"], HOST_SET="host")
    references(["device"], DEVICE_FRAMES="device")
    references(["title"], REF="title")
    references(["menu:my save"], SAVE="my save")
    references(["host", "device", "title", "menu:"], PREFLIGHT_REFERENCES="1", DEVICE_FRAMES="device")
    if "device goldens" not in check("missing device frames", 0, PREFLIGHT_REFERENCES="1"):
        errors.append("missing reference data must be reported when requested")
    stub("tools/golden-check.sh", "exit 1")
    check("failed optional comparison", 1, HOST_SET="host")

if errors:
    raise SystemExit("\n".join(errors))
print("PREFLIGHT CHECK: PASS")
