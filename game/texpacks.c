/* Wardlight: texture packs, a kind apart from mods: pictures only, no
 * scripts, no new blocks. The rules never see which pack is in use. This
 * part is the packs and their table, with nothing that draws: the network
 * reads and writes the table too (net.c includes it, and so the server,
 * which does not draw, has it). What puts a table on the GPU, and the
 * exporter, are texpacks_draw.c.
 *
 * Each world has a folder of packs beside its mods: <save>.textures/ (or
 * WARDLIGHT_TEXTURES), one folder per pack, in name order. A pack is:
 *
 *   pack.txt       name = ..., author = ..., version = ..., resolution = 16,
 *                  32, 64 or 128 (16 if not given), one per line
 *   <name>.png     square pictures of that resolution, named as
 *                  texture_names below: a block's name (block_names in
 *                  mods.c), with _top, _side, _bottom or _front when its
 *                  faces differ; a mod's block by its own name, the same way.
 *
 * A picture a pack does not have stays the game's; one that is not a PNG
 * of the pack's resolution stays the game's too, with a line in the log.
 * The pictures go to the GPU at the pack's resolution as far as the graphics
 * quality allows (Light 16, Medium 32, Fine the pack's), made smaller when
 * read; the GPU's layers are all one size, so the game's own pictures and
 * the mods' are made larger to it, pixel by pixel. Playing alone, the
 * player picks the pack (SharedIo.texture_pack: 0 the game's, k the k-th in
 * name order), kept for the world in <packs>/.chosen; playing together
 * each player picks one of the host's, which is sent as the table below,
 * already as wide as that player's quality shows (net.c), and kept for
 * each server. Switching sends the layers to the GPU again: the chunks are
 * not meshed again.
 *
 * WARDLIGHT_EXPORT_TEXTURES=<dir> writes the game's own pictures there as a
 * pack, with spoilers.txt listing the story's (tools/export_textures.sh). */

#ifndef TEX
#define TEX 16 /* the game's own pictures (textures.c) */
#endif
#define MAX_TEXTURE_PACKS 32
#define PACK_TEXTURES (LAYERS + MAX_MOD_LAYERS)
#define PACK_RESOLUTION_MOST 128

/* Whether r is a resolution a pack may have. */
static int pack_resolution_fits(int r) { return r == 16 || r == 32 || r == 64 || r == 128; }

/* The name of each base layer in a pack, and whether it gives away the
 * story (the lab, the portals, the Altamar's stations, the other side):
 * those are left out of the public mods repository. NULL: a layer packs do
 * not replace (a portal's doorway in its eight colours, the sign's
 * letters). Grass's bottom is dirt, a roof's planks, a beacon's top stone
 * bricks, a laboratory bench's bottom stone and a stove's bottom its side. */
static const struct {
    const char* name;
    int spoiler;
} texture_names[LAYERS] = {
    [T_GRASS_TOP] = {"grass_top", 0}, [T_GRASS_SIDE] = {"grass_side", 0}, [T_DIRT] = {"dirt", 0}, [T_STONE] = {"stone", 0},
    [T_SAND] = {"sand", 0}, [T_WOOD_SIDE] = {"wood_side", 0}, [T_WOOD_TOP] = {"wood_top", 0}, [T_LEAVES] = {"leaves", 0},
    [T_WATER] = {"water", 0}, [T_PLANKS] = {"planks", 0}, [T_STONE_BRICKS] = {"stone_bricks", 0}, [T_BRICKS] = {"bricks", 0},
    [T_GLASS] = {"glass", 0}, [T_ROOF] = {"roof", 0}, [T_PLASTER] = {"plaster", 0}, [T_LAMP] = {"lamp", 0},
    [T_BEACON_OFF] = {"beacon_off", 0}, [T_BEACON_ON] = {"beacon_on", 0}, [T_SHADE] = {"shade", 1},
    [T_KILN] = {"kiln", 0}, [T_KILN_FRONT] = {"kiln_front", 0}, [T_STOVE_TOP] = {"stove_top", 0},
    [T_STOVE_SIDE] = {"stove_side", 0}, [T_CHEST_SIDE] = {"chest_side", 0}, [T_CHEST_FRONT] = {"chest_front", 0},
    [T_CHEST_TOP] = {"chest_top", 0}, [T_BENCH_TOP] = {"lab_bench_top", 1}, [T_BENCH_SIDE] = {"lab_bench_side", 1},
    [T_BENCH_FRONT] = {"lab_bench_front", 1}, [T_BENCH_FRONT_ON] = {"lab_bench_on_front", 1},
    [T_WORKBENCH_TOP] = {"workbench_top", 0}, [T_WORKBENCH_SIDE] = {"workbench_side", 0}, [T_PORTAL_SIDE] = {"portal", 1},
    [T_CONCRETE] = {"concrete", 1}, [T_METAL] = {"metal", 1}, [T_COT_TOP] = {"cot_top", 1}, [T_COT_SIDE] = {"cot_side", 1},
    [T_LIT_WINDOW] = {"lit_window", 1}, [T_LAMPPOST] = {"lamppost", 0},
    [T_SHARDS] = {"shard_pile", 1}, [T_COAL_STONE] = {"coal_stone", 0}, [T_LUME] = {"lume", 0},
};

