/* Wardlight: the blocks: their ids, what each is like, the dimensions that hold them and how a new world is made (mods.c comes in here).
 * Part of the rules (sim.c): no drawing here. */

/* ---- World ------------------------------------------------------------ */

/* Varies the terrain between worlds; 0 is the benchmark's world. */
static int world_seed;
#define SEEDED(n) ((n) + world_seed * 977)

#define CHUNK 16
/* 8 x 8 chunks, 16 x 16 in heavy mode (WARDLIGHT_HEAVY), up to 24 x 24
 * for a large saved world. */
#define MAX_CHUNKS 24
#define MAX_W (CHUNK * MAX_CHUNKS)
#define CHUNKS world_chunks /* the side of the place the rules are acting in: see Dimensions below */
#define WX (CHUNK * CHUNKS)
#define WZ (CHUNK * CHUNKS)
/* The heart of the world: the square round
 * the start where the beacons, the ruins, the portal and the station of the
 * laboratory are, as wide as the worlds were before they lost their border
 * (heart_most chunks, 24; the tests make it narrower). A place as wide or
 * narrower is all heart, so nothing in it moves. HEART_X0 and HEART_Z0 are
 * its first block, HEART_W its side in blocks; its middle is the start
 * (WX / 2: both sides are whole chunks). */
static int heart_most = 24;
#define HEART_W (CHUNK * (CHUNKS < heart_most ? CHUNKS : heart_most))
#define HEART_X0 ((WX - HEART_W) / 2)
#define HEART_Z0 ((WZ - HEART_W) / 2)
/* How high the place the rules act in goes: its own (Dim.height), a whole
 * number of sections (SECTION, below), up to WY_MOST. Every place was
 * WY_BEFORE_28 high until version 28 of the save, and every place but the
 * world still is. */
#define WY (this_dim->height)
#define WY_MOST 384
#define WY_BEFORE_28 48
/* The sea's top in the place the rules act in (Dim.sea): 15 in every place
 * of the first terrain; the free geography's (terrain 2) has it at
 * SEA_GEOGRAPHY. */
#define WATER_LEVEL (this_dim->sea)
#define SEA_BEFORE_GEOGRAPHY 15

/* Block ids are stored in save files: only ever add to the end. */
enum { AIR, GRASS, DIRT, STONE, SAND, WOOD, LEAVES, WATER, PLANKS, STONE_BRICKS, BRICKS, GLASS, ROOF, PLASTER, LAMP,
       BEACON_OFF, BEACON_ON, /* the world's goal: see Beacons below; never built or broken by the player */
       SHADE,                 /* dark stone of the other side */
       KILN, STOVE, CAMPFIRE, /* workstations: their recipes are only made near one (see Survival) */
       CHEST,                 /* keeps things (storage.c) */
       LAB_BENCH, LAB_BENCH_ON, /* a laboratory's machine, dark and with power (lab.c); never carried */
       WORKBENCH,             /* a workstation: what is cut, shaped and put together (see Survival) */
       PORTAL,                /* a player's portal, and its door in their Antessala (portals.c) */
       CONCRETE, METAL,       /* what the Altamar built its stations of (haven.c); carried as themselves */
       COT,                   /* an old bed of the Altamar's, a half block (haven.c); lying on one: lab.c, Living there */
       SIGN,                  /* the Altamar's name on a station's front, one letter pair a block (haven.c) */
       LIT_WINDOW,            /* a station's window, lit from inside: gives light (haven.c) */
       LAMPPOST,              /* the Lamp-post (Candeia): a beacon of our own, that grows (wards.c) */
       SHARD_PILE,            /* crystal shards on a laboratory's floor, where the Porteiro turned (lab.c); never carried */
       COAL_STONE,            /* stone with coal in it, in the walls of caves most (see Caves); breaks into COAL */
       LUME,                  /* pedra-lume: a crystal that gives a faint light without fire, found in caves */
       BLOCK_TYPES };

/* Things that are not blocks and are never in the world: sticks, tools, food
 * and materials. They are carried like blocks (the inventory and the save
 * keep both by id), from ITEM_BASE up so that new blocks still fit below.
 * Only ever add to the end. */
#define ITEM_BASE 64
enum { STICK = ITEM_BASE, FLINT, KNIFE, SAW, AXE, PICK, BERRIES, RAW_MEAT, COOKED_MEAT, FRIED_MEAT, FAT, HIDE, WOOL,
       COAT,
       PORTAL_PARTS, /* what a completed laboratory of the Passage Station leaves (lab.c) */
       /* Half blocks: what the saw cuts off (saw.c), placed as a block cut in half. */
       HALF_WOOD, HALF_PLANKS, HALF_STONE, HALF_STONE_BRICKS, HALF_BRICKS, HALF_GLASS,
       HALF_ROOF, HALF_PLASTER,
       CHISEL, /* takes little cubes out of a block (chisel.c) */
       POCKET_KEY, /* opens a door into its holder's Antessala from where they are (key.c) */
       CRYSTAL_SHARDS, /* what the Porteiro leaves when the light turns him (lab.c); beacons take them (wards.c) */
       COAL, /* carvão de pedra, from COAL_STONE: a fuel that lasts longer (its uses come later) */
       DRAFT_BOARD, /* the prancheta: held and used, it opens the build mode in a safe zone (build.c) */
       ANTE_KEY,    /* used, it gives its holder one more Antessala, up to three (land.c) */
       HAMMER,      /* struck on a block, it looses it from the world or fixes it again (parts.c) */
       EGG,         /* a hen lays one on the ground now and then (creatures.c); eaten as it is */
       COOKED_EGG,  /* an egg cooked at a campfire: better food than a raw one */
       ITEM_END };
#define THING_TYPES 128 /* blocks and items: the size of the inventory (96 before save 38) */
#define THINGS_BEFORE_38 96 /* what a save before version 38 keeps of each count by id */

/* Blocks that give light (lamp light, see chunk_light). */
static int gives_light(int b);

/* What the player carries and builds with, in the order the app shows it
 * (must match BlocksPalette.kt): blocks first, then items. */
/* Mods add their things after these (see mods.c), up to MAX_PALETTE in all. */
#define BASE_PALETTE 58
#define MAX_PALETTE 64
static int palette[MAX_PALETTE] = {PLANKS, STONE_BRICKS, BRICKS, GLASS, ROOF, PLASTER, LAMP,
                          WOOD, STONE, DIRT, SAND, LEAVES, SHADE, KILN, STOVE, CAMPFIRE,
                          STICK, FLINT, KNIFE, SAW, AXE, PICK, BERRIES, RAW_MEAT, COOKED_MEAT, FRIED_MEAT,
                          FAT, HIDE, WOOL, COAT, CHEST, PORTAL_PARTS,
                          HALF_WOOD, HALF_PLANKS, HALF_STONE, HALF_STONE_BRICKS, HALF_BRICKS, HALF_GLASS, WORKBENCH,
                          HALF_ROOF, HALF_PLASTER, CHISEL, PORTAL, POCKET_KEY, LAMPPOST,
                          CRYSTAL_SHARDS, CONCRETE, METAL, LIT_WINDOW, COT, SIGN, LUME, COAL, DRAFT_BOARD, ANTE_KEY, HAMMER, EGG, COOKED_EGG};
static int palette_size = BASE_PALETTE;
#define PALETTE_SIZE palette_size

/* Where a block or item is in palette[], or -1. */
static int palette_index(int thing) {
    for (int k = 0; k < PALETTE_SIZE; k++)
        if (palette[k] == thing) return k;
    return -1;
}

/* Texture layers. */
enum { T_GRASS_TOP, T_GRASS_SIDE, T_DIRT, T_STONE, T_SAND, T_WOOD_SIDE, T_WOOD_TOP, T_LEAVES, T_WATER, T_PLANKS,
       T_STONE_BRICKS, T_BRICKS, T_GLASS, T_ROOF, T_PLASTER, T_LAMP, T_BEACON_OFF, T_BEACON_ON, T_SHADE,
       T_KILN, T_KILN_FRONT, T_STOVE_TOP, T_STOVE_SIDE, T_CHEST_SIDE, T_CHEST_FRONT, T_CHEST_TOP,
       T_BENCH_TOP, T_BENCH_SIDE, T_BENCH_FRONT, T_BENCH_FRONT_ON, T_WORKBENCH_TOP, T_WORKBENCH_SIDE,
       T_PORTAL_SIDE, T_PORTAL_FRONT, T_PORTAL_FRONT_LAST = T_PORTAL_FRONT + 7 /* one for each of a portal's colours */,
       T_CONCRETE, T_METAL, T_COT_TOP, T_COT_SIDE, T_SIGN, T_SIGN_LAST = T_SIGN + 3 /* the sign's four parts */, T_LIT_WINDOW, T_LAMPPOST, T_SHARDS,
       T_COAL_STONE, T_LUME, LAYERS };

static int creative; /* unlimited blocks, nothing collected */

/* Mods: things, recipes, textures and sounds from the world's mods folder. */
#include "mods.c"

/* A place is kept in columns of one chunk (CHUNK x WY x CHUNK blocks),
 * each in sections of SECTION blocks of height, from the bottom. A section
 * that is all one block (the air above the ground, the stone deep under it)
 * holds no cells, only that block (fill): it costs nothing until a block
 * of it changes. Every read goes through block_at and every write through
 * world_put (a world being made or loaded) or set_block (the rules,
 * inventory.c), so that what stands behind them can change without the
 * rules noticing. A block's form is kept the same way (Dim.forms), and so
 * is any other byte a cell has. */
#define SECTION 16
#define SECTIONS_MOST (WY_MOST / SECTION)
#define SECTION_CELLS (CHUNK * SECTION * CHUNK)
typedef struct {
    uint8_t* part[SECTIONS_MOST]; /* a section's cells, x outermost, then y, then z; NULL: all fill */
    uint8_t fill[SECTIONS_MOST];
    uint8_t sections;             /* how many it has: its place's height over SECTION */
    uint8_t saved;                /* 1: what its slot's piece of the save file holds (save.c); any write makes it 0 */
} Column;
#define SECTION_AT(x, y, z) (((size_t)(x) * SECTION + (size_t)((y) % SECTION)) * CHUNK + (size_t)(z))

/* The byte at x, y, z inside column c (y under its height). */
static inline int column_get(const Column* c, int x, int y, int z) {
    const uint8_t* part = c->part[y / SECTION];
    return part ? part[SECTION_AT(x, y, z)] : c->fill[y / SECTION];
}

/* Writes the byte at x, y, z inside column c, giving its section cells of
 * its own when it had none. Returns 0 when memory ran out: then the
 * section stays as it was. */
static int column_set(Column* c, int x, int y, int z, int b) {
    int k = y / SECTION;
    c->saved = 0;
    if (!c->part[k]) {
        if (c->fill[k] == b) return 1;
        if (!(c->part[k] = malloc(SECTION_CELLS))) return 0;
        memset(c->part[k], c->fill[k], SECTION_CELLS);
    }
    c->part[k][SECTION_AT(x, y, z)] = (uint8_t)b;
    return 1;
}

/* The highest y of column c at x, z with anything but air, or -1. */
static int column_top(const Column* c, int x, int z) {
    for (int k = c->sections - 1; k >= 0; k--) {
        if (!c->part[k]) {
            if (c->fill[k] != 0) return k * SECTION + SECTION - 1;
            continue;
        }
        for (int y = k * SECTION + SECTION - 1; y >= k * SECTION; y--)
            if (c->part[k][SECTION_AT(x, y, z)] != 0) return y;
    }
    return -1;
}

/* Lets go of c's sections: all [b], [sections] of them. */
static void column_reset(Column* c, int sections, int b) {
    for (int k = 0; k < SECTIONS_MOST; k++) {
        free(c->part[k]);
        c->part[k] = NULL;
        c->fill[k] = (uint8_t)b;
    }
    c->sections = (uint8_t)sections;
    c->saved = 0; /* (what makes a column anew starts here: copy, from_flat, take) */
}

/* A new column of [sections], all air, or NULL when memory ran out. */
static Column* column_new(int sections) {
    Column* c = calloc(1, sizeof *c);
    if (c) c->sections = (uint8_t)sections;
    return c;
}

static void column_free(Column* c) {
    if (!c) return;
    column_reset(c, 0, 0);
    free(c);
}

/* Whether section k of c holds anything but [b]. */
static int section_other(const Column* c, int k, int b) {
    if (!c->part[k]) return c->fill[k] != b;
    for (size_t i = 0; i < SECTION_CELLS; i++)
        if (c->part[k][i] != b) return 1;
    return 0;
}

/* A section whose cells are all one block keeps only that block (a column
 * made or read is so already: column_from_flat, column_take). */
__attribute__((unused)) static void column_tidy(Column* c) {
    for (int k = 0; k < c->sections; k++) {
        if (!c->part[k] || section_other(c, k, c->part[k][0])) continue;
        c->fill[k] = c->part[k][0];
        free(c->part[k]);
        c->part[k] = NULL;
    }
}

/* to becomes a copy of from. Returns 0 when memory ran out (to is then all
 * air). */
static int column_copy(Column* to, const Column* from) {
    column_reset(to, from->sections, 0);
    memcpy(to->fill, from->fill, sizeof to->fill);
    for (int k = 0; k < from->sections; k++) {
        if (!from->part[k]) continue;
        if (!(to->part[k] = malloc(SECTION_CELLS))) {
            column_reset(to, from->sections, 0);
            return 0;
        }
        memcpy(to->part[k], from->part[k], SECTION_CELLS);
    }
    return 1;
}

/* The bytes column c takes in memory. */
static size_t column_bytes(const Column* c) {
    size_t n = sizeof *c;
    for (int k = 0; k < SECTIONS_MOST; k++) n += c->part[k] ? SECTION_CELLS : 0;
    return n;
}

/* c's cells as one table of [height] (its sections times SECTION) cells,
 * x outermost, then y, then z: as columns were kept before sections, and
 * as sums and old saves read them. */
static void column_flat(const Column* c, uint8_t* out) {
    int height = c->sections * SECTION;
    for (int x = 0; x < CHUNK; x++)
        for (int y = 0; y < height; y++) {
            uint8_t* row = out + ((size_t)x * height + y) * CHUNK;
            const uint8_t* part = c->part[y / SECTION];
            if (part) memcpy(row, part + SECTION_AT(x, y, 0), CHUNK);
            else memset(row, c->fill[y / SECTION], CHUNK);
        }
}

/* The other way: c becomes the cells of [flat], [sections] high, each
 * section that is all one block keeping only that one. Returns 0 when
 * memory ran out (c is then all air). */
static int column_from_flat(Column* c, const uint8_t* flat, int sections) {
    int height = sections * SECTION;
    column_reset(c, sections, 0);
    for (int k = 0; k < sections; k++) {
        int first = flat[(size_t)k * SECTION * CHUNK], same = 1;
        for (int x = 0; x < CHUNK && same; x++)
            for (int y = k * SECTION; y < (k + 1) * SECTION && same; y++) {
                const uint8_t* row = flat + ((size_t)x * height + y) * CHUNK;
                for (int z = 0; z < CHUNK && same; z++) same = row[z] == first;
            }
        c->fill[k] = (uint8_t)first;
        if (same) continue;
        if (!(c->part[k] = malloc(SECTION_CELLS))) {
            column_reset(c, sections, 0);
            return 0;
        }
        for (int x = 0; x < CHUNK; x++)
            for (int y = k * SECTION; y < (k + 1) * SECTION; y++) memcpy(c->part[k] + SECTION_AT(x, y, 0), flat + ((size_t)x * height + y) * CHUNK, CHUNK);
    }
    return 1;
}

/* ---- Forms ------------------------------------------------------------- */

/* Every block has a form besides its kind, in one byte: its shape, which
 * way it turns and whether it stands upside down. A whole cube turned the
 * usual way is 0, which is what nearly every block of a world is, and a
 * column where every form is 0 keeps none (Dim.forms).
 *
 *   bits 0-2  the shape (SHAPE_*)
 *   bits 3-4  the direction its front faces (DIR_*): a kiln's mouth, a
 *             chest's latch, the low side of a ramp or a stair, the open
 *             side of a corner; it faces whoever placed or cut the block
 *   bit 5     upside down: a half block in the top half of its cell, a
 *             ramp or a stair hanging from above
 *   bit 6     carved (FORM_CARVED): a block carved into little cubes. Then
 *             bits 0-5 are not a shape, a turn and upside down but which of
 *             its column's carvings it is (Carvings, below): the same
 *             carving twice in a column is kept once. Until a tool draws
 *             and walks on its cubes, a carved block is drawn and stood on
 *             as a whole cube (FORM_SHAPE and FORM_DIR say so).
 *   bit 7     not used yet: 0
 *
 * The eight shapes fill bits 0-2: the corners come both as two ramps
 * meeting and as two stairs meeting. Until version 18 of the save no
 * world held shape 6 or 7, and carving was going to be shape 7; nothing
 * ever stored that, so it moved to bit 6 without a new save. Carvings came
 * with version 19. */
enum { SHAPE_CUBE, SHAPE_HALF, SHAPE_RAMP, SHAPE_STAIR, SHAPE_INNER, SHAPE_OUTER, SHAPE_STAIR_INNER, SHAPE_STAIR_OUTER, SHAPES_KNOWN };
enum { DIR_PZ, DIR_PX, DIR_NZ, DIR_NX }; /* +z (as every block faced before forms), +x, -z, -x */
#define FORM_CARVED 0x40
#define FORM_SPARE 0xC0 /* carved, and bit 7 */
/* The shape and the direction a form says: a carved block's are a whole
 * cube's, turned the usual way. */
