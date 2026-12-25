#ifndef PE_KIT_HOST_H
#define PE_KIT_HOST_H

/* The host kit: PE's own helpers a mod built outside this repository (a native plugin) can't call by
 * name, in seven tables beside the PE1 kit (pe_kit_pe1.h). Each field is the host's function as PE's
 * own mods call it; the types are the host's headers named below. Main thread only.
 *
 *     const PeDrawKit *draw = pe_service_get(PE_DRAW_KIT, PE_HOST_KIT_VERSION);
 *     if (draw && draw->gpu_ready()) draw->gpu_show(&surface, x, y, 0.5f);
 *
 * The header-only helpers need no table: texture holds (pe_tex_api.h, over texture_memory), the
 * game's glyphs (pe_gametext.h) and little-endian reads (import/core/pe_bytes.h). A field past
 * struct_size isn't in this host; new ones go at the end. */

#include <stdint.h>
#include "pe_extension_store.h"
#include "pe_game.h"
#include "pe_hd_pictures.h"
#include "../import/core/pe_imp.h"
#include "../import/core/pe_imp_enemy.h"
#include "pe_mod_menu.h"
#include "pe_model.h"
#include "pe_model_view.h"
#include "ui/pe_ui.h"

#define PE_HOST_KIT_VERSION 1
#define PE_DRAW_KIT "pe.draw"
#define PE_GAME_KIT "pe.game"
#define PE_MODEL_KIT "pe.model"
#define PE_EXTENSION_KIT "pe.extension"
#define PE_MENU_KIT "pe.menu"
#define PE_SDL_KIT "pe.sdl"
#define PE_HD_KIT "pe.hd"
#define PE_IMPORT_KIT "pe.import"

/* PE's own drawing (ui/pe_ui.h): pictures drawn on the CPU, shown over the game in its window. */
typedef struct PeDrawKit {
    uint32_t struct_size;
    PeColor (*alpha)(PeColor c, float a);
    int (*font_ready)(void);
    int (*surface_begin)(PeSurface *s, int w, int h);
    void (*surface_finish)(PeSurface *s);
    void (*surface_free)(PeSurface *s);
    void (*fill_rect)(PeSurface *s, int x, int y, int w, int h, PeColor c);
    void (*fill_round_rect)(PeSurface *s, float x, float y, float w, float h, float r, PeColor c);
    float (*text_width)(const char *text, float em);
    void (*draw_text)(PeSurface *s, float x, float baseline, float em, const char *text, PeColor c, PeAlign align);
    int (*gpu_ready)(void);
    int (*gpu_window_size)(int *w, int *h);
    int (*gpu_show)(const PeSurface *s, int x, int y, float dim);
    void (*gpu_hide)(void);
    int (*gpu_show_hud)(const uint8_t *rgba, int w, int h, float aspect);
    void (*gpu_hide_hud)(void);
    const PeColor *panel, *border, *accent, *text, *muted;   /* PE's own colours (pe_ui_panel ...) */
    int (*gpu_show_caption)(const uint8_t *rgba, int w, int h, int up);
    void (*gpu_hide_caption)(void);
} PeDrawKit;

/* HD versions of a mod's flat pictures (pe_hd_pictures.h, which says what each does). */
typedef struct PeHdKit {
    uint32_t struct_size;
    int (*ready)(char *why, size_t n);
    int (*decode)(const uint8_t *data, size_t size, PeImage *out);
    void (*image_free)(PeImage *image);
    PeHdHandle (*add)(const PeHdPictureRequest *request, char *why, size_t n);
    int (*show)(PeHdHandle picture);
    int (*select)(PeHdHandle picture, int tile, unsigned u0, unsigned v0, uint32_t *words);
    void (*release)(PeHdHandle picture);
} PeHdKit;

/* What's running (pe_game.h): Aya, the game's state, the item table. */
typedef struct PeGameKit {
    uint32_t struct_size;
    BattleEntity *(*player)(void);
    Combatant *(*aya_core)(void);
    int (*game_loaded)(void);
    int (*save_loaded)(void);
    int (*in_battle)(void);
    int (*free_field)(void);
    ItemDataRecord *(*base_item)(unsigned id);
} PeGameKit;

