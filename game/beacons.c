/* Wardlight: the beacons, their mist and the sanctuaries.
 * Part of the rules (sim.c): no drawing here. */

/* ---- Beacons: the world's goal ----------------------------------------- */

/* Five dark beacons stand on stone pillars in a ring around the start, where
 * the seed puts them (so saves need not keep where). Near an unlit one there
 * is a mist, where night creatures come out even by day. Lighting a beacon
 * (BEACON_COST) clears its mist, lights the blocks around it and keeps night
 * creatures beacon_radius(k) blocks away: around it is a sanctuary, free of mist and
 * lit even at night, whose edge night creatures do not cross. Lighting all
 * five finishes the world. A lit beacon grows (see Levels below): its
 * sanctuary reaches from 40 blocks up to 128. */
#define BEACONS 5
#define MIST_NEAR 22.0f /* thick mist this close to an unlit beacon */
#define MIST_FAR 40.0f  /* none beyond */
#define BEACON_LAMPS 2
#define BEACON_GLASS 3
/* Each dimension has its own (the world's are found by find_beacons; a
 * place with none has every beacon_y at -1 and no portal). */
static struct {
    int beacon_x[BEACONS], beacon_y[BEACONS], beacon_z[BEACONS]; /* beacon_y: -1 when missing */
    /* Beside each unlit beacon, a rift: a tear in the air where the mist of the
     * other side leaks through. Lighting the beacon seals it. Drawn as boxes. */
    float rift_x[BEACONS], rift_y[BEACONS], rift_z[BEACONS];
    /* The portal they came through, which no beacon closes: the way to the other
     * side. portal_here: there is one in this place. */
    float portal_x, portal_y, portal_z, portal_yaw;
    int portal_here;
} beacons_in[MAX_DIMS];
#define beacon_x (beacons_in[here_i].beacon_x)
#define beacon_y (beacons_in[here_i].beacon_y)
#define beacon_z (beacons_in[here_i].beacon_z)
#define rift_x (beacons_in[here_i].rift_x)
#define rift_y (beacons_in[here_i].rift_y)
#define rift_z (beacons_in[here_i].rift_z)
#define portal_x (beacons_in[here_i].portal_x)
#define portal_y (beacons_in[here_i].portal_y)
#define portal_z (beacons_in[here_i].portal_z)
#define portal_yaw (beacons_in[here_i].portal_yaw)
#define portal_here (beacons_in[here_i].portal_here)
/* On the other side, the hideout under the ground where Caio lives with a
 * Noc (survivors.c): nothing comes out of the mist close to it. */
static float hide_x, hide_y, hide_z;
static int hide_here;
#define HIDE_CALM 8.0f

static void beacon_spot(int k, int* x, int* z) {
    float a = k * 1.2566371f + rand01(world_seed, 5, 77) * 6.2831853f;
    float r = HEART_W * 0.36f; /* in the heart of the world, away from the start (world.c) */
    int bx = (int)(WX / 2 + cosf(a) * r), bz = (int)(WZ / 2 + sinf(a) * r);
    *x = bx < HEART_X0 + 8 ? HEART_X0 + 8 : bx > HEART_X0 + HEART_W - 9 ? HEART_X0 + HEART_W - 9 : bx;
    *z = bz < HEART_Z0 + 8 ? HEART_Z0 + 8 : bz > HEART_Z0 + HEART_W - 9 ? HEART_Z0 + HEART_W - 9 : bz;
}

static int ground_top(int x, int z); /* ruins.c */
static int tower_put(int x, int g, int z); /* plans.c */

/* Builds the beacons, dark, each in the Altamar's tower (plans.c), for new worlds and worlds saved before beacons
 * existed; where no tower fits, a pillar with the beacon on top, as every
 * world had before (and old worlds keep). */
