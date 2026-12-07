/* F1 > Import: models from the player's other PlayStation games, into Parasite Eve, by themselves.
 *
 * The player only provides the discs: disc images (.cue with its .bin, or .iso) in
 * <preferences>/import/discs/, loose or one folder deep. When the player first opens Import, a worker thread runs
 * the automatic import (pe_import_job.c): new or changed disc images are read into the store, and
 * everything the source games mark automatic (RE2: Claire, Leon) is built into packs in
 * <preferences>/packs/. On the main thread the host then adds the new costumes at once
 * (ImportHost.packs_built; PE1: the Wardrobe), no restart. The page shows what's ready and which discs are missing,
 * and still builds any other catalogued model by hand.
 *
 * Other games' files are read only by the importer, never by gameplay. PC and PS5 (stdio, SDL). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>

#include "pe_imp.h"
#include "pe_imp_mdec.h"
#include "pe_imp_room.h"
#include "pe_import.h"
#include "pe_mod_api.h"
#include "pe_mod_menu.h"
#include "pe_shared_services.h"

#define MOD_ID "pe_import"
#define PAGE "Import"
#define MAX_ITEMS 256

static PeImportJob s_job;
static SDL_Thread *s_thread;
static SDL_AtomicInt s_state;                 /* 0 idle, 1 working, 2 done (to be published) */
static int s_started;
static int s_prepare_enemies, s_re2_only;
static char s_auto[400] = "Waiting for the first scan";
static char s_scan[240] = "-";
static char s_build[240] = "-";
static char s_enemy_build_summary[128] = "-";

/* ---- folders the player added (import/folders.txt: one per line, # for comments) ----
 * So disc images can stay where they are (a folder of games, one per subfolder). PC adds them with
 * the system's folder picker; on PS5 the file is edited by hand. */
static char s_folders_file[1100];
static SDL_AtomicInt s_picked;                /* 1: s_pick_path holds a folder from the picker */
static char s_pick_path[1100];
static int start_job(void);
static int start_import(const char *game, int prepare, int enemies_only);
static void poll(void);

static void folders_load(void) {
    FILE *f = fopen(s_folders_file, "rb");
    char line[1200];
    s_job.nextra = 0;
    if (!f) return;
    while (fgets(line, sizeof line, f) && s_job.nextra < PE_IMPORT_FOLDERS) {
        size_t l = strlen(line);
        while (l && (line[l - 1] == '\n' || line[l - 1] == '\r' || line[l - 1] == ' ')) line[--l] = 0;
        if (!l || line[0] == '#' || l >= sizeof s_job.extra[0]) continue;
        snprintf(s_job.extra[s_job.nextra++], sizeof s_job.extra[0], "%s", line);
    }
    fclose(f);
}

static int folders_save(void) {
    FILE *f = fopen(s_folders_file, "wb");
    if (!f) return -1;
    fputs("# More folders F1 > Import reads disc images from (one per line; loose or one folder deep)\n", f);
    for (int i = 0; i < s_job.nextra; i++) fprintf(f, "%s\n", s_job.extra[i]);
    return fclose(f) ? -1 : 0;
}

/* The picker answers on its own time and maybe its own thread: keep the folder for the frame tick. */
static void SDLCALL on_picked(void *user, const char *const *list, int filter) {
    (void)user, (void)filter;
    if (!list || !list[0] || SDL_GetAtomicInt(&s_picked)) return;
    snprintf(s_pick_path, sizeof s_pick_path, "%s", list[0]);
    SDL_SetAtomicInt(&s_picked, 1);
}

static void add_folder(void) {
    if (s_job.nextra >= PE_IMPORT_FOLDERS) { pe_toast("Import: 8 folders at most; forget some first"); return; }
    SDL_ShowOpenFolderDialog(on_picked, NULL, NULL, NULL, false);
}

/* On the main thread, when no import is running: add it, save, read it. */
static void apply_picked(void) {
    if (!SDL_GetAtomicInt(&s_picked) || SDL_GetAtomicInt(&s_state) != 0) return;
    int have = 0;
    for (int i = 0; i < s_job.nextra; i++) have |= !strcmp(s_job.extra[i], s_pick_path);
    if (!have && s_job.nextra < PE_IMPORT_FOLDERS) snprintf(s_job.extra[s_job.nextra++], sizeof s_job.extra[0], "%s", s_pick_path);
    SDL_SetAtomicInt(&s_picked, 0);
    if (folders_save()) pe_toast("Import: couldn't save the folder list");
    start_job();
    pe_toast("Import: reading the folder's disc images...");
}

static void forget_folders(void) {
    if (SDL_GetAtomicInt(&s_state) != 0) { pe_toast("Import: still working, try again in a moment"); return; }
    if (!s_job.nextra) { pe_toast("Import: no added folders"); return; }
    if (pe_menu_confirm("Forget the added folders?", "Disc images stay where they are; costumes already built stay.") != 1) return;
    s_job.nextra = 0;
    folders_save();
    pe_toast("Import: added folders forgotten");
}

static void text_folders(char *out, unsigned size) {
    if (!s_job.nextra) { snprintf(out, size, "none"); return; }
    out[0] = 0;
    for (int i = 0; i < s_job.nextra; i++) {
        size_t u = strlen(out);
        snprintf(out + u, size - u, "%s%s", i ? "; " : "", s_job.extra[i]);
    }
}

/* ---- the list of what can be built by hand ---- */
typedef struct { PeImpAsset a; char label[96]; int target; } Item;
static Item s_items[MAX_ITEMS];
static int s_nitems, s_pick, s_listed;
enum { SOUND_PAGE_SIZE = 64, SOUND_GAMES_MAX = 32 };
static PeAssetInfo s_sounds[SOUND_PAGE_SIZE + 1];
static char s_sound_games[SOUND_GAMES_MAX][16];
static int s_nsounds, s_sound_pick, s_sound_game_count, s_sound_game;
static int s_sound_loaded_game = -1, s_sound_more;
static unsigned s_sound_loaded_offset;
static unsigned s_sound_offset;
static PeAssetHandle s_preview;
static const PeAssetsApi *s_preview_assets;
static char s_sound_status[80] = "Select a sound to preview.";

