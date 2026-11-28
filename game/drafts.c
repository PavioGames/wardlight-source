/* Wardlight: drawing in the build mode: the tools that put a block, a line, a
 * floor or a wall; the box a player selects, with its top and its foot
 * moved a block at a time; copying it, pasting it as a ghost that follows
 * the aim, turned a quarter at a time and mirrored across x or z, forms
 * and carvings with it (plans.c); undoing and redoing; and the notebook
 * (plans.c, notebook_*): a copy kept, named, taken out to paste, thrown
 * away.
 *
 * What is drawn goes where the world is played:
 * - in creative, into the world itself, a few blocks a step (the host's
 *   DRAFT_STEP_MOST, all players together), each asking build_may;
 * - in survival, into the player's draft: a plan put in the world for them
 *   (plan_place), its ghosts what is still to build. With the tool Build
 *   (stage 4) the player builds it by hand, a block at a time from the
 *   bottom up, from the bag and the base's chests: a shape asks for the
 *   saw (the halves it cuts off come back, as the saw gives them), a
 *   carving for the chisel and longer; what another block already stands
 *   in is left (draft_fill).
 * Either way, nothing is drawn where build_may says no: outside the zone,
 * a laboratory's structure, land that is not theirs to build in.
 *
 * The finger (SharedIo build_touch_x/y, bytes 1016-1019) is where on the
 * screen the tool points, from its middle, in 1/8192 of half the screen's
 * height, up positive; the PC sends 0, 0: the middle, where the camera
 * looks. A press of place acts (puts, picks a corner), a press of break
 * takes away (in creative, the world's blocks too; in survival, only what
 * the draft has).
 *
 * What a player draws, their history and their copy are the host's, in
 * memory while the mode is open (drafting[], by seat), never in the save:
 * the draft is, as the plan it is put in the world as; the notebook is
 * (save 23). Part of the rules (sim.c): no drawing here. */

#define DRAFT_UNDO_MOST 50          /* edits undone, at the most */
#define DRAFT_CHANGES_MOST 131072   /* cells in a player's history, all its edits together */
#define DRAFT_EDIT_MOST 65536       /* cells one tool use changes, at the most */
#define DRAFT_CELLS_MOST 65536      /* cells in a player's draft */
#define DRAFT_STEP_MOST 256         /* blocks the host puts in a step, everyone's together (creative) */
#define DRAFT_REACH 192.0f          /* how far the finger reaches, in blocks */
#define DRAFT_TOUCH_UNIT 8192.0f    /* build_touch_x/y: this is half the screen's height */
#define DRAFT_NO_CARVING 0xFFFF
#define FILL_SECONDS 0.3f        /* a block put by hand (survival, the tool Build) */
#define FILL_CUT_SECONDS 0.3f    /* and more for one cut into a shape with the saw */
#define FILL_CARVE_SECONDS 1.5f  /* or for one carved with the chisel */
#define FILL_LOOK 1024           /* cells of the draft looked at a step for the next to build */

/* The tools (SharedIo.build_tool). */
enum { DRAW_BLOCK, DRAW_LINE, DRAW_FLOOR, DRAW_WALL, DRAW_SELECT, DRAW_PASTE, DRAW_TOP, DRAW_FOOT, DRAW_BUILD, DRAW_TOOLS };


/* A cell as drawn: a block, its form (form_known) or its carving in the
 * player's table. AIR: nothing (the world's air; the draft's nothing). */
typedef struct {
    uint8_t block, form;
    uint16_t carving;
} DraftCell;

/* One cell of an edit: where, what was there and what is there now. */
typedef struct {
    int32_t x, z;
    int16_t y;
    DraftCell was, now;
} DraftChange;

typedef struct {
    int on, dim;
    uint64_t owner; /* the seat's player (Seat.id) */
    int creative; /* where it draws: the world (creative) or the draft */
    int ox, oz;   /* the draft's keys count from here */
    /* The draft: cells sorted by key (y, z, x from ox, oz), each a cell. */
    uint32_t* keys;
    DraftCell* cells;
    int count, room;
    int placed; /* the plan it is put in the world as (placed[]), -1: none */
    int dirty;  /* changed since it was put there */
    Plan table; /* only its carvings: what DraftCell.carving counts in */
    /* The history: edits, each its cells from start[k] to start[k + 1]. */
    DraftChange* changes;
    int change_count, change_room;
    int start[DRAFT_UNDO_MOST + 1];
    int edits, done; /* edits kept; of them, done (the rest can be redone) */
    /* Creative: what still goes into the world, cells of the history in
     * order from queue_at to queue_end, put as now (or as was, undoing). */
    int queue_at, queue_end, queue_undo;
    Plan copy; /* the copy, to paste (copy.sx 0: none) */
    /* Survival, the tool Build: the draft's cell it looks at next, the
     * seconds the hands still take, and the last notice it gave. */
    int fill_at, fill_seen, fill_missing, fill_why; /* and since the last one built: cells looked at, still to build, why not */
    float fill_wait;
    int fill_said;
} Drafting;
static Drafting drafting[MAX_PLAYERS];
static int draft_step_left; /* blocks the host may still put this step */

static Drafting* draft_of(const Seat* s) { return &drafting[s - seats]; }

static void draft_free(Drafting* d) {
    free(d->keys);
    free(d->cells);
    free(d->changes);
    plan_clear(&d->table);
    plan_clear(&d->copy);
    memset(d, 0, sizeof *d);
    d->placed = -1;
}

static void reset_drafting(void) {
    for (int i = 0; i < MAX_PLAYERS; i++) draft_free(&drafting[i]);
}

/* The block a thing in hand is drawn as, and its form: a block as itself, a
 * half block as the lower half of its block, the cot low; AIR for what
 * is not drawn: an item, or a block that is someone's or needs its own
 * placing (water, a beacon, a portal, a chest, a Lamp-post). */
