#ifndef PE_TEX_HOST_PE1_H
#define PE_TEX_HOST_PE1_H

/* PE1's texture manager: PsyZ's extra texture banks behind the "texture_memory" service
 * (pe_tex_api.h), emptied as battles, rooms and sessions end. */

void pe_tex_host_pe1_install(void);
void pe_tex_host_pe1_shutdown(void);

#endif
