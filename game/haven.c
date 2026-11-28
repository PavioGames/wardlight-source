/* Wardlight: the Light (a luz), the way back from the other side. Not a light lying in the mist but an
 * installation: a station of the Altamar's, half abandoned, in the manner of
 * the laboratory's post. A low building of concrete and metal with its
 * windows lit from inside, a low wall round it with a gate, and the
 * Altamar's name over its door. In its main hall stands the rift, a crack of
 * light floating upright, which hums low and is crossed by walking into it.
 * Beside the hall, a room of old beds for whoever comes, and an office where
 * a note of the Altamar's tells what the place was; no workbench or chest:
 * each builds what they want. Its light makes it safe:
 * its windows are lit from inside, lamps hang in its hall and the rift
 * itself shines (light.c), and the mist does not reach it nor do the night
 * creatures come in.
 *
 * There is one on each side: in our world it stands near where the world
 * starts (kept by the save); on the other side it is the same station, more
 * broken and taken over by the dark stone round it, lit only by its rift.
 * The two rifts are one way through, both ways: walking into ours goes over
 * there with one's group (as the portal), and walking into theirs comes
 * back here, each by themselves. A station is an ordinary ruin: it can be
 * broken like any building; only its rift stays, where nothing is built
 * (block_may_change). Part of the rules (sim.c): no drawing here. */

/* Its size, from its rift's column (the middle of the hall) and its floor. */
#define HAVEN_WIDE 7  /* the building, to each side in x (its walls) */
#define HAVEN_DEEP 4  /* and in z: its front, with the door, faces +z */
#define HAVEN_TALL 5  /* its roof's blocks, over the floor */
#define HAVEN_YARD_X 10 /* the low wall round it */
#define HAVEN_YARD_Z 7
#define HAVEN_PATH 9  /* a path out of the gate, to this far in +z */
#define HAVEN_SIGN_X (-2) /* the sign over the door: four blocks from here */
#define HAVEN_CLEAR 13 /* no mist and no night creatures this far from its rift */
#define HAVEN_FADE 5   /* and the mist comes back over this much more */
#define HAVEN_RIFT_SEGMENTS 11 /* the rift is drawn in this many pieces (blocks.c) */

/* What a cell of a station is (haven_part), a block's id besides these. */
enum {
    HP_NONE = -1,  /* not the station's: left as it is */
    HP_FREE = -2,  /* air, free to build in */
    HP_KEEP = -3,  /* air that stays air: the rift, the doorways, the gate */
    HP_GROUND = -4, /* the yard's ground (grass, or the dark stone over there), free */
    HP_FILL = -5,  /* under the yard: filled where empty, free */
};

/* Whether the wear of the other side took cell dx, dy, dz of its station
 * (part k of what decides it), one time in [in] of 100. The same each time
 * it is asked: the station over there is made and kept by the same answers. */
static int haven_worn(int dx, int dy, int dz, int k, int in) {
    return (int)(rand01(dx * 7 + k * 131, dy + 40, dz * 5 + 911) * 100) < in;
}

/* The cell dx, dy, dz of a station (from its rift's column and its floor),
 * whole (ruined 0, our world's) or as the other side has it (ruined 1): a
 * block, or one of HP_*. */
