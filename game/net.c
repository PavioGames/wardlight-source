/* Wardlight: playing together. One game holds the world and decides
 * everything (the host: a server, see server.c); the others (clients) send
 * what their player asks for and are sent the world to draw.
 *
 * A client sends its SharedIo, of which the host takes only what the app
 * writes (movement, actions, settings). The host steps the game for every
 * seat (game_step_all) and sends each client: the chunks whose blocks
 * changed, the sounds and bursts of particles the rules asked for, and the
 * state of the game (creatures, survivors, the players' seats, the time,
 * the client's own SharedIo as the rules wrote it), as the bytes that
 * changed since the last one sent.
 *
 * That state is the game's own memory, sent as it is: both ends must be
 * the same build (net_layout says so in the first message, and a host
 * refuses a client that differs). Good for a first version on a local
 * network; a wider one will want its own format and to send each player
 * only what is near them.
 *
 * Not part of the rules (sim.c), which know nothing of sockets: it is
 * included after them, by the game (blocks.c) and by the server. */

#include <ctype.h>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET NetSocket;
#define NET_NO_SOCKET INVALID_SOCKET
#define net_close_socket closesocket
#else
#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
typedef int NetSocket;
#define NET_NO_SOCKET (-1)
#define net_close_socket close
#endif

#define NET_PORT 24910
#define NET_MAGIC 0x544e4c57u /* "WLNT" */
/* The protocol: the messages, how blocks are sent and what the numbers
 * mean. Two builds with the same one play together, even when their
 * states are laid out differently (schema.c); a new field, a struct that
 * grows, more of something do not change it. A message that changes, a
 * list whose numbers cross reordered, a field that means something else do. */
/* 6 was two at once (session A's state schema, session B's carved blocks): 7 is both. */
/* 9: every player goes as a small record (people) and the receiving one's
 * seat whole (you), instead of every seat whole (session A, the load test). */
/* 11: what a player is told about land, as words their screen finds
 * (SAY_LAND; land.c, session A). */
/* 12: the build mode's asks (SharedIo 1012 to 1019) go from a client to
 * its host, in MSG_INPUT (io_app; build.c, session A); and SharedIo grows
 * to 1152 bytes, the palette to 64 places (the integrating session). */
/* 15: ids of things go to 128 (save 38): a mod's item may have one an older
 * build refuses (the integrating session). */
#define NET_VERSION 15
#define NET_MAX_MESSAGE (4u << 20)
/* A host holds back a player's next state while more than this waits to go
 * to them (net_host_send): more than the chunks it keeps going to a player
 * (NET_NEAR_PENDING), so that they never hold back a state. It asks the
 * system to keep no more than NET_SEND_KEPT for each connection. */
#define NET_STATE_BACKLOG (512u << 10)
#define NET_SEND_KEPT (256 << 10)
/* A connection this far behind is dropped: 48 MB, less under a memory
 * ceiling (memory.c). */
static size_t net_max_pending = 48u << 20;

#include "texpacks.c" /* texture packs: the packs and the table that crosses (texpacks_draw.c shows it) */

enum {
    MSG_HELLO = 1, /* client: NetHello */
    MSG_INPUT,     /* client: the bytes of its SharedIo's io_app ranges that changed since its last (net_encode_delta) */
    MSG_WELCOME,   /* host: NetWelcome, then the chunks near the player and the state */
    MSG_REFUSED,   /* host: a NET_REFUSED_* reason (4 bytes) */
    MSG_CHUNK,     /* host: chunk i, j (two 16-bit numbers), then its blocks (net_encode_chunk) */
    MSG_EVENTS,    /* host: NetEvents */
    MSG_STATE,     /* host: the state's changed bytes (net_encode_delta) */
    MSG_CHALLENGE, /* host: this game has a password: NetChallenge, answered with MSG_PROOF */
    MSG_PROOF,     /* client: a number of its own (SECRET_NONCE bytes), then the proof (secret.c) */
    MSG_SAY,       /* client: NetSay, what its player wrote or marked */
    MSG_SAID,      /* host: NetSaid, what a player wrote or marked, for everyone */
    MSG_WORLD,     /* host: the player is in another place now (the other side, or back): how many chunks
                    * wide and, from protocol 13, how high and the sea's top (three 4-byte numbers), then every chunk, then a state */
    MSG_PING,      /* either end: when it was sent, by the sender's clock (8 bytes); answered with MSG_PONG */
    MSG_PONG,      /* either end: a MSG_PING's 8 bytes, as they came */
    MSG_AWAY,      /* host: it stands still for a while (minimized): 4 bytes, NET_AWAY_*; its next state says it is back */
    MSG_SCHEMA,    /* host: its state described (schema.c), before the welcome, to a client of another build */
    /* Texture packs (protocol 10 on, texpacks.c): only the one a player chose crosses, as names and pixels. */
    MSG_PACKS,        /* host: NetPacks, the world's texture packs (after the welcome, and again when the lock changes) */
    MSG_PACK_ASK,     /* client: NetPackAsk, the pack its player chose from that list, and how wide its pictures may be */
    MSG_PACK,         /* host: NetPackBegin, the pack this player is shown from now on; its pictures follow */
    MSG_PACK_TEXTURE, /* host: one of that pack's pictures: its name (NET_PACK_NAME bytes), then resolution^2 RGBA pixels */
    /* The world's mods (protocol 12 on, mods_net.c): what a client draws of them, as data. */
    MSG_MODS,      /* host: the mods' things, the palette and the recipes, after the welcome and before any chunk */
    MSG_MOD_LAYER, /* host: one of those things' pictures (a layer, 16 x 16 RGBA) */
    MSG_MOD_SOUND, /* host: one of the mods' sounds, decoded, under the name of the sound it stands for */
    /* The build mode's plans (protocol 13 on, drafts.c, plans.c): each player's notebook is their own, kept
     * where they play; a plan crosses as data, only when it is used, and the host checks it. */
    MSG_PLAN_USE,  /* client: a plan of its player's own notebook (plan_encode's bytes), as their copy to paste */
    MSG_PLAN_KEEP, /* host: the player's copy as a plan's bytes, for their own notebook (they said SAY_PLAN "s<name>") */
    MSG_PLACED,    /* host: NetPlaced, a plan put in the world near the player, then its bytes (none: taken away) */
    MSG_VOICE_SAY,  /* client: a VoiceSaid (voice.c), what its player said aloud: words and their tune, never sound */
    MSG_VOICE_SAID, /* host: NetVoiceSaid, another player's say, to whoever is near enough to hear it */
    MSG_PLAN_GIVE,  /* client: NetPlanGive (to whom), then a plan of its player's notebook, offered to that player */
};
enum { NET_REFUSED_VERSION = 1, NET_REFUSED_FULL, NET_REFUSED_HELLO, NET_REFUSED_BANNED, NET_REFUSED_KICKED, NET_REFUSED_PASSWORD, NET_REFUSED_CLOSED };
enum { NET_AWAY_PAUSED = 1 };
enum { NET_ENDED_NONE, NET_ENDED_CLOSED, NET_ENDED_LOST }; /* the host closed the game; it went without a word */

typedef struct {
    uint32_t magic, version, layout; /* magic and version first, as every protocol has had them */
    int32_t tips_seen; /* the tips this player has seen already */
    uint64_t id;
    char name[PLAYER_NAME];
    int32_t update;    /* the client's update (WARDLIGHT_UPDATE), for the host's log */
} NetHello;

/* A refusal for another version (protocol 6 on): why, and what the host is. */
typedef struct {
    uint32_t reason, update, protocol;
} NetRefusedVersion;

/* The protocol and the update this game says it is: its own, or, for
 * test.sh, what WARDLIGHT_TEST_PROTOCOL and WARDLIGHT_TEST_UPDATE claim. */
static uint32_t net_protocol(void) {
    const char* v = getenv("WARDLIGHT_TEST_PROTOCOL");
    return v && atoi(v) > 0 ? (uint32_t)atoi(v) : NET_VERSION;
}
static int net_update(void) {
    const char* v = getenv("WARDLIGHT_TEST_UPDATE");
    return v && atoi(v) > 0 ? atoi(v) : WARDLIGHT_UPDATE;
}

typedef struct {
    int32_t seat, chunks, seed, creative, state_size;
    int32_t height; /* protocol 13: the place's, in blocks (Dim.height) */
    int32_t sea;    /* protocol 13: its water's top (Dim.sea) */
} NetWelcome;
/* A place's height as a host may send it: whole sections, up to WY_MOST. */
static int net_height_fits(int32_t h) { return h >= SECTION && h <= WY_MOST && h % SECTION == 0; }

/* A world's texture packs, as a host lists them: how many (at most
 * MAX_TEXTURE_PACKS), the one every player is shown when the host locked
 * it (from 1; 0: each chooses), and for each its name, author, how many
 * pictures it has and how wide they are. Sent with only the packs there
 * are. */
typedef struct {
    char name[48], author[48];
    uint16_t textures, resolution;
} NetPackEntry;
typedef struct {
    uint8_t count, locked, reserved[2];
    NetPackEntry packs[MAX_TEXTURE_PACKS];
} NetPacks;
#define NET_PACKS_HEAD 4
/* A player's choice (-1: the game's own textures) and the widest picture
 * its screen shows (16, 32, 64 or 128: its graphics quality). */
typedef struct {
    int32_t pack, most;
} NetPackAsk;
/* The pack shown from now on (-1: the game's own textures), how many
 * pictures follow (none for the game's own) and how wide they are: the
 * pack's own, or smaller, no wider than the player asked for. */
typedef struct {
    int32_t pack, count, resolution;
} NetPackBegin;
#define NET_PACK_NAME 32 /* a picture's name before its pixels (PackTexture.name) */
_Static_assert(sizeof(NetPackEntry) == 100 && sizeof(NetPackAsk) == 8 && sizeof(NetPackBegin) == 12,
               "texture pack messages are laid out alike everywhere");

#include "secret.c"
#include "predict.c"

typedef struct {
    int32_t rounds;
    uint8_t salt[SECRET_SALT], nonce[SECRET_NONCE];
} NetChallenge;

/* What the rules asked to be heard or shown, for one player. */
enum { EVENT_SOUND = 1, EVENT_PLAYER, EVENT_HINT, EVENT_NOTE, EVENT_PUFF, EVENT_BREAK };
typedef struct {
    int32_t kind, a, b;
    float f[6];
} NetEvent;

/* ---- Sockets ------------------------------------------------------------ */

#ifdef _WIN32
#define NET_SHUT_WRITE SD_SEND
#else
#define NET_SHUT_WRITE SHUT_WR
#endif

static int net_ready;

static int net_init(void) {
    if (net_ready) return 1;
#ifdef _WIN32
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) return 0;
#else
    signal(SIGPIPE, SIG_IGN); /* a client that went away is an error on send, not the end of the program */
#endif
    net_ready = 1;
    return 1;
}

static void net_set_nonblocking(NetSocket s) {
#ifdef _WIN32
    u_long on = 1;
    ioctlsocket(s, FIONBIO, &on);
#else
    fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
#endif
    int one = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char*)&one, sizeof one);
}

static int net_would_block(void) {
#ifdef _WIN32
    int e = WSAGetLastError();
    return e == WSAEWOULDBLOCK || e == WSAEINPROGRESS;
#else
    return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR || errno == EINPROGRESS;
#endif
}

/* Waits up to ms for s to have something to read (or, with [writing], room
 * to write). */
static int net_wait(NetSocket s, int writing, int ms) {
#ifdef _WIN32
    fd_set set;
    FD_ZERO(&set);
    FD_SET(s, &set);
    struct timeval tv = {ms / 1000, (ms % 1000) * 1000};
    return select(0, writing ? NULL : &set, writing ? &set : NULL, NULL, &tv) > 0;
#else
    struct pollfd p = {s, (short)(writing ? POLLOUT : POLLIN), 0};
    return poll(&p, 1, ms) > 0;
#endif
}

/* ---- A connection: whole messages in and out ---------------------------- */

/* What went through the network since net_stats last read it. */
static struct {
    double bytes_in, bytes_out;
    int states;
    float lag; /* joined: in blocks, the prediction's worst error (predict.c); when not foretelling, how far the player shown trailed the host's */
} net_count;

typedef struct {
    uint8_t* data;
    size_t len, cap;
} NetBuf;

static int buf_put(NetBuf* b, const void* data, size_t n) {
    if (b->len + n > b->cap) {
        size_t cap = b->cap ? b->cap : 4096;
        while (cap < b->len + n) cap *= 2;
        uint8_t* grown = realloc(b->data, cap);
        if (!grown) return 0;
        b->data = grown;
        b->cap = cap;
    }
    if (n) memcpy(b->data + b->len, data, n);
    b->len += n;
    return 1;
}

typedef struct {
    NetSocket sock;
    int open;
    NetBuf in, out;
    size_t in_read, out_sent;
} NetConn;

static void conn_open(NetConn* c, NetSocket s) {
    memset(c, 0, sizeof *c);
    c->sock = s;
    c->open = 1;
    net_set_nonblocking(s);
}

static void conn_close(NetConn* c) {
    if (c->sock != NET_NO_SOCKET) net_close_socket(c->sock); /* also one already marked closed: its socket is still ours */
    free(c->in.data);
    free(c->out.data);
    memset(c, 0, sizeof *c);
    c->sock = NET_NO_SOCKET;
}

/* Queues a message: its length (type and payload), its type, its payload. */
static void conn_send(NetConn* c, int type, const void* payload, size_t n) {
    if (!c->open) return;
    uint32_t len = (uint32_t)(n + 1);
    uint8_t t = (uint8_t)type;
    if (!buf_put(&c->out, &len, sizeof len) || !buf_put(&c->out, &t, 1) || !buf_put(&c->out, payload, n)) c->open = 0;
}

/* Sends what is queued, as far as the socket takes it. A connection that
 * broke, or fell too far behind, is marked closed. */
static void conn_flush(NetConn* c) {
    while (c->open && c->out_sent < c->out.len) {
        size_t left = c->out.len - c->out_sent;
        int n = (int)send(c->sock, (const char*)c->out.data + c->out_sent, (int)(left > (1u << 20) ? (1u << 20) : left), 0);
        if (n > 0) {
            c->out_sent += (size_t)n;
            net_count.bytes_out += n;
        }
        else if (n < 0 && net_would_block()) break;
        else c->open = 0;
    }
    if (c->out_sent == c->out.len) c->out.len = c->out_sent = 0;
    else if (c->out_sent > (1u << 20)) { /* drop what went, so the buffer does not only grow */
        memmove(c->out.data, c->out.data + c->out_sent, c->out.len - c->out_sent);
        c->out.len -= c->out_sent;
        c->out_sent = 0;
    }
    if (c->out.len - c->out_sent > net_max_pending) c->open = 0;
}

/* Reads what has arrived. */
static void conn_fill(NetConn* c) {
    static uint8_t chunk[65536];
    while (c->open) {
        int n = (int)recv(c->sock, (char*)chunk, sizeof chunk, 0);
        if (n > 0) {
            net_count.bytes_in += n;
            if (!buf_put(&c->in, chunk, (size_t)n)) c->open = 0;
        } else if (n < 0 && net_would_block()) {
            break;
        } else {
            c->open = 0; /* closed by the other end, or broken */
        }
    }
}

/* The next whole message that has arrived: 1 with its type and payload
 * (which stays good until the next call), 0 when none is whole yet. A
 * message too long to be one of ours closes the connection. */
static int conn_next(NetConn* c, int* type, const uint8_t** payload, size_t* n) {
    size_t have = c->in.len - c->in_read;
    uint32_t len;
    if (have >= sizeof len) {
        memcpy(&len, c->in.data + c->in_read, sizeof len);
        if (len < 1 || len > NET_MAX_MESSAGE) {
            c->open = 0;
            return 0;
        }
        if (have >= sizeof len + len) {
            *type = c->in.data[c->in_read + sizeof len];
            *payload = c->in.data + c->in_read + sizeof len + 1;
            *n = len - 1;
            c->in_read += sizeof len + len;
            return 1;
        }
    }
    if (c->in_read) { /* nothing whole is left: make room at the front */
        memmove(c->in.data, c->in.data + c->in_read, have);
        c->in.len = have;
        c->in_read = 0;
    }
    return 0;
}

/* Once a second, asks the other end to answer, to time the way there and
 * back. Only for the stats: the rules never see it. */
static void net_ping(NetConn* c, double* at) {
    double now = now_ms();
    if (now - *at < 1000) return;
    *at = now;
    conn_send(c, MSG_PING, &now, sizeof now);
}

/* The time there and back that a MSG_PONG's payload tells, or the last one
 * when it makes no sense (an answer from before a clock change). */
static double net_pong(const uint8_t* payload, double last) {
    double sent;
    memcpy(&sent, payload, sizeof sent);
    double took = now_ms() - sent;
    return took >= 0 && took < 60000 ? took : last;
}

/* ---- Chunks on the wire ------------------------------------------------- */

#define CHUNK_ENCODED_MAX COLUMN_ENCODED_MAX

static long net_mended; /* numbers from the host brought back inside their limits so far: 0 with an honest host */

/* A chunk of the place the rules act in as bytes: its column as a save
 * keeps it (encode_column, world.c): the blocks run-length encoded, x
 * outermost, then y, then z, and then their forms if any is not a cube.
 * and their carvings if any block is carved. A column put away goes as it
 * waits, without coming into memory. Returns the size. */
static size_t net_encode_chunk(int ci, int cj, uint8_t* out) {
    size_t size = 0;
    if (slot_seen(this_dim, ci, cj)->journal) world_column(ci, cj); /* the blocks put while it waited (world.c, Journal) */
    const uint8_t* bytes = column_encoded_whole(this_dim, ci, cj, out, &size); /* its carvings as cubes: the client has no dictionary */
    if (bytes != out) memcpy(out, bytes, size);
    return size;
}

/* Puts an encoded chunk in the world. With [quietly] the cells are only
 * written (a world arriving whole: count_lamps and mark_all_dirty follow);
 * else each cell that differs is set as a player's change would be, so
 * light and the chunks' meshes follow. The blocks are taken as they come
 * (a mod's, which only the host knows, too). A form this game does not
 * know, or one on air, is mended to a whole cube (counted in net_mended):
 * an honest host never sends one. So is a carved block that is none of the
 * chunk's carvings; a carving is kept here as its cubes, which number it
 * has among this end's carvings being this end's own. Returns 0, changing
 * nothing, when the data is not a whole chunk. */
static int net_decode_chunk(int ci, int cj, const uint8_t* data, size_t n, int quietly) {
    static uint8_t cells[COLUMN_CELLS_MOST], forms[COLUMN_CELLS_MOST], had[CARVING_BYTES_MOST];
    static Column blocks, shapes;
    static CarvingsAll carvings_all;
    Carvings* carvings = &carvings_all.c;
    size_t at = 0, count = 0;
    int sections = 0;
    uint8_t marked[SECTIONS_MOST];
    carvings->count = carvings->used = 0;
    if (ci < 0 || cj < 0 || ci >= CHUNKS || cj >= CHUNKS) return 0;
    if (!column_head(data, n, &at, &count, &sections, marked) || sections * SECTION != WY) return 0;
    long used = decode_runs(data + at, n - at, cells, count, 0); /* a block this build does not know (a newer host's): stone, as saves do */
    if (used < 0) return 0;
    at += (size_t)used;
    memset(forms, 0, count);
    if (at < n) { /* the forms after them, taken as they come, then mended */
        long more = count ? decode_runs(data + at, n - at, forms, count, 2) : -1;
        if (more <= 0) return 0;
        at += (size_t)more;
        if (at < n && !decode_carvings(data + at, n - at, carvings)) return 0; /* the carvings after them */
        long mended = 0;
        for (size_t k = 0; k < count; k++)
            if (forms[k] && (!form_kept(forms[k]) || cells[k] == AIR || (form_carved(forms[k]) && CARVING_OF(forms[k]) >= carvings->count))) {
                forms[k] = 0;
                mended++;
            }
        net_mended += mended;
    }
    if (!column_take(&blocks, cells, sections, marked, data[0] != 0) || !column_take(&shapes, forms, sections, marked, data[0] != 0)) return 0;
    for (int x = ci * CHUNK; x < (ci + 1) * CHUNK; x++)
        for (int y = 0; y < WY; y++)
            for (int z = cj * CHUNK; z < (cj + 1) * CHUNK; z++) {
                int block = column_get(&blocks, x % CHUNK, y, z % CHUNK), form = column_get(&shapes, x % CHUNK, y, z % CHUNK);
                int carved = form_carved(form), res = 0, want = carved ? carvings->res[CARVING_OF(form)] : 0;
                const uint8_t* cubes = carved ? carvings->bits + carvings->at[CARVING_OF(form)] : NULL;
                #define SAME_CARVING (carving_at(x, y, z, &res, had) && res == want && memcmp(had, cubes, carving_size(res)) == 0)
                if (quietly) {
                    world_put(x, y, z, block);
                    if (carved) {
                        if (!SAME_CARVING) carving_put(x, y, z, want, cubes);
                    } else {
                        form_put(x, y, z, form);
                    }
                    continue;
                }
                structure_open++; /* the host's blocks, as they are there: a laboratory's lights too */
                if (block_at(x, y, z) != block) set_block(x, y, z, block);
                if (carved) {
                    if (!SAME_CARVING) carve_block(x, y, z, want, cubes);
                } else if (form_at(x, y, z) != form) {
                    set_form(x, y, z, form);
                }
                #undef SAME_CARVING
                structure_open--;
            }
    return 1;
}

/* A number for the world's blocks: two ends that print the same one hold
 * the same world. */
/* The forms of column ci, cj into the sum h: only those that are not 0,
 * each with where it is, so that a world of whole cubes sums as before
 * forms. A carved block sums as its cubes: which number its carving has
 * is each end's own. */
static uint32_t sum_forms(uint32_t h, int ci, int cj) {
    static uint8_t forms[COLUMN_CELLS_MOST];
    const Column* peeked = forms_peek(this_dim, ci, cj);
    if (!peeked) return h;
    int carved = forms_carved(peeked);
    size_t count = (size_t)peeked->sections * SECTION * CHUNK * CHUNK;
    column_flat(peeked, forms); /* carvings_peek may read the column again */
    const Carvings* cv = carved ? carvings_peek(this_dim, ci, cj) : NULL;
    for (size_t k = 0; k < count; k++) {
        if (!forms[k]) continue;
        if (!form_carved(forms[k])) {
            h = (h ^ (uint32_t)(k << 8 | forms[k])) * 16777619u;
            continue;
        }
        h = (h ^ (uint32_t)(k << 8 | FORM_CARVED)) * 16777619u;
        if (!cv || CARVING_OF(forms[k]) >= cv->count) continue;
        const uint8_t* cubes = cv->bits + cv->at[CARVING_OF(forms[k])];
        h = (h ^ cv->res[CARVING_OF(forms[k])]) * 16777619u;
        for (size_t b = 0; b < carving_size(cv->res[CARVING_OF(forms[k])]); b++) h = (h ^ cubes[b]) * 16777619u;
    }
    return h;
}

static uint32_t net_world_sum(void) {
    uint32_t h = 2166136261u;
    /* A strip of columns at a time, as they are: those put away or never
     * made are only looked at (column_peek), not brought into memory. */
    static Column looked[MAX_CHUNKS];
    for (int ci = 0; ci < CHUNKS; ci++) {
        const Column* strip[MAX_CHUNKS];
        for (int cj = 0; cj < CHUNKS; cj++) {
            strip[cj] = slot_seen(this_dim, ci, cj)->column;
            if (strip[cj]) continue;
            if (!column_copy(&looked[cj], column_peek(this_dim, ci, cj))) return 0;
            strip[cj] = &looked[cj];
        }
        for (int x = 0; x < CHUNK; x++)
            for (int y = 0; y < WY; y++)
                for (int cj = 0; cj < CHUNKS; cj++)
                    for (int z = 0; z < CHUNK; z++) h = (h ^ (uint32_t)column_get(strip[cj], x, y, z)) * 16777619u;
        for (int cj = 0; cj < CHUNKS; cj++) h = sum_forms(h, ci, cj);
    }
    for (int cj = 0; cj < MAX_CHUNKS; cj++) column_reset(&looked[cj], 0, AIR);
    return h;
}

/* The same for the chunks marked 1 in has alone, with how many they are
 * in *count: a player holds only the chunks near where they have been, and
 * this is what that player and the host must agree on. */
static uint32_t net_chunks_sum(uint8_t has[MAX_CHUNKS][MAX_CHUNKS], int* count) {
    uint32_t h = 2166136261u;
    *count = 0;
    for (int ci = 0; ci < CHUNKS; ci++)
        for (int cj = 0; cj < CHUNKS; cj++) {
            if (has[ci][cj] != 1) continue;
            static uint8_t cells[COLUMN_CELLS_MOST];
            const Column* c = column_peek(this_dim, ci, cj);
            size_t many = (size_t)c->sections * SECTION * CHUNK * CHUNK;
            column_flat(c, cells);
            h = (h ^ (uint32_t)(ci * MAX_CHUNKS + cj)) * 16777619u;
            for (size_t k = 0; k < many; k++) h = (h ^ cells[k]) * 16777619u;
            h = sum_forms(h, ci, cj);
            (*count)++;
        }
    return h;
}

/* How many blocks of the place the rules act in are not whole cubes
 * turned the usual way, in the chunks marked 1 in has (NULL: all of them). */
static int net_forms_count(uint8_t has[MAX_CHUNKS][MAX_CHUNKS]) {
    int n = 0;
    for (int ci = 0; ci < CHUNKS; ci++)
        for (int cj = 0; cj < CHUNKS; cj++) {
            if (has && has[ci][cj] != 1) continue;
            const Column* forms = forms_peek(this_dim, ci, cj);
            for (int x = 0; forms && x < CHUNK; x++)
                for (int y = 0; y < forms->sections * SECTION; y++)
                    for (int z = 0; z < CHUNK; z++) n += column_get(forms, x, y, z) != 0;
        }
    return n;
}

/* A player is sent the chunks within this many blocks of where they
 * stand, [view] being how far their screen shows (0: as far as a screen
 * shows unless told otherwise): what is drawn, one chunk more that is
 * meshed ahead, and the chunks around those, which a mesh looks into. */
#define NET_NEAR_MARGIN (2.5f * CHUNK)
static float net_reach(int view) { return (view <= 0 ? 72.0f : view < 32 ? 32.0f : view > 160 ? 160.0f : (float)view) + NET_NEAR_MARGIN; }

/* How far chunk ci, cj is from x, z, as near as any of it comes (about). */
static float net_chunk_far(int ci, int cj, float x, float z) {
    float cx = ci * CHUNK + CHUNK / 2.0f - x, cz = cj * CHUNK + CHUNK / 2.0f - z;
    return sqrtf(cx * cx + cz * cz) - CHUNK * 0.71f;
}

/* ---- The state on the wire ---------------------------------------------- */

/* Whether 64 bytes at a and b are the same: eight words, with no call
 * (memcmp's, for so few, cost more than the comparing). */
