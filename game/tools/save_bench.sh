#!/bin/sh
# What saving and opening a world costs (tools/save_bench.c): the first
# save, saves with one block, fifty or nothing changed, and opening again.
# The times are this machine's and its disk's; the bytes any machine's.
#
#   tools/save_bench.sh [scene ...]
#
# Scenes: start (a quarter of a 24x24 world made, the terrain of today),
# whole (all of it), geography (terrain 2, 384 high, a quarter), geography-
# whole, village (whole, 1000 Lamp-posts and 4000 people) (default: all).
set -eu
here=$(cd "$(dirname "$0")/.." && pwd)
mkdir -p "$here/out"
[ -f "$here/out/lua.o" ] && [ -f "$here/out/wasm3.o" ] || "$here/build.sh" > /dev/null
gcc -O2 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function \
    -o "$here/out/save-bench" "$here/tools/save_bench.c" "$here/out/lua.o" "$here/out/wasm3.o" -lm -pthread
scene() {
    case $1 in
        start) echo "BENCH_MADE=25" ;;
        whole) echo "BENCH_MADE=100" ;;
        geography) echo "WARDLIGHT_TEST_TERRAIN=2 WARDLIGHT_TEST_HEIGHT=384 BENCH_MADE=25" ;;
        geography-whole) echo "WARDLIGHT_TEST_TERRAIN=2 WARDLIGHT_TEST_HEIGHT=384 BENCH_MADE=100" ;;
        village) echo "BENCH_MADE=100 BENCH_LAMPPOSTS=1000 BENCH_PEOPLE=4" ;;
        *) echo "save_bench.sh: no scene $1" >&2; exit 1 ;;
    esac
}
for name in ${*:-start whole geography geography-whole village}; do
    w=$(mktemp -d)
    log=$(env $(scene "$name") "$here/out/save-bench" "$w" | grep '^save-bench:' | sed 's/^save-bench: //')
    rm -rf "$w"
    echo "== $name: $(echo "$log" | sed -n 1p)"
    echo "$log" | sed -n '2,$p' | sed 's/^/   /'
done
