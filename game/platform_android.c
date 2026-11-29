/* Wardlight, native on Android: the game built into libblocks.so and
 * run by the app (NativeGame.kt) with a window from a SurfaceView, an
 * OpenGL ES 3.0 context and AAudio for the sound.
 *
 * The app talks to the game through the shared input file (shared_io.h)
 * and the environment (WARDLIGHT_INPUT_PATH and the others), set here before
 * blocks_main() runs on the calling thread. The game's output goes to a log
 * file the app reads. The game keeps its state in globals, so it runs once
 * per process: the app gives it a process of its own and ends it after. */
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <aaudio/AAudio.h>
#include <android/log.h>
#include <android/native_window_jni.h>
#include <dlfcn.h>
#include <jni.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "platform.h"

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static ANativeWindow* next_window; /* set by the app, taken by the game's thread */
static int window_changed, quit_requested;

static EGLDisplay display = EGL_NO_DISPLAY;
static EGLConfig config;
static EGLContext context = EGL_NO_CONTEXT;
static EGLSurface surface = EGL_NO_SURFACE, parking = EGL_NO_SURFACE;
static ANativeWindow* window;
static void* gles_library;

static void* get_proc(const char* name) {
    void* p = gles_library ? dlsym(gles_library, name) : NULL;
    return p ? p : (void*)eglGetProcAddress(name);
}

static void present(void) {
    if (surface != EGL_NO_SURFACE) eglSwapBuffers(display, surface);
}

/* Takes the window the app gave last; without one, waits for it (the app
 * is in the background) while the world stands still. */
static void take_window(void) {
    pthread_mutex_lock(&lock);
    while (!next_window && !quit_requested) {
        if (window_changed && surface != EGL_NO_SURFACE) break;
        struct timespec until;
        clock_gettime(CLOCK_REALTIME, &until);
        until.tv_nsec += 100 * 1000000L;
        if (until.tv_nsec >= 1000000000L) until.tv_sec++, until.tv_nsec -= 1000000000L;
        pthread_cond_timedwait(&changed, &lock, &until);
        if (blocks_idle && !next_window) { /* the game stands still: let it tell whoever plays in it */
            pthread_mutex_unlock(&lock);
            blocks_idle();
            pthread_mutex_lock(&lock);
        }
    }
    ANativeWindow* given = next_window;
    int was_changed = window_changed;
    next_window = NULL;
    window_changed = 0;
    pthread_mutex_unlock(&lock);
    if (!was_changed && !given) return;
    if (surface != EGL_NO_SURFACE) {
        eglMakeCurrent(display, parking, parking, context);
        eglDestroySurface(display, surface);
        surface = EGL_NO_SURFACE;
    }
    if (window) ANativeWindow_release(window);
    window = given;
    if (window) {
        surface = eglCreateWindowSurface(display, config, window, NULL);
        if (surface != EGL_NO_SURFACE) eglMakeCurrent(display, surface, surface, context);
    }
}

/* ---- Touches and keys, for the game's own screens ---- */

#define QUEUE 64
static struct { int kind, id; float x, y; } queue[QUEUE]; /* kind: 0 down, 1 move, 2 up, 3 key */
static int queued;
static PlatformInput input;
/* What the app's text field gave for the other players, until the next frame takes it (NativeGame.say). */
static int said_waiting, said_waiting_kind;
static char said_waiting_text[sizeof input.said];
static int frame_w, frame_h;

static void take_input(void) {
    /* Fingers that left last frame are gone; the rest are no longer new. */
    int n = 0;
    for (int i = 0; i < input.touch_count; i++)
        if (!input.touches[i].released) {
            input.touches[n] = input.touches[i];
            input.touches[n].pressed = 0;
            n++;
        }
    input.touch_count = n;
    input.key_count = 0;
    pthread_mutex_lock(&lock);
    if (said_waiting && !input.said_new) {
        memcpy(input.said, said_waiting_text, sizeof input.said);
        input.said_kind = said_waiting_kind;
        input.said_new = 1;
        said_waiting = 0;
    }
    for (int q = 0; q < queued; q++) {
        int kind = queue[q].kind, id = queue[q].id;
        if (kind == 3) {
            if (input.key_count < 16) input.keys[input.key_count++] = id;
            continue;
        }
        int t = -1;
        for (int i = 0; i < input.touch_count; i++)
            if (input.touches[i].id == id && !input.touches[i].released) t = i;
        if (kind == 0 && t < 0 && input.touch_count < 8) {
            t = input.touch_count++;
            input.touches[t].id = id;
            input.touches[t].pressed = 1;
            input.touches[t].released = 0;
        }
        if (t < 0) continue;
        input.touches[t].x = queue[q].x * frame_w;
        input.touches[t].y = queue[q].y * frame_h;
        if (kind == 2) input.touches[t].released = 1;
    }
    queued = 0;
    pthread_mutex_unlock(&lock);
}

