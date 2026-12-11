/* Wardlight: the ruined villages and the notes left in them.
 * Part of the rules (sim.c): no drawing here. */

/* ---- Ruins and notes ----------------------------------------------------- */

/* Villages wrecked by the night creatures stand between the start and the
 * beacons, where the seed puts them. Each house belonged to someone: some
 * left a letter or a diary behind, some only broken furniture. Notes lie in the
 * open too. They are not blocks: they are drawn as small boxes where the
 * seed puts them (the lowest air in that column, so on the floor), and found
 * ones are kept in goal_flags. Their words are in the app (StoryNotes.kt):
 * the game only says which one was opened. Note NOTE_AWAY lies on the other
 * side, NOTE_LAB in the laboratory once it is completed (lab.c), as does
 * NOTE_WARDS (by one of its machines), and NOTE_LIGHT in the Light's
 * station, on either side (haven.c). */
#define NOTES 12
#define NOTE_AWAY 8
#define NOTE_LAB 9
#define NOTE_LIGHT 10
#define NOTE_WARDS 11 /* the Altamar's towers: what the laboratory as a base teaches (the Lamp-post) */
#define HOUSES_PER_VILLAGE 4
/* What the people of this world left is written on paper; what the
 * Altamar's team left is on their recorders, the only recorded voices in
 * the game (voice/note<N>_recorder.ogg, played when the player presses its
 * play). */
enum { NOTE_PAPER, NOTE_RECORDER };
static const int note_kind[NOTES] = {NOTE_PAPER, NOTE_PAPER, NOTE_PAPER, NOTE_RECORDER, NOTE_PAPER,
                                     NOTE_PAPER, NOTE_PAPER, NOTE_PAPER, NOTE_PAPER, NOTE_RECORDER, NOTE_RECORDER,
                                     NOTE_RECORDER};
static int is_recorder_note(int note) { return note >= 0 && note < NOTES && note_kind[note] == NOTE_RECORDER; }
/* Where each lies, in each dimension. */
static struct {
    float note_x[NOTES], note_y[NOTES], note_z[NOTES], note_yaw[NOTES];
    int note_here[NOTES]; /* it lies in this place */
} notes_in[MAX_DIMS];
#define note_x (notes_in[here_i].note_x)
#define note_y (notes_in[here_i].note_y)
#define note_z (notes_in[here_i].note_z)
#define note_yaw (notes_in[here_i].note_yaw)
#define note_here (notes_in[here_i].note_here)

/* As many as the heart of the world is wide (world.c). */
static int villages(void) { return HEART_W >= 24 * CHUNK ? 4 : HEART_W >= 16 * CHUNK ? 3 : 2; }

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static void village_center(int v, int* x, int* z) {
    float a = (v + 0.5f) * 6.2831853f / villages() + rand01(world_seed, 9, 41) * 6.2831853f, r = HEART_W * 0.2f;
    *x = clampi((int)(WX / 2 + cosf(a) * r), HEART_X0 + 10, HEART_X0 + HEART_W - 11);
    *z = clampi((int)(WZ / 2 + sinf(a) * r), HEART_Z0 + 10, HEART_Z0 + HEART_W - 11);
}

static void house_spot(int h, int* x, int* z) {
    static const int off[HOUSES_PER_VILLAGE][2] = {{-8, -7}, {7, -8}, {-7, 8}, {8, 7}};
    int cx, cz;
    village_center(h / HOUSES_PER_VILLAGE, &cx, &cz);
    int jx = (int)(rand01(world_seed + h, 11, 43) * 5) - 2, jz = (int)(rand01(world_seed + h, 13, 47) * 5) - 2;
    *x = clampi(cx + off[h % HOUSES_PER_VILLAGE][0] + jx, 6, WX - 7);
    *z = clampi(cz + off[h % HOUSES_PER_VILLAGE][1] + jz, 6, WZ - 7);
}

/* The lowest air in a column: the floor a note lies on. */
static int lowest_air(int x, int z) {
    for (int y = 0; y < WY; y++)
        if (block_at(x, y, z) == AIR) return y;
    return WY - 1;
}

/* The ground under trees: the highest block that is not air, leaves or wood. */
static int ground_top(int x, int z) {
    int y = scan_from(x, z, WY - 1);
    while (y > 0 && (block_at(x, y, z) == AIR || block_at(x, y, z) == LEAVES || block_at(x, y, z) == WOOD)) y--;
    return y;
}

