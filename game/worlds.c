/* Wardlight: the player's worlds on a PC, kept in one folder the way the
 * phone's app keeps them (BlocksWorlds.kt): for each world its save
 * (<id>.hpw, written by save.c) and a small file of what it was made with
 * (<id>.properties: its name, size, seed and the choices of world_options.c),
 * in the same form as the phone's, so a world can go from one to the other.
 * A name is kept as ASCII with \uXXXX for any other letter, as Java's
 * Properties writes it.
 *
 * No drawing here (title.c draws the screens), and nothing of the rules:
 * the tests build it alone. */

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#ifndef _WIN32
#include <unistd.h>
#endif

#define WORLDS_MOST 64
#define WORLD_NAME 32 /* letters, as BlocksWorlds.MAX_NAME */
#define WORLD_PROPS 24
#define WORLD_PATH 4200

typedef struct {
    char key[24];
    char value[200]; /* UTF-8 */
} WorldProp;

typedef struct {
    char id[40];
    char name[WORLD_NAME * 4 + 1]; /* UTF-8 */
    long long last;                /* seconds since 1970: last played, or made */
    long long size;                /* the save's bytes */
    int creative, peaceful;
} WorldEntry;

static char worlds_dir[WORLD_PATH];

static int worlds_mkdir(const char* path) {
#ifdef _WIN32
    return win_mkdir(path);
#else
    return mkdir(path, 0755);
#endif
}

/* An id as the phone makes them: "w", the milliseconds, then x's. */
static int world_id_ok(const char* id) {
    if (id[0] != 'w' || !(id[1] >= '0' && id[1] <= '9')) return 0;
    const char* c = id + 1;
    while (*c >= '0' && *c <= '9') c++;
    while (*c == 'x') c++;
    return *c == 0 && c - id < 40;
}

static void world_file(char* out, size_t size, const char* id, const char* ending) {
    snprintf(out, size, "%.4000s/%.39s%.20s", worlds_dir, id, ending);
}

/* ---- The properties file ---- */

/* One value read back: \uXXXX into UTF-8, \x into x. */
static void prop_unescape(const char* in, char* out, size_t size) {
    size_t n = 0;
    for (const char* c = in; *c && n + 4 < size; c++) {
        if (*c != '\\') {
            out[n++] = *c;
            continue;
        }
        c++;
        if (!*c) break;
        if (*c == 'u') {
            unsigned u = 0;
            int k = 0;
            for (; k < 4 && c[1 + k]; k++) {
                char h = c[1 + k];
                u = u * 16 + (unsigned)(h >= '0' && h <= '9' ? h - '0' : h >= 'a' && h <= 'f' ? h - 'a' + 10 : h >= 'A' && h <= 'F' ? h - 'A' + 10 : 0);
            }
            c += k;
            if (u < 0x80) out[n++] = (char)u;
            else if (u < 0x800) {
                out[n++] = (char)(0xC0 | u >> 6);
                out[n++] = (char)(0x80 | (u & 0x3F));
            } else {
                out[n++] = (char)(0xE0 | u >> 12);
                out[n++] = (char)(0x80 | ((u >> 6) & 0x3F));
                out[n++] = (char)(0x80 | (u & 0x3F));
            }
        } else out[n++] = *c == 'n' ? '\n' : *c == 't' ? '\t' : *c;
    }
    out[n] = 0;
}

/* One value written: printable ASCII as it is (with \ = : # ! escaped),
 * any other letter as \uXXXX. */
static void prop_escape(FILE* f, const char* v) {
    const unsigned char* c = (const unsigned char*)v;
    while (*c) {
        unsigned u = *c;
        int len = u < 0x80 ? 1 : (u & 0xE0) == 0xC0 ? 2 : (u & 0xF0) == 0xE0 ? 3 : 4;
        if (len == 2 && c[1]) u = (u & 0x1F) << 6 | (c[1] & 0x3F);
        else if (len == 3 && c[1] && c[2]) u = (u & 0x0F) << 12 | (c[1] & 0x3F) << 6 | (c[2] & 0x3F);
        else if (len == 4) u = '?'; /* beyond the first plane: Java would write two; a name has no need */
        if (u == '\\' || u == '=' || u == ':' || u == '#' || u == '!') fprintf(f, "\\%c", (char)u);
        else if (u >= 32 && u < 127) fputc((int)u, f);
        else fprintf(f, "\\u%04X", u & 0xFFFF);
        for (int k = 0; k < len && *c; k++) c++;
    }
}

