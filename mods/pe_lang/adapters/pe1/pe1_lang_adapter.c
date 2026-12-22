/* Parasite Eve 1 adapter for pe_lang: hooks PE1 text tables, room dialogue pages, VRAM font
 * page (0x140,0), CJK/extra letter cache, RTL/joining script, disc picture overlays, and
 * save-slot name sanitization. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common.h"
#include "pe1/pe_image.h"
#include "pe1/psyq_gpu.h"
#include "pe1/psyq_tim.h"
#include "pe1/resident_tables.h"
#include "pe1/textbox.h"
#include "pe1/text_render.h"
#include "pe1/menu_inventory.h"
#include "pe1/save.h"
#include "pe1/save_blob.h"
#include "pe1/mod_text.h"
#include "pe_hooks.h"
#include "pe_save.h"
#include "pe_game.h"
#include "pe_mod_host.h"
#include "pe_vram_api.h"
#include "../../pe_lang_adapter.h"
#include "../../pe_lang_font.h"
#include "../../pe_lang_cyrillic.h"
#include "../../pe_lang_cjk.h"
#include "../../pe_lang_pack.h"
#include "../../pe_lang_text_data.h"
#include "../../pe_lang_names.h"

#define MOD_ID "pe_lang"

extern const PeLangCodec g_pe1_lang_codec;
static const PeLangPack *(*s_active_fn)(void);
static const PeLangPack *active_pack(void) { return PE_JAPAN ? NULL : (s_active_fn ? s_active_fn() : NULL); }

static int on_text_lookup(void *ctx, void *user) {
    if (PE_JAPAN) return 0;                 /* the Japanese discs keep their own text (active_pack) */
    PeHookTextLookup *lookup = ctx;
    const unsigned char *text = pe_lang_pack_table(active_pack(), lookup->table, lookup->index);
    (void)user;
    if (lookup->table == 20) {
        /* A battle message: once per message shown, so the log says which ones a pack gave. */
        static unsigned logged;
        if (active_pack() && logged < 200 && ++logged)
            pe_mod_log(MOD_ID, "battle/%03u: %s", lookup->index, text ? "the pack's line" : "the game's English");
    }
    if (text && lookup->persistent) {
        /* IDs in the CJK dictionary belong to this pack, not to the save format.
         * Rename defaults must remain readable after switching/removing a pack. */
        for (const unsigned char *p = text; *p != 0xFF; ++p)
            if (Pe_ExtendedGlyph(p, NULL) || pe_lang_pack_has_letter(active_pack(), *p)) return 0;
    }
    if (lookup->table == 4 && lookup->index >= 0x73 && lookup->index <= 0x75 && active_pack()) {
        /* A name entry grid: its cells on codes a pack draws as its own letters stay empty, as in
         * English, so none of those codes shows or reaches a save (pe_lang_grid_blank). */
        static unsigned char grids[3][512];
        static const PeLangPack *logged;
        unsigned char *grid = grids[lookup->index - 0x73];
        const unsigned char *from = text ? text : *lookup->text;
        int blanked = from ? pe_lang_grid_blank(from, grid, sizeof grids[0]) : -1;
        if (blanked > 0) {
            text = grid;
            if (logged != active_pack()) {
                logged = active_pack();
                pe_mod_log(MOD_ID, "names: %s: %d name entry grid cells kept empty, as in English (sys/%03u)",
                           pe_lang_pack_label(active_pack()), blanked, lookup->index);
            }
        }
    }
    if (text) *lookup->text = (void *)text;
    return 0;
}

/* The bank the last box read from and its CRC32, measured once per room. */
#define MAX_BANK_BYTES 0x20000u
static const unsigned char *s_bank;
static uint32_t s_bank_crc;
static int s_bank_known;

static int on_text_page(void *ctx, void *user) {
    if (PE_JAPAN) return 0;                 /* the Japanese discs keep their own text (active_pack) */
    PeHookTextPage *box = ctx;
    const unsigned char *text;
    (void)user;
    if (!active_pack() || !box->bank) return 0;
    if (box->bank != s_bank) {
        size_t size = pe_lang_bank_size(box->bank, MAX_BANK_BYTES);
        s_bank = box->bank;
        s_bank_known = size != 0;
        s_bank_crc = s_bank_known ? pe_lang_crc32(box->bank, size) : 0;
    }
    if (s_bank_known && (text = pe_lang_pack_page(active_pack(), s_bank_crc, box->page)))
        *box->message = (unsigned char *)text;
    return 0;
}

