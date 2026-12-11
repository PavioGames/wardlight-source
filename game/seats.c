/* Wardlight: the players of a game. Each has a seat: their body, what they
 * carry, how fed and warm they are, the grab, and what the last step found
 * out about them for whoever draws their screen.
 * Part of the rules (sim.c): no drawing here. */

/* ---- Seats -------------------------------------------------------------- */

/* The seats there are: as many as a dedicated server may take (its limit,
 * WARDLIGHT_MAX_PLAYERS, is lower unless raised; a game hosted on a PC
 * takes 8 and a phone 4). A test build may have more (the load test,
 * game/tools/load.sh, builds server and bots with -DMAX_PLAYERS=400): the
 * protocol's layout counts them, so such a build plays only with itself. */
#ifndef MAX_PLAYERS
#define MAX_PLAYERS 128
#endif
#define MAX_CARRIED 9999
#define MAX_HEALTH 10.0f
#define MAX_FOOD 10.0f
#define MAX_WARMTH 10.0f
#define PLAYER_NAME 24 /* bytes of a player's name, with the ending zero */
#define LAND_SHOWN 8   /* land rectangles a player's screen draws the edges of (land_border, land.c) */

#define TAUGHT_CRAFTS 3 /* the crafts a resident teaches (society.c): cook, glass, smith */

/* What the last survivor to speak said to a player, for whoever shows their
 * screen: the rules only say who and about what, and what can be dealt
 * (step.c copies it into SharedIo when heard_count changes). */
typedef struct {
    int index, who, kind, variant, name, trade, temper, belief;
    int request[2]; /* what they ask for (io_thing), while it is open and carried things meet it */
    int offer[3];   /* what they trade: wants (two) and gives, while it can be made today */
    int word;       /* the thing a word they learned or knew by ear means (voice.c): palette index + 1, 0 none */
} Heard;

