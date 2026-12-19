#include "pe_re_config.h"
#include "pe_re2_config.h"
#include "re_host.h"

#include <string.h>

/* The sprites of a page: k_re2_cnf_spr[first .. first + count). Pages 6 to 8 are the pictures behind
 * every page but KEY CONFIG and MONITOR ADJUST: page 6's eight still tiles and pages 7 and 8, bands
 * along the top and bottom moving right and left. */
#define SPRITES 92
#define BAND_FIRST 76
#define BAND_COUNT 16

enum { NORMAL = 0x80, LIGHT_RED, RED };                         /* colours besides the pulse */

/* Hold a direction: it acts on the press, again 12 frames later, then every 5 (Pad_rep_set 0x40C). */
enum { REPEAT_WAIT = 12, REPEAT_EVERY = 4 };

static const unsigned k_dirs = RE_TITLE_UP | RE_TITLE_DOWN | RE_TITLE_LEFT | RE_TITLE_RIGHT;

void pe_re_config_defaults(PeReConfigSettings *s) {
    memset(s, 0, sizeof *s);
    s->bgm = 100, s->se = 100;
}

void pe_re_config_open(PeReConfig *c, const PeReConfigSettings *s) {
    memset(c, 0, sizeof *c);
    if (s) c->set = *s;
    else pe_re_config_defaults(&c->set);
    c->pulse = 0x80;
    c->vol_step = 1;
    for (int i = 0; i < BAND_COUNT; i++) c->band_x[i] = k_re2_cnf_spr[BAND_FIRST + i].x;
    /* Config_init ends on Fade_set(0x200, -0x1800): a negative step starts the level at the step less
     * 0x8000, kept to 16 bits (0x6800), so the screen comes up from dark in five frames */
    c->state = PE_RE_CFG_ST_IN;
    c->fade_kido = (int16_t)(-0x1800 - 0x8000), c->add = -0x1800;
    c->fade_now = -1, c->fade_part = 0;
    c->picture = 2;
}

/* ---- the words ---- */

/* CONFIG.TIM's letters, as the runs spell them: glyphs 0-22 an alphabet without J, Q, X and Z, 34 a
 * J, 23-32 the digits, 33 a narrow gap, 35 the slash between two choices, 37 a question mark, 55 a
 * space. Glyphs 38 on are pictures and labels drawn as pictures. */
static char glyph_char(unsigned g) {
    static const char k_letters[] = "ABCDEFGHIKLMNOPRSTUVWXY";
    if (g < 23) return k_letters[g];
    if (g >= 23 && g <= 32) return (char)('0' + (g - 23));
    switch (g) {
    case 33: return ' ';
    case 34: return 'J';
    case 35: return '/';
    case 37: return '?';
    case 55: return ' ';
    default: return 0;
    }
}

static const uint8_t *run_start(unsigned run) {
    unsigned at = 0;
    for (unsigned n = 0; n < run && at < sizeof k_re2_cnf_runs; at++)
        if (k_re2_cnf_runs[at] == 0xFF) n++;
    return at < sizeof k_re2_cnf_runs ? &k_re2_cnf_runs[at] : NULL;
}

const char *pe_re_config_words(unsigned run, char *out, unsigned size) {
    unsigned n = 0;
    const uint8_t *g = run_start(run);
    if (size) out[0] = 0;
    for (; g && g < k_re2_cnf_runs + sizeof k_re2_cnf_runs && *g != 0xFF && n + 1 < size; g++) {
        const char ch = glyph_char(*g);
        if (!ch) { n = 0; break; }                              /* a picture: no words */
        out[n++] = ch;
    }
    while (n && out[n - 1] == ' ') n--;                         /* a gap after the last letter */
    if (size) out[n] = 0;
    return out;
}

/* ---- what each page shows ---- */

static int page_first(int page) { return k_re2_cnf_pages[page][0]; }

