/* Wardlight: what the player carries, recipes, placing and breaking blocks, and water flowing in.
 * Part of the rules (sim.c): no drawing here. */

/* ---- Inventory -------------------------------------------------------- */

/* The bag has room for BAG_KINDS different things, up to STACK of each
 * (creative worlds carry without limit). More goes in chests (storage.c).
 * A save from before the limit may carry more: nothing is lost, only no
 * more goes in. */
#define BAG_KINDS 24
#define STACK 99

static int bag_kinds(void) {
    int n = 0;
    for (int t = 1; t < THING_TYPES; t++) n += me->inventory[t] > 0;
    return n;
}

/* How many more of thing the bag can take. */
static int room_for(int thing) {
    if (thing <= AIR || thing >= THING_TYPES) return 0;
    if (creative) return MAX_CARRIED - me->inventory[thing];
    if (!me->inventory[thing] && bag_kinds() >= BAG_KINDS) return 0;
    return me->inventory[thing] >= STACK ? 0 : STACK - me->inventory[thing];
}

/* Adds up to n of a block or item to what the player carries, as far as
 * there is room; returns how many went in (when not all did, the screen
 * says the bag is full). */
static int give(int thing, int n) {
    int room = room_for(thing), in = n < room ? n : room;
    if (in > 0) me->inventory[thing] = (uint16_t)(me->inventory[thing] + in);
    if (in < n) me->bag_full_events++;
    return in;
}

static int lab_machine_near(float x, float y, float z);

/* The SURVIVAL_NEAR_* bit of a workstation block (0: none). */
static int station_bit(int b) {
    return b == KILN ? SURVIVAL_NEAR_KILN : b == STOVE ? SURVIVAL_NEAR_STOVE : b == CAMPFIRE ? SURVIVAL_NEAR_CAMPFIRE
         : b == WORKBENCH ? SURVIVAL_NEAR_WORKBENCH : 0;
}

/* The place of the recipe screens a workstation block opens (STATION_PLACE_*), or -1. */
static int station_place_of(int b) {
    return b == CAMPFIRE ? STATION_PLACE_CAMPFIRE : b == KILN ? STATION_PLACE_KILN : b == STOVE ? STATION_PLACE_STOVE
         : b == WORKBENCH ? STATION_PLACE_WORKBENCH : -1;
}

/* Which workstations stand within reach of x, y, z: SURVIVAL_NEAR_* bits
 * (a laboratory's bench with power among them, lab.c). */
static int stations_near(float x, float y, float z) {
    int bx = (int)floorf(x), by = (int)floorf(y), bz = (int)floorf(z), found = 0;
    for (int dx = -3; dx <= 3; dx++)
        for (int dy = -1; dy <= 2; dy++)
            for (int dz = -3; dz <= 3; dz++) {
                int b = block_at(bx + dx, by + dy, bz + dz);
                found |= station_bit(b);
            }
    return found | (lab_machine_near(x, y, z) ? SURVIVAL_NEAR_LAB : 0);
}

/* The station byte of a craft for a laboratory's machine (Recipe.MACHINE_STATION in the app). */
#define LAB_MACHINE_STATION 254

/* The recipes this game makes: those of BlocksRecipes.kt and the mods'
 * (mods.c), or the first alone before the mods are loaded. */
static const UiRecipe* recipes_known(int* count) {
    if (recipes_loaded) { *count = recipe_count; return recipes; }
    *count = UI_RECIPES;
    return ui_recipes;
}

/* Whether c is one of the game's recipes, exactly (inputs, amounts, what
 * and how many it makes, its workstation and tool), made where it must be:
 * by hand anywhere, at its workstation only within reach of one (stations,
 * from stations_near), a laboratory's at a bench with power, by a player
 * who read the note that teaches it. A request a client or a mod makes up,
 * or a workstation's recipe asked for far from one, makes nothing. */
static int recipe_fits(const uint8_t* c, int stations) {
    int count;
    const UiRecipe* list = recipes_known(&count);
    for (int r = 0; r < count; r++) {
        const UiRecipe* u = &list[r];
        int at = u->machine ? LAB_MACHINE_STATION : u->station < 0 ? 255 : u->station;
        if (u->output != c[4] || u->count != c[5] || at != c[6] || (u->tool < 0 ? 255 : u->tool) != c[7]) continue;
        int same = 1;
        for (int k = 0; k < 2 && same; k++)
            same = u->input[k] < 0 ? c[k * 2] == 255 : c[k * 2] == u->input[k] && c[k * 2 + 1] == u->amount[k];
        if (!same) continue;
        int bit = u->machine ? SURVIVAL_NEAR_LAB : u->station < 0 ? 0 : u->station < PALETTE_SIZE ? station_bit(palette[u->station]) : -1;
        if (bit < 0 || (bit && !(stations & bit))) return 0;
        return u->note < 0 || (me->notes_read >> u->note & 1u);
    }
    return 0;
}

