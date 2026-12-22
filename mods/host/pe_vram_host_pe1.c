#include "pe_vram_host_pe1.h"
#include "pe_frame_cost.h"

#include <stdio.h>
#include <string.h>

#include "pe_game.h"
#include "pe_mod_host.h"
#include "pe_vram_api.h"
#include "pe_vram_ledger.h"
#include "pe1/psyq_tim.h"

static PeVramLedger s_ledger;
static int s_installed;

/* ---- the log ---- each clash once (the ledger keeps count), each battle's map once it ends */

static void tell(void *user, const char *kind, const PeVramRect *game, const char *owner, const char *tag,
                 const PeVramRect *claim, const char *other) {
    (void)user;
    if (other) {
        pe_mod_log(NULL, "game texture memory: %s's %s at %d,%d %dx%d meets %s's part %d,%d %dx%d", owner,
                   tag[0] ? tag : "claim", claim->x, claim->y, claim->w, claim->h, other, game->x, game->y, game->w,
                   game->h);
        return;
    }
    pe_mod_log(NULL, "game texture memory: the game's image at %d,%d %dx%d %s %s %s's part %d,%d %dx%d", game->x,
               game->y, game->w, game->h, strcmp(kind, "over") ? "is under" : "was loaded over", owner,
               tag[0] ? tag : "claimed", claim->x, claim->y, claim->w, claim->h);
}

static void log_map(void) {
    const PeVramRect *map;
    const int n = pe_vram_ledger_map(&s_ledger, &map);
    char text[900];
    size_t used;
    if (!n) return;
    used = (size_t)snprintf(text, sizeof text, "battle texture map: %d image(s) the game loaded%s:", n,
                            s_ledger.dropped ? " (more not kept)" : "");
    for (int i = 0; i < n && used < sizeof text; i++)
        used += (size_t)snprintf(text + used, sizeof text - used, " %d,%d %dx%d", map[i].x, map[i].y, map[i].w, map[i].h);
    pe_mod_log(NULL, "%s", text);
}

/* The battle's own images load while it is entered (Boot_MemCardStepInit's 0x39 phase), before the
 * game marks it running: its map counts from the entry. */
static int battle_now(void) { return pe_in_battle() || pe_battle_entering(); }

static void battle(int on) {
    if (s_ledger.in_battle && !on) log_map();
    pe_vram_ledger_battle(&s_ledger, on);
}

/* ---- what the game loads ---- */

static PeVramRect from(const RECT *r) { return (PeVramRect){r->x, r->y, r->w, r->h}; }

/* A TIM's two places, read as Asset_LoadTimImage reads them: the palette block first when flag 8 says so. */
static int on_tim(void *ctx, void *user) {
    const TimFile *tim = ctx;
    const TimBlock *image;
    (void)user;
    if (!tim) return 0;
    battle(battle_now());
    image = &tim->first_block;
    pe_cost_note(PE_COST_UPLOAD, tim->flags & 8 ? 2u : 1u);
    if (tim->flags & 8) {
        pe_vram_ledger_game_upload(&s_ledger, from(&tim->first_block.header.rect));
        image = (const TimBlock *)&tim->first_block.bytes[tim->first_block.header.length];
    }
    pe_vram_ledger_game_upload(&s_ledger, from(&image->header.rect));
    return 0;
}

static int on_upload(void *ctx, void *user) {
    (void)user;
    if (!ctx) return 0;
    pe_cost_note(PE_COST_UPLOAD, 1);
    battle(battle_now());
    pe_vram_ledger_game_upload(&s_ledger, from(ctx));
    return 0;
}

/* ---- scopes ---- */

static int on_frame(void *ctx, void *user) {
    (void)ctx; (void)user;
    battle(battle_now());
    return 0;
}

static int on_scene_end(void *ctx, void *user) {
    (void)ctx; (void)user;
    battle(0);
    pe_vram_ledger_end(&s_ledger, PE_TEX_SCOPE_ROOM);
    return 0;
}

static int on_session(void *ctx, void *user) {
    (void)ctx; (void)user;
    battle(0);
    pe_vram_ledger_end(&s_ledger, PE_TEX_SCOPE_SESSION);
    return 0;
}

/* ---- the service ---- */

static uint32_t api_claim(const char *owner, const char *tag, int x, int y, int w, int h, PeTexScope scope) {
    battle(battle_now());   /* a claim made as a battle starts checks that battle's images */
    return pe_vram_ledger_claim(&s_ledger, owner, tag, (PeVramRect){x, y, w, h}, scope);
}
static uint32_t api_claim_as(const char *owner, const char *tag, int x, int y, int w, int h, PeTexScope scope, int kind) {
    battle(battle_now());
    return pe_vram_ledger_claim_as(&s_ledger, owner, tag, (PeVramRect){x, y, w, h}, scope, kind);
}
static void api_release(uint32_t handle) { pe_vram_ledger_release(&s_ledger, handle); }
static int api_live(uint32_t handle) { return pe_vram_ledger_live(&s_ledger, handle); }

static const PeVramApi s_api = {.struct_size = sizeof s_api, .claim = api_claim, .release = api_release,
                                .claim_as = api_claim_as, .live = api_live};

void pe_vram_host_pe1_install(void) {
    if (s_installed) return;
    s_installed = 1;
    pe_vram_ledger_init(&s_ledger, tell, NULL);
    pe_service_publish(PE_VRAM_SERVICE, PE_VRAM_SERVICE_VERSION, &s_api, NULL);
    /* Before the mods: a battle's start is seen before a mod claims in it; its end after they release. */
    pe_hook_add(PE_HOOK_TIM_UPLOAD, on_tim, NULL, PE_PRIORITY_EARLY, NULL);
    pe_hook_add(PE_HOOK_VRAM_UPLOAD, on_upload, NULL, PE_PRIORITY_EARLY, NULL);
    pe_hook_add(PE_HOOK_FRAME, on_frame, NULL, PE_PRIORITY_EARLY, NULL);
    pe_hook_add(PE_HOOK_BATTLE_UPDATE, on_frame, NULL, PE_PRIORITY_EARLY, NULL);
    pe_hook_add(PE_HOOK_SCENE_END, on_scene_end, NULL, PE_PRIORITY_LATE, NULL);
    pe_hook_add(PE_HOOK_SAVE_READ, on_session, NULL, PE_PRIORITY_EARLY, NULL);
    pe_hook_add(PE_HOOK_NEW_GAME, on_session, NULL, PE_PRIORITY_EARLY, NULL);
}

void pe_vram_host_pe1_shutdown(void) {
    s_installed = 0;
    pe_vram_ledger_init(&s_ledger, NULL, NULL);
}
