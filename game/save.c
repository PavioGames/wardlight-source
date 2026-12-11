/* Wardlight: the HPBW save file: writing it and reading every version of it.
 * Part of the rules (sim.c): no drawing here. */

/* ---- Saved worlds ----------------------------------------------------- */

/* File layout (little endian), up to version 13: this header, then the
 * blocks run-length encoded as (count 1-255, block id) byte pairs, x
 * outermost, then y, then z. Version 14 starts with the same header.
 * Must match BlocksWorlds.kt, which reads the header. */
#define SAVE_MAGIC 0x57425048u /* "HPBW" */
#define SAVE_VERSION 39
/* Version 1 had no time of day (those fields were reserved and zero) and
 * starts in the morning; versions 1 and 2 had no inventory and start with an
 * empty one. Version 3 adds the inventory after the block data: one 16-bit
 * count per block id, inventory_size bytes in all (block ids only ever grow,
 * so a longer list comes from a newer game and its extra counts are dropped).
 * Version 4 keeps the time played and the goal's state (beacons); earlier
 * versions get their beacons on load. Version 5 keeps the same layout and
 * adds goal_flags bits: GOAL_RUINS, GOAL_AWAY and, from NOTE_SHIFT up, the
 * notes found; earlier versions get their ruins on load. Version 6 keeps
 * items in the inventory (ids from ITEM_BASE) and adds, after it, a
 * SurvivalSave (food, warmth, health, what was picked up); earlier versions
 * start full and warm. Version 7 adds to the SurvivalSave when each beacon
 * was lit (for the survivors); in earlier versions a lit beacon counts as
 * lit long ago. Version 8 adds which survivors the player has helped and
 * when Caio was found (and the goal_flags bits GOAL_CAIO_FOUND and
 * GOAL_CAIO_HOME); earlier versions start with nobody helped. Version 9
 * adds the bag left where the player fainted (bag_at, bag); earlier
 * versions have none. Version 10 adds to the SurvivalSave the campfires the
 * survivors built (fire_made), and the chests after it:
 * a count, then for each its place (three 16-bit numbers) and what it
 * holds (one 16-bit count per id, THING_TYPES of them). Version 11 adds,
 * after the chests, the blocks turned toward whoever placed them: a count,
 * then for each its place (three 16-bit numbers), the face its front is on
 * and a zero byte; in earlier versions every front faces +z. Version 12
 * adds, after those, the things lying where blocks broke (drops.c): a
 * count, then for each the thing and how many (two 16-bit numbers) and
 * where it lies (three floats); earlier versions have none. Version 13
 * adds, after those, the players of a world with several (PlayersSave):
 * who owns the record in the header and the SurvivalSave, then a count and
 * a PlayerSave for each other player who has been in the world; earlier
 * versions have only the one player. Version 14 keeps the blocks chunk by
 * chunk, each found through an index, so that a save writes only the
 * chunks that changed (see "The save in pieces" below): the header's
 * data_size is 0, and what versions 3 to 13 had after the blocks is one of
 * the pieces. Version 15 keeps, besides the world, the places made to stay
 * (a lab: dims.c): the root tells where their table is, and each is one
 * more piece ("The places that wait" below). Version 16 keeps only the
 * chunks someone has been near: the others have no piece, and are made
 * from the seed when someone gets there (world.c). Version 17 adds to the
 * PlayersSave the notes the owner has read, and to each PlayerSave the
 * notes that player has read (the recipes they know: lab.c); in earlier
 * versions every player has read the notes found in the world. Version 18
 * keeps each block's form
 * (world.c, Forms) in its chunk's bytes, after its blocks, in the chunks
 * that have any block that is not a whole cube turned the usual way; the
 * list of turned blocks it had in the rest and in each place is kept empty
 * (its count 0), and what an earlier version kept there becomes the turn
 * of those blocks' forms. A world of an earlier version opens as before,
 * every block a whole cube, and becomes this version the first time it is
 * saved. Version 19 keeps in a chunk's bytes, after its forms, the
 * carvings of its carved blocks (world.c, Carved blocks), when it has any;
 * a world of version 18 opens as it was. Version 20 adds, after the other
 * players, the players' portals (portals.c): the size of one Portal, how
 * many, then each; a world of version 19 has none. Version 21 adds, after
 * the portals, where the Light stands in the world (haven.c), a HavenSave;
 * a world of version 20 gets one near its start when it opens. A bag left
 * on the other side (survival.c) has bag_at[3] 2 instead of 1. Version 22
 * adds, after the Light, how far each beacon has grown (beacons.c), a
 * BeaconSave; in a world of version 21 every beacon is at its first level.
 * Version 23 adds, after that, the players' notebooks of plans and the
 * plans put in the world (plans.c): a PlansSave, then that many bytes; a
 * world of version 22 has none. Version 24 adds, after the plans, the
 * Lamp-posts (wards.c): a LamppostsSave, then that many records; a world
 * of version 23 has none. Version 25 adds, after the Lamp-posts, the
 * land (land.c: who owns what, its institutions and limits): a LandSave,
 * then that many bytes as land_encode makes them; in a world of version
 * 24 all land is free. Version 26 gives a meaning to the last four bytes
 * of the PlayersSave and of each PlayerSave, zero until then: where that
 * player wakes after fainting (home_pack: the start, or their cot in the
 * laboratory, lab.c); in a world of version 25 everyone wakes at the start.
 * Version 30 (29 is another session's) adds, after version 28's height,
 * the society (society.c: each sanctuary's account and everyone living in
 * them): a SocietySave, then that many bytes as society_encode makes
 * them; in a world of an older version the people counted by each
 * Lamp-post become people of the society. Version 33 (31 and 32 are other
 * sessions') adds, after the society, the words the survivors learned by
 * ear (voice.c): a VoiceSave, then that many VoiceMoulds; a world of an
 * older version opens with nobody knowing any. Version 34 adds, after the
 * words, the journals of the world's columns (world.c, Journal): a
 * JournalSave, then for each column a JournalColumn and its entries; a
 * column's bytes are as it waits, its journal laid over it when it wakes.
 * A world of an older version has none; one saved as an older version
 * (the tests) has them laid over its columns first. Version 35 adds,
 * after the journals, each person's friends and their Antessala's choices
 * (land.c): a PersonsSave, then that many bytes as land_persons_encode
 * makes them; in a world of an older version nobody has friends, and each
 * Antessala lets in as its portals do. Version 36 adds, after the
 * friends, the world's laws (laws.c, pressure.c): a LawsSave, then that
 * many bytes as laws_encode makes them (the hot spots and the closed spaces
 * with their water and steam); a world of an older version opens at the
 * air's temperature. Version 37 cuts the carvings that wait into pieces
 * of 4 x 4 x 4 little cubes, each kept once in the world's dictionary
 * (world.c, PieceDict): a column's carving is its resolution with 0x80 set
 * and its pieces' numbers, and the dictionary is kept after the laws, a
 * PiecesSave and then each piece; a column of an older version keeps its
 * carvings as cubes, still read. Version 38 counts things by 128 ids
 * instead of 96: the PlayerSave and the SurvivalSave keep the counts from
 * 96 up at their end (their sizes say which), the owner's inventory says its
 * bytes in the header, and the chests mark themselves wide (CHESTS_WIDE) and
 * say how many counts each holds; a world of an older version reads its 96.
 * Version 39 adds, after the carvings' pieces, the pieces made by their
 * steps and their designs (made.c): a MadeSave, then that many bytes as
 * made_encode makes them; a world of an older version has none. */
typedef struct {
    uint32_t magic;
    uint32_t version;
    int32_t chunks; /* a side */
    int32_t seed;
    float x, y, z, yaw, pitch; /* the player */
    uint32_t data_size;        /* bytes of block data after the header */
    float time_of_day;         /* version 2: 0-1, 0.5 is noon */
    uint32_t days;             /* version 2: full days passed */
    uint32_t inventory_size;   /* version 3: bytes of inventory after the block data */
    float play_seconds;        /* version 4: time played in this world */
    uint32_t goal_flags;       /* version 4: GOAL_PLACED | GOAL_DONE; version 5: see below */
    float done_seconds;        /* version 4: time played when the last beacon was lit */
} SaveHeader;

#define GOAL_PLACED 1u /* the beacons were put in the world */
#define GOAL_DONE 2u   /* every beacon is lit */
#define GOAL_RUINS 4u  /* version 5: the ruins were put in the world */
#define GOAL_AWAY 8u   /* version 5: saved on the other side (the position is where the player was taken) */
#define GOAL_CAIO_FOUND 16u /* version 8: the player found Caio on the other side */
#define GOAL_CAIO_HOME 32u  /* version 8: Caio and his mother met again */
#define GOAL_STUMBLE 64u    /* a player saw a Coletor stumble (the hidden achievement, creatures.c); a bit an old save has clear */
#define NOTE_SHIFT 16  /* version 5: goal_flags bit NOTE_SHIFT + n: note n was found */
static float play_seconds, done_seconds;
static uint32_t goal_flags;

#define SAVED_BEACONS 5 /* BEACONS (beacons.c) */
/* When each beacon was lit, in days since the world began (day_count +
 * day_time); -1: not lit, or lit before this was kept (then: long ago). */
static float lit_at[SAVED_BEACONS] = {-1, -1, -1, -1, -1};
/* How far each beacon has grown (beacons.c, Levels): 1 (its first, 40
 * blocks) to BEACON_LEVELS, and when it last grew, in play_seconds (-1:
 * never). Kept from version 22 after the Light, size first. */
static int beacon_level[SAVED_BEACONS] = {1, 1, 1, 1, 1};
static float beacon_grew_at[SAVED_BEACONS] = {-1, -1, -1, -1, -1};
/* The plans (plans.c), kept from version 23 after the beacons: the size of
 * this head and how many bytes follow, as plans_encode makes them. */
typedef struct {
    uint32_t size;
    uint32_t bytes;
} PlansSave;
#define PLANS_SAVE_MOST (24u * 1024 * 1024) /* every notebook full and the world's plans: less than this */
/* The Lamp-posts (Candeias, wards.c): beacons of the players' own, in the
 * world, each with its level (0, 16 blocks, to 4, 128), when it last grew
 * (play_seconds; -1: never) and, from version 26, how many people live
 * there (wards.c, Residents). Kept from version 24 after the plans.
 * Version 27 keeps up to LAMPPOSTS_MOST (1024) the same way; before, a
 * world had at most 256, and a game of then would lose them all in one of
 * more, so it does not open a world of 27 at all. */
#ifndef LAMPPOSTS_MOST /* a test build (tools/step_bench.sh) may have more */
#define LAMPPOSTS_MOST 1024
#endif
#define LAMPPOSTS_BEFORE_27 256 /* the most a world of version 24 to 26 holds */
static int lamppost_here[LAMPPOSTS_MOST], lamppost_x[LAMPPOSTS_MOST], lamppost_y[LAMPPOSTS_MOST], lamppost_z[LAMPPOSTS_MOST];
static int lamppost_level[LAMPPOSTS_MOST], lamppost_people[LAMPPOSTS_MOST];
static float lamppost_grew_at[LAMPPOSTS_MOST];
typedef struct {
    int32_t at[3];
    uint8_t level;
    uint8_t people; /* version 26; before, 0 (a byte that was always 0) */
    uint8_t unused[2];
    float grew_at;
} LamppostRecord;
typedef struct {
    uint32_t size, record, count;
} LamppostsSave;
/* The land (land.c), kept from version 25 after the Lamp-posts: the size
 * of this head and how many bytes follow, as land_encode makes them. */
typedef struct {
    uint32_t size;
    uint32_t bytes;
} LandSave;

/* Version 28: how high the world is (Dim.height), after the land; and each
 * chunk's bytes as encode_column has them from then on (in sections, the
 * air left out). A chunk of an older version is read as it was (48
 * high), so a world of 27 opens with its height and its terrain. */
typedef struct {
    uint32_t size;
    int32_t height;
} ShapeSave;
#define LAND_SAVE_MOST (2u * 1024 * 1024) /* every institution and claim: less than this */
static size_t land_encode(uint8_t* out); /* land.c */
static int land_decode(const uint8_t* data, size_t size);
static void reset_land(void);
/* The society (society.c), kept from version 30 after the height, as the land is. */
typedef struct {
    uint32_t size;
    uint32_t bytes;
} SocietySave;
#define SOCIETY_SAVE_MOST (4u * 1024 * 1024) /* every person and place: less than this */
static size_t society_encode(uint8_t* out); /* society.c */
static int society_decode(const uint8_t* data, size_t size);
static void reset_society(void);
static void society_from_counts(void);
static size_t laws_encode(uint8_t* out); /* parts.c */
static int laws_decode(const uint8_t* data, size_t size);
/* The world's laws, kept from version 36 after the words: the size of this
 * head and of the bytes that follow. */
typedef struct {
    uint32_t size;
    uint32_t bytes;
} LawsSave;
#define LAWS_SAVE_BYTES (16 + 2048 * 16 + 32 * 24 + 8 + 1024 * 8 + 8 + 2048 * 8) /* LAWS_SAVE_MOST (parts.c), which comes after */
/* The survivors' words (voice.c), kept from version 33 after the society:
 * the size of this head, of one mould, and how many follow. */
typedef struct {
    uint32_t size;
    uint32_t record;
    uint32_t count;
} VoiceSave;
/* The journals of the world's columns, kept from version 34 after the
 * words: the size of this head, of one entry, how many columns and how
 * many entries in all. Each column then: where, and how many entries. */
typedef struct {
    uint32_t size;
    uint32_t record;
    uint32_t columns;
    uint32_t entries;
} JournalSave;
typedef struct {
    uint16_t ci, cj;
    uint16_t count;
    uint16_t zero;
} JournalColumn;
/* The dictionary of carvings' pieces (world.c, PieceDict), kept from
 * version 37 after the heat: the size of this head and how many pieces,
 * then each one's 64 cubes, from number 2 on. */
typedef struct {
    uint32_t size;
    uint32_t count;
} PiecesSave;
/* The pieces made by their steps and their designs (made.c), kept from
 * version 39 after the carvings' pieces: the size of this head, then that
 * many bytes as made_encode makes them. (38 is the integrating session's.) */
typedef struct {
    uint32_t size;
    uint32_t bytes;
} MadeSave;
#define MADE_SAVE_MOST (12 + MADE_DESIGNS_MOST * MADE_DESIGN_BYTES + MADE_MOST * sizeof(Made))
/* Each person's friends and Antessala choices (land.c), kept from version
 * 35 after the journals: the size of this head and how many bytes follow. */
