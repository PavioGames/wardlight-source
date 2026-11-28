/* Wardlight: the laboratory of the Passage Station: the post that leads
 * down to it, the place itself, its generators and the Porteiro.
 * Part of the rules (sim.c): no drawing here. */

/* ---- The laboratory ---------------------------------------------------- */

/* An Altamar post stands on the surface where the seed puts it: a small
 * hut with an open hatch and stairs going down. Past the last step the
 * Sentinela slams the door behind the group, and they are in the
 * laboratory: a dimension of its own beside the world (dims.c), as the
 * other side is. Under the hut, in the world,
 * there is only stone.
 *
 * The laboratory is built from the seed: nine rooms on a grid, joined by
 * short corridors with a door in the middle of each. The room the stairs
 * come down into is the entrance; the other eight belong to three wings (the
 * grid's columns), each with a generator in one of its rooms. It is dark,
 * and some rooms are thick with mist. Starting a generator lights its
 * wing's rooms and electrifies its doors, and the mist of a lit room is
 * gone.
 *
 * The Porteiro goes through doors without power: he walks into one and
 * comes out of another. He hunts by sound (walking, landing, a generator
 * starting) and keeps out of lit rooms and of the entrance, where the
 * emergency light still burns. Whoever he touches wakes at the entrance;
 * what was turned back on stays on. With the three generators running no
 * door lets him through: he is thrown out into the last room lit, and the
 * light turns him to crystal. Then the laboratory is completed: it stays
 * lit, the door opens (the top of the stairs leads back out), everyone
 * there gets the portal pieces and the notes lie at the entrance. From
 * then on it is a place like any other, where the group can build.
 *
 * Only the group goes down (seats.c): the rest of the world stays where it
 * is, and a player not in the group can go down on their own later and
 * find the others there. The laboratory is made once, with the station,
 * and stays (dim_make with keep): while nobody is in it, it waits as the
 * bytes a save keeps it in, its blocks and what lab_keep writes (the
 * generators, whether it is completed, the Porteiro). */
#define LAB_STATION 0 /* the Passage Station's laboratory: its id among the places of its kind */
#define LAB_CHUNKS 4
#define LAB_ROOMS 9
#define LAB_ENTRANCE 1 /* the middle room of the first row */
#define LAB_WINGS 3
#define LAB_ALL ((1 << LAB_WINGS) - 1)
#define LAB_DOORS 12   /* 0-5 join rooms side by side (along x), 6-11 one row to the next (along z) */
#define LAB_X0 12      /* where the first room's inside starts, in x and z */
#define LAB_PITCH 15   /* from one room to the next */
#define LAB_SIDE 10    /* a room's inside */
#define LAB_FLOOR 8    /* the floor's blocks; feet stand on LAB_FEET */
#define LAB_FEET (LAB_FLOOR + 1)
#define LAB_TOP 13     /* the ceiling's blocks */
#define LAB_LID 12     /* the ceiling of a corridor */
#define LAB_WIDE (LAB_CHUNKS * CHUNK) /* its side, in blocks */

#define STATION_STEPS 7 /* down from the hut's floor; then a landing before the door */

/* In a laboratory: where the rules are acting (here_i). */
#define in_lab (this_dim->kind == DIM_LAB)
/* In the world itself, by its kind: what draws and sounds asks this, since a
 * client holds the one place its player is in as dimension 0, where
 * at_home is always true. */
#define in_world (this_dim->kind == DIM_WORLD)

enum { PORT_GONE, PORT_EMERGE, PORT_WALK, PORT_ENTER, PORT_CRYSTAL, PORT_STILL };
#define PORT_EMERGED 1 /* Porteiro.events: came out of a door in this step */
#define PORT_VANISHED 2 /* started into one */
#define PORT_CRACKED 4  /* the light took hold of him */

typedef struct {
    float x, y, z, yaw; /* his feet */
    float shown;        /* 0-1: how far out of the wall he is */
    float crystal;      /* 0-1: how far the light has turned him */
    float timer;        /* seconds left in the walls, or until a new place to walk to */
    float tx, tz;       /* where he walks to */
    float heard_x, heard_z, heard_for; /* the last thing he heard, and for how long he still goes after it */
    float wander;       /* seconds until he changes rooms on his own */
    int32_t state;      /* PORT_* */
    int32_t room;       /* the room he is in */
    int32_t trapped;    /* thrown out into the last room lit: the light has him */
    int32_t events;     /* PORT_EMERGED..., for what is heard of him in this step */
} Porteiro;

/* A laboratory's own state, one for each dimension (cleared in dim_clear):
 * what the players did there, and what the seed made of it. */
typedef struct {
    int built; /* made by lab_open (or brought back by lab_restore): its plan below is the place's */
    int on;   /* bit w: wing w's generator runs */
    int done; /* completed: lit, open, the Porteiro crystal */
    int last; /* the wing whose generator came on last (-1: none yet): where he stands, crystal */
    /* From the seed (lab_layout): */
    int doors; /* bit d: there is a door there */
    int mist;  /* bit r: room r is thick with mist until lit */
    int gen_x[LAB_WINGS], gen_z[LAB_WINGS]; /* each wing's generator: a block on the floor */
    int bench_x[LAB_WINGS], bench_z[LAB_WINGS]; /* each wing's bench (its machine), in another room of the wing */
    Porteiro p;
    int shards; /* 1: the crystal's shards were laid on the floor (lab_lay_shards) */
    int cots;   /* 1: the cots were laid in the entrance (lab_lay_cots) */
} Lab;
static Lab labs_in[MAX_DIMS];
#define lab (labs_in[here_i])

/* The station in the world: the middle of the hut's floor (station_y -1:
 * there is none). A save keeps it in the laboratory's own state, which is
 * made at the same time. */
static int station_x, station_y = -1, station_z;

static void lab_clear(int d) {
    memset(&labs_in[d], 0, sizeof labs_in[d]);
    labs_in[d].last = -1;
}

/* Keeps the numbers of l (a host's, or a save's) inside what a laboratory
 * can have: anything else becomes what a new one has. Returns how many
 * were out. */
static int lab_sane(Lab* l) {
    int fixed = 0;
#define FIX_INT(v, lo, hi, def) do { if ((v) < (lo) || (v) > (hi)) { (v) = (def); fixed++; } } while (0)
#define FIX_FLOAT(v, lo, hi, def) do { if (!((v) >= (lo) && (v) <= (hi))) { (v) = (def); fixed++; } } while (0)
    FIX_INT(l->built, 0, 1, 0);
    FIX_INT(l->on, 0, LAB_ALL, 0);
    FIX_INT(l->done, 0, 1, 0);
    FIX_INT(l->last, -1, LAB_WINGS - 1, -1);
    FIX_INT(l->doors, 0, (1 << LAB_DOORS) - 1, 0);
    FIX_INT(l->mist, 0, (1 << LAB_ROOMS) - 1, 0);
    for (int w = 0; w < LAB_WINGS; w++) {
        FIX_INT(l->gen_x[w], 0, LAB_WIDE - 1, 0);
        FIX_INT(l->gen_z[w], 0, LAB_WIDE - 1, 0);
        FIX_INT(l->bench_x[w], 0, LAB_WIDE - 1, 0);
        FIX_INT(l->bench_z[w], 0, LAB_WIDE - 1, 0);
    }
    Porteiro* p = &l->p;
    FIX_FLOAT(p->x, 0, LAB_WIDE, LAB_X0); FIX_FLOAT(p->y, 0, WY, LAB_FEET); FIX_FLOAT(p->z, 0, LAB_WIDE, LAB_X0);
    FIX_FLOAT(p->yaw, -1e4f, 1e4f, 0); FIX_FLOAT(p->shown, 0, 1, 0); FIX_FLOAT(p->crystal, 0, 1.5f, 0);
    FIX_FLOAT(p->timer, -1e4f, 1e4f, 0); FIX_FLOAT(p->tx, 0, LAB_WIDE, LAB_X0); FIX_FLOAT(p->tz, 0, LAB_WIDE, LAB_X0);
    FIX_FLOAT(p->heard_x, -1e4f, 1e4f, 0); FIX_FLOAT(p->heard_z, -1e4f, 1e4f, 0);
    FIX_FLOAT(p->heard_for, -1e4f, 1e4f, 0); FIX_FLOAT(p->wander, -1e4f, 1e4f, 0);
    FIX_INT(p->state, PORT_GONE, PORT_STILL, PORT_GONE);
    FIX_INT(l->shards, 0, 1, 0);
    FIX_INT(l->cots, 0, 1, 0);
    FIX_INT(p->room, 0, LAB_ROOMS - 1, 0);
    FIX_INT(p->trapped, 0, 1, 0);
    FIX_INT(p->events, 0, PORT_EMERGED | PORT_VANISHED | PORT_CRACKED, 0);
#undef FIX_INT
#undef FIX_FLOAT
    return fixed;
}

