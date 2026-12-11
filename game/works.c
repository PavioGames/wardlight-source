/* Wardlight: the society's works by plan. The Sociedade session's part; the
 * plans are the C's (plans.c), in the same format.
 *
 * A sanctuary's houses are its account's (society.c: wood goes into the
 * house going up, a house is done at SOC_HOUSE_WOOD). Here they become
 * blocks: each of the first SOC_WORKS_EACH houses gets a site of 5 by 5
 * (its resident's lot in a village) and a small plan of the game's, drawn
 * from the seed (wood or stone, its windows, its roof, the door towards
 * the sanctuary's middle). A house done in the account is done in the
 * world; the one going up has as many of its blocks as the wood put into
 * it pays for.
 *
 * Blocks go in through soc_work_put: far from every player through the
 * world's journal of each column that waits out of memory (world_put_far),
 * a few a step, so the column is not opened; near one, what went up while
 * nobody was there appears at once when someone comes, and while someone
 * watches a builder of the sanctuary walks to it and puts the blocks one
 * by one. The world may say to wait for a player instead.
 *
 * What the stock makes (planks and logs of its wood, stone bricks of its
 * stone) the account pays for; the glass of a window comes of the
 * sanctuary's glassmakers (society.c, Crafts), and without it the cell
 * waits and a builder asks a player for it (NEED_WORK): given, it goes in. Kept in the save: each work's site, plan and how far it went,
 * at the end of the society's section. Part of the rules (sim.c): no
 * drawing here. */

#define WORK_SX 5
#define WORK_SY 6
#define WORK_SZ 5
#define WORK_CELLS (WORK_SX * WORK_SY * WORK_SZ)
#define SOC_WORKS_EACH 8      /* houses of a sanctuary that are blocks; the rest are only its account's */
#define SOC_WORKS_MOST 256    /* in the world */
#define SOC_WORK_NEAR 48.0f   /* a player this near a work: its blocks go into the world */
#define SOC_WORK_EVERY 1.2f   /* seconds between two blocks a builder puts */
#define SOC_WORK_BATCH 48     /* blocks a step puts of what went up while nobody saw */
#define SOC_WORK_FROM 7.0f    /* how far from the sanctuary's middle a house may stand, at least */
#define SOC_WORK_BUILDER 4.5f /* a builder this near the house's door puts its blocks */
#define SOC_WORK_TEND 2.0f    /* seconds between two looks for a new site */
#define SOC_WORK_FAR_STEP 16  /* blocks a step puts far from every player, when the world says so */

/* Whether works far from every player go on putting their blocks: the
 * world's choice (society.c, SOC_WORKS_FAR_*). The game's own is to wait
 * until the world has the column's journal; then
 * soc_work_put goes through it and this says yes for the game's too. */
static int soc_works_go_far(void) { return soc_works_far != SOC_WORKS_FAR_WAIT; }

/* SocWork.kind: how the house is drawn from the seed. */
#define WORK_STONE 1u      /* stone brick walls and floor (the stock had the stone) */
#define WORK_WINDOW_L 2u   /* a window on the left wall */
#define WORK_WINDOW_R 4u   /* on the right */
#define WORK_WINDOW_B 8u   /* on the back */
#define WORK_RAMPS 16u     /* a roof of ramps, not of half blocks */
#define WORK_KINDS 32

/* One house of a sanctuary as blocks: where its plan's lowest corner stands,
 * which plan (kind, and turned [turn] quarters), how many of its cells
 * were gone through (in the plan's order: layer by layer from the floor),
 * and which of those wait for what the stock does not make. */
typedef struct {
    uint16_t place; /* 1 + its SocPlace; 0: a free record */
    uint8_t house;  /* which of its houses (0 to SOC_WORKS_EACH - 1) */
    uint8_t turn;   /* quarters the plan is turned: the door's side */
    int32_t x, y, z;
    uint16_t placed;
    uint8_t kind, spare;
    uint8_t waits[(WORK_CELLS + 7) / 8];
    uint8_t spare2[1];
} SocWork;
_Static_assert(sizeof(SocWork) == 40, "a work is 40 bytes (the save keeps it as it is)");

static SocWork soc_works[SOC_WORKS_MOST];
static uint8_t soc_work_far[SOC_WORKS_MOST];     /* nobody was near it last step */
static uint16_t soc_work_catch[SOC_WORKS_MOST];  /* blocks to put at once: what went up while nobody saw */
static float soc_work_wait[SOC_WORKS_MOST];      /* seconds before a builder puts the next */
static uint8_t soc_fire_wait[SOC_PLACES];        /* tends before a village looks again for its fire's site */
static float soc_work_tend = 0;                  /* seconds before the next look for a site */

static void reset_works(void) {
    memset(soc_works, 0, sizeof soc_works);
    memset(soc_work_far, 1, sizeof soc_work_far);
    memset(soc_work_catch, 0, sizeof soc_work_catch);
    memset(soc_work_wait, 0, sizeof soc_work_wait);
    memset(soc_fire_wait, 0, sizeof soc_fire_wait);
    soc_work_tend = 0;
}

/* ---- The plans ------------------------------------------------------------- */

/* House [kind] as a plan, its door at the front (z = 0), then turned
 * [turn] quarters (plan_turned turns the forms with it). Each of the
 * WORK_KINDS * 4 is made once, when first asked for, and kept. Returns
 * NULL when memory ran out. */