/* The colour a sprite draws in, or 0 when it isn't shown, for the page's state now. */
static int sprite_colour(const PeReConfig *c, int i) {
    const PeRe2CnfSprite *s = &k_re2_cnf_spr[i];
    const int page = s->page, at = i - (page <= PE_RE_CFG_RESET ? page_first(page) : 0);
    if (page > PE_RE_CFG_RESET)                                 /* the pictures behind */
        return c->page == PE_RE_CFG_KEY || c->page == PE_RE_CFG_MONITOR ? 0 : NORMAL;
    if (page != c->page) return 0;
    int colour = (s->flags & 1) ? ((s->flags & 4) ? LIGHT_RED : NORMAL) : 0;
    int lit = at == c->cur[page];
    switch (page) {
    case PE_RE_CFG_MAIN:
        /* the chosen type, sound and vibration beside their rows, in red */
        if (at >= 6 && at <= 8) colour = at - 6 == c->set.key_type ? RED : 0;
        if (at == 9 || at == 10) colour = (at == 10) == !!c->set.mono ? RED : 0;
        if (at == 11 || at == 12) colour = (at == 12) == !!c->set.vibration_off ? RED : 0;
        break;
    case PE_RE_CFG_KEY:
        if (at <= 2) colour = at == c->key ? LIGHT_RED : 0;     /* the type being chosen */
        else if (at >= 4 && at <= 7) {                          /* the arrows, pressed while held */
            const int left = at <= 5, pressed = !(at & 1);
            const int down = c->cur[page] != 3 && (c->held & (left ? RE_TITLE_LEFT : RE_TITLE_RIGHT));
            colour = pressed == !!down ? NORMAL : 0;
        } else if (at >= 8)
            colour = (k_re2_cnf_labels[c->key] >> (at - 8)) & 1 ? NORMAL : 0;
        break;
    case PE_RE_CFG_VIBRATION:
        if (at <= 1 && at == c->vib_off) colour = NORMAL;      /* the choice, plain; the other light red */
        break;
    case PE_RE_CFG_SOUND:
        if (at == 0 || at == 4) {                               /* STEREO, MONAURAL: the choice */
            lit = (at == 4) == !!c->set.mono && (c->cur[page] == 0 || c->cur[page] == 4);
            if ((at == 4) == !!c->set.mono && !lit) colour = NORMAL;
        }
        if (at == 5) colour = c->set.bgm ? 0 : NORMAL;          /* OFF in place of a volume of 0 */
        if (at == 6) colour = c->set.se ? 0 : NORMAL;
        if (at >= 7 && at <= 14) {                              /* the arrows */
            const int row = at <= 10 ? 1 : 2, left = ((at - 7) % 4) < 2, pressed = !((at - 7) & 1);
            const int down = c->cur[page] == row && (c->held & (left ? RE_TITLE_LEFT : RE_TITLE_RIGHT));
            colour = pressed == !!down ? NORMAL : 0;
        }
        break;
    default:
        break;
    }
    if (colour && lit && colour != RED) colour = c->pulse;      /* the cursor's pulse */
    return colour;
}

/* ---- moves ---- */

static void moved(PeReConfig *c, unsigned *sfx) {
    c->kido = 0, c->pulse = 0x80;
    *sfx |= PE_RE_CFG_SFX_MOVE;
}

static void go(PeReConfig *c, int page) {
    c->page = page;
    c->kido = 0, c->pulse = 0x80;
    switch (page) {
    case PE_RE_CFG_KEY: c->key = c->set.key_type, c->cur[page] = c->key; break;
    case PE_RE_CFG_VIBRATION: c->vib_off = c->set.vibration_off, c->cur[page] = c->vib_off; break;
    case PE_RE_CFG_SOUND:
        c->cur[page] = c->set.mono ? 4 : 0;
        c->vol_steps = 0, c->vol_step = 1;
        break;
    case PE_RE_CFG_MONITOR:
    case PE_RE_CFG_RESET: c->cur[page] = 0; break;
    default: break;
    }
}

/* Leaving a page for another: the fade out comes first (Cnf_r_no 2, Cnf_status 8), the page changes
 * once it's dark. */
static void leave(PeReConfig *c, int page) {
    c->next = page, c->part = 1, c->state = PE_RE_CFG_ST_OUT;
}

/* Closing the screen: a fade out over the whole picture first (Cnf_r_no 2 without Cnf_status 8). */
static int close_screen(PeReConfig *c, int result) {
    c->result = result, c->part = 0, c->state = PE_RE_CFG_ST_OUT;
    return PE_RE_CFG_OPEN;
}