/* ---- Its shape --------------------------------------------------------- */

static void lab_room_origin(int room, int* x0, int* z0) {
    *x0 = LAB_X0 + LAB_PITCH * (room % 3);
    *z0 = LAB_X0 + LAB_PITCH * (room / 3);
}

/* The room x, z is inside, or -1 (a corridor, a wall). */
static int lab_room_at(float x, float z) {
    if (!(x >= LAB_X0 && z >= LAB_X0)) return -1;
    int c = ((int)floorf(x) - LAB_X0) / LAB_PITCH, r = ((int)floorf(z) - LAB_X0) / LAB_PITCH;
    if (c > 2 || r > 2) return -1;
    return x < LAB_X0 + LAB_PITCH * c + LAB_SIDE && z < LAB_X0 + LAB_PITCH * r + LAB_SIDE ? r * 3 + c : -1;
}

/* A room's wing (the entrance, and anything that is no room, has none). */
static int lab_wing(int room) { return room < 0 || room == LAB_ENTRANCE ? -1 : room % 3; }

/* A room with power: lit, and clear of mist. */
static int lab_room_lit(int room) { return lab.done || (lab_wing(room) >= 0 && ((lab.on >> lab_wing(room)) & 1)); }

/* A room the Porteiro keeps out of: lit, or the entrance with its emergency light. */
static int lab_room_safe(int room) { return room == LAB_ENTRANCE || lab_room_lit(room); }

/* The two rooms door d joins. */
static void lab_door_rooms(int d, int* a, int* b) {
    if (d < 6) { *a = d / 2 * 3 + d % 2; *b = *a + 1; }
    else { *a = d - 6; *b = *a + 3; }
}

/* A door has power when either of its rooms has: each generator feeds the
 * doors of its wing. */
static int lab_door_powered(int d) {
    int a, b;
    lab_door_rooms(d, &a, &b);
    return lab_room_lit(a) || lab_room_lit(b);
}

/* The middle of door d: its two blocks are x, z and the next along the
 * wall (x for a door between rows, z for one between rooms side by side). */
static void lab_door_spot(int d, int* x, int* z) {
    int a, b, x0, z0;
    lab_door_rooms(d, &a, &b);
    lab_room_origin(a, &x0, &z0);
    if (d < 6) { *x = x0 + LAB_SIDE + 2; *z = z0 + 4; }
    else { *x = x0 + 4; *z = z0 + LAB_SIDE + 2; }
}

/* Where door d opens into one of its rooms (side 0: the first): the spot
 * the Porteiro walks into it from, and comes out at. */
static int lab_mouth(int d, int side, float* x, float* z) {
    int a, b, x0, z0;
    lab_door_rooms(d, &a, &b);
    lab_room_origin(a, &x0, &z0);
    float along = side ? LAB_PITCH + 0.5f : LAB_SIDE - 0.5f;
    if (d < 6) { *x = x0 + along; *z = z0 + 5.0f; }
    else { *x = x0 + 5.0f; *z = z0 + along; }
    return side ? b : a;
}

static int lab_seed(void) { return world_seed * 131 + 17; }

/* What the seed decides: which doors there are, the rooms full of mist and
 * where each wing's generator stands. Every room can be reached: each side
 * wing runs down its column from a door of the entrance, and the middle
 * wing hangs from one of them. */
static void lab_layout(void) {
    int seed = lab_seed();
    lab.doors = 1 << 0 | 1 << 1 | 1 << 6 | 1 << 9 | 1 << 8 | 1 << 11 | 1 << 10;
    int side = hash3(seed, 1, 3) % 2; /* which side wing the middle one opens to */
    lab.doors |= 1 << (2 + side);
    int extra[4] = {7, 4, 5, 3 - side}; /* the other doors there could be */
    lab.doors |= 1 << extra[hash3(seed, 2, 5) % 4];
    if (hash3(seed, 3, 7) % 2) lab.doors |= 1 << extra[hash3(seed, 4, 9) % 4];
    /* Three of the eight rooms are thick with mist. */
    lab.mist = 0;
    for (int k = 0, n = 0; n < 3 && k < 64; k++) {
        int room = hash3(seed, k, 11) % LAB_ROOMS;
        if (room == LAB_ENTRANCE || ((lab.mist >> room) & 1)) continue;
        lab.mist |= 1 << room;
        n++;
    }
    /* A generator in one room of each wing, in a corner (the doors are in
     * the middle of the walls). */
    for (int w = 0; w < LAB_WINGS; w++) {
        int row = w == 1 ? 1 + hash3(seed, w, 13) % 2 : hash3(seed, w, 13) % 3, corner = hash3(seed, w, 15) % 4, x0, z0;
        lab_room_origin(row * 3 + w, &x0, &z0);
        lab.gen_x[w] = x0 + (corner & 1 ? LAB_SIDE - 2 : 1);
        lab.gen_z[w] = z0 + (corner & 2 ? LAB_SIDE - 2 : 1);
        /* Its bench, in a corner of another room of the wing: the one the
         * middle wing has left, one of the two of a side wing. */
        int other = w == 1 ? 3 - row : (row + 1 + (int)(hash3(seed, w, 17) % 2)) % 3;
        corner = hash3(seed, w, 19) % 4;
        lab_room_origin(other * 3 + w, &x0, &z0);
        lab.bench_x[w] = x0 + (corner & 1 ? LAB_SIDE - 2 : 1);
        lab.bench_z[w] = z0 + (corner & 2 ? LAB_SIDE - 2 : 1);
    }
}

/* The generator whose block is at x, y, z (where the rules are acting), or -1. */
static int lab_generator_at(int x, int y, int z) {
    for (int w = 0; w < LAB_WINGS && in_lab; w++)
        if (x == lab.gen_x[w] && z == lab.gen_z[w] && y == LAB_FEET) return w;
    return -1;
}

/* The bench whose spot is x, y, z (where the rules are acting), or -1;
 * what stands there may be something else, in a laboratory kept from
 * before there were benches (lab_bench_put). */
static int lab_bench_spot(int x, int y, int z) {
    for (int w = 0; w < LAB_WINGS && in_lab && lab.built; w++)
        if (x == lab.bench_x[w] && z == lab.bench_z[w] && y == LAB_FEET) return w;
    return -1;
}

static int is_bench(int b) { return b == LAB_BENCH || b == LAB_BENCH_ON; }

/* Whether wing w's bench works: its generator runs (and the bench is there). */
static int lab_bench_works(int w) {
    return w >= 0 && w < LAB_WINGS && ((lab.on >> w) & 1) && is_bench(block_at(lab.bench_x[w], LAB_FEET, lab.bench_z[w]));
}

/* Wing w's bench as its power says, turned to face into its room: with
 * lab_set once the place stands, with world_put while it is being made.
 * Only where a bench stands, or nothing (a laboratory kept from before
 * there were benches, where a player may have built on the spot). */
static void lab_bench_put(int w, void (*put)(int, int, int, int)) {
    int x = lab.bench_x[w], z = lab.bench_z[w], x0, z0, now = block_at(x, LAB_FEET, z);
    int want = (lab.on >> w) & 1 ? LAB_BENCH_ON : LAB_BENCH;
    if (now != AIR && !is_bench(now)) return;
    lab_room_origin(lab_room_at(x + 0.5f, z + 0.5f), &x0, &z0);
    int face = x - x0 < LAB_SIDE / 2 ? 0 : 1; /* toward the middle of the room, along x */
    if (now != want) put(x, LAB_FEET, z, want);
    if (facing_at(x, LAB_FEET, z) != face) set_facing(x, LAB_FEET, z, face);
}

/* A room's two ceiling lights, lit or dark: with lab_set once the place
 * stands (so the light spreads and the other players get it), with
 * world_put while it is being made. */
static void lab_room_lights(int room, int lit, void (*put)(int, int, int, int)) {
    int x0, z0;
    lab_room_origin(room, &x0, &z0);
    put(x0 + 2, LAB_TOP, z0 + 4, lit ? LAMP : GLASS);
    put(x0 + 7, LAB_TOP, z0 + 5, lit ? LAMP : GLASS);
}

