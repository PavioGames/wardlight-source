/* Wardlight: plans, the build mode's. A plan is a box of
 * blocks with their forms and carvings, kept as data: the same bytes go in
 * the save and, later, over the network (never a file). A player keeps
 * plans in a notebook of their own; a plan put in the world waits there,
 * and what is still missing is what the world does not have yet.
 *
 * A plan is held as runs of equal cells in the order x, then z, then y
 * (each layer of the box a row at a time), so a wall or a floor of one
 * block takes one run; carvings are a table of their own, each kept once.
 * A plan may be copied from a box of the world, turned a quarter round and
 * mirrored across x or z, its forms and carvings turning with it.
 * Part of the rules (sim.c): no drawing here. */

#define PLAN_SIDE_MOST 256          /* across x and z: the widest zone (two radii of 128) */
#define PLAN_NAME 24                /* bytes of a plan's name, its end included (Seat.plan_offer_name too) */
#define PLAN_MAGIC 0x314E4C50u      /* "PLN1": the first bytes of a plan as data */
#define PLAN_BYTES_MOST (256 * 1024) /* a plan as data, at the most */
#define PLAN_CARVINGS_MOST 1024     /* different carvings in one plan */
#define PLAN_NO_CARVING 0xFFFF
#define PLANS_EACH 128              /* plans in a player's notebook */
#define NOTEBOOK_BYTES_MOST (256 * 1024) /* a player's notebook, all its plans as data */
#define NOTEBOOKS_MOST 32           /* players with a notebook kept by one world (version 23) */
#define PLACED_MOST 64              /* plans put in the world, everyone's */
#define PLACED_BYTES_MOST (4 * 1024 * 1024)
enum { PLAN_TURN, PLAN_MIRROR_X, PLAN_MIRROR_Z, PLAN_TURNS }; /* a quarter round, seen from above; across x; across z */

/* Cells in order from start, all alike: a block, its form (shape, turn,
 * upside down: form_known) and its carving in the plan's table, if any. */
typedef struct {
    uint32_t start, length;
    uint8_t block, form;
    uint16_t carving; /* PLAN_NO_CARVING, or the plan's carving (then form is 0) */
} PlanRun;

typedef struct {
    int sx, sy, sz;
    char name[PLAN_NAME];
    PlanRun* runs;
    int run_count, run_room;
    /* Its carvings: each one's resolution (8 or 16) and where its cubes
     * start in bits (carving_size(res) bytes each, as a column's). */
    uint8_t* carving_res;
    uint32_t* carving_at;
    int carving_count, carving_room;
    uint8_t* bits;
    uint32_t bits_used, bits_room;
} Plan;

static void plan_clear(Plan* p) {
    free(p->runs);
    free(p->carving_res);
    free(p->carving_at);
    free(p->bits);
    memset(p, 0, sizeof *p);
}

static uint32_t plan_cells(const Plan* p) { return (uint32_t)p->sx * (uint32_t)p->sy * (uint32_t)p->sz; }

/* Starts p empty, of the size given. Returns 0 for a size no plan has. */
static int plan_begin(Plan* p, int sx, int sy, int sz, const char* name) {
    plan_clear(p);
    if (sx < 1 || sz < 1 || sy < 1 || sx > PLAN_SIDE_MOST || sz > PLAN_SIDE_MOST || sy > WY) return 0;
    p->sx = sx, p->sy = sy, p->sz = sz;
    snprintf(p->name, sizeof p->name, "%s", name ? name : "");
    return 1;
}

/* Which of p's carvings these cubes of [res] are: an old one when the same,
 * else a new one. Returns -1 when the plan has no room for it. */
static int plan_carving(Plan* p, int res, const uint8_t* bits) {
    size_t size = carving_size(res);
    if (!size) return -1;
    for (int k = 0; k < p->carving_count; k++)
        if (p->carving_res[k] == res && !memcmp(p->bits + p->carving_at[k], bits, size)) return k;
    if (p->carving_count >= PLAN_CARVINGS_MOST || p->bits_used + size > PLAN_BYTES_MOST) return -1;
    if (p->carving_count == p->carving_room) {
        int room = p->carving_room ? p->carving_room * 2 : 8;
        uint8_t* res_now = realloc(p->carving_res, (size_t)room);
        if (!res_now) return -1;
        p->carving_res = res_now;
        uint32_t* at_now = realloc(p->carving_at, (size_t)room * sizeof *at_now);
        if (!at_now) return -1;
        p->carving_at = at_now;
        p->carving_room = room;
    }
    if (p->bits_used + size > p->bits_room) {
        uint32_t room = p->bits_room ? p->bits_room * 2 : 1024;
        while (room < p->bits_used + size) room *= 2;
        uint8_t* now = realloc(p->bits, room);
        if (!now) return -1;
        p->bits = now;
        p->bits_room = room;
    }
    p->carving_res[p->carving_count] = (uint8_t)res;
    p->carving_at[p->carving_count] = p->bits_used;
    memcpy(p->bits + p->bits_used, bits, size);
    p->bits_used += (uint32_t)size;
    return p->carving_count++;
}

/* Adds [length] cells alike after those p has. Returns 0 when it has no
 * room (it is then too big to keep). */
static int plan_push(Plan* p, int block, int form, int carving, uint32_t length) {
    PlanRun* last = p->run_count ? &p->runs[p->run_count - 1] : NULL;
    uint32_t start = last ? last->start + last->length : 0;
    if (!length || start + length > plan_cells(p)) return 0;
    if (last && last->block == block && last->form == form && last->carving == carving) {
        last->length += length;
        return 1;
    }
    if ((size_t)(p->run_count + 1) * 8 > PLAN_BYTES_MOST) return 0;
    if (p->run_count == p->run_room) {
        int room = p->run_room ? p->run_room * 2 : 64;
        PlanRun* now = realloc(p->runs, (size_t)room * sizeof *now);
        if (!now) return 0;
        p->runs = now;
        p->run_room = room;
    }
    p->runs[p->run_count++] = (PlanRun){start, length, (uint8_t)block, (uint8_t)form, (uint16_t)carving};
    return 1;
}

/* Whether every cell of p is in a run. */
static int plan_whole(const Plan* p) {
    return p->run_count && p->runs[p->run_count - 1].start + p->runs[p->run_count - 1].length == plan_cells(p);
}

/* The cell x, y, z of p (inside it). */
static const PlanRun* plan_at(const Plan* p, int x, int y, int z) {
    uint32_t at = ((uint32_t)y * (uint32_t)p->sz + (uint32_t)z) * (uint32_t)p->sx + (uint32_t)x;
    int lo = 0, hi = p->run_count - 1;
    while (lo < hi) {
        int mid = (lo + hi + 1) / 2;
        if (p->runs[mid].start <= at) lo = mid;
        else hi = mid - 1;
    }
    return &p->runs[lo];
}

