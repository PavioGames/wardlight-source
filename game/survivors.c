/* Wardlight: the survivors who come to live in the sanctuaries.
 * Part of the rules (sim.c): no drawing here. */

/* ---- Survivors -------------------------------------------------------- */

/* A lit beacon becomes a sanctuary, and people who were hiding come to it.
 * From the first morning after a beacon is
 * lit, two a day walk in from the edge until its group is complete.
 *
 * Each sanctuary's group is the fixed cast of the notes, by the order the
 * beacons were lit (so the story is told in the same order in any world),
 * then one to three people drawn from the seed. Nothing about them needs
 * saving but when each beacon was lit (lit_at, in SurvivalSave): who is
 * there follows from it and the day. Their places are not saved either:
 * they walk about the beacon by day and sit around a campfire at night,
 * which the first to arrive builds.
 *
 * What they say is not here: talking to one gives whoever shows the screen
 * who it is and what about (io->talk_*), and the app picks the words. */

/* The fixed cast. Caio is on the other side, hidden
 * with the Nocs; once the player finds him there he comes to his mother's
 * sanctuary (see Caio below). */
enum { CAST_JORGE, CAST_MARTA, CAST_JOANA, CAST_HELIO, CAST_LUCAS, CAST_PEDRO, CAST_MARCIO, CAST_ANA, CAST_TEIXEIRA,
       CAST_CAIO, CAST_COUNT };
#define SURVIVOR_DRAWN CAST_COUNT /* who: a person drawn from the seed */

/* What a survivor talks about. The app keeps the same list (SurvivorLines.kt). */
/* From TALK_NAME on, the answers to what the player says aloud (voice.c);
 * from TALK_NEED_FOOD to TALK_NEED_SAFETY, one of the society says what
 * they need (society.c, Needs): TALK_NEED + NEED_* - 1. TALK_FAR is said
 * to a player too far to be heard well (voice.c). TALK_GOSSIP and from
 * TALK_GOSSIP_HELP to TALK_GOSSIP_TOLD_HELP, what they heard a player do;
 * TALK_CHAT and TALK_REPLY, and from TALK_CHAT_SICK on, what they say to
 * each other aloud for a player near to overhear; the rest, answers chosen
 * by how they are (society.c, Talk). The list only grows at the end (the
 * number crosses the network). */
enum { TALK_ARRIVE, TALK_HELLO, TALK_DAY, TALK_NIGHT, TALK_RUMOR, TALK_LIT, TALK_ASK, TALK_THANKS, TALK_TRADE, TALK_NOTE,
       TALK_REMEMBER, TALK_FOUND, TALK_REUNION, TALK_ACCEPT, TALK_REFUSE,
       TALK_NAME, TALK_HOW, TALK_NONEED, TALK_WORK, TALK_NOWORK, TALK_OK, TALK_WELCOME, TALK_HUH, TALK_NEED_FOOD,
       TALK_NEED_SHELTER, TALK_NEED_WARMTH, TALK_NEED_HYGIENE, TALK_NEED_COMFORT, TALK_NEED_SAFETY,
       TALK_LEARN, TALK_KNOWN, TALK_FAR, TALK_GOSSIP, TALK_CHAT, TALK_REPLY, TALK_GOSSIP_HELP, TALK_GOSSIP_TOLD,
       TALK_GOSSIP_TOLD_HELP, TALK_HELLO_FRIEND, TALK_HELLO_COLD, TALK_HOW_GOOD, TALK_HOW_BAD, TALK_HOW_SICK, TALK_CHAT_SICK,
       TALK_CHAT_TAKEN, TALK_CHAT_HUNGRY, TALK_CHAT_COLD, TALK_CHAT_PLAYER, TALK_CHAT_GOSSIP, TALK_CHAT_SAD, TALK_CHAT_GLAD,
       TALK_CHAT_COMFORT, TALK_CHAT_WOW, TALK_NEED_WORK, TALK_CRAFT_HEAT, TALK_TEACH_COOK, TALK_TEACH_GLASS,
       TALK_TEACH_SMITH, TALK_THINK, TALK_TAKEN_MIST, TALK_TAKEN_MONSTERS, TALK_FIRE_LIT, TALK_FIRE_OUT,
       TALK_KINDS };
#define TALK_NEED TALK_NEED_FOOD
#define TALK_NEED_LAST TALK_NEED_SAFETY
/* TALK_NEED_WORK: a builder, what a house going up waits for (society.c,
 * NEED_WORK; works.c); talk_of_need gives any need's line. TALK_CRAFT_HEAT:
 * one who knows a craft says their fire is not hot enough for it; from
 * TALK_TEACH_COOK to TALK_TEACH_SMITH, one teaches a player how their craft
 * is done (society.c, Crafts); TALK_TAKEN_MIST and TALK_TAKEN_MONSTERS, how
 * a village explains those taken at night, by what it saw (society.c);
 * TALK_FIRE_LIT and TALK_FIRE_OUT, what its people say of its great fire
 * (works.c). */
static int talk_of_need(int need); /* society.c */
static int talk_is_need(int kind) { return (kind >= TALK_NEED && kind <= TALK_NEED_LAST) || kind == TALK_NEED_WORK; }
/* Who speaks, as the screens are told it (Heard.who): past the drawn, one
 * of the society's (society.c), whom one may ask to take up some work. */
#define SURVIVOR_FOLK (SURVIVOR_DRAWN + 1)

/* Drawn people: a name, a trade, a temperament and a belief, each an index
 * into the app's lists (surv_names, surv_trades, surv_tempers, surv_beliefs). */
#define DRAWN_NAMES 24
#define DRAWN_TRADES 7
#define DRAWN_TEMPERS 5
#define DRAWN_BELIEFS 5

#define SOC_BODIES_MOST 64 /* people of the society with a body at once, at most (society.c, Bodies) */
#define SURVIVOR_GROUPS (BEACONS * 6 + 2) /* the most a group can be (2 + 3, Teixeira 1 + 3), and Caio */
#define MAX_SURVIVORS (SURVIVOR_GROUPS + SOC_BODIES_MOST) /* the groups first, then the society's bodies */
#define SURVIVOR_WANDER 12.0f /* how far from the beacon they walk by day */
#define SURVIVOR_ARRIVE_TIME 0.28f /* the morning hour they arrive at (0.25 is sunrise) */
#define SURVIVORS_A_DAY 2
#define CAIO_SLOT 7 /* Caio's place in his mother's group, past anyone drawn */

typedef struct {
    Creature body; /* where it is and how it moves (survivor_step) */
    int who;       /* CAST_* or SURVIVOR_DRAWN */
    int beacon;    /* its sanctuary */
    int slot;      /* its place in that sanctuary's group: who stays who when the list is made again */
    int name, trade, temper, belief; /* a drawn person's */
    int child;     /* drawn smaller */
    int arriving;  /* still walking in from the edge */
    int greeted;   /* talked to since it came */
    int seen_lit;  /* beacons lit when it last talked */
    int talks;     /* times talked to: which line comes next */
    float pause;   /* seconds standing still */
    float tx, tz;  /* where it walks to */
    float face;    /* while talking: the yaw towards the player */
    float talk_hold; /* seconds it keeps facing the player */
    float stuck;     /* seconds it has been walking without getting anywhere */
    float detour;    /* seconds left walking aside, round what blocks the way */
    int detour_side; /* which side: -1 or 1 */
    int tries;       /* times it got stuck on the way to where it stands */
    float lost;      /* seconds on the way to the fire with no way known */
    int said_note;   /* talked about their note, the one the player read */
    int traded_day;  /* 1 + the day it last traded (once a day) */
    int person;      /* 1 + who of the society (society.c) this body is; 0: one of a beacon's group */
} Survivor;

