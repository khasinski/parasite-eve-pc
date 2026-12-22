/* RE-Play's one melee weapon in a slot of its own. See pe_re_melee.h. */
#include "pe_re_melee.h"
#include "pe_re_tuning.h"

#include <stddef.h>

int pe_re_melee_attack(const char *game) {
    const PeReCombatTuning *t = game ? pe_re_tuning_active(game) : NULL;
    return t ? t->melee_attack : 0;
}

PeReMeleePlan pe_re_melee_plan(const char *game, const uint8_t *melee, unsigned n) {
    PeReMeleePlan plan = {PE_RE_MELEE_OFF, -1, 0, 0};
    plan.attack = pe_re_melee_attack(game);
    if (plan.attack <= 0) return plan;
    plan.extra_slots = 1;
    for (unsigned i = 0; melee && i < n; i++)
        if (melee[i]) {
            plan.action = PE_RE_MELEE_KEEP, plan.at = (int)i;
            return plan;
        }
    plan.action = PE_RE_MELEE_MAKE;
    return plan;
}

int pe_re_melee_locked(const PeReMeleePlan *plan, int slot) {
    return plan && plan->action == PE_RE_MELEE_KEEP && slot >= 0 && slot == plan->at;
}