static Plan soc_plans[WORK_KINDS * 4];
static uint8_t soc_plans_made[WORK_KINDS * 4];
static const Plan* soc_house_plan(int kind, int turn) {
    if (kind < 0 || kind >= WORK_KINDS || turn < 0 || turn > 3) return NULL;
    Plan* out = &soc_plans[kind * 4 + turn];
    if (soc_plans_made[kind * 4 + turn]) return out;
    if (turn) { /* the one turned a quarter less, turned once more */
        const Plan* less = soc_house_plan(kind, turn - 1);
        if (!less || !plan_turned(less, out, PLAN_TURN)) return NULL;
        soc_plans_made[kind * 4 + turn] = 1;
        return out;
    }
    if (!plan_begin(out, WORK_SX, WORK_SY, WORK_SZ, "casa")) return NULL;
    int wall = kind & WORK_STONE ? STONE_BRICKS : PLANKS;
    for (int y = 0; y < WORK_SY; y++)
        for (int z = 0; z < WORK_SZ; z++)
            for (int x = 0; x < WORK_SX; x++) {
                int b = AIR, form = 0, edge_x = x == 0 || x == WORK_SX - 1, edge_z = z == 0 || z == WORK_SZ - 1;
                if (y == 0) b = wall; /* the floor */
                else if (y <= 3 && edge_x && edge_z) b = WOOD; /* a log at each corner */
                else if (y <= 3 && (edge_x || edge_z)) {
                    b = wall;
                    if (z == 0 && x == WORK_SX / 2 && y <= 2) b = AIR; /* the door */
                    if (y == 2 && x == 0 && z == WORK_SZ / 2 && (kind & WORK_WINDOW_L)) b = GLASS;
                    if (y == 2 && x == WORK_SX - 1 && z == WORK_SZ / 2 && (kind & WORK_WINDOW_R)) b = GLASS;
                    if (y == 2 && z == WORK_SZ - 1 && x == WORK_SX / 2 && (kind & WORK_WINDOW_B)) b = GLASS;
                } else if (y == 4) b = PLANKS; /* the ceiling */
                else if (y == 5) { /* the roof */
                    b = PLANKS;
                    if (!edge_x && !edge_z) form = kind & WORK_RAMPS ? 0 : MAKE_FORM(SHAPE_HALF, DIR_PZ, 0);
                    else if (edge_x && edge_z) form = MAKE_FORM(SHAPE_HALF, DIR_PZ, 0);
                    else if (kind & WORK_RAMPS) /* low at the eaves: a ramp faces out */
                        form = MAKE_FORM(SHAPE_RAMP, z == 0 ? DIR_NZ : z == WORK_SZ - 1 ? DIR_PZ : x == 0 ? DIR_NX : DIR_PX, 0);
                    else b = AIR;
                }
                if (!plan_push(out, b, b == AIR ? 0 : form, PLAN_NO_CARVING, 1)) {
                    plan_clear(out);
                    return NULL;
                }
            }
    soc_plans_made[kind * 4] = 1;
    return out;
}

/* The cell [at] of plan p, in the order the work goes (layer by layer). */
static const PlanRun* soc_plan_cell(const Plan* p, int at, int* x, int* y, int* z) {
    *x = at % p->sx, *z = at / p->sx % p->sz, *y = at / (p->sx * p->sz);
    return plan_at(p, *x, *y, *z);
}

/* How many of p's cells are block b (0 for no plan). */
static int soc_plan_count(const Plan* p, int b) {
    int n = 0;
    for (int r = 0; p && r < p->run_count; r++) n += p->runs[r].block == b ? (int)p->runs[r].length : 0;
    return n;
}

/* How many of p's cells before [at] are blocks (not air). */
static int soc_plan_blocks(const Plan* p, int at) {
    int n = 0;
    for (int r = 0; r < p->run_count && (int)p->runs[r].start < at; r++) {
        if (p->runs[r].block == AIR) continue;
        uint32_t end = p->runs[r].start + p->runs[r].length;
        n += (int)((end < (uint32_t)at ? end : (uint32_t)at) - p->runs[r].start);
    }
    return n;
}

/* ---- Where a house stands ---------------------------------------------------- */

static int soc_work_near(const SocWork* w);
static int soc_work_kind(int s, int house); /* Each resident's notebook, below */
static int soc_fire_tend(int s);            /* The village's fire, below */

/* The ground a work may stand on: what the land is made of, never what
 * someone built. */
static int soc_work_ground(int b) { return b == GRASS || b == DIRT || b == SAND || b == STONE || b == COAL_STONE; }

/* Column ci, cj of the world as it is, without bringing it into memory:
 * the one in memory, or else read as it waits (its journal over it) into
 * one of this part's, kept for the next calls (the last SOC_WORK_SEEN
 * columns read). A search for a site reads the few columns it stands on
 * once each; it starts with soc_work_columns_anew, since a column may have
 * changed. NULL for a column nobody has been near: made from the seed it
 * would cost too much to read (no site is looked for there). */
#define SOC_WORK_SEEN 4
static Column soc_work_seen[SOC_WORK_SEEN];
static int soc_work_seen_at[SOC_WORK_SEEN][2], soc_work_seen_next;
static void soc_work_columns_anew(void) {
    for (int k = 0; k < SOC_WORK_SEEN; k++) soc_work_seen_at[k][0] = -1;
}
static int soc_work_opens; /* the search is near a player: columns may be brought into memory, as they are for them */
static const Column* soc_work_column(int ci, int cj) {
    const Slot* sl = slot_seen(this_dim, ci, cj);
    if (sl->column) return sl->column;
    if (soc_work_opens) return world_column(ci, cj);
    if (sl->fresh) return NULL;
    for (int k = 0; k < SOC_WORK_SEEN; k++)
        if (soc_work_seen_at[k][0] == ci && soc_work_seen_at[k][1] == cj) return &soc_work_seen[k];
    const Column* c = column_peek(this_dim, ci, cj);
    int k = soc_work_seen_next++ % SOC_WORK_SEEN;
    if (!column_copy(&soc_work_seen[k], c)) {
        soc_work_seen_at[k][0] = -1;
        return c;
    }
    soc_work_seen_at[k][0] = ci, soc_work_seen_at[k][1] = cj;
    return &soc_work_seen[k];
}

/* What may not change at x, y, z (block_may_change) is asked only of a
 * column in memory: asking reads blocks, and would bring one that waits
 * into memory. world_put_far asks it all the same before it puts. */
static int soc_work_may(int x, int y, int z) {
    return !slot_seen(this_dim, x / CHUNK, z / CHUNK)->column || block_may_change(x, y, z);
}

/* The ground of column x, z under any leaves (a tree's crown over it), or
 * -1; a trunk there is no ground, and nor is anything in the [tall] blocks
 * above it but air and leaves. */
static int soc_work_top(int x, int z, int tall) {
    if (x < 0 || z < 0 || x >= WX || z >= WZ) return -1;
    const Column* c = soc_work_column(x / CHUNK, z / CHUNK);
    if (!c) return -1;
    int top = column_top(c, x % CHUNK, z % CHUNK);
    for (int b; top > 0 && ((b = column_get(c, x % CHUNK, top, z % CHUNK)) == LEAVES || b == AIR);) top--; /* the crown, and the air under it */
    for (int y = top + 1; y <= top + tall && y < WY; y++) {
        int b = column_get(c, x % CHUNK, y, z % CHUNK);
        if (b != AIR && b != LEAVES) return -1;
    }
    return top;
}

/* Whether a house of place s may stand with its lowest corner at x0, z0
 * (lot: the resident's lot there, then its land is theirs): ground within
 * a block of level, nothing on it, the land free or the village's, away
 * from the other works. Gives the floor's height in *y. */