static int draft_takes(int b) {
    return b != AIR && (b < BLOCK_TYPES || is_mod_block(b)) && b != WATER && b != BEACON_OFF && b != BEACON_ON && b != PORTAL &&
           b != CHEST && b != LAMPPOST && b != SHARD_PILE && b != LAB_BENCH && b != LAB_BENCH_ON;
}
static int draft_thing(int thing, int* form) {
    *form = 0;
    if (half_block(thing)) {
        *form = MAKE_FORM(SHAPE_HALF, 0, 0);
        return half_block(thing);
    }
    if (thing == COT) *form = MAKE_FORM(SHAPE_HALF, DIR_PZ, 0);
    return draft_takes(thing) ? thing : AIR;
}

static void draft_tell(int said) {
    me->build_said = said;
    me->build_said_n++;
}

/* ---- The draft's cells ------------------------------------------------- */

static int draft_key(const Drafting* d, int x, int y, int z, uint32_t* key) {
    int rx = x - d->ox, rz = z - d->oz;
    if (rx < 0 || rz < 0 || rx >= PLAN_SIDE_MOST || rz >= PLAN_SIDE_MOST || y < 0 || y >= WY) return 0;
    *key = ((uint32_t)y * PLAN_SIDE_MOST + (uint32_t)rz) * PLAN_SIDE_MOST + (uint32_t)rx;
    return 1;
}

/* Where key is in the draft, or where it would go (*found 0). */
static int draft_find(const Drafting* d, uint32_t key, int* found) {
    int lo = 0, hi = d->count;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (d->keys[mid] < key) lo = mid + 1;
        else hi = mid;
    }
    *found = lo < d->count && d->keys[lo] == key;
    return lo;
}

static DraftCell draft_cell(const Drafting* d, int x, int y, int z) {
    uint32_t key;
    int found;
    if (!draft_key(d, x, y, z, &key)) return (DraftCell){AIR, 0, DRAFT_NO_CARVING};
    int i = draft_find(d, key, &found);
    return found ? d->cells[i] : (DraftCell){AIR, 0, DRAFT_NO_CARVING};
}

/* The draft has c at x, y, z (AIR: nothing). Returns 0 when it is full. */
static int draft_put(Drafting* d, int x, int y, int z, DraftCell c) {
    uint32_t key;
    int found;
    if (!draft_key(d, x, y, z, &key)) return 0;
    int i = draft_find(d, key, &found);
    if (c.block == AIR) {
        if (found) {
            memmove(&d->keys[i], &d->keys[i + 1], (size_t)(d->count - i - 1) * sizeof d->keys[0]);
            memmove(&d->cells[i], &d->cells[i + 1], (size_t)(d->count - i - 1) * sizeof d->cells[0]);
            d->count--;
        }
        d->dirty = 1;
        return 1;
    }
    if (found) {
        d->cells[i] = c;
        d->dirty = 1;
        return 1;
    }
    if (d->count >= DRAFT_CELLS_MOST) return 0;
    if (d->count == d->room) {
        int room = d->room ? d->room * 2 : 256;
        uint32_t* keys = realloc(d->keys, (size_t)room * sizeof *keys);
        if (!keys) return 0;
        d->keys = keys;
        DraftCell* cells = realloc(d->cells, (size_t)room * sizeof *cells);
        if (!cells) return 0;
        d->cells = cells;
        d->room = room;
    }
    memmove(&d->keys[i + 1], &d->keys[i], (size_t)(d->count - i) * sizeof d->keys[0]);
    memmove(&d->cells[i + 1], &d->cells[i], (size_t)(d->count - i) * sizeof d->cells[0]);
    d->keys[i] = key;
    d->cells[i] = c;
    d->count++;
    d->dirty = 1;
    return 1;
}

/* The world's cell at x, y, z as drawn (its carving into d's table). */
static DraftCell draft_world_cell(Drafting* d, int x, int y, int z) {
    static uint8_t bits[CARVING_BYTES_MOST];
    int b = block_at(x, y, z), res;
    DraftCell c = {(uint8_t)b, 0, DRAFT_NO_CARVING};
    if (b == AIR) return c;
    if (carving_at(x, y, z, &res, bits)) {
        int k = plan_carving(&d->table, res, bits);
        if (k >= 0) c.carving = (uint16_t)k;
    } else if (form_known(form_at(x, y, z))) {
        c.form = (uint8_t)form_at(x, y, z);
    }
    return c;
}

static int draft_same(DraftCell a, DraftCell b) {
    return a.block == b.block && (a.block == AIR || (a.form == b.form && a.carving == b.carving));
}

/* Puts c in the world at x, y, z (creative), if the mode may there. */
static void draft_world_put(Drafting* d, int x, int y, int z, DraftCell c) {
    int b = block_at(x, y, z);
    if (!build_may(x, y, z, c.block == AIR ? LAND_BREAK : LAND_BUILD) || b == WATER || (!draft_takes(b) && b != AIR)) return;
    if (b != c.block) set_block(x, y, z, c.block);
    if (c.block == AIR) return;
    if (c.carving != DRAFT_NO_CARVING && c.carving < d->table.carving_count)
        carve_block(x, y, z, d->table.carving_res[c.carving], d->table.bits + d->table.carving_at[c.carving]);
    else
        set_form(x, y, z, c.form);
    if (has_front(c.block)) set_facing(x, y, z, face_toward(me->body.yaw));
}

/* ---- The draft as a plan in the world ------------------------------------ */

/* The draft put in the world again as the player's plan (survival), when
 * it changed: the box round its cells, air between them. */
