/* Decoded menu pictures (pe_re_pics.h). */
#include "pe_re_pics.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp_pictures.h"

void pe_re_pics_clear(PeRePics *p) {
    for (int i = 0; i < PE_RE_PICS_MAX; i++) free(p->pic[i].rgba);
    free(p->record);
    memset(p, 0, sizeof *p);
}

void pe_re_pics_keep(PeRePics *p, int a, int b) {
    for (int i = 0; i < PE_RE_PICS_MAX; i++)
        if (i != a && i != b) free(p->pic[i].rgba), p->pic[i].rgba = NULL;
}

const uint8_t *pe_re_pics_get(PeRePics *p, const char *store, const char *asset, int index, unsigned *w, unsigned *h) {
    if (!store || !store[0] || !asset || !asset[0] || index < 0 || index >= PE_RE_PICS_MAX) return NULL;
    if (strcmp(p->asset, asset)) {
        pe_re_pics_clear(p);
        if (snprintf(p->asset, sizeof p->asset, "%s", asset) >= (int)sizeof p->asset) return NULL;
        if (pe_imp_catalog_pictures(store, asset, &p->record, NULL, 0)) p->record = NULL;
    }
    if (!p->record || p->pic[index].bad) return NULL;
    if (!p->pic[index].rgba) {
        uint32_t size = 0;
        unsigned pw = 0, ph = 0;
        const uint8_t *tim = pe_imp_picture_tim(p->record, (uint32_t)index, &size);
        uint8_t *rgba = tim ? pe_imp_tim_decode(tim, size, &pw, &ph) : NULL;
        if (!rgba) { p->pic[index].bad = 1; return NULL; }
        p->pic[index].rgba = rgba, p->pic[index].w = (uint16_t)pw, p->pic[index].h = (uint16_t)ph;
    }
    if (w) *w = p->pic[index].w;
    if (h) *h = p->pic[index].h;
    return p->pic[index].rgba;
}
