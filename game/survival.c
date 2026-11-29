/* Wardlight: things found on the ground, tools, food and shelters (scripts.c comes in here).
 * Part of the rules (sim.c): no drawing here. */

/* ---- Survival -------------------------------------------------------- */

/* Survival: tools make things possible,
 * workstations make crafting depend on the place, and the player gets
 * hungry and cold.
 *
 * Things lie on the ground: sticks (near trees, under their crowns too) and
 * flint, and the tools people left in the ruins (a knife and a saw), found
 * once. Like notes they are not blocks: small boxes picked up with the
 * break action.
 *
 * The day's sticks and flint lie around the player, not over the whole
 * map: one left far behind (out of sight) is laid again ahead, in a ring
 * beyond where the eye picks out such small things. Each one laid is a
 * stick or a flint by what the player lacks, counting what already lies
 * around, so no world runs short of one of them. The first NEAR_START of
 * each day lie near the start, so a new player can make a knife and a
 * pickaxe at once; they look further out until they find ground. */
#define DAILY_PICKUPS 48
#define FOUND_TOOLS 2
#define MAX_PICKUPS (DAILY_PICKUPS + FOUND_TOOLS)
#define PICKUP_NEAR 26.0f /* laid again no closer than this... */
#define PICKUP_FAR 40.0f  /* ...nor further (also how far they are drawn) */
#define PICKUP_GONE 44.0f /* one further than this from the player is laid again */
typedef struct {
    float x, y, z, yaw;
    int item;  /* STICK, FLINT, KNIFE or SAW; AIR: not laid yet */
    int index; /* daily: bit in daily_taken; found tool: bit in tools_taken (with FOUND_BIT) */
} Pickup;
#define FOUND_BIT 0x100
#define NEAR_START 6 /* three sticks and three flints: enough for a knife and a pickaxe */
static Pickup pickups[MAX_PICKUPS];
static int pickup_count;
static int pickups_day = -1;      /* the day the pickups were placed for (-1: place them again) */
static uint32_t pickups_laid;     /* how many were laid so far: varies where the next one goes */

static int pickup_taken(const Pickup* k) {
    return k->index & FOUND_BIT ? (tools_taken >> (k->index & 0xff)) & 1 : (daily_taken[k->index / 32] >> (k->index % 32)) & 1;
}

static void take_pickup(const Pickup* k) {
    if (k->index & FOUND_BIT) tools_taken |= 1u << (k->index & 0xff);
    else daily_taken[k->index / 32] |= 1u << (k->index % 32);
}

/* The ground in a column where a small thing can lie (the highest solid
 * block below any leaves, with air on it), or -1 (water, a trunk). */
static int pickup_ground(int x, int z) {
    int y = scan_from(x, z, WY - 2);
    while (y > 0 && (!is_solid(block_at(x, y, z)) || block_at(x, y, z) == LEAVES)) y--;
    return block_at(x, y, z) == WOOD || block_at(x, y + 1, z) != AIR ? -1 : y;
}

static int tree_near(int x, int y, int z) {
    for (int dx = -3; dx <= 3; dx++)
        for (int dz = -3; dz <= 3; dz++)
            for (int dy = 1; dy <= 2; dy++)
                if (block_at(x + dx, y + dy, z + dz) == WOOD) return 1;
    return 0;
}

/* Stick or flint for the next one laid: whichever the player has fewer of,
 * counting what they carry and what lies around not taken. */
static int pickup_kind(uint32_t salt) {
    int sticks = me->inventory[STICK], flints = me->inventory[FLINT];
    for (int i = 0; i < pickup_count; i++) {
        const Pickup* k = &pickups[i];
        if (k->index & FOUND_BIT || k->item == AIR || pickup_taken(k)) continue;
        if (k->item == STICK) sticks++;
        else if (k->item == FLINT) flints++;
    }
    float p = fmaxf(0.2f, fminf(0.85f, 0.55f + 0.08f * (flints - sticks))); /* sticks a little more: more recipes need them */
    return rand01((int)salt, 3, 81) < p ? STICK : FLINT;
}

