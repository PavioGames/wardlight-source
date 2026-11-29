/* Wardlight: what everything is made of.
 *
 * Everything is matter. The elements are ours (hydrogen, oxygen, carbon,
 * iron...), and the other side has a few of its own. A substance has a
 * formula in elements and properties of its own (water is not the average
 * of hydrogen and oxygen). A matter is a mix of substances by mass, kept
 * once (interned) and named by its number; what a block or a thing is made
 * of is a matter, and what it does under the laws (laws.c) comes from it:
 * how heavy, how much heat it holds, how well it lets heat through, where
 * it melts, whether it burns. A reaction turns substances into others and
 * always closes its elements: mass is kept (test_materials checks every
 * one).
 *
 * The game does not copy our world: the numbers are coherent, near ours,
 * and the world's pace is its own (laws.c, LAWS_PACE). A substance follows
 * the laws of the side it came from wherever it is: the mist and the
 * pedra-lume are the other side's, and our heat does not move them.
 *
 * The tables only grow at the end, and a substance is known by its name,
 * which never changes (the network and mods will name it). Mods will add
 * to them.
 * Part of the rules (sim.c): no drawing here. */

/* ---- Elements ----------------------------------------------------------- */

enum { SIDE_OURS, SIDE_OTHER }; /* whose laws a substance follows */

typedef struct {
    const char* name;   /* never changes */
    const char* symbol; /* what one who understands sees */
    float mass;         /* grams a mole */
    uint8_t side;
} Element;

enum { EL_H, EL_C, EL_N, EL_O, EL_NA, EL_MG, EL_AL, EL_SI, EL_S, EL_CL, EL_K, EL_CA, EL_FE, EL_CU, EL_SN, EL_AU,
       EL_LUMEN, /* the other side's: what glows without fire (the pedra-lume, the shards) */
       EL_UMBRA, /* the other side's: its dark stone, and the mist */
       ELEMENTS_BUILT_IN };
#define MAX_ELEMENTS 64
static const Element elements[MAX_ELEMENTS] = {
    {"hydrogen", "H", 1.008f, SIDE_OURS},  {"carbon", "C", 12.011f, SIDE_OURS},   {"nitrogen", "N", 14.007f, SIDE_OURS},
    {"oxygen", "O", 15.999f, SIDE_OURS},   {"sodium", "Na", 22.990f, SIDE_OURS},  {"magnesium", "Mg", 24.305f, SIDE_OURS},
    {"aluminium", "Al", 26.982f, SIDE_OURS}, {"silicon", "Si", 28.085f, SIDE_OURS}, {"sulfur", "S", 32.06f, SIDE_OURS},
    {"chlorine", "Cl", 35.45f, SIDE_OURS}, {"potassium", "K", 39.098f, SIDE_OURS}, {"calcium", "Ca", 40.078f, SIDE_OURS},
    {"iron", "Fe", 55.845f, SIDE_OURS},    {"copper", "Cu", 63.546f, SIDE_OURS},  {"tin", "Sn", 118.71f, SIDE_OURS},
    {"gold", "Au", 196.97f, SIDE_OURS},    {"lumen", "Lm", 77.0f, SIDE_OTHER},    {"umbra", "Ub", 91.0f, SIDE_OTHER},
};

/* ---- Substances ----------------------------------------------------------- */

#define SUBST_ATOMS 6 /* elements in one formula */
typedef struct {
    uint8_t el, n;
} Atoms;

typedef struct {
    const char* name; /* never changes: the network and mods know it by it */
    Atoms f[SUBST_ATOMS];
    uint8_t side;
    float melt;    /* degrees it melts at; 0: it does not (it burns or breaks down first) */
    float boil;    /* degrees it boils at; 0: it does not */
    float ignite;  /* degrees it catches fire at, with air; 0: it does not burn */
    float burns;   /* megajoules a kilogram gives burning */
    float density; /* kilograms a cubic metre, at 20 degrees */
    float heat;    /* joules a kilogram takes to warm one degree */
    float conduct; /* watts a metre a degree: how well heat goes through */
    uint8_t hardness; /* 0 soft .. 10 hardest */
    uint8_t charge;   /* how well it carries a current, for the circuits: 0 not at all .. 4 a metal */
    uint8_t rusts;    /* air and water eat it */
    uint32_t color;   /* 0xRRGGBB, as one sees it */
} Substance;

