/* Wardlight: the shared input and statistics block. The app writes
 * input and settings, the game writes what it shows. On Android it is a
 * file both map (BlocksSession.kt reads it, so
 * offsets must match); the PC version fills it itself (platform_sdl.c). */
#ifndef BLOCKS_SHARED_IO_H
#define BLOCKS_SHARED_IO_H

#include <stddef.h>
#include <stdint.h>

#define IO_MAGIC 0x49425048u /* "HPBI" */
#define IO_SIZE 1152

typedef struct {
    uint32_t magic;
    uint32_t version;
    /* Written by the app. */
    float move_x;      /* strafe, -1 (left) to 1 (right) */
    float move_y;      /* -1 (back) to 1 (forward) */
    float look_yaw;    /* radians, accumulated since start */
    float look_pitch;  /* radians, accumulated since start */
    int32_t jump;      /* 1 while the jump button is held */
    int32_t breaks;    /* incremented on each tap: break the aimed block */
    int32_t places;    /* incremented on each place press */
    int32_t quit;      /* 1: exit */
    float look_rate_yaw;   /* radians per second, from a controller stick */
    float look_rate_pitch; /* radians per second */
    int32_t selected;  /* index into the building palette (palette[] below) */
    int32_t crafts;    /* incremented on each request to make blocks with craft[] */
    uint8_t craft[8];  /* palette index and amount of up to two inputs (255: none), then of the output, then
                        * the palette index of the workstation it needs nearby and of the tool it needs (255: none) */
    /* Written by the game. */
    int32_t ready;     /* 1 once the world is built and frames are shown */
    int32_t frames;
    float fps;         /* over the last second */
    float frame_ms;    /* CPU + GPU time of one frame, over the last second */
    int32_t triangles; /* in the last frame */
    int32_t chunks;    /* drawn in the last frame */
    float build_ms;    /* time to generate and mesh the world */
    int32_t width;
    int32_t height;
    int32_t scale_percent; /* dynamic resolution: share of width and height drawn */
    int32_t creatures;     /* drawn in the last frame */
    int32_t saves;         /* times the world was written to its save file */
    int32_t clock_minutes; /* time of day in the game, minutes after midnight */
    int32_t day;           /* days passed in this world, from 1 */
    int32_t finished;      /* 1 once the game has saved and is about to exit normally */
    int32_t reserved_out;
    int16_t counts[16];    /* the first 16 of all_counts below */
    int32_t health_tenths; /* the player's health, 0-100 (MAX_HEALTH is 10 points) */
    int32_t deaths;        /* times the player fainted and woke up at the start */
    int32_t hurts;         /* incremented each time the player is hurt */
    int32_t night_near;    /* night creatures within 24 blocks */
    /* Written by the app: the pause menu and the in-game settings. */
    int32_t paused;        /* 1: the world stands still (it is still drawn, at 30 fps) */
    int32_t view_distance; /* blocks; 0: the mode's default */
    int32_t volume_percent;
    int32_t fps_setting;   /* 0: the command line's limit, -1: none, else the limit */
    int32_t scale_percent_max; /* 3D resolution, 50-100 (0: 100); dynamic resolution stays below it */
    /* Written by the game: the beacons (the world's goal). */
    int32_t beacons;       /* in the world (0 in the benchmark) */
    int32_t beacons_lit;
    int32_t beacon_angle;  /* degrees from where the player looks to the nearest unlit beacon, right positive */
    int32_t beacon_distance; /* blocks to it */
    int32_t goal_done;     /* 1 once every beacon is lit */
    int32_t play_seconds;  /* time played in this world */
    int32_t done_seconds;  /* time played when the last beacon was lit */
    int32_t mist_percent;  /* how thick the mist is where the player stands */
    int32_t aiming_beacon; /* 1: the crosshair is on an unlit beacon */
    /* Written by the game: the story (grabs, shelters, notes, the other side). */
    int32_t story_flags;   /* STORY_* bits below */
    int32_t grab_percent;  /* while grabbed: how far the player has got free, 0-100 */
    int32_t notes_opened;  /* incremented each time the player opens a note */
    int32_t note_id;       /* the note opened last */
    int32_t notes_found;   /* one bit per note found */
    int32_t takes;         /* times the player was dragged away */
    /* Written by the game: survival (from offset 256, see Survival). */
    int16_t all_counts[48]; /* blocks and items carried, in palette order (unlimited in creative mode) */
    int32_t food_tenths;   /* how full the player is, 0-100 */
    int32_t warmth_tenths; /* how warm, 0-100 */
    int32_t survival_flags; /* SURVIVAL_* bits below */
    int32_t dig_percent;   /* how far the aimed block is from breaking, 0-100 (0: not started) */
    int32_t picks;         /* incremented each time something is picked up or hunted */
    int32_t picked;        /* palette index of what was picked up last */
    int32_t needs;         /* incremented each time something needs a tool the player does not carry */
    int32_t needed;        /* palette index of that tool */
    int32_t eats;          /* incremented each time the player eats */
    /* Written by the app: a setting. */
    int32_t brightness_percent; /* how much the dark is lifted, 50-150 (0: 100) */
    /* Written by the game: talking to a survivor (survivors.c). */
    int32_t talks;         /* incremented each time the player talks to one */
    int32_t talk_who;      /* CAST_* (0-9), or 10 for a person drawn from the seed */
    int32_t talk_kind;     /* TALK_* (survivors.c; the app's SurvivorLines.KINDS) */
    /* talk_variant, bits 0-15: which line of that kind (the app takes it
     * modulo how many it has); 16-27: 1 + whom the line is about (a cast
     * member, or CAST_COUNT + a drawn name; 0 none); 28: said to another of
     * the society, for the player to overhear (society.c, Talk). */
    int32_t talk_variant;
    int32_t talk_name;     /* a drawn person's: index into surv_names */
    int32_t talk_trade;    /* into surv_trades */
    int32_t talk_temper;   /* into surv_tempers */
    int32_t talk_belief;   /* into surv_beliefs */
    int32_t talk_index;    /* which survivor (for deal_index) */
    int32_t talk_request[2]; /* what they ask for: (palette index + 1) | count << 8, 0: nothing (or no request open) */
    int32_t talk_offer[3];   /* their trade, if it can be made today: two wants and what they give, the same way */
    /* Written by the app: a deal from the speech panel. */
    int32_t deals;         /* incremented to make one */
    int32_t deal_index;    /* talk_index of the survivor */
    int32_t deal_kind;     /* 0: hand over what they asked for; 1: their trade */
    /* Written by the game. */
    int32_t bags;          /* incremented each time the player takes back the bag left on fainting */
    /* Written by the game: the bag's limit and the chests (storage.c). */
    int32_t bag_kinds;     /* different things carried (the bag takes BAG_KINDS, STACK of each) */
    int32_t bag_full;      /* incremented when something did not fit in the bag */
    int32_t chest_open;    /* the chest whose screen is up, or -1 */
    int32_t chest_events;  /* incremented when something about a chest should be said (chest_said) */
    int32_t chest_said;    /* 1: not empty, so it cannot be broken; 2: full; 3: no room for another chest */
    int32_t chest_kinds;   /* different things in the open chest */
    /* Written by the app: the chest screen. */
    int32_t chest_moves;   /* incremented to move things between the bag and the open chest */
    int32_t chest_move_thing; /* palette index */
    int32_t chest_move_n;  /* how many: into the chest if positive, out of it if negative */
    int32_t chest_closes;  /* incremented to close the chest screen */
    /* Written by the game. */
    int16_t base_counts[48];  /* in palette order: the bag and the chests of the base, what recipes and building use */
    int16_t chest_counts[48]; /* in palette order: what the open chest holds */
    /* Written by the app (or the game's own note screen): a recorder's voice. */
    int32_t voice_plays;   /* incremented to play voice/<voice_name>.ogg; 0 stops nothing */
    char voice_name[32];   /* letters, digits and _ only */
    int32_t voice_stops;   /* incremented to stop it */
    /* Written by the game: the voice message speaking. */
    int32_t voice_playing; /* the voice_plays count it answers, or 0 when none speaks */
    int32_t voice_pos_ms;  /* how far it has gone */
    int32_t voice_length_ms;
    /* Written by the app: the player's own settings (the pause menu). */
    int32_t drop_on_break;   /* 1: what breaking gives lies on the ground, to walk over; 0: straight to the bag */
    int32_t craft_bag_first; /* 1: recipes take from the bag before the base's chests; 0: chests first */
    int32_t tips_off;        /* 1: no first-time tips */
    /* Written by the app at the start, then by the game: tips already shown (bit n: TIP_*). */
    int32_t tips_seen;
    /* Written by the game. */
    int32_t drops;           /* things lying on the ground where blocks broke */
    int32_t tip;             /* the tip on screen: TIP_* + 1, or 0 */
    /* Written by the app: more of the player's own settings. */
    int32_t auto_jump;       /* 1: walking into a one-block step climbs it */
    int32_t fov_degrees;     /* vertical field of view; 0: 70 */
    /* Written by the game: where the bag left on fainting lies. */
    int32_t bag_shown;       /* 1: there is one in this world, and the player is not on the other side */
    int32_t bag_angle;       /* degrees from where the player looks to it, right positive */
    int32_t bag_distance;    /* blocks to it */
    /* Written by the game: playing together (bytes 792 to 851 are for this). */
    int32_t portal_waits;    /* incremented each time the portal does not open because someone of the player's group is far */
    /* Written by the app (or the game's own menu): the player's group. */
    int32_t group_asks;      /* incremented to ask for what group_ask says */
    int32_t group_ask;       /* 1 | seat << 8: invite the player in that seat; 2: accept the invitation; 3: decline it; 4: leave the group;
                              * 5: stay when the group goes (through a portal, into a laboratory); 6: go with it again */
    /* Playing together: a client shows its own player moving at once (predict.c). */
    int32_t move_seq;        /* written by the game for the host: this frame's asks, numbered */
    int32_t move_acked;      /* written by the host: the last of those asks its rules have used */
    int32_t host_word;       /* written by a joined game: 0 the host is there; 1 it stepped away (paused, minimized); 2 no word from it lately */
    /* Written by the game (each end's own): the app's group panel. */
    uint8_t group_seats[8];  /* a byte for each of the first 8 seats: GROUP_SEEN_* (seats.c) as this player sees it (all seats: NativeGame.groupView) */
    int32_t group_names;     /* incremented when the group panel changed: the app reads it anew (NativeGame.groupView) */
    /* Written by the game when a host refused it for another version (exit code 6). */
    int32_t host_update;     /* the host's update (versionCode); 0: it did not say */
    int32_t own_update;      /* this game's (WARDLIGHT_UPDATE) */
    int32_t group_staying;   /* written by the game (each end's own): bit n, the player in seat n stays when their group goes */
    /* Written by the app (or the game's own screen): the texture pack this player is shown (texpacks.c). */
    int32_t pack_asks;       /* incremented to ask for what pack_ask says */
    int32_t pack_ask;        /* 0: the game's own textures; n: the list's pack n (from 1), + 256 (TEXPACK_ASK_LOCK) from the host: everyone is shown it */
    /* Written by the game: the list of texture packs to choose from changed, or what is shown (NativeGame.packsView). */
    int32_t packs_told;
    /* Written by the game: memory (bytes 852 to 911 are for this). */
    int32_t memory_mb;       /* what the game takes now, as it counts it (memory.c) */
    int32_t memory_limit_mb; /* the ceiling it keeps under; 0: none */
    int32_t memory_cut;      /* how much it is letting go of to keep under it, 0 (nothing) to 4 */
    int32_t memory_view;     /* how far the screen may show because of that, in blocks; 0: as the settings say */
    /* Written by the app: the saw (block forms, world.c). The player asks;
     * the game decides what is cut, from where they stand and aim. */
    int32_t cut_asks;        /* incremented to cut the aimed block into cut_shape */
    int32_t cut_shape;       /* the shape chosen: SHAPE_HALF to SHAPE_STAIR_OUTER (world.c) */
    /* Written by the game. */
    int32_t cuts;            /* incremented each time the saw cut a block, or the chisel took a cube */
    /* Written by the app (each end's own: never sent to a host). */
    int32_t graphics_quality; /* the settings' "Qualidade gráfica": 0 light (as always), 1 medium, 2 fine (mesh.c, GRAPHICS_*) */
    /* The settings' "Avançado" (Imagem): the look made the player's own,
     * never letting them see more than the rules' mist does. */
    int32_t mist_more;       /* "Névoa mais densa": 0 as the rules have it, 1 thicker, 2 thickest */
    int32_t light_glow;      /* "Brilho das luzes", the finest graphics': percent of their own (50, 100, 150, 200; 0 is 100) */
    int32_t air_sharp;       /* "Nitidez do ar", the finest graphics': 0 normal (a sixteenth of the pixels), 1 sharp (a quarter) */
    uint8_t reserved_b[16];  /* to byte 911 */
    /* Written by the game: the laboratory (lab.c), 912-971. */
    int32_t lab_flags;       /* LAB_* bits below */
    int32_t lab_generators;  /* running, of 3 */
    int32_t lab_slams;       /* incremented when the door slams behind the player going in */
    int32_t lab_powers;      /* incremented when a generator starts */
    int32_t lab_caught;      /* incremented when the Porteiro catches the player */
    int32_t lab_dones;       /* incremented when the laboratory is completed with the player in it */
    int32_t lab_apart;       /* incremented when the stairs stay shut because someone of the group is far */
    int32_t lab_noise;       /* how loud the player is to the Porteiro, 0-100 */
    int32_t notes_read;      /* the notes this player has read: bit n, note n (what recipes they know) */
    int32_t station_opens;   /* incremented when the player opens a workstation's recipes by using it (the bag has only what is made by hand) */
    int32_t station_place;   /* which: STATION_PLACE_* below */
    int32_t station_aim;     /* the workstation the crosshair is on, as STATION_PLACE_* + 1; 0: none */
    int32_t lang_chosen;     /* written by the game's own screens, each end's own: the language chosen there, 1 the system's, 2 Portuguese, 3 English (0: none chosen there); the app keeps it */
    /* Portals (portals.c). Written by the app: a setting asked for the
     * portal open on the player's screen, (seq & 0xFFFF) << 16 | what << 8 |
     * value (what: PORTAL_ASK_* in portals.c); a new seq is a new ask. */
    int32_t portal_ask;
    /* Written by the game: what happened at a portal last, counted:
     * (count & 0xFFF) << 20 | said << 16 | (portal + 1), said a
     * PORTAL_SAID_* (portals.c), portal its place in the list (0: none). */
    int32_t portal_opens;
    /* Written by the game (bytes 972 to 1019, the integrating session's):
     * how playing together is going, counted over the last second, for the
     * stats and the test record. Each end's own; never sent. */
    int32_t net_role;        /* 0: alone; 1: hosting; 2: joined */
    int32_t net_players;     /* players in the game, this one among them */
    int32_t net_ping_ms;     /* there and back: to the host when joined, the slowest player's when hosting; -1: not measured yet */
    int32_t net_kb_in;       /* KB received in the last second */
    int32_t net_kb_out;      /* KB sent in the last second */
    int32_t net_queue_kb;    /* waiting to be sent: the fullest player's when hosting */
    int32_t net_states;      /* states received (joined) or sent to each player (hosting) in the last second */
    int32_t net_lag_cm;      /* joined, in cm, at most: the movement prediction's error (foretold vs the host's word, predict.c); not foretelling, how far the player shown trailed the host's */
    /* Bytes 1004 to 1011, the Arte session's. Written by the game: what
     * drawing the last frame cost, for the test record. */
    int32_t draw_calls;      /* draw calls in the last frame (gl.c counts them) */
    int16_t floors_drawn;    /* floors of chunks drawn in the last frame (mesh.c, FLOOR blocks high each) */
    /* Written by the app: the texture pack shown playing alone (texpacks.c),
     * 0 the game's own, k the k-th of the world's packs in name order (at
     * most MAX_TEXTURE_PACKS, 32). */
    int8_t texture_pack;
    /* Written by the app: drawing choices of the settings, DRAW_* bits below. */
    uint8_t draw_options;
    /* Bytes 1012 to 1019, session C's: the build mode (build.c). Written by
     * the app; a client sends them to its host (io_app, protocol 12). */
    uint8_t build_asks;      /* held: BUILD_ASK_* bits below (a press is the step it shows up in) */
    uint8_t build_tool;      /* the tool chosen (stage 3) */
    int16_t build_zoom;      /* a pinch, summed: + nearer; the game takes what changed */
    int16_t build_touch_x;   /* where the finger is on the screen, in pixels (stage 3) */
    int16_t build_touch_y;
    /* Written by the game (bytes 1020 to 1023, the integrating session's):
     * the longest time between two frames shown over the last second, in ms.
     * With the fps it tells a smooth second from one with a hitch in it. */
    float worst_frame_ms;
    /* Written by the game (bytes 1024 to 1151, the integrating session's):
     * the palette past its 48th place (MAX_PALETTE is 64). all_counts,
     * base_counts and chest_counts hold places 0 to 47; these, 48 to 63.
     * Read and write a place through IO_COUNT. */
    int16_t all_counts_more[16];   /* 1024 */
    int16_t base_counts_more[16];  /* 1056 */
    int16_t chest_counts_more[16]; /* 1088 */
    /* Written by the game, each end's own (1120 to 1151, the integrating
     * session's): for the test record, over the last second. Where a frame's
     * time goes, in tenths of a millisecond a frame on average, and those of
     * the worst frame of the second; the screen open; where the camera
     * looks; and whether it follows the finger. */
    int16_t rec_rules;        /* 1120: the rules' step (and what runs with it) */
    int16_t rec_mesh;         /* 1122: meshing chunks */
    int16_t rec_draw;         /* 1124: drawing and handing the frame over */
    int16_t rec_worst_rules;  /* 1126: the worst frame's three */
    int16_t rec_worst_mesh;   /* 1128 */
    int16_t rec_worst_draw;   /* 1130 */
    int16_t rec_yaw;          /* 1132: where the camera looks, degrees 0-359 */
    int16_t rec_pitch;        /* 1134: degrees, up positive */
    int16_t rec_look_moves;   /* 1136: frames the look input moved */
    int16_t rec_cam_slips;    /* 1138: frames the camera did not follow the look input (a jump back or aside) */
    uint8_t rec_screen;       /* 1140: the game's screen open (SCR_*), 100 + paused (a screen of the app, or a note) */
    /* Bytes 1141 to 1145, the Voz session's. Written by the app; a client
     * sends them to its host (io_app): what the player said aloud to a
     * survivor, understood as an intention (voice.c, VOICE_*). Only the
     * number crosses, never the voice. */
    uint8_t voice_intent;     /* 1141: VOICE_* (0 none) */
    uint16_t voice_to;        /* 1142: the survivor spoken to (talk_index) */
    uint8_t voice_says;       /* 1144: incremented each time something is said */
    uint8_t voice_word;       /* 1145, written by the game: the thing a word a survivor learned or knew means,
                               * palette index + 1 (0: none), with talk_kind TALK_LEARN or TALK_KNOWN */
    /* Bytes 1146 to 1150, the integrating session's: written by the app or
     * the game's settings. How far each kind of sound is turned down from
     * the main volume, in percent (0: as loud as the rest; 100: silent):
     * SOUND_AMBIENT, SOUND_EFFECTS, SOUND_RESIDENTS, SOUND_PLAYERS. */
    uint8_t sound_down[4]; /* 1146-1149 */
    uint8_t sound_flags;   /* 1150: SOUND_MUTE_AWAY */
    uint8_t reserved_more[1]; /* 1151: free */
} SharedIo;

