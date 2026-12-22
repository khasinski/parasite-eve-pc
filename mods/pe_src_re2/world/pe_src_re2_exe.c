/* Resident Evil 2's number tables that live in its executable (SLUS_007.48 and the like, at the disc's
 * root): the 3D sound volumes, the water ripple's pieces, the map screen's rooms
 * and its locked-door marks. They're Capcom's, so RE-Play carries none
 * of them: each is known here only by its length, byte sum and 64-bit FNV-1a hash, and taken from the
 * player's own disc where those match. A disc whose tables differ, or that lacks one, gets none of that
 * table, and the runtime keeps its stand-in. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_bytes.h"
#include "pe_imp.h"
#include "pe_imp_logic.h"
#include "pe_imp_room.h"                          /* PE_IMP_RE2 */
#include "../pe_src_re2.h"

uint64_t pe_re2_fnv64(const uint8_t *p, uint32_t len) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (uint32_t i = 0; i < len; i++) h = (h ^ p[i]) * 0x100000001b3ull;
    return h;
}

/* the byte sum of each window rolls along; only a window with the right sum is hashed */
int64_t pe_re2_find_table(const uint8_t *data, uint32_t size, uint32_t len, uint32_t sum, uint64_t fnv) {
    if (!data || !len || size < len) return -1;
    uint32_t s = 0;
    for (uint32_t i = 0; i < len; i++) s += data[i];
    for (uint32_t at = 0;; at++) {
        if (s == sum && pe_re2_fnv64(data + at, len) == fnv) return at;
        if (at + len >= size) return -1;
        s += data[at + len];
        s -= data[at];
    }
}

typedef struct { uint32_t tag, len, sum; uint64_t fnv; uint32_t extra; } Fingerprint;

static const Fingerprint k_tables[] = {
    {PE_IMP_EXE_LRVT, 128, 10226, 0x109f3cc8c3af3083ull, 1},   /* SND.C LRVT, and the byte after it */
    {PE_IMP_EXE_PANV, 128, 5905, 0xb451b6cf5d6d2950ull, 0},    /* SND.C PANVT */
    {PE_IMP_EXE_DIVP, 104, 936, 0xf74d25c336b8d095ull, 0},     /* MIZU_SYS.C Div_prim_coord */
    {PE_IMP_EXE_MAPR, 944, 49166, 0x9160069134deb7fbull, PE_IMP_EXE_MAP_SIZE - 944},   /* ST_SUB04.C: the
                                        * first six pages' rooms, the same on every disc, and the rest */
    {PE_IMP_EXE_MAPK, 8 * PE_IMP_EXE_MAP_LOCKS, 4558, 0x318216c4732a7a1full, 0},   /* ST_SUB00.C, after map_down_floor */
};

/* Map_info, right after the rooms: each page's pointer must land in them */
static int maps_fit(const uint8_t *p) {
    const uint8_t *info = p + 16 * PE_IMP_EXE_MAP_ROOMS;
    for (unsigned i = 0; i < PE_IMP_EXE_MAP_PAGES; i++) {
        const uint32_t off = pe_le32(info + 8 * i) - pe_le32(info);
        if (off % 16 || off / 16 + info[8 * i + 4] > PE_IMP_EXE_MAP_ROOMS || pe_le16(info + 8 * i + 6) >= PE_IMP_EXE_MAP_PAGES) return 0;
    }
    return 1;
}

static int read_exe(const uint8_t *data, uint32_t size, const char *path, PeImpSink *sink, char *why, size_t n) {
    (void)path;
    PeImpLogicBuilder *b = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    if (!b) { snprintf(why, n, "out of memory"); return -1; }
    unsigned found = 0;
    for (unsigned i = 0; i < sizeof k_tables / sizeof *k_tables; i++) {
        const Fingerprint *f = &k_tables[i];
        const int64_t at = pe_re2_find_table(data, size, f->len, f->sum, f->fnv);
        if (at < 0 || (uint64_t)at + f->len + f->extra > size) continue;
        if (f->tag == PE_IMP_EXE_MAPR && !maps_fit(data + at)) continue;
        pe_imp_logic_add(b, f->tag, 0, data + at, f->len + f->extra);
        found++;
    }
    PeImpRoomLogic *l = pe_imp_logic_finish(b);
    if (!l) { snprintf(why, n, "out of memory"); return -1; }
    if (!found) { free(l); return 0; }               /* not this executable */
    if (pe_imp_emit(sink, PE_IMP_ROOMLOGIC, PE_IMP_EXE_TABLES_ID, "Executable tables", l)) {
        snprintf(why, n, "couldn't catalog " PE_IMP_EXE_TABLES_ID);
        return -1;
    }
    return 0;
}

const PeImpReader g_re2_exe_tables_ps1 = {
    .api = {PE_IMP_API_VERSION, sizeof(PeImpReader)}, .game = "re2", .platform = "ps1",
    .format = "exe-tables", .version = 4, .produces = PE_IMP_ROOMLOGIC, .match = "S???_???.??",
    .tags = "tables", .read = read_exe
};
