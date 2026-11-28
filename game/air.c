/* Wardlight: the finest graphics' air (GRAPHICS_FINE): the mist with a body
 * and the light the air catches between the eye and the world, drawn apart
 * from the world and laid over it (the shaders are fine_vs, air_fs and
 * air_lay_fs in shaders.c). The world is drawn into a picture of its own
 * with its depth, as the other levels draw it; the air is worked out for
 * each line of sight as far as what is seen; then it is blended onto the
 * world, and that goes to the frame.
 * Drawing only (see blocks.c): the rules do not need it.
 *
 * What keeps it cheap, so that it fits its budget:
 *   - the air is worked out at a sixteenth of the pixels (a quarter of the
 *     width and of the height) and spread when it is laid;
 *   - a lamp's light along a line of sight is one sum in closed form, and a
 *     line that passes beyond a light's reach skips it;
 *   - the mist is four steps a line, each offset differently from one pixel
 *     and one frame to the next, and what the last frame found at the same
 *     point of the world is mixed in (a few steps a frame, many over a few);
 *     with the view standing still, the air is worked out every other frame;
 *   - in the plain air of a day (no light glowing, none of the rules' mist
 *     round the eye, no night) none of it is drawn at all;
 *   - its noise is one small flat texture made once (half the fetch of a
 *     solid one), leaning with the height; where the rules' mist is, and
 *     the ground under it, a map of 32 x 32 cells made two rows a frame. */

/* The air's picture is this many times narrower and lower than the world's:
 * AIR_DIV, or AIR_DIV_SHARP with the settings' "Nitidez do ar" (pesado). */
#define AIR_DIV 4
#define AIR_DIV_SHARP 2
/* The map of the mist round the eye: cells a side, and blocks a cell. */
#define AIR_MAP 32
#define AIR_MAP_CELL 4
/* The noise's side, in texels (it repeats). */
#define AIR_NOISE 64
#define AIR_LAMP_REACH 9.0f

/* How the air looks now, worked out by whoever draws (blocks.c). */
typedef struct {
    float tint[3]; /* the colour of the air lit by the sky */
    float thin;    /* the density of the thinnest air, per block */
    float mist;    /* how much denser where the rules' mist is */
    float high;    /* how high it lies over the ground, in blocks */
    float haze;    /* how strongly the lights glow in it */
    float range;   /* how far it is looked through */
    float time;    /* seconds, for its drift */
} AirLook;

typedef struct {
    int made, w, h;           /* the pictures' size: the screen's */
    int div;                  /* the air's picture this many times narrower and lower (AIR_DIV, AIR_DIV_SHARP) */
    /* The world, drawn as the other levels draw it, with its depth: this
     * frame's and the last one's in turn, for the air is worked out from the
     * last frame's depth, which is done by then, before the world is drawn
     * (so nothing waits for the world to be done before the air). */
    GLuint scene_fbo[2], scene_tex, depth_tex[2];
    int scene;                /* which depth is this frame's */
    int last_sw, last_sh;     /* the part of the last frame's picture drawn in */
    GLuint air_fbo[2], air_tex[2]; /* the air, this frame's and the last one's, in turn */
    int cur;                  /* which air is this frame's */
    GLuint noise_tex, map_tex;
    GLuint program, lay_program;
    GLint u_depth_scale, u_near_far, u_eye, u_range, u_lights, u_tint, u_count, u_haze, u_fog_tint, u_fog, u_map_origin, u_ground_top;
    GLint u_time, u_frame, u_prev, u_history_scale, u_history_mix, u_right, u_up, u_ahead, u_tan, ul_air_scale;
    float lights[FINE_LIGHTS][4], tint[FINE_LIGHTS][4];
    int count, lights_still;  /* the lights; of them, the first [lights_still] stay put (made four times a second), the rest move (air_eyes) */
    double looked_at;         /* when the lights and the map were made (ms) */
    uint8_t map[AIR_MAP][AIR_MAP][2]; /* for each cell, z then x: the mist (0-255), the ground's height (0-255 is 0 to the place's, ground_top) */
    float map_x, map_z;       /* the map's corner, in blocks */
    uint8_t next[AIR_MAP][AIR_MAP][2]; /* the next map, made a few rows a frame */
    float next_x, next_z;
    int next_row, mapped;     /* rows of the next map made; a whole map was taken */
    int map_place;            /* the place (dimension and its making) the last map was of */
    int misty;                /* cells of the map with some of the rules' mist */
    float prev_vp[16];        /* the camera the last air was worked out with */
    float drawn[8];           /* and where it stood and looked, and the pictures' parts */
    int fresh;                /* the last air is there to be used */
    int frames, still;        /* airs worked out; frames the view has stood still */
    int shown, skipped;       /* frames drawn with the air, and without (it would not show) */
    double pass_ms;           /* WARDLIGHT_PASS_TIMES: what the passes took, in all */
    int passes;
} FineAir;

