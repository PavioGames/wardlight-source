/* Wardlight: the laws the world turns by.
 * The first is place_heat.
 *
 * Heat is energy, and it is kept: it goes from the hotter to the colder,
 * from one thing to what touches it and to the air, and what one gives the
 * other takes. Between two things the one that lets less heat through
 * decides (the two are in series); how fast each warms is how much heat it
 * holds (its mass and its matter's heat, materials.c). The numbers between
 * materials are ours; the pace is the world's own (LAWS_PACE): a stone by
 * the fire warms in about a minute and a half, not in hours.
 *
 * Light, by keeping sums and not every block:
 * - The air everywhere is a sum, not a field (laws_ambient): it follows the
 *   sun some hours late, the days differ a little by the seed, high ground
 *   is colder and under the ground the swing fades to the rock's own.
 * - Only what is not at the air's temperature is kept: a hot spot (Hot),
 *   at most LAWS_HOTS a place, only in places that have any. Each step
 *   updates at most LAWS_BUDGET of them in turn, each with the time since
 *   its own last update, and every exchange is worked out exactly (it
 *   comes to rest, never past), so a long time in one go is as right as
 *   many short ones. Two hot spots touching each give the other half of
 *   their exchange when they are updated, which is the whole when both are.
 * - Far from every player nothing runs; when one comes back, a hot spot
 *   catches up on the time it missed in up to LAWS_CATCH pieces, with its
 *   neighbours, so what burned beside it is counted. A place with more
 *   than LAWS_BLAZE things burning does not sleep: it runs once a second.
 * - A hot spot near enough to the air's temperature is let go of.
 *
 * Sources: a campfire and a lamp are held at their flame's heat while they
 * stand (found near players by laws_look, no block change needed). What
 * catches fire burns while it has fuel; spreading fire is ready and
 * tested but off in the game (laws_fire_spreads) until the author says:
 * the wooden houses built by campfires today would burn.
 *
 * A substance follows the laws of its own side (materials.c): our heat does
 * not move the other side's matter, wherever it is.
 *
 * Everything here goes by dt and the step count, never the clock.
 * Part of the rules (sim.c): no drawing here. */

/* ---- The numbers -------------------------------------------------------- */

#define LAWS_PACE 400.0f   /* the world's pace for heat: our conductances, this many times faster */
#define LAWS_HOTS 2048     /* hot spots kept a place */
#define LAWS_BUDGET 256    /* hot spots updated a step, over every place */
#define LAWS_NEAR 40       /* blocks from a player that heat runs */
#define LAWS_LET_GO 0.5f   /* degrees from the air's temperature that a hot spot is let go of */
#define LAWS_WAKE 5.0f     /* degrees from the air a hot spot must be to warm a block beside it into one */
#define LAWS_CATCH 8       /* pieces a long time away is caught up in */
#define LAWS_PIECE 2.0f    /* seconds a piece, at least */
#define LAWS_BLAZE 16      /* things burning that keep a place awake */
#define LAWS_LOOK_R 16     /* blocks round a player looked through for sources */
#define LAWS_LOOK_COLS 16  /* columns looked through a player a step */
#define LAWS_FLAME 700.0f  /* degrees of what burns */
#define LAWS_BURN_RATE 3.0f /* kilograms of fuel a block burns a second: a block of wood, about three minutes */

/* How well heat goes from a face to the open air, a square metre (watts a
 * degree): hot air rises, so the top gives most. And from a flame to what
 * it licks. */
static const float air_up = 10, air_side = 6, air_down = 3;
static const float flame_up = 60, flame_side = 40, flame_down = 10;

/* A furnace (a kiln, a stove) burns what it is fed: so many kilograms a
 * second, giving each kilogram's megajoules, up to the heat of its flame,
 * which is hotter the richer the fuel (coal near 1,800 degrees, wood
 * near 850). Off in the game until feeding
 * one is in it (laws_furnaces_burn): until then they stay warm as they
 * stand, as before. */
#define FIRE_RATE 1.8f   /* kilograms of fuel a fed furnace burns a second */
#define FIRE_MOST 1900.0f /* degrees no flame of ours gets past */
#define FIRE_PER_MJ 60.0f /* degrees a flame gets to for each megajoule a kilogram its fuel gives: richer, hotter */
static int laws_furnaces_burn;

/* A campfire is always lit, at its own heat; coal put on it makes it
 * hotter while it lasts (an open fire, cooler than a furnace's: coal near
 * 1,100 degrees) and burns slower, the air reaching it from no draught. It
 * takes what makes it hotter than it is, a few loads at most. */
