/* Wardlight: runs the game through the native platform interface
 * (platform.h) with no window, for testing on a Linux machine without a
 * screen: an EGL pbuffer stands in for the window. With HEADLESS_GLES=1 the
 * context is OpenGL ES 3.0, as on the phone; else desktop OpenGL 3.3 core.
 * HEADLESS_SHOT=<file.ppm> keeps the last frame. HEADLESS_SCREENS=1 has the
 * game draw its own screens, as on PC; HEADLESS_KEYS="<frame>:<key>,..."
 * presses BLOCKS_KEY_* numbers on those frames, HEADLESS_POINTER="x,y"
 * places the pointer, HEADLESS_CLICKS="<frame>:<x>:<y>,..." clicks there.
 * HEADLESS_PLAY scripts what the player does (see play).
 *
 * Build: see build.sh (headless). Usage: blocks-headless <w> <h> <fps> <frames> */
#include <EGL/egl.h>
#include <pthread.h>
#include <time.h>
#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include "../third_party/GL/glcorearb.h"
#include "../platform.h"
#include "../shared_io.h"

static EGLDisplay display;
static EGLSurface surface;
static int width, height;

static PlatformInput input;
static int frame_number;

/* HEADLESS_PLAY="<frame>:<what>[:<n>],...": what a player does on those
 * frames, written into the game's SharedIo as the app would: break, place,
 * select:<palette index>, jump:<0 or 1>, pitch and yaw:<hundredths of a radian>,
 * walk:<0 or 1> (forwards); texture:<pack, 0 the game's>; build:<the build mode's held asks, BUILD_ASK_*>;
 * zoom:<the build mode's pinch, summed>; group:<what | seat << 8> (GROUP_ASK_* in
 * seats.c); pack:<n> (a texture pack of a game played together, net.c); and say:<kind>, what the player tells the
 * others (0: the words in HEADLESS_SAY; 1, 2, 3: a marker), through the
 * platform's input as a keyboard would. */
static void play(SharedIo* io) {
    const char* script = getenv("HEADLESS_PLAY");
    while (script && *script) {
        int at = 0, n = 0;
        char what[8] = "";
        if (sscanf(script, "%d:%7[a-z]:%d", &at, what, &n) >= 2 && at == frame_number) {
            if (!strcmp(what, "break")) io->breaks++;
            else if (!strcmp(what, "place")) io->places++;
            else if (!strcmp(what, "select")) io->selected = n;
            else if (!strcmp(what, "jump")) io->jump = n;
            else if (!strcmp(what, "pitch")) io->look_pitch = n / 100.0f;
            else if (!strcmp(what, "yaw")) io->look_yaw = n / 100.0f;
            else if (!strcmp(what, "walk")) io->move_y = (float)n;
            else if (!strcmp(what, "build")) io->build_asks = (uint8_t)n; /* held, as the app's bar holds them */
            else if (!strcmp(what, "zoom")) io->build_zoom = (int16_t)n;
            else if (!strcmp(what, "texture")) io->texture_pack = (int16_t)n; /* the texture pack, as the settings choose it */
            else if (!strcmp(what, "group")) { /* what the menu's group screen asks: SharedIo.group_ask */
                io->group_ask = n;
                io->group_asks++;
            } else if (!strcmp(what, "pack")) { /* the texture pack chosen: SharedIo.pack_ask (0: the game's own) */
                io->pack_ask = n;
                io->pack_asks++;
            } else if (!strcmp(what, "say")) {
                snprintf(input.said, sizeof input.said, "%s", n == 0 && getenv("HEADLESS_SAY") ? getenv("HEADLESS_SAY") : "");
                input.said_kind = n;
                input.said_new = 1;
            }
        }
        script = strchr(script, ',');
        if (script) script++;
    }
}

/* HEADLESS_AWAY="<frame>:<ms>": on that frame the game stands still for
 * that long, as Android does with the app in the background, calling
 * blocks_idle ten times a second. */
static void stand_still(void) {
    int at = 0, ms = 0;
    const char* away = getenv("HEADLESS_AWAY");
    if (!away || sscanf(away, "%d:%d", &at, &ms) != 2 || at != frame_number) return;
    for (int waited = 0; waited < ms; waited += 100) {
        usleep(100000);
        if (blocks_idle) blocks_idle();
    }
}

