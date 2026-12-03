#ifndef PE_WARDROBE_H
#define PE_WARDROBE_H

/* The Wardrobe's private interface, shared by its files:
 *   pe_wardrobe_mod.c          the mod, Junk, messages
 *   pe_wardrobe_profile.c      the profile: costumes owned and the one worn, kept across games
 *   pe_wardrobe.c              the costume registry (`costumes` and `wardrobe` services); F1 pages
 *   pe_wardrobe_menu.c         the Wardrobe screen in Aya's menu
 *   pe_wardrobe_weapons.c      weapons on view there: Aya's gun and imported weapons
 *   pe_skin_loader.c           character skins (costumes with a `bundle` folder)
 *   pe_pack_pe1_costumes.c     Parasite Eve's own costumes, registered like any other pack
 *   pe_packs.c                 character packs from <preferences>/packs/ (zip or folder)
 * The Wardrobe is a mod of its own (bridge findings D8 §12, D9): it needs no other mod. Junk is
 * reached through the `junk` service when a mod publishes it. Other mods add costumes through the
 * services (host/pe_services.h), never through these files. */

#include <stdint.h>

#include "pe_services.h"

/* ---- profile (pe_wardrobe_profile.c) ----
 * pe_wardrobe.ini beside the preferences, a line per record:
 *   format 1                 (first; a newer format is read but never rewritten)
 *   imported <source>        (where its records first came from; see the profile's import)
 *   costume <key>            (owned)
 *   worn <key>
 * Records of packs that aren't loaded are kept as read. */
void pe_ward_profile_load(void);
void pe_ward_profile_transactions_init(void);
int pe_ward_profile_save(void);              /* checked staged write; 0 keeps dirty state */
/* Acquisition staging is private, single-owner and process-local; not a two-file crash journal. */
int pe_ward_profile_prepare_owned(const char *key);
int pe_ward_profile_commit_owned(void);
void pe_ward_profile_cancel_owned(void);
void pe_ward_profile_tick(void);              /* saves if changed */
void pe_ward_profile_clear(void);
int pe_ward_profile_owned(const char *key);
void pe_ward_profile_own(const char *key);
int pe_ward_profile_forget(const char *key);  /* 1 if it was owned */
const char *pe_ward_profile_worn(void);       /* "" = Aya's own */
void pe_ward_profile_set_worn(const char *key);

/* The recomp's pe_collection.dat import needs the PE pack's costume keys by the recomp's indexes. */
const char *pe_pack_pe1_costume_key(int index);
void pe_pack_pe1_costumes_register(void);

/* ---- Junk and messages (pe_wardrobe_mod.c) ---- */
int pe_ward_junk_ready(char *why, unsigned size);   /* 0 with a reason when Junk can't be spent */
unsigned pe_ward_junk(void);
int pe_ward_spend(unsigned n);
int pe_ward_refund(unsigned n);
void pe_ward_say(const char *text);         /* a toast, also kept for the pages' Result rows */
const char *pe_ward_last_said(void);

/* ---- the registry (pe_wardrobe.c) ---- */
extern const PeCostumesApi g_pe_costumes_api;
void pe_wardrobe_register(const char *mod_id);
void pe_wardrobe_reset(void);

/* For the Wardrobe screen in Aya's menu (pe_wardrobe_menu.c): costumes owned and wearable now. */
int pe_wardrobe_story_bank(void);             /* original room outfit, before costume overrides */
int pe_wardrobe_owned_count(void);
const PeCostume *pe_wardrobe_owned(int k);
const PeCostume *pe_wardrobe_worn(void);         /* NULL: Aya's own clothes */
const PeCostume *pe_wardrobe_browsed(void);      /* F1 candidate, never applies it */
void pe_wardrobe_wear_later(const PeCostume *c); /* worn from the next room load (the menu's close) */
void pe_wardrobe_menu_register(const char *mod_id);

/* ---- weapons on view (pe_wardrobe_weapons.c): looked at, never equipped ----
 * Entry 0 is the gun Aya holds (Parasite Eve draws one model for every weapon); then each weapon
 * imported from another game, by game. Read again at each refresh (the screen's opening). */
void pe_ward_weapons_refresh(void);
void pe_ward_weapons_release(void);              /* the screen closed: converted models freed */
int pe_ward_weapons_count(void);
const char *pe_ward_weapon_name(int k);
const char *pe_ward_weapon_group(int k);         /* "Parasite Eve", "Resident Evil 2", ... */
const char *pe_ward_weapon_note(int k);
int pe_ward_weapon_source(int k, PeModelSource *src);   /* 0 if there's no such weapon */

/* ---- character packs (pe_packs.c) ----
 * A pack costume's bundle is "@<pack id>/<folder>"; the skin loader reads its files through here. */
void pe_packs_scan(void);                        /* at start-up */
void pe_packs_register(void);                    /* their costumes into the registry */
int pe_packs_add_new(char *names, unsigned size); /* while running: only new packs / characters (wardrobe_packs) */
void pe_packs_page_register(void);               /* F1 > Collection > Wardrobe > Packs */
int pe_pack_read(const char *ref, const char *name, unsigned char **data, unsigned *size, unsigned max);
int pe_pack_has(const char *ref, const char *name);

/* ---- skins (pe_skin_loader.c): costumes with a `bundle` folder ---- */
/* Modular on-demand skin builder hook: any costume source (PE1 disc NPCs, etc.) can register
 * a builder so costumes appear immediately with live previews and build on first buy/wear. */
typedef struct PeSkinAutoBuilder {
    int (*can_build)(const char *folder);
    int (*build)(const char *folder, char *why, size_t size);
    int (*preview)(const char *folder, PeModelSource *out);
} PeSkinAutoBuilder;

int pe_skin_register_builder(const PeSkinAutoBuilder *builder);
int pe_skin_available(const char *folder);       /* on disk OR buildable on demand */
int pe_skin_on_disk(const char *folder);         /* 1 only if model.bin is already on disk */
int pe_skin_ensure(const char *folder, char *why, size_t size); /* build on demand if missing */
int pe_skin_preview_source(const char *folder, PeModelSource *out); /* skin or live disc preview */
int pe_skin_rebuild_ready(const char *folder);
void pe_skin_invalidate_cache(const char *folder); /* NULL = all; clears cached state for rebuild */
int pe_skin_instant(void);                       /* skins swap in place (F1), else the room reloads */
int pe_skin_appearance_ready(const PeCostume *c);
void pe_skin_register(const char *mod_id);

#endif