static int soc_work_site_fits(int s, int x0, int z0, int lot, int* y) {
    if (x0 < 1 || z0 < 1 || x0 + WORK_SX >= WX || z0 + WORK_SZ >= WZ) return 0;
    int v = soc_places[s].village - 1, village = v >= 0 && v < LAND_INSTS ? soc_village_claim_of(v) : -1;
    int lo = 1 << 30, hi = -1;
    for (int dx = 0; dx < WORK_SX; dx++)
        for (int dz = 0; dz < WORK_SZ; dz++) {
            int x = x0 + dx, z = z0 + dz, top = soc_work_top(x, z, WORK_SY);
            if (top < 1 || top + WORK_SY >= WY || !soc_work_ground(block_peek(x, top, z)) || !soc_work_may(x, top, z)) return 0;
            if (!lot) {
                int c = land_claim_at(x, z);
                if (c >= 0 && c != village) return 0; /* someone's land */
            }
            if (top < lo) lo = top;
            if (top > hi) hi = top;
        }
    if (hi - lo > 1) return 0;
    for (int k = 0; k < SOC_WORKS_MOST; k++) { /* a block's gap from every other house */
        const SocWork* w = &soc_works[k];
        if (w->place && x0 <= w->x + WORK_SX && w->x <= x0 + WORK_SX && z0 <= w->z + WORK_SZ && w->z <= z0 + WORK_SZ) return 0;
    }
    const SocPlace* pl = &soc_places[s];
    if (pl->fire != SOC_FIRE_NONE && x0 <= pl->fire_x + 2 && pl->fire_x - 2 <= x0 + WORK_SX - 1 && z0 <= pl->fire_z + 2 &&
        pl->fire_z - 2 <= z0 + WORK_SZ - 1)
        return 0; /* the fire's ring and a block round it, lit or out */
    *y = hi;
    return 1;
}

/* A site for house [house] of place s: a resident's lot that has no house
 * yet, in a village, or somewhere near its middle, drawn from the seed.
 * Returns 1 with the corner in *x, *y, *z. Columns near a player only. */
static int soc_work_site(int s, int house, int* x, int* y, int* z) {
    soc_work_columns_anew();
    float cx, cz, r = soc_radius(s);
    soc_center(s, &cx, &cz);
    int v = soc_places[s].village - 1, c = v >= 0 && v < LAND_INSTS ? soc_village_claim_of(v) : -1;
    if (c >= 0)
        for (int k = 0; k < land_claim_count; k++) {
            const LandClaim* l = &land_claims[k];
            if (!l->used || l->parent != c || l->owner.kind != LP_PERSON || (l->owner.person & SOC_ID_MASK) != SOC_ID_TAG) continue;
            if (l->rect[0][2] - l->rect[0][0] + 1 != WORK_SX || l->rect[0][3] - l->rect[0][1] + 1 != WORK_SZ) continue;
            SocWork probe = {.x = l->rect[0][0], .z = l->rect[0][1]};
            soc_work_opens = soc_work_near(&probe);
            int fits = soc_work_site_fits(s, l->rect[0][0], l->rect[0][1], 1, y);
            soc_work_opens = 0;
            if (fits) {
                *x = l->rect[0][0], *z = l->rect[0][1];
                return 1;
            }
        }
    float reach = r * 0.85f;
    if (reach < SOC_WORK_FROM + 4) return 0;
    for (int t = 0; t < 48; t++) {
        int salt = s * 97 + house * 13 + t;
        float a = rand01(world_seed, salt, 360) * 6.2831853f, d = SOC_WORK_FROM + (reach - SOC_WORK_FROM) * rand01(world_seed, salt, 361);
        int x0 = (int)floorf(cx + cosf(a) * d) - WORK_SX / 2, z0 = (int)floorf(cz + sinf(a) * d) - WORK_SZ / 2;
        SocWork probe = {.x = x0, .z = z0};
        soc_work_opens = soc_work_near(&probe);
        int fits = (soc_work_opens || soc_works_go_far()) && soc_work_site_fits(s, x0, z0, 0, y);
        soc_work_opens = 0;
        if (fits) {
            *x = x0, *z = z0;
            return 1;
        }
    }
    return 0;
}

/* The quarters a house at x0, z0 is turned so that its door faces the
 * middle of place s. The plan's door is at its front (-z); plan_turned
 * turns a quarter as seen from above, the front going to +x, then +z,
 * then -x (tests/test_game.c checks it). */
static const int soc_work_out[4][2] = {{0, -1}, {1, 0}, {0, 1}, {-1, 0}};
static int soc_work_facing(int s, int x0, int z0) {
    float cx, cz;
    soc_center(s, &cx, &cz);
    if (soc_places[s].fire != SOC_FIRE_NONE) cx = soc_places[s].fire_x + 0.5f, cz = soc_places[s].fire_z + 0.5f; /* towards their fire */
    float dx = cx - (x0 + WORK_SX / 2.0f), dz = cz - (z0 + WORK_SZ / 2.0f);
    if (fabsf(dz) >= fabsf(dx)) return dz < 0 ? 0 : 2;
    return dx > 0 ? 1 : 3;
}

/* ---- How far a house has gone ---------------------------------------------------- */

static int soc_place_works(int s) {
    int n = 0;
    for (int k = 0; k < SOC_WORKS_MOST; k++) n += soc_works[k].place == s + 1;
    return n;
}

/* How many of work w's blocks its sanctuary's account has paid for. */
static int soc_work_paid(const SocWork* w, const Plan* p) {
    const SocPlace* pl = &soc_places[w->place - 1];
    int blocks = soc_plan_blocks(p, WORK_CELLS);
    if (w->house < pl->homes) return blocks;
    if (w->house > pl->homes) return 0;
    int64_t paid = (int64_t)blocks * (pl->building < 0 ? 0 : pl->building) / SOC_HOUSE_WOOD;
    return paid > blocks ? blocks : (int)paid;
}

/* Whether a player is near enough to work w for its blocks to go in. */
static int soc_work_near(const SocWork* w) {
    float x = w->x + WORK_SX / 2.0f, z = w->z + WORK_SZ / 2.0f;
    for (int k = 0; k < MAX_PLAYERS; k++) {
        const Seat* t = &seats[k];
        if (!t->used || t->dim != 0) continue;
        float dx = t->body.x - x, dz = t->body.z - z;
        if (dx * dx + dz * dz <= SOC_WORK_NEAR * SOC_WORK_NEAR) return 1;
    }
    return 0;
}

/* Puts block b, form [form], at x, y, z for a work: now, with the column
 * open (a player near). Later, the B's journal of the column for one that
 * is closed. */
