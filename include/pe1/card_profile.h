#ifndef PE1_CARD_PROFILE_H
#define PE1_CARD_PROFILE_H
/* Game profile: what makes a candidate an importable save of one Parasite Eve release. The card
 * model and codecs know nothing about the game; everything game-specific is here, so another
 * release is another profile, not a fork. */
#include "pe1/card_codec.h"

/* Why a candidate is or isn't imported. The first group comes from the profile, the second from
 * the planner. Front ends turn these into words; CardVerdict_Text is the default English. */
typedef enum CardVerdict {
    CARD_OK = 0,
    CARD_OTHER_GAME,        /* another game's file */
    CARD_OTHER_RELEASE,     /* Parasite Eve, but the other release (USA / Japan) */
    CARD_BAD_LINKS,         /* the card's block links for it are broken */
    CARD_TOO_BIG,           /* more than one block: not a Parasite Eve save */
    CARD_BAD_NAME,          /* named like a save, but not a slot the game can use */
    CARD_NOT_A_SAVE,        /* no PlayStation save header */
    CARD_DAMAGED,           /* the game's CRC-16 doesn't match */
    CARD_ALREADY_THERE,     /* planner: the same save is already on a card */
    CARD_NO_ROOM,           /* planner: no free slot left */
    CARD_SKIPPED,           /* planner: the player unticked it */
} CardVerdict;

typedef struct CardProfile {
    const char *prefix;     /* the save names' first 12 characters */
    const char *release;    /* for messages */
} CardProfile;

extern const CardProfile g_CardProfileUsa;     /* "BASLUS-00662" */
extern const CardProfile g_CardProfileJapan;   /* "BISLPS-01230" */

#define CARD_SAVE_CRC_OFFSET 0x1C8C

/* The game's save CRC-16 (Save_CalcCrc16 in save_flow.c) over the block with the stored CRC
 * word at 0x1C8C counted as zero. */
uint16_t CardProfile_Crc(const uint8_t block[CARD_BLOCK_SIZE]);

/* CARD_OK when the candidate is an intact save of this profile's release. */
CardVerdict CardProfile_Check(const CardProfile *profile, const CardCandidate *candidate);

const char *CardVerdict_Text(CardVerdict verdict);

#endif
