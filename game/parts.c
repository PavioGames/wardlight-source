/* Wardlight: parts that move. Everything put in the world is fixed to it,
 * as a wall is; struck with a hammer, a block comes loose, and loose blocks
 * that touch are one part. Only loose blocks move, so nobody turns a house
 * into a machine by chance; struck again, a loose block is fixed again.
 *
 * Nothing here is a part from a list: what moves a part is the laws. Its
 * weight pulls it down; a closed space it is a wall of (pressure.c)
 * pushes it out with the pressure over the air's, a square metre a face;
 * rubbing takes some of that, and more for each side it fits snug against
 * (a piston in a pipe its size does not drop by its own weight). A part moves along the way the push is
 * strongest, if every block of it has room there (air, or its own place);
 * it never pushes a player or another block out of the way, and never
 * goes into what block_may_change keeps or into another's land. So a loose
 * block in a pipe the size of it is a piston: the steam under it lifts it
 * once the pressure is over its weight, the space grows and the pressure
 * falls, and with nothing under it a loose block falls.
 *
 * The rules keep where each part is and how fast it goes; it moves through
 * the grid a block at a time (set_block, which every player is sent), and
 * how far it is between two blocks (Loose.off) is there for the drawing to
 * make it glide.
 * Part of the rules (sim.c): no drawing here. */

#define LOOSE_MOST 1024     /* loose blocks a place may have */
#define LOOSE_SLOTS (LOOSE_MOST * 2)
#define PART_MOST 64        /* blocks one part may have */
#define PART_EVERY 2        /* steps between two moves of the parts */
#define PART_RUB 0.1f       /* of its weight, what rubbing takes from a part that moves */
#define PART_FIT 0.3f       /* of a block's weight, what holds it for each side it fits against (a piston in its pipe) */
#define GRAVITY 9.81f

typedef struct {
    int16_t x, y, z;
    uint8_t way;   /* the way it is moving (a face, 0 to 5), or 6: still */
    uint8_t unused;
    float v;       /* blocks a second, along way */
    float off;     /* how far past its block, along way (0 to 1) */
} Loose;

typedef struct {
    Loose* at;     /* LOOSE_MOST, allocated with the first */
    int16_t* slot; /* where each position is: an open table of LOOSE_SLOTS */
    int count;
} LooseSet;
static LooseSet loose_in[MAX_DIMS];
#define place_loose (loose_in[here_i])
#define LOOSE_STILL 6

static void parts_clear(int d) {
    free(loose_in[d].at);
    free(loose_in[d].slot);
    memset(&loose_in[d], 0, sizeof loose_in[d]);
}

static uint32_t loose_slot_of(int x, int y, int z) { return hash3(x * 7 + 3, y, z) & (LOOSE_SLOTS - 1); }

/* The loose block at x, y, z of the place the rules act in, or -1. */
static int loose_find(int x, int y, int z) {
    if (!place_loose.slot) return -1;
    for (uint32_t i = loose_slot_of(x, y, z);; i = (i + 1) & (LOOSE_SLOTS - 1)) {
        int k = place_loose.slot[i];
        if (k < 0) return -1;
        const Loose* l = &place_loose.at[k];
        if (l->x == x && l->y == y && l->z == z) return k;
    }
}

static void loose_index(int k) {
    const Loose* l = &place_loose.at[k];
    uint32_t i = loose_slot_of(l->x, l->y, l->z);
    while (place_loose.slot[i] >= 0) i = (i + 1) & (LOOSE_SLOTS - 1);
    place_loose.slot[i] = (int16_t)k;
}

/* Builds the table again (after parts moved: few, and rarely). */
static void loose_reindex(void) {
    for (int i = 0; i < LOOSE_SLOTS; i++) place_loose.slot[i] = -1;
    for (int k = 0; k < place_loose.count; k++) loose_index(k);
}

/* Looses the block at x, y, z. Returns its number, or -1. */
static int loose_add(int x, int y, int z) {
    if (x < 0 || z < 0 || y < 0 || x >= WX || z >= WZ || y >= WY || loose_find(x, y, z) >= 0) return -1;
    if (!place_loose.at) {
        place_loose.at = malloc(sizeof(Loose) * LOOSE_MOST);
        place_loose.slot = malloc(sizeof(int16_t) * LOOSE_SLOTS);
        if (!place_loose.at || !place_loose.slot) {
            parts_clear(here_i);
            return -1;
        }
        place_loose.count = 0;
        for (int i = 0; i < LOOSE_SLOTS; i++) place_loose.slot[i] = -1;
    }
    if (place_loose.count == LOOSE_MOST) return -1;
    int k = place_loose.count++;
    place_loose.at[k] = (Loose){(int16_t)x, (int16_t)y, (int16_t)z, LOOSE_STILL, 0, 0, 0};
    loose_index(k);
    return k;
}

