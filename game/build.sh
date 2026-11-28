#!/bin/sh
# Prepares and checks the C game on a Linux machine:
# - writes generated.h, the tables the game's own screens take from the
#   Android side (tools/gen_tables.py);
# - builds out/blocks-headless, the game with no window, for tests on a
#   machine without a screen (tools/headless.c; needs gcc and the EGL
#   development files, Debian/Ubuntu: libegl-dev);
# - builds out/wardlight-server, the server players join (server.c).
# The Android app builds the game itself (app/src/main/cpp); the PC version
# is build-pc.sh.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
python3 "$here/tools/gen_tables.py"
mkdir -p "$here/out"
# Lua and wasm3 (third_party) are built without warnings: not our code.
gcc -O2 -w -c -o "$here/out/lua.o" "$here/third_party/lua_one.c"
gcc -O2 -w -c -o "$here/out/wasm3.o" "$here/third_party/wasm3_one.c"
gcc -O2 -Wall -Wextra -Wno-unused-parameter -o "$here/out/blocks-headless" \
    "$here/tools/headless.c" "$here/blocks.c" "$here/out/lua.o" "$here/out/wasm3.o" -lEGL -lm -pthread
gcc -O2 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -o "$here/out/wardlight-server" \
    "$here/server.c" "$here/out/lua.o" "$here/out/wasm3.o" -lm -pthread
echo "Built $here/out/blocks-headless and $here/out/wardlight-server"
