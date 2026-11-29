/* Wardlight: a server. It holds a world and decides everything in it for
 * the players who join over the network (net.c); it draws nothing and
 * plays no sound. The rules are the same the game runs (sim.c).
 *
 *   wardlight-server <world.hpbw> [port]
 *
 * The world is the save at that path, or a new one written there. It is
 * saved every minute while it changes, when the last player leaves, and on
 * Ctrl+C. Settings, as for the game: WARDLIGHT_SEED and WARDLIGHT_CHUNKS
 * (a new world), WARDLIGHT_CREATIVE, WARDLIGHT_PEACEFUL,
 * WARDLIGHT_DAY_SECONDS, WARDLIGHT_CREATURES; WARDLIGHT_TICKS is the steps
 * per second (60), and WARDLIGHT_SERVER_SECONDS stops it after a while
 * (for tests). Mods are not loaded yet: clients could not show them.
 * WARDLIGHT_MAX_PLAYERS is how many may play at once (32; 1 to 128, the
 * seats there are), WARDLIGHT_GROUP_MAX the most players in a group (8; 2
 * to 128). Copies of the save are kept beside it, <world>.bak1 the
 * newest: WARDLIGHT_BACKUPS is how many (5; 0 for none) and
 * WARDLIGHT_BACKUP_MINUTES how far apart (30). Whoever runs it can type
 * commands (help lists them): players, kick, ban, pardon, bans, save,
 * backup, password, say, textures, stop. Banned players are kept in <world>.banned.
 * A password for coming in is set with the password command, or before
 * starting with --set-password <world.hpbw> (it reads a line). What is
 * kept of it, in <world>.password, is not the password and cannot be
 * turned back into it (secret.c).
 * Texture packs (texpacks.c) are read from <world>.textures/ (or
 * WARDLIGHT_TEXTURES), one folder each; each player chooses one, or the
 * game's own. WARDLIGHT_TEXTURE_PACK=<folder or name> shows everyone that
 * one, and the textures command changes it while the server runs.
 * WARDLIGHT_CONSOLE=<path> reads the commands from a FIFO there instead of
 * the keyboard (a server run as a service).
 * WARDLIGHT_SERVER_STATS=<seconds> says, that often, how much of the
 * machine a step takes and what goes through the network for each player
 * (the load test, tools/load.sh, reads it), and the rules' step by part
 * (prof.c).
 * WARDLIGHT_TEST_FORMS=1 (tests) gives blocks around the start every form.
 * WARDLIGHT_TEST_LAMPPOSTS=<n> (tests, measures) puts n Lamp-posts over the world.
 * WARDLIGHT_TEST_OTHER_SIDE=a:b (tests) takes the players to the other
 * side a steps after two of them are in, and back b steps after.
 *
 * In a world with several players the other side is one place for all of
 * them: it opens when the group is together (step.c). */
#include "sim.c"
#include "net.c"

/* What the rules ask to be heard goes to the player it is for. */
static void play_sound(int id, float gain, float pan, float pitch) { net_heard_elsewhere(EVENT_SOUND, id, 0, gain, pan, pitch); }
static void play_player(int which, float gain) { net_heard_elsewhere(EVENT_PLAYER, which, 0, gain, 0, 0); }
static void say_hint(int which, double again) { net_heard_elsewhere(EVENT_HINT, which, 0, (float)again, 0, 0); }
static void read_note_aloud(int note) { net_heard_elsewhere(EVENT_NOTE, note, 0, 0, 0, 0); }
/* What a client's sound files hold is not known here: the rules are told
 * every sound exists, and a client without one plays its stand-in. */
static int has_sound(int id) { (void)id; return 1; }
static int has_player_sound(int which) { (void)which; return 1; }
static double hint_silence(void) { return 1000; }
static int is_phone_note(int note) { return note == 2 || note == 4 || note == 6; } /* audio.c: phone_voices */
static int hum_plays(void) { return 0; }

/* ---- How much a step takes, for whoever runs the server ------------------ */

