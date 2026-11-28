/* Wardlight: land, owners and locks.
 * Who owns, what is owned, and how it changes hands are three things apart.
 *
 * Who: a party is a person (a player, or later a survivor: always an id,
 * and the rules do not tell them apart), an institution (a country, a city,
 * a company, a family: anyone founds one, with members and offices held by
 * persons) or the world itself (what nobody founded: a beacon's sanctuary
 * is the world's; whoever hosts and the admins they name speak for it).
 * How an office changes hands (an election, an heir, a coup) is not the
 * land's: for it, it is one event, land_office_give.
 *
 * What: a claim is a few rectangles of columns, from the bottom of the
 * world to the sky (digging under a city is being in it), owned by a
 * party, with who may build, break and open chests there. Claims nest: a
 * child is made only inside its parent, by whoever speaks for the parent
 * (a concession: a house, a shop, a road through someone's land), and the
 * deepest claim over a column decides. Land nobody claimed is free.
 *
 * Locks or law: in a lock the change does not happen; under law it does,
 * and is kept as a violation that the owner is told of. Each institution
 * chooses; the world's default is the lock.
 *
 * Only the world (at_home) has land for now, and only when played together:
 * alone, everything is the player's. Part of the rules (sim.c): no drawing
 * here, and nothing here sends: what a player is told goes through
 * land_tell, which the host sets (net.c). */

#define LAND_INSTS 64
#define LAND_CLAIMS 512
#define LAND_RECTS 8
#define LAND_MEMBERS 32
#define LAND_OFFICES 8
#define LAND_GRANTS 16
#define LAND_ADMINS 16
#define LAND_VIOLATIONS 64
#define LAND_NAME 32
#define LAND_TITLE 24
#define LAND_RADIUS_MOST 64 /* a claim made at once around a player: at most this far to each side */

enum { LAND_BUILD, LAND_BREAK, LAND_CHESTS, LAND_RIGHTS };
#define LAND_ALL_RIGHTS ((1 << LAND_RIGHTS) - 1)
/* Who may, besides those granted it: anyone; the owner's people (an
 * institution's members, a person's friends); only those who speak for the owner. */
enum { LAND_ANYONE, LAND_PEOPLE, LAND_HEADS, LAND_LEVELS };
enum { LAND_LOCK, LAND_LAW };
enum { LP_NONE, LP_PERSON, LP_INST, LP_WORLD };

typedef struct {
    uint8_t kind, unused[3];
    int32_t inst;    /* LP_INST: its index in land_insts */
    uint64_t person; /* LP_PERSON: their id */
} LandParty;

typedef struct {
    char title[LAND_TITLE];
    uint64_t holder; /* 0: nobody */
} LandOffice;

typedef struct {
    uint8_t used, law, takes_back, member_count, office_count, unused[3];
    int32_t seen_day; /* the last day one of its people was in the world */
    char name[LAND_NAME];
    uint64_t members[LAND_MEMBERS];
    LandOffice office[LAND_OFFICES]; /* the first is its head: who may change it */
} LandInst;

typedef struct {
    LandParty to;
    uint8_t rights, unused[7]; /* 1 << LAND_BUILD | ... */
} LandGrant;

typedef struct {
    uint8_t used, rects, grants, depth;
    int16_t parent;              /* -1: on free land */
    uint8_t rule[LAND_RIGHTS], unused; /* LAND_ANYONE ... for each right */
    LandParty owner;
    int32_t seen_day;            /* the last day its owner (one of their people) was in the world */
    int16_t rect[LAND_RECTS][4]; /* x0, z0, x1, z1, inclusive */
    LandGrant grant[LAND_GRANTS];
} LandClaim;

/* What whoever hosts sets (land_set): the limits of a party's own claims
 * on free land, how many institutions a person may head, whether anyone
 * may found one, the world's default between lock and law, the days after
 * which an absent owner's claim counts as left, the claim a Lamp-post
 * opens round itself on free land (0: none), and what a left claim does:
 * open to anyone and stay its owner's (LAND_LEFT_OPENS), or go back to
 * free land (LAND_LEFT_FREES); and who may paste in the build mode
 * (drafts.c): everyone (LAND_PASTE_ALL), or only whoever hosts and their
 * group (LAND_PASTE_GROUP; on a server, nobody). A field added here goes at the end: the
 * save keeps the head's size, and an older head leaves it the default. */
enum { LAND_LEFT_OPENS, LAND_LEFT_FREES };
enum { LAND_PASTE_ALL, LAND_PASTE_GROUP };
typedef struct {
    int32_t area_most, claims_most, insts_most, may_found, law, absent_days, lamppost_radius, left, paste;
} LandConfig;
static const LandConfig land_defaults = {64 * 64, 8, 2, 1, LAND_LOCK, 30, 16, LAND_LEFT_OPENS, LAND_PASTE_ALL};

typedef struct {
    uint32_t day;
    uint64_t who;
    int16_t claim;
    uint8_t right, unused;
    int32_t at[3];
} LandViolation;

static LandInst land_insts[LAND_INSTS];
static LandClaim land_claims[LAND_CLAIMS];
static uint64_t land_admins[LAND_ADMINS];
static LandConfig land_config;
static LandViolation land_violations[LAND_VIOLATIONS];
static int land_violation_count; /* all ever kept; the list holds the last LAND_VIOLATIONS */
static int land_claim_count;     /* the highest used index + 1 */

/* What a player is told about land (SAY_LAND in net.c; the screen words
 * it, blocks_land_* in strings.xml), with up to two names and a number. */
enum {
    LAND_SAID_DENIED,   /* a: the owner, n: the right */
    LAND_SAID_FREE,     /* nobody's land here */
    LAND_SAID_HERE,     /* a: the owner, n: the rules (a digit each: build, break, chests) */
    LAND_SAID_CLAIMED,  /* a: the owner, n: its side in blocks */
    LAND_SAID_TAKEN,    /* it would cross someone's land */
    LAND_SAID_TOO_MUCH, /* past the limits whoever hosts set (n: the area left) */
    LAND_SAID_NOT_YOURS,/* only whoever speaks for the owner may */
    LAND_SAID_NO_ONE,   /* a: a name nobody has */
    LAND_SAID_DONE,     /* it was done */
    LAND_SAID_FOUNDED,  /* a: the institution */
    LAND_SAID_VIOLATED, /* a: who, b: where it was (the owner's), n: the right; under law */
    LAND_SAID_USAGE,    /* how the commands go */
    LAND_SAID_OFF,      /* land is not kept here (alone, or away from the world) */
    LAND_SAID_FRIENDS,  /* b: their friends' names, n: how many */
    LAND_SAID_ANTE,     /* n: who comes into their Antessala, then whether friends open chests and build, then how many they have */
    LAND_SAIDS
};
static void (*land_tell)(Seat* to, int said, const char* a, const char* b, int n);

/* What the log says for each, on a server's console. */
static const char* const land_said_log[LAND_SAIDS] = {
    "may not", "free land here", "the land of", "claimed for", "that crosses someone's land", "past the limits", "not theirs to change",
    "nobody is called", "done", "founded", "broke the law",
    "land [<x> <z>] new <radius> [<realm> | world] | land [<x> <z>] grant <who> <radius> | land [<x> <z>] friend <who> [no] |\n"
    "blocks:   land [<x> <z>] rule build|break|chests anyone|people|heads | land [<x> <z>] give <who> | land [<x> <z>] free |\n"
    "blocks:   realm found|member|office|law|takeback|close|leave ... | admin <who> [no] |\n"
    "blocks:   limit area|claims|realms|found|law|absent|lamppost <n> | lands |\n"
    "blocks:   society ask suggest|bargain|command | society expand yes|no |\n"
    "blocks:   society village people|election|lots|villages|worldlots <n>",
    "land is only kept in the world, played together", "friends:", "Antessala (who, chests, build, how many):"};

static void land_say(Seat* to, int said, const char* a, const char* b, int n) {
    if (to && land_tell) land_tell(to, said, a ? a : "", b ? b : "", n);
    else if (!to && said >= 0 && said < LAND_SAIDS) printf("blocks: land: %s %s %s %d\n", land_said_log[said], a ? a : "", b ? b : "", n);
}

/* ---- Each person's friends, and who may come into their Antessala ---- */

/* What a person keeps of their own in the world, played together: up to
 * LAND_FRIENDS friends (by id, never by name: one list for their land and
 * their Antessala), who may come into their Antessala (ANTE_ENTER_*:
 * as each portal lets, which is how it always was, or one choice for
 * all), whether a friend may open the chests there and build there, and
 * how many Antessalas they have. A person with none of it has no record
 * (land_person_default). Kept from version 35 of the save. */