typedef struct {
    int used;      /* someone plays in this seat */
    SharedIo* io;  /* what they ask for, and what their screen shows */
    uint64_t id;   /* who they are across games (0: whoever plays the world alone) */
    char name[PLAYER_NAME];
    int dim;       /* the dimension they are in (world.c): 0, the world */

    /* Their body and state: what a save keeps for each player. */
    Player body;
    float health, food, warmth;
    uint16_t inventory[THING_TYPES]; /* blocks and items carried, by id */
    /* What they carried when they fainted, in a bag where it happened
     * (survival.c); bag_here: there is one. */
    uint16_t bag[THING_TYPES];
    float bag_x, bag_y, bag_z;
    int bag_here;
    int bag_away; /* the bag is on the other side, where they were caught (bag_x and the rest are over there) */

    /* The grab: which night creature holds them (-1: none), for how long,
     * how far they have got free (0-1), seconds of safety after getting
     * free, and which way it drags them. */
    int grab_by;
    float grab_time, grab_escape, grab_grace, drag_yaw;
    int grabbed_now; /* grabbed in this step */

    /* Their own settings (the pause menu), from io every step. */
    int drop_on_break;   /* what breaking gives lies on the ground; else straight to the bag */
    int craft_bag_first; /* recipes take from the bag before the base's chests */

    /* Counted up for their screen. */
    int bag_full_events; /* something did not fit in the bag */
    int chest_events;    /* something about a chest the screen should say (chest_said) */
    int chest_said;      /* CHEST_SAID_* */
    Heard heard;
    int heard_count;

    /* Between steps. */
    float calm;    /* seconds until health starts coming back */
    float wake_in; /* seconds until the protagonist wakes after fainting */
    float base_yaw, base_pitch; /* io's look angles when the game started */
    float rate_yaw, rate_pitch; /* turned so far by a controller stick */
    int seen_breaks, seen_places, seen_crafts, seen_deals; /* io's counters already answered */
    int seen_cuts;
    int seen_heard; /* survivors' lines already passed on (heard_count) */
    int seen_voice; /* io's voice_says already answered (voice.c) */
    /* What the one they spoke to had said before a "hm?" (TALK_THINK): its
     * kind + 1 and who (0: none), so that what is understood after it
     * answers that, a "yes" to the trade they had offered too (voice.c). */
    int thought_kind, thought_index;
    int chest_open; /* the chest whose screen is up (storage.c), or -1 */
    int seen_chest_moves, seen_chest_closes;
    int jump_was;
    int in_water, was_in_water;
    float step_timer; /* until the next footstep */
    int step_variant;
    int dig_x, dig_y, dig_z, dig_blows, dig_need; /* the block being broken, and how far along */
    int aiming_note, aiming_pickup, aiming_survivor;
    int sheltered; /* in a closed room */
    int stations;  /* SURVIVAL_NEAR_* around them */
    float shelter_timer;
    float pick_x, pick_z; /* where they were when the day's pickups were last looked at (survival.c) */
    float cold_rate; /* warmth gained (or lost) per second */

    /* Waits between sounds, and what the last step saw, for the hints. */
    float breath_wait, call_wait, drag_wait, hum, shiver_wait, belly_wait;
    float prev_warmth, prev_food, prev_sun, prev_mist, away_time;
    int prev_hunting, prev_sheltered, prev_stations, prev_needs, prev_notes, prev_lit, prev_away;

    /* Found out by the last step, for drawing and sound. */
    Sky sk;          /* the sky and the light where they are */
    float sanctuary; /* 0-1: how far inside a lit beacon's sanctuary */
    float mist;      /* 0-1: how thick the mist is there */

    /* First-time tips (tips.c). */
    float play_time; /* seconds played since the world opened, not paused */
    int tip_now;     /* TIP_* + 1 on screen, or 0 */
    float tip_left;  /* seconds it stays, or until the next can come */
    /* Where they were in the world when they left it for another dimension
     * (dims.c), and where they come back to. */
    float home_x, home_y, home_z;
    int portal_waits; /* times the portal did not open because someone of their group was far: counted up for their screen */
    int at_portal;    /* standing in it now (one count for each time they walk in) */
    /* Their group (below): its leader's seat + 1, or 0 when they are on
     * their own; who invited them and for how long the invitation stands. */
    int group;
    int group_ask;        /* the inviter's seat + 1, or 0 */
    float group_ask_left; /* seconds */
    int seen_group_asks;  /* io's counter already answered */
    int group_stays;      /* they chose to stay when their group goes (through a portal, down into a laboratory) */

    /* In a laboratory (lab.c): how loud they are (0-1, what the Porteiro
     * hears), where they stood a step ago, seconds nothing catches them
     * after waking at its entrance, and what the last step saw. */
    float lab_noise, lab_mist, lab_px, lab_pz, lab_grace;
    int lab_air, lab_on_spot, lab_aim;
    /* Counted up for their screen: the door slammed behind them, a generator
     * came on, the Porteiro caught them, the laboratory was completed, the
     * stairs stayed shut because someone of their group was far. */
    int lab_slams, lab_powers, lab_caught, lab_dones, lab_apart;
    /* Counted up when they open a workstation's recipes by using it, and which (STATION_PLACE_*). */
    int station_opens, station_place;
    /* Portals (portals.c): the one of theirs whose settings are open (-1:
     * none), and what happened at one last (PORTAL_SAID_*, which portal),
     * counted up for their screen; the settings they asked for, seen. */
    int portal_open, portal_said, portal_said_index, portal_events, seen_portal_ask;
    float land_told_at; /* play_seconds when they were last told they may not, there (land.c; 0: never) */
    /* The notes they have read, bit n for note n: the recipes they know
     * (a laboratory's notes teach its machines' recipes). Kept in the save. */
    uint32_t notes_read;
    /* Where they wake after fainting in the world (lab.c, "Living there"):
     * LIVES_START, or LIVES_LAB on the cot at bed_x, bed_y, bed_z of the
     * completed laboratory. Kept in the save (version 26). */
    int lives, bed_x, bed_y, bed_z;
    /* The pocket key (key.c): how long it has been opening (0: not), from
     * where and with what health it started, and whether the door it
     * opened in their Antessala is there. */
    float key_time, key_x, key_z, key_health;
    int key_door;
    int key_guest; /* in someone else's Antessala, come in by their key's door with their group (key.c) */
    /* The build mode (build.c): in it; the zone it opened in (a BuildZone:
     * ZONE_*, round's middle and radius, box's corners); the free camera
     * (its eye, where it looks); the asks and the zoom already seen; times
     * it did not open (no safe zone there) and times it closed by itself
     * (the zone gone), counted up for their screen, and how long more the
     * screen says it closed. */
    int build, build_zone;
    float build_cx, build_cz, build_r, build_x0, build_z0, build_x1, build_z1;
    float cam[3], cam_yaw, cam_pitch;
    int build_asks_was, build_zoom_seen, build_refusals;
    int build_closes;
    float build_closed_for;
    /* Drawing in it (drafts.c): the tool in use, the corner a line, a floor,
     * a wall or a box has so far, the box selected (its lowest and highest
     * cells), where the finger points (the cell before the one it hits,
     * and that one), the copy's ghost (its corner and size), what the
     * screen is told (BUILD_SAID_*, counted), and how many edits may be
     * undone and redone, and whether one is still going into the world;
     * the copy's size (0: none), for a client's screen: the copy is the
     * host's. */
    int build_tool_now, build_corner_set, build_corner[3], build_sel, build_sel_lo[3], build_sel_hi[3];
    int build_aim_ok, build_aim[3], build_hit[3], build_ghost, build_ghost_at[3], build_ghost_size[3];
    int build_said, build_said_n, build_undos, build_redos, build_busy;
    int build_copy_size[3];
    /* A plan another player offers them (net.c, host_plan_offer): that
     * player's seat + 1 (0: none), the plan's name and its size. */
    int plan_offer_from;
    char plan_offer_name[24]; /* PLAN_NAME */
    int plan_offer_size[3];
    /* What residents taught them of the crafts (society.c), told by the
     * host for their notebook's instructions: a bit for each craft from the
     * cook's (TAUGHT_CRAFTS: cook, glass, smith); for each, 1 + the name
     * of who taught it (DRAWN_NAMES; 0: no one living remembers) and their
     * village's name (LAND_NAME bytes each, a flat list; none: empty). */
    int taught;
    int taught_by[TAUGHT_CRAFTS];
    char taught_at[TAUGHT_CRAFTS * 32]; /* LAND_NAME each */
    /* The land's edges their screen draws (land_border, land.c): the
     * rectangles of the claims near them, inclusive columns, and whether
     * they may build in each; filled only while it matters (a tool in hand,
     * or a few seconds after coming into land they may not build in). The
     * claim under them a moment ago, and how long more since they came in. */
    int16_t land_shown[LAND_SHOWN * 4]; /* x0, z0, x1, z1 each (a flat list: the schema knows no two-deep arrays) */
    uint8_t land_shown_may[LAND_SHOWN];
    int land_shown_count, land_claim_was;
    float land_entered_for;
} Seat;

