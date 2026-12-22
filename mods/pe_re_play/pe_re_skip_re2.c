/* RE2's part of the skip family, listed in RE2's game pack (pe_re_game_re2.c). */

#include "pe_re_skip.h"
#include "pe_re_game_pack.h"
#include <string.h>
#include "pe_re_game_re2.h"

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

const PeReSkipRules pe_re_skip_re2_rules = {"re2", k_re2, (int)(sizeof k_re2 / sizeof *k_re2)};