/* A texture of [w] x [h] for a picture: colour, or depth. */
static GLuint air_texture(int w, int h, int depth) {
    GLuint t;
    p_glGenTextures(1, &t);
    p_glBindTexture(GL_TEXTURE_2D, t);
    if (depth) p_glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, w, h, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, NULL);
    else p_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, depth ? GL_NEAREST : GL_LINEAR);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, depth ? GL_NEAREST : GL_LINEAR);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return t;
}

/* The noise the mist is stirred by: AIR_NOISE x AIR_NOISE values that
 * repeat on every side, two octaves of smooth noise from a fixed hash (the
 * same on every machine). */
static float air_corner(int period, int x, int y) {
    uint32_t h = (uint32_t)(x % period) * 73856093u ^ (uint32_t)(y % period) * 19349663u ^ (uint32_t)period * 83492791u;
    h ^= h >> 13;
    h *= 0x5bd1e995u;
    return ((h ^ (h >> 15)) & 0xffff) / 65535.0f;
}

static float air_smooth(int period, float x, float y) {
    int x0 = (int)floorf(x), y0 = (int)floorf(y);
    float fx = x - x0, fy = y - y0;
    fx = fx * fx * (3 - 2 * fx), fy = fy * fy * (3 - 2 * fy);
    float a = air_corner(period, x0, y0), b = air_corner(period, x0 + 1, y0);
    float c = air_corner(period, x0, y0 + 1), d = air_corner(period, x0 + 1, y0 + 1);
    return (a + (b - a) * fx) * (1 - fy) + (c + (d - c) * fx) * fy;
}

static GLuint air_noise(void) {
    static uint8_t texels[AIR_NOISE][AIR_NOISE];
    for (int y = 0; y < AIR_NOISE; y++)
        for (int x = 0; x < AIR_NOISE; x++) {
            float v = 0.65f * air_smooth(8, x * 8.0f / AIR_NOISE, y * 8.0f / AIR_NOISE) +
                      0.35f * air_smooth(16, x * 16.0f / AIR_NOISE, y * 16.0f / AIR_NOISE);
            texels[y][x] = (uint8_t)(v * 255.0f + 0.5f);
        }
    GLuint t;
    p_glGenTextures(1, &t);
    p_glBindTexture(GL_TEXTURE_2D, t);
    p_glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, AIR_NOISE, AIR_NOISE, 0, GL_RED, GL_UNSIGNED_BYTE, texels);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    p_glBindTexture(GL_TEXTURE_2D, 0);
    return t;
}

static void air_free(FineAir* a) {
    if (!a->made) return;
    GLuint fbos[4] = {a->scene_fbo[0], a->scene_fbo[1], a->air_fbo[0], a->air_fbo[1]};
    GLuint texs[5] = {a->scene_tex, a->depth_tex[0], a->depth_tex[1], a->air_tex[0], a->air_tex[1]};
    p_glDeleteFramebuffers(4, fbos);
    p_glDeleteTextures(5, texs);
    a->made = 0;
}