static inline int net_same64(const uint8_t* a, const uint8_t* b) {
    uint64_t x = 0;
    for (int k = 0; k < 64; k += 8) {
        uint64_t p, q;
        memcpy(&p, a + k, 8);
        memcpy(&q, b + k, 8);
        x |= p ^ q;
    }
    return x == 0;
}

/* The state in blocks of NET_BLOCK bytes, for what may have changed. */
#define NET_BLOCK 64
static size_t net_blocks(size_t n) { return (n + NET_BLOCK - 1) / NET_BLOCK; }

/* The bytes of now that differ from before, as runs: (same, different)
 * 16-bit counts, then the different bytes as they are now. before becomes
 * now. out must hold n + n / 16384 + 16 bytes. Returns the size.
 * maybe, if not NULL, has a byte for each NET_BLOCK of the state: 0 where
 * the caller knows before and now are the same there. Those are counted
 * as the same without being read; the runs come out as without it. */
static size_t net_encode_delta_known(uint8_t* before, const uint8_t* now, size_t n, uint8_t* out, const uint8_t* maybe) {
    size_t size = 0, i = 0, blocks = net_blocks(n);
    while (i < n) {
        size_t same = 0, diff = 0;
        /* Many bytes at a time while they are all the same (most of a
         * state is): blocks known to be, as far as the next that may not
         * be, unread; else 64 at a time. Then eight, then one: the runs
         * come out as before. */
        while (i + same < n && same < 65535) {
            size_t at = i + same;
            if (maybe && !maybe[at / NET_BLOCK]) {
                size_t e = at / NET_BLOCK + 1;
                while (e < blocks && !maybe[e]) e++;
                size_t more = (e * NET_BLOCK < n ? e * NET_BLOCK : n) - at;
                same += same + more > 65535 ? 65535 - same : more;
            } else if (at + 64 <= n && same + 64 <= 65535 && net_same64(before + at, now + at))
                same += 64;
            else
                break;
        }
        while (i + same + 8 <= n && same + 8 <= 65535) {
            uint64_t a, b;
            memcpy(&a, before + i + same, 8);
            memcpy(&b, now + i + same, 8);
            if (a != b) break;
            same += 8;
        }
        while (i + same < n && same < 65535 && before[i + same] == now[i + same]) same++;
        i += same;
        /* A short stretch of equal bytes inside a changed one costs less sent than a new run. */
        while (i + diff < n && diff < 65535) {
            if (before[i + diff] != now[i + diff]) { diff++; continue; }
            size_t gap = 0;
            while (gap < 6 && i + diff + gap < n && before[i + diff + gap] == now[i + diff + gap]) gap++;
            if (gap >= 6 || i + diff + gap >= n || diff + gap > 65535) break;
            diff += gap;
        }
        uint16_t head[2] = {(uint16_t)same, (uint16_t)diff};
        memcpy(out + size, head, sizeof head);
        size += sizeof head;
        memcpy(out + size, now + i, diff);
        memcpy(before + i, now + i, diff);
        size += diff;
        i += diff;
    }
    return size;
}

static size_t net_encode_delta(uint8_t* before, const uint8_t* now, size_t n, uint8_t* out) {
    return net_encode_delta_known(before, now, n, out, NULL);
}

/* Brings state (n bytes) up to date with an encoded delta. Returns 0 when
 * the delta does not fit the state (then state may be half changed: the
 * connection is of no more use). */
static int net_decode_delta(uint8_t* state, size_t n, const uint8_t* delta, size_t size) {
    size_t i = 0, at = 0;
    while (at < size) {
        uint16_t head[2];
        if (size - at < sizeof head) return 0;
        memcpy(head, delta + at, sizeof head);
        at += sizeof head;
        if ((size_t)head[0] + head[1] > n - i || head[1] > size - at) return 0;
        i += head[0];
        memcpy(state + i, delta + at, head[1]);
        i += head[1];
        at += head[1];
    }
    return i == n;
}

/* What a client is not shown because it is far from its player (or in
 * another place): the host sets these in the state it sends each client
 * (host_hide_far); its own stay 0. A creature, a drop or a pickup far off
 * is sent as none at all; a player or a survivor far off keeps the bytes
 * the client last had, and is marked here so that it is not drawn. */
typedef struct {
    uint8_t seats[MAX_PLAYERS];
    uint8_t survivors[MAX_SURVIVORS];
} NetHidden;
static NetHidden net_hidden;

/* What a client is sent of every player: what its screen shows of them
 * (who, where, which group, their body), in one small record each; and of
 * its own player the whole seat (net_you). A seat is about a kilobyte,
 * mostly timers that are no one else's: with hundreds of players, sending
 * every seat whole to everyone was most of the server's work. The host
 * makes these before sending (net_people_make); a client spreads them
 * back into its seats (net_people_take). */
typedef struct {
    int used, dim, group, group_ask, group_stays;
    uint64_t id;
    char name[PLAYER_NAME];
    Player body;
} SeatShown;
static SeatShown net_people[MAX_PLAYERS];
static Seat net_you;

/* What the state is made of: pieces of the game's memory, in this order,
 * then the receiving player's SharedIo. Everything that draws or sounds on
 * a client comes from here or from the chunks. */
struct NetStruct;
typedef struct {
    void* at;      /* where it is; for what each dimension has of its own, the world's */
    size_t size;
    ptrdiff_t step; /* bytes from one dimension's to the next's (0: there is one for all) */
    /* What it is (schema.c), for a client of another build: its name, and
     * either the kind of number it holds (st NULL) or the struct it is
     * made of, from byte base of the first one. */
    const char* name;
    const struct NetStruct* st;
    size_t base;
    uint8_t type;
} NetPiece;
#define NET_PIECES (80 + 2 * MAX_PLAYERS) /* 96 with 8 seats */
static NetPiece net_pieces[NET_PIECES];
static int net_piece_count;
static size_t net_state_size; /* with the SharedIo at the end */
/* Where net_people is in a gathered state: what net_piece_in would find,
 * without looking through every piece for each player (-1: not in it). */
static long net_people_in = -1;

static void net_piece(void* at, size_t size, const char* name, const struct NetStruct* st, size_t base, int type) {
    if (net_piece_count >= NET_PIECES) return;
    if (here_i == 0) net_pieces[net_piece_count] = (NetPiece){at, size, 0, name, st, base, (uint8_t)type};
    else net_pieces[net_piece_count].step = (char*)at - (char*)net_pieces[net_piece_count].at;
    net_piece_count++;
}

/* Where piece i is for the dimension the rules are acting in: a host
 * sends each player what is in the place they are in. */
static void* net_piece_at(int i) { return (char*)net_pieces[i].at + net_pieces[i].step * here_i; }

#include "schema.c" /* the pieces described, for a client of another build */

/* The pieces are listed twice, for the world and for the next dimension:
 * what each dimension has of its own (creatures, notes, chests: the names
 * below reach them through here_i) is found by its place moving between
 * the two. */
static void net_pieces_list(Game* gm);
static void net_pieces_init(Game* gm) {
    int was = here_i;
    for (here_i = 0; here_i < 2; here_i++) {
        net_piece_count = 0;
        net_pieces_list(gm);
    }
    here_i = was;
    if (getenv("WARDLIGHT_TEST_LAYOUT")) /* test.sh: a host laid out as another build might be (its pieces the other way round) */
        for (int i = 0, j = net_piece_count - 1; i < j; i++, j--) {
            NetPiece t = net_pieces[i];
            net_pieces[i] = net_pieces[j];
            net_pieces[j] = t;
        }
    net_state_size = IO_SIZE;
    net_people_in = -1;
    for (int i = 0; i < net_piece_count; i++) {
        if (net_pieces[i].at == (void*)net_people) net_people_in = (long)(net_state_size - IO_SIZE); /* one for every place: no step */
        net_state_size += net_pieces[i].size;
    }
}

static void net_pieces_list(Game* gm) {
    /* Numbers, or arrays of them: their kind is their own. */
#define PIECE(x) net_piece(&(x), sizeof(x), #x, NULL, 0, NT_OF(x))
    /* Structs, or arrays of them. */
#define PIECE_OF(x, s) net_piece(&(x), sizeof(x), #x, &net_structs[s], 0, 0)
    net_piece(gm, sizeof *gm, "game", &net_structs[NS_GAME], 0, 0);
    net_piece(net_people, sizeof net_people, "people", &net_structs[NS_SHOWN], 0, 0);
    /* The player's own seat, without its io (a pointer that means nothing elsewhere). */
    net_piece(&net_you.id, sizeof(Seat) - offsetof(Seat, id), "you", &net_structs[NS_SEAT], offsetof(Seat, id), 0);
    PIECE(day_time); PIECE(time_lock); PIECE(day_count);
    PIECE(play_seconds); PIECE(done_seconds); PIECE(goal_flags);
    PIECE(lit_at); PIECE(helped); PIECE(caio_found_at); net_piece(&fire_made, sizeof fire_made, "fire_made", NULL, 0, NT_OF(fire_made[0])); /* [beacon][3] */
    PIECE(tools_taken); PIECE(daily_day); PIECE(daily_taken);
    PIECE_OF(drops, NS_DROP);
    PIECE_OF(chests, NS_CHEST);
    PIECE(beacon_x); PIECE(beacon_y); PIECE(beacon_z);
    PIECE(rift_x); PIECE(rift_y); PIECE(rift_z);
    PIECE(portal_x); PIECE(portal_y); PIECE(portal_z); PIECE(portal_yaw); PIECE(portal_here);
    PIECE(note_x); PIECE(note_y); PIECE(note_z); PIECE(note_yaw); PIECE(note_here);
    PIECE_OF(pickups, NS_PICKUP); PIECE(pickup_count); PIECE(pickups_day);
    PIECE_OF(creatures, NS_CREATURE); PIECE(creature_count); PIECE_OF(night, NS_CREATURE); PIECE(night_limit);
    PIECE_OF(survivors, NS_SURVIVOR); PIECE(survivor_count); PIECE(reunion_step);
    PIECE(fire_x); PIECE(fire_y); PIECE(fire_z);
    PIECE(this_dim->kind); PIECE(exit_x); PIECE(exit_y); PIECE(exit_z);
    PIECE(hide_x); PIECE(hide_y); PIECE(hide_z); PIECE(hide_here);
    PIECE_OF(lab, NS_LAB); PIECE(station_x); PIECE(station_y); PIECE(station_z);
    PIECE_OF(ante, NS_ANTE); PIECE_OF(portals, NS_PORTAL);
    PIECE(haven_x); PIECE(haven_y); PIECE(haven_z);
    PIECE(beacon_level); PIECE(beacon_grew_at);
    PIECE(lamppost_here); PIECE(lamppost_x); PIECE(lamppost_y); PIECE(lamppost_z); PIECE(lamppost_level); PIECE(lamppost_grew_at);
    PIECE_OF(net_hidden, NS_HIDDEN);
#undef PIECE
#undef PIECE_OF
}

/* A number that differs between builds whose state would not fit each other. */
static uint32_t net_layout(void) {
    uint32_t h = 2166136261u;
    const uint32_t parts[] = {NET_VERSION, SAVE_VERSION, (uint32_t)net_state_size, (uint32_t)net_piece_count, sizeof(Seat),
                              sizeof(Creature), sizeof(Survivor), sizeof(Game), MAX_PLAYERS, THING_TYPES, BLOCK_TYPES};
    for (size_t i = 0; i < sizeof parts / sizeof parts[0]; i++) h = (h ^ parts[i]) * 16777619u;
    for (int i = 0; i < net_piece_count; i++) h = (h ^ (uint32_t)net_pieces[i].size) * 16777619u;
    return h;
}

/* The host: what every player is to the others (net_people), once a step
 * before the states are gathered. */
static void net_people_make(void) {
    for (int i = 0; i < MAX_PLAYERS; i++) {
        const Seat* s = &seats[i];
        SeatShown* p = &net_people[i];
        p->used = s->used;
        p->dim = s->dim;
        p->group = s->group;
        p->group_ask = s->group_ask;
        p->group_stays = s->group_stays;
        p->id = s->id;
        memcpy(p->name, s->name, sizeof p->name);
        p->body = s->body;
    }
}

/* The host: the seat of the player a state is gathered for (net_you). */
static void net_you_are(const Seat* s) { memcpy(&net_you, s, sizeof net_you); }

/* A client: the players as the state just taken says, into the seats; its
 * own, seat you, whole from net_you. */
static void net_people_take(int you) {
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Seat* s = &seats[i];
        const SeatShown* p = &net_people[i];
        if (i == you) {
            memcpy((uint8_t*)s + offsetof(Seat, id), (const uint8_t*)&net_you + offsetof(Seat, id), sizeof(Seat) - offsetof(Seat, id));
            continue;
        }
        s->used = p->used;
        s->dim = p->dim;
        s->group = p->group;
        s->group_ask = p->group_ask;
        s->group_stays = p->group_stays;
        s->id = p->id;
        memcpy(s->name, p->name, sizeof s->name);
        s->body = p->body;
    }
}

/* The game's memory as one block of bytes (out holds net_state_size), with
 * io at the end. */
static void net_gather(uint8_t* out, const SharedIo* io) {
    size_t at = 0;
    for (int i = 0; i < net_piece_count; i++) {
        memcpy(out + at, net_piece_at(i), net_pieces[i].size);
        at += net_pieces[i].size;
    }
    memcpy(out + at, io, IO_SIZE);
}

/* ---- Whose bytes of SharedIo are whose ---------------------------------- */

typedef struct {
    size_t from, to;
} IoRange;
#define IO_AT(field) offsetof(SharedIo, field)
/* Written by the app: what a client sends and a host takes. */
static const IoRange io_app[] = {
    {IO_AT(move_x), IO_AT(ready)},          {IO_AT(paused), IO_AT(beacons)},      {IO_AT(brightness_percent), IO_AT(talks)},
    {IO_AT(deals), IO_AT(bags)},            {IO_AT(chest_moves), IO_AT(base_counts)},
    {IO_AT(drop_on_break), IO_AT(tips_seen)}, {IO_AT(auto_jump), IO_AT(bag_shown)},
    {IO_AT(group_asks), IO_AT(move_acked)}, /* the group's asks, and move_seq */
    {IO_AT(cut_asks), IO_AT(cuts)},         /* the saw's ask (cuts is the host's answer) */
    {IO_AT(portal_ask), IO_AT(portal_opens)}, /* a portal's setting asked for (portals.c) */
    {IO_AT(build_asks), IO_AT(worst_frame_ms)}, /* the build mode's buttons, tool, pinch and finger (build.c) */
    {IO_AT(voice_intent), IO_AT(voice_word)}, /* what the player said aloud, as an intention (voice.c) */
};
/* Each end's own: how its screen and its sound are doing. */
static const IoRange io_local[] = {
    {0, IO_AT(move_x)}, {IO_AT(ready), IO_AT(clock_minutes)}, {IO_AT(finished), IO_AT(counts)},
    {IO_AT(voice_plays), IO_AT(drop_on_break)}, {IO_AT(host_word), IO_AT(cut_asks)}, {IO_AT(graphics_quality), IO_AT(lab_flags)},
    {IO_AT(lang_chosen), IO_AT(portal_ask)}, {IO_AT(net_role), IO_AT(build_asks)}, {IO_AT(worst_frame_ms), IO_AT(all_counts_more)}, {IO_AT(rec_rules), IO_AT(voice_intent)}, {IO_AT(reserved_more), IO_SIZE},
};

static int io_in(const IoRange* ranges, size_t count, size_t at) {
    for (size_t i = 0; i < count; i++)
        if (at >= ranges[i].from && at < ranges[i].to) return 1;
    return 0;
}

static float net_finite(float v, float lo, float hi) { return v >= lo && v <= hi ? v : 0; /* NaN fails both */ }

/* A host takes from a client's SharedIo what the app writes, and nothing
 * the rules could trip over: numbers that are not numbers become 0. */
/* The bytes of SharedIo a client sends (io_app), one after the other. */
static size_t io_app_bytes(void) {
    size_t n = 0;
    for (size_t r = 0; r < sizeof io_app / sizeof io_app[0]; r++) n += io_app[r].to - io_app[r].from;
    return n;
}
static void io_app_pack(const SharedIo* io, uint8_t* out) {
    for (size_t r = 0, at = 0; r < sizeof io_app / sizeof io_app[0]; at += io_app[r].to - io_app[r].from, r++)
        memcpy(out + at, (const uint8_t*)io + io_app[r].from, io_app[r].to - io_app[r].from);
}
static void io_app_unpack(SharedIo* io, const uint8_t* in) {
    for (size_t r = 0, at = 0; r < sizeof io_app / sizeof io_app[0]; at += io_app[r].to - io_app[r].from, r++)
        memcpy((uint8_t*)io + io_app[r].from, in + at, io_app[r].to - io_app[r].from);
}

static void net_take_input(SharedIo* io, const SharedIo* from) {
    const uint8_t* src = (const uint8_t*)from;
    uint8_t* dst = (uint8_t*)io;
    for (size_t r = 0; r < sizeof io_app / sizeof io_app[0]; r++)
        memcpy(dst + io_app[r].from, src + io_app[r].from, io_app[r].to - io_app[r].from);
    io->move_x = net_finite(io->move_x, -1, 1);
    io->move_y = net_finite(io->move_y, -1, 1);
    io->look_yaw = net_finite(io->look_yaw, -1e6f, 1e6f);
    io->look_pitch = net_finite(io->look_pitch, -1e6f, 1e6f);
    io->look_rate_yaw = net_finite(io->look_rate_yaw, -20, 20);
    io->look_rate_pitch = net_finite(io->look_rate_pitch, -20, 20);
    io->quit = 0; /* leaving is closing the connection */
    if (io->cut_shape < SHAPE_HALF || io->cut_shape >= SHAPES_KNOWN) io->cut_shape = SHAPE_HALF; /* a shape the saw makes */
}

/* A client takes from the host's copy of its SharedIo what the rules write. */
static void net_take_output(SharedIo* io, const uint8_t* from) {
    uint8_t* dst = (uint8_t*)io;
    for (size_t at = 0; at < IO_SIZE; at++)
        if (!io_in(io_app, sizeof io_app / sizeof io_app[0], at) && !io_in(io_local, sizeof io_local / sizeof io_local[0], at))
            dst[at] = from[at];
}

/* ---- Words and markers -------------------------------------------------- */

/* Players write to each other and leave quick markers in the world: here,
 * danger, come. Only text and numbers cross the network, never a file: a
 * line is at most CHAT_TEXT - 1 bytes of printable UTF-8, and a host takes
 * a few a second from each player and drops the rest. */
#define CHAT_TEXT 121   /* the bytes of a line, with its ending zero */
#define CHAT_LINES 6    /* shown at once */
#define CHAT_SECONDS 12.0f
#define MARK_SECONDS 10.0f
#define CHAT_BURST 4    /* lines a player may send at once... */
#define CHAT_PER_SECOND 1.0 /* ...and how fast they earn another */
/* SAY_PORTAL_NAME: the player names their open portal (portals.c); told to
 * nobody. SAY_LAND: the server tells one player about land (land.c): x is
 * what (LAND_SAID_*), y a number, name and text two names; their screen
 * puts it in words. SAY_PLAN: the player tells their notebook what to do
 * (build_notebook_said, drafts.c); told to nobody. */
enum { SAY_TEXT, SAY_HERE, SAY_DANGER, SAY_COME, SAY_PORTAL_NAME, SAY_LAND, SAY_PLAN, SAY_KINDS };

typedef struct {
    int32_t kind; /* SAY_* */
    char text[CHAT_TEXT];
} NetSay;

typedef struct {
    int32_t seat, kind; /* who (-1: the server itself), SAY_* */
    float x, y, z;      /* a marker's place */
    char name[PLAYER_NAME];
    char text[CHAT_TEXT];
} NetSaid;

/* What was said lately, newest last, and each player's marker. */
static struct {
    NetSaid said;
    float age; /* seconds since it came */
} chat_log[CHAT_LINES];
static int chat_count;
static struct {
    int kind; /* SAY_HERE and on; 0: none */
    float x, y, z, left;
    char name[PLAYER_NAME];
} chat_marks[MAX_PLAYERS];

/* Makes text a line that can be shown: whole UTF-8 letters only, nothing
 * that is not printable, no spaces at the ends, at most size - 1 bytes.
 * In place; returns its length. */
static size_t chat_clean(char* text, size_t size) {
    size_t out = 0, i = 0;
    text[size - 1] = 0;
    while (text[i]) {
        unsigned char c = (unsigned char)text[i];
        size_t n = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 0;
        int whole = n > 0;
        for (size_t k = 1; k < n && whole; k++) whole = ((unsigned char)text[i + k] & 0xC0) == 0x80; /* stops at the ending zero */
        if (!whole) { i++; continue; }
        uint32_t code = n == 1 ? c : c & (0xFF >> (n + 1));
        for (size_t k = 1; k < n; k++) code = code << 6 | ((unsigned char)text[i + k] & 0x3F);
        static const uint32_t least[5] = {0, 0, 0x80, 0x800, 0x10000};
        int shown = code >= 32 && code != 127 && !(code >= 0x80 && code < 0xA0) && code >= least[n] && code <= 0x10FFFF &&
                    !(code >= 0xD800 && code <= 0xDFFF) && !(code >= 0x202A && code <= 0x202E) && !(code >= 0x2066 && code <= 0x2069);
        if (shown && !(out == 0 && code == ' ')) {
            memmove(text + out, text + i, n);
            out += n;
        }
        i += n;
    }
    while (out > 0 && text[out - 1] == ' ') out--;
    text[out] = 0;
    return out;
}

/* Takes in what a player said or marked: the log, and their marker. */
static void chat_take(const NetSaid* said) {
    if (said->kind == SAY_TEXT || said->kind == SAY_LAND) {
        if (chat_count == CHAT_LINES) memmove(&chat_log[0], &chat_log[1], sizeof chat_log[0] * (size_t)--chat_count);
        chat_log[chat_count].said = *said;
        chat_log[chat_count++].age = 0;
    } else if (said->seat >= 0 && said->seat < MAX_PLAYERS) {
        chat_marks[said->seat].kind = said->kind;
        chat_marks[said->seat].x = said->x;
        chat_marks[said->seat].y = said->y;
        chat_marks[said->seat].z = said->z;
        chat_marks[said->seat].left = MARK_SECONDS;
        memcpy(chat_marks[said->seat].name, said->name, PLAYER_NAME);
    }
}

/* Time passes for what is shown: old lines go, markers fade. */
static void chat_tick(float dt) {
    int kept = 0;
    for (int i = 0; i < chat_count; i++) {
        chat_log[i].age += dt;
        if (chat_log[i].age < CHAT_SECONDS) chat_log[kept++] = chat_log[i];
    }
    chat_count = kept;
    for (int i = 0; i < MAX_PLAYERS; i++)
        if (chat_marks[i].kind && (chat_marks[i].left -= dt) <= 0) chat_marks[i].kind = 0;
}

static void chat_reset(void) {
    chat_count = 0;
    memset(chat_marks, 0, sizeof chat_marks);
}

/* Whether what a host says a player said can be shown as it is, once its
 * words are cleaned: the host may be anyone (see "What a client lets in"). */
static int net_said_fits(NetSaid* said) {
    if (said->seat < -1 || said->seat >= MAX_PLAYERS || said->kind < 0 || said->kind >= SAY_KINDS) return 0;
    if (!(said->x >= -8192.0f && said->x <= 8192.0f && said->y >= -8192.0f && said->y <= 8192.0f && said->z >= -8192.0f && said->z <= 8192.0f))
        return 0;
    chat_clean(said->name, sizeof said->name);
    size_t n = chat_clean(said->text, sizeof said->text);
    if (said->kind == SAY_LAND) /* a land notice: one of the words the screen has, and a number it can show */
        return said->seat == -1 && said->x == floorf(said->x) && said->x >= 0 && said->x < LAND_SAIDS && said->y == floorf(said->y) &&
               said->y >= -1e6f && said->y <= 1e6f;
    return said->kind != SAY_TEXT || n > 0;
}

#include "lan.c"
/* Ogg Vorbis decoding, for the sound files (audio.c) and for the mods'
 * sounds a host sends (mods_net.c):
 * stb_vorbis 1.22 by Sean Barrett, MIT or public domain (third_party/). */
#define STB_VORBIS_NO_PUSHDATA_API
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-value"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#ifndef __clang__
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
#ifdef _WIN32
#undef __STDC_WANT_SECURE_LIB__ /* its fopen, then: the one that takes any letter in a path (win_paths.h) */
#endif
#include "third_party/stb_vorbis.c"
#pragma GCC diagnostic pop
/* stb_vorbis leaves these defined, and Lua names parameters L. */
#undef L
#undef C
#undef R
#include "mods_net.c" /* the world's mods, as a table a client draws and sounds from */

/* ---- Invite codes ------------------------------------------------------- */

/* A host's address and port as twelve letters and digits, easier to say and
 * type than the numbers: XXXX-XXXX-XXXX. Sixty bits, five to a symbol: four
 * of zeros (a later kind of code can say so there), the four numbers of the
 * address, the port, and a check that catches a mistyped symbol. The
 * symbols leave out I, L, O and U; read back, O counts as 0 and I and L as
 * 1. The app makes and reads the same codes (BlocksNetwork.kt). A code only
 * names an address: whoever has it still has to be able to reach it. */
