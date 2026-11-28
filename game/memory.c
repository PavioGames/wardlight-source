/* Wardlight: the memory ceiling. On a phone the game keeps under
 * MEMORY_PHONE_MB, and as it nears that it lets go of what can come back:
 * the blocks and meshes far from every player, the sounds that are silent,
 * how far the screen shows and how much may wait to go out to each player.
 * What it lets go of never changes the game: a column put away reads the
 * same, a mesh is made again, a sound is decoded again.
 *
 * This part decides how deep to cut (memory_decide) and does the cuts the
 * rules and the network own; the drawing does its own (blocks.c, mesh.c,
 * audio.c) with the cut this says. No drawing here: the tests build it. */

#define MEMORY_PHONE_MB 300
#define MEMORY_CUTS 4 /* 0: nothing let go of; 4: everything that can be */
/* From this cut on the app lets the residents' voice (Piper) go when the
 * conversation leaves the screen, and opens it again for the next line; the
 * speech recognizer's model stays open while the game runs, as closing it
 * between says got in the way (VoiceTalk.kt, MEMORY_CUT_VOICE there). */
#define MEMORY_CUT_VOICE 2

/* What the game counts it holds. */
typedef struct {
    size_t blocks;  /* every place's blocks, and the places that wait (dims_bytes) */
    size_t queues;  /* waiting to go out to other players (net_queued) */
    size_t meshes;  /* the chunks' vertex buffers, for the graphics driver */
    size_t sounds;  /* decoded sounds */
    size_t process; /* what the system says the program holds and cannot drop (memory_held_bytes; 0: it does not say) */
    int meshes_apart; /* 1: process is the whole program as the system counts it, and the meshes may be kept apart */
    size_t voice;   /* the app's speech recognizer and residents' voice, open, as measured (PiperVoice.kt, VoiceMemory; within process when the system says) */
} MemoryUse;

/* What is not counted above when the system says nothing (textures, the
 * fixed tables, the code, the app around the game): as measured on a PC. */
#define MEMORY_UNCOUNTED (96u << 20)

/* How the cut is kept from swinging: what the system says a program takes
 * rises and falls by tens of MB by itself (the app's own heap filling and
 * being swept, the graphics driver), more than a cut lets go of. */
#define MEMORY_GAP 5.0f       /* seconds at least between two changes, but over the ceiling itself */
#define MEMORY_WINDOW 20      /* seconds of highs a step back looks back on */
#define MEMORY_HOLD 10.0f     /* seconds well under the mark before a step back... */
#define MEMORY_BOUNCES_MOST 4 /* ...doubled for each time the last one came back (10 to 160 s) */
#define MEMORY_BOUNCE 60.0f   /* a step deeper this soon after a step back: that one came back */
#define MEMORY_STEADY 120.0f  /* this long with no change and never over the mark forgives one of them */

static struct {
    size_t ceiling; /* bytes; 0: no ceiling (a PC, a server) */
    int cut;        /* how deep, 0 to MEMORY_CUTS */
    float since;    /* seconds since the cut last changed */
    float calm;     /* seconds the game has been well enough under the mark to step back */
    size_t total;   /* as last counted (memory_total) */
    size_t highs[MEMORY_WINDOW]; /* the highest total in each of the last seconds */
    int high_at;                 /* the slot of this second */
    int high_slots;              /* how many of them hold a second already (0 to MEMORY_WINDOW) */
    float high_age;              /* how far into this second */
    size_t counted_at[MEMORY_CUTS + 1]; /* what the game counted of its own when each cut began */
    int bounces;                 /* steps back that came back soon, lately (0 to MEMORY_BOUNCES_MOST) */
    float since_back;            /* seconds since the last step back */
    float steady;                /* seconds since the cut changed, the game was over the mark or a bounce was forgiven */
} memory;

/* The ceiling: MEMORY_PHONE_MB on a phone, none elsewhere, unless
 * WARDLIGHT_MEMORY_MB says otherwise (0: none). */
static void memory_init(void) {
#ifdef __ANDROID__
    size_t mb = MEMORY_PHONE_MB;
#else
    size_t mb = 0;
#endif
    const char* env = getenv("WARDLIGHT_MEMORY_MB");
    if (env && atoi(env) >= 0 && atoi(env) <= 65536) mb = (size_t)atoi(env);
    memset(&memory, 0, sizeof memory);
    memory.ceiling = mb << 20;
    memory.since = memory.since_back = 1e6f; /* long ago */
}

/* What the system says of this program's memory (Linux and Android from
 * 4.14: /proc/self/smaps_rollup, and /proc/self/smaps for the devices). */
