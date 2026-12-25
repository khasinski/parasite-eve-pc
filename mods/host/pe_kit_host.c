/* The host kit (pe_kit_host.h): PE's own helpers, in seven tables. No logic of its own. */
#include "pe_kit_host.h"

#include "pe_mod_api.h"

static const PeDrawKit s_draw = {
    sizeof s_draw, pe_ui_alpha, pe_ui_font_ready, pe_ui_surface_begin, pe_ui_surface_finish, pe_ui_surface_free,
    pe_ui_fill_rect, pe_ui_fill_round_rect, pe_ui_text_width, pe_ui_draw_text, pe_ui_gpu_ready, pe_ui_gpu_window_size,
    pe_ui_gpu_show, pe_ui_gpu_hide, pe_ui_gpu_show_hud, pe_ui_gpu_hide_hud,
    &pe_ui_panel, &pe_ui_border, &pe_ui_accent, &pe_ui_text, &pe_ui_muted,
    pe_ui_gpu_show_caption, pe_ui_gpu_hide_caption,
};
static const PeHdKit s_hd = {
    sizeof s_hd, pe_hd_pictures_ready, pe_hd_picture_decode, pe_hd_picture_image_free, pe_hd_picture_add,
    pe_hd_picture_show, pe_hd_picture_select, pe_hd_picture_release,
};
static const PeGameKit s_game = {
    sizeof s_game, pe_player, pe_aya_core, pe_game_loaded, pe_save_loaded, pe_in_battle, pe_free_field, pe_base_item,
};
static const PeModelKit s_model = {sizeof s_model, pe_model_load, pe_model_fit};
static const PeExtensionKit s_extension = {
    sizeof s_extension, pe_extension_register, pe_extension_enable, pe_extension_available,
};
static const PeMenuKit s_menu = {
    sizeof s_menu, pe_menu_register_live_int, pe_menu_register_live_choice, pe_menu_live_choice_resize,
    pe_menu_register_dynamic_choice, pe_menu_register_live_dynamic_choice, pe_mod_panel_close,
};
static const PeImportKit s_import = {
    sizeof s_import, pe_imp_add_type, pe_imp_catalog_load, pe_imp_catalog_assets, pe_imp_catalog_disc_sources,
    pe_imp_catalog_release, pe_imp_catalog_model, pe_imp_catalog_animation, pe_imp_catalog_sound,
    pe_imp_catalog_song, pe_imp_catalog_imageset, pe_imp_model_free, pe_imp_animation_free,
    pe_imp_enemy_kind_asset, pe_imp_enemy_body, pe_imp_enemy_starts, pe_imp_enemy_move_hints,
    pe_imp_enemy_cues, pe_imp_enemy_strength, pe_imp_enemy_next_form,
};

#if !defined(PE_PS5) && !defined(__ANDROID__)
extern int32_t SDL_DYNAPI_entry(uint32_t api_version, void *table, uint32_t table_size);   /* SDL_dynapi.c */
static const PeSdlKit s_sdl = {sizeof s_sdl, SDL_DYNAPI_entry};
#endif

void pe_kit_host_publish(void) {
    pe_service_publish(PE_DRAW_KIT, PE_HOST_KIT_VERSION, &s_draw, NULL);
    pe_service_publish(PE_HD_KIT, PE_HOST_KIT_VERSION, &s_hd, NULL);
    pe_service_publish(PE_GAME_KIT, PE_HOST_KIT_VERSION, &s_game, NULL);
    pe_service_publish(PE_MODEL_KIT, PE_HOST_KIT_VERSION, &s_model, NULL);
    pe_service_publish(PE_EXTENSION_KIT, PE_HOST_KIT_VERSION, &s_extension, NULL);
    pe_service_publish(PE_MENU_KIT, PE_HOST_KIT_VERSION, &s_menu, NULL);
    pe_service_publish(PE_IMPORT_KIT, PE_HOST_KIT_VERSION, &s_import, NULL);
#if !defined(PE_PS5) && !defined(__ANDROID__)
    pe_service_publish(PE_SDL_KIT, PE_HOST_KIT_VERSION, &s_sdl, NULL);
#endif
}
