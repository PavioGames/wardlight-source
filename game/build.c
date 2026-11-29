/* Wardlight: the build mode: where it may open (build_zone_at), going in and out, and
 * the free camera a player looks through while in it. The body stays
 * where it was (step_move gives it no walking). Drawing a plan and
 * building it come later (stages 3 and 4). Played together, a client's
 * asks (SharedIo 1012 to 1019) reach its host in its input (io_app), and
 * the host opens the mode for it only in a safe zone, as for itself; what
 * the mode changes asks build_may (stage 5, session A).
 * Part of the rules (sim.c): no drawing here. */

/* ---- Where it may open ---------------------------------------------------- */

/* The zone a build mode is held in (Seat.build_*): round (a lit beacon's or
 * a Lamp-post's sanctuary, the Light's clearing) or a box (a whole place, a
 * creative world's square). Its height is the place's whole height. */
enum { ZONE_NONE, ZONE_ROUND, ZONE_BOX };
typedef struct {
    int kind;             /* ZONE_* */
    float cx, cz, r;      /* round */
    float x0, z0, x1, z1; /* box: from x0, z0 to x1, z1 */
} BuildZone;

#define BUILD_CREATIVE_SIDE 128 /* a creative world's zone: this square round where it opened */
#define BUILD_CAM_ABOVE 32      /* the camera rises up to this far over the place's top */
#define BUILD_CAM_SPEED 16.0f   /* blocks a second */
#define BUILD_CLOSED_SHOWN 4.0f /* seconds the screen says the mode closed by itself (LAB_BUILD_CLOSED) */

/* What the screen is told (Seat.build_said, counted in build_said_n). */
enum {
    BUILD_SAID_NONE,
    BUILD_SAID_NO_BOARD,   /* the mode opens with a drafting board */
    BUILD_SAID_NOT_BLOCK,  /* what is in hand is not a block to draw with */
    BUILD_SAID_TOO_BIG,    /* more than one edit takes, or than the draft or the copy holds */
    BUILD_SAID_COPIED,     /* the box is copied: paste it */
    BUILD_SAID_NO_COPY,    /* nothing copied to paste */
    BUILD_SAID_SAVED,      /* the copy is in the notebook */
    BUILD_SAID_FULL,       /* the notebook has no room */
    BUILD_SAID_TAKEN,      /* a plan out of the notebook, to paste */
    BUILD_SAID_DROPPED,    /* a plan thrown out of the notebook */
    BUILD_SAID_BUSY,       /* the last edit is still going up: undo waits */
    BUILD_SAID_NOTHING,    /* nothing there may be drawn (outside the zone, not theirs) */
    BUILD_SAID_NO_PASTE,   /* whoever hosts lets only their group paste (land_lets_paste) */
    BUILD_SAID_BUILT,      /* the tool Build: all of the draft is built */
    BUILD_SAID_LACKS,      /* the tool Build: the bag and the base have none of a block it needs */
    BUILD_SAID_NO_SAW,     /* the tool Build: a shape needs the saw */
    BUILD_SAID_NO_CHISEL,  /* the tool Build: a carving needs the chisel */
    BUILD_SAID_IN_WAY,     /* the tool Build: another block stands where the draft has one */
    /* A plan given to another player (net.c, host_plan_offer): */
    BUILD_SAID_OFFERED,    /* it waits for them to take it or not */
    BUILD_SAID_GIVEN,      /* they took it */
    BUILD_SAID_REFUSED,    /* they did not (or did not answer in time) */
    BUILD_SAID_OFFER_BUSY, /* another plan already waits for them */
    BUILD_SAID_OFFER_NONE, /* nobody of that name plays here */
    BUILD_SAID_OFFER_FAR,  /* they are not near enough to hand it over (offering, or taking it) */
    BUILD_SAIDS
};

