/* Wardlight: pressure, the second law.
 *
 * What is closed is what the laws find closed: an empty space (air or
 * water) shut in by matter, looked for in the little cubes (cell_cubes),
 * so a carved wall with a hole in it lets the steam out and a hollow
 * carved line is a pipe. Up to VESSEL_MOST blocks of volume; a bigger
 * space is open, at the air's pressure outside (the air of a room is
 * another law, in whole blocks). Nothing here is a part from a list: a
 * boiler is whatever holds.
 *
 * Inside, the gas follows the gas law, simplified (atmospheres): the air
 * shut in when it closed, and the steam the water gives when it boils. The
 * water is the world's water blocks, warmed by the walls through the heat
 * law (laws.c; a liquid carries heat by moving, LAWS_FLOWS); above its
 * boiling point, which rises with the pressure, the heat over it turns the
 * water into steam, and the water's level goes down a block at a time;
 * steam over what the water's temperature can hold turns back into water.
 *
 * Each wall holds as our physics says: its
 * matter, how it is put together (block_strength, materials.c) and how
 * thick it is in cubes, against the size of the space (a thin wall round a
 * big space tears first). A block laid against others is pushed out of
 * its place, and what keeps it there is its joints with them
 * (joint_strength): blocks laid together are weak where they meet, a
 * boiler carved from one block is not. The weakest tears when it cannot
 * hold: it falls as rubble, the steam goes out, and whoever is near is
 * thrown. Never more than that one wall, never what block_may_change
 * keeps, never another's land.
 *
 * The world's closed spaces are kept by the save (version 36,
 * pressure_save): their water, steam and air.
 * Everything goes by dt and the step count.
 * Part of the rules (sim.c): no drawing here. */

#define VESSEL_MOST 64      /* blocks of volume a closed space may have (a world's choice, later) */
#define VESSELS 32          /* closed spaces kept a place */
#define VESSEL_BLOCKS 512   /* blocks a search may touch, the walls too */
#define VESSEL_WALLS 256    /* walls kept for each */
#define VESSEL_EVERY 6      /* steps between two updates of a closed space */
#define VESSEL_LOOK 60      /* steps between two looks at whether it is still closed */
#define VESSEL_WARM 90.0f   /* degrees of water that sets the laws looking for what closes it */
#define STEAM_LATENT 2.26e6f /* joules a kilogram of water takes to turn into steam */
#define GAS_R 8.314f
#define ATM 101325.0f
#define WATER_KG 1000.0f    /* a block of water */
#define VESSEL_WATERS 16    /* water blocks inside one that the laws boil */

/* The water's boiling point at p atmospheres, and the pressure of the
 * steam over water at t degrees: one curve, near ours (2 atmospheres, 123
 * degrees; 10, 176). */
static float boil_at(float p) { return 100 + 33 * logf(fmaxf(p, 0.01f)); }
static float steam_holds(float t) { return expf((t - 100) / 33); }

typedef struct {
    int16_t x, y, z;
    uint8_t dir;   /* the face it was met by, from inside */
    float holds;   /* atmospheres over the air outside it holds */
} VesselWall;

typedef struct {
    int used, closed;
    int16_t seed[3];   /* a block inside, where it was found */
    int claim;         /* the land it is on (land.c), -1: free */
    float volume;      /* cubic metres inside */
    int waters;        /* water blocks inside */
    int16_t water_top[3], room_low[3]; /* the highest water block, the lowest empty one */
    int16_t water_at[VESSEL_WATERS][3]; /* the water blocks inside (the first VESSEL_WATERS) */
    float water;       /* kilograms of water */
    float steam;       /* kilograms of steam */
    float air;         /* moles of the air shut in */
    float t;           /* degrees of what is inside */
    float p;           /* atmospheres */
    int walls;
    VesselWall wall[VESSEL_WALLS];
    uint32_t looked, updated;
} Vessel;

