/* Wardlight: things lying where a block was broken, for players who
 * turn on "blocks drop on the ground" (a personal setting, off by default:
 * then what breaking gives goes straight to the bag).
 * Part of the rules (sim.c): no drawing here.
 *
 * A drop is a small cube of what the block gave. It falls until it rests on
 * something solid, and the player walking up to it takes as much as the
 * bag has room for; the rest stays. Drops of the same thing close together
 * become one. They stay until taken (saves keep them, HPBW 12), and only in
 * the world itself: in any other dimension what breaks goes to the bag. */

#define MAX_DROPS 128
#define DROP_REACH 1.3f /* taken from this close, sideways */
#define DROP_WAIT 0.5f  /* seconds before a new drop can be taken: it is seen falling first */
typedef struct {
    float x, y, z, vy;
    float age;
    int16_t thing, n; /* n 0: a free slot */
} Drop;
static Drop drops[MAX_DROPS];

static void reset_drops(void) { memset(drops, 0, sizeof drops); }

static int drops_count(void) {
    int n = 0;
    for (int i = 0; i < MAX_DROPS; i++) n += drops[i].n > 0;
    return n;
}

/* Leaves n of thing at x, y, z (a block's middle). With no room left in the
 * list, it joins the same thing anywhere, or else goes to the bag as far as
 * it fits. */
static void drop_thing(int thing, int n, float x, float y, float z) {
    if (thing <= AIR || thing >= THING_TYPES || n <= 0) return;
    int free_slot = -1, same = -1;
    for (int i = 0; i < MAX_DROPS; i++) {
        Drop* d = &drops[i];
        if (!d->n) {
            if (free_slot < 0) free_slot = i;
            continue;
        }
        if (d->thing != thing || d->n + n > STACK) continue;
        float dx = d->x - x, dy = d->y - y, dz = d->z - z;
        if (dx * dx + dy * dy + dz * dz <= 1.5f * 1.5f) {
            d->n = (int16_t)(d->n + n);
            return;
        }
        if (same < 0) same = i;
    }
    if (free_slot >= 0) {
        drops[free_slot] = (Drop){x, y, z, 0, 0, (int16_t)thing, (int16_t)n};
    } else if (same >= 0) {
        drops[same].n = (int16_t)(drops[same].n + n);
    } else {
        give(thing, n);
        return;
    }
    world_changed = 1;
}

/* What breaking gives: on the ground where it broke, or in the bag. */
static void yield_thing(int thing, int n, int x, int y, int z) {
    if (me->drop_on_break && at_home && !creative) drop_thing(thing, n, x + 0.5f, y + 0.5f, z + 0.5f);
    else give(thing, n);
}

/* Lets drops fall. */
static void drops_fall(float dt) {
    if (!at_home) return;
    for (int i = 0; i < MAX_DROPS; i++) {
        Drop* d = &drops[i];
        if (!d->n) continue;
        d->age += dt;
        /* Inside a block (one placed on it), it rises to the top; over air,
         * it falls until it rests on something solid. */
        int bx = (int)floorf(d->x), bz = (int)floorf(d->z);
        for (int up = 0; up < WY && is_solid(block_at(bx, (int)floorf(d->y - 0.15f), bz)); up++) {
            d->y = floorf(d->y - 0.15f) + 1.15f;
            d->vy = 0;
        }
        if (d->y > 0.16f && !is_solid(block_at(bx, (int)floorf(d->y - 0.16f), bz))) {
            d->vy = fmaxf(d->vy - 20.0f * dt, -12.0f);
            d->y += d->vy * dt;
            if (is_solid(block_at(bx, (int)floorf(d->y - 0.15f), bz))) {
                d->y = floorf(d->y - 0.15f) + 1.15f;
                d->vy = 0;
            }
            if (d->y < 0.15f) d->y = 0.15f;
        }
    }
}

/* Gives the player (standing at px, py, pz: their feet) the drops they
 * reach. Returns the thing last taken (AIR: none). */
static int drops_take(float px, float py, float pz) {
    int taken = AIR;
    if (!at_home) return taken;
    for (int i = 0; i < MAX_DROPS; i++) {
        Drop* d = &drops[i];
        if (!d->n || d->age < DROP_WAIT) continue;
        float dx = d->x - px, dz = d->z - pz, dy = d->y - py;
        if (dx * dx + dz * dz > DROP_REACH * DROP_REACH || dy < -0.6f || dy > 2.2f) continue;
        int room = room_for(d->thing), got = d->n < room ? d->n : room;
        if (got <= 0) continue; /* the bag is full: it stays */
        give(d->thing, got);
        d->n = (int16_t)(d->n - got);
        taken = d->thing;
        world_changed = 1;
    }
    return taken;
}
