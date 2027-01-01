#!/usr/bin/env python3
"""Checks tools/site-render.py: a good release fills every mark of site/index.html, and a release
that would leave a sample value or carries a bad fact stops the render (exit 1, no page written).

    python3 tests/tools/site-render-check.py <work-dir>
"""
import html, json, re, subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
work = Path(sys.argv[1]); work.mkdir(parents=True, exist_ok=True)
fail = 0

GOOD = {"repo": "someone/okarina-rgds", "file": "Okarina.apk", "size": 11534336,
        "sha256": "ab" * 32,
        "linux": {"file": "Okarina.sh", "size": 9437184, "sha256": "cd" * 32},
        "releases": [{"tag": "v0.2.0", "date": "2026-12-20", "prerelease": False,
                      "notes": ["Second <one>."]},
                     {"tag": "v0.1.0", "date": "2026-12-10", "prerelease": False,
                      "notes": ["First public release.", "US Rev 1 adds a mode.", "First launch of US Rev 1."]}]}


def run(rel, out):
    p = work / "rel.json"; p.write_text(json.dumps(rel))
    return subprocess.run([sys.executable, str(ROOT / "tools/site-render.py"), "--release", str(p), "--out", str(out)],
                          capture_output=True, text=True)


def check(ok, label):
    global fail
    print(("ok:   " if ok else "FAIL: ") + label)
    fail |= not ok


out = work / "good"
r = run(GOOD, out)
page = (out / "index.html").read_text() if r.returncode == 0 else ""
check(r.returncode == 0, "site-render: a good release renders")
check("OWNER/REPO" not in page and "Sample entry" not in page and "0" * 64 not in page,
      "site-render: no sample value is left in the page")
check('href="https://github.com/someone/okarina-rgds/releases/download/v0.2.0/Okarina.apk"' in page,
      "site-render: the download points at the stable release's asset by its tag")
check('data-release="version">v0.2.0<' in page and 'data-release="size">11 MB<' in page
      and f'data-release="sha256">{"ab" * 32}<' in page, "site-render: version, size and hash come from the release")
check('href="https://github.com/someone/okarina-rgds/releases/download/v0.2.0/Okarina.sh"' in page
      and 'data-release="linuxsize">9.0 MB<' in page and f'data-release="linuxsha256">{"cd" * 32}<' in page,
      "site-render: the Linux download, size and hash come from the release")
downloads = re.findall(r'<a class="download" [^>]*href="[^"]*/([^"/]+)"[^>]*>.*?class="download-title">([^<]+)'
                       r'.*?class="models"[^>]*>([^<]+)</span>\s*<a class="guide-link" href="#install-([a-z]+)"', page, re.S)
check(downloads == [("Okarina.apk", "Android", "RG DS and RG DDS", "android"),
                    ("Okarina.sh", "Linux (BananaOS)", "RG DS and RG DS Plus", "linux")],
      "site-render: each download lists the right handhelds and links to its install guide")
check('id="install-android"' in page and 'id="install-linux"' in page
      and "on RG DS and RG DDS" in page and "on RG DS and RG DS Plus" in page,
      "site-render: RG DS owners can follow either installation path")
screens = {
    "linux": ("package", "package-bottom", "top", "bottom", "check", "check-bottom",
              "install", "install-bottom", "graphics-top", "graphics-bottom", "again",
              "menu", "options"),
    "android": ("access-top", "access-bottom", "storage-top", "storage-bottom", "copy-top",
                "copy-bottom", "select-top", "select-bottom", "check-top", "check-bottom",
                "finish-top", "finish-bottom", "graphics-top", "graphics-bottom",
                "home-top", "home-bottom", "options",
                "keep-top", "keep-bottom", "confirm-top", "confirm-bottom"),
}
readme = (ROOT / "README.md").read_text()
release = re.search(r"/releases/tag/(v\d+\.\d+\.\d+)", readme)
check(release and "v0.0." not in readme and "pre-release" not in readme
      and all(f"/releases/download/{release[1]}/{file}" in readme for file in ("Okarina.apk", "Okarina.sh")),
      "README: both downloads match the public release")
