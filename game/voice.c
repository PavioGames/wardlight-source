/* Voice: talking to the survivors aloud.
 *
 * Phase 1, the common tongue: the app hears the player (the phone's own
 * recognizer, on the device only), turns what was said into one of a few
 * intentions (VoiceTalk.kt) and writes its number in SharedIo (voice_*,
 * bytes 1141 to 1145). Only that number reaches the rules, and, played
 * together, the host: never the voice. Here the survivor spoken to answers
 * it with a line (a TALK_* kind; the words are the app's, as for any line),
 * and an intention may do what the speech panel's buttons do (accepting
 * the trade or the request just offered).
 *
 * Phase 2, the ear: playing alone, the app also hands the game what it
 * recorded (platform take_heard, 16 kHz). The game breaks it into pieces
 * at the silences and describes each 10 ms of it by the classic analysis
 * of the voice (LPC: the shape of the mouth as twelve cepstral numbers,
 * the loudness and the pitch). The sound itself is let go of at once:
 * only what a survivor learns of it stays. A word heard with an intention
 * the phone understood, or with a thing in the player's hand, becomes one
 * of that survivor's moulds (VoiceMould), kept in the save (version 33);
 * what they hear later is set against their moulds (dynamic time warping,
 * since nobody says a word twice at the same pace), and a close one is
 * understood even when the phone understood nothing.
 *
 * The phases to come (moulds that change a little each time, a survivor's
 * own voice) add to this part. */



/* ---- The ear: what was heard, described ---------------------------------- */

#define VOICE_RATE 16000    /* what the ear takes (another rate is made this one) */
#define VOICE_HEARD_MOST (VOICE_RATE * 6) /* six seconds; the rest is not heard */
#define VOICE_WINDOW 400    /* 25 ms looked at... */
#define VOICE_HOP 160       /* ...every 10 ms */
#define VOICE_ORDER 12      /* the analysis' order */
#define VOICE_FRAMES_MOST (VOICE_HEARD_MOST / VOICE_HOP)
#define VOICE_PIECES_MOST 16
#define VOICE_GAP 15        /* frames of quiet (150 ms) that split two pieces */
#define VOICE_PIECE_LEAST 8 /* frames (80 ms): anything shorter is a noise */
#define VOICE_QUIET_DB 30.0f /* below the loudest by this, quiet */
#define VOICE_FLOOR_DB -55.0f /* and never louder than this is (dB below full scale) */

/* Each 10 ms of what was heard. */
typedef struct {
    float cep[VOICE_CEPS];
    float db;    /* loudness, dB below full scale */
    float pitch; /* Hz; 0 where it is not voiced */
} VoiceFrame;

/* A stretch of sound between silences: frames [from, to). */
typedef struct {
    int from, to;
} VoicePiece;

/* The order-p prediction of a window from its autocorrelation r[0..p]
 * (Levinson-Durbin), as A(z) = 1 + a[1] z^-1 + ... + a[p] z^-p. Returns 0
 * for a window with nothing in it. */
static int voice_lpc(const double* r, int p, double* a) {
    double e = r[0], k, t[VOICE_ORDER + 1];
    for (int i = 0; i <= p; i++) a[i] = 0;
    a[0] = 1;
    if (e <= 1e-12) return 0;
    for (int i = 1; i <= p; i++) {
        double acc = r[i];
        for (int j = 1; j < i; j++) acc += a[j] * r[i - j];
        k = -acc / e;
        for (int j = 0; j <= i; j++) t[j] = a[j];
        for (int j = 1; j < i; j++) a[j] = t[j] + k * t[i - j];
        a[i] = k;
        e *= 1 - k * k;
        if (e <= 1e-12) break;
    }
    return 1;
}

/* What [pcm] (n samples at [rate]) sounds like, frame by frame, in [out]
 * (VOICE_FRAMES_MOST at most). Returns how many frames. Touches no state
 * of the game: it may run anywhere. */
/* What was heard, made 16 kHz floats in [x] (VOICE_HEARD_MOST at most).
 * Returns how many samples, 0 for nothing. */
static int voice_resample(const int16_t* pcm, int n, int rate, float* x) {
    if (!pcm || n <= 0 || rate < 4000 || rate > 96000) return 0;
    int m = (int)((int64_t)n * VOICE_RATE / rate);
    if (m > VOICE_HEARD_MOST) m = VOICE_HEARD_MOST;
    for (int i = 0; i < m; i++) { /* to 16 kHz, in steps between samples */
        double at = (double)i * rate / VOICE_RATE;
        int j = (int)at;
        double f = at - j;
        double a = pcm[j < n ? j : n - 1], b = pcm[j + 1 < n ? j + 1 : n - 1];
        x[i] = (float)((a + (b - a) * f) / 32768.0);
    }
    return m;
}

/* The window of [x] (16 kHz) that starts at sample [at], described in [fr];
 * without [shape], only its loudness and pitch (the tune of a say between
 * players needs no more, and the shape of the mouth is the costly part). */
static void voice_frame(const float* x, int at, VoiceFrame* fr, int shape) {
    static float win[VOICE_WINDOW];
    static int win_made;
    if (!win_made) {
        for (int i = 0; i < VOICE_WINDOW; i++) win[i] = (float)(0.54 - 0.46 * cos(2 * M_PI * i / (VOICE_WINDOW - 1)));
        win_made = 1;
    }
    double w[VOICE_WINDOW], r[VOICE_ORDER + 1], a[VOICE_ORDER + 1], power = 0;
    for (int i = 0; i < VOICE_WINDOW; i++) { /* the high sounds lifted, as the voice dulls them */
        double prev = at + i > 0 ? x[at + i - 1] : 0;
        w[i] = (x[at + i] - 0.97 * prev) * win[i];
        power += (double)x[at + i] * x[at + i];
    }
    fr->db = (float)(10 * log10(power / VOICE_WINDOW + 1e-10));
    memset(fr->cep, 0, sizeof fr->cep);
    for (int k = 0; shape && k <= VOICE_ORDER; k++) {
        double acc = 0;
        for (int i = k; i < VOICE_WINDOW; i++) acc += w[i] * w[i - k];
        r[k] = acc;
    }
    if (shape) r[0] *= 1.0 + 1e-9; /* a little of every sound, so that the analysis holds */
    if (shape && voice_lpc(r, VOICE_ORDER, a)) { /* the prediction as a cepstrum: c[n] = -a[n] - sum (k/n) c[k] a[n-k] */
        double c[VOICE_CEPS + 1] = {0};
        for (int q = 1; q <= VOICE_CEPS; q++) {
            double acc = q <= VOICE_ORDER ? -a[q] : 0;
            for (int k = 1; k < q; k++)
                if (q - k <= VOICE_ORDER) acc -= (double)k / q * c[k] * a[q - k];
            c[q] = acc;
            fr->cep[q - 1] = (float)acc;
        }
    }
    /* The pitch: where the window, at half the rate, best repeats itself (80 to 400 Hz). */
    fr->pitch = 0;
    if (fr->db < VOICE_FLOOR_DB) return; /* too quiet to have a pitch */
    enum { H = VOICE_WINDOW / 2 };
    double h[H], sum[H + 1];
    sum[0] = 0;
    for (int i = 0; i < H; i++) {
        h[i] = 0.5 * (x[at + 2 * i] + x[at + 2 * i + 1]);
        sum[i + 1] = sum[i] + h[i] * h[i];
    }
    int best = 0;
    double best_r = 0.45; /* less alike than this: not voiced */
    for (int lag = VOICE_RATE / 2 / 400; lag <= VOICE_RATE / 2 / 80; lag++) {
        double acc = 0, e1 = sum[H - lag], e2 = sum[H] - sum[lag];
        for (int i = 0; i + lag < H; i++) acc += h[i] * h[i + lag];
        double rr = e1 > 0 && e2 > 0 ? acc / sqrt(e1 * e2) : 0;
        if (rr > best_r) best_r = rr, best = lag;
    }
    if (best) fr->pitch = (float)(VOICE_RATE / 2.0 / best);
}