/* ---- Latin Extended and opt-in Cyrillic glyphs ---- */

#define FONT_CODES 0xF1u                 /* single-byte glyph codes the box can draw: 0x00-0xF0 */
#define FONT_BYTES (128u * 256u)         /* the page's 4-bit pixels: 64 words x 256 rows */
static TextboxGlyphSpacing s_widths[FONT_CODES];
static int s_font_cyrillic;              /* installed only when the selected pack uses new Cyrillic cells */
static int s_font_added;                 /* the glyphs are in VRAM and their widths installed */
/* The page as the game uploaded it. The glyphs go only into a copy, and only while a pack is in
 * use: the empty cells they take are drawn by the game too (the rename grids), so with Game text
 * the font, widths and menu metrics must stay exactly the game's. */
static unsigned char s_font_original[FONT_BYTES];
static unsigned char s_metrics_original[FONT_CODES];
static int s_font_saved, s_metrics_saved;
static PeCjkCache s_cjk;
static const PeLangPack *s_font_pack;
static int s_cjk_warned;

/* The US dialogue font page: 4-bit, its image at VRAM 0x140,0 (64 x 256 words), its palette at
 * 0x140,0xFC (src/main/text/tables.c, g_FieldFontTextureState). */
static unsigned char *font_pixels(TimFile *tim) {
    if ((tim->flags & 7) != 0 || !(tim->flags & 8)) return NULL;
    TimBlock *clut = &tim->first_block;
    TimBlock *image = (TimBlock *)&clut->bytes[clut->header.length];
    const RECT *c = &clut->header.rect, *r = &image->header.rect;
    if (c->x != 0x140 || c->y != 0xFC || r->x != 0x140 || r->y != 0 || r->w != 64 || r->h != 256) return NULL;
    return (unsigned char *)image->header.pixels;
}

/* The widths of the new codes, for the dialogue box and for the menus. */
static void install_widths(void) {
    const PeLangPack *pack = active_pack();
    const unsigned letters = pack ? pack->letter_count : 0;
    unsigned char advance[78], *metrics;
    for (unsigned i = 0; i < 78; ++i) advance[i] = g_TextboxGlyphSpacing[i].right;
    /* The pack's own pictures of the game's letters bring their widths, with no left gap; letters
     * built on those take their widths from them. */
    for (unsigned k = 0; k < letters; ++k) {
        const unsigned char *r = pe_lang_pack_letter(pack, k);
        if (r[4] < 78 && pe_lang_letter_redraws(r)) advance[r[4]] = r[5];
    }
    memset(s_widths, 0, sizeof s_widths);
    memcpy(s_widths, g_TextboxGlyphSpacing, sizeof g_TextboxGlyphSpacing);
    for (unsigned i = 0; i < 78; ++i) s_widths[i].right = advance[i];
    for (unsigned k = 0; k < letters; ++k)
        if (pe_lang_letter_redraws(pe_lang_pack_letter(pack, k))) s_widths[pe_lang_pack_letter(pack, k)[4]].left = 0;
    for (unsigned k = 0; k < PE_LATIN_COUNT; ++k)
        s_widths[kPeLatinGlyphs[k].code].right = (u8)pe_lang_font_advance(&kPeLatinGlyphs[k], advance);
    if (s_font_cyrillic)
        for (unsigned k = 0; k < PE_CYRILLIC_COUNT; ++k)
            s_widths[kPeCyrillicGlyphs[k].code].right = kPeCyrillicGlyphs[k].advance;
    for (unsigned k = 0; k < letters; ++k)
        s_widths[pe_lang_pack_letter(pack, k)[4]].right = (u8)pe_lang_letter_advance(pe_lang_pack_letter(pack, k), advance);
    g_TextboxGlyphWidths = s_widths;
    g_TextboxGlyphCount = FONT_CODES;
    if (!g_ResidentDataPack.directory.glyphMetrics) return;     /* not loaded yet: next scene */
    metrics = &g_ResidentDataPack.bytes[g_ResidentDataPack.directory.glyphMetrics];
    if (!s_metrics_saved) memcpy(s_metrics_original, metrics, sizeof s_metrics_original);
    for (unsigned k = 0; k < letters; ++k) {                 /* the redrawn game letters first */
        const unsigned char *r = pe_lang_pack_letter(pack, k);
        if (r[4] < PE_LATIN_FIRST_CODE) metrics[r[4]] = pe_lang_letter_metric(r, metrics);
    }
    for (unsigned k = 0; k < PE_LATIN_COUNT; ++k)
        metrics[kPeLatinGlyphs[k].code] = pe_lang_font_metric(&kPeLatinGlyphs[k], metrics);
    if (s_font_cyrillic)
        for (unsigned k = 0; k < PE_CYRILLIC_COUNT; ++k)
            metrics[kPeCyrillicGlyphs[k].code] = (unsigned char)(kPeCyrillicGlyphs[k].advance << 4);
    for (unsigned k = 0; k < letters; ++k)
        metrics[pe_lang_pack_letter(pack, k)[4]] = pe_lang_letter_metric(pe_lang_pack_letter(pack, k), metrics);
    s_metrics_saved = 1;
}

