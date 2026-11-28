#!/bin/sh
# Walks through the world with no screen (tools/world_bench.c): the columns
# made as they come into sight and what each took, the world's blocks in
# memory, the rules' step there. Each scene once (the counts do not change;
# the times are this machine's, about five times as many on the M12).
#
#   tools/world_bench.sh [scene ...]
#
# Scenes: first (the terrain of today, 48 high), first-tall (the same at
# 384), geography (terrain 2, 384, the sea at 128), geography-ride (the
# same at 12 blocks a second), geography-cut2 (at the phone's cut 2: far
# columns put away, 96 blocks seen), geography-night (default: all).
# Settings as in tools/world_bench.c pass through.
set -eu
here=$(cd "$(dirname "$0")/.." && pwd)
mkdir -p "$here/out"
[ -f "$here/out/lua.o" ] && [ -f "$here/out/wasm3.o" ] || "$here/build.sh" > /dev/null
gcc -O2 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function \
    -o "$here/out/world-bench" "$here/tools/world_bench.c" "$here/out/lua.o" "$here/out/wasm3.o" -lm -pthread
scene() {
    case $1 in
        first) echo "BENCH_SEED=7" ;;
        first-tall) echo "WARDLIGHT_TEST_HEIGHT=384" ;;
        geography) echo "WARDLIGHT_TEST_TERRAIN=2 WARDLIGHT_TEST_HEIGHT=384" ;;
        geography-ride) echo "WARDLIGHT_TEST_TERRAIN=2 WARDLIGHT_TEST_HEIGHT=384 BENCH_SPEED=12" ;;
        geography-cut2) echo "WARDLIGHT_TEST_TERRAIN=2 WARDLIGHT_TEST_HEIGHT=384 BENCH_CUT=2 BENCH_SECONDS=120" ;;
        geography-night) echo "WARDLIGHT_TEST_TERRAIN=2 WARDLIGHT_TEST_HEIGHT=384 BENCH_NIGHT=1" ;;
        *) echo "world_bench.sh: no scene $1" >&2; exit 1 ;;
    esac
}
for name in ${*:-first first-tall geography geography-ride geography-cut2 geography-night}; do
    log=$(env $(scene "$name") "$here/out/world-bench" | grep '^world-bench:' | sed 's/^world-bench: //')
    echo "== $name: $(echo "$log" | sed -n 1p)"
    echo "$log" | sed -n '2,$p' | sed 's/^/   /'
done
