/* Save import step 2: card model, codecs, game profile and planner, without files or UI.
 *
 * The golden fixture is a real PS1 card, save-editor/samples/Parasite_Eve_PS1_Sample_Card.srm,
 * with its 7 saves also stored the port's way in save-editor/samples/bu00. Every other fixture is
 * built from it here: a DexDrive .gme, an .mcs, another game's file, the other release's save, a
 * damaged block, broken links, a multi-block file and a bad directory frame.
 * Usage: test-card-import <save-editor/samples folder>. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pe1/card_codec.h"
#include "pe1/card_model.h"
#include "pe1/card_plan.h"
#include "pe1/card_profile.h"

static const char *const s_names[7] = {
    "BASLUS-006620000000A", "BASLUS-006620000000B", "BASLUS-006620000000C", "BASLUS-006620000000D",
    "BASLUS-006620000000E", "BASLUS-006620000000F", "BASLUS-006620000001G",
};
static uint8_t s_card[CARD_IMAGE_SIZE];
static uint8_t s_saves[7][CARD_BLOCK_SIZE];
static CardCandidate s_c[CARD_PLAN_MAX];

static size_t load(const char *dir, const char *name, uint8_t *out, size_t capacity) {
    char path[4096];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    FILE *f = fopen(path, "rb");
    assert(f);
    size_t n = fread(out, 1, capacity, f);
    fclose(f);
    return n;
}

static void seal(uint8_t *frame) { frame[CARD_FRAME_SIZE - 1] = CardModel_FrameChecksum(frame); }
static uint8_t *frame_of(uint8_t *card, int slot) { return card + (slot + 1) * CARD_FRAME_SIZE; }
static void set_name(uint8_t *card, int slot, const char *name) {
    uint8_t *f = frame_of(card, slot);
    memset(f + 0x0A, 0, CARD_NAME_LENGTH);
    memcpy(f + 0x0A, name, strlen(name));
    seal(f);
}
static void store_crc(uint8_t *block) {
    uint16_t crc = CardProfile_Crc(block);
    memset(block + CARD_SAVE_CRC_OFFSET, 0, 4);
    block[CARD_SAVE_CRC_OFFSET] = crc & 0xFF;
    block[CARD_SAVE_CRC_OFFSET + 1] = crc >> 8;
}

static int read_card(const uint8_t *card) {
    CardFormat format;
    int n = CardCodec_Read(card, CARD_IMAGE_SIZE, "anything.srm", s_c, CARD_PLAN_MAX, &format);
    assert(format == CARD_FORMAT_RAW);
    return n;
}

static void test_golden(const char *samples) {
    char dir[4096];
    snprintf(dir, sizeof(dir), "%s/bu00", samples);
    assert(load(samples, "Parasite_Eve_PS1_Sample_Card.srm", s_card, sizeof(s_card)) == CARD_IMAGE_SIZE);
    for (int i = 0; i < 7; ++i) assert(load(dir, s_names[i], s_saves[i], CARD_BLOCK_SIZE) == CARD_BLOCK_SIZE);

    /* The real card reads as 7 intact saves, byte-identical to the port's files. */
    assert(read_card(s_card) == 7);
    for (int i = 0; i < 7; ++i) {
        assert(s_c[i].source_slot == i && s_c[i].blocks == 1 && s_c[i].frame_ok);
        assert(!strcmp(s_c[i].name, s_names[i]));
        assert(!memcmp(s_c[i].block, s_saves[i], CARD_BLOCK_SIZE));
        assert(CardProfile_Check(&g_CardProfileUsa, &s_c[i]) == CARD_OK);
        assert(CardProfile_Crc(s_saves[i]) == (s_saves[i][0x1C8C] | s_saves[i][0x1C8D] << 8));
    }
}

