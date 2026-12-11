#!/bin/sh
# Checks the C game on a Linux machine, with no screen:
# - generated.h and font_extra.h are current (tools/gen_tables.py and
#   tools/gen_font.py, with --check);
# - the rules (tests/test_game.c: world, saves, movement, water, crafting,
#   shelters, lamp light, mods), built with the address and undefined
#   behaviour sanitizers;
# - the whole game through tools/headless.c, on OpenGL 3.3 and on OpenGL
#   ES 3 as on the phone: it starts, draws, saves, and opens that save
#   again, with no OpenGL error; and a scripted player (digging, building,
#   eating, through a day and a night) ends in the same state on two runs;
#   a walk in a large world makes only the chunks the player comes near;
#   and under a memory ceiling the same play cuts what it can and ends the same;
#   and leaving out what cannot be seen changes no pixel (tools/cull_check.sh);
#   merging faces into rectangles changes none but by rounding
#   (tools/merge_check.sh);
#   a texture pack shows, a bad picture in it breaks nothing, and switching
#   packs changes nothing in the rules.
# - a server and a hosted game with two players joining over the network
#   (each is sent only the chunks near them: a large world is not sent whole),
#   the server's commands, its player limit, bans, password and copies of
#   the save, and what players write and mark for each other,
#   texture packs and land (a player without leave changes nothing in
#   another's, and the server keeps it),
#   and the game, built with the sanitizers, joining a host that lies.
# Needs gcc, python3 and the EGL development files with a software
# renderer (Debian/Ubuntu: libegl-dev libgl1-mesa-dri). CI runs this.
#
#   ./test.sh          everything
#   ./test.sh rules    only the rules (no OpenGL needed)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
# The game's sound files: in the open repository (code only) there are
# none, and the tests that play them say they are skipped.
media="$here/../assets/audio"
out="$here/out"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$out"

python3 "$here/tools/gen_tables.py" --check
python3 "$here/tools/gen_font.py" --check
python3 "$here/tools/gen_ttf.py" --check

# Lua and wasm3 (third_party) are built without warnings: not our code.
# Rebuilt when anything under third_party is newer (a change to wasm3, say).
fresh() { [ -f "$1" ] && [ -z "$(find "$here/third_party" -newer "$1" -print -quit)" ]; }
fresh "$out/lua-test.o" || gcc -O1 -g -w -c -o "$out/lua-test.o" "$here/third_party/lua_one.c"
fresh "$out/wasm3-test.o" || gcc -O1 -g -w -c -o "$out/wasm3-test.o" "$here/third_party/wasm3_one.c"
gcc -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer \
    -Wall -Wextra -Wno-unused-parameter -Wno-unused-function \
    -o "$out/test-game" "$here/tests/test_game.c" "$out/lua-test.o" "$out/wasm3-test.o" -lm -pthread
mkdir "$work/rules"
timeout 300 "$out/test-game" "$work/rules" "$here/../mods/example" > "$work/rules.log" 2>&1 || {
    cat "$work/rules.log"
    echo "test.sh: the rules failed" >&2
    exit 1
}
grep -E '^(FAIL|[0-9]+ checks)' "$work/rules.log"
[ "${1:-all}" = rules ] && exit 0

# The code goes to an open repository without docs/ (CLAUDE.md): its
# comments say what they mean and never send the reader to a planning
# document, which the open copy does not have.
cited=$(grep -rn -i -E 'story\.md|perguntas-fable|roadmap\.md|docs/sessoes|lore\.md|rodada' \
    "$here" "$here/../app/src" --include='*.c' --include='*.h' --include='*.kt' --include='*.py' \
    --exclude-dir=out --exclude-dir=third_party || true)
if [ -n "$cited" ]; then
    echo "$cited"
    echo "test.sh: a comment cites a planning document (story.md, perguntas-fable, ...): say it in the comment, and leave the reference to the pull request" >&2
    exit 1
fi
"$here/build.sh" > /dev/null

# One run of the whole game; fails unless it ends well with no OpenGL error.
run() {
    name=$1
    shift
    frames=40
    for setting in "$@"; do
        case $setting in HEADLESS_FRAMES=*) frames=${setting#HEADLESS_FRAMES=} ;; esac
    done
    env EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 "$@" timeout 300 "$out/blocks-headless" 320 240 0 "$frames" \
        > "$work/$name.log" 2>&1 || {
        cat "$work/$name.log"
        echo "test.sh: $name failed" >&2
        exit 1
    }
    if ! grep -q '^blocks: ok' "$work/$name.log" || ! grep -q 'GL error 0x0$' "$work/$name.log"; then
        cat "$work/$name.log"
        echo "test.sh: $name did not end well" >&2
        exit 1
    fi
    echo "ok: $name"
}

run "new world, OpenGL 3.3" WARDLIGHT_SAVE="$work/gl.hpbw"
[ -s "$work/gl.hpbw" ] || { echo "test.sh: the world was not saved" >&2; exit 1; }
run "saved world again" WARDLIGHT_SAVE="$work/gl.hpbw"
# A phone with the app's own screens (no HEADLESS_SCREENS): the game still
# knows its language from what the app says, or a note is never read aloud.
run "the app's screens in Portuguese" HEADLESS_FRAMES=5 WARDLIGHT_SYSTEM_LANG=pt WARDLIGHT_LANG_CHOICE=system WARDLIGHT_SAVE="$work/lang-app.hpbw"
grep -qx 'blocks: language pt' "$work/the app's screens in Portuguese.log" || {
    echo "test.sh: with the app's screens, the game does not know it is in Portuguese" >&2
    exit 1
}
run "the app's screens, English chosen" HEADLESS_FRAMES=5 WARDLIGHT_SYSTEM_LANG=pt WARDLIGHT_LANG_CHOICE=en WARDLIGHT_SAVE="$work/lang-app.hpbw"
grep -qx 'blocks: language en' "$work/the app's screens, English chosen.log" || {
    echo "test.sh: with the app's screens, English chosen over a Portuguese phone is not kept" >&2
    exit 1
}
if grep -q 'not a valid saved world' "$work/saved world again.log"; then
    echo "test.sh: the game did not open its own save" >&2
    exit 1
fi
run "new world, OpenGL ES 3" HEADLESS_GLES=1 WARDLIGHT_SAVE="$work/es.hpbw"
# A player alone taken to the other side and brought back: the screen shows
# the other place and the world again, and a save made over there opens
# there.
run "the other side, alone" HEADLESS_FRAMES=120 WARDLIGHT_TEST_OTHER_SIDE=20:70 WARDLIGHT_SAVE="$work/away.hpbw"
run "saved on the other side" HEADLESS_FRAMES=60 WARDLIGHT_TEST_OTHER_SIDE=20:0 WARDLIGHT_SAVE="$work/away.hpbw"
run "opened on the other side" HEADLESS_FRAMES=60 WARDLIGHT_SAVE="$work/away.hpbw"
if [ "$(grep -c '^blocks: in dimension' "$work/the other side, alone.log")" != 2 ] ||
    ! grep -q '^blocks: in dimension 0 now' "$work/the other side, alone.log" ||
    [ "$(grep -c '^blocks: in dimension' "$work/opened on the other side.log")" != 1 ] ||
    grep -q '^blocks: in dimension 0 now' "$work/opened on the other side.log"; then
    cat "$work/the other side, alone.log" "$work/opened on the other side.log"
    echo "test.sh: a player alone did not see the other side and the world again" >&2
    exit 1
