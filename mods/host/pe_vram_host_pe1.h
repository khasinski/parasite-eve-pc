#ifndef PE_VRAM_HOST_PE1_H
#define PE_VRAM_HOST_PE1_H

/* PE1's "game_vram" service (pe_vram_api.h): the ledger (pe_vram_ledger.h) told of every image
 * the game loads (PE_HOOK_TIM_UPLOAD, PE_HOOK_VRAM_UPLOAD), of battles, rooms and sessions; clashes
 * and each battle's map go to the log. */

void pe_vram_host_pe1_install(void);
void pe_vram_host_pe1_shutdown(void);

#endif