/* The blocks of the world a plan takes: what a player builds, never water,
 * a beacon, a portal (each is someone's) or what may not change (a
 * laboratory's structure, the Light's rift). */
static int plan_takes(int b, int x, int y, int z) {
    return b != AIR && b != WATER && b != BEACON_OFF && b != BEACON_ON && b != PORTAL && block_may_change(x, y, z);
}

/* Makes p the box of the place the rules act in from x0, y0, z0, of size
 * sx, sy, sz: its blocks, forms and carvings, anything else as air.
 * Returns 0, p empty, when the box is not all in the place or too big. */
static int plan_from_world(Plan* p, int x0, int y0, int z0, int sx, int sy, int sz, const char* name) {
    static uint8_t bits[CARVING_BYTES_MOST];
    if (!plan_begin(p, sx, sy, sz, name)) return 0;
    if (x0 < 0 || y0 < 0 || z0 < 0 || x0 + sx > WX || y0 + sy > WY || z0 + sz > WZ) {
        plan_clear(p);
        return 0;
    }
    for (int y = 0; y < sy; y++)
        for (int z = 0; z < sz; z++)
            for (int x = 0; x < sx; x++) {
                int wx = x0 + x, wy = y0 + y, wz = z0 + z, b = block_at(wx, wy, wz), form = 0, carving = PLAN_NO_CARVING, res;
                if (!plan_takes(b, wx, wy, wz)) b = AIR;
                else if (carving_at(wx, wy, wz, &res, bits)) carving = plan_carving(p, res, bits);
                else form = form_known(form_at(wx, wy, wz)) ? form_at(wx, wy, wz) : 0;
                if (carving < 0 || !plan_push(p, b, form, carving < 0 ? PLAN_NO_CARVING : carving, 1)) {
                    plan_clear(p);
                    return 0;
                }
            }
    return 1;
}

/* ---- Turning and mirroring ---------------------------------------------- */

/* Where the cube i, k (across x, z) of a cell of [res] goes. */
static void plan_cube_turned(int turn, int res, int i, int k, int* ti, int* tk) {
    switch (turn) {
    case PLAN_TURN: *ti = res - 1 - k; *tk = i; break;
    case PLAN_MIRROR_X: *ti = res - 1 - i; *tk = k; break;
    default: *ti = i; *tk = res - 1 - k; break;
    }
}

/* The cubes of a cell of [res] (carving_size(res) bytes) turned. */
static void plan_bits_turned(int turn, int res, const uint8_t* in, uint8_t* out) {
    memset(out, 0, carving_size(res));
    for (int i = 0; i < res; i++)
        for (int j = 0; j < res; j++)
            for (int k = 0; k < res; k++) {
                size_t at = ((size_t)i * res + j) * res + k;
                if (!((in[at / 8] >> (at % 8)) & 1)) continue;
                int ti, tk;
                plan_cube_turned(turn, res, i, k, &ti, &tk);
                size_t to = ((size_t)ti * res + j) * res + tk;
                out[to / 8] |= (uint8_t)(1u << (to % 8));
            }
}

/* Where a direction (DIR_*) faces turned. */
static int plan_dir_turned(int turn, int dir) {
    static const int8_t turned[PLAN_TURNS][4] = {
        {DIR_NX, DIR_PZ, DIR_PX, DIR_NZ}, /* a quarter round: +z to -x, +x to +z, -z to +x, -x to -z */
        {DIR_PZ, DIR_NX, DIR_NZ, DIR_PX}, /* across x */
        {DIR_NZ, DIR_PX, DIR_PZ, DIR_NX}, /* across z */
    };
    return turned[turn][dir & 3];
}

/* The form a known form becomes turned, or -1 when no form is its cubes
 * turned (then it becomes a carving). Its own shape turned the same way
 * comes first, so a block with a front keeps facing the right way. */
static int plan_form_turned(int turn, int form) {
    static int16_t table[PLAN_TURNS][256];
    static int made;
    if (!made) {
        uint8_t want[CUBES_BYTES];
        for (int t = 0; t < PLAN_TURNS; t++)
            for (int f = 0; f < 256; f++) {
                table[t][f] = -1;
                if (!form_known(f)) continue;
                plan_bits_turned(t, CARVE_RES, form_cubes(f), want);
                int first = MAKE_FORM(FORM_SHAPE(f), plan_dir_turned(t, FORM_DIR(f)), f & FORM_FLIP);
                if (!memcmp(form_cubes(first), want, CUBES_BYTES)) {
                    table[t][f] = (int16_t)first;
                    continue;
                }
                for (int g = 0; g < 256 && table[t][f] < 0; g++)
                    if (form_known(g) && FORM_SHAPE(g) == FORM_SHAPE(f) && !memcmp(form_cubes(g), want, CUBES_BYTES)) table[t][f] = (int16_t)g;
                for (int g = 0; g < 256 && table[t][f] < 0; g++)
                    if (form_known(g) && !memcmp(form_cubes(g), want, CUBES_BYTES)) table[t][f] = (int16_t)g;
            }
        made = 1;
    }
    return form_known(form) ? table[turn][form] : -1;
}

/* Makes out the plan in turned (PLAN_*): its cells moved, their forms and
 * carvings turned with them. Returns 0, out empty, when it has no room. */
static int plan_turned(const Plan* in, Plan* out, int turn) {
    static uint8_t bits[CARVING_BYTES_MOST];
    int sx = turn == PLAN_TURN ? in->sz : in->sx, sz = turn == PLAN_TURN ? in->sx : in->sz;
    if (turn < 0 || turn >= PLAN_TURNS || !plan_whole(in) || !plan_begin(out, sx, in->sy, sz, in->name)) {
        plan_clear(out);
        return 0;
    }
    for (int y = 0; y < in->sy; y++)
        for (int z = 0; z < sz; z++)
            for (int x = 0; x < sx; x++) {
                int fx, fz; /* where this cell comes from */
                if (turn == PLAN_TURN) fx = z, fz = in->sz - 1 - x;
                else if (turn == PLAN_MIRROR_X) fx = in->sx - 1 - x, fz = z;
                else fx = x, fz = in->sz - 1 - z;
                const PlanRun* r = plan_at(in, fx, y, fz);
                int form = 0, carving = PLAN_NO_CARVING;
                if (r->carving != PLAN_NO_CARVING) {
                    int res = in->carving_res[r->carving];
                    plan_bits_turned(turn, res, in->bits + in->carving_at[r->carving], bits);
                    carving = plan_carving(out, res, bits);
                } else if ((form = plan_form_turned(turn, r->form)) < 0) { /* no form is it turned: its cubes are */
                    form = 0;
                    plan_bits_turned(turn, CARVE_RES, form_cubes(r->form), bits);
                    carving = plan_carving(out, CARVE_RES, bits);
                }
                if (carving < 0 || !plan_push(out, r->block, form, carving, 1)) {
                    plan_clear(out);
                    return 0;
                }
            }
    return 1;
}

