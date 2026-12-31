"""Stop preflight at configure and check what the compiler would inherit."""

import os
from pathlib import Path
import subprocess
import tempfile

allowed = sorted(os.sched_getaffinity(0))
nice = os.nice(0)
with tempfile.TemporaryDirectory() as tmp:
    # Reach the CMake stub even on hosts that cannot start a sanitizer.
    compiler = Path(tmp, "c++")
    compiler.write_text("""#!/bin/sh
while [ "$1" != -o ]; do shift; done
ln -s /bin/true "$2"
""")
    compiler.chmod(0o755)
    cmake = Path(tmp, "cmake")
    cmake.write_text("""#!/usr/bin/env python3
import os
print('probe', sorted(os.sched_getaffinity(0)), os.nice(0), os.getenv('PREFLIGHT_AREAS'),
      os.getenv('APP_JOBS'), os.getenv('GUEST_JOBS'))
raise SystemExit(1)
""")
    cmake.chmod(0o755)
    env = dict(os.environ, PATH=tmp + os.pathsep + os.environ["PATH"], BUILD=tmp)
    for key in ("PREFLIGHT_AREAS", "APP_JOBS", "GUEST_JOBS"):
        env.pop(key, None)
    for value, ci, cap in [("", "", 4), ("1", "", 1), ("0", "", 0), ("1", "true", 0), ("-1", "", -1)]:
        args = ["sh", "tools/preflight.sh"]
        if value == "1":
            args.append("--fast")
        run = subprocess.run(args, env=dict(env, PREFLIGHT_CPUS=value, CI=ci),
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        if cap < 0:
            assert run.returncode == 2 and "FAIL: PREFLIGHT_CPUS" in run.stdout, run.stdout
            continue
        cpus = allowed[:cap] if cap else allowed
        priority = max(nice, 10) if cap else nice
        areas = max(1, len(cpus) // 2) if cap else None
        app = min(4, len(cpus)) if cap else None
        guest = len(cpus) // areas if cap else None
        assert run.returncode == 1, run.stdout
        assert f"probe {cpus} {priority} {areas} {app} {guest}" in run.stdout, run.stdout
