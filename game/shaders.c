/* Wardlight: the shader programs.
 * Drawing and sound only (see blocks.c): the rules do not need it. */

/* ---- Shaders ---------------------------------------------------------- */

static const char* world_vs =
    "#version 330 core\n"
    "layout(location = 0) in vec4 pos_face;\n"
    "layout(location = 1) in vec4 uv_layer_ao_light;\n"
    "uniform mat4 view_proj;\n"
    "uniform vec3 chunk_origin;\n"
    "uniform vec3 eye;\n"
    "uniform float glow_layer;\n"
    "uniform float glow_layer2;\n"
    "uniform float glow_layer3;\n"
    "uniform vec3 ambient;\n" /* sunlight or moonlight, from the time of day */
    "out vec3 uvl;\n"
    "out vec3 light;\n"
    "out vec3 seen;\n"
    "out float glowing;\n" /* 1 on a face that gives light (a lamp, a lit beacon) */
    /* Faces 0-5 as a cube's; 6, a slope facing up; 7, one facing down. */
    "const float face_light[8] = float[](0.80, 0.80, 1.00, 0.50, 0.65, 0.65, 0.90, 0.58);\n"
    "void main() {\n"
    "    float f = pos_face.w;\n" /* the face, and bits 3-5: an eighth more along x, y, z (carved blocks) */
    "    vec3 fine = vec3(mod(floor(f / 8.0), 2.0), mod(floor(f / 16.0), 2.0), mod(floor(f / 32.0), 2.0));\n"
    "    float ao_byte = uv_layer_ao_light.z;\n" /* bits 0-1 the shadow, 2 in a cave, 3-5 the height's band of 64 blocks (mesh.c, vertex_up) */
    "    vec3 at = vec3(pos_face.x, pos_face.y + 256.0 * floor(ao_byte / 8.0), pos_face.z);\n"
    "    vec3 finer = f >= 64.0 ? vec3(mod(uv_layer_ao_light.x, 2.0), mod(floor(uv_layer_ao_light.x / 2.0), 2.0), mod(floor(uv_layer_ao_light.x / 4.0), 2.0)) : vec3(0.0);\n" /* a carving of 16: a sixteenth more (mesh.c, carved_emit_fine) */
    "    at += 0.5 * fine + 0.25 * finer;\n"
    "    vec3 world = chunk_origin + at * 0.25;\n" /* in quarters of a block */
    "    gl_Position = view_proj * vec4(world, 1.0);\n"
    "    float corner = uv_layer_ao_light.x;\n"
    "    uvl = vec3(mod(corner, 16.0) * 0.125, floor(corner / 16.0) * 0.125, uv_layer_ao_light.y);\n" /* in eighths */
    "    if (f >= 64.0) {\n" /* a rectangle of faces (mesh.c, merged_out): the texture once a block, from where it is */
    "        vec3 p = at * 0.25;\n"
    "        int k = int(mod(f, 8.0));\n"
    "        uvl.xy = k == 0 ? vec2(-p.z, -p.y) : k == 1 ? vec2(p.z, -p.y) : k == 2 ? p.xz : k == 3 ? vec2(p.x, -p.z) : k == 4 ? vec2(p.x, -p.y) : vec2(-p.x, -p.y);\n"
    "    }\n"
    "    float ao = mod(ao_byte, 4.0);\n" /* the corners' shadow, 0-3; 4 more: in a cave, ground over it (mesh.c) */
    "    float shade = face_light[int(mod(f, 8.0))] * (0.55 + 0.15 * ao);\n"
    "    vec3 lamp = pow(uv_layer_ao_light.w / 12.0, 1.6) * 1.15 * (0.7 + 0.1 * ao) * vec3(1.0, 0.82, 0.56);\n"
    "    bool glow = abs(uv_layer_ao_light.y - glow_layer) < 0.5 || abs(uv_layer_ao_light.y - glow_layer2) < 0.5 || abs(uv_layer_ao_light.y - glow_layer3) < 0.5;\n"
    /* in a cave the sky does not reach: dark, but not black (a wall from a floor can be told), lamps and fires light it */
    "    vec3 sky = mod(ao_byte, 8.0) > 3.5 ? min(ambient, vec3(0.3, 0.3, 0.34)) : ambient;\n"
    "    light = glow ? vec3(1.2) : max(shade * sky, lamp);\n"
    "    glowing = glow ? 1.0 : 0.0;\n"
    "    seen = world - eye;\n"
    "}\n";

