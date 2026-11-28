/* Wardlight: the block textures, drawn by code.
 * Drawing and sound only (see blocks.c): the rules do not need it. */

/* ---- Textures (generated, 16 x 16 per layer) ------------------------- */

#define TEX 16

/* The portals' colours (0xAARRGGBB), as the app shows them (PortalView.kt):
 * the edge of a portal's doorway, its name on the screens. */
static const uint32_t portal_colours[PORTAL_COLOURS] = {0xFF9E7AF2, 0xFF5AA9E6, 0xFF6CC56C, 0xFFF2D25A,
                                                       0xFFF29A4A, 0xFFE65A5A, 0xFFE67AC8, 0xFF9A9AA6};

/* The few letters the Altamar's sign needs, 5 x 7, and its mark (*): a light. */
static int sign_letter(char c, int x, int y) {
    static const char* const glyphs[6][7] = {
        {".###.", "#...#", "#...#", "#####", "#...#", "#...#", "#...#"}, /* A */
        {"#....", "#....", "#....", "#....", "#....", "#....", "#####"}, /* L */
        {"#####", "..#..", "..#..", "..#..", "..#..", "..#..", "..#.."}, /* T */
        {"#...#", "##.##", "#.#.#", "#.#.#", "#...#", "#...#", "#...#"}, /* M */
        {"####.", "#...#", "#...#", "####.", "#.#..", "#..#.", "#...#"}, /* R */
        {".....", "..#..", "#.#.#", ".###.", "#.#.#", "..#..", "....."}, /* * */
    };
    const char* at = strchr("ALTMR*", c);
    return at && *at ? glyphs[at - "ALTMR*"][y][x] == '#' : 0;
}

/* The layers as the game draws them (texpacks.c puts a pack's pictures over
 * them), and the texture array they go up to. */
static uint8_t texture_px[LAYERS + MAX_MOD_LAYERS][TEX][TEX][4];
static GLuint texture_array;

/* Sends texture_px to the GPU, with its smaller copies. */
static void textures_upload(void) {
    p_glBindTexture(GL_TEXTURE_2D_ARRAY, texture_array);
    p_glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, TEX, TEX, LAYERS + mod_layers, 0, GL_RGBA, GL_UNSIGNED_BYTE, texture_px);
    p_glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
}

