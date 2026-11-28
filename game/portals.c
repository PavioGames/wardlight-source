/* Wardlight: the players' portals. A portal is a block
 * a player builds in the world from portal pieces; it is theirs. Through it
 * they (and whoever it lets) step into their Antessala, where each of their
 * portals is a door back out to it. A portal with a destination (another of
 * the owner's portals, by name) takes whoever goes through it straight
 * there; inside the Antessala the doors only ever lead out to their own
 * portal. Portals are the world's: their list is kept with the world's rest
 * in the save (version 20), and a host sends it to whoever plays.
 * Part of the rules (sim.c): no drawing here. */

/* The list (Portal, MAX_PORTALS and the rest) is in save.c, which keeps it. */

/* What happened at a portal, for the player's screen (Seat.portal_said). */
enum { PORTAL_SAID_NONE, PORTAL_SAID_OPENED, PORTAL_SAID_NO_TARGET, PORTAL_SAID_NOT_ALLOWED, PORTAL_SAID_TOO_MANY,
       PORTAL_SAID_ONLY_WORLD, PORTAL_SAID_WENT,
       PORTAL_SAID_KEY_HERE,   /* the pocket key does not open here (a laboratory, the other side, an Antessala: key.c) */
       PORTAL_SAID_KEY_MIST,   /* nor in the dense mist */
       PORTAL_SAID_KEY_BROKEN, /* it was stopped: a move, a blow */
       PORTAL_SAID_BEACON_GREW,   /* a beacon grew (wards.c): index = how far it now reaches, in blocks */
       PORTAL_SAID_BEACON_PEOPLE, /* it needs more people living there: index = have * 8 + needs */
       PORTAL_SAID_BEACON_OFFER,  /* it needs its offering: index = how many * 64 + the thing's palette place */
       PORTAL_SAID_BEACON_TOP,    /* it has grown all it can */
       PORTAL_SAID_HOME,          /* lay down on a cot (lab.c, Living there): index = where they wake now, LIVES_* */
       PORTAL_SAID_ANTE_KEY,      /* the Antessala key used (land.c): index = how many they have now; 0, they had all */
       PORTAL_SAIDS };            /* at most 16: the screen gets four bits */

/* The pocket key's door in an Antessala (key.c): one place more after the
 * portals' doors, in the middle of the north wall, its edge pale grey. */
#define ANTE_KEY_DOOR PORTALS_EACH
#define KEY_DOOR_COLOUR 7
static int ante_key_open(uint64_t owner); /* key.c */
static void key_door_go(Seat* s);

static size_t chat_clean(char* text, size_t size); /* net.c: what players write is text, cleaned */

static void reset_portals(void) { memset(portals, 0, sizeof portals); }

/* Tells player s about portal i (PORTAL_SAID_*): their screen shows it. */
static void portal_tell(Seat* s, int said, int i) {
    s->portal_said = said;
    s->portal_said_index = i;
    s->portal_events++;
}

/* The portal whose block is at x, y, z of the world, or -1. */
static int portal_at(int x, int y, int z) {
    for (int i = 0; i < MAX_PORTALS; i++)
        if (portals[i].used && portals[i].x == x && portals[i].y == y && portals[i].z == z) return i;
    return -1;
}

/* Owner's portal called [name] (not [but]), or -1. */
static int portal_named(uint64_t owner, const char* name, int but) {
    for (int i = 0; i < MAX_PORTALS && name[0]; i++)
        if (i != but && portals[i].used && portals[i].owner == owner && !strncmp(portals[i].name, name, PORTAL_NAME)) return i;
    return -1;
}

/* The owner's portal whose door is at place k of their Antessala, or -1
 * (of any of their Antessalas: a door's place is the owner's, once). */
static int portal_of_door(uint64_t owner, int k) {
    for (int i = 0; i < MAX_PORTALS; i++)
        if (portals[i].used && portals[i].owner == owner && portals[i].door == k) return i;
    return -1;
}