static int form_shape(int f) { return f & FORM_CARVED ? SHAPE_CUBE : f & 7; }
static int form_dir(int f) { return f & FORM_CARVED ? DIR_PZ : (f >> 3) & 3; }
#define FORM_SHAPE(f) form_shape(f)
#define FORM_DIR(f) form_dir(f)
#define FORM_FLIP 0x20
#define MAKE_FORM(shape, dir, flip) ((uint8_t)((shape) | ((dir) & 3) << 3 | ((flip) ? FORM_FLIP : 0)))
/* Whether this game knows what a form byte says, as a shape, a turn and
 * upside down: what a player, a mod or another player may give a block. A
 * carved form is not one: it only means something beside its column's
 * carvings, and is made by carving_put. */
static int form_known(int f) { return f >= 0 && f <= 255 && !(f & FORM_SPARE) && FORM_SHAPE(f) < SHAPES_KNOWN; }
/* Whether a form byte is a carved block's, and which of its column's
 * carvings it is. */
static int form_carved(int f) { return f >= 0 && f <= 255 && (f & FORM_SPARE) == FORM_CARVED; }
#define CARVING_OF(f) ((f) & 63)
/* Whether a column may keep this form byte: a known form, or a carved one. */
static int form_kept(int f) { return form_known(f) || form_carved(f); }
/* The face (0 +x, 1 -x, 2 up, 3 down, 4 +z, 5 -z) a direction faces, and back. */
static const int8_t dir_face[4] = {4, 0, 5, 1};
static int face_dir(int face) { return face == 0 ? DIR_PX : face == 5 ? DIR_NZ : face == 1 ? DIR_NX : DIR_PZ; }

/* ---- What each shape is ------------------------------------------------- */

/* A shape is a height field over its cell: standing the right way up, it
 * is solid from the floor of the cell up to shape_top at each point, and
 * upside down from the ceiling down as far. Collision, the creatures and
 * which faces show (mesh.c) all go by this. In the shape's own frame cx
 * runs across it and cz from its front (0) to its back (1), both 0 to 1;
 * the top never falls as either grows, so over a stretch of floor the
 * highest point is where both are largest. */
static float shape_top(int shape, float cx, float cz) {
    switch (shape) {
    case SHAPE_HALF: return 0.5f;
    case SHAPE_RAMP: return cz;                     /* low at the front, a block high at the back */
    case SHAPE_STAIR: return cz < 0.5f ? 0.5f : 1;  /* a half step at the front, the full height behind */
    case SHAPE_INNER: return fmaxf(cx, cz);         /* two ramps meeting in a hollow: low only at the front corner */
    case SHAPE_OUTER: return fminf(cx, cz);         /* two ramps meeting at a ridge: high only at the back corner */
    case SHAPE_STAIR_INNER: return cx < 0.5f && cz < 0.5f ? 0.5f : 1; /* two stairs meeting in a hollow: the half step only at the front corner */
    case SHAPE_STAIR_OUTER: return cx < 0.5f || cz < 0.5f ? 0.5f : 1; /* two stairs meeting at a ridge: the full height only at the back corner */
    default: return 1;
    }
}

/* Where the point lx, lz of a cell (0 to 1 along x and z) is in the frame
 * of a shape turned [dir] (its front toward dir). */
static void form_frame(int dir, float lx, float lz, float* cx, float* cz) {
    switch (dir) {
    case DIR_PZ: *cx = 1 - lx; *cz = 1 - lz; break;
    case DIR_PX: *cx = lz; *cz = 1 - lx; break;
    case DIR_NX: *cx = 1 - lz; *cz = lx; break;
    default: *cx = lx; *cz = lz; break; /* DIR_NZ: the frame itself */
    }
}

/* How high the block of [form] is solid over the floor of its cell from
 * lx0, lz0 to lx1, lz1 (0 to 1): from *lo to *hi, at the most. Returns 0
 * when nothing of it is there. */
static int form_span(int form, float lx0, float lz0, float lx1, float lz1, float* lo, float* hi) {
    int shape = FORM_SHAPE(form);
    float top = 1;
    if (shape != SHAPE_CUBE && form_known(form)) {
        float most_cx = 0, most_cz = 0;
        for (int k = 0; k < 4; k++) {
            float cx, cz;
            form_frame(FORM_DIR(form), k & 1 ? lx1 : lx0, k & 2 ? lz1 : lz0, &cx, &cz);
            most_cx = fmaxf(most_cx, cx);
            most_cz = fmaxf(most_cz, cz);
        }
        top = shape_top(shape, most_cx, most_cz);
    }
    if (top <= 0) return 0;
    *lo = form & FORM_FLIP ? 1 - top : 0;
    *hi = form & FORM_FLIP ? 1 : top;
    return 1;
}

/* Which of a cell's faces (0 +x, 1 -x, 2 up, 3 down, 4 +z, 5 -z) the
 * block of [form] covers, as 4 x 4 bits over the face (bit i * 4 + j: on
 * the x and z faces i goes up and j along z or x; on the top and bottom i
 * along z and j along x), so that a face and the one facing it across the
 * border share the same bits. A whole cube covers all of each. */
static unsigned form_face_mask(int form, int face) {
    static uint16_t masks[256][6];
    static int made;
    if (!made) {
        for (int f = 0; f < 256; f++)
            for (int side = 0; side < 6; side++) {
                unsigned m = 0;
                for (int i = 0; i < 4; i++)
                    for (int j = 0; j < 4; j++) {
                        float a = (i + 0.5f) / 4, b = (j + 0.5f) / 4, e = 0.01f, lx, ly, lz, lo, hi;
                        switch (side) {
                        case 0: lx = 1 - e; ly = a; lz = b; break;
                        case 1: lx = e; ly = a; lz = b; break;
                        case 2: lx = b; ly = 1 - e; lz = a; break;
                        case 3: lx = b; ly = e; lz = a; break;
                        case 4: lx = b; ly = a; lz = 1 - e; break;
                        default: lx = b; ly = a; lz = e; break;
                        }
                        if (form_span(f, lx, lz, lx, lz, &lo, &hi) && ly >= lo && ly <= hi) m |= 1u << (i * 4 + j);
                    }
                masks[f][side] = (uint16_t)m;
            }
        made = 1;
    }
    return masks[form & 255][face];
}

/* Each shape as the faces that bound it, standing the right way up with
 * its front toward -z (DIR_NZ: cz, the depth from the front, is z), in
 * quarters of a block. A face of three corners is drawn as a quad with its
 * last corner twice. Which way each faces, and so the order of its
 * corners, is worked out from the shape itself (form_faces), and so is
 * whether it lies on a side of the cell and may be hidden by what touches
 * it there. Must agree with shape_top. */
typedef struct {
    int8_t n;
    int8_t at[4][3];
} ShapeFace;
#define FLOOR_FACE {4, {{0, 0, 0}, {4, 0, 0}, {4, 0, 4}, {0, 0, 4}}}
#define BACK_FACE {4, {{0, 0, 4}, {4, 0, 4}, {4, 4, 4}, {0, 4, 4}}}
static const ShapeFace shape_faces[SHAPES_KNOWN][12] = {
    [SHAPE_HALF] = {FLOOR_FACE,
                    {4, {{0, 2, 0}, {4, 2, 0}, {4, 2, 4}, {0, 2, 4}}},
                    {4, {{0, 0, 0}, {0, 0, 4}, {0, 2, 4}, {0, 2, 0}}},
                    {4, {{4, 0, 0}, {4, 0, 4}, {4, 2, 4}, {4, 2, 0}}},
                    {4, {{0, 0, 0}, {4, 0, 0}, {4, 2, 0}, {0, 2, 0}}},
                    {4, {{0, 0, 4}, {4, 0, 4}, {4, 2, 4}, {0, 2, 4}}}},
    [SHAPE_RAMP] = {FLOOR_FACE, BACK_FACE,
                    {3, {{0, 0, 0}, {0, 0, 4}, {0, 4, 4}}},
                    {3, {{4, 0, 0}, {4, 0, 4}, {4, 4, 4}}},
                    {4, {{0, 0, 0}, {4, 0, 0}, {4, 4, 4}, {0, 4, 4}}}},
    [SHAPE_STAIR] = {FLOOR_FACE, BACK_FACE,
                     {4, {{0, 0, 0}, {4, 0, 0}, {4, 2, 0}, {0, 2, 0}}},
                     {4, {{0, 2, 0}, {4, 2, 0}, {4, 2, 2}, {0, 2, 2}}},
                     {4, {{0, 2, 2}, {4, 2, 2}, {4, 4, 2}, {0, 4, 2}}},
                     {4, {{0, 4, 2}, {4, 4, 2}, {4, 4, 4}, {0, 4, 4}}},
                     {4, {{0, 0, 0}, {0, 0, 4}, {0, 2, 4}, {0, 2, 0}}},
                     {4, {{0, 2, 2}, {0, 2, 4}, {0, 4, 4}, {0, 4, 2}}},
                     {4, {{4, 0, 0}, {4, 0, 4}, {4, 2, 4}, {4, 2, 0}}},
                     {4, {{4, 2, 2}, {4, 2, 4}, {4, 4, 4}, {4, 4, 2}}}},
    [SHAPE_INNER] = {FLOOR_FACE, BACK_FACE,
                     {4, {{4, 0, 0}, {4, 0, 4}, {4, 4, 4}, {4, 4, 0}}},
                     {3, {{0, 0, 0}, {0, 0, 4}, {0, 4, 4}}},
                     {3, {{0, 0, 0}, {4, 0, 0}, {4, 4, 0}}},
                     {3, {{0, 0, 0}, {0, 4, 4}, {4, 4, 4}}},
                     {3, {{0, 0, 0}, {4, 4, 4}, {4, 4, 0}}}},
    [SHAPE_OUTER] = {FLOOR_FACE,
                     {3, {{0, 0, 4}, {4, 0, 4}, {4, 4, 4}}},
                     {3, {{4, 0, 0}, {4, 0, 4}, {4, 4, 4}}},
                     {3, {{0, 0, 0}, {0, 0, 4}, {4, 4, 4}}},
                     {3, {{0, 0, 0}, {4, 4, 4}, {4, 0, 0}}}},
    [SHAPE_STAIR_INNER] = {FLOOR_FACE, BACK_FACE,
                           {4, {{4, 0, 0}, {4, 0, 4}, {4, 4, 4}, {4, 4, 0}}},
                           {4, {{0, 0, 0}, {0, 0, 4}, {0, 2, 4}, {0, 2, 0}}},
                           {4, {{0, 2, 2}, {0, 2, 4}, {0, 4, 4}, {0, 4, 2}}},
                           {4, {{0, 0, 0}, {4, 0, 0}, {4, 2, 0}, {0, 2, 0}}},
                           {4, {{2, 2, 0}, {4, 2, 0}, {4, 4, 0}, {2, 4, 0}}},
                           {4, {{0, 2, 0}, {2, 2, 0}, {2, 2, 2}, {0, 2, 2}}},
                           {4, {{2, 2, 0}, {2, 2, 2}, {2, 4, 2}, {2, 4, 0}}},
                           {4, {{0, 2, 2}, {2, 2, 2}, {2, 4, 2}, {0, 4, 2}}},
                           {4, {{0, 4, 2}, {4, 4, 2}, {4, 4, 4}, {0, 4, 4}}},
                           {4, {{2, 4, 0}, {4, 4, 0}, {4, 4, 2}, {2, 4, 2}}}},
    [SHAPE_STAIR_OUTER] = {FLOOR_FACE,
                           {4, {{0, 0, 4}, {4, 0, 4}, {4, 2, 4}, {0, 2, 4}}},
                           {4, {{2, 2, 4}, {4, 2, 4}, {4, 4, 4}, {2, 4, 4}}},
                           {4, {{4, 0, 0}, {4, 0, 4}, {4, 2, 4}, {4, 2, 0}}},
                           {4, {{4, 2, 2}, {4, 2, 4}, {4, 4, 4}, {4, 4, 2}}},
                           {4, {{0, 0, 0}, {0, 0, 4}, {0, 2, 4}, {0, 2, 0}}},
                           {4, {{0, 0, 0}, {4, 0, 0}, {4, 2, 0}, {0, 2, 0}}},
                           {4, {{0, 2, 0}, {4, 2, 0}, {4, 2, 2}, {0, 2, 2}}},
                           {4, {{0, 2, 2}, {2, 2, 2}, {2, 2, 4}, {0, 2, 4}}},
                           {4, {{2, 2, 2}, {2, 2, 4}, {2, 4, 4}, {2, 4, 2}}},
                           {4, {{2, 2, 2}, {4, 2, 2}, {4, 4, 2}, {2, 4, 2}}},
                           {4, {{2, 4, 2}, {4, 4, 2}, {4, 4, 4}, {2, 4, 4}}}},
};

/* A corner of a shape's face, from the shape's frame to its cell: turned
 * toward [dir] and, upside down, mirrored top to bottom. */
static void shape_corner(int form, const int8_t* in, int* out) {
    int x = in[0], z = in[2];
    switch (FORM_DIR(form)) {
    case DIR_PZ: out[0] = 4 - x; out[2] = 4 - z; break;
    case DIR_PX: out[0] = 4 - z; out[2] = x; break;
    case DIR_NX: out[0] = z; out[2] = 4 - x; break;
    default: out[0] = x; out[2] = z; break;
    }
    out[1] = form & FORM_FLIP ? 4 - in[1] : in[1];
}

/* A face of a block cut into a shape, as whoever draws it needs it: four
 * corners in quarters of a block inside the cell, counter-clockwise seen
 * from outside (a face of three has its last twice); which way it faces
 * (0-5 as a cube's faces, 6 a slope facing up, 7 one facing down); the
 * side of the cell it lies on (0-5), or -1; where each corner is on the
 * texture, in quarters. */
#define FORM_FACES_MOST 12
typedef struct {
    int at[4][3];
    int uv[4][2];
    int face, side;
} FormFace;

/* The faces of the block of [form], from the shape's table turned and
 * mirrored as the form says. Returns how many (0 for a whole cube). */
static int form_faces(int form, FormFace* out) {
    int n_out = 0, shape = FORM_SHAPE(form);
    if (shape == SHAPE_CUBE || !form_known(form)) return 0;
    const ShapeFace* faces = shape_faces[shape];
    for (int k = 0; k < FORM_FACES_MOST && faces[k].n; k++) {
        FormFace* f = &out[n_out];
        int (*c)[3] = f->at, n = faces[k].n;
        for (int i = 0; i < n; i++) shape_corner(form, faces[k].at[i], c[i]);
        f->side = -1;
        for (int axis = 0; axis < 3 && f->side < 0; axis++)
            for (int edge = 0; edge <= 4 && f->side < 0; edge += 4) {
                int all = 1;
                for (int i = 0; i < n; i++) all = all && c[i][axis] == edge;
                if (all) f->side = axis == 0 ? (edge ? 0 : 1) : axis == 1 ? (edge ? 2 : 3) : (edge ? 4 : 5);
            }
        /* Which way it faces: out of the shape, toward the open air. */
        float ax = c[1][0] - c[0][0], ay = c[1][1] - c[0][1], az = c[1][2] - c[0][2];
        float bx = c[2][0] - c[0][0], by = c[2][1] - c[0][1], bz = c[2][2] - c[0][2];
        float nx = ay * bz - az * by, ny = az * bx - ax * bz, nz = ax * by - ay * bx, len = sqrtf(nx * nx + ny * ny + nz * nz);
        if (len <= 0) continue;
        nx /= len; ny /= len; nz /= len;
        float mx = 0, my = 0, mz = 0;
        for (int i = 0; i < n; i++) { mx += c[i][0]; my += c[i][1]; mz += c[i][2]; }
        float px = mx / n / 4 + nx * 0.05f, py = my / n / 4 + ny * 0.05f, pz = mz / n / 4 + nz * 0.05f, lo, hi;
        if (px > 0 && px < 1 && pz > 0 && pz < 1 && py > 0 && py < 1 && form_span(form, px, pz, px, pz, &lo, &hi) && py >= lo &&
            py <= hi) { /* into the shape: the other way round */
            for (int i = 0; i < n / 2; i++)
                for (int a = 0; a < 3; a++) { int t = c[i][a]; c[i][a] = c[n - 1 - i][a]; c[n - 1 - i][a] = t; }
            nx = -nx; ny = -ny; nz = -nz;
        }
        if (n == 3) memcpy(c[3], c[2], sizeof c[3]);
        f->face = fabsf(nx) > 0.99f ? (nx > 0 ? 0 : 1) : fabsf(ny) > 0.99f ? (ny > 0 ? 2 : 3) : fabsf(nz) > 0.99f ? (nz > 0 ? 4 : 5)
                : ny > 0 ? 6 : 7;
        for (int i = 0; i < 4; i++) { /* on the texture, from where the face lies */
            if (fabsf(ny) >= fabsf(nx) && fabsf(ny) >= fabsf(nz)) { f->uv[i][0] = c[i][0]; f->uv[i][1] = c[i][2]; }
            else if (fabsf(nx) >= fabsf(nz)) { f->uv[i][0] = c[i][2]; f->uv[i][1] = 4 - c[i][1]; }
            else { f->uv[i][0] = c[i][0]; f->uv[i][1] = 4 - c[i][1]; }
        }
        n_out++;
    }
    return n_out;
}

/* ---- Columns ------------------------------------------------------------ */

/* The cells of a column as tall as a place may be, and of one as every
 * place was before version 28 of the save. */
#define COLUMN_CELLS_MOST (CHUNK * WY_MOST * CHUNK)
#define COLUMN_CELLS_OLD (CHUNK * WY_BEFORE_28 * CHUNK)

/* [cells] cells run-length encoded as (count 1-255, byte) pairs. Returns
 * the size: nothing for no cells. */
