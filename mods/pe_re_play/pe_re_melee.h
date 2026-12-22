#ifndef PE_RE_MELEE_H
#define PE_RE_MELEE_H
/* RE-Play's one melee weapon in a slot of its own (inventory doc 13.3), game- and host-neutral.
 *
 * Like the source game's one knife, the player carries exactly one melee weapon. It never takes a bag slot:
 * the host adds one slot to the bag for as long as it's carried, so the bag holds as much as without it.
 * It can't be boxed, dropped or sold. Its base Attack is the active preset's (PeReCombatTuning.melee_attack,
 * set in the game's pack); it grows only with the player's level and BP, which the host keeps on the weapon
 * itself. A game or profile with no melee_attack has none, and the host's own melee weapons stay as they are.
 *
 * The host reads its bag (which slots hold a melee weapon) and asks for a plan each free-field frame; it
 * then makes the weapon if asked, sets its Attack and the extra slot, and refuses a drop, box or sale of it
 * (pe_re_melee_locked). */
#include <stdint.h>

enum {
    PE_RE_MELEE_OFF = 0,     /* no melee slot here: change nothing, add no slot */
    PE_RE_MELEE_KEEP = 1,    /* bag slot `at` holds it */
    PE_RE_MELEE_MAKE = 2,    /* none carried: make one (after adding the slot, so a full bag still takes it) */
};

typedef struct PeReMeleePlan {
    int action;              /* PE_RE_MELEE_* */
    int at;                  /* the bag slot that holds it, -1 when none */
    int attack;              /* its base Attack in the active preset, 0 when OFF */
    int extra_slots;         /* slots to add to the bag so it never takes one: 1 unless OFF */
} PeReMeleePlan;

/* The base Attack of `game`'s melee weapon in the active preset, 0: none. */
int pe_re_melee_attack(const char *game);
/* What to do this frame. melee[i] is nonzero when bag slot i (of n) holds a melee weapon; the first one is
 * the melee slot's, any other stays an ordinary item. */
PeReMeleePlan pe_re_melee_plan(const char *game, const uint8_t *melee, unsigned n);
/* 1 when a drop, box or sale of bag slot `slot` must be refused: it holds the melee slot's weapon. */
int pe_re_melee_locked(const PeReMeleePlan *plan, int slot);

#endif
