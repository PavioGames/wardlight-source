/* Wardlight: turns a chunk of blocks into triangles, with ambient
 * occlusion and lamp light (light.c). Drawing only: the rules do not need it.
 * Part of the game's one translation unit: included by blocks.c, in its
 * order (see the list there). */

/* ---- Meshing ---------------------------------------------------------- */

/* One vertex: position inside the chunk in quarters of a block, its face
 * (bits 0-2: 0-5 as a cube's, 6 a slope facing up, 7 one facing down;
 * bits 3-5: an eighth of a block more along x, y and z, for the little
 * cubes of carved blocks); where it is on the texture (u + 16 v, each in
 * eighths, 0 to 8), layer, ambient occlusion (bits 0-1: 0-3; bit 2, in
 * a cave) and lamp light (0-LIGHT_MAX). 8 bytes, whatever the height of the
 * place: y holds the height's low 8 bits (in quarters: 64 blocks) and ao's
 * bits 3-5 the band of 64 it is in (vertex_up), up to 512 blocks. */
typedef struct {
    uint8_t x, y, z, face;
    uint8_t uv, layer, ao, light;
} Vertex;

/* Puts the vertex at [quarters] of a block from the bottom of its place,
 * keeping its ao's low bits. */
static void vertex_up(Vertex* v, int quarters) {
    v->y = (uint8_t)(quarters & 255);
    v->ao = (uint8_t)((v->ao & 7) | (quarters >> 8 & 7) << 3);
}

/* Sets the vertex's shadow (0-3, 4 more in a cave), keeping its height. */
static void vertex_ao(Vertex* v, int ao) { v->ao = (uint8_t)((v->ao & ~7) | (ao & 7)); }

#define MAX_CHUNK_FIRES 8

/* Each chunk's column is drawn in floors, and only the floors that can be
 * on the screen: its quads are in the buffer by floor, the opaque ones
 * first, so that neighbouring floors still go in one draw call. Floors of
 * 8 blocks: with 16, a floor holding both the ground and a cave under it
 * lets the cave be seen into, and 4 adds draw calls for little (measured
 * with tools/draw_bench.sh). */
#define FLOOR 8
/* The most floors a place has (WY_MOST high); the place on the screen has
 * WY / FLOOR of them (mesh_floors). A floor of only air has nothing to
 * draw: it is not meshed, and sees through all its faces. */
#define FLOORS (WY_MOST / FLOOR)
#define mesh_floors (WY / FLOOR)
typedef uint64_t FloorMask; /* of a chunk, one bit a floor, bit 0 the lowest */

typedef struct {
    GLuint vao, vbo;
    int quads;       /* opaque quads, first in the buffer */
    int water_quads; /* water and glass quads, after the opaque ones */
    int floor_quads[2][FLOORS];      /* of each floor, from the bottom: opaque, then water and glass */
    /* Of each floor, for each of its six faces (as face_normal), the faces
     * one can see out of through it, going through cells that do not hide
     * what is behind them: a cave closed off under the ground sees none. */
    uint8_t floor_links[FLOORS][6];
    /* Campfires are not cubes: meshing lists them here and they are drawn
     * as boxes with the creatures (see draw_campfire). */
    int fire_count;
    int16_t fires[MAX_CHUNK_FIRES][3];
    int meshed; /* 0: never meshed in the place on the screen, for the player has not been near it */
    int ci, cj;   /* the chunk of the place it holds the mesh of (see mesh_window) */
    size_t bytes; /* its vertex buffer */
} Chunk;

/* The meshes are kept for a window of MAX_CHUNKS x MAX_CHUNKS chunks round
 * the eye, so a place may be wider than that: chunk i, j of the place is
 * in chunks[i % MESH_WINDOW][j % MESH_WINDOW] (chunk_slot), which says which
 * chunk it holds; one of a place no wider than the window holds all of it.
 * The window's lowest chunk is window_i0, window_j0 (mesh_window), the
 * chunks in it up to window_i0 + window_side. */
#ifndef MESH_WINDOW
#define MESH_WINDOW MAX_CHUNKS /* a test build may make it narrower (-DMESH_WINDOW=12) to see the window move */
#endif
static Chunk chunks[MAX_CHUNKS][MAX_CHUNKS];
static int window_i0, window_j0;
#define window_side (CHUNKS < MESH_WINDOW ? CHUNKS : MESH_WINDOW)
#define FOR_WINDOW(i, j) \
    for (int i = window_i0; i < window_i0 + window_side; i++) \
        for (int j = window_j0; j < window_j0 + window_side; j++)

static Chunk* chunk_slot(int i, int j) { return &chunks[i % MESH_WINDOW][j % MESH_WINDOW]; }

/* Whether ch (chunk_slot(i, j)) holds chunk i, j's mesh. */
static int chunk_meshed(const Chunk* ch, int i, int j) { return ch->meshed && ch->ci == i && ch->cj == j; }

/* Centres the window on x, z (as far as the place lets it). */
static void mesh_window(float x, float z) {
    int most = CHUNKS - window_side;
    int i0 = (int)floorf(x / CHUNK) - window_side / 2, j0 = (int)floorf(z / CHUNK) - window_side / 2;
    window_i0 = i0 < 0 ? 0 : i0 > most ? most : i0;
    window_j0 = j0 < 0 ? 0 : j0 > most ? most : j0;
}

/* Four corners per face, counter-clockwise seen from outside. */
static const int face_corners[6][4][3] = {
    {{1, 0, 1}, {1, 0, 0}, {1, 1, 0}, {1, 1, 1}},
    {{0, 0, 0}, {0, 0, 1}, {0, 1, 1}, {0, 1, 0}},
    {{0, 1, 1}, {1, 1, 1}, {1, 1, 0}, {0, 1, 0}},
    {{0, 0, 0}, {1, 0, 0}, {1, 0, 1}, {0, 0, 1}},
    {{0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1}},
    {{1, 0, 0}, {0, 0, 0}, {0, 1, 0}, {1, 1, 0}},
};
static const uint8_t corner_uv[4][2] = {{0, 1}, {1, 1}, {1, 0}, {0, 0}};

/* Whether any block of the chunk being meshed or around it has a form:
 * if not, every block is a whole cube and the faster tests serve. */
static int mesh_forms;

/* Whether the cell hides what is behind it, in the chunk being meshed. */
static int mesh_opaque(int x, int y, int z) { return mesh_forms ? cell_opaque(x, y, z) : is_opaque(block_at(x, y, z)); }

/* Classic voxel ambient occlusion: count the solid blocks around a corner. */
static int corner_ao(int x, int y, int z, int face, const int* c) {
    const int* n = face_normal[face];
    int ox = x + n[0], oy = y + n[1], oz = z + n[2];
    int axis_a[3] = {0}, axis_b[3] = {0};
    int a = 0, b = 0;
    for (int i = 0; i < 3; i++) {
        if (n[i] != 0) continue;
        int d = c[i] ? 1 : -1;
        if (!a) { axis_a[i] = d; a = 1; } else { axis_b[i] = d; b = 1; }
    }
    (void)b;
    int s1 = mesh_opaque(ox + axis_a[0], oy + axis_a[1], oz + axis_a[2]);
    int s2 = mesh_opaque(ox + axis_b[0], oy + axis_b[1], oz + axis_b[2]);
    int corner = mesh_opaque(ox + axis_a[0] + axis_b[0], oy + axis_a[1] + axis_b[1], oz + axis_a[2] + axis_b[2]);
    if (s1 && s2) return 0;
    return 3 - (s1 + s2 + corner);
}

/* Smooth lamp light at a corner: the average over the open cells in front of
 * the face that touch the corner (the same cells ambient occlusion looks at). */
