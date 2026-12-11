/* Wardlight: one step of the game. What the player asked for becomes
 * movement, blocks broken and placed, recipes made; time passes, creatures
 * move, the grab, hunger and cold, health; and what the screen shows about
 * it is written back.
 * Part of the rules (sim.c): no drawing here. */

/* ---- The game and its player ------------------------------------------ */

/* A game being played: how it is played and what the last step found out
 * about the world. Its players are the seats (seats.c): game_step moves
 * every seat in use, each with its own SharedIo. */
typedef struct {
    /* How it is played: set before the first step. */
    int survival;      /* hunger and cold (not in creative worlds or the benchmark) */
    int bench;         /* the benchmark: the player hovers and turns, time stands still */
    int max_frames;    /* testing: the player walks and turns alone, for this many steps (0: a person plays) */
    float day_seconds; /* how long a full day takes */
    float spawn_x, spawn_y, spawn_z; /* where the world starts, and where a fainted player wakes */
    float bench_x, bench_y, bench_z;

    /* Found out by the last step. */
    int is_night; /* where the rules are acting (game_at): the sun is down there */
    int frames;   /* steps so far */
} Game;

/* The benchmark's pitch (WARDLIGHT_BENCH_PITCH, to measure the ground or
 * the sky): not the game's state, so not in Game, which the network carries. */
static float bench_pitch = -0.35f;

/* Whether it is night in each dimension, as the last step found (step_time). */
static int night_in[MAX_DIMS];

/* The rules act in dimension d from now on, with what the game found out
 * about that place. */
static void game_at(Game* gm, int d) {
    here_i = d;
    gm->is_night = night_in[d];
}

/* The rules act for player s, where they are. */
static void game_for(Game* gm, Seat* s) {
    me = s;
    game_at(gm, s->dim);
}

static void tips_step(Game* gm, SharedIo* io, float dt, int paused);

/* A game about to start, with one player in the first seat. */
static void game_init(Game* gm) {
    memset(gm, 0, sizeof *gm);
    gm->day_seconds = 15 * 60;
    materials_init(); /* what everything is made of (materials.c) */
    for (int i = 0; i < MAX_PLAYERS; i++) seat_init(&seats[i]);
    seats[0].used = 1;
    me = &seats[0];
    dims_reset();
    memset(night_in, 0, sizeof night_in);
}

/* ---- Starting ----------------------------------------------------------- */

/* Opens the world of a game: the save at save_path if it holds one (1 is
 * returned), else a new world from world_seed and world_chunks. Worlds get
 * their beacons and ruins here, unless [plain] (the benchmark's scene). */
static int game_open_world(Game* gm, const char* save_path, int plain) {
    reset_survivors();
    reset_chests();
    reset_portals();
    reset_plans();
    reset_drafting();
    reset_lampposts();
    reset_society();
    reset_voice();
    reset_voice_world();
    reset_land();
    reset_drops();
    reset_known_players();
    save_keepers[DIM_LAB] = (SaveKeeper){lab_keep, lab_restore}; /* what a laboratory keeps of its own (lab.c) */
    save_keepers[DIM_ANTE] = (SaveKeeper){ante_keep, ante_restore}; /* whose an Antessala is (antessala.c) */
    station_y = -1;
    haven_y = -1;
    int loaded = save_path != NULL && load_world(save_path);
    if (!loaded && save_path && access(save_path, F_OK) == 0) {
        /* A save this version cannot read (damaged, or from a newer version):
         * keep it aside instead of writing a new world over it. */
        char aside[4096];
        snprintf(aside, sizeof aside, "%s.unreadable", save_path);
        if (rename(save_path, aside) == 0) printf("blocks: kept the unreadable save as %s\n", aside);
    }
    if (!loaded) generate_world();
    /* The goal: beacons and ruins, unless the world is to stay plain. */
    if (!plain && !(goal_flags & GOAL_PLACED)) {
        place_beacons();
        goal_flags |= GOAL_PLACED;
        world_changed = 1;
    }
    if (!plain && !(goal_flags & GOAL_RUINS)) {
        place_ruins();
        goal_flags |= GOAL_RUINS;
        world_changed = 1;
    }
    if (!plain) station_open(); /* the Passage Station and its laboratory (lab.c) */
    find_beacons();
    count_lamps();
    return loaded;
}

/* Whether grass at x, y, z is open ground to begin on: in the free
 * geography (terrain 2, where a river may cut a gully by the start), no
 * water and no step of more than 2 within 3 blocks; any grass in the
 * first terrain, as ever. */
static int start_open(int x, int y, int z) {
    if (world_terrain != TERRAIN_GEOGRAPHY) return 1;
    for (int dx = -3; dx <= 3; dx++)
        for (int dz = -3; dz <= 3; dz++) {
            int g = ground_top(x + dx, z + dz);
            if (abs(g - y) > 2 || block_at(x + dx, g, z + dz) == WATER) return 0;
        }
    return 1;
}

/* Finds where the world starts and puts a new player there (a loaded one
 * stays where the save left them); then the notes, the portal and, for a
 * player saved on the other side, the other side again. */
static void game_place_player(Game* gm, int loaded) {
    /* The starting point: the grass nearest the middle, spiralling out. New
     * worlds start there, and players come back there after fainting. It is
     * worked out again on each load, so saves need not keep it. */
    gm->spawn_x = WX / 2 + 0.5f;
    gm->spawn_y = WY;
    gm->spawn_z = WZ / 2 + 0.5f;
    for (int r = 0, found = 0; r < WX / 2 && !found; r++)
        for (int dx = -r; dx <= r && !found; dx++)
            for (int dz = -r; dz <= r && !found; dz++) {
                int x = WX / 2 + dx, z = WZ / 2 + dz, y = WY - 3;
                while (y > 0 && block_at(x, y, z) == AIR) y--;
                if (block_at(x, y, z) == GRASS && block_at(x, y + 1, z) == AIR && block_at(x, y + 2, z) == AIR && start_open(x, y, z)) {
                    gm->spawn_x = x + 0.5f;
                    gm->spawn_z = z + 0.5f;
                    gm->spawn_y = y + 1.0f;
                    found = 1;
                }
            }
    while (gm->spawn_y > 1 && !collides(gm->spawn_x, gm->spawn_y - 1, gm->spawn_z)) gm->spawn_y -= 1;
    if (!loaded) seats[0].body = (Player){gm->spawn_x, gm->spawn_y, gm->spawn_z, 0, 0, -0.25f, 0};
    if (goal_flags & GOAL_RUINS) {
        haven_place(gm->spawn_x, gm->spawn_z); /* the Light, near the start (haven.c), if the world has none yet */
        find_notes(gm->spawn_x, gm->spawn_z);
        haven_note(); /* and its note */
        find_portal();
        if (goal_flags & GOAL_AWAY) { /* saved on the other side: back there (a shared world stays here) */
            goal_flags &= ~GOAL_AWAY;
            if (!shared_world) enter_other_side(&seats[0], 0);
        }
        printf("blocks: start at %.1f %.1f %.1f, first note at %.1f %.1f %.1f\n", gm->spawn_x, gm->spawn_y, gm->spawn_z, note_x[0],
               note_y[0], note_z[0]);
    }
}

/* ---- Players coming and going ------------------------------------------- */

/* A world for several players (a server's): nobody sits yet, and the
 * owner's record waits for them. Call after game_open_world, with
 * shared_world set before it. */
static void game_share(Game* gm) {
    (void)gm;
    for (int i = 0; i < MAX_PLAYERS; i++) seats[i].used = 0;
}

/* A player joins: they get a seat with what the world kept for them (the
 * owner's record for the owner, and for the first to join a world nobody
 * owns), or start at the beginning with nothing. Returns NULL when every
 * seat is taken, they are in one already, or the world knows too many
 * players to keep another. */
static Seat* game_join(Game* gm, uint64_t id, const char* name, SharedIo* io) {
    Seat* s = NULL;
    if (!id) return NULL;
    for (int i = MAX_PLAYERS - 1; i >= 0; i--) {
        if (seats[i].used && seats[i].id == id) return NULL;
        if (!seats[i].used) s = &seats[i];
    }
    if (!s) return NULL;
    const PlayerSave* kept = NULL;
    if (!owner_id) owner_id = id; /* the first one in owns it from now on */
    if (id == owner_id) kept = &owner_kept;
    else if (!(kept = known_player(id)) && known_count >= MAX_KNOWN) return NULL;
    seat_init(s);
    s->used = 1;
    s->id = id;
    snprintf(s->name, sizeof s->name, "%s", name ? name : "");
    s->io = io;
    if (kept && (kept->x != 0 || kept->z != 0)) seat_restore(s, kept);
    else s->body = (Player){gm->spawn_x, gm->spawn_y, gm->spawn_z, 0, 0, -0.25f, 0};
    if (collides(s->body.x, s->body.y, s->body.z)) { /* someone built where they stood: up to the open air */
        while (s->body.y < WY && collides(s->body.x, s->body.y, s->body.z)) s->body.y += 1;
    }
    if (io) {
        s->base_yaw = io->look_yaw - s->body.yaw;
        s->base_pitch = io->look_pitch;
        s->seen_breaks = io->breaks;
        s->seen_cuts = io->cut_asks;
        s->seen_places = io->places;
        s->seen_crafts = io->crafts;
        s->seen_deals = io->deals;
        s->seen_voice = io->voice_says;
        s->seen_chest_moves = io->chest_moves;
        s->seen_chest_closes = io->chest_closes;
        s->seen_group_asks = io->group_asks;
        s->seen_portal_ask = (int)((uint32_t)io->portal_ask >> 16);
        io->chest_open = -1;
    }
    s->pick_x = s->body.x;
    s->pick_z = s->body.z;
    world_changed = 1;
    printf("blocks: %s joined\n", s->name);
    return s;
}

/* A player leaves: the world keeps what they had, and what held them lets go. */
static void game_leave(Game* gm, Seat* s) {
    if (!s->used) return;
    keep_player(s);
    if (s->grab_by >= 0) night_of(s->dim)[s->grab_by].hunting = 0;
    s->grab_by = -1;
    group_leave(s); /* only who is playing counts */
    group_decline(s);
    s->used = 0;
    s->io = NULL;
    s->dim = 0;
    if (me == s) game_for(gm, &seats[0]);
    dims_tidy(); /* the place they were alone in goes with them */
    world_changed = 1;
    printf("blocks: %s left\n", s->name);
}

/* ---- One step, a subject at a time --------------------------------------
 *
 * game_step (at the end) calls these in order. Each takes what the player
 * asked for from io and writes what their screen shows about it there. */

