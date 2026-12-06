/* Compile the production writer after the engine's RECT, including on Windows. */
#include <stdint.h>
#include <stdio.h>
typedef struct { short x, y, w, h; } RECT;
#define PE_IMP_PATH_MAX 4096
typedef struct { uint8_t *b; uint32_t n; } PeImpBuf;
typedef struct { PeImpBuf model, texture, day[8], rooms, meta; } PeSkinOut;
#include "../mods/pe_wardrobe/pe_skin_write_files.h"
void pe_skin_header_compile_test(void) { RECT rect = {0}; (void)rect; }