static const char* world_fs =
    "#version 330 core\n"
    "uniform sampler2DArray tex;\n"
    "uniform vec3 fog_color;\n"
    "uniform float fog_end;\n"
    "uniform float alpha_scale;\n" /* 1, but for the saw's preview */
    "uniform float glow_through;\n" /* how much less the fog takes of what gives light: 0, but in a laboratory */
    "in vec3 uvl;\n"
    "in vec3 light;\n"
    /* From the eye to the point seen: the fog's distance taken here, not
     * between the corners, so a long rectangle of faces (mesh.c,
     * merged_out) fogs as its faces would one by one. */
    "in vec3 seen;\n"
    "in float glowing;\n"
    "out vec4 color;\n"
    /* The build mode (build.c): what is outside the zone is not drawn, cut
     * at its edge. Its own program, so that the others keep their early
     * depth test (a discard can cost it on a phone's GPU). */
    "#ifdef ZONE\n"
    "uniform vec3 eye;\n"
    "uniform vec4 zone;\n" /* round: middle x, z and radius; box: x0, z0, x1, z1 */
    "uniform int zone_round;\n"
    "uniform vec3 body;\n" /* the player's body, middle: what stands between the camera and it is not drawn */
    "#endif\n"
    "void main() {\n"
    "#ifdef ZONE\n"
    "    vec2 at = (eye + seen).xz;\n"
    "    if (zone_round == 1 ? distance(at, zone.xy) > zone.z : (any(lessThan(at, zone.xy)) || any(greaterThan(at, zone.zw)))) discard;\n"
    "    vec3 to = body - eye;\n"
    "    float far2 = dot(to, to), along = dot(seen, to);\n" /* along the line to the body, times its length squared */
    "    if (far2 > 4.0 && along > 0.0 && along < far2 - 1.5 * sqrt(far2)) {\n" /* between, short of the body by a block and a half */
    "        vec3 off = seen - to * (along / far2);\n"
    "        if (dot(off, off) < 2.25) discard;\n" /* a tunnel 1.5 blocks wide round the line */
    "    }\n"
    "#endif\n"
    "    vec4 t = texture(tex, uvl);\n"
    "    float dist = length(seen);\n"
    "    float fog = clamp((dist - fog_end * 0.6) / (fog_end * 0.4), 0.0, 1.0) * (1.0 - glow_through * glowing);\n"
    "    color = vec4(mix(t.rgb * light, fog_color, fog), t.a * alpha_scale);\n"
    "}\n";

/* The build mode's wall (build.c): where the zone ends, a blue sheet,
 * brightest at the ground and fading upward, with faint lines a block
 * apart so its distance reads. In world coordinates; a: along the wall in
 * blocks, height in blocks. */
static const char* wall_vs =
    "#version 330 core\n"
    "layout(location = 0) in vec4 pos_along;\n"
    "uniform mat4 view_proj;\n"
    "out vec2 at;\n"
    "void main() {\n"
    "    at = vec2(pos_along.w, pos_along.y);\n"
    "    gl_Position = view_proj * vec4(pos_along.xyz, 1.0);\n"
    "}\n";

static const char* wall_fs =
    "#version 330 core\n"
    "uniform float ground;\n" /* the height the wall is brightest at */
    "in vec2 at;\n"
    "out vec4 color;\n"
    "void main() {\n"
    "    vec2 cell = abs(fract(at) - 0.5);\n"
    "    vec2 w = fwidth(at);\n" /* how much of the wall a point of the screen covers: far off, the lines would shimmer */
    "    float line = step(0.46, max(cell.x, cell.y)) * (1.0 - clamp(max(w.x, w.y) * 4.0 - 0.4, 0.0, 1.0));\n"
    "    float fade = clamp(1.0 - abs(at.y - ground) / 24.0, 0.0, 1.0);\n"
    "    color = vec4(mix(vec3(0.16, 0.38, 1.0), vec3(0.55, 0.78, 1.0), line), (0.28 + 0.4 * line) * (0.3 + 0.7 * fade));\n"
    "}\n";

