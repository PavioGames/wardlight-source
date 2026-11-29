/* Wardlight: lamp light, worked out per block around a chunk.
 * Part of the rules (sim.c): no drawing here. */

/* The six faces of a block: +x, -x, +y (top), -y, +z, -z. */
static const int face_normal[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};

/* ---- Lamp light ------------------------------------------------------- */

/* A lamp lights its own cell at LIGHT_MAX, and each step through a block
 * that is not opaque loses one level, so light reaches LIGHT_MAX - 1 blocks:
 * less than a chunk, so only the chunks next to a lamp's chunk can see it. */
#define LIGHT_MAX 12
#define LIGHT_REACH (LIGHT_MAX - 1)
/* The pedra-lume's light: as wide as a Lamp-post's or a lamp's (it was 7, then 9), reaching LUME_LIGHT - 1
 * blocks in the dark of a cave. */
#define LUME_LIGHT LIGHT_MAX
#define LIGHT_SIDE (CHUNK + 2 * LIGHT_REACH)

/* Lamps in each chunk, so chunks with no lamp near them skip the lighting. */
/* (chunk_lamps: each dimension's own, world.c.) */

/* The Light's rift (haven.c) shines as lamps do, with no block of its own:
 * its column, three cells over the floor, in the place the rules act in. */
static int haven_in_place(int* x, int* g, int* z);
#define HAVEN_RIFT_CELLS 3

/* Counts them again in chunk ci, cj of the place the rules act in. A
 * column that is put away is counted as it waits, and one nobody has been
 * near has none: neither comes into memory for this. */
static void count_lamps_in(int ci, int cj) {
    const Dim* d = this_dim;
    int n = 0;
    if (slot_seen(d, ci, cj)->column) n = column_lights(slot_seen(d, ci, cj)->column);
    else if (slot_seen(d, ci, cj)->journal) n = column_lights(column_peek(d, ci, cj)); /* its journal laid over what waits */
    else if (slot_seen(d, ci, cj)->packed) n = column_bytes_lights(slot_seen(d, ci, cj)->packed, slot_seen(d, ci, cj)->packed_size);
    else if (slot_seen(d, ci, cj)->disk.size) n = slot_seen(d, ci, cj)->lights; /* on the disk: as it was counted going there */
    int rx, rg, rz;
    if (haven_in_place(&rx, &rg, &rz) && rx / CHUNK == ci && rz / CHUNK == cj) n += HAVEN_RIFT_CELLS;
    slot_for(this_dim, ci, cj)->lamps = (uint16_t)(n > 65535 ? 65535 : n);
}

/* The same for the whole place: only the chunks it holds anything of (one
 * without a slot has no lamps), and the Light's rift wherever it is. */
static void count_lamps(void) {
    Dim* d = this_dim;
    dim_lamps_clear(d);
    FOR_SLOTS(d, ci, cj, s) {
        (void)s;
        if (ci < d->chunks && cj < d->chunks) count_lamps_in(ci, cj);
    }
    int rx, rg, rz;
    if (haven_in_place(&rx, &rg, &rz)) count_lamps_in(rx / CHUNK, rz / CHUNK);
}

static int lamps_near(int ci, int cj) {
    for (int i = ci - 1; i <= ci + 1; i++)
        for (int j = cj - 1; j <= cj + 1; j++)
            if (i >= 0 && j >= 0 && i < CHUNKS && j < CHUNKS && slot_seen(this_dim, i, j)->lamps) return 1;
    return 0;
}

/* Lamp light around the chunk being meshed: the chunk plus LIGHT_REACH
 * blocks on each side, enough for every lamp that can reach it, as high as
 * the place (LIGHT_CELL: x outermost, then y, then z). */
static uint8_t light_grid[LIGHT_SIDE * WY_MOST * LIGHT_SIDE];
#define LIGHT_CELL(lx, y, lz) (((size_t)(lx) * WY + (size_t)(y)) * LIGHT_SIDE + (size_t)(lz))
static int light_x0, light_z0, light_on;

