/* Wardlight: the society, the people who were hiding and come to live in
 * the sanctuaries. Part of the rules
 * (sim.c): no drawing here.
 *
 * Two layers. Everyone is a record (a Person, 64 bytes: who they are, what
 * they do and know, how they are), and each sanctuary is an account (a
 * SocPlace: its stock, its houses, how many it has room for). Only those
 * near a player will have a body (later, survivors.c); the rest is
 * arithmetic, done for one sanctuary a step, once an hour of play each,
 * and for the hours nobody was there at once, by the same sums (at most a
 * week of them). Nothing here reads the clock: the hour is the day's.
 *
 * The fixed cast and the people drawn for each beacon's group are still
 * survivors.c's; the society is everyone who comes after them, and
 * everyone who comes to live by a Lamp-post (lamppost_people mirrors its
 * count, as the save and the screens read it).
 *
 * How many a sanctuary has room for comes from its land, not from its
 * level: the columns inside it that are firm ground, not water, not a
 * steep slope, not built on by a player and not someone else's claim
 * (land.c), SOC_COLUMNS_EACH of them a person. They are counted in squares
 * of SOC_CELL columns, each chunk again when a block in it changes, one
 * chunk a step, and a square belongs to the nearest sanctuary that
 * reaches it. */

#define SOC_PLACES (BEACONS + LAMPPOSTS_MOST) /* the beacons, then the Lamp-posts */
#ifndef SOC_PEOPLE_MOST
#define SOC_PEOPLE_MOST 4096
#endif
#define SOC_COLUMNS_EACH 25 /* the land a person needs: a house, a field, a path */
#define SOC_CELL 4          /* land is counted in squares of this many columns a side */
#define SOC_CELLS (MAX_W / SOC_CELL)
#define SOC_CATCH_UP (7 * 24) /* the most hours made up at once */
#define SOC_MORNING 7         /* the hour newcomers arrive (SURVIVOR_ARRIVE_TIME) */
#define SOC_WORK_HOURS 8      /* of the day's 24 */
#define SOC_BEDS_HOUSE 4
#define SOC_BEDS_FIRE 6   /* those who sleep by the sanctuary's fire */
#define SOC_HOUSE_WOOD 6000 /* hundredths of wood a house takes */
#define SOC_LEAVE_HUNGRY 72 /* hours without food before someone goes elsewhere */
#define SOC_WEAK_HOURS 24   /* hours hungry or cold before they work at half */
/* A Lamp-post the society puts (Expansion, below): what it takes from the
 * stock for the lamp and the glass a player's takes (a lamp, four glass),
 * fuel for the kiln and sand, in hundredths. */
#define SOC_LAMP_WOOD 12000
#define SOC_LAMP_STONE 4000
#define SOC_LAMP_FOUNDERS 4  /* who go to live by a new one */
#define SOC_LAMP_LAND 120    /* habitable columns round a new one, at least */

/* What they do. */
enum { JOB_NONE, JOB_FOOD, JOB_WOOD, JOB_BUILD, JOB_WATCH, JOB_COOK,
       JOB_GLASS, JOB_SMITH, /* crafts: only who knows one takes it, and only where it is hot enough (Crafts, below) */
       SOC_JOBS };
#define SOC_JOB_SLOTS 8 /* room in a record for jobs to come */
/* A sanctuary's stock, in hundredths. */
enum { GOOD_FOOD, GOOD_WOOD, GOOD_STONE, SOC_GOODS };
/* How someone is (0..15 each). */
enum { TRAIT_CURIOUS, TRAIT_PATIENT, TRAIT_SOCIABLE, TRAIT_BRAVE, TRAIT_STUBBORN, TRAIT_CAREFUL, SOC_TRAITS };
/* What happened to someone lately (Person.memory, the newest first). */
enum { MEM_NONE, MEM_ARRIVED, MEM_HUNGRY, MEM_COLD, MEM_MOVED, MEM_HOUSE, MEM_LEARNED, MEM_HELPED, MEM_REFUSED, MEM_SICK,
       MEM_LOST /* someone of theirs was taken at night */, MEM_RESCUED /* taken, and brought back */ };
/* What someone may lack, and so ask a player for (Needs, below). */
enum { NEED_NONE, NEED_FOOD, NEED_SHELTER, NEED_WARMTH, NEED_HYGIENE, NEED_COMFORT, NEED_SAFETY,
       NEED_WORK, /* a builder: what a house going up waits for that the stock does not make (works.c) */
       SOC_NEEDS };
/* The society's works by plan (works.c, after plans.c). */
static void reset_works(void);
static size_t soc_works_encode(uint8_t* out, const int16_t* index);
static void soc_works_decode(const uint8_t* data, size_t size, const int16_t* where, uint32_t places);
static int soc_work_waits(int s, int* thing, int* n);
static int soc_work_given(int s, int thing, int n);
static int soc_work_goal(int i, float* x, float* z);
static int soc_work_lot(int s, int16_t* rect);
static uint32_t soc_plans_start(const void* person);
/* Crafts (below): what the laws say a craft needs, and whether a place has it. */
#define SOC_CRAFT_KNOWN 100  /* skill at a craft from which one knows it */
#define SOC_GLASS_KEPT 2000  /* hundredths of glass a sanctuary keeps at most */
#define SOC_LAMP_GLASS 400   /* a Lamp-post's glass: four */
static int soc_craft_works(int s, int job);
/* What a player was taught of the crafts (Crafts, below): who (their tag,
 * soc_player_tag; 0 a free record) and the crafts, a bit each (1 << job). */
typedef struct {
    uint32_t player;
    uint32_t crafts;
    /* Not in the first saves of what was taught (8-byte records): for each
     * craft from JOB_COOK, who taught it, 1 + their drawn name (0: not
     * kept), and 1 + their sanctuary as they taught it, so that their name
     * and their village are told even after they traded with another. */
    uint16_t teacher[3], teacher_place[3];
} SocTaught;
#define SOC_TAUGHT_MOST 128
#define SOC_TEACH_DEALS 3 /* trades with the same player before one teaches them their craft */
static SocTaught soc_taught[SOC_TAUGHT_MOST];
static size_t soc_taught_encode(uint8_t* out, const int16_t* index);
static void soc_taught_decode(const uint8_t* data, size_t size, const int16_t* where, uint32_t places);
static size_t soc_works_size(const uint8_t* data, size_t size); /* works.c */
static int soc_knows_craft(const void* person, int job);
static uint32_t soc_player_tag(uint64_t id); /* Talk, below */
static int soc_craft_cold(int i);
static void soc_crafts_learn(int s, int hours);
static int soc_taken_talk(int s); /* The night, below */
/* A village's great fire (works.c): none yet, lit, or out for want of fuel. */
enum { SOC_FIRE_NONE, SOC_FIRE_LIT, SOC_FIRE_OUT };
#define SOC_FIRE_COVERS 12  /* people out past the beds its light keeps safe, as lights do */
#define SOC_FIRE_WOOD 300   /* hundredths of the stock's wood it burns a day */
static void soc_fire_account(int s, int hours);
static int soc_fire_talk(int s, int now_and_then);
static int soc_fire_burns(int s, int hours);
static void soc_plans_learn(int s, int hours);
/* The world's choice for works far from every player: the game's (through
 * the columns' journal, works.c), waiting for a player (they appear when
 * one comes), or put even far (the same journal today). */
enum { SOC_WORKS_FAR_GAME, SOC_WORKS_FAR_WAIT, SOC_WORKS_FAR_PUT, SOC_WORKS_FARS };
static int soc_works_far = SOC_WORKS_FAR_GAME;
#define PERSON_CURIOUS 1u /* one of the few who try things until they understand them */
#define PERSON_WEAK 2u    /* hungry or cold too long: works at half */
#define PERSON_CHILD 4u   /* does not work */
#define PERSON_TOLD 8u    /* took a job someone asked for: keeps it while it is wanted or not */
#define PERSON_OWES 16u   /* a player met their need: they owe a favour (the next work asked of them) */
#define SOC_NAMES 24      /* DRAWN_NAMES: the app's list */
#define SOC_FOODS 8       /* likes and dislikes: an index into a list of foods */

/* What a survivor heard a player do, and how they call the player (Talk,
 * below), kept in the save: with whom (soc_heard_code; 0 nothing), the
 * day (1 +), the player (soc_player_tag), what (HEARD_*), and their way
 * of calling the player (a SOC_CALLS_* << 4 and a nickname; 0 not chosen
 * yet). */
typedef struct {
    uint16_t of, day;
    uint32_t by;
    uint8_t what, calls, spare[2];
} SocHeard;

typedef struct {
    uint16_t home;                    /* 1 + its SocPlace; 0: nobody (a free record) */
    uint8_t job, flags;               /* JOB_*, PERSON_* */
    uint8_t trait[SOC_TRAITS];        /* 0..15 */
    uint8_t affinity[SOC_JOB_SLOTS];  /* 0..15: how fast they learn each job */
    uint8_t skill[SOC_JOB_SLOTS];     /* 0..255: how well they do it now */
    uint8_t likes, dislikes;          /* foods */
    uint8_t hungry, cold;             /* hours without food, without warmth (at most 255) */
    uint8_t mood, temper;             /* 0..255; DRAWN_TEMPERS */
    uint16_t name;                    /* DRAWN_NAMES */
    uint8_t belief, faith;            /* DRAWN_BELIEFS; trust in the players, 128 as it starts (Asking, below) */
    uint16_t tie[4];                  /* 1 + another person: family, a friend, someone disliked */
    int8_t trust[4];                  /* in each tie, -100..100 */
    uint8_t memory[4];                /* MEM_*, the newest first */
    uint32_t knows[2];                /* the ways (recipes) they know, a bit each */
    int32_t came;                     /* the hour they came */
    /* From here on, not in the first saves of version 30 (64 bytes a
     * person): a record of those reads as 0 from here. */
    uint16_t helped_day;              /* 1 + the day a player last met their need (one a day) */
    uint8_t sick;                     /* hours of sickness left (no latrine for everyone: Needs) */
    uint8_t spare;
    uint32_t serial; /* 1 + their place among everyone who ever came: who they are to the land (soc_person_id); 0 in older records */
    /* From here on, not in saves of 72-byte people: what they heard a
     * player do, and how they call the player (Talk, below). */
    SocHeard heard;
    /* From here on, not in saves of 84-byte people: the house plans in
     * their notebook (works.c, a bit for each of the game's WORK_KINDS); 0 in
     * an older record, which gets the ones they start with. */
    uint32_t plans;
    /* From here on, not in saves of 88-byte people (Crafts, below): the
     * player they last traded their craft with (soc_player_tag), how many
     * times in a row, and the crafts they taught that player. */
    uint32_t dealt_by;
    uint8_t dealt, taught, spare2[2];
} Person;
_Static_assert(sizeof(Person) == 96, "a person is 96 bytes");
#define SOC_PERSON_FIRST 64 /* how long a person's record was in the first saves of version 30 */

typedef struct {
    int32_t hour;              /* the last hour its account was done; -1: not yet */
    int32_t stock[SOC_GOODS];  /* hundredths */
    int32_t building;          /* hundredths of wood put into the house going up */
    uint16_t people, room;     /* living there; room for, from the land */
    uint16_t homes, columns;   /* houses built; habitable columns last counted */
    uint8_t no_expand; /* the player said: no Lamp-posts from here (later) */
    uint8_t waiting;   /* some of its land was not counted yet */
    uint16_t planted;  /* 1 + the day it last put a Lamp-post (one a day at most) */
    uint32_t library[2]; /* the ways written in its books (Learning, below), a bit each */
    /* What players did for its people (Needs, below), not in the first
     * saves of version 30: latrines dug, things given that make life
     * nicer, lights put by them. */
    uint16_t latrines, comfort, lights;
    uint16_t taken; /* its people taken at night (The night, below) and not brought back yet */
    /* Its village (The village, below): 1 + the institution in land.c, 0
     * none; the day after its last election; the player who did most for
     * its people lately (an id in two halves, so the record has no 8-byte
     * field) and how much. */
    uint16_t village, friend_helps;
    int32_t voted;
    uint32_t friend_lo, friend_hi;
    /* Not in saves of 76-byte place records (Crafts, below): hundredths of
     * glass its glassmakers made, for its windows and its Lamp-posts. */
    int32_t glass;
    /* Not in saves of 80-byte place records: its people taken where someone
     * saw it (a creature, a scream, a struggle) and those who only vanished
     * at night (The night, below). How its people explain it comes of this. */
    uint16_t taken_seen, taken_unseen;
    /* Not in saves of 80-byte place records: its village's great fire
     * (works.c, The village's fire): where it stands and how it is
     * (SOC_FIRE_*). */
    int16_t fire_x, fire_y, fire_z;
    uint8_t fire, spare_fire;
} SocPlace;

static Person people[SOC_PEOPLE_MOST];
static SocPlace soc_places[SOC_PLACES];
static uint32_t soc_born;  /* everyone who ever came: the seed of the next */
static int soc_cursor;     /* the next place whose account is done */
static uint8_t soc_cell[SOC_CELLS][SOC_CELLS];           /* habitable columns in each square (0..16) */
static uint8_t soc_known[MAX_CHUNKS][MAX_CHUNKS];        /* 1: the chunk's squares are counted */
static uint8_t soc_wanted[MAX_CHUNKS][MAX_CHUNKS];       /* a sanctuary asked for this chunk's squares */
static int soc_people_count;
static int soc_missing; /* squares soc_columns could not count yet */
static void society_expand(int s); /* Expansion, below */
static void society_learn(int s, int hours); /* Learning, below */
static void soc_gossip_pass(int s, int hours); /* Talk, below */
static int soc_chance(int i, int hours, int per_day, int salt);
/* Needs (below): how many each latrine and each light put by a player
 * serve, and how long a sickness lasts. */
#define SOC_LATRINE_EACH 8
#define SOC_LIGHT_EACH 6
#define SOC_SICK_HOURS 72
/* How a sanctuary's people are asked for something, the world's choice:
 * a suggestion they may refuse, a
 * bargain (something given for it), or an order nobody questions. */
enum { SOC_ASK_SUGGEST, SOC_ASK_BARGAIN, SOC_ASK_COMMAND, SOC_ASKS };
static int soc_asking = SOC_ASK_SUGGEST;
/* The world's choices for villages (The village, below), that whoever speaks for the world changes: how
 * many people found one, the days between two elections of its mayor,
 * the lots (houses as land) a village has at most, the villages and the
 * lots in the whole world at most (the land holds LAND_INSTS institutions
 * and LAND_CLAIMS claims in all). A field added goes at the end: the save
 * keeps their size. */
typedef struct {
    int32_t village_people, election_days, lots_most, villages_most, lots_world;
} SocSettings;
static const SocSettings soc_defaults = {12, 20, 8, 16, 128};
static SocSettings soc_settings;
static uint8_t soc_is_village[LAND_INSTS]; /* 1: the institution is some sanctuary's village */
static uint32_t soc_serials; /* the serials given so far (Person.serial) */
static int soc_count_at; /* where soc_count_some looks next (Land, below) */
static void soc_village_end(int s);
static int soc_land_ours(int c); /* The village, below */
/* What a survivor heard a player do (SocHeard.what; Talk, below). */
#define HEARD_TALK 1u /* talk with someone */
#define HEARD_HELP 2u /* help someone */
#define HEARD_TOLD 4u /* someone told them, they did not see it */
#define SOC_HEARD_CAST 0x8000u /* Person.heard_of: not one of the society but a survivor of the beacons (soc_heard_code) */
static int soc_heard_fits(int code);
/* How a survivor calls the player (SocHeard.calls; Talk, below): "the new
 * one" (by the voice of the player's profile), "the newcomer", "the one
 * who came", or one of SOC_NICKS nicknames (soc_player_calls). */
enum { SOC_CALLS_NONE, SOC_CALLS_NEW, SOC_CALLS_PERSON, SOC_CALLS_CAME, SOC_CALLS_NICK };
#define SOC_NICKS 4
#define SOC_GROUP_EACH 8 /* a beacon's group: its places (survivors.c, the slot) */
static SocHeard soc_group_heard[BEACONS * SOC_GROUP_EACH]; /* what the beacons' groups heard */
#define SOC_CHAT_EVERY 18.0f /* seconds between two conversations, about (with a player near; Talk, below) */
static float soc_chat_wait = SOC_CHAT_EVERY / 2;
static struct { int speaker, listener, kind; float in; } soc_answer_due; /* the answer to come: who (soc_heard_code), 0 none */
#define SOC_CHAT_QUIET 14.0f /* seconds a player spoken to is not interrupted (the app's panel shows a deal 12) */
static int soc_seen_heard[MAX_PLAYERS];
static float soc_quiet[MAX_PLAYERS];
static int way_knows(const uint32_t* w, int way) { return way >= 0 && way < 64 && (w[way / 32] >> (way % 32) & 1); }
static void way_teach(uint32_t* w, int way) { if (way >= 0 && way < 64) w[way / 32] |= 1u << (way % 32); }

static void reset_society(void) {
    memset(people, 0, sizeof people);
    memset(soc_places, 0, sizeof soc_places);
    for (int s = 0; s < SOC_PLACES; s++) soc_places[s].hour = -1;
    memset(soc_known, 0, sizeof soc_known);
    memset(soc_wanted, 0, sizeof soc_wanted);
    soc_asking = SOC_ASK_SUGGEST;
    soc_settings = soc_defaults;
    soc_works_far = SOC_WORKS_FAR_GAME;
    memset(soc_is_village, 0, sizeof soc_is_village);
    soc_serials = 0;
    soc_count_at = 0;
    soc_chat_wait = SOC_CHAT_EVERY / 2;
    soc_answer_due.speaker = 0;
    memset(soc_group_heard, 0, sizeof soc_group_heard);
    memset(soc_taught, 0, sizeof soc_taught);
    reset_works();
    for (int k = 0; k < MAX_PLAYERS; k++) soc_seen_heard[k] = seats[k].heard_count, soc_quiet[k] = SOC_CHAT_QUIET;
    soc_born = 0;
    soc_cursor = 0;
    soc_people_count = 0;
}

/* ---- Places ---------------------------------------------------------------- */

static int soc_active(int s) {
    if (s < BEACONS) return beacon_lit(s);
    return lamppost_here[s - BEACONS];
}

