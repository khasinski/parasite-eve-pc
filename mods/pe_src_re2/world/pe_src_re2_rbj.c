/* Resident Evil 2 room animations (RDT section 22, RBJ): the room's own moves for its people and
 * props (cutscenes, a body falling, a door being forced). Layout from IntelOrca's biohazard-utils
 * (Room/Rbj.cs, Model/Edd1.cs, Model/Emr.cs; MIT, Ted John):
 *   RBJ  u32 offset of the table, u32 count; the table: per animation u32 flags offset, u32 EDD
 *        offset. The EMR follows its flags word; the EDD runs to the next animation's flags (the
 *        last one to the table).
 *   EMR  u16 tree offset, u16 key frames offset, u16 bones, u16 key frame size. A key frame: s16
 *        x, y, z root offset, s16 x, y, z speed, then 12-bit angles x, y, z per bone, two bones in
 *        9 bytes (as RE3's, see pe_src_re3_emd.c).
 *   EDD  per move u16 frames, u16 offset (the first offset / 4 = the moves); a frame u32: low 12
 *        bits the key frame, the rest flags.
 * Each animation becomes an Animation "roomanim/<stage><room>-<n>" at 30 frames a second: per frame
 * the key frame's root offset and its angles (4096 = a full turn, as -2048..2047). Read only. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp_rdt.h"
#include "../pe_src_re2.h"

static uint32_t le16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t le32(const uint8_t *p) { return le16(p) | le16(p + 2) << 16; }

static int read_rbj(const uint8_t *rdt, uint32_t size, const char *path, PeImpSink *sink, char *why, size_t n) {
    uint32_t stage, room, player, at, len;
    if (pe_imp_re_room_name(PE_IMP_RE2, path, &stage, &room, &player) || pe_imp_rdt_section(rdt, size, 22, &at, &len) ||
        len < 8)
        return 0;
    uint32_t table = at + le32(rdt + at), count = le32(rdt + at + 4);
    if (count > 64 || table > size || 8ull * count > size - table) return 0;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t flags = at + le32(rdt + table + 8 * i), edd = at + le32(rdt + table + 8 * i + 4);
        uint32_t end = i + 1 < count ? at + le32(rdt + table + 8 * (i + 1)) : table;
        PeImpAnimation *a = re2_moves(rdt, size, flags + 4, edd, end, edd);
        if (!a) continue;                                                /* not one we read */
        char id[40], name[48];
        snprintf(id, sizeof id, "roomanim/%x%02x-%u", (unsigned)stage + 1, (unsigned)room, (unsigned)i);
        snprintf(name, sizeof name, "Room %u-%02X animation %u", (unsigned)stage + 1, (unsigned)room, (unsigned)i);
        if (pe_imp_emit(sink, PE_IMP_ANIMATION, id, name, a)) {
            if (why && n) snprintf(why, n, "couldn't catalog %s", id);
            return -1;
        }
        snprintf(id, sizeof id, "roomanim/%x%02x-%u-p%u", (unsigned)stage + 1, (unsigned)room, (unsigned)i, (unsigned)player);
        if (pe_imp_emit_alias(sink, id, name)) {
            if (why && n) snprintf(why, n, "couldn't catalog %s", id);
            return -1;
        }
    }
    return 0;
}

const PeImpReader g_re2_rbj_ps1 = {
    .api = {PE_IMP_API_VERSION, sizeof(PeImpReader)},
    .game = "re2", .platform = "ps1", .format = "rdt-rbj",
    .version = 2, .produces = PE_IMP_ANIMATION, .match = "PL?/RDT/ROOM*.RDT",
    .tags = "room animation", .read = read_rbj, .path_key = 1
};