/* Lays daily pickup k: near (cx, cz) between radius lo and hi. Sticks look
 * for a tree first. Returns 0 if no ground was found (it stays unlaid and is
 * tried again later). */
static int lay_pickup(Pickup* k, int item, float cx, float cz, float lo, float hi) {
    for (int t = 0; t < 24; t++) {
        uint32_t salt = (uint32_t)world_seed * 2654435761u + day_count * 7919u + pickups_laid * 104729u + (uint32_t)t;
        float a = rand01((int)salt, 1, 87) * 6.2831853f, r = lo + (hi - lo) * sqrtf(rand01((int)salt, 2, 89));
        int x = (int)floorf(cx + cosf(a) * r), z = (int)floorf(cz + sinf(a) * r);
        if (x < 1 || z < 1 || x > WX - 2 || z > WZ - 2) continue;
        int y = pickup_ground(x, z);
        if (y <= WATER_LEVEL - 1) continue;
        if (item == STICK && t < 16 && !tree_near(x, y, z)) continue; /* sticks fall from trees */
        *k = (Pickup){x + 0.3f + 0.4f * rand01((int)salt, 4, 91), y + 1.0f, z + 0.3f + 0.4f * rand01((int)salt, 5, 93),
                      rand01((int)salt, 6, 95) * 6.2831853f, item, k->index};
        pickups_laid++;
        return 1;
    }
    pickups_laid++;
    return 0;
}

/* Places the day's sticks and flint around the players (each in turn), the
 * first few near the start, and the found tools. */
static void place_pickups(float spawn_x, float spawn_z) {
    if (day_count != daily_day) { /* a new day: everything lies somewhere else again */
        daily_day = day_count;
        daily_taken[0] = daily_taken[1] = 0;
    }
    pickup_count = 0;
    pickups_laid = 0;
    for (int i = 0; i < DAILY_PICKUPS; i++) pickups[pickup_count++] = (Pickup){0, 0, 0, 0, AIR, i};
    for (int i = 0; i < DAILY_PICKUPS; i++) {
        Pickup* k = &pickups[i];
        if (pickup_taken(k)) continue;
        if (i < NEAR_START) { /* near the start: further and further until there is ground */
            for (float r = 6; r <= 30 && k->item == AIR; r += 6)
                lay_pickup(k, i < NEAR_START / 2 ? STICK : FLINT, spawn_x, spawn_z, 1.5f, r);
        } else {
            me = seat_in_turn(i); /* what they lack is what lies there */
            lay_pickup(k, pickup_kind(pickups_laid), me->body.x, me->body.z, 3.0f, PICKUP_FAR);
        }
    }
    /* The found tools: a knife and a saw, each on a house's floor. */
    int houses = villages() * HOUSES_PER_VILLAGE;
    int knife_house = hash3(world_seed, 97, 3) % houses;
    int saw_house = (knife_house + 1 + hash3(world_seed, 99, 5) % (houses - 1)) % houses;
    for (int k = 0; k < FOUND_TOOLS; k++) {
        int x, z;
        house_spot(k ? saw_house : knife_house, &x, &z);
        x = clampi(x - 1, 1, WX - 2);
        int y = lowest_air(x, z);
        pickups[pickup_count++] = (Pickup){x + 0.5f, (float)y, z + 0.4f, rand01(world_seed, k, 101) * 6.2831853f,
                                           k ? SAW : KNIFE, FOUND_BIT | k};
    }
    pickups_day = (int)day_count;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        if (!seat_here(&seats[i])) continue;
        seats[i].pick_x = seats[i].body.x;
        seats[i].pick_z = seats[i].body.z;
    }
    printf("blocks: %d things on the ground on day %u\n", pickup_count, day_count + 1);
}

/* Once a player has walked a few blocks: what lies far behind every player
 * (or found no ground yet) is laid again ahead of one of them, out of sight. */