/* The game's own widths and metrics back. */
static void remove_widths(void) {
    g_TextboxGlyphWidths = g_TextboxGlyphSpacing;
    g_TextboxGlyphCount = sizeof g_TextboxGlyphSpacing / sizeof *g_TextboxGlyphSpacing;
    if (s_metrics_saved && g_ResidentDataPack.directory.glyphMetrics) {
        unsigned char *metrics = &g_ResidentDataPack.bytes[g_ResidentDataPack.directory.glyphMetrics];
        memcpy(metrics, s_metrics_original, FONT_CODES);   /* a pack may redraw the game's letters too */
    }
    s_metrics_saved = 0;
}

/* Put the glyphs into `pixels` (the page on its way to VRAM, or a copy) when a pack is in use. */
static void add_glyphs(unsigned char *pixels) {
    const PeLangPack *pack = active_pack();
    const unsigned char *records = pack ? pack->data + pack->letters_offset : NULL;
    unsigned low = 0, redrawn = 0;
    /* First the pack's own pictures of the game's letters (they come first, by rising code), so the
     * accented letters made from the game's letters are made from them. */
    while (pack && low < pack->letter_count && records[low * PE_LANG_LETTER_SIZE + 4] < PE_LATIN_FIRST_CODE) ++low;
    int own = low ? pe_lang_letters_fill(records, low, pixels, 128, 256) : 0;
    int added = pe_lang_font_fill(pixels, 128, 256);
    s_font_cyrillic = pe_lang_pack_uses_glyphs(pack, PE_CYRILLIC_FIRST_CODE, PE_CYRILLIC_LAST_CODE);
    int extra = s_font_cyrillic ? pe_lang_cyrillic_fill(pixels, 128, 256) : 0;
    /* After the others: a table's letter takes over its code's cell. */
    own += pack && pack->letter_count > low
               ? pe_lang_letters_fill(records + low * PE_LANG_LETTER_SIZE, pack->letter_count - low, pixels, 128, 256) : 0;
    for (unsigned k = 0; pack && k < pack->letter_count; ++k) redrawn += pe_lang_letter_redraws(pe_lang_pack_letter(pack, k));
    if (!s_font_added && added + extra + own) {
        pe_mod_log(MOD_ID, "added %d Latin Extended, %d Cyrillic and %d of the pack's own letters to the dialogue font",
                   added, extra, own - (int)redrawn);
        if (redrawn)
            pe_mod_log(MOD_ID, "text: %s draws %u letters with its own pictures and widths", pack->name, redrawn);
    }
    added += extra + own;
    if (added) {
        s_font_added = 1;
        install_widths();
    }
}

static int on_tim_upload(void *ctx, void *user) {
    if (PE_JAPAN) return 0;                 /* the Japanese discs keep their own text (active_pack) */
    pe_lang_maybe_ask();
    unsigned char *pixels = font_pixels(ctx);
    (void)user;
    if (!pixels) return 0;
    memcpy(s_font_original, pixels, FONT_BYTES);
    s_font_saved = 1;
    s_font_added = 0;
    if (active_pack()) add_glyphs(pixels);
    s_font_pack = active_pack();
    pe_cjk_reset(&s_cjk, s_font_pack, s_font_original);
    s_cjk_warned = 0;
    return 0;
}

/* A new room can load its bank where the last one was: measure again. The resident pack can be
 * read again too, so the menu widths go back in. */