static void frame(void* io, int* width, int* height) {
    (void)io;
    pthread_mutex_lock(&lock);
    int pending = window_changed;
    pthread_mutex_unlock(&lock);
    if (pending || surface == EGL_NO_SURFACE) take_window();
    /* Without a window (the app was closed meanwhile) the game draws into
     * the parking surface until it sees the request to quit. */
    if (surface == EGL_NO_SURFACE) {
        if (!quit_requested) usleep(30000);
        return;
    }
    EGLint w = 0, h = 0;
    eglQuerySurface(display, surface, EGL_WIDTH, &w);
    eglQuerySurface(display, surface, EGL_HEIGHT, &h);
    if (w > 0 && h > 0) {
        *width = w;
        *height = h;
        frame_w = w;
        frame_h = h;
    }
    if (blocks_platform && blocks_platform->game_screens) take_input();
}

/* ---- Sound ---- */

static AudioRing* ring;
static AAudioStream* stream;

static aaudio_data_callback_result_t on_audio(AAudioStream* s, void* user, void* data, int32_t frames) {
    (void)s;
    (void)user;
    audio_ring_read(ring, data, frames);
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}

static AudioRing* audio_ring(void) {
    AAudioStreamBuilder* builder;
    if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK) return NULL;
    AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_I16);
    AAudioStreamBuilder_setChannelCount(builder, 2);
    AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setUsage(builder, AAUDIO_USAGE_GAME);
    AAudioStreamBuilder_setDataCallback(builder, on_audio, NULL);
    aaudio_result_t opened = AAudioStreamBuilder_openStream(builder, &stream);
    AAudioStreamBuilder_delete(builder);
    if (opened != AAUDIO_OK) return NULL;
    int rate = AAudioStream_getSampleRate(stream);
    uint32_t capacity = (uint32_t)(rate > 0 ? rate : 48000) / 2;
    ring = calloc(1, 64 + (size_t)capacity * 4);
    ring->version = 1;
    ring->rate = (uint32_t)(rate > 0 ? rate : 48000);
    ring->channels = 2;
    ring->capacity = capacity;
    ring->magic = AUDIO_MAGIC;
    if (AAudioStream_requestStart(stream) != AAUDIO_OK) {
        AAudioStream_close(stream);
        stream = NULL;
        free(ring);
        ring = NULL;
    }
    return ring;
}

/* ---- Calls from the app (io.github.paviogames.wardlight.NativeGame) ---- */

JNIEXPORT void JNICALL Java_io_github_paviogames_wardlight_NativeGame_setSurface(JNIEnv* env, jclass cls, jobject s) {
    (void)cls;
    ANativeWindow* w = s ? ANativeWindow_fromSurface(env, s) : NULL;
    pthread_mutex_lock(&lock);
    if (next_window) ANativeWindow_release(next_window);
    next_window = w;
    window_changed = 1;
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&lock);
}

/* A finger: action 0 down, 1 move, 2 up or cancelled; x and y from 0 to 1 across the view. */
JNIEXPORT void JNICALL Java_io_github_paviogames_wardlight_NativeGame_touch(JNIEnv* env, jclass cls, jint action, jint id,
                                                                           jfloat x, jfloat y) {
    (void)env;
    (void)cls;
    pthread_mutex_lock(&lock);
    /* Moves of the same finger in a row: only the last one counts. */
    if (action == 1 && queued > 0 && queue[queued - 1].kind == 1 && queue[queued - 1].id == id) queued--;
    if (queued < QUEUE) {
        queue[queued].kind = action;
        queue[queued].id = id;
        queue[queued].x = x;
        queue[queued].y = y;
        queued++;
    }
    pthread_mutex_unlock(&lock);
}

