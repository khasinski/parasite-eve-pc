/*
 * Parasite Eve's own characters as Wardrobe skins, built from the discs the game has open
 * (g_CdImageVolumes: CUE/BIN or CHD; USA or Japanese, through the tables the game loaded from
 * the disc's executable). See pe1_disc_builder.h.
 *
 *   At start-up, once the disc's tables are in, each costume is checked (one per frame, field or
 *   title): its model is found and measured in its room, its texture and skeleton are checked as
 *   the build will check them (pe1_npc_skin_check). Only the start of each room's data is read,
 *   nothing is extracted or written. A costume that fails is not offered, and the log says why.
 *   Until a costume has been checked, the first question about it checks it there and then.
 *   On the first buy or wear (or F1's actions), pe1_npc_skin_build makes the skin in memory,
 *   pe_model_check_skin checks it, and its files are written; model.bin, the file the loader
 *   looks for, last.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe1_disc_builder.h"
#include "pe1_disc_layout.h"
#include "pe1_npc_skin.h"
#include "pe_imp_pe.h"
#include "pe_imp.h"
#include "pe_mod_host.h"
#include "pe_model.h"
#include "../../pe_skin_build.h"
#include "pe1_wardrobe_adapter.h"
#include "pe1/cdrom.h"
#include "pe1/field_bg_load.h"
#include "pe1/pe_image.h"
#include "pe1/scene_room.h"

#define PE1_SECTOR    2048u
#define PE1_BLOB_MAX  (64u << 20)
#define PE1_AYA_BUNDLE 20             /* PE.IMG entry 20: Aya in the jacket */
#define PE1_IMAGES    80              /* g_PeImageSectorTable has 81 boundaries */
#define PE1_PREFIX    (64u << 10)     /* the first read of a room's data in the check */

#include "pe1_skins_table.h"

#define PE1_SKINS ((int)(sizeof s_pe1_skins / sizeof s_pe1_skins[0]))

int pe_pe1_skin_count(void) { return PE1_SKINS; }

const PePe1SkinSource *pe_pe1_skin_at(int index) {
    return index >= 0 && index < PE1_SKINS ? &s_pe1_skins[index] : NULL;
}

const PePe1SkinSource *pe_pe1_skin_find(const char *folder) {
    if (!folder || !*folder) return NULL;
    for (int i = 0; i < PE1_SKINS; ++i)
        if (strcmp(s_pe1_skins[i].folder, folder) == 0) return &s_pe1_skins[i];
    return NULL;
}

static Pe1NpcSpec spec_of(const PePe1SkinSource *s) {
    Pe1NpcSpec p = {s->folder, s->map, s->slot, s->disc, s->gown_follow};
    return p;
}

/* ---- the discs the game has open ---- */
static int pe1_archive(int disc, PeDisc **d, PeDiscFile *file) {
    *d = disc >= 1 && disc <= 2 ? g_CdImageVolumes[disc - 1] : NULL;
    return *d && pe_disc_find(*d, "\\PE.IMG;1", file) && !file->directory ? 0 : -1;
}

static int pe1_read_run(int disc, uint64_t start, uint64_t sectors, PeImpBuf *out) {
    PeDisc *d;
    PeDiscFile f;
    uint64_t off, bytes;
    out->b = NULL, out->n = 0;
    if (pe1_archive(disc, &d, &f) || sectors * PE1_SECTOR > PE1_BLOB_MAX) return -1;
    off = start * PE1_SECTOR, bytes = sectors * PE1_SECTOR;
    if (off > f.size || bytes > f.size - off) return -1;
    if (!(out->b = malloc(bytes ? (size_t)bytes : 1u))) return -1;
    if (bytes && !pe_disc_read(d, &f, off, out->b, (size_t)bytes)) { pe_imp_buf_free(out); return -1; }
    out->n = (uint32_t)bytes;
    return 0;
}

