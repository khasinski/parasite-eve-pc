#ifndef PE_HOOKS_H
#define PE_HOOKS_H

/* Mod hook points. Each PE_HOOK line in the game hands one moment to the mod
 * host (mods/host), with a small context struct of pointers to the values a
 * mod may read or change. Without PE_MODS the macro is 0 and the game is the
 * unchanged original. A non-zero result means a mod handled the moment and
 * the caller skips its own code; only hooks documented as replaceable check it. */

typedef enum PeHookId {
    PE_HOOK_INIT,        /* PeHookInit: once, before the first scene */
    PE_HOOK_SCENE_START, /* NULL: a field scene finished loading, before its first frame */
    PE_HOOK_FRAME,       /* NULL: every field frame, after pad input is read */
    PE_HOOK_BATTLE_UPDATE, /* NULL: Battle_Update entry, every battle frame */
    PE_HOOK_ENEMY_HIT,   /* BattleEntity *: Battle_StepEnemyMovement entry, before an enemy's damage */
    PE_HOOK_SPELL,       /* PeHookSpell: Battle_ApplySpellEffect entry (battle and menu) */
    PE_HOOK_HELP_TEXT,   /* u8 **: the menu title-bar line, before it is printed; may be replaced */
    PE_HOOK_BATTLE_REWARDS, /* PeHookRewards: Aya_SetTotalExp entry, once per won battle */
    PE_HOOK_INV_COMMAND, /* PeHookInvCommand: Inv_DispatchCommand entry; replaceable */
    PE_HOOK_ITEM_ADD,    /* s32 *: Inv_AddItem entry; change id, or return nonzero for handled/success */
    PE_HOOK_STEAL,       /* NULL: a steal's Inv_AddItem follows (Battle_ResolveHitOnTimer) */
    PE_HOOK_SAVE_WRITE,  /* u8 *: the 8 KB card block, before its CRC (free tail from 0x1C90) */
    PE_HOOK_SAVE_READ,   /* u8 *: the 8 KB card block of a save being loaded */
    PE_HOOK_ITEM_COUNT,  /* int **: Script_CountItemsByValue ({&item, &result}); nonzero uses supplied result */
    PE_HOOK_SLOT_ROW,    /* u8 **: an item row's name (Menu_DrawSlotRow), before it is printed */
    PE_HOOK_TOOL_TRANSFER, /* PeHookToolTransfer: Inv_TransferItemBetweenLists entry (Tools) */
    PE_HOOK_PAD_READ,    /* NULL: Field_HandleStateTransition, before it reads g_PadPackets */
    PE_HOOK_LIST_ROWS,   /* PeHookListRows: Draw_SetPrimCallback entry; the row count may change */
    PE_HOOK_MAIN_MENU_ACTION, /* PeHookMenuAction: Aya's main menu confirm; replaceable */
    PE_HOOK_SCRIPT_RANDOM, /* PeHookScriptRandom: local RNG bounds, before a script roll */
    PE_HOOK_PLAYER_MOVE, /* PeHookPlayerMove: local multiplier for a player-input movement step */
    PE_HOOK_PAD_MAP,     /* PeHookPadMap: local run-button mapping for this poll */
    PE_HOOK_ACTOR_STEP,  /* PeHookActorStep: local scripted speed or animation increment */
    PE_HOOK_ITEM_USE,    /* int *: Battle_ApplyDamage item id before its effects */
    PE_HOOK_TEXT_LOOKUP, /* PeHookTextLookup: a resident text table lookup's result (system messages,
                          * item names and descriptions, the rest), or a battle message; may be replaced */
    PE_HOOK_INVENTORY_SORTED, /* NULL: Aya's native bag sort completed */
    PE_HOOK_INVENTORY_HEADER, /* MenuWidgetNode *: after Aya's Quantity header is drawn */
    PE_HOOK_EQUIP_EFFECT, /* PeHookEquipEffect: effect icon draw; nonzero replaces sprite */
    PE_HOOK_TEXTBOXES,   /* NULL: Menu_DrawTextboxEntries entry, before the dialogue boxes draw */
    PE_HOOK_ITEM_ACTIONS, /* PeHookItemActions: an item's action list (Use / Move / Discard ...) just opened */
    PE_HOOK_MAIN_MENU_ICON, /* PeHookMainMenuIcon: a main menu row's icon, before it is drawn */
    PE_HOOK_ENEMY_HIT_END, /* BattleEntity *: original damage applied; restore temporary hit inputs */
    PE_HOOK_PLAYER_BANK, /* NULL: Scene_LoadEntityTexture entry, Aya's model / texture load step;
                          * g_SceneAreaType (her outfit bank) may be changed while entity_texture_phase is 0 */
    PE_HOOK_INVENTORY_ROW, /* PeHookInventoryRow: inventory row dimming, presentation only */
    PE_HOOK_POWER_AVAILABLE, /* PeHookPowerAvailable: Menu_CheckItemAffordable, can this PE power be picked now */
    PE_HOOK_POWER_COST, /* PeHookPowerCost: raw PE cost before the native armor discount */
    PE_HOOK_PLAYER_ROWS, /* NULL: before Aya's actor takes bank_slots[0] and her rows (g_GameState.bank_rows):
                          * the end of Scene_LoadEntityTexture (every room load: the room's actor
                          * spawn reads them) and Scene_InitEntityPlayer step 0x27 (scene start) */
    PE_HOOK_PLAYER_TEXTURES, /* SceneAssetBlob *: Aya's texture blob just read, before its TIMs go to VRAM;
                              * replaceable (nonzero: the game skips its upload) */
    PE_HOOK_FRAME_DRAWN, /* NULL: Draw_RenderFrame, the previous frame finished drawing (DrawSync)
                          * and not yet shown; its buffer is g_RenderDrawEnvArray[1 - g_ActiveDrawSlot] */
    PE_HOOK_NEW_GAME,    /* PeHookNewGame: a new game starts; the host has reset every save record */
    PE_HOOK_TEXT_PAGE,   /* PeHookTextPage: a dialogue box found its page in the room's message bank;
                          * the text it draws may be replaced */
    PE_HOOK_TIM_UPLOAD,  /* TimFile *: Asset_LoadTimImage, before the image goes to VRAM (fonts,
                          * backgrounds, area glyph pages); its pixels may be changed in place */
    PE_HOOK_TEXT_GLYPH,  /* PeHookTextGlyph: optional multi-byte glyph; nonzero handles it */
    PE_HOOK_ITEM_REMOVE, /* PeHookItemRemove: Inv_RemoveActiveListItem entry; replaceable (result = id) */
    PE_HOOK_INVENTORY_REBUILD, /* NULL: Inv_RebuildSelectableMask entry, before the masks are rebuilt */
    PE_HOOK_STORAGE_TRANSFER, /* PeHookStorageTransfer: Inv_RebuildWithSlotLimit, bag <-> storage
                               * move; replaceable */
    PE_HOOK_SLOT_DRAWN,  /* PeHookSlotDrawn: a bag or storage row was drawn (presentation only) */
    PE_HOOK_HP_LOSS, /* PeHookHpLoss: combat HP commit only; previous hook IDs unchanged */
    PE_HOOK_EQUIPMENT_GUARD, /* PeHookEquipmentGuard: nonzero refuses BEFORE native mutation */
    PE_HOOK_TITLE_FRAME, /* int *: PeTitleRequest, each title-menu frame; set to PE_TITLE_CONTINUE after
                          * loading a save into the runtime (as the card load does) to leave the title the
                          * way Continue does; appended, previous hook IDs unchanged */
    PE_HOOK_TEXT_STRETCH, /* PeHookTextStretch: the Unicode letters of an F1 C6 stretch; nonzero
                           * gives them (pe1/text_render.h) */
    PE_HOOK_TEXT_LETTER,  /* PeHookTextLetter: how a Unicode letter draws; nonzero handles it */
    PE_HOOK_TEXT_SCRIPT,  /* PeHookTextScript: whether the pack in use reads right to left, and
                           * which Unicode letter a one-byte code draws (pe1/text_render.h) */
    PE_HOOK_DISC_READ, /* PeHookDiscRead: PE.IMG sectors just read, before the game looks at them;
                        * their bytes may be changed in place (a translation's pictures) */
    /* Costume combat styles; appended after upstream's IDs. */
    PE_HOOK_AT_CHARGE, /* PeHookAtCharge: eligible native AT increment, after status modifiers */
    PE_HOOK_PLAYER_ACTION_END, /* Combatant *: previously nonempty native action queue completed */
    PE_HOOK_PLAYER_ACTION, /* Combatant *: committed action queue, after native AT reset */
    PE_HOOK_BATTLE_HUD, /* NULL: native battle HUD prepared, before primitive submission */
    PE_HOOK_ENEMY_DAMAGE, /* PeHookEnemyDamage: final local loss, before enemy HP commit */
    PE_HOOK_TARGET_PREVIEW, /* PeHookTargetPreview: selected target panel has been prepared */
    PE_HOOK_PE_RECOVERY, /* PeHookPeRecovery: eligible native passive PE increment only */
    PE_HOOK_ACTION_MODE, /* PeHookActionMode: valid native actor pose change */
    PE_HOOK_PLAYER_ACTION_CANCEL, /* Combatant *: pending queue abandoned/canceled */
    PE_HOOK_ENEMY_EFFECT, /* PeHookEnemyEffect: an enemy attack's effect on its target
                           * (Battle_ApplyEnemyAttack): stage 0 at entry, stage 1 once an
                           * ailment passed the armor roll; *cancel skips the effect;
                           * appended, previous hook IDs unchanged */
    PE_HOOK_SPELL_DONE,  /* PeHookSpellDone: Battle_ApplySpellEffect after the power's effect,
                          * before the HP clamp and the PE drain; *drain may change; appended */
    PE_HOOK_STEAL_RESULT, /* PeHookStealResult: native inventory transfer completed */
    PE_HOOK_AUTO_MEDICINE, /* PeHookAutoMedicine: Auto Medicine is about to heal; the order it
                            * tries the medicines in may change; appended */
    PE_HOOK_ACTOR_RENDER, /* PeHookActorDraw: Entity_FrameUpdate, before an actor's model is posed
                           * and drawn (view set); nonzero: the actor is a mod's own and the mod
                           * drew it: the game's posing, draw and shadow are skipped; appended */
    PE_HOOK_FIELD_BACKGROUND, /* PeHookFieldBackground: the room picture, each field frame. Stage 0
                               * (Render_BuildMeshList): nonzero skips the room's own background
                               * tiles this frame. Stage 1 (Render_LinkFieldSubpixel, everything
                               * linked, before the GPU gets it): a mod may link its own packets
                               * into the ordering table (4095 = farthest). A nonzero stage 1
                               * result also skips the native backdrop and its scroll offset. */
    PE_HOOK_FIELD_CAMERA, /* PeHookFieldCamera: nonzero supplies a fixed view for native actor drawing */
    PE_HOOK_FIELD_MOVE, /* FieldActor *: after Aya integrates a movement step; positive consumes it
                         * in a preview and restores her host-room position */
    PE_HOOK_ITEM_ACTIONS_READY, /* PeHookItemActions: custom actions and initial cursor are ready */
    PE_HOOK_ITEM_ACTION_ROW, /* PeHookItemActionRow: remap or draw a popup row */
    PE_HOOK_QUICK_SEND_STACK, /* PeHookQuickSendStack: optional storage stack transfer */
    PE_HOOK_MIRROR_MODEL, /* FieldActor * reflected owner: return 1 to draw its current model. */
    PE_HOOK_ENEMY_FIELD, /* PeHookEnemyField: Entity_WriteFieldByCmd entry (script ops 90 / 206 on an
                          * actor); the value may be changed */
    PE_HOOK_ENEMY_POWER, /* PeHookEnemyPower: an actor's script sets an attack's power (ops 112 / 183); the
                          * power may be changed */
    PE_HOOK_FIELD_WEAPON_DRAW, /* RenderObjectEntity*: field Aya; handled replaces the stock weapon draw */
    PE_HOOK_CUTSCENE_WEAPON_POSE, /* RenderObjectEntity*: temporary Aya rotation overrides */
    PE_HOOK_FIELD_WEAPON_POSE, /* RenderObjectEntity*: decoded field Aya pose before transforms */
    PE_HOOK_EQUIP_ROW, /* PeHookEquipRow: an equipment row's name (Menu_DrawSlotRow) with its record */
    PE_HOOK_EX_POST_RESET, /* NULL: after Inv_InitNewGameInventory resets inventory and restores tagged EX gear */
    PE_HOOK_FIELD_FOREGROUND, /* PeHookFieldForeground: submit field overlays before DMA. */
    PE_HOOK_MOVE_RESOLVED, /* PeHookMoveResolved: requested and resolved actor step, read-only */
    PE_HOOK_BATTLE_SCRIPT_ASSIGN, /* PeHookBattleScriptAssign: optional branch before a battle script assignment */
    PE_HOOK_BATTLE_SCRIPT_WAYPOINT, /* PeHookBattleScriptWaypoint: optional replacement for a polygon-tested waypoint */
    PE_HOOK_BATTLE_SCRIPT_BRANCH, /* PeHookBattleScriptBranch: optional redirect of a battle script jump */
    PE_HOOK_ENEMY_ATTACK_READY, /* PeHookEnemyAttackReady: return nonzero to retry an unstarted native attack */
    PE_HOOK_ENEMY_AI_DECISION, /* PeHookEnemyAiDecision: accepted native decision change, read-only */
    PE_HOOK_TUNE_UP_COUNTS, /* NULL: Tune-up counted its tools (g_StatBaseTable) or spent one; may correct them */
    PE_HOOK_SCRIPT_PAD, /* PeHookScriptPad: Script_DispatchCmd pad poll; nonzero uses supplied state */
    PE_HOOK_SCENE_END, /* NULL: a field scene stopped running: its last frame is drawn (DrawSync), and nothing
                        * of the next one is loaded yet. Every PE_HOOK_SCENE_START has one after it; a load
                        * that never got to its first frame has one too */
    PE_HOOK_HELD_WEAPON, /* PeHookHeldWeapon: the weapon in Aya's hand is about to be set up, in a battle or
                          * the field; a mod may give it another model and working space of its own */
    PE_HOOK_SAVE_INVENTORY, /* int *: 0 just before the game writes its card file (Save_BuildCardFile), 1 just
                             * after, even when writing failed; appended, previous hook IDs unchanged */
    PE_HOOK_TITLE_UI,    /* PeHookTitleUi: the title screen, three times a frame (see the struct): a mod may
                          * draw over it and take its input; appended, previous hook IDs unchanged */
    PE_HOOK_PLAYER_DEFEAT, /* NULL: Aya fell and no revival saved her, before the battle ends; a positive
                            * result holds the defeat back one frame (asked again the next); appended,
                            * previous hook IDs unchanged */
    PE_HOOK_WEAPON_FIRED, /* NULL: Aya's gun fired a live round; read-only; appended, previous hook IDs unchanged */
    PE_HOOK_VRAM_UPLOAD, /* const RECT *: the game is about to put an image at this place in its texture
                          * memory by a path other than Asset_LoadTimImage (which has PE_HOOK_TIM_UPLOAD);
                          * read-only; appended, previous hook IDs unchanged */
    PE_HOOK_BP_PRICE,    /* PeHookBpPrice: the BP one step of the Bonus Point screen costs (Menu_SpendBonusPoints);
                          * a mod may change it, 0 refuses the step; appended, previous hook IDs unchanged */
    PE_HOOK_AMMO_POOL,   /* PeHookAmmoPool: which ammo pool record a weapon or ammo item uses
                          * (Inv_AmmoPoolIndex); a mod's ammo scheme may pick another; appended */
    PE_HOOK_WEAPON_SHOT, /* PeHookWeaponShot: a live round's shot, then the hits it lands, are about to be
                          * shown; a mod that draws a weapon's shot itself may hide the game's; appended */
    PE_HOOK_EFFECT_PICTURE, /* PeHookEffectPicture: a room's attack effect pictures were just put in place, or an
                          * effect asks where its own is */
    PE_HOOK_MENU_DRAW,   /* PeHookMenuDraw: the menu has put this frame's packets in the draw list (its own, or
                          * the scene's under it); a mod may link packets of its own in; appended, previous hook IDs unchanged */
    PE_HOOK_COUNT
} PeHookId;

