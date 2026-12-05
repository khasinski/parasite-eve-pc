/* Unit tests for modular PeSkinAutoBuilder and PE1 on-demand character skin catalog. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp_pe.h"
#include "pe_mod_host.h"
#include "adapters/pe1/pe1_disc_builder.h"
#include "pe_skin_build.h"
#include "pe_wardrobe.h"
#include "pe1/cdrom.h"
#include "pe1/field_bg_load.h"
#include "pe1/scene_room.h"

/* ---- Minimal stubs for standalone linking of pe_pe1_skin_builder.c ---- */
static int s_hooks, s_reads, s_find, s_rebuild_ready = 1;
PeDisc *g_CdImageVolumes[2];
u16 g_PeImageSectorTable[81];
SceneRoomSectorRange g_RoomSectorTable[SCENE_ROOM_COUNT];

int pe_disc_find(PeDisc *d, const char *path, PeDiscFile *out) { ++s_find; (void)d; (void)path; (void)out; return 0; }
int pe_disc_read(PeDisc *d, const PeDiscFile *f, uint64_t off, void *dst, size_t n) {
    ++s_reads; (void)d; (void)f; (void)off; (void)dst; (void)n; return 0;
}
void pe_imp_buf_free(PeImpBuf *b) { if (b) { free(b->b); b->b = NULL; b->n = 0; } }
int pe_imp_records(const PeImpBuf *b, uint32_t field, PeImpRec **recs) { (void)b; (void)field; (void)recs; return -1; }
int pe_imp_md_decode(const PeImpBuf *b, uint32_t off, PeImpMd *md) { (void)b; (void)off; (void)md; return -1; }
void pe_imp_md_free(PeImpMd *md) { (void)md; }
int pe_imp_md_extent(const PeImpBuf *b, uint32_t off, uint32_t *end, uint32_t *uv) {
    (void)b; (void)off; (void)end; (void)uv; return -1;
}
int pe_imp_anim_frame(const PeImpBuf *b, uint32_t off, int frame, PeImpFrame *out) {
    (void)b; (void)off; (void)frame; (void)out; return -1;
}
int pe_imp_encode_row(int frames, const double (*tr)[3], const int (*ang)[3], int parts,
                      const uint16_t hit[4], PeImpBuf *out) {
    (void)frames; (void)tr; (void)ang; (void)parts; (void)hit; (void)out; return -1;
}
int pe_imp_write_blob(const PeImpBlobModel *m, int nm, const PeImpBlobRow *r, int nr, PeImpBuf *out) {
    (void)m; (void)nm; (void)r; (void)nr; (void)out; return -1;
}
void pe_imp_rot_yxz(const int a[3], PeM3 out) { (void)a; memset(out, 0, sizeof(PeM3)); }
void pe_imp_mm(const PeM3 a, const PeM3 b, PeM3 out) { (void)a; (void)b; memset(out, 0, sizeof(PeM3)); }
void pe_imp_transpose(const PeM3 a, PeM3 out) { (void)a; memset(out, 0, sizeof(PeM3)); }
void pe_imp_to_yxz(const PeM3 m, int out[3]) { (void)m; out[0] = out[1] = out[2] = 0; }
int pe_imp_chains(const PeImpMd *md, PeImpChain out[CH_COUNT]) { (void)md; (void)out; return -1; }
int pe_imp_parents(const PeImpMd *md, int parent[PE_IMP_PARTS_MAX]) { (void)md; (void)parent; return -1; }
int pe_imp_semantic_mapping(const PeImpMd *s, const PeImpMd *d, PeImpMap *o) { (void)s; (void)d; (void)o; return -1; }
void pe_imp_straight_parts(const PeImpMd *d, uint8_t st[PE_IMP_PARTS_MAX]) { (void)d; (void)st; }
void pe_imp_shoulder_deltas(const PeImpMd *s, const PeImpMd *d, const PeImpMap *m,
                            const int (*si)[3], int ns, const int (*di)[3], int nd, PeImpCorr *o) {
    (void)s; (void)d; (void)m; (void)si; (void)ns; (void)di; (void)nd; (void)o;
}
void pe_imp_retarget_world(const PeImpMd *s, const int (*a)[3], int na, const PeImpMd *d,
                           const PeImpMap *m, const int (*id)[3], int ni, const PeImpCorr *c,
                           const uint8_t *st, int (*out)[3]) {
    (void)s; (void)a; (void)na; (void)d; (void)m; (void)id; (void)ni; (void)c; (void)st; (void)out;
}
void pe_skin_files_free(PeSkinOut *f) { (void)f; }
int pe_skin_write(const PeSkinOut *f, const char *folder, char *why, size_t n) {
    (void)f; (void)folder; (void)why; (void)n; return -1;
}
int pe_mod_path(char *out, size_t size, const char *rel) { (void)out; (void)size; (void)rel; return -1; }
void pe_log(const char *tag, const char *fmt, ...) { (void)tag; (void)fmt; }
void pe_toast(const char *text) { (void)text; }
int pe_hook_add(int id, PeHookFn fn, void *user, int priority, const char *mod_id) {
    ++s_hooks; (void)id; (void)fn; (void)user; (void)priority; (void)mod_id;
    return 0;
}