for platform, parts in screens.items():
    paths = [f"images/{platform}-{part}.png" for part in parts]
    check(re.findall(rf'<img [^>]*src="(images/{platform}-[a-z-]+\.png)"', page) == paths
          and all((out / path).is_file() and f'href="{path}"' in page for path in paths),
          f"site-render: {platform} screenshots appear in order and open at full size")
    check(all(f"site/{path}" in readme for path in paths), f"README: {platform} screenshots")
check(all(word in page for word in ("Select a storage location", "Search again",
                                   "Choose ROM", "Replace &amp; Play", "Keep and play",
                                   "Delete and play", "Copy from")),
      "site-render: Android storage, import and original file choices")
android = page.partition('id="install-android"')[2].partition('</section>')[0]
linux = page.partition('id="install-linux"')[2].partition('id="install-android"')[0]
for guide, steps in ((linux, 5), (android, 4)):
    check(all(f"{n}/{steps} " in guide for n in range(1, steps + 1))
          and all(label in guide for label in ("Continue", "Automatic start", "Saves &amp; backups",
                                               "Language", "Options", "<kbd>SELECT</kbd>"))
          and not re.search(r"<kbd>[LRXY]</kbd>", guide),
          f"site-render: {steps} startup steps and row selection in the new launcher")
check(all("stable releases only" in guide and "Check for updates" in guide
          and "Skip version" in guide for guide in (linux, android))
      and "Okarina.sh.bak" in linux and "Allow from this source" in android,
      "site-render: both guides cover online updates and platform-specific steps")
check(0 <= android.find("Keep a backup") < android.find("permanently deletes")
      < android.find("select <strong>Delete ROM...</strong>")
      < android.find("select <strong>Delete and play</strong>"),
      "site-render: the backup and deletion warning precede the confirmation step")
check(page.count('class="release"') == 2 and "Second &lt;one&gt;." in page and "20 December 2026" in page,
      "site-render: the changelog lists both releases, newest first, notes escaped")
check((out / "style.css").exists() and (out / "fonts").is_dir(), "site-render: the stylesheet and fonts are copied")
check((out / "site.js").is_file() and 'src="site.js"' in page and '<dialog class="lightbox"' in page
      and 'method="dialog"' in page, "site-render: the screenshot viewer has a script and a native close action")
css = (out / "style.css").read_text() if (out / "style.css").exists() else ""
check("gradient(" in css and "images/" not in css and not list((out / "images").glob("forest-*.webp")),
      "site-render: the gradient needs no background images")
check('href="https://github.com/someone/okarina-rgds/releases/tag/v0.2.0"' in page
      and 'href="https://github.com/someone/okarina-rgds/issues"' in page,
      "site-render: release notes and issue links use the release repository")

check(all("USA, EUR or JPN" in page.partition(f'id="{section}"')[2].partition('</section>')[0]
          for section in ("need", "quickstart", "faq")) and "Rev 1" not in page
      and "The US version adds a mode." in page and "First launch of the US version." in page,
      "site-render: requirements, FAQ and older release notes omit the cartridge revision")
check("Okarina uses interpolation." in page
      and "2× the 3DS resolution" in page and "and 3× on RG&nbsp;DDS" in page
      and "60 FPS by default on the top screen" in page and "30 FPS option" in page,
      "site-render: launcher graphics options")
features = page.partition('id="features"')[2].partition('</section>')[0]
check("Customizable button shortcuts" in features and "Motion aiming on RG&nbsp;DS and RG&nbsp;DDS" in features
      and "<kbd>" not in features,
      "site-render: Features summarizes controls without listing button assignments")
check(page.count("<strong>Automatic start</strong> is off by default.") == 2
      and "In <strong>Settings</strong>, select <strong>Controls</strong>" in page
      and "<kbd>R3</kbd> or a D-pad direction" in page,
      "site-render: both guides and the shortcut instructions match the launcher and menu")
check("Install Okarina.apk" in page and "All files access" in page and "Install &amp; Play" in page
      and "builder" not in page.lower() and "#upgrade" not in page,
      "site-render: first-time Android installation")

