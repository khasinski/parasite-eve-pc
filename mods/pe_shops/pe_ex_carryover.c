/*
 * Wayne Equipment Naming (issue #240) and EX Carryover + Day 2 Archive (issue #242).
 *
 * Persistence uses three compact PeExtensionSection records in .pe-ext/ (each <= 2048 bytes):
 *   "pe_shops/carry_meta"  : 128-slot flags/itemId guard + 64-entry custom nickname table (1416 B)
 *   "pe_shops/carry_arch0" : Archive slots  0..31 (1796 B)
 *   "pe_shops/carry_arch1" : Archive slots 32..63 (1796 B, enabled only when > 32 items archived)
 *
 * Native bit 0x10 (ITEM_DATA_FLAG_GENERIC_DESCRIPTION) is never mutated by cosmetic renames or
 * paid EX registrations, keeping Wayne's free endgame weapon + armor pair completely independent.
 */
#include <stdio.h>
#include <string.h>

#include "pe_ex_carryover.h"
#include "pe_extension_store.h"
#include "pe_hooks.h"
#include "pe_mod_host.h"
#include "pe_services.h"
#include "pe_shops.h"
#include "pe_workshop_model.h"
#include "pe1/game_state.h"
#include "pe1/game_state_types.h"
#include "pe1/inventory_slots.h"
#include "pe1/item_ids.h"
#include "pe1/text.h"

#define PE_CARRY_MAGIC          0x50454358u /* "PECX" */
#define PE_CARRY_VERSION        1u
#define PE_CARRY_INV_CMD_NEWEX  1117        /* INV_CMD_START_NEW_GAME */
#define PE_CARRY_STORAGE_SLOTS  100
#define PE_CARRY_SPECIAL_SLOTS  82
#define PE_CARRY_ARMOR_KIND     9u
#define PE_CARRY_NATIVE_TAG_BIT 0x10u

/* ---- Persistent .pe-ext/ section layouts (each strictly <= 2048 bytes) ---- */
typedef struct PeCarryMetaSection {
    uint32_t magic;
    uint16_t version;
    uint16_t name_count;
    uint8_t slot_flags[PE_CARRY_SLOTS];
    uint8_t slot_item_id[PE_CARRY_SLOTS];
    PeCarryNameEntry names[PE_CARRY_NAME_CAP];
} PeCarryMetaSection;

typedef struct PeCarryArchiveHalf {
    uint16_t count;
    uint16_t reserved;
    PeCarryArchiveEntry entries[PE_CARRY_ARCHIVE_HALF];
} PeCarryArchiveHalf;

static PeCarryMetaSection s_meta;
static PeCarryArchiveHalf s_arch0;
static PeCarryArchiveHalf s_arch1;

static int s_meta_check(const void *cand) {
    const PeCarryMetaSection *m = (const PeCarryMetaSection *)cand;
    if (m->magic == 0 && m->version == 0) return 0;
    if (m->magic != PE_CARRY_MAGIC || m->version != PE_CARRY_VERSION) return -1;
    if (m->name_count > PE_CARRY_NAME_CAP) return -1;
    return 0;
}

static int s_arch_check(const void *cand) {
    const PeCarryArchiveHalf *h = (const PeCarryArchiveHalf *)cand;
    return h->count <= PE_CARRY_ARCHIVE_HALF ? 0 : -1;
}

static const PeExtensionSection s_sec_meta  = {"pe_shops/carry_meta",  1, 1, sizeof s_meta,  &s_meta,  NULL, s_meta_check, NULL};
static const PeExtensionSection s_sec_arch0 = {"pe_shops/carry_arch0", 1, 1, sizeof s_arch0, &s_arch0, NULL, s_arch_check, NULL};
static const PeExtensionSection s_sec_arch1 = {"pe_shops/carry_arch1", 1, 1, sizeof s_arch1, &s_arch1, NULL, s_arch_check, NULL};

static int s_sections_registered;
static int s_storage_override = -1;
static const uint8_t *s_editor_preview_buf;

/* ---- Pre-EX transition staging (ephemeral between 1117 and PE_HOOK_EX_POST_RESET) ---- */
typedef struct PeCarryFreePairSnap {
    int active;
    int eq_slot;
    uint8_t item_id;
    uint8_t flags;
    uint8_t name[PE_CARRY_NAME_BYTES];
} PeCarryFreePairSnap;

static int s_ex_pending_active;
static PeCarryFreePairSnap s_ex_free_weapon;
static PeCarryFreePairSnap s_ex_free_armor;
static PeCarryArchiveEntry s_ex_staged[PE_CARRY_ARCHIVE_CAP];
static int s_ex_staged_count;