/* The build mode's ghosts, box and handles (build_draw.c): see-through, each
 * face with its edges drawn as lines (thinner far off, so they do not
 * shimmer); kinds as GHOST_*. */
static const char* ghost_vs =
    "#version 330 core\n"
    "layout(location = 0) in vec3 pos;\n"
    "layout(location = 1) in vec3 uv_kind;\n"
    "uniform mat4 view_proj;\n"
    "uniform vec3 shift;\n" /* where the copy's ghost is put; 0 for the rest */
    "out vec2 at;\n"
    "flat out int kind;\n"
    "void main() {\n"
    "    gl_Position = view_proj * vec4(pos + shift, 1.0);\n"
    "    at = uv_kind.xy;\n"
    "    kind = int(uv_kind.z + 0.5);\n"
    "}\n";

static const char* ghost_fs =
    "#version 330 core\n"
    "uniform float pulse;\n" /* 0 to 1 and back, about once a second: the handle in use breathes */
    "in vec2 at;\n"
    "flat in int kind;\n"
    "out vec4 color;\n"
    "void main() {\n"
    "    vec2 w = fwidth(at);\n"
    "    vec2 edge = min(at, 1.0 - at) / max(w, vec2(1e-4));\n" /* how many pixels from the face's edge */
    "    float line = 1.0 - clamp(min(edge.x, edge.y) - 1.0, 0.0, 1.0);\n" /* a line about two pixels wide */
    "    vec3 c; float fill, lines;\n"
    "    if (kind == 0) { c = vec3(0.56, 0.48, 1.0); fill = 0.30; lines = 0.85; }\n" /* the draft: blue-violet */
    "    else if (kind == 1) { c = vec3(0.50, 0.78, 1.0); fill = 0.34; lines = 0.9; }\n" /* the copy, pasting */
    "    else if (kind == 2) { c = vec3(0.72, 0.84, 1.0); fill = 0.07; lines = 0.95; }\n" /* a box */
    "    else if (kind == 3) { c = vec3(0.62, 0.70, 1.0); fill = 0.55; lines = 1.0; }\n" /* a handle */
    "    else if (kind == 4) { c = mix(vec3(0.85, 0.9, 1.0), vec3(1.0), pulse); fill = 0.7 + 0.2 * pulse; lines = 1.0; }\n" /* the handle in use */
    "    else if (kind == 5) { c = vec3(1.0); fill = 0.10; lines = 0.8; }\n" /* where the finger points */
    "    else if (kind == 6) { c = vec3(0.56, 0.48, 1.0); fill = 0.16; lines = 0.5; }\n" /* a plan put in the world, out of the mode */
    "    else { c = vec3(0.06, 0.05, 0.04); fill = 0.0; lines = 0.85; }\n" /* a loose block's seam */
    "    color = vec4(mix(c * 0.8, c, line), mix(fill, lines, line));\n"
    "}\n";

/* A beacon's turning beam (beacon_draw.c): bright at the lamp, fading out
 * along it and to its sides, added to the picture. */
static const char* beam_vs =
    "#version 330 core\n"
    "layout(location = 0) in vec3 pos;\n"
    "layout(location = 1) in vec2 along_across;\n"
    "uniform mat4 view_proj;\n"
    "out vec2 at;\n"
    "void main() {\n"
    "    gl_Position = view_proj * vec4(pos, 1.0);\n"
    "    at = along_across;\n"
    "}\n";

static const char* beam_fs =
    "#version 330 core\n"
    "uniform float strength;\n" /* how dark the night is, 0 to 1 */
    "in vec2 at;\n"
    "out vec4 color;\n"
    "void main() {\n"
    "    float along = 1.0 - at.x, across = 1.0 - at.y * at.y;\n"
    "    float a = strength * 0.6 * pow(along, 1.5) * across * across;\n"
    "    color = vec4(vec3(1.0, 0.86, 0.6) * a, 1.0);\n" /* added (GL_ONE, GL_ONE) */
    "}\n";

/* Pieces made by steps (piece_draw.c): the picture of their matter by u
 * and v, lit by the sun along their normal and by the lamps where they are,
 * fogged as the world is. */
