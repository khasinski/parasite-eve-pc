#include <assert.h>
#include "../mods/host/pe_chrysler_save.c"

FontGlyphSelectionState g_FontSelectionState;
FontGlyphTable g_FontActiveGlyphTable;
unsigned char g_FontGlyphCodeSequence[71];
MapSelectionName g_MapFilenameTable[66] = {{"m0391i"}};
static int prepared;
static PeRegResult admission = PE_REG_OK;
static int enables;
int pe_extension_register(const PeExtensionSection *s) { assert(s == &s_section); return 0; }
int pe_extension_load_has(const PeExtensionSection *s) { assert(s == &s_section); return prepared; }
PeRegResult pe_extension_enable(const PeExtensionSection *s) {
    assert(s == &s_section); ++enables; return admission;
}
int Menu_ResetEquipSlotState(void) {
    g_FontSelectionState.active = 0;
    g_FontSelectionState.table = NULL;
    g_FontSelectionState.selected = 255;
    return 0;
}

int main(void) {
    PeChryslerSave saved;
    pe_chrysler_save_install();
    assert(!pe_chrysler_save_capture() && !enables);
    g_FontActiveGlyphTable.codeCount = 120;
    g_FontActiveGlyphTable.groups.count = 2;
    g_FontActiveGlyphTable.slots.count = 2;
    g_FontActiveGlyphTable.slots.indices[1] = 1;
    g_FontActiveGlyphTable.groups.codes[1] = 7;
    g_FontActiveGlyphTable.slots.groupKeys[1] = 3;
    for (unsigned i = 0; i < 71; ++i) g_FontGlyphCodeSequence[i] = i * 17 % 113;
    g_FontSelectionState = (FontGlyphSelectionState){
        .active = 1, .codeIndex = 17, .code = g_FontGlyphCodeSequence[17],
        .selected = 1, .seed = 0x12345678, .table = &g_FontActiveGlyphTable
    };
    assert(!pe_chrysler_save_capture());
    saved = s_saved;
    assert(!pe_chrysler_check(&saved));
    {
        unsigned char block[8192] = {0};
        s16 map = 391;
        block[0x12B] = 1;
        memcpy(block + 0x100 + PE1_OFFSETOF(SaveRuntimeState, currentMapNumber), &map, sizeof map);
        assert(pe_chrysler_save_admit_quickload(block) < 0);
        prepared = 1;
        assert(!pe_chrysler_save_admit_quickload(block));
        assert(!pe_chrysler_check_native(&saved, block));
        PeChryslerSave absent = {0};
        assert(pe_chrysler_check_native(&absent, block) < 0);
        prepared = 0;
        map = 324; /* a regular room, despite its high number */
        memcpy(block + 0x100 + PE1_OFFSETOF(SaveRuntimeState, currentMapNumber), &map, sizeof map);
        assert(!pe_chrysler_save_admit_quickload(block));
    }
    memset(&g_FontSelectionState, 0, sizeof g_FontSelectionState);
    memset(&g_FontActiveGlyphTable, 0, sizeof g_FontActiveGlyphTable);
    memset(g_FontGlyphCodeSequence, 0, sizeof g_FontGlyphCodeSequence);
    pe_chrysler_save_restore();
    assert(g_FontSelectionState.active && g_FontSelectionState.codeIndex == 17);
    assert(g_FontSelectionState.seed == 0x12345678 && g_FontSelectionState.selected == 1);
    assert(g_FontSelectionState.table == &g_FontActiveGlyphTable);
    assert(!memcmp(saved.table, &g_FontActiveGlyphTable, sizeof saved.table));
    assert(!memcmp(saved.sequence, g_FontGlyphCodeSequence, sizeof saved.sequence));

    admission = PE_REG_CAPACITY;
    g_FontSelectionState.codeIndex = 20;
    g_FontSelectionState.code = g_FontGlyphCodeSequence[20];
    assert(pe_chrysler_save_capture() < 0 && !memcmp(&saved, &s_saved, sizeof saved));
    assert(g_FontSelectionState.codeIndex == 20);
    admission = PE_REG_OK;
    for (unsigned floor = 2; floor <= 70; ++floor) {
        g_FontSelectionState.codeIndex = floor;
        g_FontSelectionState.code = g_FontGlyphCodeSequence[floor];
        assert(!pe_chrysler_save_capture());
        pe_chrysler_save_restore();
        assert(g_FontSelectionState.codeIndex == floor);
    }
    PeChryslerSave bad = saved;
    bad.floor = 71; assert(pe_chrysler_check(&bad));
    bad = saved; bad.selected = 100; assert(pe_chrysler_check(&bad));
    bad = saved; bad.table[0x1C] = 101; assert(pe_chrysler_check(&bad));
    bad = saved; bad.sequence[17] = 255; assert(pe_chrysler_check(&bad));
    bad = saved; bad.table[4] = 24; assert(pe_chrysler_check(&bad));
    bad = saved; bad.table[2 + 0x1C] = 24; assert(pe_chrysler_check(&bad));
    Menu_ResetEquipSlotState();
    assert(!pe_chrysler_save_capture());
    assert(!s_saved.active && !pe_chrysler_check(&s_saved));
    pe_chrysler_save_restore();
    assert(!g_FontSelectionState.active && !g_FontSelectionState.table);
    assert(!g_FontSelectionState.seed && !g_FontGlyphCodeSequence[17]);
    return 0;
}
