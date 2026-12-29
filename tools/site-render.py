#!/usr/bin/env python3
"""Render the English download page and its translations with published release data.

    python3 tools/site-render.py --release release.json --out build/site

release.json (written by the release workflow from the GitHub release):
    {
      "repo": "owner/name",
      "file": "Okarina.apk",
      "size": 11534336,                  # bytes of the APK
      "sha256": "<64 hex>",
      "linux": {"file": "Okarina.sh", "size": 9437184, "sha256": "<64 hex>"},   # Linux installer
      "releases": [                      # newest first
        {"tag": "v0.1.0", "date": "2026-12-09", "prerelease": true, "notes": ["...", "..."]}
      ]
    }

Every value the page marks with data-release / data-release-href / data-release-list is
replaced; a mark left unreplaced, a malformed hash or an empty release list stops the render
with exit 1, so sample values in site/index.html can never be published.
"""
import argparse, datetime, html, json, re, shutil, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SITE = ROOT / "site"
LANGUAGES = ("en", "de", "fr", "es")
MONTHS = {
    "en": "January February March April May June July August September October November December",
    "de": "Januar Februar März April Mai Juni Juli August September Oktober November Dezember",
    "fr": "janvier février mars avril mai juin juillet août septembre octobre novembre décembre",
    "es": "enero febrero marzo abril mayo junio julio agosto septiembre octubre noviembre diciembre",
}


def fail(msg):
    print(f"site-render: {msg}", file=sys.stderr)
    sys.exit(1)


def size_text(n, lang):
    mb = n / (1024 * 1024)
    value = f"{mb:.0f}" if mb >= 10 else f"{mb:.1f}"
    if lang != "en":
        value = value.replace(".", ",")
    return value + (" Mo" if lang == "fr" else " MB")


def date_text(iso, lang):
    d = datetime.date.fromisoformat(iso)
    month = MONTHS[lang].split()[d.month - 1]
    if lang == "de":
        return f"{d.day}. {month} {d.year}"
    if lang == "es":
        return f"{d.day} de {month} de {d.year}"
    day = "1er" if lang == "fr" and d.day == 1 else d.day
    return f"{day} {month} {d.year}"


def note_text(note):
    # Use the same region names in older release notes as on the rest of the page.
    return re.sub(r"\bUSA? Rev 1\b", lambda m: "The US version" if m.start() == 0 else "the US version", note)


# Use complete paragraphs for inline markup. The template owns all link targets.
# Skip release samples, the file tree and language names, which stay in their own language.
MESSAGES = re.compile(
    r'<!--.*?-->|<pre\b.*?</pre>|<ol class="releases".*?</ol>|<a [^>]*hreflang=.*?</a>'
    r'|<\w+ [^>]*data-release="[^"]+">.*?</\w+>'
    r'|(?P<attribute>aria-label|alt|title|name="description" content|data-copied|data-selected|data-screenshot)="(?P<value>[^"]*)"'
    r'|(?P<open><(?P<tag>p|li|dd)(?: class="(?:lede|legal|caption)")?>)(?!\s*<div)(?P<body>.*?)(?=</(?P=tag)>)'
    r'|(?<=>)(?P<label>[^<>]+)(?=<)', re.S)


def localize(page, lang, messages):
    def translate(key):
        if not messages.get(key):
            fail(f"{lang}: missing translation for {key!r}")
        return messages[key]

    def replace(m):
        if m["attribute"]:
            value = translate(html.unescape(m["value"]))
            return f'{m["attribute"]}="{html.escape(value)}"'
        if m["body"]:
            body = m["body"]
            links = iter(re.findall(r"<a [^>]+>", body))
            key = re.sub(r"<a [^>]+>", "<a>", body)
            value = translate(key)
            # Keep markup, button names, game titles and literal file paths intact.
            tokens = r"<(?:kbd|code|cite)>.*?</(?:kbd|code|cite)>|<[^>]+>"
            if re.findall(tokens, key) != re.findall(tokens, value):
                fail(f"{lang}: changed markup or literal in {key!r}")
            return m["open"] + re.sub("<a>", lambda _: next(links), value)
        if m["label"]:
            key = m["label"].strip()
            if key and key not in {"Okarina", "RGDS", "GitHub", "Android", "Linux (BananaOS)",
                                  "FAQ", "SHA-256", "EN", "·"}:
                return m["label"].replace(key, html.escape(translate(key), quote=False))
        return m[0]

    page = MESSAGES.sub(replace, page)
    page = page.replace('<html lang="en">', f'<html lang="{lang}">')
    page = page.replace('class="language-code">EN', f'class="language-code">{lang.upper()}')
    page = page.replace('lang="en" aria-current="page"', 'lang="en"')
    return page.replace(f'hreflang="{lang}" lang="{lang}"', f'hreflang="{lang}" lang="{lang}" aria-current="page"')