typedef enum PeEnemyAiDecisionKind {
    PE_ENEMY_AI_DEFER,
    PE_ENEMY_AI_APPROACH,
    PE_ENEMY_AI_WAYPOINT,
    PE_ENEMY_AI_RANGE_FALLBACK
} PeEnemyAiDecisionKind;

typedef struct PeHookEnemyAiDecision {
    const void *actor;
    PeEnemyAiDecisionKind kind;
    unsigned decision_word; /* next script word, or native attack record for a defer */
    int x, z;              /* accepted coordinates for a waypoint */
} PeHookEnemyAiDecision;

typedef struct PeHookMenuDraw {
    void *order;            /* RenderNativeTag *: the first entry the GPU reads; follow each address */
    int buffer;             /* 0 or 1: which of the two lists; the other may still be drawing */
} PeHookMenuDraw;

typedef struct PeHookEnemyAttackReady {
    const void *actor;
    unsigned record;
} PeHookEnemyAttackReady;

typedef struct PeHookBattleScriptAssign {
    const void *actor;
    const unsigned char *next_instruction;
    int branch_word; /* -1 keeps the assignment; otherwise a word offset from actor script base */
    int value;       /* replacement assignment value when a hook handles it without a branch */
} PeHookBattleScriptAssign;

typedef struct PeHookBattleScriptBranch {
    const void *actor;
    const unsigned char *next_instruction;
    int branch_word;
} PeHookBattleScriptBranch;

