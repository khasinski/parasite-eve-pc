#ifndef PE_WARDROBE_PE1_ADAPTER_H
#define PE_WARDROBE_PE1_ADAPTER_H

#include "../../pe_wardrobe.h"

/* PE1 built-in costumes (pe1_costumes.c) */
const char *pe_pack_pe1_costume_key(int index);
void pe_pack_pe1_costumes_register(void);

/* PE1 native in-game Wardrobe menu (pe1_menu.c) */
void pe_wardrobe_menu_register(const char *mod_id);

/* The gun Aya holds, for the weapons on view (pe1_weapons.c) */
void pe1_weapons_register(void);

/* The weapon look she wears, in battle and the field (pe1_weapon_worn.c) */
void pe1_weapon_worn_register(const char *mod_id);
int  pe1_weapon_worn_on(void);               /* her weapon is drawn from our model and picture now */

/* PE1 runtime skin loader (pe1_skin_loader.c) */
void pe1_skin_register(const char *mod_id);
int  pe1_skin_register_builder(const PeSkinAutoBuilder *builder);
int  pe1_skin_available(const char *folder);
int  pe1_skin_on_disk(const char *folder);
int  pe1_skin_ensure(const char *folder, char *why, size_t size);
int  pe1_skin_preview_source(const char *folder, PeModelSource *out);
int  pe1_skin_rebuild_ready(const char *folder);
void pe1_skin_invalidate_cache(const char *folder);
int  pe1_skin_instant(void);
int  pe1_skin_appearance_ready(const PeCostume *c);
const void *pe1_skin_weapon_move(int kind, unsigned row);

/* PE1 binary skin packer (pe1_skin_packer.c) */
void pe1_skin_packer_register(void);

#endif