/* The look angles a player's input asks for, given the look input read
 * now (the touch's or mouse's angles, look_yaw and look_pitch): with the
 * stick's turn so far (rate_*), from where the game started (base_*), the
 * pitch within its limits. step_move turns the body by it each step, and
 * the screen looks along it at the moment it is drawn (blocks.c), with the
 * input read again then: the finger may have moved while the frame was
 * made (a frame that meshes a lot takes long), and the camera follows it
 * every frame, not a frame late. */
static void look_now(const Seat* s, float look_yaw, float look_pitch, float* yaw, float* pitch) {
    *yaw = look_yaw - s->base_yaw + s->rate_yaw;
    float p = look_pitch - s->base_pitch - 0.25f + s->rate_pitch;
    *pitch = p > 1.5f ? 1.5f : p < -1.5f ? -1.5f : p;
}

/* The screen's look, following look_now: when the look input comes every
 * frame (a mouse, a touch screen whose moves arrive as they happen) the
 * screen looks along it at once; when it comes in bursts, every few frames
 * (a phone's busy app, the M12), each burst is spread over the frames until
 * the next one would come, so the camera turns smoothly instead of in
 * steps. A big change (a jump of the rules: coming to, the build mode, a
 * place left) is taken at once. Drawing's state, kept by blocks.c; here so
 * that the tests reach it. */
typedef struct {
    int on, frames;            /* followed already; frames since the input last changed */
    float in_yaw, in_pitch;    /* the input's look when it last changed */
    float yaw, pitch;          /* the screen's */
    float gap;                 /* seconds between the input's changes while it moves, smoothed */
} LookFollow;

static void look_follow(LookFollow* f, float yaw, float pitch, float dt, float* out_yaw, float* out_pitch) {
    const float tau_most = 0.06f; /* never further behind the finger than this */
    if (!f->on || fabsf(remainderf(yaw - f->yaw, 6.2831853f)) > 1.0f || fabsf(pitch - f->pitch) > 1.0f) {
        *f = (LookFollow){1, 0, yaw, pitch, yaw, pitch, dt};
    } else {
        f->frames++;
        if (yaw != f->in_yaw || pitch != f->in_pitch) {
            float g = f->frames * dt;
            if (g < 0.25f) f->gap += (g - f->gap) * 0.25f; /* a pause of the finger is not a gap */
            f->frames = 0;
            f->in_yaw = yaw, f->in_pitch = pitch;
        }
        float tau = 0.5f * (f->gap - dt);
        tau = tau < 0 ? 0 : tau > tau_most ? tau_most : tau;
        float k = tau > 0 ? 1.0f - expf(-dt / tau) : 1.0f;
        f->yaw += remainderf(yaw - f->yaw, 6.2831853f) * k;
        f->pitch += (pitch - f->pitch) * k;
    }
    *out_yaw = f->yaw;
    *out_pitch = f->pitch;
}

/* Looking, walking, jumping, swimming and falling. Returns the points of
 * health a hard landing costs. */
static int step_move(Game* gm, SharedIo* io, float dt, int paused) {
    float mx = io->move_x, my = io->move_y;
    if (gm->max_frames) { /* walk and turn on its own when testing */
        my = 1;
        me->base_yaw -= 0.4f * dt;
    }
    /* Touch adds look angles; a controller stick turns at a rate. */
    if (me->build) mx = my = 0; /* the build mode: looking and the stick move the camera (build.c); the body stays */
    else {
        me->rate_yaw += io->look_rate_yaw * dt;
        me->rate_pitch += io->look_rate_pitch * dt;
        float look_yaw = io->look_yaw, look_pitch = io->look_pitch; /* read once: the app may write them meanwhile */
        float p = look_pitch - me->base_pitch - 0.25f + me->rate_pitch;
        if (p > 1.5f) me->rate_pitch -= p - 1.5f; /* what goes past the limit is taken back, so turning back answers at once */
        if (p < -1.5f) me->rate_pitch -= p + 1.5f;
        look_now(me, look_yaw, look_pitch, &me->body.yaw, &me->body.pitch);
    }
    /* Held by a night creature: no walking, and each new press of
     * jump is a struggle to get free. */
    int jump_held = io->jump != 0 && !me->build, jump_pressed = jump_held && !me->jump_was;
    me->jump_was = jump_held;
    if (me->grab_by >= 0) {
        mx = my = 0;
        jump_held = 0;
        if (jump_pressed && !paused) {
            me->grab_escape += 0.13f;
            play_player(PS_STRUGGLE, 0.8f);
        }
    }
    MoveAsk ask = {mx, my, jump_held || (gm->max_frames && me->body.on_ground && me->grab_by < 0), jump_held && me->grab_by < 0,
                   io->auto_jump && me->grab_by < 0, script_walk, script_jump};
    MoveDone done = body_walk(&me->body, &ask, dt);
    io->move_acked = io->move_seq; /* the client's asks up to this one are in the body now (predict.c) */
    float vx = done.vx, vz = done.vz, fall_speed = done.fall_speed;
    int was_on_ground = done.was_on_ground;
    me->in_water = done.in_water;
    if (done.jumped) play_sound(SND_JUMP, 0.25f, 0, 1.0f);
    if (me->in_water && !me->was_in_water && fall_speed > 2) play_sound(SND_SPLASH, 0.6f, 0, 1.0f);
    me->was_in_water = me->in_water;
    int damage = 0;
    /* Falls of more than about four blocks hurt. */
    if (!creative && me->body.on_ground && !was_on_ground && !me->in_water && fall_speed > 13.5f)
        damage += 1 + (int)((fall_speed - 13.5f) / 2.2f);
    /* Footsteps while walking on the ground, and a thud on landing. */
    float ground_speed = sqrtf(vx * vx + vz * vz);
    if (me->body.on_ground && !was_on_ground && fall_speed > 6) {
        play_sound(SND_STEP, 0.55f, 0, 0.8f);
        me->step_timer = 0.3f;
    } else if (me->body.on_ground && !me->in_water && ground_speed > 0.5f) {
        me->step_timer -= dt * ground_speed / 4.3f;
        if (me->step_timer <= 0) {
            me->step_variant ^= 1;
            play_sound(me->step_variant ? SND_STEP : SND_STEP2, 0.32f, me->step_variant ? -0.15f : 0.15f,
                       0.9f + 0.2f * rand01(gm->frames, 1, 2));
            me->step_timer = 0.38f;
        }
    }

    if (gm->bench) { /* hover and turn: the same views on every run */
        me->body.x = gm->bench_x;
        me->body.y = gm->bench_y;
        me->body.z = gm->bench_z;
        me->body.vy = 0;
        me->body.yaw = 6.2831853f * gm->frames / gm->max_frames;
        me->body.pitch = bench_pitch;
    }
    return damage;
}

/* The break and place actions: talking, notes, pickups, eating, hitting a
 * creature, chests, beacons, and blocks broken and placed. */
/* What a player feeds a kiln or a stove by hand, touching it with it: the
 * coal, sticks and logs. Not planks, leaves or fat, which are held for
 * building or the stove's recipes: those open the recipes as before. */
static int furnace_fuel(int thing) { return thing == COAL || thing == STICK || thing == WOOD || thing == HALF_WOOD; }

