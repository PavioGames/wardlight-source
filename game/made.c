/* Wardlight: pieces made by their steps (a tube, an elbow, an S, a wheel
 * on its axle), kept where they stand in the world. A piece is not a
 * block: it is how it was made, a short list of steps in whole numbers
 * (lengths in MADE_UNITs of a block, angles in MADE_TURNs of a turn), so
 * that every machine makes the same piece and the game plays the same
 * twice. Part of the rules (sim.c): no drawing here (piece_draw.c makes
 * the mesh of a piece from its steps).
 *
 * - A design is the recipe: its steps, its matter, and the designs it is
 *   made of besides (a cart: its frame and four times the same wheel),
 *   kept once in the world's dictionary of designs, however many pieces
 *   are made after it.
 * - A piece is one of them standing somewhere: where its path starts,
 *   how it is turned, its design, whether it is fixed, and what the laws
 *   keep of it (a wheel's angle and spin, a piston's slide), in the list
 *   of the region of chunks it starts in (SlotRegion), found by its box,
 *   however many columns it crosses and whether they are in memory.
 * - A piece is loose when it is put (it stands still where it was put if
 *   something holds it up; the laws say what moves it) and is fixed by a
 *   nail, a weld or a fit; a world may have them fixed when put instead
 *   (parts_born_fixed, the world's choice, laws.c).
 * - Only the world has pieces for now; the save keeps them (version 39).
 *   What makes and moves them (the tools, the laws) comes after: until
 *   then nothing in the game calls made_put and the rest (unused). */

#define PIECE_STEPS_MOST 16 /* steps in one design */
#define MADE_UNIT 64        /* lengths: 64ths of a block */
#define MADE_TURN 256       /* angles: 256ths of a turn */
#define MADE_PARTS_MOST 8   /* designs a design is made of, besides its own steps */
#define MADE_DESIGNS_MOST 4096
#define MADE_MOST 8192      /* pieces in the world */
#define MADE_REGION_MOST 512 /* pieces in one region of SLOT_REGION x SLOT_REGION chunks */
#define MADE_REACH_MOST (32 * MADE_UNIT) /* how far any of a piece may be from its start */

/* The steps a design is made of, in order along its path:
 * - MADE_ROUND: the round profile carried along the path from here: a =
 *   its radius, b = its wall (0: solid);
 * - MADE_LINE: a straight length a;
 * - MADE_BEND: an elbow of radius a that turns the path by b (a whole
 *   turn at most, either way), c = which way round the path it turns (0:
 *   toward the path's up);
 * - MADE_WHEEL: a wheel or a disc on the path's axis where the path is:
 *   a = its radius, b = half its thickness, c = its hub's radius (0:
 *   none). */
enum { MADE_ROUND, MADE_LINE, MADE_BEND, MADE_WHEEL, MADE_KINDS };
typedef struct {
    uint8_t kind;
    int16_t a, b, c;
} MadeStep;

/* A design a design is made of: which, where its start is from the
 * design's (in MADE_UNITs) and which way its path starts. */
typedef struct {
    uint16_t design;
    int16_t at[3];
    int16_t yaw, pitch;
} MadePart;

typedef struct {
    uint16_t block; /* its matter, as the block of it */
    uint8_t steps, parts;
    MadeStep step[PIECE_STEPS_MOST];
    MadePart part[MADE_PARTS_MOST];
    int32_t reach; /* how far from its start any of it may be (made_design) */
} MadeDesign;

#define MADE_FIXED 1 /* nailed, welded or fitted: part of what it stands on */
typedef struct {
    uint32_t id; /* the world's number for it, from 1, never given twice */
    uint16_t design;
    uint8_t flags;
    uint8_t zero;
    int32_t at[3];          /* where its path starts, in MADE_UNITs */
    int16_t yaw, pitch, roll; /* which way its path starts, in MADE_TURNs */
    int16_t zero2;
    int32_t state[4]; /* what the laws keep of it, as they say */
} Made;

/* The pieces of one region of chunks (SlotRegion.made, made when the
 * region has one). */
typedef struct MadeList {
    Made* at;
    uint16_t count, most;
} MadeList;

static MadeDesign* made_designs;
static int made_design_count, made_design_most;
static uint32_t made_next_id = 1;
static int made_count; /* pieces in the world */
static int parts_born_fixed; /* the world's choice (laws.c) */

static int made_abs(int v) { return v < 0 ? -v : v; }

/* Whether step s may be one: a kind this game knows, numbers a piece can
 * have (none of zero length or radius, nothing wider than four blocks). */
