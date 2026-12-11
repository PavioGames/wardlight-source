/* The state described, so that two builds can play together (net.c).
 *
 * The state is the game's memory in pieces (net_pieces), as this build's
 * compiler laid it out. Every field of it has a name here that does not
 * change between versions, a type and a place. A host whose build is not
 * the client's sends this description once (MSG_SCHEMA); the client makes
 * a plan from it (which of the host's bytes go into which of its own
 * fields) and copies each state by the plan instead of byte for byte.
 * Only names and numbers cross the network: never code, never a file.
 *
 * A field added to a struct the state carries goes in its list below
 * (test_game.c checks that every byte of each struct is in it). */

/* The kinds of number a field holds. */
enum { NT_I8 = 1, NT_U8, NT_I16, NT_U16, NT_I32, NT_U32, NT_I64, NT_U64, NT_F32, NT_F64, NT_KINDS };
static const uint8_t nt_size[NT_KINDS] = {0, 1, 1, 2, 2, 4, 4, 8, 8, 4, 8};

/* The kind of x, a number or an array of them (an array becomes a pointer
 * to its first element here); 0 for anything else. */
#define NT_OF(x)                                                                                                       \
    _Generic((x), char: NT_U8, signed char: NT_I8, unsigned char: NT_U8, short: NT_I16, unsigned short: NT_U16,       \
             int: NT_I32, unsigned: NT_U32, long: (sizeof(long) == 8 ? NT_I64 : NT_I32),                               \
             unsigned long: (sizeof(long) == 8 ? NT_U64 : NT_U32), long long: NT_I64, unsigned long long: NT_U64,      \
             float: NT_F32, double: NT_F64, char*: NT_U8, signed char*: NT_I8, unsigned char*: NT_U8, short*: NT_I16, \
             unsigned short*: NT_U16, int*: NT_I32, unsigned*: NT_U32, long*: (sizeof(long) == 8 ? NT_I64 : NT_I32),   \
             unsigned long*: (sizeof(long) == 8 ? NT_U64 : NT_U32), long long*: NT_I64,                                \
             unsigned long long*: NT_U64, float*: NT_F32, double*: NT_F64, default: 0)

typedef struct {
    const char* name;
    uint32_t offset, bytes;
    uint8_t type; /* NT_* */
} NetField;

typedef struct NetStruct {
    const char* name;
    uint32_t size;
    const NetField* fields;
    int count;
} NetStruct;

#define NF(st, m) {#m, (uint32_t)offsetof(st, m), (uint32_t)sizeof(((st*)0)->m), (uint8_t)NT_OF(((st*)0)->m)}
#define NET_STRUCT(st, list) {#st, (uint32_t)sizeof(st), list, (int)(sizeof list / sizeof list[0])}

static const NetField fields_game[] = {
    NF(Game, survival), NF(Game, bench), NF(Game, max_frames), NF(Game, day_seconds), NF(Game, spawn_x), NF(Game, spawn_y),
    NF(Game, spawn_z), NF(Game, bench_x), NF(Game, bench_y), NF(Game, bench_z), NF(Game, is_night), NF(Game, frames),
};