/* ---- A plan as data ------------------------------------------------------ */

/* A plan as bytes: the head, its runs (8 bytes each: how many, block, form,
 * carving) and its carvings (each its resolution and cubes). */
typedef struct {
    uint32_t magic;
    uint16_t sx, sy, sz, carvings;
    uint32_t runs;
    char name[PLAN_NAME];
} PlanHead;

/* The plan as data into out (NULL: only how many bytes). Returns how many. */
static size_t plan_encode(const Plan* p, uint8_t* out) {
    size_t size = sizeof(PlanHead) + (size_t)p->run_count * 8;
    for (int k = 0; k < p->carving_count; k++) size += 1 + carving_size(p->carving_res[k]);
    if (!out) return size;
    PlanHead h = {PLAN_MAGIC, (uint16_t)p->sx, (uint16_t)p->sy, (uint16_t)p->sz, (uint16_t)p->carving_count, (uint32_t)p->run_count, {0}};
    memcpy(h.name, p->name, PLAN_NAME);
    h.name[PLAN_NAME - 1] = 0;
    memcpy(out, &h, sizeof h);
    uint8_t* at = out + sizeof h;
    for (int i = 0; i < p->run_count; i++, at += 8) {
        memcpy(at, &p->runs[i].length, 4);
        at[4] = p->runs[i].block;
        at[5] = p->runs[i].form;
        memcpy(at + 6, &p->runs[i].carving, 2);
    }
    for (int k = 0; k < p->carving_count; k++) {
        size_t n = carving_size(p->carving_res[k]);
        *at++ = p->carving_res[k];
        memcpy(at, p->bits + p->carving_at[k], n);
        at += n;
    }
    return size;
}

/* Makes p the plan these bytes are, trusting nothing in them: a size no
 * plan has, runs that do not fill it, a block, form or carving that cannot
 * be, or bytes left over make it fail. Returns 0, p empty, then. */
static int plan_decode(const uint8_t* data, size_t size, Plan* p) {
    PlanHead h;
    plan_clear(p);
    if (!data || size < sizeof h || size > PLAN_BYTES_MOST) return 0;
    memcpy(&h, data, sizeof h);
    h.name[PLAN_NAME - 1] = 0;
    if (h.magic != PLAN_MAGIC || h.carvings > PLAN_CARVINGS_MOST || !h.runs || h.runs > (size - sizeof h) / 8 ||
        !plan_begin(p, h.sx, h.sy, h.sz, h.name))
        return 0;
    const uint8_t* at = data + sizeof h;
    const uint8_t* runs = at;
    at += (size_t)h.runs * 8;
    /* The carvings first, so that the runs can be checked against them. */
    for (int k = 0; k < h.carvings; k++) {
        size_t n = at < data + size ? carving_size(*at) : 0;
        if (!n || (size_t)(data + size - at) < 1 + n || plan_carving(p, *at, at + 1) != k) { /* the same twice is not kept twice */
            plan_clear(p);
            return 0;
        }
        at += 1 + n;
    }
    int ok = at == data + size;
    for (uint32_t i = 0; ok && i < h.runs; i++) {
        uint32_t length;
        uint16_t carving;
        const uint8_t* r = runs + (size_t)i * 8;
        memcpy(&length, r, 4);
        memcpy(&carving, r + 6, 2);
        int block = r[4], form = r[5];
        ok = (block < BLOCK_TYPES || is_mod_block(block)) && form_known(form) &&
             (carving == PLAN_NO_CARVING || (carving < h.carvings && form == 0 && block != AIR)) &&
             length <= plan_cells(p) && plan_push(p, block, form, carving, length) && p->run_count == (int)i + 1;
    }
    if (!ok || !plan_whole(p)) {
        plan_clear(p);
        return 0;
    }
    return 1;
}

/* ---- Notebooks and plans put in the world ------------------------------- */

/* A player's notebook: everything they can build, kept as plans' data, each under a
 * tab (NOTEBOOK_BUILDINGS: houses and buildings; NOTEBOOK_OBJECTS: a pipe,
 * an engine) and a tag of their own, a tree written with '/' ("metal/pipe"),
 * as they like. New ones go where they are looking (cur_kind, cur_tag).
 * The one of the player of this game is their profile's (profile_book,
 * kept on the device for any world: notebook_profile_start); the others
 * are a world's (Seat.id; 0 for one who plays alone with no profile), as a
 * world of version 23 kept them. A plan's mod blocks are kept by name too
 * (names: each a block's number, its name's length and the name), so that
 * in another world they are that world's, or air. */
#define NOTEBOOK_TAG 48           /* bytes of a tag, its end included */
#define NOTEBOOK_DEPTH 4          /* a tag's levels */
#define NOTEBOOK_NAMES_MOST 1024  /* a plan's mod blocks by name, as data */
#define NOTEBOOK_PROFILE_BYTES (4 * 1024 * 1024) /* a profile's notebook, all its plans as data */
#define NOTEBOOK_FILE_MAGIC 0x31424E57u /* "WNB1" */
enum { NOTEBOOK_BUILDINGS, NOTEBOOK_OBJECTS, NOTEBOOK_KINDS };
typedef struct {
    int used;
    uint64_t owner;
    int count;
    uint8_t* plan[PLANS_EACH];
    uint32_t size[PLANS_EACH];
    uint8_t kind[PLANS_EACH];
    char tag[PLANS_EACH][NOTEBOOK_TAG];
    uint8_t* names[PLANS_EACH];
    uint16_t names_size[PLANS_EACH];
    uint8_t cur_kind;
    char cur_tag[NOTEBOOK_TAG];
} Notebook;
static Notebook notebooks[NOTEBOOKS_MOST];
/* The player's own, from their profile: kept apart from the world's (not
 * in its save, nor cleared with it), written to profile_path when it
 * changes. */
static Notebook profile_book;
static char profile_path[4096];

/* A plan put in the world by its owner, its corner at x, y, z: what it
 * still needs is what the world does not have there yet. */
typedef struct {
    uint64_t owner;
    int x, y, z;
    uint8_t* plan;
    uint32_t size;
} Placed;
static Placed placed[PLACED_MOST];
/* Counted up each time plan i is put, taken away or read again: a host
 * tells a client a placed plan anew when its count is not the one it told
 * (net.c, host_placed_trickle). Never back to a count told before. */
