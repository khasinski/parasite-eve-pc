/*
 * Maeda's Good Luck Charms (issue #237): optional off-by-default passive buffs
 * while Aya carries Maeda's three key-item charms (in her bag or Key Pocket).
 *
 *   - Special Good Luck Charm (Hamaya, 0xCD, Day 3 NYPD): -10% PE spell cost.
 *   - Helpful Good Luck Charm (Mayoke, 0xCC, Day 4 Hospital): ~25% faster ailment decay.
 *   - Good Luck Charm (Narita, 0xCB, Day 5 Chinatown): +5% battle EXP.
 *
 * Zero save-format changes; Key Item help text updates when enabled.
 */
#include <stdint.h>

#include "pe_game.h"
#include "pe_hooks.h"
#include "pe_mod_host.h"
#include "pe_mod_menu.h"
#include "pe_pages.h"
#include "pe_translate.h"
#include "pe1/battle.h"
#include "pe1/battle_ailment.h"
#include "pe1/battle_update.h"
#include "pe1/inventory.h"
#include "pe1/item_ids.h"
#include "pe1/menu_context_help.h"
#include "pe1/text.h"

static int s_enabled;
static unsigned s_ailment_tick;
static u8 s_help_text[96];

static int pe_has_charm(int id) {
    int count = 0;
    int *argv[2] = { &id, &count };
    if (pe_hook_dispatch(PE_HOOK_ITEM_COUNT, argv)) return count > 0;
    return Inv_CountByValue(id) > 0;
}

static int pe_charms_power_cost(void *ctx, void *user) {
    PeHookPowerCost *query = ctx;
    (void)user;
    if (!s_enabled || !pe_game_loaded() || !query || !query->cost || *query->cost <= 1) return 0;
    if (!pe_has_charm(ITEM_HAMAYA)) return 0;
    {
        int reduced = (*query->cost * 9 + 5) / 10;
        if (reduced < 1) reduced = 1;
        *query->cost = reduced;
    }
    return 0;
}

static int pe_charms_spell_done(void *ctx, void *user) {
    PeHookSpellDone *spell = ctx;
    Combatant *core = pe_aya_core();
    (void)user;
    if (!s_enabled || !pe_game_loaded() || !core || !spell || spell->actor != core ||
        !spell->drain || *spell->drain <= 0x10000)
        return 0;
    if (!pe_has_charm(ITEM_HAMAYA)) return 0;
    {
        int64_t scaled = ((int64_t)*spell->drain * 9 + 5) / 10;
        if (scaled < 0x10000) scaled = 0x10000;
        *spell->drain = (int)scaled;
    }
    return 0;
}

/* Subtract one extra step while keeping timer >= 1 so the native tick clears the status cleanly. */
static void pe_decay_timer(u16 *timer, u16 step) {
    if (*timer <= 1u || step == 0u) return;
    *timer = *timer > (u16)(step + 1u) ? (u16)(*timer - step) : 1u;
}

static int pe_charms_battle_update(void *ctx, void *user) {
    Combatant *core;
    s32 flags;
    (void)ctx;
    (void)user;
    if (!s_enabled || !pe_game_loaded() || !pe_in_battle()) return 0;
    core = pe_aya_core();
    if (!core || !pe_has_charm(ITEM_MAYOKE)) return 0;
    if (++s_ailment_tick % 3u != 0u) return 0;

    flags = core->stateFlags;
    if ((flags & AYA_POISON_MASK) == AYA_POISON)
        pe_decay_timer(&core->statusTimer40, core->statusStep3E);
    if ((flags & AYA_CONFUSION_MASK) == AYA_CONFUSION)
        pe_decay_timer(&core->statusTimer42, core->statusStep3C);
    if ((flags & AYA_DARKNESS_MASK) == AYA_DARKNESS)
        pe_decay_timer(&core->statusTimer44, core->statusStep3C);
    if ((flags & AYA_STIFFNESS_MASK) == AYA_STIFFNESS_SLOW ||
        (flags & AYA_STIFFNESS_MASK) == AYA_STIFFNESS_LOCK)
        pe_decay_timer(&core->statusTimer46, core->statusStep3C);
    return 0;
}

static int pe_charms_battle_rewards(void *ctx, void *user) {
    const PeHookRewards *rewards = ctx;
    (void)user;
    if (!s_enabled || !pe_game_loaded() || !rewards || rewards->exp <= 0) return 0;
    if (!pe_has_charm(ITEM_NARITA)) return 0;
    {
        int bonus = (rewards->exp * 5 + 99) / 100;
        if (bonus < 1) bonus = 1;
        g_AyaSaveState.total_exp += bonus;
    }
    return 0;
}

static int pe_charms_help_text(void *ctx, void *user) {
    u8 **text = (u8 **)ctx;
    (void)user;
    if (!s_enabled || !pe_game_loaded() || !text || !*text) return 0;
    if (*text == Text_LookupTableC(ITEM_HAMAYA - 1u)) {
        *text = pe_tr_ascii(s_help_text, sizeof s_help_text, "Special Good Luck Charm (-10% PE cost)");
    } else if (*text == Text_LookupTableC(ITEM_MAYOKE - 1u)) {
        *text = pe_tr_ascii(s_help_text, sizeof s_help_text, "Helpful Good Luck Charm (faster ailment recovery)");
    } else if (*text == Text_LookupTableC(ITEM_NARITA - 1u)) {
        *text = pe_tr_ascii(s_help_text, sizeof s_help_text, "Good Luck Charm (+5% battle EXP)");
    }
    return 0;
}

void pe_charms_register(const char *mod_id) {
    pe_menu_begin(PE_MENU_PAGE);
    pe_menu_page(PE_PAGE_PE_BALANCE, "Parasite Energy, items, and charm passives.", 20);
    pe_menu_register_toggle(PE_PAGE_PE_BALANCE, "Maeda's Good Luck Charms",
        "Carried Maeda charms grant small passive buffs.", &s_enabled, NULL);
    pe_hook_add(PE_HOOK_POWER_COST, pe_charms_power_cost, NULL, PE_PRIORITY_LATE, mod_id);
    pe_hook_add(PE_HOOK_SPELL_DONE, pe_charms_spell_done, NULL, PE_PRIORITY_LATE, mod_id);
    pe_hook_add(PE_HOOK_BATTLE_UPDATE, pe_charms_battle_update, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_BATTLE_REWARDS, pe_charms_battle_rewards, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_HELP_TEXT, pe_charms_help_text, NULL, PE_PRIORITY_LATE, mod_id);
}
