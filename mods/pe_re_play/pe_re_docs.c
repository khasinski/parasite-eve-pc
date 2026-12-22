/* Readable files (pe_re_docs.h). */
#include "pe_re_docs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_bytes.h"
#include "pe_imp_pictures.h"

/* RE2 keeps a document's first page twice: once with the cover, once among the pages. */
static int same_picture(const PeImpRoomLogic *l, uint32_t a, uint32_t b) {
    uint32_t na = 0, nb = 0;
    const uint8_t *pa = pe_imp_picture_tim(l, a, &na), *pb = pe_imp_picture_tim(l, b, &nb);
    return pa && pb && na == nb && !memcmp(pa, pb, na);
}

int pe_re_docs_read(PeReDocs *d, const char *store, const char *game) {
    memset(d, 0, sizeof *d);
    PeImpRoomLogic *l = NULL;
    char asset[PE_RE_DOC_ASSET];
    if (!store || !store[0] || !game || snprintf(asset, sizeof asset, "%s:files/all", game) >= (int)sizeof asset ||
        pe_imp_catalog_pictures(store, asset, &l, NULL, 0) || !l) return 0;
    uint32_t n = 0, bytes = 0;
    const uint8_t *docs = pe_imp_logic_section(l, PE_IMP_PICTURE_DOCS, &n, &bytes);
    for (uint32_t i = 0; docs && i < n && 8 * (i + 1) <= bytes && d->count < PE_RE_DOCS_MAX; i++) {
        const uint8_t *e = docs + 8 * i;
        const uint32_t cover = pe_le16(e), pictures = pe_le16(e + 2), item = pe_le16(e + 4);
        if (!item || pictures < 2) continue;
        const uint32_t skip = pictures > 2 && same_picture(l, cover + 1, cover + 2) ? 2 : 1;
        d->doc[d->count++] = (PeReDoc){(uint16_t)item, (uint16_t)cover, (uint16_t)(cover + skip), (uint16_t)(pictures - skip)};
    }
    free(l);
    if (d->count) memcpy(d->asset, asset, sizeof asset);
    return d->count;
}

const PeReDoc *pe_re_docs_find(const PeReDocs *d, uint16_t item) {
    for (int i = 0; d && item && i < d->count; i++) if (d->doc[i].item == item) return &d->doc[i];
    return NULL;
}
