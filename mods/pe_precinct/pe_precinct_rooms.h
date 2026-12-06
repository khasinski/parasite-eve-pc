/* Verified room tokens, M053 Day 1-2 script patch table, doorway zones, and examine spots
 * for the restored NYPD Police HQ rooms (Issue #241: M053, M054, M109, M110).
 *
 * Pure data + standalone M053 patcher so unit tests can run without linking the game runtime. */
#ifndef PE_PRECINCT_ROOMS_H
#define PE_PRECINCT_ROOMS_H

#include <stddef.h>
#include <stdint.h>

/* Room numbers (1-based, matching M###) */
enum {
    PE_PRECINCT_M052_OFFICE = 52,   /* Days 1-2: Wayne's Weapons Storage */
    PE_PRECINCT_M053_ARMORY = 53,   /* Days 1-2: Cut Armory / Supply Room (+ View 1 Ranking Board) */
    PE_PRECINCT_M054_GARAGE = 54,   /* Days 1-2: Cut Storage Garage */
    PE_PRECINCT_M108_OFFICE = 108,  /* Day 3:    Wayne's Weapons Storage */
    PE_PRECINCT_M109_ARMORY = 109,  /* Day 3:    Cut Armory / Supply Room (+ View 1 Ranking Board) */
    PE_PRECINCT_M110_GARAGE = 110,  /* Day 3:    Cut Storage Garage (Yellow Rat / Blackbird + chest) */
};

/* Retail room barcode tokens (Script_EncodeBarcode operands, US discs) */
#define PE_TOK_M052 0xA8005148u
#define PE_TOK_M053 0xA80051C8u
#define PE_TOK_M054 0xA8005248u
#define PE_TOK_M108 0xA8020448u
#define PE_TOK_M109 0xA80204C8u
#define PE_TOK_M110 0xA8021048u

/* SCRIPT_VAR_ROOM (V0x1) room IDs used by entry scripts */
#define PE_VAR_M052 0x34u
#define PE_VAR_M053 0x35u
#define PE_VAR_M054 0x36u
#define PE_VAR_M108 0x6Cu
#define PE_VAR_M109 0x6Du
#define PE_VAR_M110 0x6Eu

typedef struct PePrecinctPatchSite {
    size_t offset;
    uint32_t word_count;
    uint32_t expected[6];
    uint32_t replace_index;
    uint32_t replacement;
} PePrecinctPatchSite;

typedef struct PePrecinctDoor {
    int from_room;
    int to_room;
    uint32_t to_token;
    uint32_t from_var_room;
    int x, y, z;            /* trigger center in PE1 integer world units */
    int radius;             /* horizontal trigger radius */
    int wall_x0, wall_z0;   /* left edge of visual door quad on wall */
    int wall_x1, wall_z1;   /* right edge of visual door quad on wall */
    int wall_y_top;         /* top Y of visual door quad (Y-up negative in PE1) */
    int wall_y_bot;         /* bottom Y of visual door quad */
} PePrecinctDoor;

typedef struct PePrecinctExamine {
    int room;
    int x, z;
    int radius;
    const char *id;         /* pe_lang key suffix: "precinct/<id>" */
    const char *text;       /* English fallback text */
    int is_board;           /* 1 = Officer Ranking Board (triggers Part C on Day 3) */
    int is_supply;          /* 1 = One-time supply cache */
} PePrecinctExamine;

/* Exact 6-site M053 Day 1-2 patch table (verified against US Disc 1). */
extern const PePrecinctPatchSite k_pe_precinct_m053_patches[6];
extern const PePrecinctDoor k_pe_precinct_doors[2];
extern const PePrecinctExamine k_pe_precinct_examines[];
extern const unsigned k_pe_precinct_examine_count;

/* Verify and patch M053's 6 copy-pasted Day 3 values in place (all-or-nothing).
 * Returns 1 if patched (or already patched), 0 if bytes did not match US retail M053. */
int pe_precinct_patch_m053(uint8_t *room, size_t size);

/* Find the door definition for `room`, or NULL. */
const PePrecinctDoor *pe_precinct_door_for_room(int room);

/* Find the nearest examine spot in `room` within reach of (x, z), or NULL. */
const PePrecinctExamine *pe_precinct_find_examine(int room, int x, int z);

#endif