static uint32_t placed_turn[PLACED_MOST];

static void notebook_empty(Notebook* nb) {
    for (int i = 0; i < nb->count; i++) free(nb->plan[i]), free(nb->names[i]);
    memset(nb, 0, sizeof *nb);
}

static void reset_plans(void) {
    for (int n = 0; n < NOTEBOOKS_MOST; n++) notebook_empty(&notebooks[n]);
    for (int i = 0; i < PLACED_MOST; i++) {
        free(placed[i].plan);
        memset(&placed[i], 0, sizeof placed[i]);
        placed_turn[i]++;
    }
}

/* Owner's notebook, or NULL; a new one when [make] and there is room. */
static Notebook* notebook_of(uint64_t owner, int make) {
    if (profile_book.used && profile_book.owner == owner) return &profile_book;
    Notebook* free_one = NULL;
    for (int n = 0; n < NOTEBOOKS_MOST; n++) {
        if (notebooks[n].used && notebooks[n].owner == owner) return &notebooks[n];
        if (!notebooks[n].used && !free_one) free_one = &notebooks[n];
    }
    if (!make || !free_one) return NULL;
    free_one->used = 1;
    free_one->owner = owner;
    return free_one;
}

static size_t notebook_bytes(const Notebook* nb) {
    size_t n = 0;
    for (int i = 0; nb && i < nb->count; i++) n += nb->size[i] + nb->names_size[i];
    return n;
}
static size_t notebook_room(const Notebook* nb) { return nb == &profile_book ? NOTEBOOK_PROFILE_BYTES : NOTEBOOK_BYTES_MOST; }

/* A tag as kept: levels split by '/', each without spaces round it and
 * none empty, at most NOTEBOOK_DEPTH of them; nothing below a space. */
static void notebook_tag_clean(char* tag) {
    char out[NOTEBOOK_TAG] = {0};
    size_t n = 0;
    int depth = 0;
    const char* at = tag;
    while (*at && depth < NOTEBOOK_DEPTH) {
        const char* end = at;
        while (*end && *end != '/') end++;
        const char* a = at;
        while (a < end && (unsigned char)*a <= ' ') a++;
        const char* b = end;
        while (b > a && (unsigned char)b[-1] <= ' ') b--;
        if (b > a) {
            size_t len = (size_t)(b - a);
            if (n + (n ? 1 : 0) + len >= sizeof out) break;
            if (n) out[n++] = '/';
            for (const char* c = a; c < b; c++) out[n++] = (unsigned char)*c < ' ' ? ' ' : *c;
            depth++;
        }
        at = *end ? end + 1 : end;
    }
    out[n] = 0;
    memcpy(tag, out, sizeof out);
}

/* The profile's notebook into its file (a new one, then put in place of
 * the old): the kept folder, then each plan's tab, tag, mod names and
 * data. Nothing when the game has no profile file. */
static void notebook_profile_write(void) {
    if (!profile_path[0] || !profile_book.used) return;
    char tmp[sizeof profile_path + 8];
    snprintf(tmp, sizeof tmp, "%s.new", profile_path);
    FILE* f = fopen(tmp, "wb");
    if (!f) return;
    const Notebook* nb = &profile_book;
    uint32_t head[3] = {NOTEBOOK_FILE_MAGIC, 1, (uint32_t)nb->count};
    int ok = fwrite(head, sizeof head, 1, f) == 1 && fwrite(&nb->cur_kind, 1, 1, f) == 1 && fwrite(nb->cur_tag, NOTEBOOK_TAG, 1, f) == 1;
    for (int i = 0; ok && i < nb->count; i++)
        ok = fwrite(&nb->kind[i], 1, 1, f) == 1 && fwrite(nb->tag[i], NOTEBOOK_TAG, 1, f) == 1 &&
             fwrite(&nb->names_size[i], 2, 1, f) == 1 && (!nb->names_size[i] || fwrite(nb->names[i], nb->names_size[i], 1, f) == 1) &&
             fwrite(&nb->size[i], 4, 1, f) == 1 && fwrite(nb->plan[i], nb->size[i], 1, f) == 1;
    ok = fclose(f) == 0 && ok;
    if (!ok || rename(tmp, profile_path) != 0) {
        remove(tmp);
        printf("blocks: the notebook could not be kept in %s\n", profile_path);
    }
}

/* Owner's notebook changed: the profile's goes to its file at once; a
 * world's is saved with the world. */
static void notebook_changed(Notebook* nb) {
    if (nb == &profile_book) notebook_profile_write();
    else world_changed = 1;
}

/* Whether nb holds a plan of exactly these bytes. */
static int notebook_has(const Notebook* nb, const uint8_t* data, size_t size) {
    for (int i = 0; nb && i < nb->count; i++)
        if (nb->size[i] == size && !memcmp(nb->plan[i], data, size)) return 1;
    return 0;
}

/* The mod blocks of a plan's data by name (as Notebook.names), into a new
 * buffer; *size 0 and NULL when it has none. */
static uint8_t* notebook_names_make(const uint8_t* data, size_t size, uint16_t* names_size) {
    PlanHead h;
    *names_size = 0;
    if (size < sizeof h) return NULL;
    memcpy(&h, data, sizeof h);
    uint8_t seen[256] = {0}, out[NOTEBOOK_NAMES_MOST];
    size_t n = 0;
    for (uint32_t i = 0; i < h.runs && sizeof h + (size_t)(i + 1) * 8 <= size; i++) {
        int b = data[sizeof h + (size_t)i * 8 + 4];
        if (seen[b] || !is_mod_block(b)) continue;
        seen[b] = 1;
        size_t len = strlen(mod_things[b].name);
        if (!len || len > 255 || n + 2 + len > sizeof out) continue;
        out[n++] = (uint8_t)b;
        out[n++] = (uint8_t)len;
        memcpy(out + n, mod_things[b].name, len);
        n += len;
    }
    uint8_t* copy = n ? malloc(n) : NULL;
    if (!copy) return NULL;
    memcpy(copy, out, n);
    *names_size = (uint16_t)n;
    return copy;
}

/* Keeps data (size bytes of a plan) in nb, under kind and tag, its mod
 * blocks named by names (NULL: by this world's mods). Returns its place,
 * or -1 when the notebook is full or it does not fit. */
