/* Wardlight: what the rules want heard. They name sounds and ask for
 * them; whoever includes sim.c plays them (audio.c in the game) or does not
 * (the tests, a server).
 * Part of the rules (sim.c): no sound device here. */

/* ---- Sounds ----------------------------------------------------------- */

/* The first ones are made up from noise when their file is missing
 * (make_sound); the rest are only files, and play a made-up one in their
 * place (sound_stand_in) or nothing. */
enum { SND_STEP, SND_STEP2, SND_BREAK, SND_PLACE, SND_JUMP, SND_SPLASH, SND_CHIRP, MADE_SOUNDS,
       SND_BREAK_STONE = MADE_SOUNDS, SND_CRAFT, SND_CRAFT_FAIL, SND_PICKUP, SND_PICK_STONE, SND_AXE_WOOD, SND_HAND_HIT,
       SND_NO_TOOL, SND_KNIFE_WOOD, SND_SAW, SND_HIT, SND_EAT_BERRIES, SND_COOK, SND_FRY, SND_COAT, SND_CREATURE,
       SND_CREATURE_HURT, SND_GLASS_BREAK, SND_NOC_BREATH, SND_NOC_NOTICE, SND_NOC_DRAG, SND_NOC_FADE, SND_BEACON_ON,
       SND_RIFT_CLOSE, SND_PHONE_BUZZ, SND_PHONE_AUDIO, SND_PAPER, SND_ACHIEVEMENT, SND_SURVIVOR_ARRIVES, SOUNDS };

/* The protagonist's own sounds and the short hint lines they say. */
enum { PS_GRAB, PS_STRUGGLE, PS_FREE, PS_TAKEN, PS_WAKE_OTHER, PS_BACK, PS_HURT, PS_FAINT, PS_EAT, PS_SHELTER, PS_WAKE,
       PS_COLD, PS_WARM, PS_HUNGRY, PLAYER_SOUNDS };
enum { HINT_COLD_1, HINT_COLD_2, HINT_FREEZING, HINT_HUNGRY, HINT_STARVING, HINT_DUSK, HINT_MIST, HINT_NOC,
       HINT_SHELTER, HINT_WARM, HINT_TOOL, HINT_NOTE, HINT_BEACON, HINT_OTHER_SIDE, HINT_HUM, HINTS };

/* Their names: the sound files' (audio.c), and how a client of another
 * build knows which sound a host means (schema.c). */
static const char* const sound_names[SOUNDS] = {
    "step", "step2", "break", "place", "jump", "splash", "chirp", "break_stone", "craft", "craft_fail", "pickup",
    "pick_stone", "axe_wood", "hand_hit", "no_tool", "knife_wood", "saw", "hit", "eat_berries", "cook", "fry", "coat",
    "creature", "creature_hurt", "glass_break", "noc_breath", "noc_notice", "noc_drag", "noc_fade", "beacon_on",
    "rift_close", "phone_buzz", "phone_audio", "paper", "achievement", "survivor_arrives"};
static const char* const player_sound_names[PLAYER_SOUNDS] = {"grab", "struggle", "free", "taken", "wake_other",
                                                              "back", "hurt", "faint", "eat", "shelter", "wake", "cold",
                                                              "warm", "hungry"};
static const char* const hint_names[HINTS] = {"cold_1", "cold_2", "freezing", "hungry", "starving", "dusk", "mist",
                                              "noc", "shelter", "warm", "tool", "note", "beacon", "other_side", "hum"};

/* Asked of whoever includes sim.c. */
static void play_sound(int id, float gain, float pan, float pitch); /* SND_*: pan -1 (left) to 1, pitch 1 as recorded */
static int has_sound(int id);              /* it has a recording (else a made-up stand-in, or silence) */
static void play_player(int which, float gain); /* PS_* */
static int has_player_sound(int which);    /* the protagonist's voice has that sound */
static void say_hint(int which, double again); /* HINT_*, unless said in the last [again] seconds */
static double hint_silence(void);          /* seconds since the protagonist last said a hint */
static void read_note_aloud(int note);     /* the note or the phone's messages, in a voice (or SPEECH_REUNION) */
#define SPEECH_REUNION 240                 /* read_note_aloud: Caio and his mother meeting again */
static int is_phone_note(int note);        /* a phone, with voice messages */
static int hum_plays(void);                /* the hum of the way back has its own sound going */

/* Whoever has other players in the game (net.c) hears of each sound that
 * comes from a place here, to let those near it hear it too. */
static void (*sounds_tap)(int id, float x, float y, float z, float pitch);

/* A sound coming from x, y, z as the player at p hears it: panned and
 * quieter with distance. */
/* The gain under which a sound from a place is lost under the rest (the
 * wind alone is 0.12 or more): about 70 blocks away. */
#define SOUND_UNHEARD 0.045f

static void play_from(int id, const Player* p, float x, float y, float z, float pitch) {
    float dx = x - p->x, dy = y - (p->y + EYE_HEIGHT), dz = z - p->z;
    float dist = sqrtf(dx * dx + dy * dy + dz * dz) + 0.001f;
    float pan = (dx * cosf(p->yaw) + dz * sinf(p->yaw)) / dist, gain = 0.9f / (1.0f + 0.25f * dist);
    step_asks[ASK_SOUND]++;
    if (gain < SOUND_UNHEARD) step_asks[ASK_SOUND_FAR]++;
    play_sound(id, gain, pan * 0.8f, pitch);
}

/* Plays a sound coming from a block, for the player at p (the one the
 * rules are acting for) and for the other players near it. */
static void play_at(int id, const Player* p, float x, float y, float z, float pitch) {
    play_from(id, p, x, y, z, pitch);
    if (sounds_tap) sounds_tap(id, x, y, z, pitch);
}

/* Stone and anything built of it, for the sound it makes. */
static int is_stony(int b) {
    if (is_mod_block(b)) return mod_things[b].tool == PICK;
    return b == STONE || b == STONE_BRICKS || b == BRICKS || b == PLASTER || b == ROOF || b == KILN || b == STOVE ||
           b == SHADE || b == LAMP || b == COAL_STONE || b == LUME;
}

/* A blow at a block that does not break yet: the tool on it, or a hand. */
static int blow_sound(int b) {
    int wood = b == WOOD || b == PLANKS;
    if (is_stony(b)) return me->inventory[PICK] && has_sound(SND_PICK_STONE) ? SND_PICK_STONE : SND_BREAK_STONE;
    if (wood) return me->inventory[AXE] && has_sound(SND_AXE_WOOD) ? SND_AXE_WOOD : SND_HAND_HIT;
    return SND_BREAK;
}

static int break_sound(int b) { return b == GLASS ? SND_GLASS_BREAK : is_stony(b) ? SND_BREAK_STONE : SND_BREAK; }

/* What making a recipe (the app's 8 bytes, see Survival) sounds like: meat
 * on the fire or in the pan, a coat put on, wood cut with the tool it needs;
 * the rest is tying and fitting things together. */
static int craft_sound(const uint8_t* recipe) {
    int out = recipe[4] < PALETTE_SIZE ? palette[recipe[4]] : AIR;
    int tool = recipe[7] < PALETTE_SIZE ? palette[recipe[7]] : AIR;
    int id = out == COOKED_MEAT || out == COOKED_EGG ? SND_COOK : out == FRIED_MEAT ? SND_FRY : out == COAT ? SND_COAT
           : tool == SAW ? SND_SAW : tool == KNIFE ? SND_KNIFE_WOOD : SND_CRAFT;
    return has_sound(id) ? id : SND_CRAFT;
}
