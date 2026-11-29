/* Wardlight: the PC's start screen, before any world is open. Continue
 * the last world, the worlds (play, make, delete), play together (join
 * someone), the profile and the settings. Choosing a world starts the
 * game again with it (RESTART_WORLD, restart.c): a world opens in a game
 * of its own, as on the phone. Drawn with the game's own screens
 * (screens.c); the worlds are kept by worlds.c, made with the choices of
 * world_options.c. */

enum { TITLE_MAIN, TITLE_WORLDS, TITLE_CREATE, TITLE_DELETE, TITLE_PROFILE };
static int title_on, title_screen = TITLE_MAIN;
static WorldEntry title_worlds[WORLDS_MOST];
static int title_world_count, title_delete_at = -1;
static float title_scroll;
static char title_name[WORLD_NAME * 4 + 1], title_seed[12];
static int title_chosen[WORLD_OPTIONS], title_more;

static char title_notice[200];

static void title_load_worlds(void) { title_world_count = worlds_list(title_worlds, WORLDS_MOST); }

static void title_open(int s) {
    title_screen = s;
    title_scroll = 0;
    field_focus = -1;
    focus = 0;
    screen_opened = 1;
    if (s == TITLE_CREATE) {
        snprintf(title_name, sizeof title_name, "%s", T(STR_blocks_new_world));
        title_seed[0] = 0;
        world_options_preset(PRESET_CLASSIC, title_chosen);
        title_more = 0;
        field_focus = 0; /* the name takes the keys at once */
    }
    if (s == TITLE_WORLDS || s == TITLE_MAIN) title_load_worlds();
}

static void title_play(SharedIo* io, const char* id) {
    PlatformInput* out = platform_out();
    if (!out || !world_id_ok(id)) return;
    world_file(out->restart_world, sizeof out->restart_world, id, ".hpw");
    out->restart = RESTART_WORLD;
    io->quit = 1;
}

/* A world's second line: its mode and when it was last played. */
static void title_world_line(const WorldEntry* w, char* out, size_t size) {
    time_t t = (time_t)w->last;
    struct tm* when = localtime(&t);
    char date[24] = "";
    if (when) strftime(date, sizeof date, lang_pt ? "%d/%m/%Y" : "%Y-%m-%d", when);
    snprintf(out, size, "%s%s%s · %s", T(w->creative ? STR_blocks_mode_creative : STR_blocks_mode_survival),
             w->peaceful && !w->creative ? ", " : "", w->peaceful && !w->creative ? T(STR_blocks_mode_peaceful) : "", date);
}

static int title_back_key(void) { return !screen_opened && key_down(BLOCKS_KEY_MENU); }

static void draw_title_main(SharedIo* io) {
    float s = ui_s, bw = 150 * s, bh = ui_bh(16) * s, gap = 5 * s;
    int buttons = (title_world_count ? 6 : 5);
    float total = 70 * s + buttons * (bh + gap), y = (ui_h - total) / 2, x = (ui_w - bw) / 2;
    ui_label_centered(ui_w / 2.0f, y, s * 3.2f, 0xFFFFC46E, "WARDLIGHT");
    char line[160];
    snprintf(line, sizeof line, "0.%d", WARDLIGHT_UPDATE);
    ui_label_centered(ui_w / 2.0f, y + 40 * s, ui_small(), 0xFF8A929A, line);
    y += 70 * s;
    if (title_notice[0]) { /* a game joined that ended: why */
        ui_label_centered(ui_w / 2.0f, y - 16 * s, s, 0xFFFF9080, title_notice);
    }
    if (title_world_count) {
        snprintf(line, sizeof line, T(STR_blocks_title_continue), title_worlds[0].name);
        ui_fit(line, bw - 8 * s);
        if (ui_button(x, y, bw, bh, line, 1)) title_play(io, title_worlds[0].id);
        y += bh + gap;
    }
    if (ui_button(x, y, bw, bh, T(STR_blocks_title_worlds), 1)) title_open(TITLE_WORLDS);
    y += bh + gap;
    if (ui_button(x, y, bw, bh, T(STR_blocks_title_together), 1)) open_screen(SCR_JOIN, io);
    y += bh + gap;
    if (ui_button(x, y, bw, bh, T(STR_blocks_profile), 1)) title_open(TITLE_PROFILE);
    y += bh + gap;
    if (ui_button(x, y, bw, bh, T(STR_blocks_settings), 1)) open_screen(SCR_SETTINGS, io);
    y += bh + gap;
    if (ui_button(x, y, bw, bh, T(STR_blocks_title_quit), 1)) io->quit = 1;
}