enum { S_WATER, S_NITROGEN, S_OXYGEN, S_CARBON_DIOXIDE, S_SILICA, S_CLAY, S_FIRED_CLAY, S_FELDSPAR, S_CALCITE,
       S_QUICKLIME, S_NATRON, S_SALT, S_HEMATITE, S_MALACHITE, S_COPPER_OXIDE, S_CASSITERITE, S_IRON, S_COPPER,
       S_TIN, S_GOLD, S_CARBON, S_CELLULOSE, S_HUMUS, S_SUGAR, S_FAT, S_PROTEIN, S_POTASH, S_LUME, S_SHADE,
       S_MIST, SUBSTANCES_BUILT_IN };
#define MAX_SUBSTANCES 1024
static Substance substances[MAX_SUBSTANCES] = {
    /* name, formula, side, melt, boil, ignite, burns, density, heat, conduct, hardness, charge, rusts, colour */
    {"water", {{EL_H, 2}, {EL_O, 1}}, SIDE_OURS, 0.01f, 100, 0, 0, 1000, 4186, 0.6f, 0, 1, 0, 0x3a6fb0},
    {"nitrogen", {{EL_N, 2}}, SIDE_OURS, -210, -196, 0, 0, 1.25f, 1040, 0.026f, 0, 0, 0, 0xffffff},
    {"oxygen", {{EL_O, 2}}, SIDE_OURS, -218, -183, 0, 0, 1.43f, 918, 0.026f, 0, 0, 0, 0xffffff},
    {"carbon dioxide", {{EL_C, 1}, {EL_O, 2}}, SIDE_OURS, 0, -78, 0, 0, 1.98f, 844, 0.017f, 0, 0, 0, 0x9a9a9a},
    {"silica", {{EL_SI, 1}, {EL_O, 2}}, SIDE_OURS, 1710, 2230, 0, 0, 2650, 740, 1.4f, 7, 0, 0, 0xe8dcb8},
    {"clay", {{EL_AL, 2}, {EL_SI, 2}, {EL_O, 9}, {EL_H, 4}}, SIDE_OURS, 0, 0, 0, 0, 2600, 920, 1.0f, 2, 0, 0, 0xb08060},
    {"fired clay", {{EL_AL, 2}, {EL_SI, 2}, {EL_O, 7}}, SIDE_OURS, 1600, 0, 0, 0, 2400, 840, 0.8f, 6, 0, 0, 0xa84a30},
    {"feldspar", {{EL_K, 1}, {EL_AL, 1}, {EL_SI, 3}, {EL_O, 8}}, SIDE_OURS, 1200, 0, 0, 0, 2560, 710, 2.3f, 6, 0, 0, 0x8a8a8a},
    {"calcite", {{EL_CA, 1}, {EL_C, 1}, {EL_O, 3}}, SIDE_OURS, 0, 0, 0, 0, 2710, 840, 3.0f, 3, 0, 0, 0xf0ece0},
    {"quicklime", {{EL_CA, 1}, {EL_O, 1}}, SIDE_OURS, 2600, 2850, 0, 0, 3340, 750, 2.0f, 3, 0, 0, 0xfafafa},
    {"natron", {{EL_NA, 2}, {EL_C, 1}, {EL_O, 3}}, SIDE_OURS, 851, 0, 0, 0, 2540, 1040, 1.0f, 2, 0, 0, 0xf4f4f0},
    {"salt", {{EL_NA, 1}, {EL_CL, 1}}, SIDE_OURS, 801, 1465, 0, 0, 2160, 880, 6.0f, 2, 0, 0, 0xf8f8f8},
    {"hematite", {{EL_FE, 2}, {EL_O, 3}}, SIDE_OURS, 1565, 0, 0, 0, 5260, 650, 11.0f, 6, 1, 0, 0x8a3a2a},
    {"malachite", {{EL_CU, 2}, {EL_C, 1}, {EL_O, 5}, {EL_H, 2}}, SIDE_OURS, 0, 0, 0, 0, 3900, 750, 2.0f, 4, 0, 0, 0x2a9a6a},
    {"copper oxide", {{EL_CU, 1}, {EL_O, 1}}, SIDE_OURS, 1326, 0, 0, 0, 6310, 530, 18.0f, 4, 1, 0, 0x2a2a2a},
    {"cassiterite", {{EL_SN, 1}, {EL_O, 2}}, SIDE_OURS, 1630, 0, 0, 0, 6950, 350, 40.0f, 6, 0, 0, 0x5a4a3a},
    {"iron", {{EL_FE, 1}}, SIDE_OURS, 1538, 2862, 0, 0, 7870, 450, 80.0f, 5, 4, 1, 0x8a8e94},
    {"copper", {{EL_CU, 1}}, SIDE_OURS, 1085, 2562, 0, 0, 8960, 385, 400.0f, 3, 4, 0, 0xc87a4a},
    {"tin", {{EL_SN, 1}}, SIDE_OURS, 232, 2602, 0, 0, 7280, 228, 67.0f, 2, 3, 0, 0xd8d8d0},
    {"gold", {{EL_AU, 1}}, SIDE_OURS, 1064, 2970, 0, 0, 19300, 129, 318.0f, 3, 4, 0, 0xe8c040},
    {"carbon", {{EL_C, 1}}, SIDE_OURS, 0, 0, 450, 32.8f, 1400, 710, 0.2f, 2, 2, 0, 0x202020},
    {"cellulose", {{EL_C, 6}, {EL_H, 10}, {EL_O, 5}}, SIDE_OURS, 0, 0, 300, 17.0f, 600, 1700, 0.15f, 2, 0, 0, 0x9a7a4a},
    {"humus", {{EL_C, 10}, {EL_H, 12}, {EL_O, 5}, {EL_N, 1}}, SIDE_OURS, 0, 0, 0, 0, 1300, 1500, 0.4f, 0, 0, 0, 0x3a2a1a},
    {"sugar", {{EL_C, 6}, {EL_H, 12}, {EL_O, 6}}, SIDE_OURS, 186, 0, 350, 16.0f, 1590, 1250, 0.3f, 1, 0, 0, 0xfaf4e0},
    {"fat", {{EL_C, 57}, {EL_H, 104}, {EL_O, 6}}, SIDE_OURS, 30, 0, 300, 39.0f, 900, 2000, 0.17f, 0, 0, 0, 0xf0e0a0},
    {"protein", {{EL_C, 5}, {EL_H, 9}, {EL_N, 1}, {EL_O, 2}}, SIDE_OURS, 0, 0, 400, 23.0f, 1300, 1700, 0.2f, 1, 0, 0, 0xc08070},
    {"potash", {{EL_K, 2}, {EL_C, 1}, {EL_O, 3}}, SIDE_OURS, 891, 0, 0, 0, 2430, 870, 0.6f, 1, 0, 0, 0xc8c8c0},
    /* The other side's: our heat does not move them (laws.c). Provisional,
     * until the round on the other side's laws. */
    {"lume", {{EL_LUMEN, 1}, {EL_SI, 1}, {EL_O, 2}}, SIDE_OTHER, 0, 0, 0, 0, 2900, 800, 1.0f, 7, 0, 0, 0x9ad8e8},
    {"shade", {{EL_UMBRA, 1}, {EL_SI, 1}, {EL_O, 2}}, SIDE_OTHER, 0, 0, 0, 0, 3100, 800, 1.0f, 7, 0, 0, 0x2a2a38},
    {"mist", {{EL_UMBRA, 1}, {EL_LUMEN, 1}}, SIDE_OTHER, 0, 0, 0, 0, 1.0f, 1000, 0.02f, 0, 0, 0, 0xc8ccd4},
};
static int substance_count = SUBSTANCES_BUILT_IN;