#define LAND_FRIENDS 16
#define LAND_PERSONS 128
enum { ANTE_ENTER_PORTALS, ANTE_ENTER_OWNER, ANTE_ENTER_GROUP, ANTE_ENTER_FRIENDS, ANTE_ENTER_ALL, ANTE_ENTERS };
typedef struct {
    uint64_t id; /* 0: a free record */
    uint64_t friends[LAND_FRIENDS];
    uint8_t ante_enter, friends_chests, friends_build, antessalas;
    uint8_t unused[4];
} LandPerson;
static LandPerson land_persons[LAND_PERSONS];
static const LandPerson land_person_default = {0, {0}, ANTE_ENTER_PORTALS, 1, 0, 1, {0}};

static const LandPerson* land_person_of(uint64_t id) {
    for (int i = 0; id && i < LAND_PERSONS; i++)
        if (land_persons[i].id == id) return &land_persons[i];
    return &land_person_default;
}

/* id's record, made from the default when there is room; NULL when not. */
static LandPerson* land_person_make(uint64_t id) {
    LandPerson* free_one = NULL;
    for (int i = 0; id && i < LAND_PERSONS; i++) {
        if (land_persons[i].id == id) return &land_persons[i];
        if (!land_persons[i].id && !free_one) free_one = &land_persons[i];
    }
    if (!id || !free_one) return NULL;
    *free_one = land_person_default;
    free_one->id = id;
    return free_one;
}

/* Whether who is one of owner's friends (one way: owner chose them). */
static int land_friend_of(uint64_t owner, uint64_t who) {
    const LandPerson* p = land_person_of(owner);
    for (int k = 0; who && k < LAND_FRIENDS; k++)
        if (p->friends[k] == who) return 1;
    return 0;
}

/* Whether the thing in hand is the Antessala key (and there is one). */
static int ante_key_in_hand(const SharedIo* io) {
    return io->selected >= 0 && io->selected < PALETTE_SIZE && palette[io->selected] == ANTE_KEY &&
           (creative || me->inventory[ANTE_KEY] > 0);
}

/* The player the rules act for uses the Antessala key: one more
 * Antessala, up to ANTESSALAS_MOST, the key gone; their screen says how
 * many they have, or that they have them all (and keep the key). */
static void ante_key_use(void) {
    LandPerson* p = me->id && land_person_of(me->id)->antessalas < ANTESSALAS_MOST ? land_person_make(me->id) : NULL;
    if (!p) {
        portal_tell(me, PORTAL_SAID_ANTE_KEY, 0);
        return;
    }
    p->antessalas++;
    if (!creative) me->inventory[ANTE_KEY]--;
    world_changed = 1;
    portal_tell(me, PORTAL_SAID_ANTE_KEY, p->antessalas);
    printf("blocks: %s has %d Antessalas now\n", me->name, p->antessalas);
}

/* How many Antessalas owner has (the first, and those the Antessala key gave). */
static int ante_count(uint64_t owner) { return land_person_of(owner)->antessalas; }

/* Whether who, a friend of owner, may build (build) or open chests in
 * owner's Antessala; only played together. */
static int ante_friend_may(uint64_t owner, uint64_t who, int build) {
    if (!shared_world || !land_friend_of(owner, who)) return 0;
    const LandPerson* p = land_person_of(owner);
    return build ? p->friends_build : p->friends_chests;
}

/* Whether player s may come into owner's Antessala, by the owner's one
 * choice for all its ways in (ANTE_ENTER_PORTALS: as each portal lets,
 * so yes here). Their group counts while the owner plays. */
static int ante_enter_lets(const Seat* s, uint64_t owner) {
    if (!shared_world || s->id == owner) return 1;
    switch (land_person_of(owner)->ante_enter) {
    case ANTE_ENTER_OWNER: return 0;
    case ANTE_ENTER_FRIENDS: return land_friend_of(owner, s->id);
    case ANTE_ENTER_GROUP:
        for (int k = 0; s->group && k < MAX_PLAYERS; k++)
            if (seats[k].used && seats[k].id == owner && seats[k].group == s->group) return 1;
        return 0;
    default: return 1;
    }
}

/* A record back as it may be (from a save): its numbers in range, no
 * friend twice nor themselves. Returns 0 for one that is no one's. */
static int land_person_mend(LandPerson* p) {
    if (!p->id) return 0;
    if (p->ante_enter >= ANTE_ENTERS) p->ante_enter = ANTE_ENTER_PORTALS;
    p->friends_chests = p->friends_chests != 0, p->friends_build = p->friends_build != 0;
    if (p->antessalas < 1 || p->antessalas > ANTESSALAS_MOST) p->antessalas = 1;
    for (int k = 0; k < LAND_FRIENDS; k++)
        for (int j = 0; j < k && p->friends[k]; j++)
            if (p->friends[j] == p->friends[k]) p->friends[k] = 0;
    for (int k = 0; k < LAND_FRIENDS; k++)
        if (p->friends[k] == p->id) p->friends[k] = 0;
    memset(p->unused, 0, sizeof p->unused);
    return 1;
}

/* Whether record p says anything the default does not (only those are kept). */
static int land_person_says(const LandPerson* p) {
    LandPerson d = land_person_default;
    d.id = p->id;
    return p->id && memcmp(p, &d, sizeof d) != 0;
}

/* The records as bytes, for the save (version 35), into out (NULL: only
 * how many): the size of one, how many, then each. */
static size_t land_persons_encode(uint8_t* out) {
    uint32_t head[2] = {sizeof(LandPerson), 0};
    for (int i = 0; i < LAND_PERSONS; i++) head[1] += land_person_says(&land_persons[i]);
    if (out) {
        memcpy(out, head, sizeof head);
        uint8_t* at = out + sizeof head;
        for (int i = 0; i < LAND_PERSONS; i++)
            if (land_person_says(&land_persons[i])) memcpy(at, &land_persons[i], sizeof land_persons[i]), at += sizeof land_persons[i];
    }
    return sizeof head + head[1] * sizeof(LandPerson);
}

/* Back from those bytes (a record of a later game: what this one knows of
 * it); what makes no sense is left out. Returns 0 when anything was. */
static int land_persons_decode(const uint8_t* data, size_t size) {
    memset(land_persons, 0, sizeof land_persons);
    uint32_t head[2];
    if (size < sizeof head) return size == 0;
    memcpy(head, data, sizeof head);
    if (head[0] < 8 + 8 * LAND_FRIENDS || head[0] > 4096 || head[1] > LAND_PERSONS || sizeof head + (size_t)head[0] * head[1] != size) return 0;
    int whole = 1, n = 0;
    for (uint32_t i = 0; i < head[1]; i++) {
        LandPerson p = land_person_default;
        memcpy(&p, data + sizeof head + (size_t)i * head[0], head[0] < sizeof p ? head[0] : sizeof p);
        int twice = 0;
        for (int k = 0; k < n; k++) twice |= land_persons[k].id == p.id;
        if (!land_person_mend(&p) || twice) whole = 0;
        else land_persons[n++] = p;
    }
    return whole;
}

static void society_land_changed(void); /* society.c: the land a sanctuary has is counted again */
static void reset_land(void) {
    society_land_changed();
    memset(land_insts, 0, sizeof land_insts);
    memset(land_claims, 0, sizeof land_claims);
    memset(land_admins, 0, sizeof land_admins);
    memset(land_violations, 0, sizeof land_violations);
    land_violation_count = 0;
    land_claim_count = 0;
    land_config = land_defaults;
    memset(land_persons, 0, sizeof land_persons);
}

/* ---- Parties ---- */

static LandParty land_person(uint64_t id) { return (LandParty){LP_PERSON, {0}, 0, id}; }
static LandParty land_inst_party(int i) { return (LandParty){LP_INST, {0}, i, 0}; }
static LandParty land_world(void) { return (LandParty){LP_WORLD, {0}, 0, 0}; }

static int land_same_party(LandParty a, LandParty b) {
    return a.kind == b.kind && (a.kind != LP_PERSON || a.person == b.person) && (a.kind != LP_INST || a.inst == b.inst);
}

static int land_same_name(const char* a, const char* b) {
    for (; *a && *b; a++, b++)
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
    return !*a && !*b;
}

/* The ids of the society's people (society.c: SOC_ID_TAG | their serial),
 * apart from every player's. */