static int volume(PeReConfig *c, uint8_t *v, int by, unsigned *sfx) {
    int to = *v + by;
    c->vol_steps++;
    if (to < 0 || to > 100) to = to < 0 ? 0 : 100;              /* past an end: there, without a sound */
    else *sfx |= PE_RE_CFG_SFX_MOVE;
    if (to != *v) c->changed = 1;
    *v = (uint8_t)to;
    return 1;
}

static int list_page(PeReConfig *c, unsigned trg, unsigned rep, unsigned *sfx) {
    int *cur = &c->cur[PE_RE_CFG_MAIN];
    if (trg & RE_TITLE_CIRCLE) { *sfx |= PE_RE_CFG_SFX_CANCEL; return close_screen(c, PE_RE_CFG_DONE); }
    if (trg & (RE_TITLE_CROSS | RE_TITLE_START)) {
        if (*cur == 5) { *sfx |= PE_RE_CFG_SFX_CANCEL; return close_screen(c, PE_RE_CFG_DONE); }
        *sfx |= PE_RE_CFG_SFX_CONFIRM;
        leave(c, *cur + 1);
        return PE_RE_CFG_OPEN;
    }
    if ((rep & RE_TITLE_UP) && *cur > 0) --*cur, moved(c, sfx);
    if ((rep & RE_TITLE_DOWN) && *cur < 5) ++*cur, moved(c, sfx);
    return PE_RE_CFG_OPEN;
}

static void key_page(PeReConfig *c, unsigned trg, unsigned rep, unsigned *sfx) {
    int *cur = &c->cur[PE_RE_CFG_KEY];
    if (trg & RE_TITLE_CIRCLE) { *sfx |= PE_RE_CFG_SFX_CANCEL; leave(c, PE_RE_CFG_MAIN); return; }
    if (trg & (RE_TITLE_CROSS | RE_TITLE_START)) {               /* kept wherever the cursor is */
        if (c->set.key_type != c->key) c->changed = 1;
        c->set.key_type = (uint8_t)c->key;
        *sfx |= PE_RE_CFG_SFX_CANCEL;                           /* the game backs out with its cancel sound */
        leave(c, PE_RE_CFG_MAIN);
        return;
    }
    if (rep & RE_TITLE_UP) {
        if (*cur == 3) moved(c, sfx);
        *cur = c->key;
    }
    if (rep & RE_TITLE_DOWN) {
        if (*cur != 3) moved(c, sfx);
        *cur = 3;
    }
    if (*cur != 3 && (rep & (RE_TITLE_LEFT | RE_TITLE_RIGHT))) {
        c->key = (c->key + ((rep & RE_TITLE_LEFT) ? 2 : 1)) % 3;  /* round the three */
        *cur = c->key;
        moved(c, sfx);
    }
}

static void vibration_page(PeReConfig *c, unsigned trg, unsigned rep, unsigned *sfx) {
    int *cur = &c->cur[PE_RE_CFG_VIBRATION];
    if (trg & RE_TITLE_CIRCLE) { *sfx |= PE_RE_CFG_SFX_CANCEL; leave(c, PE_RE_CFG_MAIN); return; }
    if (trg & (RE_TITLE_CROSS | RE_TITLE_START)) {               /* kept wherever the cursor is */
        if (c->set.vibration_off != c->vib_off) c->changed = 1;
        c->set.vibration_off = (uint8_t)c->vib_off;
        *sfx |= PE_RE_CFG_SFX_CONFIRM;
        leave(c, PE_RE_CFG_MAIN);
        return;
    }
    if ((rep & RE_TITLE_UP) && *cur == 2) *cur = c->vib_off, moved(c, sfx);
    if (rep & RE_TITLE_DOWN) {
        if (*cur != 2) moved(c, sfx);
        *cur = 2;
    }
    if (*cur != 2 && (rep & (RE_TITLE_LEFT | RE_TITLE_RIGHT))) {
        const int off = (rep & RE_TITLE_RIGHT) ? 1 : 0;         /* ON on the left, OFF on the right */
        if (off != c->vib_off) moved(c, sfx);
        c->vib_off = off, *cur = off;
    }
}