/* The packs of this world, in name order. */
typedef struct {
    char folder[1100];
    char dir[64];     /* the folder's own name: what the settings keep */
    char name[48], author[48], version[24];
    int resolution; /* 16, 32, 64 or 128 */
    int textures;   /* the pictures it has of that size, named for a layer (what a host lists) */
} TexturePackInfo;
static TexturePackInfo texture_packs[MAX_TEXTURE_PACKS];
static int texture_pack_count;

/* The pack in use, as a table by name: what a host would send to the
 * players who join it (net.c, session A), each picture under its name, so
 * that a player whose game has other layers still puts each where it goes
 * (texture_layer), at the pack's own resolution, so that each player makes
 * it as small as their graphics quality wants (texture_pack_show; a host,
 * texture_reduce for each player). count 0: the game's own pictures. */
typedef struct {
    char name[32];
    uint8_t* px; /* resolution x resolution RGBA, rows from the top (malloc) */
} PackTexture;
typedef struct {
    char pack[48], author[48], version[24];
    int resolution; /* of every picture in it: 16, 32, 64 or 128 */
    int count;
    PackTexture tex[PACK_TEXTURES];
} TextureTable;
static TextureTable texture_table; /* the pack this screen shows */
static int texture_pack_saved;    /* the world's choice, from <packs>/.chosen */
static char texture_packs_dir[1024]; /* where the world's packs are */

/* The name of layer l in a pack (out, at least 40 bytes), or 0 if packs do
 * not replace it. A mod's block layers go by its name (with _top, _side,
 * _bottom when its faces differ). */
static int texture_name(int l, char* out, size_t size) {
    if (l < LAYERS) {
        if (!texture_names[l].name) return 0;
        snprintf(out, size, "%s", texture_names[l].name);
        return 1;
    }
    for (int t = 0; t < THING_TYPES; t++) {
        if (!is_mod_block(t)) continue;
        const int* k = mod_things[t].layer;
        int same = k[0] == k[1] && k[1] == k[2];
        static const char* const faces[3] = {"_top", "_side", "_bottom"};
        for (int f = 0; f < 3; f++)
            if (k[f] == l) {
                snprintf(out, size, "%s%s", mod_things[t].name, same ? "" : faces[f]);
                return 1;
            }
    }
    return 0;
}

/* The layer a pack's picture name stands for, or -1: for a table that
 * came from elsewhere (a host's, net.c), whose names may not all be this
 * game's. */
static int texture_layer(const char* name) {
    char own[64];
    for (int l = 0; l < LAYERS + mod_layers; l++)
        if (texture_name(l, own, sizeof own) && !strcmp(own, name)) return l;
    return -1;
}

/* Text from pack.txt as the screens can show it: printable, cut to size. */
static void pack_text(char* out, size_t size, const char* in) {
    size_t n = 0;
    for (; *in && *in != '\r' && *in != '\n' && n + 1 < size; in++)
        if ((unsigned char)*in >= 0x20 && *in != 0x7f) out[n++] = *in;
    while (n && out[n - 1] == ' ') n--;
    out[n] = 0;
}

static int texture_pack_by_dir_find(const char* dir);

