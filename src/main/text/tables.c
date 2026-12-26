#include "common.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pe_hooks.h"
#include "pe1/aya.h"
#include "pe1/draw_state.h"
#include "pe1/inventory.h"
#include "pe1/menu_widget.h"
#include "pe1/resident_tables.h"
#include "pe1/text.h"
#include "pe1/save_slot_metadata.h"
#include "pe1/textbox.h"

/* Compiled editable tables have independent arrays and no disc-directory offsets. */
typedef struct ResidentGameplayTables {
    ItemDataRecord items[255];
    s32 growth[7][128];
    AyaLevelStats levels[99];
    s32 experience[100];
    ParasiteSpellEntry spells[20];
} ResidentGameplayTables;

PE1_STATIC_ASSERT(sizeof(ResidentGameplayTables) == 14600, resident_gameplay_file_size);
static ResidentGameplayTables gameplay;
static int use_gameplay;
/* The level search (Aya_StatBinarySearch) probes up to entry 127, past the 100 levels. What the disc
 * keeps there decides from which EXP Aya is at level 99, so the entries after the table stay the disc's. */
enum { LEVEL_EXP_SEARCHED = 128 };
static s32 level_exp[LEVEL_EXP_SEARCHED];

static void BuildLevelExp(size_t pack_bytes)
{
    size_t offset = (size_t)g_ResidentDataPack.directory.levelExp;
    for (int i = 0; i < LEVEL_EXP_SEARCHED; ++i) level_exp[i] = INT32_MAX;
    if (pack_bytes <= sizeof(g_ResidentDataPack) && offset >= sizeof(ResidentTableDirectory) &&
        offset <= pack_bytes && sizeof(level_exp) <= pack_bytes - offset)
        memcpy(level_exp, g_ResidentDataPack.bytes + offset, sizeof(level_exp));
    memcpy(level_exp, gameplay.experience, sizeof(gameplay.experience));
}

static int ImportGameplayTables(size_t pack_bytes)
{
    const ResidentTableDirectory *directory = &g_ResidentDataPack.directory;
    struct {
        s32 offset;
        void *records;
        size_t bytes;
    } tables[] = {
        {directory->itemBaseData, gameplay.items, sizeof(gameplay.items)},
        {directory->statGrowth, gameplay.growth, sizeof(gameplay.growth)},
        {directory->levelStats, gameplay.levels, sizeof(gameplay.levels)},
        {directory->levelExp, gameplay.experience, sizeof(gameplay.experience)},
        {directory->parasiteSpells, gameplay.spells, sizeof(gameplay.spells)}
    };
    if (pack_bytes > sizeof(g_ResidentDataPack)) return 0;
    for (size_t i = 0; i < sizeof(tables) / sizeof(tables[0]); ++i) {
        size_t offset = (size_t)tables[i].offset;
        if (offset < sizeof(*directory) || offset > pack_bytes ||
            tables[i].bytes > pack_bytes - offset) return 0;
        memcpy(tables[i].records, g_ResidentDataPack.bytes + offset, tables[i].bytes);
    }
    return 1;
}

int Resident_LoadGameplayTables(size_t pack_bytes)
{
    const char *path = getenv("PE_RESIDENT_TABLES");
    use_gameplay = 0;
    if (!path || !*path) {
        /* A pack with another item count keeps being read through its own directory. */
        const ResidentTableDirectory *directory = &g_ResidentDataPack.directory;
        if ((directory->statGrowth - directory->itemBaseData) / (s32)sizeof(ItemDataRecord) != 255) return 1;
        use_gameplay = ImportGameplayTables(pack_bytes);
        if (use_gameplay) BuildLevelExp(pack_bytes);
        return use_gameplay;
    }
    FILE *file = fopen(path, "rb");
    if (!file) {
        fprintf(stderr, "PE_RESIDENT_TABLES: cannot open %s\n", path);
        return 0;
    }
    char magic[8];
    int valid = fread(magic, 1, sizeof(magic), file) == sizeof(magic) &&
                memcmp(magic, "PERES001", sizeof(magic)) == 0 &&
                fread(&gameplay, 1, sizeof(gameplay), file) == sizeof(gameplay) &&
                fgetc(file) == EOF && !ferror(file);
    fclose(file);
    if (!valid) fprintf(stderr, "PE_RESIDENT_TABLES: %s is not a table file made by tools/resident_tables.py\n", path);
    if (valid) BuildLevelExp(pack_bytes);
    use_gameplay = valid;
    return valid;
}