typedef struct {
    Vessel* v; /* VESSELS, allocated with the first */
    int count;
} Vessels;
static Vessels vessels_in[MAX_DIMS];
#define place_vessels (vessels_in[here_i])

static int land_claim_at(int x, int z); /* land.c */

static void pressure_clear(int d) {
    free(vessels_in[d].v);
    memset(&vessels_in[d], 0, sizeof vessels_in[d]);
}
static void pressure_reset(void) {
    for (int d = 0; d < MAX_DIMS; d++) pressure_clear(d);
}

/* ---- Finding what is closed ------------------------------------------------ */

/* Whether block b closes a space: what gas and water do not go through. */
static int vessel_seals(int b) { return b != AIR && b != WATER && b != LEAVES && b != CAMPFIRE && b != LAMPPOST; }

typedef struct {
    int16_t x, y, z;
    uint8_t solid[CUBES_BYTES]; /* its cubes that close */
    uint8_t seen[CUBES_BYTES];  /* its cubes the search went through */
    uint8_t water, wall, dir, inside, empty;
} VesselBlock;

static VesselBlock vessel_blocks[VESSEL_BLOCKS];
static int16_t vessel_block_slot[VESSEL_BLOCKS * 2];
static int vessel_block_count;
static uint32_t vessel_queue[VESSEL_MOST * CUBES_BYTES * CARVE_RES + 64];

/* The search's record of block x, y, z, made the first time; -1 when the
 * search has touched too many. */
static int vessel_block(int x, int y, int z) {
    uint32_t i = hash3(x, y, z) % (VESSEL_BLOCKS * 2);
    for (; vessel_block_slot[i] >= 0; i = (i + 1) % (VESSEL_BLOCKS * 2)) {
        const VesselBlock* b = &vessel_blocks[vessel_block_slot[i]];
        if (b->x == x && b->y == y && b->z == z) return vessel_block_slot[i];
    }
    if (vessel_block_count == VESSEL_BLOCKS) return -1;
    int k = vessel_block_count++;
    VesselBlock* b = &vessel_blocks[k];
    memset(b, 0, sizeof *b);
    b->x = (int16_t)x;
    b->y = (int16_t)y;
    b->z = (int16_t)z;
    int kind = y < 0 ? STONE : block_at(x, y, z);
    b->water = kind == WATER;
    if (vessel_seals(kind)) cell_cubes(x, y, z, b->solid);
    b->empty = 1;
    for (int c = 0; c < CUBES_BYTES && b->empty; c++) b->empty = !b->solid[c];
    vessel_block_slot[i] = (int16_t)k;
    return k;
}

#define CUBE_SET(a, i, j, k) ((a)[(i) * CARVE_RES + (j)] >> (k) & 1)

/* Looks for the closed space round block x, y, z (a cube in its middle),
 * into v: whether it closes within VESSEL_MOST blocks, its volume, its
 * water, its walls and how much each holds. A block with nothing in it
 * (air, water) is gone through whole at once; only cut and carved blocks
 * are gone through cube by cube. */