static const char* piece_vs =
    "#version 330 core\n"
    "layout(location = 0) in vec3 pos;\n"
    "layout(location = 1) in vec3 normal;\n"
    "layout(location = 2) in vec4 uv_layer_light;\n"
    "uniform mat4 view_proj;\n"
    "uniform vec3 eye;\n"
    "uniform vec3 ambient;\n"
    "out vec3 uvl;\n"
    "out vec3 light;\n"
    "out vec3 seen;\n"
    "void main() {\n"
    "    gl_Position = view_proj * vec4(pos, 1.0);\n"
    "    uvl = uv_layer_light.xyz;\n"
    "    float shade = 0.5 + 0.5 * max(dot(normal, normalize(vec3(0.4, 0.8, 0.3))), 0.0);\n"
    "    vec3 lamp = pow(uv_layer_light.w / 12.0, 1.6) * 1.15 * vec3(1.0, 0.82, 0.56);\n"
    "    light = max(shade * ambient, lamp);\n"
    "    seen = pos - eye;\n"
    "}\n";

static const char* piece_fs =
    "#version 330 core\n"
    "uniform sampler2DArray tex;\n"
    "uniform vec3 fog_color;\n"
    "uniform float fog_end;\n"
    "in vec3 uvl;\n"
    "in vec3 light;\n"
    "in vec3 seen;\n"
    "out vec4 color;\n"
    "void main() {\n"
    "    vec4 t = texture(tex, uvl);\n"
    "    float fog = clamp((length(seen) - fog_end * 0.6) / (fog_end * 0.4), 0.0, 1.0);\n"
    "    color = vec4(mix(t.rgb * light, fog_color, fog), 1.0);\n"
    "}\n";

/* The land's edges (land_draw.c): a low band round the player's height,
 * green where they may build, amber where they may not, with a post at
 * every block; it fades with the distance from the player and toward its
 * top and foot, so only the edge near them shows. */
static const char* land_band_vs =
    "#version 330 core\n"
    "layout(location = 0) in vec4 pos_along;\n" /* x, the band's height (0 to 1), z, along */
    "layout(location = 1) in float may;\n"
    "uniform mat4 view_proj;\n"
    "uniform vec2 foot;\n" /* the band's foot and its height, in blocks */
    "out vec3 at;\n"     /* along, height in the band, may */
    "out vec2 ground;\n"
    "void main() {\n"
    "    at = vec3(pos_along.w, pos_along.y, may);\n"
    "    ground = pos_along.xz;\n"
    "    gl_Position = view_proj * vec4(pos_along.x, foot.x + pos_along.y * foot.y, pos_along.z, 1.0);\n"
    "}\n";

static const char* land_band_fs =
    "#version 330 core\n"
    "uniform vec3 near;\n" /* the player's x, z, and how much the band shows (0 to 1) */
    "in vec3 at;\n"
    "in vec2 ground;\n"
    "out vec4 color;\n"
    "void main() {\n"
    "    float w = fwidth(at.x);\n"
    "    float post = step(0.9, fract(at.x)) * (1.0 - clamp(w * 4.0 - 0.4, 0.0, 1.0)) * (1.0 - at.y);\n"
    "    float close = 1.0 - smoothstep(8.0, 24.0, distance(ground, near.xy));\n"
    "    float tall = smoothstep(0.0, 0.12, at.y) * (1.0 - at.y) * (1.0 - at.y);\n" /* strongest at the foot, gone at the top */
    "    vec3 tint = mix(vec3(1.0, 0.58, 0.22), vec3(0.55, 0.95, 0.62), at.z);\n"
    "    color = vec4(tint, (0.5 * tall + 0.18 * post) * close * near.z);\n"
    "}\n";

/* Crosshair: two thin rectangles in the middle of the screen. */
static const char* hud_vs =
    "#version 330 core\n"
    "uniform vec2 pixel;\n"
    "const vec2 quad[6] = vec2[](vec2(-1,-1), vec2(1,-1), vec2(1,1), vec2(-1,-1), vec2(1,1), vec2(-1,1));\n"
    "void main() {\n"
    "    vec2 q = quad[gl_VertexID % 6];\n"
    "    vec2 size = gl_VertexID < 6 ? vec2(10.0, 1.5) : vec2(1.5, 10.0);\n"
    "    gl_Position = vec4(q * size * pixel, 0.0, 1.0);\n"
    "}\n";