static Survivor survivors[MAX_SURVIVORS];
static int survivor_count;
/* Caio (see below). */
static Survivor caio_there; /* in the hideout, on the other side */
static int reunion_step;    /* 0: not yet; 1: running to each other; 2: together; 3: done */
static float reunion_timer;
_Static_assert(BEACONS == SAVED_BEACONS, "the save keeps when each beacon was lit");
static int fire_x[BEACONS], fire_y[BEACONS], fire_z[BEACONS]; /* each sanctuary's campfire; fire_y -1: none yet */
static int survivors_shown = -1; /* how many had arrived when the list was last made (-1: make it again) */
static uint32_t known_lit;        /* beacons whose lighting the survivors know about (bit k) */
static int known_lit_set;         /* known_lit was taken from the world as it opened */
static int fire_day[BEACONS];     /* the day a missing fire was last looked at */
/* The way to each fire (build_field): steps from each place around the beacon. */
#define FIELD_R 34 /* covers where newcomers walk in from */
#define FIELD_W (2 * FIELD_R + 1)
#define NO_WAY 255
static uint8_t field[BEACONS][FIELD_W][FIELD_W];
static int16_t field_feet[BEACONS][FIELD_W][FIELD_W];
static float field_age[BEACONS] = {1e9f, 1e9f, 1e9f, 1e9f, 1e9f};
static void build_field(int k);
static int way_to_fire(int k, float x, float z, float* nx, float* nz);
static int feet_at(int x, int z);

/* The order beacon k was lit in (0: first), or -1 if it is not lit. Beacons
 * lit before this was kept count as lit first, in their own order. */
static int lit_order(int k) {
    if (!beacon_lit(k)) return -1;
    int order = 0;
    for (int j = 0; j < BEACONS; j++) {
        if (j == k || !beacon_lit(j)) continue;
        if (lit_at[j] < lit_at[k] || (lit_at[j] == lit_at[k] && j < k)) order++;
    }
    return order;
}

/* The fixed cast who come to the beacon lit in [order], into out (returns how many). */
static int cast_for(int order, int* out) {
    int lit = beacons_present();
    if (order == lit - 1 && lit >= 5) { out[0] = CAST_TEIXEIRA; return 1; } /* the last one */
    switch (order) {
    case 0: out[0] = CAST_JORGE; out[1] = CAST_MARTA; return 2;
    case 1: out[0] = CAST_JOANA; out[1] = CAST_HELIO; return 2;
    case 2: out[0] = CAST_LUCAS; out[1] = CAST_PEDRO; return 2;
    case 3: out[0] = CAST_MARCIO; out[1] = CAST_ANA; return 2;
    default: return 0;
    }
}

/* How many people come to beacon k in all: its cast and one to three drawn. */
static int group_size(int k, int order) {
    int cast[2];
    return cast_for(order, cast) + 1 + hash3(world_seed, k, 131) % 3;
}

/* How many of beacon k's group have arrived by now. */
static int arrived(int k) {
    int order = lit_order(k);
    if (order < 0) return 0;
    float now = day_count + day_time, lit = lit_at[k] < 0 ? -10.0f : lit_at[k];
    /* The first morning after it was lit. */
    float first = floorf(lit - SURVIVOR_ARRIVE_TIME) + 1 + SURVIVOR_ARRIVE_TIME;
    if (now < first) return 0;
    int n = SURVIVORS_A_DAY * (1 + (int)floorf(now - first));
    int size = group_size(k, order);
    return n < size ? n : size;
}

static int caio_home(void);

static int survivors_arrived_total(void) {
    int n = caio_home();
    for (int k = 0; k < BEACONS; k++) n += arrived(k);
    return n;
}

/* A place on the ground near beacon k, at distance lo to hi, from salt (0 if none). */
static int sanctuary_spot(int k, float lo, float hi, int salt, float* x, float* y, float* z) {
    for (int t = 0; t < 12; t++) {
        float a = rand01(world_seed + salt, k, t * 7 + 1) * 6.2831853f, r = lo + (hi - lo) * rand01(world_seed + salt, k, t * 7 + 2);
        int bx = (int)floorf(beacon_x[k] + 0.5f + cosf(a) * r), bz = (int)floorf(beacon_z[k] + 0.5f + sinf(a) * r);
        if (bx < 1 || bz < 1 || bx > WX - 2 || bz > WZ - 2) continue;
        int by = scan_from(bx, bz, WY - 2);
        while (by > 0 && !is_solid(block_at(bx, by, bz))) by--;
        int b = block_at(bx, by, bz);
        const Player* near = &nearest_seat(bx + 0.5f, bz + 0.5f)->body; /* a fire is never built on a player */
        float pdx = bx + 0.5f - near->x, pdz = bz + 0.5f - near->z;
        if (b == LEAVES || b == WOOD || b == WATER || by < WATER_LEVEL || block_at(bx, by + 1, bz) != AIR ||
            block_at(bx, by + 2, bz) != AIR || pdx * pdx + pdz * pdz < 2.5f * 2.5f)
            continue;
        *x = bx + 0.5f;
        *y = by + 1.0f;
        *z = bz + 0.5f;
        return 1;
    }
    return 0;
}

/* Whether a campfire at x, y, z has somewhere to sit beside it. */
static int fire_has_seat(int x, int y, int z) {
    for (int dx = -1; dx <= 1; dx++)
        for (int dz = -1; dz <= 1; dz++) {
            if (!dx && !dz) continue;
            int f = feet_at(x + dx, z + dz);
            if (f >= 0 && abs(f - y) <= 1) return 1;
        }
    return 0;
}

/* The campfire nearest beacon k's pillar that has somewhere to sit by it,
 * within reach of the beacon; 1 if one was found (in fire_x/y/z[k]). Any
 * fire will do: the player may build the middle of the village first, or
 * several fires, and break some of them. */
static int find_fire(int k) {
    int best = -1, bx = 0, by = 0, bz = 0;
    for (int dx = -8; dx <= 8; dx++)
        for (int dz = -8; dz <= 8; dz++)
            for (int dy = -4; dy <= 4; dy++) {
                int x = beacon_x[k] + dx, z = beacon_z[k] + dz, y = beacon_ground(k) + dy; /* round the ground, however tall the beacon */
                if (block_at(x, y, z) != CAMPFIRE || !fire_has_seat(x, y, z)) continue;
                int d = dx * dx + dz * dz;
                if (best < 0 || d < best) { best = d; bx = x; by = y; bz = z; }
            }
    if (best < 0) return 0;
    fire_x[k] = bx; fire_y[k] = by; fire_z[k] = bz;
    return 1;
}

/* The sanctuary's campfire: the best one already there, or the first
 * arrival builds one a few blocks from the pillar (and it is theirs:
 * breaking it gives nothing). */
static void find_or_build_fire(int k) {
    fire_y[k] = -1;
    if (find_fire(k)) return;
    float x, y, z;
    if (!sanctuary_spot(k, 4, 6, 977, &x, &y, &z)) return;
    fire_x[k] = (int)floorf(x);
    fire_y[k] = (int)floorf(y);
    fire_z[k] = (int)floorf(z);
    set_block(fire_x[k], fire_y[k], fire_z[k], CAMPFIRE);
    fire_made[k][0] = (int16_t)fire_x[k];
    fire_made[k][1] = (int16_t)fire_y[k];
    fire_made[k][2] = (int16_t)fire_z[k];
    world_changed = 1;
    printf("blocks: the survivors lit a campfire by beacon %d\n", k);
}

/* A campfire is broken at x, y, z: whether it was one the survivors built
 * (it gives nothing then). */
