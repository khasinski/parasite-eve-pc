#ifndef PE_SRC_FF8_H
#define PE_SRC_FF8_H
#include "pe_imp.h"
#include "pe_imp_rig.h"

extern const PeImpRig g_ff8_human_rig;
extern const PeImpReader g_ff8_battle_char_ps1;
extern const char g_ff8_naming[];

/* Parse one FF8 PS1 battle character .DAT (7-section or 10-section) into a 15-bone human PeImpModel. */
int ff8_battle_char_parse(const uint8_t *data, uint32_t size, PeImpModel *m, char *why, size_t n);

#endif
