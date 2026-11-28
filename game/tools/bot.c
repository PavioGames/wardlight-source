/* Wardlight: a player of nothing but the network, for the load test
 * (load.sh). It joins a host as the game does (net_join, net_client_step)
 * and then walks, turns, jumps, breaks and places as a person might, but
 * draws nothing and plays no sound, so that many can run on one machine
 * beside the server they load.
 *
 *   wardlight-bot <host:port> <name> <seconds> [seed]
 *
 * With BOT_TOGETHER=1 it turns back every two seconds and so stays near
 * where it came in, in the crowd. What it does follows from the seed alone, so two runs ask the same. At
 * the end it says what it took in and sent, and how it left. Exit code 0
 * when it played to the end, 3 when it could not join, 4 when the host
 * dropped it.
 *
 *   wardlight-bot --swarm <count> <host:port> <seconds> [first seed]
 *
 * plays count of them from one process (SwarmBot), with no world held.
 *
 * Build: see load.sh (with the server, and the same -DMAX_PLAYERS). */
#include "../sim.c"
#include "../net.c"

/* Nothing is heard here. */
static void play_sound(int id, float gain, float pan, float pitch) { (void)id; (void)gain; (void)pan; (void)pitch; }
static void play_player(int which, float gain) { (void)which; (void)gain; }
static void say_hint(int which, double again) { (void)which; (void)again; }
static void read_note_aloud(int note) { (void)note; }
static int has_sound(int id) { (void)id; return 1; }
static int has_player_sound(int which) { (void)which; return 1; }
static double hint_silence(void) { return 1000; }
static int is_phone_note(int note) { return note == 2 || note == 4 || note == 6; }
static int hum_plays(void) { return 0; }

static uint32_t bot_rand(uint32_t* s) {
    *s ^= *s << 13;
    *s ^= *s >> 17;
    *s ^= *s << 5;
    return *s;
}

/* ---- Many at once ------------------------------------------------------ */

/* One of a swarm: only its connection, the state as the host sends it (to
 * check every delta fits) and what it asks for. It holds no world and
 * draws nothing, so that hundreds can run in one process. */
typedef struct {
    NetConn conn;
    uint8_t* state;
    size_t state_size;
    int seat, welcomed, gone;
    SharedIo io;
    uint8_t sent[IO_SIZE];
    uint32_t seed;
    double ping_at, joined_at;
    long states;
} SwarmBot;

/* What one of the swarm asks for on this frame: as a person would, the
 * same as the single bot. */
static void swarm_ask(SwarmBot* b, int frame, int together) {
    uint32_t r = bot_rand(&b->seed);
    SharedIo* io = &b->io;
    if (frame % 120 == 0) io->look_yaw += (float)((int)(r % 200) - 100) / 100.0f + (together ? 3.14f : 0);
    io->jump = frame % 90 < 10 && (r >> 8) % 3 == 0;
    if (frame % 90 == 30) { io->look_pitch = 1.2f; io->move_y = 0; }
    if (frame % 90 == 34) io->breaks++;
    if (frame % 90 == 60) io->places++;
    if (frame % 90 == 64) { io->look_pitch = 0; io->move_y = 1; }
    io->view_distance = 6;
}

/* wardlight-bot --swarm <count> <host:port> <seconds> [first seed]: count
 * players from one process, joining two a second. */
