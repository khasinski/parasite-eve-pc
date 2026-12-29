/* The PE1 kit (pe_kit_pe1.h): the game's own functions and variables, in six tables. No logic of its
 * own but the equipped weapon's lookup. */
#include "pe_kit_pe1.h"
#include "pe_kit_host.h"

#include "pe_mod_api.h"
#include "pe1/akao/spu_voice.h"
#include "pe1/battle_modifiers.h"
#include "pe1/battle_runtime.h"
#include "pe1/battle_status.h"
#include "pe1/battle_turn.h"
#include "pe1/battle_update.h"
#include "pe1/boot_display.h"
#include "pe1/boot_services.h"
#include "pe1/collision_database.h"
#include "pe1/draw_buffers.h"
#include "pe1/entity_allocation.h"
#include "pe1/entity_frame_update.h"
#include "pe1/field_collision.h"
#include "pe1/field_pad.h"
#include "pe1/field_sfx.h"
#include "pe1/inventory_queries.h"
#include "pe1/inventory_slots.h"
#include "pe1/menu_equipment.h"
#include "pe1/menu_inventory.h"
#include "pe1/menu_sound.h"
#include "pe1/scene_dispatch.h"
#include "pe1/scene_e22_ring_burst.h"
#include "pe1/scene_room_load.h"
#include "pe1/scene_transition.h"
#include "pe1/script_queue.h"
#include "pe1/textbox_open.h"

long GetVideoMode(void);   /* psyz libetc */
#include "psyz/audio.h"
#include "psyz/video.h"

static ItemDataRecord *equipped_weapon(void) {
    const int slot = g_AyaSaveState.equipped_weapon_slot;
    if (slot < 0 || slot >= 50) return NULL;
    const int value = g_AyaSaveState.inventory_items[slot];
    return value >= 0x100 && value < 0x180 ? &g_InventoryRuntime.equipment[value - 0x100] : NULL;
}

static Pe1FieldKit s_field;
static Pe1RenderKit s_render;
static Pe1UiKit s_ui;
static Pe1InventoryKit s_inventory;
static Pe1BattleKit s_battle;
static Pe1StatsKit s_stats;

/* Filled at start: some of the game's variables are fields of others (g_AyaSaveState and the like). */
static void fill(void) {
    s_field = (Pe1FieldKit){
        sizeof s_field, &g_PlayerEntity, &g_FieldActorListHead, g_PadPackets, &g_FieldPadBits, &g_FieldPadPressed,
        &g_FieldMoveLock, &g_GeomScroll, &g_SceneDispatchToken, &g_SceneDispatchCur, &g_GameState, &g_GameStateBlock,
        g_ScriptVariableBank, Entity_UpdateList, Render_BeginSceneLoad, Script_EncodeBarcode, Script_QueueFieldSfx,
        Akao_Calc3DPan, Akao_SetMusicMuted, Psyz_AudioGetOutputVolume, &g_CollisionDb, &g_CollisionPlaneTable,
        Entity_FindFloor,
    };
    s_render = (Pe1RenderKit){
        sizeof s_render, Render_DrawEntity, Render_TransformVertices, Render_TransformSkinnedVertices,
        Render_TransformMorphVertices, Anim_BuildRotationMatrices, Render_InitRoomPrimState, Draw_SetPresentImage,
        MdecDiag_ExpandDecoderTable, DrawSync, LoadImage, StoreImage, GetVideoMode, Psyz_VideoVSync,
        Psyz_VideoAllocRenderedFrame, Psyz_VideoAllocCapturedFrame, &g_ActiveDrawSlot, SetRotMatrix, SetTransMatrix,
        RotTransPers,
    };
    s_ui = (Pe1UiKit){
        sizeof s_ui, Menu_PlayMoveSound, Menu_PlayConfirmSound, Menu_PlayCancelSound, g_TextboxEntries,
        &g_TextboxGlyphWidths, &g_TextboxGlyphCount, &g_DialogueChoiceCursor, &g_MenuEquipSlotIndex,
        Menu_OpenEquipScreen, Menu_OpenSkillSelectionView, Menu_GetItemContextFlag, Menu_ClampRange, MemCard_GetSlot,
    };
    s_inventory = (Pe1InventoryKit){
        sizeof s_inventory, &g_PlayerInventoryState, g_KeyItemRecords, &g_InvItemPtr, &g_InvSlotLimit,
        &g_InvExtraSlotCount, Inv_GetAyaSlotLimit, Inv_RecalcSlotStats, Inv_BuildWeaponList, Inv_SelectActiveList,
        Inv_IsActiveListOverrideSelected, Inv_FindSlotByIndex, equipped_weapon,
    };
    s_battle = (Pe1BattleKit){
        sizeof s_battle, &g_SavedBattleStateTail, &g_BattleModeState, &g_BattleTargetCount, &g_BattleFrameCounter,
        Battle_ResetEnemyStats, BattleCmd_LoadWeaponModifiers,
    };
    s_stats = (Pe1StatsKit){
        sizeof s_stats, Aya_StatQueryLevelAndSubLevel, Aya_StatQueryDistanceAndSubLevel, Aya_LookupLevelStats,
    };
}

void pe_kit_pe1_publish(void) {
    fill();
    pe_service_publish(PE1_FIELD_KIT, PE1_KIT_VERSION, &s_field, NULL);
    pe_service_publish(PE1_RENDER_KIT, PE1_KIT_VERSION, &s_render, NULL);
    pe_service_publish(PE1_UI_KIT, PE1_KIT_VERSION, &s_ui, NULL);
    pe_service_publish(PE1_INVENTORY_KIT, PE1_KIT_VERSION, &s_inventory, NULL);
    pe_service_publish(PE1_BATTLE_KIT, PE1_KIT_VERSION, &s_battle, NULL);
    pe_service_publish(PE1_STATS_KIT, PE1_KIT_VERSION, &s_stats, NULL);
    pe_kit_host_publish();   /* pe_kit_host.h: PE's own helpers, beside the game's */
}