static int base_count(int thing, float px, float py, float pz);
static int take_from_base(int thing, int n, float px, float py, float pz);

/* Makes blocks or items from others if c is one of the game's recipes
 * (recipe_fits), the inputs are in the bag or the base's chests
 * (storage.c), the tool is carried and the workstation is near: c holds the palette index and amount of up to two inputs (255 for
 * none), then of the output, then the palette index of the workstation
 * and of the tool (255 for none). stations: what stations_near says where
 * the player (at px, py, pz) stands. What is made goes in the bag, which
 * must have room for it. */
static int craft(const uint8_t* c, int stations, float px, float py, float pz) {
    int in[2] = {-1, -1}, need[2] = {0, 0};
    for (int k = 0; k < 2; k++) {
        if (c[k * 2] == 255) continue;
        if (c[k * 2] >= PALETTE_SIZE || c[k * 2 + 1] == 0) return 0;
        in[k] = palette[c[k * 2]];
        need[k] = c[k * 2 + 1];
    }
    if (in[0] < 0 || c[4] >= PALETTE_SIZE || c[5] == 0) return 0;
    if (!recipe_fits(c, stations)) return 0;
    if (c[7] != 255 && (c[7] >= PALETTE_SIZE || !me->inventory[palette[c[7]]])) return 0;
    int out = palette[c[4]];
    if (out == in[0] || out == in[1] || in[0] == in[1]) return 0;
    for (int k = 0; k < 2; k++)
        if (in[k] >= 0 && base_count(in[k], px, py, pz) < need[k]) return 0;
    if (room_for(out) < c[5]) {
        me->bag_full_events++;
        return 0;
    }
    for (int k = 0; k < 2; k++)
        if (in[k] >= 0) take_from_base(in[k], need[k], px, py, pz);
    me->inventory[out] += c[5];
    return 1;
}

/* What breaking a block gives: the block itself, except grass gives dirt. */
static int drop_for(int block) {
    if (is_mod_block(block)) return mod_things[block].drops >= 0 ? mod_things[block].drops : AIR;
    if (block == GRASS) return DIRT;
    /* A station of the Altamar's (haven.c) leaves what was seen of it, never
     * another block: its concrete,
     * metal, lit windows, cots and sign are carried as themselves. */
    if (block == SHARD_PILE) return CRYSTAL_SHARDS; /* SHARD_PILE_GIVES of them (lab.c) */
    if (block == COAL_STONE) return COAL;
    if (block == AIR || block == WATER) return AIR;
    return block;
}

static int lab_holds(int x, int y, int z);
static int ante_lets(int x, int y, int z);
static int portal_lets(int x, int y, int z);
static int structure_open;

/* Whether the block at x, y, z (where the rules are acting) may be changed
 * by anything but the place itself: broken, placed into, cut or shaped by
 * a tool, blown up, set by a mod, asked for by a client over the network.
 * Every such change asks this first, so that it can refuse cleanly (no
 * drop, nothing used up); set_block asks it too, as the last guard. No:
 * a laboratory's structure (lab_holds, lab.c), always; an Antessala's
 * structure, and anything in it but for its owner (ante_lets, antessala.c);
 * a portal, but for its owner (portal_lets, portals.c); the Light's hall,
 * on either side (haven_holds, haven.c). */
static int haven_holds(int x, int y, int z); /* haven.c: the Light's hall */
static void lamppost_changed(int x, int y, int z, int old, int b); /* wards.c */
static void society_ground_changed(int x, int z);                 /* society.c */
static int block_may_change(int x, int y, int z) {
    return !lab_holds(x, y, z) && ante_lets(x, y, z) && portal_lets(x, y, z) && !haven_holds(x, y, z);
}

/* Only the laboratory itself (its lights) and a client copying what its
 * host sends open the structure, for a moment (structure_open). */
/* Beacons and Lamp-posts put, lit or broken, and wards grown: a number
 * that changes when the mist and the sanctuaries may have (step.c). */
static uint32_t wards_changes;

/* What a block changed from old to b at x, y, z tells besides its cell:
 * the save that something changed, the Lamp-posts and the zones, the
 * society's land, the light counted in its chunk, and the marks for the
 * screen and the network, its neighbours' too when light may move. Both
 * set_block and a block put in a column's journal (world_put_far) tell
 * it, so a Lamp-post or a lamp put far away is there at once (its record,
 * its light) though its cell waits for the column. [forms]: the cell is
 * in memory, and a new block's form is reset to a cube. */
