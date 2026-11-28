/* Wardlight: the free geography (terrain 2, world.c) seen from above, as a
 * picture: the sea and its depth, the rivers and lakes, the beaches, the
 * grass by its height, the bare stone of the ranges, shaded as by a low sun
 * from the north-west. What the generator makes, without making a world.
 *
 *   terrain-map <out.ppm> [seed] [blocks across] [pixels across]
 *
 * (built and run by tools/terrain_map.sh). Centred on the world's start,
 * the middle of a world without a border. Prints how much of it is sea,
 * river and lake, and the highest ground. */
#include "../sim.c"
#include "../net.c"

static void play_sound(int id, float gain, float pan, float pitch) { (void)id; (void)gain; (void)pan; (void)pitch; }
static int has_sound(int id) { (void)id; return 1; }
static void play_player(int which, float gain) { (void)which; (void)gain; }
static int has_player_sound(int which) { (void)which; return 1; }
static void say_hint(int which, double again) { (void)which; (void)again; }
static double hint_silence(void) { return 1000; }
static void read_note_aloud(int note) { (void)note; }
static int is_phone_note(int note) { (void)note; return 0; }
static int hum_plays(void) { return 0; }

int main(int argc, char** argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: terrain-map out.ppm [seed] [blocks across] [pixels across]\n");
        return 2;
    }
    world_seed = argc > 2 ? atoi(argv[2]) : 7;
    int across = argc > 3 ? atoi(argv[3]) : 4096, pixels = argc > 4 ? atoi(argv[4]) : 1024;
    dims[0].chunks = 2048; /* a world without a border: the start in its middle */
    dims[0].height = WY_GEOGRAPHY;
    world_shape(TERRAIN_GEOGRAPHY);
    int mid = dims[0].chunks * CHUNK / 2, step = across / pixels > 0 ? across / pixels : 1;
    int* ground = malloc(sizeof(int) * (size_t)pixels * pixels);
    int* water = malloc(sizeof(int) * (size_t)pixels * pixels);
    int* top = malloc(sizeof(int) * (size_t)pixels * pixels);
    uint8_t* rgb = malloc((size_t)pixels * pixels * 3);
    if (!ground || !water || !top || !rgb) return 1;
    long sea = 0, inland = 0, land = 0;
    int highest = 0;
    for (int j = 0; j < pixels; j++)
        for (int i = 0; i < pixels; i++) {
            Geo g = geography_at(mid - across / 2 + i * step, mid - across / 2 + j * step);
            ground[j * pixels + i] = g.ground;
            water[j * pixels + i] = g.water;
            top[j * pixels + i] = g.top;
            if (g.water >= 0 && g.water == SEA_GEOGRAPHY && g.ground < SEA_GEOGRAPHY) sea++;
            else if (g.water >= 0) inland++;
            else land++;
            if (g.ground > highest) highest = g.ground;
        }
    for (int j = 0; j < pixels; j++)
        for (int i = 0; i < pixels; i++) {
            int k = j * pixels + i, g = ground[k];
            int west = ground[j * pixels + (i > 0 ? i - 1 : i)], north = ground[(j > 0 ? j - 1 : j) * pixels + i];
            float shade = 1.0f + (float)((g - west) + (g - north)) * 0.06f / (float)step;
            shade = shade < 0.55f ? 0.55f : shade > 1.35f ? 1.35f : shade;
            float r, gr, b;
            if (water[k] >= 0) {
                float deep = (float)(water[k] - g) / 60.0f;
                deep = deep > 1 ? 1 : deep;
                int river = !(water[k] == SEA_GEOGRAPHY && g < SEA_GEOGRAPHY);
                r = river ? 0.25f : 0.10f * (1 - deep) + 0.02f;
                gr = river ? 0.55f : 0.40f * (1 - deep) + 0.10f;
                b = river ? 0.85f : 0.75f * (1 - deep * 0.5f) + 0.15f;
                shade = 1;
            } else if (top[k] == SAND) {
                r = 0.86f, gr = 0.80f, b = 0.56f;
            } else if (top[k] == STONE) {
                float hi = (float)(g - SEA_GEOGRAPHY - 100) / 120.0f;
                hi = hi < 0 ? 0 : hi > 1 ? 1 : hi;
                r = gr = b = 0.48f + 0.45f * hi;
            } else {
                float hi = (float)(g - SEA_GEOGRAPHY) / 110.0f;
                hi = hi < 0 ? 0 : hi > 1 ? 1 : hi;
                r = 0.25f + 0.30f * hi, gr = 0.55f - 0.10f * hi, b = 0.20f + 0.12f * hi;
            }
            rgb[k * 3] = (uint8_t)fminf(255, r * shade * 255);
            rgb[k * 3 + 1] = (uint8_t)fminf(255, gr * shade * 255);
            rgb[k * 3 + 2] = (uint8_t)fminf(255, b * shade * 255);
        }
    /* The start, as a small red cross. */
    for (int d = -4; d <= 4; d++) {
        int c = pixels / 2;
        for (int t = 0; t < 2; t++) {
            int k = t ? (c + d) * pixels + c : c * pixels + c + d;
            rgb[k * 3] = 230, rgb[k * 3 + 1] = 30, rgb[k * 3 + 2] = 30;
        }
    }
    FILE* f = fopen(argv[1], "wb");
    if (!f) return 1;
    fprintf(f, "P6\n%d %d\n255\n", pixels, pixels);
    fwrite(rgb, 1, (size_t)pixels * pixels * 3, f);
    fclose(f);
    long all = (long)pixels * pixels;
    printf("terrain-map: %d x %d blocks around the start (seed %d): sea %.0f%%, rivers and lakes %.1f%%, land %.0f%%; the highest ground %d (the sea at %d, the world %d high)\n",
           across, across, world_seed, 100.0 * sea / all, 100.0 * inland / all, 100.0 * land / all, highest, SEA_GEOGRAPHY, WY_GEOGRAPHY);
    return 0;
}