static void soc_center(int s, float* x, float* z) {
    if (s < BEACONS) { *x = beacon_x[s] + 0.5f; *z = beacon_z[s] + 0.5f; }
    else { *x = lamppost_x[s - BEACONS] + 0.5f; *z = lamppost_z[s - BEACONS] + 0.5f; }
}

static float soc_radius(int s) { return s < BEACONS ? beacon_radius(s) : lamppost_radius(s - BEACONS); }

/* Its level as the number of steps it climbed: 1 + that many come a morning. */
static int soc_level(int s) {
    if (s < BEACONS) return beacon_level[s] < 1 ? 1 : beacon_level[s] > BEACON_LEVELS ? BEACON_LEVELS : beacon_level[s];
    int l = lamppost_level[s - BEACONS];
    return l < 0 ? 0 : l > WARD_STEPS - 1 ? WARD_STEPS - 1 : l;
}

/* Who lives in place s, as the society keeps them. */
static int society_people(int s) { return s >= 0 && s < SOC_PLACES ? soc_places[s].people : 0; }

/* The count of place s, and its Lamp-post's mirror. */
static void soc_recount(int s) {
    int n = 0;
    for (int i = 0; i < SOC_PEOPLE_MOST; i++) n += people[i].home == s + 1;
    soc_places[s].people = (uint16_t)n;
    if (s >= BEACONS) lamppost_people[s - BEACONS] = n;
}

static void soc_recount_all(void) {
    int count[SOC_PLACES];
    memset(count, 0, sizeof count);
    soc_people_count = 0;
    for (int i = 0; i < SOC_PEOPLE_MOST; i++)
        if (people[i].home && people[i].home <= SOC_PLACES) count[people[i].home - 1]++, soc_people_count++;
    for (int s = 0; s < SOC_PLACES; s++) {
        soc_places[s].people = (uint16_t)count[s];
        if (s >= BEACONS) lamppost_people[s - BEACONS] = count[s];
    }
}

/* ---- Land -------------------------------------------------------------------- */

/* A block of the world changed at x, z: its chunk's land is counted again. */
static void society_ground_changed(int x, int z) {
    if (x >= 0 && z >= 0 && x < MAX_W && z < MAX_W) soc_known[x / CHUNK][z / CHUNK] = 0;
}

/* The land's claims changed (land.c): all of it is counted again; not
 * when it was the society's own (a village or a lot is as habitable as
 * the world's land it was: soc_land_ours). */
static int soc_own_land;
static void society_land_changed(void) {
    if (!soc_own_land) memset(soc_known, 0, sizeof soc_known);
}

static int soc_ground_fits(int b) { return b == GRASS || b == DIRT || b == SAND || b == STONE; }

/* Counts the habitable columns of chunk ci, cj of the world, square by
 * square, without making it if nobody has been near (the seed says how
 * high the ground is there). */
static void soc_count_chunk(int ci, int cj) {
    const Dim* d = &dims[0];
    int16_t h[CHUNK][CHUNK];
    uint8_t fits[CHUNK][CHUNK];
    const Slot* slot = slot_seen(d, ci, cj);
    if (slot->fresh && !slot->column && !slot->packed && !slot->disk.size) {
        for (int x = 0; x < CHUNK; x++)
            for (int z = 0; z < CHUNK; z++) {
                int y = terrain_height(ci * CHUNK + x, cj * CHUNK + z);
                h[x][z] = (int16_t)y;
                fits[x][z] = y > d->sea;
            }
    } else {
        const Column* c = column_peek(d, ci, cj);
        for (int x = 0; x < CHUNK; x++)
            for (int z = 0; z < CHUNK; z++) {
                int y = column_top(c, x, z);
                while (y > 0 && (column_get(c, x, y, z) == LEAVES || column_get(c, x, y, z) == WOOD || column_get(c, x, y, z) == AIR)) y--;
                if (y < 0) y = 0;
                h[x][z] = (int16_t)y;
                fits[x][z] = soc_ground_fits(column_get(c, x, y, z)) && y >= d->sea;
            }
    }
    for (int sx = 0; sx < CHUNK / SOC_CELL; sx++)
        for (int sz = 0; sz < CHUNK / SOC_CELL; sz++) {
            int n = 0;
            for (int x = sx * SOC_CELL; x < (sx + 1) * SOC_CELL; x++)
                for (int z = sz * SOC_CELL; z < (sz + 1) * SOC_CELL; z++) {
                    if (!fits[x][z]) continue;
                    int nx = x + 1 < CHUNK ? x + 1 : x - 1, nz = z + 1 < CHUNK ? z + 1 : z - 1;
                    if (abs(h[x][z] - h[nx][z]) > 1 || abs(h[x][z] - h[x][nz]) > 1) continue; /* too steep */
                    if (land_claim_count > 0) {
                        int claim = land_claim_at(ci * CHUNK + x, cj * CHUNK + z);
                        if (claim >= 0 && !soc_land_ours(claim)) continue; /* someone else's */
                    }
                    n++;
                }
            soc_cell[ci * (CHUNK / SOC_CELL) + sx][cj * (CHUNK / SOC_CELL) + sz] = (uint8_t)n;
        }
    soc_known[ci][cj] = 1;
}

/* One chunk a step whose land a sanctuary waits for. */
static void soc_count_some(void) {
    int at = soc_count_at;
    int side = world_chunks;
    for (int t = 0; t < side * side; t++) {
        int c = (at + t) % (side * side), ci = c / side, cj = c % side;
        if (soc_wanted[ci][cj] && !soc_known[ci][cj]) {
            soc_count_chunk(ci, cj);
            soc_count_at = c + 1;
            return;
        }
    }
}

/* What soc_square_is asks of every sanctuary, the same for every square of
 * one count (soc_columns): which beacons are lit and how far each reaches,
 * each Lamp-post's reach now, and the Lamp-posts that may reach each chunk
 * (zones_near): each worked out the first time a count asks.
 * A count asks it of a thousand squares or more: worked out once, it costs
 * a tenth, and every answer is the same. */
static struct {
    uint32_t count;              /* which count this is (soc_seen_begin) */
    int lit[BEACONS];
    float beacon_r[BEACONS];
    float post_r[LAMPPOSTS_MOST];
    uint32_t post_at[LAMPPOSTS_MOST]; /* the count post_r[i] was worked out in */
    uint32_t zone_at[MAX_CHUNKS][MAX_CHUNKS]; /* the count each chunk's list was asked for in */
    const uint16_t* zone[MAX_CHUNKS][MAX_CHUNKS];
    int zone_n[MAX_CHUNKS][MAX_CHUNKS];
} soc_seen;

static void soc_seen_begin(void) {
    soc_seen.count++;
    for (int k = 0; k < BEACONS; k++) {
        soc_seen.lit[k] = beacon_lit(k);
        soc_seen.beacon_r[k] = soc_seen.lit[k] ? beacon_radius(k) : 0;
    }
}

static float soc_post_r(int i) {
    if (soc_seen.post_at[i] != soc_seen.count) {
        soc_seen.post_r[i] = lamppost_radius(i);
        soc_seen.post_at[i] = soc_seen.count;
    }
    return soc_seen.post_r[i];
}

/* Whether a square's middle at x, z belongs to place s: inside it, and
 * no other sanctuary that reaches it is nearer. Asked within a count
 * (after soc_seen_begin). */
static int soc_square_is(int s, float x, float z, float d2) {
    for (int k = 0; k < BEACONS; k++) {
        if (k == s || !soc_seen.lit[k]) continue;
        float r = soc_seen.beacon_r[k], dx = beacon_x[k] + 0.5f - x, dz = beacon_z[k] + 0.5f - z, e = dx * dx + dz * dz;
        if (e < r * r && (e < d2 || (e == d2 && k < s))) return 0;
    }
    int ci = (int)floorf(x / CHUNK), cj = (int)floorf(z / CHUNK), n;
    const uint16_t* near;
    if (ci >= 0 && cj >= 0 && ci < MAX_CHUNKS && cj < MAX_CHUNKS) { /* the map's list is a chunk's */
        if (soc_seen.zone_at[ci][cj] != soc_seen.count) {
            soc_seen.zone[ci][cj] = zones_near(x, z, &soc_seen.zone_n[ci][cj]);
            soc_seen.zone_at[ci][cj] = soc_seen.count;
        }
        near = soc_seen.zone[ci][cj], n = soc_seen.zone_n[ci][cj];
    } else
        near = zones_near(x, z, &n);
    if (!near) n = LAMPPOSTS_MOST; /* no map: all of them */
    for (int j = 0; j < n; j++) {
        int i = near ? near[j] : j, o = BEACONS + i;
        if (o == s || !lamppost_here[i]) continue;
        float dx = lamppost_x[i] + 0.5f - x, dz = lamppost_z[i] + 0.5f - z, e = dx * dx + dz * dz;
        if (e >= d2 && !(e == d2 && o < s)) continue; /* farther than s: it does not matter how far it reaches */
        float r = soc_post_r(i);
        if (e < r * r) return 0;
    }
    return 1;
}

/* The habitable columns of place s, as far as they are counted; the
 * chunks not yet counted are asked for. */
static int soc_columns(int s) {
    float cx, cz, r = soc_radius(s);
    soc_center(s, &cx, &cz);
    if (r <= 0) return 0;
    int lo_x = (int)floorf((cx - r) / SOC_CELL), hi_x = (int)floorf((cx + r) / SOC_CELL);
    int lo_z = (int)floorf((cz - r) / SOC_CELL), hi_z = (int)floorf((cz + r) / SOC_CELL);
    int most = world_chunks * (CHUNK / SOC_CELL) - 1, n = 0;
    soc_missing = 0;
    soc_seen_begin();
    lo_x = lo_x < 0 ? 0 : lo_x; lo_z = lo_z < 0 ? 0 : lo_z;
    hi_x = hi_x > most ? most : hi_x; hi_z = hi_z > most ? most : hi_z;
    for (int a = lo_x; a <= hi_x; a++)
        for (int b = lo_z; b <= hi_z; b++) {
            float x = (a + 0.5f) * SOC_CELL, z = (b + 0.5f) * SOC_CELL, dx = x - cx, dz = z - cz, d2 = dx * dx + dz * dz;
            if (d2 >= r * r) continue;
            int ci = a * SOC_CELL / CHUNK, cj = b * SOC_CELL / CHUNK;
            if (!soc_known[ci][cj]) { soc_wanted[ci][cj] = 1; soc_missing++; continue; }
            if (soc_square_is(s, x, z, d2)) n += soc_cell[a][b];
        }
    return n;
}

/* Room in place s: its land, less what a beacon's group already takes. */
static int soc_room_of(int s, int columns) {
    int room = columns / SOC_COLUMNS_EACH;
    if (s < BEACONS) room -= arrived(s);
    return room < 0 ? 0 : room > 60000 ? 60000 : room;
}

/* ---- People ------------------------------------------------------------------ */

static void soc_remember(Person* p, int what) {
    if (p->memory[0] == what) return;
    memmove(p->memory + 1, p->memory, sizeof p->memory - 1);
    p->memory[0] = (uint8_t)what;
}

/* Someone new comes to place s at hour [hour]: who they are comes from the
 * seed and how many came before. Returns their index, or -1 (no record free). */
static int soc_arrive(int s, int hour) {
    int i = 0;
    while (i < SOC_PEOPLE_MOST && people[i].home) i++;
    if (i >= SOC_PEOPLE_MOST) return -1;
    uint32_t who = soc_born++;
    Person* p = &people[i];
    memset(p, 0, sizeof *p);
    p->home = (uint16_t)(s + 1);
    p->serial = ++soc_serials;
    int salt = (int)(who * 37u + 11u);
    for (int t = 0; t < SOC_TRAITS; t++) p->trait[t] = (uint8_t)(hash3(world_seed, salt, 200 + t) % 16);
    /* Most people are middling at most things and good at one or two: the
     * trade they had before pulls one up. */
    int trade = 1 + (int)(hash3(world_seed, salt, 210) % (SOC_JOBS - 1));
    for (int j = 1; j < SOC_JOBS; j++) {
        int a = (int)(hash3(world_seed, salt, 220 + j) % 9) + 2;
        if (j == trade) a += 5;
        p->affinity[j] = (uint8_t)(a > 15 ? 15 : a);
        p->skill[j] = (uint8_t)(j == trade ? 40 + hash3(world_seed, salt, 230 + j) % 60 : hash3(world_seed, salt, 240 + j) % 20);
    }
    p->job = JOB_NONE;
    p->likes = (uint8_t)(hash3(world_seed, salt, 250) % SOC_FOODS);
    p->dislikes = (uint8_t)((p->likes + 1 + hash3(world_seed, salt, 251) % (SOC_FOODS - 1)) % SOC_FOODS);
    p->mood = 150;
    p->faith = 128;
    /* A few ways everyone of them knows: what a recipe of no machine and
     * no note makes, two or three of them drawn. */
    int count;
    const UiRecipe* r = recipes_known(&count);
    for (int t = 0, k = 2 + (int)(hash3(world_seed, salt, 256) % 2); t < 48 && k > 0 && count > 0; t++) {
        const UiRecipe* e = &r[hash3(world_seed, salt, 257 + t) % (uint32_t)count];
        if (!e->machine && e->note < 0 && e->output >= 0 && !way_knows(p->knows, e->output)) {
            way_teach(p->knows, e->output);
            k--;
        }
    }
    p->temper = (uint8_t)(hash3(world_seed, salt, 252) % DRAWN_TEMPERS);
    p->belief = (uint8_t)(hash3(world_seed, salt, 253) % DRAWN_BELIEFS);
    p->name = (uint16_t)(hash3(world_seed, salt, 254) % SOC_NAMES);
    if (p->trait[TRAIT_CURIOUS] >= 14) p->flags |= PERSON_CURIOUS; /* about 1 in 8 */
    if (hash3(world_seed, salt, 255) % 10 == 0) p->flags |= PERSON_CHILD;
    p->came = hour;
    p->plans = soc_plans_start(p); /* the houses they know how to build (works.c) */
    for (int j = JOB_GLASS; j <= JOB_SMITH; j++) /* a few come knowing a craft: the sanctuary that has them is lucky */
        if (p->affinity[j] >= 14 && hash3(world_seed, salt, 256 + j) % 2 == 0) p->skill[j] = SOC_CRAFT_KNOWN + 40;
    soc_remember(p, MEM_ARRIVED);
    /* Someone already there may be family or a friend (the newest few). */
    for (int j = i - 1, ties = 0; j >= 0 && j >= i - 8 && ties < 2; j--)
        if (people[j].home == s + 1 && hash3(world_seed, salt, 260 + j % 8) % 4 == 0) {
            p->tie[ties] = (uint16_t)(j + 1);
            p->trust[ties++] = (int8_t)(20 + hash3(world_seed, salt, 270) % 60);
        }
    soc_places[s].stock[GOOD_FOOD] += 200; /* what they carried */
    soc_people_count++;
    return i;
}

/* Someone leaves place s for another with food and room, or goes back to
 * hiding (the record is free again). */
static void soc_leave(int i) {
    Person* p = &people[i];
    int from = p->home - 1, best = -1;
    float fx, fz, best_d = 0;
    soc_center(from, &fx, &fz);
    for (int s = 0; s < SOC_PLACES; s++) {
        if (s == from || !soc_active(s)) continue;
        SocPlace* o = &soc_places[s];
        if (o->people >= o->room || o->stock[GOOD_FOOD] < 300 * (o->people + 1)) continue;
        float x, z;
        soc_center(s, &x, &z);
        float d = (x - fx) * (x - fx) + (z - fz) * (z - fz);
        if (best < 0 || d < best_d) best = s, best_d = d;
    }
    soc_places[from].people--;
    if (from >= BEACONS) lamppost_people[from - BEACONS]--;
    if (best < 0) {
        memset(p, 0, sizeof *p);
        soc_people_count--;
        return;
    }
    p->home = (uint16_t)(best + 1);
    p->hungry = 0;
    p->job = JOB_NONE;
    soc_remember(p, MEM_MOVED);
    soc_places[best].people++;
    if (best >= BEACONS) lamppost_people[best - BEACONS]++;
}

/* A place is gone (a Lamp-post broken, a beacon put out): its people go
 * elsewhere, or back to hiding, and its account starts again. */
static void society_place_gone(int s) {
    if (s < 0 || s >= SOC_PLACES) return;
    soc_places[s].room = 0;
    for (int i = 0; i < SOC_PEOPLE_MOST; i++)
        if (people[i].home == s + 1) soc_leave(i);
    soc_village_end(s);
    soc_places[s] = (SocPlace){.hour = -1};
    if (s >= BEACONS) lamppost_people[s - BEACONS] = 0;
}

/* ---- The account --------------------------------------------------------------- */

static int soc_floor_div(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

/* Mornings from hour a (not counted) to hour b. */
static int soc_mornings(int a, int b) { return soc_floor_div(b - SOC_MORNING, 24) - soc_floor_div(a - SOC_MORNING, 24); }

/* How much a person makes in an hour of work at job j, in hundredths. */
static int soc_rate(const Person* p, int j) {
    static const int base[SOC_JOBS] = {0, 30, 40, 50, 0, 15, 25, 20};
    int r = base[j] * (128 + p->skill[j]) / 128;
    return p->flags & PERSON_WEAK ? r / 2 : r;
}

/* Who does what in place s for the hours to come: each keeps their job
 * while it is still wanted, and the others take what is most wanted,
 * pulled by what they are good at. */
static void soc_choose_jobs(int s, int count) {
    SocPlace* pl = &soc_places[s];
    int want[SOC_JOBS] = {0}, have[SOC_JOBS] = {0};
    int days_of_food = count ? pl->stock[GOOD_FOOD] / (100 * count) : 0;
    int beds = pl->homes * SOC_BEDS_HOUSE + SOC_BEDS_FIRE;
    want[JOB_FOOD] = count * (days_of_food < 3 ? 50 : days_of_food < 10 ? 35 : 25) / 100;
    want[JOB_WOOD] = count * 25 / 100;
    int full = pl->room > 0 && pl->people * 10 >= pl->room * 9; /* soon wanting a Lamp-post: stone for it */
    want[JOB_BUILD] = beds < count ? count * 15 / 100 + 1 : full ? count * 10 / 100 + 1 : 0;
    want[JOB_WATCH] = count * 5 / 100;
    want[JOB_COOK] = count >= 10 ? count * 10 / 100 : 0;
    for (int j = JOB_GLASS; j <= JOB_SMITH; j++) /* one at each craft their fire is hot enough for */
        want[j] = soc_craft_works(s, j) ? 1 : 0;
    if (want[JOB_FOOD] < 1 && count) want[JOB_FOOD] = 1;
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < SOC_PEOPLE_MOST; i++) {
            Person* p = &people[i];
            if (p->home != s + 1 || (p->flags & PERSON_CHILD)) continue;
            if (pass == 0) { /* who keeps their job (one asked for, whatever is wanted) */
                if (p->job && (p->flags & PERSON_TOLD)) have[p->job]++;
                else if (p->job && have[p->job] < want[p->job]) have[p->job]++;
                else p->job = JOB_NONE;
                continue;
            }
            if (p->job) continue;
            int craft = 0; /* who knows a craft that is open here takes it first: few can */
            for (int j = JOB_GLASS; j <= JOB_SMITH && !craft; j++)
                if (want[j] > have[j] && soc_knows_craft(p, j)) craft = j;
            if (craft) {
                p->job = (uint8_t)craft;
                have[craft]++;
                continue;
            }
            int best = JOB_FOOD, best_score = -1;
            for (int j = 1; j < SOC_JOBS; j++) {
                int open = want[j] - have[j];
                if (open <= 0 || (j >= JOB_GLASS && !soc_knows_craft(p, j))) continue; /* a craft is for who knows it */
                int score = open * (4 + p->affinity[j]);
                if (score > best_score) best = j, best_score = score;
            }
            p->job = (uint8_t)best;
            have[best]++;
        }
}

