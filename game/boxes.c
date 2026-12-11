/* Wardlight: how creatures, particles and campfires are drawn, as
 * boxes in one instanced draw call. Drawing only (see blocks.c). */

/* Boxes for creatures and particles. The corners come from gl_VertexID; the
 * center, half size, rotation and colour come from uniforms (one draw call
 * per box) or from per-instance attributes (one draw call for all). */
#define BOX_BODY \
    "out float light;\n" \
    "out float dist;\n" \
    "const vec3 normals[6] = vec3[](vec3(1,0,0), vec3(-1,0,0), vec3(0,1,0), vec3(0,-1,0), vec3(0,0,1), vec3(0,0,-1));\n" \
    "const vec2 quad[6] = vec2[](vec2(0,0), vec2(1,0), vec2(1,1), vec2(0,0), vec2(1,1), vec2(0,1));\n" \
    "void main() {\n" \
    "    int face = gl_VertexID / 6;\n" \
    "    vec2 q = quad[gl_VertexID % 6];\n" \
    "    vec3 n = normals[face];\n" \
    "    vec3 t = abs(n.y) > 0.5 ? vec3(1,0,0) : vec3(0,1,0);\n" \
    "    vec3 b = cross(n, t);\n" \
    "    vec3 p = (n + (q.x * 2.0 - 1.0) * t + (q.y * 2.0 - 1.0) * b) * half_size;\n" \
    "    float ct = cos(tilt), st = sin(tilt);\n" \
    "    float py = p.y - half_size.y;\n" \
    "    p = vec3(p.x, py * ct - p.z * st + half_size.y, p.z * ct + py * st);\n" \
    "    n = vec3(n.x, n.y * ct - n.z * st, n.z * ct + n.y * st);\n" \
    "    float c = cos(yaw), s = sin(yaw);\n" \
    "    p = vec3(c * p.x - s * p.z, p.y, s * p.x + c * p.z);\n" \
    "    vec3 rn = vec3(c * n.x - s * n.z, n.y, s * n.x + c * n.z);\n" \
    "    vec3 world = center + p;\n" \
    "    gl_Position = view_proj * vec4(world, 1.0);\n" \
    "    light = 0.45 + 0.55 * max(dot(rn, normalize(vec3(0.4, 0.8, 0.3))), 0.0);\n" \
    "    dist = length(world - eye);\n" \
    "    BOX_COLOR\n" \
    "}\n"

static const char* box_vs =
    "#version 330 core\n"
    "#define BOX_COLOR\n"
    "uniform mat4 view_proj;\n"
    "uniform vec3 center;\n"
    "uniform vec3 half_size;\n"
    "uniform float yaw;\n"
    "uniform float tilt;\n"
    "uniform vec3 eye;\n"
    BOX_BODY;

static const char* box_fs =
    "#version 330 core\n"
    "uniform vec3 color;\n"
    "uniform vec3 fog_color;\n"
    "uniform float fog_end;\n"
    "uniform vec3 ambient;\n"
    "uniform float glow_through;\n" /* how much less the fog takes of what glows: 0, but in a laboratory */
    "in float light;\n"
    "in float dist;\n"
    "out vec4 frag;\n"
    "void main() {\n"
    "    float fog = clamp((dist - fog_end * 0.6) / (fog_end * 0.4), 0.0, 1.0) * (color.r > 1.5 ? 1.0 - glow_through : 1.0);\n"
    "    frag = vec4(mix(color.r > 1.5 ? color - 2.0 : color * light * ambient, fog_color, fog), 1.0);\n"
    "}\n";

/* Per instance: center (3 floats), half size (3), yaw (1), colour (3) and
 * tilt (1): a swing about the box's top edge, forward for positive angles
 * (an arm or a leg; 0 for anything else, which a 10-value initializer
 * leaves it). BOX_GLOW: a colour whose red is above 1.5 is that colour minus
 * 2, shown unlit (the night creatures' eyes). */
