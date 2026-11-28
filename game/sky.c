/* Wardlight: the time of day and the sky's colours.
 * Part of the rules (sim.c): no drawing here. */

/* ---- Time of day ------------------------------------------------------ */

/* 0 is midnight, 0.25 sunrise, 0.5 noon, 0.75 sunset. */
static float day_time = 0.3f;
static float time_lock = -1; /* >= 0: the time shown, held for testing */

/* The time the world is shown at: the held time, or the real one. */
static float shown_time(void) { return time_lock >= 0 ? time_lock : day_time; }
static uint32_t day_count; /* full days passed */

typedef struct {
    float sky[3];      /* clear and fog colour */
    float ambient[3];  /* sun or moon light on blocks and creatures */
    float sun_dir[3];  /* towards the sun; the moon is opposite */
    float sun_color[4], moon_color[4];
} Sky;

static float mixf(float a, float b, float t) { return a + (b - a) * t; }
static float smooth01(float e0, float e1, float x) {
    float t = (x - e0) / (e1 - e0);
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    return t * t * (3 - 2 * t);
}

static Sky sky_at(float t) {
    Sky s;
    float a = (t - 0.25f) * 6.2831853f;
    float dx = cosf(a), dy = sinf(a), dz = 0.35f, len = sqrtf(dx * dx + dy * dy + dz * dz);
    s.sun_dir[0] = dx / len; s.sun_dir[1] = dy / len; s.sun_dir[2] = dz / len;
    float e = s.sun_dir[1];                /* the sun's height, -1 to 1 */
    float day = smooth01(-0.12f, 0.22f, e); /* 0 at night, 1 in the day */
    /* Sunrise and sunset: strongest with the sun on the horizon, fading as
     * it climbs and soon after it sets. */
    float dusk = (1.0f - smooth01(0.0f, 0.2f, fabsf(e))) * smooth01(-0.16f, 0.0f, e);
    static const float day_sky[3] = {0.55f, 0.73f, 0.92f}, night_sky[3] = {0.05f, 0.06f, 0.14f};
    static const float dusk_sky[3] = {0.92f, 0.55f, 0.38f};
    static const float day_light[3] = {1.0f, 1.0f, 1.0f}, night_light[3] = {0.20f, 0.22f, 0.33f}; /* dark, but the world keeps its shape */
    static const float dusk_light[3] = {1.0f, 0.78f, 0.62f};
    for (int k = 0; k < 3; k++) {
        s.sky[k] = mixf(mixf(night_sky[k], day_sky[k], day), dusk_sky[k], dusk * 0.6f);
        s.ambient[k] = mixf(mixf(night_light[k], day_light[k], day), dusk_light[k] * day, dusk * 0.5f);
    }
    s.sun_color[0] = 1.0f; s.sun_color[1] = mixf(0.95f, 0.62f, dusk); s.sun_color[2] = mixf(0.78f, 0.35f, dusk);
    s.sun_color[3] = smooth01(-0.12f, 0.02f, e);
    s.moon_color[0] = 0.86f; s.moon_color[1] = 0.88f; s.moon_color[2] = 0.95f;
    s.moon_color[3] = smooth01(-0.12f, 0.02f, -e) * (1.0f - 0.6f * day);
    return s;
}

/* The brightness setting: lifts (or deepens) the dark and leaves full
 * daylight as it is, for screens that show the night too dark. */
static void brighten(Sky* s, int percent) {
    float lift = ((percent <= 0 ? 100 : percent) - 100) / 100.0f; /* -0.5 to 0.5 */
    for (int k = 0; k < 3; k++) {
        s->ambient[k] = fmaxf(0.03f, s->ambient[k] + lift * 0.3f * (1.0f - s->ambient[k]));
        s->sky[k] = fmaxf(0.0f, s->sky[k] + lift * 0.12f * (1.0f - s->sky[k]));
    }
}

/* The other side has no sun and no moon: a dim violet night that never ends. */
static Sky other_sky(void) {
    Sky s;
    memset(&s, 0, sizeof s);
    s.sky[0] = 0.10f; s.sky[1] = 0.07f; s.sky[2] = 0.15f;
    s.ambient[0] = 0.24f; s.ambient[1] = 0.19f; s.ambient[2] = 0.32f;
    s.sun_dir[1] = -1;
    return s;
}