/* The programs and the textures that last, the first time. */
static void air_programs(FineAir* a) {
    if (a->program) return;
    GLuint p = a->program = link_program(fine_vs, air_fs);
    a->u_depth_scale = p_glGetUniformLocation(p, "depth_scale");
    a->u_near_far = p_glGetUniformLocation(p, "near_far");
    a->u_eye = p_glGetUniformLocation(p, "eye");
    a->u_range = p_glGetUniformLocation(p, "range");
    a->u_lights = p_glGetUniformLocation(p, "lights");
    a->u_tint = p_glGetUniformLocation(p, "light_tint");
    a->u_count = p_glGetUniformLocation(p, "light_count");
    a->u_haze = p_glGetUniformLocation(p, "haze");
    a->u_fog_tint = p_glGetUniformLocation(p, "fog_tint");
    a->u_fog = p_glGetUniformLocation(p, "fog");
    a->u_map_origin = p_glGetUniformLocation(p, "map_origin");
    a->u_ground_top = p_glGetUniformLocation(p, "ground_top");
    a->u_time = p_glGetUniformLocation(p, "time");
    a->u_frame = p_glGetUniformLocation(p, "frame");
    a->u_prev = p_glGetUniformLocation(p, "prev_view_proj");
    a->u_history_scale = p_glGetUniformLocation(p, "history_scale");
    a->u_history_mix = p_glGetUniformLocation(p, "history_mix");
    a->u_right = p_glGetUniformLocation(p, "cam_right");
    a->u_up = p_glGetUniformLocation(p, "cam_up");
    a->u_ahead = p_glGetUniformLocation(p, "cam_ahead");
    a->u_tan = p_glGetUniformLocation(p, "cam_tan");
    p_glUseProgram(p);
    p_glUniform1i(p_glGetUniformLocation(p, "depth_tex"), 1);
    p_glUniform1i(p_glGetUniformLocation(p, "history"), 2);
    p_glUniform1i(p_glGetUniformLocation(p, "noise"), 4);
    p_glUniform1i(p_glGetUniformLocation(p, "ground"), 5);
    GLuint l = a->lay_program = link_program(fine_vs, air_lay_fs);
    a->ul_air_scale = p_glGetUniformLocation(l, "air_scale");
    p_glUseProgram(l);
    p_glUniform1i(p_glGetUniformLocation(l, "air"), 3);
    a->noise_tex = air_noise();
    p_glGenTextures(1, &a->map_tex);
    p_glBindTexture(GL_TEXTURE_2D, a->map_tex);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    p_glBindTexture(GL_TEXTURE_2D, 0);
}

/* The pictures for a screen of w x h (again when its size changed), and
 * the programs the first time; sharp, the air's at a quarter of the pixels,
 * else a sixteenth. Returns 0 when they cannot be made: then
 * the finest graphics draw as the medium ones. */
static int air_make(FineAir* a, int w, int h, int sharp) {
    int div = sharp ? AIR_DIV_SHARP : AIR_DIV;
    if (a->made && a->w == w && a->h == h && a->div == div) return 1;
    air_programs(a);
    air_free(a);
    a->w = w;
    a->h = h;
    a->div = div;
    a->scene_tex = air_texture(w, h, 0);
    int ok = 1;
    for (int k = 0; k < 2; k++) {
        a->depth_tex[k] = air_texture(w, h, 1);
        p_glGenFramebuffers(1, &a->scene_fbo[k]);
        p_glBindFramebuffer(GL_FRAMEBUFFER, a->scene_fbo[k]);
        p_glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, a->scene_tex, 0);
        p_glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, a->depth_tex[k], 0);
        p_glClear(GL_DEPTH_BUFFER_BIT); /* the first frame's air: as far as the eye goes */
        ok = ok && p_glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    }
    a->last_sw = w;
    a->last_sh = h;
    for (int k = 0; k < 2; k++) {
        a->air_tex[k] = air_texture((w + a->div - 1) / a->div, (h + a->div - 1) / a->div, 0);
        p_glGenFramebuffers(1, &a->air_fbo[k]);
        p_glBindFramebuffer(GL_FRAMEBUFFER, a->air_fbo[k]);
        p_glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, a->air_tex[k], 0);
        ok = ok && p_glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    }
    p_glBindTexture(GL_TEXTURE_2D, 0);
    a->made = 1;
    a->fresh = 0;
    if (ok) printf("blocks: the finest graphics' air, %dx%d for a %dx%d frame\n", (w + a->div - 1) / a->div, (h + a->div - 1) / a->div, w, h);
    if (!ok) {
        printf("blocks: the finest graphics' pictures could not be made\n");
        air_free(a);
    }
    return ok;
}

