/* Resident Evil 2 files: COMMON/DATA/FILES.TIM: the file pages and pictures (216 TIMs), kept as
 * stored in a Pictures record (pe_imp_pictures.h). Each of the 25 documents is an 8-bit background
 * then its 4-bit text pages, in the game's file order: document k is item 0x68 + k (Chris's diary to
 * the second hint file, as in biohazard-utils' item list), so DOCS names each by its item. Read only. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_bytes.h"
#include "pe_imp_pictures.h"
#include "pe_imp_rdt.h"
#include "../pe_src_re2.h"

static int read_files(const uint8_t *data, uint32_t size, const char *path, PeImpSink *sink, char *why, size_t n) {
    (void)path;
    return pe_imp_emit_documents(sink, "files/all", "Files", data, size, 2048, 0x68, why, n);
}

static int find_tmoji(PeImpDisc *d, const char *path) {
    char sibling[PE_IMP_PATH_MAX];
    const char *slash = strrchr(path, '/');
    if (!slash || snprintf(sibling, sizeof sibling, "%.*s/TMOJI.TIM", (int)(slash - path), path) >= (int)sizeof sibling)
        return -1;
    return pe_imp_disc_find(d, sibling);
}

static int read_title_art(const uint8_t *bg, uint32_t bg_size, const uint8_t *ui, uint32_t ui_size,
                          const char *path, PeImpSink *sink, char *why, size_t n) {
    (void)path;
    if (pe_imp_emit_tims(sink, "title/bg", "Title Background", bg, bg_size, 0, why, n)) return -1;
    if (ui && ui_size >= 20) {
        if (pe_imp_emit_tims(sink, "title/ui", "Title Logo & Menu", ui, ui_size, 0, why, n)) return -1;
    }
    return 0;
}

const PeImpReader g_re2_title_ps1 = {
    .api = {PE_IMP_API_VERSION, sizeof(PeImpReader)},
    .game = "re2", .platform = "ps1", .format = "title-art",
    .version = 1, .produces = PE_IMP_PICTURES, .match = "COMMON/DATA/TIT_BG.TIM",
    .tags = "title", .read_pair = read_title_art, .find_companion = find_tmoji
};

const PeImpReader g_re2_files_ps1 = {
    .api = {PE_IMP_API_VERSION, sizeof(PeImpReader)},
    .game = "re2", .platform = "ps1", .format = "files",
    .version = 3, .produces = PE_IMP_PICTURES, .match = "COMMON/DATA/FILES.TIM",
    .tags = "files", .read = read_files
};

/* COMMON/DATA/MAPS.PIX: the 20 map pages, 256 x 256 at 4 bits a pixel, without a palette. Their colours
 * are in COMMON/DATA/ST0.TIM, the status screen's art: its second TIM's 21 palettes of 16, which the game
 * loads at CLUT rows 0x1EA to 0x1FE (ST_SUB00.C St_disp_map picks a room's by its state: 0x1F5 been to, 0x1F6
 * the player's, 0x1F2 only on the map). The pages get 0x1F5's; all 21 are kept as PALS. The same TIM's top rows,
 * the player's arrow in 8 directions (12 x 12) and the floor arrows, are "maps/marks" in palette 0x1EC.
 * Without ST0.TIM: a grey placeholder (GREY) and no marks. */
static int find_status(PeImpDisc *d, const char *path) {
    char sibling[PE_IMP_PATH_MAX];
    const char *slash = strrchr(path, '/');
    if (!slash || snprintf(sibling, sizeof sibling, "%.*s/ST0.TIM", (int)(slash - path), path) >= (int)sizeof sibling)
        return -1;
    return pe_imp_disc_find(d, sibling);
}