static void draw_title_worlds(SharedIo* io) {
    float s = ui_s;
    float pw = fminf(ui_w - 20.0f * s, 340.0f * s), ph = fminf(ui_h - 16.0f * s, 250.0f * s), px = (ui_w - pw) / 2, py = (ui_h - ph) / 2;
    float bh = ui_bh(16) * s, row = 30 * s, x = px + 10 * s, w = pw - 20 * s;
    float top = py + 22 * s, bottom = py + ph - bh - 14 * s;
    ui_panel(px, py, pw, ph);
    ui_text(x, py + 8 * s, s, 0xFFFFFFFF, T(STR_blocks_title_worlds));
    if (pointer_in(px, top, pw, bottom - top) && in->wheel) title_scroll -= in->wheel * row;
    title_scroll = fmaxf(0, fminf(title_scroll, title_world_count * row - (bottom - top)));
    if (!title_world_count) ui_wrapped(x, top + 6 * s, w, s, 0xFFB8B8B8, T(STR_blocks_title_no_worlds), 1);
    ui_clip(top, bottom);
    float y = top - title_scroll, small_w = 60 * s;
    char line[200];
    for (int i = 0; i < title_world_count; i++, y += row) {
        const WorldEntry* wd = &title_worlds[i];
        if (!ui_visible(y, row - 4 * s)) continue;
        ui_rect(x, y, w, row - 4 * s, 0x60303846);
        snprintf(line, sizeof line, "%s", wd->name);
        ui_fit(line, w - 2 * small_w - 16 * s);
        ui_text(x + 4 * s, y + 3 * s, s, 0xFFFFFFFF, line);
        title_world_line(wd, line, sizeof line);
        ui_fit(line, w - 2 * small_w - 16 * s);
        ui_text(x + 4 * s, y + 14 * s, ui_small(), 0xFF8A929A, line);
        float by = y + (row - 4 * s - 16 * s) / 2;
        if (ui_button(x + w - 2 * small_w - 6 * s, by, small_w, 16 * s, T(STR_blocks_play), 1)) title_play(io, wd->id);
        if (ui_button(x + w - small_w - 2 * s, by, small_w, 16 * s, T(STR_blocks_delete), 1)) {
            title_delete_at = i;
            title_open(TITLE_DELETE);
        }
    }
    ui_unclip();
    float bw = 110 * s, by = py + ph - bh - 8 * s;
    if (ui_button(x, by, bw, bh, T(STR_blocks_title_create), title_world_count < WORLDS_MOST)) title_open(TITLE_CREATE);
    if (ui_button(px + pw - bw - 10 * s, by, bw, bh, T(STR_blocks_back), 1) || title_back_key()) title_open(TITLE_MAIN);
}

static void draw_title_delete(SharedIo* io) {
    (void)io;
    float s = ui_s;
    float pw = fminf(ui_w - 20.0f * s, 280.0f * s), ph = 100 * s, px = (ui_w - pw) / 2, py = (ui_h - ph) / 2, x = px + 10 * s;
    float bh = ui_bh(16) * s, bw = (pw - 30 * s) / 2;
    if (title_delete_at < 0 || title_delete_at >= title_world_count) {
        title_open(TITLE_WORLDS);
        return;
    }
    const WorldEntry* wd = &title_worlds[title_delete_at];
    char line[200];
    ui_panel(px, py, pw, ph);
    snprintf(line, sizeof line, T(STR_blocks_delete_title), wd->name);
    ui_fit(line, pw - 20 * s);
    ui_text(x, py + 8 * s, s, 0xFFFFFFFF, line);
    ui_wrapped(x, py + 24 * s, pw - 20 * s, ui_small(), 0xFFB8B8B8, T(STR_blocks_delete_text), 1);
    float by = py + ph - bh - 8 * s;
    if (ui_button(x, by, bw, bh, T(STR_blocks_delete), 1)) {
        worlds_delete(wd->id);
        title_delete_at = -1;
        title_open(TITLE_WORLDS);
        return;
    }
    if (ui_button(x + bw + 10 * s, by, bw, bh, T(STR_blocks_cancel), 1) || title_back_key()) title_open(TITLE_WORLDS);
}

