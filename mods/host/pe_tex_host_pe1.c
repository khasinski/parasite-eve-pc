/* PE1 host adapter for the shared texture memory manager (pe_tex_mgr.h).
 * Layer 1b (docs/CROSS_GAME_HOSTING.md): owns all PE1-specific VRAM reservations, PsyZ / GPU
 * backend callbacks, and room/battle/save lifecycle hooks. */
#include "pe_tex_host_pe1.h"

#include <stddef.h>
#include <stdint.h>

#include "pe_game.h"
#include "pe_hooks.h"
#include "pe_mod_api.h"
#include "pe_mod_host.h"
#include "pe_shared_services.h"
#include "pe_tex_mgr.h"
#include "pe1/display_env.h"
#include "pe1/draw_buffers.h"
#include "pe1/game_state.h"
#include "pe1/psyq_gpu.h"
#include "pe1/psyq_tim.h"

#ifdef __psyz
#include <psyz/gpu.h>
#endif

static PeTexMgr *s_mgr;
static int s_installed;
static int s_was_battle;
static int s_menu_suspended;

/* ---- PsyZ / VRAM backend callbacks ---- */

static int pe1_extra_bank_count(void *user) {
    (void)user;
#if defined(__psyz) && defined(PSYZ_TPAGE_BANK_MASK)
    return Psyz_GpuGetExtraTextureBankCount();
#else
    return 0;
#endif
}

static int pe1_upload_extra(void *user, int bank, int x, int y, int w, int h, const uint16_t *pixels) {
    (void)user;
#if defined(__psyz) && defined(PSYZ_TPAGE_BANK_MASK)
    return Psyz_GpuLoadExtraTexture(bank, x, y, w, h, pixels);
#else
    (void)bank;
    (void)x;
    (void)y;
    (void)w;
    (void)h;
    (void)pixels;
    return -1;
#endif
}

static int pe1_clear_extra_bank(void *user, int bank) {
    (void)user;
#if defined(__psyz) && defined(PSYZ_TPAGE_BANK_MASK)
    return Psyz_GpuClearExtraTextureBank(bank);
#else
    (void)bank;
    return -1;
#endif
}

static int pe1_save_vram(void *user, int x, int y, int w, int h, uint16_t *out) {
    RECT r;
    (void)user;
    if (!out || w <= 0 || h <= 0) return -1;
    r.x = (short)x;
    r.y = (short)y;
    r.w = (short)w;
    r.h = (short)h;
    DrawSync(0);
    StoreImage(&r, (u_long *)out);
    DrawSync(0);
    return 0;
}

static int pe1_upload_vram(void *user, int x, int y, int w, int h, const uint16_t *pixels) {
    RECT r;
    (void)user;
    if (!pixels || w <= 0 || h <= 0) return -1;
    r.x = (short)x;
    r.y = (short)y;
    r.w = (short)w;
    r.h = (short)h;
    LoadImage(&r, (u_long *)pixels);
    DrawSync(0);
    return 0;
}

static void pe1_register_fixed_reservations(void) {
    /* Fixed PE1 VRAM map so bank-0 fallback never overwrites display buffers, fonts, HUD, or
     * FieldFX pages:
     *   (0, 0, 320, 448)     double-buffered 320x224 display/draw buffers
     *   (0, 448, 320, 64)    battle HUD, HUD CLUTs, FieldFX CLUTs
     *   (320, 0, 192, 256)   system/dialogue font + battle status/end-panel font
     *   (832, 256, 192, 256) FieldFX weapon/spell effect pages */
    pe_tex_mgr_reserve(s_mgr, 0, 0, 320, 448, 0);
    pe_tex_mgr_reserve(s_mgr, 0, 448, 320, 64, 0);
    pe_tex_mgr_reserve(s_mgr, 320, 0, 192, 256, 0);
    pe_tex_mgr_reserve(s_mgr, 832, 256, 192, 256, 0);
}

static void pe1_reserve_active_envs(void) {
    if (!s_mgr) return;
    for (int i = 0; i < 2; ++i) {
        const RECT c = g_RenderDrawEnvArray[i].clip;
        const RECT d = g_RenderDispEnvArray[i].disp;
        if (c.w > 0 && c.h > 0) pe_tex_mgr_reserve(s_mgr, c.x, c.y, c.w, c.h, 1);
        if (d.w > 0 && d.h > 0) pe_tex_mgr_reserve(s_mgr, d.x, d.y, d.w, d.h, 1);
    }
}

/* ---- Published "texture_memory" v1 service ---- */

static PeTexHandle api_alloc(const PeTexRequest *req, PeTexPlacement *out) {
    pe1_reserve_active_envs();
    return pe_tex_mgr_alloc(s_mgr, req, out);
}

static int api_alloc_batch(const PeTexRequest *reqs, int count, PeTexPlacement *out_placements) {
    pe1_reserve_active_envs();
    return pe_tex_mgr_alloc_batch(s_mgr, reqs, count, out_placements);
}

static int api_update(PeTexHandle handle, const uint16_t *pixels, const uint16_t *cluts) {
    return pe_tex_mgr_update(s_mgr, handle, pixels, cluts);
}

static int api_get(PeTexHandle handle, PeTexPlacement *out) {
    return pe_tex_mgr_get(s_mgr, handle, out);
}

static void api_release(PeTexHandle handle) {
    pe_tex_mgr_release(s_mgr, handle);
}

static void api_release_owner(const char *owner) {
    pe_tex_mgr_release_owner(s_mgr, owner);
}

