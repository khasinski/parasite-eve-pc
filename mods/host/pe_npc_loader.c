/* Shared host 3D cross-room NPC loader & renderer (multi-slot, reusable across all mods). */
#include "pe_npc_loader.h"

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

typedef struct NpcSlot {
    int active;
    PeNpcSpec spec;
    uint8_t *room_data;
    uint32_t room_data_size;
    u8 *prim_buf;
    RenderObjectEntity obj;
    RenderAnimationDataHeader *anim_data;
    s16 anim_frame;
    unsigned anim_tick;
} NpcSlot;

static NpcSlot s_slots[PE_NPC_MAX_SLOTS];

static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int read_disc_run(int disc, uint64_t start, uint64_t sectors,
                         uint8_t **out_buf, uint32_t *out_size) {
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
    /* Only upload safe NPC pages (512 <= x < 960) and NPC CLUTs (y >= 450, x < 960).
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

void pe_npc_despawn(int handle) {
    if (handle < 0 || handle >= PE_NPC_MAX_SLOTS) return;
    free(s_slots[handle].room_data);
    free(s_slots[handle].prim_buf);
    memset(&s_slots[handle], 0, sizeof s_slots[handle]);
}

void pe_npc_despawn_owner(const char *owner) {
    int i;
    if (!owner) return;
    for (i = 0; i < PE_NPC_MAX_SLOTS; ++i) {
        if (s_slots[i].active && s_slots[i].spec.owner &&
            strcmp(s_slots[i].spec.owner, owner) == 0) {
            pe_npc_despawn(i);
        }
    }
}

void pe_npc_despawn_all(void) {
    int i;
    for (i = 0; i < PE_NPC_MAX_SLOTS; ++i) pe_npc_despawn(i);
}

int pe_npc_spawn(const PeNpcSpec *spec) {
    const SceneRoomSectorRange *rr;
    uint8_t *room_tex = NULL, *room_data = NULL;
    uint32_t room_tex_sz = 0, room_data_sz = 0;
    uint32_t dir, desc, at, cnt, j;
    uint32_t npc_off = 0, npc_trailing = 0;
    int handle = -1, found = 0;
    s8 *tex_out = NULL;
    NpcSlot *slot;

    if (!spec || spec->donor_map < 1 || spec->donor_map > SCENE_ROOM_COUNT) return -1;
    for (j = 0; j < PE_NPC_MAX_SLOTS; ++j) {
        if (!s_slots[j].active) { handle = (int)j; break; }
    }
    if (handle < 0) return -1;

    rr = &g_RoomSectorTable[spec->donor_map - 1];
    if (read_disc_run(spec->disc, (uint64_t)rr->start + rr->scratchSectors,
                      rr->textureSectors, &room_tex, &room_tex_sz) < 0 ||
        read_disc_run(spec->disc, (uint64_t)rr->start + rr->scratchSectors + rr->textureSectors,
                      rr->roomSectors, &room_data, &room_data_sz) < 0) {
        free(room_tex);
        free(room_data);
        return -1;
    }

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

    slot = &s_slots[handle];
    memset(slot, 0, sizeof *slot);
    slot->prim_buf = (u8 *)calloc(1, NPC_PRIM_BYTES);
    if (!slot->prim_buf) goto fail;

    upload_npc_tim_blob(room_tex, room_tex_sz);
    upload_npc_tim_blob(room_data, room_data_sz);
    free(room_tex);
    room_tex = NULL;

    Render_SetupEntityPrims(&slot->obj,
                            (RenderObjectHeader *)(room_data + npc_off),
                            slot->prim_buf,
                            (s16)((npc_trailing >> 6) & 0x3C0u),
                            (s16)((npc_trailing >> 9) & 0x180u),
                            0,
                            (s16)(((npc_trailing >> 18) & 0xFFu) + 0x1C0u),
                            (s16)((npc_trailing >> 8) & 0xFu),
                            &tex_out,
                            1);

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
                    slot->anim_data = (RenderAnimationDataHeader *)(room_data + aoff);
                    break;
                }
            }
        }
    }

    slot->obj.shade = 0x80;
    slot->obj.primitive_red = 0x80;
    slot->obj.primitive_green = 0x80;
    slot->obj.primitive_blue = 0x80;
    set_npc_transform(&slot->obj, spec->x, spec->y, spec->z, spec->yaw);

    slot->room_data = room_data;
    slot->room_data_size = room_data_sz;
    slot->spec = *spec;
    slot->active = 1;
    pe_mod_log("host", "npc_loader: slot %d spawned %s (M%03d slot %u, owner=%s) at (%d, %d, %d)",
               handle, spec->name ? spec->name : "npc", spec->donor_map, (unsigned)spec->donor_slot,
               spec->owner ? spec->owner : "?", spec->x, spec->y, spec->z);
    return handle;

fail:
    free(room_tex);
    free(room_data);
    pe_npc_despawn(handle);
    return -1;
}

void pe_npc_set_pose(int handle, int x, int y, int z, int yaw) {
    if (handle < 0 || handle >= PE_NPC_MAX_SLOTS || !s_slots[handle].active) return;
    s_slots[handle].spec.x = x;
    s_slots[handle].spec.y = y;
    s_slots[handle].spec.z = z;
    s_slots[handle].spec.yaw = yaw;
}

void pe_npc_draw_all(void) {
    int i;
    const int cur_group = (int)g_GeomScroll.state.position.groupSelect;
    for (i = 0; i < PE_NPC_MAX_SLOTS; ++i) {
        NpcSlot *slot = &s_slots[i];
        if (!slot->active || !slot->obj.header) continue;
        if (slot->spec.view_group >= 0 && slot->spec.view_group != cur_group) continue;

        ++slot->anim_tick;
        if (slot->anim_data && (slot->anim_tick & 1u) == 0u) {
            s16 total = (s16)slot->anim_data->frame_count;
            if (total > 1) slot->anim_frame = (s16)((slot->anim_frame + 1) % total);
        }

        set_npc_transform(&slot->obj, slot->spec.x, slot->spec.y, slot->spec.z, slot->spec.yaw);
        Render_SetGteScreenOffset();
        Render_InitRoomPrimState(&slot->obj);
        if (slot->anim_data) {
            Anim_BuildRotationMatrices(&slot->obj, slot->anim_data, slot->anim_frame);
        }
        Render_TransformVertices(&slot->obj);
        Render_TransformSkinnedVertices(&slot->obj, g_EntityRenderScratch);
        Render_TransformMorphVertices(&slot->obj, g_EntityRenderScratch);
        Render_DrawEntity(&slot->obj, g_EntityRenderScratch);
        Render_ResetGteScreenOffset();
    }
}

int pe_npc_find_near(int x, int z, const char *owner, PeNpcSpec *out) {
    int i, best = -1;
    int64_t best_d2 = 0;
    for (i = 0; i < PE_NPC_MAX_SLOTS; ++i) {
        const NpcSlot *slot = &s_slots[i];
        int64_t dx, dz, d2, r2;
        if (!slot->active || slot->spec.talk_radius <= 0) continue;
        if (owner && (!slot->spec.owner || strcmp(slot->spec.owner, owner) != 0)) continue;
        dx = (int64_t)x - slot->spec.x;
        dz = (int64_t)z - slot->spec.z;
        d2 = dx * dx + dz * dz;
        r2 = (int64_t)slot->spec.talk_radius * (int64_t)slot->spec.talk_radius;
        if (d2 <= r2 && (best < 0 || d2 < best_d2)) {
            best = i;
            best_d2 = d2;
        }
    }
    if (best >= 0 && out) *out = s_slots[best].spec;
    return best;
}

const char *pe_npc_name(int handle) {
    if (handle < 0 || handle >= PE_NPC_MAX_SLOTS || !s_slots[handle].active) return "";
    return s_slots[handle].spec.name ? s_slots[handle].spec.name : "";
}
