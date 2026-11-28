"""The things' icons for the game's own screens, from the app's
ThingIconShapes.kt: each step of an icon becomes a filled outline (a list of
points, shares of the icon's side) and its colour, worked out as the app
works it out (Compose's lerp, which mixes in Oklab). gen_tables.py writes
them into generated.h; screens.c fills them into a texture once.
"""
import math
import re

CUBE = dict(cx=0.5, top=0.06, mid=0.30, low=0.70, bottom=0.94, left=0.08, right=0.92)
CUBE_LINE = 0.04  # the cube's lines, a share of the side (at least a pixel: true for any size the game draws them at)
ROUND_STEPS = 48  # a circle's corners
CURVE_STEPS = 16  # a curve's lines


def parse(path):
    """{BuildBlock name: [step lines]} from ThingIconShapes.kt."""
    src = path.read_text()
    out = {}
    for name, body in re.findall(r'BuildBlock\.(\w+) to """(.*?)"""', src, re.S):
        out[name] = [line.strip() for line in body.splitlines() if line.strip()]
    if not out:
        raise SystemExit("gen_tables: no icons found in ThingIconShapes.kt")
    return out


# ---- Colours, as Compose's Color and lerp have them -------------------------

def _to_linear(c):
    return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4


def _to_srgb(c):
    return 12.92 * c if c <= 0.0031308 else 1.055 * c ** (1 / 2.4) - 0.055


def _oklab(rgb):
    r, g, b = (_to_linear(c) for c in rgb)
    l = 0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b
    m = 0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b
    s = 0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b
    l, m, s = (math.copysign(abs(v) ** (1 / 3), v) for v in (l, m, s))
    return (0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s,
            1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s,
            0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s)


def _from_oklab(lab):
    L, a, b = lab
    l = (L + 0.3963377774 * a + 0.2158037573 * b) ** 3
    m = (L - 0.1055613458 * a - 0.0638541728 * b) ** 3
    s = (L - 0.0894841775 * a - 1.2914855480 * b) ** 3
    rgb = (4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s,
           -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s,
           -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s)
    return tuple(min(1.0, max(0.0, _to_srgb(c))) for c in rgb)


def colour(text, base, accent):
    """0xAARRGGBB of a COLOUR as ThingIconShapes.kt writes it."""
    at = min([i for i, ch in enumerate(text) if ch in "-+*"] or [len(text)])
    start, rest = text[:at], text[at:]
    argb = {"base": base, "accent": accent, "white": 0xFFFFFFFF, "black": 0xFF000000}.get(start)
    if argb is None:
        argb = int(start.lstrip("#"), 16)
    a = (argb >> 24 & 255) / 255
    rgb = tuple((argb >> s & 255) / 255 for s in (16, 8, 0))
    for how, t in re.findall(r"([-+*])([0-9.]+)", rest):
        t = float(t)
        if how == "*":
            a = t
            continue
        target = (1.0, 1.0, 1.0) if how == "+" else (0.0, 0.0, 0.0)
        p, q = _oklab(rgb), _oklab(target)
        rgb = _from_oklab(tuple(x + (y - x) * t for x, y in zip(p, q)))
    q = lambda v: int(round(min(1.0, max(0.0, v)) * 255))
    return q(a) << 24 | q(rgb[0]) << 16 | q(rgb[1]) << 8 | q(rgb[2])


# ---- Shapes, as outlines ----------------------------------------------------

def _arc(cx, cy, rx, ry, a0, a1, steps):
    return [(cx + rx * math.cos(a0 + (a1 - a0) * i / steps), cy + ry * math.sin(a0 + (a1 - a0) * i / steps)) for i in range(steps + 1)]


