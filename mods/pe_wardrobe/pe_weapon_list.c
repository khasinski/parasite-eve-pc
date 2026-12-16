/* Weapons on view in the Wardrobe screen: the game's own (PeWardrobeWeapons, optional) and every
 * weapon of every registered source (pe_imp_weapon.h) the player has imported. Knows no game by name.
 * Nothing here equips, unlocks, buys or changes a weapon (choosing a look is pe_weapon_look.c), and
 * nothing here reads or writes game state, the inventory, saves or the game's VRAM. Imported models are read
 * through the import store into private copies, drawn by the model stage's own presenter slot. The
 * list is read when the screen opens, as long as it needs to be; models load when shown. Tested by
 * pe_mod_weapon_view_test.c. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp.h"
#include "pe_imp_fit.h"
#include "pe_imp_weapon.h"
#include "pe_mod_api.h"
#include "pe_model.h"
#include "pe_model_imp.h"
#include "pe_wardrobe.h"

#define PE_RING 6                       /* imported weapons kept converted (the model cache holds 4) */

typedef struct {
    char id[PE_IMP_ID_MAX], name[PE_IMP_NAME_MAX], group[PE_IMP_NAME_MAX], note[72];
    PeImpWeaponInfo info;
} PeWeapon;

static const PeWardrobeWeapons *s_host;
static PeWeapon *s_list;                /* the host's own first (id "") when it has one */
static int s_count, s_cap;
static char s_store[PE_IMP_PATH_MAX];
static PeModel s_own;
static int s_own_state;                 /* 0 not read yet, 1 read, -1 couldn't be */
static struct { char id[PE_IMP_ID_MAX]; PeModel m; unsigned used; } s_ring[PE_RING];
static unsigned s_tick;
static int s_listed_sources = -1;       /* what the list was made from (pe_ward_weapons_stale) */
static unsigned s_listed_changes;

static void pe_ring_free(int i) {
    if (!s_ring[i].used) return;
    pe_model_forget(&s_ring[i].m);
    pe_model_free(&s_ring[i].m);
    memset(&s_ring[i], 0, sizeof s_ring[i]);
}

void pe_ward_weapons_release(void) {
    for (int i = 0; i < PE_RING; i++) pe_ring_free(i);
    if (s_own_state == 1) { pe_model_forget(&s_own); pe_model_free(&s_own); }
    s_own_state = 0;
}

void pe_ward_weapons_host(const PeWardrobeWeapons *host) { s_host = host; }

static PeWeapon *pe_weapon_add(void) {
    if (s_count == s_cap) {
        const int cap = s_cap ? s_cap * 2 : 64;
        PeWeapon *l = realloc(s_list, (size_t)cap * sizeof *l);
        if (!l) return NULL;
        s_list = l, s_cap = cap;
    }
    memset(&s_list[s_count], 0, sizeof s_list[0]);
    return &s_list[s_count++];
}

void pe_ward_weapons_refresh(void) {
    PeWeapon *w;
    pe_ward_weapons_release();          /* indexes may move: no model may outlive its entry */
    s_count = 0;
    s_listed_sources = pe_imp_weapon_sources(), s_listed_changes = pe_imp_catalog_changes();
    if (s_host && (w = pe_weapon_add())) {
        snprintf(w->name, sizeof w->name, "%s", s_host->name);
        snprintf(w->group, sizeof w->group, "%s", s_host->group);
        snprintf(w->note, sizeof w->note, "%s", s_host->note);
    }
    if (pe_mod_path(s_store, sizeof s_store, "import/store")) return;
    for (int g = 0; g < pe_imp_weapon_sources(); g++) {
        const char *game = pe_imp_weapon_source(g)->game, *title = pe_imp_game_title(game);
        PeImpAsset *a = NULL;
        const int n = pe_imp_catalog_assets(s_store, game, &a);
        for (int i = 0; i < n; i++) {
            PeImpWeaponInfo info;
            if (strcmp(a[i].type, "Model") || pe_imp_weapon_info(a[i].id, &info)) continue;
            if (!(w = pe_weapon_add())) break;
            snprintf(w->id, sizeof w->id, "%s", a[i].id);
            snprintf(w->name, sizeof w->name, "%s", a[i].name);
            snprintf(w->group, sizeof w->group, "%s", title);
            snprintf(w->note, sizeof w->note, "Imported from %s", title);
            w->info = info;
        }
        free(a);
    }
}

