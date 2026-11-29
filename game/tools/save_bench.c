/* Wardlight: what saving and opening a world costs. The game saves a
 * changed world every 30 seconds inside a frame (blocks.c), and on
 * leaving; a server does the same between its steps (server.c). No screen,
 * no network; the times are this machine's and its disk's (on the M12 about
 * five times as many, and its flash may take longer to make a file safe,
 * fsync), the bytes any machine's.
 *
 *   save-bench <empty directory>     (built and run by tools/save_bench.sh)
 *
 * Settings (environment): BENCH_CHUNKS (24), BENCH_SEED (7), BENCH_MADE
 * (how many of the world's columns have been near someone, made from the
 * seed: 0 to 100, as a percentage, 25), BENCH_LAMPPOSTS (0), BENCH_PEOPLE
 * (people by each Lamp-post, the society, 0); the terrain and height are
 * the game's test settings (WARDLIGHT_TEST_TERRAIN=2,
 * WARDLIGHT_TEST_HEIGHT=384). Says: the first save (a new file), a save
 * with one block changed, one with a block changed in 50 columns, one with
 * nothing changed but the players, and opening it again (and what touching
 * every made column costs after). */
#include "../sim.c"
#include "../net.c"

static void play_sound(int id, float gain, float pan, float pitch) { (void)id; (void)gain; (void)pan; (void)pitch; }
static int has_sound(int id) { (void)id; return 1; }
static void play_player(int which, float gain) { (void)which; (void)gain; }
static int has_player_sound(int which) { (void)which; return 1; }
static void say_hint(int which, double again) { (void)which; (void)again; }
static double hint_silence(void) { return 1000; }
static void read_note_aloud(int note) { (void)note; }
static int is_phone_note(int note) { (void)note; return 0; }
static int hum_plays(void) { return 0; }

static int env_int(const char* name, int fallback) { return getenv(name) ? atoi(getenv(name)) : fallback; }

static int ground_at(int x, int z) {
    int y = WY - 2;
    while (y > 1 && !is_solid(block_at(x, y, z))) y--;
    return y + 1;
}

static long size_of(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fclose(f);
    return n;
}

/* The least of [runs] saves to path, each after [change] (NULL: nothing
 * but the time). */
static double save_least(const char* path, int runs, void (*change)(int run)) {
    double least = 1e9;
    for (int r = 0; r < runs; r++) {
        if (change) change(r);
        play_seconds += 30;
        double t = now_ms();
        if (!save_world(path)) printf("save-bench: the save failed\n");
        double took = now_ms() - t;
        if (took < least) least = took;
    }
    return least;
}

static int made_ci[MAX_CHUNKS * MAX_CHUNKS], made_cj[MAX_CHUNKS * MAX_CHUNKS], made_n;

static void one_block(int run) {
    int k = (run * 7) % made_n, x = made_ci[k] * CHUNK + 8, z = made_cj[k] * CHUNK + 8;
    set_block(x, ground_at(x, z), z, run & 1 ? STONE : DIRT);
}

static void fifty_blocks(int run) {
    for (int j = 0; j < 50; j++) {
        int k = (run * 50 + j * 13) % made_n, x = made_ci[k] * CHUNK + 4 + j % 8, z = made_cj[k] * CHUNK + 4;
        set_block(x, ground_at(x, z), z, (run + j) & 1 ? STONE : DIRT);
    }
}

/* The same far from everyone, as the society's works put them: each column
 * waits, and the block goes in its journal (world.c, Journal). */
static int ground_far(int x, int z) {
    int y = WY - 1;
    while (y > 0 && block_peek(x, y, z) == AIR) y--;
    return y;
}

static void fifty_far(int run) {
    for (int j = 0; j < 50; j++) {
        int k = (run * 50 + j * 13) % made_n, x = made_ci[k] * CHUNK + 4 + j % 8, z = made_cj[k] * CHUNK + 4;
        world_put_far(x, ground_far(x, z), z, (run + j) & 1 ? DIRT : STONE, 0); /* (not what the scene before left) */
    }
}