typedef struct {
    size_t resident; /* all the system holds for it in memory now */
    size_t own;      /* what it wrote itself (its heaps, the app's) and can only give back by letting go of it:
                        anonymous and shared memory, and what of it the system swapped out */
    size_t swapped;  /* of own, what is swapped out (not resident) */
    size_t device;   /* what the graphics driver keeps for it mapped from the device (some phones' video memory) */
    size_t files;    /* code and files it reads (the game, the app, the system's libraries, the driver), which
                        the system may drop when it needs the room and read again */
} MemorySplit;

#if defined(__linux__) || defined(__ANDROID__) /* the systems that say it so */
/* A line of smaps_rollup into s; *seen gets 1 for Rss, 2 for Anonymous. */
static void memory_rollup_line(const char* line, MemorySplit* s, int* seen) {
    unsigned long long kb;
    if (sscanf(line, "Rss: %llu kB", &kb) == 1) s->resident = (size_t)kb << 10, *seen |= 1;
    else if (sscanf(line, "Anonymous: %llu kB", &kb) == 1) s->own += (size_t)kb << 10, *seen |= 2;
    else if (sscanf(line, "Shmem: %llu kB", &kb) == 1) s->own += (size_t)kb << 10;
    else if (sscanf(line, "Swap: %llu kB", &kb) == 1) s->own += (size_t)kb << 10, s->swapped += (size_t)kb << 10;
}

/* Whether a mapping's name is a graphics driver's device. */
static int memory_gpu_device(const char* name) {
    static const char* gpus[] = {"/dev/mali", "/dev/kgsl", "/dev/dri/", "/dev/nvidia", "/dev/pvr", "/dev/dxg"};
    for (size_t k = 0; k < sizeof gpus / sizeof gpus[0]; k++)
        if (strncmp(name, gpus[k], strlen(gpus[k])) == 0) return 1;
    return 0;
}

/* A line of smaps into *device: a mapping's first line says whether it is
 * a graphics device's (*in_device), and its Rss counts if it is. */
static void memory_smaps_line(const char* line, int* in_device, size_t* device) {
    unsigned long long kb;
    const char* space = strchr(line, ' ');
    const char* dash = strchr(line, '-');
    if (dash && space && dash < space && isxdigit((unsigned char)line[0])) { /* "start-end perms offset dev inode name" */
        const char* name = line;
        for (int field = 0; field < 5 && name; field++) {
            name = strchr(name, ' ');
            while (name && *name == ' ') name++;
        }
        *in_device = name && memory_gpu_device(name);
    } else if (*in_device && sscanf(line, "Rss: %llu kB", &kb) == 1) {
        *device += (size_t)kb << 10;
    }
}
#endif

/* What the system says of this program now, read where it is asked
 * (memory_read does it from the watcher, below): smaps_rollup each time,
 * and every mapping (smaps, for the devices) when [devices]; *device
 * keeps the last devices read. Returns 0 when the system does not say. */
static int memory_read_now(MemorySplit* s, int devices, size_t* device) {
    memset(s, 0, sizeof *s);
#if defined(__linux__) || defined(__ANDROID__)
    char line[512];
    int seen = 0;
    FILE* f = fopen("/proc/self/smaps_rollup", "r");
    if (!f) return 0;
    while (fgets(line, sizeof line, f)) memory_rollup_line(line, s, &seen);
    fclose(f);
    if (seen != 3) {
        memset(s, 0, sizeof *s);
        return 0;
    }
    if (devices && (f = fopen("/proc/self/smaps", "r"))) {
        int in_device = 0;
        *device = 0;
        while (fgets(line, sizeof line, f)) memory_smaps_line(line, &in_device, device);
        fclose(f);
    }
    s->device = *device;
    size_t taken = s->own - s->swapped + s->device; /* what of it is resident */
    s->files = s->resident > taken ? s->resident - taken : 0;
    return 1;
#else
    (void)devices, (void)device;
    return 0;
#endif
}

/* The watcher: reading what the system says takes long on a phone (a
 * process there has thousands of mappings, most of them the graphics
 * driver's), so the game asks a thread of its own,
 * which reads smaps_rollup every MEMORY_READ_SECONDS and every mapping
 * every MEMORY_DEVICES_SECONDS, and the frame takes the last it read.
 * Without the watcher (the tests, a server) memory_read reads where it is
 * asked, every mapping every tenth time, as before. */
#define MEMORY_READ_SECONDS 1     /* near the ceiling (or over 70% of it) */
#define MEMORY_READ_FAR_SECONDS 5 /* well under it, or with none: reading holds the process's memory map, which
                                     other threads' page faults may wait on */
