#!/bin/sh
# What describing the player's speech for the survivors' ear (voice.c)
# costs the game's thread (tools/voice_bench.c): 1, 3 and 6 seconds, at
# 16 and 48 kHz. The times are this machine's (about five times as many on
# the M12).
#
#   tools/voice_bench.sh
set -eu
here=$(cd "$(dirname "$0")/.." && pwd)
mkdir -p "$here/out"
[ -f "$here/out/lua.o" ] && [ -f "$here/out/wasm3.o" ] || "$here/build.sh" > /dev/null
gcc -O2 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function \
    -o "$here/out/voice-bench" "$here/tools/voice_bench.c" "$here/out/lua.o" "$here/out/wasm3.o" -lm -pthread
"$here/out/voice-bench" | grep '^voice-bench:' | sed 's/^voice-bench: //'
