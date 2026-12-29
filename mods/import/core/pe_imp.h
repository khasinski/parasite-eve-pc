#ifndef PE_IMP_H
#define PE_IMP_H
/*
 * The importer core (design: "Cross-Game Asset Import"): other PlayStation games the player owns,
 * read from disc images in import mode, into a store of neutral data and a catalog of stable IDs,
 * then built into packs for the host game by its targets (PE1's today). Plain C with stdio only,
 * for PC and PS5. See docs/CROSS_GAME_HOSTING.md.
 *
 *   disc images   pe_imp_disc_*: a .cue (first data track), a raw .bin or an .iso; ISO 9660 files
 *   data types    Model and Sound, with bounded save and load
 *   readers       registered by source-game mods (pe_src_<game>): file pattern -> neutral data
 *   store         <root>/<game>/<sha256 of the file>/<item>/..., rebuilt when a reader's version changes
 *   catalog       <root>/<game>/catalog.json: "<game>:<kind>/<name>" -> its copies in the store
 *
 * Foreign files are hostile input: every reader bounds-checks every offset and count and refuses
 * with a reason instead of reading past its buffer. Nothing here runs during play.
 * Functions return 0 on success and -1 with a reason in `why` (may be NULL).
 */
#include <stddef.h>
#include <stdint.h>

#define PE_IMP_API_VERSION 2
#define PE_IMP_FILE_MAX    (128u << 20)     /* one file read from a disc image (RE2's longest movie is 92 MB) */
#define PE_IMP_PATH_MAX    1100
#define PE_IMP_ID_MAX      80               /* "re2:player/claire" */
#define PE_IMP_NAME_MAX    48

typedef struct { uint32_t version, size; } PeImpApi;

/* ---- data types (bits, so a reader or target can name several) ---- */
enum {
    PE_IMP_MODEL = 1u << 0, PE_IMP_ANIMATION = 1u << 1, PE_IMP_IMAGESET = 1u << 2,
    PE_IMP_SOUND = 1u << 3, PE_IMP_SONG = 1u << 4, PE_IMP_TEXTSET = 1u << 5,
    PE_IMP_ROOMLOGIC = 1u << 6,               /* pe_imp_logic.h */
    PE_IMP_DOORSCENE = 1u << 7,               /* pe_imp_logic.h */
    PE_IMP_ITEMTABLE = 1u << 8,               /* pe_imp_logic.h */
    PE_IMP_MOVIE = 1u << 9,                   /* below */
    PE_IMP_PICTURES = 1u << 10,               /* pe_imp_pictures.h */
    PE_IMP_RECORD = 1u << 11,                 /* below */
    PE_IMP_TYPE_LAST = PE_IMP_RECORD          /* the store walks types up to it */
};
const char *pe_imp_type_name(uint32_t type);

/* ---- disc images ---- */
typedef struct PeImpDisc PeImpDisc;
PeImpDisc *pe_imp_disc_open(const char *path, char *why, size_t n);
void pe_imp_disc_close(PeImpDisc *d);
/* Loose files: a file that is a source by itself, with no disc round it (a player's own model). A
 * source mod names its files by pattern ("*.glb"); such a file then opens as a disc image holding that
 * one file, its name as it is on the computer, so scanning, the catalog and reading on demand are the
 * same for it. 0, or -1 (bad pattern, full). Adding a pattern again is fine. */
int pe_imp_add_loose(const char *pattern);
int pe_imp_is_loose(const char *path);                       /* 1: path's file name matches one */
int pe_imp_disc_files(const PeImpDisc *d);
const char *pe_imp_disc_name(const PeImpDisc *d, int i);     /* "PL1/PLD/PL01.PLD": upper case, '/' */
uint32_t pe_imp_disc_size(const PeImpDisc *d, int i);
int pe_imp_disc_find(const PeImpDisc *d, const char *path);  /* index or -1 */
/* *data is malloc'd (free it); files past PE_IMP_FILE_MAX are refused. */
int pe_imp_disc_read(PeImpDisc *d, int i, uint8_t **data, uint32_t *size, char *why, size_t n);
const char *pe_imp_disc_label(const PeImpDisc *d);           /* the image's file name, no folder */
uint32_t pe_imp_disc_lba(const PeImpDisc *d, int i);         /* the file's first sector */
uint32_t pe_imp_disc_count(const PeImpDisc *d);              /* sectors in the image */
/* `count` 2048-byte sectors from `lba` into out; -1 outside the image or on a bad sector. */
int pe_imp_disc_sectors(PeImpDisc *d, uint32_t lba, uint32_t count, uint8_t *out, char *why, size_t n);
/* A file's CD-XA audio sectors (mode 2 form 2, the audio bit set), as records of
 * PE_IMP_XA_RECORD bytes: file, channel, submode, coding (the subheader), then the 2304 bytes of
 * sound groups. Only raw images (.bin, 2352-byte sectors) keep them: -1 for a cooked .iso.
 * *data is malloc'd (free it). */