/* The time this process has used, in ms (on a machine that cannot say: the
 * time gone by). */
static double cpu_ms(void) {
#ifdef CLOCK_PROCESS_CPUTIME_ID
    struct timespec t;
    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t) == 0) return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
#endif
    return now_ms();
}

/* The memory the process holds now, in MB (-1: not known here). */
static double resident_mb(void) {
    double mb = -1;
#ifdef __linux__
    FILE* f = fopen("/proc/self/statm", "r");
    long pages, resident;
    if (f && fscanf(f, "%ld %ld", &pages, &resident) == 2) mb = resident * (double)sysconf(_SC_PAGESIZE) / (1024.0 * 1024.0);
    if (f) fclose(f);
#endif
    return mb;
}

/* What the steps since the last report took: CPU in each part, the worst
 * step, and how many steps came late. */
static struct {
    double receive, rules, send, worst, since;
    int steps, late;
} load;

static void load_report(double now) {
    int players = net_host_players();
    double seconds = (now - load.since) / 1000;
    if (load.steps <= 0 || seconds <= 0) return;
    double per = 1.0 / load.steps, total = load.receive + load.rules + load.send;
    double out = net_count.bytes_out / 1024 / seconds, in = net_count.bytes_in / 1024 / seconds;
    printf("blocks: load: %d players, %.3f ms CPU a step (receive %.3f, rules %.3f, send %.3f), worst %.2f ms, %d of %d steps late; "
           "%.1f KB/s out and %.2f KB/s in a player; %.0f MB held\n",
           players, total * per, load.receive * per, load.rules * per, load.send * per, load.worst, load.late, load.steps,
           players ? out / players : 0, players ? in / players : 0, resident_mb());
    char parts[1024];
    step_parts_line(parts, sizeof parts, 0.001); /* the rules' step by part (prof.c) */
    if (parts[0]) printf("blocks: load: rules %s\n", parts);
    net_send_parts_line(parts, sizeof parts); /* the send by part, ms a step */
    if (parts[0]) printf("blocks: load: send %s\n", parts);
    if (host.held_back) printf("blocks: load: %ld states held back for players still taking the ones before\n", host.held_back);
    host.held_back = 0;
    net_count.bytes_in = net_count.bytes_out = 0;
    memset(&load, 0, sizeof load);
    load.since = now;
}

static volatile sig_atomic_t stop_asked;
static void ask_stop(int sig) { (void)sig; stop_asked = 1; }

/* ---- Copies of the save -------------------------------------------------- */

static int copy_file(const char* from, const char* to) {
    FILE* in = fopen(from, "rb");
    if (!in) return 0;
    char tmp[4096 + 8];
    snprintf(tmp, sizeof tmp, "%s.tmp", to);
    FILE* out = fopen(tmp, "wb");
    static char buf[65536];
    size_t n;
    int ok = out != NULL;
    while (ok && (n = fread(buf, 1, sizeof buf, in)) > 0) ok = fwrite(buf, 1, n, out) == n;
    fclose(in);
    if (out && fclose(out) != 0) ok = 0;
    if (ok) {
        remove(to); /* rename does not replace a file on Windows */
        ok = rename(tmp, to) == 0;
    }
    if (!ok) remove(tmp);
    return ok;
}

/* Keeps the save as it is now as <save>.bak1, the ones before it moving up
 * to .bak2 ... .bak<keep>, and the oldest going. To bring one back: stop
 * the server and put it in the save's place. */
static int backup_save(const char* save_path, int keep) {
    char from[4096], to[4096];
    if (keep < 1) return 0;
    FILE* there = fopen(save_path, "rb");
    if (!there) return 0;
    fclose(there);
    for (int i = keep - 1; i >= 1; i--) {
        snprintf(from, sizeof from, "%s.bak%d", save_path, i);
        snprintf(to, sizeof to, "%s.bak%d", save_path, i + 1);
        remove(to);
        rename(from, to);
    }
    snprintf(to, sizeof to, "%s.bak1", save_path);
    return copy_file(save_path, to);
}