/* ---- Stub skin loader hooks to verify registration & preview callback ---- */
static const PeSkinAutoBuilder *s_registered_builder;
static int s_invalidated;
int pe_skin_rebuild_ready(const char *folder) { (void)folder; return s_rebuild_ready; }

int pe_skin_register_builder(const PeSkinAutoBuilder *b) { s_registered_builder = b; return 1; }
int pe_skin_on_disk(const char *folder) { (void)folder; return 0; }
void pe_skin_invalidate_cache(const char *folder) { (void)folder; ++s_invalidated; }

static void test_catalog_integrity(void) {
    int n = pe_pe1_skin_count();
    int i, j;
    assert(n == 37);
    for (i = 0; i < n; ++i) {
        const PePe1SkinSource *s = pe_pe1_skin_at(i);
        assert(s && s->folder && *s->folder);
        assert(s->map >= 1 && s->map <= SCENE_ROOM_COUNT);
        assert(s->disc == 1 || s->disc == 2);
        assert(pe_pe1_skin_find(s->folder) == s);
        for (j = i + 1; j < n; ++j) {
            assert(strcmp(s->folder, pe_pe1_skin_at(j)->folder) != 0);
        }
    }
    /* Floor-length gowns carry leg damping; Eve (2-page texture) is excluded */
    assert(pe_pe1_skin_find("melissa")->gown_follow > 0.0f);
    assert(pe_pe1_skin_find("opera_actress")->gown_follow > 0.0f);
    assert(pe_pe1_skin_find("daniel")->gown_follow == 0.0f);
    assert(pe_pe1_skin_find("admiral")->disc == 2);
    assert(pe_pe1_skin_find("captain")->disc == 2);
    assert(pe_pe1_skin_find("eve") == NULL);
}

static void test_builder_registration_and_live_preview(void) {
    PeModelSource src;
    char why[64] = "";

    pe_pe1_skin_builder_register("pe_wardrobe");
    assert(s_registered_builder != NULL);
    assert(s_hooks == 0 && s_reads == 0 && s_find == 0);
    assert(s_registered_builder->can_build != NULL);
    assert(s_registered_builder->build != NULL);
    assert(s_registered_builder->preview != NULL);

    /* Without mounted disc, can_build returns 0 cleanly (zero crash/I/O) */
    assert(s_registered_builder->can_build("daniel") == 0);
    assert(s_registered_builder->build("daniel", why, sizeof why) == 0);
    assert(why[0] != '\0');

    g_CdImageVolumes[0] = (PeDisc *)&s_reads;
    assert(s_registered_builder->can_build("daniel") == 1);
    assert(s_registered_builder->can_build("admiral") == 0);
    g_CdImageVolumes[1] = (PeDisc *)&s_find;
    assert(s_registered_builder->can_build("admiral") == 1);
    assert(s_reads == 0 && s_find == 0);
    s_rebuild_ready = 0;
    assert(pe_pe1_skin_rebuild_one("daniel", why, sizeof why) == 0);
    assert(strstr(why, "Restart") && s_reads == 0 && s_find == 0 && s_invalidated == 0);
    s_rebuild_ready = 1;
    g_CdImageVolumes[0] = g_CdImageVolumes[1] = NULL;

    /* Live disc preview resolves exact (map, actor) for PE_MODEL_ROOM */
    assert(s_registered_builder->preview("daniel", &src) == 1);
    assert(src.kind == PE_MODEL_ROOM && src.map == 25 && src.actor == 3);
    assert(s_registered_builder->preview("wayne", &src) == 1);
    assert(src.kind == PE_MODEL_ROOM && src.map == 48 && src.actor == 2);
    assert(s_registered_builder->preview("unknown_skin", &src) == 0);
}

int main(void) {
    test_catalog_integrity();
    test_builder_registration_and_live_preview();
    printf("pe_mod_pe1_skins_test: all tests passed!\n");
    return 0;
}