/* How many windows of [m] samples there are (VOICE_FRAMES_MOST at most). */
static int voice_windows(int m) {
    int n = m >= VOICE_WINDOW ? (m - VOICE_WINDOW) / VOICE_HOP + 1 : 0;
    return n < VOICE_FRAMES_MOST ? n : VOICE_FRAMES_MOST;
}

/* [n] samples of [pcm] at [rate], described each 10 ms in [out]
 * (VOICE_FRAMES_MOST at most), all at once. Returns how many frames. */
__attribute__((unused)) static int voice_describe(const int16_t* pcm, int n, int rate, VoiceFrame* out) {
    static float x[VOICE_HEARD_MOST];
    int frames = voice_windows(voice_resample(pcm, n, rate, x));
    for (int f = 0; f < frames; f++) voice_frame(x, f * VOICE_HOP, &out[f], 1);
    return frames;
}

/* The pieces of sound in [frames], between the silences, in [out]
 * (VOICE_PIECES_MOST at most). Returns how many. */
static int voice_pieces(const VoiceFrame* frames, int n, VoicePiece* out) {
    float loudest = -200;
    for (int i = 0; i < n; i++)
        if (frames[i].db > loudest) loudest = frames[i].db;
    float quiet = loudest - VOICE_QUIET_DB > VOICE_FLOOR_DB ? loudest - VOICE_QUIET_DB : VOICE_FLOOR_DB;
    int count = 0, from = -1, last = -1;
    for (int i = 0; i <= n; i++) {
        int loud = i < n && frames[i].db > quiet;
        if (loud) {
            if (from < 0) from = i;
            last = i;
        }
        if (from >= 0 && (i == n || (!loud && i - last >= VOICE_GAP))) {
            if (last + 1 - from >= VOICE_PIECE_LEAST && count < VOICE_PIECES_MOST) out[count++] = (VoicePiece){from, last + 1};
            from = -1;
        }
    }
    return count;
}

/* ---- Words and moulds --------------------------------------------------- */


/* A word as heard: its frames, 20 ms each, with the speaker's own colour
 * taken out (the mean of the cepstrum), and their pitch. */
typedef struct {
    int frames;
    float cep[MOULD_FRAMES][VOICE_CEPS];
    float pitch; /* Hz, on average where voiced; 0: none */
} VoiceWord;


/* The player's own sayings: moulds of how the player says each intention,
 * whole, which the game hears before the phone's recognizer guesses
 * (owner VOICE_PLAYER; playing alone, the one player). */
#define VOICE_PLAYER 8000
#define VOICE_PHRASES_EACH 64

/* Who a survivor is for their words, across bodies: one of the society's
 * by their person, one of a beacon's group by their place in it. */
static int voice_owner(const Survivor* s) { return s->person ? 1024 + s->person - 1 : s->beacon * 8 + s->slot; }

/* The word made of frames [from, to) of [frames] (taken two by two, and
 * evenly fewer when too long). Returns 0 if it is too short to be one. */
static int voice_word(const VoiceFrame* frames, const VoicePiece* pieces, int count, VoiceWord* w) {
    static VoiceFrame joined[VOICE_FRAMES_MOST];
    int n = 0;
    for (int p = 0; p < count; p++) /* the silences between the pieces left out */
        for (int i = pieces[p].from; i < pieces[p].to && n < VOICE_FRAMES_MOST; i++) joined[n++] = frames[i];
    int pairs = n / 2;
    if (pairs < VOICE_WORD_LEAST) return 0;
    w->frames = pairs < MOULD_FRAMES ? pairs : MOULD_FRAMES;
    float pitch = 0, mean[VOICE_CEPS] = {0};
    int voiced = 0;
    for (int f = 0; f < w->frames; f++) {
        int at = (int)((int64_t)f * pairs / w->frames) * 2;
        for (int q = 0; q < VOICE_CEPS; q++) {
            w->cep[f][q] = 0.5f * (joined[at].cep[q] + joined[at + 1].cep[q]);
            mean[q] += w->cep[f][q] / w->frames;
        }
        for (int k = 0; k < 2; k++)
            if (joined[at + k].pitch > 0) pitch += joined[at + k].pitch, voiced++;
    }
    for (int f = 0; f < w->frames; f++)
        for (int q = 0; q < VOICE_CEPS; q++) w->cep[f][q] -= mean[q];
    w->pitch = voiced ? pitch / voiced : 0;
    return 1;
}

/* How far apart two words sound: dynamic time warping over their frames,
 * a frame on average; a huge number if one is more than twice as long. */
/* How far from the diagonal the time warp may stray, in percent of the
 * longer word (at least VOICE_BAND_LEAST frames): a word said at another
 * pace still lines up, and the far corners, which never hold the best path
 * between two sayings of one word, are not worked out.
 * 100 or more: no band. */
#ifndef VOICE_BAND
#define VOICE_BAND 25
#endif
#define VOICE_BAND_LEAST 4

/* How far [a] is from the mould [m]: the time warp within [band] (as
 * VOICE_BAND). */
static float voice_apart_within(const VoiceWord* a, const VoiceMould* m, int band) {
    int n = a->frames, k = m->frames;
    if (n < 1 || k < 1 || n > 2 * k || k > 2 * n) return 1e9f;
    static float cost[MOULD_FRAMES + 1][MOULD_FRAMES + 1];
    int longer = n > k ? n : k, w = longer * band / 100;
    if (w < VOICE_BAND_LEAST) w = VOICE_BAND_LEAST;
    if (band >= 100) w = longer;
    for (int i = 0; i <= n; i++)
        for (int j = 0; j <= k; j++) cost[i][j] = 1e9f;
    cost[0][0] = 0;
    for (int i = 1; i <= n; i++) {
        int mid = (int)((int64_t)i * k / n), from = mid - w, to = mid + w; /* the diagonal through (0, 0) and (n, k) */
        if (from < 1) from = 1;
        if (to > k) to = k;
        for (int j = from; j <= to; j++) {
            float d = 0;
            for (int q = 0; q < VOICE_CEPS; q++) {
                float e = a->cep[i - 1][q] - m->cep[j - 1][q] / MOULD_SCALE;
                d += e * e;
            }
            d = sqrtf(d);
            float best = cost[i - 1][j - 1] + 2 * d; /* the diagonal counts twice: every path is n + k long */
            if (cost[i - 1][j] + d < best) best = cost[i - 1][j] + d;
            if (cost[i][j - 1] + d < best) best = cost[i][j - 1] + d;
            cost[i][j] = best;
        }
    }
    return cost[n][k] / (n + k);
}