static size_t encode_runs(const uint8_t* cells, size_t count, uint8_t* out) {
    size_t size = 0;
    int run_byte = -1, run = 0;
    for (size_t k = 0; k < count; k++) {
        int b = cells[k];
        if (b == run_byte && run < 255) { run++; continue; }
        if (run) { out[size++] = (uint8_t)run; out[size++] = (uint8_t)run_byte; }
        run_byte = b;
        run = 1;
    }
    if (run) { out[size++] = (uint8_t)run; out[size++] = (uint8_t)run_byte; }
    return size;
}

/* Whether any of a column of forms is not 0 (NULL: none). */
static int forms_any(const Column* forms) {
    if (!forms) return 0;
    for (int k = 0; k < forms->sections; k++)
        if (section_other(forms, k, 0)) return 1;
    return 0;
}

/* ---- Carved blocks ------------------------------------------------------ */

/* The carvings of a column: each a block carved into res x res x res
 * little cubes, one bit each (1: there), x outermost, then y, then z,
 * the lowest bit of each byte first. Each keeps its own resolution, 8 or
 * 16 (the chisel cuts at chisel_res, chisel.c). A carved block's form
 * says which carving it is (CARVING_OF), and the same carving in many
 * blocks of a column is kept once. A column keeps at
 * most CARVINGS_MOST of them (as many as a form can name), of either
 * resolution, in up to CARVING_BYTES_MOST bytes of cubes; carvings no
 * block uses any more are let go when room is needed (carvings_tidy). A
 * column in memory holds only the room its carvings take, grown as it
 * takes more (carving_put): a carving of 16 is 512 bytes, 64 of them 32
 * KB, only in a column that has them. */
#define CARVINGS_MOST 64
#define CARVING_BYTES_MOST (CARVINGS_MOST * 512)
#define CARVE_RES 8
typedef struct {
    int count;                          /* carvings, 0 to CARVINGS_MOST */
    uint8_t res[CARVINGS_MOST];         /* each one's: 8 or 16 */
    uint16_t at[CARVINGS_MOST];         /* where its cubes start in bits */
    int used;                           /* bytes of bits taken */
    int room;                           /* bytes of bits it has room for */
    uint8_t bits[];                     /* room of them */
} Carvings;
#define CARVINGS_HEAD offsetof(Carvings, bits)
/* Room for all a column may keep: carvings read or gathered whole before
 * they are a column's own (decode_carvings, carvings_tidy). */
typedef union {
    Carvings c;
    uint8_t whole[sizeof(Carvings) + CARVING_BYTES_MOST];
} CarvingsAll;

/* A column's carvings, room bytes of cubes, none yet; NULL when memory ran out. */
static Carvings* carvings_new(int room) {
    Carvings* cv = malloc(CARVINGS_HEAD + (size_t)room);
    if (!cv) return NULL;
    memset(cv, 0, CARVINGS_HEAD);
    cv->room = room;
    return cv;
}

/* A column's own copy of cv, with the room its cubes take. */
static Carvings* carvings_copy(const Carvings* cv) {
    Carvings* c = carvings_new(cv->used > 0 ? cv->used : 1);
    if (!c) return NULL;
    int room = c->room;
    memcpy(c, cv, CARVINGS_HEAD);
    c->room = room;
    memcpy(c->bits, cv->bits, (size_t)cv->used);
    return c;
}

/* Grows a column's carvings *cv to have room for [more] bytes of cubes
 * after those it has (twice its room, at most CARVING_BYTES_MOST). Returns
 * 0, leaving it as it was, when it cannot. */
static int carvings_grow(Carvings** cv, size_t more) {
    size_t need = (size_t)(*cv)->used + more;
    if (need <= (size_t)(*cv)->room) return 1;
    if (need > CARVING_BYTES_MOST) return 0;
    size_t room = (size_t)(*cv)->room * 2;
    room = room < need ? need : room > CARVING_BYTES_MOST ? CARVING_BYTES_MOST : room;
    Carvings* c = realloc(*cv, CARVINGS_HEAD + room);
    if (!c) return 0;
    c->room = (int)room;
    *cv = c;
    return 1;
}

/* The bytes a carving of [res] takes, or 0 when no carving has it. */
static size_t carving_size(int res) { return res == 8 || res == 16 ? (size_t)res * res * res / 8 : 0; }

/* Which of cv is the carving of [res] with these cubes: an old one when
 * it is the same, else a new one. Returns -1 when there is no room. */
static int carvings_add(Carvings* cv, int res, const uint8_t* bits) {
    size_t size = carving_size(res);
    if (!size) return -1;
    for (int k = 0; k < cv->count; k++)
        if (cv->res[k] == res && memcmp(cv->bits + cv->at[k], bits, size) == 0) return k;
    if (cv->count >= CARVINGS_MOST || cv->used + (int)size > cv->room) return -1;
    cv->res[cv->count] = (uint8_t)res;
    cv->at[cv->count] = (uint16_t)cv->used;
    memcpy(cv->bits + cv->used, bits, size);
    cv->used += (int)size;
    return cv->count++;
}

/* ---- The pieces of carvings ----------------------------------------------- */

/* A carving cut into pieces of PIECE_SIDE x PIECE_SIDE x PIECE_SIDE little cubes (64 bits:
 * bit (x * PIECE_SIDE + y) * PIECE_SIDE + z of the piece), each piece kept once in a
 * dictionary of the world's: a carving that waits or is saved is the list
 * of its pieces' numbers ((res / PIECE_SIDE) cubed of them, x outermost, then y,
 * then z), and a carved rail of a thousand blocks, or the faces and edges
 * many carvings share, costs a piece each. 0 is the empty piece and 1 the
 * full one, never kept. A number once given stays good for the world's
 * life (the bytes of a column that waits, or of a place made to stay,
 * hold it), so the dictionary only grows, to PIECES_MOST; past it a
 * carving is kept as its cubes. A column in memory keeps its carvings as
 * cubes (Carvings), as whoever reads a cell wants them; another player is
 * sent them as cubes too (encode_carvings with [whole]), and a save keeps
 * the dictionary (save.c, version 37). */
#define PIECE_SIDE 4
#define PIECES_MOST (1u << 18) /* 2 MB of them */
typedef struct {
    uint64_t* bits;  /* of piece n, from 2 */
    uint32_t count;  /* the next number: 2 when none is kept */
    uint32_t most;   /* room in bits */
    uint32_t* index; /* a hash table of numbers, 0 where none: index_size of them */
    uint32_t index_size;
} PieceDict;
static PieceDict world_pieces = {NULL, 2, 0, NULL, 0};
/* The dictionary columns are read and written by: the world's, or one
 * being read from a save until the save is found whole. */
static PieceDict* pieces = &world_pieces;

static uint32_t piece_hash(uint64_t b) {
    b ^= b >> 33;
    b *= 0xff51afd7ed558ccdull;
    b ^= b >> 33;
    return (uint32_t)b;
}

/* Lets go of a dictionary's pieces: none kept. */
static void pieces_clear(PieceDict* d) {
    free(d->bits);
    free(d->index);
    *d = (PieceDict){NULL, 2, 0, NULL, 0};
}

/* The number of the piece with these cubes in d: an old one, else a new
 * one. 0 and 1 for the empty and the full piece; UINT32_MAX when there is
 * no room (PIECES_MOST, or memory ran out). */
static uint32_t piece_of(PieceDict* d, uint64_t bits) {
    if (!bits) return 0;
    if (bits == ~0ull) return 1;
    if (d->index_size) {
        for (uint32_t h = piece_hash(bits) & (d->index_size - 1);; h = (h + 1) & (d->index_size - 1)) {
            uint32_t n = d->index[h];
            if (!n) break;
            if (d->bits[n - 2] == bits) return n;
        }
    }
    if (d->count - 2 >= PIECES_MOST) return UINT32_MAX;
    if (d->count - 2 == d->most) {
        uint32_t most = d->most ? d->most * 2 : 256;
        uint64_t* more = realloc(d->bits, (size_t)most * sizeof *more);
        if (!more) return UINT32_MAX;
        d->bits = more;
        d->most = most;
    }
    if ((d->count - 1) * 2 > d->index_size) { /* the table at most half full */
        uint32_t size = d->index_size ? d->index_size * 2 : 512;
        uint32_t* table = calloc(size, sizeof *table);
        if (!table) return UINT32_MAX;
        for (uint32_t n = 2; n < d->count; n++) {
            uint32_t h = piece_hash(d->bits[n - 2]) & (size - 1);
            while (table[h]) h = (h + 1) & (size - 1);
            table[h] = n;
        }
        free(d->index);
        d->index = table;
        d->index_size = size;
    }
    uint32_t n = d->count++;
    d->bits[n - 2] = bits;
    uint32_t h = piece_hash(bits) & (d->index_size - 1);
    while (d->index[h]) h = (h + 1) & (d->index_size - 1);
    d->index[h] = n;
    return n;
}

/* The bytes the world's dictionary takes in memory (it counts with the
 * blocks, and never leaves on a cut: the columns that wait name it). */
static size_t pieces_bytes(void) {
    return (size_t)world_pieces.most * sizeof *world_pieces.bits + (size_t)world_pieces.index_size * sizeof *world_pieces.index;
}

/* The cubes of piece n of d, or 0 with *ok cleared when d has none. */
static uint64_t piece_bits(const PieceDict* d, uint32_t n, int* ok) {
    if (n == 0) return 0;
    if (n == 1) return ~0ull;
    if (n >= d->count) {
        *ok = 0;
        return 0;
    }
    return d->bits[n - 2];
}

/* The piece at pi, pj, pk of a carving of [res] (bits as a Carvings holds
 * them: bit (x * res + y) * res + z). */
static uint64_t piece_cut(const uint8_t* bits, int res, int pi, int pj, int pk) {
    uint64_t p = 0;
    for (int x = 0; x < PIECE_SIDE; x++)
        for (int y = 0; y < PIECE_SIDE; y++)
            for (int z = 0; z < PIECE_SIDE; z++) {
                size_t b = ((size_t)(pi * PIECE_SIDE + x) * res + (size_t)(pj * PIECE_SIDE + y)) * res + (size_t)(pk * PIECE_SIDE + z);
                if (bits[b >> 3] >> (b & 7) & 1) p |= 1ull << ((x * PIECE_SIDE + y) * PIECE_SIDE + z);
            }
    return p;
}

/* Puts piece p at pi, pj, pk of a carving of [res]. */
static void piece_lay(uint8_t* bits, int res, int pi, int pj, int pk, uint64_t p) {
    for (int x = 0; x < PIECE_SIDE; x++)
        for (int y = 0; y < PIECE_SIDE; y++)
            for (int z = 0; z < PIECE_SIDE; z++) {
                size_t b = ((size_t)(pi * PIECE_SIDE + x) * res + (size_t)(pj * PIECE_SIDE + y)) * res + (size_t)(pk * PIECE_SIDE + z);
                if (p >> ((x * PIECE_SIDE + y) * PIECE_SIDE + z) & 1) bits[b >> 3] |= (uint8_t)(1u << (b & 7));
                else bits[b >> 3] &= (uint8_t)~(1u << (b & 7));
            }
}

/* A number as bytes, 7 bits a byte, the lowest first, the top bit of each
 * but the last set. Returns how many. */
static size_t varint_put(uint8_t* out, uint32_t n) {
    size_t k = 0;
    while (n >= 0x80) {
        out[k++] = (uint8_t)(n | 0x80);
        n >>= 7;
    }
    out[k++] = (uint8_t)n;
    return k;
}

/* Reads what varint_put wrote at data[*at], at most 4 bytes, inside [size]. */
static int varint_take(const uint8_t* data, size_t size, size_t* at, uint32_t* n) {
    *n = 0;
    for (int k = 0; k < 4 && *at < size; k++) {
        uint8_t b = data[(*at)++];
        *n |= (uint32_t)(b & 0x7f) << (7 * k);
        if (!(b & 0x80)) return 1;
    }
    return 0;
}

/* Whether encode_carvings writes cubes, not pieces' numbers: for another
 * player, who has no dictionary of this world's, and for a save of a
 * version before 37 (the tests). */
static int carvings_whole;

/* Carvings as bytes, after a column's forms: how many, then each one's
 * resolution (8 or 16) and its cubes; or, from version 37 of the save and
 * as a column waits, its resolution with 0x80 set and its pieces' numbers
 * in the dictionary (varint_put). One whose pieces find no room in the
 * dictionary is kept as its cubes. Returns the size. */
static size_t encode_carvings(const Carvings* cv, uint8_t* out) {
    size_t size = 0;
    out[size++] = (uint8_t)cv->count;
    for (int k = 0; k < cv->count; k++) {
        int res = cv->res[k], side = res / PIECE_SIDE;
        size_t n = carving_size(res), at = size;
        const uint8_t* bits = cv->bits + cv->at[k];
        int whole = carvings_whole;
        if (!whole) {
            out[size++] = (uint8_t)(res | 0x80);
            for (int pi = 0; pi < side && !whole; pi++)
                for (int pj = 0; pj < side && !whole; pj++)
                    for (int pk = 0; pk < side && !whole; pk++) {
                        uint32_t id = piece_of(pieces, piece_cut(bits, res, pi, pj, pk));
                        if (id == UINT32_MAX) whole = 1;
                        else size += varint_put(out + size, id);
                    }
        }
        if (whole) { /* as its cubes */
            size = at;
            out[size++] = (uint8_t)res;
            memcpy(out + size, bits, n);
            size += n;
        }
    }
    return size;
}

/* Reads what encode_carvings wrote, all of [size], into out (a
 * CarvingsAll's: a column's own is a copy, carvings_copy): 0 when it is
 * not exactly one whole table of carvings of known resolutions that fits,
 * or names a piece the dictionary does not have. */
static int decode_carvings(const uint8_t* data, size_t size, Carvings* out) {
    memset(out, 0, CARVINGS_HEAD);
    out->room = CARVING_BYTES_MOST;
    if (size < 1 || data[0] < 1 || data[0] > CARVINGS_MOST) return 0;
    size_t at = 1;
    for (int k = 0; k < data[0]; k++) {
        if (at >= size) return 0;
        int res = data[at] & 0x7f, as_pieces = data[at] & 0x80;
        size_t n = carving_size(res);
        if (!n || out->used + n > CARVING_BYTES_MOST) return 0;
        out->res[k] = (uint8_t)res;
        out->at[k] = (uint16_t)out->used;
        at++;
        if (as_pieces) {
            int side = res / PIECE_SIDE, ok = 1;
            for (int pi = 0; pi < side; pi++)
                for (int pj = 0; pj < side; pj++)
                    for (int pk = 0; pk < side; pk++) {
                        uint32_t id = 0;
                        if (!varint_take(data, size, &at, &id)) return 0;
                        piece_lay(out->bits + out->used, res, pi, pj, pk, piece_bits(pieces, id, &ok));
                    }
            if (!ok) return 0;
        } else {
            if (at + n > size) return 0;
            memcpy(out->bits + out->used, data + at, n);
            at += n;
        }
        out->used += (int)n;
    }
    out->count = data[0];
    return at == size;
}

static int forms_carved(const Column* forms) {
    if (!forms) return 0;
    for (int k = 0; k < forms->sections; k++) {
        if (!forms->part[k]) {
            if (form_carved(forms->fill[k])) return 1;
            continue;
        }
        for (size_t i = 0; i < SECTION_CELLS; i++)
            if (form_carved(forms->part[k][i])) return 1;
    }
    return 0;
}

/* A column as bytes: how a save keeps a chunk, how it goes to another
 * player, and how it waits while nobody is near it. From version 28 of the
 * save:
 *
 *   0            (no run of the older bytes starts so: they are told apart by it)
 *   sections     how many it has, 1 to SECTIONS_MOST
 *   a mask       a bit for each section, the lowest of the first byte first:
 *                1 when anything but air is in it
 *   its blocks   of the sections marked, run-length encoded as (count 1-255,
 *                block id) pairs, the lowest section first, and in each x
 *                outermost, then y, then z
 *   its forms    if any is not 0, of the same sections the same way
 *   its carvings if any block is carved (encode_carvings)
 *
 * A section of air keeps no form (a form belongs to a block). Before 28, a
 * column was WY_BEFORE_28 high: its blocks run-length encoded the same way
 * but x outermost, then y, then z across all of it; then, if any of its
 * forms is not 0 (from version 18), its forms the same way; then, if any
 * block is carved (from version 19), its carvings. Those bytes are still
 * read (decode_column_all) wherever they wait: a world saved before 28 is
 * not written anew to open. At most COLUMN_ENCODED_MAX bytes. forms and
 * carvings may be NULL: all 0, none. */
#define COLUMN_ENCODED_MAX (2 + SECTIONS_MOST / 8 + 4 * COLUMN_CELLS_MOST + 1 + CARVINGS_MOST + CARVING_BYTES_MOST)
static size_t encode_column(const Column* c, const Column* forms, const Carvings* carvings, uint8_t* out) {
    static uint8_t cells[COLUMN_CELLS_MOST];
    int sections = c->sections, marked = 0;
    size_t size = 2 + (size_t)(sections + 7) / 8;
    out[0] = 0;
    out[1] = (uint8_t)sections;
    memset(out + 2, 0, (size_t)(sections + 7) / 8);
    for (int k = 0; k < sections; k++)
        if (section_other(c, k, AIR)) {
            out[2 + k / 8] |= (uint8_t)(1u << (k % 8));
            if (c->part[k]) memcpy(cells + (size_t)marked * SECTION_CELLS, c->part[k], SECTION_CELLS);
            else memset(cells + (size_t)marked * SECTION_CELLS, c->fill[k], SECTION_CELLS);
            marked++;
        }
    size += encode_runs(cells, (size_t)marked * SECTION_CELLS, out + size);
    if (!marked || !forms_any(forms)) return size;
    marked = 0;
    for (int k = 0; k < sections; k++) {
        if (!(out[2 + k / 8] >> (k % 8) & 1)) continue;
        if (forms->part[k]) memcpy(cells + (size_t)marked * SECTION_CELLS, forms->part[k], SECTION_CELLS);
        else memset(cells + (size_t)marked * SECTION_CELLS, forms->fill[k], SECTION_CELLS);
        marked++;
    }
    size_t at = size;
    size += encode_runs(cells, (size_t)marked * SECTION_CELLS, out + size);
    int some = 0; /* the forms there were may all have been in air */
    for (size_t i = at + 1; i < size && !some; i += 2) some = out[i] != 0;
    if (!some) return at;
    if (carvings && carvings->count && forms_carved(forms)) size += encode_carvings(carvings, out + size);
    return size;
}