/* What the player wrote to the others, or a marker (kind: SAY_* in net.c),
 * from the app's own text field: the game sends it on its next frame. */

JNIEXPORT void JNICALL Java_io_github_paviogames_wardlight_NativeGame_say(JNIEnv* env, jclass cls, jint kind, jstring text) {
    (void)cls;
    const char* utf = text ? (*env)->GetStringUTFChars(env, text, NULL) : NULL;
    pthread_mutex_lock(&lock);
    snprintf(said_waiting_text, sizeof said_waiting_text, "%s", utf ? utf : "");
    said_waiting_kind = kind;
    said_waiting = 1;
    pthread_mutex_unlock(&lock);
    if (utf) (*env)->ReleaseStringUTFChars(env, text, utf);
}

/* Everyone's group as the game last told it (BlocksPlatform.group_view), for
 * the app's group panel: it reads the bytes and makes sense of them itself
 * (BlocksGroup.kt). Room for 256 seats of 26 bytes. */
static uint8_t group_told[256 * 26];
static int group_told_size;

static void group_view(const uint8_t* bytes, int size) {
    pthread_mutex_lock(&lock);
    group_told_size = size < (int)sizeof group_told ? size : (int)sizeof group_told;
    memcpy(group_told, bytes, (size_t)group_told_size);
    pthread_mutex_unlock(&lock);
}

/* The texture packs to choose from as the game last told them
 * (BlocksPlatform.packs_view), for the app's texture dialog: names and
 * counts only (BlocksPacks.kt reads them). Room for 32 packs. */
static uint8_t packs_told[8 + 32 * 100]; /* PACKS_VIEW_SIZE (net.c) */
static int packs_told_size;

static void packs_view(const uint8_t* bytes, int size) {
    pthread_mutex_lock(&lock);
    packs_told_size = size < (int)sizeof packs_told ? size : (int)sizeof packs_told;
    memcpy(packs_told, bytes, (size_t)packs_told_size);
    pthread_mutex_unlock(&lock);
}

/* The world's mods' things and recipes as the game last told them
 * (BlocksPlatform.mods_view), for the app's own screens when a mod asks
 * for them (ModThings.kt reads them). */
static uint8_t mods_told[10240]; /* MODS_VIEW_MOST (mods_net.c) and a little more */
static int mods_told_size;

static void mods_view_told(const uint8_t* bytes, int size) {
    pthread_mutex_lock(&lock);
    mods_told_size = size < (int)sizeof mods_told ? size : (int)sizeof mods_told;
    memcpy(mods_told, bytes, (size_t)mods_told_size);
    pthread_mutex_unlock(&lock);
}

/* The portals as the game last told them (BlocksPlatform.portal_view), for
 * the app's portal panel and the crosshair's label: it reads the bytes and
 * makes sense of them itself (PortalView.kt). */
static uint8_t portals_told[6 + 64 * 68]; /* MAX_PORTALS of PORTAL_VIEW_ENTRY (blocks.c), with its head */
static int portals_told_size;

static void portal_view(const uint8_t* bytes, int size) {
    pthread_mutex_lock(&lock);
    portals_told_size = size < (int)sizeof portals_told ? size : (int)sizeof portals_told;
    memcpy(portals_told, bytes, (size_t)portals_told_size);
    pthread_mutex_unlock(&lock);
}

JNIEXPORT jbyteArray JNICALL Java_io_github_paviogames_wardlight_NativeGame_portalView(JNIEnv* env, jclass cls) {
    (void)cls;
    static uint8_t copy[sizeof portals_told];
    pthread_mutex_lock(&lock);
    int size = portals_told_size;
    memcpy(copy, portals_told, (size_t)size);
    pthread_mutex_unlock(&lock);
    jbyteArray out = (*env)->NewByteArray(env, (jsize)size);
    if (out) (*env)->SetByteArrayRegion(env, out, 0, (jsize)size, (const jbyte*)copy);
    return out;
}

/* The build mode as the game last told it (BlocksPlatform.build_view), for
 * the app's bar and notebook panel (BuildView.kt). */
static uint8_t build_told[63 + 128 * 79 + 54 + 100]; /* BUILD_VIEW_HEAD, PLANS_EACH of BUILD_VIEW_ENTRY, BUILD_VIEW_OFFER and BUILD_VIEW_TAUGHT (blocks.c) */
static int build_told_size;

