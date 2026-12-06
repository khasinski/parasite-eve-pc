/* Verified room tables and all-or-nothing M053 Day 1-2 script patcher. */
#include "pe_precinct_rooms.h"

#include <stddef.h>
#include <stdint.h>

static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void wr32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

/* M053 (Days 1-2 Armory) was copy-pasted from M109 (Day 3 Armory) and left pointing at
 * M108/M110. Every word of all 6 instructions is checked before any byte is written. */
const PePrecinctPatchSite k_pe_precinct_m053_patches[6] = {
    /* +000530: Script_EvalExpr 0xb, T0x0, V0x1, 0x6c (M108) -> 0x34 (M052) */
    {0x0530u, 6u, {0x01308009u, 0x00000000u, 0x0000000Bu, 0x00000000u, 0x00000001u, PE_VAR_M108}, 5u, PE_VAR_M052},
    /* +0005A0: Script_EvalExpr 0xb, T0x0, V0x1, 0x6e (M110) -> 0x36 (M054) */
    {0x05A0u, 6u, {0x01308009u, 0x00000000u, 0x0000000Bu, 0x00000000u, 0x00000001u, PE_VAR_M110}, 5u, PE_VAR_M054},
    /* +000728: Script_AssignValue V0x1, 0x6d (M109) -> 0x35 (M053) */
    {0x0728u, 4u, {0x0004400Au, 0x00000000u, 0x00000001u, PE_VAR_M109, 0u, 0u}, 3u, PE_VAR_M053},
    /* +000740: Script_EncodeBarcode 0xa8020448 (M108) -> 0xa8005148 (M052) */
    {0x0740u, 3u, {0x00002031u, 0x00000000u, PE_TOK_M108, 0u, 0u, 0u}, 2u, PE_TOK_M052},
    /* +000850: Script_AssignValue V0x1, 0x6d (M109) -> 0x35 (M053) */
    {0x0850u, 4u, {0x0004400Au, 0x00000000u, 0x00000001u, PE_VAR_M109, 0u, 0u}, 3u, PE_VAR_M053},
    /* +000868: Script_EncodeBarcode 0xa8021048 (M110) -> 0xa8005248 (M054) */
    {0x0868u, 3u, {0x00002031u, 0x00000000u, PE_TOK_M110, 0u, 0u, 0u}, 2u, PE_TOK_M054},
};

/* Doorway zones on the left wall beside Wayne's counter (M052/M108).
 * M052's built-in return spawn from M053 (V0x1==0x35) is (-9, 0, +417).
 * M108's built-in return spawn from M109 (V0x1==0x6D) is (-957, 0, -513),
 * and players can also use the same left-wall door spot beside Wayne's counter. */
const PePrecinctDoor k_pe_precinct_doors[2] = {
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

/* Examine hotspots in the restored Armory (M053/M109) and Garage (M054/M110). */
const PePrecinctExamine k_pe_precinct_examines[] = {
    /* M053: Days 1-2 Armory */
    {
        PE_PRECINCT_M053_ARMORY, -285, -2940, 220, "board_d2",
        "NYPD Tactical Training Unit - Officer Ranking. Five brass slots, all freshly polished.",
        1, 0
    },
    {
        PE_PRECINCT_M053_ARMORY, 220, -2950, 240, "rack_d2",
        "Standard-issue rifles and shotguns locked in the armory rack. Wayne keeps them spotless.",
        0, 1
    },
    {
        PE_PRECINCT_M053_ARMORY, 240, -2600, 220, "firstaid_d2",
        "Wall-mounted trauma kit and spare magazines for Tactical Training Unit drills.",
        0, 0
    },
    /* M054: Days 1-2 Garage */
    {
        PE_PRECINCT_M054_GARAGE, 180, -1100, 280, "car_d2",
        "17th Precinct cruiser parked for maintenance. The engine is still warm.",
        0, 0
    },
    {
        PE_PRECINCT_M054_GARAGE, -180, -900, 260, "crates_d2",
        "Stacked riot gear crates and spare tires. Smells like motor oil and cordite.",
        0, 0
    },
    /* M109: Day 3 Armory */
    {
        PE_PRECINCT_M109_ARMORY, -285, -2940, 220, "board_d3",
        "NYPD Tactical Training Unit - Officer Ranking.",
        1, 0
    },
    {
        PE_PRECINCT_M109_ARMORY, 220, -2950, 240, "rack_d3",
        "Half the rifles are gone. The remaining lockers were pried open during the chaos.",
        0, 1
    },
    {
        PE_PRECINCT_M109_ARMORY, 240, -2600, 220, "firstaid_d3",
        "Bandages and empty ampoules scattered across the shelf. Someone left in a hurry.",
        0, 0
    },
    /* M110: Day 3 Garage */
    {
        PE_PRECINCT_M110_GARAGE, 180, -1100, 280, "car_d3",
        "Deep claw marks score the cruiser's hood. Whatever got in here is still close.",
        0, 0
    },
    {
        PE_PRECINCT_M110_GARAGE, -180, -900, 260, "crates_d3",
        "Overturned ammunition crates and shredded tires. A good spot for a live-fire drill.",
        0, 0
    },
};

const unsigned k_pe_precinct_examine_count =
    (unsigned)(sizeof k_pe_precinct_examines / sizeof k_pe_precinct_examines[0]);

int pe_precinct_patch_m053(uint8_t *room, size_t size) {
    unsigned i, w;
    int already_patched = 1;
    if (!room) return 0;

    /* Pass 1: verify all 6 sites match either vanilla US M053 or already-patched state. */
    for (i = 0; i < 6; ++i) {
        const PePrecinctPatchSite *s = &k_pe_precinct_m053_patches[i];
        size_t need = s->offset + (size_t)s->word_count * 4u;
        if (need > size) return 0;
        for (w = 0; w < s->word_count; ++w) {
            uint32_t got = rd32(room + s->offset + (size_t)w * 4u);
            if (w == s->replace_index) {
                if (got == s->expected[w]) {
                    already_patched = 0;
                } else if (got != s->replacement) {
                    return 0;
                }
            } else if (got != s->expected[w]) {
                return 0;
            }
        }
    }

    if (already_patched) return 1;

    /* Pass 2: apply all 6 replacements atomically. */
    for (i = 0; i < 6; ++i) {
        const PePrecinctPatchSite *s = &k_pe_precinct_m053_patches[i];
        wr32(room + s->offset + (size_t)s->replace_index * 4u, s->replacement);
    }
    return 1;
}

const PePrecinctDoor *pe_precinct_door_for_room(int room) {
    unsigned i;
    for (i = 0; i < 2; ++i) {
        if (k_pe_precinct_doors[i].from_room == room) return &k_pe_precinct_doors[i];
    }
    return NULL;
}

const PePrecinctExamine *pe_precinct_find_examine(int room, int x, int z) {
    const PePrecinctExamine *best = NULL;
    int64_t best_d2 = 0;
    unsigned i;
    for (i = 0; i < k_pe_precinct_examine_count; ++i) {
        const PePrecinctExamine *e = &k_pe_precinct_examines[i];
        int64_t dx, dz, d2, r2;
        if (e->room != room) continue;
        dx = (int64_t)x - e->x;
        dz = (int64_t)z - e->z;
        d2 = dx * dx + dz * dz;
        r2 = (int64_t)e->radius * e->radius;
        if (d2 <= r2 && (!best || d2 < best_d2)) {
            best = e;
            best_d2 = d2;
        }
    }
    return best;
}
