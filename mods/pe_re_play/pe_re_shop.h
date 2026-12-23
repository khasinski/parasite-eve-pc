/* RE-Play's BP shop (inventory doc 13.3): what the player's points buy, and what kills pay, by preset.
 *
 * Game-neutral. The prices and the bag's cap sit in the game pack's tuning profile per preset
 * (PeReCombatTuning bp_* and bag_cap); what each enemy kind pays sits in the pack (kill_points). A profile
 * with every price 0 has no shop at all, and then kills pay nothing either (RE2's Classic, as RE2 has no
 * BP). The host asks before each step its own BP screen takes, and adds what kills pay to its points. */
#ifndef PE_RE_SHOP_H
#define PE_RE_SHOP_H

enum {
    PE_RE_BUY_GUN_ATTACK = 0,   /* a gun's Attack, a point */
    PE_RE_BUY_MELEE_ATTACK,     /* the melee weapon's Attack, a point */
    PE_RE_BUY_CAPACITY,         /* an Item Capacity step: a bigger bag */
    PE_RE_BUY_OTHER,            /* Range, Bullets, armor and the player's other stats */
    PE_RE_BUY_KINDS
};

/* What one step of `buy` costs in the active preset, or 0: not for sale (no shop, an unknown kind, a game
 * with no pack). */
int pe_re_shop_price(const char *game, int buy);
/* 1 when the active preset has a shop at all (some price above 0). */
int pe_re_shop_open(const char *game);
/* 1 when an Item Capacity step may make the bag `slots_after` slots: no shop says no, a cap of 0 leaves it to
 * the host. */
int pe_re_shop_bag_ok(const char *game, int slots_after);
/* The BP a kill of `kind` pays in the active preset: the pack's, 0 when the preset has no shop. */
int pe_re_kill_points(const char *game, int kind);

#endif
