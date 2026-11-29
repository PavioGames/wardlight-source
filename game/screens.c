/* Wardlight: the game's own screens, for where no app draws them (the
 * PC version, BlocksPlatform.game_screens): the hotbar, the meters, the
 * notices, the inventory with the recipes, the menu, the settings and the
 * notes. They follow the Android app's screens (app/src/main/kotlin/.../ui)
 * and use its words and tables through generated.h.
 *
 * Included by blocks.c (it reads the game's state directly). Drawn in one
 * draw call per frame: coloured rectangles and letters, into the frame
 * before it is shown. The letters are Noto Sans (SIL Open Font License,
 * assets/fonts), drawn into a texture by stb_truetype when the game starts
 * at the size the screen needs; the public domain 8x8 font
 * (third_party/font8x8) with the letters font_extra.h adds to it stays for
 * when that cannot be done. Everything is measured in UI pixels (ui_s
 * frame pixels each), from the screen's density (ui_scale). */
#include "generated.h"
#include "third_party/font8x8/font8x8_basic.h"
#include "third_party/font8x8/font8x8_ext_latin.h"
#include "font_extra.h" /* Latin Extended-A and Cyrillic, made by tools/gen_font.py */
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#include "third_party/stb_truetype.h" /* Sean Barrett, public domain or MIT */
#pragma GCC diagnostic pop
#include "font_ttf.h" /* the font's bytes, written by tools/gen_ttf.py */

/* ---- Drawing ---- */

typedef struct {
    float x, y, u, v; /* pixels from the top left; u < 0: plain colour */
    uint8_t r, g, b, a;
} UiVertex;

#define UI_MAX_QUADS 8000
static UiVertex ui_verts[UI_MAX_QUADS * 6];
static int ui_quads;
static GLuint ui_program, ui_vao, ui_vbo, ui_font;
static GLint uu_screen;
static int ui_w, ui_h;
static float ui_s; /* the size of one UI pixel, in pixels of the frame (ui_scale) */

static const char* ui_vs =
    "#version 330 core\n"
    "layout(location = 0) in vec2 pos;\n"
    "layout(location = 1) in vec2 uv;\n"
    "layout(location = 2) in vec4 color;\n"
    "uniform vec2 screen;\n"
    "out vec2 v_uv;\n"
    "out vec4 v_color;\n"
    "void main() {\n"
    "    v_uv = uv;\n"
    "    v_color = color;\n"
    "    gl_Position = vec4(pos.x / screen.x * 2.0 - 1.0, 1.0 - pos.y / screen.y * 2.0, 0.0, 1.0);\n"
    "}\n";

static const char* ui_fs =
    "#version 330 core\n"
    "uniform sampler2D font;\n"
    "in vec2 v_uv;\n"
    "in vec4 v_color;\n"
    "out vec4 frag;\n"
    "void main() {\n" /* the texture holds letters and icons, colours multiplied by their alpha */
    "    vec4 t = v_uv.x < 0.0 ? vec4(1.0) : texture(font, v_uv);\n"
    "    frag = vec4(v_color.rgb * v_color.a, v_color.a) * t;\n"
    "}\n";

#define FONT_COLS 16
#define FONT_BASE 224 /* 128 basic + 96 Latin-1 glyphs, then font_extra.h */
#define FONT_ROWS ((FONT_BASE + FONT_EXTRA + FONT_COLS - 1) / FONT_COLS)

/* The screens' one texture: the letters at the top, the things' icons
 * below them (ICON_PX a side, in cells with room around against the
 * smaller levels running into each other), colours multiplied by alpha. */
#define ICON_PX 96
#define ICON_CELL (ICON_PX + 8)
#define ICON_COLS 9
#define ICON_ROWS ((UI_THINGS + ICON_COLS - 1) / ICON_COLS)
#define ATLAS_W (ICON_COLS * ICON_CELL > 1024 ? ICON_COLS * ICON_CELL : 1024)
static int atlas_w = 1, atlas_h = 1, icons_y = -1; /* icons_y: where the icons start (-1: none) */
static uint8_t* icon_rgba; /* the icons, filled once (ui_icons_fill) */

/* Fills one outline of an icon (points as shares of its side) over [rgba],
 * in [argb]: four lines a pixel, each crossing measured to the pixel's
 * part it covers. */
static void icon_fill(float* rgba, const float* pts, int n, uint32_t argb) {
    static float cover[ICON_PX * ICON_PX];
    static float cross[256];
    static int dir[256];
    float lo = 1e9f, hi = -1e9f;
    for (int i = 0; i < n; i++) lo = fminf(lo, pts[i * 2 + 1] * ICON_PX), hi = fmaxf(hi, pts[i * 2 + 1] * ICON_PX);
    int y0 = (int)fmaxf(0, floorf(lo)), y1 = (int)fminf(ICON_PX - 1, ceilf(hi));
    if (n < 3 || y1 < y0) return;
    memset(cover + y0 * ICON_PX, 0, sizeof(float) * (size_t)(y1 - y0 + 1) * ICON_PX);
    for (int sy = y0 * 4; sy < (y1 + 1) * 4; sy++) {
        float yy = (sy + 0.5f) / 4;
        int k = 0;
        for (int i = 0; i < n && k < 256; i++) {
            float ax = pts[i * 2] * ICON_PX, ay = pts[i * 2 + 1] * ICON_PX;
            float bx = pts[(i + 1) % n * 2] * ICON_PX, by = pts[(i + 1) % n * 2 + 1] * ICON_PX;
            if ((ay <= yy) == (by <= yy)) continue;
            cross[k] = ax + (yy - ay) * (bx - ax) / (by - ay);
            dir[k++] = by > ay ? 1 : -1;
        }
        for (int i = 1; i < k; i++) /* in order along the line */
            for (int j = i; j > 0 && cross[j - 1] > cross[j]; j--) {
                float t = cross[j]; cross[j] = cross[j - 1]; cross[j - 1] = t;
                int d = dir[j]; dir[j] = dir[j - 1]; dir[j - 1] = d;
            }
        int winding = 0;
        for (int i = 0; i + 1 < k; i++) {
            winding += dir[i];
            if (!winding) continue;
            float xa = fmaxf(0, cross[i]), xb = fminf(ICON_PX, cross[i + 1]);
            for (int x = (int)xa; x < ICON_PX && x < xb; x++)
                cover[(sy / 4) * ICON_PX + x] += (fminf(xb, x + 1.0f) - fmaxf(xa, (float)x)) * 0.25f;
        }
    }
    float a = (argb >> 24 & 255) / 255.0f, r = (argb >> 16 & 255) / 255.0f, g = (argb >> 8 & 255) / 255.0f, b = (argb & 255) / 255.0f;
    for (int i = y0 * ICON_PX; i < (y1 + 1) * ICON_PX; i++) {
        float c = fminf(1, cover[i]) * a, keep = 1 - c;
        float* d = rgba + i * 4;
        d[0] = r * c + d[0] * keep;
        d[1] = g * c + d[1] * keep;
        d[2] = b * c + d[2] * keep;
        d[3] = c + d[3] * keep;
    }
}

/* Draws every thing's icon once (generated.h, from the app's ThingIconShapes.kt). */
static void ui_icons_fill(void) {
    icon_rgba = calloc((size_t)ICON_ROWS * ICON_CELL * ATLAS_W * 4, 1);
    float* one = malloc(sizeof(float) * ICON_PX * ICON_PX * 4);
    if (!icon_rgba || !one) {
        free(icon_rgba);
        free(one);
        icon_rgba = NULL;
        return;
    }
    for (int p = 0; p < UI_THINGS; p++) {
        memset(one, 0, sizeof(float) * ICON_PX * ICON_PX * 4);
        for (int k = 0; k < UI_ICON_SHAPES; k++)
            if (ui_icon_shapes[k].thing == p)
                icon_fill(one, &ui_icon_points[ui_icon_shapes[k].first * 2], ui_icon_shapes[k].count, ui_icon_shapes[k].argb);
        int ox = (p % ICON_COLS) * ICON_CELL + 4, oy = (p / ICON_COLS) * ICON_CELL + 4;
        for (int y = 0; y < ICON_PX; y++)
            for (int x = 0; x < ICON_PX; x++)
                for (int c = 0; c < 4; c++)
                    icon_rgba[((size_t)(oy + y) * ATLAS_W + ox + x) * 4 + c] = (uint8_t)(fminf(1, one[(y * ICON_PX + x) * 4 + c]) * 255 + 0.5f);
    }
    free(one);
}

/* Makes the screens' texture: [font] (fw x fh, coverage) at the top, the
 * icons below. Returns 0 when there is no memory for it. */
static int ui_atlas_upload(const uint8_t* font, int fw, int fh) {
    if (!icon_rgba && icons_y != -2) {
        ui_icons_fill();
        if (!icon_rgba) icons_y = -2; /* no memory for them: the drawn squares */
    }
    int w = fw > ATLAS_W ? fw : ATLAS_W, gap = 8, h = fh + (icon_rgba ? gap + ICON_ROWS * ICON_CELL : 0);
    uint8_t* px = calloc((size_t)w * h * 4, 1);
    if (!px) return 0;
    for (int y = 0; y < fh; y++)
        for (int x = 0; x < fw; x++) memset(px + ((size_t)y * w + x) * 4, font[y * fw + x], 4); /* white, its alpha multiplied in */
    if (icon_rgba)
        for (int y = 0; y < ICON_ROWS * ICON_CELL; y++) memcpy(px + ((size_t)(fh + gap + y) * w) * 4, icon_rgba + (size_t)y * ATLAS_W * 4, (size_t)ATLAS_W * 4);
    p_glBindTexture(GL_TEXTURE_2D, ui_font);
    p_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    p_glGenerateMipmap(GL_TEXTURE_2D);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    free(px);
    atlas_w = w;
    atlas_h = h;
    if (icon_rgba) icons_y = fh + gap;
    return 1;
}

/* The TrueType letters: the font, the letters it is drawn with (in code
 * order), where each is in the texture, and how large they were drawn. */
#define TTF_MOST (95 + 96 + FONT_EXTRA + 8)
#define TTF_ATLAS_W 1024
static stbtt_fontinfo ttf;
static int ttf_ready, ttf_count;
static unsigned ttf_codes[TTF_MOST];
static stbtt_packedchar ttf_chars[TTF_MOST];
static float ttf_px; /* the height the letters were drawn at, ascent to descent, in pixels */
static float ttf_ascent; /* of that height, above the line */

static int ttf_code_cmp(const void* a, const void* b) {
    unsigned x = *(const unsigned*)a, y = *(const unsigned*)b;
    return x < y ? -1 : x > y;
}

/* Draws the TrueType letters into the font texture at [px] pixels high
 * (ascent to descent): a little larger than most text is shown, which the
 * texture's smaller levels bring down cleanly. Returns 0, leaving the 8x8
 * letters, when the font cannot be read or does not fit. */
static int ttf_bake(float px) {
    if (!ttf_count) {
        if (!stbtt_InitFont(&ttf, font_ttf, stbtt_GetFontOffsetForIndex(font_ttf, 0))) return 0;
        static const unsigned typographic[] = {0x2018, 0x2019, 0x201C, 0x201D, 0x2013, 0x2014, 0x2026, 0x2022};
        for (unsigned c = 32; c < 127; c++) ttf_codes[ttf_count++] = c;
        for (unsigned c = 0xA0; c <= 0xFF; c++) ttf_codes[ttf_count++] = c;
        for (int i = 0; i < FONT_EXTRA; i++) ttf_codes[ttf_count++] = font_extra_codes[i];
        for (size_t i = 0; i < sizeof typographic / sizeof typographic[0]; i++) ttf_codes[ttf_count++] = typographic[i];
        qsort(ttf_codes, (size_t)ttf_count, sizeof ttf_codes[0], ttf_code_cmp);
    }
    for (int h = 512; h <= 4096; h *= 2) {
        uint8_t* pixels = calloc((size_t)TTF_ATLAS_W * h, 1);
        if (!pixels) return 0;
        stbtt_pack_context pc;
        stbtt_pack_range range = {px, 0, (int*)ttf_codes, ttf_count, ttf_chars, 0, 0};
        int fits = stbtt_PackBegin(&pc, pixels, TTF_ATLAS_W, h, 0, 2, NULL);
        if (fits) {
            fits = stbtt_PackFontRanges(&pc, font_ttf, 0, &range, 1);
            stbtt_PackEnd(&pc);
        }
        if (fits) {
            int ascent, descent, gap;
            stbtt_GetFontVMetrics(&ttf, &ascent, &descent, &gap);
            ttf_px = px;
            ttf_ascent = ascent * stbtt_ScaleForPixelHeight(&ttf, px);
            int made = ui_atlas_upload(pixels, TTF_ATLAS_W, h);
            free(pixels);
            ttf_ready = made;
            return made;
        }
        free(pixels);
    }
    return 0;
}

static void ui_init(void) {
    ui_program = link_program(ui_vs, ui_fs);
    uu_screen = p_glGetUniformLocation(ui_program, "screen");
    p_glUseProgram(ui_program);
    p_glUniform1i(p_glGetUniformLocation(ui_program, "font"), 0);
    static uint8_t atlas[FONT_ROWS * 8][FONT_COLS * 8];
    for (int g = 0; g < FONT_BASE + FONT_EXTRA; g++) {
        const char* rows = g < 128 ? font8x8_basic[g] : g < FONT_BASE ? font8x8_ext_latin[g - 128]
                                                                      : (const char*)font_extra_rows[g - FONT_BASE];
        for (int y = 0; y < 8; y++)
            for (int x = 0; x < 8; x++)
                atlas[(g / FONT_COLS) * 8 + y][(g % FONT_COLS) * 8 + x] = (rows[y] >> x) & 1 ? 255 : 0;
    }
    p_glGenTextures(1, &ui_font);
    ui_atlas_upload(&atlas[0][0], FONT_COLS * 8, FONT_ROWS * 8); /* the 8x8 letters, until the TrueType ones are made */
    p_glGenVertexArrays(1, &ui_vao);
    p_glBindVertexArray(ui_vao);
    p_glGenBuffers(1, &ui_vbo);
    p_glBindBuffer(GL_ARRAY_BUFFER, ui_vbo);
    p_glBufferData(GL_ARRAY_BUFFER, sizeof ui_verts, NULL, GL_STREAM_DRAW);
    p_glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(UiVertex), (void*)0);
    p_glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(UiVertex), (void*)8);
    p_glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(UiVertex), (void*)16);
    for (int a = 0; a < 3; a++) p_glEnableVertexAttribArray(a);
}

static void ui_quad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, uint32_t argb) {
    if (ui_quads >= UI_MAX_QUADS) return;
    uint8_t a = argb >> 24, r = argb >> 16, g = argb >> 8, b = argb;
    UiVertex c[4] = {{x0, y0, u0, v0, r, g, b, a}, {x1, y0, u1, v0, r, g, b, a},
                     {x1, y1, u1, v1, r, g, b, a}, {x0, y1, u0, v1, r, g, b, a}};
    UiVertex* v = &ui_verts[ui_quads++ * 6];
    v[0] = c[0]; v[1] = c[1]; v[2] = c[2]; v[3] = c[0]; v[4] = c[2]; v[5] = c[3];
}

static void ui_rect(float x, float y, float w, float h, uint32_t argb) { ui_quad(x, y, x + w, y + h, -1, -1, -1, -1, argb); }

static void ui_frame_rect(float x, float y, float w, float h, float t, uint32_t argb) {
    ui_rect(x, y, w, t, argb);
    ui_rect(x, y + h - t, w, t, argb);
    ui_rect(x, y + t, t, h - 2 * t, argb);
    ui_rect(x + w - t, y + t, t, h - 2 * t, argb);
}

/* The next character of UTF-8 text, as glyphs of the font: a few
 * typographic characters it lacks become plain ones ("…" is three dots). */
static int next_glyphs(const char** s, int out[3]) {
    const unsigned char* p = (const unsigned char*)*s;
    unsigned c = *p++;
    if (c >= 0xC0) {
        int extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
        c &= 0x3F >> extra;
        while (extra-- && (*p & 0xC0) == 0x80) c = (c << 6) | (*p++ & 0x3F);
    }
    *s = (const char*)p;
    if (ttf_ready) { /* the TrueType letters: those it has, and plain ones for a few it lacks */
        for (int lo = 0, hi = ttf_count - 1; lo <= hi;) {
            int mid = (lo + hi) / 2;
            if (ttf_codes[mid] == c) { out[0] = mid; return 1; }
            if (ttf_codes[mid] < c) lo = mid + 1;
            else hi = mid - 1;
        }
        if (c == 0x2192) { out[0] = '-' - 32; out[1] = '>' - 32; return 2; } /* the first 95 are ASCII from the space */
        out[0] = '?' - 32;
        return 1;
    }
    switch (c) {
    case 0x2018: case 0x2019: out[0] = '\''; return 1;
    case 0x201C: case 0x201D: out[0] = '"'; return 1;
    case 0x2013: case 0x2014: out[0] = '-'; return 1;
    case 0x2026: out[0] = out[1] = out[2] = '.'; return 3;
    case 0x2192: out[0] = '-'; out[1] = '>'; return 2;
    case 0x00A0: out[0] = ' '; return 1;
    }
    if (c < 128) out[0] = (int)c;
    else if (c >= 0xA0 && c <= 0xFF) out[0] = 128 + (int)(c - 0xA0);
    else {
        out[0] = '?';
        for (int lo = 0, hi = FONT_EXTRA - 1; lo <= hi;) { /* font_extra_codes is in order */
            int mid = (lo + hi) / 2;
            if (font_extra_codes[mid] == c) { out[0] = FONT_BASE + mid; break; }
            if (font_extra_codes[mid] < c) lo = mid + 1;
            else hi = mid - 1;
        }
    }
    return 1;
}

/* Text at [size]: its line is 11 * size UI pixels in the screens' layout,
 * the capitals about 6 * size high, standing on a line 7 * size below y
 * (where the 8x8 letters stood). Draws it when [draw] and returns its
 * width in pixels. */
#define TEXT_LINE 12.0f /* the letters' height, ascent to descent, for a size of 1 */
#define TEXT_BASE 7.0f  /* how far below y the letters stand */
static float ui_run(float x, float y, float size, uint32_t argb, const char* text, int draw) {
    float start = x;
    int g[3];
    if (ttf_ready) {
        float k = TEXT_LINE * size / ttf_px, base = floorf(y + TEXT_BASE * size + 0.5f);
        while (*text && *text != '\n') {
            int n = next_glyphs(&text, g);
            for (int i = 0; i < n; i++) {
                const stbtt_packedchar* b = &ttf_chars[g[i]];
                if (draw && b->x1 > b->x0)
                    ui_quad(x + b->xoff * k, base + b->yoff * k, x + b->xoff2 * k, base + b->yoff2 * k,
                            b->x0 / (float)atlas_w, b->y0 / (float)atlas_h, b->x1 / (float)atlas_w, b->y1 / (float)atlas_h, argb);
                x += b->xadvance * k;
            }
        }
        return x - start;
    }
    while (*text && *text != '\n') {
        int n = next_glyphs(&text, g);
        for (int i = 0; i < n; i++) {
            if (draw && g[i] != ' ') {
                float u = (g[i] % FONT_COLS) * 8.0f / atlas_w, v = (g[i] / FONT_COLS) * 8.0f / atlas_h;
                ui_quad(x, y, x + 8 * size, y + 8 * size, u, v, u + 8.0f / atlas_w, v + 8.0f / atlas_h, argb);
            }
            x += 8 * size;
        }
    }
    return x - start;
}

/* Width in pixels of [text] at [size]. */
static float ui_text_width(const char* text, float size) { return ui_run(0, 0, size, 0, text, 0); }

static float ui_text(float x, float y, float size, uint32_t argb, const char* text) { return ui_run(x, y, size, argb, text, 1); }

/* Text with a dark shadow, readable over the world. */
static float ui_label(float x, float y, float size, uint32_t argb, const char* text) {
    float d = ttf_ready ? fmaxf(1, floorf(size * 0.6f)) : size;
    ui_text(x + d, y + d, size, 0xA0000000, text);
    return ui_text(x, y, size, argb, text);
}

static void ui_label_centered(float cx, float y, float size, uint32_t argb, const char* text) {
    ui_label(cx - ui_text_width(text, size) / 2, y, size, argb, text);
}

/* A list that scrolls shows only what is between clip_top and clip_bottom
 * (frame pixels); a button outside it is neither drawn nor pressed. */
static float clip_top = -1e9f, clip_bottom = 1e9f;
static int ui_visible(float y, float h) { return y >= clip_top - 0.5f && y + h <= clip_bottom + 0.5f; }
static void ui_clip(float top, float bottom) { clip_top = top; clip_bottom = bottom; }
static void ui_unclip(void) { clip_top = -1e9f; clip_bottom = 1e9f; }

/* Draws [text] wrapped to [width] pixels (it may hold "\n"); returns its height. */
static float ui_wrapped(float x, float y, float width, float size, uint32_t argb, const char* text, int draw) {
    float line_h = 11 * size, cy = y;
    char line[512];
    while (*text) {
        /* Take words while they fit. */
        int len = 0, last_space = -1;
        const char* p = text;
        while (*p && *p != '\n') {
            if (len >= (int)sizeof line - 4) break;
            const char* before = p;
            int g[3];
            next_glyphs(&p, g);
            int bytes = (int)(p - before);
            memcpy(line + len, before, (size_t)bytes);
            line[len + bytes] = 0;
            if (ui_text_width(line, size) > width && last_space > 0) {
                p = text + last_space + 1;
                len = last_space;
                break;
            }
            if (*before == ' ') last_space = len;
            len += bytes;
        }
        line[len] = 0;
        if (draw && ui_visible(cy, line_h)) ui_text(x, cy, size, argb, line);
        cy += line_h;
        text = *p == '\n' ? p + 1 : p;
        if (p == text && !*p) break;
    }
    return cy - y;
}

static void ui_flush(void) {
    if (!ui_quads) return;
    p_glUseProgram(ui_program);
    p_glUniform2f(uu_screen, (float)ui_w, (float)ui_h);
    p_glBindTexture(GL_TEXTURE_2D, ui_font);
    p_glBindVertexArray(ui_vao);
    p_glBindBuffer(GL_ARRAY_BUFFER, ui_vbo);
    p_glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)ui_quads * 6 * sizeof(UiVertex), ui_verts);
    p_glEnable(GL_BLEND);
    p_glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA); /* the shader gives colours multiplied by alpha */
    p_glDrawArrays(GL_TRIANGLES, 0, ui_quads * 6);
    p_glDisable(GL_BLEND);
    ui_quads = 0;
}

/* ---- Words ---- */

static int lang_pt;

static const char* T(int id) { return (lang_pt ? strings_pt : strings_en)[id]; }