static void draft_place(Drafting* d) {
    if (!d->dirty || d->creative) return;
    d->dirty = 0;
    if (d->placed >= 0) plan_unplace(d->placed);
    d->placed = -1;
    if (!d->count || !at_home) return;
    int x0 = PLAN_SIDE_MOST, z0 = PLAN_SIDE_MOST, y0 = WY, x1 = -1, z1 = -1, y1 = -1;
    for (int i = 0; i < d->count; i++) {
        int rx = (int)(d->keys[i] % PLAN_SIDE_MOST), rz = (int)(d->keys[i] / PLAN_SIDE_MOST % PLAN_SIDE_MOST),
            y = (int)(d->keys[i] / (PLAN_SIDE_MOST * PLAN_SIDE_MOST));
        x0 = rx < x0 ? rx : x0, x1 = rx > x1 ? rx : x1;
        z0 = rz < z0 ? rz : z0, z1 = rz > z1 ? rz : z1;
        y0 = y < y0 ? y : y0, y1 = y > y1 ? y : y1;
    }
    Plan p = {0};
    int sx = x1 - x0 + 1, sy = y1 - y0 + 1, sz = z1 - z0 + 1, ok = plan_begin(&p, sx, sy, sz, "");
    uint32_t next = 0; /* the plan's next cell */
    for (int i = 0; ok && i < d->count; i++) {
        int rx = (int)(d->keys[i] % PLAN_SIDE_MOST), rz = (int)(d->keys[i] / PLAN_SIDE_MOST % PLAN_SIDE_MOST),
            y = (int)(d->keys[i] / (PLAN_SIDE_MOST * PLAN_SIDE_MOST));
        uint32_t at = ((uint32_t)(y - y0) * (uint32_t)sz + (uint32_t)(rz - z0)) * (uint32_t)sx + (uint32_t)(rx - x0);
        if (at > next) ok = plan_push(&p, AIR, 0, PLAN_NO_CARVING, at - next);
        DraftCell c = d->cells[i];
        int carving = PLAN_NO_CARVING;
        if (c.carving != DRAFT_NO_CARVING && c.carving < d->table.carving_count)
            carving = plan_carving(&p, d->table.carving_res[c.carving], d->table.bits + d->table.carving_at[c.carving]);
        ok = ok && carving != -1 && plan_push(&p, c.block, carving == PLAN_NO_CARVING ? c.form : 0, carving, 1);
        next = at + 1;
    }
    if (ok && next < plan_cells(&p)) ok = plan_push(&p, AIR, 0, PLAN_NO_CARVING, plan_cells(&p) - next);
    if (ok) d->placed = plan_place(me->id, &p, d->ox + x0, y0, d->oz + z0);
    if (d->placed < 0) draft_tell(BUILD_SAID_TOO_BIG);
    plan_clear(&p);
}

/* The draft from the player's plan put in the world inside the zone, if
 * they have one (they drew it before, and left the mode). */
static void draft_take_placed(Drafting* d, const BuildZone* zn) {
    for (int i = 0; at_home && i < PLACED_MOST; i++) {
        const Placed* pl = &placed[i];
        if (!pl->plan || pl->owner != me->id || pl->x < d->ox || pl->z < d->oz) continue;
        Plan p = {0};
        if (!plan_decode(pl->plan, pl->size, &p)) continue;
        if (!build_zone_holds(zn, pl->x + p.sx / 2.0f, pl->z + p.sz / 2.0f, 0)) { /* its middle in the zone: drawn here */
            plan_clear(&p);
            continue;
        }
        for (int r = 0; r < p.run_count; r++) {
            const PlanRun* run = &p.runs[r];
            if (run->block == AIR) continue;
            uint16_t carving = DRAFT_NO_CARVING;
            if (run->carving != PLAN_NO_CARVING) {
                int k = plan_carving(&d->table, p.carving_res[run->carving], p.bits + p.carving_at[run->carving]);
                if (k >= 0) carving = (uint16_t)k;
            }
            for (uint32_t c = run->start; c < run->start + run->length; c++)
                draft_put(d, pl->x + (int)(c % (uint32_t)p.sx), pl->y + (int)(c / ((uint32_t)p.sx * (uint32_t)p.sz)),
                          pl->z + (int)(c / (uint32_t)p.sx % (uint32_t)p.sz), (DraftCell){run->block, run->form, carving});
        }
        plan_clear(&p);
        d->placed = i;
        d->dirty = 0;
        return;
    }
}

/* ---- Edits, undoing and redoing ------------------------------------------ */

/* Whatever stands in the history past what is done goes (it cannot be
 * redone after a new edit), and the oldest edits go when there is no room. */
static void draft_edit_room(Drafting* d, int cells) {
    d->edits = d->done;
    d->change_count = d->edits ? d->start[d->edits] : 0;
    while (d->edits && (d->edits >= DRAFT_UNDO_MOST || d->change_count + cells > DRAFT_CHANGES_MOST)) {
        int gone = d->start[1];
        memmove(d->changes, d->changes + gone, (size_t)(d->change_count - gone) * sizeof d->changes[0]);
        for (int k = 0; k < d->edits; k++) d->start[k] = d->start[k + 1] - gone;
        d->edits--, d->done--;
        d->change_count -= gone;
        d->queue_at = d->queue_at > gone ? d->queue_at - gone : 0;
        d->queue_end = d->queue_end > gone ? d->queue_end - gone : 0;
    }
    d->start[d->edits] = d->change_count;
}

/* A cell of the edit being made: c to go at x, y, z, if the mode may
 * there and it changes something. Returns 0 when the edit is too big. */