static int read_maps(const uint8_t *data, uint32_t size, const uint8_t *st, uint32_t st_size, const char *path,
                     PeImpSink *sink, char *why, size_t n) {
    (void)path;
    enum { ROW0 = 0x1EA, ROWS = 21, WIDE = 256, MARKS_H = 24, HEAD = 8 + 12 };
    const uint32_t at = st ? pe_imp_tim_size(st, st_size) : 0, pixels = at + HEAD + 32 * ROWS + 12;
    if (!at || st_size < pixels + WIDE / 2 * MARKS_H || pe_le32(st + at) != 0x10 || pe_le32(st + at + 4) != 8 ||
        pe_le16(st + at + 16) != 16 || pe_le16(st + at + 18) != ROWS || pe_le16(st + pixels - 4) != WIDE / 4)
        return pe_imp_emit_pages4(sink, "maps/all", "Maps", data, size, why, n);     /* not the palettes we know */
    const uint8_t *pals = st + at + HEAD;
    if (pe_imp_emit_pages4_palette(sink, "maps/all", "Maps", data, size, pals + 32 * (0x1F5 - ROW0), pals, ROWS, why, n)) return -1;
    uint8_t marks[32 + WIDE / 2 * MARKS_H];
    memcpy(marks, pals + 32 * (0x1EC - ROW0), 32);
    memcpy(marks + 32, st + pixels, sizeof marks - 32);
    return pe_imp_emit_pix4(sink, "maps/marks", "Map marks", marks, sizeof marks, 32, WIDE, MARKS_H, why, n);
}

const PeImpReader g_re2_maps_ps1 = {
    .api = {PE_IMP_API_VERSION, sizeof(PeImpReader)},
    .game = "re2", .platform = "ps1", .format = "maps",
    .version = 3, .produces = PE_IMP_PICTURES, .match = "COMMON/DATA/MAPS.PIX",
    .tags = "maps", .read_pair = read_maps, .find_companion = find_status
};

/* Effects (biohazard-utils' EmbeddedEffect, MIT, Ted John: an effect is an id, its EFF data and its
 * sprite TIM). A room's effect sprite sheets are RDT section 20 (TIMs back to back), its effect ids
 * section 18 (8 bytes, 0xFF unused): picture k is the room's effect k. "effects/<stage><room>-<player>".
 * The EFF data (section 19) is kept as stored in the room's RDT0 (biohazard-utils doesn't decode it
 * either). */
static int read_effects(const uint8_t *rdt, uint32_t size, const char *path, PeImpSink *sink, char *why, size_t n) {
    uint32_t stage, room, player, at, len;
    if (pe_imp_re_room_name(PE_IMP_RE2, path, &stage, &room, &player) || pe_imp_rdt_section(rdt, size, 20, &at, &len) || len < 20)
        return 0;
    char id[40], name[48];
    snprintf(id, sizeof id, "effects/%x%02x-%u", (unsigned)stage + 1, (unsigned)room, (unsigned)player);
    snprintf(name, sizeof name, "Room %u-%02X effects", (unsigned)stage + 1, (unsigned)room);
    return pe_imp_emit_tims(sink, id, name, rdt + at, len, 4, why, n);
}

const PeImpReader g_re2_effects_ps1 = {
    .api = {PE_IMP_API_VERSION, sizeof(PeImpReader)},
    .game = "re2", .platform = "ps1", .format = "rdt-effects",
    .version = 1, .produces = PE_IMP_PICTURES, .match = "PL?/RDT/ROOM*.RDT",
    .tags = "effects", .read = read_effects, .path_key = 1
};

static int read_core_bank(const uint8_t *pixels, uint32_t pixel_size, const uint8_t *esp, uint32_t esp_size,
                          const char *path, PeImpSink *sink, char *why, size_t n) {
    (void)path;
    if (!esp || esp_size < 40 || pixel_size != 65536) return 0;
    PeImpLogicBuilder *b = pe_imp_logic_begin(0, 0, 0, 0);
    pe_imp_logic_add(b, PE_IMP_RE2_CORE_SEQUENCES, 0, esp, esp_size);
    pe_imp_logic_add(b, PE_IMP_RE2_CORE_PIXELS, 0, pixels, pixel_size);
    PeImpRoomLogic *bank = pe_imp_logic_finish(b);
    if (!bank) {
        snprintf(why, n, "Could not store RE2 common effect bank");
        return -1;
    }
    return pe_imp_emit(sink, PE_IMP_PICTURES, "effects/core-bank", "Common effect bank", bank);
}