/* The light over a door: on while the door has power. */
static void lab_door_light(int d, void (*put)(int, int, int, int)) {
    int x, z, lit = lab_door_powered(d);
    if (!((lab.doors >> d) & 1)) return;
    lab_door_spot(d, &x, &z);
    put(x, LAB_LID, z, lit ? LAMP : GLASS);
    put(d < 6 ? x : x + 1, LAB_LID, d < 6 ? z + 1 : z, lit ? LAMP : GLASS);
}

/* Where the stairs end in the entrance: the top step under the door, and
 * the way out once the laboratory is completed. */
static void lab_exit_spot(float* x, float* y, float* z) {
    int x0, z0;
    lab_room_origin(LAB_ENTRANCE, &x0, &z0);
    *x = x0 + LAB_SIDE - 0.5f;
    *y = LAB_FEET + 3.0f;
    *z = z0 + 0.5f;
}

/* The laboratory changing its own blocks once it stands (its lights):
 * set_block, with the structure open for it. */
static void lab_set(int x, int y, int z, int b) {
    structure_open++;
    set_block(x, y, z, b);
    structure_open--;
}

/* Whether x, y, z is part of the structure of the laboratory the rules are
 * acting in: everything lab_generate leaves solid (walls, floor, ceiling and
 * its lights, the doorways' thresholds and lights, the stairs, the door at
 * their top, the generators and the benches). It is so always, completed
 * or not: what the players build there is theirs to break, the structure
 * never. Worked out from the seed's plan, so the save keeps nothing for it. */
static int lab_holds(int x, int y, int z) {
    if (!in_lab || !lab.built) return 0;
    int x0, z0;
    lab_room_origin(LAB_ENTRANCE, &x0, &z0);
    if (z == z0 && x >= x0 + LAB_SIDE - 3 && x <= x0 + LAB_SIDE - 1) { /* the stairs, and the well over them */
        int k = x - (x0 + LAB_SIDE - 4);
        if (y >= LAB_FEET && y < LAB_FEET + k) return 1;
        if (y >= LAB_TOP && y <= LAB_TOP + 2) return 0;
    }
    for (int w = 0; w < LAB_WINGS; w++)
        if (x == lab.gen_x[w] && z == lab.gen_z[w] && y == LAB_FEET) return 1;
    if (lab_bench_spot(x, y, z) >= 0) return is_bench(block_at(x, y, z)); /* the bench, not what a player built there */
    if (y >= LAB_FEET && y < LAB_TOP && lab_room_at(x + 0.5f, z + 0.5f) >= 0) return 0;
    for (int d = 0; d < LAB_DOORS && y >= LAB_FEET && y < LAB_LID; d++) {
        int dx, dz;
        if (!((lab.doors >> d) & 1)) continue;
        lab_door_spot(d, &dx, &dz);
        int along = d < 6 ? x - dx : z - dz, wide = d < 6 ? z - dz : x - dx;
        if (along >= -2 && along <= 2 && wide >= 0 && wide <= 1) return 0;
    }
    return 1;
}

/* Makes the laboratory's blocks (where the rules are acting, a place just
 * made): solid all through, with the rooms, the corridors and the stairs
 * cut out of it. */
static void lab_generate(void) {
    for (int x = 0; x < WX; x++)
        for (int z = 0; z < WZ; z++)
            for (int y = 0; y < WY; y++) world_put(x, y, z, STONE_BRICKS);
    for (int room = 0; room < LAB_ROOMS; room++) {
        int x0, z0;
        lab_room_origin(room, &x0, &z0);
        for (int x = x0; x < x0 + LAB_SIDE; x++)
            for (int z = z0; z < z0 + LAB_SIDE; z++) {
                world_put(x, LAB_FLOOR, z, room == LAB_ENTRANCE ? PLANKS : STONE);
                for (int y = LAB_FEET; y < LAB_TOP; y++) world_put(x, y, z, AIR);
            }
        lab_room_lights(room, lab_room_lit(room), world_put);
    }
    for (int d = 0; d < LAB_DOORS; d++) {
        if (!((lab.doors >> d) & 1)) continue;
        int x, z;
        lab_door_spot(d, &x, &z);
        for (int along = -2; along <= 2; along++)
            for (int wide = 0; wide < 2; wide++) {
                int cx = d < 6 ? x + along : x + wide, cz = d < 6 ? z + wide : z + along;
                world_put(cx, LAB_FLOOR, cz, along ? STONE : PLANKS); /* the threshold */
                for (int y = LAB_FEET; y < LAB_LID; y++) world_put(cx, y, cz, AIR);
            }
        lab_door_light(d, world_put);
    }
    /* The stairs down from the door, along the entrance's first wall, the
     * well they come down through, and the emergency light at its top. */
    int x0, z0;
    lab_room_origin(LAB_ENTRANCE, &x0, &z0);
    for (int k = 1; k <= 3; k++) {
        int x = x0 + LAB_SIDE - 4 + k;
        for (int y = LAB_FEET; y < LAB_FEET + k; y++) world_put(x, y, z0, STONE_BRICKS);
        for (int y = LAB_TOP; y <= LAB_TOP + 2; y++) world_put(x, y, z0, AIR);
    }
    world_put(x0 + LAB_SIDE - 2, LAB_TOP + 3, z0, LAMP);
    world_put(x0 + LAB_SIDE, LAB_FEET + 3, z0, SHADE); /* the door the Sentinela shut, in the wall by the top step */
    world_put(x0 + LAB_SIDE, LAB_FEET + 4, z0, SHADE);
    for (int w = 0; w < LAB_WINGS; w++) {
        world_put(lab.gen_x[w], LAB_FEET, lab.gen_z[w], BRICKS);
        lab_bench_put(w, world_put);
    }
}

/* How far one sees in the laboratory: dark all through, and in a room thick
 * with mist hardly an arm and a step (the author, 22/11: the mist that hides
 * the Porteiro, the same for everyone at every graphics level). He hunts by
 * sound and is heard breathing from 10 blocks, so this is how far he is seen,
 * not how far he finds anyone; the lights over the doors show through it
 * (the drawing's glow_through). [mist] 0-1, as Seat.lab_mist closes in. */
#define LAB_SIGHT 22.0f
#define LAB_MIST_SIGHT 4.0f
static float lab_sight(float mist) { return LAB_SIGHT + (LAB_MIST_SIGHT - LAB_SIGHT) * fminf(1, fmaxf(0, mist)); }

/* How thick the mist is at x, z inside: all of it in a room that has it,
 * until that room is lit. */
static float lab_mist_at(float x, float z) {
    int room = lab_room_at(x, z);
    return room >= 0 && ((lab.mist >> room) & 1) && !lab_room_lit(room) ? 1.0f : 0.0f;
}

/* The laboratory has no sky: dark, with just enough to tell a wall from a
 * doorway. The lit rooms have their lamps. */
static Sky lab_sky(void) {
    Sky s;
    memset(&s, 0, sizeof s);
    s.sky[0] = 0.015f; s.sky[1] = 0.015f; s.sky[2] = 0.02f;
    s.ambient[0] = 0.14f; s.ambient[1] = 0.14f; s.ambient[2] = 0.17f;
    s.sun_dir[1] = -1;
    return s;
}

/* The sky where the rules are acting: the world's, the other side's, a
 * laboratory's or an Antessala's. */
static Sky place_sky(void) { return away ? other_sky() : in_lab ? lab_sky() : in_ante ? ante_sky() : sky_at(shown_time()); }

/* Whether it is night where the rules are acting. Down in a laboratory or
 * in an Antessala it is neither: no night creature comes there. */
static int place_night(Sky sk) { return !in_lab && !in_ante && sk.sun_dir[1] < -0.04f; }

/* ---- The station, in the world -------------------------------------------- */

/* Whether the station fits with its middle at cx, cz: dry, natural ground
 * (an old world's buildings are never touched), deep enough for the
 * stairs, and (strict) flat, away from the beacons, the portal, the
 * villages and the start. */
