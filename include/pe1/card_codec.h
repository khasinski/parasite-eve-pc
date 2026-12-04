#ifndef PE1_CARD_CODEC_H
#define PE1_CARD_CODEC_H
/* Card codecs: one table row per file format an emulator or card reader produces. A codec
 * recognises a file by its size and contents (never by its extension), lists what it holds as
 * candidates, and can write a raw card back for export. Pure functions on bytes.
 *
 * Adding a format is a row in card_codec.c and a fixture in tests/card_import_test.c. */
#include "pe1/card_model.h"

typedef enum CardFormat {
    CARD_FORMAT_UNKNOWN,
    CARD_FORMAT_RAW,       /* .mcd .mcr .srm .mc .ps .bin: a 128 KB card */
    CARD_FORMAT_GME,       /* .gme: DexDrive header + card */
    CARD_FORMAT_MCS,       /* .mcs .psx: one directory frame + one save */
    CARD_FORMAT_SAVE,      /* one 8 KB block, as the port stores each save */
} CardFormat;

typedef struct CardCodec {
    CardFormat format;
    const char *name;          /* for the import screen: "Memory card (.mcd, .mcr, .srm)" */
    size_t size;               /* the file's exact size */
    size_t offset;             /* where the card, or the save's frame or block, starts */
} CardCodec;

/* One file found in the source: a save of any game, readable or not. */
typedef struct CardCandidate {
    int source_slot;                    /* 0..14 on a card; 0 for a single save */
    int blocks;                         /* 0 when its block links are broken */
    int frame_ok;                       /* directory frame checksum (cards and .mcs only) */
    char name[CARD_NAME_LENGTH + 1];    /* "" when the format holds no name */
    uint8_t block[CARD_BLOCK_SIZE];     /* its data when it is one block long */
} CardCandidate;

/* The format's name for the import screen: "Memory card (.mcd, .mcr, .srm)". */
const char *CardCodec_FormatName(CardFormat format);

/* The codec for these bytes, or NULL when no format matches. */
const CardCodec *CardCodec_Detect(const uint8_t *bytes, size_t size);

/* Lists every file in the source, in card order. file_name is the source's own file name,
 * which names a single 8 KB save when it looks like a save name (NULL is fine). Returns how many
 * candidates were written (at most max), or -1 when the bytes are no known format. */
int CardCodec_Read(const uint8_t *bytes, size_t size, const char *file_name,
                   CardCandidate *out, int max, CardFormat *format);

/* A raw 128 KB card holding the given one-block saves in slots 0..n-1. Returns 0 when n is
 * more than a card holds or a save isn't one block. */
int CardCodec_WriteImage(const CardCandidate *saves, int n, uint8_t out[CARD_IMAGE_SIZE]);

#endif