static int texture_pack_cmp(const void* a, const void* b) {
    return strcmp(((const TexturePackInfo*)a)->dir, ((const TexturePackInfo*)b)->dir);
}

/* Finds the world's packs (none for a game joined or hosted: the others
 * could not show them yet). */
static void texture_packs_find(const char* save_path) {
    char* dir = texture_packs_dir;
    texture_pack_count = 0;
    dir[0] = 0;
    const char* env = getenv("WARDLIGHT_TEXTURES");
    if (env) snprintf(dir, sizeof texture_packs_dir, "%s", env);
    else if (save_path) snprintf(dir, sizeof texture_packs_dir, "%s.textures", save_path);
    else return;
    DIR* d = opendir(dir);
    if (!d) return;
    struct dirent* e;
    while ((e = readdir(d)) && texture_pack_count < MAX_TEXTURE_PACKS) {
        if (e->d_name[0] == '.' || strlen(e->d_name) >= sizeof texture_packs[0].dir) continue;
        TexturePackInfo* p = &texture_packs[texture_pack_count];
        memset(p, 0, sizeof *p);
        snprintf(p->folder, sizeof p->folder, "%.1000s/%.63s", dir, e->d_name);
        struct stat st;
        if (stat(p->folder, &st) != 0 || !S_ISDIR(st.st_mode)) continue;
        snprintf(p->dir, sizeof p->dir, "%.63s", e->d_name);
        snprintf(p->name, sizeof p->name, "%.47s", e->d_name);
        p->resolution = TEX;
        char path[1200], line[256];
        snprintf(path, sizeof path, "%s/pack.txt", p->folder);
        FILE* f = fopen(path, "r");
        if (!f) printf("blocks: texture pack %s has no pack.txt\n", e->d_name);
        while (f && fgets(line, sizeof line, f)) {
            char* eq = strchr(line, '=');
            if (!eq) continue;
            *eq = 0;
            char key[32];
            pack_text(key, sizeof key, line);
            const char* value = eq + 1;
            while (*value == ' ') value++;
            if (!strcmp(key, "name")) pack_text(p->name, sizeof p->name, value);
            else if (!strcmp(key, "author")) pack_text(p->author, sizeof p->author, value);
            else if (!strcmp(key, "version")) pack_text(p->version, sizeof p->version, value);
            else if (!strcmp(key, "resolution")) {
                int r = atoi(value);
                if (r == 16 || r == 32 || r == 64 || r == 128) p->resolution = r;
                else printf("blocks: texture pack %s: resolution %d is not 16, 32, 64 or 128; 16 it is\n", e->d_name, r);
            }
        }
        if (f) fclose(f);
        if (!p->name[0]) snprintf(p->name, sizeof p->name, "%.47s", e->d_name);
        for (int l = 0; l < LAYERS + mod_layers; l++) { /* what it has, by size only: nothing is decoded yet */
            char name[64], png[1200];
            int w = 0, h = 0, n = 0;
            if (texture_name(l, name, sizeof name) && snprintf(png, sizeof png, "%s/%s.png", p->folder, name) > 0 &&
                stbi_info(png, &w, &h, &n) && w == p->resolution && h == p->resolution)
                p->textures++;
        }
        texture_pack_count++;
    }
    closedir(d);
    qsort(texture_packs, (size_t)texture_pack_count, sizeof texture_packs[0], texture_pack_cmp);
    printf("blocks: %d texture packs\n", texture_pack_count);
    texture_pack_saved = 0;
    char path[1100], chosen[64] = "";
    snprintf(path, sizeof path, "%s/.chosen", dir);
    FILE* f = fopen(path, "r");
    if (f) {
        if (fgets(chosen, sizeof chosen, f)) chosen[strcspn(chosen, "\r\n")] = 0;
        fclose(f);
        texture_pack_saved = texture_pack_by_dir_find(chosen);
    }
}

/* Keeps the world's choice (its folder name, or nothing for the game's own). */
static void texture_pack_keep(int k) {
    if (!texture_packs_dir[0] || k == texture_pack_saved) return;
    char path[1100];
    snprintf(path, sizeof path, "%s/.chosen", texture_packs_dir);
    FILE* f = fopen(path, "w");
    if (!f) return;
    fprintf(f, "%s\n", k >= 1 && k <= texture_pack_count ? texture_packs[k - 1].dir : "");
    fclose(f);
    texture_pack_saved = k;
}