/* ---- The night ---------------------------------------------------------------------------- */

/* The Collectors take whoever is out of the light at night: growing has a weight, and
 * keeping the village safe matters. Taken is not dead: they are carried
 * through the rift, and now and then someone from the other side brings
 * one back, of a morning. Far from every player it is the account's
 * (soc_night: those who sleep out past the fire, and the watch); near one,
 * a body caught out of the light by a creature of the night is taken
 * there and then (folk_step). Lights put for them (SocPlace.lights) cover
 * some of those out, and the watch makes the others safer. None when
 * nothing may attack (night_limit 0). */
#define SOC_TAKEN_OUT 60    /* in a thousand a night, someone sleeping out with no watch */
#define SOC_TAKEN_WATCH 12  /* the watch itself, the least brave */
#define SOC_BROUGHT_BACK 8  /* one in this many of the taken comes back each morning */

/* How place s's people explain those taken from them, by what they saw:
 * where someone was taken in sight, with a scream and a struggle, there
 * are monsters hidden in the mist (TALK_TAKEN_MONSTERS); where they only
 * vanished, the mist consumes them (TALK_TAKEN_MIST); -1 with nobody taken.
 * The same rules everywhere; only what each village believes differs. */
static int soc_taken_talk(int s) {
    const SocPlace* pl = &soc_places[s];
    if (pl->taken_seen) return TALK_TAKEN_MONSTERS;
    if (pl->taken_unseen) return TALK_TAKEN_MIST;
    return -1;
}

/* How person i's village explains those taken from it (soc_taken_talk), or -1. */
static int society_taken_talk(int i) {
    if (i < 0 || i >= SOC_PEOPLE_MOST || !people[i].home || people[i].home > SOC_PLACES) return -1;
    return soc_taken_talk(people[i].home - 1);
}

/* Person i is taken: their record is free again, their sanctuary counts
 * one taken, and those close to them remember it. */
static void soc_take(int i) {
    Person* p = &people[i];
    if (!p->home || p->home > SOC_PLACES) return;
    int s = p->home - 1;
    for (int k = 0; k < SOC_PEOPLE_MOST; k++) {
        Person* o = &people[k];
        if (k == i || o->home != p->home) continue;
        int close = 0;
        for (int t = 0; t < 4; t++) close |= o->tie[t] == i + 1;
        if (!close) continue;
        soc_remember(o, MEM_LOST);
        o->mood = (uint8_t)(o->mood > 60 ? o->mood - 60 : 0);
        for (int t = 0; t < 4; t++)
            if (o->tie[t] == i + 1) o->tie[t] = 0; /* the record will be someone else's */
    }
    memset(p, 0, sizeof *p);
    soc_people_count--;
    SocPlace* pl = &soc_places[s];
    pl->people--;
    pl->taken += pl->taken < 60000;
    if (s >= BEACONS) lamppost_people[s - BEACONS]--;
    printf("blocks: someone of sanctuary %d was taken in the night\n", s);
}

/* The [nights] gone by for place s, as the account does them. */
static void soc_night(int s, int nights) {
    if (nights <= 0 || night_limit == 0) return;
    SocPlace* pl = &soc_places[s];
    int beds = pl->homes * SOC_BEDS_HOUSE + SOC_BEDS_FIRE, watchers = 0, order = 0, covered = pl->lights * SOC_LIGHT_EACH;
    if (pl->fire == SOC_FIRE_LIT) covered += SOC_FIRE_COVERS; /* the village's great fire keeps the night back */
    for (int i = 0; i < SOC_PEOPLE_MOST; i++) watchers += people[i].home == s + 1 && people[i].job == JOB_WATCH;
    for (int i = 0; i < SOC_PEOPLE_MOST; i++) {
        Person* p = &people[i];
        if (p->home != s + 1) continue;
        int odds = 0;
        if (order++ >= beds) { /* out past the fire */
            if (covered > 0) covered--;
            else odds = SOC_TAKEN_OUT / (1 + watchers);
        }
        if (p->job == JOB_WATCH) odds += SOC_TAKEN_WATCH - p->trait[TRAIT_BRAVE] / 2;
        if (odds > 0 && soc_chance(i, nights * 24, odds, 330)) {
            soc_take(i);
            if (pl->taken_unseen < 60000) pl->taken_unseen++; /* gone in the night, nobody saw how */
        }
    }
}

/* ---- The village ------------------------------------------------------------------------- */

/* A sanctuary with enough people is a village: an institution of the land (land.c) named for it, whose first
 * office, the mayor's, its people elect every so many days, and a claim
 * as wide as the sanctuary, open to anyone (as the world's land is). Its
 * houses are lots inside it, each a resident's (only they build or break
 * there, played together), up to soc_settings' limits; the houses past
 * them are only the account's. Alone it is the same, and stops nothing,
 * as all land alone. Who people are to the land is an id of their own
 * (SOC_ID_TAG, land.c, and their serial), never a player's. */
static uint64_t soc_person_id(const Person* p) { return p->serial ? SOC_ID_TAG | p->serial : 0; }

static int soc_person_of(uint64_t id) {
    if ((id & SOC_ID_MASK) != SOC_ID_TAG) return -1;
    for (int i = 0; i < SOC_PEOPLE_MOST; i++)
        if (people[i].home && people[i].serial == (uint32_t)id) return i;
    return -1;
}

static void soc_villages_mark(void) {
    memset(soc_is_village, 0, sizeof soc_is_village);
    for (int s = 0; s < SOC_PLACES; s++) {
        int v = soc_places[s].village - 1;
        if (v >= 0 && v < LAND_INSTS && land_insts[v].used) soc_is_village[v] = 1;
        else soc_places[s].village = 0;
    }
}

/* Whether claim c is the society's own: the world's, a village's, or a
 * resident's lot (the land a sanctuary may count as habitable). */
static int soc_land_ours(int c) {
    const LandParty* o = &land_claims[c].owner;
    if (o->kind == LP_WORLD) return 1;
    if (o->kind == LP_INST) return o->inst >= 0 && o->inst < LAND_INSTS && soc_is_village[o->inst];
    return o->kind == LP_PERSON && (o->person & SOC_ID_MASK) == SOC_ID_TAG;
}

/* The claim of village v (the one it owns on the world's land), or -1. */
static int soc_village_claim_of(int v) {
    for (int i = 0; i < land_claim_count; i++)
        if (land_claims[i].used && land_claims[i].owner.kind == LP_INST && land_claims[i].owner.inst == v) return i;
    return -1;
}

static int soc_villages_now(void) {
    int n = 0;
    for (int v = 0; v < LAND_INSTS; v++) n += soc_is_village[v];
    return n;
}

static int soc_lots_in_world(void) {
    int n = 0;
    for (int i = 0; i < land_claim_count; i++)
        n += land_claims[i].used && land_claims[i].owner.kind == LP_PERSON && (land_claims[i].owner.person & SOC_ID_MASK) == SOC_ID_TAG;
    return n;
}

/* Whom place s elects: of its adults, the one the others trust most and
 * who gets on with people; or the player who did most for them, if they
 * trust that one more. Returns an id (0: nobody). */
static uint64_t soc_elect(int s) {
    const SocPlace* pl = &soc_places[s];
    static int16_t trusted[SOC_PEOPLE_MOST]; /* what the others of the place think of each */
    memset(trusted, 0, sizeof trusted);
    for (int k = 0; k < SOC_PEOPLE_MOST; k++)
        if (people[k].home == s + 1)
            for (int t = 0; t < 4; t++)
                if (people[k].tie[t] && people[k].tie[t] <= SOC_PEOPLE_MOST) trusted[people[k].tie[t] - 1] += people[k].trust[t] / 10;
    int best = -1, best_score = 0, faith = 0, count = 0;
    for (int i = 0; i < SOC_PEOPLE_MOST; i++) {
        const Person* p = &people[i];
        if (p->home != s + 1) continue;
        faith += p->faith, count++;
        if ((p->flags & PERSON_CHILD) || !p->serial) continue;
        int score = 3 * p->trait[TRAIT_SOCIABLE] + 2 * p->trait[TRAIT_PATIENT] + p->mood / 32 + trusted[i];
        if (best < 0 || score > best_score) best = i, best_score = score;
    }
    uint64_t friend = (uint64_t)pl->friend_hi << 32 | pl->friend_lo;
    if (friend && count) {
        int score = pl->friend_helps * 4 + (faith / count - 128) / 4;
        if (best < 0 || score > best_score) return friend;
    }
    return best >= 0 ? soc_person_id(&people[best]) : 0;
}

/* Village v's claim round place s: as wide as the sanctuary, less where
 * that crosses other land; none inside someone else's. */
static void soc_village_land(int s, int v) {
    float cx, cz;
    soc_center(s, &cx, &cz);
    int x = (int)floorf(cx), z = (int)floorf(cz), parent = land_claim_count > 0 ? land_claim_at(x, z) : -1;
    if (parent >= 0 && land_claims[parent].owner.kind != LP_WORLD) return; /* a player's or a realm's: theirs to give */
    for (int r = (int)soc_radius(s); r >= 8; r = r * 3 / 4) {
        int16_t rect[4] = {(int16_t)(x - r < 0 ? 0 : x - r), (int16_t)(z - r < 0 ? 0 : z - r), (int16_t)(x + r >= WX ? WX - 1 : x + r),
                           (int16_t)(z + r >= WZ ? WZ - 1 : z + r)};
        soc_own_land = 1;
        int why, c = land_claim_new(land_world(), parent, rect, &why); /* the world's, so no person's limits hold */
        soc_own_land = 0;
        if (c < 0) continue;
        land_claims[c].owner = land_inst_party(v);
        memset(land_claims[c].rule, LAND_ANYONE, sizeof land_claims[c].rule); /* open, as the world's */
        return;
    }
}

/* The end of place s's village: its lots and land go back, and the institution. */
static void soc_village_end(int s) {
    int v = soc_places[s].village - 1;
    soc_places[s].village = 0;
    if (v < 0 || v >= LAND_INSTS) return;
    soc_is_village[v] = 0;
    if (!land_insts[v].used) return;
    int c = soc_village_claim_of(v);
    soc_own_land = 1;
    if (c >= 0) {
        for (int k = 0; k < land_claim_count; k++)
            if (land_claims[k].used && land_claims[k].parent == c && land_claims[k].owner.kind == LP_PERSON &&
                (land_claims[k].owner.person & SOC_ID_MASK) == SOC_ID_TAG)
                land_claim_drop(k);
        land_claim_drop(c);
    }
    soc_own_land = 0;
    memset(&land_insts[v], 0, sizeof land_insts[v]);
}

/* A lot of 5 by 5 for a house, inside village claim c, somewhere habitable
 * and nobody's: drawn from the seed. Returns the claim, or -1. */
static int soc_lot_new(int s, int c, uint64_t owner) {
    float cx, cz;
    soc_center(s, &cx, &cz);
    const int16_t* v = land_claims[c].rect[0];
    float reach = fminf((float)(v[2] - v[0]), (float)(v[3] - v[1])) * 0.45f;
    int16_t house[4];
    if (soc_work_lot(s, house)) { /* a house of theirs that stands on no lot yet (works.c): its ground becomes one */
        soc_own_land = 1;
        int why, k = land_claim_new(land_world(), c, house, &why);
        soc_own_land = 0;
        if (k >= 0) {
            land_claims[k].owner = land_person(owner);
            memset(land_claims[k].rule, LAND_PEOPLE, sizeof land_claims[k].rule);
            return k;
        }
    }
    for (int t = 0; t < 24; t++) {
        float a = rand01(world_seed, s * 61 + t, 340) * 6.2831853f, d = 5 + (reach - 5) * rand01(world_seed, s * 61 + t, 341);
        int x = (int)floorf(cx + cosf(a) * d), z = (int)floorf(cz + sinf(a) * d);
        int16_t r[4] = {(int16_t)(x - 2), (int16_t)(z - 2), (int16_t)(x + 2), (int16_t)(z + 2)};
        if (r[0] < 0 || r[1] < 0 || r[2] >= WX || r[3] >= WZ) continue;
        int ci = x / CHUNK, cj = z / CHUNK;
        if (!soc_known[ci][cj] || soc_cell[x / SOC_CELL][z / SOC_CELL] < SOC_CELL * SOC_CELL / 2) continue; /* firm, dry ground */
        soc_own_land = 1;
        int why, k = land_claim_new(land_world(), c, r, &why);
        soc_own_land = 0;
        if (k < 0) continue;
        land_claims[k].owner = land_person(owner);
        memset(land_claims[k].rule, LAND_PEOPLE, sizeof land_claims[k].rule); /* the resident's house */
        return k;
    }
    return -1;
}

/* Place s's village, once an account: founded, kept, elected, its lots. */
static void soc_village(int s) {
    SocPlace* pl = &soc_places[s];
    const SocSettings* o = &soc_settings;
    int v = pl->village - 1, today = (int)day_count + 1;
    if (v >= 0 && (v >= LAND_INSTS || !land_insts[v].used)) soc_village_end(s), v = -1;
    if (v < 0) {
        if (o->village_people <= 0 || pl->people < o->village_people || soc_villages_now() >= o->villages_most) return;
        char name[LAND_NAME];
        snprintf(name, sizeof name, "Vila %d", s + 1);
        if (land_inst_named(name) >= 0) return; /* the name is taken (a player may found a realm of any name) */
        uint64_t mayor = soc_elect(s);
        if (!mayor || (v = land_found(mayor, name, "prefeito")) < 0) return;
        pl->village = (uint16_t)(v + 1);
        pl->voted = today;
        soc_is_village[v] = 1;
        soc_village_land(s, v);
        printf("blocks: sanctuary %d is a village now (%s)\n", s, name);
    }
    LandInst* t = &land_insts[v];
    t->seen_day = (int32_t)day_count; /* its people are here: its land is not left */
    if (pl->people * 2 < o->village_people) { /* too few to be one */
        soc_village_end(s);
        return;
    }
    /* An election when it is due, or when the mayor is no longer there. */
    uint64_t mayor = t->office[0].holder;
    int gone = (mayor & SOC_ID_MASK) == SOC_ID_TAG ? soc_person_of(mayor) < 0 || people[soc_person_of(mayor)].home != s + 1 : !mayor;
    if (gone || (o->election_days > 0 && today - pl->voted >= o->election_days)) {
        uint64_t elected = soc_elect(s);
        if (elected) land_office_give(v, t->office[0].title, elected);
        pl->voted = today;
    }
    int c = soc_village_claim_of(v);
    if (c < 0) {
        if (pl->hour % 24 == 0) soc_village_land(s, v); /* tried again once a day */
        return;
    }
    /* The lots: each a resident's while they live here, else another's
     * who has none, or let go; one more for a house when there is room. */
    static uint8_t has_lot[SOC_PEOPLE_MOST];
    memset(has_lot, 0, sizeof has_lot);
    int lots = 0;
    for (int k = 0; k < land_claim_count; k++) {
        LandClaim* l = &land_claims[k];
        if (!l->used || l->parent != c || l->owner.kind != LP_PERSON || (l->owner.person & SOC_ID_MASK) != SOC_ID_TAG) continue;
        int i = soc_person_of(l->owner.person);
        if (i >= 0 && people[i].home == s + 1 && !has_lot[i]) {
            has_lot[i] = 1, lots++;
            l->seen_day = (int32_t)day_count; /* its owner lives here: the land does not count it as left (land_tick) */
            continue;
        }
        int heir = -1;
        for (int j = 0; j < SOC_PEOPLE_MOST && heir < 0; j++)
            if (people[j].home == s + 1 && !has_lot[j] && people[j].serial && !(people[j].flags & PERSON_CHILD)) {
                int other = 0;
                for (int q = 0; q < land_claim_count && !other; q++)
                    other = land_claims[q].used && land_claims[q].parent == c && land_claims[q].owner.kind == LP_PERSON &&
                            land_claims[q].owner.person == soc_person_id(&people[j]);
                if (!other) heir = j;
            }
        if (heir < 0) {
            soc_own_land = 1;
            land_claim_drop(k--);
            soc_own_land = 0;
            continue;
        }
        l->owner = land_person(soc_person_id(&people[heir]));
        l->seen_day = (int32_t)day_count;
        has_lot[heir] = 1, lots++;
    }
    int want = pl->homes < o->lots_most ? pl->homes : o->lots_most;
    if (lots >= want || soc_lots_in_world() >= o->lots_world) return;
    for (int i = 0; i < SOC_PEOPLE_MOST; i++) /* the one who came first and has none */
        if (people[i].home == s + 1 && !has_lot[i] && people[i].serial && !(people[i].flags & PERSON_CHILD)) {
            int own = 0;
            for (int q = 0; q < land_claim_count && !own; q++)
                own = land_claims[q].used && land_claims[q].owner.kind == LP_PERSON && land_claims[q].owner.person == soc_person_id(&people[i]);
            if (own) continue;
            soc_lot_new(s, c, soc_person_id(&people[i]));
            return;
        }
}

