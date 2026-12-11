/* Wardlight: the creatures of the day and of the night, and particles (where they are; boxes.c draws them).
 * Part of the rules (sim.c): no drawing here. */

/* ---- Creatures and particles ----------------------------------------- */

/* Two kinds of creatures. Peaceful ones wander (heavy mode fills the world
 * with them) and run away when touched or hit. Night ones (the story calls
 * them Nocturnes; people in it call them many things) come out in the dark
 * and the mist, away from lamps. Once one finds the player it does not stop:
 * it follows, grabs and drags them into the mist (see the grab in main). A
 * blow only dazes it; they cannot be killed. They also take any peaceful
 * creature they find. They vanish at daybreak (outside the mist), near a
 * lamp (outside the mist) and near a lit beacon. All creatures think and move
 * on the CPU and are drawn together with one instanced draw call. */
enum { KIND_PEACEFUL, KIND_NIGHT };
/* The peaceful ones: the beasts of before (meat, fat, hide or wool), sheep
 * (shorn with a knife, their wool grows back) and hens (they lay eggs near
 * people, and give a little meat). */
enum { ANIMAL_BEAST, ANIMAL_SHEEP, ANIMAL_HEN, ANIMAL_KINDS };
#define WOOL_GROWS 300.0f   /* seconds a shorn sheep's wool takes to grow back */
#define HEN_LAYS 240.0f     /* seconds between a hen's eggs, about (and up to half more) */
#define HEN_NEAR 32.0f      /* a hen lays only with someone this near: the eggs are where people are */
#define EGGS_AROUND 3       /* eggs already lying this near (HEN_NEAR) and she waits */

typedef struct {
    float x, y, z, vy, yaw, target_yaw, speed, timer, phase;
    int on_ground, color, kind, alive;
    float hp, flee, cooldown, check; /* blows taken (a Coletor: seconds a lamp in hand no longer startles it); seconds to keep fleeing, until the next grab, the next lamp check */
    float stun;                      /* seconds it stays dazed after a blow */
    int hunting;                     /* it found the player and follows them: HUNT_* (a Coletor's pack prowls first) */
    int prey;                        /* 1 + the peaceful creature it goes after, or 0 */
    int pack, slot;                  /* a Coletor's pack (1 to MAX_NIGHT; 0: none, one alone) and its place in it */
    float warn;                      /* seconds the pack still stalks before it runs at the player */
    int startled;                    /* a Coletor: times a lamp in hand startled it (each start shorter: COLETOR_STARTLES) */
    int animal;                      /* a peaceful one: ANIMAL_* (what it gives) */
    float grows;                     /* a sheep: seconds until its wool is back (0: it has it); a hen: until it lays */
    /* A Coletor in the mist: how much of it the mist hides (0: all of it
     * seen; 1: none), what that goes towards, and whether it is going back
     * into the mist (it does nothing more, and is gone when hidden). */
    float hidden, hide_to;
    int leaving;
} Creature;

#define MAX_CREATURES 300
#define MAX_NIGHT 16
/* How many were drawn, for a player's screen (SharedIo names it as the
 * list below is named: written here, before that name means the list). */
static void io_creatures_drawn(SharedIo* io, int n) { io->creatures = n; }

/* How a hunting Coletor finds its way (Ways, below), only at the host: the
 * short path it follows (columns, up to WAY_STEPS), the goal it was made
 * for, the next look for a straight line; the last places it got stuck
 * at or walked into, to keep out of, and for how long; where it was a
 * moment ago; and how long the turn it took after walking into something
 * holds before the path steers it again. */
#define WAY_STEPS 16
#define WAY_STUCK_CELLS 4
typedef struct {
    int16_t step[WAY_STEPS][2];
    int steps, at, goal[2];
    float aim[2]; /* the place it was last going to */
    float again, stuck_for, moved_check, was[2];
    int stuck[WAY_STUCK_CELLS][2], stuck_next, direct;
    float turn_for, turn_yaw; /* the turn after a bump, and for how long it holds before the path steers it again */
    int bumps;      /* walked into something this many times in a row, BUMP_SPAN apart at most (the classic walk) */
    float bump_for; /* how long the last bump counts toward the next */
} NightWay;

/* Each dimension has its own creatures. */
static struct {
    Creature creatures[MAX_CREATURES];
    int creature_count;
    Creature night[MAX_NIGHT];
    /* How the night ones were before the step's update, for what the players hear of them. */
    int was_alive[MAX_NIGHT], was_hunting[MAX_NIGHT];
    float spawn_timer;   /* until another may come out of the mist */
    uint32_t spawn_turn; /* whose turn it is to have one come near */
    NightWay way[MAX_NIGHT];
    int searched; /* a path was searched this step (one a step) */
} creatures_in[MAX_DIMS];
/* The night creatures of dimension d. */
static Creature* night_of(int d) { return creatures_in[d].night; }
#define creatures (creatures_in[here_i].creatures)
#define creature_count (creatures_in[here_i].creature_count)
#define night (creatures_in[here_i].night)
#define was_alive (creatures_in[here_i].was_alive)
#define was_hunting (creatures_in[here_i].was_hunting)
#define spawn_timer (creatures_in[here_i].spawn_timer)
#define spawn_turn (creatures_in[here_i].spawn_turn)
#define night_way (creatures_in[here_i].way)
static int night_limit = 10; /* at once; 0 when nothing may attack */

static const float creature_colors[6][3] = {
    {0.86f, 0.62f, 0.45f}, {0.55f, 0.72f, 0.88f}, {0.92f, 0.85f, 0.55f},
    {0.70f, 0.55f, 0.85f}, {0.60f, 0.82f, 0.60f}, {0.90f, 0.60f, 0.70f},
};
/* A sheep's wool and a shorn sheep, a hen's feathers and comb (blocks.c draws them; the puffs use them too). */
static const float wool_color[3] = {0.93f, 0.91f, 0.86f}, shorn_color[3] = {0.78f, 0.70f, 0.64f};
static const float hen_color[3] = {0.95f, 0.93f, 0.88f}, comb_color[3] = {0.85f, 0.18f, 0.16f};
static const float night_color[3] = {0.50f, 0.40f, 0.72f}; /* dim purple at night, lit only by the moon */

/* The grab (each player's, in their seat). */
#define GRAB_SECONDS 9.0f  /* held this long, the player is taken */
#define CHASE_SPEED 3.6f   /* the player walks at 4.3 */
#define NIGHT_SIGHT 22.0f  /* how far they notice the player */
#define NIGHT_LOSE 48.0f   /* how far the player must get to lose them */

/* The Coletores: the night
 * creatures come in packs, never alone, hunt together, close round the
 * player and run faster than they do. There is always a way out: the
 * pack stalks before it runs (its call heard, its eyes in the mist),
 * light drives it back (a lamp in hand too, even in the mist, a moment),
 * a shelter and a cave are out of its reach, and being taken is not
 * dying: it is going to the other side. */
#define COLETOR_PACK_LEAST 3
#define COLETOR_PACK_MOST 4
#define COLETOR_SPEED 5.4f     /* running at the player, who walks at 4.3: no outrunning them */
#define COLETOR_STALK 4.0f     /* seconds they stalk, a ring round the player, before they run */
#define COLETOR_RING 10.0f     /* how far that ring is */
#define COLETOR_CLOSE 3.0f     /* nearer than this, each goes straight in */
#define COLETOR_LAMP 7.0f      /* a lamp in the player's hand startles them from this near... */
#define COLETOR_RECOIL 1.2f    /* ...a short start back, by habit (in the thick mist too)... */
#define COLETOR_LAMP_USED 6.0f /* ...and for this long it no longer does: they come back */
#define COLETOR_USED_TO 0.6f   /* each start lasts this much of the one before... */
#define COLETOR_STARTLES 3     /* ...and after this many a lamp in hand no longer startles it at all */
/* The ambush: before the stalk, the pack
 * prowls. One shows itself on purpose, ahead of where the player looks
 * (the bait), keeping off; the others go round to where the player would
 * run from it and wait there out of their sight, behind a hill or a tree.
 * It springs (the stalk, its call heard: the warning) when the player
 * comes near one that waits, sees one, or the prowl runs out. */
#define COLETOR_PROWL 14.0f    /* seconds they prowl at most (and up to four more) */
#define COLETOR_BAIT 13.0f     /* how far ahead of the player the bait shows itself */
#define COLETOR_LURE 8.0f      /* nearer than this, the bait backs off */
#define COLETOR_AMBUSH 9.0f    /* how far past the player, away from the bait, the others wait */
#define COLETOR_SPRING 5.0f    /* the player this near one that waits: the ambush springs */
#define COLETOR_SEEN 16.0f     /* one in the open this near, in front of the player, is seen */
#define COLETOR_EMERGE 2.5f    /* seconds it takes to come out of the mist, or to go back into it */
#define COLETOR_GLIMPSE 0.4f   /* how much the mist hides the bait while it prowls (a shape in it) */
#define COLETOR_SHADOW 0.75f   /* ...and the others, waiting in it */
enum { HUNT_NO, HUNT_YES, HUNT_BAIT, HUNT_HIDE, HUNT_KINDS }; /* not hunting; stalking or running in; prowling, shown; prowling, hidden */

static void spawn_puff(float x, float y, float z, const float* color, int count, uint32_t tick);

/* Whoever sends the game to other players (net.c) hears of each burst of
 * particles here, to have it made again on their screens: block < 0 for a
 * puff of [color], else the block that broke at x, y, z. */
static void (*particles_tap)(float x, float y, float z, const float* color, int count, int block, uint32_t tick);
/* The dimension this machine's screen shows: a burst in another is only
 * passed on, not made here. */
static int shown_dim;

/* Where the block at bx, by, bz is solid right at x, z, if it is: up to
 * *top (a block cut into a shape reaches only as high as its shape there;
 * one hanging upside down is solid up to the top of its cell). */