static int corner_light(int x, int y, int z, int face, const int* c) {
    if (!light_on) return 0;
    const int* n = face_normal[face];
    int ox = x + n[0], oy = y + n[1], oz = z + n[2];
    int a[3] = {0}, b[3] = {0}, have_a = 0;
    for (int i = 0; i < 3; i++) {
        if (n[i] != 0) continue;
        int d = c[i] ? 1 : -1;
        if (!have_a) { a[i] = d; have_a = 1; } else b[i] = d;
    }
    int open1 = !mesh_opaque(ox + a[0], oy + a[1], oz + a[2]);
    int open2 = !mesh_opaque(ox + b[0], oy + b[1], oz + b[2]);
    int sum = light_at(ox, oy, oz), count = 1;
    if (open1) { sum += light_at(ox + a[0], oy + a[1], oz + a[2]); count++; }
    if (open2) { sum += light_at(ox + b[0], oy + b[1], oz + b[2]); count++; }
    if ((open1 || open2) && !mesh_opaque(ox + a[0] + b[0], oy + a[1] + b[1], oz + a[2] + b[2])) {
        sum += light_at(ox + a[0] + b[0], oy + a[1] + b[1], oz + a[2] + b[2]);
        count++;
    }
    return (sum + count / 2) / count;
}

/* The graphics quality the chunks are meshed at (the settings' "Qualidade
 * gráfica", SharedIo.graphics_quality): GRAPHICS_LIGHT is how the game has
 * always looked; from GRAPHICS_MEDIUM the faces of blocks cut into a shape
 * or carved get the corners' shadow and the lamps' light as smooth as a
 * cube's; GRAPHICS_FINE adds the lamps' glow in the mist (shaders.c). */
enum { GRAPHICS_LIGHT, GRAPHICS_MEDIUM, GRAPHICS_FINE, GRAPHICS_LEVELS };
static int mesh_quality;

/* How strongly the lamps glow in the mist with GRAPHICS_FINE, in percent of
 * how they first did (too bright, the author found): the one number to
 * turn. The PC's settings file takes another ("glow 0" to "glow 200"),
 * and so does WARDLIGHT_GLOW, for a test. */
#define GLOW_PERCENT 70
static int glow_percent = GLOW_PERCENT;

/* The corners' shadow (0-3, as corner_ao) and the lamps' light at a vertex
 * anywhere on a face, not only at a cell's corner: q is the vertex and c
 * the middle of its face, both in eighths of a block in the world; face as
 * a Vertex has it (a slope looks up or down). The vertex is taken a hair
 * toward the middle of its face and out of it, and the cells around it
 * there are looked at as corner_ao and corner_light look at a cube's. */
static void vertex_shade(const float* q, const float* c, int face, int* ao, int* light) {
    int f = face == 6 ? 2 : face == 7 ? 3 : face;
    const int* n = face_normal[f];
    float at[3];
    int cell[3], d[3] = {0};
    for (int a = 0; a < 3; a++) {
        at[a] = (q[a] + (c[a] - q[a]) * 0.02f) / CARVE_RES + n[a] * 0.02f;
        cell[a] = (int)floorf(at[a]);
        if (!n[a]) d[a] = at[a] - cell[a] < 0.5f ? -1 : 1;
    }
    int ta[3] = {0}, tb[3] = {0}, have = 0;
    for (int a = 0; a < 3; a++) {
        if (n[a]) continue;
        if (!have) ta[a] = d[a], have = 1;
        else tb[a] = d[a];
    }
    int x = cell[0], y = cell[1], z = cell[2];
    int s1 = mesh_opaque(x + ta[0], y + ta[1], z + ta[2]), s2 = mesh_opaque(x + tb[0], y + tb[1], z + tb[2]);
    int corner = mesh_opaque(x + ta[0] + tb[0], y + ta[1] + tb[1], z + ta[2] + tb[2]);
    *ao = s1 && s2 ? 0 : 3 - (s1 + s2 + corner);
    if (!light_on) {
        *light = 0;
        return;
    }
    int sum = light_at(x, y, z), count = 1;
    if (!s1) sum += light_at(x + ta[0], y + ta[1], z + ta[2]), count++;
    if (!s2) sum += light_at(x + tb[0], y + tb[1], z + tb[2]), count++;
    if ((!s1 || !s2) && !corner) sum += light_at(x + ta[0] + tb[0], y + ta[1] + tb[1], z + ta[2] + tb[2]), count++;
    *light = (sum + count / 2) / count;
}

static Vertex* scratch;
static int scratch_quads, scratch_room;

/* Whether the scratch buffer has room for one more quad, growing it (a
 * tall place's chunk may take more than the first room). */
#define SCRATCH_MOST (CHUNK * CHUNK * WY_MOST * 3)
static int scratch_fits(void) {
    if (scratch_quads < scratch_room) return 1;
    if (scratch_room >= SCRATCH_MOST) return 0; /* cannot happen for real terrain */
    int room = scratch_room ? scratch_room * 2 : CHUNK * CHUNK * WY_BEFORE_28 * 3;
    if (room > SCRATCH_MOST) room = SCRATCH_MOST;
    Vertex* grown = realloc(scratch, (size_t)room * 4 * sizeof(Vertex));
    if (!grown) return 0;
    scratch = grown;
    scratch_room = room;
    return 1;
}

/* Of the chunk being meshed and a column around it, the height of the
 * highest ground (world.c, is_earth) in each column, -1 for none: a face
 * whose cell has ground above it is in a cave, dark by day (its ao gets 4,
 * see world_vs). Only the world has caves. */
static int16_t mesh_earth[CHUNK + 2][CHUNK + 2];
static int mesh_earth_x, mesh_earth_z;

static void mesh_earth_find(int cx, int cz) {
    mesh_earth_x = cx - 1, mesh_earth_z = cz - 1;
    for (int i = 0; i < CHUNK + 2; i++)
        for (int k = 0; k < CHUNK + 2; k++) {
            int top = -1, x = mesh_earth_x + i, z = mesh_earth_z + k;
            if (at_home && x >= 0 && z >= 0 && x < WX && z < WZ)
                for (int y = column_top(world_column(x / CHUNK, z / CHUNK), x % CHUNK, z % CHUNK); y >= 0 && top < 0; y--)
                    if (is_earth(block_at(x, y, z))) top = y; /* from its highest block: the air over it is no ground */
            mesh_earth[i][k] = (int16_t)top;
        }
}

/* Whether the cell x, y, z has ground over it (one of the columns around the chunk being meshed). */
static int mesh_under(int x, int y, int z) {
    int i = x - mesh_earth_x, k = z - mesh_earth_z;
    return i >= 0 && k >= 0 && i < CHUNK + 2 && k < CHUNK + 2 && y < mesh_earth[i][k];
}
static int max_quads; /* size of the shared index buffer */

/* The layer a whole cube's face shows, and its corners' shadow and lamp
 * light (as face_corners orders them). */
static int face_look(int x, int y, int z, int face, int block, int ao[4], int light[4]) {
    int layer = texture_for(block, shown_face(block, x, y, z, face));
    if (layer == T_PORTAL_FRONT) layer += portal_colour_at(x, y, z);
    if (layer == T_SIGN) layer += haven_sign_part(x, y, z); /* ALTAMAR, two letters a block */
    /* In a cave (ground over the cell it faces): 4 more in its ao, dark by day (world_vs); faces merge only with their like. */
    int under = mesh_under(x + face_normal[face][0], y + face_normal[face][1], z + face_normal[face][2]) ? 4 : 0;
    for (int i = 0; i < 4; i++) {
        const int* c = face_corners[face][i];
        ao[i] = (block == WATER ? 3 : corner_ao(x, y, z, face, c)) | under;
        light[i] = corner_light(x, y, z, face, c);
        if (block == LUME && light[i] < LIGHT_MAX - 2) light[i] = LIGHT_MAX - 2; /* its own faint glow, without a fire */
    }
    return layer;
}

/* A face of a whole cube, or (span) of a rectangle of them: from the cell
 * at x, y, z, span[a] cells along each axis (1 along the face's own).
 * A rectangle's vertices carry the face with bit 6 set and no texture
 * corner: the shader takes the texture from the position, repeated once
 * a block, so it looks as its cubes' faces would one by one. */