static int props_read(const char* path, WorldProp* props, int most) {
    FILE* f = fopen(path, "r");
    if (!f) return -1;
    char line[512];
    int n = 0;
    while (n < most && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        const char* c = line;
        while (*c == ' ' || *c == '\t') c++;
        if (!*c || *c == '#' || *c == '!') continue;
        char raw_key[64];
        size_t k = 0;
        while (*c && *c != '=' && *c != ':' && *c != ' ' && k + 1 < sizeof raw_key) {
            if (*c == '\\' && c[1]) c++;
            raw_key[k++] = *c++;
        }
        raw_key[k] = 0;
        while (*c == ' ' || *c == '\t') c++;
        if (*c == '=' || *c == ':') c++;
        while (*c == ' ' || *c == '\t') c++;
        snprintf(props[n].key, sizeof props[n].key, "%.23s", raw_key);
        prop_unescape(c, props[n].value, sizeof props[n].value);
        n++;
    }
    fclose(f);
    return n;
}

static const char* prop_get(const WorldProp* props, int n, const char* key) {
    for (int i = 0; i < n; i++)
        if (!strcmp(props[i].key, key)) return props[i].value;
    return NULL;
}

/* Written beside and then put in place, so a crash never leaves half a file. */
static int props_write(const char* path, const WorldProp* props, int n) {
    char tmp[WORLD_PATH + 8];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE* f = fopen(tmp, "w");
    if (!f) return 0;
    fprintf(f, "#Wardlight world\n");
    for (int i = 0; i < n; i++) {
        fprintf(f, "%s=", props[i].key);
        prop_escape(f, props[i].value);
        fputc('\n', f);
    }
    int ok = fclose(f) == 0;
    if (!ok || replace_file(tmp, path) != 0) {
        remove(tmp);
        return 0;
    }
    return 1;
}

static void prop_set(WorldProp* props, int* n, int most, const char* key, const char* value) {
    for (int i = 0; i < *n; i++)
        if (!strcmp(props[i].key, key)) {
            snprintf(props[i].value, sizeof props[i].value, "%s", value);
            return;
        }
    if (*n >= most) return;
    snprintf(props[*n].key, sizeof props[*n].key, "%s", key);
    snprintf(props[*n].value, sizeof props[*n].value, "%s", value);
    (*n)++;
}

/* ---- The worlds ---- */

static long long file_seconds(const char* path, long long* size) {
    struct stat st;
    if (stat(path, &st) != 0) return -1;
    if (size) *size = (long long)st.st_size;
    return (long long)st.st_mtime;
}

static int world_entry_cmp(const void* a, const void* b) {
    long long x = ((const WorldEntry*)a)->last, y = ((const WorldEntry*)b)->last;
    return x < y ? 1 : x > y ? -1 : strcmp(((const WorldEntry*)a)->id, ((const WorldEntry*)b)->id);
}

/* The worlds in the folder, the last played first. Returns how many. */
static int worlds_list(WorldEntry* out, int most) {
    DIR* d = opendir(worlds_dir);
    if (!d) return 0;
    int n = 0;
    for (struct dirent* e; n < most && (e = readdir(d));) {
        size_t len = strlen(e->d_name);
        if (len < 12 || strcmp(e->d_name + len - 11, ".properties")) continue;
        WorldEntry* w = &out[n];
        memset(w, 0, sizeof *w);
        snprintf(w->id, sizeof w->id, "%.*s", (int)(len - 11), e->d_name);
        if (!world_id_ok(w->id)) continue;
        char path[WORLD_PATH];
        WorldProp props[WORLD_PROPS];
        world_file(path, sizeof path, w->id, ".properties");
        int k = props_read(path, props, WORLD_PROPS);
        if (k < 0) continue;
        const char* name = prop_get(props, k, "name");
        snprintf(w->name, sizeof w->name, "%.128s", name && name[0] ? name : w->id);
        const char* v = prop_get(props, k, "creative");
        w->creative = v ? !strcmp(v, "true") : 1; /* as the phone: a world from before the choice is creative */
        v = prop_get(props, k, "peaceful");
        w->peaceful = v && !strcmp(v, "true");
        v = prop_get(props, k, "created");
        long long made = v ? atoll(v) / 1000 : file_seconds(path, NULL);
        world_file(path, sizeof path, w->id, ".hpw");
        long long played = file_seconds(path, &w->size);
        w->last = played >= 0 ? played : made;
        n++;
    }
    closedir(d);
    qsort(out, (size_t)n, sizeof *out, world_entry_cmp);
    return n;
}

static long long worlds_millis(void) { return (long long)time(NULL) * 1000; }

/* A new id, one no world in the folder has. */
static void worlds_new_id(char* id, size_t size) {
    snprintf(id, size, "w%lld", worlds_millis());
    char path[WORLD_PATH];
    for (;;) {
        world_file(path, sizeof path, id, ".properties");
        FILE* f = fopen(path, "r");
        if (!f) break;
        fclose(f);
        size_t n = strlen(id);
        if (n + 2 >= size) break;
        id[n] = 'x';
        id[n + 1] = 0;
    }
}

