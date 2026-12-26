"""The mark of Visualhzr, as geometry: the letters H Z R and one sound wave that runs through them.

The wave is the crossbar of the H, goes down, climbs as the diagonal of the Z and comes down again as the leg of the R.
Where it passes over a letter a thin cut separates the two, so that it is still seen in a single colour.
Units: the letters are 2 * half high, y grows downwards, 0 is the middle (the zero line of the wave).
"""
import math
from shapely import affinity
from shapely.geometry import LineString
from shapely.ops import unary_union


def curve(p0, p1, p2, p3, n=48):
    out = []
    for i in range(1, n + 1):
        t = i / n
        u = 1 - t
        out.append(tuple(u**3 * p0[k] + 3 * u * u * t * p1[k] + 3 * u * t * t * p2[k] + t**3 * p3[k] for k in (0, 1)))
    return out


def stroke(points, width, join="mitre"):
    return LineString(points).buffer(width / 2, cap_style="flat", join_style=join, mitre_limit=6, quad_segs=24)


def mark(weight=3.9, half=8.0, cut=0.62, slant=24.0, fall=0.0):
    """(letters, wave).  weight: of every stroke; cut: the gap beside the wave; slant: degrees; fall: how much longer the
    wave takes to come down (a strong slant would make that flank vertical)."""
    top = half - weight / 2                     # the middle of a horizontal stroke at the top
    far = top + 0.14                            # round shapes reach a little further, or they look smaller
    h1, h2, z = 0.0, 6.2, 9.8
    low, high = 11.2, 17.9                      # where the wave is lowest and highest
    r, end = 21.7 + fall * 0.45, 29.4 + fall

    wave = [(-weight / 2, 0.0), (2.2, 0.0)]
    wave += curve((2.2, 0), (7.4, 0), (6.6, far), (low, far))
    wave += curve((low, far), (15.0, far), (14.0, -far), (high, -far))
    wave += curve((high, -far), (22.2 + fall * 0.25, -far), (22.4 + fall * 0.55, top), (end, top))
    wave = stroke(wave, weight, "round")

    radius = (top + (0.35 if half < 9 else 1.0)) / 2
    side = 24.6 + fall * 0.55
    bowl = [(r, -top)] + [(side + min(radius, 3.4) * math.sin(math.pi * i / 40), -top + radius - radius * math.cos(math.pi * i / 40)) for i in range(41)]
    bowl += [(r, -top + 2 * radius)]
    letters = unary_union([
        stroke([(h1, half), (h1, -half)], weight), stroke([(h2, half), (h2, -half)], weight),
        stroke([(z, -top), (high, -top)], weight), stroke([(low, top), (18.5, top)], weight),
        stroke([(r, half), (r, -half)], weight), stroke(bowl, weight, "round")])
    letters = letters.difference(wave.buffer(cut, quad_segs=24) if cut > 0 else wave)
    letters = unary_union([g for g in getattr(letters, "geoms", [letters]) if g.area > 0.5])       # (no crumbs)

    lean = (1, -math.tan(math.radians(slant)), 0, 1, 0, 0)
    return affinity.affine_transform(letters, lean), affinity.affine_transform(wave, lean)


def moved(shapes, scale, dx=0.0, dy=0.0):
    return [affinity.translate(affinity.scale(s, scale, scale, origin=(0, 0)), dx, dy) for s in shapes]


def path(shape, digits=2, tolerance=0.02):
    """The outline as the text of an SVG path."""
    d = ""
    for part in getattr(shape, "geoms", [shape]):
        for ring in [part.exterior, *part.interiors]:
            points = list(ring.simplify(tolerance).coords)[:-1]
            d += "M" + "L".join(f"{x:.{digits}f} {y:.{digits}f}" for x, y in points) + "Z"
    return d