static int on_scene_start(void *ctx, void *user) {
    if (PE_JAPAN) return 0;                 /* the Japanese discs keep their own text (active_pack) */
    (void)ctx;
    (void)user;
    s_bank = NULL;
    if (s_font_added) install_widths();
    return 0;
}

static PeVramHold s_glyph_hold;
static void cjk_sync(void *user) { (void)user; DrawSync(0); }
static int cjk_upload(unsigned cell, const unsigned char *pixels, void *user) {
    (void)user;
    RECT r = {(short)(0x140 + cell%21*3), (short)(cell/21*12), 3, 12};
    /* LoadImage's source is word-aligned even when pack text has odd byte length. */
    unsigned int aligned[18];
    memcpy(aligned, pixels, sizeof aligned);
    /* T0-12: the glyph cache edits the game's font page in place (pe_vram_api.h): one claim for it */
    pe_vram_hold(&s_glyph_hold, MOD_ID, "glyph cache", 0x140, 0, 63, 256, PE_TEX_SCOPE_SESSION, PE_VRAM_PATCH);
    return LoadImage(&r, aligned);
}
static int on_text_glyph(void *ctx, void *user) {
    if (PE_JAPAN) return 0;                 /* the Japanese discs keep their own text (active_pack) */
    PeHookTextGlyph *g = ctx;
    unsigned id, cell = 0x2C; /* visible '?' if the frame exhausts its cache */
    const PeLangPack *pack = active_pack();
    (void)user;
    if (!pack || !Pe_ExtendedGlyph(g->text, &id) || id >= pack->cjk_count) return 0;
    g->bytes = 4; g->advance = 12;
    if (g->draw && (!s_font_saved || !pe_cjk_resolve(&s_cjk,id,&cell,cjk_sync,cjk_upload,NULL))) {
        if (!s_cjk_warned) {
            pe_mod_log(MOD_ID,"CJK glyph cache unavailable/full (%u eligible cells); showing ?",s_cjk.count);
            s_cjk_warned = 1;
        }
    }
    g->u = (unsigned char)(cell%21*12); g->v = (unsigned char)(cell/21*12);
    return 1;
}
/* What the log says about the text drawn with the pack in use, once each (the disc tests read
 * these): stretches and name letters in use, and each letter the pack lacks, which shows '?'. */
#define MISSING_LOGGED 32u
static const PeLangPack *s_text_logged;
static int s_stretch_logged, s_name_letter_logged;
static unsigned s_uncoded_logged;           /* a bit per PeTextStyle */
static unsigned s_missing[MISSING_LOGGED], s_missing_count;
static void text_log_follow(const PeLangPack *pack) {
    if (s_text_logged == pack) return;
    s_text_logged = pack;
    s_stretch_logged = s_name_letter_logged = 0;
    s_uncoded_logged = 0;
    s_missing_count = 0;
}
/* Each missing thing once: a letter (Unicode), a name letter (paged) or a stretch. */
static int missing_once(const PeLangPack *pack, unsigned key) {
    text_log_follow(pack);
    for (unsigned i = 0; i < s_missing_count; ++i)
        if (s_missing[i] == key) return 0;
    if (s_missing_count == MISSING_LOGGED) return 0;
    s_missing[s_missing_count++] = key;
    return 1;
}
static int letter_missing(const PeLangPack *pack, unsigned letter, unsigned paged) {
    if (!missing_once(pack, paged ? paged | 0x80000000u : letter)) return 0;
    if (paged) pe_mod_log(MOD_ID, "text: %s has no name letter %02X %02X; it shows '?'",
                          pack ? pack->name : "no pack chosen", 0xFAu + (paged >> 8), paged & 0xFFu);
    else pe_mod_log(MOD_ID, "text: %s has no letter U+%04X; it shows '?'", pack->name, letter);
    return 0;
}
/* A name letter no pack in use names (a name saved with another pack, or with no pack chosen):
 * '?', in menus as in dialogue, where the game's cell for that code is blank and the name would
 * vanish. Not FB 00 and the reserved numbers (FD 04, FE 04): the game's own menu text draws those,
 * and they keep the game's cell. */
static int name_letter_missing(PeHookTextLetter *l, const PeLangPack *pack) {
    unsigned page = l->paged >> 8, byte = l->paged & 0xFFu, id = (page - 1u) * 250u + byte;
    if (page < 1 || page > 4 || byte >= 0xFA || !id || PE_LANG_NAME_RESERVED(id)) return 0;
    letter_missing(pack, 0, l->paged);
    l->code = 0x2C;
    return 1;
}