#define NET_INVITE 15 /* the bytes of a code, with its dashes and the ending zero */
static const char invite_symbols[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";

static uint8_t invite_check(const uint8_t* b) {
    uint32_t h = 2166136261u;
    for (int i = 0; i < 6; i++) h = (h ^ b[i]) * 16777619u;
    return (uint8_t)(h ^ h >> 8 ^ h >> 16 ^ h >> 24);
}

/* The code for address ("a.b.c.d") and port. Returns 0 when address is not
 * four numbers or the port is none. */
static int net_invite_make(const char* address, int port, char out[NET_INVITE]) {
    unsigned a[4];
    char rest;
    if (sscanf(address, "%3u.%3u.%3u.%3u%c", &a[0], &a[1], &a[2], &a[3], &rest) != 4) return 0;
    if (a[0] > 255 || a[1] > 255 || a[2] > 255 || a[3] > 255 || port < 1 || port > 65535) return 0;
    uint8_t b[6] = {(uint8_t)a[0], (uint8_t)a[1], (uint8_t)a[2], (uint8_t)a[3], (uint8_t)(port >> 8), (uint8_t)port};
    uint64_t bits = 0;
    for (int i = 0; i < 6; i++) bits = bits << 8 | b[i];
    bits = bits << 8 | invite_check(b);
    int at = 0;
    for (int i = 0; i < 12; i++) {
        if (i && i % 4 == 0) out[at++] = '-';
        out[at++] = invite_symbols[bits >> (55 - 5 * i) & 31];
    }
    out[at] = 0;
    return 1;
}

/* Reads a code, however it was typed (small letters, spaces, no dashes),
 * into address as "a.b.c.d:port". Returns 0 when text is not a code. */
static int net_invite_read(const char* text, char* address, size_t size) {
    uint64_t bits = 0;
    int count = 0;
    for (const char* c = text; *c; c++) {
        char ch = *c >= 'a' && *c <= 'z' ? (char)(*c - 32) : *c;
        if (ch == '-' || ch == ' ') continue;
        if (ch == 'O') ch = '0';
        if (ch == 'I' || ch == 'L') ch = '1';
        const char* found = ch ? strchr(invite_symbols, ch) : NULL;
        if (!found || ++count > 12) return 0;
        bits = bits << 5 | (uint64_t)(found - invite_symbols);
    }
    if (count != 12 || bits >> 56) return 0;
    uint8_t b[6];
    for (int i = 0; i < 6; i++) b[i] = (uint8_t)(bits >> (48 - 8 * i));
    int port = b[4] << 8 | b[5];
    if (invite_check(b) != (uint8_t)bits || port == 0) return 0;
    snprintf(address, size, "%d.%d.%d.%d:%d", b[0], b[1], b[2], b[3], port);
    return 1;
}

/* ---- The host ----------------------------------------------------------- */

typedef struct {
    NetConn conn;
    Seat* seat;       /* NULL until its hello was answered */
    SharedIo io;      /* this player's, as the rules read and write it */
    uint8_t* sent;    /* the state as this client has it */
    int dim, born;    /* the place this client has: when its player is in another, MSG_WORLD says so */
    /* The chunks of that place this client has: 0, not sent; 1, sent, as
     * it is now; 2, sent, and changed since. Only those near its player
     * are sent (net_host_send). */
    uint8_t has[MAX_CHUNKS][MAX_CHUNKS];
    NetBuf events;    /* for the next send */
    uint8_t input[IO_SIZE]; /* its io_app bytes as its last input left them (io_app_pack): what its next one changes */
    double since;     /* when it connected: one that never says hello is let go */
    NetHello asked;   /* its hello, while it is asked for the password */
    uint8_t nonce[SECRET_NONCE]; /* the number its proof must be made over */
    int challenged, proved;
    double leaving;   /* sent away: the door is held half open until this moment (ms), for them to read why */
    double say_tokens, say_at; /* lines it may still send now, and when that was counted (ms) */
    char from[64];
    double ping_at, ping_ms; /* when it was last asked to answer, and how long the last answer took (ms; -1: none yet) */
    int other_build;  /* its build lays the state out otherwise: it was sent the description (MSG_SCHEMA) */
    int pack_sending, pack_next; /* the texture pack being sent to it (from 1; 0: none), and its next picture */
    int pack_res, pack_most;     /* how wide those go; the widest it asked for (0: not said, 16) */
    int mod_sound_next;          /* the next of the mods' sounds to send it (mods_net.c) */
    /* The plans put in the world it was told (MSG_PLACED): each one's
     * placed_turn as told (0: none), and the step it went; and the step its
     * last plan came (MSG_PLAN_USE: one a step). */
    uint32_t placed_told[PLACED_MOST];
    unsigned placed_at[PLACED_MOST];
    unsigned plan_step;
    unsigned give_step; /* the step its last plan offered came (MSG_PLAN_GIVE: one a step) */
    /* What its last state was made of (host_state_for): the place, that
     * place's gather (0: none yet, so all of it is compared), and the
     * blocks it had of its own, not the place's. */
    int sent_place;
    uint32_t sent_gather;
    uint8_t* marked;
} NetClient;

#define NET_BANS 64
#define NET_WRONG 16
typedef struct {
    char from[64];
    int count;
    double until; /* not asked for the password again before this */
} WrongFrom;
static struct {
    int open;
    NetSocket listener;
    NetClient clients[MAX_PLAYERS];
    Seat* local;      /* the host's own player (NULL on a server): hears and sees for itself */
    uint8_t *now, *delta;
    int limit;        /* players at once, the host's own among them (0: as many as there are seats) */
    struct {
        uint64_t id;
        char name[PLAYER_NAME];
    } banned[NET_BANS]; /* players this host does not let in */
    int banned_count;
    Secret secret;    /* what is kept of the password, if the game has one */
    WrongFrom wrong[NET_WRONG]; /* addresses that gave wrong passwords lately */
    int away_said;    /* the clients were told this game stands still (net_host_idle) */
    int port;         /* where it listens */
    unsigned steps;   /* states sent so far, to take turns (host_turn) */
    long held_back;   /* states not sent to a player still taking the ones before (NET_STATE_BACKLOG) */
    long hidden;      /* things not sent to a player because they were far, counted over each send (host_hide_far) */
    double state_bytes; /* the states sent, all players' (MSG_STATE), for the test record */
    int pack_locked;  /* the texture pack everyone is shown (from 1; 0: each chooses their own) */
    int pack_own;     /* the one the host's own player shows (from 1; 0: the game's textures) */
    TextureTable* pack_tables[MAX_TEXTURE_PACKS]; /* the packs being sent, read once at their own width */
    /* Each place's state as it was last gathered, and for each block the
     * gather it last changed in (host_gather_place): what a client is sent
     * is compared only where it may have changed since its last. */
    struct {
        uint8_t* kept;
        uint32_t* stamp;
        uint8_t* changed; /* the blocks its last gather changed */
        uint32_t gather, before; /* its last gather, and the one before it */
        int fresh;       /* gathered in this send */
    } places[MAX_DIMS];
    uint32_t gathers;    /* gathers so far, of any place */
    int now_place;       /* the place host.now holds, as gathered (-1: none) */
    uint8_t *marks, *maybe, *touched; /* for the client being sent: its own blocks that may differ, all it wrote, and what may differ */
    /* WARDLIGHT_SEND_CHECK: each state is also made the whole way, and the two compared. */
    int check;
    uint8_t *check_sent, *check_now, *check_delta;
    long checked, check_differed;
} host;

/* Something changed the world between two clients' states (a player left):
 * each place is gathered again before the next. */
static int host_near_fresh; /* host_near was made in this send (for host_near.place) */
static void host_stale(void) {
    for (int d = 0; d < MAX_DIMS; d++) host.places[d].fresh = 0;
    host.now_place = -1;
    host_near_fresh = 0;
}

/* Opens the host on port for the game gm. Returns 0 when the port cannot be had. */
/* ---- What players say, at the host -------------------------------------- */

/* ---- Plans, played together (the build mode, stage 5) ------------------ */

/* A plan put in the world, as a client is told it (MSG_PLACED): which of
 * placed[], its corner, whether it is that client's player's own, and
 * how many bytes of the plan follow (0: it is taken away). */
typedef struct {
    int32_t slot, x, y, z;
    uint32_t size;
    int32_t mine;
} NetPlaced;
#define NET_PLACED_EVERY 15 /* steps between two tellings of the same plan changing (a player drawing) */
#define NET_PLACED_PENDING (128u << 10) /* a plan goes only while less than this waits to go to the client */

/* The client whose player sits in seat s (NULL: none, or the host's own). */
static NetClient* host_client_of(const Seat* s) {
    for (int k = 0; s && host.open && k < MAX_PLAYERS; k++)
        if (host.clients[k].seat == s && host.clients[k].conn.open) return &host.clients[k];
    return NULL;
}

/* A joined player said "s<name>" to their notebook: it is theirs, kept
 * where they play, so the host sends them their copy as data under that
 * name (MSG_PLAN_KEEP); their game keeps it, or says it has no room. */
static int host_plan_keep_send(NetClient* c, const char* name) {
    uint8_t* data;
    size_t size = build_copy_bytes(c->seat, name, &data);
    if (!size) {
        Seat* was = me;
        me = c->seat;
        draft_tell(BUILD_SAID_NO_COPY);
        me = was;
        return 0;
    }
    conn_send(&c->conn, MSG_PLAN_KEEP, data, size);
    free(data);
    return 1;
}

/* A plan from a joined player's notebook, to paste (MSG_PLAN_USE): taken
 * only in the mode, one a step, when it decodes as a plan this place can
 * hold (build_copy_take); what does not is left, and nothing ends. */
static void host_plan_use(NetClient* c, const uint8_t* data, size_t n) {
    if (c->plan_step == host.steps + 1) return;
    c->plan_step = host.steps + 1;
    int was = act_in(c->seat->dim);
    if (!build_copy_take(c->seat, data, n)) printf("blocks: %s sent a plan that makes no sense: left out\n", c->seat->name);
    act_in(was);
}

/* ---- A plan given to another player, only if they take it ---- */

/* To whom a joined player offers a plan (MSG_PLAN_GIVE), its bytes after. */
typedef struct {
    char to[PLAYER_NAME];
} NetPlanGive;

/* A plan offered to the player in a seat (by that seat), kept at the host
 * until they take it, refuse it or a minute goes by: who offers it, the
 * plan's bytes, and the step it goes. One at a time for each. */
#define NET_PLAN_OFFER_STEPS (60 * 60) /* a minute, at the usual steps a second */
#define NET_PLAN_HAND 6.0f             /* blocks: a plan is handed over, as a thing from hand to hand */
typedef struct {
    uint64_t from, to; /* their ids: a seat taken by another is not theirs */
    uint8_t* data;
    uint32_t size;
    unsigned until;
} PlanOffer;
static PlanOffer plan_offers[MAX_PLAYERS];

static Seat* seat_of_id(uint64_t id) {
    for (int k = 0; id && k < MAX_PLAYERS; k++)
        if (seats[k].used && seats[k].id == id) return &seats[k];
    return NULL;
}

/* Whether a and b stand near enough to hand a plan over: in the same
 * place, within NET_PLAN_HAND. */
static int plan_hand_near(const Seat* a, const Seat* b) {
    if (!a || !b || a->dim != b->dim) return 0;
    float dx = a->body.x - b->body.x, dy = a->body.y - b->body.y, dz = a->body.z - b->body.z;
    return dx * dx + dy * dy + dz * dz <= NET_PLAN_HAND * NET_PLAN_HAND;
}

/* Tells player s their notice said (BUILD_SAID_*), as the rules do. */
static void plan_tell(Seat* s, int said) {
    if (!s) return;
    Seat* was = me;
    me = s;
    draft_tell(said);
    me = was;
}

static void plan_offer_clear(int k) {
    free(plan_offers[k].data);
    memset(&plan_offers[k], 0, sizeof plan_offers[k]);
    seats[k].plan_offer_from = 0;
    memset(seats[k].plan_offer_name, 0, sizeof seats[k].plan_offer_name);
    memset(seats[k].plan_offer_size, 0, sizeof seats[k].plan_offer_size);
}

/* Player from offers a plan (n bytes, as their notebook gives it for this
 * world) to the player named to. It must decode as a plan this place can
 * hold, and the other must be playing, not be them, stand near enough to
 * hand it over (plan_hand_near) and have no other plan waiting. Their screen shows whose it is, its name and its size;
 * from is told it waits, or why not. Returns 1 when it waits. */
static int host_plan_offer(Seat* from, const char* to, const uint8_t* data, size_t n) {
    Seat* t = NULL;
    for (int k = 0; to && to[0] && k < MAX_PLAYERS && !t; k++)
        if (seats[k].used && &seats[k] != from && !strncmp(seats[k].name, to, PLAYER_NAME)) t = &seats[k];
    if (!t) {
        plan_tell(from, BUILD_SAID_OFFER_NONE);
        return 0;
    }
    if (!plan_hand_near(from, t)) {
        plan_tell(from, BUILD_SAID_OFFER_FAR);
        return 0;
    }
    int k = (int)(t - seats);
    if (plan_offers[k].data && plan_offers[k].to == t->id) {
        plan_tell(from, BUILD_SAID_OFFER_BUSY);
        return 0;
    }
    Plan p = {0};
    int was = act_in(from->dim);
    int ok = n && n <= PLAN_BYTES_MOST && plan_decode(data, n, &p);
    act_in(was);
    uint8_t* copy = ok ? malloc(n) : NULL;
    if (!copy) {
        plan_clear(&p);
        printf("blocks: %s offered a plan that makes no sense: left out\n", from->name);
        return 0;
    }
    plan_offer_clear(k);
    memcpy(copy, data, n);
    plan_offers[k] = (PlanOffer){from->id, t->id, copy, (uint32_t)n, host.steps + NET_PLAN_OFFER_STEPS};
    t->plan_offer_from = (int)(from - seats) + 1;
    snprintf(t->plan_offer_name, sizeof t->plan_offer_name, "%s", p.name);
    chat_clean(t->plan_offer_name, sizeof t->plan_offer_name);
    t->plan_offer_size[0] = p.sx, t->plan_offer_size[1] = p.sy, t->plan_offer_size[2] = p.sz;
    plan_clear(&p);
    plan_tell(from, BUILD_SAID_OFFERED);
    printf("blocks: %s offers a plan to %s\n", from->name, t->name);
    return 1;
}

/* Player s takes (yes) or refuses the plan offered to them: taken, it goes
 * to their own notebook (MSG_PLAN_KEEP to a joined player, or kept here
 * for the host's own), and whoever offered it is told. Taken when the two
 * are no longer near (or the other is gone), it does not arrive: the offer
 * ends, and both are told. Returns 0 when none waited. */
static int host_plan_answer(Seat* s, int yes) {
    int k = (int)(s - seats);
    PlanOffer* o = &plan_offers[k];
    if (!o->data || o->to != s->id) return 0;
    Seat* from = seat_of_id(o->from);
    if (yes && !plan_hand_near(s, from)) {
        plan_tell(s, BUILD_SAID_OFFER_FAR);
        plan_tell(from, BUILD_SAID_OFFER_FAR);
        plan_offer_clear(k);
        return 1;
    }
    if (yes) {
        NetClient* c = host_client_of(s);
        if (c) conn_send(&c->conn, MSG_PLAN_KEEP, o->data, o->size);
        else plan_tell(s, notebook_keep(s->id, o->data, o->size) >= 0 ? BUILD_SAID_SAVED : BUILD_SAID_FULL);
    }
    plan_tell(from, yes ? BUILD_SAID_GIVEN : BUILD_SAID_REFUSED);
    plan_offer_clear(k);
    return 1;
}

/* Each step: an offer nobody answered in time is refused; one to a seat
 * its player left goes. */
static void host_plan_offers_step(void) {
    for (int k = 0; k < MAX_PLAYERS; k++) {
        PlanOffer* o = &plan_offers[k];
        if (!o->data) {
            if (seats[k].plan_offer_from) plan_offer_clear(k);
            continue;
        }
        if (!seats[k].used || seats[k].id != o->to) plan_offer_clear(k);
        else if ((int)(host.steps - o->until) >= 0) {
            plan_tell(seat_of_id(o->from), BUILD_SAID_REFUSED);
            plan_offer_clear(k);
        }
    }
}

static void reset_plan_offers(void) {
    for (int k = 0; k < MAX_PLAYERS; k++) {
        free(plan_offers[k].data);
        memset(&plan_offers[k], 0, sizeof plan_offers[k]);
    }
}

/* A joined player's offer (MSG_PLAN_GIVE): one a step. */
static void host_plan_give(NetClient* c, const uint8_t* data, size_t n) {
    NetPlanGive g;
    if (n <= sizeof g || c->give_step == host.steps + 1) return;
    c->give_step = host.steps + 1;
    memcpy(&g, data, sizeof g);
    g.to[PLAYER_NAME - 1] = 0;
    host_plan_offer(c->seat, g.to, data + sizeof g, n - sizeof g);
}

/* Whether placed plan i is near enough a client's player for it to be
 * told: in the world, and its box within the reach of its chunks. */
static int host_placed_near(const NetClient* c, int i) {
    const Placed* pl = &placed[i];
    if (!pl->plan || c->seat->dim != 0 || pl->size < sizeof(PlanHead)) return 0;
    PlanHead h;
    memcpy(&h, pl->plan, sizeof h);
    float x = c->seat->body.x, z = c->seat->body.z, reach = net_reach(c->io.view_distance) + CHUNK;
    float nx = x < pl->x ? pl->x : x > pl->x + h.sx ? pl->x + h.sx : x, nz = z < pl->z ? pl->z : z > pl->z + h.sz ? pl->z + h.sz : z;
    return (nx - x) * (nx - x) + (nz - z) * (nz - z) <= reach * reach;
}

/* Each send: the plans put in the world near a client's player that it
 * was not told as they are now go to it, one with its bytes a step while
 * little waits to go to it; one gone far, or taken away, is told gone. */
static void host_placed_trickle(NetClient* c) {
    int full_sent = 0;
    for (int i = 0; i < PLACED_MOST; i++) {
        uint32_t want = host_placed_near(c, i) ? (placed_turn[i] ? placed_turn[i] : 1) : 0;
        if (want == c->placed_told[i]) continue;
        NetPlaced head = {i, 0, 0, 0, 0, 0};
        if (want) {
            if (full_sent || c->conn.out.len - c->conn.out_sent > NET_PLACED_PENDING) continue;
            if (c->placed_told[i] && host.steps - c->placed_at[i] < NET_PLACED_EVERY) continue; /* still being drawn: in a moment */
            const Placed* pl = &placed[i];
            head = (NetPlaced){i, pl->x, pl->y, pl->z, pl->size, pl->owner == c->seat->id};
            uint8_t* msg = malloc(sizeof head + pl->size);
            if (!msg) return;
            memcpy(msg, &head, sizeof head);
            memcpy(msg + sizeof head, pl->plan, pl->size);
            conn_send(&c->conn, MSG_PLACED, msg, sizeof head + pl->size);
            free(msg);
            full_sent = 1;
        } else {
            conn_send(&c->conn, MSG_PLACED, &head, sizeof head);
        }
        c->placed_told[i] = want;
        c->placed_at[i] = host.steps;
    }
}

/* A player (or, with NULL, the server itself) says text or leaves a marker
 * of kind: cleaned, then told to everyone. Returns 0 when there was
 * nothing to tell. */
static int host_say(Seat* from, const char* name, int kind, const char* text) {
    NetSaid said;
    memset(&said, 0, sizeof said);
    if (kind < 0 || kind >= SAY_KINDS || kind == SAY_LAND) return 0; /* land notices are the host's own (host_land_tell) */
    if (kind == SAY_PORTAL_NAME) return from && portal_rename(from, text); /* the host's to keep, nobody's to hear */
    if (kind == SAY_PLAN) { /* the notebook's (drafts.c): the host's own player's here; a joined one's is theirs */
        char words[CHAT_TEXT];
        snprintf(words, sizeof words, "%s", text ? text : "");
        chat_clean(words, sizeof words);
        NetClient* c = host_client_of(from);
        if (from && (words[0] == 'a' || words[0] == 'r') && !words[1]) return host_plan_answer(from, words[0] == 'a');
        if (c) return words[0] == 's' && host_plan_keep_send(c, words + 1); /* the rest they do in their own game */
        if (from && words[0] == 'g') { /* the host's own player gives one of theirs: "g<i>:<name>" */
            int i;
            const char* colon = strchr(words, ':');
            uint8_t* data = NULL;
            size_t size = colon && sscanf(words + 1, "%d", &i) == 1 ? notebook_use_bytes(from->id, i, &data) : 0;
            int ok = size && host_plan_offer(from, colon + 1, data, size);
            free(data);
            return ok;
        }
        return from && build_notebook_said(from, words);
    }
    said.seat = from ? (int32_t)(from - seats) : -1;
    said.kind = kind;
    snprintf(said.name, sizeof said.name, "%s", name ? name : "");
    chat_clean(said.name, sizeof said.name);
    if (kind == SAY_TEXT) {
        snprintf(said.text, sizeof said.text, "%s", text ? text : "");
        if (!chat_clean(said.text, sizeof said.text)) return 0;
        if (from && said.text[0] == '/') { /* a command, not words: land and realms (land.c), for the rules to take */
            if (!land_command(from, said.text, 0, 0)) land_say(from, LAND_SAID_USAGE, NULL, NULL, 0);
            return 1;
        }
        printf("blocks: <%s> %s\n", said.name, said.text);
    } else {
        if (!from) return 0;
        /* A marker stands where the player looks, up to a few blocks off, at eye height. */
        float reach = kind == SAY_COME ? 0 : 6.0f;
        said.x = from->body.x + sinf(from->body.yaw) * reach;
        said.y = from->body.y + 1.6f;
        said.z = from->body.z - cosf(from->body.yaw) * reach;
        printf("blocks: %s marked %s\n", said.name, kind == SAY_HERE ? "here" : kind == SAY_DANGER ? "danger" : "come");
    }
    for (int k = 0; k < MAX_PLAYERS; k++)
        if (host.clients[k].seat && host.clients[k].sent) conn_send(&host.clients[k].conn, MSG_SAID, &said, sizeof said);
    chat_take(&said); /* the host's own screen, if it has one */
    return 1;
}

/* Tells one player about land (land.c's land_tell): their screen words it.
 * The host's own player sees it at once; nobody else hears it. */
static void host_land_tell(Seat* to, int what, const char* a, const char* b, int n) {
    NetSaid said;
    memset(&said, 0, sizeof said);
    said.seat = -1;
    said.kind = SAY_LAND;
    said.x = (float)what;
    said.y = (float)n;
    snprintf(said.name, sizeof said.name, "%s", a);
    snprintf(said.text, sizeof said.text, "%s", b);
    chat_clean(said.name, sizeof said.name);
    chat_clean(said.text, sizeof said.text);
    if (to == host.local) {
        chat_take(&said);
        return;
    }
    for (int k = 0; k < MAX_PLAYERS; k++)
        if (host.clients[k].seat == to && host.clients[k].sent) conn_send(&host.clients[k].conn, MSG_SAID, &said, sizeof said);
}

/* What a mod's script says (scripts.c, say) goes to the player it acts for
 * (me): this game's own player sees it as alone; a joined one is sent it
 * as a line from nobody (SAY_TEXT, seat -1), to them alone; a server with
 * nobody it acts for writes it in its log. */
static void (*host_script_local)(const char* text);
static void host_script_say_to(const char* text) {
    if (!me || me == host.local || !host.open) {
        if (host_script_local) host_script_local(text);
        else printf("blocks: a script says: %s\n", text);
        return;
    }
    NetSaid said;
    memset(&said, 0, sizeof said);
    said.seat = -1;
    said.kind = SAY_TEXT;
    snprintf(said.text, sizeof said.text, "%s", text);
    if (!chat_clean(said.text, sizeof said.text)) return;
    int told = 0;
    for (int k = 0; k < MAX_PLAYERS; k++)
        if (host.clients[k].seat == me && host.clients[k].sent) conn_send(&host.clients[k].conn, MSG_SAID, &said, sizeof said), told++;
    if (!told) printf("blocks: a script says: %s\n", said.text); /* nobody it acts for is playing (a server starting) */
}
static void net_host_script_say(void) {
    if (script_say == host_script_say_to) return;
    host_script_local = script_say;
    script_say = host_script_say_to;
}

/* A client's player said something: a few a second are taken, the rest dropped. */
static void host_said(NetClient* c, const uint8_t* payload) {
    NetSay say;
    memcpy(&say, payload, sizeof say);
    double now = now_ms();
    c->say_tokens += (now - c->say_at) / 1000.0 * CHAT_PER_SECOND;
    if (c->say_tokens > CHAT_BURST || c->say_at == 0) c->say_tokens = CHAT_BURST;
    c->say_at = now;
    if (c->say_tokens < 1) return;
    c->say_tokens -= 1;
    host_say(c->seat, c->seat->name, say.kind, say.text);
}

/* ---- Voices between players --------------------------------------------- */

/* What a player said aloud crosses as words and their tune (voice.c,
 * VoiceSaid), never as sound: each phone says it in the speaker's profile
 * voice. The host cleans it as it does what players write, and sends it
 * only to those near enough to hear it, with how far they are. */
typedef struct {
    uint16_t seat;       /* who said it: its place in the seats */
    uint16_t decimetres; /* how far from the receiving player, in tenths of a block */
    VoiceSaid said;
} NetVoiceSaid;
_Static_assert(sizeof(NetVoiceSaid) == 4 + sizeof(VoiceSaid), "a voice crosses with nothing between its fields");

/* Seat from said [s] (its text not yet cleaned): kept clean, and sent to
 * every other player in the same place within hearing; the host's own
 * player hears it here. */
static void host_voice_said(Seat* from, VoiceSaid* s) {
    if (!from) return;
    s->text[sizeof s->text - 1] = 0;
    chat_clean(s->text, sizeof s->text);
    voice_said_mend(s);
    if (!s->text[0]) return;
    for (int k = -1; k < MAX_PLAYERS; k++) {
        Seat* to = k < 0 ? host.local : host.clients[k].seat;
        if (!to || to == from || to->dim != from->dim || (k >= 0 && !host.clients[k].sent)) continue;
        float dx = to->body.x - from->body.x, dy = to->body.y - from->body.y, dz = to->body.z - from->body.z;
        float d = sqrtf(dx * dx + dy * dy + dz * dz);
        if (!(d <= VOICE_PLAYERS_FAR)) continue;
        if (k < 0) {
            VoiceSaid heard = *s;
            voice_player_heard(&heard, d);
            continue;
        }
        NetVoiceSaid out;
        memset(&out, 0, sizeof out);
        out.seat = (uint16_t)(from - seats);
        out.decimetres = (uint16_t)(d * 10 + 0.5f);
        out.said = *s;
        conn_send(&host.clients[k].conn, MSG_VOICE_SAID, &out, sizeof out);
    }
}

/* A client's say aloud: as many as it may write (the chat's tokens). */
static void host_voice_say(NetClient* c, const uint8_t* payload) {
    VoiceSaid said;
    memcpy(&said, payload, sizeof said);
    double now = now_ms();
    c->say_tokens += (now - c->say_at) / 1000.0 * CHAT_PER_SECOND;
    if (c->say_tokens > CHAT_BURST || c->say_at == 0) c->say_tokens = CHAT_BURST;
    c->say_at = now;
    if (c->say_tokens < 1) return;
    c->say_tokens -= 1;
    host_voice_said(c->seat, &said);
}

/* At a client: another player's say, checked as anything a host sends
 * (the text cleaned, the tune in its limits or dropped, the distance
 * within hearing), and kept for the app to say aloud. Returns whether it
 * is heard. */
static int net_voice_heard(NetVoiceSaid* v) {
    if (v->seat >= MAX_PLAYERS) return 0;
    v->said.text[sizeof v->said.text - 1] = 0;
    chat_clean(v->said.text, sizeof v->said.text);
    return voice_player_heard(&v->said, v->decimetres / 10.0f);
}

/* ---- Who a host lets in -------------------------------------------------- */

/* Where player id is in the list of those not let in, or -1. */
static int net_host_banned(uint64_t id) {
    for (int i = 0; i < host.banned_count; i++)
        if (host.banned[i].id == id) return i;
    return -1;
}

/* Players at once from now on (those already in stay). */
/* How many may play in a game a player hosts from the game (a phone is told
 * fewer), and on a dedicated server unless it is told otherwise: the load
 * test's numbers. */
#define NET_HOSTED_PLAYERS 8
#define NET_SERVER_PLAYERS 32
static void net_host_limit(int players) { host.limit = players < 1 ? 0 : players > MAX_PLAYERS ? MAX_PLAYERS : players; }

/* No longer lets player id (known as name) in. Returns 0 when the list is full. */
static int net_host_ban(uint64_t id, const char* name) {
    if (!id || net_host_banned(id) >= 0) return id != 0;
    if (host.banned_count >= NET_BANS) return 0;
    host.banned[host.banned_count].id = id;
    snprintf(host.banned[host.banned_count].name, PLAYER_NAME, "%s", name ? name : "");
    host.banned_count++;
    return 1;
}

static int net_same_name(const char* a, const char* b) {
    for (; *a && *b; a++, b++)
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
    return !*a && !*b;
}

/* Lets back in whoever was banned under name. Returns how many. */
__attribute__((unused)) static int net_host_pardon(const char* name) {
    int n = 0;
    for (int i = 0; i < host.banned_count; i++)
        if (net_same_name(host.banned[i].name, name)) {
            host.banned[i--] = host.banned[--host.banned_count];
            n++;
        }
    return n;
}

static void host_drop(Game* gm, NetClient* c, const char* why);

/* Sends away the player called who (or in seat who, from 1), and with ban
 * does not let them back. The world keeps what they had, as when anyone
 * leaves. Returns 0 when nobody here is that. */
__attribute__((unused)) static int net_host_kick(Game* gm, const char* who, int ban) {
    int n = 0, number = atoi(who);
    for (int k = 0; k < MAX_PLAYERS; k++) {
        NetClient* c = &host.clients[k];
        if (!c->seat) continue;
        if (!net_same_name(c->seat->name, who) && (number < 1 || c->seat != &seats[number - 1])) continue;
        if (ban) net_host_ban(c->seat->id, c->seat->name);
        uint32_t reason = ban ? NET_REFUSED_BANNED : NET_REFUSED_KICKED; /* told why before the door closes */
        conn_send(&c->conn, MSG_REFUSED, &reason, sizeof reason);
        conn_flush(&c->conn);
        /* Their seat is free at once, but the connection is closed gently:
         * closed outright with what they sent still unread, the system
         * would cut it short and they would never read why. */
        printf("blocks: %s (%s) is gone: %s\n", c->seat->name, c->from, ban ? "banned" : "kicked");
        game_leave(gm, c->seat);
        c->seat = NULL;
        free(c->sent);
        c->sent = NULL;
        free(c->marked);
        c->marked = NULL;
        c->sent_gather = 0;
        host_stale();
        shutdown(c->conn.sock, NET_SHUT_WRITE);
        c->leaving = now_ms() + 2000;
        n++;
    }
    return n;
}

/* This machine's address on the network it reaches others by, as "a.b.c.d"
 * (asking the system which way a packet would leave: none is sent).
 * Returns 0 when it has none. */
static int net_local_address(char out[16]) {
    NetSocket s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s == NET_NO_SOCKET) return 0;
    struct sockaddr_in to, mine;
    memset(&to, 0, sizeof to);
    to.sin_family = AF_INET;
    to.sin_port = htons(9);
    to.sin_addr.s_addr = htonl(0xC0000201u); /* 192.0.2.1: an address kept for examples, never anyone's */
    socklen_t len = sizeof mine;
    int ok = connect(s, (struct sockaddr*)&to, sizeof to) == 0 && getsockname(s, (struct sockaddr*)&mine, &len) == 0;
    net_close_socket(s);
    if (!ok) return 0;
    uint32_t a = ntohl(mine.sin_addr.s_addr);
    if (!a) return 0;
    snprintf(out, 16, "%u.%u.%u.%u", (unsigned)(a >> 24), (unsigned)(a >> 16 & 255), (unsigned)(a >> 8 & 255), (unsigned)(a & 255));
    return 1;
}

