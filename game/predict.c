/* Wardlight: a client shows its own player moving at once.
 *
 * The host decides where every body is (net.c), and its word takes a trip
 * across the network to come back: walking would answer the hand late.
 * So a client moves its own player itself, with the same body_walk the
 * host uses and the asks of each frame, numbered (SharedIo.move_seq). When
 * the host's state comes it says the last ask it had used
 * (SharedIo.move_acked): the client starts again from the body the host
 * sent, walks again the asks the host has not used yet, and whatever is
 * left between what it showed and that is let go of over a moment (no
 * jolt). A big gap (a teleport, waking at the start, another place) is
 * taken at once.
 *
 * Only the walking body is foretold. Breaking, placing, chests and the
 * rest still wait for the host, and the host never takes a position from
 * a client: it moves each body itself from the asks, against its own
 * blocks, so a client cannot walk faster or through a wall.
 *
 * Kept apart from the network so the tests can play it with delay and
 * loss of their own; a vehicle would be foretold the same way, with its
 * own step instead of body_walk. Part of net.c: no drawing here. */

#define PREDICT_ASKS 240     /* asks waiting for the host: four seconds of frames */
#define PREDICT_SNAP 3.0f    /* blocks: a correction this big is taken at once */
#define PREDICT_EASE 12.0f   /* how fast a small correction fades, per second */

typedef struct {
    uint32_t seq;
    MoveAsk ask;
    float yaw, dt;
} PredictAsk;

typedef struct {
    int on;               /* it has a body to move */
    Player body;          /* where the player is, as foretold */
    float off[3];         /* what is shown minus that: a correction left to fade */
    uint32_t seq;         /* the last ask numbered */
    PredictAsk asks[PREDICT_ASKS];
    int count;            /* asks the host has not used yet, oldest first */
    int snaps;            /* corrections taken at once, counted for the tests */
} Predict;

/* Starts again from body, with nothing waiting and nothing to fade. */
static void predict_reset(Predict* p, const Player* body) {
    p->on = 1;
    p->body = *body;
    p->off[0] = p->off[1] = p->off[2] = 0;
    p->count = 0;
}

/* The host's word: its body after the asks up to acked. snap: take it at
 * once (a jump the host made the body take: waking, another place).
 * Returns how far the foretold place was from the one the host's word
 * puts it at, in blocks: the prediction's error (0 for a told snap, or
 * with nothing foretold yet; a NaN from the host counts as far). */
static float predict_hear(Predict* p, const Player* host_body, uint32_t acked, int snap) {
    int used = 0;
    while (used < p->count && (int32_t)(p->asks[used].seq - acked) <= 0) used++;
    memmove(p->asks, p->asks + used, sizeof p->asks[0] * (size_t)(p->count - used));
    p->count -= used;
    Player now = *host_body;
    for (int i = 0; i < p->count; i++) {
        now.yaw = p->asks[i].yaw;
        body_walk(&now, &p->asks[i].ask, p->asks[i].dt);
    }
    float mx = p->body.x - now.x, my = p->body.y - now.y, mz = p->body.z - now.z, miss = sqrtf(mx * mx + my * my + mz * mz);
    if (!(miss >= 0)) miss = PREDICT_SNAP; /* NaN */
    if (!p->on || snap) miss = 0;
    float dx = p->body.x + p->off[0] - now.x, dy = p->body.y + p->off[1] - now.y, dz = p->body.z + p->off[2] - now.z;
    if (!p->on || snap || !(dx * dx + dy * dy + dz * dz <= PREDICT_SNAP * PREDICT_SNAP)) { /* NaN fails too */
        p->off[0] = p->off[1] = p->off[2] = 0;
        p->snaps += p->on;
    } else {
        p->off[0] = dx; p->off[1] = dy; p->off[2] = dz;
    }
    p->body = now;
    p->on = 1;
    return miss;
}

/* This frame's asks: numbered, kept until the host has used them, and the
 * body moves with them now. Returns their number. */
static uint32_t predict_ask(Predict* p, const MoveAsk* a, float yaw, float dt) {
    p->seq++;
    if (p->count == PREDICT_ASKS) { /* the host is far behind: the oldest goes (a correction will come) */
        memmove(p->asks, p->asks + 1, sizeof p->asks[0] * (PREDICT_ASKS - 1));
        p->count--;
    }
    p->asks[p->count++] = (PredictAsk){p->seq, *a, yaw, dt};
    p->body.yaw = yaw;
    body_walk(&p->body, a, dt);
    return p->seq;
}

/* A correction fades as time passes. */
static void predict_fade(Predict* p, float dt) {
    float k = expf(-dt * PREDICT_EASE);
    for (int i = 0; i < 3; i++) p->off[i] *= k;
}

/* Where the player is shown: foretold, with what is left of a correction. */
static Player predict_shown(const Predict* p) {
    Player b = p->body;
    b.x += p->off[0];
    b.y += p->off[1];
    b.z += p->off[2];
    return b;
}