static const NetField fields_seat[] = {
    NF(Seat, used), NF(Seat, id), NF(Seat, name), NF(Seat, dim),
    NF(Seat, body.x), NF(Seat, body.y), NF(Seat, body.z), NF(Seat, body.vy), NF(Seat, body.yaw), NF(Seat, body.pitch),
    NF(Seat, body.on_ground), NF(Seat, health), NF(Seat, food), NF(Seat, warmth), NF(Seat, inventory), NF(Seat, bag),
    NF(Seat, bag_x), NF(Seat, bag_y), NF(Seat, bag_z), NF(Seat, bag_here), NF(Seat, bag_away), NF(Seat, grab_by), NF(Seat, grab_time),
    NF(Seat, grab_escape), NF(Seat, grab_grace), NF(Seat, drag_yaw), NF(Seat, grabbed_now), NF(Seat, drop_on_break),
    NF(Seat, craft_bag_first), NF(Seat, bag_full_events), NF(Seat, chest_events), NF(Seat, chest_said),
    NF(Seat, heard.index), NF(Seat, heard.who), NF(Seat, heard.kind), NF(Seat, heard.variant), NF(Seat, heard.name),
    NF(Seat, heard.trade), NF(Seat, heard.temper), NF(Seat, heard.belief), NF(Seat, heard.request), NF(Seat, heard.offer), NF(Seat, heard.word),
    NF(Seat, heard_count), NF(Seat, calm), NF(Seat, wake_in), NF(Seat, base_yaw), NF(Seat, base_pitch), NF(Seat, rate_yaw),
    NF(Seat, rate_pitch), NF(Seat, seen_breaks), NF(Seat, seen_places), NF(Seat, seen_crafts), NF(Seat, seen_deals),
    NF(Seat, seen_cuts), NF(Seat, seen_heard), NF(Seat, seen_voice), NF(Seat, thought_kind), NF(Seat, thought_index), NF(Seat, chest_open), NF(Seat, seen_chest_moves), NF(Seat, seen_chest_closes),
    NF(Seat, jump_was), NF(Seat, in_water), NF(Seat, was_in_water), NF(Seat, step_timer), NF(Seat, step_variant),
    NF(Seat, dig_x), NF(Seat, dig_y), NF(Seat, dig_z), NF(Seat, dig_blows), NF(Seat, dig_need), NF(Seat, aiming_note),
    NF(Seat, aiming_pickup), NF(Seat, aiming_survivor), NF(Seat, sheltered), NF(Seat, stations), NF(Seat, shelter_timer),
    NF(Seat, pick_x), NF(Seat, pick_z), NF(Seat, cold_rate), NF(Seat, breath_wait), NF(Seat, call_wait),
    NF(Seat, drag_wait), NF(Seat, hum), NF(Seat, shiver_wait), NF(Seat, belly_wait), NF(Seat, prev_warmth),
    NF(Seat, prev_food), NF(Seat, prev_sun), NF(Seat, prev_mist), NF(Seat, away_time), NF(Seat, prev_hunting),
    NF(Seat, prev_sheltered), NF(Seat, prev_stations), NF(Seat, prev_needs), NF(Seat, prev_notes), NF(Seat, prev_lit),
    NF(Seat, prev_away), NF(Seat, sk.sky), NF(Seat, sk.ambient), NF(Seat, sk.sun_dir), NF(Seat, sk.sun_color),
    NF(Seat, sk.moon_color), NF(Seat, sanctuary), NF(Seat, mist), NF(Seat, play_time), NF(Seat, tip_now), NF(Seat, tip_left),
    NF(Seat, home_x), NF(Seat, home_y), NF(Seat, home_z), NF(Seat, portal_waits), NF(Seat, at_portal), NF(Seat, group),
    NF(Seat, group_ask), NF(Seat, group_ask_left), NF(Seat, seen_group_asks), NF(Seat, group_stays), NF(Seat, lab_noise), NF(Seat, lab_mist),
    NF(Seat, lab_px), NF(Seat, lab_pz), NF(Seat, lab_grace), NF(Seat, lab_air), NF(Seat, lab_on_spot), NF(Seat, lab_aim),
    NF(Seat, lab_slams), NF(Seat, lab_powers), NF(Seat, lab_caught), NF(Seat, lab_dones), NF(Seat, lab_apart),
    NF(Seat, station_opens), NF(Seat, station_place), NF(Seat, portal_open), NF(Seat, portal_said),
    NF(Seat, portal_said_index), NF(Seat, portal_events), NF(Seat, seen_portal_ask), NF(Seat, land_told_at), NF(Seat, notes_read),
    NF(Seat, lives), NF(Seat, bed_x), NF(Seat, bed_y), NF(Seat, bed_z),
    NF(Seat, key_time), NF(Seat, key_x), NF(Seat, key_z), NF(Seat, key_health), NF(Seat, key_door), NF(Seat, key_guest),
    NF(Seat, build), NF(Seat, build_zone), NF(Seat, build_cx), NF(Seat, build_cz), NF(Seat, build_r), NF(Seat, build_x0),
    NF(Seat, build_z0), NF(Seat, build_x1), NF(Seat, build_z1), NF(Seat, cam), NF(Seat, cam_yaw), NF(Seat, cam_pitch),
    NF(Seat, build_asks_was), NF(Seat, build_zoom_seen), NF(Seat, build_refusals),
    NF(Seat, build_closes), NF(Seat, build_closed_for),
    NF(Seat, build_tool_now), NF(Seat, build_corner_set), NF(Seat, build_corner), NF(Seat, build_sel), NF(Seat, build_sel_lo),
    NF(Seat, build_sel_hi), NF(Seat, build_aim_ok), NF(Seat, build_aim), NF(Seat, build_hit), NF(Seat, build_ghost),
    NF(Seat, build_ghost_at), NF(Seat, build_ghost_size), NF(Seat, build_said), NF(Seat, build_said_n), NF(Seat, build_undos),
    NF(Seat, build_redos), NF(Seat, build_busy), NF(Seat, build_copy_size), NF(Seat, plan_offer_from),
    NF(Seat, plan_offer_name), NF(Seat, plan_offer_size), NF(Seat, taught), NF(Seat, taught_by), NF(Seat, taught_at),
    NF(Seat, land_shown), NF(Seat, land_shown_may), NF(Seat, land_shown_count), NF(Seat, land_claim_was), NF(Seat, land_entered_for),
};

