/* Resident Evil 3 room objects: the 3D props a room places. A room file's section 10 lists them,
 * header byte 2 objects of (u32 texture offset, u32 mesh offset), as in RE2. A mesh starts with a
 * small header whose first u16 is the offset of an MD2 block (the player models' mesh format, see
 * pe_src_re3_pld.c); its other fields look like a tiny skeleton and aren't read yet. The texture is
 * an 8-bit TIM with palettes of 256. Each object becomes a one-bone Model "object/<stage><room>-<n>",
 * one part per MD2 object, vertices as stored (an object whose pieces move separately would need
 * that skeleton). Read only. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp_rdt.h"
#include "../pe_src_re3.h"

static uint32_t le32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static int read_objects(const uint8_t *ard, uint32_t size, const char *path, PeImpSink *sink, char *why, size_t n) {
    uint32_t stage, room, player, at, len;
    const uint8_t *rdt;
    uint32_t rdt_size;
    if (pe_imp_re_room_name(PE_IMP_RE3, path, &stage, &room, &player) || pe_imp_re3_ard_rdt(ard, size, &rdt, &rdt_size) ||
        rdt_size < 8 || pe_imp_rdt_section(rdt, rdt_size, 10, &at, &len))
        return 0;
    uint32_t count = rdt[2];
    if ((uint64_t)count * 8 > len) count = len / 8;
    for (uint32_t i = 0; i < count; i++) {
        const uint8_t *e = rdt + at + 8 * i;
        uint32_t tim = e[0] | (uint32_t)e[1] << 8 | (uint32_t)e[2] << 16 | (uint32_t)e[3] << 24;
        uint32_t mesh = e[4] | (uint32_t)e[5] << 8 | (uint32_t)e[6] << 16 | (uint32_t)e[7] << 24;
        if (!mesh || mesh >= rdt_size || !tim || tim >= rdt_size) continue;    /* an empty slot */
        PeImpModel *m = calloc(1, sizeof *m);
        if (!m) { if (why && n) snprintf(why, n, "out of memory"); return -1; }
        if (re3_object_parse(rdt, rdt_size, mesh, 0, tim, m)) { free(m); continue; }  /* not one we read */
        char id[40], name[48];
        snprintf(id, sizeof id, "object/%x%02x-%u", (unsigned)stage + 1, (unsigned)room, (unsigned)i);
        snprintf(name, sizeof name, "Room %u-%02X object %u", (unsigned)stage + 1, (unsigned)room, (unsigned)i);
        if (pe_imp_emit(sink, PE_IMP_MODEL, id, name, m)) {
            if (why && n) snprintf(why, n, "couldn't catalog %s", id);
            return -1;
        }
    }
    return 0;
}

const PeImpReader g_re3_objects_ps1 = {
    .api = {PE_IMP_API_VERSION, sizeof(PeImpReader)},
    .game = "re3", .platform = "ps1", .format = "rdt-objects",
    .version = 2, .produces = PE_IMP_MODEL, .match = "CD_DATA/STAGE?/R*.ARD",
    .tags = "room object", .read = read_objects, .path_key = 1
};

/* CD_DATA/STAGEs/DOORnn.DO1, the door transitions: after the sound bank (see pe_imp_door.c), a scene
 * at a 2 KB boundary starts with u32 offsets of the door's MD2 mesh and its 8-bit TIM (from the
 * scene's start), as RE2's DO2. The first boundary whose pair reads is taken. The model becomes
 * "doormodel/<stage>-<nn>". */
static int read_door_model(const uint8_t *data, uint32_t size, const char *path, PeImpSink *sink, char *why, size_t n) {
    const char *base = strrchr(path, '/'), *st = strstr(path, "STAGE");
    base = base ? base + 1 : path;
    if (strncmp(base, "DOOR", 4) || !st || st[5] < '0' || st[5] > '9') return 0;
    char stem[16] = "", id[40], name[48];
    size_t k = 0;
    for (const char *c = base + 4; *c && *c != '.' && k + 1 < sizeof stem; c++) stem[k++] = (char)(*c >= 'A' && *c <= 'Z' ? *c + 32 : *c);
    stem[k] = 0;
    if (!k) return 0;
    for (uint32_t scene = 2048; scene + 8 <= size; scene += 2048) {
        uint32_t md2 = scene + le32(data + scene), tim = scene + le32(data + scene + 4);
        if (md2 <= scene || md2 >= size || tim <= scene || tim >= size) continue;
        PeImpModel *m = calloc(1, sizeof *m);
        if (!m) { if (why && n) snprintf(why, n, "out of memory"); return -1; }
        if (re3_object_parse(data, size, RE3_NO_MESH, md2, tim, m)) { free(m); continue; }
        snprintf(id, sizeof id, "doormodel/%c-%s", st[5], stem);
        snprintf(name, sizeof name, "Door model %c-%s", st[5], stem);
        if (pe_imp_emit(sink, PE_IMP_MODEL, id, name, m)) {
            if (why && n) snprintf(why, n, "couldn't catalog %s", id);
            return -1;
        }
        return 0;
    }
    return 0;
}

const PeImpReader g_re3_door_models_ps1 = {
    .api = {PE_IMP_API_VERSION, sizeof(PeImpReader)},
    .game = "re3", .platform = "ps1", .format = "door-model",
    .version = 1, .produces = PE_IMP_MODEL, .match = "CD_DATA/STAGE?/DOOR*.DO1",
    .tags = "door model", .read = read_door_model, .path_key = 1
};
