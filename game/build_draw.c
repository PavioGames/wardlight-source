/* Wardlight: how the build mode (build.c) is drawn: the wall where its
 * zone ends. The free camera and the cut at the zone's edge are in
 * blocks.c's frame (the view, OUT_OF_ZONE) and in the world's shader
 * (ZONE). Drawing only: the rules do not need it.
 * Part of the game's one translation unit: included by blocks.c, in its
 * order (see the list there). */

#define BUILD_WALL_SEGMENTS 96 /* a round zone's wall, in so many flat pieces */
#define BUILD_WALL_TOP (WY + 8)

/* One quad of the wall, from a to b on the ground, from y 0 to the top,
 * as two triangles of x, y, z and how far along the wall (in blocks). */
static int wall_quad(float (*out)[4], int n, float ax, float az, float bx, float bz, float along_a, float along_b) {
    const float v[6][4] = {{ax, 0, az, along_a}, {bx, 0, bz, along_b}, {bx, BUILD_WALL_TOP, bz, along_b},
                           {ax, 0, az, along_a}, {bx, BUILD_WALL_TOP, bz, along_b}, {ax, BUILD_WALL_TOP, az, along_a}};
    memcpy(out[n], v, sizeof v);
    return n + 6;
}

/* The wall of the zone into out (room for (BUILD_WALL_SEGMENTS + 4) * 6
 * vertices). Returns the vertices. */
static int build_wall(const BuildZone* zn, float (*out)[4]) {
    int n = 0;
    if (zn->kind == ZONE_ROUND) {
        float step = 6.2831853f / BUILD_WALL_SEGMENTS, piece = zn->r * step;
        for (int k = 0; k < BUILD_WALL_SEGMENTS; k++) {
            float a = k * step, b = a + step;
            n = wall_quad(out, n, zn->cx + zn->r * cosf(a), zn->cz + zn->r * sinf(a), zn->cx + zn->r * cosf(b), zn->cz + zn->r * sinf(b), k * piece, (k + 1) * piece);
        }
    } else if (zn->kind == ZONE_BOX) {
        float w = zn->x1 - zn->x0, d = zn->z1 - zn->z0;
        n = wall_quad(out, n, zn->x0, zn->z0, zn->x1, zn->z0, 0, w);
        n = wall_quad(out, n, zn->x1, zn->z0, zn->x1, zn->z1, w, w + d);
        n = wall_quad(out, n, zn->x1, zn->z1, zn->x0, zn->z1, w + d, w + d + w);
        n = wall_quad(out, n, zn->x0, zn->z1, zn->x0, zn->z0, w + d + w, w + d + w + d);
    }
    return n;
}

/* ---- The draft, the box and the copy -------------------------------------- */

/* What is drawn in the mode (drafts.c), see-through and blue-violet over the
 * world: the draft's ghosts (in survival: what is still to build, the cells
 * of the draft the world does not have yet; out of the mode, the player's
 * plans put in the world, fainter), the copy's ghost while pasting, the box
 * selected with its handles on top and at the foot, the first corner of a
 * two-touch tool and the cell the finger points at. Each face carries where
 * it is on itself (0 to 1), so the shader draws its edges as lines.
 *
 * The draft and the copy are the host's (drafting[], placed[]): a client is
 * told only the box and where the ghost goes, and draws the copy as its box. */
#define GHOST_MOST 6000   /* cubes in the ghosts' mesh, at most */
#define GHOST_REACH 48    /* blocks from the eye a ghost shows within */
#define GHOST_FLOATS 6    /* a vertex: x, y, z, u, v, kind */
#define GHOST_EVERY 30    /* frames between looks at what the world has built */
enum { GHOST_DRAFT, GHOST_COPY, GHOST_BOX, GHOST_HANDLE, GHOST_HANDLE_ON, GHOST_AIM, GHOST_PLACED, GHOST_LOOSE };

/* One face of the box lo..hi (its corners as face_corners has them) into
 * out at n, as two triangles. Returns n + 6. */