/* The text renderer (pe1/text_render.h): a stretch's letters, and how a letter draws. The
 * renderer asks only for letters the game's English set lacks or a pack overrides. */
static int on_text_stretch(void *ctx, void *user) {
    if (PE_JAPAN) return 0;                 /* the Japanese discs keep their own text (active_pack) */
    PeHookTextStretch *s = ctx;
    unsigned count = 0;
    const PeLangPack *pack = active_pack();
    const uint32_t *letters = pe_lang_pack_stretch(pack, s->id, &count);
    (void)user;
    if (!letters) {
        if (pack && missing_once(pack, s->id | 0x40000000u))
            pe_mod_log(MOD_ID, "text: %s has no stretch %u", pack->name, s->id);
        return 0;
    }
    text_log_follow(pack);
    if (!s_stretch_logged) {
        s_stretch_logged = 1;
        pe_mod_log(MOD_ID, "text: %s's stretches in use (first: %u, %u letters)", pack->name, s->id, count);
    }
    s->letters = (const unsigned *)letters;
    s->count = count;
    return 1;
}
static int dictionary_index(const PeLangPack *pack, unsigned letter) {
    unsigned lo = 0, hi = pack->cjk_count;
    while (lo < hi) {
        unsigned mid = lo + (hi - lo) / 2, at = pack->cjk_offset + mid * 76;
        unsigned cp = pack->data[at] | pack->data[at+1] << 8 | pack->data[at+2] << 16 | (unsigned)pack->data[at+3] << 24;
        if (cp == letter) return (int)mid;
        if (cp < letter) lo = mid + 1; else hi = mid;
    }
    return -1;
}
/* How far the pen moves after the table's letter with no code `k` in the dialogue box, as
 * petext/letters.py measures it. */
static unsigned extra_advance(const PeLangPack *pack, unsigned k) {
    unsigned char advance[78];
    for (unsigned i = 0; i < 78; ++i) advance[i] = g_TextboxGlyphSpacing[i].right;
    return pe_lang_letter_advance(pe_lang_pack_extra(pack, k), advance);
}
/* Its menus' metrics byte (drawn width << 4 | first column), 0 before the game loads its own. */
static unsigned extra_metric(const PeLangPack *pack, unsigned k) {
    if (!g_ResidentDataPack.directory.glyphMetrics) return 0;
    return pe_lang_letter_metric(pe_lang_pack_extra(pack, k),
                                 &g_ResidentDataPack.bytes[g_ResidentDataPack.directory.glyphMetrics]);
}

/* Whether the pack in use reads right to left (from its language code), and which Unicode letter
 * its one-byte codes draw, for the renderer's right-to-left lines. */
static const PeLangPack *s_rtl_logged;
static int on_text_script(void *ctx, void *user) {
    if (PE_JAPAN) return 0;                 /* the Japanese discs keep their own text (active_pack) */
    PeHookTextScript *t = ctx;
    const PeLangPack *pack = active_pack();
    (void)user;
    if (!pack) return 0;
    t->rtl = pe_lang_code_rtl(pack->lang);
    if (t->rtl && s_rtl_logged != pack) {
        s_rtl_logged = pack;
        pe_mod_log(MOD_ID, "text: %s reads right to left (%s)", pack->name, pack->lang);
    }
    if (t->code < 0xF1) t->letter = (pack->unicode ? pack->unicode : kPeTextUnicode)[t->code];
    return 1;
}

