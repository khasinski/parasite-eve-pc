/* Runtime Tactical Training Unit drill controller (Day 3 M110 encounter forcing,
 * battle scoring via PE_HOOK_BATTLE_UPDATE / PE_HOOK_BATTLE_REWARDS, and .pe-ext persistence). */
#include "pe_precinct_drill.h"
#include "pe_precinct_rooms.h"

#include <stdint.h>

#include "pe_encounter.h"
#include "pe_extension_store.h"
#include "pe_game.h"
#include "pe_hooks.h"
#include "pe_mod_host.h"
#include "pe1/battle_runtime.h"
#include "pe1/game_state.h"
#include "pe1/game_timers.h"
#include "pe1/scene_dispatch.h"
#include "pe1/scene_room.h"

#define MOD_ID "pe_precinct"

static PePrecinctRanking s_ranking;
static const PeExtensionSection s_ext_section = {
    .key = "pe_precinct/ranking",
    .version = 1,
    .min_reader = 1,
    .size = sizeof s_ranking,
    .data = &s_ranking
};

static int s_drill_armed;
static int s_drill_active;
static uint32_t s_drill_frames;
static uint32_t s_drill_damage;
static int s_prev_hp = -1;
static int s_last_rank;
static uint32_t s_last_score;

PePrecinctRanking *pe_precinct_ranking_state(void) {
    if (s_ranking.magic != 0x54545531u) pe_precinct_ranking_init(&s_ranking);
    return &s_ranking;
}

void pe_precinct_drill_arm(void) {
    s_drill_armed = 1;
    s_drill_active = 0;
    s_drill_frames = 0;
    s_drill_damage = 0;
    s_prev_hp = -1;
}

void pe_precinct_drill_cancel(void) {
    s_drill_armed = 0;
    s_drill_active = 0;
    s_prev_hp = -1;
}

int pe_precinct_drill_is_armed(void) { return s_drill_armed; }
int pe_precinct_drill_is_active(void) { return s_drill_active; }
int pe_precinct_drill_last_rank(void) { return s_last_rank; }
uint32_t pe_precinct_drill_last_score(void) { return s_last_score; }

/* When a Day 3 drill is armed in M110, force the next M110 encounter check to succeed. */
static int on_script_random(void *ctx, void *user) {
    PeHookScriptRandom *roll = (PeHookScriptRandom *)ctx;
    SceneAssetView *room;
    size_t bytes, offset;
    uintptr_t base, next;
    (void)user;
    if (!s_drill_armed || !pe_game_loaded() || pe_in_battle() ||
        pe_room_number() != PE_PRECINCT_M110_GARAGE || !roll || !roll->next ||
        *roll->start != 0 || *roll->end < 2 || *roll->end > 0x1000)
        return 0;
    room = g_GameState.loaded_scene_assets;
    if (!room) return 0;
    bytes = (size_t)g_RoomSectorTable[PE_PRECINCT_M110_GARAGE - 1].roomSectors * 2048u;
    base = (uintptr_t)room;
    next = (uintptr_t)roll->next;
    if (next < base || next - base > bytes || next - base < 20u) return 0;
    offset = (size_t)(next - base) - 20u;
    if (!pe_encounter_roll((const unsigned char *)room + offset, bytes - offset)) return 0;
    *roll->end = 1;
    s_drill_armed = 0;
    s_drill_active = 1;
    s_drill_frames = 0;
    s_drill_damage = 0;
    s_prev_hp = (int)g_AyaSaveState.current_hp;
    pe_mod_log(MOD_ID, "drill: live-fire encounter started in M110 (start HP=%d)", s_prev_hp);
    return 0;
}

static int on_battle_update(void *ctx, void *user) {
    int hp;
    (void)ctx;
    (void)user;
    if (!s_drill_active) return 0;
    if (!pe_in_battle()) {
        /* Fled or ended without rewards */
        s_drill_active = 0;
        s_prev_hp = -1;
        return 0;
    }
    ++s_drill_frames;
    hp = (int)g_AyaSaveState.current_hp;
    if (s_prev_hp >= 0 && hp < s_prev_hp) {
        s_drill_damage += (uint32_t)(s_prev_hp - hp);
    }
    s_prev_hp = hp;
    return 0;
}

static int on_battle_rewards(void *ctx, void *user) {
    PePrecinctRanking *r;
    uint32_t score;
    int rank;
    (void)ctx;
    (void)user;
    if (!s_drill_active) return 0;
    s_drill_active = 0;
    s_prev_hp = -1;
    r = pe_precinct_ranking_state();
    score = pe_precinct_drill_score(s_drill_frames, s_drill_damage);
    rank = pe_precinct_ranking_insert(r, "Aya", score, s_drill_frames, s_drill_damage);
    s_last_score = score;
    s_last_rank = rank;
    if (rank == 1 && !r->first_place_rewarded) {
        r->first_place_rewarded = 1u;
    }
    pe_mod_log(MOD_ID, "drill: finished score=%u rank=%d (frames=%u dmg=%u)",
               (unsigned)score, rank, (unsigned)s_drill_frames, (unsigned)s_drill_damage);
    return 0;
}

static int on_new_game(void *ctx, void *user) {
    (void)ctx;
    (void)user;
    pe_precinct_ranking_init(&s_ranking);
    pe_precinct_drill_cancel();
    s_last_rank = 0;
    s_last_score = 0;
    return 0;
}

static int on_save_read(void *ctx, void *user) {
    (void)ctx;
    (void)user;
    if (s_ranking.magic != 0x54545531u) pe_precinct_ranking_init(&s_ranking);
    pe_precinct_drill_cancel();
    return 0;
}

void pe_precinct_drill_register(const char *mod_id) {
    pe_precinct_ranking_init(&s_ranking);
    pe_extension_register(&s_ext_section);
    pe_hook_add(PE_HOOK_SCRIPT_RANDOM, on_script_random, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_BATTLE_UPDATE, on_battle_update, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_BATTLE_REWARDS, on_battle_rewards, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_NEW_GAME, on_new_game, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_SAVE_READ, on_save_read, NULL, PE_PRIORITY_NORMAL, mod_id);
}
