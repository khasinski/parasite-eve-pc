#ifndef PE_HD_PACK_H
#define PE_HD_PACK_H
/* HD packs: one front door for every HD upgrade, for any game (docs/HD_PACKS.md).
 *
 * A pack is a folder with an hd-pack.json. It serves one or more games (the store's game ids: "re2",
 * "pe1") and holds replacements by kind (backgrounds, textures, pictures, icons, fonts, movies) and
 * key (a name the asset's user builds from what it shows: "room/room1000/camera-03"). Several packs
 * can be installed at once, from different authors: a lookup takes the asset from the highest
 * priority pack that has it, and a miss means the caller keeps the original asset. Nothing here
 * changes how an asset is drawn or played; it only says which file to use.
 *
 * How a pack lists its files is a layout. Two are built in:
 *   folders  <pack>/<kind>/<key>.<ext>                 (a pack made for this mod)
 *   map      map.tsv lines "kind<TAB>key<TAB>path"     (paths under the manifest's base folder, so a
 *            pack made for something else, an emulator's or a PC mod's, is used in place, unchanged;
 *            tools/hd_pack_map.py writes such a map by matching its pictures to the originals)
 * More can be registered (pe_hd_layout_register) without touching this code.
 *
 * Game-neutral: nothing here knows a game. Host-neutral: files are read through a PeHdFs, so the
 * tests run without SDL and a host can read from anywhere. */
#include <stddef.h>
#include <stdint.h>

#define PE_HD_PATH_MAX 1024
#define PE_HD_KEY_MAX 160
#define PE_HD_PACKS_MAX 64
#define PE_HD_GAMES_MAX 8
#define PE_HD_ENTRIES_MAX 262144        /* every pack together */
#define PE_HD_MANIFEST_MAX (64u << 10)
#define PE_HD_MAP_MAX (32u << 20)
#define PE_HD_DEPTH_MAX 8               /* folders below a kind's folder */

typedef enum PeHdKind {
    PE_HD_BACKGROUND,       /* a room's pre-rendered picture, one camera */
    PE_HD_TEXTURE,          /* a texture page or a part of one (effects, props) */
    PE_HD_MODEL_TEXTURE,    /* a model's texture (players, enemies, weapons) */
    PE_HD_PICTURE,          /* a full-screen still: files, maps, title, save screen */
    PE_HD_ICON,             /* item and menu icons */
    PE_HD_FONT,             /* a font sheet */
    PE_HD_MOVIE,            /* a movie, as a whole video file */
    PE_HD_KIND_COUNT
} PeHdKind;

const char *pe_hd_kind_name(PeHdKind kind);          /* "background"...; NULL out of range */
int pe_hd_kind_from_name(const char *name);           /* the kind, or -1 */
/* The file endings a kind takes, best first ("webp", "png", "bmp" for pictures), NULL-terminated. */
const char *const *pe_hd_kind_extensions(PeHdKind kind);

/* How the packs are read. Paths use '/'. */
typedef struct PeHdFs {
    void *user;
    /* each entry of dir (not "." or ".."): each(ctx, name, is_dir); 0, or -1 when dir can't be read */
    int (*list)(void *user, const char *dir, void (*each)(void *ctx, const char *name, int is_dir), void *ctx);
    /* the whole file, malloc'd and NUL-terminated, *len its size; NULL when missing or over max */
    char *(*read)(void *user, const char *path, size_t max, size_t *len);
} PeHdFs;

typedef struct PeHdPackInfo {
    char id[64], name[128], author[128], version[32], layout[32];
    char root[PE_HD_PATH_MAX];      /* the pack's folder */
    char base[PE_HD_PATH_MAX];      /* where its files are: root, or the manifest's base */
    char map[64];                   /* the map layout's file, in root ("map.tsv" when not given) */
    char games[PE_HD_GAMES_MAX][32];
    int game_count;
    int priority;                   /* higher first; equal: the order the roots were given in */
    int enabled;
    unsigned entries;
    char problem[192];              /* why it serves nothing, or "" */
} PeHdPackInfo;

typedef struct PeHdHit {
    char path[PE_HD_PATH_MAX];      /* the file to use */
    const PeHdPackInfo *pack;
} PeHdHit;

/* A layout lists a pack's files: add(ctx, kind, key, path under the pack's base) for each, then 0, or
 * -1 with why (the pack is then listed with that problem and serves nothing). */
typedef int (*PeHdAdd)(void *ctx, PeHdKind kind, const char *key, const char *path);
typedef struct PeHdLayout {
    const char *name;               /* the manifest's "layout" */
    int (*index)(const PeHdPackInfo *pack, const PeHdFs *fs, PeHdAdd add, void *ctx, char *why, size_t n);
} PeHdLayout;
/* 0, or -1: no name, a name already known, or no room (8 at most beside the built-in two). */
int pe_hd_layout_register(const PeHdLayout *layout);

/* Read every pack under roots (each root is a pack, or a folder of packs, searched in name order).
 * Replaces what was open. Returns the number of packs that serve something. A root that can't be
 * read is skipped; a folder that isn't a pack is noted (pe_hd_problem_at) when it looks like one made
 * for an emulator, so the player can be told to map it. */
int pe_hd_open(const PeHdFs *fs, const char *const *roots, int root_count);
void pe_hd_close(void);

int pe_hd_pack_count(void);                           /* every pack found, serving or not, best first */
const PeHdPackInfo *pe_hd_pack_at(int i);
int pe_hd_set_pack_enabled(const char *id, int on);   /* 0, or -1: no such pack */
/* Folders noticed that aren't packs but look like HD replacements made for something else. */
int pe_hd_problem_count(void);
const char *pe_hd_problem_at(int i);

/* The file for a game's asset: 1 and *out, or 0: no enabled pack has it (keep the original). */
int pe_hd_find(const char *game, PeHdKind kind, const char *key, PeHdHit *out);
/* Whether any enabled pack serves the game. */
int pe_hd_serves(const char *game);

/* Keys: lowercase letters, digits, '_', '-', '.', '/' between parts; no "..", no empty part. */
int pe_hd_key_ok(const char *key);
/* A room camera's background key, "room/<room>/camera-<nn>" (room lowercased, its other characters
 * kept only where a key takes them): 0, or -1 when it doesn't fit. */
int pe_hd_key_room_camera(char *out, size_t n, const char *room, int camera);
/* Where a dump of the original goes: "<dir>/<game>/<kind>/<key>.<ext>": 0, or -1. */
int pe_hd_dump_path(char *out, size_t n, const char *dir, const char *game, PeHdKind kind, const char *key,
                    const char *ext);

#endif
