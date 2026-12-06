/* 15-bit RGB5551 NYPD riveted steel armory door texture + 3D-projected POLY_FT4 renderer.
 * Uploads to spare VRAM (960, 448) on room load (zero CLUT/palette conflict) and links into
 * ordering-table bucket 4094 (immediately in front of the background wall, strictly behind Aya). */
#include "pe_precinct_door.h"

#include <stdint.h>

#include "pe1/geom_state.h"
#include "pe1/gte.h"
#include "pe1/psyq_gpu.h"
#include "pe1/render_camera.h"
#include "pe1/render_matrix_slot.h"
#include "pe1/render_prim.h"

enum {
    DOOR_W = 48,
    DOOR_H = 64,
    DOOR_VRAM_X = 960,
    DOOR_VRAM_Y = 448,
    DOOR_OT_BUCKET = 4094,
    SPARKLE_OT_BUCKET = 3
};

static uint16_t s_door_tex[DOOR_W * DOOR_H];
static RenderTexturedQuad s_door_quad[2];
static RenderColorTrianglePacket s_sparkle[2][2];
static unsigned s_tick;

static uint16_t rgb15(unsigned r, unsigned g, unsigned b) {
    uint16_t c = (uint16_t)(((r >> 3) & 31u) | (((g >> 3) & 31u) << 5) | (((b >> 3) & 31u) << 10));
    return c ? c : 1u; /* never 0x0000 (transparent) for solid pixels */
}

/* Generate an authentic dim purple-gray NYPD steel armory door matched to M052/M108 lighting:
 * heavy steel frame, recessed upper/lower panels, rivets, brushed handle, and a status LED. */
static void build_door_texture(int day3_alert) {
    int y, x;
    for (y = 0; y < DOOR_H; ++y) {
        for (x = 0; x < DOOR_W; ++x) {
            /* Subtle top-down ambient falloff matching Wayne's Weapons Storage lighting */
            int shade = 100 - (y * 28) / DOOR_H;
            unsigned r = (unsigned)(68 * shade / 100);
            unsigned g = (unsigned)(66 * shade / 100);
            unsigned b = (unsigned)(78 * shade / 100);

            /* Outer heavy steel door frame (3 px border) */
            if (x < 3 || x >= DOOR_W - 3 || y < 3) {
                r = (unsigned)(40 * shade / 100);
                g = (unsigned)(38 * shade / 100);
                b = (unsigned)(48 * shade / 100);
            } else if (x == 3 || x == DOOR_W - 4 || y == 3) {
                /* Inner bevel highlight */
                r = (unsigned)(92 * shade / 100);
                g = (unsigned)(90 * shade / 100);
                b = (unsigned)(106 * shade / 100);
            } else {
                /* Upper and lower recessed steel panels */
                int in_upper = (x >= 8 && x < DOOR_W - 8 && y >= 8 && y < 28);
                int in_lower = (x >= 8 && x < DOOR_W - 8 && y >= 36 && y < 58);
                if (in_upper || in_lower) {
                    int edge_tl = (x == 8 || y == 8 || y == 36);
                    int edge_br = (x == DOOR_W - 9 || y == 27 || y == 57);
                    if (edge_tl) {
                        r = (unsigned)(46 * shade / 100);
                        g = (unsigned)(44 * shade / 100);
                        b = (unsigned)(54 * shade / 100);
                    } else if (edge_br) {
                        r = (unsigned)(88 * shade / 100);
                        g = (unsigned)(86 * shade / 100);
                        b = (unsigned)(100 * shade / 100);
                    } else {
                        r = (unsigned)(58 * shade / 100);
                        g = (unsigned)(56 * shade / 100);
                        b = (unsigned)(68 * shade / 100);
                    }
                }
                /* Subtle NYPD TTU plaque bar across the upper panel */
                if (x >= 14 && x < DOOR_W - 14 && y >= 15 && y < 21) {
                    r = 110; g = 104; b = 82;
                    if (y == 17 || y == 18) { r = 148; g = 138; b = 102; }
                }
                /* Door handle & lock plate on the right side */
                if (x >= DOOR_W - 10 && x < DOOR_W - 5 && y >= 31 && y < 37) {
                    r = 128; g = 126; b = 136;
                    if (y == 33 && x >= DOOR_W - 9) { r = 170; g = 166; b = 178; }
                }
                /* Status LED above handle: cool blue-green on Days 1-2, amber-red on Day 3 */
                if (x >= DOOR_W - 8 && x < DOOR_W - 6 && y >= 27 && y < 29) {
                    if (day3_alert) { r = 232; g = 72; b = 48; }
                    else { r = 72; g = 186; b = 160; }
                }
            }
            s_door_tex[y * DOOR_W + x] = rgb15(r, g, b);
        }
    }
}

void pe_precinct_door_upload(int day3_alert) {
    RECT rc;
    build_door_texture(day3_alert);
    rc.x = DOOR_VRAM_X;
    rc.y = DOOR_VRAM_Y;
    rc.w = DOOR_W;
    rc.h = DOOR_H;
    LoadImage(&rc, s_door_tex);
}