static void api_stats(PeTexStats *out) {
    pe_tex_mgr_stats(s_mgr, out);
}

static int api_inspect(PeTexVisitFn visit, void *user) {
    return pe_tex_mgr_inspect(s_mgr, visit, user);
}

static const PeTexApi s_api = {
    sizeof(PeTexApi),
    api_alloc,
    api_alloc_batch,
    api_update,
    api_get,
    api_release,
    api_release_owner,
    api_stats,
    api_inspect
};

/* ---- PE1 lifecycle hooks ---- */

static void sync_lifecycle(void) {
    if (!s_mgr) return;
    const int in_battle = pe_in_battle() != 0;

    if (in_battle && !s_was_battle) {
        s_was_battle = 1;
        pe_tex_mgr_on_event(s_mgr, PE_TEX_EVENT_BATTLE_START);
    } else if (!in_battle && s_was_battle) {
        s_was_battle = 0;
        if (s_menu_suspended) {
            s_menu_suspended = 0;
            pe_tex_mgr_resume_fallback(s_mgr);
        }
        pe_tex_mgr_on_event(s_mgr, PE_TEX_EVENT_BATTLE_END);
    }

    const int menu_open = pe_game_loaded() && (g_GameState.flags & 0x9000) != 0;
    if (menu_open && !s_menu_suspended) {
        s_menu_suspended = 1;
        pe_tex_mgr_suspend_fallback(s_mgr);
    } else if (!menu_open && s_menu_suspended) {
        s_menu_suspended = 0;
        pe_tex_mgr_resume_fallback(s_mgr);
    }
}

static int on_frame(void *ctx, void *user) {
    (void)ctx;
    (void)user;
    sync_lifecycle();
    return 0;
}

static int on_scene_start(void *ctx, void *user) {
    (void)ctx;
    (void)user;
    if (!s_mgr) return 0;
    s_was_battle = pe_in_battle() != 0;
    pe1_reserve_active_envs();
    return 0;
}

/* The room's textures end here, between its last frame and the next room's load: what a mod loads for the
 * new room while it loads stays, and VRAM a fallback texture borrowed is put back before the new room's
 * own pictures arrive, not over them. */
static int on_scene_end(void *ctx, void *user) {
    (void)ctx;
    (void)user;
    if (!s_mgr) return 0;
    s_was_battle = 0;
    if (s_menu_suspended) {
        s_menu_suspended = 0;
        pe_tex_mgr_resume_fallback(s_mgr);
    }
    pe_tex_mgr_on_event(s_mgr, PE_TEX_EVENT_ROOM_CHANGE);
    return 0;
}

static int on_load_or_new_game(void *ctx, void *user) {
    (void)ctx;
    (void)user;
    if (!s_mgr) return 0;
    s_was_battle = 0;
    s_menu_suspended = 0;
    pe_tex_mgr_on_event(s_mgr, PE_TEX_EVENT_LOAD_SAVE);
    return 0;
}

static int on_tim_upload(void *ctx, void *user) {
    const TimFile *tim = ctx;
    (void)user;
    if (!s_mgr || !tim) return 0;
    const int is_ui = !pe_game_loaded() || (g_GameState.flags & 0x9000) != 0;
    const TimBlock *block = &tim->first_block;
    const int blocks = (tim->flags & 8) ? 2 : 1;
    for (int k = 0; k < blocks; ++k) {
        const RECT r = block->header.rect;
        if (r.w > 0 && r.h > 0) {
            pe_tex_mgr_reserve(s_mgr, r.x, r.y, r.w, r.h, is_ui ? 0 : 1);
        }
        block = (const TimBlock *)&block->bytes[block->header.length];
    }
    return 0;
}

void pe_tex_host_pe1_install(void) {
    if (s_installed) return;
    static const PeTexBackend backend = {
        sizeof(PeTexBackend),
        pe1_extra_bank_count,
        pe1_upload_extra,
        pe1_clear_extra_bank,
        pe1_save_vram,
        pe1_upload_vram,
        NULL,
        NULL
    };
    s_mgr = pe_tex_mgr_create(&backend, NULL);
    if (!s_mgr) return;
    pe1_register_fixed_reservations();
    s_was_battle = 0;
    s_menu_suspended = 0;
    s_installed = 1;

    pe_service_publish(PE_TEX_SERVICE, PE_TEX_SERVICE_VERSION, &s_api, NULL);
    pe_hook_add(PE_HOOK_SCENE_START, on_scene_start, NULL, PE_PRIORITY_EARLY, NULL);
    pe_hook_add(PE_HOOK_SCENE_END, on_scene_end, NULL, PE_PRIORITY_LATE, NULL);
    pe_hook_add(PE_HOOK_FRAME, on_frame, NULL, PE_PRIORITY_EARLY, NULL);
    pe_hook_add(PE_HOOK_BATTLE_UPDATE, on_frame, NULL, PE_PRIORITY_EARLY, NULL);
    pe_hook_add(PE_HOOK_SAVE_READ, on_load_or_new_game, NULL, PE_PRIORITY_EARLY, NULL);
    pe_hook_add(PE_HOOK_NEW_GAME, on_load_or_new_game, NULL, PE_PRIORITY_EARLY, NULL);
    pe_hook_add(PE_HOOK_TIM_UPLOAD, on_tim_upload, NULL, PE_PRIORITY_EARLY, NULL);
}

void pe_tex_host_pe1_shutdown(void) {
    if (!s_installed) return;
    pe_tex_mgr_destroy(s_mgr);
    s_mgr = NULL;
    s_installed = 0;
}