static float voice_apart(const VoiceWord* a, const VoiceMould* m) { return voice_apart_within(a, m, VOICE_BAND); }

/* The owner's mould of [kind] closest to [w] (or -1), and how far. */
static int voice_closest(int owner, int kind, int meaning, const VoiceWord* w, float* apart) {
    int best = -1;
    *apart = 1e9f;
    for (int i = 0; i < VOICE_MOULDS_MOST; i++) {
        const VoiceMould* m = &moulds[i];
        if (m->owner != owner + 1 || m->kind != kind || (meaning >= 0 && m->meaning != meaning)) continue;
        float d = voice_apart(w, m);
        if (d < *apart) *apart = d, best = i;
    }
    return best;
}

/* The owner hears [w] meaning [meaning] (of [kind]): a form they know of it
 * is heard once more; a new one becomes a mould, in the place of the one
 * they heard least when they know too many. Returns the mould, or -1. */
static int voice_learn(int owner, int kind, int meaning, const VoiceWord* w) {
    float d;
    int near = voice_closest(owner, kind, meaning, w, &d);
    if (near >= 0 && d < VOICE_KNOWN) {
        if (moulds[near].heard < 255) moulds[near].heard++;
        return near;
    }
    int forms = 0, theirs = 0, slot = -1, least = -1;
    for (int i = 0; i < VOICE_MOULDS_MOST; i++) {
        const VoiceMould* m = &moulds[i];
        if (!m->owner) {
            if (slot < 0) slot = i;
            continue;
        }
        if (m->owner != owner + 1) continue;
        theirs++;
        forms += m->kind == kind && m->meaning == meaning;
        if (least < 0 || m->heard < moulds[least].heard) least = i;
    }
    if (forms >= VOICE_FORMS_EACH) return near; /* two forms of it already: the nearer is heard */
    if (theirs >= (owner == VOICE_PLAYER ? VOICE_PHRASES_EACH : VOICE_WORDS_EACH) || slot < 0) slot = least;
    if (slot < 0) return -1; /* the world's moulds are all others' */
    VoiceMould* m = &moulds[slot];
    memset(m, 0, sizeof *m);
    m->owner = (uint16_t)(owner + 1);
    m->kind = (uint8_t)kind;
    m->meaning = (uint8_t)meaning;
    m->frames = (uint8_t)w->frames;
    m->heard = 1;
    m->pitch = (uint8_t)(w->pitch / 2 < 255 ? w->pitch / 2 : 255);
    for (int f = 0; f < w->frames; f++)
        for (int q = 0; q < VOICE_CEPS; q++) {
            float v = roundf(w->cep[f][q] * MOULD_SCALE);
            m->cep[f][q] = (int8_t)(v > 127 ? 127 : v < -127 ? -127 : v);
        }
    world_changed = 1;
    return slot;
}

/* The things survivor i knows the word for by ear, as palette index + 1
 * each, in [out] (at most [most]), for the app's recognizer, which listens
 * for those words too (VoiceGrammar). Returns how many. */
static int voice_known_view(int i, uint8_t* out, int most) {
    if (i < 0 || i >= survivor_count || !at_home) return 0;
    int owner = voice_owner(&survivors[i]), n = 0;
    for (int k = 0; k < VOICE_MOULDS_MOST && n < most; k++) {
        const VoiceMould* m = &moulds[k];
        if (m->owner != owner + 1 || m->kind != MEANS_THING) continue;
        int p = palette_index(m->meaning);
        if (p < 0) continue;
        int seen = 0;
        for (int j = 0; j < n; j++) seen |= out[j] == p + 1;
        if (!seen) out[n++] = (uint8_t)(p + 1);
    }
    return n;
}

/* What the ear has heard and the rules have not answered yet: the frames
 * and their pieces, for the say counted [tag] (SharedIo voice_says). While
 * [busy], the sound is still being described, VOICE_EAR_WINDOWS a frame
 * (voice_ear_work), and the say waits for it (step_voice): six seconds at
 * once took some 20 ms of one frame on the M12. */
#define VOICE_EAR_WINDOWS 100 /* a second of speech a frame */
static struct {
    int has, busy, tag, frames, pieces, samples, windows;
    int light; /* only the tune (loudness and pitch), for the players: playing together, the survivors' ear hears nothing */
    int done;  /* the frames are [tag]'s, all described */
    VoiceFrame frame[VOICE_FRAMES_MOST];
    VoicePiece piece[VOICE_PIECES_MOST];
    float sound[VOICE_HEARD_MOST]; /* what is being described, at 16 kHz; let go of as it is */
} voice_ear;

/* The app recorded what the player is about to say as [tag]: kept to be
 * described a little each frame (voice_ear_work), whatever came before
 * dropped. [light]: playing together, where only the tune is wanted (for
 * the other players, voice_tones) and the survivors learn nothing by ear. */
static void voice_ear_start(const int16_t* pcm, int n, int rate, int tag, int light) {
    voice_ear.samples = voice_resample(pcm, n, rate, voice_ear.sound);
    voice_ear.windows = voice_windows(voice_ear.samples);
    voice_ear.frames = voice_ear.pieces = 0;
    voice_ear.tag = tag & 0xff;
    voice_ear.light = light != 0;
    voice_ear.has = voice_ear.done = 0;
    voice_ear.busy = 1;
}

/* Describes up to [most] more windows of what the ear is hearing; at the
 * end, its pieces, and the sound is let go of. Returns 1 while there is
 * more to describe. */
static int voice_ear_work(int most) {
    if (!voice_ear.busy) return 0;
    while (most-- > 0 && voice_ear.frames < voice_ear.windows)
        voice_frame(voice_ear.sound, voice_ear.frames * VOICE_HOP, &voice_ear.frame[voice_ear.frames], !voice_ear.light),
            voice_ear.frames++;
    if (voice_ear.frames < voice_ear.windows) return 1;
    voice_ear.pieces = voice_pieces(voice_ear.frame, voice_ear.frames, voice_ear.piece);
    voice_ear.has = voice_ear.pieces > 0 && !voice_ear.light;
    voice_ear.done = 1;
    voice_ear.busy = 0;
    voice_ear.samples = 0;
    return 0;
}

/* The same, described at once (the tests, tools/voice_bench.c). Returns how many pieces it had. */
__attribute__((unused)) static int voice_ear_put(const int16_t* pcm, int n, int rate, int tag) {
    voice_ear_start(pcm, n, rate, tag, 0);
    voice_ear_work(VOICE_FRAMES_MOST);
    return voice_ear.pieces;
}

/* ---- The tune of a say, for the other players ----- */

/* Played together, a player hears another in the residents' voice (Piper,
 * PiperVoice.kt), made on their own device: only the words cross, as the
 * chat's do, and with each word five numbers of how it was said, as the ear
 * measures them. Each is the say's own, against itself, never absolute:
 * enough to hear a question, a shout, a pause, never the voice, which is the
 * one the speaker chose in their profile, and far
 * from the ear's picture of each 10 ms (the LPC), which would be sound by
 * another name. The message is session A's (MSG_VOICE_SAY to the host,
 * MSG_VOICE_SAID to the others, net.c): it sends what voice_said_take
 * gives, and lets in only what voice_said_mend has checked. */