/* ---- Who is not let in, kept beside the save ----------------------------- */

static void bans_path(const char* save_path, char* out, size_t size) { snprintf(out, size, "%s.banned", save_path); }

/* One player a line: their number, then the name they had. */
static void bans_load(const char* save_path) {
    char path[4096], line[128];
    bans_path(save_path, path, sizeof path);
    FILE* f = fopen(path, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        unsigned long long id = 0;
        char name[PLAYER_NAME] = "";
        if (sscanf(line, "%llu %23[^\r\n]", &id, name) >= 1 && id) net_host_ban(id, name);
    }
    fclose(f);
}

static void bans_save(const char* save_path) {
    char path[4096];
    bans_path(save_path, path, sizeof path);
    if (!host.banned_count) {
        remove(path);
        return;
    }
    FILE* f = fopen(path, "w");
    if (!f) return;
    for (int i = 0; i < host.banned_count; i++) {
        char name[PLAYER_NAME];
        snprintf(name, sizeof name, "%s", host.banned[i].name);
        for (char* c = name; *c; c++)
            if ((unsigned char)*c < 32) *c = '?';
        fprintf(f, "%llu %s\n", (unsigned long long)host.banned[i].id, name);
    }
    fclose(f);
}

/* ---- The password, kept beside the save ---------------------------------- */

static void secret_path(const char* save_path, char* out, size_t size) { snprintf(out, size, "%s.password", save_path); }

static void password_load(const char* save_path) {
    char path[4096], line[256];
    secret_path(save_path, path, sizeof path);
    FILE* f = fopen(path, "r");
    if (!f) return;
    if (!fgets(line, sizeof line, f) || !secret_read(&host.secret, line))
        printf("blocks: %s is not what this server wrote: no password is asked for\n", path);
    fclose(f);
}

/* Keeps what the host has of the password (or removes the file when it has none). */
static int password_save(const char* save_path) {
    char path[4096], line[256];
    secret_path(save_path, path, sizeof path);
    if (!host.secret.set) {
        remove(path);
        return 1;
    }
    secret_write(&host.secret, line, sizeof line);
    FILE* f = fopen(path, "w");
    if (!f) return 0;
    int ok = fputs(line, f) >= 0;
    return fclose(f) == 0 && ok;
}

/* Sets the password (an empty one: none) and keeps it. Says how it went. */
static void password_set(const char* save_path, const char* password) {
    if (!net_host_password(password)) printf("blocks: that password could not be set (at most %d bytes)\n", SECRET_MAX_PASSWORD);
    else if (!password_save(save_path)) printf("blocks: the password is set, but could NOT be kept for next time\n");
    else printf("blocks: %s\n", host.secret.set ? "a password is asked for from now on" : "no password is asked for from now on");
}

/* ---- What whoever runs the server types ---------------------------------- */

/* Lines from the keyboard (or whatever stdin is), read by a thread of
 * their own so the game never waits for them. */
#define CONSOLE_LINES 8
static struct {
    pthread_mutex_t lock;
    char lines[CONSOLE_LINES][128];
    int count;
} console = {.lock = PTHREAD_MUTEX_INITIALIZER};

/* Where the lines come from: stdin, or, with WARDLIGHT_CONSOLE=<path> (a
 * server run as a service, with no keyboard: docs/server.md), a FIFO at
 * that path, made when missing, that anyone allowed to write there types
 * into (echo players > <path>). The server holds it open for writing too,
 * so it never ends when a writer goes. */
static int console_fd;
static void console_open(void) {
#ifndef _WIN32
    const char* path = getenv("WARDLIGHT_CONSOLE");
    if (!path || !*path) return;
    struct stat st;
    if (stat(path, &st) != 0 && mkfifo(path, 0600) != 0) {
        printf("blocks: could not make %s: commands come from the keyboard\n", path);
        return;
    }
    int fd = stat(path, &st) == 0 && S_ISFIFO(st.st_mode) ? open(path, O_RDWR) : -1;
    if (fd < 0) {
        printf("blocks: %s is not a FIFO this server may read: commands come from the keyboard\n", path);
        return;
    }
    console_fd = fd;
    printf("blocks: commands are read from %s\n", path);
#endif
}