static const NetField fields_creature[] = {
    NF(Creature, x), NF(Creature, y), NF(Creature, z), NF(Creature, vy), NF(Creature, yaw), NF(Creature, target_yaw),
    NF(Creature, speed), NF(Creature, timer), NF(Creature, phase), NF(Creature, on_ground), NF(Creature, color),
    NF(Creature, kind), NF(Creature, alive), NF(Creature, hp), NF(Creature, flee), NF(Creature, cooldown),
    NF(Creature, check), NF(Creature, stun), NF(Creature, hunting), NF(Creature, prey), NF(Creature, pack), NF(Creature, slot),
    NF(Creature, warn), NF(Creature, startled), NF(Creature, animal), NF(Creature, grows), NF(Creature, hidden), NF(Creature, hide_to),
    NF(Creature, leaving),
};

static const NetField fields_survivor[] = {
    NF(Survivor, body.x), NF(Survivor, body.y), NF(Survivor, body.z), NF(Survivor, body.vy), NF(Survivor, body.yaw),
    NF(Survivor, body.target_yaw), NF(Survivor, body.speed), NF(Survivor, body.timer), NF(Survivor, body.phase),
    NF(Survivor, body.on_ground), NF(Survivor, body.color), NF(Survivor, body.kind), NF(Survivor, body.alive),
    NF(Survivor, body.hp), NF(Survivor, body.flee), NF(Survivor, body.cooldown), NF(Survivor, body.check),
    NF(Survivor, body.stun), NF(Survivor, body.hunting), NF(Survivor, body.prey), NF(Survivor, body.pack), NF(Survivor, body.slot),
    NF(Survivor, body.warn), NF(Survivor, body.startled), NF(Survivor, body.animal), NF(Survivor, body.grows), NF(Survivor, body.hidden),
    NF(Survivor, body.hide_to), NF(Survivor, body.leaving), NF(Survivor, who), NF(Survivor, beacon),
    NF(Survivor, slot), NF(Survivor, name), NF(Survivor, trade), NF(Survivor, temper), NF(Survivor, belief),
    NF(Survivor, child), NF(Survivor, arriving), NF(Survivor, greeted), NF(Survivor, seen_lit), NF(Survivor, talks),
    NF(Survivor, pause), NF(Survivor, tx), NF(Survivor, tz), NF(Survivor, face), NF(Survivor, talk_hold),
    NF(Survivor, stuck), NF(Survivor, detour), NF(Survivor, detour_side), NF(Survivor, tries), NF(Survivor, lost),
    NF(Survivor, said_note), NF(Survivor, traded_day), NF(Survivor, person),
};

static const NetField fields_drop[] = {
    NF(Drop, x), NF(Drop, y), NF(Drop, z), NF(Drop, vy), NF(Drop, age), NF(Drop, thing), NF(Drop, n),
};

static const NetField fields_pickup[] = {
    NF(Pickup, x), NF(Pickup, y), NF(Pickup, z), NF(Pickup, yaw), NF(Pickup, item), NF(Pickup, index),
};

static const NetField fields_chest[] = {
    NF(Chest, x), NF(Chest, y), NF(Chest, z), NF(Chest, used), NF(Chest, count),
};