#define CAMP_RATE 0.5f     /* kilograms a campfire burns a second: a lump of coal, some five minutes */
#define CAMP_PER_MJ 36.0f  /* degrees its flame gets to for each megajoule a kilogram */
#define CAMP_MOST_KG 640.0f /* kilograms of fuel it holds: four lumps of coal */

/* Spreading fire: off in the game for now (see above); the tests turn it on. */
static int laws_fire_spreads;

/* ---- The air's temperature -------------------------------------------------- */

/* Blocks of earth over x, y, z (world.c, is_earth): how deep under the
 * ground it is. Above the column's highest block (scan_from) is only air,
 * so a tall world costs no more than a low one. */
static int laws_depth(int x, int y, int z) {
    int depth = 0, top = scan_from(x, z, WY - 1);
    for (int by = y + 1; by <= top; by++) depth += is_earth(block_at(x, by, z));
    return depth;
}

/* The air's temperature at height y, [depth] blocks of earth under the
 * ground, in the place the rules act in. */
static float laws_air(int y, int depth) {
    switch (this_dim->kind) {
    case DIM_OTHER: return 4; /* the other side: cold and still (its own laws come later) */
    case DIM_LAB: return 17;  /* a station's rooms, closed */
    case DIM_ANTE: return 20; /* moulded, stable */
    default: break;
    }
    /* The sun, some hours late: warmest at 14h, coldest before the dawn. */
    float t = 16 + 7 * cosf(6.2831853f * (day_time - 0.6f));
    /* One day differs from the next by the seed, smoothly through the night. */
    float a = rand01((int)day_count, world_seed, 71), b = rand01((int)day_count + 1, world_seed, 71);
    t += 6 * (mixf(a, b, smooth01(0, 1, day_time)) - 0.5f);
    if (y > WATER_LEVEL) t -= 0.1f * (y - WATER_LEVEL);
    /* Under the ground the swing fades, half every 6 blocks of rock, to 12. */
    if (depth > 0) t = 12 + (t - 12) * exp2f(-depth / 6.0f);
    return t;
}

/* The air's temperature at x, y, z of the place the rules act in. */
static float laws_ambient(int x, int y, int z) { return laws_air(y, this_dim->kind == DIM_WORLD ? laws_depth(x, y, z) : 0); }

/* ---- Hot spots ----------------------------------------------------------- */

enum { HOT_PLAIN, HOT_SOURCE, HOT_BURNING };
typedef struct {
    int16_t x, y, z;
    uint8_t kind;
    uint16_t matter;
    float t;     /* degrees */
    float holds; /* joules a degree: how much heat it holds */
    float fuel;  /* burning: kilograms left */
    double seen; /* laws_clock when it was last updated */
    uint8_t grade; /* a fed furnace: megajoules a kilogram of what it burns (fuel is then joules left) */
} Hot;

typedef struct {
    Hot* hot;      /* LAWS_HOTS, allocated with the first */
    int16_t* slot; /* where each position is: an open table of LAWS_SLOTS */
    int count, turn, burning;
    double awake_at; /* a blazing place, far from everyone: when it last ran */
} Heat;
#define LAWS_SLOTS (LAWS_HOTS * 2)
static Heat heat_in[MAX_DIMS];
#define place_heat (heat_in[here_i])
static double laws_clock; /* seconds of play the laws have seen */
static uint32_t laws_frame;
static uint32_t laws_look_turn[MAX_PLAYERS]; /* where laws_look is in each player's square */
static void laws_felt_forget(void);

/* What the laws gave and took, in joules from the air's temperature, for
 * the tests: what went into the air and the ground, and what the flames
 * gave. */
static double laws_given_out, laws_flames_gave;

static uint32_t laws_slot_of(int x, int y, int z) { return hash3(x, y, z) & (LAWS_SLOTS - 1); }

static int laws_find(int x, int y, int z) {
    if (!place_heat.slot) return -1;
    for (uint32_t i = laws_slot_of(x, y, z);; i = (i + 1) & (LAWS_SLOTS - 1)) {
        int k = place_heat.slot[i];
        if (k < 0) return -1;
        const Hot* h = &place_heat.hot[k];
        if (h->x == x && h->y == y && h->z == z) return k;
    }
}

/* The slot that holds hot spot k. */
static uint32_t laws_slot_holding(int k) {
    const Hot* h = &place_heat.hot[k];
    uint32_t i = laws_slot_of(h->x, h->y, h->z);
    while (place_heat.slot[i] != k) i = (i + 1) & (LAWS_SLOTS - 1);
    return i;
}

/* How much heat a block of matter m holds, joules a degree (a cubic metre). */
static float laws_holds(int m) { return matters[m].density * matters[m].heat; }

/* How much heat the block at x, y, z of matter m holds: a cut or carved
 * block, only the matter it still has (its cubes), at least a 64th. */
