#!/bin/sh
# Measures what drawing the world costs: a 24 x 24 world with caves dug
# under the start (WARDLIGHT_TEST_CAVES), by day and by night, looking at
# the ground, at the horizon and at the sky, and from inside a cave. For
# each, the benchmark turns the player around once (every direction), with
# the benchmark's line (tools/headless.c, a software renderer: the
# times are this machine's, the triangles and draw calls are the phone's
# too) and a picture of the last frame (or of the frames listed in SHOTS,
# "25,50,...": the player turns once over FRAMES, 200 by default).
#
#   tools/draw_bench.sh <out dir> [width height]
#
# TIMES="day" and LOOKS="ground cave" measure only those. CAVES="test"
# (the default) digs caves under the start for the test; "real" takes the
# world's own caves, as the seed makes them; "none", no caves dug.
# TERRAIN=2 measures the free geography, a new world's in the game (384
# high, the sea at 128); 1, the default, the first terrain, as measured
# before.
# WARDLIGHT_BENCH_COLETORS=4 puts a pack of Coletors in front of the camera
# (two running); WARDLIGHT_BENCH_TOWER=100 a lit beacon tower 100 blocks
# along +x (drawn from afar past the view's reach).
# WARDLIGHT_BENCH_CARVED=1 a wall 16 x 6 carved at 16 before the camera,
# each block its own relief (=2: the same relief on all).
#
# Prints one table line per view; the pictures go in <out dir> as PNG
# (ImageMagick's convert) or PPM (always with KEEP_PPM=1).
set -eu
here=$(cd "$(dirname "$0")/.." && pwd)
dir=$1
w=${2:-720}
h=${3:-360}
mkdir -p "$dir"
caves="WARDLIGHT_TEST_CAVES=0"
terrain="WARDLIGHT_TEST_TERRAIN=${TERRAIN:-1}"
[ "${CAVES:-test}" = test ] || caves=""
[ -x "$here/out/blocks-headless" ] || "$here/build.sh" > /dev/null
printf '%-14s %9s %6s %6s %6s %6s %6s %6s %7s %6s\n' view triangles draws chunks fps ms rules mesh terrain worst
for time in ${TIMES:-day night}; do
    t=0.5
    [ $time = night ] && t=0.0
    for look in ${LOOKS:-ground horizon sky cave}; do
        pitch=-0.1
        extra=""
        case $look in
            ground) pitch=-1.2 ;;
            sky) pitch=1.2 ;;
            cave) extra="WARDLIGHT_TEST_IN_CAVE=1" ;;
        esac
        name=$time-$look
        env EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 WARDLIGHT_BENCH=1 WARDLIGHT_CHUNKS=24 \
            $caves $terrain WARDLIGHT_TIME=$t WARDLIGHT_TIME_LOCK=$t $extra ${GRAPHICS:+WARDLIGHT_GRAPHICS=$GRAPHICS} \
            WARDLIGHT_BENCH_PITCH=$pitch HEADLESS_SHOT="$dir/$name.ppm" HEADLESS_SHOT_FRAMES="${SHOTS:-200}" \
            timeout 300 "$here/out/blocks-headless" "$w" "$h" 0 ${FRAMES:-200} > "$dir/$name.log" 2>&1 || {
            cat "$dir/$name.log"
            exit 1
        }
        line=$(grep '^bench: [0-9]* frames' "$dir/$name.log")
        parts=$(grep '^bench: rules' "$dir/$name.log")
        fps=$(echo "$line" | sed 's/.*: \([0-9.]*\) fps, \([0-9.]*\) ms\/frame.*/\1 \2/')
        echo "$parts" | sed 's/bench: rules \([0-9.]*\) ms, meshing \([0-9.]*\) ms, drawing handed over \([0-9.]*\) ms (the terrain \([0-9.]*\) of it), GPU \([0-9.]*\) ms; worst frame \([0-9.]*\) ms; \([0-9]*\) triangles, \([0-9]*\) draw calls, \([0-9]*\) chunks/\1 \2 \3 \4 \5 \6 \7 \8 \9/' |
            { read rules mesh issue terrain gpu worst tris draws chunks
              set -- $fps
              printf '%-14s %9s %6s %6s %6s %6s %6s %6s %7s %6s\n' "$name" "$tris" "$draws" "$chunks" "$1" "$2" "$rules" "$mesh" "$terrain" "$worst"; }
        if [ -z "${KEEP_PPM:-}" ] && command -v convert > /dev/null; then
            for shot in "$dir/$name"-*.ppm; do convert "$shot" "${shot%.ppm}.png" && rm "$shot"; done
        fi
    done
done