#define VOICE_TONE_WORDS 24        /* words with a tune: a chat line holds hardly more */
#define VOICE_SAID_TEXT 121        /* CHAT_TEXT (net.c), the ending zero included */
#define VOICE_TONE_UNVOICED (-128) /* pitch: nothing voiced in the word (whispered, a hiss) */
#define VOICE_TONE_PITCH 48        /* quarter tones either way: an octave */
#define VOICE_TONE_LOUD 24         /* dB either way */
#define VOICE_TONE_LENGTH 200      /* 10 ms: two seconds */
#define VOICE_TONE_GAP 150         /* 10 ms */

typedef struct {
    int8_t pitch;   /* the word's pitch against the say's middle (its median), quarter tones; VOICE_TONE_UNVOICED none */
    int8_t rise;    /* how its pitch moves, from its first third to its last, quarter tones */
    int8_t loud;    /* its loudness against the say's middle, dB */
    uint8_t length; /* how long it lasted, 10 ms (1 at least) */
    uint8_t gap;    /* the quiet after it, 10 ms (0 after the last) */
} VoiceTone;
_Static_assert(sizeof(VoiceTone) == 5, "a word's tune is five bytes");

/* A say as it crosses: its words (text only, as the chat's) and the tune
 * of the first [words] of them; what is past them is zero. */
typedef struct {
    int32_t words;
    VoiceTone tone[VOICE_TONE_WORDS];
    char text[VOICE_SAID_TEXT];
    int8_t level;  /* how loud the say was against the speaker's own usual, dB (a shout, a murmur) */
    uint8_t voice; /* the voice the speaker chose in their profile: 'f', 'm', or 0 if it did not say */
    uint8_t spare; /* zero: no byte of the struct is left to chance */
} VoiceSaid;
_Static_assert(sizeof(VoiceSaid) == 248, "a say crosses as 248 bytes, nothing between its fields");

static int voice_clamp(int v, int least, int most) { return v < least ? least : v > most ? most : v; }
static int voice_round(float v) { return (int)floorf(v + 0.5f); }
static int voice_by_value(const void* a, const void* b) {
    float x = *(const float*)a, y = *(const float*)b;
    return (x > y) - (x < y);
}
/* The middle of [n] values (sorted in place); 0 for none. */
static float voice_middle(float* v, int n) {
    if (n <= 0) return 0;
    qsort(v, (size_t)n, sizeof *v, voice_by_value);
    return n % 2 ? v[n / 2] : 0.5f * (v[n / 2 - 1] + v[n / 2]);
}
static float voice_semitones(float hz) { return 12.0f * log2f(hz / 100.0f); }

/* How many words [text] has (split at the spaces). */
static int voice_text_words(const char* text, int size) {
    int n = 0;
    for (int i = 0; i < size && text[i]; i++)
        if (text[i] != ' ' && (i == 0 || text[i - 1] == ' ')) n++;
    return n;
}

/* The tune of [words] words, word k heard in frames [from[k], to[k]) of
 * [frames] ([count] of them, every 10 ms), in [out], and how loud the say
 * was in the middle, in *middle_db (dB below full scale). Returns how many
 * words have one: those the recording reached. */
static int voice_tones(const VoiceFrame* frames, int count, const int* from, const int* to, int words, VoiceTone* out, float* middle_db) {
    static float pitches[VOICE_FRAMES_MOST], louds[VOICE_FRAMES_MOST];
    if (words > VOICE_TONE_WORDS) words = VOICE_TONE_WORDS;
    int reached = 0;
    float loudest = -200;
    for (int k = 0; k < words && from[k] < count; k++, reached++)
        for (int f = voice_clamp(from[k], 0, count); f < voice_clamp(to[k], 0, count); f++)
            if (frames[f].db > loudest) loudest = frames[f].db;
    float sounding = loudest - VOICE_QUIET_DB; /* quieter than this is a silence inside the word, not how loud it was */
    int np = 0, nl = 0;
    for (int k = 0; k < reached; k++)
        for (int f = voice_clamp(from[k], 0, count); f < voice_clamp(to[k], 0, count); f++) {
            if (frames[f].pitch > 0) pitches[np++] = voice_semitones(frames[f].pitch);
            if (frames[f].db > sounding) louds[nl++] = frames[f].db;
        }
    float mid_pitch = voice_middle(pitches, np), mid_loud = voice_middle(louds, nl);
    if (middle_db) *middle_db = nl ? mid_loud : 0;
    for (int k = 0; k < reached; k++) {
        int a = voice_clamp(from[k], 0, count), b = voice_clamp(to[k], a, count);
        VoiceTone* t = &out[k];
        memset(t, 0, sizeof *t);
        t->length = (uint8_t)voice_clamp(to[k] - from[k], 1, VOICE_TONE_LENGTH);
        t->gap = (uint8_t)(k + 1 < words ? voice_clamp(from[k + 1] - to[k], 0, VOICE_TONE_GAP) : 0);
        int voiced = 0, loud_n = 0, at[VOICE_TONE_LENGTH];
        float word[VOICE_TONE_LENGTH], sorted[VOICE_TONE_LENGTH], loud = 0;
        for (int f = a; f < b; f++) {
            if (frames[f].db > sounding) loud += frames[f].db, loud_n++;
            if (frames[f].pitch > 0 && voiced < VOICE_TONE_LENGTH) at[voiced] = f, word[voiced++] = voice_semitones(frames[f].pitch);
        }
        t->loud = (int8_t)(loud_n ? voice_clamp(voice_round(loud / loud_n - mid_loud), -VOICE_TONE_LOUD, VOICE_TONE_LOUD) : -VOICE_TONE_LOUD);
        if (voiced < 2) {
            t->pitch = VOICE_TONE_UNVOICED;
            continue;
        }
        memcpy(sorted, word, sizeof *word * (size_t)voiced);
        float middle = voice_middle(sorted, voiced);
        for (int v = 0; v < voiced; v++) { /* a pitch an octave off (the ear takes half of it where the voice is weak) is folded back */
            while (word[v] < middle - 6) word[v] += 12;
            while (word[v] > middle + 6) word[v] -= 12;
        }
        memcpy(sorted, word, sizeof *word * (size_t)voiced);
        t->pitch = (int8_t)voice_clamp(voice_round(4 * (voice_middle(sorted, voiced) - mid_pitch)), -VOICE_TONE_PITCH, VOICE_TONE_PITCH);
        /* The rise: the middle of its last third against that of its first. */
        int third = (b - a) / 3 > 0 ? (b - a) / 3 : 1, ends[2] = {0, 0};
        float first[VOICE_TONE_LENGTH], last[VOICE_TONE_LENGTH];
        for (int v = 0; v < voiced; v++) {
            if (at[v] < a + third) first[ends[0]++] = word[v];
            if (at[v] >= b - third) last[ends[1]++] = word[v];
        }
        if (ends[0] && ends[1] && b - a >= 3)
            t->rise = (int8_t)voice_clamp(voice_round(4 * (voice_middle(last, ends[1]) - voice_middle(first, ends[0]))), -VOICE_TONE_PITCH,
                                          VOICE_TONE_PITCH);
    }
    return reached;
}

/* Whether a say's tune is as an honest device makes it: no more words than
 * its text has (cleaned first, chat_clean), each number within its limits,
 * nothing past the words. */