#define VESSEL_WHOLE 0x80000000u /* a queue entry that is a whole empty block */
static int vessel_search(Vessel* v, int x, int y, int z) {
    memset(vessel_block_slot, 0xff, sizeof vessel_block_slot);
    vessel_block_count = 0;
    int start = vessel_block(x, y, z);
    if (start < 0) return 0;
    const int n = CARVE_RES;
    int si = n / 2, sj = n / 2, sk = n / 2;
    if (CUBE_SET(vessel_blocks[start].solid, si, sj, sk)) return 0; /* it starts in matter */
    uint32_t head = 0, tail = 0, cubes = 0, most = VESSEL_MOST * CUBES_BYTES * CARVE_RES;
    const uint32_t queue_most = sizeof vessel_queue / sizeof vessel_queue[0];
/* Into the queue: cube i, j, k of block nb, or the whole of it when it is
 * empty. Returns 0 when it cannot (too big). */
#define VESSEL_ENTER(nb, i, j, k)                                                             \
    do {                                                                                     \
        VesselBlock* o_ = &vessel_blocks[nb];                                                \
        if (o_->empty) {                                                                     \
            if (o_->inside) break;                                                           \
            memset(o_->seen, 0xff, CUBES_BYTES);                                             \
            o_->inside = 1;                                                                  \
            cubes += CUBES_BYTES * CARVE_RES;                                                \
            if (cubes > most || tail == queue_most) return 0;                                \
            vessel_queue[tail++] = VESSEL_WHOLE | (uint32_t)(nb);                            \
        } else {                                                                             \
            if (CUBE_SET(o_->seen, i, j, k)) break;                                          \
            o_->seen[(i) * n + (j)] |= (uint8_t)(1u << (k));                                 \
            o_->inside = 1;                                                                  \
            if (++cubes > most || tail == queue_most) return 0;                              \
            vessel_queue[tail++] = (uint32_t)(nb) << 9 | (uint32_t)((i) * 64 + (j) * 8 + (k)); \
        }                                                                                    \
    } while (0)
    VESSEL_ENTER(start, si, sj, sk);
    while (head < tail) {
        uint32_t e = vessel_queue[head++];
        int whole = (e & VESSEL_WHOLE) != 0;
        int b = whole ? (int)(e & ~VESSEL_WHOLE) : (int)(e >> 9), c = whole ? 0 : (int)(e & 511);
        int ci = c / 64, cj = c / 8 % 8, ck = c % 8;
        for (int f = 0; f < 6; f++) {
            int bx = vessel_blocks[b].x, by = vessel_blocks[b].y, bz = vessel_blocks[b].z;
            int ni = ci + face_d[f][0], nj = cj + face_d[f][1], nk = ck + face_d[f][2];
            int nb = b;
            if (whole || ni < 0 || ni >= n || nj < 0 || nj >= n || nk < 0 || nk >= n) {
                bx += face_d[f][0];
                by += face_d[f][1];
                bz += face_d[f][2];
                if (bx < 0 || bz < 0 || bx >= WX || bz >= WZ || by >= WY) return 0; /* out to the sky */
                nb = vessel_block(bx, by, bz);
                if (nb < 0) return 0;
            }
            if (!whole) {
                ni = (ni + n) % n;
                nj = (nj + n) % n;
                nk = (nk + n) % n;
                if (CUBE_SET(vessel_blocks[nb].solid, ni, nj, nk)) {
                    if (!vessel_blocks[nb].wall) {
                        vessel_blocks[nb].wall = 1;
                        vessel_blocks[nb].dir = (uint8_t)f;
                    }
                    continue;
                }
                VESSEL_ENTER(nb, ni, nj, nk);
                continue;
            }
            /* From a whole empty block: the face of the next one it touches. */
            if (vessel_blocks[nb].empty) {
                VESSEL_ENTER(nb, 0, 0, 0);
                continue;
            }
            int axis = f / 2, side = f % 2 ? n - 1 : 0, solid_any = 0;
            for (int u = 0; u < n; u++)
                for (int w = 0; w < n; w++) {
                    int i = axis == 0 ? side : u, j = axis == 1 ? side : axis == 0 ? u : w, k = axis == 2 ? side : w;
                    if (CUBE_SET(vessel_blocks[nb].solid, i, j, k)) {
                        solid_any = 1;
                        continue;
                    }
                    VESSEL_ENTER(nb, i, j, k);
                }
            if (solid_any && !vessel_blocks[nb].wall) {
                vessel_blocks[nb].wall = 1;
                vessel_blocks[nb].dir = (uint8_t)f;
            }
        }
    }
#undef VESSEL_ENTER
    v->volume = cubes / (float)(CUBES_BYTES * CARVE_RES);
    /* Closed: what is inside, and the walls round it. */
    v->waters = 0;
    v->walls = 0;
    int top = -1, low = WY;
    float radius = fmaxf(0.5f, 0.5f * cbrtf(v->volume));
    for (int k = 0; k < vessel_block_count; k++) {
        VesselBlock* b = &vessel_blocks[k];
        if (b->inside && b->water) {
            if (v->waters < VESSEL_WATERS) {
                v->water_at[v->waters][0] = b->x;
                v->water_at[v->waters][1] = b->y;
                v->water_at[v->waters][2] = b->z;
            }
            v->waters++;
            if (b->y > top) {
                top = b->y;
                v->water_top[0] = b->x;
                v->water_top[1] = b->y;
                v->water_top[2] = b->z;
            }
        }
        if (b->inside && !b->water && block_at(b->x, b->y, b->z) == AIR && b->y < low) {
            int whole = 1; /* a whole empty block, all of it inside */
            for (int c = 0; c < CUBES_BYTES && whole; c++) whole = b->seen[c] == 0xff;
            if (whole) {
                low = b->y;
                v->room_low[0] = b->x;
                v->room_low[1] = b->y;
                v->room_low[2] = b->z;
            }
        }
        if (!b->wall || v->walls == VESSEL_WALLS) continue;
        /* How thick: its own cubes, and the whole blocks of matter behind it. */
        int filled = 0;
        for (int c = 0; c < CUBES_BYTES; c++) filled += __builtin_popcount(b->solid[c]);
        float thick = filled / (float)(CUBES_BYTES * CARVE_RES);
        for (int s = 1; s <= 2 && filled == CUBES_BYTES * CARVE_RES; s++) {
            int ox = b->x + face_d[b->dir][0] * s, oy = b->y + face_d[b->dir][1] * s, oz = b->z + face_d[b->dir][2] * s;
            int ob = block_at(ox, oy, oz);
            if (!vessel_seals(ob) || form_at(ox, oy, oz)) break; /* a form or a carving: not whole */
            thick += 1;
        }
        int kind = b->y < 0 ? STONE : block_at(b->x, b->y, b->z);
        float strength = block_strength(kind), holds = 1e9f;
        if (strength >= 0 && block_may_change(b->x, b->y, b->z) && b->y >= 0) {
            /* As a shell, its matter across its thickness against the size
             * of the space (megapascals: the pull times the thickness over
             * the radius). */
            float mpa = strength * thick / radius;
            /* A block of its own, the space not in it: the pressure pushes
             * it out, and what keeps it is its joints with the blocks laid
             * beside it, a square metre each. One piece round the space
             * (carved from one block) has no joint to give. */
            if (!b->inside) {
                float joints = 0;
                for (int f = 0; f < 6; f++) {
                    if (f / 2 == b->dir / 2) continue; /* the face pushed and the one behind it */
                    int nx = b->x + face_d[f][0], ny = b->y + face_d[f][1], nz = b->z + face_d[f][2];
                    int nb = ny < 0 ? STONE : block_at(nx, ny, nz);
                    if (!vessel_seals(nb)) continue;
                    float j = joint_strength(kind, nb);
                    joints += j < 0 ? 1e6f : j;
                }
                mpa = fminf(mpa, joints);
            }
            holds = mpa * (1e6f / ATM);
        }
        v->wall[v->walls++] = (VesselWall){b->x, b->y, b->z, b->dir, holds};
    }
    if (top < 0) v->water_top[1] = -1;
    if (low == WY) v->room_low[1] = -1;
    return 1;
}