/* ---- Verified Chrysler Building one-time / exclusive weapons and armor ---- */
static const uint8_t s_chrysler_ids[] = {
    /* Melee */
    ITEM_CLUB_4, ITEM_CLUB_5,
    /* Handguns */
    ITEM_M8000, ITEM_M96R, ITEM_P229, ITEM_M1911A5, ITEM_USP_3, ITEM_MARK_23,
    ITEM_G20, ITEM_M712, ITEM_AM44,
    /* Shotguns */
    ITEM_M870_2, ITEM_M500_2, ITEM_MAVERICK, ITEM_S12,
    /* Machine Guns */
    ITEM_MP5A5, ITEM_MP5SD6, ITEM_MINI_UZ, ITEM_FULL_UZ,
    /* Rifles */
    ITEM_SG550, ITEM_SAR, ITEM_TYPE64, ITEM_XM177E2, ITEM_PSG_1, ITEM_FA_MAS,
    /* Grenade & Rocket Launchers */
    ITEM_M203_5, ITEM_M203_6, ITEM_M79_5, ITEM_M79_6, ITEM_AT4, ITEM_AT4_1,
    /* Armor */
    ITEM_SP_SUIT_2, ITEM_SP_ARMOR_1, ITEM_SP_ARMOR_2,
    ITEM_SV_SUIT_2, ITEM_SV_ARMOR_1, ITEM_SV_ARMOR_2,
    ITEM_CR_SUIT_2, ITEM_CR_ARMOR_1, ITEM_CR_ARMOR_2,
    ITEM_B_SUIT_2, ITEM_B_ARMOR,
    ITEM_CM_ARMOR_1, ITEM_CM_ARMOR_2, ITEM_CM_SUIT_2,
};

int pe_carry_is_chrysler_collectible(uint8_t item_id) {
    size_t i;
    for (i = 0; i < sizeof s_chrysler_ids / sizeof s_chrysler_ids[0]; ++i) {
        if (s_chrysler_ids[i] == item_id) return 1;
    }
    return 0;
}

static void ensure_meta_header(void) {
    if (s_meta.magic != PE_CARRY_MAGIC) {
        int i;
        memset(&s_meta, 0, sizeof s_meta);
        s_meta.magic = PE_CARRY_MAGIC;
        s_meta.version = PE_CARRY_VERSION;
        for (i = 0; i < PE_CARRY_NAME_CAP; ++i) {
            s_meta.names[i].slot = 0xFFu;
            s_meta.names[i].text[0] = 0xFFu;
        }
    }
}

static void enable_meta_section(void) {
    ensure_meta_header();
    if (s_sections_registered) (void)pe_extension_enable(&s_sec_meta);
}

static void enable_arch_sections(int total_entries) {
    if (!s_sections_registered) return;
    if (total_entries > 0) (void)pe_extension_enable(&s_sec_arch0);
    if (total_entries > PE_CARRY_ARCHIVE_HALF) (void)pe_extension_enable(&s_sec_arch1);
}

static int bag_limit(void) {
    int cap = g_AyaSaveState.inventory_slot_count;
    if (cap <= 0) cap = 10;
    if (cap > 50) cap = 50;
    return cap;
}

int pe_carry_is_equipment_slot(int eq_slot) {
    const ItemDataRecord *rec;
    if (eq_slot < 0 || eq_slot >= PE_CARRY_SLOTS) return 0;
    rec = &g_InventoryRuntime.equipment[eq_slot];
    return rec->iconId != 0 && rec->itemId != 0;
}

int pe_carry_storage_open(void) {
    if (s_storage_override >= 0) return s_storage_override;
    return g_GameState.current_story_day >= 2 || g_GameState.pending_story_day >= 2;
}

void pe_carry_set_storage_open_override(int state) { s_storage_override = state; }
void pe_carry_set_editor_preview_buf(const uint8_t *buf) { s_editor_preview_buf = buf; }

/* ---- Glyph string helpers (0xFF-terminated) ---- */
static void copy_glyph_name(uint8_t dst[PE_CARRY_NAME_BYTES], const uint8_t *src) {
    int i = 0;
    if (src) {
        while (i < PE_CARRY_NAME_BYTES - 1 && src[i] != 0xFFu) {
            dst[i] = src[i];
            ++i;
        }
    }
    dst[i] = 0xFFu;
    while (++i < PE_CARRY_NAME_BYTES) dst[i] = 0xFFu;
}

static int glyph_name_empty(const uint8_t *s) {
    int i;
    if (!s || s[0] == 0xFFu) return 1;
    for (i = 0; i < PE_CARRY_NAME_BYTES - 1 && s[i] != 0xFFu; ++i) {
        if (s[i] != 0x0Fu) return 0; /* 0x0F = native space glyph */
    }
    return 1;
}

