#ifndef PE_EX_CARRYOVER_H
#define PE_EX_CARRYOVER_H

/* Wayne Equipment Naming (issue #240) and EX Carryover + Day 2 Archive (issue #242).
 *
 * - Rename any owned weapon or armor for 8 Junk; cancel, unchanged, or blank (reset to default)
 *   are free. Uses per-instance nicknames in .pe-ext/ without touching native bit 0x10.
 * - Register any owned weapon or armor for EX Mode for 150 Junk once (includes an optional free
 *   rename at registration). Wayne's free endgame weapon + armor pair (Day 1 bag) is unchanged.
 * - Verified Chrysler Building one-time weapons and armor are automatically preserved for free
 *   in Wayne's 64-slot Day 2 Archive (matched by base item ID, no pickup-origin gating).
 * - Equipment records are copied verbatim across EX transitions (dormant mod effects stay intact).
 * - Payment uses the Junk wallet when pe_economy is active, else physical Junk from Aya's bag and
 *   Wayne's storage seamlessly, without touching Wayne's Junk donation counter. */

#include <stddef.h>
#include <stdint.h>
#include "pe1/inventory.h"

#define PE_CARRY_RENAME_COST    8u
#define PE_CARRY_REGISTER_COST  150u
#define PE_CARRY_SLOTS          128
#define PE_CARRY_NAME_CAP       64
#define PE_CARRY_NAME_BYTES     16   /* up to 15 native glyph bytes + 0xFF terminator */
#define PE_CARRY_ARCHIVE_HALF   32
#define PE_CARRY_ARCHIVE_CAP    (PE_CARRY_ARCHIVE_HALF * 2)   /* 64 slots */

#define PE_CARRY_FLAG_REGISTERED  0x01u
#define PE_CARRY_FLAG_CHRYSLER    0x02u
#define PE_CARRY_FLAG_CUSTOM_NAME 0x04u

typedef struct PeCarryNameEntry {
    uint8_t slot;                      /* 0..127 equipment slot index, 0xFF = unused */
    uint8_t item_id;                   /* base itemId sanity guard */
    uint8_t text[PE_CARRY_NAME_BYTES]; /* native 0xFF-terminated glyph bytes */
} PeCarryNameEntry;

typedef struct PeCarryArchiveEntry {
    ItemDataRecord record;             /* verbatim 36-byte equipment record */
    uint8_t name[PE_CARRY_NAME_BYTES]; /* custom nickname (name[0] == 0xFF if none) */
    uint8_t flags;                     /* PE_CARRY_FLAG_* */
    uint8_t pad[3];
} PeCarryArchiveEntry;

/* Location of an owned equipment slot in the live game. */
enum { PE_CARRY_LOC_NONE = 0, PE_CARRY_LOC_BAG = 1, PE_CARRY_LOC_STORAGE = 2, PE_CARRY_LOC_EQUIPPED = 3 };

typedef struct PeCarryOwnedItem {
    int eq_slot;       /* 0..127 index into g_InventoryRuntime.equipment */
    int location;      /* PE_CARRY_LOC_* */
    int list_slot;     /* slot index in bag or storage, or -1 */
    int is_free_pair;  /* nonzero if tagged with native bit 0x10 */
    int is_registered; /* nonzero if paid-registered for EX */
    int is_chrysler;   /* nonzero if Chrysler one-time collectible */
    int has_name;      /* nonzero if custom nickname is set */
} PeCarryOwnedItem;

/* ---- Core testable API ---- */
int pe_carry_is_chrysler_collectible(uint8_t item_id);
int pe_carry_is_equipment_slot(int eq_slot);
int pe_carry_storage_open(void);
void pe_carry_set_storage_open_override(int state); /* -1 = use game day, 0/1 = force (tests) */

uint32_t pe_carry_available_junk(void);
int pe_carry_spend_junk(uint32_t cost);

const uint8_t *pe_carry_get_name(int eq_slot);
int pe_carry_is_registered(int eq_slot);
int pe_carry_is_free_endgame(int eq_slot);
int pe_carry_list_owned(PeCarryOwnedItem *out, int max_out);

/* Rename equipment slot `eq_slot`.
 * - `new_name == NULL` or `new_name[0] == 0xFF`: free reset to default name.
 * - Identical to current displayed name: free no-op (returns 1, *charged_out = 0).
 * - Changed name: charges `free_rename ? 0 : PE_CARRY_RENAME_COST` Junk.
 * Returns 1 on success, 0 on refusal (msg explains why). */
int pe_carry_rename_slot(int eq_slot, const uint8_t *new_name, int free_rename,
                         uint32_t *charged_out, char *msg, size_t msg_size);

/* Register equipment slot `eq_slot` for EX Mode (150 Junk once).
 * - Already registered: idempotent success, 0 Junk.
 * - Chrysler collectible: already protected for free, 0 Junk.
 * - Archive capacity full (64/64): refuses new paid registration, never blocks EX Mode.
 * Returns 1 on success, 0 on refusal. */
int pe_carry_register_slot(int eq_slot, uint32_t *charged_out, char *msg, size_t msg_size);

/* Clear per-slot metadata on destructive removal (Discard / Tool / Dismantle). */
void pe_carry_on_slot_removed(int eq_slot);

/* EX transition hooks (called on INV_CMD_START_NEW_GAME and PE_HOOK_EX_POST_RESET). */
void pe_carry_on_pre_ex(void);
void pe_carry_on_post_ex(void);

/* Day 2 Wayne Archive queries and reclaim. */
int pe_carry_archive_count(void);
int pe_carry_projected_archive_count(void);
const PeCarryArchiveEntry *pe_carry_archive_entry(int idx);
int pe_carry_archive_reclaim(int idx, char *msg, size_t msg_size);

/* Editor preview guard: while staged rename is active, pass its buffer so PE_HOOK_EQUIP_ROW
 * does not overwrite the live text being typed. */
void pe_carry_set_editor_preview_buf(const uint8_t *buf);

/* Reset all live + archive state (New Game / unit tests). */
void pe_carry_reset_state(void);

/* Mod registration entry points (called from pe_shops_mod.c). */
void pe_ex_carryover_register(const char *mod_id);
void pe_ex_carryover_ui_register(const char *mod_id);

#endif