#define PE_IMP_XA_RECORD 2308u
int pe_imp_disc_xa_indexed(PeImpDisc *d, int i, uint8_t **data, uint32_t *size, char *why, size_t n);
int pe_imp_disc_xa(PeImpDisc *d, int i, uint8_t **data, uint32_t *size, char *why, size_t n);
/* Read an STR extent as 2048-byte video sectors and optional indexed XA.
 * Both returned buffers are owned by the caller. */
int pe_imp_disc_str(PeImpDisc *d, int i, uint8_t **video, uint32_t *size,
                    uint8_t **xa, uint32_t *xa_size, char *why, size_t n);

/* ---- Model: a skeleton, parts bound to bones, an 8-bit indexed texture ----
 * As the source stores it: y down, its own units. Part p's vertices are in bone p's frame; parts
 * past the last bone are extra pieces some games carry (fitting ignores them). */
typedef struct {
    int16_t v[4][3], n[4][3];
    uint8_t uv[4][2];
    uint16_t clut, page;                      /* the PS1 words as stored */
    uint8_t rgb[4][3];                        /* a colour face's corner colours (below); else unused */
} PeImpFace;
/* In `page`, a bit the PS1 word has no use for, set by a reader whose game says so: the face is drawn
 * half see-through (a veil, glass). */
#define PE_IMP_FACE_BLEND 0x8000u
/* A face drawn in colour, not texture (Final Fantasy VII's bodies): page PE_IMP_PAGE_COLOUR, its
 * corners' colours in rgb (0-255, as the GPU's untextured polygons take them; equal corners: flat),
 * uv and clut unused. model.bin v3. Consumers that draw from the texture take the copy the fit
 * layer bakes (pe_imp_bake_colour), where every colour face has become a textured one. */
#define PE_IMP_PAGE_COLOUR 0xFFFFu
typedef struct {
    PeImpFace *tri, *quad;
    uint32_t tris, quads;
    /* Optional skin (model.bin v2): per face corner, the bone it follows and a second bone it
     * follows half way (PE_IMP_NO_BONE: none). A skinned part's vertices are in the rest pose's
     * model frame (each bone at `pos`, no rotation), not in its bone's frame. NULL: rigid. */
    uint8_t (*tri_skin)[4][2], (*quad_skin)[4][2];
} PeImpPart;
#define PE_IMP_NO_BONE 0xFF
typedef struct {
    uint32_t bones;
    int16_t *parent;                          /* -1: root */
    int32_t (*rel)[3], (*pos)[3];             /* offset from the parent; rest position */
    uint32_t parts;
    PeImpPart *part;
    uint32_t pal_rows;
    uint16_t (*pal)[256];                     /* PS1 15-bit colours, 0 = transparent */
    uint32_t w, h;
    uint8_t *image;                           /* w * h palette indexes */
} PeImpModel;
#define PE_IMP_MODEL_VERSION 1                /* the store's stamp: v1 files and v2 (skinned) both load */
#define PE_IMP_MODEL_SKIN_VERSION 2           /* model.bin of a model with skinned parts */
#define PE_IMP_MODEL_COLOUR_VERSION 3         /* model.bin of a model with colour faces (and maybe skin) */
#define PE_IMP_MODEL_BONES_MAX 256
#define PE_IMP_MODEL_PARTS_MAX 256
#define PE_IMP_MODEL_FACES_MAX 65536
void pe_imp_model_free(PeImpModel *m);
int pe_imp_model_check(const PeImpModel *m, char *why, size_t n);
int pe_imp_model_save(const PeImpModel *m, const char *folder, char *why, size_t n);
int pe_imp_model_load(const char *folder, PeImpModel *m, char *why, size_t n);
/* A deep copy into `d`: 0, or -1 (out of memory; free `d` with pe_imp_model_free). */
int pe_imp_model_copy(const PeImpModel *s, PeImpModel *d);
/* 1 if any face is a colour face. */
int pe_imp_model_has_colour(const PeImpModel *m);
/* Turn every colour face of `m` (in place) into a textured face: small tiles of its colours
 * (flat: one shared tile per colour; shaded: a gradient tile, shared by faces of the same
 * colours) on texture pages after the ones the model uses, with palette rows after its own.
 * `baked` (may be NULL) gets the number of faces changed. 0, or -1 with a reason (out of pages,
 * palette rows or memory; the model is then unchanged). pe_imp_bake.c. */