static int draft_change(Drafting* d, int x, int y, int z, DraftCell c) {
    if (x < 0 || z < 0 || x >= WX || z >= WZ || y < 0 || y >= WY) return 1;
    if (!build_may(x, y, z, c.block == AIR ? LAND_BREAK : LAND_BUILD)) return 1;
    DraftCell was = d->creative ? draft_world_cell(d, x, y, z) : draft_cell(d, x, y, z);
    if (d->creative && was.block != AIR && !draft_takes(was.block)) return 1; /* water, a chest, a beacon: not the tools' */
    if (draft_same(was, c)) return 1;
    int made = d->change_count - d->start[d->edits];
    if (made >= DRAFT_EDIT_MOST || d->change_count >= DRAFT_CHANGES_MOST) return 0;
    if (d->change_count == d->change_room) {
        int room = d->change_room ? d->change_room * 2 : 1024;
        DraftChange* now = realloc(d->changes, (size_t)room * sizeof *now);
        if (!now) return 0;
        d->changes = now;
        d->change_room = room;
    }
    d->changes[d->change_count++] = (DraftChange){x, z, (int16_t)y, was, c};
    return 1;
}

/* Cells from..to of the history go where they are drawn: as now, or as
 * they were (undo). The draft takes them at once; the world (creative) a
 * few a step, from the queue. */
static void draft_apply(Drafting* d, int from, int to, int undo) {
    if (d->creative) {
        d->queue_at = from, d->queue_end = to, d->queue_undo = undo;
        return;
    }
    for (int k = undo ? to - 1 : from; undo ? k >= from : k < to; k += undo ? -1 : 1) {
        const DraftChange* c = &d->changes[k];
        draft_put(d, c->x, c->y, c->z, undo ? c->was : c->now);
    }
}

/* Closes the edit being made: it is done, or, if it changed nothing,
 * forgotten. Returns how many cells it changes. */
static int draft_edit_end(Drafting* d, int whole) {
    int from = d->start[d->edits], n = d->change_count - from;
    if (!whole) draft_tell(BUILD_SAID_TOO_BIG);
    if (!n) {
        if (whole) draft_tell(BUILD_SAID_NOTHING);
        return 0;
    }
    d->edits++, d->done++;
    d->start[d->edits] = d->change_count;
    draft_apply(d, from, d->change_count, 0);
    return n;
}

static int draft_busy(const Drafting* d) { return d->queue_at < d->queue_end; }

static void draft_undo(Drafting* d, int redo) {
    if (draft_busy(d)) {
        draft_tell(BUILD_SAID_BUSY);
        return;
    }
    if (redo ? d->done >= d->edits : d->done <= 0) return;
    int k = redo ? d->done : d->done - 1;
    draft_apply(d, d->start[k], d->start[k + 1], !redo);
    d->done += redo ? 1 : -1;
}

/* Creative: up to [left] blocks of the queue into the world. Returns how
 * many it put. */
static int draft_queue_step(Drafting* d, int left) {
    int n = 0;
    while (n < left && d->queue_at < d->queue_end) {
        DraftChange* c = d->queue_undo ? &d->changes[--d->queue_end] : &d->changes[d->queue_at++];
        draft_world_put(d, c->x, c->y, c->z, d->queue_undo ? c->was : c->now);
        n++;
    }
    return n;
}

/* ---- The shapes ------------------------------------------------------------ */

/* The cells of a tool's shape from corner a to corner b, each given to
 * draft_change as c. Returns 0 when the edit is too big. */
static int draft_shape(Drafting* d, int tool, const int* a, const int* b, DraftCell c) {
    int lo[3], hi[3];
    for (int k = 0; k < 3; k++) lo[k] = a[k] < b[k] ? a[k] : b[k], hi[k] = a[k] > b[k] ? a[k] : b[k];
    if (tool == DRAW_FLOOR) { /* flat, at the first corner's height */
        if ((long)(hi[0] - lo[0] + 1) * (hi[2] - lo[2] + 1) > DRAFT_EDIT_MOST) return 0;
        for (int z = lo[2]; z <= hi[2]; z++)
            for (int x = lo[0]; x <= hi[0]; x++)
                if (!draft_change(d, x, a[1], z, c)) return 0;
        return 1;
    }
    /* A line, or a wall: a line across x and z, from the lower corner up. */
    int dx = b[0] - a[0], dy = tool == DRAW_WALL ? 0 : b[1] - a[1], dz = b[2] - a[2];
    int n = abs(dx) > abs(dz) ? abs(dx) : abs(dz);
    n = abs(dy) > n ? abs(dy) : n;
    int y0 = tool == DRAW_WALL ? lo[1] : 0, y1 = tool == DRAW_WALL ? hi[1] : 0;
    if ((long)(n + 1) * (y1 - y0 + 1) > DRAFT_EDIT_MOST) return 0;
    for (int i = 0; i <= n; i++) {
        float t = n ? (float)i / (float)n : 0;
        int x = a[0] + (int)lroundf(dx * t), z = a[2] + (int)lroundf(dz * t), y = a[1] + (int)lroundf(dy * t);
        if (tool != DRAW_WALL) {
            if (!draft_change(d, x, y, z, c)) return 0;
            continue;
        }
        for (int yy = y0; yy <= y1; yy++)
            if (!draft_change(d, x, yy, z, c)) return 0;
    }
    return 1;
}

/* ---- Where the finger points ---------------------------------------------- */

/* The cell the finger points at (*hit) and the one before it, where a
 * block put goes (*before): along the camera's look, turned by where the
 * finger is on the screen; the draft's cells are in the way as the
 * world's blocks are. The camera may be in a block: those it starts in
 * do not stop it. Returns 0 when nothing is within reach. */
