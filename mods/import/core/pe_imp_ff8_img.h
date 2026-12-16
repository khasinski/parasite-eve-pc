#ifndef PE_IMP_FF8_IMG_H
#define PE_IMP_FF8_IMG_H
/* Final Fantasy VIII PS1 monolithic disc archive (FF8DISC1.IMG .. FF8DISC4.IMG).
 * Indexes playable battle character and weapon models from the battle overlay's LBA table as virtual
 * disc files ("FF8/BATTLE/D0C000.DAT" .. "D10C001.DAT", weapons "D0W000.DAT" .. "D10W000.DAT") so
 * pe_imp_disc_read() streams individual models without ever loading the ~635 MB IMG file into memory. */
#include <stdint.h>

struct PeImpDisc;
typedef int (*PeImpDiscAddFileFn)(struct PeImpDisc *d, const char *name, uint32_t lba, uint32_t size);

/* If `d` contains an FF8DISC?.IMG file, append its virtual battle model entries via `add_file`.
 * Non-FF8 discs or unrecognized layouts are silently ignored (returns 0). */
int pe_imp_ff8_img_expand(struct PeImpDisc *d, PeImpDiscAddFileFn add_file);

#endif