static void make_textures(void) {
    uint8_t (*px)[TEX][TEX][4] = texture_px;
    memcpy(px[LAYERS], mod_pixels, sizeof mod_pixels[0] * (size_t)mod_layers);
    for (int l = 0; l < LAYERS; l++)
        for (int y = 0; y < TEX; y++)
            for (int x = 0; x < TEX; x++) {
                float n = rand01(x, y, l * 17 + 3);
                float r, g, b, a = 1.0f;
                int edge = x == 0 || y == 0 || x == TEX - 1 || y == TEX - 1;
                switch (l > T_PORTAL_FRONT && l <= T_PORTAL_FRONT_LAST ? T_PORTAL_FRONT : l > T_SIGN && l <= T_SIGN_LAST ? T_SIGN : l) {
                case T_GRASS_TOP: r = 0.32f; g = 0.58f; b = 0.24f; n = 0.8f + 0.3f * n; break;
                case T_GRASS_SIDE:
                    if (y < 3 + (int)(rand01(x, 0, 99) * 2)) { r = 0.32f; g = 0.58f; b = 0.24f; }
                    else { r = 0.52f; g = 0.37f; b = 0.24f; }
                    n = 0.8f + 0.3f * n;
                    break;
                case T_DIRT: r = 0.52f; g = 0.37f; b = 0.24f; n = 0.75f + 0.35f * n; break;
                case T_STONE: r = g = b = 0.52f; n = 0.75f + 0.3f * n * (rand01(x / 3, y / 2, 5) > 0.3f ? 1.0f : 0.5f); break;
                case T_SAND: r = 0.86f; g = 0.80f; b = 0.58f; n = 0.9f + 0.15f * n; break;
                case T_WOOD_SIDE: r = 0.42f; g = 0.30f; b = 0.18f; n = (x % 4 == 0 ? 0.7f : 0.95f) + 0.1f * n; break;
                case T_WOOD_TOP: {
                    float dx = x - 7.5f, dy = y - 7.5f;
                    int ring = (int)sqrtf(dx * dx + dy * dy) % 3;
                    r = 0.62f; g = 0.48f; b = 0.30f; n = (ring == 0 ? 0.8f : 1.0f) - 0.1f * n;
                    if (x == 0 || y == 0 || x == TEX - 1 || y == TEX - 1) { r = 0.42f; g = 0.30f; b = 0.18f; }
                    break;
                }
                case T_LEAVES: r = 0.20f; g = 0.45f; b = 0.18f; n = 0.6f + 0.5f * n; break;
                case T_WATER: r = 0.16f; g = 0.32f; b = 0.68f; n = 0.9f + 0.15f * n; a = 0.78f; break;
                case T_STONE_BRICKS: /* large grey blocks, staggered rows */
                    r = g = b = 0.60f;
                    n = (y % 8 == 7 || x % 16 == ((y / 8) % 2 ? 4 : 12)) ? 0.62f : 0.85f + 0.2f * n;
                    break;
                case T_BRICKS: /* small red bricks with light mortar */
                    if (y % 4 == 3 || x % 8 == ((y / 4) % 2 ? 2 : 6)) { r = 0.76f; g = 0.72f; b = 0.66f; n = 0.95f; }
                    else { r = 0.64f; g = 0.30f; b = 0.23f; n = 0.85f + 0.25f * n; }
                    break;
                case T_GLASS: /* a light frame around a pane you can see through */
                    r = 0.78f; g = 0.88f; b = 0.95f; n = 1.0f;
                    if (edge) { r = 0.90f; g = 0.93f; b = 0.96f; }
                    else if ((x + y == 9 || x + y == 10 || x + y == 20) && x > 2 && y > 2) { r = g = b = 1.0f; a = 0.6f; }
                    else a = 0.18f;
                    break;
                case T_ROOF: /* overlapping clay tiles */
                    r = 0.66f; g = 0.30f; b = 0.19f;
                    n = (y % 4 == 3) ? 0.6f : (y % 4 == 0 ? 1.05f : 0.9f) + 0.1f * n;
                    if (x % 4 == ((y / 4) % 2 ? 1 : 3) && y % 4 != 3) n *= 0.8f;
                    break;
                case T_PLASTER: r = 0.88f; g = 0.86f; b = 0.80f; n = 0.92f + 0.08f * n; break;
                case T_LAMP: { /* a glowing panel in a dark frame */
                    float dx = x - 7.5f, dy = y - 7.5f;
                    r = 1.0f; g = 0.86f; b = 0.52f;
                    n = 1.0f - 0.025f * sqrtf(dx * dx + dy * dy) + 0.05f * n;
                    if (edge || x == 1 || y == 1 || x == TEX - 2 || y == TEX - 2) { r = 0.35f; g = 0.26f; b = 0.16f; n = 1.0f; }
                    break;
                }
                case T_BEACON_OFF: /* a cold grey crystal in a stone frame */
                case T_BEACON_ON: { /* the same crystal, shining */
                    int lit = l == T_BEACON_ON;
                    float dx = x - 7.5f, dy = y - 7.5f, d = fabsf(dx) + fabsf(dy);
                    if (edge || x == 1 || y == 1 || x == TEX - 2 || y == TEX - 2 || d > 8.5f) {
                        r = g = b = 0.50f; n = 0.85f + 0.2f * n; /* stone */
                    } else if (lit) {
                        r = 0.75f; g = 0.97f; b = 1.0f; n = 1.05f - 0.04f * d + 0.05f * n;
                    } else {
                        r = 0.32f; g = 0.34f; b = 0.42f; n = 0.9f + 0.2f * n - 0.02f * d;
                    }
                    break;
                }
                case T_SHADE: /* near-black violet stone with faint veins */
                    r = 0.17f; g = 0.13f; b = 0.23f; n = 0.75f + 0.35f * n;
                    if ((x * 3 + y * 5 + (int)(rand01(x / 4, y / 4, 13) * 7)) % 11 == 0) { r = 0.42f; g = 0.30f; b = 0.62f; n = 1.0f; }
                    break;
                case T_KILN: /* rough stones held with clay */
                case T_KILN_FRONT: { /* the same, with a glowing mouth */
                    r = 0.56f; g = 0.47f; b = 0.40f;
                    n = ((x + (y / 4) * 3) % 6 == 0 || y % 4 == 0) ? 0.6f : 0.82f + 0.25f * n;
                    float dx = x - 7.5f, dy = y - 9.5f;
                    if (l == T_KILN_FRONT && dx * dx * 0.6f + dy * dy < 14) { r = 1.0f; g = 0.48f; b = 0.16f; n = 0.75f + 0.3f * n; }
                    break;
                }
                case T_STOVE_TOP: { /* dark iron with two rings */
                    r = 0.20f; g = 0.20f; b = 0.22f; n = 0.85f + 0.2f * n;
                    for (int k = 0; k < 2; k++) {
                        float dx = x - (k ? 11.0f : 4.5f), dy = y - (k ? 4.5f : 10.5f), d = sqrtf(dx * dx + dy * dy);
                        if (d > 2.0f && d < 3.2f) { r = 0.45f; g = 0.43f; b = 0.42f; n = 1.0f; }
                    }
                    if (edge) { r = g = b = 0.12f; n = 1.0f; }
                    break;
                }
                case T_CHEST_SIDE: /* dark boards with iron bands */
                case T_CHEST_FRONT: /* the same, with a latch */
                case T_CHEST_TOP:
                    r = 0.48f; g = 0.33f; b = 0.18f;
                    n = (l == T_CHEST_TOP ? x % 4 == 0 : y % 4 == 0) ? 0.62f : 0.85f + 0.2f * n;
                    if (edge || (l != T_CHEST_TOP && (y == 5 || y == 6))) { r = 0.30f; g = 0.29f; b = 0.28f; n = 1.0f; }
                    if (l == T_CHEST_FRONT && x >= 6 && x <= 9 && y >= 4 && y <= 8) { r = 0.80f; g = 0.70f; b = 0.40f; n = 1.0f; }
                    break;
                case T_BENCH_TOP: /* a laboratory's bench: a steel top with a plate set in it */
                case T_BENCH_SIDE: /* steel panels, riveted */
                case T_BENCH_FRONT: /* the same, with a dark screen */
                case T_BENCH_FRONT_ON: { /* the screen lit */
                    r = 0.40f; g = 0.44f; b = 0.48f; n = 0.85f + 0.15f * n;
                    if (l == T_BENCH_TOP && x > 2 && x < 13 && y > 2 && y < 13) { r = 0.30f; g = 0.34f; b = 0.38f; }
                    if (l != T_BENCH_TOP && (y == 3 || y == 12)) { r = 0.30f; g = 0.33f; b = 0.36f; n = 1.0f; }
                    if (l != T_BENCH_TOP && (x == 2 || x == 13) && (y == 1 || y == 14)) { r = g = b = 0.70f; n = 1.0f; } /* rivets */
                    if ((l == T_BENCH_FRONT || l == T_BENCH_FRONT_ON) && x > 3 && x < 12 && y > 4 && y < 11) {
                        if (l == T_BENCH_FRONT_ON) { r = 0.45f; g = 0.95f; b = 0.85f; n = (y % 2 ? 0.8f : 1.05f) + 0.1f * n; }
                        else { r = 0.10f; g = 0.12f; b = 0.13f; n = 0.9f + 0.2f * n; }
                    }
                    if (edge) { r = g = b = 0.20f; n = 1.0f; }
                    break;
                }
                case T_WORKBENCH_TOP: /* a thick board, worn, with a few cuts in it */
                    r = 0.66f; g = 0.50f; b = 0.30f;
                    n = (x % 5 == 4) ? 0.7f : 0.88f + 0.15f * n;
                    if ((y == 5 && x > 2 && x < 9) || (y == 11 && x > 7 && x < 13)) { r = 0.40f; g = 0.29f; b = 0.17f; n = 1.0f; }
                    if (edge) { r = 0.42f; g = 0.30f; b = 0.18f; n = 1.0f; }
                    break;
                case T_WORKBENCH_SIDE: /* the top's edge over four legs, tools hung between them */
                    r = 0.58f; g = 0.43f; b = 0.25f; n = 0.85f + 0.15f * n;
                    if (y < 4) { r = 0.66f; g = 0.50f; b = 0.30f; n = y == 3 ? 0.65f : 0.95f; }
                    else if (!(x < 3 || x > 12)) { r = 0.22f; g = 0.17f; b = 0.12f; n = 0.9f + 0.1f * n; } /* under it, in shadow */
                    if (y >= 6 && y <= 10 && (x == 6 || x == 9)) { r = g = b = 0.62f; n = 1.0f; } /* a saw's blade, a chisel */
                    if (y == 5 && (x == 6 || x == 9)) { r = 0.35f; g = 0.24f; b = 0.14f; n = 1.0f; }
                    break;
                case T_PORTAL_SIDE: /* the other side's dense stone, moulded smooth, a pale seam round it */
                case T_PORTAL_FRONT: { /* the same, with a doorway cut in it, edged in pale inlay */
                    r = 0.17f; g = 0.165f; b = 0.19f; n = 0.85f + 0.15f * n;
                    if (x == 2 || y == 2 || x == TEX - 3 || y == TEX - 3) { r = 0.30f; g = 0.29f; b = 0.31f; n = 1.0f; }
                    if (l >= T_PORTAL_FRONT) { /* the doorway's edge in the portal's colour */
                        uint32_t c = portal_colours[l - T_PORTAL_FRONT];
                        /* a doorway: straight sides from 4 to 11, a round top over row 8, its sill on row 14 */
                        float ax = x - 7.5f, ay = y - 7.5f;
                        int outer = x >= 4 && x <= 11 && y <= 14 && (y >= 8 || (ax * ax) / 13.0f + (ay * ay) / 21.0f <= 1.0f);
                        int inner = x >= 5 && x <= 10 && y <= 13 && (y >= 8 || (ax * ax) / 7.0f + (ay * ay) / 13.0f <= 1.0f);
                        if (outer && !inner) { r = (c >> 16 & 255) / 255.0f; g = (c >> 8 & 255) / 255.0f; b = (c & 255) / 255.0f; n = 0.92f + 0.08f * n; }
                        else if (inner) { r = g = b = 0.05f; n = 1.0f; if (y >= 12) { r = 0.10f; g = 0.10f; b = 0.11f; } }
                    }
                    if (edge) { r = g = b = 0.09f; n = 1.0f; }
                    break;
                }
                case T_CONCRETE: /* poured in boards: a seam every eight rows, the holes of the ties, old stains running down */
                    r = 0.60f; g = 0.60f; b = 0.58f; n = 0.82f + 0.2f * n;
                    if (y == 7 || y == 15) n *= 0.82f;
                    if ((x == 3 || x == 12) && (y == 3 || y == 11)) { r = g = b = 0.36f; n = 1.0f; }
                    if (rand01(x, 0, 71) > 0.82f && rand01(x, y / 3, 73) > 0.35f) n *= 0.86f; /* a stain run down from above */
                    break;
                case T_METAL: /* ribbed sheet, painted once, rust in streaks from its bolts */
                    r = 0.33f; g = 0.37f; b = 0.40f;
                    n = (x % 4 == 0 ? 1.18f : x % 4 == 2 ? 0.78f : 0.95f) + 0.08f * n;
                    if ((y == 1 || y == 14) && x % 4 == 1) { r = g = b = 0.20f; n = 1.0f; } /* bolts */
                    if (x % 4 == 1 && y > 1 && rand01(x, y / 2, 75) > 0.55f) { r = 0.45f; g = 0.27f; b = 0.16f; }
                    if (edge) n *= 0.8f;
                    break;
                case T_COT_TOP: /* a thin mattress, its cloth faded green, a seam and a worn patch */
                    r = 0.42f; g = 0.47f; b = 0.38f; n = 0.85f + 0.2f * n;
                    if (y == 8) n *= 0.75f;
                    if (x > 4 && x < 10 && y > 2 && y < 6) { r = 0.52f; g = 0.52f; b = 0.44f; }
                    if (edge) { r = 0.30f; g = 0.32f; b = 0.34f; n = 1.0f; } /* the frame */
                    break;
                case T_COT_SIDE: /* the mattress's edge over a metal frame on short legs */
                    r = 0.42f; g = 0.47f; b = 0.38f; n = 0.85f + 0.2f * n;
                    if (y >= 11) { r = 0.30f; g = 0.32f; b = 0.34f; n = 1.0f; } /* the rail */
                    if (y >= 13) { r = g = b = 0.10f; n = 1.0f; if (x < 2 || x > 13) { r = 0.30f; g = 0.32f; b = 0.34f; } } /* under it, and the legs */
                    break;
                case T_SIGN: { /* a metal plate, ALTAMAR painted on it, two letters a block, a mark after the name */
                    static const char* const pairs[4] = {"AL", "TA", "MA", "R*"};
                    r = 0.20f; g = 0.24f; b = 0.27f; n = 0.9f + 0.1f * n;
                    if (y < 3 || y > 12) { r = 0.33f; g = 0.37f; b = 0.40f; n = y == 2 || y == 13 ? 0.7f : 1.0f; }
                    const char* pair = pairs[(l - T_SIGN) & 3];
                    for (int k = 0; k < 2; k++) {
                        int lx = x - (2 + 7 * k), ly = y - 4;
                        if (lx < 0 || lx > 4 || ly < 0 || ly > 6) continue;
                        if (sign_letter(pair[k], lx, ly)) { r = 0.90f; g = 0.86f; b = 0.72f; n = rand01(x, y, 77) > 0.15f ? 1.0f : 0.6f; } /* paint, flaking */
                    }
                    break;
                }
                case T_LIT_WINDOW: /* panes of frosted glass lit warm from inside, in a metal frame with a cross */
                    r = 1.00f; g = 0.86f; b = 0.58f; n = 0.92f + 0.1f * n - 0.12f * (fabsf(x - 7.5f) + fabsf(y - 7.5f)) / 15.0f;
                    if (x == 7 || x == 8 || y == 7 || y == 8) { r = 0.33f; g = 0.37f; b = 0.40f; n = 1.0f; }
                    if (x < 2 || y < 2 || x > 13 || y > 13) { r = 0.33f; g = 0.37f; b = 0.40f; n = x == 0 || y == 0 || x == 15 || y == 15 ? 0.7f : 1.0f; }
                    break;
                case T_LAMPPOST: /* a lantern: a warm flame behind frosted glass, in an iron cage */
                    r = 1.00f; g = 0.80f; b = 0.46f;
                    n = 1.05f - 0.35f * ((x - 7.5f) * (x - 7.5f) + (y - 8.5f) * (y - 8.5f)) / 64.0f + 0.06f * n;
                    if (x == 4 || x == 11) { r = 0.22f; g = 0.22f; b = 0.24f; n = 1.0f; } /* the bars */
                    if (y < 3 || y > 12 || x < 2 || x > 13) { r = 0.20f; g = 0.20f; b = 0.22f; n = 0.85f + 0.15f * n; } /* cap, foot and frame */
                    break;
                case T_SHARDS: { /* the crystal: dark, smooth stone, faceted, a cold light alive in its cracks */
                    int facet = ((x * 3 + y * 5) / 7 + (x * 7 - y * 2) / 9) & 3;
                    r = 0.16f + 0.03f * facet; g = 0.18f + 0.03f * facet; b = 0.24f + 0.04f * facet;
                    n = 0.92f + 0.08f * n;
                    if ((x + 2 * y) % 11 == 0 || (3 * x - y + 32) % 13 == 0) { r = 0.55f; g = 0.78f; b = 0.95f; n = 1.0f; } /* the cracks */
                    break;
                }
                case T_COAL_STONE: /* stone with black seams of coal */
                    r = g = b = 0.52f;
                    n = 0.75f + 0.3f * n * (rand01(x / 3, y / 2, 5) > 0.3f ? 1.0f : 0.5f);
                    if (rand01(x / 2, y / 2, 41) > 0.72f) { r = g = 0.11f; b = 0.12f; n = 0.85f + 0.3f * rand01(x, y, 43); }
                    break;
                case T_LUME: { /* pedra-lume: pale crystal, a warm light in its facets */
                    int facet = ((x * 5 + y * 3) / 6 + (x * 2 - y * 7 + 64) / 8) & 3;
                    r = 0.78f + 0.04f * facet; g = 0.74f + 0.03f * facet; b = 0.60f + 0.02f * facet;
                    n = 0.9f + 0.1f * n;
                    if ((2 * x + y) % 9 == 0 || (x - 3 * y + 48) % 11 == 0) { r = 1.0f; g = 0.93f; b = 0.72f; n = 1.0f; }
                    break;
                }
                case T_STOVE_SIDE: /* iron, with an oven door */
                    r = 0.24f; g = 0.24f; b = 0.26f; n = 0.85f + 0.15f * n;
                    if (x > 2 && x < 13 && y > 5 && y < 13) { r = 0.30f; g = 0.30f; b = 0.32f; }
                    if (y == 4 && x > 3 && x < 12) { r = 0.65f; g = 0.63f; b = 0.60f; n = 1.0f; } /* the handle */
                    if (edge) { r = g = b = 0.12f; n = 1.0f; }
                    break;
                default: /* planks */
                    r = 0.70f; g = 0.54f; b = 0.32f;
                    n = (y % 4 == 3 || (x == ((y / 4) % 2 ? 3 : 11) )) ? 0.65f : 0.9f + 0.12f * n;
                    break;
                }
                px[l][y][x][0] = (uint8_t)fminf(255, r * n * 255);
                px[l][y][x][1] = (uint8_t)fminf(255, g * n * 255);
                px[l][y][x][2] = (uint8_t)fminf(255, b * n * 255);
                px[l][y][x][3] = (uint8_t)(a * 255);
            }
    p_glGenTextures(1, &texture_array);
    textures_upload();
    p_glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_LINEAR);
    p_glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    p_glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_REPEAT);
    p_glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_REPEAT);
}