static int quad_out(int count, int cx, int cz, int x, int y, int z, int face, const int span[3], int layer, const int ao[4], const int light[4]) {
    if (!scratch_fits()) return count;
    Vertex* v = scratch + scratch_quads * 4;
    int merged = span[0] > 1 || span[1] > 1 || span[2] > 1;
    for (int i = 0; i < 4; i++) {
        const int* c = face_corners[face][i];
        v[i].x = (uint8_t)((x - cx + c[0] * span[0]) * 4);
        v[i].z = (uint8_t)((z - cz + c[2] * span[2]) * 4);
        v[i].face = (uint8_t)(face | (merged ? 64 : 0));
        v[i].uv = merged ? 0 : (uint8_t)(corner_uv[i][0] * 8 + 16 * corner_uv[i][1] * 8);
        v[i].layer = (uint8_t)layer;
        v[i].ao = (uint8_t)ao[i];
        v[i].light = (uint8_t)light[i];
        vertex_up(&v[i], (y + c[1] * span[1]) * 4);
    }
    scratch_quads++;
    return count + 1;
}

/* ---- Merging faces -------------------------------------------------------- */

/* Faces of whole cubes next to each other in the same plane, with the same
 * picture, are drawn as one rectangle (inside a floor, so the floors still
 * draw apart) when that changes nothing on the screen
 * (tools/merge_check.sh): along an axis of the plane, only faces whose
 * corners' shadow and lamp light do not change along it, and are the same
 * from face to face. Then the rectangle's corners carry its faces' and the
 * light between them is what each face had: the shadow at the foot of a
 * wall changes up the wall, so a row of it along the ground is one
 * rectangle. WARDLIGHT_MERGE=0 draws every face apart. */
static int merge_faces = -1;
/* Of the floor being meshed, each face of each cell drawn: 1 << 63, its
 * layer, its four corners' shadow (2 bits each) << 8 and light (4 bits
 * each) << 16, and 1 << 32 in a cave (ao's 4, face_look); 0 if not drawn. */
static uint64_t merge_keys[6][CHUNK][FLOOR][CHUNK];

static int face_out(int count, int cx, int cz, int y0, int x, int y, int z, int face, int block) {
    int ao[4], light[4];
    int layer = face_look(x, y, z, face, block, ao, light);
    if (!merge_faces) {
        static const int one[3] = {1, 1, 1};
        return quad_out(count, cx, cz, x, y, z, face, one, layer, ao, light);
    }
    uint64_t key = 1ull << 63 | (uint64_t)layer | (uint64_t)(ao[0] >> 2 & 1) << 32;
    for (int i = 0; i < 4; i++) key |= (uint64_t)(ao[i] & 3) << (8 + 2 * i) | (uint64_t)light[i] << (16 + 4 * i);
    merge_keys[face][x - cx][y - y0][z - cz] = key;
    return count;
}

/* Whether the face's corners in [key] keep their shadow and light along
 * [axis]: corners at the same place on the other axis of the plane agree. */
static int key_flat_along(int face, uint64_t key, int axis) {
    int other = 3 - face / 2 - axis;
    for (int i = 0; i < 4; i++)
        for (int j = i + 1; j < 4; j++)
            if (face_corners[face][i][other] == face_corners[face][j][other] &&
                ((key >> (8 + 2 * i) & 3) != (key >> (8 + 2 * j) & 3) || (key >> (16 + 4 * i) & 15) != (key >> (16 + 4 * j) & 15)))
                return 0;
    return 1;
}

/* The faces in merge_keys, as few rectangles as a greedy sweep finds: each
 * takes as many faces along one axis of its plane as match, then as many
 * rows of those along the other. Clears merge_keys. */
static int merged_out(int count, int cx, int cz, int y0) {
    static const int size[3] = {CHUNK, FLOOR, CHUNK};
    for (int f = 0; f < 6; f++) {
        int a = f / 2, b = a == 0 ? 1 : 0, c = a == 2 ? 1 : 2;
        for (int s = 0; s < size[a]; s++)
            for (int i = 0; i < size[b]; i++)
                for (int j = 0; j < size[c]; j++) {
                    int at[3];
                    at[a] = s, at[b] = i, at[c] = j;
                    uint64_t key = merge_keys[f][at[0]][at[1]][at[2]];
                    if (!key) continue;
                    int w = 1, h = 1;
                    while (j + w < size[c] && key_flat_along(f, key, c)) {
                        int n[3] = {at[0], at[1], at[2]};
                        n[c] += w;
                        if (merge_keys[f][n[0]][n[1]][n[2]] != key) break;
                        w++;
                    }
                    while (i + h < size[b] && key_flat_along(f, key, b)) {
                        int ok = 1;
                        for (int k = 0; k < w && ok; k++) {
                            int n[3] = {at[0], at[1], at[2]};
                            n[b] += h, n[c] += k;
                            ok = merge_keys[f][n[0]][n[1]][n[2]] == key;
                        }
                        if (!ok) break;
                        h++;
                    }
                    for (int r = 0; r < h; r++)
                        for (int k = 0; k < w; k++) {
                            int n[3] = {at[0], at[1], at[2]};
                            n[b] += r, n[c] += k;
                            merge_keys[f][n[0]][n[1]][n[2]] = 0;
                        }
                    int span[3] = {1, 1, 1}, ao[4], light[4];
                    span[b] = h, span[c] = w;
                    for (int k = 0; k < 4; k++) ao[k] = (int)(key >> (8 + 2 * k) & 3) | (int)(key >> 32 & 1) << 2, light[k] = (int)(key >> (16 + 4 * k) & 15);
                    count = quad_out(count, cx, cz, cx + at[0], y0 + at[1], cz + at[2], f, span, (int)(key & 0xFF), ao, light);
                }
    }
    return count;
}

/* ---- Blocks cut into a shape -------------------------------------------- */

/* The block at x, y, z, cut into [form] (form_faces, world.c), as faces
 * into the scratch buffer: those on a side of its cell that the block
 * touching it there covers whole are left out. Returns count plus the
 * faces emitted. */
static int shape_emit(int count, int cx, int cz, int x, int y, int z, int block, int form) {
    FormFace faces[FORM_FACES_MOST];
    int n_faces = form_faces(form, faces);
    for (int k = 0; k < n_faces; k++) {
        if (!scratch_fits()) break;
        const FormFace* f = &faces[k];
        if (f->side >= 0) { /* on a side of the cell: what touches it there may hide it */
            const int* d = face_normal[f->side];
            int other = block_at(x + d[0], y + d[1], z + d[2]);
            if (f->side == 3 && y == 0) continue;
            if ((is_opaque(other) || other == block) &&
                !(form_face_mask(form, f->side) & ~cell_face_mask(x + d[0], y + d[1], z + d[2], f->side ^ 1)))
                continue;
        }
        int layer = texture_for(block, f->face < 6 ? f->face : f->face == 6 ? 2 : 3), light = light_at(x, y, z);
        Vertex* v = scratch + scratch_quads * 4;
        float mid[3] = {0};
        for (int i = 0; i < 4; i++)
            for (int a = 0; a < 3; a++) mid[a] += ((a == 0 ? x : a == 1 ? y : z) * CARVE_RES + f->at[i][a] * 2) / 4.0f;
        for (int i = 0; i < 4; i++) {
            const int* c = f->at[i];
            v[i].x = (uint8_t)((x - cx) * 4 + c[0]);
            v[i].z = (uint8_t)((z - cz) * 4 + c[2]);
            v[i].face = (uint8_t)f->face;
            v[i].uv = (uint8_t)(f->uv[i][0] * 2 + 16 * f->uv[i][1] * 2);
            v[i].layer = (uint8_t)layer;
            v[i].ao = 3;
            v[i].light = (uint8_t)light;
            vertex_up(&v[i], y * 4 + c[1]);
            if (mesh_quality >= GRAPHICS_MEDIUM) { /* the corners' shadow and smooth light, as a cube's */
                float q[3] = {(float)(x * CARVE_RES + c[0] * 2), (float)(y * CARVE_RES + c[1] * 2), (float)(z * CARVE_RES + c[2] * 2)};
                int ao, lit;
                vertex_shade(q, mid, f->face, &ao, &lit);
                vertex_ao(&v[i], ao);
                v[i].light = (uint8_t)lit;
            }
            if (mesh_under(x, y, z)) v[i].ao |= 4;
        }
        scratch_quads++;
        count++;
    }
    return count;
}