#define SOC_ID_TAG 0x50C1000000000000ull
#define SOC_ID_MASK 0xFFFF000000000000ull

/* A person's name: seated now, or as the world remembers them; one of the
 * society's, by their number. */
static const char* land_person_name(uint64_t id) {
    if ((id & SOC_ID_MASK) == SOC_ID_TAG) {
        static char resident[16];
        snprintf(resident, sizeof resident, "#%u", (unsigned)(id & 0xFFFFFFFFu));
        return resident;
    }
    for (int i = 0; i < MAX_PLAYERS; i++)
        if (seats[i].used && seats[i].id == id) return seats[i].name;
    for (int i = 0; i < known_count; i++)
        if (known[i].id == id) return known[i].name;
    if (id && id == owner_id && owner_kept.name[0]) return owner_kept.name; /* whose record the save's header keeps */
    return "?";
}

/* The id of the person named so (seated, or known to the world), or 0. */
static uint64_t land_person_named(const char* name) {
    for (int i = 0; i < MAX_PLAYERS; i++)
        if (seats[i].used && seats[i].id && land_same_name(seats[i].name, name)) return seats[i].id;
    for (int i = 0; i < known_count; i++)
        if (land_same_name(known[i].name, name)) return known[i].id;
    if (owner_id && land_same_name(owner_kept.name, name)) return owner_id;
    return 0;
}

static int land_inst_named(const char* name) {
    for (int i = 0; i < LAND_INSTS; i++)
        if (land_insts[i].used && land_same_name(land_insts[i].name, name)) return i;
    return -1;
}

static const char* land_party_name(LandParty p) {
    if (p.kind == LP_PERSON) return land_person_name(p.person);
    if (p.kind == LP_INST && p.inst >= 0 && p.inst < LAND_INSTS && land_insts[p.inst].used) return land_insts[p.inst].name;
    if (p.kind == LP_WORLD) return "*";
    return "?";
}

/* A person or an institution of that name (a person first), as a party; kind LP_NONE if neither. */
static LandParty land_party_named(const char* name) {
    uint64_t id = land_person_named(name);
    if (id) return land_person(id);
    int i = land_inst_named(name);
    return i >= 0 ? land_inst_party(i) : (LandParty){LP_NONE, {0}, 0, 0};
}

/* Whoever hosts from their own game (net.c sets it; a server's console
 * speaks for the world with no seat at all), and the admins they name. On
 * a dedicated server whoever joins first is not the host. */
static Seat* land_host_seat;

/* Whoever hosts, or an admin they named: they speak for the world. */
static int land_rules_world(uint64_t id) {
    if (id && land_host_seat && land_host_seat->used && id == land_host_seat->id) return 1;
    for (int i = 0; i < LAND_ADMINS; i++)
        if (id && land_admins[i] == id) return 1;
    return 0;
}

static int land_inst_head(int i, uint64_t id) {
    if (i < 0 || i >= LAND_INSTS || !land_insts[i].used || !id) return 0;
    for (int k = 0; k < land_insts[i].office_count; k++)
        if (land_insts[i].office[k].holder == id) return 1;
    return 0;
}

static int land_inst_member(int i, uint64_t id) {
    if (land_inst_head(i, id)) return 1;
    if (i < 0 || i >= LAND_INSTS || !land_insts[i].used || !id) return 0;
    for (int k = 0; k < land_insts[i].member_count; k++)
        if (land_insts[i].members[k] == id) return 1;
    return 0;
}

/* Whether person id speaks for party p: is them, holds an office of it, or speaks for the world. */
static int land_speaks_for(uint64_t id, LandParty p) {
    if (p.kind == LP_PERSON) return id && p.person == id;
    if (p.kind == LP_INST) return land_inst_head(p.inst, id);
    if (p.kind == LP_WORLD) return land_rules_world(id);
    return 0;
}

/* Whether person id belongs to party p: speaks for it or is one of its members. */
static int land_belongs(uint64_t id, LandParty p) {
    return land_speaks_for(id, p) || (p.kind == LP_INST && land_inst_member(p.inst, id));
}

/* ---- Institutions and their offices ---- */

/* Founds an institution named name, headed by person id (its first office,
 * titled title). Returns its index, or -1. */
static int land_found(uint64_t id, const char* name, const char* title) {
    if (!name[0] || land_inst_named(name) >= 0 || land_person_named(name)) return -1;
    for (int i = 0; i < LAND_INSTS; i++) {
        if (land_insts[i].used) continue;
        LandInst* t = &land_insts[i];
        memset(t, 0, sizeof *t);
        t->used = 1;
        t->law = (uint8_t)land_config.law;
        t->takes_back = 1;
        t->seen_day = (int32_t)day_count;
        snprintf(t->name, sizeof t->name, "%.31s", name);
        t->office_count = 1;
        snprintf(t->office[0].title, sizeof t->office[0].title, "%.23s", title && title[0] ? title : "head");
        t->office[0].holder = id;
        return i;
    }
    return -1;
}

/* The institutions person id heads (holds the first office of). */
static int land_insts_headed(uint64_t id) {
    int n = 0;
    for (int i = 0; i < LAND_INSTS; i++) n += land_insts[i].used && land_insts[i].office[0].holder == id;
    return n;
}

/* Office title of institution i now held by id (0: nobody): made if it is
 * new. Whatever made it happen (an election, a coup, a host) is not the
 * land's. Returns 0 when the institution has no room for another office. */
static int land_office_give(int i, const char* title, uint64_t id) {
    if (i < 0 || i >= LAND_INSTS || !land_insts[i].used || !title[0]) return 0;
    LandInst* t = &land_insts[i];
    for (int k = 0; k < t->office_count; k++)
        if (land_same_name(t->office[k].title, title)) {
            t->office[k].holder = id;
            return 1;
        }
    if (t->office_count >= LAND_OFFICES) return 0;
    snprintf(t->office[t->office_count].title, LAND_TITLE, "%.23s", title);
    t->office[t->office_count++].holder = id;
    return 1;
}

/* Person id joins institution i (1) or leaves it (0). */
static int land_member(int i, uint64_t id, int in) {
    if (i < 0 || i >= LAND_INSTS || !land_insts[i].used || !id) return 0;
    LandInst* t = &land_insts[i];
    for (int k = 0; k < t->member_count; k++)
        if (t->members[k] == id) {
            if (!in) t->members[k] = t->members[--t->member_count];
            return 1;
        }
    if (!in) return 1;
    if (t->member_count >= LAND_MEMBERS) return 0;
    t->members[t->member_count++] = id;
    return 1;
}

/* ---- Claims ---- */

static int land_rect_has(const int16_t* r, int x, int z) { return x >= r[0] && x <= r[2] && z >= r[1] && z <= r[3]; }

static int land_claim_has(const LandClaim* c, int x, int z) {
    for (int k = 0; k < c->rects; k++)
        if (land_rect_has(c->rect[k], x, z)) return 1;
    return 0;
}

/* The claim that decides column x, z (the deepest over it), or -1: free land. */
static int land_claim_at(int x, int z) {
    int best = -1;
    for (int i = 0; i < land_claim_count; i++) {
        const LandClaim* c = &land_claims[i];
        if (c->used && land_claim_has(c, x, z) && (best < 0 || c->depth > land_claims[best].depth)) best = i;
    }
    return best;
}

static int land_rects_cross(const int16_t* a, const int16_t* b) { return a[0] <= b[2] && b[0] <= a[2] && a[1] <= b[3] && b[1] <= a[3]; }

/* Whether rectangle r crosses any claim whose parent is parent (siblings: free land's claims for -1). */
static int land_crosses_siblings(const int16_t* r, int parent) {
    for (int i = 0; i < land_claim_count; i++) {
        const LandClaim* c = &land_claims[i];
        if (!c->used || c->parent != parent) continue;
        for (int k = 0; k < c->rects; k++)
            if (land_rects_cross(r, c->rect[k])) return 1;
    }
    return 0;
}

/* Whether rectangle r lies wholly in claim p. */
static int land_inside(const int16_t* r, int p) {
    for (int x = r[0]; x <= r[2]; x++)
        for (int z = r[1]; z <= r[3]; z++)
            if (!land_claim_has(&land_claims[p], x, z)) return 0;
    return 1;
}

static long land_rect_area(const int16_t* r) { return (long)(r[2] - r[0] + 1) * (r[3] - r[1] + 1); }