static void place_beacons(void) {
    for (int k = 0; k < BEACONS; k++) {
        int x, z;
        beacon_spot(k, &x, &z);
        if (tower_put(x, ground_top(x, z), z)) continue;
        int y = WY - 7;
        while (y > 0 && (block_at(x, y, z) == AIR || block_at(x, y, z) == LEAVES || block_at(x, y, z) == WOOD)) y--;
        /* Clear any tree around, then the pillar and the beacon. */
        for (int dx = -2; dx <= 2; dx++)
            for (int dz = -2; dz <= 2; dz++)
                for (int dy = 1; dy <= 6 && y + dy < WY; dy++) {
                    int b = block_at(x + dx, y + dy, z + dz);
                    if (b == LEAVES || b == WOOD) world_put(x + dx, y + dy, z + dz, AIR);
                }
        for (int dy = 1; dy <= 3; dy++) world_put(x, y + dy, z, STONE_BRICKS);
        world_put(x, y + 4, z, BEACON_OFF);
    }
}

/* How far from its beacon a rift is, along x: out of the walls of the
 * Altamar's tower (plans.c, its balcony three blocks out), as of an old
 * world's pillar. */
#define RIFT_OUT 4

/* The top of the ground by beacon k, outside whatever it stands on (its
 * pillar, its tower): where its rift is, and what its survivors walk on. */
static int beacon_ground(int k) { return ground_top(beacon_x[k] + RIFT_OUT, beacon_z[k]); }

static void find_beacons(void) {
    for (int k = 0; k < BEACONS; k++) {
        beacon_spot(k, &beacon_x[k], &beacon_z[k]);
        beacon_y[k] = -1;
        for (int y = WY - 1; y >= 0 && beacon_y[k] < 0; y--) {
            int b = block_at(beacon_x[k], y, beacon_z[k]);
            if (b == BEACON_OFF || b == BEACON_ON) beacon_y[k] = y;
        }
        /* On the ground (a cave below it is not where it opens). */
        int rx = beacon_x[k] + RIFT_OUT, rz = beacon_z[k], y = WY - 1;
        while (y > 0 && (block_at(rx, y - 1, rz) == AIR || block_at(rx, y - 1, rz) == LEAVES)) y--;
        rift_x[k] = rx + 0.5f;
        rift_y[k] = (float)y;
        rift_z[k] = rz + 0.5f;
    }
}

/* The portal: between two beacons, nearer the start, where the seed puts it. */
static float portal_spot(int* x, int* z) {
    float a = 2.5f * 1.2566371f + rand01(world_seed, 5, 77) * 6.2831853f, r = HEART_W * 0.28f;
    *x = (int)(WX / 2 + cosf(a) * r);
    *z = (int)(WZ / 2 + sinf(a) * r);
    *x = *x < HEART_X0 + 4 ? HEART_X0 + 4 : *x > HEART_X0 + HEART_W - 5 ? HEART_X0 + HEART_W - 5 : *x;
    *z = *z < HEART_Z0 + 4 ? HEART_Z0 + 4 : *z > HEART_Z0 + HEART_W - 5 ? HEART_Z0 + HEART_W - 5 : *z;
    return a;
}

/* Clears trees around x, z, so what stands there can be seen. */
static void clear_trees(int x, int z, int r) {
    for (int dx = -r; dx <= r; dx++)
        for (int dz = -r; dz <= r; dz++)
            for (int y = 1; y < WY; y++) {
                int cx = x + dx, cz = z + dz;
                if (cx < 0 || cz < 0 || cx >= WX || cz >= WZ) continue;
                if (block_at(cx, y, cz) == LEAVES || block_at(cx, y, cz) == WOOD) world_put(cx, y, cz, AIR);
            }
}

static void find_portal(void) {
    int x, z;
    float a = portal_spot(&x, &z);
    int y = WY - 1;
    while (y > 0 && (block_at(x, y, z) == AIR || block_at(x, y, z) == LEAVES || block_at(x, y, z) == WOOD)) y--;
    portal_x = x + 0.5f;
    portal_y = y + 1.0f;
    portal_z = z + 0.5f;
    portal_yaw = a;
    portal_here = 1;
}