#define INSTANCE_FLOATS 11
static const char* instanced_vs =
    "#version 330 core\n"
    "#define BOX_COLOR v_color = color;\n"
    "uniform mat4 view_proj;\n"
    "uniform vec3 eye;\n"
    "layout(location = 0) in vec3 center;\n"
    "layout(location = 1) in vec3 half_size;\n"
    "layout(location = 2) in float yaw;\n"
    "layout(location = 3) in vec3 color;\n"
    "layout(location = 4) in float tilt;\n"
    "out vec3 v_color;\n"
    BOX_BODY;

static const char* instanced_fs =
    "#version 330 core\n"
    "uniform vec3 fog_color;\n"
    "uniform float fog_end;\n"
    "uniform vec3 ambient;\n"
    "uniform float glow_through;\n"
    "in vec3 v_color;\n"
    "in float light;\n"
    "in float dist;\n"
    "out vec4 frag;\n"
    "void main() {\n"
    "    float fog = clamp((dist - fog_end * 0.6) / (fog_end * 0.4), 0.0, 1.0) * (v_color.r > 1.5 ? 1.0 - glow_through : 1.0);\n"
    "    if (v_color.r > 3.5) fog *= 0.3;\n" /* red above 3.5: glows through the fog too (a Coletor's eyes), that colour minus 4 */
    "    frag = vec4(mix(v_color.r > 3.5 ? v_color - 4.0 : v_color.r > 1.5 ? v_color - 2.0 : v_color * light * ambient, fog_color, fog), 1.0);\n"
    "}\n";

/* ---- The Coletor ---------------------------------------------------------- */

/* The Coletor's body (coletor_model.h: 648 triangles, from the author's
 * brother's model), every one near in one instanced draw call: a vertex is
 * its corner, its face's normal and its part; an instance is where the
 * Coletor stands, its yaw, and its gait (the step's phase and how much of a
 * stride: 0 standing, 1 running). Each leg (its thigh and its shin) swings
 * about its top, the diagonal pairs together; the eyes are boxes that glow
 * through the fog (BOX_GLOW, red above 3.5). */
#include "coletor_model.h"
#define COLETOR_FLOATS 7   /* a vertex: x, y, z, normal, part */
#define COLETOR_PLACE 7    /* an instance: x, y, z, yaw, phase, stride, how much the mist hides it */
static const char* coletor_vs =
    "#version 330 core\n"
    "layout(location = 0) in vec3 pos;\n"
    "layout(location = 1) in vec3 normal;\n"
    "layout(location = 2) in float part;\n"
    "layout(location = 3) in vec4 place;\n" /* x, y, z, yaw */
    "layout(location = 4) in vec3 gait;\n"  /* phase, stride, hidden by the mist */
    "uniform mat4 view_proj;\n"
    "uniform vec3 eye;\n"
    "uniform vec4 pivots[10];\n" /* of each part: what it swings about, and its phase (below 0: it does not swing) */
    "out float light;\n"
    "out float dist;\n"
    "out float hidden;\n"
    "void main() {\n"
    "    vec3 p = pos, n = normal;\n"
    "    hidden = gait.z;\n"
    "    vec4 pv = pivots[int(part + 0.5)];\n"
    "    if (pv.w >= 0.0) {\n"
    "        float a = sin(gait.x + pv.w) * 0.45 * gait.y, c = cos(a), s = sin(a);\n"
    "        vec3 q = p - pv.xyz;\n"
    "        p = pv.xyz + vec3(q.x, q.y * c - q.z * s, q.z * c + q.y * s);\n"
    "        n = vec3(n.x, n.y * c - n.z * s, n.z * c + n.y * s);\n"
    "    }\n"
    "    float c = cos(place.w), s = sin(place.w);\n"
    "    p = vec3(c * p.x - s * p.z, p.y, s * p.x + c * p.z);\n"
    "    n = vec3(c * n.x - s * n.z, n.y, s * n.x + c * n.z);\n"
    "    vec3 world = place.xyz + p;\n"
    "    gl_Position = view_proj * vec4(world, 1.0);\n"
    "    light = 0.45 + 0.55 * max(dot(n, normalize(vec3(0.4, 0.8, 0.3))), 0.0);\n"
    "    dist = length(world - eye);\n"
    "}\n";

