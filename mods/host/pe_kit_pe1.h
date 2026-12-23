#ifndef PE_KIT_PE1_H
#define PE_KIT_PE1_H

/* The PE1 kit: six services that hand a mod the game's own functions and state it needs, so a mod
 * built outside this repository (a native plugin, mods/host/pe_plugin.h) reaches them through a table
 * instead of by name. Each is a thin wrapper: the game's function, or the address of the game's
 * variable, as the rest of the game uses it. The types are the game's (include/pe1); a mod includes
 * these headers for them and links nothing of the game's.
 *
 *     const Pe1FieldKit *field = pe_service_get(PE1_FIELD_KIT, PE1_KIT_VERSION);
 *     if (field && *field->player) ...
 *
 * Only the PE1 host offers them (pe_kit_pe1.c). Main thread only, like the game. A field past
 * struct_size isn't in this game: new ones go at the end, and PE1_KIT_VERSION goes up only when one
 * changes meaning. */

#include <stdint.h>
#include "common.h"
#include "pe1/actor_model.h"
#include "pe1/akao/pan3d.h"
#include "pe1/aya.h"
#include "pe1/battle_saved_state.h"
#include "pe1/game_state.h"
#include "pe1/game_state_types.h"
#include "pe1/geom_state.h"
#include "pe1/gte_types.h"
#include "pe1/inventory.h"
#include "pe1/memcard.h"
#include "pe1/pad_state.h"
#include "pe1/psyq_gpu.h"
#include "pe1/render_object.h"
#include "pe1/textbox.h"
#include "pe1/weapon_list_output.h"

#define PE1_KIT_VERSION 1
#define PE1_FIELD_KIT "pe1.field"
#define PE1_RENDER_KIT "pe1.render"
#define PE1_UI_KIT "pe1.ui"
#define PE1_INVENTORY_KIT "pe1.inventory"
#define PE1_BATTLE_KIT "pe1.battle"
#define PE1_STATS_KIT "pe1.stats"

struct FieldActor;
struct BattleEntity;
struct CollisionDatabase;
struct CollisionPlane;

/* The field: the player, the pads, scrolling, the scene running, room script state and sound in it. */
typedef struct Pe1FieldKit {
    uint32_t struct_size;
    struct FieldActor *const *player;      /* g_PlayerEntity: NULL outside a field */
    struct FieldActor *const *actors;      /* g_FieldActorListHead: the actor list */
    PadPacket *pads;                       /* g_PadPackets[2] */
    unsigned *pad_bits;                    /* g_FieldPadBits: held this frame */
    unsigned *pad_pressed;                 /* g_FieldPadPressed: pressed this frame */
    int *move_lock;                        /* g_FieldMoveLock: nonzero, Aya doesn't walk */
    GeomScrollRecord *scroll;              /* g_GeomScroll */
    int *scene_token;                      /* g_SceneDispatchToken: the scene asked for */
    int *scene_current;                    /* g_SceneDispatchCur: the scene running */
    Pe1GameState *game;                    /* g_GameState */
    GameStateBlock *state_block;           /* g_GameStateBlock (its flags are g_GameStateFlags) */
    u32 *script_vars;                      /* g_ScriptVariableBank */
    void (*update_actors)(void);           /* Entity_UpdateList */
    int (*begin_scene_load)(void);         /* Render_BeginSceneLoad */
    int (*encode_barcode)(int **args);     /* Script_EncodeBarcode: the room script's story check */
    void (*queue_sfx)(int task_argument, int sub_id, int type_id, int task_value, int actor_selector);
    int (*pan_3d)(AkaoPackedRect3 *pos, int *pan, int *volume);   /* Akao_Calc3DPan */
    void (*set_music_muted)(int muted);    /* Akao_SetMusicMuted: the game's music, kept playing silently */
    unsigned (*output_volume)(void);       /* Psyz_AudioGetOutputVolume: the player's volume, 0..100 */
    /* The room's floor: its collision triangles (pe1/collision_database.h; the planes are set when it
     * slopes), and the game's own floor search for an actor (it sets the actor's collision_face, NULL
     * off the floor) */
    struct CollisionDatabase *const *collision_db;     /* g_CollisionDb */
    struct CollisionPlane *const *collision_planes;    /* g_CollisionPlaneTable */
    void (*find_floor)(struct BattleEntity *actor);    /* Entity_FindFloor */
} Pe1FieldKit;

