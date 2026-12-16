/* RE-Play's option screen (pe_re_config.c, after RE2's CONFIG.C): its words, moves, held-key steps,
 * sounds, kept settings and drawing, with and without CONFIG.TIM. */
#include "pe_re_config.h"
#include "re_host.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int s_failed;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); s_failed++; } } while (0)

static int press(PeReConfig *c, unsigned btn, unsigned *sfx) {
    const int r = pe_re_config_frame(c, btn, sfx);
    unsigned none;
    pe_re_config_frame(c, 0, &none);
    return r;
}

static int s_texts;
static void text(uint8_t *rgb24, int x, int y, const char *s, uint8_t r, uint8_t g, uint8_t b) {
    (void)rgb24, (void)x, (void)y, (void)s, (void)r, (void)g, (void)b;
    s_texts++;
}

int main(void) {
    char w[32];
    CHECK(!strcmp(pe_re_config_words(0x10, w, sizeof w), "OPTION"));
    CHECK(!strcmp(pe_re_config_words(0x11, w, sizeof w), "KEY CONFIG"));
    CHECK(!strcmp(pe_re_config_words(0x13, w, sizeof w), "MONITOR ADJUST"));
    CHECK(!strcmp(pe_re_config_words(0x36, w, sizeof w), "RESET THE GAME?"));
    CHECK(!strcmp(pe_re_config_words(0x37, w, sizeof w), "VIBRATION"));
    CHECK(!strcmp(pe_re_config_words(0x1B, w, sizeof w), "TYPE B"));
    CHECK(!strcmp(pe_re_config_words(0x00, w, sizeof w), ""));       /* a picture */

    PeReConfigSettings set;
    pe_re_config_defaults(&set);
    CHECK(set.bgm == 100 && set.se == 100 && !set.mono && !set.key_type && !set.vibration_off);

    PeReConfig c;
    unsigned sfx;
    pe_re_config_open(&c, &set);
    CHECK(c.page == PE_RE_CFG_MAIN && c.cur[0] == 0);
    CHECK(press(&c, RE_TITLE_UP, &sfx) == PE_RE_CFG_OPEN && c.cur[0] == 0 && !sfx);   /* the top: no sound */

    /* KEY CONFIG: right twice to TYPE C, round to TYPE A, back to C; Cross keeps it */
    press(&c, RE_TITLE_CROSS, &sfx);
    CHECK(c.page == PE_RE_CFG_KEY && (sfx & PE_RE_CFG_SFX_CONFIRM));
    press(&c, RE_TITLE_RIGHT, &sfx), press(&c, RE_TITLE_RIGHT, &sfx);
    CHECK(c.key == 2 && (sfx & PE_RE_CFG_SFX_MOVE));
    press(&c, RE_TITLE_RIGHT, &sfx);
    CHECK(c.key == 0);
    press(&c, RE_TITLE_LEFT, &sfx);
    CHECK(c.key == 2);
    press(&c, RE_TITLE_DOWN, &sfx);
    CHECK(c.cur[PE_RE_CFG_KEY] == 3);
    press(&c, RE_TITLE_CROSS, &sfx);                    /* kept though the cursor is on EXIT */
    CHECK(c.page == PE_RE_CFG_MAIN && c.set.key_type == 2 && (sfx & PE_RE_CFG_SFX_CANCEL) && c.changed);

    /* VIBRATION: OFF, kept */
    press(&c, RE_TITLE_DOWN, &sfx);
    press(&c, RE_TITLE_CROSS, &sfx);
    CHECK(c.page == PE_RE_CFG_VIBRATION);
    press(&c, RE_TITLE_RIGHT, &sfx);
    press(&c, RE_TITLE_CROSS, &sfx);
    CHECK(c.page == PE_RE_CFG_MAIN && c.set.vibration_off == 1);

    /* SOUND: monaural, then the BGM volume: no sound at 100, one step down, then held */
    press(&c, RE_TITLE_DOWN, &sfx);
    press(&c, RE_TITLE_CROSS, &sfx);
    CHECK(c.page == PE_RE_CFG_SOUND && c.cur[PE_RE_CFG_SOUND] == 0);
    press(&c, RE_TITLE_RIGHT, &sfx);
    CHECK(c.set.mono == 1 && c.cur[PE_RE_CFG_SOUND] == 4);
    press(&c, RE_TITLE_DOWN, &sfx);
    CHECK(c.cur[PE_RE_CFG_SOUND] == 1);
    press(&c, RE_TITLE_RIGHT, &sfx);
    CHECK(c.set.bgm == 100 && !(sfx & PE_RE_CFG_SFX_MOVE));
    press(&c, RE_TITLE_LEFT, &sfx);
    CHECK(c.set.bgm == 99 && (sfx & PE_RE_CFG_SFX_MOVE));
    /* held: the press, again after 12 frames, then every 5; ten at a time after ten steps */
    int steps = 0, last = c.set.bgm;
    for (int f = 0; f < 120; f++) {
        pe_re_config_frame(&c, RE_TITLE_LEFT, &sfx);
        if (c.set.bgm != last) steps++, last = c.set.bgm;
    }
    CHECK(steps > 10 && c.set.bgm < 99 - 10);
    while (c.set.bgm) pe_re_config_frame(&c, RE_TITLE_LEFT, &sfx);
    pe_re_config_frame(&c, RE_TITLE_LEFT, &sfx);
    CHECK(c.set.bgm == 0);
    pe_re_config_frame(&c, 0, &sfx);

    /* drawn without the picture: the words at their places, OFF for a volume of 0 */
    uint8_t *rgb = malloc(320 * 240 * 3);
    s_texts = 0;
    pe_re_config_draw(&c, rgb, NULL, NULL, 0, 0, text);
    CHECK(s_texts >= 8);
    /* with a made-up sheet: something drawn */
    uint8_t *sheet = malloc(256 * 256 * 4);
    memset(sheet, 200, 256 * 256 * 4);
    pe_re_config_draw(&c, rgb, sheet, sheet, 256, 256, NULL);
    int lit = 0;
    for (int i = 0; i < 320 * 240 * 3; i++) lit += rgb[i] != 0;
    CHECK(lit > 1000);

    /* EXIT: Cross there backs out */
    press(&c, RE_TITLE_DOWN, &sfx), press(&c, RE_TITLE_DOWN, &sfx);
    CHECK(c.cur[PE_RE_CFG_SOUND] == 3);
    press(&c, RE_TITLE_CROSS, &sfx);
    CHECK(c.page == PE_RE_CFG_MAIN && (sfx & PE_RE_CFG_SFX_CANCEL));

    /* RESET: NO first, YES on the left */
    press(&c, RE_TITLE_DOWN, &sfx), press(&c, RE_TITLE_DOWN, &sfx);
    CHECK(c.cur[0] == 4);
    press(&c, RE_TITLE_CROSS, &sfx);
    CHECK(c.page == PE_RE_CFG_RESET && c.cur[PE_RE_CFG_RESET] == 0);
    press(&c, RE_TITLE_LEFT, &sfx);
    CHECK(press(&c, RE_TITLE_CROSS, &sfx) == PE_RE_CFG_RESET_GAME);

    /* Select backs out from anywhere */
    pe_re_config_open(&c, &set);
    press(&c, RE_TITLE_CROSS, &sfx);
    CHECK(press(&c, RE_TITLE_SELECT, &sfx) == PE_RE_CFG_DONE);

    /* kept settings */
    PeReConfigSettings in = {2, 1, 1, 37, 0}, out;
    uint8_t bytes[PE_RE_CONFIG_BYTES];
    pe_re_config_encode(&in, bytes);
    CHECK(!pe_re_config_decode(bytes, sizeof bytes, &out) && !memcmp(&in, &out, sizeof in));
    bytes[7] = 101;
    CHECK(pe_re_config_decode(bytes, sizeof bytes, &out) < 0);
    CHECK(pe_re_config_decode(bytes, 4, &out) < 0);

    free(rgb), free(sheet);
    if (s_failed) fprintf(stderr, "%d failed\n", s_failed);
    else printf("re-config: ok\n");
    return s_failed != 0;
}
