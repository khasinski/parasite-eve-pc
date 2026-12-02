#ifndef PE1_CARD_MODEL_H
#define PE1_CARD_MODEL_H
/* PS1 memory card model: generic facts about a 128 KB card, with nothing Parasite Eve specific.
 * Part of the save import (card model -> codecs -> game profile -> planner); pure functions on
 * bytes, no files, no UI.
 *
 * A card is 16 blocks of 8 KB. Block 0 is the directory: frame 0 holds "MC", frames 1..15 describe
 * blocks 1..15, one 128-byte frame each. A frame is little-endian: u32 state, u32 size of the whole
 * file (first block only), u16 next block's frame index minus one (0xFFFF ends the chain), the file
 * name (up to 20 characters at 0x0A), and at 0x7F the XOR of bytes 0x00..0x7E. */
#include <stddef.h>
#include <stdint.h>

#define CARD_BLOCK_SIZE 0x2000
#define CARD_FRAME_SIZE 0x80
#define CARD_BLOCKS 16
#define CARD_SLOTS 15
#define CARD_IMAGE_SIZE (CARD_BLOCKS * CARD_BLOCK_SIZE)
#define CARD_NAME_LENGTH 20

enum {
    CARD_FRAME_FIRST = 0x51,    /* in use: a file's first block */
    CARD_FRAME_MIDDLE = 0x52,
    CARD_FRAME_LAST = 0x53,
    CARD_FRAME_FREE = 0xA0,
};

typedef struct CardDirEntry {
    uint8_t state;                      /* CARD_FRAME_* */
    uint32_t size;                      /* the whole file's bytes, on its first block */
    uint16_t next;                      /* next block's slot (0..14), 0xFFFF at the end */
    char name[CARD_NAME_LENGTH + 1];
    int checksum_ok;
} CardDirEntry;

/* Whether the bytes are a card image: "MC" at the start of the directory. */
int CardModel_IsImage(const uint8_t *card);

/* Slot is 0..14 (directory frame slot + 1). */
void CardModel_ReadEntry(const uint8_t *card, int slot, CardDirEntry *out);

/* Follows a file's blocks from its first slot. Returns how many blocks it has, with their slots
 * in chain[], or 0 when the chain is broken: a link out of range, a loop, a block that isn't in
 * use, or a size that doesn't match the block count. */
int CardModel_Chain(const uint8_t *card, int first, int chain[CARD_SLOTS]);

/* A formatted card with every slot free, as the save editor writes one. */
void CardModel_Blank(uint8_t card[CARD_IMAGE_SIZE]);

/* Writes slot's frame as a one-block file's first block, with its checksum. */
void CardModel_WriteSingle(uint8_t *card, int slot, const char *name);

/* A save's own title (the 64 Shift-JIS bytes at 0x04 of its first block, as the PlayStation's
 * card manager shows it) in ASCII for a host font: full-width letters, digits and punctuation
 * become their ASCII forms, runs of spaces one space, and other characters are dropped. Returns
 * the length written; out is always terminated. */
size_t CardModel_SaveTitle(const uint8_t *block, char *out, size_t size);

/* The frame's XOR checksum, as stored at 0x7F. */
uint8_t CardModel_FrameChecksum(const uint8_t *frame);

#endif
