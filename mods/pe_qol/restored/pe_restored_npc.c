/* Reusable cross-room 3D NPC loader & renderer for pe_qol/restored/ modules.
 *
 * Reads a donor NPC's model, idle animation, and TIM textures directly from the player's
 * mounted PE1 disc (g_CdImageVolumes[0..1], CUE/BIN or CHD), uploads only the NPC's own
 * VRAM pages (512 <= x < 960, never touching background or Aya's page 31), and renders
 * the actor in full 3D on PE_HOOK_FIELD_FOREGROUND using PE1's native Render_DrawEntity. */
#include "pe_restored.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "pe_mod_host.h"
#include "pe1/cdrom.h"
#include "pe1/entity_frame_update.h"
#include "pe1/geom_state.h"
#include "pe1/psyq_gpu.h"
#include "pe1/render_camera.h"
#include "pe1/render_object.h"
#include "pe1/render_setup.h"
#include "pe1/scene_room.h"

#define PE1_SECTOR      2048u
#define PE1_BLOB_MAX    (8u << 20)
#define NPC_PRIM_BYTES  (192u * 1024u)
#define PE1_PI          3.14159265358979323846

typedef struct NpcState {
    int active;
    PeRestoredNpcSpec spec;
    uint8_t *room_data;
    uint32_t room_data_size;
    u8 *prim_buf;
    RenderObjectEntity obj;
    RenderAnimationDataHeader *anim_data;
    s16 anim_frame;
    unsigned anim_tick;
} NpcState;

static NpcState s_npc;

static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int read_disc_run(int disc, uint64_t start, uint64_t sectors, uint8_t **out_buf, uint32_t *out_size) {
    PeDisc *d = (disc >= 1 && disc <= 2) ? g_CdImageVolumes[disc - 1] : NULL;
    PeDiscFile f;
    uint64_t off, bytes;
    uint8_t *buf;
    *out_buf = NULL;
    *out_size = 0;
    if (!d || !pe_disc_find(d, "\\PE.IMG;1", &f) || f.directory) return -1;
    bytes = sectors * PE1_SECTOR;
    if (!bytes || bytes > PE1_BLOB_MAX) return -1;
    off = start * PE1_SECTOR;
    if (off > f.size || bytes > f.size - off) return -1;
    buf = (uint8_t *)malloc((size_t)bytes);
    if (!buf) return -1;
    if (!pe_disc_read(d, &f, off, buf, (size_t)bytes)) {
        free(buf);
        return -1;
    }
    *out_buf = buf;
    *out_size = (uint32_t)bytes;
    return 0;
}

static void upload_npc_tim_rect(const uint8_t *b, uint32_t size,
                                uint32_t off, uint32_t rect_word, uint32_t src_word) {
    unsigned x = (rect_word >> 10) & 0x7FFu;
    unsigned y = rect_word >> 21;
    unsigned w = rect_word & 0x3FFu;
    unsigned h = src_word >> 24;
    RECT rc;
    if (h == 0) h = 256u;
    if (!w || off >= size || (uint64_t)w * h * 2u > size - off) return;
    /* Only upload NPC texture pages (512 <= x < 960) or NPC CLUT rows (y >= 450, x < 960).
     * Never overwrite room backgrounds (x < 512, y < 448) or Aya's player slot (x >= 960). */
    if (x >= 960u) return;
    if (x < 512u && y < 450u) return;
    rc.x = (s16)x;
    rc.y = (s16)y;
    rc.w = (s16)w;
    rc.h = (s16)h;
    LoadImage(&rc, (void *)(b + off));
}

static void upload_npc_tim_blob(const uint8_t *b, uint32_t size) {
    uint32_t dir, desc, at, count, i;
    if (!b || size < 8) return;
    dir = rd32(b + 4);
    if (dir > size || size - dir < 0x2Cu) return;
    desc = rd32(b + dir + 0x28u);
    at = desc & 0x3FFFFFu;
    count = desc >> 22;
    for (i = 0; i < count; ++i) {
        uint32_t r = at + 20u * i;
        uint32_t src, rect, sec, rect2;
        if (r + 20u > size) break;
        src = rd32(b + r + 4u);
        rect = rd32(b + r + 8u);
        sec = rd32(b + r + 12u);
        rect2 = rd32(b + r + 16u);
        upload_npc_tim_rect(b, size, src & 0xFFFFFFu, rect, src);
        if (sec & 0xFFFFFFu) {
            upload_npc_tim_rect(b, size, (src & 0xFFFFFFu) + (sec & 0xFFFFFFu), rect2, sec);
        }
    }
}