/* ---- Carved blocks ------------------------------------------------------ */

/* Writes a vertex at P eighths of a block along x, y and z from the corner
 * of the chunk being meshed (the eighth goes in the face's bits 3-5). */
static void eighth_vertex(Vertex* v, const int* p, int face, int u, int w, int layer, int light) {
    v->x = (uint8_t)(p[0] >> 1);
    v->z = (uint8_t)(p[2] >> 1);
    v->face = (uint8_t)(face | (p[0] & 1) << 3 | (p[1] & 1) << 4 | (p[2] & 1) << 5);
    v->uv = (uint8_t)(u + 16 * w);
    v->layer = (uint8_t)layer;
    v->ao = 3;
    v->light = (uint8_t)light;
    vertex_up(v, p[1] >> 1);
}

/* The cube i, j, k of a carving of 16 (its cubes as carving_at gives them). */
#define FINE_RES (2 * CARVE_RES)
#define FINE_AT(bits, i, j, k) (((bits)[((i) * FINE_RES + (j)) * FINE_RES / 8 + (k) / 8] >> ((k) % 8)) & 1)

/* Whether the little cube of the cell x, y, z at i, j, k, seen from a
 * neighbour across its side [face] (the cube lies on that side), hides
 * what touches it there: it is there and its block hides (opaque, or the
 * same as the one looking); a block cut into a shape only where the
 * quarter of its face is covered. */
static int cube_hides(int x, int y, int z, int face, int i, int j, int k, int looking) {
    int b = block_at(x, y, z), f = form_at(x, y, z);
    if (b == AIR || !(is_opaque(b) || b == looking)) return 0;
    if (FORM_SHAPE(f) == SHAPE_CUBE && !form_carved(f)) return 1;
    if (!form_carved(f)) { /* the quarter of the face this cube is in */
        int a, q;
        switch (face) {
        case 0: case 1: a = j / 2; q = k / 2; break;
        case 2: case 3: a = k / 2; q = i / 2; break;
        default: a = j / 2; q = i / 2; break;
        }
        return (form_face_mask(f, face) >> (a * 4 + q)) & 1;
    }
    static uint8_t fine[CARVING_BYTES_MOST];
    int res = 0;
    if (carving_at(x, y, z, &res, fine) && res == 2 * CARVE_RES) { /* hides only if all four of its finer cubes on that side are there */
        int lo[3] = {i * 2, j * 2, k * 2}, axis = face / 2;
        lo[axis] += face & 1 ? 0 : 1; /* the side it lies on: face 0, 2, 4 look from + (its high half), 1, 3, 5 from - */
        for (int u = 0; u < 2; u++)
            for (int w = 0; w < 2; w++) {
                int c[3] = {lo[0], lo[1], lo[2]}, d1 = axis == 0 ? 1 : 0, d2 = axis == 2 ? 1 : 2;
                c[d1] += u, c[d2] += w;
                if (!FINE_AT(fine, c[0], c[1], c[2])) return 0;
            }
        return 1;
    }
    uint8_t cubes[CUBES_BYTES];
    cell_cubes(x, y, z, cubes);
    return CUBE_AT(cubes, i, j, k);
}

/* The same for a cube of a carving of 16 (i, j, k of 16) looking across
 * [face] at the cell x, y, z: a neighbour of 16 by its own cube, any
 * other by the cube of 8 this one is in. */
static int fine_cube_hides(int x, int y, int z, int face, int i, int j, int k, int looking) {
    static uint8_t fine[CARVING_BYTES_MOST];
    int res = 0;
    if (form_carved(form_at(x, y, z)) && carving_at(x, y, z, &res, fine) && res == 2 * CARVE_RES) {
        int b = block_at(x, y, z);
        return b != AIR && (is_opaque(b) || b == looking) && FINE_AT(fine, i, j, k);
    }
    return cube_hides(x, y, z, face, i / 2, j / 2, k / 2, looking);
}

/* The block at x, y, z, carved, as faces into the scratch buffer: the
 * faces of its little cubes that nothing touches, each layer of them
 * merged into as few rectangles as it takes (one quad each, positions and
 * the texture in eighths). Returns count plus the faces emitted. */
static int carved_emit_fine(int count, int cx, int cz, int x, int y, int z, int block, const uint8_t* fine);
static int carved_emit(int count, int cx, int cz, int x, int y, int z, int block) {
    static uint8_t fine[CARVING_BYTES_MOST];
    int res = 0;
    if (carving_at(x, y, z, &res, fine) && res == FINE_RES) return carved_emit_fine(count, cx, cz, x, y, z, block, fine);
    uint8_t cubes[CUBES_BYTES];
    if (!cell_cubes(x, y, z, cubes)) return count;
    int light = light_at(x, y, z);
    for (int face = 0; face < 6; face++) {
        if (face == 3 && y == 0) continue;
        const int* n = face_normal[face];
        int ax = face / 2, d1 = ax == 0 ? 1 : 0, d2 = ax == 2 ? 1 : 2, layer = texture_for(block, face);
        for (int l = 0; l < CARVE_RES; l++) {
            uint8_t open[CARVE_RES][CARVE_RES] = {{0}}; /* [along d1][along d2] */
            int any = 0;
            for (int p = 0; p < CARVE_RES; p++)
                for (int q = 0; q < CARVE_RES; q++) {
                    int c[3];
                    c[ax] = l;
                    c[d1] = p;
                    c[d2] = q;
                    if (!CUBE_AT(cubes, c[0], c[1], c[2])) continue;
                    int o[3] = {c[0] + n[0], c[1] + n[1], c[2] + n[2]}, hidden;
                    if (o[ax] >= 0 && o[ax] < CARVE_RES) {
                        hidden = CUBE_AT(cubes, o[0], o[1], o[2]);
                    } else {
                        o[ax] = o[ax] < 0 ? CARVE_RES - 1 : 0;
                        hidden = cube_hides(x + n[0], y + n[1], z + n[2], face ^ 1, o[0], o[1], o[2], block);
                    }
                    if (!hidden) open[p][q] = 1, any = 1;
                }
            if (!any) continue;
            for (int p = 0; p < CARVE_RES; p++)
                for (int q = 0; q < CARVE_RES; q++) {
                    if (!open[p][q]) continue;
                    int w = 1, h = 1;
                    while (q + w < CARVE_RES && open[p][q + w]) w++;
                    for (int more = 1; p + h < CARVE_RES && more; ) {
                        for (int t = 0; t < w && more; t++) more = open[p + h][q + t];
                        if (more) h++;
                    }
                    for (int pp = p; pp < p + h; pp++)
                        for (int t = 0; t < w; t++) open[pp][q + t] = 0;
                    if (!scratch_fits()) return count;
                    int lo[3], hi[3];
                    lo[ax] = hi[ax] = l + (n[ax] > 0); /* the plane the face is on */
                    lo[d1] = p; hi[d1] = p + h;
                    lo[d2] = q; hi[d2] = q + w;
                    Vertex* v = scratch + scratch_quads * 4;
                    float mid[3];
                    for (int a = 0; a < 3; a++)
                        mid[a] = (a == 0 ? x : a == 1 ? y : z) * CARVE_RES + (lo[a] + hi[a]) / 2.0f;
                    for (int i = 0; i < 4; i++) {
                        const int* cc = face_corners[face][i];
                        int at[3], local[3];
                        for (int a = 0; a < 3; a++) {
                            local[a] = a == ax ? lo[a] : cc[a] ? hi[a] : lo[a];
                            at[a] = (a == 0 ? (x - cx) : a == 1 ? y : (z - cz)) * CARVE_RES + local[a];
                        }
                        int u, t; /* on the texture, in eighths: as the shapes' faces have it (form_faces) */
                        if (ax == 1) { u = local[0]; t = local[2]; }
                        else if (ax == 0) { u = local[2]; t = CARVE_RES - local[1]; }
                        else { u = local[0]; t = CARVE_RES - local[1]; }
                        eighth_vertex(&v[i], at, face, u, t, layer, light);
                        if (mesh_quality >= GRAPHICS_MEDIUM) { /* the corners' shadow and smooth light, as a cube's */
                            float q[3] = {(float)(x * CARVE_RES + local[0]), (float)(y * CARVE_RES + local[1]), (float)(z * CARVE_RES + local[2])};
                            int ao, lit;
                            vertex_shade(q, mid, face, &ao, &lit);
                            vertex_ao(&v[i], ao);
                            v[i].light = (uint8_t)lit;
                        }
                        if (mesh_under(x, y, z)) v[i].ao |= 4;
                    }
                    scratch_quads++;
                    count++;
                }
        }
    }
    return count;
}