/* One more light in the air, if there is room: x, y, z, how bright, its
 * colour and how far its light reaches. */
static void air_light(FineAir* a, float x, float y, float z, float bright, float r, float g, float b, float reach) {
    if (a->count >= FINE_LIGHTS || bright <= 0) return;
    float* l = a->lights[a->count];
    float* t = a->tint[a->count];
    l[0] = x, l[1] = y, l[2] = z, l[3] = bright;
    t[0] = r, t[1] = g, t[2] = b, t[3] = reach;
    a->count++;
}

/* Round the eye (x, y, z): four times a second, what gives light in the
 * air (the eight nearest lamps, campfires and lit beacons, mesh.c's
 * lamps_in_air; the rifts beside the unlit beacons; the Light); and every
 * frame, AIR_MAP_ROWS more rows of the next map of the mist: how much the
 * rules have in each cell (beacons.c's mist_at, a laboratory's rooms) but
 * thinner beside a light, and how high the ground is there (only of
 * columns in memory: the others as under the eye). A whole map is taken
 * when its last row is made, so no frame makes all of it. */
#define AIR_MAP_ROWS 2
static void air_look(FineAir* a, float x, float y, float z, double now) {
    if (now - a->looked_at > 250 || now < a->looked_at) {
        a->looked_at = now;
        float lamps[8][4];
        int n = lamps_in_air(x, y, z, lamps);
        a->count = 0;
        for (int i = 0; i < n; i++) air_light(a, lamps[i][0], lamps[i][1], lamps[i][2], lamps[i][3], 1.0f, 0.78f, 0.48f, AIR_LAMP_REACH);
        for (int k = 0; k < BEACONS; k++) {
            if (beacon_y[k] < 0 || beacon_lit(k)) continue;
            float dx = rift_x[k] - x, dz = rift_z[k] - z, d = sqrtf(dx * dx + dz * dz);
            if (d < 48) air_light(a, rift_x[k], rift_y[k] + 1.0f, rift_z[k], 0.9f * (1 - d / 48), 0.62f, 0.42f, 1.0f, 12.0f);
        }
        int hx, hg, hz;
        if (haven_in_place(&hx, &hg, &hz)) {
            float dx = hx + 0.5f - x, dz = hz + 0.5f - z, d = sqrtf(dx * dx + dz * dz);
            if (d < 48) air_light(a, hx + 0.5f, hg + 2.5f, hz + 0.5f, 1.2f * (1 - d / 48), 1.0f, 0.92f, 0.7f, 14.0f);
        }
        a->lights_still = a->count;
    }
    int first = !a->mapped; /* the first map is made at once */
    if (a->next_row == 0) {
        a->next_x = floorf(x / AIR_MAP_CELL) * AIR_MAP_CELL - AIR_MAP * AIR_MAP_CELL / 2;
        a->next_z = floorf(z / AIR_MAP_CELL) * AIR_MAP_CELL - AIR_MAP * AIR_MAP_CELL / 2;
    }
    int under = (int)y - 3;
    for (int rows = first ? AIR_MAP : AIR_MAP_ROWS; rows > 0 && a->next_row < AIR_MAP; rows--, a->next_row++) {
        int j = a->next_row;
        for (int i = 0; i < AIR_MAP; i++) {
            float cx = a->next_x + (i + 0.5f) * AIR_MAP_CELL, cz = a->next_z + (j + 0.5f) * AIR_MAP_CELL;
            float mist = in_lab ? lab_mist_at(cx, cz) : mist_at(cx, cz);
            for (int k = 0; k < a->lights_still && mist > 0; k++) { /* the mist draws back from a light (not from a Coletor's eyes) */
                float dx = a->lights[k][0] - cx, dz = a->lights[k][2] - cz, d = sqrtf(dx * dx + dz * dz);
                float t = (d - 2) / 5;
                mist *= t < 0 ? 0 : t > 1 ? 1 : t * t * (3 - 2 * t);
            }
            int bx = (int)cx, bz = (int)cz, ground = under;
            if (bx >= 0 && bz >= 0 && bx < WX && bz < WZ) {
                const Column* col = slot_seen(this_dim, bx / CHUNK, bz / CHUNK)->column;
                if (col) {
                    int g = column_top(col, bx % CHUNK, bz % CHUNK);
                    ground = (g > 0 ? g : 0) + 1;
                }
            }
            a->next[j][i][0] = (uint8_t)(fminf(fmaxf(mist, 0), 1) * 255 + 0.5f);
            a->next[j][i][1] = (uint8_t)(fminf(fmaxf(ground, 0), WY) * 255 / WY);
        }
    }
    if (a->next_row < AIR_MAP) return;
    a->next_row = 0;
    int place = here_i * 65536 + this_dim->born;
    if (!a->mapped || place != a->map_place) { /* the first map of a place, for whoever tests: the rules' mist in it, and the lights */
        a->map_place = place;
        int misty = 0;
        for (int j = 0; j < AIR_MAP; j++)
            for (int i = 0; i < AIR_MAP; i++) misty += a->next[j][i][0] > 25;
        printf("blocks: the air's first map of dimension %d has mist in %d of %d cells, and %d lights\n", here_i, misty, AIR_MAP * AIR_MAP,
               a->count);
    }
    a->mapped = 1;
    memcpy(a->map, a->next, sizeof a->map);
    a->misty = 0;
    for (int j = 0; j < AIR_MAP; j++)
        for (int i = 0; i < AIR_MAP; i++) a->misty += a->map[j][i][0] > 2;
    a->map_x = a->next_x;
    a->map_z = a->next_z;
    p_glBindTexture(GL_TEXTURE_2D, a->map_tex);
    p_glTexImage2D(GL_TEXTURE_2D, 0, GL_RG8, AIR_MAP, AIR_MAP, 0, GL_RG, GL_UNSIGNED_BYTE, a->map);
    p_glBindTexture(GL_TEXTURE_2D, 0);
}