static void set_npc_transform(RenderObjectEntity *obj, int x, int y, int z, int yaw) {
    double rad = ((double)(yaw & 4095) / 4096.0) * (2.0 * PE1_PI);
    s16 c = (s16)(cos(rad) * 4096.0);
    s16 s = (s16)(sin(rad) * 4096.0);
    memset(&obj->model_matrix, 0, sizeof obj->model_matrix);
    obj->model_matrix.rotation[0][0] = c;
    obj->model_matrix.rotation[0][2] = s;
    obj->model_matrix.rotation[1][1] = 4096;
    obj->model_matrix.rotation[2][0] = (s16)(-s);
    obj->model_matrix.rotation[2][2] = c;
    obj->model_matrix.translation[0] = x;
    obj->model_matrix.translation[1] = y;
    obj->model_matrix.translation[2] = z;
}

void pe_restored_npc_unload(void) {
    free(s_npc.room_data);
    free(s_npc.prim_buf);
    memset(&s_npc, 0, sizeof s_npc);
}

int pe_restored_npc_load(const PeRestoredNpcSpec *spec) {
    const SceneRoomSectorRange *rr;
    uint8_t *room_tex = NULL, *room_data = NULL;
    uint32_t room_tex_sz = 0, room_data_sz = 0;
    uint32_t dir, desc, at, cnt, j;
    uint32_t npc_off = 0, npc_trailing = 0;
    int found = 0;
    s8 *tex_out = NULL;

    pe_restored_npc_unload();
    if (!spec || spec->donor_map < 1 || spec->donor_map > SCENE_ROOM_COUNT) return 0;

    rr = &g_RoomSectorTable[spec->donor_map - 1];
    if (read_disc_run(spec->disc, (uint64_t)rr->start + rr->scratchSectors,
                      rr->textureSectors, &room_tex, &room_tex_sz) < 0 ||
        read_disc_run(spec->disc, (uint64_t)rr->start + rr->scratchSectors + rr->textureSectors,
                      rr->roomSectors, &room_data, &room_data_sz) < 0) {
        free(room_tex);
        free(room_data);
        return 0;
    }

    /* Locate donor NPC model record in room_data (dir + 0x0C) */
    if (room_data_sz < 8) goto fail;
    dir = rd32(room_data + 4);
    if (dir > room_data_sz || room_data_sz - dir < 0x18u) goto fail;
    desc = rd32(room_data + dir + 0x0Cu);
    at = desc & 0x3FFFFFu;
    cnt = desc >> 22;
    for (j = 0; j < cnt; ++j) {
        uint32_t rec = at + 12u * j;
        uint32_t w;
        if (rec + 12u > room_data_sz) break;
        w = rd32(room_data + rec + 4u);
        if ((w >> 24) == spec->donor_slot) {
            npc_off = w & 0xFFFFFFu;
            npc_trailing = rd32(room_data + rec + 8u);
            found = 1;
            break;
        }
    }
    if (!found || npc_off + sizeof(RenderObjectHeader) > room_data_sz) goto fail;

    s_npc.prim_buf = (u8 *)calloc(1, NPC_PRIM_BYTES);
    if (!s_npc.prim_buf) goto fail;

    /* Upload donor NPC TIM pages + CLUTs to safe VRAM slots */
    upload_npc_tim_blob(room_tex, room_tex_sz);
    upload_npc_tim_blob(room_data, room_data_sz);
    free(room_tex);
    room_tex = NULL;

    /* Initialize native PE1 RenderObjectEntity using exact engine trailing decode */
    memset(&s_npc.obj, 0, sizeof s_npc.obj);
    Render_SetupEntityPrims(&s_npc.obj,
                            (RenderObjectHeader *)(room_data + npc_off),
                            s_npc.prim_buf,
                            (s16)((npc_trailing >> 6) & 0x3C0u),
                            (s16)((npc_trailing >> 9) & 0x180u),
                            0,
                            (s16)(((npc_trailing >> 18) & 0xFFu) + 0x1C0u),
                            (s16)((npc_trailing >> 8) & 0xFu),
                            &tex_out,
                            1);

    /* Find first idle animation record for this NPC slot (dir + 0x10) */
    {
        uint32_t adesc = rd32(room_data + dir + 0x10u);
        uint32_t aat = adesc & 0x3FFFFFu;
        uint32_t acnt = adesc >> 22;
        for (j = 0; j < acnt; ++j) {
            uint32_t rec = aat + 12u * j;
            uint32_t w;
            if (rec + 12u > room_data_sz) break;
            w = rd32(room_data + rec + 4u);
            if ((w >> 24) == spec->donor_slot) {
                uint32_t aoff = w & 0xFFFFFFu;
                if (aoff + sizeof(RenderAnimationDataHeader) <= room_data_sz) {
                    s_npc.anim_data = (RenderAnimationDataHeader *)(room_data + aoff);
                    break;
                }
            }
        }
    }

    s_npc.obj.shade = 0x80;
    s_npc.obj.primitive_red = 0x80;
    s_npc.obj.primitive_green = 0x80;
    s_npc.obj.primitive_blue = 0x80;
    set_npc_transform(&s_npc.obj, spec->x, spec->y, spec->z, spec->yaw);

    s_npc.room_data = room_data;
    s_npc.room_data_size = room_data_sz;
    s_npc.spec = *spec;
    s_npc.active = 1;
    pe_mod_log("pe_qol", "restored/npc: spawned %s (M%03d slot %u) at (%d, %d, %d)",
               spec->name ? spec->name : "npc", spec->donor_map, (unsigned)spec->donor_slot,
               spec->x, spec->y, spec->z);
    return 1;

fail:
    free(room_tex);
    free(room_data);
    pe_restored_npc_unload();
    return 0;
}