static int solid_under(int bx, int by, int bz, float x, float z, float* top) {
    if (!is_solid(block_at(bx, by, bz))) return 0;
    int f = form_at(bx, by, bz);
    float lo, hi, lx = x - bx, lz = z - bz;
    if (FORM_SHAPE(f) == SHAPE_CUBE && !form_carved(f)) hi = 1;
    else if (!cell_span(bx, by, bz, lx, lz, lx, lz, &lo, &hi)) return 0;
    *top = by + hi;
    return 1;
}

/* Top of the highest solid block at or below height y in column x, z. */
static float ground_below(float x, float y, float z) {
    int bx = (int)floorf(x), bz = (int)floorf(z);
    float top;
    for (int by = (int)floorf(y + 0.5f); by >= 0; by--)
        if (solid_under(bx, by, bz, x, z, &top)) return top;
    return 0;
}

/* Whether a creature at height y walks up onto what is at x, z in the
 * cell at its feet (a block cut into a shape, low enough there), instead
 * of hopping or turning. */
static int walks_up(float x, float y, float z, int feet) {
    int bx = (int)floorf(x), bz = (int)floorf(z);
    float top;
    if (FORM_SHAPE(form_at(bx, feet, bz)) == SHAPE_CUBE || (form_at(bx, feet, bz) & FORM_FLIP)) return 0;
    return !solid_under(bx, feet, bz, x, z, &top) || top - y <= 0.6f;
}

/* Whether a lamp is within r blocks (a box) of x, y, z. Cheap away from lamps. */
static int lamp_near(float x, float y, float z, int r) {
    int bx = (int)floorf(x), by = (int)floorf(y), bz = (int)floorf(z), any = 0;
    for (int i = (bx - r) / CHUNK; i <= (bx + r) / CHUNK && !any; i++)
        for (int j = (bz - r) / CHUNK; j <= (bz + r) / CHUNK && !any; j++)
            if (i >= 0 && j >= 0 && i < CHUNKS && j < CHUNKS && slot_seen(this_dim, i, j)->lamps) any = 1;
    if (!any) return 0;
    for (int dx = -r; dx <= r; dx++)
        for (int dy = -r / 2; dy <= r / 2; dy++)
            for (int dz = -r; dz <= r; dz++)
                if (gives_light(block_at(bx + dx, by + dy, bz + dz)) && block_at(bx + dx, by + dy, bz + dz) != LUME) return 1; /* the pedra-lume is too faint to drive them off */
    return 0;
}

static void spawn_creatures(int count) {
    creature_count = 0;
    for (int tries = 0; creature_count < count && tries < count * 50; tries++) {
        int x = 2 + (int)(rand01(tries, 11, 3) * (WX - 4)), z = 2 + (int)(rand01(tries, 13, 5) * (WZ - 4));
        int y = scan_from(x, z, WY - 1);
        while (y > 0 && block_at(x, y, z) == AIR) y--;
        if (block_at(x, y, z) != GRASS) continue;
        Creature* c = &creatures[creature_count++];
        memset(c, 0, sizeof(*c));
        c->x = x + 0.5f;
        c->z = z + 0.5f;
        c->y = y + 1.0f;
        c->yaw = c->target_yaw = rand01(tries, 17, 7) * 6.2832f;
        c->color = creature_count % 6;
        c->timer = rand01(tries, 19, 9) * 3;
        c->kind = KIND_PEACEFUL;
        c->animal = creature_count % 3; /* as many sheep and hens as beasts */
        c->grows = c->animal == ANIMAL_HEN ? HEN_LAYS * rand01(tries, 23, 11) : 0;
        c->alive = 1;
    }
}

/* Peaceful creatures taken in the night come back by day, far from the player. */
/* A hunted creature comes back now and then, by day, away from every player. */
static void respawn_creatures(float dt, int is_night, uint32_t tick) {
    static float timer = 15;
    if (is_night || (timer -= dt) > 0) return;
    timer = 15;
    for (int i = 0; i < creature_count; i++) {
        Creature* c = &creatures[i];
        if (c->alive) continue;
        int x = 2 + (int)(rand01((int)tick, i, 61) * (WX - 4)), z = 2 + (int)(rand01((int)tick, i, 63) * (WZ - 4));
        const Player* near = &nearest_seat(x, z)->body;
        float dx = x - near->x, dz = z - near->z;
        if (dx * dx + dz * dz < 24 * 24) return;
        int y = scan_from(x, z, WY - 1);
        while (y > 0 && block_at(x, y, z) == AIR) y--;
        if (block_at(x, y, z) != GRASS) return;
        int color = c->color, animal = c->animal;
        memset(c, 0, sizeof *c);
        c->x = x + 0.5f;
        c->y = y + 1.0f;
        c->z = z + 0.5f;
        c->color = color;
        c->animal = animal;
        c->grows = animal == ANIMAL_HEN ? HEN_LAYS : 0;
        c->kind = KIND_PEACEFUL;
        c->alive = 1;
        return;
    }
}

static float wrap_angle(float a) {
    while (a > 3.14159265f) a -= 6.2831853f;
    while (a < -3.14159265f) a += 6.2831853f;
    return a;
}

/* ---- The body ---------------------------------------------------------- */

/* How much of the world a creature's body takes: half its width and half
 * its length about its middle, and its height in blocks. A Coletor is a
 * box a little narrower than its legs' spread (its model is 2.3 blocks
 * each way and 2 tall); a peaceful one is a point. */
#define COLETOR_HALF_W 0.9f
#define COLETOR_HALF_L 1.0f
#define BODY_POINTS 9
static void creature_body(const Creature* c, float* hw, float* hl, int* tall) {
    int n = c->kind == KIND_NIGHT && !script_coletor_classic;
    *hw = n ? COLETOR_HALF_W : 0;
    *hl = n ? COLETOR_HALF_L : 0;
    *tall = n ? 2 : 1;
}

/* The points of the body at x, z facing yaw that the blocks are tested at:
 * its middle, then its front row, its sides and its back row (a point: the
 * middle alone). Returns how many. */
static int body_points(const Creature* c, float x, float z, float yaw, float (*p)[2]) {
    float hw, hl;
    int tall, n = 1;
    creature_body(c, &hw, &hl, &tall);
    p[0][0] = x, p[0][1] = z;
    if (hw <= 0 && hl <= 0) return 1;
    float fx = sinf(yaw), fz = -cosf(yaw), sx = -fz, sz = fx;
    for (int a = 1; a >= -1; a--)
        for (int b = -1; b <= 1; b++)
            if (a || b) p[n][0] = x + fx * hl * a + sx * hw * b, p[n][1] = z + fz * hl * a + sz * hw * b, n++;
    return n;
}

/* Whether the body has room at x, z with its feet at y, facing yaw: nothing
 * solid from its feet (what it walks up onto aside) to its head. *low (if
 * asked) is set when what is in its way is only at its feet, a step it might
 * hop onto. lead: only its middle and front row (the body already presses
 * into something behind or beside it, after a turn: it may still go on). */
static int body_room(const Creature* c, float x, float y, float z, float yaw, int lead, int* low) {
    float p[BODY_POINTS][2], hw, hl;
    int tall, n = body_points(c, x, z, yaw, p);
    creature_body(c, &hw, &hl, &tall);
    if (lead && n > 4) n = 4;
    int feet = (int)floorf(y + 0.1f), head = (int)floorf(y + tall - 0.05f), step = 0;
    if (low) *low = 0;
    for (int k = 0; k < n; k++) {
        int bx = (int)floorf(p[k][0]), bz = (int)floorf(p[k][1]);
        if (p[k][0] < 1 || p[k][1] < 1 || p[k][0] > WX - 1 || p[k][1] > WZ - 1) return 0;
        for (int h = feet + 1; h <= head; h++)
            if (is_solid(block_at(bx, h, bz))) return 0;
        if (is_solid(block_at(bx, feet, bz)) && !walks_up(p[k][0], y, p[k][1], feet)) step = 1;
    }
    if (low) *low = step;
    return !step;
}

/* The ground under the body at x, z (feet near y, facing yaw): the highest
 * under any of its points, none of them higher than a step it walks up
 * (a block that comes into its body does not lift it on top). */
static float body_ground(const Creature* c, float x, float y, float z, float yaw) {
    float p[BODY_POINTS][2], best = 0;
    int n = body_points(c, x, z, yaw, p);
    for (int k = 0; k < n; k++) {
        float g = ground_below(p[k][0], y, p[k][1]);
        if (g > best && g <= y + 0.6f) best = g;
    }
    return best;
}

/* A heading near want the body may go along (a block and a half of room
 * ahead, no water under it), the nearest to want of sixteen; want itself
 * when none is. */
static float free_heading(const Creature* c, float want) {
    for (int k = 0; k < 16; k++) {
        float a = want + ((k + 1) / 2) * (k & 1 ? 0.3927f : -0.3927f);
        float x = c->x + sinf(a) * 1.5f, z = c->z - cosf(a) * 1.5f;
        int low, feet = (int)floorf(c->y + 0.1f);
        if (block_at((int)floorf(x), feet - 1, (int)floorf(z)) == WATER || block_at((int)floorf(x), feet, (int)floorf(z)) == WATER) continue;
        if (body_room(c, x, c->y, z, a, 1, &low) || (low && body_room(c, x, c->y + 1, z, a, 1, NULL))) return a;
    }
    return want;
}

/* The heading from x, z to the nearest dry ground near height y (sixteen
 * headings, out to nine blocks), the nearest to yaw first; yaw when none. */
static float shore_yaw(float x, float y, float z, float yaw) {
    int feet = (int)floorf(y + 0.1f);
    for (int r = 1; r <= 9; r += 2)
        for (int k = 0; k < 16; k++) {
            float a = yaw + ((k + 1) / 2) * (k & 1 ? 0.3927f : -0.3927f);
            int bx = (int)floorf(x + sinf(a) * r), bz = (int)floorf(z - cosf(a) * r);
            for (int h = feet + 2; h >= feet - 2 && h >= 0; h--) {
                int b = block_at(bx, h, bz);
                if (b == WATER) break;
                if (is_solid(b)) {
                    if (!is_solid(block_at(bx, h + 1, bz))) return a;
                    break;
                }
            }
        }
    return yaw;
}

