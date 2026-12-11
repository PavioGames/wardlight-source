/* Wardlight: the mixer, the sounds made by code and the sound files.
 * Drawing and sound only (see blocks.c): the rules ask for sounds by
 * name (sounds.c) and this plays them. */

/* ---- Audio ------------------------------------------------------------ */

/* The ring of samples (AudioRing) is in platform.h; the platform plays it. */

/* The sounds' files, under sfx/ (see Sound files), are named in sounds.c
 * (sound_names): <name>.ogg, or takes <name>_1.ogg to _4.ogg that take turns. */
/* What plays when a file-only sound is missing: a made-up one, or -1 for silence. */
static const signed char sound_stand_in[] = {
    SND_BREAK, SND_PLACE, -1, SND_PLACE, SND_BREAK, SND_BREAK, SND_BREAK, SND_STEP, -1, -1, SND_BREAK, -1, -1, -1, -1,
    -1, -1, SND_BREAK, -1, -1, -1, -1, SND_CHIRP, -1,
    SND_PLACE, /* recorder: its button's click */
    SND_PLACE, /* paper */
    -1, -1};
_Static_assert(sizeof sound_stand_in == SOUNDS - MADE_SOUNDS, "a stand-in (or -1) for each sound that is only a file");
#define TAKES 4

/* A sound's samples, mono at the ring's rate, in 16 bits: SAMPLE_ONE is
 * full scale, which leaves room for the made-up sounds that go past it
 * before the mixer's soft clip. Half the memory of floats, and the files
 * are 16 bits to begin with. */
#define SAMPLE_ONE 16384.0f
typedef struct {
    int16_t* data;
    int length;
} Sound;

static int16_t to_sample(float v) {
    float s = v * SAMPLE_ONE;
    return (int16_t)(s > 32767 ? 32767 : s < -32768 ? -32768 : s);
}

typedef struct {
    const Sound* sound;
    int pos;
    float left, right, pitch, frac;
    int kind; /* SOUND_*: its own volume */
} Voice;

#define VOICES 24

/* Sounds that keep going, louder or softer as the game asks (set_loops):
 * the wind, the crackle of the nearest campfire, the world around (insects
 * at night, birds at dawn, water, leaves), the mist and the other side, a
 * kiln, the calm hum inside a lit beacon's sanctuary, the survivors talking by their fire at night, and the protagonist's breath running and heart when hurt. Only the
 * wind and the crackle are made up without their file. */
enum { LOOP_WIND, LOOP_CAMPFIRE, LOOP_INSECTS, LOOP_DAWN, LOOP_WATER, LOOP_LEAVES, LOOP_MIST, LOOP_HUM, LOOP_OTHER_SIDE,
       LOOP_KILN, LOOP_SANCTUARY, LOOP_LOW_HEALTH, LOOP_SURVIVORS, LOOP_RUN_BREATH, LOOPS };
static const char* const loop_files[LOOPS] = {
    "ambient/wind.ogg", "sfx/campfire.ogg", "ambient/night_insects.ogg", "ambient/dawn.ogg", "ambient/water.ogg",
    "ambient/leaves.ogg", "ambient/mist.ogg", "ambient/hum.ogg", "ambient/other_side.ogg", "sfx/kiln.ogg",
    "ambient/sanctuary.ogg", "player/low_health.ogg", "ambient/survivors.ogg", NULL /* in the profile's voice: see load_player_voice */};
/* Whose volume each loop follows (SOUND_*). */
static const unsigned char loop_kinds[LOOPS] = {SOUND_AMBIENT, SOUND_EFFECTS, SOUND_AMBIENT, SOUND_AMBIENT, SOUND_AMBIENT,
                                                SOUND_AMBIENT, SOUND_AMBIENT, SOUND_AMBIENT, SOUND_AMBIENT, SOUND_EFFECTS,
                                                SOUND_AMBIENT, SOUND_EFFECTS, SOUND_RESIDENTS, SOUND_EFFECTS};

/* A long loop is not decoded whole: its file stays open and is decoded a
 * little ahead of where it plays, mixed down to mono and resampled to the
 * ring's rate as it goes, and starts over at its end. The ambient beds
 * (6 to 25 s) are decoded whole, only while they are heard: decoding them
 * as they played was over half the mixing on the M12,
 * and one silent for 30 s lets go of its samples (sounds_trim). */
#define STREAM_SECONDS 60.0f /* a loop's file longer than this plays from the file */
#define STREAM_CHUNK 2048   /* frames decoded at a time */
typedef struct {
    stb_vorbis* v;                /* NULL: not playing from a file */
    int rate, channels;           /* the file's */
    short buf[STREAM_CHUNK + 1];  /* decoded, mono, at the file's rate (the last one kept for the next chunk) */
    int have;                     /* frames in buf */
    double at;                    /* where in buf the next sample to play falls */
    size_t bytes;                 /* what the decoder takes */
} Stream;

typedef struct {
    Sound sound; /* empty: the wind is made up as it plays (unless it has a file); the crackle never is */
    Stream stream; /* or, for a long one, its file as it plays */
    int pos;
    float gain;
    volatile float target; /* set by the game loop */
    /* The file it plays, when it has one: under a memory ceiling a loop that
     * has been silent a while lets go of its samples, and they are read
     * again from here when it is to be heard (sounds_trim). */
    char file[96];
    float quiet;           /* seconds it has been silent */
    volatile int reading;  /* its file is being read again */
} Loop;

static struct {
    AudioRing* ring;
    int16_t* samples;
    int rate;
    Sound sounds[SOUNDS][TAKES];
    int takes[SOUNDS], next_take[SOUNDS];
    Voice voices[VOICES];
    Loop loops[LOOPS];
    Sound speech; /* a voice reading a note, from a file */
    int speech_pos;
    int speech_token; /* a recorder's voice: the press of play it answers (0: not one) */
    pthread_mutex_t lock;
    pthread_t thread;
    volatile int running;
    float wind_state, wind_gust, wind_phase;
    uint32_t noise;
    double next_chirp;
    uint64_t mixed;
    int peak_voices;
    long started, stolen, faint; /* sounds started, voices taken from one still playing, started under SOUND_UNHEARD */
    double mix_ms;               /* time spent mixing (the audio thread) */
    volatile float volume; /* 0-1, from the in-game settings */
    volatile float kind_volume[SOUND_KINDS]; /* 0-1, each kind's under it (SharedIo sound_down) */
} audio = {.lock = PTHREAD_MUTEX_INITIALIZER, .noise = 22222, .volume = 1.0f, .kind_volume = {1, 1, 1, 1}};

static float audio_noise(void) {
    audio.noise = audio.noise * 1664525u + 1013904223u;
    return (int32_t)audio.noise / 2147483648.0f;
}

