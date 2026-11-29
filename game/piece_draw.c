/* Wardlight: pieces made by steps, drawn smooth. A piece is not a block: it
 * is how it was made, a short list of steps in whole numbers (lengths in
 * 64ths of a block, angles in 256ths of a turn, so every machine makes the
 * same piece), and its mesh is made from those steps:
 * - a round profile (its radius and its wall; no wall, solid) carried
 *   along a path of straight lengths and bends (a bend: its radius, how
 *   far it turns, and which way round the path it turns), which makes a
 *   tube, an elbow or an S;
 * - a turned part on the path's axis where it is (its radius, thickness
 *   and hub), which makes a wheel or a disc.
 * A tube's texture runs around it and along it, a wheel's across its
 * faces, from the picture of the block of its matter, so the iron of a
 * pipe looks like the iron of a block. Light: the sun by its normal and the
 * lamps' light where the piece is.
 *
 * Here only the drawing: where pieces are kept, how they cross the network
 * and what the laws make of them come later; for now a few test pieces
 * stand before the start (WARDLIGHT_TEST_PIECES=1) to be looked at.
 * Drawing only: the rules do not need it.
 * Part of the game's one translation unit: included by blocks.c, in its
 * order (see the list there). */

#define PIECE_STEPS_MOST 16 /* steps in one piece */
#define PIECE_UNIT 64.0f    /* lengths: 64ths of a block */
#define PIECE_TURN 256.0f   /* angles: 256ths of a turn */
#define PIECE_SIDES 16      /* round faces: so many sides */
#define PIECE_FLOATS 10     /* a vertex: x, y, z, normal, u, v, its picture's layer, the lamps' light */

enum { MADE_ROUND, MADE_LINE, MADE_BEND, MADE_WHEEL };

/* One step: MADE_ROUND a = radius, b = wall (0: solid); MADE_LINE a =
 * length; MADE_BEND a = radius, b = how far it turns, c = which way round
 * the path (0: toward the path's up); MADE_WHEEL a = radius, b = half its
 * thickness, c = its hub's radius (0: none). */
typedef struct {
    uint8_t kind;
    int16_t a, b, c;
} MadeStep;

typedef struct {
    int x, y, z;          /* where it starts, in 64ths of a block */
    int16_t yaw, pitch;   /* which way its path starts */
    int block;            /* its matter, as a block's picture */
    int steps;
    MadeStep step[PIECE_STEPS_MOST];
} MadePiece;

typedef struct {
    float p[3], t[3], n[3], b[3]; /* where the path is, along it, its up and its side */
    float along;                  /* blocks walked so far (the texture along it) */
} MadeFrame;

static void piece_vertex(float (*out)[PIECE_FLOATS], int* n, int room, const float* p, const float* nm, float u, float v) {
    if (*n >= room) return;
    float* o = out[(*n)++];
    o[0] = p[0], o[1] = p[1], o[2] = p[2], o[3] = nm[0], o[4] = nm[1], o[5] = nm[2], o[6] = u, o[7] = v, o[8] = 0, o[9] = 0;
}

/* A quad of four corners (each a point, a normal, u and v), as two triangles. */
static void piece_quad(float (*out)[PIECE_FLOATS], int* n, int room, const float (*c)[8]) {
    static const int order[6] = {0, 1, 2, 0, 2, 3};
    for (int k = 0; k < 6; k++) piece_vertex(out, n, room, c[order[k]], c[order[k]] + 3, c[order[k]][6], c[order[k]][7]);
}

/* The point of a ring of radius r round frame f, at side s (of PIECE_SIDES), and its outward normal. */
static void piece_ring_at(const MadeFrame* f, float r, int s, float* p, float* nm) {
    float a = 6.2831853f * s / PIECE_SIDES, cs = cosf(a), sn = sinf(a);
    for (int k = 0; k < 3; k++) {
        nm[k] = f->n[k] * cs + f->b[k] * sn;
        p[k] = f->p[k] + nm[k] * r;
    }
}

/* The wall between two rings of the profile (radius r) at frames f0 and f1:
 * outside, or (inside) the hollow's, facing in. */