static void title_create_play(SharedIo* io) {
    WorldProp props[WORLD_PROPS];
    int n = world_options_props(title_chosen, props, WORLD_PROPS);
    char name[sizeof title_name], id[40];
    world_name_clean(title_name, name, sizeof name, T(STR_blocks_default_world_name));
    unsigned seed = title_seed[0] ? (unsigned)strtoul(title_seed, NULL, 10) : (unsigned)(now_ms() * 7919.0) ^ (unsigned)time(NULL);
    if (!seed) seed = 1; /* 0 is a world's "the save has it" */
    if (worlds_create(name, props, n, seed, id, sizeof id)) title_play(io, id);
}

/* Making a world: a name, a mode, and (more options) each choice of
 * world_options.c by its category. */
static void draw_title_create(SharedIo* io) {
    float s = ui_s;
    float pw = fminf(ui_w - 20.0f * s, 400.0f * s), ph = fminf(ui_h - 10.0f * s, 280.0f * s), px = (ui_w - pw) / 2, py = (ui_h - ph) / 2;
    float x = px + 10 * s, w = pw - 20 * s, bh = ui_bh(16) * s, step = (ui_bh(14) + 5) * s, fh = 14 * s;
    ui_panel(px, py, pw, ph);
    ui_text(x, py + 8 * s, s, 0xFFFFFFFF, T(STR_blocks_title_create));
    float y = py + 22 * s;
    ui_text(x, y, s, 0xFFB8B8B8, T(STR_blocks_world_name));
    y += 10 * s;
    ui_field(x, y, w, fh, title_name, sizeof title_name, 0);
    y += fh + 6 * s;
    /* The modes, side by side; the chosen one lit. */
    int which = world_options_which(title_chosen);
    float mw = (w - 2 * 4 * s) / 3;
    for (int p = 0; p < PRESETS; p++) {
        float mx = x + p * (mw + 4 * s);
        if (p == which) ui_rect(mx - 1 * s, y - 1 * s, mw + 2 * s, bh + 2 * s, 0xFFFFC46E);
        if (ui_button(mx, y, mw, bh, T(preset_names[p]), 1)) world_options_preset(p, title_chosen);
    }
    y += bh + 4 * s;
    y += ui_wrapped(x, y, w, ui_small(), 0xFFB8B8B8, which >= 0 ? T(preset_hints[which]) : T(STR_blocks_preset_custom), 1) + 4 * s;
    if (ui_button(x, y, 110 * s, 14 * s, T(title_more ? STR_blocks_title_fewer : STR_blocks_title_more), 1)) {
        title_more = !title_more;
        title_scroll = 0;
    }
    y += 18 * s;
    float top = y, bottom = py + ph - bh - 14 * s;
    if (title_more) {
        int creative = 0;
        for (int i = 0; i < WORLD_OPTIONS; i++)
            if (!strcmp(world_options[i].key, "creative")) creative = title_chosen[i] == 1;
        if (pointer_in(px, top, pw, bottom - top) && in->wheel) title_scroll -= in->wheel * step;
        ui_clip(top, bottom);
        float ry = top - title_scroll, start = ry;
        for (int c = 0; c < WOPT_CATEGORIES; c++) {
            int any = c == WOPT_WORLD; /* the world's category also has the seed */
            for (int i = 0; i < WORLD_OPTIONS && !any; i++) any = world_options[i].category == c && !(creative && world_options[i].survival);
            if (!any) continue;
            if (ui_visible(ry, 10 * s)) ui_text(x, ry, s, 0xFFFFC46E, T(wopt_category_names[c]));
            ry += 12 * s;
            for (int i = 0; i < WORLD_OPTIONS; i++) {
                const WorldOption* o = &world_options[i];
                if (o->category != c || (creative && o->survival)) continue;
                int k = title_chosen[i];
                int change = setting_row(x, ry, w, T(o->name), T(o->labels[k]));
                if (change) title_chosen[i] = (k + change + o->count) % o->count;
                ry += step;
                int hint = o->hints[title_chosen[i]] ? o->hints[title_chosen[i]] : o->hint;
                char text[400] = "";
                if (hint) snprintf(text, sizeof text, "%s", T(hint));
                if (o->locked) snprintf(text + strlen(text), sizeof text - strlen(text), "%s(%s)", text[0] ? " " : "", T(STR_blocks_title_locked));
                float hh = ui_wrapped(x, ry - 3 * s, w, ui_small(), 0xFF8A929A, text, 0);
                if (ui_visible(ry - 3 * s, hh)) ui_wrapped(x, ry - 3 * s, w, ui_small(), 0xFF8A929A, text, 1);
                ry += hh + 2 * s;
            }
            if (c == WOPT_WORLD) {
                if (ui_visible(ry, 10 * s + fh)) {
                    ui_text(x, ry, ui_small(), 0xFFB8B8B8, T(STR_blocks_title_seed));
                    ui_field(x, ry + 9 * s, 90 * s, fh, title_seed, sizeof title_seed, 0);
                    char* d = title_seed; /* only digits */
                    for (char* c2 = title_seed; *c2; c2++)
                        if (*c2 >= '0' && *c2 <= '9') *d++ = *c2;
                    *d = 0;
                }
                ry += 12 * s + fh;
            }
        }
        ui_unclip();
        title_scroll = fmaxf(0, fminf(title_scroll, (ry - start) - (bottom - top)));
    }
    float bw = 110 * s, by = py + ph - bh - 8 * s;
    int go = ui_button(x, by, bw, bh, T(STR_blocks_title_create_play), 1) || (field_focus == 0 && confirm_pressed);
    if (go) title_create_play(io);
    if (ui_button(px + pw - bw - 10 * s, by, bw, bh, T(STR_blocks_back), 1) || title_back_key()) title_open(TITLE_WORLDS);
}

