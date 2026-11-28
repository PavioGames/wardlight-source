/* Wardlight: the place a taken player wakes in, and the way back.
 * Part of the rules (sim.c): no drawing here. */

/* ---- The other side ---------------------------------------------------- */

/* Where the night creatures come from, and where they drag what they take.
 * A small world of dark stone, always night and thick with mist, with pieces
 * of our world lying around. There the Nocs are at home and harm nobody:
 * they keep the people brought there safe and hide with them (creatures.c),
 * and Caio is in a hideout of theirs (survivors.c). What hunts there is the
 * scientist's experiments, still to come. The way
 * back is the Light (haven.c), a lit hall somewhere in the mist with a rift
 * in it, which hums: walking into the rift comes out in the Light that
 * stands in our world. It is a dimension of
 * its own (dims.c), beside the world: whoever is dragged goes alone, and
 * the others can follow through the portal to fetch them. It is one place
 * for everyone who is there at a time, made when the first arrives and
 * gone when the last has left (not saved): the next visit finds another. */
#define OTHER_CHUNKS 6
static float exit_x, exit_y, exit_z; /* the Light's rift over there: its foot */
static void haven_build(int cx, int g, int cz, int ruined); /* haven.c */

/* The column's top block. */
static int top_at(int x, int z) {
    int y = WY - 1;
    while (y > 0 && block_at(x, y, z) == AIR) y--;
    return y;
}

static void generate_other_side(int visit) {
    int seed = world_seed * 31 + visit * 7 + 3;
    for (int x = 0; x < WX; x++)
        for (int z = 0; z < WZ; z++) {
            float hills = fbm(x / 18.0f, z / 18.0f, seed), rough = fbm(x / 5.0f, z / 5.0f, seed + 1);
            int h = 9 + (int)(hills * 12 + rough * 2);
            if (hash3(x, seed, z) % 89 == 0) h += 6 + hash3(z, seed, x) % 7; /* jagged spires */
            if (h > WY - 4) h = WY - 4;
            for (int y = 0; y < WY; y++) world_put(x, y, z, (y <= h ? (y < h - 4 ? STONE : SHADE) : AIR));
        }
    /* What they took from our world: bits of walls and dead trees. */
    static const int taken[4] = {PLASTER, BRICKS, PLANKS, ROOF};
    for (int k = 0; k < 14; k++) {
        int x = 3 + (int)(rand01(seed, k, 3) * (WX - 6)), z = 3 + (int)(rand01(seed, k, 5) * (WZ - 6)), y = top_at(x, z);
        int b = taken[hash3(seed, k, 7) % 4], len = 2 + k % 3, along = k % 2;
        if (k % 4 == 3) { /* a dead tree */
            for (int dy = 1; dy <= 3 + k % 2 && y + dy < WY; dy++) world_put(x, y + dy, z, WOOD);
            continue;
        }
        for (int i = 0; i < len; i++)
            for (int dy = 1; dy <= 2; dy++) {
                int wx = along ? x + i : x, wz = along ? z : z + i;
                if (wx < WX && wz < WZ && y + dy < WY && rand01(wx, y + dy, wz) > 0.25f) world_put(wx, top_at(wx, wz) + 1, wz, b);
            }
    }
    /* The way back: the Light, far from where the player wakes. */
    float a = rand01(seed, 9, 11) * 6.2831853f, r = WX * 0.38f;
    int ex = (int)(WX / 2 + cosf(a) * r), ez = (int)(WZ / 2 + sinf(a) * r), ey = top_at(ex, ez);
    if (ey > WY - 12) ey = WY - 12;
    haven_build(ex, ey, ez, 1); /* the same station as ours, more broken and taken by the dark stone */
    exit_x = ex + 0.5f;
    exit_y = ey + 1.0f;
    exit_z = ez + 0.5f;
}

/* Where a player wakes over there: the middle, each a step from the next.
 * Call with the rules acting over there. */