/* A land notice (SAY_LAND, land.c) in this screen's words. */
static void land_words(const NetSaid* said, char* out, size_t size) {
    static const int rights[LAND_RIGHTS] = {STR_blocks_land_right_build, STR_blocks_land_right_break, STR_blocks_land_right_chests};
    static const int levels[LAND_LEVELS] = {STR_blocks_land_level_anyone, STR_blocks_land_level_people, STR_blocks_land_level_heads};
    static const int plain[LAND_SAIDS] = {[LAND_SAID_FREE] = STR_blocks_land_free, [LAND_SAID_TAKEN] = STR_blocks_land_taken,
                                          [LAND_SAID_NOT_YOURS] = STR_blocks_land_not_yours, [LAND_SAID_DONE] = STR_blocks_land_done,
                                          [LAND_SAID_USAGE] = STR_blocks_land_usage, [LAND_SAID_OFF] = STR_blocks_land_off};
    int what = (int)said->x, n = (int)said->y;
    const char* right = T(rights[n >= 0 && n < LAND_RIGHTS ? n : 0]);
    int b = n / 100 % 10, k = n / 10 % 10, c = n % 10;
    switch (what) {
    case LAND_SAID_DENIED: snprintf(out, size, T(STR_blocks_land_denied), said->name, right); break;
    case LAND_SAID_HERE:
        snprintf(out, size, T(STR_blocks_land_here), said->name, T(levels[b >= 0 && b < LAND_LEVELS ? b : 0]),
                 T(levels[k >= 0 && k < LAND_LEVELS ? k : 0]), T(levels[c >= 0 && c < LAND_LEVELS ? c : 0]));
        break;
    case LAND_SAID_CLAIMED: snprintf(out, size, T(STR_blocks_land_claimed), said->name, n); break;
    case LAND_SAID_TOO_MUCH: snprintf(out, size, T(STR_blocks_land_too_much), n > 0 ? n : 0); break;
    case LAND_SAID_NO_ONE: snprintf(out, size, T(STR_blocks_land_no_one), said->name); break;
    case LAND_SAID_FOUNDED: snprintf(out, size, T(STR_blocks_land_founded), said->name); break;
    case LAND_SAID_VIOLATED: snprintf(out, size, T(STR_blocks_land_violated), said->name, said->text, right); break;
    case LAND_SAID_FRIENDS:
        if (n > 0) snprintf(out, size, T(STR_blocks_land_friends), said->text);
        else snprintf(out, size, "%s", T(STR_blocks_land_friends_none));
        break;
    case LAND_SAID_ANTE: { /* who comes in, friends open chests, friends build, how many: a digit each */
        static const int enters[ANTE_ENTERS] = {STR_blocks_land_ante_portals, STR_blocks_land_ante_owner, STR_blocks_land_ante_group,
                                                STR_blocks_land_ante_friends, STR_blocks_land_ante_all};
        int enter = n / 1000 % 10, opens = n / 100 % 10, builds = n / 10 % 10, many = n % 10;
        snprintf(out, size, T(STR_blocks_land_ante), T(enters[enter >= 0 && enter < ANTE_ENTERS ? enter : 0]),
                 T(opens ? STR_blocks_land_yes : STR_blocks_land_no), T(builds ? STR_blocks_land_yes : STR_blocks_land_no), many);
        break;
    }
    default: snprintf(out, size, "%s", what >= 0 && what < LAND_SAIDS && plain[what] ? T(plain[what]) : ""); break;
    }
}
static const char* const* TA(int id) { return (lang_pt ? arrays_pt : arrays_en)[id]; }

/* A thing in the palette: the base ones from generated.h, the mods' from mods.c. */
static const char* thing_label(int p) {
    if (p >= UI_THINGS) return mod_things[palette[p]].label[lang_pt];
    return T(ui_things[p].label);
}
static int thing_kind(int p) { return p >= UI_THINGS ? mod_things[palette[p]].kind : ui_things[p].kind; }
static uint32_t thing_color(int p) { return p >= UI_THINGS ? mod_things[palette[p]].color : ui_things[p].color; }
static uint32_t thing_accent(int p) {
    if (p < UI_THINGS) return ui_things[p].accent;
    const ModThing* m = &mod_things[palette[p]];
    return m->accent ? m->accent : m->color;
}

/* The language of the screens: the one chosen (lang_choice: LANG_SYSTEM,
 * LANG_PT, LANG_EN), the system's when that is the choice. The PC keeps the
 * choice in the settings file; on a phone the app says it
 * (WARDLIGHT_LANG_CHOICE, and the phone's own in WARDLIGHT_SYSTEM_LANG) and
 * keeps what is chosen here (SharedIo.lang_chosen). WARDLIGHT_LANG alone
 * stands for the system's (an older app, the tests). */
enum { LANG_SYSTEM, LANG_PT, LANG_EN };
static int lang_choice, system_pt;

static void apply_language(void) { lang_pt = lang_choice == LANG_PT ? 1 : lang_choice == LANG_EN ? 0 : system_pt; }

static void detect_language(void) {
    const char* forced = getenv("WARDLIGHT_LANG");
#ifdef _WIN32
    LANGID id = GetUserDefaultUILanguage();
    system_pt = (id & 0x3ff) == LANG_PORTUGUESE;
#else
    const char* l = getenv("LC_ALL");
    if (!l || !*l) l = getenv("LC_MESSAGES");
    if (!l || !*l) l = getenv("LANG");
    system_pt = l && strncmp(l, "pt", 2) == 0;
#endif
    const char* phone = getenv("WARDLIGHT_SYSTEM_LANG"), *choice = getenv("WARDLIGHT_LANG_CHOICE");
    if (phone) system_pt = strncmp(phone, "pt", 2) == 0;
    else if (forced) system_pt = strncmp(forced, "pt", 2) == 0;
    if (choice) lang_choice = !strncmp(choice, "pt", 2) ? LANG_PT : !strncmp(choice, "en", 2) ? LANG_EN : LANG_SYSTEM;
    apply_language();
}

/* ---- State ---- */

enum { SCR_NONE, SCR_INVENTORY, SCR_MENU, SCR_SETTINGS, SCR_NOTES, SCR_NOTE, SCR_DEAL, SCR_CHEST, SCR_GROUP, SCR_HOST, SCR_JOIN, SCR_PORTAL, SCR_PACKS };
#define HOTBAR 9

static int screen = SCR_NONE, screen_note = -1, note_from_list, screen_opened; /* opened this frame */
static int hotbar[HOTBAR], hot_sel;
static int focus, focus_count, confirm_pressed; /* keyboard focus on the screens' buttons */
static int show_stats, sensitivity_percent = 100, captured_now = -1;
/* Setting: the wheel, with the saw in hand, changes its shape (1) or the
 * item (0; R changes the shape). A phone has no R: there the swipe that
 * stands for the wheel keeps changing the shape. */
#ifdef __ANDROID__
static int saw_wheel = 1;
#else
static int saw_wheel;
#endif
static int look_invert, hud_size; /* settings: up and down turned around; the interface 0 normal, 1 large, 2 larger */
static char voice = 'f', voice_started = 'f'; /* the profile's voice, and the one this game plays */
static char player_name[32];
static float recipes_scroll, things_scroll;
static char hotbar_path[4200], settings_path[4200];

/* What the counters in SharedIo said last frame, to notice changes. */
static int seen_bags, seen_bag_full, seen_chest_events, seen_portal_waits, seen_group_ask, seen_group, seen_portal_opens;
static int seen_build_refusals, seen_build_closes; /* the build mode (build.c): times it did not open, and closed by itself */
static int seen_build_said; /* its notices (drafts.c, Seat.build_said_n) */
static int seen_plan_offer; /* the plan offered to them (Seat.plan_offer_from) already shown */
static int build_plan_chosen; /* the notebook's plan the keys [ and ] chose */
static int build_taught_shown; /* the notebook shows its third tab, the instructions (only on this screen) */

/* What a notice of the build mode says (BUILD_SAID_*, build.c), or 0. */
static int build_said_text(int said) {
    static const int texts[BUILD_SAIDS] = {0, STR_blocks_build_said_no_board, STR_blocks_build_said_not_block, STR_blocks_build_said_too_big,
                                           STR_blocks_build_said_copied, STR_blocks_build_said_no_copy, STR_blocks_build_said_saved,
                                           STR_blocks_build_said_full, STR_blocks_build_said_taken, STR_blocks_build_said_dropped,
                                           STR_blocks_build_said_busy, STR_blocks_build_said_nothing,
                                           STR_blocks_build_said_no_paste, STR_blocks_build_said_built, STR_blocks_build_said_lacks,
                                           STR_blocks_build_said_no_saw, STR_blocks_build_said_no_chisel, STR_blocks_build_said_in_way,
                                           STR_blocks_build_said_offered, STR_blocks_build_said_given, STR_blocks_build_said_refused,
                                           STR_blocks_build_said_offer_busy, STR_blocks_build_said_offer_none,
                                           STR_blocks_build_said_offer_far};
    return said > 0 && said < BUILD_SAIDS ? texts[said] : 0;
}

static int seen_picks, seen_needs, seen_deaths, seen_takes, seen_saves, seen_notes, seen_station_opens, seen_away = -1, seen_talks;
static int seen_lab_slams, seen_lab_powers, seen_lab_caught, seen_lab_dones, seen_lab_apart;
static char talk_who[64], talk_line[256];
static float talk_time;

/* The [variant]-th "kind|text" line of [kind] in the NULL-ended lists, or
 * failing that a "hello" or "day" one, as SurvivorLines.kt picks it. */
static const char* survivor_line(const char* const* const* lists, int count, const char* kind, int variant) {
    const char* kinds[3] = {kind, "hello", "day"};
    for (int k = 0; k < 3; k++) {
        int n = 0, len = (int)strlen(kinds[k]);
        for (int l = 0; l < count; l++)
            for (int i = 0; lists[l][i]; i++) n += !strncmp(lists[l][i], kinds[k], len) && lists[l][i][len] == '|';
        if (!n) continue;
        int want = ((variant % n) + n) % n;
        for (int l = 0; l < count; l++)
            for (int i = 0; lists[l][i]; i++)
                if (!strncmp(lists[l][i], kinds[k], len) && lists[l][i][len] == '|' && want-- == 0) return lists[l][i] + len + 1;
    }
    return "";
}

static int array_size(const char* const* a) {
    int n = 0;
    while (a[n]) n++;
    return n;
}

/* Puts [text] where [mark] is in talk_line, if it is. */
static void put_in_line(const char* mark, const char* text) {
    char* at = strstr(talk_line, mark);
    if (!at) return;
    char rest[256];
    snprintf(rest, sizeof rest, "%s", at + strlen(mark));
    *at = 0;
    size_t n = strlen(talk_line);
    snprintf(talk_line + n, sizeof talk_line - n, "%s%s", text, rest);
}

/* A survivor was just talked to (io->talk_*): who it is and the line. */
static void hear_survivor(const SharedIo* io) {
    static const char* const kinds[TALK_KINDS] = {"arrive", "hello", "day",      "night", "rumor",   "lit",    "ask",
                                                  "thanks", "trade", "note",     "remember", "found", "reunion",
                                                  "accept", "refuse", "name",   "how",      "noneed",   "work",
                                                  "nowork", "ok",     "welcome",  "huh",
                                                  "need_food", "need_shelter", "need_warmth", "need_hygiene",
                                                  "need_comfort", "need_safety", "learn", "known", "far", "gossip", "chat", "reply",
                                                  "gossip_help", "gossip_told", "gossip_told_help", "hello_friend",
                                                  "hello_cold", "how_good", "how_bad", "how_sick", "chat_sick",
                                                  "chat_taken", "chat_hungry", "chat_cold", "chat_player", "chat_gossip",
                                                  "chat_sad", "chat_glad", "chat_comfort", "chat_wow", "need_work",
                                                  "craft_heat", "teach_cook", "teach_glass", "teach_smith"};
    static const int cast_lines[CAST_COUNT] = {STRA_surv_line_jorge, STRA_surv_line_marta, STRA_surv_line_joana,
                                               STRA_surv_line_helio, STRA_surv_line_lucas, STRA_surv_line_pedro,
                                               STRA_surv_line_marcio, STRA_surv_line_ana, STRA_surv_line_teixeira,
                                               STRA_surv_line_caio};
    const char* kind = io->talk_kind >= 0 && io->talk_kind < TALK_KINDS ? kinds[io->talk_kind] : "hello";
    const char* const* lists[5];
    int count;
    if (io->talk_who >= 0 && io->talk_who < CAST_COUNT) {
        snprintf(talk_who, sizeof talk_who, "%s", TA(STRA_surv_cast_names)[io->talk_who]);
        lists[0] = TA(cast_lines[io->talk_who]);
        lists[1] = TA(STRA_voice_lines); /* the answers to what is said aloud, when they have none of their own */
        count = 2;
    } else {
        const char* const* names = TA(STRA_surv_names);
        const char* const* trades = TA(STRA_surv_trades);
        int nn = array_size(names), nt = array_size(trades);
        snprintf(talk_who, sizeof talk_who, T(STR_blocks_talk_drawn), names[((io->talk_name % nn) + nn) % nn],
                 trades[((io->talk_trade % nt) + nt) % nt]);
        lists[0] = TA(STRA_surv_belief_0 + ((io->talk_belief % 5) + 5) % 5);
        lists[1] = TA(STRA_surv_temper_0 + ((io->talk_temper % 5) + 5) % 5);
        lists[2] = TA(STRA_voice_lines);
        count = 3;
        if (io->talk_who == SURVIVOR_FOLK) lists[count++] = TA(STRA_soc_need_lines); /* what one of the society needs */
    }
    lists[count++] = TA(STRA_soc_talk_lines); /* what anyone says of what they heard and to each other (society.c, Talk) */
    const char* line = survivor_line(lists, count, kind, io->talk_variant & TALK_LINE_MASK);
    const char* mark = strstr(line, "%1$s"); /* "name": the line says who they are */
    if (mark) {
        char who[64];
        snprintf(who, sizeof who, "%s", talk_who);
        char* comma = strchr(who, ','); /* a drawn person: the name without the trade */
        if (comma) *comma = 0;
        snprintf(talk_line, sizeof talk_line, "%.*s%s%s", (int)(mark - line), line, who, mark + 4);
    } else
        snprintf(talk_line, sizeof talk_line, "%s", line);
    char* word = strstr(talk_line, "%2$s"); /* "learn", "known": the thing the word they heard means (voice.c) */
    if (word) {
        char rest[256];
        snprintf(rest, sizeof rest, "%s", word + 4);
        *word = 0;
        int p = io->voice_word - 1;
        size_t at = strlen(talk_line);
        snprintf(talk_line + at, sizeof talk_line - at, "%s%s", p >= 0 && p < PALETTE_SIZE ? thing_label(p) : "", rest);
    }
    /* %3$s: whom the line is about; %4$s: how the one speaking calls the
     * player (society.c, Talk; the profile's voice, for "the new one"). */
    const char* const* names = TA(STRA_surv_names);
    int a = (int)((uint32_t)io->talk_variant >> TALK_ABOUT_SHIFT & 0xfff) - 1, nn = array_size(names);
    put_in_line("%3$s", a < 0 ? "" : a < CAST_COUNT ? TA(STRA_surv_cast_names)[a] : names[(a - CAST_COUNT) % nn]);
    int way = (int)((uint32_t)io->talk_variant >> TALK_CALLS_SHIFT & 3) + 1, nick = io->talk_variant >> TALK_NICK_SHIFT & 15;
    const char* voice = getenv("WARDLIGHT_VOICE");
    const char* calls_kind = way == SOC_CALLS_NEW ? (voice && voice[0] == 'm' ? "new_m" : "new_f")
                           : way == SOC_CALLS_PERSON ? "person" : way == SOC_CALLS_CAME ? "came" : "nick";
    const char* const* calls[1] = {TA(STRA_soc_player_calls)};
    put_in_line("%4$s", survivor_line(calls, 1, calls_kind, nick));
    if (talk_line[0] >= 'a' && talk_line[0] <= 'z') talk_line[0] = (char)(talk_line[0] - 'a' + 'A'); /* "a pessoa nova ..." begins it */
    talk_time = 7;
}
#define NOTICES 4
static struct { char text[160]; float time; uint32_t color; } notices[NOTICES];
static float hint_time = 20.0f; /* the controls hint, for the first seconds */

static void notice(uint32_t color, const char* text) {
    for (int i = NOTICES - 1; i > 0; i--) notices[i] = notices[i - 1];
    snprintf(notices[0].text, sizeof notices[0].text, "%s", text);
    notices[0].time = 4.0f;
    notices[0].color = color;
}

/* A mod's script says something (blocks.say). */
static void screens_say(const char* text) { notice(0xFFFFE3A8, text); }

static int thing_count(int p) { return creative ? 1 : me->inventory[palette[p]]; }

/* What recipes and building can use: the bag and the base's chests. */
static int base_thing_count(const SharedIo* io, int p) {
    return creative ? 1 : p >= 0 && p < PALETTE_SIZE ? IO_COUNT(io, base_counts, p) : 0;
}
/* Worth a place in the hotbar: something to place or to eat, or the saw, which cuts blocks where they stand. */
static int thing_usable(int p) {
    return thing_kind(p) == THING_BLOCK || thing_kind(p) == THING_FOOD || palette[p] == SAW || palette[p] == CHISEL || palette[p] == POCKET_KEY || palette[p] == DRAFT_BOARD ||
           palette[p] == ANTE_KEY;
}

static void save_hotbar(void) {
    if (!hotbar_path[0]) return;
    FILE* f = fopen(hotbar_path, "w");
    if (!f) return;
    for (int i = 0; i < HOTBAR; i++) fprintf(f, "%d\n", hotbar[i]);
    fprintf(f, "%d\n", hot_sel);
    fclose(f);
}

static int field_focus = -1; /* which field of the screen takes the keys (ui_field), or -1 */
static int field_count;       /* fields drawn so far this frame */
static int host_ready;        /* the hosting screen has found its code */

/* What the screens tell the platform (a field wants the keys, start again
 * so): the platform's own input, not the copy the screens read. */
static PlatformInput* platform_out(void) { return blocks_platform ? blocks_platform->input : NULL; }

/* The PC's screens for playing together: what is typed in their fields. */
static char join_address[80], join_password[65], host_password[65];

static void save_settings(SharedIo* io) {
    if (!settings_path[0]) return;
    FILE* f = fopen(settings_path, "w");
    if (!f) return;
    fprintf(f, "volume %d\nview %d\nfps %d\nsensitivity %d\nstats %d\nvoice %c\nbrightness %d\n", io->volume_percent,
            io->view_distance, io->fps_setting, sensitivity_percent, show_stats, voice, io->brightness_percent);
    fprintf(f, "drops %d\ncraft_bag_first %d\ntips_off %d\ntips_seen %d\n", io->drop_on_break, io->craft_bag_first,
            io->tips_off, io->tips_seen);
    fprintf(f, "auto_jump %d\nfov %d\ninvert %d\nhud %d\nlang %d\ngraphics %d\n", io->auto_jump, io->fov_degrees, look_invert, hud_size,
            lang_choice, io->graphics_quality);
    if (glow_percent != GLOW_PERCENT) fprintf(f, "glow %d\n", glow_percent); /* only one set by hand: a new default reaches the rest */
    fprintf(f, "mist_more %d\nlight_glow %d\nair_sharp %d\n", io->mist_more, io->light_glow, io->air_sharp); /* "Avançado" */
    fprintf(f, "land_edges %d\n", !(io->draw_options & DRAW_LAND_EDGES_OFF));
    fprintf(f, "saw_wheel %d\n", saw_wheel);
    fprintf(f, "sound_down %d %d %d %d\nmute_away %d\n", io->sound_down[0], io->sound_down[1], io->sound_down[2], io->sound_down[3],
            (io->sound_flags & SOUND_MUTE_AWAY) != 0);
    if (player_name[0]) fprintf(f, "name %s\n", player_name);
    if (join_address[0]) fprintf(f, "join %s\n", join_address); /* the last game joined (the PC's screen) */
    fclose(f);
}

/* The screens' letters and the player's settings (WARDLIGHT_SETTINGS):
 * the same for every world, and for the start screen (title.c). */
static void screens_settings(SharedIo* io) {
    detect_language();
    ui_init();
    const char* settings = getenv("WARDLIGHT_SETTINGS");
    if (settings) {
        snprintf(settings_path, sizeof settings_path, "%s", settings);
        io->graphics_quality = GRAPHICS_MEDIUM; /* the PC's default, as a phone's, unless the file says otherwise */
        FILE* f = fopen(settings_path, "r");
        char line[128], key[32];
        int value;
        while (f && fgets(line, sizeof line, f)) {
            if (sscanf(line, "%31s", key) != 1) continue;
            const char* rest = line + strlen(key);
            while (*rest == ' ') rest++;
            value = atoi(rest);
            if (!strcmp(key, "voice")) voice = *rest == 'm' ? 'm' : 'f';
            else if (!strcmp(key, "name")) snprintf(player_name, sizeof player_name, "%.*s", (int)strcspn(rest, "\r\n"), rest);
            else if (!strcmp(key, "volume")) io->volume_percent = value;
            else if (!strcmp(key, "view")) io->view_distance = value;
            else if (!strcmp(key, "fps")) io->fps_setting = value;
            else if (!strcmp(key, "sensitivity")) sensitivity_percent = value;
            else if (!strcmp(key, "stats")) show_stats = value;
            else if (!strcmp(key, "brightness")) io->brightness_percent = value;
            else if (!strcmp(key, "drops")) io->drop_on_break = value != 0;
            else if (!strcmp(key, "craft_bag_first")) io->craft_bag_first = value != 0;
            else if (!strcmp(key, "tips_off")) io->tips_off = value != 0;
            else if (!strcmp(key, "tips_seen")) io->tips_seen = value;
            else if (!strcmp(key, "auto_jump")) io->auto_jump = value != 0;
            else if (!strcmp(key, "fov")) io->fov_degrees = value;
            else if (!strcmp(key, "invert")) look_invert = value != 0;
            else if (!strcmp(key, "saw_wheel")) saw_wheel = value != 0;
            else if (!strcmp(key, "sound_down")) {
                int d[SOUND_KINDS];
                if (sscanf(rest, "%d %d %d %d", &d[0], &d[1], &d[2], &d[3]) == SOUND_KINDS)
                    for (int k = 0; k < SOUND_KINDS; k++) io->sound_down[k] = (uint8_t)(d[k] < 0 ? 0 : d[k] > 100 ? 100 : d[k]);
            } else if (!strcmp(key, "mute_away")) io->sound_flags = value ? io->sound_flags | SOUND_MUTE_AWAY : io->sound_flags & ~SOUND_MUTE_AWAY;
            else if (!strcmp(key, "hud")) hud_size = value < 0 ? 0 : value > 2 ? 2 : value;
            else if (!strcmp(key, "graphics")) io->graphics_quality = value < 0 ? 0 : value > 2 ? 2 : value;
            else if (!strcmp(key, "glow")) glow_percent = value < 0 ? 0 : value > 200 ? 200 : value;
            else if (!strcmp(key, "mist_more")) io->mist_more = value < 0 ? 0 : value > 2 ? 2 : value;
            else if (!strcmp(key, "light_glow")) io->light_glow = value == 50 || value == 150 || value == 200 ? value : 100;
            else if (!strcmp(key, "air_sharp")) io->air_sharp = value == 1;
            else if (!strcmp(key, "land_edges")) io->draw_options = value ? io->draw_options & ~DRAW_LAND_EDGES_OFF : io->draw_options | DRAW_LAND_EDGES_OFF;
            else if (!strcmp(key, "lang") && !getenv("WARDLIGHT_LANG_CHOICE")) lang_choice = value >= LANG_SYSTEM && value <= LANG_EN ? value : LANG_SYSTEM;
            else if (!strcmp(key, "join")) snprintf(join_address, sizeof join_address, "%.*s", (int)strcspn(rest, "\r\n"), rest);
        }
        if (f) fclose(f);

        apply_language();
    }
    const char* v = getenv("WARDLIGHT_VOICE");
    if (v) voice = v[0] == 'm' ? 'm' : 'f';
    voice_started = voice;
    const char* n = getenv("WARDLIGHT_PLAYER_NAME");
    if (n && *n) snprintf(player_name, sizeof player_name, "%s", n);
}