/* The game has read the disc's tables (game_state.c fills g_RoomSectorTable when PE.IMG mounts). */
static int pe1_tables_loaded(void) {
    for (int m = 0; m < SCENE_ROOM_COUNT; ++m)
        if (g_RoomSectorTable[m].roomSectors) return 1;
    return 0;
}

/* The room is in the table the game loaded. */
static int pe1_tables_ready(int map) {
    return map >= 1 && map <= SCENE_ROOM_COUNT && g_RoomSectorTable[map - 1].roomSectors != 0;
}

static int src_image(void *user, int idx, PeImpBuf *out) {
    (void)user;
    out->b = NULL, out->n = 0;
    if (idx < 0 || idx >= PE1_IMAGES || g_PeImageSectorTable[idx + 1] < g_PeImageSectorTable[idx]) return -1;
    return pe1_read_run(1, g_PeImageSectorTable[idx], (uint64_t)g_PeImageSectorTable[idx + 1] - g_PeImageSectorTable[idx], out);
}

static int src_room(void *user, int map, int disc, PeImpBuf *out) {
    const SceneRoomSectorRange *r;
    (void)user;
    out->b = NULL, out->n = 0;
    if (!pe1_tables_ready(map)) return -1;
    r = &g_RoomSectorTable[map - 1];
    return pe1_read_run(disc, (uint64_t)r->start + r->scratchSectors + r->textureSectors, r->roomSectors, out);
}

static int src_room_texture(void *user, int map, int disc, int which, PeImpBuf *out) {
    const SceneRoomSectorRange *r;
    (void)user;
    out->b = NULL, out->n = 0;
    if (!pe1_tables_ready(map) || which < 0 || which > 1) return -1;
    r = &g_RoomSectorTable[map - 1];
    if (!(which ? r->textureSectors : r->scratchSectors)) return (out->b = malloc(1)) ? 0 : -1;
    return pe1_read_run(disc, (uint64_t)r->start + (which ? r->scratchSectors : 0u),
                        which ? r->textureSectors : r->scratchSectors, out);
}

/* The first `bytes` of a room's data (whole sectors, at most the room). */
static int pe1_read_room_prefix(int map, int disc, uint32_t bytes, PeImpBuf *out) {
    const SceneRoomSectorRange *r = &g_RoomSectorTable[map - 1];
    uint64_t sectors = ((uint64_t)bytes + PE1_SECTOR - 1) / PE1_SECTOR;
    if (sectors > r->roomSectors) sectors = r->roomSectors;
    return pe1_read_run(disc, (uint64_t)r->start + r->scratchSectors + r->textureSectors, sectors, out);
}

/* One source for the session, so the rooms' animations are scanned once (the slow part of the
 * first build), again only if the discs change. */
static PeImpPe *s_source;
static PeDisc *s_source_vol[2];

static PeImpPe *pe1_source(void) {
    if (s_source && (s_source_vol[0] != g_CdImageVolumes[0] || s_source_vol[1] != g_CdImageVolumes[1])) {
        pe_imp_pe_close(s_source);
        s_source = NULL;
    }
    if (!s_source) {
        const PeImpPeOps ops = {src_image, src_room, NULL, SCENE_ROOM_COUNT, src_room_texture};
        s_source = pe_imp_pe_from(&ops, NULL);
        s_source_vol[0] = g_CdImageVolumes[0], s_source_vol[1] = g_CdImageVolumes[1];
    }
    return s_source;
}

/* ---- the start-up check ---- */
enum { PE1_UNKNOWN = 0, PE1_READY, PE1_UNAVAILABLE };

static struct {
    PeDisc *vol[2];
    signed char state[sizeof s_pe1_skins / sizeof s_pe1_skins[0]];
    char why[sizeof s_pe1_skins / sizeof s_pe1_skins[0]][96];
    PeImpBuf aya;
    int tables, summary_logged;
} s_check;