static int glyph_name_equal(const uint8_t *a, const uint8_t *b) {
    int i;
    if (!a || !b) return a == b;
    for (i = 0; i < PE_CARRY_NAME_BYTES; ++i) {
        if (a[i] != b[i]) return 0;
        if (a[i] == 0xFFu) return 1;
    }
    return 1;
}

/* ---- Per-slot metadata helpers ---- */
static int find_name_index(int eq_slot) {
    int i;
    if (s_meta.magic != PE_CARRY_MAGIC) return -1;
    for (i = 0; i < PE_CARRY_NAME_CAP; ++i) {
        if (s_meta.names[i].slot == (uint8_t)eq_slot) return i;
    }
    return -1;
}

static void clear_slot_name(int eq_slot) {
    int idx = find_name_index(eq_slot);
    if (idx >= 0) {
        s_meta.names[idx].slot = 0xFFu;
        s_meta.names[idx].item_id = 0;
        s_meta.names[idx].text[0] = 0xFFu;
        if (s_meta.name_count > 0) --s_meta.name_count;
    }
    if (eq_slot >= 0 && eq_slot < PE_CARRY_SLOTS) {
        s_meta.slot_flags[eq_slot] &= (uint8_t)~PE_CARRY_FLAG_CUSTOM_NAME;
    }
}

static int set_slot_name(int eq_slot, uint8_t item_id, const uint8_t *text) {
    int idx;
    ensure_meta_header();
    idx = find_name_index(eq_slot);
    if (idx < 0) {
        int i;
        for (i = 0; i < PE_CARRY_NAME_CAP; ++i) {
            if (s_meta.names[i].slot == 0xFFu) { idx = i; break; }
        }
        if (idx < 0) return 0;
        ++s_meta.name_count;
    }
    s_meta.names[idx].slot = (uint8_t)eq_slot;
    s_meta.names[idx].item_id = item_id;
    copy_glyph_name(s_meta.names[idx].text, text);
    s_meta.slot_item_id[eq_slot] = item_id;
    s_meta.slot_flags[eq_slot] |= PE_CARRY_FLAG_CUSTOM_NAME;
    return 1;
}

static int slot_meta_valid(int eq_slot) {
    if (!pe_carry_is_equipment_slot(eq_slot)) return 0;
    if (s_meta.magic != PE_CARRY_MAGIC) return 0;
    return s_meta.slot_item_id[eq_slot] == g_InventoryRuntime.equipment[eq_slot].itemId;
}

const uint8_t *pe_carry_get_name(int eq_slot) {
    int idx;
    if (!slot_meta_valid(eq_slot)) return NULL;
    if (!(s_meta.slot_flags[eq_slot] & PE_CARRY_FLAG_CUSTOM_NAME)) return NULL;
    idx = find_name_index(eq_slot);
    if (idx < 0) return NULL;
    if (s_meta.names[idx].item_id != g_InventoryRuntime.equipment[eq_slot].itemId) return NULL;
    if (glyph_name_empty(s_meta.names[idx].text)) return NULL;
    return s_meta.names[idx].text;
}

int pe_carry_is_registered(int eq_slot) {
    if (!slot_meta_valid(eq_slot)) return 0;
    return (s_meta.slot_flags[eq_slot] & PE_CARRY_FLAG_REGISTERED) != 0;
}

int pe_carry_is_free_endgame(int eq_slot) {
    if (!pe_carry_is_equipment_slot(eq_slot)) return 0;
    return (g_InventoryRuntime.equipment[eq_slot].flags & PE_CARRY_NATIVE_TAG_BIT) != 0;
}

/* ---- Junk payment (wallet when enabled, else physical bag + Wayne storage) ---- */
static const PeStacksApi *stacks_api(void) {
    return (const PeStacksApi *)pe_service_get("stacks", 1);
}

static uint32_t count_physical_junk_in(const s16 *list, int count, int stacks_list_id) {
    const PeStacksApi *st = stacks_api();
    uint32_t total = 0;
    int i;
    if (st) return (uint32_t)st->total(stacks_list_id, ITEM_JUNK);
    for (i = 0; i < count; ++i) {
        if (list[i] == ITEM_JUNK) ++total;
    }
    return total;
}

static uint32_t consume_physical_junk_in(s16 *list, int count, int stacks_list_id, uint32_t need) {
    const PeStacksApi *st = stacks_api();
    int i;
    for (i = 0; i < count && need > 0; ++i) {
        if (list[i] != ITEM_JUNK) continue;
        if (st) {
            while (need > 0 && list[i] == ITEM_JUNK) {
                if (!st->take(stacks_list_id, i)) break;
                --need;
            }
        } else {
            list[i] = 0;
            --need;
        }
    }
    return need;
}