static int station_fits(int cx, int cz, int strict) {
    if (cx < 8 || cz < 14 || cx >= WX - 8 || cz >= WZ - 8) return 0;
    int g = ground_top(cx, cz);
    if (g <= WATER_LEVEL + 1 || g < STATION_STEPS + 4 || g > WY - 9) return 0;
    for (int dx = -3; dx <= 3; dx++)
        for (int dz = -9; dz <= 4; dz++) {
            int top = ground_top(cx + dx, cz + dz);
            if (block_at(cx + dx, top, cz + dz) == WATER || block_at(cx + dx, top + 1, cz + dz) == WATER) return 0;
            if (strict && dz >= -4 && abs(top - g) > 2) return 0;
            for (int y = g - STATION_STEPS - 3; y <= g + 6; y++)
                if (!is_natural(block_at(cx + dx, y, cz + dz))) return 0;
        }
    if (!strict) return 1;
    int x, z;
    for (int k = 0; k < BEACONS; k++) {
        beacon_spot(k, &x, &z);
        if (abs(x - cx) < 14 && abs(z - cz) < 16) return 0;
    }
    portal_spot(&x, &z);
    if (abs(x - cx) < 12 && abs(z - cz) < 14) return 0;
    for (int v = 0; v < villages(); v++) {
        village_center(v, &x, &z);
        if (abs(x - cx) < 18 && abs(z - cz) < 20) return 0;
    }
    return abs(WX / 2 - cx) >= 14 || abs(WZ / 2 - cz) >= 16;
}

/* Builds the station in the world, where the seed puts it: a hut of stone
 * bricks with a doorway, the hatch in its floor and the stairs down under
 * its back wall to a landing and a dark door. Where no spot fits, the world
 * has none (station_y stays -1). Call with the rules acting in the world. */
static void place_station(void) {
    int seed = lab_seed(), cx = 0, cz = 0, found = 0;
    station_y = -1;
    for (int strict = 1; strict >= 0 && !found; strict--)
        for (int k = 0; k < 64 && !found; k++) {
            float a = rand01(seed, k, 21 + strict) * 6.2831853f, r = HEART_W * (0.12f + 0.3f * rand01(seed, k, 23 + strict)); /* in the heart (world.c) */
            cx = (int)(WX / 2 + cosf(a) * r);
            cz = (int)(WZ / 2 + sinf(a) * r);
            found = station_fits(cx, cz, strict);
        }
    if (!found) {
        printf("blocks: no room in this world for the station\n");
        return;
    }
    int g = ground_top(cx, cz);
    clear_trees(cx, cz - 3, 8);
    for (int dx = -2; dx <= 2; dx++)
        for (int dz = -3; dz <= 3; dz++) {
            int x = cx + dx, z = cz + dz, edge = abs(dx) == 2 || abs(dz) == 3;
            for (int y = g - 3; y < g; y++)
                if (!is_solid(block_at(x, y, z))) world_put(x, y, z, STONE);
            world_put(x, g, z, STONE_BRICKS);
            for (int dy = 1; dy <= 3; dy++) world_put(x, g + dy, z, edge ? STONE_BRICKS : AIR);
            world_put(x, g + 4, z, STONE_BRICKS);
            for (int y = g + 5; y < WY && y <= g + 8; y++) world_put(x, y, z, AIR);
        }
    world_put(cx, g + 1, cz + 3, AIR); /* the doorway */
    world_put(cx, g + 2, cz + 3, AIR);
    /* The stairs: a step down for each block towards the back, in a well of
     * stone bricks one block wide, then the landing. */
    for (int i = 1; i <= STATION_STEPS + 2; i++) {
        int z = cz + 1 - i, step = g - (i < STATION_STEPS ? i : STATION_STEPS), wall = i == STATION_STEPS + 2;
        for (int dx = -1; dx <= 1; dx++)
            for (int y = step - 1; y <= step + 5 && y <= g; y++) {
                int open = dx == 0 && !wall && y > step && y <= step + 4;
                world_put(cx + dx, y, z, open ? AIR : STONE_BRICKS);
            }
        if (wall) { /* the door at the bottom, which only the Sentinela opens */
            world_put(cx, step + 1, z, SHADE);
            world_put(cx, step + 2, z, SHADE);
        }
    }
    station_x = cx;
    station_y = g;
    station_z = cz;
    printf("blocks: the station stands at %d %d %d\n", cx, g, cz);
}

/* The landing at the bottom of the station's stairs: stepping on it is
 * going in. */
static void station_landing(float* x, float* y, float* z) {
    *x = station_x + 0.5f;
    *y = station_y - STATION_STEPS + 1.0f;
    *z = station_z - STATION_STEPS + 0.5f;
}

/* Where the k-th of a group stands in the hut on coming back out: round the hatch. */
static void station_spot(int k, float* x, float* y, float* z) {
    static const int at[][2] = {{0, 2}, {-1, 2}, {1, 2}, {-1, 1}, {1, 1}, {0, 1}, {-1, 0}, {1, 0}};
    const int spots = (int)(sizeof at / sizeof at[0]);
    k = (k % spots + spots) % spots;
    *x = station_x + at[k][0] + 0.5f;
    *y = station_y + 1.0f;
    *z = station_z + at[k][1] + 0.5f;
}

/* ---- What a save keeps of it ---------------------------------------------- */

/* A laboratory's own bytes in a save (inside its place, save.c): its size
 * first, so that later games can add to the end. */
typedef struct {
    uint32_t size;
    int32_t station[3]; /* the station in the world (y -1: none) */
    int32_t on, done, last;
    Porteiro p;
    int32_t shards; /* Lab.shards; a save from before them has none (0) */
    int32_t cots;   /* Lab.cots; a save from before them has none (0) */
} LabSave;

static void lab_keep(Bytes* out) {
    LabSave ls;
    memset(&ls, 0, sizeof ls);
    ls.size = sizeof ls;
    ls.station[0] = station_x; ls.station[1] = station_y; ls.station[2] = station_z;
    ls.on = lab.on;
    ls.done = lab.done;
    ls.last = lab.last;
    ls.p = lab.p;
    ls.p.events = 0;
    ls.shards = lab.shards;
    ls.cots = lab.cots;
    bytes_put(out, &ls, sizeof ls);
}

static void lab_porteiro_start(void);
static void lab_show_note(void);

/* Takes back what lab_keep wrote (or a later game, longer: what this one
 * knows of it). Anything out of range (a damaged or edited save) becomes
 * what a laboratory nobody went into has; a station that does not fit the
 * world is none. Returns 0 for bytes too short to be a laboratory's. */
static int lab_restore(Cursor* in) {
    LabSave ls;
    memset(&ls, 0, sizeof ls);
    uint32_t size = 0;
    if (!cursor_take(in, &size, sizeof size) || size < offsetof(LabSave, p) || size - sizeof size > in->left) return 0;
    size_t n = size < sizeof ls ? size : sizeof ls;
    cursor_take(in, (uint8_t*)&ls + sizeof size, n - sizeof size);
    cursor_skip(in, size - n);
    int side = dims[0].chunks * CHUNK, x = ls.station[0], y = ls.station[1], z = ls.station[2];
    station_y = -1;
    if (x >= 8 && z >= 14 && x < side - 8 && z < side - 8 && y >= STATION_STEPS + 4 && y <= WY - 9) {
        station_x = x;
        station_y = y;
        station_z = z;
    }
    lab_layout();
    lab.built = 1;
    lab.on = ls.on;
    lab.done = ls.done;
    lab.last = ls.last;
    lab.p = ls.p;
    lab.shards = ls.shards;
    lab.cots = ls.cots;
    if (size < offsetof(LabSave, shards)) lab_porteiro_start(); /* none kept: as a visit finds him */
    lab_sane(&lab);
    if (lab.done) lab.on = LAB_ALL;
    if (lab.last >= 0 && !((lab.on >> lab.last) & 1)) lab.last = -1;
    lab.p.events = 0;
    lab_show_note();
    return 1;
}

/* ---- In and out --------------------------------------------------------- */

/* Puts a player at the foot of the stairs in the entrance: on arriving,
 * and after the Porteiro (or hunger) had them. Nothing catches them for a
 * moment. */
static void lab_wake(Seat* s) {
    int k = (int)(s - seats) % MAX_PLAYERS, x0, z0;
    lab_room_origin(LAB_ENTRANCE, &x0, &z0);
    s->body.x = x0 + 6 - k % 4 + 0.5f;
    s->body.z = z0 + k / 4 + 0.5f;
    s->body.y = LAB_FEET;
    s->body.vy = 0;
    if (s->grab_by >= 0) night_of(s->dim)[s->grab_by].hunting = 0;
    s->grab_by = -1;
    s->lab_grace = 5.0f;
    s->lab_noise = 0;
    s->lab_px = s->body.x;
    s->lab_pz = s->body.z;
    s->lab_air = 0;
    s->pick_x = s->body.x;
    s->pick_z = s->body.z;
}

/* Where the Porteiro stands when the light takes him: out in the room of
 * the generator of wing w, a few steps from it. */