typedef struct PeHookBattleScriptWaypoint {
    const void *actor;
    const unsigned char *next_instruction;
    int x, z;
    int require_original_inside;
    int path_checked; /* the hook checked the whole path's floor: a direct move may leave its floor triangle */
} PeHookBattleScriptWaypoint;

typedef struct PeHookMoveResolved {
    const void *actor;
    const char *path; /* diagnostic source */
    int from_x, from_z, requested_x, requested_z, resolved_x, resolved_z;
} PeHookMoveResolved;

typedef struct PeHookFieldForeground {
    int slot;
    void *ordering;     /* RenderNativeTag[4096] */
} PeHookFieldForeground;

typedef struct PeHookFieldBackground {
    int stage;          /* 0: may skip the room's own tiles; 1: may link packets */
    int slot;           /* stage 1: the draw slot (0/1); packets must stay alive until it is shown */
    void *ordering;     /* stage 1: RenderNativeTag[4096], the frame's ordering table */
} PeHookFieldBackground;

typedef struct PeHookFieldCamera {
    const void *player;  /* FieldActor *, or NULL */
    void *matrix;        /* output GteMatrix with Q12 rotation and integer translation */
    int distance;        /* output GTE projection distance in pixels */
    int player_only;     /* preview pose for Aya, with other native models hidden */
    int player_yaw;      /* output model yaw when player_only is set */
} PeHookFieldCamera;