typedef struct {
    uint32_t size;
    uint32_t bytes;
} PersonsSave;
#define PERSONS_SAVE_MOST (1u << 20)
static size_t land_persons_encode(uint8_t* out); /* land.c */
static int land_persons_decode(const uint8_t* data, size_t size);
static size_t plans_encode(uint8_t* out);           /* plans.c */
static int plans_decode(const uint8_t* data, size_t size);
static void reset_plans(void);
typedef struct {
    uint32_t size;
    uint8_t level[SAVED_BEACONS];
    uint8_t unused[3];
    float grew_at[SAVED_BEACONS];
} BeaconSave;
/* Survivors whose request was met (bit beacon * 8 + place in its group),
 * and when Caio was found (-1: not yet): see survivors.c. */
static uint32_t helped[2];
static float caio_found_at = -1;
/* The campfire each sanctuary's survivors built themselves (survivors.c):
 * breaking it gives nothing, or a fire could be had for free every day. */
static int16_t fire_made[SAVED_BEACONS][3] = {{0, -1, 0}, {0, -1, 0}, {0, -1, 0}, {0, -1, 0}, {0, -1, 0}};

/* Version 6: after the inventory. It starts with its own size, so later
 * versions can add to the end. */
typedef struct {
    uint32_t size;
    float food, warmth, health;
    uint32_t tools_taken;    /* bit k: found tool k was picked up (see Pickups) */
    uint32_t daily_day;      /* the day the daily pickups below were taken on */
    uint32_t daily_taken[2]; /* bit k: daily pickup k was taken that day */
    float lit_at[SAVED_BEACONS]; /* version 7: when beacon k was lit, in days (day_count + day_time); -1: not known */
    uint32_t helped[2];          /* version 8: bit beacon * 8 + place in its group: that survivor's request was met */
    float caio_found_at;         /* version 8: when Caio was found, in days; -1: not yet */
    float bag_at[4];             /* version 9: where the bag lies (x, y, z), and 1 if there is one */
    uint16_t bag[THINGS_BEFORE_38]; /* version 9: what is in it, by id (the rest: bag_more) */
    int16_t fire_made[SAVED_BEACONS][3]; /* version 10: the campfire each sanctuary's survivors built (y -1: none) */
    uint16_t bag_more[THING_TYPES - THINGS_BEFORE_38]; /* version 38: the bag's ids from 96 up */
} SurvivalSave;
/* What a SurvivalSave of before version 38 measured (the size it says it has). */
#define SURVIVAL_BEFORE_38 ((offsetof(SurvivalSave, bag_more) + 3) & ~(size_t)3)

static uint32_t tools_taken, daily_day, daily_taken[2];

/* Version 13: a player of the world, as the save keeps them. */
typedef struct {
    uint64_t id;
    char name[PLAYER_NAME];
    float x, y, z, yaw, pitch;
    float health, food, warmth;
    uint16_t inventory[THINGS_BEFORE_38]; /* by id; the rest: inventory_more */
    uint16_t bag[THINGS_BEFORE_38];       /* what they left on fainting; the rest: bag_more */
    float bag_at[4];           /* where the bag lies (x, y, z), and 1 if there is one */
    uint32_t notes_read;       /* version 17: the notes they have read, bit n for note n */
    uint32_t home;             /* version 26: where they wake after fainting (home_pack); before, 0 */
    uint16_t inventory_more[THING_TYPES - THINGS_BEFORE_38]; /* version 38: the ids from 96 up */
    uint16_t bag_more[THING_TYPES - THINGS_BEFORE_38];
} PlayerSave;
/* What a PlayerSave of before version 38 measured. */
#define PLAYER_BEFORE_38 ((offsetof(PlayerSave, inventory_more) + 7) & ~(size_t)7)
_Static_assert(PLAYER_BEFORE_38 == offsetof(PlayerSave, inventory_more), "the new counts start where an older player record ended");

/* A kept player's count of thing t, in whichever of the two parts holds it. */
static uint16_t* kept_inventory(PlayerSave* r, int t) { return t < THINGS_BEFORE_38 ? &r->inventory[t] : &r->inventory_more[t - THINGS_BEFORE_38]; }
static uint16_t* kept_bag(PlayerSave* r, int t) { return t < THINGS_BEFORE_38 ? &r->bag[t] : &r->bag_more[t - THINGS_BEFORE_38]; }

/* Version 13: after the drops. It starts with its own size and the size of
 * a PlayerSave, so later versions can add to both. */
typedef struct {
    uint32_t size, player_size;
    uint64_t owner_id; /* whose record the header and the SurvivalSave hold (0: whoever plays alone) */
    char owner_name[PLAYER_NAME];
    uint32_t count;    /* PlayerSaves after this */
    uint32_t reserved;
    uint32_t owner_notes; /* version 17: the notes the owner has read, bit n for note n */
    uint32_t owner_home;  /* version 26: where the owner wakes after fainting (home_pack); before, 0 */
} PlayersSave;

/* The players' portals (portals.c), kept from version 20 after the
 * PlayersSave and its PlayerSaves: the size of one, how many, then each. */
#define MAX_PORTALS 64
#define PORTALS_EACH 16 /* a player's: as many as their Antessala has places for doors */
#define PORTAL_NAME 24
#define PORTAL_COLOURS 8
#define ANTESSALAS_MOST 3 /* a player's Antessalas: the first, and two more by the Antessala key (land.c) */
enum { ACCESS_OWNER, ACCESS_GROUP, ACCESS_ALL, ACCESS_FRIENDS, ACCESSES }; /* who may go through: the owner, their group, anyone, their friends (land.c) */

typedef struct {
    int32_t used;
    int32_t x, y, z;  /* the block, in the world */
    int32_t face;     /* the side it was turned to face (0 +x, 1 -x, 4 +z, 5 -z): where one comes out */
    int32_t colour;   /* 0 to PORTAL_COLOURS - 1 */
    int32_t access;   /* ACCESS_* */
    int32_t door;     /* its door's place in the owner's Antessala, 0 to PORTALS_EACH - 1 */
    uint64_t owner;   /* Seat.id */
    char name[PORTAL_NAME];   /* what the player calls it */
    char target[PORTAL_NAME]; /* the name of another of the owner's portals to go straight to; "": the Antessala */
    int32_t antessala;        /* which of the owner's Antessalas its door is in, 0 to ANTESSALAS_MOST - 1 (0 before) */
    int32_t spare;
} Portal;
static Portal portals[MAX_PORTALS];

/* Where the Light stands in the world (haven.c): its rift's column and its
 * floor (haven_y -1: none), kept from version 21 after the portals, with
 * its size first so that later games can add to the end. */
static int haven_x, haven_y = -1, haven_z;
typedef struct {
    uint32_t size;
    int32_t at[3];
} HavenSave;

/* The players this world knows who are not in a seat now, by id. The
 * world's owner is the one whose record the save's header holds: whoever
 * plays it alone, or on a server the first to join an unowned world. */
#define MAX_KNOWN 64
static PlayerSave known[MAX_KNOWN];
static int known_count;
static uint64_t owner_id;
static PlayerSave owner_kept; /* the owner's record while they are not in a seat (a server's world) */

/* Where a player wakes after fainting, as a save keeps it: LIVES_* in the
 * low byte and, living in the laboratory, their cot's block in the others
 * (x, y, z, each under 256: a laboratory is 64 blocks wide). */
static uint32_t home_pack(const Seat* s) {
    if (s->lives != LIVES_LAB) return LIVES_START;
    return LIVES_LAB | (uint32_t)(s->bed_x & 255) << 8 | (uint32_t)(s->bed_y & 255) << 16 | (uint32_t)(s->bed_z & 255) << 24;
}

/* Takes back what home_pack kept; anything else (a damaged save) is the start. */
static void home_unpack(Seat* s, uint32_t home) {
    s->lives = (home & 255) == LIVES_LAB ? LIVES_LAB : LIVES_START;
    s->bed_x = s->lives ? (int)(home >> 8 & 255) : 0;
    s->bed_y = s->lives ? (int)(home >> 16 & 255) : 0;
    s->bed_z = s->lives ? (int)(home >> 24 & 255) : 0;
}

static void seat_keep(const Seat* s, PlayerSave* r) {
    memset(r, 0, sizeof *r);
    r->id = s->id;
    memcpy(r->name, s->name, sizeof r->name);
    r->x = s->body.x; r->y = s->body.y; r->z = s->body.z;
    if (s->dim != 0) { r->x = s->home_x; r->y = s->home_y; r->z = s->home_z; } /* in another dimension: where they left the world */
    r->yaw = s->body.yaw; r->pitch = s->body.pitch;
    r->health = s->health; r->food = s->food; r->warmth = s->warmth;
    for (int t = 0; t < THING_TYPES; t++) {
        *kept_inventory(r, t) = s->inventory[t];
        *kept_bag(r, t) = s->bag[t];
    }
    r->bag_at[0] = s->bag_x; r->bag_at[1] = s->bag_y; r->bag_at[2] = s->bag_z;
    r->bag_at[3] = s->bag_here ? (s->bag_away ? 2.0f : 1.0f) : 0.0f; /* 2: on the other side */
    r->notes_read = s->notes_read;
    r->home = home_pack(s);
}

/* Puts a kept player back in a seat. Anything out of range (a damaged or
 * edited save) becomes what a new player has. */
static void seat_restore(Seat* s, const PlayerSave* kept) {
    PlayerSave* r = (PlayerSave*)kept; /* only read */
    s->body.x = r->x; s->body.y = r->y; s->body.z = r->z;
    s->body.yaw = r->yaw; s->body.pitch = r->pitch;
    s->body.vy = 0;
    s->health = r->health > 0 && r->health <= MAX_HEALTH ? r->health : MAX_HEALTH;
    s->food = r->food >= 0 && r->food <= MAX_FOOD ? r->food : MAX_FOOD;
    s->warmth = r->warmth >= 0 && r->warmth <= MAX_WARMTH ? r->warmth : MAX_WARMTH;
    for (int b = 0; b < THING_TYPES; b++) {
        uint16_t n = *kept_inventory(r, b), left = *kept_bag(r, b);
        s->inventory[b] = n > MAX_CARRIED ? MAX_CARRIED : n;
        s->bag[b] = left > MAX_CARRIED ? MAX_CARRIED : left;
    }
    s->bag_x = r->bag_at[0]; s->bag_y = r->bag_at[1]; s->bag_z = r->bag_at[2];
    s->bag_here = r->bag_at[3] == 1.0f || r->bag_at[3] == 2.0f;
    s->bag_away = r->bag_at[3] == 2.0f;
    s->notes_read = r->notes_read;
    home_unpack(s, r->home);
}

/* The seat of the world's owner, or NULL while they are not playing. A
 * world played alone is its one player's. */
static Seat* owner_seat(void) {
    if (!shared_world) return &seats[0];
    for (int i = 0; i < MAX_PLAYERS; i++)
        if (seats[i].used && owner_id && seats[i].id == owner_id) return &seats[i];
    return NULL;
}

/* The record this world keeps for player id, or NULL. */
static PlayerSave* known_player(uint64_t id) {
    for (int i = 0; i < known_count; i++)
        if (known[i].id == id) return &known[i];
    return NULL;
}

/* Keeps a seated player's record with the world (for the save, or as they
 * leave). Returns 0 when the world knows too many players already. */
static int keep_player(const Seat* s) {
    if (s == owner_seat()) {
        seat_keep(s, &owner_kept);
        return 1;
    }
    PlayerSave* r = known_player(s->id);
    if (!r && known_count < MAX_KNOWN) r = &known[known_count++];
    if (!r) return 0;
    seat_keep(s, r);
    return 1;
}

static void reset_known_players(void) {
    known_count = 0;
    owner_id = 0;
    memset(&owner_kept, 0, sizeof owner_kept);
    owner_kept.health = MAX_HEALTH;
    owner_kept.food = MAX_FOOD;
    owner_kept.warmth = MAX_WARMTH;
}

/* ---- Bytes in memory ---------------------------------------------------- */

/* Bytes being put together in memory (they grow as needed)... */
typedef struct {
    uint8_t* data;
    size_t size, room;
    int failed; /* out of memory: what was put is not all there */
} Bytes;

static void bytes_put(Bytes* b, const void* from, size_t n) {
    if (b->failed) return;
    if (b->size + n > b->room) {
        size_t room = (b->size + n) * 2 + 1024;
        uint8_t* grown = realloc(b->data, room);
        if (!grown) { b->failed = 1; return; }
        b->data = grown;
        b->room = room;
    }
    memcpy(b->data + b->size, from, n);
    b->size += n;
}

/* ...and bytes being read: cursor_take and cursor_skip return 0 when they
 * end too soon. */
typedef struct {
    const uint8_t* at;
    size_t left;
} Cursor;

static int cursor_take(Cursor* c, void* to, size_t n) {
    if (n > c->left) return 0;
    memcpy(to, c->at, n);
    c->at += n;
    c->left -= n;
    return 1;
}

static int cursor_skip(Cursor* c, size_t n) {
    if (n > c->left) return 0;
    c->at += n;
    c->left -= n;
    return 1;
}

/* A number for some bytes (FNV-1a, 64 bits): the save tells with it that a
 * piece is whole, and that a chunk is as it was at the last save. */
static uint64_t bytes_hash(const void* data, size_t n) {
    const uint8_t* p = data;
    uint64_t h = 14695981039346656037ull;
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 1099511628211ull;
    return h;
}

/* ---- The blocks, encoded ------------------------------------------------- */

/* The blocks of a whole world as versions 1 to 13 saved them (run-length
 * encoded like a column, but x, then y, then z across the whole world),
 * into its chunks * chunks columns (chunk i, j at [i * chunks + j]). A mod's block whose mod is gone becomes stone.
 * Returns 0 when the data is not such a world. */
static int decode_world(const uint8_t* data, size_t size, int chunks, Column* out) {
    int side = CHUNK * chunks, x = 0, y = 0, z = 0;
    size_t cells = (size_t)side * WY_BEFORE_28 * side, done = 0;
    uint8_t* flat = calloc((size_t)chunks * chunks, COLUMN_CELLS_OLD); /* each column's, as column_flat has them */
    if (!flat) return 0;
    #define FLAT_AT(x, y, z) (flat + ((size_t)((x) / CHUNK) * chunks + (z) / CHUNK) * COLUMN_CELLS_OLD + ((size_t)((x) % CHUNK) * WY_BEFORE_28 + (y)) * CHUNK + (z) % CHUNK)
    int ok = 1;
    for (size_t i = 0; i + 1 < size && ok; i += 2) {
        int run = data[i], b = data[i + 1];
        if (run == 0 || b >= ITEM_BASE || done + (size_t)run > cells) {
            ok = 0;
            break;
        }
        if (b >= BLOCK_TYPES && !is_mod_block(b)) b = STONE;
        done += (size_t)run;
        while (run > 0) { /* along z, as far as the chunk goes */
            int n = CHUNK - z % CHUNK;
            if (n > run) n = run;
            memset(FLAT_AT(x, y, z), b, (size_t)n);
            run -= n;
            z += n;
            if (z == side) {
                z = 0;
                if (++y == WY_BEFORE_28) { y = 0; x++; }
            }
        }
    }
    #undef FLAT_AT
    ok = ok && done == cells;
    for (int k = 0; k < chunks * chunks; k++) {
        out[k] = (Column){0};
        if (ok) ok = column_from_flat(&out[k], flat + (size_t)k * COLUMN_CELLS_OLD, WY_BEFORE_28 / SECTION);
    }
    free(flat);
    return ok;
}

