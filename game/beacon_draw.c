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
