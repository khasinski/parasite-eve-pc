/* Draws a decoded model into a picture. See pe_model_view.h. The pose follows the game's hierarchy
 * walk (Render_TransformVertices: commands are part indices, -1 push, -2 pop; part 0 takes the root
 * translation, the others their bone length along z; angles are YXZ, 4096 a turn), as the decomp
 * bridge's renderer does (render_models.py: pose, render). */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "pe_model_view.h"

#define PE_TURN   4096.0f
#define PE_STACK  32
#define PE_MARGIN 0.92f          /* the share of the picture the model fills */

typedef struct { float r[3][3], t[3]; } PeMat;

static void pe_mul(const float a[3][3], const float b[3][3], float out[3][3]) {
    int i, j;
    for (i = 0; i < 3; ++i)
        for (j = 0; j < 3; ++j) out[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j];
}

static void pe_apply(const float r[3][3], const float v[3], float out[3]) {
    int i;
    for (i = 0; i < 3; ++i) out[i] = r[i][0] * v[0] + r[i][1] * v[1] + r[i][2] * v[2];
}

static void pe_rot_yxz(const uint16_t a[3], float out[3][3]) {
    const float x = a[0] * 6.2831853f / PE_TURN, y = a[1] * 6.2831853f / PE_TURN, z = a[2] * 6.2831853f / PE_TURN;
    const float cx = cosf(x), sx = sinf(x), cy = cosf(y), sy = sinf(y), cz = cosf(z), sz = sinf(z);
    const float ry[3][3] = {{cy, 0, sy}, {0, 1, 0}, {-sy, 0, cy}};
    const float rx[3][3] = {{1, 0, 0}, {0, cx, -sx}, {0, sx, cx}};
    const float rz[3][3] = {{cz, -sz, 0}, {sz, cz, 0}, {0, 0, 1}};
    float t[3][3];
    pe_mul(ry, rx, t);
    pe_mul(t, rz, out);
}

/* Which vertices belong to parts the game draws (all of them if a model marks none visible). */
static void pe_shown(const PeModel *m, uint8_t *shown) {
    int p, i, any = 0;
    memset(shown, 0, (size_t)m->verts);
    for (p = 0; p < m->parts; ++p) any |= m->part[p].visible;
    for (p = 0; p < m->parts; ++p) {
        const int start = m->part[p].vertex_start, end = start + m->part[p].vertex_count;
        if (any && !m->part[p].visible) continue;
        for (i = start; i < end && i < m->verts; ++i) shown[i] = 1;
    }
}

/* Reusable scratch buffers so steady-state preview rendering does zero heap allocations. */
static PeMat *s_pose_mat;
static uint16_t (*s_pose_ang)[3];
static int s_pose_parts_cap;

static float (*s_view_world)[3];
static uint8_t *s_view_shown;
static int s_view_verts_cap;

typedef struct { float x, y, z; } PeScreen;
static PeScreen *s_view_scr;
static float *s_view_depth;
static size_t s_view_depth_cap;

static int ensure_pose_scratch(int parts) {
    if (parts <= 0) return 1;
    if (parts <= s_pose_parts_cap) return 1;
    {
        PeMat *nm = realloc(s_pose_mat, (size_t)parts * sizeof *nm);
        uint16_t (*na)[3] = realloc(s_pose_ang, (size_t)parts * sizeof *na);
        if (!nm || !na) {
            if (nm) s_pose_mat = nm;
            if (na) s_pose_ang = na;
            return 0;
        }
        s_pose_mat = nm;
        s_pose_ang = na;
        s_pose_parts_cap = parts;
    }
    return 1;
}

static int ensure_vert_scratch(int verts) {
    if (verts <= 0) return 1;
    if (verts <= s_view_verts_cap) return 1;
    {
        float (*nw)[3] = realloc(s_view_world, (size_t)verts * sizeof *nw);
        PeScreen *ns = realloc(s_view_scr, (size_t)verts * sizeof *ns);
        uint8_t *nsh = realloc(s_view_shown, (size_t)verts);
        if (!nw || !ns || !nsh) {
            if (nw) s_view_world = nw;
            if (ns) s_view_scr = ns;
            if (nsh) s_view_shown = nsh;
            return 0;
        }
        s_view_world = nw;
        s_view_scr = ns;
        s_view_shown = nsh;
        s_view_verts_cap = verts;
    }
    return 1;
}