static void screens_start(SharedIo* io, const char* save_path) {
    _Static_assert(UI_THINGS == BASE_PALETTE, "BlocksPalette.kt and palette[] must list the same things");
    screens_settings(io);
    for (int i = 0, n = 0; i < PALETTE_SIZE && n < HOTBAR; i++)
        if (thing_kind(i) == THING_BLOCK) hotbar[n++] = i;
    if (save_path) {
        snprintf(hotbar_path, sizeof hotbar_path, "%s.hotbar", save_path);
        FILE* f = fopen(hotbar_path, "r");
        if (f) {
            int v[HOTBAR + 1], n = 0;
            while (n <= HOTBAR && fscanf(f, "%d", &v[n]) == 1) n++;
            fclose(f);
            if (n == HOTBAR + 1) {
                for (int i = 0; i < HOTBAR; i++)
                    if (v[i] >= 0 && v[i] < PALETTE_SIZE) hotbar[i] = v[i];
                if (v[HOTBAR] >= 0 && v[HOTBAR] < HOTBAR) hot_sel = v[HOTBAR];
            }
        }
    }
    /* Started again after a game joined (the PC): why it ended. */
    {
        const char* why = getenv("WARDLIGHT_NOTICE");
        int code = why ? atoi(why) : 0;
        if (code == 3) notice(0xFFFF9080, T(STR_blocks_join_failed));
        else if (code == 4) notice(0xFFFFE08A, T(STR_blocks_host_closed));
        else if (code == 5) notice(0xFFFF9080, T(STR_blocks_host_lost));
        else if (code == 6) { /* another version: "6 <the host's update>" */
            int theirs = atoi(why + 1);
            char line[200];
            int mine = net_update();
            if (theirs <= 0 || theirs == mine) snprintf(line, sizeof line, "%s", T(STR_blocks_join_failed));
            else snprintf(line, sizeof line, T(theirs > mine ? STR_blocks_join_newer_host : STR_blocks_join_older_host), theirs, mine);
            notice(0xFFFF9080, line);
        }
    }
    seen_picks = io->picks;
    seen_talks = io->talks;
    seen_needs = io->needs;
    seen_deaths = io->deaths;
    seen_bags = io->bags;
    seen_bag_full = io->bag_full;
    seen_portal_waits = io->portal_waits;
    seen_portal_opens = (int)((uint32_t)io->portal_opens >> 20);
    seen_group_ask = me->group_ask;
    seen_group = me->group != 0;
    seen_build_refusals = me->build_refusals;
    seen_build_closes = me->build_closes;
    build_said_shown(&seen_build_said);
    seen_plan_offer = me->plan_offer_from;
    seen_chest_events = io->chest_events;
    seen_takes = io->takes;
    seen_saves = io->saves;
    seen_notes = io->notes_opened;
    seen_station_opens = io->station_opens;
    seen_lab_slams = io->lab_slams;
    seen_lab_powers = io->lab_powers;
    seen_lab_caught = io->lab_caught;
    seen_lab_dones = io->lab_dones;
    seen_lab_apart = io->lab_apart;
}

/* Survival: what was just collected and has no place takes one whose thing ran out. */
static void fill_hotbar(void) {
    if (creative) return;
    for (int p = 0; p < PALETTE_SIZE; p++) {
        if (!thing_usable(p) || thing_count(p) <= 0) continue;
        int placed = 0, empty = -1;
        for (int i = 0; i < HOTBAR; i++) {
            if (hotbar[i] == p) placed = 1;
            if (empty < 0 && thing_count(hotbar[i]) <= 0) empty = i;
        }
        if (!placed && empty >= 0) {
            hotbar[empty] = p;
            save_hotbar();
        }
    }
}

static void assign_hotbar(int p) {
    if (!thing_usable(p)) return;
    for (int i = 0; i < HOTBAR; i++)
        if (hotbar[i] == p) hotbar[i] = hotbar[hot_sel];
    hotbar[hot_sel] = p;
    save_hotbar();
}

/* ---- Widgets ---- */

static const PlatformInput* in;

/* The finger on a screen (touch): where it came down, where it is, how far
 * it went, and whether it was lifted this frame. */
static struct {
    int held, released, id;
    float sx, sy, x, y, travel;
} ui_finger;

/* A touch screen: everything that is tapped is at least 33 UI pixels (48 dp). */
static int ui_touch(void) { return blocks_platform && blocks_platform->input && blocks_platform->input->touch; }
static float ui_tap(void) { return ui_touch() ? 33.0f : 18.0f; }
/* A button's height in UI pixels: [pc] where a pointer clicks it, 48 dp on a touch screen. */
static float ui_bh(float pc) { return ui_touch() ? 33.0f : pc; }
/* Smaller letters, for what goes beside or under the rest. */
static float ui_small(void) { return ui_s * 0.85f; }

static int pointer_in(float x, float y, float w, float h) {
    return in && in->pointer_x >= x && in->pointer_x < x + w && in->pointer_y >= y && in->pointer_y < y + h;
}

static int key_down(int key) {
    for (int i = 0; in && i < in->key_count; i++)
        if (in->keys[i] == key) return 1;
    return 0;
}

/* A button; returns 1 when clicked or chosen with the keyboard. */
static int ui_button(float x, float y, float w, float h, const char* label, int enabled) {
    if (!ui_visible(y, h)) return 0;
    int index = focus_count++;
    int hover = pointer_in(x, y, w, h);
    if (hover && in->clicks == 0 && enabled) focus = index;
    int lit = enabled && (hover || focus == index);
    ui_rect(x, y, w, h, !enabled ? 0x80303030 : lit ? 0xF04A6A9A : 0xE0303846);
    ui_frame_rect(x, y, w, h, ui_s, lit ? 0xFFDDE6F5 : 0xFF5A6478);
    float size = ui_s;
    ui_text(x + (w - ui_text_width(label, size)) / 2, y + (h - 8 * size) / 2, size, enabled ? 0xFFFFFFFF : 0xFF8A8A8A, label);
    return enabled && ((hover && in->clicks > 0) || (confirm_pressed && focus == index));
}

/* Takes what was typed this frame into buf (size bytes): printable
 * letters, whole, and the letters rubbed out. */
static void field_take(char* buf, size_t size) {
    size_t n = strlen(buf);
    for (int k = 0; k < in->backspaces && n > 0; k++) {
        while (n > 0 && ((unsigned char)buf[n - 1] & 0xC0) == 0x80) n--;
        if (n > 0) n--;
        buf[n] = 0;
    }
    const unsigned char* t = (const unsigned char*)in->text_in;
    for (size_t i = 0; t[i] && i < sizeof in->text_in;) {
        size_t len = t[i] < 0x80 ? 1 : (t[i] & 0xE0) == 0xC0 ? 2 : (t[i] & 0xF0) == 0xE0 ? 3 : (t[i] & 0xF8) == 0xF0 ? 4 : 0;
        int whole = len > 0 && i + len <= sizeof in->text_in;
        for (size_t k = 1; k < len && whole; k++) whole = (t[i + k] & 0xC0) == 0x80;
        if (!whole) { i++; continue; }
        if (!(len == 1 && (t[i] < 32 || t[i] == 127)) && n + len < size) {
            memcpy(buf + n, t + i, len);
            n += len;
            buf[n] = 0;
        }
        i += len;
    }
}

/* Cuts text (in place) to fit w pixels, with ".." at its end when cut;
 * never in the middle of a letter. */
static void ui_fit(char* text, float w) {
    if (ui_text_width(text, ui_s) <= w) return;
    size_t n = strlen(text);
    while (n > 0) {
        do n--; while (n > 0 && ((unsigned char)text[n] & 0xC0) == 0x80);
        char keep[3];
        memcpy(keep, text + n, 3);
        memcpy(text + n, "..", 3);
        if (ui_text_width(text, ui_s) <= w) return;
        memcpy(text + n, keep, 3);
        text[n] = 0;
    }
}

/* A field to type in: a click gives it the keys. secret: shown as stars. */
static void ui_field(float x, float y, float w, float h, char* buf, size_t size, int secret) {
    int id = field_count++;
    if (pointer_in(x, y, w, h) && in && in->clicks > 0) field_focus = id;
    int focused = field_focus == id;
    if (focused && in) {
        if (platform_out()) platform_out()->wants_text = 1;
        field_take(buf, size);
    }
    ui_rect(x, y, w, h, 0xE0101418);
    ui_frame_rect(x, y, w, h, ui_s, focused ? 0xFFDDE6F5 : 0xFF5A6478);
    char shown[200];
    if (secret) {
        size_t letters = 0;
        for (const char* c = buf; *c; c++) letters += ((unsigned char)*c & 0xC0) != 0x80;
        if (letters > sizeof shown - 2) letters = sizeof shown - 2;
        memset(shown, '*', letters);
        shown[letters] = 0;
    } else {
        snprintf(shown, sizeof shown, "%s", buf);
    }
    if (focused && ((long)now_ms() / 500) % 2 == 0) strncat(shown, "_", sizeof shown - strlen(shown) - 1);
    const char* from = shown; /* too long for the box: its end shows */
    while (*from && ui_text_width(from, ui_s) > w - 6 * ui_s) from++;
    ui_text(x + 3 * ui_s, y + (h - 8 * ui_s) / 2, ui_s, 0xFFFFFFFF, from);
}

/* A thing's icon in a [size] square: the game's own as the app draws them,
 * from the screens' texture; a mod's thing, two squares of its colours. */
static void ui_icon(float x, float y, float size, int p) {
    if (icons_y >= 0 && p >= 0 && p < UI_THINGS) {
        float u = ((p % ICON_COLS) * ICON_CELL + 4) / (float)atlas_w, v = (icons_y + (p / ICON_COLS) * ICON_CELL + 4) / (float)atlas_h;
        ui_quad(x, y, x + size, y + size, u, v, u + ICON_PX / (float)atlas_w, v + ICON_PX / (float)atlas_h, 0xFFFFFFFF);
        return;
    }
    uint32_t c = thing_color(p) | 0xFF000000u, a = thing_accent(p) | 0xFF000000u;
    if (thing_kind(p) == THING_BLOCK) {
        ui_rect(x, y, size, size, c);
        ui_rect(x, y + size * 0.7f, size, size * 0.3f, a);
    } else { /* items: a smaller shape with its accent */
        ui_rect(x + size * 0.2f, y + size * 0.2f, size * 0.6f, size * 0.6f, c);
        ui_rect(x + size * 0.35f, y + size * 0.35f, size * 0.3f, size * 0.3f, a);
    }
}

static void ui_panel(float x, float y, float w, float h) {
    ui_rect(x, y, w, h, 0xEE1E1E1E);
    ui_frame_rect(x, y, w, h, ui_s, 0xFF3C4250);
}

static int screen_was_chest;
/* The place whose recipes the inventory was opened at by using it there
 * (STATION_PLACE_*), or -1: opened as the bag, which has no machine's. */
static int screen_at_place = -1;

static void ask_portal(SharedIo* io, int what, int value);
static int screen_portal = -1; /* the portal whose settings show (SCR_PORTAL) */
static char portal_name_edit[PORTAL_NAME];

static void open_screen(int s, SharedIo* io) {
    if (screen == SCR_PORTAL && s != SCR_PORTAL) ask_portal(io, PORTAL_ASK_CLOSE, 0);
    if (s != SCR_JOIN) lan_hear_stop(); /* the games on the network are listened for only on that screen */
    field_focus = s == SCR_JOIN ? 0 : -1; /* the address takes the keys at once */
    host_ready = 0;
    screen = s;
    screen_at_place = -1;
    screen_opened = 1;
    focus = 0;
    io->paused = s == SCR_MENU || s == SCR_SETTINGS || s == SCR_NOTES || s == SCR_NOTE || s == SCR_DEAL || s == SCR_GROUP || s == SCR_HOST || s == SCR_JOIN || s == SCR_PACKS;
    if (screen_was_chest && s != SCR_CHEST) io->chest_closes++; /* the game closes it too */
    screen_was_chest = s == SCR_CHEST;
    if (s == SCR_NONE) stop_speech();
}

/* ---- The screens ---- */

/* The notebook's plans in the tab it is looking at (all its tags, the
 * one it looks at and those under it first), into shown. Returns how many. */
static int build_plans_shown(const Notebook* nb, int* shown) {
    int n = 0;
    if (!nb) return 0;
    size_t len = strlen(nb->cur_tag);
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < nb->count; i++) {
            int under = !len || (!strncmp(nb->tag[i], nb->cur_tag, len) && (nb->tag[i][len] == 0 || nb->tag[i][len] == '/'));
            if (nb->kind[i] == nb->cur_kind && under == !pass) shown[n++] = i;
        }
    return n;
}

/* The notebook's instructions on the game's own screens: what residents
 * taught this player of their crafts (Seat.taught*, told by the host),
 * each the craft, who taught it and the way it is done, as they said it. */
static void draw_build_taught(float x, float y, float width, float size) {
    static const int crafts[TAUGHT_CRAFTS] = {STR_blocks_build_taught_cook, STR_blocks_build_taught_glass, STR_blocks_build_taught_smith};
    static const char* const kinds[TAUGHT_CRAFTS] = {"teach_cook", "teach_glass", "teach_smith"};
    float s = ui_s;
    char line[160];
    snprintf(line, sizeof line, "%s · %s", T(STR_blocks_build_notebook), T(STR_blocks_build_tab_taught));
    ui_label(x, y, size, 0xFFFFE3A8, line);
    y += 12 * s;
    if (!me->taught) {
        ui_wrapped(x, y, width, size, 0xB0FFFFFF, T(STR_blocks_build_taught_none), 1);
        return;
    }
    const char* const* names = TA(STRA_surv_names);
    const char* const* lists[1] = {TA(STRA_soc_talk_lines)};
    int nn = array_size(names);
    for (int k = 0; k < TAUGHT_CRAFTS; k++) {
        if (!(me->taught & 1 << k)) continue;
        int who = me->taught_by[k] - 1;
        const char* village = me->taught_at + k * LAND_NAME;
        char by[96];
        if (who < 0 || who >= nn) snprintf(by, sizeof by, "%s", T(STR_blocks_build_taught_by_someone));
        else if (!village[0]) snprintf(by, sizeof by, T(STR_blocks_build_taught_by), names[who]);
        else snprintf(by, sizeof by, T(STR_blocks_build_taught_by_at), names[who], village);
        snprintf(line, sizeof line, "%s · %s", T(crafts[k]), by);
        ui_label(x, y, size, 0xFFFFFFFF, line);
        y += 11 * s;
        y = ui_wrapped(x, y, width, size, 0xB0FFFFFF, survivor_line(lists, 1, kinds[k], 0), 1) + 4 * s;
    }
}

/* The build mode's bar on the game's own screens (the PC): the tools, the
 * one in use lit; what may be undone and redone; the copy; the notebook's
 * plans, the one chosen lit; and the keys. */
static void draw_build_bar(SharedIo* io) {
    static const int tools[DRAW_TOOLS] = {STR_blocks_build_tool_block, STR_blocks_build_tool_line, STR_blocks_build_tool_floor,
                                          STR_blocks_build_tool_wall, STR_blocks_build_tool_select, STR_blocks_build_tool_paste,
                                          STR_blocks_build_tool_top, STR_blocks_build_tool_foot, STR_blocks_build_tool_build};
    float s = ui_s, x = 8 * s, y = 8 * s, size = ui_small();
    int tool = io->build_tool < DRAW_TOOLS ? io->build_tool : 0;
    for (int t = 0; t < (creative ? DRAW_BUILD : DRAW_TOOLS); t++) {
        const char* name = T(tools[t]);
        float w = ui_text_width(name, size) + 8 * s;
        ui_rect(x, y, w, 12 * s, t == tool ? 0xCC5A7FB0 : 0x90000000);
        ui_label(x + 4 * s, y + 2 * s, size, 0xFFFFFFFF, name);
        x += w + 3 * s;
    }
    char line[160];
    const int* copy = me->build_copy_size; /* the host's copy, told in the seat */
    int n = snprintf(line, sizeof line, "%s %d · %s %d", T(STR_blocks_build_undo), me->build_undos, T(STR_blocks_build_redo), me->build_redos);
    if (copy[0] && n > 0 && n < (int)sizeof line)
        snprintf(line + n, sizeof line - (size_t)n, " · %s %d × %d × %d", T(STR_blocks_build_copy), copy[0], copy[1], copy[2]);
    ui_label(8 * s, y + 16 * s, size, 0xFFDDE8FF, line);
    const Notebook* nb = notebook_of(me->id, 0);
    int tab = nb ? nb->cur_kind : NOTEBOOK_BUILDINGS, shown[PLANS_EACH], count = build_plans_shown(nb, shown);
    float ny = y + 28 * s;
    if (build_taught_shown) {
        draw_build_taught(8 * s, ny, ui_w - 16 * s, size);
        ui_wrapped(8 * s, ui_h - 54 * s, ui_w - 16 * s, size, 0xC0FFFFFF, T(STR_blocks_build_keys), 1);
        return;
    }
    snprintf(line, sizeof line, "%s · %s%s%s", T(STR_blocks_build_notebook),
             T(tab == NOTEBOOK_OBJECTS ? STR_blocks_build_tab_objects : STR_blocks_build_tab_buildings), nb && nb->cur_tag[0] ? " › " : "",
             nb ? nb->cur_tag : "");
    ui_label(8 * s, ny, size, 0xFFFFE3A8, line);
    for (int k = 0; k < count && k < 12; k++) {
        int i = shown[k];
        PlanHead h;
        if (nb->size[i] < sizeof h) continue;
        memcpy(&h, nb->plan[i], sizeof h);
        h.name[PLAN_NAME - 1] = 0;
        snprintf(line, sizeof line, "%s%s%s%s  %d × %d × %d", k == build_plan_chosen ? "> " : "  ", nb->tag[i], nb->tag[i][0] ? " › " : "",
                 h.name, h.sx, h.sy, h.sz);
        ui_label(8 * s, ny + (k + 1) * 10 * s, size, k == build_plan_chosen ? 0xFFFFFFFF : 0xB0FFFFFF, line);
    }
    ui_wrapped(8 * s, ui_h - 54 * s, ui_w - 16 * s, size, 0xC0FFFFFF, T(STR_blocks_build_keys), 1);
}

/* The build mode's keys on the game's own screens: the tool, and the notebook (SAY_PLAN). */
static void build_keys(SharedIo* io) {
    int tool = io->build_tool < DRAW_TOOLS ? io->build_tool : 0;
    int tools = creative ? DRAW_BUILD : DRAW_TOOLS; /* Build, last, only in survival: in creative what is drawn is built at once */
    if (tool >= tools) tool = 0;
    if (key_down(BLOCKS_KEY_BUILD_TOOL)) io->build_tool = (uint8_t)((tool + 1) % tools);
    if (key_down(BLOCKS_KEY_BUILD_TOOL_BACK)) io->build_tool = (uint8_t)((tool + tools - 1) % tools);
    const Notebook* nb = notebook_of(me->id, 0);
    int shown[PLANS_EACH], count = build_taught_shown ? 0 : build_plans_shown(nb, shown), all = nb ? nb->count : 0;
    if (key_down(BLOCKS_KEY_BUILD_NEXT) && count) build_plan_chosen = (build_plan_chosen + 1) % count;
    if (key_down(BLOCKS_KEY_BUILD_PREV) && count) build_plan_chosen = (build_plan_chosen + count - 1) % count;
    if (build_plan_chosen >= count) build_plan_chosen = count ? count - 1 : 0;
    char words[CHAT_TEXT];
    if (key_down(BLOCKS_KEY_BUILD_TAB)) { /* the next tab, at its top: buildings, objects, the instructions */
        int objects = nb && nb->cur_kind == NOTEBOOK_OBJECTS;
        if (objects && !build_taught_shown) build_taught_shown = 1;
        else {
            build_taught_shown = 0;
            snprintf(words, sizeof words, "f%d:", objects ? NOTEBOOK_BUILDINGS : NOTEBOOK_OBJECTS);
            chat_send(SAY_PLAN, words);
        }
        build_plan_chosen = 0;
    }
    if (key_down(BLOCKS_KEY_BUILD_KEEP)) {
        char name[PLAN_NAME];
        snprintf(name, sizeof name, T(STR_blocks_build_plan_name), all + 1);
        snprintf(words, sizeof words, "s%s", name);
        chat_send(SAY_PLAN, words);
    }
    if (key_down(BLOCKS_KEY_BUILD_USE) && count) {
        snprintf(words, sizeof words, "u%d", shown[build_plan_chosen]);
        chat_send(SAY_PLAN, words);
        io->build_tool = DRAW_PASTE;
    }
    if (key_down(BLOCKS_KEY_BUILD_DROP) && count) {
        snprintf(words, sizeof words, "d%d", shown[build_plan_chosen]);
        chat_send(SAY_PLAN, words);
    }
}