/* The same, only if its door is in the Antessala the rules act in. */
static int portal_of_door_here(int k) {
    int i = portal_of_door(ante.owner, k);
    return i >= 0 && portals[i].antessala == ante.number ? i : -1;
}

static int ante_door_at(int x, int y, int z);

/* The colour of the portal whose block is at x, y, z of the place the rules
 * act in (its doorway's edge shows it): a portal in the world, or the door
 * of one in its owner's Antessala; 0 for none. */
static int portal_colour_at(int x, int y, int z) {
    if (in_ante && ante_door_at(x, y, z) == ANTE_KEY_DOOR) return KEY_DOOR_COLOUR;
    int i = at_home ? portal_at(x, y, z) : in_ante ? portal_of_door_here(ante_door_at(x, y, z)) : -1;
    return i < 0 ? 0 : portals[i].colour & (PORTAL_COLOURS - 1);
}

/* Whether the player the rules act for may change the block at x, y, z (any
 * dimension; portals are only in the world): a portal is its owner's alone. */
static int portal_lets(int x, int y, int z) {
    if (!at_home || block_at(x, y, z) != PORTAL) return 1;
    int i = portal_at(x, y, z);
    return i < 0 || (me && me->id == portals[i].owner);
}

static int land_friend_of(uint64_t owner, uint64_t who);      /* land.c */
static int ante_count(uint64_t owner);                        /* land.c: how many Antessalas the owner has */
static int ante_enter_lets(const Seat* s, uint64_t owner);    /* land.c: the owner's one choice for their Antessala */

/* Whether player s may go through portal i: its owner; their group, while
 * the owner plays and the portal lets the group; the owner's friends, if
 * it lets them; anyone, if it lets anyone. */
static int portal_may_use(const Seat* s, int i) {
    const Portal* p = &portals[i];
    if (s->id == p->owner || p->access == ACCESS_ALL) return 1;
    if (p->access == ACCESS_FRIENDS) return land_friend_of(p->owner, s->id);
    if (p->access != ACCESS_GROUP || !s->group) return 0;
    for (int k = 0; k < MAX_PLAYERS; k++)
        if (seats[k].used && seats[k].id == p->owner && seats[k].group == s->group) return 1;
    return 0;
}

/* ---- Doors in the Antessala ------------------------------------------------ */

/* Door k's two blocks in an Antessala's walls (x, the lower y, z), the
 * side they face into the room and the spot inside where one comes in by
 * it: four doors a wall, two apart, on the room's four walls. */
static void ante_door_spot(int k, int* x, int* y, int* z, int* face, float* in_x, float* in_z) {
    int wall = k / 4, along = ANTE_X0 + 1 + 2 * (k % 4);
    *y = ANTE_FEET;
    if (k == ANTE_KEY_DOOR) { wall = 0; along = ANTE_X0 + ANTE_SIDE / 2; } /* the pocket key's, between two of the north wall's */
    switch (wall) {
    case 0: *x = along; *z = ANTE_X0 - 1; *face = 4; break;              /* north: facing +z */
    case 1: *x = ANTE_X0 + ANTE_SIDE; *z = along; *face = 1; break;      /* east: facing -x */
    case 2: *x = along; *z = ANTE_X0 + ANTE_SIDE; *face = 5; break;      /* south: facing -z */
    default: *x = ANTE_X0 - 1; *z = along; *face = 0; break;             /* west: facing +x */
    }
    *in_x = *x + 0.5f + (*face == 0 ? 1 : *face == 1 ? -1 : 0);
    *in_z = *z + 0.5f + (*face == 4 ? 1 : *face == 5 ? -1 : 0);
}

/* Which door place of the Antessala the rules act in x, y, z is, or -1. */
static int ante_door_at(int x, int y, int z) {
    if (!in_ante) return -1;
    for (int k = 0; k <= ANTE_KEY_DOOR; k++) {
        int dx, dy, dz, face;
        float ix, iz;
        ante_door_spot(k, &dx, &dy, &dz, &face, &ix, &iz);
        if (x == dx && z == dz && (y == dy || y == dy + 1)) return k;
    }
    return -1;
}