uint32_t pe_carry_available_junk(void) {
    if (pe_shopw_enabled()) return pe_shopw_junk();
    return count_physical_junk_in(g_AyaSaveState.inventory_items, bag_limit(), 0) +
           count_physical_junk_in(g_InventoryRuntime.storage, PE_CARRY_STORAGE_SLOTS, 1);
}

int pe_carry_spend_junk(uint32_t cost) {
    uint32_t rem;
    if (cost == 0) return 1;
    if (pe_shopw_enabled()) return pe_shopw_spend_junk(cost);
    if (pe_carry_available_junk() < cost) return 0;
    rem = consume_physical_junk_in(g_AyaSaveState.inventory_items, bag_limit(), 0, cost);
    if (rem > 0) {
        rem = consume_physical_junk_in(g_InventoryRuntime.storage, PE_CARRY_STORAGE_SLOTS, 1, rem);
    }
    return rem == 0;
}

/* ---- Archive storage helpers ---- */
int pe_carry_archive_count(void) {
    return (int)s_arch0.count + (int)s_arch1.count;
}

static PeCarryArchiveEntry *archive_entry_mut(int idx) {
    if (idx < 0) return NULL;
    if (idx < (int)s_arch0.count) return &s_arch0.entries[idx];
    idx -= (int)s_arch0.count;
    if (idx < (int)s_arch1.count) return &s_arch1.entries[idx];
    return NULL;
}

const PeCarryArchiveEntry *pe_carry_archive_entry(int idx) {
    return archive_entry_mut(idx);
}

static int archive_append(const PeCarryArchiveEntry *entry) {
    int total = pe_carry_archive_count();
    if (total >= PE_CARRY_ARCHIVE_CAP) return 0;
    enable_arch_sections(total + 1);
    if (s_arch0.count < PE_CARRY_ARCHIVE_HALF) {
        s_arch0.entries[s_arch0.count++] = *entry;
    } else if (s_arch1.count < PE_CARRY_ARCHIVE_HALF) {
        s_arch1.entries[s_arch1.count++] = *entry;
    } else {
        return 0;
    }
    return 1;
}

static void archive_remove_at(int idx) {
    int total = pe_carry_archive_count();
    int i;
    if (idx < 0 || idx >= total) return;
    for (i = idx; i < total - 1; ++i) {
        *archive_entry_mut(i) = *archive_entry_mut(i + 1);
    }
    if (s_arch1.count > 0) {
        --s_arch1.count;
        memset(&s_arch1.entries[s_arch1.count], 0, sizeof s_arch1.entries[0]);
    } else if (s_arch0.count > 0) {
        --s_arch0.count;
        memset(&s_arch0.entries[s_arch0.count], 0, sizeof s_arch0.entries[0]);
    }
}

/* ---- Owned equipment enumeration (bag + Wayne's storage + specialStorage) ---- */
static void find_free_pair_slots(int *weapon_slot, int *armor_slot) {
    int i;
    *weapon_slot = -1;
    *armor_slot = -1;
    for (i = 0; i < PE_CARRY_SLOTS; ++i) {
        const ItemDataRecord *p = &g_InventoryRuntime.equipment[i];
        if (!p->iconId || !(p->flags & PE_CARRY_NATIVE_TAG_BIT)) continue;
        if (p->kind == PE_CARRY_ARMOR_KIND) {
            if (*armor_slot < 0) *armor_slot = i;
        } else {
            if (*weapon_slot < 0) *weapon_slot = i;
        }
    }
}

