/* Wardlight: an original block game, in C, for phones (OpenGL ES 3)
 * and PCs (OpenGL 3.3). Where it runs is in platform.h: the Android app
 * (platform_android.c) and the PC version (platform_sdl.c) make the context
 * and call blocks_main().
 *
 * The world is 8 x 8 chunks of 16 x 48 x 16 blocks (16 x 16 in heavy mode,
 * which also adds wandering creatures). Each chunk is meshed once
 * (and again when a block in it changes) into a vertex buffer that holds only
 * the faces next to air or water, with per-vertex ambient occlusion. Frames
 * are drawn into a framebuffer object and copied to the window.
 *
 * Input and statistics go through a small shared block (shared_io.h): on
 * Android a file the app maps too (WARDLIGHT_INPUT_PATH; BlocksSession.kt),
 * on PC filled by platform_sdl.c. Sound is synthesized here and mixed on an
 * audio thread into a ring of samples the platform plays. Sound files in
 * WARDLIGHT_MEDIA (assets/audio) replace or add to the made-up
 * sounds: see "Sound files" in Audio.
 *
 * Usage: blocks <width> <height> [fps limit] [frames]
 * WARDLIGHT_DYNAMIC=1 lowers the 3D resolution when the game misses the
 * FPS limit while waiting for the GPU, and raises it again when it keeps up.
 * With [frames] the program exits after that many frames and walks on its
 * own, for testing on a desktop. With WARDLIGHT_BENCH=1 as well it is a
 * benchmark instead: the camera hovers above the start and turns a full
 * circle over the frames, so every run sees the same views, and it prints
 * the averages at the end.
 *
 * Worlds can be saved: with WARDLIGHT_SAVE=<file> the world is loaded
 * from that file if it holds one, generated otherwise, and written back every
 * 30 seconds after a change and on exit. New worlds take their size from
 * WARDLIGHT_CHUNKS (8, 16 or 24 chunks a side) and their terrain from
 * WARDLIGHT_SEED. WARDLIGHT_CREATURES sets how many creatures
 * wander outside heavy mode. Creatures are drawn with one instanced draw call;
 * WARDLIGHT_SEPARATE_DRAWS=1 draws each box on its own instead, the
 * load of a game with many separate objects (the benchmark uses it).
 *
 * Days pass: a full day takes 15 minutes (WARDLIGHT_DAY_SECONDS changes
 * that), and the sky, fog and sunlight follow the sun. At night lamps light
 * the blocks around them; that light is worked out per block when a chunk is
 * meshed (see chunk_light), so it costs nothing per frame. The time of day is
 * kept in the save. WARDLIGHT_TIME (0-1, 0.5 is noon) sets the starting
 * time, which the benchmark keeps at noon. WARDLIGHT_TIME_LOCK (0-1)
 * holds the time where it is for testing (0 is midnight) without changing the
 * time kept in the save.
 *
 * Breaking a block puts it in the player's inventory (grass gives dirt) and
 * placing one uses it up; the inventory is kept in the save. With
 * WARDLIGHT_CREATIVE=1 blocks are unlimited and nothing is collected.
 * The app sends recipes (its table is BlocksRecipes.kt); the game checks that
 * the inputs and the tool are carried and the workstation is near, and makes
 * the blocks or items.
 *
 * Survival (see Survival below): items that are not blocks (sticks, flint,
 * tools, food, materials, a coat), things lying on the ground, blocks that
 * take several blows or need a pickaxe, workstations (kiln, stove,
 * campfire), hunting the peaceful creatures, and hunger and cold. Creative
 * worlds and the benchmark have none of it.
 *
 * The story: ruined villages with notes, night
 * creatures that grab and drag the player, shelters, rifts by the beacons and
 * the other side. WARDLIGHT_PEACEFUL=1 leaves the creatures out, and
 * WARDLIGHT_TEST_ROOM=1 (2: with a doorway) builds a closed room with a
 * lamp around the start, for testing shelters. WARDLIGHT_TEST_LAB=a:b:c
 * takes the player down into the laboratory at frame a, starts its
 * generators at b and brings them back up at c (lab.c). WARDLIGHT_TEST_ANTE=a:b
 * takes the player into their Antessala at frame a and back out at b
 * (antessala.c). */
#include "third_party/GL/glcorearb.h" /* Khronos, MIT: types and names for OpenGL and OpenGL ES 3 alike */
#include "platform.h"

/* The rules: the world, the player, saves, creatures... (no drawing). */
#include "sim.c"
#include "net.c"
#include "memory.c" /* the memory ceiling: what the rules and the network let go of */

/* Ogg Vorbis decoding (stb_vorbis) comes in through net.c: a host decodes
 * the mods' sounds to send them, and the sound files here use it too. */

/* ---- Drawing and sound, around the rules ----------------------------- */

#include "gl.c"
#include "matrices.c" /* before mesh.c, which culls with the view's planes */
#include "mesh.c"
#include "build_draw.c" /* the build mode's wall (build.c) */
#include "land_draw.c"  /* the land's edges (land.c) */
#include "piece_draw.c" /* pieces made by steps, drawn smooth */
#include "textures.c"
#include "texpacks_draw.c" /* texture packs on the GPU (the packs and their table: texpacks.c, through net.c) */
#include "shaders.c"
#include "air.c"
#include "boxes.c"
#include "beacon_draw.c" /* the beacons from afar, with the boxes */
#include "audio.c"

/* ---- Main ------------------------------------------------------------- */

/* The renderbuffers of each framebuffer made here, to free them with it. */
static struct { GLuint fbo, rb[2]; } targets[4];

static void delete_target(GLuint fbo) {
    for (int i = 0; i < 4; i++)
        if (targets[i].fbo == fbo && fbo) {
            p_glDeleteRenderbuffers(2, targets[i].rb);
            p_glDeleteFramebuffers(1, &targets[i].fbo);
            targets[i].fbo = 0;
        }
}

static int create_target(int width, int height, GLuint* fbo) {
    GLuint rb[2];
    p_glGenFramebuffers(1, fbo);
    p_glBindFramebuffer(GL_FRAMEBUFFER, *fbo);
    p_glGenRenderbuffers(2, rb);
    p_glBindRenderbuffer(GL_RENDERBUFFER, rb[0]);
    p_glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, width, height);
    p_glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb[0]);
    p_glBindRenderbuffer(GL_RENDERBUFFER, rb[1]);
    p_glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, width, height);
    p_glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, rb[1]);
    for (int i = 0; i < 4; i++)
        if (!targets[i].fbo) {
            targets[i].fbo = *fbo;
            targets[i].rb[0] = rb[0];
            targets[i].rb[1] = rb[1];
            break;
        }
    return p_glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
}

/* Writes <save>.thumb: "HPBT", width, height (32-bit, little endian), then
 * RGBA rows from the bottom up, as OpenGL reads them. BlocksWorlds.kt reads it. */
#define THUMB_MAGIC 0x54425048u /* "HPBT" */
static void save_thumbnail(const char* save_path, GLuint source, int w, int h) {
    static GLuint thumb_fbo;
    static int tw, th;
    if (!thumb_fbo) {
        tw = 192;
        th = (192 * h / w) & ~1;
        if (th < 2 || !create_target(tw, th, &thumb_fbo)) return;
    }
    static uint8_t pixels[192 * 192 * 4];
    if (th > 192) return;
    p_glBindFramebuffer(GL_READ_FRAMEBUFFER, source);
    p_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, thumb_fbo);
    p_glBlitFramebuffer(0, 0, w, h, 0, 0, tw, th, GL_COLOR_BUFFER_BIT, GL_LINEAR);
    p_glBindFramebuffer(GL_READ_FRAMEBUFFER, thumb_fbo);
    p_glReadPixels(0, 0, tw, th, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    p_glBindFramebuffer(GL_FRAMEBUFFER, source);
    char path[4096], tmp[4200];
    snprintf(path, sizeof path, "%s.thumb", save_path);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE* f = fopen(tmp, "wb");
    if (!f) return;
    uint32_t header[3] = {THUMB_MAGIC, (uint32_t)tw, (uint32_t)th};
    int ok = fwrite(header, sizeof header, 1, f) == 1 && fwrite(pixels, (size_t)tw * th * 4, 1, f) == 1;
    ok = fclose(f) == 0 && ok;
    if (!ok || replace_file(tmp, path) != 0) unlink(tmp);
}