static int on_text_letter(void *ctx, void *user) {
    if (PE_JAPAN) return 0;                 /* the Japanese discs keep their own text (active_pack) */
    PeHookTextLetter *l = ctx;
    const PeLangPack *pack = active_pack();
    const unsigned *codes;
    unsigned cell = 0x2C, metric = 0;
    int index;
    (void)user;
    if (!pack) return l->paged ? name_letter_missing(l, NULL) : 0;
    if (l->paged) {                              /* a two-byte name letter: its Unicode letter */
        int code;
        l->letter = pe_lang_pack_name_letter(pack, l->paged);
        if (!l->letter) return name_letter_missing(l, pack);
        text_log_follow(pack);
        if (l->draw && !s_name_letter_logged) {
            s_name_letter_logged = 1;
            pe_mod_log(MOD_ID, "text: name letters in use (first drawn: %02X %02X, U+%04X)", 0xFAu + (l->paged >> 8),
                       l->paged & 0xFFu, l->letter);
        }
        code = PeText_GameCode(l->letter);
        if (code >= 0) { l->code = code; return 1; }
    }
    /* a one-byte letter on the page: the pack's table, or the Latin Extended and Cyrillic set */
    codes = pack->unicode ? pack->unicode : kPeTextUnicode;
    for (unsigned code = 0x4D; code < 0xF1; ++code)
        if (codes[code] == l->letter && s_font_added) { l->code = (int)code; return 1; }
    /* a table letter with no code, made in the letter cache like a dictionary letter; menus cut it
     * as they cut the game's own letters: from its first inked column, its drawn width and a pixel */
    index = pe_lang_pack_extra_index(pack, l->letter);
    if (index >= 0) {
        unsigned first, width;
        if (PE_LANG_JOINING(l->letter) && pe_lang_letter_cut(pe_lang_pack_extra(pack, (unsigned)index), &first, &width)) {
            metric = width << 4 | first;            /* joined letters touch: cut to the strokes */
            l->advance = width + 1;
        } else if (l->style == PE_TEXT_MENU) {
            metric = extra_metric(pack, (unsigned)index);
            if ((metric & 15) >= 12 || !(metric >> 4)) metric = 0;
            l->advance = metric ? (metric >> 4) + 1 : 12;
        } else {
            l->advance = extra_advance(pack, (unsigned)index);
        }
        text_log_follow(pack);
        if (l->draw && !(s_uncoded_logged & 1u << l->style)) {
            s_uncoded_logged |= 1u << l->style;
            pe_mod_log(MOD_ID, "text: %s's letters with no code in use in %s (first drawn: U+%04X, advance %u)",
                       pack->name, l->style == PE_TEXT_MENU ? "menus" : "dialogue", l->letter,
                       l->advance);
        }
        index += (int)pack->cjk_count;
    } else {
        index = dictionary_index(pack, l->letter);
        if (index < 0) return PeText_GameCode(l->letter) < 0 ? letter_missing(pack, l->letter, 0) : 0;
        l->advance = pe_lang_pack_glyph_width(pack, (unsigned)index);
    }
    l->code = -1;
    if (l->draw && (!s_font_saved || !pe_cjk_resolve(&s_cjk, (unsigned)index, &cell, cjk_sync, cjk_upload, NULL))) {
        if (!s_cjk_warned) {
            pe_mod_log(MOD_ID, "letter cache unavailable/full (%u cells); showing ?", s_cjk.count);
            s_cjk_warned = 1;
        }
        cell = 0x2C;
        metric = 0;
    }
    l->u = (unsigned char)(cell % 21 * 12);
    l->v = (unsigned char)(cell / 21 * 12);
    if (metric) {                                /* the cut, kept inside the cell */
        unsigned first = metric & 15, width = metric >> 4;
        l->u = (unsigned char)(l->u + first);
        l->w = (unsigned char)(width < 12 - first ? width : 12 - first);
    }
    return 1;
}

/* The pack's pictures, as the sectors holding them are read. */
static const PeLangPack *s_pictures_logged;
static int on_disc_read(void *ctx, void *user) {
    pe_lang_maybe_ask();
    if (PE_JAPAN) return 0;                 /* the Japanese discs keep their own text (active_pack) */
    PeHookDiscRead *read = ctx;
    const PeLangPack *pack = active_pack();
    (void)user;
    if (!pack || !pack->pictures.count) return 0;
    unsigned applied = pe_lang_pictures_apply(&pack->pictures, read->sector, read->count, read->data);
    if (applied && s_pictures_logged != pack) {
        pe_mod_log(MOD_ID, "%s: its pictures are in use (%u pieces in the first read, sectors %u-%u)",
                   pack->name, applied, read->sector, read->sector + read->count - 1);
        s_pictures_logged = pack;
    }
    return 0;
}


/* ---- Names in the pack's letters, kept with the save (pe_lang_names.h) ----
 * The three name windows: Aya's name (metadata window 1), then the weapon's and armor's being
 * renamed. Each keeps room for its end byte: 13, 16 and 16 bytes. Metadata window 0 is never read
 * or written: the USA game leaves it unused and keeps the play time right after its 8 bytes. */
