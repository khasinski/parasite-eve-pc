#ifndef PE_RE_RULES_H
#define PE_RE_RULES_H
/* Room rules from the imported records, before a script interpreter: locked doors and their keys,
 * item pickups, and the messages that zones show. Game-neutral where the stored records are; the
 * RE2/RE3 meanings are noted where they come from the data. PE-free, so it runs in tests.
 *
 * Doors (DOOR): lock_type is the item number of the key a door needs, or 254 (this side unlocks it:
 * the bolt is here) / 255 (locked from the other side); lock_id is the lock's flag, shared by both
 * sides (RE2 209->202 is 254 and 202->209 is 255, both lock 131), so opening one opens the pair.
 * Pickups (PICK): item number, count, and a flag the source game sets once taken; flags repeat
 * across rooms, so a pickup is remembered by room and flag.
 * Messages: trigger zones of kind 4 checked with the action button (sat bit 0x10); their first
 * data word is the message's index in the room's TEXT section. */
#include <stddef.h>
#include <stdint.h>

#include "pe_imp_logic.h"
#include "pe_re_scd.h"

#define PE_RE_LOCKS 256
#define PE_RE_TAKEN_MAX 1024
#define PE_RE_POCKET_MAX 64
#define PE_RE_POCKET_SLOTS 8                       /* what the player carries */
#define PE_RE_BOX_MAX 64                           /* the item box, shared by every box */
#define PE_RE_SCE_MESSAGE 4
#define PE_RE_SAT_CHECK 0x10u
#define PE_RE_LOCK_BOLT 254
#define PE_RE_LOCK_OTHER_SIDE 255

typedef struct { uint16_t item, count; } PeReHeld;

#define PE_RE_OWNED_WEAPONS 24
/* IDs belong to the imported game's item table. Native inventory slots are
 * transient and are deliberately never stored with imported progression. */
typedef struct {
    uint16_t item;
    uint16_t loaded;
    uint16_t ammo_item;
    uint8_t stored;      /* 0 = carried/mounted on host, 1 = stored in Item Box (Phase D, save v6) */
} PeReOwnedWeapon;

/* What the player has done in the imported game so far. */
typedef struct PeReProgress {
    uint8_t unlocked[PE_RE_LOCKS / 8];
    uint32_t taken[PE_RE_TAKEN_MAX];                /* stage << 24 | room << 16 | pickup flag */
    int ntaken;
    PeReHeld pocket[PE_RE_POCKET_MAX];             /* items picked up, by item number */
    int held;
    PeReFlags flags;                               /* the game's flags, as its scripts set them */
    PeReHeld box[PE_RE_BOX_MAX];                   /* in the item boxes */
    int boxed;
    PeReOwnedWeapon weapons[PE_RE_OWNED_WEAPONS];
    uint16_t equipped_weapon;                    /* source item ID, 0 for native equipment */
    uint16_t save_count;                           /* RE2 SaveData.Save_cnt: card saves made (MEM_CARD.C) */
    uint8_t save_area;                             /* RE2 SaveData.Save_area: the last typewriter's (Sce_Save) */
    uint8_t item_group;                            /* the taken-item flags for this room's stage (not saved:
                                                    * set on each room's load; 0 reads as Item_flg) */
    /* How many pocket slots an item takes: 1 or 2, 0 for none (a file). Not saved: the session sets it from
     * its game's item rules (PeReItemRules.slot_width); NULL: every item takes one. */
    int (*slot_width)(uint16_t item);
    /* How many pocket slots the player has now (PeReItemRules.pocket_slots: RE2's 8, 10 with the Side Pack),
     * asked with `player`, the session's player. Not saved, set with slot_width; NULL: PE_RE_POCKET_SLOTS. */
    int (*pocket_slots)(const struct PeReProgress *p, unsigned player);
    uint32_t player;
} PeReProgress;

int pe_re_has(const PeReProgress *p, uint16_t item);
/* Whether the player carries it, as RE2's scripts ask (STATUS.C Search_item_id through Keep_Item_ck):
 * a pocket slot with that item, whatever its count, or an RE gun the host holds for them. */
int pe_re_carries(const PeReProgress *p, uint16_t item);
/* Pocket slots in use, a two-slot weapon counting two. */
int pe_re_slots_used(const PeReProgress *p);
/* Pocket slots the player has: the game's pocket_slots (1..PE_RE_POCKET_MAX), else PE_RE_POCKET_SLOTS.
 * Every way into the pocket (pickups, script grants, the box, the menu) counts against this one number. */
int pe_re_pocket_capacity(const PeReProgress *p);
/* Stored guest weapons and total Item Box occupancy (ordinary boxed items + stored weapons). */
int pe_re_weapons_stored_count(const PeReProgress *p);
int pe_re_box_total_used(const PeReProgress *p);
/* 0, or -1 when the pocket is full: a new item needs one of pe_re_pocket_capacity's slots; one held
 * already stacks when either comes in a count (ammo); single items (keys, jewels) take a slot each. */
int pe_re_give(PeReProgress *p, uint16_t item, uint16_t count);
/* A script's Sce_Item_get (STATUS.C Set_item): always a slot of its own, never joining one held, with
 * the count as given (a byte); a two-slot weapon goes first, the rest moving down. 0, or -1 when the
 * pocket has no room for it. */