static void pe1_check_follow_discs(void) {
    if (s_check.vol[0] == g_CdImageVolumes[0] && s_check.vol[1] == g_CdImageVolumes[1]) return;
    pe_imp_buf_free(&s_check.aya);
    memset(s_check.state, 0, sizeof s_check.state);
    memset(s_check.why, 0, sizeof s_check.why);
    s_check.summary_logged = s_check.tables = 0;
    s_check.vol[0] = g_CdImageVolumes[0], s_check.vol[1] = g_CdImageVolumes[1];
}

static int pe1_set_state(int i, int state, const char *why) {
    s_check.state[i] = (signed char)state;
    snprintf(s_check.why[i], sizeof s_check.why[i], "%s", why ? why : "");
    if (state == PE1_UNAVAILABLE)
        pe_log("pe1_skins", "%s is not offered: %s", s_pe1_skins[i].folder, s_check.why[i]);
    return state;
}

/* The costume's state, checking it now if it hasn't been (and the disc is ready to tell). */
static int pe1_check(int i) {
    const PePe1SkinSource *src = &s_pe1_skins[i];
    const Pe1NpcSpec spec = spec_of(src);
    PeDisc *d;
    PeDiscFile f;
    uint32_t want = PE1_PREFIX, need = 0;
    char why[96] = "";
    int r = -1;
    pe1_check_follow_discs();
    if (s_check.state[i] != PE1_UNKNOWN) return s_check.state[i];
    if (!g_CdImageVolumes[0]) return PE1_UNKNOWN;                     /* not yet */
    if (!s_check.tables && !(s_check.tables = pe1_tables_loaded())) return PE1_UNKNOWN;
    if (pe1_archive(1, &d, &f)) return PE1_UNKNOWN;
    if (!pe1_tables_ready(src->map)) return pe1_set_state(i, PE1_UNAVAILABLE, "its room isn't in the disc's room table");
    if (pe1_archive(src->disc, &d, &f))
        return pe1_set_state(i, PE1_UNAVAILABLE, src->disc == 2 ? "needs Parasite Eve disc 2 (set it in the launcher)"
                                                                : "disc 1 can't be read");
    if (!s_check.aya.b && src_image(NULL, PE1_AYA_BUNDLE, &s_check.aya))
        return pe1_set_state(i, PE1_UNAVAILABLE, "Aya's bundle can't be read from disc 1");
    for (int tries = 0; tries < 8; ++tries) {
        PeImpBuf room;
        if (pe1_read_room_prefix(src->map, src->disc, want, &room)) return pe1_set_state(i, PE1_UNAVAILABLE, "its room can't be read");
        r = pe1_npc_skin_check(&s_check.aya, &room, &spec, &need, why, sizeof why);
        const uint32_t got = room.n;
        pe_imp_buf_free(&room);
        if (r != -1) break;
        if (need <= got) { snprintf(why, sizeof why, "its room is cut short"); r = 0; break; }
        want = need;
    }
    return pe1_set_state(i, r == 1 ? PE1_READY : PE1_UNAVAILABLE, r == 1 ? "" : (why[0] ? why : "its room is cut short"));
}

/* Each frame (field or title) until every costume is known: one costume a frame. */
static int pe1_check_tick(void *ctx, void *user) {
    int ready = 0, unknown = 0;
    (void)ctx, (void)user;
    pe1_check_follow_discs();
    if (s_check.summary_logged) return 0;
    for (int i = 0; i < PE1_SKINS; ++i)
        if (s_check.state[i] == PE1_UNKNOWN) {
            if (pe1_check(i) == PE1_UNKNOWN) return 0;       /* the disc isn't ready yet */
            ++unknown;
            break;
        }
    if (unknown) return 0;
    for (int i = 0; i < PE1_SKINS; ++i) ready += s_check.state[i] == PE1_READY;
    pe_log("pe1_skins", "%d of %d Parasite Eve costumes can be built from the %s discs", ready, PE1_SKINS,
           PE_JAPAN ? "Japanese" : "USA");
    s_check.summary_logged = 1;
    return 0;
}

/* ---- the build ---- */

