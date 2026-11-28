/* Wardlight: the saw, which cuts a block standing in the world into a
 * shape (world.c, Forms), and the half blocks it leaves.
 * Part of the rules (sim.c): no drawing here.
 *
 * With the saw in hand, the break action cuts the aimed block into the
 * shape the player chose (SharedIo.cut_shape; cut_asks asks for a cut too)
 * instead of breaking it. Whoever plays only asks: where the front of the
 * shape faces comes from where they stand (toward them), and aiming at the
 * lower half of the block cuts it upside down. Only building materials are
 * cut (wood, stone, bricks, glass, roof tiles, plaster), never a laboratory's structure nor
 * anything in one still dark, and a block
 * already cut is only cut further: the new shape has to fit inside the
 * old. What is cut off falls as half blocks, as many whole halves as it
 * makes (a ramp gives back one); breaking a cut block gives back the halves
 * it still holds. Nothing is ever got back that was not there. */

/* The half block a block of [b] gives, or AIR when it is not cut. */
static int half_of(int b) {
    switch (b) {
    case WOOD: return HALF_WOOD;
    case PLANKS: return HALF_PLANKS;
    case STONE: return HALF_STONE;
    case STONE_BRICKS: return HALF_STONE_BRICKS;
    case BRICKS: return HALF_BRICKS;
    case GLASS: return HALF_GLASS;
    case ROOF: return HALF_ROOF;
    case PLASTER: return HALF_PLASTER;
    default: return AIR;
    }
}

/* The block a half block is placed as, or AIR when [thing] is not one. */
static int half_block(int thing) {
    switch (thing) {
    case HALF_WOOD: return WOOD;
    case HALF_PLANKS: return PLANKS;
    case HALF_STONE: return STONE;
    case HALF_STONE_BRICKS: return STONE_BRICKS;
    case HALF_BRICKS: return BRICKS;
    case HALF_GLASS: return GLASS;
    case HALF_ROOF: return ROOF;
    case HALF_PLASTER: return PLASTER;
    default: return AIR;
    }
}

/* How much of its cell a block of [form] fills. */
static float form_volume(int form) {
    static const float volume[SHAPES_KNOWN] = {1, 0.5f, 0.5f, 0.75f, 2 / 3.0f, 1 / 3.0f, 0.875f, 0.625f};
    return form_known(form) ? volume[FORM_SHAPE(form)] : 1;
}

/* The whole halves a block of [form] holds (a stair, three quarters, one;
 * either corner of stairs, one). */
static int form_halves(int form) { return (int)(form_volume(form) * 2 + 1e-4f); }

/* Whether all of a block of [inner] lies inside one of [outer], looked at
 * over a grid of its floor. A carved block is never cut further by the saw,
 * nor made by it. */
static int form_inside(int inner, int outer) {
    if (form_carved(inner) || form_carved(outer)) return 0;
    for (int i = 0; i < 8; i++)
        for (int j = 0; j < 8; j++) {
            float lx = (i + 0.5f) / 8, lz = (j + 0.5f) / 8, ilo, ihi, olo, ohi;
            if (!form_span(inner, lx, lz, lx, lz, &ilo, &ihi)) continue;
            if (!form_span(outer, lx, lz, lx, lz, &olo, &ohi) || ilo < olo - 1e-4f || ihi > ohi + 1e-4f) return 0;
        }
    return 1;
}

/* The direction toward someone at px, pz from the block at x, z: the side
 * of it that faces them. */
static int dir_toward(int x, int z, float px, float pz) {
    float dx = px - (x + 0.5f), dz = pz - (z + 0.5f);
    if (fabsf(dx) > fabsf(dz)) return dx > 0 ? DIR_PX : DIR_NX;
    return dz > 0 ? DIR_PZ : DIR_NZ;
}

/* The form the saw would make of the block at hit for player p, aiming as
 * they aim, in [shape]: its front toward them, upside down when the view
 * enters the block in its lower half. */
static int cut_form_for(const Player* p, const int* hit, int shape) {
    float o[3] = {p->x, p->y + EYE_HEIGHT, p->z};
    float d[3] = {cosf(p->pitch) * sinf(p->yaw), sinf(p->pitch), -cosf(p->pitch) * cosf(p->yaw)};
    float lo[3] = {(float)hit[0], (float)hit[1], (float)hit[2]}, hi[3] = {hit[0] + 1.0f, hit[1] + 1.0f, hit[2] + 1.0f}, t = 0;
    int low = ray_box(o, d, lo, hi, 10.0f, &t) && o[1] + d[1] * t - hit[1] < 0.5f;
    return MAKE_FORM(shape, dir_toward(hit[0], hit[2], p->x, p->z), low);
}

/* Why a cut is refused (0: it is not). */
enum { CUT_DONE, CUT_NOT_MATERIAL, CUT_NOT_HERE, CUT_NOT_INSIDE };