/* What party p holds on free land: claims and columns. */
static void land_held(LandParty p, int* claims, long* area) {
    *claims = 0;
    *area = 0;
    for (int i = 0; i < land_claim_count; i++) {
        const LandClaim* c = &land_claims[i];
        if (!c->used || c->parent >= 0 || !land_same_party(c->owner, p)) continue;
        ++*claims;
        for (int k = 0; k < c->rects; k++) *area += land_rect_area(c->rect[k]);
    }
}

/* A new claim of rectangle r for owner, inside parent (-1: on free land),
 * with the usual rules for whose it is. Returns its index, or -1 with why
 * in *why (LAND_SAID_*). The limits hold on free land only: what a party
 * is given inside another's is not taken. */
static int land_claim_new(LandParty owner, int parent, const int16_t* r, int* why) {
    *why = LAND_SAID_TAKEN;
    if (r[0] < 0 || r[1] < 0 || r[2] >= WX || r[3] >= WZ || r[0] > r[2] || r[1] > r[3]) return -1;
    if (parent >= 0 && !land_inside(r, parent)) return -1;
    if (land_crosses_siblings(r, parent)) return -1;
    if (parent < 0 && owner.kind != LP_WORLD) {
        int claims;
        long area;
        land_held(owner, &claims, &area);
        if (claims >= land_config.claims_most || area + land_rect_area(r) > land_config.area_most) {
            *why = LAND_SAID_TOO_MUCH;
            return -1;
        }
    }
    for (int i = 0; i < LAND_CLAIMS; i++) {
        if (land_claims[i].used) continue;
        LandClaim* c = &land_claims[i];
        memset(c, 0, sizeof *c);
        c->used = 1;
        c->parent = (int16_t)parent;
        c->depth = (uint8_t)(parent >= 0 ? land_claims[parent].depth + 1 : 0);
        c->owner = owner;
        c->seen_day = (int32_t)day_count;
        c->rects = 1;
        memcpy(c->rect[0], r, sizeof c->rect[0]);
        int open = owner.kind == LP_WORLD; /* the world's land is everyone's until it says otherwise */
        c->rule[LAND_BUILD] = (uint8_t)(open ? LAND_ANYONE : LAND_PEOPLE);
        c->rule[LAND_BREAK] = (uint8_t)(open ? LAND_ANYONE : LAND_PEOPLE);
        c->rule[LAND_CHESTS] = LAND_ANYONE;
        if (i >= land_claim_count) land_claim_count = i + 1;
        society_land_changed();
        *why = LAND_SAID_CLAIMED;
        return i;
    }
    *why = LAND_SAID_TOO_MUCH;
    return -1;
}

/* Claim i goes: its children keep their land, now under its parent. */
static void land_claim_drop(int i) {
    if (i < 0 || i >= land_claim_count || !land_claims[i].used) return;
    int parent = land_claims[i].parent;
    for (int k = 0; k < land_claim_count; k++)
        if (land_claims[k].used && land_claims[k].parent == i) land_claims[k].parent = (int16_t)parent;
    land_claims[i].used = 0;
    society_land_changed();
    for (int pass = 0; pass < LAND_CLAIMS; pass++) { /* the depths again, down the tree */
        int changed = 0;
        for (int k = 0; k < land_claim_count; k++) {
            LandClaim* c = &land_claims[k];
            if (!c->used) continue;
            int d = c->parent >= 0 ? land_claims[c->parent].depth + 1 : 0;
            if (c->depth != d) c->depth = (uint8_t)d, changed = 1;
        }
        if (!changed) break;
    }
    while (land_claim_count && !land_claims[land_claim_count - 1].used) land_claim_count--;
}

/* Grants (rights) or takes (0) what party p may do in claim i beyond its rules. */
static int land_grant(int i, LandParty p, int rights) {
    LandClaim* c = &land_claims[i];
    for (int k = 0; k < c->grants; k++)
        if (land_same_party(c->grant[k].to, p)) {
            if (rights) c->grant[k].rights = (uint8_t)rights;
            else c->grant[k] = c->grant[--c->grants];
            return 1;
        }
    if (!rights) return 1;
    if (c->grants >= LAND_GRANTS) return 0;
    c->grant[c->grants].to = p;
    c->grant[c->grants++].rights = (uint8_t)rights;
    return 1;
}

/* Whether person id may [right] in claim i. */
static int land_may(int i, uint64_t id, int right) {
    const LandClaim* c = &land_claims[i];
    int level = c->rule[right];
    if (level == LAND_ANYONE || land_speaks_for(id, c->owner)) return 1;
    for (int k = 0; k < c->grants; k++)
        if ((c->grant[k].rights >> right & 1) && land_belongs(id, c->grant[k].to)) return 1;
    return level == LAND_PEOPLE && (land_belongs(id, c->owner) || (c->owner.kind == LP_PERSON && land_friend_of(c->owner.person, id)));
}

/* Whether claim i is under law (the change happens and is kept as a violation) rather than locked. */
static int land_under_law(int i) {
    const LandParty* o = &land_claims[i].owner;
    if (o->kind == LP_INST && o->inst >= 0 && o->inst < LAND_INSTS && land_insts[o->inst].used) return land_insts[o->inst].law == LAND_LAW;
    return land_config.law == LAND_LAW;
}

/* Tells whoever speaks for claim i's owner and is playing now (or the log). */
static void land_tell_owner(int i, int said, const char* a, int n) {
    int told = 0;
    for (int k = 0; k < MAX_PLAYERS; k++)
        if (seats[k].used && land_speaks_for(seats[k].id, land_claims[i].owner)) {
            land_say(&seats[k], said, a, land_party_name(land_claims[i].owner), n);
            told = 1;
        }
    if (!told) land_say(NULL, said, a, land_party_name(land_claims[i].owner), n);
}

/* Whether the player s may paste in the build mode (drafts.c): alone,
 * always; played together, as whoever hosts set (land_config.paste):
 * everyone, or only the host's own player, its group and the land's
 * admins (on a server, which has no player of its own: only the admins). */
static int land_lets_paste(const Seat* s) {
    if (!shared_world || !s || land_config.paste != LAND_PASTE_GROUP) return 1;
    if (s == land_host_seat || land_rules_world(s->id)) return 1;
    return land_host_seat && land_host_seat->used && land_host_seat->group && s->group == land_host_seat->group;
}

/* Whether the player s may [right] at x, y, z of the place the rules act
 * in (LAND_BUILD: put or shape a block; LAND_BREAK; LAND_CHESTS: open one).
 * Asked by what a player does, beside block_may_change (a laboratory's
 * structure and the like, for everyone). Under law it is let, and kept. */
static int land_lets(Seat* s, int x, int y, int z, int right) {
    if (!shared_world || !at_home || !s || right < 0 || right >= LAND_RIGHTS) return 1;
    int i = land_claim_at(x, z);
    if (i < 0 || s == land_host_seat || land_rules_world(s->id) || land_may(i, s->id, right)) return 1;
    if (land_under_law(i)) {
        const LandViolation* last = land_violation_count ? &land_violations[(land_violation_count - 1) % LAND_VIOLATIONS] : NULL;
        if (last && last->who == s->id && last->claim == i && last->right == right && last->day == day_count) return 1; /* the same, kept once a day */
        LandViolation* v = &land_violations[land_violation_count++ % LAND_VIOLATIONS];
        *v = (LandViolation){day_count, s->id, (int16_t)i, (uint8_t)right, 0, {x, y, z}};
        printf("blocks: land: %s broke the law of %s (right %d) at %d %d %d\n", s->name, land_party_name(land_claims[i].owner), right, x, y,
               z);
        land_tell_owner(i, LAND_SAID_VIOLATED, s->name, right);
        return 1;
    }
    if (!s->land_told_at || s->land_told_at > play_seconds || play_seconds - s->land_told_at > 2.0f) { /* once in a while, not every blow */
        s->land_told_at = play_seconds;
        land_say(s, LAND_SAID_DENIED, land_party_name(land_claims[i].owner), NULL, right);
        printf("blocks: land: %s may not %s in the land of %s at %d %d %d\n", s->name,
               right == LAND_BUILD ? "build" : right == LAND_BREAK ? "break" : "open chests", land_party_name(land_claims[i].owner), x, y, z);
    }
    return 0;
}

/* A Lamp-post was put at x, y, z by player s: on free land, with room in
 * the limits, it opens a claim of theirs round it. */