/* A world's name to show from its save's path: the file's name without its
 * folder or ending (the app gives the name it shows instead). */
static void net_world_name(const char* path, char* out, size_t size) {
    const char* base = path ? path : "";
    for (const char* c = base; *c; c++)
        if (*c == '/' || *c == '\\') base = c + 1;
    snprintf(out, size, "%s", base);
    char* dot = strrchr(out, '.');
    if (dot && dot != out) *dot = 0;
}

/* An address as a game is joined by, from what a person typed: an invite
 * code, or a name or numbers with dots and maybe a port (1 to 65535). The
 * app checks the same way (BlocksNetwork.cleanAddress). Writes it to out as
 * "host" or "host:port"; returns 0 when text cannot be one. */
static int net_address_clean(const char* text, char* out, size_t size) {
    char t[96];
    if (net_invite_read(text, out, size)) return 1;
    while (*text == ' ') text++;
    if (!strncmp(text, "wardlight://", 12)) text += 12;
    snprintf(t, sizeof t, "%s", text);
    size_t n = strlen(t);
    while (n && (t[n - 1] == ' ' || t[n - 1] == '/')) t[--n] = 0;
    if (n == 0 || n > 80) return 0;
    char* colon = strrchr(t, ':');
    long port = 0;
    if (colon) {
        *colon = 0;
        const char* p = colon + 1;
        if (!*p || strlen(p) > 5) return 0;
        for (const char* c = p; *c; c++)
            if (*c < '0' || *c > '9') return 0;
        port = strtol(p, NULL, 10);
        if (port < 1 || port > 65535) return 0;
    }
    size_t h = strlen(t);
    if (!h || t[0] == '.' || t[0] == '-' || t[h - 1] == '.' || strstr(t, "..")) return 0;
    for (const char* c = t; *c; c++)
        if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '.' || *c == '-')) return 0;
    if (port) snprintf(out, size, "%.80s:%ld", t, port);
    else snprintf(out, size, "%.80s", t);
    return 1;
}

/* Says the code others can join this machine's game by. */
static void net_invite_say(int port) {
    char address[16], code[NET_INVITE];
    if (net_local_address(address) && net_invite_make(address, port, code))
        printf("blocks: invite code %s (this machine, %s:%d)\n", code, address, port);
}

static int net_host_start(Game* gm, int port) {
    if (!net_init()) return 0;
    land_tell = host_land_tell; /* what players are told about land goes to them (land.c) */
    net_pieces_init(gm);
    NetSocket s = socket(AF_INET, SOCK_STREAM, 0);
    if (s == NET_NO_SOCKET) return 0;
    int one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char*)&one, sizeof one);
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((uint16_t)port);
    if (bind(s, (struct sockaddr*)&addr, sizeof addr) != 0 || listen(s, 8) != 0) {
        net_close_socket(s);
        return 0;
    }
    net_set_nonblocking(s);
    memset(host.clients, 0, sizeof host.clients); /* the limit and the bans may be set already */
    host.local = NULL;
    host.listener = s;
    host.port = port;
    chat_reset();
    host.now = malloc(net_state_size);
    host.delta = malloc(net_state_size + net_state_size / 16384 + 16);
    host.marks = calloc(3, net_blocks(net_state_size));
    host.maybe = host.marks ? host.marks + net_blocks(net_state_size) : NULL;
    host.touched = host.marks ? host.marks + 2 * net_blocks(net_state_size) : NULL;
    host.now_place = -1;
    host.check = getenv("WARDLIGHT_SEND_CHECK") != NULL;
    if (host.check) {
        host.check_sent = malloc(net_state_size);
        host.check_now = malloc(net_state_size);
        host.check_delta = malloc(net_state_size + net_state_size / 16384 + 16);
        host.check = host.check_sent && host.check_now && host.check_delta;
    }
    for (int i = 0; i < MAX_PLAYERS; i++) host.clients[i].conn.sock = NET_NO_SOCKET;
    host.open = host.now && host.delta && host.marks;
    host_mod_sounds_make(); /* the mods' sounds, decoded once, for whoever joins */
    return host.open;
}

/* Queues an event for the player the rules are acting for, or for every
 * client in the place they are acting in when it is for all who are there
 * (a burst of particles). */
static void host_event(const NetEvent* e, int everyone) {
    if (!host.open) return;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        NetClient* c = &host.clients[i];
        if (c->seat && c->conn.open && (everyone ? c->seat->dim == here_i : c->seat == me)) buf_put(&c->events, e, sizeof *e);
    }
}

/* 1 when what the rules ask to be heard now is for a player on another
 * machine: then it was queued for them, and is not for this one's speakers. */
static int net_heard_elsewhere(int kind, int a, int b, float f0, float f1, float f2) {
    if (!host.open || me == host.local) return 0;
    NetEvent e = {kind, a, b, {f0, f1, f2, 0, 0, 0}};
    host_event(&e, 0);
    return 1;
}

/* A sound that came from a place, for the players near it other than the
 * one whose doing it was (who heard it already). */
static void host_sound_at(int id, float x, float y, float z, float pitch) {
    Seat* actor = me;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Seat* s = &seats[i];
        float dx = x - s->body.x, dz = z - s->body.z;
        if (!seat_here(s) || s == actor || dx * dx + dz * dz > 24 * 24) continue;
        me = s;
        play_from(id, &s->body, x, y, z, pitch);
    }
    me = actor;
}

static void host_particles(float x, float y, float z, const float* color, int count, int block, uint32_t tick) {
    NetEvent e = {block < 0 ? EVENT_PUFF : EVENT_BREAK, block < 0 ? count : block, (int32_t)tick,
                  {x, y, z, color ? color[0] : 0, color ? color[1] : 0, color ? color[2] : 0}};
    host_event(&e, 1);
}

static void host_drop(Game* gm, NetClient* c, const char* why) {
    if (c->seat) {
        if (c->sent && dims[c->dim].used && dims[c->dim].born == c->born) { /* for whoever compares the two ends */
            int was = act_in(c->dim), count = 0, behind = 0;
            uint32_t sum = net_chunks_sum(c->has, &count);
            for (int i = 0; i < CHUNKS; i++)
                for (int j = 0; j < CHUNKS; j++) behind += c->has[i][j] == 2;
            printf("blocks: %s had %d of %d chunks, sum %08x (%d more had changed since)\n", c->seat->name, count, CHUNKS * CHUNKS,
                   (unsigned)sum, behind);
            printf("blocks: %s had %d blocks with a form\n", c->seat->name, net_forms_count(c->has));
            act_in(was);
        }
        printf("blocks: %s (%s) is gone: %s\n", c->seat->name, c->from, why);
        game_leave(gm, c->seat);
        host_stale();
    }
    conn_close(&c->conn);
    free(c->sent);
    free(c->marked);
    free(c->events.data);
    memset(c, 0, sizeof *c);
    c->conn.sock = NET_NO_SOCKET;
}

/* Client c has the place the rules are acting in from now on, and none
 * of its chunks yet: those near its player follow (host_send_near). */
static void host_send_place(NetClient* c) {
    memset(c->has, 0, sizeof c->has);
    c->dim = here_i;
    c->born = this_dim->born;
}

/* Chunk i, j of the place the rules are acting in, to client c. */
static void host_send_chunk(NetClient* c, int i, int j) {
    static uint8_t packed[4 + CHUNK_ENCODED_MAX];
    uint16_t at[2] = {(uint16_t)i, (uint16_t)j};
    memcpy(packed, at, sizeof at);
    conn_send(&c->conn, MSG_CHUNK, packed, sizeof at + net_encode_chunk(i, j, packed + sizeof at));
    c->has[i][j] = 1;
}

/* What client c lacks of the chunks near its player, in the place the
 * rules are acting in (the player's): those it has that changed, all of
 * them now; then those it never had, the nearest first, a few at each
 * step and none while much is still waiting to go out, so that a slow
 * connection is not buried and the host's step stays short. A chunk far
 * from the player is not sent, and if the client has it and it changes,
 * it waits until the player is near again. */
#define NET_NEAR_AT_ONCE 32
#define NET_NEAR_PENDING (256u << 10)
/* Where piece at (as the rules name it, in the place being acted in) is
 * in a state gathered by net_gather, or NULL. */
static uint8_t* net_piece_in(uint8_t* state, const void* at) {
    size_t off = 0;
    for (int i = 0; i < net_piece_count; i++) {
        if (net_piece_at(i) == at) return state + off;
        off += net_pieces[i].size;
    }
    return NULL;
}

/* How far x, z is from where c's player stands, sideways. */
static float host_far_from(const NetClient* c, float x, float z) {
    float dx = x - c->seat->body.x, dz = z - c->seat->body.z;
    return sqrtf(dx * dx + dz * dz);
}

/* Of the state gathered for c (now, its place's), only what is near c's
 * player goes out as it is, as far as the chunks it is sent (net_reach):
 * what is further, or in another place, is not sent at all (a creature, a
 * drop, a pickup: an empty slot) or stays as c last had it (a player or a
 * survivor, marked hidden). Nothing the rules use changes: only the bytes
 * on their way to c. Returns how many were hidden. */
/* What moves is sent to a player less often the farther it is: at every
 * step within NET_TIER_NEAR, every third within NET_TIER_MID, every sixth
 * (ten times a second) beyond, as far as they are sent at all. Between
 * its turns a thing keeps the bytes it was last sent; a client glides the
 * others towards where they are said to be, so near is as before and far
 * moves a little less smoothly. In a crowd the rings shrink: the
 * NET_TIER_NEAR_MOST nearest players at every step, the NET_TIER_MID_MOST
 * nearest at most every third, so that what a player is sent does not grow
 * without end with the crowd. The rules never see any of it. */
#define NET_TIER_NEAR 24.0f
#define NET_TIER_MID 48.0f
#define NET_TIER_NEAR_MOST 24
#define NET_TIER_MID_MOST 64
static int host_every(float d, float near, float mid) { return d <= near ? 1 : d <= mid ? 3 : 6; }
/* Whether thing number index, sent every [every] steps, has its turn now. */
static int host_turn(int every, int index) { return every <= 1 || (host.steps + (unsigned)index) % (unsigned)every == 0; }

/* What host_hide_far looks at, in the place the rules act in, as short
 * lists: the things that are there (alive, not empty) and the players
 * seated. Made once a send for each place (host_gather_place), else at
 * each call; the same answers either way, without going through every
 * slot again for every client. */
typedef struct {
    int16_t i;
    float x, z;
} HostThing;
static struct {
    int place; /* made for this place */
    int creature_n, night_n, drop_n, pickup_n, seat_n;
    HostThing creature[MAX_CREATURES], nocturne[MAX_NIGHT], drop[MAX_DROPS], pickup[MAX_PICKUPS];
    struct {
        int16_t i, dim;
        float x, z;
    } seat[MAX_PLAYERS];
} host_near;

static void host_near_make(void) {
    host_near.creature_n = host_near.night_n = host_near.drop_n = host_near.pickup_n = host_near.seat_n = 0;
    for (int i = 0; i < MAX_CREATURES; i++)
        if (creatures[i].alive) host_near.creature[host_near.creature_n++] = (HostThing){(int16_t)i, creatures[i].x, creatures[i].z};
    for (int i = 0; i < MAX_NIGHT; i++)
        if (night[i].alive) host_near.nocturne[host_near.night_n++] = (HostThing){(int16_t)i, night[i].x, night[i].z};
    for (int i = 0; i < MAX_DROPS; i++)
        if (drops[i].n) host_near.drop[host_near.drop_n++] = (HostThing){(int16_t)i, drops[i].x, drops[i].z};
    for (int i = 0; i < MAX_PICKUPS; i++)
        if (pickups[i].item != AIR) host_near.pickup[host_near.pickup_n++] = (HostThing){(int16_t)i, pickups[i].x, pickups[i].z};
    for (int i = 0; i < MAX_PLAYERS; i++)
        if (seats[i].used) {
            host_near.seat[host_near.seat_n].i = (int16_t)i;
            host_near.seat[host_near.seat_n].dim = (int16_t)seats[i].dim;
            host_near.seat[host_near.seat_n].x = seats[i].body.x;
            host_near.seat[host_near.seat_n++].z = seats[i].body.z;
        }
    host_near.place = here_i;
}

/* The rings for c's player among the others in its place (within reach):
 * each as far as its [most]th nearest player, if that is nearer. */
static void host_rings(const NetClient* c, float reach, int near_most, int mid_most, float* near, float* mid) {
    enum { BUCKETS = 64 }; /* the near rings, in steps of NET_TIER_MID / BUCKETS */
    int count[BUCKETS] = {0};
    if (!host_near_fresh || host_near.place != here_i) host_near_make(); /* the players as they are now */
    for (int k = 0; k < host_near.seat_n; k++) {
        if (host_near.seat[k].i == c->seat - seats || host_near.seat[k].dim != c->seat->dim) continue;
        float d = host_far_from(c, host_near.seat[k].x, host_near.seat[k].z);
        if (d > reach || d > NET_TIER_MID) continue;
        int b = (int)(d / NET_TIER_MID * BUCKETS);
        count[b < BUCKETS ? b : BUCKETS - 1]++;
    }
    *near = NET_TIER_NEAR;
    *mid = NET_TIER_MID;
    for (int b = 0, sum = 0; b < BUCKETS; b++) {
        sum += count[b];
        float edge = (b + 1) * (NET_TIER_MID / BUCKETS);
        if (sum >= near_most && edge < *near) *near = edge;
        if (sum >= mid_most && edge < *mid) *mid = edge;
    }
}

/* While a state is made for one client on top of its place's
 * (host_state_for): the blocks of it written for that client alone
 * (host_touched_blocks), and of those the ones that may differ from what
 * it has (host_own_blocks: not those only kept as it has them). */
static uint8_t *host_own_blocks, *host_touched_blocks;
static void host_mark(uint8_t* blocks, size_t off, size_t n) {
    if (!blocks || !n) return;
    for (size_t b = off / NET_BLOCK, e = (off + n - 1) / NET_BLOCK; b <= e; b++) blocks[b] = 1;
}
static void host_own(size_t off, size_t n) {
    host_mark(host_own_blocks, off, n);
    host_mark(host_touched_blocks, off, n);
}
/* n bytes of now at off: nothing, or as c last had them. */
static void hide_none(uint8_t* now, size_t off, size_t n) {
    memset(now + off, 0, n);
    host_own(off, n);
}
static void hide_keep(const NetClient* c, uint8_t* now, size_t off, size_t n) {
    memcpy(now + off, c->sent + off, n);
    host_mark(host_touched_blocks, off, n);
}

/* Creatures (a list of host_near): far ones none, the others in their turn. */
static int hide_creatures(NetClient* c, uint8_t* now, uint8_t* at, const HostThing* list, int count, float reach) {
    int hidden = 0;
    for (int k = 0; at && k < count; k++) {
        float d = host_far_from(c, list[k].x, list[k].z);
        size_t off = (size_t)(at - now) + list[k].i * sizeof(Creature);
        if (d > reach) {
            hide_none(now, off, sizeof(Creature));
            hidden++;
        } else if (!host_turn(host_every(d, NET_TIER_NEAR, NET_TIER_MID), list[k].i))
            hide_keep(c, now, off, sizeof(Creature));
    }
    return hidden;
}

static int host_hide_far(NetClient* c, uint8_t* now) {
    const float reach = net_reach(c->io.view_distance);
    if (!host_near_fresh || host_near.place != here_i) host_near_make();
    int hidden = hide_creatures(c, now, net_piece_in(now, creatures), host_near.creature, host_near.creature_n, reach);
    hidden += hide_creatures(c, now, net_piece_in(now, night), host_near.nocturne, host_near.night_n, reach);
    uint8_t* at = net_piece_in(now, drops);
    for (int k = 0; at && k < host_near.drop_n; k++)
        if (!at_home || host_far_from(c, host_near.drop[k].x, host_near.drop[k].z) > reach) { /* the world's only */
            hide_none(now, (size_t)(at - now) + host_near.drop[k].i * sizeof(Drop), sizeof(Drop));
            hidden++;
        }
    at = net_piece_in(now, pickups);
    for (int k = 0; at && k < host_near.pickup_n; k++)
        if (!in_world || host_far_from(c, host_near.pickup[k].x, host_near.pickup[k].z) > reach) {
            hide_none(now, (size_t)(at - now) + host_near.pickup[k].i * sizeof(Pickup), sizeof(Pickup));
            hidden++;
        }
    uint8_t* marks = net_piece_in(now, &net_hidden);
    if (!marks) return hidden;
    host_own((size_t)(marks - now), sizeof(NetHidden)); /* every mark is set below */
    uint8_t* seat_marks = marks + offsetof(NetHidden, seats);
    uint8_t* survivor_marks = marks + offsetof(NetHidden, survivors);
    at = net_piece_in(now, survivors);
    for (int i = 0; at && i < MAX_SURVIVORS; i++) {
        size_t off = (size_t)(at - now) + i * sizeof(Survivor);
        float d = i < survivor_count ? host_far_from(c, survivors[i].body.x, survivors[i].body.z) : 0;
        int far = i < survivor_count && d > reach;
        survivor_marks[i] = (uint8_t)far;
        if (far) hide_keep(c, now, off, sizeof(Survivor)), hidden++;
        else if (i < survivor_count && !host_turn(host_every(d, NET_TIER_NEAR, NET_TIER_MID), i))
            hide_keep(c, now, off, sizeof(Survivor)); /* its mark goes on as it is now */
    }
    uint8_t* people = net_people_in >= 0 ? now + net_people_in : NULL;
    float near_ring, mid_ring;
    host_rings(c, reach, NET_TIER_NEAR_MOST, NET_TIER_MID_MOST, &near_ring, &mid_ring);
    memset(seat_marks, 0, MAX_PLAYERS); /* a seat nobody sits in: not hidden */
    for (int k = 0; people && k < host_near.seat_n; k++) {
        int i = host_near.seat[k].i;
        int self = i == c->seat - seats, here = host_near.seat[k].dim == c->seat->dim;
        float d = !self && here ? host_far_from(c, host_near.seat[k].x, host_near.seat[k].z) : 0;
        int far = !self && (!here || d > reach);
        seat_marks[i] = (uint8_t)far;
        size_t off = (size_t)(people - now) + i * sizeof(SeatShown);
        /* This player's own record: the client has it whole in "you". A
         * far one: who, where (which place), in which group, whom they
         * invite go on; their body stays as it was sent. */
        if (self) hide_keep(c, now, off, sizeof(SeatShown));
        else if (far || !host_turn(host_every(d, near_ring, mid_ring), i)) {
            hide_keep(c, now, off + offsetof(SeatShown, body), sizeof(Player));
            hidden += far;
        }
    }
    return hidden;
}

static void host_send_near(NetClient* c) {
    float x = c->seat->body.x, z = c->seat->body.z, reach = net_reach(c->io.view_distance);
    int span = (int)(reach / CHUNK) + 2, pi = (int)floorf(x / CHUNK), pj = (int)floorf(z / CHUNK);
    int i0 = pi - span < 0 ? 0 : pi - span, i1 = pi + span >= CHUNKS ? CHUNKS - 1 : pi + span;
    int j0 = pj - span < 0 ? 0 : pj - span, j1 = pj + span >= CHUNKS ? CHUNKS - 1 : pj + span;
    for (int i = i0; i <= i1; i++)
        for (int j = j0; j <= j1; j++)
            if (c->has[i][j] == 2 && net_chunk_far(i, j, x, z) <= reach) host_send_chunk(c, i, j);
    for (int sent = 0; sent < NET_NEAR_AT_ONCE && c->conn.out.len - c->conn.out_sent < NET_NEAR_PENDING; sent++) {
        int best_i = -1, best_j = -1;
        float best = reach;
        for (int i = i0; i <= i1; i++)
            for (int j = j0; j <= j1; j++) {
                if (c->has[i][j]) continue;
                float d = net_chunk_far(i, j, x, z);
                if (d <= best) { best = d; best_i = i; best_j = j; }
            }
        if (best_i < 0) break;
        host_send_chunk(c, best_i, best_j);
    }
}

/* The record of wrong passwords from an address, or NULL; with make, one
 * is found for it (the one that has waited longest gives way). */
static WrongFrom* host_wrong(const char* from, int make) {
    WrongFrom *table = host.wrong, *oldest = &table[0];
    for (int i = 0; i < NET_WRONG; i++) {
        if (table[i].from[0] && !strcmp(table[i].from, from)) return &table[i];
        if (oldest->from[0] && (!table[i].from[0] || table[i].until < oldest->until)) oldest = &table[i]; /* a free one first */
    }
    if (!make) return NULL;
    memset(oldest, 0, sizeof *oldest);
    snprintf(oldest->from, sizeof oldest->from, "%s", from);
    return oldest;
}

/* Gives this game a password (an empty one: none), from now on: those
 * already in stay. Returns 0 when it could not be made. */
static int net_host_password(const char* password) {
    Secret made;
    if (password && strlen(password) > SECRET_MAX_PASSWORD) return 0;
    if (!secret_set(&made, password)) return 0;
    host.secret = made;
    return 1;
}

/* ---- Texture packs, at the host (texpacks.c) ---------------------------- */

#define NET_PACK_BYTES_AT_ONCE (16u << 10) /* to a client in one step, at least one picture: never enough to hold a state back */

/* Pack (from 0) as a table at its own width, read the first time it is sent. */
static const TextureTable* host_pack_table(int pack) {
    if (!host.pack_tables[pack] && (host.pack_tables[pack] = calloc(1, sizeof(TextureTable))))
        texture_table_read(host.pack_tables[pack], pack + 1, PACK_RESOLUTION_MOST);
    return host.pack_tables[pack];
}

static void host_pack_tables_free(void) {
    for (int i = 0; i < MAX_TEXTURE_PACKS; i++) {
        if (host.pack_tables[i]) texture_table_free(host.pack_tables[i]);
        free(host.pack_tables[i]);
        host.pack_tables[i] = NULL;
    }
}

/* How wide pack (from 0) goes to a player who shows at most most. */
static int host_pack_resolution(int pack, int most) {
    int r = texture_packs[pack].resolution;
    while (r > TEX && r > most) r /= 2;
    return r;
}

/* The world's packs, for client c: their names, how many pictures and
 * how wide, never the pictures, and whether the host locked one. */
static void host_packs_list(NetClient* c) {
    NetPacks list;
    memset(&list, 0, sizeof list);
    list.count = (uint8_t)texture_pack_count;
    list.locked = (uint8_t)host.pack_locked;
    for (int i = 0; i < texture_pack_count; i++) {
        snprintf(list.packs[i].name, sizeof list.packs[i].name, "%s", texture_packs[i].name);
        snprintf(list.packs[i].author, sizeof list.packs[i].author, "%s", texture_packs[i].author);
        list.packs[i].textures = (uint16_t)texture_packs[i].textures;
        list.packs[i].resolution = (uint16_t)texture_packs[i].resolution;
    }
    conn_send(&c->conn, MSG_PACKS, &list, NET_PACKS_HEAD + (size_t)texture_pack_count * sizeof(NetPackEntry));
}

/* Client c is shown pack (from 0; -1, or one there is not: the game's own
 * textures) from now on, as wide as it asked for at most: said at once,
 * its pictures a few at a time after (host_pack_trickle). A pack still
 * going to it is cut off. */
static void host_pack_begin(NetClient* c, int pack) {
    const TextureTable* t = pack >= 0 && pack < texture_pack_count ? host_pack_table(pack) : NULL;
    if (!t || !t->count) pack = -1;
    NetPackBegin b = {pack, pack >= 0 ? t->count : 0, pack >= 0 ? host_pack_resolution(pack, c->pack_most ? c->pack_most : TEX) : 0};
    conn_send(&c->conn, MSG_PACK, &b, sizeof b);
    c->pack_sending = pack + 1;
    c->pack_next = 0;
    c->pack_res = b.resolution;
}