/* The same as columns were before version 28 (for the tests, to write an
 * older world: save_as_old): c is WY_BEFORE_28 high. */
static size_t encode_column_old(const Column* c, const Column* forms, const Carvings* carvings, uint8_t* out) {
    static uint8_t cells[COLUMN_CELLS_OLD];
    column_flat(c, cells);
    size_t size = encode_runs(cells, COLUMN_CELLS_OLD, out);
    if (!forms_any(forms)) return size;
    column_flat(forms, cells);
    size += encode_runs(cells, COLUMN_CELLS_OLD, out + size);
    if (carvings && carvings->count && forms_carved(forms)) size += encode_carvings(carvings, out + size);
    return size;
}

/* Reads runs into [count] cells; forms 0, blocks: a mod's block whose mod
 * is gone becomes stone; 1, forms: one this game does not know is refused;
 * 2, any bytes, as they come. Returns the bytes read (0 for no cells), or
 * -1 when they are not whole. */
static long decode_runs(const uint8_t* data, size_t size, uint8_t* cells, size_t count, int forms) {
    size_t done = 0, i = 0;
    for (; i + 1 < size && done < count; i += 2) {
        int run = data[i], b = data[i + 1];
        if (run == 0 || done + (size_t)run > count) return -1;
        if (forms == 1) {
            if (!form_kept(b)) return -1;
        } else if (forms == 0) {
            if (b >= ITEM_BASE) return -1;
            if (b >= BLOCK_TYPES && !is_mod_block(b)) b = STONE;
        }
        memset(cells + done, b, (size_t)run);
        done += (size_t)run;
    }
    return done == count ? (long)i : -1;
}

/* Where the blocks' runs of a column's bytes begin, how many cells they
 * cover, and which sections (sections, marked: for bytes from before
 * version 28, all of WY_BEFORE_28). Returns 0 when the bytes do not start
 * as a column's. */
static int column_head(const uint8_t* data, size_t size, size_t* at, size_t* cells, int* sections, uint8_t marked[SECTIONS_MOST]) {
    if (size >= 1 && data[0] != 0) { /* before version 28 */
        *at = 0;
        *cells = COLUMN_CELLS_OLD;
        *sections = WY_BEFORE_28 / SECTION;
        for (int k = 0; k < SECTIONS_MOST; k++) marked[k] = k < *sections;
        return 1;
    }
    if (size < 2 || data[1] < 1 || data[1] > SECTIONS_MOST || size < 2 + (size_t)(data[1] + 7) / 8) return 0;
    *sections = data[1];
    *at = 2 + (size_t)(data[1] + 7) / 8;
    int n = 0;
    for (int k = 0; k < SECTIONS_MOST; k++) {
        marked[k] = k < *sections && (data[2 + k / 8] >> (k % 8) & 1);
        n += marked[k];
    }
    for (int k = *sections; k < (*sections + 7) / 8 * 8; k++)
        if (data[2 + k / 8] >> (k % 8) & 1) return 0; /* a section past its height */
    *cells = (size_t)n * SECTION_CELLS;
    return 1;
}

/* out becomes the cells read by column_head and decode_runs ([cells] of
 * them, as head said): before version 28 a whole column, x, then y, then
 * z; else the marked sections one after another, the others air. */
static int column_take(Column* out, const uint8_t* cells, int sections, const uint8_t marked[SECTIONS_MOST], int old) {
    if (old) return column_from_flat(out, cells, sections);
    column_reset(out, sections, 0);
    size_t at = 0;
    for (int k = 0; k < sections; k++) {
        if (!marked[k]) continue;
        const uint8_t* part = cells + at;
        at += SECTION_CELLS;
        int same = 1;
        for (size_t i = 1; i < SECTION_CELLS && same; i++) same = part[i] == part[0];
        out->fill[k] = part[0];
        if (same) continue;
        if (!(out->part[k] = malloc(SECTION_CELLS))) {
            column_reset(out, sections, 0);
            return 0;
        }
        memcpy(out->part[k], part, SECTION_CELLS);
    }
    return 1;
}

/* Reads what encode_column wrote (or a column of an older version): the
 * blocks into out, the forms into forms (all 0 when there were none) with
 * *has_forms saying whether any was not 0, and the carvings into carvings
 * (count 0 when there were none). Returns 0 when the bytes are not a whole
 * column, or a carved block is not one of its carvings, or memory ran out
 * (then out, forms and carvings may hold anything). */
static int decode_column_all(const uint8_t* data, size_t size, Column* out, Column* forms, int* has_forms, Carvings* carvings) {
    static uint8_t cells[COLUMN_CELLS_MOST];
    size_t at = 0, count = 0;
    int sections = 0;
    uint8_t marked[SECTIONS_MOST];
    *has_forms = 0;
    carvings->count = carvings->used = 0;
    if (!column_head(data, size, &at, &count, &sections, marked)) return 0;
    int old = data[0] != 0;
    column_reset(forms, sections, 0);
    long used = decode_runs(data + at, size - at, cells, count, 0);
    if (used < 0 || !column_take(out, cells, sections, marked, old)) return 0;
    at += (size_t)used;
    if (at == size) return 1;
    long more = count ? decode_runs(data + at, size - at, cells, count, 1) : -1;
    if (more <= 0 || !column_take(forms, cells, sections, marked, old)) return 0;
    *has_forms = 1;
    at += (size_t)more;
    if (at < size && !decode_carvings(data + at, size - at, carvings)) return 0;
    for (size_t k = 0; k < count; k++)
        if (form_carved(cells[k]) && CARVING_OF(cells[k]) >= carvings->count) return 0;
    return 1;
}

/* The same, for whoever needs only the blocks and the forms. */
static int decode_column_forms(const uint8_t* data, size_t size, Column* out, Column* forms, int* has_forms) {
    static CarvingsAll carvings_all;
    Carvings* carvings = &carvings_all.c;
    return decode_column_all(data, size, out, forms, has_forms, carvings);
}

/* The same, for whoever needs only the blocks. */
static int decode_column(const uint8_t* data, size_t size, Column* out) {
    static Column forms;
    int has_forms;
    return decode_column_forms(data, size, out, &forms, &has_forms);
}

/* How many of the blocks in a column's bytes give light, without making a
 * column of them. */
static int gives_light(int b);
static int column_bytes_lights(const uint8_t* data, size_t size) {
    size_t at = 0, count = 0, done = 0;
    int sections = 0, n = 0;
    uint8_t marked[SECTIONS_MOST];
    if (!column_head(data, size, &at, &count, &sections, marked)) return 0;
    for (; at + 1 < size && done < count; at += 2) {
        done += data[at];
        if (gives_light(data[at + 1])) n += data[at];
    }
    return n;
}

/* What saves before version 18 kept of a block turned toward whoever
 * placed it (a kiln, a chest), in a list beside the blocks: read into its
 * form now. Faces: 0 +x, 1 -x, 4 +z, 5 -z. */
#define MAX_FACINGS 512
typedef struct {
    int16_t x, y, z;
    uint8_t face, used;
} Facing;

/* ---- Dimensions -------------------------------------------------------- */

/* The game holds several places at once, each with its own blocks: the
 * world, the other side, a lab. Each player is in one of them (Seat.dim),
 * and the rules act in one at a time: the one here_i names, as they act
 * for one player at a time (me, seats.c). What a place has of its own is
 * kept once for each dimension and reached through the same names as when
 * there was one world only: its blocks and its side (world_chunks) here,
 * and in the parts they belong to its lamps, beacons, notes, creatures,
 * chests and what lies on its ground.
 *
 * dims[0] is the world: always there. The others are made, entered and
 * left through dims.c, which also puts away what nobody is in. */
/* Room for the world, the other side, the lab and an Antessala for each of
 * 128 players at once, with some to spare: the same on every build, so a
 * place's number means the same to a phone and to a server. How many may
 * be open at once is dims_most (dims.c): fewer on a phone. A slot nobody
 * has used is never written, and costs the phone nothing it holds. */
#define MAX_DIMS 144
enum { DIM_WORLD, DIM_OTHER, DIM_LAB, DIM_ANTE, DIM_KINDS }; /* DIM_ANTE: a player's Antessala (antessala.c) */

typedef struct {
    int used; /* this slot holds a place */
    int kind; /* DIM_* */
    int id;   /* which of its kind (a lab's number) */
    int born; /* another number for each place made in this slot: whoever shows or sends it tells a new one by it */
    int keep; /* nobody in it: 1, its blocks are put away and it waits; 0, it is gone */
    int chunks; /* a side */
    int height; /* in blocks: WY_BEFORE_28 for all but a world made from version 28 on */
    int sea;    /* the water's top (WATER_LEVEL): SEA_BEFORE_GEOGRAPHY but in a world of the free geography */
    /* What it holds of each chunk (Slot, below), in regions of
     * SLOT_REGION x SLOT_REGION chunks made when something first touches
     * one of theirs: regions_side x regions_side of them, NULL where none
     * is yet. */
    struct SlotRegion** regions;
    int regions_side;
    /* 1: a chunk nobody has touched is made from the seed (the world, once
     * made or loaded); 0: it is all air (any other place, a client's). */
    int seeded;
    int woken; /* columns brought back from packed so far */
    int grown; /* columns made from the seed so far */
    /* What its kind keeps of it in a save, as the bytes came from one, while
     * no part of the game is there to read them (save.c, SaveKeeper). */
    uint8_t* own;
    uint32_t own_size;
} Dim;
/* A piece of a save file (save.c): where it is, how many bytes, and their
 * hash (bytes_hash). */
typedef struct {
    uint32_t at, size; /* where in the file, and how many bytes */
    uint64_t hash;     /* bytes_hash of them */
} Piece;

/* The journal of a column of the world that is not in memory: the simple
 * blocks put in it far from everyone (world_put_far, inventory.c), one
 * entry a cell, the last one put. Nothing else changes a column that is
 * not in memory, so laying it over the column as it waits gives the
 * column as if each block had been put then: when the column wakes
 * (column_wake) it is laid over it and let go, and whoever only looks
 * (column_peek, forms_peek) reads it over what waits. The save keeps it
 * beside the columns (version 34), so a column that only gained a journal
 * is not written again. Only the world has journals; a column never made
 * gets none (it is made once, on the first work). */
typedef struct {
    uint8_t xz;    /* x * CHUNK + z, inside the column */
    uint8_t block; /* one that fits a journal (journal_fits) */
    uint16_t y;
    uint8_t form; /* never a carved one */
    uint8_t zero;
} JournalEntry;
typedef struct {
    uint16_t count, most;
    JournalEntry at[];
} Journal;
#define JOURNAL_COLUMN_MOST 512   /* entries a column: past it, the column wakes and is put away again */
#define JOURNAL_WORLD_MOST 32768  /* in all the world (192 KB): past it, the fullest is laid over its column */
static int journal_total;         /* entries in all of the world's journals */

/* A block a journal may hold, put or taken: the plain ones, and those
 * whose record lives outside the column and is told at once when one is
 * put far away (a Lamp-post's, a beacon's, a chest's, made when it is
 * first opened; the light counted in the chunk). Not what the laws move
 * (water, fire, a workstation's heat), a portal (its owner and door), a
 * laboratory's machine or a mod's block. */
static int journal_fits(int b) {
    switch (b) {
    case AIR: case GRASS: case DIRT: case STONE: case SAND: case WOOD: case LEAVES: case PLANKS: case STONE_BRICKS:
    case BRICKS: case GLASS: case ROOF: case PLASTER: case CONCRETE: case METAL: case COAL_STONE:
    case LAMP: case LIT_WINDOW: case LUME: case LAMPPOST: case BEACON_OFF: case BEACON_ON: case CHEST:
        return 1;
    default:
        return 0;
    }
}

/* What a place holds of one of its chunks. A chunk nobody has touched has
 * none of its own (slot_seen gives the place's default): fresh in a
 * seeded place, all air in another. */
typedef struct {
    /* Its column in memory, or NULL: then it is put away in packed
     * (encode_column) and comes back when something touches it, or was
     * never touched (fresh, or all air). */
    Column* column;
    uint8_t* packed;
    uint32_t packed_size;
    /* The forms of a column in memory (a column of them, as its blocks), or
     * NULL while all are 0; a column put away keeps them in its packed
     * bytes. */
    Column* forms;
    /* The carvings of a column in memory, or NULL while it has none; one
     * put away keeps them in its packed bytes too. */
    Carvings* carvings;
    /* The blocks put in it while it was not in memory (above), or NULL. */
    Journal* journal;
    /* Where the world's save (save.c, saved_file) keeps this chunk, as the
     * last save or load left it (size 0: it keeps none). A chunk neither in
     * memory nor put away is read from there when something touches it. */
    Piece disk;
    uint16_t lights; /* what gives light in its column, counted as it went to the disk */
    uint16_t lamps; /* lamps in it (light.c) */
    /* 1: nobody has been near this column yet. It is nowhere, and is made
     * from the seed when something touches it (column_from_seed, below).
     * Only the world has such columns; a save keeps the others. */
    uint8_t fresh;
    /* Changed since it was last looked at by whoever shows the place
     * (mesh.c): 2, its blocks changed; 1, only the lamp light in it did. The
     * one who reads it sets it back to 0. */
    uint8_t dirty;
    /* The same for whoever sends the place to other players (net.c): 1, its
     * blocks changed since it was last sent. */
    uint8_t news;
} Slot;
#define SLOT_REGION 16
typedef struct SlotRegion {
    Slot at[SLOT_REGION][SLOT_REGION];
    struct MadeList* made; /* the pieces made by their steps that start in it (made.c), or NULL */
} SlotRegion;

/* Not given in place: with MAX_DIMS of them, the game's file would carry
 * every slot's bytes. The world is put in its slot as the game starts. */
static Dim dims[MAX_DIMS];
__attribute__((constructor)) static void dims_start(void) { dims[0] = (Dim){.used = 1, .kind = DIM_WORLD, .keep = 1, .chunks = 8, .height = WY_BEFORE_28, .sea = SEA_BEFORE_GEOGRAPHY}; }
static int here_i;
#define this_dim (&dims[here_i])
#define world_chunks (this_dim->chunks)

/* What place d holds of chunk ci, cj, to read: its own, or (a chunk nobody
 * has touched, or outside the place) the place's default. */
static const Slot slot_fresh = {.fresh = 1}, slot_none = {0};
static inline const Slot* slot_seen(const Dim* d, int ci, int cj) {
    if ((unsigned)ci >= (unsigned)d->chunks || (unsigned)cj >= (unsigned)d->chunks) return &slot_none;
    int ri = ci / SLOT_REGION, rj = cj / SLOT_REGION;
    const SlotRegion* r = ri < d->regions_side && rj < d->regions_side ? d->regions[ri * d->regions_side + rj] : NULL;
    if (r) return &r->at[ci % SLOT_REGION][cj % SLOT_REGION];
    return d->seeded ? &slot_fresh : &slot_none;
}

/* The same, to write: made (with its region) when it was the default. A
 * chunk outside the place, or with memory run out, writes to a slot of no
 * chunk, which nothing reads back (what is written there is lost). */
static Slot slot_lost;
static Slot* slot_for(Dim* d, int ci, int cj) {
    if ((unsigned)ci >= (unsigned)d->chunks || (unsigned)cj >= (unsigned)d->chunks) {
        memset(&slot_lost, 0, sizeof slot_lost);
        return &slot_lost;
    }
    int ri = ci / SLOT_REGION, rj = cj / SLOT_REGION, need = (d->chunks + SLOT_REGION - 1) / SLOT_REGION;
    if (need > d->regions_side) { /* the place grew: a table as wide, the regions where they were */
        SlotRegion** wider = calloc((size_t)need * need, sizeof *wider);
        if (!wider) {
            memset(&slot_lost, 0, sizeof slot_lost);
            return &slot_lost;
        }
        for (int i = 0; i < d->regions_side; i++)
            for (int j = 0; j < d->regions_side; j++) wider[i * need + j] = d->regions[i * d->regions_side + j];
        free(d->regions);
        d->regions = wider;
        d->regions_side = need;
    }
    SlotRegion** r = &d->regions[ri * d->regions_side + rj];
    if (!*r) {
        if (!(*r = malloc(sizeof **r))) {
            memset(&slot_lost, 0, sizeof slot_lost);
            return &slot_lost;
        }
        for (int i = 0; i < SLOT_REGION; i++)
            for (int j = 0; j < SLOT_REGION; j++) (*r)->at[i][j] = d->seeded ? slot_fresh : slot_none;
        (*r)->made = NULL;
    }
    return &(*r)->at[ci % SLOT_REGION][cj % SLOT_REGION];
}

/* Whether a chunk is all air without a column of its own: never made in a
 * place that is not seeded, nothing held, nothing on the disk, nothing in
 * its journal. */
static int slot_air(const Slot* s) { return !s->column && !s->packed && !s->disk.size && !s->fresh && !s->journal; }

/* Reads a piece of the world's save into [to] (room for [most]): save.c.
 * Returns 0 unless it is there and its bytes are the ones written. */
static int disk_read(const Piece* p, uint8_t* to, size_t most);

/* The bytes a chunk waits as, when it is not in memory: put away, or else
 * on the disk (read into a buffer of this function's that lasts until the
 * next call). NULL: none (never made, or the disk would not give them). */