MenuWidgetSimpleDescriptor g_MenuWidgetSimpleDescriptors[0x41];
MenuWidgetGridDescriptor g_MenuWidgetGridDescriptors[0x41];

MenuWidgetSimpleDescriptor *MenuWidget_LookupSimpleDescriptor(unsigned int index) {
    if (index >= 0x41) {
        return 0;
    }
    return &g_MenuWidgetSimpleDescriptors[index];
}

MenuWidgetGridDescriptor *MenuWidget_LookupGridDescriptor(unsigned int index) {
    if (index >= 0x41) {
        return 0;
    }
    return &g_MenuWidgetGridDescriptors[index];
}

DrawGlyphDescriptor *Draw_LookupGlyphDescriptor(int index) {
    s32 *slot = &g_ResidentDataPack.directory.glyphDescriptors;
    s32 offset = *slot;
    DrawGlyphDescriptor *table = (DrawGlyphDescriptor *)&g_ResidentDataPack.bytes[offset];

    return &table[index];
}

void *Text_LookupTable0(unsigned int index) {
    TextOffsetTable *table;
    s16 offset;

    table = RESIDENT_TABLE(TextOffsetTable, text);
    if (index < table->header.count) {
        offset = table->header.offsets[index];
        return &table->bytes[offset];
    }

    return 0;
}

void *Aya_GetParasiteSpellUnlockTable(void) {
    if (use_gameplay) return gameplay.spells;
    return RESIDENT_TABLE(ParasiteSpellEntry, parasiteSpells);
}

int Draw_LookupGlyphMetrics(int glyph) {
    return g_ResidentDataPack.bytes[glyph + g_ResidentDataPack.directory.glyphMetrics];
}

/* The text a PE_HOOK_TEXT_LOOKUP handler gave in place of the last lookup's resident entry, or
 * NULL. Handlers own that text and end it with FF; copies that bound resident text to the pack
 * accept it through Text_IsLookupReplacement. */
static const void *s_TextLookupReplacement;

static void *Text_NoteLookup(void *resident, void *text) {
    s_TextLookupReplacement = text != resident ? text : NULL;
    return text;
}

int Text_IsLookupReplacement(const void *text) {
    return text && text == s_TextLookupReplacement;
}

void *Text_LookupTable4(unsigned int index) {
    ResidentDataPack *pack = &g_ResidentDataPack;
    TextTableDirectory *directory;
    TextOffsetTable *table;
    s16 offset;

    directory = (TextTableDirectory *)&pack->bytes[pack->directory.text];
    table = (TextOffsetTable *)&directory->bytes[directory->header.tableOffsets[0]];
    if (index >= table->header.count) {
        return 0;
    }

    offset = table->header.offsets[index];
    void *resident = &table->bytes[offset], *text = resident;
    PE_HOOK(PE_HOOK_TEXT_LOOKUP, (&(PeHookTextLookup){4, index, &text}));
    return Text_NoteLookup(resident, text);
}

/* Saves keep the edited name as bytes. Providers must avoid pack-local glyph IDs here;
 * ordinary inventory lookups still receive the translated display name. */
void *Text_LookupEditableName(unsigned int kind, unsigned int index) {
    if (kind != 4 && kind != 8) return NULL;
    ResidentDataPack *pack = &g_ResidentDataPack;
    TextTableDirectory *directory = (TextTableDirectory *)&pack->bytes[pack->directory.text];
    unsigned slot = kind == 4 ? 0 : 1;
    TextOffsetTable *table = (TextOffsetTable *)&directory->bytes[directory->header.tableOffsets[slot]];
    if (index >= table->header.count) return NULL;
    void *resident = &table->bytes[table->header.offsets[index]], *text = resident;
    PE_HOOK(PE_HOOK_TEXT_LOOKUP, (&(PeHookTextLookup){kind, index, &text, 1}));
    return Text_NoteLookup(resident, text);
}