static int draft_aim(const Drafting* d, const SharedIo* io, int* hit, int* before) {
    float fov = (io->fov_degrees >= 30 && io->fov_degrees <= 120 ? (float)io->fov_degrees : 70.0f) * 3.14159265f / 180.0f;
    float t = tanf(fov / 2), tx = io->build_touch_x / DRAFT_TOUCH_UNIT * t, ty = io->build_touch_y / DRAFT_TOUCH_UNIT * t;
    float cy = cosf(me->cam_yaw), sy = sinf(me->cam_yaw), cp = cosf(me->cam_pitch), sp = sinf(me->cam_pitch);
    float f[3] = {cp * sy, sp, -cp * cy}, r[3] = {cy, 0, sy}, u[3] = {-sp * sy, cp, sp * cy}, dir[3];
    for (int k = 0; k < 3; k++) dir[k] = f[k] + r[k] * tx + u[k] * ty;
    float o[3] = {me->cam[0], me->cam[1], me->cam[2]};
    int cell[3], step[3];
    float next[3], delta[3];
    for (int k = 0; k < 3; k++) {
        cell[k] = (int)floorf(o[k]);
        step[k] = dir[k] > 0 ? 1 : -1;
        delta[k] = dir[k] != 0 ? fabsf(1.0f / dir[k]) : 1e30f;
        float edge = dir[k] > 0 ? cell[k] + 1 - o[k] : o[k] - cell[k];
        next[k] = dir[k] != 0 ? edge * delta[k] : 1e30f;
    }
    float len = sqrtf(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]), reach = DRAFT_REACH * len;
    int inside = 1, prev[3] = {cell[0], cell[1], cell[2]};
    for (float at = 0; at < reach;) {
        int y_in = cell[1] >= 0 && cell[1] < WY;
        int solid = y_in && cell[0] >= 0 && cell[2] >= 0 && cell[0] < WX && cell[2] < WZ &&
                    (is_solid(block_at(cell[0], cell[1], cell[2])) || (!d->creative && draft_cell(d, cell[0], cell[1], cell[2]).block != AIR));
        if (cell[1] < 0) solid = 1; /* the floor of the world */
        if (solid && !inside) {
            memcpy(hit, cell, sizeof cell);
            memcpy(before, prev, sizeof prev);
            return 1;
        }
        if (!solid) inside = 0;
        memcpy(prev, cell, sizeof cell);
        int k = next[0] < next[1] ? (next[0] < next[2] ? 0 : 2) : (next[1] < next[2] ? 1 : 2);
        at = next[k];
        next[k] += delta[k];
        cell[k] += step[k];
    }
    return 0;
}

/* ---- Copying and pasting ----------------------------------------------------- */

/* The selected box into the copy: the world's blocks, and in survival
 * what the draft has there over them. */
static void draft_copy(Drafting* d) {
    int sx = me->build_sel_hi[0] - me->build_sel_lo[0] + 1, sy = me->build_sel_hi[1] - me->build_sel_lo[1] + 1,
        sz = me->build_sel_hi[2] - me->build_sel_lo[2] + 1;
    if (!me->build_sel) return;
    Plan p = {0};
    int ok = (long)sx * sy * sz <= (long)PLAN_SIDE_MOST * PLAN_SIDE_MOST * 48 &&
             plan_from_world(&p, me->build_sel_lo[0], me->build_sel_lo[1], me->build_sel_lo[2], sx, sy, sz, "");
    if (ok && !d->creative && d->count) { /* the draft over the world: made again cell by cell */
        Plan q = {0};
        ok = plan_begin(&q, sx, sy, sz, "");
        for (int y = 0; ok && y < sy; y++)
            for (int z = 0; ok && z < sz; z++)
                for (int x = 0; ok && x < sx; x++) {
                    DraftCell c = draft_cell(d, me->build_sel_lo[0] + x, me->build_sel_lo[1] + y, me->build_sel_lo[2] + z);
                    int carving = PLAN_NO_CARVING, form = c.form, b = c.block;
                    if (b == AIR) {
                        const PlanRun* r = plan_at(&p, x, y, z);
                        b = r->block, form = r->form;
                        if (r->carving != PLAN_NO_CARVING) carving = plan_carving(&q, p.carving_res[r->carving], p.bits + p.carving_at[r->carving]);
                    } else if (c.carving != DRAFT_NO_CARVING && c.carving < d->table.carving_count) {
                        carving = plan_carving(&q, d->table.carving_res[c.carving], d->table.bits + d->table.carving_at[c.carving]);
                        form = 0;
                    }
                    ok = carving != -1 && plan_push(&q, draft_takes(b) ? b : AIR, form, carving, 1);
                }
        plan_clear(&p);
        p = q;
    }
    if (!ok || plan_encode(&p, NULL) > PLAN_BYTES_MOST) {
        plan_clear(&p);
        draft_tell(BUILD_SAID_TOO_BIG);
        return;
    }
    plan_clear(&d->copy);
    d->copy = p;
    draft_tell(BUILD_SAID_COPIED);
}

/* Where the copy goes when pasted: its foot on the cell before the aim,
 * its middle there across x and z. */
static void draft_ghost_at(const Drafting* d, const int* before, int* at) {
    at[0] = before[0] - d->copy.sx / 2;
    at[1] = before[1];
    at[2] = before[2] - d->copy.sz / 2;
}

/* The copy into what is drawn, its corner at [at]: its blocks (not its
 * air, which leaves what is there). */
static void draft_paste(Drafting* d, const int* at) {
    if (!d->copy.sx) {
        draft_tell(BUILD_SAID_NO_COPY);
        return;
    }
    const Plan* p = &d->copy;
    draft_edit_room(d, 0);
    int whole = 1;
    for (int r = 0; whole && r < p->run_count; r++) {
        const PlanRun* run = &p->runs[r];
        if (run->block == AIR || !draft_takes(run->block)) continue;
        uint16_t carving = DRAFT_NO_CARVING;
        if (run->carving != PLAN_NO_CARVING) {
            int k = plan_carving(&d->table, p->carving_res[run->carving], p->bits + p->carving_at[run->carving]);
            if (k < 0) continue;
            carving = (uint16_t)k;
        }
        DraftCell c = {run->block, carving == DRAFT_NO_CARVING ? run->form : 0, carving};
        for (uint32_t k = run->start; whole && k < run->start + run->length; k++)
            whole = draft_change(d, at[0] + (int)(k % (uint32_t)p->sx), at[1] + (int)(k / ((uint32_t)p->sx * (uint32_t)p->sz)),
                                 at[2] + (int)(k / (uint32_t)p->sx % (uint32_t)p->sz), c);
    }
    draft_edit_end(d, whole);
}

