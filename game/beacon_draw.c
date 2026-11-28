/* Wardlight: the beacons seen from afar: past where the world is drawn, a beacon's tower (plans.c,
 * beacon_tower_plan) still shows as its silhouette over the mist and the
 * fog, and its lamp room glows at the top while it is lit; an old world's
 * beacon on its pillar shows as that pillar and its lamp. A few boxes for
 * each, with the creatures' (boxes.c): they glow through the fog
 * (BOX_GLOW, red above 3.5), and one farther than the world drawn is
 * pulled in along the line from the eye, its size with it, so it covers
 * the same of the screen and stays inside what the view draws. The
 * rotating beam waits for the air pass's budget
 * (section 46). Drawing only: the rules do not need it.
 * Part of the game's one translation unit: included by blocks.c, in its
 * order (see the list there). */

#define BEACON_FAR_FROM 0.8f /* of the view's reach: from here on the silhouette shows */
#define BEACON_FAR_BOXES 6   /* boxes a beacon takes, at the most */

/* What a beacon k of the place on the screen is, looked at again every so
 * often: its floor (the tower's foot, or the pillar's) and whether it
 * stands on a tower. */
typedef struct {
    int y, floor, tower;
} BeaconShape;

/* The block at x, y, z if its column is in memory, else -1: a far one is
 * not made or brought back for a look (a client may not have it at all). */
static int beacon_block(int x, int y, int z) {
    if (x < 0 || z < 0 || x >= WX || z >= WZ || y < 0 || y >= WY) return AIR;
    return slot_seen(this_dim, x / CHUNK, z / CHUNK)->column ? block_at(x, y, z) : -1;
}

static void beacon_shape(int k, BeaconShape* s) {
    int x = beacon_x[k], y = beacon_y[k], z = beacon_z[k];
    if (beacon_block(x, y, z) < 0) { /* not in memory: as it was last seen, or as a world of its height has it */
        if (s->y != y) s->y = y, s->tower = WY > WY_BEFORE_28, s->floor = y - (s->tower ? TOWER_TALL - 3 : 3);
        return;
    }
    s->y = y;
    s->tower = block_at(x, y - 1, z) == METAL && block_at(x, y - 2, z) == METAL; /* the deck and the pillar under the lamp */
    int f = y - 1;
    if (s->tower)
        while (f > 0 && f > y - TOWER_TALL && block_at(x, f - 1, z) == METAL) f--; /* down the pillar to the floor */
    else
        while (f > 0 && f > y - 6 && block_at(x, f - 1, z) == STONE_BRICKS) f--;
    s->floor = f;
}

/* One box of a beacon's silhouette: its middle and half size, pulled in by
 * [s] toward the eye e, its yaw and its colour (already as BOX_GLOW). */
static int beacon_box(float (*out)[INSTANCE_FLOATS], int n, const float* e, float s, float x, float y, float z,
                      float hx, float hy, float hz, float yaw, const float* c) {
    float box[INSTANCE_FLOATS] = {e[0] + (x - e[0]) * s, e[1] + (y - e[1]) * s, e[2] + (z - e[2]) * s,
                                  hx * s, hy * s, hz * s, yaw, c[0], c[1], c[2], 0};
    memcpy(out[n], box, sizeof box);
    return n + 1;
}

/* The silhouettes of the place's beacons farther than BEACON_FAR_FROM of
 * [far] from the eye e, into out at n; sky is the fog's colour (the
 * silhouette is a darker shade of it, at any time of day), shapes what
 * each beacon is. Returns the new n. */
static int beacons_far(float (*out)[INSTANCE_FLOATS], int n, const float* e, float far, const float* sky, const BeaconShape* shapes) {
    const float body[3] = {4 + sky[0] * 0.45f, 4 + sky[1] * 0.45f, 4 + sky[2] * 0.5f};
    const float glass[3] = {4 + sky[0] * 0.3f, 4 + sky[1] * 0.32f, 4 + sky[2] * 0.4f};
    const float lamp[3] = {5.0f, 4.86f, 4.6f};
    for (int k = 0; k < BEACONS; k++) {
        const BeaconShape* b = &shapes[k];
        if (beacon_y[k] < 0 || b->y != beacon_y[k]) continue;
        float x = beacon_x[k] + 0.5f, z = beacon_z[k] + 0.5f, dx = x - e[0], dz = z - e[2], d = sqrtf(dx * dx + dz * dz);
        if (d < far * BEACON_FAR_FROM) continue; /* the world's own blocks show it */
        float s = d > far * 0.9f ? far * 0.9f / d : 1.0f; /* pulled in, past what the view draws */
        int lit = beacon_block(beacon_x[k], beacon_y[k], beacon_z[k]) == BEACON_ON; /* not in memory: shown unlit */
        float top = (float)b->y, foot = (float)b->floor;
        if (b->tower) { /* round: two squares a quarter turned apart, a hair wider than its walls so it covers them in the fog */
            float mid = (foot + top - 1) / 2, half = (top - 1 - foot) / 2;
            n = beacon_box(out, n, e, s, x, mid, z, 2.55f, half, 2.55f, 0, body);
            n = beacon_box(out, n, e, s, x, mid, z, 2.2f, half, 2.2f, 0.785f, body);
            n = beacon_box(out, n, e, s, x, top - 0.45f, z, 3.2f, 0.12f, 3.2f, 0.785f, body); /* the deck */
            n = beacon_box(out, n, e, s, x, top + 1, z, 2.5f, 1.0f, 2.5f, 0.785f, lit ? lamp : glass); /* the lamp room */
            n = beacon_box(out, n, e, s, x, top + 2.6f, z, 2.2f, 0.4f, 2.2f, 0.785f, body); /* the roof and its tip */
            n = beacon_box(out, n, e, s, x, top + 3.4f, z, 0.35f, 0.4f, 0.35f, 0, body);
        } else { /* an old world's pillar and its lamp */
            n = beacon_box(out, n, e, s, x, (foot + top) / 2, z, 0.55f, (top - foot) / 2, 0.55f, 0, body);
            n = beacon_box(out, n, e, s, x, top + 0.5f, z, 0.55f, 0.55f, 0.55f, 0, lit ? lamp : glass);
        }
    }
    return n;
}

