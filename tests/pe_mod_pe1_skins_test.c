/* Parasite Eve's own characters as Wardrobe costumes: the catalog, the start-up check and the
 * builder's callbacks (pe1_disc_builder.c), on a synthetic PE.IMG served as the game's open disc;
 * and the room-model layout code (pe1_disc_layout.c) on synthetic rooms. The real model parser
 * runs throughout. The whole build, against the bridge's build_skin.py on the real discs, is
 * tests/pe_mod_pe1_npc_skin_test.c. */
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp_pe.h"
#include "pe_mod_host.h"
#include "pe_model.h"
#include "adapters/pe1/pe1_disc_builder.h"
#include "adapters/pe1/pe1_disc_layout.h"
#include "pe_skin_build.h"
#include "pe_wardrobe.h"
#include "pe1/cdrom.h"
#include "pe1/field_bg_load.h"
#include "pe1/pe_image.h"
#include "pe1/scene_room.h"

/* ---- a synthetic PE.IMG, served as the game's open discs ---- */
static uint8_t *s_img;
static uint32_t s_img_n;
static int s_reads, s_find;
static uint64_t s_read_bytes;
static int s_disc1, s_disc2;                       /* their addresses stand for the two volumes */
PeDisc *g_CdImageVolumes[2];
u16 g_PeImageSectorTable[81];
SceneRoomSectorRange g_RoomSectorTable[SCENE_ROOM_COUNT];
u8 g_GameRegion;

int pe_disc_find(PeDisc *d, const char *path, PeDiscFile *out) {
    ++s_find;
    if ((d != (PeDisc *)&s_disc1 && d != (PeDisc *)&s_disc2) || strcmp(path, "\\PE.IMG;1")) return 0;
    out->sector = 0, out->size = s_img_n, out->directory = 0;
    return 1;
}
int pe_disc_read(PeDisc *d, const PeDiscFile *f, uint64_t off, void *dst, size_t n) {
    (void)d, (void)f;
    ++s_reads, s_read_bytes += n;
    if (off > s_img_n || n > s_img_n - off) return 0;
    memcpy(dst, s_img + off, n);
    return 1;
}

/* ---- host stubs ---- */
static PeHookFn s_hook_fn[2];
static int s_hooks, s_rebuild_ready = 1, s_invalidated;
static char s_log[64][200];
static int s_nlog;
static const PeSkinAutoBuilder *s_builder;

int pe_mod_path(char *out, size_t size, const char *rel) { (void)out, (void)size, (void)rel; return -1; }
void pe_log(const char *tag, const char *fmt, ...) {
    va_list ap;
    (void)tag;
    if (s_nlog == 64) return;
    va_start(ap, fmt);
    vsnprintf(s_log[s_nlog++], sizeof s_log[0], fmt, ap);
    va_end(ap);
}
int pe_hook_add(int id, PeHookFn fn, void *user, int priority, const char *mod_id) {
    (void)user, (void)priority, (void)mod_id;
    if (id == PE_HOOK_TITLE_FRAME) s_hook_fn[0] = fn;
    if (id == PE_HOOK_FRAME) s_hook_fn[1] = fn;
    return ++s_hooks, 0;
}
int pe_skin_rebuild_ready(const char *folder) { (void)folder; return s_rebuild_ready; }
int pe_skin_register_builder(const PeSkinAutoBuilder *b) { s_builder = b; return 1; }
int pe_skin_on_disk(const char *folder) { (void)folder; return 0; }
void pe_skin_invalidate_cache(const char *folder) { (void)folder; ++s_invalidated; }
int pe_model_check_skin(const PeSkinFiles *files, char *why, size_t size) { (void)files, (void)why, (void)size; return 1; }
void pe_skin_files_free(PeSkinOut *f) {
    pe_imp_buf_free(&f->model), pe_imp_buf_free(&f->texture), pe_imp_buf_free(&f->rooms), pe_imp_buf_free(&f->meta);
    for (int d = 0; d < 8; d++) pe_imp_buf_free(&f->day[d]);
}