static float laws_holds_at(int x, int y, int z, int m) {
    if (!form_at(x, y, z)) return laws_holds(m);
    uint8_t cubes[CUBES_BYTES];
    int filled = 0;
    cell_cubes(x, y, z, cubes);
    for (int c = 0; c < CUBES_BYTES; c++) filled += __builtin_popcount(cubes[c]);
    return laws_holds(m) * fmaxf(filled / (float)(CUBES_BYTES * CARVE_RES), 1 / 64.0f);
}

/* Whether our heat moves matter m (the other side's follows its own laws). */
static int laws_moves(int m) { return m > MATTER_NONE && matters[m].side == SIDE_OURS; }

/* A new hot spot at x, y, z of matter m at t degrees, or -1 when the place
 * keeps no more. */
static int laws_add(int x, int y, int z, int m, float t, int kind) {
    if (x < 0 || z < 0 || y < 0 || x >= WX || z >= WZ || y >= WY || !laws_moves(m)) return -1;
    if (!place_heat.hot) {
        place_heat.hot = malloc(sizeof(Hot) * LAWS_HOTS);
        place_heat.slot = malloc(sizeof(int16_t) * LAWS_SLOTS);
        if (!place_heat.hot || !place_heat.slot) {
            free(place_heat.hot);
            free(place_heat.slot);
            place_heat.hot = NULL;
            place_heat.slot = NULL;
            return -1;
        }
        for (int i = 0; i < LAWS_SLOTS; i++) place_heat.slot[i] = -1;
        place_heat.count = place_heat.turn = place_heat.burning = 0;
    }
    if (place_heat.count == LAWS_HOTS) return -1;
    int k = place_heat.count++;
    place_heat.hot[k] = (Hot){(int16_t)x, (int16_t)y, (int16_t)z, (uint8_t)kind, (uint16_t)m, t, laws_holds_at(x, y, z, m), 0, laws_clock, 0};
    uint32_t i = laws_slot_of(x, y, z);
    while (place_heat.slot[i] >= 0) i = (i + 1) & (LAWS_SLOTS - 1);
    place_heat.slot[i] = (int16_t)k;
    if (kind == HOT_BURNING) place_heat.burning++;
    return k;
}

/* Lets hot spot k go (the last one takes its place). */
static void laws_drop(int k) {
    Hot* h = &place_heat.hot[k];
    if (h->kind == HOT_BURNING) place_heat.burning--;
    /* Out of the open table, those after it moved back (no tombstones). */
    uint32_t i = laws_slot_holding(k);
    place_heat.slot[i] = -1;
    for (uint32_t j = (i + 1) & (LAWS_SLOTS - 1); place_heat.slot[j] >= 0; j = (j + 1) & (LAWS_SLOTS - 1)) {
        int moved = place_heat.slot[j];
        const Hot* o = &place_heat.hot[moved];
        uint32_t home = laws_slot_of(o->x, o->y, o->z);
        /* Moved back to i when its home is not between i (excluded) and j. */
        if (((j - home) & (LAWS_SLOTS - 1)) >= ((j - i) & (LAWS_SLOTS - 1))) {
            place_heat.slot[i] = (int16_t)moved;
            place_heat.slot[j] = -1;
            i = j;
        }
    }
    int last = --place_heat.count;
    if (k != last) {
        place_heat.slot[laws_slot_holding(last)] = (int16_t)k;
        place_heat.hot[k] = place_heat.hot[last];
    }
    if (place_heat.turn > place_heat.count) place_heat.turn = 0;
}

static void pressure_clear(int d); /* pressure.c */
static void parts_clear(int d); /* parts.c */
static void pressure_reset(void);

/* Clears what place d kept (dims.c, dim_clear). */
static void laws_clear(int d) {
    pressure_clear(d);
    parts_clear(d);
    free(heat_in[d].hot);
    free(heat_in[d].slot);
    memset(&heat_in[d], 0, sizeof heat_in[d]);
}

/* Forgets all heat, as a new world opens (dims_reset). */
static void laws_reset(void) {
    for (int d = 0; d < MAX_DIMS; d++) laws_clear(d);
    laws_clock = 0;
    pressure_reset();
    memset(laws_look_turn, 0, sizeof laws_look_turn);
    laws_felt_forget();
}

/* The temperature at x, y, z of the place the rules act in. */
static float laws_temp_at(int x, int y, int z) {
    int k = laws_find(x, y, z);
    return k >= 0 ? place_heat.hot[k].t : laws_ambient(x, y, z);
}

/* The heat that goes in dt seconds between a and b, from a, holding ca and
 * cb joules a degree, with g watts a degree between them: worked out
 * exactly, so it comes to rest and never goes past, however long dt is.
 * cb <= 0: b is the air or the ground, which no heat moves. */
