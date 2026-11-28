/* Wardlight: what each part of the rules' step costs, for whoever measures
 * (tools/step_bench.sh, a server's WARDLIGHT_SERVER_STATS, the game's log).
 *
 * Part of the rules (sim.c) only to be where the step is: it reads the
 * clock to say how long a part took, and nothing the rules decide reads
 * what it keeps. Off unless step_parts_on; then each part of game_step_all
 * adds the milliseconds it took to step_part_ms, and step_parts_steps
 * counts the steps. The counts in step_asks (how often a question is put
 * to the whole world: calm_at, sanctuary_at, mist_at, a sound asked for;
 * every call, the drawing's and the sound's too, in the game)
 * are kept always: a number going up costs less than asking whether to. */

enum {
    PART_MOVE,      /* step_move: walking, falling, water (body_walk) */
    PART_USE,       /* step_use and the saw: breaking, placing, using */
    PART_SKY,       /* step_sky: the sky, the sanctuary's light and the mist where each player is */
    PART_AIM,       /* aim, crafting, portals, the pocket key, shelter */
    PART_PICKUPS,   /* the day's pickups */
    PART_CREATURES, /* the tame creatures (update_creatures) */
    PART_SURVIVORS, /* the survivors (update_survivors) */
    PART_DROPS,     /* what fell where blocks broke */
    PART_THINGS,    /* taking drops, the chest, what a survivor said */
    PART_NIGHT,     /* the night creatures (respawn_creatures, update_night) */
    PART_LAB,       /* a laboratory's own step */
    PART_HEARD,     /* step_night: what each player hears of the creatures */
    PART_GRAB,      /* groups, being grabbed, going down into a laboratory */
    PART_MODS,      /* the mods' own step (scripts_tick) */
    PART_SURVIVAL,  /* hunger and cold, health */
    PART_HINTS,     /* hints, the report to the screen, tips */
    PART_TIDY,      /* dims_tidy: what nobody is in leaves memory */
    PART_BUILD,     /* step_build: the build mode and its free camera */
    PART_LAND,      /* land_tick: whose people are here (every 120 steps) */
    PART_LAWS,      /* laws_step: heat (laws.c) */
    PART_SOCIETY,   /* society_step: a sanctuary's account, the land counted, who has a body */
    PART_VOICE,     /* voice_world_step: the survivors pass words on, talk aloud */
    STEP_PARTS
};
static const char* const step_part_names[STEP_PARTS] = {"move", "use", "sky", "aim", "pickups", "creatures",
                                                        "survivors", "drops", "things", "night", "lab", "heard",
                                                        "grab", "mods", "survival", "hints", "tidy",
                                                        "build", "land", "laws", "society", "voice"};

enum { ASK_CALM, ASK_SANCTUARY, ASK_MIST, ASK_SOUND, ASK_SOUND_FAR, STEP_ASKS };
static const char* const step_ask_names[STEP_ASKS] = {"calm_at", "sanctuary_at", "mist_at", "sounds", "sounds unheard"};

static int step_parts_on;
static double step_part_ms[STEP_PARTS];
static long step_parts_steps;
static double step_worst_ms; /* the longest whole step since the last line */
static double step_part_now[STEP_PARTS]; /* this step's parts */
static int step_worst_part = -1; /* the part that took most of the longest step */
static double step_worst_part_ms;
static long step_asks[STEP_ASKS];

/* A part begins: the time now, or 0 when nobody measures. */
static double part_begin(void) { return step_parts_on ? now_ms() : 0; }

/* The part that began at [t] ends here. */
static void part_end(int part, double t) {
    if (!step_parts_on) return;
    double took = now_ms() - t;
    step_part_ms[part] += took;
    step_part_now[part] += took;
}

/* A whole step that began at [t] ends here: the longest is kept. */
static void step_end(double t) {
    if (!step_parts_on) return;
    double took = now_ms() - t;
    if (took > step_worst_ms) {
        step_worst_ms = took;
        step_worst_part = 0;
        for (int p = 1; p < STEP_PARTS; p++)
            if (step_part_now[p] > step_part_now[step_worst_part]) step_worst_part = p;
        step_worst_part_ms = step_part_now[step_worst_part];
    }
    memset(step_part_now, 0, sizeof step_part_now);
}

/* What the steps since the last call took, one line ("move 0.010, ...":
 * ms a step, the parts over [least] ms), and the counts a step; then
 * starts again. The longest whole step is said too: a part that costs
 * little on average may cost a lot once (a chunk's land counted). */
static void step_parts_line(char* out, size_t size, double least) {
    size_t n = 0;
    out[0] = 0;
    if (step_parts_steps <= 0) return;
    double per = 1.0 / step_parts_steps, total = 0;
    for (int p = 0; p < STEP_PARTS; p++) total += step_part_ms[p];
    n += (size_t)snprintf(out + n, n < size ? size - n : 0, "%.3f ms a step (the longest %.2f, %s %.2f of it):", total * per, step_worst_ms,
                          step_worst_part >= 0 ? step_part_names[step_worst_part] : "-", step_worst_part_ms);
    for (int p = 0; p < STEP_PARTS; p++)
        if (step_part_ms[p] * per >= least)
            n += (size_t)snprintf(out + n, n < size ? size - n : 0, " %s %.3f", step_part_names[p], step_part_ms[p] * per);
    n += (size_t)snprintf(out + n, n < size ? size - n : 0, "; a step asks");
    for (int a = 0; a < STEP_ASKS; a++)
        n += (size_t)snprintf(out + n, n < size ? size - n : 0, "%s %s %.1f", a ? "," : "", step_ask_names[a], step_asks[a] * per);
    memset(step_part_ms, 0, sizeof step_part_ms);
    memset(step_asks, 0, sizeof step_asks);
    step_parts_steps = 0;
    step_worst_ms = 0;
    step_worst_part = -1;
    step_worst_part_ms = 0;
}