static int voice_said_fits(const VoiceSaid* s) {
    if (s->words < 0 || s->words > VOICE_TONE_WORDS || !memchr(s->text, 0, sizeof s->text)) return 0;
    if (s->words > voice_text_words(s->text, (int)sizeof s->text)) return 0;
    static const VoiceTone none;
    for (int k = 0; k < VOICE_TONE_WORDS; k++) {
        const VoiceTone* t = &s->tone[k];
        if (k >= s->words) {
            if (memcmp(t, &none, sizeof none)) return 0;
            continue;
        }
        if (t->pitch != VOICE_TONE_UNVOICED && (t->pitch < -VOICE_TONE_PITCH || t->pitch > VOICE_TONE_PITCH)) return 0;
        if (t->rise < -VOICE_TONE_PITCH || t->rise > VOICE_TONE_PITCH || t->loud < -VOICE_TONE_LOUD || t->loud > VOICE_TONE_LOUD) return 0;
        if (t->length < 1 || t->length > VOICE_TONE_LENGTH || t->gap > VOICE_TONE_GAP) return 0;
    }
    if (s->level < -VOICE_TONE_LOUD || s->level > VOICE_TONE_LOUD || (s->words == 0 && s->level != 0)) return 0;
    return (s->voice == 0 || s->voice == 'f' || s->voice == 'm') && s->spare == 0;
}

/* A say that came over the network, its text already cleaned: a tune that
 * does not fit is dropped, and the words come as plain text (words never
 * end a game). Returns whether the tune was kept. */
__attribute__((unused)) static int voice_said_mend(VoiceSaid* s) {
    s->text[sizeof s->text - 1] = 0;
    if (voice_said_fits(s)) return 1;
    int voice = s->voice == 'f' || s->voice == 'm' ? s->voice : 0; /* the voice is no number: kept if it is one of the two */
    s->words = 0;
    memset(s->tone, 0, sizeof s->tone);
    s->level = 0;
    s->voice = (uint8_t)voice;
    s->spare = 0;
    return 0;
}

/* What the player said, in words, waiting for the ear's frames of the same
 * say ([tag], as voice_ear's) to give it its tune. */
#define VOICE_SPOKEN_WAIT 3 /* frames the recording may come after its words */
static struct {
    int has, tag, age, timed;
    char text[VOICE_SAID_TEXT];
    int from[VOICE_TONE_WORDS], to[VOICE_TONE_WORDS]; /* each word's frames, when the recognizer said when */
} voice_spoken;
/* A say made, for the network to take (voice_said_take); and how loud the
 * player usually speaks, which a say's level is against. */
#define VOICE_USUAL_SAYS 8 /* the usual is about the last this many says */
static struct {
    int has, says;
    float usual; /* dB below full scale */
    VoiceSaid said;
} voice_out;

/* The app's recognizer heard [text] in say [tag], with each word's start
 * and end in ms from the recording's start ([times], two a word, [pairs]
 * words; 0 when it does not say, as the phone's own). */
static void voice_spoken_put(int tag, const char* text, const int* times, int pairs) {
    memset(&voice_spoken, 0, sizeof voice_spoken);
    int n = 0;
    for (int i = 0; text && text[i] && n < VOICE_SAID_TEXT - 1; i++) { /* one space between words, no control bytes */
        char c = (unsigned char)text[i] < 0x20 ? ' ' : text[i];
        if (c == ' ' && (n == 0 || voice_spoken.text[n - 1] == ' ')) continue;
        voice_spoken.text[n++] = c;
    }
    while (n > 0 && voice_spoken.text[n - 1] == ' ') n--;
    voice_spoken.text[n] = 0;
    if (!n) return;
    int words = voice_text_words(voice_spoken.text, n);
    if (words > VOICE_TONE_WORDS) words = VOICE_TONE_WORDS;
    voice_spoken.timed = times && pairs >= words;
    for (int k = 0; voice_spoken.timed && k < words; k++) { /* frame f looks at [10 f, 10 f + 25) ms: its middle is 10 f + 12 */
        voice_spoken.from[k] = voice_clamp((times[2 * k] - 12) / 10, 0, VOICE_FRAMES_MOST);
        voice_spoken.to[k] = voice_clamp((times[2 * k + 1] - 12) / 10, voice_spoken.from[k] + 1, VOICE_FRAMES_MOST);
    }
    voice_spoken.tag = tag & 0xff;
    voice_spoken.has = 1;
}

/* Without the recognizer's times, and not a word a piece of sound: the
 * words laid over the sound that was heard, from the first piece to the end
 * of the last, each as long as its letters. */
static void voice_spread(const char* text, int words, int start, int end, int* from, int* to) {
    int letters[VOICE_TONE_WORDS] = {0}, all = 0, k = -1;
    for (int i = 0; text[i]; i++) {
        if (text[i] != ' ' && (i == 0 || text[i - 1] == ' ')) k++;
        if (text[i] != ' ' && k >= 0 && k < words && ((unsigned char)text[i] & 0xC0) != 0x80) letters[k]++, all++;
    }
    int before = 0; /* letters before word k */
    for (k = 0; k < words; k++) {
        from[k] = start + (all ? (int)((int64_t)(end - start) * before / all) : 0);
        before += letters[k];
        to[k] = start + (all ? (int)((int64_t)(end - start) * before / all) : 0);
        if (to[k] <= from[k]) to[k] = from[k] + 1;
    }
}

/* Once a frame (blocks.c): a say's words, with the ear's frames of it once
 * they are all described, become what crosses to the other players, in the
 * profile's [voice] ('f' or 'm'). */
static void voice_said_step(int voice) {
    if (!voice_spoken.has) return;
    int ear = (voice_ear.busy || voice_ear.done) && voice_ear.tag == voice_spoken.tag;
    if (ear && voice_ear.busy) return; /* still being described */
    if (!ear && voice_spoken.age++ < VOICE_SPOKEN_WAIT) return; /* its recording may be a frame behind */
    VoiceSaid* s = &voice_out.said;
    memset(s, 0, sizeof *s);
    memcpy(s->text, voice_spoken.text, sizeof s->text);
    s->voice = (uint8_t)(voice == 'm' ? 'm' : 'f');
    int words = voice_text_words(s->text, (int)sizeof s->text);
    if (words > VOICE_TONE_WORDS) words = VOICE_TONE_WORDS;
    if (ear && voice_ear.frames > 0 && (voice_spoken.timed || voice_ear.pieces > 0)) {
        if (!voice_spoken.timed && voice_ear.pieces == words) /* a word a piece, as said with pauses */
            for (int k = 0; k < words; k++) voice_spoken.from[k] = voice_ear.piece[k].from, voice_spoken.to[k] = voice_ear.piece[k].to;
        else if (!voice_spoken.timed)
            voice_spread(s->text, words, voice_ear.piece[0].from, voice_ear.piece[voice_ear.pieces - 1].to, voice_spoken.from, voice_spoken.to);
        float middle = 0;
        s->words = voice_tones(voice_ear.frame, voice_ear.frames, voice_spoken.from, voice_spoken.to, words, s->tone, &middle);
        if (s->words > 0) { /* against how this player usually speaks: the first say is their usual */
            if (voice_out.says) s->level = (int8_t)voice_clamp(voice_round(middle - voice_out.usual), -VOICE_TONE_LOUD, VOICE_TONE_LOUD);
            voice_out.says += voice_out.says < VOICE_USUAL_SAYS;
            voice_out.usual += (middle - voice_out.usual) / (float)voice_out.says;
        }
    }
    voice_out.has = 1;
    voice_spoken.has = 0;
}