/* The doors of Antessala d as its owner's portals are now: a door for each,
 * stone where there is none. When the last door goes, whoever is in it goes
 * back to where they came from. */
static void ante_sync_doors(int d) {
    if (d < 0 || dims[d].kind != DIM_ANTE || !antes_in[d].built) return;
    int was = act_in(d), doors = 0, had = 0;
    for (int k = 0; k <= ANTE_KEY_DOOR; k++) {
        int x, y, z, face;
        float ix, iz;
        ante_door_spot(k, &x, &y, &z, &face, &ix, &iz);
        int want = (k == ANTE_KEY_DOOR ? !ante.number && ante_key_open(ante.owner) : portal_of_door_here(k) >= 0) ? PORTAL : SHADE;
        doors += want == PORTAL;
        had += block_at(x, y, z) == PORTAL;
        for (int h = 0; h < 2; h++) {
            if (block_at(x, y + h, z) != want) {
                structure_open++;
                set_block(x, y + h, z, want);
                structure_open--;
            }
            if (want == PORTAL && facing_at(x, y + h, z) != face) set_facing(x, y + h, z, face);
        }
    }
    act_in(was);
    if (doors || !had) return;
    for (int i = 0; i < MAX_PLAYERS; i++)
        if (seats[i].used && seats[i].dim == d) dim_leave(&seats[i]);
}

/* The doors of [owner]'s Antessala, if it is in memory (one that waits gets
 * them when it opens: ante_open). */
static void ante_doors_of(uint64_t owner) {
    for (int d = 1; d < MAX_DIMS; d++)
        if (dims[d].used && dims[d].kind == DIM_ANTE && antes_in[d].owner == owner) ante_sync_doors(d);
}

/* ---- Built and broken -------------------------------------------------------- */

/* A portal block was put at x, y, z by the player the rules act for, facing
 * [face]: it becomes theirs, with a door in their Antessala. Returns 0 (the
 * block is taken back) where a portal cannot be: off the world, or past
 * the owner's PORTALS_EACH or the world's MAX_PORTALS. */
static int portal_placed(int x, int y, int z, int face) {
    if (!at_home) {
        portal_tell(me, PORTAL_SAID_ONLY_WORLD, -1);
        return 0;
    }
    int free = -1, mine = 0, taken = 0;
    for (int i = 0; i < MAX_PORTALS; i++) {
        if (!portals[i].used) {
            if (free < 0) free = i;
            continue;
        }
        if (portals[i].owner == me->id) mine++, taken |= 1 << portals[i].door;
    }
    if (free < 0 || mine >= PORTALS_EACH) {
        portal_tell(me, PORTAL_SAID_TOO_MANY, -1);
        return 0;
    }
    Portal* p = &portals[free];
    memset(p, 0, sizeof *p);
    p->used = 1;
    p->x = x; p->y = y; p->z = z;
    p->face = face;
    p->owner = me->id;
    while ((taken >> p->door) & 1) p->door++;
    p->colour = p->door % PORTAL_COLOURS;
    p->access = ACCESS_OWNER;
    for (int n = 1; n <= MAX_PORTALS; n++) { /* "Portal 1", or the first number none of theirs has */
        snprintf(p->name, sizeof p->name, "Portal %d", n);
        if (portal_named(p->owner, p->name, free) < 0) break;
    }
    world_changed = 1;
    ante_doors_of(p->owner);
    printf("blocks: a portal built (%s)\n", p->name);
    return 1;
}

/* The portal block at x, y, z of the world was broken: it is gone, and so
 * is its door. Whatever led to it by name now finds no portal. */
