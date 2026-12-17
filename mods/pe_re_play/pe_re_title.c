#include "pe_re_title.h"
#include "pe_re_music.h"
#include "pe_re_scd.h"
#include "pe_imp_logic.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { RGB24_BYTES = RE_TITLE_W * RE_TITLE_H * 3 };

/* Compact 5x7 uppercase/punctuation bitmap font (5 columns x 7 rows, bit 4 = left). */
static const uint8_t *glyph_5x7(char ch) {
    static const uint8_t k_blank[7] = {0, 0, 0, 0, 0, 0, 0};
    static const uint8_t k_A[7] = {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
    static const uint8_t k_B[7] = {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E};
    static const uint8_t k_C[7] = {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E};
    static const uint8_t k_D[7] = {0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C};
    static const uint8_t k_E[7] = {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F};
    static const uint8_t k_F[7] = {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10};
    static const uint8_t k_G[7] = {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F};
    static const uint8_t k_H[7] = {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
    static const uint8_t k_I[7] = {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E};
    static const uint8_t k_J[7] = {0x07, 0x02, 0x02, 0x02, 0x12, 0x12, 0x0C};
    static const uint8_t k_K[7] = {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11};
    static const uint8_t k_L[7] = {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F};
    static const uint8_t k_M[7] = {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11};
    static const uint8_t k_N[7] = {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11};
    static const uint8_t k_O[7] = {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E};
    static const uint8_t k_P[7] = {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10};
    static const uint8_t k_Q[7] = {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D};
    static const uint8_t k_R[7] = {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11};
    static const uint8_t k_S[7] = {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E};
    static const uint8_t k_T[7] = {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04};
    static const uint8_t k_U[7] = {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E};
    static const uint8_t k_V[7] = {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04};
    static const uint8_t k_W[7] = {0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11};
    static const uint8_t k_X[7] = {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11};
    static const uint8_t k_Y[7] = {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04};
    static const uint8_t k_Z[7] = {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F};
    static const uint8_t k_0[7] = {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E};
    static const uint8_t k_1[7] = {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E};
    static const uint8_t k_2[7] = {0x0E, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1F};
    static const uint8_t k_3[7] = {0x1E, 0x01, 0x01, 0x0E, 0x01, 0x01, 0x1E};
    static const uint8_t k_4[7] = {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02};
    static const uint8_t k_5[7] = {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E};
    static const uint8_t k_6[7] = {0x0E, 0x10, 0x1E, 0x11, 0x11, 0x11, 0x0E};
    static const uint8_t k_7[7] = {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08};
    static const uint8_t k_8[7] = {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E};
    static const uint8_t k_9[7] = {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C};
    static const uint8_t k_colon[7] = {0x00, 0x04, 0x04, 0x00, 0x04, 0x04, 0x00};
    static const uint8_t k_dash[7]  = {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00};
    static const uint8_t k_dot[7]   = {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C};
    static const uint8_t k_slash[7] = {0x01, 0x02, 0x02, 0x04, 0x08, 0x08, 0x10};
    static const uint8_t k_lt[7]    = {0x02, 0x06, 0x0E, 0x1E, 0x0E, 0x06, 0x02};
    static const uint8_t k_gt[7]    = {0x08, 0x0C, 0x0E, 0x0F, 0x0E, 0x0C, 0x08};
    static const uint8_t k_lbr[7]   = {0x0E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0E};
    static const uint8_t k_rbr[7]   = {0x0E, 0x02, 0x02, 0x02, 0x02, 0x02, 0x0E};
    static const uint8_t k_lp[7]    = {0x04, 0x08, 0x10, 0x10, 0x10, 0x08, 0x04};
    static const uint8_t k_rp[7]    = {0x04, 0x02, 0x01, 0x01, 0x01, 0x02, 0x04};
    static const uint8_t k_bullet[7]= {0x00, 0x00, 0x04, 0x0E, 0x04, 0x00, 0x00};

    const int u = toupper((unsigned char)ch);
    switch (u) {
        case 'A': return k_A; case 'B': return k_B; case 'C': return k_C; case 'D': return k_D;
        case 'E': return k_E; case 'F': return k_F; case 'G': return k_G; case 'H': return k_H;
        case 'I': return k_I; case 'J': return k_J; case 'K': return k_K; case 'L': return k_L;
        case 'M': return k_M; case 'N': return k_N; case 'O': return k_O; case 'P': return k_P;
        case 'Q': return k_Q; case 'R': return k_R; case 'S': return k_S; case 'T': return k_T;
        case 'U': return k_U; case 'V': return k_V; case 'W': return k_W; case 'X': return k_X;
        case 'Y': return k_Y; case 'Z': return k_Z;
        case '0': return k_0; case '1': return k_1; case '2': return k_2; case '3': return k_3;
        case '4': return k_4; case '5': return k_5; case '6': return k_6; case '7': return k_7;
        case '8': return k_8; case '9': return k_9;
        case ':': return k_colon; case '-': return k_dash; case '.': return k_dot;
        case '/': return k_slash; case '<': return k_lt; case '>': return k_gt;
        case '[': return k_lbr; case ']': return k_rbr; case '(': return k_lp;
        case ')': return k_rp; case '*': return k_bullet;
        default: return k_blank;
    }
}

static void put_px(uint8_t *buf, int x, int y, uint8_t r, uint8_t g, uint8_t b, int alpha) {
    if (x < 0 || x >= RE_TITLE_W || y < 0 || y >= RE_TITLE_H || alpha <= 0) return;
    uint8_t *p = buf + (y * RE_TITLE_W + x) * 3;
    if (alpha >= 255) {
        p[0] = r; p[1] = g; p[2] = b;
    } else {
        const int inv = 255 - alpha;
        p[0] = (uint8_t)((p[0] * inv + r * alpha) / 255);
        p[1] = (uint8_t)((p[1] * inv + g * alpha) / 255);
        p[2] = (uint8_t)((p[2] * inv + b * alpha) / 255);
    }
}

static void fill_rect(uint8_t *buf, int x0, int y0, int w, int h,
                      uint8_t r, uint8_t g, uint8_t b, int alpha) {
    for (int y = y0; y < y0 + h; ++y)
        for (int x = x0; x < x0 + w; ++x)
            put_px(buf, x, y, r, g, b, alpha);
}

static void draw_glow_bar(uint8_t *buf, int cx, int y0, int half_w, int h,
                          const uint8_t col[3], int max_alpha) {
    for (int y = 0; y < h; ++y) {
        const int dy = (y * 2 + 1) - h;
        const int vy = 255 - (dy * dy * 200) / (h * h + 1);
        for (int dx = -half_w; dx <= half_w; ++dx) {
            const int vx = 255 - (dx * dx * 255) / (half_w * half_w + 1);
            const int a = (max_alpha * vx * vy) / (255 * 255);
            if (a > 4) put_px(buf, cx + dx, y0 + y, col[0], col[1], col[2], a);
        }
    }
}

static int text_width(const char *s, int scale) {
    const int len = (int)strlen(s);
    return len > 0 ? len * 6 * scale - scale : 0;
}

static void draw_text(uint8_t *buf, int x, int y, const char *s, int scale,
                      uint8_t r, uint8_t g, uint8_t b, int alpha) {
    for (; *s; ++s, x += 6 * scale) {
        const uint8_t *gdata = glyph_5x7(*s);
        for (int row = 0; row < 7; ++row) {
            for (int col = 0; col < 5; ++col) {
                if (!(gdata[row] & (0x10u >> col))) continue;
                for (int sy = 0; sy < scale; ++sy) {
                    for (int sx = 0; sx < scale; ++sx) {
                        put_px(buf, x + col * scale + sx + 1, y + row * scale + sy + 1, 0, 0, 0, alpha * 3 / 4);
                        put_px(buf, x + col * scale + sx, y + row * scale + sy, r, g, b, alpha);
                    }
                }
            }
        }
    }
}

static void draw_text_centered(uint8_t *buf, int cx, int y, const char *s, int scale,
                               uint8_t r, uint8_t g, uint8_t b, int alpha) {
    draw_text(buf, cx - text_width(s, scale) / 2, y, s, scale, r, g, b, alpha);
}

static int ensure_buffers(PeReTitle *t) {
    if (!t->native_snap) t->native_snap = calloc(1, RGB24_BYTES);
    if (!t->re_backdrop) t->re_backdrop = calloc(1, RGB24_BYTES);
    if (!t->frame_buf) t->frame_buf = calloc(1, RGB24_BYTES);
    return t->native_snap && t->re_backdrop && t->frame_buf;
}

/* A game's own sound for `kind`, as it plays it: the effect's waves from its bank's table (SND.C
 * Snd_se_stad). 0 when the game has no table or the store doesn't hold it (an older import). */
static int play_table_sfx(PeReTitle *t, const ReTitleGameDesc *g, int kind) {
    if (!g->sfx_table || !t->store) return 0;
    if (t->sfx_table_game != t->active_game) {
        free(t->sfx_table);
        t->sfx_table = NULL;
        t->sfx_table_game = t->active_game;
        PeImpRoomLogic *l = NULL;
        char why[160] = "";
        if (!pe_imp_catalog_roomlogic(t->store, g->sfx_table, &l, why, sizeof why)) t->sfx_table = l;
        else free(l);
    }
    if (!t->sfx_table) return 0;
    const unsigned se = kind == RE_TITLE_SFX_CONFIRM ? g->se_confirm : kind == RE_TITLE_SFX_CANCEL ? g->se_cancel
                      : kind == RE_TITLE_SFX_START ? g->se_start : g->se_move;
    uint32_t el = 0, vl = 0;
    const uint8_t *edt = pe_imp_logic_section(t->sfx_table, PE_IMP_SOUND_EDT0, NULL, &el);
    const uint8_t *vh = pe_imp_logic_section(t->sfx_table, PE_IMP_SOUND_VAB0, NULL, &vl);
    uint8_t waves[8];
    const unsigned n = pe_re_se_waves(edt, el, se, vh, vl, waves);
    const char *colon = strchr(g->sfx_table, ':'), *bank = strrchr(g->sfx_table, '/');
    if (!n || !colon || !bank) return 0;
    for (unsigned k = 0; k < n; k++) {                   /* "re2:soundtable/core11" -> "re2:sound/core11/waveNN" */
        char id[64];
        snprintf(id, sizeof id, "%.*s:sound/%s/wave%02u", (int)(colon - g->sfx_table), g->sfx_table, bank + 1,
                 (unsigned)waves[k]);
        pe_re_music_sfx(id);
    }
    return 1;
}

static void play_sfx(PeReTitle *t, const ReHost *host, int kind) {
    if (t && t->active_game > 0 && t->active_game < t->game_count) {
        const ReTitleGameDesc *g = &t->games[t->active_game];
        if (play_table_sfx(t, g, kind)) return;
        const char *id = (kind == RE_TITLE_SFX_CONFIRM || kind == RE_TITLE_SFX_START) ? g->sfx_confirm
                       : (kind == RE_TITLE_SFX_CANCEL)  ? g->sfx_cancel
                       : g->sfx_move;
        if (id && *id) {
            pe_re_music_sfx(id);
            return;
        }
    }
    if (host && RE_HOST_HAS(host, title_sfx)) host->title_sfx(kind == RE_TITLE_SFX_START ? RE_TITLE_SFX_CONFIRM : kind);
}

static void stop_title_music(PeReTitle *t) {
    if (t->music_active) {
        pe_re_music_stop();
        t->music_active = 0;
    }
}

static void update_title_music(PeReTitle *t) {
    if (t->active_game > 0 && t->active_game < t->game_count) {
        const char *bgm = t->games[t->active_game].title_bgm;
        if (bgm && *bgm) {
            if (t->state == RE_TITLE_STATE_RE_MENU || t->state == RE_TITLE_STATE_RE_SUBMENU ||
                t->state == RE_TITLE_STATE_BROWSE_SWITCHER) {
                pe_re_music_title(bgm);
                pe_re_music_title_gain(1.0f);
                t->music_active = 1;
                return;
            }
            if (t->state == RE_TITLE_STATE_TRANSITION) {
                if (!t->trans_swapped) {
                    /* Departing an RE title: ramp outgoing BGM down cleanly to 0. */
                    float g = 1.0f - (float)t->trans_ms / (float)RE_TITLE_TRANS_DEPART_MS;
                    pe_re_music_title(bgm);
                    pe_re_music_title_gain(g);
                    t->music_active = 1;
                    return;
                }
                if (t->trans_ms >= RE_TITLE_TRANS_SWAP_MS) {
                    /* Arriving on an RE title: ramp incoming BGM up from 0 -> 1. */
                    const float span = (float)(RE_TITLE_TRANS_TOTAL_MS - RE_TITLE_TRANS_SWAP_MS);
                    float g = (float)(t->trans_ms - RE_TITLE_TRANS_SWAP_MS) / (span > 0.0f ? span : 1.0f);
                    pe_re_music_title(bgm);
                    pe_re_music_title_gain(g);
                    t->music_active = 1;
                    return;
                }
            }
        }
    }
    stop_title_music(t);
}

static void fill_fallback_backdrop(uint8_t *dst, const uint8_t accent[3]) {
    for (int y = 0; y < RE_TITLE_H; ++y) {
        const int dy = y - 84;
        for (int x = 0; x < RE_TITLE_W; ++x) {
            const int dx = (x - 160) / 2;
            const int d2 = dx * dx + dy * dy;
            int glow = 160 - d2 / 36;
            if (glow < 0) glow = 0;
            uint8_t *p = dst + (y * RE_TITLE_W + x) * 3;
            p[0] = (uint8_t)((accent[0] * glow) / 380);
            p[1] = (uint8_t)((accent[1] * glow) / 380);
            p[2] = (uint8_t)((accent[2] * glow) / 380);
        }
    }
}

static void blit_rgba_rect(uint8_t *dst_rgb24, int dst_x, int dst_y,
                           const uint8_t *src_rgba, unsigned src_w, unsigned src_h,
                           int sx, int sy, int sw, int sh, int dim_pct) {
    if (!src_rgba || sw <= 0 || sh <= 0) return;
    for (int y = 0; y < sh; ++y) {
        const int py = sy + y;
        const int dy = dst_y + y;
        if (py < 0 || py >= (int)src_h || dy < 0 || dy >= RE_TITLE_H) continue;
        for (int x = 0; x < sw; ++x) {
            const int px = sx + x;
            const int dx = dst_x + x;
            if (px < 0 || px >= (int)src_w || dx < 0 || dx >= RE_TITLE_W) continue;
            const uint8_t *sp = src_rgba + ((size_t)py * src_w + (size_t)px) * 4u;
            if (sp[3] == 0) continue;
            uint8_t *dp = dst_rgb24 + ((size_t)dy * RE_TITLE_W + (size_t)dx) * 3u;
            dp[0] = (uint8_t)((sp[0] * dim_pct) / 100);
            dp[1] = (uint8_t)((sp[1] * dim_pct) / 100);
            dp[2] = (uint8_t)((sp[2] * dim_pct) / 100);
        }
    }
}

static void clear_ui_sheets(PeReTitle *t) {
    free(t->ui_pal0);
    free(t->ui_pal1);
    t->ui_pal0 = NULL;
    t->ui_pal1 = NULL;
    t->ui_w = t->ui_h = 0;
    t->ui_game = -1;
}

static void ensure_re_backdrop(PeReTitle *t, const ReHost *host, int game_idx) {
    if (game_idx <= 0 || game_idx >= t->game_count || !ensure_buffers(t)) return;
    if (t->re_backdrop_valid && t->re_backdrop_game == game_idx && t->re_backdrop_alt == t->backdrop_alt) return;
    const ReTitleGameDesc *g = &t->games[game_idx];
    int ok = 0;

    /* Load native UI sheet (e.g. RE2 TMOJI.TIM) once per game if imported. */
    if (t->ui_game != game_idx) {
        clear_ui_sheets(t);
        t->ui_game = game_idx;
        if (g->title_ui_pic && host && RE_HOST_HAS(host, title_picture)) {
            unsigned w0 = 0, h0 = 0, w1 = 0, h1 = 0;
            if (host->title_picture(g->title_ui_pic, 0, &t->ui_pal0, &w0, &h0)) {
                t->ui_w = w0;
                t->ui_h = h0;
                if (!host->title_picture(g->title_ui_pic, 1, &t->ui_pal1, &w1, &h1) || w1 != w0 || h1 != h0) {
                    free(t->ui_pal1);
                    t->ui_pal1 = NULL;
                }
            }
        }
    }

    /* Mode 0: prefer native 320x240 TIM backdrop (e.g. RE2 G-Virus Eye TIT_BG.TIM). */
    if (t->backdrop_alt == 0 && g->title_bg_pic && host && RE_HOST_HAS(host, title_picture)) {
        uint8_t *rgba = NULL;
        unsigned w = 0, h = 0;
        if (host->title_picture(g->title_bg_pic, 0, &rgba, &w, &h) && rgba && w > 0 && h > 0) {
            for (int y = 0; y < RE_TITLE_H; ++y) {
                const unsigned sy = (unsigned)y * h / RE_TITLE_H;
                for (int x = 0; x < RE_TITLE_W; ++x) {
                    const unsigned sx = (unsigned)x * w / RE_TITLE_W;
                    const uint8_t *sp = rgba + ((size_t)sy * w + sx) * 4u;
                    uint8_t *dp = t->re_backdrop + ((size_t)y * RE_TITLE_W + (size_t)x) * 3u;
                    dp[0] = sp[0];
                    dp[1] = sp[1];
                    dp[2] = sp[2];
                }
            }
            free(rgba);
            ok = 1;
        }
    }

    if (!ok) {
        const int use_alt = (g->title_bg_pic ? (t->backdrop_alt == 2) : (t->backdrop_alt == 1));
        const char *mov = (use_alt && g->backdrop_alt) ? g->backdrop_alt : g->backdrop_mov;
        if (mov && host && RE_HOST_HAS(host, title_movie_frame)) {
            ok = host->title_movie_frame(mov, g->backdrop_frame, t->re_backdrop);
        }
    }
    if (!ok) {
        fill_fallback_backdrop(t->re_backdrop, g->accent);
    }
    t->re_backdrop_valid = 1;
    t->re_backdrop_game = game_idx;
    t->re_backdrop_alt = t->backdrop_alt;
}

static void draw_channel_bar(PeReTitle *t, uint8_t *buf, int browsing) {
    if (t->game_count <= 1) return;
    const int shown_idx = browsing ? t->browse_game : t->active_game;
    const ReTitleGameDesc *g = &t->games[shown_idx];
    fill_rect(buf, 0, RE_TITLE_BAR_Y, RE_TITLE_W, RE_TITLE_BAR_H, 6, 8, 12, 255);
    fill_rect(buf, 20, RE_TITLE_BAR_Y, RE_TITLE_W - 40, 1,
              g->accent[0], g->accent[1], g->accent[2], browsing ? 220 : 95);

    char line[96];
    if (browsing) {
        snprintf(line, sizeof line, "<  [ %s ]  >", g->label);
        draw_text_centered(buf, 160, RE_TITLE_BAR_Y + 3, line, 1, 255, 255, 255, 255);
        const char *hint = (t->browse_game == t->active_game)
            ? "LEFT/RIGHT: BROWSE   CIRCLE: BACK"
            : "CROSS: SWITCH   CIRCLE: CANCEL";
        draw_text_centered(buf, 160, RE_TITLE_BAR_Y + 13, hint, 1,
                           g->accent[0], g->accent[1], g->accent[2], 235);
    } else {
        snprintf(line, sizeof line, "<  %s  >", g->label);
        draw_text_centered(buf, 160, RE_TITLE_BAR_Y + 8, line, 1,
                           g->accent[0], g->accent[1], g->accent[2], 180);
    }
}

/* The RE2 title's own menu (TITLE.C Moji_SelectMode, Moji_mode_disp, Moji_Game_mode), its cells as
 * Moji_work_tbl has them: screen x and y, then the strip in the menu sheet (TMOJI.TIM: texture page
 * 0x08 starts at the sheet's left edge; u, v, width; 16 high). Each is drawn twice, the second a line
 * lower, both added to the picture (semi-transparent, B + F). The lit entry uses the sheet's second
 * palette and pulses (Title_disp_flicker); the rest the first. */
typedef struct { int16_t x, y; uint8_t u, v; uint16_t w; const char *text; } ReTitleCell;
static const ReTitleCell k_rows[4] = {
    {33, 132, 0, 0x20, 256, "LOAD GAME"}, {32, 148, 0, 0x10, 256, "NEW GAME"},
    {32, 164, 0, 0x70, 256, "ARRANGE"}, {32, 180, 0, 0x30, 256, "OPTION"}};
static const ReTitleCell k_level[3] = {                    /* cells 8, 10, 12: normal, easy; exit */
    {40, 152, 0, 0x90, 128, "NORMAL"}, {168, 152, 0x80, 0x90, 128, "EASY"}, {32, 172, 0, 0xB0, 256, "EXIT"}};
static const ReTitleCell k_arrange[2] = {                  /* cells 14, 16 */
    {32, 152, 0, 0x80, 256, "ARRANGE GAME"}, {32, 172, 0, 0xB0, 256, "EXIT"}};
static const int k_slide[4] = {0, 0x14, 0x21, 0};          /* Moji_SelectMode's Dis for the row a submenu opens */
/* RE-Play's Continue (the last room's checkpoint), a row under RE2's four in the same 16-line step. RE2
 * has no such row, so no strip in the sheet: its word is drawn in the font. */
static const ReTitleCell k_continue = {32, 196, 0, 0, 256, "CONTINUE"};

static int native_rows(const PeReTitle *t) {
    const ReTitleGameDesc *g = &t->games[t->active_game];
    return g->playable && t->resume.has_continue ? 5 : 4;
}

static void draw_text_cell(uint8_t *buf, const ReTitleCell *c, int lit, int pct) {
    const int v = (lit ? 255 : 190) * (pct > 100 ? 100 : pct) / 100;
    draw_text_centered(buf, c->x + c->w / 2, c->y + 4, c->text, 1, (uint8_t)v, (uint8_t)v, (uint8_t)v, 255);
}

static void add_rgba_rect(uint8_t *dst, int dst_x, int dst_y, const uint8_t *src, unsigned src_w, unsigned src_h,
                          int sx, int sy, int sw, int sh, int pct) {
    if (!src || sw <= 0 || sh <= 0 || pct <= 0) return;
    for (int y = 0; y < sh; ++y) {
        const int py = sy + y, dy = dst_y + y;
        if (py < 0 || py >= (int)src_h || dy < 0 || dy >= RE_TITLE_H) continue;
        for (int x = 0; x < sw; ++x) {
            const int px = sx + x, dx = dst_x + x;
            if (px < 0 || px >= (int)src_w || dx < 0 || dx >= RE_TITLE_W) continue;
            const uint8_t *sp = src + ((size_t)py * src_w + (size_t)px) * 4u;
            if (sp[3] == 0) continue;
            uint8_t *dp = dst + ((size_t)dy * RE_TITLE_W + (size_t)dx) * 3u;
            for (int c = 0; c < 3; ++c) {
                const int v = dp[c] + sp[c] * pct / 100;
                dp[c] = (uint8_t)(v > 255 ? 255 : v);
            }
        }
    }
}

/* 0..100: how far the open submenu has slid in */
static int slide_pct(const PeReTitle *t) {
    if (t->state != RE_TITLE_STATE_RE_SUBMENU) return 0;
    const int p = (int)(t->slide_ms >= RE_TITLE_SLIDE_MS ? 100 : t->slide_ms * 100 / RE_TITLE_SLIDE_MS);
    return t->slide_dir < 0 ? 100 - p : p;
}

/* Title_disp_flicker: Disp_cnt runs 0..0x32 and back by 2 a frame; the lit entry's brightness is
 * 0x80 + Disp_cnt, as a percentage of plain */
static int flicker_pct(const PeReTitle *t) {
    const unsigned f = (t->flicker_ms * 60u / 1000u) % 50u;
    const unsigned cnt = 2u * (f < 25u ? f : 50u - f);
    return 100 + (int)(cnt * 100u / 128u);
}

static void draw_cell(PeReTitle *t, uint8_t *buf, const ReTitleCell *c, int dy, int lit, int pct) {
    const int native_ui_sheet = (t->ui_pal0 && t->ui_pal1 && t->ui_w >= 256 && t->ui_h >= 0xC0 + 16);
    if (native_ui_sheet) {
        const uint8_t *sheet = lit ? t->ui_pal1 : t->ui_pal0;
        const int w = c->u + c->w > 256 ? 256 - c->u : c->w;
        for (int k = 0; k < 2; ++k)
            add_rgba_rect(buf, c->x, c->y + dy + k, sheet, t->ui_w, t->ui_h, c->u, c->v, w, 16, pct);
        return;
    }
    const int v = (lit ? 255 : 190) * (pct > 100 ? 100 : pct) / 100;
    const int w = c->u + c->w > 256 ? 256 - c->u : c->w;
    draw_text_centered(buf, c->x + w / 2, c->y + dy + 4, c->text, 1, (uint8_t)v, (uint8_t)v, (uint8_t)v, 255);
}

static void compose_native_menu(PeReTitle *t, uint8_t *buf, int browsing) {
    const ReTitleGameDesc *g = &t->games[t->active_game];
    const int sub = t->state == RE_TITLE_STATE_RE_SUBMENU;
    const int row = t->menu_cursor;
    const int p = slide_pct(t);                            /* 0..100 */
    const int q = 100 - p;                                 /* Moji_SelectMode's quartic ease, 0..100 */
    const int ease = t->slide_dir < 0 ? p * p / 100 * p / 100 * p / 100 : 100 - q * q / 100 * q / 100 * q / 100;
    for (int r = 0; r < 4; ++r) {
        if (sub && r != row) {
            draw_cell(t, buf, &k_rows[r], 0, 0, q);         /* Moji_kido: the other rows fade out */
            continue;
        }
        const int dy = sub ? -k_slide[r] * ease / 100 : 0;
        const int lit = r == row && !browsing;
        draw_cell(t, buf, &k_rows[r], dy, lit, lit && !sub ? flicker_pct(t) : 100);
    }
    if (native_rows(t) > 4) {
        const int lit = row == RE_TITLE_ROW_CONTINUE && !browsing && !sub;
        draw_text_cell(buf, &k_continue, lit, sub ? q : lit ? flicker_pct(t) : 100);
    }
    if (!sub) return;
    const int pulse = p * flicker_pct(t) / 100;            /* Moji_kido2 + Disp_cnt */
    if (t->sub_kind == RE_TITLE_SUB_LEVEL) {
        const int on_level = t->sub_cursor == 0;
        draw_cell(t, buf, &k_level[0], 0, on_level && !t->easy, on_level && !t->easy ? pulse : p);
        draw_cell(t, buf, &k_level[1], 0, on_level && t->easy, on_level && t->easy ? pulse : p);
        draw_cell(t, buf, &k_level[2], 0, !on_level, !on_level ? pulse : p);
    } else if (t->sub_kind == RE_TITLE_SUB_ARRANGE) {
        for (int i = 0; i < 2; ++i) draw_cell(t, buf, &k_arrange[i], 0, t->sub_cursor == i, t->sub_cursor == i ? pulse : p);
    } else {                                               /* which scenario: the PC has no disc to say */
        const int count = g->scenario_count > RE_TITLE_MAX_SCENARIOS ? RE_TITLE_MAX_SCENARIOS
                        : g->scenario_count < 0 ? 0 : g->scenario_count;
        for (int i = 0; i <= count; ++i) {
            const int y = 150 + i * 14;
            const char *label = (i < count && g->scenarios[i]) ? g->scenarios[i] : "BACK";
            const uint8_t c = (uint8_t)((i == t->sub_cursor ? 255 : 170) * p / 100);
            draw_text_centered(buf, 160, y, label, 1, c, c, c, 255);
        }
    }
}

static void config_text(uint8_t *rgb24, int x, int y, const char *s, uint8_t r, uint8_t g, uint8_t b);

static void compose_re_menu(PeReTitle *t, uint8_t *buf, int browsing) {
    const ReTitleGameDesc *g = &t->games[t->active_game];
    if (t->state == RE_TITLE_STATE_RE_SUBMENU && t->sub_kind == RE_TITLE_SUB_OPTION && t->cfg) {
        const uint8_t *const pages[3] = {t->cfg_pages[0], t->cfg_pages[1], t->cfg_pages[2]};
        pe_re_config_draw_pictures(t->cfg, buf, t->cfg_pal0, t->cfg_pal1, t->cfg_w, t->cfg_h, pages, config_text);
        return;
    }
    const int native_ui_sheet = (t->ui_pal0 && t->ui_pal1 && t->ui_w >= 384 && t->ui_h >= 240);
    const int bg_dim = (native_ui_sheet && t->backdrop_alt == 0) ? 235 : 165;
    for (int i = 0; i < RGB24_BYTES; ++i) {
        buf[i] = (uint8_t)((t->re_backdrop[i] * bg_dim) / 255);
    }
    if (g->native_menu) {
        if (native_ui_sheet) {                             /* the logo, as before */
            blit_rgba_rect(buf, 16, 18, t->ui_pal1, t->ui_w, t->ui_h, 256, 2, 128, 77, 100);
            blit_rgba_rect(buf, 144, 18, t->ui_pal1, t->ui_w, t->ui_h, 256, 83, 128, 76, 100);
            blit_rgba_rect(buf, 272, 18, t->ui_pal1, t->ui_w, t->ui_h, 256, 162, 31, 77, 100);
        } else {
            fill_rect(buf, 0, 14, RE_TITLE_W, 42, 0, 0, 0, 145);
            draw_text_centered(buf, 160, 22, g->label, 2, 245, 238, 232, 255);
        }
        compose_native_menu(t, buf, browsing);
        draw_channel_bar(t, buf, browsing);
        return;
    }

    /* Soft pulsing highlight alpha (175..235) for a living PS1 menu feel. */
    const int phase = (int)((t->anim_ms / 16u) % 64u);
    const int tri = phase < 32 ? phase : (63 - phase);
    const int glow_a = 175 + (tri * 60) / 31;

    if (native_ui_sheet) {
        /* Native title logo stitched from the game's UI sheet (e.g. RE2 TMOJI.TIM). */
        blit_rgba_rect(buf, 16, 18, t->ui_pal1, t->ui_w, t->ui_h, 256, 2, 128, 77, 100);
        blit_rgba_rect(buf, 144, 18, t->ui_pal1, t->ui_w, t->ui_h, 256, 83, 128, 76, 100);
        blit_rgba_rect(buf, 272, 18, t->ui_pal1, t->ui_w, t->ui_h, 256, 162, 31, 77, 100);
        fill_rect(buf, 68, 110, 184, 92, 0, 0, 0, 145);
    } else {
        /* Fallback header + vignette when native TIM art is not imported yet. */
        fill_rect(buf, 0, 14, RE_TITLE_W, 42, 0, 0, 0, 145);
        fill_rect(buf, 54, 108, 212, 92, 0, 0, 0, 175);
        draw_text_centered(buf, 160, 22, g->label, 2, 245, 238, 232, 255);
        draw_text_centered(buf, 160, 42,
                           g->playable ? t->host_game.crossover : "PREVIEW CHANNEL - INTRO ONLY",
                           1, g->accent[0], g->accent[1], g->accent[2], 230);
    }
    if (g->theme_primary && g->theme_alt) {
        const char *mode_name = g->title_bg_pic
            ? (t->backdrop_alt == 0 ? "EYE" : t->backdrop_alt == 1 ? g->theme_primary : g->theme_alt)
            : (t->backdrop_alt ? g->theme_alt : g->theme_primary);
        char badge[32];
        snprintf(badge, sizeof badge, "TRI:%s", mode_name);
        draw_text(buf, RE_TITLE_W - text_width(badge, 1) - 8, 5, badge, 1, 185, 175, 170, 175);
    }

    if (t->state == RE_TITLE_STATE_RE_SUBMENU) {
        const int count = g->scenario_count > RE_TITLE_MAX_SCENARIOS ? RE_TITLE_MAX_SCENARIOS
                        : g->scenario_count < 0 ? 0 : g->scenario_count;
        const int rows = count + 1;
        draw_text_centered(buf, 160, 115, "SELECT SCENARIO", 1, g->accent[0], g->accent[1], g->accent[2], 235);
        for (int i = 0; i < rows; ++i) {
            const int y = 129 + i * 14;
            const char *label = (i < count && g->scenarios[i]) ? g->scenarios[i] : "BACK";
            if (i == t->sub_cursor) {
                draw_glow_bar(buf, 160, y - 3, 62, 13, g->accent, glow_a);
            }
            const uint8_t c = (i == t->sub_cursor) ? 255 : 195;
            draw_text_centered(buf, 160, y, label, 1, c, c, c, 255);
        }
    } else {
        static const char *const k_main[4] = {"NEW GAME", "CONTINUE", "LOAD GAME", "WATCH INTRO"};
        const int enabled[4] = {
            g->playable,
            g->playable && t->resume.has_continue,
            g->playable,
            g->attract_mov != NULL
        };
        for (int i = 0; i < 4; ++i) {
            const int y = 118 + i * 17;
            const int active = (i == t->menu_cursor && !browsing);
            if (active) {
                draw_glow_bar(buf, 160, y - 4, 72, 15, g->accent, glow_a);
            }
            if (native_ui_sheet && i == 0) {
                const uint8_t *sheet = active ? t->ui_pal1 : t->ui_pal0;
                blit_rgba_rect(buf, 160 - 48, y - 2, sheet, t->ui_w, t->ui_h, 79, 19, 97, 11, enabled[0] ? 100 : 45);
            } else if (native_ui_sheet && i == 1) {
                const uint8_t *sheet = active ? t->ui_pal1 : t->ui_pal0;
                blit_rgba_rect(buf, 160 - 50, y - 2, sheet, t->ui_w, t->ui_h, 76, 35, 100, 11, enabled[1] ? 100 : 45);
            } else {
                const uint8_t c = !enabled[i] ? 95 : active ? 255 : 210;
                draw_text_centered(buf, 160, y, k_main[i], 1, c, c, c, 255);
            }
        }
        const char *preview = NULL;
        if (t->menu_cursor == 1 && t->resume.has_continue && t->resume.continue_hint[0]) {
            preview = t->resume.continue_hint;
        }
        if (preview) {
            draw_text_centered(buf, 160, 189, preview, 1, 225, 200, 185, 220);
        }
    }
    draw_channel_bar(t, buf, browsing);
}

static void compose_transition(PeReTitle *t, uint8_t *buf) {
    const ReTitleGameDesc *dst = &t->games[t->target_game];
    if (t->trans_ms < RE_TITLE_TRANS_DEPART_MS) {
        const int p = (int)(t->trans_ms * 255u / RE_TITLE_TRANS_DEPART_MS);
        if (t->active_game == 0 && t->native_snap_valid) {
            memcpy(buf, t->native_snap, RGB24_BYTES);
        } else {
            compose_re_menu(t, buf, 0);
        }
        const int wipe_x = (t->trans_dir >= 0) ? (RE_TITLE_W * p / 255) : (RE_TITLE_W - RE_TITLE_W * p / 255);
        const int shade = 255 - p;
        for (int y = 0; y < RE_TITLE_H; ++y) {
            const int scan = (y & 1) ? (shade * 3 / 4) : shade;
            for (int x = 0; x < RE_TITLE_W; ++x) {
                const int wiped = (t->trans_dir >= 0) ? (x < wipe_x) : (x > wipe_x);
                uint8_t *px = buf + (y * RE_TITLE_W + x) * 3;
                const int s = wiped ? (scan / 3) : scan;
                px[0] = (uint8_t)((px[0] * s) / 255);
                px[1] = (uint8_t)((px[1] * s) / 255);
                px[2] = (uint8_t)((px[2] * s) / 255);
            }
        }
        /* Brief directional phosphor accent line at wipe edge. */
        fill_rect(buf, wipe_x - 2, 0, 4, RE_TITLE_H, dst->accent[0], dst->accent[1], dst->accent[2], 140);
    } else if (t->trans_ms < RE_TITLE_TRANS_SWAP_MS) {
        memset(buf, 0, RGB24_BYTES);
        const int span = RE_TITLE_TRANS_SWAP_MS - RE_TITLE_TRANS_DEPART_MS;
        const int local = (int)(t->trans_ms - RE_TITLE_TRANS_DEPART_MS);
        const int pulse = 180 - abs(local * 2 - span) * 140 / (span + 1);
        fill_rect(buf, 96, 119, 128, 2, dst->accent[0], dst->accent[1], dst->accent[2], pulse);
        draw_text_centered(buf, 160, 106, dst->label, 1, dst->accent[0], dst->accent[1], dst->accent[2], pulse);
    } else {
        const int span = RE_TITLE_TRANS_TOTAL_MS - RE_TITLE_TRANS_SWAP_MS;
        const int p = (int)((t->trans_ms - RE_TITLE_TRANS_SWAP_MS) * 255u / (unsigned)(span > 0 ? span : 1));
        const int bright = p > 255 ? 255 : p;
        if (t->active_game == 0) {
            if (t->native_snap_valid) memcpy(buf, t->native_snap, RGB24_BYTES);
            else memset(buf, 0, RGB24_BYTES);
            draw_channel_bar(t, buf, 0);
        } else {
            compose_re_menu(t, buf, 0);
        }
        for (int i = 0; i < RGB24_BYTES; ++i) {
            buf[i] = (uint8_t)((buf[i] * bright) / 255);
        }
    }
}

static void start_transition(PeReTitle *t, const ReHost *host, int target, int dir, unsigned held) {
    if (t->active_game == 0 && host && RE_HOST_HAS(host, title_snapshot_native) && ensure_buffers(t)) {
        /* Always refresh the host's snapshot right before leaving, and clear the channel bar band
         * so the active browse bar is never baked into the saved host screen. */
        t->native_snap_valid = host->title_snapshot_native(t->native_snap);
        if (t->native_snap_valid) {
            memset(t->native_snap + RE_TITLE_BAR_Y * RE_TITLE_W * 3, 0, RE_TITLE_BAR_H * RE_TITLE_W * 3);
        }
    }
    t->target_game = target;
    t->trans_dir = dir >= 0 ? 1 : -1;
    t->trans_ms = 0;
    t->trans_swapped = 0;
    t->browse_ms = 0;
    t->idle_ms = 0;
    t->state = RE_TITLE_STATE_TRANSITION;
    t->wait_release_mask |= held;
    play_sfx(t, host, RE_TITLE_SFX_CONFIRM);
    if (t->active_game == 0) stop_title_music(t);
}

static int start_attract(PeReTitle *t, const ReHost *host, unsigned held) {
    if (t->active_game <= 0 || t->active_game >= t->game_count) return 0;
    const ReTitleGameDesc *g = &t->games[t->active_game];
    const char *mov = (t->attract_toggle && g->attract_alt) ? g->attract_alt : g->attract_mov;
    t->attract_toggle = !t->attract_toggle;
    if (!mov || !host || !RE_HOST_HAS(host, title_movie_start)) return 0;
    stop_title_music(t);
    if (host->title_movie_start(mov)) {
        t->state = RE_TITLE_STATE_RE_ATTRACT;
        t->idle_ms = 0;
        t->wait_release_mask |= held;
        return 1;
    }
    return 0;
}

static void clear_config_sheet(PeReTitle *t) {
    free(t->cfg_pal0);
    free(t->cfg_pal1);
    t->cfg_pal0 = t->cfg_pal1 = NULL;
    for (int i = 0; i < 3; i++) free(t->cfg_pages[i]), t->cfg_pages[i] = NULL;
    t->cfg_w = t->cfg_h = 0;
    t->cfg_game = -1;
}

/* Open the option screen on the kept settings, with CONFIG.TIM when it's imported (its words drawn
 * in the font at their places when it isn't). */
static int open_config(PeReTitle *t, const ReHost *host) {
    const ReTitleGameDesc *g = &t->games[t->active_game];
    if (t->cfg_game != t->active_game) {
        clear_config_sheet(t);
        t->cfg_game = t->active_game;
        unsigned w0 = 0, h0 = 0, w1 = 0, h1 = 0;
        if (g->config_pic && host && RE_HOST_HAS(host, title_picture) &&
            host->title_picture(g->config_pic, 0, &t->cfg_pal0, &w0, &h0)) {
            t->cfg_w = w0, t->cfg_h = h0;
            if (!host->title_picture(g->config_pic, 1, &t->cfg_pal1, &w1, &h1) || w1 != w0 || h1 != h0) {
                free(t->cfg_pal1);
                t->cfg_pal1 = NULL;
            }
        }
        for (int i = 0; i < 3 && host && RE_HOST_HAS(host, title_picture); i++) {
            unsigned w = 0, h = 0;
            if (!g->config_pages[i] || !host->title_picture(g->config_pages[i], 0, &t->cfg_pages[i], &w, &h)) continue;
            if (w != 320 || h != 240) free(t->cfg_pages[i]), t->cfg_pages[i] = NULL;
        }
    }
    free(t->cfg);
    if (!(t->cfg = malloc(sizeof *t->cfg))) return 0;
    PeReConfigSettings now;
    if (t->settings) now = *t->settings;
    else pe_re_config_defaults(&now);
    int bgm = 100, se = 100;
    pe_re_music_volumes(&bgm, &se);
    now.bgm = (uint8_t)bgm, now.se = (uint8_t)se;                /* the volumes as they play now */
    pe_re_config_open(t->cfg, &now);
    t->cfg_ticks = 0;
    t->sub_kind = RE_TITLE_SUB_OPTION;
    t->sub_cursor = 0;
    t->slide_dir = 0, t->slide_ms = 0;
    t->state = RE_TITLE_STATE_RE_SUBMENU;
    return 1;
}

static void config_text(uint8_t *rgb24, int x, int y, const char *s, uint8_t r, uint8_t g, uint8_t b) {
    draw_text(rgb24, x, y, s, 1, r, g, b, 255);
}

static const ReTitleGameDesc k_known_title_games[] = {
    {
        .id = "re2", .label = "RESIDENT EVIL 2",
        .title_bgm = "re2:music/main00",
        .title_bg_pic = "re2:title/bg", .title_ui_pic = "re2:title/ui",
        .backdrop_mov = "re2:movie/opn1stl", .backdrop_alt = "re2:movie/opn1stc",
        .attract_mov = "re2:movie/titlel", .attract_alt = "re2:movie/titlec",
        .sfx_move = "re2:sound/core00/wave01",
        .sfx_confirm = "re2:sound/core00/wave02",
        .sfx_cancel = "re2:sound/core00/wave03",
        /* TITLE.C: Capcom_logo's Snd_sys_core_set(17) loads CORE11 as bank 4; the menu plays its SE 4 to
         * move, 6 to choose, 5 to back out and 0 as a game or a load begins */
        .native_menu = 1, .sfx_table = "re2:soundtable/core11", .config_pic = "re2:config/ui",
        .config_pages = {"re2:config/pad", "re2:config/color", "re2:config/pad_ds"},
        .se_move = 4, .se_confirm = 6, .se_cancel = 5, .se_start = 0,
        .theme_primary = "LEON", .theme_alt = "CLAIRE",
        .scenarios = {"LEON A", "CLAIRE A", "LEON B", "CLAIRE B"}, .scenario_count = 4,
        .backdrop_frame = 320,
        .accent = {216, 52, 42}, .playable = 1
    },
    {
        .id = "re1", .label = "RESIDENT EVIL",
        .title_bgm = "re1:music/sep00_0",
        .backdrop_mov = "re1:movie/dm1", .attract_mov = "re1:movie/dm1",
        .sfx_move = "re1:sound/bio/wave01",
        .sfx_confirm = "re1:sound/bio/wave02",
        .sfx_cancel = "re1:sound/bio/wave03",
        .scenarios = {"JILL", "CHRIS"}, .scenario_count = 2,
        .backdrop_frame = 60,
        .accent = {200, 162, 74}, .playable = 0
    },
    {
        .id = "re3", .label = "RESIDENT EVIL 3",
        .title_bgm = "re3:music/main33",
        .backdrop_mov = "re3:movie/opn", .attract_mov = "re3:movie/roopne",
        .attract_alt = "re3:movie/opn", .backdrop_frame = 200,
        .accent = {224, 90, 43}, .playable = 0
    },
    {
        .id = "dc1", .label = "DINO CRISIS",
        .title_bgm = "dc1:music/stage00_c0",
        .backdrop_frame = 24,
        .accent = {196, 132, 48}, .playable = 0
    },
};

void pe_re_title_set_host_game(PeReTitle *t, const ReHostGame *game) {
    static const ReHostGame plain = {
        .id = "host", .label = "HOST GAME", .name = "the host game", .crossover = "CROSSOVER",
        .accent = {200, 200, 200}
    };
    t->host_game = game && game->id && game->label ? *game : plain;
    if (!t->host_game.name) t->host_game.name = plain.name;
    if (!t->host_game.crossover) t->host_game.crossover = plain.crossover;
}

void pe_re_title_init(PeReTitle *t) {
    memset(t, 0, sizeof *t);
    t->sfx_table_game = -1;
    t->re_backdrop_game = -1;
    t->ui_game = -1;
    t->cfg_game = -1;
    pe_re_title_set_host_game(t, NULL);
}

void pe_re_title_shutdown(PeReTitle *t) {
    stop_title_music(t);
    clear_ui_sheets(t);
    clear_config_sheet(t);
    free(t->cfg);
    free(t->sfx_table);
    free(t->native_snap);
    free(t->re_backdrop);
    free(t->frame_buf);
    memset(t, 0, sizeof *t);
    t->sfx_table_game = -1;
    t->re_backdrop_game = -1;
    t->ui_game = -1;
    t->cfg_game = -1;
    pe_re_title_set_host_game(t, NULL);
}

void pe_re_title_clear_games(PeReTitle *t) {
    free(t->sfx_table);
    t->sfx_table = NULL;
    t->sfx_table_game = -1;
    t->game_count = 0;
    const ReHostGame *h = &t->host_game;
    t->games[t->game_count++] = (ReTitleGameDesc){
        .id = h->id, .label = h->label, .accent = {h->accent[0], h->accent[1], h->accent[2]}, .playable = 1
    };
    if (t->active_game >= t->game_count) t->active_game = 0;
    if (t->browse_game >= t->game_count) t->browse_game = t->active_game;
    if (t->return_to_re >= t->game_count) t->return_to_re = 0;
}

int pe_re_title_add_game(PeReTitle *t, const ReTitleGameDesc *desc) {
    if (!t || !desc || !desc->id || t->game_count >= RE_TITLE_MAX_GAMES) return 0;
    if (t->game_count == 0) pe_re_title_clear_games(t);
    for (int i = 0; i < t->game_count; ++i) {
        if (!strcmp(t->games[i].id, desc->id)) return 0;
    }
    t->games[t->game_count++] = *desc;
    return 1;
}

int pe_re_title_add_known(PeReTitle *t, const char *game_id, int playable) {
    if (!t || !game_id) return 0;
    for (size_t i = 0; i < sizeof k_known_title_games / sizeof k_known_title_games[0]; ++i) {
        if (!strcmp(k_known_title_games[i].id, game_id)) {
            ReTitleGameDesc desc = k_known_title_games[i];
            desc.playable = playable;
            return pe_re_title_add_game(t, &desc);
        }
    }
    return 0;
}

void pe_re_title_set_resume(PeReTitle *t, const ReTitleResumeInfo *info) {
    if (info) t->resume = *info;
}

void pe_re_title_set_settings(PeReTitle *t, PeReConfigSettings *settings) {
    if (t) t->settings = settings;
}

void pe_re_title_set_store(PeReTitle *t, const char *store) {
    if (!t || t->store == store) return;
    t->store = store;
    free(t->sfx_table);
    t->sfx_table = NULL;
    t->sfx_table_game = -1;
}

int pe_re_title_mode(const PeReTitle *t) { return t ? t->pending_mode : 0; }

void pe_re_title_remember_return(PeReTitle *t, int game_index) {
    t->return_to_re = (game_index > 0 && game_index < t->game_count) ? game_index : 0;
}

void pe_re_title_remember_game_id(PeReTitle *t, const char *game_id) {
    if (!t || !game_id) {
        if (t) t->return_to_re = 0;
        return;
    }
    for (int i = 1; i < t->game_count; ++i) {
        if (t->games[i].id && !strcmp(t->games[i].id, game_id)) {
            t->return_to_re = i;
            return;
        }
    }
}

ReTitleAction pe_re_title_take_action(PeReTitle *t, const char **out_game_id, int *out_scenario) {
    const ReTitleAction act = t->pending_action;
    if (out_game_id) *out_game_id = t->pending_game_id;
    if (out_scenario) *out_scenario = t->pending_scenario;
    t->pending_action = RE_TITLE_ACT_NONE;
    t->pending_game_id = NULL;
    t->pending_scenario = 0;
    return act;
}

/* The RE2 title's main menu (TITLE.C Title_sel_menu): up and down stop at the ends; Load Game starts the
 * card screen with SE 0 (Title_main_select's fade out); New Game and Arrange open their submenus with
 * SE 6; Option opens the sound settings (CONFIG.C) with SE 6. 1 when it used the press. */
static int native_main_input(PeReTitle *t, const ReHost *host, unsigned edges, unsigned btn) {
    const ReTitleGameDesc *g = &t->games[t->active_game];
    if (edges & (RE_TITLE_UP | RE_TITLE_DOWN)) {
        const int to = t->menu_cursor + ((edges & RE_TITLE_DOWN) ? 1 : -1);
        if (to >= 0 && to < native_rows(t)) {
            t->menu_cursor = to;
            play_sfx(t, host, RE_TITLE_SFX_MOVE);
        }
        return 1;
    }
    if (!(edges & (RE_TITLE_CROSS | RE_TITLE_START))) return 0;
    t->wait_release_mask |= btn;
    if (t->menu_cursor >= native_rows(t)) t->menu_cursor = RE_TITLE_ROW_OPTION;
    switch (g->playable ? t->menu_cursor : RE_TITLE_ROW_OPTION) {
    case RE_TITLE_ROW_CONTINUE:                            /* the last room's checkpoint */
        t->pending_action = RE_TITLE_ACT_CONTINUE;
        t->pending_game_id = g->id;
        t->pending_scenario = 0;
        t->return_to_re = t->active_game;
        stop_title_music(t);
        play_sfx(t, host, RE_TITLE_SFX_START);
        break;
    case RE_TITLE_ROW_LOAD:
        t->pending_action = RE_TITLE_ACT_LOAD_CARD;
        t->pending_game_id = g->id;
        t->pending_scenario = 0;
        t->return_to_re = t->active_game;
        stop_title_music(t);
        play_sfx(t, host, RE_TITLE_SFX_START);
        break;
    case RE_TITLE_ROW_NEW:
    case RE_TITLE_ROW_ARRANGE:                             /* Title_sel_mode, Title_game_mode_sel */
        t->sub_kind = t->menu_cursor == RE_TITLE_ROW_NEW ? RE_TITLE_SUB_LEVEL : RE_TITLE_SUB_ARRANGE;
        t->sub_cursor = 0;
        t->easy = 0;
        t->slide_dir = 1, t->slide_ms = 0;
        t->state = RE_TITLE_STATE_RE_SUBMENU;
        play_sfx(t, host, RE_TITLE_SFX_CONFIRM);
        break;
    case RE_TITLE_ROW_OPTION:                              /* CONFIG.C: the option screen */
        if (open_config(t, host)) play_sfx(t, host, RE_TITLE_SFX_CONFIRM);
        else play_sfx(t, host, RE_TITLE_SFX_CANCEL);
        break;
    default:
        play_sfx(t, host, RE_TITLE_SFX_CANCEL);
        break;
    }
    return 1;
}

static void native_back(PeReTitle *t, const ReHost *host);

/* The option screen (CONFIG.C, pe_re_config.c) over the whole picture: run 60 times a second on the
 * buttons held; its volumes take at once, its other settings are kept when it closes. */
static void config_input(PeReTitle *t, const ReHost *host, unsigned btn) {
    if (!t->cfg) {
        t->state = RE_TITLE_STATE_RE_MENU;
        return;
    }
    t->cfg_ticks += t->last_dt * 60u;
    while (t->cfg_ticks >= 1000u && t->cfg) {
        t->cfg_ticks -= 1000u;
        const int bgm_was = t->cfg->set.bgm;
        unsigned sfx = 0;
        const int r = pe_re_config_frame(t->cfg, btn, &sfx);
        pe_re_music_set_volumes(t->cfg->set.bgm, t->cfg->set.se);
        if (t->cfg->set.bgm != bgm_was) pe_re_music_title_gain(1.0f);
        if (sfx & PE_RE_CFG_SFX_CANCEL) play_sfx(t, host, RE_TITLE_SFX_CANCEL);
        else if (sfx & PE_RE_CFG_SFX_CONFIRM) play_sfx(t, host, RE_TITLE_SFX_CONFIRM);
        else if (sfx & PE_RE_CFG_SFX_MOVE) play_sfx(t, host, RE_TITLE_SFX_MOVE);
        if (r == PE_RE_CFG_OPEN) continue;
        /* closed: Exit, or Yes to reset, which on the title has nothing to reset */
        if (t->settings) {
            if (memcmp(t->settings, &t->cfg->set, sizeof t->cfg->set)) t->settings_changed = 1;
            *t->settings = t->cfg->set;
        }
        free(t->cfg);
        t->cfg = NULL;
        t->cfg_ticks = 0;
        t->wait_release_mask |= btn;
        t->state = RE_TITLE_STATE_RE_MENU;
    }
}

static void native_back(PeReTitle *t, const ReHost *host) {
    t->slide_dir = -1, t->slide_ms = 0;
    play_sfx(t, host, RE_TITLE_SFX_CANCEL);
}

/* The submenus: difficulty (Title_sel_mode: normal or easy with left and right, then exit), arrange
 * (Title_game_mode_sel: start it, or exit), then the scenario, which the PS1 took from the disc. Circle
 * backs out (SE 5) and the row slides back down before the main menu takes presses again. */
static void native_sub_input(PeReTitle *t, const ReHost *host, unsigned edges, unsigned btn) {
    const ReTitleGameDesc *g = &t->games[t->active_game];
    if (t->sub_kind == RE_TITLE_SUB_OPTION) {
        config_input(t, host, btn);
        return;
    }
    if (t->slide_dir && t->slide_ms < RE_TITLE_SLIDE_MS) return;          /* still sliding */
    if (t->slide_dir < 0) {
        t->slide_dir = 0;
        t->state = RE_TITLE_STATE_RE_MENU;
        return;
    }
    t->slide_dir = 0;
    const int count = g->scenario_count > RE_TITLE_MAX_SCENARIOS ? RE_TITLE_MAX_SCENARIOS
                    : g->scenario_count < 0 ? 0 : g->scenario_count;
    const int rows = t->sub_kind == RE_TITLE_SUB_SCENARIO ? count + 1 : 2;
    const int choose = (edges & (RE_TITLE_CROSS | RE_TITLE_START)) != 0;
    if (edges & (RE_TITLE_UP | RE_TITLE_DOWN)) {
        int to = t->sub_cursor + ((edges & RE_TITLE_DOWN) ? 1 : -1);
        if (t->sub_kind == RE_TITLE_SUB_SCENARIO) to = (to + rows) % rows;
        if (to >= 0 && to < rows && to != t->sub_cursor) {
            t->sub_cursor = to;
            play_sfx(t, host, RE_TITLE_SFX_MOVE);
        }
        return;
    }
    if (t->sub_kind == RE_TITLE_SUB_LEVEL && t->sub_cursor == 0 && (edges & (RE_TITLE_LEFT | RE_TITLE_RIGHT))) {
        const int easy = (edges & RE_TITLE_RIGHT) ? 1 : 0;
        if (easy != t->easy) {
            t->easy = easy;
            play_sfx(t, host, RE_TITLE_SFX_MOVE);
        }
        return;
    }
    if (!choose && !(edges & RE_TITLE_CIRCLE)) return;
    t->wait_release_mask |= btn;
    if (t->sub_kind == RE_TITLE_SUB_SCENARIO) {
        if ((edges & RE_TITLE_CIRCLE) || t->sub_cursor >= count) {   /* back to the choice before it */
            t->sub_kind = (t->pending_mode & RE_TITLE_MODE_ARRANGE) ? RE_TITLE_SUB_ARRANGE : RE_TITLE_SUB_LEVEL;
            t->sub_cursor = 0;
            play_sfx(t, host, RE_TITLE_SFX_CANCEL);
            return;
        }
        t->pending_action = RE_TITLE_ACT_NEW_GAME;
        t->pending_game_id = g->id;
        t->pending_scenario = t->sub_cursor;
        t->return_to_re = t->active_game;
        stop_title_music(t);
        play_sfx(t, host, RE_TITLE_SFX_START);
        t->state = RE_TITLE_STATE_RE_MENU;
        return;
    }
    if ((edges & RE_TITLE_CIRCLE) || t->sub_cursor == 1) {          /* Exit */
        if (t->sub_kind == RE_TITLE_SUB_LEVEL) t->easy = 0;
        native_back(t, host);
        return;
    }
    t->pending_mode = t->sub_kind == RE_TITLE_SUB_ARRANGE ? RE_TITLE_MODE_EASY | RE_TITLE_MODE_ARRANGE
                    : t->easy ? RE_TITLE_MODE_EASY : 0;
    if (count == 0) {
        t->pending_action = RE_TITLE_ACT_NEW_GAME;
        t->pending_game_id = g->id;
        t->pending_scenario = 0;
        t->return_to_re = t->active_game;
        stop_title_music(t);
        play_sfx(t, host, RE_TITLE_SFX_START);
        t->state = RE_TITLE_STATE_RE_MENU;
        return;
    }
    t->sub_kind = RE_TITLE_SUB_SCENARIO;
    t->sub_cursor = 0;
    play_sfx(t, host, RE_TITLE_SFX_CONFIRM);
}

static void tick_stage_input(PeReTitle *t, const ReHost *host, ReHostTitleEvent *ev) {
    if (t->game_count <= 1) return;

    const unsigned dt = ev->dt_ms > 100 ? 100 : ev->dt_ms;
    t->anim_ms += dt;
    t->flicker_ms += dt;
    t->last_dt = dt;
    if (t->slide_dir) t->slide_ms += dt;
    const unsigned btn = ev->buttons;
    /* Release gate clears only bits that have been physically let go. */
    t->wait_release_mask &= btn;
    const unsigned edges = (btn & ~t->prev_buttons) & ~t->wait_release_mask;
    t->prev_buttons = btn;

    /* If returning from an RE session, land straight onto that RE title screen once menu_ready. */
    if (t->return_to_re > 0 && t->state == RE_TITLE_STATE_NATIVE) {
        t->active_game = t->return_to_re;
        t->browse_game = t->active_game;
        t->return_to_re = 0;
        t->state = RE_TITLE_STATE_RE_MENU;
        t->idle_ms = 0;
        t->wait_release_mask |= btn;
        ensure_re_backdrop(t, host, t->active_game);
    }

    switch (t->state) {
        case RE_TITLE_STATE_NATIVE:
            /* Wait until the host's top-level menu rows are live (menu_ready). */
            if (!ev->menu_ready) {
                t->native_snap_valid = 0;
                return;
            }
            if (t->native_bar_dirty > 0) {
                /* Hold native input for 2 frames while both double-buffered VRAM pages restore. */
                ev->suppress_native = 1;
                ev->skip_redraw = 1;
                return;
            }
            if (t->wait_release_mask != 0) {
                ev->suppress_native = 1;
                return;
            }
            if (edges & (RE_TITLE_LEFT | RE_TITLE_RIGHT)) {
                const int dir = (edges & RE_TITLE_RIGHT) ? 1 : -1;
                t->browse_game = (t->active_game + dir + t->game_count) % t->game_count;
                t->trans_dir = dir;
                t->browse_ms = 0;
                t->state = RE_TITLE_STATE_BROWSE_SWITCHER;
                t->wait_release_mask |= (edges & (RE_TITLE_LEFT | RE_TITLE_RIGHT));
                play_sfx(t, host, RE_TITLE_SFX_MOVE);
                ev->suppress_native = 1;
                ev->reset_timer = 1;
            }
            break;

        case RE_TITLE_STATE_BROWSE_SWITCHER:
            ev->suppress_native = 1;
            ev->reset_timer = 1;
            if (t->active_game > 0) ev->skip_redraw = 1;
            t->browse_ms += dt;
            if (edges & (RE_TITLE_LEFT | RE_TITLE_RIGHT)) {
                const int dir = (edges & RE_TITLE_RIGHT) ? 1 : -1;
                t->browse_game = (t->browse_game + dir + t->game_count) % t->game_count;
                t->trans_dir = dir;
                t->browse_ms = 0;
                play_sfx(t, host, RE_TITLE_SFX_MOVE);
            } else if (edges & (RE_TITLE_CROSS | RE_TITLE_START)) {
                const unsigned commit_btn = edges & (RE_TITLE_CROSS | RE_TITLE_START);
                if (t->browse_game != t->active_game) {
                    start_transition(t, host, t->browse_game, t->trans_dir, btn | commit_btn);
                } else {
                    t->state = (t->active_game == 0) ? RE_TITLE_STATE_NATIVE : RE_TITLE_STATE_RE_MENU;
                    t->wait_release_mask |= btn | commit_btn;
                    play_sfx(t, host, RE_TITLE_SFX_CANCEL);
                }
            } else if ((edges & (RE_TITLE_CIRCLE | RE_TITLE_UP | RE_TITLE_DOWN)) ||
                       t->browse_ms >= RE_TITLE_BROWSE_TIMEOUT_MS) {
                t->browse_game = t->active_game;
                t->state = (t->active_game == 0) ? RE_TITLE_STATE_NATIVE : RE_TITLE_STATE_RE_MENU;
                t->wait_release_mask |= btn;
                if (edges) play_sfx(t, host, RE_TITLE_SFX_CANCEL);
            }
            break;

        case RE_TITLE_STATE_TRANSITION:
            ev->suppress_native = 1;
            ev->reset_timer = 1;
            ev->skip_redraw = 1;
            t->trans_ms += dt;
            if (!t->trans_swapped && t->trans_ms >= RE_TITLE_TRANS_DEPART_MS) {
                t->active_game = t->target_game;
                t->browse_game = t->active_game;
                t->trans_swapped = 1;
                t->menu_cursor = 0;
                t->sub_cursor = 0;
                t->idle_ms = 0;
                if (t->active_game > 0) {
                    ensure_re_backdrop(t, host, t->active_game);
                    const uint32_t bit = 1u << (unsigned)t->active_game;
                    if (!(t->intro_seen_mask & bit)) {
                        t->intro_seen_mask |= bit;
                        if (start_attract(t, host, btn)) {
                            /* Prime first decoded frame immediately so stage 2 never flashes blank. */
                            if (host && RE_HOST_HAS(host, title_movie_tick) && ensure_buffers(t)) {
                                host->title_movie_tick(t->frame_buf, 0);
                            }
                            break;
                        }
                    }
                }
            }
            if (t->trans_ms >= RE_TITLE_TRANS_TOTAL_MS) {
                t->state = (t->active_game == 0) ? RE_TITLE_STATE_NATIVE : RE_TITLE_STATE_RE_MENU;
                t->wait_release_mask |= btn;
                if (t->active_game == 0) t->native_bar_dirty = 2; /* restore both double-buffered pages */
            }
            break;

        case RE_TITLE_STATE_RE_MENU:
            ev->suppress_native = 1;
            ev->reset_timer = 1;
            ev->skip_redraw = 1;
            if (btn) t->idle_ms = 0;
            else t->idle_ms += dt;

            if (t->games[t->active_game].native_menu && native_main_input(t, host, edges, btn)) {
                /* the game's own menu took it */
            } else if (edges & (RE_TITLE_LEFT | RE_TITLE_RIGHT)) {
                const int dir = (edges & RE_TITLE_RIGHT) ? 1 : -1;
                t->browse_game = (t->active_game + dir + t->game_count) % t->game_count;
                t->trans_dir = dir;
                t->browse_ms = 0;
                t->state = RE_TITLE_STATE_BROWSE_SWITCHER;
                play_sfx(t, host, RE_TITLE_SFX_MOVE);
            } else if (edges & RE_TITLE_UP) {
                t->menu_cursor = (t->menu_cursor + 3) % 4;
                play_sfx(t, host, RE_TITLE_SFX_MOVE);
            } else if (edges & RE_TITLE_DOWN) {
                t->menu_cursor = (t->menu_cursor + 1) % 4;
                play_sfx(t, host, RE_TITLE_SFX_MOVE);
            } else if (edges & RE_TITLE_TRIANGLE) {
                const ReTitleGameDesc *g = &t->games[t->active_game];
                const int modes = g->title_bg_pic ? 3 : (g->backdrop_alt ? 2 : 1);
                if (modes > 1) {
                    t->backdrop_alt = (t->backdrop_alt + 1) % modes;
                    ensure_re_backdrop(t, host, t->active_game);
                    play_sfx(t, host, RE_TITLE_SFX_MOVE);
                }
            } else if (edges & (RE_TITLE_CROSS | RE_TITLE_START)) {
                const ReTitleGameDesc *g = &t->games[t->active_game];
                if (t->menu_cursor == 0 && g->playable) {
                    if (g->scenario_count > 0) {
                        t->sub_cursor = 0;
                        t->sub_kind = RE_TITLE_SUB_SCENARIO;
                        t->pending_mode = 0;
                        t->state = RE_TITLE_STATE_RE_SUBMENU;
                    } else {
                        t->pending_action = RE_TITLE_ACT_NEW_GAME;
                        t->pending_game_id = g->id;
                        t->pending_scenario = 0;
                        t->pending_mode = 0;
                        t->return_to_re = t->active_game;
                        stop_title_music(t);
                    }
                    t->wait_release_mask |= btn;
                    play_sfx(t, host, RE_TITLE_SFX_CONFIRM);
                } else if (t->menu_cursor == 1 && g->playable && t->resume.has_continue) {
                    t->pending_action = RE_TITLE_ACT_CONTINUE;
                    t->pending_game_id = g->id;
                    t->pending_scenario = 0;
                    t->return_to_re = t->active_game;
                    t->wait_release_mask |= btn;
                    stop_title_music(t);
                    play_sfx(t, host, RE_TITLE_SFX_CONFIRM);
                } else if (t->menu_cursor == 2 && g->playable) {
                    t->pending_action = RE_TITLE_ACT_LOAD_CARD;
                    t->pending_game_id = g->id;
                    t->pending_scenario = 0;
                    t->return_to_re = t->active_game;
                    t->wait_release_mask |= btn;
                    stop_title_music(t);
                    play_sfx(t, host, RE_TITLE_SFX_CONFIRM);
                } else if (t->menu_cursor == 3) {
                    start_attract(t, host, btn);
                } else {
                    play_sfx(t, host, RE_TITLE_SFX_CANCEL);
                }
            } else if (t->idle_ms >= RE_TITLE_IDLE_ATTRACT_MS) {
                start_attract(t, host, btn);
            }
            break;

        case RE_TITLE_STATE_RE_SUBMENU: {
            const ReTitleGameDesc *g = &t->games[t->active_game];
            const int count = g->scenario_count > RE_TITLE_MAX_SCENARIOS ? RE_TITLE_MAX_SCENARIOS
                            : g->scenario_count < 0 ? 0 : g->scenario_count;
            const int rows = count + 1;
            ev->suppress_native = 1;
            ev->reset_timer = 1;
            ev->skip_redraw = 1;
            if (btn) t->idle_ms = 0;
            if (g->native_menu) {
                native_sub_input(t, host, edges, btn);
                break;
            }
            if (edges & RE_TITLE_UP) {
                t->sub_cursor = (t->sub_cursor + rows - 1) % rows;
                play_sfx(t, host, RE_TITLE_SFX_MOVE);
            } else if (edges & RE_TITLE_DOWN) {
                t->sub_cursor = (t->sub_cursor + 1) % rows;
                play_sfx(t, host, RE_TITLE_SFX_MOVE);
            } else if (edges & RE_TITLE_CIRCLE) {
                t->state = RE_TITLE_STATE_RE_MENU;
                t->wait_release_mask |= btn;
                play_sfx(t, host, RE_TITLE_SFX_CANCEL);
            } else if (edges & (RE_TITLE_CROSS | RE_TITLE_START)) {
                if (t->sub_cursor >= count) {
                    t->state = RE_TITLE_STATE_RE_MENU;
                    t->wait_release_mask |= btn;
                    play_sfx(t, host, RE_TITLE_SFX_CANCEL);
                } else {
                    t->pending_action = RE_TITLE_ACT_NEW_GAME;
                    t->pending_game_id = g->id;
                    t->pending_scenario = t->sub_cursor;
                    t->return_to_re = t->active_game;
                    t->wait_release_mask |= btn;
                    stop_title_music(t);
                    play_sfx(t, host, RE_TITLE_SFX_CONFIRM);
                }
            }
            break;
        }

        case RE_TITLE_STATE_RE_ATTRACT:
            ev->suppress_native = 1;
            ev->reset_timer = 1;
            ev->skip_redraw = 1;
            if (edges != 0) {
                if (host && RE_HOST_HAS(host, title_movie_stop)) host->title_movie_stop();
                t->state = RE_TITLE_STATE_RE_MENU;
                t->idle_ms = 0;
                t->wait_release_mask |= btn;
            } else if (host && RE_HOST_HAS(host, title_movie_tick) && ensure_buffers(t)) {
                if (!host->title_movie_tick(t->frame_buf, dt)) {
                    if (RE_HOST_HAS(host, title_movie_stop)) host->title_movie_stop();
                    t->state = RE_TITLE_STATE_RE_MENU;
                    t->idle_ms = 0;
                }
            } else {
                t->state = RE_TITLE_STATE_RE_MENU;
            }
            break;
    }

    update_title_music(t);
}

static void tick_stage_render(PeReTitle *t, const ReHost *host) {
    if (t->game_count <= 1 || !host || !RE_HOST_HAS(host, title_draw_rgb24) || !ensure_buffers(t)) return;

    if (t->state == RE_TITLE_STATE_NATIVE) {
        if (!t->native_snap_valid && RE_HOST_HAS(host, title_snapshot_native)) {
            t->native_snap_valid = host->title_snapshot_native(t->native_snap);
        }
        if (t->native_bar_dirty > 0 && t->native_snap_valid) {
            /* Restore the full host screen on BOTH double-buffered pages after returning from RE. */
            memcpy(t->frame_buf, t->native_snap, RGB24_BYTES);
            draw_channel_bar(t, t->frame_buf, 0);
            host->title_draw_rgb24(t->frame_buf, 0, RE_TITLE_H);
            t->native_bar_dirty--;
            return;
        }
        /* Composite only the bottom 28-px channel strip over the host's saved strip. */
        if (t->native_snap_valid) {
            memcpy(t->frame_buf + RE_TITLE_BAR_Y * RE_TITLE_W * 3,
                   t->native_snap + RE_TITLE_BAR_Y * RE_TITLE_W * 3,
                   RE_TITLE_BAR_H * RE_TITLE_W * 3);
        } else {
            memset(t->frame_buf + RE_TITLE_BAR_Y * RE_TITLE_W * 3, 0, RE_TITLE_BAR_H * RE_TITLE_W * 3);
        }
        draw_channel_bar(t, t->frame_buf, 0);
        host->title_draw_rgb24(t->frame_buf + RE_TITLE_BAR_Y * RE_TITLE_W * 3, RE_TITLE_BAR_Y, RE_TITLE_BAR_H);
        return;
    }

    if (t->state == RE_TITLE_STATE_BROWSE_SWITCHER && t->active_game == 0) {
        if (t->native_snap_valid) {
            memcpy(t->frame_buf + RE_TITLE_BAR_Y * RE_TITLE_W * 3,
                   t->native_snap + RE_TITLE_BAR_Y * RE_TITLE_W * 3,
                   RE_TITLE_BAR_H * RE_TITLE_W * 3);
        } else {
            memset(t->frame_buf + RE_TITLE_BAR_Y * RE_TITLE_W * 3, 0, RE_TITLE_BAR_H * RE_TITLE_W * 3);
        }
        draw_channel_bar(t, t->frame_buf, 1);
        host->title_draw_rgb24(t->frame_buf + RE_TITLE_BAR_Y * RE_TITLE_W * 3, RE_TITLE_BAR_Y, RE_TITLE_BAR_H);
        return;
    }

    if (t->state == RE_TITLE_STATE_TRANSITION) {
        compose_transition(t, t->frame_buf);
        host->title_draw_rgb24(t->frame_buf, 0, RE_TITLE_H);
        return;
    }

    if (t->state == RE_TITLE_STATE_RE_MENU || t->state == RE_TITLE_STATE_RE_SUBMENU ||
        (t->state == RE_TITLE_STATE_BROWSE_SWITCHER && t->active_game > 0)) {
        ensure_re_backdrop(t, host, t->active_game);
        compose_re_menu(t, t->frame_buf, t->state == RE_TITLE_STATE_BROWSE_SWITCHER);
        host->title_draw_rgb24(t->frame_buf, 0, RE_TITLE_H);
        return;
    }

    if (t->state == RE_TITLE_STATE_RE_ATTRACT) {
        host->title_draw_rgb24(t->frame_buf, 0, RE_TITLE_H);
    }
}

void pe_re_title_event(PeReTitle *t, const ReHost *host, ReHostTitleEvent *ev) {
    if (!t || !ev) return;
    if (ev->stage == 0) {
        if (t->return_to_re > 0) ev->skip_intro_video = 1;
        return;
    }
    if (ev->stage == 1) {
        tick_stage_input(t, host, ev);
        return;
    }
    if (ev->stage == 2) {
        /* Only render on the host's native title once its menu rows are ready (avoid drawing over logo fade). */
        if (t->state == RE_TITLE_STATE_NATIVE && !ev->menu_ready) return;
        tick_stage_render(t, host);
    }
}
