/* Wardlight: the choices a world is made with, in one list. Each is one
 * line of world_options[]: where it shows (a category), its name and what
 * each value does, the value of each ready-made mode (Clássico,
 * Sobrevivência dura, Criativo), whether it can change once the world is
 * made, and what the game reads of it (a word in the world's file,
 * worlds.c, and the environment the rules read when the world opens). A
 * session that makes a new choice adds a line here (and the strings): the
 * screens that make a world draw it from this list.
 *
 * Today the PC's screens (title.c) draw it; the phone's app has its own
 * (BlocksHomeScreen.kt) until it reads this list too. */

enum { WOPT_WORLD, WOPT_COLD, WOPT_FIRE, WOPT_BUILD, WOPT_SOCIETY, WOPT_CREATURES, WOPT_TOGETHER, WOPT_CATEGORIES };
static const int wopt_category_names[WOPT_CATEGORIES] = {STR_blocks_wopt_world, STR_blocks_wopt_cold, STR_blocks_wopt_fire,
                                                         STR_blocks_wopt_build, STR_blocks_wopt_society,
                                                         STR_blocks_wopt_creatures, STR_blocks_wopt_together};

enum { PRESET_CLASSIC, PRESET_HARD, PRESET_CREATIVE, PRESETS };
static const int preset_names[PRESETS] = {STR_blocks_preset_classic, STR_blocks_preset_hard, STR_blocks_preset_creative};
static const int preset_hints[PRESETS] = {STR_blocks_preset_classic_hint, STR_blocks_preset_hard_hint, STR_blocks_preset_creative_hint};

#define WOPT_VALUES 4
typedef struct {
    const char* key;  /* in the world's file; a part of the society's: "society" and its own word */
    const char* part; /* the word in the society's line ("ask=0 people=12 ..."), or NULL */
    int category, name, hint; /* hint: said under it whatever the value (or 0) */
    int count;
    const char* values[WOPT_VALUES]; /* as the file keeps them */
    int labels[WOPT_VALUES], hints[WOPT_VALUES];
    const char* env; /* what the rules read (NULL: the line of the society) */
    const char* env_values[WOPT_VALUES]; /* NULL: the variable is not set */
    signed char preset[PRESETS]; /* the value of each mode */
    unsigned char locked;   /* only when the world is made */
    unsigned char survival; /* only shown out of creative */
} WorldOption;

