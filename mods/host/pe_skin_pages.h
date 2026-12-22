#ifndef PE_SKIN_PAGES_H
#define PE_SKIN_PAGES_H
/* A player skin whose texture takes more than one 256 x 256 page, as the skins builder writes it and the
 * skin loader and the model viewer read it.
 *
 * Page 0 is in Aya's place, in texture.bin's TIMs as ever: the picture at (960,256), page 31, and its two
 * palette rows, 448 and 449. Page p has the same shape p places along: the picture at (960 - 64p, 256),
 * page 31 - p, and rows 448 + 2p and 449 + 2p. The faces of model.bin name those places; the first face is
 * always on page 0. They are a numbering, not room in video memory: the loader gives the pages places of
 * their own, and the viewer draws from a private memory.
 *
 * Pages 1 and up follow texture.bin's own data, each 64 x 256 halfwords then 2 x 256 colours, and the file
 * ends with "PEXT" and their number (u32). A file without that ending has one page. */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum { PE_SKIN_PAGES_MAX = 8, PE_SKIN_PAGE_HALFWORDS = 64 * 256, PE_SKIN_PAGE_COLOURS = 2 * 256,
       PE_SKIN_PAGE_BYTES = 2 * (PE_SKIN_PAGE_HALFWORDS + PE_SKIN_PAGE_COLOURS), PE_SKIN_PAGES_END = 8 };

/* How many pages the file has; 0 if its ending doesn't agree with its size. */
static inline int pe_skin_pages(const uint8_t *file, size_t size) {
    const uint8_t *end = file && size >= PE_SKIN_PAGES_END ? file + size - PE_SKIN_PAGES_END : NULL;
    uint32_t more;
    if (!end || memcmp(end, "PEXT", 4) != 0) return 1;
    more = (uint32_t)end[4] | (uint32_t)end[5] << 8 | (uint32_t)end[6] << 16 | (uint32_t)end[7] << 24;
    if (!more || more >= PE_SKIN_PAGES_MAX || size - PE_SKIN_PAGES_END < (size_t)more * PE_SKIN_PAGE_BYTES) return 0;
    return (int)more + 1;
}

/* Page `page` (1 and up) of a file of `pages`: its picture, then its colours (little-endian halfwords). */
static inline const uint8_t *pe_skin_page(const uint8_t *file, size_t size, int pages, int page) {
    return file + size - PE_SKIN_PAGES_END - (size_t)(pages - page) * PE_SKIN_PAGE_BYTES;
}
#endif