static int ensure_depth_scratch(size_t pixels) {
    if (pixels <= s_view_depth_cap) return 1;
    {
        float *nd = realloc(s_view_depth, pixels * sizeof *nd);
        if (!nd) return 0;
        s_view_depth = nd;
        s_view_depth_cap = pixels;
    }
    return 1;
}

/* Every vertex's position for `frame` of animation `anim` (0 = the idle), into world (m->verts
 * entries). In place: another animation's root keeps the idle's first-frame x and z, so walks and
 * lunges play on the spot and stay inside the fit (which is the idle's); height still moves. */
static void pe_pose(const PeModel *m, int anim, int frame, int in_place, float (*world)[3]) {
    static const PeMat ident = {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, {0, 0, 0}};
    PeMat stack[PE_STACK], cur = ident;
    int tr[3], depth = 0, i, p;
    if (!ensure_pose_scratch(m->parts)) {
        memset(world, 0, (size_t)m->verts * sizeof *world);
        return;
    }
    memset(s_pose_ang, 0, (size_t)m->parts * sizeof *s_pose_ang);
    for (p = 0; p < m->parts; ++p) s_pose_mat[p] = ident;
    if (in_place && anim > 0 && anim < pe_model_anim_count(m)) {
        int idle[3];
        pe_model_frame(m, 0, idle, s_pose_ang);
        pe_model_frame_of(m, anim, frame, tr, s_pose_ang);
        tr[0] = idle[0];
        tr[2] = idle[2];
    } else {
        pe_model_frame_of(m, anim, frame, tr, s_pose_ang);
    }
    for (i = 0; i < m->commands; ++i) {
        const int c = m->command[i];
        if (c == -1) { if (depth < PE_STACK) stack[depth++] = cur; continue; }
        if (c == -2) { if (depth > 0) cur = stack[--depth]; continue; }
        if (c < 0 || c >= m->parts) continue;
        {
            float r[3][3], v[3], moved[3];
            PeMat next;
            pe_rot_yxz(s_pose_ang[c], r);
            pe_mul(cur.r, r, next.r);
            v[0] = c == 0 ? (float)tr[0] : 0.0f;
            v[1] = c == 0 ? (float)tr[1] : 0.0f;
            v[2] = c == 0 ? (float)tr[2] : (float)m->part[c].offset_z;
            pe_apply(cur.r, v, moved);
            for (p = 0; p < 3; ++p) next.t[p] = moved[p] + cur.t[p];
            s_pose_mat[c] = cur = next;
        }
    }
    for (i = 0; i < m->verts; ++i) world[i][0] = world[i][1] = world[i][2] = 0.0f;
    for (p = 0; p < m->parts; ++p) {
        const int start = m->part[p].vertex_start, end = start + m->part[p].vertex_count;
        for (i = start; i < end && i < m->verts; ++i) {
            const float v[3] = {m->vert[i][0], m->vert[i][1], m->vert[i][2]};
            float out[3];
            pe_apply(s_pose_mat[p].r, v, out);
            world[i][0] = out[0] + s_pose_mat[p].t[0];
            world[i][1] = out[1] + s_pose_mat[p].t[1];
            world[i][2] = out[2] + s_pose_mat[p].t[2];
        }
    }
}

/* A held object (a gun) is stored as the hand holds it: hanging at Aya's side, it stands upright,
 * muzzle down, and turning about the vertical axis never shows it side on. When its longest extent is
 * the height, lay it level with its grip down: its height goes to x (side on at the stage's front
 * view, which looks along z) and the level axis its grip sticks out along goes down; its thickness
 * goes to z. The grip's axis is the wider level one, and its end is told from the barrel's by
 * height: at the two ends of that axis, the barrel's end (slide and barrel) is the taller. */