static void test_title(void) {
    char title[80];
    /* The game's own title: full-width "PE-01/00:59:59/DAY2" and a trailing full-width space. */
    assert(CardModel_SaveTitle(s_saves[0], title, sizeof(title)) == strlen("PE-01/00:59:59/DAY2"));
    assert(!strcmp(title, "PE-01/00:59:59/DAY2"));
    static uint8_t block[CARD_BLOCK_SIZE];
    memcpy(block, "SC\x11\x01" "FINAL\x81\x40\x81\x40" "\x82\x65\x82\x65\x82\x56" "\x88\x9f" "!", 4 + 18);
    assert(CardModel_SaveTitle(block, title, sizeof(title)) && !strcmp(title, "FINAL FF7!"));
    assert(CardModel_SaveTitle(block, title, 6) == 5 && !strcmp(title, "FINAL"));
    assert(!CardModel_SaveTitle(NULL, title, sizeof(title)) && !title[0]);
    assert(!strcmp(CardCodec_FormatName(CARD_FORMAT_GME), "DexDrive card (.gme)"));
}

static void test_codecs(void) {
    static uint8_t gme[0xF40 + CARD_IMAGE_SIZE], mcs[CARD_FRAME_SIZE + CARD_BLOCK_SIZE], junk[CARD_IMAGE_SIZE];
    CardFormat format;

    /* DexDrive: a header, then the same card. */
    memcpy(gme, "123-456-STD", 11);
    memcpy(gme + 0xF40, s_card, CARD_IMAGE_SIZE);
    assert(CardCodec_Detect(gme, sizeof(gme))->format == CARD_FORMAT_GME);
    assert(CardCodec_Read(gme, sizeof(gme), NULL, s_c, CARD_PLAN_MAX, &format) == 7 && format == CARD_FORMAT_GME);
    assert(!memcmp(s_c[6].block, s_saves[6], CARD_BLOCK_SIZE) && !strcmp(s_c[6].name, s_names[6]));

    /* .mcs: the save's directory frame, then its block. */
    memcpy(mcs, frame_of(s_card, 2), CARD_FRAME_SIZE);
    memcpy(mcs + CARD_FRAME_SIZE, s_saves[2], CARD_BLOCK_SIZE);
    assert(CardCodec_Read(mcs, sizeof(mcs), "renamed.bin", s_c, CARD_PLAN_MAX, &format) == 1 && format == CARD_FORMAT_MCS);
    assert(!strcmp(s_c[0].name, s_names[2]) && s_c[0].frame_ok && s_c[0].blocks == 1);
    assert(CardProfile_Check(&g_CardProfileUsa, &s_c[0]) == CARD_OK);

    /* A port save file: named by its own file name when that is a save name, else unnamed. */
    assert(CardCodec_Read(s_saves[1], CARD_BLOCK_SIZE, "/cards/bu00/BASLUS-006620000000B", s_c, 1, &format) == 1);
    assert(format == CARD_FORMAT_SAVE && !strcmp(s_c[0].name, s_names[1]));
    assert(CardCodec_Read(s_saves[1], CARD_BLOCK_SIZE, "C:\\saves\\slot b.bin", s_c, 1, &format) == 1);
    assert(!s_c[0].name[0] && CardProfile_Check(&g_CardProfileUsa, &s_c[0]) == CARD_OK);

    /* Content decides, not the extension; anything else is no format. */
    memset(junk, 0x5A, sizeof(junk));
    assert(!CardCodec_Detect(junk, sizeof(junk)));
    assert(CardCodec_Read(junk, sizeof(junk), "card.mcd", s_c, CARD_PLAN_MAX, &format) == -1 && format == CARD_FORMAT_UNKNOWN);
    assert(!CardCodec_Detect(s_card, CARD_IMAGE_SIZE - 1));
    assert(!CardCodec_Detect(NULL, 0));
    assert(CardCodec_Read(s_card, CARD_IMAGE_SIZE, NULL, s_c, 3, NULL) == 3);   /* stops at max */
}

