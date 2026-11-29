/* Wardlight: what each part of the rules' step costs (prof.c), with no
 * screen and no network: a world, some players walking in it, creatures,
 * Lamp-posts (Candeias) and lit beacons, by day or by night. As
 * draw_bench.sh divides a frame, this divides a step.
 *
 *   step-bench           (built and run by tools/step_bench.sh)
 *
 * Settings (environment): BENCH_PLAYERS (1), BENCH_TOGETHER=1 (all near the
 * start; else spread over the world), BENCH_LAMPPOSTS (0), BENCH_LIT (lit
 * beacons, 0), BENCH_CREATURES (60), BENCH_NIGHT=1 (with night creatures),
 * BENCH_STEPS (1200, 20 s at 60 a second, after 120 to settle),
 * BENCH_CHUNKS (16), BENCH_SEED (7), BENCH_TAP=1 (a sound from a place is
 * also heard by the other players near it, as when hosting: host_sound_at),
 * BENCH_POST_LEVEL (0 to 4: the Lamp-posts' level, 16 to 128 blocks),
 * BENCH_BUILD (how many of the players are in the build mode, 0),
 * BENCH_CAVES=1 (each player starts on the floor of the nearest cave, within
 * 48 blocks, and walks there), BENCH_NO_ZONES=1 (without the zone map, zones.c: every Lamp-post asked),
 * BENCH_LAB (how many go down into the laboratory, made a completed base,
 * 0), BENCH_DAY_SECONDS (time goes on, a day this long, mornings bringing
 * people to the Lamp-posts; else it stands at noon or midnight). A
 * build with -DLAMPPOSTS_MOST may have more Lamp-posts than 1024. Prints one line: the step's parts in
 * ms (those over 0.001), what a step asks of the whole world, and the
 * world's sum (the same settings give the same sum: the measuring changes
 * nothing). */
#include "../sim.c"
#include "../net.c"

static long sounds_heard;
static void play_sound(int id, float gain, float pan, float pitch) { (void)id; (void)gain; (void)pan; (void)pitch; sounds_heard++; }
static int has_sound(int id) { (void)id; return 1; }
static void play_player(int which, float gain) { (void)which; (void)gain; }
static int has_player_sound(int which) { (void)which; return 1; }
static void say_hint(int which, double again) { (void)which; (void)again; }
static double hint_silence(void) { return 1000; }
static void read_note_aloud(int note) { (void)note; }
static int is_phone_note(int note) { (void)note; return 0; }
static int hum_plays(void) { return 0; }

static int env_int(const char* name, int fallback) { return getenv(name) ? atoi(getenv(name)) : fallback; }

/* The ground's top at x, z, plus one (where a block stands on it). */
static int ground_at(int x, int z) {
    int y = WY - 2;
    while (y > 1 && !is_solid(block_at(x, y, z))) y--;
    return y + 1;
}

/* How many of the society's places have anyone. */
static int society_places_lived(void) {
    int n = 0;
    for (int s = 0; s < SOC_PLACES; s++) n += soc_places[s].people > 0;
    return n;
}

/* A cave's floor near x, z (air with ground over it and under it): 1 and
 * where, or 0 if none within [r] blocks. */
static int cave_near(int x0, int z0, int r, float* x, float* y, float* z) {
    for (int d = 0; d <= r; d++)
        for (int dx = -d; dx <= d; dx++)
            for (int dz = -d; dz <= d; dz++) {
                if (abs(dx) != d && abs(dz) != d) continue;
                int bx = x0 + dx, bz = z0 + dz;
                if (bx < 1 || bz < 1 || bx >= WX - 1 || bz >= WZ - 1) continue;
                for (int by = 2; by < WY - 2; by++)
                    if (block_at(bx, by, bz) == AIR && block_at(bx, by + 1, bz) == AIR && is_solid(block_at(bx, by - 1, bz)) &&
                        under_earth(bx + 0.5f, (float)by, bz + 0.5f)) {
                        *x = bx + 0.5f, *y = (float)by, *z = bz + 0.5f;
                        return 1;
                    }
            }
    return 0;
}

