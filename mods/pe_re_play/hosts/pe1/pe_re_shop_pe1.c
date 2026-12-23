/* RE-Play's BP shop on PE1 (pe_re_shop.h): the price of each step on PE's own Bonus Point screen, and the
 * BP kills pay added to Aya's. Only while RE-Play is playing; otherwise PE's 100 a step stands. */
#include "../../pe_re_shop.h"
#include "pe_mod_host.h"
#include "pe_mod_api.h"
#include "pe_hooks.h"
#include "pe1/aya.h"
#include "pe1/inventory.h"

#include <stddef.h>

const char *pe_re_weapon_game(void);

#define GUN_KIND_FIRST 1     /* PE records: 1 to 7 guns, 8 clubs */
#define GUN_KIND_LAST 7
#define CLUB_KIND 8
#define STAT_ATTACK 0
#define STAT_CAPACITY 6      /* Aya's Item Capacity (5 is Active Time) */
#define BP_LIMIT 0x1869F     /* AyaSaveState.bonus_points' own clamp, 99,999 */

/* What a step on PE's screen buys, in the shop's words */
static int buy_of(const PeHookBpPrice *q) {
    if (q->stat == STAT_CAPACITY) return PE_RE_BUY_CAPACITY;
    if (q->stat == STAT_ATTACK && q->item) {
        if (q->item->kind == CLUB_KIND) return PE_RE_BUY_MELEE_ATTACK;
        if (q->item->kind >= GUN_KIND_FIRST && q->item->kind <= GUN_KIND_LAST) return PE_RE_BUY_GUN_ATTACK;
    }
    return PE_RE_BUY_OTHER;
}

/* How many bag slots Aya's Item Capacity gives once this step is bought (PE's level table) */
static int bag_after_step(int value) {
    int distance = 0, level = 0;
    Aya_StatQueryDistanceAndSubLevel(STAT_CAPACITY, value, &distance, NULL);
    if (distance <= 0) return -1;
    Aya_StatQueryLevelAndSubLevel(STAT_CAPACITY, value + distance, &level, NULL);
    const AyaLevelStats *row = Aya_LookupLevelStats(level);
    return row ? row->inventoryCapacity : -1;
}

static int bp_price(void *ctx, void *user) {
    PeHookBpPrice *q = ctx;
    const char *game = pe_re_weapon_game();
    (void)user;
    if (!q || !game) return 0;
    const int buy = buy_of(q);
    int price = pe_re_shop_price(game, buy);
    if (price > 0 && buy == PE_RE_BUY_CAPACITY && !q->refund) {
        const int slots = bag_after_step(q->value);
        if (slots >= 0 && !pe_re_shop_bag_ok(game, slots)) price = 0;
    }
    q->price = price;
    return 0;
}

void pe_re_shop_hooks(void) {
    pe_hook_add(PE_HOOK_BP_PRICE, bp_price, NULL, PE_PRIORITY_LATE, "pe_re_play");
}

/* re_host add_points: a kill's BP into Aya's own, up to the game's limit */
void pe_re_shop_add_points(unsigned points) {
    const unsigned before = g_AyaSaveState.bonus_points;
    const unsigned after = before + points > BP_LIMIT ? BP_LIMIT : before + points;
    g_AyaSaveState.bonus_points = after;
    pe_mod_log("pe_re_play", "shop: kill paid %u BP, %u now", after - before, after);
}
