/* Wardlight: the Antessala, each player's own small place between portals:
 * a room moulded from the dense stone of the other
 * side, always lit, with no mist, no night and nothing that hunts. Every
 * portal will be a door of it; this part makes the place, keeps whose it
 * is, and lets only its owner build in it.
 * Part of the rules (sim.c): no drawing here. */

#define ANTE_CHUNKS 2 /* its side, in chunks: room to grow around the first room */
#define ANTE_WIDE (ANTE_CHUNKS * CHUNK)
#define ANTE_X0 12    /* where the room's inside starts, in x and z */
#define ANTE_SIDE 9   /* the room's inside */
#define ANTE_FLOOR 8  /* the floor's blocks; feet stand on ANTE_FEET */
#define ANTE_FEET (ANTE_FLOOR + 1)
#define ANTE_TOP (ANTE_FEET + 5) /* the ceiling's blocks */
#define ANTE_PROBES 8 /* other ids tried when two owners' ids meet */

/* Where the rules act is an Antessala. */
#define in_ante (this_dim->kind == DIM_ANTE)

/* An Antessala's own state, one for each dimension (cleared in dim_clear). */
typedef struct {
    int built;      /* made by ante_open (or brought back by ante_restore): the room below is its structure */
    uint64_t owner; /* the player whose it is (Seat.id) */
    int number;     /* which of the owner's: 0, the first, to ANTESSALAS_MOST - 1 */
    int spare;
} Ante;
static Ante antes_in[MAX_DIMS];
#define ante (antes_in[here_i])

static void ante_clear(int d) { memset(&antes_in[d], 0, sizeof antes_in[d]); }

/* The id of the place of [owner]'s Antessala number n, the k-th tried: an
 * owner's id (and n) folded into the ids places have, and the next ones
 * when another's folds to the same. The first's is what it always was. */
static int ante_id(uint64_t owner, int n, int k) {
    uint64_t h = (owner + (uint64_t)n * 0x632BE59BD9B4E019ull) * 0x9E3779B97F4A7C15ull;
    return (int)((h >> 33) & 0x3fffffff) + k;
}

/* Whether x, y, z is part of the structure of the Antessala the rules are
 * acting in: everything but the air of its room. Never broken, as a
 * laboratory's. */
static int ante_holds(int x, int y, int z) {
    if (!in_ante || !ante.built) return 0;
    int inside = x >= ANTE_X0 && x < ANTE_X0 + ANTE_SIDE && z >= ANTE_X0 && z < ANTE_X0 + ANTE_SIDE &&
                 y >= ANTE_FEET && y < ANTE_TOP;
    return !inside;
}

/* What the owner of an Antessala lets their friends do there (land.c,
 * played together): open its chests, build in it. */
static int ante_friend_may(uint64_t owner, uint64_t who, int build); /* land.c */

/* Whether the player the rules act for may change the block at x, y, z of
 * the Antessala the rules are acting in (anywhere else: yes): its owner,
 * or a friend of theirs whom they let build, and never its structure. */
static int ante_lets(int x, int y, int z) {
    if (!in_ante || !ante.built) return 1;
    return !ante_holds(x, y, z) && me && (me->id == ante.owner || ante_friend_may(ante.owner, me->id, 1));
}

/* Whether the player the rules act for may open a chest where the rules
 * act: in an Antessala, its owner, or a friend of theirs whom they let
 * (another visitor looks, and takes nothing); anywhere else, as land lets
 * (land.c). */
static int ante_chests_let(void) {
    return !in_ante || !ante.built || (me && (me->id == ante.owner || ante_friend_may(ante.owner, me->id, 0)));
}

/* Makes its blocks (where the rules are acting, a place just made): the
 * stone all through, the room cut out of it with a laid floor, lamps in
 * the ceiling. */
static void ante_generate(void) {
    for (int x = 0; x < WX; x++)
        for (int z = 0; z < WZ; z++)
            for (int y = 0; y < WY; y++) world_put(x, y, z, SHADE);
    for (int x = ANTE_X0; x < ANTE_X0 + ANTE_SIDE; x++)
        for (int z = ANTE_X0; z < ANTE_X0 + ANTE_SIDE; z++) {
            for (int y = ANTE_FEET; y < ANTE_TOP; y++) world_put(x, y, z, AIR);
            world_put(x, ANTE_FLOOR, z, STONE_BRICKS); /* a floor laid out, under the moulded stone */
        }
    for (int k = 0; k < 4; k++) world_put(ANTE_X0 + 2 + (k & 1) * 4, ANTE_TOP, ANTE_X0 + 2 + (k >> 1) * 4, LAMP);
}

/* What the save keeps of an Antessala of its own (a SaveKeeper, save.c),
 * its blocks aside: whose it is, and which of theirs (0 in one kept
 * before there could be more). Later games add to the end. */
typedef struct {
    uint32_t size;
    uint32_t zero;
    uint64_t owner;
    int32_t number;
    int32_t spare;
} AnteSave;

