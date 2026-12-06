/* Pure data tables and TTU scoring/leaderboard logic for the cut NYPD Police HQ rooms. */
#include "pe_restored_precinct.h"

#include <stdio.h>
#include <string.h>

#define RANKING_MAGIC 0x54545531u /* "TTU1" */

const PeRestoredPatchSite k_pe_precinct_m053_patches[6] = {
    {0x0530u, 6u, {0x01308009u, 0x00000000u, 0x0000000Bu, 0x00000000u, 0x00000001u, PE_VAR_M108}, 5u, PE_VAR_M052},
    {0x05A0u, 6u, {0x01308009u, 0x00000000u, 0x0000000Bu, 0x00000000u, 0x00000001u, PE_VAR_M110}, 5u, PE_VAR_M054},
    {0x0728u, 4u, {0x0004400Au, 0x00000000u, 0x00000001u, PE_VAR_M109, 0u, 0u}, 3u, PE_VAR_M053},
    {0x0740u, 3u, {0x00002031u, 0x00000000u, PE_TOK_M108, 0u, 0u, 0u}, 2u, PE_TOK_M052},
    {0x0850u, 4u, {0x0004400Au, 0x00000000u, 0x00000001u, PE_VAR_M109, 0u, 0u}, 3u, PE_VAR_M053},
    {0x0868u, 3u, {0x00002031u, 0x00000000u, PE_TOK_M110, 0u, 0u, 0u}, 2u, PE_TOK_M054},
};

const PeRestoredDoor k_pe_precinct_doors[2] = {
    {
        PE_PRECINCT_M052_OFFICE, PE_PRECINCT_M053_ARMORY, PE_TOK_M053, PE_VAR_M052,
        -120, 0, 417, 220,
        -220, 310, -220, 520, -340, 0
    },
    {
        PE_PRECINCT_M108_OFFICE, PE_PRECINCT_M109_ARMORY, PE_TOK_M109, PE_VAR_M108,
        -120, 0, 417, 220,
        -220, 310, -220, 520, -340, 0
    },
};

const PeRestoredExamine k_pe_precinct_examines[] = {
    {
        PE_PRECINCT_M053_ARMORY, -285, -2940, 220, "precinct/board_d2",
        "NYPD Tactical Training Unit - Officer Ranking. Five brass slots, all freshly polished.",
        PE_PRECINCT_EX_BOARD
    },
    {
        PE_PRECINCT_M053_ARMORY, 220, -2950, 240, "precinct/rack_d2",
        "Standard-issue rifles and shotguns locked in the armory rack. Wayne keeps them spotless.",
        PE_PRECINCT_EX_SUPPLY
    },
    {
        PE_PRECINCT_M053_ARMORY, 240, -2600, 220, "precinct/firstaid_d2",
        "Wall-mounted trauma kit and spare magazines for Tactical Training Unit drills.",
        0u
    },
    {
        PE_PRECINCT_M054_GARAGE, 180, -1100, 280, "precinct/car_d2",
        "17th Precinct cruiser parked for maintenance. The engine is still warm.",
        0u
    },
    {
        PE_PRECINCT_M054_GARAGE, -180, -900, 260, "precinct/crates_d2",
        "Stacked riot gear crates and spare tires. Smells like motor oil and cordite.",
        0u
    },
    {
        PE_PRECINCT_M109_ARMORY, -285, -2940, 220, "precinct/board_d3",
        "NYPD Tactical Training Unit - Officer Ranking.",
        PE_PRECINCT_EX_BOARD
    },
    {
        PE_PRECINCT_M109_ARMORY, 220, -2950, 240, "precinct/rack_d3",
        "Half the rifles are gone. The remaining lockers were pried open during the chaos.",
        PE_PRECINCT_EX_SUPPLY
    },
    {
        PE_PRECINCT_M109_ARMORY, 240, -2600, 220, "precinct/firstaid_d3",
        "Bandages and empty ampoules scattered across the shelf. Someone left in a hurry.",
        0u
    },
    {
        PE_PRECINCT_M110_GARAGE, 180, -1100, 280, "precinct/car_d3",
        "Deep claw marks score the cruiser's hood. Whatever got in here is still close.",
        0u
    },
    {
        PE_PRECINCT_M110_GARAGE, -180, -900, 260, "precinct/crates_d3",
        "Overturned ammunition crates and shredded tires. A good spot for a live-fire drill.",
        0u
    },
};

const unsigned k_pe_precinct_examine_count =
    (unsigned)(sizeof k_pe_precinct_examines / sizeof k_pe_precinct_examines[0]);

int pe_precinct_patch_m053(uint8_t *room, size_t size) {
    return pe_restored_apply_patches(room, size, k_pe_precinct_m053_patches, 6u);
}

const PeRestoredDoor *pe_precinct_door_for_room(int room) {
    unsigned i;
    for (i = 0; i < 2; ++i) {
        if (k_pe_precinct_doors[i].from_room == room) return &k_pe_precinct_doors[i];
    }
    return NULL;
}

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