#define MEMORY_DEVICES_SECONDS 60 /* the driver's device memory moves slowly; the meshes are counted besides */
static struct {
    pthread_mutex_t lock;
    pthread_t thread;
    volatile int running;
    volatile int reading; /* reading the system's count now (for the sound's log, audio.c) */
    int ok;            /* what the last reading said: 1, or 0 for nothing */
    MemorySplit last;  /* the last reading */
    double worst_ms;   /* the longest reading, for the log */
    long reads;
} memory_watch = {.lock = PTHREAD_MUTEX_INITIALIZER};

static void* memory_watch_thread(void* unused) {
    (void)unused;
    size_t device = 0;
    double devices_at = now_ms();
    while (memory_watch.running) {
        /* Every second near the ceiling, every five well under it. */
        size_t ceiling = memory.ceiling, held = memory_watch.last.own + memory_watch.last.device;
        int near = ceiling && held > ceiling / 10 * 7;
        int wait = near ? MEMORY_READ_SECONDS : MEMORY_READ_FAR_SECONDS;
        for (int k = 0; k < wait * 10 && memory_watch.running; k++) sleep_ms(100);
        if (!memory_watch.running) break;
        MemorySplit s;
        double t = now_ms();
        int devices = t - devices_at >= MEMORY_DEVICES_SECONDS * 1000.0;
        if (devices) devices_at = t;
        memory_watch.reading = 1;
        int ok = memory_read_now(&s, devices, &device);
        memory_watch.reading = 0;
        t = now_ms() - t;
        pthread_mutex_lock(&memory_watch.lock);
        memory_watch.ok = ok, memory_watch.last = s, memory_watch.reads++;
        if (t > memory_watch.worst_ms) memory_watch.worst_ms = t;
        pthread_mutex_unlock(&memory_watch.lock);
    }
    return NULL;
}

static int memory_reading(void) { return memory_watch.running && memory_watch.reading; }

/* Starts the watcher, with a first reading here (every mapping). */
static void memory_watch_start(void) {
    if (memory_watch.running) return;
    size_t device = 0;
    MemorySplit s;
    int ok = memory_read_now(&s, 1, &device);
    pthread_mutex_lock(&memory_watch.lock);
    memory_watch.ok = ok, memory_watch.last = s;
    pthread_mutex_unlock(&memory_watch.lock);
    memory_watch.running = 1;
    if (pthread_create(&memory_watch.thread, NULL, memory_watch_thread, NULL) != 0) memory_watch.running = 0;
}

static void memory_watch_stop(void) {
    if (!memory_watch.running) return;
    memory_watch.running = 0;
    pthread_join(memory_watch.thread, NULL);
    printf("blocks: memory: the system's count read %ld times in its own thread, the longest %.1f ms\n", memory_watch.reads,
           memory_watch.worst_ms);
}

/* What the system says of this program: the watcher's last reading, or,
 * without the watcher, read now (every mapping every tenth call). Returns
 * 0 when the system does not say (then s is all 0). */
static int memory_read(MemorySplit* s) {
    if (memory_watch.running) {
        pthread_mutex_lock(&memory_watch.lock);
        int ok = memory_watch.ok;
        *s = memory_watch.last;
        pthread_mutex_unlock(&memory_watch.lock);
        return ok;
    }
    static size_t device;
    static int calls;
    return memory_read_now(s, calls++ % 10 == 0, &device);
}

/* The whole program as the system counts it (/proc/self/statm), where it
 * says nothing finer, or 0. */
static size_t memory_resident_bytes(void) {
#if defined(__linux__) || defined(__ANDROID__)
    FILE* f = fopen("/proc/self/statm", "r");
    long pages = 0, resident = 0;
    if (!f) return 0;
    int ok = fscanf(f, "%ld %ld", &pages, &resident) == 2;
    fclose(f);
    long page = sysconf(_SC_PAGESIZE);
    return ok && resident > 0 && page > 0 ? (size_t)resident * (size_t)page : 0;
#else
    return 0;
#endif
}

/* What counts against the ceiling, as the system says it: what the
 * program holds and the system cannot drop (its own memory and what the
 * graphics driver keeps for it in a device, memory_read), not the code and
 * files it may drop and read again. Where the system says only the whole
 * program, that, with *meshes_apart 1: the driver may keep the meshes
 * outside it. 0 where it says nothing. */