int pe_carry_list_owned(PeCarryOwnedItem *out, int max_out) {
    uint8_t seen[PE_CARRY_SLOTS];
    int count = 0;
    int i, lim = bag_limit();
    memset(seen, 0, sizeof seen);

    /* 1. Aya's bag */
    for (i = 0; i < lim && count < max_out; ++i) {
        int val = g_AyaSaveState.inventory_items[i];
        int eq = val - 256;
        if (eq < 0 || eq >= PE_CARRY_SLOTS || seen[eq] || !pe_carry_is_equipment_slot(eq)) continue;
        seen[eq] = 1;
        out[count].eq_slot = eq;
        out[count].location = PE_CARRY_LOC_BAG;
        out[count].list_slot = i;
        out[count].is_free_pair = pe_carry_is_free_endgame(eq);
        out[count].is_registered = pe_carry_is_registered(eq);
        out[count].is_chrysler = pe_carry_is_chrysler_collectible(g_InventoryRuntime.equipment[eq].itemId);
        out[count].has_name = pe_carry_get_name(eq) != NULL;
        ++count;
    }

    /* 2. Wayne's storage */
    for (i = 0; i < PE_CARRY_STORAGE_SLOTS && count < max_out; ++i) {
        int val = g_InventoryRuntime.storage[i];
        int eq = val - 256;
        if (eq < 0 || eq >= PE_CARRY_SLOTS || seen[eq] || !pe_carry_is_equipment_slot(eq)) continue;
        seen[eq] = 1;
        out[count].eq_slot = eq;
        out[count].location = PE_CARRY_LOC_STORAGE;
        out[count].list_slot = i;
        out[count].is_free_pair = pe_carry_is_free_endgame(eq);
        out[count].is_registered = pe_carry_is_registered(eq);
        out[count].is_chrysler = pe_carry_is_chrysler_collectible(g_InventoryRuntime.equipment[eq].itemId);
        out[count].has_name = pe_carry_get_name(eq) != NULL;
        ++count;
    }

    /* 3. Special storage / equipped references not in bag/storage */
    for (i = 0; i < PE_CARRY_SPECIAL_SLOTS && count < max_out; ++i) {
        int val = g_InventoryRuntime.specialStorage[i];
        int eq = val - 256;
        if (eq < 0 || eq >= PE_CARRY_SLOTS || seen[eq] || !pe_carry_is_equipment_slot(eq)) continue;
        seen[eq] = 1;
        out[count].eq_slot = eq;
        out[count].location = PE_CARRY_LOC_EQUIPPED;
        out[count].list_slot = i;
        out[count].is_free_pair = pe_carry_is_free_endgame(eq);
        out[count].is_registered = pe_carry_is_registered(eq);
        out[count].is_chrysler = pe_carry_is_chrysler_collectible(g_InventoryRuntime.equipment[eq].itemId);
        out[count].has_name = pe_carry_get_name(eq) != NULL;
        ++count;
    }
    return count;
}

int pe_carry_projected_archive_count(void) {
    PeCarryOwnedItem owned[PE_CARRY_SLOTS];
    int n = pe_carry_list_owned(owned, PE_CARRY_SLOTS);
    int fw = -1, fa = -1;
    int total = pe_carry_archive_count();
    int i;
    find_free_pair_slots(&fw, &fa);
    for (i = 0; i < n; ++i) {
        if (owned[i].eq_slot == fw || owned[i].eq_slot == fa) continue;
        if (owned[i].is_registered || owned[i].is_chrysler) ++total;
    }
    return total;
}

/* ---- Rename & EX Registration ---- */
int pe_carry_rename_slot(int eq_slot, const uint8_t *new_name, int free_rename,
                         uint32_t *charged_out, char *msg, size_t msg_size) {
    const ItemDataRecord *rec;
    const uint8_t *cur;
    uint32_t cost;

    if (charged_out) *charged_out = 0;
    if (!pe_carry_is_equipment_slot(eq_slot)) {
        if (msg && msg_size) snprintf(msg, msg_size, "Item not found");
        return 0;
    }
    rec = &g_InventoryRuntime.equipment[eq_slot];
    cur = pe_carry_get_name(eq_slot);

    /* Blank / empty submission: reset to default name for free */
    if (glyph_name_empty(new_name)) {
        if (!cur) {
            if (msg && msg_size) snprintf(msg, msg_size, "Already using default name");
            return 1;
        }
        enable_meta_section();
        clear_slot_name(eq_slot);
        if (msg && msg_size) snprintf(msg, msg_size, "Name reset to default (free)");
        return 1;
    }

    /* Unchanged name: free no-op */
    if (cur && glyph_name_equal(cur, new_name)) {
        if (msg && msg_size) snprintf(msg, msg_size, "Name unchanged (0 Junk)");
        return 1;
    }

    /* Check name table capacity before charging */
    if (find_name_index(eq_slot) < 0 && s_meta.name_count >= PE_CARRY_NAME_CAP) {
        if (msg && msg_size) snprintf(msg, msg_size, "Nickname limit reached (%d)", PE_CARRY_NAME_CAP);
        return 0;
    }

    cost = free_rename ? 0u : PE_CARRY_RENAME_COST;
    if (cost > 0 && !pe_carry_spend_junk(cost)) {
        if (msg && msg_size) snprintf(msg, msg_size, "Need %u Junk to rename", cost);
        return 0;
    }

    enable_meta_section();
    if (!set_slot_name(eq_slot, rec->itemId, new_name)) {
        if (msg && msg_size) snprintf(msg, msg_size, "Nickname table full");
        return 0;
    }
    if (charged_out) *charged_out = cost;
    if (msg && msg_size) {
        if (cost > 0) snprintf(msg, msg_size, "Renamed for %u Junk", cost);
        else snprintf(msg, msg_size, "Renamed (free)");
    }
    return 1;
}

