#ifndef PE_TEX_HOST_PE1_H
#define PE_TEX_HOST_PE1_H

/* PE1 host adapter for the shared texture memory manager (pe_tex_mgr.h).
 * Publishes the "texture_memory" v1 service, registers PE1's reserved VRAM regions for bank-0
 * fallback, and forwards room/battle/load lifecycle events. */

void pe_tex_host_pe1_install(void);
void pe_tex_host_pe1_shutdown(void);

#endif