static void land_lamppost_put(Seat* s, int x, int z) {
    int r = land_config.lamppost_radius;
    if (!shared_world || !at_home || !s || !s->id || r <= 0 || land_claim_at(x, z) >= 0) return;
    int16_t rect[4] = {(int16_t)(x - r), (int16_t)(z - r), (int16_t)(x + r), (int16_t)(z + r)};
    int why = 0;
    if (rect[0] < 0 || rect[1] < 0 || rect[2] >= WX || rect[3] >= WZ) return;
    if (land_claim_new(land_person(s->id), -1, rect, &why) >= 0) land_say(s, LAND_SAID_CLAIMED, s->name, NULL, 2 * r + 1);
    else land_say(s, why, NULL, NULL, 0);
}

/* Once in a while: whose people are here keep their land; a claim whose
 * owner none of has been for absent_days opens to anyone, or goes back to
 * free land (land_config.left). */
static void land_tick(void) {
    if (!shared_world) return;
    for (int i = 0; i < LAND_INSTS; i++) {
        if (!land_insts[i].used) continue;
        for (int k = 0; k < MAX_PLAYERS; k++)
            if (seats[k].used && land_inst_member(i, seats[k].id)) land_insts[i].seen_day = (int32_t)day_count;
    }
    for (int i = 0; i < land_claim_count; i++) {
        LandClaim* c = &land_claims[i];
        if (!c->used || c->owner.kind == LP_WORLD) continue;
        if (c->owner.kind == LP_INST) {
            if (c->owner.inst >= 0 && c->owner.inst < LAND_INSTS) c->seen_day = land_insts[c->owner.inst].seen_day;
        } else
            for (int k = 0; k < MAX_PLAYERS; k++)
                if (seats[k].used && seats[k].id == c->owner.person) c->seen_day = (int32_t)day_count;
        if (land_config.absent_days > 0 && (int32_t)day_count - c->seen_day > land_config.absent_days) {
            if (land_config.left == LAND_LEFT_FREES) {
                printf("blocks: land: the land of %s is free again, nobody of theirs came for %d days\n", land_party_name(c->owner),
                       land_config.absent_days);
                land_claim_drop(i);
                continue;
            }
            int closed = 0;
            for (int r = 0; r < LAND_RIGHTS; r++) closed |= c->rule[r] != LAND_ANYONE;
            if (closed) printf("blocks: land: the land of %s opens, nobody of theirs came for %d days\n", land_party_name(c->owner),
                               land_config.absent_days);
            memset(c->rule, LAND_ANYONE, sizeof c->rule);
        }
    }
}

/* ---- Commands (said at the host: "/land ..." and "/realm ...", or the
 * same words on a server's console, where s is NULL and speaks for the
 * world) ---- */

/* The next word of *line into out (a "quoted" one may hold spaces). */
static int land_word(const char** line, char* out, size_t size) {
    const char* p = *line;
    while (*p == ' ') p++;
    size_t n = 0;
    if (*p == '"') {
        for (p++; *p && *p != '"'; p++)
            if (n + 1 < size) out[n++] = *p;
        if (*p == '"') p++;
    } else
        for (; *p && *p != ' '; p++)
            if (n + 1 < size) out[n++] = *p;
    out[n] = 0;
    *line = p;
    return n > 0;
}

static int land_is(const char* word, const char* a, const char* b) { return land_same_name(word, a) || land_same_name(word, b); }

/* A right by its word (Portuguese or English), or -1. */
static int land_right_named(const char* w) {
    if (land_is(w, "construir", "build")) return LAND_BUILD;
    if (land_is(w, "quebrar", "break")) return LAND_BREAK;
    if (land_is(w, "baus", "chests") || land_same_name(w, "baús")) return LAND_CHESTS;
    return -1;
}

static int land_level_named(const char* w) {
    if (land_is(w, "todos", "anyone")) return LAND_ANYONE;
    if (land_is(w, "povo", "people")) return LAND_PEOPLE;
    if (land_is(w, "donos", "heads")) return LAND_HEADS;
    return -1;
}

/* The claim here (where s stands) and whether s may change it: speaks for
 * its owner, or for its parent's when the parent takes back, or for the world. */
static int land_here(Seat* s, int x, int z, int* may) {
    int i = land_claim_at(x, z);
    uint64_t id = s ? s->id : 0;
    *may = 0;
    if (i < 0) return -1;
    if (!s || land_rules_world(id) || land_speaks_for(id, land_claims[i].owner)) *may = 1;
    int p = land_claims[i].parent;
    if (!*may && p >= 0 && land_speaks_for(id, land_claims[p].owner)) {
        const LandParty* o = &land_claims[p].owner;
        *may = o->kind != LP_INST || land_insts[o->inst].takes_back;
    }
    return i;
}

/* "/land ..." by s (NULL: the server, at x, z). */
static void land_command_claim(Seat* s, const char* line, int x, int z) {
    char w[LAND_NAME + 8], arg[LAND_NAME + 8];
    uint64_t id = s ? s->id : 0;
    int may = 0, here = land_here(s, x, z, &may);
    if (!land_word(&line, w, sizeof w)) { /* what land this is */
        if (here < 0) {
            land_say(s, LAND_SAID_FREE, NULL, NULL, 0);
            return;
        }
        const LandClaim* c = &land_claims[here];
        land_say(s, LAND_SAID_HERE, land_party_name(c->owner), NULL, c->rule[LAND_BUILD] * 100 + c->rule[LAND_BREAK] * 10 + c->rule[LAND_CHESTS]);
        return;
    }
    if (land_is(w, "novo", "new") || land_is(w, "conceder", "grant")) { /* a claim round here: one's own on free land, or a concession inside one's land */
        int concede = land_is(w, "conceder", "grant");
        LandParty owner = s ? land_person(id) : land_world();
        if (concede) {
            if (!land_word(&line, arg, sizeof arg)) goto usage;
            owner = land_party_named(arg);
            if (owner.kind == LP_NONE && land_is(arg, "mundo", "world")) owner = land_world();
            if (owner.kind == LP_NONE) {
                land_say(s, LAND_SAID_NO_ONE, arg, NULL, 0);
                return;
            }
        }
        int r = land_word(&line, arg, sizeof arg) ? atoi(arg) : 8;
        if (r < 0 || r > LAND_RADIUS_MOST) goto usage;
        if (!concede && land_word(&line, arg, sizeof arg)) { /* one's own institution, or (whoever hosts) the world */
            int t = land_inst_named(arg);
            if (t >= 0 && (!s || land_inst_head(t, id))) owner = land_inst_party(t);
            else if (land_is(arg, "mundo", "world") && (!s || land_rules_world(id))) owner = land_world();
            else {
                land_say(s, LAND_SAID_NOT_YOURS, arg, NULL, 0);
                return;
            }
        }
        int parent = -1;
        if (here >= 0) { /* inside a claim: only its owner concedes there */
            if (!may) {
                land_say(s, LAND_SAID_TAKEN, land_party_name(land_claims[here].owner), NULL, 0);
                return;
            }
            parent = here;
        } else if (concede && s && !land_rules_world(id)) { /* free land is nobody's to give */
            land_say(s, LAND_SAID_NOT_YOURS, NULL, NULL, 0);
            return;
        }
        int16_t rect[4] = {(int16_t)(x - r), (int16_t)(z - r), (int16_t)(x + r), (int16_t)(z + r)};
        int why = 0, made = land_claim_new(owner, parent, rect, &why);
        if (made >= 0) land_say(s, LAND_SAID_CLAIMED, land_party_name(owner), NULL, 2 * r + 1);
        else {
            int claims;
            long area;
            land_held(owner, &claims, &area);
            land_say(s, why, NULL, NULL, (int)(land_config.area_most - area));
        }
        return;
    }
    if (!land_is(w, "amigo", "friend") && !land_is(w, "regra", "rule") && !land_is(w, "passar", "give") && !land_is(w, "soltar", "free"))
        goto usage;
    if (here < 0) {
        land_say(s, LAND_SAID_FREE, NULL, NULL, 0);
        return;
    }
    if (!may) {
        land_say(s, LAND_SAID_NOT_YOURS, land_party_name(land_claims[here].owner), NULL, 0);
        return;
    }
    LandClaim* c = &land_claims[here];
    if (land_is(w, "amigo", "friend")) { /* /land friend <who> [no] */
        if (!land_word(&line, arg, sizeof arg)) goto usage;
        LandParty p = land_party_named(arg);
        if (p.kind == LP_NONE) {
            land_say(s, LAND_SAID_NO_ONE, arg, NULL, 0);
            return;
        }
        char no[8];
        int off = land_word(&line, no, sizeof no) && land_is(no, "tirar", "no");
        if (!land_grant(here, p, off ? 0 : LAND_ALL_RIGHTS)) goto full;
    } else if (land_is(w, "regra", "rule")) { /* /land rule <right> <who may> */
        char lv[16];
        int right = land_word(&line, arg, sizeof arg) ? land_right_named(arg) : -1;
        int level = land_word(&line, lv, sizeof lv) ? land_level_named(lv) : -1;
        if (right < 0 || level < 0) goto usage;
        c->rule[right] = (uint8_t)level;
    } else if (land_is(w, "passar", "give")) { /* /land give <who>: it is theirs now */
        if (!land_word(&line, arg, sizeof arg)) goto usage;
        LandParty p = land_party_named(arg);
        if (p.kind == LP_NONE && land_is(arg, "mundo", "world")) p = land_world();
        if (p.kind == LP_NONE) {
            land_say(s, LAND_SAID_NO_ONE, arg, NULL, 0);
            return;
        }
        c->owner = p;
        c->seen_day = (int32_t)day_count;
        society_land_changed();
    } else if (land_is(w, "soltar", "free")) {
        land_claim_drop(here);
    } else
        goto usage;
    land_say(s, LAND_SAID_DONE, NULL, NULL, 0);
    return;
full:
    land_say(s, LAND_SAID_TOO_MUCH, NULL, NULL, 0);
    return;
usage:
    land_say(s, LAND_SAID_USAGE, NULL, NULL, 0);
}

