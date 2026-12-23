/* re-story-list: everything in an imported Resident Evil game a story pack can name (docs/RE_STORY_PACKS.md, R0).
 *   re-story-list <store root> <game> [--lengths]
 * Room by room and player by player: the people and creatures the scripts place, the messages, the voice lines the
 * scripts play; then the notes, then voices no script plays. --lengths also gives each voice line's seconds
 * (slower: it decodes them). Names are written as a pack writes them. Read-only. Its output holds the game's own
 * text, so it stays on the player's computer: never commit it. Exit 0, or 2 if the store can't be read. */
#include <stdio.h>
#include <string.h>

#include "pe_imp.h"
#include "pe_imp_world.h"
#include "pe_re_game_pack.h"
#include "pe_re_story_list.h"
#include "pe_src_re1.h"
#include "pe_src_re2.h"
#include "pe_src_re3.h"

const void *re_host(void) { return NULL; }
static void print(void *user, const char *text) { (void)user, fputs(text, stdout); }

int main(int argc, char **argv) {
    static const struct { const char *game, *naming; const PeImpReader *readers[8]; } k[] = {
        {"re1", g_re1_naming, {&g_re1_logic_ps1, &g_re1_items_ps1, &g_re1_files_ps1, &g_re1_emd_ps1, &g_re1_emd_npc_ps1, &g_re1_emd_alt_ps1}},
        {"re2", g_re2_naming, {&g_re2_logic_ps1, &g_re2_items_ps1, &g_re2_files_ps1, &g_re2_voice_ps1, &g_re2_emd_ps1, &g_re2_pld_ps1}},
        {"re3", g_re3_naming, {&g_re3_logic_ps1, &g_re3_items_ps1, &g_re3_files_ps1, &g_re3_emd_ps1, &g_re3_pld_ps1}},
    };
    const int lengths = argc == 4 && !strcmp(argv[3], "--lengths");
    if (argc != 3 && !lengths) return fprintf(stderr, "usage: %s <store root> <game> [--lengths]\n", argv[0]), 2;
    int bad = pe_imp_world_types_register(), known = 0;
    for (size_t i = 0; i < sizeof k / sizeof *k; i++) {        /* all: a look is tried against the played game's person */
        known |= !strcmp(k[i].game, argv[2]);
        bad |= pe_imp_set_naming(k[i].game, k[i].naming);
        for (int r = 0; r < 8; r++) if (k[i].readers[r]) bad |= pe_imp_add_reader(k[i].readers[r]);
    }
    if (!known) return fprintf(stderr, "no such game here: %s\n", argv[2]), 2;
    char like[PE_IMP_ID_MAX];
    const PeReGamePack *played = pe_re_game_pack_first();
    snprintf(like, sizeof like, "%s:%s", played->game, played->player_assets[0]);
    if (bad || pe_re_story_list(argv[1], argv[2], like, lengths, print, NULL))
        return fprintf(stderr, "can't read %s under %s\n", argv[2], argv[1]), 2;
    return 0;
}
