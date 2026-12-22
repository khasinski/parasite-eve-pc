#ifndef PE_HD_HOST_H
#define PE_HD_HOST_H
/* The desktop host's side of HD packs (pe_hd_pack.h): where packs are found, reading their pictures,
 * and dumping originals for pack makers. Uses SDL; game-neutral.
 *
 * Packs are found in, best first by each pack's priority:
 *   PE_HD_PACKS   folders, separated by ';' (and ':' outside Windows); each a pack or a folder of packs
 *   hd-packs/     beside the preferences (pe_mod_path)
 * PE_HD_DUMP=<folder> writes each original picture a game shows, once, as
 * <folder>/<game>/<kind>/<key>.png: the names a pack uses, and what tools/hd_pack_map.py matches
 * another program's HD pictures against. */
#include <stdint.h>

#include "pe_hd_pack.h"
#include "pe_image.h"

const PeHdFs *pe_hd_host_fs(void);
/* Open the packs (again), log what was found: the number serving something. */
int pe_hd_host_open(void);
/* Open the packs once, on first use. */
void pe_hd_host_ensure(void);
/* A pack's picture as RGBA32 (PNG, BMP, and WebP where the build has it): 0 and *out (free out->rgba),
 * or -1 and why. Pictures over 8192 pixels a side are refused. */
int pe_hd_host_load(const char *path, PeImage *out, char *why, size_t n);
/* Dump mode's folder, or NULL when off. */
const char *pe_hd_host_dump_dir(void);
/* Write an original (RGBA32, w x h) for dump mode if not written yet: 1 written, 0 already there or
 * dump mode off, -1 failed. */
int pe_hd_host_dump(const char *game, PeHdKind kind, const char *key, const uint8_t *rgba, int w, int h);

#endif
