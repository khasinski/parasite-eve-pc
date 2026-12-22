/* F1 > Import > Rooms: room backgrounds from the scanned discs (ImageSets), exported as pictures,
 * foreground masks and camera JSON to look at. Built with the world layer only (PE_IMPORT_WORLD): it decodes
 * MDEC frames and room cameras, which Model Import leaves out. pe_import.c calls in through
 * pe_import_rooms.h. */
#include "../../host/pe_file_io.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>

#include "pe_imp.h"
#include "pe_imp_mdec.h"
#include "pe_imp_room.h"
#include "pe_mod_api.h"
#include "pe_mod_menu.h"
#include "pe_import_rooms.h"

enum { ROOMS_MAX = 256, ROOM_GAMES_MAX = 16 };
static char s_room_games[ROOM_GAMES_MAX][16];
static int s_room_games_count, s_room_game, s_room_pick, s_rooms_loaded_game = -1, s_nrooms;
static PeImpAsset s_rooms[ROOMS_MAX];
static const char *s_store;
static SDL_AtomicInt *s_state;
static void (*s_open_path)(const char *dir);
static void (*listed)(void);
static char s_rooms_dir[1100], s_room_status[300] = "Choose a room and export its pictures.";

static void room_rows(void) {
    if (s_rooms_loaded_game == s_room_game) return;
    s_nrooms = 0;
    if (s_room_game < s_room_games_count && SDL_GetAtomicInt(s_state) == 0) {
        PeImpAsset *a;
        int n = pe_imp_catalog_assets(s_store, s_room_games[s_room_game], &a);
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
    if (pe_imp_catalog_imageset(s_store, a->id, &set, why, n)) return (RoomExport){.errors = 1};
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
        FILE *json = pe_file_open(path, "wb");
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
    if (s_nrooms && SDL_GetAtomicInt(s_state) == 0) return 1;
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

static void open_rooms_folder(void) { s_open_path(s_rooms_dir); }

int pe_import_rooms_init(const char *store, SDL_AtomicInt *state, void (*open_path)(const char *dir),
                         void (*list)(void)) {
    s_store = store, s_state = state, s_open_path = open_path, listed = list;
    return pe_mod_path(s_rooms_dir, sizeof s_rooms_dir, "import/rooms") ? 1 : 0;
}

void pe_import_rooms_reset(void) {
    s_room_games_count = 0;
    s_rooms_loaded_game = -1;
}

void pe_import_rooms_note_game(const char *game) {
    if (s_room_games_count < ROOM_GAMES_MAX)
        snprintf(s_room_games[s_room_games_count++], sizeof s_room_games[0], "%s", game);
    if (s_room_game >= s_room_games_count) s_room_game = 0;
}

void pe_import_rooms_register_page(void) {
    pe_menu_page("Rooms", "Room backgrounds from your scanned discs, one picture per camera view, exported to look at.", 40);
    pe_menu_register_dynamic_choice("Rooms", "Source game", "Choose a game with imported rooms.",
                                    &s_room_game, ROOM_GAMES_MAX, room_game_count, room_game_name);
    pe_menu_register_dynamic_choice("Rooms", "Room", "Choose an imported room.", &s_room_pick, ROOMS_MAX, room_count, room_name);
    pe_menu_register_info("Rooms", "From", "Catalog ID of the selected room.", room_from);
    pe_menu_register_action("Rooms", "Export pictures", "Exports the room backgrounds, transparent foreground masks, and camera JSON.", export_selected_room);
    pe_menu_register_action("Rooms", "Export every room", "Exports backgrounds, foreground masks, and camera JSON for every room of this game.", export_game_rooms);
    pe_menu_register_action("Rooms", "Open the pictures folder", "Opens the folder the pictures are written to.", open_rooms_folder);
    pe_menu_register_info("Rooms", "Last export", "What the last export did.", room_status);
}