/* The copy turned or mirrored (PLAN_*). */
static void draft_turn(Drafting* d, int turn) {
    if (!d->copy.sx) {
        draft_tell(BUILD_SAID_NO_COPY);
        return;
    }
    Plan out = {0};
    if (!plan_turned(&d->copy, &out, turn)) {
        draft_tell(BUILD_SAID_TOO_BIG);
        return;
    }
    plan_clear(&d->copy);
    d->copy = out;
}

/* ---- The notebook (SAY_PLAN, net.c) ----------------------------------------- */

/* The copy of the player s as a plan's data, named name, into a new
 * buffer (*out, freed by the caller). Returns its size, 0: no copy, or it
 * does not fit in a plan. What a client keeps in its own notebook (net.c). */
static size_t build_copy_bytes(Seat* s, const char* name, uint8_t** out) {
    Drafting* d = draft_of(s);
    *out = NULL;
    if (!d->copy.sx || !plan_whole(&d->copy)) return 0;
    snprintf(d->copy.name, sizeof d->copy.name, "%.*s", (int)sizeof d->copy.name - 1, name ? name : "");
    size_t size = plan_encode(&d->copy, NULL);
    if (size > PLAN_BYTES_MOST || !(*out = malloc(size))) return 0;
    plan_encode(&d->copy, *out);
    return size;
}

/* A plan's data (size bytes) as the copy of s, to paste: one of their own
 * notebook's, wherever it is kept. Only in the mode; what does not decode
 * as a plan this world could hold is not taken. Returns 1 when taken. */
static int build_copy_take(Seat* s, const uint8_t* data, size_t size) {
    Plan p = {0};
    if (!s->build || !size || size > PLAN_BYTES_MOST || !plan_decode(data, size, &p)) return 0;
    Seat* was = me;
    me = s;
    Drafting* d = draft_of(s);
    plan_clear(&d->copy);
    d->copy = p;
    draft_tell(BUILD_SAID_TAKEN);
    me = was;
    return 1;
}

/* What the player says to their notebook, as text: "s<name>" keeps the
 * copy under that name, where they are looking; "n<i>:<name>" names plan
 * i; "d<i>" throws it away; "u<i>" takes it out as the copy, to paste;
 * "f<tab>:<tag>" is where they look, and keep the next ("f1:metal/pipe");
 * "m<i>:<tab>:<tag>" moves plan i there. Returns 1 when it was one. */
static int build_notebook_said(Seat* s, const char* text) {
    Seat* was = me;
    me = s;
    Drafting* d = draft_of(s);
    int i = -1, kind = -1, ok = 0;
    char name[PLAN_NAME] = {0};
    const char* colon = text ? strchr(text, ':') : NULL;
    if (text && text[0] == 's') {
        snprintf(name, sizeof name, "%.*s", (int)sizeof name - 1, text + 1);
        if (!d->copy.sx) draft_tell(BUILD_SAID_NO_COPY);
        else {
            snprintf(d->copy.name, sizeof d->copy.name, "%s", name);
            ok = notebook_add(s->id, &d->copy) >= 0;
            draft_tell(ok ? BUILD_SAID_SAVED : BUILD_SAID_FULL);
        }
    } else if (text && text[0] == 'f' && sscanf(text + 1, "%d", &kind) == 1) {
        ok = notebook_folder(s->id, kind, colon ? colon + 1 : "");
    } else if (text && text[0] == 'm' && colon && sscanf(text + 1, "%d:%d", &i, &kind) == 2) {
        const char* tag = strchr(colon + 1, ':');
        ok = notebook_move(s->id, i, kind, tag ? tag + 1 : "");
    } else if (text && text[0] == 'n' && sscanf(text + 1, "%d", &i) == 1) {
        ok = notebook_rename(s->id, i, colon ? colon + 1 : "");
    } else if (text && text[0] == 'd' && sscanf(text + 1, "%d", &i) == 1) {
        ok = notebook_drop(s->id, i);
        if (ok) draft_tell(BUILD_SAID_DROPPED);
    } else if (text && text[0] == 'u' && sscanf(text + 1, "%d", &i) == 1) {
        Plan p = {0};
        if (notebook_plan(s->id, i, &p)) {
            plan_clear(&d->copy);
            d->copy = p;
            draft_tell(BUILD_SAID_TAKEN);
            ok = 1;
        }
    }
    me = was;
    return ok;
}

/* ---- Building the draft by hand (survival, stage 4) ------------------------ */

/* Whether the world at x, y, z is what c draws: the block, and its form or
 * its carving. */
static int draft_built(const Drafting* d, int x, int y, int z, DraftCell c) {
    static uint8_t bits[CARVING_BYTES_MOST];
    int res;
    if (block_at(x, y, z) != c.block) return 0;
    int carved = carving_at(x, y, z, &res, bits);
    if (c.carving != DRAFT_NO_CARVING && c.carving < d->table.carving_count)
        return carved && res == d->table.carving_res[c.carving] &&
               !memcmp(bits, d->table.bits + d->table.carving_at[c.carving], carving_size(res));
    return !carved && form_at(x, y, z) == c.form;
}

/* The fill gives a notice once, until it has another to give. */
static void draft_fill_tell(Drafting* d, int said) {
    if (d->fill_said == said) return;
    d->fill_said = said;
    draft_tell(said);
}

/* Builds cell c at x, y, z by hand, if the player has what it takes: the
 * block (or, for a half, a half block) from the bag and the base's chests,
 * the saw for a shape and the chisel for a carving. Returns the seconds it
 * took, 0 when it was not built (*why the notice: BUILD_SAID_*), or -1
 * when another block stands there. */