/* The steps measured (by name, for callgrind's --toggle-collect=bench_steps). */
__attribute__((noinline)) static void bench_steps(Game* gm, int steps, int night_on) {
    for (int i = 0; i < steps; i++) {
        if (night_on && time_lock >= 0) day_time = time_lock = 0.0f;
        game_step_all(gm, 1 / 60.0f);
    }
}

int main(void) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    world_new_default = TERRAIN_FIRST; /* as measured before; WARDLIGHT_TEST_TERRAIN=2 (the game's) for the free geography */
    int players = env_int("BENCH_PLAYERS", 1), together = env_int("BENCH_TOGETHER", 0);
    int posts = env_int("BENCH_LAMPPOSTS", 0), lit = env_int("BENCH_LIT", 0), creatures_n = env_int("BENCH_CREATURES", 60);
    int night_on = env_int("BENCH_NIGHT", 0), steps = env_int("BENCH_STEPS", 1200);
    if (players < 1) players = 1;
    if (players > MAX_PLAYERS) players = MAX_PLAYERS;
    world_chunks = env_int("BENCH_CHUNKS", 16);
    if (world_chunks < 4 || world_chunks > MAX_CHUNKS) world_chunks = 16;
    world_seed = env_int("BENCH_SEED", 7);

    static Game gm;
    static SharedIo io[MAX_PLAYERS];
    shared_world = players > 1;
    game_init(&gm);
    game_open_world(&gm, NULL, 0);
    game_place_player(&gm, 0);
    game_share(&gm);
    gm.survival = 1;
    night_limit = night_on ? 10 : 0;
    time_lock = night_on ? 0.0f : 0.5f;
    day_time = time_lock;
    spawn_creatures(creatures_n < 0 ? 0 : creatures_n > MAX_CREATURES ? MAX_CREATURES : creatures_n);

    int side = WX;
    Seat* first = NULL;
    int caves = 0; /* players put in a cave (BENCH_CAVES) */
    for (int i = 0; i < players; i++) {
        char name[16];
        snprintf(name, sizeof name, "p%d", i);
        Seat* s = game_join(&gm, 100 + (uint64_t)i, name, &io[i]);
        if (!s) break;
        if (!first) first = s;
        float x = together ? gm.spawn_x + (float)(i % 8) * 2 : 8 + hash3(i, 1, world_seed) % (uint32_t)(side - 16);
        float z = together ? gm.spawn_z + (float)(i / 8) * 2 : 8 + hash3(i, 2, world_seed) % (uint32_t)(side - 16);
        game_for(&gm, s);
        s->body.x = x, s->body.z = z, s->body.y = (float)ground_at((int)x, (int)z);
        float cx, cy, cz;
        if (env_int("BENCH_CAVES", 0) && cave_near((int)x, (int)z, 48, &cx, &cy, &cz)) s->body.x = cx, s->body.y = cy, s->body.z = cz, caves++;
        io[i].move_y = 1; /* each walks, turning slowly: a different circle each */
        io[i].look_rate_yaw = 0.2f + 0.05f * (float)(i % 7);
    }
    if (!first) return 1;
    game_for(&gm, first);
    /* Lamp-posts scattered over the world (their sanctuaries, 16 blocks, and the
     * questions they answer), and some beacons lit. */
    for (int k = 0; k < posts && k < LAMPPOSTS_MOST; k++) {
        int x = 4 + (int)(hash3(k, 3, world_seed) % (uint32_t)(side - 8)), z = 4 + (int)(hash3(k, 4, world_seed) % (uint32_t)(side - 8));
        set_block(x, ground_at(x, z), z, LAMPPOST);
    }
    int post_level = env_int("BENCH_POST_LEVEL", 0);
    for (int i = 0; i < LAMPPOSTS_MOST; i++)
        if (lamppost_here[i]) lamppost_level[i] = post_level < 0 ? 0 : post_level > LAMPPOST_TOP ? LAMPPOST_TOP : post_level;
    wards_changes++;
    for (int k = 0, done = 0; k < BEACONS && done < lit; k++)
        if (beacon_y[k] >= 0) { set_block(beacon_x[k], beacon_y[k], beacon_z[k], BEACON_ON); done++; }

    /* The mods in WARDLIGHT_MODS (a folder of packs, as a world's .mods),
     * their scripts loaded and started as the game does (blocks.c). */
    if (getenv("WARDLIGHT_MODS")) {
        load_mods(NULL);
        scripts_load();
        scripts_start();
    }
    zones_off = env_int("BENCH_NO_ZONES", 0);
    /* Some go down into the laboratory, which is a completed base. */
    int lab_d = -1;
    for (int i = 0, n = env_int("BENCH_LAB", 0); i < MAX_PLAYERS && n > 0 && station_y >= 0; i++)
        if (seats[i].used && seats[i].dim == 0) {
            game_for(&gm, &seats[i]);
            if (lab_go_down(&seats[i])) n--, lab_d = seats[i].dim;
        }
    if (lab_d >= 0) {
        for (int i = 0; i < MAX_PLAYERS; i++)
            if (seats[i].used && seats[i].dim == lab_d) { game_for(&gm, &seats[i]); break; }
        lab_complete();
    }
    game_for(&gm, first);
    /* People living by each Lamp-post (the society, society.c): the first
     * accounts made and the land counted, then they come. */
    int people_each = env_int("BENCH_PEOPLE", 0);
    if (people_each > 0) {
        for (int i = 0; i < 4000; i++) society_step();
        for (int i = 0; i < LAMPPOSTS_MOST; i++)
            for (int k = 0; lamppost_here[i] && k < people_each; k++) soc_arrive(BEACONS + i, 60);
        soc_recount_all();
    }
    /* Campfires by each player (heat spreading round them, laws.c), and a
     * wooden house of 5 x 4 x 5 on fire near the first, the fire spreading
     * as it would if the world let it (laws_fire_spreads). */
    for (int i = 0, n = env_int("BENCH_FIRES", 0); i < MAX_PLAYERS && n > 0; i++) {
        if (!seats[i].used) continue;
        game_for(&gm, &seats[i]);
        for (int k = 0; k < n; k++) {
            int fx = (int)seats[i].body.x + 3 + (k % 4) * 3, fz = (int)seats[i].body.z + 3 + (k / 4) * 3;
            set_block(fx, ground_at(fx, fz), fz, CAMPFIRE);
        }
    }
    game_for(&gm, first);
    int burnt_from = 0;
    if (env_int("BENCH_BLAZE", 0)) {
        laws_fire_spreads = 1;
        int hx = (int)first->body.x + 6, hz = (int)first->body.z + 6, hy = ground_at(hx, hz);
        for (int x = 0; x < 5; x++)
            for (int y = 0; y < 4; y++)
                for (int z = 0; z < 5; z++)
                    if (x == 0 || x == 4 || z == 0 || z == 4 || y == 3) set_block(hx + x, hy + y, hz + z, PLANKS);
        laws_ignite(hx, hy, hz);
        if (env_int("BENCH_BLAZE", 0) >= 2) /* all of it at once: more than LAWS_BLAZE burning, the place never sleeps */
            for (int x = 0; x < 5; x++)
                for (int y = 0; y < 4; y++)
                    for (int z = 0; z < 5; z++)
                        if (x == 0 || x == 4 || z == 0 || z == 4 || y == 3) laws_ignite(hx + x, hy + y, hz + z);
        burnt_from = 1;
    }
    int day_seconds = env_int("BENCH_DAY_SECONDS", 0);
    if (day_seconds >= 10) gm.day_seconds = (float)day_seconds, time_lock = -1;
    if (env_int("BENCH_TAP", 0)) sounds_tap = host_sound_at;
    /* Some open the build mode (where they stand may let them: a sanctuary,
     * the Light's clearing) and fly its camera round. */
    for (int i = 0, n = env_int("BENCH_BUILD", 0); i < MAX_PLAYERS && n > 0; i++)
        if (seats[i].used) { io[i].build_asks = BUILD_ASK_TOGGLE; seats[i].inventory[DRAFT_BOARD] = 1; n--; } /* the board opens it */
    for (int i = 0; i < 120; i++) game_step_all(&gm, 1 / 60.0f); /* settling: the world near them made */
    step_parts_on = 1;
    char line[2048];
    step_parts_line(line, sizeof line, 0); /* from here on */
    sounds_heard = 0;
    double t0 = now_ms();
    bench_steps(&gm, steps, night_on);
    double took = now_ms() - t0;
    step_parts_line(line, sizeof line, 0.001);
    act_in(0); /* what is said of the place is the world's */
    int lampposts = 0, building = 0, labbed = 0, living = 0;
    for (int i = 0; i < MAX_PLAYERS; i++) labbed += seats[i].used && dims[seats[i].dim].kind == DIM_LAB;
    for (int i = 0; i < LAMPPOSTS_MOST; i++) living += lamppost_people[i];
    for (int i = 0; i < MAX_PLAYERS; i++) building += seats[i].used && seats[i].build;
    for (int i = 0; i < LAMPPOSTS_MOST; i++) lampposts += lamppost_here[i];
    int alive = 0, hunting = 0;
    for (int i = 0; i < MAX_NIGHT; i++) alive += night[i].alive, hunting += night[i].alive && night[i].hunting;
    int under = 0;
    for (int i = 0; i < MAX_PLAYERS; i++) under += seats[i].used && under_earth(seats[i].body.x, seats[i].body.y, seats[i].body.z);
    printf("step-bench: %d in the build mode, %d in the laboratory, %d living by Lamp-posts, day %d, %d put in a cave, %d under the earth now\n",
           building, labbed, living, (int)day_count, caves, under);
    printf("step-bench: %d people in the society, %d places with people\n", soc_people_count, society_places_lived());
    if (burnt_from || env_int("BENCH_FIRES", 0)) {
        int hot = 0, burning = 0;
        for (int d = 0; d < MAX_DIMS; d++)
            for (int k = 0; k < heat_in[d].count; k++) hot++, burning += heat_in[d].hot[k].kind == HOT_BURNING;
        printf("step-bench: %d hot spots, %d burning\n", hot, burning);
    }
    printf("step-bench: %d players%s, %d lamp-posts, %d beacons lit, %d creatures, %d night creatures (%d hunting), %s\n",
           seats_used(), together ? " together" : " spread", lampposts, beacons_lit(), creature_count, alive, hunting,
           night_on ? "night" : "day");
    printf("step-bench: %d steps, %.3f ms a step in all, %ld sounds heard (%.2f a step)\n", steps, took / steps, sounds_heard, (double)sounds_heard / steps);
    printf("step-bench: %s\n", line);
    /* What the players and creatures came to (bodies, health, food, warmth, the
     * sky and mist each was in), beside the world's blocks: a change that
     * should only make the step cheaper leaves both the same. */
    uint32_t h = 2166136261u;