int pe_ward_weapons_stale(void) {
    return s_listed_sources != pe_imp_weapon_sources() || s_listed_changes != pe_imp_catalog_changes();
}

int pe_ward_weapons_count(void) { return s_count; }
const char *pe_ward_weapon_name(int k) { return k >= 0 && k < s_count ? s_list[k].name : ""; }
const char *pe_ward_weapon_group(int k) { return k >= 0 && k < s_count ? s_list[k].group : ""; }
const char *pe_ward_weapon_note(int k) { return k >= 0 && k < s_count ? s_list[k].note : ""; }

const char *pe_ward_weapon_id(int k) { return k >= 0 && k < s_count ? s_list[k].id : ""; }
const PeImpWeaponInfo *pe_ward_weapon_info(int k) { return k >= 0 && k < s_count && s_list[k].id[0] ? &s_list[k].info : NULL; }

static PeModel *pe_load_own(void) {
    if (s_own_state) return s_own_state > 0 ? &s_own : NULL;
    s_own_state = -1;
    if (s_host && s_host->load && s_host->load(&s_own)) s_own_state = 1, s_own.held = 1;   /* shown laid level */
    return s_own_state > 0 ? &s_own : NULL;
}

/* The neutral frame points a weapon away from the viewer's front: a quarter turn about the upright
 * shows its side, top up. (A pair of gloves is shown from behind, as worn.) */
static void pe_turn_side_on(PeModel *m) {
    for (int i = 0; i < m->verts; i++) {
        const int x = m->vert[i][0], z = m->vert[i][2];
        m->vert[i][0] = (int16_t)z, m->vert[i][2] = (int16_t)(x > -32768 ? -x : 32767);
    }
}

static PeModel *pe_load_imported(const PeWeapon *w) {
    PeImpModel fitted;
    PeImpFitInfo info;
    char why[200] = "";
    int slot = 0;
    for (int i = 0; i < PE_RING; i++)
        if (s_ring[i].used && !strcmp(s_ring[i].id, w->id)) { s_ring[i].used = ++s_tick; return &s_ring[i].m; }
    for (int i = 1; i < PE_RING; i++) if (s_ring[i].used < s_ring[slot].used) slot = i;   /* least recent */
    pe_ring_free(slot);
    if (pe_imp_fit(s_store, w->id, PE_IMP_USE_PROP, &fitted, &info, why, sizeof why)) {
        pe_mod_log("weapons", "%s: %s", w->id, why);
        return NULL;
    }
    const int rc = pe_model_from_imp(&fitted, w->info.part, &s_ring[slot].m, why, sizeof why);
    pe_imp_model_free(&fitted);
    if (rc) { pe_mod_log("weapons", "%s: %s", w->id, why); return NULL; }
    snprintf(s_ring[slot].id, sizeof s_ring[slot].id, "%s", w->id);
    if (!(w->info.traits & PE_IMP_WEAPON_GRIPPED))
        s_ring[slot].m.held = 1;       /* as a hand holds it: shown laid level when it stands upright */
    else if (w->info.hands == 1 || !(w->info.traits & PE_IMP_WEAPON_WORN))
        pe_turn_side_on(&s_ring[slot].m);
    s_ring[slot].used = ++s_tick;
    return &s_ring[slot].m;
}

static PeModel *pe_load(void *user) {
    const int k = (int)(intptr_t)user;
    if (k < 0 || k >= s_count) return NULL;
    return s_list[k].id[0] ? pe_load_imported(&s_list[k]) : pe_load_own();
}

int pe_ward_weapon_source(int k, PeModelSource *src) {
    memset(src, 0, sizeof *src);
    if (k < 0 || k >= s_count) return 0;
    src->kind = PE_MODEL_CALLBACK, src->load = pe_load, src->user = (void *)(intptr_t)k;
    return 1;
}