static void block_news(int x, int y, int z, int old, int b, int forms) {
    int ci = x / CHUNK, cj = z / CHUNK;
    world_changed = 1;
    if (old == LAMPPOST || b == LAMPPOST) lamppost_changed(x, y, z, old, b); /* wards.c */
    if (at_home && old != b) society_ground_changed(x, z); /* the land a sanctuary has may have changed */
    if (old != b && (old == LAMPPOST || b == LAMPPOST || old == BEACON_ON || b == BEACON_ON || old == BEACON_OFF || b == BEACON_OFF))
        wards_changes++;
    if (forms && old != b && form_at(x, y, z)) form_put(x, y, z, 0); /* the form and the turn go with the block: a new one is a cube */
    if (gives_light(old)) slot_for(this_dim, ci, cj)->lamps--;
    if (gives_light(b)) slot_for(this_dim, ci, cj)->lamps++;
    mark_dirty(x, z);
    /* Near a lamp, any change can move light up to LIGHT_REACH blocks away. */
    if (gives_light(old) || gives_light(b) || lamps_near(ci, cj))
        for (int i = (x - LIGHT_REACH) / CHUNK; i <= (x + LIGHT_REACH) / CHUNK; i++)
            for (int j = (z - LIGHT_REACH) / CHUNK; j <= (z + LIGHT_REACH) / CHUNK; j++)
                if (i >= 0 && j >= 0 && i < CHUNKS && j < CHUNKS && !slot_seen(this_dim, i, j)->dirty) slot_for(this_dim, i, j)->dirty = 1;
}

static void set_block(int x, int y, int z, int b) {
    if (x < 0 || z < 0 || x >= WX || z >= WZ || y < 0 || y >= WY) return;
    if (!structure_open && !block_may_change(x, y, z)) return;
    int old = block_at(x, y, z);
    world_put(x, y, z, b);
    block_news(x, y, z, old, b, 1);
}

/* ---- Far from everyone: the journal of a column (world.c, Journal) ------- */

static void set_form(int x, int y, int z, int form);
static int chest_at(int x, int y, int z); /* storage.c */

/* The block at x, y, z of the place the rules act in, as block_at gives
 * it, without bringing its column into memory: one that waits is read as
 * it waits, its journal over it, and kept read until something changes
 * it (whoever decides by many blocks of one column far away, the
 * society's works, pays for reading it once). */
static int block_peek(int x, int y, int z) {
    static Column seen;
    static int seen_dim = -1, seen_born, seen_ci, seen_cj, seen_made, seen_woken, seen_grown, seen_fresh;
    static const uint8_t* seen_packed;
    static uint32_t seen_disk;
    if (y < 0) return STONE;
    if (x < 0 || z < 0 || x >= WX || z >= WZ || y >= WY) return AIR;
    const Dim* d = this_dim;
    int ci = x / CHUNK, cj = z / CHUNK;
    const Slot* s = slot_seen(d, ci, cj);
    if (s->column) return column_get(s->column, x % CHUNK, y, z % CHUNK);
    if (slot_air(s)) return AIR;
    const JournalEntry* e = journal_find(s->journal, x % CHUNK, y, z % CHUNK);
    if (e) return e->block; /* (newer than what was read) */
    /* What was read last holds while the column waits as it did: any
     * change to it wakes it first (woken, grown), and another world or
     * place is another number. */
    if (seen_dim != here_i || seen_born != d->born || seen_ci != ci || seen_cj != cj || seen_made != world_made ||
        seen_woken != d->woken || seen_grown != d->grown || seen_fresh != s->fresh || seen_packed != s->packed ||
        seen_disk != s->disk.at) {
        const Column* c = column_peek(d, ci, cj);
        if (!column_copy(&seen, c)) {
            seen_dim = -1;
            return column_get(c, x % CHUNK, y, z % CHUNK);
        }
        seen_dim = here_i, seen_born = d->born, seen_ci = ci, seen_cj = cj, seen_made = world_made;
        seen_woken = d->woken, seen_grown = d->grown, seen_fresh = s->fresh, seen_packed = s->packed, seen_disk = s->disk.at;
    }
    return column_get(&seen, x % CHUNK, y, z % CHUNK);
}

/* The form of the block at x, y, z, as form_at gives it, without bringing
 * its column into memory (as block_peek, but read each time). */