static const NetField fields_lab[] = {
    NF(Lab, built), NF(Lab, on), NF(Lab, done), NF(Lab, last), NF(Lab, doors), NF(Lab, mist), NF(Lab, gen_x), NF(Lab, gen_z),
    NF(Lab, bench_x), NF(Lab, bench_z), NF(Lab, p.x), NF(Lab, p.y), NF(Lab, p.z), NF(Lab, p.yaw), NF(Lab, p.shown),
    NF(Lab, p.crystal), NF(Lab, p.timer), NF(Lab, p.tx), NF(Lab, p.tz), NF(Lab, p.heard_x), NF(Lab, p.heard_z),
    NF(Lab, p.heard_for), NF(Lab, p.wander), NF(Lab, p.state), NF(Lab, p.room), NF(Lab, p.trapped), NF(Lab, p.events), NF(Lab, shards), NF(Lab, cots),
};

static const NetField fields_ante[] = {
    NF(Ante, built), NF(Ante, owner), NF(Ante, number), NF(Ante, spare),
};

static const NetField fields_portal[] = {
    NF(Portal, used), NF(Portal, x), NF(Portal, y), NF(Portal, z), NF(Portal, face), NF(Portal, colour), NF(Portal, access),
    NF(Portal, door), NF(Portal, owner), NF(Portal, name), NF(Portal, target), NF(Portal, antessala), NF(Portal, spare),
};

static const NetField fields_shown[] = {
    NF(SeatShown, used), NF(SeatShown, dim), NF(SeatShown, group), NF(SeatShown, group_ask), NF(SeatShown, group_stays),
    NF(SeatShown, id), NF(SeatShown, name), NF(SeatShown, body.x), NF(SeatShown, body.y), NF(SeatShown, body.z),
    NF(SeatShown, body.vy), NF(SeatShown, body.yaw), NF(SeatShown, body.pitch), NF(SeatShown, body.on_ground),
};

static const NetField fields_hidden[] = {
    NF(NetHidden, seats), NF(NetHidden, survivors),
};

static const NetStruct net_structs[] = {
    NET_STRUCT(Game, fields_game),         NET_STRUCT(Seat, fields_seat),     NET_STRUCT(Creature, fields_creature),
    NET_STRUCT(Survivor, fields_survivor), NET_STRUCT(Drop, fields_drop),     NET_STRUCT(Pickup, fields_pickup),
    NET_STRUCT(Chest, fields_chest),       NET_STRUCT(Lab, fields_lab),       NET_STRUCT(NetHidden, fields_hidden),
    NET_STRUCT(Ante, fields_ante),         NET_STRUCT(Portal, fields_portal),     NET_STRUCT(SeatShown, fields_shown),
};
enum { NET_STRUCTS = (int)(sizeof net_structs / sizeof net_structs[0]) };
enum { NS_GAME, NS_SEAT, NS_CREATURE, NS_SURVIVOR, NS_DROP, NS_PICKUP, NS_CHEST, NS_LAB, NS_HIDDEN, NS_ANTE, NS_PORTAL, NS_SHOWN };

/* Lists whose numbers go in events, by name: a client of another build
 * plays the sound the host means, or none. */
typedef struct {
    const char* name;
    const char* const* names;
    int count;
} NetList;
enum { LIST_SOUND, LIST_PLAYER_SOUND, LIST_HINT, NET_LISTS };
static const NetList net_lists[NET_LISTS] = {
    {"sound", sound_names, SOUNDS}, {"player_sound", player_sound_names, PLAYER_SOUNDS}, {"hint", hint_names, HINTS}};

/* ---- The description on the wire --------------------------------------- */

/* Little-endian numbers and short names: u8 length, then the bytes. */
#define NET_SCHEMA_MAGIC 0x4353574cu /* "LWSC" */
#define NET_NAME_MOST 63
#define NET_SCHEMA_MOST (256u << 10) /* a description bigger than this is not one */

static void put_u8(NetBuf* b, uint32_t v) { uint8_t x = (uint8_t)v; buf_put(b, &x, 1); }
static void put_u16(NetBuf* b, uint32_t v) { uint8_t x[2] = {(uint8_t)v, (uint8_t)(v >> 8)}; buf_put(b, x, 2); }
static void put_u32(NetBuf* b, uint32_t v) {
    uint8_t x[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)};
    buf_put(b, x, 4);
}
static void put_name(NetBuf* b, const char* s) {
    size_t n = strlen(s);
    if (n > NET_NAME_MOST) n = NET_NAME_MOST;
    put_u8(b, (uint32_t)n);
    buf_put(b, s, n);
}

