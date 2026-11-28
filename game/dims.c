/* Wardlight: dimensions made, entered and left, and put away while nobody
 * is in them (the places themselves are in world.c).
 * Part of the rules (sim.c): no drawing here.
 *
 * For whoever adds a place of a new kind (a lab, say):
 *
 *   int d = dim_open(DIM_LAB, n);              lab n, as it was left (in this game or a saved one)
 *   if (d < 0) {
 *       d = dim_make(DIM_LAB, n, 6, 1);        never made: a place of 6 x 6 chunks, all air, made to stay
 *       int was = act_in(d);                   the rules act there now...
 *       ...world_put its blocks, place its chests, count_lamps()...
 *       act_in(was);                           ...and back where they were
 *   }
 *   dim_enter(seat, d, x, y, z);               the player stands there, alone or with others
 *   ...
 *   dim_leave(seat);                           back in the world, where they left it
 *
 * While a player's step runs, here_i is their dimension, so block_at,
 * set_block, chests, creatures and the rest are that place's. A step for
 * the place itself (step_world, step_night_world) runs once for each
 * dimension someone is in. What a new kind keeps of its own goes in an
 * array of MAX_DIMS, like creatures_in (creatures.c), cleared in
 * dim_clear below. For the save to keep it too, the kind gives a
 * SaveKeeper (save.c) when the game starts:
 *
 *   static void lab_keep(Bytes* out) { bytes_put(out, &labs_in[here_i], sizeof labs_in[0]); }
 *   static int lab_restore(Cursor* in) { return cursor_take(in, &labs_in[here_i], sizeof labs_in[0]); }
 *   save_keepers[DIM_LAB] = (SaveKeeper){lab_keep, lab_restore};
 *
 * Both run with the rules acting in the place. Its blocks, turned blocks
 * and chests are kept without the kind doing anything.
 *
 * A place nobody is in leaves memory at the end of the step (dims_tidy):
 * one made with keep goes to wait as the bytes a save keeps it in (its
 * blocks, turned blocks and chests, and what its kind keeps through a
 * SaveKeeper, save.c), and dim_open brings it back; one without is gone,
 * and made again the next time (the other side). The world itself stays,
 * with its blocks put away until something touches them.
 *
 * The save keeps the world and the places made to stay, and a player who
 * is elsewhere where they left the world: whoever loads a game is in the
 * world. */

static int dims_born; /* places made so far */

/* How many places may be open at once, the world among them. A phone keeps
 * to the 9 it always had (it holds them under memory.c's ceiling); a PC or
 * a dedicated server has room for every player to be off on their own at
 * once, as in a server's big events. Each slot a place opens in costs about
 * 61 KB more of the game's own (its Dim, creatures and chests), and its
 * blocks what they take. */
#ifdef __ANDROID__
#define DIMS_MOST 9
#else
#define DIMS_MOST MAX_DIMS
#endif
static int dims_most = DIMS_MOST;
static void lab_clear(int d); /* a laboratory's own state (lab.c) */
static void ante_clear(int d); /* an Antessala's (antessala.c) */

/* What a dimension has of its own, as a place just made has it: nothing. */
static void dim_clear(int d) {
    Dim* m = &dims[d];
    dim_free_blocks(m);
    free(m->own);
    m->own = NULL;
    m->own_size = 0;
    FOR_SLOTS(m, ci, cj, s) { /* nothing of what it was is marked either */
        (void)ci, (void)cj;
        s->dirty = s->news = 0;
        s->lamps = 0;
    }
    memset(&beacons_in[d], 0, sizeof beacons_in[d]);
    int was = here_i;
    here_i = d;
    for (int k = 0; k < BEACONS; k++) beacon_y[k] = -1;
    here_i = was;
    memset(&notes_in[d], 0, sizeof notes_in[d]);
    memset(&creatures_in[d], 0, sizeof creatures_in[d]);
    memset(chests_in[d], 0, sizeof chests_in[d]);
    lab_clear(d);
    ante_clear(d);
    laws_clear(d); /* its heat (laws.c) */
}

/* The dimension of [kind] and [id] in memory, or -1. */
static int dim_find(int kind, int id) {
    for (int d = 0; d < MAX_DIMS; d++)
        if (dims[d].used && dims[d].kind == kind && dims[d].id == id) return d;
    return -1;
}

/* A new place of [kind], [chunks] a side: all air, with nothing in it and
 * nobody. keep: what becomes of it while nobody is in it (see above).
 * Returns its number, or -1 when there is no room for another or the side
 * is not one a place can have (1 to the world's own). */
static int dim_make(int kind, int id, int chunks, int keep) {
    /* No larger than the world: whoever shows a place has meshes for the world's side. */
    if (chunks < 1 || chunks > dims[0].chunks || kind <= DIM_WORLD || kind >= DIM_KINDS) return -1;
    /* A new place made to stay, when the save already keeps all it can. */
    if (keep && !waiting_find(kind, id) && places_kept() >= MAX_WAITING) return -1;
    for (int d = 1; d < dims_most && d < MAX_DIMS; d++) {
        if (dims[d].used) continue;
        dim_clear(d);
        dims[d].used = 1;
        dims[d].kind = kind;
        dims[d].id = id;
        dims[d].keep = keep;
        dims[d].chunks = chunks;
        dims[d].height = WY_BEFORE_28; /* the places made by the game's own plans: as high as they ever were */
        dims[d].sea = SEA_BEFORE_GEOGRAPHY;
        dims[d].born = ++dims_born;
        dims[d].woken = 0;
        return d;
    }
    return -1;
}