static float laws_exchange(float ta, float ca, float tb, float cb, float g, float dt) {
    if (g <= 0 || dt <= 0 || ta == tb) return 0;
    float c = cb > 0 ? ca * cb / (ca + cb) : ca;
    return (ta - tb) * c * -expm1f(-g * dt / c);
}

/* Watts a degree between matters a and b, face to face: in series, the
 * one that lets less through decides. */
/* A liquid carries heat by moving (convection): water lets it through as
 * if it conducted LAWS_FLOWS, not its own 0.6 (a pot boils in minutes). */
#define LAWS_FLOWS 60.0f
static float laws_conduct(int m) {
    float k = matters[m].conduct;
    return matter_share(m, S_WATER) >= 900 ? fmaxf(k, LAWS_FLOWS) : k;
}

static float laws_between(int a, int b) {
    float ka = laws_conduct(a), kb = laws_conduct(b);
    return LAWS_PACE * 2 * ka * kb / (ka + kb);
}

static const int face_d[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};

/* Starts hot spot h burning: what it held leaves the heat the tests count,
 * and the fire holds it at the flame's. */
static void laws_kindle(Hot* h) {
    laws_given_out += (double)h->holds * (h->t - laws_ambient(h->x, h->y, h->z));
    h->kind = HOT_BURNING;
    h->t = LAWS_FLAME;
    h->fuel = fmaxf(matters[h->matter].density * matters[h->matter].burns / 17.0f, 1.0f); /* kilograms, as wood's */
    place_heat.burning++;
}

/* Watts a degree from a flame to what is beside it, [f] the face from the
 * flame: what is above takes most. */
static float laws_flame_to(int f) { return LAWS_PACE * (f == 2 ? flame_up : f == 3 ? flame_down : flame_side); }

/* Whether hot spot h is a furnace with something in it to burn: the block
 * over it is in its flame, as iron in a forge. */
static int laws_fed(const Hot* h) { return h->kind == HOT_PLAIN && h->fuel > 0 && h->grade; }

static float laws_source(int b);

/* The heat of a campfire's flame burning fuel of grade megajoules a kilogram. */
static float camp_flame(float grade) { return fminf(FIRE_MOST, CAMP_PER_MJ * grade); }