static const PeAssetsApi *assets_api(void) {
    const PeAssetsApi *api = pe_service_get("assets", 1);
    return api && api->struct_size >= sizeof *api ? api : NULL;
}

static void release_preview(void) {
    if (s_preview) s_preview_assets->release(s_preview);
    s_preview = 0;
    s_preview_assets = NULL;
}

static void sound_rows(void) {
    if (SDL_GetAtomicInt(&s_state) != 0) return;
    if (s_sound_loaded_game != s_sound_game) {
        release_preview();
        s_sound_offset = 0;
    }
    if (s_sound_loaded_game == s_sound_game && s_sound_offset == s_sound_loaded_offset) return;
    const PeAssetsApi *assets = assets_api();
    int got = assets && s_sound_game >= 0 && s_sound_game < s_sound_game_count
        ? assets->list_sounds(s_sound_games[s_sound_game], s_sound_offset,
                             s_sounds, SOUND_PAGE_SIZE + 1)
        : 0;
    s_sound_more = got > SOUND_PAGE_SIZE;
    s_nsounds = s_sound_more ? SOUND_PAGE_SIZE : got > 0 ? got : 0;
    s_sound_pick = 0;
    s_sound_loaded_game = s_sound_game;
    s_sound_loaded_offset = s_sound_offset;
}

static unsigned sound_count(void) {
    poll();
    sound_rows();
    return s_nsounds ? (unsigned)s_nsounds : 1;
}

static unsigned sound_game_count(void) {
    poll();
    return s_sound_game_count ? (unsigned)s_sound_game_count : 1;
}

static const char *sound_game_name(unsigned i) {
    return i < (unsigned)s_sound_game_count ? pe_imp_game_title(s_sound_games[i]) : "No sound sources";
}

static void sound_next(void) {
    sound_rows();
    if (!s_sound_more || SDL_GetAtomicInt(&s_state) != 0) return;
    release_preview();
    s_sound_offset += SOUND_PAGE_SIZE;
    sound_rows();
}

static void sound_previous(void) {
    sound_rows();
    if (!s_sound_offset || SDL_GetAtomicInt(&s_state) != 0) return;
    release_preview();
    s_sound_offset -= SOUND_PAGE_SIZE;
    sound_rows();
}

static void sound_page(char *out, unsigned size) {
    sound_rows();
    snprintf(out, size, "%u%s", 1 + s_sound_offset / SOUND_PAGE_SIZE, s_sound_more ? " (more available)" : "");
}

static const char *sound_name(unsigned i) {
    return i < (unsigned)s_nsounds ? s_sounds[i].name : "No imported sounds";
}

static void preview_sound(void) {
    sound_rows();
    release_preview();
    if (s_sound_pick < 0 || s_sound_pick >= s_nsounds || SDL_GetAtomicInt(&s_state) != 0) {
        snprintf(s_sound_status, sizeof s_sound_status, "Scan a supported disc first.");
        return;
    }
    s_preview_assets = assets_api();
    s_preview = s_preview_assets ? s_preview_assets->acquire_sound(s_sounds[s_sound_pick].id) : 0;
    snprintf(s_sound_status, sizeof s_sound_status, "%s", s_preview ? "Loading sound..." : "Sound unavailable.");
}

static void sound_status(char *out, unsigned size) {
    poll();
    sound_rows();
    if (s_preview) {
        const PeAudioApi *audio = pe_service_get("audio", 1);
        int rc = audio && audio->struct_size >= sizeof *audio ? audio->preview_clip(s_preview) : -1;
        if (rc) {
            snprintf(s_sound_status, sizeof s_sound_status, "%s", rc > 0 ? "Preview queued." : "Sound unavailable.");
            release_preview();
        }
    }
    snprintf(out, size, "%s", s_sound_status);
}

/* Song browsing uses the same paged catalog service as other mods. */
static PeAssetInfo s_songs[SOUND_PAGE_SIZE + 1];
static char s_music_games[SOUND_GAMES_MAX][16];
static int s_music_games_count, s_music_game, s_music_loaded_game = -1;
static int s_songs_count, s_song_pick, s_music_more;
static unsigned s_music_offset, s_music_loaded_offset;

static void music_rows(void) {
    if (SDL_GetAtomicInt(&s_state) != 0) return;
    if (s_music_loaded_game != s_music_game) s_music_offset = 0;
    if (s_music_loaded_game == s_music_game && s_music_loaded_offset == s_music_offset) return;
    const PeAssetsApi *assets = assets_api();
    int got = assets && s_music_game >= 0 && s_music_game < s_music_games_count
        ? assets->list_songs(s_music_games[s_music_game], s_music_offset, s_songs, SOUND_PAGE_SIZE + 1)
        : 0;
    s_music_more = got > SOUND_PAGE_SIZE;
    s_songs_count = s_music_more ? SOUND_PAGE_SIZE : got > 0 ? got : 0;
    s_song_pick = 0;
    s_music_loaded_game = s_music_game;
    s_music_loaded_offset = s_music_offset;
}

static unsigned music_game_count(void) {
    poll();
    return s_music_games_count ? (unsigned)s_music_games_count : 1;
}

static const char *music_game_name(unsigned i) {
    return i < (unsigned)s_music_games_count ? pe_imp_game_title(s_music_games[i]) : "No music sources";
}

static unsigned song_count(void) {
    poll();
    music_rows();
    return s_songs_count ? (unsigned)s_songs_count : 1;
}

static const char *song_name(unsigned i) {
    return i < (unsigned)s_songs_count ? s_songs[i].name : "No imported tracks";
}

static void music_previous(void) {
    music_rows();
    if (!s_music_offset || SDL_GetAtomicInt(&s_state) != 0) return;
    s_music_offset -= SOUND_PAGE_SIZE;
    music_rows();
}