fi
# Coming into a place, its first frame meshes only what is under the
# player (at most 9 chunks), and the rest comes over the next frames, all
# of it: back from the other side, the world was a stop of 1.7 s on the M12.
if [ "$(grep -c "^blocks: the new place's first frame meshed [1-9] chunks" "$work/the other side, alone.log")" != 2 ] ||
    [ "$(grep -c '^blocks: the new place was all meshed in [0-9]* frames more' "$work/the other side, alone.log")" != 2 ]; then
    grep "new place" "$work/the other side, alone.log"
    echo "test.sh: a new place was meshed all in one frame, or not all of it" >&2
    exit 1
fi
# Down into the laboratory, its generators started and back up: the screen
# shows the laboratory, the Porteiro in the light, and the world again; a
# save made down there opens in the world with the laboratory as it was.
run "the laboratory" HEADLESS_FRAMES=520 WARDLIGHT_STEP_MS=16.667 WARDLIGHT_TEST_LAB=20:40:500 WARDLIGHT_SAVE="$work/lab.hpbw"
if ! grep -q '^blocks: 1 down into the laboratory$' "$work/the laboratory.log" ||
    ! grep -q '^blocks: the laboratory is completed' "$work/the laboratory.log" ||
    ! grep -q 'back up from the laboratory' "$work/the laboratory.log"; then
    cat "$work/the laboratory.log"
    echo "test.sh: the laboratory was not gone down into, completed and left" >&2
    exit 1
fi
# Into the player's Antessala and back out: the screen shows the room, a
# lamp is put in it, and the save keeps it.
run "the Antessala" HEADLESS_FRAMES=120 WARDLIGHT_STEP_MS=16.667 WARDLIGHT_TEST_ANTE=20:100 WARDLIGHT_SAVE="$work/ante.hpbw"
if ! grep -q '^blocks: into an Antessala$' "$work/the Antessala.log" ||
    ! grep -q '^blocks: back out of an Antessala$' "$work/the Antessala.log"; then
    cat "$work/the Antessala.log"
    echo "test.sh: the Antessala was not gone into and left" >&2
    exit 1
fi
# Every shape a block can be cut into, in every direction and upside
# down, drawn on both kinds of OpenGL.
run "every shape" WARDLIGHT_TEST_FORMS=1 WARDLIGHT_PEACEFUL=1 WARDLIGHT_SAVE="$work/shapes.hpbw"
run "every shape, OpenGL ES 3" HEADLESS_GLES=1 WARDLIGHT_TEST_FORMS=1 WARDLIGHT_PEACEFUL=1 WARDLIGHT_SAVE="$work/shapes-es.hpbw"
# The graphics qualities (mesh.c): the medium one with every shape and the
# carved blocks, the finest with lamps at night (its own shaders), both on
# both kinds of OpenGL.
run "every shape, medium graphics" WARDLIGHT_TEST_FORMS=1 WARDLIGHT_PEACEFUL=1 WARDLIGHT_GRAPHICS=1 WARDLIGHT_SAVE="$work/medium.hpbw"
run "every shape, medium graphics, OpenGL ES 3" HEADLESS_GLES=1 WARDLIGHT_TEST_FORMS=1 WARDLIGHT_PEACEFUL=1 WARDLIGHT_GRAPHICS=1 \
    WARDLIGHT_SAVE="$work/medium-es.hpbw"
run "lamps at night, the finest graphics" WARDLIGHT_TEST_LAMPS=1 WARDLIGHT_TEST_FORMS=1 WARDLIGHT_PEACEFUL=1 WARDLIGHT_TIME=0.0 \
    WARDLIGHT_GRAPHICS=2 HEADLESS_FRAMES=80 WARDLIGHT_SAVE="$work/fine.hpbw"
run "lamps at night, the finest graphics, OpenGL ES 3" HEADLESS_GLES=1 WARDLIGHT_TEST_LAMPS=1 WARDLIGHT_PEACEFUL=1 WARDLIGHT_TIME=0.0 \
    WARDLIGHT_GRAPHICS=2 HEADLESS_FRAMES=80 WARDLIGHT_SAVE="$work/fine-es.hpbw"
# The mist with a body (air.c): by an unlit beacon at night, where the
# rules have mist; on the other side, with OpenGL ES 3; and with the scene
# drawn smaller and scaled up, as on a phone.
run "in the mist at night, the finest graphics" WARDLIGHT_TEST_MIST=1 WARDLIGHT_PEACEFUL=1 WARDLIGHT_TIME=0.95 \
    WARDLIGHT_GRAPHICS=2 HEADLESS_FRAMES=60 WARDLIGHT_SAVE="$work/fine-mist.hpbw"
run "the other side, the finest graphics, OpenGL ES 3" HEADLESS_GLES=1 WARDLIGHT_TEST_OTHER_SIDE=5:0 WARDLIGHT_PEACEFUL=1 \
    WARDLIGHT_GRAPHICS=2 HEADLESS_FRAMES=60 WARDLIGHT_SAVE="$work/fine-other.hpbw"
run "lamps at night, the finest graphics, scaled" WARDLIGHT_TEST_LAMPS=1 WARDLIGHT_PEACEFUL=1 WARDLIGHT_TIME=0.0 WARDLIGHT_SCALE=60 \
    WARDLIGHT_GRAPHICS=2 HEADLESS_FRAMES=60 WARDLIGHT_SAVE="$work/fine-scaled.hpbw"
fine_runs="lamps at night, the finest graphics
lamps at night, the finest graphics, OpenGL ES 3
in the mist at night, the finest graphics
the other side, the finest graphics, OpenGL ES 3
lamps at night, the finest graphics, scaled"
printf 'every shape, medium graphics\n%s\n' "$fine_runs" | while IFS= read -r name; do
    if grep -q 'shader error' "$work/$name.log" || ! grep -q '^blocks: graphics quality [12]$' "$work/$name.log"; then
        cat "$work/$name.log"
        echo "test.sh: $name did not draw at its graphics quality" >&2
        exit 1
    fi
done || exit 1
printf '%s\n' "$fine_runs" | while IFS= read -r name; do
    if ! grep -q "^blocks: the finest graphics' air, " "$work/$name.log" || grep -q 'could not be made' "$work/$name.log"; then
        cat "$work/$name.log"
        echo "test.sh: $name had no air" >&2
        exit 1
    fi
done || exit 1
# By day, with no light glowing and no mist (the measuring switch takes
# the mist away): the air is not drawn at all.
run "the finest graphics, nothing in the air" WARDLIGHT_TEST_LAMPS=1 WARDLIGHT_PEACEFUL=1 WARDLIGHT_TIME=0.35 WARDLIGHT_GLOW=0 \
    WARDLIGHT_AIR_PARTS=lights WARDLIGHT_GRAPHICS=2 HEADLESS_FRAMES=30 WARDLIGHT_SAVE="$work/fine-plain.hpbw"
grep -q "^blocks: the finest graphics' air drawn in 0 frames, not in 30 " "$work/the finest graphics, nothing in the air.log" &&
    grep -qE "^blocks: the finest graphics' air drawn in [1-9][0-9]* frames" "$work/in the mist at night, the finest graphics.log" || {
    grep -h "air drawn" "$work/the finest graphics, nothing in the air.log" "$work/in the mist at night, the finest graphics.log"
    echo "test.sh: the air was drawn where nothing shows, or not where the mist is" >&2
    exit 1
}
# The air follows the rules: its map has the mist by the beacon and nearly
# all of the other side (but round the way back); the lamps are in it (and
# the lit windows by the start, up to the air's 12).
grep -qE "^blocks: the air's first map of dimension 0 has mist in [1-9][0-9]* of 1024 cells" "$work/in the mist at night, the finest graphics.log" &&
    grep -qE "^blocks: the air's first map of dimension [1-9][0-9]* has mist in (9[0-9][0-9]|10[0-9][0-9]) of 1024 cells" \
        "$work/the other side, the finest graphics, OpenGL ES 3.log" &&
    grep -qE "^blocks: the air's first map of dimension 0 has mist in [0-9]+ of 1024 cells, and ([4-9]|1[0-2]) lights" "$work/lamps at night, the finest graphics.log" || {
    grep -h "first map" "$work/in the mist at night, the finest graphics.log" "$work/the other side, the finest graphics, OpenGL ES 3.log" \
        "$work/lamps at night, the finest graphics.log"
    echo "test.sh: the air does not follow the rules' mist" >&2
    exit 1
}
grep -q '^blocks: 56 blocks with a form in front of the start' "$work/every shape.log" &&
    grep -q '^blocks: 3 carved blocks in front of the start' "$work/every shape.log" || {
    cat "$work/every shape.log"
    echo "test.sh: the shapes were not put in front of the start" >&2
    exit 1
}
# The saw in hand, before a pillar: its preview drawn, one cut, and the
# same cut asked again refused (nothing is ever cut back).
run "the saw" WARDLIGHT_STEP_MS=16.667 WARDLIGHT_CREATIVE=1 WARDLIGHT_TEST_FORMS=1 WARDLIGHT_PEACEFUL=1 HEADLESS_PLAY="2:select:19,3:pitch:-10,10:break,15:break" \
    WARDLIGHT_SAVE="$work/saw.hpbw"
if [ "$(grep -c '^blocks: the saw cut the block at .* into form [0-9a-f]*$' "$work/the saw.log")" != 1 ]; then
    cat "$work/the saw.log"
    echo "test.sh: the saw did not cut the block once" >&2
    exit 1
fi
# The chisel in hand, before the same pillar: its preview drawn, and each
# tap one little cube out.
run "the chisel" WARDLIGHT_CREATIVE=1 WARDLIGHT_TEST_FORMS=1 WARDLIGHT_PEACEFUL=1 HEADLESS_PLAY="2:select:41,3:pitch:-10,10:break,15:break" \
    WARDLIGHT_SAVE="$work/chisel.hpbw"
if [ "$(grep -c '^blocks: the chisel took a cube out of the block at ' "$work/the chisel.log")" != 2 ]; then
    cat "$work/the chisel.log"
    echo "test.sh: the chisel did not take two cubes" >&2
    exit 1
fi
run "the game's own screens" HEADLESS_SCREENS=1 HEADLESS_KEYS="10:2,20:1,30:1" WARDLIGHT_SAVE="$work/screens.hpbw"
# The bag on a phone's screen (the M12's 1600x720, by touch): the second
# thing dragged onto the sixth place of the bar lands there, and the place
# is the chosen one. The places are where screens.c lays them out for that
# screen (a UI pixel of 720 / 290 there).
env EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 HEADLESS_SCREENS=1 WARDLIGHT_CREATIVE=1 WARDLIGHT_PEACEFUL=1 \
    HEADLESS_KEYS="5:2" HEADLESS_TOUCH="10:down:1:290:262,11:move:1:400:230,12:move:1:700:180,13:move:1:889:165,14:up:1:889:165" \
    WARDLIGHT_SAVE="$work/drag.hpbw" timeout 300 "$out/blocks-headless" 1600 720 0 20 > "$work/drag.log" 2>&1 || {
    cat "$work/drag.log"
    echo "test.sh: the bag by touch failed" >&2
    exit 1
}
if [ "$(tr '\n' ' ' < "$work/drag.hpbw.hotbar")" != "0 5 2 3 4 1 6 7 8 5 " ]; then
    cat "$work/drag.hpbw.hotbar"
    echo "test.sh: a thing dragged onto the bar did not land in its place" >&2
    exit 1
fi
# The language chosen on the PC's settings screen: English kept in the
# settings file over a Portuguese system; "+" on its row makes it the
# system's, and the file keeps that.
printf 'lang 2\n' > "$work/lang.settings"
env EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 LANG=pt_BR.UTF-8 HEADLESS_SCREENS=1 WARDLIGHT_PEACEFUL=1 \
    WARDLIGHT_SETTINGS="$work/lang.settings" WARDLIGHT_TEST_SCREEN=settings HEADLESS_CLICKS="8:1129:239" \
    WARDLIGHT_SAVE="$work/lang.hpbw" timeout 300 "$out/blocks-headless" 1600 720 0 12 > "$work/lang.log" 2>&1 || {
    cat "$work/lang.log"
    echo "test.sh: the settings screen failed" >&2
    exit 1
}
grep -qx 'lang 0' "$work/lang.settings" || {
    cat "$work/lang.settings"
    echo "test.sh: the language chosen on the settings screen was not kept" >&2
    exit 1
}
# The file had no graphics line: Medium is the PC's default, and the lamps'
# glow, left at its own, is not written (a new default reaches it).
if ! grep -qx 'graphics 1' "$work/lang.settings" || grep -q '^glow' "$work/lang.settings"; then
    cat "$work/lang.settings"
    echo "test.sh: a PC with no graphics setting is not on Medium" >&2
    exit 1
fi
# A portal of the player's (built in front of them, its settings open, by
# WARDLIGHT_TEST_SCREEN): by touch, "Anyone" on who goes through, then "Go
# through": the host is asked both, and the player goes into their Antessala.
env EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 WARDLIGHT_LANG=pt HEADLESS_SCREENS=1 WARDLIGHT_PEACEFUL=1 \
    WARDLIGHT_TEST_SCREEN=portal HEADLESS_TOUCH="10:down:1:798:346,11:up:1:798:346,14:down:1:1300:644,15:up:1:1300:644" \
    WARDLIGHT_SAVE="$work/portal.hpbw" timeout 300 "$out/blocks-headless" 1600 720 0 20 > "$work/portal.log" 2>&1 || {
    cat "$work/portal.log"
    echo "test.sh: the portal's screen failed" >&2
    exit 1
}
if ! grep -q '^blocks: Portal 1 lets anyone through$' "$work/portal.log" ||
    ! grep -q '^blocks: through Portal 1 into an Antessala$' "$work/portal.log"; then
    cat "$work/portal.log"
    echo "test.sh: the portal's screen did not set who goes through, or did not go through" >&2
    exit 1
fi
run "night, large world, creatures" HEADLESS_GLES=1 WARDLIGHT_HEAVY=1 WARDLIGHT_TIME=0.0 \
    WARDLIGHT_SAVE="$work/heavy.hpbw"
# A scripted player digs, builds, jumps and eats through a day and a night,
# every frame worth the same time (WARDLIGHT_STEP_MS): two runs must
# end in exactly the same state, or something in the rules depends on the
# machine's speed.
script="20:pitch:-120,40:break,45:break,50:break,55:break,60:break,65:break,70:break,80:select:9,90:place"
script="$script,100:pitch:-40,110:break,120:break,130:break,140:break,200:jump:1,260:jump:0,300:pitch:-150"
script="$script,310:break,320:break,330:break,340:break,350:place,400:select:22,410:place,500:pitch:20,510:break"
played() {
    run "$1" WARDLIGHT_STEP_MS=16.667 WARDLIGHT_SEED=3 WARDLIGHT_DAY_SECONDS=12 \
        WARDLIGHT_CREATURES=40 HEADLESS_PLAY="$script" HEADLESS_FRAMES=900 WARDLIGHT_SAVE="$work/$1.hpbw"
    grep '^blocks: state' "$work/$1.log" > "$work/$1.state"
}
played "scripted play"
played "scripted play again"
if [ ! -s "$work/scripted play.state" ] || ! cmp -s "$work/scripted play.state" "$work/scripted play again.state"; then
    cat "$work/scripted play.state" "$work/scripted play again.state"
    echo "test.sh: the same play ended in two different states" >&2
    exit 1
fi
# The same play under a memory ceiling too low to keep (WARDLIGHT_MEMORY_MB),
# with the sound files when there are any: the game cuts as deep as it goes
# (the view, the far meshes and blocks, the silent sounds) and ends in the
# very same state.
run "scripted play under a memory ceiling" WARDLIGHT_STEP_MS=16.667 WARDLIGHT_SEED=3 WARDLIGHT_DAY_SECONDS=12 \
    WARDLIGHT_CREATURES=40 HEADLESS_PLAY="$script" HEADLESS_FRAMES=900 WARDLIGHT_MEMORY_MB=40 HEADLESS_AUDIO=1 \
    WARDLIGHT_MEDIA="$media" WARDLIGHT_SAVE="$work/ceiling.hpbw"
grep '^blocks: state' "$work/scripted play under a memory ceiling.log" > "$work/ceiling.state"
if ! cmp -s "$work/scripted play.state" "$work/ceiling.state" ||
    ! grep -q '^blocks: memory .* cut 4 now (view at most 32 blocks' "$work/scripted play under a memory ceiling.log" ||
    ! grep -q '^blocks: memory: let go of' "$work/scripted play under a memory ceiling.log"; then
    grep -h -E '^blocks: (state|memory)' "$work/scripted play.log" "$work/scripted play under a memory ceiling.log"
    echo "test.sh: under a memory ceiling the game did not cut, or the play ended otherwise" >&2
    exit 1
fi
# Texture packs (texpacks.c): a pack's picture is shown, a picture that is
# not a PNG or not of the pack's size leaves the game's with a line in the
# log, switching packs in the middle of the same play ends in the very same
# state, the world keeps its choice, and a larger pack is made as small as
# the graphics quality wants.
mkdir -p "$work/packs/red"
printf 'name = Red test\nauthor = test.sh\nversion = 1\n' > "$work/packs/red/pack.txt"
python3 - "$work/packs/red" <<'PNG'
import struct, sys, zlib
def png(path, w, h, rgba):
    raw = b''.join(b'\0' + bytes(rgba) * w for _ in range(h))
    def chunk(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0)) +
                chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b''))