static int pe_lay_held(const float (*world)[3], const uint8_t *shown, int n, float lay[3][3]) {
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f}, span[2][2];
    int i, k, t, g, end;   /* t: its thinnest level axis; g: the other, the grip's */
    for (i = 0; i < n; ++i)
        if (shown[i])
            for (k = 0; k < 3; ++k) {
                if (world[i][k] < lo[k]) lo[k] = world[i][k];
                if (world[i][k] > hi[k]) hi[k] = world[i][k];
            }
    if (hi[1] - lo[1] <= hi[0] - lo[0] || hi[1] - lo[1] <= hi[2] - lo[2]) return 0;   /* lies already */
    t = hi[0] - lo[0] <= hi[2] - lo[2] ? 0 : 2;
    g = 2 - t;
    for (end = 0; end < 2; ++end) span[end][0] = 1e30f, span[end][1] = -1e30f;
    for (i = 0; i < n; ++i) {                            /* heights at each end (its outer quarter) */
        const float f = (world[i][g] - lo[g]) / (hi[g] - lo[g] > 0 ? hi[g] - lo[g] : 1);
        if (!shown[i] || (f > 0.25f && f < 0.75f)) continue;
        end = f >= 0.75f;
        if (world[i][1] < span[end][0]) span[end][0] = world[i][1];
        if (world[i][1] > span[end][1]) span[end][1] = world[i][1];
    }
    {   /* s: the grip's end along g (+1 the high end). Grip end -> +y (down, PS1); +y -> -s along g. */
        const float s = span[1][1] - span[1][0] < span[0][1] - span[0][0] ? 1.0f : -1.0f;
        memset(lay, 0, 9 * sizeof **lay);
        lay[1][g] = s;                                   /* down: the grip */
        lay[0][1] = -s;                                  /* across: its length */
        lay[2][t] = t == 0 ? -1.0f : 1.0f;                   /* depth: its thickness (a rotation, not a mirror) */
    }
    return 1;
}

static void pe_apply_lay(const PeViewFit *fit, float (*world)[3], int n) {
    int i;
    if (!fit->laid) return;
    for (i = 0; i < n; ++i) {
        const float v[3] = {world[i][0], world[i][1], world[i][2]};
        pe_apply(fit->lay, v, world[i]);
    }
}

int pe_model_fit(const PeModel *m, PeViewFit *fit) {
    float x0 = 1e30f, x1 = -1e30f, z0 = 1e30f, z1 = -1e30f;
    int i;
    memset(fit, 0, sizeof *fit);
    if (!m || m->verts <= 0) return 0;
    if (!ensure_vert_scratch(m->verts)) return 0;
    pe_pose(m, 0, 0, 0, s_view_world);
    pe_shown(m, s_view_shown);
    if (m->held) {
        fit->laid = pe_lay_held((const float (*)[3])s_view_world, s_view_shown, m->verts, fit->lay);
        pe_apply_lay(fit, s_view_world, m->verts);
    }
    fit->y0 = 1e30f;
    fit->y1 = -1e30f;
    for (i = 0; i < m->verts; ++i) {
        if (!s_view_shown[i]) continue;
        if (s_view_world[i][0] < x0) x0 = s_view_world[i][0];
        if (s_view_world[i][0] > x1) x1 = s_view_world[i][0];
        if (s_view_world[i][2] < z0) z0 = s_view_world[i][2];
        if (s_view_world[i][2] > z1) z1 = s_view_world[i][2];
        if (s_view_world[i][1] < fit->y0) fit->y0 = s_view_world[i][1];
        if (s_view_world[i][1] > fit->y1) fit->y1 = s_view_world[i][1];
    }
    fit->cx = (x0 + x1) / 2;
    fit->cz = (z0 + z1) / 2;
    for (i = 0; i < m->verts; ++i) {
        const float dx = s_view_world[i][0] - fit->cx, dz = s_view_world[i][2] - fit->cz, d = sqrtf(dx * dx + dz * dz);
        if (s_view_shown[i] && d > fit->radius) fit->radius = d;
    }
    if (fit->radius <= 0) fit->radius = 1;
    if (fit->y1 <= fit->y0) fit->y1 = fit->y0 + 1;
    return 1;
}

/* A texel from the model's private VRAM, as the GPU reads it (4-, 8- or 16-bit pages). 0: see-through. */
static uint16_t pe_texel(const PeModel *m, uint16_t page, uint16_t clut, unsigned u, unsigned v) {
    const unsigned px = (page & 15u) * 64u, py = ((page >> 4) & 1u) * 256u, bpp = (page >> 7) & 3u;
    const unsigned cx = (clut & 63u) * 16u, cy = (clut >> 6) & 511u;
    const unsigned row = ((py + v) & 511u) * 1024u;
    if (bpp == 0) {
        const unsigned w = m->vram[row + ((px + u / 4) & 1023u)], idx = (w >> ((u & 3u) * 4u)) & 15u;
        return m->vram[cy * 1024u + ((cx + idx) & 1023u)];
    }
    if (bpp == 1) {
        const unsigned w = m->vram[row + ((px + u / 2) & 1023u)], idx = (w >> ((u & 1u) * 8u)) & 255u;
        return m->vram[cy * 1024u + ((cx + idx) & 1023u)];
    }
    return m->vram[row + ((px + u) & 1023u)];
}