/* Updates hot spot k for dt seconds. */
static void laws_update(int k, float dt) {
    Hot* h = &place_heat.hot[k];
    int x = h->x, y = h->y, z = h->z, world = this_dim->kind == DIM_WORLD;
    int depth = world ? laws_depth(x, y, z) : 0;
    float air = laws_air(y, depth);
    /* Its block gone or changed: a source is a source while it stands, a
     * fire while what burns does. */
    if (matter_at(x, y, z) != h->matter) {
        if (h->kind == HOT_PLAIN) laws_given_out += (double)h->holds * (h->t - air);
        laws_drop(k);
        return;
    }
    if (h->kind == HOT_BURNING && (h->fuel -= LAWS_BURN_RATE * dt) <= 0) {
        set_block(x, y, z, AIR); /* burned out: what is left goes up as smoke and ash */
        laws_drop(k);
        return;
    }
    /* A fed furnace: what it burns this time warms it, up to the flame's heat. */
    if (h->kind == HOT_PLAIN && h->fuel > 0 && h->grade) {
        float e = fminf(h->fuel, FIRE_RATE * h->grade * 1e6f * dt);
        h->fuel -= e;
        if (h->fuel < 1) h->fuel = 0;
        float room = (fminf(FIRE_MOST, FIRE_PER_MJ * h->grade) - h->t) * h->holds;
        if (e > room) e = fmaxf(room, 0);
        h->t += e / h->holds;
        laws_flames_gave += e;
    }
    /* A source with fuel put on it (a campfire with coal): hotter while it
     * burns, then back to its own heat. */
    if (h->kind == HOT_SOURCE && h->fuel > 0) {
        h->fuel -= fminf(h->fuel, CAMP_RATE * h->grade * 1e6f * dt);
        if (h->fuel < 1) h->fuel = 0, h->grade = 0;
        float own = laws_source(block_at(x, y, z));
        h->t = h->fuel > 0 ? fmaxf(own, camp_flame(h->grade)) : own;
    }
    int plain = h->kind == HOT_PLAIN, open = 0;
    float was = h->t;
    for (int f = 0; f < 6; f++) {
        int nx = x + face_d[f][0], ny = y + face_d[f][1], nz = z + face_d[f][2];
        int j = laws_find(nx, ny, nz);
        if (j >= 0) {
            Hot* o = &place_heat.hot[j];
            if (!plain) continue; /* a flame gives to a hot spot when that one is updated */
            float q;
            if (o->kind != HOT_PLAIN) { /* from the flame, whole: it never takes its half */
                q = laws_exchange(h->t, h->holds, o->t, 0, laws_flame_to(f ^ 1), dt);
                laws_flames_gave -= q;
            } else if (f == 3 && laws_fed(o)) {
                continue; /* a fed furnace under it gives it its flame when the furnace is updated */
            } else if (f == 2 && laws_fed(h)) { /* the block over a fed furnace is in its flame, whole */
                q = laws_exchange(h->t, h->holds, o->t, o->holds, laws_flame_to(2), dt);
                o->t += q / o->holds;
            } else {
                q = laws_exchange(h->t, h->holds, o->t, o->holds, laws_between(h->matter, o->matter) * 0.5f, dt);
                o->t += q / o->holds;
            }
            h->t -= q / h->holds;
            continue;
        }
        int nb = block_at(nx, ny, nz);
        if (nb == AIR) {
            open = 1;
            if (!plain) continue; /* the flame's own heat to the open air is not counted */
            float q = laws_exchange(h->t, h->holds, air, 0, LAWS_PACE * (f == 2 ? air_up : f == 3 ? air_down : air_side), dt);
            h->t -= q / h->holds;
            laws_given_out += q;
            continue;
        }
        int nm = matter_at(nx, ny, nz);
        if (!laws_moves(nm)) continue;
        /* A block at the air's temperature: kept when this one is far
         * enough from the air, else the ground takes it, as the air does. */
        /* Its depth from this one's: the same beside (near enough for what
         * the ground takes), one less above if it is earth, one more below
         * if this is. Worked out whole when it is kept. */
        int ndepth = !world ? 0 : f == 2 ? depth - is_earth(nb) : f == 3 ? depth + is_earth(block_at(x, y, z)) : depth;
        float nholds = laws_holds_at(nx, ny, nz, nm), nair, q;
        int wake = fabsf(h->t - air) >= LAWS_WAKE && place_heat.count < LAWS_HOTS;
        if (wake && world && f != 2 && f != 3) ndepth = laws_depth(nx, ny, nz);
        nair = laws_air(ny, ndepth);
        if (plain) q = laws_exchange(h->t, h->holds, nair, nholds, f == 2 && laws_fed(h) ? laws_flame_to(2) : laws_between(h->matter, nm), dt);
        else q = -laws_exchange(nair, nholds, h->t, 0, laws_flame_to(f), dt); /* the flame holds its heat */
        if (!(wake && laws_add(nx, ny, nz, nm, nair + q / nholds, HOT_PLAIN) >= 0)) laws_given_out += q;
        h = &place_heat.hot[k];
        if (plain) h->t -= q / h->holds;
        else laws_flames_gave += q;
    }
    if (!plain) return;
    /* What is hot enough catches fire where air touches it: the hotter, the
     * sooner. */
    float ignite = matters[h->matter].ignite;
    if (laws_fire_spreads && open && ignite > 0 && h->t >= ignite) {
        float chance = -expm1f(-(h->t - ignite + 10) / 50.0f * dt);
        if (rand01(x * 31 + (int)laws_frame, y, z * 17) < chance) {
            laws_kindle(h);
            return;
        }
    }
    /* Let go near the air's temperature, unless it is being warmed (or
     * cooled) away from it: what a flame warms is kept from the start. */
    int under = laws_find(x, y - 1, z); /* a fed furnace under it warms it in the furnace's own turn */
    if (fabsf(h->t - air) < LAWS_LET_GO && fabsf(h->t - air) <= fabsf(was - air) && h->fuel <= 0 &&
        !(under >= 0 && laws_fed(&place_heat.hot[under]))) {
        laws_given_out += (double)h->holds * (h->t - air);
        laws_drop(k);
    }
}

/* Heat that the block at x, y, z holds as a source, or 0. */
static float laws_source(int b) {
    switch (b) {
    case CAMPFIRE: return 650;
    case KILN: return laws_furnaces_burn ? 0 : 300; /* lit as they stand, until feeding them is in the game */
    case STOVE: return laws_furnaces_burn ? 0 : 200;
    case LAMP: return 45; /* a small flame behind glass: warm to the touch */
    default: return 0;
    }
}