static int pe1_write_file(const char *dir, const char *name, const PeImpBuf *b, char *why, size_t size) {
    char path[PE_IMP_PATH_MAX];
    FILE *o;
    snprintf(path, sizeof path, "%s/%s", dir, name);
    o = fopen(path, "wb");
    if (!o || fwrite(b->b, 1, b->n, o) != b->n || fclose(o)) {
        if (o) fclose(o);
        if (why && size) snprintf(why, size, "can't write %s", path);
        return -1;
    }
    return 0;
}

/* Every file but model.bin, then model.bin through a temporary name: the loader sees a skin only
 * once all of it is there. */
static int pe1_write_skin(const PeSkinOut *f, const char *dir, char *why, size_t size) {
    static const char *days[8] = {"day1.bin", "day2.bin", "day3.bin", "day4.bin", "day5.bin", "day6.bin", "day7.bin", "day8.bin"};
    char tmp[PE_IMP_PATH_MAX], path[PE_IMP_PATH_MAX];
    if (pe_imp_mkdirs(dir)) {
        if (why && size) snprintf(why, size, "can't create %s", dir);
        return -1;
    }
    if (pe1_write_file(dir, "texture.bin", &f->texture, why, size) || pe1_write_file(dir, "rooms.bin", &f->rooms, why, size) ||
        pe1_write_file(dir, "meta.bin", &f->meta, why, size))
        return -1;
    for (int d = 0; d < 8; ++d)
        if (pe1_write_file(dir, days[d], &f->day[d], why, size)) return -1;
    if (pe1_write_file(dir, "model.bin.tmp", &f->model, why, size)) return -1;
    snprintf(tmp, sizeof tmp, "%s/model.bin.tmp", dir);
    snprintf(path, sizeof path, "%s/model.bin", dir);
    remove(path);
    if (rename(tmp, path)) {
        remove(tmp);
        if (why && size) snprintf(why, size, "can't write %s", path);
        return -1;
    }
    return 0;
}

static int build_pe1_skin(int i, char *why, size_t size) {
    const PePe1SkinSource *src = &s_pe1_skins[i];
    const Pe1NpcSpec spec = spec_of(src);
    PeSkinOut out;
    PeSkinFiles files;
    PeImpPe *pe;
    char rel[160], dir[PE_IMP_PATH_MAX], reason[160] = "";
    int state = pe1_check(i);
    if (state != PE1_READY) {
        if (why && size)
            snprintf(why, size, "%s", state == PE1_UNKNOWN ? "Mount Parasite Eve disc 1 to build this costume" : s_check.why[i]);
        return 0;
    }
    if (!(pe = pe1_source())) {
        if (why && size) snprintf(why, size, "out of memory");
        return 0;
    }
    if (pe1_npc_skin_build(pe, &spec, NULL, &out, reason, sizeof reason)) {
        pe_log("pe1_skins", "%s could not be built: %s", src->folder, reason);
        if (why && size) snprintf(why, size, "%s", reason);
        return 0;
    }
    memset(&files, 0, sizeof files);
    files.model = out.model.b, files.model_size = out.model.n;
    files.texture = out.texture.b, files.texture_size = out.texture.n;
    files.rooms = out.rooms.b, files.rooms_size = out.rooms.n;
    files.meta = out.meta.b, files.meta_size = out.meta.n;
    for (int d = 0; d < 8; ++d) files.day[d] = out.day[d].b, files.day_size[d] = out.day[d].n;
    if (!pe_model_check_skin(&files, reason, sizeof reason)) {
        pe_log("pe1_skins", "%s was built wrong, not written: %s", src->folder, reason);
        if (why && size) snprintf(why, size, "%s", reason);
        pe_skin_files_free(&out);
        return 0;
    }
    snprintf(rel, sizeof rel, "pe_skins/%s", src->folder);
    if (pe_mod_path(dir, sizeof dir, rel) != 0 || pe1_write_skin(&out, dir, reason, sizeof reason)) {
        if (!reason[0]) snprintf(reason, sizeof reason, "can't resolve the pe_skins folder");
        pe_log("pe1_skins", "%s: %s", src->folder, reason);
        if (why && size) snprintf(why, size, "%s", reason);
        pe_skin_files_free(&out);
        return 0;
    }
    pe_log("pe1_skins", "built pe_skins/%s from room %u, character %u (disc %u, %s): %s", src->folder,
           (unsigned)src->map, (unsigned)src->slot, (unsigned)src->disc, PE_JAPAN ? "Japanese" : "USA", out.log);
    if (!g_CdImageVolumes[1])
        pe_log("pe1_skins", "%s: disc 2 isn't set, so its rooms' animations play as Aya's", src->folder);
    pe_skin_files_free(&out);
    return 1;
}