/* Fixes loose block k to the world again. */
static void loose_drop(int k) {
    place_loose.at[k] = place_loose.at[--place_loose.count];
    loose_reindex();
}

/* Whether block b can come loose: what is in the world as matter, not air,
 * water or what belongs to the lore. */
static int loose_may(int b) {
    return b != AIR && b != WATER && b != BEACON_OFF && b != BEACON_ON && b != PORTAL && b != LAMPPOST && b != CHEST &&
           b != LAB_BENCH && b != LAB_BENCH_ON && b != SHARD_PILE;
}

/* The hammer struck on block x, y, z: loose if it was fixed, fixed if it
 * was loose. Returns 1 when it came loose, 0 when it was fixed again, -1
 * when nothing changed. */
static int parts_strike(int x, int y, int z) {
    int k = loose_find(x, y, z);
    if (k >= 0) {
        loose_drop(k);
        return 0;
    }
    if (!loose_may(block_at(x, y, z)) || !block_may_change(x, y, z)) return -1;
    return loose_add(x, y, z) >= 0 ? 1 : -1;
}

/* Whether the hammer is what player me holds. */
static int hammer_in_hand(const SharedIo* io) {
    int selected = io->selected;
    return selected >= 0 && selected < PALETTE_SIZE && palette[selected] == HAMMER && (creative || me->inventory[HAMMER] > 0);
}

/* ---- A part and the forces on it ----------------------------------------- */

/* The loose blocks that touch loose block k, face to face, into part (at
 * most PART_MOST): one part. Returns how many. */
static int part_of(int k, int* part) {
    int n = 0, head = 0;
    part[n++] = k;
    while (head < n) {
        const Loose* l = &place_loose.at[part[head++]];
        for (int f = 0; f < 6; f++) {
            int j = loose_find(l->x + face_d[f][0], l->y + face_d[f][1], l->z + face_d[f][2]);
            if (j < 0) continue;
            int seen = 0;
            for (int i = 0; i < n && !seen; i++) seen = part[i] == j;
            if (!seen && n < PART_MOST) part[n++] = j;
        }
    }
    return n;
}

/* Whether loose block j is one of part (n blocks). */
static int part_has(const int* part, int n, int j) {
    for (int i = 0; i < n; i++)
        if (part[i] == j) return 1;
    return 0;
}

/* Kilograms of the block at x, y, z: its matter's density, as much of it as
 * its cubes hold. */
static float part_block_mass(int x, int y, int z) {
    int m = matter_at(x, y, z);
    if (m <= MATTER_NONE) return 0;
    return laws_holds_at(x, y, z, m) / matters[m].heat * 1.0f;
}

/* Whether cell x, y, z has room for a block of part (n blocks): air, or a
 * block of the part itself; no player in it; one that may change, on the
 * same land as the part. */
static int part_room(int x, int y, int z, const int* part, int n, int claim) {
    if (x < 0 || z < 0 || y < 0 || x >= WX || z >= WZ || y >= WY) return 0;
    if (block_at(x, y, z) != AIR) {
        int j = loose_find(x, y, z);
        for (int i = 0; i < n; i++)
            if (part[i] == j) return 1;
        return 0;
    }
    if (!block_may_change(x, y, z) || land_claim_at(x, z) != claim) return 0;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        const Seat* s = &seats[i];
        if (!s->used || s->dim != here_i) continue;
        if (s->body.x + PLAYER_HALF > x && s->body.x - PLAYER_HALF < x + 1 && s->body.z + PLAYER_HALF > z &&
            s->body.z - PLAYER_HALF < z + 1 && s->body.y + PLAYER_HEIGHT > y && s->body.y < y + 1)
            return 0;
    }
    return 1;
}

/* What part (n blocks) pushes on in newtons, along each face's way: its
 * weight, and the pressure of each closed space it is a wall of. */
