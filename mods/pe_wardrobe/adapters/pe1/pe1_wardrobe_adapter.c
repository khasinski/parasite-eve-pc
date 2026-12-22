/* Parasite Eve 1 game adapter for Wardrobe.
 * Connects PE1's gameplay banks, room reload, battle check, native menu, skin loader, disc NPC
 * builder, legacy pe_collection.dat import, and save-state checkpoint walk to the portable core. */
#include "../../../host/pe_file_io.h"
#include <limits.h>
#include <stddef.h>
#include <stdio.h>
#include <stdint.h>

#include "pe_game.h"
#include "pe_mod_host.h"
#include "pe1/game_state.h"
#include "pe1_disc_builder.h"
#include "pe1_wardrobe_adapter.h"

#define PE_V1_FILE     "pe_collection.dat"
#define PE_RELOAD_ROOM 0x2000u
#define PE_RELOAD_SAME 0x800u
#define PE_NEW_BUNDLE  0x200000u

static const char *pe1_active_char(void) { return "aya"; }
static int pe1_game_loaded(void) { return pe_game_loaded(); }
static int pe1_in_battle(void) { return pe_in_battle(); }
static int pe1_free_field(void) { return pe_free_field(); }
static int pe1_valid_bank(int b) { return b == 10 || b == 12 || b == 13; }
static int pe1_story_bank(void) { return pe1_valid_bank(g_SceneAreaType) ? g_SceneAreaType : 12; }
static int pe1_loaded_bank(void) { return g_GameState.loaded_entity_bank; }

static int pe1_request_reload(void) {
    if (!pe_game_loaded() || pe_in_battle() || (unsigned)(g_SceneAreaType - 10u) >= 5u) return 0;
    g_GameStateFlags |= PE_RELOAD_ROOM;
    g_GameState.flags |= PE_RELOAD_SAME;
    return 1;
}

static int pe1_on_player_bank(void *ctx, void *user) {
    const PeCostume *c;
    (void)ctx;
    (void)user;
    if (!pe_save_loaded() || g_GameState.entity_texture_phase != 0) return 0;
    c = pe_wardrobe_resolve_bank(g_SceneAreaType);
    if (!c || c->bank < 0 || g_SceneAreaType == c->bank) return 0;
    g_SceneAreaType = (u8)c->bank;
    if (c->bank != g_GameState.loaded_entity_bank) g_GameState.flags |= PE_NEW_BUNDLE;
    g_GameState.story_day_flags |= 1u;
    pe_log("skin", "costume=%s bank=%d", c->key, c->bank);
    return 0;
}

/* Legacy psxrecomp pe_collection.dat one-time import. */
typedef struct PeProfileV1 {
    uint32_t magic, version;
    uint64_t skins;
    uint8_t worn, reserved[7];
    uint8_t creature[128];
    uint32_t checksum;
} PeProfileV1;
_Static_assert(sizeof(PeProfileV1) == 160, "the recomp's pe_collection.dat layout");

static int pe1_legacy_import(char *source_out, size_t cap) {
    char path[1100];
    PeProfileV1 v1;
    uint32_t sum = 0x5A17C0DEu;
    const char *key;
    size_t i;
    FILE *f;
    int ok;
    if (pe_mod_path(path, sizeof path, PE_V1_FILE) != 0 || !(f = pe_file_open(path, "rb"))) return 0;
    ok = fread(&v1, 1, sizeof v1, f) == sizeof v1;
    fclose(f);
    for (i = 0; ok && i < offsetof(PeProfileV1, checksum); ++i)
        sum = (sum << 5) + sum + ((const uint8_t *)&v1)[i];
    if (!ok || v1.magic != 0x4C434550u || v1.version != 1u || sum != v1.checksum) return 0;
    for (i = 1; i < 64; ++i)
        if (((v1.skins >> i) & 1u) && (key = pe_pack_pe1_costume_key((int)i))) pe_ward_profile_own(key);
    if ((key = pe_pack_pe1_costume_key(v1.worn)) && v1.worn) pe_ward_profile_set_worn(key);
    if (source_out && cap) snprintf(source_out, cap, "%s", PE_V1_FILE);
    return 1;
}

static void pe1_init(const char *mod_id) {
    pe1_weapons_register();                  /* before the menu, which lists them */
    pe_wardrobe_menu_register(mod_id);
    pe1_skin_register(mod_id);
    pe_pe1_skin_builder_register(mod_id);
    pe_pack_pe1_costumes_register();
    pe1_weapon_worn_register(mod_id);
    pe_hook_add(PE_HOOK_PLAYER_BANK, pe1_on_player_bank, NULL, PE_PRIORITY_NORMAL, mod_id);
}

static const PeWardrobeHost k_pe1_host = {
    "pe1",
    "aya",
    "Aya's own clothes",
    "junk",
    "Junk",
    pe1_init,
    pe1_active_char,
    pe1_game_loaded,
    pe1_in_battle,
    pe1_free_field,
    pe1_valid_bank,
    pe1_story_bank,
    pe1_loaded_bank,
    pe1_request_reload,
    NULL,
    pe1_legacy_import,
    pe_pe1_skin_rebuild_one,
    pe_pe1_skin_build_all,
};

static const PeWardrobeBackend k_pe1_backend = {
    pe1_skin_available,
    pe1_skin_on_disk,
    pe1_skin_ensure,
    pe1_skin_preview_source,
    pe1_skin_rebuild_ready,
    pe1_skin_invalidate_cache,
    pe1_skin_instant,
    pe1_skin_appearance_ready,
    pe1_skin_weapon_move,
    pe1_skin_register_builder,
    NULL,
};

void pe_wardrobe_game_register_builtin(void) {
    pe_wardrobe_game_register(&k_pe1_host, &k_pe1_backend);
    pe1_skin_packer_register();
}

#if PE_NATIVE_STATE_CPU_COMPONENTS
#include "pe_checkpoint_collection.h"
int pe_wardrobe_checkpoint_walk(const unsigned char *in, unsigned char *out, int apply) {
    uint32_t epoch = 0;
    int costumes = 0, ev = -1, room_bank = -1, blocked = 0;
    if (pe1_weapon_worn_on()) return 0;      /* as with a costume: our model must not end up in a saved state */
    if (!pe_wardrobe_checkpoint_export(&epoch, &costumes, &ev, &room_bank, &blocked) || blocked) return 0;
    if (apply && (!in || !pe_wardrobe_checkpoint_walk(in, 0, 0))) return 0;
    PeCheckpointWire w = {in, out, 0, apply, 1};
    PE_CK_U(w, epoch, 1, UINT32_MAX - 1, 1);
    PE_CK_S(w, costumes, 0, 256, 1);
    PE_CK_S(w, ev, -1, INT_MAX, 1);
    PE_CK_S(w, room_bank, -1, 255, 1);
    if (apply && w.ok && w.at == 16) pe_wardrobe_checkpoint_import(epoch, costumes, ev, room_bank);
    return w.ok && w.at == 16;
}
#endif