/* Out of a block that came into it (put there, or a shape it fell into):
 * towards the nearest cell beside it with room, never up onto it. Returns
 * 0 when none has room (then it climbs out, as before). */
static int body_push_out(Creature* c, float dt, int feet) {
    int cx = (int)floorf(c->x), cz = (int)floorf(c->z);
    for (int k = 0; k < 8; k++) {
        static const int around[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, 1}, {1, -1}, {-1, -1}};
        int bx = cx + around[k][0], bz = cz + around[k][1];
        if (is_solid(block_at(bx, feet, bz)) || is_solid(block_at(bx, feet + 1, bz))) continue;
        float gx = bx + 0.5f - c->x, gz = bz + 0.5f - c->z, gd = sqrtf(gx * gx + gz * gz), move = 3.0f * dt;
        if (move > gd) move = gd;
        c->x += gx / gd * move, c->z += gz / gd * move;
        c->vy = 0;
        return 1;
    }
    return 0;
}

/* Turns towards target_yaw and moves at speed, its body tested against the
 * blocks at its feet and at its head: hops up single blocks it has room
 * over, turns back from the world's edge and from water, and in water swims
 * (slower, its back above it) to the nearest dry ground. Then it stands on
 * the ground under its body. */
/* How a Coletor first walked (a mod brings it back: set("coletor_classic", 1),
 * scripts.c): a point that hops onto a step or turns where something is in
 * its way, and nothing more. Returns 1 when it walked into something. */
static int step_creature_classic(Creature* c, float dt) {
    int bumped = 0;
    c->yaw += wrap_angle(c->target_yaw - c->yaw) * (dt * 4 < 1 ? dt * 4 : 1);
    float nx = c->x + sinf(c->yaw) * c->speed * dt, nz = c->z - cosf(c->yaw) * c->speed * dt;
    int feet = (int)floorf(c->y + 0.1f);
    int ahead = block_at((int)floorf(nx), feet, (int)floorf(nz));
    if (nx < 1 || nz < 1 || nx > WX - 1 || nz > WZ - 1 || ahead == WATER ||
        block_at((int)floorf(nx), feet - 1, (int)floorf(nz)) == WATER) {
        c->target_yaw = c->yaw + 3.1416f; /* turn back from edges and water */
        c->timer = 1.5f;
    } else if (is_solid(ahead) && !walks_up(nx, c->y, nz, feet)) {
        int room = 1; /* room above the step for its height */
        for (int k = 1; k <= 2; k++) room &= !is_solid(block_at((int)floorf(nx), feet + k, (int)floorf(nz)));
        if (c->on_ground && room) {
            c->vy = 6.5f; /* hop up one block */
            c->on_ground = 0;
        } else {
            c->target_yaw = c->yaw + 1.6f;
            bumped = 1;
        }
    } else {
        c->x = nx;
        c->z = nz;
    }
    c->vy -= 20.0f * dt;
    c->y += c->vy * dt;
    float ground = ground_below(c->x, c->y, c->z);
    if (c->y <= ground) {
        c->y = ground;
        c->vy = 0;
        c->on_ground = 1;
    } else {
        c->on_ground = 0;
    }
    if (c->speed > 0) c->phase += dt * c->speed * 8;
    return bumped;
}

/* Returns 1 when it walked into something and had to turn. */
static int step_creature(Creature* c, float dt) {
    if (script_coletor_classic && c->kind == KIND_NIGHT) return step_creature_classic(c, dt);
    int bumped = 0;
    int feet = (int)floorf(c->y + 0.1f), cx = (int)floorf(c->x), cz = (int)floorf(c->z);
    int wet = block_at(cx, feet, cz) == WATER;
    if (!wet && is_solid(block_at(cx, feet, cz)) && !walks_up(c->x, c->y, c->z, feet) && body_push_out(c, dt, feet)) return 0;
    if (wet) c->target_yaw = shore_yaw(c->x, c->y, c->z, c->target_yaw);
    c->yaw += wrap_angle(c->target_yaw - c->yaw) * (dt * 4 < 1 ? dt * 4 : 1);
    float speed = c->speed * (wet ? 0.6f : 1), fx = sinf(c->yaw), fz = -cosf(c->yaw), hw, hl;
    int tall;
    creature_body(c, &hw, &hl, &tall);
    float nx = c->x + fx * speed * dt, nz = c->z + fz * speed * dt, ax = nx + fx * (hl + 0.3f), az = nz + fz * (hl + 0.3f);
    int abx = (int)floorf(ax), abz = (int)floorf(az), low = 0;
    int lead = !body_room(c, c->x, c->y, c->z, c->yaw, 0, NULL); /* pressed into something after a turn: only its front counts */
    if (nx < 1 || nz < 1 || nx > WX - 1 || nz > WZ - 1 ||
        (!wet && (block_at(abx, feet, abz) == WATER || block_at(abx, feet - 1, abz) == WATER))) {
        c->target_yaw = c->yaw + 3.1416f; /* turn back from edges and water */
        c->timer = 1.5f;
    } else if (speed > 0 && !body_room(c, nx, c->y, nz, c->yaw, lead, &low)) {
        if (low && (c->on_ground || wet) && body_room(c, nx, c->y + 1, nz, c->yaw, lead, NULL)) {
            c->vy = 6.5f; /* hop up one block */
            c->on_ground = 0;
        } else {
            c->target_yaw = c->yaw + 1.6f;
            bumped = 1;
        }
    } else {
        c->x = nx;
        c->z = nz;
    }
    float ground = body_ground(c, c->x, c->y, c->z, c->yaw);
    if (wet && c->vy <= 0) { /* afloat: its back above the water */
        int top = feet;
        while (top < WY - 1 && block_at(cx, top + 1, cz) == WATER) top++;
        float afloat = top + 1 - (c->kind == KIND_NIGHT ? 0.6f : 0.4f);
        c->y = c->y < afloat ? fminf(afloat, c->y + 2.0f * dt) : afloat;
        if (c->y < ground) c->y = ground;
        c->vy = 0;
        c->on_ground = 1;
    } else {
        c->vy -= 20.0f * dt;
        c->y += c->vy * dt;
        if (c->y <= ground) {
            c->y = ground;
            c->vy = 0;
            c->on_ground = 1;
        } else {
            c->on_ground = 0;
        }
    }
    if (speed > 0) c->phase += dt * speed * 8;
    return bumped;
}

/* ---- The stumble ------------------------------------------------------
 * A Coletor that walks into what is in its way STUMBLE_BUMPS times in a
 * row, each within BUMP_SPAN of the one before, has stumbled; whoever sees
 * it (near, looking its way, the Coletor out of the mist) gets the world's
 * hidden achievement, once (GOAL_STUMBLE). Only the classic walk (a mod's)
 * stumbles: the walk of today, walking into something, holds its turn a
 * moment and its way keeps out of that place (BUMP_TURN, way_keep_out). */
#define STUMBLE_BUMPS 6
#define BUMP_SPAN 1.5f
#define BUMP_TURN 0.5f /* how long the turn after a bump holds, in the walk of today */
#define STUMBLE_SEEN 20.0f

static int sight_clear(float ex, float ey, float ez, float tx, float ty, float tz);

static void stumble_seen(const Creature* c) {
    if (goal_flags & GOAL_STUMBLE) return;
    for (int k = 0; k < MAX_PLAYERS; k++) {
        Seat* s = &seats[k];
        if (!seat_here(s) || s->grab_by >= 0 || c->hidden > 0.5f) continue;
        float dx = c->x - s->body.x, dy = c->y + 1 - (s->body.y + EYE_HEIGHT), dz = c->z - s->body.z;
        float d = sqrtf(dx * dx + dy * dy + dz * dz);
        if (d > STUMBLE_SEEN || d < 0.5f) continue;
        float lx = cosf(s->body.pitch) * sinf(s->body.yaw), ly = sinf(s->body.pitch), lz = -cosf(s->body.pitch) * cosf(s->body.yaw);
        if ((dx * lx + dy * ly + dz * lz) / d < 0.75f) continue; /* not looking its way */
        float ey = s->body.y + EYE_HEIGHT; /* its middle or its head in sight */
        if (!sight_clear(s->body.x, ey, s->body.z, c->x, c->y + 1, c->z) && !sight_clear(s->body.x, ey, s->body.z, c->x, c->y + 1.8f, c->z))
            continue;
        goal_flags |= GOAL_STUMBLE;
        world_changed = 1;
        Seat* was = me;
        me = s; /* theirs to hear */
        play_sound(SND_ACHIEVEMENT, 0.8f, 0, 1.0f);
        me = was;
        printf("blocks: a Coletor stumbled in sight: the hidden achievement\n");
        return;
    }
}

/* ---- Ways: how a hunting Coletor gets round what is in its way ----------- */

/* Where it is going, when a straight line is not walkable: a short path
 * over the columns round it (a square of WAY_SIDE), looked for in at most
 * WAY_LOOKS columns, one search a step in each place and again only after
 * WAY_AGAIN; without water, caves, sanctuaries or the place it last got
 * stuck at (kept out of for WAY_STUCK). Too far to reach in the square, it
 * goes to the nearest place it found. */
#define WAY_SIDE 32
#define WAY_LOOKS 256
#define WAY_AGAIN 1.0f
#define WAY_STUCK 12.0f
#define WAY_LINE 12.0f /* how far ahead a straight line is looked along */

/* A column to keep out of for a while: where it got stuck or walked into. */
static void way_keep_out(NightWay* w, int x, int z) {
    for (int k = 0; k < WAY_STUCK_CELLS; k++)
        if (w->stuck[k][0] == x && w->stuck[k][1] == z) {
            w->stuck_for = WAY_STUCK;
            return;
        }
    w->stuck[w->stuck_next][0] = x, w->stuck[w->stuck_next][1] = z;
    w->stuck_next = (w->stuck_next + 1) % WAY_STUCK_CELLS;
    w->stuck_for = WAY_STUCK;
}

