#ifndef PE_WARDROBE_H
#define PE_WARDROBE_H

/* The Wardrobe's private interface, shared by its files:
 *
 * Game-agnostic core (mods/pe_wardrobe/ — zero pe1/ includes):
 *   pe_wardrobe_game.c         host & skin-backend adapter registry
 *   pe_wardrobe_mod.c          the mod, currency (junk/points service), messages
 *   pe_wardrobe_profile.c      the profile: owned costumes and worn (character, slot) entries
 *   pe_wardrobe.c              the costume registry (`costumes` and `wardrobe` services); F1 pages
 *   pe_packs.c                 character packs from <preferences>/packs/ (zip or folder)
 *   pe_skin_target.c           importer target hook
 *   pe_weapon_list.c           weapons on view: the game's own and every imported one
 *   pe_weapon_look.c           which imported weapon's look is worn, for guns and for melee
 *
 * Game adapter (mods/pe_wardrobe/adapters/<PE_WARDROBE_GAME>/):
 *   PE1: pe1_wardrobe_adapter.c, pe1_costumes.c, pe1_skin_loader.c, pe1_disc_builder.c,
 *        pe1_menu.c, pe1_weapons.c, pe1_weapon_fit.c (how she holds a look), pe1_weapon_pack.c
 *        (a look as one of her models), pe1_weapon_worn.c (putting it in her hand)
 *
 * Other mods add costumes through the services (host/pe_services.h), never through these files. */

#include <stddef.h>
#include <stdint.h>

#include "pe_services.h"

/* ---- modular on-demand skin builder hook ---- */
typedef struct PeSkinAutoBuilder {
    int (*can_build)(const char *folder);
    int (*build)(const char *folder, char *why, size_t size);
    int (*preview)(const char *folder, PeModelSource *out);
} PeSkinAutoBuilder;

typedef struct PeWardrobePackAccess {
    void *ctx;
    int (*exists)(void *ctx, const char *rel);
    int (*read)(void *ctx, const char *rel, unsigned char **data, unsigned *size, unsigned max);
} PeWardrobePackAccess;

/* ---- game adapters (pe_wardrobe_game.c + adapters/<game>/) ----
 * Split into three small, composable interfaces:
 *   PeWardrobeHost       — game identity, active character, currency, session state, native banks
 *   PeWardrobeBackend    — runtime skin loader, caching, previews, pack validation (optional)
 *   PeWardrobeSkinPacker — importer binary serializer (optional) */
typedef struct PeWardrobeHost {
    const char *game_id;                    /* "pe1", "pe2", "re2", ... */
    const char *default_character;          /* "aya", "leon", ... */
    const char *default_outfit_label;       /* "Aya's own clothes", "Default outfit" */
    const char *currency_service;           /* "junk", "bp", or NULL (all free) */
    const char *currency_name;              /* "Junk", "BP", "Points" */
    void (*init)(const char *mod_id);       /* register game hooks, built-in costumes, optional menu */
    const char *(*active_character)(void);  /* current playable character ("aya", "leon", "claire") */
    int  (*game_loaded)(void);              /* a save / gameplay session is active */
    int  (*in_battle)(void);                /* block costume swaps / resets mid-battle */
    int  (*free_field)(void);               /* safe to trigger deferred post-menu reload */
    int  (*valid_bank)(int bank);           /* native bank ID allowed for gameplay outfits */
    int  (*story_bank)(void);               /* current room's original outfit bank */
    int  (*loaded_bank)(void);              /* currently loaded outfit bank (-1 if unknown) */
    int  (*request_reload)(void);           /* ask the game to reload the current room/model */
    void (*notify_changed)(void);           /* optional: save-state / checkpoint epoch bump */
    int  (*legacy_import)(char *source_out, size_t cap); /* optional: one-time import (PE1 pe_collection.dat) */
    int  (*rebuild_one)(const char *bundle, char *why, size_t cap);   /* optional: debug rebuild */
    int  (*build_all)(int *built, int *skipped, int *failed);         /* optional: debug build all */
} PeWardrobeHost;