/* All sounds are made here from noise and sine waves: no sound files. */
static Sound make_sound(float seconds, int kind) {
    Sound s;
    s.length = (int)(seconds * audio.rate);
    s.data = calloc((size_t)s.length, sizeof *s.data);
    float lp = 0, lp2 = 0, phase = 0;
    for (int i = 0; i < s.length; i++) {
        float t = (float)i / audio.rate, k = (float)i / s.length;
        float n = audio_noise(), v = 0;
        switch (kind) {
        case SND_STEP: case SND_STEP2: { /* a soft crunch on grass */
            float cut = kind == SND_STEP ? 0.18f : 0.24f;
            lp += cut * (n - lp);
            v = lp * expf(-t * 45.0f) * 2.2f;
            break;
        }
        case SND_BREAK: { /* crumbling: noise with clicks, darker as it ends */
            lp += (0.5f - 0.4f * k) * (n - lp);
            float clicks = (i % (audio.rate / 37) < 40) ? 1.6f : 1.0f;
            v = lp * clicks * expf(-t * 11.0f) * 1.6f;
            break;
        }
        case SND_PLACE: /* a wooden knock */
            phase += 2 * 3.14159265f * (180.0f - 60.0f * k) / audio.rate;
            lp += 0.3f * (n - lp);
            v = (sinf(phase) * 0.9f + lp * 0.6f) * expf(-t * 30.0f);
            break;
        case SND_JUMP: /* a short whoosh */
            lp += (0.05f + 0.25f * k) * (n - lp);
            v = lp * sinf(3.14159265f * k) * 1.4f;
            break;
        case SND_SPLASH: /* water: bright noise, slower decay */
            lp += 0.6f * (n - lp);
            lp2 += 0.08f * (lp - lp2);
            v = (lp - lp2) * expf(-t * 5.0f) * 1.8f;
            break;
        case MADE_SOUNDS: { /* a campfire: soft hiss, a low rumble and random pops */
            lp += 0.02f * (n - lp);
            lp2 += 0.5f * (n - lp2);
            float pop = audio_noise() > 0.9993f ? 1.0f : 0;
            phase = phase * 0.995f + pop * (0.6f + 0.4f * audio_noise());
            v = lp * 0.9f + lp2 * 0.05f + phase * lp2 * 1.4f;
            break;
        }
        default: { /* a bird: three quick rising chirps */
            float local = fmodf(t, 0.11f);
            float f = 2600.0f + 9000.0f * local;
            phase += 2 * 3.14159265f * f / audio.rate;
            v = local < 0.07f ? sinf(phase) * sinf(3.14159265f * local / 0.07f) * 0.5f : 0;
            break;
        }
        }
        s.data[i] = to_sample(v);
    }
    return s;
}

/* Starts a sound; pan -1 (left) to 1 (right). Callable from the game loop. */
static void play_sound_data(const Sound* sound, float gain, float pan, float pitch, int kind) {
    if (!audio.ring || !sound->data) return;
    pthread_mutex_lock(&audio.lock);
    Voice* v = NULL;
    for (int i = 0; i < VOICES && !v; i++)
        if (!audio.voices[i].sound) v = &audio.voices[i];
    audio.started++;
    if (gain < SOUND_UNHEARD) audio.faint++;
    if (!v) { /* all busy: steal the first */
        v = &audio.voices[0];
        audio.stolen++;
    }
    if (pan < -1) pan = -1;
    if (pan > 1) pan = 1;
    v->sound = sound;
    v->pos = 0;
    v->frac = 0;
    v->pitch = pitch;
    v->kind = kind >= 0 && kind < SOUND_KINDS ? kind : SOUND_EFFECTS;
    v->left = gain * sqrtf(0.5f * (1 - pan));
    v->right = gain * sqrtf(0.5f * (1 + pan));
    pthread_mutex_unlock(&audio.lock);
}

static void play_sound(int id, float gain, float pan, float pitch) {
    if (net_heard_elsewhere(EVENT_SOUND, id, 0, gain, pan, pitch)) return; /* for a player on another machine */
    if (!audio.takes[id]) {
        if (id < MADE_SOUNDS || sound_stand_in[id - MADE_SOUNDS] < 0) return;
        id = sound_stand_in[id - MADE_SOUNDS];
    }
    if (!audio.takes[id]) return; /* no sound device: the made-up sounds were never made */
    play_sound_data(&audio.sounds[id][audio.next_take[id]++ % audio.takes[id]], gain, pan, pitch, SOUND_EFFECTS);
}

/* Whether a sound has a file (not a made-up stand-in). */
static int has_sound(int id) { return id >= MADE_SOUNDS ? audio.takes[id] > 0 : 1; }

/* The protagonist's voice: from the sound
 * files' player/f/ or player/m/, as the player's profile chose
 * (WARDLIGHT_VOICE), each with up to four takes (<name>_1.ogg...) that
 * take turns. Without the files, the protagonist is silent. */
static Sound player_sounds[PLAYER_SOUNDS][TAKES];
static int player_takes[PLAYER_SOUNDS], player_next[PLAYER_SOUNDS];

static int load_sound(const char* name, Sound* out);

static void load_hints(char voice);
static void set_loop_sound(int loop, const char* name);

static void load_player_voice(void) {
    const char* v = getenv("WARDLIGHT_VOICE");
    char voice = v && v[0] == 'm' ? 'm' : 'f';
    char name[96];
    snprintf(name, sizeof name, "player/%c/run_breath.ogg", voice);
    set_loop_sound(LOOP_RUN_BREATH, name);
    for (int i = 0; i < PLAYER_SOUNDS; i++) {
        if (i == PS_HUNGRY) { /* the belly: one for both voices */
            if (load_sound("player/hungry.ogg", &player_sounds[i][0])) __atomic_store_n(&player_takes[i], 1, __ATOMIC_RELEASE);
            continue;
        }
        snprintf(name, sizeof name, "player/%c/%s.ogg", voice, player_sound_names[i]);
        if (load_sound(name, &player_sounds[i][0])) {
            __atomic_store_n(&player_takes[i], 1, __ATOMIC_RELEASE);
            continue;
        }
        for (int k = 0; k < TAKES; k++) {
            snprintf(name, sizeof name, "player/%c/%s_%d.ogg", voice, player_sound_names[i], k + 1);
            if (load_sound(name, &player_sounds[i][player_takes[i]])) __atomic_add_fetch(&player_takes[i], 1, __ATOMIC_RELEASE);
        }
    }
    load_hints(voice);
}

static int has_player_sound(int which) { return player_takes[which] > 0; }