def render(page, rel, lang="en"):
    repo = rel.get("repo", "")
    if not re.fullmatch(r"[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+", repo):
        fail(f"repo must be owner/name, got {repo!r}")
    if not re.fullmatch(r"[0-9a-f]{64}", rel.get("sha256", "")):
        fail("sha256 must be 64 lowercase hex digits")
    if not re.fullmatch(r"[A-Za-z0-9_.-]+\.apk", rel.get("file", "")):
        fail("file must be an .apk name")
    if not isinstance(rel.get("size"), int) or rel["size"] <= 0:
        fail("size must be a positive byte count")
    linux = rel.get("linux") or {}
    if linux.get("file") != "Okarina.sh":
        fail("linux.file must be Okarina.sh")
    if not re.fullmatch(r"[0-9a-f]{64}", linux.get("sha256", "")):
        fail("linux.sha256 must be 64 lowercase hex digits")
    if not isinstance(linux.get("size"), int) or linux["size"] <= 0:
        fail("linux.size must be a positive byte count")
    releases = rel.get("releases") or []
    if not releases:
        fail("releases is empty")
    for r in releases:
        if not re.fullmatch(r"v\d+\.\d+\.\d+", r.get("tag", "")):
            fail(f"tag must be vX.Y.Z, got {r.get('tag')!r}")
        datetime.date.fromisoformat(r.get("date", ""))
    latest = releases[0]
    gh = f"https://github.com/{repo}"
    channel, translations = "pre-release", {}
    if lang != "en":
        catalog = json.loads((SITE / "locales" / f"{lang}.json").read_text())
        page = localize(page, lang, catalog["messages"])
        channel = catalog["messages"]["pre-release"]
        translations = catalog["notes"]

    text = {
        "version": latest["tag"],
        "channel": channel if latest.get("prerelease") else "",
        "size": size_text(rel["size"], lang),
        "file": rel["file"],
        "sha256": rel["sha256"],
        "linuxfile": linux["file"],
        "linuxsize": size_text(linux["size"], lang),
        "linuxsha256": linux["sha256"],
    }
    hrefs = {
        # The tag's own asset URL: /releases/latest skips pre-releases and answers 404 while
        # every release is one (observed 2026-12-10: 404 on /latest, 302 on the tag URL of v0.0.1).
        "download": f"{gh}/releases/download/{latest['tag']}/{rel['file']}",
        "linuxdownload": f"{gh}/releases/download/{latest['tag']}/{linux['file']}",
        "notes": f"{gh}/releases/tag/{latest['tag']}",
        "all": f"{gh}/releases",
        "issues": f"{gh}/issues",
        "source": f"{gh}/tree/{latest['tag']}",
        "license": f"{gh}/blob/{latest['tag']}/LICENSE",
    }

    def put_text(m):
        key = m.group(2)
        if key not in text:
            fail(f"unknown data-release key {key!r}")
        return f"{m.group(1)}{html.escape(text[key])}{m.group(3)}"

    page = re.sub(r'(<[a-z]+[^>]*\bdata-release="([a-z0-9]+)"[^>]*>)[^<]*(</)', put_text, page)

    def put_href(m):
        key = m.group(1)
        if key not in hrefs:
            fail(f"unknown data-release-href key {key!r}")
        return f'data-release-href="{key}" href="{html.escape(hrefs[key])}"'

    page = re.sub(r'data-release-href="([a-z0-9]+)" href="[^"]*"', put_href, page)

    items = []
    for r in releases:
        notes = []
        for note in r.get("notes", []):
            if note.strip():
                # Future GitHub notes remain readable until the translation is available.
                fallback = ' lang="en"' if lang != "en" and note not in translations else ""
                content = translations.get(note, note_text(note))
                notes.append(f"<li{fallback}>{html.escape(content)}</li>")
        items.append(
            f'<li class="release"><h3><span>{html.escape(r["tag"])}</span> '
            f'<time datetime="{r["date"]}">{date_text(r["date"], lang)}</time></h3>'
            + (f"<ul>{''.join(notes)}</ul>" if notes else "") + "</li>")
    page, n = re.subn(r"(<ol class=\"releases\" data-release-list>).*?(</ol>)",
                      lambda m: m.group(1) + "".join(items) + m.group(2), page, flags=re.S)
    if n != 1:
        fail("the page has no single release list")

    # Every mark must now carry a release value, none a sample.
    if "OWNER/REPO" in page or "Sample entry" in page:
        fail("a sample value is left in the page")
    if re.search(r'data-release="[a-z0-9]+">0{64}<', page):
        fail("the sample hash is left in the page")
    page = re.sub(r"<!-- Values marked data-release.*?-->\n", "", page, flags=re.S)
    page = page.replace(" <span data-release=\"channel\"></span>", "")
    return page


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--release", required=True, type=Path)
    ap.add_argument("--out", required=True, type=Path)
    a = ap.parse_args()
    rel = json.loads(a.release.read_text())
    template = (SITE / "index.html").read_text()
    pages = {lang: render(template, rel, lang) for lang in LANGUAGES}
    if a.out.exists():
        shutil.rmtree(a.out)
    shutil.copytree(SITE, a.out, ignore=shutil.ignore_patterns("*.sample.json", "locales"))
    for lang, page in pages.items():
        name = "index.html" if lang == "en" else f"{lang}.html"
        (a.out / name).write_text(page)
    print(f"site-render: {a.out}/index.html for {rel['releases'][0]['tag']}")


if __name__ == "__main__":
    main()