static void draw_hud(SharedIo* io, float dt) {
    float s = ui_s;
    if (me->build) draw_build_bar(io);
    /* Hotbar: nine places along the bottom, the chosen one framed. */
    float slot = ui_bh(20) * s, gap = 2 * s, bar_w = HOTBAR * slot + (HOTBAR - 1) * gap;
    float bx = (ui_w - bar_w) / 2, by = ui_h - slot - 6 * s;
    for (int i = 0; i < HOTBAR; i++) {
        float x = bx + i * (slot + gap);
        int p = hotbar[i], n = thing_count(p); /* only what the bag carries: the chests stay at home */
        ui_rect(x, by, slot, slot, 0x90000000);
        if (n > 0 || creative) ui_icon(x + 3 * s, by + 3 * s, slot - 6 * s, p); /* none left: an empty place */
        if (!creative && n > 0) {
            char count[8];
            snprintf(count, sizeof count, "%d", n);
            ui_label(x + slot - ui_text_width(count, ui_small()) - 2 * s, by + slot - 11 * s, ui_small(), 0xFFFFFFFF, count);
        }
        ui_frame_rect(x, by, slot, slot, i == hot_sel ? 2 * s : s, i == hot_sel ? 0xFFFFFFFF : 0x80FFFFFF);
    }
    char line[200];
    int p = hotbar[hot_sel];
    if (creative) snprintf(line, sizeof line, "%s", thing_label(p));
    else snprintf(line, sizeof line, T(STR_blocks_block_count), thing_label(p), thing_count(p));
    if (creative || thing_count(p) > 0) ui_label_centered(ui_w / 2.0f, by - 11 * s, s, 0xFFFFFFFF, line);
    if (palette[p] == SAW) { /* the saw in hand: the shape it cuts into, which the wheel changes */
        static const int names[SHAPES_KNOWN] = {0, STR_shape_half, STR_shape_ramp, STR_shape_stair, STR_shape_inner, STR_shape_outer,
                                                   STR_shape_stair_inner, STR_shape_stair_outer};
        int shape = io->cut_shape >= SHAPE_HALF && io->cut_shape < SHAPES_KNOWN ? io->cut_shape : SHAPE_HALF;
        snprintf(line, sizeof line, T(STR_blocks_saw_shape), T(names[shape]));
        ui_label_centered(ui_w / 2.0f, by - (creative ? 22 : 34) * s, s, 0xFFFFE08A, line); /* above the meters, when they show */
    }

    /* Health, food and warmth, above the hotbar. */
    if (!creative) {
        float mw = 64 * s, mh = 5 * s, my = by - 22 * s, mx = (ui_w - 3 * mw - 2 * 6 * s) / 2;
        int warming = io->survival_flags & SURVIVAL_WARMING, cold = io->survival_flags & SURVIVAL_COLD;
        struct { int tenths; uint32_t fill, back; } meters[3] = {
            {io->health_tenths, 0xFFD94040, 0xFF4A1818},
            {io->food_tenths, 0xFFE0A040, 0xFF4A3418},
            {io->warmth_tenths, cold ? 0xFF7FC4FF : warming ? 0xFFFFC08A : 0xFFFF9A5A, 0xFF1E2E4A},
        };
        for (int i = 0; i < 3; i++) {
            float x = mx + i * (mw + 6 * s);
            ui_rect(x, my, mw, mh, meters[i].back);
            int t = meters[i].tenths < 0 ? 0 : meters[i].tenths > 100 ? 100 : meters[i].tenths;
            ui_rect(x, my, mw * t / 100.0f, mh, meters[i].fill);
        }
        ui_label(mx + mw + 6 * s, my - 9 * s, ui_small(), 0xFFFFFFFF, T(STR_blocks_meter_food));
        ui_label(mx + 2 * (mw + 6 * s), my - 9 * s, ui_small(), 0xFFFFFFFF, T(STR_blocks_meter_warmth));
    }

    /* Clock, or the other side's name, at the top. */
    int over_there = (io->story_flags & STORY_AWAY) != 0;
    if (over_there) {
        ui_label_centered(ui_w / 2.0f, 6 * s, s, 0xFFD9C8FF, T(STR_blocks_away));
    } else if (io->lab_flags & LAB_INSIDE) { /* the laboratory: how many generators run */
        if (io->lab_flags & LAB_DONE) snprintf(line, sizeof line, "%s", T(STR_blocks_lab_done));
        else snprintf(line, sizeof line, T(STR_blocks_lab), io->lab_generators);
        ui_label_centered(ui_w / 2.0f, 6 * s, s, 0xFFBFE8FF, line);
    } else if (io->day > 0) {
        snprintf(line, sizeof line, T(STR_blocks_clock), io->day, io->clock_minutes / 60, io->clock_minutes % 60);
        ui_label_centered(ui_w / 2.0f, 6 * s, s, 0xFFFFFFFF, line);
    }
    if (io->story_flags & STORY_SHELTERED) ui_label_centered(ui_w / 2.0f, 18 * s, s, 0xFFFFE3A8, T(STR_blocks_sheltered));

    /* Notices: what was picked up, a missing tool, fainting, being taken. */
    if (io->picks != seen_picks) {
        seen_picks = io->picks;
        if (io->picked >= 0 && io->picked < PALETTE_SIZE) {
            snprintf(line, sizeof line, T(STR_blocks_picked), thing_label(io->picked));
            notice(0xFFB8F0B8, line);
        }
    }
    if (io->needs != seen_needs) {
        seen_needs = io->needs;
        if (io->needed >= 0 && io->needed < PALETTE_SIZE) {
            snprintf(line, sizeof line, T(STR_blocks_needs_tool), thing_label(io->needed));
            notice(0xFFFFE08A, line);
        }
    }
    if (io->talks != seen_talks) {
        seen_talks = io->talks;
        hear_survivor(io);
        if (io->talk_kind == TALK_REUNION && io->talk_who == CAST_CAIO) notice(0xFFFFE3A8, T(STR_blocks_talk_home));
    }
    if (io->tip > 0 && io->tip <= TIPS && talk_time <= 0 && screen == SCR_NONE) { /* a first-time tip, over the hotbar */
        const BlocksPlatform* platform = blocks_platform;
        const char* tip = TA(platform->input && platform->input->touch ? STRA_blocks_tips : STRA_blocks_tips_pc)[io->tip - 1];
        float w = fminf(ui_w - 20.0f * s, 300.0f * s), x = (ui_w - w) / 2;
        float h = ui_wrapped(0, 0, w - 22 * s, s, 0, tip, 0) + 8 * s, y = ui_h - 64 * s - h;
        ui_rect(x, y, w, h, 0xE0182028);
        ui_rect(x, y, 2 * s, h, 0xFFFFE3A8);
        ui_text(x + 6 * s, y + 4 * s, s, 0xFFFFE3A8, "?");
        ui_wrapped(x + 16 * s, y + 4 * s, w - 22 * s, s, 0xFFFFFFFF, tip, 1);
    }
    /* Which tips were shown is kept with the settings, for every world. */
    static int tips_saved = -1;
    if (tips_saved != io->tips_seen) {
        if (tips_saved >= 0) save_settings(io);
        tips_saved = io->tips_seen;
    }
    if (talk_time > 0) { /* what a survivor said, over the hotbar */
        talk_time -= dt;
        uint32_t alpha = talk_time < 1 ? (uint32_t)(talk_time * 255) : 255;
        float w = fminf(ui_w - 20.0f * s, 300.0f * s), x = (ui_w - w) / 2;
        float h = ui_wrapped(0, 0, w - 12 * s, s, 0, talk_line, 0) + 16 * s, y = ui_h - 64 * s - h;
        ui_rect(x, y, w, h, (alpha * 0xC0 / 255) << 24 | 0x1C1B1F);
        ui_text(x + 6 * s, y + 4 * s, s, (alpha << 24) | 0xFFE3A8, talk_who);
        ui_wrapped(x + 6 * s, y + 14 * s, w - 12 * s, s, (alpha << 24) | 0xFFFFFF, talk_line, 1);
        if (io->talk_request[0] || io->talk_offer[0])
            ui_text(x + w - ui_text_width(T(STR_blocks_deal_hint), 1) - 6 * s, y + 4 * s, 1, (alpha << 24) | 0xB0B8C8,
                    T(STR_blocks_deal_hint));
    }
    if (io->deaths != seen_deaths) { /* caught on the other side: their bag waits there */
        seen_deaths = io->deaths;
        notice(0xFFFFFFFF, io->lab_flags & LAB_BAG_AWAY ? T(STR_blocks_caught_away) : T(STR_blocks_fainted));
    }
    if (io->bags != seen_bags) { seen_bags = io->bags; notice(0xFFB8F0B8, T(STR_blocks_bag_back)); }
    if (io->portal_waits != seen_portal_waits) {
        seen_portal_waits = io->portal_waits;
        notice(0xFFD9C8FF, T(STR_blocks_portal_waits));
    }
    /* The build mode: it opens only in a safe zone, and closes by itself when the zone goes. */
    if (me->build_refusals != seen_build_refusals) { seen_build_refusals = me->build_refusals; notice(0xFF9FC4FF, T(STR_blocks_build_refused)); }
    if (me->build_closes != seen_build_closes) { seen_build_closes = me->build_closes; notice(0xFF9FC4FF, T(STR_blocks_build_closed)); }
    {
        int said_n, said = build_said_shown(&said_n); /* the host's notices, and the notebook's here */
        if (said_n != seen_build_said) {
            seen_build_said = said_n;
            if (build_said_text(said)) notice(0xFF9FC4FF, T(build_said_text(said)));
        }
    }
    /* A plan another player offers them: whose, which, and how to answer. */
    if (me->plan_offer_from != seen_plan_offer) {
        seen_plan_offer = me->plan_offer_from;
        int from = me->plan_offer_from - 1;
        if (from >= 0 && from < MAX_PLAYERS) {
            char line[PLAYER_NAME + PLAN_NAME + 160];
            snprintf(line, sizeof line, T(STR_blocks_plan_offer), seats[from].name, me->plan_offer_name, me->plan_offer_size[0],
                     me->plan_offer_size[1], me->plan_offer_size[2]);
            notice(0xFFFFE3A8, line);
        }
    }
    /* The player's group: an invitation that came, and joining or leaving one. */
    if (me->group_ask != seen_group_ask) {
        seen_group_ask = me->group_ask;
        if (me->group_ask >= 1 && me->group_ask <= MAX_PLAYERS) {
            char line[PLAYER_NAME + 96];
            snprintf(line, sizeof line, T(STR_blocks_group_asked), seats[me->group_ask - 1].name);
            notice(0xFF9FE8FF, line);
        }
    }
    if ((me->group != 0) != seen_group) {
        seen_group = me->group != 0;
        notice(0xFF9FE8FF, T(seen_group ? STR_blocks_group_in : STR_blocks_group_out));
    }
    if (io->bag_full != seen_bag_full) { seen_bag_full = io->bag_full; notice(0xFFFFE08A, T(STR_blocks_bag_full)); }
    if (io->chest_events != seen_chest_events) {
        seen_chest_events = io->chest_events;
        notice(0xFFFFE08A, T(io->chest_said == 1 ? STR_blocks_chest_not_empty : io->chest_said == 2 ? STR_blocks_chest_full
                                                                                  : STR_blocks_chest_too_many));
    }
    if (io->takes != seen_takes) { seen_takes = io->takes; notice(0xFFD9C8FF, T(STR_blocks_taken)); }
    if (io->lab_slams != seen_lab_slams) { seen_lab_slams = io->lab_slams; notice(0xFFFF9C8A, T(STR_blocks_lab_slam)); }
    if (io->lab_powers != seen_lab_powers) { seen_lab_powers = io->lab_powers; notice(0xFFBFE8FF, T(STR_blocks_lab_power)); }
    if (io->lab_caught != seen_lab_caught) { seen_lab_caught = io->lab_caught; notice(0xFFFF9C8A, T(STR_blocks_lab_caught)); }
    if (io->lab_dones != seen_lab_dones) { seen_lab_dones = io->lab_dones; notice(0xFFC8FFD0, T(STR_blocks_lab_complete)); }
    if (io->lab_apart != seen_lab_apart) { seen_lab_apart = io->lab_apart; notice(0xFFFFE08A, T(STR_blocks_lab_apart)); }
    if (io->saves != seen_saves) { seen_saves = io->saves; notice(0xFFC0C0C0, T(STR_blocks_saved)); }
    if (seen_away >= 0 && over_there != seen_away) notice(0xFFD9C8FF, T(over_there ? STR_blocks_away_arrived : STR_blocks_away_back));
    seen_away = over_there;
    for (int i = 0; i < NOTICES; i++) {
        if (notices[i].time <= 0) continue;
        notices[i].time -= dt;
        uint32_t alpha = notices[i].time < 1 ? (uint32_t)(notices[i].time * 255) : 255;
        float y = 32 * s + i * 11 * s, w = ui_text_width(notices[i].text, s);
        ui_rect((ui_w - w) / 2 - 3 * s, y - 2 * s, w + 6 * s, 11 * s, (alpha * 0x60 / 255) << 24);
        ui_text((ui_w - w) / 2, y, s, (alpha << 24) | (notices[i].color & 0xFFFFFF), notices[i].text);
    }

    /* The bag left on fainting: how far and which way. */
    if (io->bag_shown) {
        int a = io->bag_angle, way = a >= -45 && a <= 45 ? 0 : a > 45 && a < 135 ? 1 : a < -45 && a > -135 ? 3 : 2;
        char line[96];
        snprintf(line, sizeof line, T(STR_blocks_bag_way), io->bag_distance, TA(STRA_blocks_directions)[way]);
        ui_label_centered(ui_w / 2.0f, 21.0f * s, ui_small(), 0xFFFFE3A8, line);
    }
    /* Under the crosshair: what the place action would do, and digging. */
    float cy = ui_h / 2.0f + 14 * s;
    if (io->story_flags & STORY_AIM_SURVIVOR) ui_label_centered(ui_w / 2.0f, cy, s, 0xFFFFFFFF, T(STR_blocks_talk_aim_keys));
    else if (io->story_flags & STORY_AIM_NOTE) ui_label_centered(ui_w / 2.0f, cy, s, 0xFFFFFFFF, T(STR_blocks_note_aim));
    else if (io->story_flags & STORY_AIM_PICKUP) ui_label_centered(ui_w / 2.0f, cy, s, 0xFFFFFFFF, T(STR_blocks_pickup_aim));
    else if (portal_aimed() >= 0) {
        const Portal* p = &portals[portal_aimed()];
        char name[PORTAL_NAME + 40];
        const char* owner = NULL;
        for (int k = 0; k < MAX_PLAYERS && p->owner != me->id; k++)
            if (seats[k].used && seats[k].id == p->owner) owner = seats[k].name;
        if (owner) snprintf(name, sizeof name, T(STR_blocks_portal_of), p->name, owner);
        else snprintf(name, sizeof name, "%s", p->name);
        ui_label_centered(ui_w / 2.0f, cy, s, portal_colours[p->colour & 7], name);
        ui_label_centered(ui_w / 2.0f, cy + 12 * s, ui_small(), 0xFFDDDDDD, T(STR_blocks_portal_aim_hint));
    } else if (io->aiming_beacon) {
        snprintf(line, sizeof line, T(creative ? STR_blocks_beacon_aim_free : STR_blocks_beacon_aim),
                 thing_count(palette_index(LAMP)), thing_count(palette_index(GLASS)));
        ui_label_centered(ui_w / 2.0f, cy, s, 0xFFFFE3A8, line);
    } else if (io->lab_flags & LAB_AIM_GENERATOR) ui_label_centered(ui_w / 2.0f, cy, s, 0xFFBFE8FF, T(STR_blocks_lab_generator_aim));
    else if (io->lab_flags & LAB_AIM_BENCH_OFF) ui_label_centered(ui_w / 2.0f, cy, s, 0xFFBFE8FF, T(STR_blocks_lab_bench_off_aim));
    else if (io->lab_flags & LAB_AIM_BENCH_ON) ui_label_centered(ui_w / 2.0f, cy, s, 0xFFBFE8FF, T(STR_blocks_lab_bench_on_aim));
    else if (io->station_aim > 0) ui_label_centered(ui_w / 2.0f, cy, s, 0xFFFFFFFF, T(STR_blocks_station_aim));
    if (io->dig_percent > 0 && io->dig_percent < 100) {
        float w = 40 * s;
        ui_rect(ui_w / 2.0f - w / 2, ui_h / 2.0f + 8 * s, w, 2 * s, 0x80000000);
        ui_rect(ui_w / 2.0f - w / 2, ui_h / 2.0f + 8 * s, w * io->dig_percent / 100.0f, 2 * s, 0xFFFFFFFF);
    }
    if (io->story_flags & STORY_GRABBED) {
        ui_rect(0, 0, ui_w, ui_h, 0x50300000);
        ui_label_centered(ui_w / 2.0f, ui_h / 2.0f - 30 * s, s, 0xFFFFD0D0, T(STR_blocks_grabbed));
        float w = 80 * s;
        ui_rect(ui_w / 2.0f - w / 2, ui_h / 2.0f - 18 * s, w, 4 * s, 0x80000000);
        ui_rect(ui_w / 2.0f - w / 2, ui_h / 2.0f - 18 * s, w * io->grab_percent / 100.0f, 4 * s, 0xFFFFFFFF);
    }

    /* The first seconds: how to play here. F3: the statistics. */
    if (hint_time > 0) {
        hint_time -= dt;
        ui_wrapped(6 * s, (show_stats ? 30 : 6) * s, ui_w / 3.0f, ui_small(), 0xC0FFFFFF,
                   T(blocks_platform->input && blocks_platform->input->touch ? STR_blocks_hint : STR_blocks_hint_mouse), 1);
    }
    if (show_stats) {
        snprintf(line, sizeof line, T(STR_blocks_stats), io->fps, io->worst_frame_ms, io->frame_ms, io->triangles);
        ui_label(6 * s, 6 * s, ui_small(), 0xFFFFFFFF, line);
        snprintf(line, sizeof line, T(STR_blocks_resolution), io->width, io->height, io->scale_percent);
        ui_label(6 * s, 17 * s, ui_small(), 0xFFFFFFFF, line);
    }
}

/* The things carried (all blocks in creative mode) and, in survival, the recipes. */
/* The inventory, as on the phone: the hotbar on top and two tabs. Items
 * shows what the bag carries (click one to put it in the chosen hotbar
 * place) and what the thing under the pointer is for; Recipes shows them by
 * where they are made, those that can be made now first, and what the
 * others lack. */
static int inv_tab;      /* 0: items, 1: recipes */
static int recipe_place; /* the place whose recipes show: STATION_PLACE_* */

/* Where a recipe is made (STATION_PLACE_*), or -1: at a workstation this
 * game does not have (a mod's), made nowhere. */
static int recipe_place_of(const UiRecipe* rc) {
    if (rc->machine) return STATION_PLACE_MACHINE;
    if (rc->station < 0) return STATION_PLACE_HAND;
    return rc->station < PALETTE_SIZE ? station_place_of(palette[rc->station]) : -1;
}

static int recipe_station_bit(const UiRecipe* rc) {
    if (rc->machine) return SURVIVAL_NEAR_LAB;
    if (rc->station < 0) return 0;
    return rc->station < PALETTE_SIZE ? station_bit(palette[rc->station]) : 0;
}

static int recipe_can(const SharedIo* io, const UiRecipe* rc) {
    for (int k = 0; k < 2; k++)
        if (rc->input[k] >= 0 && base_thing_count(io, rc->input[k]) < rc->amount[k]) return 0;
    if (rc->tool >= 0 && thing_count(rc->tool) <= 0) return 0;
    return (rc->station < 0 && !rc->machine) || (io->survival_flags & recipe_station_bit(rc));
}

/* Whether the player knows a recipe: those a note teaches, once it is read. */
static int recipe_known(const SharedIo* io, const UiRecipe* rc) {
    return rc->note < 0 || ((uint32_t)io->notes_read >> rc->note & 1u);
}

/* The place a recipe tab shows as a station block, for "go near" (-1: none, or a laboratory's). */
static int place_station_block(int place) {
    return place == STATION_PLACE_CAMPFIRE ? CAMPFIRE : place == STATION_PLACE_KILN ? KILN : place == STATION_PLACE_STOVE ? STOVE
         : place == STATION_PLACE_WORKBENCH ? WORKBENCH : -1;
}

static int place_near_bit(int place) {
    return place == STATION_PLACE_CAMPFIRE ? SURVIVAL_NEAR_CAMPFIRE : place == STATION_PLACE_KILN ? SURVIVAL_NEAR_KILN
         : place == STATION_PLACE_STOVE ? SURVIVAL_NEAR_STOVE : place == STATION_PLACE_WORKBENCH ? SURVIVAL_NEAR_WORKBENCH
         : place == STATION_PLACE_MACHINE ? SURVIVAL_NEAR_LAB : 0;
}

static void ask_craft(SharedIo* io, const UiRecipe* rc) {
    io->craft[0] = rc->input[0] < 0 ? 255 : (uint8_t)rc->input[0];
    io->craft[1] = (uint8_t)rc->amount[0];
    io->craft[2] = rc->input[1] < 0 ? 255 : (uint8_t)rc->input[1];
    io->craft[3] = (uint8_t)rc->amount[1];
    io->craft[4] = (uint8_t)rc->output;
    io->craft[5] = (uint8_t)rc->count;
    io->craft[6] = rc->machine ? LAB_MACHINE_STATION : rc->station < 0 ? 255 : (uint8_t)rc->station;
    io->craft[7] = rc->tool < 0 ? 255 : (uint8_t)rc->tool;
    io->crafts++;
}

/* The inventory: what is carried, to put in the hotbar (tap a thing for
 * the chosen place, or drag it onto a place), and the recipes of where the
 * player is (by hand, and the workstation they used), each with what it
 * takes, what is had of it and what is missing, and a button to make it.
 * Laid out in UI pixels, everything tapped at least ui_tap() high. */