static const char* hud_fs =
    "#version 330 core\n"
    "out vec4 color;\n"
    "void main() { color = vec4(1.0, 1.0, 1.0, 0.85); }\n";

/* Sun and moon: two discs far away, drawn behind everything right after the
 * sky is cleared (no depth), in one draw call. A direction with w = 0 is not
 * moved by the camera's position, only turned with it. */
static const char* sky_vs =
    "#version 330 core\n"
    "uniform mat4 view_proj;\n"
    "uniform vec3 sun_dir;\n"
    "uniform float aspect;\n"
    "const vec2 quad[6] = vec2[](vec2(-1,-1), vec2(1,-1), vec2(1,1), vec2(-1,-1), vec2(1,1), vec2(-1,1));\n"
    "out vec2 q;\n"
    "flat out int body;\n"
    "void main() {\n"
    "    body = gl_VertexID / 6;\n"
    "    q = quad[gl_VertexID % 6];\n"
    "    vec4 c = view_proj * vec4(body == 0 ? sun_dir : -sun_dir, 0.0);\n"
    "    float size = body == 0 ? 0.11 : 0.075;\n"
    "    gl_Position = c.w > 0.01 ? vec4(c.xy / c.w + q * size * vec2(1.0 / aspect, 1.0), 0.0, 1.0) : vec4(2.0, 2.0, 0.0, 1.0);\n"
    "}\n";

static const char* sky_fs =
    "#version 330 core\n"
    "uniform vec4 sun_color;\n"
    "uniform vec4 moon_color;\n"
    "in vec2 q;\n"
    "flat in int body;\n"
    "out vec4 color;\n"
    "void main() {\n"
    "    float r = length(q);\n"
    "    if (body == 0) {\n" /* a bright core in a soft glow */
    "        float a = smoothstep(1.0, 0.45, r) * 0.55 + smoothstep(0.5, 0.42, r) * 0.45;\n"
    "        color = vec4(sun_color.rgb, sun_color.a * a);\n"
    "    } else {\n" /* a pale disc with two darker patches */
    "        float spots = smoothstep(0.32, 0.22, length(q - vec2(0.25, 0.2))) + smoothstep(0.22, 0.14, length(q + vec2(0.3, 0.1)));\n"
    "        color = vec4(moon_color.rgb * (1.0 - 0.18 * spots), moon_color.a * smoothstep(0.62, 0.56, r));\n"
    "    }\n"
    "}\n";

/* The finest graphics (GRAPHICS_FINE): what the air between the eye and
 * the world holds, drawn apart from the world (air.c). Before the world, a
 * pass at a quarter of the width and of the height works out, for each
 * pixel's line of sight as far as the last frame's depth says, the mist and
 * the light it catches; after the world, a pass lays that over it, scaled
 * up. Both draw one triangle pair over the screen; ray is the line of
 * sight, with one unit straight ahead. */
static const char* fine_vs =
    "#version 330 core\n"
    "uniform vec3 cam_right, cam_up, cam_ahead;\n"
    "uniform vec2 cam_tan;\n" /* half the view's width and height at a distance of one */
    "const vec2 quad[6] = vec2[](vec2(-1,-1), vec2(1,-1), vec2(1,1), vec2(-1,-1), vec2(1,1), vec2(-1,1));\n"
    "out vec2 uv;\n"
    "out vec3 ray;\n"
    "void main() {\n"
    "    vec2 q = quad[gl_VertexID];\n"
    "    uv = q * 0.5 + 0.5;\n"
    "    ray = cam_ahead + q.x * cam_tan.x * cam_right + q.y * cam_tan.y * cam_up;\n"
    "    gl_Position = vec4(q, 0.0, 1.0);\n"
    "}\n";

