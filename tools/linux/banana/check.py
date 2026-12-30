"""Embedded in Okarina.sh. Check a verified package and a fresh import against the card."""
import errno
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

action, base, unpacked, names, rom = sys.argv[1:]
root, stage = Path(base), Path(unpacked)
package = names.split()
pending = root / ".okarina-repair"


def owned(name):
    # A recovery directory on a removable card must never select player files.
    path = root / name
    if not (name in package or name == "VERSION" or
            re.fullmatch(r"[a-f0-9]{64}/(code\.elf|rom\.txt)", name)):
        raise ValueError("unexpected repair file")
    if path.parent.is_symlink() or path.is_symlink() or (path.exists() and not path.is_file()):
        raise OSError("not a regular installation file: " + name)
    return path


def recover():
    if pending.is_symlink():
        raise OSError("invalid repair directory")
    for saved in pending.rglob("*"):
        if saved.is_symlink():
            raise OSError("invalid repair backup")
        if saved.is_file():
            saved.replace(owned(str(saved.relative_to(pending))))
    os.sync()
    shutil.rmtree(pending)


def digest(path):
    if not path.is_file():
        return None
    h = hashlib.sha256()
    with path.open("rb") as f:
        while chunk := f.read(65536):
            h.update(chunk)
    return h.digest()


def source_stamp():
    info = os.stat(rom)
    return info.st_dev, info.st_ino, info.st_size, info.st_mtime_ns, info.st_ctime_ns


def check():
    # An update needs the normal Replace version confirmation.
    installed = owned("VERSION")
    if installed.is_file() and installed.stat().st_size <= 4096:
        version = installed.read_bytes()
        if (version != (stage / "VERSION").read_bytes() and
                re.fullmatch(rb"[^\n]+ [0-9a-f]{12}\n", version)):
            return 15
    # The helper and the empty import root both come from this check. There
    # is no route to a cache hit, even on a file system with reliable times.
    before = source_stamp()
    result = subprocess.run([stage / "okarina-import", "prepare", rom, stage],
                            stdout=subprocess.PIPE, stderr=sys.stdout)
    if result.returncode:
        return 14
    line = os.fsdecode(result.stdout.partition(b"\n")[0])
    build = Path(line).name
    if not re.fullmatch(r"[0-9a-f]{64}", build) or line != "dir=" + str(stage / build):
        raise ValueError("invalid import directory")
    game = [build + "/code.elf", build + "/rom.txt"]
    expected = {name: digest(stage / name) for name in package + game + ["VERSION"]}
    if None in expected.values():
        raise OSError("incomplete staging directory")

    def differs(name):
        path = owned(name)
        return (digest(path) != expected[name] or
                (name in ("okarina-linux", "okarina-import") and not os.access(path, os.X_OK)))

    changed = [name for name in expected if differs(name)]
    if source_stamp() != before:
        return 14
    if not changed:
        return 0
    if action != "repair":
        app = any(name not in game for name in changed)
        data = any(name in game for name in changed)
        return 12 if app and data else 10 if app else 11

    # Keep every existing target in place until the backup is complete.
    # An interruption after the first rename is recovered at next start.
    backup = stage / "backup"
    backup.mkdir()
    for name in changed:
        path = owned(name)
        path.parent.mkdir(exist_ok=True)
        if path.exists():
            (backup / name).parent.mkdir(exist_ok=True)
            shutil.copy2(path, backup / name)
    os.sync()
    backup.rename(pending)
    os.sync()
    try:
        for name in changed:
            (stage / name).replace(owned(name))
        os.sync()
        if any(differs(name) for name in expected):
            raise OSError("repair verification failed")
        if source_stamp() != before:
            raise OSError("game changed during repair")
        pending.rename(backup)
    except BaseException:
        recover()
        raise
    return 0


try:
    if action == "recover":
        recover()
    else:
        sys.exit(check())
except (OSError, ValueError) as err:
    print("installation:", err, file=sys.stderr)
    sys.exit(16 if getattr(err, "errno", None) == errno.ENOSPC else 17)