/* HEADLESS_TEXT="<frame>:<text>": typed on that frame into the field that
 * has the keys (one only, it may have no commas). */
static void type_text(void) {
    int at = 0, used = 0;
    input.text_in[0] = 0;
    input.backspaces = 0;
    const char* text = getenv("HEADLESS_TEXT");
    if (text && sscanf(text, "%d:%n", &at, &used) == 1 && used > 0 && at == frame_number)
        snprintf(input.text_in, sizeof input.text_in, "%s", text + used);
}

static void frame(void* io, int* w, int* h) {
    stand_still();
    type_text();
    if (io) play(io);
    input.key_count = input.clicks = input.wheel = 0;
    const char* keys = getenv("HEADLESS_KEYS");
    while (keys && *keys) {
        int at = 0, key = 0;
        if (sscanf(keys, "%d:%d", &at, &key) == 2 && at == frame_number) input.keys[input.key_count++] = key;
        keys = strchr(keys, ',');
        if (keys) keys++;
    }
    /* HEADLESS_TOUCH="<frame>:<down|move|up>:<id>:<x>:<y>,...": fingers, in pixels. */
    const char* touches = getenv("HEADLESS_TOUCH");
    int n = 0;
    for (int i = 0; i < input.touch_count; i++)
        if (!input.touches[i].released) { input.touches[n] = input.touches[i]; input.touches[n++].pressed = 0; }
    input.touch_count = n;
    while (touches && *touches) {
        int at, id;
        char kind[8];
        float x, y;
        if (sscanf(touches, "%d:%7[a-z]:%d:%f:%f", &at, kind, &id, &x, &y) == 5 && at == frame_number) {
            int t = -1;
            for (int i = 0; i < input.touch_count; i++) if (input.touches[i].id == id) t = i;
            if (!strcmp(kind, "down") && t < 0 && input.touch_count < 8) {
                t = input.touch_count++;
                input.touches[t].id = id;
                input.touches[t].pressed = 1;
                input.touches[t].released = 0;
            }
            if (t >= 0) {
                input.touches[t].x = x;
                input.touches[t].y = y;
                if (!strcmp(kind, "up")) input.touches[t].released = 1;
            }
        }
        touches = strchr(touches, ',');
        if (touches) touches++;
    }
    input.touch = getenv("HEADLESS_TOUCH") != NULL;
    const char* pointer = getenv("HEADLESS_POINTER");
    input.pointer_x = input.pointer_y = -1;
    if (pointer) sscanf(pointer, "%d,%d", &input.pointer_x, &input.pointer_y);
    /* HEADLESS_CLICKS="<frame>:<x>:<y>,...": the pointer moves there and clicks on that frame. */
    const char* clicks = getenv("HEADLESS_CLICKS");
    while (clicks && *clicks) {
        int at, x, y;
        if (sscanf(clicks, "%d:%d:%d", &at, &x, &y) == 3 && at == frame_number) {
            input.pointer_x = x;
            input.pointer_y = y;
            input.clicks = 1;
        }
        clicks = strchr(clicks, ',');
        if (clicks) clicks++;
    }
    frame_number++;
    *w = width;
    *h = height;
}

/* HEADLESS_AUDIO=1: a sound ring that a thread empties at the real rate,
 * so sounds load and play as on a phone, into nothing. */
static AudioRing* test_ring;
static void* drain(void* unused) {
    (void)unused;
    int16_t buffer[480 * 2];
    for (;;) {
        audio_ring_read(test_ring, buffer, 480);
        struct timespec ts = {0, 10 * 1000000L};
        nanosleep(&ts, NULL);
    }
    return NULL;
}
static AudioRing* audio_ring(void) {
    uint32_t capacity = 24000;
    test_ring = calloc(1, 64 + (size_t)capacity * 4);
    test_ring->rate = 48000;
    test_ring->channels = 2;
    test_ring->capacity = capacity;
    test_ring->magic = AUDIO_MAGIC;
    pthread_t t;
    pthread_create(&t, NULL, drain, NULL);
    return test_ring;
}

static void* get_proc(const char* name) { return (void*)eglGetProcAddress(name); }