static void test_profile(void) {
    static uint8_t card[CARD_IMAGE_SIZE];
    CardCandidate c;

    /* Another game, the other release, and the same from the Japanese release's side. */
    memcpy(card, s_card, sizeof(card));
    set_name(card, 0, "BESCES-01234GAMEDATA");
    set_name(card, 1, "BISLPS-012300000000B");
    assert(read_card(card) == 7);
    assert(CardProfile_Check(&g_CardProfileUsa, &s_c[0]) == CARD_OTHER_GAME);
    assert(CardProfile_Check(&g_CardProfileUsa, &s_c[1]) == CARD_OTHER_RELEASE);
    assert(CardProfile_Check(&g_CardProfileJapan, &s_c[1]) == CARD_OK);
    assert(CardProfile_Check(&g_CardProfileJapan, &s_c[2]) == CARD_OTHER_RELEASE);

    /* Not a slot the game lists: letter past O, a style digit that isn't 0 or 1. */
    set_name(card, 2, "BASLUS-006620000000P");
    set_name(card, 3, "BASLUS-006620000007D");
    assert(read_card(card) == 7);
    assert(CardProfile_Check(&g_CardProfileUsa, &s_c[2]) == CARD_BAD_NAME);
    assert(CardProfile_Check(&g_CardProfileUsa, &s_c[3]) == CARD_BAD_NAME);

    /* Damaged data, a damaged CRC word, no save header. */
    c = (CardCandidate){.blocks = 1};
    strcpy(c.name, s_names[0]);
    memcpy(c.block, s_saves[0], CARD_BLOCK_SIZE);
    c.block[0x400] ^= 1;
    assert(CardProfile_Check(&g_CardProfileUsa, &c) == CARD_DAMAGED);
    memcpy(c.block, s_saves[0], CARD_BLOCK_SIZE);
    c.block[CARD_SAVE_CRC_OFFSET + 2] = 1;               /* the high half must stay zero */
    assert(CardProfile_Check(&g_CardProfileUsa, &c) == CARD_DAMAGED);
    memcpy(c.block, s_saves[0], CARD_BLOCK_SIZE);
    c.block[0] = 'X';
    store_crc(c.block);
    assert(CardProfile_Check(&g_CardProfileUsa, &c) == CARD_NOT_A_SAVE);

    /* A bad directory checksum alone doesn't stop an intact save: the block CRC is the proof. */
    memcpy(card, s_card, sizeof(card));
    frame_of(card, 4)[CARD_FRAME_SIZE - 1] ^= 0xFF;
    assert(read_card(card) == 7 && !s_c[4].frame_ok);
    assert(CardProfile_Check(&g_CardProfileUsa, &s_c[4]) == CARD_OK);
}

static void test_links(void) {
    static uint8_t card[CARD_IMAGE_SIZE];
    int chain[CARD_SLOTS];
    uint8_t *f;

    /* Slots 7 and 8 become one two-block file named like a save: too big for Parasite Eve. */
    memcpy(card, s_card, sizeof(card));
    f = frame_of(card, 7);
    memset(f, 0, CARD_FRAME_SIZE);
    f[0] = CARD_FRAME_FIRST; f[5] = 0x40; f[8] = 8; f[9] = 0;      /* 0x4000 bytes, next slot 8 */
    memcpy(f + 0x0A, "BASLUS-006620000000H", 20); seal(f);
    f = frame_of(card, 8);
    memset(f, 0, CARD_FRAME_SIZE);
    f[0] = CARD_FRAME_LAST; f[8] = f[9] = 0xFF; seal(f);
    assert(CardModel_Chain(card, 7, chain) == 2 && chain[0] == 7 && chain[1] == 8);
    assert(read_card(card) == 8);                         /* the middle block isn't listed */
    assert(s_c[7].blocks == 2 && CardProfile_Check(&g_CardProfileUsa, &s_c[7]) == CARD_TOO_BIG);

    /* Broken: a link to a free slot, a loop, a size that disagrees with the chain. */
    f = frame_of(card, 7); f[8] = 9; seal(f);
    assert(CardModel_Chain(card, 7, chain) == 0);
    f = frame_of(card, 7); f[8] = 8; seal(f);
    f = frame_of(card, 8); f[0] = CARD_FRAME_MIDDLE; f[8] = 7; f[9] = 0; seal(f);
    assert(CardModel_Chain(card, 7, chain) == 0);
    f = frame_of(card, 0); f[5] = 0x40; seal(f);            /* one block claiming 16 KB */
    assert(read_card(card) == 8 && s_c[0].blocks == 0);
    assert(CardProfile_Check(&g_CardProfileUsa, &s_c[0]) == CARD_BAD_LINKS);
    assert(CardModel_Chain(card, 20, chain) == 0 && CardModel_Chain(card, 12, chain) == 0);
}