typedef struct PeWardrobeBackend {
    int  (*available)(const char *folder);
    int  (*on_disk)(const char *folder);
    int  (*ensure)(const char *folder, char *why, size_t size);
    int  (*preview_source)(const char *folder, PeModelSource *out);
    int  (*rebuild_ready)(const char *folder);
    void (*invalidate_cache)(const char *folder);
    int  (*instant)(void);
    int  (*appearance_ready)(const PeCostume *c);
    const void *(*weapon_move)(int kind, unsigned row); /* PeCostumesApi's; NULL: none */
    int  (*register_builder)(const PeSkinAutoBuilder *builder);
    int  (*validate_pack_char)(const PeWardrobePackAccess *acc, const char *folder, int is_source, char *why, size_t cap);
} PeWardrobeBackend;

typedef struct PeWardrobeSkinPacker {
    const char *target_game;
    int target_abi;
    int (*pack_and_write)(const void *build_ctx, const void *model, const void *rig,
                          const char *folder, char *log, size_t logn, char *why, size_t n);
    /* Optional: the same with PE_WARDROBE_PACK_* flags (NULL: this game's packer has none). */
    int (*pack_and_write_with)(const void *build_ctx, const void *model, const void *rig, unsigned flags,
                               const char *folder, char *log, size_t logn, char *why, size_t n);
} PeWardrobeSkinPacker;
enum {
    PE_WARDROBE_PACK_OWN_PROPORTIONS = 1u << 0,   /* the costume keeps its own arm and leg lengths */
    PE_WARDROBE_PACK_BIND_JOINTS = 1u << 1,       /* its mesh stretches across joints instead of opening */
    PE_WARDROBE_PACK_FIT_WIDTH = 1u << 2,         /* its body and limbs no wider than Aya's, with a little room */
};

void pe_wardrobe_game_register(const PeWardrobeHost *host, const PeWardrobeBackend *backend);
void pe_wardrobe_game_register_builtin(void);   /* provided by adapters/<PE_WARDROBE_GAME>/ */
void pe_wardrobe_packer_register(const PeWardrobeSkinPacker *packer);
const PeWardrobeHost *pe_wardrobe_host(void);
const PeWardrobeBackend *pe_wardrobe_backend(void);
const PeWardrobeSkinPacker *pe_wardrobe_packer(void);
int  pe_skin_target_register(void);             /* F1 > Import target (pe_skin_target.c) */
const char *pe_wardrobe_default_game(void);
void pe_wardrobe_set_default_game(const char *id);

/* ---- profile (pe_wardrobe_profile.c) ----
 * pe_wardrobe.ini beside the preferences, a line per record:
 *   format 1                              (first; a newer format is read but never rewritten)
 *   imported <source>                     (where its records first came from)
 *   costume <key>                         (owned)
 *   worn <key>                            (legacy PE1 shorthand for: worn <default_char> body <key>)
 *   worn <character> <slot> <key>         (multi-character / multi-slot worn entry)
 * Records of packs/characters/games that aren't loaded are kept as read. */
#define PE_WARD_KEY_MAX 64                    /* a key or look ID, with its end */
void pe_ward_profile_load(void);
void pe_ward_profile_transactions_init(void);
int  pe_ward_profile_save(void);              /* checked staged write; 0 keeps dirty state */
/* Acquisition staging is private, single-owner and process-local; not a two-file crash journal. */
int  pe_ward_profile_prepare_owned(const char *key);
int  pe_ward_profile_commit_owned(void);
void pe_ward_profile_cancel_owned(void);
void pe_ward_profile_tick(void);              /* saves if changed */
void pe_ward_profile_clear(void);
int  pe_ward_profile_owned(const char *key);
void pe_ward_profile_own(const char *key);
int  pe_ward_profile_forget(const char *key); /* 1 if it was owned */
const char *pe_ward_profile_worn_for(const char *character, const char *slot);
void pe_ward_profile_set_worn_for(const char *character, const char *slot, const char *key);
const char *pe_ward_profile_worn(void);       /* active character's "body" slot */
void pe_ward_profile_set_worn(const char *key);

/* ---- Currency and messages (pe_wardrobe_mod.c) ---- */
int pe_ward_junk_ready(char *why, unsigned size);   /* 0 with a reason when currency can't be spent */
unsigned pe_ward_junk(void);
int pe_ward_spend(unsigned n);
int pe_ward_refund(unsigned n);
void pe_ward_say(const char *text);         /* a toast, also kept for the pages' Result rows */
const char *pe_ward_last_said(void);

