#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "pe_game.h"
#include "pe_hooks.h"
#include "pe_mod_host.h"
#include "pe_mod_menu.h"
#include "pe1/battle.h"
#include "pe1/battle_ailment.h"
#include "pe1/battle_update.h"
#include "pe1/inventory.h"
#include "pe1/item_ids.h"
#include "pe1/menu_context_help.h"
#include "pe1/text.h"

SaveRuntimeState g_SaveRuntimeState;
s32 g_BattleModeState;
static Combatant s_aya;
static int s_loaded = 1, s_in_battle = 1;
static int s_bag_has[256], s_pocket_has[256], s_pocket_active;
static PeHookFn s_hooks[PE_HOOK_COUNT];
static int *s_toggle;
static u8 s_table_c[256][4];

int pe_game_loaded(void) { return s_loaded; }
int pe_in_battle(void) { return s_in_battle; }
Combatant *pe_aya_core(void) { return &s_aya; }
void pe_menu_begin(const char *p) { (void)p; }
int pe_menu_page(const char *n, const char *d, int o) { (void)n; (void)d; (void)o; return 0; }
int pe_menu_register_toggle(const char *p, const char *l, const char *d, int *v, PeMenuPerFrame f) {
    (void)d; (void)f;
    if (!strcmp(l, "Maeda's Good Luck Charms")) {
        assert(!strcmp(p, "QoL"));
        s_toggle = v;
    }
    return 0;
}
int pe_hook_add(int id, PeHookFn fn, void *u, int p, const char *m) {
    (void)u; (void)p; (void)m;
    assert(id >= 0 && id < PE_HOOK_COUNT && !s_hooks[id]);
    s_hooks[id] = fn;
    return 0;
}
int pe_hook_dispatch(int id, void *ctx) {
    if (id == PE_HOOK_ITEM_COUNT && s_pocket_active) {
        int **argv = ctx;
        int item = *argv[0];
        if (item >= 0 && item < 256 && s_pocket_has[item]) {
            *argv[1] = 1;
            return 1;
        }
        return 0;
    }
    return s_hooks[id] ? s_hooks[id](ctx, NULL) : 0;
}
s32 Inv_CountByValue(s32 value) { return (value >= 0 && value < 256) ? s_bag_has[value] : 0; }
u8 *Text_LookupTableC(unsigned int index) { return index < 256 ? s_table_c[index] : NULL; }
u8 *pe_tr_ascii(u8 *out, size_t size, const char *src) {
    size_t n = strlen(src);
    if (n >= size) n = size - 1;
    memcpy(out, src, n);
    out[n] = 0;
    return out;
}

void pe_charms_register(const char *mod_id);

static void reset_state(void) {
    memset(&g_SaveRuntimeState, 0, sizeof g_SaveRuntimeState);
    memset(&s_aya, 0, sizeof s_aya);
    memset(s_bag_has, 0, sizeof s_bag_has);
    memset(s_pocket_has, 0, sizeof s_pocket_has);
    s_pocket_active = 0;
    s_loaded = 1;
    s_in_battle = 1;
    g_BattleModeState = 0;
}