static int haven_part(int dx, int dy, int dz, int ruined) {
    int ax = abs(dx), az = abs(dz);
    if (ax > HAVEN_YARD_X || dz < -HAVEN_YARD_Z || dz > HAVEN_PATH || dy < -2 || dy > HAVEN_TALL + 4) return HP_NONE;
    if (dz > HAVEN_YARD_Z) { /* the path out of the gate */
        if (ax > 1) return HP_NONE;
        return dy < 0 ? HP_FILL : dy == 0 ? HP_GROUND : dy <= 3 ? HP_FREE : HP_NONE;
    }
    if (ax <= HAVEN_WIDE && az <= HAVEN_DEEP) { /* the building */
        if (dy < 0) return STONE;
        if (dy == 0) return CONCRETE;
        if (dy > HAVEN_TALL) return HP_FREE;
        int lamp = (ax == 1 && az == 2) || (dx == -5 && dz == 0) || (dx == 5 && dz == 0);
        if (dy == HAVEN_TALL) { /* the roof, with lamps in the rooms' ceilings: four in the hall; over there, all out */
            if (ruined && !lamp && ax < HAVEN_WIDE && haven_worn(dx, dy, dz, 1, 30)) return HP_FREE;
            return lamp ? (ruined ? CONCRETE : LAMP) : ax == HAVEN_WIDE || az == HAVEN_DEEP ? METAL : CONCRETE;
        }
        if (ax == HAVEN_WIDE || az == HAVEN_DEEP) { /* the outer walls */
            if (ax == HAVEN_WIDE && az == HAVEN_DEEP) return METAL; /* the corners */
            if (dz == HAVEN_DEEP && dy == 4 && dx >= HAVEN_SIGN_X && dx < HAVEN_SIGN_X + 4)
                return ruined && dx == HAVEN_SIGN_X + 2 ? HP_FREE : SIGN; /* the name over the door */
            if (dz == HAVEN_DEEP && dx == 0) return dy <= 2 ? HP_KEEP : METAL; /* the door */
            if (dz == HAVEN_DEEP && ax == 1 && dy <= 3) return METAL; /* its frame */
            int window = (dy == 2 || dy == 3) &&
                         (az == HAVEN_DEEP ? (ax == 5 || ax == 2) : dz == 0);
            if (window) return ruined ? (haven_worn(dx, dy, dz, 2, 45) ? HP_FREE : GLASS) : LIT_WINDOW; /* lit from inside; over there, dark or broken */
            if (ruined && dy >= 3 && haven_worn(dx, dy, dz, 3, 25)) return HP_FREE;
            if (ruined && haven_worn(dx, dy, dz, 4, 22)) return SHADE; /* the dark stone grown in */
            return dy == 4 ? METAL : CONCRETE;
        }
        if (ax == 3) /* the walls between the hall and the rooms, a doorway in each */
            return dz == 0 && dy <= 2 ? HP_KEEP : ruined && dy >= 3 && haven_worn(dx, dy, dz, 5, 20) ? HP_FREE : CONCRETE;
        if (dx == 0 && dz == 0 && dy <= 3) return HP_KEEP; /* the rift */
        /* The room of beds, west: three old cots along its back, its front and its middle. */
        if (dy == 1 && (dx == -6 || dx == -5) && (dz == -3 || dz == -1 || dz == 2))
            return ruined && dz == -1 ? HP_FREE : COT;
        /* The office, east: an old metal cabinet in its corner. */
        if (dx == 6 && dz == -3 && dy <= 2) return METAL;
        return HP_FREE;
    }
    /* The yard and its low wall, with posts and a gate in front. */
    int wall = ax == HAVEN_YARD_X || az == HAVEN_YARD_Z;
    if (wall) {
        int gate = dz == HAVEN_YARD_Z && ax <= 1, post = (ax == HAVEN_YARD_X && az % 3 == 1) || (az == HAVEN_YARD_Z && ax % 3 == 2) ||
                                                        (ax == HAVEN_YARD_X && az == HAVEN_YARD_Z);
        if (dy < 0) return STONE;
        if (dy == 0) return gate ? HP_GROUND : CONCRETE;
        if (gate) return dy <= 3 ? HP_KEEP : HP_FREE;
        if (dy == 1) return ruined && haven_worn(dx, dy, dz, 6, 35) ? SHADE : CONCRETE;
        if (dy == 2 && post) return ruined && haven_worn(dx, dy, dz, 7, 50) ? HP_FREE : METAL;
        return HP_FREE;
    }
    if (dy < 0) return HP_FILL;
    if (dy == 0) return HP_GROUND;
    if (ruined && dy <= 3 && ax > 1 && !(ax <= 2 && dz > 0)) { /* the dark stone growing over the yard, in mounds and spikes */
        int high = (int)(rand01(dx + 300, 17, dz + 300) * 5) - 1;
        if (dy <= high) return SHADE;
    }
    return HP_FREE;
}

/* The station the rules act in: its rift's column and its floor's height,
 * and whether it is the other side's (ruined). In the world, the one kept by
 * the save (haven_y -1: none yet); on the other side, the one made with it
 * (other_side.c: the way back, exit_*). */
static int haven_in_place(int* x, int* g, int* z) {
    if (at_home) {
        *x = haven_x;
        *g = haven_y;
        *z = haven_z;
        return haven_y >= 0;
    }
    if (away) {
        *x = (int)floorf(exit_x);
        *g = (int)floorf(exit_y) - 1;
        *z = (int)floorf(exit_z);
        return 1;
    }
    return 0;
}

/* Whether x, y, z is the rift of the station where the rules act: the one
 * part of it no player changes (nothing is built in its way). The rest is
 * an ordinary ruin. */
static int haven_holds(int x, int y, int z) {
    int cx, g, cz;
    return haven_in_place(&cx, &g, &cz) && x == cx && z == cz && y > g && y <= g + HAVEN_RIFT_CELLS;
}

/* Which of the sign's four parts is at x, y, z of the station where the
 * rules act (0 for none): ALTAMAR, two letters a block. */
static int haven_sign_part(int x, int y, int z) {
    int cx, g, cz;
    if (!haven_in_place(&cx, &g, &cz) || y != g + 4 || z != cz + HAVEN_DEEP) return 0;
    int k = x - cx - HAVEN_SIGN_X;
    return k >= 0 && k < 4 ? k : 0;
}