/* ---- the registry (pe_wardrobe.c) ---- */
extern const PeCostumesApi g_pe_costumes_api;
void pe_wardrobe_register(const char *mod_id);
void pe_wardrobe_reset(void);
const PeCostume *pe_wardrobe_resolve_bank(int room_bank);
int  pe_wardrobe_checkpoint_export(uint32_t *epoch, int *costumes, int *ev, int *room_bank, int *blocked);
void pe_wardrobe_checkpoint_import(uint32_t epoch, int costumes, int ev, int room_bank);

/* For native in-game Wardrobe menus (optional, e.g. adapters/pe1/pe1_menu.c): */
int pe_wardrobe_story_bank(void);
int pe_wardrobe_owned_count(void);
const PeCostume *pe_wardrobe_owned(int k);
const PeCostume *pe_wardrobe_worn(void);
const PeCostume *pe_wardrobe_browsed(void);
void pe_wardrobe_wear_later(const PeCostume *c);

/* ---- weapons on view (pe_weapon_list.c) ----
 * The host may add the weapon its own character holds; every registered source's imported weapons
 * (pe_imp_weapon.h) follow it. */
typedef struct PeWardrobeWeapons {
    const char *name, *group, *note;        /* "Aya's gun", "Parasite Eve", "Every gun Aya holds" */
    int (*load)(struct PeModel *out);            /* 1 with the model (freed by the list), 0 if it can't be read */
} PeWardrobeWeapons;
void pe_ward_weapons_host(const PeWardrobeWeapons *host);   /* kept, not copied; NULL: none */
void pe_ward_weapons_refresh(void);
int  pe_ward_weapons_stale(void);     /* a game registered its weapons, or a scan ran, since the last refresh */
void pe_ward_weapons_release(void);
int  pe_ward_weapons_count(void);
const char *pe_ward_weapon_name(int k);
const char *pe_ward_weapon_group(int k);
const char *pe_ward_weapon_note(int k);
int  pe_ward_weapon_source(int k, PeModelSource *src);
const char *pe_ward_weapon_id(int k);                  /* what to choose as a look; "": the game's own */
const struct PeImpWeaponInfo *pe_ward_weapon_info(int k);   /* NULL: the game's own */

/* ---- the weapon look worn (pe_weapon_look.c) ----
 * `use`: PE_IMP_WEAPON_GUN or PE_IMP_WEAPON_MELEE (pe_imp_weapon.h), one look for each, kept in the
 * profile per character. */
const char *pe_ward_weapon_look(uint32_t use);              /* its catalog ID, or NULL: the game's own */
int  pe_ward_weapon_look_set(uint32_t use, const char *id); /* "" or NULL: the game's own. 0, or -1 */
/* What is being played holds one of its weapons in her hand in place of the choice (weapon_look
 * service, weapon_look_api.h): NULL or "" lets go. 0, or -1 for an ID that names no imported weapon. */
int  pe_ward_weapon_look_hold(const char *id);
const char *pe_ward_weapon_held(void);                       /* held, whatever its use, or NULL */
void pe_ward_weapon_look_hide(int on);                       /* 1: no weapon in her hand in the field */
int  pe_ward_weapon_hidden(void);

/* ---- character packs (pe_packs.c) ----
 * A pack costume's bundle is "@<pack id>/<folder>"; the skin backend reads its files through here. */
void pe_packs_scan(void);                        /* at start-up */
void pe_packs_register(void);                    /* their costumes into the registry */
int  pe_packs_add_new(char *names, unsigned size); /* while running: only new packs / characters */
void pe_packs_page_register(void);               /* F1 > Collection > Wardrobe > Packs */
int  pe_pack_read(const char *ref, const char *name, unsigned char **data, unsigned *size, unsigned max);
int  pe_pack_has(const char *ref, const char *name);

/* ---- skin backend convenience wrappers (pe_wardrobe_game.c) ---- */
int  pe_skin_register_builder(const PeSkinAutoBuilder *builder);
int  pe_skin_available(const char *folder);
int  pe_skin_on_disk(const char *folder);
int  pe_skin_ensure(const char *folder, char *why, size_t size);
int  pe_skin_preview_source(const char *folder, PeModelSource *out);
int  pe_skin_rebuild_ready(const char *folder);
void pe_skin_invalidate_cache(const char *folder);
int  pe_skin_instant(void);
int  pe_skin_appearance_ready(const PeCostume *c);

#endif