static int form_peek(int x, int y, int z) {
    if (x < 0 || z < 0 || y < 0 || x >= WX || z >= WZ || y >= WY) return 0;
    const Slot* s = slot_seen(this_dim, x / CHUNK, z / CHUNK);
    if (s->column) return s->forms ? column_get(s->forms, x % CHUNK, y, z % CHUNK) : 0;
    const Column* f = forms_peek(this_dim, x / CHUNK, z / CHUNK);
    return f ? column_get(f, x % CHUNK, y, z % CHUNK) : 0;
}

/* The fullest of the world's journals laid over its column, which waits
 * again: when they hold more than JOURNAL_WORLD_MOST in all. With the
 * rules acting in the world. */
static void journal_flush_fullest(void) {
    Dim* d = this_dim;
    const Slot* most = NULL;
    int mi = 0, mj = 0;
    FOR_SLOTS(d, ci, cj, s)
        if (s->journal && ci < d->chunks && cj < d->chunks && (!most || s->journal->count > most->journal->count)) most = s, mi = ci, mj = cj;
    if (most && !most->column && column_wake(d, mi, mj) && slot_seen(d, mi, mj)->column) column_put_away(d, mi, mj);
}

/* Puts block b of [form] at x, y, z of the place the rules act in, for
 * the rules that change the world far from everyone (the society's works,
 * what the Collectors break, what grows): as set_block and set_form, but
 * a column of the world that is not in memory stays so when the block put
 * and the one it replaces fit a journal (journal_fits, world.c): the block
 * goes in its journal, and what set_block tells besides the cell is told
 * at once (block_news: a Lamp-post's record, the light counted). A chest
 * that holds a record (its things) is not replaced so: set_block takes
 * it. A column nobody had been near is made, the block put and the column
 * put away again, once; one in memory, a block that does not fit or a
 * full journal take set_block (a column that waited waits again after).
 * Returns 0 when nothing was put (outside the place, or what may not
 * change there). */
static int world_put_far(int x, int y, int z, int b, int form) {
    if (x < 0 || z < 0 || y < 0 || x >= WX || z >= WZ || y >= WY) return 0;
    if (!form_known(form) || form_carved(form) || b == AIR) form = 0;
    Dim* d = this_dim;
    int ci = x / CHUNK, cj = z / CHUNK;
    const Slot* s = slot_seen(d, ci, cj);
    int waits = at_home && !s->column; /* waits, and waits again after */
    if (waits && !s->fresh && journal_fits(b)) {
        int old = block_peek(x, y, z), old_form = form_peek(x, y, z);
        if (journal_fits(old) && !form_carved(old_form) && !(old == CHEST && chest_at(x, y, z) >= 0)) {
            /* block_may_change but for a portal, which never fits a journal
             * (portal_lets reads the block: it would bring the column in). */
            if (!structure_open && (lab_holds(x, y, z) || !ante_lets(x, y, z) || haven_holds(x, y, z))) return 0;
            if (old == b && old_form == form) return 1;
            if (journal_note(d, ci, cj, x % CHUNK, y, z % CHUNK, b, form)) {
                block_news(x, y, z, old, b, 0);
                if (journal_total > JOURNAL_WORLD_MOST) journal_flush_fullest();
                return 1;
            }
        }
    }
    if (!structure_open && !block_may_change(x, y, z)) return 0;
    set_block(x, y, z, b);
    set_form(x, y, z, form);
    if (waits && slot_seen(d, ci, cj)->column) column_put_away(d, ci, cj);
    return 1;
}

/* Gives the block at x, y, z another form (Forms, world.c), as a
 * player's change: the chunk is shown and sent again. A form this game
 * does not know, or one for air, leaves it a cube. */
static void set_form(int x, int y, int z, int form) {
    if (x < 0 || z < 0 || x >= WX || z >= WZ || y < 0 || y >= WY) return;
    if (!structure_open && !block_may_change(x, y, z)) return; /* as set_block: what a laboratory holds stays */
    if (!form_known(form) || block_at(x, y, z) == AIR) form = 0;
    if (form_at(x, y, z) == form) return;
    form_put(x, y, z, form);
    world_changed = 1;
    mark_dirty(x, z);
}

/* Carves the block at x, y, z into the cubes [bits] of resolution [res]
 * (world.c, Carved blocks), as a player's change: what a laboratory holds
 * stays, air is not carved, and light, the screen and the network follow.
 * Returns 0 when nothing changed (carving_put says why). */
