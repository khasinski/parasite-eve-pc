#ifndef PE_IMP_INTERNAL_H
#define PE_IMP_INTERNAL_H
/* Shared between the importer core's own files; not for mods. */
#include "pe_imp.h"
#include "pe_imp_json.h"

void pe_imp_rename(const char *game, const char *proposed, const char **id, const char **name);
void pe_imp_registry_reset(void);           /* tests */
int pe_imp_mkdirs(const char *path);        /* every missing folder along `path` */
/* Probe at most the first 64 sectors of an STR file without reading the full movie:
 * sets *has_video (1 if an STR video sector is present) and a deterministic 64-hex key in sha_out. */
int pe_imp_disc_probe_str(PeImpDisc *d, int i, int *has_video, char sha_out[65], char *why, size_t n);
/* Fast O(1) content fingerprint for large disc files (>256 KB, e.g. raw XA voice archives):
 * returns 1 with a deterministic 64-hex SHA-256 in sha_out without reading the whole file,
 * 0 if the file is small/ROFS and should use full-file SHA-256, or -1 on I/O error. */
int pe_imp_disc_fingerprint(PeImpDisc *d, int i, int xa_mode, char sha_out[65], char *why, size_t n);

typedef struct {
    uint32_t lba;
    uint32_t sectors;
    int is_raw;      /* 1: 2352-byte raw BIN (video + XA), 0: 2048-byte cooked ISO (video only) */
} PeImpDiscStrInfo;

/* Inspect an STR file on a disc image (fails for PC rofs folders). */
int pe_imp_disc_str_info(PeImpDisc *d, int i, PeImpDiscStrInfo *out, char *why, size_t n);
/* Read one sector at `rel_sector` (0..info->sectors-1) of an STR file.
 * Sets *is_audio = 1 and fills xa_record[PE_IMP_XA_RECORD] for Mode 2 Form 2 audio sectors,
 * or *is_audio = 0 and fills video_sector[2048] otherwise. */
int pe_imp_disc_read_str_sector(PeImpDisc *d, const PeImpDiscStrInfo *info, uint32_t rel_sector,
                                int *is_audio, uint8_t video_sector[2048],
                                uint8_t xa_record[PE_IMP_XA_RECORD], char *why, size_t n);

/* Internal movie-stream constructors used by pe_imp_store.c. */
PeImpMovieStream *pe_imp_movie_stream_from_disc(PeImpDisc *disc, const PeImpDiscStrInfo *info,
                                                uint32_t start_sector, uint32_t last_number,
                                                unsigned xa_file, unsigned xa_channel,
                                                char *why, size_t n);
PeImpMovieStream *pe_imp_movie_stream_from_movie(PeImpMovie *movie,
                                                 uint32_t start_sector, uint32_t last_number,
                                                 unsigned xa_file, unsigned xa_channel,
                                                 char *why, size_t n);

/* 1 when pe_imp_emit takes `s` as an asset's ID (without its "<game>:"): lower case, with a '/' */
int pe_imp_asset_id_ok(const char *s);

#endif