static const char* coletor_fs =
    "#version 330 core\n"
    "uniform vec3 color;\n"
    "uniform vec3 fog_color;\n"
    "uniform float fog_end;\n"
    "uniform vec3 ambient;\n"
    "in float light;\n"
    "in float dist;\n"
    "in float hidden;\n"
    "out vec4 frag;\n"
    "void main() {\n"
    "    float fog = max(clamp((dist - fog_end * 0.6) / (fog_end * 0.4), 0.0, 1.0), hidden);\n"
    "    frag = vec4(mix(color * light * ambient, fog_color, fog), 1.0);\n"
    "}\n";

/* The body's vertices into out (COLETOR_TRIS * 3 of them), and of each part
 * what it swings about into pivots: a leg's top (the top of its thigh and
 * shin together), and its phase, 0 or half a turn for the two diagonal
 * pairs; -1 for the parts that do not swing. */
static void coletor_mesh(float (*out)[COLETOR_FLOATS], float pivots[COLETOR_PARTS][4]) {
    static const int legs[4][2] = {{0, 1}, {2, 3}, {4, 6}, {7, 8}}; /* back legs (shin, thigh), front legs (thigh, shin) */
    static const float phase[4] = {0, 3.14159f, 3.14159f, 0};      /* a back leg steps with the front one across */
    for (int k = 0; k < COLETOR_PARTS; k++) pivots[k][0] = pivots[k][1] = pivots[k][2] = 0, pivots[k][3] = -1;
    for (int l = 0; l < 4; l++) {
        float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
        for (int t = 0; t < COLETOR_TRIS; t++)
            if (coletor_tris[t].part == legs[l][0] || coletor_tris[t].part == legs[l][1])
                for (int v = 0; v < 3; v++)
                    for (int a = 0; a < 3; a++) lo[a] = fminf(lo[a], coletor_tris[t].at[v][a]), hi[a] = fmaxf(hi[a], coletor_tris[t].at[v][a]);
        for (int j = 0; j < 2; j++) {
            float* pv = pivots[legs[l][j]];
            pv[0] = (lo[0] + hi[0]) / 2, pv[1] = hi[1], pv[2] = (lo[2] + hi[2]) / 2, pv[3] = phase[l];
        }
    }
    for (int t = 0; t < COLETOR_TRIS; t++) {
        const float(*v)[3] = coletor_tris[t].at;
        float e1[3] = {v[1][0] - v[0][0], v[1][1] - v[0][1], v[1][2] - v[0][2]}, e2[3] = {v[2][0] - v[0][0], v[2][1] - v[0][1], v[2][2] - v[0][2]};
        float nx = e1[1] * e2[2] - e1[2] * e2[1], ny = e1[2] * e2[0] - e1[0] * e2[2], nz = e1[0] * e2[1] - e1[1] * e2[0];
        float len = sqrtf(nx * nx + ny * ny + nz * nz);
        if (len > 0) nx /= len, ny /= len, nz /= len;
        for (int k = 0; k < 3; k++) {
            float* o = out[t * 3 + k];
            o[0] = v[k][0], o[1] = v[k][1], o[2] = v[k][2], o[3] = nx, o[4] = ny, o[5] = nz, o[6] = coletor_tris[t].part;
        }
    }
}

/* A campfire as boxes: a ring of stones, three logs crossed over embers and
 * a flame of stacked, flickering boxes that glow (red above 1.5, see
 * BOX_GLOW). t is in seconds; each fire flickers on its own. glow (0-1)
 * is how much the fire, not the sky, lights its stones and logs: at night
 * they show warm in its light instead of dark. */