static int soc_work_put(int x, int y, int z, int b, int form) { return world_put_far(x, y, z, b, form); }

/* Whether cell [y] of a work may take a block where the world has [b]:
 * air, leaves (a crown over it is cut back), or, for the floor, the
 * ground it stands on. */
static int soc_work_takes(int b, int y) { return b == AIR || b == LEAVES || (y == 0 && soc_work_ground(b)); }

/* Whether a player's or a survivor's body takes cell x, y, z of the
 * world: a block put there would shut them in. */
static int soc_work_someone_in(int x, int y, int z) {
    for (int k = 0; k < MAX_PLAYERS; k++) {
        const Seat* t = &seats[k];
        if (!t->used || t->dim != 0) continue;
        if (fabsf(t->body.x - (x + 0.5f)) < 0.9f && fabsf(t->body.z - (z + 0.5f)) < 0.9f && t->body.y < y + 1.0f && t->body.y + 1.9f > y)
            return 1;
    }
    for (int j = 0; j < survivor_count; j++) {
        const Creature* c = &survivors[j].body;
        if (fabsf(c->x - (x + 0.5f)) < 0.9f && fabsf(c->z - (z + 0.5f)) < 0.9f && c->y < y + 1.0f && c->y + 1.9f > y) return 1;
    }
    return 0;
}

/* A builder of place s with a body near the door of work w, or -1. */
static int soc_work_builder(const SocWork* w, float gx, float gz) {
    for (int j = 0; j < survivor_count; j++) {
        const Survivor* b = &survivors[j];
        int i = b->person - 1;
        if (i < 0 || i >= SOC_PEOPLE_MOST || people[i].home != w->place || people[i].job != JOB_BUILD) continue;
        float dx = b->body.x - gx, dz = b->body.z - gz;
        if (dx * dx + dz * dz <= SOC_WORK_BUILDER * SOC_WORK_BUILDER) return j;
    }
    return -1;
}

/* Where a builder stands to work on w: before its door. */
static void soc_work_door(const SocWork* w, float* x, float* z) {
    *x = w->x + WORK_SX / 2.0f + soc_work_out[w->turn & 3][0] * (WORK_SX / 2.0f + 1.5f);
    *z = w->z + WORK_SZ / 2.0f + soc_work_out[w->turn & 3][1] * (WORK_SZ / 2.0f + 1.5f);
}

/* Goes through the next cells of work w (record k), as far as it is paid
 * for and the pace allows: [batch] blocks at once of what went up unseen,
 * then one a builder puts every SOC_WORK_EVERY. */
static int soc_work_go_batch(int k, const Plan* p, float dt, int batch);
static void soc_work_go(int k, const Plan* p, float dt) { soc_work_go_batch(k, p, dt, SOC_WORK_BATCH); }

/* Far from every player: only what was paid for, [most] blocks at the
 * most, and nobody hears it. Returns how many went in. */
static int soc_work_go_far(int k, const Plan* p, int most) {
    return soc_work_go_batch(k, p, 0, most);
}

/* soc_work_go with [batch] blocks at once at the most. Returns how many
 * of the cells gone through were blocks. */
static int soc_work_go_batch(int k, const Plan* p, float dt, int batch) {
    SocWork* w = &soc_works[k];
    int paid = soc_work_paid(w, p), done = soc_plan_blocks(p, w->placed), was = done;
    if (soc_work_wait[k] > 0) soc_work_wait[k] -= dt;
    float gx, gz;
    soc_work_door(w, &gx, &gz);
    while (w->placed < WORK_CELLS) {
        int x, y, z;
        const PlanRun* cell = soc_plan_cell(p, w->placed, &x, &y, &z);
        int wx = w->x + x, wy = w->y + y, wz = w->z + z, b = cell->block;
        if (b == AIR && y > 0 && block_peek(wx, wy, wz) == LEAVES && soc_work_may(wx, wy, wz))
            soc_work_put(wx, wy, wz, AIR, 0); /* inside the house: the crown cut back */
        if (b != AIR) {
            if (done >= paid) return done - was; /* the account has not paid for more */
            if (soc_work_someone_in(wx, wy, wz)) return done - was; /* never a block where a body stands: it waits */
            if (done < soc_work_catch[k]) {
                if (batch-- <= 0) return done - was;
            } else {
                int builder = soc_work_builder(w, gx, gz);
                if (soc_work_wait[k] > 0) return done - was;
                soc_work_wait[k] = builder >= 0 ? SOC_WORK_EVERY : 2 * SOC_WORK_EVERY;
                if (builder >= 0) { /* turned to it, as if putting it */
                    Survivor* sb = &survivors[builder];
                    sb->face = atan2f(wx + 0.5f - sb->body.x, -(wz + 0.5f - sb->body.z));
                    sb->talk_hold = SOC_WORK_EVERY;
                }
                Seat* was = me;
                me = nearest_seat((float)wx, (float)wz);
                float dx = me->body.x - wx, dz = me->body.z - wz, d = sqrtf(dx * dx + dz * dz);
                if (d < 24) play_sound(SND_PLACE, 0.5f * (1 - d / 24), 0, 0.9f);
                me = was;
            }
            done++;
            int now = block_peek(wx, wy, wz);
            if (!soc_work_takes(now, y) || !soc_work_may(wx, wy, wz)) {
                /* someone else's block there: it stays, and counts as put */
            } else if (b == GLASS && soc_places[w->place - 1].glass >= 100) {
                soc_places[w->place - 1].glass -= 100; /* their glassmakers' */
                soc_work_put(wx, wy, wz, b, cell->form);
            } else if (b == GLASS) {
                w->waits[w->placed / 8] |= (uint8_t)(1u << (w->placed % 8)); /* none made here: asked for */
            } else {
                soc_work_put(wx, wy, wz, b, cell->form);
            }
        }
        w->placed++;
        if (b != AIR && done > soc_work_catch[k]) return done - was; /* one by one, while someone watches */
    }
    return done - was;
}

/* Once a step in the world: a new house's site where a sanctuary has a
 * player near and a house without one; each work near a player a little
 * further; the works of sanctuaries that are gone let go of (what they
 * built stays). */