typedef struct PeHookActorDraw {
    void *actor;         /* FieldActor * */
    const void *view;    /* the entity view matrix (GteMatrix, then the projection distance) */
} PeHookActorDraw;

/* The ammo pool record (0..8 of g_InvSpecialItemRecords, -1 none) for `item`: `native` is the
 * game's own choice; a handler may set `pool` to another record. */
typedef struct PeHookAmmoPool {
    const struct ItemDataRecord *item;
    int native, pool;
} PeHookAmmoPool;

/* What the game shows of a round from Aya's gun: `part` says which. The shot (PE_SHOT_ROUND) is its flash
 * and the gun's sound; the hits (PE_SHOT_HIT) are the effect on each enemy it struck. Both start at 1; a
 * handler sets `effect` or `sound` to 0 to leave that out. The round still counts, hits and hurts. */
enum { PE_SHOT_ROUND, PE_SHOT_HIT };
typedef struct PeHookWeaponShot {
    int part, effect, sound;
} PeHookWeaponShot;

typedef struct PeHookStealResult {
    int item, success;
} PeHookStealResult;

/* The medicines Auto Medicine tries, first to last (item ids); natively Full Recover, then
 * Medicine 4 down to Medicine 1. Ids other than those five are skipped. */
typedef struct PeHookAutoMedicine {
    int *order;
    int count;
} PeHookAutoMedicine;