/* HEADLESS_SHOT_FRAMES="<frame>,...": instead of every frame, only on
 * those, each to HEADLESS_SHOT with -<frame> before its .ppm (comparing
 * views; reading every frame back would slow what is measured). */
static void present(void) {
    const char* shot = getenv("HEADLESS_SHOT");
    const char* only = getenv("HEADLESS_SHOT_FRAMES");
    char named[1024];
    static int presented;
    presented++; /* the frames, counted here: frame() is not always called */
    if (shot && only) {
        int wanted = 0;
        for (const char* p = only; p && *p; p = strchr(p, ','), p = p ? p + 1 : NULL)
            if (atoi(p) == presented) wanted = 1;
        size_t len = strlen(shot);
        if (len > 4 && !strcmp(shot + len - 4, ".ppm")) len -= 4;
        snprintf(named, sizeof named, "%.*s-%03d.ppm", (int)len, shot, presented);
        shot = wanted ? named : NULL;
    }
    if (shot) {
        PFNGLREADPIXELSPROC read = (PFNGLREADPIXELSPROC)eglGetProcAddress("glReadPixels");
        unsigned char* px = malloc((size_t)width * height * 4);
        read(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, px);
        FILE* f = fopen(shot, "wb");
        if (f) {
            fprintf(f, "P6\n%d %d\n255\n", width, height);
            for (int y = height - 1; y >= 0; y--)
                for (int x = 0; x < width; x++) fwrite(px + ((size_t)y * width + x) * 4, 1, 3, f);
            fclose(f);
        }
        free(px);
    }
    eglSwapBuffers(display, surface);
}

int main(int argc, char** argv) {
    if (argc < 5) {
        fprintf(stderr, "usage: %s <width> <height> <fps> <frames>\n", argv[0]);
        return 2;
    }
    width = atoi(argv[1]);
    height = atoi(argv[2]);
    int gles = getenv("HEADLESS_GLES") != NULL;
    display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (!eglInitialize(display, NULL, NULL) || !eglBindAPI(gles ? EGL_OPENGL_ES_API : EGL_OPENGL_API)) return 1;
    const EGLint attribs[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE,
                              gles ? EGL_OPENGL_ES3_BIT : EGL_OPENGL_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8,
                              EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE};
    EGLConfig config;
    EGLint count = 0;
    if (!eglChooseConfig(display, attribs, &config, 1, &count) || !count) return 1;
    const EGLint size[] = {EGL_WIDTH, width, EGL_HEIGHT, height, EGL_NONE};
    surface = eglCreatePbufferSurface(display, config, size);
    const EGLint es_ctx[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 0, EGL_NONE};
    const EGLint gl_ctx[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 3,
                             EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE};
    EGLContext context = eglCreateContext(display, config, EGL_NO_CONTEXT, gles ? es_ctx : gl_ctx);
    if (context == EGL_NO_CONTEXT || !eglMakeCurrent(display, surface, surface, context)) {
        fprintf(stderr, "headless: no context (0x%x)\n", eglGetError());
        return 1;
    }
    static const BlocksPlatform platform = {.get_proc = get_proc, .present = present};
    BlocksPlatform* p = malloc(sizeof *p);
    memcpy(p, &platform, sizeof *p);
    p->gles = gles;
    if (getenv("HEADLESS_AUDIO")) p->audio_ring = audio_ring;
    if (getenv("HEADLESS_SCREENS")) {
        p->game_screens = 1;
        p->input = &input;
    }
    if (getenv("HEADLESS_SCREENS") || getenv("HEADLESS_PLAY") || getenv("HEADLESS_AWAY")) p->frame = frame;
    input.can_restart = getenv("HEADLESS_RESTART") != NULL; /* the menu offers hosting and joining, as on the PC */
    blocks_platform = p;
    int code = blocks_main(argc, argv);
    /* What the PC would do next (platform_sdl.c starts again so). */
    static const char* kinds[] = {"", "host", "join", "alone"};
    if (input.restart > 0 && input.restart <= 3)
        printf("blocks: start again: %s%s%s%s\n", kinds[input.restart], input.restart_address[0] ? " " : "", input.restart_address,
               input.restart_password[0] ? " (with a password)" : "");
    return code;
}
