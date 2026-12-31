"""Embedded in the BananaOS launcher. Only GitHub supplies release metadata."""
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

REPO = "asyncnorthstar/Okarina-RGDS"
API = f"https://api.github.com/repos/{REPO}/releases?per_page=30"
CURL = ["curl", "-q", "--proto", "=https", "--fail", "--silent", "--show-error",
        "--connect-timeout", "4", "--max-redirs", "5"]
MIB = 1024 * 1024


def version(tag):
    match = re.fullmatch(r"v([0-9]+)\.([0-9]+)\.([0-9]+)", tag)
    return tuple(map(int, match.groups())) if match else ()


def check(current, result):
    releases = json.loads(subprocess.check_output(
        CURL + ["--max-time", "8", "--max-filesize", str(2 * MIB), API]))
    if not isinstance(releases, list):
        raise ValueError("invalid releases")
    best = version(current)
    if not best:
        raise ValueError("unknown local version")
    offer = None
    for release in releases:
        if release.get("draft") is not False or release.get("prerelease") is not False:
            continue
        tag = release["tag_name"]
        if version(tag) <= best:
            continue
        assets = [a for a in release["assets"] if a["name"] == "Okarina.sh"]
        if not assets:
            continue
        asset = assets[0]
        if (len(assets) != 1 or asset["state"] != "uploaded"
                or not re.fullmatch(r"sha256:[0-9a-f]{64}", asset["digest"] or "")
                or not 0 < asset["size"] <= 128 * MIB):
            raise ValueError("invalid Linux asset")
        best = version(tag)
        body = (release["body"] or "").partition("## Notes")[2].split("\n## ")[0]
        notes = " ".join(body.encode("ascii", "replace").decode().split())
        if len(notes) > 160:
            notes = notes[:157].rsplit(" ", 1)[0] + "..."
        offer = f"{tag} {asset['size']} {asset['digest'][7:]}\n{notes}"
    # Publish both lines together. Automatic start never waits for this file.
    pending = result.with_suffix(".part")
    pending.write_text((offer or "current") + "\n")
    pending.replace(result)


def download(result, launcher):
    tag, size, digest = result.read_text().splitlines()[0].split()
    size = int(size)
    if not version(tag):
        raise ValueError("invalid release tag")
    url = f"https://github.com/{REPO}/releases/download/{tag}/Okarina.sh"
    with tempfile.TemporaryDirectory(dir=launcher.parent, prefix=".okarina-") as folder:
        package = Path(folder) / "download"
        backup = Path(folder) / "backup"
        sha = hashlib.sha256()
        with package.open("wb") as out, subprocess.Popen(
                CURL + ["--location", "--max-time", "180", "--max-filesize", str(size), url],
                stdout=subprocess.PIPE) as curl:
            last = -1
            while chunk := curl.stdout.read(65536):
                out.write(chunk)
                sha.update(chunk)
                percent = out.tell() * 100 // size
                if percent != last:
                    print(f"import: {percent} %", flush=True)
                    last = percent
            if curl.wait() or out.tell() != size or sha.hexdigest() != digest:
                raise ValueError("download incomplete or SHA-256 mismatch")
            out.flush()
            os.fsync(out.fileno())
        # Reject a release accidentally built from a different tag before restart.
        with package.open("rb") as src:
            if b"\nVERSION='" + tag.encode() + b" " not in src.read(4096):
                raise ValueError("package does not match release tag")
        shutil.copyfile(launcher, backup)
        package.chmod(0o755)
        backup.replace(str(launcher) + ".bak")
        os.sync()
        package.replace(launcher)
        os.sync()


if __name__ == "__main__":
    action, result, arg = sys.argv[1:]
    if action == "check":
        check(arg, Path(result))
    elif action == "download":
        download(Path(result), Path(arg))
    else:
        sys.exit(2)