/* The substance named [name], or -1. */
static int substance_named(const char* name) {
    for (int s = 0; s < substance_count; s++)
        if (!strcmp(substances[s].name, name)) return s;
    return -1;
}

/* Grams a mole of substance s: what its formula weighs. */
static float substance_molar(int s) {
    float g = 0;
    for (int k = 0; k < SUBST_ATOMS && substances[s].f[k].n; k++) g += elements[substances[s].f[k].el].mass * substances[s].f[k].n;
    return g;
}

/* ---- Reactions ------------------------------------------------------------ */

/* A reaction: so many moles of some substances become so many of others,
 * from [at] degrees, giving (or taking, when negative) [energy] kilojoules
 * each time. The elements on both sides are the same (reaction_closes). */
#define REACT_SIDE 4
typedef struct {
    uint16_t s;
    uint8_t n;
} Moles;
typedef struct {
    const char* name; /* never changes */
    Moles in[REACT_SIDE], out[REACT_SIDE];
    float at;     /* degrees it starts at */
    float energy; /* kilojoules given each time it happens */
} Reaction;

#define MAX_REACTIONS 256
static Reaction reactions[MAX_REACTIONS] = {
    {"carbon burns", {{S_CARBON, 1}, {S_OXYGEN, 1}}, {{S_CARBON_DIOXIDE, 1}}, 450, 393},
    {"wood burns", {{S_CELLULOSE, 1}, {S_OXYGEN, 6}}, {{S_CARBON_DIOXIDE, 6}, {S_WATER, 5}}, 300, 2800},
    {"sugar burns", {{S_SUGAR, 1}, {S_OXYGEN, 6}}, {{S_CARBON_DIOXIDE, 6}, {S_WATER, 6}}, 350, 2800},
    {"fat burns", {{S_FAT, 1}, {S_OXYGEN, 80}}, {{S_CARBON_DIOXIDE, 57}, {S_WATER, 52}}, 300, 35000},
    {"clay fires", {{S_CLAY, 1}}, {{S_FIRED_CLAY, 1}, {S_WATER, 2}}, 550, -150},
    {"limestone burns to lime", {{S_CALCITE, 1}}, {{S_QUICKLIME, 1}, {S_CARBON_DIOXIDE, 1}}, 825, -178},
    {"iron is won from its ore", {{S_HEMATITE, 2}, {S_CARBON, 3}}, {{S_IRON, 4}, {S_CARBON_DIOXIDE, 3}}, 1100, -460},
    {"malachite breaks down", {{S_MALACHITE, 1}}, {{S_COPPER_OXIDE, 2}, {S_CARBON_DIOXIDE, 1}, {S_WATER, 1}}, 300, -60},
    {"copper is won from its oxide", {{S_COPPER_OXIDE, 2}, {S_CARBON, 1}}, {{S_COPPER, 2}, {S_CARBON_DIOXIDE, 1}}, 800, 80},
    {"tin is won from its ore", {{S_CASSITERITE, 1}, {S_CARBON, 1}}, {{S_TIN, 1}, {S_CARBON_DIOXIDE, 1}}, 900, -190},
};
static int reaction_count = 10;