/* For the tests: saves written as version 16, 17 or 18 wrote them, to open
 * as an older world. 16 and 17: no forms with the blocks, the turned kilns
 * and chests in a list beside them, and 17 with the notes each player read
 * (16 with them but saying 16, so that they are not read). 18: the forms,
 * but no carvings (a carved block a whole cube). 0: as this version. */
static int save_as_old;

/* The blocks of d turned some other way than +z, as version 16 listed
 * them (for save_as_old): at most [most], into out. Returns how many. */
static int turned_of(int d, Facing* out, int most) {
    static Column cells, forms;
    const Dim* m = &dims[d];
    int n = 0;
    for (int ci = 0; ci < m->chunks; ci++)
        for (int cj = 0; cj < m->chunks; cj++) {
            const Column* c = slot_seen(m, ci, cj)->column;
            const Column* f = slot_seen(m, ci, cj)->forms;
            int has_forms = 0;
            if (!c && slot_seen(m, ci, cj)->packed && decode_column_forms(slot_seen(m, ci, cj)->packed, slot_seen(m, ci, cj)->packed_size, &cells, &forms, &has_forms)) {
                c = &cells;
                f = has_forms ? &forms : NULL;
            }
            if (!c || !f) continue;
            for (int x = 0; x < CHUNK; x++)
                for (int y = 0; y < f->sections * SECTION; y++)
                    for (int z = 0; z < CHUNK; z++) {
                        int form = column_get(f, x, y, z);
                        if (FORM_DIR(form) == DIR_PZ || n >= most) continue;
                        out[n++] = (Facing){(int16_t)(ci * CHUNK + x), (int16_t)y, (int16_t)(cj * CHUNK + z), (uint8_t)dir_face[FORM_DIR(form)], 1};
                    }
        }
    return n;
}

/* Column ci, cj of d as a save keeps it (column_encoded), but for
 * save_as_old without what that version had not: the blocks come first in
 * its bytes, then the forms. */
static const uint8_t* column_saved(const Dim* d, int ci, int cj, uint8_t* buf, size_t* size) {
    static Column column, forms;
    static CarvingsAll carvings_all;
    Carvings* carvings = &carvings_all.c;
    /* Before 37, carvings as their cubes: no dictionary of pieces yet. */
    const uint8_t* bytes = save_as_old && save_as_old < 37 ? column_encoded_whole(d, ci, cj, buf, size) : column_encoded(d, ci, cj, buf, size);
    int has = 0;
    if (!save_as_old || save_as_old >= 28 || !decode_column_all(bytes, *size, &column, &forms, &has, carvings) ||
        column.sections * SECTION != WY_BEFORE_28)
        return bytes;
    carvings_whole = 1; /* (encode_column_old, below) */
    if (save_as_old == 18) /* no carvings yet: a carved block a whole cube */
        for (int x = 0; x < CHUNK; x++)
            for (int y = 0; y < forms.sections * SECTION; y++)
                for (int z = 0; z < CHUNK; z++)
                    if (form_carved(column_get(&forms, x, y, z))) column_set(&forms, x, y, z, 0);
    /* Before 18, the blocks alone; before 28, all of a column of 48. */
    *size = encode_column_old(&column, save_as_old >= 18 && has ? &forms : NULL, save_as_old >= 19 ? carvings : NULL, buf);
    carvings_whole = 0;
    return buf;
}

/* The turned blocks as version 16 kept them: a count, then x, y, z and the
 * face for each. From version 18 the count is 0: the turn is in the form. */
static void put_turned(Bytes* out, int d) {
    static Facing turned[MAX_FACINGS];
    uint32_t n = save_as_old && save_as_old < 18 ? (uint32_t)turned_of(d, turned, MAX_FACINGS) : 0;
    bytes_put(out, &n, sizeof n);
    for (uint32_t i = 0; i < n; i++) {
        int16_t at[4] = {turned[i].x, turned[i].y, turned[i].z, turned[i].face};
        bytes_put(out, at, sizeof at);
    }
}

/* What an earlier version listed as turned becomes the turn of those
 * blocks' forms, in the place the rules act in. */
static void turned_into_forms(const Facing* turned, int count) {
    for (int i = 0; i < count; i++)
        if (turned[i].used && block_at(turned[i].x, turned[i].y, turned[i].z) != AIR)
            set_facing(turned[i].x, turned[i].y, turned[i].z, turned[i].face);
}

/* ---- The rest of a save: what is not blocks ------------------------------ */

static void put_chests(Bytes* out, const Chest* kept);
static int take_chests(Cursor* c, Chest* kept);

/* The owner's inventory's bytes as this save is written: a count for each
 * id, the first 96 of them for an older version (the tests). */
static size_t saved_inventory_bytes(void) {
    return (size_t)(save_as_old && save_as_old < 38 ? THINGS_BEFORE_38 : THING_TYPES) * sizeof(uint16_t);
}

/* What versions 3 to 13 kept after the blocks, and version 14 keeps as one
 * piece: the owner's inventory, the SurvivalSave, the chests, the turned
 * blocks, the things lying about and the other players. */
static void encode_rest(Bytes* out, const PlayerSave* o) {
    const Chest* kept = chests_in[0]; /* the world's, whichever dimension the rules are acting in */
    SurvivalSave sv = {sizeof sv, o->food, o->warmth, o->health, tools_taken, daily_day, {daily_taken[0], daily_taken[1]}, {0}, {helped[0], helped[1]}, caio_found_at,
                       {o->bag_at[0], o->bag_at[1], o->bag_at[2], o->bag_at[3]}, {0}, {{0}}, {0}};
    memcpy(sv.lit_at, lit_at, sizeof sv.lit_at);
    memcpy(sv.bag, o->bag, sizeof sv.bag);
    memcpy(sv.bag_more, o->bag_more, sizeof sv.bag_more);
    memcpy(sv.fire_made, fire_made, sizeof sv.fire_made);
    int narrow = save_as_old && save_as_old < 38; /* an older version: counts of the first 96 ids */
    uint16_t carried[THING_TYPES];
    for (int t = 0; t < THING_TYPES; t++) carried[t] = *kept_inventory((PlayerSave*)o, t);
    bytes_put(out, carried, saved_inventory_bytes());
    if (narrow) sv.size = (uint32_t)SURVIVAL_BEFORE_38;
    bytes_put(out, &sv, sv.size);
    put_chests(out, kept);
    put_turned(out, 0);
    uint32_t drops_kept = (uint32_t)drops_count();
    bytes_put(out, &drops_kept, sizeof drops_kept);
    for (int i = 0; i < MAX_DROPS; i++) {
        if (!drops[i].n) continue;
        int16_t what[2] = {drops[i].thing, drops[i].n};
        float at[3] = {drops[i].x, drops[i].y, drops[i].z};
        bytes_put(out, what, sizeof what);
        bytes_put(out, at, sizeof at);
    }
    /* The other players this world knows: those seated were kept by save_world. */
    int homes = !save_as_old || save_as_old >= 26; /* an older version's has none */
    PlayersSave ps = {sizeof ps, narrow ? (uint32_t)PLAYER_BEFORE_38 : sizeof(PlayerSave), owner_id, {0}, 0, 0, o->notes_read, homes ? o->home : 0};
    memcpy(ps.owner_name, o->name, sizeof ps.owner_name);
    for (int i = 0; i < known_count; i++) ps.count += known[i].id != 0;
    bytes_put(out, &ps, sizeof ps);
    for (int i = 0; i < known_count; i++)
        if (known[i].id) {
            PlayerSave r = known[i];
            if (!homes) r.home = 0;
            bytes_put(out, &r, ps.player_size);
        }
    uint32_t portal_kept[2] = {sizeof(Portal), 0};
    for (int i = 0; i < MAX_PORTALS; i++) portal_kept[1] += portals[i].used != 0;
    bytes_put(out, portal_kept, sizeof portal_kept);
    for (int i = 0; i < MAX_PORTALS; i++)
        if (portals[i].used) bytes_put(out, &portals[i], sizeof portals[i]);
    HavenSave hs = {sizeof hs, {haven_x, haven_y, haven_z}};
    bytes_put(out, &hs, sizeof hs);
    BeaconSave bs = {sizeof bs, {0}, {0}, {0}};
    for (int k = 0; k < SAVED_BEACONS; k++) {
        bs.level[k] = (uint8_t)beacon_level[k];
        bs.grew_at[k] = beacon_grew_at[k];
    }
    bytes_put(out, &bs, sizeof bs);
    PlansSave pls = {sizeof pls, (uint32_t)plans_encode(NULL)};
    uint8_t* plans = pls.bytes ? malloc(pls.bytes) : NULL;
    if (pls.bytes && !plans) pls.bytes = 0; /* nothing kept rather than half */
    if (plans) plans_encode(plans);
    bytes_put(out, &pls, sizeof pls);
    if (plans) bytes_put(out, plans, pls.bytes);
    free(plans);
    /* Saved as an older version (the tests), no more than it could hold. */
    uint32_t most = save_as_old && save_as_old < 27 ? LAMPPOSTS_BEFORE_27 : LAMPPOSTS_MOST;
    LamppostsSave ls = {sizeof ls, sizeof(LamppostRecord), 0};
    for (int i = 0; i < LAMPPOSTS_MOST; i++) ls.count += lamppost_here[i] != 0;
    if (ls.count > most) ls.count = most;
    bytes_put(out, &ls, sizeof ls);
    for (int i = 0, put = 0; i < LAMPPOSTS_MOST && put < (int)ls.count; i++) {
        if (!lamppost_here[i]) continue;
        put++;
        int people = homes && lamppost_people[i] > 0 ? (lamppost_people[i] < 255 ? lamppost_people[i] : 255) : 0;
        LamppostRecord lr = {{lamppost_x[i], lamppost_y[i], lamppost_z[i]}, (uint8_t)lamppost_level[i], (uint8_t)people, {0}, lamppost_grew_at[i]};
        bytes_put(out, &lr, sizeof lr);
    }
    LandSave lds = {sizeof lds, (uint32_t)land_encode(NULL)};
    uint8_t* land = lds.bytes ? malloc(lds.bytes) : NULL;
    if (lds.bytes && !land) lds.bytes = 0; /* nothing kept rather than half */
    if (land) land_encode(land);
    bytes_put(out, &lds, sizeof lds);
    if (land) bytes_put(out, land, lds.bytes);
    free(land);
    if (save_as_old && save_as_old < 28) return;
    ShapeSave shape = {sizeof shape, dims[0].height};
    bytes_put(out, &shape, sizeof shape);
    if (save_as_old && save_as_old < 30) return; /* saved as an older version (the tests): it had no society */
    SocietySave scs = {sizeof scs, (uint32_t)society_encode(NULL)};
    uint8_t* society = scs.bytes ? malloc(scs.bytes) : NULL;
    if (scs.bytes && !society) scs.bytes = 0; /* nothing kept rather than half */
    if (society) society_encode(society);
    bytes_put(out, &scs, sizeof scs);
    if (society) bytes_put(out, society, scs.bytes);
    free(society);
    if (save_as_old && save_as_old < 33) return; /* saved as an older version (the tests): nobody knew a word */
    VoiceSave vs = {sizeof vs, sizeof(VoiceMould), 0};
    for (int i = 0; i < VOICE_MOULDS_MOST; i++) vs.count += moulds[i].owner != 0;
    bytes_put(out, &vs, sizeof vs);
    for (int i = 0; i < VOICE_MOULDS_MOST; i++)
        if (moulds[i].owner) bytes_put(out, &moulds[i], sizeof moulds[i]);
    if (save_as_old && save_as_old < 34) return; /* saved as an older version (the tests): laid over the columns before */
    JournalSave js = {sizeof js, sizeof(JournalEntry), 0, 0};
    const Dim* w = &dims[0];
    FOR_SLOTS(w, ci, cj, s)
        if (s->journal && ci < w->chunks && cj < w->chunks) js.columns++, js.entries += s->journal->count;
    bytes_put(out, &js, sizeof js);
    FOR_SLOTS(w, ci, cj, s) {
        if (!s->journal || ci >= w->chunks || cj >= w->chunks) continue;
        JournalColumn jc = {(uint16_t)ci, (uint16_t)cj, s->journal->count, 0};
        bytes_put(out, &jc, sizeof jc);
        bytes_put(out, s->journal->at, (size_t)s->journal->count * sizeof(JournalEntry));
    }
    if (save_as_old && save_as_old < 35) return; /* saved as an older version (the tests): nobody had friends */
    PersonsSave pers = {sizeof pers, (uint32_t)land_persons_encode(NULL)};
    uint8_t* persons = malloc(pers.bytes);
    if (!persons) pers.bytes = 0; /* nothing kept rather than half */
    else land_persons_encode(persons);
    bytes_put(out, &pers, sizeof pers);
    if (persons) bytes_put(out, persons, pers.bytes);
    free(persons);
    if (save_as_old && save_as_old < 36) return; /* saved as an older version (the tests): no heat kept */
    LawsSave lws = {sizeof lws, (uint32_t)laws_encode(NULL)};
    uint8_t* laws = lws.bytes ? malloc(lws.bytes) : NULL;
    if (lws.bytes && !laws) lws.bytes = 0; /* nothing kept rather than half */
    if (laws) laws_encode(laws);
    bytes_put(out, &lws, sizeof lws);
    if (laws) bytes_put(out, laws, lws.bytes);
    free(laws);
    if (save_as_old && save_as_old < 37) return; /* saved as an older version (the tests): carvings as their cubes */
    PiecesSave pcs = {sizeof pcs, world_pieces.count - 2};
    bytes_put(out, &pcs, sizeof pcs);
    if (pcs.count) bytes_put(out, world_pieces.bits, (size_t)pcs.count * sizeof *world_pieces.bits);
    if (save_as_old && save_as_old < 39) return; /* saved as an older version (the tests): no pieces made by their steps */
    MadeSave mds = {sizeof mds, (uint32_t)made_encode(NULL)};
    uint8_t* made = malloc(mds.bytes);
    if (!made) mds.bytes = 0; /* nothing kept rather than half */
    else made_encode(made);
    bytes_put(out, &mds, sizeof mds);
    if (made) bytes_put(out, made, mds.bytes);
    free(made);
}