static void portal_broken(int x, int y, int z) {
    int i = portal_at(x, y, z);
    if (i < 0) return;
    uint64_t owner = portals[i].owner;
    memset(&portals[i], 0, sizeof portals[i]);
    world_changed = 1;
    ante_doors_of(owner);
}

/* Portal i's list entry, if its block is gone (a mod, an old save): forgotten. */
static int portal_stands(int i) {
    if (i < 0 || i >= MAX_PORTALS || !portals[i].used) return 0;
    int was = act_in(0), stands = block_at(portals[i].x, portals[i].y, portals[i].z) == PORTAL;
    act_in(was);
    if (!stands) {
        uint64_t owner = portals[i].owner;
        memset(&portals[i], 0, sizeof portals[i]);
        ante_doors_of(owner);
    }
    return stands;
}

/* ---- Going through ----------------------------------------------------------- */

/* Where one comes out of portal i in the world: the side it faces, standing;
 * or on top of it when that side is walled in. */
static void portal_front(int i, float* x, float* y, float* z) {
    const Portal* p = &portals[i];
    static const int dx[6] = {1, -1, 0, 0, 0, 0}, dz[6] = {0, 0, 0, 0, 1, -1};
    int f = p->face >= 0 && p->face < 6 ? p->face : 4, order[4] = {f, f ^ 1, f < 2 ? 4 : 0, f < 2 ? 5 : 1};
    int was = act_in(0);
    for (int k = 0; k < 4; k++) {
        float fx = p->x + dx[order[k]] + 0.5f, fz = p->z + dz[order[k]] + 0.5f;
        for (int up = 0; up < 2; up++)
            if (!collides(fx, (float)(p->y + up), fz)) {
                *x = fx; *y = (float)(p->y + up); *z = fz;
                act_in(was);
                return;
            }
    }
    act_in(was);
    *x = p->x + 0.5f; *y = (float)(p->y + 1); *z = p->z + 0.5f;
}

/* Player s, in the world, goes through portal i: straight to its
 * destination when it has one, else into its owner's Antessala by its door.
 * Returns 1 when they went somewhere. */
static int portal_go(Seat* s, int i) {
    if (!portal_stands(i)) return 0;
    Portal* p = &portals[i];
    if (!portal_may_use(s, i)) {
        portal_tell(s, PORTAL_SAID_NOT_ALLOWED, i);
        return 0;
    }
    float x, y, z;
    if (p->target[0]) { /* the shortcut: out at the other portal, with a blink between */
        int t = portal_named(p->owner, p->target, i);
        if (t < 0 || !portal_stands(t)) {
            portal_tell(s, PORTAL_SAID_NO_TARGET, i);
            return 0;
        }
        portal_front(t, &x, &y, &z);
        dim_enter(s, 0, x, y, z);
        portal_tell(s, PORTAL_SAID_WENT, t);
        return 1;
    }
    if (!ante_enter_lets(s, p->owner)) { /* the owner lets fewer into their Antessala than the portal does */
        portal_tell(s, PORTAL_SAID_NOT_ALLOWED, i);
        return 0;
    }
    int d = ante_open_n(p->owner, p->antessala);
    if (d < 0) return 0;
    ante_sync_doors(d);
    int dx, dy, dz, face;
    ante_door_spot(p->door, &dx, &dy, &dz, &face, &x, &z);
    dim_enter(s, d, x, ANTE_FEET, z);
    portal_tell(s, PORTAL_SAID_WENT, i);
    printf("blocks: through %s into an Antessala\n", p->name);
    return 1;
}

/* Player s, in an Antessala, goes out by door k: to its portal in the
 * world, if it lets them. Returns 1 when they went. */