int pe_imp_bake_colour(PeImpModel *m, uint32_t *baked, char *why, size_t n);

/* ---- Animation: a model's moves ----
 * Frames at `fps`, in-between steps already expanded. Per frame: the root's offset s16[3] (model
 * frame, the source's units, y down), then s16[3] angles per bone (4096 = a full turn, -2048..2047;
 * rotation X * Y * Z as Resident Evil applies it, parent first), and one event word: the sound the
 * source plays on that frame (PE_IMP_EVENT_SOUND: 1-255, 0 none; a number in the model's sound
 * bank) and PE_IMP_EVENT_HIT on the frames a blow can land. A source that moves its model by the
 * animation itself also gives each frame's travel, s16[3] (model frame, the source's units, as a
 * running total from the move's start: a frame's step is its value less the frame before's);
 * `speed` is NULL where the source has none. Version 2 added it; a version 1 store still loads. */
#define PE_IMP_ANIMATION_VERSION 2
#define PE_IMP_ANIM_MOVES_MAX 256
#define PE_IMP_ANIM_FRAMES_MAX 4096           /* per move */
enum { PE_IMP_EVENT_SOUND = 0x00ff, PE_IMP_EVENT_HIT = 0x0100 };
typedef struct {
    uint32_t frames;
    int16_t *data;                            /* frames * (3 + 3 * bones) */
    uint16_t *event;                          /* frames */
    int16_t *speed;                           /* frames * 3, or NULL: the source's travel (above) */
} PeImpMove;
typedef struct {
    uint32_t bones, fps, moves;
    PeImpMove *move;                          /* an empty move (0 frames) keeps the source's numbering */
} PeImpAnimation;
void pe_imp_animation_free(PeImpAnimation *a);
int pe_imp_animation_check(const PeImpAnimation *a, char *why, size_t n);
int pe_imp_animation_save(const PeImpAnimation *a, const char *folder, char *why, size_t n);
int pe_imp_animation_load(const char *folder, PeImpAnimation *a, char *why, size_t n);

/* Sound is a short mono PCM clip. The allocation owns its PCM frames. */
#define PE_IMP_SOUND_VERSION 1
typedef struct {
    uint32_t rate, frames;
    int16_t pcm[];
} PeImpSound;
PeImpSound *pe_imp_sound_alloc(uint32_t rate, uint32_t frames);
int pe_imp_sound_save(const PeImpSound *sound, const char *folder, char *why, size_t n);
int pe_imp_sound_load(const char *folder, PeImpSound **sound, char *why, size_t n);

/* Record: bytes that a game's own code reads (an add-on's room layouts, script tables, ...). The importer
 * stores them and hands them back by ID as they came, without parsing them, so the code that writes them
 * and the code that reads them can change together without a change here. The schema names the layout
 * ("re2.room"): 1 to 31 of a-z, 0-9, '.', '_' and '-', starting with a letter. Its version is the
 * writer's; a reader that finds a schema or version it doesn't know leaves the record alone. */
#define PE_IMP_RECORD_VERSION 1
#define PE_IMP_RECORD_MAX (16u << 20)
#define PE_IMP_RECORD_SCHEMA_MAX 32
typedef struct {
    char schema[PE_IMP_RECORD_SCHEMA_MAX];
    uint32_t version, size;
    uint8_t bytes[];
} PeImpRecord;
int pe_imp_record_schema_ok(const char *schema);
/* A copy of size bytes as a Record; NULL if the schema isn't a name as above or size is over the cap.
 * Free it with free(). */
PeImpRecord *pe_imp_record_new(const char *schema, uint32_t version, const void *bytes, uint32_t size);
int pe_imp_record_check(const PeImpRecord *r);           /* 0 when its schema and size are right */