static void step_use(Game* gm, SharedIo* io) {
    int breaks = io->breaks, places = io->places;
    if (breaks != me->seen_breaks || places != me->seen_places) {
        int hit[3], before[3];
        int block_hit = raycast(&me->body, hit, before);
        /* The break action hits a creature under the crosshair if it is
         * nearer than the block. */
        float ex = me->body.x, ey = me->body.y + EYE_HEIGHT, ez = me->body.z;
        float rdx = cosf(me->body.pitch) * sinf(me->body.yaw), rdy = sinf(me->body.pitch), rdz = -cosf(me->body.pitch) * cosf(me->body.yaw);
        float creature_t, block_t = 1e9f;
        int is_night_kind = 0, target = -1;
        if (block_hit) {
            float bx = hit[0] + 0.5f - ex, by = hit[1] + 0.5f - ey, bz = hit[2] + 0.5f - ez;
            block_t = sqrtf(bx * bx + by * by + bz * bz) - 0.5f;
        }
        /* A note under the crosshair, nearer than the block, is picked up and read. */
        {
            float o[3] = {ex, ey, ez}, d[3] = {rdx, rdy, rdz}, note_t, face_t = 1e9f;
            if (block_hit) {
                float lo[3] = {(float)hit[0], (float)hit[1], (float)hit[2]}, hi[3] = {hit[0] + 1.0f, hit[1] + 1.0f, hit[2] + 1.0f};
                if (!ray_box(o, d, lo, hi, 10.0f, &face_t)) face_t = 1e9f;
            }
            /* A survivor under the crosshair, nearer than the block: talk. */
            float talk_t;
            int who = survivor_on_ray(o, d, 4.0f, &talk_t);
            if (caio_on_ray(o, d, 4.0f, &talk_t) && talk_t < face_t) { /* Caio, in the hideout on the other side */
                talk_to_caio(me->body.x, me->body.z);
                block_hit = 0;
                breaks = me->seen_breaks;
                places = me->seen_places;
            } else if (who >= 0 && talk_t < face_t) {
                if (survivors[who].talk_hold < 7) { /* a held press repeats: not a new line every blow */
                    int kind = talk_to(who, me->body.x, me->body.z, gm->is_night);
                    printf("blocks: talked to survivor %d (who %d, kind %d)\n", who, survivors[who].who, kind);
                }
                block_hit = 0;
                breaks = me->seen_breaks; /* nothing else happens with this press */
                places = me->seen_places;
            }
            int note = note_on_ray(o, d, 3.5f, &note_t);
            if (note >= 0 && note_t < face_t && (breaks != me->seen_breaks || places != me->seen_places)) {
                io->note_id = note;
                io->notes_opened++;
                me->notes_read |= 1u << note; /* what it teaches, this player knows */
                if (!(goal_flags & (1u << (NOTE_SHIFT + note)))) {
                    goal_flags |= 1u << (NOTE_SHIFT + note);
                    world_changed = 1;
                }
                play_sound(is_recorder_note(note) ? SND_RECORDER : SND_PAPER, 0.5f, 0, 1.0f);
                printf("blocks: note %d opened\n", note);
                read_note_aloud(note);
                block_hit = 0;
                breaks = me->seen_breaks; /* nothing else happens with this press */
                places = me->seen_places;
            }
            /* Something lying on the ground, nearer than the block, is picked up. */
            int pick = !at_home || (breaks == me->seen_breaks && places == me->seen_places) ? -1 : pickup_on_ray(o, d, 3.5f, &note_t);
            if (pick >= 0 && note_t < face_t && !creative && room_for(pickups[pick].item) < 1) {
                me->bag_full_events++; /* left where it lies */
                block_hit = 0;
                breaks = me->seen_breaks;
                places = me->seen_places;
            } else if (pick >= 0 && note_t < face_t) {
                Pickup* k = &pickups[pick];
                take_pickup(k);
                if (!creative) give(k->item, 1);
                io->picked = palette_index(k->item);
                io->picks++;
                world_changed = 1;
                play_sound(SND_PICKUP, 0.6f, 0, 1.0f);
                block_hit = 0;
                breaks = me->seen_breaks;
                places = me->seen_places;
            }
        }
        /* Place with the knife in hand on a sheep with its wool shears it: two wool, and it grows back. */
        if (places != me->seen_places && !creative && io->selected >= 0 && io->selected < PALETTE_SIZE && palette[io->selected] == KNIFE &&
            me->inventory[KNIFE] > 0) {
            float sheep_t;
            int night_one, k = creature_on_ray(ex, ey, ez, rdx, rdy, rdz, 3.5f, &sheep_t, &night_one);
            Creature* c = k >= 0 && !night_one ? &creatures[k] : NULL;
            if (c && c->animal == ANIMAL_SHEEP && sheep_t < block_t) {
                if (c->grows <= 0) {
                    c->grows = WOOL_GROWS;
                    give(WOOL, 2);
                    io->picked = palette_index(WOOL);
                    io->picks++;
                    world_changed = 1;
                    spawn_puff(c->x, c->y + 0.5f, c->z, wool_color, 8, (uint32_t)gm->frames);
                    play_at(SND_PICKUP, &me->body, c->x, c->y + 0.5f, c->z, 0.9f);
                }
                block_hit = 0;
                places = me->seen_places;
            }
        }
        /* Place with food chosen eats it, wherever the player looks, but on a
         * chest or a beacon it opens or lights that, whatever is in the hand. */
        int aimed = block_hit ? block_at(hit[0], hit[1], hit[2]) : AIR;
        int bench = block_hit && is_bench(aimed) ? lab_bench_spot(hit[0], hit[1], hit[2]) : -1;
        int uses_block = aimed == CHEST || aimed == BEACON_OFF || aimed == BEACON_ON || aimed == LAMPPOST || bench >= 0 || station_place_of(aimed) >= 0 || aimed == PORTAL ||
                         (block_hit && !lab_builds() && lab_generator_at(hit[0], hit[1], hit[2]) >= 0);
        if (places != me->seen_places && !uses_block && key_in_hand(io)) key_start(); /* the pocket key starts opening (key.c) */
        if (places != me->seen_places && !uses_block && ante_key_in_hand(io)) { /* one more Antessala (land.c) */
            ante_key_use();
            block_hit = 0;
            places = me->seen_places;
        }
        if (places != me->seen_places && !uses_block && board_in_hand(io)) { /* the drafting board opens the build mode (build.c) */
            build_enter();
            block_hit = 0; /* never placed, in creative either */
            places = me->seen_places;
        }
        if (places != me->seen_places && !creative && !uses_block) {
            int selected = io->selected;
            int thing = selected >= 0 && selected < PALETTE_SIZE ? palette[selected] : AIR;
            if (thing >= ITEM_BASE && !half_block(thing)) { /* a half block is placed as a block */
                if (food_value(thing) > 0 && me->inventory[thing] > 0 && me->food < MAX_FOOD - 0.25f) {
                    me->inventory[thing]--;
                    me->food = fminf(MAX_FOOD, me->food + food_value(thing));
                    io->eats++;
                    play_player(PS_EAT, 0.6f);
                    scripts_thing("on_eat", thing, 1);
                    world_changed = 1;
                    if (thing == BERRIES) play_sound(SND_EAT_BERRIES, 0.6f, 0, 1.0f);
                    else if (!has_player_sound(PS_EAT)) { /* the protagonist chews, or a made-up crunch */
                        play_sound(SND_STEP2, 0.5f, 0, 1.7f);
                        play_sound(SND_STEP, 0.4f, 0, 1.9f);
                    }
                }
                block_hit = 0; /* items are never placed */
                places = me->seen_places;
            }
        }
        if (breaks != me->seen_breaks) target = creature_on_ray(ex, ey, ez, rdx, rdy, rdz, 3.5f, &creature_t, &is_night_kind);
        if (target >= 0 && creature_t < block_t) {
            Creature* c = is_night_kind ? &night[target] : &creatures[target];
            const float* col = is_night_kind ? night_color : creature_colors[c->color];
            spawn_puff(c->x, c->y + (is_night_kind ? 1.0f : 0.45f), c->z, col, 6, (uint32_t)gm->frames);
            play_at(SND_HIT, &me->body, c->x, c->y + 0.5f, c->z, is_night_kind ? 0.8f : 1.1f);
            if (!is_night_kind) play_at(SND_CREATURE_HURT, &me->body, c->x, c->y + 0.5f, c->z, 0.95f + 0.1f * rand01(gm->frames, 3, 4));
            int blades = me->inventory[KNIFE] || me->inventory[AXE];
            if (is_night_kind && me->grab_by == target) {
                me->grab_escape += 0.22f; /* hitting the one that holds you loosens its grip */
            } else if (!is_night_kind && !creative && (c->hp += 1) >= (blades ? 2 : 3)) {
                /* Hunted: meat, and with a knife also fat and hide or wool; a sheep's wool if it was not
                 * shorn; a hen, a little meat. */
                c->alive = 0;
                spawn_puff(c->x, c->y + 0.45f, c->z, col, 14, (uint32_t)gm->frames + 3);
                give(RAW_MEAT, c->animal == ANIMAL_HEN ? 1 : 2);
                if (me->inventory[KNIFE] && c->animal != ANIMAL_HEN) {
                    give(FAT, 1);
                    if (c->animal == ANIMAL_SHEEP) give(c->grows > 0 ? HIDE : WOOL, 1);
                    else give(c->color % 2 ? WOOL : HIDE, 1);
                }
                io->picked = palette_index(RAW_MEAT);
                io->picks++;
                world_changed = 1;
            } else {
                /* A night creature is only dazed: they cannot be killed. */
                scare(c, me->body.x, me->body.z, is_night_kind ? 1.5f : 3.0f);
                if (is_night_kind) c->stun = 2.5f;
                c->vy = 4.0f; /* knocked back */
                c->on_ground = 0;
            }
            block_hit = 0; /* the blow went to the creature */
        }
        if (!lab_builds()) { /* a laboratory still dark: a generator starts, a wall only knocks */
            if (block_hit && (breaks != me->seen_breaks || places != me->seen_places)) lab_use(hit[0], hit[1], hit[2]);
            block_hit = 0;
        }
        if (block_hit && breaks != me->seen_breaks &&
            (!block_may_change(hit[0], hit[1], hit[2]) || !land_lets(me, hit[0], hit[1], hit[2], LAND_BREAK))) {
            /* A laboratory's structure never breaks, nor someone's land for who may not (land.c): a dull knock, and nothing comes off it. */
            play_at(SND_NO_TOOL, &me->body, hit[0] + 0.5f, hit[1] + 0.5f, hit[2] + 0.5f, 1.0f);
            me->dig_blows = 0;
            block_hit = 0;
        }
        if (block_hit && bench >= 0 && places != me->seen_places) { /* place on a laboratory's bench opens its recipes */
            lab_bench_use(bench, hit[0], hit[1], hit[2]);
            block_hit = 0;
        }
        int target_block = block_hit ? block_at(hit[0], hit[1], hit[2]) : AIR;
        if (block_hit && target_block == PORTAL && places != me->seen_places) { /* through it, or its settings (portals.c) */
            portal_use(hit[0], hit[1], hit[2]);
            block_hit = 0;
            target_block = AIR;
        }
        if (block_hit && (target_block == KILN || target_block == STOVE || target_block == CAMPFIRE) && places != me->seen_places && io->selected >= 0 &&
            io->selected < PALETTE_SIZE && furnace_fuel(palette[io->selected]) && (creative || me->inventory[palette[io->selected]] > 0) &&
            laws_feed(hit[0], hit[1], hit[2], palette[io->selected], 1) > 0) {
            /* Fuel in hand on a kiln or a stove that burns what it is fed, or coal on a campfire: one goes in, a touch at a time. */
            if (!creative) me->inventory[palette[io->selected]]--;
            static const float flame[3] = {1.0f, 0.55f, 0.15f};
            spawn_puff(hit[0] + 0.5f, hit[1] + 1.0f, hit[2] + 0.5f, flame, 6, (uint32_t)gm->frames);
            play_at(SND_PLACE, &me->body, hit[0] + 0.5f, hit[1] + 0.5f, hit[2] + 0.5f, 0.6f);
            world_changed = 1;
            block_hit = 0;
        }
        if (block_hit && station_place_of(target_block) >= 0 && places != me->seen_places) {
            /* Place on a workstation opens its recipes: they are made there, not from the bag. */
            me->station_opens++;
            me->station_place = station_place_of(target_block);
            play_at(SND_PLACE, &me->body, hit[0] + 0.5f, hit[1] + 0.5f, hit[2] + 0.5f, 0.5f);
            block_hit = 0;
        }
        if (block_hit && target_block == CHEST && places != me->seen_places) { /* place on a chest opens it, for who may there (land.c) */
            if (land_lets(me, hit[0], hit[1], hit[2], LAND_CHESTS) && ante_chests_let()) { /* in an Antessala, only its owner's hands */
                me->chest_open = chest_for(hit[0], hit[1], hit[2]);
                play_at(SND_PLACE, &me->body, hit[0] + 0.5f, hit[1] + 0.5f, hit[2] + 0.5f, 0.7f);
            } else
                play_at(SND_NO_TOOL, &me->body, hit[0] + 0.5f, hit[1] + 0.5f, hit[2] + 0.5f, 1.0f);
            block_hit = 0;
        }
        if (block_hit && target_block == LAMPPOST && places != me->seen_places) { /* place on a Lamp-post offers to it (wards.c) */
            lamppost_offer(lamppost_at(hit[0], hit[1], hit[2]), (uint32_t)gm->frames);
            block_hit = 0;
        }
        if (block_hit && target_block == COT && places != me->seen_places && lab_bed_use(hit[0], hit[1], hit[2])) {
            block_hit = 0; /* lay down on a cot: where they wake (lab.c, Living there) */
        }
        if (block_hit && (target_block == BEACON_OFF || target_block == BEACON_ON)) {
            /* Beacons cannot be broken; placing on a dark one lights it. */
            int can = creative || (me->inventory[LAMP] >= BEACON_LAMPS && me->inventory[GLASS] >= BEACON_GLASS);
            if (places != me->seen_places && target_block == BEACON_OFF && can) {
                if (!creative) {
                    me->inventory[LAMP] -= BEACON_LAMPS;
                    me->inventory[GLASS] -= BEACON_GLASS;
                }
                set_block(hit[0], hit[1], hit[2], BEACON_ON);
                note_beacon_lit(hit[0], hit[2]);
                static const float beam[3] = {0.75f, 0.97f, 1.0f};
                spawn_puff(hit[0] + 0.5f, hit[1] + 0.8f, hit[2] + 0.5f, beam, 24, (uint32_t)gm->frames);
                if (has_sound(SND_BEACON_ON)) play_at(SND_BEACON_ON, &me->body, hit[0] + 0.5f, hit[1] + 0.5f, hit[2] + 0.5f, 1.0f);
                else {
                    play_at(SND_PLACE, &me->body, hit[0] + 0.5f, hit[1] + 0.5f, hit[2] + 0.5f, 0.6f);
                    play_sound(SND_CHIRP, 0.5f, 0, 1.2f);
                }
                for (int k = 0; k < BEACONS; k++) /* its rift seals */
                    if (beacon_x[k] == hit[0] && beacon_z[k] == hit[2]) {
                        static const float seal[3] = {0.7f, 0.6f, 0.9f};
                        spawn_puff(rift_x[k], rift_y[k] + 1.1f, rift_z[k], seal, 20, (uint32_t)gm->frames + 5);
                        play_at(SND_RIFT_CLOSE, &me->body, rift_x[k], rift_y[k] + 1.1f, rift_z[k], 1.0f);
                    }
                for (int i = 0; i < MAX_NIGHT; i++) /* the ones nearby flee into smoke */
                    if (night[i].alive && calm_at(night[i].x, night[i].z)) night[i].check = 0;
                printf("blocks: beacon lit, %d of %d\n", beacons_lit(), beacons_present());
                if (beacons_lit() == beacons_present() && !(goal_flags & GOAL_DONE)) {
                    goal_flags |= GOAL_DONE;
                    done_seconds = play_seconds;
                    play_sound(SND_ACHIEVEMENT, 0.8f, 0, 1.0f);
                    printf("blocks: every beacon is lit after %.0f s\n", play_seconds);
                }
            } else if (places != me->seen_places && target_block == BEACON_ON) {
                beacon_offer(beacon_index_at(hit[0], hit[2]), (uint32_t)gm->frames); /* a lit one grows (wards.c) */
            } else {
                play_at(SND_NO_TOOL, &me->body, hit[0] + 0.5f, hit[1] + 0.5f, hit[2] + 0.5f, 1.0f); /* a dull knock */
            }
            block_hit = 0;
        }
        if (block_hit && breaks != me->seen_breaks && saw_in_hand(io)) { /* the saw cuts instead (saw.c) */
            step_saw(io);
            block_hit = 0;
        }
        if (block_hit && breaks != me->seen_breaks && chisel_in_hand(io)) { /* the chisel takes a little cube (chisel.c) */
            step_chisel(io);
            block_hit = 0;
        }
        if (block_hit && breaks != me->seen_breaks && hammer_in_hand(io)) { /* the hammer looses a block or fixes it (parts.c) */
            int struck = land_lets(me, hit[0], hit[1], hit[2], LAND_BUILD) ? parts_strike(hit[0], hit[1], hit[2]) : -1;
            play_at(struck >= 0 ? SND_PLACE : SND_NO_TOOL, &me->body, hit[0] + 0.5f, hit[1] + 0.5f, hit[2] + 0.5f, struck == 2 ? 1.4f : struck ? 1.1f : 0.8f);
            block_hit = 0;
        }
        if (block_hit && breaks != me->seen_breaks && holds_in_hand(io, FAT) && loose_find(hit[0], hit[1], hit[2]) >= 0) { /* fat on a loose part (parts.c) */
            if (land_lets(me, hit[0], hit[1], hit[2], LAND_BUILD) && parts_grease(hit[0], hit[1], hit[2])) {
                if (!creative) me->inventory[FAT]--;
                play_at(SND_PLACE, &me->body, hit[0] + 0.5f, hit[1] + 0.5f, hit[2] + 0.5f, 0.7f);
            }
            block_hit = 0;
        }
        if (block_hit) {
            if (breaks != me->seen_breaks) {
                int broken = block_at(hit[0], hit[1], hit[2]), drop = drop_for(broken), tool, drops = 1;
                drop = cut_drop(hit[0], hit[1], hit[2], drop, &drops); /* a cut block: the halves it holds */
                int theirs = at_home && society_fire_at(hit[0], hit[1], hit[2], NULL); /* a village's great fire (works.c) */
                if (theirs) drop = AIR; /* theirs: they put it back, so it gives nothing */
                if (broken == SHARD_PILE) drops = SHARD_PILE_GIVES; /* the crystal's shards (lab.c) */
                int need = blows_for(broken, &tool);
                if (hit[0] != me->dig_x || hit[1] != me->dig_y || hit[2] != me->dig_z) me->dig_blows = 0;
                me->dig_x = hit[0]; me->dig_y = hit[1]; me->dig_z = hit[2]; me->dig_need = need;
                if (need == 0) { /* too hard by hand: a dull knock, and the app says what it needs */
                    play_at(SND_NO_TOOL, &me->body, hit[0] + 0.5f, hit[1] + 0.5f, hit[2] + 0.5f, 1.0f);
                    io->needed = palette_index(tool);
                    io->needs++;
                } else if (++me->dig_blows < need) { /* a blow: chips fly */
                    float chip[3];
                    block_color(broken, chip);
                    spawn_puff(hit[0] + 0.5f, hit[1] + 0.5f, hit[2] + 0.5f, chip, 3, (uint32_t)gm->frames);
                    play_at(blow_sound(broken), &me->body, hit[0] + 0.5f, hit[1] + 0.5f, hit[2] + 0.5f,
                            has_sound(blow_sound(broken)) ? 0.92f + 0.04f * me->dig_blows : 0.6f + 0.1f * me->dig_blows);
                } else if ((broken == CHEST && !chest_can_break(hit[0], hit[1], hit[2])) ||
                           (!creative && drop != AIR && (!me->drop_on_break || !at_home) && room_for(drop) < (broken == SHARD_PILE ? drops : 1) && ++me->bag_full_events)) {
                    /* A chest with things in it, or no room in the bag for what it gives: it
                     * holds (the screen says why). What falls to the ground needs no room. */
                    me->dig_blows = 0;
                    play_at(SND_NO_TOOL, &me->body, hit[0] + 0.5f, hit[1] + 0.5f, hit[2] + 0.5f, 1.0f);
                } else {
                    me->dig_blows = 0;
                    if (broken == CHEST) chest_broken(hit[0], hit[1], hit[2]);
                    if (broken == PORTAL && at_home) portal_broken(hit[0], hit[1], hit[2]);
                    if (broken == CAMPFIRE && survivors_fire_broken(hit[0], hit[1], hit[2])) drop = AIR; /* theirs */
                    if (at_home) society_fire_broken(hit[0], hit[1], hit[2]); /* a village's campfire: out until they light it again */
                    if (!creative && drop != AIR) yield_thing(drop, drops, hit[0], hit[1], hit[2]);
                    if (!creative && !theirs) extra_drops(broken, hit[0], hit[1], hit[2]);
                    spawn_particles(hit[0], hit[1], hit[2], broken, (uint32_t)gm->frames);
                    play_at(break_sound(broken), &me->body, hit[0] + 0.5f, hit[1] + 0.5f, hit[2] + 0.5f,
                            0.9f + 0.2f * rand01(hit[0], hit[1], hit[2]));
                    set_block(hit[0], hit[1], hit[2], AIR);
                    flood_from(hit[0], hit[1], hit[2]);
                    scripts_block("on_break", hit[0], hit[1], hit[2], broken);
                }
            } else if (block_at(before[0], before[1], before[2]) == AIR || block_at(before[0], before[1], before[2]) == WATER) {
                int selected = io->selected;
                if (selected < 0 || selected >= PALETTE_SIZE) selected = 0;
                int thing = palette[selected], block = half_block(thing) ? half_block(thing) : thing, was = block_at(before[0], before[1], before[2]);
                /* From the bag only: what is in a chest has to be taken out first. */
                if ((creative || me->inventory[thing] > 0) && block_may_change(before[0], before[1], before[2]) &&
                    land_lets(me, before[0], before[1], before[2], LAND_BUILD)) {
                    set_block(before[0], before[1], before[2], block);
                    if (half_block(thing)) set_form(before[0], before[1], before[2], half_form_for(&me->body, hit, before)); /* a half block (saw.c) */
                    if (block == COT) set_form(before[0], before[1], before[2], MAKE_FORM(SHAPE_HALF, face_dir(face_toward(me->body.yaw)), 0)); /* a cot is low, as at the Light */
                    if (collides(me->body.x, me->body.y, me->body.z) ||
                        (block == CHEST && !chest_placed(before[0], before[1], before[2])) ||
                        (block == PORTAL && !portal_placed(before[0], before[1], before[2], face_toward(me->body.yaw)))) {
                        set_block(before[0], before[1], before[2], was); /* would trap the player, or no room for another chest */
                    } else {
                        if (!creative) me->inventory[thing]--;
                        if (has_front(block)) set_facing(before[0], before[1], before[2], face_toward(me->body.yaw));
                        play_at(SND_PLACE, &me->body, before[0] + 0.5f, before[1] + 0.5f, before[2] + 0.5f, 1.0f);
                        scripts_block("on_place", before[0], before[1], before[2], block);
                        if (block == LAMPPOST) land_lamppost_put(me, before[0], before[2]); /* on free land, a claim of theirs round it */
                    }
                }
            }
        }
        me->seen_breaks = io->breaks;
        me->seen_places = io->places;
    }
}