static void play_player(int which, float gain) {
    if (net_heard_elsewhere(EVENT_PLAYER, which, 0, gain, 0, 0)) return;
    if (!player_takes[which]) return;
    int k = player_next[which]++ % player_takes[which];
    play_sound_data(&player_sounds[which][k], gain, 0, 1.0f, SOUND_PLAYERS);
}

/* Short hint lines (voice-scripts.md, "Falas curtas de dica"): the
 * protagonist says what they feel or see, now and then, in the profile's
 * voice (player/f/hint_*.ogg or player/m/). Each waits a while before it can
 * be said again, and never two close together; see hints_frame. */
static Sound hint_sounds[HINTS];
static double hint_last[HINTS], hint_any;

static void load_hints(char voice) {
    for (int i = 0; i < HINTS; i++) {
        char name[64];
        snprintf(name, sizeof name, "player/%c/hint_%s.ogg", voice, hint_names[i]);
        load_sound(name, &hint_sounds[i]);
    }
}

/* Says hint [which] unless it was said in the last [again] seconds or any
 * hint in the last few. */
static void say_hint(int which, double again) {
    if (net_heard_elsewhere(EVENT_HINT, which, 0, (float)again, 0, 0)) return;
    double now = now_ms() / 1000.0;
    if (!hint_sounds[which].data || now - hint_any < 6 || (hint_last[which] > 0 && now - hint_last[which] < again)) return;
    hint_last[which] = hint_any = now;
    play_sound_data(&hint_sounds[which], 0.95f, 0, 1.0f, SOUND_PLAYERS);
    printf("blocks: the player says hint_%s\n", hint_names[which]);
}

static double hint_silence(void) { return now_ms() / 1000.0 - hint_any; }

/* Mixes frames into the ring: the active voices plus wind and birds. */
/* The next sample of a loop playing from its file, at the ring's rate and
 * in a Sound's scale (SAMPLE_ONE full). Decodes on when what was decoded
 * runs out, and starts the file over at its end. */
static double decode_ms; /* of mix_ms, decoding the loops played from their files */
static int16_t stream_next(Stream* s) {
    while (s->at + 1 >= s->have) {
        short frame[STREAM_CHUNK * 2 * 4]; /* up to 8 channels, interleaved */
        int keep = s->have > 0, want = STREAM_CHUNK - keep, channels = s->channels;
        if (keep) {
            s->buf[0] = s->buf[s->have - 1];
            s->at -= s->have - 1;
        }
        if (want * channels > (int)(sizeof frame / sizeof frame[0])) want = (int)(sizeof frame / sizeof frame[0]) / channels;
        double d0 = now_ms();
        int n = stb_vorbis_get_samples_short_interleaved(s->v, channels, frame, want * channels);
        decode_ms += now_ms() - d0;
        if (n <= 0) { /* its end: from the start again */
            stb_vorbis_seek_start(s->v);
            n = stb_vorbis_get_samples_short_interleaved(s->v, channels, frame, want * channels);
            if (n <= 0) return 0;
        }
        for (int i = 0; i < n; i++) {
            int sum = 0;
            for (int c = 0; c < channels; c++) sum += frame[i * channels + c];
            s->buf[keep + i] = (short)(sum / channels);
        }
        s->have = keep + n;
    }
    int a = (int)s->at;
    float f = (float)(s->at - a), v = s->buf[a] + (s->buf[a + 1] - s->buf[a]) * f;
    s->at += (double)s->rate / audio.rate;
    return (int16_t)(v * (SAMPLE_ONE / 32768.0f));
}

/* Mixes [frames] frames from [start] on into the ring, a block at a time:
 * each bed (the wind, the loops, a voice reading) and each sound in turn
 * over the block, the slow things (the gusts, how loud a loop is going)
 * once a block, and the ring's place found once a block. */
#define MIX_BLOCK 256
static void mix(uint64_t start, int frames) {
    static float wind[MIX_BLOCK], bed[MIX_BLOCK], left[MIX_BLOCK], right[MIX_BLOCK];
    const float one = 1.0f / SAMPLE_ONE;
    pthread_mutex_lock(&audio.lock);
    int active = 0;
    for (int i = 0; i < VOICES; i++) active += audio.voices[i].sound != NULL;
    if (active > audio.peak_voices) audio.peak_voices = active;
    /* Loops that are silent and stay so only move on, all at once. */
    int playing[LOOPS], loud = 0;
    for (int i = 0; i < LOOPS; i++) {
        Loop* lo = &audio.loops[i];
        if (!lo->sound.data && !lo->stream.v) continue;
        if (lo->gain < 0.001f && lo->target < 0.001f) {
            lo->gain = 0;
            if (lo->sound.data) lo->pos = (int)((lo->pos + (int64_t)frames) % lo->sound.length); /* one from its file waits where it is */
        } else {
            playing[loud++] = i;
        }
    }
    int made_wind = !audio.loops[LOOP_WIND].file[0];
    uint32_t capacity = audio.ring->capacity, at = (uint32_t)(start % capacity);
    for (int done = 0; done < frames;) {
        int n = frames - done < MIX_BLOCK ? frames - done : MIX_BLOCK;
        /* Wind: slowly varying, filtered noise; the gusts change over seconds. */
        audio.wind_phase += (float)n / audio.rate;
        float gust = 0.5f + 0.5f * sinf(audio.wind_phase * 0.23f) * sinf(audio.wind_phase * 0.071f + 1.0f);
        float wind_gain = (0.12f + 0.25f * gust) * audio.kind_volume[SOUND_AMBIENT];
        if (made_wind)
            for (int f = 0; f < n; f++) {
                audio.wind_state += 0.012f * (audio_noise() - audio.wind_state);
                wind[f] = audio.wind_state * wind_gain;
            }
        else
            memset(wind, 0, (size_t)n * sizeof wind[0]);
        memset(bed, 0, (size_t)n * sizeof bed[0]);
        /* The loops, each easing to how loud it should be (over a few tenths
         * of a second: by 0.0002 of the way a frame, a block's worth at once). */
        float ease = 1.0f - powf(1.0f - 0.0002f, (float)n);
        for (int k = 0; k < loud; k++) {
            Loop* lo = &audio.loops[playing[k]];
            float g0 = lo->gain, g1 = g0 + (lo->target - g0) * ease, step = (g1 - g0) / n, kv = audio.kind_volume[loop_kinds[playing[k]]];
            float g = g0 * one * kv;
            lo->gain = g1;
            step *= one * kv;
            if (lo->stream.v) {
                for (int f = 0; f < n; f++, g += step) bed[f] += stream_next(&lo->stream) * g;
                continue;
            }
            const int16_t* data = lo->sound.data;
            int pos = lo->pos, length = lo->sound.length;
            if (g0 > 0.001f || g1 > 0.001f)
                for (int f = 0; f < n; f++, g += step) {
                    bed[f] += data[pos] * g;
                    if (++pos >= length) pos = 0;
                }
            else
                pos = (int)((pos + (int64_t)n) % length);
            lo->pos = pos;
        }
        if (audio.speech.data) {
            int f = 0;
            float said = one * audio.kind_volume[SOUND_RESIDENTS]; /* a note read aloud, a voice message: a resident's voice */
            for (; f < n && audio.speech_pos < audio.speech.length; f++) bed[f] += audio.speech.data[audio.speech_pos++] * said;
            if (audio.speech_pos >= audio.speech.length) {
                free(audio.speech.data);
                audio.speech.data = NULL;
            }
        }
        for (int f = 0; f < n; f++) {
            left[f] = wind[f] + bed[f];
            right[f] = wind[f] * 0.85f + bed[f];
        }
        /* The sounds playing, each over the block until it ends. */
        for (int i = 0; i < VOICES; i++) {
            Voice* v = &audio.voices[i];
            if (!v->sound) continue;
            const int16_t* data = v->sound->data;
            int pos = v->pos, length = v->sound->length;
            float kv = audio.kind_volume[v->kind], frac = v->frac, pitch = v->pitch, l = v->left * one * kv, r = v->right * one * kv;
            for (int f = 0; f < n && pos < length; f++) {
                float s = data[pos];
                left[f] += s * l;
                right[f] += s * r;
                frac += pitch;
                while (frac >= 1.0f) { frac -= 1.0f; pos++; }
            }
            v->pos = pos, v->frac = frac;
            if (pos >= length) v->sound = NULL;
        }
        /* Soft clip, then 16 bits, into the ring. */
        float gain = 32000.0f * audio.volume;
        for (int f = 0; f < n; f++) {
            float l = left[f] / (1.0f + fabsf(left[f])), r = right[f] / (1.0f + fabsf(right[f]));
            audio.samples[at * 2] = (int16_t)(l * gain);
            audio.samples[at * 2 + 1] = (int16_t)(r * gain);
            if (++at >= capacity) at = 0;
        }
        done += n;
    }
    pthread_mutex_unlock(&audio.lock);
}