/* A count in palette order, whichever array holds it (p below MAX_PALETTE). */
#define IO_COUNT(io, name, p) (*((p) < 48 ? &(io)->name[(p)] : &(io)->name##_more[(p) - 48]))

_Static_assert(offsetof(SharedIo, move_seq) == 804 && offsetof(SharedIo, host_word) == 812 && offsetof(SharedIo, group_seats) == 816 && offsetof(SharedIo, group_names) == 824 && offsetof(SharedIo, host_update) == 828 && offsetof(SharedIo, group_staying) == 836 && offsetof(SharedIo, pack_asks) == 840 && offsetof(SharedIo, pack_ask) == 844 && offsetof(SharedIo, packs_told) == 848 && offsetof(SharedIo, lab_flags) == 912 &&
               offsetof(SharedIo, net_role) == 972 && offsetof(SharedIo, draw_calls) == 1004 && offsetof(SharedIo, texture_pack) == 1010 && offsetof(SharedIo, draw_options) == 1011 && offsetof(SharedIo, build_asks) == 1012 && offsetof(SharedIo, build_touch_y) == 1018 && offsetof(SharedIo, worst_frame_ms) == 1020 && offsetof(SharedIo, all_counts_more) == 1024 && offsetof(SharedIo, base_counts_more) == 1056 && offsetof(SharedIo, chest_counts_more) == 1088 && offsetof(SharedIo, rec_rules) == 1120 && offsetof(SharedIo, rec_screen) == 1140 && offsetof(SharedIo, voice_intent) == 1141 && offsetof(SharedIo, voice_to) == 1142 && offsetof(SharedIo, voice_says) == 1144 && sizeof(SharedIo) == IO_SIZE,
               "SharedIo offsets must match BlocksSession.kt");