static void build_view(const uint8_t* bytes, int size) {
    pthread_mutex_lock(&lock);
    build_told_size = size < (int)sizeof build_told ? size : (int)sizeof build_told;
    memcpy(build_told, bytes, (size_t)build_told_size);
    pthread_mutex_unlock(&lock);
}

JNIEXPORT jbyteArray JNICALL Java_io_github_paviogames_wardlight_NativeGame_buildView(JNIEnv* env, jclass cls) {
    (void)cls;
    static uint8_t copy[sizeof build_told];
    pthread_mutex_lock(&lock);
    int size = build_told_size;
    memcpy(copy, build_told, (size_t)size);
    pthread_mutex_unlock(&lock);
    jbyteArray out = (*env)->NewByteArray(env, (jsize)size);
    if (out) (*env)->SetByteArrayRegion(env, out, 0, (jsize)size, (const jbyte*)copy);
    return out;
}

/* What the player said aloud to a survivor, as the app recorded it
 * (VoiceTalk.kt), until the game's thread takes it for the survivors' ear
 * (voice.c), which keeps nothing of the sound itself: six seconds at most. */
#define HEARD_MOST (16000 * 6)
static int16_t heard_waiting[HEARD_MOST];
static int heard_count, heard_rate, heard_tag;

JNIEXPORT void JNICALL Java_io_github_paviogames_wardlight_NativeGame_hear(JNIEnv* env, jclass cls, jshortArray pcm, jint rate,
                                                                            jint tag) {
    (void)cls;
    if (!pcm) return;
    jsize n = (*env)->GetArrayLength(env, pcm);
    if (n > HEARD_MOST) n = HEARD_MOST;
    pthread_mutex_lock(&lock);
    (*env)->GetShortArrayRegion(env, pcm, 0, n, heard_waiting);
    heard_count = n;
    heard_rate = rate;
    heard_tag = tag;
    pthread_mutex_unlock(&lock);
}

/* The words of that same say, as the app's recognizer heard them, and when
 * each was said (ms from the recording's start, two a word): for its tune,
 * to the other players (voice.c, voice_spoken_put). */
#define SPOKEN_TEXT 121
#define SPOKEN_WORDS 24
static char spoken_waiting[SPOKEN_TEXT];
static int spoken_times[2 * SPOKEN_WORDS], spoken_pairs, spoken_tag, spoken_has;

JNIEXPORT void JNICALL Java_io_github_paviogames_wardlight_NativeGame_spoken(JNIEnv* env, jclass cls, jint tag, jstring text,
                                                                              jintArray times) {
    (void)cls;
    if (!text) return;
    const char* chars = (*env)->GetStringUTFChars(env, text, NULL);
    if (!chars) return;
    jsize n = times ? (*env)->GetArrayLength(env, times) / 2 : 0;
    if (n > SPOKEN_WORDS) n = SPOKEN_WORDS;
    pthread_mutex_lock(&lock);
    snprintf(spoken_waiting, sizeof spoken_waiting, "%s", chars);
    if (n > 0) (*env)->GetIntArrayRegion(env, times, 0, 2 * n, spoken_times);
    spoken_pairs = n;
    spoken_tag = tag;
    spoken_has = 1;
    pthread_mutex_unlock(&lock);
    (*env)->ReleaseStringUTFChars(env, text, chars);
}

static int take_spoken(int* tag, char* text, int size, int* times, int most, int* pairs) {
    pthread_mutex_lock(&lock);
    int has = spoken_has;
    if (has) {
        snprintf(text, (size_t)size, "%s", spoken_waiting);
        int n = spoken_pairs < most ? spoken_pairs : most;
        memcpy(times, spoken_times, (size_t)(2 * n) * sizeof *times);
        *pairs = n;
        *tag = spoken_tag;
        spoken_has = 0;
        memset(spoken_waiting, 0, sizeof spoken_waiting); /* the words are not kept here either */
    }
    pthread_mutex_unlock(&lock);
    return has;
}

/* Other players' says, waiting for the app to say them aloud
 * (NativeGame.playerSaid, PlayerVoice.kt): the gain and the say as it
 * crossed (voice.c, VoiceSaid), a few at most. */
#define PLAYER_SAID_BYTES 249
#define PLAYER_SAID_WAITING 4
static uint8_t player_said_waiting[PLAYER_SAID_WAITING][PLAYER_SAID_BYTES];
static int player_said_count;
static int voice_echo_on;

