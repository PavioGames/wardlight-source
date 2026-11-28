#!/usr/bin/env python3
"""Turns a Blockbench model (free format, meshes) into a C table of triangles
for the game: game/coletor_model.h from assets/art/models/coletor.bbmodel.

Each mesh's vertices are turned by its rotation (degrees, X then Y then Z)
round its origin; the whole is scaled to HEIGHT blocks tall, its feet at
y 0, its middle across x and z at 0, its head toward -z (where the game's
creatures look at yaw 0). Faces are cut into triangles from their first
corner. Each triangle keeps its mesh's number (the part: a leg, the body,
the head), for the drawing to move the legs.

Usage: bbmodel.py <model.bbmodel> <out.h> [height in blocks]"""
import json
import math
import sys

def turned(v, rot):
    x, y, z = v
    ax, ay, az = (math.radians(a) for a in rot)
    y, z = y * math.cos(ax) - z * math.sin(ax), y * math.sin(ax) + z * math.cos(ax)
    x, z = x * math.cos(ay) + z * math.sin(ay), -x * math.sin(ay) + z * math.cos(ay)
    x, y = x * math.cos(az) - y * math.sin(az), x * math.sin(az) + y * math.cos(az)
    return (x, y, z)

def main():
    src, out = sys.argv[1], sys.argv[2]
    height = float(sys.argv[3]) if len(sys.argv) > 3 else 2.0
    model = json.load(open(src))
    tris = []  # (part, three corners)
    for part, e in enumerate(model["elements"]):
        if e.get("type") != "mesh":
            continue
        o = e.get("origin", [0, 0, 0])
        rot = e.get("rotation", [0, 0, 0])
        at = {k: tuple(t + oo for t, oo in zip(turned(v, rot), o)) for k, v in e["vertices"].items()}
        for f in e["faces"].values():
            corners = [at[k] for k in f["vertices"]]
            if len(corners) == 4:  # Blockbench keeps a quad's corners in no ring order: put them round
                c = [sum(p[k] for p in corners) / 4 for k in range(3)]
                a, b = corners[0], corners[1]
                n = [(a[1] - c[1]) * (b[2] - c[2]) - (a[2] - c[2]) * (b[1] - c[1]),
                     (a[2] - c[2]) * (b[0] - c[0]) - (a[0] - c[0]) * (b[2] - c[2]),
                     (a[0] - c[0]) * (b[1] - c[1]) - (a[1] - c[1]) * (b[0] - c[0])]
                ref = [a[k] - c[k] for k in range(3)]
                side = [n[1] * ref[2] - n[2] * ref[1], n[2] * ref[0] - n[0] * ref[2], n[0] * ref[1] - n[1] * ref[0]]
                def angle(p):
                    d = [p[k] - c[k] for k in range(3)]
                    return math.atan2(sum(d[k] * side[k] for k in range(3)), sum(d[k] * ref[k] for k in range(3)))
                corners.sort(key=angle)
            for k in range(1, len(corners) - 1):
                tris.append((part, corners[0], corners[k], corners[k + 1]))
    pts = [p for t in tris for p in t[1:]]
    lo = [min(p[k] for p in pts) for k in range(3)]
    hi = [max(p[k] for p in pts) for k in range(3)]
    scale = height / (hi[1] - lo[1])
    mid = [(lo[k] + hi[k]) / 2 for k in range(3)]
    def place(p):
        return ((p[0] - mid[0]) * scale, (p[1] - lo[1]) * scale, (p[2] - mid[2]) * scale)
    size = [(hi[k] - lo[k]) * scale for k in range(3)]
    with open(out, "w") as f:
        f.write("/* Wardlight: the Coletor's body, from %s (game/tools/bbmodel.py; do not edit).\n" % src.split("/")[-1])
        f.write(" * %d triangles in blocks, %.2f wide, %.2f tall, %.2f long, the feet at y 0 and\n" % (len(tris), size[0], size[1], size[2]))
        f.write(" * the head toward -z; each its part (the model's mesh) and its corners. */\n")
        f.write("#define COLETOR_TRIS %d\n" % len(tris))
        f.write("#define COLETOR_PARTS %d\n" % len(model["elements"]))
        f.write("#define COLETOR_WIDTH %.3ff\n#define COLETOR_HEIGHT %.3ff\n#define COLETOR_LENGTH %.3ff\n" % tuple(size))
        f.write("static const struct { unsigned char part; float at[3][3]; } coletor_tris[COLETOR_TRIS] = {\n")
        for part, a, b, c in tris:
            f.write("    {%d, {%s}},\n" % (part, ", ".join("{%.4ff, %.4ff, %.4ff}" % place(p) for p in (a, b, c))))
        f.write("};\n")

if __name__ == "__main__":
    main()