/* The safe zone x, z is in, in the place where the rules act: anywhere in a
 * creative world (a square round x, z); all of an Antessala and of a
 * completed laboratory; round the Light; inside a lit beacon's or a
 * Lamp-post's sanctuary. Returns its kind (ZONE_NONE: none). */
static int build_zone_at(float x, float z, BuildZone* out) {
    memset(out, 0, sizeof *out);
    if (creative) { /* WX and WZ are the same */
        float side = BUILD_CREATIVE_SIDE < WX ? BUILD_CREATIVE_SIDE : WX;
        float x0 = floorf(x - side / 2), z0 = floorf(z - side / 2);
        x0 = x0 < 0 ? 0 : x0 + side > WX ? WX - side : x0;
        z0 = z0 < 0 ? 0 : z0 + side > WZ ? WZ - side : z0;
        *out = (BuildZone){ZONE_BOX, 0, 0, 0, x0, z0, x0 + side, z0 + side};
        return out->kind;
    }
    if (this_dim->kind == DIM_ANTE || (this_dim->kind == DIM_LAB && lab.done)) {
        *out = (BuildZone){ZONE_BOX, 0, 0, 0, 0, 0, WX, WZ};
        return out->kind;
    }
    int hx, hg, hz;
    if (haven_in_place(&hx, &hg, &hz)) {
        float dx = hx + 0.5f - x, dz = hz + 0.5f - z;
        if (dx * dx + dz * dz < HAVEN_CLEAR * HAVEN_CLEAR) *out = (BuildZone){ZONE_ROUND, hx + 0.5f, hz + 0.5f, HAVEN_CLEAR, 0, 0, 0, 0};
    }
    if (!at_home) return out->kind;
    for (int k = 0; k < BEACONS; k++) {
        float r = beacon_radius(k), dx = beacon_x[k] + 0.5f - x, dz = beacon_z[k] + 0.5f - z;
        if (r > out->r && dx * dx + dz * dz < r * r) *out = (BuildZone){ZONE_ROUND, beacon_x[k] + 0.5f, beacon_z[k] + 0.5f, r, 0, 0, 0, 0};
    }
    int n;
    const uint16_t* near = zones_near(x, z, &n); /* only those that may reach here (zones.c) */
    for (int k = 0; near ? k < n : k < LAMPPOSTS_MOST; k++) {
        int i = near ? near[k] : k;
        if (!lamppost_here[i]) continue;
        float r = lamppost_radius(i), dx = lamppost_x[i] + 0.5f - x, dz = lamppost_z[i] + 0.5f - z;
        if (r > out->r && dx * dx + dz * dz < r * r) *out = (BuildZone){ZONE_ROUND, lamppost_x[i] + 0.5f, lamppost_z[i] + 0.5f, r, 0, 0, 0, 0};
    }
    return out->kind;
}

/* The zone the player's build mode is held in. */
static BuildZone build_zone_of(const Seat* s) {
    return (BuildZone){s->build_zone, s->build_cx, s->build_cz, s->build_r, s->build_x0, s->build_z0, s->build_x1, s->build_z1};
}

/* Whether x, z is inside the zone (with a margin of [pad] blocks inward). */
static int build_zone_holds(const BuildZone* zn, float x, float z, float pad) {
    if (zn->kind == ZONE_ROUND) {
        float dx = x - zn->cx, dz = z - zn->cz, r = zn->r - pad;
        return r > 0 && dx * dx + dz * dz <= r * r;
    }
    if (zn->kind == ZONE_BOX) return x >= zn->x0 + pad && x <= zn->x1 - pad && z >= zn->z0 + pad && z <= zn->z1 - pad;
    return 0;
}