/* The next pictures of the pack going to client c, made as wide as it
 * goes, while what it has yet to take is little: a pack never holds back
 * a state. */
static void host_pack_trickle(NetClient* c) {
    if (!c->pack_sending) return;
    const TextureTable* t = host.pack_tables[c->pack_sending - 1];
    static uint8_t msg[NET_PACK_NAME + PACK_RESOLUTION_MOST * PACK_RESOLUTION_MOST * 4];
    size_t sent = 0, size = NET_PACK_NAME + (size_t)c->pack_res * c->pack_res * 4;
    while (t && c->pack_next < t->count && (!sent || sent + size <= NET_PACK_BYTES_AT_ONCE)) {
        if (c->conn.out.len - c->conn.out_sent > NET_STATE_BACKLOG / 2) return;
        const PackTexture* pt = &t->tex[c->pack_next++];
        memset(msg, 0, NET_PACK_NAME);
        memcpy(msg, pt->name, sizeof pt->name);
        if (c->pack_res == t->resolution) memcpy(msg + NET_PACK_NAME, pt->px, size - NET_PACK_NAME);
        else texture_reduce(pt->px, t->resolution, msg + NET_PACK_NAME, c->pack_res);
        conn_send(&c->conn, MSG_PACK_TEXTURE, msg, size);
        sent += size;
    }
    if (!t || c->pack_next >= t->count) c->pack_sending = 0;
}

/* Everyone is shown pack (from 0) and nobody chooses another (lock), or
 * each chooses again (pack -1, or no lock). Everyone is told the list
 * again, so that their screens say it. The host's own screen shows what it
 * chose (host.pack_own, blocks.c). */
static void net_host_pack(int pack, int lock) {
    if (pack < -1 || pack >= texture_pack_count) pack = -1;
    int locked = lock && pack >= 0 ? pack + 1 : 0;
    if (locked == host.pack_locked) return;
    host.pack_locked = locked;
    if (locked) printf("blocks: everyone is shown the texture pack \"%s\"\n", texture_packs[pack].name);
    else printf("blocks: each player chooses their own textures again\n");
    if (!host.open) return;
    for (int k = 0; k < MAX_PLAYERS; k++) {
        NetClient* c = &host.clients[k];
        if (!c->seat || !c->sent || !c->conn.open) continue;
        host_packs_list(c);
        if (locked) host_pack_begin(c, pack);
    }
}

/* Client c asks for a pack of the list (-1: the game's own textures), no
 * wider than most. A locked game shows the one it locked, whatever is
 * asked: sent again only if it should go wider or narrower now. */
static void host_pack_asked(NetClient* c, const uint8_t* payload) {
    NetPackAsk a;
    memcpy(&a, payload, sizeof a);
    c->pack_most = pack_resolution_fits(a.most) ? a.most : TEX;
    if (host.pack_locked) {
        if (host_pack_resolution(host.pack_locked - 1, c->pack_most) != c->pack_res) host_pack_begin(c, host.pack_locked - 1);
        return;
    }
    host_pack_begin(c, a.pack);
}

static void host_hello(Game* gm, NetClient* c, const uint8_t* payload, size_t n);

/* A client answered the password's challenge: in, or told it was wrong.
 * Each wrong one from an address makes it wait longer before the next. */
static void host_proof(Game* gm, NetClient* c, const uint8_t* payload) {
    if (secret_check(&host.secret, c->nonce, payload, c->asked.id, payload + SECRET_NONCE)) {
        c->proved = 1;
        WrongFrom* w = host_wrong(c->from, 0);
        if (w) memset(w, 0, sizeof *w);
        host_hello(gm, c, (const uint8_t*)&c->asked, sizeof c->asked);
        return;
    }
    WrongFrom* w = host_wrong(c->from, 1);
    w->count++;
    w->until = now_ms() + (w->count < 3 ? 0 : w->count < 10 ? 5000 : 60000);
    uint32_t reason = NET_REFUSED_PASSWORD;
    conn_send(&c->conn, MSG_REFUSED, &reason, sizeof reason);
    conn_flush(&c->conn);
    printf("blocks: a wrong password from %s (%d so far)\n", c->from, w->count);
    c->conn.open = 0;
}

/* A client said hello: seat them and send the world, or say why not. */
static void host_hello(Game* gm, NetClient* c, const uint8_t* payload, size_t n) {
    NetHello h;
    uint32_t reason = 0, magic = 0, version = 0;
    if (n >= 8) { /* the magic and the protocol come first in every protocol's hello */
        memcpy(&magic, payload, 4);
        memcpy(&version, payload + 4, 4);
    }
    if (magic != NET_MAGIC || version != net_protocol()) reason = NET_REFUSED_VERSION;
    else if (n != sizeof h) reason = NET_REFUSED_HELLO;
    else memcpy(&h, payload, sizeof h);
    c->other_build = !reason && h.layout != net_layout(); /* the same protocol, another build: it is told how the state is laid out */
    if (!reason && !h.id) reason = NET_REFUSED_HELLO;
    if (!reason && net_host_banned(h.id) >= 0) reason = NET_REFUSED_BANNED;
    if (!reason && host.secret.set && !c->proved) {
        /* The game has a password: asked for before anything of the world is told. */
        WrongFrom* w = host_wrong(c->from, 0);
        if (c->challenged || (w && now_ms() < w->until) || !secret_random(c->nonce, sizeof c->nonce)) reason = NET_REFUSED_PASSWORD;
        else {
            NetChallenge ask = {host.secret.rounds, {0}, {0}};
            memcpy(ask.salt, host.secret.salt, sizeof ask.salt);
            memcpy(ask.nonce, c->nonce, sizeof ask.nonce);
            c->asked = h;
            c->challenged = 1;
            conn_send(&c->conn, MSG_CHALLENGE, &ask, sizeof ask);
            conn_flush(&c->conn);
            return;
        }
    }
    if (!reason) {
        /* A name is a few printable bytes; anything else becomes a plain one. */
        h.name[PLAYER_NAME - 1] = 0;
        for (char* p = h.name; *p; p++)
            if ((unsigned char)*p < 32 || *p == 127) *p = '?';
        if (!h.name[0]) snprintf(h.name, sizeof h.name, "Player");
        seat_name_unique(h.name, sizeof h.name, NULL); /* two phones named alike are told apart */
        memset(&c->io, 0, sizeof c->io);
        c->io.magic = IO_MAGIC;
        c->io.tips_seen = h.tips_seen;
        if (host.limit > 0 && seats_used() >= host.limit) reason = NET_REFUSED_FULL;
        else if (!(c->seat = game_join(gm, h.id, h.name, &c->io))) reason = NET_REFUSED_FULL;
    }
    if (reason) {
        if (reason == NET_REFUSED_VERSION && magic == NET_MAGIC && version >= 6) { /* it reads which version this is */
            NetRefusedVersion r = {reason, (uint32_t)net_update(), net_protocol()};
            conn_send(&c->conn, MSG_REFUSED, &r, sizeof r);
        } else conn_send(&c->conn, MSG_REFUSED, &reason, sizeof reason);
        conn_flush(&c->conn);
        printf("blocks: refused a player from %s (%u)\n", c->from, reason);
        c->conn.open = 0;
        return;
    }
    memset(c->input, 0, sizeof c->input); /* its first input changes everything from nothing */
    c->sent = calloc(1, net_state_size);
    if (!c->sent) {
        c->conn.open = 0;
        return;
    }
    int was = act_in(c->seat->dim); /* the place they are in: the world, for someone who just sat down */
    if (c->other_build) { /* another build: how this one's state is laid out, once, before the welcome */
        static NetBuf schema;
        net_schema_write(&schema);
        conn_send(&c->conn, MSG_SCHEMA, schema.data, schema.len);
        printf("blocks: %s plays update %d, laid out otherwise: told how the state is (%zu bytes)\n", h.name, (int)h.update, schema.len);
    }
    NetWelcome w = {(int32_t)(c->seat - seats), world_chunks, world_seed, creative, (int32_t)net_state_size, WY, WATER_LEVEL};
    conn_send(&c->conn, MSG_WELCOME, &w, sizeof w);
    host_mods_send(&c->conn); /* before any chunk: their blocks may be the mods' */
    host_send_place(c);
    host_packs_list(c); /* the world's texture packs, to choose from; a locked one comes on its own */
    if (host.pack_locked) host_pack_begin(c, host.pack_locked - 1);
    act_in(was);
}

/* Before the game's step: new clients, and what each one asks for. */
static void net_host_receive(Game* gm) {
    if (!host.open) return;
    for (;;) { /* whoever knocks */
        struct sockaddr_in addr;
        socklen_t len = sizeof addr;
        NetSocket s = accept(host.listener, (struct sockaddr*)&addr, &len);
        if (s == NET_NO_SOCKET) break;
        NetClient* c = NULL;
        for (int i = 0; i < MAX_PLAYERS && !c; i++)
            if (!host.clients[i].conn.open && !host.clients[i].seat) c = &host.clients[i];
        if (!c) { /* no room even to say hello */
            net_close_socket(s);
            continue;
        }
        conn_open(&c->conn, s);
        /* What the system keeps for this connection, at most: past it, what
         * waits is the host's own, which it can see and hold back. */
        int keep = NET_SEND_KEPT;
        setsockopt(s, SOL_SOCKET, SO_SNDBUF, (const char*)&keep, sizeof keep);
        c->since = now_ms();
        c->ping_ms = -1;
        snprintf(c->from, sizeof c->from, "%s", inet_ntoa(addr.sin_addr));
    }
    for (int i = 0; i < MAX_PLAYERS; i++) {
        NetClient* c = &host.clients[i];
        if (!c->conn.open) {
            if (c->seat || c->conn.sock != NET_NO_SOCKET) host_drop(gm, c, "the connection closed");
            continue;
        }
        if (c->leaving) { /* sent away: what they still say is read and dropped, until they hang up or time is up */
            conn_fill(&c->conn);
            c->conn.in.len = 0;
            c->conn.in_read = 0;
            if (!c->conn.open || now_ms() > c->leaving) host_drop(gm, c, "sent away");
            continue;
        }
        conn_fill(&c->conn);
        int type;
        const uint8_t* payload;
        size_t n;
        while (c->conn.open && conn_next(&c->conn, &type, &payload, &n)) {
            if (type == MSG_HELLO && !c->seat && !c->challenged) host_hello(gm, c, payload, n);
            else if (type == MSG_PROOF && !c->seat && c->challenged && !c->proved && n == SECRET_NONCE + SECRET_HASH) host_proof(gm, c, payload);
            else if (type == MSG_INPUT && c->seat) { /* what changed of what it asks for */
                if (!net_decode_delta(c->input, io_app_bytes(), payload, n)) c->conn.open = 0;
                else {
                    SharedIo* from = malloc(sizeof *from);
                    if (!from) c->conn.open = 0;
                    else {
                        memcpy(from, &c->io, sizeof *from);
                        io_app_unpack(from, c->input);
                        net_take_input(&c->io, from);
                        free(from);
                    }
                }
            }
            else if (type == MSG_SAY && c->seat && n == sizeof(NetSay)) host_said(c, payload);
            else if (type == MSG_VOICE_SAY && c->seat && n == sizeof(VoiceSaid)) host_voice_say(c, payload);
            else if (type == MSG_PING && n == sizeof(double)) conn_send(&c->conn, MSG_PONG, payload, n);
            else if (type == MSG_PONG && c->seat && n == sizeof(double)) c->ping_ms = net_pong(payload, c->ping_ms);
            else if (type == MSG_PACK_ASK && c->seat && n == sizeof(NetPackAsk)) host_pack_asked(c, payload);
            else if (type == MSG_PLAN_USE && c->seat) host_plan_use(c, payload, n);
            else if (type == MSG_PLAN_GIVE && c->seat) host_plan_give(c, payload, n);
            else c->conn.open = 0; /* not something a client of ours says */
        }
        if (c->conn.open && !c->seat && now_ms() - c->since > 10000) c->conn.open = 0; /* knocked and said nothing */
        if (!c->conn.open) host_drop(gm, c, "the connection closed");
    }
}

/* After the game's step: to every client, the chunks near its player
 * that it lacks or that changed, what was heard, and the state. */
/* Where a host's send goes, when it is measured (step_parts_on, a
 * server's WARDLIGHT_SERVER_STATS): ms over the steps since the last
 * net_send_parts_line. Nothing sent reads it. */
enum { SEND_CHUNKS, SEND_GATHER, SEND_STATE, SEND_OUT, SEND_PARTS };
static const char* const send_part_names[SEND_PARTS] = {"chunks", "gather", "states", "out"};
static double send_part_ms[SEND_PARTS];
static long send_parts_steps;

__attribute__((unused)) static void net_send_parts_line(char* out, size_t size) {
    size_t n = 0;
    out[0] = 0;
    if (send_parts_steps <= 0) return;
    double per = 1.0 / send_parts_steps;
    for (int p = 0; p < SEND_PARTS; p++)
        n += (size_t)snprintf(out + n, n < size ? size - n : 0, "%s%s %.3f", p ? ", " : "", send_part_names[p], send_part_ms[p] * per);
    memset(send_part_ms, 0, sizeof send_part_ms);
    send_parts_steps = 0;
}

/* The state of the place the rules act in (here_i), for every client
 * there alike, into host.now; and, against the one gathered before, which
 * blocks changed (stamped with this gather). Returns 0 without the memory
 * to keep it. */
static int host_gather_place(void) {
    int d = here_i;
    size_t n = net_state_size, blocks = net_blocks(n);
    if (!host.places[d].kept) {
        host.places[d].kept = malloc(n);
        host.places[d].stamp = malloc(blocks * sizeof(uint32_t));
        host.places[d].changed = malloc(blocks);
        if (!host.places[d].kept || !host.places[d].stamp || !host.places[d].changed) {
            free(host.places[d].kept), free(host.places[d].stamp), free(host.places[d].changed);
            host.places[d].kept = NULL, host.places[d].stamp = NULL, host.places[d].changed = NULL;
            return 0;
        }
        memset(host.places[d].kept, 0, n);
        for (size_t b = 0; b < blocks; b++) host.places[d].stamp[b] = host.gathers + 1; /* all of it changed */
    }
    double t = part_begin();
    static SharedIo none; /* each client's own goes on top */
    net_gather(host.now, &none);
    uint32_t gather = ++host.gathers;
    uint8_t *kept = host.places[d].kept, *now = host.now;
    uint32_t* stamp = host.places[d].stamp;
    uint8_t* changed = host.places[d].changed;
    for (size_t b = 0; b < blocks; b++) {
        size_t at = b * NET_BLOCK, len = n - at < NET_BLOCK ? n - at : NET_BLOCK;
        changed[b] = !(len == NET_BLOCK ? net_same64(kept + at, now + at) : !memcmp(kept + at, now + at, len));
        if (!changed[b]) continue;
        memcpy(kept + at, now + at, len);
        stamp[b] = gather;
    }
    host.places[d].before = host.places[d].gather;
    host.places[d].gather = gather;
    host.places[d].fresh = 1;
    host_near_make(); /* what is in it, for each client's host_hide_far */
    host_near_fresh = 1;
    host.now_place = d;
    if (step_parts_on) send_part_ms[SEND_GATHER] += now_ms() - t;
    return 1;
}

/* The state for client c, whose player the rules act for, made the whole
 * way: gathered for it alone, then what is far hidden. */
static void host_state_whole(NetClient* c, uint8_t* now) {
    net_you_are(c->seat);
    net_gather(now, &c->io);
    host.hidden += host_hide_far(c, now);
}

/* The state for c as a delta on what it has (c->sent, which becomes it),
 * into host.delta. Its place's state is gathered once a send (in
 * host.now); c's own blocks go on top of it (its seat, its io, what is
 * hidden from it), and only the blocks that may differ from c->sent are
 * compared: those that changed in the place since c's last state, and
 * those that were c's own, then or now. Then host.now is the place's again. */
static size_t host_state_for(NetClient* c) {
    int d = here_i;
    size_t n = net_state_size, blocks = net_blocks(n);
    if (host.check) { /* the whole way, from a copy of what c has */
        memcpy(host.check_sent, c->sent, n);
        long hidden = host.hidden;
        host_state_whole(c, host.check_now);
        host.hidden = hidden;
    }
    size_t size;
    if (!c->marked) c->marked = calloc(1, blocks);
    if (!c->marked || (!host.places[d].fresh && !host_gather_place())) { /* no memory for it: the whole way */
        host_state_whole(c, host.now);
        size = net_encode_delta(c->sent, host.now, n, host.delta);
        host.now_place = -1;
        c->sent_gather = 0;
    } else {
        if (host.now_place != d) memcpy(host.now, host.places[d].kept, n), host.now_place = d;
        uint8_t *own = host.marks, *touched = host.touched;
        memset(own, 0, blocks);
        memset(touched, 0, blocks);
        host_own_blocks = own, host_touched_blocks = touched;
        net_you_are(c->seat);
        uint8_t* you = net_piece_in(host.now, &net_you.id);
        if (you) {
            memcpy(you, &net_you.id, sizeof(Seat) - offsetof(Seat, id));
            host_own((size_t)(you - host.now), sizeof(Seat) - offsetof(Seat, id));
        }
        memcpy(host.now + n - IO_SIZE, &c->io, IO_SIZE);
        host_own(n - IO_SIZE, IO_SIZE);
        host.hidden += host_hide_far(c, host.now);
        host_own_blocks = host_touched_blocks = NULL;
        /* What may differ: what it wrote now but did not keep as c has it;
         * all it wrote last time (c has those bytes, the place may not);
         * and what changed in the place since c's last state, which was
         * mostly of the gather before (what that one changed), else
         * each block's last change. */
        const uint8_t* maybe = NULL;
        if (c->sent_gather && c->sent_place == d) {
            if (c->sent_gather == host.places[d].before) {
                const uint8_t* changed = host.places[d].changed;
                size_t b = 0;
                for (; b + 8 <= blocks; b += 8) {
                    uint64_t x, y, z;
                    memcpy(&x, own + b, 8), memcpy(&y, c->marked + b, 8), memcpy(&z, changed + b, 8);
                    x |= y | z;
                    memcpy(host.maybe + b, &x, 8);
                }
                for (; b < blocks; b++) host.maybe[b] = own[b] | c->marked[b] | changed[b];
            } else {
                const uint32_t* stamp = host.places[d].stamp;
                for (size_t b = 0; b < blocks; b++) host.maybe[b] = own[b] | c->marked[b] | (stamp[b] > c->sent_gather);
            }
            maybe = host.maybe;
        }
        size = net_encode_delta_known(c->sent, host.now, n, host.delta, maybe);
        const uint8_t* kept = host.places[d].kept;
        for (size_t b = 0; b < blocks; b++)
            if (touched[b]) {
                size_t at = b * NET_BLOCK;
                memcpy(host.now + at, kept + at, n - at < NET_BLOCK ? n - at : NET_BLOCK);
            }
        memcpy(c->marked, touched, blocks);
        c->sent_place = d;
        c->sent_gather = host.places[d].gather;
    }
    if (host.check) {
        size_t whole = net_encode_delta(host.check_sent, host.check_now, n, host.check_delta);
        host.checked++;
        if (whole != size || memcmp(host.check_delta, host.delta, size) || memcmp(host.check_sent, c->sent, n)) {
            if (!host.check_differed) printf("blocks: send check: the state for %s differed (%zu bytes against %zu)\n", c->seat->name, size, whole);
            host.check_differed++;
        }
    }
    return size;
}

static void net_host_send(Game* gm) {
    if (host.away_said) printf("blocks: going on; the others will see it\n");
    host.away_said = 0; /* this state says the game goes on */
    lan_say(seats_used(), host.limit ? host.limit : MAX_PLAYERS, host.secret.set); /* who may join, for the local network */
    if (!host.open) return;
    Seat* acting = me;
    int was = here_i;
    /* A player who is in another place than their client has (the other
     * side, or back; a place made anew): the client is told, and has none
     * of its chunks yet. */
    for (int k = 0; k < MAX_PLAYERS; k++) {
        NetClient* c = &host.clients[k];
        if (!c->seat || !c->sent || !c->conn.open || (c->dim == c->seat->dim && c->born == dims[c->dim].born)) continue;
        act_in(c->seat->dim);
        int32_t place[3] = {world_chunks, WY, WATER_LEVEL}; /* its side, and from protocol 13 its height and its sea */
        conn_send(&c->conn, MSG_WORLD, place, sizeof place);
        memset(c->placed_told, 0, sizeof c->placed_told); /* it forgets the plans put in the world it was told */
        host_send_place(c);
    }
    /* The chunks that changed in each place: whoever has one has it as it was. */
    for (int d = 0; d < MAX_DIMS; d++) {
        if (!dims[d].used) continue;
        act_in(d);
        for (int i = 0; i < CHUNKS; i++)
            for (int j = 0; j < CHUNKS; j++) {
                if (!slot_seen(this_dim, i, j)->news) continue;
                slot_for(this_dim, i, j)->news = 0;
                for (int k = 0; k < MAX_PLAYERS; k++)
                    if (host.clients[k].seat && host.clients[k].sent && host.clients[k].dim == d && host.clients[k].has[i][j])
                        host.clients[k].has[i][j] = 2;
            }
    }
    double t = part_begin();
    for (int k = 0; k < MAX_PLAYERS; k++) {
        NetClient* c = &host.clients[k];
        if (!c->seat || !c->sent || !c->conn.open) continue;
        act_in(c->dim);
        host_send_near(c);
    }
    if (step_parts_on) send_part_ms[SEND_CHUNKS] += now_ms() - t, send_parts_steps++;
    int sent_states = 0;
    host.steps++;
    host_plan_offers_step();
    net_people_make();
    host_stale(); /* each place is gathered anew, once, for its first client */
    for (int k = 0; k < MAX_PLAYERS; k++) {
        NetClient* c = &host.clients[k];
        if (!c->seat || !c->sent || !c->conn.open) continue;
        if (c->events.len) {
            conn_send(&c->conn, MSG_EVENTS, c->events.data, c->events.len);
            c->events.len = 0;
        }
        net_ping(&c->conn, &c->ping_at);
        host_pack_trickle(c);
        host_mod_sound_trickle(&c->conn, &c->mod_sound_next);
        host_placed_trickle(c);
        /* Still sending what was asked before (a slow way there, or a phone
         * in a pocket): no new state is piled on. It is a change on the one
         * last queued, so the next that goes says all that happened; and
         * whoever comes back gets now, not minutes of then. */
        if (c->conn.out.len - c->conn.out_sent > NET_STATE_BACKLOG) {
            host.held_back++;
            conn_flush(&c->conn);
            if (!c->conn.open) host_drop(gm, c, "it fell behind or broke");
            continue;
        }
        double t0 = part_begin(), gathered = send_part_ms[SEND_GATHER];
        game_for(gm, c->seat); /* the state as it is where this player is */
        size_t size = host_state_for(c);
        double t3 = part_begin();
        conn_send(&c->conn, MSG_STATE, host.delta, size);
        host.state_bytes += (double)size;
        sent_states = 1;
        conn_flush(&c->conn);
        if (step_parts_on) {
            double t4 = now_ms();
            send_part_ms[SEND_STATE] += t3 - t0 - (send_part_ms[SEND_GATHER] - gathered), send_part_ms[SEND_OUT] += t4 - t3;
        }
        if (!c->conn.open) host_drop(gm, c, "it fell behind or broke");
    }
    net_count.states += sent_states;
    host_stale(); /* what was gathered holds for this send only */
    me = acting;
    game_at(gm, was);
}

static int net_host_players(void) {
    int n = 0;
    for (int k = 0; k < MAX_PLAYERS; k++) n += host.clients[k].seat != NULL;
    return n;
}

/* While this game stands still (Android with the app in the background):
 * the clients are told once, and stop sending their asks until its next
 * state, which says it is back. */
static void net_host_idle(void) {
    if (!host.open) return;
    uint32_t why = NET_AWAY_PAUSED;
    for (int k = 0; k < MAX_PLAYERS; k++) {
        NetClient* c = &host.clients[k];
        if (!c->seat || !c->sent || !c->conn.open) continue;
        if (!host.away_said) conn_send(&c->conn, MSG_AWAY, &why, sizeof why);
        conn_flush(&c->conn);
    }
    if (!host.away_said) printf("blocks: standing still; the others were told\n");
    host.away_said = 1;
}

static void net_host_stop(Game* gm) {
    lan_say_stop();
    reset_plan_offers();
    land_tell = NULL;
    land_host_seat = NULL;
    if (!host.open) return;
    printf("blocks: the states sent took %.0f KB; %ld times something far from a player was not sent\n", host.state_bytes / 1024,
           host.hidden);
    /* Everyone is told the game closed, and the connections are closed
     * gently, so that the word is read before the door shuts. */
    uint32_t why = NET_REFUSED_CLOSED;
    int told = 0;
    for (int k = 0; k < MAX_PLAYERS; k++) {
        NetClient* c = &host.clients[k];
        if (!c->seat || !c->conn.open) continue;
        conn_send(&c->conn, MSG_REFUSED, &why, sizeof why);
        conn_flush(&c->conn);
        shutdown(c->conn.sock, NET_SHUT_WRITE);
        told++;
    }
    for (int wait = 0; told && wait < 20; wait++) { /* up to a second for them to hang up */
        told = 0;
        for (int k = 0; k < MAX_PLAYERS; k++) {
            NetClient* c = &host.clients[k];
            if (!c->seat || !c->conn.open) continue;
            conn_fill(&c->conn);
            c->conn.in.len = 0;
            c->conn.in_read = 0;
            told += c->conn.open;
        }
        if (told) net_wait(host.listener, 0, 50);
    }
    for (int k = 0; k < MAX_PLAYERS; k++)
        if (host.clients[k].conn.open || host.clients[k].seat) host_drop(gm, &host.clients[k], "the game closed");
    net_close_socket(host.listener);
    if (host.check)
        printf("blocks: send check: %ld states made both ways, %ld differed\n", host.checked, host.check_differed);
    free(host.now);
    free(host.delta);
    free(host.marks);
    free(host.check_sent);
    free(host.check_now);
    free(host.check_delta);
    if (!mod_sounds_told) mod_sounds_clear(); /* decoded for whoever joined */
    for (int d = 0; d < MAX_DIMS; d++) free(host.places[d].kept), free(host.places[d].stamp), free(host.places[d].changed);
    host_pack_tables_free();
    memset(&host, 0, sizeof host);
}

/* ---- A client ----------------------------------------------------------- */

#define HOST_QUIET_MS 2000.0      /* no state for this long: say there is no word from the host */
#define HOST_GONE_MS 30000.0      /* ...and for this long, unsaid: it is gone */
#define HOST_AWAY_GONE_MS 180000.0 /* stepped away, and not back for this long: it is gone */

/* What a joined game knows of its host at now (ms): HOST_WORD_* for the
 * screen, and NET_ENDED_LOST in *ended once it is no use waiting. */