/* Song stores a bounded source sequence and its instruments for the builder.
 * Gameplay playback will use a prepared track. Payload order is main sequence,
 * optional secondary sequence, instrument header, then samples. */
#define PE_IMP_SONG_VERSION 1
#define PE_IMP_SONG_MAX (8u << 20)
/* PSX_SEQ_VAB: payload as above. PSX_XA: an XA stream (streamed music): main_size is its 16-byte
 * header ("XAS1", coding, file, channel, 0, u32 sectors, u32 0), sample_size the sectors' sound
 * groups (2304 bytes each), no secondary sequence or instruments. */
/* AKAO: a Square sequence (main_size: an 80-byte header, "AKS1" then at 8 its instrument bank's
 * local catalog ID, NUL-padded; then the "AKAO" block). AKAO_BANK: that bank (main_size 16: "AKB1",
 * u32 SPU address of the first sample byte; instrument_size: 128 records of 64 bytes;
 * sample_size: the samples). A bank's local ID starts with "bank/"; music lists leave it out. */
enum { PE_IMP_SONG_PSX_SEQ_VAB = 1, PE_IMP_SONG_PSX_XA = 2, PE_IMP_SONG_AKAO = 3, PE_IMP_SONG_AKAO_BANK = 4 };
typedef struct {
    uint32_t format, seq_size[2], instrument_size, sample_size;
    uint8_t payload[];
} PeImpSong;
PeImpSong *pe_imp_song_alloc(uint32_t format, uint32_t main_size, uint32_t sub_size,
                            uint32_t instrument_size, uint32_t sample_size);
int pe_imp_song_check(const PeImpSong *song);            /* 0 when its sizes and signatures are right */
int pe_imp_song_save(const PeImpSong *song, const char *folder, char *why, size_t n);
int pe_imp_song_load(const char *folder, PeImpSong **song, char *why, size_t n);

/* ImageSet stores still pictures as the source game keeps them, decoded on demand. MDEC: each
 * picture is a PS1 MDEC frame (pe_imp_mdec.h) of width x height pixels; Resident Evil's room
 * backgrounds, one picture per camera view. Payload: the frames back to back, size[i] bytes each. */
#define PE_IMP_IMAGESET_VERSION 2
#define PE_IMP_IMAGESET_MAX (4u << 20)
#define PE_IMP_IMAGESET_VIEWS 32
enum { PE_IMP_IMAGESET_MDEC = 1 };
typedef struct {
    uint32_t format, width, height, count, size[PE_IMP_IMAGESET_VIEWS];
    uint32_t extra[PE_IMP_IMAGESET_VIEWS];  /* optional per-view room data, after all frames */
    uint8_t payload[];
} PeImpImageSet;
/* sizes: `count` frame sizes; the payload is left for the caller to fill */
PeImpImageSet *pe_imp_imageset_alloc(uint32_t format, uint32_t width, uint32_t height, uint32_t count,
                                     const uint32_t *sizes);
PeImpImageSet *pe_imp_imageset_alloc_extra(uint32_t format, uint32_t width, uint32_t height, uint32_t count,
                                           const uint32_t *sizes, const uint32_t *extra);
const uint8_t *pe_imp_imageset_extra(const PeImpImageSet *set, uint32_t i, uint32_t *size);
/* where picture i starts in the payload */
const uint8_t *pe_imp_imageset_frame(const PeImpImageSet *set, uint32_t i, uint32_t *size);
int pe_imp_imageset_check(const PeImpImageSet *set);    /* 0 when its sizes and frames are right */
int pe_imp_imageset_save(const PeImpImageSet *set, const char *folder, char *why, size_t n);
int pe_imp_imageset_load(const char *folder, PeImpImageSet **set, char *why, size_t n);

/* Movie: ordered PS1 STR frames and XA records. MOV2 preserves the source
 * sector of each frame and audio record. MOV3 also keeps STR frame numbers.
 * MOV1 remains readable without timing. */
#define PE_IMP_MOVIE_VERSION 3
#define PE_IMP_MOVIE_MAX (160u << 20)
#define PE_IMP_MOVIE_SECTOR_HZ 150u
enum { PE_IMP_XA_BOTH = 2, PE_IMP_XA_INDEXED = 3 };
typedef struct {
    uint32_t width, height, frames, audio_records;
    uint32_t *offset, *size;                  /* per frame, into frame_data */
    uint8_t *frame_data, *audio;
    uint32_t frame_bytes, sectors;
    uint32_t *frame_sector, *audio_sector;   /* zero-based source sectors */
    uint32_t *frame_number;                 /* frameCount from the STR header */
} PeImpMovie;