static void music_next(void) {
    music_rows();
    if (!s_music_more || SDL_GetAtomicInt(&s_state) != 0) return;
    s_music_offset += SOUND_PAGE_SIZE;
    music_rows();
}

/* playing a track: load it on the asset service's worker, then start it from the status row */
static PeAssetHandle s_song;
static char s_song_name[48], s_music_status[96] = "Choose a track and play it.";

static const PeAudioApi *audio_api(void) {
    const PeAudioApi *a = pe_service_get("audio", 1);
    return a && a->struct_size >= sizeof *a ? a : NULL;
}

static void release_song(void) {
    const PeAssetsApi *assets = assets_api();
    if (s_song && assets) assets->release(s_song);
    s_song = 0;
}

static void play_track(void) {
    music_rows();
    release_song();
    const PeAssetsApi *assets = assets_api();
    if (s_song_pick < 0 || s_song_pick >= s_songs_count || !assets || !audio_api()) {
        snprintf(s_music_status, sizeof s_music_status, "Scan a disc with music first.");
        return;
    }
    s_song = assets->acquire_song(s_songs[s_song_pick].id);
    snprintf(s_song_name, sizeof s_song_name, "%s", s_songs[s_song_pick].name);
    snprintf(s_music_status, sizeof s_music_status, s_song ? "Loading %s..." : "%s is unavailable.", s_song_name);
}

static void stop_track(void) {
    release_song();
    const PeAudioApi *audio = audio_api();
    if (audio) audio->stop_song();
    snprintf(s_music_status, sizeof s_music_status, "Stopped.");
}

static void music_status(char *out, unsigned size) {
    const PeAudioApi *audio = audio_api();
    if (s_song && audio) {
        int rc = audio->play_song(s_song);
        if (rc) {
            snprintf(s_music_status, sizeof s_music_status, rc > 0 ? "Playing %s (loops until stopped)" : "%s couldn't be played.",
                     s_song_name);
            release_song();
        }
    } else if (audio && !audio->song_playing() && !strncmp(s_music_status, "Playing", 7)) {
        snprintf(s_music_status, sizeof s_music_status, "%s ended.", s_song_name);
    }
    snprintf(out, size, "%s", s_music_status);
}

static void music_source(char *out, unsigned size) {
    music_rows();
    if (s_song_pick < 0 || s_song_pick >= s_songs_count) {
        snprintf(out, size, "%s", "Scan a supported disc to find tracks.");
        return;
    }
    snprintf(out, size, "%s (source sequence)", s_songs[s_song_pick].id);
}

/* ---- Rooms: room backgrounds (ImageSets), exported as pictures to look at ---- */
enum { ROOMS_MAX = 256, ROOM_GAMES_MAX = 16 };
static char s_room_games[ROOM_GAMES_MAX][16];
static int s_room_games_count, s_room_game, s_room_pick, s_rooms_loaded_game = -1, s_nrooms;
static PeImpAsset s_rooms[ROOMS_MAX];
static char s_rooms_dir[1100], s_room_status[300] = "Choose a room and export its pictures.";
static void listed(void);

static void room_rows(void) {
    if (s_rooms_loaded_game == s_room_game) return;
    s_nrooms = 0;
    if (s_room_game < s_room_games_count && SDL_GetAtomicInt(&s_state) == 0) {
        PeImpAsset *a;
        int n = pe_imp_catalog_assets(s_job.store, s_room_games[s_room_game], &a);
        for (int i = 0; i < n && s_nrooms < ROOMS_MAX; i++)
            if (!strcmp(a[i].type, "ImageSet")) s_rooms[s_nrooms++] = a[i];
        free(a);
    }
    s_rooms_loaded_game = s_room_game;
    if (s_room_pick >= s_nrooms) s_room_pick = 0;
}

static unsigned room_game_count(void) {
    listed();
    return s_room_games_count ? (unsigned)s_room_games_count : 1;
}
static const char *room_game_name(unsigned i) {
    return i < (unsigned)s_room_games_count ? pe_imp_game_title(s_room_games[i]) : "No rooms scanned";
}
static unsigned room_count(void) {
    listed();
    room_rows();
    return s_nrooms ? (unsigned)s_nrooms : 1;
}
static const char *room_name(unsigned i) { return i < (unsigned)s_nrooms ? s_rooms[i].name : "-"; }

typedef struct { int pictures, cameras, masks, errors; } RoomExport;

static int save_room_bmp(const char *path, const PeImpImageSet *set, uint8_t *pixels,
                         SDL_PixelFormat format, int bytes_per_pixel) {
    SDL_Surface *surface = SDL_CreateSurfaceFrom((int)set->width, (int)set->height, format,
                                                 pixels, (int)set->width * bytes_per_pixel);
    if (!surface) return 0;
    int ok = SDL_SaveBMP(surface, path);
    SDL_DestroySurface(surface);
    return ok;
}

static void write_room_view(FILE *file, uint32_t frame, const PeImpRoomView *view, int foreground) {
    fprintf(file, "    {\"frame\": %u, \"slot\": %u", frame, view->slot);
    if (view->game) {
        fprintf(file, ", \"eye\": [%d, %d, %d], \"target\": [%d, %d, %d], \"projection_raw\": %u",
                view->eye[0], view->eye[1], view->eye[2], view->target[0], view->target[1], view->target[2],
                view->projection);
    }
    fprintf(file, ", \"foreground_exported\": %s, \"masks\": [", foreground ? "true" : "false");
    for (uint32_t i = 0; i < view->mask_count; i++) {
        const PeImpRoomMask *m = &view->masks[i];
        fprintf(file, "%s\n      {\"atlas\": [%u, %u], \"screen\": [%d, %d], "
                      "\"size\": [%u, %u], \"depth_raw\": %u}",
                i ? "," : "", (unsigned)m->u, (unsigned)m->v, m->x, m->y,
                (unsigned)m->width, (unsigned)m->height, (unsigned)m->depth);
    }
    fprintf(file, "%s]}", view->mask_count ? "\n    " : "");
}