/* Cuts the block at x, y, z into [form], as the saw does, in the place the
 * rules act in, for the player me: what is cut off goes to them as half
 * blocks (yield_thing). Returns CUT_DONE, or why nothing happened. */
static int cut_block(int x, int y, int z, int form) {
    int b = block_at(x, y, z), old = form_at(x, y, z);
    if (!half_of(b) || !form_known(form) || FORM_SHAPE(form) == SHAPE_CUBE) return CUT_NOT_MATERIAL;
    if (!lab_builds() || !block_may_change(x, y, z) || !land_lets(me, x, y, z, LAND_BUILD)) return CUT_NOT_HERE; /* a laboratory: dark, or its structure (lab.c) */
    if (!form_inside(form, old) || form == old) return CUT_NOT_INSIDE;
    int off = form_halves(old) - form_halves(form);
    set_form(x, y, z, form);
    if (!creative && off > 0) yield_thing(half_of(b), off, x, y, z);
    return CUT_DONE;
}

/* What breaking the block at x, y, z gives when it is cut or carved: the
 * halves it still holds, of its own material (*n of them; 0, nothing).
 * Not cut, or not a material the saw cuts: [drop] as it was, one. */
static int cut_drop(int x, int y, int z, int drop, int* n) {
    static uint8_t cubes[CARVING_BYTES_MOST];
    int b = block_at(x, y, z), form = form_at(x, y, z), res = 0;
    *n = 1;
    if (half_of(b) && carving_at(x, y, z, &res, cubes)) { /* carved: the whole halves its cubes fill */
        size_t filled = 0, size = carving_size(res);
        for (size_t k = 0; k < size; k++)
            for (int bit = 0; bit < 8; bit++) filled += cubes[k] >> bit & 1;
        *n = (int)(filled * 2 / (size * 8));
        return *n ? half_of(b) : AIR;
    }
    if (FORM_SHAPE(form) == SHAPE_CUBE || !half_of(b)) return drop;
    *n = form_halves(form);
    return *n ? half_of(b) : AIR;
}

/* The form a half block placed at [before], against the block at [hit],
 * takes: on top of a block, the lower half; under one, the upper; against
 * a side, the half the view enters it at. */
static int half_form_for(const Player* p, const int* hit, const int* before) {
    if (before[1] > hit[1]) return MAKE_FORM(SHAPE_HALF, 0, 0);
    if (before[1] < hit[1]) return MAKE_FORM(SHAPE_HALF, 0, 1);
    float o[3] = {p->x, p->y + EYE_HEIGHT, p->z};
    float d[3] = {cosf(p->pitch) * sinf(p->yaw), sinf(p->pitch), -cosf(p->pitch) * cosf(p->yaw)};
    float lo[3] = {(float)hit[0], (float)hit[1], (float)hit[2]}, hi[3] = {hit[0] + 1.0f, hit[1] + 1.0f, hit[2] + 1.0f}, t = 0;
    int high = ray_box(o, d, lo, hi, 10.0f, &t) && o[1] + d[1] * t - hit[1] >= 0.5f;
    return MAKE_FORM(SHAPE_HALF, 0, high);
}

/* Whether the player me has the saw in hand. */
static int saw_in_hand(const SharedIo* io) {
    int selected = io->selected;
    return selected >= 0 && selected < PALETTE_SIZE && palette[selected] == SAW && (creative || me->inventory[SAW] > 0);
}

/* The player me asks for a cut (the break action with the saw in hand, or
 * cut_asks): the aimed block is cut, or a dull knock says it was not. */
static void step_saw(SharedIo* io) {
    int hit[3], before[3];
    if (!raycast(&me->body, hit, before)) return;
    int shape = io->cut_shape >= SHAPE_HALF && io->cut_shape < SHAPES_KNOWN ? io->cut_shape : SHAPE_HALF;
    int b = block_at(hit[0], hit[1], hit[2]);
    int why = cut_block(hit[0], hit[1], hit[2], cut_form_for(&me->body, hit, shape));
    if (why == CUT_DONE) {
        spawn_particles(hit[0], hit[1], hit[2], b, (uint32_t)(hit[0] * 31 + hit[2]));
        play_at(SND_SAW, &me->body, hit[0] + 0.5f, hit[1] + 0.5f, hit[2] + 0.5f, 1.0f);
        scripts_block("on_cut", hit[0], hit[1], hit[2], b);
        io->cuts++;
        printf("blocks: the saw cut the block at %d %d %d into form %02x\n", hit[0], hit[1], hit[2], form_at(hit[0], hit[1], hit[2]));
    } else {
        play_at(SND_NO_TOOL, &me->body, hit[0] + 0.5f, hit[1] + 0.5f, hit[2] + 0.5f, 1.0f);
    }
}