const PeImpReader g_re2_core_bank_ps1 = {
    .api = {PE_IMP_API_VERSION, sizeof(PeImpReader)},
    .game = "re2", .platform = "ps1", .format = "core-esp-bank",
    .version = 1, .produces = PE_IMP_PICTURES, .match = "COMMON/DATA/CORE01.TIM",
    .tags = "effects", .companion = "COMMON/DATA/CORE00.ESP", .read_pair = read_core_bank
};

static int read_core_palette(const uint8_t *data, uint32_t size, const char *path, PeImpSink *sink,
                             char *why, size_t n) {
    (void)path;
    return pe_imp_emit_tims(sink, "effects/core-palette", "Common effect palettes", data, size, 0, why, n);
}

const PeImpReader g_re2_core_palette_ps1 = {
    .api = {PE_IMP_API_VERSION, sizeof(PeImpReader)},
    .game = "re2", .platform = "ps1", .format = "core-esp-clut",
    .version = 1, .produces = PE_IMP_PICTURES, .match = "COMMON/DATA/TEX.TIM",
    .tags = "effects", .read = read_core_palette
};

/* COMMON/DATA/CORE01.TIM: the common effects' sprites, no TIM header: two 256 x 256 pages at 4 bits a
 * pixel (equal-nibble runs throughout). Their palette isn't in the file (nor plainly beside it), so
 * the pages get the grey placeholder, marked GREY, as the maps had: "effects/core". Their EFF data,
 * CORE00.ESP, is kept as stored. */
static int read_core_effects(const uint8_t *data, uint32_t size, const char *path, PeImpSink *sink, char *why, size_t n) {
    (void)path;
    return pe_imp_emit_pages4(sink, "effects/core", "Common effects", data, size, why, n);
}

const PeImpReader g_re2_core_effects_ps1 = {
    .api = {PE_IMP_API_VERSION, sizeof(PeImpReader)},
    .game = "re2", .platform = "ps1", .format = "core-effects",
    .version = 1, .produces = PE_IMP_PICTURES, .match = "COMMON/DATA/CORE01.TIM",
    .tags = "effects", .read = read_core_effects
};

/* COMMON/DATA/TYPE00.PIX: the memory card screen's background (MEM_CARD.C, Cardaccess_init's "MEMORY
 * CARD BG"), 320 x 240 raw 15-bit pixels with no header: "card/bg", a 16-bit TIM. */
static int read_card_bg(const uint8_t *data, uint32_t size, const char *path, PeImpSink *sink, char *why, size_t n) {
    (void)path;
    return pe_imp_emit_pix16(sink, "card/bg", "Memory card background", data, size, 320, 240, why, n);
}

const PeImpReader g_re2_card_bg_ps1 = {
    .api = {PE_IMP_API_VERSION, sizeof(PeImpReader)},
    .game = "re2", .platform = "ps1", .format = "card-bg",
    .version = 1, .produces = PE_IMP_PICTURES, .match = "COMMON/DATA/TYPE00.PIX",
    .tags = "card", .read = read_card_bg
};

/* COMMON/DATA/ST1_FONT.TIM: the message font's kanji page (ROOM.C loads ST<n>_FONT.TIM for each stage),
 * a 4-bit TIM of 14 x 14 glyphs, 18 a row. The letters aren't in it: they are the left 256 columns of
 * TEX.TIM (g_re2_core_palette_ps1). Kept as stored: "font/st1". */
static int read_font(const uint8_t *data, uint32_t size, const char *path, PeImpSink *sink, char *why, size_t n) {
    (void)path;
    return pe_imp_emit_tims(sink, "font/st1", "Message font", data, size, 0, why, n);
}

const PeImpReader g_re2_font_ps1 = {
    .api = {PE_IMP_API_VERSION, sizeof(PeImpReader)},
    .game = "re2", .platform = "ps1", .format = "font",
    .version = 1, .produces = PE_IMP_PICTURES, .match = "COMMON/DATA/ST1_FONT.TIM",
    .tags = "card", .read = read_font
};