static void draw_inventory(SharedIo* io) {
    float s = ui_s, tap = ui_tap(), small = s * 0.85f;
    float pw = fminf(ui_w - 16.0f * s, 560.0f * s), ph = fminf(ui_h - 12.0f * s, 300.0f * s);
    float px = (ui_w - pw) / 2, py = (ui_h - ph) / 2, pad = 6 * s;
    ui_rect(0, 0, ui_w, ui_h, 0x8C000000);
    ui_panel(px, py, pw, ph);
    float close_w = ui_text_width(T(STR_blocks_close), s) + 20 * s;
    if (ui_button(px + pw - close_w - pad, py + pad, close_w, tap * s, T(STR_blocks_close), 1) ||
        (!screen_opened && (key_down(BLOCKS_KEY_INVENTORY) || key_down(BLOCKS_KEY_MENU)))) {
        open_screen(SCR_NONE, io);
        return;
    }
    /* The tabs (no recipes in creative worlds), and how full the bag is. */
    if (creative) inv_tab = 0;
    float tx = px + pad;
    const char* tab_names[2] = {T(STR_blocks_tab_items), T(STR_blocks_recipes)};
    for (int t = 0; t < (creative ? 1 : 2); t++) {
        float tw = ui_text_width(tab_names[t], s) + 24 * s;
        if (t == inv_tab) ui_rect(tx, py + pad, tw, tap * s, 0xFF4A6A8A);
        if (ui_button(tx, py + pad, tw, tap * s, tab_names[t], t != inv_tab)) inv_tab = t;
        if (t == inv_tab) ui_label(tx + (tw - ui_text_width(tab_names[t], s)) / 2, py + pad + (tap - 8) * s / 2, s, 0xFFFFFFFF, tab_names[t]);
        tx += tw + 4 * s;
    }
    if (!creative) {
        char kinds[48];
        snprintf(kinds, sizeof kinds, T(STR_blocks_bag_kinds), io->bag_kinds, BAG_KINDS);
        ui_text(tx + 6 * s, py + pad + (tap - 7) * s / 2, small, io->bag_kinds >= BAG_KINDS ? 0xFFFF8A8A : 0xFFB0B8C8, kinds);
    }
    /* The hotbar, its chosen place framed: tap a place to choose it, or drop a thing on it. */
    float slot = tap * s, gap = 3 * s, hx = px + (pw - HOTBAR * slot - (HOTBAR - 1) * gap) / 2, hy = py + pad + tap * s + 5 * s;
    static int dragging = -1; /* the thing a finger carries toward the hotbar */
    int dropped_on = -1;
    for (int h = 0; h < HOTBAR; h++) {
        float x = hx + h * (slot + gap);
        int under = dragging >= 0 && ui_finger.x >= x && ui_finger.x < x + slot && ui_finger.y >= hy && ui_finger.y < hy + slot;
        ui_rect(x, hy, slot, slot, under ? 0xFF4A6A8A : 0xFF20242B);
        if (hotbar[h] >= 0 && hotbar[h] < PALETTE_SIZE && thing_count(hotbar[h]) > 0) ui_icon(x + 4 * s, hy + 4 * s, slot - 8 * s, hotbar[h]);
        ui_frame_rect(x, hy, slot, slot, h == hot_sel ? 2 * s : s, h == hot_sel ? 0xFFFFFFFF : 0x40FFFFFF);
        if (pointer_in(x, hy, slot, slot) && in->clicks) hot_sel = h;
        if (under && ui_finger.released) dropped_on = h;
    }
    for (int k = 0; k < HOTBAR; k++)
        if (key_down(BLOCKS_KEY_HOTBAR_1 + k)) hot_sel = k;
    float gx = px + pad, gy = hy + slot + 6 * s, gw = pw - 2 * pad, gh = py + ph - pad - 13 * s - gy;

    if (inv_tab == 0) {
        float cell = tap * s + 4 * s;
        int cols = (int)(gw / cell);
        if (cols < 4) cols = 4;
        gx = px + (pw - cols * cell) / 2;
        int shown[MAX_PALETTE], n = 0;
        for (int p = 0; p < PALETTE_SIZE; p++)
            if (creative ? thing_kind(p) == THING_BLOCK : thing_count(p) > 0) shown[n++] = p;
        if (!n) ui_wrapped(px + 20 * s, gy + gh / 3, pw - 40 * s, s, 0xFFB0B8C8, T(STR_blocks_inventory_empty), 1);
        int rows = (n + cols - 1) / cols;
        if (pointer_in(gx, gy, cols * cell, gh) && in->wheel && dragging < 0) things_scroll -= in->wheel * cell;
        things_scroll = fmaxf(0, fminf(things_scroll, fmaxf(0, rows * cell - gh)));
        static int about = -1; /* the thing last pointed at or tapped: its name below */
        for (int i = 0; i < n; i++) {
            float x = gx + (i % cols) * cell, y = gy + (i / cols) * cell - things_scroll;
            if (y < gy - 1 || y + cell > gy + gh + 1) continue;
            int p = shown[i], hover = pointer_in(x, y, cell - 4 * s, cell - 4 * s);
            ui_rect(x, y, cell - 4 * s, cell - 4 * s, hover || dragging == p ? 0xFF3A4556 : 0xFF2A2F38);
            ui_icon(x + 5 * s, y + 4 * s, cell - 14 * s, p);
            if (!creative) {
                char count[8];
                snprintf(count, sizeof count, "%d", thing_count(p));
                ui_label(x + cell - 6 * s - ui_text_width(count, small), y + cell - 15 * s, small, 0xFFFFFFFF, count);
            }
            for (int h = 0; h < HOTBAR; h++)
                if (hotbar[h] == p) ui_frame_rect(x, y, cell - 4 * s, cell - 4 * s, s, h == hot_sel ? 0xFFFFFFFF : 0x80FFFFFF);
            if (hover && !ui_touch()) about = p;
            if (hover && in->clicks) {
                about = p;
                assign_hotbar(p);
            }
            /* A finger that came down on it and moved carries it. */
            if (ui_touch() && ui_finger.held && dragging < 0 && ui_finger.travel > 10 * s && thing_usable(p) &&
                ui_finger.sx >= x && ui_finger.sx < x + cell && ui_finger.sy >= y && ui_finger.sy < y + cell) {
                dragging = p;
                about = p;
            }
        }
        if (dragging >= 0 && dropped_on >= 0) {
            hot_sel = dropped_on;
            assign_hotbar(dragging);
        }
        if (dragging >= 0 && ui_finger.held) {
            float d = tap * s;
            ui_icon(ui_finger.x - d / 2, ui_finger.y - d / 2, d, dragging);
        } else dragging = -1;
        int found = 0;
        for (int i = 0; i < n; i++) found |= shown[i] == about;
        const char* line = T(ui_touch() ? STR_blocks_items_hint_touch : STR_blocks_inventory_hint);
        char text[200];
        if (found) {
            static const int kinds[] = {STR_blocks_kind_block, STR_blocks_kind_material, STR_blocks_kind_tool,
                                        STR_blocks_kind_food, STR_blocks_kind_clothing};
            int kind = thing_kind(about);
            snprintf(text, sizeof text, T(STR_blocks_thing_about), thing_label(about), T(kinds[kind >= 0 && kind <= 4 ? kind : 1]));
            line = text;
        }
        ui_text(px + pad, py + ph - pad - 10 * s, small, found ? 0xFFDDDDDD : 0xFF9AA4B4, line);
        return;
    }
    dragging = -1;

    /* Where things are made: by hand, and the workstation used, each a tab. */
    static const int places[6] = {STR_blocks_place_hand, STR_blocks_place_campfire, STR_blocks_place_kiln, STR_blocks_place_stove,
                                  STR_blocks_place_lab, STR_blocks_place_workbench};
    int shown[2] = {STATION_PLACE_HAND, screen_at_place}, place_count = screen_at_place > STATION_PLACE_HAND ? 2 : 1;
    if (recipe_place != STATION_PLACE_HAND && (place_count < 2 || recipe_place != screen_at_place)) recipe_place = STATION_PLACE_HAND;
    float qx = gx;
    for (int i = 0; i < place_count; i++) {
        int q = shown[i], ready = 0;
        for (int r = 0; r < recipe_count && !ready; r++)
            ready = recipe_place_of(&recipes[r]) == q && recipe_known(io, &recipes[r]) && recipe_can(io, &recipes[r]);
        float qw = ui_text_width(T(places[q]), s) + (ready ? 30 : 20) * s;
        if (q == recipe_place) ui_rect(qx, gy, qw, tap * s, 0xFF4A6A8A);
        if (ui_button(qx, gy, qw, tap * s, q == recipe_place ? "" : T(places[q]), 1)) recipe_place = q;
        if (q == recipe_place) ui_label(qx + 10 * s, gy + (tap - 8) * s / 2, s, 0xFFFFFFFF, T(places[q]));
        if (ready) ui_rect(qx + qw - 12 * s, gy + (tap - 5) * s / 2, 5 * s, 5 * s, 0xFF7BC96F);
        qx += qw + 4 * s;
    }
    /* Whether the workstation of this tab is near: what can be made here depends on it. */
    int bit = place_near_bit(recipe_place);
    if (bit) {
        char line[160];
        int near = io->survival_flags & bit, block = place_station_block(recipe_place), bp = block >= 0 ? palette_index(block) : -1;
        if (near) snprintf(line, sizeof line, "%s: %s", T(places[recipe_place]), T(STR_blocks_place_near));
        else if (bp >= 0) snprintf(line, sizeof line, T(STR_blocks_recipe_go_near), thing_label(bp));
        else snprintf(line, sizeof line, "%s", T(STR_blocks_recipe_go_machine));
        ui_text(qx + 8 * s, gy + (tap - 7) * s / 2, small, near ? 0xFF7BC96F : 0xFFFFC07A, line);
    }
    gy += tap * s + 5 * s;
    gh = py + ph - pad - gy;
    int order[MAX_RECIPES], n = 0;
    for (int pass = 0; pass < 2; pass++) /* what can be made now first */
        for (int r = 0; r < recipe_count; r++)
            if (recipe_place_of(&recipes[r]) == recipe_place && recipe_known(io, &recipes[r]) && recipe_can(io, &recipes[r]) == !pass)
                order[n++] = r;
    float row = (tap + 7) * s, icon = fminf(tap - 10, 24) * s;
    if (!n) ui_text(gx + 4 * s, gy + 6 * s, s, 0xFFB0B8C8, T(STR_blocks_place_empty));
    if (pointer_in(gx, gy, gw, gh) && in->wheel) recipes_scroll -= in->wheel * row;
    recipes_scroll = fmaxf(0, fminf(recipes_scroll, fmaxf(0, n * row - gh)));
    for (int i = 0; i < n; i++) {
        float y = gy + i * row - recipes_scroll;
        if (y < gy - 1 || y + row > gy + gh + 1) continue;
        const UiRecipe* rc = &recipes[order[i]];
        int can = recipe_can(io, rc);
        ui_rect(gx, y, gw, row - 3 * s, can ? 0xFF2A3A2E : 0xFF262A32);
        /* What goes in, each with how much is had of it, then what comes out. */
        float x = gx + 5 * s, line1 = y + 4 * s, iy = y + (row - 3 * s - icon) / 2;
        char text[160];
        for (int k = 0; k < 2; k++) {
            if (rc->input[k] < 0) continue;
            int had = base_thing_count(io, rc->input[k]);
            ui_icon(x, iy, icon, rc->input[k]);
            x += icon + 4 * s;
            snprintf(text, sizeof text, "%d %s", rc->amount[k], thing_label(rc->input[k]));
            float w1 = ui_text(x, line1, s, 0xFFFFFFFF, text);
            snprintf(text, sizeof text, T(STR_blocks_recipe_have), had, rc->amount[k]);
            float w2 = ui_text(x, line1 + 12 * s, small, had >= rc->amount[k] ? 0xFF7BC96F : 0xFFFF8A8A, text);
            x += fmaxf(w1, w2) + 10 * s;
        }
        if (rc->tool >= 0) { /* the tool, kept */
            int has = thing_count(rc->tool) > 0;
            ui_icon(x, iy, icon, rc->tool);
            x += icon + 4 * s;
            float w1 = ui_text(x, line1, s, 0xFFFFFFFF, thing_label(rc->tool));
            snprintf(text, sizeof text, T(STR_blocks_recipe_have), has, 1);
            float w2 = ui_text(x, line1 + 12 * s, small, has ? 0xFF7BC96F : 0xFFFF8A8A, text);
            x += fmaxf(w1, w2) + 10 * s;
        }
        x += ui_text(x, y + (row - 3 * s) / 2 - 4 * s, s, 0xFFB0B8C8, T(STR_blocks_recipe_arrow)) + 8 * s;
        ui_icon(x, iy, icon, rc->output);
        x += icon + 4 * s;
        snprintf(text, sizeof text, "%d %s", rc->count, thing_label(rc->output));
        ui_text(x, line1, s, can ? 0xFFFFFFFF : 0xFFC8C8C8, text);
        /* What it lacks, in words: things and tools, or being near the place. */
        char missing[160] = "";
        for (int k = 0; k < 2; k++) {
            if (rc->input[k] < 0) continue;
            int lack = rc->amount[k] - base_thing_count(io, rc->input[k]);
            if (lack <= 0) continue;
            size_t used = strlen(missing);
            snprintf(missing + used, sizeof missing - used, "%s%d %s", used ? ", " : "", lack, thing_label(rc->input[k]));
        }
        if (rc->tool >= 0 && thing_count(rc->tool) <= 0) {
            size_t used = strlen(missing);
            snprintf(missing + used, sizeof missing - used, "%s%s", used ? ", " : "", thing_label(rc->tool));
        }
        if (missing[0]) snprintf(text, sizeof text, T(STR_blocks_recipe_missing), missing);
        else if (!can && rc->machine) snprintf(text, sizeof text, "%s", T(STR_blocks_recipe_go_machine));
        else if (!can) snprintf(text, sizeof text, T(STR_blocks_recipe_go_near), thing_label(rc->station));
        else text[0] = 0;
        if (text[0]) ui_text(x, line1 + 12 * s, small, missing[0] ? 0xFFFF8A8A : 0xFFFFC07A, text);
        /* The button that makes it. */
        float bw = ui_text_width(T(STR_blocks_recipe_make), s) + 24 * s, bh = tap * s;
        if (ui_button(gx + gw - bw - 5 * s, y + (row - 3 * s - bh) / 2, bw, bh, T(STR_blocks_recipe_make), can)) ask_craft(io, rc);
    }
}

/* Asks the host for a setting of the open portal (SharedIo.portal_ask). */
static void ask_portal(SharedIo* io, int what, int value) {
    static int seq;
    seq = (seq % 0xFFFF) + 1;
    io->portal_ask = (int32_t)((uint32_t)seq << 16 | (uint32_t)(what & 0xFF) << 8 | (uint32_t)(value & 0xFF));
}

/* One of the player's portals, open: its name, colour, who goes through,
 * where it leads; going through it. What changes is asked of the host. */
static void draw_portal(SharedIo* io) {
    float s = ui_s, tap = ui_tap(), small = ui_small();
    int i = screen_portal;
    if (i < 0 || i >= MAX_PORTALS || !portals[i].used || portals[i].owner != me->id) {
        open_screen(SCR_NONE, io);
        return;
    }
    const Portal* p = &portals[i];
    float pw = fminf(ui_w - 16.0f * s, 480.0f * s), ph = fminf(ui_h - 12.0f * s, 300.0f * s);
    float px = (ui_w - pw) / 2, py = (ui_h - ph) / 2, x = px + 10 * s, y = py + 8 * s, w = pw - 20 * s, bh = tap * s;
    ui_rect(0, 0, ui_w, ui_h, 0x8C000000);
    ui_panel(px, py, pw, ph);
    ui_rect(x, y + s, 10 * s, 10 * s, portal_colours[p->colour & 7]);
    ui_text(x + 14 * s, y, s, 0xFFFFFFFF, p->name);
    float close_w = ui_text_width(T(STR_blocks_close), s) + 20 * s;
    if (ui_button(px + pw - close_w - 6 * s, py + 6 * s, close_w, bh, T(STR_blocks_close), 1) ||
        (!screen_opened && key_down(BLOCKS_KEY_MENU))) {
        open_screen(SCR_NONE, io);
        return;
    }
    y += bh + 2 * s;
    /* Its name: written here, kept by the host. */
    float lw = 90 * s, rw = ui_text_width(T(STR_blocks_portal_rename), s) + 20 * s;
    ui_text(x, y + (bh - 8 * s) / 2, small, 0xFFB0B8C8, T(STR_blocks_portal_name));
    ui_field(x + lw, y, w - lw - rw - 4 * s, bh, portal_name_edit, sizeof portal_name_edit, 0);
    if (ui_button(x + w - rw, y, rw, bh, T(STR_blocks_portal_rename), portal_name_edit[0] && strcmp(portal_name_edit, p->name)))
        chat_send(SAY_PORTAL_NAME, portal_name_edit);
    y += bh + 4 * s;
    /* Its colour. */
    ui_text(x, y + (bh - 8 * s) / 2, small, 0xFFB0B8C8, T(STR_blocks_portal_colour));
    for (int c = 0; c < PORTAL_COLOURS; c++) {
        float cx = x + lw + c * (bh + 3 * s);
        if (ui_button(cx, y, bh, bh, "", 1)) ask_portal(io, PORTAL_ASK_COLOUR, c);
        ui_rect(cx + 5 * s, y + 5 * s, bh - 10 * s, bh - 10 * s, portal_colours[c]);
        if (c == p->colour) ui_frame_rect(cx, y, bh, bh, 2 * s, 0xFFFFFFFF);
    }
    y += bh + 4 * s;
    /* Who goes through. */
    static const int accesses[ACCESSES] = {STR_blocks_portal_access_owner, STR_blocks_portal_access_group, STR_blocks_portal_access_all,
                                            STR_blocks_portal_access_friends};
    ui_text(x, y + (bh - 8 * s) / 2, small, 0xFFB0B8C8, T(STR_blocks_portal_access));
    float ax = x + lw;
    for (int a = 0; a < ACCESSES; a++) {
        float aw = ui_text_width(T(accesses[a]), s) + 20 * s;
        if (a == p->access) ui_rect(ax, y, aw, bh, 0xFF4A6A8A);
        if (ui_button(ax, y, aw, bh, T(accesses[a]), a != p->access)) ask_portal(io, PORTAL_ASK_ACCESS, a);
        if (a == p->access) ui_label(ax + 10 * s, y + (bh - 8 * s) / 2, s, 0xFFFFFFFF, T(accesses[a]));
        ax += aw + 3 * s;
    }
    y += bh + 4 * s;
    /* Where it leads: the Antessala, or straight to another of the player's portals. */
    ui_text(x, y + (bh - 8 * s) / 2, small, 0xFFB0B8C8, T(STR_blocks_portal_target));
    float tx = x + lw, ty = y;
    int antes = ante_count(me->id); /* each of the player's Antessalas (PORTAL_ASK_ANTE_AT + n), then their other portals */
    char ante_label[48];
    for (int t = -antes; t < MAX_PORTALS; t++) {
        if (t >= 0 && (t == i || !portals[t].used || portals[t].owner != me->id)) continue;
        int n = t + antes; /* which Antessala, for t < 0: the first first */
        snprintf(ante_label, sizeof ante_label, T(STR_blocks_portal_target_ante_n), n + 1);
        const char* label = t >= 0 ? portals[t].name : antes > 1 ? ante_label : T(STR_blocks_portal_target_ante);
        int chosen = t < 0 ? !p->target[0] && p->antessala == n : !strncmp(p->target, portals[t].name, PORTAL_NAME);
        float tw = ui_text_width(label, s) + 20 * s;
        if (tx + tw > x + w) tx = x + lw, ty += bh + 3 * s;
        if (ty + bh > py + ph - bh - 12 * s) break; /* no room for more */
        if (chosen) ui_rect(tx, ty, tw, bh, 0xFF4A6A8A);
        if (ui_button(tx, ty, tw, bh, label, !chosen)) ask_portal(io, PORTAL_ASK_TARGET, t < 0 ? PORTAL_ASK_ANTE_AT + n : t + 1);
        if (chosen) ui_label(tx + 10 * s, ty + (bh - 8 * s) / 2, s, 0xFFFFFFFF, label);
        tx += tw + 3 * s;
    }
    /* Through it. */
    float gw = ui_text_width(T(STR_blocks_portal_go), s) + 30 * s;
    if (ui_button(px + pw - gw - 10 * s, py + ph - bh - 8 * s, gw, bh, T(STR_blocks_portal_go), 1)) {
        ask_portal(io, PORTAL_ASK_GO, 0);
        screen = SCR_NONE; /* the host closes it as it goes */
        screen_opened = 1;
    }
}

static void draw_menu(SharedIo* io) {
    float s = ui_s;
    float bw = 120 * s, bh = ui_bh(16) * s, gap = 4 * s;
    int notes = __builtin_popcount((unsigned)io->notes_found);
    int others = seats_used() > 1; /* a game played together: the group's screen */
    int packs = (client.open ? net_pack.count : host.open ? texture_pack_count : 0) > 0; /* texture packs to choose from, playing together */
    /* Where the platform can start the game again (the PC): hosting this
     * world, or joining someone; joined, back to one's own world. */
    int can_restart = in && in->can_restart, joined = client.open;
    int buttons = (notes ? 4 : 3) + others + packs + (can_restart ? (joined ? 1 : 2) : 0);
    float ph = 26 * s + buttons * (bh + gap), pw = bw + 24 * s;
    float px = (ui_w - pw) / 2, py = (ui_h - ph) / 2, x = px + 12 * s, y = py + 22 * s;
    ui_rect(0, 0, ui_w, ui_h, 0x99000000);
    ui_panel(px, py, pw, ph);
    ui_text(px + (pw - ui_text_width(T(STR_blocks_paused), s)) / 2, py + 8 * s, s, 0xFFFFFFFF, T(STR_blocks_paused));
    if (ui_button(x, y, bw, bh, T(STR_blocks_resume), 1) || (!screen_opened && key_down(BLOCKS_KEY_MENU))) open_screen(SCR_NONE, io);
    y += bh + gap;
    if (ui_button(x, y, bw, bh, T(STR_blocks_settings), 1)) open_screen(SCR_SETTINGS, io);
    y += bh + gap;
    if (notes) {
        char label[64];
        snprintf(label, sizeof label, T(STR_blocks_notes), notes, UI_NOTES);
        if (ui_button(x, y, bw, bh, label, 1)) open_screen(SCR_NOTES, io);
        y += bh + gap;
    }
    if (others) {
        if (ui_button(x, y, bw, bh, T(STR_blocks_group), 1)) open_screen(SCR_GROUP, io);
        y += bh + gap;
    }
    if (packs) {
        if (ui_button(x, y, bw, bh, T(STR_blocks_textures), 1)) open_screen(SCR_PACKS, io);
        y += bh + gap;
    }
    if (can_restart && !joined) {
        if (ui_button(x, y, bw, bh, T(STR_blocks_host), 1)) open_screen(SCR_HOST, io);
        y += bh + gap;
        if (ui_button(x, y, bw, bh, T(STR_blocks_join), 1)) open_screen(SCR_JOIN, io);
        y += bh + gap;
    } else if (can_restart && joined) {
        if (ui_button(x, y, bw, bh, T(STR_blocks_back_home), 1) && platform_out()) {
            platform_out()->restart = RESTART_ALONE;
            io->quit = 1;
        }
        y += bh + gap;
    }
    /* On the PC, leaving goes back to the start screen (title.c), where the worlds are. */
    int to_title = can_restart && getenv("WARDLIGHT_WORLDS");
    if (ui_button(x, y, bw, bh, T(to_title ? STR_blocks_title_to_title : STR_blocks_save_and_exit), 1)) {
        if (to_title && platform_out()) platform_out()->restart = RESTART_TITLE;
        io->quit = 1;
    }
}

/* Playing together, on the PC: open this world to others (the game starts
 * again, hosting), or, hosting, the code they join by and how many play. */
static void draw_host(SharedIo* io) {
    static char address[16], code[NET_INVITE];
    static int has_address;
    float s = ui_s;
    float pw = 280 * s < ui_w - 16 * s ? 280 * s : ui_w - 16 * s, bw = 110 * s, bh = 16 * s;
    float ph = (host.open ? 150 : 120) * s, px = (ui_w - pw) / 2, py = (ui_h - ph) / 2, x = px + 10 * s, y = py + 22 * s;
    char line[160];
    ui_rect(0, 0, ui_w, ui_h, 0x99000000);
    ui_panel(px, py, pw, ph);
    ui_text(px + (pw - ui_text_width(T(STR_blocks_host), s)) / 2, py + 8 * s, s, 0xFFFFFFFF, T(STR_blocks_host));
    if (host.open) {
        if (!host_ready) { /* found once when the screen opens: it asks the system */
            has_address = net_local_address(address) && net_invite_make(address, host.port, code);
            host_ready = 1;
        }
        ui_text(x, y, s, 0xFFB8B8B8, T(STR_blocks_host_on));
        y += 14 * s;
        if (has_address) {
            ui_text(x, y, s * 2, 0xFF9FE8FF, code);
            y += 20 * s;
            snprintf(line, sizeof line, "%s:%d", address, host.port);
            ui_text(x, y, s, 0xFFB8B8B8, line);
        } else {
            ui_text(x, y, s, 0xFFFF9080, T(STR_blocks_host_no_address));
        }
        y += 16 * s;
        snprintf(line, sizeof line, T(STR_blocks_host_players), seats_used(), host.limit ? host.limit : MAX_PLAYERS);
        if (host.secret.set) snprintf(line + strlen(line), sizeof line - strlen(line), " · %s", T(STR_blocks_join_game_password));
        ui_text(x, y, s, 0xFFFFFFFF, line);
        y = py + ph - bh - 8 * s;
        if (ui_button(x, y, bw, bh, T(STR_blocks_host_stop), 1) && platform_out()) {
            platform_out()->restart = RESTART_ALONE;
            io->quit = 1;
        }
    } else {
        ui_text(x, y, s, 0xFFB8B8B8, T(STR_blocks_host_pc));
        y += 16 * s;
        ui_text(x, y, s, 0xFFFFFFFF, T(STR_blocks_host_password));
        y += 11 * s;
        ui_field(x, y, pw - 20 * s, 14 * s, host_password, sizeof host_password, 1);
        y = py + ph - bh - 8 * s;
        if (ui_button(x, y, bw, bh, T(STR_blocks_host_start), 1) && platform_out()) {
            platform_out()->restart = RESTART_HOST;
            snprintf(platform_out()->restart_password, sizeof platform_out()->restart_password, "%s", host_password);
            memset(host_password, 0, sizeof host_password);
            io->quit = 1;
        }
    }
    if (ui_button(px + pw - bw - 10 * s, y, bw, bh, T(STR_blocks_back), 1) || (!screen_opened && key_down(BLOCKS_KEY_MENU)))
        open_screen(SCR_MENU, io);
}

/* Joining someone, on the PC: the games heard of on this network (lan.c),
 * or a code or an address typed, and a password if the game asks one. */