#define DRAW_LAND_EDGES_OFF 1 /* draw_options: the land's edges are not drawn (land_draw.c; the settings' "Bordas das terras") */

#define LAB_INSIDE 1        /* in the laboratory */
#define LAB_DONE 2          /* and it is completed: lit, and the door at the top of the stairs is open */
#define LAB_AIM_GENERATOR 4 /* the crosshair is on a generator that is not running */
#define LAB_AIM_BENCH_OFF 8 /* on a laboratory's bench whose wing has no power yet */
#define LAB_AIM_BENCH_ON 16 /* on one with power: using it opens its recipes */
#define LAB_BAG_AWAY 32     /* not the laboratory's: the player's bag waits on the other side, where they were caught (survival.c) */
#define LAB_BUILD 64        /* not the laboratory's: the player is in the build mode (build.c), for the app's bar */
#define LAB_BUILD_CLOSED 128 /* not the laboratory's: the build mode just closed by itself, its zone gone (a few seconds) */

/* The build mode's asks (build_asks), held bits; the app sets one while the
 * button is down. BUILD_ASK_TOGGLE opens the mode where it may open (in a
 * safe zone, build.c) and closes it when open; the others are for stage 3. */
#define BUILD_ASK_UNDO 1
#define BUILD_ASK_REDO 2
#define BUILD_ASK_TOGGLE 4
#define BUILD_ASK_CONFIRM 8
#define BUILD_ASK_CANCEL 16
#define BUILD_ASK_TURN 32
#define BUILD_ASK_MIRROR_X 64
#define BUILD_ASK_MIRROR_Z 128