static void piece_band(float (*out)[PIECE_FLOATS], int* n, int room, const MadeFrame* f0, const MadeFrame* f1, float r, int inside) {
    for (int s = 0; s < PIECE_SIDES; s++) {
        float c[4][8];
        const MadeFrame* fr[4] = {f0, f0, f1, f1};
        int sd[4] = {s, s + 1, s + 1, s};
        for (int k = 0; k < 4; k++) {
            int kk = inside ? 3 - k : k; /* the other way round inside, so its front faces in */
            piece_ring_at(fr[kk], r, sd[kk], c[k], c[k] + 3);
            if (inside) c[k][3] = -c[k][3], c[k][4] = -c[k][4], c[k][5] = -c[k][5];
            c[k][6] = r * 6.2831853f * sd[kk] / PIECE_SIDES; /* around, in blocks */
            c[k][7] = fr[kk]->along;
        }
        piece_quad(out, n, room, c);
    }
}

/* The flat ring closing the profile at frame f (from r0 to r1, facing
 * along t, or back when [back]). */
static void piece_cap(float (*out)[PIECE_FLOATS], int* n, int room, const MadeFrame* f, float r0, float r1, int back) {
    float nm[3] = {back ? -f->t[0] : f->t[0], back ? -f->t[1] : f->t[1], back ? -f->t[2] : f->t[2]};
    for (int s = 0; s < PIECE_SIDES; s++) {
        float c[4][8], d[3];
        int sd[4] = {s, s + 1, s + 1, s};
        float rr[4] = {r1, r1, r0, r0};
        for (int k = 0; k < 4; k++) {
            int kk = back ? 3 - k : k;
            piece_ring_at(f, rr[kk], sd[kk], c[k], d);
            memcpy(c[k] + 3, nm, sizeof nm);
            float a = 6.2831853f * sd[kk] / PIECE_SIDES;
            c[k][6] = rr[kk] * cosf(a), c[k][7] = rr[kk] * sinf(a); /* across the face, in blocks */
        }
        piece_quad(out, n, room, c);
    }
}

static void piece_turn(float* v, const float* axis, float a) { /* v turned by a round the unit axis */
    float c = cosf(a), s = sinf(a), d = v[0] * axis[0] + v[1] * axis[1] + v[2] * axis[2];
    float x[3] = {axis[1] * v[2] - axis[2] * v[1], axis[2] * v[0] - axis[0] * v[2], axis[0] * v[1] - axis[1] * v[0]};
    for (int k = 0; k < 3; k++) v[k] = v[k] * c + x[k] * s + axis[k] * d * (1 - c);
}

/* A wheel on the path's axis at frame f: its rim, its two faces and its hub's wall. */
static void piece_wheel(float (*out)[PIECE_FLOATS], int* n, int room, const MadeFrame* f, float r, float half, float hub) {
    MadeFrame a = *f, b = *f;
    for (int k = 0; k < 3; k++) a.p[k] -= f->t[k] * half, b.p[k] += f->t[k] * half;
    a.along = 0, b.along = 2 * half;
    piece_band(out, n, room, &a, &b, r, 0);
    piece_cap(out, n, room, &a, hub, r, 1);
    piece_cap(out, n, room, &b, hub, r, 0);
    if (hub > 0) piece_band(out, n, room, &a, &b, hub, 1);
}

