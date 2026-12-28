"""Exercise romtool's file exports using only synthetic card images."""
import hashlib
import json
import resource
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

tool, fixtures = map(Path, sys.argv[1:])
good = fixtures / "good.cci"
compressed = fixtures / "compressed.cci"


def run(*args, failure=None, limit=None):
    def limit_output():
        # The small RomFS file fits in stdio's buffer. The error appears at flush.
        resource.setrlimit(resource.RLIMIT_FSIZE, (limit, limit))

    result = subprocess.run([tool, *args], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            text=True, preexec_fn=limit_output if limit else None)
    if failure is None:
        assert result.returncode == 0 and "RESULT: PASS" in result.stdout, result
    else:
        assert result.returncode == 1 and "RESULT: PASS" not in result.stdout, result
        assert "FAIL:" in result.stdout and str(failure) in result.stdout, result


def snapshot(root):
    return {p.relative_to(root): p.read_bytes() if p.is_file() else None
            for p in root.rglob("*")}


with tempfile.TemporaryDirectory(dir=fixtures) as tmp:
    root = Path(tmp)
    out = root / "export"
    run("extract", good, "--out", out)
    manifest = json.loads((out / "manifest.json").read_text())
    assert set(manifest["exefs"]) == {"code.bin", "banner", "logo"}
    for name, info in manifest["exefs"].items():
        data = (out / "exefs" / name).read_bytes()
        assert info == {"size": len(data), "sha256": hashlib.sha256(data).hexdigest()}
    assert len((out / "romfs-names.txt").read_text().splitlines()) == manifest["romfs"]["files"]

    # The next byte is in RomFS, still inside the input file.
    run("extract", fixtures / "exefs-end-0.cci", "--out", out)
    before = snapshot(root)
    assert (out / "exefs/logo").stat().st_size > manifest["exefs"]["logo"]["size"]
    run("extract", fixtures / "exefs-end-1.cci", "--out", out, failure=out / "exefs/logo")
    assert snapshot(root) == before

    sound = root / "sound.bin"
    run("get", good, "sound/Queen.bcsar", "--out", sound)
    run("decode", compressed, "--out", root)
    before = snapshot(root)
    for args, dst in [
        (("get", good, "sound/Queen.bcsar", "--out", sound), sound),
        (("decode", good, "--out", root), root / "code.image"),
        (("extract", compressed, "--out", out), out / "exefs/code.bin"),
    ]:
        run(*args, failure=dst, limit=10)
        assert snapshot(root) == before, dst

    run("extract", fixtures / "bad-romfs-cycle.cci", "--out", out, failure="RomFS")
    run("extract", fixtures / "rc/huge-exefs-entry.cci", "--out", out, failure=out / "exefs/code.bin")
    run("get", fixtures / "bad-romfs-extent.cci", "sound/stream.bcstm", "--out", sound,
        failure="sound/stream.bcstm")
    assert snapshot(root) == before

    # Keep every entry smaller than the names list so each text output can fail last.
    card = bytearray(good.read_bytes())
    ncch = struct.unpack_from("<I", card, 0x120)[0] * 0x200
    exefs = ncch + struct.unpack_from("<I", card, ncch + 0x1A0)[0] * 0x200
    for i in range(3):
        struct.pack_into("<I", card, exefs + 16 * i + 12, 1)
    small = root / "small.cci"
    small.write_bytes(card)
    for name in ("romfs-names.txt", "manifest.json"):
        before = snapshot(root)
        run("extract", small, "--out", out, failure=out / name, limit=(out / name).stat().st_size // 2)
        assert snapshot(root) == before, name

    for name in ("exefs", "exefs/banner", "romfs-names.txt", "manifest.json"):
        blocked = root / name.replace("/", "-")
        target = blocked / name
        target.parent.mkdir(parents=True, exist_ok=True)
        if name == "exefs":
            target.write_bytes(b"keep")
        else:
            target.mkdir()
            (blocked / "exefs").mkdir(exist_ok=True)
            (blocked / "exefs/code.bin").write_bytes(b"previous")
        before = snapshot(blocked)
        run("extract", compressed, "--out", blocked, failure=target)
        assert snapshot(blocked) == before, name

    run("extract", compressed, "--out", out)
    assert json.loads((out / "manifest.json").read_text()) != manifest
