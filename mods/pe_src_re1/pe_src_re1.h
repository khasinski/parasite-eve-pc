#ifndef PE_SRC_RE1_H
#define PE_SRC_RE1_H

int pe_re1_enemy_sounds_register(void);
#include "pe_imp.h"
#include "pe_imp_weapon.h"
#include "pe_imp_rig.h"

extern const PeImpRig g_re1_human_rig;

int re1_emd_parse(const uint8_t *data, uint32_t size, PeImpModel *m, char *why, size_t n);
extern const PeImpReader g_re1_emd_ps1, g_re1_emd_npc_ps1, g_re1_emd_alt_ps1;
extern const PeImpReader g_re1_sound_ps1, g_re1_music_ps1, g_re1_rooms_ps1, g_re1_logic_ps1, g_re1_door_ps1, g_re1_items_ps1, g_re1_item_icons_ps1, g_re1_movies_ps1, g_re1_files_ps1, g_re1_objects_ps1, g_re1_file_text_ps1, g_re1_door_models_ps1, g_re1_room_anims_ps1, g_re1_maps_ps1, g_re1_monsters_ps1, g_re1_person_moves_ps1, g_re1_weapon_moves_ps1, g_re1_weapons_ps1, g_re1_core_effects_ps1, g_re1_room_effects_ps1;
extern const PeImpWeaponSource g_re1_weapon_source;
/* RE1 moves: the EMR at emr (s16 angles) and the EDD at edd, inside data[0, size) */
PeImpAnimation *re1_moves(const uint8_t *data, uint32_t size, uint32_t emr, uint32_t edd);
extern const char g_re1_naming[];

/* RE-Play only (world/pe_src_re1_world.c): registers the room, audio and movie readers. 0, or 1
 * (logged) if the importer refused one. */
int pe_src_re1_world_init(void);

#endif
