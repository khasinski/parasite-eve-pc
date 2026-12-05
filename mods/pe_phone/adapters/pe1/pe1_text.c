/* Parasite Eve 1 text codec and save-phone dialogue recognizers.
 * Pure: uses only pe_gametext.h (no runtime game state), so unit tests can link it alone. */
#include <string.h>

#include "pe_gametext.h"
#include "../../pe_phone_core.h"

#define PE_GLYPH_STAR     0x0Du   /* pe1/pe_charset.h; pe_glyph() has no '*' */
#define PE_GLYPH_END_PAGE 0xF9u

static uint8_t pe1_glyph_of(char c) { return c == '*' ? PE_GLYPH_STAR : pe_glyph(c); }

void pe1_text_register(void) {
    static PePhoneTextCodec s_codec;
    s_codec.encode_char = pe1_glyph_of;
    s_codec.space = PE_PHONE_GLYPH_SPACE;
    s_codec.newline = G_NEWLINE;
    s_codec.end = G_END;
    s_codec.name = PE_PHONE_GLYPH_NAME;
    s_codec.colon = pe_glyph(':');
    pe_phone_text_set_codec(&s_codec);
}

int pe_phone_use_option(const uint8_t *m) {
    char ascii[400];
    int i, choice = -1, option = 0;
    if (!m) return -1;
    for (i = 0; i < 380 && m[i] != G_END && m[i] != PE_GLYPH_END_PAGE; ++i)
        if (m[i] == G_CODE && m[i + 1] == G_CHOICE) { choice = i + 3; break; }
    if (choice < 0) return -1;
    for (i = choice; i < 380 && m[i] != G_END && m[i] != PE_GLYPH_END_PAGE; ++option) {
        uint8_t line[64];
        int n = 0;
        while (i < 380 && m[i] != G_NEWLINE && m[i] != G_END && m[i] != PE_GLYPH_END_PAGE && n < 62) line[n++] = m[i++];
        line[n] = G_END;
        pe_text_to_ascii(ascii, sizeof ascii, line);
        if (strstr(ascii, "Use the phone")) return option;
        if (m[i] == G_NEWLINE) ++i;
    }
    return -1;
}

int pe_phone_save_question(const uint8_t *m) {
    char ascii[400];
    int i, choice2 = 0;
    if (!m) return 0;
    for (i = 0; i < 380 && m[i] != G_END && m[i] != PE_GLYPH_END_PAGE; ++i)
        if (m[i] == G_CODE && m[i + 1] == G_CHOICE && m[i + 2] == 2) choice2 = 1;
    if (!choice2) return 0;
    pe_text_to_ascii(ascii, sizeof ascii, m);
    if (!strstr(ascii, "Will you save your progress?")) return 0;
    return m[0] == PE_PHONE_GLYPH_NAME ? 2 : 1;
}