static int beacon_lit(int k) {
    return beacon_y[k] >= 0 && block_at(beacon_x[k], beacon_y[k], beacon_z[k]) == BEACON_ON;
}

static int beacons_present(void) {
    int n = 0;
    for (int k = 0; k < BEACONS; k++) n += beacon_y[k] >= 0;
    return n;
}

static int beacons_lit(void) {
    int n = 0;
    for (int k = 0; k < BEACONS; k++) n += beacon_lit(k);
    return n;
}

/* The unlit beacon nearest to x, z (or -1), and its distance in *d. */
static int nearest_unlit(float x, float z, float* d) {
    int best = -1;
    *d = 1e9f;
    for (int k = 0; k < BEACONS; k++) {
        if (beacon_y[k] < 0 || beacon_lit(k)) continue;
        float dx = beacon_x[k] + 0.5f - x, dz = beacon_z[k] + 0.5f - z, dist = sqrtf(dx * dx + dz * dz);
        if (dist < *d) { *d = dist; best = k; }
    }
    return best;
}

/* ---- Levels: sanctuaries that grow ------------------------------------- */

/* A lit beacon grows: each level reaches
 * farther, for the mist, the night creatures, the sanctuary and the build
 * zone alike. It climbs with people living there and an offering (wards.c),
 * and never shrinks; a beacon that goes out keeps its level for when it is
 * lit again. Its edge moves from the old radius to the new one over
 * WARD_GROW_SECONDS of play. The Lamp-post, a beacon of our own, will climb
 * the same steps from the first. Only the world's beacons grow. */
#define WARD_STEPS 5
static const float ward_radii[WARD_STEPS] = {16, 40, 64, 96, 128};
#define BEACON_LEVELS 4         /* a beacon's levels: steps 1 (40) to 4 (128) of ward_radii */
#define WARD_GROW_SECONDS 60.0f /* from one radius to the next */
#define WARD_FADE 10.0f         /* the sanctuary thins out over this much of its edge */
#define WARD_MAX 128.0f         /* the farthest any reaches */

/* How far a ward at step [step] of ward_radii reaches now, having grown to
 * it at [grew_at] (play_seconds; -1: long ago, or never grown). */
static float ward_radius_now(int step, float grew_at) {
    step = step < 0 ? 0 : step >= WARD_STEPS ? WARD_STEPS - 1 : step;
    float r = ward_radii[step];
    if (step > 0 && grew_at >= 0) {
        float t = (play_seconds - grew_at) / WARD_GROW_SECONDS;
        if (t < 1) r = ward_radii[step - 1] + (r - ward_radii[step - 1]) * (t < 0 ? 0 : t);
    }
    return r;
}

/* How far beacon k's sanctuary reaches now (0: not lit). */
static float beacon_radius(int k) {
    if (!beacon_lit(k)) return 0;
    int level = at_home ? beacon_level[k] : 1;
    level = level < 1 ? 1 : level > BEACON_LEVELS ? BEACON_LEVELS : level;
    return ward_radius_now(level, at_home ? beacon_grew_at[k] : -1);
}

/* How far Lamp-post i's sanctuary reaches now (0: none). A Lamp-post
 * (Candeia, wards.c) is a beacon of the players' own, only in the world:
 * the same steps, from the first (16 blocks). */
static float lamppost_radius(int i) {
    if (!at_home || i < 0 || i >= LAMPPOSTS_MOST || !lamppost_here[i]) return 0;
    return ward_radius_now(lamppost_level[i], lamppost_grew_at[i]);
}

/* Whether x, z may be inside Lamp-post i's sanctuary: nearer than its
 * level's full reach, which it never passes while it grows. Asked before
 * working out the reach now, so the far ones (most of 256) cost a
 * subtraction or two. */
static int lamppost_may_reach(int i, float x, float z) {
    int step = lamppost_level[i] < 0 ? 0 : lamppost_level[i] >= WARD_STEPS ? WARD_STEPS - 1 : lamppost_level[i];
    float r = ward_radii[step], dx = lamppost_x[i] + 0.5f - x, dz = lamppost_z[i] + 0.5f - z;
    return dx > -r && dx < r && dz > -r && dz < r && dx * dx + dz * dz < r * r;
}