/* The rest of a save as read, before any of it becomes the game's. */
typedef struct {
    uint16_t carried[256];
    SurvivalSave sv;
    Chest kept[MAX_CHESTS];
    Facing turned[MAX_FACINGS];
    Drop lying[MAX_DROPS];
    PlayersSave ps;
    PlayerSave others[MAX_KNOWN];
    Portal portals[MAX_PORTALS]; /* version 20 */
    HavenSave haven;             /* version 21 */
    BeaconSave beacons;          /* version 22 */
    const uint8_t* plans;        /* version 23: plans_encode's bytes (NULL: none), in rest_plans */
    uint32_t plans_size;
    LamppostRecord lampposts[LAMPPOSTS_MOST]; /* version 24 */
    uint32_t lamppost_count;
    const uint8_t* land;                      /* version 25: land_encode's bytes (NULL: none), in rest_land */
    uint32_t land_size;
    int height;                               /* version 28: the world's (before, WY_BEFORE_28) */
    int terrain;                              /* the root's (TERRAIN_FIRST before there were roots) */
    const uint8_t* society;                   /* version 30: society_encode's bytes (NULL: none), in rest_society */
    uint32_t society_size;
    VoiceMould moulds[VOICE_MOULDS_MOST];     /* version 33 */
    uint32_t mould_count;
    const uint8_t* journals; /* version 34: each column's JournalColumn and entries (JournalEntry), checked */
    const uint8_t* made;     /* version 39: the pieces made by their steps (made_encode), not checked yet */
    uint32_t made_size;
    uint32_t journal_columns;
    const uint8_t* persons;                   /* version 35: land_persons_encode's bytes (NULL: none), in rest_persons */
    uint32_t persons_size;
    const uint8_t* laws;                      /* version 36: laws_encode's bytes (NULL: none), in rest_laws */
    uint32_t laws_size;
} SaveRest;

/* Reads the rest of a save of [version], whose inventory takes
 * inventory_size bytes. What that version did not keep is left as a world
 * without it has it. Returns 0 when the bytes are not that. */
static int decode_rest(Cursor* c, uint32_t version, uint32_t inventory_size, SaveRest* r) {
    int ok = 1;
    memset(r, 0, sizeof *r);
    r->sv = (SurvivalSave){0, MAX_FOOD, MAX_WARMTH, 10.0f, 0, 0, {0, 0}, {-1, -1, -1, -1, -1}, {0, 0}, -1, {0, 0, 0, 0}, {0},
                           {{0, -1, 0}, {0, -1, 0}, {0, -1, 0}, {0, -1, 0}, {0, -1, 0}}, {0}};
    SurvivalSave* sv = &r->sv;
    if (version >= 3) ok = inventory_size <= sizeof r->carried && cursor_take(c, r->carried, inventory_size);
    if (ok && version >= 6) {
        ok = cursor_take(c, &sv->size, sizeof sv->size) && sv->size >= sizeof sv->size && sv->size <= 4096;
        size_t rest = ok ? (sv->size < sizeof *sv ? sv->size : sizeof *sv) - sizeof sv->size : 0;
        ok = ok && cursor_take(c, (char*)sv + sizeof sv->size, rest);
        if (ok && sv->size > sizeof *sv) ok = cursor_skip(c, sv->size - sizeof *sv); /* a newer game's */
    }
    if (ok && version < 38) memset(r->sv.bag_more, 0, sizeof r->sv.bag_more); /* what an older record's end held, if anything */
    if (ok && version >= 10) ok = take_chests(c, r->kept);
    if (ok && version >= 11) {
        uint32_t facings_kept = 0;
        ok = cursor_take(c, &facings_kept, sizeof facings_kept) && facings_kept <= MAX_FACINGS;
        for (uint32_t i = 0; ok && i < facings_kept; i++) {
            int16_t at[4];
            ok = cursor_take(c, at, sizeof at);
            int face = at[3] & 0xFF;
            if (ok) r->turned[i] = (Facing){at[0], at[1], at[2], (uint8_t)face, face != 4 && face <= 5 && face != 2 && face != 3};
        }
    }
    if (ok && version >= 12) {
        uint32_t drops_kept = 0;
        ok = cursor_take(c, &drops_kept, sizeof drops_kept) && drops_kept <= MAX_DROPS;
        for (uint32_t i = 0; ok && i < drops_kept; i++) {
            int16_t what[2];
            float at[3];
            ok = cursor_take(c, what, sizeof what) && cursor_take(c, at, sizeof at);
            int fine = ok && what[0] > AIR && what[0] < THING_TYPES && what[1] > 0 && what[1] <= STACK && at[0] >= 0 &&
                       at[0] < MAX_W && at[2] >= 0 && at[2] < MAX_W && at[1] >= 0 && at[1] <= WY_MOST;
            /* A thing whose mod is gone, or nonsense, is left out. */
            if (fine && !(what[0] < BLOCK_TYPES || (what[0] >= ITEM_BASE && what[0] < ITEM_END) || is_mod_thing(what[0]))) fine = 0;
            if (fine) r->lying[i] = (Drop){at[0], at[1], at[2], 0, DROP_WAIT, what[0], what[1]};
        }
    }
    if (ok && version >= 13) {
        PlayersSave* ps = &r->ps;
        /* Before version 17 both were shorter: what they lack stays zero. */
        size_t least = version >= 17 ? sizeof *ps : offsetof(PlayersSave, owner_notes);
        size_t least_player = version >= 38 ? sizeof(PlayerSave) : version >= 17 ? PLAYER_BEFORE_38 : offsetof(PlayerSave, notes_read);
        ok = cursor_take(c, &ps->size, sizeof ps->size) && ps->size >= least && ps->size <= 4096 &&
             cursor_take(c, (char*)ps + sizeof ps->size, (ps->size < sizeof *ps ? ps->size : sizeof *ps) - sizeof ps->size);
        if (ok && ps->size > sizeof *ps) ok = cursor_skip(c, ps->size - sizeof *ps); /* a newer game's */
        ok = ok && ps->player_size >= least_player && ps->player_size <= 65536 && ps->count <= MAX_KNOWN;
        size_t taken = ps->player_size < sizeof(PlayerSave) ? ps->player_size : sizeof(PlayerSave);
        for (uint32_t i = 0; ok && i < ps->count; i++) {
            PlayerSave* p = &r->others[i];
            memset(p, 0, sizeof *p);
            ok = cursor_take(c, p, taken) && p->id != 0;
            if (ok && ps->player_size > taken) ok = cursor_skip(c, ps->player_size - taken);
            p->name[PLAYER_NAME - 1] = 0;
        }
    }
    if (ok && version >= 20) {
        uint32_t kept[2] = {0, 0};
        ok = cursor_take(c, kept, sizeof kept) && kept[0] >= offsetof(Portal, target) && kept[0] <= 4096 && kept[1] <= MAX_PORTALS;
        size_t taken = kept[0] < sizeof(Portal) ? kept[0] : sizeof(Portal);
        for (uint32_t i = 0; ok && i < kept[1]; i++) {
            ok = cursor_take(c, &r->portals[i], taken);
            if (ok && kept[0] > taken) ok = cursor_skip(c, kept[0] - taken); /* a newer game's */
        }
    }
    r->haven = (HavenSave){sizeof r->haven, {0, -1, 0}};
    if (ok && version >= 21) {
        uint32_t size = 0;
        ok = cursor_take(c, &size, sizeof size) && size >= sizeof r->haven && size - sizeof size <= c->left &&
             cursor_take(c, r->haven.at, sizeof r->haven.at) && cursor_skip(c, size - sizeof r->haven);
    }
    r->beacons = (BeaconSave){sizeof r->beacons, {1, 1, 1, 1, 1}, {0}, {-1, -1, -1, -1, -1}};
    if (ok && version >= 22) {
        uint32_t size = 0;
        ok = cursor_take(c, &size, sizeof size) && size >= sizeof r->beacons && size - sizeof size <= c->left &&
             cursor_take(c, (char*)&r->beacons + sizeof size, sizeof r->beacons - sizeof size) &&
             cursor_skip(c, size - sizeof r->beacons);
    }
    /* The plans' bytes wait in rest_plans until the next save is read: not
     * every reading becomes the world (some only look). */
    static uint8_t* rest_plans;
    free(rest_plans);
    rest_plans = NULL;
    r->plans = NULL;
    r->plans_size = 0;
    if (ok && version >= 23) {
        PlansSave pls = {0, 0};
        ok = cursor_take(c, &pls.size, sizeof pls.size) && pls.size >= sizeof pls && pls.size - sizeof pls.size <= c->left &&
             cursor_take(c, &pls.bytes, sizeof pls.bytes) && cursor_skip(c, pls.size - sizeof pls) &&
             pls.bytes <= PLANS_SAVE_MOST && pls.bytes <= c->left;
        if (ok && pls.bytes) {
            rest_plans = malloc(pls.bytes);
            ok = rest_plans && cursor_take(c, rest_plans, pls.bytes);
            r->plans = ok ? rest_plans : NULL;
            r->plans_size = ok ? pls.bytes : 0;
        }
    }
    r->lamppost_count = 0;
    if (ok && version >= 24) {
        LamppostsSave ls = {0, 0, 0};
        ok = cursor_take(c, &ls.size, sizeof ls.size) && ls.size >= sizeof ls && ls.size - sizeof ls.size <= c->left &&
             cursor_take(c, &ls.record, sizeof ls - sizeof ls.size) && cursor_skip(c, ls.size - sizeof ls) &&
             ls.record >= sizeof(LamppostRecord) && ls.record <= 4096 &&
             ls.count <= (version >= 27 ? LAMPPOSTS_MOST : LAMPPOSTS_BEFORE_27);
        for (uint32_t i = 0; ok && i < ls.count; i++) {
            ok = cursor_take(c, &r->lampposts[i], sizeof r->lampposts[i]) && cursor_skip(c, ls.record - sizeof r->lampposts[i]);
        }
        r->lamppost_count = ok ? ls.count : 0;
    }
    static uint8_t* rest_land; /* as rest_plans */
    free(rest_land);
    rest_land = NULL;
    r->land = NULL;
    r->land_size = 0;
    if (ok && version >= 25) {
        LandSave lds = {0, 0};
        ok = cursor_take(c, &lds.size, sizeof lds.size) && lds.size >= sizeof lds && lds.size - sizeof lds.size <= c->left &&
             cursor_take(c, &lds.bytes, sizeof lds.bytes) && cursor_skip(c, lds.size - sizeof lds) &&
             lds.bytes <= LAND_SAVE_MOST && lds.bytes <= c->left;
        if (ok && lds.bytes) {
            rest_land = malloc(lds.bytes);
            ok = rest_land && cursor_take(c, rest_land, lds.bytes);
            r->land = ok ? rest_land : NULL;
            r->land_size = ok ? lds.bytes : 0;
        }
    }
    r->height = WY_BEFORE_28;
    if (ok && version >= 28) {
        ShapeSave shape = {0, 0};
        ok = cursor_take(c, &shape.size, sizeof shape.size) && shape.size >= sizeof shape && shape.size - sizeof shape.size <= c->left &&
             cursor_take(c, &shape.height, sizeof shape.height) && cursor_skip(c, shape.size - sizeof shape) &&
             shape.height >= SECTION && shape.height <= WY_MOST && shape.height % SECTION == 0;
        r->height = ok ? shape.height : WY_BEFORE_28;
    }
    static uint8_t* rest_society; /* as rest_plans */
    free(rest_society);
    rest_society = NULL;
    r->society = NULL;
    r->society_size = 0;
    if (ok && version >= 30) {
        SocietySave scs = {0, 0};
        ok = cursor_take(c, &scs.size, sizeof scs.size) && scs.size >= sizeof scs && scs.size - sizeof scs.size <= c->left &&
             cursor_take(c, &scs.bytes, sizeof scs.bytes) && cursor_skip(c, scs.size - sizeof scs) &&
             scs.bytes <= SOCIETY_SAVE_MOST && scs.bytes <= c->left;
        if (ok && scs.bytes) {
            rest_society = malloc(scs.bytes);
            ok = rest_society && cursor_take(c, rest_society, scs.bytes);
            r->society = ok ? rest_society : NULL;
            r->society_size = ok ? scs.bytes : 0;
        }
    }
    r->mould_count = 0;
    if (ok && version >= 33) {
        VoiceSave vs = {0, 0, 0};
        ok = cursor_take(c, &vs.size, sizeof vs.size) && vs.size >= sizeof vs && vs.size - sizeof vs.size <= c->left &&
             cursor_take(c, &vs.record, sizeof vs - sizeof vs.size) && cursor_skip(c, vs.size - sizeof vs) &&
             vs.record >= sizeof(VoiceMould) && vs.record <= 4096 && vs.count <= VOICE_MOULDS_MOST;
        for (uint32_t i = 0; ok && i < vs.count; i++)
            ok = cursor_take(c, &r->moulds[i], sizeof r->moulds[i]) && cursor_skip(c, vs.record - sizeof r->moulds[i]);
        r->mould_count = ok ? vs.count : 0;
    }
    static uint8_t* rest_journals; /* as rest_plans: each column's head and its entries, as this game's records */
    free(rest_journals);
    rest_journals = NULL;
    r->journals = NULL;
    r->journal_columns = 0;
    if (ok && version >= 34) {
        JournalSave js = {0, 0, 0, 0};
        ok = cursor_take(c, &js.size, sizeof js.size) && js.size >= sizeof js && js.size - sizeof js.size <= c->left &&
             cursor_take(c, &js.record, sizeof js - sizeof js.size) && cursor_skip(c, js.size - sizeof js) &&
             js.record >= sizeof(JournalEntry) && js.record <= 64 && js.entries <= JOURNAL_WORLD_MOST && js.columns <= js.entries;
        size_t whole = (size_t)js.columns * sizeof(JournalColumn) + (size_t)js.entries * sizeof(JournalEntry);
        if (ok && whole) ok = (rest_journals = malloc(whole)) != NULL;
        size_t at = 0, entries = 0;
        for (uint32_t k = 0; ok && k < js.columns; k++) {
            JournalColumn jc;
            ok = cursor_take(c, &jc, sizeof jc) && jc.zero == 0 && jc.count >= 1 && jc.count <= JOURNAL_COLUMN_MOST &&
                 entries + jc.count <= js.entries;
            if (!ok) break;
            memcpy(rest_journals + at, &jc, sizeof jc);
            at += sizeof jc;
            for (uint32_t e = 0; ok && e < jc.count; e++) {
                ok = cursor_take(c, rest_journals + at, sizeof(JournalEntry)) && cursor_skip(c, js.record - sizeof(JournalEntry));
                at += sizeof(JournalEntry);
            }
            entries += jc.count;
        }
        ok = ok && entries == js.entries;
        r->journals = ok ? rest_journals : NULL;
        r->journal_columns = ok ? js.columns : 0;
    }
    static uint8_t* rest_persons; /* as rest_plans */
    free(rest_persons);
    rest_persons = NULL;
    r->persons = NULL;
    r->persons_size = 0;
    if (ok && version >= 35) {
        PersonsSave ps = {0, 0};
        ok = cursor_take(c, &ps.size, sizeof ps.size) && ps.size >= sizeof ps && ps.size - sizeof ps.size <= c->left &&
             cursor_take(c, &ps.bytes, sizeof ps.bytes) && cursor_skip(c, ps.size - sizeof ps) && ps.bytes <= PERSONS_SAVE_MOST &&
             ps.bytes <= c->left;
        if (ok && ps.bytes) {
            rest_persons = malloc(ps.bytes);
            ok = rest_persons && cursor_take(c, rest_persons, ps.bytes);
            r->persons = ok ? rest_persons : NULL;
            r->persons_size = ok ? ps.bytes : 0;
        }
    }
    static uint8_t* rest_laws; /* as rest_plans */
    free(rest_laws);
    rest_laws = NULL;
    r->laws = NULL;
    r->laws_size = 0;
    if (ok && version >= 36) {
        LawsSave lws = {0, 0};
        ok = cursor_take(c, &lws.size, sizeof lws.size) && lws.size >= sizeof lws && lws.size - sizeof lws.size <= c->left &&
             cursor_take(c, &lws.bytes, sizeof lws.bytes) && cursor_skip(c, lws.size - sizeof lws) &&
             lws.bytes <= LAWS_SAVE_BYTES && lws.bytes <= c->left;
        if (ok && lws.bytes) {
            rest_laws = malloc(lws.bytes);
            ok = rest_laws && cursor_take(c, rest_laws, lws.bytes);
            r->laws = ok ? rest_laws : NULL;
            r->laws_size = ok ? lws.bytes : 0;
        }
    }
    /* The pieces of carvings, into the dictionary the save is read by
     * (pieces, load_world's own until the save is found whole): each one
     * once, in its number's order. */
    pieces_clear(pieces);
    if (ok && version >= 37) {
        PiecesSave pcs = {0, 0};
        ok = cursor_take(c, &pcs.size, sizeof pcs.size) && pcs.size >= sizeof pcs && pcs.size - sizeof pcs.size <= c->left &&
             cursor_take(c, &pcs.count, sizeof pcs.count) && cursor_skip(c, pcs.size - sizeof pcs) && pcs.count <= PIECES_MOST &&
             (size_t)pcs.count * sizeof(uint64_t) <= c->left;
        for (uint32_t k = 0; ok && k < pcs.count; k++) {
            uint64_t bits = 0;
            ok = cursor_take(c, &bits, sizeof bits) && piece_of(pieces, bits) == k + 2; /* none twice, none empty or full */
        }
    }
    static uint8_t* rest_made; /* as rest_plans */
    free(rest_made);
    rest_made = NULL;
    r->made = NULL;
    r->made_size = 0;
    if (ok && version >= 39) {
        MadeSave mds = {0, 0};
        ok = cursor_take(c, &mds.size, sizeof mds.size) && mds.size >= sizeof mds && mds.size - sizeof mds.size <= c->left &&
             cursor_take(c, &mds.bytes, sizeof mds.bytes) && cursor_skip(c, mds.size - sizeof mds) && mds.bytes <= MADE_SAVE_MOST &&
             mds.bytes <= c->left;
        if (ok && mds.bytes) {
            rest_made = malloc(mds.bytes);
            ok = rest_made && cursor_take(c, rest_made, mds.bytes);
            r->made = ok ? rest_made : NULL;
            r->made_size = ok ? mds.bytes : 0;
        }
    }
    return ok;
}

