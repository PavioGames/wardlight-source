/* Wardlight: the pocket key, a tool of
 * the Passage Station's: from wherever its holder is in the world, it opens
 * a door into their own Antessala, with no portal there. Opening it takes a
 * few seconds standing still, and a blow stops it; it does not open in the
 * dense mist, nor in a laboratory (closed until completed), nor on the other
 * side (the matter there is too loose to mould a door), and an Antessala is
 * already where it leads. The door it opens is provisional: it stays in the
 * Antessala until its holder goes out by it (back where they opened it) or
 * by another door (then it is gone). The key is never lost on fainting.
 * It takes its holder's group along:
 * those of it who are here go in by the same door, as visitors, and go
 * back out by it, where each of them was; when the door is gone, they are
 * back there too.
 * Part of the rules (sim.c): no drawing here. */

#define KEY_SECONDS 3.0f    /* standing still, the key in hand, to open it */
#define KEY_STILL 0.35f     /* how far one may sway meanwhile */

/* Whether the owner of the Antessala the rules act in has the key's door
 * open there: they are playing, and opened it. */
static int ante_key_open(uint64_t owner) {
    for (int i = 0; i < MAX_PLAYERS; i++)
        if (seats[i].used && seats[i].id == owner) return seats[i].key_door;
    return 0;
}

/* Whether the thing in player s's hand is the key. */
static int key_in_hand(const SharedIo* io) {
    return io->selected >= 0 && io->selected < PALETTE_SIZE && palette[io->selected] == POCKET_KEY &&
           (creative || me->inventory[POCKET_KEY] > 0);
}

/* The player the rules act for, the key in hand, starts opening it: where
 * it may open, they hold still for KEY_SECONDS; where it may not, their
 * screen says why. */
static void key_start(void) {
    if (me->key_time > 0) return;
    if (me->dim != 0) {
        portal_tell(me, PORTAL_SAID_KEY_HERE, -1);
        return;
    }
    if (mist_at(me->body.x, me->body.z) >= 0.5f) {
        portal_tell(me, PORTAL_SAID_KEY_MIST, -1);
        return;
    }
    me->key_time = 0.0001f;
    me->key_x = me->body.x;
    me->key_z = me->body.z;
    me->key_health = me->health;
    printf("blocks: opening the pocket key\n");
}

/* Player s goes into their own Antessala by the key's door, which opens
 * there now, with the members of their group who are here (visitors, each
 * a step aside). Returns 0 when it cannot open now (no room for the place). */
static int key_open(Seat* s) {
    int d = ante_open(s->id);
    if (d < 0) return 0;
    Seat* going[MAX_PLAYERS];
    int count = group_members_here(s, going);
    s->key_door = 1;
    ante_sync_doors(d);
    int x, y, z, face;
    float ix, iz;
    ante_door_spot(ANTE_KEY_DOOR, &x, &y, &z, &face, &ix, &iz);
    static const int aside[3] = {0, 1, -1};
    for (int k = 0; k < count; k++) {
        Seat* g = going[k];
        dim_enter(g, d, ix + (float)aside[k % 3], ANTE_FEET, iz + (float)(k / 3 % (ANTE_SIDE - 2)));
        g->key_guest = g != s;
        portal_tell(g, PORTAL_SAID_WENT, -1);
    }
    printf("blocks: through the pocket key into an Antessala, %d of them\n", count);
    return 1;
}

/* Player s, a visitor who came in by the key's door: when that door is
 * gone (its holder went out, by it or by another door, or stopped
 * playing), they are back where they were; out of the Antessala by any
 * other way, they are no visitor of the key any more. */
static void key_guest_step(Seat* s) {
    if (!s->key_guest) return;
    if (dims[s->dim].kind == DIM_ANTE && ante_key_open(antes_in[s->dim].owner)) return;
    s->key_guest = 0;
    if (dims[s->dim].kind != DIM_ANTE) return;
    dim_leave(s);
    portal_tell(s, PORTAL_SAID_WENT, -1);
    printf("blocks: %s is back from an Antessala, its key's door gone\n", s->name[0] ? s->name : "a visitor");
}

/* The player's step for the key: holding still while it opens, stopped by
 * moving, a blow, a grab or the mist thickening; their screen shows how far
 * it has got (dig_percent, as a block being dug). */
static void step_pocket_key(SharedIo* io, float dt, int paused) {
    if (me->key_time <= 0 || paused) return;
    float dx = me->body.x - me->key_x, dz = me->body.z - me->key_z;
    int broken = dx * dx + dz * dz > KEY_STILL * KEY_STILL || me->health < me->key_health || me->grab_by >= 0 ||
                 me->dim != 0 || !key_in_hand(io);
    if (!broken && mist_at(me->body.x, me->body.z) >= 0.5f) {
        me->key_time = 0;
        portal_tell(me, PORTAL_SAID_KEY_MIST, -1);
        return;
    }
    if (broken) {
        me->key_time = 0;
        portal_tell(me, PORTAL_SAID_KEY_BROKEN, -1);
        printf("blocks: the pocket key was stopped\n");
        return;
    }
    me->key_time += dt;
    io->dig_percent = (int)(me->key_time * 100 / KEY_SECONDS);
    if (me->key_time < KEY_SECONDS) return;
    me->key_time = 0;
    io->dig_percent = 0;
    if (!group_may_cross(me)) { /* someone of their group is far: the screen says so, as at a portal */
        me->portal_waits++;
        return;
    }
    key_open(me);
}

/* Player s, in an Antessala, goes out by the key's door: its holder, back
 * where they opened it, and the door is gone (its visitors go back too,
 * key_guest_step); a visitor who came in by it, back where they were;
 * anyone else is not let out there. */
static void key_door_go(Seat* s) {
    if (s->key_guest && s->id != ante.owner && ante_key_open(ante.owner)) {
        s->key_guest = 0;
        dim_leave(s);
        printf("blocks: a visitor out of an Antessala by the pocket key's door\n");
        return;
    }
    if (s->id != ante.owner || !s->key_door) {
        portal_tell(s, PORTAL_SAID_NOT_ALLOWED, -1);
        return;
    }
    int d = s->dim;
    s->key_door = 0;
    dim_leave(s);
    ante_sync_doors(d);
    printf("blocks: out of an Antessala by the pocket key's door\n");
}