static void lab_trap_spot(int wing, float* x, float* z) {
    int room = lab_room_at(lab.gen_x[wing] + 0.5f, lab.gen_z[wing] + 0.5f), x0, z0;
    lab_room_origin(room < 0 ? LAB_ENTRANCE : room, &x0, &z0);
    *x = x0 + (lab.gen_x[wing] - x0 < LAB_SIDE / 2 ? 4.5f : LAB_SIDE - 4.5f);
    *z = z0 + (lab.gen_z[wing] - z0 < LAB_SIDE / 2 ? 4.5f : LAB_SIDE - 4.5f);
}

/* The Porteiro as a laboratory nobody went into has him: in the walls for
 * a while. */
static void lab_porteiro_start(void) {
    Porteiro* p = &lab.p;
    memset(p, 0, sizeof *p);
    p->y = LAB_FEET;
    p->state = PORT_GONE;
    p->timer = 10.0f;
    p->wander = 12.0f;
    p->room = LAB_ROOMS - 1;
    if (lab.done) {
        lab_trap_spot(lab.last >= 0 ? lab.last : 0, &p->x, &p->z);
        p->room = lab_room_at(p->x, p->z);
        if (p->room < 0) p->room = 0;
        p->state = PORT_STILL;
        p->shown = p->crystal = 1;
    }
}

/* The notes at the entrance, there once the laboratory is completed. */
static void lab_show_note(void) {
    int x0, z0;
    lab_room_origin(LAB_ENTRANCE, &x0, &z0);
    note_x[NOTE_LAB] = x0 + 2.5f;
    note_y[NOTE_LAB] = LAB_FEET;
    note_z[NOTE_LAB] = z0 + 2.5f;
    note_yaw[NOTE_LAB] = 0.4f;
    note_here[NOTE_LAB] = lab.done != 0;
    /* The towers' note (what the laboratory as a base teaches: the
     * Lamp-post, wards.c) lies by the machine of the wing after the last
     * one lit, a step into its room: not where the Porteiro stands. */
    int w = ((lab.last < 0 ? 0 : lab.last) + 1) % LAB_WINGS, room = lab_room_at(lab.bench_x[w] + 0.5f, lab.bench_z[w] + 0.5f);
    lab_room_origin(room < 0 ? LAB_ENTRANCE : room, &x0, &z0);
    float cx = x0 + LAB_SIDE / 2.0f, cz = z0 + LAB_SIDE / 2.0f, bx = lab.bench_x[w] + 0.5f, bz = lab.bench_z[w] + 0.5f;
    note_x[NOTE_WARDS] = bx + (cx > bx ? 1.2f : cx < bx ? -1.2f : 0);
    note_y[NOTE_WARDS] = LAB_FEET;
    note_z[NOTE_WARDS] = bz + (cz > bz ? 1.2f : cz < bz ? -1.2f : 0);
    note_yaw[NOTE_WARDS] = -0.3f;
    note_here[NOTE_WARDS] = lab.done != 0;
}

/* The Passage Station's laboratory as it is now: brought back from where it
 * waited, or made with the station. Returns its dimension, or -1 when there
 * is no room for it now. */
static int lab_open(void) {
    int d = dim_open(DIM_LAB, LAB_STATION);
    if (d >= 0) { /* one kept from before there were benches gets them */
        int was = act_in(d);
        for (int w = 0; w < LAB_WINGS; w++) lab_bench_put(w, lab_set);
        act_in(was);
    }
    if (d >= 0 || waiting_find(DIM_LAB, LAB_STATION)) return d;
    if ((d = dim_make(DIM_LAB, LAB_STATION, LAB_CHUNKS, 1)) < 0) return -1;
    int was = act_in(d);
    lab_clear(d);
    lab_layout();
    lab_generate();
    lab.built = 1;
    count_lamps();
    mark_all_dirty();
    lab_porteiro_start();
    lab_show_note();
    act_in(was);
    return d;
}

/* The station of a world being opened (step.c): where a save keeps it, in
 * its laboratory's own state; or, in a new world (or one saved before there
 * was a station), put in the world now, with its laboratory, which keeps
 * it from then on. Call with the rules acting in the world. */
static void station_open(void) {
    station_y = -1;
    if (dim_find(DIM_LAB, LAB_STATION) < 0 && !waiting_find(DIM_LAB, LAB_STATION)) place_station();
    lab_open(); /* a kept one finds the station in lab_restore */
}

/* Player s wakes at the entrance of the laboratory in dimension d, coming
 * down as the k-th of their group: in the hut, by the hatch, is where they
 * will come back out. */
static void lab_arrive(Seat* s, int d, int k) {
    float hx, hy, hz;
    dim_enter(s, d, 0, 0, 0);
    station_spot(k, &hx, &hy, &hz);
    s->home_x = hx; s->home_y = hy; s->home_z = hz;
    int was = act_in(d);
    lab_wake(s);
    s->lab_on_spot = 0;
    s->lab_mist = 0;
    act_in(was);
}

/* The door slammed behind the group: each of them hears it. */
static void lab_slam(Seat* const* going, int count) {
    Seat* acting = me;
    for (int k = 0; k < count; k++) {
        me = going[k];
        me->lab_slams++;
        play_sound(SND_BREAK_STONE, 0.9f, 0, 0.5f);
        play_sound(SND_STEP, 0.9f, 0, 0.4f);
    }
    me = acting;
}

/* Player s goes down, and the members of their group who are in the world
 * with them go too (they must be close by: group_may_cross). Returns 0 when
 * nobody went (no room for the place now). */
static int lab_go_down(Seat* s) {
    Seat* going[MAX_PLAYERS];
    int count = group_members_here(s, going), d = lab_open();
    if (d < 0) return 0;
    for (int k = 0; k < count; k++) lab_arrive(going[k], d, k);
    if (!labs_in[d].done) {
        int was = act_in(d);
        lab_slam(going, count);
        act_in(was);
    }
    if (me == s) here_i = s->dim;
    world_changed = 1;
    printf("blocks: %d down into the laboratory%s\n", count, labs_in[d].done ? ", completed" : "");
    return 1;
}

/* Player s goes back up to the world, into the hut. */
static void lab_go_up(Seat* s) {
    Player* p = &s->body;
    dim_leave(s);
    int was = act_in(0);
    while (p->y < WY && collides(p->x, p->y, p->z)) p->y += 1; /* someone built there meanwhile */
    act_in(was);
    if (me == s) here_i = s->dim;
    p->vy = 0;
    s->lab_on_spot = 1; /* not straight back down */
    s->lab_noise = s->lab_mist = 0;
    world_changed = 1;
    printf("blocks: %s is back up from the laboratory\n", s->name[0] ? s->name : "the player");
}

/* ---- Power ---------------------------------------------------------------- */

/* ---- The crystal's shards ------------------------------------------------ */

/* The light turns the Porteiro to crystal and the crystal sheds: a pile of
 * shards on the floor round him for each one there, the statue left whole. A pile is a half block that
 * breaks into SHARD_PILE_GIVES crystal shards, what a beacon's last step
 * and a Lamp-post's take (wards.c). The piles are blocks of the
 * laboratory's, not of its structure: anyone there may take one, and the
 * save and the network carry them as they carry any block. */
#define SHARD_PILE_GIVES 24
#define SHARD_SPOTS 16

/* Lays up to n piles round the Porteiro, on the floor of his room, where
 * there is air. Returns how many it laid. */
static int lab_lay_shards(int n) {
    static const int8_t at[SHARD_SPOTS][2] = {{2, 0}, {-2, 0}, {0, 2}, {0, -2}, {2, 2}, {-2, -2}, {2, -2}, {-2, 2},
                                              {3, 1}, {-3, -1}, {1, -3}, {-1, 3}, {3, -1}, {-3, 1}, {-1, -3}, {1, 3}};
    int px = (int)floorf(lab.p.x), pz = (int)floorf(lab.p.z), room = lab_room_at(lab.p.x, lab.p.z), laid = 0;
    for (int k = 0; k < SHARD_SPOTS && laid < n; k++) {
        int x = px + at[k][0], z = pz + at[k][1];
        if (lab_room_at(x + 0.5f, z + 0.5f) != room || room < 0) continue;
        if (block_at(x, LAB_FEET, z) != AIR || !is_solid(block_at(x, LAB_FLOOR, z))) continue;
        structure_open++;
        set_block(x, LAB_FEET, z, SHARD_PILE);
        set_form(x, LAB_FEET, z, MAKE_FORM(SHAPE_HALF, 0, 0));
        structure_open--;
        laid++;
    }
    lab.shards = 1;
    return laid;
}