static void player_said(const uint8_t* bytes, int size) {
    if (size != PLAYER_SAID_BYTES) return;
    pthread_mutex_lock(&lock);
    if (player_said_count == PLAYER_SAID_WAITING) { /* the oldest goes */
        memmove(player_said_waiting[0], player_said_waiting[1], sizeof player_said_waiting[0] * (PLAYER_SAID_WAITING - 1));
        player_said_count--;
    }
    memcpy(player_said_waiting[player_said_count++], bytes, PLAYER_SAID_BYTES);
    pthread_mutex_unlock(&lock);
}

JNIEXPORT jbyteArray JNICALL Java_io_github_paviogames_wardlight_NativeGame_playerSaid(JNIEnv* env, jclass cls) {
    (void)cls;
    uint8_t copy[PLAYER_SAID_BYTES];
    pthread_mutex_lock(&lock);
    int has = player_said_count > 0;
    if (has) {
        memcpy(copy, player_said_waiting[0], sizeof copy);
        memmove(player_said_waiting[0], player_said_waiting[1], sizeof player_said_waiting[0] * (PLAYER_SAID_WAITING - 1));
        player_said_count--;
    }
    pthread_mutex_unlock(&lock);
    if (!has) return NULL;
    jbyteArray out = (*env)->NewByteArray(env, PLAYER_SAID_BYTES);
    if (out) (*env)->SetByteArrayRegion(env, out, 0, PLAYER_SAID_BYTES, (const jbyte*)copy);
    return out;
}

JNIEXPORT void JNICALL Java_io_github_paviogames_wardlight_NativeGame_voiceEcho(JNIEnv* env, jclass cls, jboolean on) {
    (void)env, (void)cls;
    pthread_mutex_lock(&lock);
    voice_echo_on = on ? 1 : 0;
    pthread_mutex_unlock(&lock);
}

static int voice_echo(void) {
    pthread_mutex_lock(&lock);
    int on = voice_echo_on;
    pthread_mutex_unlock(&lock);
    return on;
}

/* The things the survivor last spoken to knows the word for (voice.c), for
 * the app's recognizer (VoiceGrammar): palette index + 1 each. */
static uint8_t voice_told[64];
static int voice_told_size;

static void voice_view(const uint8_t* bytes, int size) {
    pthread_mutex_lock(&lock);
    voice_told_size = size < (int)sizeof voice_told ? size : (int)sizeof voice_told;
    if (voice_told_size > 0) memcpy(voice_told, bytes, (size_t)voice_told_size);
    pthread_mutex_unlock(&lock);
}

JNIEXPORT jbyteArray JNICALL Java_io_github_paviogames_wardlight_NativeGame_voiceView(JNIEnv* env, jclass cls) {
    (void)cls;
    uint8_t copy[sizeof voice_told];
    pthread_mutex_lock(&lock);
    int size = voice_told_size;
    memcpy(copy, voice_told, sizeof copy);
    pthread_mutex_unlock(&lock);
    jbyteArray out = (*env)->NewByteArray(env, size);
    if (out && size > 0) (*env)->SetByteArrayRegion(env, out, 0, size, (const jbyte*)copy);
    return out;
}

/* What the app's speech recognizer holds with its model open (VoskVoice.kt),
 * for the memory ceiling. */
static size_t voice_held;

JNIEXPORT void JNICALL Java_io_github_paviogames_wardlight_NativeGame_voiceMemory(JNIEnv* env, jclass cls, jlong bytes) {
    (void)env, (void)cls;
    pthread_mutex_lock(&lock);
    voice_held = bytes > 0 ? (size_t)bytes : 0;
    pthread_mutex_unlock(&lock);
}

static size_t voice_memory(void) {
    pthread_mutex_lock(&lock);
    size_t held = voice_held;
    pthread_mutex_unlock(&lock);
    return held;
}

static int take_heard(int16_t* pcm, int most, int* rate, int* tag) {
    pthread_mutex_lock(&lock);
    int n = heard_count < most ? heard_count : most;
    if (n > 0) {
        memcpy(pcm, heard_waiting, (size_t)n * sizeof *pcm);
        memset(heard_waiting, 0, (size_t)heard_count * sizeof *heard_waiting); /* the sound is not kept */
        *rate = heard_rate;
        *tag = heard_tag;
    }
    heard_count = 0;
    pthread_mutex_unlock(&lock);
    return n;
}

