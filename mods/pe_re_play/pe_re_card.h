#ifndef PE_RE_CARD_HEADER
#define PE_RE_CARD_HEADER
/* RE2's typewriter save screen (Bio2/prog/MEM_CARD.C, Card_mess_disp), drawn as one 320 x 240 picture:
 * the memory card background (COMMON/DATA/TYPE00.PIX) with RE2's font (COMMON/DATA/TEX.TIM)
 * written on it. The host shows the picture in place of its own card screen; the host's card flow
 * (which card, which file, writing, errors) is unchanged, only how it looks.
 *
 * Text positions are the decompilation's, and so are the glyph widths (MOJIDISP.C's msg_space), the
 * cursor (Print14's "&", which lands on the font's glyph 2), its blink, the panel brightened behind
 * the files (fade 3: an additive tile of Bg_kido, raised 3 a frame to 0x1E), the file names' colours
 * (CLUT rows 0x1E0 + 2 x colour, PE_RE_CARD_COLOURS) and the Original / Arrange mark that bobs over
 * the files while saving (Card_blink_head). */
#include <stdint.h>

#define PE_RE_CARD_W 320
#define PE_RE_CARD_H 240
#define PE_RE_CARD_FILES 15
#define PE_RE_CARD_COLOURS 5   /* Mess_print's colours: 0 white, 1 warnings, 2 Claire, 3 a full card, 4 Leon */

enum {
    PE_RE_CARD_EMPTY = 0,      /* "No Data" */
    PE_RE_CARD_REPLAY,         /* an RE-Play save: who and where */
    PE_RE_CARD_OTHER,          /* a save that isn't RE-Play's (can't be picked to save over) */
    PE_RE_CARD_UNUSABLE,       /* the host can't use this block */
};

typedef struct PeReCardFile {
    uint8_t state;             /* PE_RE_CARD_* */
    uint8_t player;            /* RE-Play save: 0 Leon, 1 Claire */
    char place[28];            /* RE-Play save: where it was made, ASCII */
    /* RE-Play's version 4 saves: what RE2's row shows (MEM_CARD.C Card_mess_disp) */
    uint8_t known;             /* 1: the three below are kept (else the row shows `place`) */
    uint8_t scenario_b;        /* STAT_SCENARIO_B: "LeonB", "ClaireB" */
    uint8_t area;              /* Save_area: the typewriter's place name (messages 43 on) */
    uint16_t count;            /* Save_cnt: saves made, shown as /NN/ */
    uint8_t easy;              /* STAT_EASY_MODE: the name in colour 0 */
} PeReCardFile;

typedef struct PeReCardView {
    int load;                  /* 0 saving, 1 loading */
    int port;                  /* -1: choosing a card (cursor 0, 1: card 1, 2; 2: don't save), else 0 or 1 */
    int cursor;                /* the row the cursor is on (the file number when port >= 0) */
    int top;                   /* the first file shown (5 at a time) */
    int busy;                  /* the card is being read or written */
    int blink;                 /* the scroll arrows' blink phase (on when 0) */
    int cursor_blink;          /* Blink_phase: the cursor shows when 0 (blink_cnt >> 4, reset on a move) */
    int panel;                 /* Bg_kido, 0 to 0x1E: how far the file panel is brightened */
    int mark;                  /* Card_blink_head: -1 none, 0 "Original", 1 "Arrange" */
    int mark_pulse;            /* Mark_pulse, 0 to 15: the mark sits a line lower from 8 */
    int full;                  /* no free block: "No Data" in colour 3 (Card_total_size 0x1E000) */
    PeReCardFile files[PE_RE_CARD_FILES];
} PeReCardView;

typedef struct PeReCardArt {
    uint16_t bg[PE_RE_CARD_W * PE_RE_CARD_H];   /* PS1 15-bit colours */
    uint8_t *font;             /* RGBA, alpha 0 = clear */
    unsigned font_w, font_h;
    uint8_t *colour[PE_RE_CARD_COLOURS];        /* the font in each colour (NULL: `font`), owned */
    uint8_t left[256], advance[256];            /* msg_space: drawn `left` further left, then `advance` */
} PeReCardArt;

/* 0, or -1 if the pictures aren't what RE2 uses (background 320 x 240; font 256 wide, at least 140
 * tall, with a blank where the space goes and something for each letter and digit: RE2's kanji pages
 * are the same size). The art keeps `font_rgba` (owned by the caller until pe_re_card_art_free). */
int pe_re_card_art_init(PeReCardArt *art, const uint8_t *bg_rgba, unsigned bg_w, unsigned bg_h,
                        uint8_t *font_rgba, unsigned font_w, unsigned font_h);
void pe_re_card_art_free(PeReCardArt *art);
/* The font drawn in colour `col` (its CLUT row), the size of the font; the art keeps it. 0, or -1. */
int pe_re_card_art_colour(PeReCardArt *art, int col, uint8_t *rgba, unsigned w, unsigned h);
/* The screen for `view` into `out` (PS1 15-bit colours, bit 15 set so black isn't clear). */
void pe_re_card_draw(const PeReCardArt *art, const PeReCardView *view, uint16_t out[PE_RE_CARD_W * PE_RE_CARD_H]);
/* RE2's glyph code for an ASCII character (0, a space, for any it doesn't have). */
uint8_t pe_re_card_code(char c);
/* The width of `text` in pixels, as RE2 measures a message (Mess_width). */
int pe_re_card_width(const PeReCardArt *art, const char *text);

#endif
