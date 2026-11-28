#!/usr/bin/env python3
"""Writes font_extra.h: 8x8 glyphs beyond Latin-1 for the game's own screens.

The game's font is font8x8 (third_party/font8x8, public domain): ASCII and
Latin-1. This adds, in the same style and made here (so under the game's
own license):

- Latin Extended-A (U+0100-017F) and the Romanian commas below (U+0218-021B):
  a letter of font8x8 with its mark put on by rule, capitals squeezed to
  make room as font8x8 itself does for Latin-1;
- Cyrillic for Russian, Ukrainian, Belarusian and Bulgarian (U+0401-0457,
  U+0490-0491): letters that look like Latin ones are those, the rest are
  drawn below; small letters are small capitals, as in most 8x8 fonts.

Usage: gen_font.py [--check]   (--check: fail if font_extra.h is not current)
"""
import os
import re
import sys
import unicodedata

HERE = os.path.dirname(os.path.abspath(__file__))
GAME = os.path.dirname(HERE)


def load(name):
    text = open(os.path.join(GAME, "third_party", "font8x8", name), encoding="utf-8", errors="replace").read()
    rows = [re.findall(r"0x([0-9A-Fa-f]{2})", m) for m in re.findall(r"\{([^{}]*)\}", text)]
    return [[int(x, 16) for x in r] for r in rows if len(r) == 8]


BASIC = load("font8x8_basic.h")
LATIN1 = load("font8x8_ext_latin.h")


def base(ch):
    """A glyph of font8x8 as 8 rows of bits, bit 0 the leftmost pixel."""
    c = ord(ch)
    if c < 128:
        return list(BASIC[c])
    if 0xA0 <= c <= 0xFF:
        return list(LATIN1[c - 0xA0])
    raise KeyError(ch)


def art(*lines):
    assert len(lines) == 8 and all(len(l) == 8 for l in lines), lines
    return [sum(1 << x for x in range(8) if l[x] == "#") for l in lines]


def ink(g):
    return [y for y in range(8) if g[y]]


def mirror(g):
    """Left to right, within the seven columns a letter uses."""
    out = []
    for row in g:
        out.append(sum(1 << (6 - x) for x in range(7) if row >> x & 1))
    left = min((x for row in out for x in range(8) if row >> x & 1), default=0)
    return [row >> left for row in out]


def squeeze(g, top, bottom):
    """The glyph's ink fitted into rows top..bottom, dropping rows that repeat."""
    rows = [g[y] for y in range(min(ink(g)), max(ink(g)) + 1)] if ink(g) else []
    want = bottom - top + 1
    while len(rows) > want:
        # A row equal to the one above it (a stem) is the least missed; else the second from the top.
        same = [i for i in range(1, len(rows)) if rows[i] == rows[i - 1]]
        mid = len(rows) / 2
        drop = min(same, key=lambda i: abs(i - mid)) if same else 1
        del rows[drop]
    out = [0] * 8
    start = bottom - len(rows) + 1
    for i, r in enumerate(rows):
        out[start + i] = r
    return out


def center(g):
    cols = [x for row in g for x in range(8) if row >> x & 1]
    return (min(cols) + max(cols)) // 2 if cols else 3


def put(g, y, pattern, cx):
    """ORs a mark's row (a string, its middle at cx) into row y."""
    start = cx - (len(pattern) - 1) // 2
    start = max(0, min(8 - len(pattern), start))
    for i, p in enumerate(pattern):
        if p == "#":
            g[y] |= 1 << (start + i)


# Marks above, as rows from the top down (at most two).
ABOVE = {
    0x0300: ["#.", ".#"], 0x0301: [".#", "#."], 0x0302: [".#.", "#.#"], 0x0303: [".#.#", "#.#."],
    0x0304: ["####"], 0x0306: ["#..#", ".##."], 0x0307: ["##"], 0x0308: ["#..#"],
    0x030A: [".#.", "#.#"], 0x030B: [".#.#", "#.#."], 0x030C: ["#.#", ".#."],
}


def with_mark(ch, mark):
    g = base(ch)
    cx = center(g)
    if mark in ABOVE:
        rows = ABOVE[mark]
        if ch in "dlLt" and mark == 0x030C:  # the caron of these is an apostrophe beside them
            g = [r & 0x3F for r in g]
            g[0] |= 1 << 6
            g[1] |= 1 << 5
            return g
        if ch in "ij":
            g = base("ı") if ch == "i" else [0, 0] + base("j")[2:]
        top = min(ink(g))
        if top < len(rows) + (1 if len(rows) == 1 and top >= 2 else 0):
            g = squeeze(g, 2, max(ink(g)))
        for i, r in enumerate(rows):
            put(g, i + (2 - len(rows) if min(ink(g)) > 2 else 0), r, center(g))
        return g
    if mark in (0x0327, 0x0326):  # cedilla, comma below: under the letter, which stays whole
        low = max(ink(g))
        if low <= 5:
            put(g, 6, ".#", cx)
            put(g, 7, "##" if mark == 0x0327 else "#.", cx)
        else:
            put(g, 7, "##" if mark == 0x0327 else ".#", cx)
        return g
    if mark == 0x0328:  # ogonek: a hook at the bottom right
        g = squeeze(g, min(ink(g)), 6) if max(ink(g)) > 6 else g
        right = max(x for x in range(8) if g[max(ink(g))] >> x & 1)
        g[7] |= 3 << max(0, min(6, right - 1))
        return g
    raise KeyError(hex(mark))


