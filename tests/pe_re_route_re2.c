/* RE2's entry for the scripted run (tests/pe_re_route_game.h): its disc, how its runs start, which of
 * its items lead on, and how its scripts ask and wait. */
#include <stdlib.h>
#include <string.h>

#include "pe_re_route_game.h"
#include "pe_imp.h"
#include "pe_imp_internal.h"
#include "pe_re_rules.h"
#include "pe_src_re2.h"
#include "pe_re2_decomp.h"
#include "pe_re_game_re2.h"

#define RE2_HUNK 12                     /* the 4th Survivor's player number */

static int re2_import(const char *store, const char *disc, char *why, size_t n) {
    PeImpScan sc;
    pe_imp_registry_reset();
    /* rooms, their logic, items and doors; the room objects for the drawn-object report; the common
     * effect bank and its palettes, which the scripts' effects fall back on (the effect audit) */
    if (pe_imp_add_reader(&g_re2_logic_ps1) || pe_imp_add_reader(&g_re2_rooms_ps1) || pe_imp_add_reader(&g_re2_items_ps1) ||
        pe_imp_add_reader(&g_re2_door_ps1) || pe_imp_add_reader(&g_re2_objects_ps1) ||
        pe_imp_add_reader(&g_re2_core_bank_ps1) || pe_imp_add_reader(&g_re2_core_palette_ps1)) {
        snprintf(why, n, "RE2 readers not registered");
        return -1;
    }
    if (pe_imp_set_naming("re2", g_re2_naming)) {
        snprintf(why, n, "RE2 names not set");
        return -1;
    }
    if (pe_imp_scan(store, disc, NULL, &sc)) {
        snprintf(why, n, "the RE2 disc did not import");
        return -1;
    }
    return 0;
}

/* disc 1 plays Leon, disc 2 Claire; PE_TEST_RE_PLAYER=0/1 picks */
static unsigned re2_player(const char *store, const PeReGame *g) {
    PeReSession probe;
    char why[200];
    unsigned player = pe_re_session_start(&probe, store, g, 0, why, sizeof why) != 0;
    if (getenv("PE_TEST_RE_PLAYER")) player = (unsigned)atoi(getenv("PE_TEST_RE_PLAYER"));
    pe_re_session_end(&probe);
    return player;
}

static int env_on(const char *name) { return getenv(name) && *getenv(name) == '1'; }

/* PE_TEST_RE_HUNK=1: the 4th Survivor (Leon's disc); PE_TEST_RE_SCENARIO_B=1: the second scenario */
static int re2_start(PeReSession *s, const char *store, const PeReGame *g, unsigned player, char *why, size_t n) {
    if (env_on("PE_TEST_RE_HUNK")) return pe_re_session_start_hunk(s, store, g, why, n);
    if (env_on("PE_TEST_RE_SCENARIO_B")) return pe_re_session_start_b(s, store, g, player, why, n);
    return pe_re_session_start(s, store, g, player, why, n);
}

static void re2_describe(const PeReSession *s, unsigned player, char *out, size_t n) {
    snprintf(out, n, "%s %s", s->player_id == RE2_HUNK ? "HUNK" : player ? "Claire" : "Leon",
             pe_re_flag(&s->progress.flags, PE_RE_FG_STATUS, 1) ? "B" : "A");
}

/* SYS_ENDING (script bit 0x0A of System_flg) */
static int re2_ended(const PeReSession *s) { return pe_re_flag(&s->progress.flags, 0, 0x0A); }

/* The game keeps a question's answer in flag group 11, bit 0x1F (0 = Yes); the script reads it the
 * frame after it asks. */
static void re2_answer(PeReSession *s, int no) { pe_re_flag_set(&s->progress.flags, 11, 0x1F, no); }

/* RE2's computers by their zone's window number (data[0] & 3): the door lock service asks for the
 * Blue Card; the lab's staff registry takes GUEST, the name its notes give. */
static int re2_computer_item(const PeReSession *s) { return (s->zone.data[0] & 3) == 0 ? 0x35 : -1; }
static const char *re2_computer_word(const PeReSession *s) { return (s->zone.data[0] & 3) == 1 ? "GUEST" : NULL; }

/* Keys, story items and parts: not weapons, ammunition, healing or the few kept for later. */
static int re2_leads_on(unsigned item) {
    return !(item < 0x2f || item >= 0x64 || item == 0x31 || item == 0x57 || (item >= 0x44 && item <= 0x46) || item == 0x50);
}

static int re2_no_saves(const PeReSession *s) { return s->player_id == RE2_HUNK; }

/* Ck_work-style position check: 0x3E 0, 11 (x) or 13 (z), a comparison 1..4 (>, >=, <, <=), a value. */
static int re2_waits(const uint8_t *m, uint32_t left, double x, double z, int *axis, int *want) {
    if (left < 6 || m[0] != 0x3E || m[1] != 0 || (m[2] != 11 && m[2] != 13) || m[3] < 1 || m[3] > 4) return 0;
    const int v = (int16_t)(m[4] | m[5] << 8);
    const double now = m[2] == 11 ? x : z;
    if ((m[3] == 1 && now > v) || (m[3] == 2 && now >= v) || (m[3] == 3 && now < v) || (m[3] == 4 && now <= v))
        return 0;                                          /* already holds */
    *axis = m[2] == 11 ? 0 : 1;
    *want = m[3] == 1 ? v + 50 : m[3] == 2 ? v + 1 : m[3] == 3 ? v - 50 : v - 1;
    return 1;
}

static const char *re2_command(unsigned op) {
    static const char *const names[] = PE_RE2_OP_NAMES;
    return op < sizeof names / sizeof *names ? names[op] : NULL;
}

static void re2_status(const PeReSession *s, FILE *log) {
    fprintf(log, "    status: scenario B %d, player %d\n", pe_re_flag(&s->progress.flags, 1, 1),
            pe_re_flag(&s->progress.flags, 1, 0));
}

const PeReRouteGame pe_re_route_re2 = {
    .game = "re2", .title = "RE2", .disc_env = "PE_TEST_RE2_DISC",
    .import = re2_import, .player = re2_player, .start = re2_start, .describe = re2_describe,
    .progress_groups = {3, 4, 8, 31}, .nprogress_groups = 4,   /* scenario, common, items, door locks */
    .ended = re2_ended, .answer = re2_answer, .computer_item = re2_computer_item, .computer_word = re2_computer_word,
    .save_item = PE_RE2_INK_RIBBON, .leads_on = re2_leads_on, .no_saves = re2_no_saves,
    .waits_for_player = re2_waits, .command_name = re2_command, .status = re2_status,
    .stages = 8, .rooms = 0x40,
};

const PeReRouteGame *const pe_re_route_games[] = {&pe_re_route_re2, NULL};