static void society_works_step(float dt) {
    if (away || !at_home) return;
    if ((soc_work_tend -= dt) <= 0) {
        soc_work_tend = SOC_WORK_TEND;
        static int from; /* the places looked at in turn, so that one with no room never keeps the others waiting */
        int searches = 2; /* a search reads the ground: two a look at the most */
        for (int t = 0; t < SOC_PLACES && searches > 0; t++) {
            int s = (from + t) % SOC_PLACES;
            const SocPlace* pl = &soc_places[s];
            if (!pl->people || !soc_active(s)) continue;
            if (soc_fire_tend(s)) searches--; /* a village's great fire first: before its houses */
            int have = soc_place_works(s), want = pl->homes + (pl->building > 0);
            if (want > SOC_WORKS_EACH) want = SOC_WORKS_EACH;
            if (have >= want) continue;
            float cx, cz;
            soc_center(s, &cx, &cz);
            SocWork probe = {.x = (int32_t)cx - WORK_SX / 2, .z = (int32_t)cz - WORK_SZ / 2};
            if (!soc_works_go_far() && !soc_work_near(&probe)) continue; /* its columns are open only near a player */
            int slot = -1;
            for (int k = 0; k < SOC_WORKS_MOST && slot < 0; k++)
                if (!soc_works[k].place) slot = k;
            int x, y, z;
            if (slot < 0) continue;
            searches--;
            if (!soc_work_site(s, have, &x, &y, &z)) continue;
            SocWork* w = &soc_works[slot];
            memset(w, 0, sizeof *w);
            w->place = (uint16_t)(s + 1), w->house = (uint8_t)have, w->x = x, w->y = y, w->z = z;
            w->turn = (uint8_t)soc_work_facing(s, x, z);
            int kind = soc_work_kind(s, have);
            int stone = kind & WORK_STONE ? soc_plan_count(soc_house_plan(kind, 0), STONE_BRICKS) : 0;
            if (stone > 0 && soc_places[s].stock[GOOD_STONE] >= stone * 100)
                soc_places[s].stock[GOOD_STONE] -= stone * 100; /* stone bricks, of the stock's stone */
            else
                kind &= ~(int)WORK_STONE; /* no stone for it: the same house, of wood */
            w->kind = (uint8_t)kind;
            soc_work_far[slot] = 1;
            soc_work_wait[slot] = 0;
            printf("blocks: sanctuary %d's house %d has a site at %d %d %d\n", s, have, x, y, z);
            from = s; /* the same place first at the next look: it may have more to go */
            break; /* one a look */
        }
        if (searches <= 0) from = (from + 1) % SOC_PLACES;
    }
    int far_left = SOC_WORK_FAR_STEP;
    for (int k = 0; k < SOC_WORKS_MOST; k++) {
        SocWork* w = &soc_works[k];
        if (!w->place) continue;
        if (w->place > SOC_PLACES || !soc_active(w->place - 1) || !soc_places[w->place - 1].people) {
            memset(w, 0, sizeof *w); /* the sanctuary is gone: its houses stay as they are */
            continue;
        }
        const Plan* p = soc_house_plan(w->kind, w->turn);
        if (!p) continue;
        SocPlace* pl = &soc_places[w->place - 1];
        if (pl->glass >= 100 && soc_work_waits(w->place - 1, &(int){0}, &(int){0})) /* their glassmakers' glass, for what waited */
            pl->glass -= 100 * soc_work_given(w->place - 1, GLASS, pl->glass / 100);
        if (!soc_work_near(w)) {
            soc_work_far[k] = 1;
            if (soc_works_go_far() && far_left > 0 && w->placed < WORK_CELLS) { /* far, as the world chose: all at once, a few a step */
                soc_work_catch[k] = (uint16_t)soc_work_paid(w, p);
                far_left -= soc_work_go_far(k, p, far_left);
            }
            continue;
        }
        if (soc_work_far[k]) { /* someone came: what went up meanwhile appears at once */
            soc_work_far[k] = 0;
            soc_work_catch[k] = (uint16_t)soc_work_paid(w, p);
        }
        if (w->placed < WORK_CELLS) soc_work_go(k, p, dt);
    }
}

/* Where a builder of person i's sanctuary goes to work: before the door of
 * a house of theirs that has blocks to put, near a player. */
static int soc_work_goal(int i, float* x, float* z) {
    if (i < 0 || i >= SOC_PEOPLE_MOST || people[i].job != JOB_BUILD) return 0;
    for (int k = 0; k < SOC_WORKS_MOST; k++) {
        const SocWork* w = &soc_works[k];
        if (w->place != people[i].home || w->placed >= WORK_CELLS || soc_work_far[k]) continue;
        const Plan* p = soc_house_plan(w->kind, w->turn);
        if (!p || soc_plan_blocks(p, w->placed) >= soc_work_paid(w, p)) continue;
        soc_work_door(w, x, z);
        return 1;
    }
    return 0;
}

/* The ground of a house of place s that stands on no resident's lot yet,
 * inside its village's land, as a claim's rectangle. Returns 0 if none. */
static int soc_work_lot(int s, int16_t* rect) {
    int v = soc_places[s].village - 1, c = v >= 0 && v < LAND_INSTS ? soc_village_claim_of(v) : -1;
    if (c < 0) return 0;
    for (int k = 0; k < SOC_WORKS_MOST; k++) {
        const SocWork* w = &soc_works[k];
        if (w->place != s + 1) continue;
        int at = land_claim_at(w->x + WORK_SX / 2, w->z + WORK_SZ / 2);
        if (at != c) continue; /* on a lot already, or outside the village */
        rect[0] = (int16_t)w->x, rect[1] = (int16_t)w->z, rect[2] = (int16_t)(w->x + WORK_SX - 1), rect[3] = (int16_t)(w->z + WORK_SZ - 1);
        return 1;
    }
    return 0;
}

/* What place s's works wait for that it has not made (glass, with no
 * glassmaker of its own at work): the thing and how many (at most 4
 * asked at once). Returns 0 if nothing. */
static int soc_work_waits(int s, int* thing, int* n) {
    int count = 0;
    for (int k = 0; k < SOC_WORKS_MOST; k++)
        if (soc_works[k].place == s + 1)
            for (int b = 0; b < (int)sizeof soc_works[k].waits; b++) count += __builtin_popcount(soc_works[k].waits[b]);
    if (!count) return 0;
    *thing = GLASS;
    *n = count < 4 ? count : 4;
    return 1;
}

/* A player gave [n] of [thing] for place s's works: as many of the cells
 * waiting for it go in. Returns how many. */