enum { HOST_WORD_HERE, HOST_WORD_AWAY, HOST_WORD_QUIET };
static int host_word_at(double now, double heard_at, int stepped, double away_at, int* ended) {
    if (stepped) {
        if (now - away_at > HOST_AWAY_GONE_MS) *ended = NET_ENDED_LOST;
        return HOST_WORD_AWAY;
    }
    if (now - heard_at > HOST_GONE_MS) *ended = NET_ENDED_LOST;
    return now - heard_at > HOST_QUIET_MS ? HOST_WORD_QUIET : HOST_WORD_HERE;
}

/* Why a host refused or sent this player away, in plain words. */
static const char* net_refused_why(uint32_t reason) {
    switch (reason) {
    case NET_REFUSED_VERSION: return "the host runs another version of the game";
    case NET_REFUSED_FULL: return "the host has no room for another player";
    case NET_REFUSED_BANNED: return "the host does not let this player in";
    case NET_REFUSED_KICKED: return "the host sent this player away";
    case NET_REFUSED_PASSWORD: return "the password is wrong";
    case NET_REFUSED_CLOSED: return "the host closed the game";
    default: return "the host did not take the greeting (an older version greets otherwise)";
    }
}

static struct {
    int open;
    NetConn conn;
    int seat;
    uint8_t* state;
    int chunks_got, states_got;
    /* The chunks of the place the player is in that the host has sent:
     * those near where the player has been. The others are not known here
     * (they read as air, and are not drawn: client_chunk_ready). */
    uint8_t has[MAX_CHUNKS][MAX_CHUNKS];
    int view; /* how far this player's screen shows, in blocks: the host sends the chunks that near (net_reach) */
    Game* gm; /* the game the host's state becomes */
    int challenged; /* asked for the password once already */
    int host_away;  /* the host said it stands still, and has not stepped since */
    double away_at, heard_at; /* when it said so; when its last state came (ms) */
    int ended;      /* how the game ended: NET_ENDED_* */
    const char* error; /* why it ended, in plain words */
    double ping_at, ping_ms; /* when the host was last asked to answer, and how long the last answer took (ms; -1: none yet) */
    size_t state_size; /* the host's state: this build's, or as the host's description says (net_plan) */
    uint8_t input_sent[IO_SIZE]; /* the io_app bytes the host has from this player (io_app_pack): the next input is what differs */
} client;

/* This player's say aloud: to the host when joined, to those near when
 * hosting (the game, each frame, with what voice_said_take gave). */
static void net_voice_say(VoiceSaid* s) {
    if (client.open) conn_send(&client.conn, MSG_VOICE_SAY, s, sizeof *s);
    else if (host.open && host.local) host_voice_said(host.local, s);
}

/* ---- Plans, at a client (the build mode, stage 5) ----------------------- */

/* The build mode's notices this game gives its own player about their
 * notebook, which is theirs, here (a joined game: kept, renamed, thrown
 * out, no room); the host's (Seat.build_said) are told as they come. */
static int build_said_here, build_said_here_n;
static int build_said_host_at; /* the host's count when the last of ours was given */
static void build_tell_here(int said) {
    build_said_here = said;
    build_said_here_n++;
    build_said_host_at = me->build_said_n;
}
/* The last notice for this player's screen, the host's or ours, whichever
 * came last; *count goes up by one with each (Seat.build_said_n and ours). */
static int build_said_shown(int* count) {
    *count = me->build_said_n + build_said_here_n;
    return build_said_here_n && me->build_said_n == build_said_host_at ? build_said_here : me->build_said;
}

/* The host sent this player's copy for their own notebook (MSG_PLAN_KEEP):
 * kept only if it decodes as a plan, within a plan's size; the notebook
 * says whether it had room. Returns 0 when it made no sense. */
static int net_plan_keep_take(const uint8_t* data, size_t n) {
    Plan p = {0};
    int ok = n && n <= PLAN_BYTES_MOST && plan_decode(data, n, &p);
    plan_clear(&p);
    if (!ok) return 0;
    build_tell_here(notebook_keep(me->id, data, n) >= 0 ? BUILD_SAID_SAVED : BUILD_SAID_FULL);
    return 1;
}

/* A plan put in the world near this player, or one taken away (MSG_PLACED):
 * kept in placed[] as the host told it, only in memory, for the screen to
 * draw (the draft, what is still to build). One that does not hold
 * together, or does not fit where the player is, is left out (placed_set).
 * Returns 0 when it made no sense. */
static int net_placed_take(const uint8_t* data, size_t n) {
    NetPlaced h;
    if (n < sizeof h) return 0;
    memcpy(&h, data, sizeof h);
    if (h.slot < 0 || h.slot >= PLACED_MOST || h.size != n - sizeof h) return 0;
    if (!placed_set(h.slot, h.mine ? me->id : 0, h.x, h.y, h.z, data + sizeof h, h.size)) {
        placed_set(h.slot, 0, 0, 0, 0, NULL, 0);
        return 0;
    }
    return 1;
}
static void net_placed_forget(void) {
    for (int i = 0; i < PLACED_MOST; i++)
        if (placed[i].plan) placed_set(i, 0, 0, 0, 0, NULL, 0);
}

/* What a joined player tells their notebook (SAY_PLAN): it is theirs,
 * here. Keeping the copy asks the host for it ("s<name>": MSG_PLAN_KEEP
 * comes back); taking a plan out sends it to the host as data
 * (MSG_PLAN_USE), which makes it their copy; naming and throwing out are
 * done here. */
static void net_plan_said(const char* text) {
    if (!text) return;
    if (text[0] == 's') {
        NetSay say;
        memset(&say, 0, sizeof say);
        say.kind = SAY_PLAN;
        snprintf(say.text, sizeof say.text, "%s", text);
        conn_send(&client.conn, MSG_SAY, &say, sizeof say);
        return;
    }
    if ((text[0] == 'a' || text[0] == 'r') && !text[1]) { /* the plan offered to them: taken or refused, at the host */
        NetSay say;
        memset(&say, 0, sizeof say);
        say.kind = SAY_PLAN;
        snprintf(say.text, sizeof say.text, "%s", text);
        conn_send(&client.conn, MSG_SAY, &say, sizeof say);
        return;
    }
    int i;
    if (sscanf(text + 1, "%d", &i) != 1) return;
    if (text[0] == 'g') { /* one of theirs, offered to another: "g<i>:<name>" */
        const char* colon = strchr(text, ':');
        uint8_t* data = NULL;
        size_t size = colon && sscanf(text + 1, "%d", &i) == 1 ? notebook_use_bytes(me->id, i, &data) : 0;
        uint8_t* msg = size ? malloc(sizeof(NetPlanGive) + size) : NULL;
        if (msg) {
            NetPlanGive g;
            memset(&g, 0, sizeof g);
            snprintf(g.to, sizeof g.to, "%s", colon + 1);
            memcpy(msg, &g, sizeof g);
            memcpy(msg + sizeof g, data, size);
            conn_send(&client.conn, MSG_PLAN_GIVE, msg, sizeof g + size);
        }
        free(msg);
        free(data);
        return;
    }
    if (text[0] == 'u') { /* its mod blocks, kept by name, as this host's (notebook_use_bytes) */
        uint8_t* data;
        size_t size = notebook_use_bytes(me->id, i, &data);
        if (size) conn_send(&client.conn, MSG_PLAN_USE, data, size);
        free(data);
        return;
    }
    int said = me->build_said, said_n = me->build_said_n; /* the seat's are the host's */
    int ok = build_notebook_said(me, text);
    me->build_said = said, me->build_said_n = said_n;
    if (ok && text[0] == 'd') build_tell_here(BUILD_SAID_DROPPED);
}

/* The host's texture packs, at a client: its list, the one asked for, the
 * one coming (checked picture by picture) and the one shown, which is
 * texture_table (texpacks.c). Only in memory, and gone with the game
 * (net_pack_forget). */
static struct {
    int count, locked;          /* the host's list; locked: the pack everyone is shown, from 1 */
    NetPackEntry list[MAX_TEXTURE_PACKS];
    int listed;                 /* the list came once (the choice kept for this server was asked) */
    int asked, most_told;       /* the pack asked for last (from 1; 0 the game's); how wide it said its screen shows */
    int coming, expect, got, resolution; /* the pack on its way (from 1; 0: none), its pictures, those come, how wide */
    int left_out;               /* of those, pictures this game has no layer for, or given twice: not used */
    uint8_t had[PACK_TEXTURES]; /* the layers it has given */
    TextureTable* in;           /* what came of it */
    int shown;                  /* the pack shown, from 1 (0: the game's own textures) */
    const char* refused;        /* why the last one was not taken, if it was not */
    unsigned told;              /* goes up when any of this changed, for the screens */
    unsigned turn;              /* goes up when texture_table changed, for the drawing */
    char server[128];           /* the address joined: the choice is kept for it (net_pack_keep) */
} net_pack;

/* How wide a picture this screen shows, by its graphics quality
 * (SharedIo.graphics_quality, mesh.c: 0 light, 1 medium, 2 fine): what it
 * asks a host for at most. */
static int net_pack_most(int quality) { return quality <= 0 ? 16 : quality == 1 ? 32 : PACK_RESOLUTION_MOST; }

/* The game's own textures, nothing asked: a game starts or ends. A pack
 * of this machine's never stands in another's game. */
static void net_pack_forget(void) {
    unsigned turn = net_pack.turn;
    if (net_pack.in) texture_table_free(net_pack.in);
    free(net_pack.in);
    memset(&net_pack, 0, sizeof net_pack);
    texture_table_clear();
    net_pack.turn = turn + 1;
}

/* Where the choice of each server is kept: WARDLIGHT_SERVER_PACKS (the
 * app's), else beside the PC's settings. "" where nothing keeps it. */
static const char* net_pack_kept_path(void) {
    static char path[4300];
    const char* given = getenv("WARDLIGHT_SERVER_PACKS");
    const char* settings = getenv("WARDLIGHT_SETTINGS");
    if (given && *given) snprintf(path, sizeof path, "%s", given);
    else if (settings && *settings) snprintf(path, sizeof path, "%s.servers", settings);
    else path[0] = 0;
    return path;
}

/* The pack name kept for server (out: "" the game's own, or none kept).
 * Returns 1 if one was kept. A line is the server, a tab, the pack's name. */
static int net_pack_kept(const char* server, char* out, size_t size) {
    out[0] = 0;
    const char* path = net_pack_kept_path();
    FILE* f = path[0] ? fopen(path, "r") : NULL;
    char line[256];
    int found = 0;
    while (f && !found && fgets(line, sizeof line, f)) {
        char* tab = strchr(line, '\t');
        if (!tab) continue;
        *tab = 0;
        if (strcmp(line, server)) continue;
        tab[1 + strcspn(tab + 1, "\r\n")] = 0;
        snprintf(out, size, "%.47s", tab + 1);
        found = 1;
    }
    if (f) fclose(f);
    return found;
}

/* Keeps name ("" the game's own) as this server's choice, first in the
 * file; the 64 latest servers are kept. */
static void net_pack_keep(const char* server, const char* name) {
    const char* path = net_pack_kept_path();
    if (!path[0] || !server[0]) return;
    static char lines[64][256];
    int n = 0;
    FILE* f = fopen(path, "r");
    char line[256];
    while (f && n < 63 && fgets(line, sizeof line, f)) {
        char* tab = strchr(line, '\t');
        if (!tab || ((size_t)(tab - line) == strlen(server) && !strncmp(line, server, strlen(server)))) continue;
        snprintf(lines[n++], sizeof lines[0], "%s", line);
    }
    if (f) fclose(f);
    if (!(f = fopen(path, "w"))) return;
    fprintf(f, "%s\t%s\n", server, name);
    for (int i = 0; i < n; i++) fputs(lines[i], f);
    fclose(f);
}

/* A pack that does not fit what the host listed is not taken: the game's
 * own textures stay, and the game goes on. */
static void net_pack_refuse(const char* why) {
    printf("blocks: the host's texture pack was not taken: %s\n", why);
    if (net_pack.in) texture_table_free(net_pack.in);
    free(net_pack.in);
    net_pack.in = NULL;
    net_pack.coming = net_pack.expect = net_pack.got = 0;
    net_pack.refused = why;
    if (net_pack.shown) {
        texture_table_clear();
        net_pack.turn++;
    }
    net_pack.shown = 0;
    net_pack.told++;
}

/* This player asks for a pack of the host's list (from 0; -1: the game's
 * own textures), no wider than its screen shows; with keep, it is kept as
 * this server's choice. A host that locked one is still told how wide. */
static void net_pack_ask(int pack, int most, int keep) {
    if (!client.open && !client.state) return;
    if (pack < -1 || pack >= net_pack.count) pack = -1;
    if (keep && !net_pack.locked) net_pack_keep(net_pack.server, pack >= 0 ? net_pack.list[pack].name : "");
    if (!net_pack.locked) net_pack.asked = pack + 1;
    net_pack.most_told = most;
    net_pack.told++;
    NetPackAsk ask = {net_pack.locked ? -1 : pack, most};
    conn_send(&client.conn, MSG_PACK_ASK, &ask, sizeof ask);
}

/* The host's list, checked: no more than MAX_TEXTURE_PACKS packs, each with
 * pictures (no more than there are layers) of a width a pack may have,
 * names cleaned. One that does not fit is not taken (none to choose from).
 * The first time, the choice kept for this server is asked for. */
static void net_pack_list(const uint8_t* payload, size_t n, int most) {
    NetPacks list;
    memset(&list, 0, sizeof list);
    if (n >= NET_PACKS_HEAD) memcpy(&list, payload, NET_PACKS_HEAD);
    int ok = n >= NET_PACKS_HEAD && list.count <= MAX_TEXTURE_PACKS && n == NET_PACKS_HEAD + list.count * sizeof(NetPackEntry) &&
             list.locked <= list.count;
    if (ok) memcpy(list.packs, payload + NET_PACKS_HEAD, n - NET_PACKS_HEAD);
    for (int i = 0; ok && i < list.count; i++)
        ok = list.packs[i].textures <= PACK_TEXTURES && pack_resolution_fits(list.packs[i].resolution);
    if (!ok) {
        printf("blocks: the host's list of texture packs makes no sense: none to choose\n");
        memset(&list, 0, sizeof list);
    }
    net_pack.count = list.count;
    net_pack.locked = list.locked;
    for (int i = 0; i < list.count; i++) {
        net_pack.list[i] = list.packs[i];
        char clean[48];
        net_pack.list[i].name[sizeof clean - 1] = 0;
        pack_text(clean, sizeof clean, net_pack.list[i].name);
        snprintf(net_pack.list[i].name, sizeof net_pack.list[i].name, "%s", clean);
        net_pack.list[i].author[sizeof clean - 1] = 0;
        pack_text(clean, sizeof clean, net_pack.list[i].author);
        snprintf(net_pack.list[i].author, sizeof net_pack.list[i].author, "%s", clean);
    }
    net_pack.told++;
    if (net_pack.listed) return;
    net_pack.listed = 1;
    char kept[48];
    int pack = -1;
    if (net_pack_kept(net_pack.server, kept, sizeof kept))
        for (int i = 0; i < net_pack.count; i++)
            if (kept[0] && !strcmp(net_pack.list[i].name, kept)) pack = i;
    net_pack_ask(pack, most, 0); /* even none: the host learns how wide this screen shows */
}

/* The host says which pack this player is shown from now on: one of the
 * list, with no more pictures than it said, as wide as the pack or less,
 * and no wider than this player asked. */
static void net_pack_begin(const uint8_t* payload) {
    NetPackBegin b;
    memcpy(&b, payload, sizeof b);
    if (net_pack.in) texture_table_free(net_pack.in);
    free(net_pack.in);
    net_pack.in = NULL;
    net_pack.coming = net_pack.expect = net_pack.got = net_pack.left_out = 0;
    net_pack.refused = NULL;
    memset(net_pack.had, 0, sizeof net_pack.had);
    if (b.pack == -1 && b.count == 0) { /* the game's own */
        if (net_pack.shown) {
            printf("blocks: shown the game's own textures\n");
            texture_table_clear();
            net_pack.turn++;
        }
        net_pack.shown = 0;
        net_pack.told++;
        return;
    }
    int most = net_pack.most_told ? net_pack.most_told : TEX;
    if (b.pack < 0 || b.pack >= net_pack.count || b.count < 1 || b.count > net_pack.list[b.pack].textures) {
        net_pack_refuse("it is not one of those listed");
        return;
    }
    if (!pack_resolution_fits(b.resolution) || b.resolution > net_pack.list[b.pack].resolution || b.resolution > most) {
        net_pack_refuse("its pictures are not as wide as was agreed");
        return;
    }
    if (!(net_pack.in = calloc(1, sizeof *net_pack.in))) {
        net_pack_refuse("no memory for it");
        return;
    }
    snprintf(net_pack.in->pack, sizeof net_pack.in->pack, "%s", net_pack.list[b.pack].name);
    snprintf(net_pack.in->author, sizeof net_pack.in->author, "%s", net_pack.list[b.pack].author);
    net_pack.in->resolution = b.resolution;
    net_pack.coming = b.pack + 1;
    net_pack.expect = b.count;
    net_pack.resolution = b.resolution;
    net_pack.told++;
}

/* One picture of the pack coming: exactly as big as its width says, and
 * no more than the pack said. One whose name is not of a layer this game
 * has, or given twice, is left out (the rest still go where they go). Once
 * all have come, it is shown. */
static void net_pack_texture(const uint8_t* payload, size_t n) {
    if (!net_pack.coming) return; /* the rest of one not taken, or of one asked for before */
    size_t size = NET_PACK_NAME + (size_t)net_pack.resolution * net_pack.resolution * 4;
    if (n != size) {
        net_pack_refuse("a picture of the wrong size");
        return;
    }
    if (net_pack.got >= net_pack.expect) {
        net_pack_refuse("more pictures than it has");
        return;
    }
    net_pack.got++;
    char name[NET_PACK_NAME];
    memcpy(name, payload, sizeof name);
    int l = memchr(name, 0, sizeof name) ? texture_layer(name) : -1;
    if (l < 0 || l >= PACK_TEXTURES || net_pack.had[l]) {
        if (!net_pack.left_out++) printf("blocks: a picture of the host's texture pack was left out: no such layer here, or given twice\n");
    } else {
        PackTexture* t = &net_pack.in->tex[net_pack.in->count];
        if (!(t->px = malloc(size - NET_PACK_NAME))) {
            net_pack_refuse("no memory for it");
            return;
        }
        net_pack.had[l] = 1;
        memcpy(t->name, name, sizeof t->name);
        memcpy(t->px, payload + NET_PACK_NAME, size - NET_PACK_NAME);
        net_pack.in->count++;
    }
    if (net_pack.got < net_pack.expect) return;
    texture_table_clear();
    texture_table = *net_pack.in; /* the pictures are the table's now */
    free(net_pack.in);
    net_pack.in = NULL;
    net_pack.shown = net_pack.coming;
    net_pack.coming = 0;
    net_pack.turn++;
    net_pack.told++;
    printf("blocks: shown the host's texture pack \"%s\", %d pictures %d wide (%d left out)\n", texture_table.pack, texture_table.count,
           texture_table.resolution, net_pack.left_out);
}

#define TEXPACK_ASK_LOCK 256

static int net_packs_seen; /* the last pack_asks taken: set anew as each game starts (net_packs_start) */

/* Each frame: what this player asked for of the texture packs (SharedIo
 * pack_asks, pack_ask). Joined: asked of the host, and asked again when
 * the graphics quality changes how wide a picture it shows. Hosting: the
 * host's own choice is SharedIo.texture_pack, as playing alone (the
 * settings choose it too); with lock everyone is shown it, and a lock
 * follows the host's choice. */
static void net_packs_choose(SharedIo* io) {
    int most = net_pack_most(io->graphics_quality);
    int asked = io->pack_asks != net_packs_seen;
    net_packs_seen = io->pack_asks;
    int pack = (io->pack_ask & 255) - 1, lock = (io->pack_ask & TEXPACK_ASK_LOCK) != 0;
    if (client.open) {
        if (asked) net_pack_ask(pack, most, 1);
        else if (net_pack.listed && most != net_pack.most_told) net_pack_ask(net_pack.asked - 1, most, 0);
        return;
    }
    if (asked) {
        io->texture_pack = (int8_t)(pack + 1);
        net_host_pack(pack, lock);
    } else if (host.pack_locked && io->texture_pack != host.pack_locked)
        net_host_pack(io->texture_pack - 1, 1);
    host.pack_own = io->texture_pack >= 0 && io->texture_pack <= texture_pack_count ? io->texture_pack : 0;
}

/* A game starts: nothing asked yet (the process may have played another
 * game before, on a phone). */
static void net_packs_start(const SharedIo* io) {
    net_packs_seen = io->pack_asks;
    host.pack_own = host.pack_locked = 0;
}

/* The packs to choose from as this player sees them, for a screen
 * (NativeGame.packsView): a version byte (2), how many, the one shown and
 * the one locked (from 1; 0 none), how it goes (0: shown; 1: on its way;
 * 2: the last was not taken), this game's part (0 alone, 1 the host, 2
 * joined) and the one asked for (from 1); then for each its name and author
 * (48 bytes each, ending in zero), its pictures and their width (16 bits
 * each). */
#define PACKS_VIEW_HEAD 8
#define PACKS_VIEW_SIZE (PACKS_VIEW_HEAD + MAX_TEXTURE_PACKS * (int)sizeof(NetPackEntry))
static int net_packs_view(uint8_t* out) {
    memset(out, 0, PACKS_VIEW_SIZE);
    out[0] = 2;
    uint8_t* e = out + PACKS_VIEW_HEAD;
    if (client.open) {
        out[1] = (uint8_t)net_pack.count;
        out[2] = (uint8_t)net_pack.shown;
        out[3] = (uint8_t)net_pack.locked;
        out[4] = net_pack.coming ? 1 : net_pack.refused ? 2 : 0;
        out[5] = 2;
        out[6] = (uint8_t)net_pack.asked;
        memcpy(e, net_pack.list, (size_t)net_pack.count * sizeof(NetPackEntry));
    } else {
        out[1] = (uint8_t)texture_pack_count;
        out[2] = out[6] = (uint8_t)host.pack_own;
        out[3] = (uint8_t)host.pack_locked;
        out[5] = host.open ? 1 : 0;
        for (int i = 0; i < texture_pack_count; i++, e += sizeof(NetPackEntry)) {
            NetPackEntry entry;
            memset(&entry, 0, sizeof entry);
            snprintf(entry.name, sizeof entry.name, "%s", texture_packs[i].name);
            snprintf(entry.author, sizeof entry.author, "%s", texture_packs[i].author);
            entry.textures = (uint16_t)texture_packs[i].textures;
            entry.resolution = (uint16_t)texture_packs[i].resolution;
            memcpy(e, &entry, sizeof entry);
        }
    }
    return PACKS_VIEW_HEAD + out[1] * (int)sizeof(NetPackEntry);
}

/* The host's update and protocol, when it refused this one for another version (0: it did not say). */
static int net_host_update, net_host_protocol;

/* Why a host refused, in plain words; for another version, which it is. */
static const char* net_refused_version(void) {
    static char why[160];
    if (!net_host_update) return "the host runs another version of the game";
    if ((uint32_t)net_host_protocol != net_protocol())
        snprintf(why, sizeof why, "the host runs update %d (protocol %d) and this game update %d (protocol %u)", net_host_update,
                 net_host_protocol, net_update(), net_protocol());
    else snprintf(why, sizeof why, "the host runs update %d and this game update %d", net_host_update, net_update());
    return why;
}

/* Whether chunk ci, cj can be shown: always in a game that holds its own
 * world; in a client's, once the chunk and those around it have come (a
 * mesh looks into its neighbours, and their lamps light it), so that a
 * chunk is meshed once and not again as each neighbour arrives. */
static int client_chunk_ready(int ci, int cj) {
    if (!client.open) return 1;
    for (int i = ci - 1; i <= ci + 1; i++)
        for (int j = cj - 1; j <= cj + 1; j++)
            if (i >= 0 && j >= 0 && i < CHUNKS && j < CHUNKS && !client.has[i][j]) return 0;
    return 1;
}

/* Whether every chunk the host sends a player standing at x, z who has
 * said nothing of how far they see is here. */
static int client_near_here(float x, float z) {
    float reach = net_reach(0);
    for (int i = 0; i < CHUNKS; i++)
        for (int j = 0; j < CHUNKS; j++)
            if (!client.has[i][j] && net_chunk_far(i, j, x, z) <= reach) return 0;
    return 1;
}

/* ---- What a client lets in ---------------------------------------------- */

/* A host may be anyone. Whatever it sends, a client must only ever show a
 * strange game, never read or write outside its own memory: every count,
 * every number used to look something up and every float that came over
 * the wire is brought inside its limits before anything draws or sounds. */
#define NET_FAR 8192.0f /* further than any place in a world */


static int mend_int(int v, int lo, int hi, int fallback) {
    if (v >= lo && v <= hi) return v;
    net_mended++;
    return fallback;
}

static void mend_floats(float* f, size_t count, float lo, float hi, float fallback) {
    for (size_t i = 0; i < count; i++)
        if (!(f[i] >= lo && f[i] <= hi)) { /* NaN fails both */
            f[i] = fallback;
            net_mended++;
        }
}
#define MEND_FLOATS(x, lo, hi, fallback) mend_floats((float*)&(x), sizeof(x) / sizeof(float), lo, hi, fallback)
#define MEND_INT(x, lo, hi, fallback) ((x) = mend_int((x), lo, hi, fallback))

static void mend_creature(Creature* c) {
    MEND_FLOATS(c->x, -NET_FAR, NET_FAR, 0); MEND_FLOATS(c->y, -NET_FAR, NET_FAR, 0); MEND_FLOATS(c->z, -NET_FAR, NET_FAR, 0);
    MEND_FLOATS(c->vy, -1e4f, 1e4f, 0); MEND_FLOATS(c->yaw, -1e4f, 1e4f, 0); MEND_FLOATS(c->target_yaw, -1e4f, 1e4f, 0);
    MEND_FLOATS(c->speed, -1e4f, 1e4f, 0); MEND_FLOATS(c->timer, -1e6f, 1e6f, 0); MEND_FLOATS(c->phase, -1e6f, 1e6f, 0);
    MEND_FLOATS(c->hp, -1e6f, 1e6f, 0); MEND_FLOATS(c->flee, -1e6f, 1e6f, 0); MEND_FLOATS(c->cooldown, -1e6f, 1e6f, 0);
    MEND_FLOATS(c->check, -1e6f, 1e6f, 0); MEND_FLOATS(c->stun, -1e6f, 1e6f, 0);
    MEND_INT(c->pack, 0, MAX_NIGHT, 0); MEND_INT(c->slot, 0, COLETOR_PACK_MOST - 1, 0); MEND_FLOATS(c->warn, 0, COLETOR_STALK, 0); MEND_INT(c->startled, 0, COLETOR_STARTLES, 0);
    MEND_INT(c->animal, ANIMAL_BEAST, ANIMAL_KINDS - 1, ANIMAL_BEAST); MEND_FLOATS(c->grows, 0, 1e6f, 0);
    MEND_FLOATS(c->hidden, 0, 1, 0); MEND_FLOATS(c->hide_to, 0, 1, 0);
    c->leaving = c->leaving != 0;
    MEND_INT(c->color, 0, (int)(sizeof creature_colors / sizeof creature_colors[0]) - 1, 0);
    MEND_INT(c->kind, KIND_PEACEFUL, KIND_NIGHT, KIND_PEACEFUL);
    c->on_ground = c->on_ground != 0;
    c->alive = c->alive != 0;
    MEND_INT(c->hunting, HUNT_NO, HUNT_KINDS - 1, HUNT_NO);
    MEND_INT(c->prey, 0, MAX_CREATURES, 0);
}