static int made_step_fits(const MadeStep* s) {
    switch (s->kind) {
    case MADE_ROUND: return s->a >= 1 && s->a <= 4 * MADE_UNIT && s->b >= 0 && s->b <= s->a && s->c == 0;
    case MADE_LINE: return s->a >= 1 && s->a <= MADE_REACH_MOST && s->b == 0 && s->c == 0;
    case MADE_BEND: return s->a >= 1 && s->a <= 8 * MADE_UNIT && s->b != 0 && made_abs(s->b) <= MADE_TURN && s->c >= 0 && s->c < MADE_TURN;
    case MADE_WHEEL: return s->a >= 1 && s->a <= 4 * MADE_UNIT && s->b >= 1 && s->b <= 4 * MADE_UNIT && s->c >= 0 && s->c <= s->a;
    default: return 0;
    }
}

/* How far from its start any of a design may be, in MADE_UNITs, in whole
 * numbers and never less than it is: the path walked (an elbow of radius
 * r keeps within 2 r of where it starts, and its arc within r times what
 * it turns), the widest profile or wheel round it, and each part's
 * offset and reach. */
static int32_t made_reach(const MadeDesign* d) {
    int64_t walked = 0, wide = 0;
    for (int k = 0; k < d->steps; k++) {
        const MadeStep* s = &d->step[k];
        if (s->kind == MADE_LINE) walked += s->a;
        if (s->kind == MADE_BEND) {
            int64_t arc = (int64_t)s->a * made_abs(s->b) * 7 / MADE_TURN + 1; /* 7 > 2 pi */
            walked += arc < 2 * (int64_t)s->a ? arc : 2 * (int64_t)s->a;
        }
        if ((s->kind == MADE_ROUND || s->kind == MADE_WHEEL) && s->a > wide) wide = s->a;
        if (s->kind == MADE_WHEEL && s->b > wide) wide = s->b;
    }
    int64_t reach = walked + wide;
    for (int k = 0; k < d->parts; k++) {
        const MadePart* p = &d->part[k];
        int64_t far = (int64_t)made_abs(p->at[0]) + made_abs(p->at[1]) + made_abs(p->at[2]) + made_designs[p->design].reach;
        if (far > reach) reach = far;
    }
    return reach > INT32_MAX ? INT32_MAX : (int32_t)reach;
}

/* The design of these steps, matter and parts in the world's dictionary:
 * an old one when it is the same, else a new one. Returns its number, or
 * -1 when it cannot be one (a step that does not fit, a part that is no
 * design yet, a matter that is no block, wider than MADE_REACH_MOST) or
 * there is no room. */
static int made_design(const MadeStep* steps, int n, int block, const MadePart* parts, int m) {
    if (n < 1 || n > PIECE_STEPS_MOST || m < 0 || m > MADE_PARTS_MOST || block <= AIR || block >= BLOCK_TYPES) return -1;
    MadeDesign d;
    memset(&d, 0, sizeof d); /* (the padding too: designs are told apart by their bytes) */
    d.block = (uint16_t)block;
    d.steps = (uint8_t)n;
    d.parts = (uint8_t)m;
    for (int k = 0; k < n; k++) {
        if (!made_step_fits(&steps[k])) return -1;
        d.step[k].kind = steps[k].kind, d.step[k].a = steps[k].a, d.step[k].b = steps[k].b, d.step[k].c = steps[k].c;
    }
    for (int k = 0; k < m; k++) {
        const MadePart* p = &parts[k];
        if (p->design >= made_design_count || made_abs(p->at[0]) > MADE_REACH_MOST || made_abs(p->at[1]) > MADE_REACH_MOST ||
            made_abs(p->at[2]) > MADE_REACH_MOST || made_abs(p->yaw) > MADE_TURN || made_abs(p->pitch) > MADE_TURN)
            return -1;
        d.part[k].design = p->design;
        for (int a = 0; a < 3; a++) d.part[k].at[a] = p->at[a];
        d.part[k].yaw = p->yaw, d.part[k].pitch = p->pitch;
    }
    d.reach = made_reach(&d);
    if (d.reach > MADE_REACH_MOST) return -1;
    for (int k = 0; k < made_design_count; k++)
        if (!memcmp(&made_designs[k], &d, sizeof d)) return k;
    if (made_design_count >= MADE_DESIGNS_MOST) return -1;
    if (made_design_count == made_design_most) {
        int most = made_design_most ? made_design_most * 2 : 64;
        MadeDesign* more = realloc(made_designs, (size_t)most * sizeof *more);
        if (!more) return -1;
        made_designs = more;
        made_design_most = most;
    }
    made_designs[made_design_count] = d;
    return made_design_count++;
}