static void test_plan(void) {
    CardSlots slots;
    CardPlan plan;
    CardChoices choices = {NULL, -1};
    uint8_t take[CARD_PLAN_MAX];
    int n = read_card(s_card);

    /* Empty cards: every save keeps its letter and its clear-data style. */
    CardPlan_Make(&g_CardProfileUsa, s_c, n, NULL, NULL, &plan);
    assert(plan.count == 7 && plan.imports == 7);
    for (int i = 0; i < 7; ++i)
        assert(plan.items[i].verdict == CARD_OK && plan.items[i].card == 0 && plan.items[i].letter == i &&
               !strcmp(plan.items[i].target, s_names[i]));

    /* Slot A holds another save, and C holds this very save: A goes to the first free letter
     * without moving the others; C is skipped. Never an overwrite. */
    memset(&slots, 0, sizeof(slots));
    assert(CardPlan_NoteExisting(&slots, &g_CardProfileUsa, 0, "BASLUS-006620000001A", s_saves[6]) == 1);
    slots.hash[0][0] ^= 1;                               /* a different save in A */
    assert(CardPlan_NoteExisting(&slots, &g_CardProfileUsa, 0, s_names[2], s_saves[2]) == 1);
    assert(CardPlan_NoteExisting(&slots, &g_CardProfileUsa, 0, "notes.txt", s_saves[0]) == 0);
    assert(CardPlan_NoteExisting(&slots, &g_CardProfileUsa, 2, s_names[0], s_saves[0]) == 0);
    CardPlan_Make(&g_CardProfileUsa, s_c, n, &slots, &choices, &plan);
    assert(plan.imports == 6);
    assert(plan.items[2].verdict == CARD_ALREADY_THERE && plan.items[2].card == 0 && plan.items[2].letter == 2);
    assert(plan.items[0].verdict == CARD_OK && plan.items[0].card == 0 && plan.items[0].letter == 7);
    assert(!strcmp(plan.items[0].target, "BASLUS-006620000000H"));
    for (int i = 1; i < 7; ++i) if (i != 2) assert(plan.items[i].letter == i);

    /* Card 1 full: saves keep their letters on Card 2. Both full: no room, nothing placed. */
    memset(&slots, 0, sizeof(slots));
    for (int l = 0; l < CARD_SLOTS; ++l) { slots.used[0][l] = 1; slots.hash[0][l] = 100 + l; }
    CardPlan_Make(&g_CardProfileUsa, s_c, n, &slots, &choices, &plan);
    assert(plan.imports == 7 && plan.items[3].card == 1 && plan.items[3].letter == 3);
    for (int l = 0; l < CARD_SLOTS; ++l) { slots.used[1][l] = 1; slots.hash[1][l] = 200 + l; }
    CardPlan_Make(&g_CardProfileUsa, s_c, n, &slots, &choices, &plan);
    assert(plan.imports == 0);
    for (int i = 0; i < 7; ++i) assert(plan.items[i].verdict == CARD_NO_ROOM && plan.items[i].card == -1);

    /* Room for two: the first two in card order get them. */
    slots.used[1][9] = slots.used[1][10] = 0;
    CardPlan_Make(&g_CardProfileUsa, s_c, n, &slots, &choices, &plan);
    assert(plan.imports == 2 && plan.items[0].card == 1 && plan.items[0].letter == 9 && plan.items[1].letter == 10);
    assert(plan.items[2].verdict == CARD_NO_ROOM);

    /* Only Card 2 when the player picks it; unticked rows are skipped. */
    memset(take, 1, sizeof(take));
    take[1] = 0;
    choices = (CardChoices){take, 1};
    CardPlan_Make(&g_CardProfileUsa, s_c, n, NULL, &choices, &plan);
    assert(plan.imports == 6 && plan.items[1].verdict == CARD_SKIPPED && plan.items[0].card == 1);

    /* The same save twice in one source: one copy is imported, the other points at it. */
    memcpy(&s_c[7], &s_c[3], sizeof(s_c[0]));
    s_c[7].source_slot = 7;
    CardPlan_Make(&g_CardProfileUsa, s_c, 8, NULL, NULL, &plan);
    assert(plan.imports == 7 && plan.items[7].verdict == CARD_ALREADY_THERE && plan.items[7].letter == 3);

    /* Unnamed saves take free letters; the Japanese profile names them for its release. */
    CardCandidate loose[2] = {{.blocks = 1}, {.blocks = 1}};
    memcpy(loose[0].block, s_saves[0], CARD_BLOCK_SIZE);
    memcpy(loose[1].block, s_saves[1], CARD_BLOCK_SIZE);
    CardPlan_Make(&g_CardProfileJapan, loose, 2, NULL, NULL, &plan);
    assert(plan.imports == 2 && !strcmp(plan.items[1].target, "BISLPS-012300000000B"));

    /* A damaged directory entry: the intact save still imports, flagged, and the slot letter
     * read from that entry isn't trusted (E would be kept; it takes the first free slot). */
    {
        static uint8_t card[CARD_IMAGE_SIZE];
        memcpy(card, s_card, sizeof(card));
        frame_of(card, 4)[CARD_FRAME_SIZE - 1] ^= 0xFF;
        assert(read_card(card) == 7 && !s_c[4].frame_ok);
        CardPlan_Make(&g_CardProfileUsa, &s_c[4], 1, NULL, NULL, &plan);
        assert(plan.imports == 1 && plan.items[0].verdict == CARD_OK && plan.items[0].letter == 0);
        assert(plan.items[0].notes == CARD_NOTE_DIRECTORY && *CardPlan_NoteText(CARD_NOTE_DIRECTORY));
        CardPlan_Make(&g_CardProfileUsa, s_c, 7, NULL, NULL, &plan);
        assert(plan.imports == 7 && plan.items[4].letter == 4 && plan.items[4].notes == CARD_NOTE_DIRECTORY);
        assert(plan.items[3].notes == 0);
        read_card(s_card);
    }

    /* Every verdict has default words for the import screen. */
    for (int v = CARD_OTHER_GAME; v <= CARD_SKIPPED; ++v) assert(*CardVerdict_Text((CardVerdict)v));
}

