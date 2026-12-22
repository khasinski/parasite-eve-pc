/* What each skipped command costs, by game (pe_re_skip.h). */
#include "pe_re_skip.h"
#include "pe_re_game_pack.h"

#include <string.h>

static const char *const k_form_names[PE_RE_SKIP_FORMS] = {
    [PE_RE_SKIP_NO_HANDLER] = "no handler",
    [PE_RE_SKIP_NO_TASK] = "no task",
    [PE_RE_SKIP_PLACE] = "can't place",
    [PE_RE_SKIP_MUSIC_CHANNEL] = "music channel",
    [PE_RE_SKIP_MUSIC_TABLE] = "music table",
    [PE_RE_SKIP_SOUND] = "sound",
    [PE_RE_SKIP_EFFECT] = "effect",
    [PE_RE_SKIP_NO_WORK] = "no work",
    [PE_RE_SKIP_MOTION] = "motion",
    [PE_RE_SKIP_PARTS] = "parts"
};

const char *pe_re_skip_form_name(unsigned form) {
    return form < PE_RE_SKIP_FORMS && k_form_names[form] ? k_form_names[form] : "?";
}

const PeReSkipRules *pe_re_skip_rules(const char *game) {
    const PeReGamePack *pack = pe_re_game_pack(game);
    return pack ? pack->skips : NULL;
}

const PeReSkipRule *pe_re_skip_rule(const PeReSkipRules *r, unsigned form) {
    for (int i = 0; r && i < r->count; i++)
        if (r->rule[i].form == form) return &r->rule[i];
    return NULL;
}