static SharedIo* open_io(void) {
    static SharedIo local = {.volume_percent = 100};
    const char* path = getenv("WARDLIGHT_INPUT_PATH");
#ifdef _WIN32
    (void)path;
    return &local;
#else
    if (!path) return &local;
    int fd = open(path, O_RDWR);
    if (fd < 0) return &local;
    void* map = mmap(NULL, IO_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (map == MAP_FAILED || ((SharedIo*)map)->magic != IO_MAGIC) return &local;
    return map;
#endif
}

/* A hosted game standing still (Android with the app behind another): the
 * world is saved once, since the system may end the app back there, and the
 * others are told (net_host_idle). */
static const char* idle_save_path;
/* The app's group panel: what this player sees of everyone's group, each
 * one's choice to stay and their names, through the platform when any of
 * it changed (SharedIo.group_names goes up); SharedIo.group_seats and
 * group_staying keep the first seats' for whoever reads them there. */
#define GROUP_VIEW_ENTRY (2 + PLAYER_NAME)
static void group_show(SharedIo* io) {
    static uint8_t told[MAX_PLAYERS * GROUP_VIEW_ENTRY], now[MAX_PLAYERS * GROUP_VIEW_ENTRY];
    static uint8_t seen[MAX_PLAYERS];
    static int told_once;
    group_seen(me, seen);
    memcpy(io->group_seats, seen, sizeof io->group_seats);
    io->group_staying = group_staying_bits();
    memset(now, 0, sizeof now);
    for (int i = 0; i < MAX_PLAYERS; i++) {
        uint8_t* e = now + i * GROUP_VIEW_ENTRY;
        e[0] = seen[i];
        e[1] = (uint8_t)(seats[i].used && seats[i].group_stays);
        if (seats[i].used) memcpy(e + 2, seats[i].name, PLAYER_NAME - 1);
    }
    if (told_once && !memcmp(now, told, sizeof now)) return;
    told_once = 1;
    memcpy(told, now, sizeof told);
    if (blocks_platform->group_view) blocks_platform->group_view(told, (int)sizeof told);
    io->group_names++;
}

/* The texture packs to choose from, for an app around the game, through the
 * platform when the list or the choice changed (SharedIo.packs_told goes up). */
static void packs_show(SharedIo* io) {
    static uint8_t told[PACKS_VIEW_SIZE], now[PACKS_VIEW_SIZE];
    static int told_once;
    int size = net_packs_view(now);
    if (told_once && !memcmp(now, told, sizeof now)) return;
    told_once = 1;
    memcpy(told, now, sizeof told);
    if (blocks_platform->packs_view) blocks_platform->packs_view(told, size);
    io->packs_told++;
}

/* The world's mods' things and recipes, for an app whose own screens show
 * them (a mod's pack.txt: screens = app), through the platform: after the
 * mods are loaded, and again when a host's are told (mods_net.c). */
static void mods_show(void) {
    static uint8_t told[MODS_VIEW_MOST];
    if (!blocks_platform || !blocks_platform->mods_view) return;
    blocks_platform->mods_view(told, mods_view(told));
}

/* The players' portals as this player sees them, for an app around the game
 * (BlocksPlatform.portal_view), told when it changed: a version byte (1),
 * how many portals follow, the one under the crosshair and the one whose
 * settings are open (16-bit, -1 none); then each: its place in the list,
 * whether it is this player's, its colour, who may go through, its name,
 * its destination's (24 bytes each) and its owner's (16), which of the
 * owner's Antessalas it opens into and how many they have. Version 2. */
#define PORTAL_VIEW_ENTRY (4 + 2 * PORTAL_NAME + 16 + 2)
static int portal_aimed(void) {
    int hit[3], before[3];
    if (!raycast(&me->body, hit, before) || block_at(hit[0], hit[1], hit[2]) != PORTAL) return -1;
    if (in_ante) return portal_of_door_here(ante_door_at(hit[0], hit[1], hit[2]));
    return at_home ? portal_at(hit[0], hit[1], hit[2]) : -1;
}

static void portal_show(void) {
    static uint8_t told[6 + MAX_PORTALS * PORTAL_VIEW_ENTRY], now[sizeof told];
    static int told_size = -1;
    if (!blocks_platform->portal_view) return;
    int n = 0, size = 6;
    int16_t aimed = (int16_t)portal_aimed(), open = (int16_t)me->portal_open;
    for (int i = 0; i < MAX_PORTALS; i++) {
        const Portal* p = &portals[i];
        if (!p->used) continue;
        uint8_t* e = now + size;
        e[0] = (uint8_t)i;
        e[1] = p->owner == me->id;
        e[2] = (uint8_t)p->colour;
        e[3] = (uint8_t)p->access;
        memcpy(e + 4, p->name, PORTAL_NAME);
        memcpy(e + 4 + PORTAL_NAME, p->target, PORTAL_NAME);
        memset(e + 4 + 2 * PORTAL_NAME, 0, 16);
        for (int k = 0; k < MAX_PLAYERS; k++)
            if (seats[k].used && seats[k].id == p->owner) snprintf((char*)e + 4 + 2 * PORTAL_NAME, 16, "%s", seats[k].name);
        e[4 + 2 * PORTAL_NAME + 16] = (uint8_t)p->antessala;
        e[5 + 2 * PORTAL_NAME + 16] = (uint8_t)ante_count(p->owner);
        size += PORTAL_VIEW_ENTRY;
        n++;
    }
    now[0] = 2;
    now[1] = (uint8_t)n;
    memcpy(now + 2, &aimed, 2);
    memcpy(now + 4, &open, 2);
    if (size == told_size && !memcmp(now, told, (size_t)size)) return;
    memcpy(told, now, (size_t)size);
    told_size = size;
    blocks_platform->portal_view(told, size);
}

/* The build mode as this player has it (drafts.c), for an app around the
 * game (BlocksPlatform.build_view), told when it changed: a version byte
 * (3); flags (1 in the mode, 2 a copy to paste, 4 a box selected, 8 an
 * edit still going into the world, 16 a corner picked, 32 the notebook is
 * the profile's, kept on this device for any world, 64 survival: what is
 * drawn is a draft, built with the tool Build); how many edits may be
 * undone and redone; how many plans the notebook has; the last notice
 * (BUILD_SAID_*) and how many there were (16-bit); the copy's size (16-bit
 * x, y, z); where the notebook is looking: its tab (NOTEBOOK_*) and tag
 * (NOTEBOOK_TAG bytes); then each plan of the notebook: its name
 * (PLAN_NAME bytes), its size (16-bit x, y, z), its tab and its tag. The
 * notebook is this player's own, here, joined or not; the copy is the
 * host's, told in the seat (Seat.build_copy_size), and the notices are the
 * host's and the notebook's here (build_said_shown, net.c). Last, a plan
 * another player offers them (Seat.plan_offer_*): that player's name
 * (PLAYER_NAME bytes; none: zeros), the plan's name and its size. And
 * the notebook's instructions, what residents taught them (Seat.taught*,
 * plans.c): a byte with a bit for each craft (cook, glass, smith), then
 * for each craft 1 + the name of who taught it (DRAWN_NAMES; 0 unknown)
 * and their village's name (LAND_NAME bytes). */
#define BUILD_VIEW_HEAD (15 + NOTEBOOK_TAG)
#define BUILD_VIEW_ENTRY (PLAN_NAME + 7 + NOTEBOOK_TAG)
#define BUILD_VIEW_OFFER (PLAYER_NAME + PLAN_NAME + 6)
#define BUILD_VIEW_TAUGHT (1 + TAUGHT_CRAFTS * (1 + LAND_NAME))
_Static_assert(BUILD_VIEW_HEAD + PLANS_EACH * BUILD_VIEW_ENTRY + BUILD_VIEW_OFFER + BUILD_VIEW_TAUGHT == 63 + 128 * 79 + 54 + 100,
               "platform_android.c keeps the build view in as many bytes");
static void build_show(void) {
    static uint8_t told[BUILD_VIEW_HEAD + PLANS_EACH * BUILD_VIEW_ENTRY + BUILD_VIEW_OFFER + BUILD_VIEW_TAUGHT], now[sizeof told];
    static int told_size = -1;
    if (!blocks_platform->build_view) return;
    const Notebook* nb = notebook_of(me->id, 0);
    int n = nb ? nb->count : 0, size = BUILD_VIEW_HEAD, said_count, said = build_said_shown(&said_count);
    uint16_t said_n = (uint16_t)said_count,
             copy[3] = {(uint16_t)me->build_copy_size[0], (uint16_t)me->build_copy_size[1], (uint16_t)me->build_copy_size[2]};
    now[0] = 3;
    now[1] = (uint8_t)((me->build ? 1 : 0) | (copy[0] ? 2 : 0) | (me->build_sel ? 4 : 0) | (me->build_busy ? 8 : 0) |
                       (me->build_corner_set ? 16 : 0) | (nb == &profile_book || (!nb && profile_book.used) ? 32 : 0) |
                       (creative ? 0 : 64));
    now[2] = (uint8_t)me->build_undos;
    now[3] = (uint8_t)me->build_redos;
    now[4] = (uint8_t)n;
    now[5] = (uint8_t)said;
    memcpy(now + 6, &said_n, 2);
    memcpy(now + 8, copy, 6);
    now[14] = nb ? nb->cur_kind : 0;
    memset(now + 15, 0, NOTEBOOK_TAG);
    if (nb) memcpy(now + 15, nb->cur_tag, NOTEBOOK_TAG - 1);
    for (int i = 0; i < n; i++) {
        PlanHead h;
        uint8_t* e = now + size;
        memset(e, 0, BUILD_VIEW_ENTRY);
        if (nb->size[i] >= sizeof h) {
            memcpy(&h, nb->plan[i], sizeof h);
            memcpy(e, h.name, PLAN_NAME - 1);
            memcpy(e + PLAN_NAME, &h.sx, 2);
            memcpy(e + PLAN_NAME + 2, &h.sy, 2);
            memcpy(e + PLAN_NAME + 4, &h.sz, 2);
        }
        e[PLAN_NAME + 6] = nb->kind[i];
        memcpy(e + PLAN_NAME + 7, nb->tag[i], NOTEBOOK_TAG - 1);
        size += BUILD_VIEW_ENTRY;
    }
    { /* the plan offered to them, if any */
        uint8_t* o = now + size;
        memset(o, 0, BUILD_VIEW_OFFER);
        int from = me->plan_offer_from - 1;
        if (from >= 0 && from < MAX_PLAYERS) {
            snprintf((char*)o, PLAYER_NAME, "%s", seats[from].name[0] ? seats[from].name : "?");
            memcpy(o + PLAYER_NAME, me->plan_offer_name, PLAN_NAME - 1);
            for (int k = 0; k < 3; k++) {
                uint16_t v = (uint16_t)me->plan_offer_size[k];
                memcpy(o + PLAYER_NAME + PLAN_NAME + 2 * k, &v, 2);
            }
        }
        size += BUILD_VIEW_OFFER;
    }
    { /* what residents taught them */
        uint8_t* t = now + size;
        t[0] = (uint8_t)me->taught;
        for (int k = 0; k < TAUGHT_CRAFTS; k++) {
            t[1 + k * (1 + LAND_NAME)] = (uint8_t)me->taught_by[k];
            memcpy(t + 2 + k * (1 + LAND_NAME), me->taught_at + k * LAND_NAME, LAND_NAME);
            t[1 + k * (1 + LAND_NAME) + LAND_NAME] = 0;
        }
        size += BUILD_VIEW_TAUGHT;
    }
    if (size == told_size && !memcmp(now, told, (size_t)size)) return;
    memcpy(told, now, (size_t)size);
    told_size = size;
    blocks_platform->build_view(told, size);
}

/* A portal's block shows its colour (mesh.c): the chunk of one whose colour,
 * or place, changed is meshed again, on a host or a client alike. */
static void portal_colours_show(void) {
    static uint32_t shown[MAX_PORTALS];
    if (!at_home && !in_ante) return;
    for (int i = 0; i < MAX_PORTALS; i++) {
        const Portal* p = &portals[i];
        uint32_t now = p->used ? 1u + (uint32_t)(p->colour & 7) + 8u * (uint32_t)(p->x + WX * p->z) : 0;
        if (now == shown[i]) continue;
        shown[i] = now;
        int x = p->x, y, z = p->z, face;
        float fx, fz;
        if (in_ante) { /* its door, in its owner's Antessala */
            if (p->owner != ante.owner) continue;
            ante_door_spot(p->door, &x, &y, &z, &face, &fx, &fz);
        }
        if (p->used && x >= 0 && z >= 0 && x < WX && z < WZ) slot_for(this_dim, x / CHUNK, z / CHUNK)->dirty = 2;
    }
}

static int idle_saved;
static void host_idle(void) {
    if (!idle_saved && idle_save_path && world_changed && save_world(idle_save_path)) world_changed = 0;
    idle_saved = 1;
    net_host_idle();
}

/* The game's own screens, where no app draws them (the PC version). */
/* The names of the other players in view, for the game's own screens to
 * write over their heads: where on the frame (0-1, from the top left). */
static struct {
    float x, y;
    int grouped; /* in the player's own group */
    char name[PLAYER_NAME];
} player_tags[MAX_PLAYERS];
static int player_tag_count;
/* The markers players left (chat_marks in net.c), the same way. */
static struct {
    float x, y;
    int seat;
} mark_tags[MAX_PLAYERS];
static int mark_tag_count;

#include "screens.c"
#include "worlds.c"        /* the PC's worlds, kept in a folder as the phone keeps them */
#include "world_options.c" /* the choices a world is made with, in one list */
#include "title.c"         /* the PC's start screen */

/* A number that changes when anything in the world, in what the player
 * carries or in how they are changes: two runs that end with the same one
 * went the same way (WARDLIGHT_STEP_MS). */
static uint32_t state_sum(const Player* p, float health) {
    uint32_t sum = net_world_sum(); /* the blocks as they are: a sum only looks, and makes no column */
#define SUM(v) \
    do { \
        const unsigned char* bytes = (const unsigned char*)&(v); \
        for (size_t k = 0; k < sizeof(v); k++) sum = (sum ^ bytes[k]) * 16777619u; \
    } while (0)
    SUM(me->inventory);
    SUM(p->x); SUM(p->y); SUM(p->z); SUM(p->yaw); SUM(p->pitch); SUM(p->vy);
    SUM(health); SUM(me->food); SUM(me->warmth); SUM(day_time); SUM(day_count); SUM(goal_flags);
    int over_there = away, below = in_lab, between = in_ante;
    SUM(over_there); SUM(below); SUM(between);
    if (below) { SUM(lab.on); SUM(lab.done); SUM(lab.p.x); SUM(lab.p.z); SUM(lab.p.state); }
    SUM(me->grab_by); SUM(tools_taken); SUM(daily_taken);
    for (int i = 0; i < MAX_CREATURES; i++)
        if (creatures[i].alive) { SUM(creatures[i].x); SUM(creatures[i].y); SUM(creatures[i].z); }
    for (int i = 0; i < MAX_NIGHT; i++)
        if (night[i].alive) { SUM(night[i].x); SUM(night[i].y); SUM(night[i].z); SUM(night[i].hunting); }
#undef SUM
    return sum;
}

/* Who this player is to a host: WARDLIGHT_PLAYER_ID (a number the app
 * keeps), or else one made from the name, so the same name comes back to
 * the same things. */
static uint64_t player_id(void) {
    const char* id = getenv("WARDLIGHT_PLAYER_ID");
    uint64_t v = id ? strtoull(id, NULL, 0) : 0;
    if (v) return v;
    const char* name = getenv("WARDLIGHT_PLAYER_NAME");
    v = 1469598103934665603ull;
    for (const char* p = name && name[0] ? name : "Player"; *p; p++) v = (v ^ (uint8_t)*p) * 1099511628211ull;
    return v ? v : 1;
}

/* What the game takes now, as memory.c counts it (the meshes and sounds
 * are the drawing's, so this is here). */
static MemoryUse memory_use_now(void) {
    MemoryUse use = {dims_bytes() + pieces_bytes() + made_bytes(), net_queued(), meshes_bytes(), sounds_bytes(), 0, 0, 0};
    use.process = memory_held_bytes(&use.meshes_apart);
    if (blocks_platform && blocks_platform->voice_memory) use.voice = blocks_platform->voice_memory();
    return use;
}

/* Says how the game's memory is made up: what counts against the ceiling
 * and what the count was before (the whole program and the meshes on top). */
static void memory_report(const MemoryUse* use) {
    MemorySplit s;
    if (!memory_read(&s)) return;
    printf("blocks: memory: counted %zu MB that cannot be dropped (the program's own %zu MB, %zu of them swapped out; "
           "the graphics driver's device %zu MB); the whole program %zu MB, %zu of it code and files; "
           "counted before %zu MB (the whole program and the meshes, %.1f MB, on top)\n",
           (s.own + s.device) >> 20, s.own >> 20, s.swapped >> 20, s.device >> 20, s.resident >> 20, s.files >> 20,
           (s.resident + use->meshes) >> 20, use->meshes / 1048576.0);
}

/* Testing the drawing (WARDLIGHT_TEST_CAVES=<worms>, 0 for 60): tunnels
 * and rooms dug in the stone around x, z, below the ground, so that someone
 * on the surface cannot see into them. Deterministic. Returns the blocks
 * dug. */
static int test_caves(int x, int z, int worms) {
    int dug = 0;
    if (worms <= 0) worms = 60;
    for (int w = 0; w < worms; w++) {
        float px = x + (rand01(w, 11, 3) - 0.5f) * 180, pz = z + (rand01(w, 12, 5) - 0.5f) * 180;
        float py = 4 + rand01(w, 13, 7) * 14, yaw = rand01(w, 14, 9) * 6.2832f, dip = 0;
        int steps = 40 + (int)(rand01(w, 15, 11) * 60);
        for (int k = 0; k < steps; k++) {
            float r = 1.3f + rand01(w, k, 17) * 1.2f + (k % 37 == 20 ? 2.5f : 0); /* now and then a room */
            for (int dx = -4; dx <= 4; dx++)
                for (int dy = -4; dy <= 4; dy++)
                    for (int dz = -4; dz <= 4; dz++) {
                        if (dx * dx + dy * dy * 2 + dz * dz > r * r) continue;
                        int bx = (int)px + dx, by = (int)py + dy, bz = (int)pz + dz;
                        if (bx < 0 || bz < 0 || bx >= WX || bz >= WZ || by < 1) continue;
                        if (by > terrain_height(bx, bz) - 4 || block_at(bx, by, bz) != STONE) continue;
                        world_put(bx, by, bz, AIR);
                        dug++;
                    }
            yaw += (rand01(w, k, 19) - 0.5f) * 0.9f;
            dip = dip * 0.7f + (rand01(w, k, 23) - 0.5f) * 0.5f;
            px += cosf(yaw);
            pz += sinf(yaw);
            py = fminf(fmaxf(py + dip, 3), 20);
        }
    }
    return dug;
}

int blocks_main(int argc, char** argv) {
    _Static_assert(sizeof(SharedIo) <= IO_SIZE, "shared file too small");
    _Static_assert(sizeof(SaveHeader) == 64, "the save header must keep its size");
    _Static_assert(__builtin_offsetof(SharedIo, counts) == 128, "must match BlocksSession.kt");
    _Static_assert(__builtin_offsetof(SharedIo, health_tenths) == 160, "must match BlocksSession.kt");
    _Static_assert(__builtin_offsetof(SharedIo, paused) == 176, "must match BlocksSession.kt");
    _Static_assert(__builtin_offsetof(SharedIo, beacons) == 196, "must match BlocksSession.kt");
    _Static_assert(__builtin_offsetof(SharedIo, story_flags) == 232 && sizeof(SharedIo) == IO_SIZE,
                   "must match BlocksSession.kt");
    _Static_assert(__builtin_offsetof(SharedIo, all_counts) == 256 && __builtin_offsetof(SharedIo, food_tenths) == 352,
                   "must match BlocksSession.kt");
    _Static_assert(__builtin_offsetof(SharedIo, brightness_percent) == 388 && __builtin_offsetof(SharedIo, talks) == 392 &&
                   __builtin_offsetof(SharedIo, talk_belief) == 420 && __builtin_offsetof(SharedIo, talk_index) == 424 &&
                   __builtin_offsetof(SharedIo, deals) == 448 && __builtin_offsetof(SharedIo, deal_kind) == 456 &&
                   __builtin_offsetof(SharedIo, bags) == 460 && __builtin_offsetof(SharedIo, chest_closes) == 500 &&
                   __builtin_offsetof(SharedIo, base_counts) == 504 && __builtin_offsetof(SharedIo, chest_counts) == 600,
                   "must match BlocksSession.kt");
    _Static_assert(__builtin_offsetof(SharedIo, voice_plays) == 696 && __builtin_offsetof(SharedIo, voice_name) == 700 &&
                   __builtin_offsetof(SharedIo, voice_stops) == 732 && __builtin_offsetof(SharedIo, voice_playing) == 736 &&
                   __builtin_offsetof(SharedIo, voice_length_ms) == 744 &&
                   __builtin_offsetof(SharedIo, drop_on_break) == 748 && __builtin_offsetof(SharedIo, craft_bag_first) == 752 &&
                   __builtin_offsetof(SharedIo, tips_off) == 756 && __builtin_offsetof(SharedIo, tips_seen) == 760 &&
                   __builtin_offsetof(SharedIo, drops) == 764 && __builtin_offsetof(SharedIo, tip) == 768 &&
                   __builtin_offsetof(SharedIo, auto_jump) == 772 && __builtin_offsetof(SharedIo, fov_degrees) == 776 &&
                   __builtin_offsetof(SharedIo, bag_shown) == 780 && __builtin_offsetof(SharedIo, bag_distance) == 788 &&
                   __builtin_offsetof(SharedIo, portal_waits) == 792 && __builtin_offsetof(SharedIo, group_ask) == 800 &&
                   __builtin_offsetof(SharedIo, move_seq) == 804 && __builtin_offsetof(SharedIo, host_word) == 812 && __builtin_offsetof(SharedIo, group_seats) == 816 && __builtin_offsetof(SharedIo, group_names) == 824 && __builtin_offsetof(SharedIo, host_update) == 828 && __builtin_offsetof(SharedIo, own_update) == 832 && __builtin_offsetof(SharedIo, group_staying) == 836 && __builtin_offsetof(SharedIo, pack_asks) == 840 && __builtin_offsetof(SharedIo, packs_told) == 848 && __builtin_offsetof(SharedIo, memory_mb) == 852 &&
                   __builtin_offsetof(SharedIo, memory_view) == 864 && __builtin_offsetof(SharedIo, cut_asks) == 868 &&
                   __builtin_offsetof(SharedIo, cut_shape) == 872 && __builtin_offsetof(SharedIo, cuts) == 876 && __builtin_offsetof(SharedIo, graphics_quality) == 880 &&
                   __builtin_offsetof(SharedIo, mist_more) == 884 && __builtin_offsetof(SharedIo, light_glow) == 888 &&
                   __builtin_offsetof(SharedIo, air_sharp) == 892 &&
                   __builtin_offsetof(SharedIo, lab_flags) == 912 &&
                   __builtin_offsetof(SharedIo, net_role) == 972 && __builtin_offsetof(SharedIo, draw_calls) == 1004 && __builtin_offsetof(SharedIo, texture_pack) == 1010 && __builtin_offsetof(SharedIo, build_asks) == 1012 && __builtin_offsetof(SharedIo, worst_frame_ms) == 1020,
                   "must match BlocksSession.kt");
    _Static_assert(sizeof(((SharedIo*)0)->group_seats) <= MAX_PLAYERS, "a byte for each of the first seats");
    _Static_assert(BASE_PALETTE <= MAX_PALETTE && BLOCK_TYPES <= ITEM_BASE && ITEM_END <= THING_TYPES, "room for every thing");
    _Static_assert(__builtin_offsetof(SharedIo, sound_down) == 1146 && __builtin_offsetof(SharedIo, sound_flags) == 1150,
                   "must match BlocksSession.kt (OFF_SOUND_DOWN)");
    _Static_assert(__builtin_offsetof(SharedIo, crafts) == 52 && __builtin_offsetof(SharedIo, craft) == 56,
                   "must match BlocksSession.kt");
    int w = argc > 1 ? atoi(argv[1]) : 1200;
    int h = argc > 2 ? atoi(argv[2]) : 540;
    int fps_limit = argc > 3 ? atoi(argv[3]) : 0;
    int max_frames = argc > 4 ? atoi(argv[4]) : 0;
    if (w < 64 || h < 64 || w > 4096 || h > 4096) return 2;
    SharedIo* io = open_io();
    const BlocksPlatform* platform = blocks_platform;
    /* The platform made the context current: only the functions to look up. */
    if (!platform) return 1;
    gl_es = platform->gles;
#define LOAD(type, name) \
    p_##name = (type)platform->get_proc(#name); \
    if (!p_##name) { printf("blocks: missing %s\n", #name); return 1; }
    GL_FUNCTIONS(LOAD)
#undef LOAD
    printf("blocks: Wardlight 0.%d\n", WARDLIGHT_UPDATE);
    printf("blocks: GL_RENDERER %s\n", p_glGetString(GL_RENDERER));
    printf("blocks: %dx%d, fps limit %d\n", w, h, fps_limit);
    fflush(stdout);
#ifndef __ANDROID__
    /* The PC's start screen (title.c), before any world: it ends choosing one,
     * and the game starts again with it. */
    if (getenv("WARDLIGHT_TITLE") && getenv("WARDLIGHT_TITLE")[0] && platform->game_screens) return title_main(io, w, h, fps_limit);
#endif
    /* A world opens with the choices it was made with, from the file beside
     * its save (world_options.c): the PC's folder of worlds and the phone's
     * keep the same file. */
    if (world_options_apply(getenv("WARDLIGHT_SAVE"))) printf("blocks: the world's choices from its file\n");

    GLuint fbo = 0;
    if (!create_target(w, h, &fbo)) {
        printf("blocks: framebuffer %dx%d incomplete\n", w, h);
        return 1;
    }
    /* Dynamic resolution: the 3D scene goes into part of this framebuffer,
     * scaled up to the frame afterwards (the crosshair stays sharp). */
    int dynamic = getenv("WARDLIGHT_DYNAMIC") != NULL;
    GLuint scene_fbo = 0;
    if (dynamic && !create_target(w, h, &scene_fbo)) dynamic = 0;
    float scale = 1.0f;
    printf("blocks: dynamic resolution %s\n", dynamic ? "on" : "off");

    /* The world's program, and the build mode's (build.c): the same, but cut
     * at its zone's edge (its own, so that the other keeps the early depth test). */
    GLuint world_programs[2] = {link_program(world_vs, world_fs), link_program_with(world_vs, world_fs, "", "#define ZONE 1\n")};
    GLint uw_view_proj[2], uw_origin[2], uw_eye[2], uw_fog_color[2], uw_fog_end[2], uw_ambient[2], uw_alpha[2], uw_glow_through[2];
    for (int k = 0; k < 2; k++) {
        GLuint wp = world_programs[k];
        uw_view_proj[k] = p_glGetUniformLocation(wp, "view_proj");
        uw_origin[k] = p_glGetUniformLocation(wp, "chunk_origin");
        uw_eye[k] = p_glGetUniformLocation(wp, "eye");
        uw_fog_color[k] = p_glGetUniformLocation(wp, "fog_color");
        uw_fog_end[k] = p_glGetUniformLocation(wp, "fog_end");
        uw_ambient[k] = p_glGetUniformLocation(wp, "ambient");
        uw_alpha[k] = p_glGetUniformLocation(wp, "alpha_scale");
        uw_glow_through[k] = p_glGetUniformLocation(wp, "glow_through");
        p_glUseProgram(wp);
        p_glUniform1i(p_glGetUniformLocation(wp, "tex"), 0);
        p_glUniform1f(p_glGetUniformLocation(wp, "glow_layer"), (float)T_LAMP);
        p_glUniform1f(p_glGetUniformLocation(wp, "glow_layer2"), (float)T_BEACON_ON);
        p_glUniform1f(p_glGetUniformLocation(wp, "glow_layer3"), (float)T_LAMPPOST); /* the Candeia (wards.c) glows as the lamp does */
        p_glUniform1f(uw_alpha[k], 1.0f);
    }
    GLuint world_program = world_programs[0];
    GLint u_view_proj = uw_view_proj[0], u_origin = uw_origin[0], u_eye = uw_eye[0], u_fog_color = uw_fog_color[0];
    GLint u_fog_end = uw_fog_end[0], u_ambient = uw_ambient[0], u_alpha = uw_alpha[0], u_glow_through = uw_glow_through[0];
    GLint u_zone = p_glGetUniformLocation(world_programs[1], "zone"), u_zone_round = p_glGetUniformLocation(world_programs[1], "zone_round");
    GLint u_zone_body = p_glGetUniformLocation(world_programs[1], "body");
    /* The build mode's wall: a band of quads along the zone's edge, made again when the zone changes. */
    GLuint wall_program = link_program(wall_vs, wall_fs), wall_vao, wall_vbo;
    GLint uwl_view_proj = p_glGetUniformLocation(wall_program, "view_proj"), uwl_ground = p_glGetUniformLocation(wall_program, "ground");
    p_glGenVertexArrays(1, &wall_vao);
    p_glBindVertexArray(wall_vao);
    p_glGenBuffers(1, &wall_vbo);
    p_glBindBuffer(GL_ARRAY_BUFFER, wall_vbo);
    p_glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)0);
    p_glEnableVertexAttribArray(0);
    int wall_vertices = 0;
    BuildZone wall_zone = {0};
    /* The land's edges (land_draw.c): made again when the rectangles shown change. */
    GLuint band_program = link_program(land_band_vs, land_band_fs), band_vao, band_vbo;
    GLint ubd_view_proj = p_glGetUniformLocation(band_program, "view_proj"), ubd_foot = p_glGetUniformLocation(band_program, "foot");
    GLint ubd_near = p_glGetUniformLocation(band_program, "near");
    p_glGenVertexArrays(1, &band_vao);
    p_glBindVertexArray(band_vao);
    p_glGenBuffers(1, &band_vbo);
    p_glBindBuffer(GL_ARRAY_BUFFER, band_vbo);
    p_glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void*)0);
    p_glEnableVertexAttribArray(0);
    p_glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void*)(4 * sizeof(float)));
    p_glEnableVertexAttribArray(1);
    /* The build mode's draft, copy, box and handles (build_draw.c): the ghosts
     * made again when the draft or the copy changes (and every GHOST_EVERY
     * frames, for what the world has built), the tools' boxes each frame. */
    GLuint ghost_program = link_program(ghost_vs, ghost_fs), ghost_vao[3], ghost_vbo[3]; /* the draft, the copy, the tools */
    GLint ugh_view_proj = p_glGetUniformLocation(ghost_program, "view_proj"), ugh_shift = p_glGetUniformLocation(ghost_program, "shift");
    GLint ugh_pulse = p_glGetUniformLocation(ghost_program, "pulse");
    p_glGenVertexArrays(3, ghost_vao);
    p_glGenBuffers(3, ghost_vbo);
    for (int k = 0; k < 3; k++) {
        p_glBindVertexArray(ghost_vao[k]);
        p_glBindBuffer(GL_ARRAY_BUFFER, ghost_vbo[k]);
        p_glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, GHOST_FLOATS * sizeof(float), (void*)0);
        p_glEnableVertexAttribArray(0);
        p_glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, GHOST_FLOATS * sizeof(float), (void*)(3 * sizeof(float)));
        p_glEnableVertexAttribArray(1);
    }
    int ghost_vertices[2] = {0, 0}, ghost_frames = 0;
    uintptr_t ghost_was[2][4] = {{0}};
    /* The beacons' turning beams (beacon_draw.c), for the finest graphics at night: made every frame. */
    GLuint beam_program = link_program(beam_vs, beam_fs), beam_vao, beam_vbo;
    GLint ubm_view_proj = p_glGetUniformLocation(beam_program, "view_proj"), ubm_strength = p_glGetUniformLocation(beam_program, "strength");
    p_glGenVertexArrays(1, &beam_vao);
    p_glBindVertexArray(beam_vao);
    p_glGenBuffers(1, &beam_vbo);
    p_glBindBuffer(GL_ARRAY_BUFFER, beam_vbo);
    p_glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, BEAM_FLOATS * sizeof(float), (void*)0);
    p_glEnableVertexAttribArray(0);
    p_glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, BEAM_FLOATS * sizeof(float), (void*)(3 * sizeof(float)));
    p_glEnableVertexAttribArray(1);
    int band_vertices = 0;
    float band_shows = 0; /* fades in and out over a third of a second */
    int16_t band_rects[LAND_SHOWN * 4] = {0};
    uint8_t band_may[LAND_SHOWN] = {0};
    /* The finest graphics' air (shaders.c, fine_vs): made the first time it is chosen. */
    FineAir air = {0};
    GLuint hud_program = link_program(hud_vs, hud_fs);
    GLuint sky_program = link_program(sky_vs, sky_fs);
    GLint us_view_proj = p_glGetUniformLocation(sky_program, "view_proj");
    GLint us_sun_dir = p_glGetUniformLocation(sky_program, "sun_dir");
    GLint us_sun_color = p_glGetUniformLocation(sky_program, "sun_color");
    GLint us_moon_color = p_glGetUniformLocation(sky_program, "moon_color");
    p_glUseProgram(sky_program);
    p_glUniform1f(p_glGetUniformLocation(sky_program, "aspect"), (float)w / h);
    p_glUseProgram(hud_program);
    p_glUniform2f(p_glGetUniformLocation(hud_program, "pixel"), 2.0f / w * (h / 540.0f), 2.0f / h * (h / 540.0f));
    /* Joining someone else's game (net.c): the world, its rules and its save
     * are the host's; this game sends what the player asks for and draws. */
    const char* join = getenv("WARDLIGHT_JOIN");
    if (join && !join[0]) join = NULL;
    /* Hosting: this game also holds the world for others who join it, on
     * WARDLIGHT_HOST (a port; 1 for the usual one). The world's mods run
     * here, as alone; the others are told what to draw of them (mods_net.c).
     * Joined, this game loads none: the host's come as data. */
    int host_port = !join && getenv("WARDLIGHT_HOST") ? atoi(getenv("WARDLIGHT_HOST")) : 0;
    if (host_port == 1) host_port = NET_PORT;
    if (host_port < 1 || host_port > 65535) host_port = 0;
    if (join) mods_clear(); /* none of this machine's, whatever WARDLIGHT_MODS says */
    else load_mods(getenv("WARDLIGHT_SAVE"));
    mods_show();
    net_packs_start(io);
    make_textures();
    if (getenv("WARDLIGHT_EXPORT_TEXTURES")) { /* the game's pictures as a pack (tools/export_textures.sh), and nothing else */
        int n = texture_export(getenv("WARDLIGHT_EXPORT_TEXTURES"));
        printf("blocks: %d textures exported\n", n);
        return n > 0 ? 0 : 1;
    }
    if (!join) { /* texture packs: the world's (a game joined shows the host's, net.c; none of this machine's) */
        texture_packs_find(getenv("WARDLIGHT_SAVE"));
        const char* pack = getenv("WARDLIGHT_TEXTURE_PACK"); /* testing, or the PC's command line: a folder name or a number */
        if (pack) io->texture_pack = (int8_t)(pack[0] >= '0' && pack[0] <= '9' ? atoi(pack) : texture_pack_by_dir_find(pack));
        else io->texture_pack = (int8_t)texture_pack_saved; /* the world's choice, from the last time */
    }

    int heavy = getenv("WARDLIGHT_HEAVY") != NULL;
    if (heavy) world_chunks = 16;
    const char* chunks_env = getenv("WARDLIGHT_CHUNKS");
    if (chunks_env && atoi(chunks_env) >= 4 && atoi(chunks_env) <= MAX_CHUNKS) world_chunks = atoi(chunks_env);
    const char* seed_env = getenv("WARDLIGHT_SEED");
    if (seed_env) world_seed = abs(atoi(seed_env) % 1000000);
    const char* save_path = join ? NULL : getenv("WARDLIGHT_SAVE");
    creative = getenv("WARDLIGHT_CREATIVE") != NULL;
    int separate_draws = getenv("WARDLIGHT_SEPARATE_DRAWS") != NULL;
    GLuint box_program = link_program(box_vs, box_fs);
    GLint ub_view_proj = p_glGetUniformLocation(box_program, "view_proj");
    GLint ub_center = p_glGetUniformLocation(box_program, "center");
    GLint ub_half = p_glGetUniformLocation(box_program, "half_size");
    GLint ub_yaw = p_glGetUniformLocation(box_program, "yaw");
    GLint ub_tilt = p_glGetUniformLocation(box_program, "tilt");
    GLint ub_eye = p_glGetUniformLocation(box_program, "eye");
    GLint ub_color = p_glGetUniformLocation(box_program, "color");
    GLint ub_fog_color = p_glGetUniformLocation(box_program, "fog_color");
    GLint ub_fog_end = p_glGetUniformLocation(box_program, "fog_end");
    GLint ub_glow_through = p_glGetUniformLocation(box_program, "glow_through");
    GLint ub_ambient = p_glGetUniformLocation(box_program, "ambient");
    GLuint inst_program = link_program(instanced_vs, instanced_fs);
    GLint ui_view_proj = p_glGetUniformLocation(inst_program, "view_proj");
    GLint ui_eye = p_glGetUniformLocation(inst_program, "eye");
    GLint ui_fog_color = p_glGetUniformLocation(inst_program, "fog_color");
    GLint ui_fog_end = p_glGetUniformLocation(inst_program, "fog_end");
    GLint ui_glow_through = p_glGetUniformLocation(inst_program, "glow_through");
    GLint ui_ambient = p_glGetUniformLocation(inst_program, "ambient");
    /* Instances: two boxes per creature, one per particle. */
    enum { PREVIEW_BOXES = 13 }; /* the place a block would go: twelve edges and its front */
    enum { DRAWN_DROPS = 48 };   /* things lying where blocks broke, nearest first in the list's order */
    enum { MAX_INSTANCES = MAX_CREATURES * 3 + MAX_NIGHT * 4 + MAX_PARTICLES + MAX_PICKUPS * 2 + BEACONS * BEACON_FAR_BOXES +
                           MAX_DRAWN_FIRES * CAMPFIRE_BOXES + (MAX_SURVIVORS + MAX_PLAYERS) * PERSON_BOXES + MAX_PLAYERS + PREVIEW_BOXES + DRAWN_DROPS * 2 + LAB_BOXES + 2 * HAVEN_RIFT_SEGMENTS /* the Light */ + 64 };
    static float instances[MAX_INSTANCES][INSTANCE_FLOATS];
    GLuint inst_vao, inst_vbo;
    p_glGenVertexArrays(1, &inst_vao);
    p_glBindVertexArray(inst_vao);
    p_glGenBuffers(1, &inst_vbo);
    p_glBindBuffer(GL_ARRAY_BUFFER, inst_vbo);
    p_glBufferData(GL_ARRAY_BUFFER, sizeof instances, NULL, GL_STREAM_DRAW);
    {
        const int sizes[5] = {3, 3, 1, 3, 1}, offsets[5] = {0, 3, 6, 7, 10};
        for (int a = 0; a < 5; a++) {
            p_glVertexAttribPointer(a, sizes[a], GL_FLOAT, GL_FALSE, INSTANCE_FLOATS * sizeof(float),
                                    (void*)(offsets[a] * sizeof(float)));
            p_glVertexAttribDivisor(a, 1);
            p_glEnableVertexAttribArray(a);
        }
    }

    /* The Coletors (boxes.c, coletor_mesh): the body once, where each stands every frame. */
    GLuint coletor_program = link_program(coletor_vs, coletor_fs), coletor_vao, coletor_vbo[2];
    GLint uc_view_proj = p_glGetUniformLocation(coletor_program, "view_proj"), uc_eye = p_glGetUniformLocation(coletor_program, "eye");
    GLint uc_color = p_glGetUniformLocation(coletor_program, "color"), uc_fog_color = p_glGetUniformLocation(coletor_program, "fog_color");
    GLint uc_fog_end = p_glGetUniformLocation(coletor_program, "fog_end"), uc_ambient = p_glGetUniformLocation(coletor_program, "ambient");
    {
        static float body[COLETOR_TRIS * 3][COLETOR_FLOATS];
        float pivots[COLETOR_PARTS][4];
        coletor_mesh(body, pivots);
        p_glUseProgram(coletor_program);
        p_glUniform4fv(p_glGetUniformLocation(coletor_program, "pivots"), COLETOR_PARTS, &pivots[0][0]);
        p_glGenVertexArrays(1, &coletor_vao);
        p_glBindVertexArray(coletor_vao);
        p_glGenBuffers(2, coletor_vbo);
        p_glBindBuffer(GL_ARRAY_BUFFER, coletor_vbo[0]);
        p_glBufferData(GL_ARRAY_BUFFER, sizeof body, body, GL_STATIC_DRAW);
        const int sizes[3] = {3, 3, 1}, offsets[3] = {0, 3, 6};
        for (int a = 0; a < 3; a++) {
            p_glVertexAttribPointer(a, sizes[a], GL_FLOAT, GL_FALSE, COLETOR_FLOATS * sizeof(float), (void*)(offsets[a] * sizeof(float)));
            p_glEnableVertexAttribArray(a);
        }
        p_glBindBuffer(GL_ARRAY_BUFFER, coletor_vbo[1]);
        p_glBufferData(GL_ARRAY_BUFFER, MAX_NIGHT * COLETOR_PLACE * sizeof(float), NULL, GL_STREAM_DRAW);
        p_glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, COLETOR_PLACE * sizeof(float), (void*)0);
        p_glVertexAttribPointer(4, 3, GL_FLOAT, GL_FALSE, COLETOR_PLACE * sizeof(float), (void*)(4 * sizeof(float)));
        for (int a = 3; a < 5; a++) {
            p_glVertexAttribDivisor(a, 1);
            p_glEnableVertexAttribArray(a);
        }
    }
    float coletors[MAX_NIGHT][COLETOR_PLACE];

    double build_start = now_ms();
    static Game game;
    game_init(&game);
    net_pieces_init(&game); /* the protocol's layout, to tell this build's games on the network from others' (lan.c) */
    io->chest_open = -1; /* a zeroed block would read as chest 0 open while the world loads */
    int loaded = 1, exit_code = 0;
    { /* The player's notebook is their profile's, for any world (plans.c): WARDLIGHT_NOTEBOOK (the app's),
       * else beside the PC's settings; without either, the world keeps it, as before. */
        const char* book = getenv("WARDLIGHT_NOTEBOOK");
        const char* settings = getenv("WARDLIGHT_SETTINGS");
        char path[4200] = "";
        if (book && *book) snprintf(path, sizeof path, "%s", book);
        else if (settings && *settings) snprintf(path, sizeof path, "%s.notebook", settings);
        notebook_profile_start(player_id(), path);
    }
    if (join) {
        net_join_password(getenv("WARDLIGHT_JOIN_PASSWORD")); /* if the host asks for one */
        if (!net_join(&game, join, player_id(), getenv("WARDLIGHT_PLAYER_NAME"), io)) {
            printf("blocks: could not join %s: %s\n", join, client.error);
            fflush(stdout);
            if (!net_host_update) return 3;
            /* Another version: the screens say which (the app from SharedIo, the PC from its input). */
            io->host_update = net_host_update;
            io->own_update = net_update();
            if (platform && platform->input) platform->input->refused_update = net_host_update;
            return 6;
        }
    } else {
        shared_world = host_port != 0;
        loaded = game_open_world(&game, save_path, max_frames && getenv("WARDLIGHT_BENCH"));
    }
    GLuint ebo;
    p_glGenBuffers(1, &ebo);
    scratch_fits(); /* its first room */
    /* Buffers for every chunk a place can have; each is meshed when the
     * player first comes near it (mesh_near). */
    for (int i = 0; i < MAX_CHUNKS; i++)
        for (int j = 0; j < MAX_CHUNKS; j++) {
            Chunk* ch = &chunks[i][j];
            p_glGenVertexArrays(1, &ch->vao);
            p_glBindVertexArray(ch->vao);
            p_glGenBuffers(1, &ch->vbo);
            p_glBindBuffer(GL_ARRAY_BUFFER, ch->vbo);
            p_glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
            p_glVertexAttribPointer(0, 4, GL_UNSIGNED_BYTE, GL_FALSE, sizeof(Vertex), (void*)0);
            p_glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_FALSE, sizeof(Vertex), (void*)4);
            p_glEnableVertexAttribArray(0);
            p_glEnableVertexAttribArray(1);
        }
    GLuint hud_vao;
    p_glGenVertexArrays(1, &hud_vao);
    /* The saw's preview: the shape the aimed block would be cut into, drawn
     * over it, see-through (saw_preview). */
    GLuint preview_vao, preview_vbo;
    p_glGenVertexArrays(1, &preview_vao);
    p_glBindVertexArray(preview_vao);
    p_glGenBuffers(1, &preview_vbo);
    p_glBindBuffer(GL_ARRAY_BUFFER, preview_vbo);
    p_glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
    p_glVertexAttribPointer(0, 4, GL_UNSIGNED_BYTE, GL_FALSE, sizeof(Vertex), (void*)0);
    p_glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_FALSE, sizeof(Vertex), (void*)4);
    p_glEnableVertexAttribArray(0);
    p_glEnableVertexAttribArray(1);

    if (!join) game_place_player(&game, loaded);
    if (host_port) { /* the host's own player sits down like any other, and the door opens */
        game_share(&game);
        Seat* mine = game_join(&game, player_id(), getenv("WARDLIGHT_PLAYER_NAME"), io);
        if (getenv("WARDLIGHT_GROUP_MAX") && atoi(getenv("WARDLIGHT_GROUP_MAX")) >= 2 && atoi(getenv("WARDLIGHT_GROUP_MAX")) <= GROUP_MOST)
            group_limit = atoi(getenv("WARDLIGHT_GROUP_MAX"));
        /* A game hosted from a PC takes 8, as it always has; a phone is told 4. */
        net_host_limit(getenv("WARDLIGHT_MAX_PLAYERS") ? atoi(getenv("WARDLIGHT_MAX_PLAYERS")) : NET_HOSTED_PLAYERS);
        if (getenv("WARDLIGHT_PASSWORD") && !net_host_password(getenv("WARDLIGHT_PASSWORD"))) /* kept only as secret.c keeps it */
            printf("blocks: that password could not be set: anyone may join\n");
        else if (host.secret.set) printf("blocks: a password is asked for\n");
        if (mine && net_host_start(&game, host_port)) {
            host.local = me = mine;
            land_host_seat = mine; /* they speak for the world's land (land.c) */
            particles_tap = host_particles;
            sounds_tap = host_sound_at;
            printf("blocks: hosting on port %d\n", host_port);
            if (getenv("WARDLIGHT_TEXTURE_PACK") && io->texture_pack > 0) net_host_pack(io->texture_pack - 1, 1); /* everyone is shown it, from the start */
            idle_save_path = save_path;
                        blocks_idle = host_idle; /* standing still in the background: saved, and the others are told */
            net_invite_say(host_port);
            char world_name[LAN_WORLD];
            if (getenv("WARDLIGHT_WORLD_NAME")) snprintf(world_name, sizeof world_name, "%s", getenv("WARDLIGHT_WORLD_NAME"));
            else net_world_name(save_path, world_name, sizeof world_name);
            lan_say_start(world_name, mine->name, host_port); /* found on the local network without typing (lan.c) */
        } else { /* the port is taken: play alone, as the world's owner */
            printf("blocks: could not host on port %d, playing alone\n", host_port);
            if (mine) game_leave(&game, mine);
            host_port = 0;
            shared_world = 0;
            seats[0].used = 1;
            seat_restore(&seats[0], &owner_kept);
            if (!loaded) seats[0].body = (Player){game.spawn_x, game.spawn_y, game.spawn_z, 0, 0, -0.25f, 0};
            me = &seats[0];
        }
    }
    if (getenv("WARDLIGHT_TEST_FORMS") && !join) { /* testing: every shape in front of the start, and carved blocks */
        printf("blocks: %d blocks with a form in front of the start\n",
               forms_on_show((int)game.spawn_x, (int)game.spawn_y, (int)game.spawn_z));
        printf("blocks: %d carved blocks in front of the start\n",
               carvings_on_show((int)game.spawn_x, (int)game.spawn_y, (int)game.spawn_z));
    }
    if (getenv("WARDLIGHT_TEST_LAMPS") && !join) { /* testing the graphics: lamps on posts in front of the start, a campfire */
        int lx = (int)game.spawn_x, ly = (int)game.spawn_y, lz = (int)game.spawn_z;
        for (int k = 0; k < 4; k++) {
            int px = lx + (k % 2 ? 3 : -3), pz = lz - 5 - k * 4, py = ly;
            while (py > 1 && block_at(px, py - 1, pz) == AIR) py--;
            set_block(px, py, pz, STONE_BRICKS);
            set_block(px, py + 1, pz, STONE_BRICKS);
            set_block(px, py + 2, pz, LAMP);
        }
        set_block(lx, ly, lz - 9, CAMPFIRE);
        count_lamps();
    }
    if (getenv("WARDLIGHT_TEST_MIST") && !join) { /* testing the graphics: on the ground in the mist, facing the nearest unlit beacon's rift */
        int best = -1;
        float best_d = 1e9f;
        for (int k = 0; k < BEACONS; k++) {
            if (beacon_y[k] < 0 || beacon_lit(k)) continue;
            float dx = rift_x[k] - me->body.x, dz = rift_z[k] - me->body.z, d = dx * dx + dz * dz;
            if (d < best_d) best_d = d, best = k;
        }
        if (best >= 0) { /* (2: farther, looking up a little, the whole tower in sight) */
            int whole = atoi(getenv("WARDLIGHT_TEST_MIST")) == 2;
            float x = rift_x[best] + (whole ? 20.0f : 11.0f), z = rift_z[best] + (whole ? 9.0f : 4.0f);
            int y = WY - 2;
            while (y > 1 && block_at((int)x, y - 1, (int)z) == AIR) y--;
            me->body = (Player){x, (float)y, z, 0, 0, 0, 0};
            me->body.yaw = atan2f(rift_x[best] - x, -(rift_z[best] - z));
            if (whole) me->body.pitch = 0.32f;
            printf("blocks: in the mist by beacon %d (%.0f %.0f)\n", best, rift_x[best], rift_z[best]);
        }
    }
    if ((getenv("WARDLIGHT_TEST_CAVES") || getenv("WARDLIGHT_TEST_IN_CAVE")) && !join) { /* measuring the drawing: caves under the start */
        if (getenv("WARDLIGHT_TEST_CAVES")) /* dug for the test; without it, the world's own (world.c, Caves) */
            printf("blocks: %d blocks dug for caves\n", test_caves((int)game.spawn_x, (int)game.spawn_z, atoi(getenv("WARDLIGHT_TEST_CAVES"))));
        /* And the player in the nearest of them, on its floor; with 2, by a
         * pedra-lume, looking at it; with 3, on the ground outside a mouth,
         * looking in (for pictures). */
        int in_cave_how = getenv("WARDLIGHT_TEST_IN_CAVE") ? atoi(getenv("WARDLIGHT_TEST_IN_CAVE")) : 0;
        for (int r = 0, found = 0; in_cave_how && r < 90 && !found; r++)
            for (int dx = -r; dx <= r && !found; dx++)
                for (int dz = -r; dz <= r && !found; dz++) {
                    if (abs(dx) != r && abs(dz) != r) continue;
                    int cx = (int)game.spawn_x + dx, cz = (int)game.spawn_z + dz, h = terrain_height(cx, cz);
                    if (in_cave_how == 3) { /* a mouth: the ground opened, above the sea, away from the start's buildings */
                        if (r < 24 || cx < 12 || cz < 12 || cx >= WX - 12 || cz >= WZ - 12 || h <= WATER_LEVEL + 1 || block_at(cx, h, cz) != AIR || block_at(cx, h - 1, cz) != AIR) continue;
                        int sky = 1; /* open to the sky: not the inside of a building */
                        for (int y = h + 1; y < WY && sky; y++) sky = block_at(cx, y, cz) == AIR;
                        if (!sky) continue;
                        for (int d = 0; d < 8 && !found; d++) {
                            float a = d * 0.7854f;
                            int px = cx + (int)lroundf(sinf(a) * 6), pz = cz - (int)lroundf(cosf(a) * 6), py = WY - 2;
                            while (py > 1 && !is_solid(block_at(px, py - 1, pz))) py--;
                            if (py < h - 1 || py > h + 2 || block_at(px, py - 1, pz) != GRASS) continue;
                            me->body.x = px + 0.5f, me->body.y = (float)py, me->body.z = pz + 0.5f;
                            me->body.yaw = atan2f(cx - px, -(float)(cz - pz)), me->body.pitch = atan2f(h - 1 - (py + 1.6f), 6);
                            printf("blocks: a mouth at %d %d %d, the player at %d %d %d\n", cx, h, cz, px, py, pz);
                            found = 1;
                        }
                        continue;
                    }
                    for (int y = 2; y < 20 && !found; y++) {
                        if (block_at(cx, y - 1, cz) != STONE || block_at(cx, y, cz) != AIR || block_at(cx, y + 1, cz) != AIR ||
                            block_at(cx, y + 2, cz) != AIR || y >= h - 6)
                            continue;
                        int lx = 0, ly = 0, lz = 0, lume = in_cave_how != 2;
                        for (int ax = -3; ax <= 3 && !lume; ax++)
                            for (int az = -3; az <= 3 && !lume; az++)
                                for (int ay = -1; ay <= 3 && !lume; ay++)
                                    if (block_at(cx + ax, y + ay, cz + az) == LUME && (abs(ax) > 1 || abs(az) > 1)) {
                                        int seen = 1; /* nothing between the eye and it */
                                        for (int k = 1; k < 10 && seen; k++) {
                                            float f = k / 10.0f;
                                            int qx = (int)floorf(cx + 0.5f + (ax) * f), qy = (int)floorf(y + 1.6f + (ay + 0.5f - 1.6f) * f), qz = (int)floorf(cz + 0.5f + (az) * f);
                                            int b = block_at(qx, qy, qz);
                                            seen = b == AIR || (qx == cx + ax && qy == y + ay && qz == cz + az);
                                        }
                                        if (seen) lume = 1, lx = ax, ly = ay, lz = az;
                                    }
                        if (!lume) continue;
                        me->body.x = cx + 0.5f, me->body.y = (float)y, me->body.z = cz + 0.5f;
                        printf("blocks: in a cave at %d %d %d (pedra-lume at %+d %+d %+d)\n", cx, y, cz, lx, ly, lz);
                        if (in_cave_how == 2) me->body.yaw = atan2f((float)lx, -(float)lz), me->body.pitch = atan2f(ly + 0.5f - 1.6f, sqrtf((float)(lx * lx + lz * lz)));
                        found = 1;
                    }
                }
        for (int i = 0; i < CHUNKS; i++)
            for (int j = 0; j < CHUNKS; j++) slot_for(this_dim, i, j)->dirty = 2;
    }
    if (getenv("WARDLIGHT_TEST_ROOM") && !join) { /* testing: a closed room with a lamp around the start */
        int rx = (int)game.spawn_x, ry = (int)game.spawn_y, rz = (int)game.spawn_z, open = atoi(getenv("WARDLIGHT_TEST_ROOM")) == 2;
        for (int dx = -2; dx <= 2; dx++)
            for (int dz = -2; dz <= 2; dz++)
                for (int dy = -1; dy <= 3; dy++) {
                    int edge = abs(dx) == 2 || abs(dz) == 2 || dy == -1 || dy == 3;
                    world_put(rx + dx, ry + dy, rz + dz, (edge ? PLASTER : AIR));
                }
        world_put(rx, ry + 3, rz, LAMP);
        if (open) { world_put(rx + 2, ry, rz, AIR); world_put(rx + 2, ry + 1, rz, AIR); } /* a doorway */
        count_lamps();
        for (int i = 0; i < CHUNKS; i++)
            for (int j = 0; j < CHUNKS; j++) slot_for(this_dim, i, j)->dirty = 2;
    }
    /* A loaded world keeps the direction the player faced; the pitch starts
     * from the default, whatever the app's look angle is by now (the player
     * may have dragged while the world was loading). Only the game clamps
     * the pitch (game_step). */
    if (!join) {
        me->base_yaw = io->look_yaw - me->body.yaw;
        me->base_pitch = io->look_pitch;
        me->seen_breaks = io->breaks;
        me->seen_cuts = io->cut_asks;
        me->seen_places = io->places;
        me->seen_crafts = io->crafts;
    }

    /* Time of day: the save's, or WARDLIGHT_TIME, or the morning. */
    const char* time_env = getenv("WARDLIGHT_TIME");
    if (time_env && (!loaded || max_frames)) day_time = fmodf(fabsf((float)atof(time_env)), 1.0f);
    float day_seconds = 15 * 60;
    if (getenv("WARDLIGHT_DAY_SECONDS") && atof(getenv("WARDLIGHT_DAY_SECONDS")) >= 10)
        day_seconds = (float)atof(getenv("WARDLIGHT_DAY_SECONDS"));
    const float default_far = heavy ? 128.0f : 72.0f;
    float far = default_far;
    double build_ms;
    {
        /* What the player sees from where they start is meshed before the
         * first frame; the rest of the world waits for them to come near. */
        const float start_far = io->view_distance > 0 ? (io->view_distance < 32 ? 32.0f : io->view_distance > 160 ? 160.0f : (float)io->view_distance)
                                                      : default_far;
        if (!join) game_for(&game, me);
        mesh_near(me->body.x, me->body.z, start_far + CHUNK, 1);
        build_ms = now_ms() - build_start;
        int total_quads = 0;
        for (int i = 0; i < MAX_CHUNKS; i++)
            for (int j = 0; j < MAX_CHUNKS; j++) total_quads += chunks[i][j].quads + chunks[i][j].water_quads;
        if (join) /* a client holds the chunks near its player, as the host sends them */
            printf("blocks: world joined in %.0f ms, %d faces, %d of %d chunks here, their blocks take %zu KB\n", build_ms, total_quads,
                   client.chunks_got, CHUNKS * CHUNKS, dims_bytes() / 1024);
        else
            printf("blocks: world %s in %.0f ms, %d faces, seed %d, %d of %d chunks made, their blocks take %zu KB\n",
                   loaded ? "loaded" : "built", build_ms, total_quads, world_seed, dim_columns_made(&dims[0]), dims[0].chunks * dims[0].chunks,
                   dims_bytes() / 1024);
        fflush(stdout);
    }
    float fire_clock = 0, smoke_wait = 0; /* campfire flicker and smoke */
    int was_paused = 0;
    /* Danger: night creatures and fall damage. Creative worlds have neither;
     * peaceful worlds (WARDLIGHT_PEACEFUL) keep falls but no attackers. */
    int peaceful = getenv("WARDLIGHT_PEACEFUL") != NULL;
    if (!join) night_limit = creative || peaceful || (max_frames && getenv("WARDLIGHT_BENCH")) ? 0 : heavy ? MAX_NIGHT : 10;
    if (!join) laws_options(getenv("WARDLIGHT_COLD"), getenv("WARDLIGHT_FIRE"), getenv("WARDLIGHT_FURNACES")); /* the world's cold and fire (laws.c) */
    if (!join) laws_options_more(getenv("WARDLIGHT_FURNACES"), getenv("WARDLIGHT_PARTS")); /* furnaces and parts (laws.c) */
    if (!join && !loaded) society_options(getenv("WARDLIGHT_SOCIETY")); /* a new world's society (society.c) */
    if (!join) scripts_load(); /* a script runs only where the world is: never in a joined game */
    if (platform && platform->game_screens) script_say = screens_say;
    if (host_port) net_host_script_say(); /* what a script says to a joined player goes to them */
    scripts_start();
    /* Survival: hunger and cold (not in creative worlds or the benchmark). */
    int survival = !creative && !(max_frames && getenv("WARDLIGHT_BENCH"));
    if (heavy) spawn_creatures(MAX_CREATURES);
    else if (getenv("WARDLIGHT_CREATURES")) {
        int n = atoi(getenv("WARDLIGHT_CREATURES"));
        spawn_creatures(n < 0 ? 0 : n > MAX_CREATURES ? MAX_CREATURES : n);
    }
    printf("blocks: %s mode, %dx%d chunks, %d creatures, view distance %.0f\n", heavy ? "heavy" : "normal",
           world_chunks, world_chunks, creature_count, far);
    step_parts_on = 1; /* a few readings of the clock a step (prof.c), for the log */
    double last = now_ms(), stats_start = last, work_total = 0;
    int stats_frames = 0, frames = 0;
    double last_frame_end = 0, worst_gap = 0; /* the longest time between two frames this second */
    double steady_start = 0, steady_worst = 0; /* after the first 60 frames (the world coming in): for measuring */
    /* Dynamic resolution looks at half a second at a time. */
    double wait_total = 0, window_start = last, window_work = 0, window_wait = 0;
    int window_frames = 0, calm_windows = 0, cooldown_windows = 0, missed_windows = 0;
    int stuck_windows = 0, probing = 0, probe_windows = 0;
    double probe_fps = 0, no_lower_until = 0;
    const int launch_fps_limit = fps_limit;
    double target_fps = fps_limit > 0 ? fps_limit : 60;
    const double run_start = last;
    double log_ms = 0, log_work = 0, log_wait = 0; /* since the last printed statistics */
    int log_frames = 0;
    float log_low_fps = 1e9f;
    GLsync previous = 0;
    io->width = w;
    io->height = h;
    io->build_ms = (float)build_ms;
    memory_init();
    memory_watch_start(); /* what the system says of the memory is read in a thread of its own (memory.c) */
    float memory_wait = 0, memory_dt = 0; /* the ceiling is looked at once a second */
    if (memory.ceiling) printf("blocks: memory ceiling %zu MB\n", memory.ceiling >> 20);

    start_audio();
    if (platform && platform->game_screens) screens_start(io, save_path);
    else detect_language(); /* the app's own screens: the letters a note is read in still follow the language */
    printf("blocks: language %s\n", lang_pt ? "pt" : "en");
    if (getenv("WARDLIGHT_GRAPHICS")) io->graphics_quality = atoi(getenv("WARDLIGHT_GRAPHICS")); /* testing and measuring */
    if (getenv("WARDLIGHT_GLOW")) glow_percent = atoi(getenv("WARDLIGHT_GLOW"));
    if (getenv("WARDLIGHT_MIST_MORE")) io->mist_more = atoi(getenv("WARDLIGHT_MIST_MORE")); /* testing "Avançado" */
    if (getenv("WARDLIGHT_LIGHT_GLOW")) io->light_glow = atoi(getenv("WARDLIGHT_LIGHT_GLOW"));
    if (getenv("WARDLIGHT_AIR_SHARP")) io->air_sharp = atoi(getenv("WARDLIGHT_AIR_SHARP"));
    if (getenv("WARDLIGHT_SCALE")) io->scale_percent_max = atoi(getenv("WARDLIGHT_SCALE")); /* testing: the 3D scene smaller, as on a phone */
    int bench = max_frames > 0 && getenv("WARDLIGHT_BENCH") != NULL;
    /* What is left out of the drawing (measuring, checking): -1 only what
     * is beyond the fog, 0 as before
     * the audit (beyond the fog, or well behind the camera), 1 the chunks out of the camera's view, 2 their
     * floors out of it too, 3 (as the game plays) also what is closed off
     * from the camera, such as caves under the ground. */
    int cull = getenv("WARDLIGHT_CULL") ? atoi(getenv("WARDLIGHT_CULL")) : 3;
    int cull_map = getenv("WARDLIGHT_CULL_MAP") ? atoi(getenv("WARDLIGHT_CULL_MAP")) : -1; /* on that frame, print the floors drawn */
    if (bench && !time_env) day_time = 0.5f; /* the same light on every run */
    const char* lock_env = getenv("WARDLIGHT_TIME_LOCK");
    if (lock_env) time_lock = fmodf(fabsf((float)atof(lock_env)), 1.0f);
    game.bench_x = me->body.x;
    game.bench_y = me->body.y + 10;
    game.bench_z = me->body.z;
    if (getenv("WARDLIGHT_BENCH_PITCH")) bench_pitch = (float)atof(getenv("WARDLIGHT_BENCH_PITCH")); /* measuring: the ground, the sky */
    if (getenv("WARDLIGHT_TEST_IN_CAVE")) game.bench_y = me->body.y; /* in the cave, not over it */
    /* Pieces made by steps (piece_draw.c): for now only test pieces before the
     * start (WARDLIGHT_TEST_PIECES=1), meshed once, drawn in one call. */
    GLuint piece_program = link_program(piece_vs, piece_fs), piece_vao, piece_vbo;
    GLint upc_view_proj = p_glGetUniformLocation(piece_program, "view_proj"), upc_eye = p_glGetUniformLocation(piece_program, "eye");
    GLint upc_ambient = p_glGetUniformLocation(piece_program, "ambient"), upc_fog_color = p_glGetUniformLocation(piece_program, "fog_color");
    GLint upc_fog_end = p_glGetUniformLocation(piece_program, "fog_end");
    int piece_vertices = 0;
    p_glGenVertexArrays(1, &piece_vao);
    p_glBindVertexArray(piece_vao);
    p_glGenBuffers(1, &piece_vbo);
    p_glBindBuffer(GL_ARRAY_BUFFER, piece_vbo);
    p_glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, PIECE_FLOATS * sizeof(float), (void*)0);
    p_glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, PIECE_FLOATS * sizeof(float), (void*)(3 * sizeof(float)));
    p_glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, PIECE_FLOATS * sizeof(float), (void*)(6 * sizeof(float)));
    for (int a = 0; a < 3; a++) p_glEnableVertexAttribArray(a);
    if (getenv("WARDLIGHT_TEST_PIECES") && !join) {
        MadePiece test[8];
        int px = (int)(bench ? game.bench_x : me->body.x) + 2, pz = (int)(bench ? game.bench_z : me->body.z) - 3;
        px = px < 2 ? 2 : px > WX - 10 ? WX - 10 : px, pz = pz < 12 ? 12 : pz > WZ - 2 ? WZ - 2 : pz;
        int py = column_top(world_column(px / CHUNK, pz / CHUNK), px % CHUNK, pz % CHUNK) + 1;
        int count = pieces_for_test(test, px, py, pz);
        static float verts[60000][PIECE_FLOATS];
        for (int k = 0; k < count; k++) piece_vertices += piece_mesh(&test[k], verts + piece_vertices, 60000 - piece_vertices);
        p_glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)piece_vertices * sizeof verts[0], verts, GL_STATIC_DRAW);
        printf("blocks: %d test pieces at %d %d %d, %d triangles\n", count, px, py, pz, piece_vertices / 3);
    }
    /* Measuring a wall carved by hand (tools/draw_bench.sh): WARDLIGHT_BENCH_CARVED=1
     * raises a wall of stone bricks 16 wide and 6 high 6 blocks along -z from
     * where the benchmark looks, and carves each block's front at 16 into a
     * relief of its own (=2: the same relief on all, which a column keeps
     * once), as many as the columns have room for. */
    if (bench && getenv("WARDLIGHT_BENCH_CARVED") && !join) {
        int same = atoi(getenv("WARDLIGHT_BENCH_CARVED")) == 2, x0 = (int)game.bench_x - 8, z = (int)game.bench_z - 6, carved = 0, tried = 0;
        int y0 = column_top(world_column((x0 + 8) / CHUNK, z / CHUNK), (x0 + 8) % CHUNK, z % CHUNK) + 1;
        static uint8_t relief[512];
        for (int dx = 0; dx < 16; dx++)
            for (int dy = 0; dy < 6; dy++) {
                int x = x0 + dx, y = y0 + dy;
                if (x < 0 || z < 0 || x >= WX || z >= WZ || y >= WY) continue;
                world_put(x, y, z, STONE_BRICKS);
                memset(relief, 0xFF, sizeof relief);
                uint32_t h = same ? 7u : (uint32_t)(dx * 73856093u ^ dy * 19349663u);
                for (int i = 0; i < 16; i++) /* the front (+z) cut in to a depth of 0 to 5 cubes, a tile of 4 x 4 at a time */
                    for (int j = 0; j < 16; j++) {
                        uint32_t t = (h ^ (uint32_t)((i / 4) * 31 + (j / 4) * 17)) * 2654435761u;
                        int depth = (int)(t >> 29) % 6;
                        for (int k = 16 - depth; k < 16; k++) relief[(i * 16 + j) * 2 + k / 8] &= (uint8_t)~(1u << (k % 8));
                    }
                tried++;
                carved += carve_block(x, y, z, 16, relief);
            }
        for (int i = x0 / CHUNK; i <= (x0 + 15) / CHUNK; i++) /* meshed already: again, with it */
            if (i >= 0 && i < CHUNKS) slot_for(this_dim, i, z / CHUNK)->dirty = 2;
        printf("blocks: a wall carved at 16, %d of %d blocks (%s), %d blocks away\n", carved, tried, same ? "one relief" : "each its own", 6);
    }
    /* Measuring what drawing them costs (tools/draw_bench.sh): WARDLIGHT_BENCH_COLETORS=n
     * puts a pack of n Coletors in front of the camera every frame, two of them
     * running; WARDLIGHT_BENCH_TOWER=d a lit beacon tower d blocks along +x
     * from where the benchmark looks (beacon_draw.c draws it from afar). */
    int bench_coletors = bench && getenv("WARDLIGHT_BENCH_COLETORS") ? atoi(getenv("WARDLIGHT_BENCH_COLETORS")) : 0;
    bench_coletors = bench_coletors < 0 ? 0 : bench_coletors > MAX_NIGHT ? MAX_NIGHT : bench_coletors;
    if (bench && getenv("WARDLIGHT_BENCH_TOWER") && !join) {
        int tx = (int)game.bench_x + atoi(getenv("WARDLIGHT_BENCH_TOWER")), tz = (int)game.bench_z;
        tx = tx < TOWER_BOX ? TOWER_BOX : tx > WX - TOWER_BOX - 1 ? WX - TOWER_BOX - 1 : tx;
        int ground = column_top(world_column(tx / CHUNK, tz / CHUNK), tx % CHUNK, tz % CHUNK), tall = tower_height(ground + 1);
        Plan tower = {0};
        if (tall && beacon_tower_plan(&tower, tall) && plan_stamp(&tower, tx - TOWER_MID, ground + 1, tz - TOWER_MID)) {
            beacon_x[0] = tx, beacon_z[0] = tz, beacon_y[0] = ground + 1 + tall - 3;
            world_put(tx, beacon_y[0], tz, BEACON_ON);
            for (int i = (tx - TOWER_MID) / CHUNK; i <= (tx + TOWER_MID) / CHUNK; i++) /* meshed already: again, with it */
                for (int j = (tz - TOWER_MID) / CHUNK; j <= (tz + TOWER_MID) / CHUNK; j++) slot_for(this_dim, i, j)->dirty = 2;
            printf("blocks: a lit beacon tower %d high at %d %d %d, %.0f blocks away\n", tall, tx, beacon_y[0], tz, tx - game.bench_x);
        }
        plan_clear(&tower);
    }
    double stats_wait = 0, bench_start = 0, bench_work = 0, bench_wait = 0;
    int bench_frames = 0;
    /* The benchmark splits a frame: the rules, the meshing, handing the
     * drawing to the GPU, and the GPU finishing it (a glFinish, only when
     * measuring); with the triangles, draw calls and the worst frame. */
    /* The test record's split of a frame (rec_* in SharedIo), summed over a second. */
    double rec_rules = 0, rec_mesh = 0, rec_draw = 0, rec_worst = 0, rec_worst_parts[3] = {0, 0, 0}, frame_parts[3] = {0, 0, 0};
    float rec_last_look = 0, rec_last_yaw = 0;
    int rec_moves = 0, rec_slips = 0, rec_seen = 0;
    double phase_at = 0, bench_rules = 0, bench_mesh = 0, bench_issue = 0, bench_gpu = 0, bench_worst = 0, bench_terrain = 0;
    double bench_tris = 0, bench_draws = 0, bench_chunks = 0;
    const int bench_warmup = 60; /* frames left out: shaders, caches, ramp-up */
    double last_save = last;
    int seen_dim = 0, seen_born = 0; /* the place the meshes were last made for */
    int place_new = 0;                /* 1: this frame shows a place the last one did not; 2: still meshing it */
    int place_frames = 0, place_chunks = 0;
    double place_since = 0;
    /* Testing: the player is taken to the other side at this frame and brought back at that one. */
    int test_there = 0, test_back = 0;
    float test_spin = getenv("WARDLIGHT_TEST_SPIN") ? (float)atof(getenv("WARDLIGHT_TEST_SPIN")) : 0;
    if (getenv("WARDLIGHT_TEST_OTHER_SIDE") && !join) sscanf(getenv("WARDLIGHT_TEST_OTHER_SIDE"), "%d:%d", &test_there, &test_back);
    /* Testing (WARDLIGHT_TEST_LIGHT=frame:view): from this frame on the player
     * looks at the Light of the place they are in: view 0 from outside its
     * gate, 1 inside its hall at the rift, 2 into its room of beds. */
    int test_light = 0, test_light_view = 0;
    if (getenv("WARDLIGHT_TEST_LIGHT") && !join) sscanf(getenv("WARDLIGHT_TEST_LIGHT"), "%d:%d", &test_light, &test_light_view);
    if (bench) save_path = NULL; /* the benchmark never touches saves */
    /* Testing: every frame advances the game by the same time, whatever the
     * machine's speed, so two runs with the same input end in the same
     * state (printed at the end: see state_sum). */
    const char* step_env = getenv("WARDLIGHT_STEP_MS");
    const float fixed_dt = step_env && atof(step_env) > 0 ? (float)atof(step_env) / 1000.0f : 0;

    if (!join) {
        game.survival = survival;
        game.bench = bench;
        game.max_frames = max_frames;
        game.day_seconds = day_seconds;
    }

    while (!io->quit && (max_frames == 0 || frames < max_frames)) {
        /* Native ways: input and window events; a window can change size. */
        if (platform && platform->frame) {
            int nw = w, nh = h;
            platform->frame(io, &nw, &nh);
            if ((nw != w || nh != h) && nw >= 64 && nh >= 64 && nw <= 8192 && nh <= 8192) {
                w = nw;
                h = nh;
                delete_target(fbo);
                if (!create_target(w, h, &fbo)) break;
                if (scene_fbo) {
                    delete_target(scene_fbo);
                    if (!create_target(w, h, &scene_fbo)) scene_fbo = 0, dynamic = 0;
                }
                p_glUseProgram(sky_program);
                p_glUniform1f(p_glGetUniformLocation(sky_program, "aspect"), (float)w / h);
                p_glUseProgram(hud_program);
                p_glUniform2f(p_glGetUniformLocation(hud_program, "pixel"), 2.0f / w * (h / 540.0f), 2.0f / h * (h / 540.0f));
                io->width = w;
                io->height = h;
            }
        }
        double frame_start = now_ms();
        float dt = (float)((frame_start - last) / 1000.0);
        last = frame_start;
        if (dt > 0.1f) dt = 0.1f;
        if (fixed_dt > 0) dt = fixed_dt;

        /* ---- Settings and pause ---- */
        int paused = io->paused != 0;
        if (was_paused && !paused) stop_speech(); /* the note was closed */
        was_paused = paused;
        /* A recorder's voice: played, stopped, and how far it has gone. */
        static int seen_voice_plays, seen_voice_stops;
        if (io->voice_plays != seen_voice_plays) {
            seen_voice_plays = io->voice_plays;
            char name[32];
            memcpy(name, io->voice_name, sizeof name);
            name[sizeof name - 1] = 0;
            play_voice(name, seen_voice_plays);
        }
        if (io->voice_stops != seen_voice_stops) {
            seen_voice_stops = io->voice_stops;
            stop_speech();
        }
        {
            int pos_ms, length_ms;
            io->voice_playing = voice_state(&pos_ms, &length_ms);
            io->voice_pos_ms = pos_ms;
            io->voice_length_ms = length_ms;
        }
        int view = io->view_distance;
        far = view > 0 ? (view < 32 ? 32.0f : view > 160 ? 160.0f : (float)view) : default_far;
        if (me->build) { /* the build mode: as far as the zone's farthest edge from the camera, up to the farthest setting */
            BuildZone zn = build_zone_of(me);
            float reach;
            if (zn.kind == ZONE_ROUND) reach = hypotf(me->cam[0] - zn.cx, me->cam[2] - zn.cz) + zn.r;
            else reach = hypotf(fmaxf(fabsf(me->cam[0] - zn.x0), fabsf(me->cam[0] - zn.x1)), fmaxf(fabsf(me->cam[2] - zn.z0), fabsf(me->cam[2] - zn.z1)));
            reach += CHUNK;
            far = fmaxf(far, fminf(reach, 160.0f));
        }
        /* Under a memory ceiling (memory.c), once a second: how much the game
         * takes and how deep to cut; then what is far is let go of, the
         * silent sounds, how far the screen shows and how much may wait for
         * each player. Nothing of it changes the game. */
        memory_dt += dt;
        if ((memory_wait -= dt) <= 0) {
            memory_wait = 1;
            MemoryUse use = memory_use_now();
            int was_cut = memory.cut, cut = memory_decide(&use, memory_dt);
            memory_dt = 0;
            float most = memory_view_most(cut), reach = most > 0 && far > most ? most : far;
            memory_cut_rules(cut, reach);
            size_t freed = cut >= 1 ? meshes_forget_far(me->body.x, me->body.z, reach + 2 * CHUNK) : 0;
            freed += sounds_trim(cut >= 3 ? 2.0f : 30.0f, 1.0f); /* a bed silent for 30 s lets go (audio.c) */
            if (cut != was_cut) {
                printf("blocks: memory %zu of %zu MB, cut %d now (view at most %.0f blocks, %zu MB a player may wait for)\n",
                       memory.total >> 20, memory.ceiling >> 20, cut, reach, net_max_pending >> 20);
                memory_report(&use);
                printf("blocks: memory: a step back waits for %.0f calm seconds\n", memory_hold());
            }
            if (freed >= (64u << 10)) printf("blocks: memory: let go of %zu KB of meshes and sounds\n", freed >> 10);
            io->memory_mb = (int32_t)(memory.total >> 20);
            io->memory_limit_mb = (int32_t)(memory.ceiling >> 20);
            io->memory_cut = cut;
        }
        {
            float most = memory_view_most(memory.cut);
            if (most > 0 && far > most) far = most;
            io->memory_view = most > 0 ? (int32_t)most : 0;
        }
        { /* the graphics quality (mesh.c): meshed again when the faces change with it */
            int q = io->graphics_quality < GRAPHICS_LIGHT ? GRAPHICS_LIGHT : io->graphics_quality >= GRAPHICS_LEVELS ? GRAPHICS_FINE : io->graphics_quality;
            if ((q >= GRAPHICS_MEDIUM) != (mesh_quality >= GRAPHICS_MEDIUM)) {
                for (int i = 0; i < CHUNKS; i++)
                    for (int j = 0; j < CHUNKS; j++) slot_for(this_dim, i, j)->dirty = 2;
            }
            if (q != mesh_quality) printf("blocks: graphics quality %d\n", q);
            mesh_quality = q;
#ifdef __ANDROID__ /* the society's bodies at once (society.c): fewer on a phone, by the quality */
            soc_bodies_most = q >= GRAPHICS_FINE ? 24 : q >= GRAPHICS_MEDIUM ? 16 : 8;
#endif
        }
        { /* the texture pack (texpacks.c), at the size the graphics quality allows: the world's, alone or
           * hosting; joined, the host's (net.c), sent already that wide and shown as it comes */
            if (join) {
                static unsigned table_turn, mods_turn;
                int size = texture_size_for(texture_table.count ? texture_table.resolution : TEX, mesh_quality);
                static unsigned sound_turn;
                if (net_mods.sound_turn != sound_turn) { /* the host's mods' sounds have all come: the sounds again */
                    sound_turn = net_mods.sound_turn;
                    audio_media_again();
                }
                if (net_mods.turn != mods_turn) { /* the host's mods (mods_net.c): their pictures under any pack */
                    mods_turn = net_mods.turn;
                    mods_show();
                    memcpy(texture_px[LAYERS], mod_pixels, sizeof mod_pixels[0] * (size_t)mod_layers);
                    table_turn = net_pack.turn - 1;
                }
                if (net_pack.turn != table_turn || size != texture_shown_size) {
                    table_turn = net_pack.turn;
                    textures_show(size);
                    texture_pack_shown = texture_table.count ? -1 : 0;
                }
            } else {
                int k = io->texture_pack < 0 || io->texture_pack > texture_pack_count ? 0 : io->texture_pack;
                int size = texture_size_for(k == texture_pack_shown && k ? texture_table.resolution : k ? texture_packs[k - 1].resolution : TEX, mesh_quality);
                if (k != texture_pack_shown || size != texture_shown_size) {
                    texture_pack_show(k, mesh_quality);
                    texture_pack_keep(k); /* the world remembers it */
                }
            }
        }
        int volume = io->volume_percent;
        int silent = (io->sound_flags & SOUND_MUTE_AWAY) && platform && platform->input && platform->input->window_away;
        audio.volume = silent ? 0 : (volume < 0 ? 0 : volume > 100 ? 100 : volume) / 100.0f;
        for (int k = 0; k < SOUND_KINDS; k++) audio.kind_volume[k] = (100 - (io->sound_down[k] > 100 ? 100 : io->sound_down[k])) / 100.0f;
        int fps_setting = io->fps_setting;
        fps_limit = fps_setting == 0 ? launch_fps_limit : fps_setting < 0 ? 0 : fps_setting < 15 ? 15 : fps_setting;
        target_fps = fps_limit > 0 ? fps_limit : 60;
        const float real_dt = dt; /* with others in the game, the host's pause does not stop the world */
        if (paused) {
            fps_limit = 30; /* the world stands still: save the battery */
            dt = 0;
        }

        if (test_spin) io->look_yaw += test_spin; /* measuring: the view turning, as a player looking round */
        if (test_there && frames == test_there) enter_other_side(me, 1);
        if (test_back && frames == test_back) leave_other_side(me, 0, game.spawn_x, game.spawn_y, game.spawn_z);
        if (test_light && frames >= test_light) {
            int was = act_in(me->dim), hx, hg, hz;
            if (haven_in_place(&hx, &hg, &hz)) {
                static const float views[3][5] = {{0.5f, 13.5f, 4.0f, 0.0f, -0.2f}, /* x, z from the rift, feet over the floor, yaw, pitch */
                                                  {0.5f, 3.2f, 1.0f, 0.0f, 0.05f},
                                                  {-2.2f, 0.5f, 1.0f, -1.25f, -0.3f}};
                const float* v = views[test_light_view % 3];
                me->body.x = hx + v[0];
                me->body.z = hz + v[1];
                me->body.y = hg + v[2];
                me->base_yaw = io->look_yaw + me->rate_yaw - v[3];
                me->base_pitch = io->look_pitch - 0.25f + me->rate_pitch - v[4];
                me->body.vy = 0;
                if (frames == test_light) printf("blocks: looking at the Light (%d %d %d), view %d\n", hx, hg, hz, test_light_view);
            }
            act_in(was);
        }
        /* What the player wrote or marked for the others goes out; what was said grows old. */
        if (platform->input && platform->input->said_new) {
            chat_send(platform->input->said_kind, platform->input->said);
            platform->input->said_new = 0;
        } else if (platform->take_said) { /* the app's own screens */
            int kind = 0;
            char text[121];
            if (platform->take_said(&kind, text, (int)sizeof text)) chat_send(kind, text);
        }
        chat_tick(real_dt);
        /* What the player said aloud, for the survivors' ear (voice.c): only
         * playing alone, since a voice never crosses the network. Described
         * here, a little each frame, and let go of. */
        static int voice_told = -1; /* the words of whoever spoke last, for the app's recognizer */
        if (platform->voice_view && me && me->heard_count != voice_told) {
            uint8_t known[MAX_PALETTE];
            voice_told = me->heard_count;
            platform->voice_view(known, voice_known_view(me->heard.index, known, MAX_PALETTE));
        }
        if (platform->take_heard) {
            static int16_t heard[VOICE_HEARD_MOST];
            int rate = 0, tag = 0, n = platform->take_heard(heard, VOICE_HEARD_MOST, &rate, &tag);
            if (n > 0) voice_ear_start(heard, n, rate, tag, join || host_port); /* together: only its tune, for the players */
        }
        if (platform->take_spoken) { /* its words, for the tune that goes with them to the other players */
            static char spoken[VOICE_SAID_TEXT];
            static int times[2 * VOICE_TONE_WORDS];
            int tag = 0, pairs = 0;
            if (platform->take_spoken(&tag, spoken, (int)sizeof spoken, times, VOICE_TONE_WORDS, &pairs))
                voice_spoken_put(tag, spoken, times, pairs);
        }
        voice_ear_work(VOICE_EAR_WINDOWS); /* a second of it a frame, not all in one */
        static char my_voice; /* the profile's voice, as audio.c reads it */
        if (!my_voice) {
            const char* v = getenv("WARDLIGHT_VOICE");
            my_voice = v && v[0] == 'm' ? 'm' : 'f';
        }
        voice_said_step(my_voice);
        if (!join && !host_port && platform->voice_echo && platform->voice_echo()) { /* alone, heard back as another player would hear it */
            VoiceSaid echo;
            if (voice_said_take(&echo)) voice_player_heard(&echo, 0);
        }
        { /* played together: to the others, as words and their tune (net.c) */
            VoiceSaid aloud;
            if ((client.open || (host.open && host.local)) && voice_said_take(&aloud)) net_voice_say(&aloud);
        }
        if (platform->player_said) { /* other players' says, for the app to say aloud */
            uint8_t said[VOICE_PLAYER_BYTES];
            while (voice_player_take(said)) platform->player_said(said, (int)sizeof said);
        }

        /* ---- The rules: one step of the game (step.c) ---- */
        phase_at = now_ms();
        int measuring = bench && frames >= bench_warmup;
        if (!join && !host_port) lab_test_step(getenv("WARDLIGHT_TEST_LAB"), frames);
        if (!join && getenv("WARDLIGHT_TEST_LAB_MIST") && frames == atoi(getenv("WARDLIGHT_TEST_LAB_MIST")) && in_lab) {
            /* testing the drawing: in a room thick with mist, unlit, looking at a door whose other side has power */
            for (int d = 0, done = 0; d < LAB_DOORS && !done; d++) {
                int a, b;
                lab_door_rooms(d, &a, &b);
                if (!((lab.doors >> d) & 1)) continue;
                for (int side = 0; side < 2 && !done; side++) {
                    int mine = side ? b : a, other = side ? a : b;
                    if (!((lab.mist >> mine) & 1) || lab_wing(other) < 0 || lab_wing(other) == lab_wing(mine)) continue;
                    lab_power(lab_wing(other));
                    int x0, z0, dx, dz;
                    lab_room_origin(mine, &x0, &z0);
                    lab_door_spot(d, &dx, &dz);
                    me->body.x = x0 + LAB_SIDE / 2.0f;
                    me->body.z = z0 + LAB_SIDE / 2.0f;
                    me->body.y = LAB_FEET;
                    me->lab_mist = 1;
                    me->base_yaw = io->look_yaw + me->rate_yaw - atan2f(dx + 0.5f - me->body.x, -(dz + 0.5f - me->body.z));
                    printf("blocks: in mist room %d, facing door %d (wing %d powered)\n", mine, d, lab_wing(other));
                    done = 1;
                }
            }
        }
        if (!join && !host_port) ante_test_step(getenv("WARDLIGHT_TEST_ANTE"), frames);
        if (host_port) { /* everybody's step, between what they asked for and what they are sent */
            net_host_receive(&game);
            game_step_all(&game, net_host_players() ? real_dt : dt);
            me = host.local;
            net_host_send(&game);
            idle_saved = 0; /* it goes on: the next standing still saves again */
        } else if (!join) game_step(&game, io, dt);
        else {
            client.view = (int)far; /* the host sends the chunks as near as this screen shows */
            if (!net_client_step(io, real_dt)) break; /* the host is gone: back to the menu */
        }
        /* What is shown and heard from here on is the place this machine's
         * player is in (a client holds only that one, as its world). */
        if (!join) game_for(&game, me);
        group_show(io);
        net_packs_choose(io);
        packs_show(io);
        portal_show();
        build_show();
        portal_colours_show();
        shown_dim = here_i;
        if (shown_dim != seen_dim || this_dim->born != seen_born) { /* another place than last frame: all of it is meshed */
            seen_dim = shown_dim;
            seen_born = this_dim->born;
            printf("blocks: in dimension %d now (%dx%d chunks); the blocks of every place in memory take %zu KB\n", shown_dim, CHUNKS, CHUNKS,
                   dims_bytes() / 1024);
            for (int i = 0; i < CHUNKS; i++)
                for (int j = 0; j < CHUNKS; j++) slot_for(this_dim, i, j)->dirty = 2;
            meshes_forget();
            place_new = 1;
        }

        /* The sky and the fog, from where the player is now. */
        Sky sk = me->sk;
        brighten(&sk, io->brightness_percent);
        float sky[3] = {sk.sky[0], sk.sky[1], sk.sky[2]};
        /* The mist near unlit beacons: a thicker, closer fog in a dim violet. */
        float mist = me->mist, fog_end = far;
        if (mist > 0) {
            float bright = (sk.ambient[0] + sk.ambient[1] + sk.ambient[2]) / 3;
            static const float haze[3] = {0.56f, 0.50f, 0.68f};
            for (int k = 0; k < 3; k++) sky[k] = mixf(sky[k], haze[k] * (0.2f + 0.8f * bright), mist * 0.85f);
        }
        /* The rules' mist: how far it lets one see, closer with the player's own "Névoa mais densa"
         * (Avançado), never further (step.c). */
        fog_end = mist_reach(me, far, io->mist_more);
        static const float thicker[3] = {1.0f, 1.6f, 2.3f};
        int mist_more = io->mist_more < 0 ? 0 : io->mist_more > 2 ? 2 : io->mist_more;
        if (mist_more && mesh_quality == GRAPHICS_MEDIUM) {
            /* The medium graphics' thicker mist has a stronger colour too (the author, 22/11): the fog and the sky
             * behind it take a pale violet veil, white by day, as the finest graphics' air has; nothing more to draw. */
            static const float veil[3] = {0.56f, 0.52f, 0.66f}, strength[3] = {0.0f, 0.35f, 0.6f};
            float lit_by = (sk.ambient[0] + sk.ambient[1] + sk.ambient[2]) / 3, dark = fminf(1, fmaxf(0, 1.15f - lit_by));
            for (int k = 0; k < 3; k++)
                sky[k] = mixf(sky[k], mixf(veil[k], 0.86f, 1 - dark) * (0.18f + 0.82f * lit_by), strength[mist_more]);
        }
        update_particles(dt);
        /* Campfires near the player smoke and spark. */
        fire_clock += dt;
        if ((smoke_wait -= dt) <= 0) {
            smoke_wait = 0.25f;
            int pci = (int)me->body.x / CHUNK, pcj = (int)me->body.z / CHUNK, smoking = 0;
            float nearest = 1e9f;
            for (int i = pci - 1; i <= pci + 1; i++)
                for (int j = pcj - 1; j <= pcj + 1; j++) {
                    if (i < 0 || j < 0 || i >= CHUNKS || j >= CHUNKS || !chunk_meshed(chunk_slot(i, j), i, j)) continue;
                    const Chunk* ch = chunk_slot(i, j);
                    for (int f = 0; f < ch->fire_count && smoking < 6; f++, smoking++) {
                        const int16_t* fp = ch->fires[f];
                        float fdx = fp[0] + 0.5f - me->body.x, fdy = fp[1] + 0.5f - me->body.y, fdz = fp[2] + 0.5f - me->body.z;
                        nearest = fminf(nearest, sqrtf(fdx * fdx + fdy * fdy + fdz * fdz));
                        uint32_t tick = (uint32_t)frames * 7u + (uint32_t)f;
                        spawn_smoke(fp[0] + 0.5f, fp[1] + 0.7f, fp[2] + 0.5f, 0, tick);
                        if (rand01(fp[0], (int)tick, fp[2]) < 0.3f) spawn_smoke(fp[0] + 0.5f, fp[1] + 0.3f, fp[2] + 0.5f, 1, tick);
                    }
                }
            /* The crackle: full beside a fire, gone 12 blocks away. */
            float near = fmaxf(0, 1 - nearest / 12);
            audio.loops[LOOP_CAMPFIRE].target = near * near * 0.8f;
            set_loops(&me->body, game.is_night, me->sheltered, me->stations, 0.25f);
        }
        /* Where the screen looks from: the player's eyes, or in the build mode
         * its free camera (build.c), with what is outside its zone not shown. */
        Player eye_body = me->body;
        BuildZone zone = {0};
        if (me->build) {
            eye_body = (Player){me->cam[0], me->cam[1] - EYE_HEIGHT, me->cam[2], 0, me->cam_yaw, me->cam_pitch, 0};
            zone = build_zone_of(me);
        }
#define OUT_OF_ZONE(px, pz) (me->build && !build_zone_holds(&zone, (px), (pz), 0))
        /* The chunks near enough to show are meshed, as far as the fog and
         * one chunk more, so that one is ready before it comes out of the
         * fog; a place new on the screen has the ones under the player at
         * once and the others, the nearest first, over the next frames. */
        {
            double mesh_at = now_ms();
            frame_parts[0] = mesh_at - phase_at;
            if (measuring) bench_rules += mesh_at - phase_at;
            int meshed = mesh_near(eye_body.x, eye_body.z, far + CHUNK, 0); /* a new place: under the feet at once, the rest over frames */
            phase_at = now_ms();
            frame_parts[1] = phase_at - mesh_at;
            if (place_new == 1) { /* how long a new place's first frame took to mesh (the test record, and test.sh) */
                printf("blocks: the new place's first frame meshed %d chunks in %.0f ms\n", meshed, phase_at - mesh_at);
                place_new = 2, place_frames = 0, place_chunks = meshed, place_since = mesh_at;
            } else if (place_new == 2) { /* and how many frames until all it shows was there */
                place_frames++;
                place_chunks += meshed;
                if (!meshed) {
                    printf("blocks: the new place was all meshed in %d frames more (%d chunks, %.0f ms)\n", place_frames, place_chunks,
                           mesh_at - place_since);
                    place_new = 0;
                }
            }
            if (measuring) bench_mesh += phase_at - mesh_at;
        }
        /* The camera looks where the look input says now, read again after
         * the step and the meshing (the finger may have moved meanwhile):
         * it follows the finger every frame, not a frame late (look_now,
         * step.c). The benchmark turns on its own. */
        float look_seen = io->look_yaw, look_pitch_seen = io->look_pitch, look_yaw_target = eye_body.yaw;
        if (!game.bench) {
            static LookFollow follow; /* touches that come in bursts, spread over the frames between (look_follow) */
            float target_pitch;
            look_now(me, look_seen, look_pitch_seen, &look_yaw_target, &target_pitch);
            look_follow(&follow, look_yaw_target, target_pitch, dt, &eye_body.yaw, &eye_body.pitch);
        }
        /* The camera against the finger: it turns by what the look input
         * turned, unless something else moved it (a jump back is a slip). */
        {
            float look = look_seen + io->look_rate_yaw * dt, yaw = look_yaw_target; /* what the input asked; the screen follows it (look_follow) */
            if (rec_seen && !me->build) {
                float in = look - rec_last_look, out = remainderf(yaw - rec_last_yaw, 6.2831853f);
                if (fabsf(in) > 1e-4f) rec_moves++;
                if (fabsf(remainderf(out - in, 6.2831853f)) > 0.03f) rec_slips++;
            }
            rec_seen = !me->build;
            rec_last_look = look_seen, rec_last_yaw = yaw;
            float deg = remainderf(yaw, 6.2831853f) * 57.29578f;
            io->rec_yaw = (int16_t)(deg < 0 ? deg + 360.0f : deg);
            io->rec_pitch = (int16_t)(-eye_body.pitch * 57.29578f);
            io->rec_screen = (uint8_t)(platform && platform->game_screens && screen != SCR_NONE ? screen : io->paused ? 100 : 0);
        }
        gl_draws = 0;

        /* ---- Draw ---- */
        /* The 3D resolution setting caps the scale; dynamic resolution stays below it. */
        int cap_percent = io->scale_percent_max;
        float cap = cap_percent >= 50 && cap_percent < 100 ? cap_percent / 100.0f : 1.0f;
        if (cap < 1.0f && !scene_fbo && !create_target(w, h, &scene_fbo)) scene_fbo = 0;
        float draw_scale = dynamic ? fminf(scale, cap) : cap;
        int scaled = scene_fbo && draw_scale < 0.999f;
        int sw = scaled ? ((int)(w * draw_scale) & ~1) : w, sh = scaled ? ((int)(h * draw_scale) & ~1) : h;
        /* The finest graphics: the world goes into a picture of its own, with
         * its depth, for the air to be laid over it (air.c). */
        int fine = mesh_quality == GRAPHICS_FINE && !me->build && air_make(&air, w, h, io->air_sharp == 1); /* the build mode draws without the air */
        if (mesh_quality != GRAPHICS_FINE) air_free(&air); /* its pictures go when another level is chosen */
        AirLook air_now;
        memset(&air_now, 0, sizeof air_now);
        if (fine) {
            air_look(&air, eye_body.x, eye_body.y + EYE_HEIGHT, eye_body.z, frame_start);
            air_eyes(&air, eye_body.x, eye_body.z);
            float day = fmaxf(sk.ambient[0], fmaxf(sk.ambient[1], sk.ambient[2])), mist = io->mist_percent / 100.0f;
            mist = mist < 0 ? 0 : mist > 1 ? 1 : mist;
            float dark = fminf(1, fmaxf(0, 1.15f - day)), haze = (0.3f + 0.7f * mist) * dark;
            /* The mist with a body: thin by day, thicker at night, thick in the rules' mist and on the other side,
             * lying low, higher where the player stands in mist; lit by the sky, as the fog is. The lights glow
             * in it more in the mist and at night. */
            /* Its colour: a pale violet veil over the sky's, a little lighter than the night, so that it shows in the dark. */
            static const float veil[3] = {0.56f, 0.52f, 0.66f};
            float lit_by = (sk.ambient[0] + sk.ambient[1] + sk.ambient[2]) / 3;
            for (int k = 0; k < 3; k++)
                air_now.tint[k] = mixf(sky[k], mixf(veil[k], 0.86f, 1 - dark) * (0.18f + 0.82f * lit_by), 0.3f + 0.35f * mist) + 0.05f * dark * veil[k];
            air_now.thin = (away ? 0.014f : 0.007f) + 0.03f * dark;
            air_now.mist = away ? 0.04f : 0.11f; /* the other side is all mist: thinner, for what is near to show through */
            air_now.high = 3 + 6 * mist;
            int light_glow = io->light_glow == 0 ? 100 : io->light_glow < 50 ? 50 : io->light_glow > 200 ? 200 : io->light_glow; /* "Brilho das luzes" */
            air_now.haze = (haze > 1 ? 1 : haze) * (glow_percent < 0 ? 0 : glow_percent > 200 ? 200 : glow_percent) / 100.0f * light_glow / 100.0f;
            air_now.thin *= thicker[mist_more];
            air_now.mist *= thicker[mist_more];
            air_now.range = fminf(fog_end, 48.0f);
            air_now.time = fire_clock;
            const char* parts = getenv("WARDLIGHT_AIR_PARTS"); /* measuring each effect: "lights", "mist" or "none" */
            if (parts && strcmp(parts, "mist")) air_now.thin = air_now.mist = 0;
            if (parts && strcmp(parts, "lights")) air_now.haze = 0;
            if (!air_shows(&air, &air_now) && !(parts && !strcmp(parts, "none"))) {
                fine = 0;
                air.fresh = 0; /* the next air starts again, with nothing of this one's */
            }
            fine ? air.shown++ : air.skipped++;
        }
        p_glClearColor(sky[0], sky[1], sky[2], 1.0f);
        if (!fine) {
            p_glBindFramebuffer(GL_FRAMEBUFFER, scaled ? scene_fbo : fbo);
            p_glViewport(0, 0, sw, sh);
            p_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        }
        float vp[16];
        view_projection(vp, &eye_body, (float)w / h, far, io->fov_degrees);
        if (fine) {
            air_before(&air, sw, sh, &eye_body, vp, io->fov_degrees, far, &air_now, hud_vao); /* binds the world's picture */
            p_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        }
        if (sk.sun_color[3] > 0.01f || sk.moon_color[3] > 0.01f) { /* behind everything */
            p_glEnable(GL_BLEND);
            p_glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            p_glUseProgram(sky_program);
            p_glUniformMatrix4fv(us_view_proj, 1, GL_FALSE, vp);
            p_glUniform3f(us_sun_dir, sk.sun_dir[0], sk.sun_dir[1], sk.sun_dir[2]);
            p_glUniform4f(us_sun_color, sk.sun_color[0], sk.sun_color[1], sk.sun_color[2], sk.sun_color[3]);
            p_glUniform4f(us_moon_color, sk.moon_color[0], sk.moon_color[1], sk.moon_color[2], sk.moon_color[3]);
            p_glBindVertexArray(hud_vao);
            p_glDrawArrays(GL_TRIANGLES, 0, 12);
            p_glDisable(GL_BLEND);
        }
        p_glEnable(GL_DEPTH_TEST);
        p_glEnable(GL_CULL_FACE);
        {
            int k = me->build != 0; /* the build mode's program, cut at its zone */
            world_program = world_programs[k];
            u_view_proj = uw_view_proj[k], u_origin = uw_origin[k], u_eye = uw_eye[k], u_fog_color = uw_fog_color[k];
            u_fog_end = uw_fog_end[k], u_ambient = uw_ambient[k], u_alpha = uw_alpha[k], u_glow_through = uw_glow_through[k];
        }
        p_glUseProgram(world_program);
        if (me->build) {
            int round = zone.kind == ZONE_ROUND;
            p_glUniform4f(u_zone, round ? zone.cx : zone.x0, round ? zone.cz : zone.z0, round ? zone.r : zone.x1, round ? 0 : zone.z1);
            p_glUniform1i(u_zone_round, round);
            p_glUniform3f(u_zone_body, me->body.x, me->body.y + 0.9f, me->body.z);
        }
        p_glUniformMatrix4fv(u_view_proj, 1, GL_FALSE, vp);
        p_glUniform3f(u_ambient, sk.ambient[0], sk.ambient[1], sk.ambient[2]);
        p_glUniform3f(u_eye, eye_body.x, eye_body.y + EYE_HEIGHT, eye_body.z);
        p_glUniform3f(u_fog_color, sky[0], sky[1], sky[2]);
        p_glUniform1f(u_fog_end, fog_end);
        p_glUniform1f(u_glow_through, in_lab ? 0.65f : 0.0f); /* the lights over a laboratory's doors show through its mist, to go by */

        /* The benchmark times the terrain apart: the GPU finishes what came
         * before, then the chunks are chosen and drawn and it finishes them. */
        double terrain_at = bench ? (p_glFinish(), now_ms()) : 0;
        /* Skip chunks beyond the fog or out of the camera's view (above,
         * below and to the sides as well as behind). */
        float fx = cosf(eye_body.pitch) * sinf(eye_body.yaw), fz = -cosf(eye_body.pitch) * cosf(eye_body.yaw);
        float flen = sqrtf(fx * fx + fz * fz);
        if (flen > 1e-4f) { fx /= flen; fz /= flen; }
        float planes[6][4];
        view_planes(vp, planes);
        int visible[MAX_CHUNKS * MAX_CHUNKS], visible_count = 0, triangles = 0, floors_drawn = 0;
        FloorMask visible_floors[MAX_CHUNKS * MAX_CHUNKS]; /* of each chunk in visible, the floors that can show (bit 0 the lowest) */
        static FloorMask in_sight[MAX_CHUNKS][MAX_CHUNKS];
        if (cull >= 3) floors_in_sight(eye_body.x, eye_body.y + EYE_HEIGHT, eye_body.z, planes, far, in_sight);
        FOR_WINDOW(i, j) { /* the window mesh_near centred on the eye */
                const Chunk* wch = chunk_slot(i, j);
                float ccx = i * CHUNK + CHUNK / 2.0f - eye_body.x, ccz = j * CHUNK + CHUNK / 2.0f - eye_body.z;
                float d = sqrtf(ccx * ccx + ccz * ccz);
                const float radius = CHUNK * 0.71f;
                if (d - radius > far) continue;
                if (me->build) { /* the build mode: none wholly outside its zone */
                    float tx = zone.cx, tz = zone.cz; /* the chunk's nearest point to a round zone's middle */
                    float nx = tx < i * CHUNK ? i * CHUNK : tx > i * CHUNK + CHUNK ? i * CHUNK + CHUNK : tx;
                    float nz = tz < j * CHUNK ? j * CHUNK : tz > j * CHUNK + CHUNK ? j * CHUNK + CHUNK : tz;
                    if (zone.kind == ZONE_BOX ? (i * CHUNK >= zone.x1 || i * CHUNK + CHUNK <= zone.x0 || j * CHUNK >= zone.z1 || j * CHUNK + CHUNK <= zone.z0)
                                              : !build_zone_holds(&zone, nx, nz, 0))
                        continue;
                }
                if (!cull && d > radius * 1.5f && (ccx * fx + ccz * fz) < -radius) continue;
                FloorMask floors = 0;
                float lo[3] = {(float)(i * CHUNK), 0, (float)(j * CHUNK)}, hi[3] = {lo[0] + CHUNK, (float)WY, lo[2] + CHUNK};
                if (cull == 1) floors = box_in_view(planes, lo, hi) ? ~(FloorMask)0 >> (64 - mesh_floors) : 0;
                else
                    for (int fl = 0; fl < mesh_floors; fl++) {
                        if (!wch->floor_quads[0][fl] && !wch->floor_quads[1][fl] && chunk_meshed(wch, i, j)) continue; /* nothing in it: no box to test */
                        lo[1] = (float)(fl * FLOOR);
                        hi[1] = lo[1] + FLOOR;
                        if (cull <= 0 || box_in_view(planes, lo, hi)) floors |= (FloorMask)1 << fl;
                    }
                if (wch->meshed && !chunk_meshed(wch, i, j)) floors = 0; /* its slot holds another chunk's mesh */
                if (cull >= 3) floors &= in_sight[i % MESH_WINDOW][j % MESH_WINDOW];
                if (cull_map == frames) /* measuring: the floors drawn of each chunk, a map seen from above */
                    printf("cull map %d %d %d %d %d\n", i, j, __builtin_popcountll(floors), (int)eye_body.x / CHUNK, (int)eye_body.z / CHUNK);
                if (!floors) continue;
                floors_drawn += __builtin_popcountll(floors);
                visible_floors[visible_count] = floors;
                visible[visible_count++] = i * CHUNKS + j;
            }
        for (int k = 0; k < visible_count; k++) {
            Chunk* ch = chunk_slot(visible[k] / CHUNKS, visible[k] % CHUNKS);
            if (!ch->quads) continue;
            p_glBindVertexArray(ch->vao);
            p_glUniform3f(u_origin, (float)(visible[k] / CHUNKS * CHUNK), 0, (float)(visible[k] % CHUNKS * CHUNK));
            triangles += draw_floors(ch, 0, visible_floors[k]) * 2;
        }
        if (piece_vertices) { /* the pieces made by steps: one draw call */
            p_glUseProgram(piece_program);
            p_glUniformMatrix4fv(upc_view_proj, 1, GL_FALSE, vp);
            p_glUniform3f(upc_eye, eye_body.x, eye_body.y + EYE_HEIGHT, eye_body.z);
            p_glUniform3f(upc_ambient, sk.ambient[0], sk.ambient[1], sk.ambient[2]);
            p_glUniform3f(upc_fog_color, sky[0], sky[1], sky[2]);
            p_glUniform1f(upc_fog_end, fog_end);
            p_glBindVertexArray(piece_vao);
            p_glEnable(GL_CULL_FACE);
            p_glDrawArrays(GL_TRIANGLES, 0, piece_vertices);
            triangles += piece_vertices / 3;
            p_glUseProgram(world_program);
        }
        if (bench) {
            p_glFinish();
            if (measuring) bench_terrain += now_ms() - terrain_at;
        }
        /* Creatures and particles: the boxes are listed once, then drawn
         * with one instanced draw call, or one draw call each (the load of
         * many separate objects, for the benchmark). */
        int creatures_drawn = 0, n = 0, coletor_count = 0;
        for (int q = 0; q < bench_coletors; q++) { /* measuring: a pack in front of the camera */
            Creature* c = &night[q];
            float a = eye_body.yaw + (q - (bench_coletors - 1) / 2.0f) * 0.25f, r = 7 + 2 * (q % 3);
            memset(c, 0, sizeof *c);
            c->alive = 1, c->kind = KIND_NIGHT;
            c->x = eye_body.x + sinf(a) * r, c->z = eye_body.z - cosf(a) * r;
            int cx = (int)c->x, cz = (int)c->z;
            c->y = cx >= 0 && cz >= 0 && cx < WX && cz < WZ ? (float)column_top(world_column(cx / CHUNK, cz / CHUNK), cx % CHUNK, cz % CHUNK) + 1 : eye_body.y;
            c->yaw = a + 3.14159f, c->speed = q < 2 ? 5.4f : 0, c->phase = frames * 0.3f + q;
        }
        for (int pass = 0; pass < 2; pass++) {
            int count = pass ? MAX_NIGHT : creature_count;
            for (int i = 0; i < count; i++) {
                const Creature* c = pass ? &night[i] : &creatures[i];
                if (!c->alive || OUT_OF_ZONE(c->x, c->z)) continue;
                float dx = c->x - eye_body.x, dz = c->z - eye_body.z, d = sqrtf(dx * dx + dz * dz);
                if (d > far || (d > 4 && dx * fx + dz * fz < -2)) continue;
                float bob = c->on_ground ? fabsf(sinf(c->phase)) * 0.06f : 0;
                float sy = sinf(c->yaw), cy = cosf(c->yaw);
                if (!pass && c->animal == ANIMAL_HEN) { /* small and white, a red comb on its head */
                    float body[INSTANCE_FLOATS] = {c->x, c->y + 0.2f + bob, c->z, 0.16f, 0.15f, 0.2f, c->yaw,
                                                   hen_color[0], hen_color[1], hen_color[2]};
                    float head[INSTANCE_FLOATS] = {c->x + sy * 0.2f, c->y + 0.42f + bob, c->z - cy * 0.2f, 0.09f, 0.1f, 0.09f, c->yaw,
                                                   hen_color[0], hen_color[1], hen_color[2]};
                    float comb[INSTANCE_FLOATS] = {c->x + sy * 0.2f, c->y + 0.54f + bob, c->z - cy * 0.2f, 0.03f, 0.04f, 0.06f, c->yaw,
                                                   comb_color[0], comb_color[1], comb_color[2]};
                    memcpy(instances[n++], body, sizeof body);
                    memcpy(instances[n++], head, sizeof head);
                    memcpy(instances[n++], comb, sizeof comb);
                    triangles += 36;
                } else if (!pass) { /* a beast of its colour, or a sheep: woolly and wide, thinner shorn, its head dark */
                    int sheep = c->animal == ANIMAL_SHEEP, shorn = sheep && c->grows > 0;
                    const float* col = sheep ? (shorn ? shorn_color : wool_color) : creature_colors[c->color];
                    float wide = sheep && !shorn ? 0.4f : 0.32f, tall = sheep && !shorn ? 0.3f : 0.26f, dark = sheep ? 0.45f : 0.8f;
                    float body[INSTANCE_FLOATS] = {c->x, c->y + 0.38f + bob, c->z, wide, tall, 0.42f, c->yaw, col[0], col[1], col[2]};
                    float head[INSTANCE_FLOATS] = {c->x + sy * 0.45f, c->y + 0.62f + bob, c->z - cy * 0.45f,
                                                   0.2f, 0.2f, 0.2f, c->yaw, col[0] * dark, col[1] * dark, col[2] * dark};
                    memcpy(instances[n++], body, sizeof body);
                    memcpy(instances[n++], head, sizeof head);
                    triangles += 24;
                } else {
                    /* A Coletor (boxes.c): its body drawn below with the others, and two eyes that glow through the fog. */
                    float stride = c->stun > 0 ? 0 : fminf(1.0f, fabsf(c->speed) / 4.0f);
                    float* at = coletors[coletor_count++];
                    float hidden = c->hidden < 0 ? 0 : c->hidden > 1 ? 1 : c->hidden, glow = 1 - hidden; /* the mist hides it, eyes and all */
                    at[0] = c->x, at[1] = c->y + bob * 0.5f, at[2] = c->z, at[3] = c->yaw, at[4] = c->phase, at[5] = stride, at[6] = hidden;
                    for (int e = -1; e <= 1 && glow > 0.1f; e += 2) { /* the head's front, 1.15 ahead of the middle and 1.3 up */
                        float ex = 0.07f * e, ez = -1.16f;
                        float eye[INSTANCE_FLOATS] = {c->x + cy * ex - sy * ez, c->y + 1.3f + bob * 0.5f, c->z + sy * ex + cy * ez,
                                                      0.04f, 0.035f, 0.02f, c->yaw, 4.85f * glow, 5.0f * glow, 4.55f * glow};
                        memcpy(instances[n++], eye, sizeof eye);
                    }
                    triangles += COLETOR_TRIS + 24;
                }
                creatures_drawn++;
            }
        }
        /* The beacons past where the world is drawn: their silhouettes and lit lamp rooms (beacon_draw.c). */
        {
            static BeaconShape shapes[BEACONS];
            static int shapes_dim = -1;
            if (shapes_dim != me->dim || frames % 60 == 0) {
                if (shapes_dim != me->dim) memset(shapes, 0, sizeof shapes);
                for (int k = 0; k < BEACONS; k++) if (beacon_y[k] >= 0) beacon_shape(k, &shapes[k]);
                shapes_dim = me->dim;
            }
            const float e[3] = {eye_body.x, eye_body.y + EYE_HEIGHT, eye_body.z};
            int before = n;
            n = beacons_far(instances, n, e, far, sky, shapes);
            triangles += (n - before) * 12;
        }
        /* The survivors: people of boxes, swinging their arms and legs.
         * Of the society's, no more than this machine's own number (a
         * host may send more than a phone draws). */
        for (int i = 0, folk = 0; i < survivor_count && in_world; i++) {
            const Survivor* s = &survivors[i];
            const Creature* c = &s->body;
            if (net_hidden.survivors[i] || OUT_OF_ZONE(c->x, c->z)) continue; /* joined: far from this player, the host does not say where */
            float dx = c->x - eye_body.x, dz = c->z - eye_body.z, d = sqrtf(dx * dx + dz * dz);
            if (d > far || (d > 4 && dx * fx + dz * fz < -2)) continue;
            if (s->person && ++folk > soc_bodies_most) continue;
            n = draw_person(instances, n, s, i);
            triangles += PERSON_BOXES * 12;
        }
        /* The markers players left: a small bright box turning where each stands, and
         * where on the frame its words go (the game's own screens write them). */
        mark_tag_count = 0;
        for (int i = 0; i < MAX_PLAYERS; i++) {
            if (!chat_marks[i].kind || seats[i].dim != me->dim) continue; /* a marker left in another place is not in this one */
            float tx = chat_marks[i].x, ty = chat_marks[i].y, tz = chat_marks[i].z;
            const float* tint = chat_marks[i].kind == SAY_DANGER ? (const float[3]){3.0f, 0.5f, 0.4f}
                              : chat_marks[i].kind == SAY_COME ? (const float[3]){0.6f, 2.4f, 3.0f} : (const float[3]){3.0f, 2.6f, 0.8f};
            float gem[INSTANCE_FLOATS] = {tx, ty + 0.05f * sinf(frames * 0.08f), tz, 0.09f, 0.09f, 0.09f, frames * 0.05f, tint[0], tint[1], tint[2]};
            memcpy(instances[n++], gem, sizeof gem);
            float cw = vp[3] * tx + vp[7] * (ty + 0.35f) + vp[11] * tz + vp[15];
            if (cw > 0.2f) {
                mark_tags[mark_tag_count].x = (vp[0] * tx + vp[4] * (ty + 0.35f) + vp[8] * tz + vp[12]) / cw * 0.5f + 0.5f;
                mark_tags[mark_tag_count].y = 0.5f - (vp[1] * tx + vp[5] * (ty + 0.35f) + vp[9] * tz + vp[13]) / cw * 0.5f;
                mark_tags[mark_tag_count++].seat = i;
            }
        }
        /* The other players of a game played together: people of boxes too,
         * each in colours of their own (from who they are). */
        player_tag_count = 0;
        for (int i = 0; i < MAX_PLAYERS; i++) {
            static float was_x[MAX_PLAYERS], was_z[MAX_PLAYERS], phase[MAX_PLAYERS];
            const Seat* other = &seats[i];
            int self = other == me && me->build; /* in the build mode the camera is away from the body: it shows */
            if ((!seat_shown_to(other, me) && !self) || net_hidden.seats[i] || OUT_OF_ZONE(other->body.x, other->body.z)) continue; /* others in the same place, near; never oneself */
            float dx = other->body.x - eye_body.x, dz = other->body.z - eye_body.z, d = sqrtf(dx * dx + dz * dz);
            float mx = other->body.x - was_x[i], mz = other->body.z - was_z[i], moved = sqrtf(mx * mx + mz * mz);
            was_x[i] = other->body.x;
            was_z[i] = other->body.z;
            if (moved > 0.001f && moved < 2) phase[i] += moved * 4.5f; /* a stride for every stretch walked */
            if (d > far || (d > 4 && dx * fx + dz * fz < -2)) continue;
            Survivor as = {0};
            as.who = SURVIVOR_DRAWN;
            as.beacon = (int)(other->id & 0xffff);
            as.body.x = other->body.x;
            as.body.y = other->body.y;
            as.body.z = other->body.z;
            as.body.yaw = other->body.yaw;
            as.body.speed = moved > 0.001f ? 1 : 0;
            as.body.phase = phase[i];
            n = draw_person(instances, n, &as, (int)(other->id >> 16 & 0xff));
            triangles += PERSON_BOXES * 12;
            /* Their name, over their head, while they are near and in front. */
            float tx = other->body.x, ty = other->body.y + 2.05f, tz = other->body.z;
            float cw = vp[3] * tx + vp[7] * ty + vp[11] * tz + vp[15];
            if (d < 32 && cw > 0.2f && other->name[0]) {
                float cx = (vp[0] * tx + vp[4] * ty + vp[8] * tz + vp[12]) / cw;
                float cyy = (vp[1] * tx + vp[5] * ty + vp[9] * tz + vp[13]) / cw;
                player_tags[player_tag_count].x = cx * 0.5f + 0.5f;
                player_tags[player_tag_count].y = 0.5f - cyy * 0.5f;
                player_tags[player_tag_count].grouped = same_group(me, other);
                memcpy(player_tags[player_tag_count].name, other->name, PLAYER_NAME);
                player_tags[player_tag_count++].name[PLAYER_NAME - 1] = 0;
            }
        }
        /* The bag left on fainting: a dark sack with a strap and a pale tag
         * that shows even at night. */
        if (bag_in_place(me)) {
            float bob = 0.03f * sinf(frames * 0.05f);
            float sack[INSTANCE_FLOATS] = {me->bag_x, me->bag_y + 0.22f, me->bag_z, 0.24f, 0.22f, 0.18f, 0.6f, 0.30f, 0.21f, 0.14f};
            float strap[INSTANCE_FLOATS] = {me->bag_x, me->bag_y + 0.46f, me->bag_z, 0.18f, 0.03f, 0.05f, 0.6f, 0.20f, 0.14f, 0.09f};
            float tag[INSTANCE_FLOATS] = {me->bag_x, me->bag_y + 0.72f + bob, me->bag_z, 0.05f, 0.05f, 0.05f, frames * 0.03f, 2.9f, 2.85f, 2.6f};
            memcpy(instances[n++], sack, sizeof sack);
            memcpy(instances[n++], strap, sizeof strap);
            memcpy(instances[n++], tag, sizeof tag);
            triangles += 36;
        }
        /* On the other side, the hideout: Caio, and the Noc who keeps him
         * company, standing still by the wall with its eyes half lit. */
        if (away && hide_here) {
            n = draw_person(instances, n, &caio_there, 0);
            float nx = hide_x + 1.5f, ny = hide_y, nz = hide_z - 1.5f, yaw = -2.4f, sy = sinf(yaw), cy = cosf(yaw);
            const float* col = night_color;
            float body[INSTANCE_FLOATS] = {nx, ny + 0.62f, nz, 0.3f, 0.62f, 0.24f, yaw, col[0], col[1], col[2]};
            float head[INSTANCE_FLOATS] = {nx + sy * 0.05f, ny + 1.48f, nz - cy * 0.05f, 0.26f, 0.24f, 0.26f, yaw,
                                           col[0] * 1.2f, col[1] * 1.2f, col[2] * 1.2f};
            memcpy(instances[n++], body, sizeof body);
            memcpy(instances[n++], head, sizeof head);
            for (int e = -1; e <= 1; e += 2) {
                float eye[INSTANCE_FLOATS] = {nx + sy * 0.3f + cy * 0.11f * e, ny + 1.52f, nz - cy * 0.3f + sy * 0.11f * e,
                                              0.075f, 0.03f, 0.03f, yaw, 2.55f, 2.65f, 2.35f};
                memcpy(instances[n++], eye, sizeof eye);
            }
            triangles += (PERSON_BOXES + 4) * 12;
        }
        /* Rifts beside unlit beacons: a dark tear with glowing edges, leaking mist. */
        static const float rift_glow[3] = {2.62f, 2.42f, 2.95f}, rift_core[3] = {0.04f, 0.02f, 0.07f};
        static float rift_timer;
        int rift_puff = !paused && (rift_timer -= dt) <= 0;
        if (rift_puff) rift_timer = 0.35f;
        for (int k = 0; k < BEACONS; k++) {
            if (beacon_y[k] < 0 || beacon_lit(k)) continue;
            float dx = rift_x[k] - eye_body.x, dz = rift_z[k] - eye_body.z;
            if (dx * dx + dz * dz > far * far) continue;
            float yaw = k * 1.3f, sy = sinf(yaw), cy = cosf(yaw), wob = 0.06f * sinf(frames * 0.07f + k);
            float core[INSTANCE_FLOATS] = {rift_x[k], rift_y[k] + 1.15f, rift_z[k], 0.32f + wob, 0.85f, 0.04f, yaw,
                                           rift_core[0], rift_core[1], rift_core[2]};
            memcpy(instances[n++], core, sizeof core);
            for (int e = -1; e <= 1; e += 2) {
                float edge[INSTANCE_FLOATS] = {rift_x[k] + cy * (0.34f + wob) * e, rift_y[k] + 1.15f, rift_z[k] + sy * (0.34f + wob) * e,
                                               0.035f, 0.8f, 0.05f, yaw, rift_glow[0], rift_glow[1], rift_glow[2]};
                memcpy(instances[n++], edge, sizeof edge);
            }
            triangles += 36;
            if (rift_puff && dx * dx + dz * dz < 40 * 40) {
                static const float haze[3] = {0.62f, 0.52f, 0.8f};
                spawn_puff(rift_x[k], rift_y[k] + 0.6f + rand01(frames, k, 3) * 1.2f, rift_z[k], haze, 1, (uint32_t)(frames + k));
            }
        }
        /* The portal: no frame, just a tall, jagged tear in the air, black
         * inside with pale cracks of light along its edges, stones it tore
         * loose drifting round it, and mist pouring out. */
        if (portal_here) {
            float dx = portal_x - eye_body.x, dz = portal_z - eye_body.z;
            if (dx * dx + dz * dz < far * far) {
                float yaw = portal_yaw, sy = sinf(yaw), cy = cosf(yaw), t = frames * 0.02f;
                static const float tear_jag[7] = {0.35f, -0.2f, 0.25f, 0.0f, 0.3f, -0.15f, 0.2f};
                for (int i = -3; i <= 3; i++) {
                    float h = 1.75f * (1 - fabsf((float)i) / 4.5f) + tear_jag[i + 3] * 0.4f;
                    float cx = portal_x + cy * i * 0.2f, cz = portal_z + sy * i * 0.2f;
                    float cyy = portal_y + 1.9f + tear_jag[(i + 5) % 7] * 0.3f;
                    float wob = 0.03f * sinf(t * 3 + i);
                    /* A pale edge behind (taller, thinner), the black inside in front. */
                    float edge[INSTANCE_FLOATS] = {cx, cyy, cz, 0.14f + wob, h + 0.08f, 0.03f, yaw, 2.78f, 2.74f, 2.86f};
                    float core[INSTANCE_FLOATS] = {cx, cyy, cz, 0.12f + wob, h, 0.05f, yaw, 0.02f, 0.015f, 0.03f};
                    memcpy(instances[n++], edge, sizeof edge);
                    memcpy(instances[n++], core, sizeof core);
                }
                for (int k = 0; k < 6; k++) {
                    float a = t * (0.4f + 0.07f * k) + k * 1.047f, r = 1.6f + 0.25f * (k % 3);
                    float stone[INSTANCE_FLOATS] = {portal_x + cosf(a) * r, portal_y + 0.7f + 0.45f * k + 0.2f * sinf(t + k),
                                                    portal_z + sinf(a) * r, 0.14f + 0.03f * (k % 2), 0.12f, 0.15f, a * 1.7f,
                                                    0.36f, 0.34f, 0.33f};
                    memcpy(instances[n++], stone, sizeof stone);
                }
                triangles += 20 * 12;
                if (rift_puff && dx * dx + dz * dz < 40 * 40) {
                    static const float haze[3] = {0.7f, 0.66f, 0.78f};
                    spawn_puff(portal_x, portal_y + 0.5f + rand01(frames, 7, 3) * 3.0f, portal_z, haze, 2, (uint32_t)frames + 11);
                }
            }
        }
        /* A lit beacon sends a beam of light up: the sanctuary can be seen from afar. */
        for (int k = 0; k < BEACONS; k++) {
            if (!beacon_lit(k)) continue;
            float dx = beacon_x[k] + 0.5f - eye_body.x, dz = beacon_z[k] + 0.5f - eye_body.z;
            if (dx * dx + dz * dz > far * far * 1.5f) continue;
            float beam[INSTANCE_FLOATS] = {beacon_x[k] + 0.5f, beacon_y[k] + 13.0f, beacon_z[k] + 0.5f, 0.14f, 12.0f, 0.14f,
                                           frames * 0.01f, 2.72f, 2.95f, 3.0f};
            memcpy(instances[n++], beam, sizeof beam);
            triangles += 12;
        }
        /* The Light (haven.c): in the middle of the station's hall the rift
         * floats upright, a crack of white light in a zigzag with a pale
         * edge, a hand's breadth off the floor, giving off motes of light. On
         * the other side it is the way back; in the world, where one comes out. */
        int hx, hg, hz;
        if (haven_in_place(&hx, &hg, &hz)) {
            float rx = hx + 0.5f, rz = hz + 0.5f, dx = rx - eye_body.x, dz = rz - eye_body.z;
            if (dx * dx + dz * dz < far * far) {
                float pulse = 0.12f * sinf(frames * 0.08f), t = frames * 0.02f, bob = 0.05f * sinf(t * 1.3f);
                static const float zig[HAVEN_RIFT_SEGMENTS] = {0.0f, -0.04f, 0.02f, -0.05f, 0.03f, 0.06f, -0.02f, 0.04f, -0.03f, 0.01f, -0.01f};
                for (int i = 0; i < HAVEN_RIFT_SEGMENTS; i++) {
                    float h = 0.1f, cy = hg + 1.5f + bob + h * (2 * i + 1);
                    float w = 0.012f + 0.03f * sinf(3.14159f * (i + 0.5f) / HAVEN_RIFT_SEGMENTS), wob = 0.006f * sinf(t * 3 + i);
                    float edge[INSTANCE_FLOATS] = {rx + zig[i], cy, rz, w + 0.02f + wob, h + 0.015f, 0.02f, 0.0f, 1.45f, 1.5f, 1.75f};
                    float core[INSTANCE_FLOATS] = {rx + zig[i], cy, rz, w + wob, h, 0.03f, 0.0f, 2.9f + pulse, 2.95f + pulse, 3.0f};
                    memcpy(instances[n++], edge, sizeof edge);
                    memcpy(instances[n++], core, sizeof core);
                }
                triangles += 2 * HAVEN_RIFT_SEGMENTS * 12;
                if (frames % 7 == 0 && dx * dx + dz * dz < 30 * 30) { /* motes of light drifting off it */
                    static const float mote[3] = {0.92f, 0.95f, 1.0f};
                    spawn_puff(rx + (rand01(frames, 3, 9) - 0.5f) * 0.3f, hg + 1.5f + rand01(frames, 5, 9) * 2.2f, rz, mote, 1, (uint32_t)frames + 23);
                }
            }
        }
        n = draw_lab(instances, n, frames, far, &triangles);
        /* Where the chosen block would go: thin edges around the cell, and on
         * a block with a front, a mark on the side it will turn to. */
        if (!paused) {
            int sel = io->selected, hit[3], before[3];
            int block = sel >= 0 && sel < PALETTE_SIZE ? palette[sel] : AIR;
            if (block != AIR && block < ITEM_BASE && (creative || me->inventory[block] > 0) && lab_builds() &&
                !me->build && raycast(&me->body, hit, before)) {
                int aimed = block_at(hit[0], hit[1], hit[2]);
                int there = block_at(before[0], before[1], before[2]);
                if (aimed != CHEST && aimed != BEACON_OFF && aimed != BEACON_ON && (there == AIR || there == WATER)) {
                    float x0 = (float)before[0], y0 = (float)before[1], z0 = (float)before[2], e = 0.012f;
                    static const float edge_col[3] = {2.8f, 2.8f, 2.75f}; /* above 1.5: lit by itself */
                    for (int a = 0; a < 3; a++) /* the axis the edge runs along */
                        for (int k = 0; k < 4; k++) {
                            float c[3], half[3] = {e, e, e};
                            int u = (a + 1) % 3, v = (a + 2) % 3;
                            c[a] = 0.5f;
                            c[u] = (k & 1) ? 1.0f : 0.0f;
                            c[v] = (k & 2) ? 1.0f : 0.0f;
                            half[a] = 0.5f + e;
                            float edge[INSTANCE_FLOATS] = {x0 + c[0], y0 + c[1], z0 + c[2], half[0], half[1], half[2], 0,
                                                           edge_col[0], edge_col[1], edge_col[2]};
                            memcpy(instances[n++], edge, sizeof edge);
                        }
                    triangles += 12 * 12;
                    if (has_front(block)) {
                        const int* fn = face_normal[face_toward(eye_body.yaw)];
                        float mark[INSTANCE_FLOATS] = {x0 + 0.5f + fn[0] * 0.51f, y0 + 0.5f, z0 + 0.5f + fn[2] * 0.51f,
                                                       fn[0] ? 0.01f : 0.12f, 0.12f, fn[2] ? 0.01f : 0.12f, 0,
                                                       2.95f, 2.6f, 2.2f};
                        memcpy(instances[n++], mark, sizeof mark);
                        triangles += 12;
                    }
                }
            }
        }
        /* Notes: a sheet of paper, or an Altamar recorder, a grey box whose
         * small lamp still glows. */
        for (int k = 0; k < NOTES; k++) {
            if (!note_here[k]) continue;
            float dx = note_x[k] - eye_body.x, dz = note_z[k] - eye_body.z;
            if (dx * dx + dz * dz > far * far) continue;
            if (note_kind[k] == NOTE_PAPER) {
                float paper[INSTANCE_FLOATS] = {note_x[k], note_y[k] + 0.012f, note_z[k], 0.2f, 0.012f, 0.27f, note_yaw[k],
                                                0.92f, 0.9f, 0.82f};
                memcpy(instances[n++], paper, sizeof paper);
                triangles += 12;
            } else {
                float body[INSTANCE_FLOATS] = {note_x[k], note_y[k] + 0.035f, note_z[k], 0.1f, 0.035f, 0.065f, note_yaw[k],
                                               0.34f, 0.35f, 0.37f};
                float ys = sinf(note_yaw[k]), yc = cosf(note_yaw[k]); /* the lamp at one corner of its top */
                float lamp[INSTANCE_FLOATS] = {note_x[k] + yc * 0.065f + ys * 0.035f, note_y[k] + 0.075f,
                                               note_z[k] - ys * 0.065f + yc * 0.035f, 0.012f, 0.006f, 0.012f, note_yaw[k],
                                               2.95f, 2.55f, 2.2f}; /* above 1.5: it glows, amber */
                memcpy(instances[n++], body, sizeof body);
                memcpy(instances[n++], lamp, sizeof lamp);
                triangles += 24;
            }
        }
        /* Things lying on the ground: sticks, flint, a knife, a saw. */
        for (int i = 0; i < pickup_count && in_world; i++) {
            const Pickup* k = &pickups[i];
            float dx = k->x - eye_body.x, dz = k->z - eye_body.z;
            if (k->item == AIR || pickup_taken(k) || dx * dx + dz * dz > PICKUP_FAR * PICKUP_FAR || OUT_OF_ZONE(k->x, k->z)) continue;
            float sy = sinf(k->yaw), cy = cosf(k->yaw);
            if (k->item == STICK) {
                float stick[INSTANCE_FLOATS] = {k->x, k->y + 0.035f, k->z, 0.035f, 0.035f, 0.3f, k->yaw, 0.47f, 0.33f, 0.19f};
                memcpy(instances[n++], stick, sizeof stick);
                triangles += 12;
            } else if (k->item == FLINT) {
                float flint[INSTANCE_FLOATS] = {k->x, k->y + 0.05f, k->z, 0.1f, 0.05f, 0.08f, k->yaw, 0.30f, 0.30f, 0.34f};
                memcpy(instances[n++], flint, sizeof flint);
                triangles += 12;
            } else { /* a knife or a saw: a wooden handle and a metal blade */
                int saw = k->item == SAW;
                float handle[INSTANCE_FLOATS] = {k->x - sy * 0.12f, k->y + 0.025f, k->z + cy * 0.12f, saw ? 0.06f : 0.03f, 0.025f,
                                                 0.07f, k->yaw, 0.45f, 0.30f, 0.17f};
                float blade[INSTANCE_FLOATS] = {k->x + sy * (saw ? 0.2f : 0.08f), k->y + 0.012f, k->z - cy * (saw ? 0.2f : 0.08f),
                                                saw ? 0.1f : 0.025f, 0.008f, saw ? 0.22f : 0.12f, k->yaw, 0.82f, 0.84f, 0.88f};
                memcpy(instances[n++], handle, sizeof handle);
                memcpy(instances[n++], blade, sizeof blade);
                triangles += 24;
            }
        }
        /* Things lying where blocks broke: a small turning cube of the block
         * (a second one behind it for a pile), bobbing a little. */
        for (int i = 0, drawn = 0; i < MAX_DROPS && drawn < DRAWN_DROPS && at_home; i++) {
            const Drop* d = &drops[i];
            float dx = d->x - eye_body.x, dz = d->z - eye_body.z;
            if (!d->n || dx * dx + dz * dz > 32.0f * 32.0f || OUT_OF_ZONE(d->x, d->z)) continue;
            float c[3];
            if (d->thing == BERRIES) { c[0] = 0.62f; c[1] = 0.12f; c[2] = 0.18f; }
            else if (d->thing == FLINT) { c[0] = 0.30f; c[1] = 0.30f; c[2] = 0.34f; }
            else if (d->thing == STICK) { c[0] = 0.47f; c[1] = 0.33f; c[2] = 0.19f; }
            else block_color(d->thing, c);
            float spin = frames * 0.03f + i, bob = 0.04f + 0.04f * sinf(frames * 0.05f + i);
            float cube[INSTANCE_FLOATS] = {d->x, d->y + bob, d->z, 0.13f, 0.13f, 0.13f, spin, c[0], c[1], c[2]};
            memcpy(instances[n++], cube, sizeof cube);
            triangles += 12;
            if (d->n > 1) {
                float more[INSTANCE_FLOATS] = {d->x + 0.12f * cosf(spin), d->y + bob - 0.04f, d->z + 0.12f * sinf(spin),
                                               0.11f, 0.11f, 0.11f, spin + 0.7f, c[0] * 0.85f, c[1] * 0.85f, c[2] * 0.85f};
                memcpy(instances[n++], more, sizeof more);
                triangles += 12;
            }
            drawn++;
        }
        int fires_drawn = 0;
        float fire_glow = fminf(fmaxf((0.6f - sk.ambient[1]) / 0.4f, 0), 1); /* 0 by day, 1 at night */
        for (int k = 0; k < visible_count && fires_drawn < MAX_DRAWN_FIRES; k++) {
            const Chunk* ch = chunk_slot(visible[k] / CHUNKS, visible[k] % CHUNKS);
            for (int f = 0; f < ch->fire_count && fires_drawn < MAX_DRAWN_FIRES; f++) {
                const int16_t* fp = ch->fires[f];
                float dx = fp[0] + 0.5f - eye_body.x, dz = fp[2] + 0.5f - eye_body.z;
                if (dx * dx + dz * dz > 48 * 48) continue;
                n = draw_campfire(instances, n, fp[0], fp[1], fp[2], fire_clock, fire_glow);
                fires_drawn++;
                triangles += CAMPFIRE_BOXES * 12;
            }
        }
        for (int i = 0; i < MAX_PARTICLES; i++) {
            const Particle* pt = &particles[i];
            if (pt->life <= 0 || OUT_OF_ZONE(pt->x, pt->z)) continue;
            float box[INSTANCE_FLOATS] = {pt->x, pt->y, pt->z, pt->size, pt->size, pt->size, 0,
                                          pt->color[0], pt->color[1], pt->color[2]};
            memcpy(instances[n++], box, sizeof box);
            triangles += 12;
        }
        if (separate_draws && n > 0) {
            p_glUseProgram(box_program);
            p_glUniformMatrix4fv(ub_view_proj, 1, GL_FALSE, vp);
            p_glUniform3f(ub_eye, eye_body.x, eye_body.y + EYE_HEIGHT, eye_body.z);
            p_glUniform3f(ub_fog_color, sky[0], sky[1], sky[2]);
            p_glUniform1f(ub_fog_end, fog_end);
            p_glUniform1f(ub_glow_through, in_lab ? 0.65f : 0.0f);
            p_glUniform3f(ub_ambient, sk.ambient[0], sk.ambient[1], sk.ambient[2]);
            p_glBindVertexArray(hud_vao); /* no attributes: corners come from gl_VertexID */
            for (int k = 0; k < n; k++) {
                const float* b = instances[k];
                p_glUniform3f(ub_center, b[0], b[1], b[2]);
                p_glUniform3f(ub_half, b[3], b[4], b[5]);
                p_glUniform1f(ub_yaw, b[6]);
                p_glUniform1f(ub_tilt, b[10]);
                p_glUniform3f(ub_color, b[7], b[8], b[9]);
                p_glDrawArrays(GL_TRIANGLES, 0, 36);
            }
        } else if (n > 0) {
            p_glUseProgram(inst_program);
            p_glUniformMatrix4fv(ui_view_proj, 1, GL_FALSE, vp);
            p_glUniform3f(ui_eye, eye_body.x, eye_body.y + EYE_HEIGHT, eye_body.z);
            p_glUniform3f(ui_fog_color, sky[0], sky[1], sky[2]);
            p_glUniform1f(ui_fog_end, fog_end);
            p_glUniform1f(ui_glow_through, in_lab ? 0.65f : 0.0f);
            p_glUniform3f(ui_ambient, sk.ambient[0], sk.ambient[1], sk.ambient[2]);
            p_glBindVertexArray(inst_vao);
            p_glBindBuffer(GL_ARRAY_BUFFER, inst_vbo);
            /* A fresh buffer each frame, so the GPU never waits for the last one. */
            p_glBufferData(GL_ARRAY_BUFFER, sizeof instances, NULL, GL_STREAM_DRAW);
            p_glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)n * sizeof instances[0], instances);
            p_glDrawArraysInstanced(GL_TRIANGLES, 0, 36, n);
        }
        if (coletor_count) { /* the Coletors near: one draw call */
            p_glUseProgram(coletor_program);
            p_glUniformMatrix4fv(uc_view_proj, 1, GL_FALSE, vp);
            p_glUniform3f(uc_eye, eye_body.x, eye_body.y + EYE_HEIGHT, eye_body.z);
            p_glUniform3f(uc_color, night_color[0], night_color[1], night_color[2]);
            p_glUniform3f(uc_fog_color, sky[0], sky[1], sky[2]);
            p_glUniform1f(uc_fog_end, fog_end);
            p_glUniform3f(uc_ambient, sk.ambient[0], sk.ambient[1], sk.ambient[2]);
            p_glBindVertexArray(coletor_vao);
            p_glBindBuffer(GL_ARRAY_BUFFER, coletor_vbo[1]);
            p_glBufferData(GL_ARRAY_BUFFER, MAX_NIGHT * COLETOR_PLACE * sizeof(float), NULL, GL_STREAM_DRAW);
            p_glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)coletor_count * sizeof coletors[0], coletors);
            p_glDisable(GL_CULL_FACE);
            p_glDrawArraysInstanced(GL_TRIANGLES, 0, COLETOR_TRIS * 3, coletor_count);
        }
        p_glUseProgram(world_program);

        /* Water last, blended, without writing depth. */
        p_glEnable(GL_BLEND);
        p_glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        p_glDepthMask(GL_FALSE);
        p_glDisable(GL_CULL_FACE);
        if (bench) terrain_at = (p_glFinish(), now_ms());
        for (int k = 0; k < visible_count; k++) {
            Chunk* ch = chunk_slot(visible[k] / CHUNKS, visible[k] % CHUNKS);
            if (!ch->water_quads) continue;
            p_glBindVertexArray(ch->vao);
            p_glUniform3f(u_origin, (float)(visible[k] / CHUNKS * CHUNK), 0, (float)(visible[k] % CHUNKS * CHUNK));
            triangles += draw_floors(ch, 1, visible_floors[k]) * 2;
        }
        if (bench) {
            p_glFinish();
            if (measuring) bench_terrain += now_ms() - terrain_at;
        }
        /* The saw in hand: the shape the aimed block would be cut into, see-through over it; the
         * chisel in hand: the little cube it would take out. */
        {
            static Vertex shown[FORM_FACES_MOST * 4];
            int at[3], faces = saw_preview(io, at, shown);
            if (!faces) faces = chisel_preview(io, at, shown);
            if (faces) {
                p_glDisable(GL_DEPTH_TEST); /* the shape lies inside the block it is cut from: over its faces */
                p_glEnable(GL_CULL_FACE);
                p_glBindVertexArray(preview_vao);
                p_glBindBuffer(GL_ARRAY_BUFFER, preview_vbo);
                p_glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)faces * 4 * sizeof(Vertex), shown, GL_STREAM_DRAW);
                p_glUniform3f(u_origin, (float)at[0], (float)at[1], (float)at[2]);
                p_glUniform1f(u_alpha, 0.5f);
                p_glDrawElements(GL_TRIANGLES, faces * 6, GL_UNSIGNED_INT, 0);
                p_glUniform1f(u_alpha, 1.0f);
                p_glDisable(GL_CULL_FACE);
                p_glEnable(GL_DEPTH_TEST);
                triangles += faces * 2;
            }
        }
        /* The build mode's wall where its zone ends: one draw call, see-through,
         * seen from both sides. */
        if (me->build) {
            if (memcmp(&zone, &wall_zone, sizeof zone)) {
                static float wall[(BUILD_WALL_SEGMENTS + 4) * 6][4];
                wall_vertices = build_wall(&zone, wall);
                wall_zone = zone;
                p_glBindBuffer(GL_ARRAY_BUFFER, wall_vbo);
                p_glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)wall_vertices * sizeof wall[0], wall, GL_STATIC_DRAW);
            }
            p_glUseProgram(wall_program);
            p_glUniformMatrix4fv(uwl_view_proj, 1, GL_FALSE, vp);
            p_glUniform1f(uwl_ground, me->body.y);
            p_glBindVertexArray(wall_vao);
            p_glDisable(GL_CULL_FACE);
            p_glDrawArrays(GL_TRIANGLES, 0, wall_vertices);
            triangles += wall_vertices / 3;
            p_glUseProgram(world_program);
        }
        /* The build mode's draft and copy as ghosts, its box and handles: up to three draw calls, none out of the mode with no plan put. */
        {
            static float ghosts[GHOST_MOST * 36][GHOST_FLOATS];
            const Drafting* dr = draft_of(me);
            uintptr_t draft_now[4] = {(uintptr_t)dr->keys, (uintptr_t)dr->count, (uintptr_t)(dr->change_count * 64 + dr->done), (uintptr_t)me->build * 2 + (uintptr_t)dr->on};
            uintptr_t copy_now[4] = {(uintptr_t)dr->copy.runs, (uintptr_t)dr->copy.run_count, (uintptr_t)(dr->copy.sx * 1024 * 1024 + dr->copy.sy * 1024 + dr->copy.sz), (uintptr_t)dr->on};
            int look = ++ghost_frames >= GHOST_EVERY;
            if (look || memcmp(draft_now, ghost_was[0], sizeof draft_now)) {
                ghost_frames = 0;
                memcpy(ghost_was[0], draft_now, sizeof draft_now);
                ghost_vertices[0] = ghost_draft(ghosts, eye_body.x, eye_body.y, eye_body.z);
                p_glBindBuffer(GL_ARRAY_BUFFER, ghost_vbo[0]);
                p_glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)ghost_vertices[0] * sizeof ghosts[0], ghosts, GL_DYNAMIC_DRAW);
            }
            if (memcmp(copy_now, ghost_was[1], sizeof copy_now)) {
                memcpy(ghost_was[1], copy_now, sizeof copy_now);
                ghost_vertices[1] = ghost_copy(ghosts);
                p_glBindBuffer(GL_ARRAY_BUFFER, ghost_vbo[1]);
                p_glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)ghost_vertices[1] * sizeof ghosts[0], ghosts, GL_DYNAMIC_DRAW);
            }
            int tools_vertices = me->build ? ghost_tools(ghosts) : 0;
            tools_vertices = ghost_loose(ghosts, tools_vertices, eye_body.x, eye_body.y + EYE_HEIGHT, eye_body.z);
            if (ghost_vertices[0] || (me->build_ghost && ghost_vertices[1]) || tools_vertices) {
                p_glUseProgram(ghost_program);
                p_glUniformMatrix4fv(ugh_view_proj, 1, GL_FALSE, vp);
                p_glUniform1f(ugh_pulse, 0.5f + 0.5f * sinf((float)(frames % 600) * 0.105f));
                p_glDisable(GL_CULL_FACE);
                p_glUniform3f(ugh_shift, 0, 0, 0);
                if (ghost_vertices[0]) {
                    p_glBindVertexArray(ghost_vao[0]);
                    p_glDrawArrays(GL_TRIANGLES, 0, ghost_vertices[0]);
                    triangles += ghost_vertices[0] / 3;
                }
                if (tools_vertices) {
                    p_glBindVertexArray(ghost_vao[2]);
                    p_glBindBuffer(GL_ARRAY_BUFFER, ghost_vbo[2]);
                    p_glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)tools_vertices * sizeof ghosts[0], ghosts, GL_STREAM_DRAW);
                    p_glDrawArrays(GL_TRIANGLES, 0, tools_vertices);
                    triangles += tools_vertices / 3;
                }
                if (me->build && me->build_ghost && ghost_vertices[1]) {
                    p_glUniform3f(ugh_shift, (float)me->build_ghost_at[0], (float)me->build_ghost_at[1], (float)me->build_ghost_at[2]);
                    p_glBindVertexArray(ghost_vao[1]);
                    p_glDrawArrays(GL_TRIANGLES, 0, ghost_vertices[1]);
                    triangles += ghost_vertices[1] / 3;
                }
                p_glUseProgram(world_program);
            }
        }
        /* The beacons' turning beams: the finest graphics, at night, one draw call, added to the picture. */
        if (fine) {
            float lit_day = fmaxf(sk.ambient[0], fmaxf(sk.ambient[1], sk.ambient[2])), dark = fminf(1, fmaxf(0, (0.85f - lit_day) / 0.5f));
            static float beams[BEAM_VERTICES][BEAM_FLOATS];
            const float e[3] = {eye_body.x, eye_body.y + EYE_HEIGHT, eye_body.z};
            int beam_vertices = dark > 0.02f ? beacon_beams(beams, e, far, (float)(fmod(frame_start / 1000.0, 3600.0))) : 0;
            if (beam_vertices) {
                p_glUseProgram(beam_program);
                p_glUniformMatrix4fv(ubm_view_proj, 1, GL_FALSE, vp);
                p_glUniform1f(ubm_strength, dark);
                p_glBindVertexArray(beam_vao);
                p_glBindBuffer(GL_ARRAY_BUFFER, beam_vbo);
                p_glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)beam_vertices * sizeof beams[0], beams, GL_STREAM_DRAW);
                p_glDisable(GL_CULL_FACE);
                p_glBlendFunc(GL_ONE, GL_ONE);
                p_glDrawArrays(GL_TRIANGLES, 0, beam_vertices);
                p_glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
                triangles += beam_vertices / 3;
                p_glUseProgram(world_program);
            }
        }
        /* The land's edges near the player (land_border), unless the settings turn them off: one draw call, nothing while hidden. */
        int band_on = me->land_shown_count > 0 && !(io->draw_options & DRAW_LAND_EDGES_OFF);
        band_shows += (band_on ? 3.0f : -3.0f) * dt;
        band_shows = band_shows < 0 ? 0 : band_shows > 1 ? 1 : band_shows;
        if (band_on && (band_vertices == 0 || memcmp(band_rects, me->land_shown, sizeof band_rects) || memcmp(band_may, me->land_shown_may, sizeof band_may))) {
            static float band[LAND_BAND_VERTICES][5];
            band_vertices = land_band(me, band);
            memcpy(band_rects, me->land_shown, sizeof band_rects);
            memcpy(band_may, me->land_shown_may, sizeof band_may);
            p_glBindBuffer(GL_ARRAY_BUFFER, band_vbo);
            p_glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)band_vertices * sizeof band[0], band, GL_DYNAMIC_DRAW);
        }
        if (band_shows > 0 && band_vertices > 0) {
            p_glUseProgram(band_program);
            p_glUniformMatrix4fv(ubd_view_proj, 1, GL_FALSE, vp);
            p_glUniform2f(ubd_foot, me->body.y - 1.0f, 3.5f);
            p_glUniform3f(ubd_near, me->body.x, me->body.z, band_shows * (me->land_entered_for > 0 ? 1.0f : 0.6f)); /* stronger the first seconds in land they may not build in */
            p_glBindVertexArray(band_vao);
            p_glDisable(GL_CULL_FACE);
            p_glDrawArrays(GL_TRIANGLES, 0, band_vertices);
            triangles += band_vertices / 3;
            p_glUseProgram(world_program);
        }
