/* Wardlight: what the survivors' ear (voice.c) costs the game's thread when
 * the player has spoken: describing what the app recorded (voice_ear_put,
 * at once, and as blocks.c does it, a little each frame), at the app's rates and for
 * as long as it may be, and a survivor hearing it (voice_heard). No screen,
 * no sound device; the times are this machine's.
 *
 *   voice-bench          (built and run by tools/voice_bench.sh)
 *
 * The speech is made up: words of a voice (a pitch with its harmonics,
 * shaped like vowels) between silences, the same each run. */
#include "../sim.c"

static void play_sound(int id, float gain, float pan, float pitch) { (void)id; (void)gain; (void)pan; (void)pitch; }
static int has_sound(int id) { (void)id; return 1; }
static void play_player(int which, float gain) { (void)which; (void)gain; }
static int has_player_sound(int which) { (void)which; return 1; }
static void say_hint(int which, double again) { (void)which; (void)again; }
static double hint_silence(void) { return 1000; }
static void read_note_aloud(int note) { (void)note; }
static int is_phone_note(int note) { (void)note; return 0; }
static int hum_plays(void) { return 0; }

/* [seconds] of made-up speech at [rate]: a word of 0.4 s, a silence of 0.25 s. */
static int speech(int16_t* out, int rate, double seconds) {
    int n = (int)(rate * seconds);
    uint32_t noise = 12345;
    for (int i = 0; i < n; i++) {
        double t = (double)i / rate, in_word = fmod(t, 0.65);
        double v = 0;
        if (in_word < 0.4) {
            int word = (int)(t / 0.65);
            double f0 = 110 + 25 * sin(t * 3 + word), formant = 500 + 300 * (word % 4);
            for (int h = 1; h <= 20; h++) {
                double f = f0 * h, shape = exp(-pow((f - formant) / 400.0, 2)) + 0.3 * exp(-pow((f - 2 * formant - 600) / 500.0, 2));
                v += shape * sin(2 * M_PI * f * t) / h;
            }
            v *= sin(M_PI * in_word / 0.4); /* each word fades in and out */
        }
        noise = noise * 1664525u + 1013904223u;
        v += ((double)(noise >> 8) / (1 << 24) - 0.5) * 0.002;
        double s = v * 9000;
        out[i] = (int16_t)(s > 32767 ? 32767 : s < -32768 ? -32768 : s);
    }
    return n;
}