static void draw_join(SharedIo* io) {
    static LanGame games[LAN_GAMES];
    float s = ui_s;
    int n = 0;
    if (lan_hear_start()) n = lan_hear(games);
    int listed = n > 4 ? 4 : n;
    float pw = 340 * s < ui_w - 16 * s ? 340 * s : ui_w - 16 * s, bw = 90 * s, bh = 16 * s, rh = 14 * s;
    float ph = (140 + (listed ? listed * 26 : 16)) * s, px = (ui_w - pw) / 2, py = (ui_h - ph) / 2, x = px + 10 * s, y = py + 22 * s;
    char line[200], clean[96];
    ui_rect(0, 0, ui_w, ui_h, 0x99000000);
    ui_panel(px, py, pw, ph);
    ui_text(px + (pw - ui_text_width(T(STR_blocks_join), s)) / 2, py + 8 * s, s, 0xFFFFFFFF, T(STR_blocks_join));
    int ok = net_address_clean(join_address, clean, sizeof clean);
    /* Typing, Enter joins (not the button that has the focus). */
    int join_now = field_focus >= 0 && confirm_pressed && ok;
    if (field_focus >= 0) confirm_pressed = 0;
    ui_text(x, y, s, 0xFFB8B8B8, T(STR_blocks_join_found));
    y += 11 * s;
    if (!n) {
        ui_text(x, y + 3 * s, s, 0xFF8A8A8A, T(STR_blocks_join_looking));
        y += 16 * s;
    }
    for (int i = 0; i < listed; i++, y += 26 * s) { /* a click fills the address */
        float rw = pw - 20 * s;
        snprintf(line, sizeof line, T(STR_blocks_join_game), games[i].world[0] ? games[i].world : "?",
                 games[i].host[0] ? games[i].host : "?", games[i].players, games[i].limit);
        ui_fit(line, rw - 8 * s);
        char more[120] = "";
        if (games[i].password) snprintf(more, sizeof more, "%s", T(STR_blocks_join_game_password));
        if (!games[i].joinable)
            snprintf(more + strlen(more), sizeof more - strlen(more), "%s%s", more[0] ? " · " : "", T(STR_blocks_join_game_other_version));
        ui_fit(more, rw - 8 * s);
        if (ui_button(x, y, rw, 24 * s, "", games[i].joinable)) {
            snprintf(join_address, sizeof join_address, "%.16s:%d", games[i].address, games[i].port);
            field_focus = 1; /* the password next */
        }
        ui_text(x + 4 * s, y + 3 * s, s, games[i].joinable ? 0xFFFFFFFF : 0xFF8A8A8A, line);
        if (more[0]) ui_text(x + 4 * s, y + 13 * s, s, games[i].password ? 0xFFFFE08A : 0xFF8A8A8A, more);
    }
    y += 4 * s;
    ui_text(x, y, s, 0xFFFFFFFF, T(STR_blocks_join_address));
    y += 11 * s;
    ui_field(x, y, pw - 20 * s, rh, join_address, sizeof join_address, 0);
    y += rh + 4 * s;
    ui_text(x, y, s, 0xFFFFFFFF, T(STR_blocks_join_password));
    y += 11 * s;
    ui_field(x, y, pw - 20 * s, rh, join_password, sizeof join_password, 1);
    ok = net_address_clean(join_address, clean, sizeof clean);
    y = py + ph - bh - 8 * s;
    PlatformInput* out = platform_out();
    if ((ui_button(x, y, bw, bh, T(STR_blocks_join_start), ok) || join_now) && out) {
        snprintf(join_address, sizeof join_address, "%.79s", clean);
        save_settings(io); /* the address is remembered; the password never */
        out->restart = RESTART_JOIN;
        snprintf(out->restart_address, sizeof out->restart_address, "%.79s", clean);
        snprintf(out->restart_password, sizeof out->restart_password, "%s", join_password);
        memset(join_password, 0, sizeof join_password);
        io->quit = 1;
    }
    if (ui_button(px + pw - bw - 10 * s, y, bw, bh, T(STR_blocks_back), 1) || (!screen_opened && key_down(BLOCKS_KEY_MENU)))
        open_screen(SCR_MENU, io);
}

/* What the player asks about their group goes to the rules through SharedIo (GROUP_ASK_*). */
static void group_ask(SharedIo* io, int what, int seat) {
    io->group_ask = what | seat << 8;
    io->group_asks++;
}

/* The group: who is in it, who else plays (to invite, for whoever leads or
 * is alone), an invitation waiting, and leaving. */
static void draw_group(SharedIo* io) {
    static int page; /* with more players than fit, the list goes a page at a time */
    float s = ui_s;
    int mine = (int)(me - seats) + 1, lead = !me->group || me->group == mine;
    float bw = 62 * s, bh = ui_bh(14) * s, gap = 3 * s, pw = 300 * s < ui_w - 16 * s ? 300 * s : ui_w - 16 * s;
    int asks = me->group_ask ? 2 : 0, players = seats_used();
    int fit = (int)((ui_h - 8 * s - (44 + 22) * s) / (bh + gap)) - asks;
    if (fit < 1) fit = 1;
    int pages = (players + fit - 1) / fit;
    if (page >= pages) page = pages > 0 ? pages - 1 : 0;
    int rows = (players < fit ? players : fit) + asks;
    float ph = fminf(ui_h - 8 * s, (44 + 22) * s + rows * (bh + gap));
    float px = (ui_w - pw) / 2, py = (ui_h - ph) / 2, x = px + 10 * s, y = py + 22 * s;
    char line[PLAYER_NAME + 96];
    ui_rect(0, 0, ui_w, ui_h, 0x99000000);
    ui_panel(px, py, pw, ph);
    ui_text(px + (pw - ui_text_width(T(STR_blocks_group), s)) / 2, py + 8 * s, s, 0xFFFFFFFF, T(STR_blocks_group));
    if (pages > 1) {
        float sb = 14 * s;
        if (ui_button(px + 6 * s, py + 4 * s, sb, sb, "<", page > 0)) page--;
        if (ui_button(px + pw - 6 * s - sb, py + 4 * s, sb, sb, ">", page < pages - 1)) page++;
    }
    if (me->group_ask >= 1 && me->group_ask <= MAX_PLAYERS) { /* someone asks them in */
        snprintf(line, sizeof line, T(STR_blocks_group_from), seats[me->group_ask - 1].name);
        ui_text(x, y + 3 * s, s, 0xFF9FE8FF, line);
        y += bh + gap;
        if (ui_button(x, y, bw, bh, T(STR_blocks_group_accept), 1)) group_ask(io, GROUP_ASK_ACCEPT, 0);
        if (ui_button(x + bw + gap, y, bw, bh, T(STR_blocks_group_decline), 1)) group_ask(io, GROUP_ASK_DECLINE, 0);
        y += bh + gap;
    }
    for (int i = 0, k = -1; i < MAX_PLAYERS; i++) {
        const Seat* other = &seats[i];
        if (!other->used || ++k < page * fit || k >= (page + 1) * fit) continue;
        int with_me = same_group(me, other), leads = other->group == i + 1;
        snprintf(line, sizeof line, "%s%s", other->name[0] ? other->name : "?", leads ? " *" : "");
        ui_text(x, y + 3 * s, s, with_me ? 0xFFA8F0A0 : 0xFFFFFFFF, line);
        const char* state = other == me ? T(me->group && me->group_stays ? STR_blocks_group_you_stay : STR_blocks_group_you)
                          : with_me ? T(other->group_stays ? STR_blocks_group_staying : STR_blocks_group_with_you)
                          : other->group ? T(STR_blocks_group_other) : other->group_ask == mine ? T(STR_blocks_group_waiting) : NULL;
        if (state) ui_text(px + pw - 10 * s - ui_text_width(state, s), y + 3 * s, s, 0xFFB8B8B8, state);
        else if (ui_button(px + pw - 10 * s - bw, y, bw, bh, T(STR_blocks_group_invite), lead && group_players(me) < group_limit))
            group_ask(io, GROUP_ASK_INVITE, i);
        y += bh + gap;
    }
    y += 4 * s;
    if (ui_button(x, y, bw, bh, T(STR_blocks_group_leave), me->group != 0)) group_ask(io, GROUP_ASK_LEAVE, 0);
    /* Staying when the group goes (through a portal, down into a laboratory), and going with it again. */
    if (ui_button(x + bw + gap, y, bw, bh, T(me->group_stays ? STR_blocks_group_go : STR_blocks_group_stay), me->group != 0))
        group_ask(io, me->group_stays ? GROUP_ASK_GO : GROUP_ASK_STAY, 0);
    if (ui_button(px + pw - 10 * s - bw, y, bw, bh, T(STR_blocks_back), 1) || (!screen_opened && key_down(BLOCKS_KEY_MENU)))
        open_screen(SCR_MENU, io);
    /* What a group is for, while the other side takes the world's place. */
    ui_text(x, y + bh + 5 * s, s, 0xFFB8B8B8, T(STR_blocks_group_hint));
}

/* What the player asks of the texture packs goes to the game through SharedIo, as from the app. */
static void packs_ask(SharedIo* io, int choice, int lock) {
    io->pack_ask = choice + (lock && choice > 0 ? TEXPACK_ASK_LOCK : 0);
    io->pack_asks++;
}

/* The texture packs, playing together: the game's own textures or one of
 * the world's packs (the host's, when joined), and for the host, showing
 * one to everyone. */
static void draw_packs(SharedIo* io) {
    static uint8_t view[PACKS_VIEW_SIZE];
    net_packs_view(view);
    int count = view[1], shown = view[2], locked = view[3], state = view[4], hosting = view[5] == 1, asked = view[6];
    int may = count && (!locked || hosting);
    float s = ui_s, bh = ui_bh(14) * s, gap = 3 * s, pw = 320 * s < ui_w - 16 * s ? 320 * s : ui_w - 16 * s, bw = 62 * s;
    int notes = (locked && !hosting) + (state != 0) + hosting;
    float ph = fminf(ui_h - 8 * s, (44 + 46) * s + (count + 1 + notes) * (bh + gap));
    float px = (ui_w - pw) / 2, py = (ui_h - ph) / 2, x = px + 10 * s, y = py + 22 * s, rw = pw - 20 * s;
    char line[160];
    ui_rect(0, 0, ui_w, ui_h, 0x99000000);
    ui_panel(px, py, pw, ph);
    ui_text(px + (pw - ui_text_width(T(STR_blocks_textures), s)) / 2, py + 8 * s, s, 0xFFFFFFFF, T(STR_blocks_textures));
    if (locked && !hosting) {
        snprintf(line, sizeof line, "%s", T(STR_blocks_textures_locked));
        ui_fit(line, rw);
        ui_text(x, y + 3 * s, s, 0xFFFFE08A, line);
        y += bh + gap;
    }
    if (state) {
        snprintf(line, sizeof line, "%s", T(state == 1 ? STR_blocks_textures_coming : STR_blocks_textures_refused));
        ui_fit(line, rw);
        ui_text(x, y + 3 * s, s, state == 1 ? 0xFFB8B8B8 : 0xFFFF9A8A, line);
        y += bh + gap;
    }
    for (int i = 0; i <= count && y + bh < py + ph - bh - 32 * s; i++, y += bh + gap) {
        if (!i) snprintf(line, sizeof line, "%s", T(STR_blocks_textures_game));
        else {
            const NetPackEntry* e = (const NetPackEntry*)(view + PACKS_VIEW_HEAD) + (i - 1);
            NetPackEntry copy;
            memcpy(&copy, e, sizeof copy);
            copy.name[sizeof copy.name - 1] = copy.author[sizeof copy.author - 1] = 0;
            snprintf(line, sizeof line, T(STR_blocks_textures_pack), copy.name[0] ? copy.name : "?", copy.author[0] ? copy.author : "?",
                     (int)copy.textures, (int)copy.resolution);
        }
        ui_fit(line, rw - 8 * s);
        int chosen = state == 1 ? asked == i : shown == i;
        if (chosen) ui_rect(x, y, rw, bh, 0xFF4A6A8A);
        if (ui_button(x, y, rw, bh, "", may && !chosen)) packs_ask(io, i, hosting && locked);
        ui_text(x + 4 * s, y + (bh - 8 * s) / 2, s, chosen ? 0xFFFFFFFF : may ? 0xFFE0E0E0 : 0xFF8A8A8A, line);
    }
    if (hosting) { /* the host: everyone sees the one shown, or each chooses */
        snprintf(line, sizeof line, "%s %s", locked ? "[x]" : "[ ]", T(STR_blocks_textures_lock));
        ui_fit(line, rw - 8 * s);
        if (ui_button(x, y, rw, bh, "", shown > 0)) packs_ask(io, shown, !locked);
        ui_text(x + 4 * s, y + (bh - 8 * s) / 2, s, shown > 0 ? 0xFFFFFFFF : 0xFF8A8A8A, line);
        y += bh + gap;
    }
    float by = py + ph - bh - 8 * s;
    snprintf(line, sizeof line, "%s", T(STR_blocks_textures_together_hint));
    ui_fit(line, rw);
    ui_text(x, by - 12 * s, ui_small(), 0xFFB8B8B8, line);
    if (ui_button(px + pw - 10 * s - bw, by, bw, bh, T(STR_blocks_back), 1) || (!screen_opened && key_down(BLOCKS_KEY_MENU)))
        open_screen(SCR_MENU, io);
}

/* One setting: its name, its value and buttons to lower and raise it. */
static int setting_row(float x, float y, float w, const char* name, const char* value) {
    float s = ui_s, bw = ui_bh(14) * s, vw = 120.0f * s, vx = x + w - bw * 2 - vw, ty = y + (bw - 8 * s) / 2;
    if (!ui_visible(y, bw)) return 0;
    ui_text(x, ty, s, 0xFFFFFFFF, name);
    int change = 0;
    if (ui_button(vx, y, bw, bw, "-", 1)) change = -1;
    float vs = ui_text_width(value, s) <= vw - 4 * s ? s : ui_small(); /* a long value in smaller letters */
    ui_text(vx + bw + (vw - ui_text_width(value, vs)) / 2, ty + (s - vs) * 4, vs, 0xFFFFE3A8, value);
    if (ui_button(vx + bw + vw, y, bw, bw, "+", 1)) change = 1;
    return change;
}

static int settings_tab; /* 0: game, 1: picture, 2: sound */

static void draw_settings(SharedIo* io) {
    float s = ui_s;
    float pw = fminf(ui_w - 20.0f * s, 400.0f * s), ph = fminf(ui_h - 10.0f * s, 234.0f * s), px = (ui_w - pw) / 2, py = (ui_h - ph) / 2;
    float x = px + 10 * s, w = pw - 20 * s, tab_h = ui_bh(15) * s, step = (ui_bh(14) + 5) * s, back_h = ui_bh(14) * s;
    static float settings_scroll;
    float top = py + 21 * s + tab_h + 7 * s, bottom = py + ph - back_h - 22 * s, y = top - settings_scroll;
    ui_rect(0, 0, ui_w, ui_h, 0x99000000);
    ui_panel(px, py, pw, ph);
    ui_text(px + 10 * s, py + 8 * s, s, 0xFFFFFFFF, T(STR_blocks_settings));
    /* The tabs: what changes play, the picture, the sound. */
    static const int tabs[3] = {STR_blocks_settings_game, STR_blocks_settings_picture, STR_blocks_settings_sound};
    float tw = w / 3;
    for (int i = 0; i < 3; i++) {
        if (i == settings_tab) ui_rect(x + i * tw, py + 21 * s, tw - 2 * s, tab_h, 0xFF4A6A8A);
        if (ui_button(x + i * tw, py + 21 * s, tw - 2 * s, tab_h, T(tabs[i]), i != settings_tab)) settings_tab = i, settings_scroll = 0;
        if (i == settings_tab) ui_label_centered(x + i * tw + (tw - 2 * s) / 2, py + 21 * s + (tab_h - 8 * s) / 2, s, 0xFFFFFFFF, T(tabs[i]));
    }
    /* The rows scroll where they do not all fit (a phone): drag them. */
    ui_clip(top, bottom);
    if (pointer_in(px, top, pw, bottom - top) && in->wheel) settings_scroll -= in->wheel * step;
    float rows_start = y;
    char v[64];
    int changed = 0, c;
    if (settings_tab == 0) {
        static const int langs[3] = {STR_blocks_setting_language_system, STR_blocks_language_pt, STR_blocks_language_en};
        snprintf(v, sizeof v, "%s", T(langs[lang_choice]));
        if ((c = setting_row(x, y, w, T(STR_blocks_language), v))) {
            lang_choice = (lang_choice + c + 3) % 3;
            apply_language();
            io->lang_chosen = lang_choice + 1; /* for the app to keep (a phone) */
            changed = 1;
        }
        y += step;
        snprintf(v, sizeof v, "%s", T(io->drop_on_break ? STR_blocks_setting_drops_ground : STR_blocks_setting_drops_bag));
        if (setting_row(x, y, w, T(STR_blocks_setting_drops), v)) {
            io->drop_on_break = !io->drop_on_break;
            changed = 1;
        }
        y += step;
        snprintf(v, sizeof v, "%s", T(io->craft_bag_first ? STR_blocks_setting_craft_bag : STR_blocks_setting_craft_chests));
        if (setting_row(x, y, w, T(STR_blocks_setting_craft), v)) {
            io->craft_bag_first = !io->craft_bag_first;
            changed = 1;
        }
        y += step;
        snprintf(v, sizeof v, "%d%%", sensitivity_percent);
        if ((c = setting_row(x, y, w, T(STR_blocks_setting_sensitivity), v))) {
            sensitivity_percent += c * 10;
            sensitivity_percent = sensitivity_percent < 30 ? 30 : sensitivity_percent > 300 ? 300 : sensitivity_percent;
            changed = 1;
        }
        y += step;
        snprintf(v, sizeof v, "%s", T(io->auto_jump ? STR_blocks_on : STR_blocks_off));
        if (setting_row(x, y, w, T(STR_blocks_setting_auto_jump), v)) {
            io->auto_jump = !io->auto_jump;
            changed = 1;
        }
        y += step;
        snprintf(v, sizeof v, "%s", T(look_invert ? STR_blocks_on : STR_blocks_off));
        if (setting_row(x, y, w, T(STR_blocks_setting_invert), v)) {
            look_invert = !look_invert;
            changed = 1;
        }
        y += step;
        snprintf(v, sizeof v, "%s", T(saw_wheel ? STR_blocks_saw_wheel_shape : STR_blocks_saw_wheel_item));
        if (setting_row(x, y, w, T(STR_blocks_setting_saw_wheel), v)) {
            saw_wheel = !saw_wheel;
            changed = 1;
        }
        y += step;
        snprintf(v, sizeof v, "%s", T(voice == 'm' ? STR_blocks_voice_male : STR_blocks_voice_female));
        if (setting_row(x, y, w, T(STR_blocks_voice), v)) {
            voice = voice == 'm' ? 'f' : 'm';
            changed = 1;
        }
        if (voice != voice_started && ui_visible(y + step - 3 * s, 10 * s)) ui_text(x, y + step - 3 * s, ui_small(), 0xFFB0B8C8, T(STR_blocks_voice_next_time));
        y += step + 4 * s;
        snprintf(v, sizeof v, "%s", T(io->tips_off ? STR_blocks_off : STR_blocks_on));
        if (setting_row(x, y, w, T(STR_blocks_setting_tips), v)) {
            io->tips_off = !io->tips_off;
            changed = 1;
        }
        y += step;
        if (ui_button(x, y, ui_text_width(T(STR_blocks_setting_tips_again), s) + 16 * s, back_h, T(STR_blocks_setting_tips_again),
                      io->tips_seen != 0)) {
            io->tips_seen = 0;
            changed = 1;
        }
        y += step;
    } else if (settings_tab == 1) {
        int bright = io->brightness_percent <= 0 ? 100 : io->brightness_percent;
        snprintf(v, sizeof v, "%d%%", bright);
        if ((c = setting_row(x, y, w, T(STR_blocks_setting_brightness), v))) {
            bright += c * 25;
            io->brightness_percent = bright < 50 ? 50 : bright > 150 ? 150 : bright;
            changed = 1;
        }
        y += step;
        if (io->view_distance <= 0) snprintf(v, sizeof v, "%s", T(STR_blocks_setting_default));
        else snprintf(v, sizeof v, "%d", io->view_distance);
        if ((c = setting_row(x, y, w, T(STR_blocks_setting_view), v))) {
            int d = io->view_distance <= 0 ? 72 : io->view_distance;
            d += c * 16;
            io->view_distance = d < 32 ? 32 : d > 160 ? 160 : d;
            changed = 1;
        }
        y += step;
        static const int fps_steps[] = {0, 30, 60, 90, 120, 144, -1};
        int fi = 0;
        while (fi < 6 && fps_steps[fi] != io->fps_setting) fi++;
        if (io->fps_setting == 0) snprintf(v, sizeof v, "%s", T(STR_blocks_setting_default));
        else if (io->fps_setting < 0) snprintf(v, sizeof v, "%s", T(STR_blocks_setting_no_limit));
        else snprintf(v, sizeof v, "%d", io->fps_setting);
        if ((c = setting_row(x, y, w, T(STR_blocks_setting_fps), v))) {
            fi = (fi + c + 7) % 7;
            io->fps_setting = fps_steps[fi];
            changed = 1;
        }
        y += step;
        snprintf(v, sizeof v, "%s", T(show_stats ? STR_blocks_on : STR_blocks_off));
        if (setting_row(x, y, w, T(STR_blocks_setting_stats), v)) {
            show_stats = !show_stats;
            changed = 1;
        }
        y += step;
        int fov = io->fov_degrees >= 50 && io->fov_degrees <= 110 ? io->fov_degrees : 70;
        snprintf(v, sizeof v, "%d", fov);
        if ((c = setting_row(x, y, w, T(STR_blocks_setting_fov), v))) {
            fov += c * 10;
            io->fov_degrees = fov < 50 ? 50 : fov > 100 ? 100 : fov;
            changed = 1;
        }
        y += step;
        snprintf(v, sizeof v, "%s", TA(STRA_blocks_hud_sizes)[hud_size]);
        if ((c = setting_row(x, y, w, T(STR_blocks_setting_hud), v))) {
            hud_size = (hud_size + c + 3) % 3;
            changed = 1;
        }
        y += step;
        snprintf(v, sizeof v, "%s", T(io->draw_options & DRAW_LAND_EDGES_OFF ? STR_blocks_off : STR_blocks_on));
        if (setting_row(x, y, w, T(STR_blocks_setting_land_edges), v)) { /* the land's edges (land_draw.c), played together */
            io->draw_options ^= DRAW_LAND_EDGES_OFF;
            changed = 1;
        }
        y += step;
        { /* the graphics quality (mesh.c): the PC has all three */
            int q = io->graphics_quality < 0 || io->graphics_quality >= GRAPHICS_LEVELS ? 0 : io->graphics_quality;
            snprintf(v, sizeof v, "%s", TA(STRA_blocks_graphics_levels)[q]);
            if ((c = setting_row(x, y, w, T(STR_blocks_setting_graphics), v))) {
                io->graphics_quality = (q + c + GRAPHICS_LEVELS) % GRAPHICS_LEVELS;
                changed = 1;
            }
            y += step;
        }
        { /* "Avançado": the look made one's own, each with what it costs; the mist only ever thicker than the rules' */
            char label[160];
            if (ui_visible(y, ui_bh(14) * ui_s)) ui_text(x, y + ui_bh(14) * ui_s * 0.3f, ui_s, 0xFFB0B8C8, T(STR_blocks_setting_advanced));
            y += step;
            int m = io->mist_more < 0 || io->mist_more > 2 ? 0 : io->mist_more;
            snprintf(label, sizeof label, "%s (%s)", T(STR_blocks_setting_mist_more), T(STR_blocks_cost_light));
            snprintf(v, sizeof v, "%s", TA(STRA_blocks_mist_more_levels)[m]);
            if ((c = setting_row(x, y, w, label, v))) {
                io->mist_more = (m + c + 3) % 3;
                changed = 1;
            }
            y += step;
            static const int glows[4] = {50, 100, 150, 200};
            int g = io->light_glow == 50 ? 0 : io->light_glow == 150 ? 2 : io->light_glow == 200 ? 3 : 1;
            snprintf(label, sizeof label, "%s (%s, %s)", T(STR_blocks_setting_glow), T(STR_blocks_cost_light), TA(STRA_blocks_graphics_levels)[GRAPHICS_FINE]);
            snprintf(v, sizeof v, "%s", TA(STRA_blocks_glow_levels)[g]);
            if ((c = setting_row(x, y, w, label, v))) {
                io->light_glow = glows[(g + c + 4) % 4];
                changed = 1;
            }
            y += step;
            int sharp = io->air_sharp == 1;
            snprintf(label, sizeof label, "%s (%s, %s)", T(STR_blocks_setting_air_sharp), T(STR_blocks_cost_heavy), TA(STRA_blocks_graphics_levels)[GRAPHICS_FINE]);
            snprintf(v, sizeof v, "%s", TA(STRA_blocks_air_sharp_levels)[sharp]);
            if (setting_row(x, y, w, label, v)) {
                io->air_sharp = !sharp;
                changed = 1;
            }
            y += step;
        }
        if (texture_pack_count > 0) { /* the world's texture packs (texpacks.c), playing alone */
            int k = io->texture_pack < 0 || io->texture_pack > texture_pack_count ? 0 : io->texture_pack;
            snprintf(v, sizeof v, "%s", k ? texture_packs[k - 1].name : T(STR_blocks_textures_game));
            if ((c = setting_row(x, y, w, T(STR_blocks_setting_textures), v))) {
                k = (k + c + texture_pack_count + 1) % (texture_pack_count + 1);
                io->texture_pack = (int8_t)k; /* the world keeps it (texpacks.c) */
                changed = 1;
            }
            y += step;
        }
    } else {
        snprintf(v, sizeof v, "%d%%", io->volume_percent);
        if ((c = setting_row(x, y, w, T(STR_blocks_setting_volume), v))) {
            io->volume_percent = io->volume_percent + c * 10 < 0 ? 0 : io->volume_percent + c * 10 > 100 ? 100 : io->volume_percent + c * 10;
            changed = 1;
        }
        y += step;
        /* Each kind of sound under the main volume. */
        static const int kinds[SOUND_KINDS] = {STR_blocks_setting_volume_ambient, STR_blocks_setting_volume_effects,
                                               STR_blocks_setting_volume_residents, STR_blocks_setting_volume_players};
        for (int k = 0; k < SOUND_KINDS; k++) {
            int up = 100 - io->sound_down[k];
            snprintf(v, sizeof v, "%d%%", up);
            if ((c = setting_row(x, y, w, T(kinds[k]), v))) {
                up = up + c * 10 < 0 ? 0 : up + c * 10 > 100 ? 100 : up + c * 10;
                io->sound_down[k] = (uint8_t)(100 - up);
                changed = 1;
            }
            y += step;
        }
        if (!ui_touch()) { /* a window: silent while another program is in front */
            snprintf(v, sizeof v, "%s", T(io->sound_flags & SOUND_MUTE_AWAY ? STR_blocks_on : STR_blocks_off));
            if (setting_row(x, y, w, T(STR_blocks_setting_mute_away), v)) {
                io->sound_flags ^= SOUND_MUTE_AWAY;
                changed = 1;
            }
            y += step;
        }
    }
    ui_unclip();
    settings_scroll = fmaxf(0, fminf(settings_scroll, (y - rows_start) - (bottom - top)));
    if (y - rows_start > bottom - top + 1) { /* a bar: there is more below, or above */
        float bar = (bottom - top) * (bottom - top) / (y - rows_start);
        ui_rect(px + pw - 4 * s, top + settings_scroll / (y - rows_start) * (bottom - top), 2 * s, bar, 0x80FFFFFF);
    }
    ui_wrapped(x, py + ph - back_h - 12 * s, pw - 100 * s, ui_small(), 0xFF8A929A, T(STR_blocks_settings_hint), 1);
    if (changed) save_settings(io);
    float bw = ui_text_width(T(STR_blocks_back), s) + 16 * s;
    if (ui_button(px + pw - bw - 10 * s, py + ph - back_h - 6 * s, bw, back_h, T(STR_blocks_back), 1) || (!screen_opened && key_down(BLOCKS_KEY_MENU)))
        open_screen(SCR_MENU, io);
}