/* ---- The gas inside -------------------------------------------------------- */

static float vessel_gas_room(const Vessel* v) { return fmaxf(v->volume - v->water / WATER_KG, 0.01f); }

static float vessel_pressure(const Vessel* v) {
    float moles = v->air + v->steam / 0.018f;
    return moles * GAS_R * (v->t + 273.15f) / vessel_gas_room(v) / ATM;
}

/* The vessel in this place that has block x, y, z inside, or -1. */
static int vessel_holding(int x, int y, int z) {
    for (int i = 0; i < place_vessels.count; i++) {
        const Vessel* v = &place_vessels.v[i];
        if (v->used && v->seed[0] == x && v->seed[1] == y && v->seed[2] == z) return i;
    }
    return -1;
}

/* A new closed space round water block x, y, z, or -1. */
static int vessel_add(int x, int y, int z, uint32_t frame) {
    if (!place_vessels.v) {
        place_vessels.v = calloc(VESSELS, sizeof(Vessel));
        if (!place_vessels.v) return -1;
    }
    int i = 0;
    while (i < place_vessels.count && place_vessels.v[i].used) i++;
    if (i == VESSELS) return -1;
    Vessel* v = &place_vessels.v[i];
    memset(v, 0, sizeof *v);
    if (!vessel_search(v, x, y, z)) return -1;
    v->used = v->closed = 1;
    v->seed[0] = (int16_t)x;
    v->seed[1] = (int16_t)y;
    v->seed[2] = (int16_t)z;
    v->claim = land_claim_at(x, z);
    v->water = v->waters * WATER_KG;
    v->t = laws_ambient(x, y, z);
    v->air = ATM * vessel_gas_room(v) / (GAS_R * (v->t + 273.15f)); /* the air at one atmosphere, shut in */
    v->p = 1;
    v->looked = v->updated = frame;
    if (i == place_vessels.count) place_vessels.count++;
    return i;
}