/* The pack whose folder is named so, as SharedIo.texture_pack counts (0: none). */
static int texture_pack_by_dir_find(const char* dir) {
    for (int i = 0; i < texture_pack_count; i++)
        if (!strcmp(texture_packs[i].dir, dir)) return i + 1;
    return 0;
}

/* Lets go of a table's pictures. */
static void texture_table_free(TextureTable* t) {
    for (int i = 0; i < t->count; i++) free(t->tex[i].px);
    memset(t, 0, sizeof *t);
}

/* Lets go of the pictures this screen shows. */
static void texture_table_clear(void) { texture_table_free(&texture_table); }

/* A picture of from x from pixels made to x to (to divides from): each
 * pixel the mean of the square it covers, its colour weighted by alpha, so
 * that the clear pixels at a leaf's or a pane's edge do not darken it. */
static void texture_reduce(const uint8_t* src, int from, uint8_t* dst, int to) {
    int k = from / to;
    for (int y = 0; y < to; y++)
        for (int x = 0; x < to; x++) {
            unsigned long sum[3] = {0, 0, 0}, alpha = 0;
            for (int j = 0; j < k; j++)
                for (int i = 0; i < k; i++) {
                    const uint8_t* p = src + (((size_t)(y * k + j) * from) + (size_t)(x * k + i)) * 4;
                    for (int c = 0; c < 3; c++) sum[c] += (unsigned long)p[c] * p[3];
                    alpha += p[3];
                }
            uint8_t* d = dst + ((size_t)y * to + x) * 4;
            for (int c = 0; c < 3; c++) d[c] = alpha ? (uint8_t)((sum[c] + alpha / 2) / alpha) : 0;
            d[3] = (uint8_t)((alpha + (unsigned long)(k * k) / 2) / (unsigned long)(k * k));
        }
}

/* Reads pack k (1-based) into t at its own resolution, made smaller to
 * most if it is wider (most: a resolution): a picture for every layer name
 * it has; the rest stay the game's. */
static void texture_table_read(TextureTable* t, int k, int most) {
    texture_table_free(t);
    if (k < 1 || k > texture_pack_count) return;
    const TexturePackInfo* p = &texture_packs[k - 1];
    int r = p->resolution, to = r > most ? most : r;
    snprintf(t->pack, sizeof t->pack, "%s", p->name);
    snprintf(t->author, sizeof t->author, "%s", p->author);
    snprintf(t->version, sizeof t->version, "%s", p->version);
    t->resolution = to;
    for (int l = 0; l < LAYERS + mod_layers && t->count < PACK_TEXTURES; l++) {
        char name[64], path[1200];
        if (!texture_name(l, name, sizeof name)) continue;
        snprintf(path, sizeof path, "%s/%s.png", p->folder, name);
        if (access(path, R_OK) != 0) continue;
        int w = 0, h = 0, n = 0;
        /* The size first: a picture of any other size is never decoded. */
        if (!stbi_info(path, &w, &h, &n)) {
            printf("blocks: texture pack %s: %s.png could not be read; the game's stays\n", p->dir, name);
            continue;
        }
        if (w != r || h != r) {
            printf("blocks: texture pack %s: %s.png is %dx%d, not %dx%d; the game's stays\n", p->dir, name, w, h, r, r);
            continue;
        }
        unsigned char* data = stbi_load(path, &w, &h, &n, 4);
        uint8_t* px = data && w == r && h == r ? malloc((size_t)to * to * 4) : NULL;
        if (!px) {
            printf("blocks: texture pack %s: %s.png could not be read; the game's stays\n", p->dir, name);
            stbi_image_free(data);
            continue;
        }
        if (to == r) memcpy(px, data, (size_t)r * r * 4);
        else texture_reduce(data, r, px, to);
        stbi_image_free(data);
        PackTexture* pt = &t->tex[t->count++];
        snprintf(pt->name, sizeof pt->name, "%.31s", name);
        pt->px = px;
    }
}

/* Reads pack k (1-based) into texture_table, at its own resolution. */
static void texture_table_load(int k) { texture_table_read(&texture_table, k, PACK_RESOLUTION_MOST); }
