/* Wardlight: chests, and the base they make.
 * Part of the rules (sim.c): no drawing here. */

/* ---- Chests ----------------------------------------------------------- */

/* A chest keeps up to CHEST_KINDS different things, STACK of each, so no
 * chest is endless and its screen stays readable. The chests within
 * BASE_REACH of the player are their base: recipes take what they need
 * from those chests and the bag (which first is a setting), so the player
 * need not fetch everything by hand; building places only from the bag. Using place on a chest opens it; a chest is broken only empty.
 * The save keeps them (version 10). */
#define CHEST_KINDS 40
#define MAX_CHESTS 64
#define BASE_REACH 16.0f
typedef struct {
    int16_t x, y, z, used;
    uint16_t count[THING_TYPES];
} Chest;
static Chest chests_in[MAX_DIMS][MAX_CHESTS]; /* each dimension's own */
#define chests (chests_in[here_i])
enum { CHEST_SAID_NOT_EMPTY = 1, CHEST_SAID_NO_ROOM, CHEST_SAID_TOO_MANY };

static int chest_at(int x, int y, int z) {
    for (int i = 0; i < MAX_CHESTS; i++)
        if (chests[i].used && chests[i].x == x && chests[i].y == y && chests[i].z == z) return i;
    return -1;
}

/* The chest at x, y, z, made if the block is there and it has no record
 * yet (a world from before chests were kept); -1 if none can be. */
static int chest_for(int x, int y, int z) {
    int i = chest_at(x, y, z);
    if (i >= 0 || block_at(x, y, z) != CHEST) return i;
    for (i = 0; i < MAX_CHESTS; i++)
        if (!chests[i].used) {
            memset(&chests[i], 0, sizeof chests[i]);
            chests[i].x = (int16_t)x;
            chests[i].y = (int16_t)y;
            chests[i].z = (int16_t)z;
            chests[i].used = 1;
            return i;
        }
    return -1;
}

static int chest_kinds(const Chest* c) {
    int n = 0;
    for (int t = 1; t < THING_TYPES; t++) n += c->count[t] > 0;
    return n;
}

static int chest_empty(const Chest* c) { return chest_kinds(c) == 0; }

static int chest_room(const Chest* c, int thing) {
    if (thing <= AIR || thing >= THING_TYPES) return 0;
    if (!c->count[thing] && chest_kinds(c) >= CHEST_KINDS) return 0;
    return c->count[thing] >= STACK ? 0 : STACK - c->count[thing];
}

static int in_base(const Chest* c, float px, float py, float pz) {
    float dx = c->x + 0.5f - px, dy = c->y + 0.5f - py, dz = c->z + 0.5f - pz;
    return c->used && dx * dx + dz * dz <= BASE_REACH * BASE_REACH && fabsf(dy) <= BASE_REACH / 2;
}

/* How many of thing the player can use where they stand: the bag and the base. */
static int base_count(int thing, float px, float py, float pz) {
    if (thing <= AIR || thing >= THING_TYPES) return 0;
    int n = me->inventory[thing];
    for (int i = 0; i < MAX_CHESTS; i++)
        if (in_base(&chests[i], px, py, pz)) n += chests[i].count[thing];
    return n;
}

/* The chests of the base where the player stands (their numbers in out),
 * and how many: base_count for many things at once, the chests looked for
 * once instead of for each thing. */
static int base_chests(float px, float py, float pz, int out[MAX_CHESTS]) {
    int n = 0;
    for (int i = 0; i < MAX_CHESTS; i++)
        if (in_base(&chests[i], px, py, pz)) out[n++] = i;
    return n;
}

/* base_count, with the chests base_chests found. */
static int base_count_in(int thing, const int* in, int count) {
    if (thing <= AIR || thing >= THING_TYPES) return 0;
    int n = me->inventory[thing];
    for (int k = 0; k < count; k++) n += chests[in[k]].count[thing];
    return n;
}

/* Where recipes take from first: the base's chests (the default, so what
 * is carried stays for building and the road) or the bag. A personal
 * setting, from the app every step. Nothing taken from a chest passes
 * through the bag. */

/* Takes n of thing from the bag and the base's chests, in the order the
 * setting says; returns how many it found. */
static int take_from_base(int thing, int n, float px, float py, float pz) {
    int got = 0;
    for (int pass = 0; pass < 2 && got < n; pass++) {
        if ((pass == 0) == (me->craft_bag_first != 0)) { /* the bag */
            int k = me->inventory[thing] < n - got ? me->inventory[thing] : n - got;
            me->inventory[thing] = (uint16_t)(me->inventory[thing] - k);
            got += k;
            continue;
        }
        for (int i = 0; i < MAX_CHESTS && got < n; i++) {
            if (!in_base(&chests[i], px, py, pz)) continue;
            int k = chests[i].count[thing] < n - got ? chests[i].count[thing] : n - got;
            chests[i].count[thing] = (uint16_t)(chests[i].count[thing] - k);
            got += k;
        }
    }
    if (got) world_changed = 1;
    return got;
}

/* Moves up to n of thing between the bag and chest i: into the chest when
 * n > 0, out when n < 0, as far as there is some and there is room.
 * Returns how many moved. */
static int chest_move(int i, int thing, int n) {
    if (i < 0 || i >= MAX_CHESTS || !chests[i].used || thing <= AIR || thing >= THING_TYPES || n == 0) return 0;
    Chest* c = &chests[i];
    int moved;
    if (n > 0) {
        int room = chest_room(c, thing);
        moved = n < me->inventory[thing] ? n : me->inventory[thing];
        if (moved > room) moved = room;
        if (moved < n && moved < me->inventory[thing]) { me->chest_said = CHEST_SAID_NO_ROOM; me->chest_events++; }
        me->inventory[thing] = (uint16_t)(me->inventory[thing] - moved);
        c->count[thing] = (uint16_t)(c->count[thing] + moved);
    } else {
        int want = -n < c->count[thing] ? -n : c->count[thing];
        moved = want < room_for(thing) ? want : room_for(thing);
        if (moved < want) me->bag_full_events++;
        c->count[thing] = (uint16_t)(c->count[thing] - moved);
        me->inventory[thing] = (uint16_t)(me->inventory[thing] + moved);
    }
    if (moved) world_changed = 1;
    return moved;
}

/* A chest block was placed: keep it. Returns 0 if there is no room for
 * another (the block should not stay). */
static int chest_placed(int x, int y, int z) {
    if (chest_for(x, y, z) >= 0) return 1;
    me->chest_said = CHEST_SAID_TOO_MANY;
    me->chest_events++;
    return 0;
}

/* Whether the chest at x, y, z may be broken (it must be empty), saying why not. */
static int chest_can_break(int x, int y, int z) {
    int i = chest_at(x, y, z);
    if (i < 0 || chest_empty(&chests[i])) return 1;
    me->chest_said = CHEST_SAID_NOT_EMPTY;
    me->chest_events++;
    return 0;
}

static void chest_broken(int x, int y, int z) {
    int i = chest_at(x, y, z);
    if (i >= 0) chests[i].used = 0;
}

static void reset_chests(void) { memset(chests, 0, sizeof chests); }
