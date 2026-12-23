/* RE-Play's battle rewards on PE1 (inventory design 11): a fight gives EXP, BP and, if Aya is really
 * lucky, a few bullets (pe_re_drops.h), and nothing else.
 *   - reward_rules (pe_services.h): while a game is played, its preset says whether PE's extra battle
 *     Junk and rare cascade run (pe_rewards) and whether Requisition shows (pe_shops). RE2's presets say
 *     no to both. Junk Aya already holds stays in her wallet.
 *   - The reward filter (PE_HOOK_BATTLE_REWARDS, ahead of every other handler): PE's items found (its
 *     drop roll's items and vanilla Junk) come off the list, so nothing of PE's drops in an RE-Play fight.
 *   - give_drop: a kill's rare drop goes through the ammo route and carry cap at once, and Aya is told
 *     what she found once the battle is won. */
#include "pe_re_stage.h"
#include "../../pe_re_tuning.h"
#include "pe_mod_api.h"
#include "pe_mod_host.h"
#include "pe_hooks.h"
#include "pe_services.h"
#include "pe_game.h"
#include "pe1/battle.h"

#include <stdio.h>
#include <string.h>

const char *pe_re_weapon_game(void);

#define REWARD_SLOTS 10
#define FOUND_MAX 4

/* ---- reward_rules: from the played game's preset; 1 (PE as ever) while nothing is played ---- */
static int rules_battle_extras(void) {
    const char *game = pe_re_weapon_game();
    return !game || pe_re_tuning_active(game)->host_rewards;
}
static int rules_supply_shop(void) {
    const char *game = pe_re_weapon_game();
    return !game || pe_re_tuning_active(game)->host_shop;
}
static const PeRewardRulesApi s_rules = {sizeof s_rules, rules_battle_extras, rules_supply_shop};

/* ---- the drops found this battle, told once it's won ---- */
static struct { uint16_t item; unsigned rounds; } s_found[FOUND_MAX];
static unsigned s_found_count;

int pe_re_rewards_ammo_carried(uint16_t item) {
    const char *game = pe_re_weapon_game();
    return game ? pe_re_ammo_carried(game, item) : 0;
}

int pe_re_rewards_give_drop(uint16_t item, unsigned rounds) {
    const char *game = pe_re_weapon_game();
    if (!game || !rounds || pe_re_ammo_drop(game, item, rounds) != 1) return 0;
    for (unsigned i = 0; i < s_found_count; i++)
        if (s_found[i].item == item) { s_found[i].rounds += rounds; return 1; }
    if (s_found_count < FOUND_MAX) s_found[s_found_count].item = item, s_found[s_found_count++].rounds = rounds;
    return 1;
}

static int battle_rewards(void *ctx, void *user) {
    const PeHookRewards *r = ctx;
    const char *game = pe_re_weapon_game();
    (void)user;
    if (!game) { s_found_count = 0; return 0; }
    if (r && r->list && !rules_battle_extras()) {
        unsigned dropped = 0;
        for (unsigned i = 0; i < REWARD_SLOTS; i++) {
            if (r->list[i].id) dropped++;
            r->list[i].id = 0, r->list[i].extra = -1;
        }
        if (dropped) pe_mod_log("pe_re_play", "rewards: %u of PE's items found taken off the list", dropped);
    }
    for (unsigned i = 0; i < s_found_count; i++) {
        const char *label = pe_re_ammo_label(game, s_found[i].item);
        char text[64];
        snprintf(text, sizeof text, "Found %s x%u", label ? label : "ammo", s_found[i].rounds);
        pe_toast(text);
        pe_mod_log("pe_re_play", "rewards: %s", text);
    }
    s_found_count = 0;
    return 0;
}

/* A battle lost or fled tells nothing (what was found was already given): the list starts empty with
 * each battle's first frame after the field */
static int s_out_of_battle = 1;
static int field_frame(void *ctx, void *user) {
    (void)ctx, (void)user;
    if (!pe_in_battle()) s_out_of_battle = 1;
    return 0;
}
static int battle_frame(void *ctx, void *user) {
    (void)ctx, (void)user;
    if (s_out_of_battle) s_found_count = 0, s_out_of_battle = 0;
    return 0;
}

void pe_re_rewards_hooks(const char *mod_id) {
    pe_service_publish(PE_REWARD_RULES_SERVICE, PE_REWARD_RULES_SERVICE_VERSION, &s_rules, mod_id);
    pe_hook_add(PE_HOOK_BATTLE_REWARDS, battle_rewards, NULL, PE_PRIORITY_EARLY - 10, mod_id);
    pe_hook_add(PE_HOOK_FRAME, field_frame, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_BATTLE_UPDATE, battle_frame, NULL, PE_PRIORITY_EARLY, mod_id);
}
