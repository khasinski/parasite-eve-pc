/* Part C: NYPD Tactical Training Unit — Officer Ranking Board & Day 3 M110 live-fire drill.
 * Pure scoring/leaderboard functions can be unit-tested without linking the game runtime. */
#ifndef PE_PRECINCT_DRILL_H
#define PE_PRECINCT_DRILL_H

#include <stddef.h>
#include <stdint.h>

enum { PE_PRECINCT_RANK_ROWS = 5 };

typedef struct PePrecinctRankRow {
    char name[12];
    uint32_t score;
    uint32_t clear_frames;
    uint32_t damage_taken;
    uint8_t is_aya;
    uint8_t pad[3];
} PePrecinctRankRow;

typedef struct PePrecinctRanking {
    uint32_t magic;
    uint32_t runs_completed;
    uint8_t supply_claimed;
    uint8_t first_place_rewarded;
    uint8_t pad[2];
    PePrecinctRankRow rows[PE_PRECINCT_RANK_ROWS];
} PePrecinctRanking;

/* Pure leaderboard & scoring API (standalone-testable). */
void pe_precinct_ranking_init(PePrecinctRanking *r);
uint32_t pe_precinct_drill_score(uint32_t clear_frames, uint32_t damage_taken);
/* Insert a scored run into the top-5 board. Returns 1..5 on placement, 0 if below #5. */
int pe_precinct_ranking_insert(PePrecinctRanking *r, const char *name,
                               uint32_t score, uint32_t clear_frames, uint32_t damage_taken);
/* Format the 5-row board into a compact multi-line string for textbox/UI display. */
void pe_precinct_ranking_format(const PePrecinctRanking *r, char *out, size_t cap);

/* Runtime drill controller (linked into pe-mods). */
void pe_precinct_drill_register(const char *mod_id);
void pe_precinct_drill_arm(void);
void pe_precinct_drill_cancel(void);
int pe_precinct_drill_is_armed(void);
int pe_precinct_drill_is_active(void);
int pe_precinct_drill_last_rank(void);
uint32_t pe_precinct_drill_last_score(void);
PePrecinctRanking *pe_precinct_ranking_state(void);

#endif