int pe_re_get(PeReProgress *p, uint16_t item, uint16_t count);
/* Out of the pocket: `count` of it, or all when 0 (Sce_Item_lost / Sce_Item_lost2). 0, or -1 if not held. */
int pe_re_lose(PeReProgress *p, uint16_t item, uint16_t count);

/* Ammo in the pocket into the combat reserves: every stack `credit` takes whole (it returns 1, as a
 * room pickup's host credit does) leaves the pocket. Others stay. How many stacks moved. */
int pe_re_move_ammo(PeReProgress *p, const char *game, int (*credit)(const char *, uint16_t, unsigned));
/* The item box: pocket slot `i` into it, or box slot `i` back into the pocket. 0, or -1 (no such
 * slot, the box or the pocket full). */
int pe_re_box_put(PeReProgress *p, int i);
int pe_re_box_take(PeReProgress *p, int i);
/* Take box item i out, a weapon the host carries (`weapon`, as a pickup's route: 1 carried) going to
 * the host's guns and anything else to the pocket. 0, or -1 (no room). */
int pe_re_box_take_routed(PeReProgress *p, int i, const char *game, int (*weapon)(const char *, uint16_t, unsigned));

/* An item's name from the game's ItemTable (NULL table or unknown: "item <n>"). */
void pe_re_item_name(const PeImpRoomLogic *items, uint16_t item, char *out, size_t n);
/* The same, always as the game has it; and who may name an item anew (a story pack's note): 0 with the
 * name in out, or -1. NULL: nobody. */
void pe_re_item_own_name(const PeImpRoomLogic *items, uint16_t item, char *out, size_t n);
void pe_re_item_renamer(int (*fn)(uint16_t item, char *out, size_t n));
/* Message `index` of a room's TEXT, on one line (line breaks and page marks become spaces).
 * 0, or -1 if there is no such message or it's empty. */
int pe_re_message(const PeImpRoomLogic *room, uint32_t index, char *out, size_t n);
/* The choice code of message `index` when it asks a question (RE2: the FB code's byte, low nibble the
 * game's table of answers), or -1 when it only says something. pe_re_message leaves the code out. */
int pe_re_message_choice(const PeImpRoomLogic *room, uint32_t index);

typedef enum { PE_RE_DOOR_OPEN, PE_RE_DOOR_UNLOCKED, PE_RE_DOOR_LOCKED } PeReDoorAnswer;
/* May the player go through? Unlocks it when they can (the bolt, or the key in the pocket); `say`
 * gets what to tell them ("" when the door is simply open). */
PeReDoorAnswer pe_re_door_try(PeReProgress *p, const PeImpDoor *d, const PeImpRoomLogic *items, char *say, size_t n);

/* `run`: what the room's scripts set up (pe_re_scd.h); NULL or not run: every record counts. A zone
 * is live when its instruction ran; aot_reset gives a zone id another kind and data (0: gone). */
/* A pickup that's no longer there: no item, taken, or (when the scripts ran) its flag was already set
 * when its item_aot_set ran (item_aot_set isn't guarded in RE2's scripts: SCE1.C makes such a zone
 * Nothing then; pe_re_scd_zone_nothing). */
int pe_re_pickup_gone(const PeImpRoomLogic *room, const PeReScdRun *run, const PeReProgress *p, const PeImpPickup *pk);
/* The pickup at (x, z) not taken yet, or -1. */
int pe_re_pickup_at(const PeImpRoomLogic *room, const PeReScdRun *run, const PeReProgress *p, double x, double z,
                    PeImpPickup *out);
/* How many are still to take in the room, as its scripts have it now (one a taken-item flag). */
int pe_re_pickups_left(const PeImpRoomLogic *room, const PeReScdRun *run, const PeReProgress *p);
/* Take it: into the pocket, remembered (and its FG_ITEM flag set, as the game does, so the room's
 * script stops placing it); `say` gets "Picked up the Cabin Key." 0 or -1 (pocket full). */
int pe_re_take(PeReProgress *p, const PeImpRoomLogic *room, const PeImpPickup *pk, const PeImpRoomLogic *items,
               char *say, size_t n);
/* A router returns 1 after granting the whole pickup, 0 if it does not handle the
 * item, and -1 if the pickup must stay in the room (PE_RE_ROUTE_CAPPED when it stays because Aya
 * carries as much of that ammo as the preset lets her). The count is the source item's
 * quantity (bundled rounds for a weapon). Only a successful grant consumes the flag. */
#define PE_RE_ROUTE_CAPPED (-2)
typedef int (*PeRePickupRoute)(const char *game, uint16_t item, unsigned count);
int pe_re_take_routed(PeReProgress *p, const PeImpRoomLogic *room, const PeImpPickup *pk,
                      const PeImpRoomLogic *items, char *say, size_t n, const char *game,
                      PeRePickupRoute credit);
int pe_re_take_equipment_or_item(PeReProgress *p, const PeImpRoomLogic *room, const PeImpPickup *pk,
                                 const PeImpRoomLogic *items, char *say, size_t n, const char *game,
                                 PeRePickupRoute weapon, PeRePickupRoute ammo);
/* The message zone checked at (x, z): its message index, or -1. */
int pe_re_message_at(const PeImpRoomLogic *room, const PeReScdRun *run, double x, double z);
/* The kind a zone id has now: its last aot_reset's, else `sce`; data likewise. */
int pe_re_zone_kind(const PeReScdRun *run, uint8_t id, int sce, uint8_t data[6]);

#endif
