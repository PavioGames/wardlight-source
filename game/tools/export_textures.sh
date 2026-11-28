#!/bin/sh
# Exports the game's block pictures as a texture pack (texpacks.c): one
# 16 x 16 PNG per picture, named as packs name them, with pack.txt and
# spoilers.txt (the pictures that give away the story). The base of the
# public mods repository.
#
#   tools/export_textures.sh <dir> [--public]
#
# --public leaves the spoilers out (and spoilers.txt with them).
set -eu
here=$(cd "$(dirname "$0")/.." && pwd)
dir=$1
[ -x "$here/out/blocks-headless" ] || "$here/build.sh" > /dev/null
mkdir -p "$dir"
env EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 WARDLIGHT_EXPORT_TEXTURES="$dir" \
    "$here/out/blocks-headless" 64 64 0 1 | grep 'textures exported'
if [ "${2:-}" = --public ]; then
    grep -v '^#' "$dir/spoilers.txt" | while read -r f; do rm -f "$dir/$f"; done
    rm -f "$dir/spoilers.txt"
    echo "spoilers left out"
fi
