#!/bin/sh
# Checks that drawing faces of whole cubes as rectangles (mesh.c,
# merged_out) changes nothing on the screen: the benchmark's turn
# (tools/draw_bench.sh's views) is pictured at eight directions with faces
# merged (as the game plays) and with every face apart (WARDLIGHT_MERGE=0),
# and the pictures must be the same but for rounding: a colour may be off
# by 2 in 255 anywhere (the light across a long face rounds a hair
# differently), and by more at 1 pixel in 4000 (about 1 in 10000 seen), on the edges of faces
# (a texel next to it; where three faces meet, a crack one pixel wide
# that faces one by one have too, in other places).
#
#   tools/merge_check.sh <out dir>
#
# TIMES and LOOKS as tools/draw_bench.sh's (test.sh checks a few).
set -eu
here=$(cd "$(dirname "$0")/.." && pwd)
dir=$1
mkdir -p "$dir/on" "$dir/off"
f=${FRAMES:-200}
shots=$((f / 8)),$((f / 4)),$((f * 3 / 8)),$((f / 2)),$((f * 5 / 8)),$((f * 3 / 4)),$((f * 7 / 8)),$f
KEEP_PPM=1 SHOTS=$shots "$here/tools/draw_bench.sh" "$dir/on" > /dev/null
WARDLIGHT_MERGE=0 KEEP_PPM=1 SHOTS=$shots "$here/tools/draw_bench.sh" "$dir/off" > /dev/null
python3 - "$dir" <<'PY'
import glob, os, sys
d = sys.argv[1]
bad = 0
def pixels(path):
    head, rest = open(path, 'rb').read().split(b'\n', 1)
    size, rest = rest.split(b'\n', 1)
    _, data = rest.split(b'\n', 1)
    return data
for on in sorted(glob.glob(d + '/on/*.ppm')):
    a, b = pixels(on), pixels(d + '/off/' + os.path.basename(on))
    if len(a) != len(b):
        print('merge_check: %s is not the same size' % os.path.basename(on), file=sys.stderr)
        bad = 1
        continue
    far = sum(1 for i in range(0, len(a), 3) if a[i:i + 3] != b[i:i + 3] and max(abs(a[i] - b[i]), abs(a[i + 1] - b[i + 1]), abs(a[i + 2] - b[i + 2])) > 2)
    if far * 4000 > len(a) // 3:
        print('merge_check: %s differs at %d pixels' % (os.path.basename(on), far), file=sys.stderr)
        bad = 1
if not bad:
    print('merge_check: the same with faces merged and apart')
sys.exit(bad)
PY
