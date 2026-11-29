/* Wardlight: what the game needs from the place it runs.
 *
 * blocks.c (with the parts it includes) is the same everywhere; around it:
 *   - Android: built into libblocks.so (app/src/main/cpp), called from the
 *     app with a window (platform_android.c);
 *   - PC: a desktop program on SDL2 (platform_sdl.c), Linux and Windows;
 *   - tests: tools/headless.c, with no window.
 *
 * Each makes the OpenGL (or OpenGL ES 3) context current, fills a
 * BlocksPlatform and calls blocks_main() on that thread. */
#ifndef BLOCKS_PLATFORM_H
#define BLOCKS_PLATFORM_H

#include <stddef.h>
#include <stdint.h>

/* Ring of 16-bit stereo samples: the game writes, the sound device reads.
 * It lives in memory, with the sound device's callback reading it. */
#define AUDIO_MAGIC 0x41425048u /* "HPBA" */
typedef struct {
    uint32_t magic, version, rate, channels, capacity, reserved;
    uint64_t write_pos, read_pos;
    uint32_t underruns;
    uint32_t finished; /* set by the game when it stops writing */
} AudioRing;

/* Reads samples from [ring] into [out] (frames of two int16), silence when
 * the game has not written them yet. For the sound devices' callbacks. */
static inline void audio_ring_read(AudioRing* ring, int16_t* out, int frames) {
    const int16_t* samples = (const int16_t*)((char*)ring + 64);
    uint64_t read = __atomic_load_n(&ring->read_pos, __ATOMIC_ACQUIRE);
    uint64_t write = __atomic_load_n(&ring->write_pos, __ATOMIC_ACQUIRE);
    for (int f = 0; f < frames; f++) {
        if (read < write) {
            uint32_t i = (uint32_t)(read % ring->capacity);
            out[f * 2] = samples[i * 2];
            out[f * 2 + 1] = samples[i * 2 + 1];
            read++;
        } else {
            out[f * 2] = out[f * 2 + 1] = 0;
            if (f == 0) ring->underruns++;
        }
    }
    __atomic_store_n(&ring->read_pos, read, __ATOMIC_RELEASE);
}

/* Keys the game's own screens use (PlatformInput.keys). */
enum {
    BLOCKS_KEY_MENU = 1,   /* Esc: open the menu, or back */
    BLOCKS_KEY_INVENTORY,  /* E or Tab */
    BLOCKS_KEY_CONFIRM,    /* Enter */
    BLOCKS_KEY_UP, BLOCKS_KEY_DOWN, BLOCKS_KEY_LEFT, BLOCKS_KEY_RIGHT,
    BLOCKS_KEY_HOTBAR_1,   /* 1-9: BLOCKS_KEY_HOTBAR_1 + n */
    BLOCKS_KEY_HOTBAR_9 = BLOCKS_KEY_HOTBAR_1 + 8,
    BLOCKS_KEY_DEBUG,      /* F3: the statistics */
    BLOCKS_KEY_INTERACT,   /* F: talk to who is under the crosshair, or deal with who just spoke */
    /* In the build mode (build.c, drafts.c): Q the next tool (with Shift, the one before), N keep the
     * copy in the notebook, [ and ] choose a plan of it, L take it out to paste, Delete throw it away,
     * O the notebook's other tab (buildings, objects). */
    BLOCKS_KEY_BUILD_TOOL, BLOCKS_KEY_BUILD_TOOL_BACK, BLOCKS_KEY_BUILD_KEEP, BLOCKS_KEY_BUILD_PREV,
    BLOCKS_KEY_BUILD_NEXT, BLOCKS_KEY_BUILD_USE, BLOCKS_KEY_BUILD_DROP, BLOCKS_KEY_BUILD_TAB,
    BLOCKS_KEY_SHAPE,      /* R, outside the build mode: the next shape of the tool in hand (the saw) */
    /* T opens a line to write to the other players; Z, X and C leave a marker: here, danger, come
     * (the platform handles these itself and fills PlatformInput.said). */
};