/* How clear of the mist x, z is for the station where the rules act: 1
 * within HAVEN_CLEAR of its rift, fading to 0 over HAVEN_FADE more. */
static float haven_clear(float x, float z) {
    int cx, g, cz;
    if (!haven_in_place(&cx, &g, &cz)) return 0;
    float dx = cx + 0.5f - x, dz = cz + 0.5f - z, d = sqrtf(dx * dx + dz * dz);
    float t = (d - HAVEN_CLEAR) / HAVEN_FADE;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    return 1 - t * t * (3 - 2 * t);
}

/* Builds a station with its rift's column at cx, cz on ground g, where the
 * rules act, whole or ruined (the other side's), and clears the air over
 * it. The rift itself is not a block (the drawing shows it), nor is the
 * note, which lies on the office's floor (note_x[NOTE_LIGHT]). */
static void haven_build(int cx, int g, int cz, int ruined) {
    int ground = ruined ? SHADE : GRASS;
    for (int dx = -HAVEN_YARD_X; dx <= HAVEN_YARD_X; dx++)
        for (int dz = -HAVEN_YARD_Z; dz <= HAVEN_PATH; dz++)
            for (int dy = -2; dy <= HAVEN_TALL + 4; dy++) {
                int x = cx + dx, y = g + dy, z = cz + dz, part = haven_part(dx, dy, dz, ruined);
                if (x < 0 || z < 0 || x >= WX || z >= WZ || y < 0 || y >= WY || part == HP_NONE) continue;
                if (part == HP_FILL) {
                    if (!is_solid(block_at(x, y, z))) world_put(x, y, z, ruined ? SHADE : DIRT);
                } else if (part == HP_GROUND) {
                    world_put(x, y, z, ground);
                } else {
                    world_put(x, y, z, part >= 0 ? part : AIR);
                    if (part == COT) form_put(x, y, z, MAKE_FORM(SHAPE_HALF, DIR_PZ, 0));
                }
            }
    /* The note of the Altamar's on the office's floor. */
    float nx = cx + 5.5f, nz = cz + 1.5f;
    note_x[NOTE_LIGHT] = nx;
    note_y[NOTE_LIGHT] = g + 1.0f;
    note_z[NOTE_LIGHT] = nz;
    note_yaw[NOTE_LIGHT] = 0.4f;
    note_here[NOTE_LIGHT] = 1;
}

/* The block at x, y, z of the world as it is or would be, without making
 * its column: looking for a spot must not make all the world round the
 * start (column_peek, world.c). The last chunk looked at is kept. */
static Column haven_seen;
static int haven_seen_ci = -1, haven_seen_cj = -1;
static int haven_peek(int x, int y, int z) {
    if (y < 0) return STONE;
    if (x < 0 || z < 0 || x >= WX || z >= WZ || y >= WY) return AIR;
    if (x / CHUNK != haven_seen_ci || z / CHUNK != haven_seen_cj) {
        haven_seen_ci = x / CHUNK;
        haven_seen_cj = z / CHUNK;
        if (!column_copy(&haven_seen, column_peek(this_dim, haven_seen_ci, haven_seen_cj))) haven_seen_ci = -1;
    }
    return y < haven_seen.sections * SECTION ? column_get(&haven_seen, x % CHUNK, y, z % CHUNK) : AIR;
}

/* ground_top (ruins.c), as haven_peek sees it. */
static int haven_ground(int x, int z) {
    int y = WY - 1, b;
    while (y > 0 && ((b = haven_peek(x, y, z)) == AIR || b == LEAVES || b == WOOD)) y--;
    return y;
}

/* Whether a station fits in the world with its rift at cx, cz: on dry,
 * natural ground (an old world's buildings are never touched), and
 * (strict) fairly flat, away from the beacons, the portal and the station
 * of the laboratory. Call with the rules acting in the world. */
static int haven_fits(int cx, int cz, int strict) {
    if (cx < HAVEN_YARD_X + 2 || cz < HAVEN_YARD_Z + 2 || cx >= WX - HAVEN_YARD_X - 2 || cz >= WZ - HAVEN_PATH - 2) return 0;
    int g = haven_ground(cx, cz);
    if (g <= WATER_LEVEL + 1 || g > WY - HAVEN_TALL - 6) return 0;
    for (int dx = -HAVEN_YARD_X - 1; dx <= HAVEN_YARD_X + 1; dx++)
        for (int dz = -HAVEN_YARD_Z - 1; dz <= HAVEN_PATH + 1; dz++) {
            int top = haven_ground(cx + dx, cz + dz);
            if (haven_peek(cx + dx, top, cz + dz) == WATER || haven_peek(cx + dx, top + 1, cz + dz) == WATER) return 0;
            if (strict && abs(top - g) > 2) return 0;
            for (int y = g - 2; y <= g + HAVEN_TALL + 4 && y < WY; y++)
                if (!is_natural(haven_peek(cx + dx, y, cz + dz))) return 0;
        }
    if (!strict) return 1;
    int x, z;
    for (int k = 0; k < BEACONS; k++) {
        beacon_spot(k, &x, &z);
        if (abs(x - cx) < 16 && abs(z - cz) < 16) return 0;
    }
    portal_spot(&x, &z);
    if (abs(x - cx) < 14 && abs(z - cz) < 14) return 0;
    return station_y < 0 || abs(station_x - cx) >= 14 || abs(station_z - cz) >= 16;
}