/* Whether the air would show this frame: a light glowing in it, the
 * rules' mist round the eye, or the night thickening it. In the plain air
 * of a day nothing is worth its cost, and the world is drawn as the medium
 * graphics draw it. */
static int air_shows(const FineAir* a, const AirLook* look) {
    return (a->lights_still && look->haze > 0.05f) || (a->misty && look->mist > 0) || look->thin > 0.01f; /* a Coletor's eyes alone are not worth it */
}

/* Every frame, after air_look: the eyes of the AIR_EYES nearest Coletors
 * within AIR_EYES_NEAR blocks of x, z, as faint pale lights in the air (a
 * glow in the mist before the body shows), in the lights' room left
 * (FINE_LIGHTS), so they cost no more than lights already may; each
 * follows its Coletor's head every frame. */
#define AIR_EYES 2
#define AIR_EYES_NEAR 24.0f
static void air_eyes(FineAir* a, float x, float z) {
    a->count = a->lights_still;
    int best[AIR_EYES];
    float best_d[AIR_EYES];
    int found = 0;
    for (int i = 0; i < MAX_NIGHT; i++) {
        const Creature* c = &night[i];
        if (!c->alive) continue;
        float d = sqrtf((c->x - x) * (c->x - x) + (c->z - z) * (c->z - z));
        if (d > AIR_EYES_NEAR) continue;
        int k;
        if (found < AIR_EYES) k = found++;
        else if (d < best_d[AIR_EYES - 1]) k = AIR_EYES - 1;
        else continue;
        while (k > 0 && best_d[k - 1] > d) best[k] = best[k - 1], best_d[k] = best_d[k - 1], k--;
        best[k] = i, best_d[k] = d;
    }
    for (int k = 0; k < found; k++) {
        const Creature* c = &night[best[k]];
        float sy = sinf(c->yaw), cy = cosf(c->yaw); /* the head's front, as blocks.c puts the eyes */
        air_light(a, c->x + sy * 1.16f, c->y + 1.3f, c->z - cy * 1.16f, 0.45f * (1 - best_d[k] / AIR_EYES_NEAR), 0.85f, 0.95f, 0.7f, 3.0f);
    }
}

