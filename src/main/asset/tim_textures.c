#include "pe1/cdrom.h"
#include "pe_hooks.h"
#include "pe1/game_state.h"
#include "pe1/pm.h"
#include "pe1/field_effect_modules.h"
#include "pe1/render_camera.h"
#include "pe1/psyq_tim.h"
#include "pe1/render_animation_frame.h"
#include "pe1/scene_assets.h"
#include "pe_hooks.h"


/* Native storage for the original shared PM table record. */
PmCommand *g_PmCmdHandlerArray[86] = {
    [0]=&g_GlowEffectClass, [1]=&g_GlowEffectBClass,
    [2]=&g_GlowEffectCClass, [3]=&g_FourLayerGlowClass, [4]=&g_BurstEffectBClass,
    [5]=&g_BurstEffectClass, [6]=&g_BurstEffectCClass, [7]=&g_PointSpriteClass,
    [85]=&g_FieldFxTaskClass
};
PmTables g_PmTables = {.handlers=g_PmCmdHandlerArray};

static inline void InitHandler(int index)
{
    SceneAssetHandler *handler = g_PmCmdHandlerTable[index];
    if (handler && handler->init) handler->init();
}

/* Original initialization from Asset_LoadTimTextures. */
void Pm_InitScene(void)
{
    Pe1GameState *state = &g_GameState;
    int i;
    if (!(g_GameStateFlags & 0x80)) {
        g_PmTables.primary = state->scene_process_slots->primary;
        g_PmTables.secondary = state->scene_process_slots->secondary;
        const PmSlotHeader empty = {.command = 255, .field02 = 255, .field03 = 255};
        for (i = 0; i < PM_PRIMARY_COUNT; ++i)
            g_PmTables.primary[i].header = empty;
        for (i = 0; i < PM_SECONDARY_COUNT; ++i)
            g_PmTables.secondary[i].header = empty;
        for (i = 0; i < 8; i++) InitHandler(i);
        InitHandler(85);
        {
            SceneAssetBlob *blob = &state->loaded_scene_assets->header;
            SceneAssetDirectory *directory = SceneAsset_ResolveOffset(blob, blob->directoryOffset);
            SceneAssetRecord *entry = SceneAsset_ResolveOffset(blob, directory->entries & 0x3FFFFF);
            for (i = 0; i < (int)(directory->entries >> 22); i++) {
                unsigned int id = entry[i].handlerId;
                if (id >= 8 && id < 85) InitHandler(id);
            }
        }
        state->flags = (state->flags & ~0x10000) | 8;
        g_GameStateFlags |= 0x80;
    }
}

int Asset_LoadTimTextures(int force)
{
    Pe1GameState *state = &g_GameState;
    int i;
    int status;
    RECT rect;

restart:
    switch (state->tim_load_state) {
    case 0:
        Pm_InitScene();
        if ((force || (g_GameStateFlags & 2)) && (state->flags & 8)) {
            state->tim_load_state = 0x34;
            goto restart;
        }
        state->tim_load_state = 0;
        return 0;
    case 0x34:
        {
            PeImageExtent extent;
            if (!state->scene_load_scratch || !PeImage_FindAsset(PE_ASSET_SCENE_TIMS, &extent) ||
                extent.sectors > 0x20000 / PE_IMAGE_SECTOR_SIZE) return -1;
            status = CdRom_ReadSectorsFromLba(extent.lba, state->scene_load_scratch, extent.sectors);
            if (status<0) return -1;
            state->tim_load_state=0x35;
            return 1;
        }
    case 0x35:
        status = CdRom_PollReady();
        if (status < 0) {
            state->tim_load_state = 0x34;
            return -1;
        }
        if (status != 0) return 1;
        state->tim_load_state = 0x36;
        goto restart;
    case 0x36:
        {
            SceneAssetBlob *blob = (SceneAssetBlob *)state->scene_load_scratch;
            SceneAssetDirectory *directory = SceneAsset_ResolveOffset(blob, blob->directoryOffset);
            TimUploadRecord *entry = SceneAsset_ResolveOffset(blob, directory->timEntries & 0x3FFFFF);
            u32 key;
            TimPackedImage *image;
            for (i = 0; i < (int)(directory->timEntries >> 22); i++)
                Draw_LoadTimAsset(&entry[i], blob);
            blob = &state->loaded_scene_assets->header;
            for (key = 0x73DECD80; ; key += 4) {
                image = Asset_FindTable08ByU32Key(blob, key);
                if (!image) break;
                rect.x = (image->geometry >> 10) & 0x7FF;
                rect.y = image->geometry >> 21;
                rect.w = image->geometry & 0x3FF;
                rect.h = image->source.bytes.height ? image->source.bytes.height : 256;
                (void)PE_HOOK(PE_HOOK_VRAM_UPLOAD, &rect);
                LoadImage(&rect, SceneAsset_ResolveOffset(image, image->source.offsetAndHeight & 0xFFFFFF));
            }
#ifdef PE_MODS
            PeHookEffectPicture hook = {-1, -1};
            PE_HOOK(PE_HOOK_EFFECT_PICTURE, &hook);
#endif
            state->tim_load_state = 0;
            state->flags &= ~8;
            return 0;
        }
    default:
        return 0;
    }
}


int Pm_RunPrimary(void) {
    int i;
    int slot;
    u32 command;

    if (g_GameStateFlags & 0x80) {
        i = 0;
        Render_SetGteScreenOffset();
        do {
            Pm_Start(i);
            i += 1;
        } while (i < PM_PRIMARY_COUNT);
        Render_ResetGteScreenOffset();
        if (!(g_GameStateFlags & 4)) {
            slot = 0;
            do {
                command = g_PmSlotTable[slot].header.command;
                if (!(g_GameStateFlags & 0x100) || command - 0x55 < 0x1E) {
                    Pm_Exec(slot);
                }
                slot += 1;
            } while (slot < PM_PRIMARY_COUNT);
        }
    }
    return 0;
}

int Pm_RunBatch(void) {
    int i;

    if (g_GameStateFlags & 0x80) {
        Render_SetGteScreenOffset();

        for (i = 0; i < PM_SECONDARY_COUNT; i++) {
            Pm_Start(i + PM_SECONDARY_FIRST);
        }

        Render_ResetGteScreenOffset();

        if (g_GameStateFlags & 0x104) {
            return 0;
        }

        for (i = 0; i < PM_SECONDARY_COUNT; i++) {
            Pm_Exec(i + PM_SECONDARY_FIRST);
        }
    }

    return 0;
}