static void test_export(void) {
    static uint8_t out[CARD_IMAGE_SIZE], blank[CARD_IMAGE_SIZE];
    CardCandidate saves[CARD_SLOTS + 1];
    int n = read_card(s_card);
    memcpy(saves, s_c, sizeof(CardCandidate) * (size_t)n);

    /* A blank card: "MC", 15 free slots, every frame's checksum right. */
    CardModel_Blank(blank);
    assert(CardModel_IsImage(blank));
    for (int slot = 0; slot < CARD_SLOTS; ++slot) {
        CardDirEntry e;
        CardModel_ReadEntry(blank, slot, &e);
        assert(e.state == CARD_FRAME_FREE && e.checksum_ok && e.next == 0xFFFF);
    }

    /* Export and read back: the same 7 saves, byte for byte. */
    assert(CardCodec_WriteImage(saves, n, out));
    assert(read_card(out) == 7);
    for (int i = 0; i < 7; ++i)
        assert(!strcmp(s_c[i].name, s_names[i]) && !memcmp(s_c[i].block, s_saves[i], CARD_BLOCK_SIZE) && s_c[i].frame_ok);
    assert(!CardCodec_WriteImage(saves, CARD_SLOTS + 1, out));
    saves[0].blocks = 2;
    assert(!CardCodec_WriteImage(saves, 1, out));
}

int main(int argc, char **argv) {
    assert(argc == 2);
    test_golden(argv[1]);
    test_title();
    test_codecs();
    test_profile();
    test_links();
    test_plan();
    test_export();
    puts("Card import: sample card golden, .gme/.mcs/save codecs, USA/Japan profiles, damage and link checks, planner and export passed.");
    return 0;
}