/* What a host tells a client of another build about its state. */
static void net_schema_write(NetBuf* b) {
    b->len = 0;
    put_u32(b, NET_SCHEMA_MAGIC);
    put_u32(b, (uint32_t)net_state_size);
    put_u32(b, IO_SIZE);
    put_u16(b, NET_STRUCTS);
    for (int s = 0; s < NET_STRUCTS; s++) {
        const NetStruct* st = &net_structs[s];
        put_name(b, st->name);
        put_u32(b, st->size);
        put_u16(b, (uint32_t)st->count);
        for (int f = 0; f < st->count; f++) {
            put_name(b, st->fields[f].name);
            put_u32(b, st->fields[f].offset);
            put_u32(b, st->fields[f].bytes);
            put_u8(b, st->fields[f].type);
        }
    }
    put_u16(b, (uint32_t)net_piece_count);
    for (int i = 0; i < net_piece_count; i++) {
        const NetPiece* p = &net_pieces[i];
        put_name(b, p->name);
        put_u32(b, (uint32_t)p->size);
        put_u8(b, p->type);
        put_u16(b, p->st ? (uint32_t)(p->st - net_structs) : 0xffffu);
        put_u32(b, (uint32_t)p->base);
    }
    put_u16(b, NET_LISTS);
    for (int l = 0; l < NET_LISTS; l++) {
        put_name(b, net_lists[l].name);
        put_u16(b, (uint32_t)net_lists[l].count);
        for (int k = 0; k < net_lists[l].count; k++) put_name(b, net_lists[l].names[k]);
    }
}

/* ---- A client of another build: the host's description, checked -------- */

typedef struct {
    const uint8_t* p;
    size_t n, at;
    int ok;
} NetReader;

static uint32_t rd_u8(NetReader* r) {
    if (!r->ok || r->n - r->at < 1) return r->ok = 0;
    return r->p[r->at++];
}
static uint32_t rd_u16(NetReader* r) {
    if (!r->ok || r->n - r->at < 2) return r->ok = 0;
    uint32_t v = r->p[r->at] | (uint32_t)r->p[r->at + 1] << 8;
    r->at += 2;
    return v;
}
static uint32_t rd_u32(NetReader* r) {
    if (!r->ok || r->n - r->at < 4) return r->ok = 0;
    const uint8_t* b = r->p + r->at;
    r->at += 4;
    return b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}
/* A name: a few letters, digits and _ . - > * [ ]; anything else is no description. */
static void rd_name(NetReader* r, char* out) {
    uint32_t n = rd_u8(r);
    out[0] = 0;
    if (!r->ok || n == 0 || n > NET_NAME_MOST || r->n - r->at < n) {
        r->ok = 0;
        return;
    }
    for (uint32_t i = 0; i < n; i++) {
        char c = (char)r->p[r->at + i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || strchr("_.->*[]", c))) r->ok = 0;
        out[i] = c;
    }
    out[n] = 0;
    r->at += n;
}

#define HOST_STRUCTS 32
#define HOST_FIELDS 4096
#define HOST_PIECES 256
#define HOST_LIST 256
typedef struct {
    char name[NET_NAME_MOST + 1];
    uint32_t offset, bytes;
    uint8_t type;
} HostField;
typedef struct {
    char name[NET_NAME_MOST + 1];
    uint32_t size;
    int first, count; /* its fields in HostSchema.fields */
} HostStruct;
typedef struct {
    char name[NET_NAME_MOST + 1];
    uint32_t at, size, base;
    uint8_t type;
    int st; /* -1: a plain number or array */
} HostPiece;
typedef struct {
    uint32_t state_size;
    int structs, fields, pieces;
    HostStruct st[HOST_STRUCTS];
    HostField field[HOST_FIELDS];
    HostPiece piece[HOST_PIECES];
    int16_t maps[NET_LISTS][HOST_LIST]; /* the host's number in each list, as this build's (-1: none here) */
    int map_count[NET_LISTS];
} HostSchema;