typedef struct {
    uint32_t first_frame, end_frame;        /* decoded frame indexes, end excluded */
    uint32_t start_sector, end_sector;      /* source sectors, end excluded */
} PeImpMovieClip;
/* Resolve an STR seek and include the first frame at or above last_number.
 * Passing zero for both arguments plays the full movie. */
int pe_imp_movie_clip(const PeImpMovie *m, uint32_t start_sector, uint32_t last_number, PeImpMovieClip *clip);
/* Read STR video and optional compacted XA (without audio timing). */
PeImpMovie *pe_imp_movie_from_str(const uint8_t *str, uint32_t size, const uint8_t *xa, uint32_t xa_size);
/* As above with one indexed XA record per source sector, with holes zeroed. */
PeImpMovie *pe_imp_movie_from_indexed_str(const uint8_t *str, uint32_t size, const uint8_t *xa, uint32_t xa_size);
/* Decode one XA file/channel onto the movie's sector timeline. Returns owned
 * PCM, or NULL if no compatible timed track is present. */
int16_t *pe_imp_movie_pcm(const PeImpMovie *m, const PeImpMovieClip *clip, unsigned file, unsigned channel,
                          uint32_t *frames, unsigned *rate, unsigned *channels);
void pe_imp_movie_free(PeImpMovie *m);
int pe_imp_movie_save(const PeImpMovie *m, const char *folder, char *why, size_t n);
int pe_imp_movie_load(const char *folder, PeImpMovie **m, char *why, size_t n);
int pe_imp_catalog_movie(const char *root, const char *asset_id, PeImpMovie **m, char *why, size_t n);
/* Incremental sector-by-sector movie stream backed directly by the disc image
 * (with transparent fallback to legacy extracted movie.bin stores). */
typedef struct PeImpMovieStream PeImpMovieStream;
typedef struct {
    uint32_t width, height;
    uint32_t start_sector;       /* clip start sector in the source STR */
    uint32_t first_frame_sector; /* absolute sector of the first video frame */
    int has_sector_timing;       /* 1: STR / MOV2 / MOV3 sector timing, 0: legacy MOV1 */
    int is_streaming_disc;       /* 1: reading sectors directly from disc, 0: in-memory fallback */
    unsigned audio_rate;         /* 0 if no audio detected, else 18900 or 37800 */
    unsigned audio_channels;     /* 0 if no audio detected, else 1 or 2 */
} PeImpMovieStreamInfo;
/* Open a movie clip for streaming. xa_file == 0 && xa_channel == 0 disables audio decoding. */
int pe_imp_catalog_movie_open(const char *root, const char *asset_id,
                              uint32_t start_sector, uint32_t last_number,
                              unsigned xa_file, unsigned xa_channel,
                              PeImpMovieStream **out, char *why, size_t n);
void pe_imp_movie_stream_info(const PeImpMovieStream *s, PeImpMovieStreamInfo *info);
/* Pump sectors through `target_sector + lookahead_sectors` (relative to clip start).
 * Returns 1 while `target_sector` is inside the clip, 0 once the clip has ended. */
int pe_imp_movie_stream_pump(PeImpMovieStream *s, uint32_t target_sector, uint32_t lookahead_sectors);
/* Return the latest video frame whose source sector <= start_sector + target_sector.
 * Pointers stay valid until the next stream call. Returns 1 if ready, 0 before first frame. */
int pe_imp_movie_stream_frame_at(PeImpMovieStream *s, uint32_t target_sector,
                                 const uint8_t **data, uint32_t *size, uint32_t *frame_index);
/* Step sequentially to the next video frame (MOV1 playback or keyframe grabs). */
int pe_imp_movie_stream_next_frame(PeImpMovieStream *s, const uint8_t **data, uint32_t *size,
                                   uint32_t *frame_index);
/* Drain up to `max_frames` decoded PCM frames into `out`. Sets *eof when all audio is drained. */
uint32_t pe_imp_movie_stream_read_audio(PeImpMovieStream *s, int16_t *out, uint32_t max_frames, int *eof);
void pe_imp_movie_stream_close(PeImpMovieStream *s);
/* For readers: an STR file (and its XA records) as "movie/<name>"; 0 also when it holds no video. */
struct PeImpSink;
int pe_imp_emit_str(struct PeImpSink *sink, const uint8_t *str, uint32_t size, const uint8_t *xa, uint32_t xa_size,
                    const char *path, char *why, size_t n);