static int carve_block(int x, int y, int z, int res, const uint8_t* bits) {
    if (x < 0 || z < 0 || x >= WX || z >= WZ || y < 0 || y >= WY) return 0;
    if (!structure_open && !block_may_change(x, y, z)) return 0;
    if (block_at(x, y, z) == AIR || !carving_put(x, y, z, res, bits)) return 0;
    world_changed = 1;
    mark_dirty(x, z);
    return 1;
}

/* For the tests: in front of x, y, z (toward -z), a floor of stone
 * bricks and on it each shape in each direction (a row each), and the same
 * upside down hanging over a gap, in planks; and two blocks ahead, a
 * pillar of stone bricks for the saw. Returns the blocks given a form. */
static int forms_on_show(int x0, int y0, int z0) {
    int n = 0;
    for (int dy = 0; dy < 3; dy++) set_block(x0, y0 + dy, z0 - 2, STONE_BRICKS);
    for (int s = SHAPE_HALF; s < SHAPES_KNOWN; s++)
        for (int d = 0; d < 4; d++) {
            int x = x0 - 12 + (s - SHAPE_HALF) * 5 + (d & 1) * 2, z = z0 - 7 - (d >> 1) * 3;
            for (int k = -1; k <= 1; k++) set_block(x, y0 - 1, z + k, STONE_BRICKS);
            set_block(x, y0, z, STONE_BRICKS);
            set_form(x, y0, z, MAKE_FORM(s, d, 0));
            set_block(x, y0 + 3, z, PLANKS);
            set_form(x, y0 + 3, z, MAKE_FORM(s, d, 1));
            n += 2;
        }
    return n;
}

/* For the tests: beside the pillar of forms_on_show, three blocks carved
 * as the chisel leaves them: a staircase, every other cube, and a shell
 * with a window. Returns how many were carved. */
static int carvings_on_show(int x0, int y0, int z0) {
    uint8_t cubes[3][CUBES_BYTES];
    memset(cubes, 0, sizeof cubes);
    for (int i = 0; i < CARVE_RES; i++)
        for (int j = 0; j < CARVE_RES; j++)
            for (int k = 0; k < CARVE_RES; k++) {
                uint8_t bit = (uint8_t)(1u << k);
                if (j <= k) cubes[0][i * CARVE_RES + j] |= bit;
                if ((i + j + k) % 2 == 0) cubes[1][i * CARVE_RES + j] |= bit;
                int shell = i == 0 || j == 0 || k == 0 || i == CARVE_RES - 1 || j == CARVE_RES - 1 || k == CARVE_RES - 1;
                int window = k == CARVE_RES - 1 && i >= 2 && i < 6 && j >= 2 && j < 6;
                if (shell && !window) cubes[2][i * CARVE_RES + j] |= bit;
            }
    int n = 0;
    for (int c = 0; c < 3; c++) {
        int x = x0 + 2 + c * 2, z = z0 - 3;
        set_block(x, y0 - 1, z, STONE_BRICKS);
        set_block(x, y0, z, c == 1 ? GLASS : c == 2 ? PLANKS : STONE);
        n += carve_block(x, y0, z, CARVE_RES, cubes[c]);
    }
    return n;
}

/* Water flows into a gap opened below sea level beside it: the gap and the
 * open cells it reaches sideways or downwards fill, up to a limit, so
 * digging next to the sea floods the hole instead of leaving a dry pocket. */
#define FLOOD_MAX 512
static void flood_from(int x, int y, int z) {
    static int16_t queue[FLOOD_MAX][3];
    if (y > WATER_LEVEL || block_at(x, y, z) != AIR) return;
    if (block_at(x + 1, y, z) != WATER && block_at(x - 1, y, z) != WATER && block_at(x, y, z + 1) != WATER &&
        block_at(x, y, z - 1) != WATER && block_at(x, y + 1, z) != WATER)
        return;
    int head = 0, tail = 0;
    set_block(x, y, z, WATER);
    queue[tail][0] = (int16_t)x; queue[tail][1] = (int16_t)y; queue[tail][2] = (int16_t)z; tail++;
    static const int step[5][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}, {0, -1, 0}};
    while (head < tail) {
        int cx = queue[head][0], cy = queue[head][1], cz = queue[head][2];
        head++;
        for (int k = 0; k < 5 && tail < FLOOD_MAX; k++) {
            int nx = cx + step[k][0], ny = cy + step[k][1], nz = cz + step[k][2];
            if (ny < 0 || nx < 0 || nz < 0 || nx >= WX || nz >= WZ || block_at(nx, ny, nz) != AIR) continue;
            set_block(nx, ny, nz, WATER);
            queue[tail][0] = (int16_t)nx; queue[tail][1] = (int16_t)ny; queue[tail][2] = (int16_t)nz; tail++;
        }
    }
}
