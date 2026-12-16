/* Resident Evil 1 room animations: a room file's sections 9 and 10 (EMR, EDD) hold the room's own
 * moves for the player (cutscenes, a ladder, a push), one set per room file (Chris's and Jill's
 * differ). Layout from IntelOrca's biohazard-utils (Model/Emr.cs, Model/Edd1.cs; MIT, Ted John):
 *   EMR  u16 tree offset, u16 key frames offset, u16 bones, u16 key frame size. A key frame: s16
 *        x, y, z root offset, s16 x, y, z speed, then s16 x, y, z angles per bone (RE2 and RE3
 *        pack theirs in 12 bits).
 *   EDD  per move u16 frames, u16 offset (the first offset / 4 = the moves); a frame u32: low 12
 *        bits the key frame, the rest flags.
 * The set becomes one Animation "roomanim/<stage><room>-<player>" at 30 frames a second: per frame
 * the key frame's root offset and its angles (4096 = a full turn). Read only. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp_rdt.h"
#include "../pe_src_re1.h"

static uint32_t le16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t le32(const uint8_t *p) { return le16(p) | le16(p + 2) << 16; }

static int read_anims(const uint8_t *rdt, uint32_t size, const char *path, PeImpSink *sink, char *why, size_t n) {
    uint32_t stage, room, player;
    if (pe_imp_re_room_name(PE_IMP_RE1, path, &stage, &room, &player) || size < 0x48 + 19 * 4) return 0;
    uint32_t emr = le32(rdt + 0x48 + 4 * 9), edd = le32(rdt + 0x48 + 4 * 10);
    PeImpAnimation *a = emr ? re1_moves(rdt, size, emr, edd) : NULL;    /* 0: the room has none */
    if (!a) return 0;                                                   /* not one we read */
    char id[40], name[48];
    snprintf(id, sizeof id, "roomanim/%x%02x-%u", (unsigned)stage + 1, (unsigned)room, (unsigned)player);
    snprintf(name, sizeof name, "Room %u-%02X animations (%s)", (unsigned)stage + 1, (unsigned)room, player ? "Jill" : "Chris");
    if (pe_imp_emit(sink, PE_IMP_ANIMATION, id, name, a)) {
        if (why && n) snprintf(why, n, "couldn't catalog %s", id);
        return -1;
    }
    return 0;
}

const PeImpReader g_re1_room_anims_ps1 = {
    .api = {PE_IMP_API_VERSION, sizeof(PeImpReader)},
    .game = "re1", .platform = "ps1", .format = "rdt-anims",
    .version = 1, .produces = PE_IMP_ANIMATION, .match = "*/STAGE?/ROOM*.RDT",
    .tags = "room animation", .read = read_anims, .path_key = 1
};
