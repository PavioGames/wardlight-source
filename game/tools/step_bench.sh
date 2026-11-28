#!/bin/sh
# Divides the rules' step by part (prof.c), as draw_bench.sh divides a
# frame: a few worlds, from one player by day to a full server by night
# with every Lamp-post, each run twice. With no screen and no network: the
# times are this machine's (on the M12, about four to five times as many);
# the counts are any machine's.
#
#   tools/step_bench.sh [scene ...]
#
# Scenes: alone, alone-night, alone-posts, eight, server, crowd (default:
# all); posts-top and server-top (every Lamp-post at 128 blocks, 8 in the
# build mode), thousand (1000 Lamp-posts at 16);
# today, today-alone and today-host (what came in on 22/11: people by the
# Lamp-posts over three days, the laboratory as a base, the build mode);
# caves, caves-eight (players in caves, at night), geography and
# caves-geography (8 on the terrain 2, 384 high, on it and in its caves);
# society, society-host, society-night (64 Lamp-posts with 8 people
# each, three days; the night one with its creatures),
# society-full and society-server (1000 Lamp-posts and 4000 people, the
# society's most, alone and with 32 players); fires, fires-server (4
# campfires by each player) and blaze, blaze-host (a wooden house on fire,
# the fire spreading as laws_fire_spreads would let it; blaze-all, the
# whole house alight at once). Settings as in tools/step_bench.c (BENCH_STEPS and so on) pass
# through. RUNS (2) is how many times each.
set -eu
here=$(cd "$(dirname "$0")/.." && pwd)
mkdir -p "$here/out"
[ -f "$here/out/lua.o" ] && [ -f "$here/out/wasm3.o" ] || "$here/build.sh" > /dev/null
# BENCH_MOST: a build with room for that many Lamp-posts (the game's is 1024).
gcc -O2 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function ${BENCH_MOST:+-DLAMPPOSTS_MOST=$BENCH_MOST} \
    -o "$here/out/step-bench" "$here/tools/step_bench.c" "$here/out/lua.o" "$here/out/wasm3.o" -lm -pthread
