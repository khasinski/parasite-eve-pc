/* Scene objects for the host: the shared part (the list, surface cells, the model cache) and each
 * game's rules. RE-Play's own code; RE2's rules follow what OM.C Om_trans and MIZU_SYS.C do. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_re_objects.h"
#include "pe_re_scd.h"

/* ---- shared ---- */

static const PeReObjectRules *const k_rules[] = {&pe_re_objects_re2_rules};

const PeReObjectRules *pe_re_object_rules(const char *game) {
    for (size_t i = 0; game && i < sizeof k_rules / sizeof *k_rules; i++)
        if (!strcmp(game, k_rules[i]->game)) return k_rules[i];
    return NULL;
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

static void hide_face(PeReSceneObject *o, unsigned face) {
    if (face < PE_RE_SCENE_OBJECT_FACES) o->face_hidden[face / 32] |= 1u << (face % 32);
}

/* ---- Resident Evil 2 ---- */

enum {
    RE2_OBJECTS = 32,                 /* works 18-49: Obj_model_set's G.Ob_model */
    RE2_OBJECT_WORK = 18,
    RE2_OM_ENABLED = 0x0001,          /* Be_flg: placed */
    RE2_OM_ALWAYS = 0x0010,           /* Be_flg: drawn whichever camera shows */
    RE2_ATTR_BLEND = 0x0002,          /* Attribute bit 1: Toumei, half see-through */
    RE2_ATTR_UNLIT = 0x0010,          /* Attribute 0x10: drawn _lno, no light on it */
    RE2_ID_WATER = 1,                 /* Id 1: a water surface (Mizu_trans) */
    RE2_ID_RAISED = 2,                /* Id 2: drawn and lit 900 above its place, and parts the water */
    RE2_CELL = 1800,                  /* a water cell, 0x708 */
    RE2_DIV_PIECES = 13               /* pieces a parted cell is drawn as (Div_prim_coord's rows) */
};

/* A cell's middle in the room as Mizu_trans walks a water surface's cells to test each against the
 * shown camera's area: from the object's own place (not its parent's), half a cell in, one cell a step;
 * the quarter its y turn falls in decides which way columns and rows run in the room. */
static void re2_cell_middle(const int16_t *w, int col, int row, int *x, int *z) {
    const unsigned quarter = ((unsigned)(uint16_t)w[PE_RE_MEMBER_CDIR_Y] & 0xFFFu) >> 10;
    const int sx = quarter <= 1 ? 1 : -1, sz = quarter == 0 || quarter == 3 ? 1 : -1;
    const int along = RE2_CELL / 2 + col * RE2_CELL, across = RE2_CELL / 2 + row * RE2_CELL;
    if (quarter & 1) {                                     /* rows run along x, columns along z */
        *x = w[PE_RE_MEMBER_POS_X] + sx * across;
        *z = w[PE_RE_MEMBER_POS_Z] + sz * along;
    } else {
        *x = w[PE_RE_MEMBER_POS_X] + sx * along;
        *z = w[PE_RE_MEMBER_POS_Z] + sz * across;
    }
}

/* Mizu_div_main for one body at (ax, az): the cell of water object `o` (its surface `c`, its own y turn
 * `dir`) the body stands on, if that cell shows now and none has parted it this frame, is drawn as the
 * 13 pieces of the player's executable's Div_prim_coord, 100 units to a step, instead of whole. */
static void re2_part_cell(PeReObjectFrame *f, int index, const PeReSurfaceCells *c, int dir, int ax, int az,
                          const PeReExeTables *t, unsigned *parted, unsigned max) {
    PeReSceneObject *o = &f->object[index];
    if (*parted >= max) return;
    /* the body's place on the surface: from the surface's place, turned back by its y turn (only the
     * low 16 bits of each, as the game keeps them), in 4096ths as the GTE multiplies */
    const int dx = (int16_t)(ax - o->pos[0]), dz = (int16_t)(az - o->pos[2]);
    const double a = -dir * (acos(-1.0) / 2048.0);
    const long cs = lround(cos(a) * 4096.0), sn = lround(sin(a) * 4096.0);
    const long lx = (cs * dx + sn * dz) >> 12, lz = (-sn * dx + cs * dz) >> 12;
    if (lx < 0 || lz < 0 || lx > (long)c->cols * RE2_CELL - 1 || lz > (long)c->rows * RE2_CELL - 1) return;
    const int col = (int)(lx / RE2_CELL), row = (int)(lz / RE2_CELL);
    const int face = pe_re_surface_face(c, col, row);
    if (face < 0 || !c->quad[face] || pe_re_scene_face_hidden(o, (unsigned)face)) return;
    if (f->pieces + RE2_DIV_PIECES > PE_RE_SURFACE_PIECES_MAX) return;
    (*parted)++;
    hide_face(o, (unsigned)face);
    for (int i = 0; i < RE2_DIV_PIECES; i++) {
        const uint8_t *d = t->div_coord[i];
        PeReSurfacePiece *p = &f->piece[f->pieces++];
        memset(p, 0, sizeof *p);
        p->object = (uint16_t)index, p->face = (uint16_t)face;
        for (int k = 0; k < 4; k++) {
            p->v[k][0] = (int16_t)(col * RE2_CELL + d[2 * k] * 100);
            p->v[k][2] = (int16_t)(row * RE2_CELL + d[2 * k + 1] * 100);
            p->uv[k][0] = (uint8_t)(d[2 * k] * 127 / 18);  /* Mizu_div_set: x across the page's 127 */
            p->uv[k][1] = (uint8_t)(d[2 * k + 1] * 7);     /* and 7 rows to a step down */
        }
        p->rgb[0] = p->rgb[1] = p->rgb[2] = 128;
        p->blend = 1;                                      /* its pieces are the GPU's half see-through quads */
    }
}

/* OM.C Tex_ctr's change, as the copy it makes each frame reads. A colour change copies 16 colours,
 * from VRAM x 16 * block on the row of the object's first quad (its first triangle with no quads),
 * over a row of its own that every face then uses: so only that object changes, and a block left of
 * where its palette starts on the row (or past the row's 256 colours) is in no picture of the model,
 * so that frame keeps its own colours. A texture change copies a 32-column, 64-row VRAM block of the
 * object's page (64 by 64 of RE2's 8-bit texels), four down then on to the right, over the page's
 * first block; that's VRAM every model on the page draws from, so it's passed on by re2_shared_pages.
 * A texture change from VRAM's own corner (step 0's first form) reads what the screen holds there, so
 * it isn't passed on. */
static void re2_look_change(PeReSession *s, int slot, PeReSceneObject *o) {
    unsigned block = 0;
    const int mode = pe_re_scd_color_frame(&s->run, slot, &block);
    if (mode == PE_RE_CC_COLOUR) {
        const PeReModelRows *r = pe_re_objects_model_rows(s->store, o->asset);
        const int quad = r && r->first_quad >= 0;
        const int row = r ? (quad ? r->first_quad : r->first_tri) : -1;
        const unsigned from = r ? (quad ? r->first_quad_x : r->first_tri_x) : 0;
        const unsigned blocks = s->run.looks.color_cycle[slot].num + 1u;
        if (row < 0 || block < from || block - from >= PE_RE_SWAP_BLOCKS) return;
        o->flags |= PE_RE_SOBJ_SWAP_COLOURS;
        o->swap_row = (uint8_t)row, o->swap_block = (uint8_t)(block - from);
        o->swap_blocks = (uint8_t)(blocks - from > PE_RE_SWAP_BLOCKS ? PE_RE_SWAP_BLOCKS : blocks - from);
    } else if (mode == PE_RE_CC_TEXTURE) {
        o->flags |= PE_RE_SOBJ_SWAP_TEXELS;
        o->tex_w = o->tex_h = 64;
        o->tex_du = (uint16_t)((block >> 2) * 64), o->tex_dv = (uint16_t)((block & 3) * 64);
    }
}

/* SCE0.C Sce_model_init gives a model the page of the one before it when both name the same picture,
 * so a texture change on one shows on every model of that run, drawn or not, changing or not. The
 * runs are taken from the models' pictures (the same picture twice in a row is taken to be one).
 * Each drawn object with no change of its own takes the first change in its run. */
static void re2_shared_pages(PeReSession *s, PeReObjectFrame *f) {
    char asset[RE2_OBJECTS][PE_IMP_ID_MAX];
    uint64_t print[RE2_OBJECTS];
    int changes = 0;
    for (int n = 0; n < RE2_OBJECTS; n++)
        if (pe_re_scd_color_frame(&s->run, RE2_OBJECT_WORK + n, NULL) == PE_RE_CC_TEXTURE) changes++;
    if (!changes) return;
    for (int n = 0; n < RE2_OBJECTS; n++) {
        snprintf(asset[n], sizeof asset[n], "%s:object/%x%02x-%u", s->game->game, (unsigned)s->stage + 1,
                 (unsigned)s->room, (unsigned)n);
        print[n] = pe_re_objects_picture(s->store, asset[n]);
    }
    for (int i = 0; i < f->count; i++) {
        PeReSceneObject *o = &f->object[i];
        const int n = o->key;
        if (n >= RE2_OBJECTS || !print[n] || (o->flags & PE_RE_SOBJ_SWAP_TEXELS)) continue;
        int first = n, last = n;
        while (first > 0 && print[first - 1] == print[n]) first--;
        while (last + 1 < RE2_OBJECTS && print[last + 1] == print[n]) last++;
        for (int m = first; m <= last; m++) {
            if (m == n) continue;
            PeReSceneObject from;
            memset(&from, 0, sizeof from);
            re2_look_change(s, RE2_OBJECT_WORK + m, &from);
            if (!(from.flags & PE_RE_SOBJ_SWAP_TEXELS)) continue;
            o->flags |= PE_RE_SOBJ_SWAP_TEXELS;
            o->tex_w = from.tex_w, o->tex_h = from.tex_h, o->tex_du = from.tex_du, o->tex_dv = from.tex_dv;
            break;
        }
    }
}

/* How far a bursting object's faces have moved off by `frame` (times the normal >> 10). RE2 reads the
 * distance for each of the 30 frames from a table of its own (MD_SUB.C Bomb_Parts_Sort, Bomb_tbl) that
 * RE-Play doesn't carry: this is RE-Play's own spread, quicker as it goes, about two metres at the end. */
static int32_t re2_burst_push(int frame) {
    if (frame < 0) frame = 0;
    return 4 * frame + frame * frame / 2;
}

static void re2_build(PeReSession *s, PeReObjectFrame *f) {
    const PeReScdRun *run = &s->run;
    const int camera = pe_re_session_picture_camera(s);
    int water[RE2_OBJECTS], waters = 0;
    for (int n = 0; n < RE2_OBJECTS && f->count < PE_RE_SCENE_OBJECTS_MAX; n++) {
        const int slot = RE2_OBJECT_WORK + n;
        const int16_t *w = run->works[slot];
        if (!(w[0] & RE2_OM_ENABLED)) continue;
        int burst_frame = 0;
        const PeRePartCommand *burst = pe_re_scd_object_bursting(run, n, &burst_frame);
        int x, y, z, rx, ry, rz;
        if (!pe_re_scd_world_rot(run, slot, &x, &y, &z, &rx, &ry, &rz)) continue;
        const int id = w[PE_RE_MEMBER_ID], attr = w[PE_RE2_MEMBER_ATTRIBUTE];
        if (id == RE2_ID_RAISED) y -= 900;
        /* Om_trans: a model is drawn while its place is in the shown camera's area, or always with Be_flg
         * 0x10; a water surface instead cell by cell */
        if (id != RE2_ID_WATER && !(w[0] & RE2_OM_ALWAYS) &&
            !pe_re_in_camera_area(s->logic, run, camera, x, z)) continue;
        PeReSceneObject *o = &f->object[f->count];
        memset(o, 0, sizeof *o);
        o->key = (uint16_t)n;
        snprintf(o->asset, sizeof o->asset, "%s:object/%x%02x-%u", s->game->game, (unsigned)s->stage + 1,
                 (unsigned)s->room, (unsigned)n);
        pe_re_objects_rotation(rx, ry, rz, o->rot);
        o->pos[0] = o->light_at[0] = x, o->pos[1] = o->light_at[1] = y, o->pos[2] = o->light_at[2] = z;
        o->rgb[0] = o->rgb[1] = o->rgb[2] = 128;           /* Om_init: Poly_rgb 0x808080 */
        if (attr & RE2_ATTR_BLEND) o->flags |= PE_RE_SOBJ_BLEND;
        if (attr & RE2_ATTR_UNLIT) o->flags |= PE_RE_SOBJ_UNLIT;
        re2_look_change(s, slot, o);
        if (burst && id != RE2_ID_WATER) {                 /* Om_trans: Parts.Be_flg & 8, Bomb_Parts_Sort */
            o->flags |= PE_RE_SOBJ_BURST | PE_RE_SOBJ_UNLIT;   /* each face at Poly_rgb, unlit */
            memcpy(o->burst_rgb, burst->rgb, sizeof o->burst_rgb);
            o->burst_frame = (uint8_t)burst_frame;
            o->burst_push = re2_burst_push(burst_frame);
        }
        if (id == RE2_ID_WATER) {
            const PeReSurfaceCells *c = pe_re_objects_surface(s->store, o->asset, RE2_CELL);
            if (!c) continue;                              /* not read: nothing to draw it by */
            o->flags |= PE_RE_SOBJ_SURFACE | PE_RE_SOBJ_UNLIT;   /* Mizu_trans draws its quads _lno */
            for (unsigned face = 0; face < c->faces; face++) {
                int cx, cz;
                if (!c->quad[face] || c->col[face] < 0) { hide_face(o, face); continue; }
                re2_cell_middle(w, c->col[face], c->row[face], &cx, &cz);
                if (!pe_re_in_camera_area(s->logic, run, camera, cx, cz)) hide_face(o, face);
            }
            water[waters++] = f->count;
        }
        f->count++;
    }
    re2_shared_pages(s, f);
    /* Mizu_div_ck after each surface is walked: the player, the partner while placed, each placed Id 2
     * object, each placed enemy, as many cells in the frame as Mizu_div_set allowed, over all surfaces */
    const unsigned max = run->looks.mizu_div;
    const PeReExeTables *t = max && waters ? pe_re_session_exe_tables(s) : NULL;
    if (!t || !t->have_div) return;
    unsigned parted = 0;
    for (int i = 0; i < waters; i++) {
        const int index = water[i];
        const PeReSceneObject *o = &f->object[index];
        const int16_t *ow = run->works[RE2_OBJECT_WORK + o->key];
        const PeReSurfaceCells *c = pe_re_objects_surface(s->store, o->asset, RE2_CELL);
        const int dir = ow[PE_RE_MEMBER_CDIR_Y];
        int bodies[2 + RE2_OBJECTS + PE_RE_ENEMIES_MAX], nb = 0;
        bodies[nb++] = 0;
        if (run->works[1][0] & 1) bodies[nb++] = 1;
        for (int n = 0; n < RE2_OBJECTS; n++)
            if ((run->works[RE2_OBJECT_WORK + n][0] & RE2_OM_ENABLED) &&
                run->works[RE2_OBJECT_WORK + n][PE_RE_MEMBER_ID] == RE2_ID_RAISED) bodies[nb++] = RE2_OBJECT_WORK + n;
        for (int e = 0; e < PE_RE_ENEMIES_MAX; e++)
            if (run->works[2 + e][0] & 1) bodies[nb++] = 2 + e;
        for (int b = 0; b < nb; b++) {
            const int16_t *bw = run->works[bodies[b]];
            re2_part_cell(f, index, c, dir, bw[PE_RE_MEMBER_POS_X], bw[PE_RE_MEMBER_POS_Z], t, &parted, max);
        }
    }
}

const PeReObjectRules pe_re_objects_re2_rules = {"re2", re2_build};
