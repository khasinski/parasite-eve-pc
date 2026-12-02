/* Card codecs (pe1/card_codec.h). */
#include "pe1/card_codec.h"

#include <string.h>

#define GME_HEADER 0xF40
#define MCS_HEADER CARD_FRAME_SIZE

static const CardCodec s_codecs[] = {
    {CARD_FORMAT_RAW, "Memory card (.mcd, .mcr, .srm)", CARD_IMAGE_SIZE, 0},
    {CARD_FORMAT_GME, "DexDrive card (.gme)", GME_HEADER + CARD_IMAGE_SIZE, GME_HEADER},
    {CARD_FORMAT_MCS, "Single save (.mcs)", MCS_HEADER + CARD_BLOCK_SIZE, MCS_HEADER},
    {CARD_FORMAT_SAVE, "Save file", CARD_BLOCK_SIZE, 0},
};

/* A PS1 save's data opens with "SC" (its title frame). */
static int is_save(const uint8_t *block) { return block[0] == 'S' && block[1] == 'C'; }

static int matches(const CardCodec *codec, const uint8_t *bytes, size_t size) {
    if (size != codec->size) return 0;
    const uint8_t *at = bytes + codec->offset;
    switch (codec->format) {
    case CARD_FORMAT_RAW:
    case CARD_FORMAT_GME: return CardModel_IsImage(at);
    case CARD_FORMAT_MCS: return bytes[0] == CARD_FRAME_FIRST && is_save(at);
    case CARD_FORMAT_SAVE: return is_save(at);
    default: return 0;
    }
}

const char *CardCodec_FormatName(CardFormat format) {
    for (size_t i = 0; i < sizeof(s_codecs) / sizeof(s_codecs[0]); ++i)
        if (s_codecs[i].format == format) return s_codecs[i].name;
    return "Unknown file";
}

const CardCodec *CardCodec_Detect(const uint8_t *bytes, size_t size) {
    if (!bytes) return NULL;
    for (size_t i = 0; i < sizeof(s_codecs) / sizeof(s_codecs[0]); ++i)
        if (matches(&s_codecs[i], bytes, size)) return &s_codecs[i];
    return NULL;
}

/* The base name of a path, if it is a 20-character name; "" otherwise. */
static void name_from_file(const char *file_name, char out[CARD_NAME_LENGTH + 1]) {
    const char *base = file_name;
    out[0] = '\0';
    if (!file_name) return;
    for (const char *p = file_name; *p; ++p) if (*p == '/' || *p == '\\') base = p + 1;
    if (strlen(base) == CARD_NAME_LENGTH) memcpy(out, base, CARD_NAME_LENGTH + 1);
}

int CardCodec_Read(const uint8_t *bytes, size_t size, const char *file_name,
                   CardCandidate *out, int max, CardFormat *format) {
    const CardCodec *codec = CardCodec_Detect(bytes, size);
    int count = 0;
    if (format) *format = codec ? codec->format : CARD_FORMAT_UNKNOWN;
    if (!codec) return -1;
    if (max <= 0) return 0;
    const uint8_t *at = bytes + codec->offset;

    if (codec->format == CARD_FORMAT_SAVE || codec->format == CARD_FORMAT_MCS) {
        CardCandidate *c = &out[0];
        memset(c, 0, sizeof(*c));
        c->blocks = 1;
        memcpy(c->block, at, CARD_BLOCK_SIZE);
        if (codec->format == CARD_FORMAT_MCS) {
            /* The header is the save's directory frame from the card it came from. */
            for (int i = 0; i < CARD_NAME_LENGTH && bytes[0x0A + i]; ++i) c->name[i] = (char)bytes[0x0A + i];
            c->frame_ok = CardModel_FrameChecksum(bytes) == bytes[CARD_FRAME_SIZE - 1];
            uint32_t length = bytes[4] | bytes[5] << 8 | bytes[6] << 16 | (uint32_t)bytes[7] << 24;
            if (length != CARD_BLOCK_SIZE) c->blocks = 0;
        } else {
            name_from_file(file_name, c->name);
            c->frame_ok = 1;
        }
        return 1;
    }

    for (int slot = 0; slot < CARD_SLOTS && count < max; ++slot) {
        CardDirEntry entry;
        int chain[CARD_SLOTS];
        CardModel_ReadEntry(at, slot, &entry);
        if (entry.state != CARD_FRAME_FIRST) continue;
        CardCandidate *c = &out[count++];
        memset(c, 0, sizeof(*c));
        c->source_slot = slot;
        c->frame_ok = entry.checksum_ok;
        memcpy(c->name, entry.name, sizeof(c->name));
        c->blocks = CardModel_Chain(at, slot, chain);
        if (c->blocks == 1) memcpy(c->block, at + (slot + 1) * CARD_BLOCK_SIZE, CARD_BLOCK_SIZE);
    }
    return count;
}

int CardCodec_WriteImage(const CardCandidate *saves, int n, uint8_t out[CARD_IMAGE_SIZE]) {
    if (n < 0 || n > CARD_SLOTS) return 0;
    for (int i = 0; i < n; ++i) if (saves[i].blocks != 1 || !saves[i].name[0]) return 0;
    CardModel_Blank(out);
    for (int i = 0; i < n; ++i) {
        CardModel_WriteSingle(out, i, saves[i].name);
        memcpy(out + (i + 1) * CARD_BLOCK_SIZE, saves[i].block, CARD_BLOCK_SIZE);
    }
    return 1;
}
