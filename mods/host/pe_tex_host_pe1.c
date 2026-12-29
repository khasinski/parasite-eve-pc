#include "pe_tex_host_pe1.h"

#include <stdio.h>
#include <string.h>

#include "pe_game.h"
#include "pe_mod_host.h"
#include "pe_tex_api.h"
#include "pe_tex_mgr.h"

#ifdef __psyz
#include <psyz/gpu.h>
#endif

/* ---- PsyZ ---- a graphics reset is its own business: it keeps the pixels and loads them again. */

#if defined(__psyz) && defined(PSYZ_TPAGE_BANK_MASK)
_Static_assert(PE_TEX_TPAGE_BANK_MASK == PSYZ_TPAGE_BANK_MASK, "PsyZ names a bank with the same bits");
static int bank_count(void *user) { (void)user; return Psyz_GpuGetExtraTextureBankCount(); }
static int upload(void *user, int bank, int x, int y, int w, int h, const uint16_t *pixels) {
    (void)user;
    return Psyz_GpuLoadExtraTexture(bank, x, y, w, h, pixels);
}
static void clear(void *user, int bank) { (void)user; Psyz_GpuClearExtraTextureBank(bank); }
static const PeTexBackend s_psyz = {bank_count, upload, clear, NULL};
#else
static const PeTexBackend s_psyz = {NULL, NULL, NULL, NULL};       /* no banks: every request is refused */
#endif

static PeTexMgr *s_mgr;

/* ---- the log ---- what was refused and who has the room, once until that changes: a mod may ask again
 * every frame. */

typedef struct { char text[900]; size_t n; } Line;

static void add(Line *l, const char *text) {
    const size_t n = strlen(text);
    if (l->n + n < sizeof l->text) memcpy(l->text + l->n, text, n + 1), l->n += n;
}

static void add_held(const PeTexEntry *e, void *user) {
    char text[160];
    snprintf(text, sizeof text, " [%d: %s %s %dx%d+%d]", e->bank, e->owner, e->tag, e->tex_w, e->tex_h, e->clut_count);
    add(user, text);
}

static void log_refused(const PeTexRequest *req, const PeTexPlacement *out) {
    static char last[sizeof ((Line *)0)->text];
    const char *fault = pe_tex_mgr_fault(req, out);
    const int readable = req && req->struct_size >= sizeof *req;   /* else its fields can't be trusted */
    PeTexStats st = {.struct_size = sizeof st};
    Line l = {"", 0};
    char text[220];
    pe_tex_mgr_stats(s_mgr, &st);
    if (!fault && !st.banks) return;                               /* as built: the mods say so */
    snprintf(text, sizeof text, "texture memory: %.48s %.48s refused: ", readable && req->owner ? req->owner : "?",
             readable && req->tag ? req->tag : "");
    add(&l, text);
    if (fault) {
        add(&l, fault);
    } else {
        snprintf(text, sizeof text, "no room for %dx%d+%d; held, by bank:", req->tex_w, req->tex_h, req->clut_count);
        add(&l, text);
        pe_tex_mgr_each(s_mgr, add_held, &l);
    }
    if (!strcmp(l.text, last)) return;
    memcpy(last, l.text, sizeof last);
    pe_mod_log(NULL, "%s", l.text);
}

/* ---- the service ---- */

static PeTexHandle api_alloc(const PeTexRequest *req, PeTexPlacement *out) {
    const PeTexHandle handle = pe_tex_mgr_alloc(s_mgr, req, out);
    if (!handle && s_mgr) log_refused(req, out);
    return handle;
}
static int api_get(PeTexHandle handle, PeTexPlacement *out) { return pe_tex_mgr_get(s_mgr, handle, out); }
static void api_release(PeTexHandle handle) { pe_tex_mgr_release(s_mgr, handle); }
static void api_stats(PeTexStats *out) { pe_tex_mgr_stats(s_mgr, out); }

/* ---- HD pictures ---- the renderer keeps them; which texture each belongs to is kept here, and those
 * whose texture has been released are let go before the next one is put in. */

#if defined(__psyz) && defined(PSYZ_TPAGE_BANK_MASK)
enum { HD_MAX = 96 };
static struct { PeTexHandle texture; int id; } s_hd[HD_MAX];

static void hd_drop_released(void) {
    for (int i = 0; i < HD_MAX; ++i) {
        if (!s_hd[i].id || (pe_tex_mgr_get(s_mgr, s_hd[i].texture, NULL) == 0 && Psyz_GpuHasExtraTextureHd(s_hd[i].id))) continue;
        Psyz_GpuReleaseExtraTextureHd(s_hd[i].id);
        s_hd[i].id = 0;
    }
}