static int notebook_put(Notebook* nb, const uint8_t* data, size_t size, int kind, const char* tag, const uint8_t* names, uint16_t names_size) {
    if (!nb || nb->count >= PLANS_EACH || !size || size > PLAN_BYTES_MOST || notebook_bytes(nb) + size + names_size > notebook_room(nb)) return -1;
    uint8_t* copy = malloc(size);
    if (!copy) return -1;
    memcpy(copy, data, size);
    int i = nb->count;
    nb->plan[i] = copy;
    nb->size[i] = (uint32_t)size;
    nb->kind[i] = (uint8_t)(kind >= 0 && kind < NOTEBOOK_KINDS ? kind : NOTEBOOK_BUILDINGS);
    snprintf(nb->tag[i], NOTEBOOK_TAG, "%s", tag ? tag : "");
    notebook_tag_clean(nb->tag[i]);
    nb->names[i] = NULL;
    nb->names_size[i] = 0;
    if (names && names_size) {
        if ((nb->names[i] = malloc(names_size))) memcpy(nb->names[i], names, names_size), nb->names_size[i] = names_size;
    } else if (!names) {
        nb->names[i] = notebook_names_make(data, size, &nb->names_size[i]);
    }
    return nb->count++;
}

/* Keeps data (size bytes of a plan) in owner's notebook, where they are
 * looking. Returns its place, or -1 when the notebook is full or it does
 * not fit. */
static int notebook_keep(uint64_t owner, const uint8_t* data, size_t size) {
    Notebook* nb = notebook_of(owner, 1);
    if (nb && nb != &profile_book && !nb->count && (!size || size > PLAN_BYTES_MOST)) nb->used = 0; /* not made for nothing */
    int i = nb ? notebook_put(nb, data, size, nb->cur_kind, nb->cur_tag, NULL, 0) : -1;
    if (i >= 0) notebook_changed(nb);
    return i;
}

/* Keeps plan p in owner's notebook (as notebook_keep). */
static int notebook_add(uint64_t owner, const Plan* p) {
    size_t size = plan_encode(p, NULL);
    if (!plan_whole(p) || size > PLAN_BYTES_MOST) return -1;
    uint8_t* data = malloc(size);
    if (!data) return -1;
    plan_encode(p, data);
    int i = notebook_keep(owner, data, size);
    free(data);
    return i;
}

/* The mod block named name[len] in this world, or air. */
static int notebook_mod_block(const uint8_t* name, size_t len) {
    for (int t = BLOCK_TYPES; t < ITEM_BASE; t++)
        if (is_mod_block(t) && strlen(mod_things[t].name) == len && !memcmp(mod_things[t].name, name, len)) return t;
    return AIR;
}

/* Plan i of owner's notebook as data for this world (a new buffer in
 * *out, freed by the caller): its mod blocks, kept by name, made this
 * world's, or air where it has none of that name. Returns the size, or 0. */
static size_t notebook_use_bytes(uint64_t owner, int i, uint8_t** out) {
    Notebook* nb = notebook_of(owner, 0);
    *out = NULL;
    PlanHead h;
    if (!nb || i < 0 || i >= nb->count || nb->size[i] < sizeof h) return 0;
    const uint8_t* data = nb->plan[i];
    size_t size = nb->size[i];
    memcpy(&h, data, sizeof h);
    size_t runs_end = sizeof h + (size_t)h.runs * 8;
    if (runs_end > size) return 0;
    uint8_t* made = malloc(size);
    if (!made) return 0;
    memcpy(made, data, sizeof h);
    uint8_t* at = made + sizeof h;
    uint32_t runs = 0;
    for (uint32_t r = 0; r < h.runs; r++) {
        uint8_t cell[8];
        memcpy(cell, data + sizeof h + (size_t)r * 8, 8);
        if (cell[4] >= BLOCK_TYPES && nb->names_size[i]) { /* by its name, when it was kept with one */
            int block = AIR;
            for (size_t k = 0; k + 2 <= nb->names_size[i]; k += 2 + nb->names[i][k + 1]) {
                const uint8_t* e = nb->names[i] + k;
                if (k + 2 + e[1] > nb->names_size[i]) break;
                if (e[0] == cell[4]) {
                    block = notebook_mod_block(e + 2, e[1]);
                    break;
                }
            }
            cell[4] = (uint8_t)block;
            if (block == AIR) cell[5] = 0, cell[6] = cell[7] = 0xFF; /* air has no form nor carving */
        }
        if (runs && !memcmp(at - 8 + 4, cell + 4, 4)) { /* the same as the one before: one run */
            uint32_t a, b;
            memcpy(&a, at - 8, 4);
            memcpy(&b, cell, 4);
            a += b;
            memcpy(at - 8, &a, 4);
            continue;
        }
        memcpy(at, cell, 8);
        at += 8;
        runs++;
    }
    memcpy(at, data + runs_end, size - runs_end);
    at += size - runs_end;
    h.runs = runs;
    memcpy(made, &h, sizeof h);
    *out = made;
    return (size_t)(at - made);
}

/* Plan i of owner's notebook into p, for this world. Returns 0 when there
 * is none, or it makes no plan here. */
static int notebook_plan(uint64_t owner, int i, Plan* p) {
    uint8_t* data;
    size_t size = notebook_use_bytes(owner, i, &data);
    int ok = size && plan_decode(data, size, p);
    free(data);
    return ok;
}

/* Plan i of owner's notebook named anew. Returns 0 when there is none. */
static int notebook_rename(uint64_t owner, int i, const char* name) {
    Notebook* nb = notebook_of(owner, 0);
    PlanHead h;
    if (!nb || i < 0 || i >= nb->count || nb->size[i] < sizeof h) return 0;
    memcpy(&h, nb->plan[i], sizeof h);
    memset(h.name, 0, sizeof h.name);
    snprintf(h.name, sizeof h.name, "%s", name ? name : "");
    memcpy(nb->plan[i], &h, sizeof h);
    notebook_changed(nb);
    return 1;
}

/* Plan i of owner's notebook moved to tab kind, tag. */
static int notebook_move(uint64_t owner, int i, int kind, const char* tag) {
    Notebook* nb = notebook_of(owner, 0);
    if (!nb || i < 0 || i >= nb->count || kind < 0 || kind >= NOTEBOOK_KINDS) return 0;
    nb->kind[i] = (uint8_t)kind;
    snprintf(nb->tag[i], NOTEBOOK_TAG, "%s", tag ? tag : "");
    notebook_tag_clean(nb->tag[i]);
    notebook_changed(nb);
    return 1;
}

/* Where owner is looking in their notebook: what they keep next goes
 * there. Made for them if they have none yet (it is kept with the next). */
static int notebook_folder(uint64_t owner, int kind, const char* tag) {
    Notebook* nb = notebook_of(owner, 0);
    if (kind < 0 || kind >= NOTEBOOK_KINDS) return 0;
    if (!nb) nb = notebook_of(owner, 1);
    if (!nb) return 0;
    nb->cur_kind = (uint8_t)kind;
    snprintf(nb->cur_tag, NOTEBOOK_TAG, "%s", tag ? tag : "");
    notebook_tag_clean(nb->cur_tag);
    if (nb == &profile_book) notebook_profile_write();
    return 1;
}