/* "/realm ...": institutions. */
static void land_command_realm(Seat* s, const char* line) {
    char w[16], name[LAND_NAME + 8], arg[LAND_NAME + 8];
    uint64_t id = s ? s->id : 0;
    if (!land_word(&line, w, sizeof w)) goto usage;
    if (land_is(w, "fundar", "found")) { /* /realm found <name> [title of its head] */
        if (!land_word(&line, name, sizeof name) || !s) goto usage;
        if (!land_config.may_found && !land_rules_world(id)) {
            land_say(s, LAND_SAID_NOT_YOURS, NULL, NULL, 0);
            return;
        }
        if (land_insts_headed(id) >= land_config.insts_most && !land_rules_world(id)) {
            land_say(s, LAND_SAID_TOO_MUCH, NULL, NULL, 0);
            return;
        }
        char title[LAND_TITLE] = "";
        land_word(&line, title, sizeof title);
        if (land_found(id, name, title) < 0) {
            land_say(s, LAND_SAID_TAKEN, name, NULL, 0);
            return;
        }
        printf("blocks: land: %s founded %s\n", s->name, name);
        land_say(s, LAND_SAID_FOUNDED, name, NULL, 0);
        return;
    }
    if (!land_word(&line, name, sizeof name)) goto usage;
    int t = land_inst_named(name);
    if (t < 0) {
        land_say(s, LAND_SAID_NO_ONE, name, NULL, 0);
        return;
    }
    if (land_is(w, "sair", "leave")) {
        if (s) land_member(t, id, 0);
        land_say(s, LAND_SAID_DONE, NULL, NULL, 0);
        return;
    }
    /* The rest change it: its head (first office), or the world. */
    if (s && land_insts[t].office[0].holder != id && !land_rules_world(id)) {
        land_say(s, LAND_SAID_NOT_YOURS, name, NULL, 0);
        return;
    }
    if (land_is(w, "membro", "member")) { /* /realm member <it> <who> [no] */
        if (!land_word(&line, arg, sizeof arg)) goto usage;
        uint64_t who = land_person_named(arg);
        char no[8];
        int off = land_word(&line, no, sizeof no) && land_is(no, "tirar", "no");
        if (!who) {
            land_say(s, LAND_SAID_NO_ONE, arg, NULL, 0);
            return;
        }
        if (!land_member(t, who, !off)) goto full;
    } else if (land_is(w, "cargo", "office")) { /* /realm office <it> <title> <who | ninguem> */
        char title[LAND_TITLE];
        if (!land_word(&line, title, sizeof title) || !land_word(&line, arg, sizeof arg)) goto usage;
        uint64_t who = land_is(arg, "ninguem", "nobody") ? 0 : land_person_named(arg);
        if (!who && !land_is(arg, "ninguem", "nobody")) {
            land_say(s, LAND_SAID_NO_ONE, arg, NULL, 0);
            return;
        }
        if (!land_office_give(t, title, who)) goto full;
        printf("blocks: land: the office %s of %s is %s's now\n", title, name, who ? land_person_name(who) : "nobody");
    } else if (land_is(w, "lei", "law")) { /* /realm law <it> <tranca | lei> */
        if (!land_word(&line, arg, sizeof arg)) goto usage;
        if (land_is(arg, "lei", "law")) land_insts[t].law = LAND_LAW;
        else if (land_is(arg, "tranca", "lock")) land_insts[t].law = LAND_LOCK;
        else goto usage;
    } else if (land_is(w, "retomar", "takeback")) { /* /realm takeback <it> <sim | nao>: whether it may take back what it conceded */
        if (!land_word(&line, arg, sizeof arg)) goto usage;
        land_insts[t].takes_back = land_is(arg, "sim", "yes");
    } else if (land_is(w, "fechar", "close")) {
        for (int i = 0; i < land_claim_count; i++) /* what it held stays, now the world's */
            if (land_claims[i].used && land_claims[i].owner.kind == LP_INST && land_claims[i].owner.inst == t) land_claims[i].owner = land_world();
        land_insts[t].used = 0;
        society_land_changed();
    } else
        goto usage;
    land_say(s, LAND_SAID_DONE, NULL, NULL, 0);
    return;
full:
    land_say(s, LAND_SAID_TOO_MUCH, NULL, NULL, 0);
    return;
usage:
    land_say(s, LAND_SAID_USAGE, NULL, NULL, 0);
}

/* A limit whoever hosts sets: area, claims, realms, found (0 or 1), law
 * (0 lock, 1 law), absent (days), lamppost (a radius). */
static int land_set(const char* what, int n) {
    if (n < 0) return 0;
    if (land_is(what, "area", "área")) land_config.area_most = n;
    else if (land_is(what, "claims", "terrenos")) land_config.claims_most = n;
    else if (land_is(what, "realms", "paises")) land_config.insts_most = n;
    else if (land_is(what, "found", "fundar")) land_config.may_found = n != 0;
    else if (land_is(what, "law", "lei")) land_config.law = n ? LAND_LAW : LAND_LOCK;
    else if (land_is(what, "absent", "ausente")) land_config.absent_days = n;
    else if (land_is(what, "lamppost", "candeia")) land_config.lamppost_radius = n > LAND_RADIUS_MOST ? LAND_RADIUS_MOST : n;
    else if (land_is(what, "left", "abandono")) land_config.left = n ? LAND_LEFT_FREES : LAND_LEFT_OPENS;
    else if (land_is(what, "paste", "colar")) land_config.paste = n ? LAND_PASTE_GROUP : LAND_PASTE_ALL;
    else return 0;
    return 1;
}

/* Something said at the host, or typed on a server's console: a land
 * command if it starts with one of their words. Returns 0 when it is not
 * one (it is said as words). s NULL: the server, at x, z. */
static void society_command(Seat* s, const char* line, int x, int z); /* society.c */
/* "/amigo <who> [tirar]" (friend <who> [no]) adds or takes a friend;
 * "/amigos" (friends) lists them. A player's own, anywhere. */
static void land_command_friend(Seat* s, int list, const char* line) {
    char arg[LAND_NAME], no[8];
    if (list || !land_word(&line, arg, sizeof arg)) {
        const LandPerson* p = land_person_of(s->id);
        char names[120] = ""; /* a line of chat */
        int n = 0;
        for (int k = 0; k < LAND_FRIENDS; k++) {
            if (!p->friends[k]) continue;
            size_t at = strlen(names);
            snprintf(names + at, sizeof names - at, "%s%s", n ? ", " : "", land_person_name(p->friends[k]));
            n++;
        }
        land_say(s, LAND_SAID_FRIENDS, NULL, names, n);
        return;
    }
    uint64_t who = land_person_named(arg);
    if (!who || who == s->id) {
        land_say(s, LAND_SAID_NO_ONE, arg, NULL, 0);
        return;
    }
    int off = land_word(&line, no, sizeof no) && land_is(no, "tirar", "no");
    LandPerson* p = off ? (LandPerson*)land_person_of(s->id) : land_person_make(s->id);
    int done = 0, at = -1;
    for (int k = 0; p && p->id && k < LAND_FRIENDS && !done; k++) {
        if (p->friends[k] == who) {
            if (off) p->friends[k] = 0;
            done = 1;
        } else if (!p->friends[k] && at < 0) {
            at = k;
        }
    }
    if (!done && !off && p && at >= 0) p->friends[at] = who, done = 1;
    land_say(s, done || off ? LAND_SAID_DONE : LAND_SAID_TOO_MUCH, NULL, NULL, 0);
}