scene() {
    case $1 in
        alone) echo "BENCH_PLAYERS=1" ;;
        alone-night) echo "BENCH_PLAYERS=1 BENCH_NIGHT=1" ;;
        alone-posts) echo "BENCH_PLAYERS=1 BENCH_NIGHT=1 BENCH_LAMPPOSTS=256 BENCH_LIT=4" ;;
        eight) echo "BENCH_PLAYERS=8 BENCH_TOGETHER=1 BENCH_NIGHT=1 BENCH_LAMPPOSTS=32 BENCH_LIT=2" ;;
        server) echo "BENCH_PLAYERS=32 BENCH_NIGHT=1 BENCH_LAMPPOSTS=256 BENCH_LIT=4 BENCH_CHUNKS=24" ;;
        posts-top) echo "BENCH_PLAYERS=1 BENCH_NIGHT=1 BENCH_LAMPPOSTS=256 BENCH_POST_LEVEL=4 BENCH_LIT=4 BENCH_CHUNKS=24" ;;
        server-top) echo "BENCH_PLAYERS=32 BENCH_NIGHT=1 BENCH_LAMPPOSTS=256 BENCH_POST_LEVEL=4 BENCH_LIT=4 BENCH_CHUNKS=24 BENCH_BUILD=8" ;;
        thousand) echo "BENCH_PLAYERS=32 BENCH_NIGHT=1 BENCH_LAMPPOSTS=1000 BENCH_POST_LEVEL=0 BENCH_LIT=4 BENCH_CHUNKS=24" ;;
        today) echo "BENCH_PLAYERS=32 BENCH_LAMPPOSTS=256 BENCH_POST_LEVEL=2 BENCH_LIT=4 BENCH_CHUNKS=24 BENCH_BUILD=8 BENCH_LAB=8 BENCH_DAY_SECONDS=20 BENCH_STEPS=3600" ;;
        today-alone) echo "BENCH_PLAYERS=1 BENCH_LAMPPOSTS=64 BENCH_POST_LEVEL=2 BENCH_LIT=4 BENCH_DAY_SECONDS=20 BENCH_STEPS=3600" ;;
        today-host) echo "BENCH_PLAYERS=4 BENCH_TOGETHER=1 BENCH_LAMPPOSTS=64 BENCH_POST_LEVEL=2 BENCH_LIT=4 BENCH_BUILD=1 BENCH_LAB=1 BENCH_DAY_SECONDS=20 BENCH_STEPS=3600" ;;
        caves) echo "BENCH_PLAYERS=1 BENCH_NIGHT=1 BENCH_CAVES=1" ;;
        caves-eight) echo "BENCH_PLAYERS=8 BENCH_NIGHT=1 BENCH_CAVES=1 BENCH_LAMPPOSTS=32 BENCH_LIT=2" ;;
        caves-geography) echo "WARDLIGHT_TEST_TERRAIN=2 WARDLIGHT_TEST_HEIGHT=384 BENCH_PLAYERS=8 BENCH_NIGHT=1 BENCH_CAVES=1 BENCH_CHUNKS=24" ;;
        geography) echo "WARDLIGHT_TEST_TERRAIN=2 WARDLIGHT_TEST_HEIGHT=384 BENCH_PLAYERS=8 BENCH_NIGHT=1 BENCH_CHUNKS=24" ;;
        society) echo "BENCH_PLAYERS=1 BENCH_LAMPPOSTS=64 BENCH_POST_LEVEL=3 BENCH_PEOPLE=8 BENCH_DAY_SECONDS=20 BENCH_STEPS=3600" ;;
        society-host) echo "BENCH_PLAYERS=4 BENCH_TOGETHER=1 BENCH_LAMPPOSTS=64 BENCH_POST_LEVEL=3 BENCH_PEOPLE=8 BENCH_DAY_SECONDS=20 BENCH_STEPS=3600" ;;
        society-night) echo "BENCH_PLAYERS=4 BENCH_TOGETHER=1 BENCH_NIGHT=1 BENCH_LAMPPOSTS=64 BENCH_POST_LEVEL=3 BENCH_PEOPLE=8 BENCH_DAY_SECONDS=20 BENCH_STEPS=3600" ;;
        society-full) echo "BENCH_PLAYERS=1 BENCH_LAMPPOSTS=1000 BENCH_POST_LEVEL=0 BENCH_PEOPLE=4 BENCH_CHUNKS=24 BENCH_DAY_SECONDS=20 BENCH_STEPS=3600" ;;
        society-server) echo "BENCH_PLAYERS=32 BENCH_LAMPPOSTS=1000 BENCH_POST_LEVEL=0 BENCH_PEOPLE=4 BENCH_CHUNKS=24 BENCH_DAY_SECONDS=20 BENCH_STEPS=3600" ;;
        fires) echo "BENCH_PLAYERS=4 BENCH_TOGETHER=1 BENCH_FIRES=4" ;;
        fires-server) echo "BENCH_PLAYERS=32 BENCH_FIRES=4 BENCH_CHUNKS=24" ;;
        blaze) echo "BENCH_PLAYERS=1 BENCH_BLAZE=1 BENCH_STEPS=3600" ;;
        blaze-all) echo "BENCH_PLAYERS=1 BENCH_BLAZE=2 BENCH_STEPS=3600" ;;
        blaze-host) echo "BENCH_PLAYERS=4 BENCH_TOGETHER=1 BENCH_BLAZE=1 BENCH_FIRES=2 BENCH_STEPS=3600" ;;
        mods) echo "BENCH_PLAYERS=1 WARDLIGHT_MODS=$mods" ;;
        mods-eight) echo "BENCH_PLAYERS=8 BENCH_TOGETHER=1 BENCH_NIGHT=1 WARDLIGHT_MODS=$mods" ;;
        crowd) echo "BENCH_PLAYERS=128 BENCH_NIGHT=1 BENCH_LAMPPOSTS=256 BENCH_LIT=4 BENCH_CHUNKS=32 BENCH_STEPS=600" ;;
        *) echo "step_bench.sh: no scene $1" >&2; exit 1 ;;
    esac
}
# The scenes mods and mods-eight load the repository's example mods (Lua
# and WebAssembly).
mods=$(mktemp -d)
ln -s "$here/../mods/example" "$here/../mods/example-wasm" "$mods/"
trap 'rm -rf "$mods"' EXIT
for name in ${*:-alone alone-night alone-posts eight server crowd}; do
    settings=$(scene "$name")
    run=1
    while [ $run -le "${RUNS:-2}" ]; do
        log=$(env $settings "$here/out/step-bench" | grep '^step-bench:' | sed 's/^step-bench: //')
        echo "== $name ($run): $(echo "$log" | sed -n 1p)"
        echo "$log" | sed -n '2,$p' | sed 's/^/   /'
        run=$((run + 1))
    done
done