/* Whether reaction r has the same elements, in the same numbers, on both
 * sides: nothing is made from nothing. */
static int reaction_closes(int r) {
    int count[MAX_ELEMENTS] = {0};
    for (int side = 0; side < 2; side++) {
        const Moles* m = side ? reactions[r].out : reactions[r].in;
        for (int k = 0; k < REACT_SIDE && m[k].n; k++)
            for (int a = 0; a < SUBST_ATOMS && substances[m[k].s].f[a].n; a++)
                count[substances[m[k].s].f[a].el] += (side ? -1 : 1) * m[k].n * substances[m[k].s].f[a].n;
    }
    for (int e = 0; e < MAX_ELEMENTS; e++)
        if (count[e]) return 0;
    return 1;
}

/* How much pull a substance takes to tear, megapascals, as one whole
 * piece of it (cast metal, glass, a crystal, a fibre along its length):
 * near ours. What it takes as a thing in the world also depends on how it
 * is put together (block_state). Set by materials_init, before any matter;
 * a mod's substance will give its own. Negative: our laws do not tear it
 * (the other side's). */
static float substance_strength[MAX_SUBSTANCES];

/* ---- Matter ------------------------------------------------------------- */

/* A part of a matter: a substance and its share of the mass, in
 * thousandths. */