/* Before the world is drawn: the air, worked out from the last frame's
 * depth, and the world's picture for this frame bound (its part sw x sh)
 * for the caller to clear and draw into. The camera is body's, vp its view
 * and projection; fov and far as view_projection's; how the air looks in
 * look. */
static void air_before(FineAir* a, int sw, int sh, const Player* body, const float* vp, int fov, float far, const AirLook* look,
                       GLuint quad_vao) {
    int timed = getenv("WARDLIGHT_PASS_TIMES") != NULL;
    double t0 = 0;
    if (timed) {
        p_glFinish();
        t0 = now_ms();
    }
    int w = a->w, h = a->h, aw = (sw + a->div - 1) / a->div, ah = (sh + a->div - 1) / a->div;
    int tw = (w + a->div - 1) / a->div, th = (h + a->div - 1) / a->div;
    float half = (fov >= 50 && fov <= 110 ? fov : 70) * 0.5f * 3.14159265f / 180.0f;
    float cy = cosf(body->yaw), sy = sinf(body->yaw), cp = cosf(body->pitch), sp = sinf(body->pitch);
    float ahead[3] = {cp * sy, sp, -cp * cy}, right[3] = {cy, 0, sy};
    float up[3] = {right[1] * ahead[2] - right[2] * ahead[1], right[2] * ahead[0] - right[0] * ahead[2], right[0] * ahead[1] - right[1] * ahead[0]};
    float eye[3] = {body->x, body->y + EYE_HEIGHT, body->z};
    int last = a->scene;
    a->scene ^= 1;
    /* With the view standing still, the air every other frame: the mist drifts slowly. */
    float seen[8] = {eye[0], eye[1], eye[2], body->yaw, body->pitch, (float)sw, (float)sh, (float)fov};
    int same_view = a->fresh && !memcmp(seen, a->drawn, sizeof seen);
    a->still = same_view ? a->still + 1 : 0;
    if (!same_view || a->still % 2 == 0) {
        int prev = a->cur;
        a->cur ^= 1;
        p_glDisable(GL_DEPTH_TEST);
        p_glDisable(GL_BLEND);
        p_glBindVertexArray(quad_vao);
        p_glBindFramebuffer(GL_FRAMEBUFFER, a->air_fbo[a->cur]);
        p_glViewport(0, 0, aw, ah);
        p_glUseProgram(a->program);
        p_glActiveTexture(GL_TEXTURE1);
        p_glBindTexture(GL_TEXTURE_2D, a->depth_tex[last]);
        p_glActiveTexture(GL_TEXTURE2);
        p_glBindTexture(GL_TEXTURE_2D, a->air_tex[prev]);
        p_glActiveTexture(GL_TEXTURE4);
        p_glBindTexture(GL_TEXTURE_2D, a->noise_tex);
        p_glActiveTexture(GL_TEXTURE5);
        p_glBindTexture(GL_TEXTURE_2D, a->map_tex);
        p_glUniform2f(a->u_depth_scale, (float)a->last_sw / w, (float)a->last_sh / h);
        p_glUniform2f(a->u_near_far, 0.1f, far);
        p_glUniform3f(a->u_eye, eye[0], eye[1], eye[2]);
        p_glUniform1f(a->u_range, look->range);
        p_glUniform4fv(a->u_lights, FINE_LIGHTS, &a->lights[0][0]);
        p_glUniform4fv(a->u_tint, FINE_LIGHTS, &a->tint[0][0]);
        p_glUniform1i(a->u_count, look->haze > 0.01f ? a->count : 0);
        p_glUniform1f(a->u_haze, look->haze);
        p_glUniform3f(a->u_fog_tint, look->tint[0], look->tint[1], look->tint[2]);
        p_glUniform4f(a->u_fog, look->thin, look->mist, look->high, (float)(AIR_MAP * AIR_MAP_CELL));
        p_glUniform2f(a->u_map_origin, a->map_x, a->map_z);
        p_glUniform1f(a->u_ground_top, (float)WY); /* the map keeps the ground's height over the place's */
        p_glUniform1f(a->u_time, look->time);
        p_glUniform1f(a->u_frame, (float)(a->frames++ % 1024));
        p_glUniformMatrix4fv(a->u_prev, 1, GL_FALSE, a->prev_vp);
        p_glUniform2f(a->u_history_scale, (float)aw / tw, (float)ah / th);
        p_glUniform1f(a->u_history_mix, a->fresh && a->drawn[5] == sw && a->drawn[6] == sh ? 0.7f : 0.0f);
        p_glUniform3f(a->u_right, right[0], right[1], right[2]);
        p_glUniform3f(a->u_up, up[0], up[1], up[2]);
        p_glUniform3f(a->u_ahead, ahead[0], ahead[1], ahead[2]);
        p_glUniform2f(a->u_tan, tanf(half) * (float)w / h, tanf(half));
        p_glDrawArrays(GL_TRIANGLES, 0, 6);
        memcpy(a->drawn, seen, sizeof seen);
        memcpy(a->prev_vp, vp, sizeof a->prev_vp);
        a->fresh = 1;
        p_glBindTexture(GL_TEXTURE_2D, 0);
        p_glActiveTexture(GL_TEXTURE4);
        p_glBindTexture(GL_TEXTURE_2D, 0);
        p_glActiveTexture(GL_TEXTURE2);
        p_glBindTexture(GL_TEXTURE_2D, 0);
        p_glActiveTexture(GL_TEXTURE1);
        p_glBindTexture(GL_TEXTURE_2D, 0);
        p_glActiveTexture(GL_TEXTURE0);
    }
    a->last_sw = sw;
    a->last_sh = sh;
    p_glBindFramebuffer(GL_FRAMEBUFFER, a->scene_fbo[a->scene]);
    p_glViewport(0, 0, sw, sh);
    if (timed) {
        p_glFinish();
        a->pass_ms += now_ms() - t0;
    }
}