/* ---- Living there ------------------------------------------------------- */

/* Completed, the laboratory is a base and one may live in it:
 * the Altamar's old cots stand at the back
 * of the entrance, and lying down on one (place on it) makes it where that
 * player wakes after fainting in the world, instead of at the start. Lying
 * down on a cot in the world (the Light's) makes it the start again. The
 * cots are blocks of the laboratory's, not of its structure: they break as
 * anything put there does, and whoever's cot is gone wakes at the foot of
 * the stairs. Several may share one. */
#define LAB_COTS 4

/* Lays the cots at the back of the entrance, in its corners (the doors are
 * in the middle of the walls), where there is air. */
static void lab_lay_cots(void) {
    static const int8_t at[LAB_COTS] = {0, 1, LAB_SIDE - 2, LAB_SIDE - 1};
    int x0, z0;
    lab_room_origin(LAB_ENTRANCE, &x0, &z0);
    for (int k = 0; k < LAB_COTS; k++) {
        int x = x0 + at[k], z = z0 + LAB_SIDE - 1;
        if (block_at(x, LAB_FEET, z) != AIR || !is_solid(block_at(x, LAB_FLOOR, z))) continue;
        structure_open++;
        set_block(x, LAB_FEET, z, COT);
        set_form(x, LAB_FEET, z, MAKE_FORM(SHAPE_HALF, DIR_PZ, 0));
        structure_open--;
    }
    lab.cots = 1;
}

/* The player the rules act for lies down on the cot at x, y, z (place on
 * it): in a completed laboratory, they live there from now on; in the
 * world, they wake at the start again. Returns 0 where a cot is only a cot
 * (the other side, a laboratory still dark), for the place to go on. */
static int lab_bed_use(int x, int y, int z) {
    if (in_lab && lab.done) {
        me->lives = LIVES_LAB;
        me->bed_x = x, me->bed_y = y, me->bed_z = z;
    } else if (at_home) {
        me->lives = LIVES_START;
    } else
        return 0;
    portal_tell(me, PORTAL_SAID_HOME, me->lives);
    play_at(SND_PLACE, &me->body, x + 0.5f, y + 0.5f, z + 0.5f, 0.5f);
    printf("blocks: %s now wakes %s\n", me->name[0] ? me->name : "the player", me->lives == LIVES_LAB ? "in the laboratory" : "at the start");
    return 1;
}

/* Player s fainted (in the world or in the laboratory, with the rules
 * acting there) and lives in the laboratory: they wake on their cot, or at
 * the foot of the stairs if it is gone; the way out is the station's hut.
 * Returns 0, leaving them where they are, when the laboratory cannot be
 * opened now (no room) or is not one they can live in. */
static int lab_bed_wake(Seat* s) {
    if (s->lives != LIVES_LAB) return 0;
    int d = s->dim;
    if (dims[d].kind == DIM_WORLD) {
        if ((d = lab_open()) < 0 || !labs_in[d].done) return 0;
        lab_arrive(s, d, (int)(s - seats));
    } else if (dims[d].kind != DIM_LAB || !labs_in[d].done)
        return 0;
    int was = act_in(d);
    if (block_at(s->bed_x, s->bed_y, s->bed_z) == COT && !collides(s->bed_x + 0.5f, s->bed_y + 0.5f, s->bed_z + 0.5f)) {
        s->body.x = s->pick_x = s->lab_px = s->bed_x + 0.5f;
        s->body.y = s->bed_y + 0.5f;
        s->body.z = s->pick_z = s->lab_pz = s->bed_z + 0.5f;
        s->body.vy = 0;
    }
    act_in(was);
    world_changed = 1;
    return 1;
}

/* The laboratory is completed: it stays lit and open, everyone in it takes
 * the portal pieces and the notes lie at the entrance; the crystal sheds a
 * pile of shards for each of them, and the cots wait at the entrance. */
static void lab_complete(void) {
    Seat* acting = me;
    lab.done = 1;
    lab.on = LAB_ALL;
    lab.p.state = PORT_STILL;
    lab.p.crystal = lab.p.shown = 1;
    lab_room_lights(LAB_ENTRANCE, 1, lab_set);
    for (int d = 0; d < LAB_DOORS; d++) lab_door_light(d, lab_set);
    for (int w = 0; w < LAB_WINGS; w++) lab_bench_put(w, lab_set);
    lab_show_note();
    int there = 0;
    for (int i = 0; i < MAX_PLAYERS; i++) there += seat_here(&seats[i]);
    int laid = lab_lay_shards(there > 0 ? there : 1);
    lab_lay_cots();
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Seat* s = &seats[i];
        if (!seat_here(s)) continue;
        /* It goes in even when the bag is full: nothing here is lost for lack of room. */
        if (s->inventory[PORTAL_PARTS] < MAX_CARRIED) s->inventory[PORTAL_PARTS]++;
        if (laid-- <= 0) { /* more of them than room on the floor: theirs straight to the bag */
            int has = s->inventory[CRYSTAL_SHARDS] + SHARD_PILE_GIVES;
            s->inventory[CRYSTAL_SHARDS] = (uint16_t)(has < MAX_CARRIED ? has : MAX_CARRIED);
        }
        s->lab_dones++;
        me = s;
        play_sound(SND_ACHIEVEMENT, 0.8f, 0, 1.0f);
    }
    me = acting;
    world_changed = 1;
    printf("blocks: the laboratory is completed\n");
}

/* Wing w's generator starts: its rooms light up, its doors take power and
 * the whole place hears it. With the last one, no door is left for the
 * Porteiro. */
static void lab_power(int w) {
    if (w < 0 || w >= LAB_WINGS || ((lab.on >> w) & 1)) return;
    Porteiro* p = &lab.p;
    lab.on |= 1 << w;
    lab.last = w;
    for (int room = 0; room < LAB_ROOMS; room++)
        if (lab_wing(room) == w) lab_room_lights(room, 1, lab_set);
    for (int d = 0; d < LAB_DOORS; d++) lab_door_light(d, lab_set);
    lab_bench_put(w, lab_set);
    for (int i = 0; i < MAX_PLAYERS; i++)
        if (seat_here(&seats[i])) seats[i].lab_powers++;
    world_changed = 1;
    printf("blocks: generator %d runs (%d of %d)\n", w, __builtin_popcount((unsigned)lab.on), LAB_WINGS);
    if (lab.done || p->state == PORT_STILL || p->state == PORT_CRYSTAL) return;
    if (lab.on == LAB_ALL) {
        /* Nowhere left to go: out of the walls, into the room just lit. */
        if (p->state != PORT_GONE) p->events |= PORT_VANISHED;
        lab_trap_spot(w, &p->x, &p->z);
        p->room = lab_room_at(p->x, p->z);
        if (p->room < 0) p->room = 0;
        p->state = PORT_EMERGE;
        p->shown = 0;
        p->trapped = 1;
        p->events |= PORT_EMERGED;
        return;
    }
    /* He heard that. Caught in the light of this wing, he is gone into the
     * nearest wall at once. */
    p->heard_x = lab.gen_x[w] + 0.5f;
    p->heard_z = lab.gen_z[w] + 0.5f;
    p->heard_for = 10.0f;
    if (p->state != PORT_GONE && lab_wing(p->room) == w) {
        p->state = PORT_ENTER;
        p->tx = p->x;
        p->tz = p->z;
        p->timer = 2.5f;
    }
}

/* ---- The Porteiro --------------------------------------------------------- */

#define PORT_REACH 1.2f /* this close, he has them */
#define PORT_WALK_SPEED 1.5f
#define PORT_HUNT_SPEED 3.1f /* the player walks at 4.3 */
#define PORT_BREATH 10.0f    /* his breath is heard this far */

/* How far the Porteiro hears a player as loud as noise (0-1): nothing of
 * one standing still. */
static float lab_hearing(float noise) { return noise > 0.02f ? 6.0f + 22.0f * noise : 0.0f; }

/* A door mouth he can use, of room (or of any room, -1): the door has no
 * power and the room it opens into is not one he keeps out of. The one
 * nearest to x, z, or, with pick >= 0, the pick-th of them counting round.
 * Returns the room it is in (-1: none) and where. */