static float draft_fill_cell(Drafting* d, int x, int y, int z, DraftCell c, int* why) {
    float px = me->body.x, py = me->body.y, pz = me->body.z;
    int was = block_at(x, y, z), was_form = form_at(x, y, z);
    int carving = c.carving != DRAFT_NO_CARVING && c.carving < d->table.carving_count;
    int shaped = !carving && FORM_SHAPE(c.form) != SHAPE_CUBE && half_of(c.block);
    int in_place = was == c.block && was_form == 0 && (shaped || carving); /* a whole one of it there: cut or carved where it stands */
    *why = 0;
    if (!in_place && was != AIR && was != WATER) return -1;
    if (!build_may(x, y, z, LAND_BUILD)) return -1;
    int half = shaped && !in_place && FORM_SHAPE(c.form) == SHAPE_HALF && base_count(half_of(c.block), px, py, pz) > 0;
    int thing = half ? half_of(c.block) : c.block;
    if (!in_place && base_count(thing, px, py, pz) <= 0) return *why = BUILD_SAID_LACKS, 0;
    if (carving && base_count(CHISEL, px, py, pz) <= 0) return *why = BUILD_SAID_NO_CHISEL, 0;
    if (shaped && !half && base_count(SAW, px, py, pz) <= 0) return *why = BUILD_SAID_NO_SAW, 0;
    if (!in_place) set_block(x, y, z, c.block);
    if (carving) carve_block(x, y, z, d->table.carving_res[c.carving], d->table.bits + d->table.carving_at[c.carving]);
    else set_form(x, y, z, c.form);
    for (int i = 0; i < MAX_PLAYERS; i++) /* never into someone */
        if (seat_here(&seats[i]) && collides(seats[i].body.x, seats[i].body.y, seats[i].body.z)) {
            set_block(x, y, z, was);
            set_form(x, y, z, was_form);
            return -1;
        }
    if (!in_place) take_from_base(thing, 1, px, py, pz);
    if (shaped && !half) { /* what the saw cuts off comes back, as whole halves */
        int back = 2 - form_halves(c.form);
        if (back > 0) yield_thing(half_of(c.block), back, x, y, z);
    }
    play_at(SND_PLACE, &me->body, x + 0.5f, y + 0.5f, z + 0.5f, 1.0f);
    scripts_block("on_place", x, y, z, c.block);
    return FILL_SECONDS + (carving ? FILL_CARVE_SECONDS : shaped && !half ? FILL_CUT_SECONDS : 0);
}

/* The tool Build, each step: the hands build the next cell of the draft
 * still to build, from the bottom up, as fast as hands do; when nothing is
 * left, or nothing more can be built, the player is told so once. */
static void draft_fill(Drafting* d, float dt) {
    if (d->creative || !d->count) return;
    if (d->fill_wait > 0 && (d->fill_wait -= dt) > 0) return;
    d->fill_wait = 0;
    for (int looked = 0; looked < FILL_LOOK && looked < d->count; looked++) {
        if (d->fill_at >= d->count) d->fill_at = 0;
        int i = d->fill_at;
        int rx = (int)(d->keys[i] % PLAN_SIDE_MOST), rz = (int)(d->keys[i] / PLAN_SIDE_MOST % PLAN_SIDE_MOST),
            y = (int)(d->keys[i] / (PLAN_SIDE_MOST * PLAN_SIDE_MOST)), x = d->ox + rx, z = d->oz + rz;
        DraftCell c = d->cells[i];
        if (c.block != AIR && !draft_built(d, x, y, z, c)) {
            int said;
            float took = draft_fill_cell(d, x, y, z, c, &said);
            if (took > 0) { /* built: this one is looked at again next, and the count starts over */
                d->fill_wait = took;
                d->fill_said = d->fill_seen = d->fill_missing = d->fill_why = 0;
                return;
            }
            d->fill_missing++;
            if (!d->fill_why) d->fill_why = said ? said : BUILD_SAID_IN_WAY;
        }
        d->fill_at++;
        if (++d->fill_seen >= d->count) { /* all of it looked at, nothing built: say why */
            draft_fill_tell(d, d->fill_missing ? d->fill_why : BUILD_SAID_BUILT);
            d->fill_seen = d->fill_missing = d->fill_why = 0;
        }
    }
}

/* ---- Each step ----------------------------------------------------------------- */

/* Opening the mode: what the player draws starts from their plan put in
 * the world here, if any. */
static void draft_open(const BuildZone* zn) {
    Drafting* d = draft_of(me);
    draft_free(d);
    d->on = 1;
    d->owner = me->id;
    d->dim = me->dim;
    d->creative = creative;
    d->ox = (int)floorf(zn->kind == ZONE_ROUND ? zn->cx - zn->r : zn->x0);
    d->oz = (int)floorf(zn->kind == ZONE_ROUND ? zn->cz - zn->r : zn->z0);
    if (!d->creative) draft_take_placed(d, zn);
    me->build_corner_set = me->build_sel = me->build_ghost = 0;
}

/* Closing it: the creative queue goes up whole, the draft stays in the
 * world as the plan it is, and the rest is let go of. */
static void draft_close(void) {
    Drafting* d = draft_of(me);
    if (!d->on) return;
    while (draft_busy(d)) draft_queue_step(d, DRAFT_STEP_MOST);
    draft_place(d);
    draft_free(d);
    me->build_corner_set = me->build_sel = me->build_ghost = 0;
    me->build_undos = me->build_redos = me->build_busy = 0;
    memset(me->build_copy_size, 0, sizeof me->build_copy_size);
}

/* The tools, for the player the rules act for, in the mode: [pressed] the
 * asks that came this step (BUILD_ASK_*), acts and takes the presses of
 * place and break. */
