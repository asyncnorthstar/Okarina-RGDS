"""Fingerprint the configured host GLSL compiler once per local preflight."""

import hashlib
import os
from pathlib import Path
import re
import subprocess
import sys


def fingerprint(build):
    cache = (build / "CMakeCache.txt").read_text()
    match = re.search(r"^GLSLANG_VALIDATOR:[^=]+=(.+)$", cache, re.M)
    if not match or not os.access(match[1], os.X_OK):
        raise ValueError("no executable GLSL compiler in the CMake cache")
    compiler = Path(match[1])
    # Some distributions update the SPIR-V libraries separately from glslang.
    # Ignore the varying load addresses and the virtual linux-vdso mapping.
    libs = subprocess.run(["ldd", str(compiler)], env=dict(os.environ, LC_ALL="C"),
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=10)
    if libs.returncode or "not found" in libs.stdout:
        raise ValueError(f"cannot identify libraries of {compiler}")
    paths = re.findall(r"^\s*(?:\S+ => )?(/.+?) \(0x[0-9a-f]+\)", libs.stdout, re.M)
    digest = hashlib.sha256()
    for path in [compiler, *map(Path, paths)]:
        with path.open("rb") as f:
            part = hashlib.sha256()
            while chunk := f.read(1024 * 1024):
                part.update(chunk)
            digest.update(part.digest())
    return digest.hexdigest()


if __name__ == "__main__":
    try:
        print(fingerprint(Path(sys.argv[1])))
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        sys.exit(f"preflight: {error}")