static RoomExport export_room(const PeImpAsset *a, char *why, size_t n) {
    PeImpImageSet *set;
    if (pe_imp_catalog_imageset(s_job.store, a->id, &set, why, n)) return (RoomExport){.errors = 1};
    const char *colon = strchr(a->id, ':'), *slash = strrchr(a->id, '/');
    const char *room = slash ? slash + 1 : a->id;
    char game[16] = "", folder[1200], path[1300];
    snprintf(game, sizeof game, "%.*s", colon ? (int)(colon - a->id) : 0, a->id);
    snprintf(folder, sizeof folder, "%s/%s", s_rooms_dir, game);
    size_t pixels = (size_t)set->width * set->height;
    PeImpRoomView *view = malloc(sizeof *view);
    uint8_t *rgb = malloc(pixels * 3), *rgba = malloc(pixels * 4);
    RoomExport result = {0};
    if (!view || !rgb || !rgba || pe_imp_mkdirs(folder)) {
        snprintf(why, n, "Couldn't prepare the room export.");
        result.errors++;
    } else {
        snprintf(path, sizeof path, "%s/%s_cameras.json", folder, room);
        FILE *json = fopen(path, "wb");
        if (json) fprintf(json, "{\n  \"game\": \"%s\", \"room\": \"%s\", \"views\": [\n", game, room);
        else result.errors++;
        for (uint32_t v = 0; v < set->count; v++) {
            uint32_t size;
            const uint8_t *f = pe_imp_imageset_frame(set, v, &size);
            snprintf(path, sizeof path, "%s/%s_%u.bmp", folder, room, v);
            if (!pe_imp_mdec_decode(f, size, set->width, set->height, rgb, why, n) &&
                save_room_bmp(path, set, rgb, SDL_PIXELFORMAT_RGB24, 3)) result.pictures++;
            else result.errors++;

            int rc = pe_imp_room_view(set, v, view), foreground = 0;
            if (rc < 0) {
                result.errors++;
                *view = (PeImpRoomView){.slot = v};
            } else {
                result.cameras += view->game != 0;
                rc = pe_imp_room_foreground(set, v, view, rgba);
                if (rc == 0) {
                    snprintf(path, sizeof path, "%s/%s_%u_mask.bmp", folder, room, v);
                    foreground = save_room_bmp(path, set, rgba, SDL_PIXELFORMAT_RGBA32, 4);
                    result.masks += foreground;
                    result.errors += !foreground;
                } else if (rc < 0) result.errors++;
            }
            if (json) {
                if (v) fputs(",\n", json);
                write_room_view(json, v, view, foreground);
            }
        }
        if (json) {
            fputs("\n  ]\n}\n", json);
            if (ferror(json)) result.errors++;
            if (fclose(json)) result.errors++;
        }
    }
    free(view);
    free(rgba);
    free(rgb);
    free(set);
    return result;
}

static int rooms_ready(void) {
    room_rows();
    if (s_nrooms && SDL_GetAtomicInt(&s_state) == 0) return 1;
    snprintf(s_room_status, sizeof s_room_status, "%s",
             s_nrooms ? "A scan is running; try again when it's done." : "Scan a disc with rooms first.");
    return 0;
}

static void export_selected_room(void) {
    if (!rooms_ready()) return;
    char why[200] = "";
    const PeImpAsset *a = &s_rooms[s_room_pick < s_nrooms ? s_room_pick : 0];
    RoomExport counts = export_room(a, why, sizeof why);
    if (!counts.pictures && why[0]) snprintf(s_room_status, sizeof s_room_status, "%s. %s", a->name, why);
    else snprintf(s_room_status, sizeof s_room_status, "%s. %d pictures, %d cameras, %d masks, %d errors",
                  a->name, counts.pictures, counts.cameras, counts.masks, counts.errors);
}

static void export_game_rooms(void) {
    if (!rooms_ready()) return;
    char why[200];
    RoomExport total = {0};
    for (int i = 0; i < s_nrooms; i++) {
        RoomExport counts = export_room(&s_rooms[i], why, sizeof why);
        total.pictures += counts.pictures;
        total.cameras += counts.cameras;
        total.masks += counts.masks;
        total.errors += counts.errors;
    }
    snprintf(s_room_status, sizeof s_room_status, "%s. %d pictures, %d cameras, %d masks, %d errors",
             room_game_name((unsigned)s_room_game), total.pictures, total.cameras, total.masks, total.errors);
}

static void room_from(char *out, unsigned size) {
    room_rows();
    if (!s_nrooms) { snprintf(out, size, "-"); return; }
    const PeImpAsset *a = &s_rooms[s_room_pick < s_nrooms ? s_room_pick : 0];
    snprintf(out, size, "%s, %s %s", a->id, a->platform, a->path);
}
static void room_status(char *out, unsigned size) { snprintf(out, size, "%s", s_room_status); }

