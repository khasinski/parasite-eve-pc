#ifndef PE_SRC_FF7_H
#define PE_SRC_FF7_H
#include "pe_imp.h"
#include "pe_imp_rig.h"

/* FF7's LZS: *out is malloc'd. 0, or -1 when the data isn't LZS (or decompresses past 2 MiB). */
int ff7_lzs(const uint8_t *data, uint32_t size, uint8_t **out, uint32_t *out_size);
extern const PeImpReader g_ff7_instruments_ps1, g_ff7_field_music_ps1, g_ff7_cue_music_ps1;
int pe_src_ff7_world_init(void);   /* world/: music readers, RE-Play only */
/* People (pe_src_ff7_model.c): a battle model (ENEMY6/<name>.LZS, after LZS) or a field model
 * (FIELD/<name>.BCX, after LZS) read into RE2's human skeleton, posed at frame 0. 0; -2 when the file
 * isn't a person's model this reads (another kind of file, or a skeleton not mapped yet); -1 when
 * it is one but broken. A reason in `why` for both. */
int ff7_battle_parse(const uint8_t *data, uint32_t size, PeImpModel *m, char *why, size_t n);
/* tdb: FIELD.TDB after LZS (NULL: the eyes and mouth in colour); face: ff7_field_face(path) */
int ff7_field_parse(const uint8_t *data, uint32_t size, const uint8_t *tdb, uint32_t tdb_size, int face, PeImpModel *m,
                    char *why, size_t n);
int ff7_field_face(const char *path);
extern const PeImpReader g_ff7_battle_ps1, g_ff7_field_ps1;
extern const PeImpRig g_ff7_human_rig;
extern const char g_ff7_naming[];

#endif