def stroke(ch, y, pattern, cx=None):
    g = base(ch)
    put(g, y, pattern, center(g) if cx is None else cx)
    return g


DOTLESS_I = art("........", "........", ".###....", "..##....", "..##....", "..##....", ".####...", "........")

HAND = {
    "ı": DOTLESS_I,
    "Đ": art("####....", ".##.##..", ".##..##.", "####.##.", ".##..##.", ".##.##..", "####....", "........"),  # Đ
    "đ": art("....##..", "..####..", "....##..", ".#####..", "##..##..", "##..##..", ".###.##.", "........"),  # đ
    "Ł": art("####....", ".##.....", ".##.#...", ".###....", "###...#.", ".##..##.", "#######.", "........"),  # Ł
    "ł": art(".###....", "..##....", "..##.#..", "..###...", ".###....", "..##....", ".####...", "........"),  # ł
    "Ħ": art("##..##..", "######..", "##..##..", "######..", "##..##..", "##..##..", "##..##..", "........"),  # Ħ
    "ħ": art("###.....", "####....", ".##.....", ".##.##..", ".###.##.", ".##..##.", "###..##.", "........"),  # ħ
    "Œ": art(".######.", "##.##...", "##.##...", "##.####.", "##.##...", "##.##...", ".######.", "........"),  # Œ
    "œ": art("........", "........", ".##.##..", "#..#..#.", "#..####.", "#..#....", ".##.###.", "........"),  # œ
    # Cyrillic capitals with no Latin look-alike.
    "Б": art("######..", "##......", "##......", "#####...", "##..##..", "##..##..", "#####...", "........"),  # Б
    "Г": art("######..", "##......", "##......", "##......", "##......", "##......", "##......", "........"),  # Г
    "Д": art("..####..", ".##.##..", ".##.##..", ".##.##..", ".##.##..", ".##.##..", "#######.", "##...##."),  # Д
    "Ж": art("##.#.##.", "##.#.##.", ".#####..", "..###...", ".#####..", "##.#.##.", "##.#.##.", "........"),  # Ж
    "З": art(".####...", "##..##..", "....##..", "..###...", "....##..", "##..##..", ".####...", "........"),  # З
    "Л": art("..#####.", ".##..##.", ".##..##.", ".##..##.", ".##..##.", ".##..##.", "##...##.", "........"),  # Л
    "П": art("######..", "##..##..", "##..##..", "##..##..", "##..##..", "##..##..", "##..##..", "........"),  # П
    "У": art("##..##..", "##..##..", "##..##..", ".#####..", "....##..", "...##...", ".###....", "........"),  # У
    "Ф": art("...#....", ".#####..", "##.#.##.", "##.#.##.", ".#####..", "...#....", "...#....", "........"),  # Ф
    "Ц": art("##..##..", "##..##..", "##..##..", "##..##..", "##..##..", "##..##..", "#######.", "......#."),  # Ц
    "Ч": art("##..##..", "##..##..", "##..##..", ".#####..", "....##..", "....##..", "....##..", "........"),  # Ч
    "Ш": art("##.#.##.", "##.#.##.", "##.#.##.", "##.#.##.", "##.#.##.", "##.#.##.", "#######.", "........"),  # Ш
    "Щ": art("##.#.#..", "##.#.#..", "##.#.#..", "##.#.#..", "##.#.#..", "##.#.#..", "#######.", "......#."),  # Щ
    "Ъ": art("###.....", ".##.....", ".##.....", ".####...", ".##.##..", ".##.##..", ".####...", "........"),  # Ъ
    "Ы": art("##...##.", "##...##.", "##...##.", "####.##.", "##.#.##.", "##.#.##.", "####.##.", "........"),  # Ы
    "Ь": art("##......", "##......", "##......", "#####...", "##..##..", "##..##..", "#####...", "........"),  # Ь
    "Э": art(".####...", "##..##..", "....##..", "..####..", "....##..", "##..##..", ".####...", "........"),  # Э
    "Ю": art("##..##..", "##.#..#.", "##.#..#.", "####..#.", "##.#..#.", "##.#..#.", "##..##..", "........"),  # Ю
    "Ґ": art(".....#..", "######..", "##......", "##......", "##......", "##......", "##......", "........"),  # Ґ
    "б": art("..####..", ".##.....", ".#####..", ".##..##.", ".##..##.", ".##..##.", "..####..", "........"),  # б
}