/* A block's place: inside the world, or [used] says there is none. */
static int mend_place(int x, int y, int z) { return x >= 0 && x < WX && y >= 0 && y < WY && z >= 0 && z < WZ; }

static void mend_seat(Seat* s) {
    s->used = s->used != 0;
    s->name[PLAYER_NAME - 1] = 0;
    MEND_FLOATS(s->body.x, -NET_FAR, NET_FAR, 0); MEND_FLOATS(s->body.y, -NET_FAR, NET_FAR, 0);
    MEND_FLOATS(s->body.z, -NET_FAR, NET_FAR, 0); MEND_FLOATS(s->body.vy, -1e4f, 1e4f, 0);
    MEND_FLOATS(s->body.yaw, -1e6f, 1e6f, 0); MEND_FLOATS(s->body.pitch, -1.6f, 1.6f, 0);
    s->body.on_ground = s->body.on_ground != 0;
    MEND_FLOATS(s->health, 0, MAX_HEALTH, 0); MEND_FLOATS(s->food, 0, MAX_FOOD, 0); MEND_FLOATS(s->warmth, 0, MAX_WARMTH, 0);
    for (int t = 0; t < THING_TYPES; t++) {
        if (s->inventory[t] > MAX_CARRIED) s->inventory[t] = MAX_CARRIED;
        if (s->bag[t] > MAX_CARRIED) s->bag[t] = MAX_CARRIED;
    }
    MEND_FLOATS(s->bag_x, -NET_FAR, NET_FAR, 0); MEND_FLOATS(s->bag_y, -NET_FAR, NET_FAR, 0); MEND_FLOATS(s->bag_z, -NET_FAR, NET_FAR, 0);
    s->bag_here = s->bag_here != 0;
    s->bag_away = s->bag_away != 0;
    s->key_door = s->key_door != 0;
    s->key_guest = s->key_guest != 0;
    MEND_INT(s->lives, LIVES_START, LIVES_KINDS - 1, LIVES_START); /* where they wake (lab.c): a cot's block, inside a laboratory */
    MEND_INT(s->bed_x, 0, 255, 0); MEND_INT(s->bed_y, 0, 255, 0); MEND_INT(s->bed_z, 0, 255, 0);
    MEND_FLOATS(s->key_time, 0, 60, 0); MEND_FLOATS(s->key_x, -NET_FAR, NET_FAR, 0); MEND_FLOATS(s->key_z, -NET_FAR, NET_FAR, 0);
    MEND_FLOATS(s->key_health, -1e6f, 1e6f, 0);
    s->build = s->build != 0;
    MEND_INT(s->build_zone, ZONE_NONE, ZONE_BOX, ZONE_NONE);
    MEND_FLOATS(s->build_cx, -NET_FAR, NET_FAR, 0); MEND_FLOATS(s->build_cz, -NET_FAR, NET_FAR, 0); MEND_FLOATS(s->build_r, 0, NET_FAR, 0);
    MEND_FLOATS(s->build_x0, -NET_FAR, NET_FAR, 0); MEND_FLOATS(s->build_z0, -NET_FAR, NET_FAR, 0);
    MEND_FLOATS(s->build_x1, -NET_FAR, NET_FAR, 0); MEND_FLOATS(s->build_z1, -NET_FAR, NET_FAR, 0);
    MEND_FLOATS(s->cam, -NET_FAR, NET_FAR, 0); MEND_FLOATS(s->cam_yaw, -1e6f, 1e6f, 0); MEND_FLOATS(s->cam_pitch, -1.6f, 1.6f, 0);
    MEND_FLOATS(s->build_closed_for, 0, BUILD_CLOSED_SHOWN, 0);
    /* Drawing (drafts.c): the tool, cells somewhere in the place (a coordinate
     * like a block's, x and z as wide as the world can be), the ghost's size a
     * plan's at most, and the screen's notice. */
    MEND_INT(s->build_tool_now, 0, DRAW_TOOLS - 1, 0);
    s->build_corner_set = s->build_corner_set != 0, s->build_sel = s->build_sel != 0;
    s->build_aim_ok = s->build_aim_ok != 0, s->build_ghost = s->build_ghost != 0, s->build_busy = s->build_busy != 0;
    {
        int* cells[] = {s->build_corner, s->build_sel_lo, s->build_sel_hi, s->build_aim, s->build_hit, s->build_ghost_at};
        for (size_t k = 0; k < sizeof cells / sizeof cells[0]; k++) {
            MEND_INT(cells[k][0], -(int)NET_FAR, (int)NET_FAR, 0);
            MEND_INT(cells[k][1], -1, WY_MOST, 0);
            MEND_INT(cells[k][2], -(int)NET_FAR, (int)NET_FAR, 0);
        }
        for (int k = 0; k < 3; k++) MEND_INT(s->build_ghost_size[k], 0, k == 1 ? WY_MOST : PLAN_SIDE_MOST, 0);
        for (int k = 0; k < 3; k++) MEND_INT(s->build_copy_size[k], 0, k == 1 ? WY_MOST : PLAN_SIDE_MOST, 0);
        MEND_INT(s->plan_offer_from, 0, MAX_PLAYERS, 0);
        s->plan_offer_name[sizeof s->plan_offer_name - 1] = 0;
        for (int k = 0; k < 3; k++) MEND_INT(s->plan_offer_size[k], 0, k == 1 ? WY_MOST : PLAN_SIDE_MOST, 0);
        MEND_INT(s->taught, 0, (1 << TAUGHT_CRAFTS) - 1, 0);
        for (int k = 0; k < TAUGHT_CRAFTS; k++) {
            MEND_INT(s->taught_by[k], 0, DRAWN_NAMES, 0);
            s->taught_at[k * LAND_NAME + LAND_NAME - 1] = 0;
        }
    }
    MEND_INT(s->build_said, 0, BUILD_SAIDS - 1, 0);
    MEND_INT(s->build_undos, 0, DRAFT_UNDO_MOST, 0);
    MEND_INT(s->build_redos, 0, DRAFT_UNDO_MOST, 0);
    MEND_INT(s->land_shown_count, 0, LAND_SHOWN, 0);
    MEND_INT(s->thought_kind, 0, TALK_KINDS, 0); /* what was said before a "hm?" (voice.c): a kind + 1, or none */
    MEND_INT(s->thought_index, -1, MAX_SURVIVORS, -1);
    for (int k = 0; k < LAND_SHOWN; k++) s->land_shown_may[k] = s->land_shown_may[k] != 0;
    for (int k = 0; k < s->land_shown_count; k++) /* a rectangle the wrong way round ends the list */
        if (s->land_shown[k * 4] > s->land_shown[k * 4 + 2] || s->land_shown[k * 4 + 1] > s->land_shown[k * 4 + 3]) s->land_shown_count = k;
    MEND_INT(s->land_claim_was, -1, LAND_CLAIMS - 1, -1);
    MEND_FLOATS(s->land_entered_for, 0, LAND_ENTERED_SHOWN, 0);
    MEND_INT(s->dim, 0, MAX_DIMS - 1, 0);
    MEND_INT(s->grab_by, -1, MAX_NIGHT - 1, -1);
    MEND_FLOATS(s->grab_time, -1e6f, 1e6f, 0); MEND_FLOATS(s->grab_escape, 0, 1, 0); MEND_FLOATS(s->grab_grace, -1e6f, 1e6f, 0);
    MEND_FLOATS(s->drag_yaw, -1e6f, 1e6f, 0);
    MEND_INT(s->chest_said, 0, 3, 0);
    MEND_INT(s->heard.index, 0, MAX_SURVIVORS - 1, 0);
    MEND_INT(s->heard.who, 0, SURVIVOR_FOLK, 0);
    MEND_INT(s->heard.kind, 0, TALK_KINDS - 1, 0);
    MEND_INT(s->heard.name, 0, DRAWN_NAMES - 1, 0);
    MEND_INT(s->heard.trade, 0, DRAWN_TRADES - 1, 0);
    MEND_INT(s->heard.temper, 0, DRAWN_TEMPERS - 1, 0);
    MEND_INT(s->heard.belief, 0, DRAWN_BELIEFS - 1, 0);
    MEND_INT(s->heard.word, 0, MAX_PALETTE, 0);
    MEND_FLOATS(s->calm, -1e6f, 1e6f, 0); MEND_FLOATS(s->wake_in, -1e6f, 1e6f, 0);
    MEND_FLOATS(s->base_yaw, -1e6f, 1e6f, 0); MEND_FLOATS(s->base_pitch, -1e6f, 1e6f, 0);
    MEND_FLOATS(s->rate_yaw, -1e6f, 1e6f, 0); MEND_FLOATS(s->rate_pitch, -1e6f, 1e6f, 0);
    MEND_INT(s->chest_open, -1, MAX_CHESTS - 1, -1);
    MEND_FLOATS(s->step_timer, -1e6f, 1e6f, 0);
    if (!mend_place(s->dig_x, s->dig_y, s->dig_z)) s->dig_x = s->dig_y = s->dig_z = -1;
    s->aiming_note = s->aiming_note != 0;
    s->aiming_pickup = s->aiming_pickup != 0;
    s->aiming_survivor = s->aiming_survivor != 0;
    s->sheltered = s->sheltered != 0;
    MEND_FLOATS(s->shelter_timer, -1e6f, 1e6f, 0);
    MEND_FLOATS(s->pick_x, -NET_FAR, NET_FAR, 0); MEND_FLOATS(s->pick_z, -NET_FAR, NET_FAR, 0);
    MEND_FLOATS(s->cold_rate, -1e4f, 1e4f, 0);
    MEND_FLOATS(s->breath_wait, -1e6f, 1e6f, 0); MEND_FLOATS(s->call_wait, -1e6f, 1e6f, 0);
    MEND_FLOATS(s->drag_wait, -1e6f, 1e6f, 0); MEND_FLOATS(s->hum, -1e6f, 1e6f, 0);
    MEND_FLOATS(s->shiver_wait, -1e6f, 1e6f, 0); MEND_FLOATS(s->belly_wait, -1e6f, 1e6f, 0);
    MEND_FLOATS(s->prev_warmth, -1e6f, 1e6f, 0); MEND_FLOATS(s->prev_food, -1e6f, 1e6f, 0);
    MEND_FLOATS(s->prev_sun, -1e6f, 1e6f, 0); MEND_FLOATS(s->prev_mist, -1e6f, 1e6f, 0);
    MEND_FLOATS(s->away_time, -1e6f, 1e6f, 0);
    MEND_FLOATS(s->sk, -16, 16, 0); /* colours and a direction */
    MEND_FLOATS(s->sanctuary, 0, 1, 0); MEND_FLOATS(s->mist, 0, 1, 0);
    MEND_FLOATS(s->play_time, 0, 1e9f, 0); MEND_FLOATS(s->tip_left, -1e6f, 1e6f, 0);
    MEND_INT(s->tip_now, 0, TIPS, 0);
    s->at_portal = s->at_portal != 0;
    MEND_INT(s->group, 0, MAX_PLAYERS, 0);
    MEND_INT(s->group_ask, 0, MAX_PLAYERS, 0);
    MEND_FLOATS(s->group_ask_left, -1e6f, 1e6f, 0);
    s->group_stays = s->group_stays != 0;
    MEND_FLOATS(s->home_x, -NET_FAR, NET_FAR, 0); MEND_FLOATS(s->home_y, -NET_FAR, NET_FAR, 0); MEND_FLOATS(s->home_z, -NET_FAR, NET_FAR, 0);
    MEND_FLOATS(s->lab_noise, 0, 1, 0); MEND_FLOATS(s->lab_mist, 0, 1, 0); MEND_FLOATS(s->lab_grace, -1e6f, 1e6f, 0);
    MEND_FLOATS(s->lab_px, -NET_FAR, NET_FAR, 0); MEND_FLOATS(s->lab_pz, -NET_FAR, NET_FAR, 0);
    s->lab_air = s->lab_air != 0;
    s->lab_on_spot = s->lab_on_spot != 0;
    s->lab_aim &= LAB_AIM_GENERATOR | LAB_AIM_BENCH_OFF | LAB_AIM_BENCH_ON;
    MEND_INT(s->station_place, STATION_PLACE_HAND, STATION_PLACE_WORKBENCH, STATION_PLACE_HAND);
}

/* The game's memory, just taken from a host's state. */
static void net_mend_state(Game* gm) {
    gm->survival = gm->survival != 0;
    gm->bench = gm->bench != 0;
    gm->is_night = gm->is_night != 0;
    MEND_FLOATS(gm->day_seconds, 1, 1e7f, 15 * 60);
    MEND_FLOATS(gm->spawn_x, -NET_FAR, NET_FAR, 0); MEND_FLOATS(gm->spawn_y, -NET_FAR, NET_FAR, 0);
    MEND_FLOATS(gm->spawn_z, -NET_FAR, NET_FAR, 0); MEND_FLOATS(gm->bench_x, -NET_FAR, NET_FAR, 0);
    MEND_FLOATS(gm->bench_y, -NET_FAR, NET_FAR, 0); MEND_FLOATS(gm->bench_z, -NET_FAR, NET_FAR, 0);
    for (int i = 0; i < MAX_PLAYERS; i++) mend_seat(&seats[i]);
    MEND_FLOATS(day_time, 0, 1, 0.3f);
    MEND_FLOATS(time_lock, -1, 1, -1);
    MEND_FLOATS(play_seconds, 0, 1e9f, 0); MEND_FLOATS(done_seconds, 0, 1e9f, 0);
    MEND_FLOATS(lit_at, -1, 1e9f, -1); MEND_FLOATS(caio_found_at, -1, 1e9f, -1);
    for (int k = 0; k < SAVED_BEACONS; k++)
        if (fire_made[k][1] != -1 && !mend_place(fire_made[k][0], fire_made[k][1], fire_made[k][2])) fire_made[k][1] = -1;
    for (int i = 0; i < MAX_DROPS; i++) {
        Drop* d = &drops[i];
        MEND_FLOATS(d->x, -NET_FAR, NET_FAR, 0); MEND_FLOATS(d->y, -NET_FAR, NET_FAR, 0); MEND_FLOATS(d->z, -NET_FAR, NET_FAR, 0);
        MEND_FLOATS(d->vy, -1e4f, 1e4f, 0); MEND_FLOATS(d->age, 0, 1e9f, 0);
        if (d->thing <= AIR || d->thing >= THING_TYPES || d->n < 0 || d->n > MAX_CARRIED) d->thing = d->n = 0;
    }
    for (int i = 0; i < MAX_CHESTS; i++) {
        Chest* c = &chests[i];
        c->used = c->used != 0 && mend_place(c->x, c->y, c->z);
        if (!c->used) c->x = c->y = c->z = 0;
    }
    for (int k = 0; k < BEACONS; k++) { /* y -1: there is none */
        MEND_INT(beacon_x[k], 0, WX - 1, 0); MEND_INT(beacon_y[k], -1, WY - 1, -1); MEND_INT(beacon_z[k], 0, WZ - 1, 0);
        MEND_INT(fire_x[k], 0, WX - 1, 0); MEND_INT(fire_y[k], -1, WY - 1, -1); MEND_INT(fire_z[k], 0, WZ - 1, 0);
    }
    MEND_FLOATS(rift_x, -NET_FAR, NET_FAR, 0); MEND_FLOATS(rift_y, -NET_FAR, NET_FAR, -1); MEND_FLOATS(rift_z, -NET_FAR, NET_FAR, 0);
    MEND_FLOATS(portal_x, -NET_FAR, NET_FAR, 0); MEND_FLOATS(portal_y, -NET_FAR, NET_FAR, 0);
    MEND_FLOATS(portal_z, -NET_FAR, NET_FAR, 0); MEND_FLOATS(portal_yaw, -1e6f, 1e6f, 0);
    portal_here = portal_here != 0;
    MEND_FLOATS(note_x, -NET_FAR, NET_FAR, 0); MEND_FLOATS(note_y, -NET_FAR, NET_FAR, 0);
    MEND_FLOATS(note_z, -NET_FAR, NET_FAR, 0); MEND_FLOATS(note_yaw, -1e6f, 1e6f, 0);
    for (int n = 0; n < NOTES; n++) note_here[n] = note_here[n] != 0;
    MEND_INT(pickup_count, 0, MAX_PICKUPS, 0);
    for (int i = 0; i < MAX_PICKUPS; i++) {
        Pickup* p = &pickups[i];
        MEND_FLOATS(p->x, -NET_FAR, NET_FAR, 0); MEND_FLOATS(p->y, -NET_FAR, NET_FAR, 0); MEND_FLOATS(p->z, -NET_FAR, NET_FAR, 0);
        MEND_FLOATS(p->yaw, -1e6f, 1e6f, 0);
        MEND_INT(p->item, 0, THING_TYPES - 1, AIR);
        MEND_INT(p->index, 0, FOUND_BIT | 31, 0);
    }
    MEND_INT(creature_count, 0, MAX_CREATURES, 0);
    for (int i = 0; i < MAX_CREATURES; i++) mend_creature(&creatures[i]);
    for (int i = 0; i < MAX_NIGHT; i++) mend_creature(&night[i]);
    MEND_INT(night_limit, 0, MAX_NIGHT, 0);
    MEND_INT(survivor_count, 0, MAX_SURVIVORS, 0);
    for (int i = 0; i < MAX_SURVIVORS; i++) {
        Survivor* s = &survivors[i];
        mend_creature(&s->body);
        MEND_INT(s->who, 0, CAST_COUNT, 0);
        MEND_INT(s->beacon, 0, BEACONS - 1, 0);
        MEND_INT(s->slot, 0, MAX_SURVIVORS - 1, 0);
        MEND_INT(s->name, 0, DRAWN_NAMES - 1, 0);
        MEND_INT(s->trade, 0, DRAWN_TRADES - 1, 0);
        MEND_INT(s->temper, 0, DRAWN_TEMPERS - 1, 0);
        MEND_INT(s->belief, 0, DRAWN_BELIEFS - 1, 0);
        s->child = s->child != 0;
        s->arriving = s->arriving != 0;
        MEND_FLOATS(s->pause, -1e6f, 1e6f, 0); MEND_FLOATS(s->tx, -NET_FAR, NET_FAR, 0); MEND_FLOATS(s->tz, -NET_FAR, NET_FAR, 0);
        MEND_FLOATS(s->face, -1e6f, 1e6f, 0); MEND_FLOATS(s->talk_hold, -1e6f, 1e6f, 0); MEND_FLOATS(s->stuck, -1e6f, 1e6f, 0);
        MEND_FLOATS(s->detour, -1e6f, 1e6f, 0); MEND_FLOATS(s->lost, -1e6f, 1e6f, 0);
        MEND_INT(s->detour_side, -1, 1, 1);
        MEND_INT(s->person, 0, SOC_PEOPLE_MOST, 0);
    }
    MEND_INT(reunion_step, 0, 3, 0);
    for (int i = 0; i < MAX_PLAYERS; i++) net_hidden.seats[i] = net_hidden.seats[i] != 0;
    for (int i = 0; i < MAX_SURVIVORS; i++) net_hidden.survivors[i] = net_hidden.survivors[i] != 0;
    MEND_INT(this_dim->kind, 0, DIM_KINDS - 1, DIM_WORLD);
    hide_here = hide_here != 0;
    MEND_FLOATS(exit_x, -NET_FAR, NET_FAR, 0); MEND_FLOATS(exit_y, -NET_FAR, NET_FAR, 0); MEND_FLOATS(exit_z, -NET_FAR, NET_FAR, 0);
    /* The Light in the world (haven.c; y -1: none). What is only the
     * world's goes by the highest a world is (WY_MOST), not by the place
     * the player is in now (the other side, a laboratory: 48 high). */
    MEND_INT(haven_x, 0, MAX_CHUNKS * CHUNK - 1, 0); MEND_INT(haven_y, -1, WY_MOST - 1, -1); MEND_INT(haven_z, 0, MAX_CHUNKS * CHUNK - 1, 0);
    for (int k = 0; k < SAVED_BEACONS; k++) MEND_INT(beacon_level[k], 1, BEACON_LEVELS, 1); /* wards.c */
    MEND_FLOATS(beacon_grew_at, -1, 1e9f, -1);
    for (int i = 0; i < LAMPPOSTS_MOST; i++) { /* wards.c */
        MEND_INT(lamppost_here[i], 0, 1, 0);
        MEND_INT(lamppost_x[i], 0, MAX_CHUNKS * CHUNK - 1, 0); MEND_INT(lamppost_y[i], 0, WY_MOST - 1, 0);
        MEND_INT(lamppost_z[i], 0, MAX_CHUNKS * CHUNK - 1, 0); MEND_INT(lamppost_level[i], 0, WARD_STEPS - 1, 0);
    }
    MEND_FLOATS(lamppost_grew_at, -1, 1e9f, -1);
    MEND_FLOATS(hide_x, -NET_FAR, NET_FAR, 0); MEND_FLOATS(hide_y, -NET_FAR, NET_FAR, 0); MEND_FLOATS(hide_z, -NET_FAR, NET_FAR, 0);
    /* The laboratory (where its generators stand, what runs, the Porteiro),
     * and the station in the world. */
    net_mended += lab_sane(&lab);
    /* An Antessala's owner, and the players' portals (portals.c). */
    if (ante.built != 0 && ante.built != 1) ante.built = 0, net_mended++;
    if (ante.number < 0 || ante.number >= ANTESSALAS_MOST || ante.spare) ante.number = ante.spare = 0, net_mended++;
    net_mended += portals_sane(portals);
    if (station_y != -1 && (station_x < 0 || station_x >= MAX_W || station_z < 0 || station_z >= MAX_W || station_y < 0 || station_y >= WY_MOST)) {
        station_x = station_z = 0;
        station_y = -1; /* none */
        net_mended++;
    }
}

/* What the host's rules wrote for this player's screen, just taken into
 * the SharedIo the app reads too. */
static void net_mend_output(SharedIo* io) {
    MEND_INT(io->clock_minutes, 0, 24 * 60 - 1, 0);
    MEND_INT(io->health_tenths, 0, 100, 0);
    MEND_INT(io->food_tenths, 0, 100, 0);
    MEND_INT(io->warmth_tenths, 0, 100, 0);
    MEND_INT(io->beacons, 0, BEACONS, 0);
    MEND_INT(io->beacons_lit, 0, BEACONS, 0);
    MEND_INT(io->beacon_angle, -360, 360, 0);
    MEND_INT(io->bag_angle, -360, 360, 0);
    MEND_INT(io->mist_percent, 0, 100, 0);
    MEND_INT(io->grab_percent, 0, 100, 0);
    MEND_INT(io->dig_percent, 0, 100, 0);
    MEND_INT(io->note_id, 0, NOTES - 1, 0);
    MEND_INT(io->picked, 0, PALETTE_SIZE - 1, 0);
    MEND_INT(io->needed, 0, PALETTE_SIZE - 1, 0);
    MEND_INT(io->talk_who, 0, SURVIVOR_FOLK, 0);
    MEND_INT(io->talk_kind, 0, TALK_KINDS - 1, 0);
    if (io->voice_word > MAX_PALETTE) io->voice_word = 0; /* the thing a word means, palette index + 1 (voice.c) */
    MEND_INT(io->talk_variant, 0, 1 << 20, 0);
    MEND_INT(io->talk_name, 0, DRAWN_NAMES - 1, 0);
    MEND_INT(io->talk_trade, 0, DRAWN_TRADES - 1, 0);
    MEND_INT(io->talk_temper, 0, DRAWN_TEMPERS - 1, 0);
    MEND_INT(io->talk_belief, 0, DRAWN_BELIEFS - 1, 0);
    MEND_INT(io->talk_index, 0, MAX_SURVIVORS - 1, 0);
    for (int i = 0; i < 5; i++) { /* talk_request, then talk_offer: (palette index + 1) | count << 8 */
        int32_t* deal = i < 2 ? &io->talk_request[i] : &io->talk_offer[i - 2];
        if ((*deal & 0xff) > PALETTE_SIZE || *deal < 0 || (*deal >> 8) > MAX_CARRIED) *deal = 0;
    }
    MEND_INT(io->chest_open, -1, MAX_CHESTS - 1, -1);
    MEND_INT(io->chest_said, 0, 3, 0);
    MEND_INT(io->tip, 0, TIPS, 0);
    io->bag_shown = io->bag_shown != 0;
    MEND_INT(io->lab_flags, 0, LAB_INSIDE | LAB_DONE | LAB_AIM_GENERATOR | LAB_AIM_BENCH_OFF | LAB_AIM_BENCH_ON | LAB_BAG_AWAY | LAB_BUILD | LAB_BUILD_CLOSED, 0);
    MEND_INT(io->station_place, STATION_PLACE_HAND, STATION_PLACE_WORKBENCH, STATION_PLACE_HAND);
    MEND_INT(io->station_aim, 0, STATION_PLACE_WORKBENCH + 1, 0);
    MEND_INT(io->lab_generators, 0, LAB_WINGS, 0);
    int portal_said = (io->portal_opens >> 16) & 0xF; /* a beacon's (wards.c) carries a number, not a portal */
    if (portal_said >= PORTAL_SAIDS || (portal_said < PORTAL_SAID_BEACON_GREW && (io->portal_opens & 0xFFFF) > MAX_PORTALS))
        io->portal_opens &= ~0xFFFFF;
    MEND_INT(io->lab_noise, 0, 100, 0);
}

/* Whether an event a host sent can be played as it is. */
static int net_event_fits(const NetEvent* e) {
    for (int i = 0; i < 6; i++)
        if (!(e->f[i] >= -NET_FAR && e->f[i] <= NET_FAR)) return 0;
    switch (e->kind) {
    case EVENT_SOUND: return e->a >= 0 && e->a < SOUNDS && e->f[0] >= 0 && e->f[0] <= 4 && e->f[2] >= 0.1f && e->f[2] <= 8;
    case EVENT_PLAYER: return e->a >= 0 && e->a < PLAYER_SOUNDS && e->f[0] >= 0 && e->f[0] <= 4;
    case EVENT_HINT: return e->a >= 0 && e->a < HINTS;
    case EVENT_NOTE: return (e->a >= 0 && e->a < NOTES) || e->a == SPEECH_REUNION;
    case EVENT_PUFF: return e->a > 0 && e->a <= MAX_PARTICLES;
    case EVENT_BREAK: return e->a > AIR && e->a < ITEM_BASE;
    default: return 0;
    }
}

/* What the host's rules asked to be heard or shown here: asked of whoever
 * includes this file after its sounds (audio.c), like the rules do. */