png(sys.argv[1] + '/grass_top.png', 16, 16, (200, 30, 30, 255))
png(sys.argv[1] + '/sand.png', 32, 32, (0, 0, 255, 255))
open(sys.argv[1] + '/dirt.png', 'wb').write(b'not a picture')
PNG
for k in 0 1; do
    run "texture pack $k" WARDLIGHT_TEXTURES="$work/packs" WARDLIGHT_TEXTURE_PACK=$k WARDLIGHT_BENCH=1 WARDLIGHT_BENCH_PITCH=-1.2 \
        HEADLESS_SHOT="$work/pack$k.ppm" HEADLESS_SHOT_FRAMES=40
done
if ! grep -q '^blocks: texture pack Red test (test.sh, 1): 1 pictures' "$work/texture pack 1.log" ||
    ! grep -q '^blocks: texture pack red: dirt.png could not be read' "$work/texture pack 1.log" ||
    ! grep -q '^blocks: texture pack red: sand.png is 32x32, not 16x16' "$work/texture pack 1.log" ||
    cmp -s "$work/pack0-040.ppm" "$work/pack1-040.ppm"; then
    grep -h texture "$work/texture pack 0.log" "$work/texture pack 1.log"
    echo "test.sh: the texture pack was not shown, or a bad picture was taken" >&2
    exit 1
fi
run "scripted play, switching texture packs" WARDLIGHT_STEP_MS=16.667 WARDLIGHT_SEED=3 WARDLIGHT_DAY_SECONDS=12 \
    WARDLIGHT_CREATURES=40 HEADLESS_PLAY="$script,150:texture:1,450:texture:0,700:texture:1" HEADLESS_FRAMES=900 \
    WARDLIGHT_TEXTURES="$work/packs" WARDLIGHT_SAVE="$work/packs.hpbw"
grep '^blocks: state' "$work/scripted play, switching texture packs.log" > "$work/packs.state"
if ! cmp -s "$work/scripted play.state" "$work/packs.state" ||
    [ "$(grep -c '^blocks: texture pack Red test' "$work/scripted play, switching texture packs.log")" != 2 ]; then
    grep -h -E '^blocks: (state|texture)' "$work/scripted play.log" "$work/scripted play, switching texture packs.log"
    echo "test.sh: switching texture packs changed the play, or did not switch" >&2
    exit 1
fi
# The world keeps the pack last chosen (<packs>/.chosen): the next game starts with it.
run "texture pack kept" WARDLIGHT_TEXTURES="$work/packs" HEADLESS_FRAMES=5
if [ "$(cat "$work/packs/.chosen")" != red ] || ! grep -q '^blocks: texture pack Red test' "$work/texture pack kept.log"; then
    cat "$work/packs/.chosen" "$work/texture pack kept.log"
    echo "test.sh: the world did not keep its texture pack" >&2
    exit 1
fi
# A pack of 128 x 128 goes to the GPU at 16 on the light graphics and at 128
# on the finest; a picture of another size in it stays the game's.
mkdir -p "$work/big/big"
printf 'name = Big test\nauthor = test.sh\nversion = 1\nresolution = 128\n' > "$work/big/big/pack.txt"
python3 - "$work/big/big" <<'PNG'
import struct, sys, zlib
def png(path, w, h, rgba):
    raw = b''.join(b'\0' + bytes(rgba) * w for _ in range(h))
    def chunk(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0)) +
                chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b''))
png(sys.argv[1] + '/grass_top.png', 128, 128, (200, 30, 30, 255))
png(sys.argv[1] + '/dirt.png', 16, 16, (0, 0, 255, 255))
PNG
for q in 0 2; do
    run "texture pack 128, graphics $q" WARDLIGHT_TEXTURES="$work/big" WARDLIGHT_TEXTURE_PACK=1 WARDLIGHT_GRAPHICS=$q HEADLESS_FRAMES=5