/* Looks through a few columns round player s for sources not yet kept. */
static void laws_look(int s) {
    const Seat* p = &seats[s];
    int side = 2 * LAWS_LOOK_R + 1, px = (int)floorf(p->body.x), py = (int)floorf(p->body.y), pz = (int)floorf(p->body.z);
    for (int c = 0; c < LAWS_LOOK_COLS; c++) {
        uint32_t n = laws_look_turn[s]++ % (uint32_t)(side * side);
        int x = px - LAWS_LOOK_R + (int)(n % (uint32_t)side), z = pz - LAWS_LOOK_R + (int)(n / (uint32_t)side);
        if (x < 0 || z < 0 || x >= WX || z >= WZ) continue;
        /* Read from the column as block_at would, but a section all of one
         * block that is not hot (the air over the ground, solid stone) is
         * passed at once: the same sources found, for less. */
        const Column* col = slot_seen(this_dim, x / CHUNK, z / CHUNK)->column;
        if (!col) {
            if (slot_air(slot_seen(this_dim, x / CHUNK, z / CHUNK))) continue;
            col = column_wake(this_dim, x / CHUNK, z / CHUNK);
        }
        int y0 = py - LAWS_LOOK_R < 0 ? 0 : py - LAWS_LOOK_R, y1 = py + LAWS_LOOK_R >= WY ? WY - 1 : py + LAWS_LOOK_R;
        for (int y = y0; y <= y1; y++) {
            if (!col->part[y / SECTION] && laws_source(col->fill[y / SECTION]) <= 0) {
                y = (y / SECTION) * SECTION + SECTION - 1; /* the rest of the section */
                continue;
            }
            int b = column_get(col, x % CHUNK, y, z % CHUNK);
            float t = laws_source(b);
            if (t > 0 && laws_find(x, y, z) < 0) laws_add(x, y, z, matter_of_block(b), t, HOT_SOURCE);
        }
    }
}

/* Sets the block at x, y, z on fire now (a test, and later a player with a
 * flame). Returns whether it caught. */
static int laws_ignite(int x, int y, int z) {
    int m = matter_at(x, y, z);
    if (!laws_moves(m) || matters[m].ignite <= 0) return 0;
    int k = laws_find(x, y, z);
    if (k < 0) k = laws_add(x, y, z, m, laws_ambient(x, y, z), HOT_PLAIN);
    if (k < 0) return 0;
    Hot* h = &place_heat.hot[k];
    if (h->kind != HOT_PLAIN) return h->kind == HOT_BURNING;
    laws_kindle(h);
    return 1;
}

/* Kilograms of fuel a thing given to a furnace is: a lump of coal is a
 * load, a stick a little, a log or a board much. 0: not fuel. */
static float fuel_kg(int thing) {
    switch (thing) {
    case COAL: return 160; /* some ninety seconds in a furnace */
    case STICK: return 5;
    case WOOD: return 400;
    case PLANKS: return 300;
    case HALF_WOOD: return 200;
    case HALF_PLANKS: return 150;
    case LEAVES: return 30;
    case FAT: return 10;
    default: return 0;
    }
}

/* Feeds the furnace at x, y, z (a kiln or a stove) with n of thing, to
 * burn, or puts it on a campfire, which takes only what makes it hotter
 * and holds a few loads. Returns the joules it was given, 0 when it is
 * neither, what was given does not burn (or not hot enough for a
 * campfire), the campfire is full, or furnaces do not burn in this world. */
static float laws_feed(int x, int y, int z, int thing, int n) {
    int b = block_at(x, y, z), camp = b == CAMPFIRE;
    if (n <= 0 || thing <= AIR || thing >= THING_TYPES) return 0;
    if (!camp && (!laws_furnaces_burn || (b != KILN && b != STOVE))) return 0;
    int fm = matter_of_block(thing);
    float kg = fuel_kg(thing) * n, mj = fm > MATTER_NONE ? matters[fm].burns : 0;
    if (kg <= 0 || mj <= 0) return 0;
    if (camp && camp_flame(mj) <= laws_source(CAMPFIRE)) return 0;
    int k = laws_find(x, y, z);
    if (k >= 0 && place_heat.hot[k].matter != matter_at(x, y, z)) { /* what stood here before, not yet let go */
        if (place_heat.hot[k].kind == HOT_PLAIN) laws_given_out += (double)place_heat.hot[k].holds * (place_heat.hot[k].t - laws_ambient(x, y, z));
        laws_drop(k);
        k = -1;
    }
    if (k < 0) k = camp ? laws_add(x, y, z, matter_at(x, y, z), laws_source(CAMPFIRE), HOT_SOURCE)
                        : laws_add(x, y, z, matter_at(x, y, z), laws_ambient(x, y, z), HOT_PLAIN);
    if (k < 0) return 0;
    Hot* h = &place_heat.hot[k];
    if (h->kind != (camp ? HOT_SOURCE : HOT_PLAIN)) return 0;
    if (camp && h->fuel + kg * mj * 1e6f > CAMP_MOST_KG * fmaxf(mj, h->grade) * 1.001e6f) return 0;
    float joules = kg * mj * 1e6f;
    /* What burns now is the better of what is in it and what came. */
    if (!h->grade || mj > h->grade) h->grade = (uint8_t)fminf(255, mj + 0.5f);
    h->fuel += joules;
    if (camp) h->t = fmaxf(h->t, camp_flame(h->grade));
    return joules;
}