/* Finds out where it is night: in each dimension by its own sky. */
static void nights_look(Game* gm) {
    int was = here_i;
    for (int d = 0; d < MAX_DIMS; d++) {
        if (!dims[d].used) continue;
        here_i = d;
        night_in[d] = place_night(place_sky());
    }
    game_at(gm, was);
}

/* Time passes for the world (once a step, whoever plays). */
static void step_time(Game* gm, float dt, int paused) {
    if (!gm->bench) {
        if (time_lock < 0) day_time += dt / gm->day_seconds;
        if (day_time >= 1.0f) { day_time -= 1.0f; day_count++; }
    }
    if (!paused) play_seconds += dt;
    nights_look(gm);
}

/* The mist where each player stood when it was last asked for (step_sky),
 * for the cold and the hints after it in the same step: asked of the
 * beacons and Lamp-posts again only when they moved, changed place, the
 * step is another, or a ward changed (wards_changes). */
/* Whether player s is under the ground in the world: in a cave (world.c,
 * under_earth). Only the world has caves; the other places keep their own
 * rules. */
static int in_cave(const Seat* s) { return at_home && under_earth(s->body.x, s->body.y + 0.5f, s->body.z); }

typedef struct {
    float x, z, mist;
    int dim, born, frame;
    uint32_t wards;
} MistSeen;
static MistSeen mist_seen[MAX_PLAYERS];

