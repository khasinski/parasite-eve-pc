/* Scene objects for the host: the shared part (the list, surface cells, the model cache) and each
 * game's rules. RE-Play's own code; RE2's rules follow what OM.C Om_trans and MIZU_SYS.C do. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_re_objects.h"
#include "pe_re_scd.h"
#include "pe_re_game_pack.h"

/* ---- shared ---- */

const PeReObjectRules *pe_re_object_rules(const char *game) {
    const PeReGamePack *pack = pe_re_game_pack(game);
    return pack ? pack->objects : NULL;
}

int pe_re_objects_build(PeReSession *s, PeReObjectFrame *f) {
    if (!f) return 0;
    f->count = f->pieces = 0;
    const PeReObjectRules *rules = s && s->game ? pe_re_object_rules(s->game->game) : NULL;
    if (!rules || !rules->build) return 0;
    rules->build(s, f);
    return 1;
}

void pe_re_objects_rotation(int rx, int ry, int rz, int32_t m[3][3]) {
    const double k = acos(-1.0) / 2048.0;
    const double sx = sin(rx * k), cx = cos(rx * k), sy = sin(ry * k), cy = cos(ry * k);
    const double sz = sin(rz * k), cz = cos(rz * k);
    const double r[3][3] = {
        {cz * cy, -sz * cy, sy},
        {sz * cx + cz * sy * sx, cz * cx - sz * sy * sx, -cy * sx},
        {sz * sx - cz * sy * cx, cz * sx + sz * sy * cx, cy * cx}
    };
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) m[i][j] = (int32_t)lround(r[i][j] * 4096.0);
}

int pe_re_surface_cells(const PeImpModel *model, int cell, PeReSurfaceCells *out) {
    if (!model || !out || cell <= 0) return -1;
    out->faces = 0, out->cols = out->rows = 0;
    int any = 0;
    for (uint32_t b = 0; b < model->parts; b++) {
        const PeImpPart *part = &model->part[b];
        const int32_t *at = b < model->bones && model->pos ? model->pos[b] : NULL;
        for (int quad = 0; quad < 2; quad++) {
            const PeImpFace *faces = quad ? part->quad : part->tri;
            const uint32_t count = quad ? part->quads : part->tris;
            for (uint32_t j = 0; j < count; j++) {
                const unsigned f = out->faces;
                if (f >= PE_RE_SURFACE_FACES) return any ? 0 : -1;
                out->faces++;
                out->quad[f] = (uint8_t)quad;
                out->col[f] = out->row[f] = -1;
                if (!quad) continue;
                double x = 0, z = 0;
                for (int k = 0; k < 4; k++) x += faces[j].v[k][0], z += faces[j].v[k][2];
                x = x / 4 + (at ? at[0] : 0), z = z / 4 + (at ? at[2] : 0);
                if (x < 0 || z < 0) continue;
                const int c = (int)(x / cell), r = (int)(z / cell);
                if (c > 255 || r > 255) continue;
                out->col[f] = (int16_t)c, out->row[f] = (int16_t)r, any = 1;
                if (c + 1 > out->cols) out->cols = (uint16_t)(c + 1);
                if (r + 1 > out->rows) out->rows = (uint16_t)(r + 1);
            }
        }
    }
    return any ? 0 : -1;
}

int pe_re_surface_face(const PeReSurfaceCells *c, int col, int row) {
    for (unsigned f = 0; c && f < c->faces; f++)
        if (c->col[f] == col && c->row[f] == row) return (int)f;
    return -1;
}

/* The surfaces read this room: a few at most (RE2's rooms have one or two pools). */
static PeReSurfaceCells s_cells[4];

/* The rows of the models whose colours swap this room */
static PeReModelRows s_rows[8];

/* The picture fingerprints of the room's models, read when a texture change could spread */
typedef struct {
    char asset[PE_IMP_ID_MAX];
    uint8_t read;
    uint64_t print;
} PePicture;
static PePicture s_pics[32];

void pe_re_objects_reset(void) {
    memset(s_cells, 0, sizeof s_cells);
    memset(s_rows, 0, sizeof s_rows);
    memset(s_pics, 0, sizeof s_pics);
}

static PePicture *picture_slot(const char *asset) {
    PePicture *slot = NULL;
    for (size_t i = 0; i < sizeof s_pics / sizeof *s_pics; i++) {
        if (s_pics[i].read && !strcmp(s_pics[i].asset, asset)) return &s_pics[i];
        if (!slot && !s_pics[i].read) slot = &s_pics[i];
    }
    if (!slot) slot = &s_pics[0];                           /* full: the oldest goes */
    memset(slot, 0, sizeof *slot);
    snprintf(slot->asset, sizeof slot->asset, "%s", asset);
    return slot;
}

static uint64_t fnv(uint64_t h, const void *data, size_t n) {
    const uint8_t *p = data;
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 0x100000001B3ull;
    return h;
}