storage = page.partition('id="faq-storage"')[2].partition('</details>')[0]
paths = re.findall(r"<code>(.*?)</code>", html.unescape(storage))
check(all(path in paths for path in (
    "Okarina-RGDS/", "saves/savedata/", "Okarina-RGDS/screenshots/",
    "/data/okarina/", "save/savedata/", "screenshots/", "states/quick/", "states/slot1/",
    "states/slot99/", "backups/saves/", "backups/states/")),
    "site-render: the FAQ distinguishes Android and BananaOS storage paths")


def section(content, name):
    return content.partition(f'id="{name}"')[2].partition('</section>')[0]


# Compare the instructions in reading order, independent of wrapping and inline markup.
guide = (ROOT / "docs/quickstart.md").read_text()
table = section(page, "compatibility").partition("<tbody>")[2].partition("</tbody>")[0]
rows = [re.findall(r"<t[hd][^>]*>([^<]+)</t[hd]>", row)
        for row in re.findall(r"<tr>(.*?)</tr>", re.sub(r"</?a\b[^>]*>", "", table))]
markdown = re.sub(r"\[([^]]+)\]\(#[^)]+\)", r"\1", guide)
check(rows == [row.split(" | ") for row in re.findall(r"^\| (RG .*) \|$", markdown, re.M)]
      and rows == [["RG DDS", "Android", "Tested and working"],
                   ["RG DS", "Android", "Tested and working"],
                   ["RG DS", "BananaOS", "Tested and working"],
                   ["RG DS Plus", "Android", "Not tested"],
                   ["RG DS Plus", "BananaOS", "Tested and working"]],
      "site-render: compatibility results match the guide, RG DS Plus on Android is untested")
instructions = guide.partition("## Android\n")[2].partition("[Okarina.apk]:")[0]
instructions = re.sub(r"^(?:## .*|\d+\. )", "", instructions, flags=re.M)
instructions = re.sub(r"[*`\[\]]", "", instructions)
blocks = re.findall(r"<(?:p|li)>(.*?)</(?:p|li)>", section(page, "quickstart"), re.S)
visible = html.unescape(re.sub(r"<[^>]+>", "", " ".join(blocks[1:])))
check(visible.split() == instructions.split(),
      "site-render: quick start instructions match docs/quickstart.md")
check(not re.search(r"v\d+\.\d+\.\d+|!\[|<img", guide)
      and all(f"/releases/latest/download/{file}" in guide for file in ("Okarina.apk", "Okarina.sh")),
      "docs: quick start uses the latest downloads without screenshots or release numbers")

# The language links and both guides must work on a static server without scripts.
languages = {"en": "index.html", "de": "de.html", "fr": "fr.html", "es": "es.html"}
check('<html lang="en">' in page and not (out / "locales").exists(),
      "site-render: English is the default and no translation files are needed at runtime")
