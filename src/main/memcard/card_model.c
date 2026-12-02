/* PS1 memory card model (pe1/card_model.h). */
#include "pe1/card_model.h"

#include <string.h>

static uint32_t read32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static void write32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }

uint8_t CardModel_FrameChecksum(const uint8_t *frame) {
    uint8_t x = 0;
    for (int i = 0; i < CARD_FRAME_SIZE - 1; ++i) x ^= frame[i];
    return x;
}

int CardModel_IsImage(const uint8_t *card) {
    return card && card[0] == 'M' && card[1] == 'C';
}

void CardModel_ReadEntry(const uint8_t *card, int slot, CardDirEntry *out) {
    const uint8_t *frame = card + (slot + 1) * CARD_FRAME_SIZE;
    memset(out, 0, sizeof(*out));
    out->state = frame[0];
    out->size = read32(frame + 4);
    out->next = (uint16_t)(frame[8] | frame[9] << 8);
    for (int i = 0; i < CARD_NAME_LENGTH && frame[0x0A + i]; ++i) out->name[i] = (char)frame[0x0A + i];
    out->checksum_ok = CardModel_FrameChecksum(frame) == frame[CARD_FRAME_SIZE - 1];
}

int CardModel_Chain(const uint8_t *card, int first, int chain[CARD_SLOTS]) {
    CardDirEntry entry;
    int seen[CARD_SLOTS] = {0}, count = 0, slot = first;
    uint32_t size;
    if (first < 0 || first >= CARD_SLOTS) return 0;
    CardModel_ReadEntry(card, first, &entry);
    if (entry.state != CARD_FRAME_FIRST) return 0;
    size = entry.size;
    for (;;) {
        if (slot < 0 || slot >= CARD_SLOTS || seen[slot]) return 0;
        seen[slot] = 1;
        chain[count++] = slot;
        CardModel_ReadEntry(card, slot, &entry);
        if (count > 1 && entry.state != CARD_FRAME_MIDDLE && entry.state != CARD_FRAME_LAST) return 0;
        if (entry.next == 0xFFFF) break;
        slot = entry.next;
    }
    /* A last block must end the chain, and a multi-block chain must end on one. */
    if (count > 1 && entry.state != CARD_FRAME_LAST) return 0;
    if (size != (uint32_t)count * CARD_BLOCK_SIZE) return 0;
    return count;
}

static void seal(uint8_t *frame) { frame[CARD_FRAME_SIZE - 1] = CardModel_FrameChecksum(frame); }

void CardModel_Blank(uint8_t card[CARD_IMAGE_SIZE]) {
    memset(card, 0, CARD_IMAGE_SIZE);
    card[0] = 'M';
    card[1] = 'C';
    seal(card);
    for (int i = 1; i <= CARD_SLOTS; ++i) {
        uint8_t *frame = card + i * CARD_FRAME_SIZE;
        frame[0] = CARD_FRAME_FREE;
        frame[8] = frame[9] = 0xFF;
        seal(frame);
    }
    for (int i = 16; i <= 35; ++i) {               /* the broken-sector list: none */
        uint8_t *frame = card + i * CARD_FRAME_SIZE;
        write32(frame, 0xFFFFFFFFu);
        frame[8] = frame[9] = 0xFF;
        seal(frame);
    }
    memcpy(card + 63 * CARD_FRAME_SIZE, card, CARD_FRAME_SIZE);   /* the write-test frame */
}

void CardModel_WriteSingle(uint8_t *card, int slot, const char *name) {
    uint8_t *frame = card + (slot + 1) * CARD_FRAME_SIZE;
    memset(frame, 0, CARD_FRAME_SIZE);
    frame[0] = CARD_FRAME_FIRST;
    write32(frame + 4, CARD_BLOCK_SIZE);
    frame[8] = frame[9] = 0xFF;
    for (int i = 0; i < CARD_NAME_LENGTH && name[i]; ++i) frame[0x0A + i] = (uint8_t)name[i];
    seal(frame);
}

/* Shift-JIS full-width forms of ASCII: 0x8140 space, 0x8143.. punctuation, 0x824F.. digits and
 * letters. Only what save titles use; anything else is dropped. */
static char sjis_ascii(unsigned lead, unsigned trail) {
    unsigned code = lead << 8 | trail;
    if (code >= 0x824F && code <= 0x8258) return (char)('0' + code - 0x824F);
    if (code >= 0x8260 && code <= 0x8279) return (char)('A' + code - 0x8260);
    if (code >= 0x8281 && code <= 0x829A) return (char)('a' + code - 0x8281);
    switch (code) {
    case 0x8140: return ' ';
    case 0x8141: case 0x8143: return ',';
    case 0x8142: case 0x8144: return '.';
    case 0x8146: return ':';
    case 0x8147: return ';';
    case 0x8148: return '?';
    case 0x8149: return '!';
    case 0x815B: case 0x817C: case 0x815D: return '-';
    case 0x815E: return '/';
    case 0x8166: return '\'';
    case 0x8168: return '"';
    case 0x8169: return '(';
    case 0x816A: return ')';
    case 0x816D: return '[';
    case 0x816E: return ']';
    case 0x817B: return '+';
    case 0x8181: return '=';
    case 0x8193: return '%';
    case 0x8194: return '#';
    case 0x8195: return '&';
    case 0x8196: return '*';
    case 0x8197: return '@';
    default: return 0;
    }
}

size_t CardModel_SaveTitle(const uint8_t *block, char *out, size_t size) {
    size_t n = 0;
    if (!out || !size) return 0;
    out[0] = '\0';
    if (!block) return 0;
    for (int i = 4; i < 4 + 64 && block[i]; ++i) {
        unsigned b = block[i];
        char c = 0;
        if ((b >= 0x81 && b <= 0x9F) || (b >= 0xE0 && b <= 0xFC)) {
            if (i + 1 >= 4 + 64) break;
            c = sjis_ascii(b, block[++i]);
        } else if (b >= 0x20 && b < 0x7F) {
            c = (char)b;
        }
        if (!c || (c == ' ' && (n == 0 || out[n - 1] == ' '))) continue;
        if (n + 1 >= size) break;
        out[n++] = c;
    }
    while (n && out[n - 1] == ' ') --n;
    out[n] = '\0';
    return n;
}