done
if ! grep -q 'Big test (test.sh, 1): 1 pictures of 128x128, shown at 16x16' "$work/texture pack 128, graphics 0.log" ||
    ! grep -q 'Big test (test.sh, 1): 1 pictures of 128x128, shown at 128x128' "$work/texture pack 128, graphics 2.log" ||
    ! grep -q 'big: dirt.png is 16x16, not 128x128' "$work/texture pack 128, graphics 0.log"; then
    grep -h texture "$work/texture pack 128, graphics 0.log" "$work/texture pack 128, graphics 2.log"
    echo "test.sh: a pack of 128 was not shown at the size the graphics quality allows" >&2
    exit 1
fi
echo "ok: texture packs show, bad pictures stay the game's, switching changes no rule"
if [ -d "$media" ]; then
# A long loop plays from its file as it goes, not decoded whole (the beds of
# today, under a minute, are decoded whole while heard): every loop's file,
# played from it, must sound as the file decoded whole does, all the way
# round and on into its start again (at the screen's pace).
env EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 HEADLESS_AUDIO=1 WARDLIGHT_TEST_STREAMS=1 WARDLIGHT_MEDIA="$media" \
    WARDLIGHT_SAVE="$work/streams.hpbw" timeout 120 "$out/blocks-headless" 160 120 30 300 > "$work/streams.log" 2>&1 || {
    cat "$work/streams.log"; echo "test.sh: the game with its sound files failed" >&2; exit 1; }
if ! grep -qE '^blocks: ([1-9][0-9]+) of \1 loops played from their files sound as they do decoded whole' "$work/streams.log"; then
    grep -E 'loops played|played from its file|differs' "$work/streams.log"
    echo "test.sh: a long loop played from its file does not sound as the file does" >&2
    exit 1
fi
echo "ok: the long loops played from their files"
else
    echo "skipped: the long loops (no sound files in assets/audio)"
fi
# A walk in a large world: its chunks are made from the seed only where
# the player has been near, more of them as the walk goes on, never all;
# the save keeps those and opens with as many; and the walk ends in the
# same state both times, whatever was made when.
made() { sed -n 's/^blocks: \([0-9]*\) of 576 chunks of the world were made.*/\1/p' "$work/$1.log"; }
walked() {
    run "$1" WARDLIGHT_STEP_MS=16.667 WARDLIGHT_SEED=3 WARDLIGHT_CHUNKS=24 WARDLIGHT_PEACEFUL=1 \
        HEADLESS_PLAY="5:yaw:80,10:walk:1,10:jump:1" HEADLESS_FRAMES="$2" WARDLIGHT_SAVE="$work/$1.hpbw"
    grep '^blocks: state' "$work/$1.log" > "$work/$1.state"
}
walked "a few steps in a large world" 60
walked "a walk in a large world" 1500
walked "a walk in a large world again" 1500
run "a large world opened after the walk" WARDLIGHT_SAVE="$work/a walk in a large world.hpbw"
few=$(made "a few steps in a large world")
far=$(made "a walk in a large world")
opened=$(made "a large world opened after the walk")
if [ -z "$few" ] || [ -z "$far" ] || [ -z "$opened" ] || [ "$few" -ge "$far" ] || [ "$far" -ge 576 ] || [ "$opened" -lt "$far" ] ||
    [ "$opened" -ge 576 ] || ! grep -q '^blocks: world loaded' "$work/a large world opened after the walk.log" ||
    [ ! -s "$work/a walk in a large world.state" ] ||
    ! cmp -s "$work/a walk in a large world.state" "$work/a walk in a large world again.state"; then
    grep -h -E '^blocks: (state|world|[0-9]+ of)' "$work/a few steps in a large world.log" "$work/a walk in a large world.log" \
        "$work/a walk in a large world again.log" "$work/a large world opened after the walk.log"
    echo "test.sh: a large world was not made as the player walked, or not the same way twice" >&2
    exit 1
fi
mkdir "$work/mods"
cp -r "$here/../mods/example" "$here/../mods/example-wasm" "$work/mods/"
run "example mods" WARDLIGHT_MODS="$work/mods" WARDLIGHT_SAVE="$work/mods.hpbw"
grep -q '1 Lua and 1 WebAssembly scripts' "$work/example mods.log" || {
    cat "$work/example mods.log"
    echo "test.sh: the example mods did not load" >&2
    exit 1
}
# Culling: what the drawing leaves out (out of view, closed-off caves) must
# not change a pixel, at eight directions over the ground and in a cave.
TIMES=day LOOKS="ground cave" FRAMES=120 "$here/tools/cull_check.sh" "$work/cull" || {
    echo "test.sh: culling changed what is on the screen" >&2
    exit 1
}
echo "ok: culling changes nothing on the screen"
# Merging faces into rectangles: the same pictures, but for rounding.
TIMES=day LOOKS="ground horizon" FRAMES=120 "$here/tools/merge_check.sh" "$work/merge" || {
    echo "test.sh: merging faces changed what is on the screen" >&2
    exit 1
}
echo "ok: merging faces changes nothing on the screen but rounding"
# Playing together: a server holds the world, two players join it and dig,
# and everybody ends with the same world; then one of them hosts instead.
port=$((24000 + $$ % 4000))
together() { # $1: a name for the logs, $2: how many sit down in all; the host is already up on $port
    dig="20:pitch:-120,40:break,45:break,50:break,55:break,60:break,65:break,70:break,75:break,80:break,85:break,90:break"
    for who in Ana Bia; do
        run "$1, $who" WARDLIGHT_JOIN="127.0.0.1:$port" WARDLIGHT_PLAYER_NAME="$who" HEADLESS_PLAY="$dig,200:walk:1,300:walk:0" \
            HEADLESS_FRAMES=400 &
    done
    wait %2 %3 || { echo "test.sh: a player of $1 failed" >&2; exit 1; }
    wait %1 || { cat "$work/$1.host.log"; echo "test.sh: the host of $1 failed" >&2; exit 1; }
    sum=$(grep -h -o 'world sum [0-9a-f]*' "$work/$1.host.log" "$work/$1, Ana.log" "$work/$1, Bia.log" | sort -u)
    if [ "$(echo "$sum" | wc -l)" != 1 ] || [ -z "$sum" ] || ! grep -q 'carrying 1 kinds' "$work/$1, Bia.log" ||
        [ "$(grep -c ' joined$' "$work/$1.host.log")" != "$2" ] || [ "$(grep -c ' left$' "$work/$1.host.log")" != 2 ] ||
        [ "$(grep -h -c '^blocks: 0 numbers from the host were out of bounds' "$work/$1, Ana.log" "$work/$1, Bia.log" | sort -u)" != 1 ]; then
        cat "$work/$1.host.log" "$work/$1, Ana.log" "$work/$1, Bia.log"
        echo "test.sh: $1: the players did not end with the host's world" >&2
        exit 1
    fi
}
WARDLIGHT_SEED=3 WARDLIGHT_CHUNKS=8 WARDLIGHT_SERVER_SECONDS=20 timeout 120 "$out/wardlight-server" "$work/server.hpbw" "$port" \
    > "$work/a server.host.log" 2>&1 &
sleep 1
together "a server" 2
[ -s "$work/server.hpbw" ] || { echo "test.sh: the server did not save its world" >&2; exit 1; }
# A player sends only what changed of what it asks for: a few KB a second, not a SharedIo a frame
# (these players draw as fast as they can, so they send more often than a phone at 60).
sent_kb=$(grep -h -o '[0-9]* KB/s out' "$work/a server, Ana.log" | tail -1 | grep -o '^[0-9]*')
if [ -z "$sent_kb" ] || [ "$sent_kb" -gt 8 ]; then
    grep -h 'network at the last count' "$work/a server, Ana.log"
    echo "test.sh: a player sent ${sent_kb:-?} KB a second" >&2
    exit 1
fi
echo "ok: a player sends $sent_kb KB a second"
# Two players of the same name: the second is told apart on everyone's screen.
WARDLIGHT_SEED=3 WARDLIGHT_CHUNKS=8 WARDLIGHT_SERVER_SECONDS=8 timeout 60 "$out/wardlight-server" "$work/names.hpbw" "$port" \
    > "$work/names.host.log" 2>&1 &
sleep 1
for id in 601 602; do
    env EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 WARDLIGHT_JOIN="127.0.0.1:$port" WARDLIGHT_PLAYER_NAME=Caco WARDLIGHT_PLAYER_ID=$id \
        timeout 60 "$out/blocks-headless" 160 120 30 120 > "$work/names, $id.log" 2>&1 &
    sleep 1
done
wait
if ! grep -q '^blocks: Caco joined$' "$work/names.host.log" || ! grep -q '^blocks: Caco 2 joined$' "$work/names.host.log"; then
    cat "$work/names.host.log"
    echo "test.sh: two players of the same name were not told apart" >&2
    exit 1
fi
echo "ok: two players of the same name, told apart"
# What no client of ours says is let go, and the server goes on.
WARDLIGHT_SERVER_SECONDS=12 timeout 60 "$out/wardlight-server" "$work/probed.hpbw" "$port" > "$work/probed.log" 2>&1 &
sleep 1
python3 "$here/tools/net_probe.py" "$port" || { cat "$work/probed.log"; exit 1; }
wait %1 || { cat "$work/probed.log"; echo "test.sh: the server did not survive what it was told" >&2; exit 1; }
echo "ok: a server told nonsense"
# Another build of the same protocol (its state laid out the other way
# round): it tells how, the players copy by a plan, and they end with the
# host's world, no number out of bounds.
WARDLIGHT_SEED=3 WARDLIGHT_CHUNKS=8 WARDLIGHT_SERVER_SECONDS=20 WARDLIGHT_TEST_LAYOUT=1 timeout 120 "$out/wardlight-server" \
    "$work/other build.hpbw" "$port" > "$work/another build's server.host.log" 2>&1 &
