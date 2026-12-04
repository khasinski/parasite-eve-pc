/* Game profile (pe1/card_profile.h). */
#include "pe1/card_profile.h"

#include <string.h>

const CardProfile g_CardProfileUsa = {"BASLUS-00662", "North American"};
const CardProfile g_CardProfileJapan = {"BISLPS-01230", "Japanese"};
static const CardProfile *const s_profiles[] = {&g_CardProfileUsa, &g_CardProfileJapan};

#define PREFIX_LENGTH 12

uint16_t CardProfile_Crc(const uint8_t block[CARD_BLOCK_SIZE]) {
    uint32_t crc = 0xFFFF;
    for (uint32_t i = 0; i < CARD_BLOCK_SIZE; ++i) {
        uint8_t byte = i >= CARD_SAVE_CRC_OFFSET && i < CARD_SAVE_CRC_OFFSET + 4 ? 0 : block[i];
        crc ^= (uint32_t)byte << 8;
        for (int bit = 0; bit < 8; ++bit) crc = crc & 0x8000 ? (crc << 1) ^ 0x1021 : crc << 1;
    }
    return (uint16_t)(~crc & 0xFFFF);
}

static uint32_t stored_crc(const uint8_t *block) {
    const uint8_t *p = block + CARD_SAVE_CRC_OFFSET;
    return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

CardVerdict CardProfile_Check(const CardProfile *profile, const CardCandidate *c) {
    const char *name = c->name;
    if (*name && strncmp(name, profile->prefix, PREFIX_LENGTH)) {
        for (size_t i = 0; i < sizeof(s_profiles) / sizeof(s_profiles[0]); ++i)
            if (!strncmp(name, s_profiles[i]->prefix, PREFIX_LENGTH)) return CARD_OTHER_RELEASE;
        return CARD_OTHER_GAME;
    }
    if (c->blocks == 0) return CARD_BAD_LINKS;
    if (c->blocks > 1) return CARD_TOO_BIG;
    /* A name, when the format has one, must be a slot the game lists: 20 characters, a style
     * digit (0 normal, 1 clear data) and a slot letter A..O. */
    if (*name && (strlen(name) != CARD_NAME_LENGTH || (name[18] != '0' && name[18] != '1') ||
                  name[19] < 'A' || name[19] > 'O'))
        return CARD_BAD_NAME;
    if (c->block[0] != 'S' || c->block[1] != 'C') return CARD_NOT_A_SAVE;
    if (stored_crc(c->block) != CardProfile_Crc(c->block)) return CARD_DAMAGED;
    return CARD_OK;
}

const char *CardVerdict_Text(CardVerdict verdict) {
    switch (verdict) {
    case CARD_OK: return "Ready to import";
    case CARD_OTHER_GAME: return "Another game's save";
    case CARD_OTHER_RELEASE: return "A save from the other release of Parasite Eve";
    case CARD_BAD_LINKS: return "Damaged on the card (broken block links)";
    case CARD_TOO_BIG: return "Not a Parasite Eve save (more than one block)";
    case CARD_BAD_NAME: return "Not a slot the game can use";
    case CARD_NOT_A_SAVE: return "Not a PlayStation save";
    case CARD_DAMAGED: return "Damaged (checksum doesn't match)";
    case CARD_ALREADY_THERE: return "Already on your memory card";
    case CARD_NO_ROOM: return "No free slot left";
    case CARD_SKIPPED: return "Not selected";
    }
    return "Unknown";
}