/* The journals of a save (SaveRest.journals) laid into the world's slots
 * as the save is opened: only what can be one (a column the save keeps,
 * a simple block, a form that is no carving, inside the world's height);
 * the rest is told and left out. */
static void journals_loaded(const SaveRest* r) {
    const uint8_t* at = r->journals;
    int left_out = 0;
    for (uint32_t k = 0; at && k < r->journal_columns; k++) {
        JournalColumn jc;
        memcpy(&jc, at, sizeof jc);
        at += sizeof jc;
        int kept = jc.ci < world_chunks && jc.cj < world_chunks && !slot_seen(this_dim, jc.ci, jc.cj)->fresh &&
                   !slot_air(slot_seen(this_dim, jc.ci, jc.cj));
        for (int e = 0; e < jc.count; e++, at += sizeof(JournalEntry)) {
            JournalEntry je;
            memcpy(&je, at, sizeof je);
            int fits = kept && je.zero == 0 && je.y < WY && journal_fits(je.block) && form_known(je.form) &&
                       !form_carved(je.form) && (je.block != AIR || je.form == 0);
            if (!fits || !journal_note(this_dim, jc.ci, jc.cj, je.xz / CHUNK, je.y, je.xz % CHUNK, je.block, je.form)) left_out++;
        }
    }
    if (left_out) printf("blocks: %d blocks of the save's journals could not be kept\n", left_out);
}

static void dims_reset(void); /* dims.c */
static int portals_sane(Portal* list); /* portals.c */

/* The blocks of a save while it is read: each chunk it keeps, where in
 * the file (disk) and what gives light in it; or, for a save of before
 * version 14 (no pieces), its bytes (encode_column, malloc'd). A chunk the
 * save keeps none of, nobody had been near. */
typedef struct {
    uint16_t ci, cj;
    Piece disk;
    uint8_t* bytes;
    uint32_t size;
    uint16_t lights;
} ReadChunk;
static ReadChunk* read_chunks;
static int read_count, read_most;

static void read_chunks_clear(void) {
    for (int k = 0; k < read_count; k++) free(read_chunks[k].bytes);
    read_count = 0;
}

/* Keeps chunk ci, cj of the save being read: on the disk at [disk], or (no
 * disk) as [bytes]. */
static int read_chunk_keep(int ci, int cj, Piece disk, const uint8_t* bytes, size_t size) {
    if (read_count == read_most) {
        int most = read_most ? read_most * 2 : 256;
        ReadChunk* more = realloc(read_chunks, (size_t)most * sizeof *more);
        if (!more) return 0;
        read_chunks = more;
        read_most = most;
    }
    ReadChunk c = {(uint16_t)ci, (uint16_t)cj, disk, NULL, (uint32_t)size, (uint16_t)column_bytes_lights(bytes, size)};
    if (!(c.bytes = malloc(size ? size : 1))) return 0; /* the world opens whole in memory; what is far leaves under a ceiling (memory.c) */
    memcpy(c.bytes, bytes, size);
    read_chunks[read_count++] = c;
    return 1;
}

/* A save that was read whole and found good becomes the game's: the
 * blocks (read_chunks, which are the world's from here on), the owner and
 * the other players, and all the rest. The columns stay as the save kept
 * them until something touches them. */
static void world_loaded(const SaveHeader* h, SaveRest* r) {
    const SurvivalSave* sv = &r->sv;
    dims_reset(); /* a save is the world's, with everyone in it; the places that waited are gone */
    dim_free_blocks(this_dim);
    world_chunks = h->chunks;
    this_dim->height = r->height;
    world_shape(r->terrain ? r->terrain : TERRAIN_FIRST);
    dim_seed(this_dim); /* what the save does not keep, nobody had been near: the seed makes it */
    world_seed = h->seed;
    /* (dim_free_blocks made it another world: world_made, which saved_file.made already says) */
    for (int k = 0; k < read_count; k++) { /* the others, nobody had been near: fresh */
        ReadChunk* c = &read_chunks[k];
        Slot* s = slot_for(this_dim, c->ci, c->cj);
        s->packed = c->bytes;
        s->packed_size = c->size;
        s->disk = c->disk;
        s->lights = c->lights;
        s->fresh = 0;
        c->bytes = NULL;
    }
    /* The owner: the header's player. */
    PlayerSave* o = &owner_kept;
    reset_known_players();
    owner_id = r->ps.owner_id;
    o->id = r->ps.owner_id;
    r->ps.owner_name[PLAYER_NAME - 1] = 0;
    memcpy(o->name, r->ps.owner_name, sizeof o->name);
    o->x = h->x; o->y = h->y; o->z = h->z;
    o->yaw = h->yaw; o->pitch = h->pitch;
    if (h->version >= 3)
        for (int b = 0; b < THING_TYPES; b++) *kept_inventory(o, b) = r->carried[b];
    if (h->version >= 6) {
        o->food = sv->food;
        o->warmth = sv->warmth;
        o->health = sv->health;
        tools_taken = sv->tools_taken;
        daily_day = sv->daily_day;
        daily_taken[0] = sv->daily_taken[0];
        daily_taken[1] = sv->daily_taken[1];
    }
    for (int k = 0; k < SAVED_BEACONS; k++) lit_at[k] = sv->lit_at[k] >= 0 && sv->lit_at[k] < 1e7f ? sv->lit_at[k] : -1;
    memcpy(chests, r->kept, sizeof chests);
    memcpy(portals, r->portals, sizeof portals);
    portals_sane(portals); /* what cannot be a portal is not kept */
    haven_x = r->haven.at[0];
    haven_y = r->haven.at[1];
    haven_z = r->haven.at[2];
    if (haven_y < 1 || haven_y >= WY - 6 || haven_x < 0 || haven_z < 0 || haven_x >= WX || haven_z >= WZ) haven_y = -1;
    memset(lamppost_here, 0, sizeof lamppost_here);
    wards_changes++; /* the zone map and the mist follow (zones.c) */
    for (uint32_t i = 0, n = 0; i < r->lamppost_count && i < LAMPPOSTS_MOST; i++) { /* only what can be one */
        const LamppostRecord* lr = &r->lampposts[i];
        if (lr->at[0] < 0 || lr->at[0] >= WX || lr->at[1] < 0 || lr->at[1] >= WY || lr->at[2] < 0 || lr->at[2] >= WZ || lr->level > 4)
            continue;
        lamppost_here[n] = 1;
        lamppost_x[n] = lr->at[0], lamppost_y[n] = lr->at[1], lamppost_z[n] = lr->at[2];
        lamppost_level[n] = lr->level;
        lamppost_people[n] = h->version >= 26 ? lr->people : 0; /* before, nobody lived by one */
        lamppost_grew_at[n] = lr->grew_at >= 0 && lr->grew_at < 1e9f ? lr->grew_at : -1;
        n++;
    }
    reset_land(); /* the save's land, or all of it free */
    if (r->land && !land_decode(r->land, r->land_size)) printf("blocks: some of the land of the save did not hold together\n");
    if (r->persons && !land_persons_decode(r->persons, r->persons_size)) printf("blocks: some friends of the save did not hold together\n");
    reset_society(); /* the save's people, or those counted by each Lamp-post before version 30 */
    if (h->version < 30) society_from_counts();
    else if (r->society && !society_decode(r->society, r->society_size)) printf("blocks: the society of the save did not hold together\n");
    journals_loaded(r); /* what was put in the columns while they waited (world.c, Journal) */
    if (r->made && !made_decode(r->made, r->made_size)) /* (dim_free_blocks let go of the world's before) */
        printf("blocks: the pieces made in the save did not hold together\n");
    reset_voice(); /* the words the survivors know, only those that can be one */
    for (uint32_t i = 0, n = 0; i < r->mould_count; i++) {
        const VoiceMould* m = &r->moulds[i];
        int means = m->kind == MEANS_INTENT ? m->meaning > VOICE_NONE && m->meaning < VOICE_HUH : m->kind == MEANS_THING && m->meaning < THING_TYPES;
        if (m->owner && means && m->frames >= 1 && m->frames <= MOULD_FRAMES) moulds[n++] = *m;
    }
    /* The world's heat and closed spaces (laws.c, pressure.c): dims_reset
     * above left them at the air's; the blocks are read by now. */
    if (r->laws && !laws_decode(r->laws, r->laws_size)) printf("blocks: some of the heat of the save did not hold together\n");
    reset_plans(); /* the save's, and only those */
    if (r->plans && !plans_decode(r->plans, r->plans_size)) printf("blocks: some plans of the save did not hold together\n");
    for (int k = 0; k < SAVED_BEACONS; k++) { /* what no game could have kept becomes the first level */
        int level = r->beacons.level[k];
        float at = r->beacons.grew_at[k];
        beacon_level[k] = level >= 1 && level <= 4 ? level : 1;
        beacon_grew_at[k] = at >= 0 && at < 1e9f ? at : -1;
    }
    turned_into_forms(r->turned, MAX_FACINGS); /* the blocks are the world's by now */
    memcpy(drops, r->lying, sizeof drops);
    helped[0] = sv->helped[0];
    helped[1] = sv->helped[1];
    caio_found_at = sv->caio_found_at >= 0 && sv->caio_found_at < 1e7f ? sv->caio_found_at : -1;
    memcpy(o->bag_at, sv->bag_at, sizeof o->bag_at);
    memcpy(o->bag, sv->bag, sizeof o->bag);
    memcpy(o->bag_more, sv->bag_more, sizeof o->bag_more);
    /* The notes each player has read: before version 17, those found in the world. */
    uint32_t world_notes = h->version >= 5 ? h->goal_flags >> NOTE_SHIFT : 0;
    o->notes_read = h->version >= 17 ? r->ps.owner_notes : world_notes;
    o->home = h->version >= 26 ? r->ps.owner_home : 0; /* before, everyone woke at the start */
    for (uint32_t i = 0; i < r->ps.count; i++) {
        if (h->version < 17) r->others[i].notes_read = world_notes;
        if (h->version < 26) r->others[i].home = 0;
        known[known_count++] = r->others[i];
    }
    if (!shared_world) { /* played alone: the owner sits down */
        seat_restore(&seats[0], o);
        if (owner_id) seats[0].id = owner_id;
        memcpy(seats[0].name, o->name, sizeof seats[0].name);
    }
    memcpy(fire_made, sv->fire_made, sizeof fire_made);
    if (h->version >= 4) {
        play_seconds = h->play_seconds >= 0 ? h->play_seconds : 0;
        goal_flags = h->goal_flags;
        done_seconds = h->done_seconds;
    }
    if (h->version >= 2 && h->time_of_day >= 0 && h->time_of_day < 1) {
        day_time = h->time_of_day;
        day_count = h->days;
    }
}

/* ---- The save in pieces (versions 14 to 16) ------------------------------- */

/* A file of these versions is one file, changed in place:
 *
 *   0               the SaveHeader, for whoever lists worlds (BlocksWorlds.kt);
 *                   the game itself believes the root's copy
 *   SAVE_ROOT_AT    two SaveRoots, each in a block of the file of its own
 *   SAVE_PIECES_AT  the pieces: each chunk's blocks (encode_column), the
 *                   index (a Piece for every chunk, chunk i, j at
 *                   [i * chunks + j]), the rest (encode_rest) and, from
 *                   version 15, each place that waits and their table.
 *                   From version 16 a chunk nobody has been near has no
 *                   piece (its Piece in the index is all zero): it is
 *                   made from the seed when someone gets there
 *
 * A root says where the index and the rest are, and the index where each
 * chunk is; every piece goes with the hash of its bytes. The root with
 * the larger generation whose hash is right is the save.
 *
 * A save never writes over a piece the last save uses: a chunk that
 * changed, the index and the rest go to room nothing uses (left by pieces
 * of saves before the last, or at the end), then the file is flushed to
 * the disk, and only then the new root is written, over the older of the
 * two. If the game is killed at any point the file is the last save,
 * whole: before the new root is whole it does not count, and after it
 * everything it points at is already on the disk. Chunks whose bytes did
 * not change are not written again.
 *
 * A file that is not this (none yet, an earlier version, another world's)
 * is not changed in place: the whole save is written beside it and takes
 * its place only when complete, and an earlier version's file is first
 * kept as <save>.old. */