static const uint8_t* slot_bytes(const Slot* s, uint32_t* size) {
    static uint8_t* read;
    if (s->packed) {
        *size = s->packed_size;
        return s->packed;
    }
    *size = 0;
    if (!s->disk.size) return NULL;
    if (!read && !(read = malloc(COLUMN_ENCODED_MAX))) return NULL;
    if (!disk_read(&s->disk, read, COLUMN_ENCODED_MAX)) {
        printf("blocks: a chunk could not be read back from the save (%u bytes at %u)\n", (unsigned)s->disk.size, (unsigned)s->disk.at);
        return NULL;
    }
    *size = s->disk.size;
    return read;
}

/* Region k of d's table (NULL: none), and the first chunk of it. */
static SlotRegion* slot_region(const Dim* d, int k, int* ci0, int* cj0) {
    *ci0 = k / (d->regions_side ? d->regions_side : 1) * SLOT_REGION;
    *cj0 = k % (d->regions_side ? d->regions_side : 1) * SLOT_REGION;
    return k < d->regions_side * d->regions_side ? d->regions[k] : NULL;
}
/* On the other side: all mist. */
#define away (this_dim->kind == DIM_OTHER)
/* In the world itself: what is only the world's (its survivors, the day's
 * pickups, what lies where blocks broke) is nowhere else. */
#define at_home (here_i == 0)

static void column_from_seed(int side, int ci, int cj, Column* out);

/* ---- The journal of a column (above, Journal) --------------------------- */

/* The entry of journal j (NULL: none) for cell lx, y, lz, or NULL. */
static JournalEntry* journal_find(const Journal* j, int lx, int y, int lz) {
    if (!j) return NULL;
    uint8_t xz = (uint8_t)(lx * CHUNK + lz);
    for (int k = 0; k < j->count; k++)
        if (j->at[k].xz == xz && j->at[k].y == y) return (JournalEntry*)&j->at[k];
    return NULL;
}

/* Whether any entry of j gives its block a form. */
static int journal_has_forms(const Journal* j) {
    for (int k = 0; j && k < j->count; k++)
        if (j->at[k].form) return 1;
    return 0;
}

/* Lays journal j over a column's cells and, when not NULL, its forms. */
static void journal_lay(const Journal* j, Column* cells, Column* forms) {
    for (int k = 0; j && k < j->count; k++) {
        const JournalEntry* e = &j->at[k];
        if (e->y >= cells->sections * SECTION) continue;
        column_set(cells, e->xz / CHUNK, e->y, e->xz % CHUNK, e->block);
        if (forms) column_set(forms, e->xz / CHUNK, e->y, e->xz % CHUNK, e->form);
    }
}

/* Lets go of slot s's journal. */
static void journal_drop(Slot* s) {
    if (!s->journal) return;
    journal_total -= s->journal->count;
    free(s->journal);
    s->journal = NULL;
}

/* Writes block b of [form] at cell lx, y, lz of chunk ci, cj of d into its
 * journal: over the cell's entry, or as a new one. Returns 0, leaving it
 * as it was, when the journal is full (JOURNAL_COLUMN_MOST) or memory ran
 * out. */
static int journal_note(Dim* d, int ci, int cj, int lx, int y, int lz, int b, int form) {
    Slot* s = slot_for(d, ci, cj);
    if (s == &slot_lost) return 0;
    JournalEntry* e = journal_find(s->journal, lx, y, lz);
    if (!e) {
        Journal* j = s->journal;
        int count = j ? j->count : 0;
        if (count >= JOURNAL_COLUMN_MOST) return 0;
        if (!j || count == j->most) {
            int most = j ? j->most * 2 : 8;
            most = most > JOURNAL_COLUMN_MOST ? JOURNAL_COLUMN_MOST : most;
            Journal* more = realloc(j, sizeof *more + (size_t)most * sizeof(JournalEntry));
            if (!more) return 0;
            if (!j) more->count = 0;
            more->most = (uint16_t)most;
            s->journal = j = more;
        }
        e = &j->at[j->count++];
        journal_total++;
        *e = (JournalEntry){(uint8_t)(lx * CHUNK + lz), 0, (uint16_t)y, 0, 0};
    }
    e->block = (uint8_t)b;
    e->form = (uint8_t)form;
    return 1;
}

/* How many of column c's blocks give light. */
static int column_lights(const Column* c) {
    int n = 0;
    for (int k = 0; k < c->sections; k++) {
        if (!c->part[k]) {
            n += gives_light(c->fill[k]) ? SECTION_CELLS : 0;
            continue;
        }
        for (size_t i = 0; i < SECTION_CELLS; i++) n += gives_light(c->part[k][i]);
    }
    return n;
}

/* A column of d comes into memory: from where it was put away, from the
 * seed if nobody had been near it, or all air. Out of memory, what is
 * written to it is lost. */
static Column* column_wake(Dim* d, int ci, int cj) {
    static Column lost, forms;
    static CarvingsAll carvings_all;
    Carvings* carvings = &carvings_all.c;
    int sections = d->height / SECTION;
    int outside = (unsigned)ci >= (unsigned)d->chunks || (unsigned)cj >= (unsigned)d->chunks;
    Column* c = outside ? NULL : column_new(sections); /* outside the place, nothing is held: air, written nowhere */
    const Slot* had = slot_seen(d, ci, cj);
    uint32_t was_size = 0;
    const uint8_t* was = had->packed || had->disk.size ? slot_bytes(had, &was_size) : NULL;
    if (!c) {
        column_reset(&lost, sections, AIR);
        if (!was && had->fresh) column_from_seed(d->chunks, ci, cj, &lost);
        return &lost; /* (its journal stays for when there is memory) */
    }
    if (had->packed || had->disk.size) { /* put away, or on the disk */
        int has_forms = 0;
        if (!was || !decode_column_all(was, was_size, c, &forms, &has_forms, carvings) || c->sections != sections) {
            column_reset(c, sections, AIR);
            has_forms = 0;
            carvings->count = 0;
        }
        if (has_forms && (slot_for(d, ci, cj)->forms = column_new(sections)) && !column_copy(slot_seen(d, ci, cj)->forms, &forms)) {
            column_free(slot_seen(d, ci, cj)->forms);
            slot_for(d, ci, cj)->forms = NULL;
        }
        if (carvings->count) slot_for(d, ci, cj)->carvings = carvings_copy(carvings); /* (out of memory: none, as below) */
        if (slot_seen(d, ci, cj)->forms && !slot_seen(d, ci, cj)->carvings) /* out of memory: the carved blocks stay whole */
            for (int x = 0; x < CHUNK; x++)
                for (int y = 0; y < d->height; y++)
                    for (int z = 0; z < CHUNK; z++)
                        if (form_carved(column_get(slot_seen(d, ci, cj)->forms, x, y, z))) column_set(slot_seen(d, ci, cj)->forms, x, y, z, 0);
        free(slot_seen(d, ci, cj)->packed);
        slot_for(d, ci, cj)->packed = NULL;
        d->woken++;
    } else if (slot_seen(d, ci, cj)->fresh) {
        column_from_seed(d->chunks, ci, cj, c);
        d->grown++;
        /* What gives light in it (a building's lit windows, the pedra-lume in a
         * cave's wall) counts from now, whenever the column is made: before,
         * only a count of the whole place saw it (light.c, count_lamps). */
        uint32_t n = slot_seen(d, ci, cj)->lamps + column_lights(c);
        slot_for(d, ci, cj)->lamps = (uint16_t)(n > 65535 ? 65535 : n);
    }
    Slot* s = slot_for(d, ci, cj);
    if (s->journal) { /* the blocks put while it waited, as if put then */
        if (journal_has_forms(s->journal) && !s->forms) s->forms = column_new(sections); /* (out of memory: cubes) */
        journal_lay(s->journal, c, s->forms);
        journal_drop(s);
        s->dirty = 2;
        s->news = 1;
    }
    s->fresh = 0;
    s->column = c;
    return c;
}

/* The column of chunk ci, cj of the place the rules act in. */
static Column* world_column(int ci, int cj) {
    Column* c = slot_seen(this_dim, ci, cj)->column;
    return c ? c : column_wake(this_dim, ci, cj);
}

static int block_at(int x, int y, int z) {
    if (y < 0) return STONE;
    if (x < 0 || z < 0 || x >= WX || z >= WZ || y >= WY) return AIR;
    const Column* c = slot_seen(this_dim, x / CHUNK, z / CHUNK)->column;
    if (!c) {
        if (slot_air(slot_seen(this_dim, x / CHUNK, z / CHUNK))) return AIR;
        c = column_wake(this_dim, x / CHUNK, z / CHUNK);
    }
    return column_get(c, x % CHUNK, y, z % CHUNK);
}

/* The form of the block at x, y, z (0, a cube turned the usual way,
 * outside the place and wherever no form was given). */
static int form_at(int x, int y, int z) {
    if (x < 0 || z < 0 || y < 0 || x >= WX || z >= WZ || y >= WY) return 0;
    int ci = x / CHUNK, cj = z / CHUNK;
    if (!slot_seen(this_dim, ci, cj)->column) {
        if (!slot_seen(this_dim, ci, cj)->packed && !slot_seen(this_dim, ci, cj)->disk.size) return 0; /* never made, or all air: all cubes */
        world_column(ci, cj);
    }
    const Column* forms = slot_seen(this_dim, ci, cj)->forms;
    return forms ? column_get(forms, x % CHUNK, y, z % CHUNK) : 0;
}

/* Writes a block's form and nothing else (no news for the screen or the
 * network): for making or loading a world, as world_put. A form this game
 * does not know, or a carved one (carving_put makes those), is written as
 * 0. */
static void form_put(int x, int y, int z, int form) {
    if (x < 0 || z < 0 || y < 0 || x >= WX || z >= WZ || y >= WY) return;
    int ci = x / CHUNK, cj = z / CHUNK;
    if (!form_known(form)) form = 0;
    world_column(ci, cj);
    Column* forms = slot_seen(this_dim, ci, cj)->forms;
    if (!forms) {
        if (!form) return;
        forms = slot_for(this_dim, ci, cj)->forms = column_new(WY / SECTION);
        if (!forms) return; /* out of memory: it stays a cube */
    }
    column_set(forms, x % CHUNK, y, z % CHUNK, form);
}

/* Whether the block at x, y, z fills its cell and hides what is behind
 * it: an opaque block that is a whole cube. */
static int is_opaque(int b);
static int cell_opaque(int x, int y, int z) {
    int b = block_at(x, y, z), f = form_at(x, y, z);
    return is_opaque(b) && FORM_SHAPE(f) == SHAPE_CUBE && !form_carved(f);
}

/* Writes a block and nothing else (no light, no news for the screen or the
 * network): for making or loading a world. Outside it, nothing happens. */
static void world_put(int x, int y, int z, int b) {
    if (x < 0 || z < 0 || y < 0 || x >= WX || z >= WZ || y >= WY) return;
    int ci = x / CHUNK, cj = z / CHUNK;
    Column* c = world_column(ci, cj);
    Column* forms = slot_seen(this_dim, ci, cj)->forms;
    if (column_get(c, x % CHUNK, y, z % CHUNK) == b) return;
    if (forms) column_set(forms, x % CHUNK, y, z % CHUNK, 0); /* a form belongs to the block it was given to */
    column_set(c, x % CHUNK, y, z % CHUNK, b);
}

/* Column ci, cj of d as it is, for whoever only looks (a sum of the whole
 * world): one that is put away or was never made stays so, and is read
 * into a column of this function's that lasts until the next call. */
static const Column* column_peek(const Dim* d, int ci, int cj) {
    static Column seen;
    if (slot_seen(d, ci, cj)->column) return slot_seen(d, ci, cj)->column;
    column_reset(&seen, d->height / SECTION, AIR);
    uint32_t size = 0;
    const uint8_t* bytes = slot_bytes(slot_seen(d, ci, cj), &size);
    if (bytes) {
        if (!decode_column(bytes, size, &seen)) column_reset(&seen, d->height / SECTION, AIR);
    } else if (slot_seen(d, ci, cj)->fresh) {
        column_from_seed(d->chunks, ci, cj, &seen);
    }
    journal_lay(slot_seen(d, ci, cj)->journal, &seen, NULL);
    return &seen;
}

/* The forms of column ci, cj of d as they are, for whoever only looks:
 * NULL when every one is 0; read from where the column waits into a
 * column of this function's that lasts until the next call. */
static const Column* forms_peek(const Dim* d, int ci, int cj) {
    static Column cells, seen;
    if (slot_seen(d, ci, cj)->column) return slot_seen(d, ci, cj)->forms;
    int has = 0;
    uint32_t size = 0;
    const uint8_t* bytes = slot_bytes(slot_seen(d, ci, cj), &size);
    const Journal* j = slot_seen(d, ci, cj)->journal;
    if (!bytes || !decode_column_forms(bytes, size, &cells, &seen, &has)) has = 0;
    if (!j) return has ? &seen : NULL;
    if (!has) { /* only the journal's */
        if (!journal_has_forms(j)) return NULL;
        column_reset(&seen, d->height / SECTION, 0);
    }
    column_reset(&cells, d->height / SECTION, AIR); /* (only its forms are laid) */
    journal_lay(j, &cells, &seen);
    return &seen;
}

/* The carvings of column ci, cj of d as they are, for whoever only looks:
 * NULL when it has none; read as forms_peek reads, into a table of this
 * function's that lasts until the next call. */
static const Carvings* carvings_peek(const Dim* d, int ci, int cj) {
    static Column cells, forms;
    static CarvingsAll seen_all;
    Carvings* seen = &seen_all.c;
    if (slot_seen(d, ci, cj)->column) return slot_seen(d, ci, cj)->carvings;
    int has = 0;
    uint32_t size = 0;
    const uint8_t* bytes = slot_bytes(slot_seen(d, ci, cj), &size);
    if (!bytes || !decode_column_all(bytes, size, &cells, &forms, &has, seen)) return NULL;
    return seen->count ? seen : NULL;
}

/* Whether the block at x, y, z is carved: then its resolution into *res
 * and, when bits is not NULL, its cubes into bits (carving_size(*res)). */
static int carving_at(int x, int y, int z, int* res, uint8_t* bits) {
    int f = form_at(x, y, z);
    if (!form_carved(f)) return 0;
    const Carvings* cv = slot_seen(this_dim, x / CHUNK, z / CHUNK)->carvings;
    if (!cv || CARVING_OF(f) >= cv->count) return 0;
    *res = cv->res[CARVING_OF(f)];
    if (bits) memcpy(bits, cv->bits + cv->at[CARVING_OF(f)], carving_size(*res));
    return 1;
}

/* Lets go of the carvings of column ci, cj of d (in memory) that none of
 * its blocks is any more, keeping those that are in order. */
static void carvings_tidy(Dim* d, int ci, int cj) {
    static CarvingsAll kept_all;
    Carvings* kept = &kept_all.c;
    Carvings* cv = slot_seen(d, ci, cj)->carvings;
    Column* forms = slot_seen(d, ci, cj)->forms;
    int used[CARVINGS_MOST] = {0}, now[CARVINGS_MOST];
    if (!cv) return;
    /* A section all of one form has it in fill: one cell stands for all. */
    #define TIDY_CELLS(k) (forms->part[k] ? SECTION_CELLS : 1)
    #define TIDY_CELL(k, i) (forms->part[k] ? &forms->part[k][i] : &forms->fill[k])
    for (int k = 0; forms && k < forms->sections; k++)
        for (size_t i = 0; i < TIDY_CELLS(k); i++) {
            int f = *TIDY_CELL(k, i);
            if (form_carved(f) && CARVING_OF(f) < cv->count) used[CARVING_OF(f)] = 1;
        }
    kept->count = kept->used = 0;
    kept->room = CARVING_BYTES_MOST;
    for (int k = 0; k < cv->count; k++) now[k] = used[k] ? carvings_add(kept, cv->res[k], cv->bits + cv->at[k]) : -1;
    for (int k = 0; forms && k < forms->sections; k++)
        for (size_t i = 0; i < TIDY_CELLS(k); i++) {
            uint8_t* f = TIDY_CELL(k, i);
            if (form_carved(*f)) *f = CARVING_OF(*f) < cv->count && now[CARVING_OF(*f)] >= 0 ? (uint8_t)(FORM_CARVED | now[CARVING_OF(*f)]) : 0;
        }
    #undef TIDY_CELLS
    #undef TIDY_CELL
    int room = cv->room; /* what is kept is never more than was: it fits the column's room */
    memcpy(cv, kept, CARVINGS_HEAD);
    cv->room = room;
    memcpy(cv->bits, kept->bits, (size_t)kept->used);
}

/* Carves the block at x, y, z into the cubes [bits] of resolution [res]
 * (carving_size(res) bytes), and nothing else (no news for the screen or
 * the network), as form_put. Every cube there: a whole cube again (form 0).
 * Returns 0, leaving it as it was, when no cube is there (that is breaking
 * it, not carving), [res] is not one carvings have, it is outside the
 * place, or its column has no room for another carving. */