/* The game's own models (pe_model.h) and their size (pe_model_view.h). */
typedef struct PeModelKit {
    uint32_t struct_size;
    const PeModel *(*load)(const PeModelSource *src);
    int (*fit)(const PeModel *m, PeViewFit *fit);
} PeModelKit;

/* A mod's own sections in the save's companion store (pe_extension_store.h). */
typedef struct PeExtensionKit {
    uint32_t struct_size;
    int (*register_section)(const PeExtensionSection *section);
    PeRegResult (*enable)(const PeExtensionSection *section);
    int (*available)(const PeExtensionSection *section);
} PeExtensionKit;

/* Menu rows the plugin table (pe_plugin.h) doesn't have (pe_mod_menu.h). */
typedef struct PeMenuKit {
    uint32_t struct_size;
    int (*register_live_int)(const char *sub, const char *label, const char *description, int minimum, int maximum,
                             int step, PeMenuGet get, PeMenuSet set);
    int (*register_live_choice)(const char *sub, const char *label, const char *description, const char *const *names,
                                unsigned count, PeMenuGet get, PeMenuSet set);
    int (*live_choice_resize)(const char *const *names, unsigned count);
    int (*register_dynamic_choice)(const char *sub, const char *label, const char *description, int *index,
                                   unsigned max_count, PeMenuChoiceCount count_fn, PeMenuChoiceName name_fn);
    int (*register_live_dynamic_choice)(const char *sub, const char *label, const char *description, unsigned max_count,
                                        PeMenuChoiceCount count_fn, PeMenuChoiceName name_fn, PeMenuGet get,
                                        PeMenuSet set);
    void (*panel_close)(void);
} PeMenuKit;

/* The game's own SDL, for a mod that calls SDL: one SDL in the game, not a second. SDL's own way to
 * hand its functions to another copy of it: a plugin built against the same SDL headers keeps a jump
 * table of SDL_dynapi_procs.h and has dynapi_entry fill it (SDL_DYNAPI_entry(SDL_DYNAPI_VERSION, table,
 * sizeof table): 0 when filled). Desktops only, where native plugins load. */
typedef struct PeSdlKit {
    uint32_t struct_size;
    int32_t (*dynapi_entry)(uint32_t api_version, void *table, uint32_t table_size);
} PeSdlKit;

/* The game's single import registry and store (pe_imp.h, pe_imp_enemy.h): lets native plugins
 * read assets decoded by WASM import add-ons without compiling a second copy of the import library. */
typedef struct PeImportKit {
    uint32_t struct_size;
    int (*add_type)(const PeImpTypeOps *ops);
    int (*catalog_load)(const char *root, const char *asset_id, uint32_t type, void **obj, char *why, size_t n);
    int (*catalog_assets)(const char *root, const char *game, PeImpAsset **out);
    int (*catalog_disc_sources)(const char *root, const char *asset_id, uint32_t type,
                                PeImpDiscSource *out, int max, char *why, size_t n);
    void (*catalog_release)(void);
    int (*catalog_model)(const char *root, const char *asset_id, PeImpModel *m, char *why, size_t n);
    int (*catalog_animation)(const char *root, const char *asset_id, PeImpAnimation *a, char *why, size_t n);
    int (*catalog_sound)(const char *root, const char *asset_id, PeImpSound **sound, char *why, size_t n);
    int (*catalog_song)(const char *root, const char *asset_id, PeImpSong **song, char *why, size_t n);
    int (*catalog_imageset)(const char *root, const char *asset_id, PeImpImageSet **set, char *why, size_t n);
    void (*model_free)(PeImpModel *m);
    void (*animation_free)(PeImpAnimation *a);
    int (*enemy_kind_asset)(const char *game, unsigned kind, char *asset_id, size_t n);
    PeImpEnemyBody (*enemy_body)(const char *asset_id);
    const PeImpEnemyStart *(*enemy_starts)(const char *asset_id);
    PeImpEnemyMoveHints (*enemy_move_hints)(const char *asset_id);
    const PeImpEnemyCues *(*enemy_cues)(const char *asset_id);
    int (*enemy_strength)(const char *asset_id, int *life, int *power);
    int (*enemy_next_form)(const char *asset_id, char *out, size_t size);
} PeImportKit;

void pe_kit_host_publish(void);

#endif