static float mist_remember(Game* gm, float mist) {
    int i = (int)(me - seats);
    if (i >= 0 && i < MAX_PLAYERS)
        mist_seen[i] = (MistSeen){me->body.x, me->body.z, mist, here_i, dims[here_i].born, gm->frames, wards_changes};
    return mist;
}

/* mist_at where the player is (not sheltered from it). */
static float mist_for_me(Game* gm) {
    int i = (int)(me - seats);
    if (i >= 0 && i < MAX_PLAYERS) {
        const MistSeen* m = &mist_seen[i];
        if (m->frame == gm->frames && m->x == me->body.x && m->z == me->body.z && m->dim == here_i && m->born == dims[here_i].born &&
            m->wards == wards_changes)
            return m->mist;
    }
    return mist_remember(gm, mist_at(me->body.x, me->body.z));
}

/* The sky, the sanctuary's light and the mist where the player is. */
static void step_sky(Game* gm) {
    me->sk = place_sky();
    /* Inside a lit beacon's sanctuary the night is lit by its pale light. */
    me->sanctuary = sanctuary_at(me->body.x, me->body.z);
    if (me->sanctuary > 0) {
        static const float beacon_light[3] = {0.46f, 0.53f, 0.62f}, beacon_sky[3] = {0.16f, 0.21f, 0.27f};
        for (int k = 0; k < 3; k++) {
            me->sk.ambient[k] = fmaxf(me->sk.ambient[k], beacon_light[k] * me->sanctuary);
            me->sk.sky[k] = fmaxf(me->sk.sky[k], beacon_sky[k] * me->sanctuary);
        }
    }
    /* The mist near unlit beacons; a shelter keeps it outside. */
    me->mist = me->sheltered ? 0 : mist_remember(gm, mist_given(me->body.x, me->body.z, me->sanctuary));
    if (in_lab) me->mist = fminf(1, fmaxf(0, me->lab_mist)); /* a room's mist, closing in as they walk into it */
    if (in_ante) me->mist = 0; /* moulded, stable: no mist gets in */
    if (in_cave(me)) me->mist = 0; /* under the ground: the mist stays outside */
}

/* How far the mist lets player s see, at most [far] (the view distance):
 * the rules' mist, the same for everyone and at every graphics level, which
 * the drawing never lets one see past. Closer in the mist near unlit
 * beacons, 20 blocks on the other side, and in a laboratory as its rooms
 * say (lab_sight). */
static float mist_sight(const Seat* s, float far) {
    if (in_lab) return fminf(far, lab_sight(s->mist));
    if (away) return fminf(far, 20.0f);
    return s->mist > 0 ? mixf(far, fminf(far, 26.0f), s->mist * 0.8f) : far;
}

/* How far player s sees with their own "Névoa mais densa" (the settings'
 * Avançado: 0 as the rules have it, 1 thicker, 2 thickest): closer, never
 * further than the rules' mist lets anyone see, whatever the setting says. */
static float mist_reach(const Seat* s, float far, int more) {
    static const float closer[3] = {1.0f, 0.7f, 0.5f};
    return mist_sight(s, far) * closer[more < 0 ? 0 : more > 2 ? 2 : more];
}

/* The goal, for the HUD's compass, and what the crosshair is on. */
static void step_aim(Game* gm, SharedIo* io) {
    {
    float d;
    int k = nearest_unlit(me->body.x, me->body.z, &d);
    io->beacons = beacons_present();
    io->beacons_lit = beacons_lit();
    io->beacon_distance = k >= 0 ? (int)d : 0;
    io->beacon_angle = k >= 0 ? (int)(wrap_angle(atan2f(beacon_x[k] + 0.5f - me->body.x, -(beacon_z[k] + 0.5f - me->body.z)) -
                                                 me->body.yaw) * 57.29578f)
                              : 0;
    io->goal_done = (goal_flags & GOAL_DONE) != 0;
    /* The bag left on fainting: how far, and which way. */
    if (away && bag_in_place(me)) { /* over there, the place is a new one each visit: the bag lies on its ground */
        int bx = (int)floorf(me->bag_x), bz = (int)floorf(me->bag_z);
        bx = bx < 1 ? 1 : bx > WX - 2 ? WX - 2 : bx;
        bz = bz < 1 ? 1 : bz > WZ - 2 ? WZ - 2 : bz;
        me->bag_x = bx + 0.5f;
        me->bag_z = bz + 0.5f;
        me->bag_y = top_at(bx, bz) + 1.0f;
    }
    io->bag_shown = bag_in_place(me);
    if (io->bag_shown) {
        float bx = me->bag_x - me->body.x, bz = me->bag_z - me->body.z;
        io->bag_distance = (int)sqrtf(bx * bx + bz * bz);
        io->bag_angle = (int)(wrap_angle(atan2f(bx, -bz) - me->body.yaw) * 57.29578f);
    }
    io->play_seconds = (int)play_seconds;
    io->done_seconds = (int)done_seconds;
    io->mist_percent = (int)(me->mist * 100);
    int aim[3], aim_before[3];
    int aimed = raycast(&me->body, aim, aim_before);
    io->aiming_beacon = aimed && block_at(aim[0], aim[1], aim[2]) == BEACON_OFF;
    float o[3] = {me->body.x, me->body.y + EYE_HEIGHT, me->body.z};
    float dir[3] = {cosf(me->body.pitch) * sinf(me->body.yaw), sinf(me->body.pitch), -cosf(me->body.pitch) * cosf(me->body.yaw)};
    float note_t, block_t = 1e9f;
    if (aimed) {
        float lo[3] = {(float)aim[0], (float)aim[1], (float)aim[2]}, hi[3] = {aim[0] + 1.0f, aim[1] + 1.0f, aim[2] + 1.0f};
        if (!ray_box(o, dir, lo, hi, 10.0f, &block_t)) block_t = 1e9f;
    }
    int aimed_note = note_on_ray(o, dir, 3.5f, &note_t);
    me->aiming_note = aimed_note >= 0 && note_t < block_t;
    me->aiming_pickup = at_home && pickup_on_ray(o, dir, 3.5f, &note_t) >= 0 && note_t < block_t;
    me->aiming_survivor = (survivor_on_ray(o, dir, 4.0f, &note_t) >= 0 || caio_on_ray(o, dir, 4.0f, &note_t)) &&
                          note_t < block_t;
    /* Looking away from a block that was being dug starts it over. */
    if (!aimed || aim[0] != me->dig_x || aim[1] != me->dig_y || aim[2] != me->dig_z) me->dig_blows = 0;
    io->dig_percent = me->dig_blows > 0 && me->dig_need > 0 ? me->dig_blows * 100 / me->dig_need : 0;
    io->notes_found = (int)(goal_flags >> NOTE_SHIFT);
    }
}

/* Recipes asked for. */
static void step_craft(Game* gm, SharedIo* io) {
    int crafts = io->crafts;
    if (crafts != me->seen_crafts) {
        uint8_t recipe[8];
        memcpy(recipe, io->craft, sizeof recipe);
        int times = crafts - me->seen_crafts, made = 0;
        if (times < 1 || times > 64) times = 1;
        int here = stations_near(me->body.x, me->body.y + 0.5f, me->body.z); /* now, not at the last check */
        for (int t = 0; t < times && !creative; t++)
            made += craft(recipe, here, me->body.x, me->body.y + 0.5f, me->body.z);
        if (made && recipe[4] < PALETTE_SIZE) scripts_thing("on_craft", palette[recipe[4]], made * recipe[5]);
        if (made && recipe[4] < PALETTE_SIZE) society_saw(palette[recipe[4]], me->body.x, me->body.z); /* who is near learns it (society.c) */
        if (made) {
            play_sound(craft_sound(recipe), 0.6f, 0, 1.0f);
            world_changed = 1; /* the inventory is in the save */
        } else if (!creative) {
            play_sound(SND_CRAFT_FAIL, 0.5f, 0, 1.0f);
        }
        me->seen_crafts = crafts;
    }
}

/* Four times a second: whether the player is sheltered and what
 * workstations are near. */
static void step_shelter(Game* gm, float dt) {
    if ((me->shelter_timer -= dt) <= 0 || gm->frames == 0) {
        me->shelter_timer = 0.25f;
        me->sheltered = !gm->bench && !in_lab && shelter_at(me->body.x, me->body.y, me->body.z);
        me->stations = stations_near(me->body.x, me->body.y + 0.5f, me->body.z);
    }
}

/* What lies around and who walks, for the world (once a step): the day's
 * pickups, the tame creatures, the survivors, what fell where blocks broke. */
static void step_world(Game* gm, float dt, int paused) {
    double t = part_begin();
    if (gm->survival && at_home) {
        if (pickups_day != (int)day_count) place_pickups(gm->spawn_x, gm->spawn_z);
        else follow_pickups();
    }
    part_end(PART_PICKUPS, t);
    if (!paused) {
        t = part_begin();
        update_creatures(dt, (uint32_t)gm->frames);
        part_end(PART_CREATURES, t);
        t = part_begin();
        if (at_home || away) update_survivors(dt, gm->is_night, (uint32_t)gm->frames); /* the world's, or Caio over there */
        part_end(PART_SURVIVORS, t);
        t = part_begin();
        voice_world_step(dt); /* the survivors pass words on, and talk aloud near a player (voice.c) */
        part_end(PART_VOICE, t);
        t = part_begin();
        if (at_home) drops_fall(dt);
        part_end(PART_DROPS, t);
        t = part_begin();
        society_step(); /* the sanctuaries' accounts, one a step (society.c) */
        part_end(PART_SOCIETY, t);
    }
}

/* Walking up to what fell where blocks broke picks it up, and so with the
 * bag left on fainting. */