/* Puts the station in the world near where it starts (sx, sz), if it has
 * none yet: a new world, or one saved before there was one. The nearest
 * spot that fits, spiralling out; where none does, the world has none
 * (haven_y stays -1) and those back from the other side come to the start. */
static void haven_place(float sx, float sz) {
    if (haven_y >= 0) return;
    int was = act_in(0), found = 0, cx = 0, cz = 0;
    haven_seen_ci = haven_seen_cj = -1; /* another world, maybe */
    for (int strict = 1; strict >= 0 && !found; strict--)
        for (int r = 14; r <= 60 && !found; r += 3)
            for (int k = 0; k < 12 && !found; k++) {
                float a = (k * 30.0f + r * 11.0f) * 0.0174533f;
                cx = (int)floorf(sx + sinf(a) * r);
                cz = (int)floorf(sz - cosf(a) * r);
                found = haven_fits(cx, cz, strict);
            }
    if (found) {
        int g = ground_top(cx, cz);
        clear_trees(cx, cz, HAVEN_YARD_X + 3);
        haven_build(cx, g, cz, 0);
        haven_x = cx;
        haven_y = g;
        haven_z = cz;
        count_lamps();
        world_changed = 1;
        printf("blocks: the Light stands at %d %d %d\n", cx, g, cz);
    } else {
        printf("blocks: no room near the start for the Light\n");
    }
    act_in(was);
}

/* The note of the station in the world, where it lies (it is put there
 * again whenever the world opens: notes are not kept by the save). */
static void haven_note(void) {
    if (haven_y < 0) return;
    int was = act_in(0);
    /* A station kept before its windows and hall were lit (twenty-third
     * round) gets them now: only where the old glass or ceiling still is. */
    int lit = 0;
    for (int dx = -HAVEN_WIDE; dx <= HAVEN_WIDE; dx++)
        for (int dz = -HAVEN_DEEP; dz <= HAVEN_DEEP; dz++)
            for (int dy = 1; dy <= HAVEN_TALL; dy++) {
                int x = haven_x + dx, y = haven_y + dy, z = haven_z + dz, want = haven_part(dx, dy, dz, 0), b = block_at(x, y, z);
                if ((want == LIT_WINDOW && b == GLASS) || (want == LAMP && b == CONCRETE)) {
                    world_put(x, y, z, want);
                    lit = 1;
                }
            }
    if (lit) {
        count_lamps();
        world_changed = 1;
    }
    note_x[NOTE_LIGHT] = haven_x + 5.5f;
    note_y[NOTE_LIGHT] = haven_y + 1.0f;
    note_z[NOTE_LIGHT] = haven_z + 1.5f;
    note_yaw[NOTE_LIGHT] = 0.4f;
    note_here[NOTE_LIGHT] = 1;
    act_in(was);
}

/* Where the k-th player stands on coming out by the rift of the station at
 * cx, g, cz: in its hall, round the rift, two steps from it (not back into it). */
static void haven_spot_at(int cx, int g, int cz, int k, float* x, float* y, float* z) {
    static const int at[8][2] = {{0, 2}, {1, 2}, {-1, 2}, {2, 1}, {-2, 1}, {0, -2}, {1, -2}, {-1, -2}};
    k = (k % 8 + 8) % 8;
    *x = cx + at[k][0] + 0.5f;
    *y = g + 1.0f;
    *z = cz + at[k][1] + 0.5f;
}

/* The same in the world's station, for those back from the other side. */
static void haven_spot(int k, float* x, float* y, float* z) { haven_spot_at(haven_x, haven_y, haven_z, k, x, y, z); }

/* Whether the player the rules act for walks into the rift of the station
 * where the rules act. */
static int haven_at_rift(void) {
    int cx, g, cz;
    if (!haven_in_place(&cx, &g, &cz)) return 0;
    float dx = cx + 0.5f - me->body.x, dz = cz + 0.5f - me->body.z;
    return dx * dx + dz * dz < 0.8f && me->body.y > g + 0.5f && me->body.y < g + 2.5f;
}
