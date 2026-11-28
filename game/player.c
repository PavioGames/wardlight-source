/* Wardlight: the player's body: collision, movement and what is looked at.
 * Part of the rules (sim.c): no drawing here. */

/* ---- Player ----------------------------------------------------------- */

typedef struct {
    float x, y, z; /* feet */
    float vy;
    float yaw, pitch;
    int on_ground;
} Player;

#define PLAYER_HALF 0.3f
#define PLAYER_HEIGHT 1.8f
#define EYE_HEIGHT 1.62f

/* A campfire is low: stones and logs, walked over rather than into. */
#define CAMPFIRE_HEIGHT 0.25f

/* What is in the way of a player standing at x, y, z: 0 nothing; 1 a
 * whole block, or the world's edge; 2 only blocks cut into a shape (a
 * half, a ramp, a stair) or carved, as far as they reach (cell_span). */
#define BLOCKED_WHOLE 1
#define BLOCKED_SHAPED 2
static int blocked(float x, float y, float z) {
    int x0 = (int)floorf(x - PLAYER_HALF), x1 = (int)floorf(x + PLAYER_HALF);
    int y0 = (int)floorf(y), y1 = (int)floorf(y + PLAYER_HEIGHT);
    int z0 = (int)floorf(z - PLAYER_HALF), z1 = (int)floorf(z + PLAYER_HALF);
    int shaped = 0;
    for (int bx = x0; bx <= x1; bx++)
        for (int by = y0; by <= y1; by++)
            for (int bz = z0; bz <= z1; bz++) {
                int b = block_at(bx, by, bz);
                if (b == CAMPFIRE) { /* low: walked over */
                    if (y < by + CAMPFIRE_HEIGHT) return BLOCKED_WHOLE;
                    continue;
                }
                if (!is_solid(b)) continue;
                int f = form_at(bx, by, bz);
                if (FORM_SHAPE(f) == SHAPE_CUBE && !form_carved(f)) return BLOCKED_WHOLE;
                float lo, hi;
                if (cell_span(bx, by, bz, fmaxf(x - PLAYER_HALF - bx, 0), fmaxf(z - PLAYER_HALF - bz, 0), fminf(x + PLAYER_HALF - bx, 1),
                              fminf(z + PLAYER_HALF - bz, 1), &lo, &hi) &&
                    y < by + hi && y + PLAYER_HEIGHT > by + lo)
                    shaped = 1;
            }
    /* Keep the player inside the world. */
    if (x < 0.5f || z < 0.5f || x > WX - 0.5f || z > WZ - 0.5f) return BLOCKED_WHOLE;
    return shaped ? BLOCKED_SHAPED : 0;
}

static int collides(float x, float y, float z) { return blocked(x, y, z) != 0; }

/* Walking into a block cut into a shape whose top is at most STEP_UP
 * above the feet (a half block, a stair, the next stretch of a ramp)
 * climbs it without a jump; a whole block still asks for one, unless its
 * top is a lip of at most LIP above the feet (the top of a ramp, where
 * the block behind it starts). On whole blocks alone the feet are always
 * a whole block apart, so there nothing changes. Returns how far up the
 * player has to go to stand at x, z (the least that frees them, found by
 * halving), or 0 when they cannot. */
#define STEP_UP 0.55f
#define LIP 0.3f
static float step_up(const Player* p, float x, float z) {
    if (!p->on_ground) return 0;
    int what = blocked(x, p->y, z);
    float most = what == BLOCKED_SHAPED ? STEP_UP : LIP;
    if (!what || collides(x, p->y + most, z) || collides(p->x, p->y + most, p->z)) return 0;
    float low = 0, high = most;
    for (int k = 0; k < 20; k++) {
        float mid = (low + high) / 2;
        if (collides(x, p->y + mid, z)) low = mid;
        else high = mid;
    }
    return high;
}

static void move_player(Player* p, float dx, float dy, float dz) {
    /* One axis at a time, in small steps, so fast moves do not pass walls. */
    int steps = (int)ceilf(fmaxf(fmaxf(fabsf(dx), fabsf(dy)), fabsf(dz)) / 0.25f);
    if (steps < 1) steps = 1;
    for (int i = 0; i < steps; i++) {
        float up;
        if (!collides(p->x + dx / steps, p->y, p->z)) p->x += dx / steps;
        else if ((up = step_up(p, p->x + dx / steps, p->z)) > 0) {
            p->x += dx / steps;
            p->y += up;
        }
        if (!collides(p->x, p->y, p->z + dz / steps)) p->z += dz / steps;
        else if ((up = step_up(p, p->x, p->z + dz / steps)) > 0) {
            p->z += dz / steps;
            p->y += up;
        }
        if (!collides(p->x, p->y + dy / steps, p->z)) {
            p->y += dy / steps;
            p->on_ground = 0;
        } else {
            if (dy < 0) p->on_ground = 1;
            p->vy = 0;
            break;
        }
    }
}

/* What moves a body for one step: walking (strafe mx, forward my, -1 to 1),
 * jumping and climbing out of water (jump: start a jump if it can; climb:
 * jump is held), and whether a one-block step is climbed on its own. */
typedef struct {
    float mx, my;
    int jump, climb, auto_jump;
    float walk, leap; /* how fast it walks and how high it jumps, 1 as made (mods change them) */
} MoveAsk;

/* What a step of body_walk found, for the sounds and the hurt of a fall. */
typedef struct {
    float vx, vz;       /* how fast it went across, per second */
    float fall_speed;   /* how fast it was falling before the step */
    int was_on_ground;  /* before the step */
    int in_water;
    int jumped;         /* it jumped from the ground (not swimming up) */
} MoveDone;