static int soc_work_given(int s, int thing, int n) {
    int put = 0;
    for (int k = 0; k < SOC_WORKS_MOST && put < n; k++) {
        SocWork* w = &soc_works[k];
        if (w->place != s + 1) continue;
        const Plan* p = soc_house_plan(w->kind, w->turn);
        if (!p) continue;
        for (int at = 0; at < WORK_CELLS && put < n; at++) {
            if (!(w->waits[at / 8] & (1u << (at % 8)))) continue;
            int x, y, z;
            const PlanRun* cell = soc_plan_cell(p, at, &x, &y, &z);
            if (cell->block != thing) continue;
            w->waits[at / 8] &= (uint8_t)~(1u << (at % 8));
            if (block_peek(w->x + x, w->y + y, w->z + z) != AIR || soc_work_someone_in(w->x + x, w->y + y, w->z + z)) continue; /* filled, or someone stands there */
            put += soc_work_put(w->x + x, w->y + y, w->z + z, thing, cell->form);
        }
    }
    return put;
}

/* ---- The village's fire ------------------------------------------------------- */

/* A village's home is its great fire: built beside its middle when the
 * sanctuary becomes a village, before its houses, which then face it. The
 * fire is a campfire in a ring of half stones; it burns SOC_FIRE_WOOD of
 * the stock's wood a day, and with none it goes out (the campfire leaves
 * the world) until there is wood again. Lit, it gives the village heart
 * and keeps the night back as many lights would (society.c, the account
 * and the night); out, they feel it, and the cold ask a player for wood.
 * Light here is protection, never something to worship: what the people
 * say of it says so. */
#define SOC_FIRE_FROM 3 /* how far from the middle (the beacon or the Lamp-post), at least */
#define SOC_FIRE_TO 6
#define SOC_FIRE_KINDLE 100 /* hundredths of wood it takes to light it again */
#define SOC_FIRE_WAIT 30    /* tends a village whose fire found no site waits before looking again (a minute) */

/* Whether the fire's 3 by 3 may stand round x, z of place s: ground
 * within a block of level, nothing on it, the land free or the
 * village's, away from the houses. Gives its height in *y (the higher
 * ground's, the lower then filled up to it: soc_fire_put). */
static int soc_fire_fits(int s, int x, int z, int* y) {
    int v = soc_places[s].village - 1, village = v >= 0 && v < LAND_INSTS ? soc_village_claim_of(v) : -1;
    int lo = 1 << 30, hi = -1;
    for (int dx = -1; dx <= 1; dx++)
        for (int dz = -1; dz <= 1; dz++) {
            int top = soc_work_top(x + dx, z + dz, 3);
            if (top < 1 || top + 3 >= WY || !soc_work_ground(block_peek(x + dx, top, z + dz)) || !soc_work_may(x + dx, top, z + dz))
                return 0;
            int c = land_claim_at(x + dx, z + dz);
            if (c >= 0 && c != village) return 0; /* someone's land */
            if (top < lo) lo = top;
            if (top > hi) hi = top;
        }
    if (hi - lo > 1) return 0;
    for (int k = 0; k < SOC_WORKS_MOST; k++) {
        const SocWork* w = &soc_works[k];
        if (w->place && x + 2 >= w->x && x - 2 <= w->x + WORK_SX && z + 2 >= w->z && z - 2 <= w->z + WORK_SZ) return 0;
    }
    *y = hi + 1;
    return 1;
}

/* Puts the fire of place s where it stands: the ring, and the campfire if
 * it burns (level: when it is first built, the lower ground under it
 * filled up to the higher). What a player breaks of it gives nothing
 * (society_fire_at): it is the village's, put back by them. */
static void soc_fire_put(int s, int lit, int level) {
    const SocPlace* pl = &soc_places[s];
    for (int dx = -1; dx <= 1; dx++)
        for (int dz = -1; dz <= 1; dz++) {
            int x = pl->fire_x + dx, z = pl->fire_z + dz;
            if (level && block_peek(x, pl->fire_y - 1, z) == AIR) soc_work_put(x, pl->fire_y - 1, z, STONE, 0);
            if (!dx && !dz) {
                int now = block_peek(x, pl->fire_y, z);
                if (lit && now == AIR) soc_work_put(x, pl->fire_y, z, CAMPFIRE, 0);
                else if (!lit && now == CAMPFIRE) soc_work_put(x, pl->fire_y, z, AIR, 0); /* out: only the ring is left */
            } else if (block_peek(x, pl->fire_y, z) == AIR) {
                soc_work_put(x, pl->fire_y, z, STONE, MAKE_FORM(SHAPE_HALF, DIR_PZ, 0));
            }
        }
}

/* Whether the blocks of place s's fire may change now: near a player, or
 * as the world lets works go on far from everyone (soc_works_go_far);
 * otherwise only its state changes, and the blocks follow when someone
 * comes (soc_fire_tend). */
static int soc_fire_here(int s) {
    SocWork probe = {.x = soc_places[s].fire_x - 1, .z = soc_places[s].fire_z - 1};
    return soc_works_go_far() || soc_work_near(&probe);
}

/* Whether x, y, z is part of a village's great fire: 2 its campfire, 1 a
 * stone of its ring, 0 neither; its place in *place. */
static int society_fire_at(int x, int y, int z, int* place) {
    for (int s = 0; s < SOC_PLACES; s++) {
        const SocPlace* pl = &soc_places[s];
        if (pl->fire == SOC_FIRE_NONE || y != pl->fire_y || abs(x - pl->fire_x) > 1 || abs(z - pl->fire_z) > 1) continue;
        if (place) *place = s;
        return x == pl->fire_x && z == pl->fire_z ? 2 : 1;
    }
    return 0;
}

/* A player broke x, y, z: if it was a village's campfire, the fire is out
 * until the village lights it again with its wood (the account). */
static void society_fire_broken(int x, int y, int z) {
    int s;
    if (society_fire_at(x, y, z, &s) == 2) soc_places[s].fire = SOC_FIRE_OUT;
}

/* A village without its fire gets one, near a player or as the world lets
 * works go on far (soc_works_go_far); one that has its fire gets its
 * blocks as the fire is (the account may have lit it or put it out far
 * from everyone). Returns 1 when it looked for a site. */
