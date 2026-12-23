/* RE2's part of the item_rules family, listed in RE2's game pack (pe_re_game_re2.c). */

#include "pe_re_item_rules.h"
#include "pe_re_session.h"
#include "pe_re2_room_names.h"
#include "pe_re_game_pack.h"
#include <string.h>
#include "pe_re_game_re2.h"
#include "pe_re2_decomp.h"

/* ---- RE2 item rules ---- */

/* STATUS.C: Max_item_num is 8 at a new game and 10 once Item_flg 0x3F, the Side Pack, is on (St_init). The flag
 * is saved with the rest of Item_flg, so a loaded game keeps its 10. */
static int re2_pocket_slots(const PeReProgress *p, unsigned player) {
    (void)player;
    return p && pe_re_flag(&p->flags, PE_RE_FG_ITEM, PE_RE2_SIDE_PACK_FLAG) ? PE_RE2_POCKET_SIDE_PACK
                                                                           : PE_RE2_POCKET_SLOTS;
}

static const uint8_t k_item_max[PE_RE2_ITEM_COUNT] = PE_RE2_ITEM_MAX;   /* generated (pe_re2_decomp.h) */

static int re2_stack_max(uint16_t item) { return item < PE_RE2_ITEM_COUNT ? k_item_max[item] : 0; }

static int is_herb(uint16_t item) { return item >= PE_RE2_HERB_FIRST && item <= PE_RE2_HERB_LAST; }

static PeReItemCategory re2_category(uint16_t item) {
    if (item == PE_RE2_INK_RIBBON) return PE_RE_CAT_SAVE_TOKEN;
    if (item >= 0x01 && item <= 0x13) return PE_RE_CAT_WEAPON;
    if (item >= 0x14 && item <= 0x1D) return PE_RE_CAT_AMMO;
    if (item >= PE_RE2_HANDGUN_PARTS && item <= PE_RE2_SHOTGUN_PARTS) return PE_RE_CAT_UPGRADE;
    if (item == PE_RE2_FIRST_AID_SPRAY || is_herb(item)) return PE_RE_CAT_RECOVERY;
    if (item >= PE_RE2_FILE_FIRST && item <= PE_RE2_FILE_LAST) return PE_RE_CAT_FILE;
    if (item >= 0x1F && item <= 0x62) return PE_RE_CAT_KEY;
    return PE_RE_CAT_MISC;
}

static int re2_slot_width(uint16_t item) {
    if (item >= PE_RE2_FILE_FIRST && item <= PE_RE2_FILE_LAST) return 0;
    return (item >= PE_RE2_WIDE_FIRST && item <= PE_RE2_WIDE_LAST) ? 2 : 1;
}

/* STATUS.C's Status_init_m: icon = item, a two-slot item's right half 0x56 on. Its files have none. */
static int re2_icon(uint16_t item, unsigned half) {
    if (!item || item >= 0x64) return -1;
    if (!half) return item;
    return re2_slot_width(item) == 2 ? item + 0x56 : -1;
}

static int re2_can_store_in_box(uint16_t item) {
    return item != 0;
}

static int re2_is_unlimited(uint16_t item, unsigned count) {
    return item == 0x12 || (count == 0xFFu && (item == 0x0F || item == 0x11));
}

/* ST_SUB00.C St_com_use_equip: what each recovery item gives, as a share of Max_life. The spray and the
 * full-heal mixes give it all, a Green Herb a quarter, G+G and G+G+B half; Blue cures poison; the Red Herb
 * only mixes. */
static int re2_heal_spec(uint16_t item, PeReHealSpec *out) {
    static const struct { uint16_t id; int pct; int cure; } k_heals[] = {
        {PE_RE2_FIRST_AID_SPRAY, 100, 0},
        {0x26,  25, 0}, /* Green Herb: Max_life >> 2 */
        {0x28,   0, 1}, /* Blue Herb: Poison_timer = 0 */
        {0x29,  50, 0}, /* Mixed Herb (G+G): >> 1 */
        {0x2A, 100, 0}, /* Mixed Herb (G+R) */
        {0x2B,  25, 1}, /* Mixed Herb (G+B) */
        {0x2C, 100, 0}, /* Mixed Herb (G+G+G) */
        {0x2D,  50, 1}, /* Mixed Herb (G+G+B) */
        {0x2E, 100, 1}, /* Mixed Herb (G+R+B) */
    };
    for (size_t i = 0; i < sizeof k_heals / sizeof *k_heals; i++) {
        if (k_heals[i].id == item) {
            if (out) {
                out->heal_pct = k_heals[i].pct;
                out->cure_poison = k_heals[i].cure;
                out->usable_in_field = 1;
                out->usable_in_battle = 1;
            }
            return 1;
        }
    }
    return 0;
}