static const WorldOption world_options[] = {
    {"chunks", NULL, WOPT_WORLD, STR_blocks_world_size, STR_blocks_world_size_hint, 3, {"8", "16", "24"},
     {STR_blocks_size_small, STR_blocks_size_medium, STR_blocks_size_large}, {0}, "WARDLIGHT_CHUNKS", {"8", "16", "24"},
     {1, 1, 1}, 1, 0},
    {"creative", NULL, WOPT_WORLD, STR_blocks_creative, 0, 2, {"false", "true"}, {STR_blocks_off, STR_blocks_on},
     {STR_blocks_creative_off, STR_blocks_creative_on}, "WARDLIGHT_CREATIVE", {NULL, "1"}, {0, 0, 1}, 1, 0},
    {"cold", NULL, WOPT_COLD, STR_blocks_cold, 0, 3, {"temperature", "simple", "off"},
     {STR_blocks_cold_temperature, STR_blocks_cold_simple, STR_blocks_cold_off},
     {STR_blocks_cold_temperature_hint, STR_blocks_cold_simple_hint, STR_blocks_cold_off_hint}, "WARDLIGHT_COLD",
     {"temperature", "simple", "off"}, {1, 0, 2}, 0, 1},
    {"fire_spreads", NULL, WOPT_FIRE, STR_blocks_fire_spreads, 0, 2, {"false", "true"}, {STR_blocks_off, STR_blocks_on},
     {STR_blocks_fire_spreads_off, STR_blocks_fire_spreads_on}, "WARDLIGHT_FIRE", {NULL, "spreads"}, {0, 1, 0}, 0, 1},
    /* Kilns and stoves burn what they are fed (laws.c, laws_feed) instead of being always hot; a world made
     * before this line has no word for it and stays as it was. */
    {"furnaces_burn", NULL, WOPT_FIRE, STR_blocks_furnaces_burn, 0, 2, {"false", "true"}, {STR_blocks_off, STR_blocks_on},
     {STR_blocks_furnaces_burn_off, STR_blocks_furnaces_burn_on}, "WARDLIGHT_FURNACES", {NULL, "burn"}, {1, 1, 0}, 0, 1},
    {"parts_fixed", NULL, WOPT_BUILD, STR_blocks_parts_fixed, 0, 2, {"false", "true"}, {STR_blocks_off, STR_blocks_on},
     {STR_blocks_parts_fixed_off, STR_blocks_parts_fixed_on}, "WARDLIGHT_PARTS", {NULL, "fixed"}, {0, 0, 0}, 0, 0},
    {"society", "ask", WOPT_SOCIETY, STR_blocks_society_ask, 0, 3, {"0", "1", "2"},
     {STR_blocks_society_ask_suggest, STR_blocks_society_ask_bargain, STR_blocks_society_ask_command}, {0}, NULL, {0},
     {0, 0, 0}, 1, 1},
    {"society", "people", WOPT_SOCIETY, STR_blocks_society_villages, 0, 4, {"0", "8", "12", "20"},
     {STR_blocks_society_villages_none, STR_blocks_society_villages_small, STR_blocks_society_villages_normal,
      STR_blocks_society_villages_big}, {0}, NULL, {0}, {2, 2, 2}, 1, 1},
    {"society", "election", WOPT_SOCIETY, STR_blocks_society_election, 0, 3, {"10", "20", "40"},
     {STR_blocks_society_days_10, STR_blocks_society_days_20, STR_blocks_society_days_40}, {0}, NULL, {0}, {1, 1, 1}, 1, 1},
    {"society", "lots", WOPT_SOCIETY, STR_blocks_society_lots, 0, 3, {"4", "8", "16"},
     {STR_blocks_society_lots_4, STR_blocks_society_lots_8, STR_blocks_society_lots_16}, {0}, NULL, {0}, {1, 1, 1}, 1, 1},
    {"society", "far", WOPT_SOCIETY, STR_blocks_society_works_far, STR_blocks_society_hint, 3, {"0", "1", "2"},
     {STR_blocks_society_works_far_game, STR_blocks_society_works_far_wait, STR_blocks_society_works_far_put}, {0}, NULL,
     {0}, {0, 0, 0}, 1, 1},
    {"peaceful", NULL, WOPT_CREATURES, STR_blocks_peaceful, 0, 2, {"false", "true"}, {STR_blocks_off, STR_blocks_on},
     {STR_blocks_peaceful_off, STR_blocks_peaceful_on}, "WARDLIGHT_PEACEFUL", {NULL, "1"}, {0, 0, 1}, 1, 1},
};
#define WORLD_OPTIONS ((int)(sizeof world_options / sizeof *world_options))

/* The choices (an index into each option's values) as a world's file
 * keeps them: the society's parts joined in one line ("" in creative, as
 * the phone does). Returns how many props. */
static int world_options_props(const int* chosen, WorldProp* props, int most) {
    int n = 0, creative = 0;
    char society[160] = "";
    for (int i = 0; i < WORLD_OPTIONS; i++)
        if (!strcmp(world_options[i].key, "creative")) creative = chosen[i] == 1;
    for (int i = 0; i < WORLD_OPTIONS; i++) {
        const WorldOption* o = &world_options[i];
        const char* v = o->values[chosen[i] >= 0 && chosen[i] < o->count ? chosen[i] : 0];
        if (o->part) {
            if (!creative)
                snprintf(society + strlen(society), sizeof society - strlen(society), "%s%s=%s", society[0] ? " " : "", o->part, v);
            continue;
        }
        prop_set(props, &n, most, o->key, creative && o->survival && !strcmp(o->values[1], "true") ? "false" : v);
    }
    prop_set(props, &n, most, "society", society);
    return n;
}

