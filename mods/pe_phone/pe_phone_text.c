/* A call as dialogue pages in the active game's glyphs.
 * Pure & game-agnostic: uses the active PePhoneTextCodec (defaulting to portable ASCII when none
 * is registered) and caller-supplied glyph widths. */
#include <string.h>

#include "pe_phone_core.h"

static uint8_t pe_ascii_char(char c) { return (uint8_t)c; }

static const PePhoneTextCodec k_ascii_codec = {
    pe_ascii_char,
    (uint8_t)' ',
    (uint8_t)'\n',
    (uint8_t)0,
    PE_PHONE_GLYPH_NAME,
    (uint8_t)':',
};

static const PePhoneTextCodec *s_codec = &k_ascii_codec;

void pe_phone_text_set_codec(const PePhoneTextCodec *codec) {
    s_codec = codec && codec->encode_char ? codec : &k_ascii_codec;
}

const PePhoneTextCodec *pe_phone_text_codec(void) { return s_codec; }

int pe_phone_text_ok(const char *t) {
    for (; t && *t; ++t) {
        const char c = *t;
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) continue;
        if (strchr(" .,:!?'-+*%/", c)) continue;
        if (c == '{' && !strncmp(t, "{name}", 6)) { t += 5; continue; }
        return 0;
    }
    return t != NULL;
}

int pe_phone_encode(uint8_t *out, int cap, const char *s) {
    int n = 0;
    while (s && *s && n < cap) {
        if (!strncmp(s, "{name}", 6)) { out[n++] = s_codec->name; s += 6; continue; }
        out[n++] = s_codec->encode_char(*s++);
    }
    return n;
}

static int pe_width(PePhoneAdvance adv, const uint8_t *g, int n) {
    int w = 0, i;
    for (i = 0; i < n; ++i) w += adv(g[i]);
    return w;
}

static PePhonePage *pe_page_new(PePhoneScript *s, int style) {
    PePhonePage *p;
    if (s->count >= PE_PHONE_MAX_PAGES) return NULL;
    p = &s->pages[s->count++];
    memset(p, 0, sizeof *p);
    p->style = (uint8_t)style;
    p->lines = 1;
    return p;
}

/* One speaker's line as boxes: the prefix, then the words, wrapped; the prefix again on each box.
 * Returns the boxes made, -1 when out of pages (or a word fits no box). */
static int pe_add_line(PePhoneScript *s, PePhoneAdvance adv, PePhoneEncode enc, const char *caller, int aya, const char *text) {
    const int style = aya ? PE_PHONE_BAND : PE_PHONE_WINDOW;
    const uint8_t sp = s_codec->space;
    const int margin = style == PE_PHONE_WINDOW ? adv(sp) : 0;   /* a space each side */
    const int max = PE_PHONE_TEXT_MAX_W - 2 * margin;
    const int space = adv(sp);
    uint8_t prefix[48], body[512];
    int np, nb, i = 0, boxes = 0;
    if (aya) { prefix[0] = s_codec->name; np = 1; }
    else np = enc(prefix, (int)sizeof prefix - 1, caller);
    prefix[np++] = s_codec->colon;
    nb = enc(body, (int)sizeof body, text);
    while (i < nb && body[i] == sp) ++i;
    while (i < nb || boxes == 0) {
        PePhonePage *p = pe_page_new(s, style);
        int line_w, at = 0, k, words = 1;                 /* the prefix counts as the first word */
        if (!p) return -1;
        ++boxes;
        if (margin) p->text[at++] = sp;
        memcpy(p->text + at, prefix, (size_t)np);
        at += np;
        line_w = pe_width(adv, prefix, np);
        p->width = (uint16_t)line_w;
        while (i < nb) {
            int j = i, ww;
            while (j < nb && body[j] != sp) ++j;          /* the word body[i..j) */
            ww = pe_width(adv, body + i, j - i);
            if (at + (j - i) + 4 >= PE_PHONE_PAGE_BYTES) break;   /* no room: the next box */
            if (words && line_w + space + ww > max) {
                if (p->lines >= PE_PHONE_MAX_LINES) break;        /* the next box */
                p->text[at++] = s_codec->newline;
                ++p->lines;
                if (margin) p->text[at++] = sp;
                line_w = 0;
                words = 0;
            }
            if (words) { p->text[at++] = sp; line_w += space; }
            for (k = i; k < j; ++k) p->text[at++] = body[k];
            line_w += ww;
            ++words;
            if (line_w > p->width) p->width = (uint16_t)line_w;
            i = j;
            while (i < nb && body[i] == sp) ++i;
        }
        p->width = (uint16_t)(p->width + 2 * margin);
        p->text[at] = s_codec->end;
        if (words == 1 && p->lines == 1 && i < nb) return -1;     /* a word that fits no box */
    }
    return boxes;
}

static void pe_add_plain(PePhoneScript *s, PePhoneAdvance adv, PePhoneEncode enc, const char *text) {
    PePhonePage *p = pe_page_new(s, PE_PHONE_BAND);
    int n;
    if (!p) return;
    n = enc(p->text, PE_PHONE_PAGE_BYTES - 1, text);
    p->text[n] = s_codec->end;
    p->width = (uint16_t)pe_width(adv, p->text, n);
}

void pe_phone_script_build_ex(PePhoneScript *s, const PePhoneCall *call, PePhoneAdvance adv, PePhoneEncode enc) {
    const int radio = call && call->medium && !strcmp(call->medium, "radio");
    int i;
    if (!enc) enc = pe_phone_encode;
    s->count = 0;
    pe_add_plain(s, adv, enc, radio ? "*static...*" : "*dial... ring... ring...*");
    if (!call) {
        pe_add_plain(s, adv, enc, "*ring... ring...*");
        pe_add_plain(s, adv, enc, "Nobody's picking up.");
    } else {
        for (i = 0; i < call->line_count; ++i)
            if (pe_add_line(s, adv, enc, call->caller, call->lines[i].speaker == PE_CALL_AYA, call->lines[i].text) < 0) break;
    }
    if (s->count >= PE_PHONE_MAX_PAGES) s->count = PE_PHONE_MAX_PAGES - 1;   /* room for the click */
    s->click = s->count;
    pe_add_plain(s, adv, enc, radio ? "*static*" : "*click*");
}

void pe_phone_script_build(PePhoneScript *s, const PePhoneCall *call, PePhoneAdvance adv) {
    pe_phone_script_build_ex(s, call, adv, pe_phone_encode);
}

int pe_phone_script_problems(const PePhoneScript *s, const PePhoneCall *call, int *too_wide, int *ran_on) {
    int k, wide = 0;
    const int ran = call ? s->count - 2 - call->line_count : 0;
    for (k = 0; k < s->count; ++k) if (s->pages[k].width > PE_PHONE_TEXT_MAX_W) ++wide;
    if (too_wide) *too_wide = wide;
    if (ran_on) *ran_on = ran > 0 ? ran : 0;
    return wide || ran > 0;
}
