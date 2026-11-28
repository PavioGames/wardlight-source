#!/bin/sh
# The free geography (terrain 2) seen from above, as a picture
# (tools/terrain_map.c): the sea, the rivers and lakes, the beaches, the
# grass by its height and the stone of the ranges, centred on the start.
#
#   tools/terrain_map.sh <out.png> [seed] [blocks across] [pixels across]
#
# (4096 blocks and 1024 pixels by default.) Needs ImageMagick's convert for
# the PNG; without it the picture stays as PPM beside it.
set -eu
here=$(cd "$(dirname "$0")/.." && pwd)
out=$1
mkdir -p "$here/out"
[ -f "$here/out/lua.o" ] && [ -f "$here/out/wasm3.o" ] || "$here/build.sh" > /dev/null
gcc -O2 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -o "$here/out/terrain-map" "$here/tools/terrain_map.c" \
    "$here/out/lua.o" "$here/out/wasm3.o" -lm -pthread
"$here/out/terrain-map" "${out%.png}.ppm" "${2:-7}" "${3:-4096}" "${4:-1024}"
if command -v convert > /dev/null; then convert "${out%.png}.ppm" "$out" && rm "${out%.png}.ppm"; fi