static void follow_pickups(void) {
    int moved = 0;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Seat* s = &seats[i];
        float mx = s->body.x - s->pick_x, mz = s->body.z - s->pick_z;
        if (!seat_here(s) || mx * mx + mz * mz < 4 * 4) continue;
        s->pick_x = s->body.x;
        s->pick_z = s->body.z;
        moved = 1;
    }
    if (!moved) return;
    for (int i = 0; i < DAILY_PICKUPS && i < pickup_count; i++) {
        Pickup* k = &pickups[i];
        if (pickup_taken(k)) continue;
        const Player* near = &nearest_seat(k->x, k->z)->body;
        float dx = k->x - near->x, dz = k->z - near->z;
        if (k->item != AIR && dx * dx + dz * dz <= PICKUP_GONE * PICKUP_GONE) continue;
        k->item = AIR; /* not counted while choosing what it becomes */
        me = seat_in_turn(i);
        lay_pickup(k, pickup_kind(pickups_laid), me->body.x, me->body.z, PICKUP_NEAR, PICKUP_FAR);
    }
}

/* The pickup a ray from o along d meets first within max_t (in *t), or -1. */
static int pickup_on_ray(const float* o, const float* d, float max_t, float* t) {
    int best = -1;
    *t = max_t;
    for (int i = 0; i < pickup_count; i++) {
        const Pickup* k = &pickups[i];
        if (k->item == AIR || pickup_taken(k)) continue;
        float lo[3] = {k->x - 0.3f, k->y, k->z - 0.3f}, hi[3] = {k->x + 0.3f, k->y + 0.2f, k->z + 0.3f}, tn;
        if (ray_box(o, d, lo, hi, *t, &tn)) { *t = tn; best = i; }
    }
    return best;
}

/* Blows it takes to break a block with what the player carries; 0: it
 * cannot be broken without a tool (the one in *tool). Holding the break
 * action gives a blow every quarter second (the app and the PC repeat it),
 * so these are also how long a block takes. Stone and anything built of it
 * needs a pickaxe; an axe fells wood fast. Shade stone crumbles by hand,
 * slowly: on the other side a shelter must be possible with bare hands. */
static int blows_for(int b, int* tool) {
    *tool = AIR;
    if (creative) return 1;
    if (is_mod_block(b)) {
        const ModThing* m = &mod_things[b];
        if (m->tool > 0 && me->inventory[m->tool]) return m->tool_blows > 0 ? m->tool_blows : 1;
        if (m->tool > 0) *tool = m->tool;
        return m->blows;
    }
    switch (b) {
    case STONE: case STONE_BRICKS: case BRICKS: case PLASTER: case ROOF: case COAL_STONE:
        *tool = PICK;
        return me->inventory[PICK] ? 4 : 0;
    case LUME:
        *tool = PICK;
        return me->inventory[PICK] ? 3 : 0;
    case KILN: case STOVE:
        *tool = PICK;
        return me->inventory[PICK] ? 5 : 0;
    case SHADE: return me->inventory[PICK] ? 3 : 8;
    case WOOD: return me->inventory[AXE] ? 2 : 6;
    case PLANKS: return me->inventory[AXE] ? 2 : 4;
    case GRASS: case DIRT: case SAND: return 3;
    case LEAVES: case GLASS: case LAMP: case CAMPFIRE: case SHARD_PILE: return 2;
    default: return 1;
    }
}

/* What else breaking a block gives, now and then: leaves drop sticks and
 * berries, and stone broken with a pickaxe chips off flint. */
static void extra_drops(int block, int x, int y, int z) {
    float r = rand01(x + world_seed, y + (int)day_count * 31, z);
    if (block == LEAVES) {
        if (r < 0.35f) yield_thing(STICK, 1, x, y, z);
        else if (r < 0.52f) yield_thing(BERRIES, 1, x, y, z);
    } else if (block == STONE && r < 0.25f) {
        yield_thing(FLINT, 1, x, y, z);
    }
}

/* How much eating something fills the player (0: not food). Cooked food
 * fills more, and meat fried in fat the most. */