/* Writes a vertex at a[] sixteenths of a block along x, y and z from the
 * corner of the chunk being meshed (or the block a preview is drawn at):
 * its quarters, the eighth in the face's bits 3-5 and the sixteenth in
 * uv's bits 0-2; the face has bit 6 set, so the shader takes the texture
 * from where the vertex is, which leaves uv free. */
static void sixteenth_vertex(Vertex* v, const int* a, int face, int layer, int light) {
    v->x = (uint8_t)(a[0] >> 2);
    v->z = (uint8_t)(a[2] >> 2);
    v->face = (uint8_t)(face | 64 | (a[0] >> 1 & 1) << 3 | (a[1] >> 1 & 1) << 4 | (a[2] >> 1 & 1) << 5);
    v->uv = (uint8_t)((a[0] & 1) | (a[1] & 1) << 1 | (a[2] & 1) << 2);
    v->layer = (uint8_t)layer;
    v->ao = 3;
    v->light = (uint8_t)light;
    vertex_up(v, a[1] >> 2);
}

/* A carving of 16 (its cubes in fine) as carved_emit makes one of 8: each
 * layer's open faces merged into rectangles. A vertex is in sixteenths of
 * a block: its quarters in x, y, z, the eighth in the face's bits 3-5 and
 * the sixteenth in uv's bits 0-2; the face has bit 6 set, so the shader
 * takes the texture from where the vertex is (as for the rectangles of
 * whole faces), which leaves uv free. */
static int carved_emit_fine(int count, int cx, int cz, int x, int y, int z, int block, const uint8_t* fine) {
    int light = light_at(x, y, z);
    for (int face = 0; face < 6; face++) {
        if (face == 3 && y == 0) continue;
        const int* n = face_normal[face];
        int ax = face / 2, d1 = ax == 0 ? 1 : 0, d2 = ax == 2 ? 1 : 2, layer = texture_for(block, face);
        for (int l = 0; l < FINE_RES; l++) {
            uint8_t open[FINE_RES][FINE_RES] = {{0}}; /* [along d1][along d2] */
            int any = 0;
            for (int p = 0; p < FINE_RES; p++)
                for (int q = 0; q < FINE_RES; q++) {
                    int c[3];
                    c[ax] = l, c[d1] = p, c[d2] = q;
                    if (!FINE_AT(fine, c[0], c[1], c[2])) continue;
                    int o[3] = {c[0] + n[0], c[1] + n[1], c[2] + n[2]}, hidden;
                    if (o[ax] >= 0 && o[ax] < FINE_RES) {
                        hidden = FINE_AT(fine, o[0], o[1], o[2]);
                    } else {
                        o[ax] = o[ax] < 0 ? FINE_RES - 1 : 0;
                        hidden = fine_cube_hides(x + n[0], y + n[1], z + n[2], face ^ 1, o[0], o[1], o[2], block);
                    }
                    if (!hidden) open[p][q] = 1, any = 1;
                }
            if (!any) continue;
            for (int p = 0; p < FINE_RES; p++)
                for (int q = 0; q < FINE_RES; q++) {
                    if (!open[p][q]) continue;
                    int w = 1, h = 1;
                    while (q + w < FINE_RES && open[p][q + w]) w++;
                    for (int more = 1; p + h < FINE_RES && more; ) {
                        for (int t = 0; t < w && more; t++) more = open[p + h][q + t];
                        if (more) h++;
                    }
                    for (int pp = p; pp < p + h; pp++)
                        for (int t = 0; t < w; t++) open[pp][q + t] = 0;
                    if (!scratch_fits()) return count;
                    int lo[3], hi[3];
                    lo[ax] = hi[ax] = l + (n[ax] > 0);
                    lo[d1] = p, hi[d1] = p + h;
                    lo[d2] = q, hi[d2] = q + w;
                    Vertex* v = scratch + scratch_quads * 4;
                    float mid[3];
                    for (int a = 0; a < 3; a++) mid[a] = ((a == 0 ? x : a == 1 ? y : z) * FINE_RES + (lo[a] + hi[a]) / 2.0f) / 2.0f;
                    for (int i = 0; i < 4; i++) {
                        const int* cc = face_corners[face][i];
                        int at[3], local[3];
                        for (int a = 0; a < 3; a++) {
                            local[a] = a == ax ? lo[a] : cc[a] ? hi[a] : lo[a];
                            at[a] = (a == 0 ? (x - cx) : a == 1 ? y : (z - cz)) * FINE_RES + local[a]; /* sixteenths */
                        }
                        sixteenth_vertex(&v[i], at, face, layer, light);
                        if (mesh_quality >= GRAPHICS_MEDIUM) { /* the corners' shadow and smooth light, as a cube's (vertex_shade takes eighths) */
                            float qv[3] = {(x * FINE_RES + local[0]) / 2.0f, (y * FINE_RES + local[1]) / 2.0f, (z * FINE_RES + local[2]) / 2.0f};
                            int ao, lit;
                            vertex_shade(qv, mid, face, &ao, &lit);
                            vertex_ao(&v[i], ao);
                            v[i].light = (uint8_t)lit;
                        }
                        if (mesh_under(x, y, z)) v[i].ao |= 4;
                    }
                    scratch_quads++;
                    count++;
                }
        }
    }
    return count;
}

/* The saw's preview: when the player me holds the saw and aims at a block
 * it can cut into the chosen shape (saw.c, as the host would decide), that
 * shape's faces into out (FORM_FACES_MOST * 4 vertices), placed from the
 * corner of the block, whose cell goes to at. Returns how many faces (0:
 * nothing to show). */
static int saw_preview(const SharedIo* io, int* at, Vertex* out) {
    int hit[3], before[3];
    if (io->selected < 0 || io->selected >= PALETTE_SIZE || palette[io->selected] != SAW || !raycast(&me->body, hit, before)) return 0;
    int shape = io->cut_shape >= SHAPE_HALF && io->cut_shape < SHAPES_KNOWN ? io->cut_shape : SHAPE_HALF;
    int b = block_at(hit[0], hit[1], hit[2]), old = form_at(hit[0], hit[1], hit[2]), form = cut_form_for(&me->body, hit, shape);
    if (!half_of(b) || !lab_builds() || !block_may_change(hit[0], hit[1], hit[2]) || form == old || !form_inside(form, old)) return 0;
    FormFace faces[FORM_FACES_MOST];
    int n = form_faces(form, faces);
    for (int k = 0; k < n; k++)
        for (int i = 0; i < 4; i++) {
            Vertex* v = &out[k * 4 + i];
            v->x = (uint8_t)faces[k].at[i][0];
            v->y = (uint8_t)faces[k].at[i][1];
            v->z = (uint8_t)faces[k].at[i][2];
            v->face = (uint8_t)faces[k].face;
            v->uv = (uint8_t)(faces[k].uv[i][0] * 2 + 16 * faces[k].uv[i][1] * 2);
            v->layer = (uint8_t)texture_for(b, faces[k].face < 6 ? faces[k].face : faces[k].face == 6 ? 2 : 3);
            v->ao = 3;
            v->light = LIGHT_MAX; /* lit, to stand out */
        }
    at[0] = hit[0];
    at[1] = hit[1];
    at[2] = hit[2];
    return n;
}