/* What a platform without an app around the game (the PC) sends to the
 * game's own screens each frame, besides the movement and actions it
 * writes into SharedIo. */
typedef struct {
    int pointer_x, pointer_y; /* pixels from the top left of the frame; -1 when there is none */
    int clicks;               /* left button presses since the last frame, on a free pointer */
    int right_clicks;
    int wheel;                /* wheel steps since the last frame, up positive */
    int keys[16];             /* BLOCKS_KEY_* pressed since the last frame */
    int key_count;
    float look_scale;         /* written by the game: the camera speed setting, 1 by default */
    int look_invert;          /* written by the game: 1 turns up and down around */
    /* A touch screen (the phone): the game draws touch controls and reads
     * the fingers here instead of the pointer. */
    int touch;
    struct {
        int id;              /* stays the same while the finger is down */
        float x, y;          /* pixels from the top left of the frame */
        int pressed, released; /* it touched or left since the last frame */
    } touches[8];
    int touch_count;          /* fingers down, or released this frame */
    /* Playing together: what the player wrote or marked since the last
     * frame (said_new set; said_kind is SAY_* in net.c, said the words of a
     * SAY_TEXT). The game clears said_new once it has sent it. */
    int said_new, said_kind;
    char said[121];
    /* A line being typed, where the platform has the keyboard (the PC),
     * for the game to draw: typing is set while it is open. */
    int typing;
    char typed[121];
    /* A field on one of the game's screens (an address, a password): the
     * game sets wants_text each frame one has the focus, and the platform
     * gives what was typed in that frame (text_in, UTF-8) and how many
     * letters were rubbed out (backspaces). */
    int wants_text;
    char text_in[64];
    int backspaces;
    /* Written by the platform: it can start the game again, hosting or
     * joining someone (the PC); the game's menu offers it then. */
    int can_restart;
    /* Written by the game, before it ends: start again so (RESTART_*),
     * with this address (joining) and password (hosting or joining). */
    int restart;
    char restart_address[80];
    char restart_password[65];
    /* Written by the game when a host refused it for another version
     * (blocks_main returns 6): the host's update. */
    int refused_update;
    /* Written by the platform: the window is not in front (another program has the keys). */
    int window_away;
    /* Written by the start screen (title.c): the world to play (RESTART_WORLD). */
    char restart_world[4096];
} PlatformInput;

/* RESTART_WORLD: the world restart_world names; RESTART_TITLE: the start screen (title.c). */
enum { RESTART_NONE, RESTART_HOST, RESTART_JOIN, RESTART_ALONE, RESTART_WORLD, RESTART_TITLE };

