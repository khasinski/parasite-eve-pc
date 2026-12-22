#include "pe1/pe_image.h"
#include "pe1/cdrom.h"
#include "pe1/font.h"

/* A failed poll restarts the complete record load. */
int Render_LoadFontGlyph(int code)
{
    int status;
    int offset;
    int sourceOffset;
    int i;
    u8 *source;
    u8 *bytePtr;
    Pe1GameState *state;
    PeImageExtent extent;
    state = &g_GameState;
    if (!PeImage_FindAsset(PE_ASSET_FONT_GLYPHS, &extent) ||
        extent.sectors > 0x20000 / PE_IMAGE_SECTOR_SIZE) return -1;
    do {
        status = CdRom_ReadSectorsFromLba(extent.lba, state->scene_load_scratch,
                                            extent.sectors);
    } while (status == -1);
    while ((status = CdRom_PollReady()) != 0) {
        if (status == -1)
            return Render_LoadFontGlyph(code);
    }
    offset = (u8)code * sizeof(FontGlyphRecord);
    sourceOffset = offset + PE1_OFFSETOF(FontGlyphTable, groups.unknown[0]);
    source = g_SceneLoadScratchBuffer[0];
    i = 0;
    bytePtr = source + sourceOffset;
    g_FontActiveGlyphTable.groups.unknown[0] = *bytePtr;
    sourceOffset = offset + PE1_OFFSETOF(FontGlyphTable, groups.unknown[1]);
    bytePtr = source + sourceOffset;
    sourceOffset = offset + PE1_OFFSETOF(FontGlyphTable, groups.count);
    g_FontActiveGlyphTable.groups.unknown[1] = *bytePtr;
    g_FontActiveGlyphTable.groups.count = source[sourceOffset];
    sourceOffset = offset + PE1_OFFSETOF(FontGlyphTable, groups.codes);
    for (i = 0; i < 24; i++, sourceOffset++)
        g_FontActiveGlyphTable.groups.codes[i] = g_SceneLoadScratchBuffer[0][sourceOffset];
    g_FontActiveGlyphTable.slots.count = g_SceneLoadScratchBuffer[0][sourceOffset++];
    for (i = 0; i < 100; i++, sourceOffset++)
        g_FontActiveGlyphTable.slots.indices[i] = g_SceneLoadScratchBuffer[0][sourceOffset];
    for (i = 0; i < 100; i++, sourceOffset++)
        g_FontActiveGlyphTable.slots.groupKeys[i] = g_SceneLoadScratchBuffer[0][sourceOffset];
    for (i = 0; i < 100; i++, sourceOffset++)
        g_FontActiveGlyphTable.slots.unknownC9[i] = g_SceneLoadScratchBuffer[0][sourceOffset];
    return 0;
}