typedef struct {
    uint16_t s;
    uint16_t part;
} Share;

#define MATTER_PARTS 16 /* substances in one matter */
typedef struct {
    uint32_t hash;
    uint16_t first, n; /* its shares in matter_shares */
    /* What the laws read, worked out once. */
    float density, heat, conduct; /* as a substance's */
    float melt;                   /* degrees it melts at (0: it does not) */
    float ignite;                 /* degrees it catches fire at (0: it does not burn) */
    float burns;                  /* megajoules a kilogram, of the whole */
    uint8_t side;                 /* whose laws it follows: the side of most of its mass */
    float strength;               /* megapascals it takes to tear it as one whole piece (substance_strength, by volume) */
} Matter;

/* Matter 0 is nothing the laws know: the portal, the Lamp-post, a
 * beacon, what belongs to the lore and not to the world's matter. */
#define MATTER_NONE 0
#define MAX_MATTERS 4096
#define MAX_SHARES 16384
static Matter matters[MAX_MATTERS];
static Share matter_shares[MAX_SHARES];
static int matter_count = 1, share_count;

static void matter_work_out(Matter* m) {
    const Share* p = &matter_shares[m->first];
    float volume = 0, heat = 0, log_k = 0, melt = 0, melting = 0, burning = 0, ignite = 0, burns = 0, other = 0;
    for (int k = 0; k < m->n; k++) volume += p[k].part / 1000.0f / substances[p[k].s].density;
    for (int k = 0; k < m->n; k++) {
        const Substance* s = &substances[p[k].s];
        float w = p[k].part / 1000.0f, v = w / s->density / volume;
        heat += w * s->heat;
        log_k += v * logf(s->conduct); /* the geometric mean by volume, as for rock and earth */
        if (s->melt > 0) {
            melt += w * s->melt;
            melting += w;
        }
        if (s->ignite > 0) {
            burning += w;
            ignite = ignite > 0 ? fminf(ignite, s->ignite) : s->ignite;
            burns += w * s->burns;
        }
        if (s->side == SIDE_OTHER) other += w;
    }
    m->density = 1.0f / volume;
    m->heat = heat;
    m->conduct = expf(log_k);
    m->melt = melting >= 0.5f ? melt / melting : 0;
    m->ignite = burning >= 0.3f ? ignite : 0;
    m->burns = burns;
    m->side = other > 0.5f ? SIDE_OTHER : SIDE_OURS;
    float strength = 0;
    for (int k = 0; k < m->n; k++) {
        const Substance* sub = &substances[p[k].s];
        float v = p[k].part / 1000.0f / sub->density / volume;
        strength += v * fmaxf(substance_strength[p[k].s], 0);
    }
    m->strength = m->side == SIDE_OTHER ? -1 : strength;
}

static int share_order(const void* a, const void* b) { return (int)((const Share*)a)->s - (int)((const Share*)b)->s; }

/* The matter of these parts (any order, any sum: they are put in order of
 * substance, the same substance joined, and brought to a thousand), the
 * same number for the same mix every time. MATTER_NONE when it cannot be
 * kept (no parts, or the tables are full). */
static int matter_make(const Share* parts, int n) {
    Share p[MATTER_PARTS];
    int m = 0, total = 0;
    for (int k = 0; k < n; k++) {
        if (!parts[k].part || parts[k].s >= substance_count) continue;
        int j = 0;
        while (j < m && p[j].s != parts[k].s) j++;
        if (j == m) {
            if (m == MATTER_PARTS) return MATTER_NONE;
            p[m++] = (Share){parts[k].s, 0};
        }
        p[j].part += parts[k].part;
        total += parts[k].part;
    }
    if (!m) return MATTER_NONE;
    qsort(p, (size_t)m, sizeof p[0], share_order);
    /* To a thousand, the rounding given to the largest part. */
    int sum = 0, big = 0;
    for (int k = 0; k < m; k++) {
        p[k].part = (uint16_t)((p[k].part * 1000 + total / 2) / total);
        sum += p[k].part;
        if (p[k].part > p[big].part) big = k;
    }
    p[big].part = (uint16_t)(p[big].part + 1000 - sum);
    uint32_t h = 2166136261u;
    for (int k = 0; k < m; k++) h = (h ^ (p[k].s * 1009u + p[k].part)) * 16777619u;
    for (int i = 1; i < matter_count; i++)
        if (matters[i].hash == h && matters[i].n == m && !memcmp(&matter_shares[matters[i].first], p, sizeof p[0] * (size_t)m))
            return i;
    if (matter_count == MAX_MATTERS || share_count + m > MAX_SHARES) return MATTER_NONE;
    memcpy(&matter_shares[share_count], p, sizeof p[0] * (size_t)m);
    Matter* nm = &matters[matter_count];
    *nm = (Matter){h, (uint16_t)share_count, (uint16_t)m, 0, 0, 0, 0, 0, 0, 0};
    share_count += m;
    matter_work_out(nm);
    return matter_count++;
}