static int carving_put(int x, int y, int z, int res, const uint8_t* bits) {
    size_t size = carving_size(res), filled = 0;
    if (!size || x < 0 || z < 0 || y < 0 || x >= WX || z >= WZ || y >= WY) return 0;
    for (size_t k = 0; k < size; k++) filled += bits[k] != 0;
    if (!filled) return 0;
    int all = 1;
    for (size_t k = 0; k < size && all; k++) all = bits[k] == 0xFF;
    int ci = x / CHUNK, cj = z / CHUNK;
    world_column(ci, cj);
    if (all) {
        if (slot_seen(this_dim, ci, cj)->forms) column_set(slot_seen(this_dim, ci, cj)->forms, x % CHUNK, y, z % CHUNK, 0);
        return 1;
    }
    Carvings** cv = &slot_for(this_dim, ci, cj)->carvings;
    if (!*cv && !(*cv = carvings_new((int)size))) return 0;
    if (!slot_seen(this_dim, ci, cj)->forms && !(slot_for(this_dim, ci, cj)->forms = column_new(WY / SECTION))) return 0;
    int k = carvings_add(*cv, res, bits); /* the same carving as one it has: no more room */
    if (k < 0 && carvings_grow(cv, size)) k = carvings_add(*cv, res, bits);
    if (k < 0) { /* full: room from those no block uses any more */
        carvings_tidy(this_dim, ci, cj);
        carvings_grow(cv, size); /* (when it could not grow past the most before) */
        k = carvings_add(*cv, res, bits);
    }
    if (k < 0) return 0;
    return column_set(slot_seen(this_dim, ci, cj)->forms, x % CHUNK, y, z % CHUNK, FORM_CARVED | k);
}

/* ---- A cell as little cubes --------------------------------------------- */

/* Any cell seen as CARVE_RES x CARVE_RES x CARVE_RES little cubes, one bit
 * each, as a carving's are (CUBES_BYTES bytes: byte i * 8 + j holds the
 * row of cubes at x = i, y = j, bit k the one at z = k): what the chisel
 * takes from, draws and stands on. */
#define CUBES_BYTES (CARVE_RES * CARVE_RES)
#define CUBE_AT(cubes, i, j, k) (((cubes)[(i) * CARVE_RES + (j)] >> (k)) & 1)

/* The cubes of a block of [form] that is not carved: a whole cube all of
 * them, a shape those whose middle it holds (form_span). */
static const uint8_t* form_cubes(int form) {
    static uint8_t cubes[256][CUBES_BYTES];
    static uint8_t made[256];
    form &= 255;
    if (!made[form]) {
        for (int i = 0; i < CARVE_RES; i++)
            for (int k = 0; k < CARVE_RES; k++) {
                float lx = (i + 0.5f) / CARVE_RES, lz = (k + 0.5f) / CARVE_RES, lo = 0, hi = 0;
                int any = form_span(form, lx, lz, lx, lz, &lo, &hi);
                for (int j = 0; j < CARVE_RES; j++) {
                    float ly = (j + 0.5f) / CARVE_RES;
                    if (any && ly >= lo && ly <= hi) cubes[form][i * CARVE_RES + j] |= (uint8_t)(1u << k);
                }
            }
        made[form] = 1;
    }
    return cubes[form];
}

/* The cubes of the cell x, y, z into out (CUBES_BYTES): none for air, a
 * carving's (one of 16 x 16 x 16 as eight times fewer, each there when any
 * of its eight is), a shape's or a whole cube's. Returns whether any is
 * there. */
static int cell_cubes(int x, int y, int z, uint8_t* out) {
    static uint8_t fine[CARVING_BYTES_MOST];
    int res = 0, any = 0;
    if (block_at(x, y, z) == AIR) {
        memset(out, 0, CUBES_BYTES);
        return 0;
    }
    if (carving_at(x, y, z, &res, fine)) {
        if (res == CARVE_RES) {
            memcpy(out, fine, CUBES_BYTES);
        } else { /* res is twice CARVE_RES */
            memset(out, 0, CUBES_BYTES);
            for (int i = 0; i < res; i++)
                for (int j = 0; j < res; j++)
                    for (int k = 0; k < res; k++)
                        if ((fine[(i * res + j) * res / 8 + k / 8] >> (k % 8)) & 1) out[i / 2 * CARVE_RES + j / 2] |= (uint8_t)(1u << (k / 2));
        }
    } else {
        memcpy(out, form_cubes(form_at(x, y, z)), CUBES_BYTES);
    }
    for (int b = 0; b < CUBES_BYTES; b++) any |= out[b];
    return any != 0;
}

/* Any cell as res x res x res little cubes (8 or 16), its bits as a
 * carving's are (bit (i * res + j) * res + k: CUBES_BYTES of them at 8, as
 * cell_cubes gives them; carving_size(16) at 16, a cube of 8 being two of
 * 16 each way). Returns whether any is there. For whoever cuts finer than
 * what cell_cubes shows (the chisel at 16). */
static int cell_bits(int x, int y, int z, int res, uint8_t* out) {
    static uint8_t cubes[CUBES_BYTES];
    int r = 0;
    if (res != 16) return cell_cubes(x, y, z, out);
    if (block_at(x, y, z) != AIR && carving_at(x, y, z, &r, out) && r == 16) return 1;
    int any = cell_cubes(x, y, z, cubes);
    memset(out, 0, carving_size(16));
    for (int i = 0; i < 16; i++)
        for (int j = 0; j < 16; j++)
            for (int k = 0; k < 16; k++)
                if (CUBE_AT(cubes, i / 2, j / 2, k / 2)) {
                    size_t b = ((size_t)i * 16 + j) * 16 + k;
                    out[b >> 3] |= (uint8_t)(1u << (b & 7));
                }
    return any;
}

/* Which of the cell x, y, z's faces its block covers, as form_face_mask
 * says it (4 x 4 bits, each a quarter of the face): for a carved block,
 * each quarter whose four little cubes at that side are all there. */
static unsigned cell_face_mask(int x, int y, int z, int face) {
    int f = form_at(x, y, z);
    if (!form_carved(f)) return form_face_mask(f, face);
    uint8_t cubes[CUBES_BYTES];
    cell_cubes(x, y, z, cubes);
    unsigned m = 0;
    for (int a = 0; a < 4; a++)
        for (int b = 0; b < 4; b++) {
            int all = 1;
            for (int da = 0; da < 2 && all; da++)
                for (int db = 0; db < 2 && all; db++) {
                    int p = a * 2 + da, q = b * 2 + db, i, j, k;
                    switch (face) { /* a and b as form_face_mask has them */
                    case 0: i = CARVE_RES - 1; j = p; k = q; break;
                    case 1: i = 0; j = p; k = q; break;
                    case 2: i = q; j = CARVE_RES - 1; k = p; break;
                    case 3: i = q; j = 0; k = p; break;
                    case 4: i = q; j = p; k = CARVE_RES - 1; break;
                    default: i = q; j = p; k = 0; break;
                    }
                    all = CUBE_AT(cubes, i, j, k);
                }
            if (all) m |= 1u << (a * 4 + b);
        }
    return m;
}

/* How high the block at x, y, z is solid over the floor of its cell from
 * lx0, lz0 to lx1, lz1, as form_span: for a carved block, from the lowest
 * of its little cubes over that floor to the highest (what is between, a
 * tunnel through it, is not walked through). Returns 0 when nothing of it
 * is there. */
static int cell_span(int x, int y, int z, float lx0, float lz0, float lx1, float lz1, float* lo, float* hi) {
    int f = form_at(x, y, z);
    if (!form_carved(f)) return form_span(f, lx0, lz0, lx1, lz1, lo, hi);
    uint8_t cubes[CUBES_BYTES];
    cell_cubes(x, y, z, cubes);
    int i0 = (int)floorf(lx0 * CARVE_RES), i1 = (int)ceilf(lx1 * CARVE_RES) - 1;
    int k0 = (int)floorf(lz0 * CARVE_RES), k1 = (int)ceilf(lz1 * CARVE_RES) - 1;
    if (i1 < i0) i1 = i0;
    if (k1 < k0) k1 = k0;
    int low = CARVE_RES, high = -1;
    for (int i = i0 < 0 ? 0 : i0; i <= i1 && i < CARVE_RES; i++)
        for (int k = k0 < 0 ? 0 : k0; k <= k1 && k < CARVE_RES; k++)
            for (int j = 0; j < CARVE_RES; j++)
                if (CUBE_AT(cubes, i, j, k)) {
                    if (j < low) low = j;
                    if (j > high) high = j;
                }
    if (high < 0) return 0;
    *lo = (float)low / CARVE_RES;
    *hi = (float)(high + 1) / CARVE_RES;
    return 1;
}

/* Column ci, cj of d encoded, without bringing it into memory when it is
 * put away: the bytes are d's own then, else they are written to buf
 * (COLUMN_ENCODED_MAX bytes). Without its journal: the save keeps that
 * beside it, and whoever sends it brings it into memory first. */
static const uint8_t* column_encoded(const Dim* d, int ci, int cj, uint8_t* buf, size_t* size) {
    const Slot* s = slot_seen(d, ci, cj);
    uint32_t waits = 0;
    const uint8_t* bytes = s->column || (!s->packed && !s->disk.size) ? NULL : slot_bytes(s, &waits);
    if (bytes) { /* as it waits, put away or on the disk */
        *size = waits;
        return bytes;
    }
    *size = encode_column(column_peek(d, ci, cj), slot_seen(d, ci, cj)->column ? slot_seen(d, ci, cj)->forms : NULL, slot_seen(d, ci, cj)->column ? slot_seen(d, ci, cj)->carvings : NULL, buf);
    return buf;
}

/* The same, but its carvings as cubes, never pieces' numbers: for another
 * player, who has no dictionary of this world's, and for a save of a
 * version before 37. A column that waits as pieces is read and written
 * again; one without carvings goes as it waits. */
static const uint8_t* column_encoded_whole(const Dim* d, int ci, int cj, uint8_t* buf, size_t* size) {
    static Column cells, forms;
    static CarvingsAll carvings_all;
    Carvings* carvings = &carvings_all.c;
    const Slot* s = slot_seen(d, ci, cj);
    int was = carvings_whole, has = 0;
    carvings_whole = 1;
    const uint8_t* bytes = column_encoded(d, ci, cj, buf, size);
    if (!s->column && bytes != buf && decode_column_all(bytes, *size, &cells, &forms, &has, carvings) && carvings->count) {
        *size = encode_column(&cells, has ? &forms : NULL, carvings, buf);
        bytes = buf;
    }
    carvings_whole = was;
    return bytes;
}

/* Puts away column ci, cj of d, which is in memory: its blocks and forms
 * as encode_column has them. Returns 0, leaving it as it was, when memory
 * ran out. */
static uint64_t bytes_hash(const void* data, size_t n); /* save.c */
static int column_put_away(Dim* d, int ci, int cj) {
    static uint8_t encoded[COLUMN_ENCODED_MAX];
    Slot* s = slot_for(d, ci, cj);
    size_t size = encode_column(s->column, s->forms, s->carvings, encoded);
    uint8_t* packed = malloc(size);
    if (!packed) return 0;
    memcpy(packed, encoded, size);
    s->packed = packed;
    s->packed_size = (uint32_t)size;
    column_free(slot_seen(d, ci, cj)->column);
    column_free(slot_seen(d, ci, cj)->forms);
    free(slot_seen(d, ci, cj)->carvings);
    slot_for(d, ci, cj)->column = NULL;
    slot_for(d, ci, cj)->forms = NULL;
    slot_for(d, ci, cj)->carvings = NULL;
    return 1;
}

/* Lets column ci, cj of d leave memory altogether when it is put away as
 * the save keeps it (unchanged since): it comes back from the disk when
 * something touches it. Returns whether it left. */
static int column_to_disk(Dim* d, int ci, int cj) {
    Slot* s = slot_for(d, ci, cj);
    if (s->column || !s->packed || !s->disk.size || s->disk.size != s->packed_size || s->disk.hash != bytes_hash(s->packed, s->packed_size))
        return 0;
    s->lights = (uint16_t)column_bytes_lights(s->packed, s->packed_size);
    free(s->packed);
    s->packed = NULL;
    s->packed_size = 0;
    return 1;
}

/* Lets go of what slot s holds of a column (in memory, put away, its forms
 * and carvings). */
static void slot_let_go(Slot* s) {
    journal_drop(s);
    column_free(s->column);
    free(s->packed);
    column_free(s->forms);
    free(s->carvings);
    s->column = NULL;
    s->packed = NULL;
    s->packed_size = 0;
    s->forms = NULL;
    s->carvings = NULL;
    s->disk = (Piece){0, 0, 0};
    s->lights = 0;
}

/* Every slot d holds, inside its side or left outside it by a side that
 * shrank: i, j and s name each in turn. */
#define FOR_SLOTS(d, i, j, s)                                                                        \
    for (int k_ = 0; k_ < (d)->regions_side * (d)->regions_side; k_++)                               \
        for (int i0_, j0_, n_ = slot_region((d), k_, &i0_, &j0_) ? SLOT_REGION * SLOT_REGION : 0, m_ = 0; m_ < n_; m_++) \
            for (int i = i0_ + m_ / SLOT_REGION, j = j0_ + m_ % SLOT_REGION, once_ = 1; once_; once_ = 0) \
                for (Slot* s = &(d)->regions[k_]->at[m_ / SLOT_REGION][m_ % SLOT_REGION]; s; s = NULL)

/* Puts away every column of d that is in memory. Returns 0 when memory ran
 * out on the way (what was not put away stays as it was). */
static int dim_pack(Dim* d) {
    int ok = 1;
    FOR_SLOTS(d, ci, cj, s) {
        if (!s->column) continue;
        if (ci >= d->chunks || cj >= d->chunks) { /* outside the place: nothing to keep */
            column_free(s->column);
            column_free(s->forms);
            free(s->carvings);
            s->column = NULL;
            s->forms = NULL;
            s->carvings = NULL;
            continue;
        }
        ok = column_put_away(d, ci, cj) && ok;
    }
    return ok;
}

/* Lets go of all of d's blocks: from now on a chunk nobody touches is all
 * air (what each chunk's marks say for the screen and the network stays).
 * The world's: it is not the world of any save file any more. */
static int world_made;
static void made_clear(void); /* made.c */
static void dim_free_blocks(Dim* d) {
    if (d == &dims[0]) world_made++, made_clear(); /* another world: its pieces made by their steps too */
    FOR_SLOTS(d, ci, cj, s) {
        (void)ci, (void)cj;
        slot_let_go(s);
        s->fresh = 0;
    }
    d->seeded = 0;
}

/* How many of d's columns have been made: all but those still waiting for
 * someone to come near. */
static int dim_columns_made(const Dim* d) {
    int n = 0, held = 0;
    FOR_SLOTS(d, ci, cj, s) {
        if (ci >= d->chunks || cj >= d->chunks) continue;
        held++;
        n += !s->fresh;
    }
    /* A chunk with no slot of its own is the place's default: fresh in a
     * seeded place, made (all air) in any other. */
    return d->seeded ? n : n + d->chunks * d->chunks - held;
}

/* The bytes d's blocks take in memory now. */
static size_t dim_block_bytes(const Dim* d) {
    size_t n = 0;
    FOR_SLOTS(d, ci, cj, s) {
        (void)ci, (void)cj;
        if (s->column) n += column_bytes(s->column);
        if (s->forms) n += column_bytes(s->forms);
        if (s->carvings) n += CARVINGS_HEAD + (size_t)s->carvings->room;
        if (s->packed) n += s->packed_size;
        if (s->journal) n += sizeof(Journal) + s->journal->most * sizeof(JournalEntry);
    }
    return n;
}

/* Every piece of the carvings of the columns in memory, of every place,
 * in the world's dictionary: before a save writes the dictionary, as the
 * columns it writes after it name their pieces there. */
static void pieces_note_open(void) {
    for (int k = 0; k < MAX_DIMS; k++) {
        Dim* d = &dims[k];
        if (!d->used) continue;
        FOR_SLOTS(d, ci, cj, s) {
            (void)ci, (void)cj;
            const Carvings* cv = s->column ? s->carvings : NULL;
            for (int c = 0; cv && c < cv->count; c++) {
                int res = cv->res[c], side = res / PIECE_SIDE;
                for (int pi = 0; pi < side; pi++)
                    for (int pj = 0; pj < side; pj++)
                        for (int pk = 0; pk < side; pk++) (void)piece_of(&world_pieces, piece_cut(cv->bits + cv->at[c], res, pi, pj, pk));
            }
        }
    }
}

static int has_front(int b) { return b == KILN || b == CHEST || b == LAB_BENCH || b == LAB_BENCH_ON || b == PORTAL || b == SIGN; }

/* The face a block's front is on: its form's direction. */
static int facing_at(int x, int y, int z) { return dir_face[FORM_DIR(form_at(x, y, z))]; }

/* Turns the block at x, y, z toward [face] (a side, 0, 1, 4 or 5; up or
 * down leave it facing +z), keeping its shape. Nothing else: the one who
 * places the block marks it (set_block). */
static void set_facing(int x, int y, int z, int face) {
    int f = form_at(x, y, z);
    if (form_carved(f)) return; /* a carving has no turn */
    form_put(x, y, z, (f & ~(3 << 3)) | face_dir(face) << 3);
}

/* The side that faces someone looking along [yaw]: the one turned back at them. */
static int face_toward(float yaw) {
    float dx = sinf(yaw), dz = -cosf(yaw);
    if (fabsf(dx) > fabsf(dz)) return dx > 0 ? 1 : 0;
    return dz > 0 ? 5 : 4;
}

/* The face whose texture a block shows on [face]: a turned block shows its
 * front there, and a plain side where its front would have been. */
static int shown_face(int block, int x, int y, int z, int face) {
    if (!has_front(block) || face == 2 || face == 3) return face;
    int front = facing_at(x, y, z);
    if (front == 4) return face;
    return face == front ? 4 : face == 4 ? front : face;
}

/* Blocks that hide the faces behind them. */
static int is_opaque(int b) {
    if (is_mod_block(b)) return !mod_things[b].transparent;
    return b != AIR && b != WATER && b != LEAVES && b != GLASS && b != CAMPFIRE;
}
static int is_solid(int b) { return is_mod_block(b) ? mod_things[b].solid : b != AIR && b != WATER; }

/* Ground as the world is made of it (and dug back in): what makes a cave's
 * roof. Trees, buildings and what the player makes of other things do not. */