int pe_carry_register_slot(int eq_slot, uint32_t *charged_out, char *msg, size_t msg_size) {
    const ItemDataRecord *rec;

    if (charged_out) *charged_out = 0;
    if (!pe_carry_is_equipment_slot(eq_slot)) {
        if (msg && msg_size) snprintf(msg, msg_size, "Item not found");
        return 0;
    }
    rec = &g_InventoryRuntime.equipment[eq_slot];

    /* Already registered: idempotent, 0 Junk */
    if (pe_carry_is_registered(eq_slot)) {
        if (msg && msg_size) snprintf(msg, msg_size, "Already registered for EX (0 Junk)");
        return 1;
    }

    /* Chrysler one-time collectible: automatically protected for free */
    if (pe_carry_is_chrysler_collectible(rec->itemId)) {
        if (msg && msg_size) snprintf(msg, msg_size, "Chrysler gear is already protected free");
        return 1;
    }

    /* Refuse new paid registration only if archive capacity (64) is full */
    if (pe_carry_projected_archive_count() >= PE_CARRY_ARCHIVE_CAP) {
        if (msg && msg_size) snprintf(msg, msg_size, "Wayne Archive full (%d/%d)", PE_CARRY_ARCHIVE_CAP, PE_CARRY_ARCHIVE_CAP);
        return 0;
    }

    if (!pe_carry_spend_junk(PE_CARRY_REGISTER_COST)) {
        if (msg && msg_size) snprintf(msg, msg_size, "Need %u Junk to register", PE_CARRY_REGISTER_COST);
        return 0;
    }

    enable_meta_section();
    s_meta.slot_item_id[eq_slot] = rec->itemId;
    s_meta.slot_flags[eq_slot] |= PE_CARRY_FLAG_REGISTERED;
    if (charged_out) *charged_out = PE_CARRY_REGISTER_COST;
    if (msg && msg_size) snprintf(msg, msg_size, "Registered for EX (%u Junk)", PE_CARRY_REGISTER_COST);
    return 1;
}

/* ---- Destructive slot removal cleanup ---- */
void pe_carry_on_slot_removed(int eq_slot) {
    if (eq_slot < 0 || eq_slot >= PE_CARRY_SLOTS) return;
    if (s_meta.magic != PE_CARRY_MAGIC) return;
    clear_slot_name(eq_slot);
    s_meta.slot_flags[eq_slot] = 0;
    s_meta.slot_item_id[eq_slot] = 0;
}

/* ---- EX Transition (pre-1117 snapshot & post-Inv_InitNewGameInventory commit) ---- */
static void snapshot_free_slot(PeCarryFreePairSnap *dst, int eq_slot) {
    memset(dst, 0, sizeof *dst);
    dst->name[0] = 0xFFu;
    if (eq_slot < 0 || !pe_carry_is_equipment_slot(eq_slot)) return;
    dst->active = 1;
    dst->eq_slot = eq_slot;
    dst->item_id = g_InventoryRuntime.equipment[eq_slot].itemId;
    dst->flags = slot_meta_valid(eq_slot) ? s_meta.slot_flags[eq_slot] : 0;
    copy_glyph_name(dst->name, pe_carry_get_name(eq_slot));
}

int pe_carry_on_pre_ex(void) {
    PeCarryOwnedItem owned[PE_CARRY_SLOTS];
    int n = pe_carry_list_owned(owned, PE_CARRY_SLOTS);
    int fw = -1, fa = -1;
    int i;

    s_ex_pending_active = 0;
    s_ex_staged_count = 0;
    if (pe_carry_projected_archive_count() > PE_CARRY_ARCHIVE_CAP) return 0;
    find_free_pair_slots(&fw, &fa);
    snapshot_free_slot(&s_ex_free_weapon, fw);
    snapshot_free_slot(&s_ex_free_armor, fa);

    s_ex_staged_count = 0;
    for (i = 0; i < n && s_ex_staged_count < PE_CARRY_ARCHIVE_CAP; ++i) {
        int eq = owned[i].eq_slot;
        PeCarryArchiveEntry *dst;
        if (eq == fw || eq == fa) continue; /* Day 1 free pair stays in bag; never duplicated */
        if (!owned[i].is_registered && !owned[i].is_chrysler) continue;

        dst = &s_ex_staged[s_ex_staged_count++];
        memset(dst, 0, sizeof *dst);
        dst->record = g_InventoryRuntime.equipment[eq]; /* verbatim copy, keeps dormant mod bytes */
        dst->record.flags &= (uint8_t)~PE_CARRY_NATIVE_TAG_BIT;
        copy_glyph_name(dst->name, pe_carry_get_name(eq));
        dst->flags = 0;
        if (owned[i].is_registered) dst->flags |= PE_CARRY_FLAG_REGISTERED;
        if (owned[i].is_chrysler)   dst->flags |= PE_CARRY_FLAG_CHRYSLER;
        if (!glyph_name_empty(dst->name)) dst->flags |= PE_CARRY_FLAG_CUSTOM_NAME;
    }

    s_ex_pending_active = 1;
    pe_log("carryover", "pre-EX snapshot: %d item(s) staged for Wayne Archive (existing %d)",
           s_ex_staged_count, pe_carry_archive_count());
    return 1;
}

