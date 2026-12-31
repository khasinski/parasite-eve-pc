/* Parasite Eve 1 glyph codec for pe_lang (0xFF terminator, 0xF1 C5 CJK, 0xF1 C6 stretches,
 * 241 fixed single-byte codes via kPeTextUnicode). */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "pe1/mod_text.h"
#include "pe1/text_render.h"
#include "ui/pe_utf8.h"
#include "../../pe_lang_adapter.h"
#include "../../pe_lang_text_data.h"

static unsigned rd32(const unsigned char *p) {
    return p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 | (unsigned)p[3] << 24;
}

static unsigned emit(char *out, unsigned cp) {
    if (cp < 0x80) { out[0] = (char)cp; return 1; }
    if (cp < 0x800) { out[0] = (char)(0xC0 | (cp >> 6)); out[1] = (char)(0x80 | (cp & 63)); return 2; }
    if (cp < 0x10000) {
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 63));
        out[2] = (char)(0x80 | (cp & 63));
        return 3;
    }
    out[0] = (char)(0xF0 | (cp >> 18));
    out[1] = (char)(0x80 | ((cp >> 12) & 63));
    out[2] = (char)(0x80 | ((cp >> 6) & 63));
    out[3] = (char)(0x80 | (cp & 63));
    return 4;
}

static const char *pe1_decode_key_utf8(PeLangPack *pack, const char *key) {
    const unsigned char *raw = pe_lang_pack_find(pack, key);
    if (!raw) return NULL;
    unsigned lo = 0, hi = pack->count, want = pe_lang_hash(key);
    while (lo < hi) {
        unsigned mid = lo + (hi - lo) / 2;
        unsigned hash = rd32(pack->data + pack->entries_at + mid * 8);
        if (hash < want) lo = mid + 1; else hi = mid;
    }
    unsigned at = lo;
    if (at == pack->count) return NULL;
    if (!pack->utf8) pack->utf8 = calloc(pack->count, sizeof *pack->utf8);
    if (!pack->utf8) return NULL;
    if (pack->utf8[at]) return pack->utf8[at];
    const unsigned *codes = pack->unicode ? pack->unicode : kPeTextUnicode;
    char text[4097];
    unsigned n = 0;
    while (*raw != 0xFF) {
        unsigned cp, id, stretch_count = 0;
        const uint32_t *stretch = raw[0] == 0xF1 && raw[1] == 0xC6 && raw[2] < 240 && raw[3] < 240 ?
            pe_lang_pack_stretch(pack, raw[2] * 240u + raw[3], &stretch_count) : NULL;
        if (stretch) {
            if (n + 4u * stretch_count >= sizeof text) return NULL;
            for (unsigned k = 0; k < stretch_count; ++k)
                if ((stretch[k] < PE_TEXT_NARROW_FIRST || stretch[k] > PE_TEXT_NARROW_LAST) &&
                    stretch[k] != PE_TEXT_LINE_BREAK)
                    n += emit(text + n, stretch[k]);
            raw += 4;
            continue;
        }
        if (Pe_ExtendedGlyph(raw, &id) && id < pack->cjk_count) {
            cp = rd32(pack->data + pack->cjk_offset + id * 76);
            raw += 4;
        } else if (*raw < 241 && codes[*raw]) {
            cp = codes[*raw++];
        } else {
            return NULL;
        }
        if (n + 4 >= sizeof text) return NULL;
        n += emit(text + n, cp);
    }
    text[n] = 0;
    pack->utf8[at] = malloc(n + 1);
    if (pack->utf8[at]) memcpy(pack->utf8[at], text, n + 1);
    return pack->utf8[at];
}

static unsigned pe1_encode_utf8(const PeLangPack *pack, unsigned char *out, unsigned size, const char *text) {
    const unsigned *codes = pack && pack->unicode ? pack->unicode : kPeTextUnicode;
    unsigned n = 0;
    if (!size) return 0;
    while (*text && n + 1 < size) {
        unsigned cp = pe_utf8_next(&text), code = 241;
        for (unsigned i = 0; i < 241; ++i) if (codes[i] == cp) { code = i; break; }
        if (code < 241) {
            out[n++] = (unsigned char)code;
        } else {
            unsigned lo = 0, hi = pack ? pack->cjk_count : 0;
            while (lo < hi) {
                unsigned mid = lo + (hi - lo) / 2, scalar = rd32(pack->data + pack->cjk_offset + mid * 76);
                if (scalar < cp) lo = mid + 1; else hi = mid;
            }
            if (pack && lo < pack->cjk_count && rd32(pack->data + pack->cjk_offset + lo * 76) == cp) {
                if (n + 4 >= size) break;
                out[n++] = 0xF1; out[n++] = 0xC5;
                out[n++] = (unsigned char)(lo / 240);
                out[n++] = (unsigned char)(lo % 240);
            } else if (cp == '(' || cp == ')') {   /* no brackets in the font: "a (b)" as "a, b" (pe_gametext.h) */
                if (cp == '(' && n && out[n - 1] == 0x0F && n + 1 < size) out[n - 1] = 0x4B, out[n++] = 0x0F;
            } else {
                out[n++] = cp < 128 ? 0x0F : 0x2C;
            }
        }
    }
    out[n] = 0xFF;
    return n;
}

const PeLangCodec g_pe1_lang_codec = {
    0xFF,
    pe1_decode_key_utf8,
    pe1_encode_utf8,
};