static int is_earth(int b) { return b == GRASS || b == DIRT || b == STONE || b == SAND || b == COAL_STONE || b == LUME; }

/* Whether x, y, z (in blocks) has ground over it in its column: inside a
 * cave, or under a roof of earth. There it is dark by day, no mist comes,
 * the stone is cold, and the night's creatures never go. */
static int under_earth(float x, float y, float z) {
    int bx = (int)floorf(x), bz = (int)floorf(z), by = (int)floorf(y) + 1;
    if (by < 0) return 1; /* under the place: stone */
    if (bx < 0 || bz < 0 || bx >= WX || bz >= WZ || by >= WY) return 0;
    const Column* c = slot_seen(this_dim, bx / CHUNK, bz / CHUNK)->column;
    if (!c) {
        if (slot_air(slot_seen(this_dim, bx / CHUNK, bz / CHUNK))) return 0;
        c = column_wake(this_dim, bx / CHUNK, bz / CHUNK);
    }
    for (; by < WY; by++) {
        int k = by / SECTION;
        if (!c->part[k]) { /* a section all of one block: once for all of it */
            if (is_earth(c->fill[k])) return 1;
            by = k * SECTION + SECTION - 1;
            continue;
        }
        if (is_earth(c->part[k][SECTION_AT(bx % CHUNK, by, bz % CHUNK)])) return 1;
    }
    return 0;
}

/* Where a look down column x, z of the place the rules act in, from [from]
 * and past the air, first finds something: the highest block that is not
 * air, if it is under from, else from; 0 for a column all air. Starting
 * there finds what starting at from would, without reading the air of a
 * high place one cell at a time. */
static int scan_from(int x, int z, int from) {
    if (x < 0 || z < 0 || x >= WX || z >= WZ || from <= 0) return from > 0 ? 0 : from;
    const Column* c = slot_seen(this_dim, x / CHUNK, z / CHUNK)->column;
    if (!c) {
        if (slot_air(slot_seen(this_dim, x / CHUNK, z / CHUNK))) return 0;
        c = column_wake(this_dim, x / CHUNK, z / CHUNK);
    }
    int top = column_top(c, x % CHUNK, z % CHUNK);
    return top < 0 ? 0 : top < from ? top : from;
}
/* Drawn after the opaque world, blended. */
static int is_clear(int b) { return b == WATER || b == GLASS || (is_mod_block(b) && mod_things[b].transparent); }
/* Blocks that give light (lamp light, see chunk_light). */
static int gives_light(int b) { return b == LAMP || b == BEACON_ON || b == CAMPFIRE || b == PORTAL || b == LIT_WINDOW || b == LAMPPOST || b == LUME || (is_mod_block(b) && mod_things[b].light); }

static int texture_for(int block, int face) {
    /* face: 0 +x, 1 -x, 2 +y (top), 3 -y, 4 +z, 5 -z */
    if (is_mod_block(block)) {
        int k = face == 2 ? 0 : face == 3 ? 2 : 1;
        return mod_things[block].layer[k] >= 0 ? mod_things[block].layer[k] : T_STONE;
    }
    switch (block) {
    case GRASS: return face == 2 ? T_GRASS_TOP : face == 3 ? T_DIRT : T_GRASS_SIDE;
    case DIRT: return T_DIRT;
    case STONE: return T_STONE;
    case SAND: return T_SAND;
    case WOOD: return face == 2 || face == 3 ? T_WOOD_TOP : T_WOOD_SIDE;
    case LEAVES: return T_LEAVES;
    case WATER: return T_WATER;
    case STONE_BRICKS: return T_STONE_BRICKS;
    case BRICKS: return T_BRICKS;
    case GLASS: return T_GLASS;
    case ROOF: return face == 3 ? T_PLANKS : T_ROOF;
    case PLASTER: return T_PLASTER;
    case LAMP: return T_LAMP;
    case BEACON_OFF: return face == 2 || face == 3 ? T_STONE_BRICKS : T_BEACON_OFF;
    case BEACON_ON: return face == 2 || face == 3 ? T_STONE_BRICKS : T_BEACON_ON;
    case SHADE: return T_SHADE;
    case KILN: return face == 4 ? T_KILN_FRONT : T_KILN;
    case STOVE: return face == 2 ? T_STOVE_TOP : T_STOVE_SIDE;
    case CHEST: return face == 2 || face == 3 ? T_CHEST_TOP : face == 4 ? T_CHEST_FRONT : T_CHEST_SIDE;
    case LAB_BENCH: return face == 2 ? T_BENCH_TOP : face == 3 ? T_STONE : face == 4 ? T_BENCH_FRONT : T_BENCH_SIDE;
    case WORKBENCH: return face == 2 ? T_WORKBENCH_TOP : face == 3 ? T_PLANKS : T_WORKBENCH_SIDE;
    case PORTAL: return face == 4 ? T_PORTAL_FRONT : T_PORTAL_SIDE;
    case CONCRETE: return T_CONCRETE;
    case METAL: return T_METAL;
    case COT: return face == 2 ? T_COT_TOP : T_COT_SIDE;
    case SIGN: return face == 4 ? T_SIGN : T_METAL;
    case LIT_WINDOW: return T_LIT_WINDOW;
    case LAMPPOST: return face == 2 || face == 3 ? T_METAL : T_LAMPPOST;
    case SHARD_PILE: return T_SHARDS;
    case COAL_STONE: return T_COAL_STONE;
    case LUME: return T_LUME;
    case LAB_BENCH_ON: return face == 2 ? T_BENCH_TOP : face == 3 ? T_STONE : face == 4 ? T_BENCH_FRONT_ON : T_BENCH_SIDE;
    default: return T_PLANKS;
    }
}

/* ---- The world from its seed ------------------------------------------ */

/* The terrain is a function of the seed and the place alone, so a column
 * can be made by itself, when someone first comes near, and comes out as
 * it would have with the whole world made at once (a test holds the two
 * together). What is built on the terrain (beacons, ruins, the villages)
 * is written when the world starts, which makes only the columns it
 * stands on. A save keeps every column that was made, so the terrain may
 * change in a later version without changing what anyone has seen. */

/* Which terrain the world's seed makes (the save keeps it, SaveRoot.terrain,
 * so that a world goes on being made the way it began): TERRAIN_FIRST, the
 * hills of the first worlds, 48 high with the sea at 15; or
 * TERRAIN_GEOGRAPHY, the free geography. */
#define TERRAIN_FIRST 1
#define TERRAIN_GEOGRAPHY 2
#define SEA_GEOGRAPHY 128
#define WY_GEOGRAPHY 384
static int world_terrain = TERRAIN_FIRST;

/* ---- The free geography ---------------------------------------------------- */

/* Continents and the sea, ranges of mountains with ridges and valleys worn
 * smooth, rivers that run in their valleys and reach the sea at the coast,
 * lakes in the low land. All of it from the
 * seed and the place alone, in whole numbers only: every machine makes the
 * same ground (a phone that goes on making a world a PC began, too). The
 * start, at the middle of the world, is always on land. */

/* Value noise in whole numbers: 0 to 65535 at x, z, [scale] blocks a cell. */
static int32_t fade16(int32_t t) { /* 0 to 65536: smooth at both ends */
    int64_t t2 = (int64_t)t * t >> 16;
    return (int32_t)(t2 * (3 * 65536 - 2 * (int64_t)t) >> 16);
}
static int64_t floor_div(int64_t a, int64_t b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }
static int32_t inoise(int x, int z, int scale, int seed) {
    int64_t fx = floor_div((int64_t)x * 65536, scale), fz = floor_div((int64_t)z * 65536, scale);
    int64_t xi = floor_div(fx, 65536), zi = floor_div(fz, 65536);
    int32_t u = fade16((int32_t)(fx - xi * 65536)), v = fade16((int32_t)(fz - zi * 65536));
    int32_t a = (int32_t)(hash3((int)xi, seed, (int)zi) & 0xffff), b = (int32_t)(hash3((int)xi + 1, seed, (int)zi) & 0xffff);
    int32_t c = (int32_t)(hash3((int)xi, seed, (int)zi + 1) & 0xffff), d = (int32_t)(hash3((int)xi + 1, seed, (int)zi + 1) & 0xffff);
    int32_t ab = a + (int32_t)((int64_t)(b - a) * u >> 16), cd = c + (int32_t)((int64_t)(d - c) * u >> 16);
    return ab + (int32_t)((int64_t)(cd - ab) * v >> 16);
}

/* Gradient noise in whole numbers: about -32768 to 32767 at x, z, [scale]
 * blocks a cell; its ridges and valleys follow no grid, as value noise's do. */
static int32_t gnoise(int x, int z, int scale, int seed) {
    static const int8_t grad[8][2] = {{3, 0}, {-3, 0}, {0, 3}, {0, -3}, {2, 2}, {-2, 2}, {2, -2}, {-2, -2}};
    int64_t fx = floor_div((int64_t)x * 65536, scale), fz = floor_div((int64_t)z * 65536, scale);
    int64_t xi = floor_div(fx, 65536), zi = floor_div(fz, 65536);
    int32_t tx = (int32_t)(fx - xi * 65536), tz = (int32_t)(fz - zi * 65536);
    int32_t dot[4];
    for (int k = 0; k < 4; k++) {
        int cx = k & 1, cz = k >> 1;
        const int8_t* g = grad[hash3((int)xi + cx, seed, (int)zi + cz) & 7];
        dot[k] = (int32_t)((g[0] * (int64_t)(tx - cx * 65536) + g[1] * (int64_t)(tz - cz * 65536)) / 6);
    }
    int32_t u = fade16(tx), v = fade16(tz);
    int32_t ab = dot[0] + (int32_t)((int64_t)(dot[1] - dot[0]) * u >> 16), cd = dot[2] + (int32_t)((int64_t)(dot[3] - dot[2]) * u >> 16);
    int32_t n = ab + (int32_t)((int64_t)(cd - ab) * v >> 16);
    return n < -32768 ? -32768 : n > 32767 ? 32767 : n;
}

/* A ridge of it: 65535 on the line where it is 0, falling off to both sides. */
static int32_t gridge(int x, int z, int scale, int seed) {
    int32_t r = 65535 - 2 * abs(gnoise(x, z, scale, seed)) * 2;
    return r < 0 ? 0 : r;
}

/* [octaves] of it, each twice as fine and half as strong, stretched back to
 * about 0 to 65535 (the sum of several leans to the middle). */
static int32_t ifbm(int x, int z, int scale, int octaves, int seed) {
    int64_t sum = 0, norm = 0, amp = 65536;
    for (int i = 0; i < octaves; i++) {
        sum += (int64_t)inoise(x, z, scale, seed + i * 31) * amp;
        norm += amp;
        amp >>= 1;
        scale = scale > 3 ? scale / 2 : 2;
    }
    int64_t v = 32768 + (sum / norm - 32768) * (octaves > 1 ? 9 : 4) / 4;
    return (int32_t)(v < 0 ? 0 : v > 65535 ? 65535 : v);
}

/* 0 below lo, 65536 above hi, smooth between. */
static int32_t ramp16(int32_t v, int32_t lo, int32_t hi) {
    if (v <= lo) return 0;
    if (v >= hi) return 65536;
    return fade16((int32_t)((int64_t)(v - lo) * 65536 / (hi - lo)));
}

/* What the free geography has at x, z: the ground's height, the water's top
 * over it (-1: none), and the block on top (grass, sand or stone). */
typedef struct {
    int ground, water, top;
} Geo;
#define START_CALM 120
#define START_RANGES 260
static Geo geography_at(int x, int z) {
    const int sea = SEA_GEOGRAPHY, top = dims[0].height - 12, mid = dims[0].chunks * CHUNK / 2;
    /* Land or sea: the land a continent's width across; the heart of the world, round the start, always land. */
    int32_t c = ifbm(x, z, 1100, 4, SEEDED(41));
    double dx = x - mid, dz = z - mid;
    int far = (int)sqrt(dx * dx + dz * dz);
    if (far < 900) c += (900 - far) * 24000 / 900;
    int32_t land = c - 32768; /* over 0: land */
    int ground = land < 0 ? sea + (int)((int64_t)land * 70 / 32768) : sea + 1 + (int)((int64_t)land * 30 / 32768);
    if (land > 0) /* rolling hills, and smaller ones on them */
        ground += (int)(((int64_t)(ifbm(x, z, 150, 3, SEEDED(42)) - 32768) * 22 + (int64_t)gnoise(x, z, 48, SEEDED(54)) * 6) >> 16) *
                  (int)ramp16(land, 0, 4000) / 65536;
    /* The ranges: where a wide noise is high, and only well inland. Ridges of
     * three sizes, the finer only up on the coarser (the valleys between are
     * worn smooth, as rain wears them). */
    /* The land is read a little bent (warped by a wide noise), so that no
     * range or river runs along a straight line. */
    int wx = x + (int)((int64_t)gnoise(x, z, 520, SEEDED(51)) * 140 >> 15), wz = z + (int)((int64_t)gnoise(x, z, 520, SEEDED(52)) * 140 >> 15);
    int32_t range = (int32_t)((int64_t)ramp16(ifbm(wx, wz, 1600, 3, SEEDED(43)), 30000, 46000) * ramp16(land, 3000, 16000) >> 16);
    /* None right at the start: a player begins in the hills, the ranges in
     * sight, rising from START_CALM blocks to their whole height at
     * START_RANGES (the beacons stand where they rise), on a bent ring. */
    double wdx = wx - mid, wdz = wz - mid; /* (read bent, as the ranges are: no ring round the start) */
    range = (int32_t)((int64_t)range * ramp16((int32_t)sqrt(wdx * wdx + wdz * wdz), START_CALM, START_RANGES) >> 16);
    int32_t rock = 0;
    if (range > 0) {
        int32_t r1 = gridge(wx, wz, 420, SEEDED(44)), r2 = gridge(wx, wz, 170, SEEDED(45)), r3 = gridge(wx, wz, 64, SEEDED(46));
        int64_t ridged = ((int64_t)r1 * 6 + ((int64_t)r2 * r1 >> 16) * 3 + ((int64_t)r3 * r1 >> 16)) / 10; /* 0 to 65535 */
        int64_t peak = ridged * ridged >> 16;
        rock = (int32_t)(peak * range >> 16);
        ground += (int)((int64_t)rock * 175 >> 16);
    }
    /* Rivers: along a line where a wide noise is at its middle, in a valley
     * cut down to the water, which climbs a little as the land does and is
     * at the sea's height where the river reaches the coast. */
    int water = ground < sea ? sea : -1;
    int32_t off = abs(ifbm(wx, wz, 760, 3, SEEDED(47)) - 32768);
    const int32_t channel = 300 + (int32_t)(inoise(x, z, 300, SEEDED(53)) / 160), valley = 3600 + range / 16; /* wider and narrower along its way */
    if (land > 0 && off < valley) {
        int surface = sea + 1 + (ground - sea) / 8;
        if (surface > sea + 40) surface = sea + 40;
        int bed = surface - 2 - (int)(hash3(x >> 3, SEEDED(48), z >> 3) % 2);
        int32_t t = ramp16(off, channel, valley);
        int carved = bed + (int)((int64_t)(ground - bed) * t >> 16);
        if (carved < ground) ground = carved;
        if (off < channel * 2 && ground < surface) water = surface;
    }
    /* Lakes: in the low land, where a noise is high, a basin filled to a level
     * that the wide land around it sets (the same all over one lake). */
    int32_t lake = ifbm(x, z, 300, 2, SEEDED(49));
    if (land > 3000 && range < 6000 && lake > 45000 && water < 0) {
        int level = sea + 2 + (int)((int64_t)(ifbm(x, z, 2200, 2, SEEDED(50)) - 16000) * 20 >> 16);
        if (level < sea + 2) level = sea + 2;
        int bed = level - 1 - (int)((int64_t)(lake - 45000) * 10 / (65536 - 45000));
        if (ground <= level + 3) {
            if (ground > bed) ground = bed;
            water = level;
        }
    }
    if (ground > top) ground = top;
    if (ground < 4) ground = 4;
    if (water >= 0 && water <= ground) water = -1;
    Geo g = {ground, water, GRASS};
    if (water >= 0 || ground <= sea + 1) g.top = SAND;      /* under water, and the beaches */
    else if (ground > sea + 115 || rock > 30000) g.top = STONE; /* the high peaks and the bare ridges */
    return g;
}

/* The height of the ground at x, z. */
static int terrain_height(int x, int z) {
    if (world_terrain == TERRAIN_GEOGRAPHY) return geography_at(x, z).ground;
    float hills = fbm(x / 40.0f, z / 40.0f, SEEDED(1));
    float detail = fbm(x / 12.0f, z / 12.0f, SEEDED(9));
    int h = (int)(2 + hills * 34 + detail * 3);
    return h > dims[0].height - 10 ? dims[0].height - 10 : h;
}

/* A tree grows at x, z, where the ground is [ground] high, in a world of
 * [side] chunks: on grass, away from the world's edge (and, in the free
 * geography, from the water and above the trees' line). */
static int tree_grows(int side, int x, int z, int ground) {
    if (!(x >= 2 && z >= 2 && x < side * CHUNK - 2 && z < side * CHUNK - 2 && ground > dims[0].sea + 1 && hash3(x, SEEDED(3), z) % 61 == 0))
        return 0;
    if (world_terrain != TERRAIN_GEOGRAPHY) return 1;
    Geo g = geography_at(x, z);
    return g.top == GRASS && g.water < 0 && ground < dims[0].sea + 100;
}

/* ---- Caves ---------------------------------------------------------------- */