/* The account of place s up to hour [now]. */
static void soc_account(int s, int now) {
    SocPlace* pl = &soc_places[s];
    if (pl->hour < 0) pl->hour = now;
    if (now - pl->hour > SOC_CATCH_UP) pl->hour = now - SOC_CATCH_UP;
    int hours = now - pl->hour;
    pl->columns = (uint16_t)soc_columns(s);
    pl->room = (uint16_t)soc_room_of(s, pl->columns);
    pl->waiting = soc_missing > 0;
    if (hours <= 0) return;
    /* Newcomers, each morning, while there is land for them; a beacon's
     * own group comes first. */
    int mornings = soc_mornings(pl->hour, now);
    int group_done = s >= BEACONS || arrived(s) >= group_size(s, lit_order(s));
    for (int m = 0, a = 1 + soc_level(s); group_done && m < mornings; m++) {
        /* Someone taken, brought back from the other side (The night, above): home, room or not. */
        if (pl->taken && hash3(world_seed, s * 31 + m, now) % SOC_BROUGHT_BACK == 0) {
            int i = soc_arrive(s, now);
            if (i >= 0) {
                soc_remember(&people[i], MEM_RESCUED);
                pl->taken--;
                pl->people++;
                if (s >= BEACONS) lamppost_people[s - BEACONS]++;
            }
        }
        for (int t = 0; t < a && pl->people < pl->room; t++) {
            if (soc_arrive(s, now) < 0) break;
            pl->people++;
            if (s >= BEACONS) lamppost_people[s - BEACONS]++;
        }
    }
    int count = pl->people;
    if (count) {
        soc_choose_jobs(s, count);
        int work = hours * SOC_WORK_HOURS / 24 + (hours * SOC_WORK_HOURS % 24 > 0);
        int beds = pl->homes * SOC_BEDS_HOUSE + SOC_BEDS_FIRE, cooks = 0, sleeping = 0, builders = 0, glassmaking = 0;
        int made[SOC_GOODS] = {0};
        for (int i = 0; i < SOC_PEOPLE_MOST; i++) {
            Person* p = &people[i];
            if (p->home != s + 1) continue;
            int j = p->job;
            if (j == JOB_FOOD) made[GOOD_FOOD] += soc_rate(p, j) * work;
            else if (j == JOB_WOOD) made[GOOD_WOOD] += soc_rate(p, j) * work;
            else if (j == JOB_BUILD) builders += soc_rate(p, j) * work; /* as much wood as there is: below */
            else if (j == JOB_COOK) cooks += soc_rate(p, j) * work;
            else if (j == JOB_GLASS) glassmaking += soc_rate(p, j) * work;
            /* Practice makes them better at what they do, and a little
             * worse, slowly, at the rest. */
            for (int k = 1; k < SOC_JOBS; k++) {
                int sk = p->skill[k];
                if (k == j) sk += (hours * (1 + p->affinity[k]) + 23) / 24;
                else if (hours >= 24 && sk > 0) sk -= hours / 96;
                p->skill[k] = (uint8_t)(sk < 0 ? 0 : sk > 255 ? 255 : sk);
            }
        }
        made[GOOD_FOOD] += made[GOOD_FOOD] && cooks ? (cooks < made[GOOD_FOOD] ? cooks : made[GOOD_FOOD]) : 0; /* the cooks make it go further */
        pl->stock[GOOD_FOOD] += made[GOOD_FOOD];
        pl->stock[GOOD_WOOD] += made[GOOD_WOOD];
        /* The village's fire comes first: what it burns these hours is kept
         * from the glass and the house going up. */
        int fire_wood = soc_fire_burns(s, hours), spare_wood = pl->stock[GOOD_WOOD] > fire_wood ? pl->stock[GOOD_WOOD] - fire_wood : 0;
        /* Glass: the stock's stone ground to sand and melted, its wood the
         * fire, as much as both allow (a hundredth of glass a hundredth of
         * stone, two of wood); kept while it is wanted. */
        if (glassmaking && soc_craft_works(s, JOB_GLASS) && pl->glass < SOC_GLASS_KEPT) {
            int g = glassmaking;
            if (g > pl->stock[GOOD_STONE]) g = pl->stock[GOOD_STONE];
            if (g > spare_wood / 2) g = spare_wood / 2;
            if (g > SOC_GLASS_KEPT - pl->glass) g = SOC_GLASS_KEPT - pl->glass;
            if (g > 0) pl->stock[GOOD_STONE] -= g, pl->stock[GOOD_WOOD] -= 2 * g, spare_wood -= 2 * g, pl->glass += g;
        }
        /* The house going up takes the wood it can have. */
        int wood_in = builders < spare_wood ? builders : spare_wood;
        if (beds >= count) { /* no house wanted: they quarry stone instead */
            pl->stock[GOOD_STONE] += builders;
            wood_in = 0;
        }
        pl->stock[GOOD_WOOD] -= wood_in;
        spare_wood -= wood_in;
        pl->building += wood_in;
        for (; pl->building >= SOC_HOUSE_WOOD && pl->homes < 60000; pl->building -= SOC_HOUSE_WOOD) {
            pl->homes++;
            for (int i = 0; i < SOC_PEOPLE_MOST; i++)
                if (people[i].home == s + 1 && people[i].job == JOB_BUILD) soc_remember(&people[i], MEM_HOUSE);
        }
        /* Everyone eats a food a day; whoever has no bed warms by a fire of
         * the stock's wood, at night (a third of the hours). */
        for (int i = 0; i < SOC_PEOPLE_MOST; i++) {
            Person* p = &people[i];
            if (p->home != s + 1) continue;
            int need = (hours * 100 + 23) / 24;
            if (pl->stock[GOOD_FOOD] >= need) {
                pl->stock[GOOD_FOOD] -= need;
                p->hungry = 0;
            } else {
                int h = p->hungry + hours;
                p->hungry = (uint8_t)(h > 255 ? 255 : h);
                soc_remember(p, MEM_HUNGRY);
            }
            if (++sleeping > beds) {
                int wood = (hours * 5 + 2) / 3;
                if (spare_wood >= wood) { /* past what the great fire burns */
                    pl->stock[GOOD_WOOD] -= wood, spare_wood -= wood;
                    p->cold = 0;
                } else {
                    int c = p->cold + hours / 3;
                    p->cold = (uint8_t)(c > 255 ? 255 : c);
                    soc_remember(p, MEM_COLD);
                }
            } else {
                p->cold = 0;
            }
            /* Without a latrine for everyone, sickness goes round (Needs, below):
             * the careful catch it less; it passes in three days. */
            int dirty = pl->latrines * SOC_LATRINE_EACH < count;
            if (p->sick) {
                int left = p->sick - hours;
                p->sick = (uint8_t)(left < 0 ? 0 : left);
            } else if (dirty && soc_chance(i, hours, 50 - 3 * p->trait[TRAIT_CAREFUL], 320)) {
                p->sick = SOC_SICK_HOURS;
                soc_remember(p, MEM_SICK);
            }
            if (p->hungry >= SOC_WEAK_HOURS || p->cold >= 2 * SOC_WEAK_HOURS || p->sick) p->flags |= PERSON_WEAK;
            else p->flags &= (uint8_t)~PERSON_WEAK;
            int nicer = pl->comfort * 30 / count, safe = pl->lights * SOC_LIGHT_EACH >= count ? 10 : 0;
            int hearth = pl->fire == SOC_FIRE_LIT ? 10 : pl->fire == SOC_FIRE_OUT ? -15 : 0; /* their great fire, or its want */
            int mood = 150 - p->hungry - p->cold / 2 + (pl->homes * SOC_BEDS_HOUSE >= count ? 30 : 0) - (dirty ? 15 : 0) -
                       (p->sick ? 30 : 0) + (nicer < 30 ? nicer : 30) + safe + hearth;
            p->mood = (uint8_t)(mood < 0 ? 0 : mood > 255 ? 255 : mood);
        }
        soc_night(s, mornings);
        for (int m = 0; m < mornings; m++) /* the taken fade from what they tell: one fewer about every third day */
            if (hash3(world_seed, s * 131 + 391, (int)day_count - m) % 3 == 0) {
                if (pl->taken_seen) pl->taken_seen--;
                if (pl->taken_unseen) pl->taken_unseen--;
            }
        soc_village(s);
        soc_fire_account(s, hours);
        /* Days hungry: they go where there is food, or back to hiding. */
        for (int i = 0; i < SOC_PEOPLE_MOST; i++)
            if (people[i].home == s + 1 && people[i].hungry >= SOC_LEAVE_HUNGRY) soc_leave(i);
        society_learn(s, hours);
        soc_plans_learn(s, hours);
        soc_crafts_learn(s, hours);
        soc_gossip_pass(s, hours);
        society_expand(s);
    }
    pl->hour = now;
}

static void society_bodies(void); /* Bodies, below */

static int soc_hour_now(void) { return (int)day_count * 24 + (int)floorf(day_time * 24.0f); }

/* Once a step in the world: one chunk's land counted, if one is waited
 * for, and one place's account done. */
static void society_step(void) {
    if (!at_home) return;
    int now = soc_hour_now();
    soc_count_some();
    society_bodies();
    for (int t = 0; t < 64; t++) {
        int s = soc_cursor;
        soc_cursor = (soc_cursor + 1) % SOC_PLACES;
        if (!soc_active(s)) {
            /* A Lamp-post that is gone takes its people's home with it; a
             * beacon put out keeps them, shut in, until it is lit again. */
            if (s >= BEACONS && (soc_places[s].people || soc_places[s].hour >= 0)) society_place_gone(s);
            continue;
        }
        if (soc_places[s].hour == now && !soc_places[s].waiting) continue;
        soc_account(s, now); /* done this hour: only its land is counted again */
        break;
    }
}

/* ---- Save -------------------------------------------------------------------------- */

/* The society in a save (version 30), after the land: a head, then each
 * place that has anything, keyed by where it stands (Lamp-posts are kept
 * in another order), then each person, whose home is an index into those. */
typedef struct {
    uint32_t place_size, person_size, places, people_kept, born;
    uint32_t asking; /* SOC_ASK_* */
} SocietyHead;
typedef struct {
    int32_t at[3]; /* a beacon: its number, -1, -1; a Lamp-post: where it stands */
    SocPlace place;
} SocPlaceRecord;
/* How long a place's record was in the first saves of version 30, before
 * SocPlace.latrines: what a record does not have reads as 0. Each record
 * says its size, so a longer one (of a newer game) is read as far as this
 * game knows it. */
#define SOC_PLACE_FIRST 52
/* After the people (not in the first saves of version 30): its own size,
 * then the world's choices for villages and the serials given; later, how
 * the people's ties are written (SOC_TIES_*) and what the beacons' groups
 * heard (Talk). */
typedef struct {
    uint32_t size;
    SocSettings settings;
    uint32_t serials;
    uint32_t ties;
    SocHeard groups[BEACONS * SOC_GROUP_EACH];
    int32_t works_far; /* SOC_WORKS_FAR_* (works.c) */
} SocTail;
/* SocTail.ties: a person's ties and whom they heard talk (SocHeard.of) are
 * 1 + another's index among the records written (the records skip free
 * ones); before, the index they had in the game that saved, which the
 * records do not keep when someone had left. */
#define SOC_TIES_BY_RECORD 1u
_Static_assert(sizeof(SocPlaceRecord) == 92 && offsetof(SocPlaceRecord, place.latrines) == SOC_PLACE_FIRST, "a place's record grows only at its end");

/* A tie (1 + a person, or for SocHeard.of a SOC_HEARD_CAST code, kept as
 * it is) as the save writes it: 1 + the person's record, 0 if not written. */
static uint16_t soc_tie_out(uint16_t tie, const int32_t* record) {
    if (!tie || (tie & SOC_HEARD_CAST)) return tie;
    return tie <= SOC_PEOPLE_MOST && record[tie - 1] >= 0 ? (uint16_t)(record[tie - 1] + 1) : 0;
}

/* And back: 1 + the record read becomes 1 + where it was put (put[k], -1
 * not kept). */
static uint16_t soc_tie_in(uint16_t tie, const int32_t* put, uint32_t records) {
    if (!tie || (tie & SOC_HEARD_CAST)) return tie;
    return tie <= records && put[tie - 1] >= 0 ? (uint16_t)(put[tie - 1] + 1) : 0;
}

/* What a save says someone heard, made something this game knows. */
static void soc_heard_check(SocHeard* h) {
    if (!soc_heard_fits(h->of) || !(h->what & (HEARD_TALK | HEARD_HELP))) h->of = 0, h->what = 0, h->day = 0;
    h->what &= HEARD_TALK | HEARD_HELP | HEARD_TOLD;
    if ((h->calls >> 4) > SOC_CALLS_NICK || (h->calls & 15) >= SOC_NICKS) h->calls = 0; /* chosen again */
    h->spare[0] = h->spare[1] = 0;
}

static size_t society_encode(uint8_t* out) {
    SocietyHead head = {sizeof(SocPlaceRecord), sizeof(Person), 0, 0, soc_born, (uint32_t)soc_asking};
    static int16_t index[SOC_PLACES];
    for (int s = 0; s < SOC_PLACES; s++) {
        index[s] = -1;
        if (soc_active(s) && (soc_places[s].people || soc_places[s].hour >= 0)) index[s] = (int16_t)head.places++;
    }
    static int32_t record[SOC_PEOPLE_MOST]; /* each person's place among the records, -1 not written */
    for (int i = 0; i < SOC_PEOPLE_MOST; i++)
        record[i] = people[i].home && index[people[i].home - 1] >= 0 ? (int32_t)head.people_kept++ : -1;
    size_t size = sizeof head + head.places * sizeof(SocPlaceRecord) + head.people_kept * sizeof(Person) + sizeof(SocTail) +
                  soc_works_encode(NULL, index) /* the works by plan, after the tail (works.c) */ +
                  soc_taught_encode(NULL, index); /* and what the players were taught (Crafts) */
    if (!out) return size;
    uint8_t* o = out;
    memcpy(o, &head, sizeof head);
    o += sizeof head;
    for (int s = 0; s < SOC_PLACES; s++) {
        if (index[s] < 0) continue;
        SocPlaceRecord r = {{s, -1, -1}, soc_places[s]};
        if (s >= BEACONS) r.at[0] = lamppost_x[s - BEACONS], r.at[1] = lamppost_y[s - BEACONS], r.at[2] = lamppost_z[s - BEACONS];
        memcpy(o, &r, sizeof r);
        o += sizeof r;
    }
    for (int i = 0; i < SOC_PEOPLE_MOST; i++) {
        if (!people[i].home || index[people[i].home - 1] < 0) continue;
        Person p = people[i];
        p.home = (uint16_t)(index[p.home - 1] + 1);
        for (int j = 0; j < 4; j++) p.tie[j] = soc_tie_out(p.tie[j], record);
        p.heard.of = soc_tie_out(p.heard.of, record);
        memcpy(o, &p, sizeof p);
        o += sizeof p;
    }
    static SocTail tail;
    memset(&tail, 0, sizeof tail);
    tail.size = sizeof tail, tail.settings = soc_settings, tail.serials = soc_serials, tail.ties = SOC_TIES_BY_RECORD;
    tail.works_far = soc_works_far;
    for (int k = 0; k < BEACONS * SOC_GROUP_EACH; k++) {
        tail.groups[k] = soc_group_heard[k];
        tail.groups[k].of = soc_tie_out(tail.groups[k].of, record);
    }
    memcpy(o, &tail, sizeof tail);
    size_t works = soc_works_encode(o + sizeof tail, index);
    soc_taught_encode(o + sizeof tail + works, index);
    return size;
}