static void refresh(void) {
    char games[32][16];
    int ng = 0;
    s_nitems = 0;
    s_nsounds = 0;
    s_sound_game_count = 0;
    s_sound_loaded_game = -1;
    s_music_loaded_game = -1;
    s_music_games_count = s_songs_count = 0;
    s_room_games_count = 0;
    s_rooms_loaded_game = -1;
    const PeAssetsApi *assets = assets_api();
    for (int r = 0; r < pe_imp_readers() && ng < 32; r++) {
        int seen = 0;
        for (int g = 0; g < ng; g++) seen |= !strcmp(games[g], pe_imp_reader(r)->game);
        if (!seen) snprintf(games[ng++], 16, "%s", pe_imp_reader(r)->game);
    }
    for (int g = 0; g < ng; g++) {
        PeImpAsset *a;
        int n = pe_imp_catalog_assets(s_job.store, games[g], &a);
        int has_sounds = 0, has_songs = 0, has_rooms = 0;
        for (int i = 0; i < n; i++) {
            has_rooms |= !strcmp(a[i].type, "ImageSet");
            has_sounds |= !strcmp(a[i].type, "Sound");
            has_songs |= !strcmp(a[i].type, "Song");
            if (s_nitems == MAX_ITEMS || strcmp(a[i].type, "Model")) continue;
            for (int t = 0; t < pe_imp_targets(); t++) {
                const PeImpTarget *tg = pe_imp_target(t);
                if (!(tg->consumes & PE_IMP_MODEL) || (tg->needs_rig && !pe_imp_rig_for(a[i].id)) ||
                    (tg->accepts && !tg->accepts(a[i].id))) continue;
                Item *it = &s_items[s_nitems++];
                it->a = a[i], it->target = t;
                snprintf(it->label, sizeof it->label, "%s (%s)", a[i].name, pe_imp_game_title(games[g]));
                break;
            }
        }
        free(a);
        if (assets && has_sounds)
            snprintf(s_sound_games[s_sound_game_count++], sizeof s_sound_games[0], "%s", games[g]);
        if (assets && has_songs)
            snprintf(s_music_games[s_music_games_count++], sizeof s_music_games[0], "%s", games[g]);
        if (has_rooms && s_room_games_count < ROOM_GAMES_MAX)
            snprintf(s_room_games[s_room_games_count++], sizeof s_room_games[0], "%s", games[g]);
    }
    if (s_room_game >= s_room_games_count) s_room_game = 0;
    if (s_sound_game >= s_sound_game_count) s_sound_game = 0;
    if (s_music_game >= s_music_games_count) s_music_game = 0;
    if (s_pick >= s_nitems) s_pick = 0;
    s_listed = 1;
}

static void listed(void) { if (!s_listed && SDL_GetAtomicInt(&s_state) == 0) refresh(); }
static unsigned item_count(void) { listed(); return s_nitems ? (unsigned)s_nitems : 1u; }
static const char *item_name(unsigned i) {
    listed();
    return s_nitems ? s_items[i < (unsigned)s_nitems ? i : 0].label : "nothing yet: add disc images";
}

/* ---- progress: the worker writes it, the page and the frame tick read it (under s_lock) ---- */
static SDL_Mutex *s_lock;
static struct { char job[200]; int jd, jt; char step[64]; int sd, st, builds; } s_prog;
static int s_builds_said;                       /* main thread: build messages already shown */

static void on_job(void *user, const char *what, int done, int total) {
    (void)user;
    if (s_lock) SDL_LockMutex(s_lock);
    snprintf(s_prog.job, sizeof s_prog.job, "%s", what);
    s_prog.jd = done, s_prog.jt = total, s_prog.step[0] = 0, s_prog.sd = s_prog.st = 0;
    if (!strncmp(what, "building ", 9)) s_prog.builds++;
    if (s_lock) SDL_UnlockMutex(s_lock);
}

static void on_step(void *user, const char *what, int done, int total) {
    (void)user;
    if (s_lock) SDL_LockMutex(s_lock);
    snprintf(s_prog.step, sizeof s_prog.step, "%s", what);
    s_prog.sd = done, s_prog.st = total;
    if (s_lock) SDL_UnlockMutex(s_lock);
}

static const PeImpProgress k_job_progress = {on_job, NULL}, k_step_progress = {on_step, NULL};

/* "[########------------] 40%  building Leon (Resident Evil 2), 2 of 2: room animations 340 of 900" */
static void progress_text(char *out, unsigned size) {
    if (s_lock) SDL_LockMutex(s_lock);
    double f = 0;
    if (s_prog.jt > 0) f = ((s_prog.jd > 0 ? s_prog.jd - 1 : 0) + (s_prog.st > 0 ? (double)s_prog.sd / s_prog.st : 0)) / s_prog.jt;
    f = f < 0 ? 0 : f > 1 ? 1 : f;
    char bar[24];
    int fill = (int)(f * 20 + 0.5);
    for (int i = 0; i < 20; i++) bar[i] = i < fill ? '#' : '-';
    bar[20] = 0;
    /* a spinner from the clock: it turns even while one step takes a while (the panel repaints
     * when this text changes) */
    static const char spin[4] = {'|', '/', '-', '\\'};
    const char c = spin[(SDL_GetTicks() / 150) % 4];
    if (!s_prog.job[0]) snprintf(out, size, "%c [%s] starting", c, bar);
    else if (s_prog.step[0])
        snprintf(out, size, "%c [%s] %d%%  %s, %d of %d: %s %d of %d", c, bar, (int)(f * 100), s_prog.job, s_prog.jd,
                 s_prog.jt, s_prog.step, s_prog.sd, s_prog.st);
    else snprintf(out, size, "%c [%s] %d%%  %s, %d of %d", c, bar, (int)(f * 100), s_prog.job, s_prog.jd, s_prog.jt);
    if (s_lock) SDL_UnlockMutex(s_lock);
}

/* On the main thread: a message as each costume starts building, so it shows outside F1 too. */
static void say_builds(void) {
    char msg[240] = "";
    if (s_lock) SDL_LockMutex(s_lock);
    if (s_prog.builds != s_builds_said) {
        s_builds_said = s_prog.builds;
        snprintf(msg, sizeof msg, "Import: %s (%d of %d)...", s_prog.job, s_prog.jd, s_prog.jt);
    }
    if (s_lock) SDL_UnlockMutex(s_lock);
    if (msg[0]) pe_toast(msg);
}

/* ---- the automatic import, on a worker thread ---- */
static int worker(void *user) {
    (void)user;
    pe_import_job_run(&s_job);
    pe_imp_catalog_release();
    SDL_SetAtomicInt(&s_state, 2);
    return 0;
}

static int start_job(void) {
    return start_import(s_re2_only ? "re2" : NULL, s_prepare_enemies, 0);
}