static float food_value(int item) {
    if (is_mod_thing(item)) return mod_things[item].food;
    switch (item) {
    case BERRIES: return 1.0f;
    case RAW_MEAT: return 1.5f;
    case COOKED_MEAT: return 4.0f;
    case FRIED_MEAT: return 6.0f;
    case EGG: return 1.5f;
    case COOKED_EGG: return 3.5f;
    default: return 0;
    }
}

/* Mods' scripts: Lua and WebAssembly (scripts.c). */
#include "scripts.c"

/* ---- Shelters ---------------------------------------------------------- */

/* A shelter is a closed room: the mist does not come in and night creatures
 * can neither find nor reach the player there (a lamp inside is only for
 * seeing). The air around the player is filled outwards, through anything
 * that is not a wall (leaves and water let the mist through); if it runs out
 * within SHELTER_CELLS without leaving the box around the player, the room
 * is closed. A block cut into a shape (world.c, Forms) is a wall only on
 * the sides of its cell it covers whole: the air goes into what is left of
 * its cell through any other side, and out the same way, so a half block
 * in a wall leaves a gap and a ramp with its high back to the room does
 * not. */
#define SHELTER_CELLS 600
#define SHELTER_R 12
#define SHELTER_SIDE (SHELTER_R * 2 + 1)

static int is_wall(int b) { return is_solid(b) && b != LEAVES; }

/* Whether the block at x, y, z is a wall all over: of a wall's material and
 * a whole cube. */
static int is_whole_wall(int x, int y, int z) {
    int f = form_at(x, y, z);
    return is_wall(block_at(x, y, z)) && FORM_SHAPE(f) == SHAPE_CUBE && !form_carved(f);
}

/* Whether the air cannot pass the side [face] (0 +x, 1 -x, 2 up, 3 down,
 * 4 +z, 5 -z) of the cell x, y, z: a wall there covers that side whole. */
static int wall_side(int x, int y, int z, int face) {
    return is_wall(block_at(x, y, z)) && cell_face_mask(x, y, z, face) == 0xFFFF;
}

/* A straight way out of the room's reach from the cell dy over ox, oy, oz
 * through side f, as the fill below would find it: each cell's side open
 * and the next one's too, out to where the fill gives up. Then the fill
 * would end in 0 whatever else it found, so it need not be made: in the
 * open air, a few cells looked at instead of hundreds. */
static int shelter_shortcut = 1; /* the tests turn it off to compare */

static int shelter_way_out(int ox, int oy, int oz, int dy, int f) {
    int cx = 0, cy = dy, cz = 0;
    for (;;) {
        if (wall_side(ox + cx, oy + cy, oz + cz, f)) return 0;
        int nx = cx + face_normal[f][0], ny = cy + face_normal[f][1], nz = cz + face_normal[f][2];
        if (abs(nx) > SHELTER_R - 1 || abs(ny) > SHELTER_R - 1 || abs(nz) > SHELTER_R - 1 || oy + ny >= WY) return 1;
        if (wall_side(ox + nx, oy + ny, oz + nz, f ^ 1)) return 0;
        cx = nx, cy = ny, cz = nz;
    }
}

