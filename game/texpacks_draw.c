/* Wardlight: texture packs on the GPU, and the exporter. Drawing only
 * (see blocks.c); the packs and their table are texpacks.c, which net.c
 * includes. */

static int texture_pack_shown; /* 0: the game's; else 1 + its index in texture_packs (-1: a host's, net.c) */
static int texture_shown_size; /* the GPU's layers are this many pixels a side */

/* The side of the GPU's layers for a pack of this resolution at this
 * graphics quality: Light at most 16, Medium 32, Fine the pack's. */
static int texture_size_for(int resolution, int quality) {
    int most = quality >= GRAPHICS_FINE ? PACK_RESOLUTION_MOST : quality >= GRAPHICS_MEDIUM ? 32 : TEX;
    return resolution > most ? most : resolution < TEX ? TEX : resolution;
}

/* Sends every layer to the GPU at size x size: the table's picture made
 * smaller (texture_reduce: an average over each square, by alpha, so that
 * the edges of leaves and glass do not darken), or the game's own made
 * larger pixel by pixel. A table from a host (net.c) is never wider than
 * size asks, so it goes as it is. Returns the bytes the layers take on the GPU, their smaller
 * copies with them. */
static size_t textures_show(int size) {
    int layers = LAYERS + mod_layers;
    uint8_t* out = malloc((size_t)layers * size * size * 4);
    if (!out) return 0;
    for (int l = 0; l < layers; l++) {
        uint8_t* dst = out + (size_t)l * size * size * 4;
        const PackTexture* t = NULL;
        char name[64];
        if (texture_table.count && texture_name(l, name, sizeof name))
            for (int i = 0; i < texture_table.count && !t; i++)
                if (!strcmp(texture_table.tex[i].name, name)) t = &texture_table.tex[i];
        if (t && texture_table.resolution >= size && texture_table.resolution % size == 0) { /* never made larger: a size divides it */
            texture_reduce(t->px, texture_table.resolution, dst, size);
        } else {
            int step = size / TEX;
            for (int y = 0; y < size; y++)
                for (int x = 0; x < size; x++) memcpy(dst + ((size_t)y * size + x) * 4, texture_px[l][y / step][x / step], 4);
        }
    }
    p_glBindTexture(GL_TEXTURE_2D_ARRAY, texture_array);
    p_glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, size, size, layers, 0, GL_RGBA, GL_UNSIGNED_BYTE, out);
    p_glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
    free(out);
    texture_shown_size = size;
    return (size_t)layers * size * size * 4 * 4 / 3;
}

/* Shows pack k (0: the game's own pictures) at the graphics quality given,
 * reading it again only if it is another pack. */
static void texture_pack_show(int k, int quality) {
    if (k < 0 || k > texture_pack_count) k = 0;
    double start = now_ms();
    int read = k != texture_pack_shown || (k && !texture_table.count);
    if (read) texture_table_load(k);
    int size = texture_size_for(k ? texture_table.resolution : TEX, quality);
    size_t gpu = textures_show(size);
    size_t table = 0;
    for (int i = 0; i < texture_table.count; i++) table += (size_t)texture_table.resolution * texture_table.resolution * 4;
    texture_pack_shown = k;
    if (k) printf("blocks: texture pack %s (%s, %s): %d pictures of %dx%d, shown at %dx%d; %zu KB on the GPU, %zu KB kept; %.0f ms\n",
                  texture_table.pack, texture_table.author[0] ? texture_table.author : "?",
                  texture_table.version[0] ? texture_table.version : "?", texture_table.count, texture_table.resolution,
                  texture_table.resolution, size, size, gpu / 1024, table / 1024, now_ms() - start);
    else printf("blocks: the game's own textures\n");
    fflush(stdout);
}

/* ---- Writing the game's pictures out (the exporter) ---- */

static uint32_t png_crc(uint32_t crc, const uint8_t* p, size_t n) {
    static uint32_t table[256];
    if (!table[1])
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
    crc = ~crc;
    while (n--) crc = table[(crc ^ *p++) & 255] ^ (crc >> 8);
    return ~crc;
}