static void draw_notes(SharedIo* io) {
    float s = ui_s;
    float pw = fminf(ui_w - 20.0f * s, 300.0f * s), ph = fminf(ui_h - 20.0f * s, 240.0f * s);
    float px = (ui_w - pw) / 2, py = (ui_h - ph) / 2, row = ui_bh(15) * s;
    static float notes_scroll;
    float top = py + 22 * s, bottom = py + ph - ui_bh(14) * s - 12 * s, y = top - notes_scroll;
    ui_rect(0, 0, ui_w, ui_h, 0x99000000);
    ui_panel(px, py, pw, ph);
    ui_text(px + 10 * s, py + 8 * s, s, 0xFFFFFFFF, T(STR_blocks_notes_title));
    if (pointer_in(px, top, pw, bottom - top) && in->wheel) notes_scroll -= in->wheel * (row + 3 * s);
    ui_clip(top, bottom);
    int listed = 0;
    for (int i = 0; i < UI_NOTES; i++) {
        if (!(io->notes_found & (1 << ui_notes[i].id))) continue;
        char label[160];
        snprintf(label, sizeof label, "%s", T(ui_notes[i].title));
        if (ui_button(px + 10 * s, y, pw - 20 * s, row, label, 1)) {
            screen_note = ui_notes[i].id;
            note_from_list = 1;
            open_screen(SCR_NOTE, io);
        }
        y += row + 3 * s;
        listed++;
    }
    ui_unclip();
    notes_scroll = fmaxf(0, fminf(notes_scroll, listed * (row + 3 * s) - (bottom - top)));
    float bw = ui_text_width(T(STR_blocks_back), s) + 16 * s;
    if (ui_button(px + pw - bw - 10 * s, py + ph - (ui_bh(14) + 6) * s, bw, ui_bh(14) * s, T(STR_blocks_back), 1) || (!screen_opened && key_down(BLOCKS_KEY_MENU)))
        open_screen(SCR_MENU, io);
}

/* "4 Tijolo + 2 Lã" from SharedIo's (palette index + 1) | count << 8 values. */
static void deal_things(char* out, size_t size, const int32_t* things, int count) {
    out[0] = 0;
    for (int i = 0; i < count; i++) {
        int p = (things[i] & 0xff) - 1, n = things[i] >> 8;
        if (p < 0 || p >= PALETTE_SIZE) continue;
        size_t len = strlen(out);
        snprintf(out + len, size - len, "%s%d %s", len ? " + " : "", n, thing_label(p));
    }
}

/* Whether the player carries what the things ask for. */
static int deal_affordable(const SharedIo* io, const int32_t* things, int count) {
    for (int i = 0; i < count; i++) {
        int p = (things[i] & 0xff) - 1, n = things[i] >> 8;
        if (p >= 0 && p < PALETTE_SIZE && !creative && IO_COUNT(io, all_counts, p) < n) return 0;
    }
    return 1;
}

/* Dealing with the survivor who spoke last: hand over what they ask for,
 * or make their trade. */
static void draw_deal(SharedIo* io) {
    float s = ui_s;
    float pw = fminf(ui_w - 20.0f * s, 300.0f * s), ph = (io->talk_who == SURVIVOR_FOLK ? 174 : 120) * s, px = (ui_w - pw) / 2, py = (ui_h - ph) / 2;
    float x = px + 10 * s, y = py + 8 * s, bw = 60 * s;
    char text[256], a[128], b[64];
    ui_rect(0, 0, ui_w, ui_h, 0x99000000);
    ui_panel(px, py, pw, ph);
    ui_text(x, y, s, 0xFFFFE3A8, talk_who);
    y += 12 * s;
    y += ui_wrapped(x, y, pw - 20 * s, ui_small(), 0xFFFFFFFF, talk_line, 1) + 8 * s;
    if (io->talk_request[0]) {
        deal_things(a, sizeof a, io->talk_request, 2);
        snprintf(text, sizeof text, T(STR_blocks_deal_ask), a);
        ui_text(x, y + 4 * s, ui_small(), 0xFFFFFFFF, text);
        if (ui_button(px + pw - bw - 10 * s, y, bw, ui_bh(14) * s, T(STR_blocks_deal_give), deal_affordable(io, io->talk_request, 2))) {
            io->deal_index = io->talk_index;
            io->deal_kind = 0;
            io->deals++;
        }
        y += 18 * s;
    }
    if (io->talk_offer[0]) {
        deal_things(a, sizeof a, io->talk_offer, 2);
        deal_things(b, sizeof b, io->talk_offer + 2, 1);
        snprintf(text, sizeof text, T(STR_blocks_deal_offer), a, b);
        ui_text(x, y + 4 * s, ui_small(), 0xFFFFFFFF, text);
        if (ui_button(px + pw - bw - 10 * s, y, bw, ui_bh(14) * s, T(STR_blocks_deal_trade), deal_affordable(io, io->talk_offer, 2))) {
            io->deal_index = io->talk_index;
            io->deal_kind = 1;
            io->deals++;
        }
        y += 18 * s;
    }
    if (io->talk_who == SURVIVOR_FOLK && !io->talk_request[0] &&
        (io->talk_kind == TALK_NEED + NEED_HYGIENE - 1 || io->talk_kind == TALK_NEED + NEED_SAFETY - 1)) { /* a work or an action they need */
        ui_text(x, y + 4 * s, ui_small(), 0xFFFFFFFF, T(STR_blocks_deal_work));
        if (ui_button(px + pw - bw - 10 * s, y, bw, ui_bh(14) * s, T(STR_blocks_deal_done), 1)) {
            io->deal_index = io->talk_index;
            io->deal_kind = 0;
            io->deals++;
        }
        y += 18 * s;
    }
    if (io->talk_who == SURVIVOR_FOLK) { /* one of the society's: some work may be asked of them */
        const char* const* jobs = TA(STRA_soc_jobs);
        ui_text(x, y + 4 * s, ui_small(), 0xFFFFFFFF, T(STR_blocks_deal_job));
        y += 16 * s;
        float jx = x, jw = (pw - 20 * s - 4 * 4 * s) / 5;
        for (int j = 0; j < 5 && jobs[j]; j++, jx += jw + 4 * s)
            if (ui_button(jx, y, jw, ui_bh(14) * s, jobs[j], 1)) {
                io->deal_index = io->talk_index;
                io->deal_kind = DEAL_JOB + 1 + j;
                io->deals++;
            }
    }
    float cw = ui_text_width(T(STR_blocks_back), s) + 16 * s;
    if (ui_button(px + pw - cw - 10 * s, py + ph - (ui_bh(14) + 6) * s, cw, ui_bh(14) * s, T(STR_blocks_back), 1) ||
        (!screen_opened && key_down(BLOCKS_KEY_MENU)))
        open_screen(SCR_NONE, io);
}

/* One side of the chest screen: a column of what it holds, a click moving
 * all of a thing across (sign: +1 into the chest, -1 out of it). */
static void chest_column(SharedIo* io, float x, float y, float w, float h, const char* title, int kinds, int limit,
                         const int16_t* counts, int sign) {
    float s = ui_s;
    char text[80];
    ui_text(x, y, s, 0xFFFFE3A8, title);
    snprintf(text, sizeof text, T(STR_blocks_bag_kinds), kinds, limit);
    ui_text(x + w - ui_text_width(text, ui_small()), y + 2 * s, ui_small(), kinds >= limit ? 0xFFFF8A8A : 0xFFB0B8C8, text);
    if (ui_touch()) { /* tiles a finger can hit, as in the bag */
        float cell = ui_tap() * s + 3 * s, cx = x, cy = y + 14 * s;
        for (int p = 0; p < PALETTE_SIZE && cy + cell <= y + h; p++) {
            if (counts[p] <= 0) continue;
            int hover = pointer_in(cx, cy, cell - 3 * s, cell - 3 * s);
            ui_rect(cx, cy, cell - 3 * s, cell - 3 * s, hover ? 0xFF3A4556 : 0xFF262A32);
            ui_icon(cx + 4 * s, cy + 3 * s, cell - 11 * s, p);
            snprintf(text, sizeof text, "%d", counts[p]);
            ui_label(cx + cell - 6 * s - ui_text_width(text, ui_small()), cy + cell - 14 * s, ui_small(), 0xFFFFFFFF, text);
            if (hover && in->clicks) {
                io->chest_move_thing = p;
                io->chest_move_n = sign * counts[p];
                io->chest_moves++;
            }
            cx += cell;
            if (cx + cell > x + w) cx = x, cy += cell;
        }
        return;
    }
    float row = 12 * s, ty = y + 12 * s;
    for (int p = 0; p < PALETTE_SIZE && ty + row < y + h; p++) {
        if (counts[p] <= 0) continue;
        int hover = pointer_in(x, ty, w, row - s);
        ui_rect(x, ty, w, row - s, hover ? 0xFF3A4556 : 0xFF262A32);
        ui_icon(x + 2 * s, ty + s, row - 3 * s, p);
        snprintf(text, sizeof text, "%d %s", counts[p], thing_label(p));
        ui_text(x + row + s, ty + 2 * s, ui_small(), 0xFFFFFFFF, text);
        if (hover && in->clicks) {
            io->chest_move_thing = p;
            io->chest_move_n = sign * counts[p];
            io->chest_moves++;
        }
        ty += row;
    }
}

/* A chest open: the bag on the left, the chest on the right. */
static void draw_chest(SharedIo* io) {
    float s = ui_s;
    float pw = fminf(ui_w - 20.0f * s, (ui_touch() ? 560.0f : 340.0f) * s), ph = fminf(ui_h - 12.0f * s, (ui_touch() ? 300.0f : 200.0f) * s);
    float px = (ui_w - pw) / 2, py = (ui_h - ph) / 2, col = (pw - 30 * s) / 2;
    ui_rect(0, 0, ui_w, ui_h, 0x8C000000);
    ui_panel(px, py, pw, ph);
    static int16_t bag_counts[MAX_PALETTE], chest_counts[MAX_PALETTE];
    for (int p = 0; p < MAX_PALETTE; p++) {
        bag_counts[p] = (int16_t)(p < PALETTE_SIZE ? me->inventory[palette[p]] : 0);
        chest_counts[p] = IO_COUNT(io, chest_counts, p);
    }
    float foot = (ui_bh(14) + 12) * s;
    chest_column(io, px + 10 * s, py + 8 * s, col, ph - foot - 10 * s, T(STR_blocks_bag_title), io->bag_kinds, 24, bag_counts, 1);
    chest_column(io, px + 20 * s + col, py + 8 * s, col, ph - foot - 10 * s, T(STR_block_chest), io->chest_kinds, 40,
                 chest_counts, -1);
    ui_wrapped(px + 10 * s, py + ph - foot + 2 * s, pw - 100 * s, ui_small(), 0xFF9AA4B4, T(STR_blocks_chest_hint), 1);
    float cw = ui_text_width(T(STR_blocks_close), s) + 16 * s;
    if (ui_button(px + pw - cw - 10 * s, py + ph - (ui_bh(14) + 6) * s, cw, ui_bh(14) * s, T(STR_blocks_close), 1) ||
        (!screen_opened && (key_down(BLOCKS_KEY_MENU) || key_down(BLOCKS_KEY_INVENTORY))) || io->chest_open < 0)
        open_screen(SCR_NONE, io);
}

static void draw_note(SharedIo* io) {
    float s = ui_s;
    const UiNote* note = NULL;
    for (int i = 0; i < UI_NOTES; i++)
        if (ui_notes[i].id == screen_note) note = &ui_notes[i];
    float pw = fminf(ui_w - 20.0f * s, (ui_touch() ? 440.0f : 280.0f) * s), ph = ui_h - 20.0f * s, bh = ui_bh(14) * s;
    float px = (ui_w - pw) / 2, py = 10.0f * s;
    ui_rect(0, 0, ui_w, ui_h, 0xAA000000);
    ui_panel(px, py, pw, ph);
    /* What does not fit scrolls: drag it, or the wheel. */
    static float note_scroll;
    static int scrolled_note = -1;
    if (scrolled_note != screen_note) note_scroll = 0, scrolled_note = screen_note;
    float top = py + 22 * s, bottom = py + ph - bh - 12 * s, y_start = top + 2 * s - note_scroll, y = y_start;
    if (pointer_in(px, top, pw, bottom - top) && in->wheel) note_scroll -= in->wheel * 24 * s;
    if (note) {
        ui_text(px + 10 * s, py + 8 * s, s, 0xFFFFE3A8, T(note->title));
        float width = pw - 20 * s, size = ui_small();
        ui_clip(top, bottom);
        if (!note->phone) {
            ui_rect(px + 6 * s, top, pw - 12 * s, bottom - top, 0xFFE9E1CC); /* paper */
            y += ui_wrapped(px + 10 * s, y + 2 * s, width - 8 * s, size, 0xFF2A2420, T(note->text), 1) + 6 * s;
        } else {
            /* A chat: "sender|message", the phone's owner without a name, on the
             * right. A voice message, "~name~what it says", is a play button, a
             * line its dot walks along and its length; without its file, the words. */
            static int pressed[24], pressed_note = -1;
            if (pressed_note != screen_note) {
                memset(pressed, 0, sizeof pressed);
                pressed_note = screen_note;
            }
            const char* const* lines = TA(note->text);
            for (int i = 0; lines[i]; i++) {
                const char* bar = strchr(lines[i], '|');
                const char* msg = bar ? bar + 1 : lines[i];
                int own = bar == lines[i];
                float bw = width * 0.75f;
                char voice[32] = "";
                if (msg[0] == '~') {
                    const char* end = strchr(msg + 1, '~');
                    if (end && end - msg - 1 < (int)sizeof voice) {
                        snprintf(voice, sizeof voice, "%.*s", (int)(end - msg - 1), msg + 1);
                        msg = end + 1;
                    }
                }
                if (voice[0] && voice_exists(voice) && i < 24) {
                    float h = ui_bh(16) * s + 2 * s + (own ? 0 : 11 * size);
                    if (!ui_visible(y, h + 6 * s)) {
                        y += h + 10 * s;
                        continue;
                    }
                    float vw = fminf(bw, 170.0f * s), bx = own ? px + pw - 10 * s - vw : px + 10 * s;
                    ui_rect(bx, y, vw, h + 6 * s, own ? 0xFF2F5D8A : 0xFF3A3F48);
                    float ty = y + 3 * s;
                    if (!own) {
                        char sender[64];
                        snprintf(sender, sizeof sender, "%.*s", (int)(bar ? bar - lines[i] : 0), lines[i]);
                        ui_text(bx + 4 * s, ty, size, 0xFFFFC98A, sender);
                        ty += 11 * size;
                    }
                    int playing = io->voice_playing != 0 && io->voice_playing == pressed[i];
                    float pb = ui_bh(16) * s;
                    if (ui_button(bx + 4 * s, ty, pb, pb, playing ? "II" : ">", 1)) {
                        if (playing) io->voice_stops++;
                        else {
                            snprintf(io->voice_name, sizeof io->voice_name, "%s", voice);
                            pressed[i] = ++io->voice_plays;
                        }
                    }
                    float lx = bx + pb + 10 * s, lw = vw - pb - 42 * s, ly = ty + pb / 2;
                    float at = playing && io->voice_length_ms > 0 ? (float)io->voice_pos_ms / io->voice_length_ms : 0;
                    ui_rect(lx, ly - s / 2.0f, lw, (float)s, 0x80FFFFFF);
                    ui_rect(lx, ly - s / 2.0f, lw * at, (float)s, 0xFFBFD9F2);
                    ui_rect(lx + lw * at - 2 * s, ly - 2 * s, 4.0f * s, 4.0f * s, 0xFFBFD9F2);
                    int secs = playing ? io->voice_pos_ms / 1000 : (int)voice_seconds(voice);
                    char clock[16];
                    snprintf(clock, sizeof clock, "%d:%02d", secs / 60, secs % 60);
                    ui_text(bx + vw - 4 * s - ui_text_width(clock, ui_small()), ly - 4 * s, ui_small(), 0xFFDDE6F5, clock);
                    y += h + 10 * s;
                    continue;
                }
                float h = ui_wrapped(0, 0, bw - 8 * s, size, 0, msg, 0) + (own ? 0 : 11 * size);
                float bx = own ? px + pw - 10 * s - bw : px + 10 * s;
                if (!ui_visible(y, h + 6 * s)) {
                    y += h + 10 * s;
                    continue;
                }
                ui_rect(bx, y, bw, h + 6 * s, own ? 0xFF2F5D8A : 0xFF3A3F48);
                float ty = y + 3 * s;
                if (!own) {
                    char sender[64];
                    snprintf(sender, sizeof sender, "%.*s", (int)(bar ? bar - lines[i] : 0), lines[i]);
                    ui_text(bx + 4 * s, ty, size, 0xFFFFC98A, sender);
                    ty += 11 * size;
                }
                ui_wrapped(bx + 4 * s, ty, bw - 8 * s, size, 0xFFFFFFFF, msg, 1);
                y += h + 10 * s;
            }
        }
    }
    ui_unclip();
    float total = y - y_start;
    note_scroll = fmaxf(0, fminf(note_scroll, total - (bottom - top)));
    if (total > bottom - top + 1) {
        float bar = (bottom - top) * (bottom - top) / total;
        ui_rect(px + pw - 4 * s, top + note_scroll / total * (bottom - top), 2 * s, bar, 0x80FFFFFF);
    }
    float bw = ui_text_width(T(STR_blocks_close), s) + 16 * s;
    if (ui_button(px + pw - bw - 10 * s, py + ph - bh - 6 * s, bw, bh, T(STR_blocks_close), 1) ||
        (!screen_opened && (key_down(BLOCKS_KEY_MENU) || key_down(BLOCKS_KEY_CONFIRM)))) {
        if (note_from_list) open_screen(SCR_NOTES, io);
        else open_screen(SCR_NONE, io);
    }
}

/* ---- Touch (the phone) ----
 * Like the app's touch screen: the left half is a joystick where the thumb
 * lands, the right half turns the camera and a tap there breaks or hits;
 * round buttons jump and place; the menu and the bag are buttons too, and a
 * hotbar place is chosen by touching it. On a screen (menu, inventory) a
 * tap is a click and a drag scrolls. */

enum { OWN_NONE, OWN_STICK, OWN_LOOK, OWN_JUMP, OWN_PLACE, OWN_MENU, OWN_BAG, OWN_SLOT, OWN_UI };
static struct { int id, owner, slot; float sx, sy, lx, ly, travel; } fingers[8];
static PlatformInput touch_in; /* what the screens' widgets see while touched */
static int stick_was, jump_was_touched;
static float stick_x, stick_y; /* the joystick's centre while held */

typedef struct { float x, y, w, h; } Rect;
static int in_rect(Rect r, float x, float y) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; }

/* Where the touch buttons are, for drawing and for fingers alike. */
static Rect touch_jump(void) { float d = 36.0f * ui_s; return (Rect){ui_w - d - 10.0f * ui_s, ui_h - d - 30.0f * ui_s, d, d}; }
static Rect touch_place(void) { Rect j = touch_jump(); return (Rect){j.x - j.w - 10.0f * ui_s, j.y + 6.0f * ui_s, j.w, j.h}; }
static Rect touch_menu(void) {
    float w = ui_text_width(T(STR_blocks_menu), ui_s) + 12.0f * ui_s;
    return (Rect){ui_w - w - 6.0f * ui_s, 6.0f * ui_s, w, ui_bh(14) * ui_s};
}
static Rect hotbar_slot(int i) {
    float slot = ui_bh(20) * ui_s, gap = 2.0f * ui_s, bar_w = HOTBAR * slot + (HOTBAR - 1) * gap;
    return (Rect){(ui_w - bar_w) / 2 + i * (slot + gap), ui_h - slot - 6.0f * ui_s, slot, slot};
}
static Rect touch_bag(void) {
    Rect last = hotbar_slot(HOTBAR - 1);
    return (Rect){last.x + last.w + 4.0f * ui_s, last.y, fmaxf(22, ui_bh(22)) * ui_s, last.h};
}