static int swarm(int count, const char* address, double seconds, int first) {
    char hostname[256];
    snprintf(hostname, sizeof hostname, "%s", address);
    char* colon = strrchr(hostname, ':');
    if (!colon) return 2;
    *colon = 0;
    int port = atoi(colon + 1);
    SwarmBot* bots = calloc((size_t)count, sizeof *bots);
    if (!bots || !net_init()) return 3;
    static Game gm;
    game_init(&gm);
    net_pieces_init(&gm);
    int together = getenv("BOT_TOGETHER") && *getenv("BOT_TOGETHER");
    double join_every = getenv("BOT_JOIN_MS") ? atof(getenv("BOT_JOIN_MS")) : 500;
    /* BOT_STALL=<n>:<at>:<for>: the first n stop reading (and saying
     * anything) at seconds in, for seconds, as a phone put in a pocket. */
    int stallers = 0;
    double stall_at = 0, stall_for = 0;
    if (getenv("BOT_STALL")) sscanf(getenv("BOT_STALL"), "%d:%lf:%lf", &stallers, &stall_at, &stall_for);
    const double frame_ms = 1000.0 / 60;
    double start = now_ms(), next = start;
    int started = 0, frame = 0;
    long bad = 0;
    static uint8_t packed[IO_SIZE], delta[IO_SIZE + IO_SIZE / 16384 + 16];
    while (now_ms() - start < seconds * 1000) {
        double now = now_ms();
        /* The next one knocks. */
        if (started < count && now - start >= started * join_every) {
            SwarmBot* b = &bots[started];
            b->seed = (uint32_t)(first + started) * 2654435761u + 1;
            b->io.look_yaw = (float)(bot_rand(&b->seed) % 628) / 100.0f;
            b->io.move_y = 1;
            b->io.chest_open = -1;
            b->joined_at = now;
            NetSocket s = socket(AF_INET, SOCK_STREAM, 0);
            struct sockaddr_in to;
            memset(&to, 0, sizeof to);
            to.sin_family = AF_INET;
            to.sin_port = htons((uint16_t)port);
            to.sin_addr.s_addr = inet_addr(hostname);
            net_set_nonblocking(s);
            connect(s, (struct sockaddr*)&to, sizeof to);
            conn_open(&b->conn, s);
            NetHello h = {NET_MAGIC, net_protocol(), net_layout(), 0, 0x737761726d000000ull + (uint64_t)(first + started), {0}, net_update()};
            snprintf(h.name, sizeof h.name, "swarm%d", first + started);
            conn_send(&b->conn, MSG_HELLO, &h, sizeof h);
            started++;
        }
        for (int i = 0; i < started; i++) {
            SwarmBot* b = &bots[i];
            if (b->gone) continue;
            double in = (now - b->joined_at) / 1000;
            if (i < stallers && in >= stall_at && in < stall_at + stall_for) continue; /* in the pocket */
            conn_fill(&b->conn);
            int type;
            const uint8_t* payload;
            size_t n;
            while (b->conn.open && conn_next(&b->conn, &type, &payload, &n)) {
                if (type == MSG_WELCOME && n == sizeof(NetWelcome) && !b->welcomed) {
                    NetWelcome w;
                    memcpy(&w, payload, sizeof w);
                    b->seat = w.seat;
                    b->state_size = (size_t)w.state_size;
                    b->state = calloc(1, b->state_size);
                    b->welcomed = 1;
                } else if (type == MSG_STATE && b->state) {
                    if (!net_decode_delta(b->state, b->state_size, payload, n)) bad++, b->conn.open = 0;
                    b->states++;
                } else if (type == MSG_PING && n == sizeof(double)) {
                    conn_send(&b->conn, MSG_PONG, payload, n);
                } else if (type == MSG_REFUSED) {
                    b->conn.open = 0;
                }
            }
            if (!b->conn.open) {
                printf("blocks: swarm%d was dropped after %.1f s, %ld states\n", first + i, (now - b->joined_at) / 1000, b->states);
                b->gone = 1;
                continue;
            }
            if (b->states) {
                swarm_ask(b, frame, together);
                io_app_pack(&b->io, packed);
                size_t app = io_app_bytes();
                if (memcmp(packed, b->sent, app)) conn_send(&b->conn, MSG_INPUT, delta, net_encode_delta(b->sent, packed, app, delta));
                net_ping(&b->conn, &b->ping_at);
            }
            conn_flush(&b->conn);
        }
        frame++;
        next += frame_ms;
        now = now_ms();
        if (next < now - 250) next = now;
        if (next > now) usleep((useconds_t)((next - now) * 1000));
    }
    double took = (now_ms() - start) / 1000;
    int played = 0;
    long states = 0;
    for (int i = 0; i < count; i++) {
        played += bots[i].states > 0 && !bots[i].gone;
        states += bots[i].states;
        if (bots[i].conn.sock != NET_NO_SOCKET) conn_close(&bots[i].conn);
        free(bots[i].state);
    }
    printf("blocks: swarm of %d: %d played to the end, %d dropped, %d never in; %.1f KB/s in each, %ld bad states, %.0f states a second each\n",
           count, played, count - played - (count - started), count - started, net_count.bytes_in / 1024 / took / (played ? played : 1), bad,
           states / took / (count ? count : 1));
    free(bots);
    return played == count ? 0 : 4;
}