#define CAMPFIRE_BOXES 14
#define MAX_DRAWN_FIRES 16
static int draw_campfire(float (*out)[INSTANCE_FLOATS], int n, int bx, int by, int bz, float t, float glow) {
    float x = bx + 0.5f, y = (float)by, z = bz + 0.5f;
    float seed = rand01(bx, by, bz) * 6.28f;
    for (int i = 0; i < 6; i++) { /* stones */
        float a = seed + i * 1.047f, shade = 0.40f + 0.12f * rand01(bx + i, by, bz);
        float stone[INSTANCE_FLOATS] = {x + cosf(a) * 0.36f, y + 0.07f, z + sinf(a) * 0.36f, 0.1f, 0.07f, 0.08f, a,
                                        shade, shade, shade * 1.05f};
        memcpy(out[n++], stone, sizeof stone);
    }
    int first = n - 6;
    for (int i = 0; i < 3; i++) { /* logs, crossed like a star */
        float a = seed + i * 1.047f;
        float log[INSTANCE_FLOATS] = {x, y + 0.07f + 0.04f * i, z, 0.05f, 0.05f, 0.3f, a, 0.38f, 0.26f, 0.15f};
        memcpy(out[n++], log, sizeof log);
    }
    if (glow > 0) /* firelit: warm and unlit (BOX_GLOW) */
        for (int i = first; i < n; i++) {
            float* c = out[i] + 7;
            c[0] = 2 + c[0] * (0.55f + 0.5f * glow);
            c[1] = 2 + c[1] * (0.35f + 0.2f * glow);
            c[2] = 2 + c[2] * 0.25f;
        }
    float embers[INSTANCE_FLOATS] = {x, y + 0.05f, z, 0.16f, 0.03f, 0.16f, seed, 2.9f, 2.25f, 2.05f};
    memcpy(out[n++], embers, sizeof embers);
    /* The flame: wide and orange below, thin and yellow on top, each layer
     * swaying and changing height on its own. */
    static const float layers[4][5] = { /* half width, height, red, green, blue */
        {0.17f, 0.10f, 3.0f, 2.42f, 2.08f}, {0.13f, 0.10f, 3.0f, 2.55f, 2.12f},
        {0.09f, 0.09f, 3.0f, 2.70f, 2.20f}, {0.05f, 0.08f, 3.0f, 2.85f, 2.35f}};
    float base = y + 0.12f;
    for (int i = 0; i < 4; i++) {
        const float* l = layers[i];
        float flick = sinf(t * (7.0f + i * 2.3f) + seed + i) * 0.5f + sinf(t * (11.0f + i) + seed * 2) * 0.5f;
        float h = l[1] * (1.0f + 0.35f * flick), w = l[0] * (1.0f + 0.12f * flick);
        float sway = 0.025f * i * sinf(t * 3.1f + seed);
        float flame[INSTANCE_FLOATS] = {x + sway, base + h, z + sway * 0.6f, w, h, w, t * (0.8f + 0.3f * i) + seed,
                                        l[2], l[3], l[4]};
        memcpy(out[n++], flame, sizeof flame);
        base += h * 1.6f;
    }
    return n;
}

/* A survivor as boxes: legs, body, arms, head and hair, in its own colours.
 * Walking swings the arms and legs (tilt); a child is smaller. */