static int survivors_fire_broken(int x, int y, int z) {
    for (int k = 0; k < BEACONS; k++)
        if (fire_made[k][1] >= 0 && fire_made[k][0] == x && fire_made[k][1] == y && fire_made[k][2] == z) {
            fire_made[k][1] = -1;
            return 1;
        }
    return 0;
}

/* Makes the list of who is in the sanctuaries now. Those already there
 * keep where they are and what they were doing; the newly arrived walk in
 * from the edge if the player is near enough to see. */
static void make_survivors(void) {
    static Survivor old[MAX_SURVIVORS];
    int old_count = survivor_count, had = survivors_shown;
    memcpy(old, survivors, sizeof(Survivor) * (size_t)old_count);
    survivor_count = 0;
    for (int k = 0; k < BEACONS && survivor_count < SURVIVOR_GROUPS; k++) {
        int n = arrived(k), order = lit_order(k);
        if (n == 0) continue;
        if (fire_y[k] < 0 || block_at(fire_x[k], fire_y[k], fire_z[k]) != CAMPFIRE) find_or_build_fire(k);
        if (fire_y[k] >= 0) build_field(k);
        int cast[2], casts = cast_for(order, cast);
        const Player* near = &nearest_seat(beacon_x[k], beacon_z[k])->body;
        float bdx = beacon_x[k] - near->x, bdz = beacon_z[k] - near->z;
        int watched = had >= 0 && bdx * bdx + bdz * bdz < 70 * 70;
        int with_caio = order == 1 && caio_home(); /* Caio, once found, with his mother */
        for (int g = 0; g < n + with_caio && survivor_count < SURVIVOR_GROUPS; g++) {
            int i = g < n ? g : CAIO_SLOT;
            Survivor* s = &survivors[survivor_count++];
            int kept = 0;
            for (int j = 0; j < old_count && !kept; j++)
                if (!old[j].person && old[j].beacon == k && old[j].slot == i) {
                    *s = old[j];
                    kept = 1;
                }
            if (kept) continue;
            memset(s, 0, sizeof *s);
            s->beacon = k;
            s->slot = i;
            s->who = i == CAIO_SLOT ? CAST_CAIO : i < casts ? cast[i] : SURVIVOR_DRAWN;
            int salt = k * 16 + i;
            s->name = hash3(world_seed, salt, 141) % DRAWN_NAMES;
            s->trade = hash3(world_seed, salt, 143) % DRAWN_TRADES;
            s->temper = hash3(world_seed, salt, 145) % DRAWN_TEMPERS;
            s->belief = hash3(world_seed, salt, 147) % DRAWN_BELIEFS;
            s->child = s->who == CAST_ANA;
            s->seen_lit = beacons_lit();
            Creature* c = &s->body;
            c->kind = KIND_PEACEFUL;
            c->alive = 1;
            float x = beacon_x[k] + 3.5f, y = beacon_ground(k) + 1.0f, z = beacon_z[k] + 0.5f, ux, uz;
            int fresh = watched, placed = 0;
            /* Somewhere the way to the fire is known: newcomers at the edge,
             * the others about the beacon. */
            for (int t = 0; t < 6 && !placed; t++) {
                int salt2 = salt + (int)day_count * 7 + t * 1013;
                placed = fresh ? sanctuary_spot(k, 26, 32, 300 + salt2, &x, &y, &z)
                               : sanctuary_spot(k, 3, SURVIVOR_WANDER, 500 + salt2, &x, &y, &z);
                if (placed && fire_y[k] >= 0 && way_to_fire(k, x, z, &ux, &uz) == NO_WAY) placed = 0;
            }
            if (fresh && placed) s->arriving = 1;
            if (!placed && fire_y[k] >= 0) { /* by the fire itself */
                x = fire_x[k] + 1.5f;
                z = fire_z[k] + 0.5f;
                y = (float)(fire_y[k] + 1);
            }
            c->x = x; c->y = y; c->z = z;
            c->yaw = c->target_yaw = rand01(world_seed, salt, 149) * 6.2831853f;
            s->tx = beacon_x[k] + 0.5f;
            s->tz = beacon_z[k] + 0.5f;
            s->pause = rand01(world_seed, salt, 151) * 3;
        }
    }
    /* The society's bodies stay as they were, after the groups. */
    for (int j = 0; j < old_count && survivor_count < MAX_SURVIVORS; j++)
        if (old[j].person) survivors[survivor_count++] = old[j];
    survivors_shown = survivors_arrived_total();
}

/* Keeps the sanctuaries in order, a little each step: a beacon lit some
 * other way (a mod, a command) gets a time, as if lit now; a fire that was
 * broken is lit again the next morning. */
static void tend_sanctuaries(void) {
    uint32_t lit = 0;
    for (int k = 0; k < BEACONS; k++) lit |= (uint32_t)beacon_lit(k) << k;
    if (!known_lit_set) { /* as the world opened: whatever is lit was lit before */
        known_lit = lit;
        known_lit_set = 1;
    }
    for (int k = 0; k < BEACONS; k++) {
        if ((lit >> k & 1) && !(known_lit >> k & 1)) {
            if (lit_at[k] < 0) lit_at[k] = day_count + day_time;
            survivors_shown = -2; /* not -1: the list is made again, and the ones there stay */
        }
        if (fire_y[k] >= 0 && block_at(fire_x[k], fire_y[k], fire_z[k]) != CAMPFIRE) {
            /* Broken: another fire there will do at once; if none, they make
             * one the next morning, and until then have nowhere to gather. */
            fire_day[k] = (int)day_count;
            if (!find_fire(k)) fire_y[k] = -1;
            field_age[k] = 1e9f;
        }
        if (fire_y[k] < 0 && arrived(k) > 0 && fire_day[k] != (int)day_count && day_time > SURVIVOR_ARRIVE_TIME &&
            day_time < 0.7f) {
            fire_day[k] = (int)day_count;
            find_or_build_fire(k);
            field_age[k] = 1e9f;
        }
    }
    known_lit = lit;
}

/* The way to each sanctuary's fire. Hills, trees and the pillar are in the
 * way, so each sanctuary keeps, for the ground around its beacon, how many
 * steps each place is from the fire (a search from the fire outwards), and
 * a survivor walks to whichever neighbouring place is a step nearer. A step
 * climbs at most one block and drops at most three. Made again every few
 * seconds while the player is near, since the player may build or dig. */
/* (The ways to the fire: see build_field.) */

/* Where feet stand in column x, z (the block above the ground, under any
 * leaves, with room for a body), or -1 (water, a trunk, no room, a fire). */
static int feet_at(int x, int z) {
    if (x < 1 || z < 1 || x > WX - 2 || z > WZ - 2) return -1;
    for (int y = scan_from(x, z, WY - 3); y > 0; y--) {
        int b = block_at(x, y, z);
        if (b == AIR || b == LEAVES) continue;
        if (b == WATER || b == WOOD || b == CAMPFIRE || !is_solid(b)) return -1;
        return !is_solid(block_at(x, y + 1, z)) && !is_solid(block_at(x, y + 2, z)) && block_at(x, y + 1, z) != WATER ? y + 1 : -1;
    }
    return -1;
}

/* Whether a body can step from feet height a to feet height b. */
static int can_step(int a, int b) { return a >= 0 && b >= 0 && b - a <= 1 && a - b <= 3; }