/* What the app wrote, where the game's own screens are not shown (they
 * take it with the rest of their input, take_input). */
static int take_said(int* kind, char* text, int size) {
    if (blocks_platform && blocks_platform->game_screens) return 0;
    pthread_mutex_lock(&lock);
    int had = said_waiting;
    if (had) {
        *kind = said_waiting_kind;
        snprintf(text, (size_t)size, "%s", said_waiting_text);
        said_waiting = 0;
    }
    pthread_mutex_unlock(&lock);
    return had;
}

JNIEXPORT jbyteArray JNICALL Java_io_github_paviogames_wardlight_NativeGame_groupView(JNIEnv* env, jclass cls) {
    (void)cls;
    static uint8_t copy[sizeof group_told];
    pthread_mutex_lock(&lock);
    int size = group_told_size;
    memcpy(copy, group_told, (size_t)size);
    pthread_mutex_unlock(&lock);
    jbyteArray out = (*env)->NewByteArray(env, (jsize)size);
    if (out) (*env)->SetByteArrayRegion(env, out, 0, (jsize)size, (const jbyte*)copy);
    return out;
}

JNIEXPORT jbyteArray JNICALL Java_io_github_paviogames_wardlight_NativeGame_packsView(JNIEnv* env, jclass cls) {
    (void)cls;
    static uint8_t copy[sizeof packs_told];
    pthread_mutex_lock(&lock);
    int size = packs_told_size;
    memcpy(copy, packs_told, (size_t)size);
    pthread_mutex_unlock(&lock);
    jbyteArray out = (*env)->NewByteArray(env, (jsize)size);
    if (out) (*env)->SetByteArrayRegion(env, out, 0, (jsize)size, (const jbyte*)copy);
    return out;
}

/* The choices a world is made with (world_options.c): the same list the
 * PC's screens draw, for the app's new-world dialog (WorldOptions.kt). */
JNIEXPORT jstring JNICALL Java_io_github_paviogames_wardlight_NativeGame_worldOptions(JNIEnv* env, jclass cls) {
    (void)cls;
    static char text[16384];
    world_options_describe(text, (int)sizeof text);
    return (*env)->NewStringUTF(env, text);
}

JNIEXPORT jbyteArray JNICALL Java_io_github_paviogames_wardlight_NativeGame_modsView(JNIEnv* env, jclass cls) {
    (void)cls;
    static uint8_t copy[sizeof mods_told];
    pthread_mutex_lock(&lock);
    int size = mods_told_size;
    memcpy(copy, mods_told, (size_t)size);
    pthread_mutex_unlock(&lock);
    jbyteArray out = (*env)->NewByteArray(env, (jsize)size);
    if (out) (*env)->SetByteArrayRegion(env, out, 0, (jsize)size, (const jbyte*)copy);
    return out;
}

/* A key for the game's screens (BLOCKS_KEY_* in platform.h), such as Back for the menu. */
JNIEXPORT void JNICALL Java_io_github_paviogames_wardlight_NativeGame_key(JNIEnv* env, jclass cls, jint key) {
    (void)env;
    (void)cls;
    pthread_mutex_lock(&lock);
    if (queued < QUEUE) {
        queue[queued].kind = 3;
        queue[queued].id = key;
        queued++;
    }
    pthread_mutex_unlock(&lock);
}

JNIEXPORT void JNICALL Java_io_github_paviogames_wardlight_NativeGame_stop(JNIEnv* env, jclass cls) {
    (void)env;
    (void)cls;
    pthread_mutex_lock(&lock);
    quit_requested = 1;
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&lock);
}

static char** strings(JNIEnv* env, jobjectArray array, int* count) {
    int n = array ? (*env)->GetArrayLength(env, array) : 0;
    char** out = calloc((size_t)n + 1, sizeof *out);
    for (int i = 0; i < n; i++) {
        jstring js = (*env)->GetObjectArrayElement(env, array, i);
        const char* c = (*env)->GetStringUTFChars(env, js, NULL);
        out[i] = strdup(c);
        (*env)->ReleaseStringUTFChars(env, js, c);
        (*env)->DeleteLocalRef(env, js);
    }
    *count = n;
    return out;
}

