/* Optional exploration cues. Room data supplies only audited interactions. */
#include <stdint.h>

#include "pe_game.h"
#include "pe_hooks.h"
#include "pe_mod_host.h"
#include "pe_mod_menu.h"
#include "pe1/fixed_point.h"
#include "pe1/game_state.h"
#include "pe1/geom_state.h"
#include "pe1/pe_image.h"
#include "pe1/player_entity.h"
#include "pe1/psyq_gpu.h"
#include "pe1/render_camera.h"
#include "pe1/render_matrix_slot.h"
#include "pe1/render_prim.h"
#include "pe1/scene_dispatch.h"
#include "pe1/script_queue.h"
#include "pe1/textbox.h"

typedef enum { HIDDEN_ITEM, SECRET_ENTRANCE } SparkleKind;

typedef struct {
    int room, day;
    SparkleKind kind;
    GteShortVector anchor;
    int radius;
    unsigned pickup_word;
    u32 collected_mask;
    unsigned require_word;
    u32 require_mask;
} SparkleSpot;

#include "pe_hidden_sparkle_catalog.h"

enum { MAX_SPARKLES = 8, SPARKLE_LAYER = 3 };
static RenderColorTrianglePacket s_packets[2][MAX_SPARKLES][2];
static int s_hidden_items = 1, s_secret_entrances = 1;
static unsigned s_frame;

static int within_reach(const SparkleSpot *spot, const FieldActor *aya) {
    const int64_t dx = Pe1Fixed_Integer(&aya->pos_x) - spot->anchor.x;
    const int dy = Pe1Fixed_Integer(&aya->pos_y) - spot->anchor.y;
    const int64_t dz = Pe1Fixed_Integer(&aya->pos_z) - spot->anchor.z;
    return dy >= -180 && dy <= 180 &&
           dx * dx + dz * dz <= (int64_t)spot->radius * spot->radius;
}

static void draw_sparkle(RenderColorTrianglePacket *packets, RenderNativeTag *layer,
                         int x, int y, SparkleKind kind, unsigned tick) {
    const int period = kind == SECRET_ENTRANCE ? 90 : 65;
    const int phase = (int)(tick % (unsigned)period);
    if (phase >= 24) return;
    const int pulse = phase <= 12 ? phase : 24 - phase;
    const int reach = 2 + pulse / (kind == SECRET_ENTRANCE ? 6 : 4);
    const unsigned light = (unsigned)(100 + pulse * 8);
    const RenderPacketColor color = {.bytes = {(u8)light, (u8)light,
        (u8)(kind == SECRET_ENTRANCE ? light : light - 28), 0x20}};
    packets[0] = (RenderColorTrianglePacket){.tag.length = 4, .color = color,
        .x0 = x, .y0 = y - reach, .x1 = x - 1, .y1 = y + reach,
        .x2 = x + 1, .y2 = y + reach};
    packets[1] = (RenderColorTrianglePacket){.tag.length = 4, .color = color,
        .x0 = x - reach, .y0 = y, .x1 = x + reach, .y1 = y - 1,
        .x2 = x + reach, .y2 = y + 1};
    AddPrim(layer, &packets[0]);
    AddPrim(layer, &packets[1]);
}

static int draw_field_sparkles(void *context, void *user) {
    const PeHookFieldForeground *frame = context;
    const FieldActor *aya = g_PlayerEntity;
    (void)user;
    if ((!s_hidden_items && !s_secret_entrances) || PE_JAPAN || !aya || !frame || !frame->ordering ||
        (unsigned)frame->slot >= 2 || !pe_game_loaded() || !pe_free_field() ||
        pe_in_battle() || g_TextboxDrawnThisFrame || g_SceneDispatchCur != g_SceneDispatchToken)
        return 0;

    const int room = pe_room_number();
    const int day = g_GameState.current_story_day;
    const GteMatrix *view = g_ViewMatrixSlot.value;
    if (!view) return 0;
    ++s_frame;
    unsigned count = 0;
    for (unsigned i = 0; s_spots[i].room >= 0 && count < MAX_SPARKLES; ++i) {
        const SparkleSpot *spot = &s_spots[i];
        if (spot->room != room || spot->day != day ||
            !(spot->kind == SECRET_ENTRANCE ? s_secret_entrances : s_hidden_items) ||
            !within_reach(spot, aya) ||
            (spot->require_mask && (g_ScriptVariableBank[spot->require_word] & spot->require_mask) != spot->require_mask) ||
            (spot->collected_mask && (g_ScriptVariableBank[spot->pickup_word] & spot->collected_mask)))
            continue;
        int screen, perspective, flags;
        SetRotMatrix(view);
        SetTransMatrix(view);
        Render_SetGteScreenOffset();
        const long depth = RotTransPers(&spot->anchor, &screen, &perspective, &flags);
        Render_ResetGteScreenOffset();
        const int x = (s16)screen, y = (s16)((u32)screen >> 16);
        if (depth <= 0 || flags < 0 || x < 6 || x >= 314 || y < 6 || y >= 218)
            continue;
        draw_sparkle(s_packets[frame->slot][count++],
                     (RenderNativeTag *)frame->ordering + SPARKLE_LAYER,
                     x, y, spot->kind, s_frame + 13u * i);
    }
    return 0;
}

void pe_hidden_sparkles_register(const char *mod_id) {
    pe_menu_begin(PE_MENU_PAGE);
    pe_menu_page("QoL", "Optional exploration assists.", 45);
    pe_menu_register_toggle("QoL", "Hidden Item Sparkles",
        "Show a small glint near verified concealed pickups.", &s_hidden_items, NULL);
    pe_menu_register_toggle("QoL", "Secret Entrance Shine",
        "Show a small glint near verified concealed passages.", &s_secret_entrances, NULL);
    pe_hook_add(PE_HOOK_FIELD_FOREGROUND, draw_field_sparkles, NULL, PE_PRIORITY_NORMAL, mod_id);
}