/* Takes plan i out of owner's notebook, the later ones moving up. */
static int notebook_drop(uint64_t owner, int i) {
    Notebook* nb = notebook_of(owner, 0);
    if (!nb || i < 0 || i >= nb->count) return 0;
    free(nb->plan[i]);
    free(nb->names[i]);
    int after = nb->count - i - 1;
    memmove(&nb->plan[i], &nb->plan[i + 1], (size_t)after * sizeof nb->plan[0]);
    memmove(&nb->size[i], &nb->size[i + 1], (size_t)after * sizeof nb->size[0]);
    memmove(&nb->kind[i], &nb->kind[i + 1], (size_t)after * sizeof nb->kind[0]);
    memmove(&nb->tag[i], &nb->tag[i + 1], (size_t)after * sizeof nb->tag[0]);
    memmove(&nb->names[i], &nb->names[i + 1], (size_t)after * sizeof nb->names[0]);
    memmove(&nb->names_size[i], &nb->names_size[i + 1], (size_t)after * sizeof nb->names_size[0]);
    nb->count--;
    if (!nb->count && nb != &profile_book) nb->used = 0, nb->owner = 0;
    notebook_changed(nb);
    return 1;
}

/* The player of this game, owner, keeps their notebook in their profile,
 * the file at path ("" or NULL: none, and it is the world's as before),
 * for any world: read now, trusting nothing in it (what does not hold
 * together is left out). A world that kept a notebook for them (version 23)
 * gives its plans to this one when it is opened (plans_decode). */
static void notebook_profile_start(uint64_t owner, const char* path) {
    notebook_empty(&profile_book);
    snprintf(profile_path, sizeof profile_path, "%s", path ? path : "");
    if (!profile_path[0]) return;
    profile_book.used = 1;
    profile_book.owner = owner;
    FILE* f = fopen(profile_path, "rb");
    if (!f) return;
    uint32_t head[3];
    int ok = fread(head, sizeof head, 1, f) == 1 && head[0] == NOTEBOOK_FILE_MAGIC && head[1] == 1 && head[2] <= PLANS_EACH &&
             fread(&profile_book.cur_kind, 1, 1, f) == 1 && fread(profile_book.cur_tag, NOTEBOOK_TAG, 1, f) == 1;
    if (ok) {
        profile_book.cur_tag[NOTEBOOK_TAG - 1] = 0;
        notebook_tag_clean(profile_book.cur_tag);
        if (profile_book.cur_kind >= NOTEBOOK_KINDS) profile_book.cur_kind = NOTEBOOK_BUILDINGS;
    }
    uint8_t names[NOTEBOOK_NAMES_MOST];
    uint8_t* data = ok ? malloc(PLAN_BYTES_MOST) : NULL;
    int left_out = 0;
    for (uint32_t i = 0; ok && data && i < head[2]; i++) {
        uint8_t kind;
        char tag[NOTEBOOK_TAG];
        uint16_t names_size;
        uint32_t size;
        PlanHead h;
        ok = fread(&kind, 1, 1, f) == 1 && fread(tag, NOTEBOOK_TAG, 1, f) == 1 && fread(&names_size, 2, 1, f) == 1 &&
             names_size <= NOTEBOOK_NAMES_MOST && (!names_size || fread(names, names_size, 1, f) == 1) && fread(&size, 4, 1, f) == 1 &&
             size >= sizeof h && size <= PLAN_BYTES_MOST && fread(data, size, 1, f) == 1;
        if (!ok) break;
        tag[NOTEBOOK_TAG - 1] = 0;
        memcpy(&h, data, sizeof h);
        /* Only its head is looked at now: a plan with another world's mod
         * blocks is checked whole when it is used, in that world. */
        if (h.magic != PLAN_MAGIC || notebook_put(&profile_book, data, size, kind, tag, names_size ? names : (const uint8_t*)"", names_size) < 0)
            left_out++;
    }
    free(data);
    fclose(f);
    if (!ok || left_out) printf("blocks: the notebook in %s was read in part (%d plans)\n", profile_path, profile_book.count);
}

static size_t placed_bytes(void) {
    size_t n = 0;
    for (int i = 0; i < PLACED_MOST; i++) n += placed[i].size;
    return n;
}

/* Puts data (a plan's bytes) in the world for owner, its corner at x, y, z.
 * Returns which it is, or -1: not in the world, not a plan, not all in the
 * world, or no room for another. */
static int placed_keep(uint64_t owner, int x, int y, int z, const uint8_t* data, size_t size) {
    Plan p = {0};
    int ok = plan_decode(data, size, &p) && x >= 0 && y >= 0 && z >= 0 && x + p.sx <= WX && y + p.sy <= WY &&
             z + p.sz <= WZ && placed_bytes() + size <= PLACED_BYTES_MOST;
    plan_clear(&p);
    for (int i = 0; ok && i < PLACED_MOST; i++) {
        if (placed[i].plan) continue;
        uint8_t* copy = malloc(size);
        if (!copy) return -1;
        memcpy(copy, data, size);
        placed[i] = (Placed){owner, x, y, z, copy, (uint32_t)size};
        placed_turn[i]++;
        return i;
    }
    return -1;
}

/* Puts data as placed plan i, in place of whatever it was (a client, as
 * its host told it: net_placed_take), with the same checks as
 * placed_keep; size 0 takes it away. Returns 0 when it does not fit. */
static int placed_set(int i, uint64_t owner, int x, int y, int z, const uint8_t* data, size_t size) {
    if (i < 0 || i >= PLACED_MOST) return 0;
    free(placed[i].plan);
    memset(&placed[i], 0, sizeof placed[i]);
    placed_turn[i]++;
    if (!size) return 1;
    Plan p = {0};
    int ok = size <= PLAN_BYTES_MOST && plan_decode(data, size, &p) && x >= 0 && y >= 0 && z >= 0 && x + p.sx <= WX &&
             y + p.sy <= WY && z + p.sz <= WZ && placed_bytes() + size <= PLACED_BYTES_MOST;
    plan_clear(&p);
    uint8_t* copy = ok ? malloc(size) : NULL;
    if (!copy) return 0;
    memcpy(copy, data, size);
    placed[i] = (Placed){owner, x, y, z, copy, (uint32_t)size};
    return 1;
}