static int shelter_at(float px, float py, float pz) {
    static uint16_t seen[SHELTER_SIDE][SHELTER_SIDE][SHELTER_SIDE];
    static uint16_t mark;
    static int16_t queue[SHELTER_CELLS + 8][3];
    if (++mark == 0) { memset(seen, 0, sizeof seen); mark = 1; }
    int ox = (int)floorf(px), oy = (int)floorf(py + 0.2f), oz = (int)floorf(pz);
    int head = 0, tail = 0;
    for (int dy = 0; dy <= 1; dy++) {
        if (is_whole_wall(ox, oy + dy, oz)) continue;
        seen[SHELTER_R][SHELTER_R + dy][SHELTER_R] = mark;
        queue[tail][0] = 0; queue[tail][1] = (int16_t)dy; queue[tail][2] = 0;
        tail++;
        for (int f = 0; f < 6 && shelter_shortcut; f++) /* up first: under the sky, one column */
            if (shelter_way_out(ox, oy, oz, dy, f == 0 ? 2 : f == 2 ? 0 : f)) return 0;
    }
    while (head < tail) {
        int cx = queue[head][0], cy = queue[head][1], cz = queue[head][2];
        head++;
        for (int f = 0; f < 6; f++) {
            int nx = cx + face_normal[f][0], ny = cy + face_normal[f][1], nz = cz + face_normal[f][2];
            int wx = ox + nx, wy = oy + ny, wz = oz + nz;
            if (wall_side(ox + cx, oy + cy, oz + cz, f)) continue; /* this cell's own cut block closes that side */
            if (abs(nx) > SHELTER_R - 1 || abs(ny) > SHELTER_R - 1 || abs(nz) > SHELTER_R - 1 || wy >= WY) return 0;
            uint16_t* s = &seen[nx + SHELTER_R][ny + SHELTER_R][nz + SHELTER_R];
            if (*s == mark) continue;
            if (wall_side(wx, wy, wz, f ^ 1)) { /* closed on this side; a cut block may still let the air in from another */
                if (is_whole_wall(wx, wy, wz)) *s = mark;
                continue;
            }
            *s = mark;
            if (tail >= SHELTER_CELLS) return 0; /* too big to be a room */
            queue[tail][0] = (int16_t)nx; queue[tail][1] = (int16_t)ny; queue[tail][2] = (int16_t)nz;
            tail++;
        }
    }
    return tail > 0;
}

/* ---- The bag left on fainting ------------------------------------------ */

/* Fainting leaves what the player carried in a bag where it happened (in
 * another place than the world: where they left the world). Being caught
 * again on the other side leaves it there instead, where it happened
 * (leave_bag_away). Walking up to it takes it all back. Fainting again
 * before that adds to the same bag, which moves to the new place. Creative
 * worlds carry everything and leave nothing. */
static int bag_fill(void) {
    int any = 0;
    for (int b = 0; b < THING_TYPES; b++) {
        if (!me->inventory[b] || b == POCKET_KEY) continue; /* the pocket key is never lost (key.c) */
        me->bag[b] = (uint16_t)(me->bag[b] + me->inventory[b] > MAX_CARRIED ? MAX_CARRIED : me->bag[b] + me->inventory[b]);
        me->inventory[b] = 0;
        any = 1;
    }
    return any;
}

static void bag_put(float x, float y, float z, int over_there) {
    me->bag_x = x;
    me->bag_y = y;
    me->bag_z = z;
    me->bag_here = 1;
    me->bag_away = over_there;
    world_changed = 1;
    printf("blocks: left a bag at %.1f %.1f %.1f%s\n", x, y, z, over_there ? " on the other side" : "");
}

static void leave_bag(float x, float y, float z) {
    if (creative || (!bag_fill() && !me->bag_here)) return;
    if (!at_home) { x = me->home_x; y = me->home_y; z = me->home_z; } /* in another dimension: where they left the world */
    bag_put(x, y, z, 0);
}

/* Caught on the other side (where the rules act): what the player carried
 * stays there, in a bag where it happened, for them to come and fetch. */
static void leave_bag_away(float x, float y, float z) {
    if (creative || !away || (!bag_fill() && !me->bag_here)) return;
    bag_put(x, y, z, 1);
}

/* Whether player s's bag is in the place the rules act in: the world, or
 * the other side for one left there (which is a new place on each visit:
 * the bag waits at the same spot of it). */
static int bag_in_place(const Seat* s) { return s->bag_here && (s->bag_away ? away : at_home); }

/* The player standing at the bag takes it back. Returns 1 when they did. */
static int take_bag(float px, float py, float pz) {
    if (!bag_in_place(me)) return 0;
    float dx = me->bag_x - px, dy = me->bag_y - py, dz = me->bag_z - pz;
    if (dx * dx + dz * dz > 1.4f * 1.4f || fabsf(dy) > 1.6f) return 0;
    for (int b = 0; b < THING_TYPES; b++)
        if (me->bag[b]) give(b, me->bag[b]);
    memset(me->bag, 0, sizeof me->bag);
    me->bag_here = me->bag_away = 0;
    world_changed = 1;
    printf("blocks: took the bag back\n");
    return 1;
}
