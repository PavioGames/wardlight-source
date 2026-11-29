/* Wardlight on PC (Linux and Windows): blocks.c with SDL2 around it
 * for the window, the OpenGL context, keyboard, mouse, controllers and
 * sound. There is no app around the game here, so the game draws its own
 * screens (BlocksPlatform.game_screens).
 *
 * Usage: blocks [--world <file>] [--seed <n>] [--chunks <8|16|24>]
 *               [--creative] [--peaceful] [--fps <limit>] [--size <w>x<h>]
 *               [--name <player name>] [--host [port]] [--join <address or code>]
 *               [--password <text>]
 * Without --world the game keeps one world in the user's data folder. Sound
 * files are read from a "media" folder next to the program, if there is one.
 *
 * Controls: WASD to walk, the mouse to look, left button to break (hold to
 * keep hitting), right button to place or eat, Space to jump, the wheel or
 * 1-9 for the hotbar, E for the inventory, Esc for the menu, F3 for the
 * statistics, R for the saw's next shape. A controller works too. Esc's menu also hosts this world or
 * joins someone's: the game then runs itself again so (restart.c). */
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#include "win_paths.h" /* fopen and the rest that take any letter in a path */
#define mkdir(d) win_mkdir(d)
#endif
#include "platform.h"
#include "shared_io.h"

static SDL_Window* window;
static AudioRing* ring;
static PlatformInput input;
static SDL_GameController* pad;
static int captured;

static void* get_proc(const char* name) { return SDL_GL_GetProcAddress(name); }

static void present(void) { SDL_GL_SwapWindow(window); }

static void capture_pointer(int on) {
    captured = on;
    SDL_SetRelativeMouseMode(on ? SDL_TRUE : SDL_FALSE);
}

static void key_pressed(int key) {
    if (input.key_count < (int)(sizeof input.keys / sizeof input.keys[0])) input.keys[input.key_count++] = key;
}

/* Mouse look: about 0.15 degrees per count, as in the Android app. */
#define LOOK_PER_COUNT 0.0026f
#define STICK_DEAD 0.18f

static float stick(Sint16 v) {
    float f = v / 32767.0f;
    if (f > -STICK_DEAD && f < STICK_DEAD) return 0;
    return f > 0 ? (f - STICK_DEAD) / (1 - STICK_DEAD) : (f + STICK_DEAD) / (1 - STICK_DEAD);
}

