/* The historical "font" selector is Chrysler's shuffled floor/door state.
 * Card saves did not carry it: cold quick loads silently started at floor 1.
 * Keep a pointer-free copy in the host companion, for cards and checkpoints alike. */
#include <string.h>
#include "pe_chrysler_save.h"
#include "pe_extension_store.h"
#include "pe1/font.h"
#include "pe1/map_selection.h"
#include "pe1/save_blob.h"
#include "pe1/aya.h"

typedef struct {
    unsigned char active, floor, code, selected, failed, reserved[3];
    unsigned char seed[4], sequence[71], table[329];
} PeChryslerSave;
PE1_STATIC_ASSERT(sizeof(PeChryslerSave) == 412, chrysler_save_wire_size);
static PeChryslerSave s_saved;
static int s_registered;

/* Use the native floor selector's actual room catalogue, not a room-number
 * threshold: high-numbered maps also occur outside Chrysler. */
static int pe_chrysler_native_floor(const unsigned char *block) {
    s16 map;
    if (!block[0x100 + 0x20 + PE1_OFFSETOF(AyaSaveState, new_game_count)]) return 0;
    memcpy(&map, block + 0x100 + PE1_OFFSETOF(SaveRuntimeState, currentMapNumber), sizeof map);
    for (unsigned i = 0; i < 66; ++i) {
        const s8 *n = g_MapFilenameTable[i].name;
        if (n[2] >= '0' && n[2] <= '9' && n[3] >= '0' && n[3] <= '9' &&
            n[4] >= '0' && n[4] <= '9' &&
            map == (n[2] - '0') * 100 + (n[3] - '0') * 10 + n[4] - '0') return 1;
    }
    return 0;
}

static int pe_chrysler_check(const void *data) {
    const PeChryslerSave *s = data;
    FontGlyphTable table;
    if (!s->active) {
        const unsigned char *p = data;
        for (unsigned i = 0; i < sizeof *s; ++i) if (p[i]) return -1;
        return 0;
    }
    if (s->active != 1 || s->floor < 2 || s->floor > 70 || s->failed > 1 ||
        s->reserved[0] || s->reserved[1] || s->reserved[2]) return -1;
    memcpy(&table, s->table, sizeof table);
    if (!table.codeCount || !table.groups.count || table.groups.count > 24 ||
        !table.slots.count || table.slots.count > 100 || s->selected >= table.slots.count ||
        s->code >= table.codeCount || s->code != s->sequence[s->floor]) return -1;
    /* The native shuffle caps its candidates at 0x71 (exclusive). Group codes
     * index the 24-entry map rows; 255 is the native exit sentinel. */
    for (unsigned i = 0; i < 71; ++i)
        if (s->sequence[i] > 112 || s->sequence[i] >= table.codeCount) return -1;
    for (unsigned i = 0; i < table.groups.count; ++i)
        if (table.groups.codes[i] >= 24 && table.groups.codes[i] != 255) return -1;
    for (unsigned i = 0; i < table.slots.count; ++i)
        if (table.slots.indices[i] >= table.groups.count) return -1;
    return 0;
}
static int pe_chrysler_check_native(const void *data, const unsigned char *block) {
    return pe_chrysler_native_floor(block) && !((const PeChryslerSave *)data)->active ? -1 : 0;
}
static const PeExtensionSection s_section = {
    "pe_host/chrysler", 1, 1, sizeof s_saved, &s_saved, NULL, pe_chrysler_check, pe_chrysler_check_native
};

int pe_chrysler_save_admit_quickload(const unsigned char *block) {
    return pe_chrysler_native_floor(block) && !pe_extension_load_has(&s_section) ? -1 : 0;
}

void pe_chrysler_save_install(void) {
    memset(&s_saved, 0, sizeof s_saved);
    s_registered = pe_extension_register(&s_section) == 0;
}

int pe_chrysler_save_capture(void) {
    PeChryslerSave next = {0};
    if (g_FontSelectionState.active) {
        if (g_FontSelectionState.table != &g_FontActiveGlyphTable) return -1;
        next.active = 1;
        next.floor = g_FontSelectionState.codeIndex;
        next.code = g_FontSelectionState.code;
        next.selected = g_FontSelectionState.selected;
        next.failed = g_FontSelectionState.loadFailed;
        for (unsigned i = 0; i < 4; ++i)
            next.seed[i] = (unsigned char)(g_FontSelectionState.seed >> (8 * i));
        memcpy(next.sequence, g_FontGlyphCodeSequence, sizeof next.sequence);
        memcpy(next.table, &g_FontActiveGlyphTable, sizeof next.table);
        if (pe_chrysler_check(&next)) return -1;
    }
    /* No companion overhead for a game which has never entered the building.
     * An already enabled section is written as zero after leaving it. */
    if (!next.active && !s_saved.active) return 0;
    if (!s_registered || pe_extension_enable(&s_section) != PE_REG_OK) return -1;
    s_saved = next;
    return 0;
}

void pe_chrysler_save_restore(void) {
    Menu_ResetEquipSlotState();
    memset(&g_FontActiveGlyphTable, 0, sizeof g_FontActiveGlyphTable);
    memset(g_FontGlyphCodeSequence, 0, sizeof g_FontGlyphCodeSequence);
    g_FontSelectionState.seed = 0;
    g_FontSelectionState.loadFailed = 0;
    if (!s_saved.active) return;
    memcpy(&g_FontActiveGlyphTable, s_saved.table, sizeof s_saved.table);
    memcpy(g_FontGlyphCodeSequence, s_saved.sequence, sizeof s_saved.sequence);
    g_FontSelectionState.active = 1;
    g_FontSelectionState.codeIndex = s_saved.floor;
    g_FontSelectionState.code = s_saved.code;
    g_FontSelectionState.selected = s_saved.selected;
    g_FontSelectionState.loadFailed = s_saved.failed;
    for (unsigned i = 0; i < 4; ++i)
        g_FontSelectionState.seed |= (unsigned)s_saved.seed[i] << (8 * i);
    g_FontSelectionState.table = &g_FontActiveGlyphTable;
}
