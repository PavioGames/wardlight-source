/* Wardlight: time, hashes and noise.
 * Part of the rules (sim.c): no drawing here. */

/* ---- Small helpers ---------------------------------------------------- */

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static void sleep_ms(double ms) {
    if (ms <= 0) return;
    struct timespec ts = {(time_t)(ms / 1000.0), (long)(fmod(ms, 1000.0) * 1e6)};
    nanosleep(&ts, NULL);
}

static uint32_t hash3(int x, int y, int z) {
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + (uint32_t)z * 2147483647u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

static float rand01(int x, int y, int z) { return (hash3(x, y, z) & 0xffffff) / 16777216.0f; }

/* Smooth value noise in 2D. */
static float noise2(float x, float z, int seed) {
    int xi = (int)floorf(x), zi = (int)floorf(z);
    float fx = x - xi, fz = z - zi;
    fx = fx * fx * (3 - 2 * fx);
    fz = fz * fz * (3 - 2 * fz);
    float a = rand01(xi, seed, zi), b = rand01(xi + 1, seed, zi);
    float c = rand01(xi, seed, zi + 1), d = rand01(xi + 1, seed, zi + 1);
    return (a + (b - a) * fx) + ((c + (d - c) * fx) - (a + (b - a) * fx)) * fz;
}

static float fbm(float x, float z, int seed) {
    float sum = 0, amp = 1, norm = 0;
    for (int i = 0; i < 4; i++) {
        sum += noise2(x, z, seed + i * 31) * amp;
        norm += amp;
        amp *= 0.5f;
        x *= 2.03f;
        z *= 2.03f;
    }
    return sum / norm;
}
