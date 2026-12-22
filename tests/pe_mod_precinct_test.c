/* Standalone unit test for pe_precinct (Issue #241: cut NYPD rooms):
 *   1. All-or-nothing byte-verified M053 Day 1-2 script patcher + idempotency + mismatch refusal
 *   2. Door lookup for M052 / M108 and examine hotspot lookup for M053 / M054 / M109 / M110
 *   3. Tactical Training Unit scoring, canon NYPD cast leaderboard, insertion, and formatting */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_restored.h"
#include "pe_restored_precinct.h"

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

static void populate_vanilla_m053(uint8_t *buf, size_t size) {
    unsigned i, w;
    memset(buf, 0xCC, size);
    for (i = 0; i < 7; ++i) {
        const PeRestoredPatchSite *s = &k_pe_precinct_m053_patches[i];
        for (w = 0; w < s->word_count; ++w) {
            wr32(buf + s->offset + (size_t)w * 4u, s->expected[w]);
        }
    }
}

int main(void) {
    /* 1. M053 & M109 all-or-nothing patchers (via shared pe_restored_apply_patches) */
    {
        uint8_t buf[0x1000];
        unsigned i;
        populate_vanilla_m053(buf, sizeof buf);
        assert(pe_precinct_patch_m053(buf, sizeof buf) == 1);
        for (i = 0; i < 7; ++i) {
            const PeRestoredPatchSite *s = &k_pe_precinct_m053_patches[i];
            assert(rd32(buf + s->offset + (size_t)s->replace_index * 4u) == s->replacement);
        }
        /* Idempotent when called a second time */
        assert(pe_precinct_patch_m053(buf, sizeof buf) == 1);

        /* Mismatch on site 5 must refuse AND leave site 0 untouched (atomic) */
        populate_vanilla_m053(buf, sizeof buf);
        buf[k_pe_precinct_m053_patches[5].offset] ^= 0x01u;
        assert(pe_precinct_patch_m053(buf, sizeof buf) == 0);
        assert(rd32(buf + k_pe_precinct_m053_patches[0].offset + 20u) == PE_VAR_M108);

        /* Truncated buffer refused */
        assert(pe_precinct_patch_m053(buf, 0x600) == 0);

        /* M109 View-1 auto-switch patch */
        memset(buf, 0xCC, sizeof buf);
        for (i = 0; i < k_pe_precinct_m109_patches[0].word_count; ++i) {
            wr32(buf + k_pe_precinct_m109_patches[0].offset + (size_t)i * 4u,
                 k_pe_precinct_m109_patches[0].expected[i]);
        }
        assert(pe_precinct_patch_m109(buf, sizeof buf) == 1);
        assert(rd32(buf + k_pe_precinct_m109_patches[0].offset + 8u) == 0u);
        assert(pe_precinct_patch_m109(buf, sizeof buf) == 1);
    }

    /* 2. Door & examine lookup (via shared pe_restored_find_examine) */
    {
        const PeRestoredDoor *d52 = pe_precinct_door_for_room(PE_PRECINCT_M052_OFFICE);
        const PeRestoredDoor *d108 = pe_precinct_door_for_room(PE_PRECINCT_M108_OFFICE);
        const PeRestoredExamine *board_d3;
        const PeRestoredExamine *board_d2;
        assert(d52 && d52->to_room == PE_PRECINCT_M053_ARMORY && d52->to_token == PE_TOK_M053);
        assert(d108 && d108->to_room == PE_PRECINCT_M109_ARMORY && d108->to_token == PE_TOK_M109);
        assert(pe_precinct_door_for_room(PE_PRECINCT_M053_ARMORY) == NULL);

        board_d3 = pe_restored_find_examine(k_pe_precinct_examines, k_pe_precinct_examine_count,
                                            PE_PRECINCT_M109_ARMORY, -285, -2940);
        assert(board_d3 && (board_d3->flags & PE_PRECINCT_EX_BOARD));
        board_d2 = pe_restored_find_examine(k_pe_precinct_examines, k_pe_precinct_examine_count,
                                            PE_PRECINCT_M053_ARMORY, -285, -2940);
        assert(board_d2 && (board_d2->flags & PE_PRECINCT_EX_BOARD));
        assert(pe_restored_find_examine(k_pe_precinct_examines, k_pe_precinct_examine_count,
                                        PE_PRECINCT_M053_ARMORY, 9999, 9999) == NULL);
    }

    /* 3. Tactical Training Unit scoring & canon NYPD leaderboard */
    {
        PePrecinctRanking r;
        char text[256];
        uint32_t perfect, bruised, slow;
        int rank;

        pe_precinct_ranking_init(&r);
        assert(strcmp(r.rows[0].name, "Daniel") == 0);
        assert(strcmp(r.rows[1].name, "Wayne") == 0);
        assert(strcmp(r.rows[4].name, "Cathy") == 0);

        perfect = pe_precinct_drill_score(600u, 0u);   /* 20s, 0 dmg -> 10000 - 500 + 1500 = 11000 */
        bruised = pe_precinct_drill_score(900u, 50u);  /* 30s, 50 dmg -> 10000 - 750 - 1000 = 8250 */
        slow = pe_precinct_drill_score(90000u, 500u);  /* clamped to 100 */
        assert(perfect == 11000u);
        assert(bruised == 8250u);
        assert(slow == 100u);

        rank = pe_precinct_ranking_insert(&r, "Aya", perfect, 600u, 0u);
        assert(rank == 1);
        assert(strcmp(r.rows[0].name, "Aya") == 0 && r.rows[0].is_aya == 1);
        assert(strcmp(r.rows[1].name, "Daniel") == 0);
        assert(r.runs_completed == 1u);

        rank = pe_precinct_ranking_insert(&r, "Aya", bruised, 900u, 50u);
        assert(rank == 4); /* Aya 11000, Daniel 9200, Wayne 8450, Aya 8250, Torres 7800 */
        assert(strcmp(r.rows[3].name, "Aya") == 0 && r.rows[3].score == 8250u);

        assert(pe_precinct_ranking_insert(&r, "Aya", slow, 90000u, 500u) == 0);

        pe_precinct_ranking_format(&r, text, sizeof text);
        assert(strstr(text, "1. Aya") != NULL);
        assert(strstr(text, "2. Daniel") != NULL);
    }

    puts("pe_precinct: all checks passed");
    return 0;
}