/* The say the player last made, once, for the network to send (session
 * A's, net.c); 0 when there is none. */
__attribute__((unused)) static int voice_said_take(VoiceSaid* out) {
    if (!voice_out.has) return 0;
    *out = voice_out.said;
    voice_out.has = 0;
    return 1;
}

/* ---- Another player's say, heard here ------------------------------------ */

/* What another player said came (MSG_VOICE_SAID, net.c), and the app says
 * it in the residents' voice (PlayerVoice.kt), softer the farther they
 * are: kept here until the app takes it (voice_player_take, blocks.c). */
#define VOICE_PLAYERS_NEAR 7.0f /* blocks: heard whole */
#define VOICE_PLAYERS_FAR 24.0f /* blocks: farther, a player is not heard */
#define VOICE_PLAYERS_WAITING 4
static struct {
    int count;
    VoiceSaid said[VOICE_PLAYERS_WAITING];
    uint8_t gain[VOICE_PLAYERS_WAITING]; /* 0 to 100 */
} voice_in;

/* Another player said [s] (its text cleaned with chat_clean) from
 * [distance] blocks away: checked (voice_said_mend), and kept to be said
 * aloud, the oldest dropped if too many wait. Returns whether it is heard. */
static int voice_player_heard(VoiceSaid* s, float distance) {
    if (!(distance >= 0 && distance <= VOICE_PLAYERS_FAR)) return 0;
    voice_said_mend(s);
    if (!s->text[0]) return 0;
    if (voice_in.count == VOICE_PLAYERS_WAITING) {
        memmove(&voice_in.said[0], &voice_in.said[1], sizeof voice_in.said[0] * (VOICE_PLAYERS_WAITING - 1));
        memmove(&voice_in.gain[0], &voice_in.gain[1], sizeof voice_in.gain[0] * (VOICE_PLAYERS_WAITING - 1));
        voice_in.count--;
    }
    /* Whole up close, a sixth at the edge of hearing. */
    float far = distance <= VOICE_PLAYERS_NEAR ? 0 : (distance - VOICE_PLAYERS_NEAR) / (VOICE_PLAYERS_FAR - VOICE_PLAYERS_NEAR);
    voice_in.said[voice_in.count] = *s;
    voice_in.gain[voice_in.count++] = (uint8_t)voice_round(100 - 84 * far);
    return 1;
}

/* The oldest say waiting, for the app (PlayerTune.read): its gain, then the
 * say as it crossed, in [out] (VOICE_PLAYER_BYTES). Returns 0 when none waits. */
#define VOICE_PLAYER_BYTES (1 + (int)sizeof(VoiceSaid))
static int voice_player_take(uint8_t* out) {
    if (!voice_in.count) return 0;
    out[0] = voice_in.gain[0];
    memcpy(out + 1, &voice_in.said[0], sizeof voice_in.said[0]);
    memmove(&voice_in.said[0], &voice_in.said[1], sizeof voice_in.said[0] * (VOICE_PLAYERS_WAITING - 1));
    memmove(&voice_in.gain[0], &voice_in.gain[1], sizeof voice_in.gain[0] * (VOICE_PLAYERS_WAITING - 1));
    voice_in.count--;
    return 1;
}

/* ---- Speaking in the world (the plan of 27/11) -------------------------- */

/* The player speaks from the HUD, to the world: whoever is near hears.
 * SharedIo voice_to says to whom: a survivor's index (said from their
 * conversation), VOICE_TO_NEAR (nobody named: the nearest in front of the
 * player), or VOICE_TO_NAME + a name (VOICE_NAME_CAST + who for the fixed
 * cast, VOICE_NAME_DRAWN + the name for anyone drawn from the seed): the
 * name said decides. */
#define VOICE_TO_NEAR 0xFFFF
#define VOICE_TO_NAME 0x8000
#define VOICE_NAME_CAST 0
#define VOICE_NAME_DRAWN 16
#define VOICE_NEAR 7.0f   /* heard well */
#define VOICE_CALLED 10.0f /* heard well when called by name */
#define VOICE_FAR 16.0f   /* heard, but not well: "come closer" */
#define VOICE_FRONT 0.5f  /* the cosine of how far aside of where the player looks someone may be, unnamed */

/* Whom a line is about, as the app reads it (Heard.variant past
 * TALK_ABOUT_SHIFT, survivors.c): 1 + who for the fixed cast,
 * VOICE_ABOUT_NAME + the name for anyone else (society.c, soc_about). */
#define VOICE_ABOUT_NAME 11
_Static_assert(VOICE_ABOUT_NAME == CAST_COUNT + 1, "a drawn name is about right after the fixed cast");

/* The survivor the player speaks to ([to] as above), from (px, pz) looking
 * along [yaw], or -1 if nobody is in hearing; *called says they were named. */
static int voice_pick(int to, float px, float pz, float yaw, int* called) {
    *called = 0;
    if (away || !at_home) return -1;
    if (to < VOICE_TO_NAME) return to < survivor_count ? to : -1;
    int best = -1;
    float best_d = 0;
    float fx = sinf(yaw), fz = -cosf(yaw);
    for (int i = 0; i < survivor_count; i++) {
        const Survivor* s = &survivors[i];
        if (s->arriving) continue;
        float dx = s->body.x - px, dz = s->body.z - pz, d = sqrtf(dx * dx + dz * dz);
        if (to == VOICE_TO_NEAR) {
            /* In front of the player, or right beside them. */
            int front = d < 1e-3f || (dx * fx + dz * fz) / d >= VOICE_FRONT;
            if (d > VOICE_FAR || (!front && d > 2.0f)) continue;
        } else {
            int name = to - VOICE_TO_NAME;
            int is = name < VOICE_NAME_DRAWN ? !s->person && s->who == name - VOICE_NAME_CAST
                                             : (s->who >= CAST_COUNT || s->person) && s->name == name - VOICE_NAME_DRAWN;
            if (!is || d > VOICE_FAR) continue;
        }
        if (best < 0 || d < best_d) best = i, best_d = d;
    }
    *called = best >= 0 && to != VOICE_TO_NEAR;
    return best;
}

/* The last thing said to a survivor that nobody understood, and when: a
 * repeat that is understood, a meaning written, or a deal made right after
 * gives it its meaning (VOICE_MISSED_SECONDS). Playing alone only, like
 * the ear. */
#define VOICE_MISSED_SECONDS 45.0f
static struct {
    int to; /* -1: none */
    float at;
    VoiceWord word;
} voice_missed = {-1, 0, {0}};

static int voice_missed_for(int i) { return voice_missed.to == i && play_seconds - voice_missed.at <= VOICE_MISSED_SECONDS; }

/* Survivor i is not sure what the player said, and says "hm?" while the
 * app hears it again (VOICE_THINK, less than a second): they turn to the
 * player, learn nothing and keep what they had said before for what comes
 * next (Seat.thought_kind). */