static int start_import(const char *game, int prepare, int enemies_only) {
    if (SDL_GetAtomicInt(&s_state) != 0) return 0;
    s_started = 1;
    SDL_SetAtomicInt(&s_state, 1);
    if (!enemies_only) snprintf(s_auto, sizeof s_auto, "working: reading your disc images and building...");
    if (!s_lock) s_lock = SDL_CreateMutex();
    if (s_lock) SDL_LockMutex(s_lock);
    memset(&s_prog, 0, sizeof s_prog);
    s_builds_said = 0;
    if (s_lock) SDL_UnlockMutex(s_lock);
    s_job.progress = &k_job_progress, s_job.step = &k_step_progress;
    s_job.game = game;
    s_job.prepare_enemies = prepare;
    s_job.enemies_only = enemies_only;
    if (!(s_thread = SDL_CreateThread(worker, "pe_import", NULL))) {
        pe_import_job_run(&s_job);                                    /* no threads: do it here */
        SDL_SetAtomicInt(&s_state, 2);
    }
    return 1;
}

/* Whether the host plays previews (the Sounds and Music pages need them). */
static int host_previews(void) {
    const ImportHost *h = import_host();
    return IMPORT_HOST_HAS(h, previews) && h->previews();
}

/* New packs in the store: the host loads them now if it can. */
static int packs_built(char *names, size_t size) {
    const ImportHost *h = import_host();
    if (names && size) names[0] = 0;
    return IMPORT_HOST_HAS(h, packs_built) ? h->packs_built(names, size) : 0;
}

/* The job's results, on the main thread: tell the host, say what happened. */
static void publish(void) {
    if (s_thread) SDL_WaitThread(s_thread, NULL), s_thread = NULL;
    const PeImportJob *j = &s_job;
    char added[400] = "";
    int n = 0;
    if (j->built) {
        n = packs_built(added, sizeof added);
    }
    if (!j->enemies_only) {
        int ready = j->built + j->current;
        if (j->failed) snprintf(s_auto, sizeof s_auto, "%d costume%s ready; problem: %s", ready, ready == 1 ? "" : "s", j->problem);
        else if (j->missing) snprintf(s_auto, sizeof s_auto, "%d costume%s ready; for the rest, add: %s", ready, ready == 1 ? "" : "s", j->missing_discs);
        else snprintf(s_auto, sizeof s_auto, "all %d costume%s ready", ready, ready == 1 ? "" : "s");
        snprintf(s_scan, sizeof s_scan, "%s: %d new disc%s read, %d unchanged (%s); %d unsupported; %d failed",
                 j->game ? "RE2" : "All games", j->discs_read,
                 j->discs_read == 1 ? "" : "s", j->unchanged, j->games[0] ? j->games : "none", j->unknown, j->failed);
    }
    if (j->prepare_enemies) {
        snprintf(s_enemy_build_summary, sizeof s_enemy_build_summary, "%d complete, %d incomplete, %d failed%s",
                 j->enemies_complete, j->enemies_partial, j->enemies_failed,
                 j->enemy_report_saved ? "" : " (report unavailable)");
        pe_mod_log(MOD_ID, "%s enemy preparation: %s", j->game ? "RE2" : "All games", s_enemy_build_summary);
        if (j->enemies_only) pe_toast(s_enemy_build_summary);
    }
    if (!j->enemies_only) pe_mod_log(MOD_ID, "automatic import: %s; scan: %s; built: %s", s_auto, s_scan, j->built_names[0] ? j->built_names : "nothing new");
    if (n) {
        char msg[480];
        snprintf(msg, sizeof msg, "New costumes ready: %s", added);
        pe_toast(msg);
    } else if (j->built) {
        pe_toast("Imported costumes are ready: restart the game to find them");
    } else if (j->failed) {
        pe_toast("Import: a problem, see F1 > Import");
    }
    SDL_SetAtomicInt(&s_state, 0);
    refresh();
    pe_event_emit(pe_event_id(PE_EVENT_IMPORT_PUBLISHED), NULL);
}

/* Main thread, whenever it can: hand finished results to the host, take a picked folder.
 * Called every field frame and from the page's own lines (frames stop while F1 is open; the
 * game sends no title-screen frames to mods). */
static void poll(void) {
    if (!s_started) return;
    say_builds();
    if (SDL_GetAtomicInt(&s_state) == 2) publish();
    apply_picked();
}

static int on_frame(void *ctx, void *user) {
    (void)ctx, (void)user;
    release_preview();
    poll();
    return 0;
}

static void scan_again(void) {
    if (!start_job()) pe_toast("Import: already working");
    else pe_toast("Import: reading your disc images...");
}

static void scan_re2(void) {
    if (!start_import("re2", 0, 0)) pe_toast("Import: already working");
    else pe_toast("Import: scanning Resident Evil 2");
}

static void prepare_re2(void) {
    if (!start_import("re2", 1, 1)) pe_toast("Import: already working");
    else pe_toast("Import: preparing Resident Evil 2 enemy packs");
}

/* ---- by hand: any catalogued model ---- */
static void build(void) {
    if (SDL_GetAtomicInt(&s_state) != 0) { pe_toast("Import: still working, try again in a moment"); return; }
    listed();
    if (!s_nitems) { pe_toast("Import: add disc images first"); return; }
    Item *it = &s_items[s_pick < s_nitems ? s_pick : 0];
    const PeImpTarget *tg = pe_imp_target(it->target);
    char why[240] = "", folder[1100], log[160] = "", builder[64], added[200] = "";
    snprintf(builder, sizeof builder, "pe_import 1, %s %u", tg->module, tg->version);
    const void *targets = import_host_open_targets(s_job.host, why, sizeof why);
    int rc = !targets;
    if (targets) {
        PeImpBuild ctx = {s_job.store, targets, NULL};
        rc = pe_imp_target_place(tg, s_job.packs, &it->a, builder, folder, sizeof folder, why, sizeof why) ||
             tg->build(&ctx, it->a.id, folder, log, sizeof log, why, sizeof why);
        import_host_close_targets(s_job.host, targets);
    }
    if (rc) snprintf(s_build, sizeof s_build, "%s: %s", it->label, why);
    else {
        int n = !tg->place ? packs_built(added, sizeof added) : 0;
        snprintf(s_build, sizeof s_build, "%s built (%s). %s", it->label, log,
                 tg->place ? "" : n ? "It's ready to wear now." : "Rebuilt: it shows at the next change of clothes or when the game restarts.");
    }
    pe_mod_log(MOD_ID, "build: %s", s_build);
    pe_toast(s_build);
}