enum { LIVES_START, LIVES_LAB, LIVES_KINDS };

/* A seat as a new player has it: nothing carried, fed, warm and well, and
 * the waits and the hints' memory as a new run has them. */
#define SEAT_NEW(u)                                                                                             \
    {.used = u, .health = MAX_HEALTH, .food = MAX_FOOD, .warmth = MAX_WARMTH, .grab_by = -1, .dig_x = -1, .dig_y = -1,     \
     .dig_z = -1, .dig_need = 1, .call_wait = 5, .shiver_wait = 10, .belly_wait = 20, .prev_warmth = MAX_WARMTH, \
     .prev_food = MAX_FOOD, .prev_sun = 1, .prev_lit = -1, .chest_open = -1, .portal_open = -1}

/* Before any game_init there is already one player, in the first seat. */
static Seat seats[MAX_PLAYERS] = {[0] = SEAT_NEW(1), [1 ... MAX_PLAYERS - 1] = SEAT_NEW(0)};

/* The player the rules are acting for: game_step points it at each seat in
 * turn, and what gives, takes, feeds or is heard goes to that one. A game
 * played alone has only seats[0]. */
static Seat* me = &seats[0];

static void seat_init(Seat* s) { *s = (Seat)SEAT_NEW(0); }

/* Whether s is playing, in the dimension the rules are acting in: the
 * players a place's creatures, sounds and things have to do with. */