static int society_decode(const uint8_t* data, size_t size) {
    SocietyHead head;
    if (size < sizeof head) return 0;
    memcpy(&head, data, sizeof head);
    if (head.place_size < SOC_PLACE_FIRST || head.place_size > 4096 || head.person_size < SOC_PERSON_FIRST ||
        head.person_size > 4096 || head.places > SOC_PLACES || head.people_kept > SOC_PEOPLE_MOST ||
        sizeof head + (size_t)head.places * head.place_size + (size_t)head.people_kept * head.person_size > size)
        return 0;
    const uint8_t* at = data + sizeof head;
    static int16_t where[SOC_PLACES];
    for (uint32_t k = 0; k < head.places; k++, at += head.place_size) {
        SocPlaceRecord r;
        memset(&r, 0, sizeof r);
        memcpy(&r, at, head.place_size < sizeof r ? head.place_size : sizeof r);
        int s = -1;
        if (r.at[1] < 0) s = r.at[0] >= 0 && r.at[0] < BEACONS ? r.at[0] : -1;
        else if ((s = lamppost_at(r.at[0], r.at[1], r.at[2])) >= 0) s += BEACONS;
        where[k] = (int16_t)s;
        if (s < 0) continue;
        soc_places[s] = r.place;
        soc_places[s].people = 0;
        if (soc_places[s].fire > SOC_FIRE_OUT) soc_places[s].fire = SOC_FIRE_NONE; /* a fire this game does not know */
        if (soc_places[s].hour < -1) soc_places[s].hour = -1;
    }
    int n = 0;
    static int32_t put[SOC_PEOPLE_MOST]; /* where each record was put, -1 not kept */
    for (uint32_t k = 0; k < head.people_kept; k++, at += head.person_size) {
        Person p;
        memset(&p, 0, sizeof p);
        memcpy(&p, at, head.person_size < sizeof p ? head.person_size : sizeof p);
        put[k] = -1;
        if (!p.home || p.home > head.places || where[p.home - 1] < 0) continue; /* their place is gone */
        put[k] = n;
        p.home = (uint16_t)(where[p.home - 1] + 1);
        if (p.job >= SOC_JOBS) p.job = JOB_NONE;
        for (int t = 0; t < SOC_TRAITS; t++) p.trait[t] &= 15;
        for (int j = 0; j < SOC_JOB_SLOTS; j++) p.affinity[j] &= 15;
        for (int j = 0; j < 4; j++)
            if (p.tie[j] > SOC_PEOPLE_MOST) p.tie[j] = 0;
        if (!p.plans) p.plans = soc_plans_start(&p); /* a record from before their notebook */
        people[n++] = p;
    }
    soc_born = head.born;
    soc_asking = head.asking < SOC_ASKS ? (int)head.asking : SOC_ASK_SUGGEST;
    static SocTail tail;
    memset(&tail, 0, sizeof tail);
    tail.settings = soc_defaults;
    size_t left = size - (size_t)(at - data);
    const uint8_t* works = NULL; /* after the tail (works.c): none before */
    size_t works_size = 0;
    if (left >= 8) {
        uint32_t tail_size;
        memcpy(&tail_size, at, 4);
        if (tail_size >= 8 && tail_size <= left) {
            memcpy(&tail, at, tail_size < sizeof tail ? tail_size : sizeof tail);
            works = at + tail_size, works_size = left - tail_size;
        }
        tail.size = tail_size;
    }
    soc_works_decode(works, works_size, where, head.places);
    size_t works_used = soc_works_size(works, works_size);
    soc_taught_decode(works ? works + works_used : NULL, works_size - works_used, where, head.places);
    soc_settings = tail.settings;
    const int32_t* o = &soc_settings.village_people;
    for (int k = 0; k < (int)(sizeof soc_settings / sizeof *o); k++)
        if (o[k] < 0 || o[k] > 100000) soc_settings = soc_defaults;
    if (tail.size < offsetof(SocTail, settings) + sizeof(SocSettings)) /* fields of a newer layout this save had not */
        soc_settings = soc_defaults;
    soc_serials = tail.serials;
    /* Ties by record (SOC_TIES_BY_RECORD): to where each was put. Before,
     * the index of the game that saved: kept as they were. */
    int by_record = tail.size >= offsetof(SocTail, ties) + sizeof tail.ties && (tail.ties & SOC_TIES_BY_RECORD);
    soc_works_far = tail.size >= offsetof(SocTail, works_far) + sizeof tail.works_far && tail.works_far >= 0 &&
                            tail.works_far < SOC_WORKS_FARS
                        ? tail.works_far
                        : SOC_WORKS_FAR_GAME; /* before: the game's choice */
    if (tail.size < offsetof(SocTail, groups) + sizeof tail.groups) memset(tail.groups, 0, sizeof tail.groups);
    for (int k = 0; k < BEACONS * SOC_GROUP_EACH; k++) {
        soc_group_heard[k] = tail.groups[k];
        soc_heard_check(&soc_group_heard[k]);
        if (by_record) soc_group_heard[k].of = soc_tie_in(soc_group_heard[k].of, put, head.people_kept);
    }
    for (int i = 0; i < n; i++) {
        Person* p = &people[i];
        if (by_record) {
            for (int j = 0; j < 4; j++) p->tie[j] = soc_tie_in(p->tie[j], put, head.people_kept);
            p->heard.of = soc_tie_in(p->heard.of, put, head.people_kept);
        }
        soc_heard_check(&p->heard);
    }
    for (int i = 0; i < n; i++) /* who they are to the land: records from before had none */
        if (people[i].serial > soc_serials) soc_serials = people[i].serial;
    for (int i = 0; i < n; i++)
        if (!people[i].serial) people[i].serial = ++soc_serials;
    soc_villages_mark();
    soc_recount_all();
    return 1;
}

/* A world from before version 30: who lived by each Lamp-post, a count,
 * becomes that many people. */
static void society_from_counts(void) {
    int now = soc_hour_now();
    for (int i = 0; i < LAMPPOSTS_MOST; i++) {
        int n = lamppost_here[i] ? lamppost_people[i] : 0;
        for (int k = 0; k < n; k++) soc_arrive(BEACONS + i, now);
    }
    soc_recount_all();
}

/* Every Lamp-post is gone at once (reset_lampposts): nobody lives by one. */
static void society_lampposts_cleared(void) {
    for (int i = 0; i < SOC_PEOPLE_MOST; i++)
        if (people[i].home > BEACONS) {
            memset(&people[i], 0, sizeof people[i]);
            soc_people_count--;
        }
    for (int s = BEACONS; s < SOC_PLACES; s++) {
        soc_village_end(s);
        soc_places[s] = (SocPlace){.hour = -1};
    }
}

/* ---- Bodies ---------------------------------------------------------------------- */

/* Only people near a player have a body: at most soc_bodies_most at once, in the survivors' list after
 * the beacons' groups (survivors.c draws them, the network sends them and
 * hides the far ones as it does the groups). The drawing sets the number
 * from the graphics quality (8, 16, 24; a PC or a server SOC_BODIES_MOST).
 * Who has one is looked at twice a second: the sanctuaries nearest a
 * player first, each its people in order, so that the same people keep
 * their bodies while nothing changes. */
#define SOC_BODY_NEAR 48.0f /* a sanctuary this far past its edge from a player shows its people */
#define SOC_BODY_EVERY 30   /* steps between two looks */
static int soc_bodies_most = SOC_BODIES_MOST;
static int soc_bodies_timer;

/* Where a body of place s stands or walks to: on the ground, near its
 * middle by night, about it by day. 0 if no place was found. */
static int folk_spot(int s, int salt, int dark, float* x, float* y, float* z) {
    float cx, cz, r = soc_radius(s);
    soc_center(s, &cx, &cz);
    float hi = dark ? 5.0f : fminf(r * 0.6f, 18.0f), lo = 2.5f;
    if (hi < lo + 1) hi = lo + 1;
    for (int t = 0; t < 8; t++) {
        float a = rand01(world_seed + salt, s, t * 5 + 1) * 6.2831853f, d = lo + (hi - lo) * rand01(world_seed + salt, s, t * 5 + 2);
        int bx = (int)floorf(cx + cosf(a) * d), bz = (int)floorf(cz + sinf(a) * d);
        if (bx < 1 || bz < 1 || bx > WX - 2 || bz > WZ - 2) continue;
        if (!slot_seen(this_dim, bx / CHUNK, bz / CHUNK)->column) continue; /* never made or put away: nobody is near enough to see */
        int f = feet_at(bx, bz);
        if (f < 0 || f <= WATER_LEVEL) continue;
        *x = bx + 0.5f;
        *y = (float)f;
        *z = bz + 0.5f;
        return 1;
    }
    return 0;
}

/* A body for person i, of place s, in the list (survivors.c). */
static void folk_add(int i, int s) {
    if (survivor_count >= MAX_SURVIVORS) return;
    const Person* p = &people[i];
    float x, y, z;
    if (!folk_spot(s, i * 13 + (int)day_count, 0, &x, &y, &z)) return;
    Survivor* b = &survivors[survivor_count++];
    memset(b, 0, sizeof *b);
    b->person = i + 1;
    b->who = SURVIVOR_DRAWN;
    b->beacon = s < BEACONS ? s : 0;
    b->name = p->name % DRAWN_NAMES;
    b->trade = (int)(hash3(world_seed, i, 280) % DRAWN_TRADES);
    b->temper = p->temper % DRAWN_TEMPERS;
    b->belief = p->belief % DRAWN_BELIEFS;
    b->child = (p->flags & PERSON_CHILD) != 0;
    b->seen_lit = beacons_lit();
    b->body.kind = KIND_PEACEFUL;
    b->body.alive = 1;
    b->body.x = x, b->body.y = y, b->body.z = z;
    b->body.yaw = b->body.target_yaw = rand01(world_seed, i, 281) * 6.2831853f;
    b->tx = x, b->tz = z;
    b->pause = rand01(world_seed, i, 282) * 4;
}

/* Who of the society has a body now: made again twice a second. */
static void society_bodies(void) {
    if (!at_home || away || --soc_bodies_timer > 0) return;
    soc_bodies_timer = SOC_BODY_EVERY;
    int most = soc_bodies_most < 0 ? 0 : soc_bodies_most > SOC_BODIES_MOST ? SOC_BODIES_MOST : soc_bodies_most;
    /* The places near a player, nearest first. */
    static int near[SOC_PLACES];
    static float near_d[SOC_PLACES];
    static float px[MAX_PLAYERS], pz[MAX_PLAYERS];
    int n = 0, players = 0;
    for (int k = 0; k < MAX_PLAYERS; k++)
        if (seats[k].used && seats[k].dim == 0) px[players] = seats[k].body.x, pz[players++] = seats[k].body.z;
    for (int s = 0; s < SOC_PLACES && players; s++) {
        if (!soc_places[s].people || !soc_active(s)) continue;
        float cx, cz, r = soc_radius(s), best = -1;
        soc_center(s, &cx, &cz);
        for (int k = 0; k < players; k++) {
            float dx = px[k] - cx, dz = pz[k] - cz, d = sqrtf(dx * dx + dz * dz);
            if (d < r + SOC_BODY_NEAR && (best < 0 || d < best)) best = d;
        }
        if (best < 0) continue;
        int at = n++;
        while (at > 0 && near_d[at - 1] > best) {
            near[at] = near[at - 1];
            near_d[at] = near_d[at - 1];
            at--;
        }
        near[at] = s;
        near_d[at] = best;
    }
    /* Each place's people, in order (one pass over everyone, not one for
     * each place near a player: with 32 players, hundreds). */
    static uint16_t by_home[SOC_PEOPLE_MOST];
    static int home_start[SOC_PLACES + 1];
    memset(home_start, 0, sizeof home_start);
    for (int i = 0; i < SOC_PEOPLE_MOST; i++)
        if (people[i].home && people[i].home <= SOC_PLACES) home_start[people[i].home]++;
    for (int s = 0; s < SOC_PLACES; s++) home_start[s + 1] += home_start[s];
    {
        static int fill[SOC_PLACES];
        memcpy(fill, home_start, sizeof fill);
        for (int i = 0; i < SOC_PEOPLE_MOST; i++)
            if (people[i].home && people[i].home <= SOC_PLACES) by_home[fill[people[i].home - 1]++] = (uint16_t)i;
    }
    /* Who is wanted: each place's people in order, a fair share each, the
     * nearest place taking what the others leave. */
    static uint8_t wanted[SOC_PEOPLE_MOST];
    memset(wanted, 0, sizeof wanted);
    int left = most;
    for (int k = 0; k < n && left > 0; k++) {
        int share = left / (n - k) > 4 ? left / (n - k) : 4;
        for (int j = home_start[near[k]]; j < home_start[near[k] + 1] && share > 0 && left > 0; j++)
            wanted[by_home[j]] = 1, share--, left--;
    }
    /* Those with a body who are no longer wanted lose it; the others keep
     * theirs, and the wanted with none get one. */
    int put = 0;
    for (int j = 0; j < survivor_count; j++) {
        Survivor* b = &survivors[j];
        if (b->person) {
            int i = b->person - 1;
            if (i >= SOC_PEOPLE_MOST || !wanted[i] || !people[i].home) continue;
            wanted[i] = 2; /* has one */
        }
        if (put != j) survivors[put] = *b;
        put++;
    }
    survivor_count = put;
    for (int k = 0; k < n; k++)
        for (int j = home_start[near[k]]; j < home_start[near[k] + 1]; j++) {
            int i = by_home[j];
            if (wanted[i] == 1 && people[i].home == near[k] + 1) folk_add(i, near[k]);
        }
}

/* A body of the society, a step on: about its sanctuary by day, near its
 * middle at night; one being talked to stands and faces the player. */
static void folk_step(Survivor* s, float dt, int is_night, uint32_t tick) {
    Creature* c = &s->body;
    int i = s->person - 1;
    if (i < 0 || i >= SOC_PEOPLE_MOST || !people[i].home) return;
    int place = people[i].home - 1;
    /* At night, out of the light, a creature of the night that reaches
     * them takes them (The night, above). */
    if (is_night && night_limit && ((tick + (uint32_t)i) & 7) == 0 && !calm_at(c->x, c->z) && !lamp_near(c->x, c->y + 1, c->z, 6)) {
        const Creature* hunters = night_of(0);
        for (int k = 0; k < MAX_NIGHT; k++) {
            float dx = hunters[k].x - c->x, dz = hunters[k].z - c->z;
            if (!hunters[k].alive || dx * dx + dz * dz > 1.5f * 1.5f || fabsf(hunters[k].y - c->y) > 2) continue;
            spawn_puff(c->x, c->y + 0.9f, c->z, night_color, 12, tick + (uint32_t)i);
            if (soc_places[place].taken_seen < 60000) soc_places[place].taken_seen++; /* in sight: a scream, a struggle */
            soc_take(i);
            c->alive = 0;
            return;
        }
    }
    if (s->talk_hold > 0) {
        s->talk_hold -= dt;
        c->speed = 0;
        c->target_yaw = s->face;
        survivor_step(c, dt);
        return;
    }
    float gx = s->tx - c->x, gz = s->tz - c->z, d = sqrtf(gx * gx + gz * gz);
    if (s->pause > 0 || d < 0.6f) {
        c->speed = 0;
        if ((s->pause -= dt) <= 0) {
            float x, y, z;
            float wx, wz;
            if (!is_night && soc_work_goal(i, &wx, &wz)) s->tx = wx, s->tz = wz; /* a builder, to the house going up (works.c) */
            else if (folk_spot(place, i * 31 + (int)tick, is_night, &x, &y, &z)) s->tx = x, s->tz = z;
            s->pause = d < 0.6f ? 2 + rand01((int)tick, i, 283) * 6 : 0;
            s->stuck = 0;
        }
    } else {
        c->speed = is_night ? 1.4f : 1.2f;
        c->target_yaw = atan2f(gx, -gz);
    }
    int moved = survivor_step(c, dt);
    if (c->speed == 0) c->phase = 0;
    if (c->speed > 0 && !moved && (s->stuck += dt) > 0.8f) { /* in the way: somewhere else */
        s->tx = c->x;
        s->tz = c->z;
        s->pause = 0.5f;
        s->stuck = 0;
    }
}

/* ---- Talk ----------------------------------------------------------------------- */

/* What the survivors say, besides what they need. The way a voice goes (who
 * hears the player, recognizing, words learned and passed on, the voice)
 * is voice.c's; what they live is here, for the society's people and the
 * beacons' groups alike, and all of it is kept in the save:
 * - they hear what is said near them: whoever stands within SOC_HEAR of a
 *   player talking with someone, or helping them, keeps it (SocHeard) and,
 *   the next time that player talks to them, may say it ("I heard you
 *   talking with Rita"); the society's sociable pass it on to their ties in
 *   the account, and everyone forgets it after SOC_HEARD_DAYS;
 * - two of them standing close, with a player near enough to hear, talk
 *   to each other aloud now and then (society_chatter): about what they
 *   lack, how they feel, someone taken, a player who helped, or what they
 *   heard, and the other answers; while they talk, the other picks up a
 *   word (voice_pass_word, voice.c);
 * - what they answer a player who greets them or asks how they are comes
 *   from what they need, their mood, their temperament and what they
 *   remember of that player (society_answer);
 * - each calls the player their own way (SOC_CALLS_*: "the new one" by the
 *   voice of the player's profile, "the newcomer", "the one who came", a
 *   nickname), by their temperament, and those who are not stubborn take
 *   up the way of whoever they hear.
 * The words are the app's (soc_talk_lines, soc_player_calls); Heard.variant
 * says whom a line is about (TALK_ABOUT_SHIFT), how the one speaking calls
 * the player (TALK_CALLS_SHIFT, TALK_NICK_SHIFT) and whether it was said
 * aside (TALK_ASIDE). */
#define SOC_HEAR 10.0f       /* how far from a player talking the others hear it */
#define SOC_HEARD_DAYS 4     /* how long they keep it */
#define SOC_CHAT_HEAR 12.0f  /* how far a player hears two of them talking */
#define SOC_CHAT_CLOSE 4.0f  /* how close two stand to talk */
#define SOC_CHAT_ANSWER 3.0f /* seconds before the other answers */

/* What survivor s keeps of what they heard: a person's in their record, a
 * beacon group's by its place in the group; NULL for nobody's (Caio, over
 * there). */
static SocHeard* soc_heard_rec(const Survivor* s) {
    if (s == &caio_there) return NULL;
    if (s->person) return s->person <= SOC_PEOPLE_MOST && people[s->person - 1].home ? &people[s->person - 1].heard : NULL;
    if (s->beacon < 0 || s->beacon >= BEACONS || s->slot < 0 || s->slot >= SOC_GROUP_EACH) return NULL;
    return &soc_group_heard[s->beacon * SOC_GROUP_EACH + s->slot];
}

/* How sociable and how stubborn survivor s is, 0..15: a person by their
 * traits, anyone else by their temperament (surv_temper_*: talkative,
 * grumpy, joking, shy, practical). */
static int soc_sociable(const Survivor* s) {
    static const uint8_t by_temper[DRAWN_TEMPERS] = {13, 3, 10, 2, 7};
    if (s->person && s->person <= SOC_PEOPLE_MOST) return people[s->person - 1].trait[TRAIT_SOCIABLE];
    return by_temper[s->temper % DRAWN_TEMPERS];
}
static int soc_stubborn(const Survivor* s) {
    static const uint8_t by_temper[DRAWN_TEMPERS] = {4, 14, 6, 9, 11};
    if (s->person && s->person <= SOC_PEOPLE_MOST) return people[s->person - 1].trait[TRAIT_STUBBORN];
    return by_temper[s->temper % DRAWN_TEMPERS];
}

/* Where survivor s lives, to know who stands with whom: their sanctuary. */
static int soc_home_of(const Survivor* s) {
    if (s->person && s->person <= SOC_PEOPLE_MOST) return people[s->person - 1].home;
    return 10000 + s->beacon;
}

/* Who a survivor is, for someone who heard them talk with a player: 1 + a
 * person of the society, or SOC_HEARD_CAST with whom the app names. */
static int soc_heard_code(const Survivor* s) {
    if (s->person) return s->person;
    return (int)(SOC_HEARD_CAST | (unsigned)(s->who < CAST_COUNT ? s->who : CAST_COUNT + s->name % DRAWN_NAMES));
}

static int soc_heard_fits(int code) {
    if (code & SOC_HEARD_CAST) return (code & ~SOC_HEARD_CAST) < CAST_COUNT + DRAWN_NAMES;
    return code >= 0 && code <= SOC_PEOPLE_MOST;
}

/* Who a line is about, as Heard.variant says it (1 + a cast member, 1 +
 * CAST_COUNT + a drawn name), from a soc_heard_code; 0 if they are gone. */
