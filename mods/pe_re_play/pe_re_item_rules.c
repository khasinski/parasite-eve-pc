#include "pe_re_item_rules.h"
#include "pe_re_session.h"
#include "pe_re2_room_names.h"
#include "pe_re_game_pack.h"

#include <string.h>

/* ---- RE2 item rules ---- */

static int re2_pocket_slots(const PeReProgress *p, unsigned player) {
    (void)p;
    (void)player;
    return PE_RE_POCKET_SLOTS;
}

static PeReItemCategory re2_category(uint16_t item) {
    if (item == PE_RE2_INK_RIBBON) return PE_RE_CAT_SAVE_TOKEN;
    if (item >= 0x01 && item <= 0x13) return PE_RE_CAT_WEAPON;
    if (item >= 0x14 && item <= 0x1D) return PE_RE_CAT_AMMO;
    if (item >= 0x20 && item <= 0x29) return PE_RE_CAT_RECOVERY;
    if (item == 0x2A || item == 0x2B || item == 0x2C) return PE_RE_CAT_UPGRADE;
    if (item >= PE_RE2_FILE_FIRST && item <= PE_RE2_FILE_LAST) return PE_RE_CAT_FILE;
    if (item >= 0x2D && item <= 0x62) return PE_RE_CAT_KEY;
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

static int re2_heal_spec(uint16_t item, PeReHealSpec *out) {
    static const struct { uint16_t id; int pct; int cure; } k_heals[] = {
        {0x20, 100, 0}, /* First Aid Spray */
        {0x21,  30, 0}, /* Green Herb */
        {0x23,   0, 1}, /* Blue Herb */
        {0x24,  65, 0}, /* Mixed Herb (G+G) */
        {0x25, 100, 0}, /* Mixed Herb (G+R) */
        {0x26,  30, 1}, /* Mixed Herb (G+B) */
        {0x27, 100, 0}, /* Mixed Herb (G+G+G) */
        {0x28,  65, 1}, /* Mixed Herb (G+G+B) */
        {0x29, 100, 1}, /* Mixed Herb (G+R+B) */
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

static const PeReCombineRecipe k_re2_recipes[] = {
    /* Key-item pairs (RE2 ItemTable) */
    {0x38, 0x39, 0x37, 1, 1, 1, 0}, /* Jaguar Stone halves -> Jaguar Stone */
    {0x40, 0x41, 0x42, 1, 1, 1, 0}, /* Plastic Bomb + Detonator -> Bomb & Detonator */
    /* Herb mixtures */
    {0x21, 0x21, 0x24, 1, 1, 1, 0}, /* G + G -> G+G */
    {0x21, 0x22, 0x25, 1, 1, 1, 0}, /* G + R -> G+R */
    {0x21, 0x23, 0x26, 1, 1, 1, 0}, /* G + B -> G+B */
    {0x24, 0x21, 0x27, 1, 1, 1, 0}, /* (G+G) + G -> G+G+G */
    {0x24, 0x23, 0x28, 1, 1, 1, 0}, /* (G+G) + B -> G+G+B */
    {0x25, 0x23, 0x29, 1, 1, 1, 0}, /* (G+R) + B -> G+R+B */
    {0x26, 0x21, 0x28, 1, 1, 1, 0}, /* (G+B) + G -> G+G+B */
    {0x26, 0x22, 0x29, 1, 1, 1, 0}, /* (G+B) + R -> G+R+B */
};

static const PeReCombineRecipe *re2_combine_recipe(uint16_t a, uint16_t b) {
    for (size_t i = 0; i < sizeof k_re2_recipes / sizeof *k_re2_recipes; i++) {
        const PeReCombineRecipe *r = &k_re2_recipes[i];
        if ((r->item_a == a && r->item_b == b) ||
            (!r->ordered && r->item_a == b && r->item_b == a))
            return r;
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
    .pocket_slots = re2_pocket_slots,
    .category = re2_category,
    .slot_width = re2_slot_width,
    .can_store_in_box = re2_can_store_in_box,
    .is_unlimited = re2_is_unlimited,
    .heal_spec = re2_heal_spec,
    .combine_recipe = re2_combine_recipe,
    .stage_name = pe_re2_stage_name,
    .room_name = pe_re2_room_name,
    .icon = re2_icon,
    .doc_pages = re2_doc_pages,
};

/* ---- Provider registry ---- */

enum { MAX_CUSTOM_PROVIDERS = 8 };
static const PeReItemRules *s_custom[MAX_CUSTOM_PROVIDERS];

const PeReItemRules *pe_re_item_rules(const char *game) {
    if (!game || !game[0]) return NULL;
    const PeReGamePack *pack = pe_re_game_pack(game);
    if (pack && pack->items) return pack->items;
    for (int i = 0; i < MAX_CUSTOM_PROVIDERS; i++)
        if (s_custom[i] && s_custom[i]->game && !strcmp(s_custom[i]->game, game))
            return s_custom[i];
    return NULL;
}

int pe_re_item_rules_register(const PeReItemRules *rules) {
    if (!rules || !rules->game || !rules->game[0]) return -1;
    if (pe_re_item_rules(rules->game)) return -1;
    for (int i = 0; i < MAX_CUSTOM_PROVIDERS; i++) {
        if (!s_custom[i]) {
            s_custom[i] = rules;
            return 0;
        }
    }
    return -1;
}

void pe_re_item_rules_unregister(const char *game) {
    if (!game || !game[0]) return;
    for (int i = 0; i < MAX_CUSTOM_PROVIDERS; i++)
        if (s_custom[i] && s_custom[i]->game && !strcmp(s_custom[i]->game, game))
            s_custom[i] = NULL;
}