static void draw_title_profile(SharedIo* io) {
    float s = ui_s;
    float pw = fminf(ui_w - 20.0f * s, 320.0f * s), ph = 140 * s, px = (ui_w - pw) / 2, py = (ui_h - ph) / 2;
    float x = px + 10 * s, w = pw - 20 * s, bh = ui_bh(16) * s, fh = 14 * s;
    ui_panel(px, py, pw, ph);
    ui_text(x, py + 8 * s, s, 0xFFFFFFFF, T(STR_blocks_profile));
    float y = py + 22 * s;
    y += ui_wrapped(x, y, w, ui_small(), 0xFFB8B8B8, T(STR_blocks_profile_hint), 1) + 6 * s;
    ui_text(x, y, s, 0xFFB8B8B8, T(STR_blocks_profile_name));
    y += 10 * s;
    ui_field(x, y, w, fh, player_name, sizeof player_name, 0);
    y += fh + 8 * s;
    char v[64];
    snprintf(v, sizeof v, "%s", T(voice == 'm' ? STR_blocks_voice_male : STR_blocks_voice_female));
    if (setting_row(x, y, w, T(STR_blocks_voice), v)) voice = voice == 'm' ? 'f' : 'm';
    float bw = 110 * s;
    if (ui_button(px + pw - bw - 10 * s, py + ph - bh - 8 * s, bw, bh, T(STR_blocks_back), 1) || title_back_key()) {
        save_settings(io);
        title_open(TITLE_MAIN);
    }
}

/* The start screen's own loop: until a world is chosen, a game joined, or
 * the window closed. Returns what blocks_main returns. */