/* Where the players are, for laws_near: gathered once a step. */
typedef struct {
    int dim;
    float x, z;
} LawsPerson;
static LawsPerson laws_people[MAX_PLAYERS];
static int laws_people_count;

/* Whether hot spot h is near a player in this place. */
static int laws_near(const Hot* h) {
    for (int i = 0; i < laws_people_count; i++)
        if (laws_people[i].dim == here_i && fabsf(laws_people[i].x - h->x) < LAWS_NEAR && fabsf(laws_people[i].z - h->z) < LAWS_NEAR)
            return 1;
    return 0;
}

/* Updates a hot spot that has been waiting since h->seen: in pieces when it
 * waited long, so what burned beside it is counted. */
static void laws_catch_up(int k) {
    double wait = laws_clock - place_heat.hot[k].seen;
    if (wait <= 0) return;
    int pieces = wait > LAWS_PIECE ? (int)ceil(wait / LAWS_PIECE) : 1;
    if (pieces > LAWS_CATCH) pieces = LAWS_CATCH;
    float piece = (float)(wait / pieces);
    int x = place_heat.hot[k].x, y = place_heat.hot[k].y, z = place_heat.hot[k].z;
    for (int p = 0; p < pieces; p++) {
        k = laws_find(x, y, z);
        if (k < 0) return; /* let go, or burned out */
        laws_update(k, piece);
    }
    k = laws_find(x, y, z);
    if (k >= 0) place_heat.hot[k].seen = laws_clock;
}

/* The laws, once a step for the whole world (game_step_all). */
static void laws_step(int frame, float dt, int paused) {
    if (paused || dt <= 0) return;
    laws_clock += dt;
    laws_frame = (uint32_t)frame;
    int was = here_i;
    /* Where everyone is, and the sources near each. */
    laws_people_count = 0;
    for (int i = 0; i < MAX_PLAYERS; i++)
        if (seats[i].used && seats[i].dim >= 0 && seats[i].dim < MAX_DIMS && dims[seats[i].dim].used) {
            laws_people[laws_people_count++] = (LawsPerson){seats[i].dim, seats[i].body.x, seats[i].body.z};
            here_i = seats[i].dim;
            laws_look(i);
        }
    /* The hot spots, in turn, over every place. */
    int budget = LAWS_BUDGET;
    for (int d = 0; d < MAX_DIMS && budget > 0; d++) {
        if (!dims[d].used || !heat_in[d].count) continue;
        here_i = d;
        int blaze = place_heat.burning > LAWS_BLAZE && laws_clock - place_heat.awake_at >= 1.0;
        if (blaze) place_heat.awake_at = laws_clock;
        for (int looked = place_heat.count; looked > 0 && budget > 0 && place_heat.count; looked--) {
            if (place_heat.turn >= place_heat.count) place_heat.turn = 0;
            int k = place_heat.turn++;
            Hot* h = &place_heat.hot[k];
            if (!blaze && !laws_near(h)) continue;
            budget--;
            int x = h->x, y = h->y, z = h->z;
            laws_catch_up(k);
            /* Let go: the last one is in its place now, and its turn is next. */
            if (k < place_heat.count && (place_heat.hot[k].x != x || place_heat.hot[k].y != y || place_heat.hot[k].z != z))
                place_heat.turn = k;
        }
    }
    here_i = was;
}

/* ---- The body and the cold --------------- */

/* The cold is a body losing heat faster than it makes it. The body makes
 * heat burning food and loses it by the difference between its 37 degrees
 * and what it feels round it: the air, and the heat of what is hot nearby
 * (a campfire warms two or three blocks away). A coat keeps it in (wool is
 * mostly air caught in it), water takes it many times faster, a shelter
 * stops the wind. The mist's cold is the other side's law, not the lack
 * of heat: no fire takes it away, the light does (the mist is less there).
 *
 * How the world's cold goes is the world's choice (laws_cold_mode): by the
 * temperature, the simple one of before (step_survival), or none. In the
 * laboratory, the Antessala and the other side the cold keeps their own
 * rules, as before. */
enum { COLD_SIMPLE, COLD_TEMPERATURE, COLD_OFF };
static int laws_cold_mode = COLD_SIMPLE;