void pe_restored_npc_draw(void) {
    if (!s_npc.active || !s_npc.obj.header) return;
    /* Only draw on View 0 (main room camera), never on View 1 close-ups */
    if (g_GeomScroll.state.position.groupSelect != 0) return;

    ++s_npc.anim_tick;
    if (s_npc.anim_data && (s_npc.anim_tick & 1u) == 0u) {
        s16 total = (s16)s_npc.anim_data->frame_count;
        if (total > 1) s_npc.anim_frame = (s16)((s_npc.anim_frame + 1) % total);
    }

    set_npc_transform(&s_npc.obj, s_npc.spec.x, s_npc.spec.y, s_npc.spec.z, s_npc.spec.yaw);
    Render_SetGteScreenOffset();
    Render_InitRoomPrimState(&s_npc.obj);
    if (s_npc.anim_data) {
        Anim_BuildRotationMatrices(&s_npc.obj, s_npc.anim_data, s_npc.anim_frame);
    }
    Render_TransformVertices(&s_npc.obj);
    Render_TransformSkinnedVertices(&s_npc.obj, g_EntityRenderScratch);
    Render_TransformMorphVertices(&s_npc.obj, g_EntityRenderScratch);
    Render_DrawEntity(&s_npc.obj, g_EntityRenderScratch);
    Render_ResetGteScreenOffset();
}

int pe_restored_npc_try_talk(int aya_x, int aya_z) {
    int64_t dx, dz, r2;
    if (!s_npc.active || !s_npc.spec.dialogue || !*s_npc.spec.dialogue) return 0;
    dx = (int64_t)aya_x - s_npc.spec.x;
    dz = (int64_t)aya_z - s_npc.spec.z;
    r2 = (int64_t)s_npc.spec.talk_radius * (int64_t)s_npc.spec.talk_radius;
    if (dx * dx + dz * dz > r2) return 0;
    return pe_restored_text_show(s_npc.spec.dialogue);
}

const char *pe_restored_npc_active_name(void) {
    return (s_npc.active && s_npc.spec.name) ? s_npc.spec.name : "";
}
