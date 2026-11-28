/* Wardlight: the sanctuaries that grow.
 * A lit beacon climbs a level (beacons.c, Levels) when enough people live in
 * its sanctuary and a player offers it what that level asks, a material of
 * each part of the story: glass (surviving), shade (the other side) and
 * the Porteiro's crystal shards (the laboratory, lab.c). Place on a lit beacon offers it from the
 * bag; the screen says what grew, or what is missing. In creative it grows
 * at once. The Lamp-post (Candeia), a beacon of the players' own, climbs
 * the same steps from one lower with dearer offerings: placed anywhere in the world, it keeps creatures off and the mist
 * out as a beacon does (beacons.c, Levels), and breaking it takes it away.
 * Part of the rules (sim.c): no drawing here. */

/* What a level asks: an offering (thing, how many) and people living there. */
typedef struct {
    int thing, count, residents;
} WardStep;
/* Beacon levels, by the level reached; the first is where a beacon starts. */
static const WardStep beacon_steps[BEACON_LEVELS + 1] = {
    {0, 0, 0}, {0, 0, 0}, {GLASS, 16, 3}, {SHADE, 8, 5}, {CRYSTAL_SHARDS, 4, 7},
};
/* Lamp-post levels: one more at the start (16 blocks), and twice the
 * offering, so that a beacon stays the shorter way. */
static const WardStep lamppost_steps[WARD_STEPS] = {
    {0, 0, 0}, {GLASS, 16, 0}, {GLASS, 32, 3}, {SHADE, 16, 5}, {CRYSTAL_SHARDS, 8, 7},
};
#define LAMPPOST_TOP (WARD_STEPS - 1)
#define WARD_SAID_LAMPPOST 0x4000 /* in a notice's number: a Lamp-post's, not a beacon's */

static int society_people(int s);   /* society.c */
static void society_place_gone(int s);
static void society_lampposts_cleared(void);
static void society_saw(int thing, float x, float z);

/* The people living in beacon k's sanctuary: those who have come, Caio
 * once he is home with his mother, and those the society brought after
 * them (society.c). */
static int beacon_residents(int k) {
    return arrived(k) + (caio_home() && joana_beacon() == k) + society_people(k);
}

/* The world's beacon whose block is at x, z, or -1. */
static int beacon_index_at(int x, int z) {
    for (int k = 0; k < BEACONS; k++)
        if (beacon_y[k] >= 0 && beacon_x[k] == x && beacon_z[k] == z) return k;
    return -1;
}

/* The player the rules act for offers what [steps] asks for the level
 * after *level (no further than top): people living there and an offering
 * from the bag. Returns whether it grew; either way their screen says (a
 * Lamp-post's notices carry WARD_SAID_LAMPPOST). */
static int ward_offer(const WardStep* steps, int top, int* level, float* grew_at, int people, int lamp, float x, float y,
                      float z, uint32_t tick) {
    int mark = lamp ? WARD_SAID_LAMPPOST : 0;
    if (*level >= top) {
        portal_tell(me, PORTAL_SAID_BEACON_TOP, lamp ? mark : -1);
        return 0;
    }
    const WardStep* step = &steps[*level + 1];
    if (!creative && people < step->residents) {
        portal_tell(me, PORTAL_SAID_BEACON_PEOPLE, mark | ((people > 6 ? 6 : people) * 8 + step->residents));
        return 0;
    }
    if (!creative && me->inventory[step->thing] < step->count) {
        portal_tell(me, PORTAL_SAID_BEACON_OFFER, mark | (step->count * 64 + palette_index(step->thing)));
        return 0;
    }
    if (!creative) me->inventory[step->thing] -= step->count;
    *level += 1;
    *grew_at = play_seconds;
    wards_changes++;
    portal_tell(me, PORTAL_SAID_BEACON_GREW, mark | (int)ward_radii[*level]);
    static const float beam[3] = {0.75f, 0.97f, 1.0f};
    spawn_puff(x, y, z, beam, 32, tick);
    if (has_sound(SND_BEACON_ON)) play_at(SND_BEACON_ON, &me->body, x, y, z, lamp ? 0.6f : 0.8f);
    printf("blocks: a %s grew to %.0f blocks\n", lamp ? "Lamp-post" : "beacon", ward_radii[*level]);
    return 1;
}