/* ---- readers ---- */
typedef struct PeImpSink PeImpSink;
/* A reader hands each item it decodes to the sink: `proposed` is a local ID ("player/pl01"),
 * `name` a display name, `obj` the type's struct (the sink takes ownership, even on failure). */
int pe_imp_emit(PeImpSink *s, uint32_t type, const char *proposed, const char *name, void *obj);
/* Catalog another ID for the last emitted object, sharing its stored data. */
int pe_imp_emit_alias(PeImpSink *s, const char *proposed, const char *name);
/* 1 while scanning a disc to index asset IDs (pe_imp_emit accepts obj == NULL in this mode). */
int pe_imp_sink_indexing(const PeImpSink *s);
typedef int (*PeImpReadFn)(const uint8_t *data, uint32_t size, const char *path, PeImpSink *sink,
                           char *why, size_t n);
typedef int (*PeImpReadPairFn)(const uint8_t *primary, uint32_t primary_size,
                               const uint8_t *companion, uint32_t companion_size,
                               const char *path, PeImpSink *sink, char *why, size_t n);
/* An optional paired input, resolved by the reader. Return -1 to run it with an empty companion. */
typedef int (*PeImpFindCompanionFn)(PeImpDisc *disc, const char *path);
typedef struct {
    PeImpApi api;                             /* {PE_IMP_API_VERSION, sizeof(PeImpReader)} */
    const char *game, *platform, *format;     /* "re2", "ps1", "pld" */
    uint32_t version;                         /* raise when its output changes: the store re-reads */
    uint32_t produces;                        /* PE_IMP_* bits */
    const char *match;                        /* file pattern, '?' one char, '*' within a folder */
    const char *tags;                         /* "human player", copied into the catalog */
    PeImpReadFn read;
    const char *companion;                    /* exact ISO path, or .extension to pair by stem */
    PeImpReadPairFn read_pair;                /* both inputs participate in the store key */
    int path_key;                             /* single-file reader derives IDs from its ISO path */
    int xa;                                   /* 1: read gets the file's XA audio records (pe_imp_disc_xa);
                                               * PE_IMP_XA_BOTH: read_pair gets the file and, as the
                                               * companion, sector-indexed XA records (none from an .iso) */
    PeImpFindCompanionFn find_companion;      /* alternative to a required .companion path */
} PeImpReader;
int pe_imp_add_reader(const PeImpReader *r); /* 0, or -1 (bad, duplicate, full) */
int pe_imp_readers(void);
const PeImpReader *pe_imp_reader(int i);
int pe_imp_match(const char *pattern, const char *path);
/* A naming table renames proposed IDs once, by hand: {"player/pl01": {"id": "player/claire",
 * "name": "Claire"}}. Set by the source game's mod; the JSON text must outlive the game. */
int pe_imp_set_naming(const char *game, const char *json);
/* A hash of every naming table and disc ID: when it changes, disc images already read are scanned
 * again so the catalog takes the new names. */
uint32_t pe_imp_naming_hash(void);

/* ---- source games and rigs (registered by pe_src_<game>) ---- */
/* "re2", "Resident Evil 2", the Wardrobe group "Resident Evil" */
int pe_imp_add_game(const char *game, const char *title, const char *group);
int pe_imp_game_added(const char *game);                   /* 1 if it is: by an add-on, before the built-in games */
const char *pe_imp_game_title(const char *game);           /* the id itself if unknown */
/* A file that tells the game's disc apart from others with the same layout ("SLUS_009.22": Dino
 * Crisis and Dino Crisis 2 share PSX/DATA/CORE??.DAT). A game with disc IDs claims a disc only when
 * one of them is on it; a game without any goes by its readers' file patterns alone. */
int pe_imp_add_disc_id(const char *game, const char *pattern);
int pe_imp_disc_id_count(const char *game);
const char *pe_imp_disc_id(const char *game, int i);
const char *pe_imp_game_group(const char *game);
/* The LICENSE text written in the packs built from this source, when "from the player's own copy of
 * another game" is not what it is. The text must outlive the game. */