/* Cutout-safe bilinear sample inside the 256x256 texture page: opaque neighbors only so
 * transparent (0) texels never bleed black halos into hair or alpha cutouts. */
static void pe_sample_filtered(const PeModel *m, uint16_t page, uint16_t clut,
                               float fu, float ft, uint8_t rgb[3]) {
    const int u0 = ((int)floorf(fu)) & 255, t0 = ((int)floorf(ft)) & 255;
    const int u1 = u0 < 255 ? u0 + 1 : 255, t1 = t0 < 255 ? t0 + 1 : 255;
    const float du = fu - floorf(fu), dt = ft - floorf(ft);
    const unsigned us[4] = {(unsigned)u0, (unsigned)u1, (unsigned)u0, (unsigned)u1};
    const unsigned ts[4] = {(unsigned)t0, (unsigned)t0, (unsigned)t1, (unsigned)t1};
    const float ws[4] = {(1.0f - du) * (1.0f - dt), du * (1.0f - dt),
                         (1.0f - du) * dt,          du * dt};
    float r = 0, g = 0, b = 0, wsum = 0;
    int k;
    for (k = 0; k < 4; ++k) {
        const uint16_t col = pe_texel(m, page, clut, us[k], ts[k]);
        if (!col) continue;
        r += (float)((col & 31u) << 3) * ws[k];
        g += (float)(((col >> 5) & 31u) << 3) * ws[k];
        b += (float)(((col >> 10) & 31u) << 3) * ws[k];
        wsum += ws[k];
    }
    if (wsum > 0.0f) {
        rgb[0] = (uint8_t)(r / wsum);
        rgb[1] = (uint8_t)(g / wsum);
        rgb[2] = (uint8_t)(b / wsum);
    }
}

static void pe_triangle(const PeModel *m, const PeModelFace *f, const int idx[3], const PeScreen *s,
                        const float (*world)[3], const PeView *v, PeImage *out, float *depth) {
    const PeScreen a = s[f->v[idx[0]]], b = s[f->v[idx[1]]], c = s[f->v[idx[2]]];
    const float den = (b.y - c.y) * (a.x - c.x) + (c.x - b.x) * (a.y - c.y);
    int x0, x1, y0, y1, x, y;
    uint8_t shade = 160;
    if (!isfinite(den) || fabsf(den) < 1e-6f) return;
    if (!isfinite(a.x) || !isfinite(a.y) || !isfinite(a.z) || !isfinite(b.x) || !isfinite(b.y) ||
        !isfinite(b.z) || !isfinite(c.x) || !isfinite(c.y) || !isfinite(c.z)) return;
    {   /* clip in float first: a far-off corner must not overflow the int conversion */
        const float lx = fmaxf(fminf(a.x, fminf(b.x, c.x)), -1.0f), hx = fminf(fmaxf(a.x, fmaxf(b.x, c.x)), (float)out->w);
        const float ly = fmaxf(fminf(a.y, fminf(b.y, c.y)), -1.0f), hy = fminf(fmaxf(a.y, fmaxf(b.y, c.y)), (float)out->h);
        if (lx > hx || ly > hy) return;
        x0 = (int)floorf(lx); x1 = (int)ceilf(hx);
        y0 = (int)floorf(ly); y1 = (int)ceilf(hy);
    }
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > out->w - 1) x1 = out->w - 1;
    if (y1 > out->h - 1) y1 = out->h - 1;
    if (!f->textured && !v->silhouette) {                 /* untextured faces: grey by their facing */
        const float *wa = world[f->v[idx[0]]], *wb = world[f->v[idx[1]]], *wc = world[f->v[idx[2]]];
        const float ux = wb[0] - wa[0], uy = wb[1] - wa[1], uz = wb[2] - wa[2];
        const float vx = wc[0] - wa[0], vy = wc[1] - wa[1], vz = wc[2] - wa[2];
        const float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
        const float len = sqrtf(nx * nx + ny * ny + nz * nz);
        shade = (uint8_t)(80 + (len > 0 ? 150 * fabsf(nx) / len : 0));
    }
    for (y = y0; y <= y1; ++y)
        for (x = x0; x <= x1; ++x) {
            const float fx = x + 0.5f, fy = y + 0.5f;
            const float l1 = ((b.y - c.y) * (fx - c.x) + (c.x - b.x) * (fy - c.y)) / den;
            const float l2 = ((c.y - a.y) * (fx - c.x) + (a.x - c.x) * (fy - c.y)) / den;
            const float l3 = 1 - l1 - l2, z = l1 * a.z + l2 * b.z + l3 * c.z;
            uint8_t *px = out->rgba + 4 * ((size_t)y * out->w + x);
            if (l1 < 0 || l2 < 0 || l3 < 0 || z >= depth[(size_t)y * out->w + x]) continue;
            if (f->textured) {
                const float fu = l1 * f->u[idx[0]] + l2 * f->u[idx[1]] + l3 * f->u[idx[2]];
                const float ft = l1 * f->t[idx[0]] + l2 * f->t[idx[1]] + l3 * f->t[idx[2]];
                const unsigned u = (unsigned)fu & 255u;
                const unsigned t = (unsigned)ft & 255u;
                const uint16_t col = pe_texel(m, f->tpage, f->clut, u, t);
                if (!col) continue;                       /* see-through texel */
                if (v->silhouette) {
                    px[0] = (uint8_t)(v->silhouette_rgb >> 16); px[1] = (uint8_t)(v->silhouette_rgb >> 8); px[2] = (uint8_t)v->silhouette_rgb;
                } else if (v->filtering) {
                    pe_sample_filtered(m, f->tpage, f->clut, fu, ft, px);
                } else {
                    px[0] = (uint8_t)((col & 31u) << 3); px[1] = (uint8_t)(((col >> 5) & 31u) << 3); px[2] = (uint8_t)(((col >> 10) & 31u) << 3);
                }
            } else if (v->silhouette) {
                px[0] = (uint8_t)(v->silhouette_rgb >> 16); px[1] = (uint8_t)(v->silhouette_rgb >> 8); px[2] = (uint8_t)v->silhouette_rgb;
            } else {
                px[0] = px[1] = px[2] = shade;
            }
            px[3] = 255;
            depth[(size_t)y * out->w + x] = z;
        }
}

