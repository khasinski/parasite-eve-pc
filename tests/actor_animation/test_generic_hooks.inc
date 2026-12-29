/* --generic-hooks: the game's own code calls the generic hooks a mod from outside the repository builds on
 * (include/pe_hooks.h): the Bonus Point price (PE_HOOK_BP_PRICE), the ammo pool (PE_HOOK_AMMO_POOL), an
 * area hit's other enemies (PE_HOOK_ENEMY_DAMAGE's spread), the bag swap guard (PE_HOOK_EQUIPMENT_GUARD
 * kind 3) and a round's shot (PE_HOOK_WEAPON_SHOT; its hits are asked in a battle frame, which needs a game).
 * The others (save inventory, title, defeat, weapon fired, texture uploads) need a running game; they
 * are read-only notices or have a plain default, checked by every run of the game. */
#include "pe1/menu_bonus_stats.h"
#include "pe1/battle_runtime.h"
#include "pe1/inventory_slots.h"

#ifdef PE_MODS
int Menu_SpendBonusPoints(MenuWidgetNode *node, unsigned int buttons);

static int s_bp_price, s_bp_calls, s_bp_refund;
static int generic_bp_price(void *ctx, void *user) {
    PeHookBpPrice *q = ctx;
    (void)user;
    s_bp_calls++;
    s_bp_refund = q->refund;
    if (q->price != 100) return -1;               /* the game asks with its own price */
    q->price = s_bp_price;
    return 1;
}

static const ItemDataRecord *s_pool_item;
static int s_pool_choice;
static int generic_ammo_pool(void *ctx, void *user) {
    PeHookAmmoPool *q = ctx;
    (void)user;
    if (q->item == s_pool_item) q->pool = s_pool_choice;
    return 1;
}

static BattleEntity *s_spread_to[2];
static int generic_spread(void *ctx, void *user) {
    PeHookEnemyDamage *q = ctx;
    (void)user;
    q->spread[0].target = s_spread_to[0], q->spread[0].damage = 30;
    q->spread[1].target = s_spread_to[1], q->spread[1].damage = 30;
    return 0;
}

static int s_shot_calls, s_shot_part = -1, s_shot_defaults, s_shot_hide;
static int generic_shot(void *ctx, void *user) {
    PeHookWeaponShot *q = ctx;
    (void)user;
    s_shot_calls++, s_shot_part = q->part, s_shot_defaults = q->effect == 1 && q->sound == 1;
    if (s_shot_hide) q->effect = q->sound = 0;
    return 0;
}

static int s_guard_kind = -1, s_guard_value;
static int generic_guard(void *ctx, void *user) {
    const PeHookEquipmentGuard *g = ctx;
    (void)user;
    if (g->kind != 3) return 0;
    s_guard_kind = g->kind, s_guard_value = g->value;
    return g->value == 0x123;
}
#endif

