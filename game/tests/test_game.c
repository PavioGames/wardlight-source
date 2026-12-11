/* Wardlight: tests of the game's rules, with no window and no OpenGL.
 *
 * The rules are one translation unit with no drawing in it (sim.c), so this
 * file includes it and calls its functions directly: the world, saves (new and old versions,
 * and broken files), movement, water, crafting, shelters, lamp light and
 * what mods may and may not do. Nothing here draws; tools/headless.c runs
 * the whole game for the rest (see test.sh).
 *
 * Usage: test-game <an empty directory to write in> <the repository's mods/example>
 * Build and run: ../test.sh */
#include "../sim.c"
#include "../net.c"
#include "../restart.c"
#include "../worlds.c"        /* the PC's worlds (the start screen's) */
#include "../world_options.c" /* the choices a world is made with */
#include "../memory.c"
#include "../coletor_model.h" /* the Coletor's body (tools/bbmodel.py), for the drawing (the Arte session's) */

/* What the rules ask to be heard (see sounds.c): counted here, not played. */
static int sounds_played, voices_played, hints_said, notes_read;
static void play_sound(int id, float gain, float pan, float pitch) { (void)id; (void)gain; (void)pan; (void)pitch; sounds_played++; }
static int has_sound(int id) { (void)id; return 0; }
static void play_player(int which, float gain) { (void)which; (void)gain; voices_played++; }
static int has_player_sound(int which) { (void)which; return 0; }
static void say_hint(int which, double again) { (void)which; (void)again; hints_said++; }
static double hint_silence(void) { return 1000; }
static void read_note_aloud(int note) { (void)note; notes_read++; }
static int hum_plays(void) { return 0; }

static int checks, failures;
static const char* current;

#define EXPECT(cond) \
    do { \
        checks++; \
        if (!(cond)) { \
            failures++; \
            printf("FAIL %s (%s:%d): %s\n", current, __FILE__, __LINE__, #cond); \
        } \
    } while (0)

static char tmp_dir[900];

static const char* tmp_path(const char* name) {
    static char path[1024];
    snprintf(path, sizeof path, "%s/%s", tmp_dir, name);
    return path;
}

/* The blocks of the whole world, run-length encoded as versions 1 to 13
 * saved them (malloc'd; the size in *size). */
static uint8_t* encode_world(size_t* size) {
    size_t cells = (size_t)WX * WY * WZ;
    uint8_t* data = malloc(cells * 2);
    if (!data) return NULL;
    *size = 0;
    int run_block = -1, run = 0;
    for (int x = 0; x < WX; x++)
        for (int y = 0; y < WY; y++)
            for (int cj = 0; cj < CHUNKS; cj++) {
                const Column* col = world_column(x / CHUNK, cj);
                for (int k = 0; k < CHUNK; k++) {
                    int b = column_get(col, x % CHUNK, y, k);
                    if (b == run_block && run < 255) { run++; continue; }
                    if (run) { data[(*size)++] = (uint8_t)run; data[(*size)++] = (uint8_t)run_block; }
                    run_block = b;
                    run = 1;
                }
            }
    if (run) { data[(*size)++] = (uint8_t)run; data[(*size)++] = (uint8_t)run_block; }
    return data;
}

/* Every block air, in every column of the place the rules act in. */
static void world_clear(void) { dim_free_blocks(this_dim); }

/* The bytes d's columns of blocks take in memory (their forms apart). */
static size_t columns_bytes(const Dim* d) {
    size_t n = 0;
    for (int ci = 0; ci < MAX_CHUNKS; ci++)
        for (int cj = 0; cj < MAX_CHUNKS; cj++) n += slot_seen(d, ci, cj)->column ? column_bytes(slot_seen(d, ci, cj)->column) : 0;
    return n;
}

/* The lamp light at x, y, z, worked out for its chunk. */
static int light_at_after(int x, int y, int z) {
    chunk_light(x / CHUNK, z / CHUNK);
    return light_at(x, y, z);
}

/* Where the world's save keeps chunk k (chunk i, j at i * chunks + j). */
#define SAVED_PIECE(k) (slot_seen(&dims[0], (int)(k) / dims[0].chunks, (int)(k) % dims[0].chunks)->disk)

/* Whether two columns hold the same cells, however their sections keep them. */
static int columns_same(const Column* a, const Column* b) {
    if (a->sections != b->sections) return 0;
    for (int x = 0; x < CHUNK; x++)
        for (int y = 0; y < a->sections * SECTION; y++)
            for (int z = 0; z < CHUNK; z++)
                if (column_get(a, x, y, z) != column_get(b, x, y, z)) return 0;
    return 1;
}

/* An empty world of 4 x 4 chunks with a stone floor up to y = floor. */
static void flat_world(int floor) {
    dims_reset(); /* only the world, with everyone in it */
    this_dim->kind = DIM_WORLD;
    this_dim->height = WY_BEFORE_28;
    world_shape(TERRAIN_FIRST); /* the first terrain, the sea at 15 */
    world_chunks = 4;
    world_seed = 0;
    world_clear();
    dim_marks_clear(this_dim, 1, 0);
    memset(me->inventory, 0, sizeof me->inventory);
    for (int x = 0; x < WX; x++)
        for (int z = 0; z < WZ; z++)
            for (int y = 0; y <= floor; y++) world_put(x, y, z, STONE);
    count_lamps();
    creative = 0;
    goal_flags = 0;
    play_seconds = done_seconds = 0;
    day_time = 0.3f;
    day_count = 0;
    me->food = MAX_FOOD;
    me->warmth = MAX_WARMTH;
    me->health = 10.0f;
    tools_taken = daily_day = daily_taken[0] = daily_taken[1] = 0;
    world_changed = 0;
}

static uint32_t world_sum(void) {
    uint32_t sum = 2166136261u;
    for (int x = 0; x < WX; x++)
        for (int y = 0; y < WY; y++)
            for (int z = 0; z < WZ; z++) sum = (sum ^ block_at(x, y, z)) * 16777619u;
    return sum;
}

/* ---- Ids kept in save files ------------------------------------------- */

/* Saves keep these numbers: a block or item may be added at the end, but
 * one that changes number breaks every saved world. */
_Static_assert(AIR == 0 && GRASS == 1 && DIRT == 2 && STONE == 3 && SAND == 4 && WOOD == 5 && LEAVES == 6 &&
               WATER == 7 && PLANKS == 8 && STONE_BRICKS == 9 && BRICKS == 10 && GLASS == 11 && ROOF == 12 &&
               PLASTER == 13 && LAMP == 14 && BEACON_OFF == 15 && BEACON_ON == 16 && SHADE == 17 && KILN == 18 &&
               STOVE == 19 && CAMPFIRE == 20, "block ids are in save files: only add to the end");
_Static_assert(STICK == 64 && FLINT == 65 && KNIFE == 66 && SAW == 67 && AXE == 68 && PICK == 69 && BERRIES == 70 &&
               RAW_MEAT == 71 && COOKED_MEAT == 72 && FRIED_MEAT == 73 && FAT == 74 && HIDE == 75 && WOOL == 76 &&
               COAT == 77, "item ids are in save files: only add to the end");
_Static_assert(sizeof(SaveHeader) == 64 && sizeof(SurvivalSave) == 368 && SURVIVAL_BEFORE_38 == 304 && THING_TYPES == 128 && THINGS_BEFORE_38 == 96 && WY_BEFORE_28 == 48 && SECTION == 16 && WY_MOST % SECTION == 0 && CHUNK == 16,
               "the save layout: a change needs a new SAVE_VERSION that still reads the old ones");
_Static_assert(sizeof(Piece) == 16 && sizeof(SaveRoot) == 144 && offsetof(SaveRoot, header) == 16 &&
               offsetof(SaveRoot, index) == 80 && offsetof(SaveRoot, places) == 120 && offsetof(SaveRoot, hash) == 136 &&
               SAVE_ROOT_14 == 128 && sizeof(SavedPlace) == 32 && SAVE_PIECES_AT == 12288,
               "the save layout: a change needs a new SAVE_VERSION that still reads the old ones");

/* ---- The world -------------------------------------------------------- */

/* The world saved with its one player standing as p, and loaded with where
 * they stood put in p. */
static int save_as(const char* path, const Player* p) {
    seats[0].body = *p;
    return save_world(path);
}
static int load_into(const char* path, Player* p) {
    if (!load_world(path)) return 0;
    *p = seats[0].body;
    return 1;
}

static void test_generation(void) {
    current = "generation";
    world_chunks = 8;
    world_seed = 7;
    generate_world();
    uint32_t first = world_sum();
    int water_above = 0, unknown = 0, empty_columns = 0, water = 0;
    for (int x = 0; x < WX; x++)
        for (int z = 0; z < WZ; z++) {
            int solid = 0;
            for (int y = 0; y < WY; y++) {
                int b = block_at(x, y, z);
                if (b >= BLOCK_TYPES) unknown++;
                if (b == WATER) water++;
                if (b == WATER && y > WATER_LEVEL) water_above++;
                if (is_solid(b)) solid = 1;
            }
            if (!solid) empty_columns++;
        }
    EXPECT(unknown == 0);
    EXPECT(water_above == 0);
    EXPECT(empty_columns == 0);
    EXPECT(water > 0); /* this seed has a sea: the water tests of the headless run rely on worlds having one */

    /* The same seed makes the same world, another seed another world. */
    world_clear();
    generate_world();
    EXPECT(world_sum() == first);
    world_seed = 8;
    generate_world();
    EXPECT(world_sum() != first);
}

/* The world of [side] chunks made whole at once from the seed, as the game
 * made it before its columns were made one at a time: every column first,
 * then the trees one after another, each writing over what is there. What
 * column_from_seed makes is held to this. cells: [(x * WY + y) * W + z]. */
static void whole_world_from_seed(int side, uint8_t* cells) {
    int w = side * CHUNK;
    int* heights = malloc((size_t)w * w * sizeof *heights);
#define CELL(x, y, z) cells[((size_t)(x) * WY + (y)) * w + (z)]
    for (int x = 0; x < w; x++)
        for (int z = 0; z < w; z++) {
            float hills = fbm(x / 40.0f, z / 40.0f, SEEDED(1));
            float detail = fbm(x / 12.0f, z / 12.0f, SEEDED(9));
            int h = (int)(2 + hills * 34 + detail * 3);
            if (h > WY - 10) h = WY - 10;
            heights[x * w + z] = h;
            for (int y = 0; y < WY; y++) {
                int b = AIR;
                if (y <= h) {
                    if (y < h - 3) b = STONE;
                    else if (h <= WATER_LEVEL + 1) b = SAND;
                    else b = y == h ? GRASS : DIRT;
                } else if (y <= WATER_LEVEL) {
                    b = WATER;
                }
                CELL(x, y, z) = (uint8_t)b;
            }
        }
    /* The caves, all of the world's at once (cave_system, world.c): every
     * worm point of every region carved where it reaches, as a column does. */
    int reach = CAVE_REACH;
    for (int rx = (int)floorf(-reach / (float)CAVE_REGION); rx <= (w + reach) / CAVE_REGION; rx++)
        for (int rz = (int)floorf(-reach / (float)CAVE_REGION); rz <= (w + reach) / CAVE_REGION; rz++) {
            const CaveSystem* c = cave_system(rx, rz);
            for (int k = 0; k < c->count; k++) {
                const CavePoint* p = &c->p[k];
                int rb = (p->r >> 4) + 1, bx = p->x >> 4, by = p->y >> 4, bz = p->z >> 4;
                for (int x = bx - rb; x <= bx + rb; x++)
                    for (int z = bz - rb; z <= bz + rb; z++)
                        for (int y = by - rb; y <= by + rb; y++) {
                            if (x < 0 || z < 0 || x >= w || z >= w || y < 2 || y >= WY - 3) continue;
                            int dx = x * 16 + 8 - p->x, dy = (y * 16 + 8 - p->y) * 4 / 3, dz = z * 16 + 8 - p->z;
                            if (dx * dx + dy * dy + dz * dz > p->r * p->r) continue;
                            int b = CELL(x, y, z);
                            if (b != STONE && b != DIRT && b != SAND && !(b == GRASS && p->mouth)) continue;
                            if (CELL(x, y + 1, z) == WATER || CELL(x, y + 2, z) == WATER || CELL(x, y + 3, z) == WATER) continue;
                            CELL(x, y, z) = AIR;
                        }
            }
        }
    /* The ores: stone with air beside it in its own column of the world is a cave's wall. */
    for (int x = 0; x < w; x++)
        for (int z = 0; z < w; z++)
            for (int y = 2; y < WY - 1; y++) {
                if (CELL(x, y, z) != STONE) continue;
                int i = x % CHUNK, k = z % CHUNK;
                int wall = CELL(x, y + 1, z) == AIR || CELL(x, y - 1, z) == AIR || (i > 0 && CELL(x - 1, y, z) == AIR) ||
                           (i < CHUNK - 1 && CELL(x + 1, y, z) == AIR) || (k > 0 && CELL(x, y, z - 1) == AIR) ||
                           (k < CHUNK - 1 && CELL(x, y, z + 1) == AIR);
                uint32_t h = hash3(x, y ^ SEEDED(31), z) % 10000;
                int coal = wall ? 240 : 40, lume = y < 14 && wall ? 60 : 0;
                if (h < (uint32_t)lume) CELL(x, y, z) = LUME;
                else if (h < (uint32_t)(lume + coal)) CELL(x, y, z) = COAL_STONE;
            }
    for (int x = 2; x < w - 2; x++)
        for (int z = 2; z < w - 2; z++) {
            int ground = heights[x * w + z];
            if (CELL(x, ground, z) != GRASS || hash3(x, SEEDED(3), z) % 61 != 0) continue;
            int height = 4 + (int)(rand01(x, SEEDED(7), z) * 2);
            for (int dy = -2; dy <= 2; dy++)
                for (int dx = -2; dx <= 2; dx++)
                    for (int dz = -2; dz <= 2; dz++) {
                        int y = ground + height + dy;
                        int r = abs(dx) + abs(dz) + (dy > 0 ? dy * 2 : 0);
                        if (r > 3 || (r == 3 && rand01(x + dx, y, z + dz) < 0.5f)) continue;
                        int wx = x + dx, wz = z + dz;
                        if (wx < 0 || wz < 0 || wx >= w || wz >= w || y >= WY) continue;
                        if (CELL(wx, y, wz) == AIR) CELL(wx, y, wz) = LEAVES;
                    }
            for (int dy = 1; dy <= height && ground + dy < WY; dy++) CELL(x, ground + dy, z) = WOOD;
        }
    free(heights);
}

/* How many blocks of the world differ from cells (whole_world_from_seed). */
static int differs_from_whole(const uint8_t* cells) {
    int w = WX, wrong = 0;
    for (int x = 0; x < w; x++)
        for (int y = 0; y < WY; y++)
            for (int z = 0; z < w; z++) wrong += block_at(x, y, z) != CELL(x, y, z);
    return wrong;
}

/* A column is made from the seed when something first touches it, and
 * comes out as it would have with the whole world made at once, whatever
 * the order they are touched in. */
static void test_columns_from_seed(void) {
    current = "columns from the seed";
    static const int sides[3] = {8, 5, 24}, seeds[3] = {7, 123456, 31};
    for (int t = 0; t < 3; t++) {
        dims_reset();
        world_chunks = sides[t];
        world_seed = seeds[t];
        int w = WX, trees = 0, over_edges = 0;
        uint8_t* cells = malloc((size_t)w * WY * w);
        EXPECT(cells != NULL);
        if (!cells) return;
        whole_world_from_seed(sides[t], cells);
        generate_world();
        EXPECT(dim_columns_made(&dims[0]) == 0 && dim_block_bytes(&dims[0]) == 0);
        /* Looked at as a whole, nothing of it is made. */
        uint32_t sum = 2166136261u;
        for (int x = 0; x < w; x++)
            for (int y = 0; y < WY; y++)
                for (int z = 0; z < w; z++) sum = (sum ^ CELL(x, y, z)) * 16777619u;
        count_lamps();
        EXPECT(net_world_sum() == sum && dim_columns_made(&dims[0]) == 0 && dims[0].grown == 0);
        /* One block read: its column, and no other. */
        EXPECT(block_at(w / 2, 20, w / 2) == CELL(w / 2, 20, w / 2) && dim_columns_made(&dims[0]) == 1 && dims[0].grown == 1);
        /* What is in memory of it: its sections that are not all one block (the air above, the stone deep under, none). */
        EXPECT(dim_block_bytes(&dims[0]) == columns_bytes(&dims[0]) && columns_bytes(&dims[0]) < sizeof(Column) + COLUMN_CELLS_OLD);
        /* The others, far ones first and in no order of place. */
        int n = sides[t] * sides[t];
        for (int k = 0; k < n; k++) {
            int c = (int)(((unsigned)k * 7919u + 13u) % (unsigned)n); /* 7919 is prime to each n here */
            (void)block_at(c / sides[t] * CHUNK + 3, 1, c % sides[t] * CHUNK + 3);
        }
        EXPECT(dim_columns_made(&dims[0]) == n && dims[0].grown == n);
        EXPECT(differs_from_whole(cells) == 0);
        /* There are trees, and some reach into the column beside theirs: what the test is for. */
        for (int x = 0; x < w; x++)
            for (int z = 0; z < w; z++)
                for (int y = 1; y < WY; y++) {
                    if (CELL(x, y, z) != WOOD || CELL(x, y - 1, z) == WOOD) continue;
                    trees++;
                    over_edges += x % CHUNK < 2 || x % CHUNK >= CHUNK - 2 || z % CHUNK < 2 || z % CHUNK >= CHUNK - 2;
                }
        EXPECT(trees > 10 && over_edges > 2);
        /* Made again from nothing, column by column the other way round: the same world. */
        generate_world();
        for (int k = n - 1; k >= 0; k--) (void)block_at(k / sides[t] * CHUNK, 0, k % sides[t] * CHUNK);
        EXPECT(differs_from_whole(cells) == 0 && net_world_sum() == sum);
        if (t == 2) {
            /* What making a world costs now, and cost before. */
            double start = now_ms();
            whole_world_from_seed(sides[t], cells);
            double whole_ms = now_ms() - start;
            generate_world();
            start = now_ms();
            for (int k = 0; k < n; k++) (void)block_at(k / sides[t] * CHUNK, 0, k % sides[t] * CHUNK);
            double each_ms = (now_ms() - start) / n;
            printf("  a world of 24 x 24 chunks: %.0f ms made whole, %.2f ms for each column made by itself (%.0f ms for all)\n", whole_ms,
                   each_ms, each_ms * n);
        }
        free(cells);
    }
#undef CELL
    world_clear();
    world_chunks = 8;
}

static void test_block_at(void) {
    current = "block_at";
    flat_world(3);
    EXPECT(block_at(5, 3, 5) == STONE);
    EXPECT(block_at(5, 4, 5) == AIR);
    EXPECT(block_at(5, -1, 5) == STONE); /* below the world is solid */
    EXPECT(block_at(-1, 2, 5) == AIR);
    EXPECT(block_at(5, 2, WZ) == AIR);
    EXPECT(block_at(5, WY, 5) == AIR);
    /* Outside the world's current side nothing is held, and nothing is written there. */
    EXPECT(block_at(WX, 2, 0) == AIR && slot_seen(this_dim, WX / CHUNK, 0) == &slot_none);
    world_put(WX, 2, 1, STONE);
    EXPECT(block_at(WX, 2, 1) == AIR && column_get(world_column(WX / CHUNK, 0), 0, 2, 1) == AIR && slot_seen(this_dim, WX / CHUNK, 0) == &slot_none);
    world_put(5, WY, 5, STONE); /* nor above the world or below it */
    world_put(5, -1, 5, STONE);
    world_put(-1, 2, 5, STONE);
    EXPECT(block_at(5, WY - 1, 5) == AIR && block_at(5, 0, 5) == STONE);
}

static void test_set_block(void) {
    current = "set_block";
    flat_world(3);
    set_block(20, 4, 20, PLANKS);
    EXPECT(block_at(20, 4, 20) == PLANKS);
    EXPECT(world_changed == 1);
    EXPECT(slot_seen(this_dim, 1, 1)->dirty == 2);
    EXPECT(slot_seen(this_dim, 0, 1)->dirty == 0 && slot_seen(this_dim, 2, 1)->dirty == 0);

    /* On a chunk's edge the neighbour is meshed again too. */
    dim_marks_clear(this_dim, 1, 0);
    set_block(16, 4, 20, PLANKS);
    EXPECT(slot_seen(this_dim, 1, 1)->dirty == 2 && slot_seen(this_dim, 0, 1)->dirty == 2);
    EXPECT(slot_seen(this_dim, 1, 0)->dirty == 0);

    /* A lamp is counted, and its light reaches the chunks around. */
    dim_marks_clear(this_dim, 1, 0);
    set_block(24, 4, 24, LAMP);
    EXPECT(slot_seen(this_dim, 1, 1)->lamps == 1);
    EXPECT(slot_seen(this_dim, 0, 0)->dirty == 1 && slot_seen(this_dim, 2, 2)->dirty == 1 && slot_seen(this_dim, 1, 1)->dirty == 2);
    EXPECT(slot_seen(this_dim, 3, 3)->dirty == 0);
    set_block(24, 4, 24, AIR);
    EXPECT(slot_seen(this_dim, 1, 1)->lamps == 0);

    /* Outside the world nothing happens. */
    world_changed = 0;
    set_block(-1, 4, 0, STONE);
    set_block(0, WY, 0, STONE);
    set_block(WX, 4, 0, STONE);
    EXPECT(world_changed == 0);
}

/* ---- The player ------------------------------------------------------- */

static void test_movement(void) {
    current = "movement";
    flat_world(3);
    Player p = {20.5f, 8.0f, 20.5f, 0, 0, 0, 0};
    EXPECT(!collides(p.x, p.y, p.z));
    EXPECT(collides(p.x, 3.5f, p.z));

    /* Falls to the floor and stands on it. */
    move_player(&p, 0, -10.0f, 0);
    EXPECT(p.on_ground == 1);
    EXPECT(fabsf(p.y - 4.0f) < 0.26f && p.y >= 4.0f);

    /* A wall stops a fast move instead of being passed through. */
    for (int y = 4; y < 8; y++)
        for (int z = 18; z <= 22; z++) world_put(24, y, z, STONE);
    p.y = 4.0f;
    move_player(&p, 9.0f, 0, 0);
    EXPECT(p.x < 24.0f - PLAYER_HALF + 0.01f);
    EXPECT(p.x > 23.0f);

    /* A campfire is walked over, not into. */
    flat_world(3);
    world_put(21, 4, 20, CAMPFIRE);
    EXPECT(collides(21.5f, 4.0f, 20.5f));
    EXPECT(!collides(21.5f, 4.0f + CAMPFIRE_HEIGHT, 20.5f));

    /* The edge of the world is a wall. */
    EXPECT(collides(0.2f, 8.0f, 20.5f));
    EXPECT(collides(WX - 0.2f, 8.0f, 20.5f));
}

static void test_raycast(void) {
    current = "raycast";
    flat_world(3);
    Player p = {20.5f, 4.0f, 20.5f, 0, 0, -1.5f, 1}; /* looking down */
    int hit[3], before[3];
    EXPECT(raycast(&p, hit, before));
    EXPECT(hit[0] == 20 && hit[1] == 3 && hit[2] == 20);
    EXPECT(before[0] == 20 && before[1] == 4 && before[2] == 20);

    /* Water is looked through: the block under it is the one hit. */
    world_put(20, 4, 20, WATER);
    EXPECT(raycast(&p, hit, before) && hit[1] == 3);

    /* Ahead (yaw 0 looks towards -z): a wall within reach, then one too far. */
    world_put(20, 4, 20, AIR);
    p.pitch = 0;
    world_put(20, 5, 17, BRICKS);
    EXPECT(raycast(&p, hit, before));
    EXPECT(hit[0] == 20 && hit[1] == 5 && hit[2] == 17 && before[2] == 18);
    world_put(20, 5, 17, AIR);
    world_put(20, 5, 10, BRICKS);
    EXPECT(!raycast(&p, hit, before));
}

/* ---- Water ------------------------------------------------------------ */

static void test_flood(void) {
    current = "flood";
    flat_world(WATER_LEVEL);
    /* A pool, a one-block bank, then a dry pit two deep. */
    for (int x = 10; x < 14; x++)
        for (int z = 10; z < 14; z++) world_put(x, WATER_LEVEL, z, WATER);
    world_put(15, WATER_LEVEL, 11, AIR);
    world_put(15, WATER_LEVEL - 1, 11, AIR);
    /* Digging the bank lets the water into the gap and down the pit. */
    world_put(14, WATER_LEVEL, 11, AIR);
    flood_from(14, WATER_LEVEL, 11);
    EXPECT(block_at(14, WATER_LEVEL, 11) == WATER);
    EXPECT(block_at(15, WATER_LEVEL, 11) == WATER);
    EXPECT(block_at(15, WATER_LEVEL - 1, 11) == WATER);

    /* Away from water, or above the sea, a gap stays dry. */
    world_put(30, WATER_LEVEL, 30, AIR);
    flood_from(30, WATER_LEVEL, 30);
    EXPECT(block_at(30, WATER_LEVEL, 30) == AIR);
    world_put(9, WATER_LEVEL + 1, 11, AIR);
    world_put(10, WATER_LEVEL + 1, 11, WATER); /* water a mod put above the sea does not spread */
    flood_from(9, WATER_LEVEL + 1, 11);
    EXPECT(block_at(9, WATER_LEVEL + 1, 11) == AIR);

    /* A huge hole takes FLOOD_MAX cells and no more. */
    flat_world(WATER_LEVEL - 1);
    world_put(0, WATER_LEVEL, 0, WATER);
    flood_from(1, WATER_LEVEL, 0);
    int water = 0;
    for (int x = 0; x < WX; x++)
        for (int z = 0; z < WZ; z++) water += block_at(x, WATER_LEVEL, z) == WATER;
    EXPECT(water == FLOOD_MAX + 1);
}

/* ---- The inventory and recipes ---------------------------------------- */

static void test_inventory(void) {
    current = "inventory";
    flat_world(3);
    EXPECT(give(STICK, 3) == 3 && me->inventory[STICK] == 3);
    /* The bag: STACK of a thing, BAG_KINDS things; what does not fit is said. */
    int full_before = me->bag_full_events;
    EXPECT(give(STICK, 500) == STACK - 3 && me->inventory[STICK] == STACK && me->bag_full_events == full_before + 1);
    give(DIRT, 1);
    for (int t = ITEM_BASE + 1; t < ITEM_END; t++) give(t, 1);
    for (int t = DIRT; bag_kinds() < BAG_KINDS; t++) give(t, 1);
    EXPECT(bag_kinds() == BAG_KINDS && room_for(CHEST) == 0 && give(CHEST, 1) == 0 && room_for(STICK) == 0);
    EXPECT(room_for(DIRT) == STACK - 1); /* more of a thing carried still fits */
    creative = 1;
    EXPECT(room_for(CHEST) > 0); /* creative worlds have no limit */
    creative = 0;
    memset(me->inventory, 0, sizeof me->inventory);

    /* Chests: keep up to CHEST_KINDS things, STACK of each; the base's chests
     * count for recipes, the bag first when the player asks for that. */
    reset_chests();
    world_put(10, 4, 10, CHEST);
    EXPECT(chest_placed(10, 4, 10));
    int ci = chest_at(10, 4, 10);
    EXPECT(ci >= 0);
    me->inventory[PLANKS] = 10;
    EXPECT(chest_move(ci, PLANKS, 6) == 6 && me->inventory[PLANKS] == 4 && chests[ci].count[PLANKS] == 6);
    EXPECT(base_count(PLANKS, 10.5f, 5, 12.5f) == 10 && base_count(PLANKS, 40, 5, 40) == 4);
    { /* the chests found once (each step, for the screen) count the same */
        int in[MAX_CHESTS], far_off[MAX_CHESTS], count = base_chests(10.5f, 5, 12.5f, in), none = base_chests(40, 5, 40, far_off);
        EXPECT(count == 1 && in[0] == ci && none == 0);
        for (int t = 0; t < THING_TYPES + 2; t++) EXPECT(base_count_in(t, in, count) == base_count(t, 10.5f, 5, 12.5f));
        EXPECT(base_count_in(PLANKS, far_off, none) == 4);
    }
    me->craft_bag_first = 1;
    EXPECT(take_from_base(PLANKS, 7, 10.5f, 5, 12.5f) == 7 && me->inventory[PLANKS] == 0 && chests[ci].count[PLANKS] == 3);
    me->craft_bag_first = 0;
    EXPECT(!chest_can_break(10, 4, 10)); /* not empty */
    EXPECT(chest_move(ci, PLANKS, -10) == 3 && me->inventory[PLANKS] == 3 && chest_empty(&chests[ci]));
    EXPECT(chest_can_break(10, 4, 10));
    /* By default the chests go first, and what is taken from them never
     * passes through the bag: 2 carried and 18 stored make 20, the 2 stay. */
    me->inventory[STONE] = 2;
    chests[ci].count[STONE] = 18;
    EXPECT(base_count(STONE, 10.5f, 5, 12.5f) == 20);
    EXPECT(take_from_base(STONE, 18, 10.5f, 5, 12.5f) == 18 && me->inventory[STONE] == 2 && chests[ci].count[STONE] == 0);
    chests[ci].count[STONE] = 5;
    EXPECT(take_from_base(STONE, 6, 10.5f, 5, 12.5f) == 6 && me->inventory[STONE] == 1 && chests[ci].count[STONE] == 0);
    me->inventory[STONE] = 0;
    for (int t = 1; t <= CHEST_KINDS; t++) chests[ci].count[t] = 1;
    me->inventory[COAT] = 1;
    EXPECT(chest_move(ci, COAT, 1) == 0 && me->inventory[COAT] == 1); /* a full chest */
    chest_broken(10, 4, 10);
    EXPECT(chest_at(10, 4, 10) < 0);
    reset_chests();
    memset(me->inventory, 0, sizeof me->inventory);

    EXPECT(drop_for(GRASS) == DIRT && drop_for(STONE) == STONE && drop_for(WATER) == AIR && drop_for(AIR) == AIR);
    EXPECT(food_value(STICK) == 0 && food_value(BERRIES) > 0);
    EXPECT(food_value(FRIED_MEAT) > food_value(COOKED_MEAT) && food_value(COOKED_MEAT) > food_value(RAW_MEAT));
    /* An egg is cooked at a campfire, and cooked it fills more. */
    EXPECT(food_value(COOKED_EGG) > food_value(EGG) && food_value(EGG) > 0);
    int egg_at = -1;
    for (int r = 0; r < UI_RECIPES; r++)
        if (palette[ui_recipes[r].output] == COOKED_EGG) egg_at = r;
    EXPECT(egg_at >= 0 && palette[ui_recipes[egg_at].station] == CAMPFIRE && palette[ui_recipes[egg_at].input[0]] == EGG &&
           ui_recipes[egg_at].amount[0] == 1);

    /* Stone needs a pickaxe; wood comes down by hand, faster with an axe. */
    memset(me->inventory, 0, sizeof me->inventory);
    int tool;
    EXPECT(blows_for(STONE, &tool) == 0 && tool == PICK);
    int by_hand = blows_for(WOOD, &tool);
    EXPECT(by_hand > 1);
    EXPECT(blows_for(SHADE, &tool) > 0); /* the other side: a shelter with bare hands */
    EXPECT(blows_for(DIRT, &tool) > 1 && blows_for(LEAVES, &tool) > 1); /* nothing breaks at a touch */
    me->inventory[PICK] = me->inventory[AXE] = 1;
    EXPECT(blows_for(STONE, &tool) > 0 && blows_for(WOOD, &tool) < by_hand);
    creative = 1;
    memset(me->inventory, 0, sizeof me->inventory);
    EXPECT(blows_for(STONE, &tool) == 1);
    creative = 0;
}

static void test_craft(void) {
    current = "craft";
    flat_world(3);
    uint8_t wood = (uint8_t)palette_index(WOOD), planks = (uint8_t)palette_index(PLANKS);
    uint8_t knife = (uint8_t)palette_index(KNIFE), sand = (uint8_t)palette_index(SAND);
    uint8_t glass = (uint8_t)palette_index(GLASS), kiln = (uint8_t)palette_index(KILN);
    uint8_t bench = (uint8_t)palette_index(WORKBENCH), stick = (uint8_t)palette_index(STICK), flint = (uint8_t)palette_index(FLINT);
    /* By hand, anywhere: 1 stick and 1 flint -> a knife. */
    const uint8_t blade[8] = {stick, 1, flint, 1, knife, 1, 255, 255};
    me->inventory[STICK] = me->inventory[FLINT] = 1;
    EXPECT(craft(blade, 0, 0, 0, 0) && me->inventory[KNIFE] == 1 && !me->inventory[STICK] && !me->inventory[FLINT]);
    /* 1 wood -> 1 planks, with a knife, at a workbench. */
    const uint8_t board[8] = {wood, 1, 255, 0, planks, 1, bench, knife};
    me->inventory[KNIFE] = 0;
    EXPECT(!craft(board, SURVIVAL_NEAR_WORKBENCH, 0, 0, 0)); /* nothing carried */
    me->inventory[WOOD] = 2;
    EXPECT(!craft(board, SURVIVAL_NEAR_WORKBENCH, 0, 0, 0)); /* no knife */
    me->inventory[KNIFE] = 1;
    EXPECT(!craft(board, 0, 0, 0, 0) && !craft(board, SURVIVAL_NEAR_KILN, 0, 0, 0)); /* no workbench near */
    const uint8_t board_by_hand[8] = {wood, 1, 255, 0, planks, 1, 255, knife};
    EXPECT(!craft(board_by_hand, SURVIVAL_NEAR_WORKBENCH, 0, 0, 0)); /* the same, said to need none: not a recipe */
    EXPECT(me->inventory[WOOD] == 2 && me->inventory[PLANKS] == 0);
    EXPECT(craft(board, SURVIVAL_NEAR_WORKBENCH, 0, 0, 0));
    EXPECT(me->inventory[WOOD] == 1 && me->inventory[PLANKS] == 1 && me->inventory[KNIFE] == 1);

    /* 1 sand -> 1 glass, near a kiln; and nothing made up, even there. */
    const uint8_t pane[8] = {sand, 1, 255, 0, glass, 1, kiln, 255};
    const uint8_t cheap_pane[8] = {sand, 1, 255, 0, glass, 3, kiln, 255};
    me->inventory[SAND] = 2;
    EXPECT(!craft(pane, 0, 0, 0, 0));
    EXPECT(!craft(pane, SURVIVAL_NEAR_STOVE | SURVIVAL_NEAR_WORKBENCH, 0, 0, 0));
    EXPECT(!craft(cheap_pane, SURVIVAL_NEAR_KILN, 0, 0, 0));
    EXPECT(craft(pane, SURVIVAL_NEAR_KILN, 0, 0, 0));
    EXPECT(me->inventory[SAND] == 1 && me->inventory[GLASS] == 1);
    EXPECT(craft(pane, SURVIVAL_NEAR_KILN, 0, 0, 0));
    EXPECT(!craft(pane, SURVIVAL_NEAR_KILN, 0, 0, 0)); /* no sand left */

    /* Requests the app could never send are refused, not followed. */
    const uint8_t nothing[8] = {255, 0, 255, 0, planks, 1, 255, 255};
    const uint8_t loop[8] = {wood, 1, 255, 0, wood, 2, 255, 255};
    const uint8_t outside[8] = {200, 1, 255, 0, planks, 1, 255, 255};
    const uint8_t free_things[8] = {wood, 0, 255, 0, planks, 9, 255, 255};
    EXPECT(!craft(nothing, 0, 0, 0, 0) && !craft(loop, 0, 0, 0, 0) && !craft(outside, 0, 0, 0, 0) && !craft(free_things, 0, 0, 0, 0));
    me->inventory[PLANKS] = MAX_CARRIED;
    EXPECT(!craft(board, SURVIVAL_NEAR_WORKBENCH, 0, 0, 0)); /* no room */
    EXPECT(me->inventory[WOOD] == 1);
    memset(me->inventory, 0, sizeof me->inventory);

    /* The workstation the player stands by. */
    EXPECT(stations_near(20.5f, 4.0f, 20.5f) == 0);
    world_put(22, 4, 20, KILN);
    world_put(20, 4, 18, CAMPFIRE);
    world_put(18, 5, 21, WORKBENCH);
    EXPECT(stations_near(20.5f, 4.0f, 20.5f) == (SURVIVAL_NEAR_KILN | SURVIVAL_NEAR_CAMPFIRE | SURVIVAL_NEAR_WORKBENCH));
    EXPECT(stations_near(40.5f, 4.0f, 40.5f) == 0);
    EXPECT(station_place_of(WORKBENCH) == STATION_PLACE_WORKBENCH && station_place_of(KILN) == STATION_PLACE_KILN &&
           station_place_of(CHEST) == -1 && station_place_of(LAB_BENCH_ON) == -1);
}

/* The bag makes only what needs no tool and no fire; everything else is
 * made at its workstation. */
static void test_hand_recipes(void) {
    current = "recipes by hand";
    int by_hand = 0;
    for (int r = 0; r < UI_RECIPES; r++) {
        const UiRecipe* u = &ui_recipes[r];
        if (u->station >= 0 || u->machine) continue;
        by_hand++;
        EXPECT(u->tool < 0);
        int out = palette[u->output];
        EXPECT(out == KNIFE || out == PICK || out == AXE || out == CAMPFIRE || out == WORKBENCH);
    }
    EXPECT(by_hand == 5);
}

/* Every recipe the game ships with can be made by a player who carries its
 * inputs, and names only things that exist. */
static void test_shipped_recipes(void) {
    current = "shipped recipes";
    for (int r = 0; r < UI_RECIPES; r++) {
        flat_world(3);
        const UiRecipe* u = &ui_recipes[r];
        uint8_t c[8] = {(uint8_t)u->input[0], (uint8_t)u->amount[0],
                        u->input[1] < 0 ? 255 : (uint8_t)u->input[1], (uint8_t)u->amount[1],
                        (uint8_t)u->output, (uint8_t)u->count,
                        u->machine ? LAB_MACHINE_STATION : u->station < 0 ? 255 : (uint8_t)u->station,
                        u->tool < 0 ? 255 : (uint8_t)u->tool};
        me->notes_read = u->note >= 0 ? 1u << u->note : 0; /* a laboratory's: its note read, at its machine */
        me->inventory[palette[c[0]]] = c[1];
        if (c[2] != 255) me->inventory[palette[c[2]]] = c[3];
        if (c[7] != 255) me->inventory[palette[c[7]]] = 1;
        int far = u->station >= 0 || u->machine ? craft(c, 0, 0, 0, 0) : 0; /* far from its workstation: nothing */
        EXPECT(!far);
        int made = craft(c, SURVIVAL_NEAR_KILN | SURVIVAL_NEAR_STOVE | SURVIVAL_NEAR_CAMPFIRE | SURVIVAL_NEAR_LAB | SURVIVAL_NEAR_WORKBENCH, 0, 0, 0);
        EXPECT(made);
        if (!made) printf("  recipe %d\n", r);
    }
    me->notes_read = 0;
}

/* ---- Shelters and lamp light ------------------------------------------ */

static void room(int x0, int z0, int side, int height) {
    for (int x = x0; x < x0 + side; x++)
        for (int z = z0; z < z0 + side; z++)
            for (int y = 4; y < 4 + height; y++) {
                int wall = x == x0 || z == z0 || x == x0 + side - 1 || z == z0 + side - 1 || y == 4 + height - 1;
                world_put(x, y, z, wall ? BRICKS : AIR);
            }
}

static void test_shelter(void) {
    current = "shelter";
    flat_world(3);
    EXPECT(!shelter_at(20.5f, 4.0f, 20.5f)); /* the open */
    room(17, 17, 7, 4);
    EXPECT(shelter_at(20.5f, 4.0f, 20.5f));
    world_put(17, 5, 20, GLASS); /* a window keeps it closed */
    EXPECT(shelter_at(20.5f, 4.0f, 20.5f));
    world_put(17, 5, 20, LEAVES); /* leaves let the mist through */
    EXPECT(!shelter_at(20.5f, 4.0f, 20.5f));
    world_put(17, 5, 20, AIR); /* and so does a hole */
    EXPECT(!shelter_at(20.5f, 4.0f, 20.5f));

    /* A block of the wall cut into a shape: a wall where it covers its cell's side whole, a gap where it does not.
     * The wall is at x = 17, the room on its +x side. */
    struct { int form, closed; } cut[] = {
        {MAKE_FORM(SHAPE_HALF, DIR_PZ, 0), 0},   /* half: room above it, on both sides */
        {MAKE_FORM(SHAPE_HALF, DIR_PZ, 1), 0},   /* the same hanging from above */
        {MAKE_FORM(SHAPE_RAMP, DIR_NX, 0), 1},   /* the high back to the room: closed */
        {MAKE_FORM(SHAPE_RAMP, DIR_PX, 1), 1},   /* the high back outside, upside down: closed too */
        {MAKE_FORM(SHAPE_RAMP, DIR_PZ, 0), 0},   /* turned along the wall: open over the slope */
        {MAKE_FORM(SHAPE_STAIR, DIR_NX, 0), 1},  /* a stair, its back to the room */
        {MAKE_FORM(SHAPE_INNER, DIR_NX, 0), 1},  /* the inner corner covers two sides whole, one of them the room's */
        {MAKE_FORM(SHAPE_OUTER, DIR_NX, 0), 0},  /* the outer corner covers no side whole: open */
        {MAKE_FORM(SHAPE_STAIR_INNER, DIR_NX, 0), 1}, /* the inner corner of stairs: its back and one side whole */
        {MAKE_FORM(SHAPE_STAIR_OUTER, DIR_PX, 0), 0}, /* the outer corner of stairs: a half step over most of it, open */
    };
    for (size_t k = 0; k < sizeof cut / sizeof cut[0]; k++) {
        world_put(17, 5, 20, BRICKS);
        set_form(17, 5, 20, cut[k].form);
        int closed = shelter_at(20.5f, 4.0f, 20.5f);
        EXPECT(closed == cut[k].closed);
        if (closed != cut[k].closed) printf("  form %02x in the wall\n", cut[k].form);
    }
    /* A half block of the roof, either way up, closes it; so does one in the floor, with the player on it. */
    set_form(17, 5, 20, 0);
    EXPECT(shelter_at(20.5f, 4.0f, 20.5f));
    set_form(20, 7, 20, MAKE_FORM(SHAPE_HALF, 0, 1));
    EXPECT(shelter_at(20.5f, 4.0f, 20.5f));
    set_form(20, 7, 20, MAKE_FORM(SHAPE_HALF, 0, 0));
    EXPECT(shelter_at(20.5f, 4.0f, 20.5f));
    set_form(20, 7, 20, 0);
    world_put(20, 4, 20, PLANKS);
    set_form(20, 4, 20, MAKE_FORM(SHAPE_HALF, 0, 0));
    EXPECT(shelter_at(20.5f, 4.5f, 20.5f));
    world_put(20, 4, 20, AIR);
    /* Leaves cut into a shape are not a wall either way (they cannot be cut, but a mod can set a form). */
    world_put(17, 5, 20, LEAVES);
    set_form(17, 5, 20, MAKE_FORM(SHAPE_RAMP, DIR_NX, 0));
    EXPECT(!shelter_at(20.5f, 4.0f, 20.5f));
    world_put(17, 5, 20, BRICKS);
    EXPECT(shelter_at(20.5f, 4.0f, 20.5f));

    /* A hall too large to be a room. */
    flat_world(3);
    room(10, 10, 22, 6);
    EXPECT(!shelter_at(20.5f, 4.0f, 20.5f));

    /* The straight way out (shelter_way_out) answers as the whole fill
     * would: rooms, walls with gaps, cut blocks, roofs and the open, each
     * spot asked both ways. */
    flat_world(3);
    room(6, 6, 7, 4);
    room(20, 6, 5, 3);
    room(34, 34, 9, 5);
    for (int k = 0; k < 900; k++) {
        int x = 2 + (int)(hash3(k, 1, 9) % 60), y = 4 + (int)(hash3(k, 2, 9) % 7), z = 2 + (int)(hash3(k, 3, 9) % 60);
        int b = k % 5 == 0 ? AIR : k % 5 == 1 ? LEAVES : k % 5 == 2 ? GLASS : BRICKS;
        world_put(x, y, z, b);
        if (b == BRICKS && k % 3 == 0) set_form(x, y, z, MAKE_FORM(SHAPE_HALF + k % (SHAPES_KNOWN - SHAPE_HALF), k / 3 % 4, k / 7 % 2));
    }
    int same = 1, closed = 0;
    for (int x = 1; x < 63; x++)
        for (int z = 1; z < 63; z++)
            for (int y = 4; y < 9; y += 2) {
                int quick = shelter_at(x + 0.5f, (float)y, z + 0.5f);
                shelter_shortcut = 0;
                int whole = shelter_at(x + 0.5f, (float)y, z + 0.5f);
                shelter_shortcut = 1;
                same = same && quick == whole;
                closed += whole;
            }
    EXPECT(same && closed > 5);
}

static void test_light(void) {
    current = "light";
    flat_world(3);
    chunk_light(1, 1);
    EXPECT(light_at(24, 4, 24) == 0); /* no lamp near: nothing to work out */

    set_block(24, 4, 24, LAMP);
    chunk_light(1, 1);
    EXPECT(light_at(24, 4, 24) == LIGHT_MAX);
    EXPECT(light_at(27, 4, 24) == LIGHT_MAX - 3);
    EXPECT(light_at(24, 4, 24 + LIGHT_MAX) == 0);
    /* A wall casts a shadow: light only gets behind it the long way round. */
    int open = light_at(28, 4, 24);
    for (int y = 4; y < 12; y++)
        for (int z = 20; z <= 28; z++) set_block(26, y, z, STONE);
    chunk_light(1, 1);
    EXPECT(light_at(28, 4, 24) < open);
    /* The lamp also lights the next chunk. */
    chunk_light(2, 1);
    EXPECT(light_at(32, 4, 24) == 0 || light_at(32, 4, 24) < LIGHT_MAX);
    set_block(26, 4, 24, AIR);
    chunk_light(2, 1);
    EXPECT(light_at(32, 4, 24) == LIGHT_MAX - 8);
    /* The pedra-lume lights round it as a lamp does, and reaches
     * LUME_LIGHT - 1 blocks. */
    flat_world(3);
    set_block(24, 4, 24, LUME);
    count_lamps();
    chunk_light(1, 1);
    EXPECT(LUME_LIGHT == LIGHT_MAX);
    EXPECT(light_at(24, 4, 24) == LUME_LIGHT && light_at(27, 4, 24) == LUME_LIGHT - 3);
    EXPECT(light_at(24, 4, 24 + LUME_LIGHT - 1) == 1 && light_at(24, 4, 24 + LUME_LIGHT) == 0);
}

/* ---- Saves ------------------------------------------------------------ */

static void test_save_round_trip(void) {
    current = "save round trip";
    world_chunks = 8;
    world_seed = 31;
    dim_marks_clear(this_dim, 1, 0);
    generate_world();
    set_block(40, 30, 40, LAMP);
    uint32_t sum = world_sum();
    memset(me->inventory, 0, sizeof me->inventory);
    me->inventory[PLANKS] = 12;
    me->inventory[COAT] = 1;
    day_time = 0.62f;
    day_count = 4;
    play_seconds = 321.5f;
    done_seconds = 0;
    goal_flags = GOAL_PLACED | GOAL_RUINS | (1u << NOTE_SHIFT);
    me->food = 6.5f;
    me->warmth = 3.25f;
    me->health = 7.0f;
    tools_taken = 2;
    daily_day = 4;
    daily_taken[0] = 0x55;
    daily_taken[1] = 0x1;
    for (int k = 0; k < SAVED_BEACONS; k++) lit_at[k] = k == 1 ? 2.5f : -1;
    helped[0] = 0x81;
    helped[1] = 0x2;
    caio_found_at = 3.75f;
    memset(me->bag, 0, sizeof me->bag);
    me->bag[STONE] = 7;
    me->bag[KNIFE] = 1;
    me->bag_here = 1;
    me->bag_x = 12.5f; me->bag_y = 20; me->bag_z = 13.5f;
    reset_chests();
    world_put(20, 30, 20, CHEST);
    chest_placed(20, 30, 20);
    chests[chest_at(20, 30, 20)].count[STONE] = 5;
    fire_made[3][0] = 7; fire_made[3][1] = 22; fire_made[3][2] = 9;
    set_facing(20, 30, 20, 1);
    reset_drops();
    drop_thing(DIRT, 3, 30.5f, 31.15f, 30.5f);
    drop_thing(FLINT, 1, 33.5f, 31.15f, 30.5f);
    sum = world_sum();
    Player p = {40.5f, 31.0f, 41.5f, -3.0f, 1.25f, -0.5f, 0};
    char path[1024];
    snprintf(path, sizeof path, "%s", tmp_path("round.hpbw"));
    EXPECT(save_as(path, &p));
    /* Saving twice replaces the file and leaves no temporary one behind. */
    EXPECT(save_as(path, &p));
    char tmp[1100];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    EXPECT(access(tmp, F_OK) != 0);

    flat_world(3);
    Player q = {0};
    EXPECT(load_into(path, &q));
    EXPECT(world_chunks == 8 && world_seed == 31);
    EXPECT(world_sum() == sum);
    EXPECT(block_at(40, 30, 40) == LAMP);
    EXPECT(q.x == p.x && q.y == p.y && q.z == p.z && q.yaw == p.yaw && q.pitch == p.pitch && q.vy == 0);
    EXPECT(me->inventory[PLANKS] == 12 && me->inventory[COAT] == 1 && me->inventory[STONE] == 0);
    EXPECT(day_time == 0.62f && day_count == 4 && play_seconds == 321.5f);
    EXPECT(goal_flags == (GOAL_PLACED | GOAL_RUINS | (1u << NOTE_SHIFT)));
    EXPECT(me->food == 6.5f && me->warmth == 3.25f && me->health == 7.0f);
    EXPECT(tools_taken == 2 && daily_day == 4 && daily_taken[0] == 0x55 && daily_taken[1] == 0x1);
    EXPECT(lit_at[1] == 2.5f && lit_at[0] == -1 && lit_at[4] == -1);
    EXPECT(helped[0] == 0x81 && helped[1] == 0x2 && caio_found_at == 3.75f);
    EXPECT(me->bag_here && me->bag[STONE] == 7 && me->bag[KNIFE] == 1 && me->bag_x == 12.5f && me->bag_z == 13.5f);
    EXPECT(chest_at(20, 30, 20) >= 0 && chests[chest_at(20, 30, 20)].count[STONE] == 5);
    EXPECT(fire_made[3][0] == 7 && fire_made[3][1] == 22 && fire_made[3][2] == 9 && fire_made[0][1] == -1);
    EXPECT(facing_at(20, 30, 20) == 1 && facing_at(21, 30, 20) == 4);
    EXPECT(drops_count() == 2 && drops[0].thing == DIRT && drops[0].n == 3 && drops[0].x == 30.5f && drops[1].thing == FLINT);
    reset_drops();
    fire_made[3][1] = -1;
    reset_chests();
    me->bag_here = 0;
    memset(me->bag, 0, sizeof me->bag);
}

static void write_file(const char* path, const void* a, size_t an, const void* b, size_t bn, const void* c, size_t cn) {
    FILE* f = fopen(path, "wb");
    if (!f) return;
    if (an) fwrite(a, 1, an, f);
    if (bn) fwrite(b, 1, bn, f);
    if (cn) fwrite(c, 1, cn, f);
    fclose(f);
}

/* A whole file, malloc'd (NULL when there is none). */
static uint8_t* read_file(const char* path, size_t* size) {
    FILE* f = fopen(path, "rb");
    *size = 0;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t* bytes = malloc(n > 0 ? (size_t)n : 1);
    if (bytes && n > 0 && fread(bytes, 1, (size_t)n, f) == (size_t)n) *size = (size_t)n;
    fclose(f);
    return bytes;
}

/* The version a save file says it is (0: no save). */
static uint32_t file_version(const char* path) {
    SaveHeader h = {0};
    FILE* f = fopen(path, "rb");
    if (!f) return 0;
    int ok = fread(&h, sizeof h, 1, f) == 1 && h.magic == SAVE_MAGIC;
    fclose(f);
    return ok ? h.version : 0;
}

/* Makes the save at path, just written, the file version 14 wrote: its
 * roots without the table of places, and the version's number. */
static void as_version_14(const char* path) {
    size_t size = 0;
    uint8_t* bytes = read_file(path, &size);
    if (!bytes || size < SAVE_PIECES_AT) return;
    for (int slot = 0; slot < 2; slot++) {
        SaveRoot root;
        memcpy(&root, bytes + SAVE_ROOT_AT(slot), sizeof root);
        if (root.magic != SAVE_ROOT_MAGIC) continue;
        root.size = SAVE_ROOT_14;
        root.header.version = 14;
        uint64_t hash = bytes_hash(&root, SAVE_ROOT_14 - sizeof hash);
        memset(bytes + SAVE_ROOT_AT(slot), 0, sizeof root);
        memcpy(bytes + SAVE_ROOT_AT(slot), &root, SAVE_ROOT_14 - sizeof hash);
        memcpy(bytes + SAVE_ROOT_AT(slot) + SAVE_ROOT_14 - sizeof hash, &hash, sizeof hash);
    }
    uint32_t version = 14;
    memcpy(bytes + offsetof(SaveHeader, version), &version, sizeof version);
    FILE* f = fopen(path, "wb");
    if (f) {
        fwrite(bytes, 1, size, f);
        fclose(f);
    }
    free(bytes);
}

/* Makes the save at path, just written with every chunk in it, the file
 * version 15 wrote: the same but for the version's number. */
static void as_version_15(const char* path) {
    size_t size = 0;
    uint8_t* bytes = read_file(path, &size);
    if (!bytes || size < SAVE_PIECES_AT) return;
    for (int slot = 0; slot < 2; slot++) {
        SaveRoot root;
        memcpy(&root, bytes + SAVE_ROOT_AT(slot), sizeof root);
        if (root.magic != SAVE_ROOT_MAGIC) continue;
        root.header.version = 15;
        root.hash = bytes_hash(&root, offsetof(SaveRoot, hash));
        memcpy(bytes + SAVE_ROOT_AT(slot), &root, sizeof root);
    }
    uint32_t version = 15;
    memcpy(bytes + offsetof(SaveHeader, version), &version, sizeof version);
    FILE* f = fopen(path, "wb");
    if (f) {
        fwrite(bytes, 1, size, f);
        fclose(f);
    }
    free(bytes);
}

/* Makes the save at path (of a player alone: no other player kept) the
 * file version 16 wrote: its PlayersSave, the last part of the rest, without
 * the notes read, and the version's number. */
/* What the forms of d's columns hold in memory: a table for each column
 * with any block that is not a whole cube (the Light's old cots have one). */
static size_t forms_bytes(const Dim* d) {
    size_t n = 0;
    for (int ci = 0; ci < MAX_CHUNKS; ci++)
        for (int cj = 0; cj < MAX_CHUNKS; cj++) n += slot_seen(d, ci, cj)->forms ? column_bytes(slot_seen(d, ci, cj)->forms) : 0;
    return n;
}

/* The Light in the world at x, z (a flat test world is too low for
 * haven_place): only where it stands, for those back from the other side,
 * with its station's blocks too when [build]. */
static void put_haven(int x, int z, int build) {
    int was = act_in(0);
    haven_x = x;
    haven_y = ground_top(x, z);
    haven_z = z;
    if (build) haven_build(x, haven_y, z, 0);
    act_in(was);
}

static void as_version_19(const char* path);
static void as_version_20(const char* path);
static void as_version_21(const char* path);
static void as_version_22(const char* path);
static void as_version_23(const char* path);
static void as_version_24(const char* path);

static void as_version_16(const char* path) {
    as_version_19(path); /* without the portals' list at the end of the rest first */
    size_t size = 0;
    uint8_t* bytes = read_file(path, &size);
    if (!bytes || size < SAVE_PIECES_AT) return;
    const size_t old_ps = offsetof(PlayersSave, owner_notes);
    uint32_t done_at = 0;
    for (int slot = 0; slot < 2; slot++) {
        SaveRoot root;
        memcpy(&root, bytes + SAVE_ROOT_AT(slot), sizeof root);
        if (root.magic != SAVE_ROOT_MAGIC || root.rest.size < sizeof(PlayersSave) || root.rest.at + root.rest.size > size) continue;
        uint8_t* rest = bytes + root.rest.at;
        if (root.rest.at != done_at) {
            PlayersSave ps;
            memcpy(&ps, rest + root.rest.size - sizeof ps, sizeof ps);
            if (ps.count != 0 || ps.size != sizeof ps) continue;
            ps.size = (uint32_t)old_ps;
            ps.player_size = (uint32_t)offsetof(PlayerSave, notes_read);
            memcpy(rest + root.rest.size - sizeof ps, &ps, old_ps);
            done_at = root.rest.at;
        }
        root.rest.size -= (uint32_t)(sizeof(PlayersSave) - old_ps);
        root.rest.hash = bytes_hash(rest, root.rest.size);
        root.header.version = 16;
        root.hash = bytes_hash(&root, offsetof(SaveRoot, hash));
        memcpy(bytes + SAVE_ROOT_AT(slot), &root, sizeof root);
    }
    uint32_t version = 16;
    memcpy(bytes + offsetof(SaveHeader, version), &version, sizeof version);
    FILE* f = fopen(path, "wb");
    if (f) {
        fwrite(bytes, 1, size, f);
        fclose(f);
    }
    free(bytes);
}

static const char* beside(const char* path, const char* suffix) {
    static char other[1100];
    snprintf(other, sizeof other, "%s%s", path, suffix);
    return other;
}

/* The world just loaded from an earlier version's file at path, saved
 * there: the file becomes this version's and opens as the same world, and
 * the file as it was stays beside it. */
static void becomes_new(const char* path, uint32_t version) {
    size_t was_size = 0, old_size = 0;
    uint8_t* was = read_file(path, &was_size);
    uint32_t sum = world_sum();
    float x = me->body.x, food = me->food;
    int bricks = me->inventory[BRICKS], lying = drops_count();
    unlink(beside(path, ".old"));
    EXPECT(file_version(path) == version && save_world(path));
    EXPECT(file_version(path) == SAVE_VERSION && access(beside(path, ".tmp"), F_OK) != 0);
    uint8_t* old = read_file(beside(path, ".old"), &old_size);
    EXPECT(was && old && old_size == was_size && memcmp(old, was, was_size) == 0);
    free(was);
    free(old);
    flat_world(2);
    me->inventory[BRICKS] = 0;
    me->food = 1.0f;
    reset_drops();
    int ok = load_world(path);
    EXPECT(ok && world_sum() == sum && world_seed == 77 && world_chunks == 4);
    EXPECT(me->body.x == x && me->food == food && me->inventory[BRICKS] == bricks && drops_count() == lying);
    if (!ok) printf("  version %u\n", (unsigned)version);
    /* Saved again it stays this version's, with nothing more kept aside. */
    unlink(beside(path, ".old"));
    EXPECT(save_world(path) && access(beside(path, ".old"), F_OK) != 0 && load_world(path) && world_sum() == sum);
}

/* The forms of every block of the world, hashed (world_sum's other half). */
static uint32_t forms_sum(void) {
    uint32_t sum = 2166136261u;
    for (int x = 0; x < WX; x++)
        for (int y = 0; y < WY; y++)
            for (int z = 0; z < WZ; z++) sum = (sum ^ form_at(x, y, z)) * 16777619u;
    return sum;
}

/* A save does not encode again a column nobody wrote to since the file got
 * it (Column.saved): saved over and over, with a block changed here, a form
 * there, a carving, a column put away and brought back, the file always
 * opens as the world was. */
static void test_save_unchanged(void) {
    current = "save unchanged";
    const char* path = tmp_path("unchanged.hpbw");
    unlink(path);
    world_chunks = 6;
    world_seed = 31;
    generate_world();
    creative = 1;
    for (int ci = 0; ci < world_chunks; ci++)
        for (int cj = 0; cj < world_chunks; cj++) world_column(ci, cj); /* all of it near someone */
    EXPECT(save_world(path));
    int x = 20, z = 20, y = ground_top(x, z) + 1;
    for (int round = 0; round < 6; round++) {
        if (round == 0) set_block(x, y, z, BRICKS);                  /* a block */
        if (round == 1) form_put(x, y, z, MAKE_FORM(SHAPE_STAIR, 1, 0)); /* only a form, as a world is loaded */
        if (round == 2) set_block(70, ground_top(70, 70) + 1, 70, PLANKS); /* another column */
        if (round == 3) { /* a carving */
            uint8_t bits[64];
            memset(bits, 0x0F, sizeof bits);
            set_block(x + 1, y, z, STONE);
            EXPECT(carving_put(x + 1, y, z, 8, bits));
        }
        if (round == 4) { /* put away and brought back, changed */
            column_put_away(&dims[0], x / CHUNK, z / CHUNK);
            set_block(x, y + 1, z, GLASS);
        }
        /* round 5: nothing */
        uint32_t blocks = world_sum(), forms = forms_sum();
        EXPECT(save_world(path));
        generate_world(); /* something else in memory */
        EXPECT(load_world(path));
        for (int ci = 0; ci < world_chunks; ci++)
            for (int cj = 0; cj < world_chunks; cj++) world_column(ci, cj);
        EXPECT(world_sum() == blocks && forms_sum() == forms);
        if (world_sum() != blocks || forms_sum() != forms) printf("  after round %d\n", round);
    }
    creative = 0;
    unlink(path);
}

/* Worlds saved by every earlier version of the game still open, and start
 * with what that version did not keep; saved, they become this version's. */
static void test_old_saves(void) {
    current = "old saves";
    flat_world(5);
    world_put(9, 6, 9, PLANKS);
    uint32_t sum = world_sum();
    size_t size = 0;
    uint8_t* data = encode_world(&size);
    EXPECT(data != NULL);
    if (!data) return;
    uint16_t carried[THING_TYPES] = {0};
    carried[BRICKS] = 40;
    char path[1024];
    snprintf(path, sizeof path, "%s", tmp_path("old.hpbw"));

    for (uint32_t version = 1; version <= 5; version++) {
        SaveHeader h = {SAVE_MAGIC, version, 4, 77, 9.5f, 7.0f, 9.5f, 0.5f, 0.1f, (uint32_t)size, 0, 0, 0, 0, 0, 0};
        if (version >= 2) { h.time_of_day = 0.8f; h.days = 3; }
        /* Version 3 kept one count per block and no items: a shorter list. */
        size_t carried_size = version >= 3 ? 21 * sizeof(uint16_t) : 0;
        h.inventory_size = (uint32_t)carried_size;
        if (version >= 4) { h.play_seconds = 50.0f; h.goal_flags = GOAL_PLACED; }
        write_file(path, &h, sizeof h, data, size, carried, carried_size);

        flat_world(2);
        me->inventory[STONE] = 5;
        day_time = 0.3f;
        me->food = 1.0f;
        Player q = {0};
        int ok = load_into(path, &q);
        EXPECT(ok);
        if (!ok) printf("  version %u\n", (unsigned)version);
        EXPECT(world_sum() == sum && world_seed == 77 && world_chunks == 4);
        EXPECT(q.x == 9.5f && q.y == 7.0f);
        EXPECT(me->inventory[STONE] == 0);
        EXPECT(me->inventory[BRICKS] == (version >= 3 ? 40 : 0));
        EXPECT(version >= 2 ? (day_time == 0.8f && day_count == 3) : day_time == 0.3f);
        EXPECT(version >= 4 ? (play_seconds == 50.0f && goal_flags == GOAL_PLACED) : goal_flags == 0);
        EXPECT(me->food == MAX_FOOD); /* not in the file: a full belly */
        becomes_new(path, version);
    }

    /* Version 6: items, and a shorter SurvivalSave without when beacons were lit. */
    {
        SaveHeader h = {SAVE_MAGIC, 6, 4, 77, 9.5f, 7.0f, 9.5f, 0.5f, 0.1f, (uint32_t)size, 0.4f, 2,
                        (uint32_t)sizeof carried, 60.0f, GOAL_PLACED, 0};
        uint8_t tail[sizeof carried + 32];
        memcpy(tail, carried, sizeof carried);
        uint32_t v6[8] = {32, 0, 0, 0, 1, 2, 0x3, 0};
        float fv[3] = {4.5f, 6.0f, 8.0f};
        memcpy(&v6[1], fv, sizeof fv);
        memcpy(tail + sizeof carried, v6, sizeof v6);
        write_file(path, &h, sizeof h, data, size, tail, sizeof tail);
        flat_world(2);
        lit_at[2] = 9;
        Player q = {0};
        EXPECT(load_into(path, &q));
        EXPECT(me->food == 4.5f && me->warmth == 6.0f && me->health == 8.0f && tools_taken == 1 && daily_day == 2);
        EXPECT(lit_at[0] == -1 && lit_at[2] == -1); /* lit beacons count as lit long ago */
        becomes_new(path, 6);
    }
    /* Version 11: turned blocks, but nothing lying on the ground after them. */
    {
        SaveHeader h = {SAVE_MAGIC, 11, 4, 77, 9.5f, 7.0f, 9.5f, 0.5f, 0.1f, (uint32_t)size, 0.4f, 2,
                        (uint32_t)sizeof carried, 60.0f, GOAL_PLACED, 0};
        SurvivalSave sv11;
        memset(&sv11, 0, sizeof sv11);
        sv11.size = sizeof sv11;
        sv11.food = 4.5f;
        uint32_t no_chests = 0, one = 1;
        int16_t turned[4] = {9, 6, 9, 0};
        size_t n = sizeof carried + sizeof sv11 + sizeof no_chests + sizeof one + sizeof turned;
        uint8_t* tail = calloc(1, n);
        size_t k = 0;
        memcpy(tail + k, carried, sizeof carried); k += sizeof carried;
        memcpy(tail + k, &sv11, sizeof sv11); k += sizeof sv11;
        memcpy(tail + k, &no_chests, sizeof no_chests); k += sizeof no_chests;
        memcpy(tail + k, &one, sizeof one); k += sizeof one;
        memcpy(tail + k, turned, sizeof turned);
        write_file(path, &h, sizeof h, data, size, tail, n);
        free(tail);
        flat_world(2);
        drop_thing(DIRT, 1, 3.5f, 4, 3.5f);
        Player q = {0};
        EXPECT(load_into(path, &q));
        EXPECT(me->food == 4.5f && facing_at(9, 6, 9) == 0 && drops_count() == 0);
        becomes_new(path, 11);
        EXPECT(facing_at(9, 6, 9) == 0);
        }
    /* Version 10: chests, but no turned blocks after them: every front faces +z. */
    {
        SaveHeader h = {SAVE_MAGIC, 10, 4, 77, 9.5f, 7.0f, 9.5f, 0.5f, 0.1f, (uint32_t)size, 0.4f, 2,
                        (uint32_t)sizeof carried, 60.0f, GOAL_PLACED, 0};
        SurvivalSave sv10;
        memset(&sv10, 0, sizeof sv10);
        sv10.size = sizeof sv10;
        sv10.food = 4.5f;
        uint32_t one = 1;
        int16_t at[3] = {9, 6, 9};
        uint16_t held[THING_TYPES] = {0};
        held[STONE] = 4;
        size_t n = sizeof carried + sizeof sv10 + sizeof one + sizeof at + sizeof held;
        uint8_t* tail = calloc(1, n);
        size_t k = 0;
        memcpy(tail + k, carried, sizeof carried); k += sizeof carried;
        memcpy(tail + k, &sv10, sizeof sv10); k += sizeof sv10;
        memcpy(tail + k, &one, sizeof one); k += sizeof one;
        memcpy(tail + k, at, sizeof at); k += sizeof at;
        memcpy(tail + k, held, sizeof held);
        write_file(path, &h, sizeof h, data, size, tail, n);
        free(tail);
        flat_world(2);
        set_facing(9, 6, 9, 0);
        Player q = {0};
        EXPECT(load_into(path, &q));
        EXPECT(chest_at(9, 6, 9) >= 0 && chests[chest_at(9, 6, 9)].count[STONE] == 4 && facing_at(9, 6, 9) == 4);
        becomes_new(path, 10);
        EXPECT(chest_at(9, 6, 9) >= 0 && chests[chest_at(9, 6, 9)].count[STONE] == 4);
        reset_chests();
    }
    /* Version 9: the bag, but no chests after it. */
    {
        SaveHeader h = {SAVE_MAGIC, 9, 4, 77, 9.5f, 7.0f, 9.5f, 0.5f, 0.1f, (uint32_t)size, 0.4f, 2,
                        (uint32_t)sizeof carried, 60.0f, GOAL_PLACED, 0};
        SurvivalSave sv9;
        memset(&sv9, 0, sizeof sv9);
        sv9.size = 272; /* version 9's, without fire_made */
        sv9.food = 4.5f;
        sv9.bag_at[3] = 1;
        sv9.bag[FLINT] = 3;
        uint8_t tail[sizeof carried + 272];
        memcpy(tail, carried, sizeof carried);
        memcpy(tail + sizeof carried, &sv9, 272);
        write_file(path, &h, sizeof h, data, size, tail, sizeof tail);
        flat_world(2);
        reset_chests();
        Player q = {0};
        EXPECT(load_into(path, &q));
        EXPECT(me->food == 4.5f && me->bag_here && me->bag[FLINT] == 3 && chest_at(0, 0, 0) < 0);
        becomes_new(path, 9);
        EXPECT(me->bag_here && me->bag[FLINT] == 3);
        me->bag_here = 0;
        memset(me->bag, 0, sizeof me->bag);
    }
    /* Version 8: helped and Caio, but no bag. */
    {
        SaveHeader h = {SAVE_MAGIC, 8, 4, 77, 9.5f, 7.0f, 9.5f, 0.5f, 0.1f, (uint32_t)size, 0.4f, 2,
                        (uint32_t)sizeof carried, 60.0f, GOAL_PLACED, 0};
        uint8_t tail[sizeof carried + 64];
        memcpy(tail, carried, sizeof carried);
        uint32_t v8[16] = {64, 0, 0, 0, 1, 2, 0x3, 0};
        float fv[3] = {4.5f, 6.0f, 8.0f}, lit8[5] = {1.5f, -1, -1, -1, -1}, found = 2.5f;
        memcpy(&v8[1], fv, sizeof fv);
        memcpy(&v8[8], lit8, sizeof lit8);
        v8[13] = 0x5;
        memcpy(&v8[15], &found, sizeof found);
        memcpy(tail + sizeof carried, v8, sizeof v8);
        write_file(path, &h, sizeof h, data, size, tail, sizeof tail);
        flat_world(2);
        me->bag_here = 1;
        Player q = {0};
        EXPECT(load_into(path, &q));
        EXPECT(helped[0] == 0x5 && caio_found_at == 2.5f && !me->bag_here);
        becomes_new(path, 8);
        EXPECT(helped[0] == 0x5 && caio_found_at == 2.5f);
    }
    /* Version 12: one player, and nothing after the things lying about. */
    {
        SaveHeader h = {SAVE_MAGIC, 12, 4, 77, 9.5f, 7.0f, 9.5f, 0.5f, 0.1f, (uint32_t)size, 0.4f, 2,
                        (uint32_t)sizeof carried, 60.0f, GOAL_PLACED, 0};
        SurvivalSave sv;
        memset(&sv, 0, sizeof sv);
        sv.size = sizeof sv;
        sv.food = 4.5f;
        sv.warmth = 6.0f;
        sv.health = 8.0f;
        sv.bag_at[0] = 3.5f; sv.bag_at[1] = 3.0f; sv.bag_at[2] = 4.5f; sv.bag_at[3] = 1.0f;
        sv.bag[DIRT] = 7;
        uint32_t none[2] = {0, 0}, one = 1; /* no chests, no turned blocks, one thing lying about */
        int16_t what[2] = {SAND, 3};
        float at[3] = {5.5f, 3.2f, 6.5f};
        uint8_t tail[sizeof carried + sizeof sv + sizeof none + sizeof one + sizeof what + sizeof at], *w = tail;
        memcpy(w, carried, sizeof carried); w += sizeof carried;
        memcpy(w, &sv, sizeof sv); w += sizeof sv;
        memcpy(w, none, sizeof none); w += sizeof none;
        memcpy(w, &one, sizeof one); w += sizeof one;
        memcpy(w, what, sizeof what); w += sizeof what;
        memcpy(w, at, sizeof at);
        write_file(path, &h, sizeof h, data, size, tail, sizeof tail);
        flat_world(2);
        known_count = 3;
        owner_id = 9;
        seats[0].id = 0;
        Player q = {0};
        EXPECT(load_into(path, &q));
        EXPECT(q.x == 9.5f && me->food == 4.5f && me->warmth == 6.0f && me->health == 8.0f);
        EXPECT(me->inventory[BRICKS] == 40 && me->bag_here && me->bag[DIRT] == 7 && me->bag_x == 3.5f);
        EXPECT(drops_count() == 1);
        EXPECT(known_count == 0 && owner_id == 0 && seats[0].id == 0); /* its one player owns it, whoever they are */
        becomes_new(path, 12);
        EXPECT(known_count == 0 && owner_id == 0 && me->bag_here && me->bag[DIRT] == 7);
        me->bag_here = 0;
        memset(me->bag, 0, sizeof me->bag);
        reset_drops();
    }
    /* Version 13: the world's owner and another player who has been in it. */
    {
        SaveHeader h = {SAVE_MAGIC, 13, 4, 77, 9.5f, 7.0f, 9.5f, 0.5f, 0.1f, (uint32_t)size, 0.4f, 2,
                        (uint32_t)sizeof carried, 60.0f, GOAL_PLACED, 0};
        SurvivalSave sv;
        memset(&sv, 0, sizeof sv);
        sv.size = sizeof sv;
        sv.food = 4.5f;
        sv.warmth = 6.0f;
        sv.health = 8.0f;
        for (int k = 0; k < SAVED_BEACONS; k++) sv.fire_made[k][1] = -1;
        uint32_t none[3] = {0, 0, 0}; /* no chests, no turned blocks, nothing lying about */
        /* As version 13 wrote them: without the notes read (version 17). */
        PlayersSave ps = {offsetof(PlayersSave, owner_notes), offsetof(PlayerSave, notes_read), 11, "Ana", 1, 0, 0, 0};
        PlayerSave bia;
        memset(&bia, 0, sizeof bia);
        bia.id = 22;
        snprintf(bia.name, sizeof bia.name, "Bia");
        bia.x = 20.5f; bia.y = 6.0f; bia.z = 21.5f;
        bia.health = 9.0f; bia.food = 3.5f; bia.warmth = 7.0f;
        bia.inventory[PLANKS] = 7;
        uint8_t tail[sizeof carried + sizeof sv + sizeof none + offsetof(PlayersSave, owner_notes) + offsetof(PlayerSave, notes_read)], *w = tail;
        memcpy(w, carried, sizeof carried); w += sizeof carried;
        memcpy(w, &sv, sizeof sv); w += sizeof sv;
        memcpy(w, none, sizeof none); w += sizeof none;
        memcpy(w, &ps, ps.size); w += ps.size;
        memcpy(w, &bia, ps.player_size);
        write_file(path, &h, sizeof h, data, size, tail, sizeof tail);
        flat_world(2);
        Player q = {0};
        EXPECT(load_into(path, &q));
        EXPECT(q.x == 9.5f && me->food == 4.5f && me->inventory[BRICKS] == 40 && owner_id == 11 && seats[0].id == 11);
        EXPECT(known_count == 1 && known_player(22) && known_player(22)->inventory[PLANKS] == 7);
        EXPECT(me->notes_read == 0 && known_player(22) && known_player(22)->notes_read == 0); /* no notes found in that world */
        becomes_new(path, 13);
        EXPECT(owner_id == 11 && strcmp(seats[0].name, "Ana") == 0 && known_count == 1 && known_player(22));
        EXPECT(known_player(22) && known_player(22)->inventory[PLANKS] == 7 && known_player(22)->food == 3.5f &&
               known_player(22)->x == 20.5f && strcmp(known_player(22)->name, "Bia") == 0);
        seats[0].id = 0;
        owner_id = 0;
        reset_known_players();
        memset(seats[0].name, 0, sizeof seats[0].name);
    }
    /* Version 7: when beacons were lit, but nobody helped and no Caio. */
    {
        SaveHeader h = {SAVE_MAGIC, 7, 4, 77, 9.5f, 7.0f, 9.5f, 0.5f, 0.1f, (uint32_t)size, 0.4f, 2,
                        (uint32_t)sizeof carried, 60.0f, GOAL_PLACED, 0};
        uint8_t tail[sizeof carried + 52];
        memcpy(tail, carried, sizeof carried);
        uint32_t v7[13] = {52, 0, 0, 0, 1, 2, 0x3, 0};
        float fv[3] = {4.5f, 6.0f, 8.0f}, lit7[5] = {1.5f, -1, -1, -1, -1};
        memcpy(&v7[1], fv, sizeof fv);
        memcpy(&v7[8], lit7, sizeof lit7);
        memcpy(tail + sizeof carried, v7, sizeof v7);
        write_file(path, &h, sizeof h, data, size, tail, sizeof tail);
        flat_world(2);
        helped[0] = 7;
        caio_found_at = 2;
        Player q = {0};
        EXPECT(load_into(path, &q));
        EXPECT(me->food == 4.5f && lit_at[0] == 1.5f && lit_at[1] == -1);
        EXPECT(helped[0] == 0 && helped[1] == 0 && caio_found_at == -1);
        becomes_new(path, 7);
        EXPECT(lit_at[0] == 1.5f && lit_at[1] == -1);
    }
    /* Version 14: the save in pieces, before it kept places besides the world. */
    {
        flat_world(5);
        world_put(9, 6, 9, PLANKS);
        world_seed = 77;
        me->inventory[BRICKS] = 40;
        me->food = 4.5f;
        Player p = {9.5f, 7.0f, 9.5f, 0, 0, 0, 0};
        unlink(path);
        save_as_old = 27; /* the columns as 27 kept them, and no height: the older versions are cut from there */
        EXPECT(save_as(path, &p));
        save_as_old = 0;
        as_version_14(path);
        flat_world(2);
        me->inventory[BRICKS] = 0;
        Player q = {0};
        EXPECT(file_version(path) == 14 && load_into(path, &q));
        EXPECT(world_sum() == sum && q.x == 9.5f && me->inventory[BRICKS] == 40 && me->food == 4.5f);
        EXPECT(saved_file.root.size == SAVE_ROOT_14 && saved_file.place_count == 0);
        becomes_new(path, 14);
        me->inventory[BRICKS] = 0;
    }
    /* Version 15: every chunk of the world in the file, whether or not anyone had been near it. */
    {
        flat_world(5);
        world_put(9, 6, 9, PLANKS);
        world_seed = 77;
        me->inventory[BRICKS] = 40;
        me->food = 4.5f;
        Player p = {9.5f, 7.0f, 9.5f, 0, 0, 0, 0};
        unlink(path);
        save_as_old = 27; /* the columns as 27 kept them, and no height: the older versions are cut from there */
        EXPECT(save_as(path, &p));
        save_as_old = 0;
        as_version_15(path);
        flat_world(2);
        me->inventory[BRICKS] = 0;
        Player q = {0};
        EXPECT(file_version(path) == 15 && load_into(path, &q));
        EXPECT(saved_file.root.header.version == 15 && dim_columns_made(&dims[0]) == 16);
        EXPECT(world_sum() == sum && q.x == 9.5f && me->inventory[BRICKS] == 40 && me->food == 4.5f);
        /* A version 15 file never had a chunk missing: one that says so is refused. */
        size_t file_size = 0;
        uint8_t* file = read_file(path, &file_size);
        EXPECT(file != NULL);
        if (file) {
            for (int slot = 0; slot < 2; slot++) {
                SaveRoot root;
                Piece none = {0, 0, 0};
                memcpy(&root, file + SAVE_ROOT_AT(slot), sizeof root);
                if (root.magic != SAVE_ROOT_MAGIC) continue;
                memcpy(file + root.index.at, &none, sizeof none);
                root.index.hash = bytes_hash(file + root.index.at, root.index.size);
                root.hash = bytes_hash(&root, offsetof(SaveRoot, hash));
                memcpy(file + SAVE_ROOT_AT(slot), &root, sizeof root);
            }
            write_file(beside(path, ".gap"), file, file_size, NULL, 0, NULL, 0);
            EXPECT(!load_world(beside(path, ".gap")));
            unlink(beside(path, ".gap"));
            free(file);
        }
        EXPECT(load_into(path, &q));
        becomes_new(path, 15);
        me->inventory[BRICKS] = 0;
    }
    /* Version 16: no notes read kept for each player; they have read those found in the world. */
    {
        flat_world(5);
        world_put(9, 6, 9, PLANKS);
        world_seed = 77;
        me->inventory[BRICKS] = 40;
        goal_flags = GOAL_PLACED | 1u << (NOTE_SHIFT + 2) | 1u << (NOTE_SHIFT + NOTE_LAB);
        me->notes_read = 1u << 5; /* what the version 16 file cannot hold */
        Player p = {9.5f, 7.0f, 9.5f, 0, 0, 0, 0};
        unlink(path);
        save_as_old = 27; /* the columns as 27 kept them, and no height: the older versions are cut from there */
        EXPECT(save_as(path, &p));
        save_as_old = 0;
        as_version_16(path);
        flat_world(2);
        me->inventory[BRICKS] = 0;
        Player q = {0};
        EXPECT(file_version(path) == 16 && load_into(path, &q));
        EXPECT(world_sum() == sum && q.x == 9.5f && me->inventory[BRICKS] == 40);
        EXPECT(me->notes_read == (1u << 2 | 1u << NOTE_LAB));
        becomes_new(path, 16);
        EXPECT(me->notes_read == (1u << 2 | 1u << NOTE_LAB));
        me->inventory[BRICKS] = 0;
        me->notes_read = 0;
        goal_flags = 0;
    }
    /* Version 16: no forms with the blocks; the turned kilns and chests in a
     * list beside them. Every block opens a whole cube, and the turns stay. */
    {
        flat_world(5);
        world_put(9, 6, 9, KILN);
        set_facing(9, 6, 9, 0);
        world_put(10, 6, 9, CHEST);
        chest_placed(10, 6, 9);
        set_facing(10, 6, 9, 5);
        world_put(11, 6, 9, PLANKS);
        world_seed = 77;
        me->inventory[BRICKS] = 40;
        me->food = 4.5f;
        uint32_t sum16 = world_sum();
        Player p = {9.5f, 7.0f, 9.5f, 0, 0, 0, 0};
        unlink(path);
        save_as_old = 16;
        EXPECT(save_as(path, &p));
        save_as_old = 0;
        EXPECT(file_version(path) == 16);
        flat_world(2);
        reset_chests();
        me->inventory[BRICKS] = 0;
        Player q = {0};
        EXPECT(load_into(path, &q) && saved_file.root.header.version == 16);
        int no_forms = 1; /* not one chunk of the file has forms */
        static Column cells, forms;
        size_t file_size = 0;
        uint8_t* file = read_file(path, &file_size);
        for (int k = 0; k < 16 && file; k++) {
            const Piece* piece = &SAVED_PIECE(k);
            int has = 1;
            no_forms = no_forms && piece->size && (uint64_t)piece->at + piece->size <= file_size &&
                       decode_column_forms(file + piece->at, piece->size, &cells, &forms, &has) && !has;
        }
        free(file);
        EXPECT(file && no_forms);
        EXPECT(world_sum() == sum16 && me->inventory[BRICKS] == 40 && chest_at(10, 6, 9) >= 0);
        EXPECT(facing_at(9, 6, 9) == 0 && facing_at(10, 6, 9) == 5 && FORM_SHAPE(form_at(9, 6, 9)) == SHAPE_CUBE && form_at(11, 6, 9) == 0);
        becomes_new(path, 16);
        EXPECT(facing_at(9, 6, 9) == 0 && facing_at(10, 6, 9) == 5 && form_at(11, 6, 9) == 0);
        me->inventory[BRICKS] = 0;
        reset_chests();
    }
    /* Version 17 (session C's): the notes each player read kept, but still
     * no forms with the blocks and the turns in a list. The notes stay, a
     * turned block keeps its turn, and what had a shape opens a whole cube
     * turned the same way (version 17 could not hold a shape). */
    {
        flat_world(5);
        world_put(9, 6, 9, KILN);
        set_facing(9, 6, 9, 0);
        world_put(11, 6, 9, PLANKS);
        set_form(11, 6, 9, MAKE_FORM(SHAPE_RAMP, DIR_NX, 1));
        world_put(12, 6, 9, STONE);
        world_seed = 77;
        me->inventory[BRICKS] = 30;
        me->notes_read = 1u << 5 | 1u << 1;
        Player p = {9.5f, 7.0f, 9.5f, 0, 0, 0, 0};
        unlink(path);
        save_as_old = 17;
        EXPECT(save_as(path, &p));
        save_as_old = 0;
        world_put(11, 6, 9, PLANKS); /* the sum a version 17 world has: a whole cube there */
        set_facing(11, 6, 9, dir_face[DIR_NX]);
        uint32_t sum17 = world_sum();
        flat_world(2);
        me->inventory[BRICKS] = 0;
        me->notes_read = 0;
        Player q = {0};
        EXPECT(file_version(path) == 17 && load_into(path, &q) && saved_file.root.header.version == 17);
        int no_forms = 1;
        static Column cells, forms;
        size_t file_size = 0;
        uint8_t* file = read_file(path, &file_size);
        for (int k = 0; k < 16 && file; k++) {
            const Piece* piece = &SAVED_PIECE(k);
            int has = 1;
            no_forms = no_forms && piece->size && (uint64_t)piece->at + piece->size <= file_size &&
                       decode_column_forms(file + piece->at, piece->size, &cells, &forms, &has) && !has;
        }
        free(file);
        EXPECT(file && no_forms);
        EXPECT(world_sum() == sum17 && q.x == 9.5f && me->inventory[BRICKS] == 30 && me->notes_read == (1u << 5 | 1u << 1));
        EXPECT(facing_at(9, 6, 9) == 0 && FORM_SHAPE(form_at(9, 6, 9)) == SHAPE_CUBE);
        EXPECT(FORM_SHAPE(form_at(11, 6, 9)) == SHAPE_CUBE && FORM_DIR(form_at(11, 6, 9)) == DIR_NX && !(form_at(11, 6, 9) & FORM_FLIP));
        EXPECT(form_at(12, 6, 9) == 0);
        becomes_new(path, 17);
        EXPECT(facing_at(9, 6, 9) == 0 && FORM_DIR(form_at(11, 6, 9)) == DIR_NX && form_at(12, 6, 9) == 0);
        EXPECT(me->notes_read == (1u << 5 | 1u << 1));
        me->inventory[BRICKS] = 0;
        me->notes_read = 0;
        reset_chests();
    }
    /* Version 18: the forms with the blocks, but no carvings. It opens as it was. */
    {
        flat_world(5);
        world_put(9, 6, 9, KILN);
        set_facing(9, 6, 9, 1);
        world_put(11, 6, 9, PLANKS);
        set_form(11, 6, 9, MAKE_FORM(SHAPE_RAMP, DIR_NX, 1));
        world_seed = 77;
        me->inventory[BRICKS] = 20;
        me->notes_read = 1u << 3;
        Player p = {9.5f, 7.0f, 9.5f, 0, 0, 0, 0};
        unlink(path);
        save_as_old = 18;
        EXPECT(save_as(path, &p));
        save_as_old = 0;
        uint32_t sum18 = net_world_sum();
        flat_world(2);
        me->inventory[BRICKS] = 0;
        me->notes_read = 0;
        Player q = {0};
        EXPECT(file_version(path) == 18 && load_into(path, &q) && saved_file.root.header.version == 18);
        EXPECT(net_world_sum() == sum18 && me->inventory[BRICKS] == 20 && me->notes_read == 1u << 3);
        EXPECT(facing_at(9, 6, 9) == 1 && form_at(11, 6, 9) == MAKE_FORM(SHAPE_RAMP, DIR_NX, 1));
        becomes_new(path, 18);
        EXPECT(facing_at(9, 6, 9) == 1 && form_at(11, 6, 9) == MAKE_FORM(SHAPE_RAMP, DIR_NX, 1));
        me->inventory[BRICKS] = 0;
        me->notes_read = 0;
        reset_chests();
    }
    /* Version 25: nobody lived anywhere yet, and everyone woke at the start;
     * the four bytes where version 26 keeps it were zero. It opens so, and
     * version 26 keeps where each one wakes. */
    {
        flat_world(5);
        world_seed = 77;
        me->lives = LIVES_LAB;
        me->bed_x = 12, me->bed_y = LAB_FEET, me->bed_z = 21;
        Player p = {9.5f, 7.0f, 9.5f, 0, 0, 0, 0};
        unlink(path);
        save_as_old = 25;
        EXPECT(save_as(path, &p));
        save_as_old = 0;
        Player q = {0};
        EXPECT(file_version(path) == 25 && load_into(path, &q) && saved_file.root.header.version == 25);
        EXPECT(me->lives == LIVES_START && me->bed_x == 0 && me->bed_z == 0);
        becomes_new(path, 25);
        EXPECT(me->lives == LIVES_START);
        me->lives = LIVES_LAB;
        me->bed_x = 12, me->bed_y = LAB_FEET, me->bed_z = 21;
        EXPECT(save_as(path, &p));
        me->lives = LIVES_START;
        me->bed_x = me->bed_y = me->bed_z = 0;
        EXPECT(load_into(path, &q) && file_version(path) == SAVE_VERSION);
        EXPECT(me->lives == LIVES_LAB && me->bed_x == 12 && me->bed_y == LAB_FEET && me->bed_z == 21);
        me->lives = LIVES_START;
    }
    /* Version 26: at most 256 Lamp-posts (LAMPPOSTS_BEFORE_27). It opens,
     * and version 27 keeps up to 1024 the same way: more than 256 saved
     * and back, and saved as 26, only the first 256. */
    {
        flat_world(5);
        world_seed = 77;
        reset_lampposts();
        int put = 0;
        for (int x = 0; x < WX && put < 300; x++)
            for (int z = 0; z < 8 && put < 300; z++) {
                set_block(x, 9, z, LAMPPOST);
                put += lamppost_at(x, 9, z) >= 0;
            }
        int first = lamppost_at(0, 9, 0);
        if (first >= 0) lamppost_level[first] = 2, lamppost_people[first] = 3;
        Player p = {9.5f, 7.0f, 9.5f, 0, 0, 0, 0}, q = {0};
        unlink(path);
        save_as_old = 26;
        EXPECT(put == 300 && save_as(path, &p));
        save_as_old = 0;
        reset_lampposts();
        EXPECT(file_version(path) == 26 && load_into(path, &q) && saved_file.root.header.version == 26);
        int back = 0;
        for (int i = 0; i < LAMPPOSTS_MOST; i++) back += lamppost_here[i];
        first = lamppost_at(0, 9, 0);
        EXPECT(back == LAMPPOSTS_BEFORE_27 && first >= 0 && lamppost_level[first] == 2 && lamppost_people[first] == 3);
        becomes_new(path, 26);
        back = 0;
        for (int i = 0; i < LAMPPOSTS_MOST; i++) back += lamppost_here[i];
        EXPECT(back == LAMPPOSTS_BEFORE_27);
        for (int x = 0; x < WX; x++) /* the 300 again, and the new version keeps them all */
            for (int z = 0; z < 8; z++)
                if (block_at(x, 9, z) == LAMPPOST && lamppost_at(x, 9, z) < 0) {
                    set_block(x, 9, z, AIR);
                    set_block(x, 9, z, LAMPPOST);
                }
        back = 0;
        for (int i = 0; i < LAMPPOSTS_MOST; i++) back += lamppost_here[i];
        EXPECT(back == 300 && save_as(path, &p));
        reset_lampposts();
        EXPECT(load_into(path, &q) && file_version(path) == SAVE_VERSION);
        back = 0;
        for (int i = 0; i < LAMPPOSTS_MOST; i++) back += lamppost_here[i];
        EXPECT(back == 300 && sanctuary_at(0.5f, 0.5f) == 1.0f);
        reset_lampposts();
    }
    /* Version 27: every column 48 high, its bytes all of it (x, then y,
     * then z, the air too), and no height in the rest. It opens 48 high,
     * as it was, its columns read as they wait; saved again, the file is
     * this version's and every column that changed goes in sections. */
    {
        flat_world(5);
        world_put(9, 6, 9, KILN);
        set_facing(9, 6, 9, 1);
        world_put(11, 6, 9, PLANKS);
        set_form(11, 6, 9, MAKE_FORM(SHAPE_RAMP, DIR_NX, 1));
        world_put(3, WY_BEFORE_28 - 1, 3, BRICKS); /* the very top */
        world_seed = 77;
        uint32_t sum = world_sum();
        Player p = {9.5f, 7.0f, 9.5f, 0, 0, 0, 0}, q = {0};
        unlink(path);
        save_as_old = 27;
        EXPECT(save_as(path, &p));
        save_as_old = 0;
        flat_world(2);
        this_dim->height = 64; /* whatever the world in memory was, it is the file's that counts */
        EXPECT(file_version(path) == 27 && load_into(path, &q) && saved_file.root.header.version == 27 && WY == WY_BEFORE_28);
        int old_bytes = 1;
        size_t file_size = 0;
        uint8_t* file = read_file(path, &file_size);
        for (int k = 0; k < 16 && file; k++) {
            const Piece* piece = &SAVED_PIECE(k);
            old_bytes = old_bytes && piece->size && (uint64_t)piece->at + piece->size <= file_size && file[piece->at] != 0;
        }
        free(file);
        /* They wait as they came, put away, and where the file has them. */
        EXPECT(file && old_bytes && slot_seen(&dims[0], 0, 0)->packed && slot_seen(&dims[0], 0, 0)->packed[0] != 0 && slot_seen(&dims[0], 0, 0)->disk.size);
        EXPECT(world_sum() == sum && block_at(3, WY_BEFORE_28 - 1, 3) == BRICKS && facing_at(9, 6, 9) == 1);
        EXPECT(FORM_SHAPE(form_at(11, 6, 9)) == SHAPE_RAMP && FORM_DIR(form_at(11, 6, 9)) == DIR_NX);
        becomes_new(path, 27);
        EXPECT(world_sum() == sum && WY == WY_BEFORE_28 && FORM_SHAPE(form_at(11, 6, 9)) == SHAPE_RAMP);
    }
    /* Version 28: the columns in sections and the height in the rest, but
     * no society: the people its Lamp-posts counted become people, and
     * version 30 keeps them as people. */
    {
        flat_world(5);
        world_seed = 77;
        reset_lampposts();
        reset_society();
        set_block(4, 9, 4, LAMPPOST);
        int first = lamppost_at(4, 9, 4);
        if (first >= 0) lamppost_people[first] = 3;
        Player p = {9.5f, 7.0f, 9.5f, 0, 0, 0, 0}, q = {0};
        unlink(path);
        save_as_old = 28;
        EXPECT(first >= 0 && save_as(path, &p));
        save_as_old = 0;
        reset_lampposts();
        reset_society();
        EXPECT(file_version(path) == 28 && load_into(path, &q) && saved_file.root.header.version == 28 && WY == WY_BEFORE_28);
        first = lamppost_at(4, 9, 4);
        EXPECT(first >= 0 && soc_people_count == 3 && lamppost_residents(first) == 3);
        becomes_new(path, 28);
        reset_society();
        EXPECT(load_into(path, &q) && file_version(path) == SAVE_VERSION);
        first = lamppost_at(4, 9, 4);
        EXPECT(first >= 0 && soc_people_count == 3 && lamppost_residents(first) == 3);
        reset_lampposts();
        reset_society();
    }
    /* Version 30: the society, but no words the survivors learned by ear;
     * version 33 keeps them, and what cannot be a mould is left out. */
    {
        flat_world(5);
        world_seed = 77;
        reset_voice();
        Player p = {9.5f, 7.0f, 9.5f, 0, 0, 0, 0}, q = {0};
        static VoiceWord w;
        memset(&w, 0, sizeof w);
        w.frames = 10;
        for (int f = 0; f < w.frames; f++) w.cep[f][f % VOICE_CEPS] = 0.5f;
        EXPECT(voice_learn(3, MEANS_THING, PLANKS, &w) == 0 && voice_learn(1030, MEANS_INTENT, VOICE_NAME, &w) == 1);
        unlink(path);
        save_as_old = 30;
        EXPECT(save_as(path, &p));
        save_as_old = 0;
        EXPECT(file_version(path) == 30 && load_into(path, &q) && moulds[0].owner == 0 && moulds[1].owner == 0);
        becomes_new(path, 30);
        EXPECT(voice_learn(3, MEANS_THING, PLANKS, &w) == 0 && voice_learn(1030, MEANS_INTENT, VOICE_NAME, &w) == 1);
        static VoiceMould kept[2];
        memcpy(kept, moulds, sizeof kept);
        moulds[2] = moulds[0];
        moulds[2].meaning = THING_TYPES; /* not a thing: not kept */
        EXPECT(save_as(path, &p));
        reset_voice();
        EXPECT(load_into(path, &q) && file_version(path) == SAVE_VERSION && !memcmp(kept, moulds, sizeof kept) && moulds[2].owner == 0);
        EXPECT(moulds[1].owner == 1031 && moulds[1].kind == MEANS_INTENT && moulds[1].meaning == VOICE_NAME && moulds[1].cep[2][2] == 16);
        reset_voice();
    }
    /* Version 33: no journals; a world saved as 33 has them laid over its
     * columns first, and 34 keeps them beside the columns. */
    {
        flat_world(2);
        world_chunks = 4; /* (as becomes_new expects) */
        world_seed = 77;
        generate_world();
        int jx = 3 * CHUNK + 2, jz = 3 * CHUNK + 5, jy = ground_top(jx, jz) + 1; /* (made) */
        EXPECT(dim_pack(&dims[0]));
        EXPECT(world_put_far(jx, jy, jz, BRICKS, 0) && slot_seen(&dims[0], 3, 3)->journal);
        Player p = {9.5f, 7.0f, 9.5f, 0, 0, 0, 0}, q = {0};
        unlink(path);
        save_as_old = 33;
        EXPECT(save_as(path, &p) && !slot_seen(&dims[0], 3, 3)->journal && journal_total == 0);
        save_as_old = 0;
        flat_world(2);
        EXPECT(file_version(path) == 33 && load_into(path, &q) && journal_total == 0 && block_peek(jx, jy, jz) == BRICKS);
        becomes_new(path, 33);
        EXPECT(load_into(path, &q) && file_version(path) == SAVE_VERSION && block_at(jx, jy, jz) == BRICKS);
        flat_world(2);
    }
    /* Version 33: the words, but no heat: it opens at the air's
     * temperature, and version 36 keeps the heat. */
    {
        materials_init();
        flat_world(5);
        world_seed = 77;
        laws_reset();
        Player p = {9.5f, 7.0f, 9.5f, 0, 0, 0, 0}, q = {0};
        EXPECT(laws_add(4, 5, 4, matter_at(4, 5, 4), 300, HOT_PLAIN) == 0);
        unlink(path);
        save_as_old = 33;
        EXPECT(save_as(path, &p));
        save_as_old = 0;
        EXPECT(file_version(path) == 33 && load_into(path, &q) && heat_in[0].count == 0);
        becomes_new(path, 33);
        EXPECT(laws_add(4, 5, 4, matter_at(4, 5, 4), 300, HOT_PLAIN) == 0);
        EXPECT(save_as(path, &p));
        laws_reset();
        EXPECT(load_into(path, &q) && file_version(path) == SAVE_VERSION && heat_in[0].count == 1 && laws_temp_at(4, 5, 4) == 300);
        laws_reset();
    }
    /* Version 36: carvings as their cubes, no dictionary of pieces; saved
     * as 36, a column that waits as pieces is written as cubes, and opens
     * with no dictionary at all. */
    {
        flat_world(2);
        world_chunks = 4; /* (as becomes_new expects) */
        world_seed = 77;
        static uint8_t stairs[64], back[64];
        for (int k = 0; k < 64; k++) stairs[k] = (uint8_t)(0xFF >> (k % 8));
        world_put(20, 5, 20, STONE);
        EXPECT(carve_block(20, 5, 20, 8, stairs) && dim_pack(&dims[0]) && world_pieces.count > 2);
        Player p = {9.5f, 7.0f, 9.5f, 0, 0, 0, 0}, q = {0};
        unlink(path);
        save_as_old = 36;
        EXPECT(save_as(path, &p));
        save_as_old = 0;
        pieces_clear(&world_pieces);
        flat_world(2);
        int res = 0;
        EXPECT(file_version(path) == 36 && load_into(path, &q) && world_pieces.count == 2);
        EXPECT(carving_at(20, 5, 20, &res, back) && res == 8 && memcmp(back, stairs, 64) == 0);
        becomes_new(path, 36);
        EXPECT(load_into(path, &q) && file_version(path) == SAVE_VERSION && carving_at(20, 5, 20, &res, back) && memcmp(back, stairs, 64) == 0);
        flat_world(2);
    }
    /* Version 37: counts of 96 ids. A world saved as 37 keeps what it had
     * below 96 (inventory, bag, chests, the other players) and nothing
     * above; 38 keeps all 128, a chest in a place that waits too. */
    {
        flat_world(2);
        world_chunks = 4; /* (as becomes_new expects) */
        world_seed = 77;
        generate_world();
        Player p = {9.5f, 7.0f, 9.5f, 0, 0, 0, 0}, q = {0};
        const int high = THING_TYPES - 3; /* an id only 38 has room for (a mod's item, say) */
        memset(me->inventory, 0, sizeof me->inventory);
        memset(me->bag, 0, sizeof me->bag);
        me->inventory[BRICKS] = 12;
        me->inventory[high] = 5;
        me->bag[EGG] = 2;
        me->bag[high] = 4;
        memset(chests_in[0], 0, MAX_CHESTS * sizeof(Chest));
        chests_in[0][0] = (Chest){.x = 3, .y = 6, .z = 3, .used = 1};
        chests_in[0][0].count[STONE] = 9;
        chests_in[0][0].count[high] = 7;
        reset_known_players();
        owner_id = seats[0].id;
        PlayerSave bia;
        memset(&bia, 0, sizeof bia);
        bia.id = 22;
        bia.x = 20.5f; bia.y = 6.0f; bia.z = 21.5f;
        bia.health = 9.0f; bia.food = 3.5f; bia.warmth = 7.0f;
        bia.inventory[PLANKS] = 7;
        *kept_inventory(&bia, high) = 6;
        known[known_count++] = bia;
        unlink(path);
        save_as_old = 37;
        EXPECT(save_as(path, &p));
        save_as_old = 0;
        memset(me->inventory, 0, sizeof me->inventory);
        memset(chests_in[0], 0, MAX_CHESTS * sizeof(Chest));
        EXPECT(file_version(path) == 37 && load_into(path, &q));
        EXPECT(me->inventory[BRICKS] == 12 && me->inventory[high] == 0 && me->bag[EGG] == 2 && me->bag[high] == 0);
        int c = chest_at(3, 6, 3);
        EXPECT(c >= 0 && chests_in[0][c].count[STONE] == 9 && chests_in[0][c].count[high] == 0);
        EXPECT(known_player(22) && known_player(22)->inventory[PLANKS] == 7 && *kept_inventory(known_player(22), high) == 0);
        /* Now as 38: the high ids too. */
        me->inventory[high] = 5;
        me->bag[high] = 4;
        if (c >= 0) chests_in[0][c].count[high] = 7;
        if (known_player(22)) *kept_inventory(known_player(22), high) = 6;
        EXPECT(save_as(path, &p));
        memset(me->inventory, 0, sizeof me->inventory);
        memset(me->bag, 0, sizeof me->bag);
        memset(chests_in[0], 0, MAX_CHESTS * sizeof(Chest));
        EXPECT(file_version(path) == SAVE_VERSION && load_into(path, &q));
        c = chest_at(3, 6, 3);
        EXPECT(me->inventory[BRICKS] == 12 && me->inventory[high] == 5 && me->bag[EGG] == 2 && me->bag[high] == 4);
        EXPECT(c >= 0 && chests_in[0][c].count[STONE] == 9 && chests_in[0][c].count[high] == 7);
        EXPECT(known_player(22) && *kept_inventory(known_player(22), high) == 6 && known_player(22)->inventory[PLANKS] == 7);
        /* A place's chests as its bytes keep them, both ways. */
        static Chest back[MAX_CHESTS];
        for (int narrow = 0; narrow < 2; narrow++) {
            Bytes b = {NULL, 0, 0, 0};
            save_as_old = narrow ? 37 : 0;
            put_chests(&b, chests_in[0]);
            save_as_old = 0;
            Cursor cur = {b.data, b.size};
            EXPECT(take_chests(&cur, back) && cur.left == 0 && back[0].used && back[0].count[STONE] == 9 &&
                   back[0].count[high] == (narrow ? 0 : 7));
            free(b.data);
        }
        memset(me->inventory, 0, sizeof me->inventory);
        memset(me->bag, 0, sizeof me->bag);
        memset(chests_in[0], 0, MAX_CHESTS * sizeof(Chest));
        reset_known_players();
        flat_world(2);
    }
    /* Version 37: no pieces made by their steps; saved as 37, a world that
     * has some opens with none. */
    {
        flat_world(2);
        world_chunks = 4; /* (as becomes_new expects) */
        world_seed = 77;
        MadeStep rod[2] = {{MADE_ROUND, 8, 0, 0}, {MADE_LINE, 64, 0, 0}};
        int32_t at[3] = {8 * MADE_UNIT, 10 * MADE_UNIT, 8 * MADE_UNIT};
        EXPECT(made_put(made_design(rod, 2, WOOD, NULL, 0), at, 0, 0, 0) == 1);
        Player p = {9.5f, 7.0f, 9.5f, 0, 0, 0, 0}, q = {0};
        unlink(path);
        save_as_old = 37;
        EXPECT(save_as(path, &p));
        save_as_old = 0;
        flat_world(2);
        EXPECT(file_version(path) == 37 && load_into(path, &q) && made_count == 0 && made_design_count == 0);
        becomes_new(path, 37);
        EXPECT(load_into(path, &q) && file_version(path) == SAVE_VERSION);
        flat_world(2);
    }
    unlink(beside(path, ".old"));
    free(data);
}

/* Columns kept in sections (version 28 of the save): a place as high as
 * WY_MOST, where a section all of one block (the air above the ground)
 * costs nothing, in memory, put away, in a save and over the network. */
static void test_tall_columns(void) {
    current = "tall columns";
    static uint8_t bytes[COLUMN_ENCODED_MAX], packed[CHUNK_ENCODED_MAX];
    static Column back;
    /* A column: only a section that holds more than one block has cells. */
    Column* c = column_new(SECTIONS_MOST);
    EXPECT(c && column_bytes(c) == sizeof *c && column_get(c, 3, WY_MOST - 1, 3) == AIR && column_top(c, 3, 3) == -1);
    if (!c) return;
    column_set(c, 3, 200, 4, STONE);
    EXPECT(column_get(c, 3, 200, 4) == STONE && column_get(c, 3, 199, 4) == AIR && column_get(c, 4, 200, 4) == AIR);
    EXPECT(column_bytes(c) == sizeof *c + SECTION_CELLS && column_top(c, 3, 4) == 200 && column_top(c, 4, 4) == -1);
    for (int x = 0; x < CHUNK; x++)
        for (int y = 0; y < SECTION; y++)
            for (int z = 0; z < CHUNK; z++) column_set(c, x, y, z, STONE);
    EXPECT(column_bytes(c) == sizeof *c + 2 * SECTION_CELLS);
    column_tidy(c); /* the lowest section all stone: one byte */
    EXPECT(column_bytes(c) == sizeof *c + SECTION_CELLS && !c->part[0] && c->fill[0] == STONE && column_get(c, 9, 9, 9) == STONE);
    /* As bytes: the sections that are not air, and the air left out. */
    size_t n = encode_column(c, NULL, NULL, bytes);
    EXPECT(bytes[0] == 0 && bytes[1] == SECTIONS_MOST && bytes[2] == 1 && bytes[3] == 1 << (200 / SECTION - 8) && n < 120);
    EXPECT(decode_column(bytes, n, &back) && columns_same(&back, c) && column_bytes(&back) == column_bytes(c));
    printf("  a column %d high with a floor and one block up high: %zu bytes in memory, %zu as bytes\n", WY_MOST, column_bytes(c), n);
    column_free(c);

    /* A world as high as a place may be: the same ground, and the air over it costs nothing. */
    static Game gm;
    game_init(&gm);
    flat_world(2);
    world_seed = 3;
    generate_world();
    EXPECT(WY == WY_BEFORE_28);
    uint32_t low = world_sum();
    size_t low_bytes = dims_bytes();
    setenv("WARDLIGHT_TEST_HEIGHT", "384", 1);
    generate_world();
    unsetenv("WARDLIGHT_TEST_HEIGHT");
    EXPECT(WY == WY_MOST && dims[0].height == 384 && dims_bytes() == 0);
    uint32_t sum = 2166136261u;
    int above = 0;
    for (int x = 0; x < WX; x++)
        for (int y = 0; y < WY; y++)
            for (int z = 0; z < WZ; z++) {
                if (y < WY_BEFORE_28) sum = (sum ^ block_at(x, y, z)) * 16777619u;
                else above += block_at(x, y, z) != AIR;
            }
    EXPECT(sum == low && above == 0 && dims_bytes() == low_bytes);
    printf("  a world of 4 x 4 chunks, %d high: %zu KB of blocks, as at %d\n", WY, dims_bytes() >> 10, WY_BEFORE_28);
    /* Built up to the top, forms too; nothing past it. */
    set_block(20, WY - 1, 20, PLANKS);
    set_form(20, WY - 1, 20, MAKE_FORM(SHAPE_HALF, DIR_PZ, 1));
    set_block(20, WY, 20, PLANKS);
    set_block(21, 300, 22, LAMP);
    EXPECT(block_at(20, WY - 1, 20) == PLANKS && form_at(20, WY - 1, 20) == MAKE_FORM(SHAPE_HALF, DIR_PZ, 1) && block_at(20, WY, 20) == AIR);
    EXPECT(slot_seen(this_dim, 1, 1)->lamps == 1 && light_at_after(21, 300, 22) == LIGHT_MAX && light_at_after(21, 300 - LIGHT_REACH + 1, 22) > 0);
    uint32_t tall = net_world_sum();
    /* Put away and back, as it was. */
    EXPECT(dim_pack(&dims[0]) && !slot_seen(&dims[0], 1, 1)->column && slot_seen(&dims[0], 1, 1)->packed[0] == 0 && slot_seen(&dims[0], 1, 1)->packed[1] == SECTIONS_MOST);
    count_lamps();
    EXPECT(slot_seen(this_dim, 1, 1)->lamps == 1 && net_world_sum() == tall && form_at(20, WY - 1, 20) == MAKE_FORM(SHAPE_HALF, DIR_PZ, 1));
    /* Saved and opened: its height with it. */
    const char* path = tmp_path("tall.hpbw");
    Player p = {9.5f, 30.0f, 9.5f, 0, 0, 0, 0}, q = {0};
    unlink(path);
    EXPECT(save_as(path, &p) && file_version(path) == SAVE_VERSION);
    flat_world(2);
    EXPECT(WY == WY_BEFORE_28 && load_into(path, &q) && WY == WY_MOST && net_world_sum() == tall && block_at(21, 300, 22) == LAMP);
    long size = 0;
    FILE* f = fopen(path, "rb");
    if (f) { fseek(f, 0, SEEK_END); size = ftell(f); fclose(f); }
    printf("  saved: %ld bytes\n", size);
    /* Over the network: a chunk of it goes to a place as high, and not to a lower one. */
    size_t sent = net_encode_chunk(1, 1, packed);
    world_put(20, WY - 1, 20, AIR);
    EXPECT(net_decode_chunk(1, 1, packed, sent, 0) && block_at(20, WY - 1, 20) == PLANKS && form_at(20, WY - 1, 20) == MAKE_FORM(SHAPE_HALF, DIR_PZ, 1));
    this_dim->height = WY_BEFORE_28;
    EXPECT(!net_decode_chunk(1, 1, packed, sent, 0));
    this_dim->height = WY_MOST;
    EXPECT(net_world_sum() == tall);
    /* A save whose columns are not as high as its world says is refused: one
     * of 48 whose rest says 384. The same file saying 48 opens. */
    for (int lie = 1; lie >= 0; lie--) {
        flat_world(4);
        world_put(5, 5, 5, BRICKS);
        unlink(path); /* a file of this world alone: no older root to fall back on */
        save_as_old = 28; /* the height at the end of the rest, as 28 kept it */
        EXPECT(save_as(path, &p));
        save_as_old = 0;
        size_t file_size = 0;
        uint8_t* file = read_file(path, &file_size);
        int changed = 0;
        for (int slot = 0; file && slot < 2; slot++) {
            SaveRoot r;
            memcpy(&r, file + SAVE_ROOT_AT(slot), sizeof r);
            if (r.magic != SAVE_ROOT_MAGIC || r.rest.size < sizeof(ShapeSave) || (uint64_t)r.rest.at + r.rest.size > file_size) continue;
            ShapeSave shape;
            uint8_t* tail = file + r.rest.at + r.rest.size - sizeof shape;
            memcpy(&shape, tail, sizeof shape);
            if (shape.size != sizeof shape || (shape.height != WY_BEFORE_28 && shape.height != WY_MOST)) continue;
            shape.height = lie ? WY_MOST : WY_BEFORE_28;
            memcpy(tail, &shape, sizeof shape);
            r.rest.hash = bytes_hash(file + r.rest.at, r.rest.size);
            r.hash = bytes_hash(&r, offsetof(SaveRoot, hash));
            memcpy(file + SAVE_ROOT_AT(slot), &r, sizeof r);
            changed++;
        }
        const char* odd = tmp_path("tall-odd.hpbw");
        FILE* out = file ? fopen(odd, "wb") : NULL;
        if (out) { fwrite(file, 1, file_size, out); fclose(out); }
        free(file);
        flat_world(2);
        uint32_t flat = world_sum();
        if (lie) EXPECT(changed > 0 && out && !load_world(odd) && WY == WY_BEFORE_28 && world_sum() == flat);
        else EXPECT(changed > 0 && out && load_world(odd) && WY == WY_BEFORE_28 && block_at(5, 5, 5) == BRICKS);
        unlink(odd);
    }
    unlink(path);
    flat_world(3);
}

/* The free geography (terrain 2): a new world 384 high with the sea at 128,
 * its start on land, the sea, rivers over it and lakes, ranges and caves;
 * a column comes out the same whichever columns were made before it; the
 * save keeps the terrain, and one this game does not know is refused. */
static void test_geography(void) {
    current = "free geography";
    static Game gm;
    game_init(&gm);
    flat_world(2);
    world_chunks = 8;
    world_seed = 7;
    setenv("WARDLIGHT_TEST_TERRAIN", "2", 1);
    generate_world();
    unsetenv("WARDLIGHT_TEST_TERRAIN");
    EXPECT(world_terrain == TERRAIN_GEOGRAPHY && WY == WY_GEOGRAPHY && WATER_LEVEL == SEA_GEOGRAPHY);
    int mid = WX / 2;
    EXPECT(terrain_height(mid, mid) > WATER_LEVEL + 1); /* the start, on land */
    /* Over a wide square (as a world without a border would have it): all of it. */
    int was_chunks = world_chunks, sea = 0, river = 0, high = 0, top_ok = 1, same = 1;
    world_chunks = 2048;
    for (int i = 0; i < 128; i++)
        for (int j = 0; j < 128; j++) {
            int x = 2048 * CHUNK / 2 - 2048 + i * 32, z = 2048 * CHUNK / 2 - 2048 + j * 32;
            Geo g = geography_at(x, z), h = geography_at(x, z);
            same = same && g.ground == h.ground && g.water == h.water && g.top == h.top;
            sea += g.water == SEA_GEOGRAPHY && g.ground < SEA_GEOGRAPHY;
            river += g.water > SEA_GEOGRAPHY;
            high += g.ground > SEA_GEOGRAPHY + 150;
            top_ok = top_ok && g.ground <= WY_GEOGRAPHY - 12 && g.ground >= 4 && (g.water < 0 || g.water > g.ground);
        }
    world_chunks = was_chunks;
    EXPECT(same && top_ok && sea > 128 * 128 / 10 && river > 20 && high > 20);
    printf("  the free geography over 4096 x 4096 blocks: %d%% sea, %d of %d samples rivers or lakes over it, %d over 150 above it\n",
           sea * 100 / (128 * 128), river, 128 * 128, high);
    /* A column made: the ground as geography_at says, water over it to its top, caves under it. */
    int water_ok = 1, caves = 0;
    for (int ci = 0; ci < 8; ci++)
        for (int cj = 0; cj < 8; cj++)
            for (int k = 0; k < 4; k++) {
                int x = ci * CHUNK + 3 + k * 3, z = cj * CHUNK + 5 + k * 2;
                Geo g = geography_at(x, z);
                if (block_at(x, g.ground + 1, z) != (g.water > g.ground ? WATER : block_at(x, g.ground + 1, z))) water_ok = 0;
                for (int y = g.ground - 40; y < g.ground - 6; y++) caves += y > 3 && block_at(x, y, z) == AIR;
            }
    EXPECT(water_ok && caves > 0);
    /* The same column, made before or after its neighbours. */
    uint32_t first = 0, after = 0;
    {
        const Column* c = world_column(3, 3);
        for (int y = 0; y < WY; y++) first = (first ^ (uint32_t)column_get(c, 5, y, 7)) * 16777619u;
    }
    generate_world();
    EXPECT(world_terrain == TERRAIN_FIRST); /* a new world is the first terrain unless told */
    setenv("WARDLIGHT_TEST_TERRAIN", "2", 1);
    generate_world();
    unsetenv("WARDLIGHT_TEST_TERRAIN");
    for (int i = 2; i <= 4; i++)
        for (int j = 2; j <= 4; j++)
            if (i != 3 || j != 3) (void)world_column(i, j);
    {
        const Column* c = world_column(3, 3);
        for (int y = 0; y < WY; y++) after = (after ^ (uint32_t)column_get(c, 5, y, 7)) * 16777619u;
    }
    EXPECT(first == after);
    /* How long a column takes to make (this machine's; the M12 about four to five times). */
    {
        struct timespec t0, t1;
        clock_gettime(CLOCK_MONOTONIC, &t0);
        static Column made;
        for (int k = 0; k < 16; k++) column_from_seed(8, k % 8, 7 - k / 8, &made);
        clock_gettime(CLOCK_MONOTONIC, &t1);
        printf("  a column of the free geography made in %.2f ms (%zu bytes in memory)\n",
               ((t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6) / 16, column_bytes(&made));
        column_reset(&made, 0, AIR);
    }
    /* Saved: its terrain with it; opened, the columns nobody made come from the geography. */
    const char* path = tmp_path("geography.hpbw");
    Player p = {mid + 0.5f, (float)terrain_height(mid, mid) + 1, mid + 0.5f, 0, 0, 0, 0}, q = {0};
    unlink(path);
    int fx = 7 * CHUNK + 4, fz = 6 * CHUNK + 9, fresh_ground = terrain_height(fx, fz);
    EXPECT(slot_seen(&dims[0], 7, 6)->fresh && save_as(path, &p) && saved_file.root.terrain == TERRAIN_GEOGRAPHY);
    uint32_t sum = net_world_sum();
    flat_world(2);
    EXPECT(world_terrain == TERRAIN_FIRST && WATER_LEVEL == SEA_BEFORE_GEOGRAPHY);
    EXPECT(load_into(path, &q) && world_terrain == TERRAIN_GEOGRAPHY && WY == WY_GEOGRAPHY && WATER_LEVEL == SEA_GEOGRAPHY);
    EXPECT(net_world_sum() == sum && terrain_height(fx, fz) == fresh_ground && block_at(fx, fresh_ground, fz) != AIR);
    /* A terrain this game cannot make is not opened. */
    size_t size = 0;
    uint8_t* file = read_file(path, &size);
    int changed = 0;
    for (int slot = 0; file && slot < 2; slot++) {
        SaveRoot r;
        memcpy(&r, file + SAVE_ROOT_AT(slot), sizeof r);
        if (r.magic != SAVE_ROOT_MAGIC) continue;
        r.terrain = 3;
        r.hash = bytes_hash(&r, offsetof(SaveRoot, hash));
        memcpy(file + SAVE_ROOT_AT(slot), &r, sizeof r);
        changed++;
    }
    const char* odd = tmp_path("geography-odd.hpbw");
    if (file) write_file(odd, file, size, NULL, 0, NULL, 0);
    free(file);
    flat_world(2);
    EXPECT(changed && !load_world(odd));
    unlink(odd);
    unlink(path);
    world_shape(TERRAIN_FIRST);
    flat_world(3);
}

/* A file that is not a whole, valid save is refused and the world in
 * memory stays as it was. */
static void test_bad_saves(void) {
    current = "bad saves";
    flat_world(5);
    size_t size = 0;
    uint8_t* data = encode_world(&size);
    EXPECT(data != NULL);
    if (!data) return;
    SurvivalSave sv;
    memset(&sv, 0, sizeof sv);
    sv.size = sizeof sv;
    sv.food = sv.warmth = sv.health = 5;
    uint16_t carried[THING_TYPES] = {0};
    uint32_t no_chests[3] = {0, 0, 0}; /* no chests, no turned blocks, nothing lying about */
    PlayersSave nobody = {sizeof nobody, sizeof(PlayerSave), 0, {0}, 0, 0, 0, 0}; /* no other players */
    size_t tail_size = sizeof carried + sizeof sv + sizeof no_chests + sizeof nobody;
    uint8_t* tail = calloc(1, tail_size);
    memcpy(tail, carried, sizeof carried);
    memcpy(tail + sizeof carried, &sv, sizeof sv);
    memcpy(tail + sizeof carried + sizeof sv, no_chests, sizeof no_chests);
    memcpy(tail + sizeof carried + sizeof sv + sizeof no_chests, &nobody, sizeof nobody);
    /* The last version kept as one run of blocks and what follows it. */
    const SaveHeader good = {SAVE_MAGIC, 13, 4, 1, 9.5f, 7.0f, 9.5f, 0, 0, (uint32_t)size, 0.5f, 0,
                             (uint32_t)sizeof carried, 0, 0, 0};
    char path[1024];
    snprintf(path, sizeof path, "%s", tmp_path("bad.hpbw"));
    Player q = {1, 2, 3, 0, 0, 0, 0};

    flat_world(2);
    world_put(3, 3, 3, GLASS);
    uint32_t before = world_sum();
#define REFUSED() \
    do { \
        EXPECT(!load_into(path, &q)); \
        EXPECT(world_sum() == before && world_chunks == 4 && q.x == 1 && q.y == 2); \
    } while (0)

    write_file(path, &good, sizeof good, data, size, tail, tail_size);
    {
        Player ok = {0};
        EXPECT(load_into(path, &ok)); /* the file the cases below break is a good one */
        flat_world(2);
        world_put(3, 3, 3, GLASS);
    }
    EXPECT(!load_into(tmp_path("missing.hpbw"), &q));

    SaveHeader h = good;
    h.magic = 0x12345678u;
    write_file(path, &h, sizeof h, data, size, tail, tail_size);
    REFUSED();

    h = good;
    h.version = SAVE_VERSION + 1; /* from a newer game */
    write_file(path, &h, sizeof h, data, size, tail, tail_size);
    REFUSED();

    h = good;
    h.chunks = MAX_CHUNKS + 1;
    write_file(path, &h, sizeof h, data, size, tail, tail_size);
    REFUSED();

    h = good;
    h.chunks = 8; /* the data is of a smaller world */
    write_file(path, &h, sizeof h, data, size, tail, tail_size);
    REFUSED();

    h = good;
    h.data_size = 0xfffffff0u;
    write_file(path, &h, sizeof h, data, size, tail, tail_size);
    REFUSED();

    write_file(path, &good, sizeof good, data, size / 2, NULL, 0); /* cut short */
    REFUSED();
    write_file(path, &good, sizeof good / 2, NULL, 0, NULL, 0);
    REFUSED();
    write_file(path, &good, sizeof good, data, size, tail, sizeof carried); /* no survival part */
    REFUSED();

    h = good;
    h.inventory_size = 100000;
    write_file(path, &h, sizeof h, data, size, tail, tail_size);
    REFUSED();

    /* An item id, a zero run and too many cells in the block data. */
    uint8_t* broken = malloc(size + 2);
    memcpy(broken, data, size);
    broken[1] = STICK;
    write_file(path, &good, sizeof good, broken, size, tail, tail_size);
    REFUSED();
    memcpy(broken, data, size);
    broken[0] = 0;
    write_file(path, &good, sizeof good, broken, size, tail, tail_size);
    REFUSED();
    memcpy(broken, data, size);
    broken[size] = 9;
    broken[size + 1] = STONE;
    h = good;
    h.data_size = (uint32_t)size + 2;
    write_file(path, &h, sizeof h, broken, size + 2, tail, tail_size);
    REFUSED();
#undef REFUSED

    /* Odd numbers in a file that is otherwise whole are brought into range. */
    carried[STONE] = 60000;
    sv.food = 900.0f;
    sv.health = -3.0f;
    memcpy(tail, carried, sizeof carried);
    memcpy(tail + sizeof carried, &sv, sizeof sv);
    write_file(path, &good, sizeof good, data, size, tail, tail_size);
    EXPECT(load_into(path, &q));
    EXPECT(me->inventory[STONE] == MAX_CARRIED && me->food == MAX_FOOD && me->health == 10.0f);

    /* A block of a mod that is gone becomes stone instead of breaking the world. */
    memcpy(broken, data, size);
    broken[1] = 40;
    write_file(path, &good, sizeof good, broken, size, tail, tail_size);
    EXPECT(load_into(path, &q));
    EXPECT(block_at(0, 0, 0) == STONE);

    free(broken);
    free(tail);
    free(data);
}

/* A save writes only what changed, never over what the last save uses,
 * and a damaged file opens as the save before it or not at all. */
/* A column far away, as the save keeps it, may leave memory altogether
 * (memory.c, at a deeper cut) and come back from the save's file: read the
 * same, saved in place without being read, and copied into another file.
 * The file stays readable while the world is its, even deleted. A save
 * of 28 lists only the chunks it keeps. */
static void test_chunks_on_disk(void) {
    current = "chunks on the disk";
    static Game gm;
    game_init(&gm);
    flat_world(2);
    world_chunks = 8;
    world_seed = 3;
    generate_world();
    for (int k = 0; k < 12; k++) (void)block_at(k / 4 * CHUNK + 3, 5, k % 4 * CHUNK + 3); /* 12 of the 64 made */
    set_block(3, 30, 3, LAMP);
    count_lamps();
    int lamps = slot_seen(&dims[0], 0, 0)->lamps;
    uint32_t sum = net_world_sum();
    const char* path = tmp_path("disk.hpbw");
    const char* other = tmp_path("disk-other.hpbw");
    Player p = {60.5f, 30, 60.5f, 0, 0, 0, 0};
    unlink(path);
    unlink(other);
    EXPECT(save_as(path, &p) && saved_file.root.index.size == 12 * sizeof(IndexEntry) && dim_columns_made(&dims[0]) == 12);
    /* Put away, then out of memory: only where the file has it. */
    EXPECT(dim_pack(&dims[0]) && slot_seen(&dims[0], 0, 0)->packed);
    seats[0].body = p;
    seats[0].used = 1;
    seats[0].dim = 0;
    int gone = memory_to_disk(8, 100);
    const Slot* s = slot_seen(&dims[0], 0, 0);
    EXPECT(gone == 12 && !s->column && !s->packed && s->disk.size && dim_block_bytes(&dims[0]) == 0);
    printf("  12 columns as the save keeps them, out of memory: %zu bytes of blocks left\n", dim_block_bytes(&dims[0]));
    count_lamps();
    EXPECT(slot_seen(&dims[0], 0, 0)->lamps == lamps && net_world_sum() == sum && block_at(3, 30, 3) == LAMP);
    /* Back in memory and out again, then saved in place: not one byte of the chunks written. */
    dim_pack(&dims[0]);
    memory_to_disk(8, 100);
    long before = save_written;
    EXPECT(save_as(path, &p) && save_written - before < 4096 && net_world_sum() == sum);
    /* Deleted while the world is its: still read, and saved into another file whole. */
    unlink(path);
    EXPECT(net_world_sum() == sum && save_as(other, &p) && net_world_sum() == sum);
    flat_world(2);
    EXPECT(load_into(other, &p) && net_world_sum() == sum && block_at(3, 30, 3) == LAMP && dim_columns_made(&dims[0]) == 12);
    /* A column that changed is not let go: it is not what the file has. */
    set_block(4, 30, 4, PLANKS);
    dim_pack(&dims[0]);
    EXPECT(!column_to_disk(&dims[0], 0, 0) && slot_seen(&dims[0], 0, 0)->packed && column_to_disk(&dims[0], 1, 1));
    EXPECT(save_as(other, &p) && column_to_disk(&dims[0], 0, 0) && block_at(4, 30, 4) == PLANKS);
    seats[0].used = 0;
    unlink(other);
    flat_world(3);
}

/* Lets go of d's regions, its blocks let go of first (the tests'). */
static void regions_drop(Dim* d) {
    dim_free_blocks(d);
    for (int k = 0; k < d->regions_side * d->regions_side; k++) {
        free(d->regions[k]);
        d->regions[k] = NULL;
    }
}

/* The regions of chunks d has made a slot table for. */
static int regions_held(const Dim* d) {
    int n = 0;
    for (int k = 0; k < d->regions_side * d->regions_side; k++) n += d->regions[k] != NULL;
    return n;
}

/* What goes over a whole place (counting its lamps, saving it, opening
 * it, the memory cuts, how many columns were made) walks only the chunks
 * it holds: a world without a border is wide, and a chunk nobody has been
 * near has no slot. */
static void test_walks_only_held(void) {
    current = "only the chunks held are walked";
    flat_world(2);
    regions_drop(&dims[0]); /* (the tests before left regions behind: a world never frees them) */
    world_chunks = 24;
    world_seed = 5;
    generate_world();
    EXPECT(regions_held(&dims[0]) == 0);
    set_block(20 * CHUNK + 3, 40, 20 * CHUNK + 3, LAMP); /* chunk 20, 20: the last region */
    EXPECT(regions_held(&dims[0]) == 1);
    count_lamps();
    int lamps = slot_seen(&dims[0], 20, 20)->lamps; /* the lamp, and the pedra-lume the seed put there */
    EXPECT(regions_held(&dims[0]) == 1 && lamps >= 1 && lamps_near(20, 20));
    EXPECT(dim_columns_made(&dims[0]) == 1);
    const char* path = tmp_path("held.hpbw");
    Player p = {20 * CHUNK + 3.5f, 41, 20 * CHUNK + 3.5f, 0, 0, 0, 0};
    unlink(path);
    EXPECT(save_as(path, &p) && saved_file.root.index.size == sizeof(IndexEntry) && regions_held(&dims[0]) == 1);
    EXPECT(SAVED_PIECE(20 * 24 + 20).size && !SAVED_PIECE(0).size);
    seats[0].body = (Player){0};
    seats[0].used = 1;
    seats[0].dim = 0;
    EXPECT(memory_put_away(0, 100) == 1 && memory_to_disk(0, 100) == 1 && regions_held(&dims[0]) == 1);
    EXPECT(block_at(20 * CHUNK + 3, 40, 20 * CHUNK + 3) == LAMP && regions_held(&dims[0]) == 1);
    uint32_t sum = net_world_sum();
    flat_world(2);
    regions_drop(&dims[0]);
    EXPECT(load_into(path, &p) && dim_columns_made(&dims[0]) == 1 && regions_held(&dims[0]) == 1);
    count_lamps(); /* (as the game does after opening a world) */
    EXPECT(regions_held(&dims[0]) == 1 && slot_seen(&dims[0], 20, 20)->lamps == lamps);
    EXPECT(net_world_sum() == sum);
    seats[0].used = 0;
    unlink(path);
    flat_world(3);
}

/* The beacons, the villages, the portal and the station are in the heart
 * of the world (world.c), round the start: the whole of a world of today,
 * the middle of a wider one (here a heart of 8 in a world of 16). */
static int in_heart(int x, int z) { return x >= HEART_X0 && z >= HEART_Z0 && x < HEART_X0 + HEART_W && z < HEART_Z0 + HEART_W; }

static void test_heart(void) {
    current = "the heart of the world";
    flat_world(2);
    world_chunks = 24;
    EXPECT(HEART_X0 == 0 && HEART_Z0 == 0 && HEART_W == WX); /* today's worlds: all heart, nothing moves */
    world_chunks = 16;
    world_seed = 11;
    generate_world();
    heart_most = 8;
    EXPECT(HEART_W == 8 * CHUNK && HEART_X0 == 4 * CHUNK && HEART_X0 + HEART_W / 2 == WX / 2);
    int x, z, inside = 1, far = 1;
    for (int k = 0; k < BEACONS; k++) {
        beacon_spot(k, &x, &z);
        inside = inside && in_heart(x, z);
        far = far && abs(x - WX / 2) + abs(z - WZ / 2) >= HEART_W / 4; /* away from the start */
    }
    EXPECT(inside && far);
    EXPECT(villages() == 2);
    for (int v = 0; v < villages(); v++) {
        village_center(v, &x, &z);
        EXPECT(in_heart(x, z));
    }
    portal_spot(&x, &z);
    EXPECT(in_heart(x, z));
    place_station();
    EXPECT(station_y >= 0 && in_heart(station_x, station_z));
    printf("  a heart of %d blocks from %d in a world of %d: the station at %d %d\n", HEART_W, HEART_X0, WX, station_x, station_z);
    heart_most = 24;
    flat_world(3);
}

/* A new world's beacons stand in the Altamar's towers (plans.c): the
 * floor on the ground, stone under it where the ground fell away, the
 * trees round the deck cleared, the beacon where find_beacons looks; where
 * the ground is too high for one, the pillar of before. */
static void test_beacon_towers(void) {
    current = "beacon towers";
    flat_world(10);
    world_seed = 4;
    int x, z;
    beacon_spot(0, &x, &z);
    world_put(x, 9, z, AIR);          /* a hole under its middle */
    world_put(x + 1, 8, z - 2, AIR);  /* and under its wall, deeper */
    world_put(x + 1, 9, z - 2, AIR);
    world_put(x + 5, 12, z, LEAVES);  /* a tree by its deck */
    world_put(x + 7, 12, z, LEAVES);  /* one farther, left be */
    place_beacons();
    find_beacons();
    int tall = tower_height(10);
    EXPECT(tall == TOWER_TALL && beacon_y[0] == 10 + tall - 3 && block_at(x, beacon_y[0], z) == BEACON_OFF);
    EXPECT(block_at(x, 10, z) == CONCRETE && block_at(x, 9, z) == STONE && block_at(x + 1, 8, z - 2) == STONE && block_at(x + 1, 9, z - 2) == STONE);
    EXPECT(block_at(x, 11, z + 2) == AIR && block_at(x, 12, z + 2) == AIR && block_at(x, 13, z + 2) == SIGN); /* the door, its sign over it */
    EXPECT(block_at(x, 11, z) == METAL && block_at(x + 2, 11, z) == CONCRETE); /* the pillar, the wall */
    EXPECT(block_at(x + 5, 12, z) == AIR && block_at(x + 7, 12, z) == LEAVES);
    int towers = 0;
    for (int k = 0; k < BEACONS; k++) towers += beacon_y[k] == 10 + tall - 3;
    EXPECT(towers == BEACONS);
    /* The ground too high for a tower under the top of the world: the pillar. */
    flat_world(WY - 2 - TOWER_LOWEST + 1);
    world_seed = 4;
    place_beacons();
    find_beacons();
    int g = WY - 2 - TOWER_LOWEST + 1;
    EXPECT(!tower_height(g) && beacon_y[0] == g + 4 && block_at(x, g + 1, z) == STONE_BRICKS);
    flat_world(3);
}

/* The journal of a column (world.c, Journal): what the rules put far from
 * everyone in a column that waits goes in its journal, and the column
 * stays out of memory; whoever looks sees it, the column wakes with it as
 * if each block had been put then, and the save keeps it beside the
 * columns (version 34), so a column that only gained a journal is not
 * written again. */
static void test_column_journal(void) {
    current = "the journal of a column";
    static Game gm;
    game_init(&gm);
    flat_world(2);
    world_chunks = 8;
    world_seed = 9;
    generate_world();
    int x = 5 * CHUNK + 3, z = 5 * CHUNK + 4, g = ground_top(x, z);
    for (int k = 0; k < 4; k++) (void)block_at(5 * CHUNK + k, 5, 5 * CHUNK); /* made */
    EXPECT(dim_pack(&dims[0]) && !slot_seen(&dims[0], 5, 5)->column && slot_seen(&dims[0], 5, 5)->packed);
    int woken = dims[0].woken;
    /* A simple block far away: in the journal, the column still waiting. */
    EXPECT(world_put_far(x, g + 1, z, PLANKS, 0));
    const Slot* s = slot_seen(&dims[0], 5, 5);
    EXPECT(!s->column && s->journal && s->journal->count == 1 && journal_total == 1 && dims[0].woken == woken);
    EXPECT(block_peek(x, g + 1, z) == PLANKS && column_get(column_peek(&dims[0], 5, 5), x % CHUNK, g + 1, z % CHUNK) == PLANKS);
    EXPECT(world_put_far(x, g + 1, z, BRICKS, 0) && s->journal->count == 1 && block_peek(x, g + 1, z) == BRICKS); /* the cell's own entry */
    int half = MAKE_FORM(SHAPE_HALF, DIR_PZ, 0);
    EXPECT(world_put_far(x + 1, g + 1, z, PLANKS, half) && form_peek(x + 1, g + 1, z) == half && s->journal->count == 2);
    EXPECT(world_put_far(x, g, z, AIR, 0) && block_peek(x, g, z) == AIR && !s->column); /* taken too */
    EXPECT(s->news && s->dirty == 2 && dims[0].woken == woken);
    uint32_t peeked = net_world_sum();
    /* What the laws move (fire) does not fit: as set_block, the column waiting again after, its journal laid. */
    EXPECT(world_put_far(x + 2, g + 1, z, CAMPFIRE, 0) && !s->column && s->packed && !s->journal && journal_total == 0);
    EXPECT(block_peek(x + 2, g + 1, z) == CAMPFIRE && block_peek(x, g + 1, z) == BRICKS && form_peek(x + 1, g + 1, z) == half);
    EXPECT(s->lamps >= 1);
    world_put_far(x + 2, g + 1, z, AIR, 0);
    EXPECT(net_world_sum() == peeked && !s->column);
    /* A lamp, a Lamp-post and a chest put far away go in the journal, and
     * what they keep outside the column is there at once: the Lamp-post's
     * record and the zones, the light counted; a chest's record is made
     * when it is first opened. Taken away, the Lamp-post's record goes. */
    reset_lampposts();
    reset_chests();
    int lamps_before = s->lamps;
    uint32_t wards_before = wards_changes;
    EXPECT(world_put_far(x + 4, g + 1, z, LAMP, 0) && s->journal && !s->column && s->lamps == lamps_before + 1);
    EXPECT(world_put_far(x + 5, g + 1, z, LAMPPOST, 0) && !s->column && lamppost_at(x + 5, g + 1, z) >= 0 && wards_changes != wards_before);
    EXPECT(s->lamps == lamps_before + 2 && block_peek(x + 5, g + 1, z) == LAMPPOST);
    count_lamps(); /* counted again: the journal laid over what waits */
    EXPECT(s->lamps == lamps_before + 2 && !s->column);
    EXPECT(world_put_far(x + 6, g + 1, z, CHEST, 0) && !s->column && chest_at(x + 6, g + 1, z) < 0);
    EXPECT(world_put_far(x + 5, g + 1, z, AIR, 0) && lamppost_at(x + 5, g + 1, z) < 0 && !s->column && s->lamps == lamps_before + 1);
    EXPECT(world_put_far(x + 4, g + 1, z, AIR, 0) && s->lamps == lamps_before && !s->column);
    /* A chest that keeps things is not replaced so: set_block takes it. */
    EXPECT(chest_for(x + 6, g + 1, z) >= 0 && s->column && !s->journal); /* (opened: the column woke with its journal) */
    EXPECT(dim_pack(&dims[0]) && !s->column);
    EXPECT(world_put_far(x + 6, g + 1, z, AIR, 0) && !s->column && !s->journal && block_peek(x + 6, g + 1, z) == AIR);
    reset_lampposts();
    reset_chests();
    /* A column nobody had been near: made once, the block put, waiting again, with no journal. */
    int fx = 6 * CHUNK + 2, fz = 2 * CHUNK + 2;
    EXPECT(slot_seen(&dims[0], 6, 2)->fresh);
    EXPECT(world_put_far(fx, 20, fz, STONE_BRICKS, 0));
    const Slot* f = slot_seen(&dims[0], 6, 2);
    EXPECT(!f->fresh && !f->column && f->packed && !f->journal && block_peek(fx, 20, fz) == STONE_BRICKS);
    /* The same block again: nothing at all. */
    EXPECT(world_put_far(x, g + 1, z, BRICKS, 0) && !s->journal && !s->column);
    /* Saved: the column that only gained a journal is not written again. */
    const char* path = tmp_path("journal.hpbw");
    Player p = {60.5f, 30, 60.5f, 0, 0, 0, 0}, q = {0};
    unlink(path);
    EXPECT(save_as(path, &p));
    Piece was = slot_seen(&dims[0], 5, 5)->disk;
    EXPECT(world_put_far(x, g + 2, z, GLASS, 0) && world_put_far(x + 3, g + 1, z, ROOF, 0));
    long before = save_written;
    EXPECT(save_as(path, &p) && save_written - before < 2048);
    EXPECT(slot_seen(&dims[0], 5, 5)->disk.at == was.at && slot_seen(&dims[0], 5, 5)->disk.hash == was.hash);
    uint32_t sum = net_world_sum();
    flat_world(2);
    EXPECT(load_into(path, &q) && journal_total == 2 && slot_seen(&dims[0], 5, 5)->journal && !slot_seen(&dims[0], 5, 5)->column);
    EXPECT(net_world_sum() == sum && block_peek(x, g + 2, z) == GLASS);
    /* It wakes as if each block had been put then. */
    EXPECT(block_at(x, g + 2, z) == GLASS && block_at(x, g + 1, z) == BRICKS && block_at(x + 3, g + 1, z) == ROOF && block_at(x, g, z) == AIR);
    EXPECT(form_at(x + 1, g + 1, z) == half && !slot_seen(&dims[0], 5, 5)->journal && journal_total == 0 && net_world_sum() == sum);
    /* A column's journal full: the column wakes, takes the block and waits again. */
    EXPECT(dim_pack(&dims[0]));
    int put = 0;
    for (int k = 0; k <= JOURNAL_COLUMN_MOST; k++)
        put += world_put_far(5 * CHUNK + k % CHUNK, 30 + k / (CHUNK * CHUNK), 5 * CHUNK + k / CHUNK % CHUNK, STONE, 0);
    s = slot_seen(&dims[0], 5, 5);
    EXPECT(put == JOURNAL_COLUMN_MOST + 1 && !s->column && (!s->journal || s->journal->count < JOURNAL_COLUMN_MOST));
    EXPECT(block_peek(5 * CHUNK, 30, 5 * CHUNK) == STONE && block_peek(5 * CHUNK + JOURNAL_COLUMN_MOST % CHUNK, 30 + JOURNAL_COLUMN_MOST / (CHUNK * CHUNK), 5 * CHUNK + JOURNAL_COLUMN_MOST / CHUNK % CHUNK) == STONE);
    /* Sent to a player: the column comes into memory first, its journal in it. */
    EXPECT(world_put_far(x, 40, z, PLASTER, 0) && slot_seen(&dims[0], 5, 5)->journal);
    static uint8_t chunk[CHUNK_ENCODED_MAX];
    static Column got;
    size_t size = net_encode_chunk(5, 5, chunk);
    EXPECT(slot_seen(&dims[0], 5, 5)->column && !slot_seen(&dims[0], 5, 5)->journal && decode_column(chunk, size, &got) &&
           column_get(&got, x % CHUNK, 40, z % CHUNK) == PLASTER);
    /* A save's journals hold only what can be one. */
    EXPECT(dim_pack(&dims[0]));
    static uint8_t bad[sizeof(JournalColumn) + 5 * sizeof(JournalEntry)];
    JournalColumn jc = {5, 5, 5, 0};
    JournalEntry entries[5] = {{(uint8_t)(3 * CHUNK + 4), PLANKS, 41, 0, 0},  /* kept */
                               {(uint8_t)(3 * CHUNK + 4), CAMPFIRE, 42, 0, 0}, /* fire: the laws move it */
                               {(uint8_t)(3 * CHUNK + 4), PLANKS, (uint16_t)WY, 0, 0}, /* over the world */
                               {(uint8_t)(3 * CHUNK + 4), PLANKS, 43, (uint8_t)(FORM_CARVED | 1), 0}, /* carved */
                               {(uint8_t)(3 * CHUNK + 4), PLANKS, 44, 0, 7}};  /* not zero */
    memcpy(bad, &jc, sizeof jc);
    memcpy(bad + sizeof jc, entries, sizeof entries);
    SaveRest* r = calloc(1, sizeof *r);
    r->journals = bad;
    r->journal_columns = 1;
    int had = journal_total;
    journals_loaded(r);
    free(r);
    EXPECT(journal_total == had + 1 && block_peek(5 * CHUNK + 3, 41, 5 * CHUNK + 4) == PLANKS && block_peek(5 * CHUNK + 3, 42, 5 * CHUNK + 4) == AIR);
    unlink(path);
    flat_world(3);
    EXPECT(journal_total == 0);
}

/* A new world of the game has the free geography (terrain 2), WY_GEOGRAPHY
 * high with its sea at SEA_GEOGRAPHY; WARDLIGHT_TEST_TERRAIN picks either,
 * and a world keeps what it was made with. */
static void test_new_world_terrain(void) {
    current = "a new world's terrain";
    int was = world_new_default;
    world_new_default = TERRAIN_GEOGRAPHY; /* the game's */
    flat_world(2);
    world_chunks = 4;
    world_seed = 3;
    generate_world();
    EXPECT(world_terrain == TERRAIN_GEOGRAPHY && dims[0].height == WY_GEOGRAPHY && dims[0].sea == SEA_GEOGRAPHY);
    int x = WX / 2, z = WZ / 2, g = ground_top(x, z);
    EXPECT(g > 0 && g < WY && terrain_height(x, z) >= 0);
    setenv("WARDLIGHT_TEST_TERRAIN", "1", 1);
    generate_world();
    EXPECT(world_terrain == TERRAIN_FIRST && dims[0].height == WY_BEFORE_28 && dims[0].sea == SEA_BEFORE_GEOGRAPHY);
    setenv("WARDLIGHT_TEST_TERRAIN", "7", 1); /* none such: the game's */
    generate_world();
    EXPECT(world_terrain == TERRAIN_GEOGRAPHY && dims[0].height == WY_GEOGRAPHY);
    unsetenv("WARDLIGHT_TEST_TERRAIN");
    /* A client in a place 48 high (the other side, a laboratory) leaves the
     * world's Light, Lamp-posts and station as an honest host sends them,
     * however high the world is. */
    static Game gm;
    game_init(&gm);
    flat_world(2);
    EXPECT(WY == WY_BEFORE_28);
    haven_x = 40, haven_y = 200, haven_z = 40;
    lamppost_here[0] = 1, lamppost_x[0] = 30, lamppost_y[0] = 210, lamppost_z[0] = 30;
    station_x = 50, station_y = 190, station_z = 50;
    net_mend_state(&gm);
    EXPECT(haven_y == 200 && lamppost_y[0] == 210 && station_y == 190);
    haven_y = WY_MOST; /* past any world: mended */
    net_mend_state(&gm);
    EXPECT(haven_y == -1);
    haven_y = -1;
    lamppost_here[0] = 0, lamppost_x[0] = lamppost_y[0] = lamppost_z[0] = 0;
    station_y = -1;
    world_new_default = was;
    flat_world(3);
}

/* Carvings cut into pieces of 4 x 4 x 4 little cubes (world.c,
 * PieceDict): a column that waits keeps each carving as its pieces'
 * numbers, each piece kept once in the world's dictionary, which the save
 * keeps (version 37); another player is sent the cubes. */
static void test_carving_pieces(void) {
    current = "carvings in pieces";
    static uint8_t a8[64], a16[512], b8[64], back[512];
    static uint8_t bytes[COLUMN_ENCODED_MAX], whole[COLUMN_ENCODED_MAX];
    static Column cells, forms;
    static CarvingsAll cv_all;
    Carvings* cv = &cv_all.c;
    int ok = 1, res = 0, has = 0;
    /* The pieces: the empty and the full are 0 and 1, kept by none; the same cubes the same number. */
    PieceDict d = {NULL, 2, 0, NULL, 0};
    EXPECT(piece_of(&d, 0) == 0 && piece_of(&d, ~0ull) == 1 && d.count == 2);
    uint32_t p = piece_of(&d, 0x1234), q = piece_of(&d, 0x5678);
    EXPECT(p == 2 && q == 3 && piece_of(&d, 0x1234) == 2 && d.count == 4 && piece_bits(&d, 3, &ok) == 0x5678 && ok);
    EXPECT(piece_bits(&d, 4, &ok) == 0 && !ok); /* none such */
    for (uint64_t k = 0; k < 3000; k++) piece_of(&d, k * 0x9e3779b97f4a7c15ull + 7); /* the table grows */
    ok = 1;
    EXPECT(piece_of(&d, 0x1234) == 2 && piece_bits(&d, 1000, &ok) != 0 && ok);
    pieces_clear(&d);
    /* Cut into pieces and laid back, the same cubes, at 8 and at 16. */
    for (int k = 0; k < 64; k++) a8[k] = (uint8_t)(k * 37 + 11), b8[k] = (uint8_t)(k < 32 ? 0xFF : 0);
    for (int k = 0; k < 512; k++) a16[k] = (uint8_t)(k * 53 + 3);
    memset(back, 0, sizeof back);
    for (int pi = 0; pi < 2; pi++)
        for (int pj = 0; pj < 2; pj++)
            for (int pk = 0; pk < 2; pk++) piece_lay(back, 8, pi, pj, pk, piece_cut(a8, 8, pi, pj, pk));
    EXPECT(memcmp(back, a8, 64) == 0);
    for (int pi = 0; pi < 4; pi++)
        for (int pj = 0; pj < 4; pj++)
            for (int pk = 0; pk < 4; pk++) piece_lay(back, 16, pi, pj, pk, piece_cut(a16, 16, pi, pj, pk));
    EXPECT(memcmp(back, a16, 512) == 0);
    /* A column with carvings: as pieces it takes less than as cubes, and reads back the same. */
    flat_world(3);
    pieces_clear(&world_pieces);
    world_put(20, 4, 20, STONE), world_put(21, 4, 20, STONE), world_put(22, 4, 20, STONE);
    EXPECT(carve_block(20, 4, 20, 8, a8) && carve_block(21, 4, 20, 16, a16) && carve_block(22, 4, 20, 8, b8));
    const Slot* s = slot_seen(&dims[0], 1, 1);
    size_t n = encode_column(s->column, s->forms, s->carvings, bytes);
    uint32_t kept = world_pieces.count;
    carvings_whole = 1;
    size_t w = encode_column(s->column, s->forms, s->carvings, whole);
    carvings_whole = 0;
    EXPECT(n < w && kept > 2 && decode_column_all(bytes, n, &cells, &forms, &has, cv) && cv->count == 3);
    EXPECT(memcmp(cv->bits + cv->at[0], a8, 64) == 0 && memcmp(cv->bits + cv->at[1], a16, 512) == 0 && memcmp(cv->bits + cv->at[2], b8, 64) == 0);
    printf("  three carvings (8, 16, 8) of a column: %zu bytes as pieces, %zu as cubes; %u pieces kept\n", n, w, kept - 2);
    /* The same carving in another column: no piece more. */
    world_put(40, 4, 40, STONE);
    EXPECT(carve_block(40, 4, 40, 16, a16));
    const Slot* t = slot_seen(&dims[0], 2, 2);
    encode_column(t->column, t->forms, t->carvings, bytes + n);
    EXPECT(world_pieces.count == kept);
    /* Without the dictionary the pieces cannot be read; as cubes they can (another player). */
    PieceDict none = {NULL, 2, 0, NULL, 0};
    pieces = &none;
    EXPECT(!decode_column_all(bytes, n, &cells, &forms, &has, cv) && decode_column_all(whole, w, &cells, &forms, &has, cv));
    pieces = &world_pieces;
    /* Put away (as pieces), and sent to a player as cubes. */
    uint32_t sum = net_world_sum();
    EXPECT(dim_pack(&dims[0]) && slot_seen(&dims[0], 1, 1)->packed && slot_seen(&dims[0], 1, 1)->packed_size == n);
    static uint8_t chunk[CHUNK_ENCODED_MAX];
    act_in(0);
    size_t sent = net_encode_chunk(1, 1, chunk);
    pieces = &none;
    EXPECT(sent == w && decode_column_all(chunk, sent, &cells, &forms, &has, cv) && cv->count == 3);
    pieces = &world_pieces;
    /* Saved and opened again: the dictionary is the save's. */
    const char* path = tmp_path("pieces-of-carvings.hpbw");
    Player pl = {9.5f, 7.0f, 9.5f, 0, 0, 0, 0}, ql = {0};
    unlink(path);
    EXPECT(save_as(path, &pl));
    pieces_clear(&world_pieces);
    piece_of(&world_pieces, 0xabcdef); /* another world's piece: gone when the save is opened */
    flat_world(2);
    EXPECT(load_into(path, &ql) && world_pieces.count == kept && net_world_sum() == sum);
    EXPECT(carving_at(21, 4, 20, &res, back) && res == 16 && memcmp(back, a16, 512) == 0);
    EXPECT(carving_at(20, 4, 20, &res, back) && res == 8 && memcmp(back, a8, 64) == 0);
    /* A new carving in a column in memory, saved at once: its pieces go in the dictionary the save writes. */
    for (int k = 0; k < 512; k++) a16[k] = (uint8_t)(k * 29 + 101);
    world_put(23, 4, 20, STONE);
    EXPECT(carve_block(23, 4, 20, 16, a16) && slot_seen(&dims[0], 1, 1)->column && save_as(path, &pl));
    flat_world(2);
    EXPECT(load_into(path, &ql) && carving_at(23, 4, 20, &res, back) && res == 16 && memcmp(back, a16, 512) == 0);
    /* A save that is not whole (cut in half) leaves the world's dictionary as it was. */
    uint32_t now = world_pieces.count;
    size_t size = 0;
    uint8_t* file = read_file(path, &size);
    FILE* f = file ? fopen(path, "wb") : NULL;
    if (f) {
        fwrite(file, 1, size / 2, f);
        fclose(f);
    }
    free(file);
    EXPECT(f && !load_into(path, &ql) && world_pieces.count == now && pieces == &world_pieces);
    unlink(path);
    /* The chisel at 16 (chisel_res): a cube of 16 out of a whole block, and
     * then the one under it; a block carved at 8 is cut as its cubes of 8
     * made two of 16 each way. */
    flat_world(3);
    world_put(20, 4, 20, STONE_BRICKS);
    me->body = (Player){20.53f, 6.0f, 20.53f, 0, 0, -1.5707f, 1};
    int res_was = chisel_res;
    chisel_res = 16;
    int hit[3], before[3], cube[3];
    EXPECT(raycast(&me->body, hit, before) && hit[1] == 4 && chisel_aim(&me->body, hit, cube) && cube[0] == 8 && cube[1] == 15 && cube[2] == 8);
    EXPECT(chisel_take(20, 4, 20, cube) == CUT_DONE && carving_at(20, 4, 20, &res, back) && res == 16);
    EXPECT(!bit_at(back, 16, 8, 15, 8) && bit_at(back, 16, 8, 14, 8) && bit_at(back, 16, 9, 15, 8));
    EXPECT(chisel_aim(&me->body, hit, cube) && cube[1] == 14);
    world_put(21, 4, 20, STONE_BRICKS);
    EXPECT(carve_block(21, 4, 20, 8, a8) && cell_bits(21, 4, 20, 16, back));
    static uint8_t eight[CUBES_BYTES];
    cell_cubes(21, 4, 20, eight);
    int same = 1;
    for (int i = 0; i < 16; i++)
        for (int j = 0; j < 16; j++)
            for (int k = 0; k < 16; k++) same = same && bit_at(back, 16, i, j, k) == CUBE_AT(eight, i / 2, j / 2, k / 2);
    EXPECT(same);
    chisel_res = res_was;
    flat_world(3);
}

/* Pieces made by their steps (made.c): designs kept once in the world's
 * dictionary; pieces in the list of the region they start in, found by
 * their box, loose when put (fixed in a world that has them so), moved,
 * fixed, taken, and kept by the save (version 39). */
static void test_made_pieces(void) {
    current = "pieces made by their steps";
    flat_world(3);
    world_chunks = 24; /* (two regions of chunks along x) */
    generate_world();
    world_shape(TERRAIN_FIRST);
    /* Designs: the same twice is one; what cannot be one is refused. */
    MadeStep pipe[2] = {{MADE_ROUND, 24, 5, 0}, {MADE_LINE, 5 * MADE_UNIT, 0, 0}};
    MadeStep wheel[3] = {{MADE_ROUND, 5, 0, 0}, {MADE_LINE, 16, 0, 0}, {MADE_WHEEL, 48, 6, 6}};
    int dp = made_design(pipe, 2, METAL, NULL, 0), dw = made_design(wheel, 3, WOOD, NULL, 0);
    EXPECT(dp == 0 && dw == 1 && made_design(pipe, 2, METAL, NULL, 0) == 0 && made_design_count == 2);
    EXPECT(made_design(pipe, 2, WOOD, NULL, 0) == 2 && made_designs[dp].reach == 5 * MADE_UNIT + 24);
    MadeStep bad[5][1] = {{{MADE_KINDS, 1, 0, 0}}, {{MADE_LINE, 0, 0, 0}}, {{MADE_ROUND, 10, 11, 0}},
                          {{MADE_BEND, 64, 0, 0}}, {{MADE_LINE, MADE_REACH_MOST + 1, 0, 0}}};
    int refused = 0;
    for (int k = 0; k < 5; k++) refused += made_design(bad[k], 1, METAL, NULL, 0) < 0;
    EXPECT(refused == 5 && made_design(pipe, 2, AIR, NULL, 0) < 0 && made_design(pipe, 0, METAL, NULL, 0) < 0);
    /* A cart: a frame and four times the same wheel; a part must be a design already. */
    MadePart wheels[4] = {{(uint16_t)dw, {0, 0, 0}, 0, 0}, {(uint16_t)dw, {0, 0, 128}, 0, 0}, {(uint16_t)dw, {128, 0, 0}, 0, 0}, {(uint16_t)dw, {128, 0, 128}, 0, 0}};
    int cart = made_design(pipe, 2, PLANKS, wheels, 4);
    MadePart none[1] = {{999, {0, 0, 0}, 0, 0}};
    EXPECT(cart == 3 && made_designs[cart].parts == 4 && made_design(pipe, 2, PLANKS, none, 1) < 0);
    EXPECT(made_designs[cart].reach >= 256 + made_designs[dw].reach);
    /* Put: loose, where it is put; fixed in a world that has them so. */
    int32_t at[3] = {253 * MADE_UNIT, 20 * MADE_UNIT, 40 * MADE_UNIT}; /* by the edge of the first region (256): its box past it */
    uint32_t a = made_put(dp, at, 64, 0, 0);
    parts_born_fixed = 1;
    int32_t at2[3] = {100 * MADE_UNIT, 20 * MADE_UNIT, 100 * MADE_UNIT};
    uint32_t b = made_put(dw, at2, 0, 0, 0);
    parts_born_fixed = 0;
    int32_t under[3] = {100 * MADE_UNIT, -MADE_UNIT, 100 * MADE_UNIT};
    EXPECT(a == 1 && b == 2 && made_count == 2 && !(made_find(a)->flags & MADE_FIXED) && (made_find(b)->flags & MADE_FIXED));
    /* Counted in memory: the first region's list, room for 8, and the dictionary's for 64 designs. */
    EXPECT(made_bytes() == 64 * sizeof(MadeDesign) + sizeof(MadeList) + 8 * sizeof(Made));
    printf("  a piece %zu bytes, a design %zu; two pieces and four designs hold %zu\n", sizeof(Made), sizeof(MadeDesign), made_bytes());
    EXPECT(!made_put(dp, under, 0, 0, 0) && !made_put(99, at, 0, 0, 0) && !made_put(dp, at, MADE_TURN + 1, 0, 0));
    /* Found by its box, from the next region too (the pipe reaches past 256). */
    Made* found[8];
    int lo[3] = {257, 19, 39}, hi[3] = {258, 21, 41}, far_lo[3] = {300, 0, 300}, far_hi[3] = {310, 40, 310};
    EXPECT(made_near(lo, hi, found, 8) >= 1 && found[0]->id == a && made_near(far_lo, far_hi, found, 8) == 0);
    /* Moved into the next region, fixed and loose again, taken. */
    int32_t there[3] = {300 * MADE_UNIT, 20 * MADE_UNIT, 40 * MADE_UNIT};
    EXPECT(made_move(a, there, 64, 0, 0) && made_count == 2 && made_find(a) && made_find(a)->at[0] == there[0]);
    const MadeList* was_in = made_list(253, 40, 0);
    int still = 0;
    for (int k = 0; k < was_in->count; k++) still += was_in->at[k].id == a;
    EXPECT(!still && made_list(300, 40, 0)->count == 1 && made_list(300, 40, 0)->at[0].id == a);
    EXPECT(made_fix(a, 1) && (made_find(a)->flags & MADE_FIXED) && made_fix(a, 0) && !(made_find(a)->flags & MADE_FIXED));
    uint32_t c = made_put(cart, at2, 0, 0, 0);
    EXPECT(c == 3 && made_take(b) && !made_find(b) && made_count == 2 && !made_take(b));
    /* Saved and opened again: the same designs and pieces, and the next id goes on. */
    static uint8_t before[1 << 16], after[1 << 16];
    size_t nb = made_encode(NULL);
    EXPECT(nb <= sizeof before && made_encode(before) == nb);
    const char* path = tmp_path("made.hpbw");
    Player pl = {9.5f, 30.0f, 9.5f, 0, 0, 0, 0}, ql = {0};
    unlink(path);
    EXPECT(save_as(path, &pl));
    flat_world(2);
    EXPECT(made_count == 0 && made_design_count == 0); /* another world: none */
    EXPECT(load_into(path, &ql) && made_count == 2 && made_design_count == 4 && made_encode(after) == nb && !memcmp(before, after, nb));
    EXPECT(made_put(dp, at, 0, 0, 0) == 4);
    /* What a save cannot hold is refused, and leaves none. */
    static uint8_t broken[1 << 16];
    memcpy(broken, before, nb);
    broken[12 + 4] = MADE_KINDS; /* the first design's first step */
    EXPECT(!made_decode(broken, nb) && made_count == 0 && made_design_count == 0);
    memcpy(broken, before, nb);
    EXPECT(made_decode(broken, nb) && made_count == 2);
    memcpy(broken, before, nb);
    memcpy(broken + nb - sizeof(Made), broken + nb - 2 * sizeof(Made), sizeof(Made)); /* the same id twice */
    EXPECT(!made_decode(broken, nb) && made_count == 0);
    EXPECT(!made_decode(before, nb - 1));
    unlink(path);
    flat_world(3);
}

static void test_save_pieces(void) {
    current = "save in pieces";
    char path[1024];
    snprintf(path, sizeof path, "%s", tmp_path("pieces.hpbw"));
    unlink(path);
    flat_world(5);
    memset(me->bag, 0, sizeof me->bag);
    me->bag_here = 0;
    reset_chests();
    reset_drops();
    Player p = {9.5f, 7.0f, 9.5f, 0, 0, 0, 0};
    long before = save_written;
    EXPECT(save_as(path, &p));
    long whole = save_written - before;
    EXPECT(saved_file.root.generation == 1 && saved_file.slot == 0 && file_version(path) == SAVE_VERSION);
    size_t first_size = 0;
    uint8_t* first = read_file(path, &first_size);
    EXPECT(first && first_size == saved_file.root.end);

    /* Nothing changed: only the root and the header are written. */
    before = save_written;
    EXPECT(save_as(path, &p));
    EXPECT(save_written - before == (long)(sizeof(SaveRoot) + sizeof(SaveHeader)));
    EXPECT(saved_file.root.generation == 2 && saved_file.slot == 1 && access(beside(path, ".tmp"), F_OK) != 0);

    /* One block changed: its chunk, the index, the root and the header. */
    Piece was = SAVED_PIECE(2 * 4 + 1), untouched = SAVED_PIECE(0);
    set_block(40, 9, 20, GLASS);
    uint32_t sum = world_sum();
    before = save_written;
    EXPECT(save_as(path, &p));
    const Piece* now = &SAVED_PIECE(2 * 4 + 1);
    EXPECT(save_written - before == (long)(now->size + 16 * sizeof(IndexEntry) + sizeof(SaveRoot) + sizeof(SaveHeader)));
    EXPECT(save_written - before < whole && saved_file.root.generation == 3 && saved_file.slot == 0);
    EXPECT(now->hash != was.hash && SAVED_PIECE(0).at == untouched.at && SAVED_PIECE(0).hash == untouched.hash);
    /* The chunk as the save before had it was left where it was. */
    EXPECT(now->at >= was.at + was.size || now->at + now->size <= was.at);
    flat_world(2);
    Player q = {0};
    EXPECT(load_into(path, &q) && world_sum() == sum && block_at(40, 9, 20) == GLASS && q.x == 9.5f);
    EXPECT(saved_file.root.generation == 3 && saved_file.slot == 0);

    /* Saved again and again with a block going back and forth, the file
     * takes the room it left instead of growing. */
    size_t size_now = 0, size_then = 0;
    free(read_file(path, &size_now));
    for (int k = 0; k < 40; k++) {
        set_block(40, 9, 20, k % 2 ? GLASS : BRICKS);
        me->inventory[STONE] = (uint16_t)k;
        EXPECT(save_as(path, &p));
    }
    free(read_file(path, &size_then));
    EXPECT(size_then < size_now + 4096 && saved_file.root.generation == 43);
    sum = world_sum();
    flat_world(2);
    EXPECT(load_into(path, &q) && world_sum() == sum && me->inventory[STONE] == 39);

    /* The newer root damaged: the save before it opens, whole. */
    set_block(40, 9, 20, LAMP);
    me->inventory[STONE] = 77;
    EXPECT(save_as(path, &p));
    int newer = saved_file.slot;
    size_t good_size = 0;
    uint8_t* good = read_file(path, &good_size);
    EXPECT(good != NULL);
    if (!good || !first) return;
    good[SAVE_ROOT_AT(newer) + 40] ^= 0x10;
    write_file(path, good, good_size, NULL, 0, NULL, 0);
    flat_world(2);
    EXPECT(load_into(path, &q) && world_sum() == sum && block_at(40, 9, 20) != LAMP && me->inventory[STONE] == 39);
    /* And the game goes on saving from there. */
    set_block(41, 9, 20, ROOF);
    EXPECT(save_as(path, &p) && load_into(path, &q) && block_at(41, 9, 20) == ROOF && block_at(40, 9, 20) != LAMP);

    /* A chunk of the newer save damaged: the save before it opens too. */
    good[SAVE_ROOT_AT(newer) + 40] ^= 0x10;
    SaveRoot root;
    Piece lamp_chunk;
    memcpy(&root, good + SAVE_ROOT_AT(newer), sizeof root);
    IndexEntry lamp_entry; /* every chunk of the flat world is kept, listed in order */
    memcpy(&lamp_entry, good + root.index.at + (2 * 4 + 1) * sizeof(IndexEntry), sizeof lamp_entry);
    EXPECT(lamp_entry.ci == 2 && lamp_entry.cj == 1 && root.index.size == 16 * sizeof(IndexEntry));
    lamp_chunk = lamp_entry.piece;
    good[lamp_chunk.at + 1] ^= 0x01;
    write_file(path, good, good_size, NULL, 0, NULL, 0);
    flat_world(2);
    EXPECT(load_into(path, &q) && world_sum() == sum && block_at(40, 9, 20) != LAMP && me->inventory[STONE] == 39);
    good[lamp_chunk.at + 1] ^= 0x01;
    write_file(path, good, good_size, NULL, 0, NULL, 0);
    EXPECT(load_into(path, &q) && block_at(40, 9, 20) == LAMP && me->inventory[STONE] == 77);

    /* Files that are no save at all are refused, and the world stays. */
    flat_world(2);
    world_put(3, 3, 3, GLASS);
    uint32_t stays = world_sum();
    q = (Player){1, 2, 3, 0, 0, 0, 0};
#define REFUSED() \
    do { \
        EXPECT(!load_into(path, &q)); \
        EXPECT(world_sum() == stays && world_chunks == 4 && q.x == 1 && q.y == 2 && saved_file.root.generation == 0); \
    } while (0)
    uint8_t* bad = malloc(good_size);
    memcpy(bad, good, good_size);
    bad[SAVE_ROOT_AT(0) + 9] ^= 1; /* both roots */
    bad[SAVE_ROOT_AT(1) + 9] ^= 1;
    write_file(path, bad, good_size, NULL, 0, NULL, 0);
    REFUSED();
    write_file(path, good, SAVE_ROOT_AT(0) + 20, NULL, 0, NULL, 0); /* cut short */
    REFUSED();
    write_file(path, good, sizeof(SaveHeader), NULL, 0, NULL, 0);
    REFUSED();
    /* Roots that are whole (their hashes right) but tell of what cannot be. */
    for (int kind = 0; kind < 5; kind++) {
        memcpy(bad, good, good_size);
        for (int slot = 0; slot < 2; slot++) {
            memcpy(&root, bad + SAVE_ROOT_AT(slot), sizeof root);
            if (kind == 0) root.index.at = (uint32_t)good_size - 8; /* past the end of the file */
            if (kind == 1) root.rest.at = 0xfffffff0u;
            if (kind == 2) root.header.chunks = MAX_CHUNKS + 1;
            if (kind == 3) root.index.size = 8;
            if (kind == 4) root.rest.size = 0xfffffff0u;
            root.hash = bytes_hash(&root, offsetof(SaveRoot, hash));
            memcpy(bad + SAVE_ROOT_AT(slot), &root, sizeof root);
        }
        write_file(path, bad, good_size, NULL, 0, NULL, 0);
        REFUSED();
    }
    /* An index that is whole but points a chunk outside the file, or at
     * another chunk's bytes; lists a chunk twice, or one outside the world,
     * or has what must be 0 not 0. */
    for (int kind = 0; kind < 6; kind++) {
        memcpy(bad, good, good_size);
        memcpy(&root, bad + SAVE_ROOT_AT(newer), sizeof root);
        IndexEntry index[16];
        memcpy(index, bad + root.index.at, sizeof index);
        if (kind == 0) index[3].piece.at = (uint32_t)good_size;
        if (kind == 1) index[2 * 4 + 1].piece.at = index[0].piece.at;
        if (kind == 2) index[5] = index[4]; /* chunk 1, 0 twice (and 1, 1 not at all) */
        if (kind == 3) index[6].ci = 4;
        if (kind == 4) index[6].cj = 9;
        if (kind == 5) index[7].zero = 1;
        memcpy(bad + root.index.at, index, sizeof index);
        root.index.hash = bytes_hash(index, sizeof index);
        root.hash = bytes_hash(&root, offsetof(SaveRoot, hash));
        memcpy(bad + SAVE_ROOT_AT(newer), &root, sizeof root);
        bad[SAVE_ROOT_AT(1 - newer)] ^= 1; /* and no save before it to fall back on */
        write_file(path, bad, good_size, NULL, 0, NULL, 0);
        REFUSED();
    }
#undef REFUSED
    free(bad);

    /* A file that is another save than the one in memory (put back from a
     * copy, say) is not built on: the whole save takes its place. */
    write_file(path, good, good_size, NULL, 0, NULL, 0);
    EXPECT(load_into(path, &q));
    sum = world_sum();
    write_file(path, first, first_size, NULL, 0, NULL, 0);
    EXPECT(save_as(path, &p) && saved_file.root.generation == 1 && access(beside(path, ".tmp"), F_OK) != 0);
    EXPECT(access(beside(path, ".old"), F_OK) != 0); /* nothing is kept aside of this version's */
    flat_world(2);
    EXPECT(load_into(path, &q) && world_sum() == sum && block_at(40, 9, 20) == LAMP);
    free(good);
    free(first);

    /* A file with much room no save uses is written anew, and is small again. */
    for (int k = 0; k < 4; k++)
        for (int x = 0; x < CHUNK; x++)
            for (int y = 6; y < WY; y++)
                for (int z = 0; z < CHUNK; z++) world_put(k * CHUNK + x, y, z, 1 + (int)(hash3(x + k * 31, y, z) % 12));
    EXPECT(save_as(path, &p));
    size_t large = 0, small = 0;
    free(read_file(path, &large));
    EXPECT(large > 80000);
    for (int k = 0; k < 4; k++)
        for (int x = 0; x < CHUNK; x++)
            for (int y = 6; y < WY; y++)
                for (int z = 0; z < CHUNK; z++) world_put(k * CHUNK + x, y, z, AIR);
    sum = world_sum();
    EXPECT(save_as(path, &p) && saved_file.root.generation > 1);
    EXPECT(save_as(path, &p) && saved_file.root.generation == 1);
    free(read_file(path, &small));
    EXPECT(small < 32768 && access(beside(path, ".tmp"), F_OK) != 0);
    flat_world(2);
    EXPECT(load_into(path, &q) && world_sum() == sum);

    /* Saved while its player is on the other side, the file holds the
     * world, and the player where they left it. */
    set_block(30, 9, 30, BRICKS);
    sum = world_sum();
    me->body = (Player){9.5f, 7.0f, 9.5f, 0, 0, 0, 0};
    EXPECT(enter_other_side(me, 1) && away && me->dim != 0 && world_sum() != sum);
    EXPECT(save_world(path));
    leave_other_side(me, 0, 0, 0, 0);
    dims_tidy();
    flat_world(2);
    EXPECT(load_into(path, &q) && world_sum() == sum && block_at(30, 9, 30) == BRICKS && (goal_flags & GOAL_AWAY));
    EXPECT(q.x == 9.5f && q.y == 7.0f && q.z == 9.5f);
    goal_flags = 0;
    me->inventory[STONE] = 0;
}

/* The game killed while it saves: whatever the byte it stops at, the file
 * opens, as the save before or as the new one, never as some of each. */
static void test_save_cut(void) {
    current = "save cut short";
    char path[1024];
    snprintf(path, sizeof path, "%s", tmp_path("cut.hpbw"));
    Player p = {9.5f, 7.0f, 9.5f, 0, 0, 0, 0}, q = {0};
    flat_world(5);
    memset(me->bag, 0, sizeof me->bag);
    me->bag_here = 0;
    me->inventory[GLASS] = 2;
    uint32_t sum_a = world_sum();

    /* A world of the version before, saved for the first time by this one. */
    size_t size = 0, a_size = 0, there_size = 0;
    uint8_t* data = encode_world(&size);
    EXPECT(data != NULL);
    if (!data) return;
    SaveHeader h = {SAVE_MAGIC, 13, 4, 0, 9.5f, 7.0f, 9.5f, 0, 0, (uint32_t)size, 0.5f, 0, (uint32_t)sizeof me->inventory, 0, 0, 0};
    Bytes rest = {NULL, 0, 0, 0};
    encode_rest(&rest, &owner_kept);
    Bytes old = {NULL, 0, 0, 0};
    bytes_put(&old, &h, sizeof h);
    bytes_put(&old, data, size);
    bytes_put(&old, me->inventory, sizeof me->inventory);
    bytes_put(&old, rest.data + sizeof me->inventory, rest.size - sizeof me->inventory);
    free(data);
    free(rest.data);
    EXPECT(!old.failed);
    long whole = 0;
    int kept_old = 0, became_new = 0;
    for (long cut = -1; cut <= whole; cut += cut < 0 || cut > whole - 300 ? 1 : 5) {
        unlink(beside(path, ".old"));
        unlink(beside(path, ".tmp"));
        unlink(beside(path, ".old.tmp"));
        write_file(path, old.data, old.size, NULL, 0, NULL, 0);
        flat_world(2);
        int ok = load_into(path, &q);
        EXPECT(ok && world_sum() == sum_a && me->inventory[GLASS] == 2 && saved_file.root.generation == 0);
        set_block(9, 6, 9, GLASS);
        me->inventory[GLASS] = 1;
        long before = save_written;
        save_cut = cut;
        int saved = save_as(path, &p);
        save_cut = -1;
        save_dead = 0;
        if (cut < 0) { /* the first time round, not cut: how much a whole save writes */
            whole = save_written - before;
            EXPECT(saved && whole > (long)old.size && file_version(path) == SAVE_VERSION);
            continue;
        }
        EXPECT(saved == (cut >= whole));
        uint8_t* there = read_file(path, &there_size);
        if (cut < whole) { /* the old file, byte for byte */
            EXPECT(there && there_size == old.size && memcmp(there, old.data, old.size) == 0);
            kept_old++;
        } else {
            EXPECT(file_version(path) == SAVE_VERSION);
            became_new++;
        }
        free(there);
        flat_world(2);
        ok = load_into(path, &q);
        int is_new = block_at(9, 6, 9) == GLASS;
        EXPECT(ok && is_new == (cut >= whole) && me->inventory[GLASS] == (is_new ? 1 : 2));
        if (!ok || is_new != (cut >= whole)) printf("  cut at %ld of %ld\n", cut, whole);
        if (cut % 50 == 0) { /* started again, the game saves it whole */
            set_block(9, 6, 9, GLASS);
            me->inventory[GLASS] = 1;
            EXPECT(save_as(path, &p) && file_version(path) == SAVE_VERSION);
            flat_world(2);
            EXPECT(load_into(path, &q) && block_at(9, 6, 9) == GLASS && me->inventory[GLASS] == 1);
        }
    }
    EXPECT(kept_old > 300 && became_new == 1);
    free(old.data);

    /* A world of this version, saved in place. */
    unlink(path);
    unlink(beside(path, ".old"));
    flat_world(5);
    me->inventory[GLASS] = 2;
    EXPECT(save_as(path, &p) && save_as(path, &p)); /* both roots in use, as after any two saves */
    uint8_t* a = read_file(path, &a_size);
    EXPECT(a != NULL);
    if (!a) return;
    whole = 0;
    kept_old = became_new = 0;
    for (long cut = -1; cut <= whole; cut++) {
        write_file(path, a, a_size, NULL, 0, NULL, 0);
        flat_world(2);
        int ok = load_into(path, &q);
        EXPECT(ok && world_sum() == sum_a && me->inventory[GLASS] == 2 && saved_file.root.generation == 2);
        set_block(9, 6, 9, GLASS);
        me->inventory[GLASS] = 1;
        long before = save_written;
        save_cut = cut;
        int saved = save_as(path, &p);
        save_cut = -1;
        save_dead = 0;
        if (cut < 0) {
            whole = save_written - before;
            EXPECT(saved && whole > 0 && whole < (long)a_size / 2 && saved_file.root.generation == 3);
            continue;
        }
        EXPECT(saved == (cut >= whole) && access(beside(path, ".tmp"), F_OK) != 0);
        /* The new save counts from the moment its root is whole; the header up front comes after. */
        int counts = cut >= whole - (long)sizeof(SaveHeader);
        if (cut % 4 == 0) { /* the game not started again: it saves over what the cut left */
            EXPECT(save_as(path, &p));
            counts = 1;
        }
        flat_world(2);
        ok = load_into(path, &q);
        int is_new = block_at(9, 6, 9) == GLASS;
        EXPECT(ok && file_version(path) == SAVE_VERSION && is_new == counts && me->inventory[GLASS] == (is_new ? 1 : 2));
        EXPECT(world_sum() == sum_a || is_new);
        if (!ok || is_new != counts) printf("  cut at %ld of %ld\n", cut, whole);
        kept_old += !is_new;
        became_new += is_new;
        if (cut % 16 == 1) { /* and from what the cut left, the game goes on */
            set_block(9, 7, 9, BRICKS);
            EXPECT(save_as(path, &p));
            flat_world(2);
            EXPECT(load_into(path, &q) && block_at(9, 7, 9) == BRICKS && (block_at(9, 6, 9) == GLASS) == is_new);
        }
    }
    EXPECT(kept_old > 300 && became_new > (int)sizeof(SaveHeader));
    free(a);
    me->inventory[GLASS] = 0;
    reset_known_players();
}

/* What a kind of place keeps of its own, for the tests: one number for each
 * dimension. */
static int lab_marks[MAX_DIMS];
static void lab_marks_keep(Bytes* out) { bytes_put(out, &lab_marks[here_i], sizeof lab_marks[0]); }
static int lab_marks_restore(Cursor* in) { return cursor_take(in, &lab_marks[here_i], sizeof lab_marks[0]) && in->left == 0; }

/* Every block has a form: none kept where every block is a whole cube; a
 * form costs its column one table; it goes with the column when it is put
 * away, over the network and into the save, cut short or not. */
static void test_forms(void) {
    current = "block forms";
    static uint8_t a[COLUMN_ENCODED_MAX], b[COLUMN_ENCODED_MAX], packed[CHUNK_ENCODED_MAX];
    static Column back, forms;
    int has = 0;
    flat_world(3);
    /* The byte. */
    EXPECT(MAKE_FORM(SHAPE_RAMP, DIR_NX, 1) == (2 | 3 << 3 | 0x20) && FORM_SHAPE(MAKE_FORM(SHAPE_OUTER, DIR_NZ, 1)) == SHAPE_OUTER);
    EXPECT(FORM_DIR(MAKE_FORM(SHAPE_OUTER, DIR_NZ, 1)) == DIR_NZ && (MAKE_FORM(SHAPE_HALF, 0, 1) & FORM_FLIP));
    EXPECT(form_known(0) && form_known(MAKE_FORM(SHAPE_OUTER, DIR_NX, 1)) && form_known(SHAPES_KNOWN) && form_known(MAKE_FORM(SHAPE_STAIR_OUTER, DIR_NX, 1)) && !form_known(FORM_CARVED) && !form_known(0x80));
    EXPECT(!form_known(0x40) && !form_known(0x80) && !form_known(-1) && !form_known(256));
    EXPECT(dir_face[DIR_PZ] == 4 && dir_face[DIR_PX] == 0 && dir_face[DIR_NZ] == 5 && dir_face[DIR_NX] == 1);
    for (int f = 0; f < 6; f++) EXPECT(f == 2 || f == 3 ? face_dir(f) == DIR_PZ : dir_face[face_dir(f)] == f);

    /* All cubes: no forms anywhere, and nothing more in memory for them. */
    int none = 1;
    for (int i = 0; i < MAX_CHUNKS; i++)
        for (int j = 0; j < MAX_CHUNKS; j++) none = none && !slot_seen(&dims[0], i, j)->forms;
    size_t bytes = dims_bytes();
    EXPECT(none && form_at(5, 3, 5) == 0 && form_at(-1, 0, 0) == 0 && form_at(5, WY, 5) == 0 && form_at(WX, 0, 0) == 0);
    /* Each column's lowest section holds the floor and air: its cells; the air above, none. */
    EXPECT(dims_bytes() == bytes && dims_bytes() == 16 * (sizeof(Column) + SECTION_CELLS));
    /* A form costs its column one table, once, and shows and goes as a change. */
    dim_marks_clear(this_dim, 1, 0);
    dim_marks_clear(this_dim, 0, 1);
    world_changed = 0;
    set_form(5, 3, 5, MAKE_FORM(SHAPE_HALF, DIR_PZ, 1));
    EXPECT(form_at(5, 3, 5) == MAKE_FORM(SHAPE_HALF, DIR_PZ, 1) && form_at(5, 2, 5) == 0 && form_at(6, 3, 5) == 0);
    EXPECT(dims_bytes() == bytes + sizeof(Column) + SECTION_CELLS && slot_seen(this_dim, 0, 0)->dirty == 2 && slot_seen(this_dim, 0, 0)->news == 1 && world_changed);
    set_form(6, 3, 5, MAKE_FORM(SHAPE_STAIR, DIR_PX, 0));
    EXPECT(dims_bytes() == bytes + sizeof(Column) + SECTION_CELLS);
    printf("  a form costs its column %zu bytes, once a section; a column of whole cubes, nothing\n", sizeof(Column) + SECTION_CELLS);
    /* Air has no form; one this game does not know leaves a cube. */
    set_form(5, 4, 5, MAKE_FORM(SHAPE_RAMP, DIR_PZ, 0));
    set_form(7, 3, 5, 0x41);
    set_form(8, 3, 5, FORM_CARVED);
    EXPECT(form_at(5, 4, 5) == 0 && form_at(7, 3, 5) == 0 && form_at(8, 3, 5) == 0);
    /* The turn of a block with a front is its form's direction, and the shape stays. */
    set_facing(6, 3, 5, 1);
    EXPECT(FORM_SHAPE(form_at(6, 3, 5)) == SHAPE_STAIR && facing_at(6, 3, 5) == 1 && facing_at(9, 3, 9) == 4);
    /* Another block where one stood is a whole cube; the same block keeps its form. */
    set_block(5, 3, 5, PLANKS);
    set_block(6, 3, 5, STONE);
    EXPECT(form_at(5, 3, 5) == 0 && FORM_SHAPE(form_at(6, 3, 5)) == SHAPE_STAIR);
    set_block(6, 3, 5, AIR);
    EXPECT(form_at(6, 3, 5) == 0);

    /* Put away and back: the forms with the column. */
    const int inner = MAKE_FORM(SHAPE_INNER, DIR_NZ, 1);
    set_form(20, 2, 20, inner);
    uint32_t sum = net_world_sum();
    EXPECT(dim_pack(&dims[0]) && !slot_seen(&dims[0], 1, 1)->forms && slot_seen(&dims[0], 1, 1)->packed && !slot_seen(&dims[0], 1, 1)->column);
    EXPECT(dims_bytes() < bytes); /* forms and all, put away */
    EXPECT(form_at(20, 2, 20) == inner && slot_seen(&dims[0], 1, 1)->forms && slot_seen(&dims[0], 1, 1)->column && form_at(20, 3, 20) == 0);
    EXPECT(net_world_sum() == sum && !slot_seen(&dims[0], 2, 2)->forms && form_at(40, 2, 40) == 0);

    /* The bytes: the blocks as before forms, then the forms; a column with none, as before forms. */
    size_t n = encode_column(world_column(1, 1), slot_seen(&dims[0], 1, 1)->forms, NULL, a);
    size_t blocks_only = encode_column(world_column(1, 1), NULL, NULL, b);
    EXPECT(n > blocks_only && n <= COLUMN_ENCODED_MAX && memcmp(a, b, blocks_only) == 0);
    EXPECT(decode_column_forms(a, n, &back, &forms, &has) && has && columns_same(&back, world_column(1, 1)));
    EXPECT(slot_seen(&dims[0], 1, 1)->forms && columns_same(&forms, slot_seen(&dims[0], 1, 1)->forms));
    EXPECT(decode_column_forms(b, blocks_only, &back, &forms, &has) && !has && column_get(&forms, 4, 2, 4) == 0);
    /* Refused: a form this game does not know, the little cubes of a carved one, half a pair, anything after the forms. */
    memcpy(b, a, n);
    b[blocks_only + 1] = 0x40;
    EXPECT(!decode_column_forms(b, n, &back, &forms, &has));
    b[blocks_only + 1] = FORM_CARVED;
    EXPECT(!decode_column_forms(b, n, &back, &forms, &has));
    memcpy(b, a, n);
    EXPECT(!decode_column_forms(b, n - 1, &back, &forms, &has) && !decode_column_forms(b, n - 2, &back, &forms, &has));
    b[n] = 1;
    b[n + 1] = 0;
    EXPECT(!decode_column_forms(b, n + 2, &back, &forms, &has));
    /* Every form a cube again: the column writes as before forms. */
    set_form(20, 2, 20, 0);
    EXPECT(encode_column(world_column(1, 1), slot_seen(&dims[0], 1, 1)->forms, NULL, b) == blocks_only);

    /* Over the network: a chunk with forms goes and comes back as it was. */
    const int ramp = MAKE_FORM(SHAPE_RAMP, DIR_PX, 0);
    set_form(20, 2, 20, ramp);
    set_form(21, 2, 20, inner);
    size_t size = net_encode_chunk(1, 1, packed);
    EXPECT(size == encode_column(world_column(1, 1), slot_seen(&dims[0], 1, 1)->forms, NULL, a) && memcmp(packed, a, size) == 0);
    set_form(20, 2, 20, 0);
    set_form(21, 2, 20, 0);
    EXPECT(net_decode_chunk(1, 1, packed, size, 0) && form_at(20, 2, 20) == ramp && form_at(21, 2, 20) == inner);
    set_form(20, 2, 20, 0);
    EXPECT(net_decode_chunk(1, 1, packed, size, 1) && form_at(20, 2, 20) == ramp);
    /* A host's forms are checked: one this game does not know, or one on air, comes as a whole cube. */
    long mended = net_mended;
    EXPECT(net_decode_chunk(1, 1, packed, size, 0) && net_mended == mended); /* an honest host's: untouched */
    size_t blocks_end = encode_column(world_column(1, 1), NULL, NULL, b);
    static uint8_t odd[CHUNK_ENCODED_MAX];
    memcpy(odd, packed, blocks_end);
    size_t m = blocks_end, head_at = 0, cells = 0;
    int head_sections = 0;
    uint8_t head_marked[SECTIONS_MOST];
    EXPECT(column_head(packed, size, &head_at, &cells, &head_sections, head_marked) && cells == SECTION_CELLS && head_sections * SECTION == WY);
    for (size_t k = 0; k < cells; k += 64) { /* runs of 64 over the sections that are not air: every one an odd form */
        odd[m++] = 64;
        odd[m++] = (uint8_t)(k / 64 % 2 ? 0x47 : MAKE_FORM(SHAPE_RAMP, DIR_NX, 1)); /* unknown, or known but on air above the floor */
    }
    world_changed = 0;
    EXPECT(net_decode_chunk(1, 1, odd, m, 0) && net_mended > mended);
    int left = 0, on_air = 0;
    for (int x = 16; x < 32; x++)
        for (int y = 0; y < WY; y++)
            for (int z = 16; z < 32; z++) {
                int f = form_at(x, y, z);
                left += f != 0;
                on_air += f != 0 && block_at(x, y, z) == AIR;
                if (f && f != MAKE_FORM(SHAPE_RAMP, DIR_NX, 1)) on_air += 1000;
            }
    EXPECT(on_air == 0 && left > 0 && left < (int)cells);
    /* Broken runs of forms are refused, as broken runs of blocks. */
    odd[m - 2] = 63;
    EXPECT(!net_decode_chunk(1, 1, odd, m, 0));
    odd[m - 2] = 0;
    EXPECT(!net_decode_chunk(1, 1, odd, m, 0));
    EXPECT(net_decode_chunk(1, 1, packed, size, 0) && form_at(20, 2, 20) == ramp && form_at(21, 2, 20) == inner);
    /* A block this build does not know (a newer host's) comes as stone, as in a save; only items' numbers are refused.
     * (A chunk as a host of before protocol 13 kept it: all of its 48, x, then y, then z.) */
    {
        static uint8_t newer[CHUNK_ENCODED_MAX];
        size_t q = 0;
        for (int k = 0; k < COLUMN_CELLS_OLD; k += 192) {
            newer[q++] = 192;
            newer[q++] = (uint8_t)(k < COLUMN_CELLS_OLD / 2 ? STONE : BLOCK_TYPES);
        }
        EXPECT(!is_mod_block(BLOCK_TYPES) && net_decode_chunk(1, 1, newer, q, 0));
        int stone = 0, odd_ones = 0;
        for (int x = 16; x < 32; x++)
            for (int y = 0; y < WY; y++)
                for (int z = 16; z < 32; z++) stone += block_at(x, y, z) == STONE, odd_ones += block_at(x, y, z) >= BLOCK_TYPES;
        EXPECT(stone == COLUMN_CELLS_OLD && odd_ones == 0);
        newer[1] = ITEM_BASE;
        EXPECT(!net_decode_chunk(1, 1, newer, q, 0));
        EXPECT(net_decode_chunk(1, 1, packed, size, 0));
    }
    /* The sums hold the forms; a world of cubes sums as before forms, table or not. */
    uint32_t with = net_world_sum();
    set_form(21, 2, 20, MAKE_FORM(SHAPE_INNER, DIR_PX, 1));
    EXPECT(net_world_sum() != with);
    set_form(21, 2, 20, inner);
    EXPECT(net_world_sum() == with && net_forms_count(NULL) == 2);
    /* A block put where one with a form stood is a whole cube, whoever puts it. */
    world_put(21, 2, 20, BRICKS);
    world_put(20, 2, 20, STONE); /* the same block: it stays */
    EXPECT(form_at(21, 2, 20) == 0 && form_at(20, 2, 20) == ramp && net_forms_count(NULL) == 1);
    world_put(21, 2, 20, STONE);
    set_form(21, 2, 20, inner);

    /* Saved and opened: the forms, and the turn of a kiln. */
    char path[1024];
    snprintf(path, sizeof path, "%s", tmp_path("forms.hpbw"));
    unlink(path);
    unlink(beside(path, ".old"));
    world_put(30, 3, 30, KILN);
    set_facing(30, 3, 30, 5);
    sum = net_world_sum();
    Player p = {9.5f, 7.0f, 9.5f, 0, 0, 0, 0}, q = {0};
    EXPECT(save_as(path, &p) && save_as(path, &p)); /* both roots in use */
    flat_world(2);
    EXPECT(load_into(path, &q) && net_world_sum() == sum && form_at(20, 2, 20) == ramp && form_at(21, 2, 20) == inner);
    EXPECT(facing_at(30, 3, 30) == 5 && form_at(5, 3, 5) == 0 && file_version(path) == SAVE_VERSION);
    /* Killed while it saves a form changed: it opens as the save before or as the new one. */
    size_t file_size = 0;
    uint8_t* file = read_file(path, &file_size);
    EXPECT(file != NULL);
    long whole = 0;
    int was_old = 0, was_new = 0;
    for (long cut = -1; file && cut <= whole; cut++) {
        write_file(path, file, file_size, NULL, 0, NULL, 0);
        flat_world(2);
        EXPECT(load_into(path, &q) && form_at(20, 2, 20) == ramp);
        set_form(20, 2, 20, MAKE_FORM(SHAPE_OUTER, DIR_NX, 1));
        long before = save_written;
        save_cut = cut;
        int saved = save_as(path, &p);
        save_cut = -1;
        save_dead = 0;
        if (cut < 0) {
            whole = save_written - before;
            EXPECT(saved && whole > 0);
            continue;
        }
        flat_world(2);
        int ok = load_into(path, &q), now = form_at(20, 2, 20);
        EXPECT(ok && (now == ramp || now == MAKE_FORM(SHAPE_OUTER, DIR_NX, 1)) && form_at(21, 2, 20) == inner && facing_at(30, 3, 30) == 5);
        EXPECT((now != ramp) == (cut >= whole - (long)sizeof(SaveHeader)));
        was_old += now == ramp;
        was_new += now != ramp;
    }
    EXPECT(was_old > 100 && was_new > 0);
    free(file);
    unlink(path);
    flat_world(2);
}

/* The chisel (chisel.c): the little cube the view meets goes, as dust; a
 * cut block is carved from the cubes its shape holds; the last cube leaves
 * air; only building materials; what is carved is drawn, stood on and
 * keeps the mist out as its cubes say. */
static void test_chisel(void) {
    current = "the chisel";
    static Game gm;
    static SharedIo io;
    int res_was = chisel_res;
    EXPECT(chisel_res == 16); /* the game cuts at 16; this test walks the cuts of 8 */
    chisel_res = CARVE_RES;
    flat_world(3);
    shared_world = 0;
    game_init(&gm);
    memset(&io, 0, sizeof io);
    seats[0].io = &io;
    memset(me->inventory, 0, sizeof me->inventory);
    /* Made at a workbench, of a stick and two flints. */
    int made_at = -1;
    for (int r = 0; r < UI_RECIPES; r++)
        if (palette[ui_recipes[r].output] == CHISEL) made_at = r;
    EXPECT(made_at >= 0 && palette[ui_recipes[made_at].station] == WORKBENCH && ui_recipes[made_at].tool < 0);
    EXPECT(palette[ui_recipes[made_at].input[0]] == STICK && palette[ui_recipes[made_at].input[1]] == FLINT && ui_recipes[made_at].amount[1] == 2);
    EXPECT(palette_index(CHISEL) >= 0 && palette_index(CHISEL) < BASE_PALETTE);

    /* Any cell as little cubes: air none, a whole block all, a half block its lower half. */
    uint8_t cubes[CUBES_BYTES];
    world_put(20, 4, 20, STONE_BRICKS);
    world_put(21, 4, 20, PLANKS);
    set_form(21, 4, 20, MAKE_FORM(SHAPE_HALF, 0, 0));
    EXPECT(!cell_cubes(20, 6, 20, cubes) && cell_cubes(20, 4, 20, cubes));
    int all = 1, half = 1;
    for (int b = 0; b < CUBES_BYTES; b++) all = all && cubes[b] == 0xFF;
    cell_cubes(21, 4, 20, cubes);
    for (int i = 0; i < CARVE_RES; i++)
        for (int j = 0; j < CARVE_RES; j++) half = half && cubes[i * CARVE_RES + j] == (j < CARVE_RES / 2 ? 0xFF : 0);
    EXPECT(all && half);

    /* Looking straight down at the top of the block, the cube in the middle of the top layer is the one met. */
    me->inventory[CHISEL] = 1;
    io.selected = palette_index(CHISEL);
    me->body = (Player){20.55f, 6.0f, 20.55f, 0, 0, -1.5707f, 1};
    int hit[3], before[3], cube[3];
    EXPECT(raycast(&me->body, hit, before) && hit[0] == 20 && hit[1] == 4 && hit[2] == 20);
    EXPECT(chisel_aim(&me->body, hit, cube) && cube[0] == 4 && cube[1] == CARVE_RES - 1 && cube[2] == 4);
    EXPECT(chisel_in_hand(&io) && chisel_take(20, 4, 20, cube) == CUT_DONE);
    EXPECT(form_carved(form_at(20, 4, 20)) && cell_cubes(20, 4, 20, cubes) && !CUBE_AT(cubes, 4, 7, 4) && CUBE_AT(cubes, 4, 6, 4));
    EXPECT(me->inventory[STONE_BRICKS] == 0 && !cell_opaque(20, 4, 20)); /* nothing given back; light and faces pass */
    /* The next one along the view is the cube under it. */
    EXPECT(chisel_aim(&me->body, hit, cube) && cube[0] == 4 && cube[1] == CARVE_RES - 2 && cube[2] == 4);
    /* The top's quarter with the hole is not covered any more; the other sides are. */
    EXPECT(cell_face_mask(20, 4, 20, 2) == (0xFFFFu & ~(1u << (2 * 4 + 2))) && cell_face_mask(20, 4, 20, 0) == 0xFFFF);

    /* Through the break action, as a player asks: one cube a tap. */
    #define CUBES_LEFT(n) do { cell_cubes(20, 4, 20, cubes); n = 0; \
        for (int b_ = 0; b_ < CUBES_BYTES; b_++) for (int k_ = 0; k_ < 8; k_++) n += cubes[b_] >> k_ & 1; } while (0)
    int cuts = io.cuts, left = 0, now_left = 0;
    CUBES_LEFT(left);
    me->base_yaw = io.look_yaw - me->body.yaw; /* as step_move turns them (see test_saw) */
    me->base_pitch = io.look_pitch - me->body.pitch - 0.25f;
    io.breaks++;
    game_step(&gm, &io, 1 / 60.0f);
    CUBES_LEFT(now_left);
    EXPECT(io.cuts == cuts + 1 && left == CARVE_RES * CARVE_RES * CARVE_RES - 1 && now_left == left - 1);
    game_step(&gm, &io, 1 / 60.0f); /* no new tap: nothing */
    EXPECT(io.cuts == cuts + 1);

    /* A block cut into a shape is carved from the cubes its shape holds. */
    me->body = (Player){21.55f, 6.0f, 20.55f, 0, 0, -1.5707f, 1};
    EXPECT(raycast(&me->body, hit, before) && hit[0] == 21 && chisel_aim(&me->body, hit, cube) && cube[1] == CARVE_RES / 2 - 1);
    EXPECT(chisel_take(21, 4, 20, cube) == CUT_DONE && form_carved(form_at(21, 4, 20)) && cell_cubes(21, 4, 20, cubes));
    EXPECT(cubes[cube[0] * CARVE_RES + CARVE_RES / 2] == 0 && !CUBE_AT(cubes, cube[0], cube[1], cube[2]) && CUBE_AT(cubes, cube[0], cube[1] - 1, cube[2]));
    /* Not carved: earth, sand, a lamp; a cube already gone; the saw does not cut what is carved. */
    world_put(22, 4, 20, DIRT);
    int top[3] = {4, 7, 4};
    EXPECT(chisel_take(22, 4, 20, top) == CUT_NOT_MATERIAL);
    EXPECT(chisel_take(20, 4, 20, top) == CUT_NOT_INSIDE);
    EXPECT(cut_block(20, 4, 20, MAKE_FORM(SHAPE_HALF, 0, 0)) == CUT_NOT_INSIDE);

    /* Carved down to its lower half, a block is walked onto like a half block. */
    flat_world(3);
    world_put(10, 4, 10, STONE_BRICKS);
    for (int i = 0; i < CARVE_RES; i++)
        for (int j = CARVE_RES / 2; j < CARVE_RES; j++)
            for (int k = 0; k < CARVE_RES; k++) {
                int c[3] = {i, j, k};
                EXPECT(chisel_take(10, 4, 10, c) == CUT_DONE);
            }
    float lo, hi;
    EXPECT(cell_span(10, 4, 10, 0, 0, 1, 1, &lo, &hi) && lo == 0 && hi == 0.5f);
    Player* p = &me->body;
    *p = (Player){10.5f, 4, 8.5f, 0, 0, 0, 1};
    for (int f = 0; f < 60; f++) {
        p->vy -= 26.0f / 60;
        move_player(p, 0, p->vy / 60.0f, f < 25 ? 4.3f / 60.0f : 0);
    }
    if (!(p->z > 10.2f && fabsf(p->y - 4.5f) < 1e-3f)) printf("  walked to %.3f %.3f %.3f\n", p->x, p->y, p->z);
    EXPECT(p->z > 10.2f && fabsf(p->y - 4.5f) < 1e-3f);
    /* The last cube out leaves air. */
    for (int i = 0; i < CARVE_RES; i++)
        for (int j = 0; j < CARVE_RES / 2; j++)
            for (int k = 0; k < CARVE_RES; k++) {
                int c[3] = {i, j, k};
                chisel_take(10, 4, 10, c);
            }
    EXPECT(block_at(10, 4, 10) == AIR && form_at(10, 4, 10) == 0);

    /* A hole carved through a shelter's wall lets the mist in; a dent that does not go through does not. */
    flat_world(3);
    room(17, 17, 7, 4);
    EXPECT(shelter_at(20.5f, 4.0f, 20.5f));
    for (int i = CARVE_RES / 2; i < CARVE_RES; i++) { /* from the room's side, half way in */
        int c[3] = {i, 3, 3};
        EXPECT(chisel_take(17, 5, 20, c) == CUT_DONE);
    }
    EXPECT(shelter_at(20.5f, 4.0f, 20.5f));
    for (int i = 0; i < CARVE_RES / 2; i++) { /* and on through */
        int c[3] = {i, 3, 3};
        EXPECT(chisel_take(17, 5, 20, c) == CUT_DONE);
    }
    EXPECT(!shelter_at(20.5f, 4.0f, 20.5f));
    memset(me->inventory, 0, sizeof me->inventory);
    io.selected = 0;
    chisel_res = res_was;
    flat_world(3);
}

/* Blocks carved into little cubes (world.c, Carved blocks): kept once per
 * column with each one's resolution, through being put away, the save and
 * the network; a whole cube to walk on and to draw until a tool shapes
 * them; never cut by the saw, and broken into the halves they still fill. */
static void test_carving(void) {
    current = "carved blocks";
    static uint8_t cubes[CARVING_BYTES_MOST], other[CARVING_BYTES_MOST], back[CARVING_BYTES_MOST], packed[CHUNK_ENCODED_MAX];
    static uint8_t bytes[COLUMN_ENCODED_MAX];
    static Column cells, forms;
    static CarvingsAll cv_all;
    Carvings* cv = &cv_all.c;
    int res = 0, has = 0;
    flat_world(3);
    me->body = (Player){40.5f, 4, 40.5f, 0, 0, 0, 1};
    /* The lower half of an 8 x 8 x 8 carving, and a staircase of 16 x 16 x 16. */
    memset(cubes, 0, sizeof cubes);
    for (int i = 0; i < 8; i++)
        for (int j = 0; j < 4; j++) cubes[(i * 8 + j) * 8 / 8] = 0xFF; /* each (x, y) row of z is one byte */
    memset(other, 0, sizeof other);
    for (int i = 0; i < 16; i++)
        for (int j = 0; j < 16; j++)
            for (int k = 0; k < 16; k++)
                if (j <= k) other[((i * 16 + j) * 16 + k) / 8] |= (uint8_t)(1u << (k % 8));
    EXPECT(carving_size(8) == 64 && carving_size(16) == 512 && carving_size(4) == 0 && carving_size(32) == 0);
    world_put(20, 3, 20, STONE_BRICKS);
    world_put(21, 3, 20, STONE_BRICKS);
    world_put(22, 3, 20, PLANKS);
    EXPECT(carve_block(20, 3, 20, 8, cubes) && carve_block(21, 3, 20, 8, cubes) && carve_block(22, 3, 20, 16, other));
    EXPECT(form_carved(form_at(20, 3, 20)) && form_at(20, 3, 20) == form_at(21, 3, 20) && form_at(22, 3, 20) != form_at(20, 3, 20));
    EXPECT(slot_seen(&dims[0], 1, 1)->carvings && slot_seen(&dims[0], 1, 1)->carvings->count == 2 && slot_seen(&dims[0], 1, 1)->carvings->used == 64 + 512);
    EXPECT(carving_at(21, 3, 20, &res, back) && res == 8 && memcmp(back, cubes, 64) == 0);
    EXPECT(carving_at(22, 3, 20, &res, back) && res == 16 && memcmp(back, other, 512) == 0 && !carving_at(23, 3, 20, &res, back));
    /* Until a tool shapes them: a whole cube, turned the usual way, and not a form anyone else may give. */
    EXPECT(FORM_SHAPE(form_at(20, 3, 20)) == SHAPE_CUBE && FORM_DIR(form_at(20, 3, 20)) == DIR_PZ && !form_known(form_at(20, 3, 20)));
    EXPECT(!cell_opaque(20, 3, 20) && blocked(20.5f, 3.2f, 20.5f) && !blocked(20.5f, 3.5f, 20.5f)); /* its cubes: the lower half */
    set_facing(20, 3, 20, 1);
    EXPECT(form_carved(form_at(20, 3, 20)) && carving_at(20, 3, 20, &res, back) && memcmp(back, cubes, 64) == 0);
    set_form(21, 3, 20, FORM_CARVED | 1); /* a carved form is not given by number */
    EXPECT(form_at(21, 3, 20) == 0);
    EXPECT(carve_block(21, 3, 20, 8, cubes) && form_at(21, 3, 20) == form_at(20, 3, 20));
    /* Not carved: air, nothing left, a resolution carvings do not have; every cube there is a whole block again. */
    uint8_t none[64] = {0}, full[64];
    memset(full, 0xFF, sizeof full);
    EXPECT(!carve_block(20, 5, 20, 8, cubes) && !carve_block(21, 3, 20, 8, none) && !carve_block(21, 3, 20, 4, cubes));
    world_put(23, 3, 20, STONE);
    EXPECT(carve_block(23, 3, 20, 8, cubes) && carve_block(23, 3, 20, 8, full) && form_at(23, 3, 20) == 0);
    /* A new block where one stood is whole. */
    world_put(23, 3, 20, STONE);
    EXPECT(carve_block(23, 3, 20, 8, cubes));
    world_put(23, 3, 20, PLANKS);
    EXPECT(form_at(23, 3, 20) == 0 && !carving_at(23, 3, 20, &res, back));

    /* The column as bytes: carvings after the forms, and back as they were
     * (as cubes, as another player is sent them: the pieces are below). */
    carvings_whole = 1;
    size_t n = encode_column(world_column(1, 1), slot_seen(&dims[0], 1, 1)->forms, slot_seen(&dims[0], 1, 1)->carvings, bytes);
    EXPECT(n > encode_column(world_column(1, 1), slot_seen(&dims[0], 1, 1)->forms, NULL, packed) && n <= COLUMN_ENCODED_MAX);
    EXPECT(decode_column_all(bytes, n, &cells, &forms, &has, cv) && has && cv->count == 2 && cv->res[1] == 16);
    /* Broken carvings are refused: a resolution unknown, too few cubes, too many, a carved block none of them. */
    size_t forms_end = n - (1 + 2 + 64 + 512);
    EXPECT(bytes[forms_end] == 2 && bytes[forms_end + 1] == 8);
    bytes[forms_end + 1] = 12;
    EXPECT(!decode_column_all(bytes, n, &cells, &forms, &has, cv));
    bytes[forms_end + 1] = 8;
    EXPECT(!decode_column_all(bytes, n - 1, &cells, &forms, &has, cv));
    bytes[n] = 0;
    EXPECT(!decode_column_all(bytes, n + 1, &cells, &forms, &has, cv));
    bytes[forms_end] = 1; /* only the first: the staircase's block is none */
    EXPECT(!decode_column_all(bytes, forms_end + 1 + 1 + 64, &cells, &forms, &has, cv));
    bytes[forms_end] = 0;
    EXPECT(!decode_column_all(bytes, forms_end + 1, &cells, &forms, &has, cv));
    EXPECT(!decode_column_all(bytes, forms_end, &cells, &forms, &has, cv)); /* no carvings at all */
    static uint8_t big[1 + (CARVINGS_MOST + 1) * 513]; /* one more 16 x 16 x 16 than a column may keep */
    big[0] = CARVINGS_MOST + 1;
    for (int k = 0; k < CARVINGS_MOST + 1; k++) big[1 + k * 513] = 16;
    EXPECT(!decode_carvings(big, sizeof big, cv) && decode_carvings(big + 0, 1 + CARVINGS_MOST * 513, cv) == 0);
    big[0] = CARVINGS_MOST;
    EXPECT(decode_carvings(big, 1 + CARVINGS_MOST * 513, cv) && cv->count == CARVINGS_MOST && cv->used == CARVING_BYTES_MOST);
    carvings_whole = 0;

    /* Put away and back, the carvings with it, counted in memory. */
    uint32_t sum = net_world_sum();
    size_t held = dim_block_bytes(&dims[0]);
    EXPECT(column_put_away(&dims[0], 1, 1) && !slot_seen(&dims[0], 1, 1)->carvings && dim_block_bytes(&dims[0]) < held);
    EXPECT(net_world_sum() == sum && slot_seen(&dims[0], 1, 1)->column == NULL);
    EXPECT(carving_at(22, 3, 20, &res, back) && res == 16 && memcmp(back, other, 512) == 0 && slot_seen(&dims[0], 1, 1)->carvings);
    EXPECT(dim_block_bytes(&dims[0]) >= CARVINGS_HEAD + 512 && dim_block_bytes(&dims[0]) < held + CARVINGS_HEAD + 512);
    EXPECT(slot_seen(&dims[0], 1, 1)->carvings->room == slot_seen(&dims[0], 1, 1)->carvings->used); /* back: the room its cubes take */
    /* And carved again there: its room grows from what it had. */
    memcpy(cubes, other, 512);
    cubes[100] ^= 0x10;
    world_put(24, 3, 20, STONE);
    EXPECT(carve_block(24, 3, 20, 16, cubes) && carving_at(24, 3, 20, &res, back) && memcmp(back, cubes, 512) == 0);
    EXPECT(carving_at(22, 3, 20, &res, back) && res == 16 && memcmp(back, other, 512) == 0);

    /* A column has room for CARVINGS_MOST carvings in CARVING_BYTES_MOST bytes; those no block uses any more go first. */
    flat_world(3);
    int made = 0;
    for (int k = 0; k < CARVINGS_MOST + 1; k++) {
        int x = 16 + k % 16, y = 4 + k / 16;
        memset(back, 0, 64);
        back[k % 64] = (uint8_t)(1 + k / 64);
        world_put(x, y, 16, STONE);
        made += carve_block(x, y, 16, 8, back);
    }
    EXPECT(made == CARVINGS_MOST && slot_seen(&dims[0], 1, 1)->carvings->count == CARVINGS_MOST && form_at(16, 8, 16) == 0);
    world_put(16, 4, 16, PLANKS); /* one no block is any more */
    EXPECT(carve_block(16, 8, 16, 8, back) && form_carved(form_at(16, 8, 16)) && slot_seen(&dims[0], 1, 1)->carvings->count == CARVINGS_MOST);
    EXPECT(carving_at(16, 8, 16, &res, cubes) && memcmp(cubes, back, 64) == 0 && carving_at(31, 7, 16, &res, cubes) && cubes[63] == 1);
    flat_world(3);
    made = 0;
    size_t plain = dim_block_bytes(&dims[0]), one = 0;
    for (int k = 0; k < CARVINGS_MOST + 1; k++) {
        memcpy(back, other, 512);
        back[k] ^= 0x80;
        world_put(16 + k % 16, 4 + k / 16, 16, STONE);
        made += carve_block(16 + k % 16, 4 + k / 16, 16, 16, back);
        if (k == 0) { /* one carving of 16: the column has room for it, not for 64 */
            EXPECT(slot_seen(&dims[0], 1, 1)->carvings->room == 512);
            one = dim_block_bytes(&dims[0]);
        }
        if (k == 1) EXPECT(slot_seen(&dims[0], 1, 1)->carvings->room == 1024 && dim_block_bytes(&dims[0]) == one + 512);
    }
    /* A wall of different reliefs at 16 fits: the column's room grows with what it keeps. */
    EXPECT(made == CARVINGS_MOST && slot_seen(&dims[0], 1, 1)->carvings->used == CARVING_BYTES_MOST);
    EXPECT(slot_seen(&dims[0], 1, 1)->carvings->room == CARVING_BYTES_MOST && dim_block_bytes(&dims[0]) >= plain + CARVING_BYTES_MOST);
    for (int k = 0; k < CARVINGS_MOST; k++) {
        memcpy(cubes, other, 512);
        cubes[k] ^= 0x80;
        EXPECT(carving_at(16 + k % 16, 4 + k / 16, 16, &res, back) && res == 16 && memcmp(back, cubes, 512) == 0);
    }
    EXPECT(encode_column(world_column(1, 1), slot_seen(&dims[0], 1, 1)->forms, slot_seen(&dims[0], 1, 1)->carvings, bytes) <= COLUMN_ENCODED_MAX);

    /* The saw: a carved block is not cut, and broken it gives the whole halves its cubes fill. */
    flat_world(3);
    world_put(20, 4, 20, STONE_BRICKS);
    memset(cubes, 0, 64);
    for (int k = 0; k < 40; k++) cubes[k] = 0xFF; /* 40 of 64 rows: more than one half, less than two */
    EXPECT(carve_block(20, 4, 20, 8, cubes) && cut_block(20, 4, 20, MAKE_FORM(SHAPE_HALF, 0, 0)) == CUT_NOT_INSIDE);
    int got = 0;
    EXPECT(cut_drop(20, 4, 20, STONE_BRICKS, &got) == HALF_STONE_BRICKS && got == 1);
    cubes[0] = 0; /* a few under a half: nothing */
    for (int k = 1; k < 40; k++) cubes[k] = k < 30 ? 0xFF : 0;
    EXPECT(carve_block(20, 4, 20, 8, cubes) && cut_drop(20, 4, 20, STONE_BRICKS, &got) == AIR && got == 0);

    /* Over the network: the cubes go, and a client keeps them under its own numbers. */
    flat_world(3);
    world_put(20, 4, 20, STONE_BRICKS);
    world_put(21, 4, 20, STONE_BRICKS);
    memset(cubes, 0, 64);
    cubes[5] = 0x3C;
    EXPECT(carve_block(21, 4, 20, 8, cubes) && carve_block(20, 4, 20, 16, other));
    uint32_t host_sum = net_world_sum();
    size_t size = net_encode_chunk(1, 1, packed);
    world_put(20, 4, 20, AIR);
    world_put(21, 4, 20, PLANKS);
    free(slot_seen(&dims[0], 1, 1)->carvings);
    slot_for(&dims[0], 1, 1)->carvings = NULL;
    world_put(22, 4, 20, STONE);
    memset(back, 0xF0, 64);
    EXPECT(carve_block(22, 4, 20, 8, back)); /* the client's own first carving: the numbers differ from the host's */
    world_put(22, 4, 20, AIR);
    long mended = net_mended;
    EXPECT(net_decode_chunk(1, 1, packed, size, 0) && net_mended == mended && net_world_sum() == host_sum);
    EXPECT(carving_at(21, 4, 20, &res, back) && res == 8 && memcmp(back, cubes, 64) == 0);
    EXPECT(carving_at(20, 4, 20, &res, back) && res == 16 && memcmp(back, other, 512) == 0);
    world_put(20, 4, 20, AIR);
    EXPECT(net_decode_chunk(1, 1, packed, size, 1) && net_world_sum() == host_sum);
    /* A host's carved block that is none of its carvings comes as a whole cube; broken carvings are refused. */
    EXPECT(decode_column_all(packed, size, &cells, &forms, &has, cv));
    size_t tail = size - (1 + 2 + 512 + 64);
    packed[tail] = 1;
    size_t cut = tail + 1 + 1 + carving_size(packed[tail + 1]);
    EXPECT(net_decode_chunk(1, 1, packed, cut, 0) && net_mended == mended + 1);
    packed[tail + 1] = 9;
    EXPECT(!net_decode_chunk(1, 1, packed, cut, 0));

    /* Saved and opened (version 19): the same cubes. Saved as version 18 did, the carved blocks open whole,
     * the other forms as they were; saved again, the file is this version's. */
    flat_world(3);
    world_put(20, 4, 20, STONE_BRICKS);
    world_put(21, 4, 20, STONE_BRICKS);
    world_put(22, 4, 20, PLANKS);
    EXPECT(carve_block(21, 4, 20, 8, cubes) && carve_block(20, 4, 20, 16, other));
    set_form(22, 4, 20, MAKE_FORM(SHAPE_STAIR, DIR_NX, 0));
    const char* path = tmp_path("carved.hpbw");
    Player p = {20.5f, 5.0f, 22.5f, 0, 0, 0, 1}, q = {0};
    unlink(path);
    EXPECT(save_as(path, &p));
    uint32_t saved = net_world_sum();
    flat_world(2);
    EXPECT(file_version(path) == SAVE_VERSION && load_into(path, &q) && net_world_sum() == saved);
    EXPECT(carving_at(21, 4, 20, &res, back) && res == 8 && memcmp(back, cubes, 64) == 0);
    EXPECT(carving_at(20, 4, 20, &res, back) && res == 16 && memcmp(back, other, 512) == 0);
    unlink(path);
    save_as_old = 18;
    EXPECT(save_as(path, &p));
    save_as_old = 0;
    flat_world(2);
    EXPECT(file_version(path) == 18 && load_into(path, &q) && saved_file.root.header.version == 18);
    EXPECT(block_at(21, 4, 20) == STONE_BRICKS && form_at(21, 4, 20) == 0 && form_at(20, 4, 20) == 0);
    EXPECT(form_at(22, 4, 20) == MAKE_FORM(SHAPE_STAIR, DIR_NX, 0));
    unlink(beside(path, ".old"));
    EXPECT(save_world(path) && file_version(path) == SAVE_VERSION && access(beside(path, ".old"), F_OK) == 0);
    unlink(beside(path, ".old"));
    unlink(path);
    flat_world(3);
}

/* What each shape is, drawn and stood on: the faces of every form close
 * its solid, facing out; the faces each covers; a player walks up a ramp,
 * a stair and a half block but not a whole block, and a creature walks up
 * a ramp. */
static void test_form_shapes(void) {
    current = "block shapes";
    static const float volume[SHAPES_KNOWN] = {1, 0.5f, 0.5f, 0.75f, 2 / 3.0f, 1 / 3.0f, 0.875f, 0.625f};
    /* Every form's faces enclose as much as its shape holds: none missing,
     * none facing in (the volume by the faces counts each with its sign). */
    int closed = 0;
    for (int shape = SHAPE_HALF; shape < SHAPES_KNOWN; shape++)
        for (int dir = 0; dir < 4; dir++)
            for (int flip = 0; flip < 2; flip++) {
                int form = MAKE_FORM(shape, dir, flip);
                FormFace faces[FORM_FACES_MOST];
                int n = form_faces(form, faces);
                double v = 0, held = 0;
                for (int k = 0; k < n; k++)
                    for (int t = 1; t < 3; t++) {
                        const int *a = faces[k].at[0], *b = faces[k].at[t], *c = faces[k].at[t + 1];
                        v += (double)a[0] * (b[1] * c[2] - b[2] * c[1]) - (double)a[1] * (b[0] * c[2] - b[2] * c[0]) +
                             (double)a[2] * (b[0] * c[1] - b[1] * c[0]);
                    }
                v /= 6.0 * 64;
                for (int i = 0; i < 64; i++) /* the shape's own height, added up */
                    for (int j = 0; j < 64; j++) {
                        float lo, hi, lx = (i + 0.5f) / 64, lz = (j + 0.5f) / 64;
                        if (form_span(form, lx, lz, lx, lz, &lo, &hi)) held += hi - lo;
                    }
                held /= 64 * 64;
                int ok = n > 0 && fabs(v - volume[shape]) < 1e-4 && fabs(held - volume[shape]) < 0.02;
                closed += ok;
                if (!ok) printf("  form %02x: faces hold %.4f, the shape %.4f, should be %.4f\n", form, v, held, volume[shape]);
                /* Each face's corners are a quarter-block grid inside the cell, and each face says where it lies. */
                for (int k = 0; k < n; k++)
                    for (int i = 0; i < 4; i++)
                        for (int a = 0; a < 3; a++) EXPECT(faces[k].at[i][a] >= 0 && faces[k].at[i][a] <= 4);
            }
    EXPECT(closed == (SHAPES_KNOWN - 1) * 8);
    FormFace none[FORM_FACES_MOST];
    EXPECT(form_faces(0, none) == 0 && form_faces(FORM_CARVED | SHAPE_RAMP, none) == 0);

    /* What each covers of the faces of its cell. */
    for (int side = 0; side < 6; side++) EXPECT(form_face_mask(0, side) == 0xFFFF);
    const int half = MAKE_FORM(SHAPE_HALF, DIR_PZ, 0), top_half = MAKE_FORM(SHAPE_HALF, DIR_PZ, 1);
    EXPECT(form_face_mask(half, 3) == 0xFFFF && form_face_mask(half, 2) == 0 && form_face_mask(half, 0) == 0x00FF);
    EXPECT(form_face_mask(top_half, 2) == 0xFFFF && form_face_mask(top_half, 3) == 0 && form_face_mask(top_half, 4) == 0xFF00);
    const int ramp = MAKE_FORM(SHAPE_RAMP, DIR_NZ, 0); /* low at -z, a block high at +z */
    EXPECT(form_face_mask(ramp, 3) == 0xFFFF && form_face_mask(ramp, 4) == 0xFFFF && form_face_mask(ramp, 5) == 0);
    EXPECT(form_face_mask(ramp, 2) == 0 && form_face_mask(ramp, 0) == form_face_mask(ramp, 1));
    /* Two half blocks side by side hide each other's sides; a half beside a ramp does not hide the ramp's. */
    EXPECT(!(form_face_mask(half, 0) & ~form_face_mask(half, 1)));
    EXPECT(form_face_mask(ramp, 0) & ~form_face_mask(half, 1));
    /* The corners of stairs, turned toward -z: the inner low only at its front left quarter, the outer high only at its back right. */
    const int stair_inner = MAKE_FORM(SHAPE_STAIR_INNER, DIR_NZ, 0), stair_outer = MAKE_FORM(SHAPE_STAIR_OUTER, DIR_NZ, 0);
    EXPECT(form_face_mask(stair_inner, 2) == 0xFFCC && form_face_mask(stair_inner, 4) == 0xFFFF && form_face_mask(stair_inner, 0) == 0xFFFF);
    EXPECT(form_face_mask(stair_inner, 5) == 0xCCFF && form_face_mask(stair_inner, 1) == 0xCCFF && form_face_mask(stair_inner, 3) == 0xFFFF);
    EXPECT(form_face_mask(stair_outer, 2) == 0xCC00 && form_face_mask(stair_outer, 4) == 0xCCFF && form_face_mask(stair_outer, 0) == 0xCCFF);
    EXPECT(form_face_mask(stair_outer, 5) == 0x00FF && form_face_mask(stair_outer, 1) == 0x00FF);
    /* A ramp turned toward +x is low at +x. */
    float lo, hi;
    EXPECT(form_span(MAKE_FORM(SHAPE_RAMP, DIR_PX, 0), 0.9f, 0.5f, 0.9f, 0.5f, &lo, &hi) && hi < 0.2f && lo == 0);
    EXPECT(form_span(MAKE_FORM(SHAPE_RAMP, DIR_PX, 0), 0.1f, 0.5f, 0.1f, 0.5f, &lo, &hi) && hi > 0.8f);
    EXPECT(form_span(MAKE_FORM(SHAPE_RAMP, DIR_PX, 1), 0.9f, 0.5f, 0.9f, 0.5f, &lo, &hi) && lo > 0.8f && hi == 1);
    EXPECT(form_span(MAKE_FORM(SHAPE_RAMP, DIR_PX, 0), 0.5f, 0.0f, 1.0f, 1.0f, &lo, &hi) && fabsf(hi - 0.5f) < 1e-6f);

    /* Walking: up a ramp onto the block behind it, without a jump. */
    flat_world(3);
    shared_world = 0;
    static Game gm;
    static SharedIo io;
    game_init(&gm);
    memset(&io, 0, sizeof io);
    seats[0].io = &io;
    world_put(10, 4, 10, STONE_BRICKS);
    set_form(10, 4, 10, ramp);
    world_put(10, 4, 11, STONE_BRICKS);
    for (int z = 12; z < 16; z++) world_put(10, 4, z, STONE_BRICKS);
    Player* p = &me->body;
    int jumped = 0;
    #define WALK(px, pz, vx, vz, frames)                                                    \
        do {                                                                                \
            *p = (Player){px, 4, pz, 0, 0, 0, 1};                                           \
            jumped = 0;                                                                     \
            for (int i = 0; i < (frames); i++) {                                            \
                p->vy -= 26.0f / 60;                                                        \
                move_player(p, (vx) / 60.0f, p->vy / 60.0f, (vz) / 60.0f);                  \
                jumped |= p->vy > 0;                                                        \
            }                                                                               \
        } while (0)
    WALK(10.5f, 8.5f, 0, 4.3f, 80);
    EXPECT(p->z > 12 && p->z < 15 && fabsf(p->y - 5) < 1e-4f && !jumped && p->on_ground);
    /* The same stone with no form stops them. */
    set_form(10, 4, 10, 0);
    WALK(10.5f, 8.5f, 0, 4.3f, 120);
    EXPECT(p->z < 9.71f && p->y == 4);
    /* Up a stair, and onto a half block. */
    set_form(10, 4, 10, MAKE_FORM(SHAPE_STAIR, DIR_NZ, 0));
    WALK(10.5f, 8.5f, 0, 4.3f, 80);
    EXPECT(p->z > 12 && p->z < 15 && fabsf(p->y - 5) < 1e-4f && !jumped);
    /* Up the outer corner of stairs: the half step, then the high quarter. */
    set_form(10, 4, 10, MAKE_FORM(SHAPE_STAIR_OUTER, DIR_NZ, 0));
    WALK(10.5f, 8.5f, 0, 4.3f, 80);
    EXPECT(p->z > 12 && p->z < 15 && fabsf(p->y - 5) < 1e-4f && !jumped);
    world_put(20, 4, 10, PLANKS);
    set_form(20, 4, 10, half);
    WALK(20.5f, 8.5f, 0, 4.3f, 30); /* and stays on it */
    EXPECT(p->z > 10 && p->z < 11 && fabsf(p->y - 4.5f) < 1e-4f);
    /* A ramp turned the other way is a wall from its high side... walked from behind, it leads down. */
    set_form(10, 4, 10, MAKE_FORM(SHAPE_RAMP, DIR_PZ, 0)); /* low toward +z: a block high at -z */
    WALK(10.5f, 8.5f, 0, 4.3f, 120);
    EXPECT(p->z < 9.71f && p->y == 4);
    /* Under a half block hanging upside down at head height: no way through; one at the top of the next cell: room. */
    world_put(30, 5, 10, PLANKS);
    set_form(30, 5, 10, top_half); /* from 5.5 to 6: the head is at 5.8 */
    WALK(30.5f, 8.5f, 0, 4.3f, 60);
    EXPECT(p->z < 9.71f);
    world_put(30, 5, 10, AIR);
    world_put(30, 6, 10, PLANKS);
    set_form(30, 6, 10, half); /* from 6 to 6.5 */
    WALK(30.5f, 8.5f, 0, 4.3f, 60);
    EXPECT(p->z > 11);
    /* The same walk twice ends the same, to the bit. */
    set_form(10, 4, 10, ramp);
    WALK(10.3f, 8.1f, 0.4f, 4.1f, 97);
    Player first = *p;
    WALK(10.3f, 8.1f, 0.4f, 4.1f, 97);
    EXPECT(memcmp(&first, p, sizeof first) == 0);
    #undef WALK

    /* A creature walks up the ramp too, with no hop. */
    Creature c = {.x = 10.5f, .y = 4, .z = 7.5f, .yaw = 3.14159265f, .target_yaw = 3.14159265f, .speed = 2, .on_ground = 1,
                  .kind = KIND_PEACEFUL, .alive = 1};
    int hopped = 0;
    for (int i = 0; i < 90; i++) {
        step_creature(&c, 1 / 30.0f);
        hopped |= c.vy > 0;
        c.target_yaw = c.yaw = 3.14159265f;
    }
    EXPECT(c.z > 12 && c.z < 15 && fabsf(c.y - 5) < 1e-4f && !hopped);
    /* And stands on a half block at its height, not a block over it. */
    EXPECT(fabsf(ground_below(20.5f, 6, 10.5f) - 4.5f) < 1e-6f && ground_below(10.5f, 6, 10.1f) < 4.2f);
    game_init(&gm);
    flat_world(2);
}

/* The saw: with it in hand the break action cuts the aimed block into the
 * chosen shape, its front toward the player, upside down when aimed low;
 * only building materials, only further, never in a laboratory; what is
 * cut off comes as half blocks, and nothing comes back that was not there. */
static void test_saw(void) {
    current = "the saw";
    static Game gm;
    static SharedIo io;
    flat_world(3);
    shared_world = 0;
    game_init(&gm);
    memset(&io, 0, sizeof io);
    seats[0].io = &io;
    memset(me->inventory, 0, sizeof me->inventory);
    /* What it cuts, and what it leaves. */
    EXPECT(half_of(PLANKS) == HALF_PLANKS && half_block(HALF_PLANKS) == PLANKS && half_of(DIRT) == AIR && half_of(SAND) == AIR);
    EXPECT(half_of(SHADE) == AIR && half_of(LAMP) == AIR && half_block(PLANKS) == AIR);
    for (int t = HALF_WOOD; t <= HALF_PLASTER; t++) EXPECT(half_of(half_block(t)) == t && palette_index(t) >= 0);
    EXPECT(form_halves(0) == 2 && form_halves(MAKE_FORM(SHAPE_RAMP, 1, 0)) == 1 && form_halves(MAKE_FORM(SHAPE_STAIR, 1, 0)) == 1);
    EXPECT(form_halves(MAKE_FORM(SHAPE_INNER, 1, 0)) == 1 && form_halves(MAKE_FORM(SHAPE_OUTER, 1, 0)) == 0);
    /* Only further: a ramp and a half lie inside a stair turned the same way, a corner inside a ramp... */
    int stair = MAKE_FORM(SHAPE_STAIR, DIR_PZ, 0), ramp = MAKE_FORM(SHAPE_RAMP, DIR_PZ, 0), outer = MAKE_FORM(SHAPE_OUTER, DIR_PZ, 0);
    EXPECT(form_inside(ramp, stair) && form_inside(MAKE_FORM(SHAPE_HALF, DIR_PZ, 0), stair) && form_inside(outer, ramp));
    EXPECT(form_inside(ramp, 0) && form_inside(MAKE_FORM(SHAPE_INNER, DIR_NX, 1), 0));
    /* ...but not a stair in a ramp, a ramp turned another way, or a half upside down in one the right way up. */
    EXPECT(!form_inside(stair, ramp) && !form_inside(MAKE_FORM(SHAPE_RAMP, DIR_NZ, 0), ramp));
    /* Roof tiles and plaster are cut too, and give back their own halves. */
    EXPECT(half_of(ROOF) == HALF_ROOF && half_of(PLASTER) == HALF_PLASTER && half_block(HALF_ROOF) == ROOF);
    world_put(30, 4, 30, ROOF);
    world_put(31, 4, 30, PLASTER);
    EXPECT(cut_block(30, 4, 30, ramp) == CUT_DONE && form_at(30, 4, 30) == ramp && me->inventory[HALF_ROOF] == 1);
    EXPECT(cut_block(31, 4, 30, MAKE_FORM(SHAPE_HALF, 0, 0)) == CUT_DONE && me->inventory[HALF_PLASTER] == 1);
    int n = 0;
    EXPECT(cut_drop(31, 4, 30, PLASTER, &n) == HALF_PLASTER && n == 1);
    world_put(30, 4, 30, AIR);
    world_put(31, 4, 30, AIR);
    me->inventory[HALF_ROOF] = me->inventory[HALF_PLASTER] = 0;
    EXPECT(!form_inside(MAKE_FORM(SHAPE_HALF, 0, 1), MAKE_FORM(SHAPE_HALF, 0, 0)) && !form_inside(0, ramp));
    /* The corners of stairs: the inner holds one half, as does the outer; the outer lies inside the inner and
     * inside a stair, the inner in neither; a half lies in both, and the inner corner of ramps in the inner of stairs. */
    int s_inner = MAKE_FORM(SHAPE_STAIR_INNER, DIR_PZ, 0), s_outer = MAKE_FORM(SHAPE_STAIR_OUTER, DIR_PZ, 0);
    EXPECT(form_halves(s_inner) == 1 && form_halves(s_outer) == 1);
    EXPECT(form_inside(s_inner, 0) && form_inside(s_outer, s_inner) && form_inside(s_outer, stair) && !form_inside(s_inner, s_outer));
    EXPECT(!form_inside(s_inner, stair) && form_inside(MAKE_FORM(SHAPE_HALF, DIR_PZ, 0), s_outer));
    EXPECT(form_inside(MAKE_FORM(SHAPE_INNER, DIR_PZ, 0), s_inner) && form_inside(outer, s_outer));

    /* A wall of stone bricks two high; the player south of it, looking north at its upper block. */
    for (int x = 8; x <= 12; x++)
        for (int y = 4; y <= 5; y++) world_put(x, y, 10, STONE_BRICKS);
    me->inventory[SAW] = 1;
    io.selected = palette_index(SAW);
    io.cut_shape = SHAPE_RAMP;
    #define AIM(px, pz, yaw_, pitch_) do { me->body = (Player){px, 4, pz, 0, yaw_, pitch_, 1}; me->base_yaw = io.look_yaw - (yaw_); \
        me->base_pitch = io.look_pitch - (pitch_) - 0.25f; } while (0) /* as step_move turns them: see there */
    #define ASK_BREAK() do { io.breaks++; game_step(&gm, &io, 1 / 60.0f); } while (0)
    AIM(10.5f, 12.5f, 0, 0);
    int hit[3], before[3];
    EXPECT(raycast(&me->body, hit, before) && hit[0] == 10 && hit[1] == 5 && hit[2] == 10);
    EXPECT(cut_form_for(&me->body, hit, SHAPE_RAMP) == ramp); /* its front, the low side, toward them */
    ASK_BREAK();
    EXPECT(block_at(10, 5, 10) == STONE_BRICKS && form_at(10, 5, 10) == ramp && io.cuts == 1);
    EXPECT(me->inventory[HALF_STONE_BRICKS] == 1 && me->inventory[STONE_BRICKS] == 0); /* a ramp gives back a half */
    /* The same again: nothing more comes off; a corner inside it: one more half. */
    ASK_BREAK();
    EXPECT(form_at(10, 5, 10) == ramp && io.cuts == 1 && me->inventory[HALF_STONE_BRICKS] == 1);
    io.cut_shape = SHAPE_OUTER;
    ASK_BREAK();
    EXPECT(form_at(10, 5, 10) == outer && io.cuts == 2 && me->inventory[HALF_STONE_BRICKS] == 2);
    /* Never back: a stair does not fit in what is left. */
    io.cut_shape = SHAPE_STAIR;
    ASK_BREAK();
    EXPECT(form_at(10, 5, 10) == outer && io.cuts == 2);
    /* Aimed at the lower block from above it, in its lower half: upside down; from the east, turned east. */
    io.cut_shape = SHAPE_HALF;
    AIM(13.5f, 10.5f, -1.5707963f, -0.30f); /* looking west, a little down */
    EXPECT(raycast(&me->body, hit, before) && hit[0] == 12 && hit[2] == 10);
    int cut = cut_form_for(&me->body, hit, SHAPE_HALF);
    EXPECT(FORM_DIR(cut) == DIR_PX);
    {
        float o[3] = {me->body.x, me->body.y + EYE_HEIGHT, me->body.z}, t = 0;
        float d[3] = {cosf(me->body.pitch) * sinf(me->body.yaw), sinf(me->body.pitch), -cosf(me->body.pitch) * cosf(me->body.yaw)};
        float lo[3] = {(float)hit[0], (float)hit[1], (float)hit[2]}, hi[3] = {hit[0] + 1.0f, hit[1] + 1.0f, hit[2] + 1.0f};
        EXPECT(ray_box(o, d, lo, hi, 10, &t));
        EXPECT(((cut & FORM_FLIP) != 0) == (o[1] + d[1] * t - hit[1] < 0.5f));
    }
    /* Not what the saw cuts: dirt; and not the saw in hand: the break action breaks. */
    world_put(14, 4, 10, DIRT);
    AIM(14.5f, 12.5f, 0, -0.35f);
    EXPECT(raycast(&me->body, hit, before) && block_at(hit[0], hit[1], hit[2]) == DIRT);
    int cuts = io.cuts;
    ASK_BREAK();
    EXPECT(io.cuts == cuts && form_at(hit[0], hit[1], hit[2]) == 0 && block_at(hit[0], hit[1], hit[2]) == DIRT);
    /* Asked in so many words (cut_asks), the same as the break action. */
    AIM(8.5f, 12.5f, 0, 0);
    io.cut_shape = SHAPE_STAIR;
    io.cut_asks++;
    game_step(&gm, &io, 1 / 60.0f);
    EXPECT(form_at(8, 5, 10) == MAKE_FORM(SHAPE_STAIR, DIR_PZ, 0) && io.cuts == cuts + 1 && me->inventory[HALF_STONE_BRICKS] == 3);

    /* Breaking a cut block gives back the halves it holds: the stair, one; the corner, none. */
    io.selected = palette_index(PLANKS);
    me->inventory[PICK] = 1;
    int halves = me->inventory[HALF_STONE_BRICKS];
    for (int k = 0; k < 8 && block_at(8, 5, 10) != AIR; k++) ASK_BREAK();
    EXPECT(block_at(8, 5, 10) == AIR && me->inventory[HALF_STONE_BRICKS] == halves + 1 && me->inventory[STONE_BRICKS] == 0);
    AIM(10.5f, 12.5f, 0, 0);
    for (int k = 0; k < 8 && block_at(10, 5, 10) != AIR; k++) ASK_BREAK();
    EXPECT(block_at(10, 5, 10) == AIR && me->inventory[HALF_STONE_BRICKS] == halves + 1);

    /* A half block placed: on top of a block, its lower half; against a side, aimed high, its upper half. */
    io.selected = palette_index(HALF_STONE_BRICKS);
    halves = me->inventory[HALF_STONE_BRICKS];
    AIM(11.5f, 12.5f, 0, -0.35f); /* down at the top of the lower block, at 11, 4, 10 */
    me->body.x = 11.5f;
    world_put(11, 5, 10, AIR);
    EXPECT(raycast(&me->body, hit, before) && hit[1] == 4 && before[1] == 5);
    io.places++;
    game_step(&gm, &io, 1 / 60.0f);
    EXPECT(block_at(11, 5, 10) == STONE_BRICKS && form_at(11, 5, 10) == MAKE_FORM(SHAPE_HALF, 0, 0));
    EXPECT(me->inventory[HALF_STONE_BRICKS] == halves - 1);
    /* Where a half block sits: on top of a block, low; under one, high; against a side, the half aimed at. */
    {
        int on[3] = {11, 4, 10}, above[3] = {11, 5, 10}, below[3] = {11, 3, 10}, side_hit[3] = {12, 5, 10}, side[3] = {13, 5, 10};
        EXPECT(half_form_for(&me->body, on, above) == MAKE_FORM(SHAPE_HALF, 0, 0));
        EXPECT(half_form_for(&me->body, on, below) == MAKE_FORM(SHAPE_HALF, 0, 1));
        Player keep = me->body;
        me->body = (Player){13.5f, 4, 10.5f, 0, -1.5707963f, 0, 1}; /* the view enters at 5.62: the upper half */
        EXPECT(half_form_for(&me->body, side_hit, side) == MAKE_FORM(SHAPE_HALF, 0, 1));
        me->body.pitch = -0.30f; /* at 5.47: the lower */
        EXPECT(half_form_for(&me->body, side_hit, side) == MAKE_FORM(SHAPE_HALF, 0, 0));
        me->body = keep;
    }
    /* And breaking it gives it back. */
    io.selected = palette_index(PLANKS);
    AIM(11.5f, 12.5f, 0, -0.30f);
    for (int k = 0; k < 8 && block_at(11, 5, 10) != AIR; k++) ASK_BREAK();
    EXPECT(block_at(11, 5, 10) == AIR && me->inventory[HALF_STONE_BRICKS] == halves);

    /* Never in a laboratory still dark (its structure, completed or not: test_lab_structure). */
    io.selected = palette_index(SAW);
    int d = dim_make(DIM_LAB, 7, 2, 0);
    EXPECT(d > 0);
    if (d > 0) {
        int was = act_in(d);
        for (int x = 0; x < 32; x++)
            for (int z = 0; z < 32; z++) world_put(x, 3, z, STONE_BRICKS);
        world_put(5, 5, 5, STONE_BRICKS);
        act_in(was);
        dim_enter(me, d, 5.5f, 4, 7.5f);
        AIM(5.5f, 7.5f, 0, 0);
        cuts = io.cuts;
        ASK_BREAK();
        game_for(&gm, me);
        EXPECT(me->dim == d && io.cuts == cuts && form_at(5, 5, 5) == 0);
        dim_leave(me);
        dims_tidy();
    }
    /* In a creative world: cut, and nothing given. */
    creative = 1;
    memset(me->inventory, 0, sizeof me->inventory);
    io.cut_shape = SHAPE_HALF;
    AIM(9.5f, 12.5f, 0, 0);
    ASK_BREAK();
    EXPECT(form_at(9, 5, 10) == MAKE_FORM(SHAPE_HALF, DIR_PZ, 0) && me->inventory[HALF_STONE_BRICKS] == 0);
    creative = 0;
    #undef AIM
    #undef ASK_BREAK
    game_init(&gm);
    flat_world(2);
}

/* A place made to stay with something in it: a floor, a wall of [mark]
 * blocks, a chest with [mark] stones, a turned kiln. Returns its dimension. */
static int make_lab(int id, int chunks, int mark) {
    int d = dim_make(DIM_LAB, id, chunks, 1);
    if (d < 0) return -1;
    int was = act_in(d);
    for (int x = 0; x < WX; x++)
        for (int z = 0; z < WZ; z++) world_put(x, 3, z, STONE_BRICKS);
    for (int k = 0; k < mark; k++) world_put(5 + k, 4, 5, BRICKS);
    world_put(8, 4, 8, CHEST);
    chest_placed(8, 4, 8);
    chests[chest_at(8, 4, 8)].count[STONE] = (uint16_t)mark;
    world_put(9, 4, 8, KILN);
    set_facing(9, 4, 8, 1);
    world_put(10, 4, 8, LAMP);
    world_put(11, 4, 8, STONE_BRICKS);
    form_put(11, 4, 8, MAKE_FORM(SHAPE_RAMP, DIR_NX, 1));
    count_lamps();
    lab_marks[d] = mark;
    act_in(was);
    return d;
}

/* Whether dimension d is the place make_lab made with [mark]. */
static int lab_is(int d, int chunks, int mark) {
    if (d < 0 || !dims[d].used || dims[d].kind != DIM_LAB || dims[d].chunks != chunks) return 0;
    int was = act_in(d), ok = 1;
    for (int k = 0; k < 12; k++) ok = ok && block_at(5 + k, 4, 5) == (k < mark ? BRICKS : AIR);
    ok = ok && block_at(0, 3, 0) == STONE_BRICKS && block_at(WX - 1, 3, WZ - 1) == STONE_BRICKS && block_at(8, 4, 8) == CHEST;
    ok = ok && chest_at(8, 4, 8) >= 0 && chests[chest_at(8, 4, 8)].count[STONE] == mark && facing_at(9, 4, 8) == 1;
    ok = ok && form_at(11, 4, 8) == MAKE_FORM(SHAPE_RAMP, DIR_NX, 1) && form_at(12, 4, 8) == 0;
    ok = ok && lab_marks[d] == mark && slot_seen(this_dim, 0, 0)->lamps == 1;
    act_in(was);
    return ok;
}

/* A world's columns nobody has been near are not in memory nor in its
 * save; every one that was made is, changed or not, so that it stays as
 * it was seen whatever the seed would make of it later. */
static void test_world_on_demand(void) {
    current = "world on demand";
    static Game gm;
    static SharedIo io;
    char path[1024];
    snprintf(path, sizeof path, "%s", tmp_path("demand.hpbw"));
    unlink(path);
    unlink(beside(path, ".old"));
    flat_world(2);
    shared_world = 0;
    game_init(&gm);
    memset(&io, 0, sizeof io);
    seats[0].io = &io;
    world_chunks = 8;
    world_seed = 77;
    uint8_t* cells = malloc((size_t)WX * WY * WZ);
    EXPECT(cells != NULL);
    if (!cells) return;
    whole_world_from_seed(8, cells);
#define CELL(x, y, z) cells[((size_t)(x) * WY + (y)) * WX + (z)]
    goal_flags = 0;
    EXPECT(!game_open_world(&gm, NULL, 0));
    game_place_player(&gm, 0);
    int at_start = dim_columns_made(&dims[0]);
    /* The beacons, the ruins and the start made their columns, and not the whole world. */
    EXPECT(at_start >= BEACONS && at_start < 64 && dim_block_bytes(&dims[0]) == columns_bytes(&dims[0]) + forms_bytes(&dims[0]));
    printf("  a new world of 8 x 8 chunks starts with %d of 64 columns made\n", at_start);
    for (int k = 0; k < BEACONS; k++) EXPECT(beacon_y[k] >= 0);
    /* A player's steps make what is around them only. */
    for (int i = 0; i < 30; i++) game_step(&gm, &io, 1 / 60.0f);
    int played = dim_columns_made(&dims[0]);
    EXPECT(played >= at_start && played < 64);
    count_lamps();
    EXPECT(dim_columns_made(&dims[0]) == played);

    /* Saved: the columns made, and no others. */
    int fresh_i = -1, fresh_j = -1, seen_i = -1, seen_j = -1;
    for (int i = 0; i < 8; i++)
        for (int j = 0; j < 8; j++) {
            if (slot_seen(&dims[0], i, j)->fresh && fresh_i < 0) { fresh_i = i; fresh_j = j; }
            if (!slot_seen(&dims[0], i, j)->fresh) { seen_i = i; seen_j = j; }
        }
    EXPECT(fresh_i >= 0 && seen_i >= 0);
    uint32_t sum = net_world_sum();
    long before = save_written;
    EXPECT(save_world(path) && file_version(path) == SAVE_VERSION && dim_columns_made(&dims[0]) == played);
    long first_save = save_written - before;
    int kept = 0;
    for (int k = 0; k < 64; k++) {
        const Piece* p = &SAVED_PIECE(k);
        kept += p->size != 0;
        EXPECT((p->size != 0) == !slot_seen(&dims[0], k / 8, k % 8)->fresh && (p->size != 0 || (p->at == 0 && p->hash == 0)));
    }
    EXPECT(kept == played);
    printf("  its first save: %ld bytes for %d columns\n", first_save, kept);

    /* Opened: the same world, with as many columns made, none of them in memory until touched. */
    flat_world(2);
    EXPECT(load_world(path) && world_chunks == 8 && world_seed == 77);
    EXPECT(dim_columns_made(&dims[0]) == played && slot_seen(&dims[0], fresh_i, fresh_j)->fresh && !slot_seen(&dims[0], seen_i, seen_j)->fresh);
    EXPECT(slot_seen(&dims[0], seen_i, seen_j)->column == NULL && slot_seen(&dims[0], seen_i, seen_j)->packed != NULL);
    EXPECT(dim_block_bytes(&dims[0]) < (size_t)played * 2048);
    count_lamps();
    EXPECT(net_world_sum() == sum && dim_columns_made(&dims[0]) == played && dim_block_bytes(&dims[0]) < (size_t)played * 2048);
    dims[0].woken = 0;
    (void)block_at(seen_i * CHUNK, 0, seen_j * CHUNK);
    EXPECT(dims[0].woken == 1 && slot_seen(&dims[0], seen_i, seen_j)->column != NULL);

    /* A column that was made stays as the save has it, whatever the seed
     * would make there now; one nobody saw is made as the seed says now. */
    int fx = fresh_i * CHUNK + 5, fz = fresh_j * CHUNK + 5, sx = seen_i * CHUNK + 5, sz = seen_j * CHUNK + 5;
    int same_seen = 1, same_fresh = 1;
    world_seed = 78;
    for (int y = 0; y < WY; y++) {
        same_seen = same_seen && block_at(sx, y, sz) == CELL(sx, y, sz);
        same_fresh = same_fresh && block_at(fx, y, fz) == CELL(fx, y, fz);
    }
    int untouched = 1; /* the column seen held a beacon, a ruin or the start, or plain ground: either way, what was saved */
    for (int x = 0; x < CHUNK && untouched; x++)
        for (int y = 0; y < WY && untouched; y++)
            for (int z = 0; z < CHUNK; z++) untouched = untouched && block_at(seen_i * CHUNK + x, y, seen_j * CHUNK + z) == CELL(seen_i * CHUNK + x, y, seen_j * CHUNK + z);
    EXPECT(same_seen || !untouched);
    EXPECT(!same_fresh);
    world_seed = 77;

    /* Killed while it saves, with more columns made since the save before:
     * the file opens as the save before or as the new one, columns nobody
     * had seen and all. */
    flat_world(2);
    EXPECT(load_world(path) && save_world(path)); /* both roots in use */
    size_t a_size = 0;
    uint8_t* a = read_file(path, &a_size);
    EXPECT(a != NULL);
    if (a) {
        long whole = 0;
        int kept_old = 0, became_new = 0;
        for (long cut = -1; cut <= whole; cut += cut < 0 || cut > whole - 400 ? 1 : 7) {
            write_file(path, a, a_size, NULL, 0, NULL, 0);
            flat_world(2);
            int ok = load_world(path);
            EXPECT(ok && dim_columns_made(&dims[0]) == played && net_world_sum() == sum);
            set_block(fx, 40, fz, GLASS); /* a column made, and changed */
            (void)block_at(fx, 0, (fresh_j < 7 ? fz + CHUNK : fz - CHUNK)); /* and maybe one more made, as it is */
            int more = dim_columns_made(&dims[0]);
            EXPECT(more > played);
            before = save_written;
            save_cut = cut;
            int saved = save_world(path);
            save_cut = -1;
            save_dead = 0;
            if (cut < 0) {
                whole = save_written - before;
                EXPECT(saved && whole > 0 && whole < first_save / 2);
                continue;
            }
            EXPECT(saved == (cut >= whole));
            flat_world(2);
            ok = load_world(path);
            int made = dim_columns_made(&dims[0]);
            int is_new = made == more;
            EXPECT(ok && (is_new || made == played) && is_new == (cut >= whole - (long)sizeof(SaveHeader)));
            EXPECT(is_new ? !slot_seen(&dims[0], fresh_i, fresh_j)->fresh : net_world_sum() == sum);
            EXPECT((block_at(fx, 40, fz) == GLASS) == is_new);
            if (!ok || is_new != (cut >= whole - (long)sizeof(SaveHeader))) printf("  cut at %ld of %ld\n", cut, whole);
            kept_old += !is_new;
            became_new += is_new;
        }
        EXPECT(kept_old > 50 && became_new > (int)sizeof(SaveHeader));
        free(a);
    }
#undef CELL
    free(cells);
    unlink(path);
    goal_flags = 0;
    flat_world(2);
}

/* Places made to stay wait while nobody is in them, and the save keeps
 * them: they are found as they were left, in this game or the next. */
static void test_places_kept(void) {
    current = "places that wait";
    static Game gm;
    static SharedIo io;
    char path[1024];
    snprintf(path, sizeof path, "%s", tmp_path("places.hpbw"));
    unlink(path);
    flat_world(5);
    shared_world = 0;
    game_init(&gm);
    memset(&io, 0, sizeof io);
    seats[0].io = &io;
    reset_chests();
    reset_drops();
    reset_known_players();
    memset(lab_marks, 0, sizeof lab_marks);
    save_keepers[DIM_LAB] = (SaveKeeper){lab_marks_keep, lab_marks_restore};
    uint32_t home = world_sum();
    Player p = {9.5f, 7.0f, 9.5f, 0, 0, 0, 0};
    me->body = p;

    /* Made, entered and left: it waits, out of every dimension. */
    EXPECT(dim_open(DIM_LAB, 3) < 0);
    int d = make_lab(3, 4, 7);
    EXPECT(d > 0 && lab_is(d, 4, 7) && dim_make(DIM_LAB, 9, 5, 1) < 0); /* no larger than the world */
    dim_enter(me, d, 6.5f, 4, 6.5f);
    EXPECT(me->dim == d && here_i == d && block_at(5, 4, 5) == BRICKS && me->home_x == 9.5f);
    dims_tidy();
    EXPECT(dims[d].used && dim_open(DIM_LAB, 3) == d); /* someone is in it: it stays */
    dim_leave(me);
    EXPECT(me->dim == 0 && here_i == 0 && me->body.x == 9.5f && world_sum() == home);
    dims_tidy();
    EXPECT(!dims[d].used && dim_find(DIM_LAB, 3) < 0 && waiting_find(DIM_LAB, 3) && waiting_find(DIM_LAB, 3)->chunks == 4);
    size_t waits = waiting_find(DIM_LAB, 3) ? waiting_find(DIM_LAB, 3)->size : 0;
    EXPECT(waits > 0 && waits < 16 * 400 && dims_bytes() == columns_bytes(&dims[0]) + waits);
    printf("  a place of 4 x 4 chunks waits in %zu bytes (in memory: %zu)\n", waits, columns_bytes(&dims[0]));
    lab_marks[d] = 0;
    /* Opened again, it is as it was left; what is changed there stays changed. */
    d = dim_open(DIM_LAB, 3);
    EXPECT(lab_is(d, 4, 7) && !waiting_find(DIM_LAB, 3) && dim_open(DIM_LAB, 3) == d && dim_open(DIM_LAB, 4) < 0);
    act_in(d);
    set_block(12, 4, 5, BRICKS);
    chests[chest_at(8, 4, 8)].count[STONE] = 8;
    lab_marks[d] = 8;
    act_in(0);
    dims_tidy();
    d = dim_open(DIM_LAB, 3);
    EXPECT(lab_is(d, 4, 8));
    dims_tidy();

    /* A save keeps it, and a game started later finds it. */
    EXPECT(save_as(path, &p) && saved_file.place_count == 1 && saved_file.root.places.size == sizeof(SavedPlace));
    flat_world(2);
    game_init(&gm);
    memset(lab_marks, 0, sizeof lab_marks);
    EXPECT(dim_open(DIM_LAB, 3) < 0);
    Player q = {0};
    EXPECT(load_into(path, &q) && world_sum() == home && q.x == 9.5f && waiting_find(DIM_LAB, 3));
    d = dim_open(DIM_LAB, 3);
    EXPECT(lab_is(d, 4, 8));

    /* Saved with someone in it: the place as it is now, and the player in
     * the world where they left it. */
    dim_enter(me, d, 6.5f, 4, 6.5f);
    set_block(13, 4, 5, BRICKS);
    chests[chest_at(8, 4, 8)].count[STONE] = 9;
    lab_marks[d] = 9;
    long before = save_written;
    EXPECT(save_world(path) && dims[d].used && me->dim == d && saved_file.place_count == 1);
    long with_place = save_written - before;
    /* Nothing changed since: the place is not written again. */
    before = save_written;
    EXPECT(save_world(path) && save_written - before == (long)(sizeof(SaveRoot) + sizeof(SaveHeader)));
    EXPECT(with_place > (long)(sizeof(SaveRoot) + sizeof(SaveHeader)));
    flat_world(2);
    game_init(&gm);
    memset(lab_marks, 0, sizeof lab_marks);
    EXPECT(load_into(path, &q) && me->dim == 0 && q.x == 9.5f && q.z == 9.5f && world_sum() == home);
    EXPECT(lab_is(dim_open(DIM_LAB, 3), 4, 9));
    dims_tidy();

    /* More places than there are dimensions: all wait, are saved and come back. */
    for (int n = 10; n < 30; n++) {
        d = make_lab(n, 2 + n % 3, n % 11 + 1);
        EXPECT(d > 0);
        dims_tidy();
        EXPECT(waiting_find(DIM_LAB, n) != NULL);
    }
    EXPECT(dim_find(DIM_LAB, 12) < 0 && save_as(path, &p) && saved_file.place_count == 21);
    size_t file_size_now = 0;
    uint8_t* good = read_file(path, &file_size_now);
    flat_world(2);
    game_init(&gm);
    memset(lab_marks, 0, sizeof lab_marks);
    EXPECT(load_into(path, &q) && world_sum() == home);
    int found = 0;
    for (int n = 10; n < 30; n++) {
        d = dim_open(DIM_LAB, n);
        found += lab_is(d, 2 + n % 3, n % 11 + 1);
        dims_tidy();
    }
    EXPECT(found == 20 && lab_is(dim_open(DIM_LAB, 3), 4, 9));
    dims_tidy();
    /* As many open at once as there is room for, and no more: on a phone
     * the 9 it always had, the world among them... */
    dims_most = 9;
    int open = 0;
    for (int n = 10; n < 30; n++) open += dim_open(DIM_LAB, n) > 0;
    EXPECT(open == 8 && dim_make(DIM_OTHER, 0, 4, 0) < 0);
    dims_tidy();
    EXPECT(dim_find(DIM_LAB, 10) < 0 && dim_make(DIM_OTHER, 0, 4, 0) > 0);
    dims_tidy();
    /* ...and on a PC or a server, all twenty and the other side as well. */
    dims_most = MAX_DIMS;
    open = 0;
    for (int n = 10; n < 30; n++) open += dim_open(DIM_LAB, n) > 0;
    EXPECT(open == 20 && dim_make(DIM_OTHER, 0, 4, 0) > 0);
    dims_tidy();
    EXPECT(dims_most == DIMS_MOST && DIMS_MOST == MAX_DIMS); /* this build is not a phone's */

    /* A kind nobody reads here: what it kept goes through this game untouched. */
    save_keepers[DIM_LAB] = (SaveKeeper){NULL, NULL};
    flat_world(2);
    game_init(&gm);
    memset(lab_marks, 0, sizeof lab_marks);
    EXPECT(load_into(path, &q));
    d = dim_open(DIM_LAB, 3);
    EXPECT(d > 0 && dims[d].own_size == sizeof lab_marks[0] && lab_marks[d] == 0);
    act_in(d);
    set_block(14, 4, 5, BRICKS);
    act_in(0);
    dims_tidy();
    EXPECT(save_as(path, &p));
    save_keepers[DIM_LAB] = (SaveKeeper){lab_marks_keep, lab_marks_restore};
    flat_world(2);
    game_init(&gm);
    EXPECT(load_into(path, &q));
    d = dim_open(DIM_LAB, 3);
    EXPECT(d > 0 && lab_marks[d] == 9 && dims[d].own == NULL);
    act_in(d);
    EXPECT(block_at(14, 4, 5) == BRICKS);
    act_in(0);
    dims_tidy();

    /* A file whose places are damaged, or whose table tells of what cannot
     * be, is refused, and the game keeps what it has. */
    EXPECT(good != NULL);
    if (!good) return;
    flat_world(2);
    game_init(&gm);
    world_put(3, 3, 3, GLASS);
    make_lab(77, 2, 5);
    dims_tidy();
    uint32_t stays = world_sum();
    q = (Player){1, 2, 3, 0, 0, 0, 0};
    uint8_t* bad = malloc(file_size_now);
    SaveRoot root;
    int newer = -1;
    for (int slot = 0; slot < 2; slot++) {
        memcpy(&root, good + SAVE_ROOT_AT(slot), sizeof root);
        if (root.magic == SAVE_ROOT_MAGIC && root.places.size) newer = slot;
    }
    memcpy(&root, good + SAVE_ROOT_AT(newer), sizeof root);
    for (int kind = 0; kind < 6; kind++) {
        memcpy(bad, good, file_size_now);
        SavedPlace table[21];
        memcpy(table, bad + root.places.at, sizeof table);
        SaveRoot r = root;
        if (kind == 0) bad[table[4].data.at + 9] ^= 0x20;               /* a place's bytes */
        if (kind == 1) table[2].chunks = MAX_CHUNKS + 1;
        if (kind == 2) table[2].data.at = (uint32_t)file_size_now - 4;  /* past the end of the file */
        if (kind == 3) table[5].id = table[6].id;                        /* the same place twice */
        if (kind == 4) table[2].chunks += 1;                             /* not the side its bytes are of */
        if (kind == 5) r.places.size = sizeof(SavedPlace) * (MAX_WAITING + 1);
        memcpy(bad + root.places.at, table, sizeof table);
        if (kind >= 1 && kind <= 4) r.places.hash = bytes_hash(table, sizeof table);
        r.hash = bytes_hash(&r, offsetof(SaveRoot, hash));
        memcpy(bad + SAVE_ROOT_AT(newer), &r, sizeof r);
        bad[SAVE_ROOT_AT(1 - newer)] ^= 1; /* and no save before it to fall back on */
        write_file(path, bad, file_size_now, NULL, 0, NULL, 0);
        EXPECT(!load_into(path, &q));
        EXPECT(world_sum() == stays && q.x == 1 && waiting_find(DIM_LAB, 77) && !waiting_find(DIM_LAB, 3));
    }
    free(bad);
    write_file(path, good, file_size_now, NULL, 0, NULL, 0);
    EXPECT(load_into(path, &q) && waiting_find(DIM_LAB, 3) && !waiting_find(DIM_LAB, 77)); /* the file's places take the game's */
    free(good);

    /* The game killed while it saves a world and a place that both changed:
     * the file opens with both as they were, or both as they are now. */
    flat_world(5);
    game_init(&gm);
    memset(lab_marks, 0, sizeof lab_marks);
    me->inventory[GLASS] = 2;
    make_lab(3, 4, 2);
    dims_tidy();
    unlink(path);
    EXPECT(save_as(path, &p) && save_as(path, &p));
    size_t a_size = 0;
    uint8_t* a = read_file(path, &a_size);
    EXPECT(a != NULL);
    if (!a) return;
    long whole = 0;
    int olds = 0, news = 0;
    for (long cut = -1; cut <= whole; cut += cut < 0 || cut > whole - 400 ? 1 : 3) {
        write_file(path, a, a_size, NULL, 0, NULL, 0);
        flat_world(2);
        game_init(&gm);
        int ok = load_into(path, &q);
        d = dim_open(DIM_LAB, 3);
        EXPECT(ok && lab_is(d, 4, 2) && me->inventory[GLASS] == 2);
        act_in(d);
        set_block(7, 4, 5, BRICKS);
        chests[chest_at(8, 4, 8)].count[STONE] = 3;
        lab_marks[d] = 3;
        act_in(0);
        dims_tidy();
        set_block(9, 6, 9, GLASS);
        me->inventory[GLASS] = 1;
        before = save_written;
        save_cut = cut;
        int saved = save_as(path, &p);
        save_cut = -1;
        save_dead = 0;
        if (cut < 0) {
            whole = save_written - before;
            EXPECT(saved && whole > 0);
            continue;
        }
        EXPECT(saved == (cut >= whole));
        int counts = cut >= whole - (long)sizeof(SaveHeader);
        /* Cut one byte short of the root, the byte left out is the top of
         * the root's hash; when the root two saves ago left that very byte
         * there (one time in 256), the root on the disk is the new one
         * whole, and the new world opens whole: that is right too. */
        int last_of_root = cut == whole - (long)sizeof(SaveHeader) - 1;
        flat_world(2);
        game_init(&gm);
        memset(lab_marks, 0, sizeof lab_marks);
        ok = load_into(path, &q);
        int is_new = block_at(9, 6, 9) == GLASS;
        d = dim_open(DIM_LAB, 3);
        EXPECT(ok && (is_new == counts || (is_new && last_of_root)) && me->inventory[GLASS] == (is_new ? 1 : 2) &&
               lab_is(d, 4, is_new ? 3 : 2));
        if (!ok || (is_new != counts && !(is_new && last_of_root))) printf("  cut at %ld of %ld\n", cut, whole);
        olds += !is_new;
        news += is_new;
    }
    EXPECT(olds > 100 && news > 60);
    free(a);

    /* A place's column whose blocks and forms change at every cell and that
     * keeps as many carvings of 16 as a column may, as their cubes (as when
     * the world's dictionary of pieces has no room for theirs): more bytes
     * than a 16-bit size tells, waiting, saved and brought back whole. */
    flat_world(2);
    game_init(&gm);
    memset(lab_marks, 0, sizeof lab_marks);
    d = make_lab(5, 2, 1);
    act_in(d);
    for (int x = 16; x < 32; x++)
        for (int y = 4; y < WY; y++)
            for (int z = 16; z < 32; z++) {
                int odd = (x + y + z) & 1;
                world_put(x, y, z, odd ? BRICKS : STONE);
                if (odd) form_put(x, y, z, MAKE_FORM(SHAPE_RAMP, DIR_NX, 1));
            }
    static uint8_t relief[512], read_back[512];
    int carved = 0;
    for (int k = 0; k < CARVINGS_MOST; k++) {
        memset(relief, 0xA5, sizeof relief);
        relief[k] = (uint8_t)k;
        carved += carve_block(16 + k % 16, 4 + k / 16, 19, 16, relief);
    }
    static uint8_t long_column[COLUMN_ENCODED_MAX];
    carvings_whole = 1;
    size_t long_size = encode_column(world_column(1, 1), slot_seen(this_dim, 1, 1)->forms, slot_seen(this_dim, 1, 1)->carvings, long_column);
    act_in(0);
    EXPECT(carved == CARVINGS_MOST && long_size > 0xFFFF);
    printf("  a place's column of %zu bytes\n", long_size);
    dims_tidy();
    EXPECT(waiting_find(DIM_LAB, 5) && waiting_find(DIM_LAB, 5)->size > long_size);
    for (int round = 0; round < 2; round++) {
        if (round == 1) { /* and through a save */
            EXPECT(save_as(path, &p));
            flat_world(2);
            game_init(&gm);
            memset(lab_marks, 0, sizeof lab_marks);
            EXPECT(load_into(path, &q) && waiting_find(DIM_LAB, 5));
        }
        d = dim_open(DIM_LAB, 5);
        EXPECT(lab_is(d, 2, 1));
        act_in(d);
        int same = 1, res = 0;
        for (int x = 16; x < 32; x++)
            for (int y = 4 + CARVINGS_MOST / 16; y < WY; y++)
                for (int z = 16; z < 32; z++) {
                    int odd = (x + y + z) & 1;
                    same = same && block_at(x, y, z) == (odd ? BRICKS : STONE) && form_at(x, y, z) == (odd ? MAKE_FORM(SHAPE_RAMP, DIR_NX, 1) : 0);
                }
        for (int k = 0; k < CARVINGS_MOST; k++) {
            memset(relief, 0xA5, sizeof relief);
            relief[k] = (uint8_t)k;
            same = same && carving_at(16 + k % 16, 4 + k / 16, 19, &res, read_back) && res == 16 && memcmp(read_back, relief, 512) == 0;
        }
        act_in(0);
        EXPECT(same);
        dims_tidy();
    }
    carvings_whole = 0;
    me->inventory[GLASS] = 0;
    save_keepers[DIM_LAB] = (SaveKeeper){NULL, NULL};
    dims_reset();
    reset_chests();
    reset_known_players();
}

/* More places made to stay than a save used to hold (256 waiting, and some
 * open as it was written): all are saved and come back, on a phone too, one
 * at a time; past the most a save keeps, no new one is made, and those
 * there still open. */
static void test_many_places(void) {
    current = "many places kept";
    static Game gm;
    static SharedIo io;
    char path[1024];
    snprintf(path, sizeof path, "%s", tmp_path("many.hpbw"));
    unlink(path);
    flat_world(5);
    shared_world = 0;
    game_init(&gm);
    memset(&io, 0, sizeof io);
    seats[0].io = &io;
    reset_chests();
    reset_drops();
    reset_known_players();
    memset(lab_marks, 0, sizeof lab_marks);
    save_keepers[DIM_LAB] = (SaveKeeper){lab_marks_keep, lab_marks_restore};
    Player p = {9.5f, 7.0f, 9.5f, 0, 0, 0, 0}, q = {0};
    me->body = p;
    enum { WAITS = 300, OPEN = 40 };
    int made = 0;
    for (int n = 0; n < WAITS; n++) {
        made += make_lab(1000 + n, 1, n % 11 + 1) > 0;
        dims_tidy();
    }
    for (int k = 0; k < OPEN; k++) made += make_lab(5000 + k, 1, k % 11 + 1) > 0; /* open as the game is saved */
    EXPECT(made == WAITS + OPEN && places_kept() == WAITS + OPEN);
    EXPECT(save_as(path, &p) && saved_file.place_count == WAITS + OPEN);
    /* Opened on a phone, which has 9 at once: each comes back as it was. */
    dims_most = 9;
    flat_world(2);
    game_init(&gm);
    memset(lab_marks, 0, sizeof lab_marks);
    EXPECT(load_into(path, &q) && places_kept() == WAITS + OPEN);
    int found = 0;
    for (int n = 0; n < WAITS + OPEN; n++) {
        int id = n < WAITS ? 1000 + n : 5000 + n - WAITS, mark = (n < WAITS ? n : n - WAITS) % 11 + 1;
        found += lab_is(dim_open(DIM_LAB, id), 1, mark);
        dims_tidy();
    }
    EXPECT(found == WAITS + OPEN);
    /* As many as a save keeps, and no new one past them... */
    dims_most = MAX_DIMS;
    int more = 0;
    while (more < MAX_WAITING && make_lab(9000 + more, 1, 3) > 0) {
        more++;
        dims_tidy();
    }
    EXPECT(more == MAX_WAITING - WAITS - OPEN && places_kept() == MAX_WAITING);
    EXPECT(dim_make(DIM_LAB, 8999, 1, 1) < 0 && dim_make(DIM_OTHER, 0, 2, 0) > 0); /* one that does not stay is still made */
    dims_tidy();
    /* ...while those there open, and the save keeps every one. */
    EXPECT(lab_is(dim_open(DIM_LAB, 1007), 1, 8) && places_kept() == MAX_WAITING);
    EXPECT(save_as(path, &p) && saved_file.place_count == MAX_WAITING);
    dims_tidy();
    flat_world(2);
    game_init(&gm);
    memset(lab_marks, 0, sizeof lab_marks);
    EXPECT(load_into(path, &q) && places_kept() == MAX_WAITING && lab_is(dim_open(DIM_LAB, 9000 + more - 1), 1, 3));
    dims_tidy();
    dims_most = DIMS_MOST;
    save_keepers[DIM_LAB] = (SaveKeeper){NULL, NULL};
    dims_reset();
    reset_chests();
    reset_known_players();
    unlink(path);
}

/* ---- A whole game, with no screen ---------------------------------------- */

/* The world's steps that go by where the players are, with the one player
 * of these tests put at a place first. */
static void survivors_near(float dt, int is_night, float px, float pz, uint32_t tick) {
    me->body.x = px;
    me->body.z = pz;
    update_survivors(dt, is_night, tick);
}
static int night_near(float dt, uint32_t tick, int is_night, float px, float py, float pz, int sheltered) {
    me->body.x = px;
    me->body.y = py;
    me->body.z = pz;
    me->sheltered = sheltered;
    me->grabbed_now = 0;
    update_night(dt, tick, is_night);
    return me->grabbed_now;
}
static void pickups_near(float spawn_x, float spawn_z, float px, float pz) {
    me->body.x = px;
    me->body.z = pz;
    place_pickups(spawn_x, spawn_z);
}
static void pickups_follow(float px, float pz) {
    me->body.x = px;
    me->body.z = pz;
    follow_pickups();
}
static int drops_near(float dt, float px, float py, float pz) {
    drops_fall(dt);
    return drops_take(px, py, pz);
}

static void steps(Game* gm, SharedIo* io, int n) {
    for (int i = 0; i < n; i++) game_step(gm, io, 1 / 60.0f);
}

/* The Coletores' walking (creatures.c): a box for a body, tested at its
 * feet and its head; out of the water to the nearest dry ground; a short
 * path round a wall and round a hill (never through its cave) to whoever
 * they hunt; a block that comes into one does not lift it on top; dragging,
 * the nearest free way; and an ambush never on a roof. */
static void walk_line(int x0, int x1, int z, int y0, int y1, int b) {
    for (int x = x0; x <= x1; x++)
        for (int y = y0; y <= y1; y++) world_put(x, y, z, b);
}

static void test_coletores_walk(void) {
    current = "the Coletores' walking";
    flat_world(2);
    creature_count = 0;
    memset(night, 0, sizeof(Creature) * MAX_NIGHT);
    memset(night_way, 0, sizeof(NightWay) * MAX_NIGHT);
    int limit = night_limit;
    night_limit = 0; /* none new comes out: only the one put here */
    int others[MAX_PLAYERS];
    for (int i = 0; i < MAX_PLAYERS; i++) others[i] = seats[i].used, seats[i].used = &seats[i] == me ? seats[i].used : 0;
    static SharedIo io;
    memset(&io, 0, sizeof io);
    SharedIo* io_before = me->io;
    me->io = &io;
    me->grab_by = -1, me->grab_grace = 0, me->build = 0;
    Creature* c = &night[0];
#define COLETOR_AT(px, pz) \
    (memset(c, 0, sizeof *c), memset(&night_way[0], 0, sizeof night_way[0]), c->kind = KIND_NIGHT, c->alive = 1, c->x = (px), c->y = 3, c->z = (pz), c->on_ground = 1)
    /* The body: between two pillars a block apart a point goes through, the Coletor does not. */
    walk_line(20, 20, 30, 3, 5, STONE);
    walk_line(22, 22, 30, 3, 5, STONE);
    COLETOR_AT(21.5f, 34.5f);
    c->speed = 2;
    Creature point = *c;
    point.kind = KIND_PEACEFUL;
    for (int k = 0; k < 150; k++) {
        c->target_yaw = point.target_yaw = 0; /* north, -z */
        step_creature(c, 1 / 30.0f);
        step_creature(&point, 1 / 30.0f);
    }
    EXPECT(c->z > 31.5f && point.z < 29.5f);
    /* Its head: a bar at the height of its back stops it, with room at its feet. */
    walk_line(20, 22, 30, 3, 5, AIR);
    walk_line(36, 46, 30, 4, 4, STONE);
    COLETOR_AT(41.5f, 34.5f);
    c->speed = 2;
    for (int k = 0; k < 150; k++) c->target_yaw = 0, step_creature(c, 1 / 30.0f);
    EXPECT(c->z > 31.0f && c->y < 3.5f);
    walk_line(36, 46, 30, 4, 4, AIR);
    /* Water: one in a pond swims to the nearest dry ground, and is out. */
    for (int x = 10; x <= 20; x++)
        for (int z = 10; z <= 20; z++) world_put(x, 1, z, WATER), world_put(x, 2, z, WATER);
    COLETOR_AT(13.5f, 15.5f);
    c->y = 1, c->speed = 2, c->target_yaw = 1.5f; /* facing the far shore */
    int out = 0;
    for (int k = 0; k < 30 * 20 && !out; k++) {
        step_creature(c, 1 / 30.0f);
        int feet = (int)floorf(c->y + 0.1f);
        out = block_at((int)floorf(c->x), feet, (int)floorf(c->z)) != WATER && block_at((int)floorf(c->x), feet - 1, (int)floorf(c->z)) != WATER;
    }
    EXPECT(out && c->y >= 2.99f);
    for (int x = 10; x <= 20; x++)
        for (int z = 10; z <= 20; z++) world_put(x, 1, z, STONE), world_put(x, 2, z, STONE);
    /* A block put where it stands: out to the side, never up onto it. */
    COLETOR_AT(30.5f, 40.5f);
    world_put(30, 3, 40, STONE);
    for (int k = 0; k < 30; k++) step_creature(c, 1 / 30.0f);
    EXPECT(c->y < 3.5f && ((int)floorf(c->x) != 30 || (int)floorf(c->z) != 40));
    world_put(30, 3, 40, AIR);
    /* Dragging into a long wall: the nearest free way along it. */
    walk_line(1, 62, 27, 3, 5, STONE);
    COLETOR_AT(30.5f, 29.6f);
    float h = free_heading(c, 0);
    EXPECT(fabsf(wrap_angle(h)) > 0.3f && fabsf(wrap_angle(h)) < 2.0f);
    walk_line(1, 62, 27, 3, 5, AIR);
    /* An ambush is never on a roof: with one over its head, the ground under it. */
    for (int x = 20; x <= 30; x++)
        for (int z = 44; z <= 54; z++) world_put(x, 8, z, STONE);
    me->body.x = 10.5f, me->body.y = 3, me->body.z = 49.5f;
    float wx, wy, wz;
    EXPECT(!ambush_spot(me, 3, 25.5f, 49.5f, &wx, &wy, &wz) || wy < 4.5f);
    for (int x = 20; x <= 30; x++)
        for (int z = 44; z <= 54; z++) world_put(x, 8, z, AIR);
    /* Hunting: round a wall through its gap, to the player behind it. */
    walk_line(5, 58, 30, 3, 5, STONE);
    walk_line(40, 42, 30, 3, 5, AIR);
    COLETOR_AT(30.5f, 36.5f);
    c->hunting = HUNT_YES;
    int reached = 0;
    for (int k = 0; k < 30 * 30 && !reached; k++) {
        reached = night_near(1 / 30.0f, (uint32_t)(300 + k), 1, 30.5f, 3, 24.5f, 0) || me->grab_by == 0;
        if (!c->alive) break;
    }
    EXPECT(reached);
    me->grab_by = -1;
    walk_line(5, 58, 30, 3, 5, AIR);
    /* Round a hill, not into its cave: the straight way goes through it. */
    for (int x = 40; x <= 50; x++)
        for (int z = 38; z <= 52; z++)
            for (int y = 3; y <= 7; y++) world_put(x, y, z, STONE);
    walk_line(40, 50, 45, 3, 4, AIR); /* a tunnel right through */
    COLETOR_AT(34.5f, 45.5f);
    c->hunting = HUNT_YES;
    me->grab_grace = 0;
    reached = 0;
    int turned = 0, was = c->hunting;
    for (int k = 0; k < 30 * 40 && !reached; k++) {
        reached = night_near(1 / 30.0f, (uint32_t)(900 + k), 1, 55.5f, 3, 45.5f, 0) || me->grab_by == 0;
        turned += was && !c->hunting;
        was = c->hunting;
        EXPECT(!under_earth(c->x, c->y + 0.5f, c->z) || reached);
        if (!c->alive) break;
    }
    EXPECT(reached && !turned);
    me->grab_by = -1;
    /* The stumble: hunting someone up on a pillar behind a low wall with a
     * gap of 0 to 3 blocks, whoever looks down at it. The classic Coletor
     * (a mod's) walks into the wall again and again and wins the hidden
     * achievement; the walking of today never does, and does not keep
     * pushing at the wall or the gap either. */
    {
        for (int y = 3; y <= 11; y++) world_put(30, y, 24, STONE); /* the pillar */
        for (int gap = 0; gap <= 3; gap++)
            for (int classic = 0; classic <= 1; classic++) {
                walk_line(14, 46, 30, 3, 4, STONE);
                if (gap) walk_line(30 - gap / 2, 30 - gap / 2 + gap - 1, 30, 3, 4, AIR);
                script_coletor_classic = classic;
                goal_flags &= ~GOAL_STUMBLE;
                COLETOR_AT(30.5f, 34.5f);
                c->hunting = HUNT_YES;
                float dx = 0, dy = 4 - (12 + EYE_HEIGHT), dz = 34.5f - 24.5f; /* looking down at where it comes from */
                me->body.yaw = atan2f(dx, -dz), me->body.pitch = atan2f(dy, sqrtf(dx * dx + dz * dz));
                int bumps = 0, turning = 0;
                for (int k = 0; k < 30 * 12; k++) {
                    night_near(1 / 30.0f, (uint32_t)(1500 + 40 * gap + k), 1, 30.5f, 12, 24.5f, 0);
                    int now = night_way[0].turn_for > 0;
                    bumps += now && !turning; /* each bump of the walk of today starts a held turn */
                    turning = now;
                    c->hunting = HUNT_YES, c->warn = 0;
                    if (!c->alive) break;
                }
                if (!classic) EXPECT(!(goal_flags & GOAL_STUMBLE) && bumps <= 12);
                if (classic && gap == 0) EXPECT(goal_flags & GOAL_STUMBLE);
            }
        script_coletor_classic = 0;
        goal_flags &= ~GOAL_STUMBLE;
        walk_line(14, 46, 30, 3, 4, AIR);
        for (int y = 3; y <= 11; y++) world_put(30, y, 24, AIR);
        me->body.yaw = me->body.pitch = 0;
        /* A mod's script asks for it by name. */
        api_setting("coletor_classic", 1);
        EXPECT(script_coletor_classic == 1);
        api_setting("coletor_classic", 0);
        EXPECT(script_coletor_classic == 0);
    }
    /* Out of the mist and into it: one comes into sight slowly; the last
     * of a pack, in the mist, goes back into it slowly, no smoke; out of
     * it, it is gone in a puff at once. Prowling in it, a shadow. */
    {
        int by[BEACONS], bx = beacon_x[0], bz = beacon_z[0];
        for (int k = 0; k < BEACONS; k++) by[k] = beacon_y[k], beacon_y[k] = -1; /* no mist anywhere */
        EXPECT(mist_at(10.5f, 10.5f) == 0);
        COLETOR_AT(10.5f, 10.5f);
        c->hidden = c->hide_to = 1;
        for (int k = 0; k < 30 * 3; k++) night_near(1 / 30.0f, (uint32_t)(2000 + k), 1, 60.5f, 3, 60.5f, 1);
        EXPECT(c->alive && c->hidden == 0);
        c->pack = 1; /* the last of its pack, out of the mist */
        for (int k = 0; k < 30; k++) night_near(1 / 30.0f, (uint32_t)(2100 + k), 1, 60.5f, 3, 60.5f, 1);
        EXPECT(!c->alive);
        beacon_x[0] = 12, beacon_y[0] = 3, beacon_z[0] = 12; /* an unlit beacon: the mist round it */
        EXPECT(mist_at(10.5f, 10.5f) >= 0.5f);
        COLETOR_AT(10.5f, 10.5f);
        c->pack = 1;
        for (int k = 0; k < 30; k++) night_near(1 / 30.0f, (uint32_t)(2200 + k), 1, 60.5f, 3, 60.5f, 1);
        EXPECT(c->alive && c->leaving && c->hidden > 0.1f && c->hidden < 1);
        for (int k = 0; k < 30 * 3; k++) night_near(1 / 30.0f, (uint32_t)(2300 + k), 1, 60.5f, 3, 60.5f, 1);
        EXPECT(!c->alive && c->hidden == 1); /* whole, never past it: a client mends a value outside 0 to 1 */
        /* Two of a pack prowling in the mist: the one waiting is a shadow, the bait a shape. */
        COLETOR_AT(10.5f, 10.5f);
        night[1] = *c;
        night[1].x = 12.5f;
        c->pack = night[1].pack = 1, night[1].slot = 1;
        c->hunting = HUNT_BAIT, night[1].hunting = HUNT_HIDE;
        c->timer = night[1].timer = 60;
        for (int k = 0; k < 30 * 3; k++) night_near(1 / 30.0f, (uint32_t)(2400 + k), 1, 10.5f, 3, 22.5f, 0);
        EXPECT(night[1].alive && (night[1].hunting != HUNT_HIDE || night[1].hidden > 0.5f));
        EXPECT(c->alive && (c->hunting != HUNT_BAIT || (c->hidden > 0.2f && c->hidden < 0.6f)));
        for (int k = 0; k < BEACONS; k++) beacon_y[k] = by[k];
        beacon_x[0] = bx, beacon_z[0] = bz;
    }
#undef COLETOR_AT
    memset(night, 0, sizeof(Creature) * MAX_NIGHT);
    night_limit = limit;
    me->io = io_before;
    for (int i = 0; i < MAX_PLAYERS; i++) seats[i].used = others[i];
}

/* What a server does: opens a world, puts a player in it and steps the game
 * with what that player asks for, with nothing drawn or played. */
/* The Coletores (creatures.c): packs of three or four, never alone; they prowl first, one
 * shown as bait ahead of the player and the others hidden behind them
 * where they would run; sprung, they stalk (the warning) before they run,
 * then close in from every side faster than the player walks; a lamp in
 * hand startles them a moment, a shelter is out of their reach, and the
 * last of a pack goes back into the mist. The body drawn from the author's brother's model. */
static void test_coletores(void) {
    current = "the Coletores";
    flat_world(2);
    creature_count = 0;
    memset(night, 0, sizeof(Creature) * MAX_NIGHT);
    int limit = night_limit;
    night_limit = 10;
    static SharedIo io;
    memset(&io, 0, sizeof io);
    SharedIo* io_before = me->io;
    me->io = &io;
    me->grab_by = -1;
    me->grab_grace = 0;
    me->build = 0;
    float px = 32.5f, py = 3, pz = 32.5f;
    EXPECT(!calm_at(px, pz)); /* no sanctuary here: they would stop at its edge */
    int others[MAX_PLAYERS]; /* only this player in the world: the pack goes for them */
    for (int i = 0; i < MAX_PLAYERS; i++) others[i] = seats[i].used, seats[i].used = &seats[i] == me ? seats[i].used : 0;
    /* They come as a pack, the same number for all of it, each its place. */
    int packs = 0, alone = 0, first = -1;
    for (int i = 0; i < 400 && first < 0; i++) {
        night_near(0.05f, (uint32_t)(100 + i), 1, px, py, pz, 1); /* sheltered: they come, and do not hunt */
        for (int k = 0; k < MAX_NIGHT; k++)
            if (night[k].alive && first < 0) first = k;
    }
    EXPECT(first >= 0);
    if (first < 0) {
        night_limit = limit;
        for (int i = 0; i < MAX_PLAYERS; i++)
            if (&seats[i] != me) seats[i].used = others[i];
        me->io = io_before;
        return;
    }
    int id = night[first].pack, members = 0, slots = 0;
    for (int k = 0; k < MAX_NIGHT; k++)
        if (night[k].alive && night[k].pack == id) members++, slots |= 1 << night[k].slot;
    EXPECT(id > 0 && members >= COLETOR_PACK_LEAST && members <= COLETOR_PACK_MOST && slots == (1 << members) - 1);
    for (int k = 0; k < MAX_NIGHT; k++) packs += night[k].alive && night[k].slot == 0, alone += night[k].alive && !night[k].pack;
    EXPECT(packs >= 1 && alone == 0);

    /* Only this pack from here on, put behind the player and to the side; they look towards -z. A wall
     * stands behind them, six blocks off, like a hill. */
    night_limit = 0;
    for (int k = 0; k < MAX_NIGHT; k++)
        if (night[k].pack != id) night[k].alive = 0;
    int n = 0;
    for (int k = 0; k < MAX_NIGHT; k++) {
        if (!night[k].alive) continue;
        night[k].x = px + 12 + (float)n, night[k].z = pz + 12 + (float)n, night[k].y = py, night[k].hunting = 0, night[k].warn = 0;
        n++;
    }
    me->body.yaw = 0;
    for (int x = (int)px - 4; x <= (int)px + 4; x++)
        for (int y = 3; y <= 5; y++) world_put(x, y, (int)pz + 6, STONE);
    /* Found: all of it hunts, and first it prowls (the ambush): the lowest place shows itself, the others hide. */
    night_near(0.05f, 600, 1, px, py, pz, 0);
    int hunting = 0, warned = 0, baits = 0, hiders = 0;
    for (int k = 0; k < MAX_NIGHT; k++)
        if (night[k].alive) hunting += night[k].hunting != HUNT_NO, warned += night[k].warn > 0,
                            baits += night[k].hunting == HUNT_BAIT && night[k].slot == 0, hiders += night[k].hunting == HUNT_HIDE;
    EXPECT(hunting == members && warned == 0 && baits == 1 && hiders == members - 1);
    /* Eleven seconds on: the bait ahead, in sight; the others behind the player, out of sight behind the wall; none grabs. */
    int grabbed = 0;
    for (int i = 0; i < 220; i++) grabbed |= night_near(0.05f, (uint32_t)(601 + i), 1, px, py, pz, 0);
    int ahead = 0, hidden = 0, still = 0;
    for (int k = 0; k < MAX_NIGHT; k++) {
        const Creature* c = &night[k];
        if (!c->alive) continue;
        int seen = sight_clear(px, py + EYE_HEIGHT, pz, c->x, c->y + 1.6f, c->z);
        if (c->hunting == HUNT_BAIT) ahead += seen && c->z < pz - 8;
        if (c->hunting == HUNT_HIDE) hidden += !seen && c->z > pz + 6, still += c->speed < 0.5f;
        still += c->hunting == HUNT_YES; /* sprung too soon */
    }
    EXPECT(!grabbed && me->grab_by < 0 && ahead == 1 && hidden == members - 1 && still >= members - 1);
    /* The player runs from the bait, into the ambush: it springs, every one of it calling (the warning) first. */
    float ambush_x = px, ambush_z = pz;
    for (int k = 0; k < MAX_NIGHT; k++)
        if (night[k].alive && night[k].hunting == HUNT_HIDE) ambush_x = night[k].x, ambush_z = night[k].z;
    for (int x = (int)px - 4; x <= (int)px + 4; x++)
        for (int y = 3; y <= 5; y++) world_put(x, y, (int)pz + 6, AIR);
    px = ambush_x, pz = ambush_z - 4;
    grabbed = night_near(0.05f, 730, 1, px, py, pz, 0);
    hunting = warned = 0;
    for (int k = 0; k < MAX_NIGHT; k++)
        if (night[k].alive) hunting += night[k].hunting == HUNT_YES, warned += night[k].warn > COLETOR_STALK - 0.2f;
    EXPECT(!grabbed && hunting == members && warned == members);
    float nearest = 1e9f;
    for (int i = 0; i < 50; i++) { /* 2.5 seconds of the four it stalks: round the player, none grabs */
        grabbed |= night_near(0.05f, (uint32_t)(731 + i), 1, px, py, pz, 0);
        for (int k = 0; k < MAX_NIGHT; k++)
            if (night[k].alive) nearest = fminf(nearest, hypotf(night[k].x - px, night[k].z - pz));
    }
    EXPECT(!grabbed && me->grab_by < 0 && nearest > COLETOR_CLOSE);
    /* Then they run, faster than the player walks, and close in from more than one side. */
    for (int i = 0; i < 40; i++) night_near(0.05f, (uint32_t)(781 + i), 1, px, py, pz, 0);
    float fastest = 0;
    for (int k = 0; k < MAX_NIGHT; k++)
        if (night[k].alive && night[k].warn <= 0) fastest = fmaxf(fastest, night[k].speed);
    EXPECT(fastest == COLETOR_SPEED && COLETOR_SPEED > 4.3f);
    float least = 7, most = -7;
    for (int k = 0; k < MAX_NIGHT; k++) {
        if (!night[k].alive) continue;
        float a = atan2f(night[k].x - px, night[k].z - pz);
        least = fminf(least, a), most = fmaxf(most, a);
    }
    EXPECT(most - least > 1.2f); /* not all from one side */

    /* A prowl that runs out springs too. */
    for (int k = 0; k < MAX_NIGHT; k++)
        if (night[k].alive) night[k].hunting = night[k].slot ? HUNT_HIDE : HUNT_BAIT, night[k].timer = 0.01f, night[k].warn = 0;
    night_near(0.05f, 830, 1, px, py, pz, 0);
    hunting = 0;
    for (int k = 0; k < MAX_NIGHT; k++) hunting += night[k].alive && night[k].hunting == HUNT_YES && night[k].warn > 0;
    EXPECT(hunting == members);

    /* A lamp in hand startles them by habit, in the mist too: a short start back, and they stalk again
     * first; then they are used to it for a while, and come back. */
    me->inventory[LAMP] = 1;
    io.selected = palette_index(LAMP);
    for (int k = 0; k < MAX_NIGHT; k++)
        if (night[k].alive) night[k].x = px + 2.5f + k * 0.3f, night[k].z = pz, night[k].flee = 0, night[k].warn = 0, night[k].hp = 0;
    grabbed = night_near(0.05f, 840, 1, px, py, pz, 0);
    int fled = 0;
    for (int k = 0; k < MAX_NIGHT; k++)
        if (night[k].alive) fled += night[k].flee > 0 && night[k].flee <= COLETOR_RECOIL && night[k].warn >= 2.0f;
    EXPECT(!grabbed && fled == members);
    for (int i = 0; i < 30; i++) grabbed |= night_near(0.05f, (uint32_t)(841 + i), 1, px, py, pz, 0); /* 1.5 s: the start is over */
    int used = 0;
    for (int k = 0; k < MAX_NIGHT; k++)
        if (night[k].alive) used += night[k].flee <= 0 && night[k].hp > 0 && night[k].hunting == HUNT_YES;
    EXPECT(!grabbed && used == members);
    /* Each start is shorter than the one before, until the lamp in hand does nothing. */
    float last = COLETOR_RECOIL;
    for (int time = 1; time <= COLETOR_STARTLES; time++) {
        for (int k = 0; k < MAX_NIGHT; k++)
            if (night[k].alive) night[k].x = px + 2.5f + k * 0.3f, night[k].z = pz, night[k].flee = 0, night[k].hp = 0, night[k].warn = 3;
        grabbed |= night_near(0.05f, (uint32_t)(880 + time), 1, px, py, pz, 0);
        int shorter = 0, none = 0;
        float longest = 0;
        for (int k = 0; k < MAX_NIGHT; k++) {
            if (!night[k].alive) continue;
            longest = fmaxf(longest, night[k].flee);
            shorter += night[k].flee > 0 && night[k].flee < last, none += night[k].flee <= 0;
        }
        if (time < COLETOR_STARTLES) EXPECT(shorter == members);
        else EXPECT(none == members); /* used to it: no start at all */
        if (longest > 0) last = longest;
    }
    EXPECT(!grabbed);
    io.selected = 0;
    me->inventory[LAMP] = 0;

    /* A shelter is out of their reach: they stop hunting. */
    night_near(0.05f, 701, 1, px, py, pz, 1);
    hunting = 0;
    for (int k = 0; k < MAX_NIGHT; k++) hunting += night[k].alive && night[k].hunting;
    EXPECT(hunting == 0);

    /* Never alone: when only one of the pack is left, it goes back into the
     * mist (fading out there, COLETOR_EMERGE seconds). */
    for (int k = 0, kept = 0; k < MAX_NIGHT; k++)
        if (night[k].alive && night[k].pack == id && kept++) night[k].alive = 0;
    for (int i = 0; i < 20 + (int)(COLETOR_EMERGE / 0.05f); i++) night_near(0.05f, (uint32_t)(800 + i), 1, px, py, pz, 1);
    int left = 0;
    for (int k = 0; k < MAX_NIGHT; k++) left += night[k].alive;
    EXPECT(left == 0);

    /* Their body: the model, two blocks tall, the head forward (toward -z). */
    float lo = 1e9f, hi = -1e9f, head_z = 0;
    for (int t = 0; t < COLETOR_TRIS; t++)
        for (int k = 0; k < 3; k++) {
            lo = fminf(lo, coletor_tris[t].at[k][1]), hi = fmaxf(hi, coletor_tris[t].at[k][1]);
            if (coletor_tris[t].part == COLETOR_PARTS - 1) head_z += coletor_tris[t].at[k][2];
        }
    EXPECT(COLETOR_TRIS == 648 && fabsf(lo) < 0.001f && fabsf(hi - 2.0f) < 0.001f && head_z < 0);

    night_limit = limit;
    memset(night, 0, sizeof(Creature) * MAX_NIGHT);
    for (int i = 0; i < MAX_PLAYERS; i++)
        if (&seats[i] != me) seats[i].used = others[i];
    me->io = io_before;
}

/* ---- Several players ---------------------------------------------------- */

/* A world for several players, as a server runs it: each has their own
 * seat, bag, hunger and grab; the creatures go for the nearest; and the
 * save keeps every one of them. */
/* Caves: from the seed, in the columns not
 * yet made; stone coal and pedra-lume in their walls; dark, with no mist of
 * the rules and no creature of the night in them. */
static void test_caves(void) {
    current = "caves";
    dims_reset();
    world_chunks = 8;
    world_seed = 7;
    generate_world();
    memset(night, 0, sizeof(Creature) * MAX_NIGHT);
    int w = WX, earth = 0, cave = 0, coal = 0, lume = 0, lume_wrong = 0, mouths = 0, cx = -1, cy = 0, cz = 0;
    for (int x = 1; x < w - 1; x++)
        for (int z = 1; z < w - 1; z++) {
            int h = terrain_height(x, z);
            mouths += h > WATER_LEVEL + 1 && block_at(x, h, z) == AIR && block_at(x, h - 1, z) == AIR; /* the ground opened: a mouth */
            for (int y = 2; y < h; y++) {
                int b = block_at(x, y, z);
                if (b == AIR) {
                    cave++;
                    if (cx < 0 && y < h - 4 && block_at(x, y + 1, z) == AIR && block_at(x, y - 1, z) != AIR) cx = x, cy = y, cz = z;
                } else if (is_earth(b)) earth++;
                coal += b == COAL_STONE;
                lume += b == LUME;
                if (b == LUME) {
                    int wall = 0;
                    for (int f = 0; f < 6; f++) wall |= block_at(x + face_normal[f][0], y + face_normal[f][1], z + face_normal[f][2]) == AIR;
                    lume_wrong += y >= 14 || !wall;
                }
            }
        }
    printf("  caves: %d of %d blocks under the ground are air (%.1f%%), %d mouths, %d coal, %d pedra-lume\n", cave, cave + earth,
           100.0 * cave / (cave + earth), mouths, coal, lume);
    EXPECT(cave * 100 >= 3 * (cave + earth) && cave * 100 <= 12 * (cave + earth)); /* the author: 5 to 8% of the stone */
    EXPECT(mouths > 0 && coal > lume && lume > 0 && lume_wrong == 0);
    /* Each column made as it was touched counted what gives light in it (the
     * pedra-lume, a building's lit windows), as a count of the whole place would. */
    int lamps_ok = 1;
    for (int ci = 0; ci < CHUNKS; ci++)
        for (int cj = 0; cj < CHUNKS; cj++) {
            const Column* col = slot_seen(this_dim, ci, cj)->column;
            int n = col ? column_lights(col) : 0;
            lamps_ok &= slot_seen(this_dim, ci, cj)->lamps >= n;
        }
    EXPECT(lamps_ok);
    /* The ores are natural ground: the station still finds its place among them. */
    EXPECT(is_natural(COAL_STONE) && is_natural(LUME));
    place_station();
    EXPECT(station_y >= 0);
    station_y = -1; /* the tests after this one start with no station, as before */
    /* In one: ground over it, no mist, and none of the night come near. */
    EXPECT(cx >= 0);
    if (cx < 0) return;
    EXPECT(under_earth(cx + 0.5f, cy, cz + 0.5f) && !under_earth(cx + 0.5f, terrain_height(cx, cz) + 1, cz + 0.5f));
    me->body = (Player){cx + 0.5f, (float)cy, cz + 0.5f, 0, 0, 0, 1};
    me->sheltered = 0;
    EXPECT(in_cave(me));
    static Game gm;
    gm.frames = 1;
    step_sky(&gm);
    EXPECT(me->mist == 0);
    int spawned = 0;
    for (int i = 0; i < 1200; i++) {
        night_near(0.05f, (uint32_t)i, 1, me->body.x, me->body.y, me->body.z, 0);
        for (int k = 0; k < MAX_NIGHT; k++) spawned += night[k].alive;
    }
    EXPECT(spawned == 0 && me->grab_by < 0);
    /* On the ground by a mouth at night they come, but none goes in. */
    int mx = -1, my = 0, mz = 0;
    for (int x = 2; x < w - 2 && mx < 0; x++)
        for (int z = 2; z < w - 2 && mx < 0; z++) {
            int h = terrain_height(x, z);
            if (block_at(x, h, z) == GRASS && !under_earth(x + 0.5f, h + 1, z + 0.5f) && x % 7 == 0) mx = x, my = h + 1, mz = z;
        }
    int inside = 0;
    for (int i = 0; i < 2400 && mx >= 0; i++) {
        night_near(0.05f, (uint32_t)(5000 + i), 1, mx + 0.5f, (float)my, mz + 0.5f, 0);
        for (int k = 0; k < MAX_NIGHT; k++) inside += night[k].alive && under_earth(night[k].x, night[k].y + 0.5f, night[k].z);
        me->grab_by = -1;
    }
    EXPECT(inside == 0);
    memset(night, 0, sizeof(Creature) * MAX_NIGHT);
    flat_world(2);
    /* One walking straight at a cave's mouth (a roof of stone over the
     * ground, x 30 to 40) turns away there and never goes under it. */
    for (int x = 30; x <= 40; x++)
        for (int z = 20; z <= 44; z++) world_put(x, 6, z, STONE);
    int limit = night_limit;
    night_limit = 0; /* no new ones: only this one */
    creature_count = 0; /* and nothing else to go after */
    Creature* c = &night[0];
    *c = (Creature){.x = 26.5f, .y = 3, .z = 32.5f, .kind = KIND_NIGHT, .alive = 1, .yaw = 1.5708f, .target_yaw = 1.5708f, .speed = 1, .timer = 100};
    int under = 0, went = 0;
    for (int i = 0; i < 600; i++) {
        night_near(1 / 60.0f, (uint32_t)(9000 + i), 1, 5.5f, 3, 32.5f, 1);
        under += c->alive && under_earth(c->x, c->y + 0.5f, c->z);
        went |= c->x > 28.5f;
    }
    EXPECT(c->alive && went && under == 0); /* it came to the mouth, and stayed out */
    /* The pedra-lume is too faint to drive them off; a lamp does. */
    world_put(10, 3, 10, LUME);
    count_lamps();
    EXPECT(!lamp_near(11.5f, 3, 11.5f, 6));
    world_put(10, 3, 10, LAMP);
    count_lamps();
    EXPECT(lamp_near(11.5f, 3, 11.5f, 6));
    night_limit = limit;
    memset(night, 0, sizeof(Creature) * MAX_NIGHT);
    flat_world(2);
}

static void test_players(void) {
    current = "several players";
    static Game gm;
    static SharedIo io_a, io_b, io_c;
    const char* path = tmp_path("players.hpbw");
    flat_world(3);
    night_limit = 0;
    creature_count = 0;
    for (int i = 0; i < MAX_NIGHT; i++) night[i].alive = 0;
    memset(&io_a, 0, sizeof io_a);
    memset(&io_b, 0, sizeof io_b);
    memset(&io_c, 0, sizeof io_c);
    shared_world = 1;
    game_init(&gm);
    reset_survivors();
    reset_chests();
    reset_drops();
    reset_known_players();
    find_beacons();
    game_share(&gm);
    gm.survival = 1;
    gm.spawn_x = 32.5f; gm.spawn_y = 4; gm.spawn_z = 32.5f;
    put_haven(44, 32, 0); /* where the Light stands, near the start */
    EXPECT(seats_used() == 0);
    game_step_all(&gm, 1 / 60.0f); /* nobody yet: nothing happens, nothing breaks */
    EXPECT(gm.frames == 0);

    Seat* a = game_join(&gm, 11, "Ana", &io_a);
    Seat* b = game_join(&gm, 22, "Bia", &io_b);
    EXPECT(a && b && a != b && seats_used() == 2 && owner_id == 11);
    if (!a || !b) return;
    EXPECT(!game_join(&gm, 22, "Bia again", &io_c)); /* already in */
    EXPECT(!game_join(&gm, 0, "nobody", &io_c));     /* a player has an id */
    EXPECT(a->body.x == 32.5f && a->health == MAX_HEALTH && a->food == MAX_FOOD && strcmp(b->name, "Bia") == 0);
    a->body = (Player){10.5f, 4, 10.5f, 0, 0, 0, 0};
    b->body = (Player){50.5f, 4, 50.5f, 0, 0, 0, 0};

    /* What one is given, the other does not get; a full bag is full for one. */
    me = a;
    give(STONE, 5);
    me = b;
    give(PLANKS, 2);
    EXPECT(a->inventory[STONE] == 5 && a->inventory[PLANKS] == 0 && b->inventory[STONE] == 0 && b->inventory[PLANKS] == 2);

    /* Each breaks and builds with their own hands: Bia digs the floor under her crosshair. */
    world_put(50, 3, 50, DIRT);
    io_b.look_pitch = b->base_pitch + 0.25f - 1.4f; /* down */
    game_step_all(&gm, 1 / 60.0f);
    for (int i = 0; i < 12 && b->inventory[DIRT] == 0; i++) {
        io_b.breaks++;
        game_step_all(&gm, 1 / 60.0f);
    }
    EXPECT(block_at(50, 3, 50) == AIR && b->inventory[DIRT] == 1 && a->inventory[DIRT] == 0);
    EXPECT(io_b.all_counts[palette_index(DIRT)] == 1 && io_a.all_counts[palette_index(DIRT)] == 0);
    EXPECT(io_a.all_counts[palette_index(STONE)] == 5 && io_b.all_counts[palette_index(STONE)] == 0);
    world_put(50, 3, 50, STONE);

    /* Hunger is each one's own. */
    a->food = 2.0f;
    b->food = 9.0f;
    for (int i = 0; i < 30; i++) game_step_all(&gm, 1 / 60.0f);
    EXPECT(io_a.food_tenths <= 20 && io_b.food_tenths > 80 && io_b.food_tenths <= 90);

    /* The world stands still only when everybody has it paused. */
    float before = day_time;
    io_a.paused = 1;
    game_step_all(&gm, 1 / 60.0f);
    EXPECT(day_time > before);
    io_a.paused = 0;

    /* A night creature goes for the nearest player, and holds only that one. */
    day_time = 0.0f;
    time_lock = 0.0f;
    night_limit = 0;
    memset(&night[0], 0, sizeof night[0]);
    night[0] = (Creature){.x = 48.5f, .y = 4, .z = 50.5f, .kind = KIND_NIGHT, .alive = 1, .check = 100};
    b->body = (Player){50.5f, 4, 50.5f, 0, 0, 0, 0};
    for (int i = 0; i < 600 && b->grab_by < 0; i++) game_step_all(&gm, 1 / 60.0f);
    EXPECT(night[0].hunting && b->grab_by == 0 && a->grab_by < 0);
    EXPECT((io_b.story_flags & STORY_GRABBED) && !(io_a.story_flags & STORY_GRABBED) && io_b.hurts == 1 && io_a.hurts == 0);
    EXPECT(held_by(0) == b);
    /* Sheltered, the nearest is left alone and the other is hunted. */
    b->grab_by = -1;
    b->grab_grace = 100;
    b->sheltered = 1;
    EXPECT(night_target(49, 50) == a);
    b->sheltered = 0;
    EXPECT(night_target(49, 50) == b);

    /* Dragged off in a world with several players: to the other side, alone. */
    b->grab_grace = 0;
    b->grab_by = 0;
    b->grab_time = GRAB_SECONDS;
    b->grab_escape = 0;
    b->health = 3;
    int takes = io_b.takes;
    game_step_all(&gm, 1 / 60.0f);
    EXPECT(!away && io_b.takes == takes + 1 && b->grab_by < 0 && !night[0].alive); /* the rules are left acting for the first player, at home */
    EXPECT(b->dim != 0 && dims[b->dim].kind == DIM_OTHER && fabsf(b->home_x - 50.5f) < 8 && b->health == MAX_HEALTH);
    EXPECT(a->dim == 0 && a->body.x == 10.5f); /* the other stayed where they were */
    leave_other_side(b, 1, gm.spawn_x, gm.spawn_y, gm.spawn_z); /* and back in the Light, as one caught over there is */
    dims_tidy();
    EXPECT(haven_y >= 0 && b->dim == 0 && fabsf(b->body.x - haven_x - 0.5f) < 3 && fabsf(b->body.z - haven_z - 0.5f) < 3 &&
           dim_find(DIM_OTHER, 0) < 0);
    time_lock = -1;
    day_time = 0.4f;

    /* Fainting leaves one's own bag: the other walks over it and gets nothing. */
    a->body = (Player){20.5f, 4, 20.5f, 0, 0, 0, 0};
    a->health = 0;
    game_step_all(&gm, 1 / 60.0f);
    EXPECT(a->bag_here && a->bag[STONE] == 5 && a->inventory[STONE] == 0 && io_a.deaths == 1 && io_b.deaths == 0);
    b->body = (Player){20.5f, 4, 20.5f, 0, 0, 0, 0};
    b->inventory[STONE] = 0;
    for (int i = 0; i < 5; i++) game_step_all(&gm, 1 / 60.0f);
    EXPECT(a->bag_here && b->inventory[STONE] == 0 && !b->bag_here && io_b.bags == 0);
    a->body = (Player){20.5f, 4, 20.5f, 0, 0, 0, 0};
    for (int i = 0; i < 5; i++) game_step_all(&gm, 1 / 60.0f);
    EXPECT(!a->bag_here && a->inventory[STONE] == 5 && io_a.bags == 1);

    /* The save keeps everyone: those who left, and those playing. */
    b->body = (Player){40.5f, 4, 41.5f, 0, 0, 0, 0};
    b->inventory[PLANKS] = 7;
    b->food = 6.5f;
    game_leave(&gm, b);
    EXPECT(seats_used() == 1 && known_count == 1);
    a->inventory[GLASS] = 3;
    EXPECT(save_world(path));
    game_leave(&gm, a);
    for (int i = 0; i < MAX_PLAYERS; i++) seat_init(&seats[i]);
    reset_known_players();
    EXPECT(load_world(path));
    EXPECT(seats_used() == 0 && owner_id == 11 && known_count == 1 && strcmp(owner_kept.name, "Ana") == 0);
    b = game_join(&gm, 22, "Bia", &io_b);
    EXPECT(b && b->inventory[PLANKS] == 7 && b->food == 6.5f && b->body.x == 40.5f && b->body.z == 41.5f);
    Seat* c = game_join(&gm, 33, "Caco", &io_c);
    EXPECT(c && c->inventory[PLANKS] == 0 && c->food == MAX_FOOD && c->body.x == gm.spawn_x);
    a = game_join(&gm, 11, "Ana", &io_a);
    EXPECT(a && a->inventory[GLASS] == 3 && a->inventory[STONE] == 5 && a->body.x == 20.5f);
    /* Someone built where a player stood when they left: they come back above it. */
    if (c) game_leave(&gm, c);
    for (int y = 4; y < 7; y++) world_put((int)gm.spawn_x, y, (int)gm.spawn_z, STONE);
    c = game_join(&gm, 33, "Caco", &io_c);
    EXPECT(c && c->body.y >= 7 && !collides(c->body.x, c->body.y, c->body.z));
    EXPECT(save_world(path));

    /* The same world played alone again: its owner sits down, the others wait. */
    shared_world = 0;
    game_init(&gm);
    reset_known_players();
    EXPECT(load_world(path));
    EXPECT(seats_used() == 1 && seats[0].inventory[GLASS] == 3 && seats[0].id == 11 && known_count == 2);
    EXPECT(known_player(22) && known_player(22)->inventory[PLANKS] == 7 && known_player(33) && !known_player(11));
    EXPECT(save_world(path) && load_world(path) && known_count == 2 && seats[0].inventory[GLASS] == 3);
    seats[0].id = 0;
    owner_id = 0;
    reset_known_players();
    memset(seats[0].name, 0, sizeof seats[0].name);
}

/* ---- Playing together: what goes over the network ------------------------ */


/* net_encode_delta as it was, one byte at a time: the faster one must make
 * the same runs, so that clients of before read it. */
static size_t delta_bytewise(uint8_t* before, const uint8_t* now, size_t n, uint8_t* out) {
    size_t size = 0, i = 0;
    while (i < n) {
        size_t same = 0, diff = 0;
        while (i + same < n && same < 65535 && before[i + same] == now[i + same]) same++;
        i += same;
        while (i + diff < n && diff < 65535) {
            if (before[i + diff] != now[i + diff]) { diff++; continue; }
            size_t gap = 0;
            while (gap < 6 && i + diff + gap < n && before[i + diff + gap] == now[i + diff + gap]) gap++;
            if (gap >= 6 || i + diff + gap >= n || diff + gap > 65535) break;
            diff += gap;
        }
        uint16_t head[2] = {(uint16_t)same, (uint16_t)diff};
        memcpy(out + size, head, sizeof head);
        size += sizeof head;
        memcpy(out + size, now + i, diff);
        memcpy(before + i, now + i, diff);
        size += diff;
        i += diff;
    }
    return size;
}
static void test_net(void) {
    current = "network";
    static Game gm;
    static uint8_t packed[CHUNK_ENCODED_MAX];
    flat_world(3);
    world_put(20, 10, 20, GLASS);
    world_put(31, 47, 31, LAMP);
    count_lamps();
    /* A chunk goes and comes back the same, quietly or as a player's change. */
    size_t size = net_encode_chunk(1, 1, packed);
    EXPECT(size > 0 && size <= CHUNK_ENCODED_MAX);
    uint32_t sum = net_world_sum();
    world_put(20, 10, 20, AIR);
    world_put(17, 5, 17, DIRT);
    world_put(31, 47, 31, AIR);
    count_lamps();
    dim_marks_clear(this_dim, 1, 0);
    EXPECT(net_world_sum() != sum && slot_seen(this_dim, 1, 1)->lamps == 0);
    EXPECT(net_decode_chunk(1, 1, packed, size, 0));
    EXPECT(net_world_sum() == sum && slot_seen(this_dim, 1, 1)->dirty == 2 && slot_seen(this_dim, 1, 1)->lamps == 1);
    world_put(17, 5, 17, DIRT);
    EXPECT(net_decode_chunk(1, 1, packed, size, 1) && net_world_sum() == sum);
    /* What is not a whole chunk changes nothing. */
    world_put(17, 5, 17, DIRT);
    uint32_t dirty = net_world_sum();
    EXPECT(!net_decode_chunk(1, 1, packed, size - 2, 0));  /* short */
    EXPECT(!net_decode_chunk(1, 1, packed, size - 1, 0));  /* half a pair */
    EXPECT(!net_decode_chunk(9, 1, packed, size, 0));      /* no such chunk */
    EXPECT(!net_decode_chunk(-1, 1, packed, size, 0));
    const size_t runs = 3;                                  /* after the 0, how many sections (3) and their mask */
    EXPECT(packed[0] == 0 && packed[1] == WY / SECTION && runs == (size_t)(2 + (WY / SECTION + 7) / 8));
    uint8_t keep = packed[runs + 1];
    packed[runs + 1] = ITEM_BASE;                           /* an item is not a block */
    EXPECT(!net_decode_chunk(1, 1, packed, size, 0));
    packed[runs + 1] = keep;
    keep = packed[runs];
    packed[runs] = 0;                                       /* an empty run */
    EXPECT(!net_decode_chunk(1, 1, packed, size, 0));
    packed[runs] = (uint8_t)(keep + 1);                     /* one cell too many */
    EXPECT(keep == 255 || !net_decode_chunk(1, 1, packed, size, 0));
    packed[runs] = keep;
    keep = packed[1];
    packed[1] = (uint8_t)(WY / SECTION + 1);                /* not as high as the place */
    EXPECT(!net_decode_chunk(1, 1, packed, size, 0));
    packed[1] = 0;                                          /* no sections at all */
    EXPECT(!net_decode_chunk(1, 1, packed, size, 0));
    packed[1] = SECTIONS_MOST + 1;                          /* more than any place has */
    EXPECT(!net_decode_chunk(1, 1, packed, size, 0));
    packed[1] = keep;
    keep = packed[2];
    packed[2] = (uint8_t)(keep | 1u << (WY / SECTION));     /* a section past the place's height */
    EXPECT(!net_decode_chunk(1, 1, packed, size, 0));
    packed[2] = (uint8_t)(keep ^ 1);                        /* a section more, or less, than the runs cover */
    EXPECT(!net_decode_chunk(1, 1, packed, size, 0));
    packed[2] = keep;
    EXPECT(net_world_sum() == dirty);
    world_put(17, 5, 17, STONE);

    /* The state: only what changed is sent, and it arrives whole, in the
     * same runs as one byte at a time would make them (delta_bytewise). */
    enum { N = 200000 };
    static uint8_t before[N], now[N], there[N], delta[N + N / 16384 + 16];
    for (int i = 0; i < N; i++) before[i] = now[i] = there[i] = (uint8_t)hash3(i, 5, 9);
    size = net_encode_delta(before, now, N, delta);
    EXPECT(size <= 16 && net_decode_delta(there, N, delta, size) && memcmp(there, now, N) == 0); /* nothing changed */
    for (int round = 0; round < 20; round++) {
        int changes = round == 0 ? N : 1 + (int)(hash3(round, 1, 2) % 3000);
        for (int k = 0; k < changes; k++) {
            int at = round == 0 ? k : (int)(hash3(round, k, 3) % N);
            now[at] = (uint8_t)(now[at] + 1 + hash3(round, k, 4) % 200);
        }
        if (round == 7) now[N - 1] ^= 1; /* the very last byte */
        if (round == 8) now[0] ^= 1;     /* and the first */
        static uint8_t before_copy[N], slow[N + N / 16384 + 16], known_before[N], known[N + N / 16384 + 16];
        memcpy(before_copy, before, N);
        size_t slow_size = delta_bytewise(before_copy, now, N, slow);
        /* Told which blocks are the same, it makes the same runs without
         * reading them: here every unchanged block but every third, which
         * it reads as before (a block it may read is not said to differ). */
        static uint8_t maybe[(N + NET_BLOCK - 1) / NET_BLOCK];
        for (size_t b = 0; b < net_blocks(N); b++) {
            size_t at = b * NET_BLOCK, len = N - at < NET_BLOCK ? N - at : NET_BLOCK;
            maybe[b] = memcmp(before + at, now + at, len) != 0 || b % 3 == 0;
        }
        memcpy(known_before, before, N);
        size_t known_size = net_encode_delta_known(known_before, now, N, known, round == 3 ? NULL : maybe);
        size = net_encode_delta(before, now, N, delta);
        EXPECT(size <= sizeof delta && memcmp(before, now, N) == 0);
        EXPECT(size == slow_size && !memcmp(delta, slow, size));
        EXPECT(known_size == size && !memcmp(known, delta, size) && !memcmp(known_before, now, N));
        EXPECT(round == 0 || size < (size_t)changes * 6 + 64);
        EXPECT(net_decode_delta(there, N, delta, size) && memcmp(there, now, N) == 0);
    }
    /* Runs longer than a run counts (65535), known the same: one byte
     * changed at the very end, then nothing at all. */
    {
        static uint8_t maybe[(N + NET_BLOCK - 1) / NET_BLOCK], known_before[N], known[N + N / 16384 + 16];
        for (int pass = 0; pass < 2; pass++) {
            memset(maybe, 0, sizeof maybe);
            if (!pass) now[N - 1] ^= 1, maybe[net_blocks(N) - 1] = 1;
            memcpy(known_before, before, N);
            size_t known_size = net_encode_delta_known(known_before, now, N, known, maybe);
            size = net_encode_delta(before, now, N, delta);
            EXPECT(known_size == size && !memcmp(known, delta, size) && !memcmp(known_before, now, N));
            EXPECT(net_decode_delta(there, N, delta, size) && memcmp(there, now, N) == 0);
        }
    }
    /* A delta that does not fit the state is refused, never written past it. */
    now[10] ^= 1;
    size = net_encode_delta(before, now, N, delta);
    EXPECT(!net_decode_delta(there, N - 1, delta, size));
    EXPECT(!net_decode_delta(there, N, delta, size - 1));
    EXPECT(!net_decode_delta(there, N, delta, 3));
    uint16_t far[2] = {65535, 65535};
    EXPECT(!net_decode_delta(there, 100, (const uint8_t*)far, sizeof far));

    /* A host takes from a client only what the app writes, and no numbers that are not numbers. */
    static SharedIo io, from, back;
    memset(&io, 0, sizeof io);
    memset(&from, 0x7f, sizeof from);
    from.move_x = NAN;
    from.move_y = 0.5f;
    from.look_yaw = INFINITY;
    from.look_pitch = 0.25f;
    from.look_rate_yaw = 1e9f;
    from.breaks = 7;
    from.selected = 3;
    from.paused = 1;
    from.deals = 2;
    from.auto_jump = 1;
    from.quit = 1;
    io.health_tenths = 80;
    io.food_tenths = 55;
    net_take_input(&io, &from);
    EXPECT(io.move_x == 0 && io.move_y == 0.5f && io.look_yaw == 0 && io.look_pitch == 0.25f && io.look_rate_yaw == 0);
    EXPECT(io.breaks == 7 && io.selected == 3 && io.paused == 1 && io.deals == 2 && io.auto_jump == 1 && io.quit == 0);
    EXPECT(io.health_tenths == 80 && io.food_tenths == 55 && io.deaths == 0 && io.all_counts[0] == 0 && io.tips_seen == 0);
    EXPECT(io.magic == 0 && io.ready == 0 && io.voice_plays == 0);
    /* The saw's ask: how many times, and a shape the saw makes (any other is a half block). */
    EXPECT(io.cut_asks == 0x7f7f7f7f && io.cut_shape == SHAPE_HALF);
    from.cut_asks = 5;
    from.cut_shape = SHAPE_STAIR;
    net_take_input(&io, &from);
    EXPECT(io.cut_asks == 5 && io.cut_shape == SHAPE_STAIR);
    for (int bad = -2; bad < 9; bad++) {
        from.cut_shape = bad;
        net_take_input(&io, &from);
        EXPECT(io.cut_shape == (bad >= SHAPE_HALF && bad < SHAPES_KNOWN ? bad : SHAPE_HALF));
    }
    /* And a client takes from the host only what the rules write. */
    memset(&back, 0, sizeof back);
    back.breaks = 3;
    back.fps = 60;
    back.voice_plays = 4;
    back.magic = IO_MAGIC;
    memset(&from, 0x11, sizeof from);
    from.health_tenths = 42;
    from.day = 9;
    from.bag_distance = 12;
    back.cut_asks = 2;
    back.cut_shape = SHAPE_RAMP;
    net_take_output(&back, (const uint8_t*)&from);
    EXPECT(back.breaks == 3 && back.fps == 60 && back.voice_plays == 4 && back.magic == IO_MAGIC && back.finished == 0);
    EXPECT(back.cut_asks == 2 && back.cut_shape == SHAPE_RAMP && back.memory_mb == 0); /* the player's own, and each end's own */
    EXPECT(back.health_tenths == 42 && back.day == 9 && back.bag_distance == 12 && back.tips_seen == 0x11111111);
    /* Every byte of SharedIo belongs to exactly one side. */
    int both = 0;
    for (size_t at = 0; at < IO_SIZE; at++)
        both += io_in(io_app, sizeof io_app / sizeof io_app[0], at) && io_in(io_local, sizeof io_local / sizeof io_local[0], at);
    EXPECT(both == 0);

    /* A sound from a place reaches the players near it, each from their own side, not those far away. */
    seats[0].used = seats[1].used = seats[2].used = 1;
    seats[0].body = (Player){10.5f, 4, 10.5f, 0, 0, 0, 1};
    seats[1].body = (Player){14.5f, 4, 10.5f, 0, 0, 0, 1};
    seats[2].body = (Player){60.5f, 4, 60.5f, 0, 0, 0, 1};
    memset(&host, 0, sizeof host);
    host.open = 1;
    for (int i = 0; i < 3; i++) {
        host.clients[i].seat = &seats[i];
        host.clients[i].conn.open = 1;
        host.clients[i].events.len = 0;
    }
    me = &seats[0];
    sounds_played = 0;
    sounds_tap = host_sound_at;
    play_at(SND_PLACE, &me->body, 12.5f, 4, 10.5f, 1.0f);
    sounds_tap = NULL;
    EXPECT(me == &seats[0] && sounds_played == 2); /* the one who did it, and the one beside them */
    EXPECT(host.clients[2].events.len == 0);
    for (int i = 0; i < 3; i++) free(host.clients[i].events.data);
    memset(&host, 0, sizeof host);
    seat_init(&seats[1]);
    seat_init(&seats[2]);

    /* The state has every player (what is shown of them) and the receiving
     * one's seat whole, and both ends of the same build agree on its shape. */
    net_pieces_init(&gm);
    uint32_t layout = net_layout();
    EXPECT(net_piece_count < NET_PIECES && net_state_size > MAX_PLAYERS * sizeof(SeatShown) + sizeof(Seat) - 16 + IO_SIZE);
    net_pieces_init(&gm);
    EXPECT(net_layout() == layout);
    /* Gathered and applied elsewhere, the game's memory is the same. */
    uint8_t* state = malloc(net_state_size);
    EXPECT(state != NULL);
    if (state) {
        seats[3].inventory[PLANKS] = 12;
        seats[3].used = 1;
        seats[1].used = 1;
        seats[1].body.x = 7.25f;
        seats[1].inventory[PLANKS] = 5; /* Bia's own: not sent to another */
        day_time = 0.625f;
        creature_count = 2;
        creatures[1].x = 9.5f;
        gm.day_seconds = 600;
        for (int k = 0; k < BEACONS; k++) { /* as in a world this small */
            beacon_x[k] = beacon_z[k] = fire_x[k] = fire_z[k] = 8 + k;
            beacon_y[k] = 12;
            fire_y[k] = -1;
        }
        net_people_make();
        net_you_are(&seats[3]);
        net_gather(state, &io);
        seats[3].inventory[PLANKS] = 0;
        seats[3].used = 0;
        seats[1].used = 0;
        seats[1].body.x = 0;
        seats[1].inventory[PLANKS] = 0;
        day_time = 0.1f;
        creatures[1].x = 0;
        client.state = state;
        client.seat = 3;
        client_apply(&gm, &back);
        EXPECT(seats[3].inventory[PLANKS] == 12 && seats[3].used == 1 && day_time == 0.625f && creatures[1].x == 9.5f);
        EXPECT(seats[1].used == 1 && seats[1].body.x == 7.25f && seats[1].inventory[PLANKS] == 0);
        /* What an honest host sends is left exactly as it came. */
        uint8_t* again = malloc(net_state_size);
        net_people_make();
        net_you_are(&seats[3]);
        net_gather(again, &io);
        EXPECT(memcmp(again, state, net_state_size - IO_SIZE) == 0);
        free(again);
        EXPECT(me == &seats[3] && me->io == &back && seats[0].io == NULL && back.health_tenths == 80);
        client.state = NULL;
        free(state);
    }
    seat_init(&seats[3]);
    seat_init(&seats[1]);
    seats[0].io = seats[3].io = NULL;
    creature_count = 0;
    day_time = 0.3f;
}

/* ---- Survivors -------------------------------------------------------- */

static int survivors_of(int k, int* cast_first) {
    int n = 0;
    *cast_first = -1;
    for (int i = 0; i < survivor_count; i++)
        if (survivors[i].beacon == k) {
            if (n == 0) *cast_first = survivors[i].who;
            n++;
        }
    return n;
}

/* ---- The survivors' ear (voice.c) --------------------------------------- */

/* A made voice, always the same: pulses at [pitch] Hz through three
 * resonances (the formants of a vowel), gliding from vowel to vowel; a
 * word is a list of vowels, each [ms] long, with quiet around it. */
typedef struct { float f1, f2, f3; } Vowel;
static const Vowel VOWEL_A = {700, 1220, 2600}, VOWEL_I = {270, 2290, 3010}, VOWEL_U = {300, 870, 2240},
                   VOWEL_E = {530, 1840, 2480}, VOWEL_O = {570, 840, 2410};
static int made_glide(int16_t* out, int most, const Vowel* vowels, int count, float pitch, float pitch_to, int ms, float loud,
                      uint32_t seed) {
    static float voiced[VOICE_HEARD_MOST];
    int n = 0, quiet = VOICE_RATE / 5, each = VOICE_RATE * ms / 1000;
    double y[3][2] = {{0}}, phase = 0, peak = 0;
    for (int i = 0; i < quiet && n < most; i++) { /* a little noise before */
        seed = seed * 1664525u + 1013904223u;
        out[n++] = (int16_t)((int)(seed >> 24) - 128) / 8;
    }
    for (int v = 0; v < count; v++)
        for (int i = 0; i < each && n < most; i++) {
            float t = (float)i / each; /* glide into the next vowel over the last third */
            const Vowel* a = &vowels[v];
            const Vowel* b = &vowels[v + 1 < count ? v + 1 : v];
            float g = t > 0.66f ? (t - 0.66f) / 0.34f : 0;
            float f[3] = {a->f1 + (b->f1 - a->f1) * g, a->f2 + (b->f2 - a->f2) * g, a->f3 + (b->f3 - a->f3) * g};
            phase += (pitch + (pitch_to - pitch) * (float)(v * each + i) / (float)(count * each)) / VOICE_RATE; /* gliding to pitch_to */
            double s = 0;
            if (phase >= 1) phase -= 1, s = 1; /* a pulse */
            for (int k = 0; k < 3; k++) { /* each resonance in turn */
                double bw = 80 + 20 * k, r = exp(-M_PI * bw / VOICE_RATE), th = 2 * M_PI * f[k] / VOICE_RATE;
                double o = s + 2 * r * cos(th) * y[k][0] - r * r * y[k][1];
                y[k][1] = y[k][0];
                y[k][0] = o;
                s = o;
            }
            double edge = i < 200 && v == 0 ? i / 200.0 : (v == count - 1 && i > each - 200 ? (each - i) / 200.0 : 1);
            voiced[n - quiet] = (float)(s * edge);
            peak = fabs(voiced[n - quiet]) > peak ? fabs(voiced[n - quiet]) : peak;
            n++;
        }
    for (int i = quiet; i < n; i++) { /* as loud as asked: [loud] 1 peaks at 20000 */
        double sample = voiced[i - quiet] / (peak > 0 ? peak : 1) * 20000 * loud;
        out[i] = (int16_t)(sample > 32767 ? 32767 : sample < -32767 ? -32767 : sample);
    }
    for (int i = 0; i < quiet && n < most; i++) {
        seed = seed * 1664525u + 1013904223u;
        out[n++] = (int16_t)((int)(seed >> 24) - 128) / 8;
    }
    return n;
}

/* The same at one pitch throughout. */
static int made_voice(int16_t* out, int most, const Vowel* vowels, int count, float pitch, int ms, float loud, uint32_t seed) {
    return made_glide(out, most, vowels, count, pitch, pitch, ms, loud, seed);
}

/* The tune of a say, for the other players (voice.c, voice_tones): what
 * the speaker's device makes of the words and the ear's frames, and the
 * limits a device lets in. */
static void test_voice_tune(void) {
    static int16_t pcm[VOICE_HEARD_MOST];
    const Vowel ua[2] = {VOWEL_U, VOWEL_A};
    /* "oi" level at 140 Hz, then "tudo" (the same vowels, so as loud but
     * for the loudness asked) half as loud and rising to 220 Hz, as a
     * question ends: each word 0.5 s with 0.2 s of quiet around it. */
    int n = made_voice(pcm, VOICE_HEARD_MOST, ua, 2, 140, 250, 1, 11);
    n += made_glide(pcm + n, VOICE_HEARD_MOST - n, ua, 2, 140, 220, 250, 0.5f, 12);
    const int times[4] = {200, 700, 1100, 1600};
    voice_ear_start(pcm, n, VOICE_RATE, 77, 1); /* played together: only the tune */
    voice_spoken_put(77, "  oi\t tudo ", times, 2);
    EXPECT(!strcmp(voice_spoken.text, "oi tudo") && voice_spoken.timed && voice_spoken.from[1] == 108);
    int steps = 0;
    while (!voice_out.has && steps < 50) {
        voice_ear_work(VOICE_EAR_WINDOWS);
        voice_said_step('m');
        steps++;
    }
    EXPECT(voice_out.has && steps == (voice_ear.frames + VOICE_EAR_WINDOWS - 1) / VOICE_EAR_WINDOWS);
    EXPECT(!voice_ear.has && voice_ear.frame[voice_ear.frames / 4].cep[0] == 0); /* no shape: the survivors learn nothing of it */
    VoiceSaid said;
    EXPECT(voice_said_take(&said) && !voice_said_take(&said) && said.words == 2 && !strcmp(said.text, "oi tudo"));
    EXPECT(said.voice == 'm' && said.level == 0 && voice_out.says == 1); /* the first say is the player's usual */
    const VoiceTone *a = &said.tone[0], *b = &said.tone[1];
    printf("voice: tune of \"oi tudo\": pitch %d %d, rise %d %d, loud %d %d, length %d %d, gap %d\n", a->pitch, b->pitch, a->rise, b->rise,
           a->loud, b->loud, a->length, b->length, a->gap);
    EXPECT(a->pitch != VOICE_TONE_UNVOICED && b->pitch > a->pitch + 8); /* the second higher */
    EXPECT(b->rise > 8 && a->rise >= -2 && a->rise <= 2);                /* it rises, more than two semitones; the first is level */
    EXPECT(b->loud <= a->loud - 4);                                      /* half as loud: some 6 dB down */
    EXPECT(a->length == 50 && b->length == 50 && a->gap == 40 && b->gap == 0);
    EXPECT(voice_said_fits(&said));
    /* What a device lets in: the limits, nothing past the words, no more words than the text. */
    VoiceSaid bad = said;
    bad.tone[0].pitch = VOICE_TONE_UNVOICED;
    EXPECT(voice_said_fits(&bad));
    bad.tone[0].pitch = VOICE_TONE_PITCH + 1;
    EXPECT(!voice_said_fits(&bad));
    bad = said, bad.tone[1].loud = -VOICE_TONE_LOUD - 1;
    EXPECT(!voice_said_fits(&bad));
    bad = said, bad.tone[0].length = 0;
    EXPECT(!voice_said_fits(&bad));
    bad = said, bad.tone[0].gap = VOICE_TONE_GAP + 1;
    EXPECT(!voice_said_fits(&bad));
    bad = said, bad.tone[2].length = 1; /* past the words */
    EXPECT(!voice_said_fits(&bad));
    bad = said, bad.words = 3; /* "oi tudo" has two */
    EXPECT(!voice_said_fits(&bad));
    bad = said, bad.words = VOICE_TONE_WORDS + 1;
    EXPECT(!voice_said_fits(&bad));
    bad = said, bad.spare = 1;
    EXPECT(!voice_said_fits(&bad));
    bad = said, bad.voice = 'x';
    EXPECT(!voice_said_fits(&bad));
    bad = said, bad.level = VOICE_TONE_LOUD + 1;
    EXPECT(!voice_said_fits(&bad));
    bad = said, bad.level = -VOICE_TONE_LOUD;
    EXPECT(voice_said_fits(&bad));
    bad = said, memset(bad.text, 'a', sizeof bad.text); /* no ending */
    EXPECT(!voice_said_fits(&bad));
    /* Mended, a tune that does not fit is dropped and the words stay; one that fits is left as it came. */
    bad = said, bad.tone[1].rise = 100;
    bad.level = 3;
    EXPECT(!voice_said_mend(&bad) && bad.words == 0 && bad.level == 0 && bad.voice == 'm' && !strcmp(bad.text, "oi tudo") &&
           voice_said_fits(&bad));
    bad = said;
    EXPECT(voice_said_mend(&bad) && !memcmp(&bad, &said, sizeof said));
    /* Without the recognizer's times (the phone's own): a word for each piece of sound, when there are as many... */
    voice_ear_put(pcm, n, VOICE_RATE, 78);
    voice_spoken_put(78, "oi tudo", NULL, 0);
    voice_said_step('m');
    EXPECT(voice_said_take(&said) && said.words == 2 && voice_said_fits(&said) && said.tone[1].rise > 8);
    EXPECT(voice_spoken.from[1] == voice_ear.piece[1].from && voice_spoken.to[1] == voice_ear.piece[1].to);
    EXPECT(said.level == 0); /* as loud as the first */
    /* Said louder (the same words twice as loud): its level is some 6 dB over the usual. */
    static int16_t loud[VOICE_HEARD_MOST];
    for (int i = 0; i < n; i++) loud[i] = (int16_t)(pcm[i] * 2 > 32767 ? 32767 : pcm[i] * 2 < -32767 ? -32767 : pcm[i] * 2);
    voice_ear_put(loud, n, VOICE_RATE, 80);
    voice_spoken_put(80, "oi tudo", times, 2);
    voice_said_step('f');
    EXPECT(voice_said_take(&said) && said.level >= 5 && said.level <= 7 && said.voice == 'f' && voice_said_fits(&said));
    /* ...else laid over the sound by their letters. */
    voice_ear_put(pcm, n, VOICE_RATE, 79);
    voice_spoken_put(79, "oi tu do", NULL, 0);
    voice_said_step('m');
    EXPECT(voice_said_take(&said) && said.words == 3 && voice_said_fits(&said));
    EXPECT(voice_spoken.from[0] == voice_ear.piece[0].from && voice_spoken.to[2] == voice_ear.piece[1].to);
    EXPECT(voice_spoken.to[0] == voice_spoken.from[1] && said.tone[0].gap == 0);
    /* Words with no recording of them cross as text only, a few frames later. */
    voice_spoken_put(200, "obrigado", NULL, 0);
    for (int k = 0; k < VOICE_SPOKEN_WAIT; k++) voice_said_step('m');
    EXPECT(!voice_out.has);
    voice_said_step('m');
    EXPECT(voice_said_take(&said) && said.words == 0 && !strcmp(said.text, "obrigado") && voice_said_fits(&said));
    EXPECT(voice_text_words("a  b c", 7) == 3 && voice_text_words("", 1) == 0);
    /* Another player's say heard here: whole up close, softer farther, not past hearing; checked as it comes. */
    voice_ear_put(pcm, n, VOICE_RATE, 81);
    voice_spoken_put(81, "oi tudo", times, 2);
    voice_said_step('m');
    VoiceSaid sent;
    EXPECT(voice_said_take(&sent));
    uint8_t got[VOICE_PLAYER_BYTES];
    EXPECT(!voice_player_take(got));
    VoiceSaid in = sent;
    EXPECT(voice_player_heard(&in, 3) && voice_player_take(got) && got[0] == 100 && !memcmp(got + 1, &sent, sizeof sent));
    in = sent;
    EXPECT(voice_player_heard(&in, VOICE_PLAYERS_FAR) && voice_player_take(got) && got[0] == 16);
    in = sent;
    EXPECT(!voice_player_heard(&in, VOICE_PLAYERS_FAR + 1) && !voice_player_heard(&in, -1) && !voice_player_take(got));
    in = sent, in.tone[0].gap = 255; /* a tune that does not fit: heard as words */
    EXPECT(voice_player_heard(&in, 0) && voice_player_take(got));
    memcpy(&in, got + 1, sizeof in);
    EXPECT(in.words == 0 && !strcmp(in.text, "oi tudo") && in.voice == 'm');
    for (int k = 0; k < VOICE_PLAYERS_WAITING + 2; k++) { /* too many waiting: the oldest go */
        in = sent;
        in.text[0] = (char)('a' + k);
        voice_player_heard(&in, 0);
    }
    int waiting = 0;
    char first = 0;
    while (voice_player_take(got)) first = waiting++ ? first : (char)got[1 + offsetof(VoiceSaid, text)];
    EXPECT(waiting == VOICE_PLAYERS_WAITING && first == 'c');
    memset(&voice_ear, 0, sizeof voice_ear);
    memset(&voice_spoken, 0, sizeof voice_spoken);
    memset(&voice_out, 0, sizeof voice_out);
    memset(&voice_in, 0, sizeof voice_in);
}

/* Survivor [who] of the world test_survivors makes, at (sx, sz), hears
 * the player through the ear. */
static void test_voice_ear(int who, float sx, float sz) {
    static int16_t pcm[VOICE_HEARD_MOST];
    static VoiceFrame frames[VOICE_FRAMES_MOST];
    static VoicePiece pieces[VOICE_PIECES_MOST];
    static VoiceWord w1, w2, w3, w4;
    const Vowel ai[2] = {VOWEL_A, VOWEL_I}, ua[2] = {VOWEL_U, VOWEL_A}, eo[2] = {VOWEL_E, VOWEL_O};
    /* The analysis: frames every 10 ms, loud where the voice is and voiced at its pitch. */
    int n = made_voice(pcm, VOICE_HEARD_MOST, ai, 2, 140, 250, 1, 1);
    int f = voice_describe(pcm, n, VOICE_RATE, frames);
    EXPECT(f == (n - VOICE_WINDOW) / VOICE_HOP + 1);
    EXPECT(frames[f / 2].db > -30 && frames[2].db < -45);
    EXPECT(frames[f / 2].pitch > 125 && frames[f / 2].pitch < 155 && frames[2].pitch == 0);
    /* The same voice read twice is described the same (nothing depends on the clock). */
    static VoiceFrame again[VOICE_FRAMES_MOST];
    EXPECT(voice_describe(pcm, n, VOICE_RATE, again) == f && !memcmp(again, frames, sizeof *frames * (size_t)f));
    EXPECT(voice_pieces(frames, f, pieces) == 1 && voice_word(frames, pieces, 1, &w1) && w1.frames >= 20 && w1.frames <= 26);
    /* Two words with a pause between them are two pieces; a click is none. */
    int m = made_voice(pcm, VOICE_HEARD_MOST, ua, 2, 140, 200, 1, 2);
    m += made_voice(pcm + m, VOICE_HEARD_MOST - m, eo, 2, 140, 200, 1, 3);
    EXPECT(voice_pieces(frames, voice_describe(pcm, m, VOICE_RATE, frames), pieces) == 2);
    memset(pcm, 0, sizeof pcm);
    pcm[4000] = 30000;
    EXPECT(voice_pieces(frames, voice_describe(pcm, 16000, VOICE_RATE, frames), pieces) == 0);
    /* Another rate is heard as 16 kHz: half the samples, the same frames. */
    n = made_voice(pcm, VOICE_HEARD_MOST, ai, 2, 140, 250, 1, 1);
    static int16_t half[VOICE_HEARD_MOST / 2];
    for (int i = 0; i < n / 2; i++) half[i] = pcm[2 * i];
    int fh = voice_describe(half, n / 2, VOICE_RATE / 2, again);
    EXPECT(fh >= f - 2 && fh <= f && voice_pieces(again, fh, pieces) == 1);

    /* Words apart: the same word said by a higher voice, slower and softer,
     * is near; another word is far. */
    n = made_voice(pcm, VOICE_HEARD_MOST, ai, 2, 210, 340, 0.4f, 4);
    f = voice_describe(pcm, n, VOICE_RATE, frames);
    EXPECT(voice_pieces(frames, f, pieces) == 1 && voice_word(frames, pieces, 1, &w2));
    n = made_voice(pcm, VOICE_HEARD_MOST, ua, 2, 140, 250, 1, 5);
    f = voice_describe(pcm, n, VOICE_RATE, frames);
    EXPECT(voice_pieces(frames, f, pieces) == 1 && voice_word(frames, pieces, 1, &w3));
    reset_voice();
    int owner = voice_owner(&survivors[who]);
    int a = voice_learn(owner, MEANS_THING, WOOD, &w1);
    EXPECT(a >= 0 && moulds[a].heard == 1 && moulds[a].frames == w1.frames && moulds[a].pitch >= 62 && moulds[a].pitch <= 78);
    float near = voice_apart(&w2, &moulds[a]), far = voice_apart(&w3, &moulds[a]);
    printf("voice: the same word %.3f apart, another %.3f\n", near, far);
    EXPECT(near < VOICE_KNOWN && far > VOICE_KNOWN);
    /* The band around the diagonal (VOICE_BAND): the same word as near as without it; another, never nearer. */
    EXPECT(fabsf(voice_apart_within(&w2, &moulds[a], 100) - near) < 0.005f && voice_apart_within(&w3, &moulds[a], 100) <= far);
    EXPECT(voice_learn(owner, MEANS_THING, WOOD, &w2) == a && moulds[a].heard == 2); /* heard again */

    /* Through the say: a word said with a thing in the hand is learned... */
    reset_voice();
    static SharedIo vio;
    SharedIo* was = me->io;
    me->io = &vio;
    vio.voice_to = (uint16_t)who;
    vio.selected = palette_index(PLANKS);
    me->inventory[PLANKS] = 3;
    n = made_voice(pcm, VOICE_HEARD_MOST, ai, 2, 140, 250, 1, 1);
    EXPECT(voice_ear_put(pcm, n, VOICE_RATE, (uint8_t)(me->seen_voice + 1)) == 1);
    vio.voice_intent = VOICE_HUH; /* the phone did not understand it */
    vio.voice_says = (uint8_t)(me->seen_voice + 1);
    step_voice(&vio, 0);
    EXPECT(me->heard.kind == TALK_LEARN && me->heard.word == palette_index(PLANKS) + 1 && !voice_ear.has);
    /* ...and later known by ear, empty-handed, said by another voice: described
     * a little each frame, as the game does, the say waiting for it. */
    vio.selected = -1;
    n = made_voice(pcm, VOICE_HEARD_MOST, ai, 2, 200, 330, 0.5f, 6);
    voice_ear_start(pcm, n, VOICE_RATE, (uint8_t)(me->seen_voice + 1), 0);
    vio.voice_says = (uint8_t)(me->seen_voice + 1);
    int heard_before = me->heard_count, seen_before = me->seen_voice, frames_worked = 0;
    while (voice_ear.busy) {
        step_voice(&vio, 0);
        EXPECT(me->heard_count == heard_before && me->seen_voice == seen_before); /* not answered yet */
        voice_ear_work(VOICE_EAR_WINDOWS);
        frames_worked++;
    }
    static VoiceFrame at_once[VOICE_FRAMES_MOST];
    int all_frames = voice_describe(pcm, n, VOICE_RATE, at_once);
    EXPECT(frames_worked == (all_frames + VOICE_EAR_WINDOWS - 1) / VOICE_EAR_WINDOWS && frames_worked > 1);
    EXPECT(voice_ear.frames == all_frames && !memcmp(at_once, voice_ear.frame, sizeof *at_once * (size_t)all_frames));
    step_voice(&vio, 0);
    EXPECT(me->heard.kind == TALK_KNOWN && me->heard.word == palette_index(PLANKS) + 1);
    /* The app's recognizer is told the words they know (palette index + 1), each once. */
    uint8_t told[MAX_PALETTE];
    EXPECT(voice_known_view(who, told, MAX_PALETTE) == 1 && told[0] == palette_index(PLANKS) + 1);
    EXPECT(voice_known_view(survivor_count, told, MAX_PALETTE) == 0);
    /* Another word, empty-handed, is not understood. */
    n = made_voice(pcm, VOICE_HEARD_MOST, ua, 2, 140, 250, 1, 7);
    voice_ear_put(pcm, n, VOICE_RATE, (uint8_t)(me->seen_voice + 1));
    vio.voice_says = (uint8_t)(me->seen_voice + 1);
    step_voice(&vio, 0);
    EXPECT(me->heard.kind == TALK_HUH);
    /* An intention the phone understood teaches how it sounds: said again,
     * and not understood by the phone, they understand it by ear. */
    n = made_voice(pcm, VOICE_HEARD_MOST, eo, 2, 140, 250, 1, 8);
    voice_ear_put(pcm, n, VOICE_RATE, (uint8_t)(me->seen_voice + 1));
    vio.voice_intent = VOICE_NAME;
    vio.voice_says = (uint8_t)(me->seen_voice + 1);
    step_voice(&vio, 0);
    EXPECT(me->heard.kind == TALK_NAME);
    n = made_voice(pcm, VOICE_HEARD_MOST, eo, 2, 180, 300, 0.7f, 9);
    voice_ear_put(pcm, n, VOICE_RATE, (uint8_t)(me->seen_voice + 1));
    vio.voice_intent = VOICE_HUH;
    vio.voice_says = (uint8_t)(me->seen_voice + 1);
    step_voice(&vio, 0);
    EXPECT(me->heard.kind == TALK_NAME);
    /* What the ear heard for another say is not taken for this one. */
    voice_ear_put(pcm, n, VOICE_RATE, (uint8_t)(me->seen_voice + 7));
    vio.voice_intent = VOICE_THANKS;
    vio.voice_says = (uint8_t)(me->seen_voice + 1);
    step_voice(&vio, 0);
    EXPECT(me->heard.kind == TALK_WELCOME);
    int known = 0;
    for (int i = 0; i < VOICE_MOULDS_MOST; i++) known += moulds[i].owner == owner + 1;
    /* The planks, the name, and the "ua" nobody understood before the name was: said again and understood, it means the name too. */
    EXPECT(known == 3);
    int mine = 0;
    for (int i = 0; i < VOICE_MOULDS_MOST; i++) mine += moulds[i].owner == VOICE_PLAYER + 1 && moulds[i].meaning == VOICE_NAME;
    EXPECT(mine == 2); /* the player's own sayings of it, both times */
    /* A survivor keeps at most so many words: the one heard least gives way. */
    for (int k = 0; k < VOICE_WORDS_EACH + 4; k++) {
        static VoiceWord made;
        made = w3;
        for (int fr = 0; fr < made.frames; fr++) made.cep[fr][k % VOICE_CEPS] += 1.5f + 0.4f * (k / VOICE_CEPS);
        voice_learn(owner, MEANS_THING, STONE + k, &made);
    }
    known = 0;
    for (int i = 0; i < VOICE_MOULDS_MOST; i++) known += moulds[i].owner == owner + 1;
    EXPECT(known == VOICE_WORDS_EACH);
    (void)w4;

    /* The player's own saying is heard before the phone's guess: "eo", which
     * the phone takes for thanks, is the name as this player says it. */
    reset_voice();
    n = made_voice(pcm, VOICE_HEARD_MOST, eo, 2, 140, 250, 1, 8);
    f = voice_describe(pcm, n, VOICE_RATE, frames);
    EXPECT(voice_pieces(frames, f, pieces) == 1 && voice_word(frames, pieces, 1, &w4));
    voice_learn(VOICE_PLAYER, MEANS_INTENT, VOICE_NAME, &w4);
    voice_ear_put(pcm, n, VOICE_RATE, (uint8_t)(me->seen_voice + 1));
    vio.voice_intent = VOICE_THANKS;
    vio.voice_says = (uint8_t)(me->seen_voice + 1);
    step_voice(&vio, 0);
    EXPECT(me->heard.kind == TALK_NAME);
    /* Not understood, then written: what was said means what was written. */
    n = made_voice(pcm, VOICE_HEARD_MOST, ua, 2, 140, 250, 1, 9);
    voice_ear_put(pcm, n, VOICE_RATE, (uint8_t)(me->seen_voice + 1));
    vio.voice_intent = VOICE_HUH;
    vio.voice_says = (uint8_t)(me->seen_voice + 1);
    step_voice(&vio, 0);
    EXPECT(me->heard.kind == TALK_HUH && voice_missed.to == who);
    vio.voice_intent = VOICE_WRITTEN | VOICE_THANKS;
    vio.voice_says = (uint8_t)(me->seen_voice + 1);
    step_voice(&vio, 0);
    EXPECT(me->heard.kind == TALK_WELCOME && voice_missed.to == -1);
    n = made_voice(pcm, VOICE_HEARD_MOST, ua, 2, 180, 300, 0.6f, 10);
    voice_ear_put(pcm, n, VOICE_RATE, (uint8_t)(me->seen_voice + 1));
    vio.voice_intent = VOICE_HUH; /* the phone never gets it; the game does, now */
    vio.voice_says = (uint8_t)(me->seen_voice + 1);
    step_voice(&vio, 0);
    EXPECT(me->heard.kind == TALK_WELCOME);
    /* A word nobody understood, and the deal that follows it: it meant the thing dealt. */
    reset_voice();
    voice_missed.to = who;
    voice_missed.at = play_seconds;
    voice_missed.word = w3;
    voice_dealt(who, BRICKS);
    float apart;
    EXPECT(voice_missed.to == -1 && voice_closest(owner, MEANS_THING, BRICKS, &w3, &apart) >= 0 && apart < 0.1f);
    voice_dealt(who, STONE); /* only once */
    EXPECT(voice_closest(owner, MEANS_THING, STONE, &w3, &apart) < 0);
    me->io = was;
    (void)sx, (void)sz;
}

/* Speaking in the world (voice.c): who hears, by name or by being in front;
 * a little far, "come closer"; the survivors pass words on. */
static void test_voice_world(int who) {
    static SharedIo vio;
    SharedIo* was = me->io;
    me->io = &vio;
    reset_voice();
    reset_voice_world();
    Survivor* s = &survivors[who];
    float px = me->body.x, pz = me->body.z, py = me->body.y, yaw = me->body.yaw;
    /* The player 3 blocks south of them, looking north at them. */
    me->body.x = s->body.x;
    me->body.z = s->body.z + 3;
    me->body.yaw = 0;
    int called;
    EXPECT(voice_pick(VOICE_TO_NEAR, me->body.x, me->body.z, 0, &called) == who && !called);
    EXPECT(voice_pick(VOICE_TO_NEAR, me->body.x, me->body.z, (float)M_PI, &called) != who); /* looking away */
    int name = s->who < CAST_COUNT && !s->person ? VOICE_NAME_CAST + s->who : VOICE_NAME_DRAWN + s->name;
    EXPECT(voice_pick(VOICE_TO_NAME + name, me->body.x, me->body.z, (float)M_PI, &called) == who && called);
    EXPECT(voice_pick(VOICE_TO_NAME + VOICE_NAME_DRAWN + 31, me->body.x, me->body.z, 0, &called) == -1); /* nobody's name */
    vio.voice_to = VOICE_TO_NEAR;
    vio.voice_intent = VOICE_NAME;
    vio.voice_says = (uint8_t)(me->seen_voice + 1);
    step_voice(&vio, 0);
    EXPECT(me->heard.index == who && me->heard.kind == TALK_NAME);
    /* Twelve blocks off: they turn and ask the player to come closer. */
    me->body.z = s->body.z + 12;
    vio.voice_says = (uint8_t)(me->seen_voice + 1);
    step_voice(&vio, 0);
    EXPECT(me->heard.index == who && me->heard.kind == TALK_FAR);
    /* Words go from one to the one beside them (what they say to each other aloud is the society's). */
    int other = -1;
    for (int k = 0; k < survivor_count && other < 0; k++)
        if (k != who && !survivors[k].arriving) other = k;
    EXPECT(other >= 0);
    Survivor other_was = other >= 0 ? survivors[other] : *s, who_was = *s;
    if (other >= 0) {
        survivors[other].body.x = s->body.x + 2;
        survivors[other].body.z = s->body.z;
        survivors[other].greeted = 1;
        survivors[other].temper = 0; /* talkative: says what they heard (society.c, Talk) */
        if (survivors[other].person) people[survivors[other].person - 1].trait[TRAIT_SOCIABLE] = 15;
        me->body.z = s->body.z + 3;
        vio.voice_to = (uint16_t)who;
        vio.voice_intent = VOICE_THANKS;
        vio.voice_says = (uint8_t)(me->seen_voice + 1);
        step_voice(&vio, 0);
        EXPECT(soc_heard_rec(&survivors[other]) && soc_heard_rec(&survivors[other])->of == soc_heard_code(s));
        EXPECT(voice_heard(other, VOICE_HOW, me->body.x, me->body.z, 0) == TALK_GOSSIP &&
               (me->heard.variant >> TALK_ABOUT_SHIFT & 0xfff) == soc_about_of(s));
        EXPECT(soc_about_of(s) >= 1 && soc_about_of(s) < VOICE_ABOUT_NAME + DRAWN_NAMES);
        EXPECT(voice_heard(other, VOICE_HOW, me->body.x, me->body.z, 0) != TALK_GOSSIP); /* told once */
        /* Words go from one to the one beside them, those they know well. */
        static VoiceWord w;
        memset(&w, 0, sizeof w);
        w.frames = 10;
        for (int f = 0; f < w.frames; f++) w.cep[f][f % VOICE_CEPS] = 0.5f;
        int m = voice_learn(voice_owner(s), MEANS_THING, PLANKS, &w);
        EXPECT(m >= 0 && !voice_pass_word(who, other)); /* heard once: not yet */
        voice_learn(voice_owner(s), MEANS_THING, PLANKS, &w);
        EXPECT(voice_pass_word(who, other) && !voice_pass_word(who, other));
        float apart;
        EXPECT(voice_closest(voice_owner(&survivors[other]), MEANS_THING, PLANKS, &w, &apart) >= 0 && apart < 0.05f);
        /* Two together, a player near: one talks, the other answers a moment later. */
        s->talk_hold = survivors[other].talk_hold = 0;
        s->body.speed = survivors[other].body.speed = 0;
        int heard = me->heard_count;
        society_chatter(SOC_CHAT_QUIET + SOC_CHAT_EVERY * 2, 3); /* the society's (society.c, Talk): said once, not twice */
        voice_world_step(0.1f);
        EXPECT(me->heard_count == heard + 1 && (me->heard.variant & TALK_ASIDE) &&
               (me->heard.kind == TALK_CHAT || me->heard.kind == TALK_CHAT_GOSSIP || me->heard.kind >= TALK_CHAT_SICK));
        for (int k = 0; k < 40; k++) society_chatter(0.1f, 4), voice_world_step(0.1f);
        EXPECT(me->heard_count == heard + 2 && (me->heard.kind == TALK_REPLY || me->heard.kind == TALK_CHAT_COMFORT ||
                                                me->heard.kind == TALK_CHAT_WOW));
        /* Once a step, by turns: the one beside picks words up on its own. */
        reset_voice();
        voice_learn(voice_owner(s), MEANS_THING, STONE, &w);
        voice_learn(voice_owner(s), MEANS_THING, STONE, &w);
        voice_world.turn = who;
        int beside = voice_beside(who);
        voice_world_step(VOICE_SPREAD_SECONDS);
        EXPECT(beside >= 0 && voice_closest(voice_owner(&survivors[beside]), MEANS_THING, STONE, &w, &apart) >= 0);
        survivors[other] = other_was; /* the stories after this one want everyone where they were */
    }
    *s = who_was;
    me->body.x = px, me->body.y = py, me->body.z = pz, me->body.yaw = yaw;
    reset_voice();
    reset_voice_world();
    me->io = was;
}

static void test_survivors(void) {
    current = "survivors";
    flat_world(0);
    world_chunks = 8;
    world_seed = 5;
    static Game g;
    game_init(&g);
    game_open_world(&g, NULL, 0);
    game_place_player(&g, 0);
    EXPECT(beacons_present() == BEACONS);
    /* Beacon 2 lit first, on day 2 at noon; beacon 0 second, a day later. */
    day_count = 2;
    day_time = 0.5f;
    set_block(beacon_x[2], beacon_y[2], beacon_z[2], BEACON_ON);
    note_beacon_lit(beacon_x[2], beacon_z[2]);
    EXPECT(lit_at[2] == 2.5f && lit_order(2) == 0 && lit_order(0) == -1);
    EXPECT(arrived(2) == 0);
    day_time = 0.95f;
    EXPECT(arrived(2) == 0); /* not the same night */
    day_count = 3;
    day_time = 0.27f;
    EXPECT(arrived(2) == 0); /* not before the morning */
    day_time = 0.3f;
    EXPECT(arrived(2) == 2); /* the next morning, two */
    day_time = 0.5f;
    set_block(beacon_x[0], beacon_y[0], beacon_z[0], BEACON_ON);
    note_beacon_lit(beacon_x[0], beacon_z[0]);
    EXPECT(lit_order(0) == 1);
    day_count = 9;
    int size2 = group_size(2, 0), size0 = group_size(0, 1);
    EXPECT(size2 >= 3 && size2 <= 5 && size0 >= 3 && size0 <= 5);
    EXPECT(arrived(2) == size2 && arrived(0) == size0); /* in time, everyone */

    /* Who: the cast by the order beacons were lit, then drawn people. */
    float px = beacon_x[2] + 5.5f, pz = beacon_z[2] + 0.5f;
    survivors_near(0.05f, 0, px, pz, 1);
    int first;
    EXPECT(survivors_of(2, &first) == size2 && first == CAST_JORGE);
    EXPECT(survivors_of(0, &first) == size0 && first == CAST_JOANA);
    int drawn = 0;
    for (int i = 0; i < survivor_count; i++) drawn += survivors[i].who == SURVIVOR_DRAWN;
    EXPECT(drawn == size2 - 2 + size0 - 2);
    /* The first to arrive built a campfire by the beacon. */
    EXPECT(fire_y[2] >= 0 && block_at(fire_x[2], fire_y[2], fire_z[2]) == CAMPFIRE);
    float fdx = fire_x[2] - beacon_x[2], fdz = fire_z[2] - beacon_z[2];
    EXPECT(fdx * fdx + fdz * fdz <= 8 * 8);

    /* By day they stay about the beacon; at night they gather at the fire. */
    for (int t = 0; t < 600; t++) survivors_near(0.05f, 0, px, pz, (uint32_t)t);
    int far_off = 0;
    for (int i = 0; i < survivor_count; i++) {
        const Creature* c = &survivors[i].body;
        int k = survivors[i].beacon;
        float dx = c->x - beacon_x[k] - 0.5f, dz = c->z - beacon_z[k] - 0.5f;
        far_off += dx * dx + dz * dz > (SURVIVOR_WANDER + 3) * (SURVIVOR_WANDER + 3);
    }
    EXPECT(far_off == 0);
    for (int t = 0; t < 1200; t++) survivors_near(0.05f, 1, px, pz, (uint32_t)t);
    int by_fire = 0, at_two = 0;
    for (int i = 0; i < survivor_count; i++) {
        if (survivors[i].beacon != 2) continue;
        at_two++;
        const Creature* c = &survivors[i].body;
        float dx = c->x - fire_x[2] - 0.5f, dz = c->z - fire_z[2] - 0.5f;
        by_fire += dx * dx + dz * dz < 4.0f * 4.0f;
        if (dx * dx + dz * dz >= 16) printf("  survivor %d %.1f from the fire (%.1f %.1f %.1f, fire %d %d %d)\n", i, sqrtf(dx * dx + dz * dz), c->x, c->y, c->z, fire_x[2], fire_y[2], fire_z[2]);
    }
    EXPECT(by_fire == at_two);
    if (by_fire != at_two) {
        printf("  beacon %d %d %d\n", beacon_x[2], beacon_y[2], beacon_z[2]);
        for (int z = 50; z <= 62; z++) {
            printf("  z%3d ", z);
            for (int x = 104; x <= 116; x++) {
                int y = WY - 2;
                while (y > 0 && !is_solid(block_at(x, y, z))) y--;
                int b = block_at(x, y, z);
                printf("%2d%c ", y, b == LEAVES ? 'L' : b == WOOD ? 'W' : b == CAMPFIRE ? 'F' : b == WATER ? '~' : b == STONE_BRICKS || b == BEACON_ON ? 'B' : ' ');
            }
            printf("\n");
        }
    }

    /* Talking: first the arrival, then other things; looking at one finds it. */
    const Creature* c = &survivors[0].body;
    EXPECT(talk_to(0, px, pz, 0) == TALK_ARRIVE);
    EXPECT(talk_to(0, px, pz, 0) != TALK_ARRIVE);
    EXPECT(talk_to(0, px, pz, 1) == TALK_NIGHT || talk_to(0, px, pz, 1) == TALK_NIGHT);
    float o[3] = {c->x, c->y + 3.5f, c->z}, d[3] = {0, -1, 0}, t;
    EXPECT(survivor_on_ray(o, d, 4.0f, &t) >= 0 && t > 1.6f && t < 1.8f);
    /* A beacon lit since: they talk about it. */
    set_block(beacon_x[4], beacon_y[4], beacon_z[4], BEACON_ON);
    note_beacon_lit(beacon_x[4], beacon_z[4]);
    EXPECT(talk_to(0, px, pz, 0) == TALK_LIT);

    /* On the other side, nobody. */
    this_dim->kind = DIM_OTHER;
    EXPECT(survivor_on_ray(o, d, 4.0f, &t) < 0);
    this_dim->kind = DIM_WORLD;
    reset_survivors();
    EXPECT(survivor_count == 0 && lit_at[2] == -1);
}

/* Things that happen around the survivors: more beacons, a broken fire,
 * deals, what they remember, and Caio. */
static int survivor_who(int who) {
    for (int i = 0; i < survivor_count; i++)
        if (survivors[i].who == who) return i;
    return -1;
}

static void test_survivor_stories(void) {
    current = "survivor stories";
    flat_world(0);
    world_chunks = 8;
    world_seed = 5;
    static Game g;
    game_init(&g);
    game_open_world(&g, NULL, 0);
    game_place_player(&g, 0);
    day_count = 2;
    day_time = 0.5f;
    set_block(beacon_x[2], beacon_y[2], beacon_z[2], BEACON_ON);
    note_beacon_lit(beacon_x[2], beacon_z[2]);
    day_time = 0.6f;
    set_block(beacon_x[0], beacon_y[0], beacon_z[0], BEACON_ON);
    note_beacon_lit(beacon_x[0], beacon_z[0]);
    day_count = 6;
    day_time = 0.4f;
    float px = beacon_x[2] + 5.5f, pz = beacon_z[2] + 0.5f;
    survivors_near(0.05f, 0, px, pz, 1);
    int jorge = survivor_who(CAST_JORGE), marta = survivor_who(CAST_MARTA), joana = survivor_who(CAST_JOANA);
    EXPECT(jorge >= 0 && marta >= 0 && joana >= 0);
    if (jorge < 0 || marta < 0 || joana < 0) return;

    /* Lighting another beacon remakes the list, but nobody jumps. */
    float jx = survivors[jorge].body.x, jz = survivors[jorge].body.z;
    set_block(beacon_x[4], beacon_y[4], beacon_z[4], BEACON_ON);
    note_beacon_lit(beacon_x[4], beacon_z[4]);
    survivors_near(0.05f, 0, px, pz, 2);
    jorge = survivor_who(CAST_JORGE);
    float mx = survivors[jorge].body.x - jx, mz = survivors[jorge].body.z - jz;
    EXPECT(mx * mx + mz * mz < 0.2f * 0.2f);
    /* A beacon lit some other way (a mod) gets a time, as if lit now. */
    set_block(beacon_x[3], beacon_y[3], beacon_z[3], BEACON_ON);
    survivors_near(0.05f, 0, px, pz, 3);
    EXPECT(lit_at[3] > 6.3f && lit_at[3] < 6.5f && lit_order(3) == 2); /* lit at the same time as beacon 4: the lower index first */

    /* A broken fire: nowhere to gather until the next morning, then lit again. */
    int fx = fire_x[2], fy = fire_y[2], fz = fire_z[2];
    set_block(fx, fy, fz, AIR);
    survivors_near(0.05f, 0, px, pz, 4);
    EXPECT(fire_y[2] < 0);
    day_count = 7;
    day_time = 0.4f;
    survivors_near(0.05f, 0, px, pz, 5);
    EXPECT(fire_y[2] >= 0 && block_at(fire_x[2], fire_y[2], fire_z[2]) == CAMPFIRE);

    /* Deals: Jorge asks for 4 bricks; once helped, he trades 4 stone for 2 plaster, once a day. */
    jorge = survivor_who(CAST_JORGE);
    float sx = survivors[jorge].body.x, sz = survivors[jorge].body.z;
    memset(me->inventory, 0, sizeof me->inventory);
    me->inventory[BRICKS] = 3;
    me->inventory[STONE] = 9;
    EXPECT(!trade_open(&survivors[jorge]));
    EXPECT(!make_deal(jorge, 0, sx, sz)); /* not enough */
    me->inventory[BRICKS] = 4;
    EXPECT(!make_deal(jorge, 0, sx + 30, sz)); /* too far */
    int heard_before = me->heard_count;
    EXPECT(make_deal(jorge, 0, sx, sz));
    EXPECT(me->inventory[BRICKS] == 0 && was_helped(&survivors[jorge]) && !request_open(&survivors[jorge]));
    EXPECT(me->heard_count == heard_before + 1 && me->heard.kind == TALK_THANKS);
    EXPECT(!make_deal(jorge, 0, sx, sz)); /* only once */
    EXPECT(make_deal(jorge, 1, sx, sz) && me->inventory[STONE] == 5 && me->inventory[PLASTER] == 2);
    EXPECT(!make_deal(jorge, 1, sx, sz)); /* once a day */
    day_count = 8;
    EXPECT(make_deal(jorge, 1, sx, sz) && me->inventory[STONE] == 1 && me->inventory[PLASTER] == 4);
    /* What they ask for and trade reaches the screen as palette things. */
    say(jorge, TALK_HELLO);
    EXPECT(me->heard.request[0] == 0 && me->heard.offer[0] == 0); /* traded today */
    say(marta, TALK_HELLO);
    EXPECT(me->heard.request[0] == ((palette_index(RAW_MEAT) + 1) | 2 << 8));

    /* Said aloud (voice.c): each intention has its answer; a "yes" makes the
     * trade just offered; too far, another survivor or nonsense is not heard. */
    EXPECT(voice_heard(jorge, VOICE_NAME, sx, sz, 0) == TALK_NAME && me->heard.kind == TALK_NAME && me->heard.index == jorge);
    EXPECT(voice_heard(jorge, VOICE_HOW, sx, sz, 0) == TALK_HOW);
    EXPECT(voice_heard(jorge, VOICE_NEED, sx, sz, 0) == TALK_NONEED); /* already helped */
    EXPECT(voice_heard(jorge, VOICE_WORK, sx, sz, 0) == TALK_NOWORK); /* one of the cast, not the society's */
    EXPECT(voice_heard(jorge, VOICE_THANKS, sx, sz, 0) == TALK_WELCOME);
    EXPECT(voice_heard(jorge, VOICE_HUH, sx, sz, 0) == TALK_HUH);
    EXPECT(voice_heard(jorge, VOICE_NAME, sx + 30, sz, 0) == -1);
    EXPECT(voice_heard(jorge, VOICE_INTENTS, sx, sz, 0) == -1 && voice_heard(survivor_count, VOICE_NAME, sx, sz, 0) == -1);
    float voice_day = day_count;
    day_count = 9;
    me->inventory[STONE] = 4;
    say(jorge, TALK_TRADE);
    /* Not sure what was said: "hm?", twice even, and the "yes" understood after it still makes the trade. */
    int talks_before = survivors[jorge].talks;
    EXPECT(voice_heard(jorge, VOICE_THINK, sx, sz, 0) == TALK_THINK && me->heard.kind == TALK_THINK);
    EXPECT(voice_heard(jorge, VOICE_THINK, sx, sz, 0) == TALK_THINK && survivors[jorge].talks == talks_before);
    EXPECT(voice_heard(jorge, VOICE_THINK, sx + 30, sz, 0) == -1);
    EXPECT(voice_heard(jorge, VOICE_YES, sx, sz, 0) == TALK_THANKS && me->inventory[STONE] == 0 && me->inventory[PLASTER] == 6);
    EXPECT(me->thought_kind == 0);
    /* A host's numbers for what was said before a "hm?" are kept within
     * what they can be; an honest host's pass untouched. */
    Seat odd = *me;
    odd.thought_kind = TALK_KINDS + 5;
    odd.thought_index = -9;
    mend_seat(&odd);
    EXPECT(odd.thought_kind == 0 && odd.thought_index == -1);
    odd.thought_kind = TALK_TRADE + 1;
    odd.thought_index = 3;
    mend_seat(&odd);
    EXPECT(odd.thought_kind == TALK_TRADE + 1 && odd.thought_index == 3);
    EXPECT(voice_heard(jorge, VOICE_YES, sx, sz, 0) == TALK_OK); /* nothing on offer now */
    EXPECT(voice_heard(jorge, VOICE_NO, sx, sz, 0) == TALK_OK);
    /* Through SharedIo, as the app (or a client's host) says it: once for each voice_says. */
    {
        static SharedIo vio;
        SharedIo* was = me->io;
        me->io = &vio;
        int heard = me->heard_count;
        vio.voice_to = (uint16_t)jorge;
        vio.voice_intent = VOICE_GREET;
        vio.voice_says = (uint8_t)(me->seen_voice + 1);
        step_voice(&vio, 0);
        step_voice(&vio, 0);
        EXPECT(me->heard_count == heard + 1 && me->heard.kind == TALK_HELLO);
        me->io = was;
    }
    day_count = voice_day;
    test_voice_ear(jorge, sx, sz);
    test_voice_world(jorge);
    test_voice_tune();

    /* They remember: Marta, whose phone message the player heard, talks about it. */
    goal_flags |= 1u << (NOTE_SHIFT + 4);
    marta = survivor_who(CAST_MARTA);
    EXPECT(talk_to(marta, px, pz, 0) == TALK_ARRIVE);
    EXPECT(talk_to(marta, px, pz, 0) == TALK_NOTE);
    EXPECT(talk_to(marta, px, pz, 0) != TALK_NOTE);

    /* Caio: hidden on the other side once his mother has come. */
    EXPECT(caio_waits() && !caio_home());
    me->body = (Player){px, 40, pz, 0, 0, 0, 0};
    enter_other_side(me, 1);
    Player p = me->body;
    EXPECT(away && hide_here);
    float o[3] = {caio_there.body.x, caio_there.body.y + 3.0f, caio_there.body.z}, d[3] = {0, -1, 0}, t;
    EXPECT(caio_on_ray(o, d, 4.0f, &t) && block_at((int)floorf(hide_x), (int)floorf(hide_y), (int)floorf(hide_z)) == AIR);
    EXPECT(calm_at(hide_x + 3, hide_z) && !calm_at(hide_x + 20, hide_z + 20));
    EXPECT(talk_to_caio(hide_x, hide_z) == TALK_FOUND && (goal_flags & GOAL_CAIO_FOUND) && me->heard.who == CAST_CAIO);
    /* The Nocs there are at home: they come and stay near, and never grab. */
    for (int i = 0; i < 2000; i++) night_near(0.05f, (uint32_t)i, 1, p.x, p.y, p.z, 0);
    int keepers = 0, too_close = 0;
    for (int i = 0; i < MAX_NIGHT; i++) {
        if (!night[i].alive) continue;
        keepers++;
        float dx = night[i].x - p.x, dz = night[i].z - p.z;
        too_close += dx * dx + dz * dz < 2.5f * 2.5f;
        EXPECT(!night[i].hunting);
    }
    EXPECT(keepers > 0 && too_close == 0 && me->grab_by < 0);
    leave_other_side(me, 0, g.spawn_x, g.spawn_y, g.spawn_z);
    dims_tidy(); /* nobody is left there: it is gone */
    EXPECT(!away && !hide_here && !caio_waits() && dim_find(DIM_OTHER, 0) < 0);
    EXPECT(!caio_home()); /* not before the morning */
    day_count = 9;
    day_time = 0.35f;
    EXPECT(caio_home());
    int jb = joana_beacon();
    EXPECT(jb == 0);
    float qx = beacon_x[jb] + 4.5f, qz = beacon_z[jb] + 0.5f;
    for (int i = 0; i < 2400 && !(goal_flags & GOAL_CAIO_HOME); i++) survivors_near(0.05f, 0, qx, qz, (uint32_t)(100 + i));
    int caio = survivor_who(CAST_CAIO);
    EXPECT(caio >= 0 && survivors[caio].beacon == jb);
    EXPECT(goal_flags & GOAL_CAIO_HOME);
    EXPECT(me->heard.who == CAST_CAIO && me->heard.kind == TALK_REUNION);
    /* Her request is met now, and her trade opens. */
    joana = survivor_who(CAST_JOANA);
    EXPECT(joana >= 0 && !request_open(&survivors[joana]) && trade_open(&survivors[joana]));
    reset_survivors();
}


/* Campfires in a sanctuary, as a player may play with them: built before
 * anyone comes, two of them, one broken (2-1), both broken (2-2), again. */
static int put_fire(int x, int z) {
    int y = feet_at(x, z);
    if (y < 0) return -1;
    set_block(x, y, z, CAMPFIRE);
    return y;
}

static void test_fires(void) {
    current = "sanctuary fires";
    flat_world(0);
    world_chunks = 8;
    world_seed = 5;
    static Game g;
    game_init(&g);
    game_open_world(&g, NULL, 0);
    game_place_player(&g, 0);
    int k = 2;
    set_block(beacon_x[k], beacon_y[k], beacon_z[k], BEACON_ON); /* lit long ago: everyone is there */
    day_count = 3;
    day_time = 0.4f;
    float px = beacon_x[k] + 30.5f, pz = beacon_z[k] + 0.5f;
    /* Two fires built first: the nearer the tower is theirs, none is made
     * (both out of its deck, three blocks round its beacon). */
    int near_x = beacon_x[k] + 5, far_x = beacon_x[k] - 8, z = beacon_z[k];
    int ny = put_fire(near_x, z), fy = put_fire(far_x, z);
    EXPECT(ny >= 0 && fy >= 0);
    survivors_near(0.05f, 0, px, pz, 1);
    EXPECT(fire_x[k] == near_x && fire_z[k] == z && fire_made[k][1] < 0);
    /* 2-1: the one in use broken, the other one at once. */
    set_block(near_x, ny, z, AIR);
    survivors_near(0.05f, 0, px, pz, 2);
    EXPECT(fire_y[k] >= 0 && fire_x[k] == far_x);
    /* 2-2: both broken, nowhere to gather until the next morning... */
    set_block(far_x, fy, z, AIR);
    survivors_near(0.05f, 0, px, pz, 3);
    EXPECT(fire_y[k] < 0);
    day_time = 0.95f;
    survivors_near(0.05f, 1, px, pz, 4);
    EXPECT(fire_y[k] < 0);
    /* ...when they light one of their own; broken, it gives nothing. */
    day_count = 4;
    day_time = 0.35f;
    survivors_near(0.05f, 0, px, pz, 5);
    EXPECT(fire_y[k] >= 0 && fire_made[k][1] == fire_y[k]);
    int mx = fire_x[k], my = fire_y[k], mz = fire_z[k];
    EXPECT(survivors_fire_broken(mx, my, mz) && fire_made[k][1] < 0);
    set_block(mx, my, mz, AIR);
    EXPECT(!survivors_fire_broken(mx, my, mz)); /* only once */
    /* Again: three built, one broken, the nearest left is used; the day's
     * fire is not made again the same day. */
    int a = put_fire(beacon_x[k] + 4, z), b = put_fire(beacon_x[k] - 5, z), c = put_fire(beacon_x[k], z + 7);
    EXPECT(a >= 0 && b >= 0 && c >= 0);
    survivors_near(0.05f, 0, px, pz, 6);
    EXPECT(fire_x[k] == beacon_x[k] + 4);
    set_block(beacon_x[k] + 4, a, z, AIR);
    survivors_near(0.05f, 0, px, pz, 7);
    EXPECT(fire_x[k] == beacon_x[k] - 5 && fire_made[k][1] < 0);
    reset_survivors();
}
/* ---- Things on the ground --------------------------------------------- */

static int laid_near(float x, float z, float r, int* sticks, int* flints) {
    int far = 0;
    *sticks = *flints = 0;
    for (int i = 0; i < DAILY_PICKUPS; i++) {
        const Pickup* k = &pickups[i];
        if (k->item == AIR || pickup_taken(k)) continue;
        float dx = k->x - x, dz = k->z - z;
        if (i >= NEAR_START && dx * dx + dz * dz > r * r) far++;
        if (i >= NEAR_START) { if (k->item == STICK) (*sticks)++; else (*flints)++; }
    }
    return far;
}

/* Notes lie on dry ground in every world: none floats on a lake. */
static void test_notes_dry(void) {
    current = "notes on dry ground";
    int wet = 0;
    for (int seed = 1; seed <= 40; seed++) {
        flat_world(0);
        world_chunks = 8;
        world_seed = seed;
        generate_world();
        goal_flags = 0;
        place_beacons();
        place_ruins();
        goal_flags = GOAL_PLACED | GOAL_RUINS;
        Game g = {0};
        game_place_player(&g, 0);
        for (int n = 0; n < NOTES; n++) {
            if (!note_here[n]) continue;
            int x = (int)note_x[n], y = (int)note_y[n], z = (int)note_z[n];
            if (y <= 0 || block_at(x, y - 1, z) == WATER || block_at(x, y, z) == WATER) {
                wet++;
                printf("  seed %d: note %d in the water\n", seed, n);
            }
        }
    }
    EXPECT(wet == 0);
    goal_flags = 0;
}

static void test_pickups(void) {
    current = "pickups";
    int missing_start = 0, too_far = 0, sticks_total = 0, flints_total = 0, worlds = 0, followed_far = 0, unlaid = 0;
    for (int seed = 1; seed <= 12; seed++) {
        flat_world(0);
        world_chunks = 8;
        world_seed = seed;
        generate_world();
        Game g = {0};
        game_place_player(&g, 0);
        float px = g.spawn_x, pz = g.spawn_z;
        memset(me->inventory, 0, sizeof me->inventory);
        pickups_near(g.spawn_x, g.spawn_z, px, pz);
        EXPECT(pickup_count == DAILY_PICKUPS + FOUND_TOOLS);
        for (int i = 0; i < NEAR_START; i++) {
            float dx = pickups[i].x - g.spawn_x, dz = pickups[i].z - g.spawn_z;
            if (pickups[i].item != (i < NEAR_START / 2 ? STICK : FLINT) || dx * dx + dz * dz > 31 * 31) missing_start++;
        }
        int s, f;
        too_far += laid_near(px, pz, PICKUP_FAR + 1, &s, &f);
        sticks_total += s;
        flints_total += f;
        for (int i = NEAR_START; i < DAILY_PICKUPS; i++) unlaid += pickups[i].item == AIR;
        /* Walking away: what is left behind is laid again around the player. */
        take_pickup(&pickups[NEAR_START]);
        int taken_item = pickups[NEAR_START].item;
        for (int step = 1; step <= 25; step++) pickups_follow(px + step * 4.0f, pz);
        followed_far += laid_near(px + 100, pz, PICKUP_GONE + 1, &s, &f);
        EXPECT(pickup_taken(&pickups[NEAR_START]) && pickups[NEAR_START].item == taken_item);
        worlds++;
    }
    EXPECT(missing_start == 0); /* the first sticks and flints always find ground near the start */
    EXPECT(too_far == 0);
    EXPECT(followed_far == 0);
    EXPECT(unlaid <= worlds * 2);
    /* Neither runs short over the worlds. */
    EXPECT(sticks_total > (sticks_total + flints_total) / 3 && flints_total > (sticks_total + flints_total) / 4);

    /* Carrying many sticks and no flint: what is laid leans to flint. */
    memset(me->inventory, 0, sizeof me->inventory);
    me->inventory[STICK] = 12;
    day_count = 1;
    Game g = {0};
    game_place_player(&g, 0);
    pickups_near(g.spawn_x, g.spawn_z, g.spawn_x, g.spawn_z);
    int s, f;
    laid_near(g.spawn_x, g.spawn_z, 1000, &s, &f);
    EXPECT(f >= s + 8); /* carried and lying around, the two even out */
    EXPECT(daily_day == 1 && daily_taken[0] == 0);
}


/* The Altamar's blocks, carried off a station, are put back as they were
 * seen: a cot low, as at the Light, and the sign turned toward who puts it. */
static void test_altamar_blocks(void) {
    current = "the Altamar's blocks in the bag";
    static Game gm;
    static SharedIo io;
    flat_world(3);
    night_limit = 0;
    memset(&io, 0, sizeof io);
    game_init(&gm);
    reset_survivors();
    find_beacons();
    gm.survival = 1;
    me->body = (Player){20.5f, 4, 20.5f, 0, 0, 0, 0};
    memset(me->inventory, 0, sizeof me->inventory);
    me->inventory[COT] = 1;
    me->inventory[SIGN] = 1;
    me->inventory[CONCRETE] = 1;
    io.look_yaw = me->base_yaw;
    io.look_pitch = me->base_pitch + 0.25f - 0.9f;
    steps(&gm, &io, 2);
    int hit[3], before[3];
    EXPECT(raycast(&me->body, hit, before));
    io.selected = palette_index(COT);
    io.places++;
    steps(&gm, &io, 2);
    EXPECT(block_at(before[0], before[1], before[2]) == COT && me->inventory[COT] == 0);
    EXPECT(FORM_SHAPE(form_at(before[0], before[1], before[2])) == SHAPE_HALF &&
           FORM_DIR(form_at(before[0], before[1], before[2])) == face_dir(face_toward(me->body.yaw)));
    /* Broken, it is a cot again in the bag. */
    int bx = before[0], by = before[1], bz = before[2];
    for (int k = 0; k < 20 && block_at(bx, by, bz) == COT; k++) {
        io.breaks++;
        steps(&gm, &io, 2);
    }
    EXPECT(block_at(bx, by, bz) == AIR && me->inventory[COT] == 1);
    io.selected = palette_index(SIGN);
    io.places++;
    steps(&gm, &io, 2);
    EXPECT(block_at(bx, by, bz) == SIGN && facing_at(bx, by, bz) == face_toward(me->body.yaw));
    EXPECT(shown_face(SIGN, bx, by, bz, face_toward(me->body.yaw)) == 4); /* its letters toward the player */
    me->inventory[COT] = me->inventory[SIGN] = me->inventory[CONCRETE] = 0;
}

/* Chests through the step, as a player uses them: place one, open it with
 * place, open with anything in the hand, move things in; building takes only from the bag. */
static void test_chest_play(void) {
    current = "chests in play";
    static Game gm;
    static SharedIo io;
    flat_world(3);
    night_limit = 0;
    memset(&io, 0, sizeof io);
    game_init(&gm);
    reset_survivors();
    find_beacons();
    gm.survival = 1;
    me->health = 10;
    reset_chests();
    me->body = (Player){20.5f, 4, 20.5f, 0, 0, 0, 0};
    memset(me->inventory, 0, sizeof me->inventory);
    me->inventory[CHEST] = 1;
    me->inventory[PLANKS] = 5;
    /* Place the chest beside the player: look at the floor a step ahead. */
    me->body.yaw = 0;
    io.look_yaw = me->base_yaw;
    io.look_pitch = me->base_pitch + 0.25f - 0.9f;
    steps(&gm, &io, 2);
    int hit[3], before[3];
    EXPECT(raycast(&me->body, hit, before));
    io.selected = palette_index(CHEST);
    io.places++;
    steps(&gm, &io, 2);
    EXPECT(block_at(before[0], before[1], before[2]) == CHEST && me->inventory[CHEST] == 0);
    EXPECT(facing_at(before[0], before[1], before[2]) == face_toward(me->body.yaw)); /* its latch toward the player */
    EXPECT(face_toward(0) == 4 && face_toward(3.1416f) == 5 && face_toward(1.5708f) == 1 && face_toward(-1.5708f) == 0);
    EXPECT(chest_at(before[0], before[1], before[2]) >= 0);
    /* Place on it opens it. */
    EXPECT(raycast(&me->body, hit, before) && block_at(hit[0], hit[1], hit[2]) == CHEST);
    io.places++;
    steps(&gm, &io, 2);
    EXPECT(io.chest_open >= 0);
    io.chest_move_thing = palette_index(PLANKS);
    io.chest_move_n = 5;
    io.chest_moves++;
    steps(&gm, &io, 2);
    EXPECT(me->inventory[PLANKS] == 0 && io.chest_counts[palette_index(PLANKS)] == 5 && io.base_counts[palette_index(PLANKS)] == 5);
    io.chest_closes++;
    steps(&gm, &io, 2);
    EXPECT(io.chest_open < 0);
    /* With a tool or food in the hand, place on the chest still opens it. */
    me->inventory[PICK] = 1;
    me->inventory[BERRIES] = 2;
    me->food = 5;
    io.selected = palette_index(PICK);
    io.places++;
    steps(&gm, &io, 2);
    EXPECT(io.chest_open >= 0);
    io.chest_closes++;
    steps(&gm, &io, 2);
    io.selected = palette_index(BERRIES);
    io.places++;
    steps(&gm, &io, 2);
    EXPECT(io.chest_open >= 0 && me->inventory[BERRIES] == 2);
    io.chest_closes++;
    steps(&gm, &io, 2);
    /* Building takes only from the bag: with no planks there, the chest's stay. */
    io.look_yaw = me->base_yaw + 3.1416f; /* the floor a step behind */
    steps(&gm, &io, 2);
    me->body.vy = 0;
    EXPECT(raycast(&me->body, hit, before));
    io.selected = palette_index(PLANKS);
    io.places++;
    steps(&gm, &io, 2);
    int ci = -1;
    for (int i = 0; i < MAX_CHESTS; i++) if (chests[i].used) ci = i;
    EXPECT(ci >= 0 && chests[ci].count[PLANKS] == 5 && block_at(before[0], before[1], before[2]) != PLANKS);
    /* A turned block that is gone leaves no turn behind for the next one there. */
    int cx = chests[ci].x, cy = chests[ci].y, cz = chests[ci].z;
    set_facing(cx, cy, cz, 0);
    set_block(cx, cy, cz, AIR);
    EXPECT(facing_at(cx, cy, cz) == 4);
    reset_chests();
    memset(me->inventory, 0, sizeof me->inventory);
}
/* "Blocks drop on the ground": what breaking gives lies where the block
 * was, falls, joins the same thing nearby and is picked up by walking over
 * it, as far as the bag has room. Off, it goes straight to the bag. */
static void test_drops(void) {
    current = "drops";
    static Game gm;
    static SharedIo io;
    flat_world(3);
    night_limit = 0;
    memset(&io, 0, sizeof io);
    game_init(&gm);
    reset_survivors();
    reset_drops();
    find_beacons();
    gm.survival = 1;
    me->health = 10;
    me->body = (Player){20.5f, 4, 20.5f, 0, 0, 0, 0};

    /* Falls from up high and rests on the floor (its top is y 4). */
    drop_thing(DIRT, 2, 30.5f, 9.5f, 30.5f);
    for (int i = 0; i < 120; i++) drops_near(1 / 60.0f, 20.5f, 4, 20.5f);
    EXPECT(drops_count() == 1 && fabsf(drops[0].y - 4.15f) < 0.01f);
    /* The same thing close by joins it; another thing does not. */
    drop_thing(DIRT, 3, 30.5f, 4.5f, 30.5f);
    drop_thing(SAND, 1, 30.5f, 4.5f, 30.5f);
    EXPECT(drops_count() == 2 && drops[0].n == 5);
    /* A block placed on it pushes it up on top. */
    world_put(30, 4, 30, STONE);
    drops_near(1 / 60.0f, 20.5f, 4, 20.5f);
    EXPECT(fabsf(drops[0].y - 5.15f) < 0.01f);
    world_put(30, 4, 30, AIR);
    for (int i = 0; i < 120; i++) drops_near(1 / 60.0f, 20.5f, 4, 20.5f);
    EXPECT(fabsf(drops[0].y - 4.15f) < 0.01f);
    /* Walking up takes what fits; with the bag full of kinds, the rest stays. */
    for (int t = 1; bag_kinds() < BAG_KINDS - 1; t++)
        if (t != DIRT && t != SAND) me->inventory[t] = 1;
    drops_near(1 / 60.0f, 30.5f, 4, 30.5f);
    EXPECT(me->inventory[DIRT] == 5 && me->inventory[SAND] == 0 && drops_count() == 1);
    memset(me->inventory, 0, sizeof me->inventory);
    EXPECT(drops_near(1 / 60.0f, 30.5f, 4, 30.5f) == SAND && me->inventory[SAND] == 1 && drops_count() == 0);
    /* A new one waits a moment before it can be taken. */
    drop_thing(GLASS, 1, 30.5f, 4.5f, 30.5f);
    EXPECT(drops_near(1 / 60.0f, 30.5f, 4, 30.5f) == AIR && drops_count() == 1);
    reset_drops();

    /* Through the game step: off, breaking dirt fills the bag at once. */
    memset(me->inventory, 0, sizeof me->inventory);
    io.look_yaw = me->base_yaw;
    io.look_pitch = me->base_pitch - 0.9f;
    steps(&gm, &io, 2);
    int hit[3], before[3];
    EXPECT(raycast(&me->body, hit, before));
    world_put(hit[0], hit[1], hit[2], DIRT);
    for (int k = 0; k < 3; k++) { io.breaks++; steps(&gm, &io, 2); }
    EXPECT(block_at(hit[0], hit[1], hit[2]) == AIR && me->inventory[DIRT] == 1 && drops_count() == 0);
    /* On, it lies there until walked over; the bag need have no room. */
    io.drop_on_break = 1;
    world_put(hit[0], hit[1], hit[2], DIRT);
    me->body.x = 20.5f; me->body.y = 4; me->body.z = 20.5f;
    memset(me->inventory, 0, sizeof me->inventory);
    for (int t = 1; bag_kinds() < BAG_KINDS; t++)
        if (t != DIRT) me->inventory[t] = 1;
    steps(&gm, &io, 2);
    EXPECT(raycast(&me->body, hit, before) && block_at(hit[0], hit[1], hit[2]) == DIRT);
    for (int k = 0; k < 3; k++) { io.breaks++; steps(&gm, &io, 2); }
    EXPECT(block_at(hit[0], hit[1], hit[2]) == AIR && me->inventory[DIRT] == 0 && io.drops == 1);
    memset(me->inventory, 0, sizeof me->inventory);
    me->body.x = hit[0] + 0.5f; me->body.z = hit[2] + 0.5f;
    steps(&gm, &io, 40);
    EXPECT(me->inventory[DIRT] == 1 && io.drops == 0);
    io.drop_on_break = 0;
    reset_drops();
    memset(me->inventory, 0, sizeof me->inventory);
}

/* First-time tips: one at a time, each once, as the player meets it; off
 * when the player says so. */
static void test_tips(void) {
    current = "tips";
    static Game gm;
    static SharedIo io;
    flat_world(3);
    night_limit = 0;
    memset(&io, 0, sizeof io);
    game_init(&gm);
    reset_survivors();
    find_beacons();
    gm.survival = 1;
    me->health = 10;
    me->body = (Player){20.5f, 4, 20.5f, 0, 0, 0, 0};
    time_lock = 0.4f;
    steps(&gm, &io, 120);
    EXPECT(io.tip == TIP_MOVE + 1 && io.tips_seen == 1 << TIP_MOVE);
    steps(&gm, &io, 60 * 8);
    EXPECT(io.tip == 0); /* gone, and a gap before the next */
    steps(&gm, &io, 60 * 4);
    EXPECT(io.tip == TIP_BREAK + 1);
    /* Paused, it waits on screen. */
    io.paused = 1;
    steps(&gm, &io, 60 * 20);
    EXPECT(io.tip == TIP_BREAK + 1);
    io.paused = 0;
    steps(&gm, &io, 60 * 11);
    /* Carrying a stick and a flint: how to make a knife. */
    me->inventory[STICK] = 1;
    me->inventory[FLINT] = 1;
    steps(&gm, &io, 30);
    EXPECT(io.tip == TIP_CRAFT + 1);
    /* Seen tips never come back; off, none shows. */
    io.tips_off = 1;
    steps(&gm, &io, 2);
    EXPECT(io.tip == 0 && (io.tips_seen & (1 << TIP_CRAFT)));
    io.tips_off = 0;
    io.tips_seen = (1 << TIPS) - 1;
    game_init(&gm);
    steps(&gm, &io, 60 * 40);
    EXPECT(io.tip == 0);
    time_lock = -1;
    memset(me->inventory, 0, sizeof me->inventory);
}

/* Auto-jump climbs a one-block step only when asked; the bag left on
 * fainting is shown with its distance and direction. */
static void test_auto_jump(void) {
    current = "auto-jump and the bag's way";
    static Game gm;
    static SharedIo io;
    flat_world(3);
    night_limit = 0;
    memset(&io, 0, sizeof io);
    game_init(&gm);
    reset_survivors();
    find_beacons();
    me->health = 10;
    io.tips_off = 1;
    /* A one-block step a little ahead (the player faces -z) and two blocks up further on. */
    for (int x = 15; x <= 25; x++)
        for (int z = 8; z <= 17; z++) world_put(x, 4, z, STONE);
    me->body = (Player){20.5f, 4, 20.5f, 0, 0, 0, 0};
    io.move_y = 1;
    steps(&gm, &io, 60);
    EXPECT(me->body.y < 4.5f && me->body.z > 17.9f); /* stopped by the step */
    io.auto_jump = 1;
    steps(&gm, &io, 60);
    EXPECT(me->body.y >= 4.99f && me->body.z < 17.5f); /* up and over */
    /* No climbing two blocks. */
    for (int x = 15; x <= 25; x++) { world_put(x, 5, 12, STONE); world_put(x, 6, 12, STONE); }
    steps(&gm, &io, 90);
    EXPECT(me->body.y < 5.5f && me->body.z > 12.9f);
    io.move_y = 0;
    io.auto_jump = 0;

    /* The bag: 30 blocks straight ahead, then behind on the right. */
    me->bag_here = 1;
    me->bag_x = me->body.x; me->bag_y = 5; me->bag_z = me->body.z - 30;
    steps(&gm, &io, 2);
    EXPECT(io.bag_shown && io.bag_distance == 30 && abs(io.bag_angle) <= 1);
    me->bag_x = me->body.x + 10; me->bag_z = me->body.z;
    steps(&gm, &io, 2);
    EXPECT(io.bag_angle >= 89 && io.bag_angle <= 91);
    me->bag_here = 0;
    memset(me->bag, 0, sizeof me->bag);
    steps(&gm, &io, 2);
    EXPECT(!io.bag_shown);
}

static void test_game(void) {
    current = "game";
    static Game gm;
    static SharedIo io;
    flat_world(3);
    world_chunks = 8;
    world_seed = 3;
    creative = 0;
    night_limit = 0; /* nothing attacks: this test is about the player */
    memset(&io, 0, sizeof io);
    game_init(&gm);
    int loaded = game_open_world(&gm, NULL, 0);
    game_place_player(&gm, loaded);
    gm.survival = 1;
    gm.day_seconds = 12;
    me->health = me->health;
    EXPECT(!loaded);
    EXPECT((goal_flags & GOAL_PLACED) && (goal_flags & GOAL_RUINS));
    EXPECT(!collides(gm.spawn_x, gm.spawn_y, gm.spawn_z) && collides(gm.spawn_x, gm.spawn_y - 1, gm.spawn_z));

    /* Standing still: on the ground at the start, well, and the screen is told. */
    float start_food = me->food, start_time = day_time;
    steps(&gm, &io, 120);
    EXPECT(gm.frames == 120);
    EXPECT(me->body.on_ground && fabsf(me->body.y - gm.spawn_y) < 0.01f);
    EXPECT(io.health_tenths == 100 && io.beacons == BEACONS && io.beacons_lit == 0);
    EXPECT(io.food_tenths > 0 && io.food_tenths <= 100);
    EXPECT(me->food < start_food);       /* hunger */
    EXPECT(day_time != start_time);  /* the day goes on */
    EXPECT(play_seconds > 1.9f && play_seconds < 2.1f);

    /* Walking moves the player; paused, nothing moves. */
    float x0 = me->body.x, z0 = me->body.z;
    io.move_y = 1;
    steps(&gm, &io, 90);
    float walked = sqrtf((me->body.x - x0) * (me->body.x - x0) + (me->body.z - z0) * (me->body.z - z0));
    EXPECT(walked > 1.0f && walked < 4.3f * 1.5f + 0.1f);
    io.paused = 1;
    x0 = me->body.x;
    float paused_time = day_time, paused_food = me->food;
    for (int i = 0; i < 30; i++) game_step(&gm, &io, 0);
    EXPECT(me->body.x == x0 && day_time == paused_time && me->food == paused_food);
    io.paused = 0;
    io.move_y = 0;
    steps(&gm, &io, 30);

    /* Looking down and breaking takes the block underfoot into the inventory. */
    io.look_pitch = -1.25f; /* straight down, from the starting pitch */
    steps(&gm, &io, 2);
    int hit[3], before[3];
    EXPECT(raycast(&me->body, hit, before));
    int under = block_at(hit[0], hit[1], hit[2]), tool;
    int blows = blows_for(under, &tool), drop = drop_for(under);
    EXPECT(blows > 0); /* the start is on grass, which a hand breaks */
    int had = me->inventory[drop];
    sounds_played = 0;
    for (int i = 0; i < blows; i++) {
        io.breaks++;
        steps(&gm, &io, 2);
    }
    EXPECT(block_at(hit[0], hit[1], hit[2]) == AIR);
    EXPECT(me->inventory[drop] == had + 1);
    EXPECT(sounds_played > 0);
    EXPECT(world_changed);
    EXPECT(slot_seen(this_dim, hit[0] / CHUNK, hit[2] / CHUNK)->dirty == 2); /* for whoever shows the world */

    /* Eating fills the player and uses the food up. */
    me->inventory[BERRIES] = 2;
    me->food = 5.0f;
    io.selected = palette_index(BERRIES);
    io.places++;
    steps(&gm, &io, 1);
    EXPECT(io.eats == 1 && me->inventory[BERRIES] == 1 && me->food > 5.9f && me->food < 6.01f);

    /* Starving wears the player down until they faint and wake at the start. */
    me->food = 0;
    me->warmth = 0;
    me->health = 0.3f;
    voices_played = 0;
    memset(me->inventory, 0, sizeof me->inventory);
    me->inventory[PLANKS] = 5;
    me->inventory[KNIFE] = 1;
    float fell_x = me->body.x, fell_z = me->body.z;
    for (int i = 0; i < 240 && !io.deaths; i++) steps(&gm, &io, 1);
    /* What was carried is left in a bag where the player fell; walking up to it takes it back. */
    EXPECT(me->bag_here && me->bag[PLANKS] == 5 && me->bag[KNIFE] == 1 && me->inventory[PLANKS] == 0);
    EXPECT(fabsf(me->bag_x - fell_x) < 0.5f && fabsf(me->bag_z - fell_z) < 0.5f);
    EXPECT(!take_bag(me->body.x + 40, me->body.y, me->body.z));
    EXPECT(take_bag(me->bag_x, me->bag_y, me->bag_z) && !me->bag_here && me->inventory[PLANKS] == 5 && me->inventory[KNIFE] == 1);
    EXPECT(io.deaths == 1);
    EXPECT(voices_played > 0);
    EXPECT(me->health == MAX_HEALTH && me->food >= 4.0f && me->warmth >= 6.0f); /* a little strength comes back */
    EXPECT(fabsf(me->body.x - gm.spawn_x) < 0.5f && fabsf(me->body.z - gm.spawn_z) < 0.5f);

    /* The game saved and opened again goes on where it was. */
    char path[1024];
    snprintf(path, sizeof path, "%s", tmp_path("game.hpbw"));
    uint32_t sum = world_sum();
    float px = me->body.x, py = me->body.y, saved_food = me->food;
    int berries = me->inventory[BERRIES];
    EXPECT(save_as(path, &me->body));
    flat_world(3);
    static Game again;
    game_init(&again);
    loaded = game_open_world(&again, path, 0);
    game_place_player(&again, loaded);
    EXPECT(loaded && world_sum() == sum);
    EXPECT(me->body.x == px && me->body.y == py && me->food == saved_food && me->inventory[BERRIES] == berries);
    EXPECT(again.spawn_x == gm.spawn_x && again.spawn_z == gm.spawn_z);
    night_limit = 10;
}

/* ---- Mods ------------------------------------------------------------- */

static void write_text(const char* path, const char* text) {
    FILE* f = fopen(path, "wb");
    if (!f) return;
    fputs(text, f);
    fclose(f);
}

/* Copies a mod's text files into the test's folder (its texture too). */
static void copy_file(const char* from, const char* to) {
    FILE* in = fopen(from, "rb");
    FILE* out = in ? fopen(to, "wb") : NULL;
    char buffer[4096];
    size_t n;
    while (out && (n = fread(buffer, 1, sizeof buffer, in)) > 0) fwrite(buffer, 1, n, out);
    if (in) fclose(in);
    if (out) fclose(out);
}

static char said[160];
static void remember_say(const char* text) { snprintf(said, sizeof said, "%s", text); }

static int hex_is(const uint8_t* bytes, size_t n, const char* hex) {
    char got[160] = "";
    for (size_t i = 0; i < n && i < 79; i++) snprintf(got + i * 2, 3, "%02x", bytes[i]);
    return strcmp(got, hex) == 0;
}

/* The password of a game: never kept, never sent, and only the right one gets in. */
static void test_password(void) {
    current = "password";
    uint8_t d[SECRET_HASH];
    /* SHA-256, HMAC and PBKDF2 against the published examples (FIPS 180-4, RFC 4231, and PBKDF2-HMAC-SHA256's usual ones). */
    sha256("abc", 3, d);
    EXPECT(hex_is(d, 32, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    sha256("", 0, d);
    EXPECT(hex_is(d, 32, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
    sha256("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 56, d);
    EXPECT(hex_is(d, 32, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
    static char many[1000];
    memset(many, 'a', sizeof many);
    Sha256 parts; /* the same in uneven pieces */
    sha256_start(&parts);
    for (size_t at = 0, step = 1; at < sizeof many; at += step, step = step * 3 % 97 + 1)
        sha256_add(&parts, many + at, at + step > sizeof many ? sizeof many - at : step);
    sha256_end(&parts, d);
    EXPECT(hex_is(d, 32, "41edece42d63e8d9bf515a9ba6932e1c20cbc9f5a5d134645adb5db1b9737ea3"));
    uint8_t key[131];
    memset(key, 0x0b, 20);
    hmac_sha256(key, 20, "Hi There", 8, NULL, 0, d);
    EXPECT(hex_is(d, 32, "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7"));
    hmac_sha256((const uint8_t*)"Jefe", 4, "what do ya want ", 16, "for nothing?", 12, d);
    EXPECT(hex_is(d, 32, "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843"));
    memset(key, 0xaa, sizeof key);
    hmac_sha256(key, sizeof key, "Test Using Larger Than Block-Size Key - Hash Key First", 54, NULL, 0, d);
    EXPECT(hex_is(d, 32, "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54"));
    pbkdf2_sha256("password", (const uint8_t*)"salt", 4, 1, d);
    EXPECT(hex_is(d, 32, "120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b"));
    pbkdf2_sha256("password", (const uint8_t*)"salt", 4, 2, d);
    EXPECT(hex_is(d, 32, "ae4d0c95af6b46d32d0adff928f06dd02a303f8ef3c251dfd6e2d85a95474c43"));
    pbkdf2_sha256("password", (const uint8_t*)"salt", 4, 4096, d);
    EXPECT(hex_is(d, 32, "c5e478d59288c841aa530db6845c4c8d962893a001ce4e11a4963873aa98134a"));

    /* What a host keeps is not the password, and differs each time it is set. */
    Secret kept, again, none;
    EXPECT(secret_set(&kept, "lanterna azul") && kept.set && kept.rounds == SECRET_ROUNDS);
    EXPECT(secret_set(&again, "lanterna azul") && memcmp(kept.salt, again.salt, SECRET_SALT) != 0);
    EXPECT(memcmp(kept.stored, again.stored, SECRET_HASH) != 0);
    EXPECT(secret_set(&none, "") && !none.set && secret_set(&none, NULL) && !none.set);
    char line[256];
    secret_write(&kept, line, sizeof line);
    EXPECT(!strstr(line, "lanterna") && strncmp(line, "wardlight-1 ", 12) == 0);
    Secret read;
    EXPECT(secret_read(&read, line) && read.set && read.rounds == kept.rounds);
    EXPECT(memcmp(read.salt, kept.salt, SECRET_SALT) == 0 && memcmp(read.stored, kept.stored, SECRET_HASH) == 0);
    EXPECT(!secret_read(&read, "") && !read.set && !secret_read(&read, "wardlight-1 60000 abc def\n"));
    EXPECT(!secret_read(&read, "wardlight-2 60000 00112233445566778899aabbccddeeff 00\n"));
    line[20] = 'g'; /* not a hex digit, in the salt */
    EXPECT(!secret_read(&read, line) && !read.set);

    /* The right password proves itself for this one time and this player; nothing else does. */
    uint8_t host_nonce[SECRET_NONCE], other_nonce[SECRET_NONCE], client_nonce[SECRET_NONCE], proof[SECRET_HASH];
    EXPECT(secret_random(host_nonce, sizeof host_nonce) && secret_random(other_nonce, sizeof other_nonce));
    EXPECT(secret_random(client_nonce, sizeof client_nonce) && memcmp(host_nonce, other_nonce, SECRET_NONCE) != 0);
    secret_prove("lanterna azul", kept.salt, kept.rounds, host_nonce, client_nonce, 77, proof);
    EXPECT(secret_check(&kept, host_nonce, client_nonce, 77, proof));
    EXPECT(!secret_check(&kept, other_nonce, client_nonce, 77, proof)); /* overheard, and tried another time */
    EXPECT(!secret_check(&kept, host_nonce, client_nonce, 78, proof));  /* or by another player */
    EXPECT(!secret_check(&again, host_nonce, client_nonce, 77, proof)); /* or after the password was set again */
    EXPECT(!secret_check(&none, host_nonce, client_nonce, 77, proof));
    proof[5] ^= 1;
    EXPECT(!secret_check(&kept, host_nonce, client_nonce, 77, proof));
    secret_prove("lanterna azuI", kept.salt, kept.rounds, host_nonce, client_nonce, 77, proof);
    EXPECT(!secret_check(&kept, host_nonce, client_nonce, 77, proof));
    secret_prove("", kept.salt, kept.rounds, host_nonce, client_nonce, 77, proof);
    EXPECT(!secret_check(&kept, host_nonce, client_nonce, 77, proof));
    /* Knowing what the host keeps is not enough to get in: the stored key is not the proof's key. */
    uint8_t signature[SECRET_HASH];
    secret_signature(kept.stored, host_nonce, client_nonce, 77, signature);
    for (int i = 0; i < SECRET_HASH; i++) proof[i] = kept.stored[i] ^ signature[i];
    EXPECT(!secret_check(&kept, host_nonce, client_nonce, 77, proof));

    /* A host's password: too long is refused, and wrong ones from an address are counted. */
    char too_long[SECRET_MAX_PASSWORD + 2];
    memset(too_long, 'x', sizeof too_long - 1);
    too_long[sizeof too_long - 1] = 0;
    EXPECT(!net_host_password(too_long) && net_host_password("abc") && host.secret.set);
    EXPECT(net_host_password("") && !host.secret.set);
    EXPECT(!host_wrong("10.0.0.9", 0));
    WrongFrom* w = host_wrong("10.0.0.9", 1);
    EXPECT(w && host_wrong("10.0.0.9", 0) == w && host_wrong("10.0.0.8", 1) != w);
    memset(host.wrong, 0, sizeof host.wrong);
}

/* What players write to each other and the markers they leave. */
static void test_chat(void) {
    current = "chat";
    /* A line is cleaned: whole letters, printable, trimmed, never past its room. */
    char a[CHAT_TEXT] = "  ol\xC3\xA1, vem c\xC3\xA1  ";
    EXPECT(chat_clean(a, sizeof a) == 13 && strcmp(a, "ol\xC3\xA1, vem c\xC3\xA1") == 0);
    char b[CHAT_TEXT] = "a\nb\tc\x7f\x01" "d";
    EXPECT(chat_clean(b, sizeof b) == 4 && strcmp(b, "abcd") == 0);
    char c[CHAT_TEXT] = "x\xC3" "y\xE2\x82" "z\xFF\x80w\xC3"; /* letters cut short, bytes that start nothing */
    EXPECT(chat_clean(c, sizeof c) == 4 && strcmp(c, "xyzw") == 0);
    char d[CHAT_TEXT] = "a\xC0\x80" "b\xED\xA0\x80" "c\xE2\x80\xAE" "d\xC2\x85" "e"; /* a hidden zero, half a pair, a turn-around mark, a control */
    EXPECT(chat_clean(d, sizeof d) == 5 && strcmp(d, "abcde") == 0);
    char e[CHAT_TEXT] = "   ";
    EXPECT(chat_clean(e, sizeof e) == 0 && e[0] == 0);
    char full[CHAT_TEXT + 8];
    memset(full, 'x', sizeof full);
    EXPECT(chat_clean(full, CHAT_TEXT) == CHAT_TEXT - 1 && full[CHAT_TEXT - 1] == 0); /* no ending zero given: it gets one */
    char cut[8] = {'a', 'b', 'c', 'd', 'e', 'f', '\xC3', '\xA1'}; /* a letter half out of the room: it goes whole */
    EXPECT(chat_clean(cut, sizeof cut) == 6 && strcmp(cut, "abcdef") == 0);
    for (int round = 0; round < 300; round++) { /* any bytes at all come out as a clean line */
        char noise[CHAT_TEXT];
        for (size_t i = 0; i < sizeof noise; i++) noise[i] = (char)hash3((int)i, round, 91);
        size_t n = chat_clean(noise, sizeof noise);
        int ok = n < sizeof noise && noise[n] == 0 && strlen(noise) == n;
        for (size_t i = 0; i < n; i++) ok = ok && (unsigned char)noise[i] >= 32 && noise[i] != 127;
        char twice[CHAT_TEXT];
        memcpy(twice, noise, sizeof twice);
        ok = ok && chat_clean(twice, sizeof twice) == n && memcmp(twice, noise, n + 1) == 0;
        EXPECT(ok);
    }

    /* What a host says a player said: only who, what kind and where there can be. */
    NetSaid said = {2, SAY_TEXT, 0, 0, 0, "Ana", "oi"};
    EXPECT(net_said_fits(&said));
    NetSaid bad = said;
    bad.seat = MAX_PLAYERS;
    EXPECT(!net_said_fits(&bad));
    bad = said; bad.seat = -2;
    EXPECT(!net_said_fits(&bad));
    bad = said; bad.kind = SAY_KINDS;
    EXPECT(!net_said_fits(&bad));
    bad = said; bad.x = NAN;
    EXPECT(!net_said_fits(&bad));
    bad = said; bad.z = 1e9f;
    EXPECT(!net_said_fits(&bad));
    bad = said; memset(bad.text, 7, sizeof bad.text); /* nothing printable, no ending zero */
    EXPECT(!net_said_fits(&bad));
    bad = said; memset(bad.name, 'n', sizeof bad.name); memset(bad.text, 't', sizeof bad.text);
    EXPECT(net_said_fits(&bad) && strlen(bad.name) == PLAYER_NAME - 1 && strlen(bad.text) == CHAT_TEXT - 1);
    said.seat = -1; /* the server itself */
    EXPECT(net_said_fits(&said));

    /* The log keeps the last few lines and lets them grow old; a marker lasts a while. */
    chat_reset();
    for (int i = 0; i < CHAT_LINES + 3; i++) {
        NetSaid line = {1, SAY_TEXT, 0, 0, 0, "Bia", ""};
        snprintf(line.text, sizeof line.text, "line %d", i);
        chat_take(&line);
    }
    EXPECT(chat_count == CHAT_LINES && strcmp(chat_log[0].said.text, "line 3") == 0);
    EXPECT(strcmp(chat_log[CHAT_LINES - 1].said.text, "line 8") == 0);
    chat_tick(CHAT_SECONDS - 1);
    NetSaid late = {1, SAY_TEXT, 0, 0, 0, "Bia", "late"};
    chat_take(&late);
    EXPECT(chat_count == CHAT_LINES);
    chat_tick(2);
    EXPECT(chat_count == 1 && strcmp(chat_log[0].said.text, "late") == 0);
    NetSaid mark = {3, SAY_DANGER, 10, 20, 30, "Caco", ""};
    chat_take(&mark);
    EXPECT(chat_count == 1 && chat_marks[3].kind == SAY_DANGER && chat_marks[3].x == 10 && strcmp(chat_marks[3].name, "Caco") == 0);
    mark.kind = SAY_COME; /* a new one takes the old one's place */
    chat_take(&mark);
    EXPECT(chat_marks[3].kind == SAY_COME);
    chat_tick(MARK_SECONDS - 1);
    EXPECT(chat_marks[3].kind == SAY_COME);
    chat_tick(2);
    EXPECT(chat_marks[3].kind == 0 && chat_count == 0);

    /* At the host: words are cleaned and told; a marker stands where the player looks. */
    static Game gm;
    game_init(&gm);
    seats[0].body = (Player){10, 5, 10, 0, 0, 0, 0}; /* looking towards -z */
    snprintf(seats[0].name, sizeof seats[0].name, "Ana");
    chat_reset();
    EXPECT(host_say(&seats[0], seats[0].name, SAY_TEXT, "  oi\n ") && chat_count == 1 && strcmp(chat_log[0].said.text, "oi") == 0);
    EXPECT(chat_log[0].said.seat == 0 && strcmp(chat_log[0].said.name, "Ana") == 0);
    EXPECT(!host_say(&seats[0], seats[0].name, SAY_TEXT, " \n ") && !host_say(&seats[0], seats[0].name, SAY_KINDS, "x"));
    EXPECT(!host_say(&seats[0], seats[0].name, -1, "x") && chat_count == 1);
    EXPECT(host_say(&seats[0], seats[0].name, SAY_HERE, "ignored") && chat_marks[0].kind == SAY_HERE);
    EXPECT(fabsf(chat_marks[0].x - 10) < 0.01f && fabsf(chat_marks[0].z - 4) < 0.01f && fabsf(chat_marks[0].y - 6.6f) < 0.01f);
    EXPECT(host_say(&seats[0], seats[0].name, SAY_COME, NULL) && fabsf(chat_marks[0].z - 10) < 0.01f); /* come: where they stand */
    EXPECT(host_say(NULL, "", SAY_TEXT, "the server speaks") && chat_log[chat_count - 1].said.seat == -1);
    EXPECT(!host_say(NULL, "", SAY_HERE, "") && chat_count == 2);

    /* A client that writes too fast: a few at once, then one a second. */
    static NetClient fast;
    memset(&fast, 0, sizeof fast);
    fast.seat = &seats[0];
    NetSay say = {SAY_TEXT, "again"};
    chat_reset();
    int taken = 0;
    for (int i = 0; i < 50; i++) {
        int before = chat_count;
        chat_count = 0;
        host_said(&fast, (const uint8_t*)&say);
        taken += chat_count;
        chat_count = before;
    }
    EXPECT(taken == CHAT_BURST);
    fast.say_at -= 2500; /* two and a half seconds later: two more */
    taken = 0;
    for (int i = 0; i < 10; i++) {
        chat_count = 0;
        host_said(&fast, (const uint8_t*)&say);
        taken += chat_count;
    }
    EXPECT(taken == 2);
    chat_reset();
    game_init(&gm);
}

/* The chunk messages that have reached peer since the last call: where
 * each is, in the order they came, into at (room for [most]); how many
 * MSG_WORLD came with them in *worlds. Each chunk's bytes must be the
 * column of place d as it is now. Returns how many chunks, or -1 when one
 * was not that. */
static int chunks_arrived(NetConn* peer, int d, int (*at)[2], int most, int* worlds) {
    static Column got;
    int type, count = 0, ok = 1;
    const uint8_t* payload;
    size_t n;
    *worlds = 0;
    conn_fill(peer);
    while (conn_next(peer, &type, &payload, &n)) {
        if (type == MSG_WORLD) (*worlds)++;
        if (type != MSG_CHUNK) continue;
        uint16_t where[2];
        memcpy(where, payload, sizeof where);
        ok = ok && n > 4 && where[0] < dims[d].chunks && where[1] < dims[d].chunks && decode_column(payload + 4, n - 4, &got) &&
             columns_same(&got, column_peek(&dims[d], where[0], where[1]));
        if (count < most) { at[count][0] = where[0]; at[count][1] = where[1]; }
        count++;
    }
    return ok ? count : -1;
}

/* Each player is sent the chunks near them and no others: the nearest
 * first, a few at each step; one that changes is sent again to whoever
 * has it and is near, and waits for whoever is far. */
/* A client sends only what changed of what it asks for: a frame where only
 * the movement's number goes up is a few bytes, not the whole SharedIo. */
static void test_input_delta(void) {
    current = "a client's input";
    static SharedIo was, now, host_io;
    static uint8_t sent[IO_SIZE], packed[IO_SIZE], host_has[IO_SIZE], delta[IO_SIZE + IO_SIZE / 16384 + 16];
    size_t app = io_app_bytes();
    EXPECT(app > 64 && app < IO_SIZE);
    memset(&was, 0, sizeof was);
    memset(sent, 0, sizeof sent);
    memset(host_has, 0, sizeof host_has);
    memset(&host_io, 0, sizeof host_io);
    /* The first one: everything it asks for, from nothing. */
    now = was;
    now.move_x = 0.5f;
    now.view_distance = 64;
    now.move_seq = 1;
    now.breaks = 3;
    now.health_tenths = 77; /* the rules' field, not the app's: not sent */
    io_app_pack(&now, packed);
    size_t first = net_encode_delta(sent, packed, app, delta);
    EXPECT(net_decode_delta(host_has, app, delta, first));
    SharedIo from = host_io;
    io_app_unpack(&from, host_has);
    net_take_input(&host_io, &from);
    EXPECT(host_io.move_x == 0.5f && host_io.view_distance == 64 && host_io.move_seq == 1 && host_io.breaks == 3 && host_io.health_tenths == 0);
    /* The next frame: only move_seq is new. */
    now.move_seq = 2;
    io_app_pack(&now, packed);
    EXPECT(memcmp(packed, sent, app) != 0);
    size_t next = net_encode_delta(sent, packed, app, delta);
    printf("blocks: an input from nothing takes %zu bytes, the next frame's %zu (the whole SharedIo: %d)\n", first, next, IO_SIZE);
    EXPECT(next <= 16 && next < first);
    EXPECT(net_decode_delta(host_has, app, delta, next));
    io_app_unpack(&from, host_has);
    net_take_input(&host_io, &from);
    EXPECT(host_io.move_seq == 2 && host_io.move_x == 0.5f && host_io.breaks == 3);
    /* Nothing changed: nothing to send. */
    io_app_pack(&now, packed);
    EXPECT(memcmp(packed, sent, app) == 0);
    /* What the host does not take: a delta longer than the bytes, cut short, or nonsense numbers (mended as before). */
    static uint8_t junk[IO_SIZE + 8];
    uint16_t head[2] = {0, (uint16_t)(app + 1)};
    memcpy(junk, head, sizeof head);
    EXPECT(!net_decode_delta(host_has, app, junk, sizeof head + app + 1));
    EXPECT(!net_decode_delta(host_has, app, delta, next - 1));
    now.move_x = 1e30f;
    io_app_pack(&now, packed);
    next = net_encode_delta(sent, packed, app, delta);
    EXPECT(net_decode_delta(host_has, app, delta, next));
    io_app_unpack(&from, host_has);
    net_take_input(&host_io, &from);
    EXPECT(host_io.move_x == 0);
}

/* A player never sees themselves as another (their body, their name), and
 * two players named alike are told apart when the second joins. */
static void test_names_apart(void) {
    current = "one's own name";
    static Game gm;
    static SharedIo io_a, io_b;
    flat_world(2);
    shared_world = 1;
    game_init(&gm);
    reset_known_players();
    Seat* a = game_join(&gm, 91, "Zé", &io_a);
    Seat* b = game_join(&gm, 92, "Bia", &io_b);
    EXPECT(a && b);
    if (!a || !b) return;
    EXPECT(seat_shown_to(b, a) && seat_shown_to(a, b) && !seat_shown_to(a, a));
    b->id = a->id; /* a host's word that another seat is this player: still not shown */
    EXPECT(!seat_shown_to(b, a));
    b->id = 92;
    b->dim = 1;
    EXPECT(!seat_shown_to(b, a)); /* somewhere else */
    b->dim = 0;
    b->used = 0;
    EXPECT(!seat_shown_to(b, a));
    b->used = 1;
    char name[PLAYER_NAME] = "Zé";
    seat_name_unique(name, sizeof name, NULL);
    EXPECT(!strcmp(name, "Zé 2"));
    snprintf(b->name, sizeof b->name, "Zé 2");
    snprintf(name, sizeof name, "Zé");
    seat_name_unique(name, sizeof name, NULL);
    EXPECT(!strcmp(name, "Zé 3"));
    snprintf(name, sizeof name, "Ana");
    seat_name_unique(name, sizeof name, NULL);
    EXPECT(!strcmp(name, "Ana")); /* nobody has it: as it is */
    char longest[PLAYER_NAME];
    memset(longest, 'x', PLAYER_NAME - 1);
    longest[PLAYER_NAME - 1] = 0;
    memcpy(a->name, longest, PLAYER_NAME);
    seat_name_unique(longest, sizeof longest, NULL);
    EXPECT(strlen(longest) == PLAYER_NAME - 1 && !strcmp(longest + PLAYER_NAME - 3, " 2") && strcmp(longest, a->name) != 0);
    snprintf(name, sizeof name, "Zé 2");
    seat_name_unique(name, sizeof name, b); /* one's own seat does not count */
    EXPECT(!strcmp(name, "Zé 2"));
    shared_world = 0;
    reset_known_players();
}

/* What a host gathers for client c: everyone's records, c's own seat, the rest. */
static void gather_for(uint8_t* now, NetClient* c) {
    net_people_make();
    net_you_are(c->seat);
    net_gather(now, &c->io);
}

/* A player still taking the states before (a slow way there, a phone in a
 * pocket) is not sent a new one on top: it waits for the next, which says
 * everything since the last that went. */
static void test_held_back(void) {
    current = "a state held back for whoever is behind";
    static Game gm;
    int sv[2];
    EXPECT(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
    flat_world(2);
    shared_world = 1;
    game_init(&gm);
    game_share(&gm);
    reset_known_players();
    EXPECT(net_host_start(&gm, 0));
    NetClient* c = &host.clients[0];
    NetConn peer;
    conn_open(&c->conn, sv[0]);
    conn_open(&peer, sv[1]);
    c->io.magic = IO_MAGIC;
    c->seat = game_join(&gm, 77, "Bia", &c->io);
    c->sent = calloc(1, net_state_size);
    uint8_t* kept = malloc(net_state_size);
    EXPECT(c->seat && c->sent && kept);
    if (!c->seat || !c->sent || !kept) return;
    c->dim = c->seat->dim;
    c->born = dims[c->dim].born;
    memset(c->has, 1, sizeof c->has); /* it has its chunks: only states go */
    c->ping_at = now_ms();
    net_host_send(&gm);
    EXPECT(c->conn.out.len == 0); /* the first state went */
    /* Two megabytes still waiting to go: the next state is held back, and
     * what the host counts as sent stays as it was. */
    static uint8_t junk[2u << 20];
    EXPECT(buf_put(&c->conn.out, junk, sizeof junk));
    memcpy(kept, c->sent, net_state_size);
    long held = host.held_back;
    c->seat->body.x += 3;
    net_host_send(&gm);
    EXPECT(host.held_back == held + 1 && !memcmp(kept, c->sent, net_state_size) && c->conn.open);
    /* Once it has gone, the next state goes, with what changed meanwhile. */
    c->conn.out.len = c->conn.out_sent = 0;
    net_host_send(&gm);
    EXPECT(host.held_back == held + 1 && memcmp(kept, c->sent, net_state_size) != 0);
    free(kept);
    net_host_stop(&gm);
    conn_close(&peer);
    shared_world = 0;
    reset_known_players();
    game_init(&gm);
    flat_world(3);
}

/* A w x h PNG of one colour (up to 128 x 128), with no compression: for
 * the texture packs' reader, which reads only PNGs. */
static uint32_t png_crc(const uint8_t* p, size_t n, uint32_t c) {
    c = ~c;
    for (size_t i = 0; i < n; i++) {
        c ^= p[i];
        for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
    }
    return ~c;
}
static void png_chunk(FILE* f, const char* type, const uint8_t* data, uint32_t n) {
    uint8_t len[4] = {(uint8_t)(n >> 24), (uint8_t)(n >> 16), (uint8_t)(n >> 8), (uint8_t)n};
    fwrite(len, 1, 4, f);
    fwrite(type, 1, 4, f);
    if (n) fwrite(data, 1, n, f);
    uint32_t c = png_crc((const uint8_t*)type, 4, 0);
    c = png_crc(data, n, c);
    uint8_t crc[4] = {(uint8_t)(c >> 24), (uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c};
    fwrite(crc, 1, 4, f);
}
static void png_write(const char* path, int w, int h, uint32_t rgba) {
    FILE* f = fopen(path, "wb");
    if (!f) return;
    fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
    uint8_t ihdr[13] = {0, 0, 0, (uint8_t)w, 0, 0, 0, (uint8_t)h, 8, 6, 0, 0, 0};
    png_chunk(f, "IHDR", ihdr, 13);
    static uint8_t raw[128 * (1 + 128 * 4)], z[sizeof raw + 64];
    size_t n = 0;
    for (int y = 0; y < h; y++) {
        raw[n++] = 0;
        for (int x = 0; x < w; x++, n += 4) raw[n] = (uint8_t)(rgba >> 24), raw[n + 1] = (uint8_t)(rgba >> 16), raw[n + 2] = (uint8_t)(rgba >> 8), raw[n + 3] = (uint8_t)rgba;
    }
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < n; i++) a = (a + raw[i]) % 65521, b = (b + a) % 65521;
    size_t k = 0;
    z[k++] = 0x78, z[k++] = 0x01;
    for (size_t at = 0; at < n;) { /* stored blocks of at most 65535 bytes */
        size_t part = n - at > 65535 ? 65535 : n - at;
        z[k++] = at + part == n;
        z[k++] = (uint8_t)part, z[k++] = (uint8_t)(part >> 8), z[k++] = (uint8_t)~part, z[k++] = (uint8_t)(~part >> 8);
        memcpy(z + k, raw + at, part);
        k += part;
        at += part;
    }
    uint32_t ad = b << 16 | a;
    z[k++] = (uint8_t)(ad >> 24), z[k++] = (uint8_t)(ad >> 16), z[k++] = (uint8_t)(ad >> 8), z[k++] = (uint8_t)ad;
    png_chunk(f, "IDAT", z, (uint32_t)k);
    png_chunk(f, "IEND", NULL, 0);
    fclose(f);
}

static char packs_save[1300]; /* the world whose packs the texture pack tests read */

/* A world's texture packs (texpacks.c, the Arte session's table): a name
 * for every layer packs replace, none twice; read from their folders with
 * the resolution pack.txt says, only PNGs of that size; a table read at
 * its own width or made smaller. */
static void test_texpacks_read(void) {
    current = "texture packs read from a world's folder, at their resolution";
    for (int l = 0; l < LAYERS; l++) {
        if (!texture_names[l].name) continue;
        EXPECT(strlen(texture_names[l].name) < NET_PACK_NAME && texture_layer(texture_names[l].name) == l);
        for (int m = 0; m < l; m++)
            if (texture_names[m].name) EXPECT(strcmp(texture_names[l].name, texture_names[m].name) != 0);
    }
    EXPECT(texture_layer("lava") == -1 && texture_layer("") == -1);
    char dir[1400], path[1600];
    snprintf(packs_save, sizeof packs_save, "%s/packs.hpbw", tmp_dir);
    snprintf(dir, sizeof dir, "%s.textures", packs_save);
    mkdir(dir, 0755);
    const char* folders[] = {"a_plain", "b_dark", "c_big", "d_odd"};
    for (int i = 0; i < 4; i++) {
        snprintf(path, sizeof path, "%s/%s", dir, folders[i]);
        mkdir(path, 0755);
    }
    struct {
        const char* file;
        int size;
        uint32_t rgba;
    } pictures[] = {
        {"a_plain/planks.png", 16, 0xC0A070FF}, {"b_dark/stone.png", 32, 0x202020FF}, {"b_dark/water.png", 32, 0x0000FF80},
        {"b_dark/dirt.png", 16, 0x553311FF}, /* not the pack's 32: left out */
        {"b_dark/lava.png", 32, 0xFF0000FF},  /* no such layer: never read */
        {"c_big/stone.png", 128, 0x101010FF}, {"c_big/dirt.png", 128, 0x302010FF}, {"c_big/sand.png", 128, 0xE0D0A0FF},
        {"d_odd/stone.png", 24, 0x808080FF},
    };
    for (size_t i = 0; i < sizeof pictures / sizeof pictures[0]; i++) {
        snprintf(path, sizeof path, "%s/%s", dir, pictures[i].file);
        png_write(path, pictures[i].size, pictures[i].size, pictures[i].rgba);
    }
    const char* about[][2] = {{"b_dark", "name = Dark stone\nauthor = Bia\nresolution = 32\n"},
                              {"c_big", "name = Big\nresolution = 128\n"},
                              {"d_odd", "name = Odd\nresolution = 24\n"}}; /* not a resolution a pack may have: 16, and its 24 is left out */
    for (int i = 0; i < 3; i++) {
        snprintf(path, sizeof path, "%s/%s/pack.txt", dir, about[i][0]);
        FILE* f = fopen(path, "w");
        if (f) fputs(about[i][1], f), fclose(f);
    }
    unsetenv("WARDLIGHT_TEXTURES");
    texture_packs_find(packs_save);
    EXPECT(texture_pack_count == 4);
    EXPECT(!strcmp(texture_packs[0].name, "a_plain") && texture_packs[0].resolution == 16 && texture_packs[0].textures == 1);
    EXPECT(!strcmp(texture_packs[1].name, "Dark stone") && !strcmp(texture_packs[1].author, "Bia") && texture_packs[1].resolution == 32 &&
           texture_packs[1].textures == 2);
    EXPECT(texture_packs[2].resolution == 128 && texture_packs[2].textures == 3);
    EXPECT(!strcmp(texture_packs[3].name, "Odd") && texture_packs[3].resolution == 16 && texture_packs[3].textures == 0);
    static TextureTable t;
    texture_table_read(&t, 2, PACK_RESOLUTION_MOST);
    EXPECT(t.resolution == 32 && t.count == 2 && !strcmp(t.pack, "Dark stone"));
    int stone = 0, water = 0;
    for (int i = 0; i < t.count; i++) {
        stone += !strcmp(t.tex[i].name, "stone") && t.tex[i].px[0] == 0x20 && t.tex[i].px[32 * 32 * 4 - 1] == 0xFF;
        water += !strcmp(t.tex[i].name, "water") && t.tex[i].px[2] == 0xFF && t.tex[i].px[3] == 0x80;
    }
    EXPECT(stone == 1 && water == 1);
    texture_table_read(&t, 3, 32); /* a screen that shows 32 at most: 128 made smaller to it */
    EXPECT(t.resolution == 32 && t.count == 3 && t.tex[0].px[0] == 0x30);
    texture_table_free(&t);
    EXPECT(t.count == 0);
    /* Made smaller, each pixel the mean of the square it covers. */
    const uint8_t two[2 * 2 * 4] = {0, 0, 0, 255, 100, 0, 0, 255, 0, 200, 0, 255, 100, 200, 40, 255};
    uint8_t one[4];
    texture_reduce(two, 2, one, 1);
    EXPECT(one[0] == 50 && one[1] == 100 && one[2] == 10 && one[3] == 255);
    /* A clear pixel beside green does not darken it: the colour by alpha, the alpha the mean. */
    const uint8_t edge[2 * 2 * 4] = {0, 0, 0, 0, 0, 200, 0, 255, 0, 0, 0, 0, 0, 200, 0, 255};
    texture_reduce(edge, 2, one, 1);
    EXPECT(one[0] == 0 && one[1] == 200 && one[2] == 0 && one[3] == 128);
}

/* What the host sent so far, taken in by the client. */
static void texpacks_deliver(NetClient* c, SharedIo* io) {
    conn_flush(&c->conn);
    for (int k = 0; k < 20; k++) {
        conn_fill(&client.conn);
        if (client.conn.in.len > client.conn.in_read) break;
        usleep(1000);
    }
    client_read(io);
}

/* What the client asked, taken in by the host. */
static void texpacks_ask(Game* gm) {
    conn_flush(&client.conn);
    usleep(2000);
    net_host_receive(gm);
}

/* The whole pack going to client c, a step's worth at a time. */
static int texpacks_trickle(NetClient* c) {
    int steps = 0;
    for (; c->pack_sending && steps < 1000; steps++) host_pack_trickle(c);
    return steps;
}

/* Playing together: whoever joins is told the world's packs, chooses one
 * (or the game's textures) and is sent only that one, no wider than its
 * screen shows, a step's worth of bytes at a time; the choice is kept for
 * that server; a host may lock one for everyone; what does not fit is
 * refused (a picture of another size, more than listed, wider than
 * agreed), a picture of a layer this game has not, or given twice, is left
 * out, and the game goes on. */
static void test_texpacks_together(void) {
    current = "texture packs chosen in a game played together";
    static Game gm;
    static SharedIo io;
    int sv[2];
    EXPECT(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
    flat_world(2);
    shared_world = 1;
    game_init(&gm);
    game_share(&gm);
    reset_known_players();
    texture_packs_find(packs_save);
    EXPECT(texture_pack_count == 4);
    EXPECT(net_host_start(&gm, 0));
    NetClient* c = &host.clients[0];
    conn_open(&c->conn, sv[0]);
    c->io.magic = IO_MAGIC;
    c->seat = game_join(&gm, 78, "Caio", &c->io);
    c->sent = calloc(1, net_state_size);
    memset(&client, 0, sizeof client);
    conn_open(&client.conn, sv[1]);
    client.open = 1;
    client.state = malloc(1);
    net_pack_forget();
    char kept_path[1400];
    snprintf(kept_path, sizeof kept_path, "%s/server-packs.txt", tmp_dir);
    setenv("WARDLIGHT_SERVER_PACKS", kept_path, 1);
    snprintf(net_pack.server, sizeof net_pack.server, "10.0.0.7:24910");
    io.graphics_quality = 0; /* light: 16 wide at most */
    EXPECT(c->seat && c->sent);
    if (!c->seat || !c->sent) return;
    /* The list: names, authors, how many and how wide, never a picture; the
     * client answers with how wide its screen shows (nothing kept yet). */
    host_packs_list(c);
    texpacks_deliver(c, &io);
    EXPECT(net_pack.count == 4 && !net_pack.locked && !strcmp(net_pack.list[1].name, "Dark stone") && net_pack.list[1].textures == 2 &&
           net_pack.list[1].resolution == 32 && net_pack.most_told == 16 && !client.error);
    texpacks_ask(&gm);
    EXPECT(c->pack_most == 16 && !c->pack_sending);
    texpacks_deliver(c, &io);
    EXPECT(!net_pack.shown && texture_table.count == 0);
    uint8_t view[PACKS_VIEW_SIZE];
    EXPECT(net_packs_view(view) == PACKS_VIEW_HEAD + 4 * 100 && view[0] == 2 && view[1] == 4 && view[5] == 2 &&
           !strcmp((char*)view + PACKS_VIEW_HEAD + 100, "Dark stone"));
    /* Choosing the 32-wide pack on a light screen: it comes 16 wide, only its two pictures. */
    net_pack_ask(1, 16, 1);
    texpacks_ask(&gm);
    EXPECT(c->pack_sending == 2 && c->pack_res == 16 && c->conn.open);
    texpacks_trickle(c);
    texpacks_deliver(c, &io);
    EXPECT(net_pack.shown == 2 && texture_table.count == 2 && texture_table.resolution == 16 && !client.error);
    int stone = 0;
    for (int i = 0; i < texture_table.count; i++) stone += !strcmp(texture_table.tex[i].name, "stone") && texture_table.tex[i].px[0] == 0x20;
    EXPECT(stone == 1 && texture_layer("stone") >= 0);
    /* Kept for this server: a later game there asks for it on its own. */
    char kept[48];
    EXPECT(net_pack_kept("10.0.0.7:24910", kept, sizeof kept) && !strcmp(kept, "Dark stone") && !net_pack_kept("10.0.0.8:1", kept, sizeof kept));
    /* The screen goes fine: asked again, now as wide as the pack (32). */
    io.graphics_quality = 2;
    net_packs_choose(&io);
    texpacks_ask(&gm);
    EXPECT(c->pack_most == PACK_RESOLUTION_MOST && c->pack_res == 32);
    texpacks_trickle(c);
    texpacks_deliver(c, &io);
    EXPECT(net_pack.shown == 2 && texture_table.resolution == 32 && texture_table.count == 2);
    /* A 128-wide pack goes a picture a step (64 KB each, more than a step's
     * bytes), and only while what waits is little. */
    net_pack_ask(2, PACK_RESOLUTION_MOST, 1);
    texpacks_ask(&gm);
    EXPECT(c->pack_res == 128);
    host_pack_trickle(c);
    EXPECT(c->pack_next == 1);
    texpacks_deliver(c, &io); /* the start and the first picture go */
    EXPECT(net_pack.coming == 3 && net_pack.got == 1 && net_pack.resolution == 128);
    static uint8_t junk[NET_STATE_BACKLOG];
    EXPECT(buf_put(&c->conn.out, junk, sizeof junk));
    host_pack_trickle(c);
    EXPECT(c->pack_next == 1); /* held while the client takes what waits */
    c->conn.out.len = c->conn.out_sent = 0; /* the junk never goes */
    net_pack_ask(-1, PACK_RESOLUTION_MOST, 1); /* the game's own textures, again kept */
    texpacks_ask(&gm);
    texpacks_deliver(c, &io);
    EXPECT(!net_pack.shown && texture_table.count == 0 && !c->pack_sending);
    EXPECT(net_pack_kept("10.0.0.7:24910", kept, sizeof kept) && !kept[0]);
    net_pack_ask(1, 16, 1);
    texpacks_ask(&gm);
    texpacks_trickle(c);
    texpacks_deliver(c, &io);
    /* A new game on the same server: the kept choice is asked for at once. */
    net_pack.listed = 0;
    net_pack.asked = 0;
    host_packs_list(c);
    texpacks_deliver(c, &io);
    EXPECT(net_pack.asked == 2);
    texpacks_ask(&gm);
    texpacks_trickle(c);
    texpacks_deliver(c, &io);
    /* The host locks the first for everyone: told, and sent it unasked; a
     * choice after that changes nothing. */
    net_host_pack(0, 1);
    texpacks_trickle(c);
    texpacks_deliver(c, &io);
    EXPECT(net_pack.locked == 1 && net_pack.shown == 1 && texture_table.count == 1 && !strcmp(texture_table.tex[0].name, "planks"));
    net_pack_ask(1, 16, 1);
    texpacks_ask(&gm);
    EXPECT(!c->pack_sending && c->conn.open && net_pack.shown == 1);
    net_host_pack(-1, 0);
    texpacks_deliver(c, &io);
    EXPECT(!net_pack.locked && net_pack.shown == 1); /* free again: what it shows stays until it chooses */
    /* Forged packs. */
    net_pack.most_told = 16;
    uint8_t msg[NET_PACK_NAME + 32 * 32 * 4];
    memset(msg, 0, sizeof msg);
    NetPackBegin wide = {1, 2, 32}; /* wider than this screen asked */
    conn_send(&c->conn, MSG_PACK, &wide, sizeof wide);
    texpacks_deliver(c, &io);
    EXPECT(!net_pack.shown && net_pack.refused && !net_pack.coming && texture_table.count == 0);
    NetPackBegin b = {1, 2, 16};
    snprintf((char*)msg, NET_PACK_NAME, "stone");
    conn_send(&c->conn, MSG_PACK, &b, sizeof b);
    conn_send(&c->conn, MSG_PACK_TEXTURE, msg, NET_PACK_NAME + 16 * 16 * 4 - 4); /* the wrong size */
    texpacks_deliver(c, &io);
    EXPECT(!net_pack.shown && net_pack.refused && texture_table.count == 0);
    NetPackBegin too_many = {1, 3, 16}; /* more than the list said it has */
    conn_send(&c->conn, MSG_PACK, &too_many, sizeof too_many);
    texpacks_deliver(c, &io);
    EXPECT(!net_pack.shown && net_pack.refused);
    NetPackBegin unlisted = {7, 1, 16}; /* a pack the list has not */
    conn_send(&c->conn, MSG_PACK, &unlisted, sizeof unlisted);
    texpacks_deliver(c, &io);
    EXPECT(!net_pack.shown && net_pack.refused);
    /* A picture of a layer this game has not, and one given twice: left
     * out, the rest shown. */
    conn_send(&c->conn, MSG_PACK, &b, sizeof b);
    snprintf((char*)msg, NET_PACK_NAME, "lava");
    conn_send(&c->conn, MSG_PACK_TEXTURE, msg, NET_PACK_NAME + 16 * 16 * 4);
    snprintf((char*)msg, NET_PACK_NAME, "stone");
    msg[NET_PACK_NAME] = 77;
    conn_send(&c->conn, MSG_PACK_TEXTURE, msg, NET_PACK_NAME + 16 * 16 * 4);
    texpacks_deliver(c, &io);
    EXPECT(net_pack.shown == 2 && texture_table.count == 1 && net_pack.left_out == 1 && texture_table.tex[0].px[0] == 77);
    conn_send(&c->conn, MSG_PACK, &b, sizeof b);
    conn_send(&c->conn, MSG_PACK_TEXTURE, msg, NET_PACK_NAME + 16 * 16 * 4);
    conn_send(&c->conn, MSG_PACK_TEXTURE, msg, NET_PACK_NAME + 16 * 16 * 4); /* the same twice */
    conn_send(&c->conn, MSG_PACK_TEXTURE, msg, NET_PACK_NAME + 16 * 16 * 4); /* after the pack ended: nothing */
    texpacks_deliver(c, &io);
    EXPECT(net_pack.shown == 2 && texture_table.count == 1 && net_pack.left_out == 1);
    /* A list of more packs than there may be: none to choose. */
    uint8_t list[NET_PACKS_HEAD + 33 * sizeof(NetPackEntry)];
    memset(list, 0, sizeof list);
    list[0] = 33;
    conn_send(&c->conn, MSG_PACKS, list, sizeof list);
    texpacks_deliver(c, &io);
    EXPECT(net_pack.count == 0 && !client.error && client.conn.open);
    /* Leaving: nothing of the host's stays shown. */
    EXPECT(texture_table.count == 1);
    net_client_stop();
    EXPECT(texture_table.count == 0 && net_pack.count == 0);
    net_host_stop(&gm);
    unsetenv("WARDLIGHT_SERVER_PACKS");
    texture_pack_count = 0;
    shared_world = 0;
    reset_known_players();
    game_init(&gm);
    flat_world(3);
}

/* A host gathers each place's state once a send and compares, for each
 * client, only the blocks that may have changed since its last state, or
 * are its own: what it sends must be what making each state the whole way
 * made (WARDLIGHT_SEND_CHECK does both and compares), through players
 * walking, creatures far and near, a place of their own, a player leaving
 * and one held back. */
static void test_send_known(void) {
    current = "a state made on its place's, as made the whole way";
    static Game gm;
    enum { K = 5 };
    static NetConn peers[K];
    flat_world(3);
    shared_world = 1;
    game_init(&gm);
    game_share(&gm);
    reset_known_players();
    setenv("WARDLIGHT_SEND_CHECK", "1", 1);
    EXPECT(net_host_start(&gm, 0));
    unsetenv("WARDLIGHT_SEND_CHECK");
    EXPECT(host.check);
    for (int k = 0; k < K; k++) {
        int sv[2];
        EXPECT(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
        NetClient* c = &host.clients[k];
        conn_open(&c->conn, sv[0]);
        conn_open(&peers[k], sv[1]);
        c->io.magic = IO_MAGIC;
        char name[16];
        snprintf(name, sizeof name, "P%d", k);
        c->seat = game_join(&gm, 200 + k, name, &c->io);
        c->sent = calloc(1, net_state_size);
        EXPECT(c->seat && c->sent);
        if (!c->seat || !c->sent) return;
        c->dim = c->seat->dim;
        c->born = dims[c->dim].born;
        memset(c->has, 1, sizeof c->has); /* its chunks: only states go */
        c->ping_at = now_ms();
        c->io.view_distance = 32;
        c->seat->body.x = 8.5f + k * 18, c->seat->body.z = 20.5f;
    }
    creature_count = 30;
    for (int i = 0; i < creature_count; i++)
        creatures[i] = (Creature){.x = 4.5f + (i * 37) % 88, .y = 30, .z = 4.5f + (i * 53) % 88, .alive = 1};
    survivor_count = 1;
    survivors[0].body = (Creature){.x = 30.5f, .y = 30, .z = 30.5f, .alive = 1};
    static uint8_t junk[2u << 20];
    long gathers = 0;
    for (int step = 0; step < 240; step++) {
        for (int k = 0; k < K; k++) {
            NetClient* c = &host.clients[k];
            if (!c->seat) continue;
            c->io.move_y = (step / 40 + k) % 2 ? 1.0f : -1.0f;
            c->io.look_yaw = (float)(step * (k + 1)) * 0.01f;
        }
        for (int i = 0; i < creature_count; i += 2) creatures[i].x += (i % 4 ? 0.3f : -0.3f) * ((step / 30) % 2 ? 1 : -1);
        game_step_all(&gm, 1.0f / 60);
        if (step == 60) { /* a place of their own, and back */
            game_for(&gm, host.clients[1].seat);
            EXPECT(enter_other_side(host.clients[1].seat, 1));
        }
        if (step == 140) leave_other_side(host.clients[1].seat, 0, 20.5f, 30, 20.5f);
        if (step == 100) host_drop(&gm, &host.clients[2], "it left"); /* the world changes between two sends */
        if (step == 160) EXPECT(buf_put(&host.clients[3].conn.out, junk, sizeof junk)); /* held back a while */
        if (step == 180) host.clients[3].conn.out.len = host.clients[3].conn.out_sent = 0;
        uint32_t was = host.gathers;
        net_host_send(&gm);
        gathers += host.gathers - was;
        for (int k = 0; k < K; k++) {
            conn_fill(&peers[k]);
            peers[k].in.len = peers[k].in_read = 0;
        }
    }
    EXPECT(host.checked > 600 && host.check_differed == 0);
    EXPECT(gathers > 0 && gathers < host.checked / 2); /* a place once a send, not once a player */
    net_host_stop(&gm);
    for (int k = 0; k < K; k++) conn_close(&peers[k]);
    creature_count = survivor_count = 0;
    shared_world = 0;
    reset_known_players();
    game_init(&gm);
    flat_world(3);
}

/* Each player is sent only what is near them: creatures, drops and
 * pickups far off come as none, far players and survivors stay as they
 * were sent and are marked hidden; the rules' own memory is untouched. */
static void test_state_near(void) {
    current = "only what is near each player";
    static Game gm;
    static SharedIo io_a, io_b;
    flat_world(2);
    shared_world = 1;
    game_init(&gm);
    game_share(&gm);
    world_chunks = 24;
    reset_known_players();
    Seat* ana = game_join(&gm, 81, "Ana", &io_a);
    Seat* bia = game_join(&gm, 82, "Bia", &io_b);
    EXPECT(ana && bia);
    if (!ana || !bia) return;
    net_pieces_init(&gm);
    static NetClient cl;
    NetClient* c = &cl;
    memset(c, 0, sizeof *c);
    c->seat = ana;
    c->io.view_distance = 0; /* as far as a screen shows: net_reach(0) */
    c->sent = calloc(1, net_state_size);
    uint8_t* now = malloc(net_state_size);
    uint8_t* delta = malloc(net_state_size + net_state_size / 16384 + 16);
    EXPECT(c->sent && now && delta);
    if (!c->sent || !now || !delta) return;
    const float reach = net_reach(0);
    ana->body = (Player){40.5f, 30, 40.5f, 0, 0, 0, 0};
    bia->body = (Player){40.5f + reach + 20, 30, 40.5f, 0, 0, 0, 0};
    creature_count = 2;
    creatures[0] = (Creature){.x = 45.5f, .y = 30, .z = 40.5f, .alive = 1};
    creatures[1] = (Creature){.x = 40.5f, .y = 30, .z = 40.5f + reach + 5, .alive = 1};
    night[0] = (Creature){.x = 40.5f - reach - 5, .y = 30, .z = 40.5f, .alive = 1, .kind = KIND_NIGHT};
    drops[0] = (Drop){.x = 42.5f, .y = 30, .z = 40.5f, .thing = PLANKS, .n = 3};
    drops[1] = (Drop){.x = 40.5f + reach + 1, .y = 30, .z = 40.5f, .thing = STONE, .n = 1};
    survivor_count = 2;
    survivors[0].body = (Creature){.x = 38.5f, .y = 30, .z = 40.5f, .alive = 1};
    survivors[1].body = (Creature){.x = 40.5f, .y = 30, .z = 40.5f - reach - 9, .alive = 1};
    game_for(&gm, ana);
    /* A client's marks, left by a game joined before, are gone once it is left. */
    net_hidden.seats[1] = net_hidden.survivors[0] = 1;
    net_client_stop();
    EXPECT(net_hidden.seats[1] == 0 && net_hidden.survivors[0] == 0);

    gather_for(now, c);
    int hidden = host_hide_far(c, now);
    EXPECT(hidden == 5); /* a creature, a night one, a drop, a survivor and Bia */
    /* (The state's pieces are not aligned: read through copies.) */
    uint8_t* creatures_at = net_piece_in(now, creatures);
    uint8_t* drops_at = net_piece_in(now, drops);
    uint8_t* night_at = net_piece_in(now, night);
    uint8_t* marks = net_piece_in(now, &net_hidden);
    EXPECT(creatures_at && drops_at && night_at && marks);
    if (!creatures_at || !drops_at || !night_at || !marks) return;
    Creature sent_creatures[2], sent_night, none = {0};
    Drop sent_drops[2];
    memcpy(sent_creatures, creatures_at, sizeof sent_creatures);
    memcpy(sent_drops, drops_at, sizeof sent_drops);
    memcpy(&sent_night, night_at, sizeof sent_night);
    EXPECT(sent_creatures[0].alive && sent_creatures[0].x == 45.5f && !memcmp(&sent_creatures[1], &none, sizeof none));
    EXPECT(sent_drops[0].n == 3 && sent_drops[1].n == 0 && sent_drops[1].x == 0);
    EXPECT(!sent_night.alive);
    int ana_seat = (int)(ana - seats), bia_seat = (int)(bia - seats);
    EXPECT(marks[ana_seat] == 0 && marks[bia_seat] == 1);
    EXPECT(marks[sizeof net_hidden.seats + 0] == 0 && marks[sizeof net_hidden.seats + 1] == 1); /* the survivors' */
    /* Bia, far: who she is, where and in which group goes on; where she stands does not. */
    uint8_t* people_at = net_piece_in(now, net_people);
    EXPECT(people_at != NULL && people_at == now + net_people_in);
    if (people_at) {
        SeatShown seen;
        memcpy(&seen, people_at + bia_seat * sizeof(SeatShown), sizeof seen);
        EXPECT(seen.used && seen.id == 82 && !strcmp(seen.name, "Bia") && seen.dim == bia->dim && seen.body.x == 0);
    }
    /* The rules' own memory is as it was. */
    EXPECT(creatures[1].alive && creatures[1].x == 40.5f && drops[1].n == 1);
    EXPECT(night[0].alive);
    EXPECT(net_hidden.seats[bia_seat] == 0);
    EXPECT(bia->body.x == 40.5f + reach + 20);

    /* Once sent, what moves far off costs nothing: the next state has no more in it than one where nothing moved. */
    size_t first = net_encode_delta(c->sent, now, net_state_size, delta);
    gather_for(now, c);
    host_hide_far(c, now);
    size_t still = net_encode_delta(c->sent, now, net_state_size, delta);
    creatures[1].x += 3;
    night[0].z += 2;
    bia->body.z += 4;
    bia->food -= 1;
    survivors[1].body.x += 1;
    gather_for(now, c);
    host_hide_far(c, now);
    size_t moved_far = net_encode_delta(c->sent, now, net_state_size, delta);
    EXPECT(first > still && moved_far == still);
    creatures[0].x += 1; /* and what moves near is sent */
    gather_for(now, c);
    host_hide_far(c, now);
    EXPECT(net_encode_delta(c->sent, now, net_state_size, delta) > still);

    /* Bia comes near: she is shown again, as she is. */
    bia->body.x = 50.5f;
    gather_for(now, c);
    host_hide_far(c, now);
    marks = net_piece_in(now, &net_hidden);
    EXPECT(people_at && marks && marks[bia_seat] == 0);
    if (people_at) {
        /* Who she is and her body, to be drawn; nothing else of hers (how
         * hungry she is) is in it. */
        SeatShown seen, own;
        memcpy(&seen, people_at + bia_seat * sizeof(SeatShown), sizeof seen);
        memcpy(&own, people_at + ana_seat * sizeof(SeatShown), sizeof own);
        EXPECT(!memcmp(&seen.body, &bia->body, sizeof bia->body) && seen.id == 82 && !strcmp(seen.name, "Bia") &&
               seen.dim == bia->dim && seen.group == bia->group && seen.used);
        EXPECT(own.id == 0 && own.used == 0); /* Ana's own record: as sent (never), she has her seat whole */
    }
    /* Ana's own seat goes whole, as "you". */
    uint8_t* ana_at = net_piece_in(now, &net_you.id);
    EXPECT(ana_at && !memcmp(ana_at, &ana->id, sizeof(Seat) - offsetof(Seat, id)));
    /* Near, what is Bia's alone costs nothing; her walking is sent. */
    net_encode_delta(c->sent, now, net_state_size, delta);
    gather_for(now, c);
    host_hide_far(c, now);
    size_t near_still = net_encode_delta(c->sent, now, net_state_size, delta);
    bia->food -= 1;
    bia->shiver_wait += 1;
    bia->play_time += 1;
    gather_for(now, c);
    host_hide_far(c, now);
    EXPECT(net_encode_delta(c->sent, now, net_state_size, delta) == near_still);
    bia->body.z += 1;
    gather_for(now, c);
    host_hide_far(c, now);
    EXPECT(net_encode_delta(c->sent, now, net_state_size, delta) > near_still);
    /* Farther, less often: a creature 30 blocks off goes every third
     * state, Bia 60 off every sixth; near, every one. */
    creatures[0].x = 40.5f + 30;
    creatures[1] = (Creature){.x = 42.5f, .y = 30, .z = 40.5f, .alive = 1};
    bia->body.x = 40.5f + 60;
    gather_for(now, c);
    host_hide_far(c, now);
    net_encode_delta(c->sent, now, net_state_size, delta);
    int mid_sends = 0, far_sends = 0, near_sends = 0;
    const float cz = creatures[0].z, bz = bia->body.z;
    size_t cr_off = (size_t)(creatures_at - now), bia_off = (size_t)(people_at - now) + bia_seat * sizeof(SeatShown);
    for (int k = 0; k < 12; k++) {
        host.steps++;
        creatures[0].z += 0.25f;
        creatures[1].z += 0.25f;
        bia->body.z += 0.25f;
        gather_for(now, c);
        host_hide_far(c, now);
        mid_sends += memcmp(now + cr_off, c->sent + cr_off, sizeof(Creature)) != 0;
        near_sends += memcmp(now + cr_off + sizeof(Creature), c->sent + cr_off + sizeof(Creature), sizeof(Creature)) != 0;
        far_sends += memcmp(now + bia_off, c->sent + bia_off, sizeof(SeatShown)) != 0;
        net_encode_delta(c->sent, now, net_state_size, delta);
    }
    EXPECT(mid_sends == 4 && far_sends == 2 && near_sends == 12);
    EXPECT(creatures[0].z == cz + 3 && bia->body.z == bz + 3); /* the rules' own, as they are */
    /* In a crowd the rings shrink to the nearest few. */
    float near_ring, mid_ring;
    bia->body.x = 40.5f + 3;
    bia->body.z = 40.5f;
    host_rings(c, reach, 1, 2, &near_ring, &mid_ring);
    EXPECT(near_ring < 4 && near_ring >= 3 && mid_ring == NET_TIER_MID); /* Bia is the nearest; there is no second */
    host_rings(c, reach, NET_TIER_NEAR_MOST, NET_TIER_MID_MOST, &near_ring, &mid_ring);
    EXPECT(near_ring == NET_TIER_NEAR && mid_ring == NET_TIER_MID);
    bia->body.x = 50.5f;
    creatures[1] = (Creature){0};

    /* In another place she is hidden however close. */
    bia->dim = 1;
    gather_for(now, c);
    host_hide_far(c, now);
    marks = net_piece_in(now, &net_hidden);
    EXPECT(marks && marks[bia_seat] == 1);
    bia->dim = 0;

    /* A client mends nonsense marks as it mends the rest. */
    net_hidden.seats[2] = 7;
    net_hidden.survivors[3] = 200;
    net_mend_state(&gm);
    EXPECT(net_hidden.seats[2] == 1 && net_hidden.survivors[3] == 1);
    memset(&net_hidden, 0, sizeof net_hidden);

    free(c->sent);
    free(now);
    free(delta);
    creature_count = survivor_count = 0;
    memset(creatures, 0, sizeof(Creature) * 2);
    memset(night, 0, sizeof(Creature));
    reset_drops();
    shared_world = 0;
    reset_known_players();
}

/* ---- Versions playing together (schema.c) ------------------------------ */

/* Every byte of each struct the state carries is in its list, but for the
 * padding a compiler puts between fields (less than the next one's
 * alignment) and the bytes before a piece's base (a seat's io). */
static void test_schema_covers(void) {
    current = "the state described";
    for (int s = 0; s < NET_STRUCTS; s++) {
        const NetStruct* st = &net_structs[s];
        uint32_t base = s == NS_SEAT ? (uint32_t)offsetof(Seat, id) : 0, end = base;
        int sorted = 1, kinds = 1, inside = 1;
        for (int f = 0; f < st->count; f++) {
            const NetField* a = &st->fields[f];
            kinds &= a->type > 0 && a->type < NT_KINDS && a->bytes % nt_size[a->type] == 0;
            inside &= a->offset + a->bytes <= st->size;
            if (a->offset < base) continue;
            if (a->offset < end) sorted = 0; /* listed in order, none overlapping */
            uint32_t align = nt_size[a->type] < 8 ? nt_size[a->type] : 8;
            if (a->offset - end >= align) {
                printf("FAIL: %s: bytes %u to %u are in no field\n", st->name, end, a->offset);
                failures++;
            }
            end = a->offset + a->bytes;
        }
        if (st->size - end >= 8) {
            printf("FAIL: %s: its last %u bytes are in no field\n", st->name, st->size - end);
            failures++;
        }
        checks++;
        EXPECT(sorted && kinds && inside);
    }
    static Game gm;
    net_pieces_init(&gm);
    int named = 1, typed = 1;
    for (int i = 0; i < net_piece_count; i++) {
        const NetPiece* p = &net_pieces[i];
        named &= p->name && p->name[0] != 0 && strlen(p->name) <= NET_NAME_MOST;
        for (int k = 0; k < i; k++) named &= strcmp(net_pieces[k].name, p->name) != 0;
        if (!p->st) typed &= p->type > 0 && p->type < NT_KINDS && p->size % nt_size[p->type] == 0;
        else typed &= (p->size + p->base) % p->st->size == 0;
    }
    EXPECT(named && typed);
}

/* The same build's description makes a plan that copies the state as it is,
 * in few copies; another build's is read by name, field by field. */
static void put_f32(NetBuf* b, float v) { uint32_t u; memcpy(&u, &v, 4); put_u32(b, u); }

static void test_schema_plan(void) {
    current = "another build's state";
    static Game gm;
    flat_world(2);
    game_init(&gm);
    net_pieces_init(&gm);
    NetBuf mine = {0};
    net_schema_write(&mine);
    HostSchema* hs = malloc(sizeof *hs);
    EXPECT(hs != NULL);
    if (!hs) return;
    EXPECT(net_schema_read(hs, mine.data, mine.len) && hs->pieces == net_piece_count && hs->state_size == net_state_size);
    printf("blocks: this build's description takes %zu bytes\n", mine.len);
    EXPECT(mine.len < 32 * 1024);
    /* This build's own: the plan gives the memory as a plain copy would. */
    uint8_t* state = malloc(net_state_size);
    SharedIo io = {0};
    seats[2].used = 1;
    snprintf(seats[2].name, sizeof seats[2].name, "Davi");
    seats[2].body.x = 33.25f;
    seats[2].inventory[PLANKS] = 9;
    creature_count = 3;
    creatures[2] = (Creature){.x = 7.5f, .y = 3, .z = 9.5f, .alive = 1, .color = 2};
    day_time = 0.42f;
    fire_made[1][1] = 12;
    net_people_make();
    net_you_are(&seats[2]);
    net_gather(state, &io);
    EXPECT(net_plan_make(hs)); /* (which zeroes what it will fill) */
    EXPECT(net_people[2].used == 0 && net_you.inventory[PLANKS] == 0 && creatures[2].alive == 0);
    net_plan_apply(state);
    net_people_take(2);
    EXPECT(seats[2].used == 1 && !strcmp(seats[2].name, "Davi") && seats[2].body.x == 33.25f && seats[2].inventory[PLANKS] == 9);
    EXPECT(creature_count == 3 && creatures[2].x == 7.5f && creatures[2].alive && creatures[2].color == 2 && day_time == 0.42f);
    EXPECT(fire_made[1][1] == 12 && net_plan.io_at == net_state_size - IO_SIZE);
    printf("blocks: the same build's plan has %d copies for %d pieces\n", net_plan.count, net_piece_count);
    EXPECT(net_plan.count <= net_piece_count); /* the same layout: a copy a piece at most */
    uint8_t* again = malloc(net_state_size);
    net_people_make();
    net_you_are(&seats[2]);
    net_gather(again, &io);
    EXPECT(!memcmp(again, state, net_state_size - IO_SIZE));
    free(again);

    /* Another build, written by hand: its creatures have the fields in
     * another order, x as a double, alive in one byte, a field this one has
     * never heard of, and only two of them; its creature_count is 16 bits;
     * a piece this one does not know; its people (one of them) only names
     * and places. */
    NetBuf other = {0};
    put_u32(&other, NET_SCHEMA_MAGIC);
    /* pieces: "creatures" 2 x 24 bytes, "creature_count" 2, "mystery" 4, "people" 1 x 36, io */
    uint32_t size = 2 * 24 + 2 + 4 + 36 + IO_SIZE;
    put_u32(&other, size);
    put_u32(&other, IO_SIZE);
    put_u16(&other, 2);
    put_name(&other, "Creature");
    put_u32(&other, 24);
    put_u16(&other, 5);
    put_name(&other, "glow"); put_u32(&other, 0); put_u32(&other, 4); put_u8(&other, NT_F32);
    put_name(&other, "x"); put_u32(&other, 4); put_u32(&other, 8); put_u8(&other, NT_F64);
    put_name(&other, "z"); put_u32(&other, 12); put_u32(&other, 4); put_u8(&other, NT_F32);
    put_name(&other, "alive"); put_u32(&other, 16); put_u32(&other, 1); put_u8(&other, NT_U8);
    put_name(&other, "color"); put_u32(&other, 20); put_u32(&other, 4); put_u8(&other, NT_I32);
    put_name(&other, "SeatShown");
    put_u32(&other, 36);
    put_u16(&other, 3);
    put_name(&other, "io"); put_u32(&other, 0); put_u32(&other, 8); put_u8(&other, NT_U64);
    put_name(&other, "name"); put_u32(&other, 8); put_u32(&other, 24); put_u8(&other, NT_U8);
    put_name(&other, "body.x"); put_u32(&other, 32); put_u32(&other, 4); put_u8(&other, NT_F32);
    put_u16(&other, 4);
    put_name(&other, "creatures"); put_u32(&other, 48); put_u8(&other, 0); put_u16(&other, 0); put_u32(&other, 0);
    put_name(&other, "creature_count"); put_u32(&other, 2); put_u8(&other, NT_I16); put_u16(&other, 0xffff); put_u32(&other, 0);
    put_name(&other, "mystery"); put_u32(&other, 4); put_u8(&other, NT_U32); put_u16(&other, 0xffff); put_u32(&other, 0);
    put_name(&other, "people"); put_u32(&other, 36); put_u8(&other, 0); put_u16(&other, 1); put_u32(&other, 0);
    put_u16(&other, 1);
    put_name(&other, "sound");
    put_u16(&other, 3);
    put_name(&other, "chirp"); put_name(&other, "a_sound_to_come"); put_name(&other, "step");
    EXPECT(net_schema_read(hs, other.data, other.len));
    uint8_t* hst = calloc(1, size);
    double x0 = 12.75, x1 = -3.5;
    float z0 = 4.25f, glow = 9;
    int32_t color1 = 1;
    int16_t count = 2;
    memcpy(hst + 0, &glow, 4); memcpy(hst + 4, &x0, 8); memcpy(hst + 12, &z0, 4); hst[16] = 1;
    memcpy(hst + 24 + 4, &x1, 8); hst[24 + 16] = 1; memcpy(hst + 24 + 20, &color1, 4);
    memcpy(hst + 48, &count, 2);
    memcpy(hst + 54 + 8, "Ana", 4);
    float bx = 61.5f;
    memcpy(hst + 54 + 32, &bx, 4);
    SharedIo* hio = (SharedIo*)(hst + size - IO_SIZE);
    (void)hio;
    creatures[5].alive = 1; /* this build has more of them: what the host has not are none */
    seats[0].used = 1;
    EXPECT(net_plan_make(hs));
    net_plan_apply(hst);
    net_people_take(-1);
    EXPECT(creatures[0].x == 12.75f && creatures[0].z == 4.25f && creatures[0].alive == 1 && creatures[0].y == 0);
    EXPECT(creatures[1].x == -3.5f && creatures[1].alive == 1 && creatures[1].color == 1);
    EXPECT(creatures[2].alive == 0 && creatures[5].alive == 0 && creature_count == 2);
    EXPECT(!strcmp(seats[0].name, "Ana") && seats[0].body.x == 61.5f);
    EXPECT(seats[0].used == 0); /* the host did not say: nobody, until the client says it is itself */
    EXPECT(net_plan.io_at == size - IO_SIZE && net_plan.state_size == size);
    /* Its sounds by name: chirp is this build's, the one to come is none, step is step. */
    EXPECT(net_list_map(LIST_SOUND, 0) == SND_CHIRP && net_list_map(LIST_SOUND, 1) == -1 && net_list_map(LIST_SOUND, 2) == SND_STEP);
    EXPECT(net_list_map(LIST_SOUND, 3) == -1 && net_list_map(LIST_SOUND, -1) == -1);
    EXPECT(net_list_map(LIST_HINT, 0) == -1); /* a list it did not send: none of it plays */
    NetEvent ev = {EVENT_SOUND, 1, 0, {1, 0, 1, 0, 0, 0}};
    sounds_played = 0;
    net_play_event(&ev); /* a sound this build does not have stays quiet */
    ev.a = 0;
    net_play_event(&ev);
    EXPECT(sounds_played == 1);
    /* Numbers too big for this build's field are kept inside it. */
    double huge = 1e300;
    memcpy(hst + 4, &huge, 8);
    count = -5;
    memcpy(hst + 48, &count, 2);
    net_plan_apply(hst);
    EXPECT(!(creatures[0].x < 1e38f) && creature_count == -5); /* as far as a float goes; the mending brings both back */
    net_mend_state(&gm);
    EXPECT(creatures[0].x == 0 && creature_count == 0);
    free(hst);

    /* What is not a description: each of these is refused. */
    NetBuf bad = {0};
    int refused = 0, tried = 0;
    for (int k = 0; k < 7; k++) {
        bad.len = 0;
        buf_put(&bad, other.data, other.len);
        if (k == 0) bad.data[0] ^= 1;                    /* not its magic */
        if (k == 1) bad.len -= 3;                         /* cut short */
        if (k == 2) bad.data[18] = '/';                   /* a name with a slash ("Creature" -> "Crea/ure") */
        if (k == 3) { uint32_t big = 999999; memcpy(bad.data + 4, &big, 4); } /* a state bigger than its pieces */
        if (k == 4) bad.data[9] = 0;                      /* another SharedIo (1024: 00 04 00 00) */
        if (k == 5) buf_put(&bad, "x", 1);                /* something after the end */
        if (k == 6) { uint32_t far = 100; memcpy(bad.data + 34, &far, 4); } /* glow's offset (after its name at 29) outside the struct */
        tried++;
        refused += !net_schema_read(hs, bad.data, bad.len);
    }
    EXPECT(tried == 7 && refused == 7);
    free(bad.data);
    free(other.data);
    free(mine.data);
    free(state);
    free(hs);
    net_plan_clear();
    memset(creatures, 0, sizeof(Creature) * 8);
    creature_count = 0;
    seat_init(&seats[0]);
    seat_init(&seats[2]);
    day_time = 0.3f;
    fire_made[1][1] = -1;
}

static void test_chunks_near(void) {
    current = "chunks near each player";
    static Game gm;
    static int at[MAX_CHUNKS * MAX_CHUNKS][2];
    int sv[2], worlds = 0;
    EXPECT(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
    flat_world(2);
    shared_world = 1;
    game_init(&gm);
    game_share(&gm);
    world_chunks = 24;
    world_seed = 5;
    generate_world();
    EXPECT(net_host_start(&gm, 0));
    NetClient* c = &host.clients[0];
    NetConn peer;
    conn_open(&c->conn, sv[0]);
    conn_open(&peer, sv[1]);
    c->io.magic = IO_MAGIC;
    c->seat = game_join(&gm, 77, "Ana", &c->io);
    c->sent = calloc(1, net_state_size);
    EXPECT(c->seat != NULL && c->sent != NULL);
    if (!c->seat || !c->sent) return;
    c->seat->body = (Player){40.5f, 30, 40.5f, 0, 0, 0, 0};
    host_send_place(c);

    /* Which chunks are near, by the rule both ends know. */
    int near = 0, sent = 0, steps = 0;
    float reach = net_reach(0);
    for (int i = 0; i < 24; i++)
        for (int j = 0; j < 24; j++) near += net_chunk_far(i, j, 40.5f, 40.5f) <= reach;
    EXPECT(near > 40 && near < 200);

    /* The first step: a few, the player's own chunk first, then further and further. */
    net_host_send(&gm);
    int n = chunks_arrived(&peer, 0, at, MAX_CHUNKS * MAX_CHUNKS, &worlds);
    EXPECT(n == NET_NEAR_AT_ONCE && at[0][0] == 2 && at[0][1] == 2 && worlds == 0);
    int ordered = 1;
    for (int k = 1; k < n; k++) ordered = ordered && net_chunk_far(at[k][0], at[k][1], 40.5f, 40.5f) >= net_chunk_far(at[k - 1][0], at[k - 1][1], 40.5f, 40.5f);
    EXPECT(ordered);
    sent = n;
    /* The steps after: the rest of what is near, and then nothing more. */
    while (n > 0 && steps++ < 100) {
        net_host_send(&gm);
        n = chunks_arrived(&peer, 0, at, MAX_CHUNKS * MAX_CHUNKS, &worlds);
        EXPECT(n >= 0 && n <= NET_NEAR_AT_ONCE);
        sent += n > 0 ? n : 0;
    }
    int has = 0, right = 1;
    for (int i = 0; i < 24; i++)
        for (int j = 0; j < 24; j++) {
            has += c->has[i][j] == 1;
            right = right && (c->has[i][j] == 1) == (net_chunk_far(i, j, 40.5f, 40.5f) <= reach);
        }
    EXPECT(sent == near && has == near && right);
    EXPECT(dim_columns_made(&dims[0]) < 24 * 24); /* and the host made no more of the world than that, and what stands in it */
    printf("  a player in a corner of a 24 x 24 world is sent %d of 576 chunks in %d steps; the host has made %d\n", near, steps,
           dim_columns_made(&dims[0]));
    for (int k = 0; k < 5; k++) net_host_send(&gm);
    EXPECT(chunks_arrived(&peer, 0, at, 4, &worlds) == 0);

    /* A block changes near them: that chunk again, alone. */
    game_for(&gm, c->seat);
    set_block(41, 40, 41, LAMP);
    net_host_send(&gm);
    EXPECT(chunks_arrived(&peer, 0, at, 4, &worlds) == 1 && at[0][0] == 2 && at[0][1] == 2 && c->has[2][2] == 1);
    /* One changes where they have never been: nothing is sent. */
    game_for(&gm, c->seat);
    set_block(330, 40, 330, LAMP);
    net_host_send(&gm);
    EXPECT(chunks_arrived(&peer, 0, at, 4, &worlds) == 0 && c->has[20][20] == 0);

    /* They go far away: the chunks there follow; the ones they had stay theirs. */
    c->seat->body.x = c->seat->body.z = 330.5f;
    n = 1;
    sent = 0;
    for (steps = 0; n > 0 && steps < 100; steps++) {
        net_host_send(&gm);
        n = chunks_arrived(&peer, 0, at, MAX_CHUNKS * MAX_CHUNKS, &worlds);
        if (steps == 0) EXPECT(n == NET_NEAR_AT_ONCE && at[0][0] == 20 && at[0][1] == 20);
        sent += n > 0 ? n : 0;
    }
    EXPECT(sent > 40 && c->has[20][20] == 1 && c->has[2][2] == 1 && net_chunk_far(2, 2, 330.5f, 330.5f) > reach);
    /* A chunk they have changes while they are far: it waits... */
    game_for(&gm, c->seat);
    set_block(41, 41, 41, GLASS);
    net_host_send(&gm);
    EXPECT(chunks_arrived(&peer, 0, at, 4, &worlds) == 0 && c->has[2][2] == 2);
    /* ...until they are near again: then it comes, with the change. */
    c->seat->body.x = c->seat->body.z = 40.5f;
    net_host_send(&gm);
    EXPECT(chunks_arrived(&peer, 0, at, 4, &worlds) == 1 && at[0][0] == 2 && at[0][1] == 2 && c->has[2][2] == 1);

    /* Who sees further is sent more; who sees less would have been sent less. */
    has = 0;
    for (int i = 0; i < 24; i++)
        for (int j = 0; j < 24; j++) has += c->has[i][j] != 0;
    c->io.view_distance = 160;
    net_host_send(&gm);
    n = chunks_arrived(&peer, 0, at, 4, &worlds);
    EXPECT(n > 0 && net_reach(160) > net_reach(0) && net_reach(32) < net_reach(0) && net_reach(5) == net_reach(32) &&
           net_reach(100000) == net_reach(160));
    c->io.view_distance = 0;

    /* While much is still waiting to go out, no new chunk is added to it;
     * a change to one they have still is. */
    host_send_place(c);
    static uint8_t waiting[NET_NEAR_PENDING];
    size_t before = c->conn.out.len;
    buf_put(&c->conn.out, waiting, sizeof waiting);
    size_t full = c->conn.out.len;
    host_send_near(c);
    EXPECT(c->conn.out.len == full && c->has[2][2] == 0);
    c->has[2][2] = 2;
    host_send_near(c);
    EXPECT(c->conn.out.len > full && c->has[2][2] == 1);
    c->conn.out.len = before; /* none of that goes out */
    host_send_near(c);
    EXPECT(c->conn.out.len > before && c->has[2][3] == 1);
    conn_flush(&c->conn);
    while (chunks_arrived(&peer, 0, at, 4, &worlds) > 0) {
        net_host_send(&gm);
    }

    /* Taken to another place: the client is told, and the chunks near them there follow. */
    game_for(&gm, c->seat);
    EXPECT(enter_other_side(c->seat, 1) && c->seat->dim != 0);
    int there = c->seat->dim;
    net_host_send(&gm);
    n = chunks_arrived(&peer, there, at, 4, &worlds);
    EXPECT(worlds == 1 && n > 0 && c->dim == there && c->has[at[0][0]][at[0][1]] == 1);
    game_at(&gm, 0);

    /* A client shows a chunk once the chunks around it have come. */
    world_chunks = 24;
    memset(&client, 0, sizeof client);
    EXPECT(client_chunk_ready(3, 3)); /* not a client: the world is all here */
    client.open = 1;
    EXPECT(!client_chunk_ready(3, 3) && !client_near_here(40.5f, 40.5f));
    for (int i = 2; i <= 4; i++)
        for (int j = 2; j <= 4; j++) client.has[i][j] = 1;
    EXPECT(client_chunk_ready(3, 3) && !client_chunk_ready(2, 3) && !client_chunk_ready(4, 4));
    client.has[4][4] = 0;
    EXPECT(!client_chunk_ready(3, 3));
    client.has[0][0] = client.has[0][1] = client.has[1][0] = client.has[1][1] = 1;
    EXPECT(client_chunk_ready(0, 0)); /* at the world's edge there is nothing to wait for */
    for (int i = 0; i < 24; i++)
        for (int j = 0; j < 24; j++) client.has[i][j] = net_chunk_far(i, j, 40.5f, 40.5f) <= reach;
    EXPECT(client_near_here(40.5f, 40.5f) && !client_near_here(330.5f, 330.5f));
    int mine = 0;
    EXPECT(net_chunks_sum(client.has, &mine) != 0 && mine == near);
    memset(&client, 0, sizeof client);
    client.conn.sock = NET_NO_SOCKET;

    net_host_stop(&gm);
    conn_close(&peer);
    shared_world = 0;
    game_init(&gm);
    flat_world(2);
}

/* The memory ceiling: how deep to cut, step by step and without swinging;
 * what each step allows; and what is let go of reads the same. */
static void test_memory_ceiling(void) {
    current = "memory ceiling";
    /* No ceiling but on a phone, unless told. */
    unsetenv("WARDLIGHT_MEMORY_MB");
    memory_init();
    EXPECT(memory.ceiling == 0 && memory.cut == 0);
    MemoryUse huge = {1u << 30, 0, 0, 0, 2u << 30, 0, 0};
    EXPECT(memory_decide(&huge, 5) == 0 && memory_queue_most(0, 4) == 48u << 20 && memory_view_most(0) == 0);
    setenv("WARDLIGHT_MEMORY_MB", "100", 1);
    memory_init();
    unsetenv("WARDLIGHT_MEMORY_MB");
    EXPECT(memory.ceiling == 100u << 20);

    /* What is counted: what the system says cannot be dropped, the meshes in it; where it says only the whole
     * program, that and the meshes on top; where it says nothing, all the game counts and what it does not. */
    MemoryUse u = {1u << 20, 2u << 20, 3u << 20, 4u << 20, 50u << 20, 0, 0};
    EXPECT(memory_total(&u) == (50u << 20));
    u.meshes_apart = 1;
    EXPECT(memory_total(&u) == (53u << 20));
    u.process = 0;
    EXPECT(memory_total(&u) == (10u << 20) + MEMORY_UNCOUNTED);
    /* The voice's model: counted where the system says nothing; where it says, it is in the program already. */
    u.voice = 50u << 20;
    EXPECT(memory_total(&u) == (60u << 20) + MEMORY_UNCOUNTED);
    u.process = 50u << 20;
    EXPECT(memory_total(&u) == (53u << 20));
    u.voice = 0;
    u.process = 0;
    /* What the system says, line by line, as a phone writes it. */
    static const char* rollup[] = {"00400000-7ffcbd5d6000 ---p 00000000 00:00 0  [rollup]\n", "Rss:              243712 kB\n",
                                   "Pss:              203520 kB\n", "Pss_Anon:          90000 kB\n", "Shared_Clean:      70000 kB\n",
                                   "Anonymous:         96256 kB\n", "Shmem:              2048 kB\n", "Swap:              10240 kB\n",
                                   "SwapPss:            9000 kB\n"};
    MemorySplit split;
    memset(&split, 0, sizeof split);
    int seen = 0;
    for (size_t k = 0; k < sizeof rollup / sizeof rollup[0]; k++) memory_rollup_line(rollup[k], &split, &seen);
    EXPECT(seen == 3 && split.resident == 243712u << 10 && split.own == (96256u + 2048 + 10240) << 10 && split.swapped == 10240u << 10);
    static const char* maps[] = {"7a00000000-7a00400000 rw-s 00000000 00:1a 12 /dev/mali0\n", "Size:               4096 kB\n",
                                 "Rss:                3072 kB\n", "Anonymous:             0 kB\n",
                                 "7a00400000-7a00500000 r-xp 00000000 fd:01 99 /system/lib64/libGLES_mali.so\n", "Rss:                 900 kB\n",
                                 "7a00500000-7a00600000 rw-s 00000000 00:05 7 /dev/kgsl-3d0\n", "Rss:                1024 kB\n",
                                 "7a00600000-7a00700000 rw-p 00000000 00:00 0 \n", "Rss:                5000 kB\n",
                                 "7a00700000-7a00800000 rw-s 00000000 00:05 8 /dev/zero (deleted)\n", "Rss:                 512 kB\n"};
    int in_device = 0;
    size_t device = 0;
    for (size_t k = 0; k < sizeof maps / sizeof maps[0]; k++) memory_smaps_line(maps[k], &in_device, &device);
    EXPECT(device == (3072u + 1024) << 10 && memory_gpu_device("/dev/dri/renderD128") && !memory_gpu_device("/dev/zero"));

    /* Over 90%: a step deeper at once, then one every MEMORY_GAP seconds, no deeper than MEMORY_CUTS. */
    memory_init();
    memory.ceiling = 100u << 20;
    MemoryUse at = {0, 0, 0, 0, 95u << 20, 0, 0};
    EXPECT(memory_decide(&at, 0.5f) == 1);
    for (int i = 0; i < 9; i++) memory_decide(&at, 0.5f);
    EXPECT(memory.cut == 1); /* four and a half seconds */
    EXPECT(memory_decide(&at, 0.5f) == 2);
    for (int i = 0; i < 60; i++) memory_decide(&at, 1);
    EXPECT(memory.cut == MEMORY_CUTS);
    /* Between 75% and 90%: it stays where it is, however long. */
    at.process = 80u << 20;
    for (int i = 0; i < 300; i++) memory_decide(&at, 1);
    EXPECT(memory.cut == MEMORY_CUTS);
    /* Under 75%: a step back once the highs have left the window and ten more calm seconds have gone; the next ten after. */
    at.process = 70u << 20;
    int took = 0;
    while (memory.cut == MEMORY_CUTS && took < 100) memory_decide(&at, 1), took++;
    EXPECT(took >= MEMORY_WINDOW + 9 && took <= MEMORY_WINDOW + 11);
    took = 0;
    while (memory.cut == MEMORY_CUTS - 1 && took < 100) memory_decide(&at, 1), took++;
    EXPECT(took == 10 && memory.bounces == 0);
    /* A moment over the high mark starts the calm over again, and stays in the window. */
    for (int i = 0; i < 8; i++) memory_decide(&at, 1);
    at.process = 95u << 20;
    memory_decide(&at, 0.1f);
    at.process = 70u << 20;
    for (int i = 0; i < MEMORY_WINDOW - 1; i++) memory_decide(&at, 1);
    EXPECT(memory.cut >= MEMORY_CUTS - 2);
    /* Over the ceiling itself: four steps a second, whatever the gap. */
    memory_init();
    memory.ceiling = 100u << 20;
    at.process = 120u << 20;
    for (int i = 0; i < 4; i++) memory_decide(&at, 0.25f);
    EXPECT(memory.cut == 4);

    /* What a cut let go of comes back when it is undone: a step back waits until there is room for it too. */
    memory_init();
    memory.ceiling = 100u << 20;
    MemoryUse kept = {0, 0, 8u << 20, 6u << 20, 95u << 20, 0, 0};
    memory_decide(&kept, 1); /* cut 1, the game counting 14 MB of its own */
    kept.meshes = 4u << 20;  /* it let go of 4 */
    kept.process = 72u << 20; /* under 75, but not with the 4 back */
    for (int i = 0; i < 200; i++) memory_decide(&kept, 1);
    EXPECT(memory.cut == 1);
    kept.process = 70u << 20; /* 74 with them: room */
    for (int i = 0; i < MEMORY_WINDOW + 12; i++) memory_decide(&kept, 1);
    EXPECT(memory.cut == 0);

    /* As the phone saw it (300 MB, a client of a 24 x 24 world, cut 1): with the meshes the count rising
     * to 276 MB for a moment and falling back to 222 by itself, over and over, for ten minutes. The old rule
     * went to cut 2 at each rise and back to 1 ten seconds after; now the rises are not enough to cut deeper,
     * and a step back is taken at most once. */
    memory_init();
    memory.ceiling = 300u << 20;
    MemoryUse saw = {5u << 20, 0, 8u << 20, 15u << 20, 222u << 20, 0, 0};
    memory.cut = 1;
    memory.counted_at[1] = 28u << 20;
    int changes = 0, late_changes = 0, was = memory_decide(&saw, 1);
    for (int t = 1; t < 600; t++) {
        saw.process = (t % 40 < 37 ? 222u : 276u) << 20; /* 37 seconds at 222, 3 at 276 */
        int now = memory_decide(&saw, 1);
        changes += now != was;
        late_changes += now != was && t >= 300;
        was = now;
    }
    printf("  the phone's swing, 222 to 276 of 300 MB for ten minutes: %d changes of cut, %d in the last five\n", changes, late_changes);
    EXPECT(changes <= 1 && late_changes == 0);
    /* The same swing around a higher mean (over 270 most of the time): it cuts deeper, a step every MEMORY_GAP
     * seconds at most, and does not step back while the highs go on. */
    memory_init();
    memory.ceiling = 300u << 20;
    memory.cut = 1;
    changes = 0;
    was = 1;
    for (int t = 0; t < 120; t++) {
        saw.process = (t % 40 < 37 ? 278u : 228u) << 20;
        int now = memory_decide(&saw, 1);
        EXPECT(now >= was || t % 40 >= 37);
        changes += now != was;
        was = now;
    }
    EXPECT(memory.cut == MEMORY_CUTS && changes == MEMORY_CUTS - 1);
    /* A step back that comes back within a minute makes the next wait twice as long; calm for long forgives it. */
    memory_init();
    memory.ceiling = 300u << 20;
    memory.cut = 2;
    saw.process = 180u << 20;
    took = 0;
    while (memory.cut == 2 && took < 100) memory_decide(&saw, 1), took++;
    EXPECT(memory.cut == 1 && memory.bounces == 0);
    saw.process = 290u << 20; /* over 270 again, soon */
    for (int t = 0; t < 30 && memory.cut == 1; t++) memory_decide(&saw, 1); /* the mean of the window takes some seconds */
    EXPECT(memory.cut == 2 && memory.bounces == 1 && memory_hold() == 2 * MEMORY_HOLD);
    saw.process = 180u << 20;
    took = 0;
    while (memory.cut == 2 && took < 200) memory_decide(&saw, 1), took++;
    printf("  a step back after one that came back: %d seconds\n", took);
    EXPECT(took >= MEMORY_WINDOW + 2 * (int)MEMORY_HOLD - 2 && took <= MEMORY_WINDOW + 2 * (int)MEMORY_HOLD + 1);
    int bounced = memory.bounces;
    saw.process = 150u << 20;
    for (int t = 0; t < 600; t++) memory_decide(&saw, 1);
    if (!(bounced > 0 && memory.cut == 0 && memory.bounces < bounced)) printf("  bounced %d, cut %d, bounces %d\n", bounced, memory.cut, memory.bounces);
    EXPECT(bounced > 0 && memory.cut == 0 && memory.bounces < bounced);

    /* What each step allows. */
    EXPECT(memory_view_most(1) == 0 && memory_view_most(2) == 96 && memory_view_most(3) == 64 && memory_view_most(4) == 32);
    memory.ceiling = 300u << 20;
    EXPECT(memory_queue_most(0, 1) == (300u << 20) / 8 && memory_queue_most(0, 4) == (300u << 20) / 32);
    EXPECT(memory_queue_most(3, 4) == (300u << 20) / 64 && memory_queue_most(4, 4) == 4u << 20 && memory_queue_most(4, 0) == (300u << 20) / 32);
    memory.ceiling = 8u << 30;
    EXPECT(memory_queue_most(0, 1) == 48u << 20); /* never more than with none */
    size_t most_4 = 0;
    memory.ceiling = 300u << 20;
    most_4 = memory_queue_most(0, 4) * 4;
    printf("  under 300 MB, four players may have %zu MB waiting for them in all (48 MB each without a ceiling)\n", most_4 >> 20);

    /* The blocks far from every player are put away, a few at a time, and read the same. */
    static Game gm;
    flat_world(2);
    game_init(&gm);
    world_chunks = 8;
    world_seed = 3;
    generate_world();
    for (int k = 0; k < 64; k++) (void)block_at(k / 8 * CHUNK, 0, k % 8 * CHUNK);
    uint32_t sum = net_world_sum();
    seats[0].body = (Player){8.5f, 30, 8.5f, 0, 0, 0, 0}; /* in chunk 0, 0 */
    EXPECT(memory_put_away(40, 5) == 5);
    int held = 0, near_held = 1;
    for (int ci = 0; ci < 8; ci++)
        for (int cj = 0; cj < 8; cj++) {
            held += slot_seen(&dims[0], ci, cj)->column != NULL;
            float dx = ci * CHUNK + 8 - 8.5f, dz = cj * CHUNK + 8 - 8.5f;
            if (sqrtf(dx * dx + dz * dz) - CHUNK * 0.71f <= 40) near_held = near_held && slot_seen(&dims[0], ci, cj)->column;
        }
    EXPECT(held == 59 && near_held);
    while (memory_put_away(40, 16) > 0) {}
    held = 0;
    for (int ci = 0; ci < 8; ci++)
        for (int cj = 0; cj < 8; cj++) held += slot_seen(&dims[0], ci, cj)->column != NULL;
    EXPECT(held > 4 && held < 20 && slot_seen(&dims[0], 0, 0)->column && !slot_seen(&dims[0], 7, 7)->column && slot_seen(&dims[0], 7, 7)->packed);
    EXPECT(net_world_sum() == sum && dim_columns_made(&dims[0]) == 64 && dims_bytes() < columns_bytes(&dims[0]) + 64 * 2048);
    size_t before = dims_bytes();
    printf("  a world of 8 x 8 chunks with a player in a corner: %zu KB of blocks after putting away what is far (%zu KB all held as before sections)\n",
           before >> 10, (size_t)64 * COLUMN_CELLS_OLD >> 10);
    /* Someone off in another place keeps the world near where they left it. */
    seats[1].used = 1;
    seats[1].dim = 1;
    seats[1].home_x = seats[1].home_z = 120.5f;
    (void)block_at(120, 0, 120);
    EXPECT(memory_put_away(40, 64) == 0 && slot_seen(&dims[0], 7, 7)->column);
    seats[1].used = 0;
    seats[1].dim = 0;
    EXPECT(memory_put_away(40, 64) == 1 && !slot_seen(&dims[0], 7, 7)->column && net_world_sum() == sum);

    /* A player who falls further behind than allowed is let go. */
    int sv[2];
    EXPECT(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
    NetConn behind, peer;
    conn_open(&behind, sv[0]);
    conn_open(&peer, sv[1]);
    static uint8_t lot[1u << 20];
    for (int i = 0; i < 6; i++) conn_send(&behind, MSG_EVENTS, lot, sizeof lot);
    conn_flush(&behind);
    EXPECT(behind.open); /* 6 MB waiting: under 48 */
    net_max_pending = 4u << 20;
    conn_flush(&behind);
    EXPECT(!behind.open);
    net_max_pending = 48u << 20;
    conn_close(&behind);
    conn_close(&peer);

    memory_init();
    game_init(&gm);
    flat_world(2);
}

/* A client moving its own player at once (predict.c), over a network that
 * is slow and loses things: 150 ms each way and one message in twenty lost,
 * with the host stepping at 50 a second and the client drawing at 60. */
static void test_prediction(void) {
    current = "prediction";
    flat_world(3);
    for (int y = 4; y < 8; y++)
        for (int z = 8; z < 56; z++) world_put(30, y, z, STONE); /* a wall to walk into */
    enum { LATE_MS = 150, MSGS = 4096 };
    typedef struct { int at_ms; uint32_t seq; MoveAsk ask; float yaw; } AskMsg;
    typedef struct { int at_ms; Player body; uint32_t acked; } StateMsg;
    static AskMsg up[MSGS];
    static StateMsg down[MSGS];
    int ups = 0, downs = 0, up_read = 0, down_read = 0;
    static Predict own;
    memset(&own, 0, sizeof own);
    Player host = {20.5f, 4, 32.5f, 0, 0, 0, 0}, start = host;
    MoveAsk host_ask = {0, 0, 0, 0, 0, 1, 1};
    float host_yaw = 0;
    uint32_t host_acked = 0;
    predict_reset(&own, &host);
    float most_step = 0, yaw = 0, past_wall = 0, worst_miss = 0; /* worst_miss: the prediction's error, what net_lag_cm reports */
    Player was = predict_shown(&own);
    int moved_at_once = 0, host_step = 0, lost = 0;
    const float client_dt = 1 / 60.0f, host_dt = 1 / 50.0f;
    for (int frame = 0; frame < 60 * 12; frame++) {
        int now = frame * 1000 / 60;
        /* The host's steps until now: it uses the latest asks it has, and says so. */
        while (host_step * 20 <= now) {
            while (up_read < ups && up[up_read].at_ms <= host_step * 20) {
                host_ask = up[up_read].ask;
                host_yaw = up[up_read].yaw;
                host_acked = up[up_read].seq;
                up_read++;
            }
            host.yaw = host_yaw;
            body_walk(&host, &host_ask, host_dt);
            if (hash3(host_step, 7, 77) % 20 == 0) lost++;
            else if (downs < MSGS) down[downs++] = (StateMsg){host_step * 20 + LATE_MS, host, host_acked};
            host_step++;
        }
        /* What has come back from it. */
        int heard = -1;
        while (down_read < downs && down[down_read].at_ms <= now) heard = down_read++;
        if (heard >= 0) {
            float miss = predict_hear(&own, &down[heard].body, down[heard].acked, 0);
            if (miss > worst_miss) worst_miss = miss;
        }
        /* The player's hand: forward, then sideways turning, a jump, into the wall, and still. */
        MoveAsk ask = {0, 0, 0, 0, 0, 1, 1};
        if (frame < 120) ask.my = 1;
        else if (frame < 220) { ask.mx = 1; yaw += 0.01f; }
        else if (frame < 330) { ask.my = 1; yaw = 1.5707963f; } /* facing +x, at the wall */
        if (frame >= 150 && frame < 160) ask.jump = ask.climb = 1;
        uint32_t seq = predict_ask(&own, &ask, yaw, client_dt);
        if (frame == 0) {
            Player first = predict_shown(&own);
            moved_at_once = first.z < start.z - 0.03f; /* before any word from the host */
        }
        if (hash3(frame, 3, 33) % 20 == 0) lost++;
        else if (ups < MSGS) up[ups++] = (AskMsg){now + LATE_MS, seq, ask, yaw};
        predict_fade(&own, client_dt);
        Player shown = predict_shown(&own);
        float dx = shown.x - was.x, dy = shown.y - was.y, dz = shown.z - was.z, d = sqrtf(dx * dx + dy * dy + dz * dz);
        if (d > most_step) most_step = d;
        if (shown.x > past_wall) past_wall = shown.x;
        was = shown;
    }
    Player end = predict_shown(&own);
    printf("prediction: %d lost, steepest step %.3f blocks, worst error %.3f blocks, %d snaps, end %.3f %.3f %.3f (host %.3f %.3f %.3f)\n",
           lost, most_step, worst_miss, own.snaps, end.x, end.y, end.z, host.x, host.y, host.z);
    EXPECT(worst_miss > 0 && worst_miss < 1.0f); /* the network's losses show as an error, a small one */
    EXPECT(lost > 20);                     /* the network did lose things */
    EXPECT(moved_at_once);                 /* the player walked at once */
    EXPECT(fabsf(end.x - host.x) < 0.01f && fabsf(end.y - host.y) < 0.01f && fabsf(end.z - host.z) < 0.01f); /* where the host says */
    EXPECT(host.x > 29.5f && host.x < 30 - PLAYER_HALF + 0.01f && past_wall < 30 - PLAYER_HALF + 0.05f); /* at the wall, not through it */
    EXPECT(most_step < 0.25f);             /* no jolt: walking is 0.07 a frame */
    EXPECT(own.snaps == 0);
    EXPECT(own.count < 30);                /* asks are let go of once used */

    /* A big gap (the host moved the body far: waking at the start, a teleport) is taken at once. */
    Player far = host;
    far.x -= 10;
    EXPECT(fabsf(predict_hear(&own, &far, own.seq, 0) - 10) < 0.01f); /* foretold here, the host says ten blocks off */
    end = predict_shown(&own);
    EXPECT(own.snaps == 1 && end.x == far.x && end.z == far.z);
    /* So is any gap the client is told to take at once (another place). */
    far.z += 1;
    EXPECT(predict_hear(&own, &far, own.seq, 1) == 0); /* a jump the game made the body take is no error of the prediction */
    EXPECT(own.snaps == 2 && predict_shown(&own).z == far.z);
    /* A client that put itself somewhere it could not be is brought back by the host's word. */
    own.body.x = host.x + 1.5f; /* past the wall */
    predict_hear(&own, &host, own.seq, 0);
    EXPECT(own.body.x == host.x && own.off[0] > 1.4f && own.snaps == 2); /* foretold from the host's body, shown easing back */
    for (int i = 0; i < 120; i++) predict_fade(&own, client_dt);
    EXPECT(fabsf(predict_shown(&own).x - host.x) < 0.01f);
    /* Nonsense from the host does not stick as a correction. */
    Player odd = host;
    odd.x = NAN;
    EXPECT(predict_hear(&own, &odd, own.seq, 0) == PREDICT_SNAP); /* nonsense counts as far, never as nothing */
    EXPECT(own.off[0] == 0 && own.snaps == 3);
    predict_hear(&own, &host, own.seq, 0);
    /* Too many asks waiting: the oldest go, and nothing is written past the end. */
    MoveAsk still = {0, 0, 0, 0, 0, 1, 1};
    for (int i = 0; i < PREDICT_ASKS + 50; i++) predict_ask(&own, &still, 0, client_dt);
    EXPECT(own.count == PREDICT_ASKS);
    flat_world(3);
}

/* What a joined game knows of its host, as time passes (net.c). */
static void test_host_word(void) {
    current = "the host's word";
    int ended = NET_ENDED_NONE;
    EXPECT(host_word_at(10000, 9000, 0, 0, &ended) == HOST_WORD_HERE && !ended);
    EXPECT(host_word_at(10000, 9000 - HOST_QUIET_MS, 0, 0, &ended) == HOST_WORD_QUIET && !ended); /* nothing lately */
    EXPECT(host_word_at(100000, 100000 - HOST_GONE_MS - 1, 0, 0, &ended) == HOST_WORD_QUIET && ended == NET_ENDED_LOST);
    ended = NET_ENDED_NONE;
    /* Told it stepped away: no state for a long while is all right, up to a point. */
    EXPECT(host_word_at(100000, 0, 1, 50000, &ended) == HOST_WORD_AWAY && !ended);
    EXPECT(host_word_at(50000 + HOST_AWAY_GONE_MS + 1, 0, 1, 50000, &ended) == HOST_WORD_AWAY && ended == NET_ENDED_LOST);
    EXPECT(strcmp(net_refused_why(NET_REFUSED_CLOSED), "the host closed the game") == 0);
    EXPECT(strcmp(net_refused_why(999), "the host did not take the greeting (an older version greets otherwise)") == 0);
}

/* The notes a host says on the local network, and how a listener reads them (lan.c). */
static void test_lan_notes(void) {
    current = "finding games";
    static Game gm;
    game_init(&gm);
    net_pieces_init(&gm);
    LanNote good;
    memset(&good, 0, sizeof good);
    good.magic = LAN_MAGIC;
    good.version = NET_VERSION;
    good.layout = net_layout();
    good.port = 24910;
    good.players = 2;
    good.limit = 4;
    good.flags = LAN_PASSWORD;
    snprintf(good.world, sizeof good.world, "Vale Azul");
    snprintf(good.host, sizeof good.host, "Caco");
    LanNote read;
    EXPECT(lan_note_read((const uint8_t*)&good, sizeof good, &read) && strcmp(read.world, "Vale Azul") == 0 && read.flags == LAN_PASSWORD);
    /* What is not a note: the wrong size, the wrong mark, numbers that cannot be. */
    EXPECT(!lan_note_read((const uint8_t*)&good, sizeof good - 1, &read));
    uint8_t longer[sizeof good + 1] = {0};
    memcpy(longer, &good, sizeof good);
    EXPECT(!lan_note_read(longer, sizeof longer, &read));
    LanNote bad = good;
    bad.magic ^= 1;
    EXPECT(!lan_note_read((const uint8_t*)&bad, sizeof bad, &read));
    bad = good; bad.players = 5;
    EXPECT(!lan_note_read((const uint8_t*)&bad, sizeof bad, &read));
    bad = good; bad.port = 0;
    EXPECT(!lan_note_read((const uint8_t*)&bad, sizeof bad, &read));
    bad = good; bad.limit = 0; bad.players = 0;
    EXPECT(!lan_note_read((const uint8_t*)&bad, sizeof bad, &read));
    /* Words with no end, or things that are not letters, come out clean; other bits are let go of. */
    bad = good;
    memset(bad.world, 'w', sizeof bad.world);
    memcpy(bad.host, "Ca\nco\x07\x1b[2J", 11);
    bad.flags = 0xff;
    memset(bad.pad, 0xee, sizeof bad.pad);
    EXPECT(lan_note_read((const uint8_t*)&bad, sizeof bad, &read));
    EXPECT(strlen(read.world) == LAN_WORLD - 1 && strcmp(read.host, "Caco[2J") == 0 && read.flags == LAN_PASSWORD && read.pad[0] == 0);
    for (int round = 0; round < 500; round++) { /* any bytes at all: read as a note or not, never anything else */
        uint8_t noise[sizeof good];
        for (size_t i = 0; i < sizeof noise; i++) noise[i] = (uint8_t)hash3((int)i, round, 61);
        if (round & 1) memcpy(noise, &good, 12); /* past the mark, so the rest is looked at */
        if (lan_note_read(noise, sizeof noise, &read))
            EXPECT(memchr(read.world, 0, LAN_WORLD) && memchr(read.host, 0, LAN_HOST) && read.players <= read.limit);
    }

    /* A listener's list: who said it is where it came from, two notes a second from one address at most, sixteen games. */
    lan_in.count = 0;
    memset(lan_in.recent, 0, sizeof lan_in.recent);
    uint32_t ana = htonl(0xC0A8000Cu); /* 192.168.0.12 */
    lan_hear_note((const uint8_t*)&good, sizeof good, ana, 1000);
    EXPECT(lan_in.count == 1 && strcmp(lan_in.games[0].address, "192.168.0.12") == 0 && lan_in.games[0].port == 24910);
    EXPECT(lan_in.games[0].players == 2 && lan_in.games[0].limit == 4 && lan_in.games[0].password && lan_in.games[0].joinable);
    good.players = 3;
    lan_hear_note((const uint8_t*)&good, sizeof good, ana, 1200); /* too soon: not read */
    EXPECT(lan_in.count == 1 && lan_in.games[0].players == 2);
    lan_hear_note((const uint8_t*)&good, sizeof good, ana, 1600);
    EXPECT(lan_in.count == 1 && lan_in.games[0].players == 3); /* the same game, newer */
    good.layout ^= 1; /* another build of the same protocol: it can be joined (schema.c) */
    good.version++;   /* another protocol cannot */
    lan_hear_note((const uint8_t*)&good, sizeof good, htonl(0x0A000007u), 1600);
    EXPECT(lan_in.count == 2 && !lan_in.games[1].joinable && strcmp(lan_in.games[1].address, "10.0.0.7") == 0);
    good.version--;
    lan_hear_note((const uint8_t*)&good, sizeof good, htonl(0x0A000008u), 1600);
    EXPECT(lan_in.count == 3 && lan_in.games[2].joinable);
    good.layout ^= 1;
    for (int i = 0; i < 40; i++) lan_hear_note((const uint8_t*)&good, sizeof good, htonl(0x0A010000u + (uint32_t)i), 2000);
    EXPECT(lan_in.count == LAN_GAMES);
    /* Many notes from one address, as fast as it likes: only a few are read. */
    int took = 0;
    lan_in.count = 0;
    memset(lan_in.recent, 0, sizeof lan_in.recent);
    for (int i = 0; i < 1000; i++) {
        good.players = (uint8_t)(i % 4);
        int before = lan_in.games[0].players;
        lan_hear_note((const uint8_t*)&good, sizeof good, ana, 5000 + i);
        took += i == 0 || lan_in.games[0].players != before;
    }
    EXPECT(took <= 3);
    lan_in.count = 0;
}

/* The PC's worlds (worlds.c) and the choices they are made with (world_options.c). */
static void test_pc_worlds(void) {
    current = "the PC's worlds";
    char dir[256];
    snprintf(dir, sizeof dir, "/tmp/wardlight-worlds-%d", (int)getpid());
    snprintf(worlds_dir, sizeof worlds_dir, "%s/worlds", dir);
    mkdir(dir, 0755);
    WorldEntry list[WORLDS_MOST];
    EXPECT(worlds_list(list, WORLDS_MOST) == 0);
    /* The one world kept before moves in, with what lay beside it, nothing rewritten. */
    char old[300], path[WORLD_PATH];
    snprintf(old, sizeof old, "%s/world.hpw", dir);
    FILE* f = fopen(old, "wb");
    fputs("the save", f);
    fclose(f);
    snprintf(path, sizeof path, "%s.hotbar", old);
    f = fopen(path, "w");
    fputs("1 2 3", f);
    fclose(f);
    EXPECT(worlds_take_old(old, "Meu mundo"));
    EXPECT(access(old, 0) != 0 && !worlds_take_old(old, "Meu mundo"));
    EXPECT(worlds_list(list, WORLDS_MOST) == 1 && strcmp(list[0].name, "Meu mundo") == 0 && !list[0].creative);
    world_file(path, sizeof path, list[0].id, ".hpw");
    char got[32] = "";
    f = fopen(path, "rb");
    EXPECT(f && fgets(got, sizeof got, f) && strcmp(got, "the save") == 0);
    if (f) fclose(f);
    world_file(path, sizeof path, list[0].id, ".hpw.hotbar");
    EXPECT(access(path, 0) == 0);
    /* A world of each mode, its name kept with any letter, as the phone's files keep them. */
    int chosen[WORLD_OPTIONS];
    WorldProp props[WORLD_PROPS];
    char id[40], hard_id[40];
    world_options_preset(PRESET_HARD, chosen);
    EXPECT(world_options_which(chosen) == PRESET_HARD);
    int n = world_options_props(chosen, props, WORLD_PROPS);
    EXPECT(worlds_create("Ação: #1 = vila", props, n, 4242, hard_id, sizeof hard_id));
    world_file(path, sizeof path, hard_id, ".properties");
    f = fopen(path, "r");
    char line[256], name_line[256] = "";
    while (f && fgets(line, sizeof line, f))
        if (!strncmp(line, "name=", 5)) snprintf(name_line, sizeof name_line, "%s", line);
    if (f) fclose(f);
    EXPECT(strcmp(name_line, "name=A\\u00E7\\u00E3o\\: \\#1 \\= vila\n") == 0);
    world_options_preset(PRESET_CREATIVE, chosen);
    n = world_options_props(chosen, props, WORLD_PROPS);
    EXPECT(worlds_create("", props, n, 7, id, sizeof id) && strcmp(id, hard_id) != 0);
    EXPECT(worlds_list(list, WORLDS_MOST) == 3);
    int found = 0;
    for (int i = 0; i < 3; i++) {
        if (!strcmp(list[i].id, hard_id)) found += strcmp(list[i].name, "Ação: #1 = vila") == 0 && !list[i].creative;
        if (!strcmp(list[i].id, id)) found += list[i].creative; /* peaceful has no sense in creative: kept off, as the phone */
    }
    EXPECT(found == 2);
    /* Opening the hard world: its choices reach the rules, over what was there before. */
    setenv("WARDLIGHT_CREATIVE", "1", 1);
    world_file(path, sizeof path, hard_id, ".hpw");
    EXPECT(world_options_apply(path));
    EXPECT(!getenv("WARDLIGHT_CREATIVE") && !getenv("WARDLIGHT_PEACEFUL"));
    EXPECT(getenv("WARDLIGHT_COLD") && strcmp(getenv("WARDLIGHT_COLD"), "temperature") == 0);
    EXPECT(getenv("WARDLIGHT_FIRE") && strcmp(getenv("WARDLIGHT_FIRE"), "spreads") == 0);
    EXPECT(getenv("WARDLIGHT_SEED") && strcmp(getenv("WARDLIGHT_SEED"), "4242") == 0);
    EXPECT(getenv("WARDLIGHT_SOCIETY") && strcmp(getenv("WARDLIGHT_SOCIETY"), "ask=0 people=12 election=20 lots=8 far=0") == 0);
    /* The creative one: no society, no cold. */
    world_file(path, sizeof path, id, ".hpw");
    EXPECT(world_options_apply(path));
    EXPECT(getenv("WARDLIGHT_CREATIVE") && !getenv("WARDLIGHT_SOCIETY") && !getenv("WARDLIGHT_FIRE"));
    EXPECT(strcmp(getenv("WARDLIGHT_COLD"), "off") == 0);
    /* A save with no file beside it keeps what the command line said. */
    EXPECT(!world_options_apply("/tmp/nowhere/world.hpw") && !world_options_apply(NULL));
    /* Deleting takes the world and what lay beside it; the others stay. */
    world_file(path, sizeof path, hard_id, ".hpw.mods");
    mkdir(path, 0755);
    snprintf(path + strlen(path), sizeof path - strlen(path), "/a.lua");
    f = fopen(path, "w");
    if (f) fclose(f);
    worlds_delete(hard_id);
    world_file(path, sizeof path, hard_id, ".hpw.mods");
    EXPECT(access(path, 0) != 0 && worlds_list(list, WORLDS_MOST) == 2);
    worlds_delete("../escape");
    for (int i = 0; i < 2; i++) worlds_delete(list[i].id);
    EXPECT(worlds_list(list, WORLDS_MOST) == 0);
    unsetenv("WARDLIGHT_CREATIVE");
    unsetenv("WARDLIGHT_PEACEFUL");
    unsetenv("WARDLIGHT_COLD");
    unsetenv("WARDLIGHT_SEED");
    rmdir(worlds_dir);
    rmdir(dir);
}

/* Starting the PC's game again (restart.c), and the addresses its join screen takes (net.c). */
static void test_restart(void) {
    current = "starting again";
    char a0[] = "wardlight", a1[] = "--world", a2[] = "/home/ana/my world.hpw", a3[] = "--host", a4[] = "25000", a5[] = "--password",
         a6[] = "segredo", a7[] = "--fps", a8[] = "60", a9[] = "--join", a10[] = "10.0.0.7";
    char* argv[] = {a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, NULL};
    char address[] = "192.168.0.12:24910";
    char* out[16];
    /* Joining: what said how to play before goes (and the password, which never is an argument). */
    int n = restart_args(11, argv, RESTART_JOIN, address, out, 16);
    EXPECT(n == 7 && out[0] == a0 && out[1] == a1 && out[2] == a2 && out[3] == a7 && out[4] == a8);
    EXPECT(strcmp(out[5], "--join") == 0 && out[6] == address && out[7] == NULL);
    for (int i = 0; i < n; i++) EXPECT(strcmp(out[i], "segredo") != 0 && strcmp(out[i], "--password") != 0);
    /* Hosting, and alone. */
    n = restart_args(11, argv, RESTART_HOST, NULL, out, 16);
    EXPECT(n == 6 && strcmp(out[5], "--host") == 0 && out[6] == NULL);
    n = restart_args(11, argv, RESTART_ALONE, NULL, out, 16);
    EXPECT(n == 5 && out[4] == a8 && out[5] == NULL);
    /* --host with no port: the next argument is not taken for one. */
    char* plain[] = {a0, a3, a7, a8, NULL};
    n = restart_args(4, plain, RESTART_ALONE, NULL, out, 16);
    EXPECT(n == 3 && out[1] == a7 && out[2] == a8);
    /* No room, or joining nowhere: nothing. */
    EXPECT(restart_args(11, argv, RESTART_JOIN, address, out, 6) == -1);
    EXPECT(restart_args(11, argv, RESTART_JOIN, NULL, out, 16) == -1);
    char empty[] = "";
    EXPECT(restart_args(11, argv, RESTART_JOIN, empty, out, 16) == -1);
    /* Another world (the start screen): the old one goes, the new one is named. */
    char other[] = "/home/ana/worlds/w1.hpw";
    n = restart_args(11, argv, RESTART_WORLD, other, out, 16);
    EXPECT(n == 5 && out[1] == a7 && out[2] == a8 && strcmp(out[3], "--world") == 0 && out[4] == other && out[5] == NULL);
    EXPECT(restart_args(11, argv, RESTART_WORLD, empty, out, 16) == -1);
    /* Back to the start screen: no world, no game. */
    n = restart_args(11, argv, RESTART_TITLE, NULL, out, 16);
    EXPECT(n == 3 && out[1] == a7 && out[2] == a8 && out[3] == NULL);

    /* The addresses the join screen takes: the same as the app's (BlocksNetworkTest.kt). */
    char clean[96];
    EXPECT(net_address_clean(" 192.168.0.12 ", clean, sizeof clean) && strcmp(clean, "192.168.0.12") == 0);
    EXPECT(net_address_clean("192.168.0.12:24910", clean, sizeof clean) && strcmp(clean, "192.168.0.12:24910") == 0);
    EXPECT(net_address_clean("ana-pc.local:0007", clean, sizeof clean) && strcmp(clean, "ana-pc.local:7") == 0);
    EXPECT(net_address_clean("wardlight://10.0.0.2/", clean, sizeof clean) && strcmp(clean, "10.0.0.2") == 0);
    EXPECT(net_address_clean("1g580066 2kqe", clean, sizeof clean) && strcmp(clean, "192.168.0.12:24910") == 0); /* a code */
    static const char* bad[] = {"", "   ", "a b", "192.168.0.12:", "192.168.0.12:0", "192.168.0.12:70000", "host:port", ":80",
                                "a..b", ".a", "-a", "a.", "a;rm", "a/b", "\xc3\xa9.local", "1.2.3.4:123456"};
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) EXPECT(!net_address_clean(bad[i], clean, sizeof clean));
    char longer[120];
    memset(longer, 'x', sizeof longer - 1);
    longer[sizeof longer - 1] = 0;
    EXPECT(!net_address_clean(longer, clean, sizeof clean));
}

/* Invite codes: an address and port as twelve symbols, and back. */
static void test_invites(void) {
    current = "invite codes";
    char code[NET_INVITE], address[32];
    /* The app makes the same ones (BlocksNetworkTest.kt). */
    EXPECT(net_invite_make("192.168.0.12", 24910, code));
    printf("invite 192.168.0.12:24910 = %s\n", code);
    EXPECT(strlen(code) == 14 && code[4] == '-' && code[9] == '-' && (code[0] == '0' || code[0] == '1'));
    EXPECT(net_invite_read(code, address, sizeof address) && strcmp(address, "192.168.0.12:24910") == 0);
    EXPECT(net_invite_make("100.101.102.103", 1, code));
    printf("invite 100.101.102.103:1 = %s\n", code);
    EXPECT(net_invite_read(code, address, sizeof address) && strcmp(address, "100.101.102.103:1") == 0);
    /* Every address and port comes back. */
    int back = 0;
    for (int i = 0; i < 2000; i++) {
        char in[32], want[40];
        int port = 1 + (int)(hash3(i, 1, 4) % 65535);
        snprintf(in, sizeof in, "%u.%u.%u.%u", hash3(i, 2, 4) % 256, hash3(i, 3, 4) % 256, hash3(i, 5, 4) % 256, hash3(i, 6, 4) % 256);
        snprintf(want, sizeof want, "%s:%d", in, port);
        back += net_invite_make(in, port, code) && net_invite_read(code, address, sizeof address) && strcmp(address, want) == 0;
    }
    EXPECT(back == 2000);
    /* However it is typed. */
    EXPECT(net_invite_make("10.0.0.7", 24910, code));
    char typed[40];
    int n = 0;
    typed[n++] = ' ';
    for (const char* c = code; *c; c++) {
        if (*c == '-') { typed[n++] = ' '; continue; }
        typed[n++] = *c == '0' ? 'o' : *c == '1' ? 'l' : (char)tolower((unsigned char)*c);
    }
    typed[n] = 0;
    EXPECT(net_invite_read(typed, address, sizeof address) && strcmp(address, "10.0.0.7:24910") == 0);
    /* One symbol wrong is not a code; neither is an address, a name or nothing. */
    int caught = 0;
    for (int i = 0; i < 14; i++) {
        if (code[i] == '-') continue;
        char wrong[NET_INVITE];
        memcpy(wrong, code, sizeof wrong);
        wrong[i] = wrong[i] == 'Z' ? 'Y' : 'Z';
        caught += !net_invite_read(wrong, address, sizeof address);
    }
    EXPECT(caught == 12);
    EXPECT(!net_invite_read("192.168.0.12", address, sizeof address) && !net_invite_read("", address, sizeof address));
    EXPECT(!net_invite_read("ana-pc.local:7", address, sizeof address) && !net_invite_read("ZZZZ-ZZZZ-ZZZZ", address, sizeof address));
    EXPECT(!net_invite_read("0000-0000-0000-0", address, sizeof address) && !net_invite_read("0000-0000-000", address, sizeof address));
    EXPECT(!net_invite_make("192.168.0", 24910, code) && !net_invite_make("192.168.0.256", 24910, code));
    EXPECT(!net_invite_make("192.168.0.12x", 24910, code) && !net_invite_make("192.168.0.12", 0, code));
    EXPECT(!net_invite_make("ana-pc.local", 24910, code) && !net_invite_make("192.168.0.12", 65536, code));
}

/* Groups: put together by the players, for the laboratories and the other side. */
static void test_groups(void) {
    current = "groups";
    static Game gm;
    static SharedIo io[5];
    const float dt = 1 / 60.0f;
    flat_world(3);
    memset(io, 0, sizeof io);
    shared_world = 1;
    game_init(&gm);
    reset_known_players();
    game_share(&gm);
    gm.spawn_x = 24.5f; gm.spawn_y = 4; gm.spawn_z = 24.5f;
    Seat* p[5];
    static const char* names[5] = {"Ana", "Bia", "Caco", "Davi", "Eva"};
    for (int i = 0; i < 5; i++) p[i] = game_join(&gm, 100 + (uint64_t)i, names[i], &io[i]);
    EXPECT(p[0] && p[1] && p[2] && p[3] && p[4]);
    if (!p[4]) return;
#define SEAT_OF(k) ((int)(p[k] - seats))
    /* On their own, a player's group is themselves; with others playing, that is not everyone. */
    EXPECT(group_players(p[0]) == 1 && same_group(p[0], p[0]) && !same_group(p[0], p[1]));
    EXPECT(group_may_cross(p[0])); /* and alone they go where they like */

    /* Ana invites Bia: nothing changes until Bia says yes. */
    EXPECT(group_invite(p[0], SEAT_OF(1)) && p[1]->group_ask == SEAT_OF(0) + 1 && p[1]->group == 0 && p[0]->group == 0);
    EXPECT(!group_invite(p[0], SEAT_OF(0)) && !group_invite(p[0], -1) && !group_invite(p[0], MAX_PLAYERS)); /* not herself, not nobody */
    int empty = -1;
    for (int i = 0; i < MAX_PLAYERS; i++)
        if (!seats[i].used) empty = i;
    EXPECT(empty >= 0 && !group_invite(p[0], empty)); /* nor an empty seat */
    EXPECT(group_accept(p[1]) && same_group(p[0], p[1]) && group_players(p[0]) == 2 && p[0]->group == SEAT_OF(0) + 1);
    EXPECT(p[1]->group_ask == 0 && !group_accept(p[1])); /* an invitation is answered once */
    /* Only the leader invites, and only someone who is in no group. */
    EXPECT(!group_invite(p[1], SEAT_OF(2)) && p[2]->group_ask == 0);
    EXPECT(group_invite(p[2], SEAT_OF(3)) && group_accept(p[3]) && same_group(p[2], p[3]));
    EXPECT(!group_invite(p[0], SEAT_OF(3)) && !group_invite(p[0], SEAT_OF(1)));
    /* Saying no, and an invitation that grows old. */
    EXPECT(group_invite(p[0], SEAT_OF(4)));
    group_decline(p[4]);
    EXPECT(p[4]->group_ask == 0 && !group_accept(p[4]) && p[4]->group == 0);
    EXPECT(group_invite(p[0], SEAT_OF(4)));
    group_tick(p[4], GROUP_ASK_SECONDS - 1);
    EXPECT(p[4]->group_ask != 0);
    group_tick(p[4], 2);
    EXPECT(p[4]->group_ask == 0);
    /* The most a group has is a setting. */
    group_limit = 2;
    EXPECT(!group_invite(p[0], SEAT_OF(4)));
    group_limit = 3;
    EXPECT(group_invite(p[0], SEAT_OF(4)));
    group_limit = 2; /* lowered while the invitation stands: it no longer fits */
    EXPECT(!group_accept(p[4]) && p[4]->group == 0);
    group_limit = GROUP_MOST;
    EXPECT(group_invite(p[0], SEAT_OF(4)) && group_accept(p[4]) && group_players(p[0]) == 3);

    /* Asked for through SharedIo, as the menu does: Davi leaves his group, and two is no group any more. */
    io[3].group_ask = GROUP_ASK_LEAVE;
    io[3].group_asks++;
    me = p[3];
    step_group(&io[3], dt);
    EXPECT(p[3]->group == 0 && p[2]->group == 0);
    step_group(&io[3], dt); /* asked once, done once */
    /* Ana invites Davi and Caco through it, and they answer. */
    io[0].group_ask = GROUP_ASK_INVITE | SEAT_OF(3) << 8;
    io[0].group_asks++;
    me = p[0];
    step_group(&io[0], dt);
    EXPECT(p[3]->group_ask == SEAT_OF(0) + 1);
    io[3].group_ask = GROUP_ASK_ACCEPT;
    io[3].group_asks++;
    me = p[3];
    step_group(&io[3], dt);
    EXPECT(same_group(p[0], p[3]) && group_players(p[0]) == 4);
    io[0].group_ask = GROUP_ASK_INVITE | SEAT_OF(2) << 8;
    io[0].group_asks++;
    me = p[0];
    step_group(&io[0], dt);
    io[2].group_ask = GROUP_ASK_DECLINE;
    io[2].group_asks++;
    me = p[2];
    step_group(&io[2], dt);
    EXPECT(p[2]->group_ask == 0 && p[2]->group == 0);
    io[2].group_ask = 99 | 200 << 8; /* nonsense asks for nothing */
    io[2].group_asks++;
    step_group(&io[2], dt);
    io[2].group_ask = GROUP_ASK_INVITE | 200 << 8; /* nor does inviting a seat there is not */
    io[2].group_asks++;
    step_group(&io[2], dt);
    EXPECT(p[2]->group == 0 && group_players(p[0]) == 4);

    /* What each one's group panel shows (SharedIo.group_seats): Ana leads Bia, Davi and Eva; Caco is alone. */
    uint8_t seen[MAX_PLAYERS];
    group_seen(p[0], seen);
    EXPECT(seen[SEAT_OF(0)] == (GROUP_SEEN_PLAYS | GROUP_SEEN_YOU | GROUP_SEEN_LEADS));
    EXPECT(seen[SEAT_OF(1)] == (GROUP_SEEN_PLAYS | GROUP_SEEN_WITH_YOU) && seen[SEAT_OF(4)] == (GROUP_SEEN_PLAYS | GROUP_SEEN_WITH_YOU));
    EXPECT(seen[SEAT_OF(2)] == (GROUP_SEEN_PLAYS | GROUP_SEEN_INVITABLE)); /* she leads, there is room, he is alone */
    EXPECT(empty >= 0 && seen[empty] == 0);
    group_seen(p[1], seen); /* Bia does not lead: she invites nobody */
    EXPECT(seen[SEAT_OF(0)] == (GROUP_SEEN_PLAYS | GROUP_SEEN_WITH_YOU | GROUP_SEEN_LEADS) && seen[SEAT_OF(2)] == GROUP_SEEN_PLAYS);
    EXPECT(seen[SEAT_OF(1)] == (GROUP_SEEN_PLAYS | GROUP_SEEN_YOU));
    group_seen(p[2], seen); /* Caco sees a group he is not in, and nobody to invite: they are all in it */
    EXPECT(seen[SEAT_OF(0)] == (GROUP_SEEN_PLAYS | GROUP_SEEN_OTHER | GROUP_SEEN_LEADS) && seen[SEAT_OF(3)] == (GROUP_SEEN_PLAYS | GROUP_SEEN_OTHER));
    EXPECT(seen[SEAT_OF(2)] == (GROUP_SEEN_PLAYS | GROUP_SEEN_YOU));
    EXPECT(group_invite(p[0], SEAT_OF(2)));
    group_seen(p[0], seen);
    EXPECT(seen[SEAT_OF(2)] == (GROUP_SEEN_PLAYS | GROUP_SEEN_WAITING)); /* asked: not again */
    group_seen(p[2], seen);
    EXPECT(seen[SEAT_OF(0)] == (GROUP_SEEN_PLAYS | GROUP_SEEN_OTHER | GROUP_SEEN_LEADS | GROUP_SEEN_ASKS_YOU));
    group_decline(p[2]);
    group_limit = 4; /* a full group invites nobody */
    group_seen(p[0], seen);
    EXPECT(seen[SEAT_OF(2)] == GROUP_SEEN_PLAYS);
    group_limit = GROUP_MOST;

    /* Going where a group goes: those of it who are here must be close by. Who is in no group does not count. */
    for (int i = 0; i < 5; i++) p[i]->body = (Player){20.5f + i, 4, 20.5f, 0, 0, 0, 0};
    Seat* going[MAX_PLAYERS];
    EXPECT(group_may_cross(p[0]) && group_may_cross(p[2]) && group_members_here(p[0], going) == 4);
    EXPECT(group_members_here(p[2], going) == 1 && going[0] == p[2]);
    p[4]->body.x = 45.5f;
    EXPECT(!group_may_cross(p[0]) && !group_may_cross(p[4]) && group_may_cross(p[2]));
    p[4]->body.x = 24.5f;
    EXPECT(group_invite(p[0], SEAT_OF(2)) && group_accept(p[2]) && group_players(p[0]) == 5);
    EXPECT(group_may_cross(p[0]) && group_may_cross(p[3]) && group_members_here(p[3], going) == 5);
    p[2]->body.x = 45.5f;
    EXPECT(!group_may_cross(p[0]));
    p[2]->dim = 1; /* somewhere else altogether (dragged away, say): the others are not held back */
    EXPECT(group_may_cross(p[0]) && group_members_here(p[0], going) == 4 && group_players(p[0]) == 5);
    p[2]->dim = 0;
    p[2]->body.x = 22.5f;

    /* The leader stops playing: the lead passes on, the group stays; what she asked goes with her. */
    Seat* extra = NULL;
    game_leave(&gm, p[2]);
    EXPECT(group_players(p[0]) == 4 && group_may_cross(p[0])); /* only who is playing counts */
    extra = game_join(&gm, 102, "Caco", &io[2]);
    EXPECT(extra && extra->group == 0 && group_may_cross(p[0]));
    EXPECT(group_invite(p[0], (int)(extra - seats)));
    game_leave(&gm, p[0]);
    EXPECT(extra && extra->group_ask == 0);
    EXPECT(same_group(p[1], p[3]) && same_group(p[1], p[4]) && group_players(p[1]) == 3 && p[1]->group != SEAT_OF(0) + 1);
    int lead = p[1]->group - 1;
    EXPECT(lead >= 0 && seats[lead].used && seats[lead].group == lead + 1);
    EXPECT(extra && group_invite(&seats[lead], (int)(extra - seats)) && group_accept(extra) && group_players(p[1]) == 4);
    /* One by one they leave, and the last two are no group. */
    group_leave(p[4]);
    group_leave(extra);
    EXPECT(group_players(p[1]) == 2 && p[4]->group == 0);
    group_leave(p[3]);
    EXPECT(p[1]->group == 0 && p[3]->group == 0 && group_players(p[1]) == 1);
    /* A new game starts with nobody in a group. */
    game_init(&gm);
    int grouped = 0;
    for (int i = 0; i < MAX_PLAYERS; i++) grouped += seats[i].group || seats[i].group_ask;
    EXPECT(grouped == 0 && group_may_cross(&seats[0])); /* alone: the group is the player */
#undef SEAT_OF
    shared_world = 0;
    reset_known_players();
}

/* A group at the portal: its members go to the other side, the rest of the world stays. */
/* A member may choose to stay: the group goes through the portal without
 * them, and they do not hold it back; asked for from a client too. */
static void test_group_stays(void) {
    current = "groups, staying behind";
    static Game gm;
    static SharedIo io[3];
    const float dt = 1 / 60.0f;
    flat_world(4);
    night_limit = 0;
    creature_count = 0;
    for (int i = 0; i < MAX_NIGHT; i++) night[i].alive = 0;
    memset(io, 0, sizeof io);
    shared_world = 1;
    goal_flags = 0;
    game_init(&gm);
    reset_survivors();
    reset_chests();
    reset_drops();
    reset_known_players();
    find_beacons();
    game_share(&gm);
    gm.spawn_x = 32.5f; gm.spawn_y = 4; gm.spawn_z = 32.5f;
    memset(notes_in, 0, sizeof notes_in);
    portal_here = 1;
    portal_x = 20.5f; portal_y = 4; portal_z = 20.5f; portal_yaw = 0;
    static const char* names[3] = {"Ana", "Bia", "Caco"};
    Seat* p[3];
    for (int i = 0; i < 3; i++) p[i] = game_join(&gm, 300 + (uint64_t)i, names[i], &io[i]);
    EXPECT(p[0] && p[1] && p[2]);
    if (!p[2]) return;
    EXPECT(group_invite(p[0], (int)(p[1] - seats)) && group_accept(p[1]));
    EXPECT(group_invite(p[0], (int)(p[2] - seats)) && group_accept(p[2]) && group_players(p[0]) == 3);
    p[0]->body = (Player){20.5f, 4, 20.5f, 0, 0, 0, 0}; /* Ana in the portal */
    p[1]->body = (Player){24.5f, 4, 22.5f, 0, 0, 0, 0}; /* Bia beside her */
    p[2]->body = (Player){55.5f, 4, 55.5f, 0, 0, 0, 0}; /* Caco far off, building */
    for (int i = 0; i < 3; i++) p[i]->grab_grace = 0;
    Seat* going[MAX_PLAYERS];
    EXPECT(!group_may_cross(p[0]) && group_members_here(p[0], going) == 3);

    /* Caco says he stays, from his group screen (through SharedIo, as a client's asks reach the host): the group no longer waits for him. */
    io[2].group_ask = GROUP_ASK_STAY;
    io[2].group_asks++;
    me = p[2];
    step_group(&io[2], dt);
    EXPECT(p[2]->group_stays == 1 && group_staying_bits() == 1 << (int)(p[2] - seats));
    EXPECT(group_may_cross(p[0]) && group_members_here(p[0], going) == 2 && going[0] != p[2] && going[1] != p[2]);
    EXPECT(group_players(p[0]) == 3 && same_group(p[0], p[2])); /* still of the group */
    /* Bia, beside the portal, also says she stays: Ana alone goes, and neither holds her back. */
    io[1].group_ask = GROUP_ASK_STAY;
    io[1].group_asks++;
    me = p[1];
    step_group(&io[1], dt);
    EXPECT(group_members_here(p[0], going) == 1 && going[0] == p[0]);
    EXPECT(group_members_here(p[1], going) == 1 && going[0] == p[1]); /* who stays and walks in goes alone, taking nobody */
    io[1].group_ask = GROUP_ASK_GO;
    io[1].group_asks++;
    step_group(&io[1], dt);
    EXPECT(p[1]->group_stays == 0 && group_members_here(p[0], going) == 2);

    /* Ana walks in: Ana and Bia go; Caco stays in the world, and no one was told to wait. */
    game_for(&gm, p[0]);
    step_grab(&gm, &io[0], dt, 0);
    int there = p[0]->dim;
    EXPECT(there != 0 && p[1]->dim == there && p[2]->dim == 0 && io[0].portal_waits == 0);
    /* Caco changes his mind and follows on his own: the others, elsewhere, do not hold him back. */
    io[2].group_ask = GROUP_ASK_GO;
    io[2].group_asks++;
    me = p[2];
    step_group(&io[2], dt);
    EXPECT(p[2]->group_stays == 0 && group_may_cross(p[2]) && group_members_here(p[2], going) == 1);
    p[2]->body = (Player){20.5f, 4, 20.5f, 0, 0, 0, 0};
    game_for(&gm, p[2]);
    step_grab(&gm, &io[2], dt, 0);
    EXPECT(p[2]->dim == there);
    game_at(&gm, 0);

    /* Leaving the group forgets the choice; joining one starts going with it. */
    p[2]->group_stays = 1;
    group_leave(p[2]);
    EXPECT(p[2]->group_stays == 0);
    p[2]->group_stays = 1;
    EXPECT(group_invite(p[0], (int)(p[2] - seats)) && group_accept(p[2]) && p[2]->group_stays == 0);

    /* Through the network: the ask leaves a client in its input (MSG_INPUT), the host takes it into the player's
     * SharedIo and the rules answer; the state the host sends carries the choice back, and the client mends it. */
    static SharedIo client_io, host_side;
    static uint8_t sent[IO_SIZE], packed[IO_SIZE], host_has[IO_SIZE], delta[IO_SIZE + IO_SIZE / 16384 + 16];
    memset(sent, 0, sizeof sent);
    memset(host_has, 0, sizeof host_has);
    host_side = io[2];
    client_io = io[2];
    client_io.group_ask = GROUP_ASK_STAY;
    client_io.group_asks++;
    size_t app = io_app_bytes();
    io_app_pack(&client_io, packed);
    size_t size = net_encode_delta(sent, packed, app, delta);
    EXPECT(net_decode_delta(host_has, app, delta, size));
    SharedIo from = host_side;
    io_app_unpack(&from, host_has);
    net_take_input(&host_side, &from);
    me = p[2];
    step_group(&host_side, dt);
    EXPECT(p[2]->group_stays == 1);
    net_pieces_init(&gm);
    uint8_t* state = malloc(net_state_size);
    EXPECT(state != NULL);
    if (state) {
        SharedIo back = {0};
        net_people_make();
        net_you_are(p[2]);
        net_gather(state, &host_side);
        p[2]->group_stays = 0;
        seats[0].group_stays = 7; /* nonsense the client mends */
        uint8_t* people = net_piece_in(state, net_people);
        EXPECT(people != NULL);
        if (people) {
            int seven = 7;
            memcpy(people + offsetof(SeatShown, group_stays), &seven, sizeof seven);
        }
        client.state = state;
        client.state_size = net_state_size;
        client.seat = (int)(p[2] - seats);
        client_apply(&gm, &back);
        EXPECT(p[2]->group_stays == 1 && seats[0].group_stays == 1);
        client.state = NULL;
        free(state);
        for (int i = 0; i < MAX_PLAYERS; i++) seats[i].io = NULL;
    }
    memset(&client, 0, sizeof client);
    client.conn.sock = NET_NO_SOCKET;
    portal_here = 0;
    shared_world = 0;
    reset_known_players();
}

static void test_group_crossing(void) {
    current = "groups, crossing";
    static Game gm;
    static SharedIo io[4];
    const float dt = 1 / 60.0f;
    flat_world(4);
    night_limit = 0;
    creature_count = 0;
    for (int i = 0; i < MAX_NIGHT; i++) night[i].alive = 0;
    memset(io, 0, sizeof io);
    shared_world = 1;
    goal_flags = 0;
    game_init(&gm);
    reset_survivors();
    reset_chests();
    reset_drops();
    reset_known_players();
    find_beacons();
    game_share(&gm);
    gm.spawn_x = 32.5f; gm.spawn_y = 4; gm.spawn_z = 32.5f;
    memset(notes_in, 0, sizeof notes_in);
    portal_here = 1;
    portal_x = 20.5f; portal_y = 4; portal_z = 20.5f; portal_yaw = 0;
    static const char* names[4] = {"Ana", "Bia", "Caco", "Davi"};
    Seat* p[4];
    for (int i = 0; i < 4; i++) p[i] = game_join(&gm, 200 + (uint64_t)i, names[i], &io[i]);
    EXPECT(p[0] && p[1] && p[2] && p[3]);
    if (!p[3]) return;
    uint32_t home = net_world_sum();
    /* Ana, Bia and Caco are a group; Davi is not. */
    EXPECT(group_invite(p[0], (int)(p[1] - seats)) && group_accept(p[1]));
    EXPECT(group_invite(p[0], (int)(p[2] - seats)) && group_accept(p[2]) && group_players(p[0]) == 3);
    p[0]->body = (Player){20.5f, 4, 20.5f, 0, 0, 0, 0}; /* Ana in the portal */
    p[1]->body = (Player){24.5f, 4, 22.5f, 0, 0, 0, 0}; /* Bia beside her */
    p[2]->body = (Player){55.5f, 4, 55.5f, 0, 0, 0, 0}; /* Caco far off */
    p[3]->body = (Player){21.5f, 4, 21.5f, 0, 0, 0, 0}; /* Davi right there, in no group */
    for (int i = 0; i < 4; i++) p[i]->grab_grace = 0;

    /* With Caco far, the portal stays shut and Ana's screen says why, once for each time she walks in. */
    game_for(&gm, p[0]);
    step_grab(&gm, &io[0], dt, 0);
    EXPECT(p[0]->dim == 0 && io[0].portal_waits == 1 && io[1].portal_waits == 0);
    game_for(&gm, p[0]);
    step_grab(&gm, &io[0], dt, 0);
    EXPECT(io[0].portal_waits == 1);
    p[0]->body.x = 30.5f;
    game_for(&gm, p[0]);
    step_grab(&gm, &io[0], dt, 0);
    p[0]->body.x = 20.5f;
    game_for(&gm, p[0]);
    step_grab(&gm, &io[0], dt, 0);
    EXPECT(io[0].portal_waits == 2 && p[0]->dim == 0);

    /* Caco comes: the three go, each a step from the next, and Davi and the world stay. */
    p[2]->body = (Player){22.5f, 4, 23.5f, 0, 0, 0, 0};
    p[0]->body.x = 30.5f;
    game_for(&gm, p[0]);
    step_grab(&gm, &io[0], dt, 0);
    p[0]->body.x = 20.5f;
    game_for(&gm, p[0]);
    step_grab(&gm, &io[0], dt, 0);
    int there = p[0]->dim;
    EXPECT(there != 0 && dims[there].kind == DIM_OTHER && p[1]->dim == there && p[2]->dim == there && p[3]->dim == 0);
    EXPECT(io[0].portal_waits == 2 && me == p[0] && here_i == there);
    EXPECT(p[0]->body.x != p[1]->body.x || p[0]->body.z != p[1]->body.z);
    EXPECT(p[1]->home_x == 24.5f && p[2]->home_x == 22.5f && p[3]->body.x == 21.5f); /* where each comes back to */
    act_in(0);
    EXPECT(net_world_sum() == home && seats_in(0) == 1 && seats_in(there) == 3);
    /* Davi walks in on his own and finds them in the same place. */
    p[3]->body = (Player){20.5f, 4, 20.5f, 0, 0, 0, 0};
    game_for(&gm, p[3]);
    step_grab(&gm, &io[3], dt, 0);
    EXPECT(p[3]->dim == there && same_group(p[0], p[1]) && !same_group(p[0], p[3]));

    /* Bia dragged away later goes alone, group or not; the others at the portal are not held back by her. */
    for (int i = 0; i < 4; i++) leave_other_side(p[i], 0, gm.spawn_x, gm.spawn_y, gm.spawn_z);
    EXPECT(seats_in(0) == 4);
    p[1]->body = (Player){50.5f, 4, 50.5f, 0, 0, 0, 0};
    game_for(&gm, p[1]);
    night[0] = (Creature){.x = 50.5f, .y = 4, .z = 51.5f, .alive = 1, .kind = KIND_NIGHT};
    p[1]->grab_by = 0;
    p[1]->grab_time = GRAB_SECONDS;
    step_grab(&gm, &io[1], dt, 0);
    EXPECT(p[1]->dim != 0 && p[0]->dim == 0 && p[2]->dim == 0);
    p[0]->body = (Player){20.5f, 4, 20.5f, 0, 0, 0, 0};
    p[2]->body = (Player){22.5f, 4, 21.5f, 0, 0, 0, 0};
    p[0]->grab_grace = p[2]->grab_grace = 0;
    p[0]->at_portal = 0;
    game_for(&gm, p[0]);
    step_grab(&gm, &io[0], dt, 0);
    EXPECT(p[0]->dim == p[1]->dim && p[2]->dim == p[1]->dim && io[0].portal_waits == 2); /* the two fetch her together */

    for (int i = 0; i < 4; i++) game_leave(&gm, p[i]);
    shared_world = 0;
    portal_here = 0;
    game_init(&gm);
    reset_known_players();
}

/* The other side with several players: a place beside the world. Whoever
 * is dragged goes alone, the others follow through the portal, and each
 * comes back by the light. */
static void test_other_side_group(void) {
    current = "the other side, with friends";
    static Game gm;
    static SharedIo io_a, io_b, io_c;
    const float dt = 1 / 60.0f;
    flat_world(4);
    night_limit = 0;
    creature_count = 0;
    for (int i = 0; i < MAX_NIGHT; i++) night[i].alive = 0;
    memset(&io_a, 0, sizeof io_a);
    memset(&io_b, 0, sizeof io_b);
    memset(&io_c, 0, sizeof io_c);
    shared_world = 1;
    goal_flags = 0;
    game_init(&gm);
    reset_survivors();
    reset_chests();
    reset_drops();
    reset_known_players();
    find_beacons();
    game_share(&gm);
    gm.spawn_x = 32.5f; gm.spawn_y = 4; gm.spawn_z = 32.5f;
    put_haven(44, 32, 0); /* where the Light stands, near the start */
    memset(notes_in, 0, sizeof notes_in);
    portal_here = 1;
    portal_x = 20.5f; portal_y = 4; portal_z = 20.5f; portal_yaw = 0;
    Seat* a = game_join(&gm, 11, "Ana", &io_a);
    Seat* b = game_join(&gm, 22, "Bia", &io_b);
    EXPECT(a && b);
    if (!a || !b) return;
    uint32_t home = net_world_sum();
    size_t home_bytes = dims_bytes();
    EXPECT(home_bytes == columns_bytes(&dims[0]));
    a->body = (Player){10.5f, 4, 10.5f, 0, 0, 0, 0};
    b->body = (Player){50.5f, 4, 50.5f, 0, 0, 0, 0};

    /* Dragged away: the one taken goes alone, and the world stays for the other. */
    night[0] = (Creature){.x = 10.5f, .y = 4, .z = 11.5f, .alive = 1, .kind = KIND_NIGHT};
    night[1] = (Creature){.x = 50.5f, .y = 4, .z = 52.5f, .alive = 1, .kind = KIND_NIGHT};
    a->grab_by = 0;
    a->grab_time = GRAB_SECONDS;
    game_for(&gm, a);
    step_grab(&gm, &io_a, dt, 0);
    int there = a->dim;
    EXPECT(there != 0 && dims[there].kind == DIM_OTHER && io_a.takes == 1 && a->grab_by < 0 && b->dim == 0 && b->body.x == 50.5f);
    EXPECT(away && here_i == there && net_world_sum() != home); /* the rules act for Ana, over there */
    EXPECT(a->home_x == 10.5f && a->home_z == 10.5f && fabsf(a->body.x - WX / 2) < 2 && !collides(a->body.x, a->body.y, a->body.z));
    EXPECT(note_here[NOTE_AWAY] && !portal_here && beacon_y[0] < 0);
    game_for(&gm, b);
    EXPECT(!away && here_i == 0);
    EXPECT(net_world_sum() == home);
    EXPECT(portal_here && !note_here[NOTE_AWAY]);
    EXPECT(!night[0].alive && night[1].alive); /* the one that took her went with her; the other is still about */
    EXPECT(dims_bytes() == home_bytes + columns_bytes(&dims[there]) + forms_bytes(&dims[there]));

    /* Each place has its own blocks, chests and creatures. */
    game_for(&gm, a);
    set_block(40, 30, 40, CHEST);
    chest_placed(40, 30, 40);
    night[3] = (Creature){.x = 40.5f, .y = 31, .z = 40.5f, .alive = 1, .kind = KIND_NIGHT};
    EXPECT(block_at(40, 30, 40) == CHEST && chest_at(40, 30, 40) >= 0);
    game_for(&gm, b);
    EXPECT(block_at(40, 30, 40) == AIR && chest_at(40, 30, 40) < 0 && !night[3].alive && net_world_sum() == home);
    EXPECT(nearest_seat(40, 40) == b && seats_in(0) == 1 && seats_in(there) == 1);
    game_for(&gm, a);
    EXPECT(nearest_seat(50, 50) == a && night_target(50, 50) == a); /* nobody there but her */

    /* What a host sends each player is what is in the place they are in. */
    net_pieces_init(&gm);
    uint8_t *state_there = malloc(net_state_size), *state_home = malloc(net_state_size);
    size_t night_at = 0;
    int night_piece = -1, own = 0;
    for (int i = 0; i < net_piece_count; i++) {
        if (net_pieces[i].at == (void*)night_of(0)) night_piece = i;
        if (night_piece < 0) night_at += net_pieces[i].size;
        own += net_pieces[i].step != 0;
    }
    EXPECT(night_piece >= 0 && net_pieces[night_piece].step == (ptrdiff_t)sizeof creatures_in[0] && own >= 20);
    EXPECT(state_there && state_home);
    if (state_there && state_home && night_piece >= 0) {
        Creature seen;
        game_for(&gm, a);
        net_gather(state_there, &io_a);
        game_for(&gm, b);
        net_gather(state_home, &io_b);
        memcpy(&seen, state_there + night_at + 3 * sizeof seen, sizeof seen);
        EXPECT(seen.alive && seen.x == 40.5f);
        memcpy(&seen, state_home + night_at + 3 * sizeof seen, sizeof seen);
        EXPECT(!seen.alive);
        memcpy(&seen, state_home + night_at + 1 * sizeof seen, sizeof seen);
        EXPECT(seen.alive && seen.x == 50.5f);
    }
    free(state_there);
    free(state_home);

    /* Someone who sits down meanwhile is in the world. */
    Seat* c = game_join(&gm, 33, "Caco", &io_c);
    EXPECT(c && c->dim == 0 && c->body.x == gm.spawn_x && c->body.z == gm.spawn_z);
    /* A save made now is of the world, with everyone where they are in it or left it. */
    EXPECT(save_world(tmp_path("group.hpbw")));
    EXPECT(owner_kept.x == 10.5f && owner_kept.z == 10.5f && known_player(22) && known_player(22)->x == 50.5f);
    EXPECT(known_player(33) && known_player(33)->x == gm.spawn_x);

    /* A whole step with players in two places: each place steps on its own. */
    night_limit = 10;
    for (int i = 0; i < 300; i++) game_step_all(&gm, dt);
    night_limit = 0;
    EXPECT(a->dim == there && b->dim == 0 && here_i == a->dim); /* the rules are left acting for the first player */
    game_for(&gm, b);
    EXPECT(net_world_sum() == home);
    for (int d = 0; d < MAX_DIMS; d++)
        for (int i = 0; i < MAX_NIGHT; i++) night_of(d)[i].alive = 0;
    a->grab_by = b->grab_by = -1;
    if (c) c->grab_by = -1;

    /* The friend goes after her through the portal: the same place. */
    b->body = (Player){20.5f, 4, 20.5f, 0, 0, 0, 0};
    b->grab_grace = 0;
    game_for(&gm, b);
    step_grab(&gm, &io_b, dt, 0);
    EXPECT(b->dim == there && io_b.takes == 0 && b->home_x == 20.5f && fabsf(b->body.z - WZ / 2) < 2);
    EXPECT((a->body.x != b->body.x || a->body.z != b->body.z) && !collides(b->body.x, b->body.y, b->body.z));
    EXPECT(seats_in(there) == 2 && seats_in(0) == 1);

    /* Fainting over there counts as being caught: awake
     * in the Light, the bag left over there where they fell. */
    b->inventory[STONE] = 3;
    b->health = 0;
    float fell_x = b->body.x, fell_z = b->body.z;
    game_for(&gm, b);
    step_health(&gm, &io_b, dt, 0, 0, 0);
    EXPECT(b->dim == 0 && here_i == 0 && io_b.deaths == 1 && fabsf(b->body.x - haven_x - 0.5f) < 3 && fabsf(b->body.z - haven_z - 0.5f) < 3 &&
           b->health == MAX_HEALTH);
    EXPECT(b->bag_here && b->bag_away && b->bag[STONE] == 3 && b->bag_x == fell_x && b->bag_z == fell_z && a->dim == there);
    b->bag_here = b->bag_away = 0;
    memset(b->bag, 0, sizeof b->bag);
    b->body = (Player){20.5f, 4, 20.5f, 0, 0, 0, 0}; /* and through the portal again */
    b->grab_grace = 0;
    step_grab(&gm, &io_b, dt, 0);
    EXPECT(b->dim == there && b->home_x == 20.5f);

    /* Caught again over there: a death. What she carried stays there, in a
     * bag where it happened; she wakes in the Light, and the friend stays. */
    a->body.x += 20;
    a->inventory[STONE] = 4;
    float caught_x = a->body.x, caught_z = a->body.z;
    game_for(&gm, a);
    night[0] = (Creature){.x = a->body.x, .y = a->body.y, .z = a->body.z + 1, .alive = 1, .kind = KIND_NIGHT};
    a->grab_by = 0;
    a->grab_time = GRAB_SECONDS;
    step_grab(&gm, &io_a, dt, 0);
    EXPECT(a->dim == 0 && io_a.deaths == 1 && a->grab_by < 0 && fabsf(a->body.x - haven_x - 0.5f) < 3 &&
           fabsf(a->body.z - haven_z - 0.5f) < 3 && !collides(a->body.x, a->body.y, a->body.z));
    EXPECT(a->inventory[STONE] == 0 && a->bag_here && a->bag_away && a->bag[STONE] == 4 && fabsf(a->bag_x - caught_x) < 1 && fabsf(a->bag_z - caught_z) < 1); /* where she was held */
    EXPECT(!bag_in_place(a)); /* not in the world: over there */
    EXPECT(b->dim == there && here_i == 0);
    a->bag_here = a->bag_away = 0;
    memset(a->bag, 0, sizeof a->bag);

    /* One who leaves the game from there is kept where they left the world. */
    game_leave(&gm, b);
    EXPECT(known_player(22)->x == 20.5f && known_player(22)->z == 20.5f);
    /* Nobody is there any more: it is gone, and the next visit finds another. */
    EXPECT(dim_find(DIM_OTHER, 0) < 0 && dims_bytes() == home_bytes);
    int born = dims[there].born;
    b = game_join(&gm, 22, "Bia", &io_b);
    EXPECT(b && b->dim == 0 && b->body.x == 20.5f);
    if (!b) return;

    /* The Light's rift brings back the one who walks into it, to the Light in the world. */
    a->body = (Player){20.5f, 4, 20.5f, 0, 0, 0, 0};
    a->grab_grace = 0;
    game_for(&gm, a);
    step_grab(&gm, &io_a, dt, 0);
    b->body = (Player){20.5f, 4, 20.5f, 0, 0, 0, 0};
    b->grab_grace = 0;
    game_for(&gm, b);
    step_grab(&gm, &io_b, dt, 0);
    there = a->dim;
    EXPECT(there != 0 && b->dim == there && dims[there].born != born);
    b->body.x = exit_x; b->body.y = exit_y; b->body.z = exit_z;
    b->grab_grace = 0;
    step_grab(&gm, &io_b, dt, 0);
    EXPECT(b->dim == 0 && a->dim == there && here_i == 0);
    EXPECT(fabsf(b->body.x - haven_x - 0.5f) < 3 && fabsf(b->body.z - haven_z - 0.5f) < 3 && !collides(b->body.x, b->body.y, b->body.z));

    /* With everyone elsewhere, the world's blocks are put away, and wait. */
    b->body = (Player){20.5f, 4, 20.5f, 0, 0, 0, 0};
    b->grab_grace = 0;
    step_grab(&gm, &io_b, dt, 0);
    if (c) {
        c->body = (Player){20.5f, 4, 20.5f, 0, 0, 0, 0};
        c->grab_grace = 0;
        game_for(&gm, c);
        step_grab(&gm, &io_c, dt, 0);
    }
    EXPECT(seats_in(0) == 0 && seats_in(there) == 3);
    dims[0].woken = 0;
    dims_tidy();
    size_t there_bytes = columns_bytes(&dims[there]) + forms_bytes(&dims[there]);
    EXPECT(dim_block_bytes(&dims[0]) < 16 * 200 && dims_bytes() < there_bytes + 16 * 200);
    printf("  a flat world of 4 x 4 chunks put away: %zu bytes (in memory: %zu)\n", dim_block_bytes(&dims[0]), home_bytes);
    /* A save made meanwhile writes them as they wait. */
    EXPECT(save_world(tmp_path("group.hpbw")) && dims[0].woken == 0 && dim_block_bytes(&dims[0]) < 16 * 200);
    for (int i = 0; i < 120; i++) game_step_all(&gm, dt);
    EXPECT(dims[0].woken == 0); /* nothing touches a place nobody is in */
    /* Whoever comes back finds the world as it was. */
    game_for(&gm, a);
    leave_other_side(a, 0, gm.spawn_x, gm.spawn_y, gm.spawn_z);
    EXPECT(a->dim == 0 && here_i == 0 && net_world_sum() == home && dims[0].woken < 16); /* a sum only looks */
    EXPECT(world_sum() == home && dims[0].woken == 16);                                  /* reading the blocks brings them back */

    /* When the last one leaves from there, the place goes too. */
    game_leave(&gm, a);
    game_leave(&gm, b);
    EXPECT(dim_find(DIM_OTHER, 0) >= 0);
    if (c) game_leave(&gm, c);
    EXPECT(dim_find(DIM_OTHER, 0) < 0 && seats_used() == 0);
    EXPECT(io_a.portal_waits == 0 && io_b.portal_waits == 0); /* nobody here is in a group: the portal waits for nobody */
    act_in(0);
    EXPECT(net_world_sum() == home);
    EXPECT(known_player(22)->x == 20.5f && known_player(33)->x == 20.5f); /* where they stepped into the portal */

    shared_world = 0;
    portal_here = 0;
    game_init(&gm);
    reset_known_players();
}

/* 1 when nothing in the game's memory or in io could lead whoever draws
 * or sounds it outside a table. */
static int state_fits(const Game* gm, const SharedIo* io) {
    int ok = gm->day_seconds >= 1 && isfinite(gm->spawn_x) && isfinite(gm->spawn_y) && isfinite(gm->spawn_z);
    for (int i = 0; i < MAX_PLAYERS; i++) {
        const Seat* s = &seats[i];
        ok = ok && (s->used == 0 || s->used == 1) && memchr(s->name, 0, PLAYER_NAME) != NULL;
        ok = ok && isfinite(s->body.x) && isfinite(s->body.y) && isfinite(s->body.z) && isfinite(s->body.yaw);
        ok = ok && fabsf(s->body.pitch) <= 1.6f && s->health >= 0 && s->health <= MAX_HEALTH && s->food >= 0 && s->food <= MAX_FOOD;
        ok = ok && s->warmth >= 0 && s->warmth <= MAX_WARMTH && s->grab_by >= -1 && s->grab_by < MAX_NIGHT;
        ok = ok && s->chest_open >= -1 && s->chest_open < MAX_CHESTS && s->tip_now >= 0 && s->tip_now <= TIPS;
        ok = ok && s->mist >= 0 && s->mist <= 1 && s->sanctuary >= 0 && s->sanctuary <= 1 && isfinite(s->bag_x);
        ok = ok && s->heard.who >= 0 && s->heard.who <= CAST_COUNT && s->heard.index >= 0 && s->heard.index < MAX_SURVIVORS;
        for (int t = 0; t < THING_TYPES; t++) ok = ok && s->inventory[t] <= MAX_CARRIED && s->bag[t] <= MAX_CARRIED;
        const float* sky = (const float*)&s->sk;
        for (size_t k = 0; k < sizeof(Sky) / sizeof(float); k++) ok = ok && isfinite(sky[k]);
    }
    ok = ok && day_time >= 0 && day_time <= 1 && time_lock >= -1 && time_lock <= 1 && isfinite(play_seconds);
    ok = ok && creature_count >= 0 && creature_count <= MAX_CREATURES && night_limit >= 0 && night_limit <= MAX_NIGHT;
    ok = ok && survivor_count >= 0 && survivor_count <= MAX_SURVIVORS && pickup_count >= 0 && pickup_count <= MAX_PICKUPS;
    ok = ok && reunion_step >= 0 && reunion_step <= 3 && (portal_here == 0 || portal_here == 1) && isfinite(portal_x);
    for (int i = 0; i < MAX_CREATURES + MAX_NIGHT + MAX_SURVIVORS; i++) {
        const Creature* c = i < MAX_CREATURES ? &creatures[i] : i < MAX_CREATURES + MAX_NIGHT ? &night[i - MAX_CREATURES]
                                                              : &survivors[i - MAX_CREATURES - MAX_NIGHT].body;
        ok = ok && isfinite(c->x) && isfinite(c->y) && isfinite(c->z) && isfinite(c->yaw) && isfinite(c->phase);
        ok = ok && c->color >= 0 && c->color < 6 && (c->kind == KIND_PEACEFUL || c->kind == KIND_NIGHT);
        ok = ok && c->prey >= 0 && c->prey <= MAX_CREATURES;
    }
    for (int i = 0; i < MAX_SURVIVORS; i++) {
        const Survivor* s = &survivors[i];
        ok = ok && s->who >= 0 && s->who <= CAST_COUNT && s->beacon >= 0 && s->beacon < BEACONS;
        ok = ok && s->name >= 0 && s->name < DRAWN_NAMES && s->trade >= 0 && s->trade < DRAWN_TRADES;
        ok = ok && s->temper >= 0 && s->temper < DRAWN_TEMPERS && s->belief >= 0 && s->belief < DRAWN_BELIEFS;
    }
    for (int i = 0; i < MAX_DROPS; i++)
        ok = ok && drops[i].thing >= 0 && drops[i].thing < THING_TYPES && drops[i].n >= 0 && isfinite(drops[i].x) && isfinite(drops[i].y);
    for (int i = 0; i < MAX_CHESTS; i++)
        ok = ok && (!chests[i].used || mend_place(chests[i].x, chests[i].y, chests[i].z));
    for (int i = 0; i < MAX_PICKUPS; i++) ok = ok && pickups[i].item >= 0 && pickups[i].item < THING_TYPES && isfinite(pickups[i].x);
    for (int k = 0; k < BEACONS; k++) {
        ok = ok && (beacon_y[k] == -1 || mend_place(beacon_x[k], beacon_y[k], beacon_z[k])) && isfinite(rift_x[k]) && isfinite(rift_y[k]);
        ok = ok && (fire_y[k] == -1 || mend_place(fire_x[k], fire_y[k], fire_z[k]));
    }
    for (int n = 0; n < NOTES; n++) ok = ok && isfinite(note_x[n]) && isfinite(note_y[n]) && isfinite(note_z[n]) && isfinite(note_yaw[n]);
    ok = ok && io->talk_who >= 0 && io->talk_who <= CAST_COUNT && io->talk_kind >= 0 && io->talk_kind < TALK_KINDS;
    ok = ok && io->note_id >= 0 && io->note_id < NOTES && io->picked >= 0 && io->picked < PALETTE_SIZE;
    ok = ok && io->needed >= 0 && io->needed < PALETTE_SIZE && io->tip >= 0 && io->tip <= TIPS;
    ok = ok && io->chest_open >= -1 && io->chest_open < MAX_CHESTS && io->health_tenths >= 0 && io->health_tenths <= 100;
    ok = ok && io->talk_name >= 0 && io->talk_name < DRAWN_NAMES && (io->talk_request[0] & 0xff) <= PALETTE_SIZE;
    ok = ok && (io->talk_offer[2] & 0xff) <= PALETTE_SIZE && io->talk_offer[2] >= 0;
    int said = (io->portal_opens >> 16) & 0xF; /* a beacon's notice carries a number, not a portal (wards.c) */
    ok = ok && said < PORTAL_SAIDS && (said >= PORTAL_SAID_BEACON_GREW || (io->portal_opens & 0xFFFF) <= MAX_PORTALS);
    for (int i = 0; i < MAX_PORTALS; i++) { /* the players' portals: each one that is, a portal can be */
        const Portal* p = &portals[i];
        ok = ok && (p->used == 0 || (p->used == 1 && p->x >= 0 && p->x < MAX_W && p->z >= 0 && p->z < MAX_W && p->y >= 0 &&
                                     p->y < WY && p->door >= 0 && p->door < PORTALS_EACH && p->colour >= 0 &&
                                     p->colour < PORTAL_COLOURS && p->access >= 0 && p->access < ACCESSES &&
                                     !p->name[PORTAL_NAME - 1] && !p->target[PORTAL_NAME - 1]));
    }
    ok = ok && (ante.built == 0 || ante.built == 1);
    return ok;
}

/* A host that sends rubbish: the client's memory stays inside its limits. */
static void test_net_rogue(void) {
    current = "network, a rogue host";
    static Game gm;
    static SharedIo io;
    flat_world(3);
    game_init(&gm);
    net_pieces_init(&gm);
    memset(&client, 0, sizeof client);
    client.state = malloc(net_state_size);
    client.gm = &gm;
    static const float odd[] = {NAN, INFINITY, -INFINITY, 1e30f, -1e30f, 3.4e38f, -0.0f, 1e-40f, 123456.0f, -5.0f};
    static const int32_t odd_ints[] = {-1, INT32_MIN, INT32_MAX, 0x7fff, 0x10000, -2, 255, 256, 1 << 30, 9};
    for (int round = 0; round < 64; round++) {
        client.seat = round % MAX_PLAYERS;
        if (round == 0) memset(client.state, 0xff, net_state_size);
        else if (round == 1) memset(client.state, 0x7f, net_state_size);
        else if (round == 2) memset(client.state, 0x80, net_state_size);
        else if (round < 20) /* every byte its own */
            for (size_t i = 0; i < net_state_size; i++) client.state[i] = (uint8_t)hash3((int)i, round, 77);
        else if (round < 40) /* the same odd float in every four bytes */
            for (size_t i = 0; i + 4 <= net_state_size; i += 4) memcpy(client.state + i, &odd[hash3((int)i, round, 5) % 10], 4);
        else /* and odd whole numbers */
            for (size_t i = 0; i + 4 <= net_state_size; i += 4) memcpy(client.state + i, &odd_ints[hash3((int)i, round, 6) % 10], 4);
        memset(&io, round & 1 ? 0xff : 0, sizeof io);
        client_apply(&gm, &io);
        EXPECT(state_fits(&gm, &io));
        EXPECT(me == &seats[client.seat] && me->used == 1 && me->io == &io);
    }
    free(client.state);
    memset(&client, 0, sizeof client);
    client.conn.sock = NET_NO_SOCKET;

    /* Events: only those that name a sound, a line or a block there is. */
    NetEvent good = {EVENT_SOUND, SND_BREAK, 0, {0.5f, -0.3f, 1.0f, 0, 0, 0}};
    EXPECT(net_event_fits(&good));
    NetEvent e = good;
    e.a = SOUNDS;
    EXPECT(!net_event_fits(&e));
    e.a = -1;
    EXPECT(!net_event_fits(&e));
    e = good; e.f[1] = NAN;
    EXPECT(!net_event_fits(&e));
    e = good; e.f[2] = 0;
    EXPECT(!net_event_fits(&e));
    e = good; e.f[5] = INFINITY;
    EXPECT(!net_event_fits(&e));
    e = (NetEvent){EVENT_PLAYER, PLAYER_SOUNDS, 0, {1}};
    EXPECT(!net_event_fits(&e));
    e.a = PS_HURT;
    EXPECT(net_event_fits(&e));
    e = (NetEvent){EVENT_HINT, HINTS, 0, {30}};
    EXPECT(!net_event_fits(&e));
    e.a = HINT_DUSK;
    EXPECT(net_event_fits(&e));
    e = (NetEvent){EVENT_NOTE, NOTES, 0, {0}};
    EXPECT(!net_event_fits(&e));
    e.a = SPEECH_REUNION;
    EXPECT(net_event_fits(&e));
    e = (NetEvent){EVENT_PUFF, MAX_PARTICLES + 1, 0, {1, 2, 3, 1, 1, 1}};
    EXPECT(!net_event_fits(&e));
    e.a = 12;
    EXPECT(net_event_fits(&e));
    e = (NetEvent){EVENT_BREAK, ITEM_BASE, 0, {1, 2, 3}};
    EXPECT(!net_event_fits(&e));
    e.a = STONE;
    EXPECT(net_event_fits(&e));
    e.f[0] = 1e9f;
    EXPECT(!net_event_fits(&e));
    e = (NetEvent){99, 0, 0, {0}};
    EXPECT(!net_event_fits(&e));
    game_init(&gm);
    flat_world(3);
}


/* ---- The laboratory ---------------------------------------------------- */

/* Whether s is down in a laboratory. */
static int down(const Seat* s) { return s->used && dims[s->dim].kind == DIM_LAB; }

/* net_world_sum of the world itself, wherever the rules are acting. */
static uint32_t home_sum(void) {
    int was = act_in(0);
    uint32_t sum = net_world_sum();
    act_in(was);
    return sum;
}

/* Whatever the seed, the laboratory has its nine rooms all joined, three
 * rooms of mist, a generator in each wing, and fits its 64 x 64 blocks. */
static void test_lab_layout(void) {
    current = "the laboratory's shape";
    flat_world(3);
    int d = dim_make(DIM_LAB, 7, LAB_CHUNKS, 1);
    EXPECT(d > 0 && labs_in[d].last == -1);
    if (d <= 0) return;
    act_in(d);
    EXPECT(in_lab && !at_home && !away && WX == LAB_WIDE && !lab_builds());
    int layouts = 0, last_doors = -1;
    for (int seed = 0; seed < 60; seed++) {
        world_seed = seed;
        lab_layout();
        Lab first = lab;
        lab_layout();
        EXPECT(memcmp(&first, &lab, sizeof lab) == 0); /* the same seed, the same place */
        if (lab.doors != last_doors) layouts++;
        last_doors = lab.doors;
        /* Every room is reached from the entrance through the doors there are. */
        int reached = 1 << LAB_ENTRANCE;
        for (int pass = 0; pass < LAB_ROOMS; pass++)
            for (int k = 0; k < LAB_DOORS; k++) {
                int a, b;
                lab_door_rooms(k, &a, &b);
                if (!((lab.doors >> k) & 1)) continue;
                if ((reached >> a) & 1) reached |= 1 << b;
                if ((reached >> b) & 1) reached |= 1 << a;
            }
        EXPECT(reached == (1 << LAB_ROOMS) - 1);
        EXPECT(lab.doors > 0 && lab.doors < 1 << LAB_DOORS);
        EXPECT(__builtin_popcount((unsigned)lab.mist) == 3 && !((lab.mist >> LAB_ENTRANCE) & 1) && lab.mist < 1 << LAB_ROOMS);
        for (int w = 0; w < LAB_WINGS; w++) {
            int room = lab_room_at(lab.gen_x[w] + 0.5f, lab.gen_z[w] + 0.5f);
            EXPECT(room >= 0 && room != LAB_ENTRANCE && lab_wing(room) == w);
            /* Its bench, in another room of the same wing, by a wall but in no doorway. */
            int bench = lab_room_at(lab.bench_x[w] + 0.5f, lab.bench_z[w] + 0.5f), bx0, bz0;
            EXPECT(bench >= 0 && bench != room && lab_wing(bench) == w);
            lab_room_origin(bench < 0 ? 0 : bench, &bx0, &bz0);
            EXPECT((lab.bench_x[w] == bx0 + 1 || lab.bench_x[w] == bx0 + LAB_SIDE - 2) &&
                   (lab.bench_z[w] == bz0 + 1 || lab.bench_z[w] == bz0 + LAB_SIDE - 2));
        }
        EXPECT(lab_sane(&lab) == 0);
    }
    EXPECT(layouts > 10); /* and another seed, another place */

    /* Its blocks: inside the place, the rooms and the doors open to walk
     * through, the generators standing, all dark but the emergency light. */
    world_seed = 5;
    lab_layout();
    lab_generate();
    count_lamps();
    uint32_t sum = world_sum();
    EXPECT(LAB_X0 + 2 * LAB_PITCH + LAB_SIDE < WX - 1 && LAB_TOP + 4 < WY);
    int lamps = 0;
    for (int x = 0; x < WX; x++)
        for (int z = 0; z < WZ; z++)
            for (int y = 0; y < WY; y++) lamps += block_at(x, y, z) == LAMP;
    EXPECT(lamps == 1);
    for (int x = 0; x < WX; x++) /* closed all round */
        for (int y = 0; y < WY; y++)
            EXPECT(is_solid(block_at(x, y, 0)) && is_solid(block_at(x, y, WZ - 1)) && is_solid(block_at(0, y, x)) &&
                   is_solid(block_at(WX - 1, y, x)));
    for (int room = 0; room < LAB_ROOMS; room++) {
        int x0, z0;
        lab_room_origin(room, &x0, &z0);
        EXPECT(lab_room_at(x0 + 0.5f, z0 + 0.5f) == room && lab_room_at(x0 + LAB_SIDE - 0.5f, z0 + LAB_SIDE - 0.5f) == room);
        EXPECT(lab_room_at(x0 - 0.5f, z0 + 0.5f) != room && lab_room_at(x0 + LAB_SIDE + 0.5f, z0 + 0.5f) != room);
        EXPECT(!collides(x0 + 5.0f, LAB_FEET, z0 + 5.0f) && collides(x0 + 5.0f, LAB_FEET - 1, z0 + 5.0f));
        EXPECT(block_at(x0 + 5, LAB_TOP, z0 + 5) == STONE_BRICKS && block_at(x0 + 2, LAB_TOP, z0 + 4) == GLASS);
    }
    EXPECT(lab_room_at(-1, 20) == -1 && lab_room_at(NAN, 20) == -1 && lab_wing(-1) == -1 && !lab_room_lit(-1));
    for (int k = 0; k < LAB_DOORS; k++) {
        int x, z, a, b;
        float ax, az, bx, bz;
        lab_door_spot(k, &x, &z);
        lab_door_rooms(k, &a, &b);
        EXPECT(lab_mouth(k, 0, &ax, &az) == a && lab_mouth(k, 1, &bx, &bz) == b);
        EXPECT(lab_room_at(ax, az) == a && lab_room_at(bx, bz) == b && lab_room_at(x + 0.5f, z + 0.5f) == -1);
        if ((lab.doors >> k) & 1) { /* a player walks from one mouth to the other */
            Player p = {ax, LAB_FEET, az, 0, 0, 0, 0};
            for (int s = 0; s < 40; s++) move_player(&p, (bx - ax) / 40, 0, (bz - az) / 40);
            EXPECT(fabsf(p.x - bx) < 0.01f && fabsf(p.z - bz) < 0.01f);
            EXPECT(block_at(x, LAB_LID, z) == GLASS);
        } else EXPECT(is_solid(block_at(x, LAB_FEET, z)));
    }
    for (int w = 0; w < LAB_WINGS; w++) {
        EXPECT(block_at(lab.gen_x[w], LAB_FEET, lab.gen_z[w]) == BRICKS && lab_generator_at(lab.gen_x[w], LAB_FEET, lab.gen_z[w]) == w);
        EXPECT(lab_generator_at(lab.gen_x[w], LAB_FEET + 1, lab.gen_z[w]) == -1);
        /* Each bench dark, facing into its room. */
        int bx0, bz0;
        lab_room_origin(lab_room_at(lab.bench_x[w] + 0.5f, lab.bench_z[w] + 0.5f), &bx0, &bz0);
        EXPECT(block_at(lab.bench_x[w], LAB_FEET, lab.bench_z[w]) == LAB_BENCH && !lab_bench_works(w));
        EXPECT(facing_at(lab.bench_x[w], LAB_FEET, lab.bench_z[w]) == (lab.bench_x[w] == bx0 + 1 ? 0 : 1));
    }
    /* The stairs can be climbed to the door, a step at a time. */
    float ex, ey, ez;
    lab_exit_spot(&ex, &ey, &ez);
    EXPECT(!collides(ex, ey, ez) && collides(ex, ey - 0.5f, ez) && !collides(ex - 1, ey - 1, ez) && !collides(ex - 2, ey - 2, ez));
    EXPECT(!collides(ex - 3, ey - 3, ez) && fabsf(ey - 3 - LAB_FEET) < 0.01f && block_at((int)ex + 1, (int)ey, (int)ez) == SHADE);
    lab_generate();
    EXPECT(world_sum() == sum);
    /* With power, the lights: a wing's rooms and its doors. */
    lab.on = 1 << 2;
    lab_generate();
    count_lamps();
    EXPECT(world_sum() != sum);
    for (int w = 0; w < LAB_WINGS; w++)
        EXPECT(block_at(lab.bench_x[w], LAB_FEET, lab.bench_z[w]) == (w == 2 ? LAB_BENCH_ON : LAB_BENCH) && lab_bench_works(w) == (w == 2));
    for (int room = 0; room < LAB_ROOMS; room++) {
        int x0, z0;
        lab_room_origin(room, &x0, &z0);
        EXPECT((block_at(x0 + 7, LAB_TOP, z0 + 5) == LAMP) == (room % 3 == 2));
        EXPECT(lab_room_lit(room) == (room % 3 == 2) && lab_room_safe(room) == (room % 3 == 2 || room == LAB_ENTRANCE));
        EXPECT(lab_mist_at(x0 + 3.5f, z0 + 3.5f) == (((lab.mist >> room) & 1) && room % 3 != 2 ? 1.0f : 0.0f));
    }
    for (int k = 0; k < LAB_DOORS; k++) {
        int x, z, a, b;
        lab_door_spot(k, &x, &z);
        lab_door_rooms(k, &a, &b);
        EXPECT(lab_door_powered(k) == (a % 3 == 2 || b % 3 == 2));
        if ((lab.doors >> k) & 1) EXPECT((block_at(x, LAB_LID, z) == LAMP) == lab_door_powered(k));
    }
    /* Its own state is the place's: another dimension's is untouched, and
     * the place made again in the slot starts with nothing. */
    EXPECT(labs_in[0].on == 0 && labs_in[0].doors == 0);
    act_in(0);
    dim_drop(d);
    EXPECT(labs_in[d].on == 0 && labs_in[d].doors == 0 && labs_in[d].last == -1);
    flat_world(3);
}

/* A world as the game opens it, with its station, and one player standing
 * in the world. */
static void lab_world(Game* gm, SharedIo* io) {
    flat_world(3);
    world_chunks = 8;
    world_seed = 3;
    night_limit = 0;
    creature_count = 0;
    shared_world = 0;
    memset(io, 0, sizeof *io);
    game_init(gm);
    int loaded = game_open_world(gm, NULL, 0);
    game_place_player(gm, loaded);
}

/* Puts the acting player beside wing w's bench, looking at it, and has them
 * press place (or break). */
static void use_bench(Game* gm, SharedIo* io, int w, int place) {
    int x0, z0;
    lab_room_origin(lab_room_at(lab.bench_x[w] + 0.5f, lab.bench_z[w] + 0.5f), &x0, &z0);
    float side = lab.bench_x[w] - x0 < LAB_SIDE / 2 ? 1.0f : -1.0f;
    me->body = (Player){lab.bench_x[w] + 0.5f + side * 1.6f, LAB_FEET, lab.bench_z[w] + 0.5f, 0, 0, 0, 1};
    me->lab_px = me->body.x;
    me->lab_pz = me->body.z;
    me->base_yaw = me->rate_yaw = me->base_pitch = me->rate_pitch = 0;
    io->look_yaw = -side * 1.5707963f;
    io->look_pitch = -0.61f + 0.25f;
    io->move_x = io->move_y = 0;
    game_step(gm, io, 1 / 60.0f); /* turned to it */
    if (place) io->places++;
    else io->breaks++;
    game_step(gm, io, 1 / 60.0f);
}

/* Puts the acting player where they look straight at generator w from two
 * steps into its room, and has them press break. */
static void start_generator(Game* gm, SharedIo* io, int w) {
    int x0, z0, room = lab_room_at(lab.gen_x[w] + 0.5f, lab.gen_z[w] + 0.5f);
    lab_room_origin(room, &x0, &z0);
    float side = lab.gen_x[w] - x0 < LAB_SIDE / 2 ? 1.0f : -1.0f;
    me->body = (Player){lab.gen_x[w] + 0.5f + side * 1.6f, LAB_FEET, lab.gen_z[w] + 0.5f, 0, 0, 0, 1};
    me->lab_px = me->body.x;
    me->lab_pz = me->body.z;
    me->base_yaw = me->rate_yaw = me->base_pitch = me->rate_pitch = 0;
    io->look_yaw = -side * 1.5707963f;
    io->look_pitch = -0.61f + 0.25f;
    io->move_x = io->move_y = 0;
    game_step(gm, io, 1 / 60.0f); /* turned to it */
    io->breaks++;
    game_step(gm, io, 1 / 60.0f);
}

/* Down the station's stairs into a place beside the world, the generators,
 * the light on the Porteiro, building in it once it is completed, and back
 * up to the world as it was. */
static void test_lab(void) {
    current = "the laboratory";
    static Game gm;
    static SharedIo io;
    const float dt = 1 / 60.0f;
    lab_world(&gm, &io);
    int made = dim_find(DIM_LAB, LAB_STATION);
    EXPECT(station_y > STATION_STEPS + 3 && made > 0 && seats_in(made) == 0 && !labs_in[made].done && labs_in[made].on == 0);
    if (station_y < 0) return;
    int sx = station_x, sy = station_y, sz = station_z;
    /* The hut: a doorway, the hatch, and under it only the stairs: the laboratory is a place of its own. */
    EXPECT(block_at(sx, sy + 1, sz + 3) == AIR && block_at(sx, sy + 2, sz + 3) == AIR && block_at(sx + 2, sy + 1, sz) == STONE_BRICKS);
    EXPECT(block_at(sx, sy, sz) == AIR && block_at(sx, sy, sz + 1) == STONE_BRICKS && block_at(sx, sy + 4, sz) == STONE_BRICKS);
    EXPECT(block_at(sx, sy - STATION_STEPS + 1, sz - STATION_STEPS - 1) == SHADE);
    for (int y = 1; y < sy - STATION_STEPS - 2; y++) EXPECT(is_solid(block_at(sx, y, sz - 4)) && block_at(sx, y, sz - 4) != SHADE);
    for (int k = 0; k < MAX_PLAYERS; k++) { /* room in the hut for everyone who comes back up */
        float x, y, z;
        station_spot(k, &x, &y, &z);
        EXPECT(!collides(x, y, z) && collides(x, y - 0.5f, z));
    }
    uint32_t home = net_world_sum();
    int home_chunks_were = world_chunks;
    /* Nobody in it: after a step it waits, out of memory. */
    game_step(&gm, &io, dt);
    EXPECT(dim_find(DIM_LAB, LAB_STATION) < 0 && waiting_find(DIM_LAB, LAB_STATION) && station_y == sy);

    /* Walking in at the door and on down the stairs: past the last step, the door slams. */
    me->body = (Player){sx + 0.5f, sy + 1.0f, sz + 2.5f, 0, 0, 0, 1};
    me->inventory[PLANKS] = 5;
    me->inventory[BERRIES] = 2;
    io.move_y = 1;
    int walked = 0;
    while (!down(me) && walked < 600) {
        game_step(&gm, &io, dt);
        walked++;
    }
    io.move_y = 0;
    EXPECT(down(me) && walked < 400 && here_i == me->dim && world_chunks == LAB_CHUNKS && home_sum() == home);
    if (!down(me)) return;
    EXPECT(!waiting_find(DIM_LAB, LAB_STATION) && dim_find(DIM_LAB, LAB_STATION) == me->dim && seats_in(0) == 0);
    EXPECT(io.lab_slams == 1 && (io.lab_flags & LAB_INSIDE) && !(io.lab_flags & LAB_DONE) && io.lab_generators == 0);
    EXPECT(lab_room_at(me->body.x, me->body.z) == LAB_ENTRANCE && !collides(me->body.x, me->body.y, me->body.z));
    EXPECT(me->home_x == sx + 0.5f && me->home_y == sy + 1.0f && me->home_z == sz + 2.5f);
    EXPECT(creature_count == 0 && !portal_here && !note_here[0] && !note_here[NOTE_LAB] && beacons_present() == 0);
    EXPECT(lab.p.state == PORT_GONE && !(io.story_flags & STORY_AWAY) && me->inventory[PLANKS] == 5);
    steps(&gm, &io, 30);
    EXPECT(me->body.on_ground && !gm.is_night && me->mist == 0 && !me->sheltered && io.beacons == 0);
    for (int i = 0; i < MAX_NIGHT; i++) EXPECT(!night[i].alive);

    /* Nothing breaks and nothing is built while it is dark. */
    uint32_t inside = net_world_sum();
    me->body = (Player){me->body.x, LAB_FEET, me->body.z + 3, 0, 0, 0, 1};
    me->lab_px = me->body.x; me->lab_pz = me->body.z;
    io.look_pitch = -1.2f; /* at the floor */
    io.selected = palette_index(PLANKS);
    for (int k = 0; k < 40; k++) {
        io.breaks++;
        if (k % 4 == 0) io.places++;
        game_step(&gm, &io, dt);
    }
    EXPECT(net_world_sum() == inside && me->inventory[PLANKS] == 5 && io.dig_percent == 0 && drops_count() == 0);
    io.selected = palette_index(BERRIES); /* but food is still eaten */
    me->food = 5;
    io.places++;
    game_step(&gm, &io, dt);
    EXPECT(me->inventory[BERRIES] == 1 && me->food > 5);
    io.look_pitch = 0;

    /* A generator: its wing lights up, its doors take power, and it stays so. */
    lab.p.timer = 1000; /* the Porteiro keeps to the walls meanwhile */
    start_generator(&gm, &io, 0);
    EXPECT(lab.on == 1 && lab.last == 0 && io.lab_powers == 1 && io.lab_generators == 1 && me->lab_noise > 0.9f && io.lab_noise > 90);
    EXPECT(!(io.lab_flags & LAB_AIM_GENERATOR)); /* it runs: nothing more to do with it */
    EXPECT(net_world_sum() != inside && lab.p.heard_for > 5 && home_sum() == home);
    for (int room = 0; room < LAB_ROOMS; room++) {
        int x0, z0;
        lab_room_origin(room, &x0, &z0);
        EXPECT((block_at(x0 + 2, LAB_TOP, z0 + 4) == LAMP) == (room % 3 == 0 && room != LAB_ENTRANCE));
    }
    for (int d = 0; d < LAB_DOORS; d++) {
        int x, z;
        lab_door_spot(d, &x, &z);
        if ((lab.doors >> d) & 1) EXPECT((block_at(x, LAB_LID, z) == LAMP) == lab_door_powered(d));
    }
    io.breaks++; /* again: only a knock */
    game_step(&gm, &io, dt);
    EXPECT(lab.on == 1 && io.lab_powers == 1);
    /* Before it runs, the screen says what the crosshair is on. */
    int x0, z0, room1 = lab_room_at(lab.gen_x[1] + 0.5f, lab.gen_z[1] + 0.5f);
    lab_room_origin(room1, &x0, &z0);
    float side1 = lab.gen_x[1] - x0 < LAB_SIDE / 2 ? 1.0f : -1.0f;
    me->body = (Player){lab.gen_x[1] + 0.5f + side1 * 1.6f, LAB_FEET, lab.gen_z[1] + 0.5f, 0, 0, 0, 1};
    io.look_yaw = -side1 * 1.5707963f;
    io.look_pitch = -0.61f + 0.25f;
    steps(&gm, &io, 2);
    EXPECT((io.lab_flags & LAB_AIM_GENERATOR) && lab.on == 1);
    io.look_pitch = 0;

    /* Hunger in there: awake at the entrance with everything, and the power stays. */
    me->health = 0;
    game_step(&gm, &io, dt);
    EXPECT(io.deaths == 1 && down(me) && lab_room_at(me->body.x, me->body.z) == LAB_ENTRANCE && me->body.y == LAB_FEET);
    EXPECT(me->inventory[PLANKS] == 5 && !me->bag_here && lab.on == 1 && me->health == MAX_HEALTH);
    /* And the cold: the stone in the dark, the lit rooms warm. */
    lab_room_origin(3, &x0, &z0);
    me->body = (Player){x0 + 5.5f, LAB_FEET, z0 + 5.5f, 0, 0, 0, 1};
    gm.survival = 1;
    steps(&gm, &io, 2);
    EXPECT(me->cold_rate > 0);
    lab_room_origin(5, &x0, &z0);
    me->body = (Player){x0 + 5.5f, LAB_FEET, z0 + 5.5f, 0, 0, 0, 1};
    steps(&gm, &io, 2);
    EXPECT(me->cold_rate < 0);
    gm.survival = 0;

    /* The door at the top of the stairs stays shut until the place is completed. */
    float ex, ey, ez;
    lab_exit_spot(&ex, &ey, &ez);
    me->body = (Player){ex, ey, ez, 0, 0, 0, 1};
    me->lab_px = ex; me->lab_pz = ez;
    steps(&gm, &io, 5);
    EXPECT(down(me));

    /* The other two generators: no door is left for the Porteiro, the light
     * takes him, and the laboratory is completed. */
    start_generator(&gm, &io, 1);
    EXPECT(lab.on == 3 && !lab.p.trapped && !lab.done);
    start_generator(&gm, &io, 2);
    EXPECT(lab.on == 7 && lab.last == 2 && lab.p.trapped && lab.p.state == PORT_EMERGE && !lab.done && io.lab_powers == 3);
    EXPECT(lab_room_at(lab.p.x, lab.p.z) == lab_room_at(lab.gen_x[2] + 0.5f, lab.gen_z[2] + 0.5f));
    for (int d = 0; d < LAB_DOORS; d++) EXPECT(lab_door_powered(d));
    int caught_before = io.lab_caught;
    me->body.x = lab.p.x + 0.5f; /* right beside him: the light has him, he catches nobody */
    me->body.z = lab.p.z;
    me->lab_grace = 0;
    steps(&gm, &io, 90);
    EXPECT(lab.p.state == PORT_CRYSTAL && lab.p.crystal > 0 && lab.p.crystal < 1 && !lab.done && io.lab_caught == caught_before);
    EXPECT(me->inventory[PORTAL_PARTS] == 0 && io.lab_dones == 0);
    steps(&gm, &io, 240);
    EXPECT(lab.done && lab.p.state == PORT_STILL && lab.p.crystal == 1 && io.lab_dones == 1 && (io.lab_flags & LAB_DONE));
    EXPECT(me->inventory[PORTAL_PARTS] == 1 && io.all_counts[palette_index(PORTAL_PARTS)] == 1 && lab_builds());
    EXPECT(note_here[NOTE_LAB] && lab_room_at(note_x[NOTE_LAB], note_z[NOTE_LAB]) == LAB_ENTRANCE);
    lab_room_origin(LAB_ENTRANCE, &x0, &z0);
    EXPECT(block_at(x0 + 2, LAB_TOP, z0 + 4) == LAMP && lab_room_lit(LAB_ENTRANCE) && lab_mist_at(20, 20) == 0);
    steps(&gm, &io, 120);
    EXPECT(me->inventory[PORTAL_PARTS] == 1 && io.lab_dones == 1); /* once */
    /* A full bag does not lose them the pieces: checked with another player
     * there; one in the world gets nothing. */
    {
        seats[1].used = 1;
        seats[1].dim = me->dim;
        for (int t = 1; t <= BAG_KINDS; t++) seats[1].inventory[t] = 1;
        seats[2].used = 1;
        lab.done = 0;
        lab.p.state = PORT_CRYSTAL;
        lab.p.crystal = 0.999f;
        game_step(&gm, &io, dt);
        EXPECT(lab.done && seats[1].inventory[PORTAL_PARTS] == 1 && seats[1].lab_dones == 1 && me->inventory[PORTAL_PARTS] == 2);
        EXPECT(seats[2].dim == 0 && seats[2].inventory[PORTAL_PARTS] == 0 && seats[2].lab_dones == 0);
        me->inventory[PORTAL_PARTS] = 1;
        seat_init(&seats[1]);
        seat_init(&seats[2]);
    }
    /* The notes are read like any other. */
    me->body = (Player){note_x[NOTE_LAB], LAB_FEET, note_z[NOTE_LAB] + 1.2f, 0, 0, 0, 1};
    io.look_yaw = 0;
    io.look_pitch = -0.95f + 0.25f;
    game_step(&gm, &io, dt);
    io.places++;
    game_step(&gm, &io, dt);
    EXPECT(io.note_id == NOTE_LAB && (goal_flags & (1u << (NOTE_SHIFT + NOTE_LAB))) && io.notes_opened == 1);

    /* Completed, it is a place like any other: the group can build there. */
    lab_room_origin(4, &x0, &z0);
    me->body = (Player){x0 + 5.5f, LAB_FEET, z0 + 5.5f, 0, 0, 0, 1};
    io.look_yaw = 0;
    io.look_pitch = -0.7f;
    io.selected = palette_index(PLANKS);
    game_step(&gm, &io, dt);
    uint32_t lit = net_world_sum();
    io.places++;
    game_step(&gm, &io, dt);
    uint32_t built = net_world_sum();
    EXPECT(built != lit && me->inventory[PLANKS] == 4 && home_sum() == home);
    io.look_pitch = 0;

    /* Now the door is open: the top of the stairs leads back up, to the hut, and the world is as it was. */
    me->body = (Player){ex, ey, ez, 0, 0, 0, 1};
    me->lab_px = ex; me->lab_pz = ez;
    steps(&gm, &io, 2);
    EXPECT(!down(me) && me->dim == 0 && world_chunks == home_chunks_were && net_world_sum() == home && !(io.lab_flags & LAB_INSIDE));
    EXPECT(me->body.x == sx + 0.5f && me->body.z == sz + 2.5f && !collides(me->body.x, me->body.y, me->body.z));
    EXPECT(me->inventory[PORTAL_PARTS] == 1 && me->inventory[PLANKS] == 4);
    EXPECT(note_here[0] && !note_here[NOTE_LAB] && portal_here && beacons_present() == BEACONS);
    EXPECT(waiting_find(DIM_LAB, LAB_STATION) && dim_find(DIM_LAB, LAB_STATION) < 0);
    steps(&gm, &io, 60);
    EXPECT(!down(me) && me->body.on_ground);

    /* Down again: lit and open, no door slammed, what was built still there, the Porteiro crystal where he stood. */
    float lx, ly, lz;
    station_landing(&lx, &ly, &lz);
    EXPECT(!collides(lx, ly, lz) && collides(lx, ly - 0.5f, lz));
    me->body = (Player){lx, ly, lz, 0, 0, 0, 1};
    steps(&gm, &io, 2);
    EXPECT(down(me) && io.lab_slams == 1 && (io.lab_flags & LAB_DONE) && net_world_sum() == built && lab.p.state == PORT_STILL);
    EXPECT(lab_room_at(lab.p.x, lab.p.z) == lab_room_at(lab.gen_x[2] + 0.5f, lab.gen_z[2] + 0.5f) && note_here[NOTE_LAB]);
    me->body.x = lab.p.x; /* standing in him: he is a statue */
    me->body.z = lab.p.z;
    me->lab_grace = 0;
    steps(&gm, &io, 120);
    EXPECT(io.lab_caught == caught_before && me->inventory[PORTAL_PARTS] == 1 && lab.p.x == me->body.x);
    me->body = (Player){ex, ey, ez, 0, 0, 0, 1};
    steps(&gm, &io, 2);
    EXPECT(!down(me) && net_world_sum() == home);

    game_init(&gm);
    flat_world(3);
}

/* The Porteiro: he hears what moves, comes through doors without power,
 * keeps out of the light, and whoever he touches wakes at the entrance. */
/* How far the rules' mist lets one see (mist_sight): the same for everyone,
 * whatever the graphics, and in a laboratory's misty rooms hardly further
 * than an arm and a step; the Porteiro stays fair in it. */
static void test_mist_sight(void) {
    current = "how far the mist lets one see";
    Seat s = {0};
    flat_world(2);
    EXPECT(mist_sight(&s, 72) == 72);
    s.mist = 1;
    EXPECT(fabsf(mist_sight(&s, 72) - (72 + (26 - 72) * 0.8f)) < 1e-3f && mist_sight(&s, 20) == 20);
    int d = dim_make(DIM_LAB, 4321, 2, 0);
    EXPECT(d > 0);
    int was = act_in(d);
    s.mist = 0;
    EXPECT(mist_sight(&s, 72) == LAB_SIGHT);
    s.mist = 1;
    EXPECT(mist_sight(&s, 72) == LAB_MIST_SIGHT && LAB_MIST_SIGHT <= 4.0f); /* the author: very thick */
    s.mist = 0.5f;
    EXPECT(mist_sight(&s, 72) > LAB_MIST_SIGHT && mist_sight(&s, 72) < LAB_SIGHT);
    /* A player's own "Névoa mais densa" only ever closes the view in, at any
     * setting, even one no screen offers. */
    for (int more = -3; more <= 5; more++) {
        EXPECT(mist_reach(&s, 72, more) <= mist_sight(&s, 72));
        EXPECT(mist_reach(&s, 72, more) == mist_sight(&s, 72) || more > 0);
    }
    EXPECT(mist_reach(&s, 72, 2) < mist_reach(&s, 72, 1) && mist_reach(&s, 72, 1) < mist_reach(&s, 72, 0));
    act_in(was);
    dim_drop(d);
    /* Fair: the player outwalks him; his breath is heard seconds before he
     * reaches them, and in the thickest mist he is seen before he has them. */
    EXPECT(PORT_HUNT_SPEED < 4.3f);
    EXPECT((PORT_BREATH - PORT_REACH) / PORT_HUNT_SPEED >= 2.5f);
    EXPECT((LAB_MIST_SIGHT - PORT_REACH) / PORT_HUNT_SPEED >= 0.8f);
}

static void test_lab_porteiro(void) {
    current = "the Porteiro";
    static Game gm;
    static SharedIo io;
    const float dt = 1 / 60.0f;
    lab_world(&gm, &io);
    if (station_y < 0) return;
    EXPECT(lab_go_down(me) && down(me) && here_i == me->dim);
    Porteiro* p = &lab.p;
    int x0, z0;

    /* Someone standing still is not heard, however long; walking, they are. */
    lab_room_origin(8, &x0, &z0);
    me->body = (Player){x0 + 5.5f, LAB_FEET, z0 + 5.5f, 0, 0, 0, 1};
    me->lab_px = me->body.x; me->lab_pz = me->body.z;
    me->lab_grace = 0;
    p->timer = 1000;
    p->x = x0 + 5.5f; p->z = z0 - 9.5f; /* in the walls, two rooms off */
    steps(&gm, &io, 300);
    EXPECT(me->lab_noise == 0 && io.lab_noise == 0 && p->heard_for <= 0 && p->state == PORT_GONE);
    EXPECT(lab_hearing(0) == 0 && lab_hearing(0.55f) > 15 && lab_hearing(1) < 30);
    io.move_x = 1; /* a few steps to the side */
    steps(&gm, &io, 20);
    io.move_x = 0;
    EXPECT(me->lab_noise > 0.4f && io.lab_noise > 40 && p->heard_for > 0 && fabsf(p->heard_x - me->body.x) < 1.5f);
    steps(&gm, &io, 90);
    EXPECT(me->lab_noise == 0); /* quiet again */
    /* A jump is heard when they land. */
    p->heard_for = 0;
    p->x = x0 - 30.0f;
    io.jump = 1;
    game_step(&gm, &io, dt);
    io.jump = 0;
    steps(&gm, &io, 60);
    EXPECT(me->body.on_ground && me->lab_noise > 0 && lab_hearing(0.75f) > 20);

    /* He comes out of the door nearest to what he heard, and goes for it. */
    p->x = x0 + 5.5f; p->z = z0 - 9.5f;
    p->heard_x = me->body.x; p->heard_z = me->body.z; p->heard_for = 6;
    p->timer = 0;
    game_step(&gm, &io, dt);
    EXPECT(p->state == PORT_EMERGE && p->room == 8 && lab_room_at(p->x, p->z) == 8 && p->shown < 0.1f && (p->events & PORT_EMERGED));
    me->lab_grace = 100; /* watching him, out of reach */
    steps(&gm, &io, 60);
    EXPECT(p->state == PORT_WALK && p->shown == 1);
    float before = (p->x - me->body.x) * (p->x - me->body.x) + (p->z - me->body.z) * (p->z - me->body.z);
    p->heard_x = me->body.x; p->heard_z = me->body.z; p->heard_for = 6;
    steps(&gm, &io, 30);
    EXPECT((p->x - me->body.x) * (p->x - me->body.x) + (p->z - me->body.z) * (p->z - me->body.z) < before);

    /* Touched: awake at the entrance of the laboratory, not in the world, with everything; he draws back into the walls. */
    me->inventory[PLANKS] = 4;
    lab.on = 0;
    me->lab_grace = 0;
    p->x = me->body.x + 0.8f; p->z = me->body.z;
    int hurts = io.hurts;
    game_step(&gm, &io, dt);
    EXPECT(io.lab_caught == 1 && io.hurts == hurts + 1 && lab_room_at(me->body.x, me->body.z) == LAB_ENTRANCE && me->lab_grace > 4);
    EXPECT(me->inventory[PLANKS] == 4 && me->health == MAX_HEALTH && down(me) && p->state == PORT_ENTER);
    steps(&gm, &io, 60);
    EXPECT(p->state == PORT_GONE && p->shown == 0 && p->timer > 4);

    /* What was turned back on stays on. */
    lab_power(0);
    p->state = PORT_WALK; p->shown = 1; p->room = 8; p->timer = 3;
    lab_room_origin(8, &x0, &z0);
    p->x = x0 + 5.0f; p->z = z0 + 5.0f;
    me->body = (Player){p->x + 0.5f, LAB_FEET, p->z, 0, 0, 0, 1};
    me->lab_px = me->body.x; me->lab_pz = me->body.z;
    me->lab_grace = 0;
    game_step(&gm, &io, dt);
    EXPECT(io.lab_caught == 2 && lab.on == 1 && io.lab_generators == 1 && down(me));

    /* Caught in a wing as its light comes on, he is gone into the wall at once. */
    p->state = PORT_WALK; p->shown = 1; p->room = 8; p->timer = 3; p->heard_for = 0;
    p->x = x0 + 5.0f; p->z = z0 + 5.0f;
    lab_power(2);
    EXPECT(lab.on == 5 && p->state == PORT_ENTER && !p->trapped);
    steps(&gm, &io, 60);
    EXPECT(p->state == PORT_GONE);

    /* From here on he never shows in a lit room or at the entrance, nor at a
     * door with power, whatever he hears; the player in a lit room is safe. */
    lab_room_origin(6, &x0, &z0); /* a room of the first wing: lit */
    me->body = (Player){x0 + 5.5f, LAB_FEET, z0 + 5.5f, 0, 0, 0, 1};
    me->lab_px = me->body.x; me->lab_pz = me->body.z;
    me->lab_grace = 0;
    int caught = io.lab_caught, shown_steps = 0, rooms_seen = 0;
    p->timer = 0;
    for (int k = 0; k < 6000; k++) {
        io.move_x = (k / 45) % 2 ? 1.0f : -1.0f; /* pacing: loud all the time */
        game_step(&gm, &io, dt);
        if (p->state == PORT_GONE) continue;
        shown_steps++;
        rooms_seen |= 1 << p->room;
        if (lab_room_safe(p->room) || lab_room_at(p->x, p->z) != p->room || lab_wing(p->room) != 1) {
            EXPECT(!lab_room_safe(p->room) && lab_room_at(p->x, p->z) == p->room && lab_wing(p->room) == 1);
            break;
        }
    }
    io.move_x = 0;
    EXPECT(shown_steps > 300 && io.lab_caught == caught && rooms_seen != 0 && lab_room_lit(lab_room_at(me->body.x, me->body.z)));
    for (int pick = 0; pick < 64; pick++) { /* every door he may use is in the dark wing */
        float mx, mz;
        int room = lab_find_mouth(-1, 0, 0, pick, &mx, &mz);
        EXPECT(room >= 0 && lab_wing(room) == 1 && lab_room_at(mx, mz) == room);
    }
    /* Left alone, he walks his wing and changes rooms on his own. */
    me->lab_grace = 1e6f;
    p->heard_for = 0;
    rooms_seen = 0;
    for (int k = 0; k < 9000; k++) {
        game_step(&gm, &io, dt);
        if (p->state != PORT_GONE) rooms_seen |= 1 << p->room;
    }
    EXPECT(rooms_seen == (1 << 4 | 1 << 7));
    /* With nobody down there he waits where he was, and goes on when someone comes back. */
    Porteiro left = *p;
    left.events = 0;
    me->lab_grace = 0;
    int there = me->dim;
    lab_go_up(me); /* as if the door were open */
    steps(&gm, &io, 120);
    EXPECT(!down(me) && !dims[there].used && waiting_find(DIM_LAB, LAB_STATION));
    EXPECT(lab_go_down(me) && down(me));
    left.events = lab.p.events;
    EXPECT(memcmp(&left, &lab.p, sizeof left) == 0);
    EXPECT(lab.on == 5 && me->lab_slams == 2);

    /* Two runs of the same steps end the same: nothing here looks at the clock. */
    static Porteiro runs[2];
    static float ends[2];
    for (int run = 0; run < 2; run++) {
        game_init(&gm);
        lab_world(&gm, &io);
        EXPECT(lab_go_down(me));
        lab_room_origin(8, &x0, &z0);
        me->body = (Player){x0 + 5.5f, LAB_FEET, z0 + 5.5f, 0, 0, 0, 1};
        me->lab_px = me->body.x; me->lab_pz = me->body.z;
        me->lab_grace = 0;
        for (int k = 0; k < 2400; k++) {
            io.move_y = (k / 50) % 3 ? 1.0f : 0.0f;
            io.look_yaw = k * 0.01f;
            game_step(&gm, &io, dt);
        }
        runs[run] = lab.p;
        ends[run] = me->body.x + me->body.z * 64 + io.lab_caught * 4096;
    }
    io.move_y = 0;
    io.look_yaw = 0;
    EXPECT(memcmp(&runs[0], &runs[1], sizeof runs[0]) == 0 && ends[0] == ends[1]);

    game_init(&gm);
    flat_world(3);
}

/* The save keeps the laboratory inside its place: the station, what runs,
 * the Porteiro, whether it is completed and what was built there; a player
 * saved down there is back in the hut. */
static void test_lab_saves(void) {
    current = "the laboratory in the save";
    static Game gm;
    static SharedIo io;
    char path[1024];
    snprintf(path, sizeof path, "%s", tmp_path("lab.hpbw"));
    lab_world(&gm, &io);
    if (station_y < 0) return;
    int sx = station_x, sy = station_y, sz = station_z;
    uint32_t home = net_world_sum(), flags = goal_flags;
    me->body = (Player){gm.spawn_x, gm.spawn_y, gm.spawn_z, 0, 0, 0, 1};
    game_step(&gm, &io, 1 / 60.0f);
    EXPECT(waiting_find(DIM_LAB, LAB_STATION));

    /* From outside: the station, and a generator left running. */
    int d = lab_open();
    EXPECT(d > 0);
    act_in(d);
    lab_power(1);
    act_in(0);
    EXPECT(save_world(path));
    game_init(&gm);
    station_y = -1;
    int loaded = game_open_world(&gm, path, 0);
    game_place_player(&gm, loaded);
    d = dim_find(DIM_LAB, LAB_STATION);
    EXPECT(loaded && me->dim == 0 && station_x == sx && station_y == sy && station_z == sz && d > 0);
    EXPECT(d > 0 && labs_in[d].on == 2 && labs_in[d].last == 1 && !labs_in[d].done);
    EXPECT(net_world_sum() == home && goal_flags == flags); /* and no second station was built */

    /* From inside: the player is kept in the hut, and the place as it is,
     * the Porteiro where he was. */
    float lx, ly, lz;
    station_landing(&lx, &ly, &lz);
    me->body = (Player){lx, ly, lz, 0, 0, 0, 1};
    steps(&gm, &io, 2);
    EXPECT(down(me));
    lab_power(0);
    me->inventory[PLANKS] = 7;
    lab.p.state = PORT_WALK;
    lab.p.shown = 1;
    lab.p.room = 6;
    lab.p.x = 15.5f;
    lab.p.z = 45.25f;
    lab.p.heard_for = 2.5f;
    Porteiro kept = lab.p;
    kept.events = 0;
    uint32_t inside = net_world_sum();
    EXPECT(save_world(path));
    EXPECT(owner_kept.x == sx + 0.5f && owner_kept.y == sy + 1.0f && owner_kept.z == sz + 2.5f);
    game_init(&gm);
    loaded = game_open_world(&gm, path, 0);
    game_place_player(&gm, loaded);
    d = dim_find(DIM_LAB, LAB_STATION);
    EXPECT(loaded && me->dim == 0 && me->body.x == sx + 0.5f && me->body.z == sz + 2.5f && me->inventory[PLANKS] == 7);
    EXPECT(net_world_sum() == home && d > 0 && labs_in[d].on == 3 && labs_in[d].last == 0);
    EXPECT(d > 0 && memcmp(&labs_in[d].p, &kept, sizeof kept) == 0);
    act_in(d);
    EXPECT(net_world_sum() == inside);
    act_in(0);

    /* Completed, with something built: it stays so. */
    me->body = (Player){lx, ly, lz, 0, 0, 0, 1};
    steps(&gm, &io, 2);
    EXPECT(down(me));
    lab_power(2);
    for (int k = 0; k < 400 && !lab.done; k++) game_step(&gm, &io, 1 / 60.0f);
    EXPECT(lab.done && me->inventory[PORTAL_PARTS] == 1);
    int x0, z0;
    lab_room_origin(4, &x0, &z0);
    set_block(x0 + 3, LAB_FEET, z0 + 3, CHEST);
    chests[chest_for(x0 + 3, LAB_FEET, z0 + 3)].count[STONE] = 6;
    uint32_t built = net_world_sum();
    lab_go_up(me);
    game_step(&gm, &io, 1 / 60.0f);
    EXPECT(save_world(path));
    game_init(&gm);
    loaded = game_open_world(&gm, path, 0);
    game_place_player(&gm, loaded);
    d = dim_find(DIM_LAB, LAB_STATION);
    EXPECT(loaded && me->dim == 0 && d > 0 && labs_in[d].done && labs_in[d].on == 7 && labs_in[d].last == 2 && me->inventory[PORTAL_PARTS] == 1);
    if (d > 0) {
        act_in(d);
        EXPECT(net_world_sum() == built && block_at(x0 + 3, LAB_FEET, z0 + 3) == CHEST && note_here[NOTE_LAB]);
        EXPECT(chest_at(x0 + 3, LAB_FEET, z0 + 3) >= 0 && chests[chest_at(x0 + 3, LAB_FEET, z0 + 3)].count[STONE] == 6);
        EXPECT(lab.p.state == PORT_STILL && lab.p.crystal == 1);
        act_in(0);
    }
    EXPECT(net_world_sum() == home);

    /* What it keeps is read with care: a damaged one is a laboratory nobody
     * went into, one too short is refused, a longer one (a later game's) is
     * read as far as this game knows it. */
    if (d > 0) {
        act_in(d);
        Bytes good = {NULL, 0, 0, 0};
        lab_keep(&good);
        EXPECT(!good.failed && good.size == sizeof(LabSave));
        LabSave bad;
        memcpy(&bad, good.data, sizeof bad);
        bad.on = 99;
        bad.last = 7;
        bad.done = 0;
        bad.p.x = NAN;
        bad.p.state = 42;
        bad.p.room = -3;
        bad.station[0] = -5;
        Cursor c = {(const uint8_t*)&bad, sizeof bad};
        EXPECT(lab_restore(&c) && c.left == 0 && lab.on == 0 && lab.last == -1 && !lab.done && station_y == -1);
        EXPECT(lab.p.x == LAB_X0 && lab.p.state == PORT_GONE && lab.p.room == 0 && lab_sane(&lab) == 0);
        uint32_t tiny = 8;
        Cursor t = {(const uint8_t*)&tiny, sizeof tiny};
        EXPECT(!lab_restore(&t));
        static uint8_t longer[sizeof(LabSave) + 16];
        memcpy(longer, good.data, sizeof(LabSave));
        uint32_t size = sizeof longer;
        memcpy(longer, &size, sizeof size);
        Cursor l = {longer, sizeof longer};
        EXPECT(lab_restore(&l) && l.left == 0 && lab.done && lab.on == 7 && station_x == sx && station_y == sy);
        free(good.data);
        act_in(0);
    }

    /* A world saved before there was a station gets one when it is opened,
     * and only once. */
    flat_world(3);
    world_chunks = 8;
    world_seed = 3;
    game_init(&gm);
    loaded = game_open_world(&gm, NULL, 1); /* as plain as an old world: no station */
    game_place_player(&gm, loaded);
    EXPECT(station_y < 0 && dim_find(DIM_LAB, LAB_STATION) < 0);
    unlink(path);
    EXPECT(save_world(path));
    game_init(&gm);
    loaded = game_open_world(&gm, path, 0);
    game_place_player(&gm, loaded);
    EXPECT(loaded && station_y >= 0 && dim_find(DIM_LAB, LAB_STATION) > 0 && world_changed);
    uint32_t with_station = net_world_sum();
    sx = station_x;
    EXPECT(save_world(path));
    game_init(&gm);
    loaded = game_open_world(&gm, path, 0);
    game_place_player(&gm, loaded);
    EXPECT(loaded && station_x == sx && net_world_sum() == with_station);

    game_init(&gm);
    reset_known_players();
    flat_world(3);
}

/* Has the acting player look (yaw, pitch) from where they stand and press
 * break n times; *hit gets the block the crosshair was on (-1: none). */
static void break_looking(Game* gm, SharedIo* io, float yaw, float pitch, int n, int* hit) {
    me->base_yaw = me->rate_yaw = me->base_pitch = me->rate_pitch = 0;
    me->lab_px = me->body.x;
    me->lab_pz = me->body.z;
    io->look_yaw = yaw;
    io->look_pitch = pitch;
    io->move_x = io->move_y = 0;
    game_step(gm, io, 1 / 60.0f);
    int before[3];
    if (!raycast(&me->body, hit, before)) hit[0] = hit[1] = hit[2] = -1;
    for (int k = 0; k < n; k++) {
        io->breaks++;
        game_step(gm, io, 1 / 60.0f);
    }
}

/* A laboratory's structure never breaks, completed or not, whoever tries:
 * a player (with a pick, or in creative), another player over the network,
 * a mod, any rule that sets a block. What the players put there is theirs
 * to break. Its own lights still change, and a client still copies them. */
static void test_lab_structure(void) {
    current = "the laboratory's structure";
    static Game gm;
    static SharedIo io, io2;
    lab_world(&gm, &io);
    if (station_y < 0) return;
    EXPECT(lab_go_down(me) && down(me));
    int there = me->dim, x0, z0;
    /* What the plan holds is exactly what is solid there, dark or lit. */
    for (int pass = 0; pass < 2; pass++) {
        int wrong = 0, held = 0;
        for (int x = 0; x < WX; x++)
            for (int y = 0; y < WY; y++)
                for (int z = 0; z < WZ; z++) {
                    held += lab_holds(x, y, z);
                    wrong += (block_at(x, y, z) != AIR) != lab_holds(x, y, z);
                }
        EXPECT(wrong == 0 && held > WX * WZ * (WY - 6));
        lab_power(0);
    }
    /* The one question every change of a block asks. */
    lab_room_origin(4, &x0, &z0);
    EXPECT(!block_may_change(x0 - 1, LAB_FEET, z0 + 3) && block_may_change(x0 + 3, LAB_FEET, z0 + 3));
    act_in(0);
    EXPECT(!lab_holds(station_x, station_y, station_z + 2) && !lab_holds(5, 5, 5)); /* the world is not a laboratory */
    EXPECT(block_may_change(station_x, station_y, station_z + 2));
    act_in(there);

    /* Dark, a mod changes none of it either; set_block, whatever calls it, neither. */
    lab_room_origin(4, &x0, &z0);
    uint32_t dark = net_world_sum();
    api_set_block(x0 - 1, LAB_FEET, z0 + 3, AIR);      /* a wall */
    api_set_block(x0 + 3, LAB_FLOOR, z0 + 3, DIRT);    /* the floor */
    api_set_block(lab.gen_x[1], LAB_FEET, lab.gen_z[1], AIR);
    set_block(x0 + 2, LAB_TOP, z0 + 4, AIR);           /* a light */
    EXPECT(net_world_sum() == dark && structure_open == 0);

    /* Completed. */
    lab_power(1);
    lab_power(2);
    for (int k = 0; k < 400 && !lab.done; k++) game_step(&gm, &io, 1 / 60.0f);
    EXPECT(lab.done && lab_builds() && here_i == there);
    me->inventory[PICK] = 1;
    me->inventory[DIRT] = 3;
    gm.survival = 1;
    uint16_t bag[THING_TYPES];
    memcpy(bag, me->inventory, sizeof bag);
    uint32_t lit = net_world_sum();
    /* With a pick: the floor, the ceiling and its light, a wall, a doorway's threshold, the stairs, a generator. */
    struct { float x, z, yaw, pitch; } tries[8];
    int n = 0, hit[3];
    lab_room_origin(4, &x0, &z0);
    tries[n++] = (typeof(tries[0])){x0 + 5.5f, z0 + 5.5f, 0, -1.45f};          /* down */
    tries[n++] = (typeof(tries[0])){x0 + 5.5f, z0 + 5.5f, 0, 1.45f};           /* up */
    tries[n++] = (typeof(tries[0])){x0 + 2.5f, z0 + 4.5f, 0, 1.5f};            /* a light */
    tries[n++] = (typeof(tries[0])){x0 + 0.5f, z0 + 2.5f, -1.5707963f, 0};     /* a wall */
    int dx, dz, d = 0;
    while (d < LAB_DOORS && !((lab.doors >> d) & 1)) d++;
    lab_door_spot(d, &dx, &dz);
    tries[n++] = (typeof(tries[0])){dx + 0.5f, dz + 0.5f, 0, -1.45f};          /* a threshold */
    lab_room_origin(LAB_ENTRANCE, &x0, &z0);
    tries[n++] = (typeof(tries[0])){x0 + LAB_SIDE - 2.5f, z0 + 1.5f, 0, -0.6f}; /* the stairs */
    int gx0, gz0, groom = lab_room_at(lab.gen_x[0] + 0.5f, lab.gen_z[0] + 0.5f);
    lab_room_origin(groom, &gx0, &gz0);
    float side = lab.gen_x[0] - gx0 < LAB_SIDE / 2 ? 1.0f : -1.0f;
    tries[n++] = (typeof(tries[0])){lab.gen_x[0] + 0.5f + side * 1.6f, lab.gen_z[0] + 0.5f, -side * 1.5707963f, -0.36f}; /* a generator */
    for (int t = 0; t < n; t++) {
        me->body = (Player){tries[t].x, LAB_FEET, tries[t].z, 0, 0, 0, 1};
        break_looking(&gm, &io, tries[t].yaw, tries[t].pitch, 30, hit);
        EXPECT(hit[1] >= 0 && lab_holds(hit[0], hit[1], hit[2]) && block_at(hit[0], hit[1], hit[2]) != AIR);
        EXPECT(net_world_sum() == lit && memcmp(bag, me->inventory, sizeof bag) == 0 && io.dig_percent == 0);
        if (net_world_sum() != lit) printf("  the structure broke at try %d: %d %d %d\n", t, hit[0], hit[1], hit[2]);
    }
    /* In creative, where a blow breaks anything: not this. */
    creative = 1;
    me->body = (Player){tries[0].x, LAB_FEET, tries[0].z, 0, 0, 0, 1};
    break_looking(&gm, &io, 0, -1.45f, 5, hit);
    creative = 0;
    EXPECT(net_world_sum() == lit);

    /* Another player, over the network: what their screen asks for goes
     * through the host's same rules. */
    memset(&io2, 0, sizeof io2);
    Seat* other = &seats[1];
    seat_init(other);
    other->used = 1;
    other->io = &io2;
    other->dim = there;
    other->inventory[PICK] = 1;
    other->body = (Player){tries[3].x, LAB_FEET, tries[3].z + 2, 0, 0, 0, 1};
    io2.look_yaw = -1.5707963f;
    io.look_pitch = 0;
    for (int k = 0; k < 30; k++) {
        io2.breaks++;
        game_step_all(&gm, 1 / 60.0f);
    }
    act_in(there);
    EXPECT(net_world_sum() == lit && other->inventory[STONE_BRICKS] == 0 && other->inventory[STONE] == 0);
    seat_init(other);

    /* What a player puts there is theirs: placed, and broken again. */
    lab_room_origin(4, &x0, &z0);
    me->body = (Player){x0 + 5.5f, LAB_FEET, z0 + 5.5f, 0, 0, 0, 1};
    io.selected = palette_index(DIRT);
    break_looking(&gm, &io, 0, -0.7f, 0, hit); /* turned to the floor ahead */
    EXPECT(hit[1] == LAB_FLOOR && lab_holds(hit[0], hit[1], hit[2]));
    io.places++;
    game_step(&gm, &io, 1 / 60.0f);
    uint32_t built = net_world_sum();
    EXPECT(built != lit && me->inventory[DIRT] == 2);
    break_looking(&gm, &io, 0, -0.7f, 10, hit);
    EXPECT(hit[1] == LAB_FEET && !lab_holds(hit[0], hit[1], hit[2]) && block_at(hit[0], hit[1], hit[2]) == AIR);
    EXPECT(net_world_sum() == lit && me->inventory[DIRT] == 3);
    /* And a mod may change what is not the structure. */
    api_set_block(x0 + 3, LAB_FEET, z0 + 3, BRICKS);
    EXPECT(block_at(x0 + 3, LAB_FEET, z0 + 3) == BRICKS);
    api_set_block(x0 + 3, LAB_FEET, z0 + 3, AIR);
    EXPECT(net_world_sum() == lit);
    /* The saw too: what a player puts there it cuts; the structure, never, and no form is given to it. */
    {
        int ramp = MAKE_FORM(SHAPE_RAMP, DIR_PZ, 0), wall = block_at(x0 - 1, LAB_FEET, z0 + 3);
        api_set_block(x0 + 3, LAB_FEET, z0 + 3, STONE_BRICKS);
        EXPECT(cut_block(x0 + 3, LAB_FEET, z0 + 3, ramp) == CUT_DONE && form_at(x0 + 3, LAB_FEET, z0 + 3) == ramp);
        EXPECT(half_of(wall) && cut_block(x0 - 1, LAB_FEET, z0 + 3, ramp) == CUT_NOT_HERE); /* stone bricks: cut anywhere else */
        set_form(x0 - 1, LAB_FEET, z0 + 3, ramp);
        api_set_form(x0 - 1, LAB_FEET, z0 + 3, ramp);
        EXPECT(form_at(x0 - 1, LAB_FEET, z0 + 3) == 0);
        /* The chisel the same: a cube of what a player put there, never of the structure, nor carving it otherwise. */
        int cube[3] = {3, 3, 3};
        api_set_block(x0 + 2, LAB_FEET, z0 + 3, STONE_BRICKS);
        EXPECT(chisel_take(x0 + 2, LAB_FEET, z0 + 3, cube) == CUT_DONE && form_carved(form_at(x0 + 2, LAB_FEET, z0 + 3)));
        EXPECT(chisel_take(x0 - 1, LAB_FEET, z0 + 3, cube) == CUT_NOT_HERE);
        uint8_t holed[CUBES_BYTES];
        memset(holed, 0xFF, sizeof holed);
        holed[0] = 0x7F;
        EXPECT(!carve_block(x0 - 1, LAB_FEET, z0 + 3, CARVE_RES, holed) && form_at(x0 - 1, LAB_FEET, z0 + 3) == 0);
        api_set_block(x0 + 2, LAB_FEET, z0 + 3, AIR);
        api_set_block(x0 + 3, LAB_FEET, z0 + 3, AIR);
        EXPECT(net_world_sum() == lit);
    }

    /* A client copying its host's blocks gets the laboratory's lights as they change there. */
    {
        static uint8_t packed[CHUNK_ENCODED_MAX];
        int lx = x0 + 2, lz = z0 + 4, ci = lx / CHUNK, cj = lz / CHUNK;
        size_t size = net_encode_chunk(ci, cj, packed);
        world_put(lx, LAB_TOP, lz, GLASS); /* the client's copy, from before the light came on */
        EXPECT(net_decode_chunk(ci, cj, packed, size, 0) && block_at(lx, LAB_TOP, lz) == LAMP && structure_open == 0);
    }

    /* Kept through a save: the plan comes from the seed. */
    char path[1024];
    snprintf(path, sizeof path, "%s", tmp_path("lab-structure.hpbw"));
    lab_go_up(me);
    game_step(&gm, &io, 1 / 60.0f);
    EXPECT(save_world(path));
    game_init(&gm);
    int loaded = game_open_world(&gm, path, 0);
    game_place_player(&gm, loaded);
    int d2 = dim_find(DIM_LAB, LAB_STATION);
    EXPECT(loaded && d2 > 0);
    if (d2 > 0) {
        act_in(d2);
        EXPECT(lab.done && lab_holds(x0 - 1, LAB_FEET, z0 + 3) && net_world_sum() == lit);
        set_block(x0 - 1, LAB_FEET, z0 + 3, AIR);
        EXPECT(block_at(x0 - 1, LAB_FEET, z0 + 3) != AIR);
        act_in(0);
    }

    gm.survival = 0;
    game_init(&gm);
    flat_world(3);
}

/* The recipe of a laboratory's machine that makes [thing], or NULL. */
static const UiRecipe* machine_recipe(int thing) {
    for (int r = 0; r < UI_RECIPES; r++)
        if (ui_recipes[r].machine && palette[ui_recipes[r].output] == thing) return &ui_recipes[r];
    return NULL;
}

/* Asks, through io, for c (a craft's eight bytes) to be made once. */
static void ask_craft(SharedIo* io, const uint8_t* c) {
    memcpy(io->craft, c, 8);
    io->crafts++;
}

/* The piles of shards on the floor of the laboratory the rules act in. */
static int shard_piles(int* px, int* pz) {
    int n = 0;
    for (int x = 0; x < LAB_WIDE; x++)
        for (int z = 0; z < LAB_WIDE; z++)
            if (block_at(x, LAB_FEET, z) == SHARD_PILE) {
                n++;
                if (px) *px = x;
                if (pz) *pz = z;
            }
    return n;
}

/* The Porteiro turned to crystal sheds a pile of shards for each one there,
 * on the floor of his room round him, the statue left whole; a pile breaks
 * into shards, which a beacon's and a Lamp-post's last step take. A
 * laboratory completed in an older save sheds one pile for whoever comes. */
static void test_crystal_shards(void) {
    current = "the crystal's shards";
    static Game gm;
    static SharedIo io;
    lab_world(&gm, &io);
    if (station_y < 0) return;
    EXPECT(lab_go_down(me) && down(me));
    int there = me->dim;
    lab_power(0);
    lab_power(1);
    lab_power(2);
    for (int k = 0; k < 400 && lab.p.state != PORT_CRYSTAL; k++) game_step(&gm, &io, 1 / 60.0f);
    EXPECT(lab.p.state == PORT_CRYSTAL && !lab.shards && shard_piles(NULL, NULL) == 0);
    /* Two there when he turns: two piles. */
    seats[1].used = 1;
    seats[1].dim = there;
    lab.p.crystal = 0.999f;
    game_step(&gm, &io, 1 / 60.0f);
    EXPECT(lab.done && lab.shards && lab.p.state == PORT_STILL && lab.p.crystal == 1);
    int x = -1, z = -1, room = lab_room_at(lab.p.x, lab.p.z);
    EXPECT(shard_piles(&x, &z) == 2 && room >= 0 && lab_room_at(x + 0.5f, z + 0.5f) == room);
    EXPECT(FORM_SHAPE(form_at(x, LAB_FEET, z)) == SHAPE_HALF && block_may_change(x, LAB_FEET, z) && !lab_holds(x, LAB_FEET, z));
    EXPECT(me->inventory[CRYSTAL_SHARDS] == 0 && seats[1].inventory[CRYSTAL_SHARDS] == 0);
    EXPECT(drop_for(SHARD_PILE) == CRYSTAL_SHARDS && palette_index(CRYSTAL_SHARDS) >= 0 && palette_index(SHARD_PILE) < 0);
    seat_init(&seats[1]);

    /* A bag without room for a whole pile leaves it be; with room, it gives
     * them all. */
    gm.survival = 1;
    me->body = (Player){x + 0.5f, LAB_FEET + 0.5f, z + 0.5f, 0, 0, 0, 1};
    me->inventory[CRYSTAL_SHARDS] = STACK - SHARD_PILE_GIVES + 1;
    int hit[3];
    break_looking(&gm, &io, 0, -1.5f, 4, hit);
    EXPECT(hit[0] == x && hit[1] == LAB_FEET && hit[2] == z && block_at(x, LAB_FEET, z) == SHARD_PILE);
    EXPECT(me->inventory[CRYSTAL_SHARDS] == STACK - SHARD_PILE_GIVES + 1);
    me->inventory[CRYSTAL_SHARDS] = 0;
    break_looking(&gm, &io, 0, -1.5f, 4, hit);
    EXPECT(block_at(x, LAB_FEET, z) == AIR && me->inventory[CRYSTAL_SHARDS] == SHARD_PILE_GIVES && shard_piles(NULL, NULL) == 1);
    gm.survival = 0;

    /* Once only: more steps lay no more. */
    steps(&gm, &io, 30);
    EXPECT(shard_piles(NULL, NULL) == 1);

    /* Completed before there were shards: its save has none, the Porteiro
     * is kept as he was, and the first step there sheds one pile. */
    shard_piles(&x, &z);
    set_block(x, LAB_FEET, z, AIR);
    Bytes kept = {NULL, 0, 0, 0};
    lab_keep(&kept);
    EXPECT(!kept.failed && kept.size == sizeof(LabSave));
    if (!kept.failed) {
        static uint8_t older[sizeof(LabSave)];
        uint32_t size = offsetof(LabSave, shards);
        memcpy(older, kept.data, size);
        memcpy(older, &size, sizeof size);
        Porteiro was = lab.p;
        Cursor c = {older, size};
        EXPECT(lab_restore(&c) && c.left == 0 && lab.done && !lab.shards && lab.p.state == was.state && lab.p.x == was.x);
        game_step(&gm, &io, 1 / 60.0f);
        EXPECT(lab.shards && shard_piles(NULL, NULL) == 1);
    }
    free(kept.data);

    /* What a beacon's last step and a Lamp-post's take. */
    EXPECT(beacon_steps[BEACON_LEVELS].thing == CRYSTAL_SHARDS && beacon_steps[BEACON_LEVELS].count <= SHARD_PILE_GIVES);
    EXPECT(lamppost_steps[LAMPPOST_TOP].thing == CRYSTAL_SHARDS &&
           lamppost_steps[LAMPPOST_TOP].count > beacon_steps[BEACON_LEVELS].count);

    lab_go_up(me);
    game_init(&gm);
    reset_known_players();
    flat_world(3);
}

/* The laboratory as a base: completed, the
 * towers' note lies by one of its machines, and whoever reads it makes
 * Lamp-posts there, at a machine only (the workbench no longer does). */
static void test_lab_base(void) {
    current = "the laboratory as a base";
    static Game gm;
    static SharedIo io;
    const float dt = 1 / 60.0f;
    const UiRecipe* u = machine_recipe(LAMPPOST);
    EXPECT(u && u->note == NOTE_WARDS && u->station < 0 && u->tool < 0);
    for (int r = 0; r < UI_RECIPES; r++)
        if (palette[ui_recipes[r].output] == LAMPPOST) EXPECT(ui_recipes[r].machine);
    if (!u) return;
    uint8_t real[8] = {(uint8_t)u->input[0], (uint8_t)u->amount[0], u->input[1] < 0 ? 255 : (uint8_t)u->input[1],
                       (uint8_t)u->amount[1], (uint8_t)u->output, (uint8_t)u->count, LAB_MACHINE_STATION, 255};
    lab_world(&gm, &io);
    if (station_y < 0) return;
    gm.survival = 1;
    EXPECT(lab_go_down(me) && down(me));
    EXPECT(!note_here[NOTE_WARDS]); /* not before it is completed */
    lab_power(0);
    lab_power(1);
    lab_power(2);
    for (int k = 0; k < 600 && !lab.done; k++) game_step(&gm, &io, dt);
    EXPECT(lab.done && note_here[NOTE_LAB] && note_here[NOTE_WARDS]);
    /* It lies on the floor of a room with a machine, not in anything solid. */
    int w = (lab.last + 1) % LAB_WINGS, nx = (int)floorf(note_x[NOTE_WARDS]), nz = (int)floorf(note_z[NOTE_WARDS]);
    EXPECT(lab_room_at(note_x[NOTE_WARDS], note_z[NOTE_WARDS]) == lab_room_at(lab.bench_x[w] + 0.5f, lab.bench_z[w] + 0.5f));
    EXPECT(note_y[NOTE_WARDS] == LAB_FEET && block_at(nx, LAB_FEET, nz) == AIR && lab_room_at(note_x[NOTE_WARDS], note_z[NOTE_WARDS]) >= 0);
    int a = palette[u->input[0]], b = palette[u->input[1]];
    me->inventory[a] = 10;
    me->inventory[b] = 10;
    me->notes_read = 1u << NOTE_LAB;
    /* At a machine, not knowing it: nothing. */
    use_bench(&gm, &io, w, 1);
    Player by_machine = me->body;
    steps(&gm, &io, 20);
    EXPECT(io.survival_flags & SURVIVAL_NEAR_LAB);
    ask_craft(&io, real);
    steps(&gm, &io, 1);
    EXPECT(me->inventory[LAMPPOST] == 0 && me->inventory[a] == 10);
    /* The note read (standing by it, looking down at it): now it is made. */
    me->body = (Player){note_x[NOTE_WARDS], LAB_FEET, note_z[NOTE_WARDS] + 1.2f, 0, 0, 0, 1};
    me->base_yaw = me->rate_yaw = me->base_pitch = me->rate_pitch = 0;
    io.look_yaw = 0;
    io.look_pitch = -0.95f + 0.25f;
    game_step(&gm, &io, dt);
    io.places++;
    game_step(&gm, &io, dt);
    io.look_pitch = 0;
    steps(&gm, &io, 5);
    EXPECT(io.note_id == NOTE_WARDS && (me->notes_read >> NOTE_WARDS & 1u) && (goal_flags >> (NOTE_SHIFT + NOTE_WARDS) & 1u));
    me->body = by_machine;
    steps(&gm, &io, 20);
    ask_craft(&io, real);
    steps(&gm, &io, 1);
    EXPECT(me->inventory[LAMPPOST] == u->count && me->inventory[a] == 10 - u->amount[0] && me->inventory[b] == 10 - u->amount[1]);
    /* A laboratory completed in an older save shows the note too: it is
     * worked out from what it keeps (done, the last wing), not saved. */
    note_here[NOTE_WARDS] = 0;
    lab_show_note();
    EXPECT(note_here[NOTE_WARDS] && lab_room_at(note_x[NOTE_WARDS], note_z[NOTE_WARDS]) == lab_room_at(lab.bench_x[w] + 0.5f, lab.bench_z[w] + 0.5f));

    lab_go_up(me);
    game_init(&gm);
    reset_known_players();
    flat_world(3);
}

/* The cots at the entrance of the laboratory completed (lab.c, Living there). */
static int lab_cots_laid(void) {
    int x0, z0, n = 0;
    lab_room_origin(LAB_ENTRANCE, &x0, &z0);
    for (int x = x0; x < x0 + LAB_SIDE; x++)
        for (int z = z0; z < z0 + LAB_SIDE; z++) n += block_at(x, LAB_FEET, z) == COT;
    return n;
}

/* Completed, the laboratory is somewhere to live: lying down on one of its
 * cots makes it where that player wakes after fainting, in the world or in
 * the laboratory; on a cot in the world, the start again. */
static void test_lab_home(void) {
    current = "living in the laboratory";
    static Game gm;
    static SharedIo io;
    const float dt = 1 / 60.0f;
    lab_world(&gm, &io);
    if (station_y < 0) return;
    gm.survival = 1;
    EXPECT(lab_go_down(me) && down(me));
    EXPECT(lab_cots_laid() == 0 && !lab.cots); /* none before it is completed */
    lab_power(0);
    lab_power(1);
    lab_power(2);
    for (int k = 0; k < 600 && !lab.done; k++) game_step(&gm, &io, dt);
    EXPECT(lab.done && lab.cots && lab_cots_laid() == LAB_COTS);
    int x0, z0;
    lab_room_origin(LAB_ENTRANCE, &x0, &z0);
    int cx = x0, cz = z0 + LAB_SIDE - 1;
    EXPECT(block_at(cx, LAB_FEET, cz) == COT && FORM_SHAPE(form_at(cx, LAB_FEET, cz)) == SHAPE_HALF);
    EXPECT(block_may_change(cx, LAB_FEET, cz)); /* the laboratory's, not its structure's */
    /* Lying down on it (place on it, looking at it). */
    me->body = (Player){cx + 0.5f, LAB_FEET, cz - 1.5f, 0, 0, 0, 1};
    me->lab_px = me->body.x;
    me->lab_pz = me->body.z;
    me->base_yaw = me->rate_yaw = me->base_pitch = me->rate_pitch = 0;
    io.look_yaw = 3.14159265f;
    io.look_pitch = -0.7f + 0.25f;
    io.move_x = io.move_y = 0;
    game_step(&gm, &io, dt);
    int events = me->portal_events;
    io.places++;
    game_step(&gm, &io, dt);
    io.look_pitch = 0;
    EXPECT(me->lives == LIVES_LAB && me->bed_x == cx && me->bed_y == LAB_FEET && me->bed_z == cz);
    EXPECT(me->portal_events == events + 1 && me->portal_said == PORTAL_SAID_HOME && me->portal_said_index == LIVES_LAB);
    EXPECT(block_at(cx, LAB_FEET, cz) == COT && block_at(cx, LAB_FEET, cz - 1) == AIR); /* nothing was built against it */
    /* Fainting in the laboratory: on the cot, not at the foot of the stairs. */
    me->body = (Player){x0 + 5.5f, LAB_FEET, z0 + 4.5f, 0, 0, 0, 1};
    me->health = 0;
    game_step(&gm, &io, dt);
    EXPECT(down(me) && me->health == MAX_HEALTH && fabsf(me->body.x - (cx + 0.5f)) < 0.01f && fabsf(me->body.z - (cz + 0.5f)) < 0.01f);
    EXPECT(!collides(me->body.x, me->body.y, me->body.z));
    /* Back up in the world, fainting there: down on the cot again, the bag
     * left where they fell, and the way out the station's hut. */
    lab_go_up(me);
    game_for(&gm, me);
    EXPECT(me->dim == 0);
    float hx, hy, hz;
    station_spot((int)(me - seats), &hx, &hy, &hz);
    Player fell = me->body;
    me->inventory[STONE] = 5;
    me->health = 0;
    game_step(&gm, &io, dt);
    EXPECT(down(me) && fabsf(me->body.x - (cx + 0.5f)) < 0.01f && fabsf(me->body.z - (cz + 0.5f)) < 0.01f);
    EXPECT(me->bag_here && !me->bag_away && me->bag[STONE] == 5 && me->inventory[STONE] == 0);
    EXPECT(fabsf(me->bag_x - fell.x) < 1.5f && fabsf(me->bag_z - fell.z) < 1.5f);
    EXPECT(me->home_x == hx && me->home_y == hy && me->home_z == hz);
    /* The cot broken: at the foot of the stairs, still living there. */
    lab_set(cx, LAB_FEET, cz, AIR);
    me->health = 0;
    game_step(&gm, &io, dt);
    EXPECT(down(me) && me->lives == LIVES_LAB && lab_room_at(me->body.x, me->body.z) == LAB_ENTRANCE &&
           fabsf(me->body.z - (cz + 0.5f)) > 3);
    /* A laboratory completed before there were cots lays them for whoever comes. */
    for (int x = x0; x < x0 + LAB_SIDE; x++)
        for (int z = z0; z < z0 + LAB_SIDE; z++)
            if (block_at(x, LAB_FEET, z) == COT) lab_set(x, LAB_FEET, z, AIR);
    lab.cots = 0;
    game_step(&gm, &io, dt);
    EXPECT(lab.cots && lab_cots_laid() == LAB_COTS);
    /* A cot in the world (the Light's): the start again. */
    lab_go_up(me);
    game_for(&gm, me);
    EXPECT(lab_bed_use(10, 5, 10) && me->lives == LIVES_START && me->portal_said_index == LIVES_START);
    me->health = 0;
    game_step(&gm, &io, dt);
    EXPECT(me->dim == 0 && me->body.x == gm.spawn_x && me->body.z == gm.spawn_z);
    /* A host's numbers for it are kept within what they can be. */
    Seat odd = *me;
    odd.lives = 9;
    odd.bed_x = -4;
    odd.bed_z = 900;
    mend_seat(&odd);
    EXPECT(odd.lives == LIVES_START && odd.bed_x == 0 && odd.bed_z == 0);
    me->lives = LIVES_START;
    me->bag_here = 0;
}

/* The portal pieces are made only at a completed laboratory's machine, as
 * its recipe says, by a player who read the note that teaches it; the
 * notes each player read are kept in the save (version 17). */
/* Using a workstation (place on it) opens its recipes, with nothing built
 * against it; what is made there is made only within its reach. */
static void test_station_use(void) {
    current = "workstations used";
    static Game gm;
    static SharedIo io;
    lab_world(&gm, &io);
    gm.survival = 1;
    steps(&gm, &io, 2);
    int bx = (int)floorf(me->body.x) - 6, by = (int)floorf(me->body.y), bz = (int)floorf(me->body.z) - 8; /* away from the first note */
    for (int x = bx - 1; x <= bx + 1; x++) /* a clear spot, on the ground */
        for (int z = bz - 1; z <= bz + 3; z++) {
            world_put(x, by - 1, z, STONE);
            for (int y = by; y < by + 4; y++) world_put(x, y, z, AIR);
        }
    const int kinds[4] = {WORKBENCH, KILN, CAMPFIRE, STOVE};
    const int places[4] = {STATION_PLACE_WORKBENCH, STATION_PLACE_KILN, STATION_PLACE_CAMPFIRE, STATION_PLACE_STOVE};
    for (int k = 0; k < 4; k++) {
        set_block(bx, by, bz, kinds[k]);
        me->body = (Player){bx + 0.5f, (float)by, bz + 0.5f + 1.6f, 0, 0, 0, 1};
        me->base_yaw = me->rate_yaw = me->base_pitch = me->rate_pitch = 0;
        io.look_yaw = 0;
        io.look_pitch = -0.61f + 0.25f;
        io.move_x = io.move_y = 0;
        me->inventory[PLANKS] = 5;
        io.selected = palette_index(PLANKS);
        steps(&gm, &io, 2);
        EXPECT(io.station_aim == places[k] + 1);
        int opens = io.station_opens;
        io.places++;
        steps(&gm, &io, 2);
        EXPECT(io.station_opens == opens + 1 && io.station_place == places[k]);
        EXPECT(me->inventory[PLANKS] == 5 && block_at(bx, by + 1, bz) == AIR && block_at(bx, by, bz + 1) == AIR);
    }
    /* At the workbench: its recipe made there, not far from it. */
    set_block(bx, by, bz, WORKBENCH);
    const uint8_t board[8] = {(uint8_t)palette_index(WOOD), 1, 255, 0, (uint8_t)palette_index(PLANKS), 1,
                              (uint8_t)palette_index(WORKBENCH), (uint8_t)palette_index(KNIFE)};
    me->inventory[WOOD] = 3;
    me->inventory[KNIFE] = 1;
    me->inventory[PLANKS] = 0;
    steps(&gm, &io, 20);
    EXPECT(io.survival_flags & SURVIVAL_NEAR_WORKBENCH);
    ask_craft(&io, board);
    steps(&gm, &io, 1);
    EXPECT(me->inventory[PLANKS] == 1 && me->inventory[WOOD] == 2);
    me->body.z += 12;
    steps(&gm, &io, 20);
    EXPECT(!(io.survival_flags & SURVIVAL_NEAR_WORKBENCH) && io.station_aim == 0);
    ask_craft(&io, board);
    steps(&gm, &io, 1);
    EXPECT(me->inventory[PLANKS] == 1 && me->inventory[WOOD] == 2);
}

static void test_lab_recipes(void) {
    current = "the laboratory's machines";
    static Game gm;
    static SharedIo io, io2;
    const float dt = 1 / 60.0f;
    const UiRecipe* u = machine_recipe(PORTAL_PARTS);
    EXPECT(u && u->note == NOTE_LAB && u->station < 0 && u->tool < 0);
    if (!u) return;
    for (int r = 0; r < UI_RECIPES; r++) /* the only things only a machine makes: the portal parts, the pocket key and the Lamp-post */
        if (ui_recipes[r].machine)
            EXPECT((palette[ui_recipes[r].output] == PORTAL_PARTS || palette[ui_recipes[r].output] == POCKET_KEY ||
                    palette[ui_recipes[r].output] == LAMPPOST) && ui_recipes[r].note >= 0);
    uint8_t real[8] = {(uint8_t)u->input[0], (uint8_t)u->amount[0], u->input[1] < 0 ? 255 : (uint8_t)u->input[1],
                       (uint8_t)u->amount[1], (uint8_t)u->output, (uint8_t)u->count, LAB_MACHINE_STATION, 255};
    lab_world(&gm, &io);
    if (station_y < 0) return;
    gm.survival = 1;
    EXPECT(lab_go_down(me) && down(me));
    int a = palette[u->input[0]], b = palette[u->input[1]];
    me->inventory[a] = 10;
    me->inventory[b] = 10;
    /* Beside a bench, dark: no workstation, and using it only knocks. */
    lab.p.timer = 1000;
    int opens = io.station_opens, bench_at[3] = {lab.bench_x[0], LAB_FEET, lab.bench_z[0]};
    use_bench(&gm, &io, 0, 1);
    Player by_machine = me->body;
    me->notes_read = 1u << NOTE_LAB;
    steps(&gm, &io, 20);
    EXPECT(!(io.survival_flags & SURVIVAL_NEAR_LAB) && io.notes_read == 1 << NOTE_LAB);
    EXPECT(io.station_opens == opens && block_at(bench_at[0], bench_at[1], bench_at[2]) == LAB_BENCH);
    EXPECT(io.lab_flags & LAB_AIM_BENCH_OFF);
    ask_craft(&io, real);
    steps(&gm, &io, 1);
    EXPECT(me->inventory[PORTAL_PARTS] == 0 && me->inventory[a] == 10);
    /* Its wing's generator runs: the bench lights up and works, before the
     * rest of the place does; using it opens its recipes. Its generator,
     * in another room, is no workstation. */
    lab_power(0);
    EXPECT(!lab.done && block_at(bench_at[0], bench_at[1], bench_at[2]) == LAB_BENCH_ON && lab_bench_works(0) && !lab_bench_works(1));
    use_bench(&gm, &io, 0, 1);
    steps(&gm, &io, 20);
    EXPECT(io.station_opens == opens + 1 && io.station_place == STATION_PLACE_MACHINE && (io.lab_flags & LAB_AIM_BENCH_ON));
    EXPECT((io.survival_flags & SURVIVAL_NEAR_LAB) && block_at(bench_at[0], bench_at[1], bench_at[2]) == LAB_BENCH_ON);
    ask_craft(&io, real);
    steps(&gm, &io, 1);
    EXPECT(me->inventory[PORTAL_PARTS] == 1 && me->inventory[a] == 10 - u->amount[0]);
    me->inventory[PORTAL_PARTS] = 0;
    me->inventory[a] = me->inventory[b] = 10;
    start_generator(&gm, &io, 1);
    steps(&gm, &io, 20);
    EXPECT(lab_bench_works(1) && !(io.survival_flags & SURVIVAL_NEAR_LAB)); /* by the generator, far from the bench */
    me->notes_read = 0;

    /* Completed: every bench runs, and none of them breaks. */
    lab_power(2);
    for (int k = 0; k < 400 && !lab.done; k++) game_step(&gm, &io, dt);
    EXPECT(lab.done && me->inventory[PORTAL_PARTS] == 1);
    for (int w = 0; w < LAB_WINGS; w++) {
        EXPECT(block_at(lab.bench_x[w], LAB_FEET, lab.bench_z[w]) == LAB_BENCH_ON && !block_may_change(lab.bench_x[w], LAB_FEET, lab.bench_z[w]));
        int dug = 0;
        for (int k = 0; k < 4; k++) {
            use_bench(&gm, &io, w, 0);
            steps(&gm, &io, 30);
            dug += block_at(lab.bench_x[w], LAB_FEET, lab.bench_z[w]) != LAB_BENCH_ON;
        }
        EXPECT(!dug);
    }
    /* Placing on one opens it: nothing is built against it. */
    opens = io.station_opens;
    int planks = me->inventory[PLANKS] = 5;
    io.selected = palette_index(PLANKS);
    use_bench(&gm, &io, 1, 1);
    steps(&gm, &io, 2);
    EXPECT(io.station_opens == opens + 1 && me->inventory[PLANKS] == planks);
    me->body = by_machine;
    steps(&gm, &io, 20);
    EXPECT((io.survival_flags & SURVIVAL_NEAR_LAB) && stations_near(me->body.x, me->body.y + 0.5f, me->body.z) == SURVIVAL_NEAR_LAB);
    /* A laboratory kept from before there were benches gets them when it
     * opens; where a player built on the spot, it leaves what they built. */
    world_put(bench_at[0], bench_at[1], bench_at[2], AIR);
    world_put(lab.bench_x[1], LAB_FEET, lab.bench_z[1], PLANKS);
    EXPECT(lab_open() == here_i);
    EXPECT(block_at(bench_at[0], bench_at[1], bench_at[2]) == LAB_BENCH_ON && block_at(lab.bench_x[1], LAB_FEET, lab.bench_z[1]) == PLANKS);
    EXPECT(block_may_change(lab.bench_x[1], LAB_FEET, lab.bench_z[1]) && !lab_bench_works(1));
    lab_set(lab.bench_x[1], LAB_FEET, lab.bench_z[1], AIR);
    lab_open();
    EXPECT(lab_bench_works(1));
    /* Not knowing it (the note not read), nothing is made. */
    ask_craft(&io, real);
    steps(&gm, &io, 1);
    EXPECT(me->inventory[PORTAL_PARTS] == 1 && me->inventory[a] == 10 && io.notes_read == 0);
    /* The notes at the entrance, read: now this player knows it. */
    me->body = (Player){note_x[NOTE_LAB], LAB_FEET, note_z[NOTE_LAB] + 1.2f, 0, 0, 0, 1};
    me->base_yaw = me->rate_yaw = me->base_pitch = me->rate_pitch = 0;
    io.look_yaw = 0;
    io.look_pitch = -0.95f + 0.25f;
    game_step(&gm, &io, dt);
    io.places++;
    game_step(&gm, &io, dt);
    io.look_pitch = 0;
    steps(&gm, &io, 20);
    EXPECT(io.note_id == NOTE_LAB && me->notes_read == 1u << NOTE_LAB && io.notes_read == 1 << NOTE_LAB);
    /* Far from the machines (at the entrance), not yet. */
    EXPECT(!(io.survival_flags & SURVIVAL_NEAR_LAB));
    ask_craft(&io, real);
    steps(&gm, &io, 1);
    EXPECT(me->inventory[PORTAL_PARTS] == 1);
    /* At a machine: made, from what the recipe takes. */
    me->body = by_machine;
    steps(&gm, &io, 20);
    ask_craft(&io, real);
    steps(&gm, &io, 1);
    EXPECT(me->inventory[PORTAL_PARTS] == 2 && me->inventory[a] == 10 - u->amount[0] && me->inventory[b] == 10 - u->amount[1]);
    /* Recipes made up by a client (or a mod) make none: other inputs, another
     * amount, no machine; nor does the machine's byte make anything else. */
    uint8_t cheap[8], more[8], loose[8], other[8];
    memcpy(cheap, real, 8);
    cheap[0] = (uint8_t)palette_index(DIRT);
    cheap[1] = 1;
    me->inventory[DIRT] = 5;
    memcpy(more, real, 8);
    more[5] = 9;
    memcpy(loose, real, 8);
    loose[6] = 255;
    uint8_t glass[8] = {(uint8_t)palette_index(SAND), 1, 255, 0, (uint8_t)palette_index(GLASS), 1, LAB_MACHINE_STATION, 255};
    me->inventory[SAND] = 5;
    memcpy(other, glass, 8);
    const uint8_t* lies[4] = {cheap, more, loose, other};
    int glass_had = me->inventory[GLASS];
    for (int k = 0; k < 4; k++) {
        ask_craft(&io, lies[k]);
        steps(&gm, &io, 1);
    }
    EXPECT(me->inventory[PORTAL_PARTS] == 2 && me->inventory[DIRT] == 5 && me->inventory[SAND] == 5 && me->inventory[GLASS] == glass_had);
    EXPECT(me->inventory[a] == 10 - u->amount[0]);
    /* Another player there who has not read the note: nothing, even at the machine. */
    memset(&io2, 0, sizeof io2);
    Seat* other_one = &seats[1];
    seat_init(other_one);
    other_one->used = 1;
    other_one->io = &io2;
    other_one->dim = me->dim;
    other_one->body = by_machine;
    other_one->body.z += 0.6f;
    other_one->inventory[a] = 10;
    other_one->inventory[b] = 10;
    ask_craft(&io2, real);
    for (int k = 0; k < 3; k++) game_step_all(&gm, dt);
    EXPECT(other_one->inventory[PORTAL_PARTS] == 0 && other_one->inventory[a] == 10 && (io2.survival_flags & SURVIVAL_NEAR_LAB));
    other_one->notes_read = 1u << NOTE_LAB; /* read: then yes */
    ask_craft(&io2, real);
    for (int k = 0; k < 3; k++) game_step_all(&gm, dt);
    EXPECT(other_one->inventory[PORTAL_PARTS] == 1);
    seat_init(other_one);
    game_for(&gm, &seats[0]);

    /* Back in the world, knowing it: no machine there. */
    float ex, ey, ez;
    lab_exit_spot(&ex, &ey, &ez);
    me->body = (Player){ex, ey, ez, 0, 0, 0, 1};
    steps(&gm, &io, 20);
    EXPECT(!down(me) && !(io.survival_flags & SURVIVAL_NEAR_LAB));
    ask_craft(&io, real);
    steps(&gm, &io, 1);
    EXPECT(me->inventory[PORTAL_PARTS] == 2);

    /* The save keeps what each player read: the owner's and another's. */
    char path[1024];
    snprintf(path, sizeof path, "%s", tmp_path("lab-notes.hpbw"));
    reset_known_players();
    known[known_count++] = (PlayerSave){.id = 55, .name = "Caco", .x = 20.5f, .y = 30, .z = 20.5f, .health = MAX_HEALTH,
                                        .notes_read = 1u << 3 | 1u << NOTE_LAB};
    uint32_t world_notes = goal_flags >> NOTE_SHIFT;
    me->notes_read = 1u << NOTE_LAB | 1u << 1;
    EXPECT(save_world(path) && file_version(path) == SAVE_VERSION);
    game_init(&gm);
    me->notes_read = 0;
    int loaded = game_open_world(&gm, path, 0);
    game_place_player(&gm, loaded);
    EXPECT(loaded && me->notes_read == (1u << NOTE_LAB | 1u << 1) && known_player(55) &&
           known_player(55)->notes_read == (1u << 3 | 1u << NOTE_LAB) && world_notes != me->notes_read);

    gm.survival = 0;
    game_init(&gm);
    reset_known_players();
    flat_world(3);
}

/* A player's Antessala: a lit room of its own, beside the world, that only
 * its owner builds in, whose walls nobody breaks, and that the save keeps. */
static void test_antessala(void) {
    current = "the Antessala";
    static Game gm;
    static SharedIo io;
    lab_world(&gm, &io);
    float wx = me->body.x, wz = me->body.z;
    EXPECT(ante_go_in(me));
    EXPECT(dims[me->dim].kind == DIM_ANTE && dims[me->dim].keep && antes_in[me->dim].owner == me->id);
    EXPECT(fabsf(me->home_x - wx) < 0.01f && fabsf(me->home_z - wz) < 0.01f);
    EXPECT(!ante_go_in(me)); /* already there */
    game_for(&gm, me);
    EXPECT(in_ante && !in_lab && !at_home && !away && WX == ANTE_WIDE);
    int mx = ANTE_X0 + ANTE_SIDE / 2, mz = mx;
    EXPECT(!collides(me->body.x, me->body.y, me->body.z) && collides(me->body.x, me->body.y - 0.5f, me->body.z));
    EXPECT(block_at(mx, ANTE_FLOOR, mz) == STONE_BRICKS && block_at(mx, ANTE_TOP - 1, mz) == AIR && block_at(ANTE_X0 - 1, ANTE_FEET, mz) == SHADE);
    int lamps = 0;
    for (int x = ANTE_X0; x < ANTE_X0 + ANTE_SIDE; x++)
        for (int z = ANTE_X0; z < ANTE_X0 + ANTE_SIDE; z++) lamps += block_at(x, ANTE_TOP, z) == LAMP;
    EXPECT(lamps == 4);
    gm.survival = 1;
    steps(&gm, &io, 30);
    chunk_light(mx / CHUNK, mz / CHUNK);
    EXPECT(me->mist == 0 && !place_night(place_sky()) && me->cold_rate > 0 && light_at(mx, ANTE_FEET, mz) > 0);

    /* Its owner builds and breaks inside; its walls, floor and ceiling hold. */
    EXPECT(block_may_change(mx, ANTE_FEET, mz) && !block_may_change(ANTE_X0 - 1, ANTE_FEET, mz));
    EXPECT(!block_may_change(mx, ANTE_FLOOR, mz) && !block_may_change(mx, ANTE_TOP, mz) && !block_may_change(0, 0, 0));
    int hit[3];
    me->inventory[PICK] = 1;
    me->body = (Player){ANTE_X0 + 1.5f, ANTE_FEET, mz + 0.5f, 0, 0, 0, 1};
    break_looking(&gm, &io, -1.5707963f, 0.25f, 40, hit); /* the wall at the room's west side */
    EXPECT(hit[0] == ANTE_X0 - 1 && block_at(hit[0], hit[1], hit[2]) == SHADE && !me->inventory[SHADE]);
    set_block(mx, ANTE_FEET, mz, PLANKS);
    EXPECT(block_at(mx, ANTE_FEET, mz) == PLANKS);
    /* Nobody else does: another player's hand changes nothing in it. */
    Seat* owner = me;
    Seat other = SEAT_NEW(0);
    other.id = 77;
    me = &other;
    EXPECT(!block_may_change(mx, ANTE_FEET, mz) && !block_may_change(mx, ANTE_FEET + 1, mz));
    set_block(mx, ANTE_FEET, mz, AIR);
    EXPECT(block_at(mx, ANTE_FEET, mz) == PLANKS);
    me = owner;
    int mine = me->dim;
    /* Their own is another place, and so is the world for both. */
    int theirs = ante_open(77);
    EXPECT(theirs > 0 && theirs != mine && antes_in[theirs].owner == 77 && dims[theirs].id != dims[mine].id);
    EXPECT(ante_open(me->id) == mine && ante_id(77, 0, 1) == ante_id(77, 0, 0) + 1);
    act_in(0);
    EXPECT(block_may_change(10, 3, 10));
    game_for(&gm, me);

    /* Fainted in it: awake in the middle of the room, with everything. */
    me->inventory[STICK] = 3;
    me->health = 0;
    steps(&gm, &io, 2);
    EXPECT(dims[me->dim].kind == DIM_ANTE && me->inventory[STICK] == 3 && fabsf(me->body.x - (mx + 0.5f)) < 0.01f);

    /* Back out where they went in; the save keeps the place and whose it is. */
    ante_go_out(me);
    EXPECT(me->dim == 0 && fabsf(me->body.x - wx) < 0.01f && fabsf(me->body.z - wz) < 0.01f);
    steps(&gm, &io, 2); /* nobody in it: it waits as bytes */
    EXPECT(dim_find(DIM_ANTE, ante_id(me->id, 0, 0)) < 0 && waiting_find(DIM_ANTE, ante_id(me->id, 0, 0)));
    char path[1024];
    snprintf(path, sizeof path, "%s", tmp_path("ante.hpbw"));
    EXPECT(save_world(path));
    game_init(&gm);
    int loaded = game_open_world(&gm, path, 0);
    game_place_player(&gm, loaded);
    EXPECT(loaded && me->dim == 0);
    EXPECT(ante_go_in(me));
    game_for(&gm, me);
    EXPECT(in_ante && ante.owner == me->id && ante.built && block_at(mx, ANTE_FEET, mz) == PLANKS);
    EXPECT(!block_may_change(ANTE_X0 - 1, ANTE_FEET, mz));
    ante_go_out(me);
    game_for(&gm, me);
    gm.survival = 0;
    game_init(&gm);
    flat_world(3);
}

/* Saves a world as version 19 did: without its portals (it must have none). */
/* A save of this version as version 20 would have it: no Light at the end of the rest. */
/* A save as version 23 wrote it: without the (empty) Lamp-posts at the end of the rest. */
static void as_version_24(const char* path) {
    size_t size = 0;
    uint8_t* bytes = read_file(path, &size);
    if (!bytes || size < SAVE_PIECES_AT) return;
    uint32_t done_at = 0, cut = sizeof(LandSave); /* no land */
    for (int slot = 0; slot < 2; slot++) {
        SaveRoot root;
        memcpy(&root, bytes + SAVE_ROOT_AT(slot), sizeof root);
        if (root.magic != SAVE_ROOT_MAGIC || root.rest.size < cut || root.rest.at + root.rest.size > size) continue;
        LandSave tail;
        memcpy(&tail, bytes + root.rest.at + root.rest.size - cut, sizeof tail);
        if (root.rest.at != done_at && (tail.size != sizeof tail || tail.bytes != 0)) continue;
        done_at = root.rest.at;
        root.rest.size -= cut;
        root.rest.hash = bytes_hash(bytes + root.rest.at, root.rest.size);
        root.header.version = 24;
        root.hash = bytes_hash(&root, offsetof(SaveRoot, hash));
        memcpy(bytes + SAVE_ROOT_AT(slot), &root, sizeof root);
    }
    uint32_t version = 24;
    memcpy(bytes + offsetof(SaveHeader, version), &version, sizeof version);
    FILE* f = fopen(path, "wb");
    if (f) {
        fwrite(bytes, 1, size, f);
        fclose(f);
    }
    free(bytes);
}

static void as_version_23(const char* path) {
    as_version_24(path); /* without the land at the end of the rest first */
    size_t size = 0;
    uint8_t* bytes = read_file(path, &size);
    if (!bytes || size < SAVE_PIECES_AT) return;
    uint32_t done_at = 0, cut = sizeof(LamppostsSave); /* no Lamp-post */
    for (int slot = 0; slot < 2; slot++) {
        SaveRoot root;
        memcpy(&root, bytes + SAVE_ROOT_AT(slot), sizeof root);
        if (root.magic != SAVE_ROOT_MAGIC || root.rest.size < cut || root.rest.at + root.rest.size > size) continue;
        LamppostsSave tail;
        memcpy(&tail, bytes + root.rest.at + root.rest.size - cut, sizeof tail);
        if (root.rest.at != done_at && (tail.size != sizeof tail || tail.count != 0)) continue;
        done_at = root.rest.at;
        root.rest.size -= cut;
        root.rest.hash = bytes_hash(bytes + root.rest.at, root.rest.size);
        root.header.version = 23;
        root.hash = bytes_hash(&root, offsetof(SaveRoot, hash));
        memcpy(bytes + SAVE_ROOT_AT(slot), &root, sizeof root);
    }
    uint32_t version = 23;
    memcpy(bytes + offsetof(SaveHeader, version), &version, sizeof version);
    FILE* f = fopen(path, "wb");
    if (f) {
        fwrite(bytes, 1, size, f);
        fclose(f);
    }
    free(bytes);
}

/* A save as version 22 wrote it: without the (empty) plans at the end of the rest. */
static void as_version_22(const char* path) {
    as_version_23(path); /* without the Lamp-posts at the end of the rest first */
    size_t size = 0;
    uint8_t* bytes = read_file(path, &size);
    if (!bytes || size < SAVE_PIECES_AT) return;
    uint32_t done_at = 0, cut = sizeof(PlansSave) + 8; /* no notebook, no plan in the world */
    for (int slot = 0; slot < 2; slot++) {
        SaveRoot root;
        memcpy(&root, bytes + SAVE_ROOT_AT(slot), sizeof root);
        if (root.magic != SAVE_ROOT_MAGIC || root.rest.size < cut || root.rest.at + root.rest.size > size) continue;
        uint32_t tail[2];
        memcpy(tail, bytes + root.rest.at + root.rest.size - cut, sizeof tail);
        if (root.rest.at != done_at && (tail[0] != sizeof(PlansSave) || tail[1] != 8)) continue;
        done_at = root.rest.at;
        root.rest.size -= cut;
        root.rest.hash = bytes_hash(bytes + root.rest.at, root.rest.size);
        root.header.version = 22;
        root.hash = bytes_hash(&root, offsetof(SaveRoot, hash));
        memcpy(bytes + SAVE_ROOT_AT(slot), &root, sizeof root);
    }
    uint32_t version = 22;
    memcpy(bytes + offsetof(SaveHeader, version), &version, sizeof version);
    FILE* f = fopen(path, "wb");
    if (f) {
        fwrite(bytes, 1, size, f);
        fclose(f);
    }
    free(bytes);
}

/* A save as version 21 wrote it: without the beacons' levels at the end of the rest. */
static void as_version_21(const char* path) {
    as_version_22(path); /* without the plans at the end of the rest first */
    size_t size = 0;
    uint8_t* bytes = read_file(path, &size);
    if (!bytes || size < SAVE_PIECES_AT) return;
    uint32_t done_at = 0, cut = sizeof(BeaconSave);
    for (int slot = 0; slot < 2; slot++) {
        SaveRoot root;
        memcpy(&root, bytes + SAVE_ROOT_AT(slot), sizeof root);
        if (root.magic != SAVE_ROOT_MAGIC || root.rest.size < cut || root.rest.at + root.rest.size > size) continue;
        uint32_t tail_size;
        memcpy(&tail_size, bytes + root.rest.at + root.rest.size - cut, sizeof tail_size);
        if (root.rest.at != done_at && tail_size != sizeof(BeaconSave)) continue;
        done_at = root.rest.at;
        root.rest.size -= cut;
        root.rest.hash = bytes_hash(bytes + root.rest.at, root.rest.size);
        root.header.version = 21;
        root.hash = bytes_hash(&root, offsetof(SaveRoot, hash));
        memcpy(bytes + SAVE_ROOT_AT(slot), &root, sizeof root);
    }
    uint32_t version = 21;
    memcpy(bytes + offsetof(SaveHeader, version), &version, sizeof version);
    FILE* f = fopen(path, "wb");
    if (f) {
        fwrite(bytes, 1, size, f);
        fclose(f);
    }
    free(bytes);
}

static void as_version_20(const char* path) {
    as_version_21(path); /* without the beacons' levels at the end of the rest first */
    size_t size = 0;
    uint8_t* bytes = read_file(path, &size);
    if (!bytes || size < SAVE_PIECES_AT) return;
    uint32_t done_at = 0, cut = sizeof(HavenSave);
    for (int slot = 0; slot < 2; slot++) {
        SaveRoot root;
        memcpy(&root, bytes + SAVE_ROOT_AT(slot), sizeof root);
        if (root.magic != SAVE_ROOT_MAGIC || root.rest.size < cut || root.rest.at + root.rest.size > size) continue;
        uint32_t tail_size;
        memcpy(&tail_size, bytes + root.rest.at + root.rest.size - cut, sizeof tail_size);
        if (root.rest.at != done_at && tail_size != sizeof(HavenSave)) continue;
        done_at = root.rest.at;
        root.rest.size -= cut;
        root.rest.hash = bytes_hash(bytes + root.rest.at, root.rest.size);
        root.header.version = 20;
        root.hash = bytes_hash(&root, offsetof(SaveRoot, hash));
        memcpy(bytes + SAVE_ROOT_AT(slot), &root, sizeof root);
    }
    uint32_t version = 20;
    memcpy(bytes + offsetof(SaveHeader, version), &version, sizeof version);
    FILE* f = fopen(path, "wb");
    if (f) {
        fwrite(bytes, 1, size, f);
        fclose(f);
    }
    free(bytes);
}

static void as_version_19(const char* path) {
    as_version_20(path); /* without the Light at the end of the rest first */
    size_t size = 0;
    uint8_t* bytes = read_file(path, &size);
    if (!bytes || size < SAVE_PIECES_AT) return;
    uint32_t done_at = 0, cut = 2 * sizeof(uint32_t);
    for (int slot = 0; slot < 2; slot++) {
        SaveRoot root;
        memcpy(&root, bytes + SAVE_ROOT_AT(slot), sizeof root);
        if (root.magic != SAVE_ROOT_MAGIC || root.rest.size < cut || root.rest.at + root.rest.size > size) continue;
        uint32_t tail[2];
        memcpy(tail, bytes + root.rest.at + root.rest.size - cut, cut);
        if (root.rest.at != done_at && (tail[0] != sizeof(Portal) || tail[1] != 0)) continue;
        done_at = root.rest.at;
        root.rest.size -= cut;
        root.rest.hash = bytes_hash(bytes + root.rest.at, root.rest.size);
        root.header.version = 19;
        root.hash = bytes_hash(&root, offsetof(SaveRoot, hash));
        memcpy(bytes + SAVE_ROOT_AT(slot), &root, sizeof root);
    }
    uint32_t version = 19;
    memcpy(bytes + offsetof(SaveHeader, version), &version, sizeof version);
    FILE* f = fopen(path, "wb");
    if (f) {
        fwrite(bytes, 1, size, f);
        fclose(f);
    }
    free(bytes);
}

/* Builds a portal at x, y, z of the world for player s, facing +z, as the
 * place action does. Returns its place in the list, or -1. */
static int build_portal(Seat* s, int x, int y, int z) {
    Seat* acting = me;
    me = s;
    int was = act_in(0);
    set_block(x, y, z, PORTAL);
    int made = portal_placed(x, y, z, 4);
    if (made) set_facing(x, y, z, 4);
    else set_block(x, y, z, AIR);
    act_in(was);
    me = acting;
    return made ? portal_at(x, y, z) : -1;
}

/* Has player s use the portal block at x, y, z of where they are, from
 * 1.6 blocks off, as the place action does. */
static void use_portal(Game* gm, Seat* s, int x, int y, int z, int face) {
    float off = 1.6f, dx = face == 0 ? off : face == 1 ? -off : 0, dz = face == 4 ? off : face == 5 ? -off : 0;
    s->body = (Player){x + 0.5f + dx, (float)y, z + 0.5f + dz, 0, 0, 0, 1};
    s->base_yaw = s->rate_yaw = s->base_pitch = s->rate_pitch = 0;
    s->io->look_yaw = face == 0 ? -1.5707963f : face == 1 ? 1.5707963f : face == 5 ? 3.14159265f : 0;
    s->io->look_pitch = -0.61f + 0.25f;
    s->io->move_x = s->io->move_y = 0;
    for (int k = 0; k < 2; k++) game_step_all(gm, 1 / 60.0f);
    s->io->places++;
    game_step_all(gm, 1 / 60.0f);
}

/* Players' portals: built in the world, theirs alone, each a door in their
 * Antessala; through one into it and out by a door; a destination by name
 * goes straight there; who may go through; and the save keeps them. */
/* The pocket key takes its holder's group along, as visitors: they go in by
 * its door, out by it where each of them was, and back there when the door
 * is gone; a visitor builds nothing there and opens no chest. */
static void test_key_visits(void) {
    current = "visits by the pocket key";
    static Game gm;
    static SharedIo io[3];
    const float dt = 1 / 60.0f;
    lab_world(&gm, &io[0]);
    night_limit = 0;
    shared_world = 1;
    reset_known_players();
    game_share(&gm);
    static const char* names[3] = {"Ana", "Bia", "Caco"};
    Seat* p[3];
    for (int i = 0; i < 3; i++) p[i] = game_join(&gm, 700 + (uint64_t)i, names[i], &io[i]);
    EXPECT(p[0] && p[1] && p[2]);
    if (!p[2]) return;
    EXPECT(group_invite(p[0], (int)(p[1] - seats)) && group_accept(p[1]));
    EXPECT(group_invite(p[0], (int)(p[2] - seats)) && group_accept(p[2]) && group_players(p[0]) == 3);
    float sx = gm.spawn_x, sz = gm.spawn_z, y = gm.spawn_y;
    p[0]->body = (Player){sx, y, sz, 0, 0, 0, 1};
    p[1]->body = (Player){sx + 2, y, sz, 0, 0, 0, 1};
    p[2]->body = (Player){sx + 60, y, sz + 60, 0, 0, 0, 1}; /* Caco far off */
    for (int i = 0; i < 3; i++) p[i]->grab_grace = 0;
    p[0]->inventory[POCKET_KEY] = 1;
    io[0].selected = palette_index(POCKET_KEY);
    act_for(p[0]);
    /* Someone of the group far: it does not open, and the screen says so. */
    int waits = p[0]->portal_waits;
    key_start();
    for (int k = 0; k < 400 && p[0]->key_time > 0; k++) step_pocket_key(&io[0], dt, 0);
    EXPECT(p[0]->dim == 0 && p[0]->portal_waits == waits + 1 && p[0]->key_time == 0);
    /* He comes near: all three go in by the key's door, Bia and Caco as visitors. */
    p[2]->body = (Player){sx, y, sz + 2, 0, 0, 0, 1};
    Player was[3] = {p[0]->body, p[1]->body, p[2]->body};
    key_start();
    for (int k = 0; k < 400 && p[0]->dim == 0; k++) step_pocket_key(&io[0], dt, 0);
    int d = p[0]->dim;
    EXPECT(dims[d].kind == DIM_ANTE && antes_in[d].owner == p[0]->id && p[0]->key_door && !p[0]->key_guest);
    EXPECT(p[1]->dim == d && p[2]->dim == d && p[1]->key_guest && p[2]->key_guest);
    EXPECT(p[1]->body.x != p[0]->body.x || p[1]->body.z != p[0]->body.z); /* each a step aside */
    for (int i = 0; i < 3; i++) EXPECT(fabsf(p[i]->home_x - was[i].x) < 0.5f && fabsf(p[i]->home_z - was[i].z) < 0.5f);
    /* A visitor builds nothing in it, and opens no chest of it. */
    act_for(p[0]);
    EXPECT(block_may_change(ANTE_X0 + 1, ANTE_FEET, ANTE_X0 + 1));
    act_for(p[1]);
    EXPECT(!block_may_change(ANTE_X0 + 1, ANTE_FEET, ANTE_X0 + 1) && !ante_chests_let());
    act_for(p[0]);
    EXPECT(ante_chests_let());
    /* Bia goes back out by the key's door: where she was; the door stays for the others. */
    int kx, ky, kz, kf;
    float kix, kiz;
    ante_door_spot(ANTE_KEY_DOOR, &kx, &ky, &kz, &kf, &kix, &kiz);
    act_for(p[1]);
    EXPECT(portal_use(kx, ky, kz));
    EXPECT(p[1]->dim == 0 && !p[1]->key_guest && fabsf(p[1]->body.x - was[1].x) < 0.5f && fabsf(p[1]->body.z - was[1].z) < 0.5f);
    EXPECT(p[0]->key_door && p[2]->dim == d);
    /* Ana goes out by it: the door is gone, and Caco is back where he was. */
    act_for(p[0]);
    EXPECT(portal_use(kx, ky, kz) && p[0]->dim == 0 && !p[0]->key_door);
    key_guest_step(p[2]);
    EXPECT(p[2]->dim == 0 && !p[2]->key_guest && fabsf(p[2]->body.x - was[2].x) < 0.5f && fabsf(p[2]->body.z - was[2].z) < 0.5f);
    /* Through a whole step too: the holder stops playing, the visitors are back. */
    p[0]->body = was[0];
    p[1]->body = was[1];
    p[2]->body = was[2];
    act_for(p[0]);
    key_start();
    for (int k = 0; k < 400 && p[0]->dim == 0; k++) step_pocket_key(&io[0], dt, 0);
    EXPECT(p[1]->key_guest && dims[p[1]->dim].kind == DIM_ANTE);
    game_leave(&gm, p[0]);
    game_step_all(&gm, dt);
    EXPECT(p[1]->dim == 0 && p[2]->dim == 0 && !p[1]->key_guest && !p[2]->key_guest);
    /* A visitor no host could send is mended. */
    Seat odd = *p[1];
    odd.key_guest = 5;
    mend_seat(&odd);
    EXPECT(odd.key_guest == 1);
    shared_world = 0;
    reset_known_players();
}

/* The pocket key (key.c): made at a laboratory's machine by who read its
 * note; held still for a few seconds it opens a door into its holder's
 * Antessala from where they stand in the world, never in the dense mist,
 * a laboratory, the other side or an Antessala; a move or a blow stops it.
 * Out by its door is back where it was opened, and the door is gone; out
 * by another, the door is gone too. Fainting never loses it. */
static void test_pocket_key(void) {
    current = "the pocket key";
    static Game gm;
    static SharedIo io;
    const float dt = 1 / 60.0f;
    const UiRecipe* u = machine_recipe(POCKET_KEY);
    EXPECT(u && u->note == NOTE_LAB && u->count == 1);
    if (u) EXPECT(palette[u->input[0]] == PORTAL_PARTS && u->amount[0] == 3 && palette[u->input[1]] == LAMP && u->amount[1] == 1);
    lab_world(&gm, &io);
    me = &seats[0];
    me->io = &io;
    gm.survival = 1;
    night_limit = 0;
    act_in(0);
    /* A spot out of the mist, near the start. */
    float sx = gm.spawn_x, sz = gm.spawn_z;
    EXPECT(mist_at(sx, sz) < 0.5f);
    me->body = (Player){sx, gm.spawn_y, sz, 0, 0, 0, 1};
    me->inventory[POCKET_KEY] = 1;
    io.selected = palette_index(POCKET_KEY);
    EXPECT(io.selected >= 0 && key_in_hand(&io));

    /* Place with it in hand starts it; held still, it opens into the Antessala. */
    io.places++;
    game_step(&gm, &io, dt);
    EXPECT(me->key_time > 0 && me->dim == 0);
    int steps_taken = 0;
    while (me->dim == 0 && steps_taken++ < 400) game_step(&gm, &io, dt);
    EXPECT(steps_taken >= (int)(KEY_SECONDS / dt) - 3 && steps_taken < 400);
    EXPECT(dims[me->dim].kind == DIM_ANTE && antes_in[me->dim].owner == me->id && me->key_door && me->key_time == 0);
    EXPECT(fabsf(me->home_x - sx) < KEY_STILL + 0.01f && fabsf(me->home_z - sz) < KEY_STILL + 0.01f);
    int d = me->dim, kx, ky, kz, kf;
    float kix, kiz;
    ante_door_spot(ANTE_KEY_DOOR, &kx, &ky, &kz, &kf, &kix, &kiz);
    game_for(&gm, me);
    EXPECT(block_at(kx, ky, kz) == PORTAL && block_at(kx, ky + 1, kz) == PORTAL && ante_door_at(kx, ky, kz) == ANTE_KEY_DOOR &&
           portal_colour_at(kx, ky, kz) == KEY_DOOR_COLOUR);
    /* Not in an Antessala: it is where the key leads. */
    int said = me->portal_events;
    key_start();
    EXPECT(me->key_time == 0 && me->portal_said == PORTAL_SAID_KEY_HERE && me->portal_events == said + 1);
    /* Out by its door: back where it was opened, and the door is gone. */
    EXPECT(portal_use(kx, ky, kz));
    EXPECT(me->dim == 0 && !me->key_door && fabsf(me->body.x - sx) < 1 && fabsf(me->body.z - sz) < 1);
    act_in(d);
    EXPECT(block_at(kx, ky, kz) == SHADE);
    game_for(&gm, me);

    /* Out by another door: the key's is gone too. */
    int px = (int)floorf(sx) + 3, pz = (int)floorf(sz) - 3, py = ground_top(px, pz) + 1;
    for (int y = py; y < py + 3; y++)
        for (int x = px - 1; x <= px + 1; x++)
            for (int z = pz - 1; z <= pz + 3; z++) world_put(x, y, z, AIR);
    int p = build_portal(me, px, py, pz);
    EXPECT(p >= 0);
    me->body = (Player){sx, gm.spawn_y, sz, 0, 0, 0, 1};
    key_start();
    for (int k = 0; k < 400 && me->dim == 0; k++) step_pocket_key(&io, dt, 0);
    EXPECT(dims[me->dim].kind == DIM_ANTE && me->key_door);
    if (p >= 0) {
        game_for(&gm, me);
        int dx, dy, dz, df;
        float dix, diz;
        ante_door_spot(portals[p].door, &dx, &dy, &dz, &df, &dix, &diz);
        d = me->dim;
        EXPECT(portal_use(dx, dy, dz) && me->dim == 0 && !me->key_door);
        act_in(d);
        EXPECT(block_at(kx, ky, kz) == SHADE && block_at(dx, dy, dz) == PORTAL);
        game_for(&gm, me);
    }

    /* A move or a blow stops it, and the screen says so. */
    me->body = (Player){sx, gm.spawn_y, sz, 0, 0, 0, 1};
    key_start();
    step_pocket_key(&io, dt, 0);
    me->body.x += 1;
    said = me->portal_events;
    step_pocket_key(&io, dt, 0);
    EXPECT(me->key_time == 0 && me->portal_said == PORTAL_SAID_KEY_BROKEN && me->portal_events == said + 1 && me->dim == 0);
    me->body.x -= 1;
    key_start();
    step_pocket_key(&io, dt, 0);
    me->health -= 1;
    step_pocket_key(&io, dt, 0);
    EXPECT(me->key_time == 0 && me->portal_said == PORTAL_SAID_KEY_BROKEN && me->dim == 0);
    me->health = MAX_HEALTH;
    /* Not in the dense mist, by an unlit beacon. */
    int b = 0;
    while (b < BEACONS && (beacon_y[b] < 0 || beacon_lit(b))) b++;
    EXPECT(b < BEACONS);
    if (b < BEACONS) {
        me->body.x = beacon_x[b] + 0.5f;
        me->body.z = beacon_z[b] + 2.5f;
        EXPECT(mist_at(me->body.x, me->body.z) >= 0.5f);
        key_start();
        EXPECT(me->key_time == 0 && me->portal_said == PORTAL_SAID_KEY_MIST);
    }
    /* Not in a laboratory, nor on the other side. */
    if (station_y >= 0 && lab_go_down(me)) {
        game_for(&gm, me);
        key_start();
        EXPECT(me->key_time == 0 && me->portal_said == PORTAL_SAID_KEY_HERE);
        lab_go_up(me);
        game_for(&gm, me);
    }
    EXPECT(enter_other_side(me, 1));
    game_for(&gm, me);
    key_start();
    EXPECT(me->key_time == 0 && me->portal_said == PORTAL_SAID_KEY_HERE);
    leave_other_side(me, 0, gm.spawn_x, gm.spawn_y, gm.spawn_z);
    game_for(&gm, me);

    /* Fainting leaves what was carried in a bag, but never the key. */
    me->inventory[STONE] = 4;
    leave_bag(me->body.x, me->body.y, me->body.z);
    EXPECT(me->inventory[POCKET_KEY] == 1 && me->bag[POCKET_KEY] == 0 && me->bag[STONE] == 4 && me->inventory[STONE] == 0);
    memset(me->bag, 0, sizeof me->bag);
    me->bag_here = 0;
    /* A client mends a key no host could send. */
    me->key_time = -5;
    me->key_door = 7;
    net_mend_state(&gm);
    EXPECT(me->key_time == 0 && me->key_door == 1);
    me->key_door = 0;
}

/* The Light (haven.c): a hall near the start of the world and one on the
 * other side, never broken, with no mist and no night creatures in it; its
 * rift over there brings one back to the one in the world, and one caught
 * over there wakes in it, their things in a bag where it happened. */
static void test_haven(void) {
    current = "the Light";
    static Game gm;
    static SharedIo io;
    const float dt = 1 / 60.0f;
    lab_world(&gm, &io);
    EXPECT(haven_y >= 0);
    if (haven_y < 0) return;
    int hx = haven_x, hy = haven_y, hz = haven_z;
    float sdx = hx + 0.5f - gm.spawn_x, sdz = hz + 0.5f - gm.spawn_z, sd = sdx * sdx + sdz * sdz;
    EXPECT(sd >= 8 * 8 && sd < 50 * 50); /* near the start, not on it */
    act_in(0);
    me = &seats[0];
    /* A station of the Altamar's: a concrete floor and walls with a metal
     * band, lit windows, the door with the name over it, lamps in the
     * ceilings, old cots in the room of beds, a low wall round it with a
     * gate, and the Altamar's note on the office's floor. */
    EXPECT(block_at(hx, hy, hz) == CONCRETE && block_at(hx + 7, hy + 1, hz + 2) == CONCRETE && block_at(hx + 7, hy + 4, hz + 2) == METAL);
    EXPECT(block_at(hx, hy + 1, hz + 4) == AIR && block_at(hx, hy + 2, hz + 4) == AIR && block_at(hx + 2, hy + 2, hz + 4) == LIT_WINDOW);
    EXPECT(block_at(hx - 2, hy + 4, hz + 4) == SIGN && block_at(hx + 1, hy + 4, hz + 4) == SIGN &&
           haven_sign_part(hx - 2, hy + 4, hz + 4) == 0 && haven_sign_part(hx + 1, hy + 4, hz + 4) == 3);
    EXPECT(block_at(hx - 1, hy + 5, hz - 2) == LAMP && block_at(hx + 1, hy + 5, hz - 2) == LAMP && block_at(hx - 1, hy + 5, hz + 2) == LAMP &&
           block_at(hx + 1, hy + 5, hz + 2) == LAMP && block_at(hx + 5, hy + 5, hz) == LAMP);
    /* Lit: the lamps, the lit windows, and the rift itself, which shines with no block of its own. */
    chunk_light(hx / CHUNK, hz / CHUNK);
    EXPECT(light_at(hx, hy + 2, hz) == LIGHT_MAX && light_at(hx + 2, hy + 2, hz + 4) == LIGHT_MAX && light_at(hx + 1, hy + 2, hz + 1) >= LIGHT_MAX - 2);
    /* A station kept before it was lit gets its light when the world opens. */
    world_put(hx + 2, hy + 2, hz + 4, GLASS);
    world_put(hx + 1, hy + 5, hz + 2, CONCRETE);
    haven_note();
    EXPECT(block_at(hx + 2, hy + 2, hz + 4) == LIT_WINDOW && block_at(hx + 1, hy + 5, hz + 2) == LAMP);
    EXPECT(block_at(hx - 6, hy + 1, hz - 3) == COT && FORM_SHAPE(form_at(hx - 6, hy + 1, hz - 3)) == SHAPE_HALF);
    EXPECT(block_at(hx + 10, hy + 1, hz) == CONCRETE && block_at(hx, hy + 1, hz + 7) == AIR); /* the low wall, and its gate */
    EXPECT(note_here[NOTE_LIGHT] && fabsf(note_x[NOTE_LIGHT] - hx - 5.5f) < 0.01f && note_y[NOTE_LIGHT] == hy + 1.0f);
    for (int dx = -HAVEN_WIDE; dx <= HAVEN_WIDE; dx++) /* no workbench nor chest ready: each builds what they want */
        for (int dz = -HAVEN_DEEP; dz <= HAVEN_DEEP; dz++)
            for (int dy = 1; dy < HAVEN_TALL; dy++) EXPECT(block_at(hx + dx, hy + dy, hz + dz) != WORKBENCH && block_at(hx + dx, hy + dy, hz + dz) != CHEST);
    /* An ordinary ruin: it breaks as any building, and
     * what it is built of goes to the bag as itself, as it was seen;
     * only its rift is never built in. */
    EXPECT(block_may_change(hx + 7, hy + 2, hz + 1) && block_may_change(hx, hy, hz) && block_may_change(hx - 1, hy + 5, hz - 2) &&
           block_may_change(hx - 6, hy + 1, hz - 3) && block_may_change(hx - 2, hy + 4, hz + 4) && block_may_change(hx, hy + 1, hz + 4));
    EXPECT(!block_may_change(hx, hy + 1, hz) && !block_may_change(hx, hy + 3, hz) && block_may_change(hx, hy + 4, hz));
    static const int altamar[5] = {CONCRETE, METAL, LIT_WINDOW, COT, SIGN};
    for (int k = 0; k < 5; k++) EXPECT(drop_for(altamar[k]) == altamar[k] && palette_index(altamar[k]) >= 0 && palette_index(altamar[k]) < BASE_PALETTE); /* the game's own, not a mod's */
    set_block(hx + 7, hy + 2, hz + 1, AIR);
    set_block(hx, hy + 1, hz, PLANKS);
    EXPECT(block_at(hx + 7, hy + 2, hz + 1) == AIR && block_at(hx, hy + 1, hz) == AIR);
    set_block(hx + 7, hy + 2, hz + 1, CONCRETE);
    set_block(hx + 5, hy + 1, hz - 2, WORKBENCH); /* one of their own, in the office */
    EXPECT(block_at(hx + 5, hy + 1, hz - 2) == WORKBENCH);
    set_block(hx + 5, hy + 1, hz - 2, AIR);
    /* Lit, so safe: no mist, and the night creatures keep out. */
    EXPECT(haven_clear(hx + 0.5f, hz + 0.5f) == 1 && mist_at(hx + 0.5f, hz + 0.5f) == 0 && calm_at(hx + 9.5f, hz + 0.5f));
    EXPECT(haven_clear(hx + 0.5f + HAVEN_CLEAR + HAVEN_FADE + 1, hz + 0.5f) == 0);

    /* The other side has its own, the way back: its rift brings one to the world's. */
    EXPECT(enter_other_side(me, 1));
    game_for(&gm, me);
    EXPECT(away);
    /* The same station, more broken and taken by the dark stone round it, its note there too. */
    int ox = (int)floorf(exit_x), og = (int)floorf(exit_y) - 1, oz = (int)floorf(exit_z);
    EXPECT(block_at(ox, og, oz) == CONCRETE && block_at(ox - 1, og + 5, oz - 2) == CONCRETE && block_at(ox, og + 4, oz + 4) == AIR && /* lamps out, a piece of its sign gone */
           block_at(ox - 2, og + 4, oz + 4) == SIGN && block_may_change(ox, og, oz) && !block_may_change(ox, og + 2, oz) && note_here[NOTE_LIGHT]);
    chunk_light(ox / CHUNK, oz / CHUNK); /* its rift lights the hall */
    EXPECT(light_at(ox, og + 2, oz) == LIGHT_MAX && light_at(ox + 1, og + 2, oz + 1) >= LIGHT_MAX - 2);
    int dark = 0, missing = 0;
    for (int dx = -HAVEN_YARD_X; dx <= HAVEN_YARD_X; dx++)
        for (int dz = -HAVEN_YARD_Z; dz <= HAVEN_YARD_Z; dz++)
            for (int dy = 1; dy <= HAVEN_TALL; dy++) {
                dark += block_at(ox + dx, og + dy, oz + dz) == SHADE;
                missing += abs(dx) <= HAVEN_WIDE && abs(dz) <= HAVEN_DEEP && haven_part(dx, dy, dz, 0) >= 0 && block_at(ox + dx, og + dy, oz + dz) == AIR;
            }
    EXPECT(dark > 40 && missing > 10);
    EXPECT(mist_at(exit_x, exit_z) == 0 && calm_at(exit_x, exit_z) && mist_at(WX / 2 + 0.5f, WZ / 2 + 0.5f) == 1);
    me->body.x = exit_x; me->body.y = exit_y; me->body.z = exit_z;
    me->grab_by = -1;
    me->grab_grace = 0;
    step_grab(&gm, &io, dt, 0);
    EXPECT(me->dim == 0 && fabsf(me->body.x - hx - 0.5f) < 3 && fabsf(me->body.z - hz - 0.5f) < 3 && me->body.y == hy + 1.0f &&
           !collides(me->body.x, me->body.y, me->body.z));
    /* Ours goes the other way too: into it, out of the
     * rift over there, two steps from it (not back into it). */
    me->body.x = hx + 0.5f; me->body.y = hy + 1.0f; me->body.z = hz + 0.5f;
    me->grab_grace = 0;
    game_for(&gm, me);
    step_grab(&gm, &io, dt, 0);
    EXPECT(dims[me->dim].kind == DIM_OTHER);
    game_for(&gm, me);
    EXPECT(away && fabsf(me->body.x - exit_x) < 3 && fabsf(me->body.z - exit_z) < 3 && !haven_at_rift() && !collides(me->body.x, me->body.y, me->body.z));
    leave_other_side(me, 0, gm.spawn_x, gm.spawn_y, gm.spawn_z);
    game_for(&gm, me);

    /* Caught over there: a death. Back in the Light without what was carried,
     * which lies in a bag over there, where it happened. */
    me->inventory[PLANKS] = 5;
    EXPECT(enter_other_side(me, 2));
    game_for(&gm, me);
    me->body.x += 6; /* a few steps from where one wakes */
    me->body.y = top_at((int)floorf(me->body.x), (int)floorf(me->body.z)) + 1.0f;
    night[0] = (Creature){.x = me->body.x, .y = me->body.y, .z = me->body.z + 1, .alive = 1, .kind = KIND_NIGHT};
    me->grab_by = 0;
    me->grab_time = GRAB_SECONDS;
    int deaths = io.deaths;
    step_grab(&gm, &io, dt, 0);
    EXPECT(me->dim == 0 && io.deaths == deaths + 1 && fabsf(me->body.x - hx - 0.5f) < 3 && fabsf(me->body.z - hz - 0.5f) < 3);
    EXPECT(me->inventory[PLANKS] == 0 && me->bag_here && me->bag_away && me->bag[PLANKS] == 5);
    EXPECT(!bag_in_place(me) && !take_bag(me->bag_x, me->bag_y, me->bag_z)); /* not in the world */
    float bag_x = me->bag_x, bag_z = me->bag_z;

    /* The save keeps where the Light stands and where the bag waits. */
    char path[1024];
    snprintf(path, sizeof path, "%s", tmp_path("haven.hpbw"));
    EXPECT(save_world(path) && file_version(path) == SAVE_VERSION);
    game_init(&gm);
    haven_y = -1;
    int loaded = game_open_world(&gm, path, 0);
    game_place_player(&gm, loaded);
    EXPECT(loaded && haven_x == hx && haven_y == hy && haven_z == hz);
    EXPECT(me->bag_here && me->bag_away && me->bag[PLANKS] == 5 && me->bag_x == bag_x && me->bag_z == bag_z);

    /* Over there again (a new place): the bag lies on its ground, shown with
     * its arrow, and walking up to it takes it back. */
    EXPECT(enter_other_side(me, 3));
    game_for(&gm, me);
    game_step(&gm, &io, dt);
    EXPECT(away && bag_in_place(me) && io.bag_shown && me->bag_y == top_at((int)floorf(bag_x), (int)floorf(bag_z)) + 1.0f);
    EXPECT(io.lab_flags & LAB_BAG_AWAY); /* the screens know where it waits */
    game_for(&gm, me);
    EXPECT(take_bag(me->bag_x, me->bag_y, me->bag_z) && me->inventory[PLANKS] == 5 && !me->bag_here && !me->bag_away);
    leave_other_side(me, 0, gm.spawn_x, gm.spawn_y, gm.spawn_z);
    game_for(&gm, me);
    dims_tidy();

    /* A world of version 20 had none: it gets one near its start on opening. */
    save_as_old = 27; /* the columns as 27 kept them, and no height: the older versions are cut from there */
    EXPECT(save_world(path));
    save_as_old = 0;
    as_version_20(path);
    EXPECT(file_version(path) == 20);
    game_init(&gm);
    haven_y = -1;
    loaded = game_open_world(&gm, path, 0);
    EXPECT(loaded && haven_y < 0);
    game_place_player(&gm, loaded);
    EXPECT(haven_y >= 0 && block_at(haven_x, haven_y, haven_z) == CONCRETE);

    /* A client mends a Light no world could have (higher than any world). */
    haven_y = WY_MOST + 7;
    haven_x = -3;
    net_mend_state(&gm);
    EXPECT(haven_y == -1 && haven_x == 0);
}

/* Beacons that grow (wards.c, beacons.c Levels): people living there and an
 * offering raise a lit beacon's reach from 40 blocks to 128, its edge moving
 * over a minute; the level is saved (version 22) and mended at a client. */
static void test_beacon_levels(void) {
    current = "beacon levels";
    flat_world(0);
    world_chunks = 8;
    world_seed = 5;
    static Game g;
    game_init(&g);
    game_open_world(&g, NULL, 0);
    game_place_player(&g, 0);
    game_for(&g, me);
    creative = 0;
    EXPECT(beacons_present() == BEACONS && beacon_level[2] == 1 && beacon_radius(2) == 0);
    day_count = 2;
    day_time = 0.5f;
    set_block(beacon_x[2], beacon_y[2], beacon_z[2], BEACON_ON);
    note_beacon_lit(beacon_x[2], beacon_z[2]);
    float bx = beacon_x[2] + 0.5f, bz = beacon_z[2] + 0.5f;
    /* The first level is the old sanctuary: 40 blocks. */
    EXPECT(beacon_radius(2) == 40.0f && calm_at(bx + 39, bz) && !calm_at(bx + 41, bz));
    EXPECT(sanctuary_at(bx + 25, bz) == 1.0f && sanctuary_at(bx + 41, bz) == 0.0f);

    /* Nobody lives there yet: it asks for three people. */
    int events = me->portal_events;
    EXPECT(!beacon_offer(2, 0) && me->portal_events == events + 1);
    EXPECT(me->portal_said == PORTAL_SAID_BEACON_PEOPLE && me->portal_said_index == 0 * 8 + 3);
    day_count = 9; /* in time, the whole group */
    int people = beacon_residents(2);
    EXPECT(people >= 3 && people <= 5);
    /* People, but no glass: it asks for 16. */
    me->inventory[GLASS] = 10;
    EXPECT(!beacon_offer(2, 0) && me->portal_said == PORTAL_SAID_BEACON_OFFER);
    EXPECT(me->portal_said_index == 16 * 64 + palette_index(GLASS) && me->inventory[GLASS] == 10);
    me->inventory[GLASS] = 20;
    play_seconds = 100;
    EXPECT(beacon_offer(2, 0) && beacon_level[2] == 2 && me->inventory[GLASS] == 4);
    EXPECT(me->portal_said == PORTAL_SAID_BEACON_GREW && me->portal_said_index == 64);
    /* The edge moves out over a minute. */
    EXPECT(beacon_radius(2) == 40.0f && !calm_at(bx + 50, bz));
    play_seconds = 130;
    EXPECT(beacon_radius(2) == 52.0f && calm_at(bx + 50, bz));
    play_seconds = 170;
    EXPECT(beacon_radius(2) == 64.0f && calm_at(bx + 63, bz) && !calm_at(bx + 65, bz));
    EXPECT(sanctuary_at(bx + 50, bz) == 1.0f);
    /* The next asks for five living there, then shade. */
    me->inventory[SHADE] = 8;
    int grew = beacon_offer(2, 0);
    EXPECT(people >= 5 ? grew && beacon_level[2] == 3 : !grew && me->portal_said == PORTAL_SAID_BEACON_PEOPLE &&
                                                              me->portal_said_index == people * 8 + 5);
    /* In creative it grows at once, up to 128, and no further. */
    creative = 1;
    while (beacon_level[2] < BEACON_LEVELS) EXPECT(beacon_offer(2, 0));
    play_seconds = 1000;
    EXPECT(beacon_radius(2) == 128.0f && calm_at(bx + 120, bz));
    EXPECT(!beacon_offer(2, 0) && me->portal_said == PORTAL_SAID_BEACON_TOP);
    creative = 0;
    /* A beacon gone out keeps its level for when it is lit again. */
    set_block(beacon_x[2], beacon_y[2], beacon_z[2], BEACON_OFF);
    EXPECT(beacon_radius(2) == 0 && !calm_at(bx + 5, bz) && beacon_level[2] == BEACON_LEVELS);
    EXPECT(!beacon_offer(2, 0));
    set_block(beacon_x[2], beacon_y[2], beacon_z[2], BEACON_ON);
    EXPECT(beacon_radius(2) == 128.0f);

    /* The save keeps it (version 22); a world of version 21 has every beacon at the first level. */
    char path[1024];
    snprintf(path, sizeof path, "%s", tmp_path("levels.hpbw"));
    float grew_at = beacon_grew_at[2];
    EXPECT(save_world(path) && file_version(path) == SAVE_VERSION);
    game_init(&g);
    beacon_level[2] = 1;
    EXPECT(game_open_world(&g, path, 0));
    EXPECT(beacon_level[2] == BEACON_LEVELS && beacon_grew_at[2] == grew_at && beacon_level[0] == 1);
    save_as_old = 27; /* the columns as 27 kept them, and no height: the older versions are cut from there */
    EXPECT(save_world(path));
    save_as_old = 0;
    as_version_21(path);
    EXPECT(file_version(path) == 21);
    game_init(&g);
    EXPECT(game_open_world(&g, path, 0));
    EXPECT(beacon_level[2] == 1 && beacon_grew_at[2] == -1);

    /* A client mends a level no host could send, and lets a beacon's notice through. */
    beacon_level[1] = 9;
    beacon_grew_at[3] = 3e9f;
    net_mend_state(&g);
    EXPECT(beacon_level[1] == 1 && beacon_grew_at[3] == -1);
    static SharedIo out;
    out.portal_opens = (int32_t)(1u << 20 | (uint32_t)PORTAL_SAID_BEACON_OFFER << 16 | (16 * 64 + 7 + 1));
    net_mend_output(&out);
    EXPECT((out.portal_opens & 0xFFFF) == 16 * 64 + 7 + 1);
    out.portal_opens = (int32_t)(1u << 20 | (uint32_t)PORTAL_SAID_NO_TARGET << 16 | 900);
    net_mend_output(&out);
    EXPECT((out.portal_opens & 0xFFFF) == 0);
}

/* The cubes of cell x, y, z of plan p, as cell_cubes says a world's (CUBES_BYTES). */
static void plan_cell_cubes(const Plan* p, int x, int y, int z, uint8_t* out) {
    const PlanRun* r = plan_at(p, x, y, z);
    if (r->block == AIR) memset(out, 0, CUBES_BYTES);
    else if (r->carving != PLAN_NO_CARVING) memcpy(out, p->bits + p->carving_at[r->carving], CUBES_BYTES);
    else memcpy(out, form_cubes(r->form), CUBES_BYTES);
}

/* Builds plan p in the world with its corner at x0, y0, z0, every block of it. */
static void build_plan(const Plan* p, int x0, int y0, int z0) {
    for (int y = 0; y < p->sy; y++)
        for (int z = 0; z < p->sz; z++)
            for (int x = 0; x < p->sx; x++) {
                const PlanRun* r = plan_at(p, x, y, z);
                if (r->block == AIR) continue;
                world_put(x0 + x, y0 + y, z0 + z, r->block);
                if (r->carving != PLAN_NO_CARVING)
                    carving_put(x0 + x, y0 + y, z0 + z, p->carving_res[r->carving], p->bits + p->carving_at[r->carving]);
                else form_put(x0 + x, y0 + y, z0 + z, r->form);
            }
}

/* Plans (plans.c): a box of the world as data, turned and mirrored with its
 * forms and carvings, in a player's notebook and put in the world, saved in
 * version 23; bytes that do not hold together are refused. */
static void test_plans(void) {
    current = "plans";
    flat_world(0);
    world_chunks = 8;
    world_seed = 5;
    static Game g;
    game_init(&g);
    game_open_world(&g, NULL, 0);
    game_place_player(&g, 0);
    game_for(&g, me);
    /* A little building up in the air: planks, a ramp to +x, a kiln facing
     * -z, an inner corner upside down, glass and a carved block. */
    int x0 = 20, y0 = 30, z0 = 20;
    for (int x = 0; x < 4; x++)
        for (int z = 0; z < 3; z++) world_put(x0 + x, y0, z0 + z, PLANKS);
    world_put(x0 + 1, y0 + 1, z0, PLANKS);
    form_put(x0 + 1, y0 + 1, z0, MAKE_FORM(SHAPE_RAMP, DIR_PX, 0));
    world_put(x0 + 3, y0 + 1, z0 + 2, KILN);
    form_put(x0 + 3, y0 + 1, z0 + 2, MAKE_FORM(SHAPE_CUBE, DIR_NZ, 0));
    world_put(x0, y0 + 1, z0 + 2, STONE);
    form_put(x0, y0 + 1, z0 + 2, MAKE_FORM(SHAPE_INNER, DIR_NX, 1));
    world_put(x0 + 2, y0 + 1, z0 + 1, GLASS);
    uint8_t carved[CUBES_BYTES];
    for (int i = 0; i < CARVE_RES; i++)
        for (int j = 0; j < CARVE_RES; j++) carved[i * CARVE_RES + j] = (uint8_t)(i < 2 ? 0x0F : j < 4 ? 0xFF : 0x03);
    world_put(x0 + 1, y0 + 1, z0 + 2, STONE);
    EXPECT(carving_put(x0 + 1, y0 + 1, z0 + 2, CARVE_RES, carved));

    /* Copied: the box's blocks, forms and carving; the rest air. */
    static Plan p, q, r;
    EXPECT(plan_from_world(&p, x0, y0, z0, 4, 3, 3, "Casa"));
    EXPECT(p.sx == 4 && p.sy == 3 && p.sz == 3 && plan_whole(&p) && !strcmp(p.name, "Casa"));
    EXPECT(p.carving_count == 1 && plan_at(&p, 1, 1, 2)->carving == 0 && plan_at(&p, 1, 1, 2)->block == STONE);
    EXPECT(plan_at(&p, 1, 1, 0)->form == MAKE_FORM(SHAPE_RAMP, DIR_PX, 0) && plan_at(&p, 3, 1, 2)->block == KILN);
    EXPECT(plan_at(&p, 2, 0, 1)->block == PLANKS && plan_at(&p, 2, 2, 1)->block == AIR && plan_at(&p, 2, 1, 1)->block == GLASS);
    EXPECT(p.run_count < 20); /* the floor and the empty top are a run or two each */
    EXPECT(!plan_from_world(&q, WX - 2, y0, z0, 4, 3, 3, "") && !q.run_count); /* not all in the world */
    EXPECT(!plan_begin(&q, PLAN_SIDE_MOST + 1, 1, 1, "") && !plan_begin(&q, 1, WY + 1, 1, ""));
    /* No beacon, portal or water goes in a plan. */
    world_put(x0 + 3, y0 + 2, z0, PORTAL);
    EXPECT(plan_from_world(&q, x0, y0, z0, 4, 3, 3, "") && plan_at(&q, 3, 2, 0)->block == AIR);
    world_put(x0 + 3, y0 + 2, z0, AIR);

    /* As data and back, the same; bytes that cannot be a plan are refused. */
    size_t size = plan_encode(&p, NULL);
    static uint8_t data[4096], bad[4096];
    EXPECT(size < sizeof data && plan_encode(&p, data) == size);
    EXPECT(plan_decode(data, size, &q) && plan_encode(&q, NULL) == size);
    plan_encode(&q, bad);
    EXPECT(!memcmp(bad, data, size));
    EXPECT(!plan_decode(data, size - 1, &q) && !q.run_count); /* short */
    memcpy(bad, data, size);
    bad[size] = 0;
    EXPECT(!plan_decode(bad, size + 1, &q)); /* a byte over */
    memcpy(bad, data, size);
    bad[0] ^= 1;
    EXPECT(!plan_decode(bad, size, &q)); /* not a plan */
    memcpy(bad, data, size);
    bad[sizeof(PlanHead) + 5] = 0xC0; /* a form no game knows */
    EXPECT(!plan_decode(bad, size, &q));
    memcpy(bad, data, size);
    uint32_t longer = p.runs[0].length + 1;
    memcpy(bad + sizeof(PlanHead), &longer, 4); /* runs that overfill the box */
    EXPECT(!plan_decode(bad, size, &q));
    memcpy(bad, data, size);
    for (int i = 0; i < p.run_count; i++)
        if (p.runs[i].carving != PLAN_NO_CARVING) bad[sizeof(PlanHead) + (size_t)i * 8 + 6] = 3; /* a carving it does not have */
    EXPECT(!plan_decode(bad, size, &q));
    memcpy(bad, data, size);
    PlanHead h;
    memcpy(&h, bad, sizeof h);
    h.sx = 0;
    memcpy(bad, &h, sizeof h);
    EXPECT(!plan_decode(bad, size, &q));

    /* Turned a quarter round, each cell goes where it should, a front
     * facing on; four turns, or two mirrors, give the plan back. */
    EXPECT(plan_turned(&p, &q, PLAN_TURN) && q.sx == 3 && q.sz == 4 && q.sy == 3);
    /* (x, z) goes to (sz - 1 - z, x): the ramp at (1, 0) to (2, 1), facing +z; the kiln at (3, 2) to (0, 3), facing +x. */
    EXPECT(plan_at(&q, 2, 1, 1)->form == MAKE_FORM(SHAPE_RAMP, DIR_PZ, 0));
    EXPECT(plan_at(&q, 0, 1, 3)->block == KILN && FORM_DIR(plan_at(&q, 0, 1, 3)->form) == DIR_PX);
    EXPECT(plan_turned(&q, &r, PLAN_TURN) && plan_turned(&r, &q, PLAN_TURN) && plan_turned(&q, &r, PLAN_TURN));
    plan_encode(&r, bad);
    EXPECT(plan_encode(&r, NULL) == size && !memcmp(bad, data, size));
    for (int turn = PLAN_MIRROR_X; turn <= PLAN_MIRROR_Z; turn++) {
        EXPECT(plan_turned(&p, &q, turn) && plan_turned(&q, &r, turn));
        plan_encode(&r, bad);
        EXPECT(plan_encode(&r, NULL) == size && !memcmp(bad, data, size));
    }
    /* Mirrored across x, the ramp at (1, 0) goes to (2, 0) facing -x. */
    EXPECT(plan_turned(&p, &q, PLAN_MIRROR_X) && plan_at(&q, 2, 1, 0)->form == MAKE_FORM(SHAPE_RAMP, DIR_NX, 0));
    /* Every cell of the turned plan is the cubes of the cell it came from, turned. */
    for (int turn = 0; turn < PLAN_TURNS; turn++) {
        EXPECT(plan_turned(&p, &q, turn));
        int wrong = 0;
        for (int y = 0; y < q.sy; y++)
            for (int z = 0; z < q.sz; z++)
                for (int x = 0; x < q.sx; x++) {
                    int fx = turn == PLAN_TURN ? z : turn == PLAN_MIRROR_X ? p.sx - 1 - x : x;
                    int fz = turn == PLAN_TURN ? p.sz - 1 - x : turn == PLAN_MIRROR_X ? z : p.sz - 1 - z;
                    uint8_t from[CUBES_BYTES], want[CUBES_BYTES], got[CUBES_BYTES];
                    plan_cell_cubes(&p, fx, y, fz, from);
                    plan_bits_turned(turn, CARVE_RES, from, want);
                    plan_cell_cubes(&q, x, y, z, got);
                    wrong += memcmp(want, got, CUBES_BYTES) != 0 || plan_at(&q, x, y, z)->block != plan_at(&p, fx, y, fz)->block;
                }
        EXPECT(wrong == 0 && q.carving_count == 1);
    }
    /* Every form there is turns into a form, never a carving. */
    EXPECT(plan_begin(&r, 64, 1, 4, "formas"));
    for (int f = 0; f < 256; f++)
        if (form_known(f)) EXPECT(plan_push(&r, PLANKS, f, PLAN_NO_CARVING, 1));
    int filled = r.run_count ? (int)(r.runs[r.run_count - 1].start + r.runs[r.run_count - 1].length) : 0;
    if (filled < 256) EXPECT(plan_push(&r, AIR, 0, PLAN_NO_CARVING, (uint32_t)(256 - filled)));
    for (int turn = 0; turn < PLAN_TURNS; turn++) {
        int no_form = 0;
        for (int f = 0; f < 256; f++) no_form += form_known(f) && plan_form_turned(turn, f) < 0;
        EXPECT(no_form == 0);
        EXPECT(plan_turned(&r, &q, turn) && q.carving_count == 0);
    }

    /* A notebook: kept as data, given back, at most PLANS_EACH. */
    uint64_t id = me->id;
    EXPECT(notebook_add(id, &p) == 0 && notebook_plan(id, 0, &q));
    plan_encode(&q, bad);
    EXPECT(!memcmp(bad, data, size) && notebook_bytes(notebook_of(id, 0)) == size);
    for (int i = 1; i < PLANS_EACH; i++) EXPECT(notebook_add(id, &p) == i);
    EXPECT(notebook_add(id, &p) == -1);
    for (int i = PLANS_EACH - 1; i >= 2; i--) EXPECT(notebook_drop(id, i));
    EXPECT(notebook_of(id, 0)->count == 2 && !notebook_plan(id, 2, &q));

    /* Put in the world: every block is missing until it is built. */
    int ax = 40, ay = 30, az = 40;
    int pi = plan_place(id, &p, ax, ay, az);
    int solid = 0;
    for (int i = 0; i < p.run_count; i++) solid += p.runs[i].block != AIR ? (int)p.runs[i].length : 0;
    EXPECT(pi >= 0 && plan_missing(pi) == solid);
    build_plan(&p, ax, ay, az);
    EXPECT(plan_missing(pi) == 0);
    form_put(ax + 1, ay + 1, az, MAKE_FORM(SHAPE_RAMP, DIR_NX, 0)); /* the ramp turned the wrong way */
    world_put(ax + 2, ay + 1, az + 1, AIR);                          /* the glass broken */
    EXPECT(plan_missing(pi) == 2);
    EXPECT(plan_place(id, &p, WX - 2, ay, az) == -1 && plan_place(id, &p, ax, WY - 1, az) == -1);
    int second = plan_place(id, &q, 10, 30, 10);
    EXPECT(second >= 0 && plan_unplace(second) && !plan_unplace(second) && plan_missing(second) == -1);

    /* The save keeps the notebooks and the plans put in the world (version 23). */
    char path[1024];
    snprintf(path, sizeof path, "%s", tmp_path("plans.hpbw"));
    EXPECT(save_world(path) && file_version(path) == SAVE_VERSION);
    game_init(&g);
    EXPECT(game_open_world(&g, path, 0));
    game_place_player(&g, 1);
    game_for(&g, me);
    EXPECT(notebook_of(id, 0) && notebook_of(id, 0)->count == 2 && notebook_plan(id, 1, &q));
    plan_encode(&q, bad);
    EXPECT(!memcmp(bad, data, size));
    EXPECT(placed[pi].plan && placed[pi].x == ax && placed[pi].owner == id && plan_missing(pi) == 2);
    /* Bytes of the save that do not hold together: what does is kept. */
    size_t all = plans_encode(NULL);
    uint8_t* kept = malloc(all);
    plans_encode(kept);
    reset_plans();
    kept[4 + 8 + 4 + 4] ^= 0xFF; /* the first plan of the notebook spoilt */
    EXPECT(!plans_decode(kept, all) && notebook_of(id, 0)->count == 1 && placed[pi].plan);
    reset_plans();
    EXPECT(!plans_decode(kept, all - 3)); /* cut short */
    free(kept);
    reset_plans();
    EXPECT(plans_decode(NULL, 0) && !notebook_of(id, 0));

    /* A world of version 22 had no plans. */
    save_as_old = 27; /* the columns as 27 kept them, and no height: the older versions are cut from there */
    EXPECT(save_world(path));
    save_as_old = 0;
    as_version_22(path);
    EXPECT(file_version(path) == 22);
    game_init(&g);
    EXPECT(game_open_world(&g, path, 0));
    EXPECT(!notebook_of(id, 0) && !placed[pi].plan);
    plan_clear(&p);
    plan_clear(&q);
    plan_clear(&r);
}

/* Looking (step_move): the camera follows the look angles the app sends,
 * step by step, never back (update 24: the camera on an M12 went in steps;
 * the moves came late from the app, but a rule that took them back would
 * look the same). Also across the build mode opening and closing. */
static void test_look_follows(void) {
    current = "looking follows the touch";
    flat_world(0);
    world_chunks = 8;
    static Game g;
    static SharedIo io;
    game_init(&g);
    game_open_world(&g, NULL, 0);
    game_place_player(&g, 0);
    game_for(&g, me);
    memset(&io, 0, sizeof io);
    SharedIo* io_before = me->io;
    me->io = &io;
    me->base_yaw = io.look_yaw - me->body.yaw;
    me->base_pitch = io.look_pitch;
    me->rate_yaw = me->rate_pitch = 0;
    me->build = 0;
    int back = 0, missed = 0;
    float was = me->body.yaw;
    for (int k = 0; k < 240; k++) {
        io.look_yaw += 0.02f; /* a finger dragging, a little every frame */
        if (k == 100) creative = 1, io.build_asks = BUILD_ASK_TOGGLE; /* the build mode opens... */
        if (k == 101) io.build_asks = 0;
        if (k == 140) io.build_asks = BUILD_ASK_TOGGLE; /* ...and closes */
        if (k == 141) io.build_asks = 0, creative = 0;
        step_build(&io, 1.0f / 60, 0);
        step_move(&g, &io, 1.0f / 60, 0);
        float now = me->build ? me->cam_yaw : me->body.yaw, d = now - was;
        if (k != 100 && k != 140) { /* there the view goes over to the free camera and back to the body, which kept its look */
            if (d < -1e-4f) back++;
            if (fabsf(d - 0.02f) > 1e-3f) missed++;
        }
        was = now;
    }
    EXPECT(back == 0 && missed == 0);
    EXPECT(!me->build);
    /* The screen reads the input again when it draws (look_now): a finger
     * that moved after the step is followed at once, not a frame late; what
     * the step gives the body is the same as look_now with what it read. */
    step_move(&g, &io, 1.0f / 60, 0);
    float yaw, pitch;
    look_now(me, io.look_yaw, io.look_pitch, &yaw, &pitch);
    EXPECT(fabsf(yaw - me->body.yaw) < 1e-5f && fabsf(pitch - me->body.pitch) < 1e-5f);
    look_now(me, io.look_yaw + 0.3f, io.look_pitch, &yaw, &pitch); /* the finger moved during the frame */
    EXPECT(fabsf(yaw - (me->body.yaw + 0.3f)) < 1e-5f);
    look_now(me, io.look_yaw, io.look_pitch + 9.0f, &yaw, &pitch); /* never past the limit */
    EXPECT(pitch == 1.5f);
    io.look_pitch += 9.0f; /* and what goes past it is taken back by the step, so turning back answers at once */
    step_move(&g, &io, 1.0f / 60, 0);
    io.look_pitch -= 0.5f;
    step_move(&g, &io, 1.0f / 60, 0);
    EXPECT(fabsf(me->body.pitch - 1.0f) < 1e-4f);
    me->io = io_before;
}

/* The screen's look (look_follow): at once when the input comes every
 * frame; spread over the frames between when it comes in bursts (the M12's
 * touches came every 2 to 4 frames); a jump taken at once. */
static void test_look_smooth(void) {
    current = "the screen's look follows bursts smoothly";
    const float dt = 1.0f / 60;
    LookFollow f = {0};
    float yaw, pitch, in = 0;
    int same = 1;
    for (int k = 0; k < 120; k++) { /* every frame: no lag at all */
        in += 0.02f;
        look_follow(&f, in, 0.1f, dt, &yaw, &pitch);
        if (fabsf(yaw - in) > 1e-5f || fabsf(pitch - 0.1f) > 1e-5f) same = 0;
    }
    EXPECT(same);
    /* Bursts every 3 frames: the screen's steps are even, never behind by more than a burst and a bit. */
    float last = yaw, step_most = 0, step_least = 1, behind_most = 0;
    for (int k = 0; k < 240; k++) {
        if (k % 3 == 0) in += 0.06f;
        look_follow(&f, in, 0.1f, dt, &yaw, &pitch);
        if (k >= 60) {
            float step = yaw - last;
            step_most = fmaxf(step_most, step), step_least = fminf(step_least, step);
            behind_most = fmaxf(behind_most, in - yaw);
        }
        last = yaw;
    }
    EXPECT(step_most < 0.045f && step_least > 0.005f); /* without it, 0.06 then 0 and 0 */
    EXPECT(behind_most < 0.09f);
    for (int k = 0; k < 30; k++) look_follow(&f, in, 0.1f, dt, &yaw, &pitch); /* the finger stops: it catches up */
    EXPECT(fabsf(yaw - in) < 1e-3f);
    look_follow(&f, in + 2.5f, 0.1f, dt, &yaw, &pitch); /* a jump of the rules: at once */
    EXPECT(fabsf(yaw - (in + 2.5f)) < 1e-5f);
}

/* The build mode (build.c): it opens only in a safe zone, the camera moves
 * in it and stays inside, the body stays where it was, and it closes. */
static void test_build_mode(void) {
    current = "the build mode";
    flat_world(0);
    world_chunks = 8;
    world_seed = 5;
    static Game g;
    static SharedIo io;
    game_init(&g);
    game_open_world(&g, NULL, 0);
    game_place_player(&g, 0);
    game_for(&g, me);
    memset(&io, 0, sizeof io);
    SharedIo* io_before = me->io;
    me->io = &io;
    creative = 0;
    me->grab_by = -1;
    me->wake_in = 0;
    me->build = 0;
    me->build_refusals = 0;
    me->inventory[DRAFT_BOARD] = 1; /* what opens it (build.c) */
    BuildZone zn;
    float bx = me->body.x, by = me->body.y, bz = me->body.z;
    EXPECT(!build_zone_at(bx, bz, &zn) && zn.kind == ZONE_NONE);
    /* Out of any safe zone, asking does nothing but say so. */
    io.build_asks = BUILD_ASK_TOGGLE;
    step_build(&io, 0.05f, 0);
    EXPECT(!me->build && me->build_refusals == 1);
    step_build(&io, 0.05f, 0); /* still held: one press */
    EXPECT(me->build_refusals == 1);
    io.build_asks = 0;
    step_build(&io, 0.05f, 0);

    /* A Lamp-post three blocks away: its 16 blocks round it are a zone. */
    int lx = (int)bx + 3, ly = (int)by, lz = (int)bz;
    set_block(lx, ly, lz, LAMPPOST);
    EXPECT(build_zone_at(bx, bz, &zn) == ZONE_ROUND && zn.r == 16.0f && zn.cx == lx + 0.5f && zn.cz == lz + 0.5f);
    EXPECT(!build_zone_at(lx + 17.5f, lz + 0.5f, &zn));
    io.build_asks = BUILD_ASK_TOGGLE;
    step_build(&io, 0.05f, 0);
    EXPECT(me->build && me->build_zone == ZONE_ROUND && me->build_r == 16.0f);
    EXPECT(me->cam[0] == bx && me->cam[1] == by + EYE_HEIGHT && me->cam[2] == bz);
    step_build(&io, 0.05f, 0); /* held: it stays open */
    EXPECT(me->build);
    io.build_asks = 0;

    /* The stick moves the camera, the body stays, and the camera stays in the zone however far it goes. */
    io.move_y = 1;
    io.look_pitch = 0.25f + me->base_pitch; /* level */
    float far = 0;
    for (int k = 0; k < 400; k++) {
        step_build(&io, 0.05f, 0);
        step_move(&g, &io, 0.05f, 0);
        far = fmaxf(far, hypotf(me->cam[0] - me->build_cx, me->cam[2] - me->build_cz));
        if (k == 100) io.look_yaw += 2.0f; /* and turned */
    }
    EXPECT(far > 10 && far <= 15.01f);
    EXPECT(fabsf(me->body.x - bx) < 0.01f && fabsf(me->body.z - bz) < 0.01f);
    EXPECT(me->seen_breaks == io.breaks); /* breaking does nothing in it yet */
    /* A pinch brings the camera nearer along where it looks. */
    io.move_y = 0;
    me->cam[0] = me->build_cx, me->cam[1] = by + 12, me->cam[2] = me->build_cz;
    float was = me->cam[0], was_z = me->cam[2];
    io.build_zoom += 4;
    step_build(&io, 0.05f, 0);
    EXPECT(fabsf(hypotf(me->cam[0] - was, me->cam[2] - was_z) - 4) < 0.01f);
    /* Caught by a creature: back in the body. */
    me->grab_by = 0;
    step_build(&io, 0.05f, 0);
    EXPECT(!me->build);
    me->grab_by = -1;

    /* Asked again, it opens; asked once more, it closes and the body looks where it looked. */
    float yaw = me->body.yaw;
    io.build_asks = BUILD_ASK_TOGGLE;
    step_build(&io, 0.05f, 0);
    io.build_asks = 0;
    step_build(&io, 0.05f, 0);
    io.look_yaw += 1.0f; /* the camera turns */
    step_build(&io, 0.05f, 0);
    io.build_asks = BUILD_ASK_TOGGLE;
    step_build(&io, 0.05f, 0);
    io.build_asks = 0;
    EXPECT(me->build == 0);
    step_move(&g, &io, 0.05f, 0);
    EXPECT(fabsf(me->body.yaw - yaw) < 0.001f);

    /* The camera goes through blocks (what stands between it and the body is not drawn). */
    step_build(&io, 0.05f, 0); /* the button let go */
    io.build_asks = BUILD_ASK_TOGGLE;
    step_build(&io, 0.05f, 0);
    io.build_asks = 0;
    EXPECT(me->build);
    me->cam[0] = bx, me->cam[1] = by + 1.5f, me->cam[2] = bz;
    for (int y = 0; y < 4; y++) set_block((int)bx + 2, (int)by + y, (int)bz, STONE);
    io.look_yaw = me->base_yaw + 1.5707963f - me->rate_yaw; /* toward +x */
    io.look_pitch = 0.25f + me->base_pitch - me->rate_pitch;
    io.move_y = 1;
    for (int k = 0; k < 10; k++) step_build(&io, 0.05f, 0);
    io.move_y = 0;
    EXPECT(me->cam[0] > bx + 4);
    for (int y = 0; y < 4; y++) set_block((int)bx + 2, (int)by + y, (int)bz, AIR);
    /* The Lamp-post goes: the zone is gone, the mode closes by itself and the screen is told. */
    int closes = me->build_closes;
    set_block(lx, ly, lz, AIR);
    step_build(&io, 0.05f, 0);
    EXPECT(!me->build && me->build_closes == closes + 1 && me->build_closed_for > 0);
    for (int k = 0; k < 100; k++) step_build(&io, 0.05f, 0);
    EXPECT(me->build_closed_for == 0 && !me->build);

    /* In creative, anywhere: a square of 128 round the player, inside the world (here all of it, 8 chunks). */
    creative = 1;
    EXPECT(WX == 128 && build_zone_at(3.5f, 100.5f, &zn) == ZONE_BOX && zn.x0 == 0 && zn.z0 == 0 && zn.x1 == 128 && zn.z1 == 128);
    EXPECT(build_zone_holds(&zn, 3.5f, 100.5f, 0) && !build_zone_holds(&zn, 3.5f, 130, 0));
    creative = 0;
    me->io = io_before;
}

/* The camera of the player the rules act for, at x, y, z, looking straight
 * down (as far as it turns), the finger in the middle of the screen. */
static void draft_look_down(SharedIo* io, float x, float y, float z) {
    me->cam[0] = x, me->cam[1] = y, me->cam[2] = z;
    io->look_yaw = me->base_yaw - me->rate_yaw;
    io->look_pitch = -1.5f + me->base_pitch + 0.25f - me->rate_pitch;
    io->build_touch_x = io->build_touch_y = 0;
    io->move_x = io->move_y = 0;
}

/* A step of the build mode alone, for the player the rules act for. */
static void draft_steps(SharedIo* io, int n) {
    for (int k = 0; k < n; k++) {
        drafting_step_begin();
        step_build(io, 0.05f, 0);
    }
}

/* How many cells the draft of the player the rules act for has. */
static int draft_count(void) { return draft_of(me)->count; }

/* Feeding a kiln or a stove by hand (step.c, furnace_fuel; laws.c,
 * laws_feed): with the world's furnaces burning, a touch with coal, a
 * stick or wood in hand puts one in; planks or fat in hand, or furnaces
 * always hot, and the touch opens the recipes as before. */
static void test_furnace_feed(void) {
    current = "feeding a furnace";
    static Game g;
    static SharedIo io;
    flat_world(0);
    world_chunks = 4;
    creative = 0;
    game_init(&g);
    game_open_world(&g, NULL, 0);
    game_place_player(&g, 0);
    game_for(&g, me);
    flat_world(3);
    memset(&io, 0, sizeof io);
    SharedIo* io_before = me->io;
    me->io = &io;
    me->build = 0;
    memset(me->inventory, 0, sizeof me->inventory);
    set_block(20, 4, 18, KILN);
    me->body = (Player){20.5f, 4, 20.5f, 0, 0, -0.75f, 0}; /* looking at the kiln, two blocks ahead and a little down */
    int hit[3], before[3];
    EXPECT(raycast(&me->body, hit, before) && hit[0] == 20 && hit[1] == 4 && hit[2] == 18);
    me->inventory[COAL] = 2;
    me->inventory[PLANKS] = 1;
    /* The world's furnaces always hot: the touch opens the recipes, and the coal stays. */
    laws_options(NULL, NULL, NULL);
    EXPECT(!laws_furnaces_burn);
    int opens = me->station_opens;
    io.selected = palette_index(COAL);
    io.places++;
    step_use(&g, &io);
    EXPECT(me->inventory[COAL] == 2 && me->station_opens == opens + 1);
    /* Burning what they are fed: one lump a touch goes in. */
    laws_options(NULL, NULL, "burn");
    EXPECT(laws_furnaces_burn);
    io.places++;
    step_use(&g, &io);
    int k = laws_find(20, 4, 18);
    EXPECT(me->inventory[COAL] == 1 && me->station_opens == opens + 1 && k >= 0 && place_heat.hot[k].fuel > 0);
    float fuel = k >= 0 ? place_heat.hot[k].fuel : 0;
    io.places++;
    step_use(&g, &io);
    k = laws_find(20, 4, 18);
    EXPECT(me->inventory[COAL] == 0 && k >= 0 && place_heat.hot[k].fuel > fuel);
    /* None left: nothing goes in, and the recipes open. */
    io.places++;
    step_use(&g, &io);
    EXPECT(me->station_opens == opens + 2);
    /* Planks in hand are for building: the recipes open, the planks stay. */
    io.selected = palette_index(PLANKS);
    io.places++;
    step_use(&g, &io);
    EXPECT(me->inventory[PLANKS] == 1 && me->station_opens == opens + 3);
    /* The world's choice: a line of the options, on in the two survival modes, off in a world made before it. */
    int line = -1;
    for (int i = 0; i < WORLD_OPTIONS; i++)
        if (!strcmp(world_options[i].key, "furnaces_burn")) line = i;
    EXPECT(line >= 0 && world_options[line].preset[PRESET_CLASSIC] == 1 && world_options[line].preset[PRESET_HARD] == 1 &&
           world_options[line].category == WOPT_FIRE && !strcmp(world_options[line].env, "WARDLIGHT_FURNACES") &&
           !strcmp(world_options[line].env_values[1], "burn") && world_options[line].env_values[0] == NULL);

    /* A campfire takes coal with the world's furnaces always hot: a lump a
     * touch; a stick in hand, the recipes open. */
    laws_options(NULL, NULL, NULL);
    set_block(20, 4, 18, CAMPFIRE);
    me->inventory[COAL] = 1;
    me->inventory[STICK] = 1;
    io.selected = palette_index(COAL);
    io.places++;
    step_use(&g, &io);
    k = laws_find(20, 4, 18);
    EXPECT(me->inventory[COAL] == 0 && me->station_opens == opens + 3 && k >= 0 && place_heat.hot[k].fuel > 0);
    io.selected = palette_index(STICK);
    io.places++;
    step_use(&g, &io);
    EXPECT(me->inventory[STICK] == 1 && me->station_opens == opens + 4);
    laws_options(NULL, NULL, NULL);
    set_block(20, 4, 18, AIR);
    memset(me->inventory, 0, sizeof me->inventory);
    me->io = io_before;
}

/* The animals (creatures.c): sheep shorn with a knife, their wool growing
 * back; hens laying eggs near people, a few at a time; and what each gives
 * hunted. */
static void test_animals(void) {
    current = "the animals";
    static Game g;
    static SharedIo io;
    flat_world(0);
    world_chunks = 4;
    creative = 0;
    game_init(&g);
    game_open_world(&g, NULL, 0);
    game_place_player(&g, 0);
    game_for(&g, me);
    flat_world(3);
    memset(&io, 0, sizeof io);
    SharedIo* io_before = me->io;
    me->io = &io;
    me->build = 0;
    memset(me->inventory, 0, sizeof me->inventory);
    reset_drops();
    /* They come as many sheep and hens as beasts, on grass. */
    for (int x = 0; x < WX; x++)
        for (int z = 0; z < WZ; z++) world_put(x, 3, z, GRASS);
    spawn_creatures(30);
    int kinds[ANIMAL_KINDS] = {0};
    for (int i = 0; i < creature_count; i++) kinds[creatures[i].animal]++;
    EXPECT(creature_count > 0 && kinds[ANIMAL_SHEEP] > 0 && kinds[ANIMAL_HEN] > 0 && kinds[ANIMAL_BEAST] > 0);
    flat_world(3);
    /* A sheep two blocks ahead, looked at. */
    creature_count = 2;
    memset(creatures, 0, sizeof(Creature) * 2);
    me->body = (Player){20.5f, 4, 20.5f, 0, 0, -0.5f, 0};
    Creature* sheep = &creatures[0];
    *sheep = (Creature){.x = 20.5f, .y = 4, .z = 18.6f, .alive = 1, .kind = KIND_PEACEFUL, .animal = ANIMAL_SHEEP, .on_ground = 1};
    Creature* hen = &creatures[1];
    *hen = (Creature){.x = 26.5f, .y = 4, .z = 26.5f, .alive = 1, .kind = KIND_PEACEFUL, .animal = ANIMAL_HEN, .on_ground = 1, .grows = 0.01f};
    /* Shorn with the knife in hand: two wool, and none again until it has grown back. */
    me->inventory[KNIFE] = 1;
    io.selected = palette_index(KNIFE);
    io.places++;
    step_use(&g, &io);
    EXPECT(me->inventory[WOOL] == 2 && sheep->grows == WOOL_GROWS && sheep->alive);
    io.places++;
    step_use(&g, &io);
    EXPECT(me->inventory[WOOL] == 2);
    /* Without the knife, nothing. */
    sheep->grows = 0;
    io.selected = palette_index(PLANKS);
    io.places++;
    step_use(&g, &io);
    EXPECT(me->inventory[WOOL] == 2);
    sheep->grows = 1.0f;
    for (int i = 0; i < 25; i++) update_creatures(0.05f, (uint32_t)i);
    EXPECT(sheep->grows == 0); /* grown back */
    /* The hen lays near the player, and waits once a few eggs lie about. */
    int eggs = 0;
    for (int k = 0; k < MAX_DROPS; k++) eggs += drops[k].n && drops[k].thing == EGG;
    EXPECT(eggs == 1 && hen->grows >= HEN_LAYS);
    drop_thing(EGG, 1, 27.5f, 4.2f, 24.5f);
    drop_thing(EGG, 1, 24.5f, 4.2f, 27.5f);
    hen->grows = 0.01f;
    update_creatures(0.05f, 99);
    eggs = 0;
    for (int k = 0; k < MAX_DROPS; k++) eggs += drops[k].n && drops[k].thing == EGG;
    EXPECT(eggs == EGGS_AROUND && hen->grows > 0);
    /* Far from everyone she does not lay. */
    reset_drops();
    hen->x = 20.5f + HEN_NEAR + 4, hen->grows = 0.01f;
    update_creatures(0.05f, 100);
    eggs = 0;
    for (int k = 0; k < MAX_DROPS; k++) eggs += drops[k].n && drops[k].thing == EGG;
    EXPECT(eggs == 0);
    /* Hunted with a knife: a shorn sheep gives meat, fat and its hide; a hen a little meat. */
    memset(me->inventory, 0, sizeof me->inventory);
    me->inventory[KNIFE] = 1;
    sheep->grows = WOOL_GROWS;
    io.breaks++;
    step_use(&g, &io);
    io.breaks++;
    step_use(&g, &io);
    EXPECT(!sheep->alive && me->inventory[RAW_MEAT] == 2 && me->inventory[FAT] == 1 && me->inventory[HIDE] == 1 && me->inventory[WOOL] == 0);
    *hen = (Creature){.x = 20.5f, .y = 4, .z = 18.6f, .alive = 1, .kind = KIND_PEACEFUL, .animal = ANIMAL_HEN, .on_ground = 1, .grows = 50};
    io.breaks++;
    step_use(&g, &io);
    io.breaks++;
    step_use(&g, &io);
    EXPECT(!hen->alive && me->inventory[RAW_MEAT] == 3 && me->inventory[FAT] == 1);
    /* The egg is food, eaten as it is; a mod still has a place for an item of its own. */
    EXPECT(food_value(EGG) > 0 && ITEM_END < THING_TYPES);

    creature_count = 0;
    reset_drops();
    memset(me->inventory, 0, sizeof me->inventory);
    me->io = io_before;
}

/* Building the draft by hand (survival, stage 4; drafts.c, draft_fill):
 * with the tool Build, a block at a time from the bottom up, from the bag
 * and the base's chests; a shape asks for the saw and gives back what it
 * cuts off, a carving for the chisel; what another block or a body stands
 * in is left, and the player is told why it stopped, or that it is done. */
static void test_draft_fill(void) {
    current = "building the draft by hand";
    static Game g;
    static SharedIo io;
    flat_world(0);
    world_chunks = 4;
    creative = 0;
    game_init(&g);
    game_open_world(&g, NULL, 0);
    game_place_player(&g, 0);
    game_for(&g, me);
    flat_world(3);
    memset(&io, 0, sizeof io);
    SharedIo* io_before = me->io;
    me->io = &io;
    me->grab_by = -1;
    me->build = 0;
    me->drop_on_break = 0;
    me->body = (Player){20.5f, 4, 20.5f, 0, 0, 0, 0};
    memset(me->inventory, 0, sizeof me->inventory);
    reset_plans();
    reset_drafting();
    set_block(30, 4, 30, LAMPPOST);
    set_block(21, 4, 18, CHEST);
    int chest = chest_placed(21, 4, 18) ? chest_at(21, 4, 18) : -1;
    EXPECT(chest >= 0);
    me->inventory[DRAFT_BOARD] = 1;
    io.selected = palette_index(DRAFT_BOARD);
    io.places++;
    step_use(&g, &io);
    draft_steps(&io, 1); /* the mode's first step opens the draft */
    EXPECT(me->build && draft_of(me)->on);
    /* The draft: two planks one on the other, planks where bricks stand, a ramp of stone, a carved stone. */
    Drafting* d = draft_of(me);
    DraftCell planks = {PLANKS, 0, DRAFT_NO_CARVING};
    static uint8_t cubes[CARVING_BYTES_MOST];
    memset(cubes, 0, sizeof cubes);
    memset(cubes, 0xFF, carving_size(8) / 2); /* the lower half of its little cubes */
    int k = plan_carving(&d->table, 8, cubes);
    draft_put(d, 24, 4, 24, planks);
    draft_put(d, 24, 5, 24, planks);
    draft_put(d, 22, 4, 24, planks);
    draft_put(d, 26, 4, 24, (DraftCell){STONE, (uint8_t)MAKE_FORM(SHAPE_RAMP, DIR_PZ, 0), DRAFT_NO_CARVING});
    draft_put(d, 28, 4, 24, (DraftCell){STONE, 0, (uint16_t)k});
    set_block(22, 4, 24, BRICKS);
    me->inventory[PLANKS] = 1;
    chests[chest].count[PLANKS] = 1;
    io.build_tool = DRAW_BUILD;
    /* The first, the lowest: from the bag; the one on it next, from the chest. */
    draft_steps(&io, 1);
    EXPECT(block_at(24, 4, 24) == PLANKS && block_at(24, 5, 24) == AIR && me->inventory[PLANKS] + chests[chest].count[PLANKS] == 1);
    draft_steps(&io, 10);
    EXPECT(block_at(24, 5, 24) == PLANKS && me->inventory[PLANKS] == 0 && chests[chest].count[PLANKS] == 0);
    /* Then it stops, and says why: the bricks in the way come first. */
    draft_steps(&io, 10);
    EXPECT(me->build_said == BUILD_SAID_IN_WAY && block_at(22, 4, 24) == BRICKS);
    /* The bricks gone, with planks: built there; the ramp asks for stone, then for the saw. */
    set_block(22, 4, 24, AIR);
    me->inventory[PLANKS] = 1;
    draft_steps(&io, 20);
    EXPECT(block_at(22, 4, 24) == PLANKS && me->build_said == BUILD_SAID_LACKS);
    me->inventory[STONE] = 2;
    draft_steps(&io, 20);
    EXPECT(me->build_said == BUILD_SAID_NO_SAW && block_at(26, 4, 24) == AIR);
    me->inventory[SAW] = 1;
    draft_steps(&io, 20);
    EXPECT(block_at(26, 4, 24) == STONE && form_at(26, 4, 24) == MAKE_FORM(SHAPE_RAMP, DIR_PZ, 0));
    EXPECT(me->inventory[HALF_STONE] == 1 && me->inventory[SAW] == 1); /* what the saw cut off; the saw stays */
    EXPECT(me->build_said == BUILD_SAID_NO_CHISEL && block_at(28, 4, 24) == AIR);
    /* The chisel: carved, and longer than a block. */
    me->inventory[CHISEL] = 1;
    draft_steps(&io, 1);
    EXPECT(block_at(28, 4, 24) == STONE && draft_built(d, 28, 4, 24, (DraftCell){STONE, 0, (uint16_t)k}));
    EXPECT(d->fill_wait > FILL_SECONDS + 1.0f); /* the hands at it longer than for a block */
    draft_steps(&io, 45);
    EXPECT(d->fill_wait <= 0 && me->build_said == BUILD_SAID_BUILT && me->inventory[STONE] == 0);
    for (int i = 0; i < PLACED_MOST; i++)
        if (placed[i].plan && placed[i].owner == me->id) EXPECT(plan_missing(i) == 0);
    /* Never into a body: the player stands there. */
    draft_put(d, 20, 4, 20, planks);
    me->inventory[PLANKS] = 1;
    draft_steps(&io, 20);
    EXPECT(block_at(20, 4, 20) == AIR && me->inventory[PLANKS] == 1 && me->build_said == BUILD_SAID_IN_WAY);
    /* Another tool: nothing more is built. */
    me->body.x = 10.5f;
    io.build_tool = DRAW_BLOCK;
    draft_steps(&io, 20);
    EXPECT(block_at(20, 4, 20) == AIR);

    io.build_asks = BUILD_ASK_TOGGLE;
    draft_steps(&io, 1);
    io.build_asks = 0;
    draft_steps(&io, 1);
    set_block(30, 4, 30, AIR);
    reset_plans();
    reset_drafting();
    memset(me->inventory, 0, sizeof me->inventory);
    me->io = io_before;
}

/* The notebook in the player's profile (plans.c): kept on the device for any world, with
 * tabs and tags in a tree; a world that kept the player's plans gives them
 * to it; a plan's mod blocks are found by name in another world. */
static void test_notebook_profile(void) {
    current = "the notebook in the profile";
    static Game g;
    flat_world(0);
    world_chunks = 4;
    game_init(&g);
    game_open_world(&g, NULL, 0);
    game_place_player(&g, 0);
    game_for(&g, me);
    uint64_t id = me->id;
    char book[1024];
    snprintf(book, sizeof book, "%s", tmp_path("notebook.wnb"));
    remove(book);
    Plan p = {0}, q = {0};
    EXPECT(plan_begin(&p, 2, 1, 1, "Banco") && plan_push(&p, PLANKS, 0, PLAN_NO_CARVING, 2));

    /* Without a file the notebook is the world's, as before. */
    notebook_profile_start(id, NULL);
    snprintf(p.name, sizeof p.name, "Mesa");
    EXPECT(notebook_add(id, &p) == 0 && notebook_of(id, 0) != &profile_book);
    snprintf(p.name, sizeof p.name, "Banco");
    size_t world_bytes = plans_encode(NULL);
    uint8_t* world_kept = malloc(world_bytes);
    plans_encode(world_kept);
    reset_plans();

    /* With one, it is the profile's: kept where the player looks, in its file at once. */
    notebook_profile_start(id, book);
    EXPECT(notebook_of(id, 0) == &profile_book && profile_book.count == 0);
    EXPECT(build_notebook_said(me, "f1: metal / / cano /extra/mais/demais ") && profile_book.cur_kind == NOTEBOOK_OBJECTS);
    EXPECT(!strcmp(profile_book.cur_tag, "metal/cano/extra/mais"));
    EXPECT(!build_notebook_said(me, "f7:x") && profile_book.cur_kind == NOTEBOOK_OBJECTS);
    EXPECT(notebook_add(id, &p) == 0 && profile_book.kind[0] == NOTEBOOK_OBJECTS && !strcmp(profile_book.tag[0], "metal/cano/extra/mais"));
    EXPECT(notebook_folder(id, NOTEBOOK_BUILDINGS, "casas"));
    EXPECT(notebook_add(id, &p) == 1 && profile_book.kind[1] == NOTEBOOK_BUILDINGS && !strcmp(profile_book.tag[1], "casas"));
    EXPECT(build_notebook_said(me, "m0:1:objeto/metal/cano") && !strcmp(profile_book.tag[0], "objeto/metal/cano"));
    EXPECT(!build_notebook_said(me, "m9:1:x") && !build_notebook_said(me, "m0:2:x"));
    EXPECT(build_notebook_said(me, "n1:Casa da praia") && notebook_plan(id, 1, &q) && !strcmp(q.name, "Casa da praia"));
    /* Not in the world's save: a world opened anew, or another one, does not take it away. */
    EXPECT(plans_encode(NULL) == 8);
    reset_plans();
    EXPECT(profile_book.count == 2);

    /* Another game: read from the file as it was left. */
    notebook_profile_start(id, book);
    EXPECT(profile_book.count == 2 && profile_book.cur_kind == NOTEBOOK_BUILDINGS && !strcmp(profile_book.cur_tag, "casas"));
    EXPECT(profile_book.kind[0] == NOTEBOOK_OBJECTS && !strcmp(profile_book.tag[0], "objeto/metal/cano"));
    EXPECT(notebook_plan(id, 1, &q) && !strcmp(q.name, "Casa da praia") && q.sx == 2);

    /* A world that kept the player's notebook gives its plans to the profile, once. */
    EXPECT(plans_decode(world_kept, world_bytes) && profile_book.count == 3 && profile_book.kind[2] == NOTEBOOK_BUILDINGS);
    EXPECT(plans_decode(world_kept, world_bytes) && profile_book.count == 3);
    free(world_kept);
    EXPECT(build_notebook_said(me, "d2") && profile_book.count == 2);
    notebook_profile_start(id, book);
    EXPECT(profile_book.count == 2);

    /* A mod block is kept by its name: in a world whose mods have it at another number, it is that
     * one; in one without it, air. */
    int a = BLOCK_TYPES + 3, b = BLOCK_TYPES + 5;
    mod_things[a] = (ModThing){.used = 1, .name = "glowcap"};
    Plan m = {0};
    EXPECT(plan_begin(&m, 3, 1, 1, "Mod") && plan_push(&m, PLANKS, 0, PLAN_NO_CARVING, 1) && plan_push(&m, a, 0, PLAN_NO_CARVING, 1) &&
           plan_push(&m, AIR, 0, PLAN_NO_CARVING, 1));
    EXPECT(notebook_add(id, &m) == 2 && profile_book.names_size[2] == 2 + 7);
    memset(&mod_things[a], 0, sizeof mod_things[a]);
    notebook_profile_start(id, book); /* read with no mods: kept all the same */
    EXPECT(profile_book.count == 3);
    mod_things[b] = (ModThing){.used = 1, .name = "glowcap"};
    EXPECT(notebook_plan(id, 2, &q) && q.run_count == 3 && q.runs[1].block == b);
    memset(&mod_things[b], 0, sizeof mod_things[b]);
    EXPECT(notebook_plan(id, 2, &q) && q.run_count == 2 && q.runs[1].block == AIR && q.runs[1].length == 2); /* one run of air */

    /* A spoilt file: what holds together is read, and the game goes on. */
    FILE* f = fopen(book, "r+b");
    if (f) {
        fseek(f, -3, SEEK_END);
        fputc(0x5A, f);
        fclose(f);
    }
    f = fopen(book, "ab");
    if (f) {
        fputs("lixo", f);
        fclose(f);
    }
    notebook_profile_start(id, book);
    EXPECT(profile_book.count == 3 && profile_book.used);
    f = fopen(book, "wb");
    if (f) {
        fputs("nada disto", f);
        fclose(f);
    }
    notebook_profile_start(id, book);
    EXPECT(profile_book.count == 0 && notebook_of(id, 0) == &profile_book);
    EXPECT(notebook_add(id, &p) == 0);
    notebook_profile_start(id, NULL); /* the other tests keep it in the world */
    EXPECT(!profile_book.used && notebook_of(id, 0) == NULL);
    remove(book);
    plan_clear(&p);
    plan_clear(&q);
    plan_clear(&m);
}

/* Drawing in the build mode (drafts.c): the drafting
 * board opens it; a block, a line, a floor and a wall go into the draft
 * (survival) as a plan put in the world, never outside the zone; undoing
 * and redoing; selecting a box, its handles, copying, turning, pasting
 * into the world a few blocks a step (creative); the notebook; the body
 * kept; and the draft kept when the mode closes. */
static void test_drafting(void) {
    current = "drawing in the build mode";
    static Game g;
    static SharedIo io;
    flat_world(0);
    world_chunks = 4;
    game_init(&g);
    game_open_world(&g, NULL, 0);
    game_place_player(&g, 0);
    game_for(&g, me);
    flat_world(3); /* stone up to 3: the floor's top cells are at y 3 */
    memset(&io, 0, sizeof io);
    SharedIo* io_before = me->io;
    me->io = &io;
    me->grab_by = -1;
    me->wake_in = 0;
    me->build = 0;
    me->body = (Player){20.5f, 4, 20.5f, 0, 0, 0, 0};
    reset_plans();
    reset_drafting();
    set_block(30, 4, 30, LAMPPOST); /* a zone of 16 round it: x and z from 14 to 46 */

    /* Without a drafting board the mode does not open, and the screen says why. */
    int said = me->build_said_n;
    io.build_asks = BUILD_ASK_TOGGLE;
    draft_steps(&io, 1);
    io.build_asks = 0;
    draft_steps(&io, 1);
    EXPECT(!me->build && me->build_said == BUILD_SAID_NO_BOARD && me->build_said_n == said + 1);
    /* With it in hand, using it opens the mode. */
    me->inventory[DRAFT_BOARD] = 1;
    io.selected = palette_index(DRAFT_BOARD);
    EXPECT(io.selected >= 0 && board_in_hand(&io));
    io.places++;
    step_use(&g, &io);
    EXPECT(me->build && block_at(20, 4, 20) == AIR);

    /* A block of planks where the finger points: into the draft, not the world. */
    io.selected = palette_index(PLANKS);
    io.build_tool = DRAW_BLOCK;
    draft_look_down(&io, 22.5f, 8.5f, 22.5f);
    draft_steps(&io, 1);
    EXPECT(me->build_aim_ok && me->build_hit[0] == 22 && me->build_hit[1] == 3 && me->build_hit[2] == 22);
    EXPECT(me->build_aim[0] == 22 && me->build_aim[1] == 4 && me->build_aim[2] == 22);
    io.places++;
    draft_steps(&io, 1);
    EXPECT(draft_count() == 1 && draft_cell(draft_of(me), 22, 4, 22).block == PLANKS && block_at(22, 4, 22) == AIR);
    int pl = draft_of(me)->placed;
    EXPECT(pl >= 0 && placed[pl].owner == me->id && plan_missing(pl) == 1);
    /* The draft is in the way of the finger: the next block goes on top of it. */
    draft_steps(&io, 1);
    EXPECT(me->build_hit[1] == 4 && me->build_aim[1] == 5);
    io.places++;
    draft_steps(&io, 1);
    EXPECT(draft_count() == 2 && me->build_undos == 2 && me->build_redos == 0);
    /* Undone, redone. */
    io.build_asks = BUILD_ASK_UNDO;
    draft_steps(&io, 1);
    io.build_asks = 0;
    draft_steps(&io, 1);
    EXPECT(draft_count() == 1 && me->build_undos == 1 && me->build_redos == 1);
    io.build_asks = BUILD_ASK_REDO;
    draft_steps(&io, 1);
    io.build_asks = 0;
    draft_steps(&io, 1);
    EXPECT(draft_count() == 2 && draft_cell(draft_of(me), 22, 5, 22).block == PLANKS);
    /* Breaking takes away what the draft has (the stone of the world stays). */
    io.breaks++;
    draft_steps(&io, 1);
    EXPECT(draft_count() == 1 && draft_cell(draft_of(me), 22, 5, 22).block == AIR);
    io.breaks++; /* the planks at 4 */
    draft_steps(&io, 1);
    io.breaks++; /* now the world's stone: not the draft's to take */
    draft_steps(&io, 1);
    EXPECT(draft_count() == 0 && block_at(22, 3, 22) == STONE);

    /* A line from one corner to the other, and a wall: their cells. */
    io.build_tool = DRAW_LINE;
    draft_look_down(&io, 18.5f, 8.5f, 20.5f);
    io.places++;
    draft_steps(&io, 1);
    EXPECT(me->build_corner_set && draft_count() == 0);
    draft_look_down(&io, 24.5f, 8.5f, 20.5f);
    io.places++;
    draft_steps(&io, 1);
    EXPECT(!me->build_corner_set && draft_count() == 7);
    for (int x = 18; x <= 24; x++) EXPECT(draft_cell(draft_of(me), x, 4, 20).block == PLANKS);
    io.build_tool = DRAW_FLOOR; /* a floor of 3 x 4 over the line's end */
    draft_look_down(&io, 30.5f, 8.5f, 18.5f);
    io.places++;
    draft_steps(&io, 1);
    draft_look_down(&io, 32.5f, 8.5f, 21.5f);
    io.places++;
    draft_steps(&io, 1);
    EXPECT(draft_count() == 7 + 12);
    int before_wall = draft_count();
    io.build_tool = DRAW_WALL; /* a wall from 20, 4, 26 to 23, 4, 26 is a line; one hit higher makes it taller */
    draft_look_down(&io, 20.5f, 8.5f, 26.5f);
    io.places++;
    draft_steps(&io, 1);
    set_block(23, 4, 26, STONE); /* a block to aim at, a level higher (the draft's planks would be too) */
    draft_look_down(&io, 23.5f, 9.5f, 26.5f);
    io.places++;
    draft_steps(&io, 1);
    EXPECT(draft_count() == before_wall + 4 * 2); /* 4 across and 2 up: the plan has planks where the stone stands too */ /* 4 across and 2 up, less the stone that stands there */
    set_block(23, 4, 26, AIR);
    /* Never outside the zone: a line out of it keeps only what is in. */
    io.build_tool = DRAW_BLOCK;
    said = me->build_said_n;
    draft_look_down(&io, 46.5f, 8.5f, 46.5f); /* the camera is kept a block inside the zone */
    me->cam[0] = 50.5f, me->cam[2] = 50.5f;
    EXPECT(!build_may(50, 4, 50, LAND_BUILD));
    {
        Drafting* d = draft_of(me);
        draft_edit_room(d, 1);
        EXPECT(draft_change(d, 50, 4, 50, (DraftCell){PLANKS, 0, DRAFT_NO_CARVING}));
        EXPECT(draft_edit_end(d, 1) == 0 && me->build_said == BUILD_SAID_NOTHING && me->build_said_n == said + 1);
    }
    /* An item is not drawn with. */
    io.selected = palette_index(DRAFT_BOARD);
    draft_look_down(&io, 28.5f, 8.5f, 28.5f);
    int n = draft_count();
    io.places++;
    draft_steps(&io, 1);
    EXPECT(draft_count() == n && me->build_said == BUILD_SAID_NOT_BLOCK);
    io.selected = palette_index(PLANKS);

    /* Hunger and cold wait while building: the night takes no warmth, the belly does not empty. */
    int was_survival = g.survival, was_night = g.is_night;
    g.survival = 1, g.is_night = 1;
    me->food = 5, me->warmth = 5;
    step_survival(&g, 2.0f, 0);
    EXPECT(me->food == 5 && me->warmth == 5);
    me->build = 0;
    step_survival(&g, 2.0f, 0);
    EXPECT(me->food < 5 && me->warmth < 5); /* out of the mode they go on */
    me->build = 1;
    me->food = MAX_FOOD, me->warmth = MAX_WARMTH;
    g.survival = was_survival, g.is_night = was_night;

    /* The body is kept while building: no blow hurts it, nothing takes it. */
    float health = me->health;
    step_health(&g, &io, 0.05f, 0, 3, 0);
    EXPECT(me->health == health);

    /* Leaving the mode: the draft stays in the world as the plan it is, and comes back with it. */
    n = draft_count();
    io.build_asks = BUILD_ASK_TOGGLE;
    draft_steps(&io, 1);
    io.build_asks = 0;
    draft_steps(&io, 1);
    EXPECT(!me->build && !draft_of(me)->on && pl >= 0);
    int kept = -1;
    for (int i = 0; i < PLACED_MOST; i++)
        if (placed[i].plan && placed[i].owner == me->id) kept = i;
    EXPECT(kept >= 0 && plan_missing(kept) == n);
    io.build_asks = BUILD_ASK_TOGGLE;
    draft_steps(&io, 1);
    io.build_asks = 0;
    draft_steps(&io, 1);
    EXPECT(me->build && draft_count() == n && draft_of(me)->placed == kept);

    /* Selecting: two corners make a box; its handles move its top and its foot. */
    io.build_tool = DRAW_SELECT;
    draft_look_down(&io, 26.5f, 8.5f, 25.5f); /* the camera stays a block inside the zone: these are well in */
    io.places++;
    draft_steps(&io, 1);
    draft_look_down(&io, 24.5f, 8.5f, 24.5f);
    io.places++;
    draft_steps(&io, 1);
    EXPECT(me->build_sel && me->build_sel_lo[0] == 24 && me->build_sel_hi[0] == 26 && me->build_sel_lo[2] == 24 &&
           me->build_sel_hi[2] == 25 && me->build_sel_lo[1] == 3 && me->build_sel_hi[1] == 3);
    io.build_tool = DRAW_TOP;
    io.places += 2;
    draft_steps(&io, 1);
    EXPECT(me->build_sel_hi[1] == 5);
    io.breaks++;
    draft_steps(&io, 1);
    EXPECT(me->build_sel_hi[1] == 4);
    io.build_tool = DRAW_FOOT;
    io.places += 3; /* never above the top */
    draft_steps(&io, 1);
    EXPECT(me->build_sel_lo[1] == 4);
    io.breaks++;
    draft_steps(&io, 1);
    EXPECT(me->build_sel_lo[1] == 3);
    /* Copied: the world's stone, and air over it (what the draft has is elsewhere). */
    io.build_asks = BUILD_ASK_CONFIRM;
    draft_steps(&io, 1);
    io.build_asks = 0;
    draft_steps(&io, 1);
    {
        const Plan* c = &draft_of(me)->copy;
        EXPECT(me->build_said == BUILD_SAID_COPIED && c->sx == 3 && c->sy == 2 && c->sz == 2);
        EXPECT(plan_at(c, 0, 0, 0)->block == STONE && plan_at(c, 0, 1, 0)->block == AIR);
    }
    /* Turned a quarter: its size across x and z swaps. */
    io.build_asks = BUILD_ASK_TURN;
    draft_steps(&io, 1);
    io.build_asks = 0;
    draft_steps(&io, 1);
    EXPECT(draft_of(me)->copy.sx == 2 && draft_of(me)->copy.sz == 3);

    /* The notebook: kept under a name, named anew, taken out, thrown away. */
    reset_plans();
    draft_of(me)->placed = -1; /* the draft's plan went with the rest */
    EXPECT(build_notebook_said(me, "sCasa") && me->build_said == BUILD_SAID_SAVED);
    Notebook* nb = notebook_of(me->id, 0);
    EXPECT(nb && nb->count == 1);
    Plan p = {0};
    EXPECT(notebook_plan(me->id, 0, &p) && !strcmp(p.name, "Casa") && p.sx == 2 && p.sz == 3);
    EXPECT(build_notebook_said(me, "n0:Torre de pedra") && notebook_plan(me->id, 0, &p) && !strcmp(p.name, "Torre de pedra"));
    plan_clear(&draft_of(me)->copy);
    EXPECT(build_notebook_said(me, "u0") && draft_of(me)->copy.sx == 2 && me->build_said == BUILD_SAID_TAKEN);
    EXPECT(!build_notebook_said(me, "u5") && !build_notebook_said(me, "x") && !build_notebook_said(me, NULL));
    EXPECT(build_notebook_said(me, "d0") && !notebook_of(me->id, 0));
    plan_clear(&p);
    io.build_asks = BUILD_ASK_TOGGLE;
    draft_steps(&io, 1);
    io.build_asks = 0;
    draft_steps(&io, 1);
    EXPECT(!me->build);

    /* Creative: pasting goes into the world, a few blocks a step; undoing takes it back. */
    creative = 1;
    reset_plans();
    io.build_asks = BUILD_ASK_TOGGLE;
    draft_steps(&io, 1);
    io.build_asks = 0;
    EXPECT(me->build && draft_of(me)->creative);
    for (int x = 10; x < 30; x++)
        for (int z = 10; z < 30; z++) set_block(x, 4, z, BRICKS); /* a slab of 20 x 20 to copy */
    io.build_tool = DRAW_SELECT;
    draft_look_down(&io, 10.5f, 8.5f, 10.5f);
    io.places++;
    draft_steps(&io, 1);
    draft_look_down(&io, 29.5f, 8.5f, 29.5f);
    io.places++;
    draft_steps(&io, 1);
    io.build_asks = BUILD_ASK_CONFIRM;
    draft_steps(&io, 1);
    io.build_asks = 0;
    EXPECT(draft_of(me)->copy.sx == 20 && draft_of(me)->copy.sy == 1);
    io.build_tool = DRAW_PASTE;
    draft_look_down(&io, 40.5f, 8.5f, 40.5f); /* its middle where the finger points, its foot on the floor */
    draft_steps(&io, 1);
    EXPECT(me->build_ghost && me->build_ghost_at[0] == 30 && me->build_ghost_at[1] == 4 && me->build_ghost_at[2] == 30 &&
           me->build_ghost_size[0] == 20);
    io.places++;
    draft_steps(&io, 1);
    EXPECT(me->build_busy && block_at(31, 4, 30) == BRICKS && block_at(49, 4, 49) == AIR); /* 256 the first step: not all */
    EXPECT(block_at(30, 4, 30) == LAMPPOST); /* someone's: the tools leave it */
    said = me->build_said_n;
    io.build_asks = BUILD_ASK_UNDO; /* undo waits */
    draft_steps(&io, 1);
    io.build_asks = 0;
    EXPECT(me->build_said == BUILD_SAID_BUSY && me->build_said_n == said + 1);
    draft_steps(&io, 2);
    EXPECT(!me->build_busy && block_at(49, 4, 49) == BRICKS && block_at(31, 4, 30) == BRICKS);
    io.build_asks = BUILD_ASK_UNDO;
    draft_steps(&io, 1);
    io.build_asks = 0;
    draft_steps(&io, 3);
    EXPECT(!me->build_busy && block_at(31, 4, 30) == AIR && block_at(49, 4, 49) == AIR && block_at(29, 4, 29) == BRICKS && me->build_redos == 1);
    io.build_asks = BUILD_ASK_TOGGLE;
    draft_steps(&io, 1);
    io.build_asks = 0;
    EXPECT(!me->build && !draft_of(me)->on);

    creative = 0;
    set_block(30, 4, 30, AIR); /* the Lamp-post goes, its sanctuary with it */
    reset_plans();
    reset_drafting();
    me->io = io_before;
}

/* The build mode played together: a client's asks
 * reach its host in its input (io_app), the host opens the mode for that
 * player only in a safe zone, and what the mode changes asks the land. */
static void test_build_together(void) {
    current = "the build mode played together";
    static Game gm;
    static SharedIo io_h, io_b, from, there;
    flat_world(3);
    night_limit = 0;
    creature_count = 0;
    for (int i = 0; i < MAX_NIGHT; i++) night[i].alive = 0;
    memset(&io_h, 0, sizeof io_h);
    memset(&io_b, 0, sizeof io_b);
    creative = 0;
    shared_world = 1;
    game_init(&gm);
    reset_known_players();
    reset_land();
    game_share(&gm);
    Seat* h = game_join(&gm, 99, "Hugo", &io_h);
    Seat* b = game_join(&gm, 22, "Bia", &io_b);
    EXPECT(h && b);
    if (!h || !b) return;
    land_host_seat = h;
    h->body = (Player){20.5f, 4, 20.5f, 0, 0, 0, 0};
    b->body = (Player){5.5f, 4, 5.5f, 0, 0, 0, 0}; /* far from the Light's clearing and from the Lamp-post to come */
    h->grab_by = b->grab_by = -1;
    h->wake_in = b->wake_in = 0;
    h->inventory[DRAFT_BOARD] = b->inventory[DRAFT_BOARD] = 1; /* what opens the mode (build.c) */

    /* Its eight bytes go in a client's input, and come out at the host as they were. */
    for (size_t at = offsetof(SharedIo, build_asks); at < offsetof(SharedIo, build_touch_y) + 2; at++)
        EXPECT(io_in(io_app, sizeof io_app / sizeof io_app[0], at) && !io_in(io_local, sizeof io_local / sizeof io_local[0], at));
    memset(&from, 0, sizeof from);
    memset(&there, 0, sizeof there);
    from.build_asks = BUILD_ASK_TOGGLE | BUILD_ASK_TURN;
    from.build_tool = 3;
    from.build_zoom = -7;
    from.build_touch_x = 640, from.build_touch_y = 360;
    static uint8_t packed[IO_SIZE];
    io_app_pack(&from, packed);
    io_app_unpack(&there, packed);
    net_take_input(&io_b, &there);
    EXPECT(io_b.build_asks == (BUILD_ASK_TOGGLE | BUILD_ASK_TURN) && io_b.build_tool == 3 && io_b.build_zoom == -7 &&
           io_b.build_touch_x == 640 && io_b.build_touch_y == 360);
    /* ...and a client keeps its own: the host's copy does not overwrite them. */
    static SharedIo mine;
    memset(&mine, 0, sizeof mine);
    mine.build_asks = BUILD_ASK_UNDO;
    there.build_asks = 0;
    net_take_output(&mine, (const uint8_t*)&there);
    EXPECT(mine.build_asks == BUILD_ASK_UNDO);

    /* Out of a safe zone, the host does not open it for her: it says so. */
    game_step_all(&gm, 1 / 60.0f);
    EXPECT(!b->build && b->build_refusals == 1);
    io_b.build_asks = 0;
    game_step_all(&gm, 1 / 60.0f);

    /* A Lamp-post's sanctuary is a zone: there it opens, for her alone. */
    game_at(&gm, 0);
    set_block(30, 4, 30, LAMPPOST);
    b->body = (Player){26.5f, 4, 26.5f, 0, 0, 0, 0};
    io_b.build_asks = BUILD_ASK_TOGGLE;
    game_step_all(&gm, 1 / 60.0f);
    EXPECT(b->build && b->build_zone == ZONE_ROUND && !h->build);
    io_b.build_asks = 0;
    game_step_all(&gm, 1 / 60.0f);

    /* What the mode changes asks the land: Hugo claimed round himself; his
     * land is not hers to build in, free land in the zone is, and nothing
     * outside the zone is. */
    EXPECT(land_command(h, "/terreno novo 4", 0, 0) && land_claim_at(20, 20) >= 0);
    game_for(&gm, b);
    EXPECT(!build_may(20, 4, 20, LAND_BUILD) && !build_may(18, 1, 22, LAND_BREAK));
    EXPECT(build_may(28, 4, 28, LAND_BUILD) && build_may(28, 4, 28, LAND_BREAK));
    EXPECT(!build_may(50, 4, 50, LAND_BUILD)); /* outside the zone */
    EXPECT(land_command(h, "/terreno amigo Bia", 0, 0));
    EXPECT(build_may(20, 4, 20, LAND_BUILD));
    /* Out of the mode, nothing through it. */
    io_b.build_asks = BUILD_ASK_TOGGLE;
    game_step_all(&gm, 1 / 60.0f);
    io_b.build_asks = 0;
    game_for(&gm, b);
    EXPECT(!b->build && !build_may(28, 4, 28, LAND_BUILD));
    set_block(30, 4, 30, AIR);
    land_host_seat = NULL;
    shared_world = 0;
    reset_land();
    reset_known_players();
    game_init(&gm);
    flat_world(3);
}

/* The build mode's plans played together: a joined player's notebook is theirs, kept in their
 * own game. Keeping the copy brings it from the host as data; a plan used
 * goes to the host as data, checked, one a step; whoever hosts may let only
 * their group paste; and the plans put in the world go to those near,
 * checked at the client and kept only in memory. */
static int plans_heard(NetConn* peer, int want, uint8_t* out, size_t room, size_t* got, int most) {
    int found = 0, type;
    const uint8_t* payload;
    size_t n;
    for (int wait = 0; wait < 50 && found < most; wait++) {
        conn_fill(peer);
        while (conn_next(peer, &type, &payload, &n))
            if (type == want && found < most && n <= room) {
                memcpy(out + (size_t)found * room, payload, n);
                got[found++] = n;
            }
        if (found < most) net_wait(peer->sock, 0, 5);
    }
    return found;
}

static void test_plans_together(void) {
    current = "the build mode's plans played together";
    static Game gm;
    static SharedIo io_h;
    int sv[2];
    EXPECT(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
    flat_world(3);
    night_limit = 0;
    creature_count = 0;
    for (int i = 0; i < MAX_NIGHT; i++) night[i].alive = 0;
    memset(&io_h, 0, sizeof io_h);
    creative = 0;
    shared_world = 1;
    game_init(&gm);
    reset_known_players();
    reset_land();
    reset_plans();
    reset_drafting();
    game_share(&gm);
    world_chunks = 16; /* room for a plan far from her */
    EXPECT(net_host_start(&gm, 0));
    Seat* h = game_join(&gm, 99, "Hugo", &io_h);
    NetClient* c = &host.clients[0];
    static NetConn peer;
    conn_open(&c->conn, sv[0]);
    conn_open(&peer, sv[1]);
    c->io.magic = IO_MAGIC;
    c->seat = game_join(&gm, 22, "Bia", &c->io);
    c->sent = calloc(1, net_state_size);
    Seat* b = c->seat;
    EXPECT(h && b && c->sent);
    if (!h || !b || !c->sent) return;
    c->dim = b->dim;
    c->born = dims[c->dim].born;
    memset(c->has, 1, sizeof c->has); /* it has its chunks: only the rest goes */
    land_host_seat = h;
    h->body = (Player){20.5f, 4, 20.5f, 0, 0, 0, 0};
    b->body = (Player){26.5f, 4, 26.5f, 0, 0, 0, 0};
    h->grab_by = b->grab_by = -1;
    h->wake_in = b->wake_in = 0;
    b->inventory[DRAFT_BOARD] = 1;
    game_at(&gm, 0);
    set_block(30, 4, 30, LAMPPOST);
    c->io.build_asks = BUILD_ASK_TOGGLE;
    game_step_all(&gm, 1 / 60.0f);
    c->io.build_asks = 0;
    game_step_all(&gm, 1 / 60.0f);
    EXPECT(b->build);
    Plan two = {0};
    EXPECT(plan_begin(&two, 2, 1, 1, "") && plan_push(&two, STONE, 0, PLAN_NO_CARVING, 2));
    static uint8_t two_bytes[256];
    size_t two_n = plan_encode(&two, NULL);
    EXPECT(two_n <= sizeof two_bytes);
    plan_encode(&two, two_bytes);
    EXPECT(plan_decode(two_bytes, two_n, &draft_of(b)->copy)); /* her copy, of its own */
    game_step_all(&gm, 1 / 60.0f);
    /* Her copy is the host's: its size goes in her seat, for her screen. */
    EXPECT(b->build_copy_size[0] == 2 && b->build_copy_size[1] == 1 && b->build_copy_size[2] == 1);
    {
        Seat odd = *b;
        odd.build_copy_size[0] = PLAN_SIDE_MOST + 1, odd.build_copy_size[1] = -3;
        mend_seat(&odd);
        EXPECT(odd.build_copy_size[0] == 0 && odd.build_copy_size[1] == 0 && odd.build_copy_size[2] == 1);
    }

    /* Keeping it: the host keeps nothing of hers, and sends it to her as data. */
    static uint8_t kept[PLAN_BYTES_MOST];
    size_t kept_n[1] = {0};
    EXPECT(host_say(b, b->name, SAY_PLAN, "sCasa") && !notebook_of(b->id, 0));
    conn_flush(&c->conn);
    EXPECT(plans_heard(&peer, MSG_PLAN_KEEP, kept, sizeof kept, kept_n, 1) == 1);
    EXPECT(!host_say(b, b->name, SAY_PLAN, "d0") && !host_say(b, b->name, SAY_PLAN, "u0")); /* hers to do, in her game */
    /* Her game keeps it in her notebook, and says so; what is not a plan, it does not. */
    Seat* was = me;
    me = b;
    int said_n, said = build_said_shown(&said_n);
    EXPECT(net_plan_keep_take(kept, kept_n[0]) && notebook_of(b->id, 0) && notebook_of(b->id, 0)->count == 1);
    Plan back = {0};
    EXPECT(notebook_plan(b->id, 0, &back) && !strcmp(back.name, "Casa") && back.sx == 2);
    plan_clear(&back);
    int n2;
    EXPECT(build_said_shown(&n2) == BUILD_SAID_SAVED && n2 == said_n + 1 && said != BUILD_SAID_SAVED);
    static uint8_t junk[64];
    memset(junk, 0x5A, sizeof junk);
    EXPECT(!net_plan_keep_take(junk, sizeof junk) && !net_plan_keep_take(kept, 0) && notebook_of(b->id, 0)->count == 1);
    EXPECT(!net_plan_keep_take(kept, PLAN_BYTES_MOST + 1));
    for (int i = 1; i < PLANS_EACH; i++) notebook_keep(b->id, kept, kept_n[0]);
    EXPECT(net_plan_keep_take(kept, kept_n[0]) && build_said_shown(&n2) == BUILD_SAID_FULL);
    /* The host's notice comes after: it is the one shown. */
    b->build_said = BUILD_SAID_COPIED, b->build_said_n++;
    EXPECT(build_said_shown(&n2) == BUILD_SAID_COPIED);
    /* Thrown out here: her game says so, and her seat is still the host's. */
    int host_said_n = b->build_said_n;
    net_plan_said("d1");
    EXPECT(notebook_of(b->id, 0)->count == PLANS_EACH - 1 && build_said_shown(&n2) == BUILD_SAID_DROPPED && b->build_said_n == host_said_n);
    me = was;
    reset_plans(); /* her notebook was here only as her game would have it */

    /* Using it: the host takes it as her copy, once a step, only in the mode. */
    plan_clear(&draft_of(b)->copy);
    host_plan_use(c, kept, kept_n[0]);
    EXPECT(draft_of(b)->copy.sx == 2 && !strcmp(draft_of(b)->copy.name, "Casa") && b->build_said == BUILD_SAID_TAKEN);
    plan_clear(&draft_of(b)->copy);
    host_plan_use(c, kept, kept_n[0]);
    EXPECT(!draft_of(b)->copy.sx); /* a second in the same step */
    host.steps++;
    host_plan_use(c, junk, sizeof junk);
    EXPECT(!draft_of(b)->copy.sx && c->conn.open);
    host.steps++;
    b->build = 0;
    host_plan_use(c, kept, kept_n[0]);
    EXPECT(!draft_of(b)->copy.sx);
    b->build = 1;
    host.steps++;
    host_plan_use(c, kept, kept_n[0]);
    EXPECT(draft_of(b)->copy.sx == 2);

    /* Whoever hosts may let only their group paste; the save keeps it. */
    EXPECT(land_lets_paste(b) && land_lets_paste(h));
    EXPECT(land_command(h, "/limite colar grupo", 0, 0) && land_config.paste == LAND_PASTE_GROUP);
    EXPECT(!land_lets_paste(b) && land_lets_paste(h));
    b->group = h->group = (int)(h - seats) + 1;
    EXPECT(land_lets_paste(b));
    b->group = h->group = 0;
    {
        size_t size = land_encode(NULL);
        uint8_t* bytes = malloc(size);
        EXPECT(bytes);
        if (bytes) {
            land_encode(bytes);
            reset_land();
            EXPECT(land_decode(bytes, size) && land_config.paste == LAND_PASTE_GROUP);
            free(bytes);
        }
        land_host_seat = h;
    }
    EXPECT(land_command(h, "/limite colar todos", 0, 0) && land_config.paste == LAND_PASTE_ALL && land_lets_paste(b));
    shared_world = 0;
    land_config.paste = LAND_PASTE_GROUP;
    EXPECT(land_lets_paste(b)); /* alone, always */
    shared_world = 1;
    land_config.paste = LAND_PASTE_ALL;

    /* The plans put in the world: those near her go, one with its bytes a
     * step, marked hers or not; a far one does not; one taken away is told gone. */
    game_at(&gm, 0);
    int near_h = plan_place(h->id, &two, 28, 5, 28), near_b = plan_place(b->id, &two, 24, 5, 24), far = plan_place(h->id, &two, 240, 5, 240);
    EXPECT(near_h >= 0 && near_b >= 0 && far >= 0);
    static uint8_t placed_msgs[4][sizeof(NetPlaced) + 4096];
    size_t placed_n[4] = {0};
    net_host_send(&gm);
    EXPECT(plans_heard(&peer, MSG_PLACED, placed_msgs[0], sizeof placed_msgs[0], placed_n, 1) == 1);
    net_host_send(&gm);
    EXPECT(plans_heard(&peer, MSG_PLACED, placed_msgs[1], sizeof placed_msgs[0], placed_n + 1, 1) == 1);
    net_host_send(&gm);
    EXPECT(plans_heard(&peer, MSG_PLACED, placed_msgs[2], sizeof placed_msgs[0], placed_n + 2, 1) == 0); /* not the far one */
    NetPlaced ph[2];
    memcpy(&ph[0], placed_msgs[0], sizeof ph[0]);
    memcpy(&ph[1], placed_msgs[1], sizeof ph[1]);
    EXPECT(((ph[0].slot == near_h && !ph[0].mine && ph[1].slot == near_b && ph[1].mine) ||
            (ph[0].slot == near_b && ph[0].mine && ph[1].slot == near_h && !ph[1].mine)) &&
           ph[0].size == placed_n[0] - sizeof(NetPlaced) && c->placed_told[far] == 0);
    plan_unplace(near_h);
    net_host_send(&gm);
    EXPECT(plans_heard(&peer, MSG_PLACED, placed_msgs[2], sizeof placed_msgs[0], placed_n + 2, 1) == 1 &&
           placed_n[2] == sizeof(NetPlaced) && !c->placed_told[near_h]);
    /* Drawn again at once: told again only after a moment. */
    uint32_t told = c->placed_told[near_b];
    placed_turn[near_b]++;
    net_host_send(&gm);
    EXPECT(c->placed_told[near_b] == told);
    for (int i = 0; i < NET_PLACED_EVERY; i++) net_host_send(&gm);
    EXPECT(c->placed_told[near_b] == placed_turn[near_b]);
    /* Back in her game (only memory): kept as told, checked. */
    reset_plans();
    me = b;
    int slot0 = ph[0].slot;
    EXPECT(net_placed_take(placed_msgs[0], placed_n[0]) && placed[slot0].plan && placed[slot0].x == ph[0].x &&
           (placed[slot0].owner == b->id) == (ph[0].mine != 0));
    EXPECT(net_placed_take(placed_msgs[2], placed_n[2]) && !placed[near_h].plan);
    NetPlaced odd = ph[1];
    uint8_t msg[sizeof(NetPlaced) + 4096];
    memcpy(msg, placed_msgs[1], placed_n[1]);
    odd.slot = PLACED_MOST;
    memcpy(msg, &odd, sizeof odd);
    EXPECT(!net_placed_take(msg, placed_n[1])); /* no such slot */
    odd = ph[1], odd.size += 1;
    memcpy(msg, &odd, sizeof odd);
    EXPECT(!net_placed_take(msg, placed_n[1])); /* a size that does not add up */
    odd = ph[1], odd.x = WX - 1;
    memcpy(msg, &odd, sizeof odd);
    EXPECT(!net_placed_take(msg, placed_n[1]) && !placed[odd.slot].plan); /* out of the world */
    odd = ph[1];
    memcpy(msg, &odd, sizeof odd);
    memset(msg + sizeof odd, 0x5A, 8);
    EXPECT(!net_placed_take(msg, placed_n[1]) && !placed[odd.slot].plan); /* not a plan */
    EXPECT(!net_placed_take(msg, 3));
    net_placed_forget();
    for (int i = 0; i < PLACED_MOST; i++) EXPECT(!placed[i].plan);
    me = was;

    plan_clear(&two);
    net_host_stop(&gm);
    conn_close(&peer);
    set_block(30, 4, 30, AIR);
    land_host_seat = NULL;
    shared_world = 0;
    reset_land();
    reset_plans();
    reset_drafting();
    reset_known_players();
    game_init(&gm);
    flat_world(3);
}

/* A plan given to another player, only if they take it: the host keeps
 * the offer, shows it in the other's seat, and on taking sends it to
 * their own notebook (a joined player's, as data; the host's own, here);
 * refused, unanswered for a minute, or to someone gone, it goes; one at a
 * time for each; the giver is told each way. Also from the chat line. */
static void test_plan_give(void) {
    current = "a plan given to another player";
    static Game gm;
    static SharedIo io_h;
    int sv[2];
    EXPECT(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
    flat_world(3);
    night_limit = 0;
    creature_count = 0;
    memset(&io_h, 0, sizeof io_h);
    creative = 0;
    shared_world = 1;
    game_init(&gm);
    reset_known_players();
    reset_land();
    reset_plans();
    reset_drafting();
    game_share(&gm);
    EXPECT(net_host_start(&gm, 0));
    Seat* h = game_join(&gm, 99, "Hugo", &io_h);
    NetClient* c = &host.clients[0];
    static NetConn peer;
    conn_open(&c->conn, sv[0]);
    conn_open(&peer, sv[1]);
    c->io.magic = IO_MAGIC;
    c->seat = game_join(&gm, 22, "Bia", &c->io);
    c->sent = calloc(1, net_state_size);
    Seat* b = c->seat;
    EXPECT(h && b && c->sent);
    if (!h || !b || !c->sent) return;
    host.local = h;
    land_host_seat = h;
    h->body = (Player){10.5f, 4, 10.5f, 0, 0, 0, 0};
    b->body = (Player){13.5f, 4, 10.5f, 0, 0, 0, 0}; /* near: a plan is handed over */
    Plan two = {0};
    EXPECT(plan_begin(&two, 2, 1, 3, "Casa") && plan_push(&two, STONE, 0, PLAN_NO_CARVING, 6));
    static uint8_t bytes[256];
    size_t n = plan_encode(&two, NULL);
    EXPECT(n <= sizeof bytes);
    plan_encode(&two, bytes);
    EXPECT(notebook_keep(99, bytes, n) == 0);
    int hseat = (int)(h - seats) + 1, bseat = (int)(b - seats) + 1;

    /* Too far to hand it over: not offered. */
    b->body.x = 30.5f;
    EXPECT(!host_say(h, h->name, SAY_PLAN, "g0:Bia") && h->build_said == BUILD_SAID_OFFER_FAR && !b->plan_offer_from);
    b->body.x = 13.5f;
    /* Hugo offers it to Bia: it waits in her seat; he is told. */
    EXPECT(host_say(h, h->name, SAY_PLAN, "g0:Bia") && b->plan_offer_from == hseat && !strcmp(b->plan_offer_name, "Casa") &&
           b->plan_offer_size[0] == 2 && b->plan_offer_size[1] == 1 && b->plan_offer_size[2] == 3 && h->build_said == BUILD_SAID_OFFERED);
    EXPECT(!host_say(h, h->name, SAY_PLAN, "g0:Bia") && h->build_said == BUILD_SAID_OFFER_BUSY); /* one at a time */
    EXPECT(!host_say(h, h->name, SAY_PLAN, "g0:Ninguem") && h->build_said == BUILD_SAID_OFFER_NONE);
    EXPECT(!host_say(h, h->name, SAY_PLAN, "g0:Hugo") && h->build_said == BUILD_SAID_OFFER_NONE);
    EXPECT(!host_say(h, h->name, SAY_PLAN, "g5:Bia")); /* no such plan */
    {
        Seat odd = *b;
        odd.plan_offer_from = MAX_PLAYERS + 5, odd.plan_offer_size[1] = -2;
        memset(odd.plan_offer_name, 'x', sizeof odd.plan_offer_name);
        mend_seat(&odd);
        EXPECT(odd.plan_offer_from == 0 && odd.plan_offer_size[1] == 0 && !odd.plan_offer_name[sizeof odd.plan_offer_name - 1]);
    }
    /* She takes it: it goes to her as data, for her own notebook; he is told. */
    EXPECT(host_say(b, b->name, SAY_PLAN, "a") && !b->plan_offer_from && h->build_said == BUILD_SAID_GIVEN);
    conn_flush(&c->conn);
    static uint8_t got[PLAN_BYTES_MOST];
    size_t got_n[1] = {0};
    EXPECT(plans_heard(&peer, MSG_PLAN_KEEP, got, sizeof got, got_n, 1) == 1 && got_n[0] == n && !memcmp(got, bytes, n));
    EXPECT(!host_say(b, b->name, SAY_PLAN, "a")); /* none waits now */
    {
        Seat* was = me;
        me = b;
        EXPECT(net_plan_keep_take(got, got_n[0]) && notebook_of(22, 0) && notebook_of(22, 0)->count == 1);
        me = was;
    }
    /* Gone far before taking it: it does not arrive, the offer ends, both are told. */
    EXPECT(host_say(h, h->name, SAY_PLAN, "g0:Bia"));
    b->body.x = 30.5f;
    EXPECT(host_say(b, b->name, SAY_PLAN, "a") && !b->plan_offer_from && b->build_said == BUILD_SAID_OFFER_FAR &&
           h->build_said == BUILD_SAID_OFFER_FAR);
    b->body.x = 13.5f;
    conn_flush(&c->conn);
    EXPECT(plans_heard(&peer, MSG_PLAN_KEEP, got, sizeof got, got_n, 1) == 0);
    /* Refused: nothing goes; unanswered for a minute: refused too. */
    EXPECT(host_say(h, h->name, SAY_PLAN, "g0:Bia"));
    EXPECT(host_say(b, b->name, SAY_PLAN, "r") && !b->plan_offer_from && h->build_said == BUILD_SAID_REFUSED);
    conn_flush(&c->conn);
    EXPECT(plans_heard(&peer, MSG_PLAN_KEEP, got, sizeof got, got_n, 1) == 0);
    EXPECT(host_say(h, h->name, SAY_PLAN, "g0:Bia"));
    host.steps += NET_PLAN_OFFER_STEPS - 1;
    host_plan_offers_step();
    EXPECT(b->plan_offer_from == hseat);
    host.steps += 2;
    host_plan_offers_step();
    EXPECT(!b->plan_offer_from && h->build_said == BUILD_SAID_REFUSED);

    /* Bia (joined) gives hers to Hugo, the host's own: kept here when he takes it. */
    static uint8_t msg[sizeof(NetPlanGive) + 256];
    NetPlanGive g;
    memset(&g, 0, sizeof g);
    snprintf(g.to, sizeof g.to, "Hugo");
    memcpy(msg, &g, sizeof g);
    memcpy(msg + sizeof g, bytes, n);
    host.steps++;
    host_plan_give(c, msg, sizeof g + n);
    EXPECT(h->plan_offer_from == bseat && b->build_said == BUILD_SAID_OFFERED);
    EXPECT(host_say(h, h->name, SAY_PLAN, "a") && notebook_of(99, 0)->count == 2 && h->build_said == BUILD_SAID_SAVED &&
           b->build_said == BUILD_SAID_GIVEN);
    /* What is not a plan is not offered, and one a step. */
    memset(msg + sizeof g, 0x5A, 16);
    host.steps++;
    host_plan_give(c, msg, sizeof g + 16);
    EXPECT(!h->plan_offer_from && c->conn.open);
    memcpy(msg + sizeof g, bytes, n);
    host_plan_give(c, msg, sizeof g + n); /* the same step */
    EXPECT(!h->plan_offer_from);
    host.steps++;
    host_plan_give(c, msg, sizeof g); /* no plan at all */
    EXPECT(!h->plan_offer_from);
    /* To someone who leaves: it goes with them. */
    EXPECT(host_say(h, h->name, SAY_PLAN, "g0:Bia") && b->plan_offer_from);
    b->used = 0;
    host_plan_offers_step();
    b->used = 1;
    EXPECT(!b->plan_offer_from && !plan_offers[bseat - 1].data);

    /* From the chat line (the PC): /dar n quem, /aceitar, /recusar. */
    me = h;
    chat_send(SAY_TEXT, "/dar 1 Bia");
    EXPECT(b->plan_offer_from == hseat);
    EXPECT(plan_chat_command("/give 1 Bia") && h->build_said == BUILD_SAID_OFFER_BUSY);
    EXPECT(plan_chat_command("/dar") && h->build_said == BUILD_SAID_OFFER_NONE);
    EXPECT(!plan_chat_command("/terreno") && !plan_chat_command("dar 1 Bia"));
    me = b;
    host_say(b, b->name, SAY_PLAN, "r");
    me = h;
    EXPECT(!b->plan_offer_from);

    plan_clear(&two);
    host.local = NULL;
    land_host_seat = NULL;
    net_host_stop(&gm);
    conn_close(&peer);
    shared_world = 0;
    reset_land();
    reset_plans();
    reset_drafting();
    reset_known_players();
    game_init(&gm);
    flat_world(3);
}


/* Voices between players (net.c, MSG_VOICE_SAY and MSG_VOICE_SAID): a
 * say crosses as words and their tune, cleaned at the host, only to those
 * near enough to hear it, and checked again where it is heard. */
static void test_voices_together(void) {
    current = "voices between players";
    static Game gm;
    static SharedIo io_h;
    int sv[2];
    EXPECT(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
    flat_world(3);
    memset(&io_h, 0, sizeof io_h);
    memset(&voice_in, 0, sizeof voice_in);
    shared_world = 1;
    game_init(&gm);
    reset_known_players();
    game_share(&gm);
    EXPECT(net_host_start(&gm, 0));
    Seat* h = game_join(&gm, 99, "Hugo", &io_h);
    NetClient* c = &host.clients[0];
    static NetConn peer;
    conn_open(&c->conn, sv[0]);
    conn_open(&peer, sv[1]);
    c->io.magic = IO_MAGIC;
    c->seat = game_join(&gm, 22, "Bia", &c->io);
    c->sent = calloc(1, net_state_size);
    Seat* b = c->seat;
    EXPECT(h && b && c->sent);
    if (!h || !b || !c->sent) return;
    host.local = h;
    h->body = (Player){20.5f, 4, 20.5f, 0, 0, 0, 0};
    b->body = (Player){26.5f, 4, 20.5f, 0, 0, 0, 0}; /* 6 blocks away: heard whole */

    VoiceSaid say;
    memset(&say, 0, sizeof say);
    snprintf(say.text, sizeof say.text, "oi tudo");
    say.words = 2;
    say.tone[0] = (VoiceTone){0, 0, 0, 30, 10};
    say.tone[1] = (VoiceTone){12, 16, -6, 40, 0};
    say.voice = 'f';
    EXPECT(voice_said_fits(&say));

    /* Bia says it: Hugo, the host's own player, hears it whole; she is not sent her own. */
    uint8_t got[VOICE_PLAYER_BYTES];
    host_voice_say(c, (const uint8_t*)&say);
    EXPECT(voice_player_take(got) && got[0] == 100 && !memcmp(got + 1, &say, sizeof say));
    conn_flush(&c->conn);
    uint8_t msg[sizeof(NetVoiceSaid)];
    size_t msg_n[1];
    EXPECT(plans_heard(&peer, MSG_VOICE_SAID, msg, sizeof msg, msg_n, 1) == 0);

    /* Hugo says it: Bia is sent it, with who and how far; there it is heard. */
    VoiceSaid mine = say;
    net_voice_say(&mine);
    conn_flush(&c->conn);
    EXPECT(plans_heard(&peer, MSG_VOICE_SAID, msg, sizeof msg, msg_n, 1) == 1 && msg_n[0] == sizeof(NetVoiceSaid));
    NetVoiceSaid v;
    memcpy(&v, msg, sizeof v);
    EXPECT(v.seat == (uint16_t)(h - seats) && v.decimetres == 60 && !memcmp(&v.said, &say, sizeof say));
    EXPECT(!voice_player_take(got)); /* (the host does not hear itself) */
    EXPECT(net_voice_heard(&v) && voice_player_take(got) && got[0] == 100);

    /* Too far, or in another place: not sent. */
    b->body.x = 20.5f + VOICE_PLAYERS_FAR + 2;
    mine = say;
    host_voice_said(h, &mine);
    conn_flush(&c->conn);
    EXPECT(plans_heard(&peer, MSG_VOICE_SAID, msg, sizeof msg, msg_n, 1) == 0);
    b->body.x = 26.5f;

    /* The host cleans what it relays: a control character goes, the tune stays. */
    mine = say;
    mine.text[2] = '\n';
    host_voice_said(h, &mine);
    conn_flush(&c->conn);
    EXPECT(plans_heard(&peer, MSG_VOICE_SAID, msg, sizeof msg, msg_n, 1) == 1);
    memcpy(&v, msg, sizeof v);
    EXPECT(!memchr(v.said.text, '\n', sizeof v.said.text) && v.said.words <= 2);

    /* A client trusts nothing: a seat past the seats, a distance past
     * hearing, a tune out of its limits (heard as plain words), a text
     * with no end. An honest host's says pass untouched (above). */
    NetVoiceSaid bad;
    memset(&bad, 0, sizeof bad);
    bad.said = say;
    bad.seat = MAX_PLAYERS;
    EXPECT(!net_voice_heard(&bad));
    bad.seat = 0, bad.decimetres = (uint16_t)(VOICE_PLAYERS_FAR * 10 + 10);
    EXPECT(!net_voice_heard(&bad));
    bad.decimetres = 0, bad.said.tone[1].length = 0;
    EXPECT(net_voice_heard(&bad) && voice_player_take(got));
    memcpy(&bad.said, got + 1, sizeof bad.said);
    EXPECT(bad.said.words == 0 && !strcmp(bad.said.text, "oi tudo") && bad.said.voice == 'f');
    memset(bad.said.text, 'a', sizeof bad.said.text);
    bad.said.words = 0;
    EXPECT(net_voice_heard(&bad) && voice_player_take(got) && got[1 + offsetof(VoiceSaid, text) + sizeof bad.said.text - 1] == 0);

    /* As many as the chat lets a player write, no more. */
    int heard = 0;
    for (int k = 0; k < 3 * CHAT_BURST; k++) {
        VoiceSaid again = say;
        host_voice_say(c, (const uint8_t*)&again);
        while (voice_player_take(got)) heard++;
    }
    EXPECT(heard >= 1 && heard <= CHAT_BURST + 1);

    host.local = NULL;
    net_host_stop(&gm);
    conn_close(&peer);
    memset(&voice_in, 0, sizeof voice_in);
    shared_world = 0;
    reset_known_players();
    game_init(&gm);
    flat_world(3);
}

/* Land (land.c): who owns what, as a server keeps it. A player claims,
 * another may not change anything there; friends, realms, an office that
 * changes hands, a concession inside, law instead of a lock, the limits,
 * an owner who does not come back, and the save. */
static int land_heard = -1, land_heard_n;
static char land_heard_a[64];
static void land_hear(Seat* to, int said, const char* a, const char* b, int n) {
    (void)to;
    (void)b;
    land_heard = said;
    land_heard_n = n;
    snprintf(land_heard_a, sizeof land_heard_a, "%s", a);
}
#define LAND_SAYS(seat, text, what) do { land_heard = -1; EXPECT(land_command(seat, text, 0, 0) && land_heard == (what)); } while (0)

static void test_land(void) {
    current = "land";
    static Game gm;
    static SharedIo io_h, io_a, io_b, io_c;
    flat_world(3);
    night_limit = 0;
    creature_count = 0;
    for (int i = 0; i < MAX_NIGHT; i++) night[i].alive = 0;
    memset(&io_h, 0, sizeof io_h);
    memset(&io_a, 0, sizeof io_a);
    memset(&io_b, 0, sizeof io_b);
    memset(&io_c, 0, sizeof io_c);
    shared_world = 1;
    game_init(&gm);
    reset_chests();
    reset_drops();
    reset_known_players();
    reset_land();
    game_share(&gm);
    gm.spawn_x = 32.5f; gm.spawn_y = 4; gm.spawn_z = 32.5f;
    Seat* h = game_join(&gm, 99, "Hugo", &io_h); /* the first is whoever hosts */
    Seat* a = game_join(&gm, 11, "Ana", &io_a);
    Seat* b = game_join(&gm, 22, "Bia", &io_b);
    Seat* c = game_join(&gm, 33, "Caio", &io_c);
    EXPECT(h && a && b && c && owner_id == 99);
    if (!h || !a || !b || !c) return;
    land_tell = land_hear;
    land_host_seat = h; /* Hugo hosts from his own game */
    a->body = (Player){20.5f, 4, 20.5f, 0, 0, 0, 0};
    b->body = (Player){22.5f, 4, 22.5f, 0, 0, 0, 0};
    c->body = (Player){50.5f, 4, 50.5f, 0, 0, 0, 0};

    /* Free land: anyone may; Ana claims round herself. */
    game_for(&gm, b);
    EXPECT(land_claim_at(20, 20) < 0 && land_lets(b, 20, 3, 20, LAND_BREAK));
    LAND_SAYS(b, "/terreno", LAND_SAID_FREE);
    LAND_SAYS(a, "/terreno novo 4", LAND_SAID_CLAIMED);
    EXPECT(land_heard_n == 9 && !strcmp(land_heard_a, "Ana"));
    int ana = land_claim_at(20, 20);
    EXPECT(ana >= 0 && land_claim_at(16, 24) == ana && land_claim_at(25, 20) < 0 && land_claims[ana].owner.person == 11);
    EXPECT(!land_command(a, "hello there", 0, 0) && !land_command(a, "/nonsense", 0, 0)); /* words, and what is not one of land's */
    /* Bia may not break, build or (by default, she may) open chests there; Ana and whoever hosts may. */
    game_for(&gm, b);
    land_heard = -1;
    EXPECT(!land_lets(b, 20, 3, 20, LAND_BREAK) && land_heard == LAND_SAID_DENIED && land_heard_n == LAND_BREAK);
    EXPECT(!land_lets(b, 21, 9, 19, LAND_BUILD) && !land_lets(b, 21, 0, 19, LAND_BUILD)); /* from the sky to the bottom */
    /* The edges their screen draws (land_border): always the claims near
     * them, played together (their screen may turn it off); coming into
     * Ana's land is marked for a few seconds, and she may not build there. */
    {
        Player bia_was = b->body;
        b->body = (Player){80.5f, 4, 80.5f, 0, 0, 0, 0}; /* far from any claim */
        b->land_claim_was = -1;
        b->land_entered_for = 0;
        for (int k = 0; k < LAND_BORDER_EVERY; k++) land_border(b, 0.05f, k);
        EXPECT(b->land_shown_count == 0 && b->land_claim_was == -1);
        b->body = (Player){30.5f, 4, 30.5f, 0, 0, 0, 0}; /* near, outside it: shown, not marked */
        for (int k = 0; k < LAND_BORDER_EVERY; k++) land_border(b, 0.05f, k);
        EXPECT(b->land_shown_count == 1 && !b->land_shown_may[0] && b->land_entered_for == 0);
        EXPECT(b->land_shown[0] == 16 && b->land_shown[1] == 16 && b->land_shown[2] == 24 && b->land_shown[3] == 24);
        b->body = bia_was; /* in it */
        for (int k = 0; k < LAND_BORDER_EVERY; k++) land_border(b, 0.05f, k);
        EXPECT(b->land_entered_for > 0 && b->land_shown_count == 1);
        for (int k = 0; k < 200; k++) land_border(b, 0.05f, k); /* ten seconds on: no longer marked, still shown */
        EXPECT(b->land_entered_for == 0 && b->land_shown_count == 1);
        for (int k = 0; k < LAND_BORDER_EVERY; k++) land_border(a, 0.05f, k);
        EXPECT(a->land_shown_count == 1 && a->land_shown_may[0]); /* Ana's own */
    }
    EXPECT(land_lets(b, 20, 3, 20, LAND_CHESTS) && land_lets(b, 30, 3, 30, LAND_BREAK));
    EXPECT(land_lets(a, 20, 3, 20, LAND_BREAK) && land_lets(h, 20, 3, 20, LAND_BREAK));
    LAND_SAYS(b, "/land new 4", LAND_SAID_TAKEN); /* inside Ana's: not hers to claim */
    b->body.x = 26.5f, b->body.z = 26.5f;
    LAND_SAYS(b, "/land new 2", LAND_SAID_TAKEN); /* it would cross Ana's */
    b->body = (Player){22.5f, 4, 22.5f, 0, 0, 0, 0};
    LAND_SAYS(b, "/terreno soltar", LAND_SAID_NOT_YOURS);

    /* Through the rules' own step: Bia digs the floor under her and nothing comes off. */
    world_put(22, 3, 22, DIRT);
    io_b.look_pitch = b->base_pitch + 0.25f - 1.4f; /* down */
    game_step_all(&gm, 1 / 60.0f);
    for (int i = 0; i < 12; i++) {
        io_b.breaks++;
        game_step_all(&gm, 1 / 60.0f);
    }
    EXPECT(block_at(22, 3, 22) == DIRT && b->inventory[DIRT] == 0);
    /* Her friend now: she may. */
    LAND_SAYS(a, "/land friend Bia", LAND_SAID_DONE);
    for (int i = 0; i < 12 && b->inventory[DIRT] == 0; i++) {
        io_b.breaks++;
        game_step_all(&gm, 1 / 60.0f);
    }
    EXPECT(block_at(22, 3, 22) == AIR && b->inventory[DIRT] == 1);
    LAND_SAYS(a, "/land friend Bia no", LAND_SAID_DONE);
    game_for(&gm, b);
    EXPECT(!land_lets(b, 20, 3, 20, LAND_BREAK));
    /* Rules: chests only for its heads; building for anyone. */
    LAND_SAYS(a, "/land rule baus donos", LAND_SAID_DONE);
    LAND_SAYS(a, "/land regra construir todos", LAND_SAID_DONE);
    EXPECT(!land_lets(b, 20, 3, 20, LAND_CHESTS) && land_lets(b, 20, 3, 20, LAND_BUILD) && !land_lets(b, 20, 3, 20, LAND_BREAK));
    LAND_SAYS(b, "/land", LAND_SAID_HERE);
    EXPECT(land_heard_n == LAND_ANYONE * 100 + LAND_PEOPLE * 10 + LAND_HEADS);
    LAND_SAYS(a, "/land rule voar todos", LAND_SAID_USAGE);

    /* A realm: Ana founds it and gives it her land; an office changes hands, and so does who speaks for it. */
    LAND_SAYS(a, "/pais fundar \"Pais dos Moribundos\" rainha", LAND_SAID_FOUNDED);
    int realm = land_inst_named("pais dos moribundos");
    EXPECT(realm >= 0 && land_inst_head(realm, 11) && !strcmp(land_insts[realm].office[0].title, "rainha"));
    LAND_SAYS(b, "/realm found \"Pais dos Moribundos\"", LAND_SAID_TAKEN); /* the name is had */
    LAND_SAYS(a, "/land give \"Pais dos Moribundos\"", LAND_SAID_DONE);
    EXPECT(land_claims[ana].owner.kind == LP_INST && land_claims[ana].owner.inst == realm);
    LAND_SAYS(a, "/land rule quebrar povo", LAND_SAID_DONE);
    EXPECT(land_lets(a, 20, 3, 20, LAND_BREAK) && !land_lets(b, 20, 3, 20, LAND_BREAK));
    LAND_SAYS(a, "/realm member \"Pais dos Moribundos\" Bia", LAND_SAID_DONE);
    EXPECT(land_lets(b, 20, 3, 20, LAND_BREAK) && !land_lets(b, 20, 3, 20, LAND_CHESTS)); /* one of its people; not its head */
    LAND_SAYS(b, "/realm office \"Pais dos Moribundos\" rainha Bia", LAND_SAID_NOT_YOURS); /* only its head changes it */
    EXPECT(land_office_give(realm, "rainha", 22)); /* an election, a coup: for the land, one event */
    EXPECT(land_speaks_for(22, land_claims[ana].owner) && !land_speaks_for(11, land_claims[ana].owner) &&
           land_lets(b, 20, 3, 20, LAND_CHESTS) && !land_lets(a, 20, 3, 20, LAND_CHESTS));
    /* A concession inside: Bia, who heads it now, gives Ana a house of her own there. */
    LAND_SAYS(b, "/land grant Ana 1", LAND_SAID_CLAIMED);
    int house = land_claim_at(22, 22);
    EXPECT(house >= 0 && house != ana && land_claims[house].parent == ana && land_claims[house].owner.person == 11 &&
           land_claim_at(20, 20) == ana);
    EXPECT(land_lets(a, 22, 3, 22, LAND_BREAK) && !land_lets(c, 22, 3, 22, LAND_BREAK) && !land_lets(b, 22, 3, 22, LAND_BUILD));
    a->body = (Player){22.5f, 4, 22.5f, 0, 0, 0, 0}; /* in her house */
    LAND_SAYS(a, "/land grant Caio 0", LAND_SAID_CLAIMED); /* and Ana rents a column of hers to Caio */
    EXPECT(land_claims[land_claim_at(22, 22)].depth == 2 && land_lets(c, 22, 3, 22, LAND_BREAK));
    LAND_SAYS(a, "/land free", LAND_SAID_DONE); /* she takes it back */
    EXPECT(land_claim_at(22, 22) == house);
    LAND_SAYS(b, "/land free", LAND_SAID_DONE); /* the realm takes back what it gave */
    EXPECT(land_claim_at(22, 22) == ana);
    LAND_SAYS(c, "/land grant Caio 1", LAND_SAID_NOT_YOURS); /* free land is nobody's to give */

    /* Under law: Caio breaks, it happens, and it is kept. */
    c->body = (Player){20.5f, 4, 20.5f, 0, 0, 0, 0};
    game_for(&gm, c);
    EXPECT(!land_lets(c, 20, 3, 20, LAND_BREAK));
    LAND_SAYS(b, "/pais lei \"Pais dos Moribundos\" lei", LAND_SAID_DONE);
    int before = land_violation_count;
    land_heard = -1;
    EXPECT(land_lets(c, 20, 3, 20, LAND_BREAK) && land_violation_count == before + 1 && land_heard == LAND_SAID_VIOLATED);
    EXPECT(land_lets(c, 21, 3, 20, LAND_BREAK) && land_violation_count == before + 1); /* the same, once a day */
    LAND_SAYS(b, "/pais lei \"Pais dos Moribundos\" tranca", LAND_SAID_DONE);
    EXPECT(!land_lets(c, 20, 3, 20, LAND_BREAK));

    /* The limits whoever hosts sets. */
    c->body = (Player){50.5f, 4, 50.5f, 0, 0, 0, 0};
    LAND_SAYS(c, "/limite area 100", LAND_SAID_NOT_YOURS);
    LAND_SAYS(h, "/limite area 100", LAND_SAID_DONE);
    LAND_SAYS(c, "/land new 6", LAND_SAID_TOO_MUCH);
    LAND_SAYS(c, "/land new 4", LAND_SAID_CLAIMED);
    LAND_SAYS(h, "/limite fundar 0", LAND_SAID_DONE);
    LAND_SAYS(c, "/realm found Rapadura", LAND_SAID_NOT_YOURS);
    LAND_SAYS(h, "/admin Caio", LAND_SAID_DONE);
    EXPECT(land_rules_world(33));
    LAND_SAYS(c, "/realm found Rapadura", LAND_SAID_FOUNDED); /* an admin speaks for the world */
    LAND_SAYS(h, "/admin Caio no", LAND_SAID_DONE);
    EXPECT(!land_rules_world(33));
    /* A Lamp-post on free land opens a claim round it; one on someone's land does not. */
    LAND_SAYS(h, "/limite area 4096", LAND_SAID_DONE);
    LAND_SAYS(h, "/limite candeia 8", LAND_SAID_DONE);
    land_lamppost_put(b, 10, 52);
    EXPECT(land_claim_at(10, 52) >= 0 && land_claims[land_claim_at(10, 52)].owner.person == 22 && land_claim_at(2, 60) >= 0);
    int claims = land_claim_count;
    land_lamppost_put(c, 20, 20);
    EXPECT(land_claim_at(20, 20) == ana && land_claim_count == claims);
    /* A client lets in only a land notice its screen can word. */
    NetSaid told = {-1, SAY_LAND, LAND_SAID_DENIED, LAND_BREAK, 0, "Ana", ""};
    EXPECT(net_said_fits(&told));
    told.x = LAND_SAIDS;
    EXPECT(!net_said_fits(&told));
    told.x = 1.5f;
    EXPECT(!net_said_fits(&told));
    told.x = LAND_SAID_DONE, told.seat = 3; /* from a player: never */
    EXPECT(!net_said_fits(&told));
    EXPECT(!host_say(a, "Ana", SAY_LAND, "")); /* nor said by one */
    /* Alone, and in another place, there is no land to ask. */
    shared_world = 0;
    EXPECT(land_lets(b, 20, 3, 20, LAND_CHESTS) && land_lets(c, 20, 3, 20, LAND_BREAK));
    shared_world = 1;

    /* The save keeps it all (version 25), and a damaged one keeps only what holds together. */
    char path[1024];
    snprintf(path, sizeof path, "%s", tmp_path("land.hpbw"));
    LandClaim kept_claims[LAND_CLAIMS];
    LandInst kept_insts[LAND_INSTS];
    memcpy(kept_claims, land_claims, sizeof kept_claims);
    memcpy(kept_insts, land_insts, sizeof kept_insts);
    int kept_count = land_claim_count;
    LandConfig kept_config = land_config;
    EXPECT(save_world(path) && file_version(path) == SAVE_VERSION);
    reset_land();
    EXPECT(land_claim_at(20, 20) < 0);
    static Game back;
    game_init(&back);
    EXPECT(game_open_world(&back, path, 0));
    EXPECT(land_claim_count == kept_count);
    EXPECT(!memcmp(kept_claims, land_claims, sizeof kept_claims));
    EXPECT(!memcmp(kept_insts, land_insts, sizeof kept_insts));
    EXPECT(!memcmp(&kept_config, &land_config, sizeof kept_config));
    EXPECT(land_claim_count == kept_count && !memcmp(kept_claims, land_claims, sizeof kept_claims) &&
           !memcmp(kept_insts, land_insts, sizeof kept_insts) && !memcmp(&kept_config, &land_config, sizeof kept_config));
    size_t n = land_encode(NULL);
    uint8_t* bytes = malloc(n);
    EXPECT(bytes && land_encode(bytes) == n);
    if (bytes) {
        LandHead lh;
        memcpy(&lh, bytes, sizeof lh);
        uint8_t* first = bytes + lh.size + sizeof land_admins + lh.insts * (4 + sizeof(LandInst)) + 4;
        LandClaim odd;
        memcpy(&odd, first, sizeof odd);
        LandClaim whole = odd;
        odd.rect[0][2] = 9999; /* out of the world */
        memcpy(first, &odd, sizeof odd);
        EXPECT(!land_decode(bytes, n) && land_claim_count > 0);
        EXPECT(!land_decode(bytes, n - 1) && land_claim_count == 0); /* not the size it says: none of it */
        /* The first layout of version 25, before what a left claim does: it opens, with that the default. */
        size_t cut = sizeof(LandHead) - offsetof(LandHead, config) - offsetof(LandConfig, left);
        memcpy(first, &whole, sizeof whole);
        lh.size -= (uint32_t)cut;
        memcpy(bytes, &lh, sizeof lh);
        memmove(bytes + lh.size, bytes + lh.size + cut, n - lh.size - cut);
        EXPECT(land_decode(bytes, n - cut) && land_claim_count == kept_count && land_config.left == LAND_LEFT_OPENS &&
               land_config.area_most == kept_config.area_most && land_config.absent_days == kept_config.absent_days);
        free(bytes);
    }
    /* Nobody of hers comes for more than the days whoever hosts set: her land opens. */
    EXPECT(game_open_world(&back, path, 0));
    int cai = land_claim_at(50, 50);
    EXPECT(cai >= 0 && land_claims[cai].owner.person == 33);
    for (int i = 0; i < MAX_PLAYERS; i++) seats[i].used = seats[i].used && seats[i].id != 33;
    day_count += 31;
    land_tick();
    EXPECT(land_claims[cai].rule[LAND_BUILD] == LAND_ANYONE && land_claims[cai].rule[LAND_BREAK] == LAND_ANYONE);
    EXPECT(land_claim_at(50, 50) == cai && land_claims[cai].owner.person == 33); /* still hers */
    /* Whoever hosts may have a left claim go back to free land instead. */
    EXPECT(land_command(NULL, "limite abandono livre", 0, 0) && land_config.left == LAND_LEFT_FREES);
    land_tick();
    EXPECT(land_claim_at(50, 50) < 0);
    EXPECT(land_command(NULL, "limit left open", 0, 0) && land_config.left == LAND_LEFT_OPENS);
    EXPECT(land_command(NULL, "limite abandono 1", 0, 0) && land_config.left == LAND_LEFT_FREES);
    day_count -= 31;
    land_tell = NULL;
    land_host_seat = NULL;
    shared_world = 0;
    reset_land();
}

/* What a player hears of the night creatures is theirs alone: it is not
 * passed on to the players near (host_sound_at), who hear it in their own
 * step. Else each heard it once for every player there. */
static int taps;
static void count_tap(int id, float x, float y, float z, float pitch) { (void)id; (void)x; (void)y; (void)z; (void)pitch; taps++; }
/* The palette past its 48th place (MAX_PALETTE 64): the counts of places 48
 * and on go to SharedIo's second arrays, read through IO_COUNT. */
static void test_palette_past_48(void) {
    current = "palette past 48";
    flat_world(3);
    static Game g;
    game_init(&g);
    game_for(&g, &seats[0]);
    int kept = palette_size;
    const int more[] = {CONCRETE, METAL, LIT_WINDOW, SIGN};
    for (int i = 0; i < 4; i++)
        if (palette_index(more[i]) < 0 && palette_size < MAX_PALETTE) palette[palette_size++] = more[i];
    EXPECT(palette_size > 49);
    int a = palette[47], b = palette[48], c = palette[49];
    me->inventory[a] = 3, me->inventory[b] = 7, me->inventory[c] = 2;
    SharedIo io;
    memset(&io, 0, sizeof io);
    step_report(&g, &io);
    EXPECT(io.all_counts[47] == 3 && IO_COUNT(&io, all_counts, 48) == 7 && io.all_counts_more[0] == 7 && io.all_counts_more[1] == 2);
    me->inventory[a] = me->inventory[b] = me->inventory[c] = 0;
    palette_size = kept;
}

static void test_heard_once(void) {
    current = "heard once";
    flat_world(3);
    static Game g;
    game_init(&g);
    game_for(&g, &seats[0]);
    me->body.x = 20, me->body.z = 20, me->breath_wait = 0, me->grab_by = -1;
    Creature kept = night[0];
    night[0].alive = 1, night[0].hunting = 1, night[0].x = 22, night[0].z = 20;
    was_alive[0] = 1, was_hunting[0] = 0;
    SharedIo io;
    memset(&io, 0, sizeof io);
    sounds_tap = count_tap;
    taps = 0;
    int before = sounds_played;
    step_night(&g, &io, 1 / 60.0f);
    sounds_tap = NULL;
    EXPECT(sounds_played >= before + 2 && taps == 0); /* the snap and the breath, for this player only */
    night[0] = kept;
}

/* The seats gathered for the creatures give the nearest as nearest_seat
 * does, ties and players in another place included. */
static void test_seats_gather(void) {
    current = "seats gathered";
    flat_world(3);
    Seat kept[6];
    memcpy(kept, seats, sizeof kept);
    for (int i = 0; i < 6; i++) {
        seats[i].used = i != 2;
        seats[i].dim = i == 4 ? 1 : here_i;
        seats[i].body.x = (float)(10 * (i % 3)), seats[i].body.z = (float)(10 * (i / 3)); /* 0 and 3 tie along z = 5 */
    }
    SeatsHere g;
    seats_gather(&g);
    int same = g.n == 4;
    for (int k = 0; k < 400; k++) {
        float x = (float)(hash3(k, 5, 1) % 400) / 10 - 5, z = (float)(hash3(k, 6, 1) % 400) / 10 - 5;
        same = same && nearest_gathered(&g, x, z) == nearest_seat(x, z);
    }
    EXPECT(same && nearest_gathered(&g, 0, 5) == &seats[0]);
    memcpy(seats, kept, sizeof kept);
}

/* The zone map (zones.c) gives sanctuary_at, calm_at and build_zone_at
 * the same answers as going through every Lamp-post: Lamp-posts of every
 * level, some growing, put and broken, and changed behind its back. */
static int zone_answers_same(int spots) {
    int same = 1;
    for (int k = 0; k < spots; k++) {
        float x = (float)(hash3(k, 7, wards_changes) % 13000) / 100 - 2, z = (float)(hash3(k, 8, wards_changes) % 13000) / 100 - 2;
        float s1 = sanctuary_at(x, z);
        int c1 = calm_at(x, z);
        BuildZone b1, b2;
        int z1 = build_zone_at(x, z, &b1);
        zones_off = 1;
        float s2 = sanctuary_at(x, z);
        int c2 = calm_at(x, z);
        int z2 = build_zone_at(x, z, &b2);
        zones_off = 0;
        same = same && s1 == s2 && c1 == c2 && z1 == z2 && !memcmp(&b1, &b2, sizeof b1);
    }
    return same;
}

static void test_zone_map(void) {
    current = "zone map";
    flat_world(3); /* 4 chunks a side: 64 blocks */
    reset_lampposts();
    int was_creative = creative;
    creative = 0;
    play_seconds = 1000;
    for (int k = 0; k < 40; k++) {
        int x = (int)(hash3(k, 1, 3) % 64), z = (int)(hash3(k, 2, 3) % 64);
        set_block(x, 10, z, LAMPPOST);
        int i = lamppost_at(x, 10, z);
        if (i < 0) continue;
        lamppost_level[i] = k % WARD_STEPS;
        lamppost_grew_at[i] = k % 3 == 0 ? 990.0f : -1; /* some still growing to their level */
        wards_changes++;
    }
    EXPECT(zone_answers_same(3000));
    EXPECT(zones.made && zones.side == world_chunks);
    /* One broken, one put, in the same step: the map follows. */
    set_block((int)(hash3(5, 1, 3) % 64), 10, (int)(hash3(5, 2, 3) % 64), AIR);
    set_block(3, 10, 60, LAMPPOST);
    EXPECT(zone_answers_same(1000) && calm_at(3.5f, 50.5f));
    /* Changed behind its back (a save, a host's state): zones_check sees it. */
    int i = lamppost_at(3, 10, 60);
    EXPECT(i >= 0);
    if (i >= 0) {
        lamppost_x[i] = 40;
        zones_check();
        EXPECT(zone_answers_same(1000));
    }
    reset_lampposts();
    EXPECT(zone_answers_same(300) && !calm_at(3.5f, 50.5f) && sanctuary_at(3.5f, 50.5f) == 0);
    /* With none at all the map still answers (an empty list, not "ask them all"). */
    int none = -1;
    EXPECT(zones_near(3.5f, 50.5f, &none) != NULL && none == 0);
    creative = was_creative;
}

/* The mist a player is in is asked of the beacons once a step (step_sky)
 * and remembered for the cold and the hints: a ward put or grown, a step
 * taken or another step, and it is asked again. */
static void test_mist_memo(void) {
    current = "mist memo";
    flat_world(0);
    world_chunks = 8;
    world_seed = 5;
    static Game g;
    game_init(&g);
    game_open_world(&g, NULL, 0);
    game_place_player(&g, 0);
    game_for(&g, me);
    int k = -1;
    for (int j = 0; j < BEACONS && k < 0; j++)
        if (beacon_y[j] >= 0 && !beacon_lit(j)) k = j;
    EXPECT(k >= 0);
    if (k < 0) return;
    me->body.x = beacon_x[k] + 6.5f, me->body.z = beacon_z[k] + 0.5f;
    me->sheltered = 0;
    step_sky(&g);
    EXPECT(me->mist > 0.9f && mist_for_me(&g) == me->mist && mist_for_me(&g) == mist_at(me->body.x, me->body.z));
    set_block((int)me->body.x, 40, (int)me->body.z, LAMPPOST); /* a Lamp-post right there, in the same step */
    EXPECT(mist_at(me->body.x, me->body.z) == 0 && mist_for_me(&g) == 0);
    set_block((int)me->body.x, 40, (int)me->body.z, AIR);
    EXPECT(mist_for_me(&g) == mist_at(me->body.x, me->body.z) && mist_for_me(&g) > 0.9f);
    me->body.x += 30; /* walked off */
    EXPECT(mist_for_me(&g) == mist_at(me->body.x, me->body.z) && mist_for_me(&g) < 0.9f);
    g.frames++;
    EXPECT(mist_for_me(&g) == mist_at(me->body.x, me->body.z));
}

/* People come to live by a Lamp-post (wards.c, Residents): one a morning,
 * as many as its next level asks, none to one of 16 blocks; kept in the
 * save from version 26. */
/* Runs the society's steps for [hours] hours of play from where the day
 * is, an hour at a time, with enough steps each hour for every place's
 * account and the land waited for. */
static void society_hours(int hours, int steps_an_hour) {
    for (int h = 0; h < hours; h++) {
        int at = (int)day_count * 24 + (int)floorf(day_time * 24.0f) + 1;
        day_count = (uint32_t)(at / 24);
        day_time = (at % 24 + 0.5f) / 24.0f;
        for (int t = 0; t < steps_an_hour; t++) society_step();
    }
}

static void test_lamppost_residents(void) {
    current = "lamp-post residents";
    flat_world(0);
    world_chunks = 8;
    world_seed = 5;
    static Game g;
    game_init(&g);
    game_open_world(&g, NULL, 0);
    game_place_player(&g, 0);
    game_for(&g, me);
    creative = 0;
    int lx = 30, lz = 30, ly = ground_top(lx, lz) + 1;
    set_block(lx, ly, lz, LAMPPOST);
    int i = lamppost_at(lx, ly, lz);
    EXPECT(i >= 0 && lamppost_residents(i) == 0);
    if (i < 0) return;
    day_count = 3;
    day_time = 0.5f;
    society_hours(1, 600); /* the first account, and its land counted: nobody yet */
    int room = soc_places[BEACONS + i].room;
    EXPECT(lamppost_residents(i) == 0 && soc_places[BEACONS + i].columns > 0 && room > 0);
    /* Its land has room: one comes each morning (1 + its level, 0). */
    society_hours(24, 40);
    EXPECT(lamppost_residents(i) == (room < 1 ? room : 1));
    society_hours(48, 40);
    EXPECT(lamppost_residents(i) == (room < 3 ? room : 3));
    /* Grown to 40, its land is larger, and two come a morning. */
    me->inventory[GLASS] = 100;
    play_seconds = 100;
    EXPECT(lamppost_offer(i, 0) && lamppost_level[i] == 1);
    play_seconds += WARD_GROW_SECONDS + 1; /* grown all the way */
    society_hours(24, 600);
    EXPECT(soc_places[BEACONS + i].room > room && lamppost_residents(i) == 5);
    /* Building on its land takes room away (a player's blocks are not habitable). */
    int before = soc_places[BEACONS + i].columns;
    for (int x = lx + 2; x < lx + 10; x++)
        for (int z = lz + 2; z < lz + 10; z++) set_block(x, ground_top(x, z) + 1, z, PLANKS);
    society_hours(1, 600);
    EXPECT(soc_places[BEACONS + i].columns < before);
    /* Kept in the save (version 30, each person); a version 27 world kept
     * a count, which becomes people; a version 25 world has nobody there. */
    char path[1024];
    snprintf(path, sizeof path, "%s", tmp_path("residents.hpbw"));
    unlink(path);
    Person kept = people[0];
    EXPECT(people[0].home == BEACONS + i + 1);
    EXPECT(save_world(path) && file_version(path) == SAVE_VERSION);
    reset_society();
    EXPECT(load_world(path) && lamppost_at(lx, ly, lz) >= 0 && lamppost_residents(lamppost_at(lx, ly, lz)) == 5);
    EXPECT(soc_people_count == 5 && people[0].home == BEACONS + lamppost_at(lx, ly, lz) + 1 &&
           memcmp(people[0].trait, kept.trait, sizeof kept.trait) == 0 && people[0].came == kept.came);
    unlink(path);
    save_as_old = 27;
    EXPECT(save_world(path) && file_version(path) == 27);
    save_as_old = 0;
    reset_society();
    EXPECT(load_world(path) && lamppost_residents(lamppost_at(lx, ly, lz)) == 5 && soc_people_count == 5);
    unlink(path);
    save_as_old = 25;
    EXPECT(save_world(path) && file_version(path) == 25);
    save_as_old = 0;
    EXPECT(load_world(path) && lamppost_at(lx, ly, lz) >= 0 && lamppost_residents(lamppost_at(lx, ly, lz)) == 0 &&
           soc_people_count == 0);
    unlink(path);
    unlink(beside(path, ".old"));
    /* Broken, they leave with it (nowhere else to go: back to hiding); one
     * put there anew starts with nobody. */
    i = lamppost_at(lx, ly, lz);
    for (int k = 0; k < 3 && i >= 0; k++) soc_arrive(BEACONS + i, 0);
    soc_recount(BEACONS + i);
    EXPECT(lamppost_residents(i) == 3);
    set_block(lx, ly, lz, AIR);
    EXPECT(lamppost_residents(i) == 0 && soc_people_count == 0);
    set_block(lx, ly, lz, LAMPPOST);
    EXPECT(lamppost_residents(lamppost_at(lx, ly, lz)) == 0);
    set_block(lx, ly, lz, AIR);
    play_seconds = 0;
    me->inventory[GLASS] = 0;
}

/* How many of the society have a body in the survivors' list. */
static int society_bodies_now(int place) {
    int n = 0;
    for (int i = 0; i < survivor_count; i++)
        if (survivors[i].person && (place < 0 || people[survivors[i].person - 1].home == place + 1)) n++;
    return n;
}

/* Only people near a player have a body, no more than soc_bodies_most;
 * they walk about their sanctuary, and one can talk to them. */
static void test_society_bodies(void) {
    current = "society bodies";
    flat_world(0);
    world_chunks = 24;
    world_seed = 7;
    static Game g;
    game_init(&g);
    game_open_world(&g, NULL, 1);
    game_place_player(&g, 0);
    game_for(&g, me);
    creative = 0;
    reset_lampposts();
    reset_society();
    survivor_count = 0;
    int lx = 60, lz = 60, ly = ground_top(lx, lz) + 1;
    set_block(lx, ly, lz, LAMPPOST);
    int i = lamppost_at(lx, ly, lz);
    EXPECT(i >= 0);
    if (i < 0) return;
    lamppost_level[i] = 1;
    for (int k = 0; k < 30; k++) soc_arrive(BEACONS + i, 0);
    soc_recount_all();
    me->body.x = lx + 6.5f, me->body.z = lz + 0.5f, me->body.y = (float)ground_top(lx + 6, lz) + 1;
    soc_bodies_most = 8;
    soc_bodies_timer = 0;
    society_bodies();
    EXPECT(society_bodies_now(BEACONS + i) == 8 && survivor_count == 8);
    int first = survivor_count ? survivors[0].person : 0;
    soc_bodies_most = SOC_BODIES_MOST;
    soc_bodies_timer = 0;
    society_bodies();
    EXPECT(society_bodies_now(BEACONS + i) == 30 && survivors[0].person == first); /* those who had one keep it */
    /* They walk about it, and stay near. */
    for (int t = 0; t < 600; t++) update_survivors(1.0f / 30, 0, (uint32_t)t);
    int near = 0, moved = 0;
    for (int k = 0; k < survivor_count; k++) {
        const Creature* c = &survivors[k].body;
        float dx = c->x - (lx + 0.5f), dz = c->z - (lz + 0.5f);
        near += isfinite(c->x) && dx * dx + dz * dz < 40 * 40;
        moved += survivors[k].tx != c->x || survivors[k].pause >= 0;
    }
    EXPECT(near == survivor_count && moved > 0);
    /* Talking to one: an answer as a drawn person's, and what they ask
     * for is what they need (a thing, or nothing to carry). */
    int kind = talk_to(0, me->body.x, me->body.z, 0), thing, n;
    society_need_wants(survivors[0].person - 1, society_need(survivors[0].person - 1), &thing, &n);
    EXPECT(kind == TALK_ARRIVE && me->heard.who == SURVIVOR_FOLK && me->heard.request[0] == io_thing(thing, n));
    /* Someone who leaves loses the body; far from every player, nobody has one. */
    int gone = survivors[1].person - 1;
    soc_leave(gone);
    soc_bodies_timer = 0;
    society_bodies();
    EXPECT(society_bodies_now(-1) == 29);
    me->body.x = 330, me->body.z = 330;
    soc_bodies_timer = 0;
    society_bodies();
    EXPECT(society_bodies_now(-1) == 0 && survivor_count == 0);
    reset_lampposts();
    reset_society();
    soc_bodies_most = SOC_BODIES_MOST;
}

static int lampposts_now(void) {
    int n = 0;
    for (int i = 0; i < LAMPPOSTS_MOST; i++) n += lamppost_here[i];
    return n;
}

/* A full sanctuary puts a Lamp-post of its own, once the world knows how
 * and its stock pays, past its edge, and some of its people go there;
 * one a day, and none if told not to. */
static void test_society_expands(void) {
    current = "society expands";
    flat_world(0);
    world_chunks = 24;
    world_seed = 7;
    static Game g;
    game_init(&g);
    game_open_world(&g, NULL, 1);
    game_place_player(&g, 0);
    game_for(&g, me);
    creative = 0;
    reset_lampposts();
    reset_society();
    goal_flags = 0;
    int lx = 190, lz = 190, ly = ground_top(lx, lz) + 1;
    set_block(lx, ly, lz, LAMPPOST);
    int i = lamppost_at(lx, ly, lz);
    EXPECT(i >= 0);
    if (i < 0) return;
    lamppost_level[i] = 1;
    int s = BEACONS + i;
    day_count = 4;
    day_time = 0.5f;
    society_hours(1, 3000); /* its land and the land round it counted */
    int room = soc_places[s].room;
    EXPECT(room >= SOC_LAMP_FOUNDERS * 2);
    for (int k = 0; k < room; k++) soc_arrive(s, 0);
    soc_recount_all();
    soc_places[s].stock[GOOD_FOOD] = 1000000;
    soc_places[s].stock[GOOD_WOOD] = SOC_LAMP_WOOD * 3;
    soc_places[s].stock[GOOD_STONE] = SOC_LAMP_STONE * 3;
    society_hours(2, 60);
    EXPECT(lampposts_now() == 1); /* nobody there knows how yet */
    for (int k = 0; k < SOC_PEOPLE_MOST; k++) /* one of them saw it done */
        if (people[k].home == s + 1) {
            way_teach(people[k].knows, palette_index(LAMPPOST));
            break;
        }
    society_hours(2, 60);
    EXPECT(lampposts_now() == 2 && soc_places[s].planted == day_count + 1);
    int o = -1;
    for (int k = 0; k < LAMPPOSTS_MOST; k++)
        if (lamppost_here[k] && k != i) o = k;
    EXPECT(o >= 0 && lamppost_people[o] == SOC_LAMP_FOUNDERS && soc_places[s].stock[GOOD_STONE] <= SOC_LAMP_STONE * 2);
    if (o >= 0) {
        float dx = lamppost_x[o] - lx, dz = lamppost_z[o] - lz;
        EXPECT(dx * dx + dz * dz > 40 * 40); /* past its edge */
    }
    society_hours(3, 60);
    EXPECT(lampposts_now() == 2); /* one a day */
    soc_places[s].no_expand = 1;
    for (int k = 0; k < SOC_LAMP_FOUNDERS; k++) soc_arrive(s, 0);
    soc_recount_all();
    society_hours(30, 60);
    EXPECT(lampposts_now() == 2); /* told not to */
    goal_flags = 0;
    reset_lampposts();
    reset_society();
}

/* Asking someone of the society for some work, as each is someone of
 * their own; the world's choice of how they are asked; learning by seeing,
 * from the others, from books, and trying; the commands. */
static void test_society_learning(void) {
    current = "society learning";
    flat_world(0);
    world_chunks = 24;
    world_seed = 9;
    static Game g;
    game_init(&g);
    game_open_world(&g, NULL, 1);
    game_place_player(&g, 0);
    game_for(&g, me);
    creative = 0;
    reset_lampposts();
    reset_society();
    survivor_count = 0;
    goal_flags = 0;
    int lx = 80, lz = 80, ly = ground_top(lx, lz) + 1;
    set_block(lx, ly, lz, LAMPPOST);
    int i = lamppost_at(lx, ly, lz);
    EXPECT(i >= 0);
    if (i < 0) return;
    int s = BEACONS + i;
    for (int k = 0; k < 40; k++) soc_arrive(s, 0);
    soc_recount_all();
    /* Everyone knows a few ways when they come, and a few are curious. */
    int knowing = 0, curious = 0;
    for (int k = 0; k < 40; k++) {
        knowing += people[k].knows[0] || people[k].knows[1];
        curious += (people[k].flags & PERSON_CURIOUS) != 0;
    }
    EXPECT(knowing == 40);
    /* Asked, some say yes and some no; an order nobody questions. */
    int yes = 0, no = 0, adults = 0;
    for (int k = 0; k < 40; k++) {
        if (people[k].flags & PERSON_CHILD) continue;
        adults++;
        int r = society_ask_job(k, JOB_WATCH);
        yes += r == 1, no += r == 0;
    }
    EXPECT(yes > 0 && no > 0 && yes + no == adults);
    EXPECT(society_ask_job(0, SOC_JOBS) == -1 && society_ask_job(-1, JOB_FOOD) == -1);
    soc_asking = SOC_ASK_COMMAND;
    int all = 0;
    for (int k = 0; k < 40; k++) all += !(people[k].flags & PERSON_CHILD) && society_ask_job(k, JOB_WATCH) == 1;
    EXPECT(all == adults);
    /* Who took the work keeps it, more than are wanted. */
    soc_choose_jobs(s, 40);
    int watching = 0;
    for (int k = 0; k < 40; k++) watching += people[k].job == JOB_WATCH;
    EXPECT(watching == adults);
    soc_asking = SOC_ASK_SUGGEST;
    /* Through talking: a body asked for work answers yes or no. */
    me->body.x = lx + 5.5f, me->body.z = lz + 0.5f, me->body.y = (float)ground_top(lx + 5, lz) + 1;
    soc_bodies_timer = 0;
    society_bodies();
    EXPECT(survivor_count > 0);
    if (survivor_count > 0) {
        int heard = me->heard_count;
        make_deal(0, DEAL_JOB + JOB_FOOD, me->body.x, me->body.z);
        EXPECT(me->heard_count == heard + 1 && (me->heard.kind == TALK_ACCEPT || me->heard.kind == TALK_REFUSE ||
                                                talk_is_need(me->heard.kind))); /* no: what they need, if anything */
        EXPECT(!make_deal(0, DEAL_JOB + 9, me->body.x, me->body.z) && me->heard_count == heard + 1); /* no such work: no word */
    }
    /* Seeing it made near them, some of those with a body learn it. */
    int way = palette_index(LAMPPOST), saw = 0;
    for (int t = 0; t < 2; t++) society_saw(LAMPPOST, me->body.x, me->body.z);
    for (int k = 0; k < survivor_count; k++) saw += way_knows(people[survivors[k].person - 1].knows, way);
    EXPECT(saw > 0);
    /* Over weeks, what one knows the others learn; the curious find what
     * nobody knew and write books. */
    int before = 0, after = 0, there = 0;
    for (int k = 0; k < 40; k++) before += way_knows(people[k].knows, way);
    soc_places[s].stock[GOOD_FOOD] = 10000000; /* nobody leaves for hunger */
    day_count = 3;
    day_time = 0.5f;
    for (int w = 0; w < 3; w++) society_hours(7 * 24, 30);
    for (int k = 0; k < SOC_PEOPLE_MOST; k++) {
        there += people[k].home == s + 1;
        after += people[k].home == s + 1 && way_knows(people[k].knows, way);
    }
    printf("  learning: %d of 40 knew it, %d of %d three weeks after\n", before, after, there);
    EXPECT(before > 0 && before < 40 && there > 0 && after * 40 > before * there);
    EXPECT(curious == 0 || soc_places[s].library[0] || soc_places[s].library[1]);
    /* The commands: whoever speaks for the world chooses (played together). */
    shared_world = 1;
    EXPECT(land_command(NULL, "sociedade pedir barganhar", lx, lz) && soc_asking == SOC_ASK_BARGAIN);
    EXPECT(land_command(NULL, "society expand no", lx, lz) && soc_places[s].no_expand == 1);
    EXPECT(land_command(NULL, "sociedade expandir sim", lx, lz) && soc_places[s].no_expand == 0);
    EXPECT(land_command(NULL, "sociedade pedir nada", lx, lz) && soc_asking == SOC_ASK_BARGAIN); /* not a choice: as it was */
    shared_world = 0;
    /* Kept in the save, the choice and what they know. */
    char path[1024];
    snprintf(path, sizeof path, "%s", tmp_path("society.hpbw"));
    unlink(path);
    uint32_t knows = people[0].knows[0], library = soc_places[s].library[0];
    EXPECT(save_world(path));
    reset_society();
    EXPECT(load_world(path) && soc_asking == SOC_ASK_BARGAIN && people[0].knows[0] == knows &&
           soc_places[BEACONS + lamppost_at(lx, ly, lz)].library[0] == library);
    unlink(path);
    unlink(beside(path, ".old"));
    reset_lampposts();
    reset_society();
    survivor_count = 0;
}

/* What each person of the society asks for is what they lack (Needs,
 * society.c): food, a bed, warmth, a latrine, comfort, a light. A need
 * met (a thing given, a work or an action done) is paid back: a favour
 * and something of their sanctuary's; one a day; a bargain is only that.
 * Without latrines sickness goes round; with them, it passes. */
/* The society's talk (society.c, Talk): who stands near hears a player
 * talk and help, says it to them, passes it on, answers by how they are,
 * and two of them talk aloud for a player near. */
static void test_society_talk(void) {
    current = "society talk";
    flat_world(0);
    world_chunks = 24;
    world_seed = 7;
    static Game g;
    game_init(&g);
    game_open_world(&g, NULL, 1);
    game_place_player(&g, 0);
    game_for(&g, me);
    creative = 0;
    reset_lampposts();
    reset_society();
    survivor_count = 0;
    int lx = 100, lz = 100, ly = ground_top(lx, lz) + 1;
    set_block(lx, ly, lz, LAMPPOST);
    int li = lamppost_at(lx, ly, lz);
    EXPECT(li >= 0);
    if (li < 0) return;
    int s = BEACONS + li;
    for (int k = 0; k < 20; k++) soc_arrive(s, 0);
    soc_recount_all();
    SocPlace* pl = &soc_places[s];
    pl->stock[GOOD_FOOD] = 100000, pl->stock[GOOD_WOOD] = 100000, pl->homes = 10, pl->latrines = 5, pl->comfort = 20, pl->lights = 5;
    me->body.x = lx + 3.5f, me->body.z = lz + 0.5f, me->body.y = (float)ground_top(lx + 3, lz) + 1;
    soc_bodies_timer = 0;
    society_bodies();
    EXPECT(survivor_count >= 3);
    if (survivor_count < 3) return;
    Survivor *a = &survivors[0], *b = &survivors[1], *c = &survivors[2];
    int pa = a->person - 1, pb = b->person - 1, pc = c->person - 1;
    a->body.x = me->body.x + 1, a->body.z = me->body.z, a->body.y = me->body.y;
    b->body.x = me->body.x - 3, b->body.z = me->body.z + 2, b->body.y = me->body.y;
    c->body.x = me->body.x + 30, c->body.z = me->body.z, c->body.y = me->body.y;
    /* Talking with a: b, near, hears it; c, far, does not. */
    a->greeted = 1;
    talk_to(0, me->body.x, me->body.z, 0);
    EXPECT(people[pb].heard.of == a->person && people[pb].heard.what == HEARD_TALK && people[pb].heard.by == soc_player_tag(me->id));
    EXPECT(people[pc].heard.of == 0 && people[pa].heard.of == 0);
    /* Help heard is kept over talk heard later. */
    society_overheard(0, 1);
    society_overheard(0, 0);
    EXPECT(people[pb].heard.what == HEARD_HELP);
    /* b tells the player, naming a, once; another player is not told. */
    people[pb].trait[TRAIT_SOCIABLE] = 15;
    EXPECT(society_gossip(1, me->id + 1) < 0);
    b->greeted = 1;
    b->body.x = me->body.x - 1, b->body.z = me->body.z;
    talk_to(1, me->body.x, me->body.z, 0);
    EXPECT(me->heard.kind == TALK_GOSSIP_HELP);
    EXPECT((me->heard.variant >> TALK_ABOUT_SHIFT & 0xfff) == CAST_COUNT + people[pa].name % DRAWN_NAMES + 1);
    EXPECT(!(me->heard.variant & TALK_ASIDE));
    EXPECT(society_gossip(1, me->id) < 0);
    /* Passed on to a tie, as told; forgotten after some days. */
    society_overheard(0, 0); /* b hears it again: talk, this time */
    for (int k = 0; k < 4; k++) people[pb].tie[k] = (uint16_t)(pc + 1), people[pb].trust[k] = 50;
    people[pc].heard.of = 0;
    soc_gossip_pass(s, 48);
    EXPECT(people[pc].heard.of == a->person && people[pc].heard.what == (HEARD_TALK | HEARD_TOLD));
    people[pc].trait[TRAIT_SOCIABLE] = 15;
    EXPECT(society_gossip(2, me->id) == TALK_GOSSIP_TOLD);
    talk_about = 0;
    day_count += SOC_HEARD_DAYS;
    soc_gossip_pass(s, 1);
    EXPECT(people[pb].heard.of == 0 && society_gossip(1, me->id) < 0);
    /* Answers by need, mood and what they remember of the player. */
    Person* q = &people[pa];
    q->sick = 10;
    EXPECT(society_answer(0, TALK_HOW, me->id) == TALK_HOW_SICK);
    EXPECT(voice_heard(0, VOICE_HOW, me->body.x, me->body.z, 0) == TALK_HOW_SICK);
    q->sick = 0;
    q->flags &= (uint8_t)~PERSON_WEAK;
    int need = society_need(pa);
    q->mood = 40;
    EXPECT(society_answer(0, TALK_HOW, me->id) == (need ? talk_of_need(need) : TALK_HOW_BAD));
    q->hungry = 0, q->cold = 0;
    if (!society_need(pa)) {
        q->mood = 220;
        EXPECT(society_answer(0, TALK_HOW, me->id) == TALK_HOW_GOOD);
    }
    memset(q->memory, 0, sizeof q->memory);
    q->faith = 50;
    EXPECT(society_answer(0, TALK_HELLO, me->id) == TALK_HELLO_COLD);
    q->faith = 150, q->mood = 150;
    q->memory[0] = MEM_HELPED;
    EXPECT(society_answer(0, TALK_HELLO, me->id) == TALK_HELLO_FRIEND);
    EXPECT(society_answer(0, TALK_THANKS, me->id) == TALK_THANKS);
    /* Two of them, close, with the player near: one speaks aside, the
     * other answers it a moment later, naming the first. */
    for (int k = 0; k < survivor_count; k++) survivors[k].body.x += 200; /* only a and b here */
    a->body.x = me->body.x + 2, a->body.z = me->body.z + 2;
    b->body.x = me->body.x + 3, b->body.z = me->body.z + 2;
    a->talk_hold = b->talk_hold = 0, a->body.speed = b->body.speed = 0;
    int heard = me->heard_count;
    society_chatter(1.0f, 5); /* just spoken to: not interrupted */
    EXPECT(me->heard_count == heard);
    society_chatter(SOC_CHAT_QUIET + SOC_CHAT_EVERY * 2, 5);
    EXPECT(me->heard_count == heard + 1 && (me->heard.variant & TALK_ASIDE));
    EXPECT(me->heard.kind == TALK_CHAT || (me->heard.kind >= TALK_CHAT_SICK && me->heard.kind <= TALK_CHAT_GLAD));
    int first = me->heard.index, about = me->heard.variant >> TALK_ABOUT_SHIFT & 0xfff;
    int other_b = first == 0 ? 1 : 0, said_b = first == 0 ? 0 : 1;
    EXPECT(me->heard.kind == TALK_CHAT_GOSSIP || about == soc_about_of(&survivors[other_b]));
    society_chatter(SOC_CHAT_ANSWER + 0.1f, 6);
    EXPECT(me->heard_count == heard + 2 && (me->heard.variant & TALK_ASIDE) && me->heard.index != first);
    EXPECT(me->heard.kind == TALK_REPLY || me->heard.kind == TALK_CHAT_COMFORT || me->heard.kind == TALK_CHAT_WOW);
    EXPECT((me->heard.variant >> TALK_ABOUT_SHIFT & 0xfff) == soc_about_of(&survivors[said_b]));
    /* A player far away hears nothing. */
    me->body.x += 100;
    heard = me->heard_count;
    society_chatter(SOC_CHAT_QUIET + SOC_CHAT_EVERY * 2, 9);
    EXPECT(me->heard_count == heard);
    /* Kept by the save; a record of 72 bytes reads it as nothing heard. */
    people[pa].heard.of = (uint16_t)(pb + 1), people[pa].heard.what = HEARD_HELP, people[pa].heard.day = (uint16_t)(day_count + 1);
    people[pa].heard.by = 77;
    static uint8_t buf[1 << 20], old[1 << 20];
    size_t n = society_encode(NULL);
    EXPECT(n <= sizeof buf);
    if (n > sizeof buf) return;
    society_encode(buf);
    SocietyHead head;
    memcpy(&head, buf, sizeof head);
    Person kept = people[pa];
    EXPECT(society_decode(buf, n));
    int found = 0;
    for (int i = 0; i < SOC_PEOPLE_MOST; i++)
        found += people[i].serial == kept.serial && people[i].heard.what == HEARD_HELP && people[i].heard.by == 77 &&
                 people[i].heard.day == kept.heard.day && people[i].heard.of != 0;
    EXPECT(found == 1);
    size_t at = sizeof head + head.places * head.place_size, o = at;
    head.person_size = 72;
    memcpy(old, buf, at);
    memcpy(old, &head, sizeof head);
    for (uint32_t k = 0; k < head.people_kept; k++, o += 72) memcpy(old + o, buf + at + k * sizeof(Person), 72);
    memcpy(old + o, buf + at + head.people_kept * sizeof(Person), sizeof(SocTail));
    EXPECT(society_decode(old, o + sizeof(SocTail)));
    found = 0;
    for (int i = 0; i < SOC_PEOPLE_MOST; i++) found += people[i].serial == kept.serial && !people[i].heard.of && !people[i].heard.by;
    EXPECT(found == 1);
    /* How each calls the player: chosen once, carried by every line they
     * say; the not stubborn take it up from whoever tells them things. */
    society_decode(buf, n);
    int calls = soc_calls_of(&survivors[0]);
    EXPECT((calls >> 4) >= SOC_CALLS_NEW && (calls >> 4) <= SOC_CALLS_NICK && (calls & 15) < SOC_NICKS);
    EXPECT(soc_calls_of(&survivors[0]) == calls);
    survivors[0].talks = 0;
    say(0, TALK_HELLO);
    EXPECT(((uint32_t)me->heard.variant >> TALK_CALLS_SHIFT & 3) + 1 == (uint32_t)(calls >> 4) &&
           (me->heard.variant >> TALK_NICK_SHIFT & 15) == (calls & 15));
    int ways[SOC_CALLS_NICK + 1] = {0};
    for (int k = 0; k < SOC_PEOPLE_MOST; k++)
        if (people[k].home) {
            Survivor fake = {0};
            fake.person = k + 1;
            ways[soc_calls_of(&fake) >> 4]++;
        }
    EXPECT(!ways[0] && (ways[1] > 0) + (ways[2] > 0) + (ways[3] > 0) + (ways[4] > 0) >= 2); /* not all alike */
    int ta = -1, tb = -1; /* two of the same place (the bodies' records moved when the save opened) */
    for (int k = 0; k < SOC_PEOPLE_MOST; k++)
        if (people[k].home && ta < 0) ta = k;
        else if (people[k].home && tb < 0 && people[k].home == people[ta].home) tb = k;
    EXPECT(ta >= 0 && tb >= 0);
    if (tb < 0) return;
    people[ta].heard.of = (uint16_t)(tb + 1 == 1 ? 2 : 1), people[ta].heard.what = HEARD_TALK;
    people[ta].heard.day = (uint16_t)(day_count + 1), people[ta].heard.calls = (uint8_t)(SOC_CALLS_NICK << 4 | 2);
    people[ta].trait[TRAIT_SOCIABLE] = 15;
    for (int k = 0; k < 4; k++) people[ta].tie[k] = (uint16_t)(tb + 1), people[ta].trust[k] = 50;
    people[tb].heard.of = 0, people[tb].trait[TRAIT_STUBBORN] = 0;
    soc_gossip_pass(people[ta].home - 1, 48);
    EXPECT(people[tb].heard.calls == (SOC_CALLS_NICK << 4 | 2) && people[tb].heard.of == people[ta].heard.of);
    /* The save: ties to where each one is after it opens, though someone
     * had left before it (the records skip free ones); and what the
     * beacons' groups heard. */
    int hole = -1, late = -1;
    for (int k = 0; k < SOC_PEOPLE_MOST && late < 0; k++)
        if (people[k].home && hole < 0 && k != ta && k != tb) hole = k;
        else if (people[k].home && hole >= 0 && k != ta && k != tb) late = k;
    EXPECT(hole >= 0 && late > hole);
    if (late < 0) return;
    uint32_t late_serial = people[late].serial, ta_serial = people[ta].serial, tb_serial = people[tb].serial;
    people[ta].tie[0] = (uint16_t)(late + 1);
    people[hole].home = 0; /* left */
    soc_group_heard[3].of = (uint16_t)(SOC_HEARD_CAST | 2), soc_group_heard[3].what = HEARD_HELP;
    soc_group_heard[3].day = (uint16_t)(day_count + 1), soc_group_heard[3].calls = (uint8_t)(SOC_CALLS_CAME << 4);
    soc_group_heard[5].of = (uint16_t)(late + 1), soc_group_heard[5].what = HEARD_TALK, soc_group_heard[5].day = 1;
    n = society_encode(NULL);
    society_encode(buf);
    memset(soc_group_heard, 0, sizeof soc_group_heard);
    EXPECT(society_decode(buf, n));
    int now_ta = -1, now_late = -1, now_tb = -1;
    for (int k = 0; k < SOC_PEOPLE_MOST; k++) {
        if (people[k].home && people[k].serial == tb_serial) now_tb = k;
        if (people[k].home && people[k].serial == ta_serial) now_ta = k;
        if (people[k].home && people[k].serial == late_serial) now_late = k;
    }
    EXPECT(now_ta >= 0 && now_late >= 0 && now_late != late);
    if (now_ta < 0 || now_late < 0) return;
    EXPECT(people[now_ta].tie[0] == now_late + 1 && now_tb >= 0 && people[now_ta].tie[1] == now_tb + 1);
    EXPECT(soc_group_heard[3].of == (SOC_HEARD_CAST | 2) && soc_group_heard[3].what == HEARD_HELP &&
           soc_group_heard[3].calls == (SOC_CALLS_CAME << 4));
    EXPECT(soc_group_heard[5].of == now_late + 1);
    day_count = 0;
}

/* The society's works by plan (works.c): a house done in the account
 * appears at once when a player comes, the one going up goes up block by
 * block as far as its wood pays, nothing goes in far from every player,
 * the glass waits for a player and goes in when given, the door faces the
 * sanctuary, and the save keeps it all. */
static void test_society_works(void) {
    current = "society works";
    flat_world(0);
    world_chunks = 24;
    world_seed = 11;
    static Game g;
    game_init(&g);
    game_open_world(&g, NULL, 1);
    game_place_player(&g, 0);
    game_for(&g, me);
    creative = 0;
    reset_lampposts();
    reset_society();
    reset_land();
    survivor_count = 0;
    /* The plans: every kind and turn whole, the door where soc_work_out says. */
    for (int kind = 0; kind < WORK_KINDS; kind++)
        for (int turn = 0; turn < 4; turn++) {
            const Plan* p = soc_house_plan(kind, turn);
            EXPECT(p && plan_whole(p) && p->sx == WORK_SX && p->sz == WORK_SZ && p->sy == WORK_SY);
            if (!p) continue;
            int dx = soc_work_out[turn][0], dz = soc_work_out[turn][1];
            int x = WORK_SX / 2 + dx * (WORK_SX / 2), z = WORK_SZ / 2 + dz * (WORK_SZ / 2);
            EXPECT(plan_at(p, x, 1, z)->block == AIR && plan_at(p, x, 2, z)->block == AIR && plan_at(p, x, 3, z)->block != AIR);
            EXPECT(soc_plan_count(p, GLASS) == !!(kind & WORK_WINDOW_L) + !!(kind & WORK_WINDOW_R) + !!(kind & WORK_WINDOW_B));
            EXPECT(soc_plan_count(p, STONE_BRICKS) == (kind & WORK_STONE ? soc_plan_count(soc_house_plan(kind & ~WORK_STONE, turn), PLANKS) -
                                                                              soc_plan_count(p, PLANKS) : 0));
        }
    int lx = 120, lz = 120, ly = ground_top(lx, lz) + 1;
    set_block(lx, ly, lz, LAMPPOST);
    int li = lamppost_at(lx, ly, lz);
    EXPECT(li >= 0);
    if (li < 0) return;
    int s = BEACONS + li;
    for (int k = 0; k < 20; k++) soc_arrive(s, 0);
    soc_recount_all();
    SocPlace* pl = &soc_places[s];
    pl->stock[GOOD_STONE] = 0; /* wooden houses */
    pl->homes = 1;
    pl->building = SOC_HOUSE_WOOD / 2; /* the second, half paid */
    me->body.x = lx + 0.5f, me->body.z = lz + 3.5f, me->body.y = (float)ground_top(lx, lz + 3) + 1;
    /* Two looks: the house done, then the one going up, each with a site. */
    society_works_step(SOC_WORK_TEND);
    society_works_step(SOC_WORK_TEND);
    EXPECT(soc_place_works(s) == 2);
    int done = -1, going = -1;
    for (int k = 0; k < SOC_WORKS_MOST; k++)
        if (soc_works[k].place == s + 1) {
            if (soc_works[k].house == 0) done = k;
            else going = k;
        }
    EXPECT(done >= 0 && going >= 0);
    if (done < 0 || going < 0) return;
    for (int k = 0; k < 2; k++) {
        const SocWork* w = &soc_works[k ? going : done];
        float cx = w->x + WORK_SX / 2.0f, cz = w->z + WORK_SZ / 2.0f, d = sqrtf((cx - lx) * (cx - lx) + (cz - lz) * (cz - lz));
        EXPECT(d >= SOC_WORK_FROM && d <= soc_radius(s));
        EXPECT(w->turn == soc_work_facing(s, w->x, w->z));
    }
    const SocWork *a = &soc_works[done], *b = &soc_works[going];
    EXPECT(a->x + WORK_SX < b->x || b->x + WORK_SX < a->x || a->z + WORK_SZ < b->z || b->z + WORK_SZ < a->z); /* apart */
    /* Some steps: the house done stands whole, its glass waiting; the one
     * going up has as much as its wood pays, put at once (nobody saw it go up). */
    for (int t = 0; t < 10; t++) society_works_step(0.01f);
    const Plan* pa = soc_house_plan(a->kind, a->turn);
    int wrong = 0, glass = 0;
    for (int at = 0; at < WORK_CELLS; at++) {
        int x, y, z;
        const PlanRun* c = soc_plan_cell(pa, at, &x, &y, &z);
        int now = block_at(a->x + x, a->y + y, a->z + z);
        if (c->block == GLASS) glass += now == AIR && (a->waits[at / 8] & (1u << (at % 8)));
        else if (c->block != AIR) wrong += now != c->block || form_at(a->x + x, a->y + y, a->z + z) != c->form;
        else if (y > 0) wrong += now != AIR;
    }
    EXPECT(a->placed == WORK_CELLS && wrong == 0 && glass == soc_plan_count(pa, GLASS));
    const Plan* pb = soc_house_plan(b->kind, b->turn);
    int half = soc_plan_blocks(pb, WORK_CELLS) / 2;
    EXPECT(soc_work_paid(b, pb) == half && soc_plan_blocks(pb, b->placed) == half);
    /* Paid for more while someone watches: one block every so often, not at once. */
    pl->building = SOC_HOUSE_WOOD - 1;
    int before = soc_plan_blocks(pb, b->placed);
    for (int t = 0; t < 10; t++) society_works_step(0.5f);
    int after = soc_plan_blocks(pb, b->placed);
    EXPECT(after > before && after <= before + 5);
    /* Told to wait for a player, far from every one: nothing goes in;
     * back, it appears at once. */
    society_command(NULL, "obras esperar", 0, 0);
    float px = me->body.x;
    me->body.x += 300;
    pl->homes = 2, pl->building = 0;
    int far_placed = b->placed;
    for (int t = 0; t < 10; t++) society_works_step(1.0f);
    EXPECT(b->placed == far_placed && soc_work_far[going]);
    me->body.x = px;
    for (int t = 0; t < 10; t++) society_works_step(0.01f);
    EXPECT(b->placed == WORK_CELLS);
    /* The world's choice: works put even far, a few blocks a step. */
    society_command(NULL, "obras longe", 0, 0);
    EXPECT(soc_works_far == SOC_WORKS_FAR_PUT);
    me->body.x += 300;
    pl->homes = 2, pl->building = SOC_HOUSE_WOOD - 1; /* a third house, nearly paid for */
    for (int t = 0; t < 3; t++) society_works_step(SOC_WORK_TEND);
    int third = -1;
    for (int k = 0; k < SOC_WORKS_MOST; k++)
        if (soc_works[k].place == s + 1 && soc_works[k].house == 2) third = k;
    EXPECT(third >= 0 && soc_works[third].placed > 0);
    if (third >= 0) {
        /* Far, its columns out of memory: the blocks go into their journals
         * (world_put_far), and the columns stay out. */
        SocWork* w3 = &soc_works[third];
        for (int dx = 0; dx < WORK_SX; dx += WORK_SX - 1)
            for (int dz = 0; dz < WORK_SZ; dz += WORK_SZ - 1) {
                int ci = (w3->x + dx) / CHUNK, cj = (w3->z + dz) / CHUNK;
                if (slot_seen(this_dim, ci, cj)->column) column_put_away(this_dim, ci, cj);
            }
        const Plan* pc = soc_house_plan(w3->kind, w3->turn);
        for (int t = 0; t < 20; t++) society_works_step(0.01f);
        EXPECT(soc_plan_blocks(pc, w3->placed) == soc_work_paid(w3, pc));
        const Slot* sl = slot_seen(this_dim, (w3->x + 2) / CHUNK, (w3->z + 2) / CHUNK);
        EXPECT(!sl->column && sl->journal && sl->journal->count > 0);
        int x0, y0, z0;
        const PlanRun* floor = soc_plan_cell(pc, 2 * WORK_SX + 2, &x0, &y0, &z0); /* a floor cell, in the middle */
        EXPECT(block_peek(w3->x + x0, w3->y + y0, w3->z + z0) == floor->block);
        w3->place = 0; /* the tests below count two */
    }
    society_command(NULL, "obras esperar", 0, 0);
    EXPECT(soc_works_far == SOC_WORKS_FAR_WAIT);
    society_options("far=0");
    EXPECT(soc_works_far == SOC_WORKS_FAR_GAME && soc_works_go_far()); /* the game's: through the journal */
    society_command(NULL, "obras esperar", 0, 0); /* the rest of this test: wait */
    me->body.x = px;
    pl->homes = 2, pl->building = 0;
    /* Never a block where someone stands: it would shut them in. */
    EXPECT(soc_work_someone_in((int)floorf(me->body.x), (int)floorf(me->body.y), (int)floorf(me->body.z)) &&
           soc_work_someone_in((int)floorf(me->body.x), (int)floorf(me->body.y) + 1, (int)floorf(me->body.z)) &&
           !soc_work_someone_in((int)floorf(me->body.x) + 3, (int)floorf(me->body.y), (int)floorf(me->body.z)));
    /* The glass: a builder asks for it, and given, it goes in. */
    int builder = -1;
    for (int i = 0; i < SOC_PEOPLE_MOST && builder < 0; i++)
        if (people[i].home == s + 1) builder = i;
    people[builder].job = JOB_BUILD;
    people[builder].helped_day = 0;
    int waiting = soc_plan_count(pa, GLASS) + soc_plan_count(pb, GLASS), thing = AIR, n = 0;
    if (waiting) {
        EXPECT(society_need(builder) == NEED_WORK);
        society_need_wants(builder, NEED_WORK, &thing, &n);
        EXPECT(thing == GLASS && n == (waiting < 4 ? waiting : 4) && talk_of_need(NEED_WORK) == TALK_NEED_WORK);
        int gift, gift_n;
        society_need_met(builder, NEED_WORK, GLASS, n, me->id, &gift, &gift_n);
        int left = 0;
        for (int k = 0; k < 2; k++)
            for (int at = 0; at < WORK_CELLS; at++) left += (soc_works[k ? going : done].waits[at / 8] >> (at % 8)) & 1;
        EXPECT(left == waiting - n);
    }
    /* The save keeps the works; a section without them reads as none. */
    static uint8_t buf[1 << 20];
    size_t size = society_encode(NULL);
    EXPECT(size <= sizeof buf);
    if (size > sizeof buf) return;
    society_encode(buf);
    SocWork kept[2] = {soc_works[done], soc_works[going]};
    EXPECT(society_decode(buf, size));
    int found = 0;
    for (int k = 0; k < SOC_WORKS_MOST; k++)
        for (int j = 0; j < 2; j++)
            found += soc_works[k].place && soc_works[k].x == kept[j].x && soc_works[k].z == kept[j].z && soc_works[k].y == kept[j].y &&
                     soc_works[k].kind == kept[j].kind && soc_works[k].turn == kept[j].turn && soc_works[k].placed == kept[j].placed &&
                     !memcmp(soc_works[k].waits, kept[j].waits, sizeof kept[j].waits) && soc_works[k].place == pl - soc_places + 1;
    EXPECT(found == 2);
    society_decode(buf, size - (sizeof(SocWorksHead) + 2 * sizeof(SocWork) + soc_taught_encode(NULL, (int16_t[SOC_PLACES]){0}))); /* a section of before: no works, nothing taught */
    EXPECT(soc_place_works(s) == 0);
}

/* Each resident's notebook (works.c): what they come knowing, what they
 * learn by seeing and from their own, what a builder makes up, which house
 * goes up, the notebook as a player's, and the save. */
static void test_society_notebooks(void) {
    current = "society notebooks";
    flat_world(0);
    world_chunks = 24;
    world_seed = 13;
    reset_lampposts();
    reset_society();
    reset_land();
    int lx = 60, lz = 60, ly = ground_top(lx, lz) + 1;
    set_block(lx, ly, lz, LAMPPOST);
    int li = lamppost_at(lx, ly, lz);
    EXPECT(li >= 0);
    if (li < 0) return;
    int s = BEACONS + li;
    for (int k = 0; k < 12; k++) soc_arrive(s, 0);
    soc_recount_all();
    /* Everyone knows the plainest house; one with a knack, their own too. */
    int knack = 0;
    for (int i = 0; i < 12; i++) {
        EXPECT(people[i].plans & 1u);
        if (people[i].affinity[JOB_BUILD] >= 10) knack += (people[i].plans >> soc_plan_taste(&people[i])) & 1;
        else EXPECT(people[i].plans == 1u || soc_plan_taste(&people[i]) == 0);
    }
    EXPECT(knack == 0 || knack > 0); /* the seed decides how many */
    /* A builder who has built enough, patient and curious: their own. */
    Person* b = &people[0];
    b->job = JOB_BUILD, b->skill[JOB_BUILD] = 200;
    b->trait[TRAIT_PATIENT] = 15, b->trait[TRAIT_CURIOUS] = 15, b->trait[TRAIT_SOCIABLE] = 15;
    b->trait[TRAIT_STUBBORN] = 0, b->plans = 1u;
    int taste = soc_plan_taste(b);
    EXPECT(taste == (WORK_WINDOW_L | WORK_WINDOW_R | WORK_WINDOW_B | WORK_RAMPS));
    soc_plans_learn(s, 24 * 30);
    EXPECT(b->plans & (1u << taste));
    EXPECT(soc_work_kind(s, 0) == taste); /* the houses go up from the best builder's own */
    /* Taught to someone of theirs; a house done is learned by who sees it. */
    Person* c = &people[1];
    c->plans = 1u;
    c->flags &= (uint8_t)~PERSON_CHILD;
    for (int k = 0; k < 4; k++) c->tie[k] = 1, c->trust[k] = 50; /* person 0 */
    soc_plans_learn(s, 24 * 30);
    EXPECT(c->plans & (1u << taste));
    Person* d = &people[2];
    d->flags &= (uint8_t)~PERSON_CHILD;
    memset(d->tie, 0, sizeof d->tie);
    d->plans = 1u, d->trait[TRAIT_CURIOUS] = 15;
    soc_works[0] = (SocWork){.place = (uint16_t)(s + 1), .kind = WORK_STONE | WORK_WINDOW_B, .placed = WORK_CELLS, .x = 10, .z = 10, .y = 5};
    soc_plans_learn(s, 24 * 30);
    EXPECT(d->plans & (1u << (WORK_STONE | WORK_WINDOW_B)));
    soc_works[0].place = 0;
    /* Their notebook as a player's: a plan for each house, filed their way. */
    static Notebook nb;
    int n = soc_notebook_of(0, &nb);
    EXPECT(n == __builtin_popcount(b->plans) && nb.count == n && nb.owner == soc_person_id(b));
    Plan read = {0};
    int same = 0;
    for (int k = 0; k < nb.count; k++) {
        EXPECT(nb.kind[k] == NOTEBOOK_BUILDINGS && !strncmp(nb.tag[k], "house/", 6));
        if (plan_decode(nb.plan[k], nb.size[k], &read) && plan_cells(&read) == WORK_CELLS) same++;
    }
    EXPECT(same == n);
    plan_clear(&read);
    notebook_empty(&nb);
    EXPECT(soc_notebook_of(-1, &nb) == 0);
    /* The save keeps them; a record of 84 bytes starts with what one comes knowing. */
    static uint8_t buf[1 << 20], old[1 << 20];
    size_t size = society_encode(NULL);
    EXPECT(size <= sizeof buf);
    if (size > sizeof buf) return;
    society_encode(buf);
    uint32_t kept = b->plans, serial = b->serial;
    b->plans = 0; /* what the save gives back */
    EXPECT(society_decode(buf, size));
    int found = 0;
    for (int i = 0; i < SOC_PEOPLE_MOST; i++) found += people[i].home && people[i].serial == serial && people[i].plans == kept;
    EXPECT(found == 1);
    SocietyHead head;
    memcpy(&head, buf, sizeof head);
    size_t at = sizeof head + head.places * head.place_size, o = at;
    head.person_size = 84;
    memcpy(old, buf, at);
    memcpy(old, &head, sizeof head);
    for (uint32_t k = 0; k < head.people_kept; k++, o += 84) memcpy(old + o, buf + at + k * sizeof(Person), 84);
    size_t rest = size - (at + head.people_kept * sizeof(Person));
    memcpy(old + o, buf + at + head.people_kept * sizeof(Person), rest);
    EXPECT(society_decode(old, o + rest));
    found = 0;
    for (int i = 0; i < SOC_PEOPLE_MOST; i++)
        if (people[i].home && people[i].serial == serial) found += people[i].plans == soc_plans_start(&people[i]);
    EXPECT(found == 1);
}

/* The crafts by the laws (society.c, Crafts): the heat each needs, from
 * what the laws know; a sanctuary's heat, from what the laws keep near it;
 * who knows a craft takes it only where it is hot enough, and says so where
 * it is not; the glass made goes into the windows; what a craft trades; a
 * craft learned from one of theirs; the glass kept by the save. */
static void test_society_crafts(void) {
    current = "society crafts";
    flat_world(0);
    world_chunks = 24;
    world_seed = 17;
    /* An untouched chunk of a place not made from a seed is air, unless
     * something went into its journal meanwhile. */
    EXPECT(world_put_far(70, 2, 72, GLASS, 0) && block_peek(70, 2, 72) == GLASS && block_at(70, 2, 72) == GLASS);
    set_block(70, 2, 72, AIR);
    reset_lampposts();
    reset_society();
    reset_land();
    laws_reset();
    EXPECT(soc_craft_heat(JOB_COOK) == 100);
    EXPECT(soc_craft_heat(JOB_GLASS) > laws_source(CAMPFIRE)); /* a campfire melts no glass... */
    EXPECT(soc_craft_heat(JOB_SMITH) > laws_source(CAMPFIRE) && soc_craft_heat(JOB_SMITH) < soc_craft_heat(JOB_GLASS)); /* ...and forges no iron */
    int lx = 60, lz = 60, ly = ground_top(lx, lz) + 1;
    set_block(lx, ly, lz, LAMPPOST);
    int li = lamppost_at(lx, ly, lz);
    EXPECT(li >= 0);
    if (li < 0) return;
    int s = BEACONS + li;
    for (int k = 0; k < 12; k++) soc_arrive(s, 0);
    soc_recount_all();
    SocPlace* pl = &soc_places[s];
    Person* g = &people[0];
    g->flags &= (uint8_t)~(PERSON_CHILD | PERSON_TOLD);
    g->skill[JOB_GLASS] = SOC_CRAFT_KNOWN + 40;
    for (int i = 1; i < 12; i++) people[i].skill[JOB_GLASS] = people[i].skill[JOB_SMITH] = 0;
    g->skill[JOB_SMITH] = 0;
    /* No fire here: the glassmaker says so, and makes nothing. */
    EXPECT(soc_place_heat(s) == 0 && !soc_craft_works(s, JOB_GLASS) && !soc_craft_works(s, JOB_COOK));
    g->sick = 0, g->hungry = 0, g->cold = 0, g->helped_day = (uint16_t)(day_count + 1); /* nothing they lack today */
    EXPECT(soc_craft_cold(0) == JOB_GLASS);
    /* A furnace's heat by it (the laws keep it): now it works, and they take it up. */
    int hot = laws_add(lx + 3, ly, lz, thing_matter[STONE], soc_craft_heat(JOB_GLASS) + 50, 0);
    EXPECT(hot >= 0);
    EXPECT(soc_place_heat(s) >= soc_craft_heat(JOB_GLASS) && soc_craft_works(s, JOB_GLASS) && soc_craft_cold(0) == 0);
    soc_choose_jobs(s, pl->people);
    int glassmakers = 0;
    for (int i = 0; i < 12; i++) glassmakers += people[i].job == JOB_GLASS;
    EXPECT(glassmakers == 1 && g->job == JOB_GLASS); /* only who knows it */
    /* What it trades: glass for sand and wood. */
    Deal d;
    EXPECT(society_craft_deal(0, &d) && d.give == GLASS && d.want == SAND);
    /* The account: glass of the stock's stone and wood. */
    pl->stock[GOOD_STONE] = 5000, pl->stock[GOOD_WOOD] = 20000, pl->stock[GOOD_FOOD] = 100000, pl->glass = 0;
    day_count = 3;
    pl->hour = soc_hour_now() - 24;
    soc_account(s, soc_hour_now());
    EXPECT(pl->glass > 0 && pl->stock[GOOD_STONE] < 5000);
    /* A craft learned from one of theirs who knows it. */
    Person* a = &people[1];
    a->flags &= (uint8_t)~PERSON_CHILD;
    a->affinity[JOB_GLASS] = 15, a->skill[JOB_GLASS] = 0;
    for (int k = 0; k < 4; k++) a->tie[k] = 1, a->trust[k] = 40;
    soc_crafts_learn(s, 24 * 20); /* some weeks at their side */
    EXPECT(soc_knows_craft(a, JOB_GLASS));
    /* The glass goes into a window that waited for it. */
    soc_works[0] = (SocWork){.place = (uint16_t)(s + 1), .kind = WORK_WINDOW_B, .turn = 0, .x = lx + 8, .z = lz + 8,
                             .y = ground_top(lx + 8, lz + 8), .placed = WORK_CELLS};
    const Plan* p = soc_house_plan(WORK_WINDOW_B, 0);
    int window = -1;
    for (int at = 0; at < WORK_CELLS && window < 0; at++) {
        int x, y, z;
        if (soc_plan_cell(p, at, &x, &y, &z)->block == GLASS) window = at;
    }
    EXPECT(window >= 0);
    if (window < 0) return;
    soc_works[0].waits[window / 8] |= (uint8_t)(1u << (window % 8));
    int had = pl->glass;
    pl->glass = 300;
    society_works_step(0.01f);
    int wx, wy, wz;
    soc_plan_cell(p, window, &wx, &wy, &wz);
    EXPECT(block_peek(soc_works[0].x + wx, soc_works[0].y + wy, soc_works[0].z + wz) == GLASS && pl->glass == 200);
    pl->glass = had;
    /* The cook, at any fire; and the save keeps the glass. */
    Person* c = &people[2];
    c->job = JOB_COOK;
    EXPECT(society_craft_deal(2, &d) && d.give == COOKED_MEAT && d.want == RAW_MEAT);
    /* The third trade with the same player: they teach it, once; what was
     * taught is that player's. Another player starts from the start. */
    uint64_t one = me->id, other = me->id + 7;
    EXPECT(society_craft_dealt(2, one) < 0 && society_craft_dealt(2, one) < 0);
    EXPECT(society_craft_dealt(2, one) == TALK_TEACH_COOK && society_craft_dealt(2, one) < 0);
    EXPECT((society_taught(one) & (1u << JOB_COOK)) && !(society_taught(other) & (1u << JOB_COOK)));
    /* Their notebook's instructions: the craft, who taught it and their
     * village, told in the seat every TAUGHT_EVERY steps, read from the
     * world (plans.c); the build view carries it to the app. */
    {
        LandInst kept = land_insts[0];
        int village = soc_places[c->home - 1].village;
        land_insts[0].used = 1;
        snprintf(land_insts[0].name, sizeof land_insts[0].name, "Vila do Teste");
        soc_places[c->home - 1].village = 1;
        me->taught = 5, me->taught_by[0] = 0;
        notebook_taught_note(1); /* not its step: nothing told */
        EXPECT(me->taught == 5);
        notebook_taught_note(TAUGHT_EVERY);
        EXPECT(me->taught == 1 && me->taught_by[0] == 1 + c->name % DRAWN_NAMES && !strcmp(me->taught_at, "Vila do Teste") &&
               !me->taught_by[1] && !me->taught_at[LAND_NAME]);
        Seat mended = *me;
        mend_seat(&mended);
        EXPECT(mended.taught == 1 && mended.taught_by[0] == me->taught_by[0] && !strcmp(mended.taught_at, "Vila do Teste"));
        mended.taught = 99, mended.taught_by[2] = 500;
        memset(mended.taught_at + LAND_NAME, 'x', LAND_NAME);
        mend_seat(&mended);
        EXPECT(mended.taught == 0 && mended.taught_by[2] == 0 && strlen(mended.taught_at + LAND_NAME) == LAND_NAME - 1);
        land_insts[0] = kept;
        soc_places[c->home - 1].village = (uint16_t)village;
    }
    char village[LAND_NAME];
    EXPECT(society_teacher(one, JOB_COOK, village) == 1 + c->name % DRAWN_NAMES);
    EXPECT(society_craft_dealt(2, other) < 0 && c->dealt == 1);
    EXPECT(society_teacher(one, JOB_COOK, village) == 1 + c->name % DRAWN_NAMES); /* kept, though they trade with another now */
    notebook_taught_note(0); /* the cook traded since with another: still taught, and by whom is kept */
    EXPECT(me->taught == 1 && me->taught_by[0] == 1 + c->name % DRAWN_NAMES);
    EXPECT(society_craft_dealt(1, one) < 0 || people[1].job == JOB_COOK); /* one with no craft teaches nothing */
    pl->glass = 1234;
    static uint8_t buf[1 << 20];
    size_t size = society_encode(NULL);
    EXPECT(size <= sizeof buf);
    if (size > sizeof buf) return;
    society_encode(buf);
    pl->glass = 0;
    memset(soc_taught, 0, sizeof soc_taught);
    EXPECT(society_decode(buf, size) && soc_places[s].glass == 1234);
    EXPECT(society_taught(one) & (1u << JOB_COOK)); /* kept by the save */
    EXPECT(society_teacher(one, JOB_COOK, village) == 1 + c->name % DRAWN_NAMES);
    /* How the village explains those taken: by what it saw. */
    soc_places[s].taken_seen = 0, soc_places[s].taken_unseen = 0;
    EXPECT(soc_taken_talk(s) < 0);
    soc_places[s].taken_unseen = 2; /* only vanished */
    EXPECT(soc_taken_talk(s) == TALK_TAKEN_MIST && society_taken_talk(2) == TALK_TAKEN_MIST);
    soc_places[s].taken_seen = 1; /* someone saw a struggle */
    EXPECT(soc_taken_talk(s) == TALK_TAKEN_MONSTERS);
    soc_places[s].taken_seen = soc_places[s].taken_unseen = 0;
    /* A first save's records of 8 bytes: what was taught, the teacher not kept. */
    uint32_t first[3 + 2] = {12, 8, 1, soc_teach_tag(one), 1u << JOB_COOK};
    soc_taught_decode((const uint8_t*)first, sizeof first, (int16_t[SOC_PLACES]){0}, 0);
    EXPECT((society_taught(one) & (1u << JOB_COOK)) && soc_taught[0].teacher[0] == 0);
    memset(&soc_works[0], 0, sizeof soc_works[0]);
    laws_reset();
}

/* A village's great fire (works.c): built beside its middle, it burns the
 * stock's wood each day, goes out without it (the campfire leaves the
 * world) and burns again with it; out, the village feels it and asks for
 * wood; the houses face it; the save keeps it. */
static void test_society_fire(void) {
    current = "society fire";
    flat_world(0);
    world_chunks = 24;
    world_seed = 19;
    static Game g;
    game_init(&g);
    game_open_world(&g, NULL, 1);
    game_place_player(&g, 0);
    game_for(&g, me);
    creative = 0;
    reset_lampposts();
    reset_society();
    reset_land();
    int lx = 60, lz = 60, ly = ground_top(lx, lz) + 1;
    set_block(lx, ly, lz, LAMPPOST);
    int li = lamppost_at(lx, ly, lz);
    EXPECT(li >= 0);
    if (li < 0) return;
    int s = BEACONS + li;
    for (int k = 0; k < 14; k++) soc_arrive(s, 0);
    soc_recount_all();
    SocPlace* pl = &soc_places[s];
    me->body.x = lx + 0.5f, me->body.z = lz + 8.5f, me->body.y = (float)ground_top(lx, lz + 8) + 1;
    EXPECT(soc_fire_tend(s) == 0 && pl->fire == SOC_FIRE_NONE); /* no village, no fire */
    pl->village = 1; /* a village now (its land is not what this tests) */
    pl->stock[GOOD_WOOD] = 1000;
    EXPECT(soc_fire_tend(s) == 1 && pl->fire == SOC_FIRE_LIT);
    float d = sqrtf((pl->fire_x - lx) * (float)(pl->fire_x - lx) + (pl->fire_z - lz) * (float)(pl->fire_z - lz));
    EXPECT(d >= SOC_FIRE_FROM - 1 && d <= SOC_FIRE_TO + 1);
    EXPECT(block_peek(pl->fire_x, pl->fire_y, pl->fire_z) == CAMPFIRE && block_peek(pl->fire_x + 1, pl->fire_y, pl->fire_z) == STONE);
    /* A day burns its wood; with none, it goes out, and they ask for wood. */
    soc_fire_account(s, 24);
    EXPECT(pl->stock[GOOD_WOOD] == 1000 - SOC_FIRE_WOOD && pl->fire == SOC_FIRE_LIT);
    pl->stock[GOOD_WOOD] = 0;
    soc_fire_account(s, 24);
    EXPECT(pl->fire == SOC_FIRE_OUT && block_peek(pl->fire_x, pl->fire_y, pl->fire_z) == AIR);
    EXPECT(soc_fire_talk(s, 0) == TALK_FIRE_OUT);
    int i = -1;
    for (int k = 0; k < SOC_PEOPLE_MOST && i < 0; k++)
        if (people[k].home == s + 1) i = k;
    people[i].helped_day = 0, people[i].hungry = 0, people[i].sick = 0;
    pl->stock[GOOD_FOOD] = 100000, pl->homes = 10, pl->latrines = 5, pl->comfort = 50, pl->lights = 10;
    int thing, n;
    EXPECT(society_need(i) == NEED_WARMTH);
    society_need_wants(i, NEED_WARMTH, &thing, &n);
    EXPECT(thing == WOOD && n > 0);
    /* Wood again: it burns, the campfire back. */
    pl->stock[GOOD_WOOD] = 1000;
    soc_fire_account(s, 24);
    EXPECT(pl->fire == SOC_FIRE_LIT && block_peek(pl->fire_x, pl->fire_y, pl->fire_z) == CAMPFIRE);
    /* A player breaks the campfire: it gives them nothing (step.c asks
     * society_fire_at), and the fire is out, not put back for free, until
     * the village's wood lights it again. */
    EXPECT(society_fire_at(pl->fire_x, pl->fire_y, pl->fire_z, NULL) == 2 && society_fire_at(pl->fire_x + 1, pl->fire_y, pl->fire_z - 1, NULL) == 1 &&
           !society_fire_at(pl->fire_x + 2, pl->fire_y, pl->fire_z, NULL) && !society_fire_at(pl->fire_x, pl->fire_y + 1, pl->fire_z, NULL));
    set_block(pl->fire_x, pl->fire_y, pl->fire_z, AIR);
    society_fire_broken(pl->fire_x, pl->fire_y, pl->fire_z);
    EXPECT(pl->fire == SOC_FIRE_OUT);
    soc_fire_tend(s);
    EXPECT(block_peek(pl->fire_x, pl->fire_y, pl->fire_z) == AIR);
    pl->stock[GOOD_WOOD] = 1000;
    soc_fire_account(s, 24);
    EXPECT(pl->fire == SOC_FIRE_LIT && pl->stock[GOOD_WOOD] == 1000 - SOC_FIRE_WOOD - SOC_FIRE_KINDLE &&
           block_peek(pl->fire_x, pl->fire_y, pl->fire_z) == CAMPFIRE);
    /* A ring's stone broken comes back with nothing given: the village's. */
    set_block(pl->fire_x - 1, pl->fire_y, pl->fire_z, AIR);
    soc_fire_tend(s);
    EXPECT(block_peek(pl->fire_x - 1, pl->fire_y, pl->fire_z) == STONE && pl->fire == SOC_FIRE_LIT);
    /* Far from everyone, in a world whose works wait for a player, only the
     * fire's state changes; its blocks follow when someone comes. */
    int far_was = soc_works_far;
    soc_works_far = SOC_WORKS_FAR_WAIT;
    float near_x = me->body.x, near_z = me->body.z;
    me->body.x = near_x + 300, me->body.z = near_z + 300;
    pl->stock[GOOD_WOOD] = 0;
    soc_fire_account(s, 24);
    EXPECT(pl->fire == SOC_FIRE_OUT && block_peek(pl->fire_x, pl->fire_y, pl->fire_z) == CAMPFIRE);
    soc_fire_tend(s);
    EXPECT(block_peek(pl->fire_x, pl->fire_y, pl->fire_z) == CAMPFIRE); /* nobody near: it waits */
    me->body.x = near_x, me->body.z = near_z;
    soc_fire_tend(s);
    EXPECT(block_peek(pl->fire_x, pl->fire_y, pl->fire_z) == AIR);
    soc_works_far = far_was;
    /* Out, the fire keeps the houses off: none may stand over its ring
     * or the block round it. */
    int over = 0;
    for (int x0 = pl->fire_x - 2 - WORK_SX + 1; x0 <= pl->fire_x + 2; x0++)
        for (int z0 = pl->fire_z - 2 - WORK_SZ + 1; z0 <= pl->fire_z + 2; z0++) {
            int y;
            over += soc_work_site_fits(s, x0, z0, 0, &y);
        }
    EXPECT(over == 0);
    pl->stock[GOOD_WOOD] = 1000;
    soc_fire_account(s, 24);
    EXPECT(pl->fire == SOC_FIRE_LIT && block_peek(pl->fire_x, pl->fire_y, pl->fire_z) == CAMPFIRE);
    /* The houses going up leave the fire its wood. */
    int living = 0;
    for (int k = 0; k < SOC_PEOPLE_MOST; k++)
        if (people[k].home == s + 1) living++, people[k].sick = 0, people[k].hungry = 0;
    pl->people = (uint16_t)living;
    pl->homes = 0, pl->building = 0, pl->stock[GOOD_WOOD] = SOC_FIRE_WOOD + 20, pl->stock[GOOD_FOOD] = 100000;
    day_count = 3;
    pl->hour = soc_hour_now() - 24;
    soc_account(s, soc_hour_now());
    EXPECT(pl->fire == SOC_FIRE_LIT && pl->building > 0); /* the builders wanted more than there was */
    /* Someone's land is not for it. */
    {
        int y, x = 0, z = 0, why = 0, free_fits = 0;
        for (int t = 0; t < 400 && !free_fits; t++) /* a site that fits, free */
            x = lx - 10 + t % 20, z = lz - 10 + t / 20, free_fits = soc_fire_fits(s, x, z, &y);
        EXPECT(free_fits);
        int16_t rect[4] = {(int16_t)(x - 3), (int16_t)(z - 3), (int16_t)(x + 3), (int16_t)(z + 3)};
        int claim = land_claim_new(land_person(me->id), land_claim_at(x, z), rect, &why); /* inside whatever holds it */
        EXPECT(claim >= 0);
        EXPECT(!soc_fire_fits(s, x, z, &y));
        reset_land();
    }
    /* The houses face it. */
    int x0 = pl->fire_x + 8, z0 = pl->fire_z - 2;
    EXPECT(soc_work_facing(s, x0, z0) == 3); /* the fire to their -x */
    /* Kept by the save. */
    static uint8_t buf[1 << 20];
    size_t size = society_encode(NULL);
    EXPECT(size <= sizeof buf);
    if (size > sizeof buf) return;
    society_encode(buf);
    int fx = pl->fire_x, fy = pl->fire_y, fz = pl->fire_z;
    pl->fire = SOC_FIRE_NONE;
    EXPECT(society_decode(buf, size) && soc_places[s].fire == SOC_FIRE_LIT && soc_places[s].fire_x == fx && soc_places[s].fire_y == fy &&
           soc_places[s].fire_z == fz);
    /* A save of 80-byte place records (before the fire and the taken told
     * apart) reads them as none: no fire, nobody seen taken or not. */
    pl = &soc_places[s];
    pl->taken_seen = 3, pl->taken_unseen = 2;
    pl->glass = 77;
    size = society_encode(NULL);
    society_encode(buf);
    static uint8_t old[1 << 20];
    SocietyHead head;
    memcpy(&head, buf, sizeof head);
    uint32_t was = head.place_size;
    EXPECT(was > 80);
    head.place_size = 80;
    memcpy(old, &head, sizeof head);
    size_t o = sizeof head, rest = sizeof head + (size_t)head.places * was;
    for (uint32_t k = 0; k < head.places; k++, o += 80) memcpy(old + o, buf + sizeof head + k * was, 80);
    memcpy(old + o, buf + rest, size - rest);
    o += size - rest;
    pl->fire = SOC_FIRE_LIT, pl->taken_seen = pl->taken_unseen = 9;
    EXPECT(society_decode(old, o));
    pl = &soc_places[s];
    EXPECT(pl->fire == SOC_FIRE_NONE && !pl->taken_seen && !pl->taken_unseen && pl->glass == 77); /* the rest as it was */
    EXPECT(society_decode(buf, size) && soc_places[s].taken_seen == 3 && soc_places[s].taken_unseen == 2); /* the whole record keeps them */
    /* What they saw fades: some days on, they tell it less. */
    pl = &soc_places[s];
    pl->stock[GOOD_FOOD] = 1000000, pl->stock[GOOD_WOOD] = 100000;
    day_count = 40;
    pl->hour = soc_hour_now() - 24 * 12;
    soc_account(s, soc_hour_now());
    EXPECT(pl->taken_seen < 3 && pl->taken_unseen < 2);
}

/* On the game's own terrain (hills, slopes) most sanctuaries made villages
 * find a site for their fire: a step of a block is filled up to level. */
static void test_society_fire_ground(void) {
    current = "society fire, the game's ground";
    int was = world_new_default, places = 0, fires = 0;
    world_new_default = TERRAIN_GEOGRAPHY;
    for (int seed = 1; seed <= 10; seed++) {
        flat_world(0);
        world_new_default = TERRAIN_GEOGRAPHY;
        world_chunks = 24;
        world_seed = (uint32_t)seed * 7919u;
        static Game g;
        game_init(&g);
        game_open_world(&g, NULL, 1);
        game_place_player(&g, 0);
        game_for(&g, me);
        reset_society();
        reset_land();
        for (int k = 0; k < BEACONS; k++) {
            if (beacon_x[k] <= 0 || beacon_z[k] <= 0) continue;
            int dry = 0, round = 0; /* a sanctuary in the sea or a lake has no ground for a fire, nor for houses */
            for (int dx = -SOC_FIRE_TO; dx <= SOC_FIRE_TO; dx++)
                for (int dz = -SOC_FIRE_TO; dz <= SOC_FIRE_TO; dz++) {
                    int top = soc_work_top(beacon_x[k] + dx, beacon_z[k] + dz, 3);
                    round++;
                    dry += top >= 1 && soc_work_ground(block_peek(beacon_x[k] + dx, top, beacon_z[k] + dz));
                }
            if (dry * 2 < round) continue;
            SocPlace* pl = &soc_places[k];
            pl->village = 1, pl->stock[GOOD_WOOD] = 1000;
            me->body.x = beacon_x[k] + 0.5f, me->body.z = beacon_z[k] + 8.5f;
            me->body.y = (float)ground_top(beacon_x[k], beacon_z[k] + 8) + 1;
            places++;
            soc_fire_tend(k);
            fires += pl->fire != SOC_FIRE_NONE;
            if (pl->fire == SOC_FIRE_NONE) EXPECT(soc_fire_wait[k] == SOC_FIRE_WAIT); /* no site: it waits before looking again */
        }
    }
    printf("  %d of %d sanctuaries on dry ground (the game's terrain) found a site for their fire\n", fires, places);
    EXPECT(places >= 20 && fires * 10 >= places * 9);
    world_new_default = was;
    flat_world(0);
}

static void test_society_needs(void) {
    current = "society needs";
    flat_world(0);
    world_chunks = 24;
    world_seed = 5;
    static Game g;
    game_init(&g);
    game_open_world(&g, NULL, 1);
    game_place_player(&g, 0);
    game_for(&g, me);
    creative = 0;
    reset_lampposts();
    reset_society();
    survivor_count = 0;
    int lx = 100, lz = 100, ly = ground_top(lx, lz) + 1;
    set_block(lx, ly, lz, LAMPPOST);
    int i = lamppost_at(lx, ly, lz);
    EXPECT(i >= 0);
    if (i < 0) return;
    int s = BEACONS + i;
    for (int k = 0; k < 20; k++) soc_arrive(s, 0);
    soc_recount_all();
    SocPlace* pl = &soc_places[s];
    /* Hungry: food first, the food they like. */
    pl->stock[GOOD_FOOD] = 0;
    people[0].hungry = 30;
    int thing, n;
    EXPECT(society_need(0) == NEED_FOOD);
    society_need_wants(0, NEED_FOOD, &thing, &n);
    EXPECT(thing == soc_foods[people[0].likes % 4] && n == 3);
    /* Fed and housed, the others: no latrine for twenty (the careful ask
     * it first), no comfort, no light. */
    pl->stock[GOOD_FOOD] = 100000;
    people[0].hungry = 0;
    pl->homes = 10;
    int asks[SOC_NEEDS] = {0};
    for (int k = 0; k < 20; k++) asks[society_need(k)]++;
    EXPECT(asks[NEED_FOOD] == 0 && asks[NEED_SHELTER] == 0 && asks[NEED_HYGIENE] > 0 && asks[NEED_NONE] < 20);
    /* A body to talk to, by the Lamp-post. */
    me->body.x = lx + 3.5f, me->body.z = lz + 0.5f, me->body.y = (float)ground_top(lx + 3, lz) + 1;
    soc_bodies_timer = 0;
    society_bodies();
    EXPECT(survivor_count > 0);
    if (survivor_count == 0) return;
    int who = survivors[0].person - 1;
    Survivor* b = &survivors[0];
    b->body.x = me->body.x + 1, b->body.z = me->body.z, b->body.y = me->body.y;
    /* A latrine is a work: not done, they say it again; dug, it is met. */
    people[who].trait[TRAIT_CAREFUL] = 15;
    people[who].trait[TRAIT_BRAVE] = 15;
    pl->comfort = 20; /* only the latrine missing */
    EXPECT(society_need(who) == NEED_HYGIENE && request_open(b) && request_of(b).want == AIR);
    int heard = me->heard_count;
    EXPECT(!make_deal(0, 0, me->body.x, me->body.z) && me->heard_count == heard + 1 && me->heard.kind == TALK_NEED + NEED_HYGIENE - 1);
    int px = (int)floorf(b->body.x) + 3, pz = (int)floorf(b->body.z), top = ground_top(px, pz);
    set_block(px, top, pz, AIR);
    set_block(px, top + 1, pz, PLANKS);
    set_form(px, top + 1, pz, MAKE_FORM(SHAPE_HALF, DIR_PZ, 0));
    EXPECT(!soc_latrine_near(px, top + 1, pz)); /* a pit one deep under it is not one */
    set_block(px, top - 1, pz, AIR);
    EXPECT(soc_latrine_near(px, top + 1, pz));
    people[who].job = JOB_WOOD;
    pl->stock[GOOD_WOOD] = 5000;
    int wood = me->inventory[WOOD], faith = people[who].faith;
    EXPECT(make_deal(0, 0, me->body.x, me->body.z) && me->heard.kind == TALK_THANKS);
    EXPECT(pl->latrines == 1 && (people[who].flags & PERSON_OWES) && people[who].faith == faith + 8);
    EXPECT(me->inventory[WOOD] == wood + 2 && pl->stock[GOOD_WOOD] == 4800); /* their trade's, from the stock */
    EXPECT(society_need(who) == NEED_NONE && !request_open(b)); /* one a day */
    /* A bargain is the favour paid: owed, they take the work; then not. */
    soc_asking = SOC_ASK_BARGAIN;
    EXPECT(society_ask_job(who, JOB_WATCH) == 1 && !(people[who].flags & PERSON_OWES) && people[who].job == JOB_WATCH);
    EXPECT(society_ask_job(who, JOB_FOOD) == 0);
    soc_asking = SOC_ASK_SUGGEST;
    /* A thing: comfort, by the one who asks it. */
    day_count += 1;
    pl->comfort = 0;
    pl->latrines = 3;
    people[who].trait[TRAIT_BRAVE] = 15;
    people[who].mood = 100;
    EXPECT(society_need(who) == NEED_COMFORT);
    Deal d = request_of(b);
    EXPECT(d.want == WOOL || d.want == GLASS);
    me->inventory[d.want] = 0;
    EXPECT(!make_deal(0, 0, me->body.x, me->body.z)); /* not carried */
    me->inventory[d.want] = (uint16_t)d.want_n;
    EXPECT(make_deal(0, 0, me->body.x, me->body.z) && me->inventory[d.want] == 0 && pl->comfort == 1);
    /* A light by them is an action. */
    day_count += 1;
    pl->comfort = 20;
    people[who].trait[TRAIT_BRAVE] = 0;
    pl->lights = 0;
    EXPECT(society_need(who) == NEED_SAFETY);
    int ex = (int)floorf(b->body.x), ez = (int)floorf(b->body.z) - 2;
    int had_light = soc_light_near((int)floorf(b->body.x), (int)floorf(b->body.y), (int)floorf(b->body.z));
    if (!had_light) EXPECT(!make_deal(0, 0, me->body.x, me->body.z));
    set_block(ex, ground_top(ex, ez) + 1, ez, LAMP);
    EXPECT(make_deal(0, 0, me->body.x, me->body.z) && pl->lights == 1);
    /* Sanitation: with no latrine, some fall sick and work at half; with
     * enough, it passes. */
    pl->latrines = 0;
    pl->stock[GOOD_FOOD] = 10000000;
    pl->hour = -1;
    day_time = 0.5f;
    society_hours(14 * 24, 60);
    int sick = 0, living = 0;
    for (int k = 0; k < SOC_PEOPLE_MOST; k++)
        if (people[k].home == s + 1) living++, sick += people[k].sick > 0;
    int ever = 0;
    for (int k = 0; k < SOC_PEOPLE_MOST; k++)
        for (int m = 0; m < 4; m++) ever += people[k].home == s + 1 && people[k].memory[m] == MEM_SICK;
    EXPECT(living > 0 && ever > 0);
    pl->latrines = (uint16_t)(living / SOC_LATRINE_EACH + 1);
    society_hours(5 * 24, 60);
    sick = 0;
    for (int k = 0; k < SOC_PEOPLE_MOST; k++) sick += people[k].home == s + 1 && people[k].sick > 0;
    EXPECT(sick == 0);
    /* Kept in the save: what was done for them, and the favour. */
    people[who].flags |= PERSON_OWES;
    char path[1024];
    snprintf(path, sizeof path, "%s", tmp_path("needs.hpbw"));
    unlink(path);
    uint16_t latrines = pl->latrines, lights = pl->lights;
    EXPECT(save_world(path));
    reset_society();
    EXPECT(load_world(path));
    int back = lamppost_at(lx, ly, lz);
    EXPECT(back >= 0 && soc_places[BEACONS + back].latrines == latrines && soc_places[BEACONS + back].lights == lights);
    int owes = 0;
    for (int k = 0; k < SOC_PEOPLE_MOST; k++) owes += (people[k].flags & PERSON_OWES) != 0;
    EXPECT(owes > 0);
    unlink(path);
    unlink(beside(path, ".old"));
    reset_lampposts();
    reset_society();
    survivor_count = 0;
}

/* The Collectors take whoever is out of the light at night (The night,
 * society.c): those sleeping out past the fire, fewer with lights put for
 * them; none when nothing may attack; some come back of a morning; a body
 * caught out of the light near a player is taken there and then. */
static int society_night_taken(int seed, int lights, int limit) {
    flat_world(0);
    world_chunks = 24;
    world_seed = seed;
    static Game g;
    game_init(&g);
    game_open_world(&g, NULL, 1);
    game_place_player(&g, 0);
    game_for(&g, me);
    me->body.x = 10, me->body.z = 10; /* far: only the account */
    reset_lampposts();
    reset_society();
    survivor_count = 0;
    int lx = 150, lz = 150, ly = ground_top(lx, lz) + 1;
    set_block(lx, ly, lz, LAMPPOST);
    int i = lamppost_at(lx, ly, lz);
    if (i < 0) return -1;
    int s = BEACONS + i;
    for (int k = 0; k < 40; k++) soc_arrive(s, 0);
    soc_recount_all();
    SocPlace* pl = &soc_places[s];
    pl->stock[GOOD_FOOD] = 10000000;
    pl->stock[GOOD_WOOD] = 10000000;
    pl->lights = (uint16_t)lights;
    night_limit = limit;
    day_count = 2;
    day_time = 0.5f;
    society_hours(7 * 24, 2);
    night_limit = 10;
    return pl->taken;
}

static void test_society_night(void) {
    current = "society night";
    int dark = society_night_taken(3, 0, 10), lit = society_night_taken(3, 40, 10), safe = society_night_taken(3, 0, 0);
    printf("  the night: %d of 40 taken in a week with no lights put, %d with, %d with nothing that attacks\n", dark, lit, safe);
    EXPECT(dark > 0 && lit < dark && safe == 0);
    /* Taken counted; brought back, some of them, of a morning. */
    society_night_taken(3, 0, 10);
    int place = -1;
    for (int k = 0; k < LAMPPOSTS_MOST && place < 0; k++)
        if (lamppost_here[k]) place = BEACONS + k;
    EXPECT(place >= 0);
    if (place < 0) return;
    SocPlace* pl = &soc_places[place];
    int taken = pl->taken;
    EXPECT(taken == dark);
    night_limit = 0;
    society_hours(30 * 24, 2);
    int rescued = 0;
    for (int k = 0; k < SOC_PEOPLE_MOST; k++)
        for (int m = 0; m < 4; m++) rescued += people[k].home == place + 1 && people[k].memory[m] == MEM_RESCUED;
    EXPECT(pl->taken < taken && rescued > 0);
    night_limit = 10;
    /* Near a player: a body out of the light, a creature of the night on it. */
    int lx = lamppost_x[place - BEACONS], lz = lamppost_z[place - BEACONS];
    me->body.x = lx + 3.5f, me->body.z = lz + 0.5f, me->body.y = (float)ground_top(lx + 3, lz) + 1;
    soc_bodies_timer = 0;
    society_bodies();
    EXPECT(survivor_count > 0);
    if (survivor_count == 0) return;
    Survivor* b = &survivors[0];
    int who = b->person - 1, before = soc_places[place].people, was_taken = soc_places[place].taken;
    b->body.x = lx + 30.5f, b->body.z = lz + 0.5f, b->body.y = (float)ground_top(lx + 30, lz) + 1; /* out past the light */
    Creature* hunter = &night_of(0)[0];
    memset(hunter, 0, sizeof *hunter);
    hunter->kind = KIND_NIGHT, hunter->alive = 1;
    hunter->x = b->body.x + 0.5f, hunter->y = b->body.y, hunter->z = b->body.z;
    for (uint32_t t = 0; t < 16 && people[who].home; t++) folk_step(b, 1.0f / 30, 1, t);
    EXPECT(!people[who].home && soc_places[place].people == before - 1 && soc_places[place].taken == was_taken + 1);
    hunter->alive = 0;
    reset_lampposts();
    reset_society();
    survivor_count = 0;
}

/* A sanctuary with enough people is a village (The village, society.c):
 * an institution with a mayor its people elect, open land as wide as it,
 * and its houses as lots of its residents (closed, played together), up
 * to the world's limits; elections when due; a lot passes on when its
 * owner is gone; too few, and it ends; all kept in the save. */
/* A new world's society choices from the app (society_options): taken in
 * range, the rest left at the defaults. */
static void test_society_options(void) {
    current = "society options";
    reset_society();
    society_options("ask=2 people=8 election=40 lots=16");
    EXPECT(soc_asking == SOC_ASK_COMMAND);
    EXPECT(soc_settings.village_people == 8 && soc_settings.election_days == 40 && soc_settings.lots_most == 16);
    reset_society();
    society_options("ask=9 people=-1 election=0 lots=999 junk villages=3");
    EXPECT(soc_asking == SOC_ASK_SUGGEST);
    EXPECT(soc_settings.village_people == soc_defaults.village_people && soc_settings.election_days == soc_defaults.election_days);
    EXPECT(soc_settings.lots_most == soc_defaults.lots_most && soc_settings.villages_most == soc_defaults.villages_most);
    society_options(NULL);
    reset_society();
}

static void test_society_village(void) {
    current = "society village";
    flat_world(0);
    world_chunks = 24;
    world_seed = 13;
    static Game g;
    game_init(&g);
    game_open_world(&g, NULL, 1);
    game_place_player(&g, 0);
    game_for(&g, me);
    me->id = 4242;
    me->body.x = 10, me->body.z = 10;
    creative = 0;
    reset_land();
    reset_lampposts();
    reset_society();
    survivor_count = 0;
    int lx = 200, lz = 200, ly = ground_top(lx, lz) + 1;
    set_block(lx, ly, lz, LAMPPOST);
    int i = lamppost_at(lx, ly, lz);
    EXPECT(i >= 0);
    if (i < 0) return;
    lamppost_level[i] = 2;
    int s = BEACONS + i;
    SocPlace* pl = &soc_places[s];
    day_count = 3;
    day_time = 0.5f;
    society_hours(1, 3000); /* its land counted */
    for (int k = 0; k < 11; k++) soc_arrive(s, 0);
    soc_recount_all();
    pl->stock[GOOD_FOOD] = 10000000;
    pl->stock[GOOD_WOOD] = 10000000;
    pl->homes = 5;
    pl->room = 200;
    night_limit = 0;
    society_hours(2, 60);
    EXPECT(pl->village == 0); /* eleven are not a village */
    soc_arrive(s, 0);
    soc_recount_all();
    society_hours(6, 60);
    int v = pl->village - 1;
    EXPECT(v >= 0 && land_insts[v].used && land_same_name(land_insts[v].name, "Vila 0") == 0);
    if (v < 0) return;
    char name[LAND_NAME];
    snprintf(name, sizeof name, "Vila %d", s + 1);
    uint64_t mayor = land_insts[v].office[0].holder;
    EXPECT(land_same_name(land_insts[v].name, name) && land_same_name(land_insts[v].office[0].title, "prefeito"));
    EXPECT(soc_person_of(mayor) >= 0 && people[soc_person_of(mayor)].home == s + 1);
    int c = soc_village_claim_of(v);
    EXPECT(c >= 0 && land_claims[c].rule[LAND_BUILD] == LAND_ANYONE && land_claim_at(lx + 3, lz) >= 0);
    /* Its houses, lots of different residents, no more than it has houses. */
    int lots = 0, owners_differ = 1;
    uint64_t seen[16] = {0};
    for (int k = 0; k < land_claim_count; k++) {
        if (!land_claims[k].used || land_claims[k].parent != c) continue;
        EXPECT(land_claims[k].owner.kind == LP_PERSON && land_claims[k].rule[LAND_BUILD] == LAND_PEOPLE);
        for (int q = 0; q < lots && q < 16; q++) owners_differ &= seen[q] != land_claims[k].owner.person;
        if (lots < 16) seen[lots] = land_claims[k].owner.person;
        lots++;
    }
    EXPECT(lots == 5 && owners_differ);
    /* Played together: anyone builds in the village, nobody in a resident's lot. */
    int lot = -1;
    for (int k = 0; k < land_claim_count && lot < 0; k++)
        if (land_claims[k].used && land_claims[k].parent == c) lot = k;
    shared_world = 1;
    land_host_seat = NULL;
    if (lot >= 0) {
        int ox = land_claims[lot].rect[0][0] + 2, oz = land_claims[lot].rect[0][1] + 2;
        EXPECT(!land_lets(me, ox, 5, oz, LAND_BREAK));
    }
    int fx = -1, fz = -1;
    for (int dx = -20; dx <= 20 && fx < 0; dx++) /* a column of the village in no lot */
        if (land_claim_at(lx + dx, lz + 20) == c) fx = lx + dx, fz = lz + 20;
    EXPECT(fx >= 0 && land_lets(me, fx, 5, fz, LAND_BUILD));
    /* Its residents live there: no player ever comes to a lot, and it is
     * still theirs past the days after which land counts as left, even
     * where left land goes back to free land. */
    if (lot >= 0) {
        int absent = land_config.absent_days, left = land_config.left;
        long today = (long)day_count;
        land_config.absent_days = 2, land_config.left = LAND_LEFT_FREES;
        day_count += 5;
        society_hours(1, 60);
        land_tick();
        EXPECT(land_claims[lot].used && land_claims[lot].rule[LAND_BUILD] == LAND_PEOPLE && soc_village_claim_of(v) == c);
        day_count = today;
        society_hours(1, 60);
        land_config.absent_days = absent, land_config.left = left;
    }
    /* The world's choices, by command. */
    EXPECT(land_command(NULL, "sociedade vila eleicao 30", lx, lz) && soc_settings.election_days == 30);
    EXPECT(land_command(NULL, "society village lots 2", lx, lz) && soc_settings.lots_most == 2);
    EXPECT(land_command(NULL, "sociedade vila pessoas muitas", lx, lz) && soc_settings.village_people == 12); /* not a number: as it was */
    shared_world = 0;
    soc_settings.lots_most = 8;
    /* A player who did much for them, trusted, is elected when it is due. */
    pl->friend_lo = (uint32_t)me->id, pl->friend_hi = 0, pl->friend_helps = 60;
    for (int k = 0; k < SOC_PEOPLE_MOST; k++)
        if (people[k].home == s + 1) people[k].faith = 250;
    int voted = pl->voted;
    society_hours(29 * 24, 4);
    EXPECT(pl->voted == voted); /* not yet: thirty days */
    society_hours(2 * 24, 4);
    EXPECT(pl->voted > voted && land_insts[v].office[0].holder == me->id);
    /* A lot's owner gone: it passes to another who has none. */
    pl->friend_helps = 0;
    for (int k = 0; k < SOC_PEOPLE_MOST; k++)
        if (people[k].home == s + 1) people[k].faith = 128;
    lot = -1;
    for (int k = 0; k < land_claim_count && lot < 0; k++)
        if (land_claims[k].used && land_claims[k].parent == c) lot = k;
    uint64_t had = lot >= 0 ? land_claims[lot].owner.person : 0;
    if (soc_person_of(had) >= 0) soc_take(soc_person_of(had));
    society_hours(2, 60);
    EXPECT(lot >= 0 && (!land_claims[lot].used || (land_claims[lot].owner.person != had && soc_person_of(land_claims[lot].owner.person) >= 0)));
    /* Kept in the save, the village, its lots and the choices. */
    char path[1024];
    snprintf(path, sizeof path, "%s", tmp_path("village.hpbw"));
    unlink(path);
    EXPECT(save_world(path));
    reset_land();
    reset_society();
    EXPECT(load_world(path));
    int back = lamppost_at(lx, ly, lz);
    EXPECT(back >= 0 && soc_places[BEACONS + back].village == v + 1 && soc_is_village[v] && soc_settings.election_days == 30);
    EXPECT(soc_village_claim_of(v) >= 0 && soc_lots_in_world() > 0 && soc_person_of(land_insts[v].office[0].holder) < 0);
    unlink(path);
    unlink(beside(path, ".old"));
    /* Too few people: the village ends, and its land goes back. */
    if (back >= 0) {
        s = BEACONS + back;
        pl = &soc_places[s];
        for (int k = 0; k < SOC_PEOPLE_MOST; k++)
            if (people[k].home == s + 1 && soc_places[s].people > 4) soc_take(k);
        society_hours(2, 60);
        EXPECT(pl->village == 0 && !land_insts[v].used && soc_village_claim_of(v) < 0 && soc_lots_in_world() == 0);
    }
    night_limit = 10;
    me->id = 0;
    reset_land();
    reset_lampposts();
    reset_society();
    survivor_count = 0;
}

/* A hash of the whole society: who everyone is and every account. */
static uint32_t society_sum(void) {
    uint32_t h = 2166136261u;
    const uint8_t* b = (const uint8_t*)people;
    for (size_t k = 0; k < sizeof people; k++) h = (h ^ b[k]) * 16777619u;
    b = (const uint8_t*)soc_places;
    for (size_t k = 0; k < sizeof soc_places; k++) h = (h ^ b[k]) * 16777619u;
    return h;
}

/* The society: 500 people in ten
 * sanctuaries for a week of play. They work, eat, build, come and go by
 * the same sums each time (the same end twice), and the step is cheap. */
static void society_week(uint32_t* sum, int* living, int* homes, double* most_ms, double* mean_ms) {
    flat_world(0);
    world_chunks = 24;
    world_seed = 11;
    static Game g;
    game_init(&g);
    game_open_world(&g, NULL, 1);
    game_place_player(&g, 0);
    game_for(&g, me);
    creative = 0;
    reset_lampposts();
    reset_land(); /* no village of a run before */
    reset_society();
    for (int k = 0; k < 10; k++) {
        int x = 40 + (k % 5) * 76, z = 90 + (k / 5) * 190, y = ground_top(x, z) + 1;
        set_block(x, y, z, LAMPPOST);
        int i = lamppost_at(x, y, z);
        if (i < 0) continue;
        lamppost_level[i] = 3;
    }
    day_count = 2;
    day_time = 0.5f;
    society_hours(1, 2000); /* the first accounts, and the land counted */
    for (int i = 0; i < LAMPPOSTS_MOST; i++)
        for (int k = 0; lamppost_here[i] && k < 50; k++) soc_arrive(BEACONS + i, 60);
    soc_recount_all();
    double most = 0, all = 0;
    int steps = 0;
    for (int h = 0; h < 7 * 24; h++) {
        int at = (int)day_count * 24 + (int)floorf(day_time * 24.0f) + 1;
        day_count = (uint32_t)(at / 24);
        day_time = (at % 24 + 0.5f) / 24.0f;
        for (int t = 0; t < 40; t++) {
            double start = now_ms();
            society_step();
            double took = now_ms() - start;
            most = took > most ? took : most;
            all += took;
            steps++;
        }
    }
    *sum = society_sum();
    *living = soc_people_count;
    *homes = 0;
    for (int s = 0; s < SOC_PLACES; s++) *homes += soc_places[s].homes;
    *most_ms = most;
    *mean_ms = all / steps;
}

/* The square's owner as soc_square_is told it before it kept what it asks
 * of every sanctuary for a count (soc_seen): asked again each time. */
static int soc_square_was(int s, float x, float z, float d2) {
    for (int k = 0; k < BEACONS; k++) {
        if (k == s || !beacon_lit(k)) continue;
        float r = beacon_radius(k), dx = beacon_x[k] + 0.5f - x, dz = beacon_z[k] + 0.5f - z, e = dx * dx + dz * dz;
        if (e < r * r && (e < d2 || (e == d2 && k < s))) return 0;
    }
    for (int i = 0; i < LAMPPOSTS_MOST; i++) {
        int o = BEACONS + i;
        if (o == s || !lamppost_here[i]) continue;
        float r = lamppost_radius(i), dx = lamppost_x[i] + 0.5f - x, dz = lamppost_z[i] + 0.5f - z, e = dx * dx + dz * dz;
        if (e < r * r && (e < d2 || (e == d2 && o < s))) return 0;
    }
    return 1;
}

/* Counting a sanctuary's land keeps what it asks of the others (lit
 * beacons, Lamp-posts' reach, the zone map's lists) for the count: every
 * square goes to the same place as when each was asked again, with
 * beacons lit, Lamp-posts of every level overlapping, some still growing. */
static void test_society_land_owner(void) {
    current = "society land owner";
    flat_world(0);
    world_chunks = 12;
    world_seed = 21;
    static Game g;
    game_init(&g);
    game_open_world(&g, NULL, 1);
    game_place_player(&g, 0);
    game_for(&g, me);
    reset_lampposts();
    for (int k = 0; k < BEACONS; k += 2)
        if (beacon_y[k] >= 0) set_block(beacon_x[k], beacon_y[k], beacon_z[k], BEACON_ON);
    play_seconds = 1000;
    for (int k = 0; k < 40; k++) {
        int x = 8 + (int)(hash3(k, 1, 4) % (uint32_t)(WX - 16)), z = 8 + (int)(hash3(k, 2, 4) % (uint32_t)(WZ - 16));
        int y = ground_top(x, z) + 1;
        set_block(x, y, z, LAMPPOST);
        int i = lamppost_at(x, y, z);
        if (i < 0) continue;
        lamppost_level[i] = k % WARD_STEPS;
        lamppost_grew_at[i] = k % 3 ? 0 : (float)(play_seconds - 20); /* some still growing */
    }
    int squares = 0, same = 0, others = 0;
    for (int s = 0; s < SOC_PLACES; s++) {
        if (!soc_active(s)) continue;
        float cx, cz, r = soc_radius(s);
        soc_center(s, &cx, &cz);
        if (r <= 0) continue;
        soc_seen_begin();
        for (float x = floorf((cx - r) / SOC_CELL) * SOC_CELL + SOC_CELL / 2.0f; x < cx + r; x += SOC_CELL)
            for (float z = floorf((cz - r) / SOC_CELL) * SOC_CELL + SOC_CELL / 2.0f; z < cz + r; z += SOC_CELL) {
                float dx = x - cx, dz = z - cz, d2 = dx * dx + dz * dz;
                if (d2 >= r * r || x < 0 || z < 0 || x >= WX || z >= WZ) continue;
                int now = soc_square_is(s, x, z, d2), was = soc_square_was(s, x, z, d2);
                squares++, same += now == was, others += !was;
            }
    }
    EXPECT(squares > 1000 && same == squares && others > 100); /* and some squares are another's */
    reset_lampposts();
}

static void test_society(void) {
    current = "society";
    uint32_t sum[2];
    int living[2], homes[2];
    double most[2], mean[2];
    for (int run = 0; run < 2; run++) society_week(&sum[run], &living[run], &homes[run], &most[run], &mean[run]);
    EXPECT(sum[0] == sum[1] && living[0] == living[1]); /* the same end twice */
    EXPECT(living[0] >= 450 && living[0] <= SOC_PEOPLE_MOST); /* they feed themselves; more come each morning */
    EXPECT(homes[0] > 0); /* and build */
    int working = 0, children = 0, hungry = 0, curious = 0;
    for (int i = 0; i < SOC_PEOPLE_MOST; i++) {
        const Person* p = &people[i];
        if (!p->home) continue;
        working += p->job != JOB_NONE;
        children += (p->flags & PERSON_CHILD) != 0;
        hungry += p->hungry > 0;
        curious += (p->flags & PERSON_CURIOUS) != 0;
    }
    EXPECT(working + children == living[0] && hungry < living[0] / 10 && curious > 0 && curious < living[0] / 4);
    for (int s = 0; s < SOC_PLACES; s++) EXPECT(soc_places[s].stock[GOOD_FOOD] >= 0 && soc_places[s].stock[GOOD_WOOD] >= 0);
    printf("  society: %d people, %d houses after a week; a step %.4f ms on average, %.3f ms at most (this machine)\n",
           living[0], homes[0], mean[0], most[0]);
    /* A world from before version 30 with people counted by its Lamp-posts
     * and none of the society: they become people, nobody else. */
    reset_society();
    int first = -1;
    for (int i = 0; i < LAMPPOSTS_MOST && first < 0; i++)
        if (lamppost_here[i]) first = i;
    memset(lamppost_people, 0, sizeof lamppost_people);
    if (first >= 0) lamppost_people[first] = 4;
    society_from_counts();
    EXPECT(first >= 0 && soc_people_count == 4 && lamppost_residents(first) == 4);
    reset_lampposts();
    reset_society();
}

/* The Altamar's beacon tower (plans.c): its plan, a stair one can climb to
 * the lamp, the rift out of its walls and the survivors' ground by it,
 * however tall the beacon stands. */
static void test_beacon_tower(void) {
    current = "the beacon tower";
    flat_world(3);
    reset_survivors();
    EXPECT(tower_height(3) == TOWER_TALL && tower_height(WY - 2 - TOWER_LOWEST) == TOWER_LOWEST &&
           tower_height(WY - 1 - TOWER_LOWEST) == 0);
    static Plan p;
    EXPECT(!beacon_tower_plan(&p, TOWER_LOWEST - 1) && !beacon_tower_plan(&p, TOWER_TALL + 1));
    EXPECT(beacon_tower_plan(&p, TOWER_TALL) && plan_whole(&p) && p.sx == TOWER_BOX && p.sz == TOWER_BOX && p.sy == TOWER_TALL + 1);
    int bx, bz, g = 3;
    beacon_spot(0, &bx, &bz);
    EXPECT(plan_stamp(&p, bx - TOWER_MID, g, bz - TOWER_MID));
    find_beacons();
    int lamp = g + TOWER_TALL - 3;
    EXPECT(beacon_y[0] == lamp && block_at(bx, lamp, bz) == BEACON_OFF);
    /* In by the door, under the sign; up the stair, a block a step, with
     * room for a body on each; out on the lamp room's floor, by the lamp. */
    EXPECT(block_at(bx, g + 1, bz + 2) == AIR && block_at(bx, g + 2, bz + 2) == AIR && block_at(bx, g + 3, bz + 2) == SIGN);
    EXPECT(!collides(bx + 0.5f, g + 1, bz + 2.5f) && !collides(bx + 0.5f, g + 1, bz + 1.5f));
    int deck = TOWER_TALL - 4;
    for (int k = 1; k <= deck; k++) {
        int x = bx + tower_ring[k % 8][0], z = bz + tower_ring[k % 8][1];
        EXPECT(is_solid(block_at(x, g + k, z)) && !collides(x + 0.5f, g + k + 1, z + 0.5f));
        if (k < deck) EXPECT(block_at(x, g + k + 1, z) == AIR && block_at(x, g + k + 2, z) == AIR);
    }
    EXPECT(!collides(bx + 0.5f, lamp, bz - 0.5f) && block_at(bx, lamp - 1, bz - 1) == METAL);
    EXPECT(block_at(bx + 2, lamp, bz) == GLASS && block_at(bx, lamp + 2, bz) == METAL && block_at(bx, lamp + 3, bz) == METAL);
    EXPECT(block_at(bx + 2, g + 4, bz) == METAL && block_at(bx + 2, g + 5, bz) == CONCRETE); /* a band every four */
    EXPECT(block_at(bx + 3, g, bz + 3) == STONE); /* the ground round it as it was */
    /* The rift: out of its walls and its deck, on the ground. */
    EXPECT(rift_x[0] == bx + RIFT_OUT + 0.5f && rift_y[0] == g + 1 && beacon_ground(0) == g);
    /* The survivors' fire is found round the ground, not round the lamp. */
    world_put(bx + 6, g + 1, bz, CAMPFIRE);
    EXPECT(find_fire(0) && fire_x[0] == bx + 6 && fire_y[0] == g + 1);
    world_put(bx + 6, g + 1, bz, AIR);
    /* A lower one where the ground is high: its lamp lower too. */
    EXPECT(beacon_tower_plan(&p, TOWER_LOWEST) && p.sy == TOWER_LOWEST + 1);
    EXPECT(plan_stamp(&p, 10, g, 10) && block_at(10 + TOWER_MID, g + TOWER_LOWEST - 3, 10 + TOWER_MID) == BEACON_OFF);
    for (int k = 1; k <= TOWER_LOWEST - 4; k++)
        EXPECT(!collides(10 + TOWER_MID + tower_ring[k % 8][0] + 0.5f, g + k + 1, 10 + TOWER_MID + tower_ring[k % 8][1] + 0.5f));
    EXPECT(!plan_stamp(&p, WX - 3, g, 10)); /* not past the edge */
    plan_clear(&p);
}

/* The Lamp-post (Candeia, wards.c): a beacon of the players' own, placed
 * anywhere in the world, growing from 16 blocks to 128 with dearer
 * offerings; it keeps the creatures off as a beacon does, goes with its
 * block, is saved in version 24 and mended at a client. */
static void test_lampposts(void) {
    current = "lamp-posts";
    flat_world(0);
    world_chunks = 8;
    world_seed = 5;
    static Game g;
    game_init(&g);
    game_open_world(&g, NULL, 0);
    game_place_player(&g, 0);
    game_for(&g, me);
    creative = 0;
    EXPECT(gives_light(LAMPPOST) && drop_for(LAMPPOST) == LAMPPOST && palette_index(LAMPPOST) >= 0);
    int lx = 30, ly = 20, lz = 30;
    float cx = lx + 0.5f, cz = lz + 0.5f;
    EXPECT(lamppost_at(lx, ly, lz) < 0 && !calm_at(cx + 3, cz));
    set_block(lx, ly, lz, LAMPPOST);
    int i = lamppost_at(lx, ly, lz);
    EXPECT(i >= 0 && lamppost_level[i] == 0 && lamppost_radius(i) == 16.0f);
    EXPECT(calm_at(cx + 15, cz) && !calm_at(cx + 17, cz) && sanctuary_at(cx + 4, cz) == 1.0f && sanctuary_at(cx + 17, cz) == 0);

    /* Its first step asks for glass and nobody living there. */
    me->inventory[GLASS] = 10;
    EXPECT(!lamppost_offer(i, 0) && me->portal_said == PORTAL_SAID_BEACON_OFFER);
    EXPECT(me->portal_said_index == (WARD_SAID_LAMPPOST | (16 * 64 + palette_index(GLASS))) && me->inventory[GLASS] == 10);
    me->inventory[GLASS] = 50;
    play_seconds = 500;
    EXPECT(lamppost_offer(i, 0) && lamppost_level[i] == 1 && me->inventory[GLASS] == 34);
    EXPECT(me->portal_said == PORTAL_SAID_BEACON_GREW && me->portal_said_index == (WARD_SAID_LAMPPOST | 40));
    EXPECT(lamppost_radius(i) == 16.0f); /* growing, a minute */
    play_seconds = 560;
    EXPECT(lamppost_radius(i) == 40.0f && calm_at(cx + 39, cz) && !calm_at(cx + 41, cz));
    /* The next asks for three living there: nobody has come yet. */
    EXPECT(!lamppost_offer(i, 0) && me->portal_said == PORTAL_SAID_BEACON_PEOPLE);
    EXPECT(me->portal_said_index == (WARD_SAID_LAMPPOST | (0 * 8 + 3)) && me->inventory[GLASS] == 34);
    /* In creative it grows at once, up to a beacon's 128, and no further. */
    creative = 1;
    while (lamppost_level[i] < LAMPPOST_TOP) EXPECT(lamppost_offer(i, 0));
    play_seconds = 1000;
    EXPECT(lamppost_radius(i) == 128.0f && calm_at(cx + 127, cz));
    EXPECT(!lamppost_offer(i, 0) && me->portal_said == PORTAL_SAID_BEACON_TOP && me->portal_said_index == WARD_SAID_LAMPPOST);
    creative = 0;

    /* A second, beside it: two sanctuaries, the deeper of the two counts. */
    set_block(lx + 60, ly, lz, LAMPPOST);
    int j = lamppost_at(lx + 60, ly, lz);
    EXPECT(j >= 0 && j != i && lamppost_radius(j) == 16.0f && sanctuary_at(cx + 60, cz) == 1.0f);
    /* Broken, it is gone with its level; another there starts again. */
    set_block(lx, ly, lz, AIR);
    EXPECT(lamppost_at(lx, ly, lz) < 0 && !calm_at(cx + 3, cz) && calm_at(cx + 60, cz));
    set_block(lx, ly, lz, LAMPPOST);
    i = lamppost_at(lx, ly, lz);
    EXPECT(i >= 0 && lamppost_level[i] == 0);
    /* Past LAMPPOSTS_MOST, one more is only a lamp. */
    int made = 2;
    for (int x = 0; x < WX && made < LAMPPOSTS_MOST; x += 2)
        for (int z = 0; z < 32 && made < LAMPPOSTS_MOST; z += 2) { /* 1024 fit in 64 x 16 */
            set_block(x, 40, z, LAMPPOST);
            made += lamppost_at(x, 40, z) >= 0;
        }
    EXPECT(made == LAMPPOSTS_MOST);
    set_block(5, 41, 5, LAMPPOST);
    EXPECT(lamppost_at(5, 41, 5) < 0 && block_at(5, 41, 5) == LAMPPOST);
    for (int x = 0; x < WX; x += 2)
        for (int z = 0; z < 32; z += 2)
            if (block_at(x, 40, z) == LAMPPOST) set_block(x, 40, z, AIR);
    set_block(5, 41, 5, AIR);
    int left = 0;
    for (int k = 0; k < LAMPPOSTS_MOST; k++) left += lamppost_here[k];
    EXPECT(left == 2);

    /* The save keeps them (version 24); a world of version 23 had none. */
    lamppost_level[i] = 3;
    lamppost_grew_at[i] = 900;
    char path[1024];
    snprintf(path, sizeof path, "%s", tmp_path("lampposts.hpbw"));
    EXPECT(save_world(path) && file_version(path) == SAVE_VERSION);
    game_init(&g);
    EXPECT(game_open_world(&g, path, 0));
    int back = lamppost_at(lx, ly, lz);
    EXPECT(back >= 0 && lamppost_level[back] == 3 && lamppost_grew_at[back] == 900 && lamppost_at(lx + 60, ly, lz) >= 0);
    EXPECT(save_world(path));
    /* only the empty list is cut by as_version_23: empty it first */
    reset_lampposts();
    save_as_old = 27; /* the columns as 27 kept them, and no height: the older versions are cut from there */
    EXPECT(save_world(path));
    save_as_old = 0;
    as_version_23(path);
    EXPECT(file_version(path) == 23);
    game_init(&g);
    EXPECT(game_open_world(&g, path, 0));
    EXPECT(lamppost_at(lx, ly, lz) < 0);

    /* A client mends what no host could send, and a Lamp-post's notice passes. */
    lamppost_here[3] = 7;
    lamppost_level[3] = 9;
    lamppost_x[3] = -4;
    lamppost_grew_at[3] = 3e9f;
    net_mend_state(&g);
    EXPECT(lamppost_here[3] == 0 && lamppost_level[3] == 0 && lamppost_x[3] == 0 && lamppost_grew_at[3] == -1);
    static SharedIo out;
    out.portal_opens = (int32_t)(1u << 20 | (uint32_t)PORTAL_SAID_BEACON_OFFER << 16 | ((WARD_SAID_LAMPPOST | (32 * 64 + 3)) + 1));
    net_mend_output(&out);
    EXPECT((out.portal_opens & 0xFFFF) == (WARD_SAID_LAMPPOST | (32 * 64 + 3)) + 1);
}

static void test_portals(void) {
    current = "portals";
    static Game gm;
    static SharedIo io_a, io_b;
    lab_world(&gm, &io_a);
    memset(&io_b, 0, sizeof io_b);
    shared_world = 1;
    game_share(&gm);
    Seat* a = game_join(&gm, 11, "Ana", &io_a);
    Seat* b = game_join(&gm, 22, "Bia", &io_b);
    EXPECT(a && b);
    if (!a || !b) return;
    int gx = (int)floorf(gm.spawn_x) + 6, gz = (int)floorf(gm.spawn_z) - 6, gy = 0;
    act_in(0);
    for (int x = gx - 3; x <= gx + 12; x++) /* flat ground, clear above */
        for (int z = gz - 3; z <= gz + 6; z++) {
            for (int y = 1; y < 8; y++) world_put(x, y, z, y < 4 ? STONE : AIR);
        }
    gy = 4;
    a->body = (Player){gx + 0.5f, (float)gy, gz + 4.5f, 0, 0, 0, 1};
    b->body = (Player){gx + 8.5f, (float)gy, gz + 4.5f, 0, 0, 0, 1};

    /* Built: Ana's, "Portal 1", its door the first. Off the world, none. */
    int p1 = build_portal(a, gx, gy, gz);
    EXPECT(p1 >= 0 && portals[p1].owner == 11 && !strcmp(portals[p1].name, "Portal 1") && portals[p1].door == 0 &&
           portals[p1].access == ACCESS_OWNER && !portals[p1].target[0] && portals[p1].face == 4);
    EXPECT(block_at(gx, gy, gz) == PORTAL);
    /* Nobody but Ana breaks it. */
    me = b;
    EXPECT(!block_may_change(gx, gy, gz) && block_may_change(gx + 1, gy, gz));
    me = a;
    EXPECT(block_may_change(gx, gy, gz));

    /* Ana uses it: its settings open (it is hers). Going: into her Antessala, by its door. */
    use_portal(&gm, a, gx, gy, gz, 4);
    EXPECT(a->portal_open == p1 && a->portal_said == PORTAL_SAID_OPENED && a->dim == 0);
    portal_ask(a, PORTAL_ASK_GO, 0);
    EXPECT(dims[a->dim].kind == DIM_ANTE && antes_in[a->dim].owner == 11 && a->portal_open == -1);
    int ante_a = a->dim;
    int dx, dy, dz, face;
    float ix, iz;
    ante_door_spot(0, &dx, &dy, &dz, &face, &ix, &iz);
    act_in(ante_a);
    EXPECT(block_at(dx, dy, dz) == PORTAL && block_at(dx, dy + 1, dz) == PORTAL && !block_may_change(dx, dy, dz));
    EXPECT(fabsf(a->body.x - ix) < 0.01f && fabsf(a->body.z - iz) < 0.01f);
    int dx1, dy1, dz1, face1;
    ante_door_spot(1, &dx1, &dy1, &dz1, &face1, &ix, &iz);
    EXPECT(block_at(dx1, dy1, dz1) == SHADE); /* no second portal yet: no second door */
    /* Out by the door: in front of the portal, in the world. */
    use_portal(&gm, a, dx, dy, dz, face);
    EXPECT(a->dim == 0 && fabsf(a->body.x - (gx + 0.5f)) < 0.01f && fabsf(a->body.z - (gz + 1.5f)) < 0.01f);

    /* A second portal, further off: its own door, "Portal 2". */
    int p2 = build_portal(a, gx + 8, gy, gz);
    EXPECT(p2 >= 0 && !strcmp(portals[p2].name, "Portal 2") && portals[p2].door == 1 && portals[p2].colour == 1);
    /* The first one goes straight to the second: no Antessala on the way. */
    a->portal_open = p1;
    portal_ask(a, PORTAL_ASK_TARGET, p2 + 1);
    EXPECT(!strcmp(portals[p1].target, "Portal 2"));
    a->portal_open = p1;
    portal_ask(a, PORTAL_ASK_GO, 0);
    EXPECT(a->dim == 0 && fabsf(a->body.x - (gx + 8.5f)) < 0.01f && fabsf(a->body.z - (gz + 1.5f)) < 0.01f);
    /* Names: two of hers cannot share one; a destination follows a new name. */
    a->portal_open = p2;
    EXPECT(!portal_rename(a, "Portal 1") && portal_rename(a, "  Casa ") && !strcmp(portals[p2].name, "Casa"));
    EXPECT(!strcmp(portals[p1].target, "Casa"));
    /* The second one broken: the first finds no portal, and says so; its door is gone. */
    me = a;
    act_in(0);
    set_block(gx + 8, gy, gz, AIR);
    portal_broken(gx + 8, gy, gz);
    EXPECT(!portals[p2].used);
    int said = a->portal_events;
    a->body = (Player){gx + 0.5f, (float)gy, gz + 2.5f, 0, 0, 0, 1};
    a->portal_open = p1;
    portal_ask(a, PORTAL_ASK_GO, 0);
    EXPECT(a->dim == 0 && a->portal_events == said + 1 && a->portal_said == PORTAL_SAID_NO_TARGET && a->portal_said_index == p1);
    /* Built again and called the same: the way is back. */
    int p3 = build_portal(a, gx + 4, gy, gz);
    a->portal_open = p3;
    EXPECT(p3 >= 0 && portal_rename(a, "Casa"));
    a->portal_open = p1;
    portal_ask(a, PORTAL_ASK_GO, 0);
    EXPECT(a->dim == 0 && fabsf(a->body.x - (gx + 4.5f)) < 0.01f);
    portal_ask(a, PORTAL_ASK_CLOSE, 0);
    a->portal_open = p1;
    portal_ask(a, PORTAL_ASK_TARGET, 0); /* back to the Antessala */
    EXPECT(!portals[p1].target[0]);

    /* Bia: not hers, and it lets only Ana: she stays, and her screen says why. */
    said = b->portal_events;
    use_portal(&gm, b, gx, gy, gz, 4);
    EXPECT(b->dim == 0 && b->portal_events == said + 1 && b->portal_said == PORTAL_SAID_NOT_ALLOWED && b->portal_open == -1);
    /* Nor can she change its settings, nor take it. */
    b->portal_open = p1;
    portal_ask(b, PORTAL_ASK_ACCESS, ACCESS_ALL);
    EXPECT(portals[p1].access == ACCESS_OWNER && b->portal_open == -1);
    /* Ana lets her group: Bia, once in it, goes through, into Ana's Antessala, as a visitor. */
    a->portal_open = p1;
    portal_ask(a, PORTAL_ASK_ACCESS, ACCESS_GROUP);
    use_portal(&gm, b, gx, gy, gz, 4);
    EXPECT(b->dim == 0 && b->portal_said == PORTAL_SAID_NOT_ALLOWED);
    EXPECT(group_invite(a, (int)(b - seats)) && group_accept(b));
    use_portal(&gm, b, gx, gy, gz, 4);
    EXPECT(dims[b->dim].kind == DIM_ANTE && antes_in[b->dim].owner == 11);
    act_in(b->dim);
    me = b;
    EXPECT(!block_may_change(ANTE_X0 + 4, ANTE_FEET, ANTE_X0 + 4)); /* a visitor builds nothing in it */
    me = a;
    use_portal(&gm, b, dx, dy, dz, face); /* and goes out by its door */
    EXPECT(b->dim == 0 && fabsf(b->body.z - (gz + 1.5f)) < 0.01f);
    group_leave(b);
    a->portal_open = p1;
    portal_ask(a, PORTAL_ASK_ACCESS, ACCESS_ALL);
    use_portal(&gm, b, gx, gy, gz, 4);
    EXPECT(dims[b->dim].kind == DIM_ANTE);
    dim_leave(b);
    /* A portal of hers needs portal pieces; Bia's first is hers, apart from Ana's. */
    int pb = build_portal(b, gx + 10, gy, gz);
    EXPECT(pb >= 0 && portals[pb].owner == 22 && !strcmp(portals[pb].name, "Portal 1") && portals[pb].door == 0);
    /* Off the world: not in an Antessala. */
    EXPECT(ante_go_in(b));
    me = b;
    act_in(b->dim);
    said = b->portal_events;
    EXPECT(!portal_placed(ANTE_X0 + 2, ANTE_FEET, ANTE_X0 + 2, 4) && b->portal_said == PORTAL_SAID_ONLY_WORLD);
    act_in(0);
    dim_leave(b);
    /* As many as her Antessala has doors for, and no more; one broken makes room, by the door it left. */
    int last = -1, made = 1;
    for (int k = 1; k < PORTALS_EACH; k++) {
        last = build_portal(b, gx - 2 + (k - 1) % 8, gy, gz + 2 + (k - 1) / 8);
        made &= last >= 0 && portals[last].door == k;
    }
    EXPECT(made);
    said = b->portal_events;
    EXPECT(build_portal(b, gx + 7, gy, gz + 2) < 0 && b->portal_said == PORTAL_SAID_TOO_MANY && b->portal_events != said);
    EXPECT(block_at(gx + 7, gy, gz + 2) == AIR);
    int freed = portals[last].door, lx = portals[last].x, lz = portals[last].z;
    act_in(0);
    set_block(lx, gy, lz, AIR);
    portal_broken(lx, gy, lz);
    int again = build_portal(b, gx + 7, gy, gz + 2);
    EXPECT(again >= 0 && portals[again].door == freed);
    me = a;

    /* The save keeps them, settings and all. */
    a->portal_open = p1;
    portal_ask(a, PORTAL_ASK_COLOUR, 5);
    /* Its block shows it, and so does its door in her Antessala; another block, none. */
    act_in(0);
    EXPECT(portal_colour_at(gx, gy, gz) == 5 && portal_colour_at(gx + 1, gy, gz) == 0);
    {
        int d = ante_open(11), ex, ey, ez, ef;
        float efx, efz;
        ante_door_spot(portals[p1].door, &ex, &ey, &ez, &ef, &efx, &efz);
        EXPECT(d >= 0);
        if (d >= 0) {
            act_in(d);
            EXPECT(block_at(ex, ey, ez) == PORTAL && portal_colour_at(ex, ey, ez) == 5);
            act_in(0);
        }
    }
    Portal before[MAX_PORTALS];
    memcpy(before, portals, sizeof before);
    char path[1024];
    snprintf(path, sizeof path, "%s", tmp_path("portals.hpbw"));
    EXPECT(save_world(path) && file_version(path) == SAVE_VERSION && SAVE_VERSION == 39);
    reset_portals();
    game_init(&gm);
    EXPECT(game_open_world(&gm, path, 0));
    EXPECT(memcmp(before, portals, sizeof before) == 0 && portals[p1].colour == 5 && portals[p1].access == ACCESS_ALL);
    /* Nonsense in the list (a damaged save, a host's) is not kept. */
    Portal odd[MAX_PORTALS];
    memcpy(odd, portals, sizeof odd);
    odd[p1].door = 99;
    odd[p3].colour = -4;
    EXPECT(portals_sane(odd) == 2 && !odd[p1].used && odd[p3].colour == 0);
    /* A world saved by version 19 opens with none. */
    reset_portals();
    save_as_old = 27; /* the columns as 27 kept them, and no height: the older versions are cut from there */
    EXPECT(save_world(path));
    save_as_old = 0;
    as_version_19(path);
    EXPECT(file_version(path) == 19);
    game_init(&gm);
    EXPECT(game_open_world(&gm, path, 0));
    int any = 0;
    for (int i = 0; i < MAX_PORTALS; i++) any |= portals[i].used;
    EXPECT(!any);

    shared_world = 0;
    game_init(&gm);
    reset_known_players();
    reset_portals();
    flat_world(3);
}

/* What a client sends its host, as net_client_step does: the bytes of its
 * io_app ranges that changed (MSG_INPUT). */
static void client_asks(NetConn* to, NetClient* c, const SharedIo* asked) {
    static uint8_t before[IO_SIZE], now[IO_SIZE], delta[IO_SIZE + IO_SIZE / 16384 + 16];
    size_t app = io_app_bytes();
    memcpy(before, c->input, app);
    io_app_pack(asked, now);
    size_t size = net_encode_delta(before, now, app, delta);
    conn_send(to, MSG_INPUT, delta, size);
    conn_flush(to);
}

/* Portals between a host and a client over a connection: what the client
 * asks of another player's portal, or of its settings and name, the host
 * refuses; of its own, it does. */
static void test_portals_net(void) {
    current = "portals, over the network";
    static Game gm;
    static SharedIo io_a;
    int sv[2];
    EXPECT(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
    lab_world(&gm, &io_a);
    shared_world = 1;
    game_share(&gm);
    Seat* a = game_join(&gm, 11, "Ana", &io_a);
    EXPECT(net_host_start(&gm, 0));
    NetClient* c = &host.clients[0];
    NetConn peer;
    conn_open(&c->conn, sv[0]);
    conn_open(&peer, sv[1]);
    c->io.magic = IO_MAGIC;
    c->seat = game_join(&gm, 77, "Bia", &c->io);
    c->sent = calloc(1, net_state_size);
    Seat* b = c->seat;
    EXPECT(a && b && c->sent);
    if (!a || !b || !c->sent) return;
    int gx = (int)floorf(gm.spawn_x) + 6, gz = (int)floorf(gm.spawn_z) - 6, gy = 4;
    act_in(0);
    for (int x = gx - 3; x <= gx + 12; x++)
        for (int z = gz - 3; z <= gz + 6; z++)
            for (int y = 1; y < 8; y++) world_put(x, y, z, y < 4 ? STONE : AIR);
    a->body = (Player){gx + 8.5f, (float)gy, gz + 4.5f, 0, 0, 0, 1};
    int p1 = build_portal(a, gx, gy, gz);
    EXPECT(p1 >= 0);

    /* Bia, by the network, places on Ana's portal: she stays where she is, and is told why. */
    b->body = (Player){gx + 0.5f, (float)gy, gz + 2.1f, 0, 0, 0, 1};
    b->base_yaw = b->rate_yaw = b->base_pitch = b->rate_pitch = 0;
    SharedIo asked = c->io;
    asked.look_yaw = 0;
    asked.look_pitch = -0.61f + 0.25f;
    client_asks(&peer, c, &asked);
    for (int k = 0; k < 3; k++) {
        net_host_receive(&gm);
        game_step_all(&gm, 1 / 60.0f);
    }
    asked.places++;
    client_asks(&peer, c, &asked);
    for (int k = 0; k < 3; k++) {
        net_host_receive(&gm);
        game_step_all(&gm, 1 / 60.0f);
    }
    EXPECT(c->io.places == asked.places && b->dim == 0 && b->portal_said == PORTAL_SAID_NOT_ALLOWED && b->portal_open == -1);
    EXPECT(((c->io.portal_opens >> 16) & 0xF) == PORTAL_SAID_NOT_ALLOWED && (c->io.portal_opens & 0xFFFF) == p1 + 1);
    /* Nor its settings, though she asks: none of hers is open. */
    asked.portal_ask = 1 << 16 | PORTAL_ASK_ACCESS << 8 | ACCESS_ALL;
    client_asks(&peer, c, &asked);
    asked.portal_ask = 2 << 16 | PORTAL_ASK_GO << 8;
    net_host_receive(&gm);
    game_step_all(&gm, 1 / 60.0f);
    client_asks(&peer, c, &asked);
    net_host_receive(&gm);
    game_step_all(&gm, 1 / 60.0f);
    EXPECT(portals[p1].access == ACCESS_OWNER && b->dim == 0);
    /* Nor its name: the host keeps it, and tells it to nobody. */
    NetSay say = {SAY_PORTAL_NAME, "Roubado"};
    conn_send(&peer, MSG_SAY, &say, sizeof say);
    conn_flush(&peer);
    net_host_receive(&gm);
    EXPECT(!strcmp(portals[p1].name, "Portal 1"));

    /* Her own portal: placing on it opens its settings; she names it and goes through, by the network. */
    int pb = build_portal(b, gx + 4, gy, gz);
    EXPECT(pb >= 0 && portals[pb].owner == 77);
    b->body = (Player){gx + 4.5f, (float)gy, gz + 2.1f, 0, 0, 0, 1};
    asked.places++;
    client_asks(&peer, c, &asked);
    for (int k = 0; k < 2; k++) {
        net_host_receive(&gm);
        game_step_all(&gm, 1 / 60.0f);
    }
    EXPECT(b->portal_open == pb && ((c->io.portal_opens >> 16) & 0xF) == PORTAL_SAID_OPENED);
    snprintf(say.text, sizeof say.text, "Casa da Bia");
    conn_send(&peer, MSG_SAY, &say, sizeof say);
    conn_flush(&peer);
    net_host_receive(&gm);
    EXPECT(!strcmp(portals[pb].name, "Casa da Bia"));
    asked.portal_ask = 3 << 16 | PORTAL_ASK_COLOUR << 8 | 6;
    client_asks(&peer, c, &asked);
    net_host_receive(&gm);
    game_step_all(&gm, 1 / 60.0f);
    asked.portal_ask = 4 << 16 | PORTAL_ASK_GO << 8;
    client_asks(&peer, c, &asked);
    net_host_receive(&gm);
    game_step_all(&gm, 1 / 60.0f);
    EXPECT(portals[pb].colour == 6 && dims[b->dim].kind == DIM_ANTE && antes_in[b->dim].owner == 77);

    net_host_stop(&gm);
    conn_close(&peer);
    shared_world = 0;
    reset_portals();
    game_init(&gm);
    flat_world(3);
}

/* With several players only the group goes down; the laboratory is one
 * place, beside the world, for whoever is in it; what it leaves is for
 * each of them. */
static void test_lab_group(void) {
    current = "the laboratory, together";
    static Game gm;
    static SharedIo io_a, io_b, io_c, io_d;
    const float dt = 1 / 60.0f;
    lab_world(&gm, &io_a);
    if (station_y < 0) return;
    memset(&io_b, 0, sizeof io_b);
    memset(&io_c, 0, sizeof io_c);
    memset(&io_d, 0, sizeof io_d);
    shared_world = 1;
    game_share(&gm);
    Seat* a = game_join(&gm, 11, "Ana", &io_a);
    Seat* b = game_join(&gm, 22, "Bia", &io_b);
    Seat* c = game_join(&gm, 33, "Caco", &io_c);
    Seat* v = game_join(&gm, 44, "Davi", &io_d);
    EXPECT(a && b && c && v);
    if (!a || !b || !c || !v) return;
    EXPECT(group_invite(a, (int)(b - seats)) && group_accept(b) && group_players(a) == 2);
    uint32_t home = net_world_sum();
    float lx, ly, lz;
    station_landing(&lx, &ly, &lz);

    /* Ana at the bottom of the stairs with Bia far off: it stays shut, and the screen says why (once). */
    a->body = (Player){lx, ly, lz, 0, 0, 0, 1};
    b->body = (Player){lx + 40, gm.spawn_y, lz, 0, 0, 0, 1};
    station_spot(5, &c->body.x, &c->body.y, &c->body.z); /* Caco in the hut, in no group */
    for (int k = 0; k < 20; k++) game_step_all(&gm, dt);
    EXPECT(!down(a) && io_a.lab_apart == 1 && io_b.lab_apart == 0 && io_a.lab_slams == 0 && home_sum() == home);
    /* Off the landing and on it again with Bia in the hut: the two go down, and Caco and Davi stay. */
    a->body.z += 3;
    game_step_all(&gm, dt);
    station_spot(3, &b->body.x, &b->body.y, &b->body.z);
    a->body = (Player){lx, ly, lz, 0, 0, 0, 1};
    game_step_all(&gm, dt);
    int there = a->dim;
    EXPECT(down(a) && b->dim == there && c->dim == 0 && v->dim == 0 && io_a.lab_slams == 1 && io_b.lab_slams == 1 && io_c.lab_slams == 0);
    EXPECT(io_a.lab_apart == 1 && home_sum() == home && seats_in(0) == 2 && seats_in(there) == 2);
    act_in(there);
    EXPECT(lab_room_at(a->body.x, a->body.z) == LAB_ENTRANCE && lab_room_at(b->body.x, b->body.z) == LAB_ENTRANCE);
    EXPECT(a->body.x != b->body.x && !collides(a->body.x, a->body.y, a->body.z) && !collides(b->body.x, b->body.y, b->body.z));
    EXPECT((io_b.lab_flags & LAB_INSIDE) && !(io_c.lab_flags & LAB_INSIDE) && a->home_z == station_z + 2.5f && b->home_x == station_x - 0.5f);

    /* Caco goes down on his own later, and finds them there. */
    c->body = (Player){lx, ly, lz, 0, 0, 0, 1};
    game_step_all(&gm, dt);
    EXPECT(c->dim == there && io_c.lab_slams == 1 && io_a.lab_slams == 1 && v->dim == 0 && c->home_x == station_x + 0.5f);
    EXPECT(save_world(tmp_path("lab-group.hpbw")));
    EXPECT(owner_kept.z == station_z + 2.5f && known_player(22) && known_player(22)->x == station_x - 0.5f);
    EXPECT(known_player(33) && known_player(33)->x == station_x + 0.5f && known_player(44)->x == v->body.x);

    /* The Porteiro takes one: only that one wakes at the entrance. */
    act_in(there);
    int x0, z0;
    lab_room_origin(8, &x0, &z0);
    a->body = (Player){x0 + 5.5f, LAB_FEET, z0 + 5.5f, 0, 0, 0, 1};
    b->body = (Player){x0 + 2.5f, LAB_FEET, z0 + 7.5f, 0, 0, 0, 1};
    a->lab_px = a->body.x; a->lab_pz = a->body.z; b->lab_px = b->body.x; b->lab_pz = b->body.z;
    a->lab_grace = b->lab_grace = 0;
    lab.p.state = PORT_WALK; lab.p.shown = 1; lab.p.room = 8; lab.p.timer = 3;
    lab.p.x = a->body.x + 0.6f; lab.p.z = a->body.z;
    game_step_all(&gm, dt);
    EXPECT(io_a.lab_caught == 1 && io_b.lab_caught == 0 && down(a));
    act_in(there);
    EXPECT(lab_room_at(a->body.x, a->body.z) == LAB_ENTRANCE && lab_room_at(b->body.x, b->body.z) == 8);

    /* A generator started by one is everyone's down there; completed, each of them takes the pieces. */
    lab.p.state = PORT_GONE;
    lab.p.timer = 1000;
    me = b;
    lab_use(lab.gen_x[0], LAB_FEET, lab.gen_z[0]);
    game_step_all(&gm, dt);
    act_in(there);
    EXPECT(lab.on == 1 && io_a.lab_powers == 1 && io_b.lab_powers == 1 && io_c.lab_powers == 1 && io_d.lab_powers == 0);
    EXPECT(io_a.lab_generators == 1 && io_d.lab_generators == 0);
    lab_power(1);
    lab_power(2);
    for (int k = 0; k < 400 && !labs_in[there].done; k++) game_step_all(&gm, dt);
    act_in(there);
    EXPECT(lab.done && a->inventory[PORTAL_PARTS] == 1 && b->inventory[PORTAL_PARTS] == 1 && c->inventory[PORTAL_PARTS] == 1);
    EXPECT(io_a.lab_dones == 1 && io_b.lab_dones == 1 && io_c.lab_dones == 1 && io_d.lab_dones == 0 && v->inventory[PORTAL_PARTS] == 0);

    /* One who leaves the game from down there is kept in the hut. */
    game_leave(&gm, b);
    EXPECT(dims[there].kind == DIM_LAB && known_player(22)->x == station_x - 0.5f && known_player(22)->inventory[PORTAL_PARTS] == 1);
    /* The top of the stairs brings back up only the one who climbs them. */
    float ex, ey, ez;
    lab_exit_spot(&ex, &ey, &ez);
    a->body = (Player){ex, ey, ez, 0, 0, 0, 1};
    game_step_all(&gm, dt);
    EXPECT(!down(a) && down(c) && a->body.z == station_z + 2.5f && home_sum() == home);
    /* Davi goes down on his own, completed: no door slams, nothing to take. */
    v->body = (Player){lx, ly, lz, 0, 0, 0, 1};
    game_step_all(&gm, dt);
    EXPECT(v->dim == c->dim && io_d.lab_slams == 0 && v->inventory[PORTAL_PARTS] == 0 && (io_d.lab_flags & LAB_DONE));
    /* The last ones leave from there: the laboratory waits. */
    game_leave(&gm, c);
    EXPECT(dims[there].kind == DIM_LAB);
    game_leave(&gm, v);
    EXPECT(dim_find(DIM_LAB, LAB_STATION) < 0 && waiting_find(DIM_LAB, LAB_STATION) && down(a) == 0);

    /* What a host sends of it is left as it came, and fits; a lying host's
     * numbers are brought back inside their limits. */
    static SharedIo back;
    a->body = (Player){lx, ly, lz, 0, 0, 0, 1};
    game_step_all(&gm, dt);
    EXPECT(down(a));
    net_pieces_init(&gm);
    game_for(&gm, a);
    lab.p.state = PORT_WALK; lab.p.shown = 0.5f; lab.p.x = 20.5f; lab.p.z = 21.5f; lab.p.yaw = 1; lab.p.events = PORT_EMERGED;
    a->lab_noise = 0.5f;
    a->lab_mist = 0.25f;
    io_a.lab_flags = LAB_INSIDE | LAB_AIM_GENERATOR;
    io_a.lab_generators = 1;
    io_a.lab_noise = 50;
    io_a.lab_caught = 3;
    size_t lab_at = 0;
    int lab_piece = -1;
    for (int i = 0; i < net_piece_count; i++) {
        if (net_pieces[i].at == (void*)&labs_in[0]) lab_piece = i;
        if (lab_piece < 0) lab_at += net_pieces[i].size;
    }
    EXPECT(lab_piece >= 0 && net_pieces[lab_piece].step == (ptrdiff_t)sizeof labs_in[0]);
    uint8_t *state = malloc(net_state_size), *again = malloc(net_state_size);
    EXPECT(state && again);
    if (state && again && lab_piece >= 0) {
        long mended = net_mended;
        net_people_make();
        net_you_are(a);
        net_gather(state, &io_a);
        Lab sent = lab;
        int sent_station = station_x;
        int a_seat = (int)(a - seats);
        /* The client: one place, as its world. */
        game_init(&gm);
        flat_world(3);
        memset(&back, 0, sizeof back);
        client.state = state;
        client.seat = a_seat;
        client_apply(&gm, &back);
        net_people_make();
        net_you_are(&seats[a_seat]);
        net_gather(again, &back);
        EXPECT(memcmp(again, state, net_state_size - IO_SIZE) == 0 && net_mended == mended);
        EXPECT(here_i == 0 && in_lab && memcmp(&sent, &lab, sizeof lab) == 0 && seats[a_seat].lab_noise == 0.5f && station_x == sent_station);
        EXPECT(back.lab_flags == (LAB_INSIDE | LAB_AIM_GENERATOR) && back.lab_generators == 1 && back.lab_noise == 50 && back.lab_caught == 3);
        EXPECT(state_fits(&gm, &back));
        Lab lie = sent;
        lie.p.x = NAN;
        lie.p.state = 99;
        lie.on = -4;
        lie.gen_x[1] = 1 << 20;
        memcpy(state + lab_at, &lie, sizeof lie);
        client_apply(&gm, &back);
        EXPECT(net_mended > mended && lab.p.state == PORT_GONE && isfinite(lab.p.x) && lab.on == 0 && lab.gen_x[1] == 0);
        EXPECT(lab_sane(&lab) == 0);
        client.state = NULL;
    }
    free(state);
    free(again);

    shared_world = 0;
    game_init(&gm);
    reset_known_players();
    flat_world(3);
}

/* The example mod loads, and a script reaches the game and nothing else:
 * no files, no programs, no loading code, no running for ever, no memory
 * without end. Called once: mods stay loaded. */
static void test_mods(const char* example) {
    current = "mods";
    flat_world(3);
    char mods[1024], path[1300], from[1300];
    snprintf(mods, sizeof mods, "%s", tmp_path("mods"));
    mkdir(mods, 0700);
    snprintf(path, sizeof path, "%s/a-example", mods);
    mkdir(path, 0700);
    snprintf(path, sizeof path, "%s/a-example/textures", mods);
    mkdir(path, 0700);
    static const char* const files[] = {"pack.txt", "things.txt", "recipes.txt", "init.lua", "textures/glow_stone.png"};
    for (size_t i = 0; i < sizeof files / sizeof files[0]; i++) {
        snprintf(from, sizeof from, "%s/%s", example, files[i]);
        snprintf(path, sizeof path, "%s/a-example/%s", mods, files[i]);
        copy_file(from, path);
    }
    static const char* const scripts[][2] = {
        /* What a script must not have. Each missing thing is one stick. */
        {"b-sandbox",
         "for _, name in ipairs({'io', 'os', 'package', 'debug', 'require', 'dofile', 'loadfile', 'load'}) do\n"
         "  if _G[name] == nil then blocks.give('stick', 1) end\n"
         "end\n"
         "if string.dump == nil then blocks.give('stick', 1) end\n"
         "function on_start() blocks.give('flint', 2) blocks.set_block(5, 5, 5, 'planks')\n"
         /* a block's form: a ramp toward +x; none on air, nor one the game does not know */
         "  blocks.set_form(5, 5, 5, 2 + 8 * 1) blocks.set_form(5, 9, 5, 2) blocks.set_form(5, 4, 5, 64)\n"
         "  if blocks.get_form(5, 5, 5) == 10 and blocks.get_form(5, 9, 5) == 0 then blocks.give('flint', 1) end\n"
         "end\n"},
        {"c-forever", "function on_start() while true do end end\n"},
        {"d-greedy", "function on_start() local t = {} while true do t[#t + 1] = string.rep('x', 1 << 20) end end\n"},
        {"e-outside",
         "function on_start()\n"
         "  blocks.set_block(-5, 5, 5, 'stone') blocks.set_block(5, 500, 5, 'stone')\n"
         "  local known = pcall(blocks.set_block, 5, 6, 5, 'no_such_thing') or pcall(blocks.give, 'no_such_thing', 5)\n"
         "  if not known then blocks.give('wool', 1) end\n"
         "  blocks.give('berries', 100000) blocks.health(500) blocks.food(-50)\n"
         "end\n"},
        {"f-broken", "this is not Lua\n"},
    };
    for (size_t i = 0; i < sizeof scripts / sizeof scripts[0]; i++) {
        snprintf(path, sizeof path, "%s/%s", mods, scripts[i][0]);
        mkdir(path, 0700);
        snprintf(path, sizeof path, "%s/%s/init.lua", mods, scripts[i][0]);
        write_text(path, scripts[i][1]);
    }

    /* Compiled scripts: one whose on_start never returns, one that counts to a thousand and does. */
    static const uint8_t wasm_forever[] = {0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00, 0x01, 0x04, 0x01, 0x60, 0x00, 0x00,
                                           0x03, 0x02, 0x01, 0x00, 0x07, 0x0c, 0x01, 0x08, 'o',  'n',  '_',  's',  't',  'a',
                                           'r',  't',  0x00, 0x00, 0x0a, 0x09, 0x01, 0x07, 0x00, 0x03, 0x40, 0x0c, 0x00, 0x0b, 0x0b};
    static const uint8_t wasm_counts[] = {0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00, 0x01, 0x04, 0x01, 0x60, 0x00, 0x00,
                                          0x03, 0x02, 0x01, 0x00, 0x07, 0x0c, 0x01, 0x08, 'o',  'n',  '_',  's',  't',  'a',
                                          'r',  't',  0x00, 0x00, 0x0a, 0x16, 0x01, 0x14, 0x01, 0x01, 0x7f, 0x03, 0x40, 0x20,
                                          0x00, 0x41, 0x01, 0x6a, 0x22, 0x00, 0x41, 0xe8, 0x07, 0x48, 0x0d, 0x00, 0x0b, 0x0b};
    const struct { const char* name; const uint8_t* bytes; size_t size; } compiled[2] = {
        {"g-wasm-forever", wasm_forever, sizeof wasm_forever}, {"h-wasm-counts", wasm_counts, sizeof wasm_counts}};
    for (int i = 0; i < 2; i++) {
        snprintf(path, sizeof path, "%s/%s", mods, compiled[i].name);
        mkdir(path, 0700);
        snprintf(path, sizeof path, "%s/%s/script.wasm", mods, compiled[i].name);
        FILE* f = fopen(path, "wb");
        EXPECT(f != NULL && fwrite(compiled[i].bytes, 1, compiled[i].size, f) == compiled[i].size);
        if (f) fclose(f);
    }

    setenv("WARDLIGHT_MODS", mods, 1);
    load_mods(NULL);
    EXPECT(pack_count == 8);
    int glow = thing_by_name("glow_stone");
    EXPECT(glow >= BLOCK_TYPES && glow < ITEM_BASE && is_mod_block(glow));
    EXPECT(gives_light(glow));
    EXPECT(recipe_count > UI_RECIPES);
    EXPECT(palette_index(glow) >= BASE_PALETTE);
    /* A mod's thing keeps its number between runs: saves hold it. */
    snprintf(path, sizeof path, "%s/ids.txt", mods);
    EXPECT(access(path, R_OK) == 0);

    me = &seats[0];
    me->body = (Player){20.5f, 4.0f, 20.5f, 0, 0, 0, 1};
    me->health = 10.0f;
    script_say = remember_say;
    scripts_load();
    EXPECT(lua_count == 5); /* the broken one is left out */
    EXPECT(me->inventory[STICK] == 9);

    scripts_start(); /* returns: the endless script is stopped */
    EXPECT(me->inventory[FLINT] == 3); /* and one for reading back the form it set */
    EXPECT(block_at(5, 5, 5) == PLANKS && form_at(5, 5, 5) == MAKE_FORM(SHAPE_RAMP, DIR_PX, 0) && form_at(5, 4, 5) == 0);
    int stopped = 0;
    for (int i = 0; i < lua_count; i++) {
        if (!strcmp(lua_mods[i].name, "c-forever") || !strcmp(lua_mods[i].name, "d-greedy")) {
            EXPECT(lua_mods[i].broken);
            EXPECT(lua_mods[i].memory <= SCRIPT_MEMORY);
            stopped++;
        } else {
            EXPECT(!lua_mods[i].broken);
        }
    }
    EXPECT(stopped == 2);
    EXPECT(strstr(said, "error") != NULL);
    /* The same for compiled scripts: the endless one was stopped, the other ran to its end. */
    EXPECT(wasm_count == 2);
    for (int i = 0; i < wasm_count; i++) {
        int forever = !strcmp(wasm_mods[i].name, "g-wasm-forever");
        EXPECT(forever || !strcmp(wasm_mods[i].name, "h-wasm-counts"));
        EXPECT(wasm_mods[i].broken == forever);
    }
    /* The last to run counted to a thousand: each turn of its loop was a step. */
    EXPECT(m3_steps_left < WASM_STEPS - 900 && m3_steps_left > WASM_STEPS - 1100);
    /* Out of the world, unknown names and wild numbers do no harm. */
    EXPECT(block_at(5, 6, 5) == AIR);
    EXPECT(me->inventory[WOOL] == 1); /* an unknown name is an error the script can catch */
    EXPECT(me->inventory[BERRIES] <= MAX_CARRIED);
    EXPECT(me->health <= MAX_HEALTH && me->health > 0);
    EXPECT(me->food >= 0 && me->food <= MAX_FOOD);

    /* A stopped script stays stopped; the others go on. */
    scripts_tick(0.016f);
    scripts_block("on_break", 5, 5, 5, PLANKS);
    scripts_thing("on_eat", BERRIES, 1);
    EXPECT(me->inventory[FLINT] == 3);
}

/* A world's mods in a game played together (mods_net.c): the host tells
 * whoever joins what to draw of them, as data, and a client takes only a
 * table that holds together, keeps it in memory and forgets it on leaving.
 * Runs after test_mods, with its mods loaded as a host would have them. */
static ModThing host_things[THING_TYPES];
static uint8_t host_pixels[MAX_MOD_LAYERS][16][16][4];
static int host_palette[MAX_PALETTE], host_palette_size, host_layers, host_recipe_count;
static UiRecipe host_recipes[MAX_RECIPES];
static void mods_as_host(void) {
    memcpy(mod_things, host_things, sizeof mod_things);
    memcpy(mod_pixels, host_pixels, sizeof mod_pixels);
    memcpy(palette, host_palette, sizeof palette);
    palette_size = host_palette_size;
    mod_layers = host_layers;
    memcpy(recipes, host_recipes, sizeof recipes);
    recipe_count = host_recipe_count;
    recipes_loaded = 1;
}
/* The client's tables are the host's, as far as a client draws them. */
static int mods_as_told(void) {
    int same = palette_size == host_palette_size && !memcmp(palette, host_palette, sizeof(int) * (size_t)palette_size) &&
               mod_layers == host_layers && !memcmp(mod_pixels, host_pixels, sizeof mod_pixels[0] * (size_t)mod_layers) &&
               recipe_count == host_recipe_count && !memcmp(recipes, host_recipes, sizeof(UiRecipe) * (size_t)recipe_count);
    for (int t = 0; t < THING_TYPES && same; t++) {
        const ModThing *a = &mod_things[t], *b = &host_things[t];
        same = a->used == b->used && (!a->used || (!strcmp(a->name, b->name) && !strcmp(a->label[0], b->label[0]) &&
                                                   !strcmp(a->label[1], b->label[1]) && a->color == b->color && a->accent == b->accent &&
                                                   a->kind == b->kind && a->light == (b->light != 0) && a->transparent == (b->transparent != 0) &&
                                                   a->solid == (b->solid != 0) && a->tool == b->tool &&
                                                   (a->kind != THING_BLOCK || !memcmp(a->layer, b->layer, sizeof a->layer))));
    }
    return same;
}
/* Friends and the Antessala's visitors (land.c, save version 35): a
 * player's friends, one way, by command; they are the owner's people on
 * their land; in their Antessala a friend opens the chests and does not
 * build, unless the owner says otherwise; the owner chooses who comes in
 * (as each portal lets, or one choice for all), and a portal may let in
 * the owner's friends; all of it kept in the save, and none of it in an
 * older one. */
static void test_friends_antessala(void) {
    current = "friends and the Antessala's visitors";
    static Game gm;
    static SharedIo io_h, io_b, io_c;
    flat_world(3);
    night_limit = 0;
    creature_count = 0;
    for (int i = 0; i < MAX_NIGHT; i++) night[i].alive = 0;
    memset(&io_h, 0, sizeof io_h);
    memset(&io_b, 0, sizeof io_b);
    memset(&io_c, 0, sizeof io_c);
    shared_world = 1;
    game_init(&gm);
    reset_known_players();
    reset_land();
    reset_portals();
    reset_chests();
    game_share(&gm);
    Seat* h = game_join(&gm, 99, "Hugo", &io_h);
    Seat* b = game_join(&gm, 22, "Bia", &io_b);
    Seat* c = game_join(&gm, 33, "Caco", &io_c);
    EXPECT(h && b && c);
    if (!h || !b || !c) return;
    land_host_seat = h;
    land_tell = land_hear;
    h->body = (Player){20.5f, 4, 20.5f, 0, 0, 0, 0};
    b->body = (Player){22.5f, 4, 22.5f, 0, 0, 0, 0};
    c->body = (Player){24.5f, 4, 24.5f, 0, 0, 0, 0};

    /* The list: by name, never oneself nor nobody; one way; taken back. */
    LAND_SAYS(b, "/amigos", LAND_SAID_FRIENDS);
    EXPECT(land_heard_n == 0);
    LAND_SAYS(b, "/amigo Hugo", LAND_SAID_DONE);
    EXPECT(land_friend_of(22, 99) && !land_friend_of(99, 22));
    LAND_SAYS(b, "/friend Bia", LAND_SAID_NO_ONE);
    LAND_SAYS(b, "/amigo Ninguem", LAND_SAID_NO_ONE);
    LAND_SAYS(b, "/amigo Hugo", LAND_SAID_DONE); /* already: once only */
    LAND_SAYS(b, "/friends", LAND_SAID_FRIENDS);
    EXPECT(land_heard_n == 1);
    LAND_SAYS(b, "/amigo Hugo tirar", LAND_SAID_DONE);
    EXPECT(!land_friend_of(22, 99));
    {
        LandPerson* p = land_person_make(77);
        for (int k = 0; p && k < LAND_FRIENDS; k++) p->friends[k] = 1000 + (uint64_t)k;
        Seat* full = game_join(&gm, 77, "Dora", &io_c);
        EXPECT(full);
        if (full) {
            LAND_SAYS(full, "/amigo Hugo", LAND_SAID_TOO_MUCH);
            game_leave(&gm, full);
        }
    }

    /* On land: Hugo's friends are his people; Caco is not. */
    EXPECT(land_command(h, "/terreno novo 4", 0, 0) && land_claim_at(20, 20) >= 0);
    game_for(&gm, b);
    EXPECT(!land_lets(b, 21, 4, 21, LAND_BUILD));
    LAND_SAYS(h, "/amigo Bia", LAND_SAID_DONE);
    EXPECT(land_lets(b, 21, 4, 21, LAND_BUILD) && land_lets(b, 21, 4, 21, LAND_CHESTS) && !land_lets(c, 21, 4, 21, LAND_BUILD));

    /* In his Antessala: a friend opens the chests and does not build; he changes it. */
    int d = ante_open(99);
    EXPECT(d >= 0);
    if (d >= 0) {
        Seat* was = me;
        act_in(d);
        int x = ANTE_X0 + 2, y = ANTE_FEET, z = ANTE_X0 + 2;
        me = b;
        EXPECT(ante_chests_let() && !ante_lets(x, y, z));
        me = c;
        EXPECT(!ante_chests_let() && !ante_lets(x, y, z));
        me = h;
        EXPECT(ante_chests_let() && ante_lets(x, y, z));
        LAND_SAYS(h, "/antessala amigos constroem sim", LAND_SAID_DONE);
        LAND_SAYS(h, "/antessala friends chests no", LAND_SAID_DONE);
        me = b;
        EXPECT(!ante_chests_let() && ante_lets(x, y, z) && !ante_lets(ANTE_X0 - 1, y, z)); /* never its structure */
        LAND_SAYS(h, "/antessala amigos baus talvez", LAND_SAID_USAGE);
        shared_world = 0;
        EXPECT(!ante_lets(x, y, z)); /* alone: only the owner */
        shared_world = 1;
        me = was;
        act_in(0);
    }
    LAND_SAYS(h, "/antessala", LAND_SAID_ANTE);
    EXPECT(land_heard_n == ANTE_ENTER_PORTALS * 1000 + 0 * 100 + 1 * 10 + 1);

    /* Who comes in: as each portal lets (as always), or his one choice. */
    EXPECT(ante_enter_lets(b, 99) && ante_enter_lets(c, 99));
    LAND_SAYS(h, "/antessala entra eu", LAND_SAID_DONE);
    EXPECT(!ante_enter_lets(b, 99) && ante_enter_lets(h, 99));
    LAND_SAYS(h, "/antessala enter friends", LAND_SAID_DONE);
    EXPECT(ante_enter_lets(b, 99) && !ante_enter_lets(c, 99));
    LAND_SAYS(h, "/antessala entra grupo", LAND_SAID_DONE);
    EXPECT(!ante_enter_lets(b, 99));
    c->group = h->group = (int)(h - seats) + 1;
    EXPECT(ante_enter_lets(c, 99) && !ante_enter_lets(b, 99));
    c->group = h->group = 0;
    LAND_SAYS(h, "/antessala entra todos", LAND_SAID_DONE);
    EXPECT(ante_enter_lets(c, 99));
    LAND_SAYS(h, "/antessala entra ninguem", LAND_SAID_USAGE);

    /* A portal that lets in his friends; his choice stops whom the portal lets. */
    game_at(&gm, 0);
    set_block(10, 4, 10, PORTAL);
    portals[0] = (Portal){1, 10, 4, 10, 4, 2, ACCESS_FRIENDS, 0, 99, "Casa", "", 0, 0};
    EXPECT(portal_may_use(b, 0) && !portal_may_use(c, 0) && portal_may_use(h, 0));
    LAND_SAYS(h, "/antessala entra eu", LAND_SAID_DONE);
    b->portal_said = 0;
    EXPECT(!portal_go(b, 0) && b->portal_said == PORTAL_SAID_NOT_ALLOWED && b->dim == 0);
    LAND_SAYS(h, "/antessala entra portais", LAND_SAID_DONE);
    EXPECT(portal_go(b, 0) && dims[b->dim].kind == DIM_ANTE);
    dim_leave(b);
    EXPECT(b->dim == 0);
    /* Played alone there is nobody to keep out. */
    shared_world = 0;
    EXPECT(ante_enter_lets(c, 99));
    shared_world = 1;

    /* More Antessalas: the Antessala key gives one more, up to three; each
     * portal says which its door is in; the first is where it always was. */
    EXPECT(PORTAL_SAIDS <= 16 && ante_count(99) == 1);
    {
        Seat* was = me;
        me = h;
        h->inventory[ANTE_KEY] = 3;
        ante_key_use();
        EXPECT(ante_count(99) == 2 && h->inventory[ANTE_KEY] == 2 && h->portal_said == PORTAL_SAID_ANTE_KEY && h->portal_said_index == 2);
        ante_key_use();
        ante_key_use(); /* all three already: the key stays */
        EXPECT(ante_count(99) == 3 && h->inventory[ANTE_KEY] == 1 && h->portal_said_index == 0);
        me = was;
    }
    int first = ante_open(99), second = ante_open_n(99, 1);
    EXPECT(first >= 0 && second >= 0 && first != second && ante_open_n(99, 0) == first && antes_in[second].number == 1 &&
           antes_in[second].owner == 99 && ante_id(99, 0, 0) != ante_id(99, 1, 0));
    if (first >= 0 && second >= 0) {
        int dx, dy, dz, df;
        float fx, fz;
        ante_door_spot(portals[0].door, &dx, &dy, &dz, &df, &fx, &fz);
        act_in(first);
        EXPECT(block_at(dx, dy, dz) == PORTAL);
        act_in(second);
        EXPECT(block_at(dx, dy, dz) != PORTAL);
        act_in(0);
        h->portal_open = 0;
        portal_ask(h, PORTAL_ASK_TARGET, PORTAL_ASK_ANTE_AT + 1); /* its door goes to the second */
        EXPECT(portals[0].antessala == 1 && !portals[0].target[0]);
        act_in(first);
        EXPECT(block_at(dx, dy, dz) != PORTAL);
        act_in(second);
        EXPECT(block_at(dx, dy, dz) == PORTAL && portal_colour_at(dx, dy, dz) == 2);
        act_in(0);
        EXPECT(portal_go(b, 0) && b->dim == second);
        dim_leave(b);
        h->portal_open = 0;
        portal_ask(h, PORTAL_ASK_TARGET, PORTAL_ASK_ANTE_AT + 7); /* none such: the first */
        EXPECT(portals[0].antessala == 0);
        Portal odd = portals[0];
        Portal list[MAX_PORTALS];
        memset(list, 0, sizeof list);
        odd.antessala = 7, odd.spare = 1;
        list[0] = odd;
        EXPECT(portals_sane(list) == 2 && list[0].antessala == 0 && list[0].used);
    }

    /* The save keeps it; an older version had none; what makes no sense is mended or left. */
    LAND_SAYS(h, "/antessala entra amigos", LAND_SAID_DONE);
    char path[1024];
    snprintf(path, sizeof path, "%s", tmp_path("friends.hpbw"));
    unlink(path);
    EXPECT(save_world(path) && file_version(path) == SAVE_VERSION);
    reset_land();
    EXPECT(!land_friend_of(99, 22));
    Player at = {0};
    EXPECT(load_into(path, &at) && land_friend_of(99, 22) && land_person_of(99)->ante_enter == ANTE_ENTER_FRIENDS &&
           land_person_of(99)->friends_build && !land_person_of(99)->friends_chests && land_person_of(77)->id == 77);
    save_as_old = 33;
    EXPECT(save_world(path));
    save_as_old = 0;
    reset_land();
    EXPECT(file_version(path) == 33 && load_into(path, &at) && !land_friend_of(99, 22) && land_person_of(99)->ante_enter == ANTE_ENTER_PORTALS);
    /* 34 (the column journals, another session's) had no friends either. */
    land_person_make(99)->friends[0] = 22;
    save_as_old = 34;
    EXPECT(save_world(path));
    save_as_old = 0;
    reset_land();
    EXPECT(file_version(path) == 34 && load_into(path, &at) && !land_friend_of(99, 22));
    unlink(path);
    unlink(beside(path, ".old"));
    {
        LandPerson* p = land_person_make(99);
        EXPECT(p);
        if (p) {
            p->friends[0] = 22, p->friends[1] = 22, p->friends[2] = 99, p->ante_enter = 200, p->antessalas = 9;
            size_t n = land_persons_encode(NULL);
            static uint8_t bytes[8192];
            EXPECT(n <= sizeof bytes);
            land_persons_encode(bytes);
            EXPECT(land_persons_decode(bytes, n));
            const LandPerson* q = land_person_of(99);
            EXPECT(q->friends[0] == 22 && !q->friends[1] && !q->friends[2] && q->ante_enter == ANTE_ENTER_PORTALS && q->antessalas == 1);
            EXPECT(!land_persons_decode(bytes, n - 1) && !land_person_of(99)->id); /* cut short */
            EXPECT(land_persons_decode(NULL, 0));
        }
    }

    land_tell = NULL;
    land_host_seat = NULL;
    set_block(10, 4, 10, AIR);
    reset_portals();
    reset_land();
    shared_world = 0;
    reset_known_players();
    game_init(&gm);
    flat_world(3);
}

static void test_mods_together(const char* example) {
    current = "mods played together";
    int glow = thing_by_name("glow_stone"), berries = thing_by_name("roasted_berries");
    EXPECT(is_mod_block(glow) && is_mod_thing(berries) && mod_layers > 0);
    if (!is_mod_block(glow)) return;
    memcpy(host_things, mod_things, sizeof host_things);
    memcpy(host_pixels, mod_pixels, sizeof host_pixels);
    memcpy(host_palette, palette, sizeof host_palette);
    host_palette_size = palette_size, host_layers = mod_layers;
    memcpy(host_recipes, recipes, sizeof host_recipes);
    host_recipe_count = recipe_count;
    int sv[2];
    EXPECT(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
    static NetConn there, here;
    conn_open(&there, sv[0]);
    conn_open(&here, sv[1]);

    /* A mod's sound (one of the game's own files, as sfx/break.ogg): the host
     * decodes it once, mono at NET_MOD_SOUND_RATE. */
    char from[1400], to[1400];
    snprintf(from, sizeof from, "%s/../../game/tests/tone.ogg", example); /* a plain tone made for the tests */
    snprintf(to, sizeof to, "%s/sounds", packs[0]);
    mkdir(to, 0700);
    snprintf(to, sizeof to, "%s/sounds/sfx", packs[0]);
    mkdir(to, 0700);
    snprintf(to, sizeof to, "%s/sounds/sfx/break.ogg", packs[0]);
    FILE *in = fopen(from, "rb"), *out_file = fopen(to, "wb");
    EXPECT(in && out_file);
    for (int ch; in && out_file && (ch = fgetc(in)) != EOF;) fputc(ch, out_file);
    if (in) fclose(in);
    if (out_file) fclose(out_file);
    mod_sounds_clear();
    host_mod_sounds_make();
    EXPECT(mod_sound_count == 1 && !strcmp(mod_sounds[0].name, "sfx/break.ogg") && mod_sounds[0].length > NET_MOD_SOUND_RATE / 10);
    EXPECT(!mod_sound_find("sfx/break.ogg")); /* the host's own files play at the host: these are for whoever joins */
    int16_t* too_long = malloc((NET_MOD_SOUND_MOST + 1) * 2);
    EXPECT(too_long && !mod_sound_put("sfx/long.ogg", too_long, NET_MOD_SOUND_MOST + 1) && mod_sound_count == 1); /* past the cap: only the host plays it */
    free(too_long);
    static int16_t host_sound[NET_MOD_SOUND_MOST];
    int host_sound_length = mod_sounds[0].length;
    memcpy(host_sound, mod_sounds[0].data, (size_t)host_sound_length * 2);

    /* The host sends the table and each picture, then the sounds, one a step;
     * a client of the game's own things alone (as a joined game is) takes
     * them, and draws and sounds what the host does. */
    EXPECT(host_mods_any());
    host_mods_send(&there);
    int next_sound = 0;
    host_mod_sound_trickle(&there, &next_sound);
    host_mod_sound_trickle(&there, &next_sound); /* none left: nothing more */
    EXPECT(next_sound == 1);
    conn_flush(&there);
    static uint8_t sound_msg[sizeof(NetModSoundHead) + NET_MOD_SOUND_MOST * 2];
    size_t sound_size = 0;
    unsigned sound_turn = net_mods.sound_turn;
    mods_clear();
    EXPECT(!is_mod_thing(glow) && palette_size == BASE_PALETTE && recipe_count == UI_RECIPES && mod_layers == 0);
    static uint8_t table[1 << 16];
    size_t table_size = 0;
    int type, layers = 0;
    const uint8_t* payload;
    size_t n;
    unsigned turn = net_mods.turn;
    for (int wait = 0; wait < 100 && layers < host_layers; wait++) {
        conn_fill(&here);
        while (conn_next(&here, &type, &payload, &n)) {
            if (type == MSG_MODS) {
                EXPECT(n <= sizeof table && net_mods_take(payload, n));
                if (n <= sizeof table) memcpy(table, payload, n), table_size = n;
                EXPECT(net_mods.turn == turn); /* not shown until its pictures have come */
            } else if (type == MSG_MOD_LAYER) {
                EXPECT(net_mod_layer_take(payload, n));
                layers++;
            } else if (type == MSG_MOD_SOUND) {
                EXPECT(n <= sizeof sound_msg && net_mod_sound_take(payload, n));
                if (n <= sizeof sound_msg) memcpy(sound_msg, payload, n), sound_size = n;
            }
        }
        net_wait(here.sock, 0, 10);
        if (sound_size && layers == host_layers) break;
    }
    EXPECT(table_size > 0 && layers == host_layers && net_mods.turn == turn + 1);
    const ModSound* heard_sound = mod_sound_find("sfx/break.ogg");
    EXPECT(sound_size > 0 && net_mods.sound_turn == sound_turn + 1 && heard_sound && heard_sound->length == host_sound_length &&
           !memcmp(heard_sound->data, host_sound, (size_t)host_sound_length * 2));
    /* A sound is taken only as the table told: in its place, once, under a
     * name the game asks for, as long as it says, and never too long. */
    {
        static uint8_t bad_sound[sizeof sound_msg];
        NetModSoundHead sh;
        memcpy(&sh, sound_msg, sizeof sh);
        struct { const char* name; int32_t index, length; size_t cut; } wrong[] = {
            {"sfx/break.ogg", 0, 0, 0},           /* the same again */
            {"../break.ogg", 0, 0, 0},            {"sfx/Break.ogg", 0, 0, 0}, {"sfx/break.wav", 0, 0, 0}, {"/sfx/break.ogg", 0, 0, 0},
            {"sfx/other.ogg", 1, 0, 0},           /* a place the table did not tell of */
            {"sfx/other.ogg", 0, NET_MOD_SOUND_MOST + 1, 0},
            {"sfx/other.ogg", 0, 0, 2},           /* shorter than it says */
        };
        for (size_t k = 0; k < sizeof wrong / sizeof wrong[0]; k++) {
            net_mods.sounds_got = 0; /* as if it were the first again */
            memcpy(bad_sound, sound_msg, sound_size);
            NetModSoundHead w2 = sh;
            memset(w2.name, 0, sizeof w2.name);
            snprintf(w2.name, sizeof w2.name, "%s", wrong[k].name);
            w2.index = wrong[k].index;
            if (wrong[k].length) w2.length = wrong[k].length;
            memcpy(bad_sound, &w2, sizeof w2);
            EXPECT(!net_mod_sound_take(bad_sound, sound_size - wrong[k].cut));
        }
        net_mods.sounds_got = 1;
        int told = mod_sounds_told;
        mod_sounds_told = 0; /* before any table: none */
        net_mods.sounds_got = 0;
        EXPECT(!net_mod_sound_take(sound_msg, sound_size));
        mod_sounds_told = told;
        net_mods.sounds_got = 1;
    }
    EXPECT(mods_as_told());
    EXPECT(is_mod_block(glow) && gives_light(glow) && palette_index(glow) >= BASE_PALETTE && palette_index(berries) >= BASE_PALETTE);
    /* So the chunks that follow have the mods' blocks as they are; without the table, stone. */
    flat_world(3);
    static uint8_t packed[CHUNK_ENCODED_MAX];
    world_put(20, 5, 20, glow);
    size_t size = net_encode_chunk(1, 1, packed);
    world_put(20, 5, 20, AIR);
    EXPECT(net_decode_chunk(1, 1, packed, size, 0) && block_at(20, 5, 20) == glow);
    mods_clear();
    EXPECT(net_decode_chunk(1, 1, packed, size, 0) && block_at(20, 5, 20) == STONE);
    EXPECT(net_mods_take(table, table_size) && mods_as_told() == (host_layers == 0)); /* the pictures come again after it */

    /* A table that does not hold together is refused whole: the game's own things stay. */
    static uint8_t forged[1 << 16];
    NetModsHead head;
    memcpy(&head, table, sizeof head);
    size_t things_at = sizeof head, palette_at = things_at + (size_t)head.things * sizeof(NetModThing);
    size_t recipes_at = palette_at + (size_t)head.palette * sizeof(int32_t);
    NetModThing first;
    memcpy(&first, table + things_at, sizeof first);
    struct { const char* what; size_t at; const void* bytes; size_t n; int cut; } bad[] = {
        {"short", 0, NULL, 0, 1},
        {"a base block's number", things_at + offsetof(NetModThing, thing), &(int32_t){STONE}, 4, 0},
        {"an item's number for a block", things_at + offsetof(NetModThing, thing), &(int32_t){THING_TYPES - 1}, 4, 0},
        {"a name scripts cannot know", things_at + offsetof(NetModThing, name), "Glow Stone!", 12, 0},
        {"the game's part of the palette", palette_at, &(int32_t){DIRT}, 4, 0},
        {"a palette place of nothing", recipes_at - 4, &(int32_t){THING_TYPES + 9}, 4, 0},
        {"too many layers", offsetof(NetModsHead, layers), &(int32_t){MAX_MOD_LAYERS + 1}, 4, 0},
    };
    for (size_t k = 0; k < sizeof bad / sizeof bad[0]; k++) {
        mods_clear();
        memcpy(forged, table, table_size);
        if (bad[k].bytes) memcpy(forged + bad[k].at, bad[k].bytes, bad[k].n);
        int taken = net_mods_take(forged, table_size - (size_t)bad[k].cut);
        if (taken) printf("FAIL? taken: %s\n", bad[k].what);
        EXPECT(!taken && !is_mod_thing(glow) && palette_size == BASE_PALETTE);
    }
    /* Two things of the same number, or of the same name. */
    if (head.things >= 2) {
        mods_clear();
        memcpy(forged, table, table_size);
        memcpy(forged + things_at + sizeof(NetModThing), &first, sizeof first);
        EXPECT(!net_mods_take(forged, table_size) && !is_mod_thing(glow));
    }
    /* What only looks wrong is mended: a layer of none of the table's, a
     * flag that is not 0 or 1, a label with control characters, a recipe
     * that makes what is not in the palette (left out). */
    memcpy(forged, table, table_size);
    NetModThing w = first;
    w.layer[0] = LAYERS + head.layers + 5;
    w.light = 7;
    memcpy(w.label[0], "Pedra\033[31m", 11);
    memcpy(forged + things_at, &w, sizeof w);
    if (head.recipes > 0) forged[recipes_at + offsetof(UiRecipe, output)] = (uint8_t)(head.palette + 3);
    EXPECT(net_mods_take(forged, table_size));
    EXPECT(mod_things[first.thing].layer[0] == -1 && mod_things[first.thing].light == 1);
    EXPECT(!strchr(mod_things[first.thing].label[0], '\033'));
    EXPECT(recipe_count == head.recipes - (head.recipes > 0));
    /* A picture is taken only for a layer of the table, of the right size. */
    static uint8_t layer[4 + 16 * 16 * 4];
    memset(layer, 0x5a, sizeof layer);
    memcpy(layer, &(int32_t){0}, 4);
    EXPECT(net_mod_layer_take(layer, sizeof layer) == (head.layers > 0));
    EXPECT(!net_mod_layer_take(layer, sizeof layer - 1));
    memcpy(layer, &(int32_t){head.layers}, 4);
    EXPECT(!net_mod_layer_take(layer, sizeof layer));
    memcpy(layer, &(int32_t){-1}, 4);
    EXPECT(!net_mod_layer_take(layer, sizeof layer));

    /* Leaving the host's game: its mods are forgotten, and nothing was written. */
    EXPECT(net_mods_take(table, table_size) && is_mod_thing(glow));
    net_client_stop();
    EXPECT(!is_mod_thing(glow) && palette_size == BASE_PALETTE && recipe_count == UI_RECIPES && mod_layers == 0);
    EXPECT(!mod_sound_find("sfx/break.ogg") && mod_sound_count == 0);

    /* For an app whose own screens show them (ModThings.kt reads it): the
     * palette past the game's places, each thing laid out as it says, then
     * the recipes as the game keeps them. */
    {
        mods_as_host();
        static uint8_t view[MODS_VIEW_MOST];
        int size = mods_view(view);
        int32_t base, count, made;
        memcpy(&base, view + 1, 4);
        memcpy(&count, view + 5, 4);
        EXPECT(view[0] == 1 && base == BASE_PALETTE && count == palette_size - BASE_PALETTE && count == 2);
        int at = 9 + (palette_index(glow) - BASE_PALETTE) * 144;
        int32_t number, kind;
        memcpy(&number, view + at, 4);
        memcpy(&kind, view + at + 4 + 128 + 8, 4);
        EXPECT(number == glow && !strcmp((const char*)view + at + 4, "glow_stone") && kind == THING_BLOCK &&
               !strcmp((const char*)view + at + 4 + 32 + 48, host_things[glow].label[1]));
        memcpy(&made, view + 9 + count * 144, 4);
        EXPECT(made == recipe_count && size == 9 + count * 144 + 4 + made * (int)sizeof(UiRecipe) && size <= MODS_VIEW_MOST);
        EXPECT(!memcmp(view + 9 + count * 144 + 4, recipes, sizeof(UiRecipe) * (size_t)made));
        mods_clear();
    }

    /* A world with no mods tells nothing. */
    EXPECT(!host_mods_any());
    host_mods_send(&there);
    EXPECT(there.out.len == 0);

    /* What a script says goes to the player it acts for: a joined one is sent
     * it as a line from nobody, to them alone; this game's own sees it as alone. */
    mods_as_host();
    memset(&host, 0, sizeof host);
    host.open = 1;
    host.clients[0].conn = there;
    host.clients[0].seat = &seats[1];
    static uint8_t sent_mark;
    host.clients[0].sent = &sent_mark;
    host.local = &seats[0];
    said[0] = 0;
    script_say = remember_say;
    net_host_script_say();
    me = &seats[1];
    script_say("Que queijo bom");
    me = &seats[0];
    script_say("Para quem hospeda");
    EXPECT(!strcmp(said, "Para quem hospeda"));
    conn_flush(&host.clients[0].conn);
    NetSaid heard;
    int got = 0;
    for (int wait = 0; wait < 50 && !got; wait++) {
        conn_fill(&here);
        while (conn_next(&here, &type, &payload, &n))
            if (type == MSG_SAID && n == sizeof heard) {
                memcpy(&heard, payload, sizeof heard);
                got++;
            }
        net_wait(here.sock, 0, 10);
    }
    EXPECT(got == 1 && net_said_fits(&heard) && heard.seat == -1 && heard.kind == SAY_TEXT && !strcmp(heard.text, "Que queijo bom"));
    script_say = host_script_local;
    there = host.clients[0].conn; /* its buffers, as they are now */
    memset(&host, 0, sizeof host);
    conn_close(&there);
    conn_close(&here);
}

/* What everything is made of (materials.c): every reaction closes its
 * elements, every matter's parts come to a thousand, the same mix is the
 * same matter, and the properties come out as they should. */
static void test_materials(void) {
    current = "materials";
    materials_init();
    for (int r = 0; r < reaction_count; r++) EXPECT(reaction_closes(r));
    Reaction kept = reactions[0];
    reactions[0].out[0].n = 2; /* carbon burning to twice the smoke: made from nothing */
    EXPECT(!reaction_closes(0));
    reactions[0] = kept;
    for (int m = 1; m < matter_count; m++) {
        int sum = 0;
        for (int k = 0; k < matters[m].n; k++) sum += matter_shares[matters[m].first + k].part;
        EXPECT(sum == 1000);
    }
    /* Every block is made of something but what belongs to the lore. */
    for (int b = 0; b < BLOCK_TYPES; b++) {
        int lore = b == BEACON_OFF || b == BEACON_ON || b == PORTAL || b == LAMPPOST;
        EXPECT(lore ? matter_of_block(b) == MATTER_NONE : matter_of_block(b) > MATTER_NONE);
    }
    EXPECT(matter_of_block(AIR) == matter_air && matter_share(matter_air, S_OXYGEN) == 232);
    /* The same mix, in any order and any sum. */
    Share bronze[3] = {{S_TIN, 12}, {S_COPPER, 80}, {S_COPPER, 8}};
    EXPECT(matter_make(bronze, 3) == matter_bronze);
    Share none[1] = {{S_TIN, 0}};
    EXPECT(matter_make(none, 1) == MATTER_NONE);
    /* Bronze melts below copper and above tin; metal lets heat through,
     * stone less, wood little, wool least. */
    EXPECT(matters[matter_bronze].melt < substances[S_COPPER].melt && matters[matter_bronze].melt > substances[S_TIN].melt);
    EXPECT(matters[matter_iron].conduct > matters[matter_rock].conduct);
    EXPECT(matters[matter_rock].conduct > matters[matter_wood].conduct);
    EXPECT(matters[matter_wood].conduct > matters[matter_of_block(WOOL)].conduct);
    EXPECT(matters[matter_iron].density > matters[matter_rock].density && matters[matter_rock].density > matters[matter_wood].density);
    /* Wood burns; stone and glass do not. */
    EXPECT(matters[matter_wood].ignite > 0 && matters[matter_planks].ignite > 0);
    EXPECT(matters[matter_rock].ignite == 0 && matters[matter_glass].ignite == 0);
    /* The other side's matter is the other side's. */
    EXPECT(matters[matter_of_block(LUME)].side == SIDE_OTHER && matters[matter_of_block(SHADE)].side == SIDE_OTHER);
    EXPECT(matters[matter_rock].side == SIDE_OURS);
    EXPECT(substance_named("water") == S_WATER && substance_named("nothing") < 0);
    EXPECT(fabsf(substance_molar(S_WATER) - 18.015f) < 0.01f);
}

/* A flat stone world with the first player standing at x, z, the heat
 * forgotten. */
static void heat_world(float x, float z) {
    flat_world(10);
    seats[0].used = 1;
    seats[0].dim = 0;
    seats[0].body.x = x;
    seats[0].body.y = 11;
    seats[0].body.z = z;
    laws_fire_spreads = 0;
    laws_furnaces_burn = 0;
    laws_given_out = laws_flames_gave = 0;
    day_time = 0.5f;
}

static void heat_steps(int steps) {
    for (int i = 0; i < steps; i++) laws_step(i, 1 / 30.0f, 0);
}

/* The heat kept from the air's temperature in the hot spots that are not
 * flames, with what went out and what the flames gave. */
static double heat_balance(void) {
    double e = 0;
    for (int k = 0; k < heat_in[0].count; k++) {
        const Hot* h = &heat_in[0].hot[k];
        if (h->kind == HOT_PLAIN) e += (double)h->holds * (h->t - laws_ambient(h->x, h->y, h->z));
    }
    return e + laws_given_out - laws_flames_gave;
}

/* Heat as a law (laws.c): kept, at rest never past, the same twice, far
 * away caught up, and fire. */
/* Looking round a player for what is hot (laws_look) passes a section all
 * of one block that is not hot at once: it still finds every source within
 * its reach, in air, in stone, at a section's edge, and nothing beyond. */
static void test_heat_look(void) {
    current = "heat look";
    materials_init();
    heat_world(40.5f, 40.5f);
    const int px = 40, py = 11, pz = 40;
    /* Campfires and lamps over the cube a player looks through, and round its edges. */
    int put = 0;
    for (int k = 0; k < 60; k++) {
        int x = px - 18 + (int)(hash3(k, 1, 9) % 37), y = 1 + (int)(hash3(k, 2, 9) % 40), z = pz - 18 + (int)(hash3(k, 3, 9) % 37);
        set_block(x, y, z, k % 3 ? CAMPFIRE : LAMP);
    }
    set_block(px, 0, pz, CAMPFIRE); /* the lowest it looks at (the place's floor) */
    set_block(px + 1, py + LAWS_LOOK_R, pz, CAMPFIRE); /* the highest */
    set_block(px + 2, 15, pz, LAMP);                   /* the top of a section */
    set_block(px + 3, 16, pz, LAMP);                   /* the bottom of the next */
    laws_reset(); /* only what the look finds */
    int want = 0;
    for (int x = px - LAWS_LOOK_R; x <= px + LAWS_LOOK_R; x++)
        for (int z = pz - LAWS_LOOK_R; z <= pz + LAWS_LOOK_R; z++)
            for (int y = py - LAWS_LOOK_R; y <= py + LAWS_LOOK_R; y++)
                want += y >= 0 && y < WY && laws_source(block_at(x, y, z)) > 0;
    int side = 2 * LAWS_LOOK_R + 1;
    for (int i = 0; i < side * side / LAWS_LOOK_COLS + 2; i++) laws_look(0);
    int found = 0;
    for (int k = 0; k < heat_in[0].count; k++) {
        const Hot* h = &heat_in[0].hot[k];
        found += h->kind == HOT_SOURCE;
        put += abs(h->x - px) > LAWS_LOOK_R || abs(h->z - pz) > LAWS_LOOK_R || abs(h->y - py) > LAWS_LOOK_R; /* none beyond */
    }
    EXPECT(want > 10 && found == want && put == 0);
    EXPECT(laws_find(px, 0, pz) >= 0 && laws_find(px + 1, py + LAWS_LOOK_R, pz) >= 0);
    EXPECT(laws_find(px + 2, 15, pz) >= 0 && laws_find(px + 3, 16, pz) >= 0);
    laws_reset();
}

static void test_heat(void) {
    current = "heat";
    materials_init();
    /* An exchange comes to rest and never goes past, and a long time in one
     * go is as many short ones. */
    float a = 400, b = 0, ca = 2e6f, cb = 1e6f;
    for (int i = 0; i < 10; i++) {
        float q = laws_exchange(a, ca, b, cb, 4000, 1);
        a -= q / ca;
        b += q / cb;
    }
    float once = laws_exchange(400, ca, 0, cb, 4000, 10);
    EXPECT(fabsf((400 - a) * ca - once) < once * 1e-4f);
    EXPECT(fabsf(a * ca + b * cb - 400 * ca) < 400 * ca * 1e-5f);
    float rest = laws_exchange(400, ca, 0, cb, 4000, 1e9f);
    EXPECT(400 - rest / ca >= rest / cb - 1e-2f); /* never past: they meet */
    EXPECT(fabsf(laws_exchange(400, ca, 16, 0, 4000, 1e9f) - 384 * ca) < 384 * ca * 1e-5f);

    /* The air: warmest in the afternoon, coldest before dawn, no jump at
     * midnight, the swing smaller deep under the rock. */
    heat_world(32.5f, 32.5f);
    day_count = 7;
    day_time = 0.6f;
    float afternoon = laws_ambient(5, 11, 5);
    day_time = 0.1f;
    float dawn = laws_ambient(5, 11, 5);
    EXPECT(afternoon > dawn + 8);
    day_time = 0.99999f;
    float before = laws_ambient(5, 11, 5);
    day_count = 8;
    day_time = 0;
    EXPECT(fabsf(laws_ambient(5, 11, 5) - before) < 0.05f);
    float deep_noon, deep_dawn;
    for (int y = 11; y < 30; y++) world_put(5, y, 5, STONE);
    day_time = 0.6f;
    deep_noon = laws_ambient(5, 2, 5);
    day_time = 0.1f;
    deep_dawn = laws_ambient(5, 2, 5);
    EXPECT(fabsf(deep_noon - deep_dawn) < (afternoon - dawn) * 0.1f);
    EXPECT(fabsf(deep_noon - 12) < 1);
    /* The depth counts the earth up to the column's highest block, past
     * the air between (laws_depth starts at scan_from). */
    EXPECT(laws_depth(5, 2, 5) == 27); /* the floor's 3 to 10, the stone's 11 to 29 */
    world_put(5, WY - 1, 5, STONE);
    EXPECT(laws_depth(5, 2, 5) == 28);
    world_put(5, WY - 1, 5, AIR);

    /* A hot block in the stone floor: what it loses, the stone and the air
     * take; nothing ends hotter than it began, or colder than the air. */
    heat_world(32.5f, 32.5f);
    float air = laws_ambient(30, 10, 30);
    EXPECT(laws_add(30, 10, 30, matter_at(30, 10, 30), 400, HOT_PLAIN) == 0);
    double start = heat_balance();
    heat_steps(30 * 60);
    EXPECT(heat_in[0].count > 1); /* it warmed the stone round it */
    EXPECT(fabs(heat_balance() - start) < fabs(start) * 1e-3);
    int hot = laws_find(30, 10, 30);
    EXPECT(hot >= 0 && heat_in[0].hot[hot].t < 400 && heat_in[0].hot[hot].t > air + 10);
    float stay = hot >= 0 ? heat_in[0].hot[hot].t : 0;
    for (int k = 0; k < heat_in[0].count; k++) {
        const Hot* h = &heat_in[0].hot[k];
        EXPECT(h->t <= 400.01f && h->t >= laws_ambient(h->x, h->y, h->z) - LAWS_LET_GO);
    }
    EXPECT(laws_temp_at(30, 10, 30) == stay && laws_temp_at(60, 10, 60) == laws_ambient(60, 10, 60));

    /* The same twice. */
    int count = heat_in[0].count, same = 1;
    static Hot first[LAWS_HOTS];
    memcpy(first, heat_in[0].hot, sizeof(Hot) * (size_t)count);
    heat_world(32.5f, 32.5f);
    laws_add(30, 10, 30, matter_at(30, 10, 30), 400, HOT_PLAIN);
    heat_steps(30 * 60);
    for (int k = 0; k < count && k < heat_in[0].count; k++) {
        const Hot *h = &heat_in[0].hot[k], *o = &first[k];
        same = same && h->x == o->x && h->y == o->y && h->z == o->z && h->kind == o->kind && h->t == o->t;
    }
    EXPECT(heat_in[0].count == count && same);

    /* Far from everyone nothing runs; back, it catches up on the time away. */
    heat_world(60.5f, 60.5f);
    laws_add(10, 10, 10, matter_at(10, 10, 10), 400, HOT_PLAIN);
    heat_steps(30 * 60);
    EXPECT(heat_in[0].count == 1 && heat_in[0].hot[0].t == 400);
    seats[0].body.x = seats[0].body.z = 32.5f;
    heat_steps(1);
    hot = laws_find(10, 10, 10);
    EXPECT(hot >= 0);
    if (hot >= 0) {
        float back = heat_in[0].hot[hot].t, near = laws_ambient(10, 10, 10);
        heat_world(32.5f, 32.5f);
        laws_add(10, 10, 10, matter_at(10, 10, 10), 400, HOT_PLAIN);
        heat_steps(30 * 60 + 1);
        int k = laws_find(10, 10, 10);
        float stayed = k >= 0 ? heat_in[0].hot[k].t : near;
        EXPECT(back < 400 && fabsf(back - stayed) < 0.3f * (400 - near));
    }

    /* A campfire, found by looking round the player: it warms the stone
     * under it, and the nearer more. */
    heat_world(20.5f, 24.5f);
    set_block(20, 11, 20, CAMPFIRE);
    heat_steps(30 * 90);
    int fire = laws_find(20, 11, 20), under = laws_find(20, 10, 20), beside = laws_find(21, 10, 20);
    EXPECT(fire >= 0 && heat_in[0].hot[fire].kind == HOT_SOURCE);
    EXPECT(under >= 0 && heat_in[0].hot[under].t > laws_ambient(20, 10, 20) + 30);
    EXPECT(under >= 0 && beside >= 0 && heat_in[0].hot[under].t > heat_in[0].hot[beside].t);
    /* Put out, it is let go and the stone cools. */
    set_block(20, 11, 20, AIR);
    float warm = under >= 0 ? heat_in[0].hot[under].t : 0;
    heat_steps(30 * 60);
    EXPECT(laws_find(20, 11, 20) < 0 && laws_temp_at(20, 10, 20) < warm);

    /* As the game is now, fire does not spread: planks by a campfire get
     * warm and stay; and the other side's matter takes none of our heat. */
    heat_world(20.5f, 24.5f);
    set_block(20, 11, 20, CAMPFIRE);
    set_block(21, 11, 20, PLANKS);
    set_block(19, 11, 20, LUME);
    heat_steps(30 * 300);
    EXPECT(block_at(21, 11, 20) == PLANKS && laws_temp_at(21, 11, 20) > laws_ambient(21, 11, 20) + 50);
    EXPECT(block_at(19, 11, 20) == LUME && laws_find(19, 11, 20) < 0);

    /* Fire, when it spreads (off in the game): a row of planks lit at one
     * end burns along and away; the stone under it does not burn; the same
     * twice. */
    uint8_t ends[2][8];
    for (int run = 0; run < 2; run++) {
        heat_world(20.5f, 24.5f);
        laws_fire_spreads = 1;
        for (int x = 16; x < 24; x++) set_block(x, 11, 20, PLANKS);
        EXPECT(laws_ignite(16, 11, 20) && !laws_ignite(16, 10, 20));
        heat_steps(30 * 600);
        for (int x = 16; x < 24; x++) ends[run][x - 16] = (uint8_t)block_at(x, 11, 20);
        for (int x = 16; x < 24; x++) EXPECT(block_at(x, 11, 20) == AIR);
        EXPECT(block_at(16, 10, 20) == STONE);
    }
    EXPECT(!memcmp(ends[0], ends[1], sizeof ends[0]));
    laws_fire_spreads = 0;
    flat_world(0);
}

/* The cold by the temperature (laws.c, the body): the night takes, a coat
 * keeps, water takes more, a fire gives, the mist's cold stays by a fire;
 * and the world's choice between it, the simple one and none. */
static void test_cold(void) {
    current = "cold";
    materials_init();
    heat_world(32.5f, 32.5f);
    Seat* s = &seats[0];
    day_count = 3;
    /* Night in the open, at the air's temperature. */
    day_time = 0.1f;
    float night_air = laws_ambient(32, 12, 32);
    EXPECT(night_air < 14);
    laws_felt_forget();
    float open = laws_body_rate(s, 1, 0, 0, 0, 0, 1);
    float coat = laws_body_rate(s, 1, 0, 0, 0, 1, 1);
    float wet = laws_body_rate(s, 1, 0, 0, 1, 0, 1);
    float roof = laws_body_rate(s, 1, 0, 1, 0, 0, 1);
    float hungry = laws_body_rate(s, 1, 0, 0, 0, 0, 0);
    EXPECT(open < 0 && coat > open && wet < open && roof > open && hungry < open);
    /* The afternoon warms. */
    day_time = 0.6f;
    laws_felt_forget();
    EXPECT(laws_body_rate(s, 1, 0, 0, 0, 0, 1) > 0);
    /* By a campfire at night: warm, the nearer the more; the mist's cold
     * stays even there. */
    day_time = 0.1f;
    set_block(33, 11, 32, CAMPFIRE);
    heat_steps(30 * 5);
    laws_felt_forget();
    float felt_near = laws_felt(32.5f, 11, 32.5f);
    s->body.x = 36.5f;
    float felt_far = laws_felt(36.5f, 11, 32.5f);
    s->body.x = 32.5f;
    EXPECT(felt_near > felt_far && felt_far > night_air && felt_near <= night_air + 40.01f);
    laws_felt_forget();
    float fire = laws_body_rate(s, 1, 0, 0, 0, 0, 1), fire_mist = laws_body_rate(s, 1, 1, 0, 0, 0, 1);
    EXPECT(fire > 0 && fire_mist < fire);
    /* Looked at again only every few steps. */
    set_block(33, 11, 32, AIR);
    heat_steps(30 * 30);
    EXPECT(laws_body_rate(s, 2, 0, 0, 0, 0, 1) == fire);
    EXPECT(laws_body_rate(s, 1 + BODY_FELT_EVERY, 0, 0, 0, 0, 1) < fire);
    /* The world's choice. */
    laws_options("temperature", "spreads", NULL);
    EXPECT(laws_cold_mode == COLD_TEMPERATURE && laws_fire_spreads);
    laws_options("off", NULL, NULL);
    EXPECT(laws_cold_mode == COLD_OFF && !laws_fire_spreads);
    laws_options(NULL, NULL, NULL);
    EXPECT(laws_cold_mode == COLD_SIMPLE && !laws_fire_spreads);
    laws_options("nonsense", "nonsense", NULL);
    EXPECT(laws_cold_mode == COLD_SIMPLE && !laws_fire_spreads);
    /* In play: none keeps the body warm; by the temperature the night
     * takes; the simple one is as before. */
    static Game g;
    g.survival = 1;
    g.day_seconds = 900;
    me = s;
    game_for(&g, s);
    s->warmth = 5;
    laws_options("off", NULL, NULL);
    step_survival(&g, 1, 0);
    EXPECT(s->warmth == MAX_WARMTH && s->cold_rate == 0);
    laws_options("temperature", NULL, NULL);
    laws_felt_forget();
    s->warmth = 5;
    step_survival(&g, 1, 0);
    EXPECT(s->cold_rate < 0 && s->warmth < 5);
    laws_options(NULL, NULL, NULL);
    g.is_night = 1;
    s->sheltered = 0;
    s->warmth = 5;
    step_survival(&g, 1, 0);
    EXPECT(s->cold_rate < 0 && fabsf(s->cold_rate - -0.045f) < 0.03f);
    flat_world(0);
}

/* A boiler of iron over a campfire, the water at the bottom and air above
 * it: walls at x 30..32, y 12..15, z 30..32, the inside 31, 13..14, 31.
 * [top]: the block that closes it above. */
static void boiler_world(int top) {
    heat_world(31.5f, 36.5f);
    for (int x = 30; x <= 32; x++)
        for (int y = 12; y <= 15; y++)
            for (int z = 30; z <= 32; z++) set_block(x, y, z, METAL);
    set_block(31, 13, 31, WATER);
    set_block(31, 14, 31, AIR);
    set_block(31, 15, 31, top);
    set_block(31, 11, 31, CAMPFIRE);
    /* A strong furnace under it: the bottom held at 400 degrees (a campfire
     * takes some twelve minutes to boil this much iron and water). */
    laws_add(31, 12, 31, matter_at(31, 12, 31), 400, HOT_SOURCE);
}

static void boiler_steps(int steps, float* most) {
    for (int i = 0; i < steps; i++) {
        laws_step(i, 1 / 30.0f, 0);
        pressure_step(i, 1 / 30.0f, 0);
        for (int k = 0; most && k < vessels_in[0].count; k++)
            if (vessels_in[0].v[k].used && vessels_in[0].v[k].p > *most) *most = vessels_in[0].v[k].p;
    }
}

static const Vessel* boiler_found(void) {
    for (int k = 0; k < vessels_in[0].count; k++)
        if (vessels_in[0].v[k].used) return &vessels_in[0].v[k];
    return NULL;
}

/* Pressure (pressure.c): what is closed in the cubes, water boiling into
 * steam, the gas law, the weakest wall tearing, the same twice. */
static void test_pressure(void) {
    current = "pressure";
    materials_init();
    /* The boiling point rises with the pressure, on one curve. */
    EXPECT(fabsf(boil_at(1) - 100) < 0.01f && boil_at(10) > 170 && boil_at(10) < 180);
    EXPECT(fabsf(steam_holds(boil_at(4)) - 4) < 0.01f);
    /* Water carries heat by moving: far better than its own conduction. */
    EXPECT(laws_conduct(matter_of_block(WATER)) >= LAWS_FLOWS && laws_conduct(matter_rock) < LAWS_FLOWS);

    /* An iron boiler closes: found from its water once it is hot, its
     * volume the two blocks inside, its walls of iron holding much. */
    boiler_world(METAL);
    Vessel v;
    memset(&v, 0, sizeof v);
    EXPECT(vessel_search(&v, 31, 14, 31));
    EXPECT(fabsf(v.volume - 2) < 0.01f && v.waters == 1 && v.walls == 10);
    for (int w = 0; w < v.walls; w++) EXPECT(v.wall[w].holds > 20 && v.wall[w].holds < 60); /* held by their joints */
    float most = 1;
    boiler_steps(30 * 240, &most);
    const Vessel* b = boiler_found();
    EXPECT(b != NULL && b->closed);
    EXPECT(most > 1.5f && b && b->t > 100 && b->steam > 0);
    EXPECT(b && fabsf(b->p - vessel_pressure(b)) < 1e-3f && b->p <= most);
    EXPECT(block_at(31, 15, 31) == METAL); /* iron holds it */
    /* The same twice. */
    float first_p = b ? b->p : 0, first_steam = b ? b->steam : 0;
    boiler_world(METAL);
    boiler_steps(30 * 240, NULL);
    b = boiler_found();
    EXPECT(b && b->p == first_p && b->steam == first_steam);

    /* A stone lid holds little: it tears, falls as rubble, the steam goes
     * out, the pressure is the air's again. */
    boiler_world(STONE);
    memset(&v, 0, sizeof v);
    EXPECT(vessel_search(&v, 31, 14, 31));
    float weakest = 1e9f;
    for (int w = 0; w < v.walls; w++) weakest = fminf(weakest, v.wall[w].holds);
    EXPECT(weakest < 2);
    int drops_before = drops_count();
    most = 1;
    boiler_steps(30 * 240, &most);
    EXPECT(block_at(31, 15, 31) == AIR && drops_count() > drops_before);
    EXPECT(most > 1 && most < 1 + weakest + 1.5f);
    b = boiler_found();
    EXPECT(!b || !b->closed);
    EXPECT(block_at(30, 15, 31) == METAL && block_at(31, 12, 31) == METAL); /* only that one */

    /* A hole through a wall, one cube wide, in the cubes: open. */
    boiler_world(METAL);
    uint8_t cubes[CUBES_BYTES];
    memset(cubes, 0xff, sizeof cubes);
    for (int i = 0; i < CARVE_RES; i++) cubes[i * CARVE_RES + 4] &= (uint8_t)~(1u << 4);
    EXPECT(carve_block(32, 14, 31, CARVE_RES, cubes));
    memset(&v, 0, sizeof v);
    EXPECT(!vessel_search(&v, 31, 14, 31));
    /* Without the hole, a thin carved wall: closed, and, one piece with the
     * space inside it, it has no joint to give: it holds more than the
     * whole blocks laid round it, which only their joints keep. */
    memset(cubes, 0, sizeof cubes);
    for (int j = 0; j < CARVE_RES; j++) cubes[7 * CARVE_RES + j] = 0xff; /* only the outer layer, x = 7 */
    EXPECT(carve_block(32, 14, 31, CARVE_RES, cubes));
    memset(&v, 0, sizeof v);
    EXPECT(vessel_search(&v, 31, 14, 31));
    float thin = 1e9f, whole = 0;
    for (int w = 0; w < v.walls; w++) {
        if (v.wall[w].x == 32 && v.wall[w].y == 14 && v.wall[w].z == 31) thin = v.wall[w].holds;
        else whole = fmaxf(whole, v.wall[w].holds);
    }
    EXPECT(thin > whole * 4 && thin < 1e8f);

    /* The strength is the matter's and how it is put together: sand holds
     * nothing, stone as it lies holds more than stone bricks laid with
     * joints, wood along its grain more than boards set together, iron
     * most; the lore's and the other side's do not tear. */
    EXPECT(block_strength(SAND) < 0.1f && block_strength(STONE) > block_strength(STONE_BRICKS));
    EXPECT(block_strength(WOOD) > block_strength(PLANKS) && block_strength(METAL) > 100 * block_strength(STONE_BRICKS));
    EXPECT(block_strength(LUME) < 0 && block_strength(PORTAL) < 0 && joint_strength(METAL, METAL) < block_strength(METAL) / 100);

    /* Too big to be closed for the pressure: 5 x 5 x 5 inside. */
    heat_world(31.5f, 40.5f);
    for (int x = 28; x <= 34; x++)
        for (int y = 11; y <= 17; y++)
            for (int z = 28; z <= 34; z++) set_block(x, y, z, x == 28 || x == 34 || y == 11 || y == 17 || z == 28 || z == 34 ? METAL : AIR);
    memset(&v, 0, sizeof v);
    EXPECT(!vessel_search(&v, 31, 14, 31));
    /* Open to the sky: nothing closes. */
    boiler_world(AIR);
    memset(&v, 0, sizeof v);
    EXPECT(!vessel_search(&v, 31, 14, 31));
    boiler_steps(30 * 60, NULL);
    EXPECT(pressure_at(31, 14, 31) == 1);

    /* The save keeps the world's heat and its boilers (version 36): the
     * same hot spots, the same water and steam, found closed again. */
    boiler_world(METAL);
    boiler_steps(30 * 240, NULL);
    b = boiler_found();
    float kept_steam = b ? b->steam : -1, kept_water = b ? b->water : -1, kept_t = laws_temp_at(31, 13, 31);
    int kept_hots = heat_in[0].count;
    const char* path = tmp_path("heat.hpbw");
    unlink(path);
    Player p = seats[0].body, q = {0};
    EXPECT(b && kept_steam > 0 && save_as(path, &p) && file_version(path) == SAVE_VERSION);
    laws_reset();
    EXPECT(heat_in[0].count == 0 && !boiler_found());
    EXPECT(load_into(path, &q));
    b = boiler_found();
    EXPECT(b && b->closed && b->steam == kept_steam && b->water == kept_water && fabsf(b->p - vessel_pressure(b)) < 1e-4f);
    EXPECT(heat_in[0].count == kept_hots && laws_temp_at(31, 13, 31) == kept_t);
    unlink(path);
    /* Bytes that are not the laws' are left out, whatever they say. */
    uint8_t lie[64];
    memset(lie, 0xff, sizeof lie);
    laws_reset();
    EXPECT(!laws_decode(lie, sizeof lie) && heat_in[0].count == 0);
    LawsHead head = {sizeof(HotRecord), 2, sizeof(VesselRecord), 0};
    HotRecord bad[2] = {{31, 13, 31, 9, 0, 50, 0}, {31, 13, 31, HOT_PLAIN, 0, NAN, 0}};
    memcpy(lie, &head, sizeof head);
    memcpy(lie + sizeof head, bad, sizeof bad);
    EXPECT(!laws_decode(lie, sizeof head + sizeof bad) && heat_in[0].count == 0);
    flat_world(0);
}

static int parts_frame; /* the step count, on from one call to the next */
static void parts_steps(int steps) {
    for (int i = 0; i < steps; i++, parts_frame++) {
        laws_step(parts_frame, 1 / 30.0f, 0);
        pressure_step(parts_frame, 1 / 30.0f, 0);
        parts_step(parts_frame, 1 / 30.0f, 0);
    }
}

/* An iron pipe standing from the floor, one block inside: walls at x and z
 * 30..32 round 31, 31, from y 12 to 20, open at the top; water at 13, air
 * at 14, a loose iron block at 15 (the piston), the bottom held hot. */
static void piston_world(void) {
    heat_world(31.5f, 36.5f);
    parts_frame = 0;
    for (int y = 12; y <= 20; y++)
        for (int x = 30; x <= 32; x++)
            for (int z = 30; z <= 32; z++) set_block(x, y, z, x == 31 && z == 31 && y > 12 ? AIR : METAL);
    set_block(31, 13, 31, WATER);
    set_block(31, 15, 31, METAL);
    EXPECT(parts_strike(31, 15, 31) == 1);
    laws_add(31, 12, 31, matter_at(31, 12, 31), 400, HOT_SOURCE);
}

/* Parts that move (parts.c): the hammer looses and fixes, a loose block
 * with nothing under it falls, steam lifts a piston once the pressure is
 * over its weight, nothing is pushed out of the way, the same twice, and
 * the save keeps what is loose. */
static void test_parts(void) {
    current = "parts";
    materials_init();
    heat_world(20.5f, 24.5f);
    /* The hammer: a fixed block comes loose, a loose one is fixed again;
     * air and the lore's things do not come loose. */
    set_block(20, 14, 20, STONE);
    EXPECT(parts_strike(20, 14, 20) == 1 && loose_find(20, 14, 20) >= 0);
    EXPECT(parts_strike(20, 14, 20) == 0 && loose_find(20, 14, 20) < 0);
    EXPECT(parts_strike(20, 16, 20) == -1);
    set_block(21, 11, 20, PORTAL);
    EXPECT(parts_strike(21, 11, 20) == -1);
    set_block(21, 11, 20, AIR);
    /* Fixed, a block in the air stays; loose, it falls to the floor, with
     * the one loose on it, as one part. */
    set_block(20, 15, 20, STONE);
    parts_steps(30 * 5);
    EXPECT(block_at(20, 14, 20) == STONE && block_at(20, 15, 20) == STONE);
    parts_strike(20, 14, 20);
    parts_strike(20, 15, 20);
    int part[PART_MOST];
    EXPECT(part_of(loose_find(20, 14, 20), part) == 2);
    parts_steps(30 * 5);
    EXPECT(block_at(20, 11, 20) == STONE && block_at(20, 12, 20) == STONE && block_at(20, 14, 20) == AIR);
    EXPECT(loose_find(20, 11, 20) >= 0 && loose_find(20, 12, 20) >= 0);
    /* It never falls into a player. */
    set_block(24, 15, 24, STONE);
    parts_strike(24, 15, 24);
    seats[0].body.x = 24.5f;
    seats[0].body.y = 11;
    seats[0].body.z = 24.5f;
    parts_steps(30 * 5);
    EXPECT(block_at(24, 13, 24) == STONE && block_at(24, 12, 24) == AIR); /* it rests on the player's head */
    /* Broken, a loose block is let go of. */
    set_block(24, 13, 24, AIR);
    parts_steps(2);
    EXPECT(loose_find(24, 13, 24) < 0);

    /* The piston: the steam lifts it once the pressure is over its weight
     * (7.7 tonnes of iron on a square metre: some 0.75 atmospheres), and
     * the space under it grows. */
    int ends[2] = {0, 0};
    for (int run = 0; run < 2; run++) {
        piston_world();
        int top = 15;
        for (int i = 0; i < 30 * 300 && top < 17; i++) {
            parts_steps(1);
            for (int y = 15; y <= 20; y++)
                if (loose_find(31, y, 31) >= 0) top = y;
        }
        ends[run] = top;
        EXPECT(top >= 16 && block_at(31, top, 31) == METAL && block_at(31, 15, 31) == AIR);
        const Vessel* b = boiler_found();
        EXPECT(b && b->volume > 2.5f);
        EXPECT(block_at(30, 16, 31) == METAL && block_at(31, 12, 31) == METAL); /* the pipe holds: only the piston moved */
    }
    EXPECT(ends[0] == ends[1]);

    /* The save keeps what is loose (and a save without it has all fixed). */
    piston_world();
    const char* path = tmp_path("parts.hpbw");
    unlink(path);
    Player p = seats[0].body, q = {0};
    EXPECT(save_as(path, &p));
    laws_reset();
    EXPECT(loose_find(31, 15, 31) < 0);
    EXPECT(load_into(path, &q) && loose_find(31, 15, 31) >= 0 && loose_in[0].count == 1);
    unlink(path);
    flat_world(0);
}

/* A furnace burns what it is fed (laws.c): coal hotter than wood, never
 * past the flame's heat, cold again when it has burned it all; an unfed
 * one is cold; what does not burn, or is not a furnace, takes nothing;
 * the heat is kept by the laws' sums; the save keeps what is left to burn. */
static void test_furnace(void) {
    current = "furnace";
    materials_init();
    float peak[2] = {0, 0};
    for (int run = 0; run < 2; run++) {
        heat_world(20.5f, 24.5f);
        laws_furnaces_burn = 1;
        set_block(20, 11, 20, KILN);
        heat_steps(30 * 10);
        EXPECT(laws_find(20, 11, 20) < 0); /* unfed, it is not lit */
        EXPECT(laws_feed(20, 11, 20, STONE, 1) == 0 && laws_feed(20, 10, 20, COAL, 1) == 0);
        EXPECT(laws_feed(20, 11, 20, run ? WOOD : COAL, 1) > 0);
        double start = heat_balance();
        for (int i = 0; i < 30 * 400; i++) {
            heat_steps(1);
            peak[run] = fmaxf(peak[run], laws_temp_at(20, 11, 20));
        }
        EXPECT(peak[run] <= fminf(FIRE_MOST, FIRE_PER_MJ * (run ? 14 : 30)) + 0.01f);
        EXPECT(fabs(heat_balance() - start) < 1e-3 * fabs(laws_flames_gave) + 1e3);
        int k = laws_find(20, 11, 20);
        EXPECT(k < 0 || heat_in[0].hot[k].fuel == 0);
        heat_steps(30 * 600);
        EXPECT(laws_temp_at(20, 11, 20) < peak[run] / 4); /* burned out, it cooled */
    }
    EXPECT(peak[0] > 900 && peak[1] > 300 && peak[0] > peak[1] + 200); /* coal is hotter than wood */
    /* The save keeps what is left to burn and how hot it burns. */
    heat_world(20.5f, 24.5f);
    laws_furnaces_burn = 1;
    set_block(20, 11, 20, KILN);
    EXPECT(laws_feed(20, 11, 20, COAL, 2) > 0);
    heat_steps(30 * 5);
    int k = laws_find(20, 11, 20);
    float fuel = k >= 0 ? heat_in[0].hot[k].fuel : -1, t = k >= 0 ? heat_in[0].hot[k].t : -1;
    int grade = k >= 0 ? heat_in[0].hot[k].grade : -1;
    const char* path = tmp_path("furnace.hpbw");
    unlink(path);
    Player p = seats[0].body, q = {0};
    EXPECT(fuel > 0 && grade == 30 && save_as(path, &p));
    laws_reset();
    EXPECT(load_into(path, &q));
    k = laws_find(20, 11, 20);
    EXPECT(k >= 0 && heat_in[0].hot[k].fuel == fuel && heat_in[0].hot[k].grade == grade && heat_in[0].hot[k].t == t);
    unlink(path);
    /* A campfire is always lit, fed or not and whatever the world's
     * furnaces do; coal makes it hotter while it lasts and wood does not, a
     * few loads at most; spent, it is back to its own heat; the save keeps
     * what is left on it. */
    heat_world(20.5f, 24.5f);
    set_block(20, 11, 20, CAMPFIRE);
    set_block(20, 12, 20, STONE);
    heat_steps(30 * 60);
    float plain_top = laws_temp_at(20, 12, 20);
    EXPECT(laws_temp_at(20, 11, 20) == laws_source(CAMPFIRE) && plain_top > 100);
    EXPECT(laws_feed(20, 11, 20, WOOD, 1) == 0 && laws_feed(20, 11, 20, STICK, 1) == 0);
    for (int i = 0; i < 4; i++) EXPECT(laws_feed(20, 11, 20, COAL, 1) > 0);
    EXPECT(laws_feed(20, 11, 20, COAL, 1) == 0); /* full */
    k = laws_find(20, 11, 20);
    EXPECT(k >= 0 && heat_in[0].hot[k].kind == HOT_SOURCE && heat_in[0].hot[k].t > 1000 && heat_in[0].hot[k].t < 1200);
    heat_steps(30 * 60);
    EXPECT(laws_temp_at(20, 12, 20) > plain_top + 150); /* what is over it gets hotter */
    k = laws_find(20, 11, 20);
    fuel = k >= 0 ? heat_in[0].hot[k].fuel : -1;
    t = k >= 0 ? heat_in[0].hot[k].t : -1;
    EXPECT(fuel > 0 && save_as(path, &p));
    laws_reset();
    EXPECT(load_into(path, &q));
    k = laws_find(20, 11, 20);
    EXPECT(k >= 0 && heat_in[0].hot[k].kind == HOT_SOURCE && heat_in[0].hot[k].fuel == fuel && heat_in[0].hot[k].grade == 30 &&
           heat_in[0].hot[k].t == t);
    unlink(path);
    heat_steps(30 * 1300); /* four lumps, some twenty minutes */
    k = laws_find(20, 11, 20);
    EXPECT(k >= 0 && heat_in[0].hot[k].fuel == 0 && heat_in[0].hot[k].t == laws_source(CAMPFIRE));
    EXPECT(laws_feed(20, 11, 20, COAL, 1) > 0); /* empty, it takes coal again */
    laws_furnaces_burn = 0;
    flat_world(0);
}

/* Joints and rubbing (parts.c): water and fat rub less, fat wears off with
 * the way; a red hot block struck is welded to the red hot ones beside it,
 * not a cold one; a welded boiler holds as its iron does; a loose block
 * welded to a fixed one does not fall; the block over a fed furnace gets hot
 * enough to weld; the save keeps the fat and the welds; the world's choices
 * about furnaces and parts. */
static void test_joints(void) {
    current = "joints";
    materials_init();
    /* Rubbing: water beside, less; fat on it, less still. */
    heat_world(20.5f, 24.5f);
    set_block(20, 11, 20, METAL);
    parts_strike(20, 11, 20);
    int k = loose_find(20, 11, 20);
    EXPECT(k >= 0 && part_rubs(&loose_in[0].at[k]) == 1);
    set_block(21, 11, 20, WATER);
    EXPECT(part_rubs(&loose_in[0].at[k]) == WET_RUBS);
    EXPECT(parts_grease(20, 11, 20) && part_rubs(&loose_in[0].at[k]) == GREASE_RUBS && !parts_grease(25, 11, 25));
    /* A piston in its pipe: dry it holds more than its weight (it does not
     * drop), greased less (it slides down), wet in between; the fat wears
     * with the way. */
    piston_world();
    int pk = loose_find(31, 15, 31), piston[1] = {pk};
    float weight = part_block_mass(31, 15, 31) * GRAVITY, dry = part_holds(piston, 1, 3, -1);
    parts_grease(31, 15, 31);
    float greased = part_holds(piston, 1, 3, -1);
    EXPECT(dry > weight && greased < weight && greased < dry * 0.3f);
    parts_steps(30 * 3);
    EXPECT(loose_find(31, 14, 31) >= 0 && loose_in[0].at[loose_find(31, 14, 31)].grease == GREASE_WAY - 1);

    /* Welding: cold, the hammer looses; red hot, it welds to the red hot. */
    heat_world(20.5f, 24.5f);
    set_block(20, 12, 20, METAL);
    set_block(21, 12, 20, METAL);
    set_block(19, 12, 20, METAL); /* cold: not welded */
    EXPECT(weld_heat(20, 12, 20) > 1000 && weld_heat(20, 12, 20) < 1200 && weld_heat(25, 12, 25) == 0);
    laws_add(20, 12, 20, matter_at(20, 12, 20), 1200, HOT_SOURCE);
    laws_add(21, 12, 20, matter_at(21, 12, 20), 1200, HOT_SOURCE);
    EXPECT(parts_strike(20, 12, 20) == 2);
    EXPECT(weld_has(20, 12, 20, 0) && weld_has(21, 12, 20, 1) && !weld_has(20, 12, 20, 1));
    EXPECT(parts_strike(19, 12, 20) == 1); /* cold: loose */
    /* Welded to a fixed block, a loose one does not fall; its twin does. */
    set_block(23, 15, 20, METAL);
    set_block(22, 15, 20, METAL);
    set_block(22, 15, 24, METAL);
    EXPECT(parts_strike(22, 15, 20) == 1 && parts_strike(22, 15, 24) == 1);
    laws_add(22, 15, 20, matter_at(22, 15, 20), 1200, HOT_SOURCE);
    laws_add(23, 15, 20, matter_at(23, 15, 20), 1200, HOT_SOURCE);
    EXPECT(parts_strike(22, 15, 20) == 2 && weld_has(22, 15, 20, 0));
    parts_steps(30 * 3);
    EXPECT(block_at(22, 15, 20) == METAL && block_at(22, 15, 24) == AIR && block_at(22, 11, 24) == METAL);
    /* The weld goes with the block it held. */
    set_block(20, 13, 20, METAL);
    laws_add(20, 13, 20, matter_at(20, 13, 20), 1200, HOT_SOURCE);
    EXPECT(parts_strike(20, 13, 20) == 2 && weld_has(20, 13, 20, 3)); /* to the one under it */
    set_block(20, 12, 20, AIR); /* the block it was welded to is gone, and the weld with it */
    EXPECT(!weld_has(20, 13, 20, 3));
    parts_steps(2);
    set_block(20, 12, 20, METAL);
    EXPECT(!weld_has(20, 13, 20, 3)); /* a block put back is not welded */
    laws_add(20, 12, 20, matter_at(20, 12, 20), 1200, HOT_SOURCE);
    EXPECT(parts_strike(20, 13, 20) == 2 && weld_has(20, 13, 20, 3)); /* welded anew, red hot again */

    /* A boiler with its lid welded to the pipe holds as its iron does,
     * not as laid blocks do. */
    boiler_world(METAL);
    Vessel v;
    memset(&v, 0, sizeof v);
    EXPECT(vessel_search(&v, 31, 14, 31));
    float laid = 0;
    for (int w = 0; w < v.walls; w++)
        if (v.wall[w].x == 31 && v.wall[w].y == 15 && v.wall[w].z == 31) laid = v.wall[w].holds;
    laws_add(31, 15, 31, matter_at(31, 15, 31), 1200, HOT_SOURCE);
    for (int f = 0; f < 6; f++) {
        int x = 31 + face_d[f][0], y = 15 + face_d[f][1], z = 31 + face_d[f][2];
        if (y == 15) laws_add(x, y, z, matter_at(x, y, z), 1200, HOT_SOURCE);
    }
    EXPECT(parts_strike(31, 15, 31) == 2);
    memset(&v, 0, sizeof v);
    EXPECT(vessel_search(&v, 31, 14, 31));
    float welded = 0;
    for (int w = 0; w < v.walls; w++)
        if (v.wall[w].x == 31 && v.wall[w].y == 15 && v.wall[w].z == 31) welded = v.wall[w].holds;
    EXPECT(laid > 0 && welded > laid * 10);

    /* A forge: the iron over a furnace fed with coal gets hot enough to weld. */
    heat_world(20.5f, 24.5f);
    laws_furnaces_burn = 1;
    set_block(20, 11, 20, KILN);
    set_block(20, 12, 20, METAL);
    EXPECT(laws_feed(20, 11, 20, COAL, 4) > 0);
    float hottest = 0;
    for (int i = 0; i < 30 * 360; i++) {
        heat_steps(1);
        hottest = fmaxf(hottest, laws_temp_at(20, 12, 20));
    }
    EXPECT(hottest >= weld_heat(20, 12, 20));

    /* The save keeps the fat and the welds. */
    heat_world(20.5f, 24.5f);
    laws_furnaces_burn = 0;
    set_block(20, 11, 20, METAL);
    set_block(21, 11, 20, METAL);
    laws_add(20, 11, 20, matter_at(20, 11, 20), 1200, HOT_SOURCE);
    laws_add(21, 11, 20, matter_at(21, 11, 20), 1200, HOT_SOURCE);
    EXPECT(parts_strike(20, 11, 20) == 2);
    set_block(24, 11, 24, METAL);
    parts_strike(24, 11, 24);
    parts_grease(24, 11, 24);
    const char* path = tmp_path("joints.hpbw");
    unlink(path);
    Player p = seats[0].body, q = {0};
    EXPECT(save_as(path, &p));
    laws_reset();
    EXPECT(load_into(path, &q));
    EXPECT(weld_has(20, 11, 20, 0) && weld_has(21, 11, 20, 1));
    k = loose_find(24, 11, 24);
    EXPECT(k >= 0 && loose_in[0].at[k].grease == GREASE_WAY);
    unlink(path);

    /* The world's choices. */
    laws_options_more("burn", "fixed");
    EXPECT(laws_furnaces_burn && parts_born_fixed);
    laws_options_more(NULL, "nonsense");
    EXPECT(!laws_furnaces_burn && !parts_born_fixed);
    flat_world(0);
}

int main(int argc, char** argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: %s <empty directory> <mods/example>\n", argv[0]);
        return 2;
    }
    snprintf(tmp_dir, sizeof tmp_dir, "%s", argv[1]);
    world_new_default = TERRAIN_FIRST; /* the tests' worlds as they were; test_new_world_terrain checks the game's */
    test_new_world_terrain();
    test_generation();
    test_columns_from_seed();
    test_caves();
    test_block_at();
    test_forms();
    test_form_shapes();
    test_saw();
    test_carving();
    test_chisel();
    test_set_block();
    test_movement();
    test_raycast();
    test_flood();
    test_inventory();
    test_craft();
    test_hand_recipes();
    test_shipped_recipes();
    test_shelter();
    test_light();
    test_notes_dry();
    test_pickups();
    test_survivors();
    test_survivor_stories();
    test_fires();
    test_materials();
    test_heat();
    test_heat_look();
    test_cold();
    test_pressure();
    test_parts();
    test_furnace();
    test_joints();
    test_save_round_trip();
    test_old_saves();
    test_save_unchanged();
    test_tall_columns();
    test_geography();
    test_drops();
    test_tips();
    test_auto_jump();
    test_bad_saves();
    test_save_pieces();
    test_save_cut();
    test_chunks_on_disk();
    test_walks_only_held();
    test_heart();
    test_beacon_towers();
    test_column_journal();
    test_carving_pieces();
    test_made_pieces();
    test_world_on_demand();
    test_places_kept();
    test_many_places();
    test_chest_play();
    test_altamar_blocks();
    test_game();
    test_players();
    test_net();
    test_net_rogue();
    test_invites();
    test_restart();
    test_pc_worlds();
    test_host_word();
    test_prediction();
    test_lan_notes();
    test_password();
    test_chat();
    test_chunks_near();
    test_input_delta();
    test_names_apart();
    test_state_near();
    test_held_back();
    test_texpacks_read();
    test_texpacks_together();
    test_schema_covers();
    test_schema_plan();
    test_memory_ceiling();
    test_groups();
    test_group_crossing();
    test_group_stays();
    test_other_side_group();
    test_lab_layout();
    test_lab();
    test_mist_sight();
    test_lab_porteiro();
    test_lab_saves();
    test_lab_structure();
    test_crystal_shards();
    test_lab_base();
    test_lab_home();
    test_station_use();
    test_lab_recipes();
    test_antessala();
    test_portals();
    test_portals_net();
    test_haven();
    test_pocket_key();
    test_key_visits();
    test_beacon_levels();
    test_plans();
    test_beacon_tower();
    test_lampposts();
    test_lamppost_residents();
    test_society();
    test_society_land_owner();
    test_society_bodies();
    test_society_expands();
    test_society_learning();
    test_society_needs();
    test_society_works();
    test_society_notebooks();
    test_society_crafts();
    test_society_fire();
    test_society_fire_ground();
    test_society_talk();
    test_society_night();
    test_society_options();
    test_society_village();
    test_look_follows();
    test_look_smooth();
    test_build_mode();
    test_drafting();
    test_notebook_profile();
    test_draft_fill();
    test_animals();
    test_furnace_feed();
    test_coletores();
    test_coletores_walk();
    test_land();
    test_friends_antessala();
    test_send_known();
    test_build_together();
    test_plans_together();
    test_plan_give();
    test_voices_together();
    test_mist_memo();
    test_zone_map();
    test_seats_gather();
    test_heard_once();
    test_palette_past_48();
    test_lab_group();
    test_mods(argv[2]);
    test_mods_together(argv[2]);
    printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