/* Reads with read(), not stdio: a thread waiting in fgets holds stdin's
 * lock, and the program's end, which flushes every stream, would wait for
 * it until someone pressed Enter. */
static void* console_thread(void* arg) {
    (void)arg;
    char line[128], got[256];
    size_t n = 0;
    int skip = 0; /* the rest of a line too long to be a command */
    for (;;) {
        int count = (int)read(console_fd, got, sizeof got);
        if (count <= 0) break; /* the end of what was given (or no terminal at all) */
        for (int i = 0; i < count; i++) {
            char c = got[i];
            if (c == '\n') {
                line[n] = 0;
                if (n > 0 && line[n - 1] == '\r') line[n - 1] = 0;
                pthread_mutex_lock(&console.lock);
                if (!skip && console.count < CONSOLE_LINES) memcpy(console.lines[console.count++], line, sizeof line);
                pthread_mutex_unlock(&console.lock);
                n = 0;
                skip = 0;
            } else if (n + 1 < sizeof line) {
                line[n++] = c;
            } else {
                skip = 1;
            }
        }
    }
    return NULL;
}

static int console_next(char out[128]) {
    pthread_mutex_lock(&console.lock);
    int got = console.count > 0;
    if (got) {
        memcpy(out, console.lines[0], 128);
        memmove(console.lines[0], console.lines[1], sizeof console.lines[0] * (size_t)--console.count);
    }
    pthread_mutex_unlock(&console.lock);
    return got;
}

/* The world's texture pack whose folder or name is given, from 1 (0: none). */
static int server_pack_named(const char* name) {
    for (int i = 0; i < texture_pack_count; i++)
        if (!strcmp(texture_packs[i].dir, name) || !strcmp(texture_packs[i].name, name)) return i + 1;
    return 0;
}

/* Does what a typed line asks. *save and *backup are set when the world
 * should be saved, or saved and copied, now. */