/* The mesh of piece pc into out (room vertices). Returns the vertices. */
static int piece_mesh(const MadePiece* pc, float (*out)[PIECE_FLOATS], int room) {
    int n = 0;
    MadeFrame f = {{pc->x / PIECE_UNIT, pc->y / PIECE_UNIT, pc->z / PIECE_UNIT}, {0}, {0}, {0}, 0};
    float yaw = pc->yaw * 6.2831853f / PIECE_TURN, pitch = pc->pitch * 6.2831853f / PIECE_TURN;
    f.t[0] = cosf(pitch) * sinf(yaw), f.t[1] = sinf(pitch), f.t[2] = -cosf(pitch) * cosf(yaw);
    f.n[0] = -sinf(pitch) * sinf(yaw), f.n[1] = cosf(pitch), f.n[2] = sinf(pitch) * cosf(yaw);
    f.b[0] = f.t[1] * f.n[2] - f.t[2] * f.n[1], f.b[1] = f.t[2] * f.n[0] - f.t[0] * f.n[2], f.b[2] = f.t[0] * f.n[1] - f.t[1] * f.n[0];
    float r = 0.25f, wall = 0; /* until a profile is given */
    int open = 0; /* the profile's start is not closed yet */
    for (int i = 0; i < pc->steps && i < PIECE_STEPS_MOST; i++) {
        const MadeStep* st = &pc->step[i];
        float inner = wall > 0 && wall < r ? r - wall : 0;
        switch (st->kind) {
        case MADE_ROUND:
            r = st->a / PIECE_UNIT, wall = st->b / PIECE_UNIT;
            r = r < 0.02f ? 0.02f : r > 4 ? 4 : r;
            break;
        case MADE_LINE: {
            if (!open) piece_cap(out, &n, room, &f, inner, r, 1), open = 1;
            MadeFrame g = f;
            float len = st->a / PIECE_UNIT;
            for (int k = 0; k < 3; k++) g.p[k] += f.t[k] * len;
            g.along += len;
            piece_band(out, &n, room, &f, &g, r, 0);
            if (inner > 0) piece_band(out, &n, room, &f, &g, inner, 1);
            f = g;
            break;
        }
        case MADE_BEND: {
            if (!open) piece_cap(out, &n, room, &f, inner, r, 1), open = 1;
            float radius = st->a / PIECE_UNIT, turn = st->b * 6.2831853f / PIECE_TURN, roll = st->c * 6.2831853f / PIECE_TURN;
            float toward[3] = {f.n[0], f.n[1], f.n[2]}; /* the bend's middle is this way from the path */
            piece_turn(toward, f.t, roll);
            float axis[3] = {f.t[1] * toward[2] - f.t[2] * toward[1], f.t[2] * toward[0] - f.t[0] * toward[2], f.t[0] * toward[1] - f.t[1] * toward[0]};
            float centre[3] = {f.p[0] + toward[0] * radius, f.p[1] + toward[1] * radius, f.p[2] + toward[2] * radius};
            int parts = (int)(fabsf(turn) / (6.2831853f / PIECE_SIDES)) + 1;
            for (int k = 1; k <= parts; k++) {
                MadeFrame g = f;
                float a = turn / parts, off[3] = {f.p[0] - centre[0], f.p[1] - centre[1], f.p[2] - centre[2]};
                piece_turn(off, axis, a);
                for (int q = 0; q < 3; q++) g.p[q] = centre[q] + off[q];
                piece_turn(g.t, axis, a), piece_turn(g.n, axis, a), piece_turn(g.b, axis, a);
                g.along = f.along + radius * fabsf(a);
                piece_band(out, &n, room, &f, &g, r, 0);
                if (inner > 0) piece_band(out, &n, room, &f, &g, inner, 1);
                f = g;
            }
            break;
        }
        case MADE_WHEEL:
            piece_wheel(out, &n, room, &f, st->a / PIECE_UNIT, st->b / PIECE_UNIT, st->c / PIECE_UNIT);
            break;
        }
    }
    if (open) piece_cap(out, &n, room, &f, wall > 0 && wall < r ? r - wall : 0, r, 0);
    int layer = texture_for(pc->block, 0);
    for (int k = 0; k < n; k++) { /* its picture, and the lamps' light where each corner is */
        out[k][8] = (float)layer;
        out[k][9] = (float)light_at((int)floorf(out[k][0]), (int)floorf(out[k][1]), (int)floorf(out[k][2]));
    }
    return n;
}

/* The pieces to look at (WARDLIGHT_TEST_PIECES=1), from x, y, z on the
 * ground before the start, toward -z: an iron pipe, an iron S, a solid
 * wooden rod bent into an arch, and two wheels on an axle. Returns how many. */
static int pieces_for_test(MadePiece* out, int x, int y, int z) {
    int u = (int)PIECE_UNIT, n = 0;
    MadePiece pipe = {x * u, (y + 1) * u, z * u, 64, 0, METAL, 2, {{MADE_ROUND, 24, 5, 0}, {MADE_LINE, 5 * 64, 0, 0}}};
    MadePiece s = {x * u, (y + 1) * u, (z - 2) * u, 64, 0, METAL, 5,
               {{MADE_ROUND, 20, 4, 0}, {MADE_LINE, 64, 0, 0}, {MADE_BEND, 96, 64, 64}, {MADE_BEND, 96, 64, 192}, {MADE_LINE, 64, 0, 0}}};
    MadePiece arch = {x * u, y * u, (z - 5) * u, 64, 64, WOOD, 3, {{MADE_ROUND, 12, 0, 0}, {MADE_LINE, 32, 0, 0}, {MADE_BEND, 128, 128, 128}}};
    MadePiece axle = {x * u, (y + 1) * u, (z - 8) * u, 64, 0, METAL, 6,
                  {{MADE_ROUND, 5, 0, 0}, {MADE_LINE, 16, 0, 0}, {MADE_WHEEL, 48, 6, 6}, {MADE_LINE, 3 * 64, 0, 0}, {MADE_WHEEL, 48, 6, 6}, {MADE_LINE, 16, 0, 0}}};
    out[n++] = pipe, out[n++] = s, out[n++] = arch, out[n++] = axle;
    return n;
}