int main(void) {
    pe_charms_register("pe_qol");
    assert(s_toggle != NULL && *s_toggle == 1);
    assert(s_hooks[PE_HOOK_POWER_COST] && s_hooks[PE_HOOK_SPELL_DONE] &&
           s_hooks[PE_HOOK_BATTLE_UPDATE] && s_hooks[PE_HOOK_BATTLE_REWARDS] &&
           s_hooks[PE_HOOK_HELP_TEXT]);

    /* 1. When disabled: all 3 charms carried do nothing. */
    *s_toggle = 0;
    reset_state();
    s_bag_has[ITEM_HAMAYA] = s_bag_has[ITEM_MAYOKE] = s_bag_has[ITEM_NARITA] = 1;
    {
        int cost = 100, drain = 100 * 0x10000;
        PeHookPowerCost q = { 3, &cost };
        PeHookSpellDone d = { 3, NULL, &s_aya, 0, &drain };
        PeHookRewards r = { 200, NULL };
        u8 *txt = Text_LookupTableC(ITEM_HAMAYA - 1u);
        s_aya.stateFlags = AYA_POISON;
        s_aya.statusTimer40 = 9000;
        s_aya.statusStep3E = 30;
        s_hooks[PE_HOOK_POWER_COST](&q, NULL);
        s_hooks[PE_HOOK_SPELL_DONE](&d, NULL);
        for (int i = 0; i < 6; ++i) s_hooks[PE_HOOK_BATTLE_UPDATE](NULL, NULL);
        s_hooks[PE_HOOK_BATTLE_REWARDS](&r, NULL);
        s_hooks[PE_HOOK_HELP_TEXT](&txt, NULL);
        assert(cost == 100 && drain == 100 * 0x10000);
        assert(s_aya.statusTimer40 == 9000);
        assert(g_AyaSaveState.total_exp == 0);
        assert(txt == Text_LookupTableC(ITEM_HAMAYA - 1u));
    }

    /* 2. Hamaya (0xCD): -10% PE cost & drain, works from Key Pocket too, floor 1 PE. */
    *s_toggle = 1;
    reset_state();
    s_pocket_active = 1;
    s_pocket_has[ITEM_HAMAYA] = 1;
    {
        int cost = 100, drain = 100 * 0x10000;
        PeHookPowerCost q = { 3, &cost };
        PeHookSpellDone d = { 3, NULL, &s_aya, 0, &drain };
        s_hooks[PE_HOOK_POWER_COST](&q, NULL);
        s_hooks[PE_HOOK_SPELL_DONE](&d, NULL);
        assert(cost == 90);
        assert(drain == 90 * 0x10000);
        cost = 1;
        s_hooks[PE_HOOK_POWER_COST](&q, NULL);
        assert(cost == 1);
    }

    /* 3. Mayoke (0xCC): ~25% faster ailment decay, respects immunity and clamps >= 1. */
    reset_state();
    s_bag_has[ITEM_MAYOKE] = 1;
    s_aya.stateFlags = AYA_POISON | AYA_DARKNESS | AYA_CONFUSION_IMMUNE;
    s_aya.statusStep3E = 30;
    s_aya.statusStep3C = 40;
    s_aya.statusTimer40 = 1000;
    s_aya.statusTimer42 = 1000;
    s_aya.statusTimer44 = 50;
    for (int i = 0; i < 3; ++i) s_hooks[PE_HOOK_BATTLE_UPDATE](NULL, NULL);
    assert(s_aya.statusTimer40 == 970);
    assert(s_aya.statusTimer42 == 1000); /* immune pair untouched */
    assert(s_aya.statusTimer44 == 10);
    for (int i = 0; i < 3; ++i) s_hooks[PE_HOOK_BATTLE_UPDATE](NULL, NULL);
    assert(s_aya.statusTimer44 == 1);    /* clamped to 1 so native tick clears cleanly */

    /* Paused menus and battle transitions must not advance charm timers. */
    for (int mode = 1; mode <= 11; ++mode) {
        reset_state();
        s_bag_has[ITEM_MAYOKE] = 1;
        s_aya.stateFlags = AYA_POISON;
        s_aya.statusStep3E = 30;
        s_aya.statusTimer40 = 1000;
        g_BattleModeState = mode;
        for (int i = 0; i < 6; ++i) s_hooks[PE_HOOK_BATTLE_UPDATE](NULL, NULL);
        assert(s_aya.statusTimer40 == 1000);
    }

    /* 4. Narita (0xCB): +5% battle EXP (min +1 when exp > 0). */
    reset_state();
    s_bag_has[ITEM_NARITA] = 1;
    {
        PeHookRewards r1 = { 100, NULL };
        PeHookRewards r2 = { 10, NULL };
        PeHookRewards r0 = { 0, NULL };
        s_hooks[PE_HOOK_BATTLE_REWARDS](&r1, NULL);
        assert(g_AyaSaveState.total_exp == 5);
        s_hooks[PE_HOOK_BATTLE_REWARDS](&r2, NULL);
        assert(g_AyaSaveState.total_exp == 6);
        s_hooks[PE_HOOK_BATTLE_REWARDS](&r0, NULL);
        assert(g_AyaSaveState.total_exp == 6);
    }

    /* 5. Help text updates for all three charms when enabled. */
    {
        u8 *h = Text_LookupTableC(ITEM_HAMAYA - 1u);
        u8 *m = Text_LookupTableC(ITEM_MAYOKE - 1u);
        u8 *n = Text_LookupTableC(ITEM_NARITA - 1u);
        u8 *other = Text_LookupTableC(ITEM_TOOL - 1u);
        s_hooks[PE_HOOK_HELP_TEXT](&h, NULL);
        assert(h != Text_LookupTableC(ITEM_HAMAYA - 1u));
        s_hooks[PE_HOOK_HELP_TEXT](&m, NULL);
        assert(m != Text_LookupTableC(ITEM_MAYOKE - 1u));
        s_hooks[PE_HOOK_HELP_TEXT](&n, NULL);
        assert(n != Text_LookupTableC(ITEM_NARITA - 1u));
        s_hooks[PE_HOOK_HELP_TEXT](&other, NULL);
        assert(other == Text_LookupTableC(ITEM_TOOL - 1u));
    }

    puts("PASS pe_mod_charms_test");
    return 0;
}