/* The share of substance s in matter id, in thousandths. */
static int matter_share(int id, int s) {
    if (id <= MATTER_NONE || id >= matter_count) return 0;
    for (int k = 0; k < matters[id].n; k++)
        if (matter_shares[matters[id].first + k].s == s) return matter_shares[matters[id].first + k].part;
    return 0;
}

/* A matter of up to four parts, for the tables below. */
static int matter4(int s0, int p0, int s1, int p1, int s2, int p2, int s3, int p3) {
    Share p[4] = {{(uint16_t)s0, (uint16_t)p0}, {(uint16_t)s1, (uint16_t)p1}, {(uint16_t)s2, (uint16_t)p2}, {(uint16_t)s3, (uint16_t)p3}};
    return matter_make(p, 4);
}
#define MATTER1(a) matter4(a, 1, 0, 0, 0, 0, 0, 0)
#define MATTER2(a, pa, b, pb) matter4(a, pa, b, pb, 0, 0, 0, 0)
#define MATTER3(a, pa, b, pb, c, pc) matter4(a, pa, b, pb, c, pc, 0, 0)

/* ---- What each thing is made of ------------------------------------------- */

/* The matters every world has, by the names people give them. */
static int matter_air, matter_earth, matter_rock, matter_sand, matter_wood, matter_leaves, matter_planks, matter_glass,
    matter_brick, matter_plaster, matter_iron, matter_bronze, matter_ore_rock;
static uint16_t thing_matter[THING_TYPES];