/* One copy from the host's state into this build's memory: count numbers
 * of from_type at from, as to_type at to (the same type: bytes as they are). */
typedef struct {
    uint32_t from;
    uint8_t* to;
    uint32_t count;
    uint8_t from_type, to_type;
} NetCopy;

static struct {
    int on;          /* the host is another build: its states are copied by the plan */
    uint32_t state_size, io_at;
    NetCopy* copies;
    int count, cap;
    int16_t maps[NET_LISTS][HOST_LIST];
    int map_count[NET_LISTS];
} net_plan;

static void net_plan_clear(void) {
    free(net_plan.copies);
    memset(&net_plan, 0, sizeof net_plan);
}

/* Reads and checks a description; returns 0 when it is not a sound one. */
static int net_schema_read(HostSchema* hs, const uint8_t* data, size_t n) {
    NetReader r = {data, n, 0, 1};
    memset(hs, 0, sizeof *hs);
    if (n > NET_SCHEMA_MOST || rd_u32(&r) != NET_SCHEMA_MAGIC) return 0;
    hs->state_size = rd_u32(&r);
    if (rd_u32(&r) != IO_SIZE || hs->state_size < IO_SIZE || hs->state_size > NET_MAX_MESSAGE) return 0;
    hs->structs = (int)rd_u16(&r);
    if (hs->structs > HOST_STRUCTS) return 0;
    for (int s = 0; s < hs->structs && r.ok; s++) {
        HostStruct* st = &hs->st[s];
        rd_name(&r, st->name);
        st->size = rd_u32(&r);
        st->count = (int)rd_u16(&r);
        st->first = hs->fields;
        if (st->size == 0 || st->size > (1u << 20) || hs->fields + st->count > HOST_FIELDS) return 0;
        for (int f = 0; f < st->count && r.ok; f++) {
            HostField* hf = &hs->field[hs->fields++];
            rd_name(&r, hf->name);
            hf->offset = rd_u32(&r);
            hf->bytes = rd_u32(&r);
            hf->type = (uint8_t)rd_u8(&r);
            if (hf->type == 0 || hf->type >= NT_KINDS || hf->bytes == 0 || hf->bytes % nt_size[hf->type] ||
                hf->offset > st->size || hf->bytes > st->size - hf->offset)
                return 0;
        }
    }
    hs->pieces = (int)rd_u16(&r);
    if (!r.ok || hs->pieces > HOST_PIECES) return 0;
    uint32_t at = 0;
    for (int i = 0; i < hs->pieces && r.ok; i++) {
        HostPiece* p = &hs->piece[i];
        rd_name(&r, p->name);
        p->size = rd_u32(&r);
        p->type = (uint8_t)rd_u8(&r);
        uint32_t st = rd_u16(&r);
        p->base = rd_u32(&r);
        p->at = at;
        p->st = st == 0xffffu ? -1 : (int)st;
        if (p->size == 0 || p->size > hs->state_size - IO_SIZE - at) return 0;
        if (p->st < 0 && (p->type == 0 || p->type >= NT_KINDS || p->size % nt_size[p->type])) return 0;
        if (p->st >= 0 && (p->st >= hs->structs || p->base >= hs->st[p->st].size || (p->size + p->base) % hs->st[p->st].size)) return 0;
        at += p->size;
    }
    if (!r.ok || at != hs->state_size - IO_SIZE) return 0;
    int lists = (int)rd_u16(&r);
    for (int l = 0; l < lists && r.ok; l++) {
        char name[NET_NAME_MOST + 1], item[NET_NAME_MOST + 1];
        rd_name(&r, name);
        int count = (int)rd_u16(&r), mine = -1;
        if (count > HOST_LIST) return 0;
        for (int k = 0; k < NET_LISTS; k++)
            if (!strcmp(name, net_lists[k].name)) mine = k;
        for (int i = 0; i < count && r.ok; i++) {
            rd_name(&r, item);
            if (mine < 0) continue;
            hs->maps[mine][i] = -1;
            for (int k = 0; k < net_lists[mine].count; k++)
                if (!strcmp(item, net_lists[mine].names[k])) hs->maps[mine][i] = (int16_t)k;
        }
        if (mine >= 0) hs->map_count[mine] = count;
    }
    return r.ok && r.at == n;
}