/* What a search has learned of each column of its square (way_search),
 * so that what is dear to ask (a sanctuary, under the ground) is asked
 * once a column: calm 0 not asked, 1 not, 2 a sanctuary; earth the same,
 * for the feet height earth_f. */
static struct {
    uint8_t calm[WAY_SIDE * WAY_SIDE], earth[WAY_SIDE * WAY_SIDE];
    int16_t earth_f[WAY_SIDE * WAY_SIDE];
} way_known;

/* Where a body tall blocks high stands in column x, z coming from feet
 * height y: its feet's height, from a block up to three down, or -1 (a
 * wall, water, no room, a cave, a sanctuary, where it got stuck). Its body
 * is wider than a column: the four columns beside it have room at its
 * head's height too (a step at its feet it walks over; a wall it does
 * not), so the way never goes through a gap narrower than three blocks.
 * [known] is the column's place in the search's square, or -1 outside a
 * search. */
static int way_stand_known(const NightWay* w, int x, int y, int z, int tall, int known) {
    if (x < 1 || z < 1 || x >= WX - 1 || z >= WZ - 1) return -1;
    if (w && w->stuck_for > 0)
        for (int k = 0; k < WAY_STUCK_CELLS; k++)
            if (x == w->stuck[k][0] && z == w->stuck[k][1]) return -1;
    for (int f = y + 1; f >= y - 3 && f >= 1; f--) {
        int below = block_at(x, f - 1, z);
        if (below == WATER) return -1;
        if (!is_solid(below)) continue;
        for (int h = 0; h < tall; h++) {
            int b = block_at(x, f + h, z);
            if (is_solid(b) || b == WATER) return -1;
        }
        if (is_solid(block_at(x + 1, f + 1, z)) || is_solid(block_at(x - 1, f + 1, z)) || is_solid(block_at(x, f + 1, z + 1)) ||
            is_solid(block_at(x, f + 1, z - 1)))
            return -1;
        if (known < 0) return calm_at(x + 0.5f, z + 0.5f) || (at_home && under_earth(x + 0.5f, f + 0.5f, z + 0.5f)) ? -1 : f;
        if (!way_known.calm[known]) way_known.calm[known] = calm_at(x + 0.5f, z + 0.5f) ? 2 : 1;
        if (way_known.calm[known] == 2) return -1;
        if (at_home) {
            if (!way_known.earth[known] || way_known.earth_f[known] != f)
                way_known.earth[known] = under_earth(x + 0.5f, f + 0.5f, z + 0.5f) ? 2 : 1, way_known.earth_f[known] = (int16_t)f;
            if (way_known.earth[known] == 2) return -1;
        }
        return f;
    }
    return -1;
}

static int way_stand(const NightWay* w, int x, int y, int z, int tall) { return way_stand_known(w, x, y, z, tall, -1); }

/* Whether the straight way from the Coletor to gx, gz (as far as WAY_LINE)
 * is walkable column by column. */
static int way_line(const Creature* c, const NightWay* w, float gx, float gz) {
    float dx = gx - c->x, dz = gz - c->z, d = sqrtf(dx * dx + dz * dz);
    if (d < 0.5f) return 1;
    if (d > WAY_LINE) d = WAY_LINE;
    int h = (int)floorf(c->y + 0.1f), lx = (int)floorf(c->x), lz = (int)floorf(c->z);
    float ux = dx / sqrtf(dx * dx + dz * dz), uz = dz / sqrtf(dx * dx + dz * dz);
    for (float t = 0.5f; t <= d; t += 0.5f) {
        int x = (int)floorf(c->x + ux * t), z = (int)floorf(c->z + uz * t);
        if (x == lx && z == lz) continue;
        int f = way_stand(w, x, h, z, 2);
        if (f < 0 || (f > h && is_solid(block_at(lx, h + 2, lz)))) return 0;
        lx = x, lz = z, h = f;
    }
    return 1;
}

/* The search's columns, kept between searches (one at a time). */
static struct {
    float g[WAY_SIDE * WAY_SIDE];
    int16_t from[WAY_SIDE * WAY_SIDE], stand[WAY_SIDE * WAY_SIDE];
    uint8_t state[WAY_SIDE * WAY_SIDE]; /* 0 not seen, 1 open, 2 done, 3 no room (from the height in stand) */
    int heap[WAY_LOOKS * 8 + 8], count;
    float f[WAY_SIDE * WAY_SIDE];
} way_grid;

static void way_push(int k) {
    int i = way_grid.count++;
    way_grid.heap[i] = k;
    while (i > 0 && way_grid.f[way_grid.heap[(i - 1) / 2]] > way_grid.f[way_grid.heap[i]]) {
        int p = (i - 1) / 2, t = way_grid.heap[p];
        way_grid.heap[p] = way_grid.heap[i], way_grid.heap[i] = t, i = p;
    }
}

static int way_pop(void) {
    int top = way_grid.heap[0], i = 0;
    way_grid.heap[0] = way_grid.heap[--way_grid.count];
    for (;;) {
        int l = 2 * i + 1, r = l + 1, m = i;
        if (l < way_grid.count && way_grid.f[way_grid.heap[l]] < way_grid.f[way_grid.heap[m]]) m = l;
        if (r < way_grid.count && way_grid.f[way_grid.heap[r]] < way_grid.f[way_grid.heap[m]]) m = r;
        if (m == i) break;
        int t = way_grid.heap[m];
        way_grid.heap[m] = way_grid.heap[i], way_grid.heap[i] = t, i = m;
    }
    return top;
}

/* A short path for the Coletor c to gx, gz into w (its steps, from the
 * first after where it stands); none when there is no way at all. */
static void way_search(const Creature* c, NightWay* w, float gx, float gz) {
    int sx = (int)floorf(c->x), sz = (int)floorf(c->z), ox = sx - WAY_SIDE / 2, oz = sz - WAY_SIDE / 2;
    int tx = (int)floorf(gx) - ox, tz = (int)floorf(gz) - oz;
    tx = tx < 0 ? 0 : tx >= WAY_SIDE ? WAY_SIDE - 1 : tx;
    tz = tz < 0 ? 0 : tz >= WAY_SIDE ? WAY_SIDE - 1 : tz;
    memset(way_grid.state, 0, sizeof way_grid.state);
    memset(way_known.calm, 0, sizeof way_known.calm);
    memset(way_known.earth, 0, sizeof way_known.earth);
    way_grid.count = 0;
    int start = (WAY_SIDE / 2) * WAY_SIDE + WAY_SIDE / 2, best = start, looked = 0;
    float best_h = 1e30f;
    way_grid.g[start] = 0;
    way_grid.stand[start] = (int16_t)floorf(c->y + 0.1f);
    way_grid.from[start] = -1;
    way_grid.f[start] = 0;
    way_grid.state[start] = 1;
    way_push(start);
    w->steps = w->at = 0;
    while (way_grid.count && looked < WAY_LOOKS) {
        int k = way_pop();
        if (way_grid.state[k] == 2) continue;
        way_grid.state[k] = 2;
        looked++;
        int x = k % WAY_SIDE, z = k / WAY_SIDE, h = way_grid.stand[k];
        float ex = (float)abs(x - tx), ez = (float)abs(z - tz), left = fmaxf(ex, ez) + 0.414f * fminf(ex, ez);
        if (left < best_h) best_h = left, best = k;
        if (x == tx && z == tz) break;
        int room_up = !is_solid(block_at(ox + x, h + 2, oz + z)); /* a hop up needs room over its head */
        int open[8];
        for (int n = 0; n < 8; n++) {
            static const int around[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, 1}, {1, -1}, {-1, -1}};
            int nx = x + around[n][0], nz = z + around[n][1];
            open[n] = 0;
            if (nx < 0 || nz < 0 || nx >= WAY_SIDE || nz >= WAY_SIDE) continue;
            if (n >= 4 && (!open[around[n][0] > 0 ? 0 : 1] || !open[around[n][1] > 0 ? 2 : 3])) continue; /* no corner cut */
            int j = nz * WAY_SIDE + nx;
            if (way_grid.state[j] == 2) { open[n] = 1; continue; }
            /* A column already opened is where it was found to stand: within
             * a step up or three down from here, it is not looked at again. */
            if (way_grid.state[j] == 3 && way_grid.stand[j] == h) continue; /* no room there, from this height either */
            int f = way_grid.state[j] == 1 ? (way_grid.stand[j] <= h + 1 && way_grid.stand[j] >= h - 3 ? way_grid.stand[j] : -1)
                                           : way_stand_known(w, ox + nx, h, oz + nz, 2, j);
            if (f < 0 && way_grid.state[j] != 1) way_grid.state[j] = 3, way_grid.stand[j] = (int16_t)h;
            if (f < 0 || (f > h && !room_up)) continue;
            open[n] = 1;
            float g = way_grid.g[k] + (n < 4 ? 1.0f : 1.414f) + (f != h ? 0.5f : 0);
            if (way_grid.state[j] == 1 && g >= way_grid.g[j]) continue;
            float dx = (float)abs(nx - tx), dz = (float)abs(nz - tz);
            way_grid.g[j] = g;
            way_grid.f[j] = g + fmaxf(dx, dz) + 0.414f * fminf(dx, dz);
            way_grid.from[j] = (int16_t)k;
            way_grid.stand[j] = (int16_t)f;
            way_grid.state[j] = 1;
            if (way_grid.count < (int)(sizeof way_grid.heap / sizeof way_grid.heap[0])) way_push(j);
        }
    }
    int chain[WAY_SIDE * WAY_SIDE], n = 0;
    for (int k = best; k != start && k >= 0 && n < WAY_SIDE * WAY_SIDE; k = way_grid.from[k]) chain[n++] = k;
    for (int k = 0; k < n && w->steps < WAY_STEPS; k++) {
        int at = chain[n - 1 - k];
        w->step[w->steps][0] = (int16_t)(ox + at % WAY_SIDE), w->step[w->steps][1] = (int16_t)(oz + at / WAY_SIDE);
        w->steps++;
    }
    w->goal[0] = (int)floorf(gx), w->goal[1] = (int)floorf(gz);
}