static void part_forces(const int* part, int n, float mass, float* push) {
    for (int f = 0; f < 6; f++) push[f] = 0;
    push[3] += mass * GRAVITY; /* down */
    for (int i = 0; i < place_vessels.count; i++) {
        const Vessel* v = &place_vessels.v[i];
        if (!v->used || !v->closed || v->p <= 1) continue;
        for (int w = 0; w < v->walls; w++) {
            const VesselWall* wall = &v->wall[w];
            int j = loose_find(wall->x, wall->y, wall->z);
            if (j < 0) continue;
            for (int b = 0; b < n; b++)
                if (part[b] == j) push[wall->dir] += (v->p - 1) * ATM; /* a square metre, away from the inside */
        }
    }
}

/* Moves part (n blocks) one block along face f: each block with its form
 * and its cubes. */
static void part_step(const int* part, int n, int f) {
    typedef struct {
        int b, form, res;
        uint8_t bits[CARVE_RES * CARVE_RES * CARVE_RES]; /* as much as a carving of twice CARVE_RES holds */
    } Carried;
    static Carried carried[PART_MOST];
    for (int i = 0; i < n; i++) {
        const Loose* l = &place_loose.at[part[i]];
        Carried* c = &carried[i];
        c->b = block_at(l->x, l->y, l->z);
        c->form = form_at(l->x, l->y, l->z);
        c->res = 0;
        if (!carving_at(l->x, l->y, l->z, &c->res, c->bits)) c->res = 0;
    }
    for (int i = 0; i < n; i++) {
        const Loose* l = &place_loose.at[part[i]];
        set_block(l->x, l->y, l->z, AIR);
    }
    for (int i = 0; i < n; i++) {
        Loose* l = &place_loose.at[part[i]];
        l->x = (int16_t)(l->x + face_d[f][0]);
        l->y = (int16_t)(l->y + face_d[f][1]);
        l->z = (int16_t)(l->z + face_d[f][2]);
        const Carried* c = &carried[i];
        set_block(l->x, l->y, l->z, c->b);
        if (c->res) carve_block(l->x, l->y, l->z, c->res, c->bits);
        else if (c->form) set_form(l->x, l->y, l->z, c->form);
    }
    loose_reindex();
    /* Whatever it closed is looked at again at once. */
    for (int i = 0; i < place_vessels.count; i++) place_vessels.v[i].looked = 0;
}

/* Moves the parts of this place for dt seconds. */
static void parts_move(float dt) {
    static int part[PART_MOST];
    static uint8_t done[LOOSE_MOST];
    /* Loose blocks whose block is gone (broken, burned) are let go of. */
    for (int k = place_loose.count - 1; k >= 0; k--) {
        const Loose* l = &place_loose.at[k];
        if (!loose_may(block_at(l->x, l->y, l->z))) loose_drop(k);
    }
    memset(done, 0, sizeof done);
    for (int k = 0; k < place_loose.count; k++) {
        if (done[k]) continue;
        int n = part_of(k, part);
        for (int i = 0; i < n; i++) done[part[i]] = 1;
        const Loose* first = &place_loose.at[part[0]];
        Hot near = {first->x, first->y, first->z, 0, 0, 0, 0, 0, 0, 0};
        if (!laws_near(&near)) continue; /* far from everyone, it waits */
        float mass = 0, push[6];
        for (int i = 0; i < n; i++) {
            const Loose* l = &place_loose.at[part[i]];
            mass += part_block_mass(l->x, l->y, l->z);
        }
        if (mass <= 0) continue;
        part_forces(part, n, mass, push);
        /* The way it would go: the strongest push left after the push the
         * other way, if every block of it has room there. */
        int claim = land_claim_at(first->x, first->z), way = LOOSE_STILL;
        float most = 0;
        for (int f = 0; f < 6; f++) {
            /* What holds it that way: rubbing, and each side that fits
             * against something that is not of the part. */
            float hold = PART_RUB * mass * GRAVITY;
            for (int i = 0; i < n; i++) {
                const Loose* l = &place_loose.at[part[i]];
                float m = part_block_mass(l->x, l->y, l->z);
                for (int g = 0; g < 6; g++) {
                    if (g / 2 == f / 2) continue;
                    int sx = l->x + face_d[g][0], sy = l->y + face_d[g][1], sz = l->z + face_d[g][2];
                    if (vessel_seals(sy < 0 ? STONE : block_at(sx, sy, sz)) && !part_room(sx, sy, sz, part, n, claim) &&
                        !(loose_find(sx, sy, sz) >= 0 && part_has(part, n, loose_find(sx, sy, sz))))
                        hold += PART_FIT * m * GRAVITY;
                }
            }
            float net = push[f] - push[f ^ 1] - hold;
            if (net <= most) continue;
            int room = 1;
            for (int i = 0; i < n && room; i++) {
                const Loose* l = &place_loose.at[part[i]];
                room = part_room(l->x + face_d[f][0], l->y + face_d[f][1], l->z + face_d[f][2], part, n, claim);
            }
            if (room) {
                most = net;
                way = f;
            }
        }
        Loose* l0 = &place_loose.at[part[0]];
        float v = l0->way == way ? l0->v : 0, off = l0->way == way ? l0->off : 0;
        if (way == LOOSE_STILL) {
            v = off = 0;
        } else {
            float a = most / mass; /* what is left once what holds it is taken: metres a second a second (a block is a metre) */
            v = fmaxf(0, v + a * dt);
            off += v * dt;
            if (v == 0) off = 0, way = LOOSE_STILL;
        }
        for (int i = 0; i < n; i++) {
            Loose* l = &place_loose.at[part[i]];
            l->way = (uint8_t)way;
            l->v = v;
            l->off = off;
        }
        if (way != LOOSE_STILL && off >= 1) {
            part_step(part, n, way);
            for (int i = 0; i < n; i++) place_loose.at[part[i]].off = off - 1 < 1 ? off - 1 : 0;
        }
    }
}

