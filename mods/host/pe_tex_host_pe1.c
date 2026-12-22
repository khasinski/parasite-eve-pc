#include "pe_tex_host_pe1.h"
#include "pe_frame_cost.h"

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
    if (handle) pe_cost_note(PE_COST_TEX_HOLD, 1);
    return handle;
}
static int api_get(PeTexHandle handle, PeTexPlacement *out) { return pe_tex_mgr_get(s_mgr, handle, out); }
static void api_release(PeTexHandle handle) {
    if (handle && pe_tex_mgr_get(s_mgr, handle, NULL) == 0) pe_cost_note(PE_COST_TEX_DROP, 1);
    pe_tex_mgr_release(s_mgr, handle);
}
static void api_stats(PeTexStats *out) { pe_tex_mgr_stats(s_mgr, out); }

static const PeTexApi s_api = {
    .struct_size = sizeof s_api, .alloc = api_alloc, .get = api_get, .release = api_release, .stats = api_stats};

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
    return 0;
}

static int on_session(void *ctx, void *user) {
    (void)ctx; (void)user;
    s_was_battle = 0;
    pe_tex_mgr_end(s_mgr, PE_TEX_SCOPE_SESSION);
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