/* For the finest graphics (GRAPHICS_FINE): the eight nearest things that
 * give light within LAMPS_REACH blocks of x, y, z, in the chunks that have
 * any in memory (chunk_lamps), into out as where each is and how bright
 * it shows in the air (a lamp 1, a campfire 0.8, a lit beacon 1.2, fading
 * with the distance). Returns how many. */
#define LAMPS_REACH 28.0f
static int lamps_in_air(float x, float y, float z, float out[8][4]) {
    int n = 0;
    float far[8];
    int ci0 = (int)floorf((x - LAMPS_REACH) / CHUNK), ci1 = (int)floorf((x + LAMPS_REACH) / CHUNK);
    int cj0 = (int)floorf((z - LAMPS_REACH) / CHUNK), cj1 = (int)floorf((z + LAMPS_REACH) / CHUNK);
    for (int ci = ci0 < 0 ? 0 : ci0; ci <= ci1 && ci < CHUNKS; ci++)
        for (int cj = cj0 < 0 ? 0 : cj0; cj <= cj1 && cj < CHUNKS; cj++) {
            const Column* col = slot_seen(this_dim, ci, cj)->column;
            if (!slot_seen(this_dim, ci, cj)->lamps || !col) continue;
            for (int i = 0; i < CHUNK; i++)
                for (int j = 0; j < WY; j++) {
                    if (j % SECTION == 0 && !col->part[j / SECTION] && !gives_light(col->fill[j / SECTION])) { /* a section all of one thing that gives none */
                        j += SECTION - 1;
                        continue;
                    }
                    for (int k = 0; k < CHUNK; k++) {
                        int b = column_get(col, i, j, k);
                        if (!gives_light(b)) continue;
                        if (b == LUME) { /* one in a cave's wall lights no mist (none is there): only one under the sky */
                            int buried = 0;
                            for (int up = j + 1; up < WY && !buried; up++) buried = is_earth(column_get(col, i, up, k));
                            if (buried) continue;
                        }
                        float lx = ci * CHUNK + i + 0.5f, ly = j + (b == CAMPFIRE ? 0.4f : 0.5f), lz = cj * CHUNK + k + 0.5f;
                        float dx = lx - x, dy = ly - y, dz = lz - z, d = sqrtf(dx * dx + dy * dy + dz * dz);
                        if (d > LAMPS_REACH) continue;
                        int at = n < 8 ? n++ : -1;
                        if (at < 0) { /* full: in place of the farthest, if this one is nearer */
                            int worst = 0;
                            for (int w = 1; w < 8; w++)
                                if (far[w] > far[worst]) worst = w;
                            if (far[worst] <= d) continue;
                            at = worst;
                        }
                        float bright = b == CAMPFIRE ? 0.8f : b == BEACON_ON ? 1.2f : b == LUME ? 0.45f : 1.0f;
                        out[at][0] = lx;
                        out[at][1] = ly;
                        out[at][2] = lz;
                        out[at][3] = bright * (1.0f - d / LAMPS_REACH);
                        far[at] = d;
                    }
                }
        }
    return n;
}

/* The chisel's preview: when the player me holds the chisel and aims at a
 * block it can carve (chisel.c, as the host would decide), the little cube
 * it would take out, its six faces into out (24 vertices), placed from the
 * corner of the block, whose cell goes to at. Returns how many faces (0:
 * nothing to show). */
static int chisel_preview(const SharedIo* io, int* at, Vertex* out) {
    int hit[3], before[3], cube[3];
    if (io->selected < 0 || io->selected >= PALETTE_SIZE || palette[io->selected] != CHISEL || !raycast(&me->body, hit, before)) return 0;
    int b = block_at(hit[0], hit[1], hit[2]);
    if (!half_of(b) || !lab_builds() || !block_may_change(hit[0], hit[1], hit[2]) || !chisel_aim(&me->body, hit, cube)) return 0;
    for (int face = 0; face < 6; face++) /* the little cube it would take out, as large as the chisel cuts (chisel_res) */
        for (int i = 0; i < 4; i++) {
            const int* c = face_corners[face][i];
            int p[3] = {cube[0] + c[0], cube[1] + c[1], cube[2] + c[2]};
            if (chisel_res == FINE_RES) sixteenth_vertex(&out[face * 4 + i], p, face, texture_for(b, face), LIGHT_MAX); /* lit, to stand out */
            else eighth_vertex(&out[face * 4 + i], p, face, corner_uv[i][0] * 8, corner_uv[i][1] * 8, texture_for(b, face), LIGHT_MAX);
        }
    at[0] = hit[0];
    at[1] = hit[1];
    at[2] = hit[2];
    return 6;
}

/* Fills links (see Chunk.floor_links) for the floor whose lowest corner
 * is x0, y0, z0, in the chunk being meshed (its column col): each open part
 * of it links the faces it touches. */
static void floor_links_at(const Column* col, int x0, int y0, int z0, uint8_t links[6]) {
    enum { N = CHUNK * FLOOR * CHUNK };
    static uint8_t open[N];
    static uint16_t stack[N];
    static const int step[6] = {FLOOR * CHUNK, -FLOOR * CHUNK, CHUNK, -CHUNK, 1, -1};
    int opened = 0;
    for (int x = 0; x < CHUNK; x++)
        for (int y = 0; y < FLOOR; y++)
            for (int z = 0; z < CHUNK; z++)
                opened += open[(x * FLOOR + y) * CHUNK + z] = mesh_forms ? !cell_opaque(x0 + x, y0 + y, z0 + z) : !is_opaque(column_get(col, x, y0 + y, z));
    memset(links, opened == N ? 0x3F : 0, 6);
    if (opened == 0 || opened == N) return;
    for (int start = 0; start < N; start++) {
        if (!open[start]) continue;
        int top = 0, touched = 0;
        open[start] = 0; /* from here on: seen */
        stack[top++] = (uint16_t)start;
        while (top) {
            int c = stack[--top], x = c / (FLOOR * CHUNK), y = c / CHUNK % FLOOR, z = c % CHUNK;
            int edge = (x == CHUNK - 1) << 0 | (x == 0) << 1 | (y == FLOOR - 1) << 2 | (y == 0) << 3 | (z == CHUNK - 1) << 4 | (z == 0) << 5;
            touched |= edge;
            for (int f = 0; f < 6; f++) {
                if (edge >> f & 1) continue; /* out of the floor: the face it touches */
                int n = c + step[f];
                if (open[n]) {
                    open[n] = 0;
                    stack[top++] = (uint16_t)n;
                }
            }
        }
        for (int f = 0; f < 6; f++)
            if (touched >> f & 1) links[f] |= (uint8_t)touched;
    }
}

/* Whether the floor [fl] of column col is only air: its section holds
 * nothing (a section is two floors). */
static int floor_air(const Column* col, int fl) {
    int k = fl * FLOOR / SECTION;
    return k >= col->sections || (!col->part[k] && col->fill[k] == AIR);
}