static void net_play_event(const NetEvent* given) {
    NetEvent mapped = *given, *e = &mapped;
    /* A host of another build numbers its sounds as it does: by name, this one's, or none. */
    if (e->kind == EVENT_SOUND) e->a = net_list_map(LIST_SOUND, e->a);
    else if (e->kind == EVENT_PLAYER) e->a = net_list_map(LIST_PLAYER_SOUND, e->a);
    else if (e->kind == EVENT_HINT) e->a = net_list_map(LIST_HINT, e->a);
    if (!net_event_fits(e)) return;
    switch (e->kind) {
    case EVENT_SOUND: play_sound(e->a, e->f[0], e->f[1], e->f[2]); break;
    case EVENT_PLAYER: play_player(e->a, e->f[0]); break;
    case EVENT_HINT: say_hint(e->a, e->f[0]); break;
    case EVENT_NOTE: read_note_aloud(e->a); break;
    case EVENT_PUFF: {
        float color[3] = {e->f[3], e->f[4], e->f[5]};
        if (e->a > 0 && e->a <= MAX_PARTICLES) spawn_puff(e->f[0], e->f[1], e->f[2], color, e->a, (uint32_t)e->b);
        break;
    }
    case EVENT_BREAK:
        if (e->a > AIR && e->a < ITEM_BASE) spawn_particles((int)e->f[0], (int)e->f[1], (int)e->f[2], e->a, (uint32_t)e->b);
        break;
    default: break;
    }
}

/* The state as it arrived becomes the game's memory, and the player's own
 * SharedIo gets what the rules wrote. */
static void client_apply(Game* gm, SharedIo* io) {
    size_t at = 0;
    if (net_plan.on) { /* a host of another build: by the plan its description made */
        net_plan_apply(client.state);
        at = net_plan.io_at;
    } else
        for (int i = 0; i < net_piece_count; i++) { /* here_i stays 0 on a client: the one place it holds */
            memcpy(net_piece_at(i), client.state + at, net_pieces[i].size);
            at += net_pieces[i].size;
        }
    net_take_output(io, client.state + at);
    net_people_take(client.seat);
    net_mend_state(gm);
    net_mend_output(io);
    zones_check(); /* the host's Lamp-posts may have changed: the zone map follows (zones.c) */
    for (int i = 0; i < MAX_PLAYERS; i++) seats[i].io = NULL;
    me = &seats[client.seat];
    me->used = 1; /* whatever the host says, this player is here */
    me->io = io;
}

/* Takes in everything that has arrived. */
static void client_read(SharedIo* io) {
    int type;
    const uint8_t* payload;
    size_t n;
    conn_fill(&client.conn);
    while (conn_next(&client.conn, &type, &payload, &n)) {
        if (type == MSG_CHUNK && n >= 4) {
            uint16_t at[2];
            memcpy(at, payload, sizeof at);
            /* One this game did not have is only written, and counted for its
             * lamps; one it had changes as a player's change would, so that
             * light and the meshes follow. */
            int had = at[0] < CHUNKS && at[1] < CHUNKS && client.has[at[0]][at[1]];
            if (!net_decode_chunk(at[0], at[1], payload + 4, n - 4, !had)) client.error = "the host sent a chunk that makes no sense";
            else if (!had) {
                client.has[at[0]][at[1]] = 1;
                count_lamps_in(at[0], at[1]);
                slot_for(this_dim, at[0], at[1])->dirty = 2;
            }
            client.chunks_got++;
        } else if (type == MSG_EVENTS && n % sizeof(NetEvent) == 0) {
            for (size_t k = 0; k < n; k += sizeof(NetEvent)) {
                NetEvent e;
                memcpy(&e, payload + k, sizeof e);
                if (client.states_got) net_play_event(&e);
            }
        } else if (type == MSG_STATE) {
            if (!net_decode_delta(client.state, client.state_size, payload, n)) client.error = "the host sent a state that makes no sense";
            else {
                client.states_got++;
                client.heard_at = now_ms();
                if (client.host_away) printf("blocks: the host is back\n");
                client.host_away = 0;
                net_count.states++;
                client_apply(client.gm, io);
            }
        } else if (type == MSG_AWAY && n == 4) {
            if (!client.host_away) {
                client.host_away = 1;
                client.away_at = now_ms();
                printf("blocks: the host stepped away\n");
            }
        } else if (type == MSG_VOICE_SAID && n == sizeof(NetVoiceSaid)) {
            NetVoiceSaid v;
            memcpy(&v, payload, sizeof v);
            if (net_voice_heard(&v)) printf("blocks: heard a player say: %s\n", v.said.text); /* what does not fit is dropped */
        } else if (type == MSG_SAID && n == sizeof(NetSaid)) {
            NetSaid said;
            memcpy(&said, payload, sizeof said);
            if (net_said_fits(&said)) { /* what does not fit is dropped: words never end a game */
                chat_take(&said);
                if (said.kind == SAY_TEXT) printf("blocks: <%s> %s\n", said.name, said.text);
                else if (said.kind == SAY_LAND) printf("blocks: told about land: %d %s %s %d\n", (int)said.x, said.name, said.text, (int)said.y);
                else printf("blocks: %s marked %d at %.1f %.1f %.1f\n", said.name, said.kind, said.x, said.y, said.z);
            }
        } else if (type == MSG_WORLD && n == 12) {
            int32_t place[3];
            memcpy(place, payload, sizeof place);
            int chunks = place[0];
            if (chunks < 4 || chunks > MAX_CHUNKS || !net_height_fits(place[1]) || place[2] < 0 || place[2] >= place[1])
                client.error = "the host sent a world that makes no sense";
            else {
                dim_free_blocks(this_dim); /* the place the player was in is not held any more */
                world_chunks = chunks;
                this_dim->height = place[1];
                this_dim->sea = place[2];
                memset(client.has, 0, sizeof client.has);
                net_placed_forget(); /* the world's; it tells them again there */
                dim_lamps_clear(this_dim);
                this_dim->born++; /* whoever shows it tells a new place by this */
                printf("blocks: in another place now, %dx%d chunks\n", chunks, chunks);
            }
        } else if (type == MSG_PING && n == sizeof(double)) {
            conn_send(&client.conn, MSG_PONG, payload, n);
        } else if (type == MSG_PONG && n == sizeof(double)) {
            client.ping_ms = net_pong(payload, client.ping_ms);
        } else if (type == MSG_REFUSED && n == 4) {
            uint32_t reason;
            memcpy(&reason, payload, sizeof reason);
            client.error = net_refused_why(reason);
            if (reason == NET_REFUSED_CLOSED) client.ended = NET_ENDED_CLOSED;
        } else if (type == MSG_PACKS) {
            net_pack_list(payload, n, net_pack_most(io->graphics_quality));
        } else if (type == MSG_PACK) {
            if (n == sizeof(NetPackBegin)) net_pack_begin(payload);
            else net_pack_refuse("the host said which pack in a way that makes no sense");
        } else if (type == MSG_PACK_TEXTURE) {
            net_pack_texture(payload, n);
        } else if (type == MSG_MODS) {
            if (!net_mods_take(payload, n)) printf("blocks: the host's mods make no sense: the game's own things stay\n");
        } else if (type == MSG_MOD_LAYER) {
            if (!net_mod_layer_take(payload, n)) printf("blocks: a picture of the host's mods makes no sense: left out\n");
        } else if (type == MSG_MOD_SOUND) {
            if (!net_mod_sound_take(payload, n)) printf("blocks: a sound of the host's mods makes no sense: left out\n");
        } else if (type == MSG_PLAN_KEEP) {
            if (!net_plan_keep_take(payload, n)) printf("blocks: the copy the host sent makes no sense: not kept\n");
        } else if (type == MSG_PLACED) {
            if (!net_placed_take(payload, n)) printf("blocks: a plan the host put in the world makes no sense: left out\n");
        } else {
            client.error = "the host said something this version does not know";
        }
        if (client.error) { /* what arrived before the door closed is still read: it may say why */
            client.conn.open = 0;
            break;
        }
    }
    if (!client.conn.open && !client.error) client.error = "the connection to the host closed";
}

/* This player's body as a joined game foretells it (predict.c), and the
 * place it was in: new with each game joined. */
static Predict own;
static int own_dim = -1;

/* The password the next net_join answers a host with, if it asks (none:
 * an empty one). Kept only until that join is over. */
static char join_password[SECRET_MAX_PASSWORD + 1];
static void net_join_password(const char* password) { snprintf(join_password, sizeof join_password, "%s", password ? password : ""); }

/* Joins the game at address ("host", "host:port" or an invite code) as the player id, name:
 * connects, greets, and waits for the world and the first state, which
 * become this game's (world_chunks, world_seed, creative, the blocks, gm).
 * Returns 0, with why in client.error, when it cannot. */
static int net_join(Game* gm, const char* address, uint64_t id, const char* name, SharedIo* io) {
    char hostname[256], port[16];
    char named[32];
    if (net_invite_read(address, named, sizeof named)) address = named; /* an invite code names an address */
    snprintf(hostname, sizeof hostname, "%s", address);
    snprintf(port, sizeof port, "%d", NET_PORT);
    char* colon = strrchr(hostname, ':');
    if (colon) {
        snprintf(port, sizeof port, "%s", colon + 1);
        *colon = 0;
    }
    memset(&client, 0, sizeof client);
    memset(&net_hidden, 0, sizeof net_hidden);
    net_pack_forget(); /* the host says which textures, if any */
    snprintf(net_pack.server, sizeof net_pack.server, "%s", address); /* its choice is kept for this address */
    client.ping_ms = -1;
    client.conn.sock = NET_NO_SOCKET;
    chat_reset();
    memset(&own, 0, sizeof own); /* nothing foretold from a game before */
    own_dim = -1;
    if (!net_init()) { client.error = "no network here"; return 0; }
    struct addrinfo hints, *found = NULL;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(hostname, port, &hints, &found) != 0 || !found) { client.error = "that address was not found"; return 0; }
    NetSocket s = socket(found->ai_family, found->ai_socktype, found->ai_protocol);
    if (s == NET_NO_SOCKET) { freeaddrinfo(found); client.error = "no network here"; return 0; }
    net_set_nonblocking(s);
    int rc = connect(s, found->ai_addr, (int)found->ai_addrlen);
    int connected = rc == 0 || (net_would_block() && net_wait(s, 1, 5000));
    freeaddrinfo(found);
    if (connected) { /* a refused connection also wakes the wait: ask the socket */
        int err = 0;
        socklen_t len = sizeof err;
        if (getsockopt(s, SOL_SOCKET, SO_ERROR, (char*)&err, &len) != 0 || err != 0) connected = 0;
    }
    if (!connected) { net_close_socket(s); client.error = "nobody answers at that address"; return 0; }
    conn_open(&client.conn, s);
    client.gm = gm;
    net_pieces_init(gm);
    net_plan_clear();
    net_host_update = net_host_protocol = 0;
    NetHello h = {NET_MAGIC, net_protocol(), net_layout(), io->tips_seen, id, {0}, net_update()};
    snprintf(h.name, sizeof h.name, "%s", name ? name : "");
    conn_send(&client.conn, MSG_HELLO, &h, sizeof h);
    conn_flush(&client.conn);
    /* The welcome first: it says how big the world is. */
    int type, waited = 0;
    const uint8_t* payload;
    size_t n;
    while (client.conn.open && !client.error && !client.state && waited < 10000) {
        conn_fill(&client.conn);
        if (!conn_next(&client.conn, &type, &payload, &n)) {
            conn_flush(&client.conn);
            net_wait(client.conn.sock, 0, 50);
            waited += 50;
            continue;
        }
        NetWelcome w;
        if (type == MSG_SCHEMA && !net_plan.on) {
            /* Another build: how its state is laid out, checked, and a plan made of it. */
            HostSchema* hs = malloc(sizeof *hs);
            int ok = hs && net_schema_read(hs, payload, n) && net_plan_make(hs);
            free(hs);
            if (!ok) {
                net_plan_clear();
                client.error = "the host described its state in a way that makes no sense";
                break;
            }
            printf("blocks: the host is another build: its state is copied by a plan of %d copies\n", net_plan.count);
        } else if (type == MSG_WELCOME && n == sizeof w) {
            memcpy(&w, payload, sizeof w);
            size_t size = net_plan.on ? net_plan.state_size : net_state_size;
            if (w.seat < 0 || w.seat >= MAX_PLAYERS || w.chunks < 4 || w.chunks > MAX_CHUNKS || (size_t)w.state_size != size || !net_height_fits(w.height) || w.sea < 0 || w.sea >= w.height) {
                client.error = "the host runs another version of the game";
                break;
            }
            client.seat = w.seat;
            world_chunks = w.chunks;
            this_dim->height = w.height;
            this_dim->sea = w.sea;
            world_seed = w.seed;
            creative = w.creative != 0;
            client.state_size = size;
            client.state = calloc(1, size);
        } else if (type == MSG_CHALLENGE && n == sizeof(NetChallenge) && !client.challenged) {
            /* The game has a password: prove it is known, without sending it. */
            NetChallenge ask;
            uint8_t answer[SECRET_NONCE + SECRET_HASH];
            memcpy(&ask, payload, sizeof ask);
            client.challenged = 1;
            if (!join_password[0]) client.error = "the host asks for a password";
            else if (ask.rounds < 1000 || ask.rounds > 2000000 || !secret_random(answer, SECRET_NONCE))
                client.error = "the host asks for the password in a way this version does not know";
            else {
                secret_prove(join_password, ask.salt, ask.rounds, ask.nonce, answer, id, answer + SECRET_NONCE);
                conn_send(&client.conn, MSG_PROOF, answer, sizeof answer);
                conn_flush(&client.conn);
                waited = 0;
            }
        } else if (type == MSG_PING && n == sizeof(double)) {
            conn_send(&client.conn, MSG_PONG, payload, n);
        } else if (type == MSG_PONG && n == sizeof(double)) {
            client.ping_ms = net_pong(payload, client.ping_ms);
        } else if (type == MSG_REFUSED && (n == 4 || n == sizeof(NetRefusedVersion))) {
            uint32_t reason;
            memcpy(&reason, payload, sizeof reason);
            client.error = net_refused_why(reason);
            if (reason == NET_REFUSED_VERSION && n == sizeof(NetRefusedVersion)) {
                NetRefusedVersion r;
                memcpy(&r, payload, sizeof r);
                net_host_update = r.update >= 1 && r.update <= 100000 ? (int)r.update : 0;
                net_host_protocol = r.protocol <= 100000 ? (int)r.protocol : 0;
                client.error = net_refused_version();
            }
        } else {
            client.error = "that is not a Wardlight game";
        }
    }
    /* Then the world and the first state. */
    waited = 0;
    while (client.state && client.conn.open && !client.error && !client.states_got && waited < 30000) {
        client_read(io);
        if (client.states_got) break;
        net_wait(client.conn.sock, 0, 50);
        waited += 50;
    }
    /* And the chunks around the player, as far as a screen shows unless told
     * otherwise: the game starts with what is near already there. Should
     * they be slow to come, it starts without them and they fill in. */
    waited = 0;
    while (!client.error && client.states_got && client.conn.open && waited < 3000 &&
           !client_near_here(seats[client.seat].body.x, seats[client.seat].body.z)) {
        client_read(io);
        net_wait(client.conn.sock, 0, 20);
        waited += 20;
    }
    if (!client.error && (!client.state || !client.states_got)) client.error = client.conn.open ? "the host took too long" : "the connection to the host closed";
    if (client.error) {
        conn_close(&client.conn);
        free(client.state);
        client.state = NULL;
        memset(join_password, 0, sizeof join_password);
        return 0;
    }
    memset(join_password, 0, sizeof join_password);
    client.open = 1;
    client.heard_at = now_ms();
    printf("blocks: joined %s as player %d, %d chunks\n", address, client.seat + 1, client.chunks_got);
    return 1;
}

/* One frame of a client (dt seconds after the last): says what the player
 * asks for and takes in what arrived. The player's own look follows their
 * hand at once; the rest is as the host last sent it, except that the
 * players' bodies glide to where the host has them instead of jumping
 * there, since its steps and this game's frames do not fall together.
 * Returns 0 once the connection is gone. */
static int net_client_step(SharedIo* io, float dt) {
    static float shown[MAX_PLAYERS][3];
    static int shown_used[MAX_PLAYERS];
    if (!client.open) return 0;
    int states_before = client.states_got;
    client_read(io);
    /* The host stepped away, or nothing comes from it: said on screen, and
     * after long enough it is no use waiting. */
    if (client.conn.open) {
        int ended = NET_ENDED_NONE;
        io->host_word = host_word_at(now_ms(), client.heard_at, client.host_away, client.away_at, &ended);
        if (ended) {
            client.ended = ended;
            client.error = client.host_away ? "the host stayed away too long" : "nothing came from the host for half a minute";
            client.conn.open = 0;
        }
    }
    if (!client.conn.open && !client.ended) client.ended = NET_ENDED_LOST;
    if (!client.conn.open) {
        printf("blocks: left the game: %s\n", client.error ? client.error : "closed");
        client.open = 0;
        own.on = 0;
        own_dim = -1;
        return 0;
    }
    me->body.yaw = io->look_yaw - me->base_yaw + me->rate_yaw;
    /* Held by a creature, or coming to: the host moves the body, and it is
     * shown as it says, like the others. */
    int held = me->grab_by >= 0 || me->wake_in > 0 || me->build || io->host_word != HOST_WORD_HERE; /* in the build mode the body stays (build.c) */ /* nobody answers: nothing to foretell */
    if (client.states_got != states_before) { /* the host's word on where this player is */
        /* How far the foretold place was from the host's: the prediction's
         * error, which is what net_lag_cm reports while it foretells. */
        float miss = predict_hear(&own, &me->body, (uint32_t)io->move_acked, held || me->dim != own_dim);
        if (miss > net_count.lag) net_count.lag = miss;
    }
    own_dim = me->dim;
    if (held || !own.on) {
        predict_reset(&own, &me->body);
        own.on = !held;
    } else if (dt > 0) {
        float mx = io->move_x >= -1 && io->move_x <= 1 ? io->move_x : 0, my = io->move_y >= -1 && io->move_y <= 1 ? io->move_y : 0;
        MoveAsk ask = {mx, my, io->jump != 0, io->jump != 0, io->auto_jump != 0, 1, 1};
        io->move_seq = (int32_t)predict_ask(&own, &ask, me->body.yaw, dt);
        predict_fade(&own, dt);
    }
    static SharedIo asked; /* what the player asks for, with how far this screen shows, whatever the setting says */
    memcpy(&asked, io, IO_SIZE);
    asked.view_distance = client.view;
    /* Only what changed of it, and nothing when nothing did (nor to a host
     * that stands still: it is sent all together when the host is back). */
    static uint8_t now_asked[IO_SIZE], delta[IO_SIZE + IO_SIZE / 16384 + 16];
    size_t app = io_app_bytes();
    io_app_pack(&asked, now_asked);
    if (!client.host_away && memcmp(now_asked, client.input_sent, app)) {
        size_t size = net_encode_delta(client.input_sent, now_asked, app, delta);
        conn_send(&client.conn, MSG_INPUT, delta, size);
    }
    if (client.states_got) net_ping(&client.conn, &client.ping_at);
    conn_flush(&client.conn);
    float ease = 1 - expf(-dt * 25);
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Player* b = &seats[i].body;
        if (&seats[i] == me && own.on) { /* this player: where foretold, not where the host last said */
            Player shown = predict_shown(&own);
            b->x = shown.x; b->y = shown.y; b->z = shown.z;
            b->vy = shown.vy; b->on_ground = shown.on_ground;
            shown_used[i] = 0;
            continue;
        }
        float dx = b->x - shown[i][0], dy = b->y - shown[i][1], dz = b->z - shown[i][2];
        if (b == &me->body && shown_used[i]) {
            float gap = sqrtf(dx * dx + dy * dy + dz * dz);
            if (gap > net_count.lag) net_count.lag = gap;
        }
        /* Someone new, or moved far at once (woke at the start, a mod's teleport): there straight away. */
        if (!seats[i].used || !shown_used[i] || dt <= 0 || dx * dx + dy * dy + dz * dz > 3 * 3) {
            shown[i][0] = b->x; shown[i][1] = b->y; shown[i][2] = b->z;
        } else {
            b->x = shown[i][0] += dx * ease;
            b->y = shown[i][1] += dy * ease;
            b->z = shown[i][2] += dz * ease;
        }
        shown_used[i] = seats[i].used;
    }
    float pitch = io->look_pitch - me->base_pitch - 0.25f + me->rate_pitch;
    me->body.pitch = pitch > 1.5f ? 1.5f : pitch < -1.5f ? -1.5f : pitch;
    return 1;
}

/* What this machine's player wrote or marked goes to everyone: through the
 * host when joined, or straight out when hosting. Alone, nobody hears. */
/* Alone, what a command answers goes to the player's own screen. */
static void alone_land_tell(Seat* to, int what, const char* a, const char* b, int n) {
    (void)to;
    NetSaid said;
    memset(&said, 0, sizeof said);
    said.seat = -1;
    said.kind = SAY_LAND;
    said.x = (float)what;
    said.y = (float)n;
    snprintf(said.name, sizeof said.name, "%s", a);
    snprintf(said.text, sizeof said.text, "%s", b);
    chat_clean(said.name, sizeof said.name);
    chat_clean(said.text, sizeof said.text);
    chat_take(&said);
}

static void chat_send(int kind, const char* text);

/* The words that give a plan of the notebook, typed on the chat line (the
 * PC has no other way): "/dar <n> <who>" (give: plan n, from 1, to that
 * player), "/aceitar" (accept) and "/recusar" (refuse) the one offered.
 * They go as SAY_PLAN, as the app's buttons send them. Returns 1 when the
 * line was one. */
static int plan_chat_command(const char* text) {
    char w[16], who[PLAYER_NAME];
    int n;
    if (!text || text[0] != '/' || sscanf(text + 1, "%15s", w) != 1) return 0;
    if (!strcmp(w, "aceitar") || !strcmp(w, "accept")) chat_send(SAY_PLAN, "a");
    else if (!strcmp(w, "recusar") || !strcmp(w, "refuse")) chat_send(SAY_PLAN, "r");
    else if (!strcmp(w, "dar") || !strcmp(w, "give")) {
        char words[CHAT_TEXT];
        if (sscanf(text + 1, "%*s %d %23[^\n]", &n, who) == 2 && n >= 1) {
            snprintf(words, sizeof words, "g%d:%s", n - 1, who);
            chat_send(SAY_PLAN, words);
        } else {
            draft_tell(BUILD_SAID_OFFER_NONE);
        }
    } else return 0;
    return 1;
}

static void chat_send(int kind, const char* text) {
    if (kind == SAY_TEXT && plan_chat_command(text)) return;
    if (client.open && kind == SAY_PLAN) {
        net_plan_said(text);
    } else if (client.open) {
        NetSay say;
        memset(&say, 0, sizeof say);
        say.kind = kind;
        snprintf(say.text, sizeof say.text, "%s", text ? text : "");
        conn_send(&client.conn, MSG_SAY, &say, sizeof say);
    } else if (kind == SAY_PORTAL_NAME && !host.open) { /* alone: no one to tell it to, the rules take it */
        portal_rename(me, text);
    } else if (kind == SAY_PLAN && !host.open) {
        if (text && text[0] == 'g') draft_tell(BUILD_SAID_OFFER_NONE); /* alone: nobody to give it to */
        else build_notebook_said(me, text);
    } else if (kind == SAY_TEXT && !host.open && me) {
        /* Alone: a command ("/sociedade ...", "/land ...") goes to the rules as at a host;
         * words are shown on the player's own screen, as said to nobody. */
        char words[CHAT_TEXT];
        snprintf(words, sizeof words, "%s", text ? text : "");
        if (!chat_clean(words, sizeof words)) return;
        if (words[0] == '/') {
            void (*was)(Seat*, int, const char*, const char*, int) = land_tell;
            land_tell = alone_land_tell;
            if (!land_command(me, words, 0, 0)) land_say(me, LAND_SAID_USAGE, NULL, NULL, 0);
            land_tell = was;
            return;
        }
        NetSaid said;
        memset(&said, 0, sizeof said);
        said.seat = (int32_t)(me - seats);
        said.kind = SAY_TEXT;
        snprintf(said.name, sizeof said.name, "%s", me->name);
        snprintf(said.text, sizeof said.text, "%s", words);
        chat_take(&said);
    } else if (host.open && host.local) {
        static double tokens, at;
        double now = now_ms();
        tokens += (now - at) / 1000.0 * CHAT_PER_SECOND;
        if (tokens > CHAT_BURST || at == 0) tokens = CHAT_BURST;
        at = now;
        if (tokens < 1) return;
        tokens -= 1;
        host_say(host.local, host.local->name, kind, text);
    }
}

static void net_client_stop(void) {
    if (client.state) conn_close(&client.conn); /* a client that never joined has no socket to close */
    free(client.state);
    /* The host's marks of what was far: none in a game of this machine's own,
     * where they would hide survivors and players from its screen. */
    memset(&net_hidden, 0, sizeof net_hidden);
    net_pack_forget();
    if (net_mods.turn) mods_clear(), net_mods.turn++; /* the host's mods were only for its game */
    if (mod_sounds_told) mod_sounds_clear(), net_mods.sound_turn++;
    memset(&client, 0, sizeof client);
    client.conn.sock = NET_NO_SOCKET;
    net_plan_clear();
    net_placed_forget(); /* the host's plans were only for its game; the notebook is the player's and stays */
    build_said_here = build_said_here_n = build_said_host_at = 0;
}

/* Once a second, from the frame loop: how playing together went over the
 * last [seconds], for the stats and the test record (SharedIo, 972 on). */
static void net_stats(SharedIo* io, double seconds) {
    if (seconds <= 0) seconds = 1;
    io->net_role = client.open ? 2 : host.open ? 1 : 0;
    int players = 0, ping = -1;
    size_t queue = 0;
    if (client.open) {
        for (int i = 0; i < MAX_PLAYERS; i++) players += seats[i].used != 0;
        ping = client.ping_ms < 0 ? -1 : (int)(client.ping_ms + 0.5);
        queue = client.conn.out.len - client.conn.out_sent;
    } else if (host.open) {
        players = net_host_players() + (host.local != NULL);
        for (int k = 0; k < MAX_PLAYERS; k++) {
            NetClient* c = &host.clients[k];
            if (!c->seat || !c->conn.open) continue;
            if (c->ping_ms >= 0 && c->ping_ms + 0.5 > ping) ping = (int)(c->ping_ms + 0.5);
            size_t waiting = c->conn.out.len - c->conn.out_sent;
            if (waiting > queue) queue = waiting;
        }
    }
    io->net_players = players;
    io->net_ping_ms = ping;
    io->net_kb_in = (int32_t)(net_count.bytes_in / 1024 / seconds + 0.5);
    io->net_kb_out = (int32_t)(net_count.bytes_out / 1024 / seconds + 0.5);
    io->net_queue_kb = (int32_t)((queue + 1023) / 1024);
    io->net_states = (int32_t)(net_count.states / seconds + 0.5);
    io->net_lag_cm = client.open ? (int32_t)(net_count.lag * 100 + 0.5) : 0;
    memset(&net_count, 0, sizeof net_count);
}