/* After the world: the air blended onto it where it was drawn (its part sw
 * x sh), then sent to the frame [to], at its size, as the other levels'
 * scaled scene goes. */
static GLuint air_after(FineAir* a, GLuint to, int sw, int sh, GLuint quad_vao) {
    int timed = getenv("WARDLIGHT_PASS_TIMES") != NULL;
    double t0 = 0;
    if (timed) {
        p_glFinish();
        t0 = now_ms();
    }
    int w = a->w, h = a->h, aw = (sw + a->div - 1) / a->div, ah = (sh + a->div - 1) / a->div;
    int tw = (w + a->div - 1) / a->div, th = (h + a->div - 1) / a->div;
    p_glDisable(GL_DEPTH_TEST);
    p_glBindVertexArray(quad_vao);
    p_glBindFramebuffer(GL_FRAMEBUFFER, a->scene_fbo[a->scene]);
    p_glViewport(0, 0, sw, sh);
    p_glUseProgram(a->lay_program);
    p_glActiveTexture(GL_TEXTURE3);
    p_glBindTexture(GL_TEXTURE_2D, a->air_tex[a->cur]);
    p_glUniform2f(a->ul_air_scale, (float)aw / tw, (float)ah / th);
    p_glEnable(GL_BLEND);
    p_glBlendFunc(GL_ONE, GL_SRC_ALPHA);
    p_glDrawArrays(GL_TRIANGLES, 0, 6);
    p_glDisable(GL_BLEND);
    p_glBindTexture(GL_TEXTURE_2D, 0);
    p_glActiveTexture(GL_TEXTURE0);
    GLuint frame = a->scene_fbo[a->scene];
    if (sw != w || sh != h) { /* scaled: up to the frame's size, as the other levels' scaled scene goes */
        p_glBindFramebuffer(GL_READ_FRAMEBUFFER, frame);
        p_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, to);
        p_glBlitFramebuffer(0, 0, sw, sh, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_LINEAR);
        frame = to;
    }
    p_glBindFramebuffer(GL_FRAMEBUFFER, frame);
    p_glViewport(0, 0, w, h);
    if (timed) {
        p_glFinish();
        a->pass_ms += now_ms() - t0;
        a->passes++;
    }
    return frame;
}