/* The hunting Coletor i (c) has set its heading to the place gx, gz: if a
 * straight line there is not walkable, its heading follows a short path
 * instead; where it does not move for a second it remembers and keeps out
 * of for a while; with no path, the free heading nearest to where it goes. */
static void night_steer(Creature* c, int i, float gx, float gz, float dt, int look) {
    NightWay* w = &night_way[i];
    w->aim[0] = gx, w->aim[1] = gz;
    if (w->stuck_for > 0) w->stuck_for -= dt;
    w->again -= dt;
    w->moved_check -= dt;
    if (w->moved_check <= 0) {
        float mx = c->x - w->was[0], mz = c->z - w->was[1];
        if (c->speed > 0.5f && mx * mx + mz * mz < 0.3f * 0.3f) { /* stuck: keep out of what is in front of it */
            way_keep_out(w, (int)floorf(c->x + sinf(c->yaw) * (COLETOR_HALF_L + 0.5f)),
                         (int)floorf(c->z - cosf(c->yaw) * (COLETOR_HALF_L + 0.5f)));
            w->direct = 0;
            w->steps = w->at = 0;
            w->again = 0;
        }
        w->moved_check = 1.0f;
        w->was[0] = c->x, w->was[1] = c->z;
    }
    if (w->turn_for > 0) { /* turning away from what it walked into */
        w->turn_for -= dt;
        c->target_yaw = w->turn_yaw;
        return;
    }
    if (look) w->direct = way_line(c, w, gx, gz);
    if (w->direct) {
        w->steps = w->at = 0;
        return;
    }
    int far = abs((int)floorf(gx) - w->goal[0]) + abs((int)floorf(gz) - w->goal[1]) > 3;
    if ((w->at >= w->steps || far) && w->again <= 0 && !creatures_in[here_i].searched) {
        creatures_in[here_i].searched = 1;
        w->again = WAY_AGAIN;
        way_search(c, w, gx, gz);
    }
    while (w->at < w->steps) {
        float sx = w->step[w->at][0] + 0.5f - c->x, sz = w->step[w->at][1] + 0.5f - c->z;
        if (sx * sx + sz * sz < 0.7f * 0.7f) {
            w->at++;
            continue;
        }
        c->target_yaw = atan2f(sx, -sz);
        return;
    }
    c->target_yaw = free_heading(c, c->target_yaw);
}

/* Makes c run away from x, z for a while. */
static void scare(Creature* c, float x, float z, float seconds) {
    c->target_yaw = atan2f(c->x - x, -(c->z - z));
    c->flee = seconds;
    c->speed = c->kind == KIND_NIGHT ? 3.0f : 3.4f;
}

static void update_creatures(float dt, uint32_t tick) {
    static SeatsHere here; /* the players do not move while the creatures do */
    seats_gather(&here);
    for (int i = 0; i < creature_count; i++) {
        Creature* c = &creatures[i];
        if (!c->alive) continue;
        const Player* near = &nearest_gathered(&here, c->x, c->z)->body;
        float px = near->x, pz = near->z, dx = c->x - px, dz = c->z - pz;
        /* Bumping into one sends it running. */
        if (c->flee <= 0 && dx * dx + dz * dz < 0.8f) scare(c, px, pz, 2.0f);
        if (c->flee > 0) {
            c->flee -= dt;
            if (c->flee <= 0) c->timer = 0;
        } else {
            c->timer -= dt;
            if (c->timer <= 0) { /* wander somewhere else, or rest */
                float r = rand01(i, (int)tick, 23);
                c->target_yaw = c->yaw + (r - 0.5f) * 4.0f;
                c->speed = r < 0.25f ? 0 : 0.6f + 1.2f * rand01(i, (int)tick, 29);
                c->timer = 1.0f + 3.0f * rand01(i, (int)tick, 31);
            }
        }
        /* A sheep's wool grows back; a hen lays, with someone near and few eggs lying about already. */
        if (c->grows > 0 && (c->grows -= dt) <= 0) {
            c->grows = 0;
            if (c->animal == ANIMAL_HEN) {
                int eggs = 0;
                for (int k = 0; k < MAX_DROPS; k++)
                    eggs += drops[k].n && drops[k].thing == EGG && (drops[k].x - c->x) * (drops[k].x - c->x) + (drops[k].z - c->z) * (drops[k].z - c->z) < HEN_NEAR * HEN_NEAR;
                if (at_home && dx * dx + dz * dz < HEN_NEAR * HEN_NEAR && eggs < EGGS_AROUND) drop_thing(EGG, 1, c->x, c->y + 0.2f, c->z);
                c->grows = HEN_LAYS * (1 + 0.5f * rand01(i, (int)tick, 37));
            }
        }
        step_creature(c, dt);
    }
}

/* Whether nothing stands between the eye at ex, ey, ez and tx, ty, tz:
 * a solid block or leaves hide what is behind them. */
static int sight_clear(float ex, float ey, float ez, float tx, float ty, float tz) {
    float dx = tx - ex, dy = ty - ey, dz = tz - ez, len = sqrtf(dx * dx + dy * dy + dz * dz);
    int n = (int)(len * 2);
    for (int k = 1; k < n; k++) {
        float f = (float)k / (float)n;
        int b = block_at((int)floorf(ex + dx * f), (int)floorf(ey + dy * f), (int)floorf(ez + dz * f));
        if (is_solid(b) || b == LEAVES) return 0;
    }
    return 1;
}

/* Where near x, z a Coletor (its feet at height at) waiting in ambush
 * stands out of sight of the player prey (a hill, a tree between them),
 * into *wx, *wz, *wy (its feet): the first of a few places round it that
 * hides one and has ground to stand on that it can reach, at most a block
 * above its feet (never a roof over its head). Returns 0 when none does
 * (it waits at x, z all the same). */
static int ambush_spot(const Seat* prey, float at, float x, float z, float* wx, float* wy, float* wz) {
    float ex = prey->body.x, ey = prey->body.y + EYE_HEIGHT, ez = prey->body.z;
    for (int k = 0; k < 9; k++) {
        float a = k * 0.7854f, r = k ? 2.5f : 0;
        int bx = (int)floorf(x + sinf(a) * r), bz = (int)floorf(z - cosf(a) * r);
        if (bx < 1 || bz < 1 || bx >= WX - 1 || bz >= WZ - 1) continue;
        int y = (int)floorf(at + 0.1f); /* from the block over its feet down: a roof above is not a place */
        if (y >= WY - 3) y = WY - 3;
        while (y > 0 && !is_solid(block_at(bx, y, bz))) y--;
        int b = block_at(bx, y, bz);
        if (b == WATER || b == LEAVES || is_solid(block_at(bx, y + 1, bz)) || is_solid(block_at(bx, y + 2, bz)) ||
            calm_at(bx + 0.5f, bz + 0.5f) || fabsf(y + 1.0f - prey->body.y) > 6)
            continue;
        if (sight_clear(ex, ey, ez, bx + 0.5f, y + 1.6f, bz + 0.5f)) continue; /* the player would see it there */
        *wx = bx + 0.5f, *wy = y + 1.0f, *wz = bz + 0.5f;
        return 1;
    }
    return 0;
}

/* The ambush springs: the whole pack stalks, its call heard (step.c), then runs in. */
static void pack_spring(int pack) {
    for (int m = 0; m < MAX_NIGHT; m++) {
        Creature* o = &night[m];
        if (!o->alive || o->pack != pack || o->hunting == HUNT_YES) continue;
        o->hunting = HUNT_YES;
        o->warn = COLETOR_STALK;
    }
}

/* The player a night creature at x, z goes for: the nearest one who is not
 * in a shelter (a closed, lit room, where they cannot be found or reached),
 * or the nearest one at all when every player is sheltered. */
static Seat* night_target(float x, float z) {
    Seat *open = NULL, *any = NULL;
    float open_d = 1e30f, any_d = 1e30f;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Seat* s = &seats[i];
        if (!seat_here(s)) continue;
        float dx = s->body.x - x, dz = s->body.z - z, d = dx * dx + dz * dz;
        if (d < any_d) { any_d = d; any = s; }
        if (!s->sheltered && d < open_d) { open_d = d; open = s; }
    }
    return open ? open : any ? any : &seats[0];
}

/* The player the night creature i holds, or NULL. */
static Seat* held_by(int i) {
    for (int k = 0; k < MAX_PLAYERS; k++)
        if (seat_here(&seats[k]) && seats[k].grab_by == i) return &seats[k];
    return NULL;
}

/* Night creatures: come out in the dark and the mist, hunt the nearest
 * player and grab them (their seat's grab_by; grabbed_now tells the step).
 * is_night: the sun is down. New ones come around each player in turn. */