int pe_model_render(const PeModel *m, const PeViewFit *fit, const PeView *v, PeImage *out) {
    static const int first[3] = {0, 1, 2}, second[3] = {1, 3, 2};   /* a quad is two triangles */
    float scale, cy, cyaw, syaw;
    const int frames = m && v ? pe_model_frames_of(m, v->anim) : 1;
    int i;
    if (!m || !fit || !v || !out || !out->rgba || v->w <= 0 || v->h <= 0) return 0;
    out->w = v->w;
    out->h = v->h;
    memset(out->rgba, 0, (size_t)v->w * v->h * 4);
    if (!ensure_vert_scratch(m->verts) || !ensure_depth_scratch((size_t)v->w * v->h)) return 0;
    for (i = 0; i < v->w * v->h; ++i) s_view_depth[i] = 1e30f;
    pe_pose(m, v->anim, ((v->frame % frames) + frames) % frames, v->in_place, s_view_world);
    pe_apply_lay(fit, s_view_world, m->verts);
    pe_shown(m, s_view_shown);
    scale = fminf(PE_MARGIN * v->w / (2 * fit->radius), PE_MARGIN * v->h / (fit->y1 - fit->y0));
    cy = (fit->y0 + fit->y1) / 2;
    cyaw = cosf(v->yaw * 6.2831853f / PE_TURN);
    syaw = sinf(v->yaw * 6.2831853f / PE_TURN);
    for (i = 0; i < m->verts; ++i) {                      /* turn about the axis; seen from the side */
        const float x = s_view_world[i][0] - fit->cx, z = s_view_world[i][2] - fit->cz;
        const float xr = x * cyaw + z * syaw, zr = -x * syaw + z * cyaw;
        s_view_scr[i].x = v->w / 2.0f + zr * scale;
        s_view_scr[i].y = v->h / 2.0f + (s_view_world[i][1] - cy) * scale;   /* PS1 y points down */
        s_view_scr[i].z = -xr;
    }
    for (i = 0; i < m->faces; ++i) {
        const PeModelFace *f = &m->face[i];
        if (!s_view_shown[f->v[0]] || !s_view_shown[f->v[1]] || !s_view_shown[f->v[2]] || (f->quad && !s_view_shown[f->v[3]])) continue;
        pe_triangle(m, f, first, s_view_scr, (const float (*)[3])s_view_world, v, out, s_view_depth);
        if (f->quad) pe_triangle(m, f, second, s_view_scr, (const float (*)[3])s_view_world, v, out, s_view_depth);
    }
    return 1;
}