static int is_natural(int b) {
    return b == AIR || b == GRASS || b == DIRT || b == STONE || b == SAND || b == COAL_STONE || b == LUME || b == WOOD || b == LEAVES || b == WATER;
}

/* One ruined house: a floor, broken walls, what is left of the roof and of
 * the furniture, and rubble outside. Skipped on water, and where anything
 * not natural stands (an old world's buildings are never touched). */
static void build_house(int h) {
    int cx, cz;
    house_spot(h, &cx, &cz);
    int half = rand01(world_seed, h, 45) < 0.5f ? 2 : 3, g = ground_top(cx, cz);
    if (g <= WATER_LEVEL + 1 || g > WY - 9) return;
    for (int dx = -half - 1; dx <= half + 1; dx++)
        for (int dz = -half - 1; dz <= half + 1; dz++)
            for (int dy = -1; dy <= 6; dy++)
                if (!is_natural(block_at(cx + dx, g + dy, cz + dz))) return;
    static const int walls[4] = {PLASTER, BRICKS, PLANKS, STONE_BRICKS};
    int mat = walls[hash3(world_seed, h, 49) % 4];
    for (int dx = -half; dx <= half; dx++)
        for (int dz = -half; dz <= half; dz++) {
            int x = cx + dx, z = cz + dz;
            for (int dy = -3; dy <= -1; dy++)
                if (block_at(x, g + dy, z) == AIR || block_at(x, g + dy, z) == WATER) world_put(x, g + dy, z, DIRT);
            world_put(x, g, z, PLANKS);
            for (int dy = 1; dy <= 6; dy++) world_put(x, g + dy, z, AIR);
            int edge = abs(dx) == half || abs(dz) == half, corner = abs(dx) == half && abs(dz) == half;
            if (edge)
                for (int dy = 1; dy <= 3; dy++) {
                    float r = rand01(x, g + dy, z + world_seed);
                    int b = r > 0.1f + 0.24f * (dy - 1) || (corner && dy < 3) ? mat : AIR;
                    if (dz == half && dx == 0 && dy <= 2) b = AIR; /* the doorway */
                    else if (dy == 2 && (dx == 0 || dz == 0) && !corner) b = r > 0.6f ? GLASS : AIR;
                    world_put(x, g + dy, z, b);
                }
            if (rand01(x, g + 4, z + world_seed) < 0.45f) world_put(x, g + 4, z, ROOF);
        }
    /* Furniture, broken: a table on its side, an emptied shelf, a bed. */
    world_put(cx - half + 1, g + 1, cz - half + 1, PLANKS);
    world_put(cx - half + 2, g + 1, cz - half + 1, WOOD);
    world_put(cx + half - 1, g + 1, cz - half + 1, PLANKS);
    if (rand01(cx, g, cz) < 0.5f) world_put(cx + half - 1, g + 2, cz - half + 1, PLANKS);
    world_put(cx - half + 1, g + 1, cz + half - 1, PLASTER);
    if (rand01(h, world_seed, 103) < 0.55f) world_put(cx + half - 1, g + 1, cz + half - 1, STOVE); /* the old stove */
    /* Rubble outside. */
    for (int k = 0; k < 5; k++) {
        float a = rand01(h, k, 51 + world_seed) * 6.2831853f, d = half + 1.5f + 2 * rand01(h, k, 53);
        int x = clampi((int)(cx + cosf(a) * d), 1, WX - 2), z = clampi((int)(cz + sinf(a) * d), 1, WZ - 2);
        int y = lowest_air(x, z);
        if (y < WY - 1 && is_natural(block_at(x, y - 1, z)) && block_at(x, y - 1, z) != WATER) world_put(x, y, z, mat);
    }
}

static void place_ruins(void) {
    for (int h = 0; h < villages() * HOUSES_PER_VILLAGE; h++) build_house(h);
    /* Clearings around the rifts and the portal (they came with the ruins). */
    for (int k = 0; k < BEACONS; k++) {
        int x, z;
        beacon_spot(k, &x, &z);
        clear_trees(x + 2, z, 4);
    }
    int px, pz;
    portal_spot(&px, &pz);
    clear_trees(px, pz, 5);
}