static int voice_think(int i, float px, float pz) {
    Survivor* s = &survivors[i];
    if (me->heard.kind != TALK_THINK) {
        me->thought_kind = me->heard.kind + 1;
        me->thought_index = me->heard.index;
    }
    s->face = atan2f(px - s->body.x, -(pz - s->body.z));
    s->talk_hold = 3;
    say(i, TALK_THINK);
    return TALK_THINK;
}

/* Survivor i hears the player say [intent] from (px, pz) and answers.
 * Returns the TALK_* kind of the answer, or -1 if nobody heard it (no such
 * survivor, too far, another place, or not an intention). What they answer
 * by how they are, what they remember and what they overheard is the
 * society's, not the
 * voice's: its society_gossip and society_answer choose the kind here, and
 * its society_overheard is told who was spoken to (step_voice); the voice
 * only carries who hears and what was understood. */
static int voice_heard(int i, int intent, float px, float pz, int is_night) {
    if (i < 0 || i >= survivor_count || away || !at_home || intent <= VOICE_NONE || intent >= VOICE_INTENTS) return -1;
    Survivor* s = &survivors[i];
    float dx = s->body.x - px, dz = s->body.z - pz;
    if (dx * dx + dz * dz > VOICE_FAR * VOICE_FAR) return -1;
    if (intent == VOICE_THINK) return voice_think(i, px, pz);
    if (me->thought_kind && me->heard.kind == TALK_THINK && me->heard.index == i) {
        me->heard.kind = me->thought_kind - 1; /* the "hm?" over: what they had said before is answered */
        me->heard.index = me->thought_index;
    }
    me->thought_kind = 0;
    if (intent == VOICE_GREET && !s->greeted) return talk_to(i, px, pz, is_night); /* the first word: their arrival */
    int need_said = talk_is_need(me->heard.kind); /* one of the society's needs (society.c) */
    if (intent == VOICE_YES && me->heard.index == i && (me->heard.kind == TALK_ASK || me->heard.kind == TALK_TRADE || need_said) &&
        make_deal(i, me->heard.kind == TALK_TRADE, px, pz)) {
        play_sound(SND_PICKUP, 0.6f, 0, 0.8f);
        return TALK_THANKS; /* the deal they offered, made: make_deal has them say thanks */
    }
    int kind;
    switch (intent) {
    case VOICE_GREET:
    case VOICE_HOW:
        kind = society_gossip(i, me->id); /* what they heard the player do, said first */
        if (kind < 0) kind = society_answer(i, intent == VOICE_GREET ? TALK_HELLO : TALK_HOW, me->id);
        break;
    case VOICE_NAME: kind = TALK_NAME; break;
    case VOICE_NEED:
        if (!request_open(s) || request_of(s).want == FIND_CAIO) kind = TALK_NONEED;
        else kind = s->person ? talk_of_need(society_need(s->person - 1)) : TALK_ASK; /* the society's: what they lack */
        break;
    case VOICE_WORK: kind = s->person ? TALK_WORK : TALK_NOWORK; break; /* the society's people may be asked (the panel's jobs) */
    case VOICE_YES:
    case VOICE_NO: kind = TALK_OK; break;
    case VOICE_THANKS: kind = TALK_WELCOME; break;
    default: kind = TALK_HUH; break; /* "say that again?": the app offers to write it */
    }
    s->face = atan2f(px - s->body.x, -(pz - s->body.z));
    s->talk_hold = 6;
    s->greeted = 1;
    say(i, kind);
    s->talks++;
    return kind;
}

/* Survivor i, too far to hear well, turns and asks the player to come closer. */
static int voice_too_far(int i, float px, float pz) {
    Survivor* s = &survivors[i];
    s->face = atan2f(px - s->body.x, -(pz - s->body.z));
    s->talk_hold = 4;
    say(i, TALK_FAR);
    s->talks++;
    return TALK_FAR;
}

/* Survivor i says that they learned (TALK_LEARN) or knew (TALK_KNOWN) the
 * word for [thing]. */
static int voice_word_said(int i, int kind, int thing, float px, float pz) {
    Survivor* s = &survivors[i];
    s->face = atan2f(px - s->body.x, -(pz - s->body.z));
    s->talk_hold = 6;
    s->greeted = 1;
    say(i, kind);
    me->heard.word = io_thing(thing, 1) & 0xff;
    s->talks++;
    return kind;
}

/* What was missed to survivor i gets its meaning, [intent]: it becomes a
 * mould of the player's sayings and of the survivor's own. */
static void voice_missed_means(int i, int intent) {
    if (!voice_missed_for(i) || intent <= VOICE_NONE || intent >= VOICE_HUH) return;
    voice_learn(VOICE_PLAYER, MEANS_INTENT, intent, &voice_missed.word);
    voice_learn(voice_owner(&survivors[i]), MEANS_INTENT, intent, &voice_missed.word);
    voice_missed.to = -1;
}

/* Survivor i hears the player: [intent] as the phone understood it (with
 * VOICE_WRITTEN: written by the player for what was not understood), and,
 * playing alone, what the ear heard (frames and pieces, or NULL), with
 * [held] in the player's hand (a thing, or AIR). The player's own sayings
 * are heard first, then the phone's guess, then the survivor's own words.
 * An intention understood after a miss gives the miss its meaning; what is
 * still not understood is kept, and they ask to hear it again. Returns the
 * TALK_* kind of the answer, or -1. */
#define VOICE_WRITTEN 0x80
static int voice_listen(int i, int intent, const VoiceFrame* frames, const VoicePiece* pieces, int count, int held, float px,
                        float pz, int is_night) {
    int written = intent & VOICE_WRITTEN;
    intent &= ~VOICE_WRITTEN;
    if (i < 0 || i >= survivor_count || away || !at_home || intent < VOICE_NONE || intent >= VOICE_INTENTS) return -1;
    Survivor* s = &survivors[i];
    float dx = s->body.x - px, dz = s->body.z - pz;
    if (dx * dx + dz * dz > VOICE_FAR * VOICE_FAR) return -1;
    if (intent == VOICE_THINK) return voice_heard(i, intent, px, pz, is_night); /* only "hm?": nothing is learned */
    if (written) { /* the player wrote what they meant: what was missed means that */
        voice_missed_means(i, intent);
        return voice_heard(i, intent, px, pz, is_night);
    }
    static VoiceWord all, longest;
    int has_all = frames && count > 0 && voice_word(frames, pieces, count, &all);
    if (has_all) {
        int owner = voice_owner(s);
        float mine_d;
        int mine = voice_closest(VOICE_PLAYER, MEANS_INTENT, -1, &all, &mine_d);
        if (mine >= 0 && mine_d < VOICE_KNOWN) { /* how this player says it: it beats the phone's guess */
            if (moulds[mine].heard < 255) moulds[mine].heard++;
            intent = moulds[mine].meaning;
        }
        if (intent > VOICE_NONE && intent < VOICE_HUH) {
            voice_learn(owner, MEANS_INTENT, intent, &all); /* how this is said */
            if (voice_missed_for(i)) { /* said again, and understood: both times mean it */
                voice_learn(VOICE_PLAYER, MEANS_INTENT, intent, &all);
                voice_missed_means(i, intent);
            }
        } else {
            int top = 0; /* a thing's word is said alone: the longest piece */
            for (int p = 1; p < count; p++)
                if (pieces[p].to - pieces[p].from > pieces[top].to - pieces[top].from) top = p;
            int has_one = voice_word(frames, &pieces[top], 1, &longest);
            float as_said, as_word = 1e9f;
            int said = voice_closest(owner, MEANS_INTENT, -1, &all, &as_said);
            int word = has_one ? voice_closest(owner, MEANS_THING, -1, &longest, &as_word) : -1;
            printf("blocks: survivor %d heard %d pieces; nearest word %.2f, nearest saying %.2f (known under %.2f)\n", i, count,
                   (double)as_word, (double)as_said, (double)VOICE_KNOWN);
            if (word >= 0 && as_word < VOICE_KNOWN && (said < 0 || as_word <= as_said)) {
                if (moulds[word].heard < 255) moulds[word].heard++;
                return voice_word_said(i, TALK_KNOWN, moulds[word].meaning, px, pz);
            }
            if (said >= 0 && as_said < VOICE_KNOWN) {
                if (moulds[said].heard < 255) moulds[said].heard++;
                intent = moulds[said].meaning; /* understood by ear */
            } else if (held != AIR && has_one && voice_learn(owner, MEANS_THING, held, &longest) >= 0) {
                return voice_word_said(i, TALK_LEARN, held, px, pz);
            } else { /* nobody understood: kept, for a repeat, a meaning written or a deal to give it meaning */
                voice_missed.to = i;
                voice_missed.at = play_seconds;
                voice_missed.word = all;
            }
        }
    }
    if (intent == VOICE_NONE) intent = VOICE_HUH; /* a sound, and nothing in it */
    return voice_heard(i, intent, px, pz, is_night);
}

