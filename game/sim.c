/* Wardlight: the rules of the game, with nothing that draws or plays.
 *
 * Everything that decides what happens is here: the world and how it is
 * made, lamp light, the player's body, the inventory and recipes, the time
 * of day, saves, beacons, ruins and notes, survival, mods, creatures, the
 * survivors in the sanctuaries, the
 * other side, the laboratory and the step that moves it all forward. No OpenGL and no sound device: blocks.c adds those around it
 * for the game people play, tests/test_game.c runs it alone, and a server
 * will too.
 *
 * A game is a Game (step.c): game_init, then game_step once per frame with
 * the player's SharedIo. What the rules want heard they ask of whoever
 * includes this file, which defines the functions sounds.c lists
 * (play_sound, play_player, say_hint...): audio.c in the game, empty ones
 * where nothing is heard.
 *
 * One translation unit: the parts below are included in the order they
 * build on each other, and a new part goes in this list. */
#ifndef BLOCKS_SIM_C
#define BLOCKS_SIM_C

#include <ctype.h>
#include <fcntl.h>
#include <pthread.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <sys/mman.h>
#endif
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#ifdef _WIN32
/* Windows (the PC version, through MinGW): its headers name two macros
 * near and far, rename() does not replace a file, and fopen reads a path
 * in the old code page (win_paths.h). */
#include <io.h>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN /* net.c brings its own sockets */
#endif
#include <windows.h>
#undef near
#undef far
#define fsync(fd) _commit(fd)
#include "win_paths.h" /* fopen and the rest that take any letter in a path; replace_file */
#else
#define replace_file(from, to) rename(from, to)
#endif

/* ---- Shared input/statistics file ------------------------------------- */

#include "shared_io.h"

/* ---- The parts ------------------------------------------------------- */

#include "util.c"
#include "prof.c"
#include "world.c"
#include "light.c"
#include "player.c"
#include "sky.c"
#include "seats.c"
#include "inventory.c"
#include "storage.c"
#include "made.c"
#include "drops.c"
#include "sounds.c"
#include "voice_words.c"
#include "save.c"
#include "beacons.c"
#include "zones.c"
#include "ruins.c"
#include "survival.c"
#include "creatures.c"
#include "survivors.c"
#include "materials.c"
#include "laws.c"
#include "pressure.c"
#include "parts.c"
#include "dims.c"
#include "other_side.c"
#include "antessala.c"
#include "portals.c"
#include "key.c"
#include "lab.c"
#include "haven.c"
#include "wards.c"
#include "land.c"
#include "society.c"
#include "voice.c"
#include "saw.c"
#include "chisel.c"
#include "plans.c"
#include "works.c"
#include "build.c"
#include "drafts.c"
#include "step.c"
#include "tips.c"

#endif