static void touch_frame(SharedIo* io) {
    const PlatformInput* raw = blocks_platform->input;
    memset(&touch_in, 0, sizeof touch_in);
    ui_finger.released = 0;
    touch_in.pointer_x = touch_in.pointer_y = -1;
    memcpy(touch_in.keys, raw->keys, sizeof raw->keys);
    touch_in.key_count = raw->key_count;
    float look = 0.0072f / ui_s * (raw->look_scale > 0 ? raw->look_scale : 1.0f), radius = 28.0f * ui_s;
    int stick = 0, jump = 0;
    for (int i = 0; i < raw->touch_count; i++) {
        float x = raw->touches[i].x, y = raw->touches[i].y;
        int f = -1;
        for (int k = 0; k < 8; k++)
            if (fingers[k].owner != OWN_NONE && fingers[k].id == raw->touches[i].id) f = k;
        if (f < 0) {
            if (!raw->touches[i].pressed) continue;
            for (int k = 0; k < 8 && f < 0; k++)
                if (fingers[k].owner == OWN_NONE) f = k;
            if (f < 0) continue;
            fingers[f].id = raw->touches[i].id;
            fingers[f].sx = fingers[f].lx = x;
            fingers[f].sy = fingers[f].ly = y;
            fingers[f].travel = 0;
            int owner = OWN_LOOK;
            if (screen != SCR_NONE) owner = OWN_UI;
            else if (in_rect(touch_menu(), x, y)) owner = OWN_MENU;
            else if (in_rect(touch_bag(), x, y)) owner = OWN_BAG;
            else if (in_rect(touch_jump(), x, y)) owner = OWN_JUMP;
            else if (in_rect(touch_place(), x, y)) { owner = OWN_PLACE; io->places++; }
            else {
                for (int h = 0; h < HOTBAR; h++)
                    if (in_rect(hotbar_slot(h), x, y)) owner = OWN_SLOT, fingers[f].slot = h;
                if (owner == OWN_LOOK && x < ui_w / 2.0f) {
                    owner = OWN_STICK;
                    stick_x = x;
                    stick_y = y;
                }
            }
            fingers[f].owner = owner;
        }
        float dx = x - fingers[f].lx, dy = y - fingers[f].ly;
        fingers[f].travel += fabsf(dx) + fabsf(dy);
        fingers[f].lx = x;
        fingers[f].ly = y;
        int up = raw->touches[i].released, tap = up && fingers[f].travel < 12.0f * ui_s;
        switch (fingers[f].owner) {
        case OWN_STICK: {
            float mx = (x - stick_x) / radius, my = (stick_y - y) / radius, len = sqrtf(mx * mx + my * my);
            if (len > 1) mx /= len, my /= len;
            io->move_x = up ? 0 : mx;
            io->move_y = up ? 0 : my;
            stick = !up;
            break;
        }
        case OWN_LOOK:
            io->look_yaw += dx * look;
            io->look_pitch -= dy * look;
            if (tap) io->breaks++;
            break;
        case OWN_JUMP: jump |= !up; break;
        case OWN_MENU: if (tap) open_screen(SCR_MENU, io); break;
        case OWN_BAG: if (tap) open_screen(SCR_INVENTORY, io); break;
        case OWN_SLOT: if (tap) hot_sel = fingers[f].slot; break;
        case OWN_UI:
            touch_in.pointer_x = (int)x;
            touch_in.pointer_y = (int)y;
            if (tap) touch_in.clicks = 1;
            if (raw->touches[i].pressed && !ui_finger.held) { /* the finger a screen follows, for dragging */
                ui_finger.held = 1;
                ui_finger.id = fingers[f].id;
                ui_finger.sx = x;
                ui_finger.sy = y;
            }
            if (ui_finger.held && ui_finger.id == fingers[f].id) {
                ui_finger.x = x;
                ui_finger.y = y;
                ui_finger.travel = fingers[f].travel;
                if (up) ui_finger.held = 0, ui_finger.released = 1;
            }
            /* Dragging scrolls a list, a step per 18 UI pixels. */
            if (fabsf(fingers[f].sy - y) >= 18.0f * ui_s) {
                touch_in.wheel = fingers[f].sy - y > 0 ? -1 : 1;
                fingers[f].sy = y;
            }
            break;
        }
        if (up) fingers[f].owner = OWN_NONE;
    }
    /* Fingers the platform no longer has (the app was paused). */
    for (int k = 0; k < 8; k++) {
        int found = 0;
        for (int i = 0; i < raw->touch_count; i++) found |= raw->touches[i].id == fingers[k].id;
        if (!found) fingers[k].owner = OWN_NONE;
    }
    if (stick_was && !stick) io->move_x = io->move_y = 0;
    stick_was = stick;
    if (jump || jump_was_touched) io->jump = jump;
    jump_was_touched = jump;
}

static void draw_touch_controls(void) {
    float s = ui_s;
    for (int k = 0; k < 8; k++)
        if (fingers[k].owner == OWN_STICK) {
            float r = 28.0f * s;
            ui_frame_rect(stick_x - r, stick_y - r, 2 * r, 2 * r, s, 0x60FFFFFF);
            float kx = fingers[k].lx - stick_x, ky = fingers[k].ly - stick_y, len = sqrtf(kx * kx + ky * ky);
            if (len > r) kx *= r / len, ky *= r / len;
            ui_rect(stick_x + kx - 9 * s, stick_y + ky - 9 * s, 18 * s, 18 * s, 0x80FFFFFF);
        }
    Rect j = touch_jump(), p = touch_place(), m = touch_menu(), b = touch_bag();
    ui_rect(j.x, j.y, j.w, j.h, 0x40FFFFFF);
    ui_label_centered(j.x + j.w / 2, j.y + j.h / 2 - 4 * s, ui_small(), 0xFFFFFFFF, T(STR_blocks_jump));
    ui_rect(p.x, p.y, p.w, p.h, 0x40FFFFFF);
    ui_label_centered(p.x + p.w / 2, p.y + p.h / 2 - 4 * s, ui_small(), 0xFFFFFFFF, T(STR_blocks_place));
    ui_rect(m.x, m.y, m.w, m.h, 0x70000000);
    ui_frame_rect(m.x, m.y, m.w, m.h, s, 0xA0FFFFFF);
    ui_text(m.x + 6 * s, m.y + (m.h - 8 * s) / 2, s, 0xFFFFFFFF, T(STR_blocks_menu));
    ui_rect(b.x, b.y, b.w, b.h, 0x70000000);
    ui_label_centered(b.x + b.w / 2, b.y + b.h / 2 - 4 * s, ui_small(), 0xFFFFFFFF, T(STR_blocks_inventory_short));
}

/* How many pixels of the frame one UI pixel is. A phone's app says how
 * many density-independent pixels the screen's short side has
 * (WARDLIGHT_SCREEN_DP): there a UI pixel is about 1.45 dp, so the text
 * reads like the app's (14 sp) and a 33 UI pixel button is 48 dp, whatever
 * the screen and the render scale. Without it, the short side is taken
 * as a phone's usual 290 UI pixels on a touch screen, and as 400 on a PC.
 * Each step of the interface size setting makes everything a fifth larger. */
static float ui_scale(int width, int height, int touch) {
    static float dp_short = -1;
    if (dp_short < 0) {
        const char* dp = getenv("WARDLIGHT_SCREEN_DP");
        dp_short = dp ? (float)atof(dp) : 0;
        if (!(dp_short >= 200 && dp_short <= 4000)) dp_short = 0;
    }
    int shortest = width < height ? width : height;
    float scale = dp_short > 0 ? 1.45f * shortest / dp_short : shortest / (touch ? 290.0f : 400.0f);
    scale *= 1.0f + 0.2f * hud_size;
    return fmaxf(1.0f, scale);
}

/* Each frame, after the world and before the frame is shown. */
static void screens_frame(SharedIo* io, int width, int height, float dt) {
    const BlocksPlatform* platform = blocks_platform;
    in = platform->input;
    ui_w = width;
    ui_h = height;
    ui_s = ui_scale(width, height, in && in->touch);
    if (!ttf_ready || fabsf(ttf_px - TEXT_LINE * ui_s * 1.5f) > ttf_px * 0.2f) { /* the letters, at the size this screen needs */
        static int ttf_failed;
        if (!ttf_failed && !ttf_bake(fminf(160, fmaxf(20, roundf(TEXT_LINE * ui_s * 1.5f))))) {
            ttf_failed = 1;
            printf("blocks: the TrueType letters could not be made; the 8x8 ones stay\n");
        }
    }
    if (in && in->touch) {
        touch_frame(io);
        in = &touch_in;
    }
    focus_count = 0;
    field_count = 0;
    if (platform->input) platform->input->wants_text = 0; /* a field with the focus asks again this frame */
    screen_opened = 0;
    confirm_pressed = key_down(BLOCKS_KEY_CONFIRM);
    if (key_down(BLOCKS_KEY_DEBUG)) {
        show_stats = !show_stats;
        save_settings(io);
    }

    /* Testing (WARDLIGHT_TEST_SCREEN): a screen opened at the fifth frame,
     * for screenshots: inventory, recipes (at a place: recipes:5 is the
     * workbench), menu, settings, notes or one note (note:N); portal: one of
     * the player's, built in front of them, its settings open; icons: every
     * thing's icon, from the screens' texture, over the game. */
    static int test_frames, test_icons;
    if (test_icons) {
        float cell = 64 * ui_s / 2.5f;
        ui_rect(0, 0, ui_w, ui_h, 0xFF2A2F38);
        for (int p = 0; p < UI_THINGS; p++) ui_icon(8 + (p % 11) * (cell + 8), 8 + (p / 11) * (cell + 8), cell, p);
    }
    if (++test_frames == 5 && getenv("WARDLIGHT_TEST_SCREEN")) {
        const char* want = getenv("WARDLIGHT_TEST_SCREEN");
        if (!strncmp(want, "recipes", 7)) {
            open_screen(SCR_INVENTORY, io);
            inv_tab = 1;
            screen_at_place = recipe_place = want[7] == ':' ? atoi(want + 8) : STATION_PLACE_HAND;
        } else if (!strcmp(want, "inventory")) open_screen(SCR_INVENTORY, io);
        else if (!strcmp(want, "menu")) open_screen(SCR_MENU, io);
        else if (!strcmp(want, "settings")) open_screen(SCR_SETTINGS, io);
        else if (!strcmp(want, "notes")) open_screen(SCR_NOTES, io);
        else if (!strcmp(want, "icons")) test_icons = 1;
        else if (!strncmp(want, "portal", 6) && !client.open) { /* one of the player's, in front of them: open, or (portal:N) of colour N, shut */
            int was = act_in(0), x = (int)floorf(me->body.x), y = (int)floorf(me->body.y), z = (int)floorf(me->body.z) - 3;
            set_block(x, y, z, PORTAL);
            set_block(x, y + 1, z, AIR);
            if (portal_placed(x, y, z, 4)) {
                set_facing(x, y, z, 4);
                int i = portal_at(x, y, z);
                if (want[6] == ':') portals[i].colour = atoi(want + 7) & (PORTAL_COLOURS - 1);
                else {
                    me->portal_open = i;
                    portal_tell(me, PORTAL_SAID_OPENED, i);
                }
            }
            act_in(was);
        }
        else if (!strncmp(want, "note:", 5)) {
            screen_note = atoi(want + 5);
            note_from_list = 0;
            open_screen(SCR_NOTE, io);
        }
    }
    /* A note picked up in the world opens at once. */
    if (io->notes_opened != seen_notes) {
        seen_notes = io->notes_opened;
        screen_note = io->note_id;
        note_from_list = 0;
        open_screen(SCR_NOTE, io);
    }
    if (io->station_opens != seen_station_opens) { /* using a workstation opens its recipes */
        seen_station_opens = io->station_opens;
        if (screen == SCR_NONE || screen == SCR_INVENTORY) {
            open_screen(SCR_INVENTORY, io);
            screen_at_place = io->station_place;
            inv_tab = 1;
            recipe_place = io->station_place;
        }
    }
    /* At a portal: its settings open (one of the player's), or the screen says what happened. */
    if ((int)((uint32_t)io->portal_opens >> 20) != seen_portal_opens) {
        seen_portal_opens = (int)((uint32_t)io->portal_opens >> 20);
        int said = (io->portal_opens >> 16) & 0xF, i = (io->portal_opens & 0xFFFF) - 1;
        const Portal* p = i >= 0 && i < MAX_PORTALS && portals[i].used ? &portals[i] : NULL;
        char line[160];
        if (said == PORTAL_SAID_OPENED && p && p->owner == me->id && (screen == SCR_NONE || screen == SCR_PORTAL)) {
            open_screen(SCR_PORTAL, io);
            screen_portal = i;
            snprintf(portal_name_edit, sizeof portal_name_edit, "%s", p->name);
        } else if (said == PORTAL_SAID_NO_TARGET && p) {
            snprintf(line, sizeof line, T(STR_blocks_portal_no_target), p->target);
            notice(0xFFFFC07A, line);
        } else if (said == PORTAL_SAID_NOT_ALLOWED && p) {
            snprintf(line, sizeof line, T(STR_blocks_portal_not_allowed), p->name);
            notice(0xFFFF9080, line);
        } else if (said == PORTAL_SAID_TOO_MANY) notice(0xFFFF9080, T(STR_blocks_portal_too_many));
        else if (said == PORTAL_SAID_ONLY_WORLD) notice(0xFFFF9080, T(STR_blocks_portal_only_world));
        else if (said == PORTAL_SAID_KEY_HERE) notice(0xFFFF9080, T(STR_blocks_key_here));
        else if (said == PORTAL_SAID_KEY_MIST) notice(0xFFFF9080, T(STR_blocks_key_mist));
        else if (said == PORTAL_SAID_KEY_BROKEN) notice(0xFFFF9080, T(STR_blocks_key_broken));
        else if (said >= PORTAL_SAID_BEACON_GREW && said <= PORTAL_SAID_BEACON_TOP) { /* a beacon's, or a Lamp-post's (wards.c) */
            int lamp = i >= 0 && (i & WARD_SAID_LAMPPOST), n = i < 0 ? 0 : i & (WARD_SAID_LAMPPOST - 1);
            if (said == PORTAL_SAID_BEACON_GREW) {
                snprintf(line, sizeof line, T(lamp ? STR_blocks_lamppost_grew : STR_blocks_beacon_grew), n);
                notice(0xFFA0E8FF, line);
            } else if (said == PORTAL_SAID_BEACON_PEOPLE) {
                snprintf(line, sizeof line, T(lamp ? STR_blocks_lamppost_people : STR_blocks_beacon_people), n % 8, n / 8);
                notice(0xFFFFC07A, line);
            } else if (said == PORTAL_SAID_BEACON_OFFER && n % 64 < UI_THINGS) {
                snprintf(line, sizeof line, T(lamp ? STR_blocks_lamppost_offer : STR_blocks_beacon_offer), thing_label(n % 64), n / 64);
                notice(0xFFFFC07A, line);
            } else if (said == PORTAL_SAID_BEACON_TOP) notice(0xFFFFC07A, T(lamp ? STR_blocks_lamppost_top : STR_blocks_beacon_top));
        }
        else if (said == PORTAL_SAID_HOME) notice(0xFFA0E8FF, T(i == LIVES_LAB ? STR_blocks_home_lab : STR_blocks_home_start));
        else if (said == PORTAL_SAID_ANTE_KEY && i <= 0) notice(0xFFFFC07A, T(STR_blocks_ante_key_all));
        else if (said == PORTAL_SAID_ANTE_KEY) {
            snprintf(line, sizeof line, T(STR_blocks_ante_key_new), i);
            notice(0xFFA0E8FF, line);
        }
    }
    if (screen == SCR_NONE && io->chest_open >= 0) open_screen(SCR_CHEST, io); /* place on a chest opened it */
    if (screen == SCR_NONE) {
        if (key_down(BLOCKS_KEY_MENU)) open_screen(SCR_MENU, io);
        else if (key_down(BLOCKS_KEY_INVENTORY)) open_screen(SCR_INVENTORY, io);
        else if (key_down(BLOCKS_KEY_INTERACT)) {
            /* F: deal with who just spoke, if they ask or trade; else talk to who is under the crosshair. */
            if (talk_time > 0 && (io->talk_request[0] || io->talk_offer[0] || io->talk_who == SURVIVOR_FOLK)) open_screen(SCR_DEAL, io);
            else if (io->story_flags & STORY_AIM_SURVIVOR) io->places++;
        }
        if (me->build) build_keys(io);
        for (int k = 0; k < HOTBAR; k++)
            if (key_down(BLOCKS_KEY_HOTBAR_1 + k)) hot_sel = k;
        int saw_turn = palette[hotbar[hot_sel]] == SAW ? (key_down(BLOCKS_KEY_SHAPE) ? -1 : saw_wheel && in ? in->wheel : 0) : 0;
        if (saw_turn) { /* the saw in hand: R (or the wheel, if the settings say so) picks the shape it cuts into */
            int kinds = SHAPES_KNOWN - SHAPE_HALF, shape = io->cut_shape >= SHAPE_HALF && io->cut_shape < SHAPES_KNOWN ? io->cut_shape : SHAPE_HALF;
            io->cut_shape = SHAPE_HALF + ((shape - SHAPE_HALF - saw_turn) % kinds + kinds) % kinds;
        } else if (in && in->wheel) {
            hot_sel = ((hot_sel - in->wheel) % HOTBAR + HOTBAR) % HOTBAR;
        }
    }
    if (screen_opened) confirm_pressed = 0;
    /* Keyboard and controller: move between the buttons of a screen. */
    if (key_down(BLOCKS_KEY_DOWN) || key_down(BLOCKS_KEY_RIGHT)) focus++;
    if (key_down(BLOCKS_KEY_UP) || key_down(BLOCKS_KEY_LEFT)) focus--;

    fill_hotbar();
    int selected = hotbar[hot_sel];
    if (io->selected != selected) io->selected = selected;
    platform->input->look_scale = sensitivity_percent / 100.0f;
    platform->input->look_invert = look_invert;

    /* The other players' names over their heads (blocks.c finds where). */
    for (int i = 0; i < player_tag_count && screen == SCR_NONE; i++) {
        float tx = player_tags[i].x * ui_w, ty = player_tags[i].y * ui_h - 9 * ui_s;
        if (tx < 0 || tx > ui_w || ty < 0 || ty > ui_h) continue;
        float tw = ui_text_width(player_tags[i].name, ui_s);
        ui_rect(tx - tw / 2 - 2 * ui_s, ty - 2 * ui_s, tw + 4 * ui_s, 12 * ui_s, 0x70000000);
        ui_text(tx - tw / 2, ty, ui_s, player_tags[i].grouped ? 0xFFA8F0A0 : 0xFFFFFFFF, player_tags[i].name); /* green: of the player's group */
    }
    /* The markers players left, where they stand. */
    for (int i = 0; i < mark_tag_count && screen == SCR_NONE; i++) {
        int seat = mark_tags[i].seat, kind = chat_marks[seat].kind;
        float tx = mark_tags[i].x * ui_w, ty = mark_tags[i].y * ui_h - 9 * ui_s;
        if (!kind || tx < 0 || tx > ui_w || ty < 0 || ty > ui_h) continue;
        char line[PLAYER_NAME + 64];
        snprintf(line, sizeof line, "%s: %s", chat_marks[seat].name,
                 T(kind == SAY_DANGER ? STR_blocks_mark_danger : kind == SAY_COME ? STR_blocks_mark_come : STR_blocks_mark_here));
        float tw = ui_text_width(line, ui_s);
        ui_rect(tx - tw / 2 - 2 * ui_s, ty - 2 * ui_s, tw + 4 * ui_s, 12 * ui_s, 0x90000000);
        ui_text(tx - tw / 2, ty, ui_s, kind == SAY_DANGER ? 0xFFFF9080 : kind == SAY_COME ? 0xFF9FE8FF : 0xFFFFE08A, line);
    }
    draw_hud(io, dt);
    /* A joined game whose host stepped away, or says nothing: said over the
     * middle of the screen until it is back. */
    if (io->host_word == HOST_WORD_AWAY || io->host_word == HOST_WORD_QUIET) {
        const char* line = T(io->host_word == HOST_WORD_AWAY ? STR_blocks_host_away : STR_blocks_host_quiet);
        float tw = ui_text_width(line, ui_s), tx = (ui_w - tw) / 2, ty = ui_h * 0.3f;
        ui_rect(tx - 6 * ui_s, ty - 4 * ui_s, tw + 12 * ui_s, 16 * ui_s, 0xB0000000);
        ui_text(tx, ty, ui_s, 0xFFFFE08A, line);
    }
    /* What the players said lately, newest at the bottom (and what this player was told about land), and the line being written. */
    if (screen == SCR_NONE) {
        int typing = platform->input && platform->input->typing;
        float left = 6 * ui_s, y = ui_h - (100 + 11 * (chat_count + typing)) * ui_s, wide = ui_w * 0.6f; /* over the bars and the tips */
        for (int i = 0; i < chat_count; i++, y += 11 * ui_s) {
            char line[PLAYER_NAME + CHAT_TEXT + 4];
            if (chat_log[i].said.kind == SAY_LAND) land_words(&chat_log[i].said, line, sizeof line);
            else if (chat_log[i].said.name[0]) snprintf(line, sizeof line, "%s: %s", chat_log[i].said.name, chat_log[i].said.text);
            else snprintf(line, sizeof line, "%s", chat_log[i].said.text);
            float fade = chat_log[i].age > CHAT_SECONDS - 2 ? (CHAT_SECONDS - chat_log[i].age) / 2 : 1;
            uint32_t alpha = (uint32_t)(255 * (fade < 0 ? 0 : fade));
            float tw = ui_text_width(line, ui_s);
            ui_rect(left - 2 * ui_s, y - 1 * ui_s, (tw < wide ? tw : wide) + 4 * ui_s, 10 * ui_s, (alpha * 100 / 255) << 24);
            ui_text(left, y, ui_s, alpha << 24 | 0xFFFFFF, line);
        }
        if (typing) {
            char line[CHAT_TEXT + 4];
            snprintf(line, sizeof line, "> %s_", platform->input->typed);
            ui_rect(left - 2 * ui_s, y - 1 * ui_s, wide + 4 * ui_s, 10 * ui_s, 0xB0000000);
            ui_text(left, y, ui_s, 0xFFFFE08A, line);
        }
    }
    if (platform->input && platform->input->touch && screen == SCR_NONE) draw_touch_controls();
    switch (screen) {
    case SCR_INVENTORY: draw_inventory(io); break;
    case SCR_MENU: draw_menu(io); break;
    case SCR_SETTINGS: draw_settings(io); break;
    case SCR_NOTES: draw_notes(io); break;
    case SCR_NOTE: draw_note(io); break;
    case SCR_DEAL: draw_deal(io); break;
    case SCR_CHEST: draw_chest(io); break;
    case SCR_GROUP: draw_group(io); break;
    case SCR_HOST: draw_host(io); break;
    case SCR_JOIN: draw_join(io); break;
    case SCR_PORTAL: draw_portal(io); break;
    case SCR_PACKS: draw_packs(io); break;
    }
    if (focus_count > 0) focus = (focus % focus_count + focus_count) % focus_count;

    int capture = screen == SCR_NONE;
    if (capture != captured_now && platform->capture_pointer && !(platform->input && platform->input->touch)) {
        platform->capture_pointer(capture);
        captured_now = capture;
    }
    ui_flush();
}