int pe_imp_set_license(const char *game, const char *text);
const char *pe_imp_game_license(const char *game);         /* NULL: the general one */
struct PeImpRig;
/* Assets "<game>:<prefix>..." fit with this rig ("re2", "player/", the RE2 human rig). */
int pe_imp_add_rig(const char *game, const char *id_prefix, const struct PeImpRig *rig);
const struct PeImpRig *pe_imp_rig_for(const char *asset_id);
const struct PeImpRig *pe_imp_rig_for_game(const char *game);   /* its first rig, or NULL */

/* What a source game builds by itself once its disc is there: an asset, the module that builds
 * it, and the disc to ask for while it's missing ("Resident Evil 2 disc 2"). An asset_id that ends in
 * '*' ("custom:player/" and the star) is every catalogued model whose ID starts so, for a source whose
 * files aren't known beforehand; none being there is not something missing. */
typedef struct { const char *asset_id, *module, *disc; } PeImpAuto;
int pe_imp_add_auto(const PeImpAuto *a);
int pe_imp_autos(void);
const PeImpAuto *pe_imp_auto(int i);

/* Progress, for a page to show while a worker runs: `what` ("room animations"), done of total. */
typedef struct {
    void (*fn)(void *user, const char *what, int done, int total);
    void *user;
} PeImpProgress;
#define PE_IMP_PROGRESS(p, what, done, total) do { if ((p) && (p)->fn) (p)->fn((p)->user, (what), (done), (total)); } while (0)

/* ---- builder targets (registered by each module's mod: the Wardrobe builds skins) ---- */
struct PeImpAsset;
typedef struct {
    const char *store;                        /* the store's root */
    /* The game's own data its targets read, from the import mod's host (import_host.h); NULL when
     * the game supplies none. Its type is the game's: PE1 targets get a PeImpPe1Build
     * (import/targets/pe1/pe_imp_pe.h). */
    const void *host;
    const PeImpProgress *progress;            /* may be NULL */
} PeImpBuild;
enum { PE_IMP_COVERAGE_INCOMPLETE, PE_IMP_COVERAGE_COMPLETE, PE_IMP_COVERAGE_SCENE };
typedef struct {
    PeImpApi api;                             /* {PE_IMP_API_VERSION, sizeof(PeImpTarget)} */
    const char *module;                       /* "skins" */
    uint32_t version, consumes;               /* consumes: PE_IMP_* bits */
    const char *verb;                         /* "Build as a costume" */
    int needs_rig;                            /* only assets a rig fits */
    /* Build one asset into `folder` (created, empty or holding an older build). */
    int (*build)(const PeImpBuild *ctx, const char *asset_id, const char *folder, char *log, size_t logn,
                 char *why, size_t n);
    /* Optional (NULL: every model; the Wardrobe's packs, pe_imp_pack_character): */
    int (*accepts)(const char *asset_id);   /* 1: this target builds the asset */
    /* Make the asset's folder (filling `folder`) for a build by `builder`: 0, or -1 with a reason */
    int (*place)(const struct PeImpAsset *a, const char *builder, char *folder, size_t fn, char *why, size_t n);
    /* 1 if its place already holds a finished build of this source file by `builder` */
    int (*current)(const struct PeImpAsset *a, const char *builder);
    /* Optional: read the installed pack's coverage, or return -1 when unreadable. */
    int (*coverage)(const struct PeImpAsset *a, char *out, size_t size, char *audio, size_t audio_size);
    /* Optional, with no place: a second way of building the same asset, kept beside the first in
     * the Wardrobe's pack (its folder "<name>_<tag>.<game>", shown as "Claire (RE2, <name>)"). */
    const char *variant_tag, *variant_name;
} PeImpTarget;
/* Where a target builds an asset: its place, else the Wardrobe's pack folder. */
int pe_imp_target_place(const PeImpTarget *t, const char *packs, const struct PeImpAsset *a, const char *builder,
                        char *folder, size_t fn, char *why, size_t n);
int pe_imp_add_target(const PeImpTarget *t);
int pe_imp_targets(void);
const PeImpTarget *pe_imp_target(int i);

/* ---- store and catalog ---- */
int pe_imp_sha256_hex(const uint8_t *data, size_t size, char out[65]);
int pe_imp_mkdirs(const char *path);                         /* every missing folder along `path` */
typedef struct {
    int files_read, items, skipped, refused;  /* skipped: already current in the store */
    char game[16];
    char last_error[200];
} PeImpScan;
/* Extract one disc image into the store under `root`: the game is the one whose readers match
 * the most files (or `game` if given), every matching file is read, stored and catalogued. */