/* Where the notes of this world lie: one near the start, five in houses
 * (others stay empty), one dropped in the open, one at a beacon. */
static void find_notes(float spawn_x, float spawn_z) {
    static const int in_house[5] = {0, 2, 3, 5, 6};
    for (int n = 0; n < NOTES; n++) {
        int x, z;
        if (n == 0) {
            x = clampi((int)spawn_x + 4, 1, WX - 2);
            z = clampi((int)spawn_z + 3, 1, WZ - 2);
        } else if (n <= 5) {
            house_spot(in_house[n - 1], &x, &z);
            x += 1;
        } else if (n == 6) {
            int vx, vz, bx, bz;
            village_center(0, &vx, &vz);
            beacon_spot(0, &bx, &bz);
            x = vx + (bx - vx) * 3 / 5;
            z = vz + (bz - vz) * 3 / 5;
        } else if (n == 7) {
            beacon_spot(1, &x, &z);
            x += 1;
        } else {
            note_here[n] = 0; /* on the other side, in the laboratory, or in the Light (haven_note) */
            continue;
        }
        x = clampi(x, 1, WX - 2);
        z = clampi(z, 1, WZ - 2);
        int wet = block_at(x, lowest_air(x, z) - 1 > 0 ? lowest_air(x, z) - 1 : 0, z) == WATER;
        if (n == 0 || n >= 6 || wet) {
            /* In the open: the nearest spot with only sky above and room around
             * it, off the water; failing that, at least on dry ground (by a lake
             * the first rings can all be water, and a note must not float). */
            int found = 0;
            for (int strict = n == 0 || n >= 6; strict >= 0 && !found; strict--) /* in a house: dry is enough */
                for (int r = 0; r <= 24 && !found; r++)
                    for (int dx = -r; dx <= r && !found; dx++)
                        for (int dz = -r; dz <= r && !found; dz++) {
                            if (abs(dx) != r && abs(dz) != r) continue; /* the ring only: the inside was tried */
                            int cx = clampi(x + dx, 2, WX - 3), cz = clampi(z + dz, 2, WZ - 3), y = lowest_air(cx, cz), open = 1;
                            for (int k = y; k < WY && open && strict; k++) open = block_at(cx, k, cz) == AIR;
                            for (int k = 0; k < 9 && open && strict; k++) /* and room around it */
                                for (int h = 0; h < 3 && open && y + h < WY; h++)
                                    open = !is_solid(block_at(cx + k % 3 - 1, y + h, cz + k / 3 - 1));
                            if (open && y > 0 && block_at(cx, y - 1, cz) != WATER) { x = cx; z = cz; found = 1; }
                        }
        }
        note_x[n] = x + 0.5f;
        note_z[n] = z + 0.5f;
        note_y[n] = (float)lowest_air(x, z);
        note_yaw[n] = rand01(world_seed, n, 55) * 6.2831853f;
        note_here[n] = 1;
    }
}

/* Where a ray from o along d meets the box lo-hi within max_t (in *t), or 0. */
static int ray_box(const float* o, const float* d, const float* lo, const float* hi, float max_t, float* t) {
    float t0 = 0, t1 = max_t;
    for (int k = 0; k < 3; k++) {
        if (fabsf(d[k]) < 1e-6f) {
            if (o[k] < lo[k] || o[k] > hi[k]) return 0;
            continue;
        }
        float a = (lo[k] - o[k]) / d[k], b = (hi[k] - o[k]) / d[k];
        if (a > b) { float tmp = a; a = b; b = tmp; }
        if (a > t0) t0 = a;
        if (b < t1) t1 = b;
        if (t0 > t1) return 0;
    }
    *t = t0;
    return 1;
}

/* The note under the crosshair within max_t (a generous box: they are small), or -1. */
static int note_on_ray(const float* o, const float* d, float max_t, float* t) {
    int best = -1;
    *t = max_t;
    for (int n = 0; n < NOTES; n++) {
        if (!note_here[n]) continue;
        float lo[3] = {note_x[n] - 0.35f, note_y[n], note_z[n] - 0.35f};
        float hi[3] = {note_x[n] + 0.35f, note_y[n] + 0.3f, note_z[n] + 0.35f}, tn;
        if (ray_box(o, d, lo, hi, *t, &tn)) { *t = tn; best = n; }
    }
    return best;
}