static int title_main(SharedIo* io, int w, int h, int fps_limit) {
    const BlocksPlatform* platform = blocks_platform;
    title_on = 1;
    screens_settings(io);
    const char* dir = getenv("WARDLIGHT_WORLDS");
    snprintf(worlds_dir, sizeof worlds_dir, "%s", dir ? dir : "worlds");
    worlds_mkdir(worlds_dir);
    const char* old = getenv("WARDLIGHT_OLD_WORLD");
    if (old && old[0] && worlds_take_old(old, T(STR_blocks_default_world_name)))
        printf("blocks: the world kept before moved into the worlds' folder\n");
    title_open(TITLE_MAIN);
    const char* why = getenv("WARDLIGHT_NOTICE"); /* started again after a game joined ended (screens.c says the same in a world) */
    int code = why ? atoi(why) : 0;
    if (code == 3 || code == 6) snprintf(title_notice, sizeof title_notice, "%s", T(STR_blocks_join_failed));
    else if (code == 4) snprintf(title_notice, sizeof title_notice, "%s", T(STR_blocks_host_closed));
    else if (code == 5) snprintf(title_notice, sizeof title_notice, "%s", T(STR_blocks_host_lost));
    const char* test = getenv("WARDLIGHT_TEST_TITLE"); /* for screenshots: a screen opened at once */
    if (test && !strcmp(test, "worlds")) title_open(TITLE_WORLDS);
    else if (test && !strncmp(test, "create", 6)) {
        title_open(TITLE_CREATE);
        title_more = !strcmp(test, "create_more");
    } else if (test && !strcmp(test, "profile")) title_open(TITLE_PROFILE);
    else if (test && !strcmp(test, "join")) open_screen(SCR_JOIN, io);
    else if (test && !strcmp(test, "sound")) { /* the settings' sound tab */
        open_screen(SCR_SETTINGS, io);
        settings_tab = 2;
    }
    else if (test && !strncmp(test, "make:", 5)) { /* a world of a mode (make:1, hard) made and played */
        title_open(TITLE_CREATE);
        world_options_preset(atoi(test + 5) % PRESETS, title_chosen);
        title_create_play(io);
    }
    if (platform->capture_pointer) platform->capture_pointer(0);
    while (!io->quit) {
        double frame_start = now_ms();
        int nw = w, nh = h;
        if (platform->frame) platform->frame(io, &nw, &nh);
        if (nw >= 64 && nh >= 64 && nw <= 8192 && nh <= 8192) w = nw, h = nh;
        in = platform->input;
        ui_w = w;
        ui_h = h;
        ui_s = ui_scale(w, h, 0);
        if (!ttf_ready || fabsf(ttf_px - TEXT_LINE * ui_s * 1.5f) > ttf_px * 0.2f)
            ttf_bake(fminf(160, fmaxf(20, roundf(TEXT_LINE * ui_s * 1.5f))));
        focus_count = 0;
        field_count = 0;
        if (platform->input) platform->input->wants_text = 0;
        screen_opened = 0;
        confirm_pressed = key_down(BLOCKS_KEY_CONFIRM);
        if (key_down(BLOCKS_KEY_DOWN)) focus++;
        if (key_down(BLOCKS_KEY_UP)) focus--;

        p_glBindFramebuffer(GL_FRAMEBUFFER, 0);
        p_glViewport(0, 0, w, h);
        p_glClearColor(0.055f, 0.063f, 0.118f, 1); /* #0E101E, the page's colour */
        p_glClear(GL_COLOR_BUFFER_BIT);
        ui_rect(0, h * 0.62f, w, h * 0.38f, 0x40161A2E); /* a mist low on the screen */
        ui_rect(0, h * 0.8f, w, h * 0.2f, 0x40161A2E);

        /* The game's own screens the start screen opens (playing together,
         * the settings) say "back" by going to the menu: here, the start. */
        if (screen == SCR_MENU) open_screen(SCR_NONE, io);
        if (screen == SCR_SETTINGS) draw_settings(io);
        else if (screen == SCR_JOIN) {
            draw_join(io);
            ui_wrapped(10 * ui_s, ui_h - 20 * ui_s, ui_w - 20 * ui_s, ui_small(), 0xFF8A929A, T(STR_blocks_title_together_hint), 1);
        } else switch (title_screen) {
            case TITLE_WORLDS: draw_title_worlds(io); break;
            case TITLE_CREATE: draw_title_create(io); break;
            case TITLE_DELETE: draw_title_delete(io); break;
            case TITLE_PROFILE: draw_title_profile(io); break;
            default: draw_title_main(io); break;
            }
        if (focus_count > 0) focus = (focus % focus_count + focus_count) % focus_count;
        ui_flush();
        platform->present();
        double spent = now_ms() - frame_start, want = 1000.0 / (fps_limit > 0 && fps_limit < 60 ? fps_limit : 60);
        if (spent < want) sleep_ms(want - spent); /* a menu needs no more */
    }
    lan_hear_stop();
    return 0;
}