static void step_things(Game* gm, SharedIo* io, int paused) {
    if (!paused) {
        int took = drops_take(me->body.x, me->body.y, me->body.z);
        if (took != AIR) {
            io->picked = palette_index(took);
            io->picks++;
            play_sound(SND_PICKUP, 0.5f, 0, 1.1f);
        }
    }
    io->drops = drops_count();
    /* The bag left on fainting: walking up to it takes it all back. */
    if (take_bag(me->body.x, me->body.y, me->body.z)) {
        io->bags++;
        play_sound(SND_PICKUP, 0.8f, 0, 0.9f);
    }
}

/* A deal with a survivor, the open chest, and what the bag and the base hold. */
static void step_chest(Game* gm, SharedIo* io) {
    /* A deal from the speech panel: hand over what a survivor asked for, or trade. */
    if (io->deals != me->seen_deals) {
        me->seen_deals = io->deals;
        int thing = voice_deal_thing(io->deal_index, io->deal_kind); /* what a word missed just before may have meant */
        if (make_deal(io->deal_index, io->deal_kind, me->body.x, me->body.z)) {
            play_sound(SND_PICKUP, 0.6f, 0, 0.8f);
            voice_dealt(io->deal_index, thing);
        }
    }
    step_voice(io, gm->is_night); /* something said aloud to a survivor (voice.c) */
    /* An open chest: things moved between it and the bag, closed from the
     * screen, or closed by walking away from it. */
    if (me->chest_open >= 0) {
        const Chest* c = &chests[me->chest_open];
        float dx = c->x + 0.5f - me->body.x, dz = c->z + 0.5f - me->body.z;
        if (!c->used || block_at(c->x, c->y, c->z) != CHEST || dx * dx + dz * dz > 6 * 6 || away) me->chest_open = -1;
    }
    if (io->chest_moves != me->seen_chest_moves) {
        me->seen_chest_moves = io->chest_moves;
        int p = io->chest_move_thing;
        if (me->chest_open >= 0 && p >= 0 && p < PALETTE_SIZE && chest_move(me->chest_open, palette[p], io->chest_move_n))
            play_sound(SND_PICKUP, 0.4f, 0, 1.2f);
    }
    if (io->chest_closes != me->seen_chest_closes) {
        me->seen_chest_closes = io->chest_closes;
        me->chest_open = -1;
    }
    io->chest_open = me->chest_open;
    io->bag_kinds = creative ? 0 : bag_kinds();
    io->chest_kinds = me->chest_open >= 0 ? chest_kinds(&chests[me->chest_open]) : 0;
    int in_base_now[MAX_CHESTS], in_base_count = base_chests(me->body.x, me->body.y + 0.5f, me->body.z, in_base_now);
    for (int p = 0; p < PALETTE_SIZE; p++) {
        int t = palette[p];
        int base = base_count_in(t, in_base_now, in_base_count);
        IO_COUNT(io, base_counts, p) = (int16_t)(creative ? 0 : base > 32767 ? 32767 : base);
        IO_COUNT(io, chest_counts, p) = (int16_t)(me->chest_open >= 0 ? chests[me->chest_open].count[t] : 0);
    }
    io->bag_full = me->bag_full_events;
    io->chest_events = me->chest_events;
    io->chest_said = me->chest_said;
}

/* What a survivor said: passed on to whoever shows the screen. */
static void step_heard(Game* gm, SharedIo* io) {
    if (me->heard_count != me->seen_heard) {
        me->seen_heard = me->heard_count;
        io->talk_index = me->heard.index;
        io->talk_who = me->heard.who;
        io->talk_kind = me->heard.kind;
        io->talk_variant = me->heard.variant;
        io->talk_name = me->heard.name;
        io->talk_trade = me->heard.trade;
        io->talk_temper = me->heard.temper;
        io->talk_belief = me->heard.belief;
        io->talk_request[0] = me->heard.request[0];
        io->talk_request[1] = me->heard.request[1];
        for (int k = 0; k < 3; k++) io->talk_offer[k] = me->heard.offer[k];
        io->voice_word = (uint8_t)me->heard.word;
        io->talks++;
    }
}

/* The night creatures, for the world (once a step, not while paused). */
static void step_night_world(Game* gm, float dt) {
    if (at_home) respawn_creatures(dt, gm->is_night, (uint32_t)gm->frames);
    for (int i = 0; i < MAX_NIGHT; i++) {
        was_alive[i] = night[i].alive != 0;
        was_hunting[i] = night[i].alive ? night[i].hunting : HUNT_NO;
    }
    update_night(dt, (uint32_t)gm->frames, gm->is_night);
}

/* What the player hears of the creatures, and being grabbed (not while paused). */
static void step_night(Game* gm, SharedIo* io, float dt) {
    if (me->grabbed_now) {
        me->grabbed_now = 0;
        io->hurts++; /* the screen flashes */
        play_sound(SND_STEP, 0.9f, 0, 0.45f);
        play_sound(SND_NOC_DRAG, 0.7f, 0, 1.0f);
        printf("blocks: grabbed by a night creature\n");
    }
    /* Their sounds: a snap when one finds the player, its breath
     * close by, a hiss when one fades into smoke. Each player hears their
     * own (play_from, not play_at): the others near hear theirs in their
     * own step, not once more for each player there. */
    me->breath_wait -= dt;
    for (int i = 0; i < MAX_NIGHT; i++) {
        const Creature* c = &night[i];
        float ddx = c->x - me->body.x, ddz = c->z - me->body.z;
        if (was_alive[i] && !c->alive && ddx * ddx + ddz * ddz < 20 * 20)
            play_from(SND_NOC_FADE, &me->body, c->x, c->y + 1, c->z, 1.0f);
        if (!c->alive) continue;
        /* Its call: the stalk begins (the warning, an ambush's too), or the bait shows itself; one waiting hidden is still. */
        if ((c->hunting == HUNT_YES && was_hunting[i] != HUNT_YES) || (c->hunting == HUNT_BAIT && was_hunting[i] == HUNT_NO))
            play_from(SND_NOC_NOTICE, &me->body, c->x, c->y + 1, c->z, 1.0f);
        if (me->breath_wait <= 0 && me->grab_by < 0 && ddx * ddx + ddz * ddz < 6 * 6) {
            play_from(SND_NOC_BREATH, &me->body, c->x, c->y + 1.4f, c->z, 0.95f + 0.1f * rand01(gm->frames, i, 7));
            me->breath_wait = 4 + 3 * rand01(gm->frames, i, 8);
        }
    }
    /* The tame creatures call now and then, the nearest by day. */
    if ((me->call_wait -= dt) <= 0 && !away) {
        me->call_wait = 7 + 9 * rand01(gm->frames, 11, 12);
        int best = -1;
        float best_d = 14 * 14;
        for (int i = 0; i < MAX_CREATURES; i++) {
            if (!creatures[i].alive) continue;
            float ddx = creatures[i].x - me->body.x, ddz = creatures[i].z - me->body.z, d = ddx * ddx + ddz * ddz;
            if (d < best_d) { best_d = d; best = i; }
        }
        if (best >= 0 && !gm->is_night)
            play_from(SND_CREATURE, &me->body, creatures[best].x, creatures[best].y + 0.6f, creatures[best].z,
                    0.9f + 0.2f * rand01(gm->frames, best, 13));
    }
    if (me->grab_grace > 0) me->grab_grace -= dt;
}

/* What the player asked about their group (the menu), and invitations growing old. */
static void step_group(SharedIo* io, float dt) {
    group_tick(me, dt);
    if (io->group_asks == me->seen_group_asks) return;
    me->seen_group_asks = io->group_asks;
    switch (io->group_ask & 0xff) {
    case GROUP_ASK_INVITE: group_invite(me, io->group_ask >> 8 & 0xff); break;
    case GROUP_ASK_ACCEPT: group_accept(me); break;
    case GROUP_ASK_DECLINE: group_decline(me); break;
    case GROUP_ASK_LEAVE: group_leave(me); break;
    case GROUP_ASK_STAY: me->group_stays = 1; break; /* when the group goes, without them */
    case GROUP_ASK_GO: me->group_stays = 0; break;
    default: break;
    }
}

/* Held and dragged by a night creature, taken to the other side, and the
 * ways in and out of it. */
