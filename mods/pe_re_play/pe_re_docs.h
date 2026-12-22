#ifndef PE_RE_DOCS_H
#define PE_RE_DOCS_H
/* The source game's readable files (documents): which imported pictures are each one's cover and pages,
 * read from the "<game>:files/all" record's own list (DOCS, pe_imp_pictures.h). Host-free. */
#include <stdint.h>

#define PE_RE_DOCS_MAX 64
#define PE_RE_DOC_ASSET 32

typedef struct {
    uint16_t item;                             /* its item number */
    uint16_t cover, first, pages;              /* pictures: the cover, page 0, how many pages follow each other from there */
} PeReDoc;

typedef struct {
    char asset[PE_RE_DOC_ASSET];               /* the record; empty: none imported */
    int count;
    PeReDoc doc[PE_RE_DOCS_MAX];
} PeReDocs;

/* The documents of `game` in the import folder `store`. How many; 0 when they aren't imported. */
int pe_re_docs_read(PeReDocs *d, const char *store, const char *game);
const PeReDoc *pe_re_docs_find(const PeReDocs *d, uint16_t item);

/* An open document, for a frame. */
typedef struct {
    uint8_t on;
    uint16_t item, cover, text;                /* pictures: the cover and this page */
    uint16_t page, pages;                      /* from 0; how many can be read now */
    char asset[PE_RE_DOC_ASSET];
} PeReDocView;

#endif