void *Text_LookupTable8(unsigned int index) {
    ResidentDataPack *pack = &g_ResidentDataPack;
    TextTableDirectory *directory;
    TextOffsetTable *table;
    s16 offset;

    directory = (TextTableDirectory *)&pack->bytes[pack->directory.text];
    table = (TextOffsetTable *)&directory->bytes[directory->header.tableOffsets[1]];
    if (index >= table->header.count) {
        return 0;
    }

    offset = table->header.offsets[index];
    void *resident = &table->bytes[offset], *text = resident;
    PE_HOOK(PE_HOOK_TEXT_LOOKUP, (&(PeHookTextLookup){8, index, &text}));
    return Text_NoteLookup(resident, text);
}

void *Text_LookupTableC(unsigned int index) {
    ResidentDataPack *pack = &g_ResidentDataPack;
    TextTableDirectory *directory;
    TextOffsetTable *table;
    s16 offset;

    directory = (TextTableDirectory *)&pack->bytes[pack->directory.text];
    table = (TextOffsetTable *)&directory->bytes[directory->header.tableOffsets[2]];
    if (index >= table->header.count) {
        return 0;
    }

    offset = table->header.offsets[index];
    void *resident = &table->bytes[offset], *text = resident;
    PE_HOOK(PE_HOOK_TEXT_LOOKUP, (&(PeHookTextLookup){12, index, &text}));
    return Text_NoteLookup(resident, text);
}

void *Text_LookupTable10(unsigned int index) {
    ResidentDataPack *pack = &g_ResidentDataPack;
    TextTableDirectory *directory;
    TextOffsetTable *table;
    s16 offset;

    directory = (TextTableDirectory *)&pack->bytes[pack->directory.text];
    table = (TextOffsetTable *)&directory->bytes[directory->header.tableOffsets[3]];
    if (index >= table->header.count) {
        return 0;
    }

    offset = table->header.offsets[index];
    void *resident = &table->bytes[offset], *text = resident;
    PE_HOOK(PE_HOOK_TEXT_LOOKUP, (&(PeHookTextLookup){16, index, &text}));
    return Text_NoteLookup(resident, text);
}

/* The battle messages below (the Scan panel's and running away's) are in the boot program, not
 * the resident tables, so they reach a pack as table 20. The textbox draws straight from the
 * pointer, with no copy, so a replacement only has to outlive the box, as the others do. */
u8 *Text_LookupBattleMessage(unsigned int index, u8 *texts, unsigned int stride) {
    void *text = texts + (unsigned int)g_SaveMetadataWindowIndex * stride;
    if (g_SaveMetadataWindowIndex != 0) {
        PE_HOOK(PE_HOOK_TEXT_LOOKUP, (&(PeHookTextLookup){20, index, &text}));
    }
    return text;
}

/* Text-table-3 entry naming the location of map `map`. */
void *Text_LookupMapLocationText(int map) {
    TextTableDirectory *directory;
    TextOffsetTable *table;
    int index;
    s16 offset;

    index = g_ResidentDataPack.bytes[map + g_ResidentDataPack.directory.mapLocationIds];
    if (index == 0) {
        return 0;
    }

    directory = RESIDENT_TABLE(TextTableDirectory, text);
    table = (TextOffsetTable *)&directory->bytes[directory->header.tableOffsets[3]];
    index += 0x7F;
    if ((unsigned int)index >= table->header.count) {
        return 0;
    }

    offset = table->header.offsets[index];
    void *resident = &table->bytes[offset], *text = resident;
    PE_HOOK(PE_HOOK_TEXT_LOOKUP, (&(PeHookTextLookup){16, (unsigned)index, &text}));
    return Text_NoteLookup(resident, text);
}

/* Location name of map `map` (-1 selects name 15); names are NUL-separated. */
u8 *Text_GetMapLocationName(int map) {
    u8 *name;

    name = RESIDENT_TABLE(u8, locationNames);
    if (map >= 0) {
        map = g_ResidentDataPack.bytes[map + g_ResidentDataPack.directory.mapLocationIds];
    } else {
        map = 0xF;
    }

    if (map == 0) {
        return 0;
    }

    do {
        if (*name++ == 0) {
            map--;
        }
    } while (map > 0);

    return name;
}

/* Memory-card icon block copied into each save file header. */
u8 *Text_GetSaveIconData(void) {
    return RESIDENT_TABLE(u8, saveIcon);
}