static void open_path(const char *dir) {
    char url[1400];
    unsigned n = (unsigned)snprintf(url, sizeof url, "file:///");
    pe_imp_mkdirs(dir);
    for (unsigned i = 0; dir[i] && n + 4 < sizeof url; ++i) {
        char c = dir[i];
        if (c == '\\') url[n++] = '/';
        else if (c == ' ') { memcpy(url + n, "%20", 3); n += 3; }
        else url[n++] = c;
    }
    url[n] = 0;
    if (!SDL_OpenURL(url)) pe_toast("Import: couldn't open the folder; it is shown on this page");
}
static void open_folder(void) { open_path(s_job.discs); }
static void open_rooms_folder(void) { open_path(s_rooms_dir); }

static void text_auto(char *out, unsigned size) {                    /* F1 is open: no frames, so poll here */
    if (!pe_mod_active(MOD_ID)) {
        snprintf(out, size, "Off");
        return;
    }
    if (!s_started) start_job();
    poll();
    if (SDL_GetAtomicInt(&s_state) == 1) progress_text(out, size);
    else snprintf(out, size, "%s", s_auto);
}
static void text_folder(char *out, unsigned size) { snprintf(out, size, "%s", s_job.discs); }
static void text_scan(char *out, unsigned size) { poll(); snprintf(out, size, "%s", s_scan); }
static void text_enemy_builds(char *out, unsigned size) { poll(); snprintf(out, size, "%s", s_enemy_build_summary); }
static void text_build(char *out, unsigned size) { snprintf(out, size, "%s", s_build); }
static void text_asset(char *out, unsigned size) {
    listed();
    if (!s_nitems) { snprintf(out, size, "-"); return; }
    const Item *it = &s_items[s_pick < s_nitems ? s_pick : 0];
    snprintf(out, size, "%s, %s %s", it->a.id, it->a.platform, it->a.path);
}

/* ---- "enemy_build" (pe_services.h): a fight from an imported room brings that room's creature ---- */
static int enemy_ensure(const char *asset_id, char *why, size_t n) {
    const PeImpTarget *tg = NULL;
    const char *colon = asset_id ? strchr(asset_id, ':') : NULL;
    char game[16], builder[64], folder[1100], log[160] = "";
    if (!colon || colon - asset_id >= (long)sizeof game) { snprintf(why, n, "not an asset ID"); return -1; }
    if (SDL_GetAtomicInt(&s_state) != 0) { snprintf(why, n, "the importer is busy"); return -1; }
    for (int i = 0; i < pe_imp_targets() && !tg; i++)
        if (!strcmp(pe_imp_target(i)->module, "enemies")) tg = pe_imp_target(i);
    if (!tg || !tg->place) { snprintf(why, n, "no enemies builder"); return -1; }
    if (tg->accepts && !tg->accepts(asset_id)) { snprintf(why, n, "%s is not a fightable model", asset_id); return -1; }
    snprintf(game, sizeof game, "%.*s", (int)(colon - asset_id), asset_id);
    PeImpAsset *list = NULL, a;
    const int count = pe_imp_catalog_assets(s_job.store, game, &list);
    int found = 0;
    for (int i = 0; i < count && !found; i++) if (!strcmp(list[i].id, asset_id)) a = list[i], found = 1;
    free(list);
    if (!found) { snprintf(why, n, "%s isn't in the import catalog (scan its disc in F1 > Import)", asset_id); return -1; }
    snprintf(builder, sizeof builder, "pe_import 1, %s %u", tg->module, tg->version);
    if (tg->current && tg->current(&a, builder)) return 0;   /* built already, and not changed since */
    const void *targets = import_host_open_targets(s_job.host, why, n);
    if (!targets) return -1;
    PeImpBuild ctx = {s_job.store, targets, NULL};
    const int rc = tg->place(&a, builder, folder, sizeof folder, why, n) || tg->build(&ctx, a.id, folder, log, sizeof log, why, n);
    import_host_close_targets(s_job.host, targets);
    if (!rc) pe_mod_log("pe_import", "enemy %s built for a fight: %s", asset_id, log);
    return rc ? -1 : 0;
}
static const PeEnemyBuildApi s_enemy_build = {sizeof s_enemy_build, enemy_ensure};