typedef struct PeHookPeRecovery {
    const void *actor;
    int current, maximum;
    int *increment; /* 16.16 native PE units; rates/divisors stay native */
} PeHookPeRecovery;
typedef struct PeHookActionMode {
    const void *actor;
    int mode;
} PeHookActionMode;

typedef struct PeHookEnemyDamage {
    const void *source, *target;
    int *damage;
    int ordinary; /* excludes PE and native instant-kill status effects */
    /* Appended: more enemies this one hit carries (an area hit), up to two, each losing `damage` HP
     * (> 0) when the hit lands, before the aimed one. One already at 0 HP, the aimed one itself and
     * one with no combat state are passed over. The hit's other effects stay on the aimed enemy. */
    struct {
        struct BattleEntity *target;
        int damage;
    } spread[2];
} PeHookEnemyDamage;
typedef struct PeHookTargetPreview {
    const void *object; /* RenderObjectEntity * of the selected target */
    int mode, out_of_range;
    int phase; /* 0 before preparation (restore prior cue), 1 after preparation */
} PeHookTargetPreview;

typedef struct PeHookAtCharge {
    const void *actor;
    int *increment;
} PeHookAtCharge;

/* Stage 0: the effect is about to run (cancel skips all of it, buff strips included).
 * Stage 1: an ailment (poison, confusion, darkness, stiffness) is about to land after
 * the armor's resist roll failed (cancel = resisted; one-use immunity is kept). */
typedef struct PeHookEnemyEffect {
    int effect;          /* ENEMY_EFFECT_* */
    int stage;
    const void *target;  /* Combatant *, the attacked actor */
    int *cancel;
} PeHookEnemyEffect;

/* drain: the PE cost in 16.16 before PE Light (Barrier's cost is already taken). */
typedef struct PeHookSpellDone {
    unsigned spell;
    struct BattleEntity *target;
    void *actor;         /* Combatant *, the caster */
    int hp_before;       /* the caster's HP before the effect */
    int *drain;
} PeHookSpellDone;

typedef struct PeHookEquipmentGuard {
    int kind; /* 0 native value, 1 record, 2 Tools selections, 3 an equipped bag slot's item about to be
               * swapped with one from the active list (`value`: the bag's item) */
    int value;
    const struct ItemDataRecord *record;
    unsigned selection;
} PeHookEquipmentGuard;

/* The factor belongs to the current calculation, not the actor. A handler
 * may change it for this input step only and must not retain its address. */
typedef struct PeHookHpLoss {
    const void *actor;
    int current_hp;
    int *loss;
    unsigned source; /* 1hit,2contact,3periodic,4HP-reduction attack */
    const void *attacker_combatant;
} PeHookHpLoss;

typedef struct PeHookPlayerMove {
    const void *actor;
    int *factor;
    int running;
    int combat;
} PeHookPlayerMove;

typedef struct PeHookPadMap {
    unsigned buttons;
    int *run_mask;
} PeHookPadMap;

/* Stack-local values only; never retain these pointers or alter actor state. */
typedef struct PeHookActorStep {
    const void *actor;
    int *speed;    /* scripted movement speed, NULL for animation */
    int *anim;     /* animation increment, NULL for motion */
} PeHookActorStep;

/* next points just past the current instruction in native loaded bytecode. */
typedef struct PeHookScriptRandom {
    int *start, *end;
    const unsigned int *next;
} PeHookScriptRandom;

/* Caller owns packet allocation, ordering, color and palette. Measurement never uploads.
 * A provider returns nonzero only for a complete token it owns, setting bytes/advance/UV. */
typedef struct PeHookTextGlyph {
    const unsigned char *text;
    unsigned bytes, advance;
    int draw;
    unsigned char u, v;
} PeHookTextGlyph;