static int soc_about(int code) {
    if (!code || !soc_heard_fits(code)) return 0;
    if (code & SOC_HEARD_CAST) return (code & ~SOC_HEARD_CAST) + 1;
    const Person* p = &people[code - 1];
    return p->home ? CAST_COUNT + p->name % DRAWN_NAMES + 1 : 0;
}
static int soc_about_of(const Survivor* s) { return soc_about(soc_heard_code(s)); }

/* A player, as a survivor remembers them (0: whoever plays alone). */
static uint32_t soc_player_tag(uint64_t id) { return (uint32_t)(id ^ id >> 32); }

/* Whether what they heard is still kept. */
static int soc_heard_fresh(const SocHeard* h) { return h->of && h->day && (int)day_count + 1 - h->day < SOC_HEARD_DAYS; }

/* What was heard, passed from one who knows it to one who does not yet
 * (told: they did not see it). */
static int soc_heard_tell(SocHeard* to, const SocHeard* from) {
    if (soc_heard_fresh(to) && to->day >= from->day) return 0; /* they know something as new */
    to->of = from->of;
    to->what = (uint8_t)(from->what | HEARD_TOLD);
    to->day = from->day;
    to->by = from->by;
    return 1;
}

/* How survivor s calls the player (SocHeard.calls: a SOC_CALLS_* way and a
 * nickname): chosen once, by temperament, then theirs. */
static int soc_calls_pick(int temper, uint32_t salt) {
    static const uint8_t by_temper[DRAWN_TEMPERS] = {SOC_CALLS_NEW, SOC_CALLS_CAME, SOC_CALLS_NICK, SOC_CALLS_PERSON, SOC_CALLS_CAME};
    uint32_t h = hash3(world_seed, (int)salt, 351);
    int way = h % 4 == 0 ? 1 + (int)(h / 4 % 4) : by_temper[temper % DRAWN_TEMPERS]; /* not everyone like their kind */
    return way << 4 | (int)(h / 16 % SOC_NICKS);
}
static int soc_calls_of(const Survivor* s) {
    uint32_t salt = s->person && s->person <= SOC_PEOPLE_MOST ? 7919u + people[s->person - 1].serial : (uint32_t)(s->beacon * 8 + s->slot);
    int temper = s->person && s->person <= SOC_PEOPLE_MOST ? people[s->person - 1].temper : s->temper;
    SocHeard* h = soc_heard_rec(s);
    if (!h) return soc_calls_pick(temper, salt);
    if (!(h->calls >> 4) || (h->calls >> 4) > SOC_CALLS_NICK || (h->calls & 15) >= SOC_NICKS) h->calls = (uint8_t)soc_calls_pick(temper, salt);
    return h->calls;
}

/* Survivor l heard survivor s talk of the player: unless stubborn, they
 * may take up the way s calls them. */
static void soc_calls_follow(const Survivor* l, const Survivor* s) {
    SocHeard* h = soc_heard_rec(l);
    int calls = soc_calls_of(s);
    if (!h || soc_stubborn(l) >= 8) return;
    soc_calls_of(l);
    if ((int)(hash3(world_seed, soc_heard_code(l) * 3 + 352, (int)day_count) % 16) >= soc_stubborn(l) + 4) h->calls = (uint8_t)calls;
}

/* Survivor i just spoke with the player me (helped: was helped by them):
 * whoever stands near hears it. Help heard is not taken back by talk heard
 * later. */
static void society_overheard(int i, int helped) {
    if (away || !at_home || i < 0 || i >= survivor_count) return;
    int code = soc_heard_code(&survivors[i]);
    uint32_t by = soc_player_tag(me->id);
    for (int j = 0; j < survivor_count; j++) {
        const Survivor* w = &survivors[j];
        SocHeard* h = soc_heard_rec(w);
        float dx = w->body.x - me->body.x, dz = w->body.z - me->body.z;
        if (j == i || !h || w->arriving || dx * dx + dz * dz > SOC_HEAR * SOC_HEAR || soc_heard_code(w) == code) continue;
        if (!helped && soc_heard_fresh(h) && h->of == code && h->by == by && (h->what & HEARD_HELP) && !(h->what & HEARD_TOLD)) continue;
        h->of = (uint16_t)code;
        h->what = (uint8_t)(helped ? HEARD_HELP : HEARD_TALK);
        h->day = (uint16_t)(day_count + 1);
        h->by = by;
    }
}

/* What survivor i says of what they heard the player [by] do, if they have
 * it and are the kind to say it (the sociable, more often): the TALK_*
 * kind, with whom it was about for the line (talk_about); -1 if nothing.
 * Said once: then it is only theirs to pass on. */
static int society_gossip(int i, uint64_t by) {
    if (i < 0 || i >= survivor_count) return -1;
    const Survivor* s = &survivors[i];
    SocHeard* h = soc_heard_rec(s);
    if (!h || !soc_heard_fresh(h) || h->by != soc_player_tag(by)) return -1;
    int about = soc_about(h->of), told = h->what & HEARD_TOLD, help = h->what & HEARD_HELP;
    int says = (int)(hash3(world_seed, soc_heard_code(s) * 13 + 341, h->day) % 16) < soc_sociable(s) + 6;
    h->by = ~h->by; /* not to that player again */
    if (!about || !says) return -1;
    talk_about = about;
    return told ? (help ? TALK_GOSSIP_TOLD_HELP : TALK_GOSSIP_TOLD) : (help ? TALK_GOSSIP_HELP : TALK_GOSSIP);
}

/* Whether person i remembers being helped by the player [by]: their own
 * memory of it lately, or the player their sanctuary would elect. */
static int soc_likes_player(const Person* p, uint64_t by) {
    for (int k = 0; k < 4; k++)
        if (p->memory[k] == MEM_HELPED) return 1;
    const SocPlace* pl = &soc_places[p->home - 1];
    return pl->friend_helps > 0 && ((uint64_t)pl->friend_hi << 32 | pl->friend_lo) == by;
}

/* What survivor i answers the player [by] who greets them (TALK_HELLO) or
 * asks how they are (TALK_HOW): by what they need, their mood, what they
 * remember of that player and, the words, their temperament (each
 * temperament's own "how" in surv_temper_*). Any other kind is answered
 * as it is. */
static int society_answer(int i, int kind, uint64_t by) {
    if (i < 0 || i >= survivor_count || (kind != TALK_HELLO && kind != TALK_HOW)) return kind;
    const Survivor* s = &survivors[i];
    int p_i = s->person - 1, every_third = s->talks % 3 == 2;
    if (p_i < 0 || p_i >= SOC_PEOPLE_MOST || !people[p_i].home || people[p_i].home > SOC_PLACES)
        return !s->person && every_third && was_helped(s) ? TALK_REMEMBER : kind; /* what the player did for them */
    const Person* p = &people[p_i];
    int likes = soc_likes_player(p, by);
    if (kind == TALK_HELLO) {
        if (likes && p->faith >= 120) return TALK_HELLO_FRIEND;
        if (p->faith < 100 || p->mood < 60 || p->memory[0] == MEM_LOST) return TALK_HELLO_COLD;
        return likes && every_third ? TALK_REMEMBER : kind;
    }
    if (p->sick) return TALK_HOW_SICK;
    int need = society_need(p_i);
    if (need) return talk_of_need(need); /* what they lack, as one asks for it */
    if (soc_craft_cold(p_i)) return TALK_CRAFT_HEAT; /* their craft, and a fire too cold for it */
    if (p->memory[0] == MEM_LOST && soc_taken_talk(p->home - 1) >= 0) return soc_taken_talk(p->home - 1); /* someone of theirs taken */
    if (soc_fire_talk(p->home - 1, 0) >= 0) return TALK_FIRE_OUT; /* their village's fire, out */
    if (likes && every_third) return TALK_REMEMBER;
    if (p->mood < 90) return TALK_HOW_BAD;
    if (p->mood > 185) return TALK_HOW_GOOD;
    return kind;
}

/* The sociable pass what they heard on to someone of theirs in the same
 * sanctuary who does not know it yet, and with it how they call the
 * player; what is old is forgotten. The beacons' groups forget too. */
static void soc_gossip_pass(int s, int hours) {
    if (s == 0)
        for (int k = 0; k < BEACONS * SOC_GROUP_EACH; k++)
            if (soc_group_heard[k].of && !soc_heard_fresh(&soc_group_heard[k])) soc_group_heard[k].of = 0, soc_group_heard[k].what = 0;
    for (int i = 0; i < SOC_PEOPLE_MOST; i++) {
        Person* p = &people[i];
        if (p->home != s + 1 || !p->heard.of) continue;
        if (!soc_heard_fresh(&p->heard)) {
            p->heard.of = 0, p->heard.what = 0;
            continue;
        }
        if (!soc_chance(i, hours, 60 + 30 * p->trait[TRAIT_SOCIABLE], 342)) continue;
        int k = (int)(hash3(world_seed, i * 5 + 343, soc_hour_now()) % 4), o = p->tie[k] - 1;
        if (o < 0 || o >= SOC_PEOPLE_MOST || p->trust[k] < 0) continue;
        Person* q = &people[o];
        if (q->home != s + 1 || o + 1 == p->heard.of) continue;
        if (soc_heard_tell(&q->heard, &p->heard) && q->trait[TRAIT_STUBBORN] < 8 && p->heard.calls)
            q->heard.calls = p->heard.calls; /* and the way they call the player */
    }
}

/* Survivor si says [kind] aloud to another (about: the one the line
 * names), for the players near enough to hear it who are not talking with
 * someone. Returns how many heard it. */
static int soc_chat_say(int si, int kind, int about) {
    Seat* was = me;
    int heard = 0;
    const Creature* c = &survivors[si].body;
    for (int k = 0; k < MAX_PLAYERS; k++) {
        Seat* t = &seats[k];
        if (!seat_here(t)) continue;
        float dx = t->body.x - c->x, dz = t->body.z - c->z;
        if (dx * dx + dz * dz > SOC_CHAT_HEAR * SOC_CHAT_HEAR) continue;
        if (soc_quiet[k] < SOC_CHAT_QUIET) continue; /* talking with someone: not interrupted */
        me = t;
        talk_about = about;
        talk_aside = 1;
        say(si, kind);
        heard++;
    }
    me = was;
    talk_about = talk_aside = 0;
    if (heard) survivors[si].talks++;
    return heard;
}

/* What survivor a says to survivor b, by how they are. */
static int soc_chat_topic(const Survivor* a, const Survivor* b, int* about) {
    const SocHeard* h = soc_heard_rec(a);
    *about = 0;
    if (h && soc_heard_fresh(h) && h->of != soc_heard_code(b) && (*about = soc_about(h->of)) != 0) return TALK_CHAT_GOSSIP;
    if (!a->person || a->person > SOC_PEOPLE_MOST) return TALK_CHAT; /* the beacons' groups: the game's lines of the day */
    const Person* p = &people[a->person - 1];
    if (p->sick) return TALK_CHAT_SICK;
    if (soc_places[p->home - 1].taken) return soc_taken_talk(p->home - 1) >= 0 ? soc_taken_talk(p->home - 1) : TALK_CHAT_TAKEN;
    if (p->hungry >= 12) return TALK_CHAT_HUNGRY;
    if (p->cold >= 6) return TALK_CHAT_COLD;
    for (int k = 0; k < 4; k++)
        if (p->memory[k] == MEM_HELPED) return TALK_CHAT_PLAYER;
    if (soc_fire_talk(p->home - 1, 0) >= 0) return soc_fire_talk(p->home - 1, 0); /* their fire is out */
    if (p->mood < 90) return TALK_CHAT_SAD;
    if (p->mood > 185) return TALK_CHAT_GLAD;
    if (soc_fire_talk(p->home - 1, hash3(world_seed, a->talks, 382) % 3 == 0) >= 0) return TALK_FIRE_LIT; /* what it is for */
    return TALK_CHAT;
}

/* The survivor who answers: still there, with the same body. */
static int soc_body_by(int code) {
    for (int j = 0; j < survivor_count; j++)
        if (soc_heard_code(&survivors[j]) == code && soc_heard_rec(&survivors[j])) return j;
    return -1;
}

static int voice_pass_word(int k, int j); /* voice.c: the words they know, passed on while they talk */

/* Once a step in the world: two near each other and near a player talk
 * now and then, the other answering a moment later. */
static void society_chatter(float dt, uint32_t tick) {
    if (away || !at_home) return;
    for (int k = 0; k < MAX_PLAYERS; k++) { /* how long since someone last spoke to each player, not aside */
        if (seats[k].heard_count != soc_seen_heard[k]) {
            soc_seen_heard[k] = seats[k].heard_count;
            if (!(seats[k].heard.variant & TALK_ASIDE)) soc_quiet[k] = 0;
        }
        if (soc_quiet[k] < SOC_CHAT_QUIET) soc_quiet[k] += dt;
    }
    if (soc_answer_due.speaker && (soc_answer_due.in -= dt) <= 0) {
        int b = soc_body_by(soc_answer_due.listener), a = soc_body_by(soc_answer_due.speaker);
        if (b >= 0 && a >= 0) {
            int was = soc_answer_due.kind;
            int kind = was == TALK_CHAT_GOSSIP ? TALK_CHAT_WOW
                     : was == TALK_CHAT || was == TALK_CHAT_PLAYER || was == TALK_CHAT_GLAD || was == TALK_FIRE_LIT ? TALK_REPLY
                     : was == TALK_TAKEN_MIST || was == TALK_TAKEN_MONSTERS ? TALK_CHAT_TAKEN
                                                                                            : TALK_CHAT_COMFORT;
            soc_chat_say(b, kind, soc_about_of(&survivors[a]));
        }
        soc_answer_due.speaker = 0;
    }
    if ((soc_chat_wait -= dt) > 0 || soc_answer_due.speaker) return;
    soc_chat_wait = SOC_CHAT_EVERY * (0.5f + rand01((int)tick, 0, 344));
    int n = survivor_count, from = n ? (int)(tick % (uint32_t)n) : 0;
    for (int t = 0; t < n; t++) {
        int a = (from + t) % n;
        Survivor* sa = &survivors[a];
        if (!soc_heard_rec(sa) || sa->arriving || sa->talk_hold > 0 || sa->body.speed > 0) continue;
        const Seat* near = nearest_seat(sa->body.x, sa->body.z);
        float px = near->body.x - sa->body.x, pz = near->body.z - sa->body.z;
        if (!seat_here(near) || px * px + pz * pz > SOC_CHAT_HEAR * SOC_CHAT_HEAR) continue;
        for (int b = 0; b < n; b++) {
            Survivor* sb = &survivors[b];
            float dx = sb->body.x - sa->body.x, dz = sb->body.z - sa->body.z;
            if (b == a || !soc_heard_rec(sb) || sb->arriving || soc_home_of(sb) != soc_home_of(sa) || sb->talk_hold > 0 ||
                dx * dx + dz * dz > SOC_CHAT_CLOSE * SOC_CHAT_CLOSE)
                continue;
            int about, kind = soc_chat_topic(sa, sb, &about);
            if (kind != TALK_CHAT_GOSSIP) about = soc_about_of(sb); /* the line names the one spoken to */
            sa->face = atan2f(dx, -dz);
            sb->face = atan2f(-dx, dz);
            sa->talk_hold = sb->talk_hold = SOC_CHAT_ANSWER + 3;
            sb->pause = sa->pause = SOC_CHAT_ANSWER + 3;
            if (!soc_chat_say(a, kind, about)) return;
            SocHeard *ha = soc_heard_rec(sa), *hb = soc_heard_rec(sb);
            if (kind == TALK_CHAT_GOSSIP) soc_heard_tell(hb, ha); /* and now the other knows it too */
            soc_calls_follow(sb, sa);
            voice_pass_word(a, b);
            soc_answer_due.speaker = soc_heard_code(sa), soc_answer_due.listener = soc_heard_code(sb), soc_answer_due.kind = kind;
            soc_answer_due.in = SOC_CHAT_ANSWER;
            return;
        }
    }
}

/* ---- Crafts ------------------------------------------------------------------------ */

/* A glassmaker, a smith, a cook: each works by what the world's laws say
 * their craft needs (materials.c, laws.c), not by a recipe. Glass is worked
 * at the heat that melts it; iron is forged hot (at six tenths of the heat
 * that melts it, as smiths forge); food is cooked where water boils. A
 * sanctuary has the heat of the hottest thing the laws keep near it (a
 * fire, an oven, what they heat), or its campfire's when no player is near
 * and the laws keep nothing there. One who knows a craft (a few come
 * knowing it; the others learn it from one of theirs, slowly) takes it up
 * only where it is hot enough; elsewhere they say so. What a craft makes:
 * the glassmakers' glass, of the stock's stone and wood, goes into the
 * sanctuary's windows and Lamp-posts; a cook, a glassmaker or a smith trades
 * with a player what their craft makes for what it takes. */

/* The degrees craft [job] needs, from what the laws know of what it works. */
static float soc_craft_heat(int job) {
    if (job == JOB_GLASS) return matters[thing_matter[GLASS]].melt;
    if (job == JOB_SMITH) return 0.6f * matters[thing_matter[METAL]].melt;
    if (job == JOB_COOK) return substances[S_WATER].boil;
    return 0;
}

/* The heat place s has: the hottest thing the laws keep within it, or its
 * campfire's (a beacon's) when they keep nothing hotter. */
static float soc_place_heat(int s) {
    float cx, cz, r = soc_radius(s), hottest = 0;
    soc_center(s, &cx, &cz);
    if (s < BEACONS && fire_y[s] >= 0) hottest = laws_source(CAMPFIRE);
    const Heat* h = &heat_in[0];
    for (int k = 0; h->hot && k < h->count; k++) {
        float dx = h->hot[k].x + 0.5f - cx, dz = h->hot[k].z + 0.5f - cz;
        if (dx * dx + dz * dz <= r * r && h->hot[k].t > hottest) hottest = h->hot[k].t;
    }
    return hottest;
}

static int soc_knows_craft(const void* person, int job) {
    const Person* p = person;
    return job >= JOB_COOK && job < SOC_JOBS && p->skill[job] >= SOC_CRAFT_KNOWN;
}

/* Whether craft [job] can be worked in place s: someone of it knows it, and
 * it is hot enough (the cook's is any fire; anyone may cook). */
static int soc_craft_works(int s, int job) {
    if (soc_place_heat(s) < soc_craft_heat(job)) return 0;
    if (job == JOB_COOK) return 1;
    for (int i = 0; i < SOC_PEOPLE_MOST; i++)
        if (people[i].home == s + 1 && soc_knows_craft(&people[i], job)) return 1;
    return 0;
}