static void ante_keep(Bytes* out) {
    AnteSave as = {sizeof as, 0, ante.owner, ante.number, 0};
    bytes_put(out, &as, sizeof as);
}

static int ante_restore(Cursor* in) {
    AnteSave as;
    memset(&as, 0, sizeof as);
    uint32_t size = 0;
    if (!cursor_take(in, &size, sizeof size) || size < sizeof as || size - sizeof size > in->left) return 0;
    cursor_take(in, (uint8_t*)&as + sizeof size, sizeof as - sizeof size);
    cursor_skip(in, size - sizeof as);
    ante.built = 1;
    ante.owner = as.owner;
    ante.number = as.number >= 0 && as.number < ANTESSALAS_MOST ? as.number : 0;
    return 1;
}

static void ante_sync_doors(int d); /* its doors, one for each of the owner's portals (portals.c) */

/* The Antessala number n of [owner] as it is now: brought back from where
 * it waited, or made, with a door for each of the owner's portals that
 * leads there. Returns its dimension, or -1 when there is no room for it
 * now. */
static int ante_open_n(uint64_t owner, int n) {
    if (n < 0 || n >= ANTESSALAS_MOST) n = 0;
    for (int k = 0; k < ANTE_PROBES; k++) {
        int id = ante_id(owner, n, k), d = dim_open(DIM_ANTE, id);
        if (d >= 0) {
            if (antes_in[d].owner != owner || antes_in[d].number != n) continue; /* another's, whose id folded to this one */
            ante_sync_doors(d);
            return d;
        }
        if (waiting_find(DIM_ANTE, id)) return -1; /* there, but no room to bring it back now */
        if ((d = dim_make(DIM_ANTE, id, ANTE_CHUNKS, 1)) < 0) return -1;
        int was = act_in(d);
        ante_clear(d);
        ante_generate();
        ante.built = 1;
        ante.owner = owner;
        ante.number = n;
        count_lamps();
        mark_all_dirty();
        act_in(was);
        ante_sync_doors(d);
        return d;
    }
    return -1;
}

/* The first Antessala of [owner], where the pocket key leads. */
static int ante_open(uint64_t owner) { return ante_open_n(owner, 0); }

/* Where a player stands on arriving: the middle of the room, the k-th of
 * those who come together a step aside. */
static void ante_spot(int k, float* x, float* y, float* z) {
    static const int aside[3] = {0, 1, -1};
    *x = ANTE_X0 + ANTE_SIDE / 2 + 0.5f + (float)aside[k % 3];
    *y = ANTE_FEET;
    *z = ANTE_X0 + ANTE_SIDE / 2 + 0.5f + (float)aside[k / 3 % 3];
}

/* Player s goes into their own Antessala, from the world (where they left
 * it is where they come back to). Returns 0 when it cannot open now. */
static int ante_go_in(Seat* s) {
    if (s->dim != 0) return 0;
    int d = ante_open(s->id);
    if (d < 0) return 0;
    float x, y, z;
    ante_spot(0, &x, &y, &z);
    dim_enter(s, d, x, y, z);
    printf("blocks: into an Antessala\n");
    return 1;
}

/* Player s comes back out of an Antessala, where they went in. */
static void ante_go_out(Seat* s) {
    if (dims[s->dim].kind != DIM_ANTE) return;
    dim_leave(s);
    printf("blocks: back out of an Antessala\n");
}

/* The sky in an Antessala: none, a soft even light from the moulded stone. */
static Sky ante_sky(void) {
    Sky s;
    memset(&s, 0, sizeof s);
    s.sky[0] = 0.05f; s.sky[1] = 0.04f; s.sky[2] = 0.07f;
    s.ambient[0] = 0.78f; s.ambient[1] = 0.74f; s.ambient[2] = 0.86f;
    s.sun_dir[1] = -1;
    return s;
}

/* A player who fainted in an Antessala wakes in the middle of its room,
 * with everything: nothing there took it. */
static void ante_wake(Seat* s) {
    float x, y, z;
    ante_spot(0, &x, &y, &z);
    s->body.x = x; s->body.y = y; s->body.z = z;
    s->body.vy = 0;
}

/* Testing (WARDLIGHT_TEST_ANTE=a:b, the plan, for the first player): into
 * their Antessala at step a, a lamp put by its door a step later, and back
 * out at step b. */
static void ante_test_step(const char* plan, int step) {
    int in = 0, out = 0;
    Seat* s = &seats[0];
    if (!plan || sscanf(plan, "%d:%d", &in, &out) != 2) return;
    if (step == in && s->dim == 0) ante_go_in(s);
    if (step == in + 1 && dims[s->dim].kind == DIM_ANTE) {
        int was = act_in(s->dim);
        Seat* acting = me;
        me = s;
        if (block_may_change(ANTE_X0 + 1, ANTE_FEET, ANTE_X0 + 1)) set_block(ANTE_X0 + 1, ANTE_FEET, ANTE_X0 + 1, LAMP);
        me = acting;
        act_in(was);
    }
    if (step == out) ante_go_out(s);
}