ResidentDataPack g_ResidentDataPack;

void *Aya_GetStatGrowthTable(int category) {
    if (use_gameplay) return gameplay.growth[category];
    return &RESIDENT_TABLE(u8, statGrowth)[category << 9];
}

AyaLevelStats *Aya_LookupLevelStats(int level) {
    if (level < 0) {
        level = 0;
    } else if (level >= 0x63) {
        level = 0x62;
    }

    if (use_gameplay) return &gameplay.levels[level];
    return &RESIDENT_TABLE(AyaLevelStats, levelStats)[level];
}

void *Aya_GetLevelExpTable(void) {
    return use_gameplay ? level_exp : RESIDENT_TABLE(s32, levelExp);
}


ItemDataRecord *Item_LookupBaseData(unsigned int index) {
    if (use_gameplay) return index < 255 ? &gameplay.items[index] : NULL;
    s32 *endSlot = &g_ResidentDataPack.directory.statGrowth;
    s32 end = *endSlot;
    s32 begin = g_ResidentDataPack.directory.itemBaseData;

    if (index >= (unsigned int)(end - begin) / sizeof(ItemDataRecord)) {
        return 0;
    }
    return (ItemDataRecord *)&g_ResidentDataPack.bytes[begin] + index;
}

/* Original USA Scan panel glyph streams and per-window line variants. */
u8 g_AnalyzeHpUnknownText[16] = {0x17,0x1f,0x0f,0x2c,0x2c,0x2c,0x2c,0x4c,0x2c,0x2c,0x2c,0x2c,0xff,0x00,0x00,0x00};
u8 g_AnalyzeHpFormatText[12] = {0x17,0x1f,0x0f,0xfb,0x08,0x4c,0xfb,0x08,0xff,0x00,0x00,0x00};
u8 g_TextSusceptibleToPoison[2][22] = {
    {0xfb,0x88,0xfb,0x18,0xfb,0x83,0x82,0xfb,0x17,0x7f,0xfb,0x0a,0x57,0xff,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
    {0x22,0x44,0x42,0x32,0x34,0x3f,0x43,0x38,0x31,0x3b,0x34,0x0f,0x43,0x3e,0x0f,0x3f,0x3e,0x38,0x42,0x3e,0x3d,0xff},
};
u8 g_TextSusceptibleToAcid[2][20] = {
    {0xfb,0x15,0x7f,0xfb,0x0a,0x57,0xff,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
    {0x22,0x44,0x42,0x32,0x34,0x3f,0x43,0x38,0x31,0x3b,0x34,0x0f,0x43,0x3e,0x0f,0x30,0x32,0x38,0x33,0xff},
};
u8 g_AnalyzeTranquilizerWeakTexts[2][20] = {
    {0xfb,0x7b,0xfb,0x14,0x65,0xfb,0x18,0x62,0xff,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
    {0x14,0x30,0x42,0x38,0x3b,0x48,0x0f,0x43,0x41,0x30,0x3d,0x40,0x44,0x38,0x3b,0x38,0x49,0x34,0x33,0xff},
};
u8 g_AnalyzeHeatWeakTexts[2][18] = {
    {0xfb,0x1b,0x7f,0xfb,0x0a,0x57,0xff,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
    {0x22,0x34,0x3d,0x42,0x38,0x43,0x38,0x45,0x34,0x0f,0x43,0x3e,0x0f,0x37,0x34,0x30,0x43,0xff},
};
u8 g_AnalyzeColdWeakTexts[2][18] = {
    {0xfb,0x16,0xfb,0xc5,0x7f,0xfb,0x0a,0x57,0xff,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
    {0x22,0x34,0x3d,0x42,0x38,0x43,0x38,0x45,0x34,0x0f,0x43,0x3e,0x0f,0x32,0x3e,0x3b,0x33,0xff},
};
u8 g_AnalyzeStealWeakTexts[2][22] = {
    {0xe1,0xd2,0xa4,0xfb,0xbe,0x9e,0xa1,0x97,0x6c,0x57,0xff,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
    {0x1e,0x31,0x39,0x34,0x32,0x43,0x42,0x0f,0x34,0x30,0x42,0x38,0x3b,0x48,0x0f,0x42,0x43,0x3e,0x3b,0x34,0x3d,0xff},
};
u8 g_AnalyzeConfusionWeakTexts[2][21] = {
    {0xfb,0x0e,0xfb,0x0c,0x6b,0x97,0x6c,0x57,0xff,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
    {0x16,0x34,0x43,0x42,0x0f,0x32,0x3e,0x3d,0x35,0x44,0x42,0x34,0x33,0x0f,0x34,0x30,0x42,0x38,0x3b,0x48,0xff},
};

/* Original shared font/background VRAM slots and USA base-glyph spacing. */
FieldFontTextureState g_FieldFontTextureState = {.font = {{
    {0x0,0x140,0x0,0x140,0xfc,0x0,0x0},
    {0x0,0x180,0x0,0x150,0xfc,0x0,0x0},
    {0x0,0x110,0x1d4,0x130,0x1de,0x0,0x0},
    {0x0,0x11c,0x1d4,0x130,0x1dd,0x0,0x0}
}, 0}};
TextboxGlyphSpacing g_TextboxGlyphSpacing[78] = {
    {0,7},{0,7},{0,7},{0,7},{0,7},{0,7},{0,7},{0,7},{0,7},{0,7},{0,7},{0,6},{0,6},
    {0,8},{0,11},{0,14},{0,9},{0,8},{0,7},{0,8},{0,7},{0,7},{0,8},{0,9},{0,6},{0,7},
    {0,9},{0,8},{0,11},{0,9},{0,7},{0,8},{0,7},{0,9},{0,7},{0,7},{0,9},{0,9},{0,11},
    {0,7},{0,9},{0,7},{0,9},{0,4},{0,7},{0,6},{0,4},{0,4},{0,8},{0,8},{0,7},{0,7},
    {0,7},{0,7},{0,8},{0,9},{0,5},{0,4},{0,8},{0,5},{0,11},{0,9},{0,7},{0,8},{0,8},
    {0,7},{0,6},{0,5},{0,9},{0,9},{0,11},{0,7},{0,9},{0,6},{0,4},{0,4},{0,7},{0,0},
};
/* Japanese release (0x8009118C): the dialogue spacing of codes 10-4B only (its Latin letters and
 * signs); every other letter, kana and kanji included, is a fixed 12 px cell. */
const TextboxGlyphSpacing g_TextboxGlyphSpacingJapanese[60] = {
    {0,12},{1,11},{2,11},{1,11},{1,11},{1,11},{2,11},{1,12},{4,9},{3,11},{1,12},{1,11},
    {0,12},{1,12},{2,11},{1,11},{2,11},{1,12},{1,11},{1,12},{1,12},{1,12},{0,12},{1,11},
    {1,12},{1,11},{2,12},{4,8},{3,10},{1,8},{1,5},{1,5},{2,11},{2,11},{2,10},{2,11},
    {2,10},{3,10},{1,11},{1,11},{4,9},{4,9},{1,11},{4,9},{1,12},{1,11},{2,11},{1,10},
    {2,11},{3,10},{2,11},{3,10},{1,11},{1,11},{0,12},{1,11},{1,11},{2,10},{4,8},{1,5},
};
const TextboxGlyphSpacing *g_TextboxGlyphWidths = g_TextboxGlyphSpacing;
unsigned g_TextboxGlyphCount = sizeof(g_TextboxGlyphSpacing) / sizeof(*g_TextboxGlyphSpacing);

/* Original USA per-window escape failure and prohibition messages. */
u8 g_EscapeFailedTexts[34] = {0xfb,0x19,0x68,0xa0,0x82,0x7f,0xfb,0x0b,0xfb,0x11,0x6b,0x74,0xff,0x00,0x00,0x00,0x00,0x15,0x30,0x38,0x3b,0x34,0x33,0x0f,0x43,0x3e,0x0f,0x34,0x42,0x32,0x30,0x3f,0x34,0xff};
u8 g_EscapeBlockedTexts[28] = {0x0f,0xfb,0x19,0x68,0x9e,0xa1,0x7e,0x57,0x2b,0xff,0x00,0x00,0x00,0x00,0x12,0x30,0x3d,0x2e,0x43,0x0f,0x34,0x42,0x32,0x30,0x3f,0x34,0x2b,0xff};