sleep 1
together "another build's server" 2
if [ "$(grep -c 'laid out otherwise: told how the state is' "$work/another build's server.host.log")" != 2 ] ||
    ! grep -q '^blocks: the host is another build: its state is copied by a plan of' "$work/another build's server, Ana.log"; then
    cat "$work/another build's server.host.log"
    echo "test.sh: another build's server did not describe its state, or a player did not copy by it" >&2
    exit 1
fi
echo "ok: another build's server"
# A host of another protocol says which update it is, and the game ends
# saying so (exit code 6): the app and the PC tell the player which.
WARDLIGHT_SEED=3 WARDLIGHT_CHUNKS=8 WARDLIGHT_SERVER_SECONDS=6 WARDLIGHT_TEST_PROTOCOL=99 WARDLIGHT_TEST_UPDATE=999 \
    timeout 60 "$out/wardlight-server" "$work/newer.hpbw" "$port" > "$work/a newer host.host.log" 2>&1 &
sleep 1
code=0
env EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 WARDLIGHT_JOIN="127.0.0.1:$port" WARDLIGHT_PLAYER_NAME=Ana \
    timeout 60 "$out/blocks-headless" 160 120 30 60 > "$work/a newer host.log" 2>&1 || code=$?
wait %1
if [ "$code" != 6 ] || ! grep -q "could not join .*: the host runs update 999 (protocol 99) and this game update [0-9]* (protocol [0-9]*)" \
    "$work/a newer host.log"; then
    cat "$work/a newer host.log"
    echo "test.sh: a host of another version was not named (exit $code)" >&2
    exit 1
fi
echo "ok: a newer host, named"
# The server as whoever runs it has it: room for one, commands typed at it,
# a player sent away and not let back, and copies of the save.
mkfifo "$work/console"
WARDLIGHT_SEED=3 WARDLIGHT_CHUNKS=8 WARDLIGHT_SERVER_SECONDS=30 WARDLIGHT_MAX_PLAYERS=1 timeout 120 "$out/wardlight-server" \
    "$work/server.hpbw" "$port" < "$work/console" > "$work/run.log" 2>&1 &
exec 9> "$work/console"
sleep 1
join() { # $1: a name for the log, $2: the player; the rest: settings. Says how the game ended.
    name=$1 who=$2
    shift 2
    env EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 WARDLIGHT_JOIN="127.0.0.1:$port" WARDLIGHT_PLAYER_NAME="$who" "$@" \
        timeout 120 "$out/blocks-headless" 160 120 30 600 > "$work/$name.log" 2>&1 || true
}
join "run, Ana" Ana WARDLIGHT_PLAYER_ID=501 &
sleep 2
join "run, Bia" Bia WARDLIGHT_PLAYER_ID=502 HEADLESS_FRAMES=40
echo "players" >&9
echo "nonsense" >&9
echo "ban ana" >&9
sleep 1
wait %2
join "run, Ana again" Ana WARDLIGHT_PLAYER_ID=501
echo "bans" >&9
echo "backup" >&9
sleep 1
echo "pardon Ana" >&9
echo "stop" >&9
exec 9>&-
wait %1 || { cat "$work/run.log"; echo "test.sh: the server did not stop well when told to" >&2; exit 1; }
if ! grep -q 'the host has no room for another player' "$work/run, Bia.log" ||
    ! grep -q 'left the game: the host does not let this player in' "$work/run, Ana.log" ||
    ! grep -q 'could not join.*the host does not let this player in' "$work/run, Ana again.log" ||
    ! grep -q '1 playing, room for 1' "$work/run.log" || ! grep -q 'no such command: nonsense' "$work/run.log" ||
    ! grep -q 'Ana (.*) is gone: banned' "$work/run.log" || ! grep -q '^blocks: 1 not let in' "$work/run.log" ||
    ! grep -q 'kept a copy of the world as it was' "$work/run.log" || ! grep -q '^blocks: kept a copy of the world (' "$work/run.log" ||
    ! grep -q '1 let back in' "$work/run.log" || ! grep -q 'server stopped, world saved' "$work/run.log" ||
    [ ! -s "$work/server.hpbw.bak1" ] || [ ! -s "$work/server.hpbw.bak2" ] || [ -e "$work/server.hpbw.banned" ]; then
    cat "$work/run.log" "$work/run, Ana.log" "$work/run, Bia.log" "$work/run, Ana again.log"
    echo "test.sh: the server did not do what it was told" >&2
    exit 1
fi
echo "ok: a server run by hand"
# A large world shared: each player is sent the chunks near where they
# have been and no others, ends with the very ones the server counts for
# them, and the server makes no more of the world than was needed.
WARDLIGHT_SEED=3 WARDLIGHT_CHUNKS=24 WARDLIGHT_SERVER_SECONDS=14 WARDLIGHT_TEST_FORMS=1 timeout 120 "$out/wardlight-server" \
    "$work/large.hpbw" "$port" > "$work/large.log" 2>&1 &
sleep 1
for who in Ana Bia; do # at the screen's pace: they dig, walk a few chunks away, and stand a while
    env EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 WARDLIGHT_JOIN="127.0.0.1:$port" WARDLIGHT_PLAYER_NAME="$who" \
        HEADLESS_PLAY="10:pitch:-120,20:break,25:break,30:break,40:pitch:0,45:yaw:80,50:walk:1,50:jump:1,170:walk:0,171:jump:0" \
        timeout 120 "$out/blocks-headless" 160 120 30 270 > "$work/large, $who.log" 2>&1 &
done
wait %2 %3 || { cat "$work/large, Ana.log" "$work/large, Bia.log"; echo "test.sh: a player of the large world failed" >&2; exit 1; }
wait %1 || { cat "$work/large.log"; echo "test.sh: the server of the large world failed" >&2; exit 1; }
for who in Ana Bia; do
    mine=$(sed -n 's/^blocks: has \([0-9]* of 576 chunks, sum [0-9a-f]*\)$/\1/p' "$work/large, $who.log")
    theirs=$(sed -n "s/^blocks: $who had \\([0-9]* of 576 chunks, sum [0-9a-f]*\\) (0 more had changed since)\$/\\1/p" "$work/large.log")
    count=${mine%% *}
    # The blocks with a form around the start (WARDLIGHT_TEST_FORMS) came with the chunks, as the server has them.
    my_forms=$(sed -n 's/^blocks: has \([0-9]*\) blocks with a form$/\1/p' "$work/large, $who.log")
    their_forms=$(sed -n "s/^blocks: $who had \\([0-9]*\\) blocks with a form\$/\\1/p" "$work/large.log")
    if [ -z "$my_forms" ] || [ "$my_forms" != "$their_forms" ] || [ "$my_forms" -lt 40 ]; then
        cat "$work/large.log" "$work/large, $who.log"
        echo "test.sh: $who did not get the blocks' forms as the server has them" >&2
        exit 1
    fi
    if [ -z "$mine" ] || [ "$mine" != "$theirs" ] || [ "$count" -lt 50 ] || [ "$count" -ge 400 ] ||
        ! grep -q '^blocks: ok' "$work/large, $who.log" ||
        ! grep -q '^blocks: 0 numbers from the host were out of bounds' "$work/large, $who.log"; then
        cat "$work/large.log" "$work/large, $who.log"
        echo "test.sh: $who did not end with the chunks near them as the server has them" >&2
        exit 1
    fi
done
made=$(sed -n 's/^blocks: \([0-9]*\) of 576 chunks of the world were made.*/\1/p' "$work/large.log")
if [ -z "$made" ] || [ "$made" -ge 400 ]; then
    cat "$work/large.log"
    echo "test.sh: the server made the whole large world for two players near each other" >&2
    exit 1
fi
echo "ok: a large world shared"
# Stopped while its console is still open and silent (a terminal nobody is
# typing at): it ends at once, not when someone presses Enter.
mkfifo "$work/quiet"
sleep 30 > "$work/quiet" &
WARDLIGHT_SERVER_SECONDS=2 timeout 15 "$out/wardlight-server" "$work/quiet.hpbw" "$port" < "$work/quiet" > "$work/quiet.log" 2>&1 ||
    { cat "$work/quiet.log"; echo "test.sh: the server did not stop while its console was open" >&2; exit 1; }
kill %1 2> /dev/null || true
wait %1 2> /dev/null || true
grep -q 'server stopped, world saved' "$work/quiet.log" || { cat "$work/quiet.log"; exit 1; }
echo "ok: a server stopped with its console open"
# Run as a service (docs/server.md): no keyboard, the commands come through
# the FIFO WARDLIGHT_CONSOLE names, which the server makes; two writers in
# turn, and the second's "stop" ends it, saved.
WARDLIGHT_CONSOLE="$work/console" WARDLIGHT_SERVER_SECONDS=30 timeout 40 "$out/wardlight-server" "$work/service.hpbw" "$port" \
    < /dev/null > "$work/service.log" 2>&1 &
service=$! service_from=$(date +%s)
for wait_fifo in 1 2 3 4 5 6 7 8 9 10; do [ -p "$work/console" ] && break; sleep 0.5; done
echo players > "$work/console"
sleep 1
echo stop > "$work/console"
wait $service || { cat "$work/service.log"; echo "test.sh: the server run as a service did not stop by its console" >&2; exit 1; }
[ $(($(date +%s) - service_from)) -lt 20 ] && grep -q 'commands are read from' "$work/service.log" && grep -q '0 playing' "$work/service.log" &&
    grep -q 'server stopped, world saved' "$work/service.log" || { cat "$work/service.log"; exit 1; }
echo "ok: a server's commands through its FIFO"
# The host stands still for four seconds (Android in the background): the
# one who joined is told and goes on by itself; then the host closes the
# game, and the one who joined is told that too (exit code 4).
env EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 WARDLIGHT_HOST="$port" WARDLIGHT_PLAYER_NAME=Caco HEADLESS_AWAY=200:4000 \
    WARDLIGHT_SAVE="$work/stepped.hpbw" timeout 120 "$out/blocks-headless" 160 120 30 500 > "$work/away.host.log" 2>&1 < /dev/null &
sleep 2
code=0
env EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 WARDLIGHT_JOIN="127.0.0.1:$port" WARDLIGHT_PLAYER_NAME=Ana \
    timeout 120 "$out/blocks-headless" 160 120 30 100000 > "$work/away.log" 2>&1 < /dev/null || code=$?
wait %1 || { cat "$work/away.host.log"; echo "test.sh: the host that stood still failed" >&2; exit 1; }
if ! grep -q '^blocks: the host stepped away$' "$work/away.log" || ! grep -q '^blocks: the host is back$' "$work/away.log" ||
    ! grep -q '^blocks: left the game: the host closed the game$' "$work/away.log" || [ "$code" != 4 ] ||
    ! grep -q 'standing still; the others were told' "$work/away.host.log"; then
    cat "$work/away.host.log" "$work/away.log"
    echo "test.sh: the one who joined was not told the host stepped away, came back and closed (exit $code)" >&2
    exit 1
fi
echo "ok: a host that steps away and closes"
# Found without typing: a server with a password says who may join, and a
# listener on this machine hears its world, its host and the password.
echo "segredo achado" | "$out/wardlight-server" --set-password "$work/Vale Azul.hpbw" > /dev/null
WARDLIGHT_FIND_PORT=$((port + 1)) WARDLIGHT_FIND_TO=127.0.0.1 WARDLIGHT_SERVER_NAME=Caco WARDLIGHT_SERVER_SECONDS=8 \
    timeout 60 "$out/wardlight-server" "$work/Vale Azul.hpbw" "$port" > "$work/found.host.log" 2>&1 < /dev/null &
sleep 1
WARDLIGHT_FIND_PORT=$((port + 1)) timeout 30 "$out/wardlight-server" --find 4 > "$work/found.log" 2>&1 < /dev/null
wait %1 || true
if ! grep -q "^blocks: found \"Vale Azul\" by Caco at 127.0.0.1:$port, 0 of 32 playing, with a password$" "$work/found.log"; then
    cat "$work/found.log" "$work/found.host.log"
    echo "test.sh: the server was not found on the local network" >&2
    exit 1
fi
echo "ok: a server found without typing"
# The PC's menu for playing together, driven by its keys (Esc, down, Enter):
# Play together opens this world to others; Join a game takes a code typed
# in; hosting, Stop hosting plays alone again. The game says what the PC
# would start next (platform_sdl.c runs itself again so).
menu() { # $1: a name for the log; the rest: settings
    name=$1
    shift
    env EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 HEADLESS_SCREENS=1 HEADLESS_RESTART=1 "$@" \
        timeout 120 "$out/blocks-headless" 320 240 30 120 > "$work/$name.log" 2>&1 < /dev/null ||
        { cat "$work/$name.log"; echo "test.sh: $name failed" >&2; exit 1; }
}
menu "menu, host" WARDLIGHT_SAVE="$work/menu.hpbw" HEADLESS_KEYS="30:1,32:5,34:5,36:3,40:3"
menu "menu, join" WARDLIGHT_SAVE="$work/menu.hpbw" HEADLESS_KEYS="30:1,32:5,34:5,36:5,38:3,46:3" \
    HEADLESS_TEXT="42:$("$out/wardlight-server" --invite 127.0.0.1 "$port")"
menu "menu, stop hosting" WARDLIGHT_SAVE="$work/menu.hpbw" WARDLIGHT_HOST="$port" HEADLESS_KEYS="30:1,32:5,34:5,36:3,40:3"
if ! grep -q '^blocks: start again: host$' "$work/menu, host.log" ||
    ! grep -q "^blocks: start again: join 127.0.0.1:$port$" "$work/menu, join.log" ||
    ! grep -q '^blocks: start again: alone$' "$work/menu, stop hosting.log"; then
    cat "$work/menu, host.log" "$work/menu, join.log" "$work/menu, stop hosting.log"
    echo "test.sh: the PC's menu did not ask to host, join and play alone" >&2
    exit 1
fi
echo "ok: the PC's menu for playing together"
# Walking in someone's game: the player is foretold (predict.c), and the
# lag the test record reports is the prediction's error, measured (not 0)
# and small (under a metre on this machine).
WARDLIGHT_SEED=3 WARDLIGHT_CHUNKS=8 WARDLIGHT_SERVER_SECONDS=15 timeout 60 "$out/wardlight-server" "$work/lag.hpbw" "$port" \
    > "$work/lag.host.log" 2>&1 < /dev/null &
sleep 1
env EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 WARDLIGHT_JOIN="127.0.0.1:$port" HEADLESS_PLAY="30:walk:1,60:jump:1" \
    timeout 120 "$out/blocks-headless" 160 120 30 200 > "$work/lag.log" 2>&1 < /dev/null || true
wait %1 || true
lag=$(grep -o 'states a second, lag [0-9]* cm' "$work/lag.log" | grep -o '[0-9]* cm' | grep -o '[0-9]*')
if [ -z "$lag" ] || [ "$lag" -lt 1 ] || [ "$lag" -gt 100 ]; then
    cat "$work/lag.log"
    echo "test.sh: the prediction's error was not measured, or was not small (lag ${lag:-none} cm)" >&2
    exit 1
fi
echo "ok: walking in someone's game, foretold within $lag cm"
# A server with a password: kept without the password in it, and only the
# right one gets in.
echo "segredo de teste" | "$out/wardlight-server" --set-password "$work/locked.hpbw" > "$work/locked.log"
if [ ! -s "$work/locked.hpbw.password" ] || grep -q "segredo" "$work/locked.hpbw.password" "$work/locked.log"; then
    cat "$work/locked.log"
    echo "test.sh: the password was not kept, or was kept as it is" >&2
    exit 1
fi
WARDLIGHT_SEED=3 WARDLIGHT_CHUNKS=8 WARDLIGHT_SERVER_SECONDS=25 timeout 120 "$out/wardlight-server" "$work/locked.hpbw" "$port" \
    >> "$work/locked.log" 2>&1 &
sleep 1
join "locked, none" Ana HEADLESS_FRAMES=40
join "locked, wrong" Ana WARDLIGHT_JOIN_PASSWORD="segredo de testes" HEADLESS_FRAMES=40
join "locked, right" Ana WARDLIGHT_JOIN_PASSWORD="segredo de teste" HEADLESS_FRAMES=40
kill %1 2> /dev/null || true
wait %1 2> /dev/null || true
if ! grep -q 'could not join.*the host asks for a password' "$work/locked, none.log" ||
    ! grep -q 'could not join.*the password is wrong' "$work/locked, wrong.log" ||
    ! grep -q '^blocks: ok' "$work/locked, right.log" || ! grep -q 'a password is asked for' "$work/locked.log" ||
    [ "$(grep -c 'a wrong password from' "$work/locked.log")" != 1 ] || [ "$(grep -c ' joined$' "$work/locked.log")" != 1 ] ||
    grep -q "segredo" "$work/locked.log"; then
    cat "$work/locked.log" "$work/locked, none.log" "$work/locked, wrong.log" "$work/locked, right.log"
    echo "test.sh: the server's password did not hold" >&2
    exit 1
fi
echo "ok: a server with a password"
# Words and markers: what one player writes, the other reads, and the server too.
WARDLIGHT_SEED=3 WARDLIGHT_CHUNKS=8 WARDLIGHT_SERVER_SECONDS=25 timeout 120 "$out/wardlight-server" "$work/talk.hpbw" "$port" \
    < "$work/console" > "$work/talk.log" 2>&1 &
exec 9> "$work/console"
sleep 1
join "talk, Bia" Bia WARDLIGHT_PLAYER_ID=502 HEADLESS_SCREENS=1 &
sleep 2
echo "say bem-vindos" >&9
join "talk, Ana" Ana WARDLIGHT_PLAYER_ID=501 HEADLESS_SCREENS=1 HEADLESS_SAY="  olá, Bia!  " \
    HEADLESS_PLAY="60:say:0,70:say:2,80:say:0,81:say:0,82:say:0,83:say:0,84:say:0,85:say:0,86:say:0,87:say:0"
wait %2
echo "stop" >&9
exec 9>&-
wait %1 || { cat "$work/talk.log"; echo "test.sh: the server of the talk did not stop well" >&2; exit 1; }
if ! grep -q '^blocks: <Ana> olá, Bia!$' "$work/talk, Bia.log" || ! grep -q '^blocks: Ana marked 2 at ' "$work/talk, Bia.log" ||
    ! grep -q '^blocks: <> bem-vindos$' "$work/talk, Bia.log" || ! grep -q '^blocks: <Ana> olá, Bia!$' "$work/talk.log" ||
    [ "$(grep -c "^blocks: <Ana> " "$work/talk, Bia.log")" -gt 4 ] || [ "$(grep -c "^blocks: <Ana> " "$work/talk, Bia.log")" -lt 2 ] ||
    ! grep -q '^blocks: 0 numbers from the host' "$work/talk, Bia.log"; then
    cat "$work/talk.log" "$work/talk, Bia.log" "$work/talk, Ana.log"
    echo "test.sh: what one player said did not reach the other as it should" >&2
    exit 1
fi
echo "ok: words and markers"
# Texture packs played together: the server lists its world's two (one 32
# wide); Bia, on a light screen, chooses that one and is sent it 16 wide,
# then the game's own, then the other, which is kept for this server; the
# server locks one for everyone, and Ana, who comes in after, is shown it
# unasked and cannot choose another.
mkdir -p "$work/packs.hpbw.textures/a_plain" "$work/packs.hpbw.textures/b_dark"
python3 - "$work/packs.hpbw.textures" <<'PNG'
import struct, sys, zlib
def png(path, w, h, rgba):
    raw = b"".join(b"\0" + bytes(rgba) * w for _ in range(h))
    chunk = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
    open(path, "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
                           + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))