static void step_grab(Game* gm, SharedIo* io, float dt, int paused) {
    int taken = 0;
    if (me->grab_by >= 0 && !paused) {
        Creature* g = &night[me->grab_by];
        me->grab_time += dt;
        if ((me->drag_wait -= dt) <= 0) {
            me->drag_wait = 3.5f;
            if (me->grab_time > 1) play_sound(SND_NOC_DRAG, 0.6f, 0, 0.95f + 0.1f * rand01(gm->frames, 9, 9));
        }
        me->grab_escape -= 0.04f * dt; /* the grip tightens again */
        if (me->grab_escape < 0) me->grab_escape = 0;
        /* Pulled along behind it: the player follows its path, hopping up
         * where it climbs. Caught on a wall, the grip slips. */
        float tx = g->x - sinf(g->yaw) * 0.8f, tz = g->z + cosf(g->yaw) * 0.8f;
        float gx = tx - me->body.x, gz = tz - me->body.z, gap = sqrtf(gx * gx + gz * gz);
        float pull = dt * 6 < 1 ? dt * 6 : 1;
        move_player(&me->body, gx * pull, 0, gz * pull);
        if (me->body.on_ground && (g->y > me->body.y + 0.5f || gap > 1.3f)) { me->body.vy = 7.5f; me->body.on_ground = 0; }
        if (gap > 3.0f) { /* the player caught on something: it comes back for them */
            g->x = me->body.x + sinf(g->yaw) * 0.8f;
            g->z = me->body.z - cosf(g->yaw) * 0.8f;
            g->y = me->body.y;
            me->drag_yaw += 1.2f;
        }
        /* Light close by (not in the mist) makes it let go. */
        if (mist_at(me->body.x, me->body.z) < 0.5f && lamp_near(me->body.x, me->body.y + 1, me->body.z, 3)) me->grab_escape = 1;
        if (me->grab_escape >= 1) {
            spawn_puff(g->x, g->y + 1.0f, g->z, night_color, 10, (uint32_t)gm->frames);
            scare(g, me->body.x, me->body.z, 3.0f);
            g->stun = 3.0f;
            g->vy = 4.0f;
            g->on_ground = 0;
            g->cooldown = 3.0f;
            me->grab_by = -1;
            me->grab_grace = 2.5f;
            play_sound(SND_JUMP, 0.6f, 0, 0.7f);
            play_player(PS_FREE, 0.8f);
            printf("blocks: got free\n");
        } else if (me->grab_time >= (away ? GRAB_SECONDS * 0.66f : GRAB_SECONDS)) {
            taken = 1;
        }
    }
    if (taken && !away) {
        /* Dragged through the mist, to the other side: alone. Whoever wants
         * them back goes after them through the portal. */
        io->takes++;
        me->health = MAX_HEALTH;
        play_player(PS_TAKEN, 1.0f);
        if (me->grab_by >= 0) night[me->grab_by].alive = 0; /* it went with them */
        me->grab_by = -1;
        printf("blocks: the player was taken\n");
        if (enter_other_side(me, io->takes)) {
            nights_look(gm);
            game_for(gm, me);
            play_player(PS_WAKE_OTHER, 0.9f);
        } else { /* no room for the other side: awake at the start instead, well again */
            me->grab_grace = 4.0f;
            me->body.x = gm->spawn_x;
            me->body.y = gm->spawn_y;
            me->body.z = gm->spawn_z;
            me->body.vy = 0;
            me->wake_in = 2.5f;
        }
        world_changed = 1;
    } else if (taken) { /* caught over there: a death. What they carried stays there, in a bag; they wake in the Light, and the others stay */
        io->deaths++;
        me->health = MAX_HEALTH;
        if (me->grab_by >= 0) night[me->grab_by].alive = 0;
        me->grab_by = -1;
        leave_bag_away(me->body.x, me->body.y, me->body.z);
        play_player(PS_FAINT, 0.9f);
        me->wake_in = 2.5f;
        leave_other_side(me, 1, gm->spawn_x, gm->spawn_y, gm->spawn_z);
        game_for(gm, me);
        world_changed = 1;
    }
    if (away && !paused) {
        /* The way back hums: follow it. Walking into the Light's rift brings
         * the one who does to the Light in our world, by themselves. */
        if ((me->hum -= dt) <= 0 && !hum_plays()) {
            me->hum = 2.2f;
            play_from(SND_CHIRP, &me->body, exit_x, exit_y + 1, exit_z, 0.45f);
        }
        if (haven_at_rift() && me->grab_by < 0 && me->grab_grace <= 0) {
            leave_other_side(me, 0, gm->spawn_x, gm->spawn_y, gm->spawn_z);
            game_for(gm, me);
            play_sound(SND_CHIRP, 0.7f, 0, 1.3f);
            world_changed = 1;
        }
    } else if ((portal_here || (at_home && haven_y >= 0)) && me->grab_by < 0 && me->grab_grace <= 0 && !paused) {
        /* Walking into the portal, or into the rift of the Light: the other side,
         * on purpose (to fetch someone who was dragged there, say). */
        float dx = portal_x - me->body.x, dz = portal_z - me->body.z;
        int by_rift = at_home && haven_at_rift();
        int at_portal = by_rift || (portal_here && dx * dx + dz * dz < 0.8f && fabsf(me->body.y - portal_y) < 2.0f);
        if (at_portal && group_may_cross(me)) {
            /* Their group goes with them, each member a player entering; the
             * rest of the world stays where it is. */
            Seat *acting = me, *going[MAX_PLAYERS];
            int count = group_members_here(me, going), visit = io->takes + (int)day_count + 1;
            play_sound(SND_CHIRP, 0.7f, 0, 0.5f);
            for (int k = 0; k < count; k++) {
                if (!enter_other_side(going[k], visit)) continue;
                nights_look(gm);
                game_for(gm, going[k]);
                if (by_rift) { /* out of the rift over there, in its station's hall */
                    int cx, g, cz;
                    if (haven_in_place(&cx, &g, &cz)) haven_spot_at(cx, g, cz, k, &going[k]->body.x, &going[k]->body.y, &going[k]->body.z);
                }
                play_player(PS_WAKE_OTHER, 0.9f);
            }
            game_for(gm, acting);
            world_changed = 1;
            at_portal = 0;
        } else if (at_portal && !me->at_portal) {
            me->portal_waits++; /* someone of the group is far: their screen says so */
        }
        me->at_portal = at_portal;
    }
    io->portal_waits = me->portal_waits;
    io->grab_percent = me->grab_by >= 0 ? (int)(me->grab_escape * 100) : 0;
}

/* Hunger and cold. Returns the health they wear away per second. */
static float step_survival(Game* gm, float dt, int paused) {
    float wear = 0; /* health lost per second to hunger and cold */
    if (gm->survival && !paused) {
        /* Warmth: the night, water, the mist and the other side take it;
         * the day, a shelter and a fire nearby give it back. A coat
         * keeps most of it in. */
        int cave = in_cave(me);
        float mist_here = me->sheltered || cave ? 0 : mist_for_me(gm);
        if (laws_cold_mode == COLD_TEMPERATURE && at_home) /* by the temperature (laws.c) */
            me->cold_rate = laws_body_rate(me, (uint32_t)gm->frames, mist_here, me->sheltered, me->in_water, me->inventory[COAT] > 0,
                                           me->food > 0);
        else if (me->stations) me->cold_rate = 0.6f;
        else if (me->in_water) me->cold_rate = -0.12f;
        else if (away) me->cold_rate = -0.05f;
        else if (in_ante) me->cold_rate = 0.08f; /* lit and closed */
        else if (in_lab) me->cold_rate = lab_room_lit(lab_room_at(me->body.x, me->body.z)) ? 0.08f : -0.03f; /* cold stone, until the power is back */
        else if (cave) me->cold_rate = -0.03f; /* out of the wind, but the stone is cold: a fire is what warms (stations, above) */
        else if (gm->is_night) me->cold_rate = me->sheltered || me->sanctuary > 0.5f ? 0.08f : -(0.045f + 0.02f * mist_here);
        else me->cold_rate = mist_here > 0.5f ? -0.02f : 0.15f;
        if (laws_cold_mode == COLD_OFF) { /* no cold in this world */
            me->cold_rate = 0;
            me->warmth = MAX_WARMTH;
        } else if (me->cold_rate < 0 && me->inventory[COAT] && !(laws_cold_mode == COLD_TEMPERATURE && at_home)) me->cold_rate *= 0.35f;
        if (me->cold_rate < 0) me->cold_rate *= script_cold;
        /* In the build mode hunger and cold wait, as the body does:
         * a fire still warms. */
        if (me->build && me->cold_rate < 0) me->cold_rate = 0;
        if (!script_no_cold) me->warmth = fminf(MAX_WARMTH, fmaxf(0, me->warmth + me->cold_rate * dt));
        /* A full belly lasts a little more than a day; cold makes it empty faster. */
        float hunger = MAX_FOOD / (gm->day_seconds * 1.2f) * (me->warmth <= 0 ? 2.0f : me->warmth < 3 ? 1.5f : 1.0f);
        if (!script_no_hunger && !me->build) me->food = fmaxf(0, me->food - hunger * script_hunger * dt);
        if (me->food <= 0) wear += 1 / 8.0f;
        if (me->warmth <= 0) wear += 1 / 10.0f;
        if (!me->build) me->health -= wear * dt; /* in the build mode the body is kept (build.c) */
    }
    return wear;
}

/* Hint lines: the protagonist says what they feel or see. */
static void step_hints(Game* gm, SharedIo* io, float dt, int paused) {
    if (!paused && gm->frames > 60) {
        if (gm->survival) {
            if (me->cold_rate < 0 && me->warmth < 7 && me->prev_warmth >= 7) say_hint(HINT_COLD_1, 120);
            if (me->warmth < 4 && me->prev_warmth >= 4) say_hint(HINT_COLD_2, 120);
            if (me->warmth <= 1 && me->prev_warmth > 1) say_hint(HINT_FREEZING, 60);
            if (me->food < MAX_FOOD / 2 && me->prev_food >= MAX_FOOD / 2) say_hint(HINT_HUNGRY, 180);
            if (me->food <= 0.5f && me->prev_food > 0.5f) say_hint(HINT_STARVING, 90);
            if (me->stations && !me->prev_stations && me->warmth < 6) {
                if (me->warmth < 3 && has_player_sound(PS_WARM)) play_player(PS_WARM, 0.8f); /* a sigh at the fire */
                else say_hint(HINT_WARM, 60);
            }
            /* Shivering in the cold, and the belly when it is nearly empty. */
            if ((me->shiver_wait -= dt) <= 0 && me->warmth < 3 && me->cold_rate < 0 && hint_silence() > 3) {
                play_player(PS_COLD, 0.7f);
                me->shiver_wait = 20 + 10 * rand01(gm->frames, 21, 22);
            }
            if ((me->belly_wait -= dt) <= 0 && me->food < MAX_FOOD / 4 && hint_silence() > 3) {
                play_player(PS_HUNGRY, 0.7f);
                me->belly_wait = 40 + 20 * rand01(gm->frames, 23, 24);
            }
        }
        me->prev_warmth = me->warmth;
        me->prev_food = me->food;
        me->prev_stations = me->stations;
        float sun = me->sk.sun_dir[1];
        if (at_home && sun < 0.12f && me->prev_sun >= 0.12f && me->prev_sun < 0.5f) say_hint(HINT_DUSK, 300);
        me->prev_sun = sun;
        float mist_now = me->sheltered ? 0 : mist_for_me(gm);
        if (at_home && mist_now > 0.45f && me->prev_mist <= 0.45f) say_hint(HINT_MIST, 120);
        me->prev_mist = mist_now;
        int hunting = 0;
        for (int i = 0; i < MAX_NIGHT; i++) hunting += night[i].alive && night[i].hunting;
        if (hunting && !me->prev_hunting) say_hint(HINT_NOC, 45);
        me->prev_hunting = hunting;
        if (me->sheltered && !me->prev_sheltered && (gm->is_night || away)) {
            if (hunting && has_player_sound(PS_SHELTER)) play_player(PS_SHELTER, 0.8f); /* safe: the breath slows */
            else say_hint(HINT_SHELTER, 120);
        }
        me->prev_sheltered = me->sheltered;
        if (io->needs != me->prev_needs) say_hint(HINT_TOOL, 90);
        me->prev_needs = io->needs;
        if (io->notes_opened != me->prev_notes) say_hint(HINT_NOTE, 120);
        me->prev_notes = io->notes_opened;
        int lit = beacons_lit();
        if (me->prev_lit >= 0 && lit > me->prev_lit) say_hint(HINT_BEACON, 10);
        me->prev_lit = lit;
        /* The other side: where am I, a few seconds after waking; then the hum. */
        me->away_time = away ? (me->prev_away ? me->away_time + dt : 0) : 0;
        if (away && me->away_time >= 3.5f && me->away_time - dt < 3.5f) say_hint(HINT_OTHER_SIDE, 30);
        if (away) {
            float hx = exit_x - me->body.x, hz = exit_z - me->body.z;
            if (hx * hx + hz * hz < 24 * 24) say_hint(HINT_HUM, 600);
        }
        me->prev_away = away;
    }
}