static void restore_free_slot_meta(const PeCarryFreePairSnap *snap) {
    if (!snap->active) return;
    if (!pe_carry_is_equipment_slot(snap->eq_slot)) return;
    if (g_InventoryRuntime.equipment[snap->eq_slot].itemId != snap->item_id) return;
    if (!snap->flags && glyph_name_empty(snap->name)) return;
    enable_meta_section();
    s_meta.slot_item_id[snap->eq_slot] = snap->item_id;
    s_meta.slot_flags[snap->eq_slot] = (uint8_t)(snap->flags & PE_CARRY_FLAG_REGISTERED);
    if (!glyph_name_empty(snap->name)) {
        set_slot_name(snap->eq_slot, snap->item_id, snap->name);
    }
}

void pe_carry_on_post_ex(void) {
    int i, archived = 0;
    if (!s_ex_pending_active) return;
    s_ex_pending_active = 0;

    /* Reset live per-slot metadata while preserving existing unclaimed Archive entries */
    ensure_meta_header();
    memset(s_meta.slot_flags, 0, sizeof s_meta.slot_flags);
    memset(s_meta.slot_item_id, 0, sizeof s_meta.slot_item_id);
    s_meta.name_count = 0;
    for (i = 0; i < PE_CARRY_NAME_CAP; ++i) {
        s_meta.names[i].slot = 0xFFu;
        s_meta.names[i].item_id = 0;
        s_meta.names[i].text[0] = 0xFFu;
    }

    /* Re-attach nicknames & registration flags to Day 1 free weapon/armor pair */
    restore_free_slot_meta(&s_ex_free_weapon);
    restore_free_slot_meta(&s_ex_free_armor);

    /* Commit staged registered & Chrysler items into Wayne's 64-slot Archive */
    for (i = 0; i < s_ex_staged_count; ++i) {
        if (archive_append(&s_ex_staged[i])) ++archived;
    }
    s_ex_staged_count = 0;
    pe_log("carryover", "post-EX commit: %d item(s) added, archive now %d/%d",
           archived, pe_carry_archive_count(), PE_CARRY_ARCHIVE_CAP);
}

/* ---- Day 2 Archive Reclaim ---- */
int pe_carry_archive_reclaim(int idx, char *msg, size_t msg_size) {
    const PeCarryArchiveEntry *entry = pe_carry_archive_entry(idx);
    int eq_slot = -1, list_slot = -1, to_bag = 0;
    int i, lim = bag_limit();

    if (!entry) {
        if (msg && msg_size) snprintf(msg, msg_size, "Archive entry not found");
        return 0;
    }
    if (!pe_carry_storage_open()) {
        if (msg && msg_size) snprintf(msg, msg_size, "Available on Day 2 when Wayne opens storage");
        return 0;
    }

    /* Find free equipment record slot */
    for (i = 0; i < PE_CARRY_SLOTS; ++i) {
        if (g_InventoryRuntime.equipment[i].iconId == 0) { eq_slot = i; break; }
    }
    if (eq_slot < 0) {
        if (msg && msg_size) snprintf(msg, msg_size, "Equipment table full (128/128)");
        return 0;
    }

    /* Prefer Aya's bag, fall back to Wayne's storage */
    for (i = 0; i < lim; ++i) {
        if (g_AyaSaveState.inventory_items[i] == 0) { list_slot = i; to_bag = 1; break; }
    }
    if (list_slot < 0) {
        for (i = 0; i < PE_CARRY_STORAGE_SLOTS; ++i) {
            if (g_InventoryRuntime.storage[i] == 0) { list_slot = i; to_bag = 0; break; }
        }
    }
    if (list_slot < 0) {
        if (msg && msg_size) snprintf(msg, msg_size, "Bag and Wayne storage are full");
        return 0;
    }

    /* Copy record verbatim (preserving dormant mod effects) and clear native bit 0x10 */
    g_InventoryRuntime.equipment[eq_slot] = entry->record;
    g_InventoryRuntime.equipment[eq_slot].flags &= (uint8_t)~PE_CARRY_NATIVE_TAG_BIT;
    if (to_bag) g_AyaSaveState.inventory_items[list_slot] = (s16)(256 + eq_slot);
    else        g_InventoryRuntime.storage[list_slot] = (s16)(256 + eq_slot);

    /* Restore custom nickname & registration flag */
    enable_meta_section();
    s_meta.slot_item_id[eq_slot] = entry->record.itemId;
    s_meta.slot_flags[eq_slot] = (uint8_t)(entry->flags & PE_CARRY_FLAG_REGISTERED);
    if (!glyph_name_empty(entry->name)) {
        set_slot_name(eq_slot, entry->record.itemId, entry->name);
    }

    archive_remove_at(idx);
    if (msg && msg_size) {
        snprintf(msg, msg_size, "Reclaimed to %s (free)", to_bag ? "bag" : "Wayne storage");
    }
    return 1;
}