/* What a deal with survivor i hands over or trades for ([kind] as
 * make_deal's): the thing a word missed just before may have meant. */
static int voice_deal_thing(int i, int kind) {
    if (i < 0 || i >= survivor_count || kind >= DEAL_JOB) return AIR;
    Deal d = kind ? trade_of(&survivors[i]) : request_of(&survivors[i]);
    return d.want == FIND_CAIO ? AIR : d.want;
}

/* A deal with survivor i was made, over [thing]: a word nobody understood
 * just before meant it (what happens next teaches the meaning). */
static void voice_dealt(int i, int thing) {
    if (thing == AIR || !voice_missed_for(i)) return;
    int top = voice_learn(voice_owner(&survivors[i]), MEANS_THING, thing, &voice_missed.word);
    if (top >= 0) printf("blocks: survivor %d learned a word by the deal that followed it\n", i);
    voice_missed.to = -1;
}

/* Something said aloud, from the app (or a client's, through its host);
 * with what the ear heard of it, if it was this say's. Said from the HUD,
 * it is said to the world: whoever it is meant for, by name or by being in
 * front, and near enough, hears; a bit farther, they ask the player to come
 * closer. */
static void step_voice(SharedIo* io, int is_night) {
    if (io->voice_says == (uint8_t)me->seen_voice) return;
    if (voice_ear.busy && !voice_ear.light && voice_ear.tag == io->voice_says) return; /* what was heard of it is still being described */
    me->seen_voice = io->voice_says;
    int ear = voice_ear.has && voice_ear.tag == io->voice_says;
    voice_ear.has = 0;
    int held = AIR;
    if (io->selected >= 0 && io->selected < PALETTE_SIZE) {
        int thing = palette[io->selected];
        if (creative || me->inventory[thing] > 0) held = thing;
    }
    int called, i = voice_pick(io->voice_to, me->body.x, me->body.z, me->body.yaw, &called);
    if (i < 0) return; /* said to nobody */
    float dx = survivors[i].body.x - me->body.x, dz = survivors[i].body.z - me->body.z, d = sqrtf(dx * dx + dz * dz);
    int intent = io->voice_intent;
    if (d > (called ? VOICE_CALLED : VOICE_NEAR) && io->voice_to >= VOICE_TO_NAME) {
        if (intent == VOICE_THINK) return; /* "come closer" waits for what was said */
        voice_too_far(i, me->body.x, me->body.z);
        return;
    }
    int said = -1;
    if (ear || (intent & VOICE_WRITTEN))
        said = voice_listen(i, intent, ear ? voice_ear.frame : NULL, voice_ear.piece, ear ? voice_ear.pieces : 0, held, me->body.x,
                            me->body.z, is_night);
    else if (intent != VOICE_NONE)
        said = voice_heard(i, intent, me->body.x, me->body.z, is_night);
    if (said >= 0 && said != TALK_THINK) society_overheard(i, 0); /* whoever else stood near heard it: the society's to keep (society.c, Talk) */
}

/* ---- Between the survivors ------------------------------------------------ */

/* Once a step for the world: the survivors pass their words to each other,
 * one at a time, to whoever stands beside them, as they pass on trades.
 * What they say to each other aloud is the society's (society_chatter). */
#define VOICE_SPREAD_SECONDS 4.0f
#define VOICE_TOGETHER 3.5f
static struct {
    float spread;
    int turn;
} voice_world;

/* The nearest other survivor within VOICE_TOGETHER of survivor k, or -1. */
static int voice_beside(int k) {
    int best = -1;
    float best_d = VOICE_TOGETHER * VOICE_TOGETHER;
    for (int j = 0; j < survivor_count; j++) {
        if (j == k || survivors[j].arriving) continue;
        float dx = survivors[j].body.x - survivors[k].body.x, dz = survivors[j].body.z - survivors[k].body.z;
        if (dx * dx + dz * dz < best_d) best_d = dx * dx + dz * dz, best = j;
    }
    return best;
}

/* Survivor k passes one word to survivor j that j does not know in any
 * form: a new mould of j's, heard once. Returns 1 if one went. */
static int voice_pass_word(int k, int j) {
    int from = voice_owner(&survivors[k]), to = voice_owner(&survivors[j]);
    for (int m = 0; m < VOICE_MOULDS_MOST; m++) {
        const VoiceMould* w = &moulds[m];
        if (w->owner != from + 1 || w->heard < 2) continue; /* only what they know well enough */
        int known = 0;
        for (int n = 0; n < VOICE_MOULDS_MOST && !known; n++)
            known = moulds[n].owner == to + 1 && moulds[n].kind == w->kind && moulds[n].meaning == w->meaning;
        if (known) continue;
        static VoiceWord as;
        as.frames = w->frames;
        as.pitch = w->pitch * 2.0f;
        for (int f = 0; f < w->frames; f++)
            for (int q = 0; q < VOICE_CEPS; q++) as.cep[f][q] = w->cep[f][q] / MOULD_SCALE;
        int got = voice_learn(to, w->kind, w->meaning, &as);
        return got >= 0 && moulds[got].owner == to + 1;
    }
    return 0;
}

static void voice_world_step(float dt) {
    if (!at_home || survivor_count < 2) return;
    if ((voice_world.spread += dt) >= VOICE_SPREAD_SECONDS) {
        voice_world.spread = 0;
        int k = voice_world.turn++ % survivor_count, j = voice_beside(k);
        if (j >= 0) voice_pass_word(k, j);
    }
}

static void reset_voice_world(void) {
    voice_missed.to = -1;
    voice_world.spread = 0;
    voice_world.turn = 0;
}