static int lab_find_mouth(int room, float x, float z, int pick, float* mx, float* mz) {
    int best = -1, count = 0;
    float best_d = 1e30f;
    for (int pass = 0; pass < 2; pass++) {
        for (int d = 0, n = 0; d < LAB_DOORS; d++) {
            if (!((lab.doors >> d) & 1) || lab_door_powered(d)) continue;
            for (int side = 0; side < 2; side++) {
                float ax, az;
                int r = lab_mouth(d, side, &ax, &az);
                if (lab_room_safe(r) || (room >= 0 && r != room)) continue;
                if (pass == 0) { count++; continue; }
                float dist = (ax - x) * (ax - x) + (az - z) * (az - z);
                if (pick >= 0 ? n++ == pick % count : dist < best_d) {
                    best = r;
                    best_d = dist;
                    *mx = ax;
                    *mz = az;
                    if (pick >= 0) return best;
                }
            }
        }
        if (!count) return -1;
    }
    return best;
}

/* He goes for a door of his room: into it, and gone. */
static void porteiro_to_door(Porteiro* p, float near_x, float near_z, int pick) {
    float mx, mz;
    if (lab_find_mouth(p->room, near_x, near_z, pick, &mx, &mz) < 0) return;
    p->tx = mx;
    p->tz = mz;
    p->timer = 0;
    p->state = PORT_ENTER;
}

/* The Porteiro has a player: they wake at the entrance, and he draws back
 * into the walls for a while. */
static void porteiro_catches(Seat* s) {
    Seat* acting = me;
    Porteiro* p = &lab.p;
    lab_wake(s);
    s->lab_caught++;
    me = s;
    if (s->io) s->io->hurts++; /* the screen flashes */
    play_sound(SND_NOC_DRAG, 0.7f, 0, 0.8f);
    play_player(PS_HURT, 0.8f);
    me = acting;
    p->state = PORT_ENTER;
    p->tx = p->x;
    p->tz = p->z;
    p->timer = 6.0f;
    p->heard_for = 0;
    world_changed = 1;
    printf("blocks: the Porteiro caught a player\n");
}

/* The Porteiro of the laboratory the rules are acting in, a step on. */
static void lab_porteiro_step(float dt, uint32_t tick) {
    Porteiro* p = &lab.p;
    p->events = 0;
    if (lab.done || p->state == PORT_STILL) return;
    if (p->state == PORT_CRYSTAL) { /* the light takes him, a little at a time */
        p->crystal += dt / 4.0f;
        if (p->crystal >= 1) lab_complete();
        return;
    }
    /* What he hears: the nearest player here loud enough for where they are. */
    float best_d = 1e30f;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        const Seat* s = &seats[i];
        if (!seat_here(s) || s->lab_grace > 0) continue;
        float dx = s->body.x - p->x, dz = s->body.z - p->z, d = sqrtf(dx * dx + dz * dz), reach = lab_hearing(s->lab_noise);
        if (p->state != PORT_GONE && d < 3.0f) reach = 3.0f; /* this close he needs no sound */
        if (d < reach && d < best_d) {
            best_d = d;
            p->heard_x = s->body.x;
            p->heard_z = s->body.z;
            p->heard_for = 6.0f;
        }
    }
    if (best_d > 1e29f && p->heard_for > 0) p->heard_for -= dt;
    int hunting = p->heard_for > 0, x0, z0;
    lab_room_origin(p->room, &x0, &z0);
    switch (p->state) {
    case PORT_GONE:
        if ((p->timer -= dt) > 0) break;
        {
            float mx, mz;
            int room = lab_find_mouth(-1, p->heard_x, p->heard_z, hunting ? -1 : (int)(hash3((int)tick, 5, 31) % 64), &mx, &mz);
            if (room < 0) { p->timer = 2.0f; break; }
            p->room = room;
            p->x = mx;
            p->z = mz;
            lab_room_origin(room, &x0, &z0);
            p->yaw = atan2f(x0 + LAB_SIDE / 2.0f - mx, -(z0 + LAB_SIDE / 2.0f - mz));
            p->tx = mx;
            p->tz = mz;
            p->shown = 0;
            p->timer = 0;
            p->wander = 8.0f + 6.0f * rand01((int)tick, 7, 33);
            p->state = PORT_EMERGE;
            p->events |= PORT_EMERGED;
        }
        break;
    case PORT_EMERGE:
        if ((p->shown += dt / 0.9f) < 1) break;
        p->shown = 1;
        if (p->trapped) {
            p->state = PORT_CRYSTAL;
            p->events |= PORT_CRACKED;
        } else p->state = PORT_WALK;
        break;
    case PORT_WALK: {
        p->wander -= dt;
        if (hunting && lab_room_at(p->heard_x, p->heard_z) == p->room) { /* in here: straight at it */
            p->tx = fminf(fmaxf(p->heard_x, x0 + 0.4f), x0 + LAB_SIDE - 0.4f);
            p->tz = fminf(fmaxf(p->heard_z, z0 + 0.4f), z0 + LAB_SIDE - 0.4f);
        } else if (hunting) { /* somewhere else: through the walls */
            porteiro_to_door(p, p->x, p->z, -1);
        } else if (p->wander <= 0) {
            porteiro_to_door(p, p->x, p->z, (int)(hash3((int)tick, 9, 35) % 64));
            p->wander = 4.0f;
        } else if ((p->timer -= dt) <= 0 || (fabsf(p->tx - p->x) < 0.2f && fabsf(p->tz - p->z) < 0.2f)) {
            p->tx = x0 + 1.5f + (LAB_SIDE - 3.0f) * rand01((int)tick, 11, 37);
            p->tz = z0 + 1.5f + (LAB_SIDE - 3.0f) * rand01((int)tick, 13, 39);
            p->timer = 3.0f + 3.0f * rand01((int)tick, 15, 41);
        }
        float dx = p->tx - p->x, dz = p->tz - p->z, d = sqrtf(dx * dx + dz * dz);
        float go = (hunting ? PORT_HUNT_SPEED : PORT_WALK_SPEED) * dt;
        if (d > 0.01f) {
            p->yaw = atan2f(dx, -dz);
            p->x += dx / d * fminf(go, d);
            p->z += dz / d * fminf(go, d);
        }
        break;
    }
    case PORT_ENTER: {
        float dx = p->tx - p->x, dz = p->tz - p->z, d = sqrtf(dx * dx + dz * dz), go = PORT_HUNT_SPEED * dt;
        if (d > 0.3f) {
            p->yaw = atan2f(dx, -dz);
            p->x += dx / d * fminf(go, d);
            p->z += dz / d * fminf(go, d);
            break;
        }
        if (p->shown >= 1) p->events |= PORT_VANISHED;
        if ((p->shown -= dt / 0.7f) > 0) break;
        p->shown = 0;
        p->state = PORT_GONE;
        if (p->timer < 1.0f) p->timer = hunting ? 1.0f + 1.5f * rand01((int)tick, 17, 43) : 3.0f + 5.0f * rand01((int)tick, 19, 45);
        break;
    }
    }
    /* Whoever he touches. */
    if (p->state != PORT_GONE && p->state != PORT_CRYSTAL && p->shown > 0.6f && !p->trapped)
        for (int i = 0; i < MAX_PLAYERS; i++) {
            Seat* s = &seats[i];
            float dx = s->body.x - p->x, dz = s->body.z - p->z;
            if (!seat_here(s) || s->lab_grace > 0 || dx * dx + dz * dz > PORT_REACH * PORT_REACH || fabsf(s->body.y - p->y) > 2.5f) continue;
            porteiro_catches(s);
            break;
        }
}

/* ---- Each step ------------------------------------------------------------ */

/* The laboratory the rules are acting in, for the place (once a step for
 * each laboratory someone is in, not while paused). */
static void step_lab_place(float dt, uint32_t tick) {
    if (!in_lab) return;
    lab_porteiro_step(dt, tick);
    /* Completed before there were shards (an older save): the crystal sheds
     * one pile for whoever comes. */
    if (lab.done && !lab.shards) lab_lay_shards(1);
    if (lab.done && !lab.cots) lab_lay_cots(); /* and before there were cots */
}

/* A player uses wing w's bench at x, y, z: with power, it opens its
 * recipes on their screen (the only way to them: not from the bag); dark,
 * it only knocks. */
static void lab_bench_use(int w, int x, int y, int z) {
    if (lab_bench_works(w)) {
        me->station_opens++;
        me->station_place = STATION_PLACE_MACHINE;
        play_at(SND_PLACE, &me->body, x + 0.5f, y + 0.5f, z + 0.5f, 0.6f);
        return;
    }
    play_at(SND_NO_TOOL, &me->body, x + 0.5f, y + 0.5f, z + 0.5f, 1.0f);
    if (me->lab_noise < 0.5f) me->lab_noise = 0.5f; /* a knock carries */
}

