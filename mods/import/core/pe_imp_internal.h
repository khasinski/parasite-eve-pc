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

#endif