static int api_hd(PeTexHandle handle, const PeTexHd *hd) {
    PeTexPlacement at = {.struct_size = sizeof at};
    PeTexEntry held;
    if (!hd) {
        if (pe_tex_mgr_get(s_mgr, handle, NULL)) return -1;
        for (int i = 0; i < HD_MAX; ++i)
            if (s_hd[i].id && s_hd[i].texture == handle) Psyz_GpuReleaseExtraTextureHd(s_hd[i].id), s_hd[i].id = 0;
        return 1;
    }
    if (hd->struct_size < sizeof *hd || !hd->rgba || pe_tex_mgr_get(s_mgr, handle, &at) ||
        pe_tex_mgr_entry(s_mgr, handle, &held)) return -1;
    const unsigned depth = at.tpage >> 7 & 3u;
    const int texels = depth == PE_TEX_4BPP ? 4 : depth == PE_TEX_8BPP ? 2 : 1;
    if (hd->x < 0 || hd->y < 0 || hd->w <= 0 || hd->h <= 0 || hd->x % texels || hd->w % texels ||
        hd->w > held.tex_w * texels || hd->x > held.tex_w * texels - hd->w || hd->h > held.tex_h ||
        hd->y > held.tex_h - hd->h || hd->clut_row < PE_TEX_HD_ANY_PALETTE ||
        (depth == PE_TEX_15BPP ? hd->clut_row > 0 : hd->clut_row >= held.clut_count)) return -1;
    hd_drop_released();
    int slot = 0;
    while (slot < HD_MAX && s_hd[slot].id) ++slot;
    if (slot == HD_MAX) return 0;
    const int id = Psyz_GpuSetExtraTextureHd(held.bank,
        (int)(at.tpage & 15u) * PE_TEX_PAGE_W + (at.u_offset + hd->x) / texels,
        (int)(at.tpage >> 4 & 1u) * PE_TEX_PAGE_H + at.v_offset + hd->y, hd->w / texels, hd->h,
        hd->clut_row == PE_TEX_HD_ANY_PALETTE ? PSYZ_EXTRA_HD_ANY_CLUT : pe_tex_clut_row(at.clut_base, hd->clut_row), hd->rgba, hd->width, hd->height, hd->pitch);
    if (id <= 0) return id;
    s_hd[slot].texture = handle, s_hd[slot].id = id;
    return 1;
}

static int api_hd_count(PeTexHandle handle) {
    int n = 0;
    if (pe_tex_mgr_get(s_mgr, handle, NULL)) return 0;
    for (int i = 0; i < HD_MAX; ++i)
        n += s_hd[i].id && s_hd[i].texture == handle && Psyz_GpuHasExtraTextureHd(s_hd[i].id);
    return n;
}
#else
static int api_hd(PeTexHandle handle, const PeTexHd *hd) { (void)handle; (void)hd; return 0; }
static int api_hd_count(PeTexHandle handle) { (void)handle; return 0; }
#endif

static const PeTexApi s_api = {
    .struct_size = sizeof s_api, .alloc = api_alloc, .get = api_get, .release = api_release, .stats = api_stats,
    .hd = api_hd, .hd_count = api_hd_count};

/* ---- when PE1's scopes end ---- */

static int s_was_battle;

static int on_frame(void *ctx, void *user) {
    const int battle = pe_in_battle() != 0;
    (void)ctx; (void)user;
    if (s_was_battle && !battle) pe_tex_mgr_end(s_mgr, PE_TEX_SCOPE_BATTLE);
    s_was_battle = battle;
    return 0;
}

/* Between the room's last frame and the next one's load: what a mod loads while the new room loads stays. */
static int on_scene_end(void *ctx, void *user) {
    (void)ctx; (void)user;
    s_was_battle = 0;
    pe_tex_mgr_end(s_mgr, PE_TEX_SCOPE_ROOM);
    pe_tex_mgr_sweep(s_mgr);
    return 0;
}

/* A quick load reads the save while the old room has a frame left to draw: its pictures go when that room does. */
static int on_session(void *ctx, void *user) {
    (void)ctx; (void)user;
    s_was_battle = 0;
    pe_tex_mgr_retire(s_mgr);
    return 0;
}

void pe_tex_host_pe1_install(void) {
    if (s_mgr || !(s_mgr = pe_tex_mgr_create(&s_psyz))) return;
    s_was_battle = 0;
    pe_service_publish(PE_TEX_SERVICE, PE_TEX_SERVICE_VERSION, &s_api, NULL);
    /* Before the mods' own handlers where a scope may just have ended, after them where one is ending. */
    pe_hook_add(PE_HOOK_FRAME, on_frame, NULL, PE_PRIORITY_EARLY, NULL);
    pe_hook_add(PE_HOOK_BATTLE_UPDATE, on_frame, NULL, PE_PRIORITY_EARLY, NULL);
    pe_hook_add(PE_HOOK_SCENE_END, on_scene_end, NULL, PE_PRIORITY_LATE, NULL);
    pe_hook_add(PE_HOOK_SAVE_READ, on_session, NULL, PE_PRIORITY_EARLY, NULL);
    pe_hook_add(PE_HOOK_NEW_GAME, on_session, NULL, PE_PRIORITY_EARLY, NULL);
}

void pe_tex_host_pe1_shutdown(void) {
    pe_tex_mgr_destroy(s_mgr);
    s_mgr = NULL;
}