static int import_init(void) {
    if (pe_mod_path(s_job.discs, sizeof s_job.discs, "import/discs") || pe_mod_path(s_job.store, sizeof s_job.store, "import/store") ||
        pe_mod_path(s_job.packs, sizeof s_job.packs, "packs"))
        return 1;
    if (pe_mod_path(s_rooms_dir, sizeof s_rooms_dir, "import/rooms")) return 1;
    s_job.host = import_host();
    pe_service_publish(PE_ENEMY_BUILD_SERVICE, PE_ENEMY_BUILD_SERVICE_VERSION, &s_enemy_build, "pe_import");
    import_host_init(s_job.host);                                     /* the game's own tables (PE1: MDEC) */
    pe_imp_mkdirs(s_job.discs);
    if (pe_mod_path(s_folders_file, sizeof s_folders_file, "import/folders.txt")) return 1;
    folders_load();
    pe_menu_begin(PAGE);
    pe_menu_top_page(PAGE, "Import assets from your other PlayStation games.", 60);
    pe_menu_register_info(0, "Automatic import", "Costumes built by themselves from the discs in the folder, and the discs still missing.", text_auto);
    pe_menu_register_info(0, "Disc images folder", "Put your disc images here (.cue with its .bin, or .iso), loose or one folder deep; a Resident Evil 3 PC folder (rofs1.dat) works too.", text_folder);
    pe_menu_register_action(0, "Open the folder", "Opens the disc images folder.", open_folder);
    pe_menu_register_info(0, "Added folders", "More folders disc images are read from, where they already are.", text_folders);
    pe_menu_register_action(0, "Add a folder", "Pick a folder that holds disc images (loose or one game per subfolder). Adding one starts a scan.", add_folder);
    pe_menu_register_action(0, "Forget added folders", "Stop reading the added folders. Costumes already built stay.", forget_folders);
    pe_menu_register_action(0, "Scan again", "Indexes new disc images for on-demand playback and builds missing costumes. The first scan runs when you open Import.", scan_again);
    pe_menu_register_toggle(0, "Only scan RE2", "Limit automatic and manual rescans to Resident Evil 2. Existing imports stay available.", &s_re2_only, NULL);
    pe_menu_register_action(0, "Scan RE2", "Index Resident Evil 2 discs for on-demand play without bulk enemy preparation.", scan_re2);
    pe_menu_register_action(0, "Prepare RE2 enemy packs", "Build missing Resident Evil 2 packs on demand from indexed discs without rescanning.", prepare_re2);
    pe_menu_register_info(0, "Last scan", "What the last scan found.", text_scan);
    pe_menu_register_toggle(0, "Prepare enemy packs", "Builds missing or changed enemy packs in the background after a disc scan. Use Scan again to start now.", &s_prepare_enemies, NULL);
    pe_menu_register_info(0, "Enemy packs", "See import/store/enemy-report.tsv or re2-enemy-report.tsv for animation and audio coverage.", text_enemy_builds);
    pe_menu_page("Build by hand", "Build a model from your scanned discs as a costume or enemy.", 10);
    pe_menu_register_dynamic_choice("Build by hand", "Model", "A model from your scanned discs.", &s_pick, MAX_ITEMS, item_count, item_name);
    pe_menu_register_info("Build by hand", "From", "Where the selected model comes from.", text_asset);
    pe_menu_register_action("Build by hand", "Build selected model", "Builds a costume or an enemy, depending on the model.", build);
    pe_menu_register_info("Build by hand", "Last build", "What the last build did.", text_build);
    pe_menu_page("Rooms", "Room backgrounds from your scanned discs, one picture per camera view, exported to look at.", 40);
    pe_menu_register_dynamic_choice("Rooms", "Source game", "Choose a game with imported rooms.",
                                    &s_room_game, ROOM_GAMES_MAX, room_game_count, room_game_name);
    pe_menu_register_dynamic_choice("Rooms", "Room", "Choose an imported room.", &s_room_pick, ROOMS_MAX, room_count, room_name);
    pe_menu_register_info("Rooms", "From", "Catalog ID of the selected room.", room_from);
    pe_menu_register_action("Rooms", "Export pictures", "Exports the room backgrounds, transparent foreground masks, and camera JSON.", export_selected_room);
    pe_menu_register_action("Rooms", "Export every room", "Exports backgrounds, foreground masks, and camera JSON for every room of this game.", export_game_rooms);
    pe_menu_register_action("Rooms", "Open the pictures folder", "Opens the folder the pictures are written to.", open_rooms_folder);
    pe_menu_register_info("Rooms", "Last export", "What the last export did.", room_status);
    if (host_previews()) {
        pe_menu_page("Sounds", "Audition short sounds from your scanned discs.", 20);
        pe_menu_register_dynamic_choice("Sounds", "Source game", "Choose a game with imported sounds.",
                                        &s_sound_game, SOUND_GAMES_MAX, sound_game_count, sound_game_name);
        pe_menu_register_dynamic_choice("Sounds", "Sound", "Choose an imported sound from this page.",
                                        &s_sound_pick, SOUND_PAGE_SIZE, sound_count, sound_name);
        pe_menu_register_action("Sounds", "Next page", "Show additional sounds.", sound_next);
        pe_menu_register_action("Sounds", "Previous page", "Return to the previous group of sounds.", sound_previous);
        pe_menu_register_info("Sounds", "Page", "Current page of imported sounds.", sound_page);
        pe_menu_register_action("Sounds", "Preview sound", "Plays the selected sound once.", preview_sound);
        pe_menu_register_info("Sounds", "Preview", "Status of the selected preview.", sound_status);
        pe_menu_page("Music", "Listen to music from your scanned discs, played from the game's own sequences and instruments.", 30);
        pe_menu_register_dynamic_choice("Music", "Source game", "Choose a game with imported music.",
                                        &s_music_game, SOUND_GAMES_MAX, music_game_count, music_game_name);
        pe_menu_register_dynamic_choice("Music", "Track", "Choose an imported track from this page.",
                                        &s_song_pick, SOUND_PAGE_SIZE, song_count, song_name);
        pe_menu_register_action("Music", "Next page", "Show additional tracks.", music_next);
        pe_menu_register_action("Music", "Previous page", "Return to the previous group of tracks.", music_previous);
        pe_menu_register_info("Music", "From", "Catalog ID of the selected track.", music_source);
        pe_menu_register_action("Music", "Play track", "Plays the selected track, looping, until you stop it.", play_track);
        pe_menu_register_action("Music", "Stop", "Stops the track that's playing.", stop_track);
        pe_menu_register_info("Music", "Playback", "What's playing.", music_status);
    }
    import_host_bind_frame(s_job.host, MOD_ID, on_frame);
    return 0;
}

static void import_shutdown(void) {
    release_preview();
    release_song();
    if (s_thread) SDL_WaitThread(s_thread, NULL), s_thread = NULL;  /* never leave a build half-written */
    pe_imp_catalog_release();
    if (s_lock) SDL_DestroyMutex(s_lock), s_lock = NULL;
}

static const char *const k_requires[] = {"pe_src_re1", "pe_src_re2", "pe_src_re3", "pe_src_dc1", NULL};
const PeMod pe_mod_pe_import = {MOD_ID, "Import from other games", "0.2", k_requires, import_init, import_shutdown};
