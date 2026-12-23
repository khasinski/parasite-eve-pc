#ifndef PE_RE_ITEM_RULES_H
#define PE_RE_ITEM_RULES_H
/* Per-game item, capacity, combination, and recovery rules for the portable inventory facade.
 * Game-neutral contract: shared inventory and menu code query a registered PeReItemRules provider
 * rather than branching on source-game item IDs. Host-free and headless-testable. */
#include <stddef.h>
#include <stdint.h>

#include "pe_re_rules.h"

typedef enum {
    PE_RE_CAT_KEY = 0,
    PE_RE_CAT_WEAPON,
    PE_RE_CAT_AMMO,
    PE_RE_CAT_RECOVERY,
    PE_RE_CAT_UPGRADE,
    PE_RE_CAT_SAVE_TOKEN,
    PE_RE_CAT_FILE,
    PE_RE_CAT_MISC
} PeReItemCategory;

typedef struct {
    uint16_t item_a;
    uint16_t item_b;
    uint16_t result;
    uint16_t qty_a;          /* units of item_a consumed (0 treated as 1) */
    uint16_t qty_b;          /* units of item_b consumed (0 treated as 1) */
    uint16_t result_qty;     /* units of result produced (0 treated as 1) */
    uint8_t ordered;         /* 0: commutative (a+b == b+a), 1: order-sensitive */
} PeReCombineRecipe;

typedef struct {
    int heal_pct;            /* 0..100 (% of max HP); 100 for full heal */
    int cure_poison;         /* 1 if clears poison status */
    int usable_in_field;
    int usable_in_battle;
} PeReHealSpec;

typedef struct PeReItemRules {
    const char *game;        /* e.g. "re2", "re1", "re3", or a test fixture ID */
    int box_slots;           /* max item box entries (<= PE_RE_BOX_MAX) */
    uint16_t save_token_item;/* e.g. Ink Ribbon; 0 if none */
    const char *save_token_name;   /* its name in what RE-Play says ("Ink Ribbon"), with save_token_item */

    int (*pocket_slots)(const PeReProgress *p, unsigned player);
    PeReItemCategory (*category)(uint16_t item);
    int (*slot_width)(uint16_t item);                       /* 1 or 2; 0: takes no slot (a file) */
    int (*can_store_in_box)(uint16_t item);                 /* 1 if allowed in item box */
    int (*is_unlimited)(uint16_t item, unsigned count);     /* 1 if count represents endless */
    int (*heal_spec)(uint16_t item, PeReHealSpec *out);     /* 1 if recovery item */
    const PeReCombineRecipe *(*combine_recipe)(uint16_t a, uint16_t b);
    const char *(*stage_name)(uint32_t stage);
    const char *(*room_name)(uint32_t stage, uint32_t room); /* optional verified room label (Phase F) */
    /* Optional. The item's picture in the game's "items/icons" record; `half` 1 is the right half of an
     * item drawn two slots wide. -1: none (the menu shows its category instead). */
    int (*icon)(uint16_t item, unsigned half);
    /* Optional. How many of a readable file's `there` pages can be read now, where the story adds some. */
    int (*doc_pages)(uint16_t item, int there, const PeReFlags *f);
    /* Optional. The most of the item one case slot holds in the game (RE2's Item_max); the ammo carry cap is
     * this times the preset's multiplier. 0: the game gives none. */
    int (*stack_max)(uint16_t item);
    /* Optional. A part that upgrades a carried weapon (RE2's gun parts): `part` (a case item) with
     * `weapon` (an owned weapon) in either order makes the weapon `result`, the part used up, the
     * weapon loaded full and still in hand if it was. The recipe's item_a is the part, item_b the
     * weapon. NULL: no such part fits. */
    const PeReCombineRecipe *(*weapon_recipe)(uint16_t part, uint16_t weapon);
} PeReItemRules;

/* Look up a compiled or dynamically registered provider by game ID, or NULL if unknown. */
const PeReItemRules *pe_re_item_rules(const char *game);
/* Register an additional provider (e.g. a second game or synthetic test fixture).
 * Rejects NULL, empty game ID, or duplicate game ID. Returns 0 on success, -1 on error. */
int pe_re_item_rules_register(const PeReItemRules *rules);
/* Remove a dynamically registered provider (primarily for unit tests). */
void pe_re_item_rules_unregister(const char *game);


#endif
