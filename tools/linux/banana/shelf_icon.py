"""Fit the ROM icon to the BananaOS cover and cartridge views."""
import os
import runpy
import sys
import tempfile
from pathlib import Path

SIZE = 512
BORDER = 40
INNER = SIZE - 2 * BORDER


def samples():
    # Mitchell-Netravali cubic filter (B = C = 1/3), aligned on pixel centres.
    def weight(x):
        if x < 1:
            return (21*x**3 - 36*x**2 + 16) / 18
        return (-7*x**3 + 36*x**2 - 60*x + 32) / 18

    # Fit the entire gold design inside the border, including the
    # original 40 pixels of padding on each side at ninefold scale.
    for i in range(INNER):
        x = ((i + .5) * SIZE / INNER - 40) / 9 - .5 + 6
        left = int(x // 1) - 1
        yield [(j, weight(abs(j - x))) for j in range(left, left + 4)]


def enlarge(rows, taps):
    for sample in taps:
        (a, u), (b, v), (c, w), (d, z) = sample
        yield [u*p + v*q + w*r + z*s for p, q, r, s in zip(rows[a], rows[b], rows[c], rows[d])]


def gold_background(pixels):
    # The USA, EUR and JPN icons have a neutral backdrop with a shadow.
    # Work in source pixels so the filter blends the new colour at the rim.
    # Stop at the first non-background pixel on each side to keep highlights.
    for y, row in enumerate(pixels):
        for side in (range(24), range(47, 23, -1)):
            for x in side:
                rgb = row[x]
                if min(rgb) < 135 or max(rgb) - min(rgb) >= 10:
                    break
                row[x] = gold(x, y, sum(rgb) / (3 * 255))


def gold(x, y, shade):
    light = max(0, 1 - abs(x + 1.5*y - 40) / 46)
    return tuple(shade * c for c in
                 (222 + 33*light, 158 + 66*light, 43 + 77*light))


def cover(pixels):
    # Continue the diagonal highlight beyond the icon. Sample only the
    # outer corners of each row so the shield tip does not stretch down.
    shades = [sum(row[0] + row[-1]) / (6 * 255) for row in pixels]
    gold_background(pixels)
    rows = []
    for y in range(-6, 54):
        shade = shades[min(47, max(0, y))]
        row = [gold(x, y, shade) for x in range(-6, 54)]
        if 0 <= y < 48:
            row[6:54] = pixels[y]
        rows.append(row)
    taps = list(samples())
    # Filter one axis at a time, keeping fractional RGB until the last pass.
    horizontal = [[c for pixel in enlarge(row, taps) for c in pixel] for row in rows]
    edge = [(255, 255, 255)] * BORDER
    cap = [[(255, 255, 255)] * SIZE] * BORDER
    result = cap.copy()
    for row in enlarge(horizontal, taps):
        rgb = iter(min(255, max(0, round(c))) for c in row)
        result.append(edge + list(zip(rgb, rgb, rgb)) + edge)
    return result + cap


def publish(target, data):
    with tempfile.NamedTemporaryFile(dir=target.parent, delete=False) as out:
        try:
            out.write(data)
            out.close()
            os.replace(out.name, target)
        finally:
            Path(out.name).unlink(missing_ok=True)


def main(work, target):
    icon = runpy.run_path(str(work / "icon.py"))
    pixels = icon["decode_large"]((work / "icon.smdh").read_bytes())
    data = icon["png"](cover(pixels))
    # BananaOS 0.8.1 crops white box spines wider than 4% in the
    # cartridge view. A dedicated label bypasses coverWithoutStrip.
    label = target.parent.parent / "label" / target.name
    if not label.parent.is_symlink() and not os.path.lexists(label) and not label.with_suffix(".jpg").exists():
        label.parent.mkdir(exist_ok=True)
        publish(label, data)
    publish(target, data)


if __name__ == "__main__":
    main(*map(Path, sys.argv[1:]))