/* x, z moved to the nearest place inside the zone, a block in from its edge. */
static void build_zone_keep(const BuildZone* zn, float* x, float* z) {
    if (zn->kind == ZONE_ROUND) {
        float dx = *x - zn->cx, dz = *z - zn->cz, d = sqrtf(dx * dx + dz * dz), r = zn->r > 2 ? zn->r - 1 : 1;
        if (d > r) {
            *x = zn->cx + dx / d * r;
            *z = zn->cz + dz / d * r;
        }
    } else if (zn->kind == ZONE_BOX) {
        *x = *x < zn->x0 + 1 ? zn->x0 + 1 : *x > zn->x1 - 1 ? zn->x1 - 1 : *x;
        *z = *z < zn->z0 + 1 ? zn->z0 + 1 : *z > zn->z1 - 1 ? zn->z1 - 1 : *z;
    }
}

/* ---- Going in and out -------------------------------------------------------- */

static void draft_step(SharedIo* io, int pressed, int acts, int takes, float dt); /* drafts.c: drawing in the mode */
static void draft_close(void);
static void draft_tell(int said);

/* Whether the player the rules act for carries a drafting board, which
 * opens the mode (in creative, always), and whether it is in their hand. */
static int board_carried(void) { return creative || me->inventory[DRAFT_BOARD] > 0; }
static int board_in_hand(const SharedIo* io) {
    return io->selected >= 0 && io->selected < PALETTE_SIZE && palette[io->selected] == DRAFT_BOARD && board_carried();
}

/* Opens the build mode for the player the rules act for, if they carry a
 * drafting board and stand in a safe zone: the camera starts at their
 * eyes. Returns whether it opened. */
static int build_enter(void) {
    if (me->build) return 1;
    if (!board_carried()) {
        draft_tell(BUILD_SAID_NO_BOARD);
        return 0;
    }
    BuildZone zn;
    if (me->grab_by >= 0 || me->wake_in > 0 || !build_zone_at(me->body.x, me->body.z, &zn)) {
        me->build_refusals++;
        return 0;
    }
    me->build = 1;
    me->build_zone = zn.kind;
    me->build_cx = zn.cx, me->build_cz = zn.cz, me->build_r = zn.r;
    me->build_x0 = zn.x0, me->build_z0 = zn.z0, me->build_x1 = zn.x1, me->build_z1 = zn.z1;
    me->cam[0] = me->body.x, me->cam[1] = me->body.y + EYE_HEIGHT, me->cam[2] = me->body.z;
    me->cam_yaw = me->body.yaw, me->cam_pitch = me->body.pitch;
    return 1;
}

/* Closes it: the body looks where it looked before. */
static void build_leave(SharedIo* io) {
    if (!me->build) return;
    draft_close();
    me->build = 0;
    me->build_zone = ZONE_NONE;
    if (io) { /* the look angles the app sends now are the camera's: the body takes back its own */
        me->base_yaw = io->look_yaw + me->rate_yaw - me->body.yaw;
        me->base_pitch = io->look_pitch - 0.25f + me->rate_pitch - me->body.pitch;
    }
}

/* Whether the player the rules act for may, from the build mode, do [right]
 * (LAND_BUILD, LAND_BREAK) to the block at x, y, z: inside the zone the
 * mode is held in, where a player may change a block (block_may_change),
 * and where the land lets them (land_lets). Whatever stages 3 and 4 put
 * or take asks this, block by block, at the host. */
static int build_may(int x, int y, int z, int right) {
    if (!me->build) return 0;
    BuildZone zn = build_zone_of(me);
    return build_zone_holds(&zn, x + 0.5f, z + 0.5f, 0) && block_may_change(x, y, z) && land_lets(me, x, y, z, right);
}

/* ---- Each step ---------------------------------------------------------------- */

/* The build mode's asks (SharedIo.build_asks, held bits: a press is the
 * step it shows up in), and the free camera: the stick or the keys move it
 * along where it looks, looking turns it, a pinch (build_zoom) brings it
 * nearer or farther, through blocks; it stays in the zone and over the
 * ground's floor. The zone is asked again each step: if it is gone (the
 * beacon went out), the mode closes and the screen says so; if it changed,
 * the mode keeps the new one.
 * While in the mode, placing and breaking draw (drafts.c), and the body
 * is kept: nothing hurts it or takes it (step.c, creatures.c). */