/* Works out the matters of every block and thing: once, before a world. */
static void materials_init(void) {
    if (matter_count > 1) return;
    static const struct {
        int s;
        float mpa;
    } strong[] = {
        {S_IRON, 400}, {S_COPPER, 220}, {S_GOLD, 120}, {S_TIN, 15}, {S_CELLULOSE, 80}, {S_PROTEIN, 50},
        {S_SILICA, 30}, {S_FELDSPAR, 10}, {S_HEMATITE, 10}, {S_CASSITERITE, 10}, {S_FIRED_CLAY, 10},
        {S_CALCITE, 5}, {S_MALACHITE, 5}, {S_COPPER_OXIDE, 5}, {S_CARBON, 2}, {S_QUICKLIME, 2}, {S_NATRON, 2},
        {S_SALT, 2}, {S_SUGAR, 1}, {S_POTASH, 1}, {S_CLAY, 0.5f}, {S_HUMUS, 0.1f}, {S_FAT, 0.1f},
        {S_LUME, -1}, {S_SHADE, -1}, {S_MIST, -1},
    }; /* water and the gases: nothing */
    for (size_t k = 0; k < sizeof strong / sizeof strong[0]; k++) substance_strength[strong[k].s] = strong[k].mpa;
    for (int r = 0; r < reaction_count; r++)
        if (!reaction_closes(r)) fprintf(stderr, "materials: the reaction \"%s\" makes or loses elements\n", reactions[r].name);
    matter_air = MATTER3(S_NITROGEN, 767, S_OXYGEN, 232, S_CARBON_DIOXIDE, 1);
    matter_earth = matter4(S_SILICA, 450, S_CLAY, 300, S_WATER, 150, S_HUMUS, 100);
    matter_rock = matter4(S_FELDSPAR, 600, S_SILICA, 300, S_HEMATITE, 50, S_CALCITE, 50);
    matter_ore_rock = matter4(S_FELDSPAR, 450, S_SILICA, 250, S_HEMATITE, 250, S_CALCITE, 50); /* a vein (matter_at) */
    matter_sand = MATTER2(S_SILICA, 950, S_FELDSPAR, 50);
    matter_wood = MATTER2(S_CELLULOSE, 850, S_WATER, 150);
    matter_leaves = MATTER2(S_CELLULOSE, 300, S_WATER, 700);
    matter_planks = MATTER2(S_CELLULOSE, 900, S_WATER, 100);
    matter_glass = MATTER3(S_SILICA, 750, S_NATRON, 150, S_CALCITE, 100);
    matter_brick = MATTER2(S_FIRED_CLAY, 700, S_SILICA, 300);
    matter_plaster = MATTER2(S_CALCITE, 700, S_SILICA, 300);
    matter_iron = MATTER2(S_IRON, 980, S_CARBON, 20);
    matter_bronze = MATTER2(S_COPPER, 880, S_TIN, 120);
    int concrete = matter4(S_SILICA, 600, S_CALCITE, 200, S_FELDSPAR, 150, S_WATER, 50);
    int coal_rock = MATTER2(S_FELDSPAR, 700, S_CARBON, 300), coal = MATTER2(S_CARBON, 900, S_SILICA, 100);
    int lume = MATTER1(S_LUME), shade = MATTER1(S_SHADE);
    int wool = matter4(S_PROTEIN, 990, S_WATER, 6, S_NITROGEN, 3, S_OXYGEN, 1), hide = MATTER2(S_PROTEIN, 700, S_WATER, 300);
    int meat = MATTER3(S_WATER, 700, S_PROTEIN, 250, S_FAT, 50), fat = MATTER1(S_FAT);
    int berries = MATTER3(S_WATER, 850, S_SUGAR, 120, S_CELLULOSE, 30);
    int flint = MATTER2(S_SILICA, 980, S_HEMATITE, 20);
    int stone_tool = MATTER2(S_SILICA, 600, S_CELLULOSE, 400), iron_tool = MATTER2(S_IRON, 700, S_CELLULOSE, 300);
    int lamp = MATTER3(S_SILICA, 500, S_IRON, 350, S_FAT, 150), campfire = MATTER3(S_CELLULOSE, 700, S_CARBON, 200, S_WATER, 100);
    int machine = MATTER3(S_IRON, 700, S_COPPER, 200, S_SILICA, 100), cot = MATTER3(S_IRON, 500, S_CELLULOSE, 300, S_PROTEIN, 200);
    static const struct {
        int thing;
        const int* matter;
    } table[] = {
        {GRASS, &matter_earth}, {DIRT, &matter_earth}, {STONE, &matter_rock}, {SAND, &matter_sand}, {WOOD, &matter_wood},
        {LEAVES, &matter_leaves}, {PLANKS, &matter_planks}, {STONE_BRICKS, &matter_rock}, {BRICKS, &matter_brick},
        {GLASS, &matter_glass}, {ROOF, &matter_brick}, {PLASTER, &matter_plaster}, {KILN, &matter_brick},
        {STOVE, &matter_iron}, {CHEST, &matter_planks}, {WORKBENCH, &matter_planks}, {METAL, &matter_iron},
        {SIGN, &matter_iron}, {LIT_WINDOW, &matter_glass}, {STICK, &matter_wood}, {SAW, &matter_iron},
        {HALF_WOOD, &matter_wood}, {HALF_PLANKS, &matter_planks}, {HALF_STONE, &matter_rock},
        {HALF_STONE_BRICKS, &matter_rock}, {HALF_BRICKS, &matter_brick}, {HALF_GLASS, &matter_glass},
        {HALF_ROOF, &matter_brick}, {HALF_PLASTER, &matter_plaster}, {DRAFT_BOARD, &matter_planks},
    };
    for (size_t k = 0; k < sizeof table / sizeof table[0]; k++) thing_matter[table[k].thing] = (uint16_t)*table[k].matter;
    const struct {
        int thing, matter;
    } own[] = {
        {WATER, MATTER1(S_WATER)}, {SHADE, shade}, {CAMPFIRE, campfire}, {LAMP, lamp}, {LAB_BENCH, machine},
        {LAB_BENCH_ON, machine}, {CONCRETE, concrete}, {COT, cot}, {COAL_STONE, coal_rock}, {LUME, lume},
        {SHARD_PILE, lume}, {FLINT, flint}, {KNIFE, stone_tool}, {AXE, stone_tool}, {PICK, stone_tool},
        {BERRIES, berries}, {RAW_MEAT, meat}, {COOKED_MEAT, meat}, {FRIED_MEAT, meat}, {FAT, fat}, {HIDE, hide},
        {WOOL, wool}, {COAT, wool}, {CHISEL, iron_tool}, {HAMMER, stone_tool}, {CRYSTAL_SHARDS, lume}, {COAL, coal},
        {EGG, meat}, {COOKED_EGG, meat},
    };
    for (size_t k = 0; k < sizeof own / sizeof own[0]; k++) thing_matter[own[k].thing] = (uint16_t)own[k].matter;
    /* AIR is air; the beacons, the portal, the Lamp-post, the portal's
     * parts and the pocket key stay MATTER_NONE: they are not the world's
     * matter. A mod's block is rock until mods name their matter. */
    thing_matter[AIR] = (uint16_t)matter_air;
}

