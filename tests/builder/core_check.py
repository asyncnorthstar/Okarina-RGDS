#!/usr/bin/env python3
"""The builder core as the window uses it: each refusal's kind, the build's progress, a cancel.

usage: core_check.py <builder dir> <fixtures dir> <romtool> <work dir>
Prints one ok:/FAIL: line per check and CORE CHECK: PASS|FAIL. The fixtures are
tests/builder/make_fixtures.py's (synthetic, no ROM data).
"""
import os
import sys
import tempfile
from pathlib import Path
from typing import Callable

sys.path.insert(0, sys.argv[1])
from oot3d_builder import apk, build, keys, rom  # noqa: E402
from oot3d_builder.settings import Settings  # noqa: E402

B, ROMTOOL, WORK = Path(sys.argv[2]), Path(sys.argv[3]), Path(sys.argv[4])
WORK.mkdir(parents=True, exist_ok=True)
fails = 0


def ok(cond: bool, label: str, detail: str = "") -> None:
    global fails
    if cond:
        print(f"ok:   {label}")
    else:
        fails += 1
        print(f"FAIL: {label}{': ' + detail if detail else ''}")


# Each refusal names its kind: the window words each one for the player.
cut = WORK / "cut.cci"
cut.write_bytes((B / "aqee.cci").read_bytes()[:0x1000])
for name, path, want in (("an encrypted ROM", B / "encrypted.cci", "encrypted"),
                         ("another title", B / "foreign.cci", "foreign"),
                         ("another build", B / "otherbuild.cci", "revision"),
                         ("a ROM verif refuses", B / "badmerkle.cci", "verif"),
                         ("a file that is no card image", B / "template.apk", "not_card"),
                         ("a file cut short", cut, "cut_short")):
    try:
        rom.verify(path, ROMTOOL)
        ok(False, f"{name} is refused", "verify passed")
    except rom.RomError as e:
        ok(e.kind == want, f"{name} is refused as {want}", f"kind {e.kind}: {e}")
try:
    rom.verify(B / "aqee.cci", WORK / "no-romtool")
    ok(False, "a missing romtool is refused")
except rom.RomError as e:
    ok(e.kind == "tool", "a missing romtool is the tool's fault, not the ROM's", e.kind)


def refuse_key_output(out: Path, directory: Path, label: str,
                      progress: Callable[[float], None] | None = None) -> None:
    try:
        build.build(B / "aqee.cci", out, B / "template.apk", ROMTOOL, Settings(),
                    directory, log=lambda _: None, progress=progress)
        ok(False, label, "build passed")
    except apk.ApkError as e:
        ok("would overwrite the signing key" in str(e), label, str(e))


with tempfile.TemporaryDirectory(dir=WORK) as tmp:
    directory = Path(tmp)
    key = directory / keys.KEY_FILE
    refuse_key_output(key, directory, "the first build refuses the future key path")
    ok(not any(directory.iterdir()), "the refusal leaves the key directory empty")

with tempfile.TemporaryDirectory(dir=WORK) as tmp:
    directory = Path(tmp)
    key = directory / keys.KEY_FILE
    alias = directory / "alias.apk"
    alias.symlink_to(keys.KEY_FILE)
    refuse_key_output(alias, directory, "a dangling link to the future key is refused")
    ok(alias.is_symlink() and not key.exists(), "the link remains and no key was made")

# Progress: from 0 to 1, never backwards.
seen: list[float] = []
r = build.build(B / "aqee.cci", WORK / "p.apk", B / "template.apk", ROMTOOL, Settings(),
                WORK / "keys", log=lambda _: None, progress=seen.append)
ok(bool(seen) and seen[0] == 0.0 and seen[-1] == 1.0, "progress starts at 0 and ends at 1",
   f"{seen[:1]}..{seen[-1:]}")
ok(all(a <= b for a, b in zip(seen, seen[1:])), "progress never goes backwards")
ok(len(seen) > 5, f"progress moves while copying and signing ({len(seen)} reports)")

with tempfile.TemporaryDirectory(dir=WORK) as tmp:
    original = r.key_file.read_bytes()
    link = Path(tmp) / "link.apk"
    link.hardlink_to(r.key_file)
    refuse_key_output(r.key_file, r.key_file.parent, "an existing key is refused as output")
    refuse_key_output(link, r.key_file.parent, "a hard link to the key is refused")
    late = Path(tmp) / "late.apk"

    def link_at_end(fraction: float) -> None:
        if fraction == 1.0 and not late.exists():
            late.hardlink_to(r.key_file)

    refuse_key_output(late, r.key_file.parent, "a key alias created during signing is refused",
                      link_at_end)
    ok(r.key_file.read_bytes() == original and link.samefile(r.key_file)
       and late.samefile(r.key_file) and not list(Path(tmp).glob(".*.tmp")),
       "the key and its aliases survive and no temporary APK remains")

# Replace the selected path or edit the same inode while keeping its size and mtime.
for at in (build.P_CHECKED, build.P_EXTRACTED, build.P_ASSEMBLED, 1.0):
    for replace in (True, False):
        selected = WORK / "selected.cci"
        selected.write_bytes((B / "aqee.cci").read_bytes())
        stamp = selected.stat()
        out = WORK / "existing.apk"
        out.write_bytes(b"earlier APK")
        changed = False

        def change(x: float) -> None:
            global changed
            if changed or x < at:
                return
            changed = True
            target = WORK / "replacement.cci" if replace else selected
            target.write_bytes((B / "badmerkle.cci").read_bytes())
            os.utime(target, ns=(stamp.st_atime_ns, stamp.st_mtime_ns))
            if replace:
                target.replace(selected)

        label = f"{'replacement' if replace else 'in-place edit'} at {at} keeps the earlier APK"
        try:
            build.build(selected, out, B / "template.apk", ROMTOOL, Settings(), WORK / "keys",
                        log=lambda _: None, progress=change)
            ok(False, label, "build passed")
        except rom.RomError as e:
            ok(changed and e.kind == "verif" and "changed" in str(e)
               and out.read_bytes() == b"earlier APK" and not list(WORK.glob(".existing.apk.*")),
               label, str(e))

# A cancel (the callback raises) at any point, the last one included: the older file at the
# output is kept and no temporary file is left.
for at in (0.0, 0.5, 0.95, 1.0):
    out = WORK / "keep.apk"
    out.write_text("older file")

    def stop(x: float, at: float = at) -> None:
        if x >= at:
            raise build.Cancelled()
    try:
        build.build(B / "aqee.cci", out, B / "template.apk", ROMTOOL, Settings(), WORK / "keys",
                    log=lambda _: None, progress=stop)
        ok(False, f"a cancel at {at} stops the build")
    except build.Cancelled:
        left = list(WORK.glob(".keep.apk.*"))
        ok(out.read_text() == "older file" and not left,
           f"a cancel at {at:.2f} keeps the older file and leaves no temporary file", f"{left}")

print("CORE CHECK: PASS" if fails == 0 else "CORE CHECK: FAIL")
sys.exit(1 if fails else 0)