/* The block a piece's start is in, from its MADE_UNITs (down for those
 * below 0, as they are not in the place). */
static int made_block_of(int32_t u) { return u >= 0 ? u / MADE_UNIT : -((-u + MADE_UNIT - 1) / MADE_UNIT); }

/* The box a piece is inside, in blocks, lo and hi both in it. */
static void made_box(const Made* p, int lo[3], int hi[3]) {
    int32_t reach = made_designs[p->design].reach;
    for (int a = 0; a < 3; a++) {
        lo[a] = made_block_of(p->at[a] - reach);
        hi[a] = made_block_of(p->at[a] + reach);
    }
}

/* The list of the region of chunks block x, z is in, of the world: made
 * when [make] (NULL when it cannot be, or there is none). */
static MadeList* made_list(int x, int z, int make) {
    Dim* d = &dims[0];
    if (x < 0 || z < 0 || x >= d->chunks * CHUNK || z >= d->chunks * CHUNK) return NULL;
    int ci = x / CHUNK, cj = z / CHUNK;
    if (make && slot_for(d, ci, cj) == &slot_lost) return NULL; /* (its region made) */
    int ri = ci / SLOT_REGION, rj = cj / SLOT_REGION;
    if (ri >= d->regions_side || rj >= d->regions_side) return NULL;
    SlotRegion* r = d->regions[ri * d->regions_side + rj];
    if (r && !r->made && make) r->made = calloc(1, sizeof *r->made);
    return r ? r->made : NULL;
}

/* Puts piece p (its id given) in its region's list. Returns 0 when there
 * is no room. */
static int made_keep(const Made* p) {
    MadeList* l = made_list(made_block_of(p->at[0]), made_block_of(p->at[2]), 1);
    if (!l || l->count >= MADE_REGION_MOST || made_count >= MADE_MOST) return 0;
    if (l->count == l->most) {
        int most = l->most ? l->most * 2 : 8;
        Made* more = realloc(l->at, (size_t)most * sizeof *more);
        if (!more) return 0;
        l->at = more;
        l->most = (uint16_t)most;
    }
    l->at[l->count++] = *p;
    made_count++;
    return 1;
}

/* Puts a piece of [design] in the world, its path starting at at (in
 * MADE_UNITs) and turned by yaw, pitch and roll (MADE_TURNs): loose, or
 * fixed in a world that has them so. Returns its id, or 0 when it cannot
 * be (not in the world, no such design, its start outside the world, no
 * room). With the rules acting in the world. */
__attribute__((unused)) static uint32_t made_put(int design, const int32_t at[3], int yaw, int pitch, int roll) {
    if (!at_home || design < 0 || design >= made_design_count) return 0;
    if (made_abs(yaw) > MADE_TURN || made_abs(pitch) > MADE_TURN || made_abs(roll) > MADE_TURN) return 0;
    int y = made_block_of(at[1]);
    if (y < 0 || y >= WY) return 0;
    Made p;
    memset(&p, 0, sizeof p);
    p.id = made_next_id;
    p.design = (uint16_t)design;
    p.flags = parts_born_fixed ? MADE_FIXED : 0;
    for (int a = 0; a < 3; a++) p.at[a] = at[a];
    p.yaw = (int16_t)yaw, p.pitch = (int16_t)pitch, p.roll = (int16_t)roll;
    if (!made_keep(&p)) return 0;
    made_next_id++;
    world_changed = 1;
    return p.id;
}

/* Every piece of the world: k, the region's index, and p name each. */
#define FOR_MADE(p)                                                                                  \
    for (int mk_ = 0; mk_ < dims[0].regions_side * dims[0].regions_side; mk_++)                      \
        for (MadeList* ml_ = dims[0].regions[mk_] ? dims[0].regions[mk_]->made : NULL; ml_; ml_ = NULL) \
            for (int mi_ = 0; mi_ < ml_->count; mi_++)                                               \
                for (Made* p = &ml_->at[mi_]; p; p = NULL)

/* The piece of the world with this id, or NULL. */
static Made* made_find(uint32_t id) {
    if (!id) return NULL;
    FOR_MADE(p)
        if (p->id == id) return p;
    return NULL;
}

/* The pieces of the world whose box touches the blocks from lo to hi
 * (both in), at most [most] of them into out. Returns how many. Only the
 * regions such a piece may start in are looked through. */