static int seat_here(const Seat* s) { return s->used && s->dim == here_i; }

/* The seat nearest to x, z among those in use here (seats[0] when none is). */
static Seat* nearest_seat(float x, float z) {
    Seat* best = &seats[0];
    float best_d = 1e30f;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        if (!seat_here(&seats[i])) continue;
        float dx = seats[i].body.x - x, dz = seats[i].body.z - z, d = dx * dx + dz * dz;
        if (d < best_d) { best_d = d; best = &seats[i]; }
    }
    return best;
}

/* The seats in use here and where they stand, gathered once for a loop
 * that asks for the nearest many times (a creature each): nearest_seat
 * goes through every seat of MAX_PLAYERS, each a long way from the next
 * in memory. Gather again when a player may have moved. */
typedef struct {
    int n;
    float x[MAX_PLAYERS], z[MAX_PLAYERS];
    Seat* seat[MAX_PLAYERS];
} SeatsHere;

static void seats_gather(SeatsHere* g) {
    g->n = 0;
    for (int i = 0; i < MAX_PLAYERS; i++)
        if (seat_here(&seats[i])) {
            g->x[g->n] = seats[i].body.x, g->z[g->n] = seats[i].body.z;
            g->seat[g->n++] = &seats[i];
        }
}

/* nearest_seat among those gathered: the same seat it would give. */
static Seat* nearest_gathered(const SeatsHere* g, float x, float z) {
    Seat* best = &seats[0];
    float best_d = 1e30f;
    for (int k = 0; k < g->n; k++) {
        float dx = g->x[k] - x, dz = g->z[k] - z, d = dx * dx + dz * dz;
        if (d < best_d) { best_d = d; best = g->seat[k]; }
    }
    return best;
}

static int seats_used(void) {
    int n = 0;
    for (int i = 0; i < MAX_PLAYERS; i++) n += seats[i].used != 0;
    return n;
}

/* How many players are in dimension d. */
static int seats_in(int d) {
    int n = 0;
    for (int i = 0; i < MAX_PLAYERS; i++) n += seats[i].used && seats[i].dim == d;
    return n;
}

/* The nth seat in use here, counting round (seats[0] when none is): a fair
 * way to share out what comes to one player at a time. */
static Seat* seat_in_turn(int n) {
    int used = seats_in(here_i);
    if (!used) return &seats[0];
    n %= used;
    for (int i = 0; i < MAX_PLAYERS; i++)
        if (seat_here(&seats[i]) && n-- == 0) return &seats[i];
    return &seats[0];
}

/* Several players may be in this world (a server's, or a hosted game). */
static int shared_world;

/* ---- Groups -------------------------------------------------------------- */

/* A group is put together by its players, for the laboratories and the
 * other side: whoever starts one invites, anyone
 * leaves, and on their own a player's group is themselves. Only who is
 * playing now counts. It is not saved. */
#define GROUP_MOST MAX_PLAYERS
#define GROUP_USUAL 8 /* the most in a group unless the host says otherwise */
static int group_limit = GROUP_USUAL; /* the most players in a group: a setting (WARDLIGHT_GROUP_MAX) */
#define GROUP_ASK_SECONDS 60.0f      /* how long an invitation stands */
#define GROUP_REACH 16.0f            /* blocks: within it of each other, a group is together */

/* Whether a and b are in the same group (a player alone is their own). */
static int same_group(const Seat* a, const Seat* b) { return a == b || (a->group && a->group == b->group); }

/* Whether viewer's screen shows other as another player (their body, and
 * their name over it): never the viewer's own seat, nor a seat with the
 * viewer's own id, whatever the host's word on where it stands; only who
 * is in the same place. */