static void sound_page(PeReConfig *c, unsigned trg, unsigned rep, unsigned *sfx) {
    int *cur = &c->cur[PE_RE_CFG_SOUND];
    if ((trg & RE_TITLE_CIRCLE) || ((trg & (RE_TITLE_CROSS | RE_TITLE_START)) && *cur == 3)) {
        *sfx |= PE_RE_CFG_SFX_CANCEL;
        leave(c, PE_RE_CFG_MAIN);
        return;
    }
    if (trg & (RE_TITLE_CROSS | RE_TITLE_START)) return;
    if (c->held & (RE_TITLE_LEFT | RE_TITLE_RIGHT)) {
        if (c->vol_steps > 9) c->vol_steps--, c->vol_step = 10; /* after ten steps, ten at a time */
    } else {
        c->vol_step = 1, c->vol_steps = 0;
    }
    if (rep & RE_TITLE_UP) {
        if (*cur > 0 && *cur < 4) --*cur, moved(c, sfx);
        if (*cur == 0 && c->set.mono) *cur = 4;                 /* the row's cursor sits on the choice */
    }
    if (rep & RE_TITLE_DOWN) {
        if (*cur == 4) *cur = 1, moved(c, sfx);
        else if (*cur < 3) ++*cur, moved(c, sfx);
    }
    if (rep & (RE_TITLE_LEFT | RE_TITLE_RIGHT)) {
        const int right = (rep & RE_TITLE_RIGHT) != 0;
        if (*cur == 0 || *cur == 4) {                           /* STEREO left, MONAURAL right */
            if (c->set.mono != right) c->changed = 1;
            c->set.mono = (uint8_t)right;
            *cur = right ? 4 : 0;
            moved(c, sfx);
        } else if (*cur == 1 || *cur == 2) {
            volume(c, *cur == 1 ? &c->set.bgm : &c->set.se, right ? c->vol_step : -c->vol_step, sfx);
        }
    }
}

static int yes_no_page(PeReConfig *c, unsigned trg, unsigned rep, unsigned *sfx) {
    int *cur = &c->cur[PE_RE_CFG_RESET];
    if (trg & RE_TITLE_CIRCLE) { *sfx |= PE_RE_CFG_SFX_CANCEL; leave(c, PE_RE_CFG_MAIN); return PE_RE_CFG_OPEN; }
    if (trg & (RE_TITLE_CROSS | RE_TITLE_START)) {
        *sfx |= PE_RE_CFG_SFX_CONFIRM;
        if (*cur == 1) return close_screen(c, PE_RE_CFG_RESET_GAME);   /* YES */
        leave(c, PE_RE_CFG_MAIN);
        return PE_RE_CFG_OPEN;
    }
    if ((rep & RE_TITLE_UP) && *cur == 2) *cur = 0, moved(c, sfx);
    if (rep & RE_TITLE_DOWN) {
        if (*cur != 2) moved(c, sfx);
        *cur = 2;
    }
    if (*cur != 2 && (rep & (RE_TITLE_LEFT | RE_TITLE_RIGHT))) {
        const int to = (rep & RE_TITLE_LEFT) ? 1 : 0;           /* YES on the left, NO on the right */
        if (to != *cur) moved(c, sfx);
        *cur = to;
    }
    return PE_RE_CFG_OPEN;
}

/* One frame of the fade (MAIN.C System_trans on Main.Fade[0], set by Fade_set(0x200, ...)): while the
 * level is 0 or more, a tile of level >> 7 is subtracted from the picture, then the step is added; the
 * fade is over once the level goes below 0 (Fade_status). */
static void fade_step(PeReConfig *c) {
    c->fade_now = c->fade_kido >= 0 ? c->fade_kido >> 7 : -1;
    c->fade_kido = (int16_t)(c->fade_kido + c->add);
}

static int touches_picture(int page) { return page == PE_RE_CFG_KEY || page == PE_RE_CFG_MONITOR; }

/* CONFIG.C's states besides taking presses (Config_fade_in_wait, Config_fade_out_set,
 * Config_fade_out_wait, Config_exit, Config_lrgb), as RE-Play's own code. 1 while they hold the screen. */