/* The parts, once a step after the pressure (game_step_all). */
static void parts_step(int frame, float dt, int paused) {
    if (paused || dt <= 0 || frame % PART_EVERY) return;
    int was = here_i;
    for (int d = 0; d < MAX_DIMS; d++) {
        if (!dims[d].used || !loose_in[d].count) continue;
        here_i = d;
        parts_move(dt * PART_EVERY);
    }
    here_i = was;
}

/* ---- What the save keeps of the laws (version 36) -------------------------- */

/* The world's heat and its closed spaces, as bytes (save.c keeps them
 * after the survivors' words): a head, then a HotRecord for each hot spot
 * and a VesselRecord for each closed space, and after them the loose
 * blocks (a LooseHead and a LooseRecord each; a save without them, as the
 * first of version 36 were, has every block fixed). What a block is made of and
 * how much heat it holds come again from the block when it is read; a
 * closed space is looked for again round its seed, and only one that still
 * closes keeps its water, steam and air. Other places start at the air's
 * temperature. */
typedef struct {
    uint32_t hot_record, hot_count, vessel_record, vessel_count;
} LawsHead;
typedef struct {
    int16_t x, y, z;
    uint8_t kind, grade; /* grade: a fed furnace's, as Hot.grade */
    float t, fuel;
} HotRecord;
typedef struct {
    int16_t x, y, z, unused;
    float water, steam, air, t;
} VesselRecord;
typedef struct {
    uint32_t record, count;
} LooseHead;
typedef struct {
    int16_t x, y, z, unused;
} LooseRecord;
#define LAWS_SAVE_MOST                                                                                                   \
    (sizeof(LawsHead) + LAWS_HOTS * sizeof(HotRecord) + VESSELS * sizeof(VesselRecord) + sizeof(LooseHead) +             \
     LOOSE_MOST * sizeof(LooseRecord))
_Static_assert(LAWS_SAVE_MOST <= LAWS_SAVE_BYTES, "save.c reads at most LAWS_SAVE_BYTES of the laws");

/* Writes the world's laws into out (NULL: only counts). Returns the bytes. */
static size_t laws_encode(uint8_t* out) {
    const Heat* h = &heat_in[0];
    const Vessels* vs = &vessels_in[0];
    LawsHead head = {sizeof(HotRecord), (uint32_t)h->count, sizeof(VesselRecord), 0};
    for (int i = 0; i < vs->count; i++) head.vessel_count += vs->v[i].used && vs->v[i].closed;
    const LooseSet* ls = &loose_in[0];
    LooseHead lh = {sizeof(LooseRecord), (uint32_t)ls->count};
    size_t size = sizeof head + head.hot_count * sizeof(HotRecord) + head.vessel_count * sizeof(VesselRecord) + sizeof lh +
                  lh.count * sizeof(LooseRecord);
    if (!out) return size;
    memcpy(out, &head, sizeof head);
    out += sizeof head;
    for (int k = 0; k < h->count; k++) {
        const Hot* o = &h->hot[k];
        HotRecord r = {o->x, o->y, o->z, o->kind, o->grade, o->t, o->fuel};
        memcpy(out, &r, sizeof r);
        out += sizeof r;
    }
    for (int i = 0; i < vs->count; i++) {
        const Vessel* v = &vs->v[i];
        if (!v->used || !v->closed) continue;
        VesselRecord r = {v->seed[0], v->seed[1], v->seed[2], 0, v->water, v->steam, v->air, v->t};
        memcpy(out, &r, sizeof r);
        out += sizeof r;
    }
    memcpy(out, &lh, sizeof lh);
    out += sizeof lh;
    for (int k = 0; k < ls->count; k++) {
        LooseRecord r = {ls->at[k].x, ls->at[k].y, ls->at[k].z, 0};
        memcpy(out, &r, sizeof r);
        out += sizeof r;
    }
    return size;
}