static void frame(void* shared, int* width, int* height) {
    SharedIo* io = shared;
    static Uint32 break_held_since;
    static int trigger_down[2];
    static int typing_skip; /* the T that opens the line may also arrive as text: not part of it */
    input.clicks = input.right_clicks = input.wheel = input.key_count = 0;
    typing_skip = 0; /* only the T pressed in this very round of events is not part of the line */
    /* A field on the game's screens has the keys: the keyboard writes into it. */
    static int field_text;
    input.text_in[0] = 0;
    input.backspaces = 0;
    if (input.wants_text && !input.typing && !field_text) SDL_StartTextInput();
    if (!input.wants_text && field_text && !input.typing) SDL_StopTextInput();
    field_text = input.wants_text;
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        switch (e.type) {
        case SDL_QUIT:
            io->quit = 1;
            break;
        case SDL_WINDOWEVENT: /* in front or not: the settings may silence the game while it is not */
            if (e.window.event == SDL_WINDOWEVENT_FOCUS_LOST) input.window_away = 1;
            else if (e.window.event == SDL_WINDOWEVENT_FOCUS_GAINED) input.window_away = 0;
            break;
        case SDL_TEXTINPUT:
            if (field_text && !input.typing) {
                size_t have = strlen(input.text_in), more = strlen(e.text.text);
                if (have + more < sizeof input.text_in) memcpy(input.text_in + have, e.text.text, more + 1);
                break;
            }
            if (input.typing) {
                if (typing_skip && (!strcmp(e.text.text, "t") || !strcmp(e.text.text, "T"))) { typing_skip = 0; break; }
                size_t have = strlen(input.typed), more = strlen(e.text.text);
                if (have + more < sizeof input.typed) memcpy(input.typed + have, e.text.text, more + 1);
            }
            break;
        case SDL_KEYDOWN:
            if (input.typing) { /* a line to the other players: the keyboard writes, nothing else */
                SDL_Keycode k = e.key.keysym.sym;
                if (k == SDLK_BACKSPACE) { /* one whole letter */
                    size_t n = strlen(input.typed);
                    while (n > 0 && ((unsigned char)input.typed[n - 1] & 0xC0) == 0x80) n--;
                    if (n > 0) n--;
                    input.typed[n] = 0;
                } else if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_ESCAPE) {
                    if (k != SDLK_ESCAPE && input.typed[0]) {
                        memcpy(input.said, input.typed, sizeof input.said);
                        input.said_kind = 0;
                        input.said_new = 1;
                    }
                    input.typing = 0;
                    input.typed[0] = 0;
                    SDL_StopTextInput();
                }
                break;
            }
            if (field_text) { /* typing in a field: letters are text, not the game's keys */
                SDL_Keycode k = e.key.keysym.sym;
                if (k == SDLK_BACKSPACE) input.backspaces++;
                else if (k == SDLK_v && (e.key.keysym.mod & KMOD_CTRL)) { /* a code pasted */
                    char* clip = SDL_GetClipboardText();
                    if (clip) {
                        size_t have = strlen(input.text_in);
                        snprintf(input.text_in + have, sizeof input.text_in - have, "%s", clip);
                        SDL_free(clip);
                    }
                } else if (!e.key.repeat && (k == SDLK_ESCAPE || k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_UP ||
                                             k == SDLK_DOWN)) {
                    key_pressed(k == SDLK_ESCAPE ? BLOCKS_KEY_MENU : k == SDLK_UP ? BLOCKS_KEY_UP : k == SDLK_DOWN ? BLOCKS_KEY_DOWN
                                                                                                     : BLOCKS_KEY_CONFIRM);
                }
                break;
            }
            if (e.key.repeat) break;
            if (captured && (io->lab_flags & LAB_BUILD)) { /* the build mode's keys (the held ones are below) */
                SDL_Keycode k = e.key.keysym.sym;
                int shift = (e.key.keysym.mod & KMOD_SHIFT) != 0;
                if (k == SDLK_q) { key_pressed(shift ? BLOCKS_KEY_BUILD_TOOL_BACK : BLOCKS_KEY_BUILD_TOOL); break; }
                if (k == SDLK_n) { key_pressed(BLOCKS_KEY_BUILD_KEEP); break; }
                if (k == SDLK_LEFTBRACKET) { key_pressed(BLOCKS_KEY_BUILD_PREV); break; }
                if (k == SDLK_RIGHTBRACKET) { key_pressed(BLOCKS_KEY_BUILD_NEXT); break; }
                if (k == SDLK_l) { key_pressed(BLOCKS_KEY_BUILD_USE); break; }
                if (k == SDLK_DELETE) { key_pressed(BLOCKS_KEY_BUILD_DROP); break; }
                if (k == SDLK_o) { key_pressed(BLOCKS_KEY_BUILD_TAB); break; }
                if (k == SDLK_z || k == SDLK_x || k == SDLK_c || k == SDLK_r || k == SDLK_y || k == SDLK_RETURN || k == SDLK_KP_ENTER ||
                    k == SDLK_BACKSPACE)
                    break; /* held asks of the mode, not markers or screens */
            }
            if (captured && (e.key.keysym.sym == SDLK_t || e.key.keysym.sym == SDLK_z || e.key.keysym.sym == SDLK_x ||
                             e.key.keysym.sym == SDLK_c)) {
                if (e.key.keysym.sym == SDLK_t) {
                    input.typing = 1;
                    input.typed[0] = 0;
                    typing_skip = 1;
                    SDL_StartTextInput();
                } else { /* a marker: here, danger, come */
                    input.said_kind = e.key.keysym.sym == SDLK_z ? 1 : e.key.keysym.sym == SDLK_x ? 2 : 3;
                    input.said[0] = 0;
                    input.said_new = 1;
                }
                break;
            }
            switch (e.key.keysym.sym) {
            case SDLK_ESCAPE: key_pressed(BLOCKS_KEY_MENU); break;
            case SDLK_e: case SDLK_i: case SDLK_TAB: key_pressed(BLOCKS_KEY_INVENTORY); break;
            case SDLK_RETURN: case SDLK_KP_ENTER: key_pressed(BLOCKS_KEY_CONFIRM); break;
            case SDLK_UP: key_pressed(BLOCKS_KEY_UP); break;
            case SDLK_DOWN: key_pressed(BLOCKS_KEY_DOWN); break;
            case SDLK_LEFT: key_pressed(BLOCKS_KEY_LEFT); break;
            case SDLK_RIGHT: key_pressed(BLOCKS_KEY_RIGHT); break;
            case SDLK_F3: key_pressed(BLOCKS_KEY_DEBUG); break;
            case SDLK_f: key_pressed(BLOCKS_KEY_INTERACT); break;
            case SDLK_r: key_pressed(BLOCKS_KEY_SHAPE); break;
            case SDLK_F11: {
                Uint32 full = SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN_DESKTOP;
                SDL_SetWindowFullscreen(window, full ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
                break;
            }
            default:
                if (e.key.keysym.sym >= SDLK_1 && e.key.keysym.sym <= SDLK_9)
                    key_pressed(BLOCKS_KEY_HOTBAR_1 + (e.key.keysym.sym - SDLK_1));
            }
            break;
        case SDL_MOUSEMOTION:
            if (captured) {
                float scale = input.look_scale > 0 ? input.look_scale : 1.0f;
                io->look_yaw += e.motion.xrel * LOOK_PER_COUNT * scale;
                io->look_pitch -= e.motion.yrel * LOOK_PER_COUNT * scale * (input.look_invert ? -1 : 1);
            }
            break;
        case SDL_MOUSEBUTTONDOWN:
            if (!captured) {
                if (e.button.button == SDL_BUTTON_LEFT) input.clicks++;
                if (e.button.button == SDL_BUTTON_RIGHT) input.right_clicks++;
            } else if (e.button.button == SDL_BUTTON_LEFT) {
                io->breaks++;
                break_held_since = SDL_GetTicks();
            } else if (e.button.button == SDL_BUTTON_RIGHT) {
                io->places++;
            }
            break;
        case SDL_MOUSEWHEEL:
            input.wheel += e.wheel.y;
            break;
        case SDL_CONTROLLERDEVICEADDED:
            if (!pad) pad = SDL_GameControllerOpen(e.cdevice.which);
            break;
        case SDL_CONTROLLERDEVICEREMOVED:
            if (pad && SDL_GameControllerGetJoystick(pad) &&
                SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad)) == e.cdevice.which) {
                SDL_GameControllerClose(pad);
                pad = NULL;
            }
            break;
        case SDL_CONTROLLERBUTTONDOWN:
            switch (e.cbutton.button) {
            case SDL_CONTROLLER_BUTTON_START: key_pressed(BLOCKS_KEY_MENU); break;
            case SDL_CONTROLLER_BUTTON_Y: key_pressed(BLOCKS_KEY_INVENTORY); break;
            case SDL_CONTROLLER_BUTTON_B: if (!captured) key_pressed(BLOCKS_KEY_MENU); break;
            case SDL_CONTROLLER_BUTTON_A: if (!captured) key_pressed(BLOCKS_KEY_CONFIRM); break;
            case SDL_CONTROLLER_BUTTON_DPAD_UP: key_pressed(BLOCKS_KEY_UP); break;
            case SDL_CONTROLLER_BUTTON_DPAD_DOWN: key_pressed(BLOCKS_KEY_DOWN); break;
            case SDL_CONTROLLER_BUTTON_DPAD_LEFT: key_pressed(BLOCKS_KEY_LEFT); break;
            case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: key_pressed(BLOCKS_KEY_RIGHT); break;
            case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: input.wheel++; break;
            case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: input.wheel--; break;
            }
            break;
        }
    }
    /* Held mouse button: keep hitting, a blow every quarter second. */
    if (captured && (SDL_GetMouseState(NULL, NULL) & SDL_BUTTON(SDL_BUTTON_LEFT)) && break_held_since &&
        SDL_GetTicks() - break_held_since >= 250) {
        io->breaks++;
        break_held_since = SDL_GetTicks();
    }
    const Uint8* keys = SDL_GetKeyboardState(NULL);
    float mx = 0, my = 0;
    int jump = 0;
    if (captured && !input.typing) { /* while a line is written the letters are words, not steps */
        mx = (keys[SDL_SCANCODE_D] ? 1.0f : 0) - (keys[SDL_SCANCODE_A] ? 1.0f : 0);
        my = (keys[SDL_SCANCODE_W] ? 1.0f : 0) - (keys[SDL_SCANCODE_S] ? 1.0f : 0);
        jump = keys[SDL_SCANCODE_SPACE] != 0;
    }
    /* B opens and closes the build mode (build.c), held as the app's button is. */
    io->build_asks = (uint8_t)(captured && !input.typing && keys[SDL_SCANCODE_B] ? BUILD_ASK_TOGGLE : 0);
    if (captured && !input.typing && (io->lab_flags & LAB_BUILD)) { /* in it: undo, redo, copy, cancel, turn and mirror, held */
        int ctrl = keys[SDL_SCANCODE_LCTRL] || keys[SDL_SCANCODE_RCTRL];
        io->build_asks |= (uint8_t)((ctrl && keys[SDL_SCANCODE_Z] ? BUILD_ASK_UNDO : 0) | (ctrl && keys[SDL_SCANCODE_Y] ? BUILD_ASK_REDO : 0) |
                                    (keys[SDL_SCANCODE_RETURN] || keys[SDL_SCANCODE_KP_ENTER] ? BUILD_ASK_CONFIRM : 0) |
                                    (keys[SDL_SCANCODE_BACKSPACE] ? BUILD_ASK_CANCEL : 0) | (keys[SDL_SCANCODE_R] ? BUILD_ASK_TURN : 0) |
                                    (!ctrl && keys[SDL_SCANCODE_X] ? BUILD_ASK_MIRROR_X : 0) | (keys[SDL_SCANCODE_C] ? BUILD_ASK_MIRROR_Z : 0));
        io->build_touch_x = io->build_touch_y = 0; /* the tool points where the camera looks: the middle */
    }
    io->look_rate_yaw = io->look_rate_pitch = 0;
    if (pad && captured) {
        float lx = stick(SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX));
        float ly = stick(SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY));
        if (lx || ly) { mx = lx; my = -ly; }
        io->look_rate_yaw = stick(SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTX)) * 2.6f;
        io->look_rate_pitch = -stick(SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTY)) * 2.0f;
        jump |= SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_A);
        const int axes[2] = {SDL_CONTROLLER_AXIS_TRIGGERRIGHT, SDL_CONTROLLER_AXIS_TRIGGERLEFT};
        for (int t = 0; t < 2; t++) {
            int down = SDL_GameControllerGetAxis(pad, axes[t]) > 16000;
            if (down && !trigger_down[t]) {
                if (t == 0) io->breaks++;
                else io->places++;
            }
            trigger_down[t] = down;
        }
    }
    io->move_x = mx;
    io->move_y = my;
    io->jump = jump;
    if (!captured) {
        int x, y, ww, wh, dw, dh;
        SDL_GetMouseState(&x, &y);
        SDL_GetWindowSize(window, &ww, &wh);
        SDL_GL_GetDrawableSize(window, &dw, &dh);
        input.pointer_x = ww > 0 ? x * dw / ww : x;
        input.pointer_y = wh > 0 ? y * dh / wh : y;
    } else {
        input.pointer_x = input.pointer_y = -1;
    }
    SDL_GL_GetDrawableSize(window, width, height);
}