static int seat_shown_to(const Seat* other, const Seat* viewer) {
    return other->used && other != viewer && (!viewer->id || other->id != viewer->id) && other->dim == viewer->dim;
}

/* A name no one else playing has: name as it is, or with " 2", " 3"... (a
 * host gives it to whoever joins, so that two phones named alike are told
 * apart on each other's screens). */
static void seat_name_unique(char* name, size_t size, const Seat* except) {
    char base[PLAYER_NAME];
    snprintf(base, sizeof base, "%s", name);
    for (int n = 2; n < 100; n++) {
        int taken = 0;
        for (int i = 0; i < MAX_PLAYERS && !taken; i++)
            taken = seats[i].used && &seats[i] != except && !strncmp(seats[i].name, name, PLAYER_NAME);
        if (!taken) return;
        char tail[16];
        snprintf(tail, sizeof tail, " %d", n);
        size_t keep = strlen(base), room = size - 1 - strlen(tail);
        if (keep > room) keep = room;
        snprintf(name, size, "%.*s%s", (int)keep, base, tail);
    }
}

/* How many players are in s's group, s among them. */
static int group_players(const Seat* s) {
    int n = 0;
    for (int i = 0; i < MAX_PLAYERS; i++) n += seats[i].used && same_group(s, &seats[i]);
    return n;
}

/* Whether everyone of s's group who is in the same place as s is within
 * r blocks of them. Whoever is somewhere else (dragged to the other side,
 * say) does not hold the others back. */
/* Whether o goes when s's group goes from where s is: s always; another of
 * the group in the same place, unless one of them chose to stay (who stays
 * neither holds the group back nor is taken along, and goes alone). */
static int group_goes_with(const Seat* s, const Seat* o) {
    if (o == s) return 1;
    return o->used && o->dim == s->dim && same_group(s, o) && !o->group_stays && !s->group_stays;
}

static int group_together(const Seat* s, float r) {
    for (int i = 0; i < MAX_PLAYERS; i++) {
        if (!group_goes_with(s, &seats[i])) continue;
        float dx = seats[i].body.x - s->body.x, dz = seats[i].body.z - s->body.z;
        if (dx * dx + dz * dz > r * r) return 0;
    }
    return 1;
}

/* Whether s's group may go where a group goes together (the other side
 * through the portal, a laboratory): those of it who are here must be
 * close by. Each place is a dimension of its own, so only the group goes
 * and the rest of the world stays. */
static int group_may_cross(const Seat* s) { return group_together(s, GROUP_REACH); }

/* The players who go when s's group goes: s and those of the group in the
 * same place who did not choose to stay, in out (room for MAX_PLAYERS).
 * Returns how many. Move each with dim_enter (or what enters the place for
 * one player). */
static int group_members_here(Seat* s, Seat** out) {
    int n = 0;
    for (int i = 0; i < MAX_PLAYERS; i++)
        if (group_goes_with(s, &seats[i])) out[n++] = &seats[i];
    return n;
}

/* Bit n: the player in seat n chose to stay when their group goes (SharedIo.group_staying). */
/* Bit n for the player in seat n (of the first 31) who chose to stay. */
static int32_t group_staying_bits(void) {
    int32_t bits = 0;
    for (int i = 0; i < MAX_PLAYERS && i < 31; i++)
        if (seats[i].used && seats[i].group_stays) bits |= 1 << i;
    return bits;
}

static void group_decline(Seat* s) {
    s->group_ask = 0;
    s->group_ask_left = 0;
}

/* s invites the player in seat [to] (from 0). Only someone alone or a
 * group's leader invites, only someone alone is invited, and the group has
 * a most. Returns 0 when it cannot be. */
static int group_invite(Seat* s, int to) {
    int mine = (int)(s - seats) + 1;
    if (to < 0 || to >= MAX_PLAYERS || !s->used) return 0;
    Seat* t = &seats[to];
    if (!t->used || t == s || t->group || (s->group && s->group != mine) || group_players(s) >= group_limit) return 0;
    t->group_ask = mine;
    t->group_ask_left = GROUP_ASK_SECONDS;
    return 1;
}