#define BODY_HEAT 37.0f
#define BODY_NEUTRAL 18.0f /* the air a body at rest, dry, without a coat, makes as much heat as it loses in */
#define BODY_FELT_EVERY 10 /* steps between two looks at what is hot round a player */
#define BODY_FELT_R 6      /* blocks a hot thing is felt from */

/* What is felt at x, y, z of the place the rules act in: the air, and what
 * is hot round it, the nearer the more (as the square of the distance),
 * at most 40 degrees more. */
static float laws_felt(float x, float y, float z) {
    float t = laws_ambient((int)floorf(x), (int)floorf(y + 1), (int)floorf(z)), more = 0;
    for (int k = 0; k < place_heat.count; k++) {
        const Hot* h = &place_heat.hot[k];
        float dx = h->x + 0.5f - x, dy = h->y + 0.5f - (y + 1), dz = h->z + 0.5f - z, d2 = dx * dx + dy * dy + dz * dz;
        if (d2 > BODY_FELT_R * BODY_FELT_R || h->t <= t) continue;
        more += (h->t - t) * 0.09f / fmaxf(d2, 1.0f);
    }
    return t + fminf(more, 40);
}

/* What player s felt round them when last looked (laws_felt), looked at
 * again every BODY_FELT_EVERY steps or in another place. */
typedef struct {
    int dim, born;
    uint32_t frame;
    float felt;
} FeltSeen;
static FeltSeen felt_seen[MAX_PLAYERS];
static void laws_felt_forget(void) { memset(felt_seen, 0, sizeof felt_seen); }

static float laws_felt_by(const Seat* s, uint32_t frame) {
    int i = (int)(s - seats);
    if (i < 0 || i >= MAX_PLAYERS) return laws_felt(s->body.x, s->body.y, s->body.z);
    FeltSeen* f = &felt_seen[i];
    if (f->frame && f->dim == here_i && f->born == dims[here_i].born && frame - f->frame < BODY_FELT_EVERY && frame >= f->frame)
        return f->felt;
    *f = (FeltSeen){here_i, dims[here_i].born, frame ? frame : 1, laws_felt(s->body.x, s->body.y, s->body.z)};
    return f->felt;
}

/* The warmth player s gains (or loses) a second, by the temperature: in the
 * same measure as step_survival's (a full reserve is MAX_WARMTH). [mist]:
 * how much of the mist is on them. */
static float laws_body_rate(const Seat* s, uint32_t frame, float mist, int sheltered, int in_water, int coat, int fed) {
    float felt = laws_felt_by(s, frame);
    float makes = fed ? 1.0f : 0.6f; /* an empty belly makes less heat */
    float loses = (BODY_HEAT - felt) / (BODY_HEAT - BODY_NEUTRAL);
    if (in_water) loses *= 2.0f;  /* water takes the heat away */
    else if (sheltered) loses *= 0.6f; /* out of the wind */
    if (coat && loses > 0) loses *= 0.5f; /* wool keeps it in */
    float balance = makes - loses;
    /* Warming up is quick by a fire; the cold eats the reserve slowly. */
    float rate = balance > 0 ? balance * 0.3f : balance * 0.107f;
    return rate - 0.03f * mist; /* the other side's cold: no fire takes it */
}

/* The world's choices for its laws, as the app or the server was told them
 * (WARDLIGHT_COLD: "temperature", "simple" or "off"; WARDLIGHT_FIRE:
 * "spreads"; WARDLIGHT_FURNACES: "burn", kilns and stoves burn what they are
 * fed). NULL: the default, the simple cold, fire that stays, furnaces
 * always hot. */
static void laws_options(const char* cold, const char* fire, const char* furnaces) {
    laws_cold_mode = cold && !strcmp(cold, "temperature") ? COLD_TEMPERATURE : cold && !strcmp(cold, "off") ? COLD_OFF : COLD_SIMPLE;
    laws_fire_spreads = fire && !strcmp(fire, "spreads");
    laws_furnaces_burn = furnaces && !strcmp(furnaces, "burn");
}

/* A made part (a tube, a wheel) is loose when it is put, and stands still
 * where it was put if something holds it up; it is fixed by a nail, a
 * weld or a fit. A world may have them fixed when put instead, as blocks
 * are (WARDLIGHT_PARTS "fixed"); read when made parts are in the world. */
static int parts_born_fixed;

/* The world's choices about furnaces and parts (WARDLIGHT_FURNACES "burn":
 * kilns and stoves only warm with what they are fed; WARDLIGHT_PARTS
 * "fixed"). NULL: as before. */
static void laws_options_more(const char* furnaces, const char* parts) {
    laws_furnaces_burn = furnaces && !strcmp(furnaces, "burn");
    parts_born_fixed = parts && !strcmp(parts, "fixed");
}