#undef OUT_OF_ZONE
        p_glDepthMask(GL_TRUE);
        p_glDisable(GL_DEPTH_TEST);
        p_glDisable(GL_BLEND);
        GLuint frame_fbo = fbo; /* what the frame is drawn into from here: the finest graphics' own picture, unscaled */
        if (fine) {
            frame_fbo = air_after(&air, fbo, sw, sh, hud_vao); /* scaled up as it is sent */
            scaled = 0;
        }
        if (scaled) {
            p_glBindFramebuffer(GL_READ_FRAMEBUFFER, scene_fbo);
            p_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
            p_glBlitFramebuffer(0, 0, sw, sh, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_LINEAR);
            p_glBindFramebuffer(GL_FRAMEBUFFER, fbo);
            p_glViewport(0, 0, w, h);
        }
        p_glEnable(GL_BLEND);
        p_glUseProgram(hud_program);
        p_glBindVertexArray(hud_vao);
        p_glDrawArrays(GL_TRIANGLES, 0, 12);
        p_glDisable(GL_BLEND);

        /* A small picture of the world for the world list: soon after it
         * starts, every 30 seconds and when leaving. */
        if (save_path && (io->quit || frames == 30 || frames % 1800 == 0)) save_thumbnail(save_path, frame_fbo, w, h);
        if (platform && platform->game_screens) screens_frame(io, w, h, dt);

        p_glBindFramebuffer(GL_READ_FRAMEBUFFER, frame_fbo);
        p_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        p_glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        if (bench) { /* how long the drawing takes the GPU, apart from handing it over */
            double issued = now_ms();
            p_glFinish();
            if (measuring) {
                bench_issue += issued - phase_at;
                bench_gpu += now_ms() - issued;
            }
        }
        frame_parts[2] = now_ms() - phase_at;
        platform->present();
        /* Keep at most one frame queued: wait for the previous one, not this
         * one, so the CPU prepares the next frame while the GPU draws. */
        GLsync fence = p_glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        double wait_start = now_ms();
        if (previous) {
            p_glClientWaitSync(previous, GL_SYNC_FLUSH_COMMANDS_BIT, 100000000ull);
            p_glDeleteSync(previous);
        }
        previous = fence;
        wait_total += now_ms() - wait_start;

        double frame_end = now_ms();
        if (last_frame_end > 0 && frame_end - last_frame_end > worst_gap) worst_gap = frame_end - last_frame_end;
        rec_rules += frame_parts[0], rec_mesh += frame_parts[1], rec_draw += frame_parts[2];
        if (last_frame_end > 0 && frame_end - last_frame_end >= rec_worst) {
            rec_worst = frame_end - last_frame_end;
            memcpy(rec_worst_parts, frame_parts, sizeof frame_parts);
        }
        if (frames == 60) steady_start = frame_end;
        else if (frames > 60 && frame_end - last_frame_end > steady_worst) steady_worst = frame_end - last_frame_end;
        last_frame_end = frame_end;
        work_total += frame_end - frame_start;
        window_work += frame_end - frame_start;
        window_wait += wait_total;
        stats_wait += wait_total;
        if (bench && frames >= bench_warmup) {
            if (bench_frames == 0) bench_start = frame_start;
            bench_frames++;
            bench_work += frame_end - frame_start;
            bench_wait += wait_total;
            if (frame_end - frame_start > bench_worst) bench_worst = frame_end - frame_start;
            bench_tris += triangles;
            bench_draws += gl_draws;
            bench_chunks += visible_count;
        }
        wait_total = 0;
        window_frames++;
        if (paused) { /* paused frames say nothing about the GPU */
            window_start = frame_end;
            window_work = window_wait = 0;
            window_frames = 0;
        }
        if (dynamic && frame_end - window_start >= 500.0) {
            double work = window_work / window_frames, wait = window_wait / window_frames;
            double fps_now = window_frames * 1000.0 / (frame_end - window_start);
            /* Lower the resolution only when the game misses its frame rate and
             * the time goes into waiting for the GPU (if the CPU is the slow
             * part, fewer pixels would not help). Frames that merely come close
             * to the budget are fine. The first two seconds are skipped: the
             * start is always slow. */
            if (frame_end - run_start < 2000.0) {
                /* warming up */
            } else if (probing) {
                /* We raised the scale to see whether pixels are what limits
                 * the frame rate: keep it if the frame rate held. */
                if (++probe_windows >= 3) {
                    if (fps_now < probe_fps * 0.97) {
                        scale -= 0.1f;
                        cooldown_windows = 20;
                    } else {
                        no_lower_until = frame_end + 30000.0; /* pixels are not the limit */
                    }
                    probing = 0;
                }
            } else if (fps_now < 0.92 * target_fps && wait > 0.25 * work && scale > 0.5f &&
                       frame_end > no_lower_until) {
                /* A single slow half second is a hiccup, not a trend. */
                if (++missed_windows >= 2 || fps_now < 0.75 * target_fps) {
                    scale -= fps_now < 0.75 * target_fps ? 0.1f : 0.05f;
                    if (scale < 0.5f) scale = 0.5f;
                    cooldown_windows = 8; /* wait 4 s before trying higher again */
                    missed_windows = 0;
                }
                calm_windows = 0;
                stuck_windows = 0;
            } else if (fps_now >= 0.97 * target_fps) {
                missed_windows = 0;
                stuck_windows = 0;
                if (cooldown_windows > 0) {
                    cooldown_windows--;
                } else if (++calm_windows >= 4 && scale < 1.0f) {
                    scale += 0.05f;
                    if (scale > 1.0f) scale = 1.0f;
                    calm_windows = 0;
                }
            } else {
                /* Below the target but not lowering (at the floor, cooling down,
                 * or a borderline rate): if this lasts, lower resolution is not
                 * helping, so try higher and see. */
                calm_windows = 0;
                missed_windows = 0;
                if (cooldown_windows > 0) {
                    cooldown_windows--;
                } else if (scale < 1.0f && ++stuck_windows >= 20) {
                    probe_fps = fps_now;
                    scale += 0.1f;
                    if (scale > 1.0f) scale = 1.0f;
                    probing = 1;
                    probe_windows = 0;
                    stuck_windows = 0;
                }
            }
            window_start = frame_end;
            window_work = window_wait = 0;
            window_frames = 0;
        }
        io->scale_percent = (int)((dynamic ? fminf(scale, cap) : cap) * 100.0f + 0.5f);
        io_creatures_drawn(io, creatures_drawn);
        frames++;
        stats_frames++;
        io->frames = frames;
        io->triangles = triangles;
        io->chunks = visible_count;
        io->draw_calls = gl_draws;
        io->floors_drawn = (int16_t)floors_drawn;
        if (frames == 1) {
            io->ready = 1;
            printf("blocks: first frame shown\n");
            fflush(stdout);
        }
        if (frame_end - stats_start >= 1000.0) {
            io->fps = (float)(stats_frames * 1000.0 / (frame_end - stats_start));
            io->frame_ms = (float)(work_total / stats_frames);
            io->worst_frame_ms = (float)worst_gap;
            worst_gap = 0;
            {
#define REC_TENTHS(ms) ((int16_t)fmin(32767.0, (ms) * 10.0 + 0.5))
                io->rec_rules = REC_TENTHS(rec_rules / stats_frames), io->rec_mesh = REC_TENTHS(rec_mesh / stats_frames);
                io->rec_draw = REC_TENTHS(rec_draw / stats_frames);
                io->rec_worst_rules = REC_TENTHS(rec_worst_parts[0]), io->rec_worst_mesh = REC_TENTHS(rec_worst_parts[1]);
                io->rec_worst_draw = REC_TENTHS(rec_worst_parts[2]);
#undef REC_TENTHS
                io->rec_look_moves = (int16_t)rec_moves, io->rec_cam_slips = (int16_t)rec_slips;
                rec_rules = rec_mesh = rec_draw = rec_worst = 0;
                rec_moves = rec_slips = 0;
            }
            /* The PC's test record (platform_sdl.c names the file): the
             * same columns as the phone's (TestRecord.kt), its warmth unknown. */
            {
                static FILE* rec_out;
                static int rec_second, rec_tried;
                if (!rec_tried) {
                    rec_tried = 1;
                    const char* path = getenv("WARDLIGHT_RECORD");
                    if (path && path[0] && (rec_out = fopen(path, "w")))
                        fprintf(rec_out, "second,fps,worst_frame_ms,work_ms,triangles,chunks_shown,memory_mb,memory_limit_mb,"
                                         "memory_cut,memory_view,scale_percent,net_role,players,ping_ms,kb_in,kb_out,queue_kb,"
                                         "states_per_s,lag_cm,draw_calls,floors_shown,rules_ms,mesh_ms,draw_ms,worst_rules_ms,"
                                         "worst_mesh_ms,worst_draw_ms,screen,yaw,pitch,look_moves,cam_slips,battery_c,thermal\n");
                }
                if (rec_out && io->ready) {
                    fprintf(rec_out, "%d,%.0f,%.0f,%.1f,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,"
                                     "%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%d,%d,%d,%d,%d,-1,-1\n",
                            rec_second++, io->fps, io->worst_frame_ms, io->frame_ms, io->triangles, io->chunks, io->memory_mb,
                            io->memory_limit_mb, io->memory_cut, io->memory_view, io->scale_percent, io->net_role,
                            io->net_players, io->net_ping_ms, io->net_kb_in, io->net_kb_out, io->net_queue_kb, io->net_states,
                            io->net_lag_cm, io->draw_calls, io->floors_drawn, io->rec_rules / 10.0, io->rec_mesh / 10.0,
                            io->rec_draw / 10.0, io->rec_worst_rules / 10.0, io->rec_worst_mesh / 10.0,
                            io->rec_worst_draw / 10.0, io->rec_screen, io->rec_yaw, io->rec_pitch, io->rec_look_moves,
                            io->rec_cam_slips);
                    fflush(rec_out);
                }
            }
            net_stats(io, (frame_end - stats_start) / 1000.0);
            log_frames += stats_frames;
            log_ms += frame_end - stats_start;
            log_work += work_total;
            log_wait += stats_wait;
            if (io->fps < log_low_fps) log_low_fps = io->fps;
            /* Printed every second at first, then every 10 seconds with the
             * slowest second in between: a long session must not fill the
             * app's limited copy of this output. */
            if (log_ms >= (frame_end - run_start < 30000.0 ? 1000.0 : 10000.0)) {
                /* cpu: the game's own work per frame; wait: for the GPU and server. */
                printf("blocks: %.1f fps (lowest %.1f), %.1f ms/frame (cpu %.1f, wait %.1f), %d triangles, %d draw calls, %d chunks, "
                       "scale %d%%, %d creatures\n",
                       log_frames * 1000.0 / log_ms, log_low_fps, log_work / log_frames,
                       (log_work - log_wait) / log_frames, log_wait / log_frames, triangles, gl_draws, visible_count,
                       io->scale_percent, creatures_drawn);
                /* The rules' step by part (prof.c), every 10 seconds: what the
                 * test record on the phone measures against the budget. */
                if (frame_end - run_start >= 30000.0) {
                    char parts[1024];
                    step_parts_line(parts, sizeof parts, 0.001);
                    if (parts[0]) printf("blocks: rules %s\n", parts);
                }
                fflush(stdout);
                log_frames = 0;
                log_ms = log_work = log_wait = 0;
                log_low_fps = 1e9f;
            }
            stats_start = frame_end;
            stats_frames = 0;
            work_total = 0;
            stats_wait = 0;
        }
        /* Save a changed world every 30 seconds. */
        if (save_path && world_changed && frame_end - last_save >= 30000.0) {
            if (save_world(save_path)) {
                world_changed = 0;
                io->saves++;
            }
            last_save = frame_end;
        }
        if (fps_limit > 0) sleep_ms(1000.0 / fps_limit - (now_ms() - frame_start));
    }
    if (!io->net_role && (join || host_port) && stats_frames > 0) /* a run shorter than a second: count what there is */
        net_stats(io, (last_frame_end - stats_start) / 1000.0);
    /* Always on exit: the player's place changes even without building. */
    if (fixed_dt > 0)
        printf("blocks: state %08x at %.3f %.3f %.3f, health %.3f food %.3f warmth %.3f, day %u time %.4f\n",
               (unsigned)state_sum(&me->body, me->health), me->body.x, me->body.y, me->body.z, me->health, me->food, me->warmth,
               (unsigned)day_count, day_time);
    if (save_path && save_world(save_path)) {
        io->saves++;
        printf("blocks: world saved\n");
    }
    if (previous) p_glDeleteSync(previous);
    if (bench && bench_frames > 0) {
        double elapsed = now_ms() - bench_start;
        printf("bench: %d frames in %.0f ms: %.1f fps, %.2f ms/frame, cpu %.2f ms, wait %.2f ms\n", bench_frames,
               elapsed, bench_frames * 1000.0 / elapsed, elapsed / bench_frames, (bench_work - bench_wait) / bench_frames,
               bench_wait / bench_frames);
        printf("bench: rules %.2f ms, meshing %.2f ms, drawing handed over %.2f ms (the terrain %.2f of it), GPU %.2f ms; "
               "worst frame %.1f ms; %.0f triangles, %.0f draw calls, %.0f chunks\n",
               bench_rules / bench_frames, bench_mesh / bench_frames, bench_issue / bench_frames, bench_terrain / bench_frames,
               bench_gpu / bench_frames, bench_worst,
               bench_tris / bench_frames, bench_draws / bench_frames, bench_chunks / bench_frames);
    }
    if (join) {
        int has = 0;
        uint32_t has_sum = net_chunks_sum(client.has, &has);
        printf("blocks: world sum %08x, carrying %d kinds, at %.1f %.1f %.1f\n", (unsigned)net_world_sum(), bag_kinds(), me->body.x,
               me->body.y, me->body.z);
        printf("blocks: has %d of %d chunks, sum %08x\n", has, CHUNKS * CHUNKS, (unsigned)has_sum);
        printf("blocks: has %d blocks with a form\n", net_forms_count(client.has));
        printf("blocks: %ld numbers from the host were out of bounds\n", net_mended);
        exit_code = client.ended == NET_ENDED_CLOSED ? 4 : client.ended == NET_ENDED_LOST ? 5 : 0; /* the app says which */
        net_client_stop();
    }
    if (host_port) {
        blocks_idle = NULL;
        net_host_stop(&game);
        printf("blocks: world sum %08x\n", (unsigned)net_world_sum());
    }
    if (!join) {
        int meshed = 0;
        for (int i = 0; i < dims[0].chunks; i++)
            for (int j = 0; j < dims[0].chunks; j++) meshed += chunk_meshed(chunk_slot(i, j), i, j);
        printf("blocks: %d of %d chunks of the world were made, %d meshed; the blocks of every place in memory take %zu KB\n",
               dim_columns_made(&dims[0]), dims[0].chunks * dims[0].chunks, meshed, dims_bytes() / 1024);
    }
    {
        MemoryUse use = memory_use_now();
        printf("blocks: memory: blocks %zu KB, meshes %zu KB, sounds %zu KB, waiting to go out %zu KB, the voice's model %zu KB; "
               "counted %zu MB; cut %d\n",
               use.blocks >> 10, use.meshes >> 10, use.sounds >> 10, use.queues >> 10, use.voice >> 10, memory_total(&use) >> 20,
               memory.cut);
        memory_report(&use);
    }
    memory_watch_stop();
    if (io->net_role)
        printf("blocks: network at the last count: ping %d ms, %d players, %d KB/s in, %d KB/s out, %d states a second, lag %d cm\n",
               io->net_ping_ms, io->net_players, io->net_kb_in, io->net_kb_out, io->net_states, io->net_lag_cm);
    stop_audio();
    __atomic_store_n(&io->finished, 1, __ATOMIC_RELEASE);
    if (frames > 61 && last_frame_end > steady_start)
        printf("blocks: after the first 60 frames, %.1f fps and the worst frame %.1f ms (graphics quality %d)\n",
               (frames - 60) * 1000.0 / (last_frame_end - steady_start), steady_worst, mesh_quality);
    if (air.passes) printf("blocks: the finest graphics' passes took %.2f ms a frame\n", air.pass_ms / air.passes);
    if (air.shown + air.skipped) printf("blocks: the finest graphics' air drawn in %d frames, not in %d (it would not show)\n", air.shown, air.skipped);
    printf("blocks: %d frames, GL error 0x%x\n", frames, p_glGetError());
    printf("blocks: ok\n");
    return exit_code;
}