/* Puts plan p in the world for owner (as placed_keep); only in the world. */
static int plan_place(uint64_t owner, const Plan* p, int x, int y, int z) {
    if (!at_home || !plan_whole(p)) return -1;
    size_t size = plan_encode(p, NULL);
    if (size > PLAN_BYTES_MOST) return -1;
    uint8_t* data = malloc(size);
    if (!data) return -1;
    plan_encode(p, data);
    int i = placed_keep(owner, x, y, z, data, size);
    free(data);
    return i;
}

static int plan_unplace(int i) {
    if (i < 0 || i >= PLACED_MOST || !placed[i].plan) return 0;
    free(placed[i].plan);
    memset(&placed[i], 0, sizeof placed[i]);
    placed_turn[i]++;
    return 1;
}

/* How many blocks of placed plan i the world does not have yet: a block
 * the plan has (not air) where the world has another, another form or
 * other cubes. -1 when there is no such plan. */
static int plan_missing(int i) {
    static uint8_t have[CARVING_BYTES_MOST];
    Plan p = {0};
    if (i < 0 || i >= PLACED_MOST || !placed[i].plan || !at_home || !plan_decode(placed[i].plan, placed[i].size, &p)) return -1;
    const Placed* pl = &placed[i];
    int missing = 0;
    for (int r = 0; r < p.run_count; r++) {
        const PlanRun* run = &p.runs[r];
        if (run->block == AIR) continue;
        for (uint32_t c = run->start; c < run->start + run->length; c++) {
            int x = pl->x + (int)(c % (uint32_t)p.sx), z = pl->z + (int)(c / (uint32_t)p.sx % (uint32_t)p.sz),
                y = pl->y + (int)(c / ((uint32_t)p.sx * (uint32_t)p.sz));
            int res = 0, same = block_at(x, y, z) == run->block;
            if (same && run->carving != PLAN_NO_CARVING) {
                int plan_res = p.carving_res[run->carving];
                same = carving_at(x, y, z, &res, have) && res == plan_res &&
                       !memcmp(have, p.bits + p.carving_at[run->carving], carving_size(res));
            } else if (same) {
                same = !form_carved(form_at(x, y, z)) && form_at(x, y, z) == run->form;
            }
            missing += !same;
        }
    }
    plan_clear(&p);
    return missing;
}

/* ---- What residents taught --------------------------------------------- */

/* The notebook's instructions are not plans: they are what residents
 * taught the player of the crafts (society.c), read from the open world
 * and kept nowhere new. The host tells each player's seat what and by whom
 * (Seat.taught*), every second or so, and their screens show it. */
_Static_assert(TAUGHT_CRAFTS == JOB_SMITH - JOB_COOK + 1 && sizeof(((Seat*)0)->taught_at) == TAUGHT_CRAFTS * LAND_NAME,
               "the seat tells a teacher for each craft");
#define TAUGHT_EVERY 30 /* steps between two looks */

static void notebook_taught_note(int frame) {
    if (frame % TAUGHT_EVERY) return;
    uint32_t crafts = society_taught(me->id);
    me->taught = 0;
    memset(me->taught_by, 0, sizeof me->taught_by);
    memset(me->taught_at, 0, sizeof me->taught_at);
    for (int k = 0; k < TAUGHT_CRAFTS; k++) {
        if (!(crafts & 1u << (JOB_COOK + k))) continue;
        me->taught |= 1 << k;
        me->taught_by[k] = society_teacher(me->id, JOB_COOK + k, me->taught_at + k * LAND_NAME);
    }
}

/* ---- In the save ---------------------------------------------------------- */

/* Every notebook and every plan put in the world as bytes, for the save
 * (save.c, version 23), into out (NULL: only how many). Each list is its
 * count and then its entries, each plan its size and its bytes. */
static size_t plans_encode(uint8_t* out) {
    size_t n = 0;
#define PUT(src, len) do { if (out) memcpy(out + n, (src), (len)); n += (len); } while (0)
    uint32_t count = 0;
    for (int b = 0; b < NOTEBOOKS_MOST; b++) count += notebooks[b].used && notebooks[b].count;
    PUT(&count, 4);
    for (int b = 0; b < NOTEBOOKS_MOST; b++) {
        const Notebook* nb = &notebooks[b];
        if (!nb->used || !nb->count) continue;
        uint32_t plans = (uint32_t)nb->count;
        PUT(&nb->owner, 8);
        PUT(&plans, 4);
        for (int i = 0; i < nb->count; i++) {
            PUT(&nb->size[i], 4);
            PUT(nb->plan[i], nb->size[i]);
        }
    }
    count = 0;
    for (int i = 0; i < PLACED_MOST; i++) count += placed[i].plan != NULL;
    PUT(&count, 4);
    for (int i = 0; i < PLACED_MOST; i++) {
        const Placed* pl = &placed[i];
        if (!pl->plan) continue;
        int32_t at[3] = {pl->x, pl->y, pl->z};
        PUT(&pl->owner, 8);
        PUT(at, sizeof at);
        PUT(&pl->size, 4);
        PUT(pl->plan, pl->size);
    }
#undef PUT
    return n;
}

/* The bytes plans_encode made, back: what does not hold together is left
 * out, and the rest kept. Returns 0 when any of it was left out. */
static int plans_decode(const uint8_t* data, size_t size) {
    size_t at = 0;
    int whole = 1;
#define TAKE(dst, len) (size - at >= (len) ? (memcpy((dst), data + at, (len)), at += (len), 1) : 0)
    uint32_t count = 0;
    if (!data || !TAKE(&count, 4)) return data == NULL;
    for (uint32_t b = 0; b < count; b++) {
        uint64_t owner;
        uint32_t plans;
        if (!TAKE(&owner, 8) || !TAKE(&plans, 4)) return 0;
        for (uint32_t i = 0; i < plans; i++) {
            uint32_t n;
            if (!TAKE(&n, 4) || size - at < n) return 0;
            Plan p = {0};
            Notebook* mine = profile_book.used && profile_book.owner == owner ? &profile_book : NULL;
            if (!plan_decode(data + at, n, &p)) whole = 0;
            else if (mine && notebook_has(mine, data + at, n)) {} /* the profile has it already */
            else if (notebook_keep(owner, data + at, n) < 0) whole = 0;
            plan_clear(&p);
            at += n;
        }
    }
    if (!TAKE(&count, 4)) return 0;
    for (uint32_t i = 0; i < count; i++) {
        uint64_t owner;
        int32_t xyz[3];
        uint32_t n;
        if (!TAKE(&owner, 8) || !TAKE(xyz, sizeof xyz) || !TAKE(&n, 4) || size - at < n) return 0;
        if (placed_keep(owner, xyz[0], xyz[1], xyz[2], data + at, n) < 0) whole = 0;
        at += n;
    }
#undef TAKE
    return whole && at == size;
}

/* ---- The Altamar's plans: the beacon tower ------------------------------- */