static void mesh_chunk(int ci, int cj) {
    Chunk* ch = chunk_slot(ci, cj);
    ch->ci = ci, ch->cj = cj;
    int cx = ci * CHUNK, cz = cj * CHUNK;
    if (merge_faces < 0) merge_faces = !getenv("WARDLIGHT_MERGE") || atoi(getenv("WARDLIGHT_MERGE")) != 0;
    mesh_forms = 0;
    for (int i = ci - 1; i <= ci + 1; i++)
        for (int j = cj - 1; j <= cj + 1; j++)
            if (i >= 0 && j >= 0 && i < CHUNKS && j < CHUNKS) {
                world_column(i, j); /* the faces look into them anyway */
                mesh_forms = mesh_forms || slot_seen(this_dim, i, j)->forms;
            }
    const Column* col = world_column(ci, cj);
    scratch_quads = 0;
    chunk_light(ci, cj);
    mesh_earth_find(cx, cz);
    int opaque = 0, water = 0;
    ch->fire_count = 0;
    for (int pass = 0; pass < 2; pass++)
        for (int fl = 0; fl < FLOORS; fl++) {
            int before = pass ? water : opaque;
            if (fl >= mesh_floors || floor_air(col, fl)) { /* nothing to draw */
                ch->floor_quads[pass][fl] = 0;
                continue;
            }
            for (int x = cx; x < cx + CHUNK; x++)
                for (int y = fl * FLOOR; y < fl * FLOOR + FLOOR; y++)
                    for (int z = cz; z < cz + CHUNK; z++) {
                        int b = column_get(col, x - cx, y, z - cz);
                        if (b == AIR || is_clear(b) != (pass == 1)) continue;
                        if (b == CAMPFIRE) {
                            if (ch->fire_count < MAX_CHUNK_FIRES) {
                                int16_t* f = ch->fires[ch->fire_count++];
                                f[0] = (int16_t)x; f[1] = (int16_t)y; f[2] = (int16_t)z;
                            }
                            continue;
                        }
                        int form = mesh_forms ? form_at(x, y, z) : 0;
                        if (form_carved(form)) {
                            if (pass == 0) opaque = carved_emit(opaque, cx, cz, x, y, z, b);
                            else water = carved_emit(water, cx, cz, x, y, z, b);
                            continue;
                        }
                        if (FORM_SHAPE(form) != SHAPE_CUBE) {
                            if (pass == 0) opaque = shape_emit(opaque, cx, cz, x, y, z, b, form);
                            else water = shape_emit(water, cx, cz, x, y, z, b, form);
                            continue;
                        }
                        for (int f = 0; f < 6; f++) {
                            const int* n = face_normal[f];
                            int other = block_at(x + n[0], y + n[1], z + n[2]);
                            int visible = b == WATER ? other == AIR || other == GLASS : !is_opaque(other) && other != b;
                            int of = mesh_forms ? form_at(x + n[0], y + n[1], z + n[2]) : 0;
                            if (of && (FORM_SHAPE(of) != SHAPE_CUBE || form_carved(of)) && cell_face_mask(x + n[0], y + n[1], z + n[2], f ^ 1) != 0xFFFF)
                                visible = other != AIR; /* a shape or a carving that does not cover the whole face: it shows */
                            if (b == LEAVES && other == LEAVES) visible = 0;
                            if (y == 0 && f == 3) visible = 0;
                            if (!visible) continue;
                            if (pass == 0) opaque = face_out(opaque, cx, cz, fl * FLOOR, x, y, z, f, b);
                            else water = face_out(water, cx, cz, fl * FLOOR, x, y, z, f, b);
                        }
                    }
            if (merge_faces) {
                if (pass == 0) opaque = merged_out(opaque, cx, cz, fl * FLOOR);
                else water = merged_out(water, cx, cz, fl * FLOOR);
            }
            ch->floor_quads[pass][fl] = (pass ? water : opaque) - before;
        }
    for (int fl = 0; fl < FLOORS; fl++)
        if (fl >= mesh_floors || floor_air(col, fl)) memset(ch->floor_links[fl], 0x3F, 6); /* air sees through every face */
        else floor_links_at(col, cx, fl * FLOOR, cz, ch->floor_links[fl]);
    ch->quads = opaque;
    ch->water_quads = water;
    p_glBindBuffer(GL_ARRAY_BUFFER, ch->vbo);
    p_glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)scratch_quads * 4 * sizeof(Vertex), scratch, GL_STATIC_DRAW);
    ch->bytes = (size_t)scratch_quads * 4 * sizeof(Vertex);
    if (scratch_quads > max_quads) {
        /* Grow the shared index buffer (two triangles per quad). */
        int n = scratch_quads + 1024;
        uint32_t* idx = malloc((size_t)n * 6 * sizeof *idx);
        for (int q = 0; q < n; q++) {
            uint32_t b = (uint32_t)q * 4;
            uint32_t* p = idx + q * 6;
            p[0] = b; p[1] = b + 1; p[2] = b + 2; p[3] = b; p[4] = b + 2; p[5] = b + 3;
        }
        p_glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)n * 6 * sizeof *idx, idx, GL_STATIC_DRAW);
        free(idx);
        max_quads = n;
    }
    slot_for(this_dim, ci, cj)->dirty = 0;
    ch->meshed = 1;
}

/* Draws the floors of a chunk in [mask] (bit 0 the lowest), its opaque
 * quads or (pass 1) its water and glass: floors next to each other in one
 * draw call. Its vertex array is bound and its origin set. Returns the
 * quads drawn. */
static int draw_floors(const Chunk* ch, int pass, FloorMask mask) {
    int at = pass ? ch->quads : 0, drawn = 0;
    for (int fl = 0; fl < FLOORS;) {
        if (!(mask >> fl & 1)) {
            at += ch->floor_quads[pass][fl++];
            continue;
        }
        int count = 0;
        while (fl < FLOORS && mask >> fl & 1) count += ch->floor_quads[pass][fl++];
        if (count) p_glDrawElements(GL_TRIANGLES, count * 6, GL_UNSIGNED_INT, (void*)((size_t)at * 6 * sizeof(uint32_t)));
        at += count;
        drawn += count;
    }
    return drawn;
}

/* Which floors of which chunks the eye at ex, ey, ez can see into
 * (bit 0 the lowest floor of shown[i][j]): from the floor it is in, a walk
 * from floor to floor through the faces each floor links (Chunk.floor_links),
 * only ever away from the eye's floor along each axis (as a line of sight
 * goes: the choice does not depend on the order of the walk), and only
 * into floors within [far] and in the view's planes (a line of sight
 * stays in them). Above the place, a layer of air
 * links every column. A chunk not meshed yet hides nothing. */