LATIN_LIKE = {  # Cyrillic that is a Latin letter's shape
    "А": "A", "В": "B", "Е": "E", "К": "K", "М": "M", "Н": "H", "О": "O",
    "Р": "P", "С": "C", "Т": "T", "Х": "X", "І": "I", "Ј": "J", "Ѕ": "S",
    "а": "a", "е": "e", "о": "o", "р": "p", "с": "c", "у": "y", "х": "x",
    "і": "i", "ј": "j", "ѕ": "s",
}


def cyrillic(ch):
    if ch in HAND:
        return HAND[ch]
    if ch in LATIN_LIKE:
        return base(LATIN_LIKE[ch])
    if ch == "И":  # И
        return mirror(base("N"))
    if ch == "Я":  # Я
        return mirror(base("R"))
    if ch == "Є":  # Є
        return mirror(HAND["Э"])
    if ch == "Й":  # Й
        g = squeeze(cyrillic("И"), 2, 6)
        put(g, 0, "#..#", center(g))
        put(g, 1, ".##.", center(g))
        return g
    if ch == "Ў":  # Ў
        g = squeeze(cyrillic("У"), 2, 6)
        put(g, 0, "#..#", center(g))
        put(g, 1, ".##.", center(g))
        return g
    if ch == "Ё":  # Ё
        return base("Ë")
    if ch == "ё":  # ё
        return base("ë")
    if ch == "Ї":  # Ї
        return base("Ï")
    if ch == "ї":  # ї
        return base("ï")
    if ch == "й":  # й
        g = squeeze(cyrillic("И"), 3, 6)
        put(g, 0, "#..#", center(g))
        put(g, 1, ".##.", center(g))
        return g
    if ch == "ў":  # ў
        g = base("y")
        put(g, 0, "#..#", center(g))
        put(g, 1, ".##.", center(g))
        return g
    upper = ch.upper()
    if upper != ch:  # a small letter: its capital, smaller
        g = cyrillic(upper)
        low = max(ink(g))
        return squeeze(g, 2, 6 if low <= 6 else 7)
    raise KeyError(ch)


def glyphs():
    out = {}
    for c in list(range(0x0100, 0x0180)) + [0x0218, 0x0219, 0x021A, 0x021B]:
        ch = chr(c)
        if ch in HAND:
            out[c] = HAND[ch]
            continue
        d = unicodedata.decomposition(ch).split()
        if len(d) == 2 and not d[0].startswith("<"):
            b, m = chr(int(d[0], 16)), int(d[1], 16)
            try:
                out[c] = with_mark(b, m)
                continue
            except KeyError:
                pass
        # The few left (IJ, ĸ, ŉ, Ŋ, Ŧ, ſ...): the nearest plain letter rather than nothing.
        near = {"Ĳ": "I", "ĳ": "i", "ĸ": "k", "Ŀ": "L", "ŀ": "l", "ŉ": "n", "Ŋ": "N",
                "ŋ": "n", "Ŧ": "T", "ŧ": "t", "ſ": "f"}.get(ch)
        if near:
            out[c] = base(near)
    for c in list(range(0x0401, 0x0458)) + [0x045E, 0x0490, 0x0491]:
        try:
            out[c] = cyrillic(chr(c))
        except KeyError:
            pass
    return out


def render():
    g = glyphs()
    lines = ["/* Generated by tools/gen_font.py: do not edit. 8x8 glyphs beyond Latin-1 for the",
             " * game's own screens (screens.c): Latin Extended-A and Cyrillic, in the style of",
             " * font8x8. Each is 8 rows, bit 0 the leftmost pixel, as in font8x8. */",
             "#define FONT_EXTRA %d" % len(g),
             "static const uint16_t font_extra_codes[FONT_EXTRA] = {"]
    codes = sorted(g)
    for i in range(0, len(codes), 12):
        lines.append("    " + ", ".join("0x%04X" % c for c in codes[i:i + 12]) + ",")
    lines.append("};")
    lines.append("static const uint8_t font_extra_rows[FONT_EXTRA][8] = {")
    for c in codes:
        lines.append("    {" + ", ".join("0x%02X" % r for r in g[c]) + "}, /* U+%04X */" % c)
    lines.append("};")
    return "\n".join(lines) + "\n"


def main():
    path = os.path.join(GAME, "font_extra.h")
    text = render()
    if "--check" in sys.argv:
        if not os.path.exists(path) or open(path, encoding="utf-8").read() != text:
            print("gen_font.py: font_extra.h is not current: run game/tools/gen_font.py", file=sys.stderr)
            return 1
        return 0
    if "--show" in sys.argv:  # the glyphs as text, to look at
        g = glyphs()
        for c in sorted(g):
            print("U+%04X %s" % (c, chr(c)))
            for row in g[c]:
                print("  " + "".join("#" if row >> x & 1 else "." for x in range(8)))
        return 0
    open(path, "w", encoding="utf-8").write(text)
    print("Wrote %s (%d glyphs)" % (path, text.count("/* U+")))
    return 0


if __name__ == "__main__":
    sys.exit(main())
