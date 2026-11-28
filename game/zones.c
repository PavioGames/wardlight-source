/* Wardlight: the zone map: for each chunk of
 * the world, the Lamp-posts whose sanctuary may reach into it, so that
 * sanctuary_at, calm_at and the build zone (build_zone_at) look at those
 * few, not at every Lamp-post, and cost the same with ten or a thousand.
 * The beacons are five and the Light one: they are still asked directly.
 *
 * A Lamp-post is listed in every chunk its level's full reach (ward_radii)
 * touches: it never reaches farther while it grows, so the list holds
 * every one that can answer, and the questions work out the exact answer
 * among them as before (the same answer, in the same order: the lists go
 * by index). The map is made again only when a ward changed
 * (wards_changes: set_block, a level grown), or when what the rules hold
 * of the Lamp-posts is no longer what it was made from: zones_check, once
 * a step and on a client after each state, compares it (a save opened,
 * the host's state). Part of the rules (sim.c): no drawing here. */

#define ZONE_CELLS (MAX_CHUNKS * MAX_CHUNKS)

static struct {
    int made, side;             /* made for a world of side chunks */
    uint32_t wards;             /* wards_changes when it was made */
    uint32_t start[ZONE_CELLS + 1]; /* chunk ci * side + cj: its list is entries start[c] to start[c + 1] */
    uint16_t* entries;          /* Lamp-post indices, by chunk, each chunk's in index order */
    size_t room;                /* entries there is room for */
    int made_from[4][LAMPPOSTS_MOST]; /* here, x, z and level of each, as the map was made from them */
} zones;

/* How far Lamp-post i may ever reach at its level (its sanctuary grows to it). */
static float lamppost_reach(int i) {
    int step = lamppost_level[i] < 0 ? 0 : lamppost_level[i] >= WARD_STEPS ? WARD_STEPS - 1 : lamppost_level[i];
    return ward_radii[step];
}

/* The chunks Lamp-post i may reach, as ci0..ci1 and cj0..cj1 (none: ci0 > ci1). */
static void lamppost_chunks(int i, int side, int* ci0, int* ci1, int* cj0, int* cj1) {
    float r = lamppost_reach(i), cx = lamppost_x[i] + 0.5f, cz = lamppost_z[i] + 0.5f;
    *ci0 = (int)floorf((cx - r) / CHUNK), *ci1 = (int)floorf((cx + r) / CHUNK);
    *cj0 = (int)floorf((cz - r) / CHUNK), *cj1 = (int)floorf((cz + r) / CHUNK);
    *ci0 = *ci0 < 0 ? 0 : *ci0, *cj0 = *cj0 < 0 ? 0 : *cj0;
    *ci1 = *ci1 >= side ? side - 1 : *ci1, *cj1 = *cj1 >= side ? side - 1 : *cj1;
}

/* Makes the map again from the Lamp-posts as they are (the world's). */
static void zones_make(void) {
    int side = world_chunks < 1 ? 1 : world_chunks > MAX_CHUNKS ? MAX_CHUNKS : world_chunks;
    memset(zones.start, 0, sizeof zones.start);
    /* How many in each chunk (counted one place on), then where each chunk's list starts. */
    for (int i = 0; i < LAMPPOSTS_MOST; i++) {
        if (!lamppost_here[i]) continue;
        int ci0, ci1, cj0, cj1;
        lamppost_chunks(i, side, &ci0, &ci1, &cj0, &cj1);
        for (int ci = ci0; ci <= ci1; ci++)
            for (int cj = cj0; cj <= cj1; cj++) zones.start[ci * side + cj + 1]++;
    }
    for (int c = 0; c < side * side; c++) zones.start[c + 1] += zones.start[c];
    size_t total = zones.start[side * side];
    if (total > zones.room) {
        uint16_t* more = realloc(zones.entries, total * sizeof *more);
        if (!more) { /* no room: no map, and every question goes through them all */
            zones.made = 0;
            return;
        }
        zones.entries = more;
        zones.room = total;
    }
    static uint32_t at[ZONE_CELLS];
    memcpy(at, zones.start, (size_t)side * side * sizeof at[0]);
    for (int i = 0; i < LAMPPOSTS_MOST; i++) {
        if (!lamppost_here[i]) continue;
        int ci0, ci1, cj0, cj1;
        lamppost_chunks(i, side, &ci0, &ci1, &cj0, &cj1);
        for (int ci = ci0; ci <= ci1; ci++)
            for (int cj = cj0; cj <= cj1; cj++) zones.entries[at[ci * side + cj]++] = (uint16_t)i;
    }
    memcpy(zones.made_from[0], lamppost_here, sizeof zones.made_from[0]);
    memcpy(zones.made_from[1], lamppost_x, sizeof zones.made_from[1]);
    memcpy(zones.made_from[2], lamppost_z, sizeof zones.made_from[2]);
    memcpy(zones.made_from[3], lamppost_level, sizeof zones.made_from[3]);
    zones.side = side;
    zones.wards = wards_changes;
    zones.made = 1;
}

/* Whether the Lamp-posts are still what the map was made from; when not
 * (changed by something that does not say so: a save opened, a host's
 * state), wards_changes moves on, so the map and the mist remembered for
 * each player are made again. */
static void zones_check(void) {
    if (!zones.made) return;
    if (memcmp(zones.made_from[0], lamppost_here, sizeof zones.made_from[0]) ||
        memcmp(zones.made_from[1], lamppost_x, sizeof zones.made_from[1]) ||
        memcmp(zones.made_from[2], lamppost_z, sizeof zones.made_from[2]) ||
        memcmp(zones.made_from[3], lamppost_level, sizeof zones.made_from[3]))
        wards_changes++;
}

static int zones_off; /* the tests turn the map off, to compare */

/* The Lamp-posts that may reach x, z of the world: *n of them, in index
 * order. NULL when there is no map for it (x, z outside the world, no
 * room, or the map turned off): then the question goes through them all. */
static const uint16_t* zones_near(float x, float z, int* n) {
    *n = 0;
    if (zones_off || !at_home) return NULL;
    if (!zones.made || zones.wards != wards_changes || zones.side != world_chunks) zones_make();
    if (!zones.made) return NULL;
    int ci = (int)floorf(x / CHUNK), cj = (int)floorf(z / CHUNK);
    if (x < 0 || z < 0 || ci >= zones.side || cj >= zones.side) return NULL;
    int c = ci * zones.side + cj;
    *n = (int)(zones.start[c + 1] - zones.start[c]);
    static const uint16_t none[1]; /* an empty list is still a list: with no entries made, not NULL (which would mean "ask them all") */
    return *n > 0 && zones.entries ? zones.entries + zones.start[c] : none;
}