static void floors_in_sight(float ex, float ey, float ez, const float planes[6][4], float far, FloorMask shown[MAX_CHUNKS][MAX_CHUNKS]) {
    enum { LAYERS = FLOORS + 1 }; /* the floors, and the air above the place */
    const int top = mesh_floors; /* the layer of air above this place */
    /* Of each floor, the faces it was come into by: one floor may be come
     * into by another face later and see out of others from there. */
    static uint8_t seen[MAX_CHUNKS][MAX_CHUNKS][LAYERS];
    static struct { uint16_t i, j; uint8_t fl, entry; } queue[MAX_CHUNKS * MAX_CHUNKS * LAYERS * 6 + 1];
    static const int opposite[6] = {1, 0, 3, 2, 5, 4};
    memset(seen, 0, sizeof seen);
    memset(shown, 0, sizeof(FloorMask) * MAX_CHUNKS * MAX_CHUNKS);
    int ci = (int)floorf(ex / CHUNK), cj = (int)floorf(ez / CHUNK), cf = (int)floorf(ey / FLOOR);
    const int i1 = window_i0 + window_side, j1 = window_j0 + window_side; /* only the window's chunks */
    ci = ci < window_i0 ? window_i0 : ci >= i1 ? i1 - 1 : ci;
    cj = cj < window_j0 ? window_j0 : cj >= j1 ? j1 - 1 : cj;
    cf = cf < 0 ? 0 : cf > top ? top : cf;
    int head = 0, tail = 0;
    seen[ci % MESH_WINDOW][cj % MESH_WINDOW][cf] = 0x3F;
    if (cf < top) shown[ci % MESH_WINDOW][cj % MESH_WINDOW] |= (FloorMask)1 << cf;
    queue[tail].i = (uint16_t)ci, queue[tail].j = (uint16_t)cj, queue[tail].fl = (uint8_t)cf;
    queue[tail++].entry = 6; /* 6: the eye's own floor, which looks out of every face */
    const float radius = CHUNK * 0.71f;
    while (head < tail) {
        int i = queue[head].i, j = queue[head].j, fl = queue[head].fl, entry = queue[head++].entry;
        const Chunk* ch = chunk_slot(i, j);
        int out = entry == 6 || fl == top || !chunk_meshed(ch, i, j) ? 0x3F : ch->floor_links[fl][entry];
        for (int f = 0; f < 6; f++) {
            if (!(out >> f & 1)) continue;
            int ni = i + face_normal[f][0], nf = fl + face_normal[f][1], nj = j + face_normal[f][2];
            if (abs(ni - ci) < abs(i - ci) || abs(nf - cf) < abs(fl - cf) || abs(nj - cj) < abs(j - cj)) continue; /* back toward the eye */
            if (ni < window_i0 || nj < window_j0 || ni >= i1 || nj >= j1 || nf < 0 || nf > top || seen[ni % MESH_WINDOW][nj % MESH_WINDOW][nf] >> opposite[f] & 1) continue;
            float dx = ni * CHUNK + CHUNK / 2.0f - ex, dz = nj * CHUNK + CHUNK / 2.0f - ez;
            if (sqrtf(dx * dx + dz * dz) - radius > far) continue;
            float lo[3] = {(float)(ni * CHUNK), (float)(nf * FLOOR), (float)(nj * CHUNK)}, hi[3] = {lo[0] + CHUNK, lo[1] + FLOOR, lo[2] + CHUNK};
            if (!box_in_view(planes, lo, hi)) continue;
            seen[ni % MESH_WINDOW][nj % MESH_WINDOW][nf] |= (uint8_t)(1 << opposite[f]);
            if (nf < top) shown[ni % MESH_WINDOW][nj % MESH_WINDOW] |= (FloorMask)1 << nf;
            queue[tail].i = (uint16_t)ni, queue[tail].j = (uint16_t)nj, queue[tail].fl = (uint8_t)nf;
            queue[tail++].entry = (uint8_t)opposite[f];
        }
    }
}

/* The bytes the meshes take, the shared index buffer with them. */
static size_t meshes_bytes(void) {
    size_t n = (size_t)max_quads * 6 * sizeof(uint32_t);
    for (int i = 0; i < MAX_CHUNKS; i++)
        for (int j = 0; j < MAX_CHUNKS; j++) n += chunks[i][j].bytes;
    return n;
}

/* Lets go of the meshes of the chunks farther than [reach] blocks from
 * x, z (a memory ceiling, memory.c): they are made again when the player
 * comes near. Returns the bytes let go of. */
static size_t meshes_forget_far(float x, float z, float reach) {
    size_t freed = 0;
    for (int i = 0; i < MAX_CHUNKS; i++)
        for (int j = 0; j < MAX_CHUNKS; j++) {
            Chunk* ch = &chunks[i][j];
            float cx = ch->ci * CHUNK + CHUNK / 2.0f - x, cz = ch->cj * CHUNK + CHUNK / 2.0f - z;
            if (!ch->meshed || sqrtf(cx * cx + cz * cz) - CHUNK * 0.71f <= reach) continue;
            p_glBindBuffer(GL_ARRAY_BUFFER, ch->vbo);
            p_glBufferData(GL_ARRAY_BUFFER, 0, NULL, GL_STATIC_DRAW);
            freed += ch->bytes;
            ch->bytes = 0;
            ch->meshed = 0;
            ch->quads = ch->water_quads = ch->fire_count = 0;
            memset(ch->floor_quads, 0, sizeof ch->floor_quads);
        }
    return freed;
}

/* The meshes are another place's: none of this one's chunks is meshed yet. */
static void meshes_forget(void) {
    for (int i = 0; i < MAX_CHUNKS; i++)
        for (int j = 0; j < MAX_CHUNKS; j++) {
            chunks[i][j].meshed = 0;
            chunks[i][j].quads = chunks[i][j].water_quads = chunks[i][j].fire_count = 0;
            memset(chunks[i][j].floor_quads, 0, sizeof chunks[i][j].floor_quads);
        }
}

/* Meshes what needs it among the chunks within [reach] blocks of x, z, and
 * nothing further: a chunk the player has not come near has no mesh, and
 * (in the world) its column is not even made until this reads it. Near
 * ones whose blocks changed are meshed now; those where only lamp light
 * moved wait their turn, two a frame. Those never meshed (just come within
 * reach, or all of a place new on the screen) are meshed the nearest
 * first: at once the ones within MESH_UNDER_FOOT blocks of x, z, so there
 * is always ground under the player; then two a frame, and more while the
 * frame's meshing has taken less than MESH_BUDGET_MS, so coming into a
 * place (back from the other side: about 120 chunks) is spread over
 * frames instead of stopping one. With [all], none waits (the first frame,
 * behind the loading). Returns how many were meshed. */
#define MESH_UNDER_FOOT 6.0f
#define MESH_BUDGET_MS 4.0
#define MESH_WAITING 32 /* the nearest never-meshed ones looked at in a frame */
static int mesh_near(float x, float z, float reach, int all) {
    const float radius = CHUNK * 0.71f;
    int light_only = 2, done = 0, waiting = 0;
    int wait_at[MESH_WAITING];
    float wait_d[MESH_WAITING];
    double start = now_ms();
    mesh_window(x, z);
    FOR_WINDOW(i, j) {
            Chunk* ch = chunk_slot(i, j);
            int mine = chunk_meshed(ch, i, j);
            if (mine && !slot_seen(this_dim, i, j)->dirty) continue;
            float cx = i * CHUNK + CHUNK / 2.0f - x, cz = j * CHUNK + CHUNK / 2.0f - z;
            float d = sqrtf(cx * cx + cz * cz);
            if (d - radius > reach || !client_chunk_ready(i, j)) continue; /* a client's: not until its neighbours came */
            if (!mine && !all) {
                /* how near its edge is: under the player's feet, or nearly */
                float ex = fmaxf(0, fmaxf(i * CHUNK - x, x - (i + 1) * CHUNK)), ez = fmaxf(0, fmaxf(j * CHUNK - z, z - (j + 1) * CHUNK));
                if (ex * ex + ez * ez >= MESH_UNDER_FOOT * MESH_UNDER_FOOT) {
                    int k = waiting < MESH_WAITING ? waiting++ : MESH_WAITING - 1;
                    if (k == MESH_WAITING - 1 && waiting == MESH_WAITING && d >= wait_d[k]) continue; /* farther than all kept */
                    while (k > 0 && wait_d[k - 1] > d) { wait_at[k] = wait_at[k - 1]; wait_d[k] = wait_d[k - 1]; k--; }
                    wait_at[k] = i << 16 | j;
                    wait_d[k] = d;
                    continue;
                }
            } else if (mine && slot_seen(this_dim, i, j)->dirty == 1 && light_only-- <= 0) continue;
            p_glBindVertexArray(ch->vao);
            mesh_chunk(i, j);
            done++;
        }
    for (int k = 0; k < waiting; k++) {
        if (k >= 2 && now_ms() - start >= MESH_BUDGET_MS) break; /* the rest wait for the next frames */
        p_glBindVertexArray(chunk_slot(wait_at[k] >> 16, wait_at[k] & 0xFFFF)->vao);
        mesh_chunk(wait_at[k] >> 16, wait_at[k] & 0xFFFF);
        done++;
    }
    return done;
}