#define NAME_WINDOWS 3
static unsigned char *name_window(unsigned w) {
    return w == 0 ? g_SaveRuntimeState.windows.metadata[1].text : g_SaveRuntimeState.cursorMetadata[w - 1].text;
}
static const unsigned kNameRoom[NAME_WINDOWS] = {12, 15, 15};
static const char *const kNameWindow[NAME_WINDOWS] = {"Aya's name", "the weapon's name", "the armor's name"};
/* Each name in Unicode while the game runs; the save holds the window's bytes as they are. */
typedef struct KeptNames {
    uint8_t count[NAME_WINDOWS];             /* 0: nothing kept, the window's bytes are the name */
    uint32_t letters[NAME_WINDOWS][PE_LANG_NAME_MAX];
} KeptNames;
static KeptNames s_kept_names;
static int s_names_pending;

/* The window's name in Unicode, from `pack`'s letters, unless the window still holds what was put
 * there from the kept letters (a pack that lacks some shows '?', which must not replace them). */
static void names_capture(const PeLangPack *pack) {
    for (unsigned w = 0; w < NAME_WINDOWS; ++w) {
        unsigned char *window = name_window(w), expected[16];
        uint32_t letters[PE_LANG_NAME_MAX];
        int n;
        if (s_kept_names.count[w]) {
            pe_lang_name_encode(pack, s_kept_names.letters[w], s_kept_names.count[w], expected, kNameRoom[w]);
            if (pe_lang_name_same(window, expected, kNameRoom[w])) continue;
        }
        n = pe_lang_name_decode(pack, window, kNameRoom[w], letters);
        if (n < 0) continue;                 /* not a name the pack can read: left alone */
        s_kept_names.count[w] = (uint8_t)n;
        memcpy(s_kept_names.letters[w], letters, sizeof letters);
    }
}
/* The kept names into the windows, in `pack`'s letters. */
static void names_put(const PeLangPack *pack) {
    int changed = 0;
    for (unsigned w = 0; w < NAME_WINDOWS; ++w) {
        if (!s_kept_names.count[w]) continue;
        pe_lang_name_encode(pack, s_kept_names.letters[w], s_kept_names.count[w], name_window(w), kNameRoom[w]);
        changed = 1;
        pe_mod_log(MOD_ID, "names: %s put in %s's letters (%u letters)", kNameWindow[w],
                   pack ? pack->name : "the game's own text", s_kept_names.count[w]);
    }
    if (changed) Menu_CopyPromptCodes((u8 *)Save_GetActiveMetadataBuffer());   /* the dialogue's {name} */
}
/* Saving: the save's copy keeps the window's bytes, the pack in use's letters. Where that pack
 * lacks some of a name's letters (the window shows '?'), the copy gets the letters of a pack that
 * has them all, so the name comes back whole after a load. */
static int on_names_write(void *ctx, void *user) {
    if (PE_JAPAN) return 0;                 /* the Japanese discs keep their own text (active_pack) */
    unsigned char *block = ctx;
    const PeLangPack *pack = active_pack();
    unsigned pack_count = 0;
    const PeLangPack *packs = pe_lang_packs(&pack_count);
    (void)user;
    names_capture(pack);
    for (unsigned w = 0; w < NAME_WINDOWS; ++w) {
        unsigned char *copy = block + 0x100 + (name_window(w) - (unsigned char *)&g_SaveRuntimeState);
        int i = pe_lang_name_save_pack(packs, pack_count, pack, s_kept_names.letters[w], s_kept_names.count[w],
                                       kNameRoom[w]);
        if (i < 0) continue;                 /* the window's bytes as they are */
        pe_lang_name_encode(&packs[i], s_kept_names.letters[w], s_kept_names.count[w], copy, kNameRoom[w]);
        pe_mod_log(MOD_ID, "names: %s saved in %s's letters (%s lacks some)", kNameWindow[w],
                   pe_lang_pack_label(&packs[i]), pack ? pack->name : "the game's own text");
    }
    return 0;
}
static int on_names_read(void *ctx, void *user) {
    if (PE_JAPAN) return 0;                 /* the Japanese discs keep their own text (active_pack) */
    (void)ctx; (void)user;
    s_names_pending = 1;                     /* once the game has the save's windows */
    return 0;
}
static int on_names_new_game(void *ctx, void *user) {
    if (PE_JAPAN) return 0;                 /* the Japanese discs keep their own text (active_pack) */
    (void)ctx; (void)user;
    memset(&s_kept_names, 0, sizeof s_kept_names);
    return 0;
}
/* After a load: a name with two-byte letters is read with the pack that knows them all (the one
 * in use first), then shown in the pack in use's letters. */