/* One step of a body: the walking, jumping, swimming and falling, and
 * nothing else (no sound, no hurt). The host moves every player with it,
 * and a client moves its own player with it to show them at once
 * (predict.c), so both must come to the same place from the same asks. */
static MoveDone body_walk(Player* p, const MoveAsk* a, float dt) {
    MoveDone done = {0};
    float mx = a->mx, my = a->my;
    float len = sqrtf(mx * mx + my * my);
    if (len > 1) { mx /= len; my /= len; }
    float speed = 4.3f * a->walk;
    float sy = sinf(p->yaw), cy = cosf(p->yaw);
    float vx = (mx * cy + my * sy) * speed, vz = (mx * sy - my * cy) * speed;
    int in_water = block_at((int)floorf(p->x), (int)floorf(p->y + 0.5f), (int)floorf(p->z)) == WATER;
    if (a->jump && (p->on_ground || in_water)) {
        done.jumped = p->on_ground && !in_water;
        p->vy = in_water ? 3.5f : 8.2f * sqrtf(a->leap);
        p->on_ground = 0;
    }
    /* Auto-jump: walking into a one-block step, with room above it, climbs it. */
    if (a->auto_jump && p->on_ground && !in_water && (vx != 0 || vz != 0)) {
        float vl = sqrtf(vx * vx + vz * vz), ax = p->x + vx / vl * 0.3f, az = p->z + vz / vl * 0.3f;
        if (blocked(ax, p->y + 0.05f, az) == BLOCKED_WHOLE && /* a shape is walked up */ !collides(ax, p->y + 1.05f, az) && !collides(p->x, p->y + 1.05f, p->z)) {
            p->vy = 8.2f * sqrtf(a->leap);
            p->on_ground = 0;
        }
    }
    /* Climbing out: in the water, or just above it, with a block ahead,
     * jump lifts the body over a one-block bank. */
    if (a->climb && (vx != 0 || vz != 0)) {
        int fx = (int)floorf(p->x), fz = (int)floorf(p->z);
        int wet = block_at(fx, (int)floorf(p->y + 0.1f), fz) == WATER || block_at(fx, (int)floorf(p->y - 0.4f), fz) == WATER;
        float vl = sqrtf(vx * vx + vz * vz);
        if (wet && collides(p->x + vx / vl * 0.2f, p->y + 0.05f, p->z + vz / vl * 0.2f) && p->vy < 7.0f) p->vy = 7.0f;
    }
    done.fall_speed = -p->vy;
    done.was_on_ground = p->on_ground;
    p->vy -= (in_water ? 10.0f : 26.0f) * dt;
    if (p->vy < -40) p->vy = -40;
    if (in_water) { vx *= 0.6f; vz *= 0.6f; if (p->vy < -3) p->vy = -3; }
    move_player(p, vx * dt, p->vy * dt, vz * dt);
    if (p->y < -10) { p->y = WY; p->vy = 0; }
    done.vx = vx;
    done.vz = vz;
    done.in_water = in_water;
    return done;
}

/* Steps through the grid along the view ray (Amanatides & Woo). Returns 1 if
 * a block was hit within reach, with the block and the cell before it. */
static int raycast(const Player* p, int hit[3], int before[3]) {
    float ox = p->x, oy = p->y + EYE_HEIGHT, oz = p->z;
    float dx = cosf(p->pitch) * sinf(p->yaw), dy = sinf(p->pitch), dz = -cosf(p->pitch) * cosf(p->yaw);
    int x = (int)floorf(ox), y = (int)floorf(oy), z = (int)floorf(oz);
    int sx = dx > 0 ? 1 : -1, sy = dy > 0 ? 1 : -1, sz = dz > 0 ? 1 : -1;
    float tx = dx != 0 ? ((sx > 0 ? x + 1 - ox : ox - x) / fabsf(dx)) : 1e9f;
    float ty = dy != 0 ? ((sy > 0 ? y + 1 - oy : oy - y) / fabsf(dy)) : 1e9f;
    float tz = dz != 0 ? ((sz > 0 ? z + 1 - oz : oz - z) / fabsf(dz)) : 1e9f;
    float ddx = dx != 0 ? 1 / fabsf(dx) : 1e9f, ddy = dy != 0 ? 1 / fabsf(dy) : 1e9f, ddz = dz != 0 ? 1 / fabsf(dz) : 1e9f;
    int px = x, py = y, pz = z;
    for (float t = 0; t < 6.0f;) {
        int b = block_at(x, y, z);
        if (b != AIR && b != WATER) {
            hit[0] = x; hit[1] = y; hit[2] = z;
            before[0] = px; before[1] = py; before[2] = pz;
            return y >= 0;
        }
        px = x; py = y; pz = z;
        if (tx < ty && tx < tz) { x += sx; t = tx; tx += ddx; }
        else if (ty < tz) { y += sy; t = ty; ty += ddy; }
        else { z += sz; t = tz; tz += ddz; }
    }
    return 0;
}

static void mark_dirty(int x, int z) {
    int ci = x / CHUNK, cj = z / CHUNK;
    slot_for(this_dim, ci, cj)->dirty = 2;
    slot_for(this_dim, ci, cj)->news = 1;
    /* Faces and ambient occlusion of the neighbours can change too. */
    if (x % CHUNK == 0 && ci > 0) slot_for(this_dim, ci - 1, cj)->dirty = 2;
    if (x % CHUNK == CHUNK - 1 && ci < CHUNKS - 1) slot_for(this_dim, ci + 1, cj)->dirty = 2;
    if (z % CHUNK == 0 && cj > 0) slot_for(this_dim, ci, cj - 1)->dirty = 2;
    if (z % CHUNK == CHUNK - 1 && cj < CHUNKS - 1) slot_for(this_dim, ci, cj + 1)->dirty = 2;
}

static int world_changed; /* since the last save */
