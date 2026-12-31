"""Exercise the sanitizer startup check without building the PICA suite."""

import os
from pathlib import Path
import shutil
import subprocess
import tempfile


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    for path in ("tests/pica/sanitizer-probe.sh", "tests/pica/run.sh", "tests/pica/jobs.sh",
                 "tests/run.sh", "tests/lib.sh"):
        (root / path).parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(path, root / path)
    (root / "build").mkdir()
    (root / "build/romtool").touch(mode=0o755)
    compiler = root / "c++"
    compiler.write_text("""#!/bin/sh
case "$MODE:$1" in
  broken:*|missing:-fsanitize=address,undefined) exit 1 ;;
esac
while [ "$1" != -o ]; do shift; done
printf '%s\\n' '#!/bin/sh' 'if [ "$MODE" = crash ]; then echo "runtime error" >&2; exit 7; fi' >"$2"
chmod +x "$2"
""")
    compiler.chmod(0o755)

    def check(mode, code, verdict, *command):
        run = subprocess.run(["sh", *command], cwd=root, env=dict(PATH=tmp + ":" + os.defpath, MODE=mode),
                             timeout=5, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        assert run.returncode == code and run.stdout.rstrip().endswith(verdict), run
        if mode == "crash":
            assert "runtime error" in run.stdout and "PICA sanitizer runtime probe exited 7" in run.stdout, run
            assert "skip" not in run.stdout, run
        assert not list((root / "build/fixtures").iterdir()), run

    probe = "tests/pica/sanitizer-probe.sh"
    check("ready", 0, "ok:   PICA sanitizer runtime", probe)
    check("missing", 0, "skip  pica sanitizer run: this compiler has no -fsanitize=address,undefined runtime", probe)
    check("broken", 1, "cannot build the PICA sanitizer probe even without sanitizers", probe)
    check("crash", 1, "AREA pica: FAIL", "tests/pica/run.sh")
    check("crash", 1, "ROMTOOL TESTS: FAIL", "tests/run.sh", "pica")