__attribute__((unused)) static int made_near(const int lo[3], const int hi[3], Made** out, int most) {
    Dim* d = &dims[0];
    int n = 0, far = MADE_REACH_MOST / MADE_UNIT + 1, side = SLOT_REGION * CHUNK;
    int r0 = (lo[0] - far) / side, r1 = (hi[0] + far) / side, s0 = (lo[2] - far) / side, s1 = (hi[2] + far) / side;
    for (int ri = r0 < 0 ? 0 : r0; ri <= r1 && ri < d->regions_side; ri++)
        for (int rj = s0 < 0 ? 0 : s0; rj <= s1 && rj < d->regions_side; rj++) {
            SlotRegion* r = d->regions[ri * d->regions_side + rj];
            const MadeList* l = r ? r->made : NULL;
            for (int k = 0; l && k < l->count && n < most; k++) {
                int plo[3], phi[3], touches = 1;
                made_box(&l->at[k], plo, phi);
                for (int a = 0; a < 3; a++) touches = touches && plo[a] <= hi[a] && phi[a] >= lo[a];
                if (touches) out[n++] = &l->at[k];
            }
        }
    return n;
}

/* Lets go of piece id. Returns 0 when there is none. */
__attribute__((unused)) static int made_take(uint32_t id) {
    Made* p = made_find(id);
    if (!p) return 0;
    MadeList* l = made_list(made_block_of(p->at[0]), made_block_of(p->at[2]), 0);
    if (!l) return 0;
    *p = l->at[--l->count];
    made_count--;
    world_changed = 1;
    return 1;
}

/* Moves piece id to at, turned by yaw, pitch, roll (as made_put has
 * them), into the list of the region it starts in now. Returns 0, leaving
 * it as it was, when it cannot be there. */
__attribute__((unused)) static int made_move(uint32_t id, const int32_t at[3], int yaw, int pitch, int roll) {
    Made* p = made_find(id);
    int y = made_block_of(at[1]);
    if (!p || y < 0 || y >= WY || made_abs(yaw) > MADE_TURN || made_abs(pitch) > MADE_TURN || made_abs(roll) > MADE_TURN) return 0;
    Made now = *p;
    for (int a = 0; a < 3; a++) now.at[a] = at[a];
    now.yaw = (int16_t)yaw, now.pitch = (int16_t)pitch, now.roll = (int16_t)roll;
    MadeList* from = made_list(made_block_of(p->at[0]), made_block_of(p->at[2]), 0);
    MadeList* to = made_list(made_block_of(at[0]), made_block_of(at[2]), 1);
    if (!to) return 0;
    if (to == from) {
        *p = now;
    } else { /* into the region it is in now, then out of the one it was in */
        if (!made_keep(&now)) return 0;
        for (int k = 0; from && k < from->count; k++)
            if (from->at[k].id == id) {
                from->at[k] = from->at[--from->count];
                made_count--;
                break;
            }
    }
    world_changed = 1;
    return 1;
}

/* Fixes piece id (a nail, a weld, a fit) or lets it loose. */
__attribute__((unused)) static int made_fix(uint32_t id, int fixed) {
    Made* p = made_find(id);
    if (!p) return 0;
    p->flags = (uint8_t)(fixed ? p->flags | MADE_FIXED : p->flags & ~MADE_FIXED);
    world_changed = 1;
    return 1;
}

/* The bytes the world's pieces and designs hold in memory (MemoryUse):
 * each region's list with its room, and the dictionary's room. */
static size_t made_bytes(void) {
    const Dim* d = &dims[0];
    size_t n = (size_t)made_design_most * sizeof(MadeDesign);
    for (int k = 0; k < d->regions_side * d->regions_side; k++)
        if (d->regions[k] && d->regions[k]->made) n += sizeof(MadeList) + (size_t)d->regions[k]->made->most * sizeof(Made);
    return n;
}

/* Lets go of the world's pieces and designs: another world. */
static void made_clear(void) {
    Dim* d = &dims[0];
    for (int k = 0; k < d->regions_side * d->regions_side; k++)
        if (d->regions[k] && d->regions[k]->made) {
            free(d->regions[k]->made->at);
            free(d->regions[k]->made);
            d->regions[k]->made = NULL;
        }
    free(made_designs);
    made_designs = NULL;
    made_design_count = made_design_most = 0;
    made_next_id = 1;
    made_count = 0;
}

/* ---- As bytes, for the save ----------------------------------------------- */

/* A design as bytes: its matter, how many steps and parts, then each step
 * (kind, a, b, c) and each part (design, at, yaw, pitch), little-endian
 * as the game writes all its numbers. Returns the size (at most
 * MADE_DESIGN_BYTES). */