d = sys.argv[1]
png(d + "/a_plain/planks.png", 16, 16, (192, 160, 112, 255))
png(d + "/b_dark/stone.png", 32, 32, (32, 32, 32, 255))
png(d + "/b_dark/grass_top.png", 32, 32, (20, 60, 20, 255))
png(d + "/b_dark/dirt.png", 8, 8, (80, 50, 20, 255))
open(d + "/b_dark/pack.txt", "w").write("name = Dark stone\nauthor = Bia\nresolution = 32\n")
PNG
WARDLIGHT_SEED=3 WARDLIGHT_CHUNKS=8 WARDLIGHT_SERVER_SECONDS=30 timeout 120 "$out/wardlight-server" "$work/packs.hpbw" "$port" \
    < "$work/console" > "$work/packs.log" 2>&1 &
exec 9> "$work/console"
sleep 1
env EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 WARDLIGHT_JOIN="127.0.0.1:$port" WARDLIGHT_PLAYER_NAME=Bia WARDLIGHT_PLAYER_ID=502 \
    WARDLIGHT_SERVER_PACKS="$work/bia-packs" HEADLESS_PLAY="30:pack:2,90:pack:0,150:pack:1" timeout 120 "$out/blocks-headless" 160 120 30 420 > "$work/packs, Bia.log" 2>&1 &