static int ghost_face(float (*out)[GHOST_FLOATS], int n, const float* lo, const float* hi, int face, int kind) {
    static const float uv[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    static const int order[6] = {0, 1, 2, 0, 2, 3};
    for (int k = 0; k < 6; k++) {
        const int* c = face_corners[face][order[k]];
        float* v = out[n + k];
        for (int a = 0; a < 3; a++) v[a] = c[a] ? hi[a] : lo[a];
        v[3] = uv[order[k]][0], v[4] = uv[order[k]][1], v[5] = (float)kind;
    }
    return n + 6;
}

/* All six faces of the box lo..hi. */
static int ghost_box(float (*out)[GHOST_FLOATS], int n, const float* lo, const float* hi, int kind) {
    for (int f = 0; f < 6; f++) n = ghost_face(out, n, lo, hi, f, kind);
    return n;
}

/* Whether the world at x, y, z already has what a ghost asks for there. */
static int ghost_built(int x, int y, int z, int block, int form) {
    return block_at(x, y, z) == block && form_at(x, y, z) == form;
}

/* A cube of a ghost at x, y, z (in the world at x, y, z plus shift) into
 * out, the faces [hidden] says nothing hides: a hair inside its cell
 * where the world has air, a hair outside where it has another block, so
 * neither flickers against the world's faces. */
static int ghost_cube(float (*out)[GHOST_FLOATS], int n, int x, int y, int z, const int* shift, int hidden, int kind) {
    float e = block_at(x + shift[0], y + shift[1], z + shift[2]) == AIR ? 0.02f : -0.02f;
    float lo[3] = {x + e, y + e, z + e}, hi[3] = {x + 1 - e, y + 1 - e, z + 1 - e};
    for (int f = 0; f < 6; f++)
        if (!(hidden >> f & 1)) n = ghost_face(out, n, lo, hi, f, kind);
    return n;
}

/* Of the player me, the cells of their draft (in the mode) or of the plans
 * they put in the world (out of it) within GHOST_REACH of ex, ey, ez that
 * the world does not have yet, as ghosts into out (GHOST_MOST * 36
 * vertices). Returns the vertices. The host's alone (see above). */
static int ghost_draft(float (*out)[GHOST_FLOATS], float ex, float ey, float ez) {
    static const int none[3] = {0, 0, 0};
    int n = 0, cubes = 0;
    const Drafting* d = draft_of(me);
    if (me->build && d->on && d->owner == me->id) {
        if (d->creative) return 0; /* creative draws into the world itself */
        for (int k = 0; k < d->count && cubes < GHOST_MOST; k++) {
            const DraftCell* c = &d->cells[k];
            if (c->block == AIR) continue;
            int x = d->ox + (int)(d->keys[k] % PLAN_SIDE_MOST), z = d->oz + (int)(d->keys[k] / PLAN_SIDE_MOST % PLAN_SIDE_MOST);
            int y = (int)(d->keys[k] / (PLAN_SIDE_MOST * PLAN_SIDE_MOST));
            if (fabsf(x + 0.5f - ex) > GHOST_REACH || fabsf(y + 0.5f - ey) > GHOST_REACH || fabsf(z + 0.5f - ez) > GHOST_REACH) continue;
            if (ghost_built(x, y, z, c->block, c->form)) continue;
            int hidden = 0;
            for (int f = 0; f < 6; f++) {
                const int* m = face_normal[f];
                DraftCell o = draft_cell(d, x + m[0], y + m[1], z + m[2]);
                if (o.block != AIR && !ghost_built(x + m[0], y + m[1], z + m[2], o.block, o.form)) hidden |= 1 << f; /* another ghost: inside */
            }
            n = ghost_cube(out, n, x, y, z, none, hidden, GHOST_DRAFT);
            cubes++;
        }
        return n;
    }
    if (!at_home) return 0;
    for (int i = 0; i < PLACED_MOST && cubes < GHOST_MOST; i++) {
        const Placed* pl = &placed[i];
        if (!pl->plan || pl->owner != me->id) continue;
        Plan p = {0};
        if (!plan_decode(pl->plan, pl->size, &p)) continue;
        if (pl->x + p.sx < ex - GHOST_REACH || pl->x > ex + GHOST_REACH || pl->z + p.sz < ez - GHOST_REACH || pl->z > ez + GHOST_REACH) {
            plan_clear(&p);
            continue;
        }
        for (int r = 0; r < p.run_count && cubes < GHOST_MOST; r++) {
            const PlanRun* run = &p.runs[r];
            if (run->block == AIR) continue;
            for (uint32_t at = run->start; at < run->start + run->length && cubes < GHOST_MOST; at++) {
                int px = (int)(at % (uint32_t)p.sx), pz = (int)(at / (uint32_t)p.sx % (uint32_t)p.sz), py = (int)(at / ((uint32_t)p.sx * (uint32_t)p.sz));
                int x = pl->x + px, y = pl->y + py, z = pl->z + pz;
                if (fabsf(x + 0.5f - ex) > GHOST_REACH || fabsf(y + 0.5f - ey) > GHOST_REACH || fabsf(z + 0.5f - ez) > GHOST_REACH) continue;
                if (block_at(x, y, z) == run->block) continue; /* built (a carving or form as near as this look goes) */
                int hidden = 0;
                for (int f = 0; f < 6; f++) {
                    const int* m = face_normal[f];
                    int qx = px + m[0], qy = py + m[1], qz = pz + m[2];
                    if (qx < 0 || qy < 0 || qz < 0 || qx >= p.sx || qy >= p.sy || qz >= p.sz) continue;
                    const PlanRun* o = plan_at(&p, qx, qy, qz);
                    if (o->block != AIR && block_at(x + m[0], y + m[1], z + m[2]) != o->block) hidden |= 1 << f;
                }
                n = ghost_cube(out, n, x, y, z, none, hidden, GHOST_PLACED);
                cubes++;
            }
        }
        plan_clear(&p);
    }
    return n;
}

/* The copy's ghost, its corner at 0, 0, 0 (the shader moves it to
 * build_ghost_at): its blocks, into out (GHOST_MOST * 36 vertices); with
 * more than GHOST_MOST of them, none (its box alone shows). The host's
 * alone. Returns the vertices. */
static int ghost_copy(float (*out)[GHOST_FLOATS]) {
    const Drafting* d = draft_of(me);
    if (!d->on || d->owner != me->id || !d->copy.sx) return 0;
    const Plan* p = &d->copy;
    uint32_t blocks = 0;
    for (int r = 0; r < p->run_count; r++)
        if (p->runs[r].block != AIR) blocks += p->runs[r].length;
    if (blocks > GHOST_MOST) return 0;
    static const int far_away[3] = {-1000000, 0, 0}; /* where block_at says air: drawn a hair inside */
    int n = 0;
    for (int r = 0; r < p->run_count; r++) {
        const PlanRun* run = &p->runs[r];
        if (run->block == AIR) continue;
        for (uint32_t at = run->start; at < run->start + run->length; at++) {
            int x = (int)(at % (uint32_t)p->sx), z = (int)(at / (uint32_t)p->sx % (uint32_t)p->sz), y = (int)(at / ((uint32_t)p->sx * (uint32_t)p->sz));
            int hidden = 0;
            for (int f = 0; f < 6; f++) {
                const int* m = face_normal[f];
                int qx = x + m[0], qy = y + m[1], qz = z + m[2];
                if (qx >= 0 && qy >= 0 && qz >= 0 && qx < p->sx && qy < p->sy && qz < p->sz && plan_at(p, qx, qy, qz)->block != AIR) hidden |= 1 << f;
            }
            n = ghost_cube(out, n, x, y, z, far_away, hidden, GHOST_COPY);
        }
    }
    return n;
}

/* What the screen shows of the tools this frame, from the player's seat
 * (a client's too): the box selected and its handles (the one in use
 * lit), the copy's box while pasting, the first corner, and the cell the
 * finger points at. Into out (room for GHOST_TOOLS_MOST vertices).
 * Returns the vertices. */
#define GHOST_TOOLS_MOST (6 * 36)
static int ghost_tools(float (*out)[GHOST_FLOATS]) {
    int n = 0, tool = me->build_tool_now;
    if (me->build_sel) {
        const int* a = me->build_sel_lo;
        const int* b = me->build_sel_hi;
        float lo[3] = {a[0] - 0.03f, a[1] - 0.03f, a[2] - 0.03f}, hi[3] = {b[0] + 1.03f, b[1] + 1.03f, b[2] + 1.03f};
        n = ghost_box(out, n, lo, hi, GHOST_BOX);
        float mx = (lo[0] + hi[0]) / 2, mz = (lo[2] + hi[2]) / 2, s = 0.3f;
        float top_lo[3] = {mx - s, hi[1] + 0.35f, mz - s}, top_hi[3] = {mx + s, hi[1] + 0.55f, mz + s};
        float foot_lo[3] = {mx - s, lo[1] - 0.55f, mz - s}, foot_hi[3] = {mx + s, lo[1] - 0.35f, mz + s};
        n = ghost_box(out, n, top_lo, top_hi, tool == DRAW_TOP ? GHOST_HANDLE_ON : GHOST_HANDLE);
        n = ghost_box(out, n, foot_lo, foot_hi, tool == DRAW_FOOT ? GHOST_HANDLE_ON : GHOST_HANDLE);
    }
    if (me->build_ghost) {
        const int* g = me->build_ghost_at;
        const int* s = me->build_ghost_size;
        float lo[3] = {g[0] - 0.03f, g[1] - 0.03f, g[2] - 0.03f}, hi[3] = {g[0] + s[0] + 0.03f, g[1] + s[1] + 0.03f, g[2] + s[2] + 0.03f};
        n = ghost_box(out, n, lo, hi, GHOST_BOX);
    }
    if (!me->build_aim_ok) return n;
    const int* at = tool == DRAW_SELECT || tool == DRAW_TOP || tool == DRAW_FOOT ? me->build_hit : me->build_aim;
    if (me->build_corner_set) { /* from the first corner to where the finger is: what the second touch makes */
        const int* c = me->build_corner;
        float lo[3], hi[3];
        for (int k = 0; k < 3; k++) lo[k] = (float)(c[k] < at[k] ? c[k] : at[k]) - 0.02f, hi[k] = (float)(c[k] > at[k] ? c[k] : at[k]) + 1.02f;
        if (tool == DRAW_FLOOR) lo[1] = c[1] - 0.02f, hi[1] = c[1] + 1.02f;
        n = ghost_box(out, n, lo, hi, GHOST_AIM);
    } else if (tool != DRAW_PASTE && tool != DRAW_TOP && tool != DRAW_FOOT) {
        float lo[3] = {at[0] - 0.02f, at[1] - 0.02f, at[2] - 0.02f}, hi[3] = {at[0] + 1.02f, at[1] + 1.02f, at[2] + 1.02f};
        n = ghost_box(out, n, lo, hi, GHOST_AIM);
    }
    return n;
}

/* Loose blocks (parts.c: struck loose with the hammer, they may move) near
 * the eye, so a player sees which are: a thin dark seam round each, a hair
 * outside the block, as a block standing apart from the wall. Into out at
 * n, the nearest first as the list goes, up to LOOSE_SHOWN within
 * LOOSE_SHOWN_NEAR blocks. Returns the new n. The host's alone: the list
 * does not reach a client yet. */
#define LOOSE_SHOWN 64
#define LOOSE_SHOWN_NEAR 16.0f
#define GHOST_LOOSE_MOST (LOOSE_SHOWN * 36)
static int ghost_loose(float (*out)[GHOST_FLOATS], int n, float ex, float ey, float ez) {
    int shown = 0;
    for (int k = 0; k < place_loose.count && shown < LOOSE_SHOWN; k++) {
        const Loose* l = &place_loose.at[k];
        float dx = l->x + 0.5f - ex, dy = l->y + 0.5f - ey, dz = l->z + 0.5f - ez;
        if (dx * dx + dy * dy + dz * dz > LOOSE_SHOWN_NEAR * LOOSE_SHOWN_NEAR) continue;
        float lo[3] = {l->x - 0.012f, l->y - 0.012f, l->z - 0.012f}, hi[3] = {l->x + 1.012f, l->y + 1.012f, l->z + 1.012f};
        n = ghost_box(out, n, lo, hi, GHOST_LOOSE);
        shown++;
    }
    return n;
}