/* The break or place action on a block in a laboratory not yet completed:
 * a generator starts, a bench with power opens; anything else only
 * knocks, since nothing there breaks before the power is back. */
static void lab_use(int x, int y, int z) {
    int w = lab_generator_at(x, y, z), b = lab_bench_spot(x, y, z);
    if (b >= 0 && is_bench(block_at(x, y, z))) {
        lab_bench_use(b, x, y, z);
    } else if (w >= 0 && !((lab.on >> w) & 1)) {
        if (has_sound(SND_BEACON_ON)) play_at(SND_BEACON_ON, &me->body, x + 0.5f, y + 0.5f, z + 0.5f, 0.7f);
        else {
            play_at(SND_PLACE, &me->body, x + 0.5f, y + 0.5f, z + 0.5f, 0.6f);
            play_sound(SND_CHIRP, 0.5f, 0, 0.8f);
        }
        me->lab_noise = 1;
        lab_power(w);
    } else {
        play_at(SND_NO_TOOL, &me->body, x + 0.5f, y + 0.5f, z + 0.5f, 1.0f);
        if (me->lab_noise < 0.5f) me->lab_noise = 0.5f; /* a knock carries */
    }
}

/* Whether a laboratory's machine (a bench whose wing's generator runs)
 * is within reach of x, y, z, where the rules are acting: the workstation
 * of the recipes its notes teach (SURVIVAL_NEAR_LAB). Within the same box
 * as any workstation (stations_near). */
static int lab_machine_near(float x, float y, float z) {
    if (!in_lab || !lab.built) return 0;
    int bx = (int)floorf(x), by = (int)floorf(y), bz = (int)floorf(z);
    for (int w = 0; w < LAB_WINGS; w++)
        if (abs(lab.bench_x[w] - bx) <= 3 && abs(lab.bench_z[w] - bz) <= 3 && LAB_FEET - by >= -1 && LAB_FEET - by <= 2 &&
            lab_bench_works(w)) return 1;
    return 0;
}

/* Whether what the player breaks and builds where the rules are acting
 * works as anywhere: everywhere but in a laboratory still dark. */
static int lab_builds(void) { return !in_lab || lab.done; }

/* The laboratory, for one player: the way in from the station, how loud
 * they are, what they hear of the Porteiro, the way out, and what their
 * screen shows of it. Returns 1 when the player (and maybe their group)
 * went to another dimension. */
static int step_lab(SharedIo* io, float dt, int paused, int frames) {
    int moved = 0;
    if (at_home && station_y >= 0 && !paused && me->grab_by < 0) {
        /* Past the last step of the station's stairs: down into it, with
         * the members of the group who are here, or not at all. */
        float lx, ly, lz;
        station_landing(&lx, &ly, &lz);
        int on_spot = fabsf(me->body.x - lx) < 0.7f && fabsf(me->body.z - lz) < 0.6f && fabsf(me->body.y - ly) < 1.0f;
        if (on_spot && !me->lab_on_spot) {
            if (!group_may_cross(me)) me->lab_apart++;
            else if (lab_go_down(me)) moved = 1, on_spot = 0;
        }
        me->lab_on_spot = on_spot;
    } else if (in_lab && !paused) {
        const Porteiro* p = &lab.p;
        /* How loud: walking, and the thud of a landing; it dies away in about a second. */
        float dx = me->body.x - me->lab_px, dz = me->body.z - me->lab_pz, speed = dt > 0 ? sqrtf(dx * dx + dz * dz) / dt : 0;
        if (speed > 30) speed = 0; /* put somewhere at once, not walked */
        float loud = fminf(1, speed / 4.3f) * 0.55f;
        if (me->body.on_ground && me->lab_air) loud = 0.75f;
        me->lab_air = !me->body.on_ground;
        me->lab_noise = fmaxf(loud, me->lab_noise - dt * 0.8f);
        me->lab_px = me->body.x;
        me->lab_pz = me->body.z;
        if (me->lab_grace > 0) me->lab_grace -= dt;
        /* The mist of a room closes in, and lifts, over a moment. */
        float mist = lab_mist_at(me->body.x, me->body.z), turn = fminf(1, dt * 2.5f);
        me->lab_mist += (mist - me->lab_mist) * turn;
        /* The Porteiro: out of a door, into one, his breath close by. */
        float px = p->x - me->body.x, pz = p->z - me->body.z, pd = px * px + pz * pz;
        if ((p->events & PORT_EMERGED) && pd < 28 * 28) play_from(SND_NOC_NOTICE, &me->body, p->x, p->y + 1.5f, p->z, 0.6f);
        if ((p->events & PORT_VANISHED) && pd < 28 * 28) play_from(SND_NOC_FADE, &me->body, p->x, p->y + 1.5f, p->z, 0.7f);
        if (p->events & PORT_CRACKED) play_from(SND_GLASS_BREAK, &me->body, p->x, p->y + 1.5f, p->z, 0.6f);
        if (me->breath_wait <= 0 && p->state != PORT_GONE && p->state != PORT_STILL && pd < PORT_BREATH * PORT_BREATH) {
            play_from(SND_NOC_BREATH, &me->body, p->x, p->y + 1.8f, p->z, 0.6f + 0.1f * rand01(frames, 3, 47));
            me->breath_wait = 2.5f + 2.5f * rand01(frames, 5, 49);
        }
        /* The top of the stairs, once the door is open: back up, alone (the
         * others come when they want to). */
        float ex, ey, ez;
        lab_exit_spot(&ex, &ey, &ez);
        if (lab.done && fabsf(me->body.x - ex) < 0.6f && fabsf(me->body.z - ez) < 0.6f && fabsf(me->body.y - ey) < 0.6f) {
            lab_go_up(me);
            play_sound(SND_CHIRP, 0.7f, 0, 1.3f);
            moved = 1;
        }
    }
    int aim[3], before[3], w = -1, bench = -1, aimed = AIR;
    if (raycast(&me->body, aim, before)) {
        aimed = block_at(aim[0], aim[1], aim[2]);
        w = lab_generator_at(aim[0], aim[1], aim[2]);
        bench = is_bench(aimed) ? lab_bench_spot(aim[0], aim[1], aim[2]) : -1;
    }
    me->lab_aim = w >= 0 && !((lab.on >> w) & 1) ? LAB_AIM_GENERATOR
                : bench >= 0 ? (lab_bench_works(bench) ? LAB_AIM_BENCH_ON : LAB_AIM_BENCH_OFF) : 0;
    io->lab_flags = (in_lab ? LAB_INSIDE : 0) | (in_lab && lab.done ? LAB_DONE : 0) | me->lab_aim | (me->bag_here && me->bag_away ? LAB_BAG_AWAY : 0) | (me->build ? LAB_BUILD : 0) | (me->build_closed_for > 0 ? LAB_BUILD_CLOSED : 0);
    io->lab_generators = in_lab ? __builtin_popcount((unsigned)lab.on & LAB_ALL) : 0;
    io->lab_slams = me->lab_slams;
    io->lab_powers = me->lab_powers;
    io->lab_caught = me->lab_caught;
    io->lab_dones = me->lab_dones;
    io->lab_apart = me->lab_apart;
    io->lab_noise = in_lab ? (int)(fminf(1, fmaxf(0, me->lab_noise)) * 100) : 0;
    io->notes_read = (int32_t)me->notes_read;
    io->station_opens = (int32_t)me->station_opens;
    io->station_place = me->station_place;
    io->station_aim = station_place_of(aimed) + 1; /* a workstation under the crosshair: place opens it */
    return moved;
}

/* Testing (WARDLIGHT_TEST_LAB=a:b:c, the plan, for the first player): down
 * into the laboratory at step a, its three generators started at step b
 * with the player beside the Porteiro's spot, and back up at step c. */
static void lab_test_step(const char* plan, int step) {
    int down = 0, power = 0, up = 0;
    Seat* s = &seats[0];
    if (!plan || sscanf(plan, "%d:%d:%d", &down, &power, &up) != 3) return;
    if (step == down && dims[s->dim].kind == DIM_WORLD && station_y >= 0) lab_go_down(s);
    if (dims[s->dim].kind != DIM_LAB) return;
    int was = act_in(s->dim);
    if (step == power) {
        for (int w = 0; w < LAB_WINGS; w++) lab_power(w);
        s->body.x = lab.p.x + 0.3f;
        s->body.z = lab.p.z - 4.0f;
        s->lab_px = s->body.x;
        s->lab_pz = s->body.z;
    }
    act_in(was);
    if (step == up) lab_go_up(s);
}
