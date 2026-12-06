/* Pure scoring, canon NYPD cast leaderboard, and formatting for the Officer Ranking Board. */
#include "pe_precinct_drill.h"

#include <stdio.h>
#include <string.h>

#define RANKING_MAGIC 0x54545531u /* "TTU1" */

void pe_precinct_ranking_init(PePrecinctRanking *r) {
    static const PePrecinctRankRow k_defaults[PE_PRECINCT_RANK_ROWS] = {
        {"Daniel", 9200u, 1080u, 15u, 0u, {0, 0, 0}},
        {"Wayne",  8450u, 1320u, 25u, 0u, {0, 0, 0}},
        {"Torres", 7800u, 1560u, 35u, 0u, {0, 0, 0}},
        {"Baker",  7100u, 1800u, 50u, 0u, {0, 0, 0}},
        {"Cathy",  6400u, 2040u, 60u, 0u, {0, 0, 0}},
    };
    if (!r) return;
    memset(r, 0, sizeof *r);
    r->magic = RANKING_MAGIC;
    memcpy(r->rows, k_defaults, sizeof k_defaults);
}

uint32_t pe_precinct_drill_score(uint32_t clear_frames, uint32_t damage_taken) {
    uint32_t secs = clear_frames / 30u;
    int32_t score = 10000 - (int32_t)(secs * 25u) - (int32_t)(damage_taken * 20u);
    if (damage_taken == 0u) score += 1500;
    if (score < 100) score = 100;
    if (score > 15000) score = 15000;
    return (uint32_t)score;
}

int pe_precinct_ranking_insert(PePrecinctRanking *r, const char *name,
                               uint32_t score, uint32_t clear_frames, uint32_t damage_taken) {
    int pos = -1, i;
    if (!r) return 0;
    if (r->magic != RANKING_MAGIC) pe_precinct_ranking_init(r);
    ++r->runs_completed;
    for (i = 0; i < PE_PRECINCT_RANK_ROWS; ++i) {
        if (score >= r->rows[i].score) {
            pos = i;
            break;
        }
    }
    if (pos < 0) return 0;
    for (i = PE_PRECINCT_RANK_ROWS - 1; i > pos; --i) {
        r->rows[i] = r->rows[i - 1];
    }
    memset(&r->rows[pos], 0, sizeof r->rows[pos]);
    snprintf(r->rows[pos].name, sizeof r->rows[pos].name, "%s", (name && *name) ? name : "Aya");
    r->rows[pos].score = score;
    r->rows[pos].clear_frames = clear_frames;
    r->rows[pos].damage_taken = damage_taken;
    r->rows[pos].is_aya = 1u;
    return pos + 1;
}

void pe_precinct_ranking_format(const PePrecinctRanking *r, char *out, size_t cap) {
    int i;
    size_t at = 0;
    if (!out || !cap) return;
    out[0] = '\0';
    if (!r) return;
    for (i = 0; i < PE_PRECINCT_RANK_ROWS && at + 2 < cap; ++i) {
        int n = snprintf(out + at, cap - at, "%d. %-7s %5u%s",
                         i + 1, r->rows[i].name, (unsigned)r->rows[i].score,
                         i + 1 < PE_PRECINCT_RANK_ROWS ? "\n" : "");
        if (n <= 0) break;
        at += (size_t)n < cap - at ? (size_t)n : cap - at - 1;
    }
}