/* Where recipes are made (station_place; the recipe screens' places, in their order). */
/* The kinds of sound, each with its own volume (sound_down). */
#define SOUND_AMBIENT 0   /* the wind, the world around, the mist, the sanctuary */
#define SOUND_EFFECTS 1   /* blocks, steps, tools, fires, creatures */
#define SOUND_RESIDENTS 2 /* the residents speaking, their talk by the fire, the notes read aloud */
#define SOUND_PLAYERS 3   /* the protagonist's voice and the other players' */
#define SOUND_KINDS 4
#define SOUND_MUTE_AWAY 1 /* silent while the window is not in front (the PC) */

#define STATION_PLACE_HAND 0
#define STATION_PLACE_CAMPFIRE 1
#define STATION_PLACE_KILN 2
#define STATION_PLACE_STOVE 3
#define STATION_PLACE_MACHINE 4 /* a laboratory's bench */
#define STATION_PLACE_WORKBENCH 5

#define STORY_GRABBED 1   /* a night creature holds the player */
#define STORY_SHELTERED 2 /* in a closed, lit room */
#define STORY_AIM_NOTE 4  /* the crosshair is on a note */
#define STORY_AWAY 8      /* on the other side */
#define STORY_AIM_PICKUP 16 /* the crosshair is on something lying on the ground */
#define STORY_AIM_SURVIVOR 32 /* the crosshair is on a survivor: the break action talks */
#define STORY_STUMBLED 64 /* someone in this world saw a Coletor stumble (the hidden achievement): from then on */

#define SURVIVAL_NEAR_KILN 1     /* a kiln within reach: its recipes can be made */
#define SURVIVAL_NEAR_STOVE 2
#define SURVIVAL_NEAR_CAMPFIRE 4
#define SURVIVAL_COLD 8          /* losing warmth */
#define SURVIVAL_WARMING 16      /* by a fire */
#define SURVIVAL_NEAR_LAB 32     /* a laboratory's bench with power within reach: its recipes can be made (lab.c) */
#define SURVIVAL_NEAR_WORKBENCH 64

#endif