static int logged(const char *text) {
    for (int i = 0; i < s_nlog; i++) if (strstr(s_log[i], text)) return 1;
    return 0;
}

/* ---- a synthetic humanoid: root, chest, pelvis, two 3-part arms, neck + skull, two 2-part legs ---- */
#define NP 15
static const int8_t kCmds[] = {0, -1, 1, -1, 3, 4, 5, -2, -1, 6, 7, -2, 8, 9, 10, -2, 2, -1, 11, 12, -2, 13, 14};

static void put16(uint8_t *p, unsigned v) { p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { put16(p, v & 0xFFFF), put16(p + 2, v >> 16); }
static unsigned get16(const uint8_t *p) { return p[0] | (unsigned)p[1] << 8; }

/* One model block (header .. UV records) at out; its size. tpages/cluts: one per quad. */
static uint32_t make_model(uint8_t *out, int quads, const uint16_t *tpages, const uint16_t *cluts) {
    int vc[NP], verts = 0;
    uint32_t at;
    for (int p = 0; p < NP; p++) vc[p] = p == 5 || p == 10 || p == 7 ? 2 : 1;   /* hands and the skull weigh most */
    for (int p = 0; p < NP; p++) verts += vc[p];
    memset(out, 0, 0x1C);
    out[2] = NP, put16(out + 6, (unsigned)verts), put16(out + 8, (unsigned)quads), put16(out + 0x18, sizeof kCmds);
    at = 0x1C;
    for (int p = 0, vs = 0; p < NP; vs += vc[p], p++, at += 12) {
        memset(out + at, 0, 12);
        put16(out + at, (unsigned)vs), put16(out + at + 2, (unsigned)vc[p]), out[at + 4] = 1;
        put32(out + at + 8, p ? 100u : 0u);
    }
    for (int i = 0; i < verts; i++, at += 8) put16(out + at, (unsigned)i), put16(out + at + 2, 2), put16(out + at + 4, 3), put16(out + at + 6, 0);
    for (int i = 0; i < verts; i++, at += 4) put32(out + at, 0x808080u);
    for (int q = 0; q < quads; q++, at += 12) {
        memset(out + at, 0, 12);
        for (int k = 0; k < 4; k++) put16(out + at + 4 + 2 * k, (unsigned)k);
    }
    memset(out + at, 0, 16), put16(out + at + 6, 63), at += 16;       /* section 14: the movement radius */
    memset(out + at, 0, 16u * NP + 8), at += 16u * NP + 8;             /* bounds, projection */
    memcpy(out + at, kCmds, sizeof kCmds), at += sizeof kCmds;
    while (at % 4) out[at++] = 0;
    for (int q = 0; q < quads; q++, at += 16) {
        memset(out + at, 0, 16);
        put16(out + at + 2, cluts[q]), put16(out + at + 6, tpages[q]);
        out[at + 1] = 10, out[at + 5] = 20, out[at + 9] = 30, out[at + 13] = 40;
    }
    return at;
}

/* A SceneAssetBlob: an 8-byte header, the directory, one model record per slot (all the same
 * model, at model_at), and optionally an idle row (0x15) of NP constant channels. Whole sectors. */
static uint32_t make_blob(uint8_t *out, uint32_t model_at, const uint8_t *model, uint32_t model_n, int nmodels,
                          const uint8_t *slots, int idle_row) {
    const uint32_t dir = 8, recs = dir + 0x34, rows = recs + 12u * (uint32_t)nmodels;
    const uint32_t row_at = rows + 12u * (idle_row ? 1u : 0u), end = model_at + model_n;
    memset(out, 0, (end + 2047) / 2048 * 2048);
    put32(out + 4, dir);
    put32(out + dir + 0x0C, recs | (uint32_t)nmodels << 22);
    put32(out + dir + 0x10, rows | (idle_row ? 1u : 0u) << 22);
    for (int i = 0; i < nmodels; i++) put32(out + recs + 12u * i, model_n), put32(out + recs + 12u * i + 4, model_at | (uint32_t)slots[i] << 24);
    if (idle_row) {
        uint8_t *r = out + row_at;
        put32(out + rows + 4, row_at | 0x15u << 24);
        r[0] = 1, r[1] = NP - 1, r[2] = 1;
        for (int k = 0; k < 3; k++) put16(r + 12 + 4 * k, 1);
        for (int c = 0; c < NP * 3; c++) r[24 + 4 * c] = 1;
        assert(row_at + 24 + 12 * NP <= model_at);
    }
    memcpy(out + model_at, model, model_n);
    return (end + 2047) / 2048 * 2048;
}

static void test_catalog(void) {
    const int n = pe_pe1_skin_count();
    assert(n == 37);
    for (int i = 0; i < n; ++i) {
        const PePe1SkinSource *s = pe_pe1_skin_at(i);
        assert(s && s->folder && *s->folder);
        assert(s->map >= 1 && s->map <= SCENE_ROOM_COUNT);
        assert(s->disc == 1 || s->disc == 2);
        assert(pe_pe1_skin_find(s->folder) == s);
        for (int j = i + 1; j < n; ++j) assert(strcmp(s->folder, pe_pe1_skin_at(j)->folder) != 0);
    }
    assert(pe_pe1_skin_find("melissa")->gown_follow == 0.2);              /* build_skin.GOWNS, exactly */
    assert(pe_pe1_skin_find("opera_actress")->gown_follow == 0.2);
    assert(pe_pe1_skin_find("daniel")->gown_follow == 0.0);
    assert(pe_pe1_skin_find("admiral")->disc == 2 && pe_pe1_skin_find("captain")->disc == 2);
    assert(pe_pe1_skin_find("eve") == NULL);
}

/* The layout code: a model away from the start of its room (0.17.0 counted its offset twice). */
static void test_layout(void) {
    static uint8_t model[8192], room[96 * 1024];
    const uint16_t tp[3] = {5, 5, 5}, cl[3] = {(481u << 6) | 7, (480u << 6) | 2, (481u << 6) | 7};
    const uint8_t slots[2] = {2, 3};
    const uint32_t mn = make_model(model, 3, tp, cl), at = 70000;
    const uint32_t rn = make_blob(room, at, model, mn, 2, slots, 0);
    PeImpBuf r = {room, rn}, part;
    Pe1NpcModel m;
    Pe1TexScan scan;
    PeImpMd md;
    uint32_t need = 0;
    char why[96];
    uint8_t raw[8192];

    assert(pe1_layout_find_model(&r, 3, &m, &need, why, sizeof why) == 1);
    assert(m.off == at && m.end == mn && m.uv == mn - 3 * 16);
    assert(pe1_layout_find_model(&r, 4, &m, &need, why, sizeof why) == 0 && strstr(why, "not in this room"));
    part.b = room, part.n = 65536;                                   /* the start of the room only */
    assert(pe1_layout_find_model(&part, 3, &m, &need, why, sizeof why) == -1 && need > part.n && need <= at + 0x1C);
    part.n = need;
    assert(pe1_layout_find_model(&part, 3, &m, &need, why, sizeof why) == -1 && need == at + mn);
    part.n = need;
    assert(pe1_layout_find_model(&part, 3, &m, &need, why, sizeof why) == 1);

    assert(!pe_imp_md_decode(&r, at, &md));
    memcpy(raw, room + at, mn);
    pe1_layout_relocate(raw, &m, &md);                               /* trailing 0: nothing moves */
    assert(!memcmp(raw, room + at, mn));
    assert(pe1_layout_scan_texture(raw, &m, &md, &scan, why, sizeof why) == 1);
    assert(scan.page == 5 && scan.ncluts == 2 && scan.cluts[0] == ((480u << 6) | 2) && scan.cluts[1] == ((481u << 6) | 7));
    pe1_layout_retarget_uvs(raw, &m, &md, &scan);                    /* sorted: (480, 2) -> row 448, entry 0 */
    assert(get16(raw + m.uv + 2) == ((448u << 6) | 1) && get16(raw + m.uv + 16 + 2) == (448u << 6));
    assert(get16(raw + m.uv + 6) == 31 && get16(raw + m.uv + 32 + 6) == 31);
    pe_imp_md_free(&md);

    {   /* relocation (Render_InitPrimBlock): x 512, y 128 (half pages), palettes from row 0x1C1 */
        const uint32_t trailing = (512u << 6) | (1u << 8) | (128u << 9) | (1u << 18);
        Pe1NpcModel moved = m;
        uint8_t rr[8192];
        memcpy(rr, room + at, mn);
        moved.trailing = trailing;
        assert(!pe_imp_md_decode(&r, at, &md));
        pe1_layout_relocate(rr, &moved, &md);
        /* page = ((512 >> 6) - 8) * 2 + 1 = 1, po = 0; v0 = 10 < 128: + po; each v + 128 */
        assert(rr[moved.uv + 1] == 138 && rr[moved.uv + 13] == 168 && get16(rr + moved.uv + 6) == 5);
        assert(get16(rr + moved.uv + 2) == (uint16_t)(((481u << 6) | 7) + 0x1C1u * 64 - 0x7080u));
        pe_imp_md_free(&md);
    }
    {   /* repack_texture's refusals, in its order */
        const uint16_t two[3] = {5, 6, 5}, eight[3] = {5 | 0x80, 5 | 0x80, 5 | 0x80};
        uint32_t n2 = make_model(model, 3, two, cl);
        PeImpBuf b = {model, n2};
        Pe1NpcModel m2 = {0, n2, n2 - 48, 0};
        assert(!pe_imp_md_decode(&b, 0, &md));
        assert(pe1_layout_scan_texture(model, &m2, &md, &scan, why, sizeof why) == 0 && strstr(why, "several pages"));
        pe_imp_md_free(&md);
        n2 = make_model(model, 3, eight, cl);
        assert(!pe_imp_md_decode(&b, 0, &md));
        assert(pe1_layout_scan_texture(model, &m2, &md, &scan, why, sizeof why) == 0 && strstr(why, "not 4-bit"));
        pe_imp_md_free(&md);
    }
}

/* The disc: Aya (image 20) and room 25 with Daniel's slot (3), its model 70000 bytes in. */
static void mount_synthetic_disc(void) {
    static uint8_t model[8192];
    const uint16_t tp[1] = {5}, cl[1] = {(480u << 6) | 1};
    const uint8_t aya_slot[1] = {0}, room_slots[1] = {3};
    const uint32_t mn = make_model(model, 1, tp, cl);
    uint8_t *aya = calloc(1, 64 * 1024), *room = calloc(1, 128 * 1024);
    const uint32_t an = make_blob(aya, 4096, model, mn, 1, aya_slot, 1);
    const uint32_t rn = make_blob(room, 70000, model, mn, 1, room_slots, 0);
    free(s_img);
    s_img_n = 16 * 2048 + an + rn;
    s_img = calloc(1, s_img_n);
    memcpy(s_img + 16 * 2048, aya, an);
    memcpy(s_img + 16 * 2048 + an, room, rn);
    for (int i = 0; i < 81; i++) g_PeImageSectorTable[i] = (u16)(i <= 20 ? 16 : 16 + an / 2048);
    memset(g_RoomSectorTable, 0, sizeof g_RoomSectorTable);
    g_RoomSectorTable[25 - 1].start = 16 + an / 2048;
    g_RoomSectorTable[25 - 1].roomSectors = rn / 2048;
    g_RoomSectorTable[271 - 1].start = 16 + an / 2048;                  /* the admiral's room, on disc 2 */
    g_RoomSectorTable[271 - 1].roomSectors = rn / 2048;
    free(aya), free(room);
}

static void test_builder(void) {
    PeModelSource src;
    char why[160] = "";
    int reads;

    pe_pe1_skin_builder_register("pe_wardrobe");                    /* no disc work at start */
    assert(s_builder && s_builder->can_build && s_builder->build && s_builder->preview);
    assert(s_hooks == 2 && s_hook_fn[0] && s_hook_fn[1]);
    assert(s_reads == 0 && s_find == 0);

    /* No disc, then a disc whose tables the game hasn't read: nothing offered, nothing read. */
    assert(s_builder->can_build("daniel") == 0);
    assert(s_builder->build("daniel", why, sizeof why) == 0 && why[0]);
    mount_synthetic_disc();
    memset(g_RoomSectorTable, 0, sizeof g_RoomSectorTable);
    g_CdImageVolumes[0] = (PeDisc *)&s_disc1;
    assert(s_builder->can_build("daniel") == 0);
    assert(s_hook_fn[0](NULL, NULL) == 0 && s_hook_fn[1](NULL, NULL) == 0);
    assert(s_reads == 0 && s_find == 0 && !logged("can be built"));

    /* The tables are in: the costume is checked from the start of its room. */
    mount_synthetic_disc();
    assert(s_builder->can_build("daniel") == 1);
    assert(s_reads >= 3 && s_read_bytes < 256 * 1024);              /* Aya, then the room in steps */
    reads = s_reads;
    assert(s_builder->can_build("daniel") == 1 && s_reads == reads);  /* asked once */

    /* Maeda (slot 4) isn't in this room; the admiral needs disc 2. Neither is offered; why is kept. */
    assert(s_builder->can_build("maeda") == 0);
    assert(strstr(pe_pe1_skin_unavailable_reason("maeda"), "not in this room") && logged("maeda is not offered"));
    assert(s_builder->build("maeda", why, sizeof why) == 0 && strstr(why, "not in this room"));
    assert(s_builder->can_build("admiral") == 0 && strstr(pe_pe1_skin_unavailable_reason("admiral"), "disc 2"));
    assert(pe_pe1_skin_unavailable_reason("daniel") == NULL);

    /* The frame hooks check the rest, one a frame, then say how many can be built. */
    for (int f = 0; f < 64 && !logged("can be built"); f++) s_hook_fn[f & 1](NULL, NULL);
    assert(logged("1 of 37 Parasite Eve costumes can be built from the USA discs"));
    assert(strstr(pe_pe1_skin_unavailable_reason("wayne"), "room table"));
    reads = s_reads;
    s_hook_fn[1](NULL, NULL);
    assert(s_reads == reads);

    /* Disc 2 set: the discs changed, so everything is checked again. */
    g_CdImageVolumes[1] = (PeDisc *)&s_disc2;
    assert(s_builder->can_build("admiral") == 0 && strstr(pe_pe1_skin_unavailable_reason("admiral"), "not in this room"));
    assert(s_builder->can_build("daniel") == 1 && s_reads > reads);

    s_rebuild_ready = 0;
    reads = s_reads;
    assert(pe_pe1_skin_rebuild_one("daniel", why, sizeof why) == 0);
    assert(strstr(why, "Restart") && s_reads == reads && s_invalidated == 0);
    s_rebuild_ready = 1;
    assert(pe_pe1_skin_rebuild_one("not_a_costume", why, sizeof why) == 0);

    /* Live disc preview resolves exact (map, actor) for PE_MODEL_ROOM */
    assert(s_builder->preview("daniel", &src) == 1);
    assert(src.kind == PE_MODEL_ROOM && src.map == 25 && src.actor == 3);
    assert(s_builder->preview("wayne", &src) == 1);
    assert(src.kind == PE_MODEL_ROOM && src.map == 48 && src.actor == 2);
    assert(s_builder->preview("unknown_skin", &src) == 0);
    g_CdImageVolumes[0] = g_CdImageVolumes[1] = NULL;
    free(s_img);
    s_img = NULL;
}

int main(void) {
    test_catalog();
    test_layout();
    test_builder();
    printf("pe_mod_pe1_skins_test: all tests passed!\n");
    return 0;
}