typedef struct PeHookTextLookup {
    unsigned table, index; /* table 4 = system messages, 8 = item names, 12 = item descriptions,
                            * 16 = the rest (Text_LookupTable4 / 8 / C / 10), 20 = a battle message
                            * from the boot program, index BATTLE_TEXT_* (Text_LookupBattleMessage) */
    void **text;
    int persistent; /* nonzero: editable name copied into a save; use stable byte glyphs only */
} PeHookTextLookup;

/* The box's text starts after the page's FE <id> and runs to its FF or F9. A replacement must
 * end the same way and outlive the box; the bank itself is left as loaded. */
typedef struct PeHookTextPage {
    const unsigned char *bank; /* the message bank the box reads (g_TextboxMessageSource) */
    unsigned page;             /* the page the script opened */
    unsigned char **message;   /* the text the box will draw */
} PeHookTextPage;

typedef struct PeHookDiscRead {
    unsigned sector;     /* the first sector read, counted from the start of PE.IMG */
    unsigned count;      /* sectors read, 2048 bytes each */
    unsigned char *data; /* where they were read to */
} PeHookDiscRead;

/* The text renderer asks for a stretch's letters. The provider keeps them alive until the active
 * language changes. */
typedef struct PeHookTextStretch {
    unsigned id;              /* F1 C6 hi lo: hi * 240 + lo */
    const unsigned *letters;  /* provider: Unicode, in reading order */
    unsigned count;
} PeHookTextStretch;

/* The text renderer asks how a Unicode letter draws, before the game's own English set. A provider
 * either names a one-byte game code that draws it, or puts it in a 12 x 12 cell of the font page
 * (only when draw is nonzero: measuring never uploads) and gives that cell and the advance. In
 * menus it may cut the cell as the game cuts its own letters: u from the first inked column, w
 * columns wide. */
typedef struct PeHookTextLetter {
    unsigned style;           /* PeTextStyle */
    unsigned letter;          /* Unicode; 0 when `paged` names the letter instead */
    unsigned paged;           /* a two-byte name letter (FB-FE then a byte): (page byte - FA) << 8
                               * | byte; the provider gives its Unicode letter's drawing, else 0 */
    int draw;
    int code;                 /* provider: the game code (0x00-0xF0) that draws it, or -1. For a
                               * `paged` letter it also sets `letter` to the Unicode letter */
    unsigned char u, v;       /* provider, when code is -1: the cell on font page 0 */
    unsigned advance;         /* provider, when code is -1 */
    unsigned char w;          /* provider, when code is -1: columns drawn from u (0: all 12) */
} PeHookTextLetter;

/* Asked once per line drawn and for each one-byte letter in a right-to-left line. */
typedef struct PeHookTextScript {
    unsigned code;            /* a one-byte game code (0x4D-0xF0), or ~0u to ask only `rtl` */
    int rtl;                  /* provider: nonzero when the pack in use reads right to left */
    unsigned letter;          /* provider: the Unicode letter `code` draws in that pack, else 0 */
} PeHookTextScript;

typedef struct PeHookRewards {
    int exp;
    struct BattleRewardSlot *list; /* 10 entries, id 0 ends */
} PeHookRewards;

typedef struct PeHookInvCommand {
    int command, value;
    int result; /* a handler returning nonzero replaces the command with this result */
} PeHookInvCommand;

typedef struct PeHookEquipRow {
    const struct ItemDataRecord *entry;
    unsigned char **text;
} PeHookEquipRow;

typedef struct PeHookToolTransfer {
    unsigned selection; /* the donor's saved selection; the target is the other one */
    int modifier;       /* >= 0: that mod moves; < 0: the + bonuses move */
    int flags;          /* bit 0: Super Tool (the donor survives) */
    int cost;
} PeHookToolTransfer;

typedef struct PeHookScriptPad {
    int mode;           /* Script_DispatchCmd mode: 0 held, 1 pressed, 2 released */
    unsigned mask;      /* button mask queried by the room script */
    unsigned state;     /* pad bitfield evaluated against mask */
} PeHookScriptPad;

typedef struct PeHookSpell {
    unsigned spell;           /* Parasite Energy power index */
    struct BattleEntity *target;
} PeHookSpell;

/* A new game, of any kind: the title's New Game or Tutorial (the title's choice, in the boot loop),
 * or the EX Game (Inv_DispatchCommand INV_CMD_START_NEW_GAME, which the host sends on as this). */
typedef enum PeNewGameKind {
    PE_NEW_GAME_TITLE = 1,     /* the title's New Game (MenuCard_RunListScreen result 1) */
    PE_NEW_GAME_EX = 2,        /* the EX Game, from a Clear Data save */
    PE_NEW_GAME_TUTORIAL = 3,  /* MenuCard_RunListScreen result 3 */
} PeNewGameKind;

typedef struct PeHookEnemyField {
    struct FieldActor *actor;
    int code;  /* field code, 0x28+ (battle/context.c) */
    int value;
} PeHookEnemyField;