uint64_t pe_re_objects_picture(const char *store, const char *asset) {
    if (!store || !asset || !asset[0]) return 0;
    PePicture *p = picture_slot(asset);
    if (p->read) return p->print;
    p->read = 1;
    PeImpModel model;
    char why[160];
    memset(&model, 0, sizeof model);
    if (pe_imp_catalog_model(store, asset, &model, why, sizeof why)) return 0;
    uint64_t h = 0xCBF29CE484222325ull;
    const uint32_t size[3] = {model.w, model.h, model.pal_rows};
    h = fnv(h, size, sizeof size);
    if (model.image) h = fnv(h, model.image, (size_t)model.w * model.h);
    if (model.pal) h = fnv(h, model.pal, sizeof *model.pal * model.pal_rows);
    pe_imp_model_free(&model);
    p->print = h ? h : 1;
    return p->print;
}

void pe_re_objects_picture_keep(const char *asset, uint64_t print) {
    if (!asset || !asset[0]) return;
    PePicture *p = picture_slot(asset);
    p->read = 1, p->print = print;
}

static PeReModelRows *rows_slot(const char *asset) {
    PeReModelRows *slot = NULL;
    for (size_t i = 0; i < sizeof s_rows / sizeof *s_rows; i++) {
        if (s_rows[i].read && !strcmp(s_rows[i].asset, asset)) return &s_rows[i];
        if (!slot && !s_rows[i].read) slot = &s_rows[i];
    }
    if (!slot) slot = &s_rows[0];                           /* full: the oldest goes */
    memset(slot, 0, sizeof *slot);
    snprintf(slot->asset, sizeof slot->asset, "%s", asset);
    return slot;
}

const PeReModelRows *pe_re_objects_model_rows(const char *store, const char *asset) {
    if (!store || !asset || !asset[0]) return NULL;
    PeReModelRows *r = rows_slot(asset);
    if (r->read) return r->ok ? r : NULL;
    r->read = 1, r->first_tri = r->first_quad = -1;
    PeImpModel model;
    char why[160];
    memset(&model, 0, sizeof model);
    if (pe_imp_catalog_model(store, asset, &model, why, sizeof why)) return NULL;
    unsigned lowest = ~0u;                                  /* a host counts rows from the lowest any face uses */
    for (uint32_t b = 0; b < model.parts; b++)
        for (int quad = 0; quad < 2; quad++) {
            const PeImpFace *faces = quad ? model.part[b].quad : model.part[b].tri;
            const uint32_t count = quad ? model.part[b].quads : model.part[b].tris;
            for (uint32_t j = 0; j < count; j++)
                if ((unsigned)(faces[j].clut >> 6) < lowest) lowest = faces[j].clut >> 6;
        }
    for (uint32_t b = 0; b < model.parts; b++)
        for (int quad = 0; quad < 2; quad++) {
            const PeImpFace *faces = quad ? model.part[b].quad : model.part[b].tri;
            const uint32_t count = quad ? model.part[b].quads : model.part[b].tris;
            int16_t *first = quad ? &r->first_quad : &r->first_tri;
            if (count && *first < 0) {
                *first = (int16_t)((faces[0].clut >> 6) - lowest);
                *(quad ? &r->first_quad_x : &r->first_tri_x) = (uint8_t)(faces[0].clut & 0x3F);
            }
        }
    pe_imp_model_free(&model);
    r->ok = 1;
    return r;
}

void pe_re_objects_model_rows_keep(const PeReModelRows *r) {
    if (!r || !r->asset[0]) return;
    PeReModelRows *slot = rows_slot(r->asset);
    *slot = *r;
    slot->read = 1, slot->ok = 1;
}

const PeReSurfaceCells *pe_re_objects_surface(const char *store, const char *asset, int cell) {
    if (!store || !asset || !asset[0]) return NULL;
    PeReSurfaceCells *slot = NULL;
    for (size_t i = 0; i < sizeof s_cells / sizeof *s_cells; i++) {
        if (s_cells[i].read && !strcmp(s_cells[i].asset, asset)) return s_cells[i].ok ? &s_cells[i] : NULL;
        if (!slot && !s_cells[i].read) slot = &s_cells[i];
    }
    if (!slot) slot = &s_cells[0];                          /* full: the oldest goes */
    memset(slot, 0, sizeof *slot);
    snprintf(slot->asset, sizeof slot->asset, "%s", asset);
    slot->read = 1;
    PeImpModel model;
    char why[160];
    memset(&model, 0, sizeof model);
    if (!pe_imp_catalog_model(store, asset, &model, why, sizeof why)) {
        slot->ok = pe_re_surface_cells(&model, cell, slot) == 0;
        pe_imp_model_free(&model);
    }
    return slot->ok ? slot : NULL;
}

void pe_re_objects_surface_keep(const PeReSurfaceCells *c) {
    if (!c || !c->asset[0]) return;
    PeReSurfaceCells *slot = NULL;
    for (size_t i = 0; i < sizeof s_cells / sizeof *s_cells && !slot; i++)
        if (!s_cells[i].read || !strcmp(s_cells[i].asset, c->asset)) slot = &s_cells[i];
    if (!slot) slot = &s_cells[0];
    *slot = *c;
    slot->read = 1, slot->ok = 1;
}