/* ---- The beam ------------------------------------------------------------- */

/* For the finest graphics, at night: from each lit beacon's lamp room, two
 * beams of light turning together (BEAM_TURN seconds a turn), each a long
 * quad that faces the eye along its length, widening from the lamp and
 * fading out along it and to its sides; added to the picture (what is
 * behind shows through, brighter), with the world's depth in front. A
 * beacon past the view's reach has its beam pulled in with its silhouette.
 * A few quads: its cost is the pixels it covers. */
#define BEAM_TURN 12.0f    /* seconds a turn */
#define BEAM_LONG 44.0f    /* blocks, from the lamp */
#define BEAM_FLOATS 5      /* a vertex: x, y, z, how far along (0 to 1), across (-1 to 1) */
#define BEAM_VERTICES (BEACONS * 2 * 6)

/* One beam from p (the lamp) along the flat direction dx, dz, long, its
 * half width w0 at the lamp and w1 at its end, facing the eye e. */
static int beam_quad(float (*out)[BEAM_FLOATS], int n, const float* e, const float* p, float dx, float dz, float lng, float w0, float w1) {
    float q[3] = {p[0] + dx * lng, p[1], p[2] + dz * lng}, side[2][3];
    const float* at[2] = {p, q};
    for (int k = 0; k < 2; k++) { /* across the beam, square to it and to the line from the eye */
        float tx = at[k][0] - e[0], ty = at[k][1] - e[1], tz = at[k][2] - e[2];
        float sx = -dz * ty, sy = dz * tx - dx * tz, sz = dx * ty; /* (dx, 0, dz) x (tx, ty, tz) */
        float len = sqrtf(sx * sx + sy * sy + sz * sz);
        if (len < 1e-4f) sx = -dz, sy = 0, sz = dx, len = 1;
        float w = k ? w1 : w0;
        side[k][0] = sx / len * w, side[k][1] = sy / len * w, side[k][2] = sz / len * w;
    }
    const float corner[6][2] = {{0, -1}, {1, -1}, {1, 1}, {0, -1}, {1, 1}, {0, 1}};
    for (int v = 0; v < 6; v++) {
        int k = (int)corner[v][0];
        float s = corner[v][1], *o = out[n + v];
        for (int a = 0; a < 3; a++) o[a] = at[k][a] + side[k][a] * s;
        o[3] = (float)k, o[4] = s;
    }
    return n + 6;
}

/* The beams of the place's lit beacons into out (BEAM_VERTICES), turned to
 * [t] seconds, for the eye e and the view's reach [far]. Returns the
 * vertices. */
static int beacon_beams(float (*out)[BEAM_FLOATS], const float* e, float far, float t) {
    int n = 0;
    for (int k = 0; k < BEACONS; k++) {
        if (beacon_y[k] < 0 || beacon_block(beacon_x[k], beacon_y[k], beacon_z[k]) != BEACON_ON) continue;
        float lamp[3] = {beacon_x[k] + 0.5f, beacon_y[k] + 1.0f, beacon_z[k] + 0.5f};
        float dx = lamp[0] - e[0], dz = lamp[2] - e[2], d = sqrtf(dx * dx + dz * dz);
        float s = d > far * 0.9f ? far * 0.9f / d : 1.0f; /* pulled in, as its silhouette */
        float p[3] = {e[0] + (lamp[0] - e[0]) * s, e[1] + (lamp[1] - e[1]) * s, e[2] + (lamp[2] - e[2]) * s};
        float a = t * (6.2831853f / BEAM_TURN) + k * 1.3f;
        for (int side = 0; side < 2; side++) {
            float ax = sinf(a + side * 3.14159265f), az = -cosf(a + side * 3.14159265f);
            n = beam_quad(out, n, e, p, ax, az, BEAM_LONG * s, 0.45f * s, 3.2f * s);
        }
    }
    return n;
}