#define PERSON_BOXES 7
static int draw_person(float (*out)[INSTANCE_FLOATS], int n, const Survivor* s, int index) {
    /* Shirt, trousers, skin and hair of the fixed cast (CAST_*); drawn
     * people get theirs from the seed. */
    static const float cast_colors[CAST_COUNT][4][3] = {
        {{0.36f, 0.42f, 0.30f}, {0.30f, 0.28f, 0.26f}, {0.62f, 0.45f, 0.34f}, {0.82f, 0.82f, 0.80f}}, /* Jorge: grey hair */
        {{0.80f, 0.86f, 0.90f}, {0.24f, 0.30f, 0.44f}, {0.78f, 0.60f, 0.48f}, {0.20f, 0.14f, 0.10f}}, /* Marta: light scrubs */
        {{0.62f, 0.30f, 0.34f}, {0.22f, 0.22f, 0.30f}, {0.55f, 0.38f, 0.28f}, {0.12f, 0.09f, 0.08f}}, /* Joana */
        {{0.86f, 0.84f, 0.78f}, {0.40f, 0.34f, 0.26f}, {0.84f, 0.68f, 0.56f}, {0.42f, 0.40f, 0.38f}}, /* Hélio: pale clothes */
        {{0.26f, 0.26f, 0.30f}, {0.20f, 0.24f, 0.34f}, {0.70f, 0.52f, 0.40f}, {0.16f, 0.12f, 0.10f}}, /* Lucas: dark hoodie */
        {{0.86f, 0.56f, 0.20f}, {0.28f, 0.34f, 0.50f}, {0.48f, 0.33f, 0.24f}, {0.10f, 0.08f, 0.07f}}, /* Pedro: orange shirt */
        {{0.30f, 0.44f, 0.58f}, {0.34f, 0.30f, 0.24f}, {0.64f, 0.47f, 0.36f}, {0.18f, 0.13f, 0.10f}}, /* Márcio */
        {{0.92f, 0.70f, 0.30f}, {0.44f, 0.30f, 0.52f}, {0.72f, 0.54f, 0.42f}, {0.30f, 0.18f, 0.10f}}, /* Ana: yellow */
        {{0.52f, 0.48f, 0.40f}, {0.26f, 0.26f, 0.28f}, {0.80f, 0.62f, 0.50f}, {0.58f, 0.56f, 0.54f}}, /* Teixeira: work clothes */
        {{0.20f, 0.36f, 0.62f}, {0.22f, 0.22f, 0.26f}, {0.56f, 0.39f, 0.29f}, {0.12f, 0.09f, 0.08f}}, /* Caio: blue school shirt */
    };
    float col[4][3];
    if (s->who < CAST_COUNT) {
        memcpy(col, cast_colors[s->who], sizeof col);
    } else {
        static const float skins[4][3] = {{0.84f, 0.68f, 0.56f}, {0.70f, 0.52f, 0.40f}, {0.52f, 0.36f, 0.26f}, {0.36f, 0.25f, 0.18f}};
        static const float hairs[4][3] = {{0.10f, 0.08f, 0.07f}, {0.30f, 0.20f, 0.12f}, {0.70f, 0.56f, 0.32f}, {0.60f, 0.58f, 0.56f}};
        int salt = s->person ? 4096 + s->person : s->beacon * 16 + index; /* the society's: their own, wherever in the list */
        for (int k = 0; k < 3; k++) {
            col[0][k] = 0.25f + 0.6f * rand01(world_seed, salt, 161 + k);
            col[1][k] = 0.18f + 0.3f * rand01(world_seed, salt, 165 + k);
        }
        memcpy(col[2], skins[hash3(world_seed, salt, 169) % 4], sizeof col[2]);
        memcpy(col[3], hairs[hash3(world_seed, salt, 171) % 4], sizeof col[3]);
    }
    const Creature* c = &s->body;
    float k = s->child ? 0.66f : 1.0f; /* size */
    float yaw = c->yaw, sy = sinf(yaw), cy = cosf(yaw);
    float swing = c->speed > 0 ? sinf(c->phase * 0.5f) * 0.6f : 0;
    float rx = cy, rz = sy; /* the body's right, across the way it faces */
    float x = c->x, y = c->y, z = c->z;
    /* Legs hang from the hips (tilt swings them about the top). */
    for (int side = -1; side <= 1; side += 2) {
        float leg[INSTANCE_FLOATS] = {x + rx * 0.11f * k * side, y + 0.37f * k, z + rz * 0.11f * k * side,
                                      0.09f * k, 0.37f * k, 0.1f * k, yaw, col[1][0], col[1][1], col[1][2], swing * side};
        memcpy(out[n++], leg, sizeof leg);
    }
    float body[INSTANCE_FLOATS] = {x, y + 1.04f * k, z, 0.23f * k, 0.3f * k, 0.13f * k, yaw, col[0][0], col[0][1], col[0][2]};
    memcpy(out[n++], body, sizeof body);
    for (int side = -1; side <= 1; side += 2) {
        float arm[INSTANCE_FLOATS] = {x + rx * 0.31f * k * side, y + 1.03f * k, z + rz * 0.31f * k * side,
                                      0.07f * k, 0.29f * k, 0.08f * k, yaw, col[0][0] * 0.9f, col[0][1] * 0.9f,
                                      col[0][2] * 0.9f, -swing * side * 0.8f};
        memcpy(out[n++], arm, sizeof arm);
    }
    float head[INSTANCE_FLOATS] = {x, y + 1.53f * k, z, 0.17f * k, 0.17f * k, 0.17f * k, yaw, col[2][0], col[2][1], col[2][2]};
    memcpy(out[n++], head, sizeof head);
    /* Hair: a cap over the top and the back of the head. */
    float hair[INSTANCE_FLOATS] = {x - sy * 0.02f * k, y + 1.66f * k, z + cy * 0.02f * k, 0.18f * k, 0.06f * k, 0.18f * k, yaw,
                                   col[3][0], col[3][1], col[3][2]};
    memcpy(out[n++], hair, sizeof hair);
    return n;
}