static void console_do(Game* gm, const char* save_path, char* line, int* save, int* backup) {
    char* arg = strchr(line, ' ');
    if (arg) {
        *arg++ = 0;
        while (*arg == ' ') arg++;
    }
    if (!line[0]) return;
    if (!strcmp(line, "help")) {
        printf("blocks: players | kick <name or number> | ban <name or number> | pardon <name> | bans | save | backup |\n"
               "blocks: password <new one> (alone: none) | say <words for everyone> |\n"
               "blocks: textures (the world's packs) | textures <folder or name> (everyone is shown it) | textures free |\n"
               "blocks: lands | land ... | realm ... | admin ... | limit ... (land help lists them) | stop\n");
    } else if (!strcmp(line, "players")) {
        printf("blocks: %d playing, room for %d\n", seats_used(), host.limit ? host.limit : MAX_PLAYERS);
        for (int k = 0; k < MAX_PLAYERS; k++)
            if (host.clients[k].seat)
                printf("blocks:   %d %s (%s)\n", (int)(host.clients[k].seat - seats) + 1, host.clients[k].seat->name, host.clients[k].from);
    } else if ((!strcmp(line, "kick") || !strcmp(line, "ban")) && arg && *arg) {
        int ban = line[0] == 'b';
        if (!net_host_kick(gm, arg, ban)) printf("blocks: nobody playing is called %s\n", arg);
        else if (ban) bans_save(save_path);
    } else if (!strcmp(line, "pardon") && arg && *arg) {
        int n = net_host_pardon(arg);
        printf("blocks: %d let back in\n", n);
        if (n) bans_save(save_path);
    } else if (!strcmp(line, "bans")) {
        printf("blocks: %d not let in\n", host.banned_count);
        for (int i = 0; i < host.banned_count; i++) printf("blocks:   %s\n", host.banned[i].name);
    } else if (!strcmp(line, "password")) {
        password_set(save_path, arg ? arg : "");
        if (arg) memset(arg, 0, strlen(arg)); /* not left lying in memory */
    } else if (!strcmp(line, "say") && arg && *arg) {
        host_say(NULL, "", SAY_TEXT, arg); /* with no name: the server's own words */
    } else if (!strcmp(line, "textures")) { /* the texture packs: listed, one locked for everyone, or each player's choice again */
        if (!arg || !*arg) {
            printf("blocks: %d texture packs%s\n", texture_pack_count, host.pack_locked ? "" : ", each player chooses");
            for (int i = 0; i < texture_pack_count; i++)
                printf("blocks:   %s \"%s\" by %s, %d pictures %d wide%s\n", texture_packs[i].dir, texture_packs[i].name,
                       texture_packs[i].author[0] ? texture_packs[i].author : "?", texture_packs[i].textures, texture_packs[i].resolution,
                       host.pack_locked == i + 1 ? " (everyone)" : "");
        } else if (!strcmp(arg, "free")) net_host_pack(-1, 0);
        else if (!server_pack_named(arg)) printf("blocks: no texture pack is called %s\n", arg);
        else net_host_pack(server_pack_named(arg) - 1, 1);
    } else if (!strcmp(line, "lands")) {
        land_list();
    } else if (!strcmp(line, "land") || !strcmp(line, "realm") || !strcmp(line, "admin") || !strcmp(line, "limit")) {
        /* land.c's commands, as a player says them, for the world; "land" first takes where (x z), else the world's start */
        char text[320];
        int x = (int)gm->spawn_x, z = (int)gm->spawn_z, used = 0;
        const char* rest = arg ? arg : "";
        if (!strcmp(line, "land") && sscanf(rest, "%d %d %n", &x, &z, &used) >= 2) rest += used;
        snprintf(text, sizeof text, "%s %s", line, rest);
        land_command(NULL, text, x, z);
    } else if (!strcmp(line, "save")) {
        *save = 1;
    } else if (!strcmp(line, "backup")) {
        *save = *backup = 1;
    } else if (!strcmp(line, "stop")) {
        stop_asked = 1;
    } else {
        printf("blocks: no such command: %s (help lists them)\n", line);
    }
}