/* The air's pass: rgb, the light the air adds; a, how much of what is
 * behind it still shows through.
 *
 * The mist with a body: along each line of sight, as far as what is seen
 * (or the fog's end), four steps, each one a little further along from one
 * pixel to the next and from one frame to the next, through a density that
 * is thin everywhere, thicker at night, thick where the rules have mist
 * (the map: how much mist, and the ground's height, round the eye), lying
 * low over the ground, and stirred by a noise drifting slowly through the
 * world (one small picture that repeats, leaning with the height, so that
 * one look gives wisps that rise and fall). What a step holds back is the
 * fog's colour, as the sky lights it.
 *
 * The lights in it (lamps, campfires, lit beacons, the rifts, the Light):
 * each one's light along the line is one sum in closed form, no steps: the
 * integral, from the eye to what is seen, of s2 / (s2 + the distance to
 * the light squared), made to end at the light's reach, so that a line
 * passing farther away skips it outright. It is stronger the denser the air
 * the line goes through, and dimmed by the mist between the eye and it.
 *
 * What was worked out for the last frame is looked up where the same point
 * of the world was on the screen then, and mixed in: a few steps a frame
 * become many over a few frames. */
#define FINE_LIGHTS 12
static const char* air_fs =
    "#version 330 core\n"
    "precision highp sampler2D;\n"
    "uniform sampler2D depth_tex, history, ground, noise;\n"
    "uniform vec2 depth_scale;\n" /* the part of the depth picture the world was drawn in */
    "uniform vec2 near_far;\n"
    "uniform vec3 eye;\n"
    "uniform float range;\n" /* the farthest the air is looked through (the fog's end) */
    "uniform vec4 lights[12];\n" /* where, and how bright */
    "uniform vec4 light_tint[12];\n" /* its colour, and how far its light reaches in the air */
    "uniform int light_count;\n"
    "uniform float haze;\n" /* how strongly the lights glow in it */
    "uniform vec3 fog_tint;\n" /* the colour of the air lit by the sky */
    "uniform vec4 fog;\n" /* the thinnest air's density, how much more in the mist, how high it lies, the map's side */
    "uniform vec2 map_origin;\n" /* the map's corner, in blocks */
    "uniform float ground_top;\n" /* the place's height, in blocks: what the map's ground is a part of */
    "uniform float time, frame;\n" /* seconds, for the drift; frames, for the steps' offset */
    "uniform mat4 prev_view_proj;\n" /* the last frame's camera */
    "uniform vec2 history_scale;\n" /* the part of the last air's picture drawn in */
    "uniform float history_mix;\n" /* how much of the last frame's air is kept (0: none) */
    "in vec2 uv;\n"
    "in vec3 ray;\n"
    "out vec4 color;\n"
    "float density(vec3 p) {\n"
    "    vec2 m = texture(ground, (p.xz - map_origin) / fog.w).rg;\n" /* the mist there, the ground's height over the place's */
    "    float over = max(p.y - m.g * ground_top, 0.0);\n"
    "    float n = texture(noise, p.xz * 0.055 + p.y * vec2(0.03, -0.024) + vec2(0.018, 0.011) * time).r;\n"
    /* banks of it with clearer air between (the contrast), thick by the ground and thinning with the height */
    "    float banks = smoothstep(0.38, 0.72, n);\n"
    "    float low = exp(-over / fog.z) * (1.0 + 2.5 * exp(-over * 0.7));\n"
    "    return (fog.x + fog.y * m.r) * low * (0.15 + 2.2 * banks) * step(m.g * ground_top - 1.5, p.y);\n" /* none under the ground: caves hold no mist */
    "}\n"
    "void main() {\n"
    "    float z = texture(depth_tex, uv * depth_scale).r * 2.0 - 1.0;\n"
    "    float ahead = 2.0 * near_far.x * near_far.y / (near_far.y + near_far.x - z * (near_far.y - near_far.x));\n"
    "    float per = length(ray);\n"
    "    vec3 dir = ray / per;\n"
    "    float len = min(ahead * per, range);\n"
    "    float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))) + frame * 0.618034);\n"
    "    float step_len = len / 4.0, tau = 0.0;\n"
    "    vec3 lit = vec3(0.0);\n"
    "    for (int k = 0; k < 4 && fog.x + fog.y > 0.0; k++) {\n"
    "        float before = exp(-tau);\n"
    "        tau += density(eye + dir * ((float(k) + jitter) * step_len)) * step_len;\n"
    "        lit += fog_tint * (before - exp(-tau));\n"
    "    }\n"
    "    float mean = tau / max(len, 0.001);\n" /* how dense the air along the line is */
    "    vec3 glow = vec3(0.0);\n"
    "    for (int i = 0; i < 12; i++) {\n"
    "        if (i >= light_count) break;\n"
    "        vec3 l = lights[i].xyz - eye;\n"
    "        float a = dot(l, dir), reach = light_tint[i].w;\n"
    "        vec3 off = l - dir * a;\n"
    "        float h2 = dot(off, off);\n"
    "        if (h2 >= reach * reach || a < -reach || a > len + reach) continue;\n" /* the line of sight passes nowhere near it */
    "        float c = sqrt(1.2 + h2), edge = 1.0 - h2 / (reach * reach);\n"
    "        float through = (atan((len - a) / c) + atan(a / c)) / c;\n"
    "        glow += light_tint[i].rgb * (lights[i].w * through * edge * edge * exp(-mean * clamp(a, 0.0, len)));\n"
    "    }\n"
    "    vec3 rgb = lit + glow * haze * 0.3 * (0.6 + min(mean * 25.0, 1.4));\n"
    "    float through_all = exp(-tau);\n"
    "    if (history_mix > 0.0) {\n" /* the same point of the world in the last frame's air */
    "        vec4 was = prev_view_proj * vec4(eye + dir * min(len, 32.0), 1.0);\n"
    "        vec2 at = was.xy / max(was.w, 0.001) * 0.5 + 0.5;\n"
    "        if (was.w > 0.1 && at.x > 0.0 && at.y > 0.0 && at.x < 1.0 && at.y < 1.0) {\n"
    "            vec4 h = texture(history, at * history_scale);\n"
    "            rgb = mix(rgb, h.rgb, history_mix);\n"
    "            through_all = mix(through_all, h.a, history_mix);\n"
    "        }\n"
    "    }\n"
    "    float dither = (fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.00583715, 0.06711056)))) - 0.5) / 255.0;\n"
    "    color = vec4(min(rgb, vec3(1.0)) + dither, through_all);\n"
    "}\n";

