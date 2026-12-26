"""Regenerates everything that shows the logo, from the geometry in mark.py:

    python3 tools/logo/make_logo.py          (needs Pillow, shapely and fonttools)

  resources/logo/*.svg          the mark and the title, in colour, black and white
  resources/icon/*              the icon of the app (with drawings of their own for the small sizes) and of the installer
  modules/suite_core/gui/LogoShapes.h     what the app itself draws
"""
import os
import sys
from fontTools.pens.recordingPen import DecomposingRecordingPen
from fontTools.ttLib import TTFont
from PIL import Image, ImageDraw
from shapely.geometry import Polygon, box
from shapely.ops import unary_union

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from mark import mark, moved, path  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
ICON = os.path.join(ROOT, "resources", "icon")
LOGO = os.path.join(ROOT, "resources", "logo")

# no orange: white + orange on black reads like a well-known adult site's logo
PAPER, WAVE, INK = "#f3f1ea", "#c8ff2e", "#17181b"

TITLE = dict(weight=3.9, half=8.0, cut=0.62, slant=24.0, fall=5.0)          # beside the letters of the title: their weight and slant
COMPACT = dict(weight=4.0, half=12.5, cut=0.62, slant=10.0)                 # alone, in a square: taller
SMALL = dict(weight=4.6, half=13.0, cut=0.55, slant=8.0)                    # up to 32 points
TINY = dict(weight=4.7, half=13.0, cut=0.0, slant=4.0)                      # up to 20


def visual():
    """The word "visual" as an SVG path: the l 100 high, its foot on 0; and how wide it is."""
    font = TTFont(os.path.join(ROOT, "resources", "fonts", "PlanetKosmos.ttf"))
    glyphs, names = font.getGlyphSet(), font.getBestCmap()
    from fontTools.pens.boundsPen import BoundsPen
    bounds = BoundsPen(glyphs)
    glyphs[names[ord("L")]].draw(bounds)
    k = 100.0 / bounds.bounds[3]
    x, d = 0.0, ""
    for letter in "VISUAL":
        glyph = glyphs[names[ord(letter)]]
        pen = DecomposingRecordingPen(glyphs)
        glyph.draw(pen)
        p = lambda q: f"{(x + q[0]) * k:.2f} {-q[1] * k:.2f}"
        for what, points in pen.value:
            if what == "moveTo":
                d += "M" + p(points[0])
            elif what == "lineTo":
                d += "L" + p(points[0])
            elif what == "curveTo":
                d += "C" + " ".join(p(q) for q in points)
            elif what == "qCurveTo":
                for i, q in enumerate(points[:-1]):
                    to = points[-1] if i == len(points) - 2 else ((q[0] + points[i + 1][0]) / 2, (q[1] + points[i + 1][1]) / 2)
                    d += "Q" + p(q) + " " + p(to)
            else:
                d += "Z"
        x += glyph.width
    return d, x * k


def title_mark(at):
    """The mark as the last three letters of the title: as high as the l, on its line."""
    k = 100.0 / (2 * TITLE["half"])
    shapes = mark(**TITLE)
    left = unary_union(shapes).bounds[0]
    return moved(shapes, k, at - left * k, -50.0)


