/* Wardlight: finding the games on the same network without typing an
 * address.
 *
 * Whoever hosts says, every two seconds, to the whole local network: the
 * world's name, the host's name, how many play and how many may, whether
 * a password is asked for, and the protocol's version. Nothing else, ever:
 * no file, no code, no address (the address is where the note came from).
 * Whoever wants to join listens, and checks each note as anything from
 * outside is checked: its size, its numbers, its words cleaned
 * (chat_clean), and no more than two notes a second from one address.
 * The app reads the same notes (BlocksDiscovery.kt). Part of net.c. */

#define LAN_PORT 24911          /* the notes; the game itself is on NET_PORT */
#define LAN_MAGIC 0x4E414C57u   /* "WLAN" */
#define LAN_EVERY_MS 2000.0
#define LAN_GONE_MS 7000.0      /* a game not heard of for this long is gone from the list */
#define LAN_GAMES 16
#define LAN_WORLD 32
#define LAN_HOST 24

typedef struct {
    uint32_t magic, version, layout; /* NET_VERSION: the same protocol can join (net_layout(): whether it is the same build) */
    uint16_t port;                   /* where the game itself listens */
    uint8_t players, limit, flags;   /* LAN_PASSWORD */
    uint8_t pad[3];
    char world[LAN_WORLD];
    char host[LAN_HOST];
} LanNote;
#define LAN_PASSWORD 1
_Static_assert(sizeof(LanNote) == 76, "the note's layout is shared with the app");

/* A game heard of. */
typedef struct {
    char address[16];   /* where its note came from, "a.b.c.d" */
    int port, players, limit, password, joinable; /* joinable: the same protocol as this game (another build may be) */
    char world[LAN_WORLD], host[LAN_HOST];
    double heard;       /* when, in ms */
} LanGame;

static int lan_port(void) {
    const char* e = getenv("WARDLIGHT_FIND_PORT"); /* tests */
    int p = e ? atoi(e) : 0;
    return p > 0 && p < 65536 ? p : LAN_PORT;
}

/* Reads a note as it came off the network. Returns 0 when it is not one. */
static int lan_note_read(const uint8_t* data, size_t n, LanNote* out) {
    if (n != sizeof *out) return 0;
    memcpy(out, data, sizeof *out);
    if (out->magic != LAN_MAGIC || out->port == 0 || out->limit == 0 || out->players > out->limit) return 0;
    chat_clean(out->world, sizeof out->world);
    chat_clean(out->host, sizeof out->host);
    out->flags &= LAN_PASSWORD;
    memset(out->pad, 0, sizeof out->pad);
    return 1;
}

/* ---- Saying it ---------------------------------------------------------- */

static struct {
    NetSocket sock;
    double next;
    LanNote note;
    struct sockaddr_in to[2];
    int tos;
} lan_out = {.sock = NET_NO_SOCKET};

/* Starts saying that this game, of world (a name to show) hosted by host,
 * may be joined on port. Returns 0 when there is no network for it. */
static int lan_say_start(const char* world, const char* host_name, int port) {
    if (!net_init()) return 0;
    NetSocket s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s == NET_NO_SOCKET) return 0;
    int one = 1;
    setsockopt(s, SOL_SOCKET, SO_BROADCAST, (const char*)&one, sizeof one);
    net_set_nonblocking(s);
    memset(&lan_out.note, 0, sizeof lan_out.note);
    lan_out.note.magic = LAN_MAGIC;
    lan_out.note.version = NET_VERSION;
    lan_out.note.layout = net_layout();
    lan_out.note.port = (uint16_t)port;
    snprintf(lan_out.note.world, sizeof lan_out.note.world, "%s", world ? world : "");
    snprintf(lan_out.note.host, sizeof lan_out.note.host, "%s", host_name ? host_name : "");
    chat_clean(lan_out.note.world, sizeof lan_out.note.world);
    chat_clean(lan_out.note.host, sizeof lan_out.note.host);
    lan_out.tos = 0;
    struct sockaddr_in* to = &lan_out.to[lan_out.tos++];
    memset(to, 0, sizeof *to);
    to->sin_family = AF_INET;
    to->sin_port = htons((uint16_t)lan_port());
    to->sin_addr.s_addr = htonl(INADDR_BROADCAST);
    const char* also = getenv("WARDLIGHT_FIND_TO"); /* tests: a machine with no broadcast */
    if (also) {
        to = &lan_out.to[lan_out.tos];
        *to = lan_out.to[0];
        if (inet_pton(AF_INET, also, &to->sin_addr) == 1) lan_out.tos++;
    }
    lan_out.sock = s;
    lan_out.next = 0;
    return 1;
}

/* Says it again when it is time: how many play now, and how many may. */
static void lan_say(int players, int limit, int password) {
    if (lan_out.sock == NET_NO_SOCKET) return;
    double now = now_ms();
    if (now < lan_out.next) return;
    lan_out.next = now + LAN_EVERY_MS;
    lan_out.note.players = (uint8_t)(players < 0 ? 0 : players > 255 ? 255 : players);
    lan_out.note.limit = (uint8_t)(limit < 1 ? 1 : limit > 255 ? 255 : limit);
    if (lan_out.note.players > lan_out.note.limit) lan_out.note.players = lan_out.note.limit;
    lan_out.note.flags = password ? LAN_PASSWORD : 0;
    for (int i = 0; i < lan_out.tos; i++)
        sendto(lan_out.sock, (const char*)&lan_out.note, sizeof lan_out.note, 0, (struct sockaddr*)&lan_out.to[i], sizeof lan_out.to[i]);
}