#define MIX(v) do { uint32_t m_; memcpy(&m_, &(v), 4); h = (h ^ m_) * 16777619u; } while (0)
    for (int i = 0; i < MAX_PLAYERS; i++) {
        const Seat* s = &seats[i];
        if (!s->used) continue;
        MIX(s->body.x); MIX(s->body.y); MIX(s->body.z); MIX(s->health); MIX(s->food); MIX(s->warmth);
        MIX(s->sheltered); MIX(s->cold_rate); MIX(s->sanctuary); MIX(s->mist);
    }
    for (int i = 0; i < MAX_CREATURES; i++) { MIX(creatures[i].x); MIX(creatures[i].z); MIX(creatures[i].alive); }
    for (int i = 0; i < MAX_NIGHT; i++) { MIX(night[i].x); MIX(night[i].z); MIX(night[i].alive); }
#undef MIX
    uint32_t society = 2166136261u; /* who everyone is and every account (as test_game's society_sum) */
    for (size_t k = 0; k < sizeof people; k++) society = (society ^ ((const uint8_t*)people)[k]) * 16777619u;
    for (size_t k = 0; k < sizeof soc_places; k++) society = (society ^ ((const uint8_t*)soc_places)[k]) * 16777619u;
    printf("step-bench: world sum %08x, players and creatures %08x, society %08x\n", (unsigned)net_world_sum(), (unsigned)h,
           (unsigned)society);
    return 0;
}