def svg(name, size, parts):
    x0, y0, x1, y1 = size
    body = "".join(f'<path d="{d}" fill="{c}" fill-rule="evenodd"/>' for d, c in parts)
    with open(os.path.join(LOGO, name), "w") as f:
        f.write(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="{x0:.1f} {y0:.1f} {x1 - x0:.1f} {y1 - y0:.1f}">{body}</svg>\n')


def tile(kind, corner=15.0):
    if kind == "round":
        return box(0, 0, 100, 100).buffer(-22).buffer(22, quad_segs=24)
    return Polygon([(0, 0), (100 - corner, 0), (100, corner), (100, 100), (corner, 100), (0, 100 - corner)])       # (cut like the app's panels)


def fitted(shapes, width):
    x0, y0, x1, y1 = unary_union(shapes).bounds
    k = 100 * width / (x1 - x0)
    return moved(shapes, k, 50 - k * (x0 + x1) / 2, 50 - k * (y0 + y1) / 2)


def draw(shapes, px, margin=0.0, back=None):
    """Polygons in a 100 x 100 square, drawn at px by px."""
    up = 8 if px <= 256 else 4
    big = px * up
    k = big * (1 - 2 * margin) / 100
    img = Image.new("RGBA", (big, big), back or (0, 0, 0, 0))
    for shape, colour in shapes:
        layer = Image.new("L", (big, big), 0)
        d = ImageDraw.Draw(layer)
        for part in getattr(shape, "geoms", [shape]):
            to = lambda ring: [(big * margin + x * k, big * margin + y * k) for x, y in ring.coords]
            d.polygon(to(part.exterior), fill=255)
            for hole in part.interiors:
                d.polygon(to(hole), fill=0)
        img.paste(Image.new("RGBA", (big, big), colour), (0, 0), layer)
    return img.resize((px, px), Image.LANCZOS)


def icon(px, kind="cut"):
    how, width = (TINY, 0.94) if px <= 20 else (SMALL, 0.90) if px <= 32 else (COMPACT, 0.83)
    if kind == "round":
        width *= 0.93
    letters, wave = fitted(mark(**how), width)
    return draw([(tile(kind), INK), (letters, PAPER), (wave, WAVE)], px, margin=0.09 if kind == "round" else 0.0)


def main():
    os.makedirs(LOGO, exist_ok=True)
    word, wide = visual()
    letters, wave = title_mark(wide + 12.5)
    right = unary_union([letters, wave]).bounds[2]
    whole = (-2.0, -102.0, right + 2.0, 2.0)
    for name, a, b in (("visualhzr.svg", PAPER, WAVE), ("visualhzr-black.svg", "#000000", "#000000"), ("visualhzr-white.svg", "#ffffff", "#ffffff")):
        svg(name, whole, [(word, a), (path(letters), a), (path(wave), b)])
    compact = fitted(mark(**COMPACT), 1.0)
    around = unary_union(compact).bounds
    for name, a, b in (("hzr.svg", PAPER, WAVE), ("hzr-black.svg", "#000000", "#000000"), ("hzr-white.svg", "#ffffff", "#ffffff")):
        svg(name, around, [(path(compact[0]), a), (path(compact[1]), b)])
    inside = fitted(mark(**COMPACT), 0.83)
    svg("icon.svg", (0, 0, 100, 100), [(path(tile("cut")), INK), (path(inside[0]), PAPER), (path(inside[1]), WAVE)])

    icon(1024).save(os.path.join(ICON, "icon_1024.png"))
    icon(1024, "round").save(os.path.join(ICON, "icon_mac_1024.png"))         # (macOS puts any other shape into a grey box)
    icon(256).save(os.path.join(ICON, "icon_256.png"))
    sizes = [16, 20, 24, 32, 40, 48, 64, 128, 256]
    icon(256).save(os.path.join(ICON, "visualhzr.ico"), sizes=[(s, s) for s in sizes], append_images=[icon(s) for s in sizes[:-1]])
    for name, px in (("wizard_small.bmp", 58), ("wizard_small_2x.bmp", 116)):
        shapes = fitted(mark(**COMPACT), 0.83)
        draw([(tile("cut"), INK), (shapes[0], PAPER), (shapes[1], WAVE)], px, margin=0.03, back=(255, 255, 255, 255)).convert("RGB").save(os.path.join(ICON, name))

    x0, y0, x1, y1 = around
    with open(os.path.join(ROOT, "modules", "suite_core", "gui", "LogoShapes.h"), "w") as f:
        f.write("// Made by tools/logo/make_logo.py: do not edit.\n#pragma once\n\nnamespace suite::draw::logo\n{\n\n")
        f.write(f"// the title: the l is 100 high, 0 is the line the letters stand on\nconstexpr float titleWidth = {right:.2f}f;\n")
        f.write(f"// the mark alone, as high as it is\nconstexpr float markLeft = {x0:.2f}f, markTop = {y0:.2f}f, markWidth = {x1 - x0:.2f}f, markHeight = {y1 - y0:.2f}f;\n\n")
        for name, d in (("visual", word), ("letters", path(letters, tolerance=0.05)), ("wave", path(wave, tolerance=0.05)),
                        ("markLetters", path(compact[0], tolerance=0.05)), ("markWave", path(compact[1], tolerance=0.05))):
            lines = [d[i:i + 180] for i in range(0, len(d), 180)]
            f.write(f"constexpr const char* {name} =\n" + "\n".join(f'    "{line}"' for line in lines) + ";\n\n")
        f.write("} // namespace suite::draw::logo\n")


if __name__ == "__main__":
    main()