/* "/antessala" (alone: how it is now); "/antessala entra eu|grupo|amigos|
 * todos|portais" (enter me|group|friends|all|portals: who may come in,
 * or as each portal lets); "/antessala amigos baus|constroem sim|nao"
 * (friends chests|build yes|no). The player's own. */
static void land_command_ante(Seat* s, const char* line) {
    static const char* const enter_pt[ANTE_ENTERS] = {"portais", "eu", "grupo", "amigos", "todos"};
    static const char* const enter_en[ANTE_ENTERS] = {"portals", "me", "group", "friends", "all"};
    char w[16], a[16], b[16];
    const LandPerson* now = land_person_of(s->id);
    if (!land_word(&line, w, sizeof w)) {
        land_say(s, LAND_SAID_ANTE, NULL, NULL, now->ante_enter * 1000 + now->friends_chests * 100 + now->friends_build * 10 + now->antessalas);
        return;
    }
    LandPerson* p = NULL;
    if (land_is(w, "entra", "enter") && land_word(&line, a, sizeof a)) {
        for (int k = 0; k < ANTE_ENTERS; k++)
            if (land_is(a, enter_pt[k], enter_en[k]) && (p = land_person_make(s->id))) p->ante_enter = (uint8_t)k;
    } else if (land_is(w, "amigos", "friends") && land_word(&line, a, sizeof a) && land_word(&line, b, sizeof b)) {
        int yes = land_is(b, "sim", "yes"), no = land_is(b, "nao", "no") || land_same_name(b, "não");
        if ((yes || no) && land_is(a, "baus", "chests") && (p = land_person_make(s->id))) p->friends_chests = (uint8_t)yes;
        else if ((yes || no) && land_is(a, "constroem", "build") && (p = land_person_make(s->id))) p->friends_build = (uint8_t)yes;
    }
    land_say(s, p ? LAND_SAID_DONE : LAND_SAID_USAGE, NULL, NULL, 0);
}

static int land_command(Seat* s, const char* text, int x, int z) {
    const char* line = text;
    char w[16];
    if (*line == '/') line++;
    else if (s) return 0;
    if (!land_word(&line, w, sizeof w)) return 0;
    int claim = land_is(w, "terreno", "land"), realm = land_is(w, "pais", "realm") || land_same_name(w, "país");
    int admin = land_is(w, "admin", "admin"), limit = land_is(w, "limite", "limit");
    int society = land_is(w, "sociedade", "society");
    int friend = land_is(w, "amigo", "friend"), friends = land_is(w, "amigos", "friends"), own_ante = land_is(w, "antessala", "antessala");
    if (friend || friends || own_ante) { /* a player's own, wherever they are; played together */
        if (!s) return 0; /* the server's console has no friends */
        if (!shared_world) land_say(s, LAND_SAID_OFF, NULL, NULL, 0);
        else if (own_ante) land_command_ante(s, line);
        else land_command_friend(s, friends, line);
        return 1;
    }
    if (!claim && !realm && !admin && !limit && !society) return 0;
    /* The world's land only; the society's choices also playing alone. */
    if ((!shared_world && !society) || (s && s->dim != 0)) {
        land_say(s, LAND_SAID_OFF, NULL, NULL, 0);
        return 1;
    }
    if (society) society_command(s, line, s ? (int)floorf(s->body.x) : x, s ? (int)floorf(s->body.z) : z);
    else if (claim) land_command_claim(s, line, s ? (int)floorf(s->body.x) : x, s ? (int)floorf(s->body.z) : z);
    else if (realm) land_command_realm(s, line);
    else if (s && !land_rules_world(s->id)) land_say(s, LAND_SAID_NOT_YOURS, NULL, NULL, 0);
    else if (admin) { /* /admin <who> [no]: they speak for the world too */
        char arg[LAND_NAME], no[8];
        uint64_t who = land_word(&line, arg, sizeof arg) ? land_person_named(arg) : 0;
        int off = land_word(&line, no, sizeof no) && land_is(no, "tirar", "no"), done = 0;
        for (int i = 0; who && i < LAND_ADMINS && !done; i++)
            if (land_admins[i] == who) {
                if (off) land_admins[i] = 0;
                done = 1;
            }
        for (int i = 0; who && !off && i < LAND_ADMINS && !done; i++)
            if (!land_admins[i]) land_admins[i] = who, done = 1;
        land_say(s, who && done ? LAND_SAID_DONE : who ? LAND_SAID_TOO_MUCH : LAND_SAID_NO_ONE, arg, NULL, 0);
    } else { /* /limit <what> <n> */
        char what[16], n[16] = "";
        int ok = land_word(&line, what, sizeof what) && land_word(&line, n, sizeof n);
        int v = land_is(n, "livre", "free") || land_is(n, "sim", "yes") || land_is(n, "grupo", "group") ? 1
                : land_is(n, "abre", "open") || land_is(n, "nao", "no") || land_is(n, "todos", "all") ? 0
                : atoi(n);
        ok = ok && land_set(what, v);
        land_say(s, ok ? LAND_SAID_DONE : LAND_SAID_USAGE, NULL, NULL, 0);
    }
    return 1;
}

/* ---- The save (version 25, after the Lamp-posts) ---- */

typedef struct {
    uint32_t size, inst_size, claim_size, insts, claims, admins;
    LandConfig config;
} LandHead;

/* The land as bytes (out NULL: how many), each institution and claim with its index. */
static size_t land_encode(uint8_t* out) {
    LandHead h = {sizeof h, sizeof(LandInst), sizeof(LandClaim), 0, 0, LAND_ADMINS, land_config};
    for (int i = 0; i < LAND_INSTS; i++) h.insts += land_insts[i].used;
    for (int i = 0; i < land_claim_count; i++) h.claims += land_claims[i].used;
    if (!h.insts && !h.claims && !memcmp(&land_config, &land_defaults, sizeof land_config)) {
        int admins = 0;
        for (int i = 0; i < LAND_ADMINS; i++) admins += land_admins[i] != 0;
        if (!admins) return 0; /* nothing to keep */
    }
    size_t n = sizeof h + sizeof land_admins + h.insts * (4 + sizeof(LandInst)) + h.claims * (4 + sizeof(LandClaim));
    if (!out) return n;
    uint8_t* p = out;
    memcpy(p, &h, sizeof h), p += sizeof h;
    memcpy(p, land_admins, sizeof land_admins), p += sizeof land_admins;
    for (int32_t i = 0; i < LAND_INSTS; i++)
        if (land_insts[i].used) memcpy(p, &i, 4), memcpy(p + 4, &land_insts[i], sizeof(LandInst)), p += 4 + sizeof(LandInst);
    for (int32_t i = 0; i < land_claim_count; i++)
        if (land_claims[i].used) memcpy(p, &i, 4), memcpy(p + 4, &land_claims[i], sizeof(LandClaim)), p += 4 + sizeof(LandClaim);
    return n;
}

static int land_party_fits(const LandParty* p) {
    return p->kind <= LP_WORLD && (p->kind != LP_INST || (p->inst >= 0 && p->inst < LAND_INSTS && land_insts[p->inst].used));
}

/* Back from land_encode's bytes; what does not hold together is left out.
 * Returns 0 if anything was. */