/* A name as the phone keeps it: trimmed, at most WORLD_NAME letters, never empty. */
static void world_name_clean(const char* in, char* out, size_t size, const char* fallback) {
    while (*in == ' ') in++;
    size_t n = 0, letters = 0;
    for (const unsigned char* c = (const unsigned char*)in; *c && letters < WORLD_NAME && n + 5 < size;) {
        int len = *c < 0x80 ? 1 : (*c & 0xE0) == 0xC0 ? 2 : (*c & 0xF0) == 0xE0 ? 3 : 4;
        if (*c < 32) { c++; continue; }
        for (int k = 0; k < len && *c; k++) out[n++] = (char)*c++;
        letters++;
    }
    while (n > 0 && out[n - 1] == ' ') n--;
    out[n] = 0;
    if (!n) snprintf(out, size, "%s", fallback);
}

/* Makes a world's file (the save comes when it is first played). props has
 * its choices (world_options.c); the name, seed and time are added here.
 * Returns 1 and its id. */
static int worlds_create(const char* name, WorldProp* props, int n, unsigned seed, char* id, size_t id_size) {
    worlds_mkdir(worlds_dir);
    worlds_new_id(id, id_size);
    char v[32], path[WORLD_PATH];
    prop_set(props, &n, WORLD_PROPS, "name", name);
    snprintf(v, sizeof v, "%u", seed % 1000000u);
    prop_set(props, &n, WORLD_PROPS, "seed", v);
    snprintf(v, sizeof v, "%lld", worlds_millis());
    prop_set(props, &n, WORLD_PROPS, "created", v);
    world_file(path, sizeof path, id, ".properties");
    return props_write(path, props, n);
}

/* Removes a folder and all it holds (a world's mods and texture packs). */
static void remove_tree(const char* path) {
    DIR* d = opendir(path);
    if (!d) {
        remove(path);
        return;
    }
    for (struct dirent* e; (e = readdir(d));) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char inner[WORLD_PATH];
        snprintf(inner, sizeof inner, "%s/%s", path, e->d_name);
        struct stat st;
        if (stat(inner, &st) == 0 && S_ISDIR(st.st_mode)) remove_tree(inner);
        else remove(inner);
    }
    closedir(d);
    rmdir(path);
}

/* What lies beside a world's save, by the same names the phone uses. */
static const char* const world_files[] = {".hpw", ".hpw.tmp", ".hpw.unreadable", ".hpw.old", ".hpw.old.tmp",
                                          ".hpw.thumb", ".hpw.thumb.tmp", ".hpw.hotbar", ".properties.tmp"};

/* Deletes a world for good: its save, what lies beside it, its file last. */
static void worlds_delete(const char* id) {
    if (!world_id_ok(id)) return;
    char path[WORLD_PATH];
    for (size_t i = 0; i < sizeof world_files / sizeof *world_files; i++) {
        world_file(path, sizeof path, id, world_files[i]);
        remove(path);
    }
    world_file(path, sizeof path, id, ".hpw.mods");
    remove_tree(path);
    world_file(path, sizeof path, id, ".hpw.textures");
    remove_tree(path);
    world_file(path, sizeof path, id, ".properties");
    remove(path);
}

/* The one world a PC kept before there were several (old, its save:
 * <data>/world.hpw) moves into the folder as a world like the others,
 * named name, with the choices it was played with (the simple cold, fire
 * that stays). Returns 1 if it moved. Nothing of it is lost: what lay
 * beside it moves too, and the save is moved, never rewritten. */
static int worlds_take_old(const char* old, const char* name) {
    FILE* f = fopen(old, "rb");
    if (!f) return 0;
    fclose(f);
    worlds_mkdir(worlds_dir);
    char id[40], to[WORLD_PATH], from[WORLD_PATH];
    worlds_new_id(id, sizeof id);
    WorldProp props[WORLD_PROPS];
    int n = 0;
    char v[32];
    prop_set(props, &n, WORLD_PROPS, "name", name);
    prop_set(props, &n, WORLD_PROPS, "chunks", "16");
    prop_set(props, &n, WORLD_PROPS, "seed", "0"); /* the save keeps its own */
    snprintf(v, sizeof v, "%lld", worlds_millis());
    prop_set(props, &n, WORLD_PROPS, "created", v);
    prop_set(props, &n, WORLD_PROPS, "creative", "false");
    prop_set(props, &n, WORLD_PROPS, "peaceful", "false");
    prop_set(props, &n, WORLD_PROPS, "cold", "simple");
    prop_set(props, &n, WORLD_PROPS, "fire_spreads", "false");
    prop_set(props, &n, WORLD_PROPS, "society", "");
    world_file(to, sizeof to, id, ".hpw");
    if (replace_file(old, to) != 0) return 0;
    static const char* const beside[] = {".old", ".thumb", ".hotbar", ".mods", ".textures"};
    for (size_t i = 0; i < sizeof beside / sizeof *beside; i++) {
        snprintf(from, sizeof from, "%s%s", old, beside[i]);
        world_file(to, sizeof to, id, ".hpw");
        snprintf(to + strlen(to), sizeof to - strlen(to), "%s", beside[i]);
        replace_file(from, to); /* missing: nothing to move */
    }
    world_file(to, sizeof to, id, ".properties");
    return props_write(to, props, n);
}