static void names_frame(void) {
    const PeLangPack *pack = active_pack();
    unsigned pack_count = 0;
    const PeLangPack *packs = pe_lang_packs(&pack_count);
    int changed = 0;
    if (!s_names_pending) return;
    s_names_pending = 0;
    memset(&s_kept_names, 0, sizeof s_kept_names);
    for (unsigned w = 0; w < NAME_WINDOWS; ++w) {
        uint32_t letters[PE_LANG_NAME_MAX];
        unsigned count = 0;
        int found;
        if (!pe_lang_name_paged(name_window(w), kNameRoom[w])) continue;
        found = pe_lang_name_find_pack(packs, pack_count, (pack && packs) ? (int)(pack - packs) : -1, name_window(w),
                                       kNameRoom[w], letters, &count);
        if (found < 0) {
            pe_mod_log(MOD_ID, "names: %s has name letters no loaded pack knows; left as saved", kNameWindow[w]);
            continue;
        }
        s_kept_names.count[w] = (uint8_t)count;
        memcpy(s_kept_names.letters[w], letters, sizeof letters);
        pe_mod_log(MOD_ID, "names: %s read with %s's letters (%u letters)", kNameWindow[w],
                   pe_lang_pack_label(&packs[found]), count);
        if (&packs[found] != pack) changed = 1;
    }
    if (changed) names_put(pack);
}

static int on_cjk_frame(void *ctx, void *user) {
    if (PE_JAPAN) return 0;                 /* the Japanese discs keep their own text (active_pack) */
    (void)ctx; (void)user;
    names_frame();
    pe_cjk_frame(&s_cjk);
    return 0;
}


static const PeLangTablePrefix k_pe1_tables[] = {
    {4, "sys"}, {8, "item"}, {12, "desc"}, {16, "misc"}, {20, "battle"},
};

static void pe1_lang_init(const char *mod_id, const PeLangPack *(*active_fn)(void)) {
    s_active_fn = active_fn;
    pe_hook_add(PE_HOOK_TEXT_LOOKUP, on_text_lookup, NULL, PE_PRIORITY_EARLY, mod_id);
    pe_hook_add(PE_HOOK_TEXT_PAGE, on_text_page, NULL, PE_PRIORITY_EARLY, mod_id);
    pe_hook_add(PE_HOOK_SCENE_START, on_scene_start, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_TIM_UPLOAD, on_tim_upload, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_TEXT_GLYPH, on_text_glyph, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_TEXT_STRETCH, on_text_stretch, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_SAVE_WRITE, on_names_write, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_SAVE_READ, on_names_read, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_NEW_GAME, on_names_new_game, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_TEXT_LETTER, on_text_letter, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_TEXT_SCRIPT, on_text_script, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_FRAME_DRAWN, on_cjk_frame, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_DISC_READ, on_disc_read, NULL, PE_PRIORITY_NORMAL, mod_id);
}

static void pe1_lang_shutdown(void) {
    s_bank = NULL;
    if (s_font_added) {
        remove_widths();
        s_font_added = 0;
        s_font_cyrillic = 0;
    }
    s_font_saved = 0;
    s_font_pack = NULL;
    s_pictures_logged = NULL;
    s_text_logged = NULL;
    memset(&s_kept_names, 0, sizeof s_kept_names);
    s_names_pending = 0;
    pe_cjk_reset(&s_cjk, NULL, NULL);
    s_active_fn = NULL;
}

static int pe1_native_region_locked(void) { return PE_JAPAN; }

static const PeLangHost k_pe1_host = {
    "pe1",
    {12, 12, 21, 4, 1, 2, 241},
    k_pe1_tables,
    (unsigned)(sizeof k_pe1_tables / sizeof k_pe1_tables[0]),
    pe1_lang_init,
    pe1_lang_shutdown,
    NULL,
    NULL,
    pe1_native_region_locked,
};

void pe_lang_game_register_builtin(void) {
    pe_lang_game_register(&k_pe1_host, &g_pe1_lang_codec);
}
