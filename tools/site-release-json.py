#!/usr/bin/env python3
"""Write the release.json that tools/site-render.py reads, from the repository's GitHub releases.

    python3 tools/site-release-json.py --releases releases.json --latest-tag
    python3 tools/site-release-json.py --repo owner/name --releases releases.json \
        --apk <downloaded Android APK> --linux <downloaded Okarina.sh> --out release.json

Both calls use the same GitHub release list. Only stable versions from v0.1.0 appear on the page.
The highest stable version must carry exactly one .apk asset, and --apk must be that
asset (same name and size): its SHA-256 is what the page prints. The same holds for the Linux
installer Okarina.sh (tools/linux/package.sh) and --linux. A release's notes are the
"- " bullets under its "## Notes" heading; a release without one lists no notes.
Exit 1 when a fact is missing, so the Pages workflow publishes nothing rather than a wrong page.
"""
import argparse, hashlib, json, re, sys
from pathlib import Path
from site_versions import public_version


def fail(msg):
    print(f"site-release-json: {msg}", file=sys.stderr)
    sys.exit(1)


def notes_of(body):
    notes, inside = [], False
    for line in (body or "").splitlines():
        if line.startswith("## "):
            inside = line[3:].strip().lower() == "notes"
            continue
        if inside and line.startswith("- "):
            notes.append(line[2:].strip())
    return notes


def asset_of(latest, name, path):
    found = [a for a in latest.get("assets", []) if a.get("name") == name]
    if len(found) != 1:
        fail(f"{latest.get('tag_name')} has {len(found)} {name} assets, expected 1")
    if path.name != name or path.stat().st_size != found[0]["size"]:
        fail(f"--linux is not {name} ({found[0]['size']} bytes)")
    return {"file": name, "size": found[0]["size"], "sha256": hashlib.sha256(path.read_bytes()).hexdigest()}


def stable_releases(releases):
    stable = [r for r in releases if r.get("draft") is False and r.get("prerelease") is False
              and public_version(r.get("tag_name")) is not None]
    if not stable:
        fail("no published stable release at or above v0.1.0")
    return sorted(stable, key=lambda r: public_version(r["tag_name"]), reverse=True)


def build(repo, releases, apk, linux):
    published = stable_releases(releases)
    latest = published[0]
    apks = [a for a in latest.get("assets", []) if a.get("name", "").endswith(".apk")]
    if len(apks) != 1:
        fail(f"{latest.get('tag_name')} has {len(apks)} .apk assets, expected 1")
    asset = apks[0]
    if apk.name != asset["name"] or apk.stat().st_size != asset["size"]:
        fail(f"--apk is not {asset['name']} ({asset['size']} bytes)")
    return {
        "repo": repo,
        "file": asset["name"],
        "size": asset["size"],
        "sha256": hashlib.sha256(apk.read_bytes()).hexdigest(),
        "linux": asset_of(latest, "Okarina.sh", linux),
        "releases": [{"tag": r["tag_name"], "date": r["published_at"][:10],
                      "prerelease": r["prerelease"], "notes": notes_of(r.get("body"))}
                     for r in published],
    }


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--releases", required=True, type=Path)
    ap.add_argument("--latest-tag", action="store_true", help="print the stable tag to download and exit")
    ap.add_argument("--repo")
    ap.add_argument("--apk", type=Path)
    ap.add_argument("--linux", type=Path)
    ap.add_argument("--out", type=Path)
    a = ap.parse_args()
    releases = json.loads(a.releases.read_text())
    if a.latest_tag:
        print(stable_releases(releases)[0]["tag_name"])
        return
    if not (a.repo and a.apk and a.linux and a.out):
        ap.error("supply --latest-tag or all of --repo, --apk, --linux and --out")
    if not re.fullmatch(r"[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+", a.repo):
        fail(f"repo must be owner/name, got {a.repo!r}")
    rel = build(a.repo, releases, a.apk, a.linux)
    a.out.write_text(json.dumps(rel, indent=2) + "\n")
    print(f"site-release-json: {rel['releases'][0]['tag']}, {rel['file']}, {len(rel['releases'])} release(s)")


if __name__ == "__main__":
    main()