static int soc_fire_tend(int s) {
    SocPlace* pl = &soc_places[s];
    if (!pl->village) return 0;
    if (pl->fire != SOC_FIRE_NONE) {
        if (soc_fire_here(s)) soc_fire_put(s, pl->fire == SOC_FIRE_LIT, 0);
        return 0;
    }
    if (soc_fire_wait[s]) { /* no site last time: not every tend */
        soc_fire_wait[s]--;
        return 0;
    }
    float cx, cz;
    soc_center(s, &cx, &cz);
    SocWork probe = {.x = (int32_t)cx - 1, .z = (int32_t)cz - 1};
    soc_work_opens = soc_work_near(&probe);
    if (!soc_work_opens && !soc_works_go_far()) return 0;
    soc_work_columns_anew();
    int found = 0, y = 0, x = 0, z = 0;
    for (int t = 0; t < 24 && !found; t++) {
        float a = rand01(world_seed, s * 41 + t, 380) * 6.2831853f, d = SOC_FIRE_FROM + (SOC_FIRE_TO - SOC_FIRE_FROM) * rand01(world_seed, s * 41 + t, 381);
        x = (int)floorf(cx + cosf(a) * d), z = (int)floorf(cz + sinf(a) * d);
        found = soc_fire_fits(s, x, z, &y);
    }
    soc_work_opens = 0;
    if (!found) {
        soc_fire_wait[s] = SOC_FIRE_WAIT;
        return 1;
    }
    pl->fire_x = (int16_t)x, pl->fire_y = (int16_t)y, pl->fire_z = (int16_t)z;
    pl->fire = pl->stock[GOOD_WOOD] >= SOC_FIRE_WOOD ? SOC_FIRE_LIT : SOC_FIRE_OUT;
    soc_fire_put(s, pl->fire == SOC_FIRE_LIT, 1);
    printf("blocks: sanctuary %d's great fire stands at %d %d %d\n", s, x, y, z);
    return 1;
}

/* What of the account's hours place s's fire burns: kept out of the
 * stock before the works and the glass take theirs. */
static int soc_fire_burns(int s, int hours) {
    const SocPlace* pl = &soc_places[s];
    if (!pl->village || pl->fire == SOC_FIRE_NONE) return 0;
    return (SOC_FIRE_WOOD * hours + 23) / 24 + (pl->fire == SOC_FIRE_OUT ? SOC_FIRE_KINDLE : 0);
}

/* The account's hours for place s's fire: its wood burned, or out for want
 * of it, lit again (with a little more wood) when there is. A sanctuary
 * that is no village keeps no fire. */
static void soc_fire_account(int s, int hours) {
    SocPlace* pl = &soc_places[s];
    if (pl->fire == SOC_FIRE_NONE) return;
    if (!pl->village) {
        if (soc_fire_here(s) && block_peek(pl->fire_x, pl->fire_y, pl->fire_z) == CAMPFIRE)
            soc_work_put(pl->fire_x, pl->fire_y, pl->fire_z, AIR, 0); /* nobody's to feed: it dies down; the ring stays */
        pl->fire = SOC_FIRE_NONE;
        return;
    }
    int burn = soc_fire_burns(s, hours);
    if (pl->stock[GOOD_WOOD] >= burn) {
        pl->stock[GOOD_WOOD] -= burn;
        if (pl->fire == SOC_FIRE_OUT) {
            pl->fire = SOC_FIRE_LIT;
            if (soc_fire_here(s)) soc_fire_put(s, 1, 0);
        }
    } else if (pl->fire == SOC_FIRE_LIT) {
        pl->fire = SOC_FIRE_OUT;
        if (soc_fire_here(s)) soc_fire_put(s, 0, 0);
    }
}

/* What a person of place s says of its fire, or -1: that it is out, or,
 * now and then, what it is for. */
static int soc_fire_talk(int s, int now_and_then) {
    const SocPlace* pl = &soc_places[s];
    if (pl->fire == SOC_FIRE_OUT) return TALK_FIRE_OUT;
    if (pl->fire == SOC_FIRE_LIT && now_and_then) return TALK_FIRE_LIT;
    return -1;
}

/* ---- Each resident's notebook ---------------------------------------------------- */

/* What a resident knows how to build is in their own notebook: the house
 * plans of the game's they have seen go up, been taught by someone of
 * theirs, or made up to their own taste (Person.plans, a bit a kind).
 * The houses of their sanctuary go up from its best builder's notebook. It
 * is the same notebook as a player's (plans.c: a tab, and a tag of their
 * own, a tree), made when asked for (soc_notebook_of), so that what a
 * resident knows can be shown or passed on as a player's plans are. */

/* The house a person would make up, by how they are: windows for the
 * curious and the sociable (to see out, to be seen), a roof of ramps for
 * the patient, stone for the stubborn. */
static int soc_plan_taste(const Person* p) {
    int kind = 0;
    if (p->trait[TRAIT_CURIOUS] >= 8) kind |= WORK_WINDOW_L | WORK_WINDOW_R;
    if (p->trait[TRAIT_SOCIABLE] >= 8) kind |= WORK_WINDOW_B;
    if (p->trait[TRAIT_PATIENT] >= 8) kind |= WORK_RAMPS;
    if (p->trait[TRAIT_STUBBORN] >= 10) kind |= WORK_STONE;
    return kind;
}

/* The plans someone comes knowing: the plainest house, and, for one with
 * a knack for building, the one they would make up. */
static uint32_t soc_plans_start(const void* person) {
    const Person* p = person;
    uint32_t plans = 1u; /* kind 0: wood, no window, a roof of half blocks */
    if (p->affinity[JOB_BUILD] >= 10) plans |= 1u << soc_plan_taste(p);
    return plans;
}

/* The account's hours for the notebooks of place s's people: a house of
 * theirs done is learned by whoever looks at it (the curious more), a plan
 * is taught to someone of theirs (the sociable more), and a patient,
 * curious builder who has built enough makes up the house of their taste. */
static void soc_plans_learn(int s, int hours) {
    uint32_t built = 0;
    for (int k = 0; k < SOC_WORKS_MOST; k++)
        if (soc_works[k].place == s + 1 && soc_works[k].placed >= WORK_CELLS) built |= 1u << soc_works[k].kind;
    for (int i = 0; i < SOC_PEOPLE_MOST; i++) {
        Person* p = &people[i];
        if (p->home != s + 1 || (p->flags & PERSON_CHILD)) continue;
        uint32_t seen = built & ~p->plans;
        if (seen && soc_chance(i, hours, 30 + 10 * p->trait[TRAIT_CURIOUS], 370))
            p->plans |= 1u << __builtin_ctz(seen);
        int k = (int)(hash3(world_seed, i * 3 + 371, soc_hour_now()) % 4), o = p->tie[k] - 1;
        if (o >= 0 && o < SOC_PEOPLE_MOST && people[o].home == s + 1 && p->trust[k] >= 0) {
            uint32_t taught = people[o].plans & ~p->plans;
            if (taught && soc_chance(i, hours, 20 + 10 * people[o].trait[TRAIT_SOCIABLE], 372))
                p->plans |= 1u << __builtin_ctz(taught);
        }
        int taste = soc_plan_taste(p);
        if (p->job == JOB_BUILD && !(p->plans & (1u << taste)) && p->skill[JOB_BUILD] >= 64 &&
            p->trait[TRAIT_PATIENT] + p->trait[TRAIT_CURIOUS] >= 16 && soc_chance(i, hours, 25, 373)) {
            p->plans |= 1u << taste; /* their own */
            soc_remember(p, MEM_LEARNED);
            printf("blocks: a builder of sanctuary %d made up a house of their own (%d)\n", s, taste);
        }
    }
}

