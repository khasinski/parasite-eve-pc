/* Game-agnostic UTF-8 / native glyph bridge for pe_lang (zero pe1/ includes).
 * Supports first-class UTF-8 UI entries ("utf8/<key>") directly without bytecode decoding, and
 * delegates native game-glyph keys to the active PeLangCodec registered by adapters/<game>/. */
#include <stdio.h>
#include <string.h>

#include "pe_lang_adapter.h"
#include "pe_lang_text.h"

const char *pe_lang_text_utf8(PeLangPack *pack, const char *key) {
    char ukey[160];
    const unsigned char *direct;
    if (!pack || !key || !*key) return NULL;
    if (snprintf(ukey, sizeof ukey, "utf8/%s", key) < (int)sizeof ukey) {
        direct = pe_lang_pack_find(pack, ukey);
        if (direct) return (const char *)direct;
    }
    return pe_lang_codec()->decode_key_utf8(pack, key);
}

unsigned pe_lang_text_encode(const PeLangPack *pack, unsigned char *out, unsigned size, const char *text) {
    return pe_lang_codec()->encode_utf8(pack, out, size, text);
}