static void wake_spot(const Seat* s, float* x, float* y, float* z) {
    static const int step[][2] = {{0, 0}, {1, 0}, {0, 1}, {-1, 0}, {0, -1}, {1, 1}, {-1, -1}, {1, -1}};
    int k = (int)(s - seats) % (int)(sizeof step / sizeof step[0]), bx = WX / 2 + step[k][0], bz = WZ / 2 + step[k][1];
    *x = bx + 0.5f;
    *z = bz + 0.5f;
    *y = top_at(bx, bz) + 1.0f;
}

/* The other side as it is in memory now, made if nobody was there: its
 * dimension, or -1 when there is no room for it. */
static int other_side_open(int visit) {
    int d = dim_find(DIM_OTHER, 0);
    if (d >= 0) return d;
    int was = act_in(0);
    int caio = caio_waits(); /* asked of the world */
    int side = world_chunks < OTHER_CHUNKS ? world_chunks : OTHER_CHUNKS;
    d = dim_make(DIM_OTHER, 0, side, 0);
    if (d < 0) {
        act_in(was);
        return -1;
    }
    act_in(d);
    generate_other_side(visit);
    place_hideout(caio, WX / 2 + 0.5f, WZ / 2 + 0.5f, visit);
    count_lamps();
    mark_all_dirty();
    /* A note lies close to where they wake. */
    int nx = WX / 2 + 3, nz = WZ / 2 + 2;
    note_x[NOTE_AWAY] = nx + 0.5f; note_z[NOTE_AWAY] = nz + 0.5f;
    note_y[NOTE_AWAY] = (float)lowest_air(nx, nz);
    note_yaw[NOTE_AWAY] = 0.7f;
    note_here[NOTE_AWAY] = 1;
    act_in(was);
    return d;
}

/* Player s leaves the world for the other side: dragged there, or through
 * the portal. Nobody else goes with them. Returns 0 when they stay (they
 * are there already, or it could not be made). */
static int enter_other_side(Seat* s, int visit) {
    if (dims[s->dim].kind == DIM_OTHER) return 0;
    if (s->dim != 0) dim_leave(s); /* from the world, so that the way back leads there */
    int d = other_side_open(visit);
    if (d < 0) return 0;
    float x, y, z;
    int was = act_in(d);
    wake_spot(s, &x, &y, &z);
    act_in(was);
    dim_enter(s, d, x, y, z);
    s->grab_grace = 4.0f;
    printf("blocks: %s woke up on the other side\n", s->name[0] ? s->name : "the player");
    return 1;
}

static void haven_spot(int k, float* x, float* y, float* z); /* haven.c */

/* Player s is back in the world: in the Light that stands there, by its
 * rift (haven.c). In a world without one, where they were when they left
 * it, or at the start instead (to_start: caught again over there). The
 * others who are over there stay. */
static void leave_other_side(Seat* s, int to_start, float spawn_x, float spawn_y, float spawn_z) {
    if (dims[s->dim].kind != DIM_OTHER) return;
    Seat* acting = me;
    int was = here_i;
    dim_leave(s);
    act_for(s);
    if (!to_start) play_player(PS_BACK, 0.9f);
    Player* p = &s->body;
    s->grab_grace = 4.0f;
    if (haven_y >= 0) haven_spot((int)(s - seats), &p->x, &p->y, &p->z);
    else if (to_start) { p->x = spawn_x; p->y = spawn_y; p->z = spawn_z; }
    /* Out of the portal, not back into it. */
    float dx = p->x - portal_x, dz = p->z - portal_z;
    if (portal_here && dx * dx + dz * dz < 4.0f) {
        p->x = portal_x + sinf(portal_yaw) * 2.5f;
        p->z = portal_z - cosf(portal_yaw) * 2.5f;
        p->y = WY - 2;
        while (p->y > 1 && !collides(p->x, p->y - 1, p->z)) p->y -= 1;
    }
    p->vy = 0;
    me = acting;
    here_i = acting == s ? s->dim : was;
    printf("blocks: %s is back from the other side%s\n", s->name[0] ? s->name : "the player",
           haven_y >= 0 ? ", in the Light" : to_start ? ", at the start" : "");
}