static void chunk_light(int ci, int cj) {
    light_on = lamps_near(ci, cj);
    if (!light_on) return;
    light_x0 = ci * CHUNK - LIGHT_REACH;
    light_z0 = cj * CHUNK - LIGHT_REACH;
    memset(light_grid, 0, (size_t)LIGHT_SIDE * WY * LIGHT_SIDE);
    /* Breadth first from every lamp at once: each cell is reached first at
     * its brightest, so it is queued only once. */
    static int32_t queue[LIGHT_SIDE * WY_MOST * LIGHT_SIDE];
    int head = 0, tail = 0;
    /* Lamps come only from the neighbouring chunks that have any. */
    for (int i = ci - 1; i <= ci + 1; i++)
        for (int j = cj - 1; j <= cj + 1; j++) {
            if (i < 0 || j < 0 || i >= CHUNKS || j >= CHUNKS || !slot_seen(this_dim, i, j)->lamps) continue;
            int x0 = i * CHUNK > light_x0 ? i * CHUNK : light_x0;
            int x1 = (i + 1) * CHUNK < light_x0 + LIGHT_SIDE ? (i + 1) * CHUNK : light_x0 + LIGHT_SIDE;
            int z0 = j * CHUNK > light_z0 ? j * CHUNK : light_z0;
            int z1 = (j + 1) * CHUNK < light_z0 + LIGHT_SIDE ? (j + 1) * CHUNK : light_z0 + LIGHT_SIDE;
            for (int x = x0; x < x1; x++)
                for (int y = 0; y < WY; y++)
                    for (int z = z0; z < z1; z++)
                        if (gives_light(block_at(x, y, z))) {
                            int lx = x - light_x0, lz = z - light_z0;
                            light_grid[LIGHT_CELL(lx, y, lz)] = block_at(x, y, z) == LUME ? LUME_LIGHT : LIGHT_MAX; /* the pedra-lume's (as a lamp's, for now) */
                            queue[tail++] = (lx * WY + y) * LIGHT_SIDE + lz;
                        }
        }
    int rx, rg, rz; /* the rift's light, as a lamp's */
    if (haven_in_place(&rx, &rg, &rz))
        for (int dy = 1; dy <= HAVEN_RIFT_CELLS; dy++) {
            int lx = rx - light_x0, lz = rz - light_z0, y = rg + dy;
            if (lx < 0 || lz < 0 || lx >= LIGHT_SIDE || lz >= LIGHT_SIDE || y < 0 || y >= WY || light_grid[LIGHT_CELL(lx, y, lz)] == LIGHT_MAX) continue;
            light_grid[LIGHT_CELL(lx, y, lz)] = LIGHT_MAX;
            queue[tail++] = (lx * WY + y) * LIGHT_SIDE + lz;
        }
    while (head < tail) {
        int c = queue[head++];
        int lz = c % LIGHT_SIDE, y = c / LIGHT_SIDE % WY, lx = c / LIGHT_SIDE / WY;
        int next = light_grid[LIGHT_CELL(lx, y, lz)] - 1;
        if (next <= 0) continue;
        for (int f = 0; f < 6; f++) {
            int nx = lx + face_normal[f][0], ny = y + face_normal[f][1], nz = lz + face_normal[f][2];
            if (nx < 0 || nz < 0 || ny < 0 || nx >= LIGHT_SIDE || nz >= LIGHT_SIDE || ny >= WY) continue;
            if (light_grid[LIGHT_CELL(nx, ny, nz)] >= next || cell_opaque(light_x0 + nx, ny, light_z0 + nz)) continue;
            light_grid[LIGHT_CELL(nx, ny, nz)] = (uint8_t)next;
            queue[tail++] = (nx * WY + ny) * LIGHT_SIDE + nz;
        }
    }
}

static int light_at(int x, int y, int z) {
    int lx = x - light_x0, lz = z - light_z0;
    if (!light_on || y < 0 || y >= WY || lx < 0 || lz < 0 || lx >= LIGHT_SIDE || lz >= LIGHT_SIDE) return 0;
    return light_grid[LIGHT_CELL(lx, y, lz)];
}
