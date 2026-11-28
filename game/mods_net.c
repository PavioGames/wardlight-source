/* Wardlight: a world's mods in a game played together (session A). The
 * mods run only at the host: their files, their scripts and their sounds
 * stay there. A client is told, as data, only what it needs to draw and
 * sound the mods' things and show them on its screens: each thing's name,
 * labels, colours, kind, the layers of its faces and whether it gives
 * light, is seen through or walked through (the client foretells its own
 * walking), and the tool it wants (the sound of breaking it); the palette
 * in the host's order, which the counts in SharedIo follow; the recipes
 * (shown, never trusted: the host matches a craft against its own); and
 * the pictures of the layers, 16 x 16 each; and the mods' sounds, decoded
 * (mono, NET_MOD_SOUND_RATE, 16 bits), each under the name of the sound it
 * stands for (sfx/break.ogg...), with a cap on each and on all of them.
 *
 *   MSG_MODS       host: NetModsHead, then NetModThing[things],
 *                  int32 palette[palette], UiRecipe[recipes]
 *   MSG_MOD_LAYER  host: int32 layer (from 0), then 16 x 16 RGBA pixels
 *   MSG_MOD_SOUND  host: NetModSoundHead, then its samples (int16 each)
 *
 * The table and the pictures go once, after the welcome and before any
 * chunk (the chunks' blocks are only the mods' if the client knows them);
 * the sounds follow, one a step while the client has little waiting, as a
 * texture pack's pictures do. A client checks each
 * (net_mods_take, net_mod_layer_take) and keeps them only in memory, in
 * the same tables a world's own mods fill (mods.c); leaving the game
 * clears them (mods_clear). Never a file, never a script.
 * Included by net.c. */

/* Paths and names are cut to their buffers on purpose: one cut short is
 * too long for a sound's name, and is left out. */
#if !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-truncation"
#endif

typedef struct {
    int32_t things, palette, recipes, layers, sounds;
} NetModsHead;

typedef struct {
    int32_t thing; /* its number in the host's world */
    char name[32];
    char label[2][48]; /* English, Portuguese */
    uint32_t color, accent;
    int32_t kind, layer[3]; /* THING_*; top, side, bottom (-1: none) */
    int32_t light, transparent, solid, tool;
} NetModThing;

#define NET_MOD_LAYER_BYTES (16 * 16 * 4)

/* The mods' sounds: decoded once at the host (host_mod_sounds_make), sent
 * as they are; a client keeps what it was sent until it leaves. */
#define NET_MOD_SOUND_RATE 22050                           /* samples a second, mono */
#define NET_MOD_SOUND_MOST (NET_MOD_SOUND_RATE * 8)        /* a sound: up to 8 s (352 KB) */
#define NET_MOD_SOUNDS_BYTES (2u << 20)                    /* all of them: up to 2 MB */
#define NET_MOD_SOUNDS_MOST 128
#define NET_MOD_SOUND_NAME 64
typedef struct {
    char name[NET_MOD_SOUND_NAME]; /* as the game asks for it: sfx/break.ogg, player/f/grab_1.ogg... */
    int16_t* data;
    int32_t length;
} ModSound;
static ModSound mod_sounds[NET_MOD_SOUNDS_MOST];
static int mod_sound_count, mod_sounds_made;
static size_t mod_sounds_bytes;
static int mod_sounds_told; /* a client: these are the host's, and the sound files ask here first (audio.c) */

typedef struct {
    char name[NET_MOD_SOUND_NAME];
    int32_t index, length; /* its place among the table's sounds; its samples */
} NetModSoundHead;

/* A sound's name as the game asks for one: lower case letters, digits, _,
 * - and folders, ending in .ogg, never going up a folder. */