#define SAVE_ROOT_MAGIC 0x52425048u /* "HPBR" */
#define SAVE_BLOCK 4096
#define SAVE_ROOT_AT(slot) (SAVE_BLOCK * (1 + (slot)))
#define SAVE_PIECES_AT (SAVE_BLOCK * 3)
#define SAVE_FILE_MAX 0x7fff0000u /* offsets fit a long everywhere */
#define SAVE_REST_MAX (16u << 20)
#define SAVE_PLACE_MAX (16u << 20)
/* The terrain a world's seed makes, should how it is made ever change:
 * kept so that a world can go on being made the way it began. */
#define SAVE_TERRAIN 1 /* the first; world_terrain (world.c) is what a save writes */

/* (Piece: world.c, which keeps where each chunk of the world is in its save.) */

typedef struct {
    uint32_t magic, size; /* SAVE_ROOT_MAGIC, and the root's bytes: SAVE_ROOT_14 or sizeof(SaveRoot) */
    uint64_t generation;  /* one more at each save */
    SaveHeader header;    /* the world's header as of this save */
    Piece index, rest;
    uint32_t end;         /* where the last piece ends */
    uint32_t terrain;     /* SAVE_TERRAIN */
    Piece places;         /* version 15: the table of the places that wait (SavedPlace each); size 0: none */
    uint64_t hash;        /* of the root's bytes before this (in version 14 it came right after terrain) */
} SaveRoot;
#define SAVE_ROOT_14 128 /* a version 14 root: no places, the hash in their place */

/* Version 15: a place that waits, in the root's table. */
typedef struct {
    int32_t kind, id, chunks; /* DIM_*, which of its kind, its side */
    uint32_t zero;
    Piece data;               /* the place (place_pack) */
} SavedPlace;

/* ---- The places that wait ------------------------------------------------ */

/* A place made to stay (dim_make with keep: a lab) that nobody is in does
 * not take a dimension: it waits here, as the bytes a save keeps it in,
 * until someone goes there again (dim_open, dims.c). A save writes those
 * bytes and a loaded world brings them back, so the place is found as it
 * was left, in this game or the next.
 *
 * The bytes (place_pack): a 32-bit size and that many bytes of state, then
 * each chunk's column as a 16-bit size and its bytes (encode_column), chunk
 * i, j at [i * chunks + j]; a column of more than PLACE_COLUMN_LONG bytes (a
 * place's is WY_BEFORE_28 high: only one whose blocks and forms change at
 * nearly every cell and that keeps more carvings of 16 than once fitted)
 * has PLACE_COLUMN_LONG for its size and its 32-bit size after it, a mark
 * no column written before could have. The state: the blocks turned (a count, then
 * four 16-bit numbers each, as in the world's own save), the chests (a
 * count, then each as there), and what the place's kind keeps of its own:
 * a 32-bit size and its bytes, written and read by the kind's SaveKeeper. */
/* The most places made to stay a world has, waiting or open (dim_make
 * makes no new one past it): what the table of places in a save holds.
 * Every build reads as many, whatever it may have open at once. */
#define MAX_WAITING (256 + MAX_DIMS)
typedef struct {
    int used, kind, id, chunks;
    uint8_t* data;
    size_t size;
} Waiting;
static Waiting waiting[MAX_WAITING];

/* What a kind of place keeps of its own in a save, besides blocks, turned
 * blocks and chests (a lab: its generators, say). Both are called with the
 * rules acting in the place. A kind with nothing of its own leaves them
 * NULL; bytes that no keeper reads are kept as they came. */
typedef struct {
    void (*keep)(Bytes* out);
    int (*restore)(Cursor* in); /* 0: these are not bytes this kind wrote */
} SaveKeeper;
static SaveKeeper save_keepers[DIM_KINDS];

static Waiting* waiting_find(int kind, int id) {
    for (int i = 0; i < MAX_WAITING; i++)
        if (waiting[i].used && waiting[i].kind == kind && waiting[i].id == id) return &waiting[i];
    return NULL;
}

/* The places made to stay, waiting or open (the world is not one of them). */
static int places_kept(void) {
    int n = 0;
    for (int i = 0; i < MAX_WAITING; i++) n += waiting[i].used != 0;
    for (int d = 1; d < MAX_DIMS; d++) n += dims[d].used && dims[d].keep;
    return n;
}

static void waiting_clear(void) {
    for (int i = 0; i < MAX_WAITING; i++) free(waiting[i].data);
    memset(waiting, 0, sizeof waiting);
}

/* Chests as a save keeps them: how many, then each one's place and its
 * counts by id. Before version 38 each held THINGS_BEFORE_38 counts; from 38
 * the count of chests has CHESTS_WIDE set and each says how many counts
 * follow, so a place's bytes read the same whatever save they came in. */
#define CHESTS_WIDE 0x80000000u
static void put_chests(Bytes* out, const Chest* kept) {
    int narrow = save_as_old && save_as_old < 38;
    uint32_t n = 0;
    for (int i = 0; i < MAX_CHESTS; i++) n += kept[i].used != 0;
    uint32_t head = n | (narrow ? 0 : CHESTS_WIDE);
    bytes_put(out, &head, sizeof head);
    uint16_t ids = narrow ? THINGS_BEFORE_38 : THING_TYPES;
    for (int i = 0; i < MAX_CHESTS; i++) {
        if (!kept[i].used) continue;
        int16_t at[3] = {kept[i].x, kept[i].y, kept[i].z};
        bytes_put(out, at, sizeof at);
        if (!narrow) bytes_put(out, &ids, sizeof ids);
        bytes_put(out, kept[i].count, ids * sizeof *kept[i].count);
    }
}

/* Reads what put_turned wrote into turned (MAX_FACINGS of them, emptied first). */
static int take_turned(Cursor* c, Facing* turned) {
    uint32_t n = 0;
    memset(turned, 0, MAX_FACINGS * sizeof *turned);
    int ok = cursor_take(c, &n, sizeof n) && n <= MAX_FACINGS;
    for (uint32_t i = 0; ok && i < n; i++) {
        int16_t at[4];
        ok = cursor_take(c, at, sizeof at);
        int face = at[3] & 0xFF;
        if (ok) turned[i] = (Facing){at[0], at[1], at[2], (uint8_t)face, face != 4 && face <= 5 && face != 2 && face != 3};
    }
    return ok;
}

/* Reads what put_chests wrote into kept (MAX_CHESTS of them, emptied first). */
static int take_chests(Cursor* c, Chest* kept) {
    uint32_t n = 0;
    memset(kept, 0, MAX_CHESTS * sizeof *kept);
    int ok = cursor_take(c, &n, sizeof n);
    int wide = (n & CHESTS_WIDE) != 0;
    n &= ~CHESTS_WIDE;
    ok = ok && n <= MAX_CHESTS;
    for (uint32_t i = 0; ok && i < n; i++) {
        Chest* k = &kept[i];
        int16_t at[3];
        uint16_t ids = THINGS_BEFORE_38;
        ok = cursor_take(c, at, sizeof at) && (!wide || cursor_take(c, &ids, sizeof ids));
        size_t taken = ids < THING_TYPES ? ids : THING_TYPES;
        ok = ok && cursor_take(c, k->count, taken * sizeof *k->count) && cursor_skip(c, (ids - taken) * sizeof *k->count); /* a newer game's */
        k->x = at[0];
        k->y = at[1];
        k->z = at[2];
        k->used = 1;
        for (int t = 0; t < THING_TYPES; t++)
            if (k->count[t] > MAX_CARRIED) k->count[t] = MAX_CARRIED;
    }
    return ok;
}

/* The size of a place's column (see above): out and back. */
#define PLACE_COLUMN_LONG 0xFFFF
static void place_column_size_put(Bytes* out, size_t size) {
    uint16_t n = size < PLACE_COLUMN_LONG ? (uint16_t)size : PLACE_COLUMN_LONG;
    bytes_put(out, &n, sizeof n);
    if (n == PLACE_COLUMN_LONG) {
        uint32_t whole = (uint32_t)size;
        bytes_put(out, &whole, sizeof whole);
    }
}
static int place_column_size_take(Cursor* c, size_t* size) {
    uint16_t n = 0;
    uint32_t whole = 0;
    if (!cursor_take(c, &n, sizeof n)) return 0;
    if (n == PLACE_COLUMN_LONG && !cursor_take(c, &whole, sizeof whole)) return 0;
    *size = n == PLACE_COLUMN_LONG ? whole : n;
    return *size <= c->left;
}

/* Place d as a save keeps it, added to out (see above). */
static void place_pack(int d, Bytes* out) {
    static uint8_t encoded[COLUMN_ENCODED_MAX];
    const Dim* m = &dims[d];
    Bytes state = {NULL, 0, 0, 0}, own = {NULL, 0, 0, 0};
    int was = here_i;
    here_i = d;
    put_turned(&state, d);
    put_chests(&state, chests_in[d]);
    if (m->kind > DIM_WORLD && m->kind < DIM_KINDS && save_keepers[m->kind].keep) save_keepers[m->kind].keep(&own);
    else bytes_put(&own, m->own, m->own_size);
    here_i = was;
    uint32_t own_size = (uint32_t)own.size, state_size;
    bytes_put(&state, &own_size, sizeof own_size);
    bytes_put(&state, own.data, own.size);
    state_size = (uint32_t)state.size;
    bytes_put(out, &state_size, sizeof state_size);
    bytes_put(out, state.data, state.size);
    out->failed = out->failed || state.failed || own.failed;
    free(state.data);
    free(own.data);
    for (int k = 0; k < m->chunks * m->chunks; k++) {
        size_t size = 0;
        const uint8_t* bytes = column_saved(m, k / m->chunks, k % m->chunks, encoded, &size);
        place_column_size_put(out, size);
        bytes_put(out, bytes, size);
    }
}

/* Whether data is a place of [chunks] a side as place_pack writes one. */
static int place_whole(const uint8_t* data, size_t size, int chunks) {
    static Column scratch;
    static Facing turned[MAX_FACINGS];
    static Chest kept[MAX_CHESTS];
    Cursor c = {data, size};
    uint32_t state_size = 0, own_size = 0;
    if (chunks < 1 || chunks > MAX_CHUNKS || !cursor_take(&c, &state_size, sizeof state_size) || state_size > c.left) return 0;
    Cursor state = {c.at, state_size};
    if (!take_turned(&state, turned) || !take_chests(&state, kept) || !cursor_take(&state, &own_size, sizeof own_size) ||
        own_size != state.left)
        return 0;
    cursor_skip(&c, state_size);
    for (int k = 0; k < chunks * chunks; k++) {
        size_t n = 0;
        if (!place_column_size_take(&c, &n) || !decode_column(c.at, n, &scratch) || scratch.sections * SECTION != WY_BEFORE_28) return 0;
        cursor_skip(&c, n);
    }
    return c.left == 0;
}

/* Puts a place that was waiting (data, whole) into dimension d, just made
 * for it: its blocks as they wait, its turned blocks and chests, and what
 * its kind kept. Returns 0 when memory ran out or the kind does not know
 * its own bytes: then d is not to be used. */
static int place_unpack(int d, const uint8_t* data, size_t size) {
    Dim* m = &dims[d];
    Cursor c = {data, size};
    uint32_t state_size = 0, own_size = 0;
    cursor_take(&c, &state_size, sizeof state_size);
    Cursor state = {c.at, state_size};
    cursor_skip(&c, state_size);
    static Facing turned[MAX_FACINGS];
    int ok = take_turned(&state, turned) && take_chests(&state, chests_in[d]) && cursor_take(&state, &own_size, sizeof own_size);
    if (ok && m->kind > DIM_WORLD && m->kind < DIM_KINDS && save_keepers[m->kind].restore) {
        int was = here_i;
        here_i = d;
        ok = save_keepers[m->kind].restore(&state);
        here_i = was;
    } else if (ok && own_size) {
        m->own = malloc(own_size);
        ok = m->own != NULL;
        if (ok) memcpy(m->own, state.at, own_size);
        m->own_size = ok ? own_size : 0;
    }
    for (int k = 0; ok && k < m->chunks * m->chunks; k++) {
        size_t n = 0;
        place_column_size_take(&c, &n); /* whole (place_whole) */
        uint8_t* packed = malloc(n ? n : 1);
        ok = packed != NULL;
        if (!ok) break;
        memcpy(packed, c.at, n);
        cursor_skip(&c, n);
        slot_for(m, k / m->chunks, k % m->chunks)->packed = packed;
        slot_for(m, k / m->chunks, k % m->chunks)->packed_size = n;
    }
    if (ok) { /* what a place kept before version 18 as turned, into its forms */
        int was = here_i;
        here_i = d;
        turned_into_forms(turned, MAX_FACINGS);
        here_i = was;
    }
    return ok;
}

/* The file of version 14 or later the world in memory was loaded from or
 * last saved to: what a save in place builds on. */
#define SAVE_PLACES (MAX_WAITING + MAX_DIMS)
static struct {
    char path[4096];
    SaveRoot root; /* generation 0: there is none */
    int slot;      /* which of the two roots it is */
    int made;      /* the world_made of the world in memory it is the file of (where its chunks are: Slot.disk) */
    FILE* reader;  /* it, open to read those chunks: one deleted or replaced by another program stays readable */
    SavedPlace places[SAVE_PLACES];
    int place_count;
} saved_file;

/* A piece of the file the world in memory was last loaded from or saved
 * to, into [to] (room for [most]): Slot.disk. */
static long file_size(FILE* f);
static int piece_read(FILE* f, long size, Piece p, uint8_t* to, size_t most);
static int disk_read(const Piece* p, uint8_t* to, size_t most) {
    if (!saved_file.root.generation || saved_file.made != world_made || !saved_file.reader) return 0;
    return piece_read(saved_file.reader, file_size(saved_file.reader), *p, to, most);
}

/* saved_file.reader: closed (before a file takes the place of the one at
 * its path: some systems will not replace a file that is open), or opened
 * again on saved_file.path. Unbuffered: what a save in place wrote since
 * is never read from an old copy. */
static void saved_reader_close(void) {
    if (saved_file.reader) fclose(saved_file.reader);
    saved_file.reader = NULL;
}
static void saved_reader_open(void) {
    saved_reader_close();
    if (!saved_file.root.generation || !(saved_file.reader = fopen(saved_file.path, "rb"))) return;
    setvbuf(saved_file.reader, NULL, _IONBF, 0);
}

/* For the tests: a save cut short, as when the game is killed while it
 * writes. After save_cut more bytes (-1: no limit) nothing reaches the
 * disk any more: no byte, no file taking another's place, no tidying up. */
