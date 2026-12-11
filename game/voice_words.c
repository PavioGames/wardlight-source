/* The survivors' words (voice.c): what a player may mean when speaking
 * to them, and the moulds of the words they learned by ear, which the
 * save keeps (save.c, version 33). Before save.c in sim.c's list; the rest
 * of the voice is voice.c. */

#define VOICE_CEPS 12 /* cepstral numbers kept of each frame (voice.c) */

/* What the player meant, as the app understood it. The numbers cross the
 * network (SharedIo voice_intent): the list only grows at the end. */
enum {
    VOICE_NONE,   /* nothing said */
    VOICE_GREET,  /* hello, good morning */
    VOICE_NAME,   /* what is your name */
    VOICE_HOW,    /* how are you */
    VOICE_NEED,   /* what do you need */
    VOICE_WORK,   /* asking them to work (one of the society's) */
    VOICE_YES,    /* accepting what they just offered or asked */
    VOICE_NO,     /* turning it down */
    VOICE_THANKS, /* thank you */
    VOICE_HUH,    /* something said that matched none of these */
    VOICE_THINK,  /* not sure what was said: "hm?" while it is heard again */
    VOICE_INTENTS
};

#define MOULD_FRAMES 48  /* a mould's frames, 20 ms each: a word of up to about a second */
#define MOULD_SCALE 32.0f /* a cepstral number as kept: times this, in a byte */
#define VOICE_MOULDS_MOST 512
#define VOICE_WORDS_EACH 24 /* a survivor's moulds at most */
#define VOICE_FORMS_EACH 2  /* forms of one word a survivor keeps (two accents) */
#define VOICE_KNOWN 0.55f   /* a word this close to a mould (dynamic time warping, a frame on average) is that word */
#define VOICE_WORD_LEAST 4  /* frames (80 ms) of sound that are a word */
enum { MEANS_NOTHING, MEANS_INTENT, MEANS_THING };

/* One word a survivor knows: whose (1 + voice_owner; 0: free), what it
 * means, how it sounds and how many times they heard it. Kept in the save
 * as it is (version 33, VoiceSave). */
typedef struct {
    uint16_t owner;
    uint8_t kind;    /* MEANS_* */
    uint8_t meaning; /* VOICE_* or the thing (a block or item id) */
    uint8_t frames;  /* 1 to MOULD_FRAMES */
    uint8_t heard;   /* times heard, up to 255 */
    uint8_t pitch;   /* half the pitch of who taught it, in Hz (0: none) */
    uint8_t spare;
    int8_t cep[MOULD_FRAMES][VOICE_CEPS]; /* times MOULD_SCALE */
} VoiceMould;
_Static_assert(sizeof(VoiceMould) == 8 + MOULD_FRAMES * VOICE_CEPS, "a mould is kept in the save as it is");
static VoiceMould moulds[VOICE_MOULDS_MOST];

static void reset_voice(void) { memset(moulds, 0, sizeof moulds); }