static int portal_door_go(Seat* s, int k) {
    int i = portal_of_door(antes_in[s->dim].owner, k);
    if (i >= 0 && portals[i].antessala != antes_in[s->dim].number) i = -1; /* its door is in another of the owner's */
    if (i < 0 || !portal_stands(i)) return 0;
    if (!portal_may_use(s, i)) {
        portal_tell(s, PORTAL_SAID_NOT_ALLOWED, i);
        return 0;
    }
    float x, y, z;
    int d = s->dim, key_door = s->key_door && s->id == antes_in[d].owner;
    portal_front(i, &x, &y, &z);
    dim_enter(s, 0, x, y, z);
    portal_tell(s, PORTAL_SAID_WENT, i);
    printf("blocks: out of an Antessala by %s\n", portals[i].name);
    if (key_door) { /* the pocket key's door is gone */
        s->key_door = 0;
        ante_sync_doors(d);
    }
    return 1;
}

/* The place action on a portal block, where the rules act for player me:
 * in the world their own portal opens its settings (portal_ask), anyone
 * else's is gone through; in an Antessala a door is gone out by. Returns 1
 * when the block was a portal's (nothing else happens to it). */
static int portal_use(int x, int y, int z) {
    if (block_at(x, y, z) != PORTAL) return 0;
    if (in_ante) {
        int k = ante_door_at(x, y, z);
        if (k == ANTE_KEY_DOOR) key_door_go(me);
        else if (k >= 0) portal_door_go(me, k);
        return 1;
    }
    if (!at_home) return 1;
    int i = portal_at(x, y, z);
    if (i < 0) return 1;
    if (portals[i].owner == me->id) {
        me->portal_open = i;
        portal_tell(me, PORTAL_SAID_OPENED, i);
    } else portal_go(me, i);
    return 1;
}

/* ---- Settings ----------------------------------------------------------------- */

/* A portal setting asked for by its owner (SharedIo.portal_ask): what
 * (PORTAL_ASK_*) and a value. Only the portal they have open, only theirs. */
enum { PORTAL_ASK_NONE, PORTAL_ASK_COLOUR, PORTAL_ASK_ACCESS, PORTAL_ASK_TARGET, PORTAL_ASK_GO, PORTAL_ASK_CLOSE };
#define PORTAL_ASK_ANTE_AT 200 /* PORTAL_ASK_TARGET's value for Antessala n of theirs: this + n (0: the first too) */

static void portal_ask(Seat* s, int what, int value) {
    int i = s->portal_open;
    if (what == PORTAL_ASK_CLOSE) {
        s->portal_open = -1;
        return;
    }
    if (i < 0 || i >= MAX_PORTALS || !portals[i].used || portals[i].owner != s->id) {
        s->portal_open = -1;
        return;
    }
    Portal* p = &portals[i];
    switch (what) {
    case PORTAL_ASK_COLOUR: p->colour = ((value % PORTAL_COLOURS) + PORTAL_COLOURS) % PORTAL_COLOURS; break;
    case PORTAL_ASK_ACCESS:
        p->access = value >= 0 && value < ACCESSES ? value : ACCESS_OWNER;
        printf("blocks: %s lets %s through\n", p->name, p->access == ACCESS_ALL       ? "anyone"
                                                         : p->access == ACCESS_GROUP ? "its owner's group"
                                                         : p->access == ACCESS_FRIENDS ? "its owner's friends"
                                                                                       : "only its owner");
        break;
    case PORTAL_ASK_TARGET: /* another of theirs, by its place in the list; else an Antessala of theirs (PORTAL_ASK_ANTE_AT) */
        if (value > 0 && value <= MAX_PORTALS && value - 1 != i && portals[value - 1].used && portals[value - 1].owner == s->id) {
            memcpy(p->target, portals[value - 1].name, PORTAL_NAME);
        } else {
            int n = value >= PORTAL_ASK_ANTE_AT ? value - PORTAL_ASK_ANTE_AT : 0, has = ante_count(s->id);
            if (n >= has) n = 0;
            if (n != p->antessala) { /* its door moves to that one */
                p->antessala = n;
                ante_doors_of(s->id);
            }
            memset(p->target, 0, PORTAL_NAME);
        }
        break;
    case PORTAL_ASK_GO: {
        Seat* acting = me;
        me = s;
        s->portal_open = -1;
        if (s->dim == 0) portal_go(s, i);
        me = acting;
        return;
    }
    default: return;
    }
    world_changed = 1;
}