static int land_decode(const uint8_t* data, size_t size) {
    reset_land();
    LandHead h = {0};
    h.config = land_defaults;
    size_t head = offsetof(LandHead, config) + offsetof(LandConfig, left); /* the first layout of version 25 */
    if (size < head) return 0;
    memcpy(&h, data, head);
    if (h.size >= head && h.size <= size) memcpy(&h, data, h.size < sizeof h ? h.size : sizeof h);
    if (h.size < head || h.inst_size != sizeof(LandInst) || h.claim_size != sizeof(LandClaim) || h.admins != LAND_ADMINS ||
        h.insts > LAND_INSTS || h.claims > LAND_CLAIMS ||
        h.size + sizeof land_admins + h.insts * (4 + sizeof(LandInst)) + h.claims * (4 + sizeof(LandClaim)) != size)
        return 0;
    const uint8_t* p = data + h.size;
    land_config = h.config;
    if (land_config.area_most < 0 || land_config.claims_most < 0 || land_config.insts_most < 0 || land_config.absent_days < 0 ||
        land_config.lamppost_radius < 0 || land_config.lamppost_radius > LAND_RADIUS_MOST)
        land_config = land_defaults;
    land_config.law = land_config.law == LAND_LAW ? LAND_LAW : LAND_LOCK;
    land_config.left = land_config.left == LAND_LEFT_FREES ? LAND_LEFT_FREES : LAND_LEFT_OPENS;
    land_config.paste = land_config.paste == LAND_PASTE_GROUP ? LAND_PASTE_GROUP : LAND_PASTE_ALL;
    memcpy(land_admins, p, sizeof land_admins), p += sizeof land_admins;
    int whole = 1;
    for (uint32_t k = 0; k < h.insts; k++, p += 4 + sizeof(LandInst)) {
        int32_t i;
        memcpy(&i, p, 4);
        if (i < 0 || i >= LAND_INSTS) { whole = 0; continue; }
        memcpy(&land_insts[i], p + 4, sizeof(LandInst));
        LandInst* t = &land_insts[i];
        t->name[LAND_NAME - 1] = 0;
        if (t->member_count > LAND_MEMBERS || t->office_count < 1 || t->office_count > LAND_OFFICES || !t->name[0]) {
            memset(t, 0, sizeof *t);
            whole = 0;
            continue;
        }
        t->used = 1;
        t->law = t->law == LAND_LAW ? LAND_LAW : LAND_LOCK;
        for (int o = 0; o < t->office_count; o++) t->office[o].title[LAND_TITLE - 1] = 0;
    }
    for (uint32_t k = 0; k < h.claims; k++, p += 4 + sizeof(LandClaim)) {
        int32_t i;
        memcpy(&i, p, 4);
        if (i < 0 || i >= LAND_CLAIMS) { whole = 0; continue; }
        memcpy(&land_claims[i], p + 4, sizeof(LandClaim));
        if (i >= land_claim_count) land_claim_count = i + 1;
    }
    /* What a claim says must be one: rectangles in the world, a parent that is a claim, rules and parties that exist. */
    for (int i = 0; i < land_claim_count; i++) {
        LandClaim* c = &land_claims[i];
        if (!c->used) continue;
        int fine = c->rects >= 1 && c->rects <= LAND_RECTS && c->grants <= LAND_GRANTS && land_party_fits(&c->owner) &&
                   c->parent >= -1 && c->parent < land_claim_count && c->parent != i;
        for (int r = 0; fine && r < LAND_RIGHTS; r++) fine = c->rule[r] < LAND_LEVELS;
        for (int r = 0; fine && r < c->rects; r++) {
            const int16_t* q = c->rect[r];
            fine = q[0] >= 0 && q[1] >= 0 && q[2] < WX && q[3] < WZ && q[0] <= q[2] && q[1] <= q[3];
        }
        for (int g = 0; fine && g < c->grants; g++) fine = land_party_fits(&c->grant[g].to);
        if (!fine) memset(c, 0, sizeof *c), whole = 0;
    }
    for (int i = 0; i < land_claim_count; i++) /* a parent that went: on free land now */
        if (land_claims[i].used && land_claims[i].parent >= 0 && !land_claims[land_claims[i].parent].used) land_claims[i].parent = -1;
    for (int pass = 0; pass < LAND_CLAIMS; pass++) { /* depths, and no claim its own ancestor */
        int changed = 0;
        for (int i = 0; i < land_claim_count; i++) {
            LandClaim* c = &land_claims[i];
            if (!c->used) continue;
            int d = c->parent >= 0 ? land_claims[c->parent].depth + 1 : 0;
            if (d > 250) c->parent = -1, d = 0, whole = 0; /* a loop */
            if (c->depth != d) c->depth = (uint8_t)d, changed = 1;
        }
        if (!changed) break;
    }
    while (land_claim_count && !land_claims[land_claim_count - 1].used) land_claim_count--;
    return whole;
}

/* Everything about land, for a server's console. */
__attribute__((unused)) static void land_list(void) { /* the server's (server.c) */
    static const char* const levels[LAND_LEVELS] = {"anyone", "people", "heads"};
    printf("blocks: land: limits: area %d, claims %d, realms %d, found %d, %s, absent %d days (then %s), a Lamp-post claims %d, %s paste\n",
           land_config.area_most, land_config.claims_most, land_config.insts_most, land_config.may_found,
           land_config.law == LAND_LAW ? "law" : "locks", land_config.absent_days,
           land_config.left == LAND_LEFT_FREES ? "free" : "open", land_config.lamppost_radius,
           land_config.paste == LAND_PASTE_GROUP ? "only the host's group may" : "anyone may");
    for (int i = 0; i < LAND_ADMINS; i++)
        if (land_admins[i]) printf("blocks: land: admin %s\n", land_person_name(land_admins[i]));
    for (int i = 0; i < LAND_INSTS; i++) {
        const LandInst* t = &land_insts[i];
        if (!t->used) continue;
        printf("blocks: land: realm %s (%s), %d members:", t->name, t->law == LAND_LAW ? "law" : "locks", t->member_count);
        for (int k = 0; k < t->office_count; k++)
            printf(" %s %s;", t->office[k].title, t->office[k].holder ? land_person_name(t->office[k].holder) : "nobody");
        printf("\n");
    }
    for (int i = 0; i < land_claim_count; i++) {
        const LandClaim* c = &land_claims[i];
        if (!c->used) continue;
        printf("blocks: land: claim %d of %s, in %d: %d %d to %d %d; build %s, break %s, chests %s, %d granted\n", i,
               land_party_name(c->owner), c->parent, c->rect[0][0], c->rect[0][1], c->rect[0][2], c->rect[0][3], levels[c->rule[LAND_BUILD]],
               levels[c->rule[LAND_BREAK]], levels[c->rule[LAND_CHESTS]], c->grants);
    }
    int from = land_violation_count > LAND_VIOLATIONS ? land_violation_count - LAND_VIOLATIONS : 0;
    for (int k = from; k < land_violation_count; k++) {
        const LandViolation* v = &land_violations[k % LAND_VIOLATIONS];
        printf("blocks: land: day %u, %s broke the law of claim %d (right %d) at %d %d %d\n", v->day, land_person_name(v->who), v->claim,
               v->right, v->at[0], v->at[1], v->at[2]);
    }
}

/* ---- The edges a screen draws ------------------------------------------------ */

#define LAND_ENTERED_SHOWN 6.0f /* seconds the edges show stronger after coming into land one may not build in */
#define LAND_BORDER_NEAR 32     /* the rectangles shown come this near the player */
#define LAND_BORDER_EVERY 10    /* steps between two looks (a player walks a block or two) */

/* What player s's screen draws of the land (Seat.land_shown): the claims
 * near them, always, only played together in
 * the world, where land is kept. Coming into land they may not build in
 * is marked for a few seconds (land_entered_for), for the screen to show
 * the edge stronger. Looks every LAND_BORDER_EVERY steps, so a crowd costs
 * little. */
static void land_border(Seat* s, float dt, int frames) {
    if (s->land_entered_for > 0) s->land_entered_for = s->land_entered_for > dt ? s->land_entered_for - dt : 0;
    if (!shared_world || !at_home || !s->id) {
        s->land_shown_count = 0;
        s->land_claim_was = -1;
        return;
    }
    if ((frames + (int)(s - seats)) % LAND_BORDER_EVERY) return;
    int x = (int)floorf(s->body.x), z = (int)floorf(s->body.z), i = land_claim_at(x, z);
    if (i != s->land_claim_was && i >= 0 && !land_may(i, s->id, LAND_BUILD)) s->land_entered_for = LAND_ENTERED_SHOWN;
    s->land_claim_was = i;
    s->land_shown_count = 0;
    for (int c = 0; c < land_claim_count && s->land_shown_count < LAND_SHOWN; c++) {
        const LandClaim* cl = &land_claims[c];
        if (!cl->used) continue;
        for (int k = 0; k < cl->rects && s->land_shown_count < LAND_SHOWN; k++) {
            const int16_t* r = cl->rect[k];
            if (x < r[0] - LAND_BORDER_NEAR || x > r[2] + LAND_BORDER_NEAR || z < r[1] - LAND_BORDER_NEAR || z > r[3] + LAND_BORDER_NEAR) continue;
            memcpy(&s->land_shown[s->land_shown_count * 4], r, 4 * sizeof s->land_shown[0]);
            s->land_shown_may[s->land_shown_count++] = land_may(c, s->id, LAND_BUILD) || land_rules_world(s->id);
        }
    }
}
