/* Wardlight: first-time tips, short lines on screen that teach the
 * game as the player meets each thing, once per player (the app keeps
 * which were shown, for every world). The rules only say which tip is up
 * (SharedIo tip); the app and the game's own screens pick the words for
 * the input in use. A personal setting turns them off.
 * Part of the rules (sim.c): no drawing here. */

enum {
    TIP_MOVE, TIP_BREAK, TIP_PICKUP, TIP_CRAFT, TIP_PLACE, TIP_HUNGER, TIP_COLD, TIP_NIGHT,
    TIP_BEACON, TIP_NOTE, TIP_CHEST, TIP_FAINT, TIP_AWAY, TIPS
};
#define TIP_SHOWN 7.0f /* seconds on screen */
#define TIP_GAP 3.0f   /* seconds between two */

/* Whether tip t fits what is happening now. */
static int tip_fits(const Game* gm, const SharedIo* io, int t) {
    int survival = gm->survival && !creative;
    switch (t) {
    case TIP_MOVE: return me->play_time > 1.5f;
    case TIP_BREAK: return me->play_time > 12.0f && !away && lab_builds();
    case TIP_PICKUP: return me->aiming_pickup;
    case TIP_CRAFT: return survival && me->inventory[STICK] >= 1 && me->inventory[FLINT] >= 1 && !me->inventory[KNIFE];
    case TIP_PLACE: return me->play_time > 30.0f && (me->inventory[DIRT] || me->inventory[PLANKS] || me->inventory[STONE] || creative);
    case TIP_HUNGER: return survival && me->food < MAX_FOOD / 2;
    case TIP_COLD: return survival && me->cold_rate < 0;
    case TIP_NIGHT: return at_home && !me->sheltered && shown_time() > 0.70f && shown_time() < 0.80f;
    case TIP_BEACON: return at_home && (io->aiming_beacon || (io->beacon_distance > 0 && io->beacon_distance < 20));
    case TIP_NOTE: return me->aiming_note;
    case TIP_CHEST: return me->inventory[CHEST] > 0 || me->chest_open >= 0;
    case TIP_FAINT: return io->deaths > 0 && me->wake_in <= 0;
    case TIP_AWAY: return away;
    }
    return 0;
}

/* Shows the next tip that fits and was not shown before, one at a time. */
static void tips_step(Game* gm, SharedIo* io, float dt, int paused) {
    if (io->tips_off || gm->bench) {
        io->tip = 0;
        return;
    }
    if (paused) return;
    me->play_time += dt;
    if (me->tip_now) {
        if ((me->tip_left -= dt) > 0) return;
        me->tip_now = 0;
        me->tip_left = TIP_GAP;
        io->tip = 0;
    }
    if ((me->tip_left -= dt) > 0) return;
    for (int t = 0; t < TIPS; t++) {
        if (io->tips_seen & (1 << t) || !tip_fits(gm, io, t)) continue;
        io->tips_seen |= 1 << t;
        me->tip_now = t + 1;
        me->tip_left = TIP_SHOWN;
        io->tip = t + 1;
        return;
    }
}