static int net_plan_add(uint32_t from, uint8_t* to, uint32_t count, int from_type, int to_type) {
    NetCopy* last = net_plan.count ? &net_plan.copies[net_plan.count - 1] : NULL;
    if (last && from_type == to_type && last->from_type == last->to_type && last->from_type == from_type &&
        last->from + last->count * nt_size[from_type] == from && last->to + last->count * nt_size[to_type] == to) {
        last->count += count; /* one stretch of the same numbers in both: one copy */
        return 1;
    }
    if (net_plan.count == net_plan.cap) {
        int cap = net_plan.cap ? net_plan.cap * 2 : 256;
        NetCopy* more = realloc(net_plan.copies, sizeof(NetCopy) * (size_t)cap);
        if (!more) return 0;
        net_plan.copies = more;
        net_plan.cap = cap;
    }
    net_plan.copies[net_plan.count++] = (NetCopy){from, to, count, (uint8_t)from_type, (uint8_t)to_type};
    return 1;
}

/* Whether the host's struct is this build's, field for field (then its
 * padding is the same too, and its bytes can be copied as they are). */
static int net_same_struct(const HostSchema* hs, const HostStruct* hst, const NetStruct* st) {
    if (hst->size != st->size || hst->count != st->count) return 0;
    for (int f = 0; f < st->count; f++) {
        const HostField* hf = &hs->field[hst->first + f];
        const NetField* lf = &st->fields[f];
        if (strcmp(hf->name, lf->name) || hf->offset != lf->offset || hf->bytes != lf->bytes || hf->type != lf->type) return 0;
    }
    return 1;
}

/* The plan: for every piece and field this build has and the host's has
 * too (by name), where it comes from. What only this build has stays as
 * it is (zeroed now); what only the host's has is not read. */
static int net_plan_make(const HostSchema* hs) {
    net_plan_clear();
    net_plan.state_size = hs->state_size;
    net_plan.io_at = hs->state_size - IO_SIZE;
    memcpy(net_plan.maps, hs->maps, sizeof net_plan.maps);
    memcpy(net_plan.map_count, hs->map_count, sizeof net_plan.map_count);
    int16_t match[256];
    for (int i = 0; i < net_piece_count; i++) {
        const NetPiece* lp = &net_pieces[i];
        uint8_t* local = net_piece_at(i);
        memset(local, 0, lp->size);
        const HostPiece* hp = NULL;
        for (int k = 0; k < hs->pieces && !hp; k++)
            if (!strcmp(hs->piece[k].name, lp->name)) hp = &hs->piece[k];
        if (!hp) continue;
        if (!lp->st) { /* numbers: as many as both have */
            if (hp->st >= 0) continue;
            uint32_t n = (uint32_t)(lp->size / nt_size[lp->type]), m = hp->size / nt_size[hp->type];
            if (!net_plan_add(hp->at, local, n < m ? n : m, hp->type, lp->type)) return 0;
            continue;
        }
        if (hp->st < 0) continue;
        const HostStruct* hst = &hs->st[hp->st];
        if (strcmp(hst->name, lp->st->name)) continue;
        if (net_same_struct(hs, hst, lp->st) && hp->base == lp->base) { /* laid out alike: the whole piece at once */
            if (!net_plan_add(hp->at, local, (uint32_t)(lp->size < hp->size ? lp->size : hp->size), NT_U8, NT_U8)) return 0;
            continue;
        }
        if (lp->st->count > 256) return 0;
        for (int f = 0; f < lp->st->count; f++) { /* the host's field of the same name, once for all elements */
            match[f] = -1;
            for (int g = 0; g < hst->count && match[f] < 0; g++)
                if (!strcmp(hs->field[hst->first + g].name, lp->st->fields[f].name)) match[f] = (int16_t)(hst->first + g);
        }
        uint32_t elements = (uint32_t)((lp->size + lp->base) / lp->st->size), host_elements = (hp->size + hp->base) / hst->size;
        if (host_elements < elements) elements = host_elements;
        for (uint32_t e = 0; e < elements; e++)
            for (int f = 0; f < lp->st->count; f++) {
                const NetField* lf = &lp->st->fields[f];
                if (match[f] < 0 || lf->offset < lp->base) continue;
                const HostField* hf = &hs->field[match[f]];
                if (hf->offset < hp->base) continue;
                uint32_t n = lf->bytes / nt_size[lf->type], m = hf->bytes / nt_size[hf->type];
                if (!net_plan_add(hp->at + e * hst->size + hf->offset - hp->base, local + e * lp->st->size + lf->offset - lp->base,
                                  n < m ? n : m, hf->type, lf->type))
                    return 0;
            }
    }
    net_plan.on = 1;
    return 1;
}