for lang, name in languages.items():
    localized = (out / name).read_text() if (out / name).exists() else ""
    quick = section(localized, "quickstart")
    compatibility = section(localized, "compatibility")
    check('href="#compatibility"' in localized.partition('</nav>')[0]
          and '<table' in compatibility and '<table' not in quick
          and all(f'href="#quickstart-{os}"' in compatibility for os in ("android", "linux")),
          f"site-render: {lang} has a separate compatibility section with links to both guides")
    check('href="#quickstart"' in localized and quick.count("<ol>") == 2
          and not re.search(r"<(?:img|svg|picture|video)\b|v\d+\.\d+\.\d+", re.sub(r'href="[^"]+"', '', quick))
          and "BANANA/roms/3ds" in quick and "Okarina-RGDS" in quick,
          f"site-render: {lang} has a text-only quick start for both systems without a release number")
    check("v0.0." not in localized and all(f'/releases/tag/{r["tag"]}"' in localized for r in GOOD["releases"]),
          f"site-render: {lang} links to the public releases only")
    check(f'<html lang="{lang}">' in localized and f'class="language-code">{lang.upper()}<' in localized
          and localized.count('aria-current="page"') == 1
          and f'lang="{lang}" aria-current="page"' in localized
          and all(f'href="{file}" hreflang="{code}"' in localized for code, file in languages.items()),
          f"site-render: {lang} links to every language and marks the current page")
    intro = localized.partition('class="download"')[0]
    choice = intro.partition('class="download-choice"')[2].partition('</div>')[0]
    check(all(term in choice.replace("&nbsp;", " ") for term in ("RG DS", "Android", "BananaOS")),
          f"site-render: {lang} explains both RG DS systems before the downloads")
    labels = re.findall(r'class="download-title">([^<]+)</span>\s*'
                        r'<span class="download-meta"><span [^>]+>([^<]+)</span>', localized)
    check(labels == [("Android", GOOD["file"]), ("Linux (BananaOS)", GOOD["linux"]["file"])],
          f"site-render: {lang} shows each file with its operating system")
    if lang == "en":
        continue
    invariant = r'(?:href|src|id)="[^"]+"|<(?:kbd|code|cite)\b[^>]*>[^<]+<'
    check(re.findall(invariant, localized) == re.findall(invariant, page)
          and "OWNER/REPO" not in localized and "Sample entry" not in localized,
          f"site-render: {lang} keeps the releases, images, anchors, buttons, paths and hashes")
    catalog = json.loads((ROOT / "site" / "locales" / f"{lang}.json").read_text())
    messages = catalog["messages"]
    check(all(messages[key] in localized for key in ("Installation guide", "Open full screenshot",
                                                     "Copy", "Copied", "Selected", "Screenshot"))
          and "Select a storage location" not in localized
          and "How do you send a bug report?" not in localized,
          f"site-render: {lang} translates the guides, FAQ, image viewer and clipboard controls")
    check(catalog["notes"]["First public release."] in localized
          and '<li lang="en">Second &lt;one&gt;.</li>' in localized and "Rev 1" not in localized
          and "20 December 2026" not in localized and "pre-release" not in localized,
          f"site-render: {lang} translates release data and escapes new English notes")

# Render an older tag too, independently of the checkout that runs the renderer.
for release in GOOD["releases"]:
    tag = release["tag"]
    target = work / tag
    result = run({**GOOD, "releases": [release]}, target)
    rendered = (target / "index.html").read_text() if result.returncode == 0 else ""
    base = "https://github.com/" + GOOD["repo"]
    source = f'data-release-href="source" href="{base}/tree/{tag}"'
    for asset in (GOOD["file"], GOOD["linux"]["file"]):
        link = f'href="{base}/releases/download/{tag}/{asset}"'
        check(link in section(rendered, "quickstart"), f"quick start links to {asset} for {tag}")
        after_download = rendered.partition(link)[2].partition("</a>")[2].lstrip()
        check(after_download.startswith(f'<a class="quiet-link" {source}'),
              f"{asset} has adjacent sources for {tag}")
    check(rendered.count(source) == 4 and f'href="{base}/blob/{tag}/LICENSE"' in rendered
          and "/main/" not in rendered, f"all source and licence links follow {tag}")

bad_cases = {
    "a short hash": {**GOOD, "sha256": "ab"},
    "no releases": {**GOOD, "releases": []},
    "an internal build": {**GOOD, "releases": [{**GOOD["releases"][1], "tag": "v0.0.7"}]},
    "a pre-release download": {**GOOD, "releases": [{**GOOD["releases"][0], "prerelease": True}]},
    "a pre-release in the history": {**GOOD, "releases": [GOOD["releases"][0], {**GOOD["releases"][1], "prerelease": True}]},
    "a tag that is not vX.Y.Z": {**GOOD, "releases": [{**GOOD["releases"][0], "tag": "latest"}]},
    "a repo that is not owner/name": {**GOOD, "repo": "javascript:alert(1)"},
    "a file that is not an .apk": {**GOOD, "file": "game.cci"},
    "no Linux file": {k: v for k, v in GOOD.items() if k != "linux"},
    "a short Linux hash": {**GOOD, "linux": {**GOOD["linux"], "sha256": "cd"}},
}
for label, rel in bad_cases.items():
    o = work / re.sub(r"\W+", "-", label)
    r = run(rel, o)
    check(r.returncode == 1 and not o.exists(), f"site-render: {label} stops the render, nothing written")

sys.exit(1 if fail else 0)