/* It tore or opened: the steam goes out, the pressure is the air's. */
static void vessel_vent(Vessel* v) {
    v->closed = 0;
    v->steam = 0;
    v->p = 1;
}

/* The weakest wall of v tears: rubble, the steam out, whoever is near
 * thrown. Returns whether one tore. */
static int vessel_burst(Vessel* v) {
    int weakest = -1;
    for (int w = 0; w < v->walls; w++)
        if (weakest < 0 || v->wall[w].holds < v->wall[weakest].holds) weakest = w;
    if (weakest < 0) return 0;
    const VesselWall* w = &v->wall[weakest];
    if (v->p - 1 <= w->holds) return 0;
    int x = w->x, y = w->y, z = w->z, b = block_at(x, y, z);
    if (!block_may_change(x, y, z) || land_claim_at(x, z) != v->claim) return 0; /* never another's land */
    set_block(x, y, z, AIR);
    drop_thing(b, 1, x + 0.5f, y + 0.5f, z + 0.5f);
    Seat* was = me;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Seat* s = &seats[i];
        if (!s->used || s->dim != here_i) continue;
        float dx = s->body.x - (x + 0.5f), dy = s->body.y - y, dz = s->body.z - (z + 0.5f), d2 = dx * dx + dy * dy + dz * dz;
        if (d2 < 32 * 32) {
            me = s;
            play_at(SND_BREAK_STONE, &s->body, x + 0.5f, y + 0.5f, z + 0.5f, 0.6f);
        }
        if (d2 < 4 * 4) s->body.vy = fmaxf(s->body.vy, 6.0f); /* thrown by the steam */
    }
    me = was;
    vessel_vent(v);
    return 1;
}

