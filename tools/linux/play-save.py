"""Save transaction for play.sh. The same file runs on the host and BananaOS."""
import fcntl
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys


def digest(path):
    with path.open("rb") as stream:
        result = hashlib.sha256()
        for block in iter(lambda: stream.read(65536), b""):
            result.update(block)
        return result.hexdigest()


def inventory(root):
    entries = {}
    for path in root.iterdir():
        if path.is_symlink():
            raise ValueError(f"unexpected link {path}")
        if path.is_dir():
            entries[path.name] = inventory(path)
        elif path.is_file():
            entries[path.name] = digest(path)
        else:
            raise ValueError(f"unexpected save entry {path}")
    return entries


def fingerprint(entries):
    return hashlib.sha256(json.dumps(entries, sort_keys=True).encode()).hexdigest()


def verify(actual, expected, what):
    if actual != expected:
        raise ValueError(f"{what} differs from its source")


def managed(name):
    return name == "system.dat" or re.fullmatch(r"save0[0-9]\.bin", name)


def pack(source, archive):
    files = {p.name: digest(p) for p in source.iterdir() if managed(p.name)
             and p.is_file() and not p.is_symlink()}
    if not files.keys() - {"system.dat"}:
        raise ValueError(f"no save0N.bin in {source}")
    subprocess.run(["tar", "-cf", archive, "-C", source, *files], check=True)
    print(digest(archive), fingerprint(files))


def sync():
    subprocess.run(["sync"], check=True)


def backup(live, work):
    if (live / "savedata.undo").exists():
        raise ValueError("pending save recovery, start and close the game first")
    (live / "savedata").mkdir(exist_ok=True)
    (work / "target").write_text(str(live))
    copy = work / "backup"
    subprocess.run(["cp", "-r", live, copy], check=True)
    sync()
    original = inventory(live)
    verify(inventory(copy), original, "device backup")
    archive = work / "backup.tar"
    subprocess.run(["tar", "-cf", archive, "-C", copy, "."], check=True)
    print(digest(archive), fingerprint(original))


def install(live, work, kept, expected, mode, archive_hash=None, files_hash=None):
    copy = work / "backup"
    verify(fingerprint(inventory(copy)), expected, "device backup")
    if kept.exists():
        raise ValueError(f"backup already exists at {kept}")
    copy.rename(kept)
    sync()

    current = live / "savedata"
    # The guest discards this uncommitted directory on restart after a kill.
    stage = live / "savedata.undo.tmp"
    source = None
    incoming = {}
    if mode == "replace":
        archive = work / "in.tar"
        verify(digest(archive), archive_hash, "upload")
        source = work / "in"
        source.mkdir()
        subprocess.run(["tar", "-xf", archive, "-C", source], check=True)
        incoming = inventory(source)
        verify(fingerprint(incoming), files_hash, "replacement")
    elif mode != "empty":
        source = kept.parent / mode / "savedata"
        incoming = inventory(source)

    # Keep unrelated files. Only the staged directory receives the new slots.
    wanted = {k: v for k, v in inventory(current).items() if not managed(k)}
    wanted.update(incoming)
    stage.mkdir()
    try:
        for name in wanted:
            src = source if name in incoming else current
            subprocess.run(["cp", src / name, stage / name], check=True)
        sync()
        verify(inventory(stage), wanted, "staged save")
        # Exclude our own staging directory when checking for intervening writes.
        now = inventory(live)
        del now[stage.name]
        verify(fingerprint(now), expected, "live save")
        switch(current, stage, work / "old")
    finally:
        if stage.exists():
            shutil.rmtree(stage)


def switch(current, stage, old):
    undo = current.with_name("savedata.undo")
    if undo.exists() or subprocess.run(["pgrep", "-f", "okarina-linux --files"]).returncode != 1:
        raise ValueError("game running or recovery pending")

    # ipc_fs.cpp restores savedata.undo at startup even if savedata is absent.
    # Keep it until both renames have reached the card.
    current.rename(undo)
    try:
        sync()
        stage.rename(current)
        sync()
        undo.rename(old)
        sync()
    except BaseException:
        if old.exists():
            old.rename(undo)
        if current.exists():
            current.rename(stage)
        undo.rename(current)
        sync()
        raise
    shutil.rmtree(old)


def main(action, *args):
    if action == "pack":
        pack(*map(Path, args))
    elif action == "verify":
        archive, folder, archive_hash, expected = args
        verify(digest(Path(archive)), archive_hash, "download")
        subprocess.run(["tar", "-xf", archive, "-C", folder], check=True)
        verify(fingerprint(inventory(Path(folder))), expected, "host backup")
    elif action in ("backup", "install"):
        # Match fs_save_lock in ipc_fs.cpp. The guest can start after pgrep.
        live, work = map(Path, args[:2])
        if action == "backup":
            live.mkdir(exist_ok=True)
        else:
            verify(str(live), (work / "target").read_text(), "save path")
        fd = os.open(live, os.O_RDONLY | os.O_DIRECTORY)
        try:
            fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
            if action == "backup":
                backup(live, work)
            else:
                install(live, work, Path(args[2]), *args[3:])
        finally:
            os.close(fd)
    else:
        raise ValueError(f"unknown save operation {action}")


try:
    main(*sys.argv[1:])
except (OSError, ValueError, subprocess.CalledProcessError) as error:
    sys.exit(f"play: {error}")