typedef struct PeHookEffectPicture {
    int type;  /* the effect's picture type (its script slot); -1: the room's pictures were just loaded */
    int place; /* 0 or 1: the upper or lower half of the effect page, -1: the room has none; may be changed */
} PeHookEffectPicture;

typedef struct PeHookEnemyPower {
    struct FieldActor *actor;
    int power;
} PeHookEnemyPower;

typedef struct PeHookBpPrice {
    int stat;                            /* 0 Attack, 1 Range, 2 Bullets (on item); 5 Active Time, 6 Item Capacity */
    const struct ItemDataRecord *item;   /* the record being raised (stats 0 to 2), else unused */
    int value;                           /* stats 5 and 6: Aya's stat value before this step */
    int refund;                          /* 1: a step taken back in the same screen (no limit applies) */
    int price;                           /* in: the game's 100; out: what the step costs, 0 refuses it */
} PeHookBpPrice;

/* What PE_HOOK_TITLE_FRAME's handler asks the title to do. Any other nonzero value leaves as Continue,
 * as before. */
typedef enum PeTitleRequest {
    PE_TITLE_STAY = 0,
    PE_TITLE_CONTINUE = 1,       /* a save is already in the runtime: leave the way Continue does */
    PE_TITLE_START_IMPORTED = 2, /* start a new game without its opening movie: a mod plays another
                                  * game in it (PE_HOOK_NEW_GAME follows, kind PE_NEW_GAME_TITLE) */
    PE_TITLE_LOAD_IMPORTED = 3   /* open the card's load screen, as Load does, for a mod's imported game */
} PeTitleRequest;

typedef struct PeHookNewGame {
    int kind; /* PeNewGameKind */
} PeHookNewGame;

typedef struct PeHookInit {
    int interactive;        /* 0 for headless runs: no window, no menus */
    const char *prefs_file; /* per-user preferences file; mods keep their files beside it */
} PeHookInit;

typedef struct PeHookInventoryRow {
    struct MenuWidgetNode *node;
    int slot;
    int *dimmed;
} PeHookInventoryRow;

typedef struct PeHookPowerCost {
    int power;
    int *cost; /* integer PE points before the native armor discount */
} PeHookPowerCost;

typedef struct PeHookPowerAvailable {
    int power;    /* Parasite Energy power index (0 Heal 1 .. 19 Liberate) */
    int *enabled; /* the game's answer (PE, HP, ammo); a mod may clear it */
} PeHookPowerAvailable;

typedef struct PeHookListRows {
    struct MenuWidgetNode *node;
    int *count;
} PeHookListRows;

typedef struct PeHookEquipEffect {
    int effect; /* lower five bits of the equipment modifier */
    int armor;  /* 0 = weapon, 1 = armor */
} PeHookEquipEffect;

typedef struct PeHookMenuAction {
    int action;                   /* 0-8 the game's rows; 9 = a row past the last one */
    struct MenuWidgetNode *list;  /* the main list node */
} PeHookMenuAction;

/* The panel's update and the list's draw and rows may be replaced; g_MenuItemActionStateTable
 * [context] gives the game's action of each row. */
typedef struct PeHookItemActions {
    struct MenuWidgetNode *panel; /* update = Menu_StepEquipScreen */
    struct MenuWidgetNode *list;  /* draw = Menu_DrawContextActionList, 3 rows */
    int context;                  /* g_MenuItemActionContext: 0 consumables, 1 and 2 others */
    int list_id, slot;            /* g_MenuActiveItemList (0 = Aya's bag), g_MenuActiveItemSlot */
} PeHookItemActions;

typedef struct PeHookItemActionRow {
    struct MenuWidgetNode *list;
    int row;
} PeHookItemActionRow;

typedef struct PeHookQuickSendStack {
    int from_mode, from_index, vacancy;
    int amount; /* zero queries, positive commits exactly that many */
    int count, capacity, moved;
} PeHookQuickSendStack;

/* Removing the item on slot `index` of the active list (g_InvItemPtr). A handler that keeps the
 * slot (it took one copy off a stack) sets result to the item id it gave and returns nonzero. */
typedef struct PeHookItemRemove {
    int index;
    int result;
} PeHookItemRemove;

/* Inv_RebuildWithSlotLimit's arguments: modes 0x33 (Aya's bag, by transfer-list index) and 0x34
 * (the open storage list, g_InvActiveItemList). */
typedef struct PeHookStorageTransfer {
    int from_mode, from_index, to_mode, to_index;
    int result;  /* returned by the game when a handler returns nonzero */
} PeHookStorageTransfer;

/* After Menu_DrawActiveListSlot / Menu_DrawArmorItemDetail drew row `index` of `list`, with the
 * draw cursor back at the row's start. */
typedef struct PeHookSlotDrawn {
    const short *list;
    int index;
} PeHookSlotDrawn;