/* Keeps about 60 ms of sound ahead of what the app has played: enough to
 * ride out the thread being late now and then on a busy phone. */
/* How far ahead of what the device has played the mixing keeps: 60 ms, and
 * 20 more each time the device found nothing to play (an underrun: the
 * thread did not run in time, a hot phone), up to 140. More ahead is a
 * sound starting a little later, so it grows only when it must. */
#ifdef __ANDROID__
#include <sys/resource.h> /* setpriority */
#endif
#define AUDIO_AHEAD_MS 60
#define AUDIO_AHEAD_MOST_MS 140
static int memory_reading(void); /* memory.c: the system's count being read now */

static void* audio_thread(void* unused) {
    (void)unused;
#ifdef __ANDROID__
    /* An audio thread's priority (Android's ANDROID_PRIORITY_AUDIO), or as
     * near it as the system lets an app have. */
    int nice_got = 0;
    for (int want = -16; want < 0 && !nice_got; want += 4)
        if (setpriority(PRIO_PROCESS, (id_t)gettid(), want) == 0) nice_got = want;
    printf("blocks: audio thread at priority %d\n", nice_got);
#endif
    int ahead_ms = AUDIO_AHEAD_MS;
    uint64_t ahead = (uint64_t)audio.rate * ahead_ms / 1000;
    uint32_t underruns = audio.ring->underruns;
    double started = now_ms(), last_mix = 0;
    uint64_t write = __atomic_load_n(&audio.ring->read_pos, __ATOMIC_ACQUIRE);
    while (audio.running) {
        uint32_t now_underruns = __atomic_load_n(&audio.ring->underruns, __ATOMIC_RELAXED);
        if (now_underruns != underruns) { /* the device found nothing: say when and what was going on, and keep more ahead */
            if (audio.mixed > 0) {
                if (ahead_ms < AUDIO_AHEAD_MOST_MS) ahead_ms += 20;
                ahead = (uint64_t)audio.rate * ahead_ms / 1000;
                /* One stall counts once for each read of the device that found nothing (every few ms). */
                printf("blocks: audio: %u underruns at %.1f s (the memory count %sbeing read, the last mix %.1f ms); %d ms ahead now\n",
                       now_underruns - underruns, (now_ms() - started) / 1000, memory_reading() ? "" : "not ", last_mix, ahead_ms);
            }
            underruns = now_underruns;
        }
        uint64_t read = __atomic_load_n(&audio.ring->read_pos, __ATOMIC_ACQUIRE);
        if (read > write) write = read; /* we fell behind: skip ahead */
        if (write - read < ahead) {
            int frames = (int)(ahead - (write - read));
            double mix_at = now_ms();
            mix(write, frames);
            last_mix = now_ms() - mix_at;
            audio.mix_ms += last_mix;
            write += (uint64_t)frames;
            audio.mixed += (uint64_t)frames;
            __atomic_store_n(&audio.ring->write_pos, write, __ATOMIC_RELEASE);
        }
        double now = now_ms();
        if (now > audio.next_chirp) {
            if (audio.next_chirp > 0)
                play_sound(SND_CHIRP, 0.12f + 0.1f * (audio_noise() + 1), audio_noise(), 0.9f + 0.2f * audio_noise());
            audio.next_chirp = now + 4000 + 6000 * (audio_noise() + 1);
        }
        sleep_ms(3);
    }
    return NULL;
}

/* ---- Sound files ----
 * WARDLIGHT_MEDIA names a folder (the app copies assets/audio
 * there) of Ogg Vorbis files, decoded once, mixed down to mono and resampled
 * to the ring's rate:
 *   sfx/<name>.ogg      the sounds of sound_names, or takes <name>_1.ogg...
 *   sfx/campfire.ogg, ambient/<name>.ogg  the loops of loop_files
 *   player/f/, player/m/  the protagonist, in the profile's voice
 *   voice/note<N>_voz.ogg  read aloud when note N is picked up in the world
 *   voice/<name>.ogg   a note read aloud, or a recorder's voice when its play is pressed
 * The list and what each is for: assets/README.md. Without the folder or a
 * file, the first sounds and the wind are made up, and the rest are silent. */
static const char* media_dir;

/* Where the file of sound [name] is (a mod's, or under media_dir), into
 * path. Returns 0 when there is none. */
static int sound_path(const char* name, char* path, size_t size) {
    if (mod_sound_path(name, path, size)) return 1;
    if (!media_dir) return 0;
    snprintf(path, size, "%s/%s", media_dir, name);
    return access(path, R_OK) == 0;
}

/* A sound the host of a joined game sent (its mods', mods_net.c), made the
 * ring's rate, into out. Returns 0 when it sent none of that name. */