static void lan_say_stop(void) {
    if (lan_out.sock != NET_NO_SOCKET) net_close_socket(lan_out.sock);
    lan_out.sock = NET_NO_SOCKET;
}

/* ---- Hearing it --------------------------------------------------------- */

static struct {
    NetSocket sock;
    LanGame games[LAN_GAMES];
    int count;
    struct {
        uint32_t addr;
        double at;
    } recent[LAN_GAMES * 2]; /* who was heard last, and when: two a second from one address at most */
} lan_in = {.sock = NET_NO_SOCKET};

__attribute__((unused)) static int lan_hear_start(void) {
    if (lan_in.sock != NET_NO_SOCKET) return 1;
    if (!net_init()) return 0;
    NetSocket s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s == NET_NO_SOCKET) return 0;
    int one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char*)&one, sizeof one);
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((uint16_t)lan_port());
    if (bind(s, (struct sockaddr*)&addr, sizeof addr) != 0) {
        net_close_socket(s);
        return 0;
    }
    net_set_nonblocking(s);
    lan_in.sock = s;
    lan_in.count = 0;
    memset(lan_in.recent, 0, sizeof lan_in.recent);
    return 1;
}

/* Whether a note from addr may be read now (and counts it). */
static int lan_hear_may(uint32_t addr, double now) {
    int free_at = -1, oldest = 0;
    for (int i = 0; i < LAN_GAMES * 2; i++) {
        if (lan_in.recent[i].addr == addr && lan_in.recent[i].at > 0) {
            if (now - lan_in.recent[i].at < 500) return 0;
            lan_in.recent[i].at = now;
            return 1;
        }
        if (lan_in.recent[i].at == 0 && free_at < 0) free_at = i;
        if (lan_in.recent[i].at < lan_in.recent[oldest].at) oldest = i;
    }
    int k = free_at >= 0 ? free_at : oldest;
    lan_in.recent[k].addr = addr;
    lan_in.recent[k].at = now;
    return 1;
}

/* Takes in a note heard from addr (network order) at now. */
static void lan_hear_note(const uint8_t* data, size_t n, uint32_t addr, double now) {
    LanNote note;
    if (!lan_hear_may(addr, now) || !lan_note_read(data, n, &note)) return;
    char where[16];
    uint32_t a = ntohl(addr);
    snprintf(where, sizeof where, "%u.%u.%u.%u", (unsigned)(a >> 24), (unsigned)(a >> 16 & 255), (unsigned)(a >> 8 & 255), (unsigned)(a & 255));
    LanGame* g = NULL;
    for (int i = 0; i < lan_in.count && !g; i++)
        if (!strcmp(lan_in.games[i].address, where) && lan_in.games[i].port == note.port) g = &lan_in.games[i];
    if (!g && lan_in.count < LAN_GAMES) g = &lan_in.games[lan_in.count++];
    if (!g) return; /* the list is full: the ones already in it stay */
    memset(g, 0, sizeof *g);
    snprintf(g->address, sizeof g->address, "%s", where);
    g->port = note.port;
    g->players = note.players;
    g->limit = note.limit;
    g->password = (note.flags & LAN_PASSWORD) != 0;
    g->joinable = note.version == NET_VERSION; /* another build of the same protocol joins too (schema.c) */
    memcpy(g->world, note.world, sizeof g->world);
    memcpy(g->host, note.host, sizeof g->host);
    g->heard = now;
}

/* What has been heard: the games heard of lately, into out (room for
 * LAN_GAMES). Returns how many. */
__attribute__((unused)) static int lan_hear(LanGame* out) {
    double now = now_ms();
    uint8_t buf[256];
    for (int k = 0; k < 64 && lan_in.sock != NET_NO_SOCKET; k++) { /* no more than this a call, whatever comes */
        struct sockaddr_in from;
        socklen_t len = sizeof from;
        int n = (int)recvfrom(lan_in.sock, (char*)buf, sizeof buf, 0, (struct sockaddr*)&from, &len);
        if (n < 0) break;
        lan_hear_note(buf, (size_t)n, from.sin_addr.s_addr, now);
    }
    int kept = 0;
    for (int i = 0; i < lan_in.count; i++)
        if (now - lan_in.games[i].heard < LAN_GONE_MS) lan_in.games[kept++] = lan_in.games[i];
    lan_in.count = kept;
    memcpy(out, lan_in.games, sizeof lan_in.games[0] * (size_t)kept);
    return kept;
}

__attribute__((unused)) static void lan_hear_stop(void) {
    if (lan_in.sock != NET_NO_SOCKET) net_close_socket(lan_in.sock);
    lan_in.sock = NET_NO_SOCKET;
    lan_in.count = 0;
}