/* Runs the game until it exits; returns its exit code. [args] are the
 * game's arguments after the program's name (width, height, FPS limit), [environment] "NAME=value" lines. Blocking. */
JNIEXPORT jint JNICALL Java_io_github_paviogames_wardlight_NativeGame_run(JNIEnv* env, jclass cls, jobjectArray args,
                                                                         jobjectArray environment, jstring log_path) {
    (void)cls;
    const char* log = (*env)->GetStringUTFChars(env, log_path, NULL);
    if (freopen(log, "w", stdout)) setvbuf(stdout, NULL, _IOLBF, 0);
    (*env)->ReleaseStringUTFChars(env, log_path, log);

    int env_count;
    char** vars = strings(env, environment, &env_count);
    for (int i = 0; i < env_count; i++) {
        char* eq = strchr(vars[i], '=');
        if (!eq) continue;
        *eq = 0;
        setenv(vars[i], eq + 1, 1);
    }
    int arg_count;
    char** given = strings(env, args, &arg_count);
    char** argv = calloc((size_t)arg_count + 2, sizeof *argv);
    argv[0] = "blocks";
    for (int i = 0; i < arg_count; i++) argv[i + 1] = given[i];

    gles_library = dlopen("libGLESv3.so", RTLD_NOW | RTLD_LOCAL);
    display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (!eglInitialize(display, NULL, NULL) || !eglBindAPI(EGL_OPENGL_ES_API)) {
        printf("blocks: no EGL\n");
        return 1;
    }
    const EGLint attribs[] = {EGL_SURFACE_TYPE, EGL_WINDOW_BIT | EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE,
                              EGL_OPENGL_ES3_BIT_KHR, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8,
                              EGL_ALPHA_SIZE, 8, EGL_NONE};
    EGLint count = 0;
    if (!eglChooseConfig(display, attribs, &config, 1, &count) || count < 1) {
        printf("blocks: no OpenGL ES 3 config\n");
        return 1;
    }
    const EGLint ctx_attribs[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    context = eglCreateContext(display, config, EGL_NO_CONTEXT, ctx_attribs);
    const EGLint park_size[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
    parking = eglCreatePbufferSurface(display, config, park_size);
    if (context == EGL_NO_CONTEXT || !eglMakeCurrent(display, parking, parking, context)) {
        printf("blocks: no OpenGL ES 3 context (0x%x)\n", eglGetError());
        return 1;
    }
    take_window(); /* the first window, before the first frame */
    int w = 0, h = 0;
    frame(NULL, &w, &h);
    if (w > 0 && h > 0 && arg_count >= 2) { /* draw at the window's real size */
        static char ws[16], hs[16];
        snprintf(ws, sizeof ws, "%d", w);
        snprintf(hs, sizeof hs, "%d", h);
        argv[1] = ws;
        argv[2] = hs;
    }

    static BlocksPlatform platform;
    platform.gles = 1;
    platform.get_proc = get_proc;
    platform.present = present;
    platform.frame = frame;
    platform.audio_ring = audio_ring;
    platform.group_view = group_view;
    platform.packs_view = packs_view;
    platform.mods_view = mods_view_told;
    platform.portal_view = portal_view;
    platform.build_view = build_view;
    platform.take_said = take_said;
    platform.take_heard = take_heard;
    platform.take_spoken = take_spoken;
    platform.player_said = player_said;
    platform.voice_echo = voice_echo;
    platform.voice_view = voice_view;
    platform.voice_memory = voice_memory;
    /* The game's own screens, with touch controls, instead of the app's. */
    const char* screens = getenv("WARDLIGHT_SCREENS");
    if (screens && screens[0] == '1') {
        platform.game_screens = 1;
        input.touch = 1;
        input.pointer_x = input.pointer_y = -1;
        platform.input = &input;
    }
    blocks_platform = &platform;
    int code = blocks_main(arg_count + 1, argv);

    if (stream) {
        AAudioStream_requestStop(stream);
        AAudioStream_close(stream);
    }
    eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (surface != EGL_NO_SURFACE) eglDestroySurface(display, surface);
    eglDestroySurface(display, parking);
    eglDestroyContext(display, context);
    if (window) ANativeWindow_release(window);
    fflush(stdout);
    __android_log_print(ANDROID_LOG_INFO, "Wardlight", "game exited with %d", code);
    return code;
}