/* Updates closed space i for dt seconds. Returns 0 when it is let go of. */
static int vessel_update(int i, uint32_t frame, float dt) {
    Vessel* v = &place_vessels.v[i];
    int x = v->seed[0], y = v->seed[1], z = v->seed[2];
    /* Still closed? Looked at again every so often (a block may have changed). */
    if (frame - v->looked >= VESSEL_LOOK) {
        v->looked = frame;
        Vessel again = *v;
        int closed = vessel_search(&again, x, y, z);
        if (!closed) {
            if (v->closed) vessel_vent(v);
            if (!v->waters || laws_temp_at(x, y, z) < VESSEL_WARM) {
                v->used = 0;
                return 0;
            }
        } else {
            if (!v->closed) { /* closed again: the air in it now */
                again.t = laws_ambient(x, y, z);
                again.air = ATM * vessel_gas_room(&again) / (GAS_R * (again.t + 273.15f));
                again.steam = 0;
            }
            if (again.waters != v->waters) again.water = again.waters * WATER_KG; /* water put in or taken */
            again.closed = 1;
            *v = again;
        }
    }
    /* The water and the steam: what is over the boiling point boils, what
     * the steam cannot hold at this temperature turns back. */
    float twater = -300;
    int warm = 0, waters = v->waters < VESSEL_WATERS ? v->waters : VESSEL_WATERS, hottest = -1;
    float tb = boil_at(v->closed ? v->p : 1);
    for (int w = 0; w < waters; w++) {
        int k = laws_find(v->water_at[w][0], v->water_at[w][1], v->water_at[w][2]);
        if (k < 0) continue;
        Hot* h = &place_heat.hot[k];
        if (h->t > tb && v->water > 0) {
            float kg = fminf(h->holds * (h->t - tb) / STEAM_LATENT, v->water);
            laws_given_out += (double)kg * STEAM_LATENT; /* the heat goes into the steam */
            h->t -= kg * STEAM_LATENT / h->holds;
            v->water -= kg;
            if (v->closed) v->steam += kg;
        }
        if (h->t > twater) {
            twater = h->t;
            hottest = k;
        }
    }
    if (hottest >= 0) {
        v->t = twater;
        warm = twater >= VESSEL_WARM;
    } else {
        v->t = v->waters ? laws_ambient(x, y, z) : laws_temp_at(x, y, z);
    }
    if (v->closed && v->steam > 0) {
        float most = steam_holds(v->t) * ATM * vessel_gas_room(v) / (GAS_R * (v->t + 273.15f)) * 0.018f;
        if (v->steam > most && v->waters > 0) {
            float back = v->steam - most;
            int k = hottest;
            v->steam = most;
            v->water += back;
            if (k >= 0) {
                place_heat.hot[k].t += back * STEAM_LATENT / place_heat.hot[k].holds;
                laws_flames_gave += (double)back * STEAM_LATENT;
            }
        }
    }
    v->p = v->closed ? vessel_pressure(v) : 1;
    /* The water's level: a block less when one's worth has boiled away, a
     * block more when one's worth has come back. */
    if (v->waters > 0 && v->water < (v->waters - 1) * WATER_KG + 1 && v->water_top[1] >= 0) {
        set_block(v->water_top[0], v->water_top[1], v->water_top[2], AIR);
        v->looked = frame - VESSEL_LOOK; /* look again next time */
    } else if (v->closed && v->water >= (v->waters + 1) * WATER_KG && v->room_low[1] >= 0) {
        set_block(v->room_low[0], v->room_low[1], v->room_low[2], WATER);
        v->looked = frame - VESSEL_LOOK;
    }
    if (v->closed && vessel_burst(v)) v->looked = frame - VESSEL_LOOK;
    (void)dt;
    if (!v->closed && !warm) {
        v->used = 0;
        return 0;
    }
    return 1;
}

/* Hot water near a player sets the laws looking for what closes it. */
static void pressure_look(uint32_t frame) {
    for (int k = 0; k < place_heat.count; k++) {
        const Hot* h = &place_heat.hot[k];
        if (h->t < VESSEL_WARM || block_at(h->x, h->y, h->z) != WATER || !laws_near(h)) continue;
        int known = 0;
        for (int i = 0; i < place_vessels.count && !known; i++) {
            const Vessel* v = &place_vessels.v[i];
            int waters = v->waters < VESSEL_WATERS ? v->waters : VESSEL_WATERS;
            for (int w = 0; v->used && w < waters && !known; w++)
                known = v->water_at[w][0] == h->x && v->water_at[w][1] == h->y && v->water_at[w][2] == h->z;
        }
        if (!known && vessel_holding(h->x, h->y, h->z) < 0) {
            /* Looked for from the cell above the water when it is open, else
             * from the water itself. */
            int y = h->y + 1 < WY && block_at(h->x, h->y + 1, h->z) == AIR ? h->y + 1 : h->y;
            if (vessel_add(h->x, y, h->z, frame) < 0 && y != h->y) vessel_add(h->x, h->y, h->z, frame);
            return; /* one search a step */
        }
    }
}