static void draft_step(SharedIo* io, int pressed, int acts, int takes, float dt) {
    Drafting* d = draft_of(me);
    if (!d->on || d->owner != me->id) {
        BuildZone zn = build_zone_of(me);
        draft_open(&zn);
    }
    int tool = io->build_tool < DRAW_TOOLS ? io->build_tool : DRAW_BLOCK;
    if (tool != me->build_tool_now) me->build_corner_set = 0; /* another tool: the corner it had goes */
    me->build_tool_now = tool;
    int hit[3], before[3];
    me->build_aim_ok = draft_aim(d, io, hit, before);
    if (me->build_aim_ok) memcpy(me->build_aim, before, sizeof before), memcpy(me->build_hit, hit, sizeof hit);
    me->build_ghost = tool == DRAW_PASTE && d->copy.sx && me->build_aim_ok;
    if (me->build_ghost) {
        draft_ghost_at(d, before, me->build_ghost_at);
        me->build_ghost_size[0] = d->copy.sx, me->build_ghost_size[1] = d->copy.sy, me->build_ghost_size[2] = d->copy.sz;
    }
    if (pressed & BUILD_ASK_UNDO) draft_undo(d, 0);
    if (pressed & BUILD_ASK_REDO) draft_undo(d, 1);
    if (pressed & BUILD_ASK_CANCEL) me->build_corner_set = 0, me->build_sel = 0;
    if ((pressed & BUILD_ASK_CONFIRM) && me->build_sel) draft_copy(d);
    if (pressed & BUILD_ASK_TURN) draft_turn(d, PLAN_TURN);
    if (pressed & BUILD_ASK_MIRROR_X) draft_turn(d, PLAN_MIRROR_X);
    if (pressed & BUILD_ASK_MIRROR_Z) draft_turn(d, PLAN_MIRROR_Z);
    for (int n = 0; n < acts + takes; n++) {
        int take = n >= acts;
        if (d->creative && draft_busy(d) && tool != DRAW_SELECT && tool != DRAW_TOP && tool != DRAW_FOOT) { /* the last edit is still going up */
            draft_tell(BUILD_SAID_BUSY);
            continue;
        }
        if (tool == DRAW_BUILD) continue; /* it builds by itself, each step */
        if (tool == DRAW_TOP || tool == DRAW_FOOT) { /* the box's handles: a block up (place) or down (break) */
            if (!me->build_sel) continue;
            int* y = tool == DRAW_TOP ? &me->build_sel_hi[1] : &me->build_sel_lo[1];
            int to = *y + (take ? -1 : 1);
            if (to >= 0 && to < WY && (tool == DRAW_TOP ? to >= me->build_sel_lo[1] : to <= me->build_sel_hi[1])) *y = to;
            continue;
        }
        if (!me->build_aim_ok) continue;
        if (tool == DRAW_PASTE) {
            if (!take && !land_lets_paste(me)) draft_tell(BUILD_SAID_NO_PASTE);
            else if (!take) draft_paste(d, me->build_ghost_at);
            continue;
        }
        const int* cell = take || tool == DRAW_SELECT ? hit : before;
        if (tool == DRAW_SELECT) {
            if (take) {
                me->build_sel = me->build_corner_set = 0;
                continue;
            }
            if (!me->build_corner_set) {
                memcpy(me->build_corner, cell, sizeof me->build_corner);
                me->build_corner_set = 1;
                continue;
            }
            for (int k = 0; k < 3; k++) {
                me->build_sel_lo[k] = me->build_corner[k] < cell[k] ? me->build_corner[k] : cell[k];
                me->build_sel_hi[k] = me->build_corner[k] > cell[k] ? me->build_corner[k] : cell[k];
            }
            me->build_sel = 1;
            me->build_corner_set = 0;
            continue;
        }
        DraftCell c = {AIR, 0, DRAFT_NO_CARVING};
        if (!take) {
            int form, thing = io->selected >= 0 && io->selected < PALETTE_SIZE ? palette[io->selected] : AIR;
            int b = draft_thing(thing, &form);
            if (b == AIR) {
                draft_tell(BUILD_SAID_NOT_BLOCK);
                continue;
            }
            c = (DraftCell){(uint8_t)b, (uint8_t)form, DRAFT_NO_CARVING};
        }
        if (tool == DRAW_BLOCK) {
            draft_edit_room(d, 1);
            draft_edit_end(d, draft_change(d, cell[0], cell[1], cell[2], c));
            continue;
        }
        if (!me->build_corner_set) { /* a line, a floor or a wall: its first corner, then its last */
            memcpy(me->build_corner, cell, sizeof me->build_corner);
            me->build_corner_set = 1;
            continue;
        }
        me->build_corner_set = 0;
        draft_edit_room(d, 0);
        draft_edit_end(d, draft_shape(d, tool, me->build_corner, cell, c));
    }
    if (d->creative && draft_busy(d)) draft_step_left -= draft_queue_step(d, draft_step_left);
    if (tool == DRAW_BUILD) draft_fill(d, dt);
    else d->fill_said = 0;
    draft_place(d);
    me->build_undos = d->done;
    me->build_copy_size[0] = d->copy.sx, me->build_copy_size[1] = d->copy.sy, me->build_copy_size[2] = d->copy.sz;
    me->build_redos = d->edits - d->done;
    me->build_busy = draft_busy(d);
}

/* A new step: the host's blocks for it, everyone's together. */
static void drafting_step_begin(void) {
    draft_step_left = DRAFT_STEP_MOST;
    for (int i = 0; i < MAX_PLAYERS; i++) /* a player gone with the mode open: what they drew stays as the plan it is */
        if (drafting[i].on && (!seats[i].used || !seats[i].build || seats[i].id != drafting[i].owner)) draft_free(&drafting[i]);
}