/* Drawing: the game's models and its picture, and the GPU calls the game makes. */
typedef struct Pe1RenderKit {
    uint32_t struct_size;
    void (*draw_entity)(RenderObjectEntity *object, void *view_matrix);                       /* Render_DrawEntity */
    void (*transform_vertices)(RenderObjectEntity *object);                                   /* Render_TransformVertices */
    void (*transform_skinned)(RenderObjectEntity *object, u32 *view_matrix);                  /* Render_TransformSkinnedVertices */
    void (*transform_morph)(RenderObjectEntity *object, u32 *view_matrix);                    /* Render_TransformMorphVertices */
    void (*build_rotations)(RenderObjectEntity *object, RenderAnimationDataHeader *data, int frame); /* Anim_BuildRotationMatrices */
    int (*init_room_prims)(void *object);                                                     /* Render_InitRoomPrimState */
    void (*set_present_image)(void *image);                                                   /* Draw_SetPresentImage */
    void (*expand_mdec_table)(void *address);                                                 /* MdecDiag_ExpandDecoderTable */
    int (*draw_sync)(int mode);                                                               /* DrawSync */
    int (*load_image)(RECT *rect, void *pixels);                                              /* LoadImage */
    int (*store_image)(RECT *rect, void *pixels);                                             /* StoreImage */
    long (*video_mode)(void);                                                                 /* GetVideoMode */
    int (*vsync)(int mode);                       /* Psyz_VideoVSync: -1 the vertical blanks so far */
    /* the picture last shown, w x h RGB (free() it), or NULL; the captured one is the window's */
    unsigned char *(*rendered_frame)(int *w, int *h);                                         /* Psyz_VideoAllocRenderedFrame */
    unsigned char *(*captured_frame)(int *w, int *h);                                         /* Psyz_VideoAllocCapturedFrame */
    /* Drawing into the game's own frame: the ordering table being filled is
     * game->render_buffers.ordering[*active_draw_slot] (pe1/render_packets.h), and the GTE projects
     * with the game's screen as it set it */
    int *active_draw_slot;                                                                    /* g_ActiveDrawSlot */
    void (*set_rot_matrix)(const GteMatrix *matrix);                                          /* SetRotMatrix */
    void (*set_trans_matrix)(const GteMatrix *matrix);                                        /* SetTransMatrix */
    long (*rot_trans_pers)(const GteShortVector *v, int *sxy, int *p, int *flag);             /* RotTransPers */
} Pe1RenderKit;

/* Menus and text boxes: sounds, the boxes on screen, the choice cursor, the item menus. */
typedef struct Pe1UiKit {
    uint32_t struct_size;
    void (*play_move)(void);               /* Menu_PlayMoveSound */
    void (*play_confirm)(void);            /* Menu_PlayConfirmSound */
    void (*play_cancel)(void);             /* Menu_PlayCancelSound */
    TextboxEntry *textboxes;               /* g_TextboxEntries[4] */
    const TextboxGlyphSpacing **glyph_widths;   /* g_TextboxGlyphWidths */
    unsigned *glyph_count;                 /* g_TextboxGlyphCount */
    u8 *choice_cursor;                     /* g_DialogueChoiceCursor */
    s8 *equip_slot;                        /* g_MenuEquipSlotIndex */
    void (*open_equip)(int mode);          /* Menu_OpenEquipScreen */
    void (*open_skills)(void);             /* Menu_OpenSkillSelectionView */
    int (*item_context)(void);             /* Menu_GetItemContextFlag */
    int (*clamp_range)(int value);         /* Menu_ClampRange */
    MemCardSaveSlot *(*card_slot)(unsigned port, int slot);   /* MemCard_GetSlot */
} Pe1UiKit;

/* Aya's things: the bag and storage, the weapons, the ammo pools and the bag's size. */
typedef struct Pe1InventoryKit {
    uint32_t struct_size;
    PlayerInventoryState *player;          /* g_PlayerInventoryState: Aya (g_AyaSaveState) and runtime.inventory */
    ItemDataRecord *ammo_pools;            /* g_KeyItemRecords: the nine pool records */
    s16 *const *active_list;               /* g_InvItemPtr: the list the item menu shows */
    s32 *slot_limit_value;                 /* g_InvSlotLimit */
    int *extra_slots;                      /* g_InvExtraSlotCount: slots for gear that never counts (a mod sets it) */
    int (*slot_limit)(void);               /* Inv_GetAyaSlotLimit */
    void (*recalc_slots)(void);            /* Inv_RecalcSlotStats */
    void (*build_weapon_list)(int unused, WeaponListOutput *out);   /* Inv_BuildWeaponList */
    void (*select_active_list)(int use_override);                   /* Inv_SelectActiveList */
    int (*override_selected)(void);                                 /* Inv_IsActiveListOverrideSelected */
    ItemDataRecord *(*find_slot)(int id);                           /* Inv_FindSlotByIndex */
    ItemDataRecord *(*equipped_weapon)(void);                       /* the equipped weapon's record, or NULL */
} Pe1InventoryKit;

/* Battles: their state and the steps a mod running its own fight needs. */
typedef struct Pe1BattleKit {
    uint32_t struct_size;
    BattleStateTail *saved_tail;           /* g_SavedBattleStateTail */
    int *mode;                             /* g_BattleModeState */
    s8 *target_count;                      /* g_BattleTargetCount */
    int *frame_counter;                    /* g_BattleFrameCounter */
    void (*reset_enemy_stats)(int mode);   /* Battle_ResetEnemyStats */
    void (*load_weapon_modifiers)(void);   /* BattleCmd_LoadWeaponModifiers */
} Pe1BattleKit;

/* Aya's levels: the game's tables. */
typedef struct Pe1StatsKit {
    uint32_t struct_size;
    void (*level_and_sublevel)(int category, int value, int *level, int *sublevel);      /* Aya_StatQueryLevelAndSubLevel */
    void (*distance_and_sublevel)(int kind, int value, int *distance, int *sublevel);    /* Aya_StatQueryDistanceAndSubLevel */
    AyaLevelStats *(*level_stats)(int level);                                            /* Aya_LookupLevelStats */
} Pe1StatsKit;

/* The PE1 host publishes all six at start (pe_host_start). */
void pe_kit_pe1_publish(void);

#endif