int main(int argc, char** argv) {
    if (argc == 4 && !strcmp(argv[1], "--invite")) { /* the code for an address and port, e.g. the router's */
        char code[NET_INVITE];
        if (!net_invite_make(argv[2], atoi(argv[3]), code)) {
            printf("usage: %s --invite <a.b.c.d> <port>\n", argv[0]);
            return 1;
        }
        printf("%s\n", code);
        return 0;
    }
    if (argc >= 2 && !strcmp(argv[1], "--find")) { /* the games heard of on the local network, for a few seconds */
        static Game layout_of;
        net_pieces_init(&layout_of); /* to tell this build's games from others */
        double seconds = argc > 2 ? atof(argv[2]) : 5, until = now_ms() + seconds * 1000;
        if (!lan_hear_start()) {
            printf("blocks: cannot listen for games on this network\n");
            return 1;
        }
        static LanGame games[LAN_GAMES];
        int n = 0;
        while (now_ms() < until) {
            n = lan_hear(games);
            net_wait(lan_in.sock, 0, 100);
        }
        for (int i = 0; i < n; i++)
            printf("blocks: found \"%s\" by %s at %s:%d, %d of %d playing%s%s\n", games[i].world, games[i].host, games[i].address,
                   games[i].port, games[i].players, games[i].limit, games[i].password ? ", with a password" : "",
                   games[i].joinable ? "" : ", another version");
        printf("blocks: %d games found\n", n);
        lan_hear_stop();
        return 0;
    }
    if (argc == 3 && !strcmp(argv[1], "--set-password")) { /* a line from stdin: the password (empty: none) */
        char typed[SECRET_MAX_PASSWORD + 8] = "";
        if (!fgets(typed, sizeof typed, stdin)) typed[0] = 0;
        typed[strcspn(typed, "\r\n")] = 0;
        password_set(argv[2], typed);
        memset(typed, 0, sizeof typed);
        return 0;
    }
    if (argc < 2) {
        printf("usage: %s <world.hpbw> [port]\n       %s --invite <a.b.c.d> <port>\n       %s --set-password <world.hpbw>\n       %s --find [seconds]\n", argv[0],
               argv[0], argv[0], argv[0]);
        return 2;
    }
    const char* save_path = argv[1];
    int port = argc > 2 ? atoi(argv[2]) : NET_PORT;
    setvbuf(stdout, NULL, _IOLBF, 0);
    signal(SIGINT, ask_stop);
    signal(SIGTERM, ask_stop);

    const char* chunks_env = getenv("WARDLIGHT_CHUNKS");
    if (chunks_env && atoi(chunks_env) >= 4 && atoi(chunks_env) <= MAX_CHUNKS) world_chunks = atoi(chunks_env);
    const char* seed_env = getenv("WARDLIGHT_SEED");
    if (seed_env) world_seed = abs(atoi(seed_env) % 1000000);
    creative = getenv("WARDLIGHT_CREATIVE") != NULL;

    static Game gm;
    shared_world = 1;
    game_init(&gm);
    load_mods(save_path); /* the world's mods run here; whoever joins is told what to draw of them (mods_net.c) */
    int loaded = game_open_world(&gm, save_path, 0);
    game_place_player(&gm, loaded);
    if (getenv("WARDLIGHT_TEST_FORMS")) { /* tests: blocks of every form around the start, for whoever joins */
        int k = 0;
        for (int dx = -8; dx <= 8; dx += 2)
            for (int dz = -8; dz <= 8; dz += 2, k++) {
                int x = (int)gm.spawn_x + dx, z = (int)gm.spawn_z + dz, y = WY - 1;
                while (y > 0 && block_at(x, y, z) == AIR) y--;
                set_form(x, y, z, MAKE_FORM(SHAPE_HALF + k % (SHAPES_KNOWN - SHAPE_HALF), k / 5 % 4, k / 20 % 2));
            }
        printf("blocks: %d blocks with a form around the start\n", net_forms_count(NULL));
    }
    if (getenv("WARDLIGHT_TEST_LAMPPOSTS")) { /* tests and measures: that many Lamp-posts over the world */
        int want = atoi(getenv("WARDLIGHT_TEST_LAMPPOSTS")), made = 0;
        for (int k = 0; k < want * 4 && made < want && made < LAMPPOSTS_MOST; k++) {
            int x = 2 + (int)(hash3(k, 31, world_seed) % (uint32_t)(WX - 4)), z = 2 + (int)(hash3(k, 32, world_seed) % (uint32_t)(WZ - 4));
            int y = WY - 2;
            while (y > 1 && !is_solid(block_at(x, y, z))) y--;
            set_block(x, y + 1, z, LAMPPOST);
            made += lamppost_at(x, y + 1, z) >= 0;
        }
        printf("blocks: %d Lamp-posts over the world\n", made);
    }
    game_share(&gm);
    gm.survival = !creative;
    scripts_load();
    net_host_script_say(); /* what a script says to a player goes to them; else to the log */
    scripts_start();
    if (getenv("WARDLIGHT_DAY_SECONDS") && atof(getenv("WARDLIGHT_DAY_SECONDS")) >= 10)
        gm.day_seconds = (float)atof(getenv("WARDLIGHT_DAY_SECONDS"));
    night_limit = creative || getenv("WARDLIGHT_PEACEFUL") ? 0 : 10;
    laws_options(getenv("WARDLIGHT_COLD"), getenv("WARDLIGHT_FIRE"), getenv("WARDLIGHT_FURNACES")); /* the world's cold and fire (laws.c) */
    laws_options_more(getenv("WARDLIGHT_FURNACES"), getenv("WARDLIGHT_PARTS")); /* furnaces and parts (laws.c) */
    if (getenv("WARDLIGHT_CREATURES")) {
        int n = atoi(getenv("WARDLIGHT_CREATURES"));
        spawn_creatures(n < 0 ? 0 : n > MAX_CREATURES ? MAX_CREATURES : n);
    }
    int ticks = getenv("WARDLIGHT_TICKS") ? atoi(getenv("WARDLIGHT_TICKS")) : 60;
    if (ticks < 10 || ticks > 120) ticks = 60;
    double run_seconds = getenv("WARDLIGHT_SERVER_SECONDS") ? atof(getenv("WARDLIGHT_SERVER_SECONDS")) : 0;
    /* Testing: at these steps with two players in, they are taken to the other side and brought back (the first [goers] of them; 0: both). */
    int there_at = 0, back_at = 0, goers = 0, steps_together = 0;
    if (getenv("WARDLIGHT_TEST_OTHER_SIDE")) sscanf(getenv("WARDLIGHT_TEST_OTHER_SIDE"), "%d:%d:%d", &there_at, &back_at, &goers);

    int backups = getenv("WARDLIGHT_BACKUPS") ? atoi(getenv("WARDLIGHT_BACKUPS")) : 5;
    if (backups < 0 || backups > 99) backups = 5;
    double backup_minutes = getenv("WARDLIGHT_BACKUP_MINUTES") ? atof(getenv("WARDLIGHT_BACKUP_MINUTES")) : 30;
    if (backup_minutes < 1) backup_minutes = 30;
    net_host_limit(getenv("WARDLIGHT_MAX_PLAYERS") ? atoi(getenv("WARDLIGHT_MAX_PLAYERS")) : NET_SERVER_PLAYERS);
    if (getenv("WARDLIGHT_GROUP_MAX") && atoi(getenv("WARDLIGHT_GROUP_MAX")) >= 2 && atoi(getenv("WARDLIGHT_GROUP_MAX")) <= GROUP_MOST)
        group_limit = atoi(getenv("WARDLIGHT_GROUP_MAX"));
    bans_load(save_path);
    password_load(save_path);
    /* The world as it was found, before anything here changes it. */
    if (loaded && backup_save(save_path, backups)) printf("blocks: kept a copy of the world as it was (%s.bak1)\n", save_path);

    if (!net_host_start(&gm, port)) {
        printf("blocks: could not listen on port %d\n", port);
        return 1;
    }
    particles_tap = host_particles;
    sounds_tap = host_sound_at;
    texture_packs_find(save_path); /* the world's texture packs (texpacks.c), for each player to choose from */
    for (int i = 0; i < texture_pack_count; i++)
        printf("blocks: texture pack %s (\"%s\" by %s): %d pictures %d wide\n", texture_packs[i].dir, texture_packs[i].name,
               texture_packs[i].author[0] ? texture_packs[i].author : "?", texture_packs[i].textures, texture_packs[i].resolution);
    if (getenv("WARDLIGHT_TEXTURE_PACK") && *getenv("WARDLIGHT_TEXTURE_PACK")) {
        if (!server_pack_named(getenv("WARDLIGHT_TEXTURE_PACK"))) printf("blocks: no texture pack is called %s\n", getenv("WARDLIGHT_TEXTURE_PACK"));
        else net_host_pack(server_pack_named(getenv("WARDLIGHT_TEXTURE_PACK")) - 1, 1);
    }
    printf("blocks: world %s, %dx%d chunks, seed %d\n", loaded ? "loaded" : "built", world_chunks, world_chunks, world_seed);
    printf("blocks: serving on port %d, %d steps a second, a state of %d bytes\n", port, ticks, (int)net_state_size);
    net_invite_say(port);
    char world_name[LAN_WORLD];
    net_world_name(save_path, world_name, sizeof world_name);
    lan_say_start(world_name, getenv("WARDLIGHT_SERVER_NAME") ? getenv("WARDLIGHT_SERVER_NAME") : "server", port);
    printf("blocks: room for %d players, %d not let in, %s; type help for the commands\n", host.limit ? host.limit : MAX_PLAYERS,
           host.banned_count, host.secret.set ? "a password is asked for" : "no password");
    pthread_t reader;
    console_open();
    if (pthread_create(&reader, NULL, console_thread, NULL) == 0) pthread_detach(reader);

    double stats_seconds = getenv("WARDLIGHT_SERVER_STATS") ? atof(getenv("WARDLIGHT_SERVER_STATS")) : 0;
    const double step_ms = 1000.0 / ticks, started = now_ms();
    load.since = started;
    step_parts_on = stats_seconds > 0;
    double next = started, last_save = started, last_backup = started;
    int changed_since_backup = 0;
    int players_before = 0;
    while (!stop_asked && (run_seconds <= 0 || now_ms() - started < run_seconds * 1000)) {
        double t0 = cpu_ms();
        net_host_receive(&gm);
        double t1 = cpu_ms();
        if (there_at > 0 && seats_used() >= 2) {
            steps_together++;
            for (int i = 0, went = 0; i < MAX_PLAYERS; i++) {
                if (!seats[i].used || (goers > 0 && went++ >= goers)) continue;
                if (steps_together == there_at) enter_other_side(&seats[i], 1);
                if (steps_together == back_at) leave_other_side(&seats[i], 0, gm.spawn_x, gm.spawn_y, gm.spawn_z);
            }
        }
        game_step_all(&gm, (float)(step_ms / 1000));
        memset(particles, 0, sizeof particles); /* nobody looks at them here; clients make their own */
        double t2 = cpu_ms();
        net_host_send(&gm);
        double t3 = cpu_ms();
        load.receive += t1 - t0;
        load.rules += t2 - t1;
        load.send += t3 - t2;
        if (t3 - t0 > load.worst) load.worst = t3 - t0;
        load.steps++;
        /* Saved while it changes, and when the last player has left. */
        int players = net_host_players();
        double now = now_ms();
        char typed[128];
        int save_now = 0, backup_now = 0;
        while (console_next(typed)) console_do(&gm, save_path, typed, &save_now, &backup_now);
        if (world_changed) changed_since_backup = 1;
        if (save_now || (world_changed && (now - last_save > 60000 || (players == 0 && players_before > 0)))) {
            int ok = save_world(save_path);
            if (ok) world_changed = 0;
            if (save_now) printf("blocks: world %s\n", ok ? "saved" : "NOT saved");
            last_save = now;
        }
        /* A copy now and then, of a world that is saved and has changed since the last one. */
        if (backup_now || (changed_since_backup && !world_changed && now - last_backup > backup_minutes * 60000)) {
            int ok = backup_save(save_path, backups);
            if (backup_now || ok) printf("blocks: %s (%s.bak1)\n", ok ? "kept a copy of the world" : "could NOT keep a copy of the world", save_path);
            last_backup = now;
            changed_since_backup = 0;
        }
        players_before = players;
        if (stats_seconds > 0 && now - load.since >= stats_seconds * 1000) load_report(now);
        if (now - next > step_ms) load.late++; /* done a step or more after it was due */
        next += step_ms;
        if (next < now - 250) next = now; /* fell far behind: do not race to catch up */
        while ((now = now_ms()) < next) {
            int wait = (int)(next - now);
            if (wait < 1) wait = 1;
            net_wait(host.listener, 0, wait > 5 ? 5 : wait); /* wakes early for someone knocking */
            double r0 = cpu_ms();
            net_host_receive(&gm);
            load.receive += cpu_ms() - r0;
        }
    }
    net_host_stop(&gm);
    int saved = save_world(save_path);
    printf("blocks: world sum %08x after %d steps\n", (unsigned)net_world_sum(), gm.frames);
    printf("blocks: %d of %d chunks of the world were made; the blocks of every place in memory take %zu KB\n", dim_columns_made(&dims[0]),
           dims[0].chunks * dims[0].chunks, dims_bytes() / 1024);
    printf("blocks: server stopped, world %s\n", saved ? "saved" : "NOT saved");
    return saved ? 0 : 1;
}