typedef struct PeHookMainMenuIcon {
    int row;     /* the list row */
    int action;  /* 0-8 the game's rows; 9 = a row past the last one */
    int sprite;  /* action + 0x56; may be changed; -1: the handler drew the icon itself */
} PeHookMainMenuIcon;

/* Render_SetupEntityPrims reads the model and keeps pointers into both, so what a mod gives must
 * stay until the next of these. The space has to fit the model (pe1_weapon_pack.h counts it). */
typedef struct PeHookHeldWeapon {
    struct RenderObjectHeader *model;
    unsigned char *packets;
    int in_battle;        /* read only */
} PeHookHeldWeapon;

/* The title screen. stage 0: before the opening movie; 1: each frame before the menu reads the pad;
 * 2: each frame after the screen is drawn, before VSync (a mod may draw over the RGB24 page). Fields
 * marked out are read back at that stage only. */
typedef struct PeHookTitleUi {
    int stage;
    int title_mode;       /* 1 the title screen; 0 the in-game card screen (stage 1 and 2 aren't called there) */
    int menu_ready;       /* stages 1 and 2: the title's top menu rows take input */
    int page;             /* stages 1 and 2: g_MemcardScreenPage (0 shows y=240, 1 shows y=0) */
    unsigned pad;         /* stage 1: Draw_RemapStatusFlags() */
    int suppress_native;  /* out, stage 1: nonzero skips the menu's own input this frame */
    int reset_timer;      /* out, stage 1: nonzero holds the idle timer at 0 (no demo movie) */
    int skip_intro_video; /* out, stage 0: nonzero skips the opening movie */
    int skip_redraw;      /* out, stage 1: nonzero skips the menu's own images this frame */
} PeHookTitleUi;

/* The card dialog while it is an imported game's (mods/host/pe_imported_saves.h). */
typedef struct PeCardDialogView {
    int port;      /* -1: choosing a card (cursor 0 card 1, 1 card 2, 2 leave), else that card's files */
    int cursor;    /* the card or file the cursor is on */
    int top;       /* the first file the list shows */
    int busy;      /* the card is being read or written */
    int other;     /* another box (a question, an error) is over the dialog */
    int load;      /* 1 the load dialog, 0 the save dialog */
} PeCardDialogView;

#ifdef PE_MODS
#include <stddef.h>
int pe_host_init(const PeHookInit *init);
int pe_hook_dispatch(int id, void *ctx);
/* Crash report Mods section: the mods and their state, and the mod code that was running.
 * Runs inside the crash handler, so it only reads values. */
void pe_mod_crash_describe(char *out, size_t size, int on_game_thread);
/* Crash report room snapshot: runs the save write hook into block (a zeroed
 * 8 KB card block) as a real save would, when a room starts. -1 while mod code
 * is running; the block stays zeroed. */
int pe_mod_snapshot_save_tail(unsigned char *block);
#define PE_RECOVERY_NATIVE_SIZE (0x12E4u+0x8A8u)
#define PE_RECOVERY_COMPANION_MAX 8192u
typedef struct PeModRecoverySnapshot {
    unsigned version, companion_size, checksum;
    unsigned char card[8192], companion[PE_RECOVERY_COMPANION_MAX];
} PeModRecoverySnapshot;
/* Coherent room recovery copy; game-thread only, with no mod callback/allocation/file I/O. */
int pe_mod_snapshot_recovery(const unsigned char *native,unsigned native_size,PeModRecoverySnapshot *out);
/* Native card publication boundary: companion data is staged before the native checksum. */
void pe_mod_bind_native(void);
int pe_mod_save_path(const char *mapped_path);
int pe_mod_load_admit(const char *mapped_path,const unsigned char *block);
/* Imported games' saves (mods/host/pe_imported_saves.c): the card list asks each provider what a save
 * is as it reads the card, and the imported load dialog admits only the selected game's saves. */
void pe_imported_saves_scan(unsigned port, int slot, const char *mapped_path);
void pe_imported_saves_forget(unsigned port, int slot);
const char *pe_imported_saves_location(unsigned port, int slot);   /* NULL: none */
int pe_imported_saves_selected(unsigned port, int slot);          /* 1: the selected game's save */
int pe_imported_saves_admit(const char *mapped_path, const unsigned char *block);   /* 0, or -1 */
void pe_mod_save_committed(const char *mapped_path);
void pe_mod_save_cancelled(void);
int pe_mod_save_publish(const char *temporary,const char *target);
int pe_mod_equipment_guard(int native_value);
int pe_mod_tool_guard(unsigned selection);
struct ItemDataRecord;
int pe_mod_equipment_record_guard(const struct ItemDataRecord *record);
#define PE_HOOK(id, ctx) \
    ((id) == PE_HOOK_INIT ? pe_host_init((const PeHookInit *)(const void *)(ctx)) : pe_hook_dispatch((id), (ctx)))
#else
#define PE_HOOK(id, ctx) ((void)0, 0)
#endif

#endif