static int fading(PeReConfig *c, int *closed) {
    switch (c->state) {
    case PE_RE_CFG_ST_IN:                                       /* in: then a level of 0 that stays */
        if (c->fade_kido < 0) c->fade_kido = 0, c->add = 0, c->part = 0, c->state = PE_RE_CFG_ST_MAIN;
        return 1;
    case PE_RE_CFG_ST_OUT:                                      /* out: set twice, from 0 */
        if (c->part) {                                          /* 0xC00: eleven frames to dark */
            c->add = 0xC00;
            c->fade_part = !touches_picture(c->next) && !touches_picture(c->page);
        } else {                                                /* closing: 0x1800, six frames */
            c->add = 0x1800, c->fade_part = 0;
        }
        c->fade_kido = 0;
        if (c->out_frames) c->out_frames = 0, c->state = PE_RE_CFG_ST_OUT_WAIT;
        else c->out_frames = 1;
        return 1;
    case PE_RE_CFG_ST_OUT_WAIT:
        if (c->fade_kido >= 0) return 1;
        if (!c->part) {                                         /* dark, and closed the next frame */
            c->fade_kido = 0x7FFF, c->add = 0, c->fade_part = 0;
            c->state = PE_RE_CFG_ST_CLOSED;
            return 1;
        }
        /* the new page, and back in from 0x7FFF by 0xC00; to or from a picture page over the whole
         * picture, through Config_lrgb's load when going to one */
        c->fade_part = !touches_picture(c->next) && !touches_picture(c->page);
        c->state = touches_picture(c->next) ? PE_RE_CFG_ST_PICTURE : PE_RE_CFG_ST_IN;
        if (c->next == PE_RE_CFG_MONITOR) c->picture = 1;
        else if (c->next == PE_RE_CFG_KEY) c->picture = 2;    /* a PC pad is analog: Pad_device_now 7 */
        c->fade_kido = 0x7FFF, c->add = -0xC00;
        go(c, c->next);
        return 1;
    case PE_RE_CFG_ST_PICTURE:
        c->state = PE_RE_CFG_ST_IN;
        return 1;
    case PE_RE_CFG_ST_CLOSED:
        *closed = c->result ? c->result : PE_RE_CFG_DONE;
        return 1;
    default:
        return 0;
    }
}

int pe_re_config_frame(PeReConfig *c, unsigned held, unsigned *sfx) {
    unsigned none = 0;
    if (!sfx) sfx = &none;
    *sfx = 0;
    const unsigned trg = held & ~c->prev;
    c->prev = c->held = held;
    unsigned rep = 0;                                           /* the held directions, when they act */
    if (trg & k_dirs) c->wait = REPEAT_WAIT, rep = held & k_dirs;
    else if (c->wait) { if (held & k_dirs) c->wait--; }
    else c->wait = REPEAT_EVERY, rep = held & k_dirs;

    /* the cursor's pulse: down 2 a frame for 32 frames, up for 32 */
    c->pulse += (c->kido & 0x20) ? 2 : -2;
    c->kido++;
    /* the bands move a pixel every second frame and come round again */
    if (++c->frame & 1)
        for (int i = 0; i < BAND_COUNT; i++) {
            if (k_re2_cnf_spr[BAND_FIRST + i].page == 7 && ++c->band_x[i] > 0x168) c->band_x[i] = -0x77;
            if (k_re2_cnf_spr[BAND_FIRST + i].page == 8 && --c->band_x[i] < -0x78) c->band_x[i] = 0x167;
        }

    int closed = PE_RE_CFG_OPEN, r = PE_RE_CFG_OPEN;
    if (fading(c, &closed)) {
        fade_step(c);
        return closed;
    }
    if (trg & RE_TITLE_SELECT) {
        *sfx |= PE_RE_CFG_SFX_CANCEL;
        r = close_screen(c, PE_RE_CFG_DONE);
        fade_step(c);
        return r;
    }
    switch (c->page) {
    case PE_RE_CFG_MAIN: r = list_page(c, trg, rep, sfx); break;
    case PE_RE_CFG_KEY: key_page(c, trg, rep, sfx); break;
    case PE_RE_CFG_VIBRATION: vibration_page(c, trg, rep, sfx); break;
    case PE_RE_CFG_SOUND: sound_page(c, trg, rep, sfx); break;
    case PE_RE_CFG_MONITOR:
        if (trg & (RE_TITLE_CROSS | RE_TITLE_START | RE_TITLE_CIRCLE)) {
            *sfx |= (trg & RE_TITLE_CIRCLE) ? PE_RE_CFG_SFX_CANCEL : PE_RE_CFG_SFX_CONFIRM;
            leave(c, PE_RE_CFG_MAIN);
        }
        break;
    case PE_RE_CFG_RESET: r = yes_no_page(c, trg, rep, sfx); break;
    default: break;
    }
    fade_step(c);
    return r;
}

