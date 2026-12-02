#!/bin/sh
# Builds Wardlight for PC with SDL2 (platform_sdl.c), into out/pc-linux
# and out/pc-windows, each with the sound files in media/ and SDL's license,
# and the server players join (server.c: wardlight-server).
#
#   ./build-pc.sh linux     needs gcc and SDL2's development files
#                           (Debian/Ubuntu: libsdl2-dev)
#   ./build-pc.sh windows   needs MinGW-w64 (x86_64-w64-mingw32-gcc-posix);
#                           downloads SDL2's MinGW development files once
#   ./build-pc.sh arm64     the server alone for 64-bit ARM Linux (a cloud
#                           machine such as Oracle's free ARM one); needs
#                           aarch64-linux-gnu-gcc, and is linked statically
#                           so it runs on any distribution
#   ./build-pc.sh mac       on a Mac (Xcode's command line tools): one program
#                           for Apple and Intel Macs, with SDL2.framework
#                           beside it (downloaded once), into out/pc-mac
#   ./build-pc.sh           linux and windows (and arm64 when its compiler
#                           is there)
#
# The Linux program needs SDL2 installed (libsdl2-2.0-0); the Windows one
# carries SDL2.dll beside it. SDL2 is under the zlib license.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
out="$here/out"
sdl_version=2.30.9
flags="-O2 -s -Wall -Wextra -Wno-unused-parameter"
sources="$here/platform_sdl.c $here/blocks.c"

copy_media() {
    rm -rf "$1/media"
    mkdir -p "$1/media"
    [ -d "$here/../assets/audio" ] || return 0 # the open repository has no sound files
    (cd "$here/../assets/audio" && find . -name '*.ogg' | while read -r f; do
        mkdir -p "$1/media/$(dirname "$f")" && cp "$f" "$1/media/$f"
    done)
}

linux() {
    dir="$out/pc-linux"
    mkdir -p "$dir"
    # shellcheck disable=SC2086
    gcc -O2 -w -c -o "$out/lua-linux.o" "$here/third_party/lua_one.c"
    gcc -O2 -w -c -o "$out/wasm3-linux.o" "$here/third_party/wasm3_one.c"
    gcc $flags $(pkg-config --cflags sdl2) -o "$dir/wardlight" $sources "$out/lua-linux.o" "$out/wasm3-linux.o" \
        $(pkg-config --libs sdl2) -lm -pthread
    gcc $flags -Wno-unused-function -o "$dir/wardlight-server" "$here/server.c" "$out/lua-linux.o" "$out/wasm3-linux.o" -lm -pthread
    copy_media "$dir"
    echo "Built $dir/wardlight and wardlight-server"
}

windows() {
    dir="$out/pc-windows"
    sdl="$out/SDL2-$sdl_version/x86_64-w64-mingw32"
    if [ ! -d "$sdl" ]; then
        curl -sSfL -o "$out/sdl2-mingw.tar.gz" \
            "https://github.com/libsdl-org/SDL/releases/download/release-$sdl_version/SDL2-devel-$sdl_version-mingw.tar.gz"
        tar xzf "$out/sdl2-mingw.tar.gz" -C "$out"
    fi
    mkdir -p "$dir"
    # shellcheck disable=SC2086
    x86_64-w64-mingw32-gcc-posix -O2 -w -c -o "$out/lua-windows.o" "$here/third_party/lua_one.c"
    x86_64-w64-mingw32-gcc-posix -O2 -w -c -o "$out/wasm3-windows.o" "$here/third_party/wasm3_one.c"
    x86_64-w64-mingw32-gcc-posix $flags -I"$sdl/include/SDL2" -o "$dir/wardlight.exe" $sources \
        "$out/lua-windows.o" "$out/wasm3-windows.o" \
        -L"$sdl/lib" -lmingw32 -lSDL2main -lSDL2 -lws2_32 -lm -static-libgcc -Wl,-Bstatic -lwinpthread -Wl,-Bdynamic -mwindows
    x86_64-w64-mingw32-gcc-posix $flags -Wno-unused-function -o "$dir/wardlight-server.exe" "$here/server.c" \
        "$out/lua-windows.o" "$out/wasm3-windows.o" -lws2_32 -lm -static-libgcc -Wl,-Bstatic -lwinpthread -Wl,-Bdynamic
    cp "$sdl/bin/SDL2.dll" "$dir/"
    cp "$out/SDL2-$sdl_version/LICENSE.txt" "$dir/SDL2-LICENSE.txt"
    copy_media "$dir"
    echo "Built $dir/wardlight.exe"
}

arm64() {
    dir="$out/server-linux-arm64"
    mkdir -p "$dir"
    aarch64-linux-gnu-gcc -O2 -w -c -o "$out/lua-arm64.o" "$here/third_party/lua_one.c"
    aarch64-linux-gnu-gcc -O2 -w -c -o "$out/wasm3-arm64.o" "$here/third_party/wasm3_one.c"
    # shellcheck disable=SC2086
    aarch64-linux-gnu-gcc $flags -Wno-unused-function -static -o "$dir/wardlight-server" "$here/server.c" \
        "$out/lua-arm64.o" "$out/wasm3-arm64.o" -lm -pthread
    echo "Built $dir/wardlight-server"
}

mac() {
    dir="$out/pc-mac"
    fw="$out/SDL2.framework"
    if [ ! -d "$fw" ]; then
        curl -sSfL -o "$out/SDL2.dmg" \
            "https://github.com/libsdl-org/SDL/releases/download/release-$sdl_version/SDL2-$sdl_version.dmg"
        mnt=$(mktemp -d)
        hdiutil attach -quiet -nobrowse -mountpoint "$mnt" "$out/SDL2.dmg"
        cp -R "$mnt/SDL2.framework" "$out/"
        hdiutil detach -quiet "$mnt"
    fi
    arch="-arch arm64 -arch x86_64 -mmacosx-version-min=11.0"
    mflags="-O2 -Wall -Wextra -Wno-unused-parameter"
    mkdir -p "$dir"
    # shellcheck disable=SC2086
    clang $arch -O2 -w -c -o "$out/lua-mac.o" "$here/third_party/lua_one.c"
    # shellcheck disable=SC2086
    clang $arch -O2 -w -c -o "$out/wasm3-mac.o" "$here/third_party/wasm3_one.c"
    # shellcheck disable=SC2086
    clang $arch $mflags -F"$out" -I"$fw/Headers" -I"$here/third_party" -o "$dir/wardlight" $sources "$out/lua-mac.o" "$out/wasm3-mac.o" \
        -framework SDL2 -Wl,-rpath,@executable_path -lm -pthread
    # shellcheck disable=SC2086
    clang $arch $mflags -Wno-unused-function -o "$dir/wardlight-server" "$here/server.c" "$out/lua-mac.o" "$out/wasm3-mac.o" -lm -pthread
    rm -rf "$dir/SDL2.framework"
    cp -R "$fw" "$dir/"
    copy_media "$dir"
    echo "Built $dir/wardlight and wardlight-server"
}

mkdir -p "$out"
case "${1:-all}" in
    linux) linux ;;
    windows) windows ;;
    arm64) arm64 ;;
    mac) mac ;;
    all) linux; windows; if command -v aarch64-linux-gnu-gcc >/dev/null; then arm64; fi ;;
    *) echo "usage: $0 [linux|windows|arm64|mac]" >&2; exit 2 ;;
esac