/* Under the ground, from the seed as the rest: each square of CAVE_REGION blocks has one system of tunnels, two
 * or three worms that wind out from a point deep in the stone, two to four
 * blocks wide, with a larger room somewhere along each; they keep at least
 * CAVE_ROOF blocks of ground over them, but one system in four has a worm
 * that climbs out onto the side of a hill. Only columns not yet made get
 * them (a save keeps what was made), and a worm stops at no column: a
 * column made later carves the part of it that runs there. The worms move
 * in whole sixteenths of a block over a table of sixteen directions, so
 * that every machine digs the same caves from the same seed. */
#define CAVE_REGION 32
#define CAVE_ROOF 6
#define CAVE_LONGEST 60
#define CAVE_EXIT 40 /* the most steps a mouth's worm climbs, going out */
#define CAVE_REACH (CAVE_LONGEST + CAVE_EXIT + 4) /* the farthest a system digs from its region */
#define CAVE_POINTS (3 * (CAVE_LONGEST + 1) + CAVE_EXIT)
typedef struct {
    int32_t x, z;  /* sixteenths of a block */
    int16_t y;     /* sixteenths */
    uint8_t r;     /* sixteenths */
    uint8_t mouth; /* going out: it may take the grass, to open on a hill's side */
} CavePoint;
typedef struct {
    int rx, rz, seed, count, made;
    CavePoint p[CAVE_POINTS];
} CaveSystem;

static int terrain_height(int x, int z);

/* The system of region rx, rz (CAVE_REGION blocks a side), from the seed:
 * kept in a cache of 16 x 16 regions, each in the place its region's number
 * gives, so a column (which looks at most 8 x 8 regions round it) and the
 * columns beside it never push each other's out; making one asks the
 * ground's height a few hundred times, the dearest thing in a new column.
 * About 700 KB. */
static const CaveSystem* cave_system(int rx, int rz) {
    static CaveSystem cache[256];
    static const int8_t dirs[16][2] = {{16, 0}, {15, 6}, {11, 11}, {6, 15}, {0, 16}, {-6, 15}, {-11, 11}, {-15, 6},
                                       {-16, 0}, {-15, -6}, {-11, -11}, {-6, -15}, {0, -16}, {6, -15}, {11, -11}, {15, -6}};
    CaveSystem* c = &cache[(rx & 15) | (rz & 15) << 4];
    if (c->made && c->rx == rx && c->rz == rz && c->seed == world_seed) return c;
    c->rx = rx, c->rz = rz, c->seed = world_seed, c->made = 1, c->count = 0;
    uint32_t h = hash3(rx, SEEDED(21), rz);
    int sx = rx * CAVE_REGION + (int)(h % CAVE_REGION), sz = rz * CAVE_REGION + (int)((h >> 8) % CAVE_REGION);
    int ground = terrain_height(sx, sz);
    int y0 = world_terrain == TERRAIN_GEOGRAPHY ? ground - CAVE_ROOF - 1 - (int)((h >> 16) % 40) : 4 + (int)((h >> 16) % 10); /* under the ground, as deep */
    if (y0 > ground - CAVE_ROOF - 1) y0 = ground - CAVE_ROOF - 1;
    if (y0 < 3) return c; /* low ground or the sea: none here */
    int mouth = hash3(rx, SEEDED(22), rz) % 4 == 0, worms = 2 + (int)((h >> 24) % 2);
    for (int w = 0; w < worms; w++) {
        uint32_t wh = hash3(rx * 8 + w, SEEDED(23), rz);
        int dir = (int)(wh % 16), length = 30 + (int)((wh >> 4) % (CAVE_LONGEST - 29)), room = (int)((wh >> 12) % length);
        int32_t x = sx * 16 + 8, y = y0 * 16 + 8, z = sz * 16 + 8, wide = (wh >> 20) % 2 ? 28 : 20; /* 2 to 4 blocks across */
        int last = mouth && w == 0 ? length + CAVE_EXIT : length;
        for (int s = 0; s <= last && c->count < CAVE_POINTS; s++) {
            uint32_t t = hash3(rx * 8 + w, s, SEEDED(24) + rz);
            int out_now = s > length;
            if (out_now) { /* going out: down the slope, to open on the side of the hill */
                int best = dir, low = 1 << 20;
                for (int turn = -2; turn <= 2; turn += 2) {
                    int d = (dir + turn) & 15, g2 = terrain_height((x + dirs[d][0] * 4) >> 4, (z + dirs[d][1] * 4) >> 4);
                    if (g2 < low) low = g2, best = d;
                }
                dir = best;
            } else if (t % 8 == 0) dir = (dir + 1) & 15;
            else if (t % 8 == 1) dir = (dir + 15) & 15;
            int dy = (t >> 4) % 6 == 0 ? -4 : (t >> 4) % 6 == 1 ? 4 : 0;
            x += dirs[dir][0];
            z += dirs[dir][1];
            int g = terrain_height(x >> 4, z >> 4), out = out_now;
            if (out) {
                y += 12; /* climbing out, onto the side of a hill */
                if ((y >> 4) > g + 1) break;
            } else {
                y += dy;
                if (y > (g - CAVE_ROOF) * 16 + 8) y = (g - CAVE_ROOF) * 16 + 8;
                if (y < 3 * 16 + 8) y = 3 * 16 + 8;
            }
            int r = abs(s - room) <= 3 ? 48 : wide; /* a room along the way */
            c->p[c->count++] = (CavePoint){x, z, (int16_t)y, (uint8_t)r, (uint8_t)out};
        }
    }
    return c;
}

/* The caves of the systems near column ci, cj carved out of it (out holds
 * the ground already): stone, dirt and sand become air inside each worm,
 * but not under water (with three blocks of it above, the sea stays out),
 * and the grass on top only where a mouth opens (no tree grows there:
 * mouth_takes). */
#define GEN_AT(x, y, z) out[((size_t)(x) * wy + (y)) * CHUNK + (z)]
static void caves_carve(int ci, int cj, uint8_t* out, int wy) {
    int x0 = ci * CHUNK, z0 = cj * CHUNK, reach = CAVE_REACH;
    int rx0 = (int)floorf((x0 - reach) / (float)CAVE_REGION), rx1 = (int)floorf((x0 + CHUNK + reach) / (float)CAVE_REGION);
    int rz0 = (int)floorf((z0 - reach) / (float)CAVE_REGION), rz1 = (int)floorf((z0 + CHUNK + reach) / (float)CAVE_REGION);
    for (int rx = rx0; rx <= rx1; rx++)
        for (int rz = rz0; rz <= rz1; rz++) {
            const CaveSystem* c = cave_system(rx, rz);
            for (int k = 0; k < c->count; k++) {
                const CavePoint* p = &c->p[k];
                int rb = (p->r >> 4) + 1, bx = p->x >> 4, by = p->y >> 4, bz = p->z >> 4;
                if (bx + rb < x0 || bx - rb >= x0 + CHUNK || bz + rb < z0 || bz - rb >= z0 + CHUNK) continue;
                for (int x = bx - rb; x <= bx + rb; x++)
                    for (int z = bz - rb; z <= bz + rb; z++) {
                        if (x < x0 || x >= x0 + CHUNK || z < z0 || z >= z0 + CHUNK) continue;
                        for (int y = by - rb; y <= by + rb; y++) {
                            if (y < 2 || y >= wy - 3) continue;
                            int dx = x * 16 + 8 - p->x, dy = (y * 16 + 8 - p->y) * 4 / 3, dz = z * 16 + 8 - p->z; /* a little flatter than round */
                            if (dx * dx + dy * dy + dz * dz > p->r * p->r) continue;
                            uint8_t* cell = &GEN_AT(x - x0, y, z - z0);
                            if (*cell != STONE && *cell != DIRT && *cell != SAND && !(*cell == GRASS && p->mouth)) continue;
                            if (cell[CHUNK] == WATER || cell[2 * CHUNK] == WATER || cell[3 * CHUNK] == WATER) continue;
                            *cell = AIR;
                        }
                    }
            }
        }
}

/* Whether a cave's mouth takes the grass at x, y, z (where a tree would
 * stand on it, there is none): as caves_carve decides it, for the trees of
 * the columns beside the one being made. */
static int mouth_takes(int x, int y, int z) {
    int rx0 = (int)floorf((x - CAVE_REACH) / (float)CAVE_REGION), rx1 = (int)floorf((x + CAVE_REACH) / (float)CAVE_REGION);
    int rz0 = (int)floorf((z - CAVE_REACH) / (float)CAVE_REGION), rz1 = (int)floorf((z + CAVE_REACH) / (float)CAVE_REGION);
    for (int rx = rx0; rx <= rx1; rx++)
        for (int rz = rz0; rz <= rz1; rz++) {
            const CaveSystem* c = cave_system(rx, rz);
            for (int k = 0; k < c->count; k++) {
                const CavePoint* p = &c->p[k];
                if (!p->mouth) continue;
                int dx = x * 16 + 8 - p->x, dy = (y * 16 + 8 - p->y) * 4 / 3, dz = z * 16 + 8 - p->z;
                if (dx * dx + dy * dy + dz * dz <= p->r * p->r) return 1;
            }
        }
    return 0;
}

/* Coal and pedra-lume in the stone of column ci, cj (after the caves): a few
 * in the solid stone, six times as many in a cave's wall (stone with air
 * beside it); the pedra-lume rarer, deep, and only in a wall. */
static void ores_put(int ci, int cj, uint8_t* out, int wy) {
    int x0 = ci * CHUNK, z0 = cj * CHUNK;
    for (int x = 0; x < CHUNK; x++)
        for (int z = 0; z < CHUNK; z++) {
            /* In the free geography, none in the solid stone deep under the
             * ground, where nobody sees it until digging there: that stone
             * stays one block, its sections costing nothing (Column). */
            int solid_from = world_terrain == TERRAIN_GEOGRAPHY ? terrain_height(x0 + x, z0 + z) - 24 : 0;
            for (int y = 2; y < wy - 1; y++) {
                if (GEN_AT(x, y, z) != STONE) continue;
                int wall = GEN_AT(x, y + 1, z) == AIR || GEN_AT(x, y - 1, z) == AIR || (x > 0 && GEN_AT(x - 1, y, z) == AIR) ||
                           (x < CHUNK - 1 && GEN_AT(x + 1, y, z) == AIR) || (z > 0 && GEN_AT(x, y, z - 1) == AIR) ||
                           (z < CHUNK - 1 && GEN_AT(x, y, z + 1) == AIR);
                uint32_t h = hash3(x0 + x, y ^ SEEDED(31), z0 + z) % 10000;
                int coal = wall ? 240 : y >= solid_from ? 40 : 0, lume = y < dims[0].sea - 1 && wall ? 60 : 0; /* in ten-thousandths; a pedra-lume only where it shows (its light, chunk_light) */
                if (h < (uint32_t)lume) GEN_AT(x, y, z) = LUME;
                else if (h < (uint32_t)(lume + coal)) GEN_AT(x, y, z) = COAL_STONE;
            }
        }
}

/* Column ci, cj of a world of [side] chunks as the seed makes it: the
 * ground and the water, then the trees, with the part of those that stand
 * in the columns beside it and reach over. A trunk takes the place of
 * leaves and leaves only of air, whichever tree comes first. */
static void column_from_seed(int side, int ci, int cj, Column* made) {
    static uint8_t out[COLUMN_CELLS_MOST]; /* the column made, x outermost, then y, then z, as GEN_AT has it */
    int x0 = ci * CHUNK, z0 = cj * CHUNK, wy = dims[0].height; /* only the world grows from a seed */
    for (int x = 0; x < CHUNK; x++)
        for (int z = 0; z < CHUNK; z++) {
            int sea = dims[0].sea;
            if (world_terrain == TERRAIN_GEOGRAPHY) {
                Geo g = geography_at(x0 + x, z0 + z);
                int under = g.top == GRASS ? DIRT : g.top; /* sand over sand, stone over stone */
                for (int y = 0; y < wy; y++)
                    GEN_AT(x, y, z) = (uint8_t)(y < g.ground - 3 ? STONE : y < g.ground ? under : y == g.ground ? g.top : y <= g.water ? WATER : AIR);
                continue;
            }
            int h = terrain_height(x0 + x, z0 + z);
            for (int y = 0; y < wy; y++) {
                int b = AIR;
                if (y <= h) {
                    if (y < h - 3) b = STONE;
                    else if (h <= sea + 1) b = SAND;
                    else b = y == h ? GRASS : DIRT;
                } else if (y <= sea) {
                    b = WATER;
                }
                GEN_AT(x, y, z) = (uint8_t)b;
            }
        }
    caves_carve(ci, cj, out, wy);
    ores_put(ci, cj, out, wy);
    for (int tx = x0 - 2; tx < x0 + CHUNK + 2; tx++)
        for (int tz = z0 - 2; tz < z0 + CHUNK + 2; tz++) {
            if (hash3(tx, SEEDED(3), tz) % 61 != 0) continue; /* before the height: few places pass */
            int ground = terrain_height(tx, tz);
            if (!tree_grows(side, tx, tz, ground) || mouth_takes(tx, ground, tz)) continue;
            int height = 4 + (int)(rand01(tx, SEEDED(7), tz) * 2);
            for (int dy = -2; dy <= 2; dy++)
                for (int dx = -2; dx <= 2; dx++)
                    for (int dz = -2; dz <= 2; dz++) {
                        int y = ground + height + dy, x = tx + dx - x0, z = tz + dz - z0;
                        int r = abs(dx) + abs(dz) + (dy > 0 ? dy * 2 : 0);
                        if (x < 0 || z < 0 || x >= CHUNK || z >= CHUNK || y >= wy) continue;
                        if (r > 3 || (r == 3 && rand01(tx + dx, y, tz + dz) < 0.5f)) continue;
                        if (GEN_AT(x, y, z) == AIR) GEN_AT(x, y, z) = LEAVES;
                    }
            if (tx < x0 || tz < z0 || tx >= x0 + CHUNK || tz >= z0 + CHUNK) continue;
            for (int dy = 1; dy <= height && ground + dy < wy; dy++) GEN_AT(tx - x0, ground + dy, tz - z0) = WOOD;
        }
    if (!column_from_flat(made, out, wy / SECTION)) column_reset(made, wy / SECTION, AIR);
}
#undef GEN_AT

/* The world is as its seed makes it, from here on: nothing of it is in
 * memory, and each column is made when something first touches it. */
/* How high a new world is: as every world was, until the generator of
 * the free geography asks for more; for the tests,
 * WARDLIGHT_TEST_HEIGHT (whole sections, up to WY_MOST) makes it higher,
 * the terrain the same under the air. */
static int world_new_height(void) {
    const char* v = getenv("WARDLIGHT_TEST_HEIGHT");
    int h = v ? atoi(v) : 0;
    return h >= SECTION && h <= WY_MOST && h % SECTION == 0 ? h : WY_BEFORE_28;
}

/* Which terrain a new world has: the free geography (terrain 2,
 * WY_GEOGRAPHY high, its sea at SEA_GEOGRAPHY), since the drawing shows a
 * place that high. A world keeps the terrain it was made with (the save
 * says it), so the worlds of before keep the first. WARDLIGHT_TEST_TERRAIN
 * (1 or 2) says which, for measuring and testing; the tests and the
 * benchmarks built on the rules alone start from the first
 * (world_new_default), to go on comparing with what they measured. */
static int world_new_default = TERRAIN_GEOGRAPHY;
static int world_new_terrain(void) {
    const char* v = getenv("WARDLIGHT_TEST_TERRAIN");
    int t = v ? atoi(v) : 0;
    return t == TERRAIN_FIRST || t == TERRAIN_GEOGRAPHY ? t : world_new_default;
}

/* The height and the sea a world of [terrain] has. */
static void world_shape(int terrain) {
    world_terrain = terrain;
    dims[0].sea = terrain == TERRAIN_GEOGRAPHY ? SEA_GEOGRAPHY : SEA_BEFORE_GEOGRAPHY;
}

/* From now on a chunk of d nobody touched is made from the seed: those it
 * holds nothing of, too (dim_free_blocks left them all air). */
static void dim_seed(Dim* d) {
    d->seeded = 1;
    FOR_SLOTS(d, ci, cj, s) s->fresh = ci < d->chunks && cj < d->chunks && !s->column && !s->packed && !s->disk.size;
}

/* (world_made: a world made anew, loaded or let go of, one more each time:
 * the disk of its chunks, Slot.disk, is the file the save last read or
 * wrote, save.c's saved_file, only while this is what that file says.) */
static void generate_world(void) {
    Dim* d = &dims[0];
    dim_free_blocks(d); /* (another world: world_made) */
    world_shape(world_new_terrain());
    d->height = world_terrain == TERRAIN_GEOGRAPHY ? (world_new_height() >= SEA_GEOGRAPHY + 128 ? world_new_height() : WY_GEOGRAPHY) : world_new_height();
    d->grown = 0;
    dim_seed(d);
}

/* The marks for the screen (dirty) or the network (news) of all d's chunks, 0. */
__attribute__((unused)) static void dim_marks_clear(Dim* d, int dirty, int news) { /* (for the tests) */
    FOR_SLOTS(d, ci, cj, s) {
        (void)ci, (void)cj;
        if (dirty) s->dirty = 0;
        if (news) s->news = 0;
    }
}

/* The lamps counted in d's chunks, all 0. */
static void dim_lamps_clear(Dim* d) {
    FOR_SLOTS(d, ci, cj, s) {
        (void)ci, (void)cj;
        s->lamps = 0;
    }
}

/* The whole world was replaced (a world loaded, the other side entered).
 * Every chunk of the side, not only those with a slot: the mesh and the
 * network read a chunk's marks to know it changed, and one nobody has
 * touched may have shown the place before. (When they keep windows, the
 * window is what is marked: pedidos-da-b.md.) */
static void mark_all_dirty(void) {
    for (int i = 0; i < CHUNKS; i++)
        for (int j = 0; j < CHUNKS; j++) {
            slot_for(this_dim, i, j)->dirty = 2;
            slot_for(this_dim, i, j)->news = 1;
        }
}