static void update_night(float dt, uint32_t tick, int is_night) {
    int alive = 0, players = seats_in(here_i);
    Seat* around = &seats[0]; /* whose turn it is to have one come near */
    creatures_in[here_i].searched = 0; /* one path a step (Ways) */
    for (int i = 0; i < MAX_NIGHT; i++) alive += night[i].alive;
    for (int i = 0, n = 0; i < MAX_PLAYERS && players; i++)
        if (seat_here(&seats[i]) && n++ == (int)(spawn_turn % (uint32_t)players)) around = &seats[i];
    float px = around->body.x, pz = around->body.z;
    /* A new one now and then, out of sight range, never near a lamp. */
    spawn_timer -= dt;
    /* In the dark, or in a beacon's mist even by day. */
    int dark_here = is_night || mist_at(px, pz) > 0.5f;
    if (at_home && under_earth(px, around->body.y + 0.5f, pz)) dark_here = 0; /* none come near one in a cave */
    /* On the other side they are at home: a people who keep the ones brought
     * there safe and fed and hide with them. They
     * never hunt there; they come to look after the player and stay near. */
    int limit = away && night_limit ? MAX_NIGHT / 2 : night_limit;
    float chase = CHASE_SPEED, sight = away ? 0 : NIGHT_SIGHT;
    int pack_alive[MAX_NIGHT + 1] = {0}; /* how many of each pack are out */
    int pack_bait[MAX_NIGHT + 1];        /* which of it shows itself while it prowls (the lowest place), or -1 */
    for (int p = 0; p <= MAX_NIGHT; p++) pack_bait[p] = -1;
    for (int i = 0; i < MAX_NIGHT; i++)
        if (night[i].alive && night[i].pack > 0 && night[i].pack <= MAX_NIGHT) {
            int p = night[i].pack;
            pack_alive[p]++;
            if (night[i].hunting == HUNT_BAIT && (pack_bait[p] < 0 || night[i].slot < night[pack_bait[p]].slot)) pack_bait[p] = i;
        }
    if (dark_here && alive + COLETOR_PACK_LEAST <= limit && spawn_timer <= 0) {
        spawn_timer = away ? 1.5f : 3.0f;
        spawn_turn++;
        for (int k = 0; k < MAX_NIGHT; k++) {
            if (night[k].alive) continue;
            float a = rand01((int)tick, k, 51) * 6.2832f, d = 18 + 12 * rand01((int)tick, k, 53);
            int x = (int)floorf(px + sinf(a) * d), z = (int)floorf(pz - cosf(a) * d);
            if (x < 2 || z < 2 || x >= WX - 2 || z >= WZ - 2) break;
            int y = scan_from(x, z, WY - 3);
            while (y > 0 && !is_solid(block_at(x, y, z))) y--;
            if (block_at(x, y, z) == WATER || block_at(x, y, z) == LEAVES || is_solid(block_at(x, y + 1, z)) ||
                is_solid(block_at(x, y + 2, z)) || calm_at(x + 0.5f, z + 0.5f) ||
                (mist_at(x + 0.5f, z + 0.5f) < 0.5f && lamp_near(x + 0.5f, y + 1.0f, z + 0.5f, 9)))
                break;
            /* A pack: three, or four now and then, round one spot, a block or so apart. */
            int want = COLETOR_PACK_LEAST + (rand01((int)tick, k, 61) < 0.35f && alive + COLETOR_PACK_MOST <= limit), made = 0, id = 1;
            while (id < MAX_NIGHT && pack_alive[id]) id++; /* a number no pack out has */
            for (int m = k; m < MAX_NIGHT && made < want; m++) {
                if (night[m].alive) continue;
                static const float aside[COLETOR_PACK_MOST][2] = {{0, 0}, {1.3f, 0.6f}, {-1.3f, 0.6f}, {0, 1.5f}};
                float cx = x + 0.5f + aside[made][0], cz = z + 0.5f + aside[made][1];
                int top = (int)floorf(y + 1.0f);
                if (made && (is_solid(block_at((int)floorf(cx), top, (int)floorf(cz))) || is_solid(block_at((int)floorf(cx), top + 1, (int)floorf(cz)))))
                    cx = x + 0.5f, cz = z + 0.5f; /* no room aside: in the leader's steps */
                Creature* c = &night[m];
                memset(c, 0, sizeof *c);
                c->x = cx;
                c->y = y + 1.0f;
                c->z = cz;
                c->kind = KIND_NIGHT;
                c->alive = 1;
                c->yaw = c->target_yaw = a + 3.1416f;
                c->check = rand01(m, (int)tick, 57);
                c->pack = id;
                c->slot = made++;
                c->hidden = c->hide_to = 1; /* out of the mist: it comes into sight (COLETOR_EMERGE) */
                memset(&night_way[m], 0, sizeof night_way[m]);
            }
            pack_alive[id] = made;
            break;
        }
    }
    const Seat* cave_asked = NULL;
    int cave_prey = 0;
    for (int i = 0; i < MAX_NIGHT; i++) {
        Creature* c = &night[i];
        if (!c->alive) continue;
        Seat* held = held_by(i);
        /* Daylight (outside the mist), lamps (outside the mist) and lit
         * beacons drive them away: they fade into smoke. In the mist a lamp
         * is not enough, which is what shelters are for. */
        c->check -= dt;
        int fade = 0, look = 0;
        if (c->check <= 0) {
            c->check = 0.5f;
            look = 1;
            float m = mist_at(c->x, c->z);
            fade = !away && ((!is_night && m < 0.3f) || calm_at(c->x, c->z) || (m < 0.5f && lamp_near(c->x, c->y + 1, c->z, 6)));
            /* Never alone: the last of a pack goes back into the mist (unless it holds someone). */
            if (!away && !held && c->pack > 0 && c->pack <= MAX_NIGHT && pack_alive[c->pack] < 2) fade = 1;
        }
        if (c->leaving) fade = 0; /* already going back into the mist */
        else if (fade && !held && mist_at(c->x, c->z) >= 0.5f) fade = 0, c->leaving = 1; /* in the mist: back into it, slowly */
        if (fade) {
            spawn_puff(c->x, c->y + 0.9f, c->z, night_color, 12, tick + i);
            c->alive = 0;
            if (held) held->grab_by = -1; /* the player drops free */
            continue;
        }
        if (c->leaving) { /* going back into the mist: still, fading, then gone */
            c->speed = 0;
            c->hunting = HUNT_NO;
            c->hidden = fminf(1, c->hidden + dt / COLETOR_EMERGE); /* never past whole: what a client checks it against */
            step_creature(c, dt);
            if (c->hidden >= 1) c->alive = 0;
            continue;
        }
        /* The mist hides it while it prowls (the bait a shape in it, the
         * others shadows); out of it, or hunting, it is all seen. */
        if (look) {
            int misty = mist_at(c->x, c->z) >= 0.5f;
            c->hide_to = !misty ? 0 : c->hunting == HUNT_BAIT ? COLETOR_GLIMPSE : c->hunting == HUNT_HIDE ? COLETOR_SHADOW : 0;
        }
        float to_go = c->hide_to - c->hidden, most = dt / COLETOR_EMERGE;
        c->hidden += to_go > most ? most : to_go < -most ? -most : to_go;
        if (held) { /* dragging the player into the mist */
            float ox = c->x, oz = c->z;
            c->target_yaw = free_heading(c, held->drag_yaw); /* the way it drags them, or the nearest free one */
            c->speed = 2.3f;
            c->phase += dt * 6;
            step_creature(c, dt);
            /* Still blocked all round: it feels its way along. */
            if ((c->x - ox) * (c->x - ox) + (c->z - oz) * (c->z - oz) < 0.25f * c->speed * c->speed * dt * dt) held->drag_yaw += 2.0f * dt;
            continue;
        }
        Seat* prey = night_target(c->x, c->z); /* the player it goes for */
        if (prey != cave_asked) cave_asked = prey, cave_prey = at_home && under_earth(prey->body.x, prey->body.y + 0.5f, prey->body.z);
        int sheltered = prey->sheltered || cave_prey; /* or in a cave (asked once a step for each player they go for) */
        float dx = prey->body.x - c->x, dz = prey->body.z - c->z, d = sqrtf(dx * dx + dz * dz);
        float goal_x = 0, goal_z = 0; /* where it is going, hunting (its way is found there: Ways) */
        int goal = 0;
        if (away) { /* keepers: they come close, stop a few steps off and watch over the player */
            c->hunting = 0;
            c->timer -= dt;
            if (d < 14) {
                c->target_yaw = atan2f(dx, -dz);
                c->speed = d > 3.5f + (i % 3) ? 1.3f : 0;
            } else if (c->timer <= 0) {
                c->target_yaw = c->yaw + (rand01(i, (int)tick, 59) - 0.5f) * 3;
                c->speed = 0.8f;
                c->timer = 3;
            }
            /* The Light's hall over there: they stop outside it and watch. */
            if (c->speed > 0 && haven_clear(c->x + sinf(c->yaw) * 0.8f, c->z - cosf(c->yaw) * 0.8f) >= 1) c->speed = 0;
            if (c->speed == 0) c->phase = 0;
            step_creature(c, dt);
            continue;
        }
        if (sheltered || d > NIGHT_LOSE) c->hunting = HUNT_NO, c->warn = 0;
        else if (d < sight && !c->hunting) {
            c->hunting = HUNT_YES;
            if (c->pack) { /* the pack found someone: all of it, and first it prowls (the ambush), the lowest place shown */
                int lowest = -1;
                float prowl = COLETOR_PROWL + 4 * rand01(c->pack, (int)tick, 63);
                for (int m = 0; m < MAX_NIGHT; m++)
                    if (night[m].alive && night[m].pack == c->pack && (!night[m].hunting || &night[m] == c) && (lowest < 0 || night[m].slot < night[lowest].slot)) lowest = m;
                for (int m = 0; m < MAX_NIGHT; m++) {
                    Creature* o = &night[m];
                    if (!o->alive || o->pack != c->pack || (o->hunting && o != c)) continue;
                    o->hunting = m == lowest ? HUNT_BAIT : HUNT_HIDE;
                    o->timer = prowl;
                    o->warn = 0;
                }
                if (lowest >= 0) pack_bait[c->pack] = lowest;
            }
        }
        if (c->stun > 0) c->stun -= dt;
        if (c->hp > 0) c->hp -= dt;
        /* A lamp in the player's hand startles a pack by habit, in the thick mist too: a short start back,
         * and they come back, used to it for a while; each start shorter than the one before, until
         * it does nothing. */
        if (c->pack && c->hunting && c->flee <= 0 && c->hp <= 0 && c->startled < COLETOR_STARTLES && d < COLETOR_LAMP && prey->io &&
            prey->io->selected >= 0 && prey->io->selected < PALETTE_SIZE && palette[prey->io->selected] == LAMP &&
            (creative || prey->inventory[LAMP] > 0)) {
            float less = powf(COLETOR_USED_TO, (float)c->startled++), stalk = 2.0f * less;
            scare(c, prey->body.x, prey->body.z, COLETOR_RECOIL * less);
            c->hp = COLETOR_LAMP_USED;
            if (c->hunting == HUNT_YES) c->warn = c->warn > stalk ? c->warn : stalk;
        }
        if (c->flee > 0) {
            c->flee -= dt;
        } else if (c->hunting == HUNT_BAIT || c->hunting == HUNT_HIDE) { /* prowling: the ambush */
            float fx = sinf(prey->body.yaw), fz = -cosf(prey->body.yaw); /* where the player looks */
            float ex = prey->body.x, ey = prey->body.y + EYE_HEIGHT, ez = prey->body.z;
            int bait = c->pack > 0 && c->pack <= MAX_NIGHT ? pack_bait[c->pack] : -1;
            float gx, gz;
            c->timer -= dt;
            if (c->timer <= 0 || d < COLETOR_SPRING || (c->hunting == HUNT_HIDE && bait < 0) || c->stun > 0) {
                pack_spring(c->pack);
            } else if (c->hunting == HUNT_BAIT) { /* ahead of the player, in their sight; backing off as they come */
                if (d < COLETOR_LURE) gx = dx - dx / d * (COLETOR_LURE + 2), gz = dz - dz / d * (COLETOR_LURE + 2);
                else gx = prey->body.x + fx * COLETOR_BAIT - c->x, gz = prey->body.z + fz * COLETOR_BAIT - c->z;
                float gd = sqrtf(gx * gx + gz * gz);
                c->target_yaw = gd > 0.8f ? atan2f(gx, -gz) : atan2f(dx, -dz);
                c->speed = gd > 0.8f ? (gd > 4 ? 3.0f : 1.4f) : 0;
                goal = 1, goal_x = c->x + gx, goal_z = c->z + gz;
            } else if (look) { /* behind the player, where they would run from the bait, out of their sight */
                static const float side[COLETOR_PACK_MOST][2] = {{0, 0}, {3.5f, 0}, {-3.5f, 0}, {0, 3}}; /* across, further */
                int k = c->slot % COLETOR_PACK_MOST;
                float tx = ex - fx * (COLETOR_AMBUSH + side[k][1]) + fz * side[k][0];
                float tz = ez - fz * (COLETOR_AMBUSH + side[k][1]) - fx * side[k][0], ty = c->y;
                float tox = c->x - ex, toz = c->z - ez, ahead = (tox * fx + toz * fz) / d; /* 1: right where the player looks */
                if (ahead > 0.3f && d < COLETOR_SEEN + 3) { /* in front: round them, further than they see */
                    float sx = -fz, sz = fx;
                    if (sx * tox + sz * toz < 0) sx = -sx, sz = -sz;
                    tx = ex + sx * (COLETOR_SEEN + 2), tz = ez + sz * (COLETOR_SEEN + 2);
                } else {
                    ambush_spot(prey, c->y, tx, tz, &tx, &ty, &tz);
                }
                gx = tx - c->x, gz = tz - c->z;
                if (d < COLETOR_SPRING + 3) { /* never across the player's way: round them */
                    float px = -dz / d, pz = dx / d;
                    if (px * gx + pz * gz < 0) px = -px, pz = -pz;
                    gx = px * 4 - dx / d * 2, gz = pz * 4 - dz / d * 2;
                }
                float gd = sqrtf(gx * gx + gz * gz);
                c->target_yaw = gd > 0.6f ? atan2f(gx, -gz) : atan2f(dx, -dz);
                c->speed = gd > 0.6f ? fminf(3.2f, gd / 0.5f) : 0; /* there before the next look, not past it */
                goal = 1, goal_x = c->x + gx, goal_z = c->z + gz;
                /* Seen in the open, in front of the player: the ambush is found out. */
                if (d < COLETOR_SEEN && ahead > 0.8f && sight_clear(ex, ey, ez, c->x, c->y + 1.6f, c->z)) pack_spring(c->pack);
            }
            c->prey = 0;
        } else if (c->hunting && c->pack && c->warn > 0) { /* stalking: a ring round the player, each at its place in it */
            c->warn -= dt;
            float side = atan2f(-dx, dz) + (c->slot - 1.5f) * 0.9f; /* from the player towards it, spread by its place */
            float ring = d < COLETOR_RING ? fmaxf(d, COLETOR_CLOSE + 2) : COLETOR_RING; /* out of an ambush: where it is */
            float gx = prey->body.x + sinf(side) * ring - c->x, gz = prey->body.z - cosf(side) * ring - c->z;
            float gd = sqrtf(gx * gx + gz * gz);
            c->target_yaw = gd > 0.8f ? atan2f(gx, -gz) : atan2f(dx, -dz);
            c->speed = gd > 0.8f ? (gd > 4 ? 3.2f : 1.6f) : 0;
            c->prey = 0;
            goal = 1, goal_x = c->x + gx, goal_z = c->z + gz;
        } else if (c->hunting && c->pack) { /* running in: round the player from all sides, then straight at them */
            float gx = dx, gz = dz;
            if (d > COLETOR_CLOSE && c->slot > 0) {
                static const float flank[COLETOR_PACK_MOST] = {0, 1.9f, -1.9f, 3.1416f};
                float from = atan2f(-dx, dz) + flank[c->slot % COLETOR_PACK_MOST]; /* its side of the player */
                gx = prey->body.x + sinf(from) * COLETOR_CLOSE * 0.8f - c->x;
                gz = prey->body.z - cosf(from) * COLETOR_CLOSE * 0.8f - c->z;
            }
            c->target_yaw = atan2f(gx, -gz);
            c->speed = d < 0.9f ? 0 : COLETOR_SPEED;
            c->prey = 0;
            goal = 1, goal_x = c->x + gx, goal_z = c->z + gz;
        } else if (c->hunting) { /* it does not stop */
            c->target_yaw = atan2f(dx, -dz);
            c->speed = d < 0.9f ? 0 : chase;
            c->prey = 0;
            goal = 1, goal_x = prey->body.x, goal_z = prey->body.z;
        } else {
            /* Any living thing will do: the nearest peaceful creature. */
            if (look && !c->prey) {
                float best = 12 * 12;
                for (int k = 0; k < creature_count; k++) {
                    const Creature* q = &creatures[k];
                    float qx = q->x - c->x, qz = q->z - c->z;
                    if (q->alive && qx * qx + qz * qz < best) { best = qx * qx + qz * qz; c->prey = k + 1; }
                }
            }
            Creature* q = c->prey ? &creatures[c->prey - 1] : NULL;
            if (q && !q->alive) q = NULL, c->prey = 0;
            if (q) {
                float qx = q->x - c->x, qz = q->z - c->z;
                c->target_yaw = atan2f(qx, -qz);
                c->speed = 2.6f;
                if (qx * qx + qz * qz < 1.0f) { /* taken into the mist, both gone */
                    static const float fur[3] = {0.8f, 0.7f, 0.6f};
                    spawn_puff(q->x, q->y + 0.5f, q->z, fur, 6, tick + i);
                    spawn_puff(c->x, c->y + 0.9f, c->z, night_color, 12, tick + i + 3);
                    q->alive = 0;
                    c->alive = 0;
                    continue;
                }
            } else {
                c->timer -= dt;
                if (c->timer <= 0) {
                    /* Wander; on the other side they search, drifting towards the player. */
                    float turn = (rand01(i, (int)tick, 59) - 0.5f) * 3;
                    c->target_yaw = away ? atan2f(dx, -dz) + turn * 0.6f : c->yaw + turn;
                    c->speed = away ? 1.8f : 1.0f;
                    c->timer = 2;
                }
            }
        }
        /* Hunting, a short path round what is in its way (Ways); waiting
         * between two looks, still to where it was going. */
        if (!goal && c->hunting == HUNT_HIDE && c->speed > 0) goal = 1, goal_x = night_way[i].aim[0], goal_z = night_way[i].aim[1];
        if (goal && c->speed > 0 && c->hunting && !script_coletor_classic) night_steer(c, i, goal_x, goal_z, dt, look);
        /* The prey up out of reach right over it (on a pillar, a roof): it
         * waits below, looking up, and does not push into what holds them. */
        if (c->speed > 0 && c->hunting && d < COLETOR_HALF_L + 1.5f && prey->body.y - c->y > 1.6f) {
            c->speed = 0;
            c->target_yaw = atan2f(dx, -dz);
        }
        /* A cave: they never go in under the ground. Hunting, at its mouth
         * they stop and watch the player (who is not in it yet); otherwise
         * they turn away. */
        float reach = COLETOR_HALF_L + 0.3f, mx = c->x + sinf(c->target_yaw) * reach, mz = c->z - cosf(c->target_yaw) * reach;
        /* (the air of the cave: inside a wall is not under the ground, only in its way) */
        if (c->speed > 0 && at_home && !is_solid(block_at((int)floorf(mx), (int)floorf(c->y + 0.5f), (int)floorf(mz))) &&
            under_earth(mx, c->y + 0.5f, mz)) {
            c->speed = 0;
            c->prey = 0;
            if (c->hunting) c->target_yaw = atan2f(dx, -dz);
            else c->target_yaw = c->yaw + 3.1416f, c->timer = 2;
        }
        /* A lit beacon's sanctuary: they stop at its edge and watch. */
        if (c->speed > 0 && !calm_at(c->x, c->z) &&
            calm_at(c->x + sinf(c->yaw) * reach, c->z - cosf(c->yaw) * reach)) {
            c->speed = 0;
            c->target_yaw = atan2f(dx, -dz);
            c->prey = 0;
        }
        c->cooldown -= dt;
        if (c->hunting == HUNT_YES && c->warn <= 0 && d < 1.25f && fabsf(prey->body.y - c->y) < 1.6f && c->stun <= 0 && c->cooldown <= 0 &&
            prey->grab_by < 0 && prey->grab_grace <= 0 && !sheltered && !prey->build) { /* building, the body is kept (build.c) */
            prey->grab_by = i;
            prey->grab_time = prey->grab_escape = 0;
            prey->grabbed_now = 1;
            me = prey; /* theirs to hear */
            play_player(PS_GRAB, 0.9f);
            /* Off towards the nearest mist, or simply away the way it came. */
            float bd;
            int k = nearest_unlit(c->x, c->z, &bd);
            prey->drag_yaw = k >= 0 ? atan2f(beacon_x[k] + 0.5f - c->x, -(beacon_z[k] + 0.5f - c->z)) : c->yaw + 3.1416f;
        }
        NightWay* w = &night_way[i];
        w->bump_for -= dt;
        if (step_creature(c, dt) && c->speed > 0) {
            if (script_coletor_classic) { /* the classic walk walks into it again and again: a stumble */
                w->bumps = w->bump_for > 0 ? w->bumps + 1 : 1;
                w->bump_for = BUMP_SPAN;
                if (w->bumps >= STUMBLE_BUMPS) stumble_seen(c);
            } else {
                w->turn_for = BUMP_TURN; /* the turn holds a moment before the way steers it again */
                w->turn_yaw = c->target_yaw;
            }
        }
    }
}