for _ in $(seq 100); do # Bia has made her three choices: then the lock
    grep -q '"a_plain"' "$work/packs, Bia.log" 2> /dev/null && break
    sleep 0.2
done
echo "textures b_dark" >&9
sleep 1
env EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 WARDLIGHT_JOIN="127.0.0.1:$port" WARDLIGHT_PLAYER_NAME=Ana WARDLIGHT_PLAYER_ID=501 \
    HEADLESS_PLAY="60:pack:1" timeout 120 "$out/blocks-headless" 160 120 30 150 > "$work/packs, Ana.log" 2>&1 || true
wait %2
echo "textures" >&9
echo "stop" >&9
exec 9>&-
wait %1 || { cat "$work/packs.log"; echo "test.sh: the server of the texture packs did not stop well" >&2; exit 1; }
if ! grep -q '^blocks: texture pack b_dark ("Dark stone" by Bia): 2 pictures 32 wide$' "$work/packs.log" ||
    ! grep -q '^blocks: texture pack b_dark: dirt.png is 8x8, not 32x32' "$work/packs.log" ||
    ! grep -q '^blocks:   b_dark "Dark stone" by Bia, 2 pictures 32 wide (everyone)$' "$work/packs.log" ||
    [ "$(grep -c '^blocks: shown the host.s texture pack "Dark stone", 2 pictures 16 wide (0 left out)$' "$work/packs, Bia.log")" -ne 2 ] ||
    ! grep -q '^blocks: shown the game.s own textures$' "$work/packs, Bia.log" ||
    ! grep -q '^blocks: shown the host.s texture pack "a_plain", 1 pictures 16 wide' "$work/packs, Bia.log" ||
    ! grep -q "^127.0.0.1:$port	a_plain$" "$work/bia-packs" ||
    ! grep -q '^blocks: shown the host.s texture pack "Dark stone", 2 pictures 16 wide' "$work/packs, Ana.log" ||
    grep -q 'a_plain' "$work/packs, Ana.log" || grep -q 'not taken' "$work/packs, Ana.log" "$work/packs, Bia.log" ||
    ! grep -q '^blocks: ok' "$work/packs, Ana.log"; then
    cat "$work/packs.log" "$work/packs, Bia.log" "$work/packs, Ana.log"
    echo "test.sh: the texture packs did not go as they should" >&2
    exit 1
fi
echo "ok: texture packs in a game played together"
# Land (land.c): Ana claims the land round her by saying so, and digs in
# it; Bia, who comes after, digs there too and nothing comes off, and her
# screen is told whose land it is; the server keeps the claim in its save.
mkfifo "$work/land console"
WARDLIGHT_SEED=3 WARDLIGHT_CHUNKS=8 WARDLIGHT_SERVER_SECONDS=40 timeout 120 "$out/wardlight-server" "$work/land.hpbw" "$port" \
    < "$work/land console" > "$work/land.log" 2>&1 &
exec 9> "$work/land console"
sleep 1
dig="40:pitch:-120,60:break,65:break,70:break,75:break,80:break,85:break,90:break,95:break,100:break,105:break,110:break,115:break"
env EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 WARDLIGHT_JOIN="127.0.0.1:$port" WARDLIGHT_PLAYER_NAME=Ana WARDLIGHT_PLAYER_ID=701 \
    HEADLESS_SCREENS=1 HEADLESS_SAY="/terreno novo 6" HEADLESS_PLAY="30:say:0,$dig" timeout 120 "$out/blocks-headless" 160 120 30 400 > "$work/land, Ana.log" 2>&1 &
for _ in $(seq 100); do # her land is claimed: then Bia
    grep -q '^blocks: told about land: 3 Ana' "$work/land, Ana.log" 2> /dev/null && break
    sleep 0.2
done
env EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 WARDLIGHT_JOIN="127.0.0.1:$port" WARDLIGHT_PLAYER_NAME=Bia WARDLIGHT_PLAYER_ID=702 \
    HEADLESS_PLAY="$dig" timeout 120 "$out/blocks-headless" 160 120 30 200 > "$work/land, Bia.log" 2>&1 || true
wait %2
echo "lands" >&9
echo "stop" >&9
exec 9>&-
wait %1 || { cat "$work/land.log"; echo "test.sh: the server of the land did not stop well" >&2; exit 1; }
printf 'lands\nstop\n' | WARDLIGHT_SEED=3 WARDLIGHT_CHUNKS=8 WARDLIGHT_SERVER_SECONDS=10 timeout 60 "$out/wardlight-server" \
    "$work/land.hpbw" "$port" > "$work/land again.log" 2>&1 || true
if ! grep -q '^blocks: land: claim 0 of Ana, in -1: ' "$work/land.log" ||
    ! grep -q '^blocks: land: claim 0 of Ana, in -1: ' "$work/land again.log" ||
    ! grep -q '^blocks: land: Bia may not break in the land of Ana' "$work/land.log" ||
    ! grep -q '^blocks: told about land: 0 Ana  1$' "$work/land, Bia.log" ||
    ! grep -q 'carrying 0 kinds' "$work/land, Bia.log" || ! grep -q 'carrying 1 kinds' "$work/land, Ana.log" ||
    grep -q '/terreno' "$work/land, Bia.log" || ! grep -q '^blocks: ok' "$work/land, Bia.log"; then
    cat "$work/land.log" "$work/land again.log" "$work/land, Ana.log" "$work/land, Bia.log"
    echo "test.sh: a player changed someone's land, or the land was not kept" >&2
    exit 1
fi
echo "ok: a player without leave changes nothing in another's land"
# A group: Bia (first in, the first seat) invites Ana (the second), who says yes; it ends when Bia goes.
WARDLIGHT_SEED=3 WARDLIGHT_CHUNKS=8 WARDLIGHT_SERVER_SECONDS=30 timeout 120 "$out/wardlight-server" "$work/group.hpbw" "$port" \
    > "$work/group.log" 2>&1 < /dev/null &
sleep 1
join "group, Bia" Bia WARDLIGHT_PLAYER_ID=502 HEADLESS_SCREENS=1 HEADLESS_PLAY="150:group:257" &
sleep 2
join "group, Ana" Ana WARDLIGHT_PLAYER_ID=501 HEADLESS_SCREENS=1 HEADLESS_PLAY="200:group:2"
wait %2
kill %1 2> /dev/null || true
wait %1 2> /dev/null || true
if ! grep -q "^blocks: Ana is in Bia's group now" "$work/group.log" || ! grep -q "^blocks: Bia left their group" "$work/group.log" ||
    ! grep -q '^blocks: 0 numbers from the host' "$work/group, Bia.log" || ! grep -q '^blocks: ok' "$work/group, Ana.log"; then
    cat "$work/group.log" "$work/group, Bia.log" "$work/group, Ana.log"
    echo "test.sh: the two did not make a group" >&2
    exit 1
fi
echo "ok: a group"
# The other side with two players: both are taken to it (a place of its
# own, beside the world) and come back, and everybody still ends with the
# host's world. The host also makes each state the whole way, as it did
# before each place's state was gathered once a send, and the two must be
# the same, byte for byte (WARDLIGHT_SEND_CHECK).
WARDLIGHT_SEND_CHECK=1 WARDLIGHT_SEED=3 WARDLIGHT_CHUNKS=8 WARDLIGHT_SERVER_SECONDS=20 WARDLIGHT_TEST_OTHER_SIDE=30:90 timeout 120 "$out/wardlight-server" \
    "$work/other.hpbw" "$port" > "$work/the other side.host.log" 2>&1 &
sleep 1
# They join by invite code this time.
code=$("$out/wardlight-server" --invite 127.0.0.1 "$port")
for who in Ana Bia; do
    run "the other side, $who" WARDLIGHT_JOIN="$code" WARDLIGHT_PLAYER_NAME="$who" \
        HEADLESS_PLAY="100:walk:1,200:walk:0" HEADLESS_FRAMES=1500 &