/* ---- drawing ---- */

/* A texel scaled by a colour as the PlayStation does (0x80 leaves it as is); a semi-transparent
 * sprite mixes half and half with what's under it, only where the texel's STP bit is set (alpha 128). */
static void put(uint8_t *rgb24, int x, int y, const uint8_t *texel, const int tint[3], int blend) {
    if (x < 0 || y < 0 || x >= 320 || y >= 240 || !texel[3]) return;
    uint8_t *d = rgb24 + 3 * (y * 320 + x);
    for (int k = 0; k < 3; k++) {
        int v = texel[k] * tint[k] / 0x80;
        if (v > 255) v = 255;
        d[k] = (uint8_t)(blend && texel[3] < 255 ? (d[k] + v) / 2 : v);
    }
}

static int draw_glyph(uint8_t *rgb24, const uint8_t *sheet, unsigned sw, unsigned sh, unsigned glyph, int x, int y,
                      const int tint[3], int blend) {
    if (glyph >= 72) return x;
    const uint8_t *uv = k_re2_cnf_uv[glyph];
    for (int v = 0; v < uv[3]; v++)
        for (int u = 0; u < uv[2]; u++) {
            const unsigned su = uv[0] + u, sv = uv[1] + v;
            if (su < sw && sv < sh) put(rgb24, x + u, y + v, sheet + 4 * (sv * sw + su), tint, blend);
        }
    return x + uv[2];
}

static void draw_run(uint8_t *rgb24, const uint8_t *sheet, unsigned sw, unsigned sh, unsigned run, int x, int y,
                     const int tint[3], int blend) {
    for (const uint8_t *g = run_start(run); g && g < k_re2_cnf_runs + sizeof k_re2_cnf_runs && *g != 0xFF; g++)
        x = draw_glyph(rgb24, sheet, sw, sh, *g, x, y, tint, blend);
}

/* A sprite's colour as an rgb (Be_flg 1 grey 0x80, 5 light red, 0x40 red, the cursor's pulse) */
static void tint_of(int colour, int tint[3]) {
    if (colour == LIGHT_RED) tint[0] = 0xA0, tint[1] = 0x70, tint[2] = 0x70;
    else if (colour == RED) tint[0] = 0xFF, tint[1] = 0x58, tint[2] = 0x58;
    else tint[0] = tint[1] = tint[2] = colour;
}

static void draw_words(const PeReConfig *c, uint8_t *rgb24, const uint8_t *sheet, const uint8_t *sheet2,
                       unsigned sheet_w, unsigned sheet_h, PeReConfigText text);

void pe_re_config_draw(const PeReConfig *c, uint8_t *rgb24, const uint8_t *sheet, const uint8_t *sheet2,
                       unsigned sheet_w, unsigned sheet_h, PeReConfigText text) {
    pe_re_config_draw_pictures(c, rgb24, sheet, sheet2, sheet_w, sheet_h, NULL, text);
}

void pe_re_config_draw_pictures(const PeReConfig *c, uint8_t *rgb24, const uint8_t *sheet, const uint8_t *sheet2,
                                unsigned sheet_w, unsigned sheet_h, const uint8_t *const pictures[3],
                                PeReConfigText text) {
    memset(rgb24, 0, 320 * 240 * 3);
    /* KEY CONFIG and MONITOR ADJUST stand on Config_lrgb's picture (the DUAL SHOCK falls back to the pad) */
    if (pictures && touches_picture(c->page)) {
        const uint8_t *pic = pictures[c->picture];
        if (!pic && c->picture == 2) pic = pictures[0];
        if (pic)
            for (int i = 0; i < 320 * 240; i++)
                rgb24[3 * i] = pic[4 * i], rgb24[3 * i + 1] = pic[4 * i + 1], rgb24[3 * i + 2] = pic[4 * i + 2];
    }
    draw_words(c, rgb24, sheet, sheet2, sheet_w, sheet_h, text);
    /* the fade: a subtracting tile (semi-transparency 2) over the whole picture, or over the page's own
     * rows 48 to 190 (Fade_adjust's rect 0, 48, 320, 143) when only the page changes */
    if (c->fade_now <= 0) return;
    const int top = c->fade_part ? 48 : 0, rows = c->fade_part ? 143 : 240;
    for (int y = top; y < top + rows; y++)
        for (int x = 0; x < 320 * 3; x++) {
            uint8_t *d = rgb24 + y * 320 * 3 + x;
            *d = *d > c->fade_now ? (uint8_t)(*d - c->fade_now) : 0;
        }
}

