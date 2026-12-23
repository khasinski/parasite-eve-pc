/* --pe1-kit: the six pe1.* services (mods/host/pe_kit_pe1.h) hand out the game's own state and functions,
 * and the two things they added to the game: bag slots for gear that never counts, and the game's music
 * kept playing silently. */
#include "pe1/akao/track.h"
#include "pe1/battle_runtime.h"
#include "pe1/inventory_queries.h"
#include "pe1/inventory_slots.h"
#ifdef PE_MODS
#include "../mods/host/pe_kit_pe1.h"
#include "../mods/host/pe_kit_host.h"
#include "psyz/video.h"
#include "pe1/draw_buffers.h"
#include "pe1/collision_database.h"
#include "pe1/field_collision.h"
#endif

static int native_pe1_kit(void) {
#ifndef PE_MODS
    puts("pe1 kit: a build without mods has no services");
    return 77;
#else
    PeHookInit init = {0, "/tmp/pe-pe1-kit-test/parasite-eve.toml"};
    pe_host_init(&init);
    const Pe1FieldKit *field = pe_service_get(PE1_FIELD_KIT, PE1_KIT_VERSION);
    const Pe1RenderKit *render = pe_service_get(PE1_RENDER_KIT, PE1_KIT_VERSION);
    const Pe1UiKit *ui = pe_service_get(PE1_UI_KIT, PE1_KIT_VERSION);
    const Pe1InventoryKit *inventory = pe_service_get(PE1_INVENTORY_KIT, PE1_KIT_VERSION);
    const Pe1BattleKit *battle = pe_service_get(PE1_BATTLE_KIT, PE1_KIT_VERSION);
    const Pe1StatsKit *stats = pe_service_get(PE1_STATS_KIT, PE1_KIT_VERSION);
    if (!field || !render || !ui || !inventory || !battle || !stats) { fputs("pe1 kit: a service is missing\n", stderr); return 1; }
    if (field->struct_size != sizeof *field || render->struct_size != sizeof *render || ui->struct_size != sizeof *ui ||
        inventory->struct_size != sizeof *inventory || battle->struct_size != sizeof *battle ||
        stats->struct_size != sizeof *stats) return 1;
    if (pe_service_get(PE1_FIELD_KIT, PE1_KIT_VERSION + 1)) return 1;    /* another version isn't offered */

    /* The game's own state, not copies. */
    if (field->player != &g_PlayerEntity || field->pads != g_PadPackets || field->pad_bits != &g_FieldPadBits ||
        field->move_lock != &g_FieldMoveLock || field->scene_token != &g_SceneDispatchToken ||
        field->game != &g_GameState || field->script_vars != g_ScriptVariableBank) return 1;
    if (ui->textboxes != g_TextboxEntries || ui->choice_cursor != &g_DialogueChoiceCursor) return 1;
    if (inventory->player != &g_PlayerInventoryState || inventory->ammo_pools != g_KeyItemRecords ||
        inventory->extra_slots != &g_InvExtraSlotCount) return 1;
    if (battle->saved_tail != &g_SavedBattleStateTail || battle->target_count != &g_BattleTargetCount) return 1;
    if (stats->level_stats(5) != Aya_LookupLevelStats(5) || render->draw_sync != DrawSync) return 1;

    /* The equipped weapon: the record in Aya's equipped slot, or NULL. */
    const AyaSaveState aya = g_AyaSaveState;
    g_AyaSaveState.equipped_weapon_slot = 3;
    g_AyaSaveState.inventory_items[3] = 0x105;
    if (inventory->equipped_weapon() != &g_InventoryRuntime.equipment[5]) return 1;
    g_AyaSaveState.inventory_items[3] = 0x12;      /* an item, not a weapon */
    if (inventory->equipped_weapon()) return 1;
    g_AyaSaveState.equipped_weapon_slot = -1;
    if (inventory->equipped_weapon()) return 1;
    g_AyaSaveState = aya;

    /* Extra slots count in every capacity check. */
    const int bonus = Inv_GetBonusSlotCount();
    *inventory->extra_slots = 2;
    if (Inv_GetBonusSlotCount() != bonus + 2) return 1;
    *inventory->extra_slots = 0;

    /* Muting asks every music voice for its volume again, once; unmuting does too. */
    for (unsigned i = 0; i < 2 * AKAO_VOICE_COUNT; i++) g_AkaoVoiceStateTable[i].update_flags &= ~AKAO_VOICE_PARAM_VOLUME;
    field->set_music_muted(1);
    for (unsigned i = 0; i < 2 * AKAO_VOICE_COUNT; i++)
        if ((g_AkaoVoiceStateTable[i].update_flags & AKAO_VOICE_PARAM_VOLUME) != AKAO_VOICE_PARAM_VOLUME) return 1;
    for (unsigned i = 0; i < 2 * AKAO_VOICE_COUNT; i++) g_AkaoVoiceStateTable[i].update_flags &= ~AKAO_VOICE_PARAM_VOLUME;
    field->set_music_muted(1);                      /* already muted: nothing to do */
    if (g_AkaoVoiceStateTable[0].update_flags & AKAO_VOICE_PARAM_VOLUME) return 1;
    field->set_music_muted(0);
    if (!(g_AkaoVoiceStateTable[0].update_flags & AKAO_VOICE_PARAM_VOLUME)) return 1;


    /* The host kit: PE's own helpers, the functions themselves. */
    const PeDrawKit *draw = pe_service_get(PE_DRAW_KIT, PE_HOST_KIT_VERSION);
    const PeGameKit *game = pe_service_get(PE_GAME_KIT, PE_HOST_KIT_VERSION);
    const PeModelKit *model = pe_service_get(PE_MODEL_KIT, PE_HOST_KIT_VERSION);
    const PeExtensionKit *extension = pe_service_get(PE_EXTENSION_KIT, PE_HOST_KIT_VERSION);
    const PeMenuKit *menu = pe_service_get(PE_MENU_KIT, PE_HOST_KIT_VERSION);
    if (!draw || !game || !model || !extension || !menu) { fputs("pe1 kit: a host service is missing\n", stderr); return 1; }
    if (draw->struct_size != sizeof *draw || game->struct_size != sizeof *game || model->struct_size != sizeof *model ||
        extension->struct_size != sizeof *extension || menu->struct_size != sizeof *menu) return 1;
    if (draw->draw_text != pe_ui_draw_text || draw->gpu_show != pe_ui_gpu_show || draw->gpu_hide_hud != pe_ui_gpu_hide_hud)
        return 1;
    if (game->player != pe_player || game->in_battle != pe_in_battle || game->base_item != pe_base_item) return 1;
    if (model->load != pe_model_load || model->fit != pe_model_fit) return 1;
    if (extension->register_section != pe_extension_register || extension->enable != pe_extension_enable) return 1;
    if (menu->register_dynamic_choice != pe_menu_register_dynamic_choice || menu->panel_close != pe_mod_panel_close)
        return 1;
    /* and they work through the table: a surface drawn on, Aya's actor */
    PeSurface surface = {0};
    if (!draw->surface_begin(&surface, 8, 4) || !surface.pixels) return 1;
    draw->fill_rect(&surface, 0, 0, 8, 4, (PeColor){1, 0, 0, 1});
    draw->surface_finish(&surface);
    if (surface.pixels[0] != 255 || surface.pixels[3] != 255) return 1;
    /* no window here, so a caption can't go up; it says so, as it does for a picture that isn't one */
    if (draw->gpu_show_caption != pe_ui_gpu_show_caption || draw->gpu_show_caption(surface.pixels, 8, 4, 0) ||
        draw->gpu_show_caption(NULL, 8, 4, 0) || draw->gpu_show_caption(surface.pixels, 0, 4, 0)) return 1;
    draw->gpu_hide_caption();
    draw->surface_free(&surface);
    /* HD pictures: there; with no GPU here it says so, and still reads and keeps one */
    const PeHdKit *hd = pe_service_get(PE_HD_KIT, PE_HOST_KIT_VERSION);
    char why[128] = "";
    if (!hd || hd->struct_size != sizeof *hd || hd->add != pe_hd_picture_add || hd->ready(why, sizeof why) || !why[0]) return 1;
    if (game->player() != (BattleEntity *)g_PlayerEntity) return 1;
    if (draw->accent != &pe_ui_accent || render->vsync != Psyz_VideoVSync || field->output_volume() > 100) return 1;
    if (field->collision_db != &g_CollisionDb || field->collision_planes != &g_CollisionPlaneTable ||
        field->find_floor != Entity_FindFloor) return 1;
    if (render->active_draw_slot != &g_ActiveDrawSlot || render->rot_trans_pers != RotTransPers ||
        render->set_rot_matrix != SetRotMatrix || render->set_trans_matrix != SetTransMatrix) return 1;
    /* SDL's own entry fills a jump table with the game's SDL: its first function is the game's */
    const PeSdlKit *sdl = pe_service_get(PE_SDL_KIT, PE_HOST_KIT_VERSION);
    void *table[2048] = {0};
    if (!sdl || sdl->struct_size != sizeof *sdl || sdl->dynapi_entry(0, table, sizeof table) == 0) return 1;   /* a bad version is refused */
    puts("pe1 kit: six services hand out the game's own state and functions, six more PE's own helpers; extra slots and music mute work");
    return 0;
#endif
}