/* A number of one kind as another, kept inside what the other holds (the
 * rest is the client's mending, as for any number from a host). */
static void net_convert(const uint8_t* from, int ft, uint8_t* to, int tt) {
    int64_t i = 0;
    double d = 0;
    int is_float = ft == NT_F32 || ft == NT_F64;
    switch (ft) {
    case NT_I8: { int8_t v; memcpy(&v, from, 1); i = v; break; }
    case NT_U8: i = *from; break;
    case NT_I16: { int16_t v; memcpy(&v, from, 2); i = v; break; }
    case NT_U16: { uint16_t v; memcpy(&v, from, 2); i = v; break; }
    case NT_I32: { int32_t v; memcpy(&v, from, 4); i = v; break; }
    case NT_U32: { uint32_t v; memcpy(&v, from, 4); i = v; break; }
    case NT_I64: { int64_t v; memcpy(&v, from, 8); i = v; break; }
    case NT_U64: { uint64_t v; memcpy(&v, from, 8); i = v > INT64_MAX ? INT64_MAX : (int64_t)v; break; }
    case NT_F32: { float v; memcpy(&v, from, 4); d = v; break; }
    case NT_F64: memcpy(&d, from, 8); break;
    }
    if (is_float && tt != NT_F32 && tt != NT_F64) i = d >= 9.2e18 ? INT64_MAX : d <= -9.2e18 ? INT64_MIN : d == d ? (int64_t)d : 0;
    if (!is_float) d = (double)i;
#define CLAMP(lo, hi) (i < (lo) ? (lo) : i > (hi) ? (hi) : i)
    switch (tt) {
    case NT_I8: { int8_t v = (int8_t)CLAMP(INT8_MIN, INT8_MAX); memcpy(to, &v, 1); break; }
    case NT_U8: { uint8_t v = (uint8_t)CLAMP(0, UINT8_MAX); memcpy(to, &v, 1); break; }
    case NT_I16: { int16_t v = (int16_t)CLAMP(INT16_MIN, INT16_MAX); memcpy(to, &v, 2); break; }
    case NT_U16: { uint16_t v = (uint16_t)CLAMP(0, UINT16_MAX); memcpy(to, &v, 2); break; }
    case NT_I32: { int32_t v = (int32_t)CLAMP(INT32_MIN, INT32_MAX); memcpy(to, &v, 4); break; }
    case NT_U32: { uint32_t v = (uint32_t)CLAMP(0, (int64_t)UINT32_MAX); memcpy(to, &v, 4); break; }
    case NT_I64: memcpy(to, &i, 8); break;
    case NT_U64: { uint64_t v = i < 0 ? 0 : (uint64_t)i; memcpy(to, &v, 8); break; }
    case NT_F32: { float v = (float)d; memcpy(to, &v, 4); break; }
    case NT_F64: memcpy(to, &d, 8); break;
    }
#undef CLAMP
}

/* A state from a host of another build, into this one's memory. */
static void net_plan_apply(const uint8_t* state) {
    for (int k = 0; k < net_plan.count; k++) {
        const NetCopy* c = &net_plan.copies[k];
        if (c->from_type == c->to_type) memcpy(c->to, state + c->from, (size_t)c->count * nt_size[c->to_type]);
        else
            for (uint32_t i = 0; i < c->count; i++)
                net_convert(state + c->from + i * nt_size[c->from_type], c->from_type, c->to + i * nt_size[c->to_type], c->to_type);
    }
}

/* A number from one of the host's lists (a sound, ...) as this build's, or -1. */
static int net_list_map(int list, int v) {
    if (!net_plan.on) return v;
    if (v < 0 || v >= net_plan.map_count[list] || v >= HOST_LIST) return -1;
    return net_plan.maps[list][v];
}