/* The pressure law, once a step after the heat (game_step_all). */
static void pressure_step(int frame, float dt, int paused) {
    if (paused || dt <= 0) return;
    int was = here_i;
    for (int d = 0; d < MAX_DIMS; d++) {
        if (!dims[d].used || !heat_in[d].count) continue;
        here_i = d;
        if (frame % VESSEL_EVERY == 0) pressure_look((uint32_t)frame);
        for (int i = 0; i < place_vessels.count; i++) {
            Vessel* v = &place_vessels.v[i];
            if (!v->used || (frame - (int)v->updated) < VESSEL_EVERY) continue;
            float span = (float)((uint32_t)frame - v->updated) * dt;
            v->updated = (uint32_t)frame;
            vessel_update(i, (uint32_t)frame, span);
        }
    }
    here_i = was;
}

/* The pressure inside block x, y, z of the place the rules act in, in
 * atmospheres: the air's (1) where nothing closed holds it. */
static float pressure_at(int x, int y, int z) {
    for (int i = 0; i < place_vessels.count; i++) {
        const Vessel* v = &place_vessels.v[i];
        if (v->used && v->closed && v->seed[0] == x && v->seed[1] == y && v->seed[2] == z) return v->p;
    }
    return 1;
}

/* ---- What the save keeps of the laws (version 36) -------------------------- */

/* The world's heat and its closed spaces, as bytes (save.c keeps them
 * after the survivors' words): a head, then a HotRecord for each hot spot
 * and a VesselRecord for each closed space. What a block is made of and
 * how much heat it holds come again from the block when it is read; a
 * closed space is looked for again round its seed, and only one that still
 * closes keeps its water, steam and air. Other places start at the air's
 * temperature. */
typedef struct {
    uint32_t hot_record, hot_count, vessel_record, vessel_count;
} LawsHead;
typedef struct {
    int16_t x, y, z;
    uint8_t kind, unused;
    float t, fuel;
} HotRecord;
typedef struct {
    int16_t x, y, z, unused;
    float water, steam, air, t;
} VesselRecord;
#define LAWS_SAVE_MOST (sizeof(LawsHead) + LAWS_HOTS * sizeof(HotRecord) + VESSELS * sizeof(VesselRecord))
_Static_assert(LAWS_SAVE_MOST <= LAWS_SAVE_BYTES, "save.c reads at most LAWS_SAVE_BYTES of the laws");

/* Writes the world's laws into out (NULL: only counts). Returns the bytes. */
static size_t laws_encode(uint8_t* out) {
    const Heat* h = &heat_in[0];
    const Vessels* vs = &vessels_in[0];
    LawsHead head = {sizeof(HotRecord), (uint32_t)h->count, sizeof(VesselRecord), 0};
    for (int i = 0; i < vs->count; i++) head.vessel_count += vs->v[i].used && vs->v[i].closed;
    size_t size = sizeof head + head.hot_count * sizeof(HotRecord) + head.vessel_count * sizeof(VesselRecord);
    if (!out) return size;
    memcpy(out, &head, sizeof head);
    out += sizeof head;
    for (int k = 0; k < h->count; k++) {
        const Hot* o = &h->hot[k];
        HotRecord r = {o->x, o->y, o->z, o->kind, 0, o->t, o->fuel};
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
        if (r.kind > HOT_BURNING || !laws_number(r.t, -100, 5000) || !laws_number(r.fuel, 0, 1e7f)) {
            all = 0;
            continue;
        }
        int m = r.y >= 0 && r.y < WY ? matter_at(r.x, r.y, r.z) : MATTER_NONE;
        int i = laws_find(r.x, r.y, r.z) < 0 ? laws_add(r.x, r.y, r.z, m, r.t, r.kind) : -1;
        if (i >= 0) place_heat.hot[i].fuel = r.fuel;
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
    here_i = was;
    return all;
}