/* The account's hours for place s's crafts: whoever has one of theirs who
 * knows a craft, a tie they trust, and a knack for it, learns it slowly. */
static void soc_crafts_learn(int s, int hours) {
    for (int i = 0; i < SOC_PEOPLE_MOST; i++) {
        Person* p = &people[i];
        if (p->home != s + 1 || (p->flags & PERSON_CHILD)) continue;
        for (int j = JOB_GLASS; j <= JOB_SMITH; j++) {
            if (soc_knows_craft(p, j) || p->affinity[j] < 8) continue;
            int master = 0;
            for (int k = 0; k < 4 && !master; k++) {
                int o = p->tie[k] - 1;
                master = o >= 0 && o < SOC_PEOPLE_MOST && people[o].home == s + 1 && p->trust[k] >= 0 && soc_knows_craft(&people[o], j);
            }
            if (!master) continue;
            int sk = p->skill[j] + (hours * (1 + p->affinity[j]) + 47) / 48;
            p->skill[j] = (uint8_t)(sk > 255 ? 255 : sk);
            if (soc_knows_craft(p, j)) soc_remember(p, MEM_LEARNED);
        }
    }
}

/* What person i's craft trades with a player, when they work it now:
 * cooked meat for raw and wood for the fire; glass for sand and wood; a
 * saw for metal and coal. Returns 0 if none. */
static int society_craft_deal(int i, Deal* d) {
    if (i < 0 || i >= SOC_PEOPLE_MOST || !people[i].home || people[i].home > SOC_PLACES) return 0;
    const Person* p = &people[i];
    int s = p->home - 1;
    if (p->job == JOB_COOK && soc_craft_works(s, JOB_COOK)) *d = (Deal){RAW_MEAT, 2, WOOD, 1, COOKED_MEAT, 2};
    else if (p->job == JOB_GLASS && soc_craft_works(s, JOB_GLASS)) *d = (Deal){SAND, 2, WOOD, 1, GLASS, 2};
    else if (p->job == JOB_SMITH && soc_craft_works(s, JOB_SMITH)) *d = (Deal){METAL, 1, COAL, 2, SAW, 1};
    else return 0;
    return 1;
}

/* The crafts the player [by] was taught, a bit each (1 << job): what a
 * screen of theirs shows as instructions in their notebook. */
/* A player as what they were taught remembers them: whoever plays alone
 * (id 0) has a tag all the same. */
static uint32_t soc_teach_tag(uint64_t by) {
    uint32_t tag = soc_player_tag(by);
    return tag ? tag : 1;
}

static uint32_t society_taught(uint64_t by) {
    uint32_t tag = soc_teach_tag(by);
    for (int k = 0; k < SOC_TAUGHT_MOST; k++)
        if (soc_taught[k].player == tag) return soc_taught[k].crafts;
    return 0;
}

/* Who taught the player [by] the craft [job]: 1 + their name (DRAWN_NAMES),
 * with their village's name in [village] (LAND_NAME bytes; empty when their
 * sanctuary has none). As it was kept when they taught; for what was taught
 * before that was kept, whoever living now has that player in dealt_by and
 * the craft in taught. 0 when no one is known. */
static int society_teacher(uint64_t by, int job, char* village) {
    village[0] = 0;
    if (job < JOB_COOK || job > JOB_SMITH) return 0;
    uint32_t tag = soc_teach_tag(by);
    int bit = 1 << (job - JOB_COOK);
    for (int k = 0; k < SOC_TAUGHT_MOST; k++) { /* as it was kept when they taught */
        const SocTaught* t = &soc_taught[k];
        if (t->player != tag || !t->teacher[job - JOB_COOK]) continue;
        int s = t->teacher_place[job - JOB_COOK] - 1, v = s >= 0 && s < SOC_PLACES ? soc_places[s].village : 0;
        if (v > 0 && v <= LAND_INSTS && land_insts[v - 1].used) snprintf(village, LAND_NAME, "%s", land_insts[v - 1].name);
        return t->teacher[job - JOB_COOK];
    }
    for (int i = 0; i < SOC_PEOPLE_MOST; i++) {
        const Person* p = &people[i];
        if (!p->home || p->dealt_by != tag || !(p->taught & bit)) continue;
        int v = p->home <= SOC_PLACES ? soc_places[p->home - 1].village : 0;
        if (v > 0 && v <= LAND_INSTS && land_insts[v - 1].used) snprintf(village, LAND_NAME, "%s", land_insts[v - 1].name);
        return 1 + p->name % DRAWN_NAMES;
    }
    return 0;
}

/* What the players were taught, as the society's section keeps it after
 * the works: the size of its head and of a record, how many, then each of
 * those taught something (out NULL: only the size). */
static size_t soc_taught_encode(uint8_t* out, const int16_t* index) {
    uint32_t head[3] = {sizeof head, sizeof(SocTaught), 0};
    for (int k = 0; k < SOC_TAUGHT_MOST; k++) head[2] += soc_taught[k].player != 0;
    size_t size = sizeof head + head[2] * sizeof(SocTaught);
    if (!out) return size;
    memcpy(out, head, sizeof head);
    uint8_t* o = out + sizeof head;
    for (int k = 0; k < SOC_TAUGHT_MOST; k++) {
        if (!soc_taught[k].player) continue;
        SocTaught t = soc_taught[k];
        for (int c = 0; c < 3; c++) { /* the sanctuary as the record of the place written */
            int at = t.teacher_place[c] - 1;
            t.teacher_place[c] = at >= 0 && at < SOC_PLACES && index[at] >= 0 ? (uint16_t)(index[at] + 1) : 0;
        }
        memcpy(o, &t, sizeof t);
        o += sizeof t;
    }
    return size;
}

/* And back: [where] gives each place record's place (-1: gone), out of
 * [places]. A record shorter than this game's (the first, of 8 bytes)
 * reads the rest as 0: the teacher not kept. */
static void soc_taught_decode(const uint8_t* data, size_t size, const int16_t* where, uint32_t places) {
    memset(soc_taught, 0, sizeof soc_taught); /* before: none */
    uint32_t head[3];
    if (!data || size < sizeof head) return;
    memcpy(head, data, sizeof head);
    if (head[0] < sizeof head || head[0] > size || head[1] < 8 || head[1] > 64 || head[2] > (size - head[0]) / head[1]) return;
    for (uint32_t k = 0, n = 0; k < head[2] && n < SOC_TAUGHT_MOST; k++) {
        SocTaught t;
        memset(&t, 0, sizeof t);
        memcpy(&t, data + head[0] + k * head[1], head[1] < sizeof t ? head[1] : sizeof t);
        if (!t.player) continue;
        t.crafts &= 0xffu;
        for (int c = 0; c < 3; c++) {
            if (t.teacher[c] > DRAWN_NAMES) t.teacher[c] = 0;
            int at = t.teacher_place[c] - 1;
            t.teacher_place[c] = at >= 0 && (uint32_t)at < places && where[at] >= 0 ? (uint16_t)(where[at] + 1) : 0;
        }
        soc_taught[n++] = t;
    }
}

/* The player [by] was taught [job] by person i: kept with who it was. */
static void soc_taught_add(uint64_t by, int job, int i) {
    uint32_t tag = soc_teach_tag(by);
    int at = -1;
    for (int k = 0; k < SOC_TAUGHT_MOST && at < 0; k++)
        if (soc_taught[k].player == tag) at = k;
    for (int k = 0; k < SOC_TAUGHT_MOST && at < 0; k++)
        if (!soc_taught[k].player) at = k, soc_taught[k] = (SocTaught){.player = tag};
    if (at < 0) return; /* no room: the oldest stay */
    SocTaught* t = &soc_taught[at];
    t->crafts |= 1u << job;
    t->teacher[job - JOB_COOK] = (uint16_t)(1 + people[i].name % DRAWN_NAMES);
    t->teacher_place[job - JOB_COOK] = people[i].home;
}

/* Person i just traded what their craft makes with the player [by]: after
 * SOC_TEACH_DEALS trades with the same player in a row, they teach them
 * how it is done (once). Returns the TALK_* line that teaches, or -1. */
static int society_craft_dealt(int i, uint64_t by) {
    if (i < 0 || i >= SOC_PEOPLE_MOST || !people[i].home) return -1;
    Person* p = &people[i];
    int job = p->job;
    if (job != JOB_COOK && job != JOB_GLASS && job != JOB_SMITH) return -1;
    uint32_t tag = soc_teach_tag(by);
    if (p->dealt_by != tag) p->dealt_by = tag, p->dealt = 0, p->taught = 0; /* another player: from the start */
    if (p->dealt < 255) p->dealt++;
    int bit = 1 << (job - JOB_COOK);
    if (p->dealt < SOC_TEACH_DEALS || (p->taught & bit)) return -1;
    p->taught |= (uint8_t)bit;
    soc_taught_add(by, job, i);
    printf("blocks: a resident taught a player their craft (%d)\n", job);
    return job == JOB_COOK ? TALK_TEACH_COOK : job == JOB_GLASS ? TALK_TEACH_GLASS : TALK_TEACH_SMITH;
}

/* A craft person i knows and their place is not hot enough for, or 0. */
static int soc_craft_cold(int i) {
    const Person* p = &people[i];
    for (int j = JOB_GLASS; j <= JOB_SMITH; j++)
        if (soc_knows_craft(p, j) && soc_place_heat(p->home - 1) < soc_craft_heat(j)) return j;
    return 0;
}

/* ---- Expansion ------------------------------------------------------------------- */

/* A sanctuary whose land is nearly full puts a Lamp-post of its own,
 * once one of its people knows how
 * (Learning: seen being put, from the others, from books, or found by the
 * curious once the Altamar's memo, NOTE_WARDS, was found: what one learns,
 * the others learn to do), its stock pays for it, it was not told not to (no_expand), and not
 * more than one a day. It goes just past its edge, towards the most
 * habitable land nobody else holds, and a few of its people go to live
 * there. Nothing else limits how far they go: the cost, the land they must
 * fill first, and other people's claims. */
static int soc_knows_lampposts(int s) {
    int way = palette_index(LAMPPOST);
    for (int i = 0; i < SOC_PEOPLE_MOST; i++)
        if (people[i].home == s + 1 && way_knows(people[i].knows, way)) return 1;
    return 0;
}

/* Habitable columns within r of x, z, as far as they are counted. */
static int soc_land_round(float x, float z, float r) {
    int n = 0, most = world_chunks * (CHUNK / SOC_CELL) - 1;
    for (int a = (int)floorf((x - r) / SOC_CELL); a <= (int)floorf((x + r) / SOC_CELL); a++)
        for (int b = (int)floorf((z - r) / SOC_CELL); b <= (int)floorf((z + r) / SOC_CELL); b++) {
            if (a < 0 || b < 0 || a > most || b > most) continue;
            float dx = (a + 0.5f) * SOC_CELL - x, dz = (b + 0.5f) * SOC_CELL - z;
            if (dx * dx + dz * dz >= r * r) continue;
            int ci = a * SOC_CELL / CHUNK, cj = b * SOC_CELL / CHUNK;
            if (!soc_known[ci][cj]) { soc_wanted[ci][cj] = 1; continue; }
            n += soc_cell[a][b];
        }
    return n;
}

static void society_expand(int s) {
    SocPlace* pl = &soc_places[s];
    int today = (int)day_count + 1;
    if (pl->no_expand || pl->room == 0 || pl->people * 10 < pl->room * 9 || pl->people < SOC_LAMP_FOUNDERS * 2 ||
        pl->planted == (uint16_t)today || !soc_knows_lampposts(s))
        return;
    /* What a Lamp-post costs: wood and stone, or, with glass of its own
     * glassmakers, the glass it is made of and half the wood. */
    int by_glass = pl->glass >= SOC_LAMP_GLASS && pl->stock[GOOD_WOOD] >= SOC_LAMP_WOOD / 2;
    if (!by_glass && (pl->stock[GOOD_WOOD] < SOC_LAMP_WOOD || pl->stock[GOOD_STONE] < SOC_LAMP_STONE)) return;
    float cx, cz, r = soc_radius(s), reach = ward_radii[0];
    soc_center(s, &cx, &cz);
    int best = -1, best_x = 0, best_z = 0;
    for (int d = 0; d < 8; d++) {
        float a = (d + rand01(world_seed, s, 290)) * 0.7853982f;
        int x = (int)floorf(cx + cosf(a) * (r + reach * 0.6f)), z = (int)floorf(cz + sinf(a) * (r + reach * 0.6f));
        if (x < 8 || z < 8 || x >= WX - 8 || z >= WZ - 8) continue;
        if (sanctuary_at(x + 0.5f, z + 0.5f) > 0) continue; /* another's already */
        int claim = land_claim_count > 0 ? land_claim_at(x, z) : -1;
        if (claim >= 0 && !soc_land_ours(claim)) continue; /* someone else's land */
        int land = soc_land_round(x + 0.5f, z + 0.5f, reach);
        if (land >= SOC_LAMP_LAND && land > best) best = land, best_x = x, best_z = z;
    }
    if (best < 0) return;
    int y = ground_top(best_x, best_z) + 1, g = block_at(best_x, y - 1, best_z);
    if (y <= WATER_LEVEL || y >= WY - 2 || block_at(best_x, y, best_z) != AIR || g == WATER || !block_may_change(best_x, y, best_z)) return;
    set_block(best_x, y, best_z, LAMPPOST);
    int i = lamppost_at(best_x, y, best_z);
    if (i < 0) { /* no room for another: it stays a lamp, and nothing is paid */
        set_block(best_x, y, best_z, AIR);
        return;
    }
    if (by_glass) {
        pl->glass -= SOC_LAMP_GLASS;
        pl->stock[GOOD_WOOD] -= SOC_LAMP_WOOD / 2;
    } else {
        pl->stock[GOOD_WOOD] -= SOC_LAMP_WOOD;
        pl->stock[GOOD_STONE] -= SOC_LAMP_STONE;
    }
    pl->planted = (uint16_t)today;
    int o = BEACONS + i, moved = 0;
    soc_places[o].hour = soc_hour_now();
    /* The bravest and most curious go first. */
    for (int want = 15; want >= 0 && moved < SOC_LAMP_FOUNDERS; want--)
        for (int k = 0; k < SOC_PEOPLE_MOST && moved < SOC_LAMP_FOUNDERS; k++) {
            Person* p = &people[k];
            if (p->home != s + 1 || (p->flags & PERSON_CHILD) || (p->trait[TRAIT_BRAVE] + p->trait[TRAIT_CURIOUS]) / 2 != want) continue;
            p->home = (uint16_t)(o + 1);
            p->job = JOB_NONE;
            soc_remember(p, MEM_MOVED);
            moved++;
        }
    soc_places[o].stock[GOOD_FOOD] = moved * 300; /* what they took with them */
    pl->stock[GOOD_FOOD] -= pl->stock[GOOD_FOOD] < moved * 300 ? pl->stock[GOOD_FOOD] : moved * 300;
    soc_recount(s);
    soc_recount(o);
    printf("blocks: the people of sanctuary %d put a Lamp-post at %d %d %d (%d went to live there)\n", s, best_x, y, best_z, moved);
}

/* ---- Learning ---------------------------------------------------------------------- */

/* How they learn: what works is passed
 * on without anyone knowing why. A way is something made (its palette
 * place: a bit in Person.knows). They learn one
 * - seeing a player or someone else make it near them (society_saw),
 *   about one time in three;
 * - from the others of their sanctuary, now and then, the more sociable
 *   the sooner;
 * - from its books (SocPlace.library), the more patient the sooner;
 * - trying: the curious few (PERSON_CURIOUS) find, after days of it, a way
 *   nobody in the world knows yet, of those the world may know (a recipe
 *   with no note, or whose note was found).
 * The curious who know enough write it down: their ways go in the books.
 * Everything comes from the seed, the person and the hour: the same twice. */
#define SOC_BOOK_WAYS 4 /* a curious person who knows this many writes a book */

/* Whether a chance of [per_day] in a thousand comes up over [hours], for person i. */
static int soc_chance(int i, int hours, int per_day, int salt) {
    int64_t odds = (int64_t)per_day * hours / 24;
    return (int64_t)(hash3(world_seed, i * 7 + salt, soc_hour_now()) % 1000) < odds;
}

/* The first way set in [from] and not in [knows], from a place drawn for i (-1: none). */
static int soc_way_to_learn(const uint32_t* from, const uint32_t* knows, int i, int salt) {
    int start = (int)(hash3(world_seed, i, salt + soc_hour_now()) % 64);
    for (int k = 0; k < 64; k++) {
        int w = (start + k) % 64;
        if (way_knows(from, w) && !way_knows(knows, w)) return w;
    }
    return -1;
}

static void soc_learned(Person* p, int way) {
    way_teach(p->knows, way);
    soc_remember(p, MEM_LEARNED);
}

static void society_learn(int s, int hours) {
    SocPlace* pl = &soc_places[s];
    uint32_t here[2] = {0, 0}, world[2] = {0, 0}, open[2] = {0, 0};
    for (int i = 0; i < SOC_PEOPLE_MOST; i++) {
        if (!people[i].home) continue;
        world[0] |= people[i].knows[0], world[1] |= people[i].knows[1];
        if (people[i].home == s + 1) here[0] |= people[i].knows[0], here[1] |= people[i].knows[1];
    }
    /* What may be found by trying: recipes of no note, or of a note someone found. */
    int count;
    const UiRecipe* r = recipes_known(&count);
    for (int k = 0; k < count; k++)
        if (r[k].output >= 0 && (r[k].note < 0 || (goal_flags & (1u << (NOTE_SHIFT + r[k].note))))) way_teach(open, r[k].output);
    uint32_t unknown[2] = {open[0] & ~world[0], open[1] & ~world[1]};
    for (int i = 0; i < SOC_PEOPLE_MOST; i++) {
        Person* p = &people[i];
        if (p->home != s + 1) continue;
        int w = soc_way_to_learn(here, p->knows, i, 300);
        if (w >= 0 && soc_chance(i, hours, 40 + 20 * p->trait[TRAIT_SOCIABLE], 301)) soc_learned(p, w);
        w = soc_way_to_learn(pl->library, p->knows, i, 302);
        if (w >= 0 && soc_chance(i, hours, 60 + 25 * p->trait[TRAIT_PATIENT], 303)) soc_learned(p, w);
        if (p->flags & PERSON_CURIOUS) {
            w = soc_way_to_learn(unknown, p->knows, i, 304);
            if (w >= 0 && soc_chance(i, hours, 10 + 4 * (p->trait[TRAIT_CURIOUS] + p->trait[TRAIT_PATIENT]), 305)) {
                soc_learned(p, w);
                unknown[w / 32] &= ~(1u << (w % 32));
                printf("blocks: someone curious found a way to make something (%d)\n", w);
            }
            int known = __builtin_popcount(p->knows[0]) + __builtin_popcount(p->knows[1]);
            if (known >= SOC_BOOK_WAYS && soc_chance(i, hours, 100, 306)) { /* writes down what they know */
                pl->library[0] |= p->knows[0];
                pl->library[1] |= p->knows[1];
            }
        }
    }
}