/* The rules act in dimension d from now on. Returns the one they acted in. */
static int act_in(int d) {
    int was = here_i;
    here_i = d;
    return was;
}

/* The rules act for player s, where they are. */
static void act_for(Seat* s) {
    me = s;
    here_i = s->dim;
}

/* Player s stands at x, y, z in dimension d from now on. Leaving the world,
 * where they were in it is kept for the way back (dim_leave). What held
 * them lets go, and what they had open closes. */
static void dim_enter(Seat* s, int d, float x, float y, float z) {
    if (d < 0 || d >= MAX_DIMS || !dims[d].used) return;
    if (s->grab_by >= 0) night_of(s->dim)[s->grab_by].hunting = 0;
    s->grab_by = -1;
    s->grab_time = 0;
    s->chest_open = -1;
    s->dig_x = s->dig_y = s->dig_z = -1;
    if (s->dim == 0 && d != 0) { s->home_x = s->body.x; s->home_y = s->body.y; s->home_z = s->body.z; }
    s->dim = d;
    s->body.x = x; s->body.y = y; s->body.z = z;
    s->body.vy = 0;
    s->pick_x = x;
    s->pick_z = z;
    if (me == s) here_i = d;
}

/* Player s is back in the world, where they left it. */
static void dim_leave(Seat* s) {
    if (s->dim != 0) dim_enter(s, 0, s->home_x, s->home_y, s->home_z);
}

/* The place in slot d is gone (nobody may be in it). */
static void dim_drop(int d) {
    if (d <= 0 || d >= MAX_DIMS || !dims[d].used) return; /* a slot never used is never written */
    if (dims[d].kind == DIM_OTHER) hide_here = 0; /* the hideout went with it */
    dim_clear(d);
    dims[d].used = 0;
}

/* The place in slot d, made to stay, goes to wait as the bytes a save keeps
 * it in (save.c), and its slot is free. Returns 0, leaving it where it is,
 * when there is no room or no memory for that. */
static int dim_shelve(int d) {
    Waiting* w = waiting_find(dims[d].kind, dims[d].id);
    for (int i = 0; i < MAX_WAITING && !w; i++)
        if (!waiting[i].used) w = &waiting[i];
    if (!w) return 0;
    Bytes made = {NULL, 0, 0, 0};
    place_pack(d, &made);
    if (made.failed || made.size > SAVE_PLACE_MAX) {
        free(made.data);
        return 0;
    }
    free(w->data);
    *w = (Waiting){1, dims[d].kind, dims[d].id, dims[d].chunks, made.data, made.size};
    dim_drop(d);
    return 1;
}

/* The place of [kind] and [id] made earlier with keep: the dimension it
 * is in, brought back from where it waited if nobody was in it (in this
 * game, or in the save the world was loaded from). Returns -1 when no such
 * place was ever made (then dim_make makes it), or there is no room for it
 * now. */
static int dim_open(int kind, int id) {
    int d = dim_find(kind, id);
    Waiting* w = d < 0 ? waiting_find(kind, id) : NULL;
    if (!w) return d;
    d = dim_make(kind, id, w->chunks, 1);
    if (d < 0) return -1;
    if (!place_unpack(d, w->data, w->size)) {
        dim_drop(d);
        return -1;
    }
    int was = act_in(d);
    count_lamps();
    mark_all_dirty();
    act_in(was);
    free(w->data);
    memset(w, 0, sizeof *w);
    return d;
}

/* What nobody is in leaves memory: see the top of this file. */
static void dims_tidy(void) {
    for (int d = 0; d < MAX_DIMS; d++) {
        if (!dims[d].used || seats_in(d)) continue;
        if (!dims[d].keep) dim_drop(d);
        else if (d == 0 || !dim_shelve(d)) dim_pack(&dims[d]);
    }
}

/* The bytes the blocks of every dimension take in memory now, with the
 * places that wait. */
static size_t dims_bytes(void) {
    size_t n = 0;
    for (int d = 0; d < MAX_DIMS; d++)
        if (dims[d].used) n += dim_block_bytes(&dims[d]);
    for (int i = 0; i < MAX_WAITING; i++)
        if (waiting[i].used) n += waiting[i].size;
    return n;
}

/* A new game starts: only the world is left, and the rules act in it. */
static void dims_reset(void) {
    for (int d = 1; d < MAX_DIMS; d++) dim_drop(d);
    waiting_clear();
    for (int i = 0; i < MAX_PLAYERS; i++) seats[i].dim = 0;
    here_i = 0;
    laws_reset(); /* the world's heat too (laws.c) */
}