/* The last pass: the air over the world as drawn, blended onto it (the
 * world's colour times a, and rgb added), scaled up from its quarter. */
static const char* air_lay_fs =
    "#version 330 core\n"
    "uniform sampler2D air;\n"
    "uniform vec2 air_scale;\n" /* the part of the air's picture that was drawn in */
    "in vec2 uv;\n"
    "in vec3 ray;\n"
    "out vec4 color;\n"
    "void main() { color = texture(air, uv * air_scale); }\n";

/* The shaders are written for OpenGL 3.3 core; OpenGL ES 3.0 takes the same
 * code with its own first line and default precisions. */
/* With [defines] (lines of #define, or "") after the first line: one
 * program's variants from the same code. */
static GLuint compile_with(GLenum type, const char* source, const char* defines) {
    GLuint shader = p_glCreateShader(type);
    static const char desktop[] = "#version 330 core\n";
    static const char es[] = "#version 300 es\nprecision highp float;\nprecision highp int;\n"
                             "precision mediump sampler2DArray;\n";
    if (strncmp(source, desktop, sizeof desktop - 1) == 0) {
        const char* parts[3] = {gl_es ? es : desktop, defines, source + sizeof desktop - 1};
        p_glShaderSource(shader, 3, parts, NULL);
    } else {
        p_glShaderSource(shader, 1, &source, NULL);
    }
    p_glCompileShader(shader);
    GLint ok = 0;
    p_glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        p_glGetShaderInfoLog(shader, sizeof log, NULL, log);
        printf("blocks: shader error: %s\n", log);
    }
    return shader;
}

static GLuint link_program_with(const char* vs, const char* fs, const char* vs_defines, const char* fs_defines) {
    GLuint program = p_glCreateProgram();
    p_glAttachShader(program, compile_with(GL_VERTEX_SHADER, vs, vs_defines));
    p_glAttachShader(program, compile_with(GL_FRAGMENT_SHADER, fs, fs_defines));
    p_glLinkProgram(program);
    GLint ok = 0;
    p_glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) {
        printf("blocks: link failed\n");
        exit(1);
    }
    return program;
}

static GLuint link_program(const char* vs, const char* fs) { return link_program_with(vs, fs, "", ""); }