/* What the block b is made of. */
static int matter_of_block(int b) {
    if (b < 0 || b >= THING_TYPES) return MATTER_NONE;
    if (is_mod_block(b)) return matter_rock;
    return thing_matter[b];
}

/* What the block at x, y, z is made of: its kind's matter, with the
 * world's variation from the seed (stone runs in veins of iron ore),
 * nothing kept. */
static int matter_at(int x, int y, int z) {
    int b = block_at(x, y, z), m = matter_of_block(b);
    if (b == STONE && at_home && noise2(x * 0.11f + y * 0.07f, z * 0.11f - y * 0.05f, SEEDED(41)) > 0.78f) m = matter_ore_rock;
    return m;
}

/* How the matter of a block is put together, which decides how much of
 * its matter's strength it keeps:
 * - loose: grains lying together (sand, earth): almost nothing;
 * - whole: one piece (stone as it lies, glass, cast metal): all of it;
 * - fibres: wood, strong along the grain and weak across (the game does
 *   not know the grain's way yet: half);
 * - set: pieces laid together (bricks, boards): what holds is the joints.
 * Until the save keeps each block's matter and state, the state is the
 * block's kind's. */
enum { STATE_LOOSE, STATE_WHOLE, STATE_FIBERS, STATE_SET, STATES };
static const float state_keeps[STATES] = {0.002f, 1.0f, 0.5f, 0.05f};

static int block_state(int b) {
    if (is_mod_block(b)) return STATE_WHOLE;
    switch (b) {
    case SAND: case DIRT: case GRASS: case LEAVES: return STATE_LOOSE;
    case WOOD: return STATE_FIBERS;
    case PLANKS: case CHEST: case WORKBENCH: case COT: case STONE_BRICKS: case BRICKS: case ROOF: case KILN: case LAMP:
        return STATE_SET;
    default: return STATE_WHOLE;
    }
}

/* How much pull a block of b takes to tear, megapascals: its matter's
 * strength times what its state keeps of it. Negative: our laws do not
 * tear it (the other side's, the lore's: the beacons, the portal, the
 * Lamp-post). */
static float block_strength(int b) {
    int m = matter_of_block(b);
    if (m <= MATTER_NONE || matters[m].strength < 0) return -1;
    return matters[m].strength * state_keeps[block_state(b)];
}

/* Two blocks laid against each other, nothing joining them but how they
 * sit: the joint holds this much of the weaker one (megapascals). A weld
 * (later) makes the joint as strong as the matter. */
#define JOINT_LAID 0.002f
static float joint_strength(int a, int b) {
    float sa = block_strength(a), sb = block_strength(b);
    if (sa < 0) return sb < 0 ? -1 : sb * JOINT_LAID;
    if (sb < 0) return sa * JOINT_LAID;
    return fminf(sa, sb) * JOINT_LAID;
}