def _line(x0, y0, x1, y1, width, round_ends):
    dx, dy = x1 - x0, y1 - y0
    length = math.hypot(dx, dy) or 1e-6
    dx, dy = dx / length, dy / length
    hw = width / 2
    nx, ny = -dy * hw, dx * hw
    if not round_ends:
        return [(x0 + nx, y0 + ny), (x1 + nx, y1 + ny), (x1 - nx, y1 - ny), (x0 - nx, y0 - ny)]
    a = math.atan2(ny, nx)
    return _arc(x1, y1, hw, hw, a, a - math.pi, ROUND_STEPS // 2) + _arc(x0, y0, hw, hw, a - math.pi, a - 2 * math.pi, ROUND_STEPS // 2)


def _round_rect(x, y, w, h, r):
    r = min(r, w / 2, h / 2)
    q = ROUND_STEPS // 4
    pts = []
    pts += _arc(x + w - r, y + r, r, r, -math.pi / 2, 0, q)
    pts += _arc(x + w - r, y + h - r, r, r, 0, math.pi / 2, q)
    pts += _arc(x + r, y + h - r, r, r, math.pi / 2, math.pi, q)
    pts += _arc(x + r, y + r, r, r, math.pi, 1.5 * math.pi, q)
    return pts


def _turn(pts, degrees, px, py):
    c, s = math.cos(math.radians(degrees)), math.sin(math.radians(degrees))
    return [(px + (x - px) * c - (y - py) * s, py + (x - px) * s + (y - py) * c) for x, y in pts]


def _path(words):
    pts, i, x, y = [], 0, 0.0, 0.0
    while i < len(words):
        kind = words[i]
        n = {"M": 2, "L": 2, "Q": 4, "C": 6}.get(kind, 0)
        v = [float(t) for t in words[i + 1:i + 1 + n]]
        if kind in "ML":
            x, y = v
            pts.append((x, y))
        elif kind == "Q":
            for k in range(1, CURVE_STEPS + 1):
                t = k / CURVE_STEPS
                pts.append(((1 - t) ** 2 * x + 2 * (1 - t) * t * v[0] + t * t * v[2],
                            (1 - t) ** 2 * y + 2 * (1 - t) * t * v[1] + t * t * v[3]))
            x, y = v[2], v[3]
        elif kind == "C":
            for k in range(1, CURVE_STEPS + 1):
                t = k / CURVE_STEPS
                u = 1 - t
                pts.append((u ** 3 * x + 3 * u * u * t * v[0] + 3 * u * t * t * v[2] + t ** 3 * v[4],
                            u ** 3 * y + 3 * u * u * t * v[1] + 3 * u * t * t * v[3] + t ** 3 * v[5]))
            x, y = v[4], v[5]
        i += 1 + n
    return pts


def outlines(steps, base, accent):
    """[(argb, [(x, y), ...]), ...]: an icon's steps as filled outlines, in order."""
    c = CUBE
    faces = {
        "top": [(c["cx"], c["top"]), (c["right"], c["mid"]), (c["cx"], c["mid"] * 2 - c["top"]), (c["left"], c["mid"])],
        "left": [(c["left"], c["mid"]), (c["cx"], c["mid"] * 2 - c["top"]), (c["cx"], c["bottom"]), (c["left"], c["low"])],
        "right": [(c["right"], c["mid"]), (c["cx"], c["mid"] * 2 - c["top"]), (c["cx"], c["bottom"]), (c["right"], c["low"])],
    }
    out = []
    for line in steps:
        w = line.split()
        col = lambda: colour(w[1], base, accent)
        f = lambda a, n: [float(t) for t in w[a:a + n]]
        if w[0] == "face":
            out.append((colour(w[2], base, accent), faces[w[1]]))
        elif w[0] == "side":
            t, k = float(w[1]), colour(w[2], base, accent)
            yl = c["mid"] + (c["low"] - c["mid"]) * t
            yc = (c["mid"] * 2 - c["top"]) + (c["bottom"] - (c["mid"] * 2 - c["top"])) * t
            out.append((k, _line(c["left"], yl, c["cx"], yc, CUBE_LINE, False)))
            out.append((k, _line(c["cx"], yc, c["right"], yl, CUBE_LINE, False)))
        elif w[0] == "line":
            width = CUBE_LINE * float(w[6][1:]) if w[6].startswith("L") else float(w[6])
            out.append((col(), _line(*f(2, 4), width, len(w) > 7 and w[7] == "round")))
        elif w[0] == "circle":
            x, y, r = f(2, 3)
            out.append((col(), _arc(x, y, r, r, 0, 2 * math.pi, ROUND_STEPS)[:-1]))
        elif w[0] == "oval":
            x, y, ow, oh = f(2, 4)
            out.append((col(), _arc(x + ow / 2, y + oh / 2, ow / 2, oh / 2, 0, 2 * math.pi, ROUND_STEPS)[:-1]))
        elif w[0] == "rect":
            x, y, rw, rh = f(2, 4)
            out.append((col(), [(x, y), (x + rw, y), (x + rw, y + rh), (x, y + rh)]))
        elif w[0] == "rrect":
            x, y, rw, rh, r = f(2, 5)
            pts = _round_rect(x, y, rw, rh, r)
            if len(w) > 7 and w[7] == "rot":
                pts = _turn(pts, *f(8, 3))
            out.append((col(), pts))
        elif w[0] == "path":
            out.append((col(), _path(w[2:])))
        else:
            raise SystemExit(f"gen_tables: an icon step it does not know: {line}")
    return out