/* How deep x, z is in a sanctuary of radius r round cx, cz: 1 well inside,
 * fading to 0 at its edge. */
static float ward_depth(float cx, float cz, float r, float x, float z) {
    float dx = cx - x, dz = cz - z, d2 = dx * dx + dz * dz;
    if (r <= 0 || d2 >= r * r) return 0;
    float t = (sqrtf(d2) - (r - WARD_FADE)) / WARD_FADE;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    return 1 - t * t * (3 - 2 * t);
}

/* Lit beacons' and Lamp-posts' sanctuaries: 1 well inside one, fading to
 * 0 at its edge (where two meet, the deeper of the two). */
static const uint16_t* zones_near(float x, float z, int* n); /* zones.c */

static float sanctuary_at(float x, float z) {
    step_asks[ASK_SANCTUARY]++;
    if (away) return 0;
    float best = 0;
    for (int k = 0; k < BEACONS; k++) best = fmaxf(best, ward_depth(beacon_x[k] + 0.5f, beacon_z[k] + 0.5f, beacon_radius(k), x, z));
    int n;
    const uint16_t* near = at_home ? zones_near(x, z, &n) : NULL; /* only those that may reach here (the zone map) */
    for (int k = 0; at_home && (near ? k < n : k < LAMPPOSTS_MOST) && best < 1; k++) {
        int i = near ? near[k] : k;
        if (lamppost_here[i] && lamppost_may_reach(i, x, z)) best = fmaxf(best, ward_depth(lamppost_x[i] + 0.5f, lamppost_z[i] + 0.5f, lamppost_radius(i), x, z));
    }
    return best;
}

static float haven_clear(float x, float z); /* haven.c: the Light keeps the mist out */

/* How thick the mist is at x, z: 1 near an unlit beacon, 0 away from them
 * and inside a lit beacon's sanctuary or round the Light. */
static float mist_given(float x, float z, float sanctuary);

static float mist_at(float x, float z) { return mist_given(x, z, -1); }

/* mist_at, with how deep x, z is in a sanctuary already known (or -1: not yet). */
static float mist_given(float x, float z, float sanctuary) {
    step_asks[ASK_MIST]++;
    if (away) return 1 - haven_clear(x, z);
    float d;
    if (nearest_unlit(x, z, &d) < 0) return 0;
    float t = (d - MIST_NEAR) / (MIST_FAR - MIST_NEAR);
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    return (1 - t * t * (3 - 2 * t)) * (1 - (sanctuary < 0 ? sanctuary_at(x, z) : sanctuary)) * (1 - haven_clear(x, z));
}

/* Whether a lit beacon, a Lamp-post (or the Light) keeps night creatures away from x, z. */
static int calm_at(float x, float z) {
    step_asks[ASK_CALM]++;
    if (haven_clear(x, z) >= 1) return 1;
    if (away && hide_here) {
        float dx = hide_x - x, dz = hide_z - z;
        return dx * dx + dz * dz < HIDE_CALM * HIDE_CALM;
    }
    for (int k = 0; k < BEACONS; k++) {
        float r = beacon_radius(k);
        float dx = beacon_x[k] + 0.5f - x, dz = beacon_z[k] + 0.5f - z;
        if (r > 0 && dx * dx + dz * dz < r * r) return 1;
    }
    int n;
    const uint16_t* near = at_home ? zones_near(x, z, &n) : NULL; /* the zone map */
    for (int k = 0; at_home && (near ? k < n : k < LAMPPOSTS_MOST); k++) {
        int i = near ? near[k] : k;
        if (!lamppost_here[i] || !lamppost_may_reach(i, x, z)) continue;
        float r = lamppost_radius(i), dx = lamppost_x[i] + 0.5f - x, dz = lamppost_z[i] + 0.5f - z;
        if (dx * dx + dz * dz < r * r) return 1;
    }
    return 0;
}
