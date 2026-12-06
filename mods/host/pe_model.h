#ifndef PE_MODEL_H
#define PE_MODEL_H

/* A decoded game model, for host features that show one (the Bestiary viewer). Data only: decoding
 * reads no game state and draws nothing (pe_model_view.h draws). The formats follow the game's own
 * (Render_SetupEntityPrims, Render_InitPrimBlock, Anim_DecodeBoneRotations*) and the decomp bridge's
 * renderer (tools/pe_assets/render_models.py), which this mirrors. */

#include <stdint.h>
#include "pe_services.h"

typedef struct PeModelPart {
    uint16_t vertex_start, vertex_count;
    uint8_t visible;                     /* 0: the game doesn't draw it (parked or spare geometry) */
    int32_t offset_z;                    /* the part's distance from its parent (bone length) */
} PeModelPart;

typedef struct PeModelFace {
    uint16_t v[4];                       /* vertex indices; v[3] used by quads */
    uint8_t quad, textured;
    uint8_t u[4], t[4];                  /* texture coordinates (u, v) per corner */
    uint16_t clut, tpage;                /* palette and texture page, as the GPU reads them */
} PeModelFace;

typedef struct PeModel {
    int parts, verts, faces, commands;
    PeModelPart *part;
    int16_t (*vert)[3];
    PeModelFace *face;
    int8_t *command;                     /* hierarchy: part index, -1 push, -2 pop */
    uint16_t *vram;                      /* a private 1024 x 512 copy of the room's textures */
    uint8_t *anim;                       /* the idle animation row (a copy), or NULL */
    uint32_t anim_size;
    /* Every animation row of the model (enemies: its bank slot's group; players and skins: every row
     * of the bundle, not the day or room rows), idle first, then by row id, rows identical to an
     * earlier one left out. anims[0] is anim. NULL when a loader keeps only `anim` (providers): such
     * a model has the one animation. */
    struct PeModelAnim *anims;
    int anim_count;
    /* A hand-held object (a weapon), stored as the hand holds it: when it stands upright, the viewer
     * lays it level, its grip down (pe_model_fit). Set by the loader; 0 for everything else. */
    uint8_t held;
} PeModel;

/* One animation row: the game's row id (which differs per creature: only the idle is fixed) and a copy. */
typedef struct PeModelAnim {
    uint8_t id;
    uint8_t *data;
    uint32_t size;
} PeModelAnim;

/* Load a model (PE_MODEL_ROOM: room and bank slot on the bound disc; PE_MODEL_SKIN: standalone
 * skin folder or native player bank, decoded with player idle; PE_MODEL_CALLBACK: the
 * provider's loader). The last few are kept, so loading again is cheap; the model stays valid until
 * pe_model_release or until it falls out of that cache. NULL (and a log line) on failure. */
const PeModel *pe_model_load(const PeModelSource *src);
void pe_model_release_all(void);
/* The model already in the cache for src, or NULL: no loading, no eviction, nothing changed. For
 * queries between draws, where a pointer kept from an earlier load may since have been reused. */
const PeModel *pe_model_cached(const PeModelSource *src);
/* A PE_MODEL_CALLBACK provider about to free a model it returned: the cache drops it first. */
void pe_model_forget(const PeModel *external);

/* Decode a model from a room's blobs (for tests and pe_model_load). 1 on success. */
struct PeRoomBlobs;
int pe_model_decode(const struct PeRoomBlobs *room, int slot, PeModel *out);
/* Player bundles have slot 0 and idle row 0x15; every bundle row is kept, whatever its group. */
int pe_model_decode_player(const struct PeRoomBlobs *room, PeModel *out);
/* The gun Aya holds (pe_disc_held_gun's blobs). Scene_LoadRoom sets it up with no prim block
 * init, so its faces keep their own page (x 704) and palettes (row 450). No animation. 1 on success. */
int pe_model_decode_held_gun(const struct PeRoomBlobs *gun, PeModel *out);
/* Internal source loader, isolated in pe_model_skin.c; never equips or uploads to game VRAM. */
int pe_model_skin_load(const PeModelSource *src, PeModel *out);
/* A skin folder starting "@" (a Wardrobe character pack's, "@<pack id>/<folder>") is read through
 * `read`, set by the mod that owns such folders (pe_wardrobe); the host never calls a mod's code
 * by name. NULL: such folders have no preview. *data is malloc'd. */
typedef int (*PeSkinReader)(const char *folder, const char *name, unsigned char **data, unsigned *size, unsigned max);
void pe_model_skin_set_reader(PeSkinReader read);
void pe_model_free(PeModel *m);

/* A player skin's files, as the skin loader reads them (rooms and meta optional: NULL). */
typedef struct PeSkinFiles {
    const uint8_t *model, *texture, *day[8], *rooms, *meta;
    uint32_t model_size, texture_size, day_size[8], rooms_size, meta_size;
} PeSkinFiles;
/* Is it shaped like Aya, as the bridge's check_skins_struct.py checks: at least 29 parts, draw
 * commands visiting each part once in order, every animation row (bundle, day1-8, rooms.bin) one
 * channel set per part, and meta.bin's gun part one of them. 1 if so, else 0 and the reason. */
int pe_model_check_skin(const PeSkinFiles *files, char *why, size_t size);

/* The idle animation: its frame count (at least 1), and one frame's root translation and per-part
 * angles (4096 = a full turn), as the game decodes them. */
int pe_model_frames(const PeModel *m);
void pe_model_frame(const PeModel *m, int frame, int translation[3], uint16_t (*angles)[3]);

/* All of its animations, by index (0 = the idle, as above). The count is at least 1; an index out of
 * range means the idle. The row id is the game's (its meaning differs per creature), -1 if unknown. */
int pe_model_anim_count(const PeModel *m);
int pe_model_anim_id(const PeModel *m, int index);
int pe_model_frames_of(const PeModel *m, int index);
void pe_model_frame_of(const PeModel *m, int index, int frame, int translation[3], uint16_t (*angles)[3]);

#endif