static int load_sound_sent(const char* name, Sound* out) {
    const ModSound* m = mod_sound_find(name);
    if (!m) return 0;
    int length = (int)((int64_t)m->length * audio.rate / NET_MOD_SOUND_RATE);
    int16_t* data = malloc((size_t)(length > 0 ? length : 1) * sizeof *data);
    if (!data) return 0;
    for (int i = 0; i < length; i++) {
        double at = (double)i * NET_MOD_SOUND_RATE / audio.rate;
        int a = (int)at, b = a + 1 < m->length ? a + 1 : a;
        float f = (float)(at - a);
        data[i] = to_sample((m->data[a] + (m->data[b] - m->data[a]) * f) / 32768.0f);
    }
    out->length = length > 0 ? length : 1;
    __atomic_store_n(&out->data, data, __ATOMIC_RELEASE);
    printf("blocks: sound %s, %.1f s, the host's\n", name, (double)length / audio.rate);
    return 1;
}

static int load_sound(const char* name, Sound* out) {
    if (audio.rate <= 0) return 0;
    if (load_sound_sent(name, out)) return 1; /* a joined game: the host's mods' first */
    char path[2200];
    if (!sound_path(name, path, sizeof path)) return 0;
    int channels = 0, rate = 0;
    short* pcm = NULL;
    int frames = stb_vorbis_decode_filename(path, &channels, &rate, &pcm);
    if (frames <= 0 || channels <= 0 || rate <= 0) {
        printf("blocks: sound %s could not be read\n", name);
        free(pcm);
        return 0;
    }
    int length = (int)((int64_t)frames * audio.rate / rate);
    int16_t* data = malloc((size_t)(length > 0 ? length : 1) * sizeof *data);
    if (!data) {
        free(pcm);
        return 0;
    }
    for (int i = 0; i < length; i++) {
        double at = (double)i * rate / audio.rate;
        int a = (int)at, b = a + 1 < frames ? a + 1 : a;
        float f = (float)(at - a), va = 0, vb = 0;
        for (int c = 0; c < channels; c++) {
            va += pcm[a * channels + c];
            vb += pcm[b * channels + c];
        }
        data[i] = to_sample((va + (vb - va) * f) / (channels * 32768.0f));
    }
    free(pcm);
    out->length = length > 0 ? length : 1;
    __atomic_store_n(&out->data, data, __ATOMIC_RELEASE); /* last: the game may be looking at it */
    printf("blocks: sound %s, %.1f s\n", name, (double)length / audio.rate);
    return 1;
}

/* Voices reading a note: a paper read by whoever wrote it
 * (voice/note<N>_voz.ogg; the words are Portuguese, so only when the game
 * is); an Altamar recorder waits for its play to be pressed (play_voice,
 * voice/note<N>_recorder.ogg); and the reunion's lines.
 * Decoded on a thread of their own, so the game does not stop for them;
 * a new note or closing it (stop_speech) ends the queue. */
static int lang_pt; /* screens.c's (the same object in the one unit): the game in Portuguese */
static volatile int speech_generation; /* a new reading or a stop cancels the old one */

static void* speech_thread(void* arg) {
    int note = (int)(intptr_t)arg & 0xff, generation = (int)(intptr_t)arg >> 8;
    const char* names[5] = {NULL};
    char paper[32];
    if (note == SPEECH_REUNION) {
        names[0] = "reunion_caio_mae_1";
        names[1] = "reunion_caio_mae_2";
        names[2] = "reunion_caio_mae_3";
    } else if (is_recorder_note(note)) {
        return NULL; /* a recorder plays when its play is pressed (play_voice) */
    } else {
        if (!lang_pt) return NULL;
        snprintf(paper, sizeof paper, "note%d_voz", note);
        names[0] = paper;
    }
    for (int i = 0; i < 5 && names[i] && generation == speech_generation; i++) {
        char name[64];
        snprintf(name, sizeof name, "voice/%s.ogg", names[i]);
        Sound s = {0};
        if (!load_sound(name, &s)) continue;
        /* Wait for the one before to end, with a short pause between. */
        for (;;) {
            pthread_mutex_lock(&audio.lock);
            int busy = audio.speech.data != NULL;
            pthread_mutex_unlock(&audio.lock);
            if (!busy || generation != speech_generation) break;
            sleep_ms(50);
        }
        if (generation != speech_generation) {
            free(s.data);
            break;
        }
        if (i > 0) sleep_ms(400);
        pthread_mutex_lock(&audio.lock);
        free(audio.speech.data);
        audio.speech = s;
        audio.speech_pos = 0;
        audio.speech_token = 0;
        pthread_mutex_unlock(&audio.lock);
    }
    return NULL;
}

static void read_note_aloud(int note) {
    if (net_heard_elsewhere(EVENT_NOTE, note, 0, 0, 0, 0)) return;
    if (!audio.ring) return;
    int generation = ++speech_generation;
    pthread_t t;
    if (pthread_create(&t, NULL, speech_thread, (void*)(intptr_t)((generation << 8) | (note & 0xff))) == 0)
        pthread_detach(t);
}

static void stop_speech(void) {
    if (!audio.ring) return;
    speech_generation++;
    pthread_mutex_lock(&audio.lock);
    free(audio.speech.data);
    audio.speech.data = NULL;
    pthread_mutex_unlock(&audio.lock);
}

/* ---- Voice messages ------------------------------------------------------
 * An Altamar recorder plays when its play is pressed: the app or the game's
 * own screen names it (voice/<name>.ogg) and counts the press; the voice
 * takes the speech channel, and the frame reports how far it has gone
 * (voice_state) so the recorder's line can move. */