void pe_carry_reset_state(void) {
    int i;
    memset(&s_meta, 0, sizeof s_meta);
    memset(&s_arch0, 0, sizeof s_arch0);
    memset(&s_arch1, 0, sizeof s_arch1);
    s_meta.magic = PE_CARRY_MAGIC;
    s_meta.version = PE_CARRY_VERSION;
    for (i = 0; i < PE_CARRY_NAME_CAP; ++i) {
        s_meta.names[i].slot = 0xFFu;
        s_meta.names[i].text[0] = 0xFFu;
    }
    s_ex_pending_active = 0;
    s_ex_staged_count = 0;
    s_editor_preview_buf = NULL;
}

/* ---- Engine Hook Handlers ---- */
static int hook_equip_row(void *ctx, void *user) {
    PeHookEquipRow *row = (PeHookEquipRow *)ctx;
    int eq_slot;
    const uint8_t *custom;
    (void)user;
    if (!row || !row->entry || !row->text) return 0;
    if (s_editor_preview_buf && *row->text == s_editor_preview_buf) return 0;
    if (row->entry < g_InventoryRuntime.equipment ||
        row->entry >= g_InventoryRuntime.equipment + PE_CARRY_SLOTS) {
        return 0;
    }
    eq_slot = (int)(row->entry - g_InventoryRuntime.equipment);
    custom = pe_carry_get_name(eq_slot);
    if (custom) {
        *row->text = (unsigned char *)custom;
    }
    return 0;
}

static int hook_inv_command(void *ctx, void *user) {
    PeHookInvCommand *cmd = (PeHookInvCommand *)ctx;
    (void)user;
    if (cmd && cmd->command == PE_CARRY_INV_CMD_NEWEX) {
        if (!pe_carry_on_pre_ex()) {
            pe_toast("Wayne Archive full: reclaim gear before starting EX");
            cmd->result = 0;
            return 1;
        }
    }
    return 0;
}

static int hook_ex_post_reset(void *ctx, void *user) {
    (void)ctx;
    (void)user;
    pe_carry_on_post_ex();
    return 0;
}

static int hook_item_remove(void *ctx, void *user) {
    PeHookItemRemove *rm = (PeHookItemRemove *)ctx;
    int val, eq_slot;
    (void)user;
    if (!rm || !g_InvItemPtr || rm->index < 0) return 0;
    val = g_InvItemPtr[rm->index];
    eq_slot = val - 256;
    if (eq_slot >= 0 && eq_slot < PE_CARRY_SLOTS) {
        pe_carry_on_slot_removed(eq_slot);
    }
    return 0;
}

static int hook_new_game(void *ctx, void *user) {
    (void)ctx;
    (void)user;
    /* Note: PE_HOOK_NEW_GAME fires on Title New Game / Tutorial, NOT on EX 1117 */
    if (!s_ex_pending_active) {
        pe_carry_reset_state();
    }
    return 0;
}

void pe_ex_carryover_register(const char *mod_id) {
    pe_carry_reset_state();
    if (pe_extension_register(&s_sec_meta) >= 0 &&
        pe_extension_register(&s_sec_arch0) >= 0 &&
        pe_extension_register(&s_sec_arch1) >= 0) {
        s_sections_registered = 1;
    }
    pe_hook_add(PE_HOOK_EQUIP_ROW,     hook_equip_row,     NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_INV_COMMAND,   hook_inv_command,   NULL, PE_PRIORITY_EARLY,  mod_id);
    pe_hook_add(PE_HOOK_EX_POST_RESET, hook_ex_post_reset, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_ITEM_REMOVE,   hook_item_remove,   NULL, PE_PRIORITY_LATE,   mod_id);
    pe_hook_add(PE_HOOK_NEW_GAME,      hook_new_game,      NULL, PE_PRIORITY_NORMAL, mod_id);
}