static void world_options_preset(int preset, int* chosen) {
    for (int i = 0; i < WORLD_OPTIONS; i++) chosen[i] = world_options[i].preset[preset];
}

/* Which mode the choices are, or -1 (custom). */
static int world_options_which(const int* chosen) {
    for (int p = 0; p < PRESETS; p++) {
        int same = 1;
        for (int i = 0; i < WORLD_OPTIONS && same; i++) same = chosen[i] == world_options[i].preset[p];
        if (same) return p;
    }
    return -1;
}

#ifdef __ANDROID__
/* The list for the phone's app (platform_android.c, NativeGame.worldOptions;
 * WorldOptions.kt reads it), each string by its name in strings.xml:
 *   C <category> <name>
 *   P <mode> <name> <hint>
 *   O key|part|category|name|hint|values|labels|hints|modes|locked|survival
 * lists comma-separated, "-" for none. Returns its length (cut at size). */
static const char* wopt_name(int str) { return str > 0 && str < STR_COUNT ? string_names[str] : "-"; }
int world_options_describe(char* out, int size) {
    int n = 0;
#define PUT(...) (n += snprintf(out + n, n < size ? (size_t)(size - n) : 0, __VA_ARGS__))
    for (int c = 0; c < WOPT_CATEGORIES; c++) PUT("C %d %s\n", c, wopt_name(wopt_category_names[c]));
    for (int p = 0; p < PRESETS; p++) PUT("P %d %s %s\n", p, wopt_name(preset_names[p]), wopt_name(preset_hints[p]));
    for (int i = 0; i < WORLD_OPTIONS; i++) {
        const WorldOption* o = &world_options[i];
        PUT("O %s|%s|%d|%s|%s|", o->key, o->part ? o->part : "-", o->category, wopt_name(o->name), wopt_name(o->hint));
        for (int k = 0; k < o->count; k++) PUT("%s%s", k ? "," : "", o->values[k]);
        PUT("|");
        for (int k = 0; k < o->count; k++) PUT("%s%s", k ? "," : "", wopt_name(o->labels[k]));
        PUT("|");
        for (int k = 0; k < o->count; k++) PUT("%s%s", k ? "," : "", wopt_name(o->hints[k]));
        PUT("|%d,%d,%d|%d|%d\n", o->preset[0], o->preset[1], o->preset[2], o->locked, o->survival);
    }
#undef PUT
    return n < size ? n : size - 1;
}
#endif

static void wopt_env(const char* name, const char* value) {
#ifdef _WIN32
    _putenv_s(name, value ? value : ""); /* empty: no longer set */
#else
    if (value) setenv(name, value, 1);
    else unsetenv(name);
#endif
}

/* A world opened from its file in the PC's folder of worlds (worlds.c):
 * what it was made with goes to the environment the rules read, over what
 * the command line said. A save with no file beside it keeps the
 * command line's. Returns 1 if there was a file. */
static int world_options_apply(const char* save_path) {
    if (!save_path) return 0;
    size_t len = strlen(save_path);
    if (len < 5 || strcmp(save_path + len - 4, ".hpw")) return 0;
    char path[WORLD_PATH];
    snprintf(path, sizeof path, "%.*s.properties", (int)(len - 4), save_path);
    WorldProp props[WORLD_PROPS];
    int n = props_read(path, props, WORLD_PROPS);
    if (n < 0) return 0;
    const char* seed = prop_get(props, n, "seed");
    if (seed && atoi(seed) > 0) wopt_env("WARDLIGHT_SEED", seed);
    for (int i = 0; i < WORLD_OPTIONS; i++) {
        const WorldOption* o = &world_options[i];
        const char* v = prop_get(props, n, o->key);
        if (o->part) { /* the society's line, once */
            if (!strcmp(o->part, "ask")) wopt_env("WARDLIGHT_SOCIETY", v && v[0] ? v : NULL);
            continue;
        }
        if (!v) continue; /* a world made before the choice: what the game does without it */
        int k = 0;
        while (k < o->count && strcmp(o->values[k], v)) k++;
        if (k == o->count) continue;
        wopt_env(o->env, o->env_values[k]);
    }
    return 1;
}