/* The laboratory (lab.c), as boxes: in the world the open hatch
 * in the station's floor; inside, the generators (their lights on once
 * they run), a glowing frame in each door with power, and the Porteiro: a
 * tall thin figure that sinks into the wall and comes out of it, and turns
 * pale and still as the light makes crystal of him. Everything here comes
 * from the host's state: only numbers kept inside their limits
 * (net_mend_state) are used, and none looks anything up. */
#define LAB_BOXES (2 + LAB_WINGS * 4 + LAB_DOORS * 3 + 8)
static int draw_lab(float (*out)[INSTANCE_FLOATS], int n, int frames, float far, int* triangles) {
    int first = n;
    if (in_world) {
        float dx = station_x + 0.5f - me->body.x, dz = station_z + 0.5f - me->body.z;
        if (station_y < 0 || dx * dx + dz * dz > far * far) return n;
        /* The hatch: its lid thrown back against the wall, and a rail by the opening. */
        float lid[INSTANCE_FLOATS] = {station_x - 0.9f, station_y + 1.5f, station_z - 0.5f, 0.05f, 0.5f, 1.45f, 0, 0.30f, 0.31f, 0.34f};
        float rail[INSTANCE_FLOATS] = {station_x + 1.04f, station_y + 1.45f, station_z - 0.5f, 0.03f, 0.45f, 1.45f, 0, 0.42f, 0.36f, 0.20f};
        memcpy(out[n++], lid, sizeof lid);
        memcpy(out[n++], rail, sizeof rail);
        *triangles += (n - first) * 12;
        return n;
    }
    if (!in_lab) return n;
    float pulse = 0.5f + 0.5f * sinf(frames * 0.11f);
    for (int w = 0; w < LAB_WINGS; w++) {
        int on = (lab.on >> w) & 1;
        float x = lab.gen_x[w] + 0.5f, y = LAB_FEET, z = lab.gen_z[w] + 0.5f;
        float top[INSTANCE_FLOATS] = {x, y + 1.12f, z, 0.42f, 0.12f, 0.42f, 0, 0.26f, 0.28f, 0.30f};
        float band[INSTANCE_FLOATS] = {x, y + 0.5f, z, 0.53f, 0.08f, 0.53f, 0, 0.58f, 0.44f, 0.14f};
        float lamp[INSTANCE_FLOATS] = {x, y + 1.32f, z, 0.1f, 0.08f, 0.1f, 0, 0.30f, 0.07f, 0.06f};
        float pipe[INSTANCE_FLOATS] = {x + 0.3f, y + 1.9f, z + 0.3f, 0.06f, 0.9f, 0.06f, 0, 0.22f, 0.22f, 0.24f};
        if (on) { lamp[7] = 2.55f + 0.3f * pulse; lamp[8] = 2.95f; lamp[9] = 2.6f; } /* lit by itself */
        else if (frames / 40 % 2) { lamp[7] = 2.75f; lamp[8] = 2.2f; lamp[9] = 2.12f; } /* a red light blinks: it waits */
        memcpy(out[n++], top, sizeof top);
        memcpy(out[n++], band, sizeof band);
        memcpy(out[n++], lamp, sizeof lamp);
        memcpy(out[n++], pipe, sizeof pipe);
    }
    /* Doors with power: a bright frame, humming. */
    for (int d = 0; d < LAB_DOORS; d++) {
        if (!((lab.doors >> d) & 1) || !lab_door_powered(d)) continue;
        int bx, bz;
        lab_door_spot(d, &bx, &bz);
        float cx = d < 6 ? bx + 0.5f : bx + 1.0f, cz = d < 6 ? bz + 1.0f : bz + 0.5f, glow = 2.7f + 0.2f * pulse;
        for (int e = -1; e <= 1; e += 2) {
            float post[INSTANCE_FLOATS] = {d < 6 ? cx : cx + e * 0.97f, LAB_FEET + 1.5f, d < 6 ? cz + e * 0.97f : cz,
                                           0.03f, 1.5f, 0.03f, 0, glow, 2.95f, 3.0f};
            memcpy(out[n++], post, sizeof post);
        }
        float bar[INSTANCE_FLOATS] = {cx, LAB_FEET + 2.96f, cz, d < 6 ? 0.03f : 1.0f, 0.03f, d < 6 ? 1.0f : 0.03f, 0, glow, 2.95f, 3.0f};
        memcpy(out[n++], bar, sizeof bar);
    }
    /* The Porteiro. */
    const Porteiro* p = &lab.p;
    if (p->shown > 0.02f && p->state != PORT_GONE) {
        float k = p->crystal > 1 ? 1 : p->crystal < 0 ? 0 : p->crystal, s = p->shown > 1 ? 1 : p->shown;
        float sy = sinf(p->yaw), cy = cosf(p->yaw), sway = p->state == PORT_STILL || p->state == PORT_CRYSTAL ? 0 : 0.04f * sinf(frames * 0.09f);
        /* Dark and thin; crystal, he is pale and catches the light. */
        float c[3] = {mixf(0.07f, 0.72f, k), mixf(0.06f, 0.86f, k), mixf(0.10f, 0.94f, k)};
        float thin = 0.2f * (0.35f + 0.65f * s), x = p->x + sway * cy, z = p->z + sway * sy, y = p->y;
        float legs[INSTANCE_FLOATS] = {x, y + 0.6f * s, z, thin * 0.8f, 0.6f * s, 0.11f, p->yaw, c[0], c[1], c[2]};
        float body[INSTANCE_FLOATS] = {x, y + 1.65f * s, z, thin, 0.5f * s, 0.13f, p->yaw, c[0] * 1.2f, c[1] * 1.2f, c[2] * 1.2f};
        float head[INSTANCE_FLOATS] = {x + sy * 0.05f, y + 2.38f * s, z - cy * 0.05f, 0.15f, 0.22f * s, 0.15f, p->yaw,
                                       c[0] * 1.4f, c[1] * 1.4f, c[2] * 1.4f};
        memcpy(out[n++], legs, sizeof legs);
        memcpy(out[n++], body, sizeof body);
        memcpy(out[n++], head, sizeof head);
        for (int e = -1; e <= 1; e += 2) { /* long arms, down to the knees */
            float arm[INSTANCE_FLOATS] = {x + cy * (thin + 0.07f) * e, y + 1.35f * s, z + sy * (thin + 0.07f) * e, 0.05f, 0.78f * s, 0.06f,
                                          p->yaw, c[0], c[1], c[2]};
            memcpy(out[n++], arm, sizeof arm);
        }
        if (k < 0.5f) { /* one pale slit for a face, until the light takes it */
            float eye[INSTANCE_FLOATS] = {x + sy * 0.2f, y + 2.4f * s, z - cy * 0.2f, 0.09f, 0.015f, 0.02f, p->yaw, 2.8f, 2.75f, 2.6f};
            memcpy(out[n++], eye, sizeof eye);
        }
    }
    *triangles += (n - first) * 12;
    return n;
}
