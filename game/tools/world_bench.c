/* Wardlight: what walking through the world costs that is not drawing:
 * making each column from the seed as it comes into sight, the memory the
 * world's blocks come to, and the rules' step there. No screen and no
 * network; the counts (columns, bytes) are any machine's, the times this
 * one's.
 *
 *   world-bench          (built and run by tools/world_bench.sh)
 *
 * The terrain and height of the world are the game's test settings
 * (WARDLIGHT_TEST_TERRAIN=2, WARDLIGHT_TEST_HEIGHT=384). Settings
 * (environment): BENCH_CHUNKS (24), BENCH_SEED (7), BENCH_SPEED (blocks a
 * second, 5: running; a mount or flying is more), BENCH_VIEW (blocks the
 * screen shows round the player, 96: the columns in it are made as the
 * drawing would make them), BENCH_CUT (the memory cut the phone would be
 * at, 0 to 4: memory.c puts far columns away from 1 and sends them to the
 * disk from 2; the view shrinks as it says), BENCH_NIGHT=1, BENCH_SECONDS
 * (how long to walk, 60; the walk goes from a corner along the diagonal and
 * turns back at the far one). Prints the columns made and what each took,
 * the step's parts (prof.c) with its longest step, and the world's bytes
 * in memory at the end and at most. */
#include "../sim.c"
#include "../net.c"
#include "../memory.c"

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

/* The ground's top at x, z, plus one. */
static int ground_at(int x, int z) {
    int y = WY - 2;
    while (y > 1 && !is_solid(block_at(x, y, z))) y--;
    return y + 1;
}

int main(void) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    world_new_default = TERRAIN_FIRST; /* as measured before; WARDLIGHT_TEST_TERRAIN=2 (the game's) for the free geography */
    world_chunks = env_int("BENCH_CHUNKS", 24);
    if (world_chunks < 4 || world_chunks > MAX_CHUNKS) world_chunks = 24;
    world_seed = env_int("BENCH_SEED", 7);
    float speed = (float)env_int("BENCH_SPEED", 5), view = (float)env_int("BENCH_VIEW", 96);
    int cut = env_int("BENCH_CUT", 0), night_on = env_int("BENCH_NIGHT", 0), seconds = env_int("BENCH_SECONDS", 60);
    cut = cut < 0 ? 0 : cut > MEMORY_CUTS ? MEMORY_CUTS : cut;
    if (memory_view_most(cut) > 0 && memory_view_most(cut) < view) view = memory_view_most(cut);

    static Game gm;
    static SharedIo io;
    game_init(&gm);
    game_open_world(&gm, NULL, 0);
    game_place_player(&gm, 0);
    gm.survival = 1;
    night_limit = night_on ? 10 : 0;
    time_lock = night_on ? 0.0f : 0.5f;
    day_time = time_lock;
    spawn_creatures(60);
    Seat* s = game_join(&gm, 100, "walker", &io);
    if (!s) return 1;
    game_for(&gm, s);
    double made_ms = 0, made_most = 0;
    int made = 0, cuts = 0;
    double cut_ms = 0, cut_most = 0; /* putting far columns away (memory.c), once a second */
    size_t bytes_most = 0;
    const float side = (float)WX, from = 24, to = side - 24;
    float along = from, way = 1;
    int steps = seconds * 60, view_chunks = (int)ceilf(view / CHUNK);
    for (int i = -120; i < steps; i++) {
        if (i == 0) {
            step_parts_on = 1;
            char none[16];
            step_parts_line(none, sizeof none, 0); /* from here on */
            made = 0, made_ms = 0, made_most = 0;
        }
        /* Along the diagonal, the body on the ground (as if it climbed what is in the way). */
        if (i >= 0) {
            along += way * speed / 60.0f / 1.41421356f;
            if (along > to) along = to, way = -1;
            if (along < from) along = from, way = 1;
        }
        s->body.x = s->body.z = along;
        /* The columns in sight, as the drawing makes them: each one timed. */
        int pci = (int)(along / CHUNK), pcj = pci;
        for (int ci = pci - view_chunks; ci <= pci + view_chunks; ci++)
            for (int cj = pcj - view_chunks; cj <= pcj + view_chunks; cj++) {
                if (ci < 0 || cj < 0 || ci >= world_chunks || cj >= world_chunks) continue;
                float dx = ci * CHUNK + CHUNK / 2.0f - along, dz = cj * CHUNK + CHUNK / 2.0f - along;
                if (sqrtf(dx * dx + dz * dz) - CHUNK * 0.71f > view || slot_seen(this_dim, ci, cj)->column) continue;
                int grown = dims[0].grown;
                double t = now_ms();
                world_column(ci, cj);
                double took = now_ms() - t;
                if (dims[0].grown > grown) {
                    made++, made_ms += took;
                    if (took > made_most) made_most = took;
                }
            }
        s->body.y = (float)ground_at((int)along, (int)along);
        if (night_on && time_lock >= 0) day_time = time_lock = 0.0f;
        game_step_all(&gm, 1 / 60.0f);
        if (cut >= 1 && i % 60 == 0 && i >= 0) { /* once a second, as the game */
            double t = now_ms();
            memory_cut_rules(cut, view);
            double took = now_ms() - t;
            cut_ms += took, cuts++;
            if (took > cut_most) cut_most = took;
        }
        size_t b = dims_bytes();
        if (b > bytes_most) bytes_most = b;
    }
    char line[2048];
    step_parts_line(line, sizeof line, 0.001);
    int held = 0, packed = 0, on_disk = 0;
    size_t held_bytes = 0, packed_bytes = 0;
    for (int ci = 0; ci < world_chunks; ci++)
        for (int cj = 0; cj < world_chunks; cj++) {
            const Slot* t = slot_seen(&dims[0], ci, cj);
            if (t->column) held_bytes += column_bytes(t->column);
            if (t->packed) packed_bytes += t->packed_size;
            held += t->column != NULL, packed += !t->column && t->packed != NULL, on_disk += !t->column && !t->packed && t->disk.size;
        }
    printf("world-bench: terrain %d, %d high, %dx%d chunks, %.0f blocks a second for %d s, %.0f blocks seen, cut %d, %s\n", world_terrain, WY,
           world_chunks, world_chunks, speed, seconds, view, cut, night_on ? "night" : "day");
    printf("world-bench: %d columns made, %.3f ms each, the longest %.3f; %.2f made a second\n", made, made ? made_ms / made : 0,
           made_most, made / (double)seconds);
    printf("world-bench: %s\n", line);
    if (cuts) printf("world-bench: putting away, once a second: %.3f ms, the longest %.3f\n", cut_ms / cuts, cut_most);
    printf("world-bench: blocks in memory %.1f MB at the end, %.1f MB at most; %d columns held (%.1f KB each), %d put away (%.1f KB each), %d on the disk\n",
           dims_bytes() / 1048576.0, bytes_most / 1048576.0, held, held ? held_bytes / 1024.0 / held : 0, packed,
           packed ? packed_bytes / 1024.0 / packed : 0, on_disk);
    return 0;
}
