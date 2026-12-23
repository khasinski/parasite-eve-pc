/* --generic-hooks: the game's own code calls the generic hooks a mod from outside the repository builds on
 * (include/pe_hooks.h): the Bonus Point price (PE_HOOK_BP_PRICE) and the ammo pool (PE_HOOK_AMMO_POOL).
 * The others (save inventory, title, defeat, weapon fired, texture uploads) need a running game; they
 * are read-only notices or have a plain default, checked by every run of the game. */
#include "pe1/menu_bonus_stats.h"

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

    puts("Generic hooks: the BP price and the ammo pool a mod picks are what the game uses");
    return 0;
#endif
}