static size_t memory_held_bytes(int* meshes_apart) {
    MemorySplit s;
    *meshes_apart = 0;
    if (memory_read(&s)) return s.own + s.device;
    size_t whole = memory_resident_bytes();
    *meshes_apart = whole != 0;
    return whole;
}

/* How much the game takes, all told. The meshes are in what the system
 * says (in the program's own memory or the driver's device, wherever the
 * driver keeps them), so they are not added, but where it said only the
 * whole program: there they may not be in it, and are added (counted twice
 * where they are, which only cuts a little early). Where it says nothing,
 * what the game counts and what it does not, as measured on a PC. */
static size_t memory_total(const MemoryUse* u) {
    if (u->process) return u->process + (u->meshes_apart ? u->meshes : 0);
    return u->blocks + u->queues + u->meshes + u->sounds + u->voice + MEMORY_UNCOUNTED;
}

/* The last MEMORY_WINDOW seconds, with [total] now, dt seconds after the
 * last: the highest total in them into *most, and the mean of each
 * second's highest into *mean. */
static void memory_window(size_t total, float dt, size_t* most, size_t* mean) {
    memory.high_age += dt;
    for (int k = 0; memory.high_age >= 1 && k <= MEMORY_WINDOW; k++) {
        memory.high_at = (memory.high_at + 1) % MEMORY_WINDOW;
        memory.highs[memory.high_at] = 0;
        memory.high_age -= 1;
        if (memory.high_slots < MEMORY_WINDOW) memory.high_slots++;
    }
    if (memory.high_age >= 1) memory.high_age = 0; /* a long pause: the whole window is new */
    if (!memory.high_slots) memory.high_slots = 1;
    if (total > memory.highs[memory.high_at]) memory.highs[memory.high_at] = total;
    size_t sum = 0;
    *most = 0;
    for (int k = 0; k < MEMORY_WINDOW; k++) {
        if (memory.highs[k] > *most) *most = memory.highs[k];
        sum += memory.highs[k];
    }
    *mean = sum / (size_t)memory.high_slots;
}

/* How long the game must stay well under the mark before a step back. */
static float memory_hold(void) { return MEMORY_HOLD * (float)(1 << memory.bounces); }

/* How deep to cut now, dt seconds after the last call.
 *
 * One step deeper when the game is above 90% of the ceiling and has been
 * over the last MEMORY_WINDOW seconds, as a mean (a moment over it, which
 * the program's own count has by itself, is not enough), at most one every
 * MEMORY_GAP seconds; and four a second whenever it is above the ceiling
 * itself, which must not wait.
 *
 * One step back only when even the highest the game was in the last
 * MEMORY_WINDOW seconds, with what this cut let go of coming back, is
 * under 75% of the ceiling, and has been so for memory_hold seconds: what
 * a cut lets go of returns when it is undone, and the program's own count
 * rises and falls by itself, so a step back that would only take the game
 * back over the mark is not taken. Each time a step back is undone within
 * MEMORY_BOUNCE seconds, the next one waits twice as long, up to 160
 * seconds; MEMORY_STEADY seconds with no change and never over the mark
 * forgive one such. */
static int memory_decide(const MemoryUse* u, float dt) {
    memory.total = memory_total(u);
    memory.since += dt;
    memory.since_back += dt;
    memory.steady += dt;
    size_t recent = 0, mean = 0;
    memory_window(memory.total, dt, &recent, &mean);
    if (!memory.ceiling) {
        memory.cut = 0;
        return 0;
    }
    if (memory.bounces > 0 && memory.steady >= MEMORY_STEADY) {
        memory.bounces--;
        memory.steady = 0;
    }
    size_t high = memory.ceiling / 10 * 9, low = memory.ceiling / 4 * 3;
    size_t counted = u->blocks + u->queues + u->meshes + u->sounds;
    if (memory.total > high) memory.calm = memory.steady = 0;
    int over = memory.total > memory.ceiling;
    if (over || (mean > high && memory.total > high)) {
        if (memory.cut < MEMORY_CUTS && memory.since >= (over ? 0.25f : MEMORY_GAP)) {
            if (memory.since_back < MEMORY_BOUNCE && memory.bounces < MEMORY_BOUNCES_MOST) memory.bounces++;
            memory.cut++;
            memory.counted_at[memory.cut] = counted;
            memory.since = memory.steady = 0;
        }
        return memory.cut;
    }
    size_t back = memory.cut > 0 && memory.counted_at[memory.cut] > counted ? memory.counted_at[memory.cut] - counted : 0;
    if (memory.cut > 0 && recent + back < low) {
        memory.calm += dt;
        if (memory.calm >= memory_hold() && memory.since >= MEMORY_GAP) {
            memory.cut--;
            memory.since = memory.steady = memory.since_back = 0;
            memory.calm = 0;
        }
    } else {
        memory.calm = 0;
    }
    return memory.cut;
}