static int native_generic_hooks(void) {
#ifndef PE_MODS
    puts("generic hooks: a build without mods has no hooks");
    return 77;
#else
    PeHookInit init = {0, "/tmp/pe-generic-hooks-test/parasite-eve.toml"};
    pe_host_init(&init);
    if (pe_hook_add(PE_HOOK_BP_PRICE, generic_bp_price, NULL, 0, "host") ||
        pe_hook_add(PE_HOOK_AMMO_POOL, generic_ammo_pool, NULL, 0, "host")) return 1;

    /* Bonus Points: the price a mod sets is what a step costs; 0 refuses it. */
    const int stat = g_BonusPointSpendStat, working = g_BonusPointSpendWorkingValue;
    const ItemDataRecord copy = g_BonusPointSpendItemCopy;
    g_BonusPointSpendStat = 0;
    g_BonusPointSpendItemCopy.bonusStats[0] = 5;
    g_BonusPointSpendWorkingValue = 1000;
    s_bp_price = 250;
    Menu_SpendBonusPoints(NULL, 0x4000);
    if (g_BonusPointSpendWorkingValue != 750 || g_BonusPointSpendItemCopy.bonusStats[0] != 6 || s_bp_calls != 1 ||
        s_bp_refund) {
        fprintf(stderr, "BP price: %d BP, bonus %d, %d calls\n", g_BonusPointSpendWorkingValue,
                g_BonusPointSpendItemCopy.bonusStats[0], s_bp_calls);
        return 1;
    }
    s_bp_price = 0;
    Menu_SpendBonusPoints(NULL, 0x4000);
    if (g_BonusPointSpendWorkingValue != 750 || g_BonusPointSpendItemCopy.bonusStats[0] != 6) return 1;
    s_bp_price = 900;                              /* more than is left */
    Menu_SpendBonusPoints(NULL, 0x4000);
    if (g_BonusPointSpendWorkingValue != 750 || g_BonusPointSpendItemCopy.bonusStats[0] != 6) return 1;
    g_BonusPointSpendStat = stat, g_BonusPointSpendWorkingValue = working, g_BonusPointSpendItemCopy = copy;

    /* Ammo: a mod's pool is the one a weapon draws from; one out of range keeps the game's. */
    ItemDataRecord gun = {0};
    const int saved5 = g_InvSpecialItemRecords[5].ammo, saved0 = g_InvSpecialItemRecords[0].ammo;
    g_InvSpecialItemRecords[5].ammo = 77;
    g_InvSpecialItemRecords[0].ammo = 12;
    s_pool_item = &gun;
    s_pool_choice = 5;
    if (Inv_AmmoPoolIndex(&gun, 0) != 5 || Inv_GetWeaponAmmoBase(&gun, 0) != 77) return 1;
    if (Inv_GetWeaponAmmoBase(NULL, 0) != 12) return 1;          /* no weapon: the game's pool */
    s_pool_choice = 9;
    if (Inv_AmmoPoolIndex(&gun, 0) != 0 || Inv_GetWeaponAmmoBase(&gun, 0) != 12) return 1;
    s_pool_choice = -1;
    if (Inv_AmmoPoolIndex(&gun, 0) != -1 || Inv_GetWeaponAmmoBase(&gun, 0) != 0) return 1;
    s_pool_item = NULL;
    if (Inv_AmmoPoolIndex(&gun, 2) != 2) return 1;               /* no mod's choice: the game's */
    g_InvSpecialItemRecords[5].ammo = saved5, g_InvSpecialItemRecords[0].ammo = saved0;

    /* An area hit: the aimed enemy's loss, and its two neighbours' (one already beaten: passed over) */
    {
        static EnemyCombatant aimed_core, near_core, beaten_core;
        static BattleEntity aimed, near, beaten;
        static Combatant aya;
        Combatant *saved_actor = g_ActiveActor;
        memset(&aimed_core, 0, sizeof aimed_core), memset(&near_core, 0, sizeof near_core);
        memset(&beaten_core, 0, sizeof beaten_core), memset(&aya, 0, sizeof aya);
        aimed.core = &aimed_core, near.core = &near_core, beaten.core = &beaten_core;
        aimed_core.hpAlive = 100, near_core.hpAlive = 100, beaten_core.hpAlive = 0;
        aya.stateFlags = 0x80000;                  /* the game's own power for it, no weapon record */
        aya.stat1E = 40;
        g_ActiveActor = &aya;
        s_spread_to[0] = &near, s_spread_to[1] = &beaten;
        if (pe_hook_add(PE_HOOK_ENEMY_DAMAGE, generic_spread, NULL, 0, "host")) return 1;
        Battle_StepEnemyMovement(&aimed);
        g_ActiveActor = saved_actor;
        if (aimed_core.hpAlive >= 100 || near_core.hpAlive != 70 || !(near_core.coreFlags & 0x4000) ||
            beaten_core.hpAlive != 0 || beaten_core.coreFlags) {
            fprintf(stderr, "spread: aimed %d, near %d (flags %X), beaten %d\n", aimed_core.hpAlive, near_core.hpAlive,
                    near_core.coreFlags, beaten_core.hpAlive);
            return 1;
        }
        s_spread_to[0] = s_spread_to[1] = NULL;
    }

    /* A live round asks how its shot is shown, both parts on at first; hidden, it still counts its rounds */
    {
        static BattleAction action;
        static Combatant aya;
        static BattleEntity body;
        Combatant *saved_actor = g_ActiveActor;
        void *saved_body = (void *)g_PlayerEntity;
        const int saved_slot = g_BattleAttackPmSlot;
        memset(&action, 0, sizeof action), memset(&aya, 0, sizeof aya), memset(&body, 0, sizeof body);
        aya.action = &action, action.actionCode.actionId = 1, action.attackWord = 2;
        g_ActiveActor = &aya, g_PlayerEntity = (void *)&body, g_BattleAttackPmSlot = -1;
        if (pe_hook_add(PE_HOOK_WEAPON_SHOT, generic_shot, NULL, 0, "host")) return 1;
        s_shot_hide = 1;                           /* hidden: no sound placed (no camera here to place it by) */
        Battle_FinalizeAttackResult();
        const int first = s_shot_calls == 1 && s_shot_part == PE_SHOT_ROUND && s_shot_defaults &&
                          (action.attackWord & 0x3FF) == 1;
        Battle_FinalizeAttackResult();
        const int hidden = s_shot_calls == 2 && (action.attackWord & 0x3FF) == 0 && g_BattleHitPending == 1;
        aya.stateFlags = 0x100000;                 /* no live round: not asked */
        action.attackWord = 1;
        Battle_FinalizeAttackResult();
        g_ActiveActor = saved_actor, g_PlayerEntity = saved_body, g_BattleAttackPmSlot = saved_slot;
        if (!first || !hidden || s_shot_calls != 2) {
            fprintf(stderr, "weapon shot: %d calls, part %d, rounds left %d\n", s_shot_calls, s_shot_part,
                    (int)(action.attackWord & 0x3FF));
            return 1;
        }
    }

    /* A swap of an equipped bag slot with the active list asks the guard (kind 3) first */
    {
        if (pe_hook_add(PE_HOOK_EQUIPMENT_GUARD, generic_guard, NULL, 0, "host")) return 1;
        const s32 saved_count = g_InvTransferItemCount;
        const s16 saved_slot = g_InvTransferItemList[0], saved_item = g_AyaInventoryItems[0];
        s16 active[2] = {0x77, 0};
        s16 *saved_active = g_InvActiveItemList;
        g_InvTransferItemCount = 1, g_InvTransferItemList[0] = 0, g_AyaInventoryItems[0] = 0x123;
        g_InvActiveItemList = active;
        const int swapped = Inv_RebuildWithSlotLimit(0x34, 0, 0x33, 0);
        g_InvActiveItemList = saved_active;
        g_InvTransferItemCount = saved_count, g_InvTransferItemList[0] = saved_slot;
        const s16 bag = g_AyaInventoryItems[0];
        g_AyaInventoryItems[0] = saved_item;
        if (swapped || s_guard_kind != 3 || s_guard_value != 0x123 || bag != 0x123 || active[0] != 0x77) {
            fprintf(stderr, "guard: swapped %d, kind %d value %X\n", swapped, s_guard_kind, s_guard_value);
            return 1;
        }
        /* An item no mod keeps in place goes to storage and back: the host's own guard lets it (#430) */
        g_InvTransferItemCount = 1, g_InvTransferItemList[0] = 0, g_AyaInventoryItems[0] = 0x124;
        active[0] = 0;
        g_InvActiveItemList = active;
        const int stored = Inv_RebuildWithSlotLimit(0x33, 0, 0x34, 0) && active[0] == 0x124 && !g_AyaInventoryItems[0];
        const int taken = Inv_RebuildWithSlotLimit(0x34, 0, 0x33, 0) && !active[0] && g_AyaInventoryItems[0] == 0x124;
        g_InvActiveItemList = saved_active;
        g_InvTransferItemCount = saved_count, g_InvTransferItemList[0] = saved_slot;
        g_AyaInventoryItems[0] = saved_item;
        if (!stored || !taken) {
            fprintf(stderr, "guard: an ordinary item stored %d, taken back %d\n", stored, taken);
            return 1;
        }
    }

    puts("Generic hooks: the BP price, the ammo pool, an area hit, the bag swap guard and a hidden shot a mod picks are what the game uses");
    return 0;
#endif
}