static long save_cut = -1;
static int save_dead;
static long save_written; /* bytes written by saves so far */

static int file_put(FILE* f, long at, const void* data, size_t n) {
    if (save_dead) return 0;
    size_t may = n;
    if (save_cut >= 0) {
        if ((long)n > save_cut) {
            may = (size_t)save_cut;
            save_dead = 1;
        }
        save_cut -= (long)may;
    }
    if (fseek(f, at, SEEK_SET) != 0 || fwrite(data, 1, may, f) != may) return 0;
    save_written += (long)may;
    return may == n;
}

/* Everything written so far is on the disk when this returns 1. */
static int file_sync(FILE* f) { return !save_dead && fflush(f) == 0 && fsync(fileno(f)) == 0; }

static int file_into_place(const char* from, const char* to) { return !save_dead && replace_file(from, to) == 0; }

static long file_size(FILE* f) {
    if (fseek(f, 0, SEEK_END) != 0) return -1;
    return ftell(f);
}

/* Reads the root in a slot, of version 14 to 16. Returns 0 unless it is whole. */
static int root_read(FILE* f, int slot, SaveRoot* r) {
    if (fseek(f, SAVE_ROOT_AT(slot), SEEK_SET) != 0 || fread(r, sizeof *r, 1, f) != 1) return 0;
    if (r->magic != SAVE_ROOT_MAGIC || r->generation == 0) return 0;
    if (r->size == SAVE_ROOT_14 && r->header.version == 14) { /* the hash where the places are now */
        uint64_t hash;
        memcpy(&hash, (const char*)r + SAVE_ROOT_14 - sizeof hash, sizeof hash);
        if (hash != bytes_hash(r, SAVE_ROOT_14 - sizeof hash)) return 0;
        memset(&r->places, 0, sizeof r->places);
        r->hash = hash;
        return 1;
    }
    return r->size == sizeof *r && r->header.version >= 15 && r->header.version <= SAVE_VERSION &&
           r->hash == bytes_hash(r, offsetof(SaveRoot, hash));
}

/* Reads a piece into [to] (room for [most] bytes). Returns 0 unless it lies
 * inside the file, fits, and its bytes are the ones that were written. */
static int piece_read(FILE* f, long size, Piece p, uint8_t* to, size_t most) {
    if (p.size == 0 || p.size > most || p.at < SAVE_PIECES_AT || (uint64_t)p.at + p.size > (uint64_t)size) return 0;
    if (fseek(f, (long)p.at, SEEK_SET) != 0 || fread(to, 1, p.size, f) != p.size) return 0;
    return bytes_hash(to, p.size) == p.hash;
}

/* The places that wait as a save was read: not the game's yet. */
static struct {
    Waiting places[MAX_WAITING];
    SavedPlace table[MAX_WAITING];
    int count;
} read_places;

static void read_places_clear(void) {
    for (int i = 0; i < read_places.count; i++) free(read_places.places[i].data);
    read_places.count = 0;
}

/* Reads the table of places a root points at, and each place, into
 * read_places. Returns 0, with nothing kept, unless all are whole. */
static int places_read(FILE* f, long size, const SaveRoot* root) {
    read_places_clear();
    if (root->places.size == 0) return 1;
    size_t n = root->places.size / sizeof(SavedPlace);
    if (root->places.size % sizeof(SavedPlace) || n > MAX_WAITING ||
        !piece_read(f, size, root->places, (uint8_t*)read_places.table, sizeof read_places.table))
        return 0;
    for (size_t i = 0; i < n; i++) {
        const SavedPlace* p = &read_places.table[i];
        Waiting* w = &read_places.places[i];
        int ok = p->chunks >= 1 && p->chunks <= MAX_CHUNKS && p->data.size <= SAVE_PLACE_MAX && p->kind > DIM_WORLD;
        for (size_t k = 0; ok && k < i; k++) ok = read_places.table[k].kind != p->kind || read_places.table[k].id != p->id;
        uint8_t* data = ok ? malloc(p->data.size ? p->data.size : 1) : NULL;
        ok = ok && data && piece_read(f, size, p->data, data, p->data.size) && place_whole(data, p->data.size, p->chunks);
        if (!ok) {
            free(data);
            read_places_clear();
            return 0;
        }
        *w = (Waiting){1, p->kind, p->id, p->chunks, data, p->data.size};
        read_places.count++;
    }
    return 1;
}

/* Reads the save a root points at: the index into [index], the rest into
 * [r], the blocks into read_chunks, the places that wait into
 * read_places. Returns 0 unless every piece is there and whole. */
/* Version 28 lists the chunks a save keeps (until 27, a Piece for every
 * chunk, chunk i, j at [i * chunks + j], all zero for one it keeps none
 * of): those nobody has been near take nothing, however wide the world. */
typedef struct {
    uint16_t ci, cj;
    uint32_t zero;
    Piece piece;
} IndexEntry;

static int key_order(const void* a, const void* b) {
    uint32_t x = *(const uint32_t*)a, y = *(const uint32_t*)b;
    return x < y ? -1 : x > y;
}

/* Whether a version 28 list of [count] entries names each chunk of a
 * world [chunks] a side at most once, and none outside it: its keys
 * sorted, so as wide a world costs only as many as it lists. */
static int index_once(const uint8_t* index, size_t count, int chunks) {
    uint32_t* keys = malloc((count ? count : 1) * sizeof *keys);
    int ok = keys != NULL;
    for (size_t k = 0; ok && k < count; k++) {
        IndexEntry e;
        memcpy(&e, index + k * sizeof e, sizeof e);
        ok = e.ci < chunks && e.cj < chunks;
        keys[k] = (uint32_t)e.ci << 16 | e.cj;
    }
    if (ok) qsort(keys, count, sizeof *keys, key_order);
    for (size_t k = 1; ok && k < count; k++) ok = keys[k] != keys[k - 1];
    free(keys);
    return ok;
}

static int pieces_read(FILE* f, long size, const SaveRoot* root, SaveRest* r) {
    static uint8_t encoded[COLUMN_ENCODED_MAX];
    static Column scratch;
    const SaveHeader* h = &root->header;
    if (h->magic != SAVE_MAGIC || h->version < 14 || h->version > SAVE_VERSION || h->chunks < 4 || h->chunks > MAX_CHUNKS) return 0;
    size_t n = (size_t)h->chunks * h->chunks, listed = h->version >= 28 ? root->index.size / sizeof(IndexEntry) : n;
    size_t index_size = h->version >= 28 ? listed * sizeof(IndexEntry) : n * sizeof(Piece);
    if (root->index.size != index_size || listed > n || (h->version >= 28 && listed == 0 && root->index.size)) return 0;
    uint8_t* index = malloc(index_size ? index_size : 1);
    int ok = index && (index_size == 0 || piece_read(f, size, root->index, index, index_size));
    if (ok && h->version >= 28) ok = index_once(index, listed, h->chunks); /* each chunk listed once, inside the world */
    if (ok && root->rest.size > SAVE_REST_MAX) ok = 0;
    uint8_t* rest = ok ? malloc(root->rest.size ? root->rest.size : 1) : NULL;
    Cursor c = {rest, root->rest.size};
    ok = ok && rest && piece_read(f, size, root->rest, rest, root->rest.size) && decode_rest(&c, h->version, h->inventory_size, r);
    free(rest);
    r->terrain = (int)root->terrain;
    if (r->terrain != TERRAIN_FIRST && r->terrain != TERRAIN_GEOGRAPHY) ok = 0; /* a terrain this game cannot go on making */
    if (r->terrain == TERRAIN_GEOGRAPHY && r->height < SEA_GEOGRAPHY + 128) ok = 0;
    read_chunks_clear();
    for (size_t k = 0; ok && k < listed; k++) {
        int ci, cj;
        Piece p;
        if (h->version >= 28) {
            IndexEntry e;
            memcpy(&e, index + k * sizeof e, sizeof e);
            ci = e.ci, cj = e.cj, p = e.piece;
            ok = e.zero == 0 && p.size;
            if (!ok) break;
        } else {
            memcpy(&p, index + k * sizeof p, sizeof p);
            ci = (int)(k / h->chunks), cj = (int)(k % h->chunks);
            if (h->version >= 16 && p.size == 0) { /* nobody had been near it */
                ok = p.at == 0 && p.hash == 0;
                continue;
            }
        }
        /* Every chunk read and found whole now, though it stays on the disk until something touches it. */
        ok = piece_read(f, size, p, encoded, sizeof encoded) && decode_column(encoded, p.size, &scratch) &&
             scratch.sections * SECTION == r->height && read_chunk_keep(ci, cj, p, encoded, p.size);
    }
    free(index);
    return ok && places_read(f, size, root);
}

/* Room in the file that pieces take: kept in order, so that a new piece
 * goes in the first gap it fits. */
typedef struct {
    Piece* taken; /* grown as needed: as many as the chunks the save keeps */
    int count, most;
} Room;

/* Returns 0 when memory ran out (then nothing may be written: the room
 * taken would not be known). */
static int room_keep(Room* room, Piece p) {
    if (room->count == room->most) {
        int most = room->most ? room->most * 2 : 1024;
        Piece* more = realloc(room->taken, (size_t)most * sizeof *more);
        if (!more) return 0;
        room->taken = more;
        room->most = most;
    }
    int k = room->count++;
    while (k > 0 && room->taken[k - 1].at > p.at) {
        room->taken[k] = room->taken[k - 1];
        k--;
    }
    room->taken[k] = p;
    return 1;
}

/* Where a new piece of [size] bytes goes (taking that room), or 0 when the file would grow too large. */
static uint32_t room_take(Room* room, size_t size) {
    uint64_t at = SAVE_PIECES_AT;
    for (int k = 0; k < room->count; k++) {
        const Piece* t = &room->taken[k];
        if (t->at >= at && t->at - at >= size) break;
        if ((uint64_t)t->at + t->size > at) at = (uint64_t)t->at + t->size;
    }
    if (at + size > SAVE_FILE_MAX || !room_keep(room, (Piece){(uint32_t)at, (uint32_t)size, 0})) return 0;
    return (uint32_t)at;
}

/* Writes a piece where there is room, unless [old] (the last save's, if
 * any) already holds these very bytes. Returns 0 when it could not. */
static int piece_write(FILE* f, Room* room, const Piece* old, const void* data, size_t size, Piece* p) {
    uint64_t hash = bytes_hash(data, size);
    if (old && old->size == size && old->hash == hash) {
        *p = *old;
        return 1;
    }
    *p = (Piece){room_take(room, size), (uint32_t)size, hash};
    return p->at != 0 && file_put(f, (long)p->at, data, size);
}

/* Writes the places that wait, and those made to stay that someone is in
 * now, each as a piece of its own unless the last save holds the very
 * bytes; then their table. What was written goes to [table], *count and
 * root->places. */
static int places_write(FILE* f, Room* room, const SavedPlace* old_table, int old_count, const Piece* old_places,
                        SavedPlace* table, int* count, SaveRoot* root) {
    int ok = 1, n = 0;
    for (int i = 0; ok && i < MAX_WAITING + MAX_DIMS; i++) {
        Bytes made = {NULL, 0, 0, 0};
        const uint8_t* data;
        size_t size;
        int kind, id, chunks;
        if (i < MAX_WAITING) {
            const Waiting* w = &waiting[i];
            if (!w->used) continue;
            kind = w->kind; id = w->id; chunks = w->chunks;
            data = w->data;
            size = w->size;
        } else {
            int d = i - MAX_WAITING;
            if (d == 0 || !dims[d].used || !dims[d].keep) continue;
            kind = dims[d].kind; id = dims[d].id; chunks = dims[d].chunks;
            place_pack(d, &made);
            data = made.data;
            size = made.size;
            ok = !made.failed;
        }
        const Piece* old = NULL;
        for (int k = 0; k < old_count; k++)
            if (old_table[k].kind == kind && old_table[k].id == id) old = &old_table[k].data;
        table[n] = (SavedPlace){kind, id, chunks, 0, {0, 0, 0}};
        ok = ok && size <= SAVE_PLACE_MAX && piece_write(f, room, old, data, size, &table[n].data);
        n++;
        free(made.data);
    }
    ok = ok && n <= MAX_WAITING; /* never a table no game would read (dim_make keeps to it) */
    *count = n;
    root->places = (Piece){0, 0, 0};
    if (ok && n) ok = piece_write(f, room, old_places && old_places->size ? old_places : NULL, table, (size_t)n * sizeof *table, &root->places);
    return ok;
}

/* Writes a save into f: over the save [old] that f holds, leaving every
 * piece of it be, or as a new file when old is NULL. The blocks are the
 * world's: every column that was made, whether or not anything in it was
 * changed (columns that are put away are written as they wait, without
 * coming back into memory). What was saved goes to *root, [table], *slot
 * and the chunks' list: *listed (this function's, until the next save)
 * and *listed_count, each chunk written with its Piece, where its slot's
 * disk goes once the save is whole, in the order FOR_SLOTS walks the
 * world (a chunk not listed keeps nothing). Only the chunks the world
 * holds are walked, however wide it is. */