done
wait %2 %3 || { echo "test.sh: a player of the other side failed" >&2; exit 1; }
wait %1 || { cat "$work/the other side.host.log"; echo "test.sh: the host of the other side failed" >&2; exit 1; }
sum=$(grep -h -o 'world sum [0-9a-f]*' "$work/the other side.host.log" "$work/the other side, Ana.log" "$work/the other side, Bia.log" | sort -u)
for who in Ana Bia; do
    if [ "$(grep -c "in another place now" "$work/the other side, $who.log")" != 2 ] ||
        ! grep -q '^blocks: 0 numbers from the host were out of bounds' "$work/the other side, $who.log"; then
        cat "$work/the other side.host.log" "$work/the other side, $who.log"
        echo "test.sh: $who did not go to the other side and back" >&2
        exit 1
    fi
    # The test record's numbers: the way to the host and back was timed.
    grep -q '^blocks: network at the last count: ping [0-9][0-9]* ms, [1-9]' "$work/the other side, $who.log" ||
        { grep 'network at the last count' "$work/the other side, $who.log"; echo "test.sh: $who's game did not time the network" >&2; exit 1; }
done
if [ "$(echo "$sum" | wc -l)" != 1 ] || [ -z "$sum" ] || ! grep -q 'woke up on the other side' "$work/the other side.host.log" ||
    ! grep -q 'back from the other side' "$work/the other side.host.log" ||
    ! grep -q '^blocks: invite code ' "$work/the other side.host.log" ||
    ! grep -q '^blocks: send check: [1-9][0-9]* states made both ways, 0 differed' "$work/the other side.host.log"; then
    cat "$work/the other side.host.log"
    echo "test.sh: the players did not come back to the host's world" >&2
    exit 1
fi
echo "ok: the other side, together"
# One of the two taken alone: only that one's world changes, the other goes
# on in the world, and both end with the host's world.
WARDLIGHT_SEND_CHECK=1 WARDLIGHT_SEED=3 WARDLIGHT_CHUNKS=8 WARDLIGHT_SERVER_SECONDS=20 WARDLIGHT_TEST_OTHER_SIDE=30:150:1 timeout 120 "$out/wardlight-server" \
    "$work/alone.hpbw" "$port" > "$work/taken alone.host.log" 2>&1 &
sleep 1
for who in Ana Bia; do
    run "taken alone, $who" WARDLIGHT_JOIN="127.0.0.1:$port" WARDLIGHT_PLAYER_NAME="$who" \
        HEADLESS_PLAY="100:walk:1,200:walk:0" HEADLESS_FRAMES=1500 &
done
wait %2 %3 || { echo "test.sh: a player of the one taken alone failed" >&2; exit 1; }
wait %1 || { cat "$work/taken alone.host.log"; echo "test.sh: the host of the one taken alone failed" >&2; exit 1; }
sum=$(grep -h -o 'world sum [0-9a-f]*' "$work/taken alone.host.log" "$work/taken alone, Ana.log" "$work/taken alone, Bia.log" | sort -u)
moves=$(for who in Ana Bia; do grep -c "in another place now" "$work/taken alone, $who.log" || true; done | sort | tr '\n' ' ')
if [ "$moves" != "0 2 " ] || [ "$(echo "$sum" | wc -l)" != 1 ] || [ -z "$sum" ] ||
    [ "$(cat "$work/taken alone, Ana.log" "$work/taken alone, Bia.log" | grep -c '^blocks: 0 numbers from the host were out of bounds')" != 2 ] ||
    [ "$(grep -c 'woke up on the other side' "$work/taken alone.host.log")" != 1 ] ||
    ! grep -q '^blocks: send check: [1-9][0-9]* states made both ways, 0 differed' "$work/taken alone.host.log"; then
    cat "$work/taken alone.host.log" "$work/taken alone, Ana.log" "$work/taken alone, Bia.log"
    echo "test.sh: one player alone did not go to the other side and back (places changed: $moves)" >&2
    exit 1
fi
echo "ok: the other side, one taken alone"
echo "ok: each state made on its place's is the one made the whole way"
# A world with mods, played together (mods_net.c): they run at the server
# alone, its script with them; whoever joins loads none of its own (not
# even with WARDLIGHT_MODS) and is told, as data, the things it draws and
# the mod's sounds, decoded (here one of the game's own, as a mod's break).
mkdir -p "$work/mods together" && cp -r "$here/../mods/example" "$work/mods together/"
mkdir -p "$work/mods together/example/sounds/sfx" && cp "$here/tests/tone.ogg" "$work/mods together/example/sounds/sfx/break.ogg" # a plain tone made for the tests
WARDLIGHT_MODS="$work/mods together" WARDLIGHT_SEED=3 WARDLIGHT_CHUNKS=8 WARDLIGHT_SERVER_SECONDS=12 timeout 120 \
    "$out/wardlight-server" "$work/modded.hpbw" "$port" > "$work/mods together.host.log" 2>&1 &
sleep 1
run "mods together, Ana" WARDLIGHT_JOIN="127.0.0.1:$port" WARDLIGHT_PLAYER_NAME=Ana WARDLIGHT_MODS="$work/mods together" \
    HEADLESS_SCREENS=1 HEADLESS_FRAMES=200
wait %1 || { cat "$work/mods together.host.log"; echo "test.sh: the server with mods failed" >&2; exit 1; }
if ! grep -q '^blocks: 1 mods, 2 new things' "$work/mods together.host.log" ||
    ! grep -q '^blocks: 1 Lua and 0 WebAssembly scripts' "$work/mods together.host.log" ||
    ! grep -q '^blocks: a script says: Example mod' "$work/mods together.host.log" ||
    ! grep -q '^blocks: 1 mod sounds to send whoever joins' "$work/mods together.host.log" ||
    ! grep -q "^blocks: the host's mod sounds: 1, [0-9]* KB" "$work/mods together, Ana.log" ||
    ! grep -q "^blocks: the host's mods: 2 things, [0-9]* recipes, 3 pictures to come" "$work/mods together, Ana.log" ||
    grep -q 'Lua and\|new things\|make no sense' "$work/mods together, Ana.log" || ! grep -q '^blocks: ok' "$work/mods together, Ana.log"; then
    cat "$work/mods together.host.log" "$work/mods together, Ana.log"
    echo "test.sh: the mods were not played together as they should" >&2
    exit 1
fi
echo "ok: mods run at the host, and whoever joins draws and hears them from data"
# And a host that lies to whoever joins: states, events and chunks full of
# rubbish (tools/net_rogue.py). The game, built with the sanitizers so that
# one read outside a table stops it, plays on with its own screens up and
# leaves in words when the host stops making sense.
gcc -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer -w \
    -o "$out/blocks-headless-checked" "$here/tools/headless.c" "$here/blocks.c" "$out/lua.o" "$out/wasm3.o" -lEGL -lm -pthread
state_size=$(grep -o 'a state of [0-9]*' "$work/probed.log" | grep -o '[0-9]*$')
python3 "$here/tools/net_rogue.py" "$port" "$state_size" > "$work/rogue.log" 2>&1 &
sleep 1
env ASAN_OPTIONS=detect_leaks=0 EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 WARDLIGHT_JOIN="127.0.0.1:$port" HEADLESS_SCREENS=1 \
    timeout 300 "$out/blocks-headless-checked" 320 240 0 5000 > "$work/lied to.log" 2>&1 || lied_code=$?
# It leaves the lying host as a lost connection (exit code 5); anything else is the game stopped by the lies.
[ "${lied_code:-0}" = 5 ] ||
    { cat "$work/lied to.log" "$work/rogue.log"; echo "test.sh: a host's lies stopped the game (exit ${lied_code:-0})" >&2; exit 1; }
wait %1 || { cat "$work/lied to.log" "$work/rogue.log"; echo "test.sh: the game left the lying host early" >&2; exit 1; }
if ! grep -q '^blocks: ok' "$work/lied to.log" || ! grep -q 'the host sent a state that makes no sense' "$work/lied to.log" ||
    grep -q '^blocks: 0 numbers from the host' "$work/lied to.log"; then
    cat "$work/lied to.log"
    echo "test.sh: the game did not see through the lying host" >&2
    exit 1
fi
echo "ok: a host that lies"
# The same world again, hosted by a player's own game this time.
env EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 WARDLIGHT_HOST="$port" WARDLIGHT_PLAYER_NAME=Caco \
    WARDLIGHT_SAVE="$work/server.hpbw" timeout 120 "$out/blocks-headless" 160 120 60 1100 > "$work/a hosted game.host.log" 2>&1 &
sleep 2
together "a hosted game" 3
grep -q '^blocks: ok' "$work/a hosted game.host.log" || { cat "$work/a hosted game.host.log"; echo "test.sh: the hosted game did not end well" >&2; exit 1; }
echo "ok: a hosted game"
# Many players: the load test (tools/load.sh), with its own build of more
# seats than a game has, and a few bots for a few seconds.
# It also checks each state against the one made the whole way.
WARDLIGHT_SEND_CHECK=1 LOAD_SECONDS=4 LOAD_PORT=$((port + 400)) "$here/tools/load.sh" 6 > "$work/load.log" 2>&1 || true
grep -q "bots: 6 played to the end, 0 dropped, 0 could not join" "$work/load.log" && grep -q "6 players, .* ms CPU a step" "$work/load.log" &&
    grep -q "send chunks .*, gather .*, states .*, out" "$work/load.log" && grep -q "send check: [1-9][0-9]* states made both ways, 0 differed" "$work/load.log" ||
    { cat "$work/load.log"; echo "test.sh: the load test did not play to the end" >&2; exit 1; }
echo "ok: the load test, 6 bots"
echo "test.sh: all passed"
