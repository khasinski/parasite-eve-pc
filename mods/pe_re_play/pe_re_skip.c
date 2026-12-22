/* What each skipped command costs, by game (pe_re_skip.h). */
#include "pe_re_skip.h"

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

/* ---- Resident Evil 2 ---- */

static const PeReSkipRule k_re2[] = {
    {PE_RE_SKIP_NO_HANDLER, PE_RE_SKIP_NEVER, "a command of the game's own that nothing in RE-Play runs"},
    {PE_RE_SKIP_NO_TASK, PE_RE_SKIP_GAP, "a command on a script level RE-Play doesn't keep (a room's 10 to 13, a door's 0 to 9)"},
    {PE_RE_SKIP_PLACE, PE_RE_SKIP_GAP, "an enemy or object set up with no host to place it"},
    {PE_RE_SKIP_MUSIC_CHANNEL, PE_RE_SKIP_GAP, "a music change on a channel past the three RE-Play keeps"},
    {PE_RE_SKIP_MUSIC_TABLE, PE_RE_SKIP_GAP, "a room's music table the host couldn't take"},
    {PE_RE_SKIP_SOUND, PE_RE_SKIP_GAP, "a sound from a bank RE-Play doesn't play, or no audio"},
    {PE_RE_SKIP_EFFECT, PE_RE_SKIP_GAP, "an effect RE-Play can't place or doesn't have"},
    {PE_RE_SKIP_NO_WORK, PE_RE_SKIP_GAP, "a flag or turn on a work RE-Play doesn't keep"},
    {PE_RE_SKIP_MOTION, PE_RE_SKIP_GAP, "a scripted move RE-Play can't play on that work"},
    {PE_RE_SKIP_PARTS, PE_RE_SKIP_GAP, "a piece burst or dropped on a door or an empty work"},
};

static const PeReSkipRules k_re2_rules = {"re2", k_re2, (int)(sizeof k_re2 / sizeof *k_re2)};

static const PeReSkipRules *const k_rules[] = {&k_re2_rules};

const PeReSkipRules *pe_re_skip_rules(const char *game) {
    if (!game) return NULL;
    for (size_t i = 0; i < sizeof k_rules / sizeof *k_rules; i++)
        if (!strcmp(k_rules[i]->game, game)) return k_rules[i];
    return NULL;
}

const PeReSkipRule *pe_re_skip_rule(const PeReSkipRules *r, unsigned form) {
    for (int i = 0; r && i < r->count; i++)
        if (r->rule[i].form == form) return &r->rule[i];
    return NULL;
}