static int pieces_write(FILE* f, const SaveRoot* old, int old_slot, const SavedPlace* old_table,
                        int old_count, const SaveHeader* h, const Bytes* rest, SaveRoot* root, IndexEntry** listed_out,
                        int* listed_count, SavedPlace* table, int* count, int* slot) {
    static uint8_t encoded[COLUMN_ENCODED_MAX], copied[COLUMN_ENCODED_MAX];
    static Room room;
    static IndexEntry* listed;
    static int listed_most;
    int chunks = h->chunks, ok = 1, entries = 0;
    int list = !save_as_old || save_as_old >= 28; /* before 28, a Piece for every chunk */
    Dim* w = &dims[0];
    room.count = 0;
    if (old) {
        FOR_SLOTS(w, ci, cj, s)
            if (ok && s->disk.size && ci < chunks && cj < chunks) ok = room_keep(&room, s->disk);
        ok = ok && room_keep(&room, old->index) && room_keep(&room, old->rest);
        for (int k = 0; ok && k < old_count; k++) ok = room_keep(&room, old_table[k].data);
        if (ok && old->places.size) ok = room_keep(&room, old->places);
    }
    FOR_SLOTS(w, ci, cj, s) {
        size_t size = 0;
        Piece got = {0, 0, 0};
        if (!ok || ci >= chunks || cj >= chunks || s->fresh) continue; /* fresh: nobody has been near it, the seed still tells all of it */
        if (!s->column && !s->packed && s->disk.size) { /* only on the disk */
            if (old && !save_as_old) { /* where it stays */
                got = s->disk;
                goto listed;
            }
            if (!disk_read(&s->disk, copied, sizeof copied)) { /* into another file: it must be read whole, or the save fails */
                ok = 0;
                continue;
            }
        }
        if (old && !save_as_old && s->disk.size && s->column && s->column->saved && (!s->forms || s->forms->saved) && !s->carvings) {
            got = s->disk; /* not written to since the file got it: the same bytes, not encoded again */
            goto listed;
        }
        const uint8_t* bytes = column_saved(w, ci, cj, encoded, &size);
        ok = piece_write(f, &room, old && s->disk.size && !save_as_old ? &s->disk : NULL, bytes, size, &got);
    listed:
        if (!ok || !got.size) continue;
        if (entries == listed_most) {
            int most = listed_most ? listed_most * 2 : 1024;
            IndexEntry* more = realloc(listed, (size_t)most * sizeof *more);
            if (!more) {
                ok = 0;
                continue;
            }
            listed = more;
            listed_most = most;
        }
        listed[entries++] = (IndexEntry){(uint16_t)ci, (uint16_t)cj, 0, got};
    }
    *listed_out = listed;
    *listed_count = entries;
    /* Before 28 (the tests' older saves): a Piece for every chunk. */
    Piece* whole = NULL;
    size_t n = (size_t)chunks * chunks;
    if (ok && !list) {
        whole = calloc(n, sizeof *whole);
        ok = whole != NULL;
        for (int k = 0; ok && k < entries; k++) whole[(size_t)listed[k].ci * chunks + listed[k].cj] = listed[k].piece;
    }
    memset(root, 0, sizeof *root);
    root->magic = SAVE_ROOT_MAGIC;
    root->size = sizeof *root;
    root->generation = (old ? old->generation : 0) + 1;
    root->header = *h;
    root->terrain = (uint32_t)world_terrain;
    ok = ok && (list ? (entries ? piece_write(f, &room, old ? &old->index : NULL, listed, (size_t)entries * sizeof *listed, &root->index) : 1)
                     : piece_write(f, &room, old ? &old->index : NULL, whole, n * sizeof(Piece), &root->index)) &&
         piece_write(f, &room, old ? &old->rest : NULL, rest->data, rest->size, &root->rest) &&
         places_write(f, &room, old ? old_table : NULL, old ? old_count : 0, old ? &old->places : NULL, table, count, root);
    free(whole);
    root->end = root->index.at + root->index.size;
    if (root->rest.at + root->rest.size > root->end) root->end = root->rest.at + root->rest.size;
    if (root->places.at + root->places.size > root->end) root->end = root->places.at + root->places.size;
    for (int k = 0; k < entries; k++)
        if (listed[k].piece.at + listed[k].piece.size > root->end) root->end = listed[k].piece.at + listed[k].piece.size;
    for (int k = 0; ok && k < *count; k++)
        if (table[k].data.at + table[k].data.size > root->end) root->end = table[k].data.at + table[k].data.size;
    root->hash = bytes_hash(root, offsetof(SaveRoot, hash));
    *slot = old ? 1 - old_slot : 0;
    /* In place, the pieces are on the disk before the root that points at
     * them, and the root before anything else is done with the file (the
     * next save takes the room of the pieces only the root before used).
     * A new file only has to be on the disk whole before it takes the old
     * one's place. The header up front comes last: nothing rests on it. */
    int fresh = old == NULL;
    return ok && (fresh || file_sync(f)) && file_put(f, SAVE_ROOT_AT(*slot), root, sizeof *root) && (fresh || file_sync(f)) &&
           file_put(f, 0, h, sizeof *h) && (!fresh || file_sync(f));
}

/* Whether the file at path is still the one saved_file tells of, with a
 * world of [chunks] a side, so that a save can build on it. Not when too
 * much of it is room no save uses any more: writing it anew makes it small
 * again. */
static int saved_file_stands(const char* path, int chunks) {
    const SaveRoot* root = &saved_file.root;
    if (!root->generation || root->size != sizeof *root || root->header.version != SAVE_VERSION ||
        strcmp(saved_file.path, path) != 0 || root->header.chunks != chunks || saved_file.made != world_made)
        return 0;
    uint64_t used = (uint64_t)root->index.size + root->rest.size + root->places.size;
    for (int k = 0; k < chunks * chunks; k++) used += slot_seen(&dims[0], k / chunks, k % chunks)->disk.size;
    for (int k = 0; k < saved_file.place_count; k++) used += saved_file.places[k].data.size;
    FILE* f = fopen(path, "rb");
    if (!f) return 0;
    SaveRoot there, other;
    long size = file_size(f);
    int ok = root_read(f, saved_file.slot, &there) && memcmp(&there, root, sizeof there) == 0 &&
             !(root_read(f, 1 - saved_file.slot, &other) && other.generation >= root->generation) &&
             size >= (long)root->end && (uint64_t)size - SAVE_PIECES_AT <= 2 * used + 65536;
    fclose(f);
    return ok;
}

/* Before a save of an earlier version gives its place to this version's:
 * a copy of it stays as <path>.old. */
static void keep_old_version(const char* path) {
    FILE* in = fopen(path, "rb");
    if (!in) return;
    SaveHeader h;
    char old[4096 + 8], tmp[4096 + 16];
    snprintf(old, sizeof old, "%s.old", path);
    snprintf(tmp, sizeof tmp, "%s.old.tmp", path);
    FILE* out = fread(&h, sizeof h, 1, in) == 1 && h.magic == SAVE_MAGIC && h.version < SAVE_VERSION ? fopen(tmp, "wb") : NULL;
    if (out) {
        static uint8_t buf[65536];
        size_t n;
        long at = 0;
        int ok = fseek(in, 0, SEEK_SET) == 0;
        while (ok && (n = fread(buf, 1, sizeof buf, in)) > 0) {
            ok = file_put(out, at, buf, n);
            at += (long)n;
        }
        ok = ok && file_sync(out);
        ok = fclose(out) == 0 && ok;
        if (ok && file_into_place(tmp, old)) printf("blocks: kept the world as version %u saved it as %s\n", (unsigned)h.version, old);
        else if (!save_dead) unlink(tmp);
    }
    fclose(in);
}

/* For a save as an older version (the tests): every journal of the world
 * laid over its column, which waits again. */
static void journals_lay_all(void) {
    Dim* w = &dims[0];
    FOR_SLOTS(w, ci, cj, s)
        if (s->journal && !s->column && ci < w->chunks && cj < w->chunks && column_wake(w, ci, cj) && slot_seen(w, ci, cj)->column)
            column_put_away(w, ci, cj);
}

/* Writes the world and its players to path. The header's player is the
 * world's owner (owner_seat, or their kept record while they are away). */
static int save_world(const char* path) {
    static SavedPlace table[SAVE_PLACES];
    IndexEntry* listed = NULL;
    int entries = 0;
    int place_count = 0;
    if (!shared_world && seats[0].id) owner_id = seats[0].id;
    for (int i = 0; i < MAX_PLAYERS; i++)
        if (seats[i].used) keep_player(&seats[i]);
    const PlayerSave* o = &owner_kept;
    /* The world is what is saved, wherever the players are (seat_keep has
     * each where they left it); its owner on the other side is told apart,
     * to wake there again. */
    const Seat* owner = owner_seat();
    int chunks = dims[0].chunks, owner_away = owner && owner->used && dims[owner->dim].kind == DIM_OTHER;
    SaveHeader h = {SAVE_MAGIC, save_as_old ? (uint32_t)save_as_old : SAVE_VERSION, chunks, world_seed,
                    o->x, o->y, o->z, o->yaw, o->pitch,
                    0, day_time, day_count, (uint32_t)saved_inventory_bytes(), play_seconds,
                    goal_flags | (owner_away ? GOAL_AWAY : 0), done_seconds};
    Bytes rest = {NULL, 0, 0, 0};
    if (save_as_old && save_as_old < 34) journals_lay_all(); /* an older version keeps no journal */
    if (!save_as_old || save_as_old >= 37) pieces_note_open(); /* the dictionary whole before it is written, with the rest */
    encode_rest(&rest, o);
    int ok = !rest.failed;
    int in_place = ok && saved_file_stands(path, chunks);
    char tmp[4096 + 8];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    if (ok && !in_place) keep_old_version(path);
    FILE* f = !ok ? NULL : in_place ? fopen(path, "r+b") : fopen(tmp, "wb");
    SaveRoot root;
    int slot = 0;
    ok = f && pieces_write(f, in_place ? &saved_file.root : NULL, saved_file.slot, saved_file.places,
                           saved_file.place_count, &h, &rest, &root, &listed, &entries, table, &place_count, &slot);
    if (f) ok = fclose(f) == 0 && ok;
    if (ok && !in_place) {
        saved_reader_close(); /* (it may be the file being replaced) */
        ok = file_into_place(tmp, path);
    }
    free(rest.data);
    if (ok) {
        snprintf(saved_file.path, sizeof saved_file.path, "%s", path);
        saved_file.root = root;
        saved_file.slot = slot;
        saved_file.made = world_made;
        /* Where each chunk is now: what the next save and the reads build on.
         * The list is in the order FOR_SLOTS walks, so one walk gives each
         * slot its Piece, or none. */
        int e = 0;
        FOR_SLOTS(&dims[0], ci, cj, w) {
            if (ci >= chunks || cj >= chunks) continue;
            Piece now = {0, 0, 0};
            if (e < entries && listed[e].ci == ci && listed[e].cj == cj) now = listed[e++].piece;
            if (!now.size && !w->disk.size) continue;
            if (w->disk.size != now.size || w->disk.at != now.at)
                w->lights = (uint16_t)(w->column ? column_lights(w->column) : w->packed ? column_bytes_lights(w->packed, w->packed_size) : w->lights);
            w->disk = now;
            /* What is in memory is what the file has now (the next save need not encode it again), unless
             * it was written as an older version's bytes. */
            if (!save_as_old && now.size) {
                if (w->column) w->column->saved = 1;
                if (w->forms) w->forms->saved = 1;
            }
        }
        for (; e < entries; e++) /* (never: nothing makes a slot while saving) */
            slot_for(&dims[0], listed[e].ci, listed[e].cj)->disk = listed[e].piece;
        memcpy(saved_file.places, table, (size_t)place_count * sizeof *table);
        saved_file.place_count = place_count;
        if (!in_place || !saved_file.reader) saved_reader_open();
    } else {
        if (!saved_file.reader) saved_reader_open(); /* the file it was, if it was closed for nothing */
        if (!in_place && !save_dead) unlink(tmp);
        printf("blocks: could not save the world to %s\n", path);
    }
    return ok;
}

/* A save of versions 1 to 13, read whole: the header, the blocks of the
 * whole world (into read_chunks), the rest. */
static int load_old(FILE* f, long size, SaveHeader* h, SaveRest* r) {
    static uint8_t encoded[COLUMN_ENCODED_MAX];
    if (h->chunks < 4 || h->chunks > MAX_CHUNKS || h->data_size > (uint32_t)MAX_W * WY_BEFORE_28 * MAX_W * 2) return 0;
    if (size < (long)sizeof *h || (uint64_t)size > (uint64_t)sizeof *h + h->data_size + SAVE_REST_MAX) return 0;
    size_t n = (size_t)size - sizeof *h, count = (size_t)h->chunks * h->chunks;
    uint8_t* bytes = malloc(n ? n : 1);
    Column* columns = calloc(count, sizeof(Column));
    Cursor c = {bytes, n};
    int ok = bytes && columns && fseek(f, (long)sizeof *h, SEEK_SET) == 0 && fread(bytes, 1, n, f) == n && cursor_skip(&c, h->data_size) &&
             decode_rest(&c, h->version, h->inventory_size, r) && decode_world(bytes, h->data_size, h->chunks, columns);
    read_chunks_clear();
    for (size_t k = 0; ok && k < count; k++)
        ok = read_chunk_keep((int)(k / h->chunks), (int)(k % h->chunks), (Piece){0, 0, 0}, encoded, encode_column(&columns[k], NULL, NULL, encoded));
    for (size_t k = 0; columns && k < count; k++) column_reset(&columns[k], 0, AIR);
    free(bytes);
    free(columns);
    return ok;
}

/* Loads a saved world and its players: the owner into the first seat when
 * the world is played alone, into owner_kept on a server (game_join seats
 * them). Returns 0, leaving the world untouched, when there is no valid save. */
static int load_world(const char* path) {
    static SaveRest rest;
    static PieceDict read_pieces = {NULL, 2, 0, NULL, 0}; /* the save's, until it is found whole */
    FILE* f = fopen(path, "rb"); /* (saved_file stays the world in memory's until this one is read whole) */
    if (!f) return 0;
    pieces_clear(&read_pieces);
    pieces = &read_pieces;
    SaveHeader h;
    SaveRoot roots[2];
    int slot = -1;
    long size = file_size(f);
    int ok = size >= 0 && fseek(f, 0, SEEK_SET) == 0 && fread(&h, sizeof h, 1, f) == 1 && h.magic == SAVE_MAGIC &&
             h.version >= 1 && h.version <= SAVE_VERSION;
    read_places_clear();
    if (ok && h.version < 14) {
        ok = load_old(f, size, &h, &rest);
    } else if (ok) {
        /* The newer root, or the one before it should a piece of the newer be damaged. */
        int fine[2] = {root_read(f, 0, &roots[0]), root_read(f, 1, &roots[1])};
        int first = fine[1] && (!fine[0] || roots[1].generation > roots[0].generation);
        ok = 0;
        for (int k = 0; k < 2 && !ok; k++) {
            int s = k == 0 ? first : 1 - first;
            if (fine[s] && pieces_read(f, size, &roots[s], &rest)) {
                ok = 1;
                slot = s;
                h = roots[s].header;
            }
        }
    }
    fclose(f);
    pieces = &world_pieces;
    if (ok) { /* the save's pieces are the world's now: the columns it keeps name them */
        pieces_clear(&world_pieces);
        world_pieces = read_pieces;
        read_pieces = (PieceDict){NULL, 2, 0, NULL, 0};
    } else {
        pieces_clear(&read_pieces);
    }
    if (ok) {
        /* The file the world's chunks wait in, before world_loaded (which may read some of them already). */
        saved_file.root.generation = 0; /* a save of before 14 is no file to build on */
        saved_file.made = world_made + 1; /* the world world_loaded makes */
        if (slot >= 0) {
            snprintf(saved_file.path, sizeof saved_file.path, "%s", path);
            saved_file.root = roots[slot];
            saved_file.slot = slot;
            memcpy(saved_file.places, read_places.table, (size_t)read_places.count * sizeof read_places.table[0]);
            saved_file.place_count = read_places.count;
        }
        saved_reader_open();
        world_loaded(&h, &rest);
        /* The places that wait are the file's now (world_loaded left only the world). */
        memcpy(waiting, read_places.places, (size_t)read_places.count * sizeof waiting[0]);
        read_places.count = 0; /* the bytes went with them */
    }
    read_chunks_clear();
    if (!ok && saved_file.made != world_made) saved_file.root.generation = 0; /* nothing in memory to build on */
    if (!ok) printf("blocks: %s is not a valid saved world, making a new one\n", path);
    return ok;
}