typedef struct {
    /* The context is OpenGL ES 3.0 (else desktop OpenGL 3.3 core or newer). */
    int gles;
    /* Looks up an OpenGL function. */
    void* (*get_proc)(const char* name);
    /* Shows the frame, drawn into framebuffer 0 (the window). */
    void (*present)(void);
    /* Called at the start of each frame: input and window events. [io] is
     * the game's SharedIo (see blocks.c), to fill in like the app does.
     * Returns the window's size, which may have changed. */
    void (*frame)(void* io, int* width, int* height);
    /* A ring for the game's sound, already being played (NULL: silent). */
    AudioRing* (*audio_ring)(void);
    /* The game draws its own screens (menus, inventory, hotbar, meters)
     * over the frame: the PC version has no app around the game to draw
     * them. Then [input] is filled by [frame] and the game tells the
     * platform with [capture_pointer] whether the mouse looks around (1) or
     * points at its screens (0). */
    int game_screens;
    PlatformInput* input;
    void (*capture_pointer)(int captured);
    /* Everyone's group as this player sees it, for an app around the game
     * (its group panel): for each seat, GROUP_SEEN_* flags (seats.c), 1 if
     * they stay when their group goes, then their name (24 bytes, "" where
     * nobody plays), size bytes in all. Called when any of it changed;
     * NULL where nothing shows it. */
    void (*group_view)(const uint8_t* bytes, int size);
    /* The texture packs to choose from as this player sees them, for an app
     * around the game: size bytes laid out as net_packs_view (net.c) writes
     * them. Called when they changed; NULL where nothing shows them. */
    void (*packs_view)(const uint8_t* bytes, int size);
    /* The world's mods' things and the recipes, for an app whose own
     * screens show them (a mod's pack.txt: screens = app): size bytes laid
     * out as mods_view (mods_net.c) writes them. Called when they changed;
     * NULL where nothing shows them. */
    void (*mods_view)(const uint8_t* bytes, int size);
    /* The players' portals as this player sees them, for an app around the
     * game (its portal panel, the crosshair's label): size bytes laid out
     * as portal_show (blocks.c) writes them. Called when they changed;
     * NULL where nothing shows them. */
    void (*portal_view)(const uint8_t* bytes, int size);
    /* The build mode as this player has it, for an app around the game (its
     * bar and the notebook's panel): size bytes laid out as build_show
     * (blocks.c) writes them. Called when they changed; NULL where nothing
     * shows them. */
    void (*build_view)(const uint8_t* bytes, int size);
    /* What the player wrote or marked in an app around the game, where the
     * game's own screens are not shown (they take it through [input]): a
     * SAY_* (net.c) and its text, size bytes at most. Returns 1, once, for
     * each; NULL where nothing comes this way. */
    int (*take_said)(int* kind, char* text, int size);
    /* What the player said aloud to a survivor, as the app recorded it, for
     * the survivors' ear (voice.c): mono 16-bit samples, at most [most],
     * at *rate, for the say counted *tag (SharedIo voice_says). Returns
     * how many samples, once for each recording (0: none waiting); NULL
     * where nothing comes this way. */
    int (*take_heard)(int16_t* pcm, int most, int* rate, int* tag);
    /* The things the survivor last spoken to knows the word for by ear
     * (voice.c), for the app's recognizer: one byte each, palette index +
     * 1. Called when a survivor speaks; NULL where nothing listens. */
    void (*voice_view)(const uint8_t* bytes, int size);
    /* Bytes the app's speech recognizer holds with its model open
     * (VoskVoice.kt), for the memory ceiling (memory.c); NULL: none. */
    size_t (*voice_memory)(void);
    /* The words the app's recognizer heard in the say counted *tag, in
     * [text] (UTF-8, [size] with its zero), and when each was said:
     * [times] gets its start and end in ms from the recording's start, two
     * numbers a word, for at most [most] words, *pairs saying how many (0
     * when the recognizer does not say). Returns 1 once for each say (0:
     * none waiting); NULL where nothing comes this way. For the tune of
     * the say, to the other players (voice.c, voice_tones). */
    int (*take_spoken)(int* tag, char* text, int size, int* times, int most, int* pairs);
    /* Another player's say, for the app to say aloud in the residents'
     * voice (PlayerVoice.kt): [size] bytes, its gain (0 to 100) and the say
     * as it crossed (voice.c, VoiceSaid). NULL where nothing speaks. */
    void (*player_said)(const uint8_t* bytes, int size);
    /* 1 when the player asked to hear their own says as another player
     * would (the app's settings, a test of the voice between players):
     * playing alone, each say is heard back. NULL: never. */
    int (*voice_echo)(void);
} BlocksPlatform;

/* Set before blocks_main() by the platform. */
extern const BlocksPlatform* blocks_platform;
/* Set by the game: called now and then (about ten times a second) while a
 * platform waits with the game stood still, such as Android with the app
 * in the background, so that a game others play in can tell them. */
extern void (*blocks_idle)(void);

int blocks_main(int argc, char** argv);
/* The choices a world is made with, as text for the phone's app (world_options.c). */
int world_options_describe(char* out, int size);

#endif
