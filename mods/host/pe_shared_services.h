#ifndef PE_SHARED_SERVICES_H
#define PE_SHARED_SERVICES_H

/* The services the shared and guest layers use or offer (docs/CROSS_GAME_HOSTING.md, layer 8).
 * Any host may publish them; shared code finds them with pe_service_get and carries on without
 * them. The services PE1's own mods offer each other are in pe_services.h, which shared code
 * doesn't include (the portability check refuses it).
 *
 *   "assets"      v1  the host's catalog preview (PE1: pe_assets)
 *   "audio"       v1  the host's sound and song playback (PE1: pe_assets)
 *   "enemy_build" v1  pe_import: an imported enemy model built into an enemy pack now
 *   "texture_memory" v1 the host's room for model textures: pe_tex_api.h */

#include <stddef.h>
#include <stdint.h>

/* No payload. The importer has finished publishing its catalog changes on the main thread. */
#define PE_EVENT_IMPORT_PUBLISHED "import.published"

/* assets v1 and audio v1. Preview handles address imported catalog data by stable
 * source ID. Call on the main thread and release each acquired reference once.
 * list_sounds does catalog I/O and belongs in a menu or setup action.
 * acquire_sound prepares the PCM on a worker. status reports 1 ready, 0 pending,
 * or -1 unavailable. Zero is an invalid handle. */
typedef uint32_t PeAssetHandle;
typedef struct {
    char id[80];
    char name[48];
    char tags[64];
} PeAssetInfo;
/* XA: sequence[0] is its 16-byte header, samples the sound groups. AKAO: sequence[0] the AKAO
 * block, instruments its bank's 128 records, samples the bank's samples from sample_base. */
enum { PE_SONG_PSX_SEQ_VAB = 1, PE_SONG_PSX_XA = 2, PE_SONG_AKAO = 3 };
typedef struct {
    uint32_t format;
    const uint8_t *sequence[2];       /* secondary is NULL when absent */
    uint32_t sequence_size[2];
    const uint8_t *instruments, *samples;
    uint32_t instrument_size, sample_size;
    uint32_t sample_base;                             /* AKAO: the SPU address of samples[0] */
} PeSongView;
/* A Record from the catalog (pe_imp.h): bytes a game's own code reads, as its writer stored them. A
 * reader checks schema and version before it reads the bytes. */
typedef struct {
    const char *schema;
    uint32_t version, size;
    const uint8_t *bytes;
} PeRecordView;

typedef struct {
    uint32_t struct_size;
    int (*list_sounds)(const char *game, unsigned offset, PeAssetInfo *out, unsigned capacity);
    PeAssetHandle (*acquire_sound)(const char *source_id);
    int (*status)(PeAssetHandle handle);
    void (*release)(PeAssetHandle handle);
    int (*list_songs)(const char *game, unsigned offset, PeAssetInfo *out, unsigned capacity);
    PeAssetHandle (*acquire_song)(const char *source_id);
    /* 1 ready, 0 pending, -1 unavailable. Pointers live until release. */
    int (*song_view)(PeAssetHandle handle, PeSongView *out);
    /* Records (added after song_view: check struct_size). acquire_record loads one on a worker, as
     * acquire_sound does; record_view: 1 ready, 0 pending, -1 unavailable or not a Record. Pointers live
     * until release. */
    PeAssetHandle (*acquire_record)(const char *source_id);
    int (*record_view)(PeAssetHandle handle, PeRecordView *out);
} PeAssetsApi;

typedef struct {
    uint32_t struct_size;
    int (*preview_clip)(PeAssetHandle handle); /* 1 queued, 0 pending, -1 unavailable */
    /* Songs (added after preview_clip: check struct_size). play_song starts the song on its own
     * stream, looping, replacing any playing one: 1 playing, 0 pending, -1 unavailable (the
     * handle may be released once it returns 1). stop_song stops it; song_playing: 1 or 0. */
    int (*play_song)(PeAssetHandle handle);
    void (*stop_song)(void);
    int (*song_playing)(void);
    /* Effects (added after song_playing: check struct_size). play_effect plays mono 16-bit PCM
     * (copied, 8000-48000 Hz) on one of a few voices of its own, so several play at once beside the
     * preview and the song (footsteps and blows in a fight); when all are busy the one that started
     * first is cut off. volume 0-1, times the game's volume. 1 playing, -1 unavailable. Main thread. */
    int (*play_effect)(const int16_t *pcm, uint32_t frames, uint32_t rate, float volume);
    void (*stop_effects)(void);
} PeAudioApi;

/* "enemy_build" v1 (pe_import): an enemy model from the import catalog ("re2:enemy/em31") built as an
 * enemy pack by the "enemies" target, unless a current build is there already (its profile.made
 * keeps a player's own profile.json). Main thread, outside a battle; it can take a moment. Where
 * the pack goes is the target's to say (pe_enemy_import). 0, or -1 with the reason (not in the
 * catalog, the importer busy, the build refused). */
#define PE_ENEMY_BUILD_SERVICE "enemy_build"
#define PE_ENEMY_BUILD_SERVICE_VERSION 1
typedef struct PeEnemyBuildApi {
    uint32_t struct_size;
    int (*ensure)(const char *asset_id, char *why, size_t n);
} PeEnemyBuildApi;

#endif
