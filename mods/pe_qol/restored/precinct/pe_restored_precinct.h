/* Cut-content module: NYPD Police HQ Cut Rooms (Issue #241: M053/M054 & M109/M110)
 * + Tactical Training Unit Officer Ranking Board & Day 3 live-fire drill. */
#ifndef PE_RESTORED_PRECINCT_H
#define PE_RESTORED_PRECINCT_H

#include <stddef.h>
#include <stdint.h>

#include "pe_restored.h"

enum {
    PE_PRECINCT_M052_OFFICE = 52,
    PE_PRECINCT_M053_ARMORY = 53,
    PE_PRECINCT_M054_GARAGE = 54,
    PE_PRECINCT_M108_OFFICE = 108,
    PE_PRECINCT_M109_ARMORY = 109,
    PE_PRECINCT_M110_GARAGE = 110,
    PE_PRECINCT_RANK_ROWS   = 5,
    PE_PRECINCT_EX_BOARD    = 1u << 0,
    PE_PRECINCT_EX_SUPPLY   = 1u << 1
};

#define PE_TOK_M052 0xA8005148u
#define PE_TOK_M053 0xA80051C8u
#define PE_TOK_M054 0xA8005248u
#define PE_TOK_M108 0xA8020448u
#define PE_TOK_M109 0xA80204C8u
#define PE_TOK_M110 0xA8021048u

#define PE_VAR_M052 0x34u
#define PE_VAR_M053 0x35u
#define PE_VAR_M054 0x36u
#define PE_VAR_M108 0x6Cu
#define PE_VAR_M109 0x6Du
#define PE_VAR_M110 0x6Eu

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

extern const PeRestoredPatchSite k_pe_precinct_m053_patches[7];
extern const PeRestoredPatchSite k_pe_precinct_m109_patches[1];
extern const PeRestoredDoor k_pe_precinct_doors[2];
extern const PeRestoredExamine k_pe_precinct_examines[];
extern const unsigned k_pe_precinct_examine_count;

/* Pure standalone-testable helpers */
int pe_precinct_patch_m053(uint8_t *room, size_t size);
int pe_precinct_patch_m109(uint8_t *room, size_t size);
const PeRestoredDoor *pe_precinct_door_for_room(int room);
void pe_precinct_ranking_init(PePrecinctRanking *r);
uint32_t pe_precinct_drill_score(uint32_t clear_frames, uint32_t damage_taken);
int pe_precinct_ranking_insert(PePrecinctRanking *r, const char *name,
                               uint32_t score, uint32_t clear_frames, uint32_t damage_taken);
void pe_precinct_ranking_format(const PePrecinctRanking *r, char *out, size_t cap);

#endif