/* The nearest creature along a ray within max_t, with the distance in *t:
 * which = index, *is_night tells the array. -1 when none. */
static int creature_on_ray(float ox, float oy, float oz, float dx, float dy, float dz, float max_t, float* t,
                           int* is_night) {
    int best = -1;
    *t = max_t;
    for (int pass = 0; pass < 2; pass++) {
        int n = pass ? MAX_NIGHT : creature_count;
        for (int i = 0; i < n; i++) {
            const Creature* c = pass ? &night[i] : &creatures[i];
            if (!c->alive) continue;
            float half_w = pass ? 0.4f : 0.45f, low = c->y, high = c->y + (pass ? 1.75f : 0.9f);
            float lo[3] = {c->x - half_w, low, c->z - half_w}, hi[3] = {c->x + half_w, high, c->z + half_w};
            float o[3] = {ox, oy, oz}, dir[3] = {dx, dy, dz}, t0 = 0, t1 = *t;
            int miss = 0;
            for (int k = 0; k < 3 && !miss; k++) {
                if (fabsf(dir[k]) < 1e-6f) {
                    if (o[k] < lo[k] || o[k] > hi[k]) miss = 1;
                    continue;
                }
                float a = (lo[k] - o[k]) / dir[k], b = (hi[k] - o[k]) / dir[k];
                if (a > b) { float tmp = a; a = b; b = tmp; }
                if (a > t0) t0 = a;
                if (b < t1) t1 = b;
                if (t0 > t1) miss = 1;
            }
            if (!miss) {
                *t = t0;
                best = i;
                *is_night = pass;
            }
        }
    }
    return best;
}