/* Health: hurt, fainting and waking at the start, and getting better. */
static void step_health(Game* gm, SharedIo* io, float dt, int paused, int damage, float wear) {
    if (me->build) damage = 0; /* the body is kept while its player builds (build.c) */
    if ((damage > 0 && !creative) || me->health <= 0) {
        if (damage > 0) {
            me->health -= damage;
            me->calm = 6;
            io->hurts++;
            play_sound(SND_STEP, 0.9f, 0, 0.55f);
            if (me->health > 0) play_player(PS_HURT, 0.8f);
        }
        if (me->health <= 0) { /* fainted: wake up at the starting point, without what was carried */
            int below = in_lab; /* in a laboratory: at its entrance, with everything, and what was turned on stays on */
            int over_there = away && haven_y >= 0; /* as being caught there: the bag stays where they fell, and they wake in the Light */
            if (over_there) leave_bag_away(me->body.x, me->body.y, me->body.z);
            else if (!below && !in_ante) leave_bag(me->body.x, me->body.y, me->body.z);
            if (away) { /* over there: back in our world, in the Light (or at the start of a world without one) */
                leave_other_side(me, 1, gm->spawn_x, gm->spawn_y, gm->spawn_z);
                game_for(gm, me);
            }
            me->food = fmaxf(me->food, 4.0f); /* a little strength comes back */
            me->warmth = fmaxf(me->warmth, 6.0f);
            io->deaths++;
            me->health = MAX_HEALTH;
            play_player(PS_FAINT, 0.9f);
            me->wake_in = 2.5f;
            if (!over_there) {
                me->body.x = gm->spawn_x;
                me->body.y = gm->spawn_y;
                me->body.z = gm->spawn_z;
            }
            me->body.vy = 0;
            if (below) lab_wake(me);
            if (in_ante) ante_wake(me);
            /* The night creatures after them are gone (those nearer to another
             * player stay with that one). */
            for (int i = 0; i < MAX_NIGHT; i++) {
                Seat* other = held_by(i);
                if (!other || other == me) other = night_target(night[i].x, night[i].z);
                if (other == me || !other->used) night[i].alive = 0;
            }
            me->grab_by = -1;
            /* Living in the laboratory: on their cot there, from the world or from the laboratory itself. */
            int bed = !over_there && !in_ante && lab_bed_wake(me);
            if (bed) game_for(gm, me);
            printf("blocks: the player fainted and woke up at the %s\n",
                   bed ? "laboratory, where they live" : below ? "laboratory's entrance" : in_ante ? "middle of an Antessala" : over_there ? "Light" : "start");
        }
    } else if (!paused && (me->calm -= dt) <= 0 && me->health < MAX_HEALTH && wear <= 0 &&
               (!gm->survival || me->food >= MAX_FOOD / 2)) {
        me->health += dt / 4.0f; /* a point every four seconds, while fed */
        if (gm->survival) me->food -= dt / 4.0f * 0.3f;
        if (me->health > MAX_HEALTH) me->health = MAX_HEALTH;
    }
    if (me->wake_in > 0 && (me->wake_in -= dt) <= 0) play_player(PS_WAKE, 0.8f); /* coming to, at the start */
}

/* What the screen shows of the player's state: the clock, what they carry,
 * the danger near, and how they are. */
static void step_report(Game* gm, SharedIo* io) {
    io->clock_minutes = (int)(shown_time() * 1440.0f) % 1440;
    io->day = (int)day_count + 1;
    for (int k = 0; k < PALETTE_SIZE; k++) {
        IO_COUNT(io, all_counts, k) = (int16_t)me->inventory[palette[k]];
        if (k < 16) io->counts[k] = io->all_counts[k];
    }
    int night_near = 0;
    for (int i = 0; i < MAX_NIGHT; i++) {
        float dx = night[i].x - me->body.x, dz = night[i].z - me->body.z;
        night_near += night[i].alive && dx * dx + dz * dz < 24 * 24;
    }
    io->night_near = night_near;
    me->health = me->health;
    io->food_tenths = (int)ceilf(me->food * 10 - 0.01f);
    io->warmth_tenths = (int)ceilf(me->warmth * 10 - 0.01f);
    io->survival_flags = (gm->survival ? me->stations : 0) | (gm->survival && me->cold_rate < 0 ? SURVIVAL_COLD : 0) |
                         (gm->survival && me->stations ? SURVIVAL_WARMING : 0);
    io->health_tenths = (int)ceilf(me->health * 10 - 0.01f);
    io->story_flags = (me->grab_by >= 0 ? STORY_GRABBED : 0) | (me->sheltered ? STORY_SHELTERED : 0) |
                      (me->aiming_note ? STORY_AIM_NOTE : 0) | (away ? STORY_AWAY : 0) |
                      (me->aiming_pickup ? STORY_AIM_PICKUP : 0) | (me->aiming_survivor ? STORY_AIM_SURVIVOR : 0) |
                      ((goal_flags & GOAL_STUMBLE) ? STORY_STUMBLED : 0);
}

/* ---- One step ---------------------------------------------------------- */

/* Advances the game by dt seconds (0 while paused) for every seat in use:
 * what each player asks for in their SharedIo, and what their screen shows
 * written back there. What belongs to the world (time, creatures, the
 * survivors, mods) moves once, between the players' own steps. The world
 * stands still only while every player has it paused. */
static void game_step_all(Game* gm, float dt) {
    double step_t = part_begin();
    int paused = 1, damage[MAX_PLAYERS] = {0};
    Seat* first = NULL;
    for (int i = MAX_PLAYERS - 1; i >= 0; i--)
        if (seats[i].used && seats[i].io) {
            first = &seats[i];
            paused = paused && seats[i].io->paused != 0;
        }
    if (!first) return;
/* Each player in turn, the rules acting for them where they are; and each
 * dimension someone is in, the rules acting there (for its first player,
 * should something be heard). */
#define EACH_SEAT \
    for (int i = 0; i < MAX_PLAYERS; i++) \
        if (seats[i].used && seats[i].io && (game_for(gm, &seats[i]), 1))
#define EACH_PLACE \
    for (int d = 0; d < MAX_DIMS; d++) \
        if (dims[d].used && (game_at(gm, d), me = nearest_seat(0, 0), seat_here(me)))

    zones_check(); /* the Lamp-posts as the zone map knows them (zones.c) */
    drafting_step_begin(); /* the blocks the build mode may put this step, everyone's (drafts.c) */
    double t;
    EACH_SEAT {
        /* The player's own settings (the pause menu), for any world. */
        me->drop_on_break = me->io->drop_on_break != 0;
        me->craft_bag_first = me->io->craft_bag_first != 0;
        t = part_begin();
        step_build(me->io, dt, paused); /* before walking: in the build mode the body stays */
        part_end(PART_BUILD, t);
        land_border(me, dt, gm->frames); /* the land's edges their screen draws, when they matter (land.c) */
        t = part_begin();
        damage[i] = step_move(gm, me->io, dt, paused);
        part_end(PART_MOVE, t);
        t = part_begin();
        step_use(gm, me->io);
        if (me->io->cut_asks != me->seen_cuts) { /* a cut asked for in so many words (saw.c) */
            me->seen_cuts = me->io->cut_asks;
            if (saw_in_hand(me->io)) step_saw(me->io);
        }
        part_end(PART_USE, t);
    }
    step_time(gm, dt, paused);
    t = part_begin();
    laws_step(gm->frames, dt, paused); /* heat (laws.c) */
    pressure_step(gm->frames, dt, paused); /* pressure (pressure.c) */
    parts_step(gm->frames, dt, paused); /* what is loose moves (parts.c) */
    part_end(PART_LAWS, t);
    t = part_begin();
    if (gm->frames % 120 == 0) land_tick(); /* whose people are here (land.c) */
    part_end(PART_LAND, t);
    EACH_SEAT {
        t = part_begin();
        step_sky(gm);
        part_end(PART_SKY, t);
        t = part_begin();
        step_aim(gm, me->io);
        step_craft(gm, me->io);
        step_portal_asks(me->io);
        step_pocket_key(me->io, dt, paused);
        key_guest_step(me);
        game_for(gm, me);
        step_shelter(gm, dt);
        part_end(PART_AIM, t);
    }
    EACH_PLACE step_world(gm, dt, paused);
    EACH_SEAT {
        t = part_begin();
        step_things(gm, me->io, paused);
        step_chest(gm, me->io);
        step_heard(gm, me->io);
        part_end(PART_THINGS, t);
    }
    if (!paused) EACH_PLACE {
        t = part_begin();
        step_night_world(gm, dt);
        part_end(PART_NIGHT, t);
        t = part_begin();
        step_lab_place(dt, (uint32_t)gm->frames);
        part_end(PART_LAB, t);
    }
    EACH_SEAT {
        t = part_begin();
        if (!paused) step_night(gm, me->io, dt);
        part_end(PART_HEARD, t);
        t = part_begin();
        step_group(me->io, dt);
        step_grab(gm, me->io, dt, paused);
        if (step_lab(me->io, dt, paused, gm->frames)) { /* down into a laboratory, or back up */
            nights_look(gm);
            game_for(gm, me);
        }
        part_end(PART_GRAB, t);
    }
    game_for(gm, first); /* a mod's own step acts for the first player */
    t = part_begin();
    if (!paused) scripts_tick(dt);
    part_end(PART_MODS, t);
    EACH_SEAT {
        t = part_begin();
        float wear = step_survival(gm, dt, paused);
        step_health(gm, me->io, dt, paused, damage[i], wear);
        part_end(PART_SURVIVAL, t);
        t = part_begin();
        step_hints(gm, me->io, dt, paused);
        step_report(gm, me->io);
        notebook_taught_note(gm->frames); /* what residents taught them, for their notebook (plans.c) */
        tips_step(gm, me->io, dt, paused);
        part_end(PART_HINTS, t);
    }
#undef EACH_SEAT
#undef EACH_PLACE
    t = part_begin();
    dims_tidy(); /* what nobody is in any more leaves memory */
    part_end(PART_TIDY, t);
    game_for(gm, first);
    gm->frames++;
    step_parts_steps++;
    step_end(step_t);
}

/* A game played alone: one step for the player in the first seat. */
static void game_step(Game* gm, SharedIo* io, float dt) {
    seats[0].used = 1;
    seats[0].io = io;
    game_step_all(gm, dt);
}
