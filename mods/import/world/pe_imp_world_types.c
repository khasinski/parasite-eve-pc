/* The asset types that only playing an imported game uses (room logic, door scenes, item tables,
 * pictures, movies): their store loaders, registered with the store (pe_imp_add_type) the first
 * time any of them is asked for, and their catalog lookups. The store itself names none of them,
 * so a build without PE_IMPORT_WORLD leaves this file and the decoders it pulls in out. */
#include <stdio.h>

#include "pe_imp.h"
#include "pe_imp_internal.h"
#include "pe_imp_logic.h"
#include "pe_imp_pictures.h"
#include "pe_imp_world.h"

static int load_logic(const char *f, void **o, char *why, size_t n) { return pe_imp_logic_load(f, (PeImpRoomLogic **)o, why, n); }
static int load_door(const char *f, void **o, char *why, size_t n) { return pe_imp_door_load(f, (PeImpRoomLogic **)o, why, n); }
static int load_items(const char *f, void **o, char *why, size_t n) { return pe_imp_items_load(f, (PeImpRoomLogic **)o, why, n); }
static int load_pictures(const char *f, void **o, char *why, size_t n) { return pe_imp_pictures_load(f, (PeImpRoomLogic **)o, why, n); }
static int load_movie(const char *f, void **o, char *why, size_t n) { return pe_imp_movie_load(f, (PeImpMovie **)o, why, n); }
static void free_movie(void *m) { pe_imp_movie_free(m); }

/* One copy of a movie beats another when it has STR frame numbers, or sector timing the other
 * lacks; one with frame numbers ends the search. */
static int prefer_movie(const void *a, const void *b) {
    const PeImpMovie *best = a, *candidate = b;
    return candidate->frame_number || (candidate->frame_sector && !best->frame_sector);
}
static int movie_complete(const void *best) { return ((const PeImpMovie *)best)->frame_number != NULL; }

static const PeImpTypeOps k_types[] = {
    {PE_IMP_ROOMLOGIC, PE_IMP_ROOMLOGIC_VERSION, load_logic, NULL, NULL, NULL},
    {PE_IMP_DOORSCENE, PE_IMP_DOORSCENE_VERSION, load_door, NULL, NULL, NULL},
    {PE_IMP_ITEMTABLE, PE_IMP_ITEMTABLE_VERSION, load_items, NULL, NULL, NULL},
    {PE_IMP_PICTURES, PE_IMP_PICTURES_VERSION, load_pictures, NULL, NULL, NULL},
    {PE_IMP_MOVIE, PE_IMP_MOVIE_VERSION, load_movie, free_movie, prefer_movie, movie_complete},
};

int pe_imp_world_types_register(void) {
    int bad = 0;
    for (unsigned i = 0; i < sizeof k_types / sizeof k_types[0]; i++) bad |= pe_imp_add_type(&k_types[i]) != 0;
    return bad ? -1 : 0;
}

static int load(const char *root, const char *id, uint32_t type, void **obj, char *why, size_t n) {
    *obj = NULL;
    pe_imp_world_types_register();
    return pe_imp_catalog_load(root, id, type, obj, why, n);
}

int pe_imp_catalog_roomlogic(const char *root, const char *id, PeImpRoomLogic **out, char *why, size_t n) {
    return load(root, id, PE_IMP_ROOMLOGIC, (void **)out, why, n);
}
int pe_imp_catalog_doorscene(const char *root, const char *id, PeImpRoomLogic **out, char *why, size_t n) {
    return load(root, id, PE_IMP_DOORSCENE, (void **)out, why, n);
}
int pe_imp_catalog_itemtable(const char *root, const char *id, PeImpRoomLogic **out, char *why, size_t n) {
    return load(root, id, PE_IMP_ITEMTABLE, (void **)out, why, n);
}
int pe_imp_catalog_pictures(const char *root, const char *id, PeImpRoomLogic **out, char *why, size_t n) {
    return load(root, id, PE_IMP_PICTURES, (void **)out, why, n);
}
int pe_imp_catalog_movie(const char *root, const char *id, PeImpMovie **out, char *why, size_t n) {
    return load(root, id, PE_IMP_MOVIE, (void **)out, why, n);
}

#define MOVIE_SOURCES 16

int pe_imp_catalog_movie_open(const char *root, const char *asset_id,
                              uint32_t start_sector, uint32_t last_number,
                              unsigned xa_file, unsigned xa_channel,
                              PeImpMovieStream **out, char *why, size_t n) {
    *out = NULL;
    if (!root || !asset_id) {
        if (why && n) snprintf(why, n, "invalid catalog movie request");
        return -1;
    }
    static _Thread_local PeImpDiscSource src[MOVIE_SOURCES];
    int count = pe_imp_catalog_disc_sources(root, asset_id, PE_IMP_MOVIE, src, MOVIE_SOURCES, why, n);
    if (count < 0) return -1;

    int tried_disc_str = 0;
    for (int i = 0; i < count; i++) {
        PeImpDisc *d = pe_imp_disc_open(src[i].disc_file, NULL, 0);
        if (!d) continue;
        int file_idx = pe_imp_disc_find(d, src[i].path);
        PeImpDiscStrInfo info;
        if (file_idx < 0 || pe_imp_disc_str_info(d, file_idx, &info, NULL, 0)) {
            pe_imp_disc_close(d);
            continue;
        }
        tried_disc_str = 1;
        PeImpMovieStream *s = pe_imp_movie_stream_from_disc(d, &info, start_sector, last_number,
                                                            xa_file, xa_channel, why, n);
        if (s) {
            *out = s;
            return 0;
        }
        pe_imp_disc_close(d);
    }
    if (tried_disc_str) return -1;

    PeImpMovie *legacy = NULL;
    if (pe_imp_catalog_movie(root, asset_id, &legacy, why, n)) return -1;
    PeImpMovieStream *s = pe_imp_movie_stream_from_movie(legacy, start_sector, last_number,
                                                         xa_file, xa_channel, why, n);
    if (!s) {
        pe_imp_movie_free(legacy);
        return -1;
    }
    *out = s;
    return 0;
}