#define MADE_DESIGN_BYTES (4 + PIECE_STEPS_MOST * 7 + MADE_PARTS_MOST * 12)
static size_t made_design_bytes(const MadeDesign* d, uint8_t* out) {
    size_t n = 0;
    memcpy(out + n, &d->block, 2), n += 2;
    out[n++] = d->steps, out[n++] = d->parts;
    for (int k = 0; k < d->steps; k++) {
        out[n++] = d->step[k].kind;
        memcpy(out + n, &d->step[k].a, 2), memcpy(out + n + 2, &d->step[k].b, 2), memcpy(out + n + 4, &d->step[k].c, 2), n += 6;
    }
    for (int k = 0; k < d->parts; k++) {
        memcpy(out + n, &d->part[k].design, 2), n += 2;
        memcpy(out + n, d->part[k].at, 6), n += 6;
        memcpy(out + n, &d->part[k].yaw, 2), memcpy(out + n + 2, &d->part[k].pitch, 2), n += 4;
    }
    return n;
}

/* Reads a design as made_design_bytes wrote it from data[*at] (inside
 * [size]) into the world's dictionary, as the next one. Returns 0 when it
 * is not one, or is one already there (a save keeps each once). */
static int made_design_take(const uint8_t* data, size_t size, size_t* at) {
    MadeStep steps[PIECE_STEPS_MOST];
    MadePart parts[MADE_PARTS_MOST];
    uint16_t block;
    if (*at + 4 > size) return 0;
    memcpy(&block, data + *at, 2);
    int n = data[*at + 2], m = data[*at + 3];
    *at += 4;
    if (n < 1 || n > PIECE_STEPS_MOST || m > MADE_PARTS_MOST || *at + (size_t)n * 7 + (size_t)m * 12 > size) return 0;
    for (int k = 0; k < n; k++) {
        steps[k].kind = data[*at];
        memcpy(&steps[k].a, data + *at + 1, 2), memcpy(&steps[k].b, data + *at + 3, 2), memcpy(&steps[k].c, data + *at + 5, 2);
        *at += 7;
    }
    for (int k = 0; k < m; k++) {
        memcpy(&parts[k].design, data + *at, 2);
        memcpy(parts[k].at, data + *at + 2, 6);
        memcpy(&parts[k].yaw, data + *at + 8, 2), memcpy(&parts[k].pitch, data + *at + 10, 2);
        *at += 12;
    }
    int was = made_design_count;
    return made_design(steps, n, block, parts, m) == was && made_design_count == was + 1;
}

/* The world's designs and pieces as bytes (NULL: only how many): how many
 * designs, the next id and how many pieces, each design
 * (made_design_bytes), then each piece (a Made, its zero fields 0). */
static size_t made_encode(uint8_t* out) {
    static uint8_t one[MADE_DESIGN_BYTES];
    size_t n = 12;
    uint32_t head[3] = {(uint32_t)made_design_count, made_next_id, (uint32_t)made_count};
    if (out) memcpy(out, head, sizeof head);
    for (int k = 0; k < made_design_count; k++) {
        size_t b = made_design_bytes(&made_designs[k], one);
        if (out) memcpy(out + n, one, b);
        n += b;
    }
    FOR_MADE(p) {
        if (out) memcpy(out + n, p, sizeof *p);
        n += sizeof *p;
    }
    return n;
}

/* Reads what made_encode wrote, all of [size], into the world (whose
 * pieces and designs were let go of): only what can be one, or nothing
 * (returns 0, the world left with none). */
static int made_decode(const uint8_t* data, size_t size) {
    uint32_t head[3];
    made_clear();
    if (size < sizeof head) return 0;
    memcpy(head, data, sizeof head);
    size_t at = sizeof head;
    int ok = head[0] <= MADE_DESIGNS_MOST && head[2] <= MADE_MOST && head[1] >= 1;
    for (uint32_t k = 0; ok && k < head[0]; k++) ok = made_design_take(data, size, &at);
    for (uint32_t k = 0; ok && k < head[2]; k++) {
        Made p;
        ok = at + sizeof p <= size;
        if (!ok) break;
        memcpy(&p, data + at, sizeof p);
        at += sizeof p;
        int y = made_block_of(p.at[1]);
        ok = p.id >= 1 && p.id < head[1] && p.design < made_design_count && !(p.flags & ~MADE_FIXED) && !p.zero && !p.zero2 &&
             y >= 0 && y < WY && made_abs(p.yaw) <= MADE_TURN && made_abs(p.pitch) <= MADE_TURN && made_abs(p.roll) <= MADE_TURN &&
             !made_find(p.id) && made_keep(&p);
    }
    ok = ok && at == size;
    if (!ok) {
        made_clear();
        return 0;
    }
    made_next_id = head[1];
    return 1;
}