/* COMMON/DATA/CONFIG.TIM: the option screen's letters and pictures (CONFIG.C), an 8-bit 256 x 256 TIM
 * whose one palette row is the words' (CLUT 0x7F80). The pictures behind the pages take a second
 * palette (CLUT 0x7FC0), the 256 colours stored right after the TIM in the same file. Kept as one TIM
 * with both rows, palette 0 and palette 1: "config/ui". */
static int read_config(const uint8_t *data, uint32_t size, const char *path, PeImpSink *sink, char *why, size_t n) {
    (void)path;
    const uint32_t tim = pe_imp_tim_size(data, size);
    if (!tim || size < 20 || data[4] != 9 || (data[8] | data[9] << 8) != 12 + 2 * 256 || (data[16] | data[17] << 8) != 256 ||
        (data[18] | data[19] << 8) != 1) {
        snprintf(why, n, "CONFIG.TIM: not an 8-bit TIM with one palette row");
        return -1;
    }
    if (size < tim + 512)                                       /* no second palette: as stored */
        return pe_imp_emit_tims(sink, "config/ui", "Option screen", data, tim, 0, why, n);
    uint8_t *two = malloc((size_t)tim + 512);
    if (!two) { snprintf(why, n, "out of memory"); return -1; }
    const uint32_t clut_end = 8 + 12 + 512;
    memcpy(two, data, clut_end);
    memcpy(two + clut_end, data + tim, 512);                    /* the second row */
    memcpy(two + clut_end + 512, data + clut_end, tim - clut_end);
    const uint32_t len = 12 + 2 * 512;
    two[8] = (uint8_t)len, two[9] = (uint8_t)(len >> 8), two[10] = two[11] = 0;
    two[18] = 2, two[19] = 0;                                   /* two rows */
    const int r = pe_imp_emit_tims(sink, "config/ui", "Option screen", two, tim + 512, 0, why, n);
    free(two);
    return r;
}

const PeImpReader g_re2_config_ps1 = {
    .api = {PE_IMP_API_VERSION, sizeof(PeImpReader)},
    .game = "re2", .platform = "ps1", .format = "config-ui",
    .version = 1, .produces = PE_IMP_PICTURES, .match = "COMMON/DATA/CONFIG.TIM",
    .tags = "title", .read = read_config
};

/* COMMON/DATA/PADDU.TIM, PADDDSU.TIM and COLOR.TIM: the pictures CONFIG.C's Config_lrgb puts behind the
 * key config page (the digital pad, or the DUAL SHOCK when the pad is analog) and the monitor adjust
 * page. Despite the name each is 320 x 240 raw 15-bit pixels with no header (153,600 bytes, FILE_LOC.H):
 * "config/pad", "config/pad_ds" and "config/color", 16-bit TIMs. */
static int read_config_page(const uint8_t *data, uint32_t size, const char *path, PeImpSink *sink, char *why,
                            size_t n) {
    const char *base = path ? strrchr(path, '/') : NULL;
    base = base ? base + 1 : path ? path : "";
    if (!strncmp(base, "PADDDSU", 7))
        return pe_imp_emit_pix16(sink, "config/pad_ds", "Option screen: DUAL SHOCK", data, size, 320, 240, why, n);
    if (!strncmp(base, "PADDU", 5))
        return pe_imp_emit_pix16(sink, "config/pad", "Option screen: controller", data, size, 320, 240, why, n);
    return pe_imp_emit_pix16(sink, "config/color", "Option screen: monitor adjust", data, size, 320, 240, why, n);
}

const PeImpReader g_re2_config_pad_ps1 = {
    .api = {PE_IMP_API_VERSION, sizeof(PeImpReader)},
    .game = "re2", .platform = "ps1", .format = "config-pad",
    .version = 1, .produces = PE_IMP_PICTURES, .match = "COMMON/DATA/PADD*.TIM",
    .tags = "title", .read = read_config_page
};

const PeImpReader g_re2_config_color_ps1 = {
    .api = {PE_IMP_API_VERSION, sizeof(PeImpReader)},
    .game = "re2", .platform = "ps1", .format = "config-color",
    .version = 1, .produces = PE_IMP_PICTURES, .match = "COMMON/DATA/COLOR.TIM",
    .tags = "title", .read = read_config_page
};
