#ifndef PE_FONTS_ADAPTER_H
#define PE_FONTS_ADAPTER_H

/* Pluggable game adapter contract for pe_fonts (game-agnostic core -> adapters/<PE_FONTS_GAME>/). */
#include "pe_fonts_sheet.h"

typedef struct PeFontsHost {
    const char *game_id;
    void (*init)(const char *mod_id, const PeFontSheet *(*active_sheet_fn)(void));
    void (*apply_live)(const PeFontSheet *sheet);   /* NULL: restore game's original font */
    void (*shutdown)(void);
} PeFontsHost;

void pe_fonts_host_register(const PeFontsHost *host);
void pe_fonts_host_register_builtin(void);   /* provided by adapters/<PE_FONTS_GAME>/ */
const PeFontsHost *pe_fonts_host(void);

#endif
