/* Game adapters (the design's 10.3): what a call needs from the game it plays in.
 *
 * Parasite Eve's adapter is the code that was always here: its phones' own sounds
 * (pe_phone_sound.c) and keeping Aya at the phone (pe_phone_hold.c). A game that offers a spot
 * through phonecalls v2 (offer_spot: RE play's typewriters, later) without an adapter of its own gets
 * the plain one: the same dialogue box and field lock (every game here runs in Parasite Eve's
 * field), no sounds and no pose. A game's own adapter is added here when it is written. */
#include <stdio.h>
#include <string.h>

#include "pe_game.h"
#include "pe_mod_host.h"
#include "pe_phone.h"
#include "pe1/game_state.h"
#include "pe1/script_queue.h"

#define PE_STORY_VAR 74

/* The field is free: no box, no menu, no save screen. */
static int pe_settled(void) {
    return pe_free_field() && !pe_phone_box_any() && !(g_GameState.flags & 0x9000);
}

void pe_phone_spot_here(PePhoneSpot *out) {
    memset(out, 0, sizeof *out);
    out->room = pe_room_number();
    out->story = g_ScriptVariableBank[PE_STORY_VAR];
    out->day = pe_phone_story_day(out->story);
    snprintf(out->game, sizeof out->game, "pe1");
    if (out->room >= 0) snprintf(out->room_name, sizeof out->room_name, "%d", out->room);
}

/* ---- Parasite Eve ---- */

static void pe1_sound(int cue, const PePhoneSpot *spot, int on_phone) { pe_phone_sound_play(cue, spot->room, on_phone); }
static void pe1_pose(const PePhoneSpot *spot) { (void)pe_phone_hold_pose(spot->room); }

static const PePhoneGame k_pe1 = {
    "pe1", pe_settled, pe1_sound, pe_phone_sound_tick, pe_phone_sound_stop,
    pe_phone_hold_active, pe_phone_hold_release, pe1_pose, pe_phone_hold_tick, pe_phone_hold_forget,
};

/* ---- the plain adapter: other games ---- */

static void plain_sound(int cue, const PePhoneSpot *spot, int on_phone) { (void)cue; (void)spot; (void)on_phone; }
static void plain_none(void) {}
static int plain_held(void) { return 0; }
static void plain_pose(const PePhoneSpot *spot) { (void)spot; }

static const PePhoneGame k_plain = {
    "plain", pe_settled, plain_sound, plain_none, plain_none, plain_held, plain_none, plain_pose, plain_none, plain_none,
};

const PePhoneGame *pe_phone_game(const char *id) {
    if (!id || !*id || !strcmp(id, "pe1")) return &k_pe1;
    return &k_plain;
}