/* The house [house] of place s goes up as: its best builder's own, if they
 * have made one up, or else one of their notebook's, drawn from the seed;
 * with no builder, the one most of its people know. */
static int soc_work_kind(int s, int house) {
    int best = -1, counts[WORK_KINDS] = {0};
    for (int i = 0; i < SOC_PEOPLE_MOST; i++) {
        const Person* p = &people[i];
        if (p->home != s + 1) continue;
        for (int k = 0; k < WORK_KINDS; k++) counts[k] += (p->plans >> k) & 1;
        if (p->job == JOB_BUILD && (best < 0 || p->skill[JOB_BUILD] > people[best].skill[JOB_BUILD])) best = i;
    }
    if (best >= 0) {
        const Person* b = &people[best];
        int taste = soc_plan_taste(b), n = __builtin_popcount(b->plans);
        if (b->plans & (1u << taste)) return taste;
        if (n) {
            int pick = (int)(hash3(world_seed, s * 7 + house, 362) % (uint32_t)n);
            for (int k = 0; k < WORK_KINDS; k++)
                if (((b->plans >> k) & 1) && pick-- == 0) return k;
        }
    }
    int most = 0;
    for (int k = 1; k < WORK_KINDS; k++)
        if (counts[k] > counts[most]) most = k;
    return most;
}

/* How a person files their notebook, the tag of a house of [kind]: by
 * what it is made of first ("house/wood"), or by what it has
 * ("house/windows"), as they like. */
static void soc_plan_tag(const Person* p, int kind, char* tag, size_t size) {
    const char* made = kind & WORK_STONE ? "stone" : "wood";
    const char* has = kind & (WORK_WINDOW_L | WORK_WINDOW_R | WORK_WINDOW_B) ? "windows" : "plain";
    if (p->trait[TRAIT_CAREFUL] >= 8) snprintf(tag, size, "house/%s/%s", made, has);
    else snprintf(tag, size, "house/%s", has);
}

/* Person i's notebook as a player's (plans.c): each house they know a plan
 * under the buildings' tab, with their tag. nb is the caller's, emptied
 * first. Returns how many plans it has. */
static int soc_notebook_of(int i, Notebook* nb) {
    notebook_empty(nb);
    if (i < 0 || i >= SOC_PEOPLE_MOST || !people[i].home) return 0;
    const Person* p = &people[i];
    nb->used = 1;
    nb->owner = soc_person_id(p);
    static uint8_t data[4096];
    for (int k = 0; k < WORK_KINDS; k++) {
        if (!((p->plans >> k) & 1)) continue;
        const Plan* plan = soc_house_plan(k, 0);
        if (!plan || plan_encode(plan, NULL) > sizeof data) continue;
        size_t size = plan_encode(plan, data);
        char tag[NOTEBOOK_TAG];
        soc_plan_tag(p, k, tag, sizeof tag);
        if (notebook_put(nb, data, size, NOTEBOOK_BUILDINGS, tag, NULL, 0) < 0) break;
    }
    return nb->count;
}

/* ---- The save ------------------------------------------------------------------ */

/* The works as the society's section keeps them, after its tail: the size
 * of a record and how many, then each, its place as the record of the
 * place written (index[s], -1 not written). out NULL: only the size. */
typedef struct {
    uint32_t size, record, count;
} SocWorksHead;

static size_t soc_works_encode(uint8_t* out, const int16_t* index) {
    SocWorksHead head = {sizeof head, sizeof(SocWork), 0};
    for (int k = 0; k < SOC_WORKS_MOST; k++)
        head.count += soc_works[k].place && soc_works[k].place <= SOC_PLACES && index[soc_works[k].place - 1] >= 0;
    size_t size = sizeof head + (size_t)head.count * sizeof(SocWork);
    if (!out) return size;
    memcpy(out, &head, sizeof head);
    uint8_t* o = out + sizeof head;
    for (int k = 0; k < SOC_WORKS_MOST; k++) {
        SocWork w = soc_works[k];
        if (!w.place || w.place > SOC_PLACES || index[w.place - 1] < 0) continue;
        w.place = (uint16_t)(index[w.place - 1] + 1);
        memcpy(o, &w, sizeof w);
        o += sizeof w;
    }
    return size;
}

/* How many bytes the works take where they start at data (0: none there). */
static size_t soc_works_size(const uint8_t* data, size_t size) {
    SocWorksHead head;
    if (!data || size < sizeof head) return 0;
    memcpy(&head, data, sizeof head);
    if (head.size < sizeof head || head.size > size || head.record < 16 || head.record > 4096 ||
        head.count > (size - head.size) / head.record)
        return 0;
    return head.size + (size_t)head.count * head.record;
}

/* And back: [where] gives each place record's place (-1: gone). What does
 * not fit this game (a place gone, a site outside the world, a kind or a
 * progress it has not) is let go of. */
static void soc_works_decode(const uint8_t* data, size_t size, const int16_t* where, uint32_t places) {
    reset_works();
    SocWorksHead head;
    if (size < sizeof head) return;
    memcpy(&head, data, sizeof head);
    if (head.size < sizeof head || head.size > size || head.record < 16 || head.record > 4096 ||
        head.count > (size - head.size) / head.record)
        return;
    const uint8_t* at = data + head.size;
    int n = 0;
    for (uint32_t k = 0; k < head.count && n < SOC_WORKS_MOST; k++, at += head.record) {
        SocWork w;
        memset(&w, 0, sizeof w);
        memcpy(&w, at, head.record < sizeof w ? head.record : sizeof w);
        if (!w.place || w.place > places || where[w.place - 1] < 0) continue;
        w.place = (uint16_t)(where[w.place - 1] + 1);
        if (w.kind >= WORK_KINDS || w.turn > 3 || w.house >= SOC_WORKS_EACH || w.placed > WORK_CELLS || w.x < 0 || w.z < 0 ||
            w.x + WORK_SX > WX || w.z + WORK_SZ > WZ || w.y < 0 || w.y + WORK_SY > WY)
            continue;
        w.spare = 0, w.spare2[0] = 0;
        w.waits[sizeof w.waits - 1] &= (uint8_t)((1u << (WORK_CELLS % 8 ? WORK_CELLS % 8 : 8)) - 1);
        soc_works[n++] = w;
    }
}