/* ---- PeSkinAutoBuilder callbacks ---- */
static int pe1_index(const char *folder) {
    const PePe1SkinSource *s = pe_pe1_skin_find(folder);
    return s ? (int)(s - s_pe1_skins) : -1;
}

static int pe1_can_build(const char *folder) {
    const int i = pe1_index(folder);
    return i >= 0 && pe1_check(i) == PE1_READY;
}

static int pe1_build_cb(const char *folder, char *why, size_t size) {
    const int i = pe1_index(folder);
    if (i < 0) {
        if (why && size) snprintf(why, size, "Unknown PE1 skin: %s", folder ? folder : "?");
        return 0;
    }
    return build_pe1_skin(i, why, size);
}

static int pe1_preview_cb(const char *folder, PeModelSource *out) {
    const PePe1SkinSource *src = pe_pe1_skin_find(folder);
    if (!src || !out) return 0;
    memset(out, 0, sizeof *out);
    out->kind = PE_MODEL_ROOM;
    out->map = src->map;
    out->actor = src->slot;
    return 1;
}

static const PeSkinAutoBuilder s_pe1_builder = {
    pe1_can_build,
    pe1_build_cb,
    pe1_preview_cb
};

void pe_pe1_skin_builder_register(const char *mod_id) {
    pe_skin_register_builder(&s_pe1_builder);
    pe_hook_add(PE_HOOK_TITLE_FRAME, pe1_check_tick, NULL, PE_PRIORITY_LATE, mod_id);
    pe_hook_add(PE_HOOK_FRAME, pe1_check_tick, NULL, PE_PRIORITY_LATE, mod_id);
}

const char *pe_pe1_skin_unavailable_reason(const char *folder) {
    const int i = pe1_index(folder);
    if (i < 0) return NULL;
    pe1_check_follow_discs();
    return s_check.state[i] == PE1_UNAVAILABLE ? s_check.why[i] : NULL;
}

int pe_pe1_skin_rebuild_one(const char *folder, char *why, size_t size) {
    const int i = pe1_index(folder);
    if (i < 0) {
        if (why && size) snprintf(why, size, "Selected costume is not a built-in PE1 skin");
        return 0;
    }
    if (!pe_skin_rebuild_ready(folder)) {
        if (why && size) snprintf(why, size, "Restart the game before rebuilding a loaded skin");
        return 0;
    }
    if (!build_pe1_skin(i, why, size)) return 0;
    pe_skin_invalidate_cache(folder);
    return 1;
}

int pe_pe1_skin_build_all(int *built_out, int *skipped_out, int *failed_out) {
    int built = 0, skipped = 0, failed = 0;
    char why[160];
    for (int i = 0; i < PE1_SKINS; ++i) {
        const PePe1SkinSource *src = &s_pe1_skins[i];
        if (pe_skin_on_disk(src->folder) || pe1_check(i) != PE1_READY) { ++skipped; continue; }
        if (build_pe1_skin(i, why, sizeof why)) {
            pe_skin_invalidate_cache(src->folder);
            ++built;
        } else {
            ++failed;
        }
    }
    if (built_out) *built_out = built;
    if (skipped_out) *skipped_out = skipped;
    if (failed_out) *failed_out = failed;
    return built;
}
