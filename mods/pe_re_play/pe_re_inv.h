#ifndef PE_RE_INV_H
#define PE_RE_INV_H
/* Portable, transactional inventory command facade (Phase A).
 *
 * Exposes read-only snapshots of guest pocket, item box, and owned guest weapons with opaque,
 * revision-validated handles (PeReInvRef). Every mutation preflights capacity, compatibility, and
 * host callbacks before committing; failed or stale commands leave all state untouched.
 *
 * Host-free and source-game-neutral (all game specifics come from PeReItemRules). */
#include <stddef.h>
#include <stdint.h>

#include "pe_re_item_rules.h"
#include "pe_re_session.h"

typedef enum {
    PE_RE_INV_POCKET = 0,
    PE_RE_INV_BOX,
    PE_RE_INV_GUEST_WEAPON,
    PE_RE_INV_RESERVE
} PeReInvSource;

typedef struct {
    uint32_t session_generation;
    uint32_t revision;
    PeReInvSource source;
    uint32_t entry_key;       /* opaque within the current revision */
} PeReInvRef;

typedef enum {
    PE_RE_INV_OK = 0,
    PE_RE_INV_STALE,
    PE_RE_INV_UNAVAILABLE,
    PE_RE_INV_FULL,
    PE_RE_INV_INCOMPATIBLE,
    PE_RE_INV_NO_EFFECT,
    PE_RE_INV_FAILED
} PeReInvResult;

typedef struct {
    PeReInvRef ref;
    uint16_t item;
    uint32_t count;           /* stack count or loaded rounds */
    uint16_t ammo_item;       /* for weapons with selectable rounds */
    uint8_t unlimited;        /* 1 if count represents endless ammo */
    uint8_t width;            /* 1 or 2 logical pocket slots */
    uint8_t equipped;         /* 1 if currently equipped */
    uint8_t category;         /* PeReItemCategory */
    uint8_t can_use;
    uint8_t can_combine;
    uint8_t can_store;
    uint8_t can_withdraw;
    char name[48];
} PeReInvEntry;

/* Session-local revision tracker (transient; never serialized). */
typedef struct {
    uint32_t session_generation;
    uint32_t revision;
} PeReInvState;

/* Start a new session generation (invalidates all previously issued PeReInvRefs). */
void pe_re_inv_reset(PeReInvState *st);
/* Bump the revision after an external/script mutation (invalidates stale UI handles). */
void pe_re_inv_touch(PeReInvState *st);

/* Logical pocket slot usage and cap under `rules` (falls back to pe_re_pocket_capacity, the game hook the session set, without rules). */
int pe_re_inv_slots_used(const PeReProgress *p, const PeReItemRules *rules);
int pe_re_inv_slots_max(const PeReProgress *p, unsigned player, const PeReItemRules *rules);

/* Read-only snapshots. Return total entries available (may exceed `max` if truncated). */
int pe_re_inv_list_pocket(const PeReInvState *st, const PeReSession *s, const PeReItemRules *rules,
                          PeReInvEntry *out, int max);
int pe_re_inv_list_box(const PeReInvState *st, const PeReSession *s, const PeReItemRules *rules,
                       PeReInvEntry *out, int max);
int pe_re_inv_list_weapons(const PeReInvState *st, const PeReSession *s, const PeReItemRules *rules,
                           PeReInvEntry *out, int max);
/* Non-owning list of pocket recovery items usable in live battle (Phase E). */
int pe_re_inv_list_battle_recovery(const PeReInvState *st, const PeReSession *s,
                                   const PeReItemRules *rules, PeReInvEntry *out, int max);

/* Transactional commands. All validate `ref` generation/revision, preflight destination capacity,
 * and leave state untouched on any non-OK result. Optional `say` receives a player-facing message. */
PeReInvResult pe_re_inv_put_box(PeReInvState *st, PeReSession *s, const PeReItemRules *rules,
                                PeReInvRef ref, char *say, size_t n);
PeReInvResult pe_re_inv_take_box(PeReInvState *st, PeReSession *s, const PeReItemRules *rules,
                                 PeReInvRef ref, char *say, size_t n);
PeReInvResult pe_re_inv_combine(PeReInvState *st, PeReSession *s, const PeReItemRules *rules,
                                PeReInvRef ref_a, PeReInvRef ref_b,
                                uint16_t *out_made, char *say, size_t n);
/* A part with a carried owned weapon (PeReItemRules.weapon_recipe), the two refs in either order: one
 * from the pocket, one a carried guest weapon. The host turns the weapon into the recipe's result
 * (s->weapon_upgrade); only then is one part used up. `out_made` gets the new weapon. */
PeReInvResult pe_re_inv_upgrade(PeReInvState *st, PeReSession *s, const PeReItemRules *rules,
                                PeReInvRef ref_a, PeReInvRef ref_b,
                                uint16_t *out_made, char *say, size_t n);
/* Does this pocket item fit any carried owned weapon as a part? */
int pe_re_inv_part_fits(const PeReSession *s, const PeReItemRules *rules, uint16_t part);
PeReInvResult pe_re_inv_use(PeReInvState *st, PeReSession *s, const PeReItemRules *rules,
                            PeReInvRef ref, char *say, size_t n);
/* Constrained battle-context recovery (Phase E): validates effect via s->recover(..., 1), consumes
 * once on commit, and leaves pocket untouched on no-effect, defeat, or failure. */
PeReInvResult pe_re_inv_use_battle(PeReInvState *st, PeReSession *s, const PeReItemRules *rules,
                                   PeReInvRef ref, char *say, size_t n);

#endif