static void build_field(int k) {
    static int queue[FIELD_W * FIELD_W];
    int head = 0, tail = 0, ox = beacon_x[k] - FIELD_R, oz = beacon_z[k] - FIELD_R;
    for (int i = 0; i < FIELD_W; i++)
        for (int j = 0; j < FIELD_W; j++) {
            field[k][i][j] = NO_WAY;
            field_feet[k][i][j] = (int16_t)feet_at(ox + i, oz + j);
        }
    field_age[k] = 0;
    if (fire_y[k] < 0) return;
    /* Around the fire: the places to sit. */
    for (int dx = -1; dx <= 1; dx++)
        for (int dz = -1; dz <= 1; dz++) {
            int i = fire_x[k] + dx - ox, j = fire_z[k] + dz - oz;
            if ((dx || dz) && i >= 0 && j >= 0 && i < FIELD_W && j < FIELD_W && field_feet[k][i][j] >= 0 &&
                abs(field_feet[k][i][j] - fire_y[k]) <= 1) {
                field[k][i][j] = 0;
                queue[tail++] = i * FIELD_W + j;
            }
        }
    static const int steps[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    while (head < tail) {
        int i = queue[head] / FIELD_W, j = queue[head] % FIELD_W;
        head++;
        for (int n = 0; n < 4; n++) {
            int a = i + steps[n][0], b = j + steps[n][1];
            if (a < 0 || b < 0 || a >= FIELD_W || b >= FIELD_W || field[k][a][b] != NO_WAY) continue;
            /* One standing at (a, b) can step to (i, j). */
            if (!can_step(field_feet[k][a][b], field_feet[k][i][j])) continue;
            field[k][a][b] = field[k][i][j] + 1 < NO_WAY ? field[k][i][j] + 1 : NO_WAY - 1;
            queue[tail++] = a * FIELD_W + b;
        }
    }
}

/* Steps from x, z to beacon k's fire (NO_WAY: none known), and the place
 * one step nearer in *nx, *nz. */
static int way_to_fire(int k, float x, float z, float* nx, float* nz) {
    int ox = beacon_x[k] - FIELD_R, oz = beacon_z[k] - FIELD_R;
    int i = (int)floorf(x) - ox, j = (int)floorf(z) - oz;
    if (i < 0 || j < 0 || i >= FIELD_W || j >= FIELD_W || field[k][i][j] == NO_WAY) return NO_WAY;
    int best = field[k][i][j];
    *nx = ox + i + 0.5f;
    *nz = oz + j + 0.5f;
    static const int steps[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (int n = 0; n < 4; n++) {
        int a = i + steps[n][0], b = j + steps[n][1];
        if (a < 0 || b < 0 || a >= FIELD_W || b >= FIELD_W || field[k][a][b] >= best) continue;
        if (!can_step(field_feet[k][i][j], field_feet[k][a][b])) continue;
        best = field[k][a][b];
        *nx = ox + a + 0.5f;
        *nz = oz + b + 0.5f;
    }
    return field[k][i][j];
}

/* Moves a survivor along its yaw at its speed: up one block at most, down
 * three, never into a block or water (unlike creatures, they climb without
 * a hop, so the size of a step does not matter). Returns 1 if it moved. */
static int survivor_step(Creature* c, float dt) {
    c->yaw += wrap_angle(c->target_yaw - c->yaw) * (dt * 6 < 1 ? dt * 6 : 1);
    int moved = 0, here = (int)floorf(c->y + 0.5f);
    if (c->speed > 0) {
        float nx = c->x + sinf(c->yaw) * c->speed * dt, nz = c->z - cosf(c->yaw) * c->speed * dt;
        int f = feet_at((int)floorf(nx), (int)floorf(nz));
        if (can_step(here, f)) {
            c->x = nx;
            c->z = nz;
            moved = 1;
        }
    }
    int f = feet_at((int)floorf(c->x), (int)floorf(c->z));
    if (f >= 0 && c->y < f) { /* up a step */
        c->y = fminf((float)f, c->y + 8 * dt);
        c->vy = 0;
    } else if (f >= 0 && c->y > f) { /* down: falling */
        c->vy -= 20 * dt;
        c->y += c->vy * dt;
        if (c->y <= f) { c->y = (float)f; c->vy = 0; }
    }
    c->on_ground = 1;
    if (c->speed > 0) c->phase += dt * c->speed * 8;
    return moved;
}

/* Steps from x, z to beacon k's fire, or NO_WAY. */
static int steps_here(int k, float x, float z) {
    float nx, nz;
    return way_to_fire(k, x, z, &nx, &nz);
}

/* Where survivor index sits at the fire: one of the places next to it,
 * shared out in turn. */
static void fire_seat(const Survivor* s, int index, float* x, float* z) {
    int k = s->beacon, mine = 0, seats = 0, ox = beacon_x[k] - FIELD_R, oz = beacon_z[k] - FIELD_R;
    for (int i = 0; i < index; i++) mine += survivors[i].beacon == k;
    int si[8], sj[8];
    for (int dx = -1; dx <= 1; dx++)
        for (int dz = -1; dz <= 1; dz++) {
            int i = fire_x[k] + dx - ox, j = fire_z[k] + dz - oz;
            if ((dx || dz) && i >= 0 && j >= 0 && i < FIELD_W && j < FIELD_W && field[k][i][j] == 0) {
                si[seats] = i;
                sj[seats++] = j;
            }
        }
    if (seats == 0) {
        *x = fire_x[k] + 1.5f;
        *z = fire_z[k] + 0.5f;
        return;
    }
    int at = mine % seats, ring = mine / seats; /* more people than places: a second ring, a little further */
    float cx = fire_x[k] + 0.5f, cz = fire_z[k] + 0.5f;
    *x = cx + (ox + si[at] + 0.5f - cx) * (1 + 0.6f * ring);
    *z = cz + (oz + sj[at] + 0.5f - cz) * (1 + 0.6f * ring);
}

/* Moves the survivors: in from the edge, about the beacon by day, to the
 * fire at night; one being talked to stands and faces the player. Only
 * near the player: far ones wait where they are. */
static void update_reunion(float dt);
static void folk_step(Survivor* s, float dt, int is_night, uint32_t tick); /* society.c */
static void society_chatter(float dt, uint32_t tick);
static void society_works_step(float dt); /* works.c */
/* The survivors of the sanctuaries, a step on. Only those with a player
 * near enough to see them move; what they are heard doing is for the
 * player nearest to them. */
static void update_survivors(float dt, int is_night, uint32_t tick) {
    if (away) {
        if (hide_here) { /* Caio in the hideout: he turns to the player while they talk */
            Survivor* s = &caio_there;
            s->body.speed = 0;
            if (s->talk_hold > 0) {
                s->talk_hold -= dt;
                s->body.target_yaw = s->face;
            }
            survivor_step(&s->body, dt);
        }
        return;
    }
    tend_sanctuaries();
    if (survivors_shown != survivors_arrived_total()) make_survivors();
    /* The ways to the fires, made again now and then: one per step at most,
     * the oldest, so it never costs a frame much. */
    int oldest = -1;
    for (int k = 0; k < BEACONS; k++) {
        const Player* near = &nearest_seat(beacon_x[k], beacon_z[k])->body;
        float dx = beacon_x[k] - near->x, dz = beacon_z[k] - near->z;
        field_age[k] += dt;
        if (fire_y[k] >= 0 && field_age[k] > 6 && dx * dx + dz * dz < 110 * 110 &&
            (oldest < 0 || field_age[k] > field_age[oldest]))
            oldest = k;
    }
    if (oldest >= 0) build_field(oldest);
    for (int i = 0; i < survivor_count; i++) {
        Survivor* s = &survivors[i];
        Creature* c = &s->body;
        me = nearest_seat(c->x, c->z);
        float dx = c->x - me->body.x, dz = c->z - me->body.z;
        if (dx * dx + dz * dz > 96 * 96) continue;
        int k = s->beacon;
        if (s->person) { /* one of the society's (society.c) */
            folk_step(s, dt, is_night, tick);
            continue;
        }
        if (s->talk_hold > 0) {
            s->talk_hold -= dt;
            c->speed = 0;
            c->target_yaw = s->face;
            survivor_step(c, dt);
            continue;
        }
        if (reunion_step == 1 && (s->who == CAST_JOANA || s->who == CAST_CAIO) && !s->arriving) {
            /* Mother and son run to each other: by the way to the fire (the
             * ground between them may not be walkable straight), then
             * straight once they are close. */
            for (int j = 0; j < survivor_count; j++) {
                if (j == i || (survivors[j].who != CAST_JOANA && survivors[j].who != CAST_CAIO)) continue;
                float gx = survivors[j].body.x - c->x, gz = survivors[j].body.z - c->z, nx, nz;
                c->speed = gx * gx + gz * gz > 1.0f ? 2.2f : 0; /* by the other's side: stop */
                int way = fire_y[k] >= 0 ? way_to_fire(k, c->x, c->z, &nx, &nz) : NO_WAY;
                if (gx * gx + gz * gz > 3.5f * 3.5f && way != NO_WAY && way > 0) {
                    gx = nx - c->x;
                    gz = nz - c->z;
                }
                c->target_yaw = atan2f(gx, -gz);
            }
            survivor_step(c, dt);
            continue;
        }
        int to_fire = (is_night || s->arriving) && fire_y[k] >= 0;
        float tx = s->tx, tz = s->tz, nx, nz;
        int steps = to_fire ? way_to_fire(k, c->x, c->z, &nx, &nz) : NO_WAY;
        if (s->arriving && (steps <= 8 || (steps == NO_WAY && (c->x - beacon_x[k]) * (c->x - beacon_x[k]) +
                                                                  (c->z - beacon_z[k]) * (c->z - beacon_z[k]) <
                                                              SURVIVOR_WANDER * SURVIVOR_WANDER))) {
            s->arriving = 0;
            to_fire = is_night && fire_y[k] >= 0;
            if (dx * dx + dz * dz < 24 * 24) /* tired steps and a sigh of relief */
                play_sound(SND_SURVIVOR_ARRIVES, 0.7f * (1 - sqrtf(dx * dx + dz * dz) / 24), 0, 1.0f);
        }
        /* Cut off from the fire (the player dug or built round them): after
         * a while, out of the player's sight, they find their own way. */
        if (to_fire && steps == NO_WAY && fire_y[k] >= 0) {
            if ((s->lost += dt) > 15 && dx * dx + dz * dz > 24 * 24) {
                float sx, sz;
                fire_seat(s, i, &sx, &sz);
                c->x = sx;
                c->z = sz;
                c->y = ground_below(sx, fire_y[k] + 3.0f, sz);
                s->arriving = 0;
                s->lost = 0;
                continue;
            }
        } else {
            s->lost = 0;
        }
        int seated = 0;
        if (to_fire && !s->arriving) {
            if (steps == 0) fire_seat(s, i, &tx, &tz); /* by the fire: to its own place */
            else if (steps != NO_WAY) { tx = nx; tz = nz; } /* a step nearer */
            else { tx = fire_x[k] + 0.5f; tz = fire_z[k] + 0.5f; } /* no way known: straight on */
        } else if (s->arriving) {
            if (steps != NO_WAY) { tx = nx; tz = nz; }
            else { tx = beacon_x[k] + 0.5f; tz = beacon_z[k] + 0.5f; }
        }
        float gx = tx - c->x, gz = tz - c->z, d = sqrtf(gx * gx + gz * gz);
        if (to_fire && !s->arriving && steps == 0 && d < 0.35f) seated = 1;
        if (seated) { /* face the fire */
            c->speed = 0;
            s->detour = 0;
            c->target_yaw = atan2f(fire_x[k] + 0.5f - c->x, -(fire_z[k] + 0.5f - c->z));
        } else if (!to_fire && !s->arriving && (s->pause > 0 || d < 0.8f)) { /* standing about */
            c->speed = 0;
            if ((s->pause -= dt) <= 0 && d < 0.8f) { /* somewhere else to stand, where the way is known */
                for (int t = 0; t < 8; t++) {
                    float a = rand01((int)tick, i * 8 + t, 153) * 6.2831853f;
                    float r = 3 + (SURVIVOR_WANDER - 3) * rand01((int)tick, i * 8 + t, 155);
                    float wx = beacon_x[k] + 0.5f + cosf(a) * r, wz = beacon_z[k] + 0.5f + sinf(a) * r, ux, uz;
                    s->tx = wx;
                    s->tz = wz;
                    if (fire_y[k] < 0 || way_to_fire(k, wx, wz, &ux, &uz) != NO_WAY) break;
                }
                s->pause = 3 + rand01((int)tick, i, 157) * 7;
                s->stuck = 0;
            } else if (s->pause <= 0) {
                s->pause = 0;
                c->speed = 1.2f;
                c->target_yaw = atan2f(gx, -gz);
            }
        } else {
            c->speed = s->arriving ? 1.6f : to_fire ? 1.4f : 1.2f;
            c->target_yaw = atan2f(gx, -gz);
        }
        /* Something in the way (a wall, a pillar, a step too high): walk
         * aside for a moment, one side then the other. By day, give up on
         * that place after a few tries. */
        int on_way = (to_fire || s->arriving) && steps != NO_WAY; /* following the way: it never needs a detour */
        if (on_way) s->detour = 0;
        if (s->detour > 0) {
            s->detour -= dt;
            if (c->speed > 0) c->target_yaw += 1.4f * s->detour_side;
        }
        /* Never off into a place with no way back to the fire (down a
         * cliff, into a pit): that counts as something in the way. */
        float ux, uz;
        int blocked = 0;
        if (c->speed > 0 && fire_y[k] >= 0 && steps_here(k, c->x, c->z) != NO_WAY &&
            way_to_fire(k, c->x + sinf(c->target_yaw) * 0.7f, c->z - cosf(c->target_yaw) * 0.7f, &ux, &uz) == NO_WAY) {
            c->speed = 0;
            blocked = 1;
        }
        int moved = survivor_step(c, dt);
        if (c->speed == 0) c->phase = 0;
        if ((blocked || (c->speed > 0 && !moved)) && !on_way) {
            if ((s->stuck += dt) > 0.6f) {
                s->stuck = 0;
                s->detour = 0.6f + rand01((int)tick, i, 159);
                s->detour_side = s->detour_side > 0 ? -1 : 1;
                if (!to_fire && !s->arriving && ++s->tries >= 3) { /* that place cannot be reached: stop here */
                    s->tx = c->x;
                    s->tz = c->z;
                    s->tries = 0;
                }
            }
        } else {
            s->stuck = 0;
        }
    }
    society_chatter(dt, tick);
    society_works_step(dt);
    update_reunion(dt);
}

/* The survivor a ray from o along d meets first within max_t (in *t), or -1. */
static int caio_on_ray(const float* o, const float* d, float max_t, float* t) {
    *t = max_t;
    if (!away || !hide_here) return 0;
    const Creature* c = &caio_there.body;
    float lo[3] = {c->x - 0.35f, c->y, c->z - 0.35f}, hi[3] = {c->x + 0.35f, c->y + 1.8f, c->z + 0.35f};
    return ray_box(o, d, lo, hi, max_t, t);
}

static int survivor_on_ray(const float* o, const float* d, float max_t, float* t) {
    int best = -1;
    *t = max_t;
    if (away || !at_home) return -1;
    for (int i = 0; i < survivor_count; i++) {
        const Creature* c = &survivors[i].body;
        float h = survivors[i].child ? 1.15f : 1.8f;
        float lo[3] = {c->x - 0.35f, c->y, c->z - 0.35f}, hi[3] = {c->x + 0.35f, c->y + h, c->z + 0.35f}, tn;
        if (ray_box(o, d, lo, hi, *t, &tn)) { *t = tn; best = i; }
    }
    return best;
}

/* ---- What they ask for and trade ------------------------------------- */

/* A deal: what the survivor wants (one or two things) and gives (AIR: a
 * request, which gives nothing back but a thank-you and a rumour). Each survivor has a request and a trade;
 * the trade opens once the request is met (or at once if there is none),
 * and works once a day. The fixed cast's follow the dubbing scripts; drawn
 * people's follow their trade. */
typedef struct { int want, want_n, want2, want2_n, give, give_n; } Deal;
#define DEAL_JOB 2 /* a deal's kind from here on: DEAL_JOB + a job (society.c, JOB_*), asked of one of the society */
#define FIND_CAIO (-1) /* Joana's request: nothing to carry, someone to find */
static const Deal cast_requests[CAST_COUNT] = {
    {BRICKS, 4, AIR, 0, AIR, 0},    {RAW_MEAT, 2, AIR, 0, AIR, 0}, {FIND_CAIO, 0, AIR, 0, AIR, 0},
    {LAMP, 1, AIR, 0, AIR, 0},      {AIR, 0, AIR, 0, AIR, 0},      {PLANKS, 6, AIR, 0, AIR, 0},
    {WOOL, 2, HIDE, 1, AIR, 0},     {AIR, 0, AIR, 0, AIR, 0},      {GLASS, 3, AIR, 0, AIR, 0},
    {AIR, 0, AIR, 0, AIR, 0},
};
static const Deal cast_trades[CAST_COUNT] = {
    {STONE, 4, AIR, 0, PLASTER, 2}, {RAW_MEAT, 2, AIR, 0, COOKED_MEAT, 2}, {HIDE, 3, WOOL, 2, COAT, 1},
    {AIR, 0, AIR, 0, AIR, 0},       {PLANKS, 4, AIR, 0, GLASS, 1},         {WOOD, 6, AIR, 0, AXE, 1},
    {AIR, 0, AIR, 0, AIR, 0},       {AIR, 0, AIR, 0, AIR, 0},              {SAND, 3, AIR, 0, GLASS, 2},
    {AIR, 0, AIR, 0, AIR, 0},
};
/* By trade: bakery, garage, boats, school, sewing, farm, power plant. */
static const Deal drawn_requests[DRAWN_TRADES] = {
    {BERRIES, 4, AIR, 0, AIR, 0}, {STICK, 4, AIR, 0, AIR, 0}, {PLANKS, 3, AIR, 0, AIR, 0}, {PLANKS, 2, AIR, 0, AIR, 0},
    {WOOL, 2, AIR, 0, AIR, 0},    {DIRT, 4, AIR, 0, AIR, 0},  {GLASS, 2, AIR, 0, AIR, 0},
};
static const Deal drawn_trades[DRAWN_TRADES] = {
    {BERRIES, 5, AIR, 0, FRIED_MEAT, 1}, {FLINT, 4, AIR, 0, KNIFE, 1}, {STICK, 6, AIR, 0, RAW_MEAT, 2},
    {PLANKS, 4, AIR, 0, GLASS, 1},       {HIDE, 2, WOOL, 2, COAT, 1},  {DIRT, 6, AIR, 0, BERRIES, 4},
    {GLASS, 2, AIR, 0, LAMP, 1},
};

static int helped_bit(const Survivor* s) { return s->beacon * 8 + s->slot; }
static int was_helped(const Survivor* s) { return (helped[helped_bit(s) / 32] >> (helped_bit(s) % 32)) & 1; }

static int society_need(int i); /* society.c, Needs */
static void society_need_wants(int i, int need, int* thing, int* n);
static Deal request_of(const Survivor* s) {
    if (s->person) { /* one of the society asks for what they need: a thing, or (AIR) a work or an action */
        int thing, n;
        society_need_wants(s->person - 1, society_need(s->person - 1), &thing, &n);
        return (Deal){thing, n, AIR, 0, AIR, 0};
    }
    return s->who < CAST_COUNT ? cast_requests[s->who] : drawn_requests[s->trade];
}

static int society_craft_deal(int i, Deal* d); /* society.c, Crafts */
static int society_craft_dealt(int i, uint64_t by);
static int society_taken_talk(int i); /* society.c, The night */
static Deal trade_of(const Survivor* s) {
    Deal craft;
    if (s->person && society_craft_deal(s->person - 1, &craft)) return craft; /* what their craft makes, for what it takes */
    return s->who < CAST_COUNT ? cast_trades[s->who] : drawn_trades[s->trade];
}

/* Whether the request is still open (Joana's: until Caio is home). */
static int request_open(const Survivor* s) {
    if (s->person) return society_need(s->person - 1) != 0;
    Deal r = request_of(s);
    if (r.want == FIND_CAIO) return !(goal_flags & GOAL_CAIO_HOME);
    return r.want != AIR && !was_helped(s);
}

/* Whether the trade can be made today. */
static int trade_open(const Survivor* s) {
    Deal t = trade_of(s);
    Deal r = request_of(s);
    return t.want != AIR && (s->person || r.want == AIR || (r.want == FIND_CAIO ? (goal_flags & GOAL_CAIO_HOME) != 0 : was_helped(s))) &&
           s->traded_day != (int)day_count + 1;
}

/* A thing and how many, as SharedIo carries them: (palette index + 1) | n << 8; 0: none. */
static int io_thing(int thing, int n) {
    int p = thing > AIR ? palette_index(thing) : -1;
    return p < 0 || n <= 0 ? 0 : (p + 1) | n << 8;
}

/* What a survivor says goes to the player it is said to (Heard, seats.c). */

/* Heard.variant: which line of its kind (bits 0 to 11); how the one
 * speaking calls the player (society.c, Talk): a nickname (12 to 15) and
 * their way, SOC_CALLS_* - 1 (29 and 30); whom the line is about (16 to
 * 27: 1 + a cast member, or 1 + CAST_COUNT + a drawn name; 0 none); and
 * whether it was said to another, for the player to overhear (28). Whom
 * and aside are set just before say, for that one line. */
#define TALK_LINE_MASK 0xfff
#define TALK_NICK_SHIFT 12
#define TALK_ABOUT_SHIFT 16
#define TALK_ASIDE (1 << 28)
#define TALK_CALLS_SHIFT 29
static int talk_about, talk_aside;
static int soc_calls_of(const Survivor* s); /* society.c, Talk */

static void say_as(const Survivor* s, int i, int kind) {
    me->heard.index = i;
    me->heard.who = s->person ? SURVIVOR_FOLK : s->who;
    me->heard.kind = kind;
    me->heard.word = 0; /* voice.c sets it for a word learned or known */
    int calls = soc_calls_of(s);
    me->heard.variant = ((s->talks + (i > 0 ? i : 0)) & TALK_LINE_MASK) | (calls & 15) << TALK_NICK_SHIFT |
                        (talk_about & 0xfff) << TALK_ABOUT_SHIFT | (talk_aside ? TALK_ASIDE : 0) |
                        (((calls >> 4) - 1) & 3) << TALK_CALLS_SHIFT; /* not every one opens the same way */
    talk_about = talk_aside = 0;
    me->heard.name = s->name;
    me->heard.trade = s->trade;
    me->heard.temper = s->temper;
    me->heard.belief = s->belief;
    Deal r = request_of(s), t = trade_of(s);
    int ask = request_open(s) && r.want != FIND_CAIO;
    me->heard.request[0] = ask ? io_thing(r.want, r.want_n) : 0;
    me->heard.request[1] = ask ? io_thing(r.want2, r.want2_n) : 0;
    int offer = trade_open(s);
    me->heard.offer[0] = offer ? io_thing(t.want, t.want_n) : 0;
    me->heard.offer[1] = offer ? io_thing(t.want2, t.want2_n) : 0;
    me->heard.offer[2] = offer ? io_thing(t.give, t.give_n) : 0;
    me->heard_count++;
}

static void say(int i, int kind) { say_as(&survivors[i], i, kind); }

/* The note each of the fixed cast wrote or appears in (-1: none). */
static int note_of(int who) {
    static const int notes[CAST_COUNT] = {4, 4, 2, 7, 6, 6, 5, 5, 3, 2};
    return who < CAST_COUNT ? notes[who] : -1;
}

/* ---- Caio --------------------------------------------------------------- */

/* Caio was taken; the experiments tried to take him from where he was, and
 * the Nocs saved him. Once his mother has come
 * to her sanctuary, the other side has a hideout dug under the ground near
 * where the player wakes, lit, with Caio and a Noc keeping him company, and
 * low voices coming out of it. Talking to him finds him. The
 * morning after, he walks into his mother's sanctuary, they run to each
 * other, and the player gets "Retorno ao lar". */

/* The beacon whose sanctuary is Joana's (lit second), or -1. */
static int joana_beacon(void) {
    for (int k = 0; k < BEACONS; k++)
        if (lit_order(k) == 1) return k;
    return -1;
}

/* Whether Caio is still hidden on the other side, waiting to be found:
 * his mother has come to her sanctuary and nobody has found him yet. */
static int caio_waits(void) {
    int k = joana_beacon();
    return !(goal_flags & GOAL_CAIO_FOUND) && k >= 0 && arrived(k) >= 1;
}

/* Whether Caio has come to his mother's sanctuary (the morning after he was found). */
static int caio_home(void) {
    if (!(goal_flags & GOAL_CAIO_FOUND) || caio_found_at < 0 || joana_beacon() < 0) return 0;
    float first = floorf(caio_found_at - SURVIVOR_ARRIVE_TIME) + 1 + SURVIVOR_ARRIVE_TIME;
    return day_count + day_time >= first;
}

static int top_solid(int x, int z) {
    int y = scan_from(x, z, WY - 2);
    while (y > 0 && block_at(x, y, z) == AIR) y--;
    return y;
}

/* Digs the hideout on the other side, made just now (enter_other_side),
 * and puts Caio in it. [waits]: caio_waits() as it was in the player's
 * world, before it was put away. */
static void place_hideout(int waits, float wake_x, float wake_z, int visit) {
    hide_here = 0;
    if (!waits) return;
    float a = rand01(world_seed, visit, 211) * 6.2831853f;
    int hx = clampi((int)(wake_x + cosf(a) * 16), 9, WX - 20), hz = clampi((int)(wake_z + sinf(a) * 16), 9, WZ - 10);
    int floor_y = top_solid(hx, hz) - 6;
    if (floor_y < 2) floor_y = 2;
    /* The room: five by five, three high, a floor of shade stone. */
    for (int dx = -2; dx <= 2; dx++)
        for (int dz = -2; dz <= 2; dz++) {
            world_put(hx + dx, floor_y, hz + dz, SHADE);
            for (int y = floor_y + 1; y <= floor_y + 3; y++) world_put(hx + dx, y, hz + dz, AIR);
        }
    /* A ramp up to the surface, one block up for each one along. */
    int x = hx + 3, feet = floor_y + 1;
    for (; x < WX - 2; x++, feet++) {
        world_put(x, feet - 1, hz, SHADE);
        world_put(x, feet - 1, hz + 1, SHADE);
        for (int y = feet; y <= feet + 2 && y < WY; y++) { world_put(x, y, hz, AIR); world_put(x, y, hz + 1, AIR); }
        if (top_solid(x + 1, hz) < feet) break; /* out in the open */
    }
    /* Their light, which does not hurt the Nocs (a lamp for now), inside and at the way in. */
    world_put(hx - 3, floor_y + 2, hz, LAMP);
    world_put(x + 1, top_solid(x + 1, hz - 1) + 1, hz - 1, LAMP);
    hide_x = hx + 0.5f;
    hide_y = floor_y + 1.0f;
    hide_z = hz + 0.5f;
    hide_here = 1;
    memset(&caio_there, 0, sizeof caio_there);
    caio_there.who = CAST_CAIO;
    caio_there.slot = CAIO_SLOT;
    caio_there.body.kind = KIND_PEACEFUL;
    caio_there.body.alive = 1;
    caio_there.body.x = hx - 0.5f;
    caio_there.body.y = floor_y + 1.0f;
    caio_there.body.z = hz + 1.5f;
    caio_there.body.yaw = caio_there.body.target_yaw = 1.57f; /* towards the way in */
    printf("blocks: a hideout on the other side, at %d %d\n", hx, hz);
}

/* The player talks to Caio in the hideout: found. */
static int talk_to_caio(float px, float pz) {
    Survivor* s = &caio_there;
    s->face = atan2f(px - s->body.x, -(pz - s->body.z));
    s->talk_hold = 8;
    int kind = !(goal_flags & GOAL_CAIO_FOUND) || s->talks < 2 ? TALK_FOUND : s->talks % 2 ? TALK_DAY : TALK_NIGHT;
    if (!(goal_flags & GOAL_CAIO_FOUND)) {
        goal_flags |= GOAL_CAIO_FOUND;
        caio_found_at = day_count + day_time;
        world_changed = 1;
        printf("blocks: found Caio\n");
    }
    say_as(s, -1, kind);
    s->talks++;
    return kind;
}

/* Caio and his mother, once he has come: they run to each other when the
 * player is near enough to see it, then speak, and the player gets
 * "Retorno ao lar". */
static void update_reunion(float dt) {
    if (goal_flags & GOAL_CAIO_HOME) return;
    int mom = -1, son = -1;
    for (int i = 0; i < survivor_count; i++) {
        if (survivors[i].who == CAST_JOANA) mom = i;
        if (survivors[i].who == CAST_CAIO) son = i;
    }
    if (mom < 0 || son < 0 || survivors[son].arriving) return;
    Survivor *m = &survivors[mom], *c = &survivors[son];
    me = nearest_seat(m->body.x, m->body.z); /* the one who sees and hears it */
    float dx = m->body.x - me->body.x, dz = m->body.z - me->body.z;
    if (reunion_step == 0 && dx * dx + dz * dz < 30 * 30) reunion_step = 1;
    if (reunion_step == 1) {
        float gx = c->body.x - m->body.x, gz = c->body.z - m->body.z;
        if (gx * gx + gz * gz < 1.6f * 1.6f) {
            reunion_step = 2;
            reunion_timer = 4.5f;
            m->face = atan2f(gx, -gz);
            c->face = atan2f(-gx, gz);
            m->talk_hold = c->talk_hold = 14;
            say(mom, TALK_REUNION);
            m->talks++;
            read_note_aloud(SPEECH_REUNION);
        }
    } else if (reunion_step == 2 && (reunion_timer -= dt) <= 0) {
        reunion_step = 3;
        say(son, TALK_REUNION);
        c->talks++;
        goal_flags |= GOAL_CAIO_HOME;
        world_changed = 1;
        play_sound(SND_ACHIEVEMENT, 0.8f, 0, 1.0f);
        printf("blocks: Caio is home\n");
    }
}

/* The player talks to survivor i: it turns to them and speaks; what about
 * is chosen here (the words are the app's), from what has happened: their
 * arrival, a beacon lit since, the player having read their note, helped
 * them or found Caio, the time of day. Returns the TALK_* kind. */
static int society_gossip(int i, uint64_t by); /* society.c, Talk */
static int society_answer(int i, int kind, uint64_t by);
static void society_overheard(int i, int helped);
static int talk_to(int i, float px, float pz, int is_night) {
    Survivor* s = &survivors[i];
    Creature* c = &s->body;
    s->face = atan2f(px - c->x, -(pz - c->z));
    s->talk_hold = 8;
    int lit = beacons_lit(), kind, note = note_of(s->who);
    int read_note = note >= 0 && (goal_flags & (1u << (NOTE_SHIFT + note)));
    int gossip = s->greeted ? society_gossip(i, me->id) : -1;
    if (!s->greeted) kind = TALK_ARRIVE;
    else if (gossip >= 0) kind = gossip; /* what they heard the player do */
    else if (s->who == CAST_JOANA && (goal_flags & GOAL_CAIO_FOUND) && !(goal_flags & GOAL_CAIO_HOME) && s->talks % 2 == 0)
        kind = TALK_FOUND; /* the news about her son */
    else if (lit > s->seen_lit) kind = TALK_LIT;
    else if (read_note && !s->said_note) {
        kind = TALK_NOTE;
        s->said_note = 1;
    } else if (request_open(s) && s->talks % 3 == 1) kind = s->person ? talk_of_need(society_need(s->person - 1)) : TALK_ASK;
    else if (trade_open(s) && s->talks % 3 == 2) kind = TALK_TRADE;
    else if ((was_helped(s) || (s->who == CAST_JOANA && (goal_flags & GOAL_CAIO_HOME))) && s->talks % 4 == 3)
        kind = TALK_REMEMBER;
    else if (is_night && s->person && s->talks % 3 == 0 && society_taken_talk(s->person - 1) >= 0)
        kind = society_taken_talk(s->person - 1); /* the night: how their village explains those taken */
    else if (is_night) kind = s->talks % 2 ? TALK_NIGHT : TALK_RUMOR;
    else {
        static const int day_talk[4] = {TALK_HELLO, TALK_DAY, TALK_RUMOR, TALK_DAY};
        kind = day_talk[s->talks % 4];
        if (kind == TALK_HELLO) kind = society_answer(i, kind, me->id);
    }
    s->greeted = 1;
    s->seen_lit = lit;
    say(i, kind);
    s->talks++;
    society_overheard(i, 0);
    return kind;
}

/* The player hands over what survivor i asked for (kind 0) or makes its
 * trade (kind 1), from close by. Returns 1 if it was done; the survivor
 * thanks them either way it went through. */
static int society_ask_job(int i, int job); /* society.c */
static void society_dealt(int i);
static int society_need_done(int need, float x, float y, float z);
static void society_need_met(int i, int need, int thing, int n, uint64_t by, int* gift, int* gift_n);
static int make_deal(int i, int kind, float px, float pz) {
    if (i < 0 || i >= survivor_count || away || !at_home) return 0;
    Survivor* s = &survivors[i];
    float dx = s->body.x - px, dz = s->body.z - pz;
    if (dx * dx + dz * dz > 8 * 8) return 0;
    if (kind >= DEAL_JOB) { /* asking one of the society to take up some work */
        if (!s->person) return 0;
        int job = kind - DEAL_JOB;
        if (job <= 0 || job > 5) return 0; /* the jobs one may ask for (society.c, JOB_FOOD to JOB_COOK) */
        int yes = society_ask_job(s->person - 1, job);
        if (yes < 0) return 0;
        s->talk_hold = 6;
        /* No: in a bargain, what they need first, if anything. */
        int need = yes ? 0 : society_need(s->person - 1);
        say(i, yes ? TALK_ACCEPT : need ? talk_of_need(need) : TALK_REFUSE);
        s->talks++;
        world_changed = 1;
        printf("blocks: asked survivor %d to work at %d: %s\n", i, job, yes ? "yes" : "no");
        return yes;
    }
    Deal d = kind ? trade_of(s) : request_of(s);
    if (kind ? !trade_open(s) : (!request_open(s) || d.want == FIND_CAIO)) return 0;
    if (!kind && s->person) { /* a need of one of the society: a thing given, or a work or action done */
        int who = s->person - 1, need = society_need(who), gift, gift_n;
        if (d.want == AIR ? !society_need_done(need, s->body.x, s->body.y, s->body.z)
                          : !creative && me->inventory[d.want] < d.want_n) {
            if (d.want == AIR) { /* not done yet: they say again what it is */
                s->talk_hold = 6;
                say(i, talk_of_need(need));
                s->talks++;
            }
            return 0;
        }
        if (d.want != AIR && !creative) me->inventory[d.want] -= (uint16_t)d.want_n;
        society_need_met(who, need, d.want, d.want_n, me->id, &gift, &gift_n);
        if (gift != AIR && !creative) give(gift, gift_n);
        world_changed = 1;
        s->talk_hold = 6;
        say(i, TALK_THANKS);
        s->talks++;
        society_overheard(i, 1);
        printf("blocks: met the need %d of survivor %d\n", need, i);
        return 1;
    }
    if (!creative && (me->inventory[d.want] < d.want_n || (d.want2 != AIR && me->inventory[d.want2] < d.want2_n))) return 0;
    if (!creative) {
        me->inventory[d.want] -= (uint16_t)d.want_n;
        if (d.want2 != AIR) me->inventory[d.want2] -= (uint16_t)d.want2_n;
        if (d.give != AIR) give(d.give, d.give_n);
    }
    if (kind) s->traded_day = (int)day_count + 1;
    int teach = -1;
    if (s->person) {
        society_dealt(s->person - 1);
        if (kind) teach = society_craft_dealt(s->person - 1, me->id); /* the third trade of their craft: they teach it */
    } else
        helped[helped_bit(s) / 32] |= 1u << (helped_bit(s) % 32);
    world_changed = 1;
    s->talk_hold = teach >= 0 ? 10 : 6;
    say(i, teach >= 0 ? teach : TALK_THANKS);
    s->talks++;
    society_overheard(i, !kind);
    printf("blocks: %s with survivor %d\n", kind ? "traded" : "helped", i);
    return 1;
}

/* A world opens: nobody has arrived yet, and no beacon has a known time
 * (the save, if any, gives them). */
static void reset_survivors(void) {
    survivor_count = 0;
    survivors_shown = -1;
    known_lit = 0;
    known_lit_set = 0;
    helped[0] = helped[1] = 0;
    caio_found_at = -1;
    hide_here = 0;
    reunion_step = 0;
    for (int k = 0; k < BEACONS; k++) fire_made[k][1] = -1;
    for (int i = 0; i < MAX_PLAYERS; i++) { /* the bags left on fainting (survival.c) */
        seats[i].bag_here = 0;
        memset(seats[i].bag, 0, sizeof seats[i].bag);
    }
    for (int k = 0; k < BEACONS; k++) {
        lit_at[k] = -1;
        beacon_level[k] = 1;
        beacon_grew_at[k] = -1;
        fire_y[k] = -1;
        fire_day[k] = -1;
        field_age[k] = 1e9f;
    }
}

/* A beacon was just lit: when, for the survivors. */
static void note_beacon_lit(int x, int z) {
    for (int k = 0; k < BEACONS; k++)
        if (beacon_x[k] == x && beacon_z[k] == z) {
            lit_at[k] = day_count + day_time;
            known_lit |= 1u << k;
        }
    survivors_shown = -2; /* made again; the ones already there stay where they are */
}