static int laws_number(float f, float lo, float hi) { return f == f && f >= lo && f <= hi; }

/* Reads what laws_encode wrote into the world (its blocks already read).
 * What does not fit is left out; returns 0 when the bytes are not that. */
static int laws_decode(const uint8_t* data, size_t size) {
    LawsHead head;
    if (size < sizeof head) return 0;
    memcpy(&head, data, sizeof head);
    if (head.hot_record < sizeof(HotRecord) || head.hot_record > 256 || head.vessel_record < sizeof(VesselRecord) ||
        head.vessel_record > 256 || head.hot_count > LAWS_HOTS || head.vessel_count > VESSELS ||
        sizeof head + (size_t)head.hot_count * head.hot_record + (size_t)head.vessel_count * head.vessel_record > size)
        return 0;
    int was = here_i, all = 1;
    here_i = 0;
    const uint8_t* p = data + sizeof head;
    for (uint32_t k = 0; k < head.hot_count; k++, p += head.hot_record) {
        HotRecord r;
        memcpy(&r, p, sizeof r);
        if (r.kind > HOT_BURNING || !laws_number(r.t, -100, 5000) || !laws_number(r.fuel, 0, 1e13f)) {
            all = 0;
            continue;
        }
        int m = r.y >= 0 && r.y < WY ? matter_at(r.x, r.y, r.z) : MATTER_NONE;
        int i = laws_find(r.x, r.y, r.z) < 0 ? laws_add(r.x, r.y, r.z, m, r.t, r.kind) : -1;
        if (i >= 0) {
            place_heat.hot[i].fuel = r.fuel;
            place_heat.hot[i].grade = r.kind == HOT_PLAIN ? r.grade : 0;
        }
        else all = 0;
    }
    for (uint32_t k = 0; k < head.vessel_count; k++, p += head.vessel_record) {
        VesselRecord r;
        memcpy(&r, p, sizeof r);
        if (!laws_number(r.water, 0, 1e7f) || !laws_number(r.steam, 0, 1e6f) || !laws_number(r.air, 0, 1e7f) ||
            !laws_number(r.t, -100, 5000) || r.x < 0 || r.z < 0 || r.x >= WX || r.z >= WZ || r.y < 0 || r.y >= WY) {
            all = 0;
            continue;
        }
        int i = vessel_add(r.x, r.y, r.z, 0);
        if (i < 0) { /* it no longer closes */
            all = 0;
            continue;
        }
        Vessel* v = &place_vessels.v[i];
        v->water = fminf(r.water, (v->waters + 1) * WATER_KG);
        v->steam = r.steam;
        v->air = r.air;
        v->t = r.t;
        v->p = vessel_pressure(v);
    }
    /* The loose blocks, when the save has them (a later one of version 36). */
    size_t used = (size_t)(p - data);
    LooseHead lh;
    if (size - used >= sizeof lh) {
        memcpy(&lh, p, sizeof lh);
        p += sizeof lh;
        if (lh.record < sizeof(LooseRecord) || lh.record > 256 || lh.count > LOOSE_MOST ||
            (size_t)lh.count * lh.record > size - used - sizeof lh) {
            here_i = was;
            return 0;
        }
        for (uint32_t k = 0; k < lh.count; k++, p += lh.record) {
            LooseRecord r;
            memcpy(&r, p, sizeof r);
            if (r.y < 0 || r.y >= WY || !loose_may(block_at(r.x, r.y, r.z)) || loose_add(r.x, r.y, r.z) < 0) all = 0;
        }
    }
    here_i = was;
    return all;
}