static int voice_name_ok(const char* name) {
    if (!name[0]) return 0;
    for (const char* c = name; *c; c++)
        if (!((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '_') || c - name >= 31) return 0;
    return 1;
}

/* Whether a voice message has its file, so its bubble can show a play. */
static int voice_exists(const char* name) {
    if (!voice_name_ok(name) || !media_dir) return 0;
    char path[2200];
    snprintf(path, sizeof path, "%s/voice/%s.ogg", media_dir, name);
    return access(path, R_OK) == 0;
}

/* How long a voice message lasts, in seconds (0 without its file); read
 * from the file's header once and kept. */
static float voice_seconds(const char* name) {
    static char names[16][32];
    static float seconds[16];
    static int kept;
    for (int i = 0; i < kept; i++)
        if (!strcmp(names[i], name)) return seconds[i];
    if (!voice_exists(name)) return 0;
    char path[2200];
    snprintf(path, sizeof path, "%s/voice/%s.ogg", media_dir, name);
    int error = 0;
    stb_vorbis* v = stb_vorbis_open_filename(path, &error, NULL);
    float length = v ? stb_vorbis_stream_length_in_seconds(v) : 0;
    if (v) stb_vorbis_close(v);
    int slot = kept < 16 ? kept++ : 15;
    snprintf(names[slot], sizeof names[slot], "%s", name);
    seconds[slot] = length;
    return length;
}

typedef struct {
    char name[32];
    int token, generation;
} VoiceAsk;

static void* voice_thread(void* arg) {
    VoiceAsk ask = *(VoiceAsk*)arg;
    free(arg);
    char path[64];
    snprintf(path, sizeof path, "voice/%s.ogg", ask.name);
    Sound s = {0};
    if (!load_sound(path, &s)) return NULL;
    pthread_mutex_lock(&audio.lock);
    if (ask.generation == speech_generation) {
        free(audio.speech.data);
        audio.speech = s;
        audio.speech_pos = 0;
        audio.speech_token = ask.token;
        s.data = NULL;
    }
    pthread_mutex_unlock(&audio.lock);
    free(s.data);
    return NULL;
}

/* Plays one voice message, cutting off whatever voice was speaking. */
static void play_voice(const char* name, int token) {
    if (!audio.ring || !voice_name_ok(name)) return;
    stop_speech();
    VoiceAsk* ask = malloc(sizeof *ask);
    if (!ask) return;
    snprintf(ask->name, sizeof ask->name, "%s", name);
    ask->token = token;
    ask->generation = speech_generation;
    pthread_t t;
    if (pthread_create(&t, NULL, voice_thread, ask) == 0) pthread_detach(t);
    else free(ask);
}

/* The press of play now speaking (0: none) and how far along it is. */
static int voice_state(int* pos_ms, int* length_ms) {
    *pos_ms = *length_ms = 0;
    if (!audio.ring || audio.rate <= 0) return 0;
    pthread_mutex_lock(&audio.lock);
    int token = audio.speech.data ? audio.speech_token : 0;
    if (token) {
        *pos_ms = (int)((int64_t)audio.speech_pos * 1000 / audio.rate);
        *length_ms = (int)((int64_t)audio.speech.length * 1000 / audio.rate);
    }
    pthread_mutex_unlock(&audio.lock);
    return token;
}

/* Opens a long loop's file to play from it (stream_next), into s. Returns
 * 0, leaving s empty, when the file is short (it is decoded whole) or
 * cannot be read. */
static int stream_open_longer(const char* name, Stream* s, float least);

static int stream_open(const char* name, Stream* s) { return stream_open_longer(name, s, STREAM_SECONDS); }

/* stream_open for a file longer than [least] seconds (streams_check: any). */
static int stream_open_longer(const char* name, Stream* s, float least) {
    char path[2200];
    int error = 0;
    memset(s, 0, sizeof *s);
    if (audio.rate <= 0 || mod_sound_find(name) || !sound_path(name, path, sizeof path)) return 0; /* the host's: decoded whole */
    stb_vorbis* v = stb_vorbis_open_filename(path, &error, NULL);
    if (!v) return 0;
    stb_vorbis_info info = stb_vorbis_get_info(v);
    float seconds = stb_vorbis_stream_length_in_seconds(v);
    if (seconds <= least || info.channels < 1 || info.channels > 8 || info.sample_rate <= 0) {
        stb_vorbis_close(v);
        return 0;
    }
    s->v = v;
    s->rate = (int)info.sample_rate;
    s->channels = info.channels;
    s->bytes = sizeof *s + info.setup_memory_required + info.temp_memory_required + 64 * 1024; /* and the file's buffers */
    printf("blocks: sound %s, %.1f s, played from its file\n", name, seconds);
    return 1;
}

/* For the tests (WARDLIGHT_TEST_STREAMS): each loop that plays from its
 * file, played again from the start beside the same file decoded whole as
 * a short loop is, must give the same samples (within the rounding of the
 * mix down to mono) all the way round, and go on smoothly into its start
 * again. Says how many did. */
static void streams_check(void) {
    int streamed = 0, same = 0;
    for (int i = 0; i < LOOPS; i++) { /* every loop's file, played from it whatever its length */
        char name[96];
        pthread_mutex_lock(&audio.lock);
        snprintf(name, sizeof name, "%s", audio.loops[i].file);
        pthread_mutex_unlock(&audio.lock);
        if (!name[0]) continue;
        streamed++;
        Stream* st = malloc(sizeof *st);
        Sound whole = {0};
        int ok = st && stream_open_longer(name, st, 0) && load_sound(name, &whole);
        int worst = 0, jump = 0;
        for (int k = 0; ok && k < whole.length - 1; k++) {
            int d = abs(stream_next(st) - whole.data[k]);
            if (d > worst) worst = d;
        }
        int last = ok ? whole.data[whole.length - 1] : 0;
        for (int k = 0; ok && k < 64; k++) { /* across its end and into its start */
            int now = stream_next(st);
            if (abs(now - last) > jump) jump = abs(now - last);
            last = now;
        }
        if (ok && worst <= 2 && jump < SAMPLE_ONE / 2) same++;
        else printf("blocks: %s played from its file differs from it by up to %d (a jump of %d at its end)\n", name, worst, jump);
        if (st && st->v) stb_vorbis_close(st->v);
        free(st);
        free(whole.data);
    }
    printf("blocks: %d of %d loops played from their files sound as they do decoded whole\n", same, streamed);
}

/* Puts a loop's file in place of what it plays (made up, or nothing): a
 * long one played from the file as it goes, a short one decoded whole. */
static void set_loop_sound(int loop, const char* name) {
    Sound s = {0};
    Stream fresh;
    int streamed = stream_open(name, &fresh);
    if (!streamed && !load_sound(name, &s)) return;
    pthread_mutex_lock(&audio.lock);
    int16_t* old = audio.loops[loop].sound.data;
    stb_vorbis* old_stream = audio.loops[loop].stream.v;
    audio.loops[loop].sound = s;
    if (streamed) audio.loops[loop].stream = fresh;
    else audio.loops[loop].stream.v = NULL;
    audio.loops[loop].pos = 0;
    audio.loops[loop].quiet = 0;
    snprintf(audio.loops[loop].file, sizeof audio.loops[loop].file, "%s", name);
    pthread_mutex_unlock(&audio.lock);
    free(old);
    if (old_stream) stb_vorbis_close(old_stream);
}

/* A loop's file named, not read yet (sounds_trim reads it when it is to be
 * heard); one long enough to play from the file is opened now. */
static void loop_name(int loop, const char* name) {
    char path[2200];
    if (!sound_path(name, path, sizeof path)) return; /* no file: made up, or silent, as before */
    Stream fresh;
    if (stream_open(name, &fresh)) { /* long: played from the file as it goes */
        pthread_mutex_lock(&audio.lock);
        audio.loops[loop].stream = fresh;
        snprintf(audio.loops[loop].file, sizeof audio.loops[loop].file, "%s", name);
        pthread_mutex_unlock(&audio.lock);
        return;
    }
    pthread_mutex_lock(&audio.lock);
    snprintf(audio.loops[loop].file, sizeof audio.loops[loop].file, "%s", name);
    pthread_mutex_unlock(&audio.lock);
}

/* ---- Under a memory ceiling (memory.c) ---------------------------------- */

/* The bytes the decoded sounds take. */
static size_t sounds_bytes(void) {
    size_t n = 0;
    pthread_mutex_lock(&audio.lock);
    for (int i = 0; i < SOUNDS; i++)
        for (int k = 0; k < audio.takes[i]; k++) n += (size_t)audio.sounds[i][k].length * sizeof(int16_t);
    for (int i = 0; i < LOOPS; i++) {
        if (audio.loops[i].sound.data) n += (size_t)audio.loops[i].sound.length * sizeof(int16_t);
        if (audio.loops[i].stream.v) n += audio.loops[i].stream.bytes;
    }
    for (int i = 0; i < PLAYER_SOUNDS; i++)
        for (int k = 0; k < player_takes[i]; k++) n += (size_t)player_sounds[i][k].length * sizeof(int16_t);
    for (int i = 0; i < HINTS; i++)
        if (hint_sounds[i].data) n += (size_t)hint_sounds[i].length * sizeof(int16_t);
    if (audio.speech.data) n += (size_t)audio.speech.length * sizeof(int16_t);
    pthread_mutex_unlock(&audio.lock);
    return n;
}

static void* loop_read_thread(void* arg) {
    int loop = (int)(intptr_t)arg;
    char name[96];
    snprintf(name, sizeof name, "%s", audio.loops[loop].file);
    set_loop_sound(loop, name);
    __atomic_store_n(&audio.loops[loop].reading, 0, __ATOMIC_RELEASE);
    return NULL;
}

/* Called about once a second, [dt] seconds apart: a loop with a file that
 * has been silent for [quiet] seconds or more lets go of its samples (none
 * with quiet 0), and one that let go of them and is to be heard again has
 * its file read again, on a thread of its own (it fades in, as always).
 * Returns the bytes let go of. */
static size_t sounds_trim(float quiet, float dt) {
    size_t freed = 0;
    if (!audio.ring) return 0;
    for (int i = 0; i < LOOPS; i++) {
        Loop* lo = &audio.loops[i];
        if (!lo->file[0] || lo->stream.v) continue; /* one played from its file holds little: it is kept */
        int16_t* gone = NULL;
        int wake = 0;
        pthread_mutex_lock(&audio.lock);
        int silent = lo->gain < 0.001f && lo->target < 0.001f;
        lo->quiet = silent ? lo->quiet + dt : 0;
        if (lo->sound.data && silent && quiet > 0 && lo->quiet >= quiet && !lo->reading) {
            gone = lo->sound.data;
            freed += (size_t)lo->sound.length * sizeof(int16_t);
            lo->sound.data = NULL;
            lo->gain = 0;
        } else if (!lo->sound.data && !silent && !lo->reading) {
            lo->reading = wake = 1;
        }
        pthread_mutex_unlock(&audio.lock);
        free(gone);
        pthread_t t;
        if (wake) {
            if (pthread_create(&t, NULL, loop_read_thread, (void*)(intptr_t)i) == 0) pthread_detach(t);
            else lo->reading = 0;
        }
    }
    return freed;
}

/* The sound files, read on a thread of their own after the sound has
 * started (made-up sounds play meanwhile), so the game does not wait for
 * them: a second or so on a slow phone. Each goes in as it is read. */
static pthread_t loader_thread;
static int loader_started;

static void* load_media(void* unused) {
    (void)unused;
    for (int i = 0; i < SOUNDS && audio.running; i++) {
        Sound takes[TAKES] = {{0}};
        int n = 0;
        char name[64];
        snprintf(name, sizeof name, "sfx/%s.ogg", sound_names[i]);
        if (load_sound(name, &takes[0])) {
            n = 1;
        } else {
            for (int k = 0; k < TAKES; k++) {
                snprintf(name, sizeof name, "sfx/%s_%d.ogg", sound_names[i], k + 1);
                if (load_sound(name, &takes[n])) n++;
            }
        }
        if (!n) continue;
        /* A made-up one may be playing: those voices stop, then it is freed. */
        pthread_mutex_lock(&audio.lock);
        int16_t* old = audio.takes[i] ? audio.sounds[i][0].data : NULL;
        for (int v = 0; v < VOICES; v++)
            if (audio.voices[v].sound >= audio.sounds[i] && audio.voices[v].sound < audio.sounds[i] + TAKES)
                audio.voices[v].sound = NULL;
        memcpy(audio.sounds[i], takes, sizeof takes);
        audio.takes[i] = n;
        pthread_mutex_unlock(&audio.lock);
        free(old);
    }
    /* The loops: only named here; each is read when it is first to be heard
     * (sounds_trim), and a long one played from its file at once. */
    for (int i = 0; i < LOOPS && audio.running; i++)
        if (loop_files[i]) loop_name(i, loop_files[i]);
    if (audio.running) load_player_voice();
    if (audio.running && getenv("WARDLIGHT_TEST_STREAMS")) streams_check();
    return NULL;
}

/* Starts the sound on a ring that is ready to be read. */
static void start_audio_ring(AudioRing* ring) {
    audio.rate = (int)ring->rate;
    static const float lengths[MADE_SOUNDS] = {0.12f, 0.12f, 0.45f, 0.16f, 0.25f, 0.6f, 0.33f};
    media_dir = getenv("WARDLIGHT_MEDIA");
    for (int i = 0; i < MADE_SOUNDS; i++) {
        audio.sounds[i][0] = make_sound(lengths[i], i);
        audio.takes[i] = 1;
    }
    audio.loops[LOOP_CAMPFIRE].sound = make_sound(4.0f, MADE_SOUNDS);
    audio.loops[LOOP_WIND].target = 0.5f;
    audio.samples = (int16_t*)((char*)ring + 64);
    audio.ring = ring;
    audio.running = 1;
    if (pthread_create(&audio.thread, NULL, audio_thread, NULL) != 0) {
        audio.ring = NULL;
        return;
    }
    loader_started = pthread_create(&loader_thread, NULL, load_media, NULL) == 0;
    printf("blocks: audio %d Hz, %u frames of ring\n", audio.rate, ring->capacity);
}

static void start_audio(void) {
    AudioRing* ring = blocks_platform && blocks_platform->audio_ring ? blocks_platform->audio_ring() : NULL;
    if (ring) start_audio_ring(ring);
}

/* Reads the sound files again (load_media), on its thread: a joined game
 * whose host's mods' sounds have all come, or gone. */
static void audio_media_again(void) {
    if (!audio.ring || !audio.running) return;
    if (loader_started) pthread_join(loader_thread, NULL);
    loader_started = pthread_create(&loader_thread, NULL, load_media, NULL) == 0;
}

static void stop_audio(void) {
    if (!audio.ring) return;
    audio.running = 0;
    if (loader_started) pthread_join(loader_thread, NULL);
    pthread_join(audio.thread, NULL);
    __atomic_store_n(&audio.ring->finished, 1, __ATOMIC_RELEASE);
    printf("blocks: audio mixed %.1f s, up to %d sounds at once, %u underruns\n",
           (double)audio.mixed / audio.rate, audio.peak_voices, audio.ring->underruns);
    printf("blocks: audio: %ld sounds started, %ld of them too faint to hear, %ld took a voice still playing; "
           "mixing took %.2f ms a second of sound (decoding %.2f)\n",
           audio.started, audio.faint, audio.stolen, audio.mixed ? audio.mix_ms / ((double)audio.mixed / audio.rate) : 0, audio.mixed ? decode_ms / ((double)audio.mixed / audio.rate) : 0);
}

static int hum_plays(void) { return audio.loops[LOOP_HUM].file[0] != 0; } /* even while its samples are let go of */

/* How loud each loop should be now (the mixer eases to it), from where the
 * player is and what is around; called a few times a second ([dt] apart). A
 * small scan finds water and leaves nearby. */
static void set_loops(const Player* p, int is_night, int sheltered, int stations, float dt) {
    if (!audio.ring) return;
    int px = (int)floorf(p->x), py = (int)floorf(p->y), pz = (int)floorf(p->z);
    int water = 0, leaves = 0;
    for (int dx = -8; dx <= 8; dx += 2)
        for (int dz = -8; dz <= 8; dz += 2)
            for (int dy = -3; dy <= 6; dy += 3) {
                int b = block_at(px + dx, py + dy, pz + dz);
                water += b == WATER;
                leaves += b == LEAVES;
            }
    float mist = sheltered ? 0 : mist_at(p->x, p->z), sun = sky_at(day_time).sun_dir[1];
    float inside = sheltered ? 0.35f : 1.0f, world = !in_world ? 0 : inside * (1 - mist);
    /* Birds at dawn: from just before sunrise until the sun is up a while. */
    float dawn = day_time > 0.2f && day_time < 0.45f ? smooth01(-0.15f, 0.0f, sun) * (1 - smooth01(0.3f, 0.55f, sun)) : 0;
    /* The silence before: the night's small sounds stop when a pack is near
     * (all of them while it prowls or stalks), before anything is seen. */
    float hush = 0;
    for (int i = 0; i < MAX_NIGHT && !away; i++) {
        const Creature* c = &night[i];
        if (!c->alive || c->kind != KIND_NIGHT) continue;
        float cx = c->x - p->x, cz = c->z - p->z, d2 = cx * cx + cz * cz;
        int prowls = c->hunting == HUNT_BAIT || c->hunting == HUNT_HIDE || (c->hunting == HUNT_YES && c->warn > 0);
        if (d2 < 40 * 40 && prowls) hush = 1;
        else if (d2 < 30 * 30 && hush < 0.6f) hush = 0.6f;
    }
    audio.loops[LOOP_WIND].target = away ? 0.15f : in_lab ? 0.06f : in_ante ? 0.0f : 0.5f * inside;
    audio.loops[LOOP_INSECTS].target = is_night ? 0.35f * world * (1 - hush) : 0;
    audio.loops[LOOP_DAWN].target = 0.4f * dawn * world * (1 - hush);
    audio.loops[LOOP_WATER].target = fminf(1, water / 6.0f) * 0.45f * world;
    audio.loops[LOOP_LEAVES].target = fminf(1, leaves / 10.0f) * (is_night ? 0.15f : 0.3f) * world * (1 - hush);
    audio.loops[LOOP_MIST].target = away ? 0.25f : 0.55f * mist;
    audio.loops[LOOP_OTHER_SIDE].target = away ? 0.5f * inside : 0;
    /* The way back hums: louder the nearer it is. In the world the Light's
     * rift hums too, low, heard only near its station. */
    float hx = exit_x - p->x, hz = exit_z - p->z;
    int lx, lg, lz;
    float ld = haven_in_place(&lx, &lg, &lz) && !away ? sqrtf((lx + 0.5f - p->x) * (lx + 0.5f - p->x) + (lz + 0.5f - p->z) * (lz + 0.5f - p->z)) : 1e9f;
    audio.loops[LOOP_HUM].target = away ? 0.15f + 0.6f * fmaxf(0, 1 - sqrtf(hx * hx + hz * hz) / 40) : 0.4f * fmaxf(0, 1 - ld / 18);
    audio.loops[LOOP_KILN].target = stations & SURVIVAL_NEAR_KILN ? 0.3f : 0;
    audio.loops[LOOP_SANCTUARY].target = !in_world ? 0 : 0.22f * sanctuary_at(p->x, p->z); /* a soft bed, never in front */
    audio.loops[LOOP_LOW_HEALTH].target = me->health <= 3 ? 0.7f : 0;
    /* Survivors talking low around their fire at night, near it. */
    float voices = 0;
    for (int k = 0; k < BEACONS && is_night && in_world; k++) {
        if (fire_y[k] < 0 || arrived(k) < 2) continue;
        float fx = fire_x[k] + 0.5f - p->x, fz = fire_z[k] + 0.5f - p->z, d = sqrtf(fx * fx + fz * fz);
        voices = fmaxf(voices, d < 22 ? 0.28f * (1 - d / 22) : 0);
    }
    if (away && hide_here) { /* on the other side, people talking low under the ground: Caio's hideout */
        float hx = hide_x - p->x, hz = hide_z - p->z, d = sqrtf(hx * hx + hz * hz);
        voices = d < 30 ? 0.3f * (1 - d / 30) : 0;
    }
    audio.loops[LOOP_SURVIVORS].target = voices; /* it came out robotic: kept low (assets/SOURCES.md) */
    /* Out of breath: running in the dark with one of them after the player. */
    static float last_x, last_z;
    float moved = sqrtf((p->x - last_x) * (p->x - last_x) + (p->z - last_z) * (p->z - last_z)) / dt;
    last_x = p->x;
    last_z = p->z;
    int hunted = 0;
    for (int i = 0; i < MAX_NIGHT; i++) hunted |= night[i].alive && night[i].hunting;
    audio.loops[LOOP_RUN_BREATH].target = hunted && !sheltered && me->grab_by < 0 && moved > 2.5f && moved < 20 ? 0.6f : 0;
}