int main(int argc, char** argv) {
    if (argc >= 5 && !strcmp(argv[1], "--swarm")) return swarm(atoi(argv[2]), argv[3], atof(argv[4]), argc > 5 ? atoi(argv[5]) : 0);
    if (argc < 4) {
        printf("usage: %s <host:port> <name> <seconds> [seed]\n", argv[0]);
        return 2;
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    double seconds = atof(argv[3]);
    uint32_t seed = argc > 4 ? (uint32_t)atoi(argv[4]) * 2654435761u + 1 : 12345;
    static Game gm;
    static SharedIo io;
    game_init(&gm);
    net_pieces_init(&gm);
    io.chest_open = -1;
    uint64_t id = 0x6b6f6200000000ull + (seed & 0xffffff); /* a profile number of its own */
    if (!net_join(&gm, argv[1], id, argv[2], &io)) {
        printf("blocks: bot %s could not join: %s\n", argv[2], client.error);
        return 3;
    }
    /* Each faces its own way and goes; now and then it turns, jumps, looks
     * down to break what is before it and puts it back. */
    io.look_yaw = (float)(bot_rand(&seed) % 628) / 100.0f;
    io.look_pitch = 0;
    io.move_y = 1;
    const double frame_ms = 1000.0 / 60;
    double start = now_ms(), next = start, kb_in = 0, kb_out = 0;
    int frames = 0, breaks = 0, places = 0, ended = 0;
    int together = getenv("BOT_TOGETHER") && *getenv("BOT_TOGETHER"); /* back and forth, staying near where it came in */
    while (now_ms() - start < seconds * 1000) {
        uint32_t r = bot_rand(&seed);
        if (frames % 120 == 0) io.look_yaw += (float)((int)(r % 200) - 100) / 100.0f + (together ? 3.14f : 0);
        io.jump = frames % 90 < 10 && (r >> 8) % 3 == 0;
        if (frames % 90 == 30) { io.look_pitch = 1.2f; io.move_y = 0; } /* stops and looks down */
        if (frames % 90 == 34) { io.breaks++; breaks++; }
        if (frames % 90 == 60) { io.places++; places++; }
        if (frames % 90 == 64) { io.look_pitch = 0; io.move_y = 1; }
        client.view = 6; /* chunks, as far as a phone shows */
        if (!net_client_step(&io, (float)(frame_ms / 1000))) {
            ended = 1;
            break;
        }
        frames++;
        kb_in += net_count.bytes_in / 1024;
        kb_out += net_count.bytes_out / 1024;
        net_count.bytes_in = net_count.bytes_out = 0;
        next += frame_ms;
        double now = now_ms();
        if (next < now - 250) next = now;
        if (next > now) usleep((useconds_t)((next - now) * 1000));
    }
    double took = (now_ms() - start) / 1000;
    if (took <= 0) took = 1;
    printf("blocks: bot %s %s after %.1f s: %.1f KB/s in, %.2f KB/s out, %d states, %d breaks, %d places, at %.0f %.0f\n", argv[2],
           ended ? "was dropped" : "played to the end", took, kb_in / took, kb_out / took, client.states_got, breaks, places, me->body.x,
           me->body.z);
    net_client_stop();
    return ended ? 4 : 0;
}