/* A beacon as the Altamar built it: a round tower of concrete with a band of
 * metal every four blocks, TOWER_TALL high, its lamp in a room of glass at
 * the top with a metal deck round it and a metal roof, and a spiral stair
 * inside round a metal pillar, a block a step, up from a door with the
 * Altamar's sign over it. Where the ground is high it is lower, down to
 * TOWER_LOWEST; under that there is no room for one. Only its lamp room is
 * lit, by the beacon itself. As data, a plan like the players' (the world's
 * making puts it where a beacon stands: session B), so a ruin can one day
 * hold it too. Old worlds keep their pillars. */
#define TOWER_TALL 16
#define TOWER_LOWEST 10
#define TOWER_BOX 7 /* across x and z: the deck round the tower's five */
#define TOWER_MID (TOWER_BOX / 2)

/* The stair's cells round the pillar, from the one inside the door (+z),
 * each one step up from the one before. */
static const int8_t tower_ring[8][2] = {{0, 1}, {1, 1}, {1, 0}, {1, -1}, {0, -1}, {-1, -1}, {-1, 0}, {-1, 1}};

/* How tall a tower stands on ground at height [ground], or 0 when none
 * fits under the top of the world. */
static int tower_height(int ground) {
    int tall = WY - 2 - ground;
    if (tall > TOWER_TALL) tall = TOWER_TALL;
    return tall >= TOWER_LOWEST ? tall : 0;
}

/* Whether dx, dz (from the pillar) is the stair's cell of step k. */
static int tower_step_at(int k, int dx, int dz) { return tower_ring[k % 8][0] == dx && tower_ring[k % 8][1] == dz; }

/* The block of a tower [tall] high at x, y, z of its box (y 0 its floor,
 * on the ground), and its form. */
static int tower_cell(int tall, int x, int y, int z, int* form) {
    int dx = x - TOWER_MID, dz = z - TOWER_MID, ax = abs(dx), az = abs(dz);
    int round = ax <= 2 && az <= 2 && !(ax == 2 && az == 2), wall = round && (ax == 2 || az == 2);
    int deck_y = tall - 4, lamp_y = tall - 3;
    *form = 0;
    if (y == 0) return round ? CONCRETE : AIR;
    if (y < deck_y) {
        if (wall) {
            if (dx == 0 && dz == 2 && y <= 2) return AIR;   /* the door, facing +z */
            if (dx == 0 && dz == 2 && y == 3) return SIGN;  /* the name over it, its letters out */
            return y % 4 == 0 ? METAL : CONCRETE;
        }
        if (!round) return AIR;
        if (!dx && !dz) return METAL; /* the pillar */
        return tower_step_at(y, dx, dz) ? CONCRETE : AIR;
    }
    if (y == deck_y) { /* the lamp room's floor and the deck round it, open over the last two steps */
        if (dx * dx + dz * dz > 10) return AIR;
        if (round && !wall && (tower_step_at(deck_y - 1, dx, dz) || tower_step_at(deck_y - 2, dx, dz))) return AIR;
        return METAL;
    }
    if (y == lamp_y && !dx && !dz) return BEACON_OFF;
    if (y == lamp_y || y == lamp_y + 1) return wall ? GLASS : AIR;
    if (y == lamp_y + 2) return round ? METAL : AIR; /* the roof */
    if (y == lamp_y + 3 && !dx && !dz) return METAL; /* its tip */
    return AIR;
}

/* Makes p the plan of a tower [tall] high (TOWER_LOWEST to TOWER_TALL): a
 * box TOWER_BOX across and tall + 1 high, its beacon at the middle of its
 * box, tall - 3 over its floor. Returns 0 for a height it has no plan of. */
static int beacon_tower_plan(Plan* p, int tall) {
    if (tall < TOWER_LOWEST || tall > TOWER_TALL || !plan_begin(p, TOWER_BOX, tall + 1, TOWER_BOX, "Altamar")) return 0;
    for (int y = 0; y <= tall; y++)
        for (int z = 0; z < TOWER_BOX; z++)
            for (int x = 0; x < TOWER_BOX; x++) {
                int form, b = tower_cell(tall, x, y, z, &form);
                if (!plan_push(p, b, form, PLAN_NO_CARVING, 1)) {
                    plan_clear(p);
                    return 0;
                }
            }
    return 1;
}

/* Puts the Altamar's tower where the world's making puts a beacon
 * (beacons.c, place_beacons): its floor on the ground
 * [g] of column x, z, its beacon over the middle of it, stone under every
 * block of its floor down to firm ground (a slope, a cave or water under
 * it), and the trees round its deck cleared. Returns 0, having put nothing,
 * when no tower fits there (the ground too high, the box out of the place). */
static int plan_stamp(const Plan* p, int x0, int y0, int z0);
static int tower_put(int x, int g, int z) {
    Plan p = {0};
    int tall = tower_height(g), x0 = x - TOWER_MID, z0 = z - TOWER_MID, ok = 0;
    if (!tall || g < 1 || x0 < 0 || z0 < 0 || x0 + TOWER_BOX > WX || z0 + TOWER_BOX > WZ || !beacon_tower_plan(&p, tall)) return 0;
    clear_trees(x, z, TOWER_MID + 2);
    for (int dz = 0; dz < TOWER_BOX; dz++)
        for (int dx = 0; dx < TOWER_BOX; dx++)
            if (plan_at(&p, dx, 0, dz)->block != AIR)
                for (int y = g - 1; y > 0 && !is_solid(block_at(x0 + dx, y, z0 + dz)); y--) world_put(x0 + dx, y, z0 + dz, STONE);
    ok = plan_stamp(&p, x0, g, z0);
    plan_clear(&p);
    return ok;
}

/* Puts plan p in the place the rules act in, its box from x0, y0, z0, as
 * the world is made (world_put: no news to anyone): every cell, but the air
 * of its first layer, which leaves the ground round it as it is. Returns 0
 * when the box is not all in the place. */
static int plan_stamp(const Plan* p, int x0, int y0, int z0) {
    if (!plan_whole(p) || x0 < 0 || y0 < 0 || z0 < 0 || x0 + p->sx > WX || y0 + p->sy > WY || z0 + p->sz > WZ) return 0;
    for (int y = 0; y < p->sy; y++)
        for (int z = 0; z < p->sz; z++)
            for (int x = 0; x < p->sx; x++) {
                const PlanRun* r = plan_at(p, x, y, z);
                if (r->block == AIR && y == 0) continue;
                world_put(x0 + x, y0 + y, z0 + z, r->block);
                form_put(x0 + x, y0 + y, z0 + z, r->carving == PLAN_NO_CARVING ? r->form : 0);
            }
    return 1;
}

