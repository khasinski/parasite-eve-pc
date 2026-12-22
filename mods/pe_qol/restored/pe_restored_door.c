/* Shared doorway sparkle cue for cut-content restoration modules under pe_qol/restored/. Untextured
 * triangles only: it needs no VRAM. */
#include "pe_restored.h"

#include <stdint.h>

#include "pe1/geom_state.h"
#include "pe1/gte.h"
#include "pe1/psyq_gpu.h"
#include "pe1/render_camera.h"
#include "pe1/render_matrix_slot.h"
#include "pe1/render_prim.h"

enum { SPARKLE_OT_BUCKET = 3 };

static RenderColorTrianglePacket s_sparkle[2][2];
static unsigned s_tick;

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

void pe_restored_door_sparkle(const PeRestoredDoor *door, void *ordering, int slot) {
    const GteMatrix *view = g_ViewMatrixSlot.value;
    RenderNativeTag *ot = (RenderNativeTag *)ordering;
    int sx = 0, sy = 0;
    if (!door || !ot || !view || (unsigned)slot >= 2u) return;
    if (g_GeomScroll.state.position.groupSelect != 0) return;

    ++s_tick;
    if (project_pt(view, door->x, door->y, door->z, &sx, &sy) && sx >= 8 && sx < 312 && sy >= 8 && sy < 216) {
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