/* The farthest the screen may show at [cut], in blocks (0: as the
 * settings say). */
static float memory_view_most(int cut) { return cut >= 4 ? 32.0f : cut >= 3 ? 64.0f : cut >= 2 ? 96.0f : 0.0f; }

/* How much may wait to go out to each of [clients] players before one that
 * far behind is let go: 48 MB with no ceiling; with one, a share of it
 * (an eighth, less when cutting deep) split among them, never under 4 MB. */
static size_t memory_queue_most(int cut, int clients) {
    if (!memory.ceiling) return 48u << 20;
    size_t share = memory.ceiling / 8;
    if (cut >= 3) share >>= cut - 2;
    size_t each = share / (size_t)(clients > 0 ? clients : 1);
    return each < (4u << 20) ? 4u << 20 : each > (48u << 20) ? 48u << 20 : each;
}

/* Puts away at most [most] columns of the places in memory that no player
 * in that place is within [reach] blocks of (in the world, the columns of
 * those who are elsewhere count from where they left it). A column put
 * away reads the same, and comes back when something touches it.
 * Returns how many were put away. */
static int memory_put_away(float reach, int most) {
    int done = 0;
    for (int d = 0; d < MAX_DIMS && done < most; d++) {
        Dim* m = &dims[d];
        if (!m->used) continue;
        FOR_SLOTS(m, ci, cj, slot) { /* only the chunks it holds: a column in memory has a slot */
            if (done >= most) return done;
            if (!slot->column || ci >= m->chunks || cj >= m->chunks) continue;
            int near = 0;
            for (int i = 0; i < MAX_PLAYERS && !near; i++) {
                const Seat* s = &seats[i];
                if (!s->used) continue;
                float x = s->body.x, z = s->body.z;
                if (s->dim != d) {
                    if (d != 0) continue;
                    x = s->home_x;
                    z = s->home_z;
                }
                float dx = ci * CHUNK + CHUNK / 2.0f - x, dz = cj * CHUNK + CHUNK / 2.0f - z;
                near = sqrtf(dx * dx + dz * dz) - CHUNK * 0.71f <= reach;
            }
            if (near) continue;
            if (!column_put_away(m, ci, cj)) return done;
            done++;
        }
    }
    return done;
}

/* What waits to go out to other players now. */
static size_t net_queued(void) {
    size_t n = 0;
    if (host.open)
        for (int k = 0; k < MAX_PLAYERS; k++)
            if (host.clients[k].conn.open) n += host.clients[k].conn.out.len - host.clients[k].conn.out_sent;
    if (client.open) n += client.conn.out.len - client.conn.out_sent;
    return n;
}

/* The cuts the rules and the network own, at [cut] (call about once a
 * second): the blocks far from every player put away, a few at a time, and
 * how much may wait for each player. [reach]: how far the screen shows. */
/* At a deeper cut, the world's columns that are put away, far from every
 * player and as its save keeps them, leave memory altogether (they come
 * back from the disk): at most [most]. Returns how many. */
static int memory_to_disk(float reach, int most) {
    int done = 0;
    Dim* m = &dims[0];
    FOR_SLOTS(m, ci, cj, s) {
        if (done >= most) return done;
        if (s->column || !s->packed || !s->disk.size || ci >= m->chunks || cj >= m->chunks) continue;
        int near = 0;
        for (int i = 0; i < MAX_PLAYERS && !near; i++) {
            const Seat* t = &seats[i];
            if (!t->used) continue;
            float x = t->dim == 0 ? t->body.x : t->home_x, z = t->dim == 0 ? t->body.z : t->home_z;
            float dx = ci * CHUNK + CHUNK / 2.0f - x, dz = cj * CHUNK + CHUNK / 2.0f - z;
            near = sqrtf(dx * dx + dz * dz) - CHUNK * 0.71f <= reach;
        }
        if (!near) done += column_to_disk(m, ci, cj);
    }
    return done;
}

static void memory_cut_rules(int cut, float reach) {
    if (cut >= 1) memory_put_away(reach + 3 * CHUNK, cut >= 3 ? 64 : 16);
    if (cut >= 2) memory_to_disk(reach + 3 * CHUNK, cut >= 3 ? 256 : 64);
    int clients = 0;
    for (int k = 0; k < MAX_PLAYERS; k++) clients += host.clients[k].seat != NULL;
    net_max_pending = memory_queue_most(cut, clients);
}