static void png_chunk(FILE* f, const char* type, const uint8_t* data, uint32_t n) {
    uint8_t head[8] = {(uint8_t)(n >> 24), (uint8_t)(n >> 16), (uint8_t)(n >> 8), (uint8_t)n};
    memcpy(head + 4, type, 4);
    fwrite(head, 1, 8, f);
    if (n) fwrite(data, 1, n, f);
    uint32_t crc = png_crc(png_crc(0, head + 4, 4), data, n);
    uint8_t tail[4] = {(uint8_t)(crc >> 24), (uint8_t)(crc >> 16), (uint8_t)(crc >> 8), (uint8_t)crc};
    fwrite(tail, 1, 4, f);
}

/* Writes a 16 x 16 RGBA picture as a PNG (stored, not compressed: a few
 * hundred bytes either way). Returns 0 if it could not be written. */
static int write_png16(const char* path, const uint8_t px[TEX][TEX][4]) {
    enum { RAW = TEX * (1 + TEX * 4) };
    uint8_t raw[RAW], idat[2 + 5 + RAW + 4];
    for (int y = 0; y < TEX; y++) {
        raw[y * (1 + TEX * 4)] = 0; /* no filter */
        memcpy(raw + y * (1 + TEX * 4) + 1, px[y], TEX * 4);
    }
    uint32_t a = 1, b = 0;
    for (int i = 0; i < RAW; i++) {
        a = (a + raw[i]) % 65521;
        b = (b + a) % 65521;
    }
    uint8_t* q = idat;
    *q++ = 0x78, *q++ = 0x01;                                                            /* zlib, no compression */
    *q++ = 1, *q++ = RAW & 255, *q++ = RAW >> 8, *q++ = ~RAW & 255, *q++ = (~RAW >> 8) & 255; /* one stored block */
    memcpy(q, raw, RAW);
    q += RAW;
    uint32_t adler = b << 16 | a;
    *q++ = (uint8_t)(adler >> 24), *q++ = (uint8_t)(adler >> 16), *q++ = (uint8_t)(adler >> 8), *q++ = (uint8_t)adler;
    FILE* f = fopen(path, "wb");
    if (!f) return 0;
    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    const uint8_t ihdr[13] = {0, 0, 0, TEX, 0, 0, 0, TEX, 8, 6, 0, 0, 0}; /* 8 bits, RGBA */
    fwrite(sig, 1, 8, f);
    png_chunk(f, "IHDR", ihdr, 13);
    png_chunk(f, "IDAT", idat, (uint32_t)(q - idat));
    png_chunk(f, "IEND", NULL, 0);
    return fclose(f) == 0;
}

/* Writes the game's own pictures into dir as a pack (pack.txt, one PNG a
 * layer packs replace) and spoilers.txt, the story's ones, one a line.
 * Returns how many pictures were written, or -1. */
static int texture_export(const char* dir) {
#ifdef _WIN32
    win_mkdir(dir);
#else
    mkdir(dir, 0755);
#endif
    char path[1200], name[64];
    snprintf(path, sizeof path, "%s/pack.txt", dir);
    FILE* f = fopen(path, "w");
    if (!f) return -1;
    fprintf(f, "name = Wardlight\nauthor = Pavio Games\nversion = %d\nresolution = %d\n", WARDLIGHT_UPDATE, TEX);
    fclose(f);
    snprintf(path, sizeof path, "%s/spoilers.txt", dir);
    FILE* spoilers = fopen(path, "w");
    if (!spoilers) return -1;
    fprintf(spoilers, "# Pictures that give away the story: left out of the public mods repository.\n");
    int written = 0;
    for (int l = 0; l < LAYERS + mod_layers; l++) {
        if (!texture_name(l, name, sizeof name)) continue;
        snprintf(path, sizeof path, "%s/%s.png", dir, name);
        if (!write_png16(path, (const uint8_t (*)[TEX][4])texture_px[l])) continue;
        written++;
        if (l < LAYERS && texture_names[l].spoiler) fprintf(spoilers, "%s.png\n", name);
    }
    fclose(spoilers);
    return written;
}