int main(int argc, char** argv) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc < 2) return 1;
    world_new_default = TERRAIN_FIRST; /* as measured before; WARDLIGHT_TEST_TERRAIN=2 (the game's) for the free geography */
    static char path[4096];
    snprintf(path, sizeof path, "%s/bench.hpbw", argv[1]);
    world_chunks = env_int("BENCH_CHUNKS", 24);
    if (world_chunks < 4 || world_chunks > MAX_CHUNKS) world_chunks = 24;
    world_seed = env_int("BENCH_SEED", 7);
    int made_pct = env_int("BENCH_MADE", 25), posts = env_int("BENCH_LAMPPOSTS", 0), people_each = env_int("BENCH_PEOPLE", 0);

    static Game gm;
    static SharedIo io;
    game_init(&gm);
    game_open_world(&gm, path, 0); /* no file yet: a new world that saves there */
    game_place_player(&gm, 0);
    gm.survival = 1;
    Seat* s = game_join(&gm, 100, "saver", &io);
    if (!s) return 1;
    game_for(&gm, s);
    /* The columns someone has been near: a share of the world, round the start first. */
    int side = world_chunks, want = side * side * made_pct / 100;
    float cx = side / 2.0f, cz = side / 2.0f;
    static int order[MAX_CHUNKS * MAX_CHUNKS];
    for (int k = 0; k < side * side; k++) order[k] = k;
    for (int a = 1; a < side * side; a++) /* nearest the middle first */
        for (int b = a; b > 0; b--) {
            float da = powf(order[b] / side + 0.5f - cx, 2) + powf(order[b] % side + 0.5f - cz, 2);
            float db = powf(order[b - 1] / side + 0.5f - cx, 2) + powf(order[b - 1] % side + 0.5f - cz, 2);
            if (da >= db) break;
            int t = order[b]; order[b] = order[b - 1]; order[b - 1] = t;
        }
    double make_t = now_ms();
    for (int k = 0; k < want; k++) {
        world_column(order[k] / side, order[k] % side);
        made_ci[made_n] = order[k] / side, made_cj[made_n++] = order[k] % side;
    }
    make_t = now_ms() - make_t;
    if (made_n == 0) made_ci[0] = made_cj[0] = side / 2, made_n = 1, world_column(side / 2, side / 2);
    for (int k = 0; k < posts; k++) {
        int m = (k * 31) % made_n, x = made_ci[m] * CHUNK + 2 + k % 12, z = made_cj[m] * CHUNK + 2 + (k / 12) % 12;
        set_block(x, ground_at(x, z), z, LAMPPOST);
    }
    if (people_each > 0) {
        for (int i = 0; i < 4000; i++) society_step();
        for (int i = 0; i < LAMPPOSTS_MOST; i++)
            for (int k = 0; lamppost_here[i] && k < people_each; k++) soc_arrive(BEACONS + i, 60);
        soc_recount_all();
    }
    for (int i = 0; i < 60; i++) game_step_all(&gm, 1 / 60.0f);
    size_t bytes = dims_bytes();
    printf("save-bench: terrain %d, %d high, %dx%d chunks, %d columns made (%.1f ms each), %.1f MB of blocks, %d lamp-posts, %d people\n",
           world_terrain, WY, side, side, made_n, made_n ? make_t / made_n : 0, bytes / 1048576.0, posts, soc_people_count);

    double t = now_ms();
    int ok = save_world(path);
    double first = now_ms() - t;
    long size = size_of(path);
    printf("save-bench: the first save (a new file): %.1f ms, %.2f MB%s\n", first, size / 1048576.0, ok ? "" : " (FAILED)");
    double one = save_least(path, 5, one_block);
    printf("save-bench: one block changed: %.1f ms (the least of five), the file %.2f MB\n", one, size_of(path) / 1048576.0);
    double fifty = save_least(path, 5, fifty_blocks);
    printf("save-bench: a block in 50 columns: %.1f ms, the file %.2f MB\n", fifty, size_of(path) / 1048576.0);
    dim_pack(&dims[0]); /* every column waiting, as far from everyone */
    double far = save_least(path, 5, fifty_far);
    int awake = 0;
    FOR_SLOTS(&dims[0], ci, cj, s) {
        (void)ci, (void)cj;
        awake += s->column != NULL;
    }
    printf("save-bench: a block in 50 columns far away, in their journals: %.1f ms, the file %.2f MB (%d entries, %d columns in memory)\n", far,
           size_of(path) / 1048576.0, journal_total, awake);
    double none = save_least(path, 5, NULL);
    printf("save-bench: nothing but the time: %.1f ms, the file %.2f MB\n", none, size_of(path) / 1048576.0);

    /* Opened again, as the game opens it. */
    static Game again;
    game_init(&again);
    t = now_ms();
    ok = game_open_world(&again, path, 0);
    double open = now_ms() - t;
    game_place_player(&again, 0);
    t = now_ms();
    for (int k = 0; k < made_n; k++) world_column(made_ci[k], made_cj[k]);
    double touch = now_ms() - t;
    printf("save-bench: opened again: %.1f ms%s; every made column touched after: %.1f ms (%.3f each)\n", open, ok ? "" : " (FAILED)", touch,
           touch / made_n);
    return 0;
}