static void draw_words(const PeReConfig *c, uint8_t *rgb24, const uint8_t *sheet, const uint8_t *sheet2,
                       unsigned sheet_w, unsigned sheet_h, PeReConfigText text) {
    const int have = sheet && sheet_w >= 256 && sheet_h >= 256;
    /* farther first: the pictures (depth 20), then the words (10; the arrows' second layer, 11, first) */
    for (int depth = 20; depth >= 10; depth--)
        for (int i = 0; i < SPRITES; i++) {
            const PeRe2CnfSprite *s = &k_re2_cnf_spr[i];
            if (s->depth != depth) continue;
            const int colour = sprite_colour(c, i);
            if (!colour) continue;
            const int x = i >= BAND_FIRST ? c->band_x[i - BAND_FIRST] : s->x;
            if (s->page > PE_RE_CFG_RESET) {                    /* the pictures: second palette, 0x60 */
                static const int k_dim[3] = {0x60, 0x60, 0x60};
                if (have && sheet2) draw_run(rgb24, sheet2, sheet_w, sheet_h, s->run, x, s->y, k_dim, 0);
                continue;
            }
            int tint[3];
            tint_of(colour, tint);
            if (have) {
                draw_run(rgb24, sheet, sheet_w, sheet_h, s->run, x, s->y, tint, colour == LIGHT_RED || colour == RED);
            } else if (text) {
                char words[32];
                if (!pe_re_config_words(s->run, words, sizeof words)[0]) continue;
                uint8_t rgb[3];
                for (int k = 0; k < 3; k++) rgb[k] = (uint8_t)(tint[k] * 0xC8 / 0x80 > 255 ? 255 : tint[k] * 0xC8 / 0x80);
                text(rgb24, x, s->y + 4, words, rgb[0], rgb[1], rgb[2]);
            }
        }
    if (c->page != PE_RE_CFG_SOUND) return;
    /* the volumes (Config_suuji): units, tens, hundreds right to left, the tens blank under 10 and
     * the hundreds under 100, nothing at 0 (OFF shows), in green 0x58A058 */
    static const int k_x[3] = {0xED, 0xDF, 0xD1}, k_green[3] = {0x58, 0xA0, 0x58};
    const int vols[2] = {c->set.bgm, c->set.se}, ys[2] = {0x6C, 0x83};
    for (int row = 0; row < 2; row++) {
        const int v = vols[row];
        if (!v) continue;
        const int digit[3] = {v % 10, v / 10 % 10, v / 100};
        for (int place = 0; place < 3; place++) {
            if ((place == 1 && v < 10) || (place == 2 && v < 100)) continue;
            if (have) draw_glyph(rgb24, sheet, sheet_w, sheet_h, 23 + digit[place], k_x[place], ys[row], k_green, 0);
            else if (text) {
                const char d[2] = {(char)('0' + digit[place]), 0};
                text(rgb24, k_x[place], ys[row] + 4, d, 0x8A, 0xFA, 0x8A);
            }
        }
    }
}

/* ---- kept settings ---- */

void pe_re_config_encode(const PeReConfigSettings *s, uint8_t out[PE_RE_CONFIG_BYTES]) {
    out[0] = 'R', out[1] = 'E', out[2] = 'C', out[3] = 'F', out[4] = 1;
    out[5] = s->key_type, out[6] = (uint8_t)(s->vibration_off | s->mono << 1), out[7] = s->bgm, out[8] = s->se;
}

int pe_re_config_decode(const uint8_t *in, unsigned size, PeReConfigSettings *s) {
    if (!in || size < PE_RE_CONFIG_BYTES || memcmp(in, "RECF", 4) || in[4] != 1 || in[5] > 2 || in[7] > 100 ||
        in[8] > 100 || in[6] > 3)
        return -1;
    s->key_type = in[5], s->vibration_off = in[6] & 1, s->mono = in[6] >> 1 & 1, s->bgm = in[7], s->se = in[8];
    return 0;
}
