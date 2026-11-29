/* Wardlight: starting the game again as someone who hosts, or who joins
 * someone's game, or alone (the PC's menu: screens.c asks, platform_sdl.c
 * does it). The game's memory cannot be made new in the same program, so
 * the program runs again with other arguments, the way the phone's app
 * runs each game anew. Passwords go in the environment, never in the
 * arguments, which other programs on the machine can read.
 * Kept apart so the tests can build it. */

#include <string.h>
#include "platform.h" /* RESTART_* */

/* The arguments to start again with: argv without what said how to play
 * together before (--host [port], --join <address>, --password <text>),
 * and without the world (--world <file>) when another is chosen or none
 * (RESTART_WORLD, RESTART_TITLE), then what kind asks for (RESTART_*):
 * address is the game joined (RESTART_JOIN) or the world's save
 * (RESTART_WORLD). out has room for max pointers and ends with NULL; the
 * strings are argv's own and address. Returns how many, or -1 when they do
 * not fit. */
static int restart_args(int argc, char** argv, int kind, char* address, char** out, int max) {
    static char host_flag[] = "--host", join_flag[] = "--join", world_flag[] = "--world";
    int n = 0;
    if (argc < 1 || max < 2) return -1;
    out[n++] = argv[0];
    for (int i = 1; i < argc; i++) {
        const char* a = argv[i];
        int has_next = i + 1 < argc;
        if (!strcmp(a, "--join") || !strcmp(a, "--password") ||
            (!strcmp(a, "--world") && (kind == RESTART_WORLD || kind == RESTART_TITLE))) {
            if (has_next) i++;
            continue;
        }
        if (!strcmp(a, "--host")) {
            if (has_next && argv[i + 1][0] >= '1' && argv[i + 1][0] <= '9') i++; /* its port */
            continue;
        }
        if (n + 1 >= max) return -1;
        out[n++] = argv[i];
    }
    if (kind == RESTART_HOST) {
        if (n + 2 > max) return -1;
        out[n++] = host_flag;
    } else if (kind == RESTART_JOIN) {
        if (!address || !address[0] || n + 3 > max) return -1;
        out[n++] = join_flag;
        out[n++] = address;
    } else if (kind == RESTART_WORLD) {
        if (!address || !address[0] || n + 3 > max) return -1;
        out[n++] = world_flag;
        out[n++] = address;
    }
    out[n] = NULL;
    return n;
}