static int project_pt(const GteMatrix *view, int x, int y, int z, int *sx, int *sy) {
    GteShortVector v;
    int screen = 0, perspective = 0, flags = 0;
    long depth;
    v.x = (s16)x;
    v.y = (s16)y;
    v.z = (s16)z;
    v.pad = 0;
    SetRotMatrix(view);
    SetTransMatrix(view);
    Render_SetGteScreenOffset();
    depth = RotTransPers(&v, &screen, &perspective, &flags);
    Render_ResetGteScreenOffset();
    *sx = (s16)screen;
    *sy = (s16)((u32)screen >> 16);
    return depth > 0 && flags >= 0;
}

void pe_precinct_door_draw(const PePrecinctDoor *door, void *ordering, int slot,
                           int draw_door, int draw_sparkle, int day3_alert) {
    const GteMatrix *view = g_ViewMatrixSlot.value;
    RenderNativeTag *ot = (RenderNativeTag *)ordering;
    int x0, y0, x1, y1, x2, y2, x3, y3;
    (void)day3_alert;
    if (!door || !ot || !view || (unsigned)slot >= 2u) return;
    /* Only draw on View 0 (Wayne's counter camera) */
    if (g_GeomScroll.state.position.groupSelect != 0) return;

    ++s_tick;

    if (draw_door &&
        project_pt(view, door->wall_x0, door->wall_y_top, door->wall_z0, &x0, &y0) &&
        project_pt(view, door->wall_x1, door->wall_y_top, door->wall_z1, &x1, &y1) &&
        project_pt(view, door->wall_x0, door->wall_y_bot, door->wall_z0, &x2, &y2) &&
        project_pt(view, door->wall_x1, door->wall_y_bot, door->wall_z1, &x3, &y3)) {
        RenderTexturedQuad *q = &s_door_quad[slot];
        const u8 u_base = (u8)(DOOR_VRAM_X & 63);
        const u8 v_base = (u8)(DOOR_VRAM_Y & 255);
        const u16 tpage = (u16)((2u << 7) | (((unsigned)DOOR_VRAM_Y / 256u) << 4) | ((unsigned)DOOR_VRAM_X / 64u));
        q->tag.length = 9;
        q->color.bytes.r = 0x80;
        q->color.bytes.g = 0x80;
        q->color.bytes.b = 0x80;
        q->color.bytes.code = 0x2C; /* POLY_FT4, opaque */
        q->x0 = (u16)x0; q->y0 = (u16)y0; q->u0 = u_base;                 q->v0 = v_base;                 q->clut = 0;
        q->x1 = (u16)x1; q->y1 = (u16)y1; q->u1 = (u8)(u_base + DOOR_W - 1); q->v1 = v_base;              q->tpage = tpage;
        q->x2 = (u16)x2; q->y2 = (u16)y2; q->u2 = u_base;                 q->v2 = (u8)(v_base + DOOR_H - 1); q->pad2 = 0;
        q->x3 = (u16)x3; q->y3 = (u16)y3; q->u3 = (u8)(u_base + DOOR_W - 1); q->v3 = (u8)(v_base + DOOR_H - 1); q->pad3 = 0;
        AddPrim(ot + DOOR_OT_BUCKET, q);
    }

    if (draw_sparkle) {
        int sx = 0, sy = 0;
        const int mx = (door->wall_x0 + door->wall_x1) / 2;
        const int my = (door->wall_y_top + door->wall_y_bot) / 2;
        const int mz = (door->wall_z0 + door->wall_z1) / 2;
        if (project_pt(view, mx, my, mz, &sx, &sy) && sx >= 8 && sx < 312 && sy >= 8 && sy < 216) {
            const int phase = (int)(s_tick % 90u);
            if (phase < 24) {
                const int pulse = phase <= 12 ? phase : 24 - phase;
                const int reach = 2 + pulse / 5;
                const unsigned light = (unsigned)(110 + pulse * 8);
                RenderColorTrianglePacket *p = s_sparkle[slot];
                const RenderPacketColor col = {.bytes = {(u8)light, (u8)light, (u8)light, 0x20}};
                p[0] = (RenderColorTrianglePacket){
                    .tag.length = 4, .color = col,
                    .x0 = sx, .y0 = sy - reach, .x1 = sx - 1, .y1 = sy + reach, .x2 = sx + 1, .y2 = sy + reach
                };
                p[1] = (RenderColorTrianglePacket){
                    .tag.length = 4, .color = col,
                    .x0 = sx - reach, .y0 = sy, .x1 = sx + reach, .y1 = sy - 1, .x2 = sx + reach, .y2 = sy + 1
                };
                AddPrim(ot + SPARKLE_OT_BUCKET, &p[0]);
                AddPrim(ot + SPARKLE_OT_BUCKET, &p[1]);
            }
        }
    }
}