/* The player the rules act for offers lit beacon k what its next level
 * asks. Returns whether it grew. */
static int beacon_offer(int k, uint32_t tick) {
    if (!at_home || k < 0 || !beacon_lit(k)) return 0;
    if (beacon_level[k] < 1) beacon_level[k] = 1;
    return ward_offer(beacon_steps, BEACON_LEVELS, &beacon_level[k], &beacon_grew_at[k], beacon_residents(k), 0,
                      beacon_x[k] + 0.5f, beacon_y[k] + 0.8f, beacon_z[k] + 0.5f, tick);
}

/* ---- Lamp-posts ----------------------------------------------------------- */

static void reset_lampposts(void) {
    society_lampposts_cleared(); /* nobody lives by one that is not there */
    memset(lamppost_here, 0, sizeof lamppost_here);
    memset(lamppost_people, 0, sizeof lamppost_people);
    wards_changes++;
}

/* The Lamp-post whose block is at x, y, z of the world, or -1. */
static int lamppost_at(int x, int y, int z) {
    for (int i = 0; i < LAMPPOSTS_MOST; i++)
        if (lamppost_here[i] && lamppost_x[i] == x && lamppost_y[i] == y && lamppost_z[i] == z) return i;
    return -1;
}

/* ---- Residents ------------------------------------------------------------- */

/* Who lives by a Lamp-post: the people of the society (society.c) whose
 * home it is, counted in lamppost_people. They come each morning while
 * its land has room, and when it is broken they go elsewhere or back to
 * hiding. A survivor of a beacon lives at that beacon, not by a
 * Lamp-post near it. */
static int lamppost_residents(int i) { return i >= 0 && i < LAMPPOSTS_MOST && lamppost_here[i] ? lamppost_people[i] : 0; }

/* A block changed at x, y, z (set_block): a Lamp-post put there in the
 * world starts at its first level; one broken is gone, its level with it.
 * Past LAMPPOSTS_MOST, a new one is only a lamp. */
static void lamppost_changed(int x, int y, int z, int old, int b) {
    if (!at_home || old == b) return;
    if (old == LAMPPOST) {
        int i = lamppost_at(x, y, z);
        if (i >= 0) society_place_gone(BEACONS + i); /* its people go first, from where it stood */
        if (i >= 0) lamppost_here[i] = 0;
    }
    if (b == LAMPPOST && lamppost_at(x, y, z) < 0)
        for (int i = 0; i < LAMPPOSTS_MOST; i++)
            if (!lamppost_here[i]) {
                lamppost_here[i] = 1;
                lamppost_x[i] = x, lamppost_y[i] = y, lamppost_z[i] = z;
                lamppost_level[i] = 0;
                lamppost_people[i] = 0;
                lamppost_grew_at[i] = -1;
                society_place_gone(BEACONS + i); /* a new account */
                society_saw(LAMPPOST, x + 0.5f, z + 0.5f); /* who sees one put learns how it is done */
                break;
            }
}

/* The player the rules act for offers Lamp-post i what its next level asks. */
static int lamppost_offer(int i, uint32_t tick) {
    if (!at_home || i < 0 || i >= LAMPPOSTS_MOST || !lamppost_here[i]) return 0;
    return ward_offer(lamppost_steps, LAMPPOST_TOP, &lamppost_level[i], &lamppost_grew_at[i], lamppost_residents(i), 1,
                      lamppost_x[i] + 0.5f, lamppost_y[i] + 0.8f, lamppost_z[i] + 0.5f, tick);
}