/* The player's step for portals: a setting asked for on their screen
 * (SharedIo.portal_ask, a new seq a new ask); the settings closed when they
 * are no longer by that portal; and what their screen is told. */
static void step_portal_asks(SharedIo* io) {
    int seq = (int)((uint32_t)io->portal_ask >> 16);
    if (seq != me->seen_portal_ask) {
        me->seen_portal_ask = seq;
        portal_ask(me, (io->portal_ask >> 8) & 0xFF, io->portal_ask & 0xFF);
    }
    int i = me->portal_open;
    if (i >= 0) {
        const Portal* p = &portals[i < MAX_PORTALS ? i : 0];
        float dx = p->x + 0.5f - me->body.x, dz = p->z + 0.5f - me->body.z;
        if (i >= MAX_PORTALS || !p->used || me->dim != 0 || dx * dx + dz * dz > 8 * 8) me->portal_open = -1;
    }
    io->portal_opens = (int32_t)((uint32_t)(me->portal_events & 0xFFF) << 20 | (uint32_t)(me->portal_said & 0xF) << 16 |
                                 (uint32_t)((me->portal_said_index + 1) & 0xFFFF));
}

/* The owner of portal s->portal_open names it (text, cleaned as chat is). A
 * name another of theirs has is refused: names are what destinations go by. */
static int portal_rename(Seat* s, const char* text) {
    int i = s->portal_open;
    if (i < 0 || i >= MAX_PORTALS || !portals[i].used || portals[i].owner != s->id) return 0;
    char name[PORTAL_NAME];
    snprintf(name, sizeof name, "%s", text ? text : "");
    if (!chat_clean(name, sizeof name) || portal_named(s->id, name, i) >= 0) return 0;
    /* Destinations that went by the old name follow it to the new one. */
    for (int k = 0; k < MAX_PORTALS; k++)
        if (portals[k].used && portals[k].owner == s->id && !strncmp(portals[k].target, portals[i].name, PORTAL_NAME))
            memcpy(portals[k].target, name, PORTAL_NAME);
    memcpy(portals[i].name, name, PORTAL_NAME);
    world_changed = 1;
    return 1;
}

/* Keeps the numbers of the list (a host's, or a save's) inside what a
 * portal can have; an entry that cannot be is dropped. Returns how many
 * were out. */
static int portals_sane(Portal* list) {
    int fixed = 0;
    for (int i = 0; i < MAX_PORTALS; i++) {
        Portal* p = &list[i];
        if (!p->used) {
            if (memcmp(p, &(Portal){0}, sizeof *p)) fixed++, memset(p, 0, sizeof *p);
            continue;
        }
        if (p->used != 1 || p->x < 0 || p->x >= MAX_W || p->z < 0 || p->z >= MAX_W || p->y < 0 || p->y >= WY ||
            p->door < 0 || p->door >= PORTALS_EACH) {
            memset(p, 0, sizeof *p);
            fixed++;
            continue;
        }
        if (p->face != 0 && p->face != 1 && p->face != 4 && p->face != 5) p->face = 4, fixed++;
        if (p->colour < 0 || p->colour >= PORTAL_COLOURS) p->colour = 0, fixed++;
        if (p->access < 0 || p->access >= ACCESSES) p->access = ACCESS_OWNER, fixed++;
        if (p->name[PORTAL_NAME - 1]) p->name[PORTAL_NAME - 1] = 0, fixed++;
        if (p->target[PORTAL_NAME - 1]) p->target[PORTAL_NAME - 1] = 0, fixed++;
        if (p->antessala < 0 || p->antessala >= ANTESSALAS_MOST) p->antessala = 0, fixed++;
        if (p->spare) p->spare = 0, fixed++;
    }
    return fixed;
}
