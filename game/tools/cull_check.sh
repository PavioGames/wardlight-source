#!/bin/sh
# Checks that leaving out what cannot be seen changes nothing on the
# screen: the benchmark's turn (tools/draw_bench.sh's views) is pictured at
# eight directions with culling (as the game plays) and with every chunk
# within the fog drawn (WARDLIGHT_CULL=-1), and the pictures must be the
# same to the pixel. Faces are drawn apart (WARDLIGHT_MERGE=0): where
# three faces of a rectangle meet a crack a pixel wide can show what is
# behind, and culling may have left that out (tools/merge_check.sh checks
# the rectangles).
#
#   tools/cull_check.sh <out dir>
#
# TIMES and LOOKS as tools/draw_bench.sh's (test.sh checks a few).
set -eu
here=$(cd "$(dirname "$0")/.." && pwd)
dir=$1
mkdir -p "$dir/on" "$dir/off"
f=${FRAMES:-200}
shots=$((f / 8)),$((f / 4)),$((f * 3 / 8)),$((f / 2)),$((f * 5 / 8)),$((f * 3 / 4)),$((f * 7 / 8)),$f
WARDLIGHT_MERGE=0 KEEP_PPM=1 SHOTS=$shots "$here/tools/draw_bench.sh" "$dir/on" > /dev/null
WARDLIGHT_MERGE=0 WARDLIGHT_CULL=-1 KEEP_PPM=1 SHOTS=$shots "$here/tools/draw_bench.sh" "$dir/off" > /dev/null
bad=0
for f in "$dir/on"/*.ppm; do
    [ -f "$f" ] || continue
    if ! cmp -s "$f" "$dir/off/$(basename "$f")"; then
        echo "cull_check: $(basename "$f") differs" >&2
        bad=1
    fi
done
[ $bad = 0 ] && echo "cull_check: the same with culling and without"
exit $bad