int pe_imp_scan(const char *root, const char *image, const char *game, PeImpScan *out);
/* Detect the game before importing. Returns 1 for a disc outside the selection. */
int pe_imp_scan_selected(const char *root, const char *image, const char *game, PeImpScan *out);
/* An asset's model from its first copy (PS1 first), loaded from the store. */
int pe_imp_catalog_model(const char *root, const char *asset_id, PeImpModel *m, char *why, size_t n);
int pe_imp_catalog_animation(const char *root, const char *asset_id, PeImpAnimation *a, char *why, size_t n);
int pe_imp_catalog_sound(const char *root, const char *asset_id, PeImpSound **sound, char *why, size_t n);
int pe_imp_catalog_song(const char *root, const char *asset_id, PeImpSong **song, char *why, size_t n);
int pe_imp_catalog_imageset(const char *root, const char *asset_id, PeImpImageSet **set, char *why, size_t n);
/* A Record; with schema non-NULL, one of another schema is refused. The caller frees it. */
int pe_imp_catalog_record(const char *root, const char *asset_id, const char *schema, PeImpRecord **record, char *why, size_t n);
/* Any asset from the store: the decoded object of that type (the caller owns it), from its first
 * copy that loads, or the best one when its type ranks copies. */
int pe_imp_catalog_load(const char *root, const char *asset_id, uint32_t type, void **obj, char *why, size_t n);
/* Each copy of an asset on a disc image the catalog knows, best first: up to max, the count
 * (0: none on a known disc), or -1 if the asset isn't in the catalog as that type. */
typedef struct PeImpDiscSource { char disc_file[PE_IMP_PATH_MAX], path[128]; } PeImpDiscSource;
int pe_imp_catalog_disc_sources(const char *root, const char *asset_id, uint32_t type,
                                PeImpDiscSource *out, int max, char *why, size_t n);
/* Asset types outside the core (model, animation, sound, song, image set) are registered by the
 * part of the build that owns them, so the store names none of them: its schema version (stored
 * with the catalog; a type no part registered isn't stored), how an extracted folder loads, how an
 * object is freed (NULL: free()), and, for a type with several copies of one asset, which copy
 * wins (prefer: 1 if b beats a) and when to stop looking (complete). */
typedef struct PeImpTypeOps {
    uint32_t type;
    unsigned version;
    int (*load_folder)(const char *folder, void **out, char *why, size_t n);
    void (*free_obj)(void *obj);
    int (*prefer)(const void *a, const void *b);
    int (*complete)(const void *best);
} PeImpTypeOps;
/* 0, or -1 if refused (a second, different registration of a type). Registering again is fine. */
int pe_imp_add_type(const PeImpTypeOps *ops);
/* Lookups keep the catalog they read, per thread, until its file changes; a thread that's done
 * looking things up (a worker about to end) lets its copy go. */
void pe_imp_catalog_release(void);
/* A game's catalog entries, sorted by ID; *out is malloc'd (free it). */
typedef struct PeImpAsset {
    char id[PE_IMP_ID_MAX], name[PE_IMP_NAME_MAX], type[16], tags[64];
    char sha256[65], platform[16], path[128];               /* its first copy */
} PeImpAsset;
int pe_imp_catalog_assets(const char *root, const char *game, PeImpAsset **out);
/* Changes whenever this run writes a catalog (a scan): for a list kept of what was imported. */
unsigned pe_imp_catalog_changes(void);

/* ---- packs (format 1, as the Wardrobe loads them today) ----
 * <packs>/<game>-local/: pack.json and LICENSE (written once), characters/<name>.<game>/ with
 * character.json (name, group, tier and where it came from) and the builder's files. `folder`
 * receives that character folder's path. */
int pe_imp_pack_character(const char *packs, const PeImpAsset *a, const char *builder,
                          char *folder, size_t fn, char *why, size_t n);
/* That folder's path alone, nothing created (tag: a variant's, or NULL). -1: a bad asset ID, or too long. */
int pe_imp_pack_folder(const char *packs, const PeImpAsset *a, const char *tag, char *folder, size_t fn);
/* The same for a variant (PeImpTarget.variant_tag, variant_name; NULL: as above). */
int pe_imp_pack_character_as(const char *packs, const PeImpAsset *a, const char *builder, const char *tag,
                             const char *label, char *folder, size_t fn, char *why, size_t n);

#endif