typedef struct {
    float x, y, z, vx, vy, vz, life;
    float color[3];
    float gravity; /* downward pull; smoke has none and drifts up */
    float size, grow; /* half size, and how fast it grows (smoke spreads) */
} Particle;

#define MAX_PARTICLES 256
static Particle particles[MAX_PARTICLES];

static void block_color(int block, float* out) {
    static const float colors[BLOCK_TYPES][3] = {
        {0, 0, 0}, {0.32f, 0.58f, 0.24f}, {0.52f, 0.37f, 0.24f}, {0.52f, 0.52f, 0.52f}, {0.86f, 0.80f, 0.58f},
        {0.42f, 0.30f, 0.18f}, {0.20f, 0.45f, 0.18f}, {0.16f, 0.32f, 0.68f}, {0.70f, 0.54f, 0.32f},
        {0.55f, 0.55f, 0.55f}, {0.62f, 0.32f, 0.25f}, {0.82f, 0.90f, 0.95f}, {0.64f, 0.29f, 0.19f},
        {0.86f, 0.84f, 0.78f}, {1.00f, 0.84f, 0.50f}, {0.36f, 0.38f, 0.46f}, {0.75f, 0.97f, 1.00f},
        {0.17f, 0.13f, 0.23f}, {0.56f, 0.47f, 0.40f}, {0.24f, 0.24f, 0.26f}, {1.00f, 0.55f, 0.15f},
        {0.48f, 0.33f, 0.18f}, {0.40f, 0.44f, 0.48f}, {0.40f, 0.44f, 0.48f},
        {0.62f, 0.47f, 0.28f}, {0.45f, 0.30f, 0.70f},
        {0.62f, 0.62f, 0.60f}, {0.34f, 0.37f, 0.40f}, {0.42f, 0.46f, 0.38f}, {0.30f, 0.33f, 0.36f},
        {1.00f, 0.86f, 0.55f}, {0.95f, 0.78f, 0.45f}, {0.22f, 0.24f, 0.30f},
    };
    if (is_mod_thing(block)) {
        uint32_t c = mod_things[block].color;
        out[0] = ((c >> 16) & 255) / 255.0f;
        out[1] = ((c >> 8) & 255) / 255.0f;
        out[2] = (c & 255) / 255.0f;
        return;
    }
    memcpy(out, colors[block < BLOCK_TYPES ? block : PLANKS], sizeof(colors[0]));
}

/* Bits of a broken block, flying out and falling. */
static void spawn_particles(int bx, int by, int bz, int block, uint32_t tick) {
    if (particles_tap) particles_tap((float)bx, (float)by, (float)bz, NULL, 0, block, tick);
    if (here_i != shown_dim) return;
    int made = 0;
    for (int i = 0; i < MAX_PARTICLES && made < 20; i++) {
        Particle* p = &particles[i];
        if (p->life > 0) continue;
        float r1 = rand01(i, (int)tick, 41), r2 = rand01(i, (int)tick, 43), r3 = rand01(i, (int)tick, 47);
        p->x = bx + 0.2f + 0.6f * r1;
        p->y = by + 0.2f + 0.6f * r2;
        p->z = bz + 0.2f + 0.6f * r3;
        p->vx = (r1 - 0.5f) * 4;
        p->vy = 2 + 3 * r2;
        p->vz = (r3 - 0.5f) * 4;
        p->life = 0.6f + 0.6f * r2;
        p->gravity = 18;
        p->size = 0.06f;
        p->grow = 0;
        block_color(block, p->color);
        float shade = 0.75f + 0.4f * r3;
        for (int k = 0; k < 3; k++) p->color[k] *= shade;
        made++;
    }
}

/* A puff of bits in one colour: a creature hit, or one fading away. */
static void spawn_puff(float x, float y, float z, const float* color, int count, uint32_t tick) {
    if (particles_tap) particles_tap(x, y, z, color, count, -1, tick);
    if (here_i != shown_dim) return;
    int made = 0;
    for (int i = 0; i < MAX_PARTICLES && made < count; i++) {
        Particle* p = &particles[i];
        if (p->life > 0) continue;
        float r1 = rand01(i, (int)tick, 61), r2 = rand01(i, (int)tick, 67), r3 = rand01(i, (int)tick, 71);
        p->x = x + (r1 - 0.5f) * 0.6f;
        p->y = y + (r2 - 0.5f) * 0.8f;
        p->z = z + (r3 - 0.5f) * 0.6f;
        p->vx = (r1 - 0.5f) * 3;
        p->vy = 1 + 2 * r2;
        p->vz = (r3 - 0.5f) * 3;
        p->life = 0.4f + 0.5f * r3;
        p->gravity = 18;
        p->size = 0.06f;
        p->grow = 0;
        for (int k = 0; k < 3; k++) p->color[k] = color[k] * (0.8f + 0.4f * r2);
        made++;
    }
}

static void update_particles(float dt) {
    for (int i = 0; i < MAX_PARTICLES; i++) {
        Particle* p = &particles[i];
        if (p->life <= 0) continue;
        p->life -= dt;
        p->vy -= p->gravity * dt;
        p->size += p->grow * dt;
        float nx = p->x + p->vx * dt, ny = p->y + p->vy * dt, nz = p->z + p->vz * dt;
        int b = block_at((int)floorf(nx), (int)floorf(ny), (int)floorf(nz));
        if (is_solid(b) && b != CAMPFIRE) { /* smoke and sparks leave through the fire */
            p->vx *= 0.4f;
            p->vz *= 0.4f;
            p->vy = 0;
        } else {
            p->x = nx;
            p->y = ny;
            p->z = nz;
        }
    }
}

/* Smoke from a campfire: grey puffs that rise slowly, sway and spread, and
 * now and then a spark, glowing (see BOX_GLOW), that flies up and falls. */
static void spawn_smoke(float x, float y, float z, int spark, uint32_t tick) {
    for (int i = 0; i < MAX_PARTICLES; i++) {
        Particle* p = &particles[i];
        if (p->life > 0) continue;
        float r1 = rand01(i, (int)tick, 83), r2 = rand01(i, (int)tick, 89), r3 = rand01(i, (int)tick, 97);
        p->x = x + (r1 - 0.5f) * 0.25f;
        p->y = y;
        p->z = z + (r3 - 0.5f) * 0.25f;
        if (spark) {
            p->vx = (r1 - 0.5f) * 1.2f;
            p->vy = 2.5f + 1.5f * r2;
            p->vz = (r3 - 0.5f) * 1.2f;
            p->life = 0.5f + 0.4f * r2;
            p->gravity = 4;
            p->size = 0.025f;
            p->grow = 0;
            p->color[0] = 3.0f; p->color[1] = 2.55f + 0.3f * r2; p->color[2] = 2.12f;
        } else {
            p->vx = (r1 - 0.5f) * 0.3f;
            p->vy = 0.7f + 0.5f * r2;
            p->vz = (r3 - 0.5f) * 0.3f;
            p->life = 1.5f + 0.9f * r2;
            p->gravity = 0;
            p->size = 0.035f + 0.02f * r3;
            p->grow = 0.035f;
            float grey = 0.50f + 0.15f * r2;
            p->color[0] = grey; p->color[1] = grey; p->color[2] = grey * 1.04f;
        }
        return;
    }
}
