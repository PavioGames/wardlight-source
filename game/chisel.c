/* Wardlight: the chisel, which takes little cubes out of a block standing
 * in the world (world.c, Carved blocks): eight by eight by eight of them,
 * or sixteen (chisel_res).
 * Part of the rules (sim.c): no drawing here.
 *
 * With the chisel in hand, the break action takes out the little cube the
 * view meets first in the aimed block, one cube each time (the phone's
 * touch aims with the middle of the screen as the PC's mouse does, so a
 * cube is as easy to pick as a block; holding does not repeat). What comes
 * out is dust: nothing is given back. Only building materials are carved,
 * as the saw cuts them (saw.c, half_of), never a laboratory's structure nor
 * anything in one still dark, and a block cut into a shape is carved from
 * the cubes its shape holds. The last cube out leaves air. Whoever plays
 * only asks: the host carves and the blocks reach everyone (net.c). */

/* How fine the chisel cuts: CARVE_RES (8) little cubes a side, or 16 (a
 * carving keeps either). What draws a cell reads it at CARVE_RES
 * (cell_cubes), so the game cuts at 8 until the drawing reads 16. */
static int chisel_res = CARVE_RES;

/* Bit i, j, k of cubes of [res] a side (as cell_bits gives them). */
static int bit_at(const uint8_t* bits, int res, int i, int j, int k) {
    size_t b = ((size_t)i * res + j) * res + k;
    return bits[b >> 3] >> (b & 7) & 1;
}

/* Whether the player me has the chisel in hand. */
static int chisel_in_hand(const SharedIo* io) {
    int selected = io->selected;
    return selected >= 0 && selected < PALETTE_SIZE && palette[selected] == CHISEL && (creative || me->inventory[CHISEL] > 0);
}

/* The little cube of the block at hit that the view of player p meets
 * first, into cube (i along x, j along y, k along z, 0 to chisel_res - 1).
 * Returns 0 when the view passes through the block without meeting one. */
static int chisel_aim(const Player* p, const int* hit, int* cube) {
    static uint8_t cubes[CARVING_BYTES_MOST];
    const int res = chisel_res;
    if (!cell_bits(hit[0], hit[1], hit[2], res, cubes)) return 0;
    float o[3] = {p->x, p->y + EYE_HEIGHT, p->z};
    float d[3] = {cosf(p->pitch) * sinf(p->yaw), sinf(p->pitch), -cosf(p->pitch) * cosf(p->yaw)};
    float lo[3] = {(float)hit[0], (float)hit[1], (float)hit[2]}, hi[3] = {hit[0] + 1.0f, hit[1] + 1.0f, hit[2] + 1.0f}, t = 0;
    if (!ray_box(o, d, lo, hi, 10.0f, &t)) return 0;
    /* Walk the grid of little cubes from where the view comes in (Amanatides and Woo). */
    float at[3], next[3], step_t[3];
    int c[3], step[3];
    for (int a = 0; a < 3; a++) {
        at[a] = (o[a] + d[a] * t - lo[a]) * res;
        c[a] = (int)floorf(at[a]);
        if (c[a] < 0) c[a] = 0;
        if (c[a] > res - 1) c[a] = res - 1;
        step[a] = d[a] > 0 ? 1 : -1;
        step_t[a] = fabsf(d[a]) > 1e-6f ? fabsf(1.0f / d[a]) : 1e30f;
        float edge = d[a] > 0 ? (float)(c[a] + 1) : (float)c[a];
        next[a] = fabsf(d[a]) > 1e-6f ? (edge - at[a]) / d[a] : 1e30f;
    }
    for (int n = 0; n < 3 * res + 3; n++) {
        if (c[0] < 0 || c[1] < 0 || c[2] < 0 || c[0] >= res || c[1] >= res || c[2] >= res) return 0;
        if (bit_at(cubes, res, c[0], c[1], c[2])) {
            cube[0] = c[0];
            cube[1] = c[1];
            cube[2] = c[2];
            return 1;
        }
        int a = next[0] < next[1] ? (next[0] < next[2] ? 0 : 2) : (next[1] < next[2] ? 1 : 2);
        c[a] += step[a];
        next[a] += step_t[a];
    }
    return 0;
}

/* Why a cube is not taken (0: it is), as the saw says it (CUT_*), and one
 * more: the column has no room for another carving (world.c). */
enum { CHISEL_NO_ROOM = CUT_NOT_INSIDE + 1 };

/* Takes the little cube i, j, k (cube) out of the block at x, y, z, in the
 * place the rules act in, as a player's change. Returns CUT_DONE, or why
 * nothing happened. */
static int chisel_take(int x, int y, int z, const int* cube) {
    int b = block_at(x, y, z);
    if (!half_of(b)) return CUT_NOT_MATERIAL;
    if (!lab_builds() || !block_may_change(x, y, z) || !land_lets(me, x, y, z, LAND_BUILD)) return CUT_NOT_HERE; /* a laboratory: dark, or its structure (lab.c) */
    static uint8_t cubes[CARVING_BYTES_MOST];
    const int res = chisel_res;
    size_t size = carving_size(res), bit = ((size_t)cube[0] * res + cube[1]) * res + cube[2];
    if (!cell_bits(x, y, z, res, cubes) || !bit_at(cubes, res, cube[0], cube[1], cube[2])) return CUT_NOT_INSIDE;
    cubes[bit >> 3] &= (uint8_t)~(1u << (bit & 7));
    int left = 0;
    for (size_t k = 0; k < size; k++) left |= cubes[k];
    if (!left) {
        set_block(x, y, z, AIR); /* the last of it: dust too */
        return CUT_DONE;
    }
    return carve_block(x, y, z, res, cubes) ? CUT_DONE : CHISEL_NO_ROOM;
}

/* The player me asks to chisel (the break action with the chisel in hand):
 * the cube aimed at goes, or a dull knock says it did not. */
static void step_chisel(SharedIo* io) {
    int hit[3], before[3], cube[3];
    if (!raycast(&me->body, hit, before)) return;
    int b = block_at(hit[0], hit[1], hit[2]);
    int why = chisel_aim(&me->body, hit, cube) ? chisel_take(hit[0], hit[1], hit[2], cube) : CUT_NOT_INSIDE;
    if (why == CUT_DONE) {
        play_at(SND_SAW, &me->body, hit[0] + 0.5f, hit[1] + 0.5f, hit[2] + 0.5f, 1.8f);
        scripts_block("on_cut", hit[0], hit[1], hit[2], b);
        io->cuts++;
        printf("blocks: the chisel took a cube out of the block at %d %d %d\n", hit[0], hit[1], hit[2]);
    } else {
        play_at(SND_NO_TOOL, &me->body, hit[0] + 0.5f, hit[1] + 0.5f, hit[2] + 0.5f, 1.0f);
    }
}
