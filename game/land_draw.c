/* Wardlight: the land's edges as a player's screen draws them (land.c's
 * land_border fills Seat.land_shown while it matters: a tool in hand, or
 * the first seconds in land they may not build in). A low see-through band
 * along each claim's rectangles, round the player's height, fading with
 * the distance from them, so that only the edge near them shows: one draw
 * call, its vertices made again only when the rectangles change, and
 * nothing at all while nothing is shown. Drawing only.
 * Part of the game's one translation unit: included by blocks.c, in its
 * order (see the list there). */

#define LAND_BAND_VERTICES (LAND_SHOWN * 4 * 6)

/* One side of a rectangle, from a to b on the ground: two triangles of
 * x, the band's height (0 its foot, 1 its top), z, how far along (blocks)
 * and whether the player may build inside (1) or not (0). */
static int land_band_side(float (*out)[5], int n, float ax, float az, float bx, float bz, float along, float may) {
    float len = fabsf(bx - ax) + fabsf(bz - az);
    const float v[6][5] = {{ax, 0, az, along, may}, {bx, 0, bz, along + len, may}, {bx, 1, bz, along + len, may},
                           {ax, 0, az, along, may}, {bx, 1, bz, along + len, may}, {ax, 1, az, along, may}};
    memcpy(out[n], v, sizeof v);
    return n + 6;
}

/* The band round each rectangle shown (inclusive columns: the edge is at
 * x0 and at x1 + 1) into out (room for LAND_BAND_VERTICES). Returns the
 * vertices. */
static int land_band(const Seat* s, float (*out)[5]) {
    int n = 0;
    for (int k = 0; k < s->land_shown_count && k < LAND_SHOWN; k++) {
        const int16_t* r = &s->land_shown[k * 4];
        float x0 = r[0], z0 = r[1], x1 = r[2] + 1.0f, z1 = r[3] + 1.0f;
        float may = s->land_shown_may[k] ? 1.0f : 0.0f, w = x1 - x0, d = z1 - z0;
        n = land_band_side(out, n, x0, z0, x1, z0, 0, may);
        n = land_band_side(out, n, x1, z0, x1, z1, w, may);
        n = land_band_side(out, n, x1, z1, x0, z1, w + d, may);
        n = land_band_side(out, n, x0, z1, x0, z0, w + d + w, may);
    }
    return n;
}
