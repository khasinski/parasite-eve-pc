#ifndef PE_RE_CONFIG_H
#define PE_RE_CONFIG_H
/* RE-Play's option screen, as RE2's (Bio2/prog/CONFIG.C, run from the title's Option row): a list of
 * five settings and Exit, each opening its own page.
 *
 *   KEY CONFIG      the control type, A, B or C (SaveData.Key_idx)
 *   VIBRATION       on or off (Sound_mode bit 0x80: set is off)
 *   SOUND           stereo or monaural, the BGM and SE volumes (0-100)
 *   MONITOR ADJUST  a picture to set the screen by
 *   RESET           "RESET THE GAME?" yes or no
 *
 * Its pages are drawn from CONFIG.TIM's glyphs at the places CONFIG.C puts them (pe_re2_config.h,
 * generated from the decompilation's tables). Without the imported picture the same words are drawn
 * in the host's text at those places. The moves, sounds, the cursor's pulse and held-key steps are
 * the game's; the code is RE-Play's. */
#include <stdint.h>

enum { PE_RE_CFG_MAIN = 0, PE_RE_CFG_KEY, PE_RE_CFG_VIBRATION, PE_RE_CFG_SOUND, PE_RE_CFG_MONITOR, PE_RE_CFG_RESET };
enum { PE_RE_CFG_SFX_MOVE = 1, PE_RE_CFG_SFX_CONFIRM = 2, PE_RE_CFG_SFX_CANCEL = 4 };
enum { PE_RE_CFG_OPEN = 0, PE_RE_CFG_DONE, PE_RE_CFG_RESET_GAME };

/* What the option screen sets, kept between runs (pe_re_config_encode). */
typedef struct PeReConfigSettings {
    uint8_t key_type;       /* 0 TYPE A, 1 TYPE B, 2 TYPE C */
    uint8_t vibration_off;  /* 1: VIBRATION OFF */
    uint8_t mono;           /* 1: MONAURAL */
    uint8_t bgm, se;        /* 0-100 (100 as RE2 starts) */
} PeReConfigSettings;

typedef struct PeReConfig {
    PeReConfigSettings set;
    int page;               /* PE_RE_CFG_MAIN .. PE_RE_CFG_RESET */
    int cur[6];             /* each page's cursor (the sprite it lights, as Cnf_cur) */
    int key;                /* the key page's type being chosen (Cnf_cdd) */
    int vib_off;            /* the vibration page's choice */
    unsigned held, prev;    /* the buttons (RE_TITLE_*) this frame and last */
    int wait;               /* frames until a held direction repeats (Key_wait) */
    int vol_steps, vol_step; /* volume steps taken while held, and the step (1, 10 past 9) */
    uint8_t kido;           /* frames since the cursor moved (Cnf_kido) */
    int pulse;              /* the lit sprite's brightness, 0x40-0x80 (B_rgb) */
    int16_t band_x[16];     /* the moving picture bands' x (pages' sprites 76-91) */
    unsigned frame;         /* frames shown (the bands move every second one) */
    int changed;            /* a setting was stored since the screen opened */
    /* CONFIG.C's Cnf_r_no (PE_RE_CFG_ST_*), the page it's going to (Cnf_mode_next), whether only the page
     * changes (Cnf_status 8), Cnf_fo_frame, and what it closes with */
    int state, next, part, out_frames, result;
    int16_t fade_kido;      /* the fade (Main.Fade[0]): its level, 0-0x7FFF, below 0 when over */
    int add;                /* and its step a frame */
    int fade_now;           /* drawn this frame: subtracted from each colour, 0-255, or -1 for none */
    int fade_part;          /* over the page's own rows only */
    int picture;            /* Cnf_lit: 0 PADDU, 1 COLOR, 2 PADDDSU */
} PeReConfig;

enum { PE_RE_CFG_ST_IN = 0, PE_RE_CFG_ST_MAIN, PE_RE_CFG_ST_OUT, PE_RE_CFG_ST_OUT_WAIT, PE_RE_CFG_ST_CLOSED,
       PE_RE_CFG_ST_PICTURE };

/* The settings RE2 starts with: type A, vibration on, stereo, both volumes 100. */
void pe_re_config_defaults(PeReConfigSettings *s);
/* Open on the list with the cursor on KEY CONFIG, fading in (Config_init's Fade_set). Moving between
 * the list and a page fades the page out and in (CONFIG.C's states 2, 3 and 0), and closing fades the
 * whole screen out first; presses are taken only between fades. */
void pe_re_config_open(PeReConfig *c, const PeReConfigSettings *s);
/* One frame (60 a second) with the buttons held (RE_TITLE_*): PE_RE_CFG_OPEN, or DONE once it has
 * backed out and faded (Exit, Circle on the list, Select anywhere), or RESET_GAME after Yes on the reset
 * page. The
 * sounds to play are in *sfx (PE_RE_CFG_SFX_*). Volume changes are in c->set at once. */
int pe_re_config_frame(PeReConfig *c, unsigned held, unsigned *sfx);

/* Draw the page into a 320 x 240 RGB24 picture (cleared to black first). `sheet` is CONFIG.TIM as
 * RGBA with its first palette, `sheet2` with its second (the picture bands); alpha 0 is clear, 128
 * marks a semi-transparent texel. Without the sheets, `text` draws each word at its place. */
typedef void (*PeReConfigText)(uint8_t *rgb24, int x, int y, const char *s, uint8_t r, uint8_t g, uint8_t b);
void pe_re_config_draw(const PeReConfig *c, uint8_t *rgb24, const uint8_t *sheet, const uint8_t *sheet2,
                       unsigned sheet_w, unsigned sheet_h, PeReConfigText text);

/* The same, standing KEY CONFIG and MONITOR ADJUST on their pictures (Config_lrgb): `pictures` holds
 * PADDU, COLOR and PADDDSU as 320 x 240 RGBA ("re2:config/pad", "config/color", "config/pad_ds"),
 * any of them NULL. */
void pe_re_config_draw_pictures(const PeReConfig *c, uint8_t *rgb24, const uint8_t *sheet, const uint8_t *sheet2,
                                unsigned sheet_w, unsigned sheet_h, const uint8_t *const pictures[3],
                                PeReConfigText text);

/* The words of a glyph run (Mojiretu), for the text fallback and tests; "" for a picture run. */
const char *pe_re_config_words(unsigned run, char *out, unsigned size);

/* Kept settings: 9 bytes ("RECF", version 1, then the five values). Decode: 0 on success. */
enum { PE_RE_CONFIG_BYTES = 9 };
void pe_re_config_encode(const PeReConfigSettings *s, uint8_t out[PE_RE_CONFIG_BYTES]);
int pe_re_config_decode(const uint8_t *in, unsigned size, PeReConfigSettings *s);

#endif