static int net_mod_sound_name_fits(char* name, size_t size) {
    name[size - 1] = 0;
    size_t n = strlen(name);
    if (n < 5 || strcmp(name + n - 4, ".ogg") || name[0] == '/' || strstr(name, "..") || strstr(name, "//")) return 0;
    for (const char* c = name; *c; c++)
        if (!((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '_' || *c == '-' || *c == '/' || *c == '.')) return 0;
    return 1;
}

static void mod_sounds_clear(void) {
    for (int i = 0; i < mod_sound_count; i++) free(mod_sounds[i].data);
    memset(mod_sounds, 0, sizeof mod_sounds);
    mod_sound_count = 0;
    mod_sounds_bytes = 0;
    mod_sounds_made = mod_sounds_told = 0;
}

/* A sound the host sent, by the name the game asks for, or NULL. */
static const ModSound* mod_sound_find(const char* name) {
    for (int i = 0; mod_sounds_told && i < mod_sound_count; i++)
        if (mod_sounds[i].data && !strcmp(mod_sounds[i].name, name)) return &mod_sounds[i];
    return NULL;
}

/* Puts a decoded sound under name (one already there of that name is
 * replaced: a later mod's wins, as mod_sound_path finds it). Returns 0 when
 * it is too long, or there is no room left. */
static int mod_sound_put(const char* name, int16_t* data, int length) {
    if (length < 1 || length > NET_MOD_SOUND_MOST) return 0;
    int i = 0;
    while (i < mod_sound_count && strcmp(mod_sounds[i].name, name)) i++;
    size_t was = i < mod_sound_count ? (size_t)mod_sounds[i].length * 2 : 0;
    if (mod_sounds_bytes - was + (size_t)length * 2 > NET_MOD_SOUNDS_BYTES || (i == mod_sound_count && i >= NET_MOD_SOUNDS_MOST)) return 0;
    if (i == mod_sound_count) mod_sound_count++;
    else free(mod_sounds[i].data);
    snprintf(mod_sounds[i].name, sizeof mod_sounds[i].name, "%s", name);
    mod_sounds[i].data = data;
    mod_sounds[i].length = length;
    mod_sounds_bytes = mod_sounds_bytes - was + (size_t)length * 2;
    return 1;
}

/* The host: one sound file of a mod, decoded, mixed down to mono and made
 * NET_MOD_SOUND_RATE, put under its name. */
static void host_mod_sound_read(const char* path, const char* name) {
    int channels = 0, rate = 0;
    short* pcm = NULL;
    int frames = stb_vorbis_decode_filename(path, &channels, &rate, &pcm);
    if (frames <= 0 || channels <= 0 || rate <= 0) {
        printf("blocks: mod sound %s could not be read\n", path);
        free(pcm);
        return;
    }
    int64_t length = (int64_t)frames * NET_MOD_SOUND_RATE / rate;
    int16_t* data = length >= 1 && length <= NET_MOD_SOUND_MOST ? malloc((size_t)length * 2) : NULL;
    for (int64_t i = 0; data && i < length; i++) {
        int64_t at = i * rate / NET_MOD_SOUND_RATE;
        int sum = 0;
        for (int c = 0; c < channels; c++) sum += pcm[at * channels + c];
        data[i] = (int16_t)(sum / channels);
    }
    free(pcm);
    if (!data || !mod_sound_put(name, data, (int)length)) {
        free(data);
        printf("blocks: mod sound %s is too long to send (%.1f s; up to %d s, %u KB in all): only this game plays it\n", name,
               (double)frames / rate, NET_MOD_SOUND_MOST / NET_MOD_SOUND_RATE, NET_MOD_SOUNDS_BYTES >> 10);
    }
}

/* The host: the .ogg files under dir (a mod's sounds/, [depth] folders
 * deep at most), named from [prefix]. */
static void host_mod_sounds_in(const char* dir, const char* prefix, int depth) {
    DIR* d = opendir(dir);
    if (!d) return;
    struct dirent* e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char path[1500], name[NET_MOD_SOUND_NAME + 8];
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        snprintf(name, sizeof name, "%s%s", prefix, e->d_name);
        struct stat st;
        if (stat(path, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            if (depth > 0 && strlen(name) + 1 < NET_MOD_SOUND_NAME) {
                strcat(name, "/");
                host_mod_sounds_in(path, name, depth - 1);
            }
        } else if (strlen(name) < NET_MOD_SOUND_NAME && net_mod_sound_name_fits(name, sizeof name))
            host_mod_sound_read(path, name);
    }
    closedir(d);
}

/* The host: the world's mods' sounds, once (a later mod's over an earlier one's). */
static void host_mod_sounds_make(void) {
    if (mod_sounds_made) return;
    mod_sounds_made = 1;
    for (int i = 0; i < pack_count; i++) {
        char dir[1200];
        snprintf(dir, sizeof dir, "%s/sounds", packs[i]);
        host_mod_sounds_in(dir, "", 3);
    }
    if (mod_sound_count) printf("blocks: %d mod sounds to send whoever joins, %zu KB\n", mod_sound_count, mod_sounds_bytes >> 10);
}

/* The host: the next of the mods' sounds to a client that has little
 * waiting, one a step. *next is where it is in them. */
static void host_mod_sound_trickle(NetConn* conn, int* next) {
    if (*next < 0 || *next >= mod_sound_count || conn->out.len - conn->out_sent > NET_STATE_BACKLOG / 2) return;
    const ModSound* m = &mod_sounds[*next];
    NetModSoundHead h;
    memset(&h, 0, sizeof h);
    snprintf(h.name, sizeof h.name, "%s", m->name);
    h.index = *next;
    h.length = m->length;
    static NetBuf out;
    out.len = 0;
    buf_put(&out, &h, sizeof h);
    buf_put(&out, m->data, (size_t)m->length * 2);
    conn_send(conn, MSG_MOD_SOUND, out.data, out.len);
    (*next)++;
}

/* Whether the world has anything of mods' to tell: things of their own, or
 * recipes other than the game's. */
static int host_mods_any(void) {
    if (mod_sound_count) return 1;
    for (int t = 0; t < THING_TYPES; t++)
        if (mod_things[t].used) return 1;
    return recipes_loaded && (recipe_count != UI_RECIPES || memcmp(recipes, ui_recipes, sizeof ui_recipes) != 0);
}

/* The host: the table, then each layer's picture, to one who just joined. */
static void host_mods_send(NetConn* conn) {
    if (!host_mods_any()) return;
    static NetBuf out;
    out.len = 0;
    NetModsHead head = {0, palette_size, recipes_loaded ? recipe_count : UI_RECIPES, mod_layers, mod_sound_count};
    for (int t = 0; t < THING_TYPES; t++) head.things += mod_things[t].used != 0;
    buf_put(&out, &head, sizeof head);
    for (int t = 0; t < THING_TYPES; t++) {
        const ModThing* m = &mod_things[t];
        if (!m->used) continue;
        NetModThing w;
        memset(&w, 0, sizeof w);
        w.thing = t;
        memcpy(w.name, m->name, sizeof w.name);
        memcpy(w.label, m->label, sizeof w.label);
        w.color = m->color, w.accent = m->accent;
        w.kind = m->kind;
        for (int k = 0; k < 3; k++) w.layer[k] = m->kind == THING_BLOCK ? m->layer[k] : -1;
        w.light = m->light, w.transparent = m->transparent, w.solid = m->solid, w.tool = m->tool;
        buf_put(&out, &w, sizeof w);
    }
    for (int p = 0; p < palette_size; p++) {
        int32_t t = palette[p];
        buf_put(&out, &t, sizeof t);
    }
    buf_put(&out, recipes_loaded ? recipes : ui_recipes, sizeof(UiRecipe) * (size_t)head.recipes);
    conn_send(conn, MSG_MODS, out.data, out.len);
    for (int32_t l = 0; l < mod_layers; l++) {
        uint8_t msg[sizeof(int32_t) + NET_MOD_LAYER_BYTES];
        memcpy(msg, &l, sizeof l);
        memcpy(msg + sizeof l, mod_pixels[l], NET_MOD_LAYER_BYTES);
        conn_send(conn, MSG_MOD_LAYER, msg, sizeof msg);
    }
}

/* What a client was told: a new table each time (screens and textures
 * follow it, blocks.c), and how many of its pictures have come. */
static struct {
    unsigned turn;
    int layers_got;
    unsigned sound_turn; /* a new one once all the sounds told of have come (audio.c reads them again) */
    int sounds, sounds_got;
} net_mods;

/* Whether t may be a mod's thing of that kind: a block in the blocks' free
 * numbers, an item in the items'. */
static int net_mod_number(int t, int kind) {
    if (kind == THING_BLOCK) return t >= BLOCK_TYPES && t < ITEM_BASE;
    return kind >= THING_MATERIAL && kind <= THING_CLOTHING && t >= ITEM_END && t < THING_TYPES;
}

/* A thing's name as scripts and packs know them: lower case letters,
 * digits and _, not empty. */
static int net_mod_name_fits(char* name, size_t size) {
    name[size - 1] = 0;
    if (!name[0]) return 0;
    for (const char* c = name; *c; c++)
        if (!((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '_')) return 0;
    return 1;
}

/* A recipe's palette place: -1 (none) when it may be, or one of the palette's. */
static int net_mod_place(int p, int none_ok, int size) { return (none_ok && p == -1) || (p >= 0 && p < size); }

/* A client takes the host's table. All of it or none: a table that does
 * not hold together (sizes, numbers, names, a palette whose game's part is
 * not this game's) is refused, and the game's own things stay. Within one
 * that holds, what only looks wrong is mended: a flag becomes 0 or 1, a
 * layer or tool that is none of the table's becomes none, a label's
 * control characters go, and a recipe naming what is not there is left
 * out. Returns whether it was taken. */
static int net_mods_take(const uint8_t* data, size_t n) {
    NetModsHead h;
    if (n < sizeof h) return 0;
    memcpy(&h, data, sizeof h);
    const int most_things = (ITEM_BASE - BLOCK_TYPES) + (THING_TYPES - ITEM_END);
    if (h.things < 0 || h.things > most_things || h.palette < BASE_PALETTE || h.palette > MAX_PALETTE || h.recipes < 0 ||
        h.recipes > MAX_RECIPES || h.layers < 0 || h.layers > MAX_MOD_LAYERS || h.sounds < 0 || h.sounds > NET_MOD_SOUNDS_MOST)
        return 0;
    if (n != sizeof h + (size_t)h.things * sizeof(NetModThing) + (size_t)h.palette * sizeof(int32_t) + (size_t)h.recipes * sizeof(UiRecipe))
        return 0;
    static ModThing things[THING_TYPES];
    memset(things, 0, sizeof things);
    const uint8_t* p = data + sizeof h;
    for (int k = 0; k < h.things; k++, p += sizeof(NetModThing)) {
        NetModThing w;
        memcpy(&w, p, sizeof w);
        if (!net_mod_number(w.thing, w.kind) || things[w.thing].used || !net_mod_name_fits(w.name, sizeof w.name)) return 0;
        ModThing* m = &things[w.thing];
        m->used = 1;
        memcpy(m->name, w.name, sizeof m->name);
        for (int l = 0; l < 2; l++) {
            memcpy(m->label[l], w.label[l], sizeof m->label[l]);
            if (!chat_clean(m->label[l], sizeof m->label[l])) memcpy(m->label[l], m->name, sizeof m->name); /* a label that was nothing: its name */
        }
        m->color = w.color, m->accent = w.accent;
        m->kind = w.kind;
        for (int f = 0; f < 3; f++)
            m->layer[f] = w.kind == THING_BLOCK && w.layer[f] >= LAYERS && w.layer[f] < LAYERS + h.layers ? w.layer[f] : -1;
        m->light = w.light != 0, m->transparent = w.transparent != 0, m->solid = w.solid != 0;
        m->tool = w.tool; /* checked below, when every thing is known */
        m->drops = w.thing, m->drops_count = 1; /* the host's to decide; nothing on a client breaks */
        m->blows = 1;
    }
    /* Who a name belongs to only once all are in: the game's own, or the table's. */
    for (int t = 0; t < THING_TYPES; t++) {
        if (!things[t].used) continue;
        int tool = things[t].tool;
        int known = tool == -1 || tool == AIR /* none, as the host keeps it */ || (tool > AIR && tool < BLOCK_TYPES) || (tool >= ITEM_BASE && tool < ITEM_END) || (tool >= 0 && tool < THING_TYPES && things[tool].used);
        if (!known) things[t].tool = -1;
        for (int u = 0; u < t; u++)
            if (things[u].used && !strcmp(things[u].name, things[t].name)) return 0;
    }
    static int32_t order[MAX_PALETTE];
    memcpy(order, p, (size_t)h.palette * sizeof(int32_t));
    p += (size_t)h.palette * sizeof(int32_t);
    for (int k = 0; k < h.palette; k++) {
        if (k < BASE_PALETTE ? order[k] != palette[k] : order[k] < 0 || order[k] >= THING_TYPES || !things[order[k]].used) return 0;
        for (int j = BASE_PALETTE; j < k; j++)
            if (order[j] == order[k]) return 0;
    }
    static UiRecipe made[MAX_RECIPES];
    int kept = 0;
    for (int k = 0; k < h.recipes; k++, p += sizeof(UiRecipe)) {
        UiRecipe r;
        memcpy(&r, p, sizeof r);
        int fine = net_mod_place(r.output, 0, h.palette) && r.count >= 1 && r.count <= 99 && net_mod_place(r.station, 1, h.palette) &&
                   net_mod_place(r.tool, 1, h.palette) && (r.machine == 0 || r.machine == 1) && r.note >= -1 && r.note < UI_NOTES &&
                   net_mod_place(r.input[0], 0, h.palette) && r.amount[0] >= 1 && r.amount[0] <= 99 &&
                   (r.input[1] == -1 ? r.amount[1] >= -1 && r.amount[1] <= 99 : net_mod_place(r.input[1], 0, h.palette) && r.amount[1] >= 1 && r.amount[1] <= 99);
        if (fine) made[kept++] = r;
    }
    /* It holds: the game's things become this host's. */
    mods_clear();
    memcpy(mod_things, things, sizeof mod_things);
    for (int k = BASE_PALETTE; k < h.palette; k++) palette[k] = order[k];
    palette_size = h.palette;
    memcpy(recipes, made, sizeof(UiRecipe) * (size_t)kept);
    recipe_count = kept;
    recipes_loaded = 1;
    mod_layers = h.layers;
    /* Until its picture comes, each layer is its thing's colour. */
    for (int t = 0; t < THING_TYPES; t++)
        for (int f = 0; f < 3 && mod_things[t].used && mod_things[t].kind == THING_BLOCK; f++) {
            int l = mod_things[t].layer[f] - LAYERS;
            if (l < 0) continue;
            uint32_t c = f == 0 || !mod_things[t].accent ? mod_things[t].color : mod_things[t].accent;
            for (int y = 0; y < 16; y++)
                for (int x = 0; x < 16; x++) {
                    mod_pixels[l][y][x][0] = (uint8_t)(c >> 16), mod_pixels[l][y][x][1] = (uint8_t)(c >> 8);
                    mod_pixels[l][y][x][2] = (uint8_t)c, mod_pixels[l][y][x][3] = (uint8_t)(c >> 24);
                }
        }
    net_mods.layers_got = 0;
    if (!mod_layers) net_mods.turn++; /* else once its pictures have all come */
    mod_sounds_clear();
    mod_sounds_told = 1;
    net_mods.sounds = h.sounds, net_mods.sounds_got = 0;
    printf("blocks: the host's mods: %d things, %d recipes, %d pictures to come\n", h.things, kept, h.layers);
    return 1;
}

/* A client takes one layer's picture: of a table it was told, the right
 * size. Returns whether it was taken. */
static int net_mod_layer_take(const uint8_t* data, size_t n) {
    int32_t l;
    if (n != sizeof l + NET_MOD_LAYER_BYTES) return 0;
    memcpy(&l, data, sizeof l);
    if (l < 0 || l >= mod_layers) return 0;
    memcpy(mod_pixels[l], data + sizeof l, NET_MOD_LAYER_BYTES);
    if (++net_mods.layers_got == mod_layers) net_mods.turn++;
    return 1;
}

/* A client takes one of the host's sounds: one the table told of, in its
 * place, under a name the game asks for, as long as it says and no longer
 * than a sound or all of them may be. Returns whether it was taken. */
static int net_mod_sound_take(const uint8_t* data, size_t n) {
    NetModSoundHead h;
    if (n < sizeof h) return 0;
    memcpy(&h, data, sizeof h);
    if (!mod_sounds_told || h.index != net_mods.sounds_got || h.index >= net_mods.sounds || h.length < 1 || h.length > NET_MOD_SOUND_MOST ||
        n != sizeof h + (size_t)h.length * 2 || !net_mod_sound_name_fits(h.name, sizeof h.name))
        return 0;
    for (int i = 0; i < mod_sound_count; i++)
        if (!strcmp(mod_sounds[i].name, h.name)) return 0; /* the same name twice */
    int16_t* samples = malloc((size_t)h.length * 2);
    if (!samples) return 0;
    memcpy(samples, data + sizeof h, (size_t)h.length * 2);
    if (!mod_sound_put(h.name, samples, h.length)) {
        free(samples);
        return 0;
    }
    if (++net_mods.sounds_got == net_mods.sounds) {
        net_mods.sound_turn++;
        printf("blocks: the host's mod sounds: %d, %zu KB\n", mod_sound_count, mod_sounds_bytes >> 10);
    }
    return 1;
}

/* The mods' things and the game's recipes, for an app whose own screens
 * show them (NativeGame.modsView, ModThings.kt reads it): a version byte
 * (1), the palette places that are the game's (int32), how many past them
 * (int32), then each of those: its thing number (int32), name (32 bytes),
 * labels (48 and 48: English, Portuguese), colour and accent (uint32
 * 0xAARRGGBB), kind (int32, THING_*); then how many recipes (int32) and
 * each as the game keeps it (UiRecipe, palette places). Returns the size
 * (at most MODS_VIEW_MOST). */
#define MODS_VIEW_MOST (9 + MAX_PALETTE * 144 + 4 + MAX_RECIPES * (int)sizeof(UiRecipe)) /* platform_android.c keeps 10240 */
_Static_assert(MODS_VIEW_MOST <= 10240, "platform_android.c's copy of mods_view");
static int mods_view(uint8_t* out) {
    int n = 0;
    out[n++] = 1;
    int32_t base = BASE_PALETTE, count = palette_size > BASE_PALETTE ? palette_size - BASE_PALETTE : 0;
    memcpy(out + n, &base, 4), n += 4;
    memcpy(out + n, &count, 4), n += 4;
    for (int p = BASE_PALETTE; p < palette_size; p++) {
        int32_t t = palette[p];
        const ModThing* m = t >= 0 && t < THING_TYPES ? &mod_things[t] : NULL;
        int32_t kind = m ? m->kind : THING_MATERIAL;
        uint32_t color = m ? m->color : 0xFF9A9A9Au, accent = m ? m->accent : 0;
        memcpy(out + n, &t, 4), n += 4;
        memset(out + n, 0, 32 + 96);
        if (m) {
            memcpy(out + n, m->name, 31);
            memcpy(out + n + 32, m->label[0], 47);
            memcpy(out + n + 80, m->label[1], 47);
        }
        n += 32 + 96;
        memcpy(out + n, &color, 4), n += 4;
        memcpy(out + n, &accent, 4), n += 4;
        memcpy(out + n, &kind, 4), n += 4;
    }
    int32_t made = recipes_loaded ? recipe_count : UI_RECIPES;
    memcpy(out + n, &made, 4), n += 4;
    memcpy(out + n, recipes_loaded ? recipes : ui_recipes, sizeof(UiRecipe) * (size_t)made), n += (int)sizeof(UiRecipe) * made;
    return n;
}

#if !defined(__clang__)
#pragma GCC diagnostic pop
#endif