static void on_audio(void* user, Uint8* stream, int bytes) {
    (void)user;
    audio_ring_read(ring, (int16_t*)stream, bytes / 4);
}

static AudioRing* audio_ring(void) {
    SDL_AudioSpec want = {0}, got;
    want.freq = 48000;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = 512;
    want.callback = on_audio;
    SDL_AudioDeviceID device = SDL_OpenAudioDevice(NULL, 0, &want, &got, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
    if (!device) return NULL;
    uint32_t capacity = (uint32_t)got.freq / 2;
    ring = calloc(1, 64 + (size_t)capacity * 4);
    ring->version = 1;
    ring->rate = (uint32_t)got.freq;
    ring->channels = 2;
    ring->capacity = capacity;
    ring->magic = AUDIO_MAGIC;
    SDL_PauseAudioDevice(device, 0);
    return ring;
}

/* What this program tells the game goes through the environment, read by
 * getenv. On Windows SDL_setenv writes the system's copy, which the C
 * library's getenv never sees (it reads its own, taken at the start): the
 * game knew neither where to save (the world began anew each time) nor
 * the seed, the player's number, name or voice. _putenv_s writes the C
 * library's copy, which restart.c's new process inherits too. */
static void env_set(const char* name, const char* value) {
#ifdef _WIN32
    _putenv_s(name, value);
#endif
    SDL_setenv(name, value, 1);
}
static void set_default(const char* name, const char* value) {
    if (!getenv(name)) env_set(name, value);
}

#include "restart.c"
#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

/* Runs this program again so (RESTART_*: see restart.c), with the address
 * and password the menu gave, and notice for the game to say why. Returns
 * only when it could not. */
static void start_again(int argc, char** argv, int kind, const char* notice) {
    char* args[64];
    if (restart_args(argc, argv, kind, kind == RESTART_WORLD ? input.restart_world : input.restart_address, args, 64) < 0) return;
    env_set("WARDLIGHT_SAVE", ""); /* the arguments say the world now (--world), or none: the start screen */
    env_set("WARDLIGHT_TITLE", "");
    env_set("WARDLIGHT_HOST", ""); /* what said how to play before goes; the arguments say it now */
    env_set("WARDLIGHT_JOIN", "");
    env_set("WARDLIGHT_PASSWORD", kind == RESTART_HOST ? input.restart_password : "");
    env_set("WARDLIGHT_JOIN_PASSWORD", kind == RESTART_JOIN ? input.restart_password : "");
    env_set("WARDLIGHT_NOTICE", notice ? notice : "");
    memset(input.restart_password, 0, sizeof input.restart_password);
    fflush(stdout);
#ifdef _WIN32
    /* Windows joins the arguments into one line: each in quotes, so a path with spaces stays one. */
    static char quoted[64][600];
    char* q[64];
    int n = 0;
    for (; args[n] && n < 63; n++) {
        snprintf(quoted[n], sizeof quoted[n], "\"%s\"", args[n]);
        q[n] = quoted[n];
    }
    q[n] = NULL;
    _execv(args[0], (const char* const*)q);
#else
    execvp(args[0], args);
#endif
    fprintf(stderr, "blocks: could not start again: %s\n", args[0]);
}

int main(int argc, char** argv) {
    int w = 1280, h = 720, fps = 0, frames = 0;
    for (int i = 1; i < argc; i++) {
        const char* a = argv[i];
        const char* next = i + 1 < argc ? argv[i + 1] : NULL;
        if (!strcmp(a, "--creative")) env_set("WARDLIGHT_CREATIVE", "1");
        else if (!strcmp(a, "--peaceful")) env_set("WARDLIGHT_PEACEFUL", "1");
        else if (!strcmp(a, "--world") && next) env_set("WARDLIGHT_SAVE", argv[++i]);
        else if (!strcmp(a, "--seed") && next) env_set("WARDLIGHT_SEED", argv[++i]);
        else if (!strcmp(a, "--chunks") && next) env_set("WARDLIGHT_CHUNKS", argv[++i]);
        else if (!strcmp(a, "--fps") && next) fps = atoi(argv[++i]);
        else if (!strcmp(a, "--size") && next) sscanf(argv[++i], "%dx%d", &w, &h);
        else if (!strcmp(a, "--frames") && next) frames = atoi(argv[++i]); /* for tests: walk on its own, then exit */
        else if (!strcmp(a, "--name") && next) env_set("WARDLIGHT_PLAYER_NAME", argv[++i]);
        else if (!strcmp(a, "--join") && next) env_set("WARDLIGHT_JOIN", argv[++i]); /* someone's game: host[:port] */
        else if (!strcmp(a, "--password") && next) { /* asked of who joins (--host), or given to the host joined (--join) */
            env_set("WARDLIGHT_PASSWORD", argv[i + 1]);
            env_set("WARDLIGHT_JOIN_PASSWORD", argv[++i]);
        }
        else if (!strcmp(a, "--host")) /* others may join this game, on the usual port or the one given */
            env_set("WARDLIGHT_HOST", next && atoi(next) > 0 ? argv[++i] : "1");
        else {
            fprintf(stderr, "usage: %s [--world <file>] [--seed <n>] [--chunks <8|16|24>] [--creative] [--peaceful] "
                            "[--fps <limit>] [--size <w>x<h>] [--name <name>] [--host [port]] [--join <address>[:port] or an invite code] [--password <text>]\n", argv[0]);
            return 2;
        }
    }
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0) {
        fprintf(stderr, "blocks: SDL: %s\n", SDL_GetError());
        return 1;
    }
    /* The worlds are kept in the user's data folder (worlds/, the start
     * screen's: title.c). With no world named, nor a game joined or hosted,
     * the game opens on the start screen; one named (--world) opens at once.
     * Hosting with none named, the one world a PC kept before. */
    char* data = SDL_GetPrefPath("PavioGames", "Wardlight");
    if (data) {
        char path[4096];
        const char* named = getenv("WARDLIGHT_SAVE");
        const char* joining = getenv("WARDLIGHT_JOIN");
        const char* hosting = getenv("WARDLIGHT_HOST");
        int title = frames == 0 && !(named && named[0]) && !(joining && joining[0]) && !(hosting && hosting[0]);
        snprintf(path, sizeof path, "%sworlds", data);
        env_set("WARDLIGHT_WORLDS", path);
        snprintf(path, sizeof path, "%sworld.hpw", data);
        env_set("WARDLIGHT_OLD_WORLD", path);
        env_set("WARDLIGHT_TITLE", title ? "1" : "");
        if (!(named && named[0])) env_set("WARDLIGHT_SAVE", path);
        if (!getenv("WARDLIGHT_SEED")) {
            char seed[16];
            snprintf(seed, sizeof seed, "%u", (unsigned)(SDL_GetPerformanceCounter() % 1000000));
            env_set("WARDLIGHT_SEED", seed);
        }
        SDL_free(data);
    }
    char* base = SDL_GetBasePath();
    if (base) {
        char media[4096];
        snprintf(media, sizeof media, "%smedia", base);
        set_default("WARDLIGHT_MEDIA", media);
        SDL_free(base);
    }
    set_default("WARDLIGHT_CREATURES", "40");
    char* prefs = SDL_GetPrefPath("PavioGames", "Wardlight");
    if (prefs) {
        char path[4096];
        snprintf(path, sizeof path, "%ssettings.txt", prefs);
        set_default("WARDLIGHT_SETTINGS", path);
        /* The profile (voice and name) is kept with the settings (screens.c). */
        FILE* f = fopen(getenv("WARDLIGHT_SETTINGS"), "r");
        char line[128];
        while (f && fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            if (!strncmp(line, "voice ", 6)) set_default("WARDLIGHT_VOICE", line + 6);
            else if (!strncmp(line, "name ", 5)) set_default("WARDLIGHT_PLAYER_NAME", line + 5);
        }
        if (f) fclose(f);
        /* Who this player is to a game played together: a number made once
         * and kept beside the settings, so a host knows them next time. */
        snprintf(path, sizeof path, "%splayer.txt", prefs);
        char id[32] = "";
        f = fopen(path, "r");
        if (f) {
            if (!fgets(id, sizeof id, f)) id[0] = 0;
            fclose(f);
            id[strcspn(id, "\r\n")] = 0;
        }
        if (strtoull(id, NULL, 10) == 0) {
            uint64_t made = (SDL_GetPerformanceCounter() * 6364136223846793005ull) ^ ((uint64_t)time(NULL) << 20) ^ (uint64_t)(uintptr_t)&made;
            snprintf(id, sizeof id, "%llu", (unsigned long long)((made & 0x7fffffffffffffffull) | 1));
            f = fopen(path, "w");
            if (f) {
                fprintf(f, "%s\n", id);
                fclose(f);
            }
        }
        set_default("WARDLIGHT_PLAYER_ID", id);
        SDL_free(prefs);
    }

    /* Desktop OpenGL 3.3 core; OpenGL ES 3.0 where that is all there is. */
    int gles = 0;
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
#ifdef __APPLE__
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG); /* a Mac gives 3.3 core only so */
#endif
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
    window = SDL_CreateWindow("Wardlight", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, w, h,
                              SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    SDL_GLContext context = window ? SDL_GL_CreateContext(window) : NULL;
    if (!context) {
        if (window) SDL_DestroyWindow(window);
        gles = 1;
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
        window = SDL_CreateWindow("Wardlight", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, w, h,
                                  SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
        context = window ? SDL_GL_CreateContext(window) : NULL;
    }
    if (!context) {
        fprintf(stderr, "blocks: no OpenGL 3.3 or OpenGL ES 3 context: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetSwapInterval(1);
    for (int i = 0; i < SDL_NumJoysticks() && !pad; i++)
        if (SDL_IsGameController(i)) pad = SDL_GameControllerOpen(i);

    static BlocksPlatform platform;
    platform.gles = gles;
    platform.get_proc = get_proc;
    platform.present = present;
    platform.frame = frame;
    platform.audio_ring = audio_ring;
    platform.game_screens = 1;
    platform.input = &input;
    input.can_restart = 1; /* the menu may start the game again, hosting or joining */
    platform.capture_pointer = capture_pointer;
    blocks_platform = &platform;
    capture_pointer(1);

    int dw, dh;
    SDL_GL_GetDrawableSize(window, &dw, &dh);
    char ws[16], hs[16], fs[16], ns[16];
    snprintf(ws, sizeof ws, "%d", dw);
    snprintf(hs, sizeof hs, "%d", dh);
    snprintf(fs, sizeof fs, "%d", fps);
    snprintf(ns, sizeof ns, "%d", frames);
    char* game_argv[] = {argv[0], ws, hs, fs, ns, NULL};
    /* The session's report, as on the phone: what the game prints and, at
     * the end, its test record (one line a second), in the data folder's
     * reports/ (WARDLIGHT_REPORT=0: the terminal instead; =1 also for a test run). */
    char report[4160] = "", record[4160] = "";
    const char* want = getenv("WARDLIGHT_REPORT");
    int reporting = want ? strcmp(want, "0") != 0 : frames == 0; /* a test run (--frames) only when asked, =1 */
    char* prefs_dir = reporting ? SDL_GetPrefPath("PavioGames", "Wardlight") : NULL;
    if (prefs_dir) {
        char dir[4096], stamp[32];
        snprintf(dir, sizeof dir, "%sreports", prefs_dir);
#ifdef _WIN32
        mkdir(dir);
#else
        mkdir(dir, 0755);
#endif
        time_t now = time(NULL);
        strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", localtime(&now));
        snprintf(report, sizeof report, "%s/%s-blocks.txt", dir, stamp);
        snprintf(record, sizeof record, "%s/%s-record.csv", dir, stamp);
        FILE* f = fopen(report, "w");
        if (f) {
            fprintf(f, "Wardlight session (PC)\nSystem: %s, %d CPUs, %d MB of memory\n", SDL_GetPlatform(),
                    SDL_GetCPUCount(), SDL_GetSystemRAM());
            fprintf(f, "Resolution: %dx%d\n--- game output ---\n", dw, dh);
            fclose(f);
            if (freopen(report, "a", stdout)) setvbuf(stdout, NULL, _IOLBF, 0);
            env_set("WARDLIGHT_RECORD", record);
        } else report[0] = 0;
        SDL_free(prefs_dir);
    }
    int code = blocks_main(frames > 0 ? 5 : 4, game_argv);
    if (report[0]) { /* the record after the output, in one file to send */
        fflush(stdout);
        FILE* in = fopen(record, "r");
        FILE* out = fopen(report, "a");
        if (in && out) {
            fprintf(out, "--- Test record, one line a second ---\n");
            char buf[4096];
            size_t n;
            while ((n = fread(buf, 1, sizeof buf, in)) > 0) fwrite(buf, 1, n, out);
        }
        if (in) fclose(in);
        if (out) fclose(out);
        if (in && out) remove(record);
    }
    SDL_GL_DeleteContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    /* Asked to start again (hosting, joining, alone), or a game joined
     * ended (it could not join, the host closed, the connection was lost):
     * back to one's own world, with why. */
    int kind = input.restart;
    char notice[24] = "";
    const char* joined = getenv("WARDLIGHT_JOIN");
    if (!kind && joined && joined[0] && (code == 3 || code == 4 || code == 5 || code == 6)) {
        kind = RESTART_ALONE;
        if (code == 6) snprintf(notice, sizeof notice, "6 %d", input.refused_update); /* another version: the host's update */
        else snprintf(notice, sizeof notice, "%d", code);
    }
    if (kind) start_again(argc, argv, kind, notice);
    return code;
}