/* s says yes to the invitation they have. Returns 0 when it no longer stands. */
static int group_accept(Seat* s) {
    int from = s->group_ask;
    group_decline(s);
    if (from < 1 || from > MAX_PLAYERS || s->group) return 0;
    Seat* leader = &seats[from - 1];
    if (!leader->used || (leader->group && leader->group != from) || group_players(leader) >= group_limit) return 0;
    leader->group = from; /* a group of one becomes a group */
    s->group = from;
    s->group_stays = 0; /* new to a group: goes with it until they say otherwise */
    printf("blocks: %s is in %s's group now\n", s->name, leader->name);
    return 1;
}

/* s leaves their group (also when they stop playing). The lead passes to
 * the next player in it; a group left with one player is no group. */
static void group_leave(Seat* s) {
    int was = s->group, mine = (int)(s - seats) + 1, next = 0, left = 0;
    s->group = 0;
    s->group_stays = 0;
    if (was) printf("blocks: %s left their group\n", s->name);
    for (int i = 0; i < MAX_PLAYERS; i++) {
        if (seats[i].group_ask == mine) group_decline(&seats[i]); /* what they asked goes with them */
        if (!was || !seats[i].used || seats[i].group != was) continue;
        left++;
        if (!next) next = i + 1;
    }
    for (int i = 0; i < MAX_PLAYERS; i++)
        if (was && seats[i].used && seats[i].group == was) seats[i].group = left < 2 ? 0 : was == mine ? next : was;
}

/* An invitation does not stand for ever, nor after the one who made it left. */
static void group_tick(Seat* s, float dt) {
    if (!s->group_ask) return;
    const Seat* from = s->group_ask >= 1 && s->group_ask <= MAX_PLAYERS ? &seats[s->group_ask - 1] : NULL;
    if (!from || !from->used || (s->group_ask_left -= dt) <= 0) group_decline(s);
}

/* What a player asks about groups, as SharedIo.group_ask carries it. */
enum { GROUP_ASK_INVITE = 1, GROUP_ASK_ACCEPT, GROUP_ASK_DECLINE, GROUP_ASK_LEAVE, GROUP_ASK_STAY, GROUP_ASK_GO };

/* What s's screen shows of everyone's group (the app's group panel, through
 * BlocksPlatform.group_view; SharedIo.group_seats has the first 8): a byte
 * for each seat, these bits. */
enum {
    GROUP_SEEN_PLAYS = 1,      /* someone plays in this seat */
    GROUP_SEEN_YOU = 2,        /* it is s */
    GROUP_SEEN_WITH_YOU = 4,   /* in s's group (s with others) */
    GROUP_SEEN_LEADS = 8,      /* leads their group */
    GROUP_SEEN_OTHER = 16,     /* in a group without s */
    GROUP_SEEN_WAITING = 32,   /* s invited them; no answer yet */
    GROUP_SEEN_ASKS_YOU = 64,  /* invites s */
    GROUP_SEEN_INVITABLE = 128 /* s may invite them now */
};

static void group_seen(const Seat* s, uint8_t* out) {
    int mine = (int)(s - seats) + 1, lead = !s->group || s->group == mine, room = group_players(s) < group_limit;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        const Seat* o = &seats[i];
        uint8_t b = 0;
        if (o->used) {
            int with = o != s && same_group(s, o);
            b = GROUP_SEEN_PLAYS;
            if (o == s) b |= GROUP_SEEN_YOU;
            if (with) b |= GROUP_SEEN_WITH_YOU;
            if (o->group == i + 1) b |= GROUP_SEEN_LEADS;
            if (o->group && !same_group(s, o)) b |= GROUP_SEEN_OTHER;
            if (o != s && o->group_ask == mine) b |= GROUP_SEEN_WAITING;
            if (s->group_ask == i + 1) b |= GROUP_SEEN_ASKS_YOU;
            if (o != s && !o->group && o->group_ask != mine && lead && room) b |= GROUP_SEEN_INVITABLE;
        }
        out[i] = b;
    }
}