/* RE2's own mixes (ST_SUB04.C's Item_data_tbl and its ITEM_MIX_DATA tables, generated into pe_re2_decomp.h):
 * the ones that put two case items together into a third, keys and herbs. RE2 lists a pair under both items,
 * either order; ammo stacking and loading go through the ammo route, and a gun part goes with a gun Aya
 * carries, not with a case item. */
static const struct { uint8_t item, with, kind, result; } k_mixes[PE_RE2_ITEM_MIX_COUNT] = PE_RE2_ITEM_MIXES;

static int case_mix(uint8_t kind, uint16_t a, uint16_t b) {
    return (kind == PE_RE2_MIX_COMBINE || kind == PE_RE2_MIX_HERB) &&
           re2_category(a) != PE_RE_CAT_WEAPON && re2_category(b) != PE_RE_CAT_WEAPON;
}

static const PeReCombineRecipe *re2_combine_recipe(uint16_t a, uint16_t b) {
    static PeReCombineRecipe found;
    for (size_t i = 0; i < PE_RE2_ITEM_MIX_COUNT; i++)
        if (k_mixes[i].item == a && k_mixes[i].with == b && case_mix(k_mixes[i].kind, a, b)) {
            found = (PeReCombineRecipe){a, b, k_mixes[i].result, 1, 1, 1, 0};
            return &found;
        }
    return NULL;
}

/* RE2's gun parts (the same table, kind 4 with a gun): a part and the gun it fits make that gun's custom
 * version, listed under both, so either order is found. A part that fits no gun (Claire's handgun, the
 * Colt) has no entry. */
static const PeReCombineRecipe *re2_weapon_recipe(uint16_t part, uint16_t weapon) {
    static PeReCombineRecipe found;
    if (re2_category(part) == PE_RE_CAT_WEAPON) {              /* either order: the part first */
        const uint16_t t = part;
        part = weapon, weapon = t;
    }
    if (re2_category(part) != PE_RE_CAT_UPGRADE || re2_category(weapon) != PE_RE_CAT_WEAPON) return NULL;
    for (size_t i = 0; i < PE_RE2_ITEM_MIX_COUNT; i++)
        if (k_mixes[i].kind == PE_RE2_MIX_COMBINE && k_mixes[i].item == part && k_mixes[i].with == weapon) {
            found = (PeReCombineRecipe){part, weapon, k_mixes[i].result, 1, 1, 1, 0};
            return &found;
        }
    return NULL;
}

/* ST_SUB00.C's St_menu_init: Easy's hint files grow with the story. Each step is the last page (from 0) that can be
 * read once a flag is set, the later steps over the earlier. */
static int re2_doc_pages(uint16_t item, int there, const PeReFlags *f) {
    typedef struct { uint8_t group, bit, last; } Step;
    enum { SCENARIO = 3, COMMON = 4 };
    static const Step k_leon[] = {{COMMON, 0x0F, 3}, {PE_RE_FG_MAP, 0x40, 5}, {PE_RE_FG_MAP, 0x3C, 6}, {PE_RE_FG_MAP, 0x4F, 8},
                                  {PE_RE_FG_MAP, 0x5A, 9}, {PE_RE_FG_MAP, 0x69, 11}, {PE_RE_FG_ITEM2, 0x2B, 12}, {SCENARIO, 0x24, 14}};
    static const Step k_claire[] = {{COMMON, 0, 4}, {PE_RE_FG_MAP, 0x40, 6}, {PE_RE_FG_MAP, 0x4F, 9}, {PE_RE_FG_ITEM2, 0x2B, 10},
                                    {SCENARIO, 0x43, 14}};
    if (item != PE_RE2_HINTS_LEON && item != PE_RE2_HINTS_CLAIRE) return there;
    const int leon = item == PE_RE2_HINTS_LEON;
    const Step *k = leon ? k_leon : k_claire;
    int last = 2;
    for (size_t i = 0; f && i < (leon ? sizeof k_leon : sizeof k_claire) / sizeof *k; i++)
        if (pe_re_flag(f, k[i].group, k[i].bit)) last = k[i].last;
    return last + 1 < there ? last + 1 : there;
}

const PeReItemRules pe_re_item_rules_re2 = {
    .game = "re2",
    .box_slots = PE_RE_BOX_MAX,
    .save_token_item = PE_RE2_INK_RIBBON,
    .save_token_name = "Ink Ribbon",
    .pocket_slots = re2_pocket_slots,
    .category = re2_category,
    .slot_width = re2_slot_width,
    .can_store_in_box = re2_can_store_in_box,
    .is_unlimited = re2_is_unlimited,
    .heal_spec = re2_heal_spec,
    .combine_recipe = re2_combine_recipe,
    .weapon_recipe = re2_weapon_recipe,
    .stage_name = pe_re2_stage_name,
    .room_name = pe_re2_room_name,
    .icon = re2_icon,
    .doc_pages = re2_doc_pages,
    .stack_max = re2_stack_max,
};