int main(void) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    static int16_t pcm[48000 * 6];
    const int rates[] = {16000, 48000};
    const double lengths[] = {1.0, 3.0, 6.0};
    for (int r = 0; r < 2; r++)
        for (int l = 0; l < 3; l++) {
            int n = speech(pcm, rates[r], lengths[l]), pieces = 0;
            double most = 0, all = 0;
            for (int run = 0; run < 5; run++) {
                double t = now_ms();
                pieces = voice_ear_put(pcm, n, rates[r], run + 1);
                double took = now_ms() - t;
                all += took;
                if (run == 0 || took < most) most = took; /* the least of five: the machine's own noise left out */
            }
            printf("voice-bench: %.0f s said at %d Hz: %d pieces, described in %.2f ms (the least of five; %.2f on average)\n", lengths[l],
                   rates[r], pieces, most, all / 5);
        }
    /* As the game does it (blocks.c): the six seconds at 48 kHz made 16 kHz
     * in one frame (voice_ear_start), then VOICE_EAR_WINDOWS windows a frame. */
    {
        int n = speech(pcm, 48000, 6.0), frames = 0;
        double start = 1e9, worst = 0;
        for (int run = 0; run < 5; run++) {
            double t = now_ms();
            voice_ear_start(pcm, n, 48000, run + 1, 0);
            double took = now_ms() - t;
            if (took < start) start = took;
            frames = 0;
            double most = 0;
            for (int busy = 1; busy; frames++) {
                t = now_ms();
                busy = voice_ear_work(VOICE_EAR_WINDOWS);
                took = now_ms() - t;
                if (took > most) most = took;
            }
            if (run == 0 || most < worst) worst = most;
        }
        printf("voice-bench: 6 s said at 48000 Hz, a little each frame: %.2f ms to take it, then %d frames of at most %.2f ms\n", start,
               frames, worst);
    }
    /* Hearing a word: compared with each mould its owner keeps of that kind
     * (dynamic time warping, voice_apart), the player's sayings (up to
     * VOICE_PHRASES_EACH) and a survivor's words (up to VOICE_WORDS_EACH),
     * all of them full; each mould a word of its own. */
    memset(moulds, 0, sizeof moulds);
    int survivor = 1024; /* the first of the society's */
    VoiceWord w;
    int made_player = 0, made_survivor = 0;
    for (int k = 0; k < VOICE_PHRASES_EACH + VOICE_WORDS_EACH; k++) {
        int n = speech(pcm, 16000, 0.4 + 0.2 * (k % 9));
        for (int i = 0; i < n; i++) pcm[i] = (int16_t)(pcm[i] * (0.6 + 0.4 * sin(i * (0.0002 + 0.00003 * k)))); /* each a little other */
        int frames = voice_describe(pcm, n, 16000, voice_ear.frame);
        int pieces = voice_pieces(voice_ear.frame, frames, voice_ear.piece);
        if (!voice_word(voice_ear.frame, voice_ear.piece, pieces, &w)) continue;
        int player = k < VOICE_PHRASES_EACH;
        int owner = player ? VOICE_PLAYER : survivor;
        /* Learned as a new form each time (a meaning of its own), up to what they keep. */
        if (voice_learn(owner, MEANS_INTENT, k % 200, &w) >= 0) player ? made_player++ : made_survivor++;
    }
    int kept_player = 0, kept_survivor = 0;
    for (int i = 0; i < VOICE_MOULDS_MOST; i++)
        kept_player += moulds[i].owner == VOICE_PLAYER + 1, kept_survivor += moulds[i].owner == survivor + 1;
    const int owners[2] = {VOICE_PLAYER, survivor}, kept[2] = {kept_player, kept_survivor};
    for (int o = 0; o < 4; o++) {
        /* A short word (0.4 s, one piece) and a long one (three pieces, as long as a mould keeps). */
        int n = speech(pcm, 16000, o < 2 ? 0.4 : 1.95);
        int frames = voice_describe(pcm, n, 16000, voice_ear.frame), pieces = voice_pieces(voice_ear.frame, frames, voice_ear.piece);
        voice_word(voice_ear.frame, voice_ear.piece, pieces, &w);
        double least = 1e9;
        float apart;
        for (int run = 0; run < 5; run++) {
            double t = now_ms();
            voice_closest(owners[o % 2], MEANS_INTENT, -1, &w, &apart);
            double took = now_ms() - t;
            if (took < least) least = took;
        }
        printf("voice-bench: a word of %d frames against %s's %d moulds: %.2f ms (%.3f a mould)\n", w.frames, o % 2 ? "a survivor" : "the player",
               kept[o % 2], least, kept[o % 2] ? least / kept[o % 2] : 0);
    }
    /* The band around the diagonal (voice_apart_within, VOICE_BAND): what it
     * saves, and whether it changes anything heard. Every made-up word is
     * set against every mould, with the band and without; each pair is
     * known (closer than VOICE_KNOWN) or not, and should stay so. */
    {
        static VoiceWord words[VOICE_PHRASES_EACH + VOICE_WORDS_EACH];
        int count = 0;
        for (int k = 0; k < VOICE_PHRASES_EACH + VOICE_WORDS_EACH; k++) {
            int n = speech(pcm, 16000, 0.4 + 0.2 * (k % 9));
            for (int i = 0; i < n; i++) pcm[i] = (int16_t)(pcm[i] * (0.6 + 0.4 * sin(i * (0.0002 + 0.00003 * k))));
            int frames = voice_describe(pcm, n, 16000, voice_ear.frame);
            int pieces = voice_pieces(voice_ear.frame, frames, voice_ear.piece);
            if (voice_word(voice_ear.frame, voice_ear.piece, pieces, &words[count])) count++;
        }
        int pairs = 0, changed = 0, known = 0;
        double most = 0, sum = 0, t_band = 0, t_full = 0;
        for (int a = 0; a < count; a++)
            for (int m = 0; m < VOICE_MOULDS_MOST; m++) {
                if (!moulds[m].owner) continue;
                double t = now_ms();
                float full = voice_apart_within(&words[a], &moulds[m], 100);
                t_full += now_ms() - t;
                t = now_ms();
                float band = voice_apart_within(&words[a], &moulds[m], VOICE_BAND);
                t_band += now_ms() - t;
                if (full > 1e8f) continue;
                pairs++;
                known += full < VOICE_KNOWN;
                changed += (full < VOICE_KNOWN) != (band < VOICE_KNOWN);
                double d = fabs((double)band - full);
                sum += d;
                if (d > most) most = d;
            }
        printf("voice-bench: the band of %d%%: %d pairs (%d known), %d heard otherwise; apart by %.4f on average, %.4f at most; %.2f ms "
               "against %.2f without\n",
               VOICE_BAND, pairs, known, changed, pairs ? sum / pairs : 0, most, t_band, t_full);
    }
    (void)made_player, (void)made_survivor;
    return 0;
}
