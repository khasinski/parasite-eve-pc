/* Pure, standalone-testable generic atomic script patcher and examine hotspot lookup
 * shared by all cut-content restoration modules under mods/pe_qol/restored/. */
#include "pe_restored.h"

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

int pe_restored_apply_patches(uint8_t *room, size_t size,
                              const PeRestoredPatchSite *sites, unsigned count) {
    unsigned i, w;
    int already_patched = 1;
    if (!room || !sites || !count) return 0;

    /* Pass 1: verify every word of every site before mutating anything. */
    for (i = 0; i < count; ++i) {
        const PeRestoredPatchSite *s = &sites[i];
        size_t need = s->offset + (size_t)s->word_count * 4u;
        if (s->word_count == 0 || s->word_count > 6 || s->replace_index >= s->word_count)
            return 0;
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

    /* Pass 2: apply all replacements atomically. */
    for (i = 0; i < count; ++i) {
        const PeRestoredPatchSite *s = &sites[i];
        wr32(room + s->offset + (size_t)s->replace_index * 4u, s->replacement);
    }
    return 1;
}

const PeRestoredExamine *pe_restored_find_examine(const PeRestoredExamine *list, unsigned count,
                                                  int room, int x, int z) {
    const PeRestoredExamine *best = NULL;
    int64_t best_d2 = 0;
    unsigned i;
    if (!list) return NULL;
    for (i = 0; i < count; ++i) {
        const PeRestoredExamine *e = &list[i];
        int64_t dx, dz, d2, r2;
        if (e->room != room) continue;
        dx = (int64_t)x - e->x;
        dz = (int64_t)z - e->z;
        d2 = dx * dx + dz * dz;
        r2 = (int64_t)e->radius * (int64_t)e->radius;
        if (d2 <= r2 && (!best || d2 < best_d2)) {
            best = e;
            best_d2 = d2;
        }
    }
    return best;
}