/* Someone made [thing] (or put it) at x, z of the world, where people with
 * a body may see it: each of them near learns it, about one time in three. */
static void society_saw(int thing, float x, float z) {
    if (!at_home || away) return;
    int way = palette_index(thing);
    static uint32_t seen;
    if (way < 0 || way >= 64) return;
    seen++;
    for (int k = 0; k < survivor_count; k++) {
        const Survivor* b = &survivors[k];
        if (!b->person || b->person > SOC_PEOPLE_MOST) continue;
        float dx = b->body.x - x, dz = b->body.z - z;
        Person* p = &people[b->person - 1];
        if (!p->home || dx * dx + dz * dz > 10 * 10 || way_knows(p->knows, way)) continue;
        if (hash3(world_seed, b->person * 3 + (int)seen, way) % 3 == 0) soc_learned(p, way);
    }
}

/* ---- Asking --------------------------------------------------------------------------- */

/* A player asks person i to take up job j (or change to it). Each is
 * someone of their own: they say yes by how much they like that work,
 * how they feel, how far they trust the players, whether it is wanted
 * there, and how stubborn they are, and more readily if a player met
 * their need (PERSON_OWES: the favour is paid). In a bargain they work
 * only in return for that: a need met first (Needs, below); an order is
 * taken without a word. Returns 1 if they took it, 0 if not, -1 if there
 * is no such person or work. */
static int society_ask_job(int i, int job) {
    if (i < 0 || i >= SOC_PEOPLE_MOST || !people[i].home || job <= JOB_NONE || job >= SOC_JOBS) return -1; /* no such work */
    Person* p = &people[i];
    if (p->flags & PERSON_CHILD) return 0;
    int owes = (p->flags & PERSON_OWES) != 0, yes = soc_asking == SOC_ASK_COMMAND || (soc_asking == SOC_ASK_BARGAIN && owes);
    if (!yes && soc_asking == SOC_ASK_SUGGEST) {
        int score = p->affinity[job] * 4 + p->mood / 8 + (p->faith - 128) / 4 - p->trait[TRAIT_STUBBORN] * 3 +
                    (int)(hash3(world_seed, i, 310 + soc_hour_now()) % 20);
        if (owes) score += 25;
        yes = score >= 40;
    }
    if (!yes) {
        soc_remember(p, MEM_REFUSED);
        return 0;
    }
    p->job = (uint8_t)job;
    p->flags |= PERSON_TOLD;
    p->flags &= (uint8_t)~PERSON_OWES;
    int f = p->faith + (soc_asking == SOC_ASK_COMMAND ? -6 : 4); /* being ordered about wears trust away */
    p->faith = (uint8_t)(f < 0 ? 0 : f > 255 ? 255 : f);
    return 1;
}

/* A deal with someone of the society made: they trust the players more. */
static void society_dealt(int i) {
    if (i < 0 || i >= SOC_PEOPLE_MOST || !people[i].home) return;
    int f = people[i].faith + 8;
    people[i].faith = (uint8_t)(f > 255 ? 255 : f);
    soc_remember(&people[i], MEM_HELPED);
}

/* ---- Needs ------------------------------------------------------------------------------ */

/* What each person asks a player for comes from what they lack:
 * food, a bed under a roof, warmth, a
 * latrine (sanitation: without one for everyone, sickness), something
 * that makes life nicer, a light by them at night. Not only things: a
 * work (a latrine dug: a pit two deep with a half block over it) or an
 * action (a light put near them). Whoever has it met says so, owes the
 * player a favour (PERSON_OWES: the next work asked of them), trusts them
 * more, and gives back something of their sanctuary's, by their trade.
 * One need met a day each. Everything comes from their record and their
 * sanctuary's account: nothing more is kept but what was done. */
static const int soc_foods[4] = {BERRIES, COOKED_MEAT, FRIED_MEAT, RAW_MEAT};

/* The need person i would ask a player for now (NEED_NONE: none, or one
 * was met today). */
static int society_need(int i) {
    if (i < 0 || i >= SOC_PEOPLE_MOST || !people[i].home || people[i].home > SOC_PLACES) return NEED_NONE;
    const Person* p = &people[i];
    const SocPlace* pl = &soc_places[p->home - 1];
    if (p->helped_day == (uint16_t)(day_count + 1)) return NEED_NONE;
    int count = pl->people > 0 ? pl->people : 1, lack[SOC_NEEDS] = {0};
    if (p->hungry) lack[NEED_FOOD] = 100 + p->hungry;
    else if (pl->stock[GOOD_FOOD] < 200 * count) lack[NEED_FOOD] = 60; /* less than two days of it */
    int order = 0; /* the ones who came last sleep by the fire, or out in the cold */
    for (int j = 0; j < i; j++) order += people[j].home == p->home;
    if (order >= pl->homes * SOC_BEDS_HOUSE + SOC_BEDS_FIRE) lack[NEED_SHELTER] = 90;
    else if (order >= pl->homes * SOC_BEDS_HOUSE) lack[NEED_SHELTER] = 45;
    if (p->cold) lack[NEED_WARMTH] = 80 + p->cold;
    if (pl->fire == SOC_FIRE_OUT && lack[NEED_WARMTH] < 95) lack[NEED_WARMTH] = 95; /* the village's fire, out: wood for it */
    if (pl->latrines * SOC_LATRINE_EACH < count) lack[NEED_HYGIENE] = 50 + 3 * p->trait[TRAIT_CAREFUL] + (p->sick ? 40 : 0);
    if (pl->comfort < count) lack[NEED_COMFORT] = 30 + (255 - p->mood) / 8;
    if (pl->lights * SOC_LIGHT_EACH < count) lack[NEED_SAFETY] = 30 + 3 * (15 - p->trait[TRAIT_BRAVE]);
    int thing, n;
    if (p->job == JOB_BUILD && soc_work_waits(p->home - 1, &thing, &n)) lack[NEED_WORK] = 85; /* a house waits for it */
    int best = NEED_NONE;
    for (int n = 1; n < SOC_NEEDS; n++)
        if (lack[n] >= 40 && (best == NEED_NONE || lack[n] > lack[best])) best = n;
    return best;
}

/* The thing and how many person i asks for for [need] (AIR: a work or an action). */
static void society_need_wants(int i, int need, int* thing, int* n) {
    const Person* p = &people[i >= 0 && i < SOC_PEOPLE_MOST ? i : 0];
    *thing = AIR, *n = 0;
    if (need == NEED_FOOD) *thing = soc_foods[p->likes % 4], *n = 3;
    else if (need == NEED_SHELTER) *thing = PLANKS, *n = 8; /* for the house going up */
    else if (need == NEED_WARMTH) {
        if (soc_places[p->home - 1].fire == SOC_FIRE_OUT) *thing = WOOD, *n = 6; /* for the village's fire */
        else if (p->trait[TRAIT_CAREFUL] >= 8) *thing = COAT, *n = 1;
        else *thing = WOOD, *n = 6; /* for the fire */
    } else if (need == NEED_COMFORT) {
        if (p->name % 2) *thing = WOOL, *n = 2; /* a blanket */
        else *thing = GLASS, *n = 2; /* a window */
    } else if (need == NEED_WORK && !soc_work_waits(p->home - 1, thing, n)) {
        *thing = AIR, *n = 0;
    }
}

/* What one of the society says when they lack [need] (TALK_NEED_*). */
static int talk_of_need(int need) { return need == NEED_WORK ? TALK_NEED_WORK : TALK_NEED + need - 1; }

/* A latrine near x, y, z: a block cut in half over a pit two deep. */
static int soc_latrine_near(int x, int y, int z) {
    for (int dx = -10; dx <= 10; dx++)
        for (int dz = -10; dz <= 10; dz++)
            for (int h = y - 4; h <= y + 3; h++) {
                int bx = x + dx, bz = z + dz;
                if (h < 2 || h >= WY || bx < 0 || bz < 0 || bx >= WX || bz >= WZ) continue;
                if (is_solid(block_at(bx, h, bz)) && FORM_SHAPE(form_at(bx, h, bz)) == SHAPE_HALF &&
                    block_at(bx, h - 1, bz) == AIR && block_at(bx, h - 2, bz) == AIR)
                    return 1;
            }
    return 0;
}

/* Something that gives light near x, y, z, put there for someone (not a Lamp-post or a beacon). */
static int soc_light_near(int x, int y, int z) {
    for (int dx = -5; dx <= 5; dx++)
        for (int dz = -5; dz <= 5; dz++)
            for (int h = y - 2; h <= y + 4; h++) {
                int bx = x + dx, bz = z + dz;
                if (h < 0 || h >= WY || bx < 0 || bz < 0 || bx >= WX || bz >= WZ) continue;
                int b = block_at(bx, h, bz);
                if (gives_light(b) && b != LAMPPOST && b != BEACON_ON) return 1; /* the sanctuary's own light is not theirs */
            }
    return 0;
}

/* Whether the work or action [need] asks for is done where person i stands (x, y, z). */
static int society_need_done(int need, float x, float y, float z) {
    int bx = (int)floorf(x), by = (int)floorf(y), bz = (int)floorf(z);
    if (need == NEED_HYGIENE) return soc_latrine_near(bx, by, bz);
    if (need == NEED_SAFETY) return soc_light_near(bx, by, bz);
    return 0;
}

/* A player (by: their id, 0 if none) met person i's [need] (with [n] of
 * [thing], if it was a thing): what it does for them and their sanctuary. What they give back
 * goes in gift, gift_n (AIR: nothing; their sanctuary's stock pays). */
static void society_need_met(int i, int need, int thing, int n, uint64_t by, int* gift, int* gift_n) {
    *gift = AIR, *gift_n = 0;
    if (i < 0 || i >= SOC_PEOPLE_MOST || !people[i].home || people[i].home > SOC_PLACES) return;
    Person* p = &people[i];
    SocPlace* pl = &soc_places[p->home - 1];
    if (need == NEED_FOOD) pl->stock[GOOD_FOOD] += n * 100, p->hungry = 0;
    else if (need == NEED_SHELTER) pl->building += n * 250;
    else if (need == NEED_WARMTH) {
        if (thing == WOOD) pl->stock[GOOD_WOOD] += n * 100;
        p->cold = 0;
    } else if (need == NEED_HYGIENE) pl->latrines += pl->latrines < 60000;
    else if (need == NEED_COMFORT) pl->comfort += pl->comfort < 60000;
    else if (need == NEED_SAFETY) pl->lights += pl->lights < 60000;
    else if (need == NEED_WORK) soc_work_given(p->home - 1, thing, n); /* into the house that waited for it */
    p->helped_day = (uint16_t)(day_count + 1);
    p->flags |= PERSON_OWES;
    /* Who did it: the one their sanctuary might elect (The village). */
    uint64_t friend = (uint64_t)pl->friend_hi << 32 | pl->friend_lo;
    if (by && by == friend) pl->friend_helps += pl->friend_helps < 60000;
    else if (by && pl->friend_helps <= 1) pl->friend_lo = (uint32_t)by, pl->friend_hi = (uint32_t)(by >> 32), pl->friend_helps = 1;
    else if (by) pl->friend_helps--;
    int f = p->faith + 8, m = p->mood + 20;
    p->faith = (uint8_t)(f > 255 ? 255 : f);
    p->mood = (uint8_t)(m > 255 ? 255 : m);
    soc_remember(p, MEM_HELPED);
    /* Something back, of what their work makes, if the stock has it. */
    static const int gives[SOC_JOBS] = {AIR, BERRIES, WOOD, STONE, AIR, COOKED_MEAT};
    static const int good[SOC_JOBS] = {-1, GOOD_FOOD, GOOD_WOOD, GOOD_STONE, -1, GOOD_FOOD};
    int j = p->job < SOC_JOBS ? p->job : JOB_NONE, k = good[j], each = gives[j] == COOKED_MEAT ? 1 : 2;
    if (k < 0 || gives[j] == thing || pl->stock[k] < 400 + each * 100) return;
    pl->stock[k] -= each * 100;
    *gift = gives[j];
    *gift_n = each;
}

/* The sanctuary whose land x, z is in (the nearest that reaches it), or -1. */
static int society_place_at(float x, float z) {
    int best = -1;
    float best_d = 0;
    for (int s = 0; s < SOC_PLACES; s++) {
        if (!soc_active(s)) continue;
        float cx, cz, r = soc_radius(s);
        soc_center(s, &cx, &cz);
        float d = (x - cx) * (x - cx) + (z - cz) * (z - cz);
        if (d < r * r && (best < 0 || d < best_d)) best = s, best_d = d;
    }
    return best;
}

/* The society's choices a new world was made with (the app's new-world
 * screen, WARDLIGHT_SOCIETY: "ask=0 people=12 election=20 lots=8"), taken
 * once, when the world is built; a saved world keeps its own. Out of range
 * or unknown words are left at the defaults. */
static void society_options(const char* spec) {
    if (!spec) return;
    char word[24];
    const char* p = spec;
    while (*p) {
        while (*p == ' ') p++;
        int n = 0;
        while (*p && *p != ' ' && n < (int)sizeof word - 1) word[n++] = *p++;
        word[n] = 0;
        while (*p && *p != ' ') p++;
        char* eq = strchr(word, '=');
        if (!eq) continue;
        *eq = 0;
        char* end = NULL;
        long v = strtol(eq + 1, &end, 10);
        if (!end || *end || v < 0) continue;
        if (!strcmp(word, "ask") && v < SOC_ASKS) soc_asking = (int)v;
        else if (!strcmp(word, "people") && v <= 1000) soc_settings.village_people = (int32_t)v;
        else if (!strcmp(word, "election") && v >= 1 && v <= 1000) soc_settings.election_days = (int32_t)v;
        else if (!strcmp(word, "lots") && v <= 64) soc_settings.lots_most = (int32_t)v;
        else if (!strcmp(word, "far") && v < SOC_WORKS_FARS) soc_works_far = (int)v; /* works far from every player (works.c) */
    }
}

/* "/sociedade ..." said by a player at the host, or typed on a server's
 * console (land_command, land.c), by whoever speaks for the world:
 *   pedir|ask sugerir|suggest / barganhar|bargain / mandar|command
 *     how the people of every sanctuary are asked for something;
 *   expandir|expand sim|yes / nao|no
 *     whether the sanctuary at x, z puts Lamp-posts of its own;
 *   vila|village pessoas|people / eleicao|election / lotes|lots /
 *     vilas|villages / lotesmundo|worldlots N
 *     the world's choices for villages (soc_settings; 0 people: none);
 *   obras|works esperar|wait / longe|far / jogo|game
 *     what the sanctuaries' works do far from every player (works.c). */
static void society_command(Seat* s, const char* line, int x, int z) {
    char w[16], arg[16];
    if (!land_word(&line, w, sizeof w) || !land_word(&line, arg, sizeof arg)) {
        land_say(s, LAND_SAID_USAGE, NULL, NULL, 0);
        return;
    }
    if (s && !land_rules_world(s->id)) {
        land_say(s, LAND_SAID_NOT_YOURS, NULL, NULL, 0);
        return;
    }
    if (land_is(w, "pedir", "ask")) {
        int mode = land_is(arg, "sugerir", "suggest") ? SOC_ASK_SUGGEST : land_is(arg, "barganhar", "bargain") ? SOC_ASK_BARGAIN
                 : land_is(arg, "mandar", "command") ? SOC_ASK_COMMAND : -1;
        if (mode < 0) {
            land_say(s, LAND_SAID_USAGE, NULL, NULL, 0);
            return;
        }
        soc_asking = mode;
    } else if (land_is(w, "vila", "village")) {
        char num[16];
        int32_t* field = land_is(arg, "pessoas", "people") ? &soc_settings.village_people
                       : land_is(arg, "eleicao", "election") || land_same_name(arg, "eleição") ? &soc_settings.election_days
                       : land_is(arg, "lotes", "lots") ? &soc_settings.lots_most
                       : land_is(arg, "vilas", "villages") ? &soc_settings.villages_most
                       : land_is(arg, "lotesmundo", "worldlots") ? &soc_settings.lots_world : NULL;
        char* end = NULL;
        long n = land_word(&line, num, sizeof num) ? strtol(num, &end, 10) : -1;
        if (!field || !end || *end || n < 0 || n > (field == &soc_settings.villages_most ? LAND_INSTS : 100000)) {
            land_say(s, LAND_SAID_USAGE, NULL, NULL, 0);
            return;
        }
        *field = (int32_t)n;
    } else if (land_is(w, "obras", "works")) {
        int far = land_is(arg, "esperar", "wait") ? SOC_WORKS_FAR_WAIT : land_is(arg, "longe", "far") ? SOC_WORKS_FAR_PUT
                : land_is(arg, "jogo", "game") ? SOC_WORKS_FAR_GAME : -1;
        if (far < 0) {
            land_say(s, LAND_SAID_USAGE, NULL, NULL, 0);
            return;
        }
        soc_works_far = far;
    } else if (land_is(w, "expandir", "expand")) {
        int place = society_place_at(x + 0.5f, z + 0.5f), yes = land_is(arg, "sim", "yes"), no = land_is(arg, "nao", "no") || land_same_name(arg, "não");
        if (place < 0 || (!yes && !no)) {
            land_say(s, LAND_SAID_USAGE, NULL, NULL, 0);
            return;
        }
        soc_places[place].no_expand = (uint8_t)no;
    } else {
        land_say(s, LAND_SAID_USAGE, NULL, NULL, 0);
        return;
    }
    world_changed = 1;
    land_say(s, LAND_SAID_DONE, NULL, NULL, 0);
}