static void step_build(SharedIo* io, float dt, int paused) {
    int asks = io->build_asks, pressed = asks & ~me->build_asks_was;
    me->build_asks_was = asks;
    int zoom = io->build_zoom, zoomed = (int16_t)(zoom - me->build_zoom_seen);
    me->build_zoom_seen = zoom;
    if (pressed & BUILD_ASK_TOGGLE) {
        if (me->build) build_leave(io);
        else build_enter();
    }
    if (me->build_closed_for > 0) me->build_closed_for = me->build_closed_for > dt ? me->build_closed_for - dt : 0;
    if (!me->build) return;
    if (me->grab_by >= 0) { /* caught: back in the body */
        build_leave(io);
        return;
    }
    BuildZone was_zone = build_zone_of(me), now;
    if (!build_zone_at(me->body.x, me->body.z, &now)) { /* the beacon went out, the zone is gone: the mode closes, and says so */
        build_leave(io);
        me->build_closes++;
        me->build_closed_for = BUILD_CLOSED_SHOWN;
        return;
    }
    if (memcmp(&now, &was_zone, sizeof now)) { /* it grew or shrank (a beacon's level, a nearer one went out): the mode follows */
        me->build_zone = now.kind;
        me->build_cx = now.cx, me->build_cz = now.cz, me->build_r = now.r;
        me->build_x0 = now.x0, me->build_z0 = now.z0, me->build_x1 = now.x1, me->build_z1 = now.z1;
    }
    int acts = io->places - me->seen_places, takes = io->breaks - me->seen_breaks;
    me->seen_breaks = io->breaks;
    me->seen_places = io->places;
    acts = acts < 0 ? 0 : acts > 4 ? 4 : acts; /* a few a step at the most */
    takes = takes < 0 ? 0 : takes > 4 ? 4 : takes;
    me->rate_yaw += io->look_rate_yaw * dt;
    me->rate_pitch += io->look_rate_pitch * dt;
    me->cam_yaw = io->look_yaw - me->base_yaw + me->rate_yaw;
    me->cam_pitch = io->look_pitch - me->base_pitch - 0.25f + me->rate_pitch;
    if (me->cam_pitch > 1.5f) { me->rate_pitch -= me->cam_pitch - 1.5f; me->cam_pitch = 1.5f; }
    if (me->cam_pitch < -1.5f) { me->rate_pitch -= me->cam_pitch + 1.5f; me->cam_pitch = -1.5f; }
    if (paused) return;
    float mx = io->move_x >= -1 && io->move_x <= 1 ? io->move_x : 0, my = io->move_y >= -1 && io->move_y <= 1 ? io->move_y : 0;
    float cy = cosf(me->cam_yaw), sy = sinf(me->cam_yaw), cp = cosf(me->cam_pitch), sp = sinf(me->cam_pitch);
    float ahead[3] = {cp * sy, sp, -cp * cy}, right[3] = {cy, 0, sy};
    float step = BUILD_CAM_SPEED * dt, near = (float)zoomed;
    for (int a = 0; a < 3; a++) /* through blocks too: what stands between it and the body is not drawn (blocks.c) */
        me->cam[a] += (ahead[a] * my + right[a] * mx) * step + ahead[a] * near + (a == 1 && io->jump ? step : 0);
    BuildZone zn = build_zone_of(me);
    build_zone_keep(&zn, &me->cam[0], &me->cam[2]);
    me->cam[1] = me->cam[1] < 1 ? 1 : me->cam[1] > WY + BUILD_CAM_ABOVE ? WY + BUILD_CAM_ABOVE : me->cam[1];
    draft_step(io, pressed, acts, takes, dt); /* the tools, from where the camera is now (drafts.c) */
}
