/* The RE2 room script interpreter. See pe_re_scd.h. The handlers follow bio2-ds's SCE1.C in what
 * they do (read for behaviour, written here independently). */
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "pe_re_scd.h"
#include "pe_re2_decomp.h"
#include "pe_re_zone.h"
#include "pe_imp_rdt.h"
#include "pe_imp_room.h"
#include "pe_imp_rig.h"
#include "re_encounter_rooms.h"

/* Opcode numbers come from the decompilation (pe_re2_decomp.h, generated: see docs/RE2_SCRIPT_COMMANDS.md). */
enum {
    OP_NOP = PE_RE2_OP_NOP_00, OP_EVT_END = PE_RE2_OP_EVT_END, OP_EVT_NEXT = PE_RE2_OP_EVT_NEXT, OP_EVT_CHAIN = PE_RE2_OP_EVT_CHAIN, OP_EVT_EXEC = PE_RE2_OP_EVT_EXEC, OP_EVT_KILL = PE_RE2_OP_EVT_KILL,
    OP_IF = PE_RE2_OP_IFEL_CK, OP_ELSE = PE_RE2_OP_ELSE_CK, OP_ENDIF = PE_RE2_OP_ENDIF, OP_SLEEP = PE_RE2_OP_SLEEP, OP_SLEEPING = PE_RE2_OP_SLEEPING, OP_WSLEEP = PE_RE2_OP_WSLEEP,
    OP_WSLEEPING = PE_RE2_OP_WSLEEPING, OP_FOR = PE_RE2_OP_FOR, OP_NEXT = PE_RE2_OP_NEXT, OP_WHILE = PE_RE2_OP_WHILE, OP_EWHILE = PE_RE2_OP_EWHILE, OP_DO = PE_RE2_OP_DO,
    OP_EDWHILE = PE_RE2_OP_EDWHILE, OP_SWITCH = PE_RE2_OP_SWITCH, OP_CASE = PE_RE2_OP_CASE, OP_DEFAULT = PE_RE2_OP_DEFAULT, OP_ESWITCH = PE_RE2_OP_ESWITCH, OP_GOTO = PE_RE2_OP_GOTO,
    OP_GOSUB = PE_RE2_OP_GOSUB, OP_RETURN = PE_RE2_OP_RETURN, OP_BREAK = PE_RE2_OP_BREAK, OP_FOR2 = PE_RE2_OP_FOR2,
    OP_CK = PE_RE2_OP_CK, OP_SET = PE_RE2_OP_SET, OP_CMP = PE_RE2_OP_CMP, OP_SAVE = PE_RE2_OP_SAVE, OP_COPY = PE_RE2_OP_COPY, OP_CALC = PE_RE2_OP_CALC, OP_CALC2 = PE_RE2_OP_CALC2,
    OP_MESSAGE_ON = PE_RE2_OP_MESSAGE_ON, OP_AOT_SET = PE_RE2_OP_AOT_SET, OP_DOOR_AOT_SE = PE_RE2_OP_DOOR_AOT_SET, OP_AOT_RESET = PE_RE2_OP_AOT_RESET, OP_ITEM_AOT_SET = PE_RE2_OP_ITEM_AOT_SET,
    OP_AOT_ON = PE_RE2_OP_AOT_ON, OP_SCE_KEY_CK = PE_RE2_OP_SCE_KEY_CK, OP_SCE_TRG_CK = PE_RE2_OP_SCE_TRG_CK, OP_BGM_CONTROL = PE_RE2_OP_SCE_BGM_CONTROL, OP_BGM_TABLE_SET = PE_RE2_OP_SCE_BGMTBL_SET, OP_KEEP_ITEM_CK = PE_RE2_OP_KEEP_ITEM_CK, OP_ITEM_LOST = PE_RE2_OP_SCE_ITEM_LOST,
    OP_ITEM_GET = PE_RE2_OP_SCE_ITEM_GET, OP_ITEM_CK_LOST = PE_RE2_OP_SCE_ITEM_LOST2, OP_SCE_EM_SET = PE_RE2_OP_SCE_EM_SET, OP_CUT_CHG = PE_RE2_OP_CUT_CHG, OP_CUT_OLD = PE_RE2_OP_CUT_OLD,
    OP_CUT_AUTO = PE_RE2_OP_CUT_AUTO, OP_ESPR_ON = PE_RE2_OP_SCE_ESPR_ON, OP_ESPR_KILL = PE_RE2_OP_SCE_ESPR_KILL,
    OP_ESPR_ON2 = PE_RE2_OP_SCE_ESPR_ON2, OP_ESPR_KILL2 = PE_RE2_OP_SCE_ESPR_KILL2,
    OP_PLC_MOTION = PE_RE2_OP_PLC_MOTION, OP_PLC_DEST = PE_RE2_OP_PLC_DEST, OP_PLC_FLG = PE_RE2_OP_PLC_FLG,
    OP_PLC_ROT = PE_RE2_OP_PLC_ROT, OP_PLC_CNT = PE_RE2_OP_PLC_CNT, OP_PLC_STOP = PE_RE2_OP_PLC_STOP, OP_WORK_SET = PE_RE2_OP_WORK_SET, OP_POS_SET = PE_RE2_OP_POS_SET, OP_DIR_SET = PE_RE2_OP_DIR_SET,
    OP_MEMBER_SET = PE_RE2_OP_MEMBER_SET, OP_MEMBER_SET2 = PE_RE2_OP_MEMBER_SET2, OP_MEMBER_COPY = PE_RE2_OP_MEMBER_COPY, OP_MEMBER_CMP = PE_RE2_OP_MEMBER_CMP, OP_MEMBER_CALC = PE_RE2_OP_MEMBER_CALC,
    OP_MEMBER_CALC2 = PE_RE2_OP_MEMBER_CALC2, OP_WORK_COPY = PE_RE2_OP_WORK_COPY, OP_SCA_ID_SET = PE_RE2_OP_SCA_ID_SET, OP_PLC_RET = PE_RE2_OP_PLC_RET,
    OP_SPEED_SET = PE_RE2_OP_SPEED_SET, OP_ADD_SPEED = PE_RE2_OP_ADD_SPEED, OP_ADD_ASPEED = PE_RE2_OP_ADD_ASPEED, OP_OBJ_MODEL_SET = PE_RE2_OP_OBJ_MODEL_SET,
    OP_MOVIE_ON = PE_RE2_OP_MOVIE_ON, OP_SPLC_RET = PE_RE2_OP_SPLC_RET, OP_SPLC_SCE = PE_RE2_OP_SPLC_SCE, OP_SCE_RND = PE_RE2_OP_SCE_RND, OP_CUT_REPLACE = PE_RE2_OP_CUT_REPLACE,
    OP_AOT_SET_4P = PE_RE2_OP_AOT_SET_4P, OP_DOOR_AOT_SET_4P = PE_RE2_OP_DOOR_AOT_SET_4P, OP_ITEM_AOT_SET_4P = PE_RE2_OP_ITEM_AOT_SET_4P,
    OP_DIR_CK = PE_RE2_OP_DIR_CK, OP_CUT_BE_SET = PE_RE2_OP_CUT_BE_SET, OP_ITEM_CMP = PE_RE2_OP_SCE_ITEM_CMP, OP_EM_POS_CK = PE_RE2_OP_SCE_EM_POS_CK, OP_POISON_CK = PE_RE2_OP_POISON_CK,
    OP_BREAK_POINT = PE_RE2_OP_BREAK_POINT, OP_WEAPON_CHG = PE_RE2_OP_WEAPON_CHG, OP_SE_VOL = PE_RE2_OP_SE_VOL, OP_FADE_SET = PE_RE2_OP_SCE_FADE_SET, OP_FADE_ADJUST = PE_RE2_OP_SCE_FADE_ADJUST, OP_SHAKE_ON = PE_RE2_OP_SCE_SHAKE_ON, OP_PLC_HEAL = PE_RE2_OP_PLC_HEAL, OP_POISON_CLR = PE_RE2_OP_POISON_CLR, OP_EVT_NEXT2 = PE_RE2_OP_EVT_NEXT2,
    OP_FLR_SET = PE_RE2_OP_FLR_SET, OP_SUPER_SET = PE_RE2_OP_SUPER_SET, OP_SUPER_RESET = PE_RE2_OP_SUPER_RESET, OP_SUPER_ON = PE_RE2_OP_SUPER_ON, OP_PARTS_SET = PE_RE2_OP_PARTS_SET,
    OP_RBJ_RESET = PE_RE2_OP_RBJ_RESET, OP_PLC_NECK = PE_RE2_OP_PLC_NECK, OP_KAGE_SET = PE_RE2_OP_KAGE_SET, OP_COL_CHG_SET = PE_RE2_OP_COL_CHG_SET, OP_PLC_GUN = PE_RE2_OP_PLC_GUN,
    OP_PLC_GUN_EFF = PE_RE2_OP_PLC_GUN_EFF, OP_LIGHT_POS_SET = PE_RE2_OP_LIGHT_POS_SET, OP_LIGHT_KIDO_SET = PE_RE2_OP_LIGHT_KIDO_SET, OP_LIGHT_COLOR_SET = PE_RE2_OP_LIGHT_COLOR_SET,
    OP_LIGHT_POS_SET2 = PE_RE2_OP_LIGHT_POS_SET2, OP_LIGHT_KIDO_SET2 = PE_RE2_OP_LIGHT_KIDO_SET2, OP_LIGHT_COLOR_SET2 = PE_RE2_OP_LIGHT_COLOR_SET2, OP_MIRROR_SET = PE_RE2_OP_MIRROR_SET,
    OP_MIZU_DIV_SET = PE_RE2_OP_MIZU_DIV_SET, OP_SCR_MOVE = PE_RE2_OP_SCE_SCR_MOVE, OP_LINE_START = PE_RE2_OP_SCE_LINE_START, OP_LINE_MAIN = PE_RE2_OP_SCE_LINE_MAIN, OP_LINE_END = PE_RE2_OP_SCE_LINE_END,
    OP_DOOR_MODEL_SET = PE_RE2_OP_DOOR_MODEL_SET, OP_ESPR_CONTROL = PE_RE2_OP_SCE_ESPR_CONTROL, OP_ESPR_TASK = PE_RE2_OP_SCE_ESPR_TASK, OP_ESPR3D_ON = PE_RE2_OP_SCE_ESPR3D_ON,
    OP_ESPR3D_ON2 = PE_RE2_OP_SCE_ESPR3D_ON2, OP_VIB_SET0 = PE_RE2_OP_VIB_SET0, OP_VIB_SET1 = PE_RE2_OP_VIB_SET1, OP_VIB_FADE_SET = PE_RE2_OP_VIB_FADE_SET, OP_ST_MAP_HINT = PE_RE2_OP_ST_MAP_HINT,
    OP_ITEM_AOT_SET2 = PE_RE2_OP_ITEM_AOT_SET2, OP_SCE_EM_SET2 = PE_RE2_OP_SCE_EM_SET2, OP_SE_ON = PE_RE2_OP_SE_ON
};

#define SCRIPT_INIT 16                         /* RDT sections */
#define SCRIPT_MAIN 17
#define BUDGET_ENTRY 20000
#define BUDGET_TICK 6000
#define BUDGET_TASK 800                        /* a task that won't yield gives up its frame */

enum { FALSE_COND = 0, CONTINUE = 1, YIELD = 2 };

uint32_t pe_re_scd_skips[256];

int pe_re_flag(const PeReFlags *f, unsigned group, unsigned bit) {
    return group < PE_RE_FLAG_GROUPS && bit < 256 && (f->bits[group][bit >> 3] >> (bit & 7) & 1);
}
void pe_re_flag_set(PeReFlags *f, unsigned group, unsigned bit, int on) {
    if (group >= PE_RE_FLAG_GROUPS || bit >= 256) return;
    if (on) f->bits[group][bit >> 3] |= (uint8_t)(1u << (bit & 7));
    else f->bits[group][bit >> 3] &= (uint8_t)~(1u << (bit & 7));
}
int pe_re_map_bit(unsigned stage, unsigned room) {
    return stage < 8 && room < 32 ? (int)((stage << 5) | room) : -1;
}

static uint32_t le16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
static int16_t s16(const uint8_t *p) { return (int16_t)le16(p); }

typedef struct {
    const uint8_t *rdt;
    uint32_t size;
    const PeImpRoomLogic *logic;               /* the room's zones, for Water_ck */
    PeReFlags *flags;
    const PeReScdHost *host;
    PeReScdRun *run;
    int budget;
    int door;                                  /* a door file's script (DOOR.C): tasks 10-13 are run->task[0-3] */
} Vm;

/* SND.C Snd_se_stad: SE `se`'s 4-byte EDT entry (id_check, pan_prog, tone_pri, monopoly; all 0xFF for
 * none) names program pan_prog & 0x7F, tone tone_pri >> 4 and monopoly >> 5 more tones after it; each
 * tone's VagAtr in the VAB header (0x820 + program * 512 + tone * 32) holds its wave, one-based, at +22
 * (the importer's waveNN). Returns how many waves it wrote to `out`. */
unsigned pe_re_se_waves(const uint8_t *edt, uint32_t edt_len, unsigned se, const uint8_t *vh, uint32_t vh_len,
                        uint8_t out[8])
{
    if (!edt || !vh || (se + 1) * 4 > edt_len || vh_len < 0x820 || memcmp(vh, "pBAV", 4)) return 0;
    const uint8_t *e = edt + se * 4;
    if (e[0] == 0xFF && e[1] == 0xFF && e[2] == 0xFF && e[3] == 0xFF) return 0;
    const unsigned program = e[1] & 0x7F, waves = le16(vh + 22);
    unsigned tone = e[2] >> 4, n = 0;
    for (unsigned k = 0; k <= (unsigned)(e[3] >> 5) && tone < 16 && n < 8; k++, tone++) {
        const uint32_t at = 0x820 + program * 512 + tone * 32;
        if (at + 24 > vh_len) break;
        const unsigned wave = le16(vh + at + 22);
        if (wave && wave <= waves) out[n++] = (uint8_t)wave;
    }
    return n;
}

/* the room's bank (2, ROOM.C's pEdt0 and pVh0: RDT sections 0 and 1) */
static unsigned room_se_waves(const Vm *vm, unsigned se, uint8_t out[8])
{
    uint32_t eo, el, vo, vl;
    if (pe_imp_rdt_section(vm->rdt, vm->size, 0, &eo, &el) || pe_imp_rdt_section(vm->rdt, vm->size, 1, &vo, &vl))
        return 0;
    return pe_re_se_waves(vm->rdt + eo, el, se, vm->rdt + vo, vl, out);
}

/* procedure `proc` of script `script` (0 init, 1 main): where it starts in the room file, or 0 */
static uint32_t proc_start(const Vm *vm, int script, unsigned proc) {
    const uint32_t off = vm->run->sec[script], len = vm->run->len[script];
    if (!off || len < 2) return 0;
    const uint32_t count = le16(vm->rdt + off) / 2;
    if (!count || count * 2 > len || proc >= count) return 0;
    const uint32_t a = le16(vm->rdt + off + 2 * proc);
    return a < len ? off + a : 0;
}

/* work_set's object (WORK_TYPE_*: 1 player, 2 partner, 3 enemy n, 4 scene object n, 5 door n) */
static int work_slot(unsigned kind, int n) {
    switch (kind) {
    case 1: return 0;
    case 2: return 1;
    case 3: return n >= 0 && n < 16 ? 2 + n : -1;
    case 4: return n >= 0 && n < 32 ? 18 + n : -1;
    case 5: return n >= 0 && n < 14 ? 50 + n : -1;
    default: return -1;
    }
}

static int enemy_work(int work) {
    return work >= 2 && work < 2 + PE_RE_ENEMIES_MAX;
}

static int walking_mode(unsigned mode) {
    return mode == 4 || mode == 5 || mode == 7 || mode == 8 || mode == 9;
}

/* RE2's per-actor walk speeds and turn steps, as (speed, turn) per row (SPL_TBL.H Subpl_walk, Subpl_run,
 * Subpl_back, Subpl_ato, Subpl_dir; values studied from bio2-ds). Row: Id - 0x40 for people, Id + 0x10
 * for the players. Units: room units and 4096ths of a turn per 30 Hz tick. */
static const uint8_t k_walk[32][2] = {
    {0x14, 0x10}, {0x46, 0x30}, {0x14, 0x10}, {0x46, 0x30}, {0x3C, 0x30}, {0x32, 0x30}, {0x3C, 0x30}, {0x41, 0x30},
    {0x3C, 0x30}, {0x41, 0x30}, {0x1E, 0x10}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0x32, 0x30},
    {0x4B, 0x30}, {0x46, 0x30}, {0x4B, 0x30}, {0x46, 0x30}, {0x4B, 0x30}, {0x46, 0x30}, {0x4B, 0x30}, {0x46, 0x30},
    {0x4B, 0x30}, {0x46, 0x30}, {0x4B, 0x30}, {0x4B, 0x30}, {0x4B, 0x30}, {0x4B, 0x30}, {0x46, 0x30}, {0x32, 0x30}};
static const uint8_t k_run[32][2] = {
    {0x1E, 0x1E}, {0xDC, 0x48}, {0x1E, 0x1E}, {0xDC, 0x48}, {0xBE, 0x48}, {0x78, 0x40}, {0xBE, 0x48}, {0xAA, 0x48},
    {0xA0, 0x3C}, {0xAA, 0x48}, {0x1E, 0x1E}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0x78, 0x40},
    {0xC8, 0x48}, {0xD2, 0x48}, {0xC8, 0x48}, {0xD2, 0x48}, {0xC8, 0x48}, {0xD2, 0x48}, {0xC8, 0x48}, {0xD2, 0x48},
    {0xC8, 0x48}, {0xD2, 0x48}, {0xC8, 0x48}, {0xC8, 0x48}, {0xC8, 0x48}, {0xC8, 0x48}, {0xDC, 0x48}, {0x78, 0x40}};
static const uint8_t k_back[32][2] = {
    {0x19, 0x10}, {0x37, 0x30}, {0x19, 0x10}, {0x37, 0x30}, {0x37, 0x30}, {0x23, 0x30}, {0x37, 0x30}, {0x37, 0x30},
    {0x37, 0x30}, {0x37, 0x30}, {0x19, 0x10}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0x23, 0x30},
    {0x46, 0x30}, {0x41, 0x30}, {0x46, 0x30}, {0x41, 0x30}, {0x46, 0x30}, {0x41, 0x30}, {0x46, 0x30}, {0x41, 0x30},
    {0x46, 0x30}, {0x41, 0x30}, {0x46, 0x30}, {0x46, 0x30}, {0x46, 0x30}, {0x46, 0x30}, {0x37, 0x30}, {0x23, 0x30}};
static const uint8_t k_side[32][2] = {
    {0x0A, 0x08}, {0x2D, 0x30}, {0x0A, 0x08}, {0x2D, 0x30}, {0x28, 0x30}, {0x1E, 0x28}, {0x28, 0x30}, {0x28, 0x28},
    {0x28, 0x28}, {0x28, 0x28}, {0x0A, 0x08}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0x1E, 0x28},
    {0x28, 0x30}, {0x2D, 0x30}, {0x28, 0x30}, {0x2D, 0x30}, {0x28, 0x30}, {0x2D, 0x30}, {0x28, 0x30}, {0x2D, 0x30},
    {0x28, 0x30}, {0x2D, 0x30}, {0x28, 0x30}, {0x28, 0x30}, {0x28, 0x30}, {0x28, 0x30}, {0x2D, 0x30}, {0x1E, 0x28}};
static const uint8_t k_turn[32] = {
    0x20, 0x58, 0x20, 0x58, 0x58, 0x50, 0x58, 0x58, 0x58, 0x58, 0x20, 0, 0, 0, 0, 0x50,
    0x60, 0x60, 0x60, 0x60, 0x60, 0x60, 0x60, 0x60, 0x60, 0x60, 0x60, 0x60, 0x60, 0x60, 0x58, 0x50};

/* Plc_dest's speed and turn for a mode (SCE2.C, SPL_SCE.C): 0 when the row or mode has none. */
static int retail_walk(PeReActorDestination *d, int row) {
    if (row < 0 || row >= 32) return 0;
    const uint8_t *e = d->mode == 4 ? k_walk[row] : d->mode == 5 ? k_run[row] : d->mode == 7 ? k_back[row] :
                       d->mode == 8 ? k_side[row] : NULL;
    if (d->mode == 9) d->speed = 0, d->turn = k_turn[row];
    else if (e) d->speed = (int16_t)(d->mode == 7 || d->mode == 8 ? -e[0] : e[0]), d->turn = e[1];
    else return 0;
    if (!d->turn) return 0;
    d->retail = 1;
    d->phase = d->mode == 7 || d->mode == 8;   /* Spl_sce07/08 only walk */
    return 1;
}

/* work_copy's patch at `at`, or the empty slot it would go in (open addressing; never full) */
static int patch_slot(const PeReScdRun *r, uint32_t at) {
    int k = (int)((at * 2654435761u) >> 23) & (PE_RE_PATCHES - 1);
    while (r->patch[k].at && r->patch[k].at != at) k = (k + 1) & (PE_RE_PATCHES - 1);
    return k;
}

/* Sce_rnd_set (SCE0.C): the scripts' random value, a 32-bit sequence seeded once (0x138201C3, as
 * Sce_test_init does); its low half lands in Sce_random each frame, at room entry and on sce_rnd. */
static uint32_t s_random_base = 0x138201C3u;
static void roll_random(PeReFlags *flags) {
    const uint32_t d1 = s_random_base << 1;
    s_random_base = ((s_random_base + (d1 >> 16)) & 0xFFFFu) + (d1 & 0xFFFF0000u);
    flags->work[PE_RE_WORK_RANDOM] = (int16_t)s_random_base;
}

/* plc_motion's clip as Spl_Scenario plays it: mode -> bank (SPL_SCE.C Spl_sce00-0d), Sce_flg -> loop and
 * speed (Spl_sce_mv00/04: HOLD_STEP loops, DUAL_MOVE steps twice, SKIP_GATE every other frame). */
static PeReSceneMotion scripted_clip(const uint8_t *ins, int by_mode) {
    const unsigned mode = ins[1], flags = ins[3];
    return (PeReSceneMotion){
        .active = 1, .direct = 1, .move = ins[2], .mode = (uint8_t)mode,
        .bank = by_mode ? (uint8_t)(mode >= 10 ? mode - 10 : mode) : PE_RE_CLIP_LEGACY,
        .loop = (flags & 4) != 0, .speed = (uint8_t)(flags & 8 ? 2 : flags & 0x10 ? 0 : 1)
    };
}
/* A clip a person's scenario routine plays, looping (SPL_SCE.C): from sub bank 0 the walk (move 0), run
 * (1) and idle (2) of Spl_sce04-06 and 09; from the own bank (the Kan/Seq Spl_Scenario is handed, SPL.C)
 * the back step (move 0) of Spl_sce07 and the slow back step (move 1) of Spl_sce08. */
static void partner_life_set(PeReFlags *f, int life, int poisoned);
static PeReSceneMotion routine_clip(unsigned bank, unsigned move) {
    return (PeReSceneMotion){.active = 1, .direct = 1, .move = (uint8_t)move, .mode = (uint8_t)bank,
                             .bank = (uint8_t)bank, .loop = 1, .speed = 1, .routine = 1};
}
/* Plc_dest's clip for a walking mode: 7 and 8 step back with their own clips, played forward. */
static PeReSceneMotion walk_clip(unsigned mode) {
    return mode == 7 ? routine_clip(PE_RE_CLIP_OWN, 0) : mode == 8 ? routine_clip(PE_RE_CLIP_OWN, 1)
                     : routine_clip(PE_RE_CLIP_SUB0, 0);
}
static void clip_step(PeReSceneMotion *m) {
    if (!m->active || !m->direct) return;
    if (m->ticks < UINT16_MAX) m->ticks++;
    const unsigned step = m->speed == 2 ? 2u : m->speed == 1 ? 1u : (m->half ^= 1);
    m->elapsed = (uint16_t)(m->elapsed + step < UINT16_MAX ? m->elapsed + step : UINT16_MAX);
}
static int clip_mode_ok(unsigned mode) { return mode <= 3 || (mode >= 10 && mode <= 13); }   /* 4-9: plc_dest's walks */

static int16_t *member(Vm *vm, const PeReScdTask *t, unsigned m) {
    static int16_t scratch;
    if (t->work < 0 || m >= PE_RE_MEMBERS) { scratch = 0; return &scratch; }
    return &vm->run->works[t->work][m];
}

/* SCE1.C Member_set_branch, Load_member_branch and Load_member_addr_branch, on the work's fields as
 * ENEMY_WORK lays them out (EM_SUB.H). Each member keeps one 16-bit slot here; what the game's field
 * size changes is kept: a byte field takes the low byte of what's set and reads back 0-255, an
 * unsigned 16-bit field reads back 0-65535 (so Member_cmp's equal test against a negative value
 * fails, as the game's), and MEMBER_SPD_X_BYTE is the low byte of Spd_x. The 32-bit fields
 * (Attribute, the position) are set from a signed 16-bit value and Member_calc only changes their
 * low half, so a 16-bit slot holds them. */
enum { MEM_S16, MEM_U16, MEM_U8 };
static int16_t calc(int a, int op, int b);
static const uint8_t member_kind[PE_RE_MEMBERS] = {
    MEM_U16, MEM_U16, MEM_U8, MEM_U8, MEM_U8, MEM_U8, MEM_U8, MEM_U16,   /* Be_flg halves, Routine_0-3, Id, Type */
    MEM_U8, MEM_U8, MEM_S16, MEM_S16, MEM_S16, MEM_S16,                  /* At_obj_no, At_sce_no, Attribute, Pos */
    MEM_S16, MEM_S16, MEM_S16, MEM_U8, MEM_U16, MEM_S16, MEM_S16, MEM_S16, /* Cdir, nFloor, Status_flg, Ground, Dest */
    MEM_U16, MEM_S16, MEM_S16, MEM_S16, MEM_S16,                          /* Sce_flg, Sce_free0-3 */
    MEM_U8, MEM_S16, MEM_S16, MEM_S16, MEM_U8,                            /* Spd_x's low byte, Spd, Hokan_flg */
    MEM_S16, MEM_S16, MEM_S16, MEM_U16, MEM_U16, MEM_U16,                 /* Atd[0] Ofs, At_w, At_h, At_d */
    MEM_S16, MEM_S16, MEM_S16, MEM_U16, MEM_U16, MEM_U8,                  /* Parts0_pos_y, Sca_old, Free[1] halves, Damage_cnt */
};

static int member_get(Vm *vm, const PeReScdTask *t, unsigned m) {   /* Load_member_branch: 0 past the table */
    if (m == PE_RE2_MEMBER_SPD_X_BYTE) return (uint8_t)*member(vm, t, PE_RE2_MEMBER_SPD_X);
    const int v = *member(vm, t, m);
    if (m >= PE_RE_MEMBERS) return 0;
    return member_kind[m] == MEM_U8 ? (uint8_t)v : member_kind[m] == MEM_U16 ? (uint16_t)v : v;
}

static void member_put(Vm *vm, const PeReScdTask *t, unsigned m, int v) {   /* Member_set_branch */
    if (m >= PE_RE_MEMBERS) return;
    int16_t *slot = member(vm, t, m == PE_RE2_MEMBER_SPD_X_BYTE ? PE_RE2_MEMBER_SPD_X : m);
    if (m == PE_RE2_MEMBER_SPD_X_BYTE) *slot = (int16_t)((*slot & 0xFF00) | (v & 0xFF));
    else *slot = member_kind[m] == MEM_U8 ? (int16_t)(v & 0xFF) : (int16_t)v;
}

/* Member_calc: Calc_branch on the SHORT at the member's address. A byte field's word takes the
 * following byte as its high half: Routine_0-3 run into each other and Routine_3 into Id, At_obj_no
 * into At_sce_no; past the other byte fields lie fields not kept here, read as 0 and not written.
 * MEMBER_SPD_X_BYTE works on all of Spd_x, as the game's address table gives it. */
static void member_calc(Vm *vm, const PeReScdTask *t, unsigned m, int op, int b) {
    if (m >= PE_RE_MEMBERS) return;
    if (m == PE_RE2_MEMBER_SPD_X_BYTE) m = PE_RE2_MEMBER_SPD_X;
    if (member_kind[m] != MEM_U8) {
        int16_t *slot = member(vm, t, m);
        *slot = calc(*slot, op, b);
        return;
    }
    const int next = (m >= PE_RE2_MEMBER_ROUTINE0 && m <= PE_RE2_MEMBER_ROUTINE3) || m == PE_RE2_MEMBER_AT_OBJ_NO;
    int16_t *lo = member(vm, t, m);
    const int word = (int16_t)((next ? (*member(vm, t, m + 1) & 0xFF) << 8 : 0) | (*lo & 0xFF));
    const int out = (uint16_t)calc(word, op, b);
    *lo = (int16_t)(out & 0xFF);
    if (next) {
        int16_t *hi = member(vm, t, m + 1);
        *hi = (int16_t)(out >> 8);
    }
}

static void task_start(PeReScdTask *t, uint32_t pc) {      /* Event_init */
    t->status = pc != 0;
    t->ifel[0] = -1, t->loop[0] = -1;
    t->work = 0;
    memset(t->spd, 0, sizeof t->spd);
    t->pc = pc;
}

static void exec_task(Vm *vm, unsigned level, unsigned proc) {   /* Event_exec: 10 and up = the first free 2-9 */
    if (vm->door) {                                    /* the door's own: 14 and up = the first free 10-13 */
        if (level >= 14)
            for (level = 10; vm->run->task[level - 10].status && level != 13; level++) {}
        if (level < 10 || level > 13) return;
        level -= 10;
    } else if (level >= PE_RE_TASKS)
        for (level = 2; vm->run->task[level].status && level != PE_RE_TASKS - 1; level++) {}
    PeReScdTask *t = &vm->run->task[level];
    memset(t, 0, sizeof *t);
    task_start(t, proc_start(vm, 1, proc));
    t->proc = (int16_t)proc;
}

static void live(Vm *vm, uint32_t at) {
    for (int i = 0; i < vm->run->nlive; i++) if (vm->run->live[i] == at) return;
    if (vm->run->nlive < PE_RE_LIVE_MAX) vm->run->live[vm->run->nlive++] = at;
}

/* SCE2.C Sce_em_set: the fields it gives a new work from its SCE_EM_SET_WORK record (the work cleared first) */
static void em_set_work(int16_t *w, const uint8_t *ins) {
    const int16_t x = s16(ins + 10), z = s16(ins + 14);
    w[PE_RE2_MEMBER_BE_FLAG0] = 1, w[PE_RE_MEMBER_ID] = ins[3], w[PE_RE_MEMBER_TYPE] = s16(ins + 4);
    w[PE_RE_MEMBER_NFLOOR] = ins[6], w[PE_RE2_MEMBER_GROUND] = (int16_t)(-1800 * ins[6]);
    w[PE_RE_MEMBER_POS_X] = x, w[PE_RE_MEMBER_POS_Y] = s16(ins + 12), w[PE_RE_MEMBER_POS_Z] = z;
    w[PE_RE_MEMBER_CDIR_Y] = s16(ins + 16);
    w[PE_RE2_MEMBER_SCA_OLD_X] = x, w[PE_RE2_MEMBER_SCA_OLD_Z] = z;
    w[PE_RE2_MEMBER_PARTS0_POS_Y] = 0x1000;
    w[PE_RE2_MEMBER_OFS_Y] = -0x5FA;                       /* Atd[0] */
    w[PE_RE2_MEMBER_AT_W] = 0x1C2, w[PE_RE2_MEMBER_AT_H] = 0x5FA, w[PE_RE2_MEMBER_AT_D] = 0x1C2;
}

/* A zone instruction ran: it takes its id's slot. The zone that held it is gone, and so is any
 * aot_reset of that id (the game writes the new zone over the slot). */
static void zone_set(Vm *vm, uint8_t id, uint32_t at) {
    PeReScdRun *r = vm->run;
    const uint32_t old = r->slot[id];
    if (old && old != at)
        for (int i = 0; i < r->nlive; i++)
            if (r->live[i] == old) { r->live[i] = r->live[--r->nlive]; break; }
    int k = 0;
    for (int i = 0; i < r->nreset; i++) if (r->reset[i].id != id) r->reset[k++] = r->reset[i];
    r->nreset = k;
    r->slot[id] = at;
    live(vm, at);
}

/* Pad_set's Key_type[0]: the pad button (libetc order) behind each of the game's key bits */
static const uint16_t KEY_TYPE[16] = { 0x1000, 0x2000, 0x4000, 0x8000, 0x1000, 0x4000, 0x0040, 0x0040,
                                       0x0008, 0x0080, 0x8000, 0x2000, 0x0040, 0x0010, 0x0020, 0x0000 };

uint32_t pe_re_scd_keys(uint16_t pad) {
    uint32_t key = 0;
    for (int i = 0; i < 16; i++) if (pad & KEY_TYPE[i]) key |= 1u << i;
    return key;
}

static int compare(int a, int op, int b) {
    switch (op) {
    case 0: return a == b;
    case 1: return a > b;
    case 2: return a >= b;
    case 3: return a < b;
    case 4: return a <= b;
    case 5: return a != b;
    case 6: return (a & b) != 0;                      /* CMP_AND */
    default: return a == b;
    }
}

/* EM_SUB.C Direction_ck: the angle from (x, z) to (tx, tz), 4,096 to a turn, as Cdir_y counts it. */
static int direction_to(int x, int z, int tx, int tz) {
    const int dx = (int16_t)tx - (int16_t)x, dz = (int16_t)tz - (int16_t)z;
    if (!dx) return dz > 0 ? 0xC00 : 0x400;
    return (int)lround(-atan2((double)dz, (double)dx) * (2048.0 / 3.14159265358979323846)) & 0xFFF;
}

/* SCE1.C Dir_ck through EM_SUB.C Goto00_ck: the work faces (tx, tz) to within `add` either way. */
static int facing(int x, int z, int cdir, int tx, int tz, int add) {
    const unsigned err = (unsigned)(uint16_t)(add + (direction_to(x, z, tx, tz) - cdir)) & 0xFFF;
    return (int)err < add * 2;
}

/* SCA.C Sca_ck_line, the ground plan: a wall of attribute `att` cuts the line from a to b (an end
 * inside its box, or the line across one of its diagonals). The checked shapes are Sca_no_ck_tbl's;
 * Flg's height pass (the line over or under a box) isn't modelled: with it, a box in the plan still
 * counts. No story script asks for the height pass (1-09's check passes 0). */
/* The two sign tests SCA.C Sca_ck_line makes in one plane: the segment (a, b) crosses the box
 * (u0, v0) to (u0 + w, v0 + h) when it straddles a diagonal and the diagonal straddles it. 1 the
 * first diagonal crosses, 0 neither does (as its Ck_work < 0, then >= 0). */
static int straddles(int64_t au, int64_t av, int64_t bu, int64_t bv, int64_t u0, int64_t v0, int64_t w, int64_t h) {
    const int64_t lu = au - bu, lv = av - bv;
    int64_t c = (w * (av - v0) - h * (au - u0)) ^ (w * (bv - v0) - h * (bu - u0));
    c &= (lu * (v0 - av) - lv * (u0 - au)) ^ (lu * (v0 + h - av) - lv * (u0 + w - au));
    if (c < 0) return 1;
    c = (w * (v0 + h - av) - h * (au - u0)) ^ (w * (v0 + h - bv) - h * (bu - u0));
    c &= (lu * (v0 + h - av) - lv * (u0 - au)) ^ (lu * (v0 - av) - lv * (u0 + w - au));
    return c < 0;
}

/* SCA.C Sca_ck_line: whether a wall of attribute att lies between a and b. Flg (ins[3] of
 * Sce_em_pos_ck) also asks that it reach their height: its box from the lowest of its floors up
 * by Type's levels (1800 each, SCA_LEVEL_H) and steps (100 each), crossed in z-y and then x-y. */
static int line_blocked(const PeRe2RoomCollision *room, const int a[3], const int b[3], unsigned att, unsigned flg) {
    static const uint8_t no_ck[16] = { 0, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0 };
    if (!room) return 0;
    for (unsigned i = 0; i < room->count; i++) {
        const PeRe2Collider *c = &room->entries[i];
        if (!(c->id & att) || no_ck[c->id & 15]) continue;
        const int64_t x0 = c->x0, z0 = c->z0, w = c->x1 - c->x0, d = c->z1 - c->z0;
        const int in1 = (uint64_t)(a[0] - x0) < (uint64_t)w && (uint64_t)(a[2] - z0) < (uint64_t)d;
        const int in2 = (uint64_t)(b[0] - x0) < (uint64_t)w && (uint64_t)(b[2] - z0) < (uint64_t)d;
        int in_flg = in1 ? 2 : in2 ? 2 : 3;
        if (!in1 && !in2 && !straddles(a[0], a[2], b[0], b[2], x0, z0, w, d)) continue;
        if (!flg) return 1;
        if (!c->floors) continue;
        int64_t low = 0;
        for (uint32_t f = c->floors; !(f & 1); f >>= 1) low -= 0x708;
        const int64_t high = -(int64_t)((c->type >> 6) & 0x1F) * 0x708 + (int64_t)(c->type >> 11) * -100, h = low - high;
        if (((uint64_t)(a[1] - high) < (uint64_t)h && (uint64_t)(a[2] - z0) < (uint64_t)d) ||
            ((uint64_t)(b[1] - high) < (uint64_t)h && (uint64_t)(b[2] - z0) < (uint64_t)d))
            in_flg ^= 2;
        else if (!straddles(a[2], a[1], b[2], b[1], z0, high, d, h))
            continue;
        if (((uint64_t)(a[1] - high) < (uint64_t)h && (uint64_t)(a[0] - x0) < (uint64_t)w) ||
            ((uint64_t)(b[1] - high) < (uint64_t)h && (uint64_t)(b[0] - x0) < (uint64_t)w)) {
            if (in_flg) return 1;
            continue;
        }
        if (straddles(a[0], a[1], b[0], b[1], x0, high, w, h)) return 1;
    }
    return 0;
}

static int item_cmp(int num, int op, int val) {     /* SCE2.C Sce_Item_cmp: the operand on the left */
    switch (op) {
    case 0: return val == num;
    case 1: return val < num;
    case 2: return !(num < val);
    case 3: return num < val;
    case 4: return !(val < num);
    case 5: return val != num;
    case 6: return (val & num) != 0;
    default: return 1;
    }
}

static int16_t calc(int a, int op, int b) {
    switch (op) {
    case 0: return (int16_t)(a + b);
    case 1: return (int16_t)(a - b);
    case 2: return (int16_t)(a * b);
    case 3: return (int16_t)(b ? a / b : 0);
    case 4: return (int16_t)(b ? a % b : 0);
    case 5: return (int16_t)(a | b);
    case 6: return (int16_t)(a & b);
    case 7: return (int16_t)(a ^ b);
    case 8: return (int16_t)~a;
    /* SCE1.C Calc_branch shifts a word by the operand; the R3000 shifts by its low 5 bits, so 16-31
     * shift a value right out (0) or, for the arithmetic shift, down to its sign (0 or -1). */
    case 9: return (int16_t)((uint32_t)(uint16_t)a << (b & 31));
    case 10: return (int16_t)((uint32_t)(uint16_t)a >> (b & 31));
    case 11: return (int16_t)((int32_t)(int16_t)a >> (b & 31));
    default: return (int16_t)a;
    }
}

/* STAT_XA_VOICE: while a voice line plays, as the host's audio reports it; without audio (headless)
 * whatever the flag holds, so nothing waits on a voice that never plays */
static int voice_playing(const Vm *vm) {
    return vm->run->voice_managed ? vm->run->voice_busy != 0
                                  : pe_re_flag(vm->flags, PE_RE_FG_STATUS, PE_RE_STAT_XA_VOICE);
}

static int step(Vm *vm, PeReScdTask *t);

/* Super_set's Sup_val: the parent's work, or -1 for none (0x00, the identity matrix). As SCENARIO.H's
 * SUPER_WORK_TYPE_* read it: 0x40 the player, 0x80 + n G.pEnemy[n] (0 the player, 1 the partner, 2 on
 * the enemies, which is the work index here), 0xC0 + n scene object n. */
static int super_parent(unsigned val) {
    switch (val & 0xC0) {
    case 0x40: return 0;
    case 0x80: return (int)(val - 0x80) < 2 + PE_RE_ENEMIES_MAX ? (int)(val - 0x80) : -1;
    case 0xC0: return work_slot(4, (int)(val - 0xC0));
    default: return -1;
    }
}

/* PS1 GTE RotMatrix (Rx * Ry * Rz) for 12-bit angles (4096 = 2*pi). */
static void rot_matrix_3d(int rx, int ry, int rz, double m[3][3]) {
    const double k = acos(-1.0) / 2048.0;
    const double sx = sin(rx * k), cx = cos(rx * k);
    const double sy = sin(ry * k), cy = cos(ry * k);
    const double sz = sin(rz * k), cz = cos(rz * k);
    m[0][0] = cz * cy;
    m[0][1] = -sz * cy;
    m[0][2] = sy;
    m[1][0] = sz * cx + cz * sy * sx;
    m[1][1] = cz * cx - sz * sy * sx;
    m[1][2] = -cy * sx;
    m[2][0] = sz * sx - cz * sy * cx;
    m[2][1] = cz * sx + sz * sy * cx;
    m[2][2] = cy * cx;
}

static void compose_rot_3d(int prx, int pry, int prz, int lrx, int lry, int lrz, int16_t out[3]) {
    if (!((prx | prz | lrx | lrz) & 0xFFFF)) {
        out[0] = 0;
        out[1] = (int16_t)(pry + lry);
        out[2] = 0;
        return;
    }
    double a[3][3], b[3][3], r[3][3];
    rot_matrix_3d(prx, pry, prz, a);
    rot_matrix_3d(lrx, lry, lrz, b);
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            r[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j];
    double sy = r[0][2];
    if (sy > 1.0) sy = 1.0;
    if (sy < -1.0) sy = -1.0;
    const double to_ps1 = 2048.0 / acos(-1.0);
    const double ry = asin(sy);
    double rx, rz;
    if (fabs(sy) < 0.999999) {
        rx = atan2(-r[1][2], r[2][2]);
        rz = atan2(-r[0][1], r[0][0]);
    } else {
        rx = atan2(r[2][1], r[1][1]);
        rz = 0.0;
    }
    out[0] = (int16_t)lround(rx * to_ps1);
    out[1] = (int16_t)lround(ry * to_ps1);
    out[2] = (int16_t)lround(rz * to_ps1);
}

/* PL_WEP2.C Rot_3D: the 12-bit angle of (vx, vz), with libgte catan (atan of a 4.12 ratio) */
static int rot_3d(long vx, long vz) {
    if (!vx) return vz > 0 ? 0xC00 : 0x400;
    const long k = lround(atan((double)((vz * 4096) / vx) / 4096.0) * (2048.0 / acos(-1.0)));
    return (int)(((vx < 0 ? 0x800 : 0x1000) - k) & 0xFFF);
}

/* A point `local` on work `parent` in the room (placed and rotated by the parent's full
 * 3D RotMatrix (Cdir_x, Cdir_y, Cdir_z); reduces to yaw-only when Cdir_x == Cdir_z == 0). */
static void on_parent(const PeReScdRun *r, int parent, const int local[3], int out[3]) {
    const int16_t *p = r->works[parent];
    if (!p[14] && !p[16]) {
        const double yaw = p[PE_RE_MEMBER_CDIR_Y] * (acos(-1.0) / 2048);
        out[0] = p[PE_RE_MEMBER_POS_X] + (int)lround(local[0] * cos(yaw) + local[2] * sin(yaw));
        out[1] = p[PE_RE_MEMBER_POS_Y] + local[1];
        out[2] = p[PE_RE_MEMBER_POS_Z] + (int)lround(local[2] * cos(yaw) - local[0] * sin(yaw));
        return;
    }
    double m[3][3];
    rot_matrix_3d(p[14], p[PE_RE_MEMBER_CDIR_Y], p[16], m);
    for (int i = 0; i < 3; i++)
        out[i] = p[PE_RE_MEMBER_POS_X + i] +
                 (int)lround(m[i][0] * local[0] + m[i][1] * local[1] + m[i][2] * local[2]);
}

/* The look tables' actor index for a work, -1 for a scene object or a door */
static int look_actor(int work) { return work >= 0 && work < PE_RE_LOOK_ACTORS ? work : -1; }

/* EM_SUB.H NECK_FLG_*, as Plc_neck sets them */
enum { NECK_LOCK_YAW = 2, NECK_TARGET = 4, NECK_FIXED = 8, NECK_FREEZE_PITCH = 0x10, NECK_NOD = 0x20,
       NECK_SHAKE = 0x40, NECK_SCE = 0x80 };
#define NECK_EYE_HEIGHT 2600             /* feet to eyes of an RE person (y down), in room units */

/* SCE2.C Get_matrix: a work kind with 0x80 set names a part, pSin_parts_ptr[kind & 0x1F], of the
 * player's (0x80), partner's (0xA0) or enemy Work_no's (0xC0) body; 0xE0 and 0x40..0x7F name none.
 * For the player and partner: RE2's human part (PL?? and the people's EMDs) as the person's joint.
 * The side is the person's own: part 11 holds the weapon (PL_WEP.C Pl_weapon_init), the right hand,
 * so 9..11 are the right arm and 12..14 the left; the legs follow the same order (2..4 right). The
 * skins' rig (pe_src_re2's re2/human) pairs parts with sides by where they sit instead. -1 for any
 * other attachment. */
static int body_joint(unsigned attachment) {
    static const int8_t joint[15] = {
        PE_JOINT_CHEST, PE_JOINT_HIPS, PE_JOINT_THIGH_R, PE_JOINT_SHIN_R, PE_JOINT_FOOT_R,
        PE_JOINT_THIGH_L, PE_JOINT_SHIN_L, PE_JOINT_FOOT_L, PE_JOINT_HEAD,
        PE_JOINT_UPPER_ARM_R, PE_JOINT_FOREARM_R, PE_JOINT_HAND_R,
        PE_JOINT_UPPER_ARM_L, PE_JOINT_FOREARM_L, PE_JOINT_HAND_L};
    const unsigned who = attachment & 0xe0, part = attachment & 31;
    return (who == 0x80 || who == 0xa0) && part < 15 ? joint[part] : -1;
}

/* SCE2.C Get_matrix: whether two (work kind, work no) pairs name the same matrix, as Esp_kill,
 * Esp_ctrl and Sce_espr_task compare them. Kind 0 is GsIDMATRIX whatever the no; the player (1)
 * and partner (2) ignore the no; enemies (3) and objects (4) use it. A part kind (0x80 bit) is
 * that work's part kind & 0x1F, and only the enemy's (0xC0) uses the no. */
static int same_matrix(unsigned ka, unsigned na, unsigned kb, unsigned nb) {
    ka &= 0xFF, kb &= 0xFF, na &= 0xFF, nb &= 0xFF;
    if (ka != kb) return 0;
    if (ka & 0x80) return (ka & 0x60) != 0x40 || na == nb;
    return ka <= 2 || na == nb;
}

/* ESP.C's effects (pe_re_esp.c) see the room through these; ctx is the Vm. */

/* pEspdt[id] and pEspmv[id]: the room's own effect `id`, else the common bank's (CORE00.ESP) with
 * palette type >> 3, looked up once per room and kept in run->esp_common. Clut and Tpage are the
 * data header's words 2 and 3, just before its frames. */
static int esp_data(void *ctx, unsigned id, unsigned type, PeReEspData *out) {
    Vm *vm = ctx;
    PeReScdRun *r = vm->run;
    PeImpRe2RoomEffect a;
    unsigned tag = 0;
    if (pe_imp_re2_room_effect(vm->rdt, vm->size, id, &a)) {
        const unsigned palette = type >> 3, n = sizeof r->esp_common / sizeof *r->esp_common;
        unsigned k = 0, spare = n;
        for (; k < n; k++) {
            if (r->esp_common[k].used && r->esp_common[k].id == id && r->esp_common[k].palette == palette) break;
            if (!r->esp_common[k].used && spare == n) spare = k;
        }
        if (k == n) {
            PeImpRe2CoreEffect c;
            if (spare == n || !vm->host || !vm->host->core_effect || vm->host->core_effect(vm->host->ctx, id, palette, &c))
                return -1;
            k = spare;
            r->esp_common[k].used = 1, r->esp_common[k].id = (uint8_t)id, r->esp_common[k].palette = (uint8_t)palette;
            r->esp_common[k].effect = c;
        }
        a = r->esp_common[k].effect.sequence;
        tag = k + 1;
    }
    if (!a.frames || !a.frame_count) return -1;
    *out = (PeReEspData){a.frames, a.frame_count, a.moves, a.move_size, (uint16_t)le16(a.frames - 4),
                         (uint16_t)le16(a.frames - 2), (uint16_t)tag};
    return 0;
}

/* Whether Get_matrix's (kind, no) is one pe_re_scd_effects places each frame: the player (1), the
 * partner (2), a part of either's body, or a part of enemy no (0xC0). Their effects are run at the
 * identity and keep their offset from that work, which then moves and turns them with it (the
 * session sets the player's place only once the room runs, after its first scripts). */
static int esp_follows(unsigned kind, unsigned no) {
    if (kind == 1 || kind == 2) return 1;
    if ((kind & 0xe0) == 0xc0) return no < PE_RE_ENEMIES_MAX;
    return body_joint(kind) >= 0;
}

/* SCE2.C Get_matrix: an enemy's (3) or an object's (4) is its work's Cdir_y turn and Pos, as the game
 * copies it into the effect when it starts. -1 for a kind RE-Play has no matrix for. */
static int esp_matrix(void *ctx, PeReEspMat mat, PeReEspMatrix *out) {
    Vm *vm = ctx;
    *out = (PeReEspMatrix){{{4096, 0, 0}, {0, 4096, 0}, {0, 0, 4096}}, {0, 0, 0}};
    if (esp_follows(mat.kind, mat.no)) return 0;
    const int slot = mat.kind == 3 || mat.kind == 4 ? work_slot(mat.kind, (int8_t)mat.no) : -1;
    if (slot < 0) return -1;
    const int16_t *w = vm->run->works[slot];
    const double yaw = w[PE_RE_MEMBER_CDIR_Y] * (acos(-1.0) / 2048);
    const int16_t c = (int16_t)lround(4096 * cos(yaw)), sn = (int16_t)lround(4096 * sin(yaw));
    out->m[0][0] = c, out->m[0][2] = sn, out->m[2][0] = (int16_t)-sn, out->m[2][2] = c;
    out->t[0] = w[PE_RE_MEMBER_POS_X], out->t[1] = w[PE_RE_MEMBER_POS_Y], out->t[2] = w[PE_RE_MEMBER_POS_Z];
    return 0;
}

/* SCA.C Sca_get_ground, roughly: the floor at or below the point, floors standing 1800 apart
 * (y = -1800 * n), and inside when below it. The room's collision boxes aren't read. */
static int32_t esp_ground(void *ctx, const int32_t pos[3], int *inside) {
    (void)ctx;
    const int32_t y = pos[1], ground = y < 0 ? -1800 * (-y / 1800) : 0;
    *inside = y > ground;
    return ground;
}

/* SND.C Snd_se_stad: the room's bank (2, and 5, which ROOM.C points at the same table) from the room
 * file; the player's weapon bank (1) and core bank (4) from the host. The door bank (0) and the enemies'
 * (3) aren't played here. Its waves go out as Se_on's do. */
static void esp_sound(void *ctx, uint32_t code, const int32_t pos[3]) {
    Vm *vm = ctx;
    (void)pos;
    const unsigned bank = code >> 24, se = (code >> 16) & 0xFF;
    uint8_t waves[8], cue = PE_RE_SOUND_ROOM;
    unsigned nw = 0;
    if (bank == 2 || bank == 5) nw = room_se_waves(vm, se, waves);
    else if ((bank == 1 || bank == 4) && vm->host && vm->host->bank_waves)
        nw = vm->host->bank_waves(vm->host->ctx, bank, se, waves, &cue);
    if (nw > 8) nw = 8;
    for (unsigned k = 0; k < nw && vm->run->sound_count < sizeof vm->run->sound_cues; k++)
        vm->run->sound_bank[vm->run->sound_count] = cue, vm->run->sound_cues[vm->run->sound_count++] = waves[k];
}

/* SCE_AT.C Water_ck: the surface y of the room's water zone at (x, z), 0 for none */
static int32_t esp_water(void *ctx, int32_t x, int32_t z) {
    const Vm *vm = ctx;
    return pe_re_zone_water(vm->logic, vm->run, x, z);
}

static int esp_flag(void *ctx, unsigned group, unsigned bit) {
    Vm *vm = ctx;
    return vm->flags && pe_re_flag(vm->flags, group, bit);
}

/* G.Player.Type, and the player's feet for its head (the session doesn't keep Atd's offset) */
static void esp_player(void *ctx, unsigned *type, int32_t *head_y) {
    Vm *vm = ctx;
    *type = (uint16_t)vm->run->works[0][PE_RE_MEMBER_TYPE];
    *head_y = vm->run->works[0][PE_RE_MEMBER_POS_Y];
}

static PeReEspHost esp_host(Vm *vm) {
    return (PeReEspHost){vm, esp_data, esp_matrix, esp_ground, esp_water, esp_sound, esp_flag, esp_player};
}

/* PLAYER.C's walk (pl_mv01) in water: every other frame of the walk, a ripple (ESP 0x1A, 0x60C plus a
 * random step of 4) at each of the parts 0xB and 0xE, 300 below them, while the surface is less than
 * 300 under that part (y grows downward). RE2's parts 0xB and 0xE are the hands (pe_re_scd.c body_joint),
 * so the ripples follow them; the part's height isn't kept here, so a hand is taken at
 * PE_RE_WADE_HAND_HEIGHT above her feet. Move_cnt is the script tick here. */
#define PE_RE_WADE_HAND_HEIGHT 900
static void player_wade(Vm *vm) {
    PeReScdRun *r = vm->run;
    if (!r->player_water || !r->player_walking || !r->works[0][0] || !(r->ticks & 1)) return;
    const int32_t hand_y = r->works[0][PE_RE_MEMBER_POS_Y] - PE_RE_WADE_HAND_HEIGHT;
    if (r->player_water >= hand_y + 300) return;
    const PeReEspHost h = esp_host(vm);
    static const int16_t ofs[3] = {0, 300, 0};
    for (int part = 0xB; part <= 0xE; part += 3) {
        const uint32_t bit = (0x60Cu + pe_re_esp_rnd(&r->esp) * 4u) | 0x1A000000u;
        pe_re_esp_call(&r->esp, &h, PE_RE_ESP_CALL, bit, (uint16_t)r->works[0][PE_RE_MEMBER_CDIR_Y],
                       pe_re_esp_mat(0x80 | part, 0), ofs, NULL);
    }
}

/* ESP.C Esp_move once a script tick, after Sce_scheduler as MAIN.C runs them; Stop_flg's 0x10000000
 * pauses all but a few. */
static void esp_move(Vm *vm) {
    const PeReEspHost h = esp_host(vm);
    pe_re_esp_move(&vm->run->esp, &h, vm->flags && pe_re_flag(vm->flags, PE_RE_FG_STOP, 3));
}

/* Sce_espr_on, on2, Sce_espr3d_on and on2: Esp_call* with bit (D0 << 24) | (D0 >> 8 << 16) | Bit
 * on Get_matrix(kind, no). Whether that matrix is one RE-Play has; 0xFF from Esp_call when the effect
 * or a free slot isn't there. */
static int esp_start(Vm *vm, int variant, const uint8_t *ins, unsigned kind, unsigned no, uint32_t dir,
                     const uint8_t *svec, const uint8_t *dsv) {
    if (!esp_follows(kind & 0xFF, no & 0xFF) && kind != 0 && kind != 3 && kind != 4) return -1;
    const uint32_t d0 = le16(ins + 2);
    const uint32_t bit = (d0 & 0xFF) << 24 | (d0 >> 8) << 16 | le16(ins + 6);
    const int16_t sv[3] = {s16(svec), s16(svec + 2), s16(svec + 4)};
    int16_t dv[3] = {0, 0, 0};
    if (dsv) dv[0] = s16(dsv), dv[1] = s16(dsv + 2), dv[2] = s16(dsv + 4);
    const PeReEspHost h = esp_host(vm);
    return pe_re_esp_call(&vm->run->esp, &h, variant, bit, dir, pe_re_esp_mat(kind, no), sv, dsv ? dv : NULL) == 0xFF ? -1 : 0;
}

/* G.Random, which EM_SUB.C Rnd steps: seeded once (MAIN.C 0xD2706CA4, kept to its 16 bits) and carried
 * from room to room in the effect pool, which the effects step as well. */
static uint16_t s_g_random = (uint16_t)0xD2706CA4u;

/* Item_aot_set2 / Sce_em_set2 on the room's first visit: `rate` percent of the time ExData's bit `bit`
 * (the placement stays), else the main group's (it is gone, as if taken or killed). The draw is Rnd's,
 * as SCE1.C (Rnd_s32 * 100 / 256 < Rate) and SCE2.C ((Rnd_s32 * 100) >> 8 < Prob) take it. */
static void placement_roll(Vm *vm, unsigned main_group, unsigned ex_group, unsigned bit, unsigned rate) {
    if (!vm->host || !vm->host->first_visit || !vm->host->first_visit(vm->host->ctx)) return;
    const unsigned roll = pe_re_esp_rnd(&vm->run->esp) * 100u / 256u;
    s_g_random = vm->run->esp.random;
    pe_re_flag_set(vm->flags, roll < rate ? ex_group : main_group, bit, 1);
}

/* Pad_vib_get_free: a free request, or NULL when the queue is full */
static PeReVibReq *vib_request(PeReScdRun *r, int motor) {
    for (int i = 0; i < PE_RE_VIB_REQS; i++) if (!r->looks.vib[motor][i].on) return &r->looks.vib[motor][i];
    return NULL;
}

/* The player back to the normal routine (Routine_0 1, the rest 0), as plc_ret and Poison_clr set it:
 * no scripted walk or clip, nothing held or waited on. */
static void release_player(PeReScdRun *r) {
    r->arrived[0] = 0;
    r->actor_stopped[0] = 0;
    r->player_dest.moving = 0;
    r->pl_motion[0] = (PeReSceneMotion){0};
}

/* While_main: the first term, then "s16 and(0) / or, the next term" up to `len` bytes on */
static int conditions(Vm *vm, PeReScdTask *t, uint32_t len) {
    const uint32_t end = t->pc + len;
    int ok = step(vm, t) != FALSE_COND;
    while (t->pc < end && t->status && vm->budget-- > 0) {
        const int logic = s16(vm->rdt + t->pc);
        t->pc += 2;
        const int term = step(vm, t) != FALSE_COND;
        ok = logic ? (ok | term) : (ok & term);
    }
    t->pc = end;
    return ok;
}

/* One instruction: CONTINUE, YIELD (this task is done for the frame), or FALSE_COND (a condition) */
static int step(Vm *vm, PeReScdTask *t) {
    if (t->pc >= vm->size) { t->status = 0; return YIELD; }
    const uint8_t *ins = vm->rdt + t->pc, code = ins[0];
    const uint32_t n = pe_imp_scd_size(PE_IMP_RE2, code);
    if (!n || t->pc + n > vm->size) { t->status = 0; return YIELD; }   /* unreadable: the task ends */
    uint8_t patched[64];
    if (vm->run->npatch && n <= sizeof patched) {            /* work_copy wrote into this instruction? */
        int any = 0;
        for (uint32_t at = t->pc + 1; at < t->pc + n; at++) {   /* never the operation byte */
            const int k = patch_slot(vm->run, at);
            if (vm->run->patch[k].at != at) continue;
            if (!any) memcpy(patched, ins, n), any = 1;
            const uint16_t v = (uint16_t)vm->run->patch[k].value;
            patched[at - t->pc] = (uint8_t)v;
            if (vm->run->patch[k].wide && at + 1 < t->pc + n) patched[at + 1 - t->pc] = (uint8_t)(v >> 8);
        }
        if (any) ins = patched;
    }
    int8_t *ifel = &t->ifel[t->sub], *loop = &t->loop[t->sub];
    const int s = t->sub, l = *loop;
    vm->run->executed++;
    switch (code) {
    case OP_NOP: case 0x1E: case 0x1F: case 0x20:          /* SCE1.C Nop: 0x1E-0x20 are Nop too in SCE0.C Sce_jmp_tbl */
        t->pc += 1;
        return CONTINUE;
    case OP_EVT_END: case OP_RETURN:                       /* SCE1.C Evt_end, Return: back to the gosub, or the task ends */
        if (t->sub > 0) { t->sub--; t->pc = t->ret[t->sub]; return CONTINUE; }
        t->status = 0;
        return YIELD;
    case OP_EVT_NEXT: t->pc += 1; return YIELD;   /* SCE1.C Evt_next */
    case OP_EVT_CHAIN: task_start(t, proc_start(vm, 1, ins[3])); return CONTINUE;   /* SCE1.C Evt_chain */
    case OP_EVT_EXEC: t->pc += 4; exec_task(vm, ins[1], ins[3]); return CONTINUE;   /* SCE1.C Evt_exec */
    case OP_EVT_KILL: {                                    /* SCE1.C Evt_kill: a door's script names its tasks 10-13 */
        const unsigned k = vm->door ? ins[1] - 10u : ins[1];
        if (k < (vm->door ? 4u : PE_RE_TASKS)) vm->run->task[k].status = 0;
        t->pc += 2;
        return CONTINUE;
    }
    case OP_GOSUB: {   /* SCE1.C Gosub */
        const uint32_t to = proc_start(vm, 1, ins[1]);
        t->pc += 2;
        if (!to || t->sub + 1 >= PE_RE_LEVELS) return CONTINUE;
        t->ret[t->sub] = t->pc;
        t->sub++;
        t->ifel[t->sub] = -1, t->loop[t->sub] = -1;
        t->pc = to;
        return CONTINUE;
    }
    case OP_IF:   /* SCE1.C Ifel_ck */
        t->pc += 4;
        if (*ifel < 7) t->ifend[s][++*ifel] = t->pc + le16(ins + 2);
        return CONTINUE;
    case OP_ELSE:                                           /* SCE1.C Else_ck: the true branch ran: past the else's block */
        if (*ifel >= 0) (*ifel)--;
        t->pc += le16(ins + 2);
        return CONTINUE;
    case OP_ENDIF:   /* SCE1.C Endif */
        if (*ifel >= 0) (*ifel)--;
        t->pc += 2;
        return CONTINUE;
    case OP_SLEEP:                                          /* SCE1.C Sleep: then sleeping counts the frames down */
        t->pc += 1;
        if (l < 3) t->lcnt[s][++*loop] = (int16_t)le16(ins + 2);
        return CONTINUE;
    case OP_SLEEPING: {   /* SCE1.C Sleeping: the count wraps as 16 bits and ends only at 0, so 0 waits 65,536 frames */
        if (l >= 0) t->lcnt[s][l] = (int16_t)(uint16_t)((uint16_t)t->lcnt[s][l] - 1u);
        if (l < 0 || t->lcnt[s][l] == 0) { t->pc += 3; if (l >= 0) (*loop)--; }
        return YIELD;
    }
    case OP_WSLEEP: if (l < 3) (*loop)++; t->pc += 1; return CONTINUE;   /* SCE1.C Wsleep */
    case OP_WSLEEPING:                                      /* SCE1.C Wsleeping: until the message is gone and the voice ends */
        if (!(vm->host && vm->host->talking && vm->host->talking(vm->host->ctx)) && !voice_playing(vm)) {
            t->pc += 1;
            if (l >= 0) (*loop)--;
        }
        return YIELD;
    case OP_FOR: case OP_FOR2: {   /* SCE1.C For, For2 */
        const int count = code == OP_FOR ? s16(ins + 4) : vm->flags->work[ins[5]];
        const int brk = s16(ins + 2);
        if (count && l < 3) {
            (*loop)++;
            t->lcnt[s][*loop] = (int16_t)count;
            t->pc += 6;
            t->lbreak[s][*loop] = (uint32_t)((int32_t)t->pc + brk), t->lstack[s][*loop] = t->pc;
            t->loop_if[s][*loop] = *ifel;
        } else {
            t->pc = (uint32_t)((int32_t)t->pc + 6 + brk);
        }
        return CONTINUE;
    }
    case OP_NEXT:   /* SCE1.C Next */
        if (l >= 0 && --t->lcnt[s][l]) t->pc = t->lstack[s][l];
        else { t->pc += 2; if (l >= 0) (*loop)--; }
        return CONTINUE;
    case OP_WHILE:   /* SCE1.C While */
        if (l >= 3) { t->status = 0; return YIELD; }
        (*loop)++;
        t->lstack[s][*loop] = t->pc;                        /* ewhile comes back to the while itself */
        t->pc += 4;
        t->lbreak[s][*loop] = (uint32_t)((int32_t)t->pc + s16(ins + 2));
        t->loop_if[s][*loop] = *ifel;
        if (!conditions(vm, t, ins[1])) { t->pc = t->lbreak[s][*loop]; (*loop)--; }
        return CONTINUE;
    case OP_EWHILE:   /* SCE1.C Ewhile */
        if (l >= 0) { t->pc = t->lstack[s][l]; (*loop)--; } else t->pc += 2;
        return CONTINUE;
    case OP_DO:   /* SCE1.C Do */
        if (l >= 3) { t->status = 0; return YIELD; }
        (*loop)++;
        t->pc += 4;
        t->lstack[s][*loop] = t->pc, t->lbreak[s][*loop] = (uint32_t)((int32_t)t->pc + s16(ins + 2));
        t->loop_if[s][*loop] = *ifel;
        return CONTINUE;
    case OP_EDWHILE:   /* SCE1.C Edwhile */
        t->pc += 2;
        if (conditions(vm, t, ins[1]) && l >= 0) t->pc = t->lstack[s][l];
        else if (l >= 0) (*loop)--;
        return CONTINUE;
    case OP_SWITCH: {   /* SCE1.C Switch */
        if (l >= 3) { t->status = 0; return YIELD; }
        (*loop)++;
        uint32_t p = t->pc + 4;
        t->lbreak[s][*loop] = p + le16(ins + 2), t->loop_if[s][*loop] = *ifel;
        const int v = vm->flags->work[ins[1]];
        for (int guard = 0; p + 6 <= vm->size && guard < 256; guard++) {
            const uint8_t c = vm->rdt[p];
            if (c == OP_DEFAULT) { p += 2; break; }
            if (c == OP_ESWITCH) { (*loop)--; p += 2; break; }
            const uint32_t ofs = le16(vm->rdt + p + 2);
            const int val = s16(vm->rdt + p + 4);
            p += 6;
            if (v == val) break;
            p += ofs;
        }
        t->pc = p;
        return CONTINUE;
    }
    case OP_CASE: t->pc += 6; return CONTINUE;   /* SCE1.C Case */
    case OP_DEFAULT: t->pc += 2; return CONTINUE;   /* SCE1.C Default */
    case OP_ESWITCH: if (l >= 0) (*loop)--; t->pc += 2; return CONTINUE;   /* SCE1.C Eswitch */
    case OP_GOTO:   /* SCE1.C Goto */
        *ifel = (int8_t)ins[1], *loop = (int8_t)ins[2];
        if (*ifel > 7) *ifel = 7;
        if (*loop > 3) *loop = 3;
        t->pc = (uint32_t)((int32_t)t->pc + s16(ins + 4));
        return CONTINUE;
    case OP_BREAK:   /* SCE1.C Break */
        if (l >= 0) { t->pc = t->lbreak[s][l]; *ifel = t->loop_if[s][l]; (*loop)--; } else t->pc += 2;
        return CONTINUE;
    case OP_CK: {   /* SCE1.C Ck */
        t->pc += 4;
        const int flag = ins[1] == PE_RE_FG_STATUS && ins[2] == PE_RE_STAT_XA_VOICE
            ? voice_playing(vm) : pe_re_flag(vm->flags, ins[1], ins[2]);
        return flag == (ins[3] != 0) ? CONTINUE : FALSE_COND;
    }
    case OP_SET:                                            /* SCE1.C Set: 0 clears, 1 sets, 7 flips; others do nothing */
        if (ins[3] <= 1 || ins[3] == 7)
            pe_re_flag_set(vm->flags, ins[1], ins[2], ins[3] == 7 ? !pe_re_flag(vm->flags, ins[1], ins[2]) : ins[3]);
        t->pc += 4;
        return CONTINUE;
    case OP_CMP: t->pc += n; return compare(vm->flags->work[ins[2]], ins[3], s16(ins + 4)) ? CONTINUE : FALSE_COND;   /* SCE1.C Cmp */
    case OP_SAVE: vm->flags->work[ins[1]] = s16(ins + 2); t->pc += n; return CONTINUE;   /* SCE1.C Save */
    case OP_COPY: vm->flags->work[ins[1]] = vm->flags->work[ins[2]]; t->pc += n; return CONTINUE;   /* SCE1.C Copy */
    case OP_CALC: vm->flags->work[ins[3]] = calc(vm->flags->work[ins[3]], ins[2], s16(ins + 4)); t->pc += n; return CONTINUE;   /* SCE1.C Calc */
    case OP_CALC2: vm->flags->work[ins[2]] = calc(vm->flags->work[ins[2]], ins[1], vm->flags->work[ins[3]]); t->pc += n; return CONTINUE;   /* SCE1.C Calc2 */
    case OP_KEEP_ITEM_CK:   /* SCE2.C Keep_Item_ck */
        t->pc += n;
        return vm->host && vm->host->has && vm->host->has(vm->host->ctx, ins[1]) ? CONTINUE : FALSE_COND;
    case OP_SCE_KEY_CK: case OP_SCE_TRG_CK: {          /* SCE2.C Sce_key_ck, Sce_trg_ck: byte 1: the answer when a key matches */
        const uint32_t keys = !vm->host ? 0 : code == OP_SCE_KEY_CK ? vm->host->key : vm->host->key_trg;
        const int hit = (keys & le16(ins + 2)) != 0;
        t->pc += n;
        return (hit ? ins[1] : ins[1] ^ 1) ? CONTINUE : FALSE_COND;
    }
    case OP_MOVIE_ON:                                            /* SCE2.C Movie_on: one-byte movie table index. RE2 */
        vm->run->movie_request = 1u + ins[1];                    /* goes on with the script and plays the movie when */
        t->pc += n;                                              /* the frame is drawn; here the script waits for it */
        return YIELD;
    case OP_MESSAGE_ON: {                                  /* SCE1.C Message_on: Mess_set keeps Stop_flg, then */
        vm->run->message = ins[2], vm->run->messages++;    /* the record's Stop_hi << 16 goes on until it closes */
        if (!vm->run->stop_held) memcpy(vm->run->stop_keep, vm->flags->bits[PE_RE_FG_STOP], 4);
        vm->run->stop_held = 1;
        const unsigned stop = le16(ins + 4);
        for (unsigned b = 0; b < 16; b++)                  /* Stop_flg bit 16 + b is index 15 - b */
            if (stop >> b & 1) pe_re_flag_set(vm->flags, PE_RE_FG_STOP, 15 - b, 1);
        t->pc += n;
        return CONTINUE;
    }
    case OP_ITEM_AOT_SET2: {                               /* SCE1.C Item_aot_set2: item_aot_set, rolled */
        const int late = vm->flags->work[PE_RE_WORK_STAGE] >= 4;   /* first: flag at 0x12, rate at 0x16 */
        placement_roll(vm, late ? PE_RE_FG_ITEM2 : PE_RE_FG_ITEM, PE_RE_FG_EX0 + late, le16(ins + 0x12), ins[0x16]);
    }
    /* fall through */
    case OP_AOT_SET: case OP_DOOR_AOT_SE: case OP_ITEM_AOT_SET:   /* SCE1.C Aot_set, Door_aot_set, Item_aot_set */
    case OP_AOT_SET_4P: case OP_DOOR_AOT_SET_4P: case OP_ITEM_AOT_SET_4P:   /* SCE1.C Aot_set_4p, Door_aot_set_4p, Item_aot_set_4p */
        zone_set(vm, ins[1], t->pc);
        t->pc += n;
        return CONTINUE;
    case OP_CUT_CHG: case OP_CUT_OLD: {                    /* SCE1.C Cut_chg, Cut_old: Cut_chg_main: the last camera kept */
        PeReScdRun *r = vm->run;
        const int to = code == OP_CUT_CHG ? ins[1] & 0x7F : r->camera_old;
        r->camera_old = r->camera, r->camera = to, r->camera_lock = code == OP_CUT_CHG;
        /* bit 7 clears Bg_chg_flg after Cut_chg_main: Cut_no and Next_cut_no agree, so no Bg_draw and no
         * Set_view. The zones and the scripts go by the new number; the picture and view stay. */
        r->picture_kept = code == OP_CUT_CHG && (ins[1] & 0x80) && (r->picture_kept || r->camera_old != to);
        r->bg_drawn = 2, r->bg_camera = to;                  /* STAT_BG_JUST_DRAWN, which scenes wait on (4-09) */
        pe_re_flag_set(vm->flags, PE_RE_FG_STATUS, PE_RE_STAT_BG_JUST_DRAWN, 1);
        t->pc += n;
        return CONTINUE;
    }
    case OP_CUT_AUTO: vm->run->camera_lock = ins[1] != 1; t->pc += n; return CONTINUE;   /* SCE1.C Cut_auto */
    case OP_SCE_RND: roll_random(vm->flags); t->pc += n; return CONTINUE;   /* SCE1.C Sce_rnd */
    case OP_CUT_BE_SET: {                                  /* Cut_be_set (SCE1.C): a camera switch zone on or off */
        /* the first zone (RVD, 20-byte records) leaving camera ins[1], then ins[2] records on: its Be_flg.
         * Zone numbers as cut_replace left them; the game edits the loaded room, so a room's entry resets it. */
        PeReScdRun *r = vm->run;
        uint32_t off, len;
        if (!pe_imp_rdt_section(vm->rdt, vm->size, 8, &off, &len)) {
            const uint32_t count = len / 20;
            uint32_t first = count;
            for (uint32_t k = 0; k < count && le16(vm->rdt + off + 20 * k) != 0xFFFF; k++) {
                const uint8_t from = vm->rdt[off + 20 * k + 2];
                if ((r->cut_swapped ? r->cut_to[from] : from) == ins[1]) { first = k; break; }
            }
            const uint32_t at = first + ins[2];
            if (first < count && at < count && at < PE_RE_CUT_ZONES) r->cut_be[at] = (uint16_t)(0x100 | ins[3]);
        }
        t->pc += n;
        return CONTINUE;
    }
    case OP_CUT_REPLACE: {                                 /* Cut_replace (SCE1.C): swap two cameras in the switch zones */
        PeReScdRun *r = vm->run;
        if (!r->cut_swapped)
            for (int k = 0; k < 256; k++) r->cut_to[k] = r->cut_from[k] = (uint8_t)k;
        r->cut_swapped = 1;
        const uint8_t a = ins[1], b = ins[2];
        for (int k = 0; k < 256; k++) {                    /* the zones' numbers: a and b trade places */
            if (r->cut_to[k] == a) r->cut_to[k] = b;
            else if (r->cut_to[k] == b) r->cut_to[k] = a;
        }
        for (int k = 0; k < 256; k++) r->cut_from[r->cut_to[k]] = (uint8_t)k;
        t->pc += n;
        return CONTINUE;
    }
    case OP_WORK_COPY: {                                   /* SCE1.C Work_copy: a work value into the script, ins[2] bytes past this */
        PeReScdRun *r = vm->run;
        const uint32_t at = t->pc + 4 + ins[2];
        const int k = patch_slot(r, at);
        if (r->patch[k].at == at || (!r->patch[k].at && r->npatch < PE_RE_PATCHES - 1)) {
            if (!r->patch[k].at) r->npatch++;
            r->patch[k].at = at, r->patch[k].value = vm->flags->work[ins[1]], r->patch[k].wide = ins[3] != 0;
        }
        t->pc += n;
        return CONTINUE;
    }
    case OP_SCA_ID_SET:                                    /* SCE2.C Sca_id_set: box ins[1] + 1's Id top bits: a wall on or off */
        vm->run->sca_id[(ins[1] + 1) & 0xFF] = (uint16_t)((le16(ins + 2) & 0xFF80) | 1);
        vm->run->sca_changed = 1;
        t->pc += n;
        return CONTINUE;
    case OP_WORK_SET:                                       /* SCE1.C Work_set: a new work, and the task's 12 speeds cleared */
        t->work = (int8_t)work_slot(ins[1], (int8_t)ins[2]);
        memset(t->spd, 0, sizeof t->spd);
        t->pc += n;
        return CONTINUE;
    case OP_POS_SET: case OP_DIR_SET: {   /* SCE1.C Pos_set, Dir_set */
        const unsigned at = code == OP_POS_SET ? PE_RE_MEMBER_POS_X : 14;
        for (int k = 0; k < 3; k++) *member(vm, t, at + (unsigned)k) = s16(ins + 2 + 2 * k);
        if (t->work == 0) vm->run->player_set = 1;
        t->pc += n;
        return CONTINUE;
    }
    case OP_MEMBER_SET: member_put(vm, t, ins[1], s16(ins + 2)); if (t->work == 0) vm->run->player_set = 1; t->pc += n; return CONTINUE;   /* SCE1.C Member_set */
    case OP_MEMBER_SET2: member_put(vm, t, ins[1], vm->flags->work[ins[2]]); if (t->work == 0) vm->run->player_set = 1; t->pc += n; return CONTINUE;   /* SCE1.C Member_set2 */
    case OP_MEMBER_COPY: vm->flags->work[ins[1]] = (int16_t)member_get(vm, t, ins[2]); t->pc += n; return CONTINUE;   /* SCE1.C Member_copy */
    case OP_MEMBER_CMP: {                                  /* SCE1.C Member_cmp: the comparison word: operator << 8 | member */
        const unsigned word = le16(ins + 2);
        const int v = member_get(vm, t, word & 0xFF), want = s16(ins + 4), op = (int)(word >> 8);
        t->pc += n;
        return op < 7 && compare(v, op, want) ? CONTINUE : FALSE_COND;   /* an operator past CMP_AND is false */
    }
    case OP_MEMBER_CALC: {                                 /* SCE1.C Member_calc: the command word: member << 8 | operation */
        const unsigned word = le16(ins + 2);
        member_calc(vm, t, word >> 8, (int)(word & 0xFF), s16(ins + 4));
        if (t->work == 0) vm->run->player_set = 1;
        t->pc += n;
        return CONTINUE;
    }
    case OP_MEMBER_CALC2: {   /* SCE1.C Member_calc2 */
        member_calc(vm, t, ins[2], ins[1], vm->flags->work[ins[3]]);
        if (t->work == 0) vm->run->player_set = 1;
        t->pc += n;
        return CONTINUE;
    }
    case OP_PLC_MOTION:   /* SCE2.C Plc_motion */
        /* SCE2.C Plc_motion takes any mode (Routine_1); here the other modes only for people (0x40 up),
         * whose scripted move clears Type bit 0x200 when it's played (enemy_standins) */
        if ((t->work == 0 || t->work == 1) && clip_mode_ok(ins[1])) {   /* the player, the partner: Spl_Scenario */
            vm->run->pl_motion[t->work] = scripted_clip(ins, 1);
            *member(vm, t, PE_RE_MEMBER_SCE_FLAGS) = ins[3];
            *member(vm, t, PE_RE_MEMBER_SCE_FREE0) = *member(vm, t, PE_RE_MEMBER_SCE_FREE1) = 0;
            *member(vm, t, PE_RE_MEMBER_ROUTINE0) = 4, *member(vm, t, PE_RE_MEMBER_ROUTINE1) = ins[1];
            *member(vm, t, PE_RE_MEMBER_ROUTINE1 + 1) = *member(vm, t, PE_RE_MEMBER_ROUTINE1 + 2) = 0;
            vm->run->actor_stopped[t->work] = 0;
            vm->run->arrived[t->work] = 0;
            if (t->work == 0) vm->run->player_dest.moving = 0;      /* the clip replaces a walk (Routine_1) */
            else vm->run->partner_dest = (PeReActorDestination){0};
            t->pc += n;
            return CONTINUE;
        }
        if (!enemy_work(t->work) || (ins[1] && (uint16_t)*member(vm, t, PE_RE_MEMBER_ID) < 0x40) || !clip_mode_ok(ins[1]))
            goto unsupported;
        vm->run->scene[t->work - 2] = scripted_clip(ins, (uint16_t)*member(vm, t, PE_RE_MEMBER_ID) >= 0x40);
        *member(vm, t, PE_RE_MEMBER_SCE_FLAGS) = ins[3];
        *member(vm, t, PE_RE_MEMBER_SCE_FREE0) = *member(vm, t, PE_RE_MEMBER_SCE_FREE1) = 0;   /* as the game; its
                                                            * Routine word (4, mode) stays the stand-ins' here */
        vm->run->actor_stopped[t->work] = 0;
        vm->run->arrived[t->work] = 0;
        vm->run->enemy_dest[t->work - 2] = (PeReActorDestination){0};
        t->pc += n;
        return CONTINUE;
    case OP_PLC_FLG: {   /* SCE2.C Plc_flg: or, equal or xor into Sce_flg; any other operation does nothing */
        if (t->work < 0) goto unsupported;
        int16_t *flags = member(vm, t, PE_RE_MEMBER_SCE_FLAGS);
        const int16_t value = s16(ins + 2);
        if (ins[1] == 0) *flags |= value;
        else if (ins[1] == 1) *flags = value;
        else if (ins[1] == 2) *flags ^= value;
        t->pc += n;
        return CONTINUE;
    }
    case OP_PLC_ROT:   /* SCE2.C Plc_rot: Sce_free0 or 1 (kind 0, 1) to the s16 at 2; another kind does nothing */
        if (t->work < 0) goto unsupported;
        if (ins[1] <= 1) *member(vm, t, PE_RE_MEMBER_SCE_FREE0 + ins[1]) = s16(ins + 2);
        t->pc += n;
        return CONTINUE;
    case OP_PLC_CNT:   /* SCE2.C Plc_cnt */
        if (t->work == 0 || t->work == 1) {
            if (!vm->run->pl_motion[t->work].direct) goto unsupported;
            vm->run->pl_motion[t->work].start_frame = ins[1];
            vm->run->pl_motion[t->work].elapsed = 0;
            t->pc += n;
            return CONTINUE;
        }
        if (!enemy_work(t->work) || !vm->run->scene[t->work - 2].direct) goto unsupported;
        vm->run->scene[t->work - 2].start_frame = ins[1];
        vm->run->scene[t->work - 2].elapsed = 0;
        t->pc += n;
        return CONTINUE;
    case OP_PLC_STOP:   /* SCE2.C Plc_stop: any work's routine to 0x1404 and back, a toggle */
        if (t->work < 0 || t->work >= PE_RE_WORKS) goto unsupported;
        vm->run->actor_stopped[t->work] ^= 1;
        t->pc += n;
        return CONTINUE;
    case OP_PLC_DEST: {                                    /* SCE2.C Plc_dest: actor routine, arrival flag, and two mode-specific operands */
        PeReScdRun *r = vm->run;
        const int16_t x = s16(ins + 4), z = s16(ins + 6);
        const int partner = t->work == 1;
        const int scenario_turn = ins[2] == PE_RE_DEST_TURN && (partner ||
            (enemy_work(t->work) && (uint16_t)*member(vm, t, PE_RE_MEMBER_ID) >= 0x40));
        if (t->work == 0 || scenario_turn || ((partner || enemy_work(t->work)) && walking_mode(ins[2]))) {
            PeReActorDestination *dest = t->work == 0 ? &r->player_dest : partner ? &r->partner_dest : &r->enemy_dest[t->work - 2];
            PeReSceneMotion *clip = partner ? &r->pl_motion[1] : t->work ? &r->scene[t->work - 2] : NULL;
            *dest = (PeReActorDestination){.moving = 1, .owned = 1, .mode = ins[2], .arrival = (uint16_t)(ins[3] + 1), .x = x, .z = z};
            const int id = (uint16_t)*member(vm, t, PE_RE_MEMBER_ID);
            /* People (0x40 up), the partner and the player walk as RE2's scenario routine does (Subpl rows:
             * Id + 0x10 under 0x10, Id - 0x40 for people); zombies keep the shared step. */
            if (t->work == 0) retail_walk(dest, r->player_row ? r->player_row : -1);
            else if (id >= 0x40) retail_walk(dest, id - 0x40);
            else if (partner && id < 0x10) retail_walk(dest, id + 0x10);
            *member(vm, t, PE_RE_MEMBER_DEST_X) = x;
            *member(vm, t, PE_RE_MEMBER_DEST_Z) = z;
            r->arrived[t->work] = 0;
            r->actor_stopped[t->work] = 0;
            pe_re_flag_set(vm->flags, 5, ins[3], 0);
            if (clip && clip->direct) *clip = (PeReSceneMotion){0};
            if (clip && dest->retail) {             /* Spl_sce04-09: the walk, or 07/08's back step */
                *clip = walk_clip(dest->mode);
                *member(vm, t, PE_RE_MEMBER_SCE_FLAGS) &= ~0x80;
            }
            if (t->work == 0) r->pl_motion[0] = (PeReSceneMotion){0};
        } else if (t->work > 0) {
            /* Keep legacy placement for destination modes without a movement routine. */
            if (x || z) {
                *member(vm, t, PE_RE_MEMBER_POS_X) = x;
                *member(vm, t, PE_RE_MEMBER_POS_Z) = z;
            }
            r->arrived[t->work] = (uint16_t)(ins[3] + 1);
        }
        t->pc += n;
        return CONTINUE;
    }
    case OP_SPEED_SET:                                     /* SCE1.C Speed_set: one of the task's 12 speeds */
        if (ins[1] < 12) t->spd[ins[1]] = s16(ins + 2);
        t->pc += n;
        return CONTINUE;
    case OP_ADD_SPEED:                                     /* SCE1.C Add_speed: its object moves and turns by them */
        for (int k = 0; k < 3; k++) {
            *member(vm, t, PE_RE_MEMBER_POS_X + (unsigned)k) += t->spd[k];
            *member(vm, t, 14 + (unsigned)k) += t->spd[3 + k];
        }
        if (t->work == 0) vm->run->player_set = 1;
        t->pc += n;
        return CONTINUE;
    case OP_ADD_ASPEED:                                    /* SCE1.C Add_aspeed: the speeds change by their accelerations */
        for (int k = 0; k < 6; k++) t->spd[k] = (int16_t)(t->spd[k] + t->spd[6 + k]);
        t->pc += n;
        return CONTINUE;
    case OP_PLC_RET:                                       /* SCE2.C Plc_ret: back to normal: no more arrival flag */
        if (t->work >= 0) {
            vm->run->arrived[t->work] = 0;
            vm->run->actor_stopped[t->work] = 0;
        }
        if (look_actor(t->work) >= 0) vm->run->looks.neck[t->work].flags = 0;   /* Neck_flg 0: the head comes back */
        if (t->work == 0) release_player(vm->run);
        if (t->work == 1) {                                /* Routine_0 1: Spl_Auto, which idles until it follows */
            vm->run->partner_dest = (PeReActorDestination){0};
            vm->run->partner_routine = vm->run->partner_step = 0;
            vm->run->pl_motion[1] = routine_clip(PE_RE_CLIP_SUB0, 2);
            *member(vm, t, PE_RE_MEMBER_ROUTINE0) = 1, *member(vm, t, PE_RE_MEMBER_ROUTINE1) = 0;
        }
        if (enemy_work(t->work)) {
            vm->run->enemy_dest[t->work - 2] = (PeReActorDestination){0};
            if (vm->run->scene[t->work - 2].direct) vm->run->scene[t->work - 2] = (PeReSceneMotion){0};
        }
        t->pc += n;
        return CONTINUE;
    case 0x7a:                                             /* parts_bomb */
    case 0x7b: {                                           /* parts_down */
        const unsigned part = ins[code == 0x7a ? 2 : 1];
        if (!enemy_work(t->work) || part >= PE_RE_ACTOR_PARTS || !vm->run->works[t->work][0])
            goto unsupported;
        PeRePartCommand *cmd = &vm->run->enemy_parts[t->work - 2][part];
        const uint32_t seq = ++vm->run->part_cmd_seq;
        if (code == 0x7a) {
            *cmd = (PeRePartCommand){
                .seq = seq, .action = PE_RE_PART_BURST, .rgb = {ins[3], ins[4], ins[5]},
                .heading = s16(ins + 6), .speed = s16(ins + 8), .drag = s16(ins + 10),
                .vertical_speed = s16(ins + 12), .gravity = s16(ins + 14)
            };
        } else {
            *cmd = (PeRePartCommand){
                .seq = seq, .action = PE_RE_PART_FALL, .heading = s16(ins + 2), .speed = s16(ins + 4),
                .vertical_speed = s16(ins + 6), .gravity = (int8_t)ins[8],
                .spin = {s16(ins + 10), s16(ins + 12), s16(ins + 14)}
            };
        }
        t->pc += n;
        return CONTINUE;
    }
    case OP_SCE_EM_SET: case OP_SCE_EM_SET2: {             /* SCE2.C Sce_em_set, Sce_em_set2: the last successful spawn owns the slot. */
        const unsigned late = vm->flags->work[PE_RE_WORK_STAGE] >= 3 || pe_re_flag(vm->flags, PE_RE_FG_STATUS, 6);
        const unsigned group = PE_RE_FG_ENEMY + late;
        if (code == OP_SCE_EM_SET2)                        /* Sce_em_set2: first rolled (ExData2/3, rate at 22) */
            placement_roll(vm, group, PE_RE_FG_EX0 + 2 + late, ins[9], ins[22]);
        if (ins[9] != 0xff && pe_re_flag(vm->flags, group, ins[9])) { t->pc += n; return CONTINUE; }
        PeReScdRun *r = vm->run;
        int k = 0;
        while (k < r->nenemy && vm->rdt[r->enemy[k] + 2] != ins[2]) k++;
        if (k < PE_RE_ENEMIES_MAX) {
            r->enemy[k] = t->pc;
            if (k == r->nenemy) r->nenemy++;
        }
        /* Em_no + 2 is the work (G.pEnemy): -1 is the partner's (Ada, Sherry, Ben...), 0 up the enemies' */
        const int slot = (int8_t)ins[2] == -1 ? 1 : work_slot(3, (int8_t)ins[2]);
        if (slot == 1) {
            int16_t *w = r->works[1];
            memset(w, 0, sizeof r->works[1]);
            r->actor_stopped[1] = r->arrived[1] = 0;
            r->partner_dest = (PeReActorDestination){0}, r->pl_motion[1] = (PeReSceneMotion){0};
            r->partner_model_type = ins[8];
            em_set_work(w, ins);
            /* SPL.C Spl_Init: Type 0x400 makes it the following partner (Routine_0 1, STAT_SUB_PLAYER on, its
             * life from Dummy[0]); else it's the scene's (Routine 4 / 6, Spl_sce06), and Ada, Sherry and
             * their other forms (0x41, 0x43, 0x45, 0x4F) take STAT_SUB_PLAYER off. Either way it stands in
             * its idle loop (sub bank move 2) until its routine or a script moves it. */
            const int follows = (uint16_t)w[PE_RE_MEMBER_TYPE] & 0x400;
            w[PE_RE_MEMBER_ROUTINE0] = follows ? 1 : 4, w[PE_RE_MEMBER_ROUTINE1] = follows ? 0 : 6;
            if (follows) pe_re_flag_set(vm->flags, PE_RE_FG_STATUS, 3, 1);
            else if (ins[3] == 0x41 || ins[3] == 0x43 || ins[3] == 0x45 || ins[3] == 0x4F)
                pe_re_flag_set(vm->flags, PE_RE_FG_STATUS, 3, 0);
            r->partner_routine = r->partner_step = r->partner_life_u = 0;
            r->partner_route_cnt = r->partner_way_set = 0;          /* a new ENEMY_WORK: no Dest yet */
            r->pl_motion[1] = routine_clip(PE_RE_CLIP_SUB0, 2);
        } else if (slot >= 0) {                            /* SCE_EM_SET_WORK: id, type, floor, position, facing */
            int16_t *w = r->works[slot];
            memset(w, 0, sizeof r->works[slot]);
            r->em_dead[slot - 2] = r->em_busy[slot - 2] = 0;
            r->em_alerted[slot - 2] = 0;
            r->em_idle_ticks[slot - 2] = 0;
            r->em_ready[slot - 2] = 0;
            r->em_model_type[slot - 2] = ins[8];           /* SCE_EM_SET_WORK.Model_type (DOOR.H) */
            r->scene[slot - 2] = (PeReSceneMotion){0};
            r->enemy_dest[slot - 2] = (PeReActorDestination){0};
            memset(r->enemy_parts[slot - 2], 0, sizeof r->enemy_parts[slot - 2]);
            r->actor_stopped[slot] = r->arrived[slot] = 0;
            em_set_work(w, ins);
            if (pe_re_scene_kind(ins[3])) w[PE_RE_MEMBER_ROUTINE0] = ins[3] == 0x2c ? 1 : 2;
        }
        t->pc += n;
        return CONTINUE;
    }
    case OP_SPLC_RET: case OP_SPLC_SCE: {                  /* SCE2.C Splc_ret, Splc_sce: the work (the partner) back to */
        const int back = code == OP_SPLC_RET;              /* following, or held by the scene: its routine 1, 0, 0, 0 or */
        int16_t *type = member(vm, t, PE_RE_MEMBER_TYPE);   /* 4, 6, 0, 0, its Type bits, and STAT_SUB_PLAYER */
        *member(vm, t, PE_RE_MEMBER_ROUTINE0) = back ? 1 : 4;
        *member(vm, t, PE_RE_MEMBER_ROUTINE1) = back ? 0 : 6;
        *member(vm, t, PE_RE_MEMBER_ROUTINE1 + 1) = *member(vm, t, PE_RE_MEMBER_ROUTINE1 + 2) = 0;
        *type = (int16_t)(back ? ((uint16_t)*type & 0xAFFF) | 0x400 : ((uint16_t)*type | 0x5000) & 0xFBFF);
        pe_re_flag_set(vm->flags, PE_RE_FG_STATUS, 3, back);   /* bit 28 */
        if (t->work == 1) {                                /* the partner stands in its idle loop until it moves */
            vm->run->partner_routine = vm->run->partner_step = 0;
            if (!vm->run->pl_motion[1].active || vm->run->pl_motion[1].routine)
                vm->run->pl_motion[1] = routine_clip(PE_RE_CLIP_SUB0, 2);   /* Spl_sce06 / Aida_mv00 */
        }
        t->pc += n;
        return CONTINUE;
    }
    case OP_OBJ_MODEL_SET: {                               /* SCE1.C Obj_model_set: a scene object (a shelf): where it stands, its facing */
        const int slot = work_slot(4, ins[1]);             /* (zones on it are placed by it: pe_re_zone_base) */
        if (slot >= 0) {
            int16_t *w = vm->run->works[slot];
            /* Be_flg: a placed object is taken off (0), else the record's flags and OM_ENABLED, which
             * the attribute's OM_DISABLED_2 (0x20) clears again; the other fields as the record has them */
            w[0] = w[0] ? 0 : (int16_t)((le16(ins + 10) | 1) & ~(s16(ins + 12) & 0x20 ? 1 : 0));
            w[PE_RE_MEMBER_ID] = ins[2], w[PE_RE_MEMBER_NFLOOR] = ins[6], w[PE_RE_MEMBER_TYPE] = (int16_t)le16(ins + 8);
            w[PE_RE2_MEMBER_ATTRIBUTE] = s16(ins + 12);
            for (int k = 0; k < 3; k++) {
                w[PE_RE_MEMBER_POS_X + k] = s16(ins + 14 + 2 * k), w[14 + k] = s16(ins + 20 + 2 * k);
                w[PE_RE2_MEMBER_OFS_X + k] = s16(ins + 26 + 2 * k), w[PE_RE2_MEMBER_AT_W + k] = s16(ins + 32 + 2 * k);
            }
            /* a colour (0x80) or texture (0x40) change in ins[3]: a Cc_parts slot, ctr ins[3], wait ins[4],
             * num ins[5], cnt 0, the only works Col_chg_set reaches */
            if (ins[3] & 0xC0)
                vm->run->looks.color_cycle[slot] = (PeReColorCycle){.set = 1, .ctr = ins[3], .wait = ins[4],
                                                                     .num = ins[5], .wait_rem = ins[4]};
        }
        t->pc += n;
        return CONTINUE;
    }
    case OP_SE_ON:                                         /* SCE2.C Se_on: bank ins[1], sound ins[2] */
        if (vm->door && ins[1] == 0) {                     /* a door's script: its file's bank, loaded as bank 0
                                                            * (DOOR.C Door_snd_trans) */
            if (vm->run->door_se_count < sizeof vm->run->door_se) vm->run->door_se[vm->run->door_se_count++] = ins[2];
            t->pc += n;
            return CONTINUE;
        }
        if (ins[1] != 2) goto unsupported;
        {
            uint8_t waves[8];
            const unsigned nw = room_se_waves(vm, ins[2], waves);
            for (unsigned k = 0; k < nw && vm->run->sound_count < sizeof vm->run->sound_cues; k++)
                vm->run->sound_bank[vm->run->sound_count] = PE_RE_SOUND_ROOM,
                vm->run->sound_cues[vm->run->sound_count++] = waves[k];
        }
        t->pc += n;
        return CONTINUE;
    case 0x59: /* Xa_on */
        vm->run->voice_mode = ins[1];
        vm->run->voice_track = (uint16_t)(ins[2] | ins[3] << 8);
        vm->run->voice_pending = 1;
        vm->run->voice_busy = vm->run->voice_managed;
        t->pc += n;
        return CONTINUE;
    case 0x5f: /* Xa_vol */
        if (ins[1] < 0x80) {
            vm->run->voice_volume = ins[1];
            vm->run->voice_volume_set = 1;
        }
        t->pc += n;
        return CONTINUE;
    case OP_BGM_TABLE_SET: {   /* SCE2.C Sce_bgmtbl_set */
        /* Stage is one-based. Each bank ID has a separate control byte. */
        const uint16_t cue = (uint16_t)((ins[4] | ins[6]) | (ins[5] | ins[7]) << 8);
        if (!ins[3] || (vm->host && vm->host->set_room_bgm &&
            vm->host->set_room_bgm(vm->host->ctx, ins[3] - 1u, ins[2], cue))) goto unsupported;
        t->pc += n;
        return CONTINUE;
    }
    case OP_BGM_CONTROL: {   /* SCE2.C Sce_bgm_control: SND.C Snd_bgm_ctr(ch << 28 | cmd << 24 | idx << 16 |
                              * vol << 8 | pan), its bytes ins[1-5] */
        const unsigned ch = ins[1] & 0xF, cmd = ins[2] & 0xF;
        if (ch >= 3) goto unsupported;                     /* Seq_ctr has three channels */
        if (cmd >= 1 && cmd <= 5) {                        /* play, stop, replay, pause, fade out */
            vm->run->bgm_command[ch] = (uint8_t)cmd;
            ++vm->run->bgm_revision[ch];
        }
        /* a volume byte (vol - 1) sets the channel VAB's master volume when idx is 0 (the main VAB for
         * channel 0, the sub VAB for 1 and 2); a program's volume (idx > 0) and the pan bytes have
         * nothing to act on in a recorded song */
        if (ins[4] && !ins[3]) vm->run->bgm_volume[ch ? 1 : 0] = ins[4];
        t->pc += n;
        return CONTINUE;
    }
    case OP_AOT_ON:                                        /* SCE1.C Aot_on: the zone acts now, as if set off */
        if (vm->run->naot_on < PE_RE_AOT_ON_MAX) vm->run->aot_on[vm->run->naot_on++] = ins[1];
        t->pc += n;
        return CONTINUE;
    case OP_ITEM_LOST: case OP_ITEM_CK_LOST: case OP_ITEM_GET:   /* SCE2.C Sce_Item_lost, Sce_Item_lost2, Sce_Item_get */
        if (vm->host && code == OP_ITEM_GET && vm->host->give) vm->host->give(vm->host->ctx, ins[1], n > 2 ? ins[2] : 1);
        else if (vm->host && code != OP_ITEM_GET && vm->host->lose && !(code == OP_ITEM_CK_LOST && !ins[2]))
            vm->host->lose(vm->host->ctx, ins[1], code == OP_ITEM_CK_LOST ? ins[2] : 0);   /* Sce_Item_lost2 taking 0 takes nothing */
        t->pc += n;
        return CONTINUE;
    case OP_AOT_RESET:   /* SCE1.C Aot_reset */
        if (vm->run->nreset < PE_RE_RESETS_MAX) {
            PeReReset *r = &vm->run->reset[vm->run->nreset++];
            r->id = ins[1], r->sce = ins[2], r->sat = ins[3];
            memcpy(r->data, ins + 4, sizeof r->data);
        }
        t->pc += n;
        return CONTINUE;
    case OP_ESPR_ON:   /* SCE2.C Sce_espr_on: Esp_call(bit, dir_y, Get_matrix(ins[4], ins[5]), svec) */
    case OP_ESPR_ON2:   /* SCE2.C Sce_espr_on2: Esp_call2, Id2 ins[1] and dir_y the unsigned word */
        if (esp_start(vm, code == OP_ESPR_ON2 ? PE_RE_ESP_CALL2 : PE_RE_ESP_CALL, ins, ins[4], ins[5],
                      code == OP_ESPR_ON2 ? le16(ins + 14) << 16 | ins[1] : (uint32_t)(int32_t)s16(ins + 14),
                      ins + 8, NULL)) goto unsupported;
        t->pc += n;
        return CONTINUE;
    case OP_ESPR_KILL: {   /* SCE2.C Sce_espr_kill: ESP.C Esp_kill(id, type, Get_matrix(ins[3], ins[4])) */
        const PeReEspMat m = pe_re_esp_mat(ins[3], ins[4]);
        pe_re_esp_kill(&vm->run->esp, ins[1], ins[2], &m);
        t->pc += n;
        return CONTINUE;
    }
    case OP_ESPR_KILL2:   /* SCE2.C Sce_espr_kill2: ESP.C Esp_kill2, by Id2 (0 for all but the *2 calls') */
        pe_re_esp_kill2(&vm->run->esp, ins[1]);
        t->pc += n;
        return CONTINUE;
    case OP_DIR_CK: {                                      /* SCE1.C Dir_ck: the work faces a point (work_copy may fill it) */
        const int x = *member(vm, t, PE_RE_MEMBER_POS_X), z = *member(vm, t, PE_RE_MEMBER_POS_Z);
        const int ok = facing(x, z, *member(vm, t, PE_RE_MEMBER_CDIR_Y), s16(ins + 2), s16(ins + 4), s16(ins + 6));
        t->pc += n;
        return ok ? CONTINUE : FALSE_COND;
    }
    case OP_ITEM_CMP: {                                    /* SCE2.C Sce_Item_cmp: the equipped item's count against ins[2] */
        int num = vm->host && vm->host->equipped_count ? vm->host->equipped_count(vm->host->ctx) : -1;
        if (num < 0) num = 1;
        t->pc += n;
        return item_cmp((uint8_t)num, ins[1], ins[2]) ? CONTINUE : FALSE_COND;
    }
    case OP_EM_POS_CK: {                                   /* SCE2.C Sce_em_pos_ck: nothing walls works ins[1] and ins[2] apart */
        const unsigned a = ins[1], b = ins[2];           /* G.pEnemy: 0 the player, 1 the partner, 2 on enemies */
        const PeRe2RoomCollision *room = vm->host && vm->host->collision ? vm->host->collision(vm->host->ctx) : NULL;
        int clear = 1;
        if (a < 2 + PE_RE_ENEMIES_MAX && b < 2 + PE_RE_ENEMIES_MAX) {
            const int16_t *p = vm->run->works[a], *q = vm->run->works[b];
            const int pa[3] = {p[PE_RE_MEMBER_POS_X], p[PE_RE_MEMBER_POS_Y], p[PE_RE_MEMBER_POS_Z]};
            const int pb[3] = {q[PE_RE_MEMBER_POS_X], q[PE_RE_MEMBER_POS_Y], q[PE_RE_MEMBER_POS_Z]};
            clear = !line_blocked(room, pa, pb, le16(ins + 4), ins[3]);
        }
        t->pc += n;
        return clear ? CONTINUE : FALSE_COND;
    }
    case OP_POISON_CK:                                     /* SCE2.C Poison_ck: Poison_timer running */
        t->pc += n;
        return vm->host && vm->host->poisoned && vm->host->poisoned(vm->host->ctx) ? CONTINUE : FALSE_COND;
    case OP_BREAK_POINT: t->pc += n; return CONTINUE;   /* SCE1.C Break_point */
    case OP_FADE_SET:                                      /* SCE2.C Sce_fade_set through MAIN.C Fade_set: */
        if (ins[1] < PE_RE_FADES) {                        /* fade ins[1], blend ins[2], mask ins[3], step */
            PeReFade *f = &vm->run->fade[ins[1]];          /* s16 at 4: rising from 0, or falling from the top */
            const int16_t add = s16(ins + 4);
            f->on = 1, f->blend = ins[2] & 3, f->mask = ins[3], f->add = add;
            f->kido = add < 0 ? (int16_t)(add + 0x8000) : 0;
        }
        t->pc += n;
        return CONTINUE;
    case OP_SHAKE_ON: {                                    /* SCE2.C Sce_shake_on through LINE_SCR.C line_trans: */
        const int slide = (int8_t)ins[1], copy = (int8_t)ins[2];   /* each line this frame from `copy` lines */
        if ((slide | copy) && slide >= 0)                  /* down, `slide` pixels left; a slide the other way */
            vm->run->shake_dx = (int8_t)-slide, vm->run->shake_dy = (int8_t)-copy;   /* is skipped */
        t->pc += n;
        return CONTINUE;
    }
    case OP_FADE_ADJUST:                                   /* SCE2.C Sce_fade_adjust: fade ins[1]'s brightness */
        if (ins[1] < PE_RE_FADES) {
            vm->run->fade[ins[1]].kido = s16(ins + 2);
            vm->run->fade[ins[1]].on = 1;
        }
        t->pc += n;
        return CONTINUE;
    case OP_SE_VOL:                                        /* SCE2.C Se_vol: a toggle. The first scales the */
        vm->run->se_scaled ^= 1;                           /* effects' volume to ins[1] percent, the next puts */
        if (vm->run->se_scaled) vm->run->se_percent = ins[1];   /* it back (Sce.Se_vol, cleared per room) */
        t->pc += n;
        return CONTINUE;
    case OP_WEAPON_CHG:                                    /* SCE2.C Weapon_chg: the player's weapon, by item */
        if (vm->host && vm->host->equip) vm->host->equip(vm->host->ctx, ins[1]);
        t->pc += n;
        return CONTINUE;     /* SCE1.C Break_point: a debugger's stop, nothing in retail */
    case OP_PLC_HEAL:                                      /* SCE2.C Plc_heal: full life, the poison gone */
        vm->run->heals++;
        if (vm->host && vm->host->heal) vm->host->heal(vm->host->ctx);
        t->pc += n;
        return CONTINUE;
    case OP_POISON_CLR:                                    /* SCE2.C Poison_clr: no poison, and the player's */
        release_player(vm->run);                           /* routine back to normal control (Routine 1, 0, 0, 0) */
        if (vm->host && vm->host->cure_poison) vm->host->cure_poison(vm->host->ctx);
        t->pc += n;
        return CONTINUE;
    case OP_EVT_NEXT2:                                     /* SCE2.C Evt_next2: the partner's life (Dummy[0]) to 200 */
        partner_life_set(vm->flags, PE_RE_SPL_MAX_LIFE, 0);   /* and her poison (Dummy1[1]) off; no yield */
        t->pc += n;
        return CONTINUE;
    case OP_FLR_SET:                                       /* SCE2.C Flr_set: floor ins[1]'s footstep sound */
        if (ins[1] < sizeof vm->run->looks.floor_set)      /* on (mode 1 clears its 0x80) or off */
            vm->run->looks.floor_set[ins[1]] = ins[2] == 1 ? 1 : 2;
        t->pc += n;
        return CONTINUE;
    case OP_SUPER_SET: {                                   /* SCE1.C Super_set: the work rides on a parent (ins[2]; */
        const int parent = super_parent(ins[2]);           /* a part of it, ins[3] & 0x80, counts as the whole), */
        if (t->work >= 0)                                  /* placed and turned relative to it */
            vm->run->looks.super[t->work] = parent >= 0 && parent != t->work ? (int16_t)(0x100 | ins[2]) : 0;
        for (int k = 0; k < 3; k++)
            *member(vm, t, PE_RE_MEMBER_POS_X + k) = s16(ins + 4 + 2 * k), *member(vm, t, 14 + k) = s16(ins + 10 + 2 * k);
        t->pc += n;
        return CONTINUE;
    }
    case OP_SUPER_RESET:                                   /* SCE1.C Super_reset: off the parent, where it is now */
        if (t->work >= 0) {
            int place[3];
            if (pe_re_scd_world(vm->run, t->work, &place[0], &place[1], &place[2], NULL))
                for (int k = 0; k < 3; k++) vm->run->works[t->work][PE_RE_MEMBER_POS_X + k] = (int16_t)place[k];
            vm->run->looks.super[t->work] = 0;
            for (int k = 0; k < 3; k++) vm->run->works[t->work][14 + k] = s16(ins + 2 + 2 * k);
        }
        t->pc += n;
        return CONTINUE;
    case OP_SUPER_ON: {                                    /* SCE1.C Super_on: put the work at a point on a */
        const int parent = super_parent(ins[2]);           /* parent, with composed 3D pitch/yaw/roll */
        const int local[3] = {s16(ins + 4), s16(ins + 6), s16(ins + 8)};
        int place[3] = {local[0], local[1], local[2]};
        if (parent >= 0) on_parent(vm->run, parent, local, place);
        for (int k = 0; k < 3; k++) *member(vm, t, PE_RE_MEMBER_POS_X + k) = (int16_t)place[k];
        /* Its direction is the world matrix's +X (1000 along it, ApplyMatrixSV) as PL_WEP2.C Bow_3D
         * reads it: Cdir_x 0, Cdir_y the yaw and Cdir_z the pitch, Bow_3D's (pitch - 0x400) & 0xFFF
         * plus 0x400. The record's turn about +X is lost, as in RE2. */
        double l[3][3], pm[3][3], d[3];
        rot_matrix_3d(s16(ins + 10), s16(ins + 12), s16(ins + 14), l);
        if (parent >= 0) {
            const int16_t *p = vm->run->works[parent];
            rot_matrix_3d(p[14], p[PE_RE_MEMBER_CDIR_Y], p[16], pm);
        } else {
            rot_matrix_3d(0, 0, 0, pm);
        }
        for (int i = 0; i < 3; i++) d[i] = 1000.0 * (pm[i][0] * l[0][0] + pm[i][1] * l[1][0] + pm[i][2] * l[2][0]);
        const long dx = lround(d[0]), dy = lround(d[1]), dz = lround(d[2]);
        const int yaw = rot_3d(dx, dz), pitch = rot_3d(lround(sqrt((double)(dx * dx + dz * dz))), -dy);
        *member(vm, t, 14) = 0;
        *member(vm, t, PE_RE_MEMBER_CDIR_Y) = (int16_t)yaw;
        *member(vm, t, 16) = (int16_t)(((pitch - 0x400) & 0xFFF) + 0x400);
        t->pc += n;
        return CONTINUE;
    }
    case OP_PARTS_SET: {                                   /* SCE1.C Parts_set: one field (ins[3]) of part ins[2] */
        PeReLooks *lk = &vm->run->looks;                   /* of the work, the latest kept */
        if (t->work >= 0) {
            const PeRePartEdit e = {(uint8_t)t->work, (int8_t)ins[2], (int8_t)ins[3], s16(ins + 4)};
            int i = 0;
            while (i < lk->nparts && !(lk->part_edit[i].work == e.work && lk->part_edit[i].part == e.part &&
                                       lk->part_edit[i].field == e.field)) i++;
            if (i < PE_RE_PART_EDITS) {
                lk->part_edit[i] = e;
                if (i == lk->nparts) lk->nparts++;
            }
        }
        t->pc += n;
        return CONTINUE;
    }
    case OP_RBJ_RESET: vm->run->looks.rbj_resets++; t->pc += n; return CONTINUE;   /* SCE1.C Rbj_reset: reloads the room objects (ROOM.C Replace_rdt) */
    case OP_PLC_NECK: {                                    /* SCE2.C Plc_neck: where the work's head looks */
        const int a = look_actor(t->work);                 /* (mode ins[1]: 0 front ... 5 trace, 6 auto) */
        if (a >= 0) {
            PeReLooks *lk = &vm->run->looks;
            static const uint8_t mode_flags[7] = {         /* Neck_flg for modes 0-6, with SCE_SPEED */
                NECK_SCE | NECK_LOCK_YAW | NECK_FREEZE_PITCH, NECK_SCE | NECK_TARGET, NECK_SCE | NECK_FIXED,
                NECK_SCE | NECK_LOCK_YAW | NECK_FIXED | NECK_NOD, NECK_SCE | NECK_FIXED | NECK_FREEZE_PITCH | NECK_SHAKE,
                NECK_SCE | NECK_TARGET, 0};
            lk->neck[a].flags = ins[1] < 7 ? mode_flags[ins[1]] : NECK_SCE;
            lk->neck[a].set = 1, lk->neck[a].mode = ins[1], lk->neck[a].attr = (uint16_t)le16(ins + 8);
            for (int k = 0; k < 3; k++) lk->neck[a].point[k] = s16(ins + 2 + 2 * k);
            if (ins[1] == 5) {                             /* PLC_NECK_TRACE: x a work type, y an enemy: as a */
                const int x = lk->neck[a].point[0];        /* G.pEnemy index, y -0x8000 */
                lk->neck[a].point[0] = (int16_t)(x == 1 ? 0 : x == 2 ? 1 : lk->neck[a].point[1] + 2);
                lk->neck[a].point[1] = -0x8000;
            }
        }
        t->pc += n;
        return CONTINUE;
    }
    case OP_KAGE_SET: {                                    /* SCE2.C Kage_set: a shadow's colour and size */
        const int a = look_actor(ins[1] == 1 ? 0 : ins[1] == 2 ? 1 : ins[1] == 3 ? work_slot(3, (int8_t)ins[2]) : -1);
        if (a >= 0) {
            PeReLooks *lk = &vm->run->looks;
            lk->shadow[a].set = 1;
            memcpy(lk->shadow[a].rgb, ins + 3, 3);
            lk->shadow[a].half_x = s16(ins + 6), lk->shadow[a].half_z = s16(ins + 8);
            lk->shadow[a].off_x = s16(ins + 10), lk->shadow[a].off_z = s16(ins + 12);
        }
        t->pc += n;
        return CONTINUE;
    }
    case OP_COL_CHG_SET:                                   /* SCE2.C Col_chg_set: the work's colour cycle, */
        if (t->work >= 0 && vm->run->looks.color_cycle[t->work].set) {   /* only one Obj_model_set made */
            PeReLooks *lk = &vm->run->looks;
            lk->color_cycle[t->work].set = 1;
            lk->color_cycle[t->work].ctr = (uint8_t)(ins[1] | (lk->color_cycle[t->work].ctr & 0xC0));
            lk->color_cycle[t->work].cnt = ins[2], lk->color_cycle[t->work].wait = ins[3];
            lk->color_cycle[t->work].num = ins[4], lk->color_cycle[t->work].wait_rem = ins[3];
        }
        t->pc += n;
        return CONTINUE;
    case OP_PLC_GUN:                                       /* SCE2.C Plc_gun: routine 4 (aiming), step ins[1] */
        *member(vm, t, PE_RE_MEMBER_ROUTINE0) = 4, *member(vm, t, PE_RE_MEMBER_ROUTINE1) = ins[1];
        *member(vm, t, PE_RE_MEMBER_ROUTINE1 + 1) = *member(vm, t, PE_RE_MEMBER_ROUTINE1 + 2) = 0;
        *member(vm, t, PE_RE_MEMBER_SCE_FREE0) = *member(vm, t, PE_RE_MEMBER_SCE_FREE1) = 0;
        t->pc += n;
        return CONTINUE;
    case OP_PLC_GUN_EFF: t->pc += n; return CONTINUE;     /* SCE2.C Plc_gun_eff: stack stores only, nothing kept */
    case OP_LIGHT_POS_SET: case OP_LIGHT_KIDO_SET: case OP_LIGHT_COLOR_SET:   /* SCE2.C Light_pos_set, Light_kido_set, Light_color_set: the lights */
    case OP_LIGHT_POS_SET2: case OP_LIGHT_KIDO_SET2: case OP_LIGHT_COLOR_SET2: {   /* SCE2.C Light_pos_set2, Light_kido_set2, Light_color_set2: of this cut or cut ins[1/2] */
        PeReLightEdit e = {0};
        const int here = code == OP_LIGHT_POS_SET || code == OP_LIGHT_KIDO_SET || code == OP_LIGHT_COLOR_SET;
        const int cam = vm->run->camera;
        switch (code) {
        case OP_LIGHT_POS_SET: case OP_LIGHT_POS_SET2:     /* SCE2.C Light_pos_set, Light_pos_set2: light ins[2]'s x, y or z (member 11, 12, 13) */
            e = (PeReLightEdit){.cut = here ? (uint8_t)cam : ins[1], .kind = PE_RE_LIGHT_POS, .index = ins[2],
                                .axis = (uint8_t)(ins[3] - PE_RE_MEMBER_POS_X), .value = s16(ins + 4)};
            break;
        case OP_LIGHT_KIDO_SET:   /* SCE2.C Light_kido_set */
            e = (PeReLightEdit){.cut = (uint8_t)cam, .kind = PE_RE_LIGHT_KIDO, .index = ins[1], .value = s16(ins + 2)};
            break;
        case OP_LIGHT_KIDO_SET2:   /* SCE2.C Light_kido_set2 */
            e = (PeReLightEdit){.cut = ins[2], .kind = PE_RE_LIGHT_KIDO, .index = ins[3], .value = s16(ins + 4)};
            break;
        default:
            e = (PeReLightEdit){.cut = here ? (uint8_t)cam : ins[1], .kind = PE_RE_LIGHT_COLOR,
                                .index = here ? ins[1] : ins[2]};
            memcpy(e.rgb, ins + (here ? 2 : 3), 3);
        }
        PeReLooks *lk = &vm->run->looks;
        if (e.kind != PE_RE_LIGHT_POS || e.axis < 3) {
            int i = 0;
            while (i < lk->nlight && !(lk->light[i].cut == e.cut && lk->light[i].kind == e.kind &&
                                       lk->light[i].index == e.index && lk->light[i].axis == e.axis)) i++;
            if (i < PE_RE_LIGHT_EDITS) {
                lk->light[i] = e;
                if (i == lk->nlight) lk->nlight++;
            }
        }
        t->pc += n;
        return CONTINUE;
    }
    case OP_MIRROR_SET: {                                  /* SCE2.C Mirror_set: the room's mirror plane */
        PeReLooks *lk = &vm->run->looks;
        lk->mirror.on = 1, lk->mirror.flg = ins[1];
        pe_re_flag_set(vm->flags, PE_RE_FG_STATUS, 31 - 16, 1);   /* STAT_MIRROR_MATRIX */
        lk->mirror.pos = s16(ins + 2), lk->mirror.min = s16(ins + 4), lk->mirror.max = s16(ins + 6);
        t->pc += n;
        return CONTINUE;
    }
    case OP_MIZU_DIV_SET: vm->run->looks.mizu_div = ins[1]; t->pc += n; return CONTINUE;   /* SCE2.C Mizu_div_set: water strips */
    case OP_SCR_MOVE:                                      /* SCE2.C Sce_scr_move: the background's scroll */
        vm->run->looks.scroll_set = 1, vm->run->looks.scroll_y = s16(ins + 2);
        t->pc += n;
        return CONTINUE;
    case OP_LINE_START:                                    /* SCE2.C Sce_line_start: line moves this frame, */
        vm->run->looks.line_on = 1, vm->run->looks.line_ot = ins[1];   /* chained at ordering table ins[1] */
        vm->run->looks.line_prio = s16(ins + 2);
        t->pc += n;
        return CONTINUE;
    case OP_LINE_MAIN: {                                   /* SCE2.C Sce_line_main through line_trans: line */
        const int slide = s16(ins + 2), copy = s16(ins + 4);   /* ins[1] from `copy` lines down, `slide` over; */
        PeReLooks *lk = &vm->run->looks;                   /* a slide right is skipped */
        if (ins[1] < PE_RE_LINES && (slide | copy) && slide <= 0) {
            if (!lk->line_set[ins[1]]) lk->nlines++;
            lk->line_set[ins[1]] = 1, lk->line_dx[ins[1]] = (int16_t)slide, lk->line_dy[ins[1]] = (int16_t)copy;
        }
        t->pc += n;
        return CONTINUE;
    }
    case OP_LINE_END: t->pc += n; return CONTINUE;         /* SCE2.C Sce_line_end: closes the chain */
    case OP_DOOR_MODEL_SET: {                              /* DOOR.C Door_model_set: door model ins[1] */
        if (ins[1] < PE_RE_DOOR_MODELS) {
            PeReDoorModel *d = &vm->run->looks.door[ins[1]];
            const uint16_t ramp = d->ramp;                 /* DOOR_WORK.Free: Door_model_init leaves it */
            *d = (PeReDoorModel){.set = 1, .id = ins[2], .type = ins[3], .be = ins[4], .model = ins[5],
                                 .attr2 = (uint16_t)le16(ins + 6), .attr = s16(ins + 8), .ramp = ramp, .rgb = 0x80};
            int16_t *w = vm->run->works[work_slot(5, ins[1])];   /* its work: work_set type 5 reads it */
            w[0] = ins[4];                                 /* Be_flg as the record gives it: 0 isn't drawn */
            if (d->attr2 & 0x800) vm->run->door_close_sound = 1;   /* pDoor->Sound_flg: Door_exit's closing sound */
            for (int k = 0; k < 3; k++) {
                d->pos[k] = s16(ins + 10 + 2 * k), d->dir[k] = s16(ins + 16 + 2 * k);
                w[PE_RE_MEMBER_POS_X + k] = d->pos[k], w[14 + k] = d->dir[k];
            }
        }
        t->pc += n;
        return CONTINUE;
    }
    case OP_ESPR_CONTROL: {                                /* SCE2.C Sce_espr_control: ESP.C Esp_ctrl */
        PeReScdRun *r = vm->run;                           /* id ins[1], type ins[2], routine ins[3], work ins[4..5] */
        memcpy(r->looks.espr_ctrl, ins + 1, 5);
        r->looks.espr_ctrls++;
        const PeReEspMat m = pe_re_esp_mat(ins[4], ins[5]);
        pe_re_esp_ctrl(&r->esp, ins[1], ins[2], ins[3], &m);
        t->pc += n;
        return CONTINUE;
    }
    case OP_ESPR_TASK: {                                   /* SCE2.C Sce_espr_task: kill the sprites on work */
        PeReScdRun *r = vm->run;                           /* ins[1], ins[2], or all of them (WORK_TYPE_ALL, 6) */
        const int all = ins[1] == 6;
        if (all) pe_re_esp_kill_all(&r->esp);
        else pe_re_esp_kill_on(&r->esp, pe_re_esp_mat(ins[1], ins[2]));
        int kept = 0;
        for (int i = 0; i < r->looks.nespr3d; i++)
            if (!all && !same_matrix(r->looks.espr3d[i].kind, (uint8_t)r->looks.espr3d[i].target, ins[1], ins[2]))
                r->looks.espr3d[kept++] = r->looks.espr3d[i];
        r->looks.nespr3d = kept;
        t->pc += n;
        return CONTINUE;
    }
    case OP_ESPR3D_ON: case OP_ESPR3D_ON2: {               /* SCE2.C Sce_espr3d_on, Sce_espr3d_on2: a 3D sprite */
        PeReLooks *lk = &vm->run->looks;
        if (lk->nespr3d == PE_RE_ESPR3D) memmove(lk->espr3d, lk->espr3d + 1, sizeof lk->espr3d - sizeof *lk->espr3d), lk->nespr3d--;
        PeReEspr3d *e = &lk->espr3d[lk->nespr3d++];
        *e = (PeReEspr3d){.on2 = code == OP_ESPR3D_ON2, .arg = ins[1], .kind = ins[4], .target = (int8_t)ins[5],
                          .d0 = (uint16_t)le16(ins + 2), .bit = (uint16_t)le16(ins + 6), .dir_y = s16(ins + 20)};
        for (int k = 0; k < 3; k++) e->pos[k] = s16(ins + 8 + 2 * k), e->pos2[k] = s16(ins + 14 + 2 * k);
        /* ESP.C Esp_call3D / 3D2: Esp_call's start at pos on the work, plus pos2 as the effect's Cdir
         * (its turn when drawn flat); 3D2 tags it with Id2 ins[1]. An effect the room doesn't have is
         * only recorded. */
        esp_start(vm, code == OP_ESPR3D_ON2 ? PE_RE_ESP_CALL3D2 : PE_RE_ESP_CALL3D, ins, ins[4], ins[5],
                  code == OP_ESPR3D_ON2 ? le16(ins + 20) << 16 | ins[1] : (uint32_t)(int32_t)s16(ins + 20),
                  ins + 8, ins + 14);
        t->pc += n;
        return CONTINUE;
    }
    case OP_VIB_SET0: case OP_VIB_SET1: case OP_VIB_FADE_SET: {   /* SCE2.C Vib_set0, Vib_set1, Vib_fade_set, which call PAD.C Pad_vib_set0/1, Pad_vib_fade_set */
        const int fade = code == OP_VIB_FADE_SET, motor = code != OP_VIB_SET0;
        const int time = le16(ins + (fade ? 4 : 2)), delay = le16(ins + (fade ? 6 : 4));
        PeReVibReq *q = time ? vib_request(vm->run, motor) : NULL;
        if (q) {
            *q = (PeReVibReq){.on = 1, .time = (int16_t)time, .delay = (int16_t)delay};
            if (fade) {
                q->step = (int16_t)((ins[3] - ins[2]) * 0x80 / time);
                q->pow_cur = (uint16_t)(ins[2] << 7);
            } else {
                q->pow = motor ? ins[1] : 1;
            }
        }
        t->pc += n;
        return CONTINUE;
    }
    case OP_ST_MAP_HINT:                                   /* SCE2.C St_map_hint: the status screen, on map */
        vm->run->looks.map_hint = (uint8_t)(ins[1] + 1);   /* ins[1] */
        vm->run->looks.map_hints++;
        if (vm->host && vm->host->map_hint) vm->host->map_hint(vm->host->ctx, ins[1]);
        t->pc += n;
        return CONTINUE;
    default:
    unsupported:
        if (!vm->run->skipped++) vm->run->first_skipped = code;
        if (vm->run->skipped_by_op[code] < 0xFFFF) vm->run->skipped_by_op[code]++;
        pe_re_scd_skips[code]++;
        t->pc += n;
        return CONTINUE;
    }
}

/* Sce_scheduler_main: every task in order, each until it yields */
static void schedule(Vm *vm) {
    vm->run->waiting = 0;
    for (int k = 0; k < PE_RE_TASKS; k++) {
        PeReScdTask *t = &vm->run->task[k];
        int own = BUDGET_TASK;
        while (t->status && vm->budget > 0 && !vm->run->movie_request) {
            if (own-- <= 0) { vm->run->stopped++; break; }
            vm->budget--;
            const int r = step(vm, t);
            if (r == CONTINUE) continue;
            if (r == YIELD) {
                if (vm->run->movie_request) vm->run->movie_task = (unsigned)k + 1;
                break;
            }
            if (t->ifel[t->sub] < 0) break;                 /* outside any if: on next frame */
            t->pc = t->ifend[t->sub][t->ifel[t->sub]--];    /* to the end of its if block */
        }
        vm->run->waiting += t->status != 0;
    }
}

static void work_clr(PeReFlags *f) {                       /* Sce_work_clr */
    for (int i = PE_RE_WORK_F_ATARI; i <= PE_RE_WORK_GET_ID; i++) f->work[i] = -1;
    memset(f->bits[PE_RE_FG_USE], 0, sizeof f->bits[PE_RE_FG_USE]);
    memset(&f->bits[5][4], 0, 4);                          /* Room_flg[1]: script bits 32-63 */
}

static int setup(Vm *vm, const PeImpRoomLogic *l, PeReFlags *flags, const PeReScdHost *host, PeReScdRun *run,
                 int budget) {
    uint32_t size = 0;
    if (!l || l->game != PE_IMP_RE2) return 0;
    const uint8_t *rdt = pe_imp_logic_section(l, PE_IMP_LOGIC_RDT0, NULL, &size);
    if (!rdt) return 0;
    vm->rdt = rdt, vm->size = size, vm->flags = flags, vm->host = host, vm->run = run, vm->budget = budget;
    vm->logic = l;
    vm->door = 0;
    return 1;
}

float pe_re_scd_effect_gain(const PeReScdRun *run) {
    return run && run->se_scaled ? run->se_percent / 100.0f : 1.0f;
}

void pe_re_scd_run(const PeImpRoomLogic *l, PeReFlags *flags, const PeReScdHost *host, PeReScdRun *out) {
    Vm vm;
    memset(out, 0, sizeof *out);
    pe_re_esp_init(&out->esp);
    out->esp.random = s_g_random;
    out->message = -1;
    out->camera = out->camera_old = out->bg_camera = flags ? flags->work[PE_RE_WORK_CUT] : 0;
    /* Sce work initialization enables every group in each fixed camera. */
    for (unsigned camera = 0; camera < PE_RE_PRI_CAMERAS; camera++)
        memset(flags->bits[PE_RE_FG_PRI + camera], 0xff, 16);
    if (!setup(&vm, l, flags, host, out, BUDGET_ENTRY)) return;
    if (pe_imp_rdt_section(vm.rdt, vm.size, SCRIPT_INIT, &out->sec[0], &out->len[0])) out->sec[0] = out->len[0] = 0;
    if (pe_imp_rdt_section(vm.rdt, vm.size, SCRIPT_MAIN, &out->sec[1], &out->len[1])) out->sec[1] = out->len[1] = 0;
    if (!out->sec[0] && !out->sec[1]) return;
    out->ran = 1;
    /* These engine flags belong to the room's live scripts, including on reload. */
    pe_re_flag_set(flags, PE_RE_FG_STOP, PE_RE_STOP_PAD_LOCK, 0);
    pe_re_flag_set(flags, PE_RE_FG_STOP, PE_RE_STOP_EVENTS, 0);
    /* ROOM.C Set_room: Status_flg &= 0xFFF04000, every bit but 14 and 20-31 (CINESCO, the voice, the
     * mirror and the status screen among them); here bit b is index 31 - b */
    for (unsigned b = 0; b < 20; b++)
        if (b != 14) pe_re_flag_set(flags, PE_RE_FG_STATUS, 31 - b, 0);
    /* System_flg isn't in the save: the US game sets this at boot and never clears it */
    pe_re_flag_set(flags, PE_RE_FG_SYSTEM, PE_RE_SYS_ALT_DATA_SET, 1);
    roll_random(flags);
    work_clr(flags);
    task_start(&out->task[0], proc_start(&vm, 0, 0));      /* Event_exec(0, 0) on the init script */
    out->task[0].proc = -1;
    task_start(&out->task[1], proc_start(&vm, 1, 0));      /* Event_exec(1, 0) on the main script */
    schedule(&vm);
    esp_move(&vm);
}

int pe_re_scene_kind(unsigned kind) {
    return kind == 0x2c || kind == 0x3e || kind == 0x3f;
}

/* Clip lengths from the retail CDEMD archives. Consulted bio2-ds EM2C/3E/3F
 * and JOINT.C for the commands, sequence completion and reverse playback. */
static unsigned scene_frames(unsigned kind, unsigned move) {
    if (kind == 0x2c) return 66;
    if (kind == 0x3f) return 60;
    return move < 2 ? 20 : 190;
}

static void scene_tick(PeReSceneMotion *motion, int16_t *work) {
    const unsigned kind = (unsigned)work[PE_RE_MEMBER_ID];
    int16_t *routine = &work[PE_RE_MEMBER_ROUTINE0];
    int16_t *command = &work[PE_RE_MEMBER_ROUTINE1];
    int16_t *trigger = &work[PE_RE_MEMBER_SCE_FREE0];
    if (kind == 0x3f && *trigger == 1) {
        *trigger = 0;
        *routine = 2;
        *command = 0;
        *motion = (PeReSceneMotion){.elapsed = 59, .reset_parts = 1};
        return;
    }
    if (!motion->active) {
        if (*routine != 1 || (kind == 0x2c && (*command || !*trigger))) return;
        if (kind == 0x3e && (*command < 0 || *command > 11)) { *routine = 2; return; }
        const unsigned selected = (unsigned)*command;
        *motion = (PeReSceneMotion){.active = 1};
        if (kind == 0x3e) {
            motion->move = (uint8_t)(selected >= 10 ? selected - 10 : selected / 2);
            motion->reverse = (uint8_t)(selected & 1);
            if (selected >= 10) motion->next = (uint8_t)(2 - motion->move);
            *command = motion->next ? 12 : 13;
        } else {
            *command = 1;
        }
        return;
    }
    if (*routine != 1) { motion->active = 0; return; }
    if ((unsigned)motion->elapsed + 1 < scene_frames(kind, motion->move)) {
        motion->elapsed++;
    } else if (motion->next) {
        motion->move = motion->next - 1;
        motion->elapsed = motion->next = 0;
        *command = 13;
    } else {
        motion->active = 0;
        if (kind == 0x2c) *command = 2;
        else *routine = 2;
    }
}

static int scene_part_delta(int frame, int start, int count, int step) {
    const int span = frame - start;
    return (span < 0 ? 0 : span > count ? count : span) * step;
}

int pe_re_scd_scene_actors(const PeReScdRun *run, PeReSceneActor *out, int max) {
    int count = 0;
    for (unsigned slot = 0; slot < 16 && count < max; slot++) {
        const int16_t *work = run->works[2 + slot];
        const unsigned kind = (unsigned)work[PE_RE_MEMBER_ID];
        const PeReSceneMotion *motion = &run->scene[slot];
        int has_part_fx = 0;
        for (unsigned p = 0; p < PE_RE_ACTOR_PARTS; p++)
            if (run->enemy_parts[slot][p].action != PE_RE_PART_ATTACHED) { has_part_fx = 1; break; }
        const int destination_pose = (run->enemy_dest[slot].owned || has_part_fx) && !motion->active;
        const int field_pose = destination_pose ||
                               (motion->active && (motion->direct || motion->routine || (kind >= 0x10 && kind < 0x20)));
        if (!work[0] || run->em_dead[slot] || (!field_pose && !pe_re_scene_kind(kind))) continue;
        PeReSceneActor *actor = &out[count++];
        int wx = work[PE_RE_MEMBER_POS_X], wy = work[PE_RE_MEMBER_POS_Y], wz = work[PE_RE_MEMBER_POS_Z];
        int wrx = work[14], wry = work[PE_RE_MEMBER_CDIR_Y], wrz = work[16];
        pe_re_scd_world_rot(run, 2 + (int)slot, &wx, &wy, &wz, &wrx, &wry, &wrz);
        uint8_t tint[3] = {255, 255, 255};
        pe_re_scd_color_tint(run, 2 + (int)slot, tint);
        *actor = (PeReSceneActor){
            .slot = (uint8_t)slot, .kind = (uint8_t)kind, .move = motion->move,
            .frame = (uint16_t)(!motion->direct && motion->reverse ?
                               scene_frames(kind, motion->move) - 1 - motion->elapsed : motion->elapsed),
            .direct = motion->direct, .start_frame = motion->start_frame, .destination_pose = destination_pose,
            .room_clip = motion->direct && (motion->bank == PE_RE_CLIP_LEGACY ? (work[PE_RE_MEMBER_SCE_FLAGS] & 8) != 0 :
                                            motion->bank == PE_RE_CLIP_ROOM),
            .loop = motion->direct && motion->loop,
            /* a routine's clips play forward: 07/08 step back with clips of their own (SPL_SCE.C) */
            .reverse = motion->direct && !motion->routine && (work[PE_RE_MEMBER_SCE_FLAGS] & 0x80) != 0,
            .clip_bank = motion->direct ? motion->bank : PE_RE_CLIP_LEGACY,
            .own_from_player = (run->em_model_type[slot] & 0x40) != 0,
            .x = (int16_t)wx, .y = (int16_t)wy, .z = (int16_t)wz,
            .dir = (int16_t)wry, .dir_x = (int16_t)wrx, .dir_z = (int16_t)wrz,
            .color_tint = {tint[0], tint[1], tint[2]}, .field_pose = field_pose
        };
        pe_re_scd_neck_turn(run, 2 + (int)slot, &actor->neck_yaw, &actor->neck_pitch);
        pe_re_scd_part_edits(run, 2 + (int)slot, actor);
        if (kind != 0x3f || motion->direct) continue;
        if (motion->reset_parts) {
            actor->absolute_parts = 1;
            actor->part_y[0] = 94, actor->part_y[1] = -103, actor->part_y[2] = 112;
        } else {
            const int frame = motion->elapsed + (motion->active || motion->elapsed);
            actor->part_y[0] = (int16_t)(scene_part_delta(frame, 0, 10, 11) +
                                        scene_part_delta(frame, 10, 13, 12) + scene_part_delta(frame, 23, 7, 11));
            actor->part_y[1] = (int16_t)(scene_part_delta(frame, 40, 1, -12) + scene_part_delta(frame, 41, 7, -13));
            actor->part_y[2] = (int16_t)(scene_part_delta(frame, 47, 7, 12) + scene_part_delta(frame, 54, 6, 11));
        }
    }
    /* The partner (work 1, from Sce_em_set's Em_no 0xFF): its placement's slot 0xFF, posed by a scripted
     * clip or walk (pl_motion[1], partner_dest) as a person enemy is */
    const int16_t *pw = run->works[1];
    const PeReSceneMotion *pm = &run->pl_motion[1];
    if (count < max && pw[0] && (pm->active || run->partner_dest.owned)) {
        PeReSceneActor *actor = &out[count++];
        int wx = pw[PE_RE_MEMBER_POS_X], wy = pw[PE_RE_MEMBER_POS_Y], wz = pw[PE_RE_MEMBER_POS_Z];
        int wrx = pw[14], wry = pw[PE_RE_MEMBER_CDIR_Y], wrz = pw[16];
        pe_re_scd_world_rot(run, 1, &wx, &wy, &wz, &wrx, &wry, &wrz);
        uint8_t tint[3] = {255, 255, 255};
        pe_re_scd_color_tint(run, 1, tint);
        *actor = (PeReSceneActor){
            .slot = 0xFF, .kind = (uint8_t)pw[PE_RE_MEMBER_ID], .move = pm->move, .frame = pm->elapsed,
            .direct = pm->direct, .start_frame = pm->start_frame, .destination_pose = !pm->active,
            .room_clip = pm->direct && pm->bank == PE_RE_CLIP_ROOM, .loop = pm->direct && pm->loop,
            .reverse = pm->direct && !pm->routine && (pw[PE_RE_MEMBER_SCE_FLAGS] & 0x80) != 0,
            .clip_bank = pm->direct ? pm->bank : PE_RE_CLIP_LEGACY,
            .own_from_player = (run->partner_model_type & 0x40) != 0,
            .x = (int16_t)wx, .y = (int16_t)wy, .z = (int16_t)wz,
            .dir = (int16_t)wry, .dir_x = (int16_t)wrx, .dir_z = (int16_t)wrz,
            .color_tint = {tint[0], tint[1], tint[2]}, .field_pose = 1
        };
        pe_re_scd_neck_turn(run, 1, &actor->neck_yaw, &actor->neck_pitch);
        pe_re_scd_part_edits(run, 1, actor);
    }
    return count;
}

/* Enemy stand-ins. Enemies' own code doesn't run here, but a few scenes wait on what it does to a
 * field the scripts read. Each stand-in does just that part, after about how long it takes in game:
 * - enemy 0x31 (a G form), Sce_free[0]:
 *   bit 0x10 is "come out of pod n" (the low nibble); its appearing routine clears the bit when it's
 *   out (EM31.C Em31_mv08_br / Em31_mv08). 5-00's sky tram scene waits on it four times.
 *   bit 1 starts it breaking out of its shell; it sets bit 2 when it's out (EM31.C, the routine
 *   that checks Sce_free0 & 1). 5-09's scene waits on that.
 * - enemy 0x34 (a G form), Sce_free[0]: bit 1 brings it out, and it sets bit 2 once it's out
 *   (EM34.C Em34_mv0d / Em34_mv00); it sets bit 4 when it dies (Em34_die00). 6-17's lift scene
 *   waits on both; the death comes from the battle (pe_re_session_beaten), not a timer.
 * - enemy 0x36 (the last G form): it sets bit 2 of Sce_free[0] when it dies (EM36.C Em36_die00).
 *   7-04's train scene waits on it, again from the battle. */
static void start_enemy_routine(PeReSceneMotion *m, unsigned move, int loop) {
    if (!m->active || !m->routine || m->move != move)
        *m = (PeReSceneMotion){.active = 1, .routine = 1, .move = (uint8_t)move, .loop = (uint8_t)(loop != 0)};
}

/* An enemy routine followed frame by frame (PeReScdRun.em_routine). JOINT.C Joint_move shows frame
 * Move_cnt of move `move` and steps it; past the clip's last frame (f_num, the host's clip_frames) it
 * goes back to 0 and returns 1. Without the host's length the clip is taken as `guess` frames long. The
 * actor draws it from `bank` (a routine clip: direct, not a script's), unless a script's own clip is on. */
static int em_joint(PeReScdRun *run, const PeReScdHost *host, int slot, unsigned bank, unsigned move, unsigned guess) {
    PeReEnemyRoutine *r = &run->em_routine[slot];
    PeReSceneMotion *m = &run->scene[slot];
    r->bank = (uint8_t)bank, r->move = (uint8_t)move;
    if (!(m->direct && !m->routine)) {
        if (!m->active || !m->direct || m->bank != bank || m->move != move)
            *m = (PeReSceneMotion){.active = 1, .direct = 1, .routine = 1, .move = (uint8_t)move,
                                   .mode = (uint8_t)bank, .bank = (uint8_t)bank, .speed = 1};
        m->elapsed = r->move_cnt;
    }
    const int known = host && host->clip_frames ? host->clip_frames(host->ctx, (unsigned)slot, bank, move) : 0;
    const unsigned frames = known > 0 ? (known > 255 ? 255u : (unsigned)known) : guess;   /* Move_cnt is a byte */
    if (++r->move_cnt < frames) return 0;
    r->move_cnt = 0;
    return 1;
}
/* EM_SUB.C Spd_get (R_flg 0): how far frame Move_cnt of the move carries the body since the frame read
 * before it (at frame 0, from the move's start), in the model's frame. As in the game, the frame read
 * before may be another move's. Without the host's travel for this frame: no step, and the next read
 * counts from 0. */
static void em_spd_get(PeReScdRun *run, const PeReScdHost *host, int slot, unsigned bank, unsigned move, int16_t spd[3]) {
    PeReEnemyRoutine *r = &run->em_routine[slot];
    int16_t now[3] = {0, 0, 0};
    if (!r->move_cnt) r->spd_base[0] = r->spd_base[1] = r->spd_base[2] = 0;
    if (!(host && host->clip_speed && host->clip_speed(host->ctx, (unsigned)slot, bank, move, r->move_cnt, now) == 1)) {
        spd[0] = spd[1] = spd[2] = 0;
        r->spd_base[0] = r->spd_base[1] = r->spd_base[2] = 0;
        return;
    }
    for (int k = 0; k < 3; k++) spd[k] = (int16_t)(now[k] - r->spd_base[k]), r->spd_base[k] = now[k];
}
/* EM_SUB.C Add_speedXZ: the step turned by the body's facing (Cdir_y + muki; RotMatrix, ApplyMatrixSV). */
static void em_add_speed_xz(PeReScdRun *run, int slot, const int16_t spd[3], int muki) {
    int16_t *w = run->works[2 + slot];
    if (!spd[0] && !spd[2]) return;
    const double a = (int16_t)(w[PE_RE_MEMBER_CDIR_Y] + muki) * (acos(-1.0) / 2048.0);
    const int32_t c = (int32_t)lround(cos(a) * 4096), sn = (int32_t)lround(sin(a) * 4096);
    w[PE_RE_MEMBER_POS_X] = (int16_t)(w[PE_RE_MEMBER_POS_X] + ((c * spd[0] + sn * spd[2]) >> 12));
    w[PE_RE_MEMBER_POS_Z] = (int16_t)(w[PE_RE_MEMBER_POS_Z] + ((c * spd[2] - sn * spd[0]) >> 12));
}
/* EM_SUB2.C Mot_play: a new move number starts at frame 0 (the bank isn't compared), then Joint_move. */
static int em_play(PeReScdRun *run, const PeReScdHost *host, int slot, unsigned bank, unsigned move, unsigned guess) {
    PeReEnemyRoutine *r = &run->em_routine[slot];
    if (r->move != move) r->move_cnt = 0;
    return em_joint(run, host, slot, bank, move, guess);
}
/* EM_SUB2.C Mot_play_sp: Mot_play with the move's travel (Spd_get), applied while the move still runs. */
static int em_play_sp(PeReScdRun *run, const PeReScdHost *host, int slot, unsigned bank, unsigned move, unsigned guess) {
    PeReEnemyRoutine *r = &run->em_routine[slot];
    int16_t spd[3];
    if (r->move != move) r->move_cnt = 0;
    r->move = (uint8_t)move;
    em_spd_get(run, host, slot, bank, move, spd);
    if (em_joint(run, host, slot, bank, move, guess)) return 1;
    em_add_speed_xz(run, slot, spd, 0);
    return 0;
}
/* The room's moves walked by their travel: Spd_get, Joint_move, Add_speedXZ (EM2A.C's 604 routines). */
static int em_walk(PeReScdRun *run, const PeReScdHost *host, int slot, unsigned move, unsigned guess) {
    int16_t spd[3];
    em_spd_get(run, host, slot, PE_RE_CLIP_ROOM, move, spd);
    const int end = em_joint(run, host, slot, PE_RE_CLIP_ROOM, move, guess);
    em_add_speed_xz(run, slot, spd, 0);
    return end;
}
static void em_set_move(PeReEnemyRoutine *r, unsigned bank, unsigned move, unsigned cnt) {   /* *(ULONG*)&Move_no = */
    r->bank = (uint8_t)bank, r->move = (uint8_t)move, r->move_cnt = (uint8_t)cnt;
}
/* Routine 0x101: the routine is over and the enemy fights; its routine clip goes. */
static void em_routine_end(PeReScdRun *run, int slot) {
    run->em_routine[slot].routine = 0xFF;
    if (!(run->scene[slot].direct && !run->scene[slot].routine)) run->scene[slot] = (PeReSceneMotion){0};
}
static void em_cut(PeReScdRun *run, int camera) {         /* Cut_change */
    if (run->camera != camera) run->camera_old = run->camera, run->camera = camera, run->picture_kept = 0;
}

/* Clip lengths assumed when the host can't say (headless runs): long enough for each routine's own frame
 * checks (Mr. X's move 14 holds at frame 0x33, the alligator's move 6 cuts at 0x46). */
enum { EM_GUESS_FRAMES = 60, EM_GUESS_LONG = 0x50 };

/* EM2A.C: Mr. X with Type bit 0x4000 runs the scene routine Em2a_sce_rtn[Type & 0xF] (Em2a_init), on
 * the move set that Em2a_init swaps into his main one (sub 0; Type 7 keeps his own). Each waits on the
 * room script's Sce_free0, plays his moves and, where it has one, hands him to combat (Routine 0x101).
 * Type 4 and 5 (Em2a_604l, Em2a_604c) also walk the room's moves by their travel. Mot_play_sp moves him
 * by his own moves' travel too, where the host gives it. Their case 0 also clears Sce_free0 (and 602's
 * Sce_free1) as the routine starts; here a script's early write is kept. */
static void mr_x_standin(PeReScdRun *run, const PeReScdHost *host, int slot) {
    int16_t *w = run->works[2 + slot];
    PeReEnemyRoutine *r = &run->em_routine[slot];
    if (run->em_dead[slot]) return;
    if (!r->routine) {
        if (!(w[PE_RE_MEMBER_TYPE] & 0x4000)) { r->routine = 0xFF; return; }   /* placed to fight */
        r->routine = (uint8_t)(1 + (w[PE_RE_MEMBER_TYPE] & 0xf)), r->move = 0xFF;
    }
    if (r->routine == 0xFF) return;
    const unsigned type = r->routine - 1u, bank = type == 7 ? PE_RE_CLIP_OWN : PE_RE_CLIP_SUB0;
    const unsigned f0 = (uint16_t)w[PE_RE_MEMBER_SCE_FREE0];
    switch (type) {
    case 0:                                                /* Em2a_117: through the ceiling, then down */
        switch (r->step) {
        case 0: r->timer = 10, r->step = 1; /* fall through */
        case 1:
            if (!f0) return;
            run->camera_lock = 1;                          /* STAT_CAM_LOCK */
            w[PE_RE_MEMBER_POS_X] = -0x5D3B, w[PE_RE_MEMBER_POS_Y] = -0x2C88, w[PE_RE_MEMBER_POS_Z] = 0x1F8;
            w[PE_RE_MEMBER_CDIR_Y] = 0x800;
            r->step = 2;
            return;
        case 2:
            if (em_play_sp(run, host, slot, bank, 14, EM_GUESS_LONG)) { em_routine_end(run, slot); return; }
            if (r->move_cnt != 0x33) return;
            if (r->timer) {                                /* frame 0x32 held ten frames while he rises */
                w[PE_RE_MEMBER_POS_Y] = (int16_t)(w[PE_RE_MEMBER_POS_Y] - 1000);
                if (!--r->timer) w[PE_RE_MEMBER_SCE_FREE1] = 1;
                r->move_cnt = 0x32;
            } else {
                w[PE_RE_MEMBER_POS_X] = -0x6432, w[PE_RE_MEMBER_POS_Y] = -0x3841, w[PE_RE_MEMBER_POS_Z] = -0x1068;
                w[PE_RE_MEMBER_CDIR_Y] = 0xC20;
                w[PE_RE_MEMBER_TYPE] &= ~0x4000;
            }
        }
        return;
    case 1:                                                /* Em2a_30a: stays the script's */
        switch (r->step) {
        case 0: r->step = 1; /* fall through */
        case 1: if (!(f0 & 1)) return; r->step = 2; /* fall through */
        case 2:
            em_play_sp(run, host, slot, bank, 1, EM_GUESS_FRAMES);
            if (!(f0 & 2)) return;
            r->step = 3, r->bank = PE_RE_CLIP_ROOM, r->move = 0, r->move_cnt = 0;
            return;
        case 3: em_joint(run, host, slot, PE_RE_CLIP_ROOM, 0, EM_GUESS_FRAMES); if (f0 & 4) r->step = 4; return;
        default: em_play_sp(run, host, slot, bank, 1, EM_GUESS_FRAMES); return;
        }
    case 2:                                                /* Em2a_602: drops in, waits for Sce_free1 */
        switch (r->step) {
        case 0: r->step = 1; /* fall through */
        case 1:
            if (!f0) return;
            w[PE_RE_MEMBER_TYPE] &= ~0x4000;
            w[PE_RE_MEMBER_POS_Y] = -0xFA0;
            r->step = 2, r->bank = (uint8_t)bank, r->move = 14;
            /* fall through */
        case 2:
            r->move_cnt = 0x33;
            em_joint(run, host, slot, bank, 14, EM_GUESS_LONG);
            w[PE_RE_MEMBER_POS_Y] = (int16_t)(w[PE_RE_MEMBER_POS_Y] + 1000);
            if (!w[PE_RE_MEMBER_POS_Y]) r->step = 3;
            return;
        case 3: r->step = (uint8_t)(r->step + em_joint(run, host, slot, bank, 14, EM_GUESS_LONG)); return;
        default: if (w[PE_RE_MEMBER_SCE_FREE1]) em_routine_end(run, slot); return;
        }
    case 3:                                                /* Em2a_507 */
        switch (r->step) {
        case 0: r->step = 1; /* fall through */
        case 1:
            if (f0 & 8) { r->step = 5; return; }
            if (!f0) return;
            r->step = 2;
            /* fall through */
        case 2: em_play_sp(run, host, slot, bank, 1, EM_GUESS_FRAMES); if (!(f0 & 2)) return; r->step = 3; /* fall through */
        case 3:
            em_play(run, host, slot, bank, 12, EM_GUESS_FRAMES);
            r->move_cnt = 1;                               /* held on its first frames */
            if (!(f0 & 4)) return;
            r->move_cnt = 0, r->step = 4;
            /* fall through */
        case 4: r->step = (uint8_t)(r->step + em_play_sp(run, host, slot, bank, 12, EM_GUESS_FRAMES)); return;
        default:
            if (f0 & 8) { w[PE_RE_MEMBER_TYPE] &= ~0x4000; em_routine_end(run, slot); }
            return;
        }
    case 6:                                                /* Em2a_20d: move 16 from its frame 0x1A */
        switch (r->step) {
        case 0: r->move_cnt = 0, r->step = 1; /* fall through */
        case 1:
            if (f0 != 1) return;
            r->move_cnt = 0x1A, r->move = 0x10, r->bank = (uint8_t)bank, r->step = 2;
            { int16_t seed[3]; em_spd_get(run, host, slot, bank, 0x10, seed); }   /* Spd_get: from frame 0x1A */
            /* fall through */
        case 2: r->step = (uint8_t)(r->step + em_play_sp(run, host, slot, bank, 0x10, EM_GUESS_FRAMES)); return;
        default: w[PE_RE_MEMBER_TYPE] &= ~0x4000; em_routine_end(run, slot); return;
        }
    case 7:                                                /* Em2a_612: his own move 0 until Sce_free0 is 2 */
        switch (r->step) {
        case 0: em_play_sp(run, host, slot, bank, 0, EM_GUESS_FRAMES); r->step = 1; /* fall through */
        case 1: if (!f0) return; r->step = 2; /* fall through */
        case 2: em_play_sp(run, host, slot, bank, 0, EM_GUESS_FRAMES); if (f0 == 2) r->step = 3; return;
        default: return;
        }
    case 4:                                                /* Em2a_604l: drops in, then walks the room's moves */
        switch (r->step) {
        case 0: w[PE_RE_MEMBER_POS_Y] = -0x61A8, r->step = 1; /* fall through */
        case 1:
            if (f0 != 1) return;
            w[PE_RE_MEMBER_POS_Y] = -0x5DC0, r->step = 2;
            em_set_move(r, bank, 0xE, 0x33);
            /* fall through */
        case 2:
            r->move_cnt = 0x33;
            em_joint(run, host, slot, bank, 0xE, EM_GUESS_LONG);
            w[PE_RE_MEMBER_POS_Y] = (int16_t)(w[PE_RE_MEMBER_POS_Y] + 1000);
            if (w[PE_RE_MEMBER_POS_Y] == -0x4650) r->step = 3;
            return;
        case 3: r->step = (uint8_t)(r->step + em_joint(run, host, slot, bank, 0xE, EM_GUESS_LONG)); return;
        case 4: if (f0 != 2) return; r->step = 5; /* fall through */
        case 5: em_play_sp(run, host, slot, bank, 1, EM_GUESS_FRAMES); if (f0 == 3) r->step = 6; return;
        case 6: r->step = (uint8_t)(r->step + em_play_sp(run, host, slot, bank, 9, EM_GUESS_FRAMES)); return;
        case 7: if (f0 != 4) return; em_set_move(r, PE_RE_CLIP_ROOM, 1, 0), r->step = 8; /* fall through */
        case 8: r->step = (uint8_t)(r->step + em_walk(run, host, slot, 1, EM_GUESS_FRAMES)); return;
        case 9:
            if (f0 != 5) return;
            w[PE_RE_MEMBER_CDIR_Y] = (int16_t)(w[PE_RE_MEMBER_CDIR_Y] + 0x800), r->step = 10;
            em_set_move(r, PE_RE_CLIP_ROOM, 1, 0);
            em_joint(run, host, slot, PE_RE_CLIP_ROOM, 1, EM_GUESS_FRAMES);
            return;
        case 10:
            em_play_sp(run, host, slot, bank, 8, EM_GUESS_FRAMES);
            if (f0 != 6) return;
            em_set_move(r, PE_RE_CLIP_ROOM, 2, 0), r->step = 11;
            /* fall through */
        case 11: {                                         /* move 2 again from frame 0x19 until Sce_free0 is 7 */
            unsigned move = 2;
            if (f0 == 7) r->step = 12, em_set_move(r, PE_RE_CLIP_ROOM, 3, 0), move = 3;
            int16_t spd[3];
            em_spd_get(run, host, slot, PE_RE_CLIP_ROOM, move, spd);
            if (em_joint(run, host, slot, PE_RE_CLIP_ROOM, move, EM_GUESS_FRAMES)) r->move_cnt = 0x19;
            return;
        }
        case 12: r->step = (uint8_t)(r->step + em_walk(run, host, slot, 3, EM_GUESS_FRAMES)); return;
        case 13:
            if (f0 != 8) return;
            w[PE_RE_MEMBER_CDIR_Y] = (int16_t)(w[PE_RE_MEMBER_CDIR_Y] + 0x800);
            em_set_move(r, PE_RE_CLIP_ROOM, 4, 0), r->step = 14;
            /* fall through */
        case 14:
            em_joint(run, host, slot, PE_RE_CLIP_ROOM, r->move, EM_GUESS_FRAMES);
            if (f0 != 8) return;
            r->step = 15, em_set_move(r, PE_RE_CLIP_ROOM, 4, 0);
            return;
        case 15: r->step = 16; return;
        case 16: {
            int16_t spd[3];
            em_spd_get(run, host, slot, PE_RE_CLIP_ROOM, 4, spd);
            if (em_joint(run, host, slot, PE_RE_CLIP_ROOM, 4, EM_GUESS_FRAMES)) em_set_move(r, PE_RE_CLIP_ROOM, 0, 0), r->step = 17;
            em_add_speed_xz(run, slot, spd, 0);
            return;
        }
        case 17: r->step = (uint8_t)(r->step + em_walk(run, host, slot, 0, EM_GUESS_FRAMES)); return;
        default: return;                                   /* held on the last frame: the script moves on */
        }
    case 5:                                                /* Em2a_604c */
        switch (r->step) {
        case 0: r->step = 1; /* fall through */
        case 1: if (f0 != 1) return; r->step = 2; /* fall through */
        case 2: em_play_sp(run, host, slot, bank, 1, EM_GUESS_FRAMES); if (f0 != 2) return; r->step = 3; /* fall through */
        case 3: r->step = (uint8_t)(r->step + em_play_sp(run, host, slot, bank, 2, EM_GUESS_FRAMES)); return;
        case 4: if (f0 != 6) return; r->step = 5; /* fall through */
        case 5:
            em_play_sp(run, host, slot, bank, 1, EM_GUESS_FRAMES);
            if (f0 != 3) return;
            em_set_move(r, PE_RE_CLIP_ROOM, 1, 0), r->step = 6;
            return;
        case 6: r->step = (uint8_t)(r->step + em_walk(run, host, slot, 1, EM_GUESS_FRAMES)); /* fall through: no break */
        case 7:
            if (f0 != 4) return;
            w[PE_RE_MEMBER_CDIR_Y] = (int16_t)(w[PE_RE_MEMBER_CDIR_Y] + 0x800), r->step++;
            em_set_move(r, PE_RE_CLIP_ROOM, 1, 0);
            em_joint(run, host, slot, PE_RE_CLIP_ROOM, 1, EM_GUESS_FRAMES);
            return;
        case 8:
            em_play_sp(run, host, slot, bank, 1, EM_GUESS_FRAMES);
            if (f0 != 5) return;
            r->step = 9, em_set_move(r, PE_RE_CLIP_ROOM, 4, 0);
            /* fall through */
        case 9: {
            int16_t spd[3];
            em_spd_get(run, host, slot, PE_RE_CLIP_ROOM, 4, spd);
            if (em_joint(run, host, slot, PE_RE_CLIP_ROOM, 4, EM_GUESS_FRAMES)) {
                em_set_move(r, PE_RE_CLIP_ROOM, 0, 0x0A);  /* move 0 from frame 10, its travel read from there */
                em_spd_get(run, host, slot, PE_RE_CLIP_ROOM, 0, spd);
                r->step = 10;
                return;
            }
            em_add_speed_xz(run, slot, spd, 0);
            return;
        }
        case 10: w[PE_RE_MEMBER_CDIR_Y] = (int16_t)(w[PE_RE_MEMBER_CDIR_Y] + 0x400), r->step = 11; /* fall through */
        case 11: r->step = (uint8_t)(r->step + em_walk(run, host, slot, 0, EM_GUESS_FRAMES)); return;
        default: return;
        }
    default:                                               /* Em2a_sce_rtn has 8: Type 8 up reads past it */
        r->routine = 0xFF;
        return;
    }
}

/* EM22.C: the window cameo in 2-01 stays scripted. The other marked entrances
 * play their reveal/drop clip and drop into combat after the room script hands off. */
static void licker_standin(PeReScdRun *run, int slot, unsigned room) {
    int16_t *w = run->works[2 + slot];
    PeReSceneMotion *motion = &run->scene[slot];
    if (run->em_dead[slot] || w[PE_RE_MEMBER_SCE_FREE0] != 1) return;
    const uint16_t type = (uint16_t)w[PE_RE_MEMBER_TYPE];
    unsigned proc;
    int floor_y = 0;
    if (room == 0x10b && slot == 0 && type == 0x4011) proc = 13;
    else if (room == 0x204 && slot == 1 && type == 0x4510) proc = 9, floor_y = -5400;
    else if (room == 0x20e && slot == 0 && type == 0x4013) proc = 2;
    else return;
    if (pe_re_scd_running(run, proc)) {
        if (!motion->direct) start_enemy_routine(motion, 0, 1);
        if (w[PE_RE_MEMBER_POS_Y] < floor_y) {
            const int ny = w[PE_RE_MEMBER_POS_Y] + 90;
            w[PE_RE_MEMBER_POS_Y] = (int16_t)(ny > floor_y ? floor_y : ny);
        }
        return;
    }
    if (!motion->direct) *motion = (PeReSceneMotion){0};
    w[PE_RE_MEMBER_POS_Y] = (int16_t)floor_y;
    w[PE_RE_MEMBER_TYPE] &= ~0x4000;
}

PeReZombieMode pe_re_zombie_mode(unsigned type, int routine) {
    if (routine == 8) return PE_RE_ZOMBIE_SCRIPT;
    switch (type & 0x3f) {
    case 0: return PE_RE_ZOMBIE_IDLE;
    case 1: case 3: return PE_RE_ZOMBIE_CRAWL;
    case 2: case 4: return PE_RE_ZOMBIE_PRONE;
    case 5: case 7: return PE_RE_ZOMBIE_CORPSE;
    case 6: return PE_RE_ZOMBIE_PURSUIT;
    case 8: return PE_RE_ZOMBIE_FEEDING;
    default: return PE_RE_ZOMBIE_UNSUPPORTED;  /* includes room-specific RBJ animation (type 0x0a) */
    }
}

/* EM10_S0: scripted walk uses its destination; rush and feeding use Sce_free3. */
static void zombie_scene(PeReScdRun *run, int slot) {
    int16_t *work = run->works[2 + slot];
    PeReSceneMotion *motion = &run->scene[slot];
    const int order = work[PE_RE_MEMBER_ROUTINE1], target = work[PE_RE_MEMBER_SCE_FREE3];
    const PeReZombieMode mode = pe_re_zombie_mode(work[PE_RE_MEMBER_TYPE], work[PE_RE_MEMBER_ROUTINE0]);
    if ((mode != PE_RE_ZOMBIE_SCRIPT && mode != PE_RE_ZOMBIE_FEEDING) || run->em_dead[slot]) {
        *motion = (PeReSceneMotion){0};
        return;
    }
    const int command = mode == PE_RE_ZOMBIE_FEEDING ? 3 : order;
    const int has_target = target >= 0 && target < 18 && target != 2 + slot &&
                           (target == 0 || run->works[target][0]);
    if (command < 0 || command > 3) {
        *motion = (PeReSceneMotion){0};
        return;
    }
    /* Flattened EM10/EM1F EMD move indices: 0=walk, 4=reaching walk, 20=standing bite, 26=kneeling feed. */
    const unsigned clip = command == 0 ? 0 : command == 1 ? (uint8_t)work[PE_RE_MEMBER_SCE_FREE0] :
                          command == 2 ? 4 : has_target && mode == PE_RE_ZOMBIE_SCRIPT ? 20 : 26;
    if (!motion->active || motion->move != clip)
        *motion = (PeReSceneMotion){.active = 1, .move = clip};
    else motion->elapsed++;
    if (command == 0 || (command >= 2 && !has_target) || mode == PE_RE_ZOMBIE_FEEDING) return;
    const double x = command == 1 ? work[PE_RE_MEMBER_DEST_X] : run->works[target][PE_RE_MEMBER_POS_X];
    const double z = command == 1 ? work[PE_RE_MEMBER_DEST_Z] : run->works[target][PE_RE_MEMBER_POS_Z];
    const double dx = x - work[PE_RE_MEMBER_POS_X], dz = z - work[PE_RE_MEMBER_POS_Z];
    const double distance = hypot(dx, dz);
    if (distance > 1) {
        const int dir = (int)lround(atan2(-dz, dx) * (2048.0 / acos(-1.0)));
        work[PE_RE_MEMBER_CDIR_Y] = (int16_t)(dir & 4095);
        const double stop = command == 2 ? 350 : 0;
        if ((command == 1 || command == 2) && distance > stop) {
            const double step = fmin(command == 2 ? 110 : 22, distance - stop);
            work[PE_RE_MEMBER_POS_X] += (int16_t)lround(dx * step / distance);
            work[PE_RE_MEMBER_POS_Z] += (int16_t)lround(dz * step / distance);
        }
    }
    if (command == 2 && motion->elapsed >= 17) work[PE_RE_MEMBER_ROUTINE1] = 3;
}

/* EM10's prone states stand up when the hold flag clears. In the opening
 * street, a timed room procedure clears the flag for the first zombie. */
static int zombie_rise(PeReScdRun *run, int slot) {
    int16_t *work = run->works[2 + slot];
    PeReSceneMotion *motion = &run->scene[slot];
    const unsigned type = work[PE_RE_MEMBER_TYPE] & 0x3f;
    if ((type != 2 && type != 4) || (work[PE_RE_MEMBER_TYPE] & 0x4000) || run->em_dead[slot]) return 0;
    const unsigned clip = type == 2 ? 16 : 17;
    if (!motion->active || motion->move != clip) {
        *motion = (PeReSceneMotion){.active = 1, .move = clip};
    } else if (++motion->elapsed >= 24) {
        work[PE_RE_MEMBER_TYPE] = (work[PE_RE_MEMBER_TYPE] & ~0x3f) | 6;
        *motion = (PeReSceneMotion){0};
    }
    return 1;
}

/* EM_SUB.C Goto00/Goto01: one turn step toward `direction`; a negative step turns to face away. */
static void turn_toward(int *facing, int direction, int step) {
    if (step < 0) {
        step = -step;
        direction = (direction + 2048) & 4095;
    }
    const int error = (step + direction - *facing) & 4095;
    if (error < 2 * step) *facing = direction;
    else *facing = (int16_t)(*facing + (error <= 2048 ? step : -step));
}

static int heading_to(double x, double z, double tx, double tz) {
    return (int)lround(atan2(-(tz - z), tx - x) * (2048.0 / acos(-1.0))) & 4095;
}

/* Spl_sce04/05/07/08/09: phase 0 (Spl_sce_mv01) turns toward the point until within 0x15E of it, which
 * is mode 9's arrival; phase 1 (Spl_sce_mv02) steers and steps the table speed along the facing
 * (Add_speedXZ) until within 100 of the point. Neither snaps to it. */
static int retail_step(PeReActorDestination *d, double *x, double *z, int *facing) {
    const int direction = heading_to(*x, *z, d->x, d->z);
    if (!d->phase) {
        turn_toward(facing, direction, d->turn);
        if (((direction - *facing + 0x15E) & 4095) > 2 * 0x15E) return 0;
        if (d->mode == 9) return 1;
        d->phase = 1;
        return 0;
    }
    turn_toward(facing, direction, d->speed < 0 ? -d->turn : d->turn);
    const double yaw = *facing * (acos(-1.0) / 2048.0);
    *x += d->speed * cos(yaw);
    *z -= d->speed * sin(yaw);
    return hypot(d->x - *x, d->z - *z) < 100;
}

/* The partner following the player: RE-Play's own code for what SPL_AUTO.C's Aida_move and Sherry_move
 * do with no enemy near. Numbers from SPL_AUTO.C and SPL.C. */
static const int16_t k_spl_side[2][3] = {{1000, 1300, -1300}, {700, 1100, -1100}};   /* Spl_r_pos row 0, 1 */
enum { SPL_IDLE = 0, SPL_WALK = 1, SPL_RUN = 2, SPL_TO_PLAYER = 4, SPL_AS_PLAYER = 11, SPL_BACK = 12,
       SPL_TO_GOAL = 13 };

int pe_re_scd_partner_life(const PeReFlags *f) {
    return (uint16_t)f->work[PE_RE_WORK_SPL_STATE] & 0x8000 ? f->work[PE_RE_WORK_SPL_LIFE] : PE_RE_SPL_MAX_LIFE;
}

int pe_re_scd_partner_poisoned(const PeReFlags *f) {
    return ((uint16_t)f->work[PE_RE_WORK_SPL_STATE] & 0x8001) == 0x8001;
}

static void partner_life_set(PeReFlags *f, int life, int poisoned) {
    f->work[PE_RE_WORK_SPL_LIFE] = (int16_t)life;
    f->work[PE_RE_WORK_SPL_STATE] = (int16_t)(0x8000 | (poisoned ? 1 : 0));
}

/* EM_SUB.C Goto00_ck with a positive step: 0 once `dir` is within twice the step of the facing */
static int off_course(int facing, int dir, int step) {
    return ((step + dir - facing) & 4095) >= 2 * step;
}

static void partner_go(PeReScdRun *run, unsigned routine) {
    run->partner_routine = (uint8_t)routine;
    run->partner_step = 0;
}

static void partner_clip(PeReScdRun *run, unsigned bank, unsigned move) {
    PeReSceneMotion *m = &run->pl_motion[1];
    if (!m->active || !m->routine || m->bank != bank || m->move != move) *m = routine_clip(bank, move);
}

/* The room's walking areas: RE-Play's own code for how RE2 routes a walker between them (ROOT_CK.C
 * Guide_check, Root_ck, kara_rootck2; read for behaviour). RDT section 12 (the header's pBlock) is a u16
 * count and a spare word, then per area its box x0, z0, x1, z1, a spare word and the mask of the areas
 * it opens onto. Masks are 16 bits, so only areas 0-15 can be routed through. */
#define PE_RE_ROUTE_AREAS 32
typedef struct { int16_t x0, z0, x1, z1; uint16_t next; } RouteArea;
typedef struct { unsigned n; RouteArea a[PE_RE_ROUTE_AREAS]; } RouteRoom;
typedef struct { int16_t x, z, x0, z0, x1, z1; uint8_t along_z; } RouteEdge;

static int route_room(const PeImpRoomLogic *l, RouteRoom *out) {
    uint32_t size = 0, off, len;
    const uint8_t *rdt = l ? pe_imp_logic_section(l, PE_IMP_LOGIC_RDT0, NULL, &size) : NULL;
    if (!rdt || pe_imp_rdt_section(rdt, size, 12, &off, &len) || len < 4) return 0;
    const unsigned n = le16(rdt + off);
    if (!n || n > PE_RE_ROUTE_AREAS || 4u + 12u * n > len) return 0;
    out->n = n;
    for (unsigned i = 0; i < n; i++) {
        const uint8_t *e = rdt + off + 4 + 12 * i;
        out->a[i] = (RouteArea){s16(e), s16(e + 2), s16(e + 4), s16(e + 6), (uint16_t)le16(e + 10)};
    }
    return 1;
}

/* The area a point stands in, the last listed winning; 0xFF in none. The tests wrap as 16-bit unsigned. */
static unsigned route_area(const RouteRoom *r, int x, int z) {
    for (unsigned i = r->n; i--;) {
        const RouteArea *a = &r->a[i];
        if ((uint16_t)(x - a->x0) < (uint16_t)(a->x1 - a->x0) && (uint16_t)(z - a->z0) < (uint16_t)(a->z1 - a->z0))
            return i;
    }
    return 0xFF;
}

/* The doorway from area `a` into `b`: where their sides meet, its middle the point to walk through. Boxes
 * touching along z (one's z0 on the other's z1) share a stretch of x; any others a stretch of z. */
static RouteEdge route_edge(const RouteArea *a, const RouteArea *b) {
    RouteEdge e;
    if (a->z0 == b->z1 || a->z1 == b->z0) {
        e.z0 = e.z1 = e.z = a->z1 == b->z0 ? a->z1 : a->z0;
        e.x0 = a->x0 > b->x0 ? a->x0 : b->x0;
        e.x1 = a->x1 < b->x1 ? a->x1 : b->x1;
        e.x = (int16_t)((e.x0 + e.x1) >> 1);
        e.along_z = 0;
    } else {
        e.x0 = e.x1 = e.x = a->x1 == b->x0 ? b->x0 : a->x0;
        e.z0 = a->z0 > b->z0 ? a->z0 : b->z0;
        e.z1 = a->z1 < b->z1 ? a->z1 : b->z1;
        e.z = (int16_t)((e.z0 + e.z1) >> 1);
        e.along_z = 1;
    }
    return e;
}

static long route_root(long v) { return v > 0 ? (long)sqrt((double)v) : 0; }

typedef struct {
    const RouteRoom *r;
    unsigned goal;
    int gx, gz;
    long best;
    unsigned path[16];         /* the areas walked so far, the start first */
    RouteEdge door[16];        /* door[d]: the doorway out of path[d] */
    RouteEdge first;           /* the best route's first doorway, and the point after it */
    int next_x, next_z;
} RouteSearch;

/* Every route that visits no area twice. A route's length is the walk to each doorway's middle in steps
 * along x and z (kept to 16 bits, as the game keeps it), then the last two legs straight, each counted at
 * an eighth (both as RE2 counts them). Ties keep the first found: the goal's own doorway before the other
 * areas, those lowest first. As in RE2, finding a better route leaves the next doorways at this depth
 * measured from the route's second area, until a deeper search comes back. */
static void route_walk(RouteSearch *s, unsigned depth, unsigned at, int wx, int wz, uint16_t walked, uint16_t seen) {
    const RouteRoom *r = s->r;
    uint16_t open = r->a[at].next & (uint16_t)~seen;
    unsigned from = at;
    if (s->goal < 16 && open & 1u << s->goal) {
        open &= (uint16_t)~(1u << s->goal);
        const RouteEdge e = route_edge(&r->a[at], &r->a[s->goal]);
        const long ax = (wx - e.x) >> 3, az = (wz - e.z) >> 3, bx = (s->gx - e.x) >> 3, bz = (s->gz - e.z) >> 3;
        const long length = walked + route_root(ax * ax + az * az) + route_root(bx * bx + bz * bz);
        s->path[depth + 1] = s->goal;
        if (length < s->best) {
            s->best = length;
            s->first = depth ? s->door[0] : e;
            if (depth >= 2) s->next_x = s->door[1].x, s->next_z = s->door[1].z;
            else if (depth == 1) s->next_x = e.x, s->next_z = e.z;
            else s->next_x = s->gx, s->next_z = s->gz;
            from = s->path[1];
        }
    }
    for (unsigned b = 0; b < 16 && depth + 1 < 16; b++) {
        if (!(open & 1u << b) || b >= r->n) continue;
        const RouteEdge e = route_edge(&r->a[from], &r->a[b]);
        s->door[depth] = e;
        s->path[depth + 1] = b;
        route_walk(s, depth + 1, b, e.x, e.z, (uint16_t)(walked + abs(wx - e.x) + abs(wz - e.z)),
                   (uint16_t)(seen | 1u << b));
        from = at;
    }
}

/* Where a walker at (x, z) heads for (gx, gz) in another area: the best route's first doorway, eased 800
 * back to her side of it when she meets it almost side-on, or straight on to the point after it when the
 * line there passes inside the doorway less 800 at each end. 0 when no route reaches it. */
static int route_find(const RouteRoom *r, unsigned at, unsigned goal, int x, int z, int gx, int gz, int *ox, int *oz) {
    RouteSearch s = {r, goal, gx, gz, 0x7FFFFFFF};
    s.path[0] = at;
    if (at >= 16 || goal >= 16) return 0;
    route_walk(&s, 0, at, x, z, 0, (uint16_t)(1u << at));
    if (s.best == 0x7FFFFFFF) return 0;
    int dx = s.first.x, dz = s.first.z, rx = 0, rz = 0;
    const long across = s.first.along_z ? dx - x : dz - z, along = s.first.along_z ? dz - z : dx - x;
    const long slope = across ? labs(along * 4096 / across) : 0x7FFFFFFF;
    if (slope > 10000) {
        if (s.first.along_z) dx += across < 0 ? 800 : -800;
        else dz += across < 0 ? 800 : -800;
    }
    if (s.first.along_z) rz = 800; else rx = 800;
    const long tx = s.next_x - x, tz = s.next_z - z;
    const long ax = s.first.x0 - x + rx, az = s.first.z0 - z + rz, bx = s.first.x1 - x - rx, bz = s.first.z1 - z - rz;
    const long long ca = (long long)az * tx - (long long)ax * tz, cb = (long long)bz * tx - (long long)bx * tz;
    if ((ca < 0) != (cb < 0)) dx = s.next_x, dz = s.next_z;
    *ox = dx, *oz = dz;
    return 1;
}

/* Root_ck for the partner: in the goal's own area she heads for it; in another, the route is looked at
 * again every seventh frame and she keeps to the last one between; outside every area she keeps her last
 * point too. 1 with the point to head for. */
static int partner_route(PeReScdRun *run, const RouteRoom *r, int x, int z, int gx, int gz, int *ox, int *oz) {
    if (!(run->partner_route_cnt & 0x7F)) run->partner_route_cnt |= 7;
    run->partner_route_cnt--;
    const unsigned at = route_area(r, x, z), goal = route_area(r, gx, gz);
    if (at != 0xFF && goal != 0xFF) {
        if (at == goal) {
            run->partner_way[0] = (int16_t)gx, run->partner_way[1] = (int16_t)gz, run->partner_way_set = 1;
        } else if (!run->partner_route_cnt) {
            int wx, wz;
            if (route_find(r, at, goal, x, z, gx, gz, &wx, &wz))
                run->partner_way[0] = (int16_t)wx, run->partner_way[1] = (int16_t)wz, run->partner_way_set = 1;
        }
    }
    if (!run->partner_way_set) return 0;
    *ox = run->partner_way[0], *oz = run->partner_way[1];
    return 1;
}

int pe_re_scd_partner_follow(const PeImpRoomLogic *logic, PeReScdRun *run, const PeReFlags *flags, int water,
                             double *dx, double *dz) {
    *dx = *dz = 0;
    int16_t *w = run->works[1];
    const int16_t *pl = run->works[0];
    const PeReSceneMotion *clip = &run->pl_motion[1];
    /* Spl: Stop_flg 0x40000000 freezes slot 1; Spl_Root_ck_sys only aims at the player with STAT_SUB_PLAYER */
    if (!w[0] || w[PE_RE_MEMBER_ROUTINE0] != 1 || !pe_re_flag(flags, PE_RE_FG_STATUS, 3) ||
        pe_re_flag(flags, PE_RE_FG_STOP, 1) || run->actor_stopped[1] || run->partner_dest.owned ||
        (clip->active && !clip->routine)) return 0;
    const unsigned id = (uint16_t)w[PE_RE_MEMBER_ID];
    const int row = id >= 0x40 ? (int)id - 0x40 : (int)id + 0x10;
    if (row < 0 || row >= 32 || !k_walk[row][0]) return 0;
    const int sherry = id == 0x45 || id == 0x4F;
    const double x = w[PE_RE_MEMBER_POS_X], z = w[PE_RE_MEMBER_POS_Z];
    const double px = pl[PE_RE_MEMBER_POS_X], pz = pl[PE_RE_MEMBER_POS_Z];
    const int pdir = pl[PE_RE_MEMBER_CDIR_Y] & 4095;
    /* Spl_soba_pos_set: the first point, or the second when it's nearer (RotMatrix about y on (ll, 0, 0)) */
    double gx = 0, gz = 0, best = -1;
    for (int k = 1; k <= 2; k++) {
        const double a = (pdir + k_spl_side[sherry][k]) * (acos(-1.0) / 2048.0), ll = k_spl_side[sherry][0];
        const double cx = px + ll * cos(a), cz = pz - ll * sin(a), d = hypot(x - cx, z - cz);
        if (best < 0 || d < best) best = d, gx = cx, gz = cz;
    }
    /* Spl_Root_ck_sys: a goal outside every walking area becomes the player's own spot; then the route */
    RouteRoom room;
    int wx = (int)lround(gx), wz = (int)lround(gz);
    if (route_room(logic, &room)) {
        if (route_area(&room, (int)lround(gx), (int)lround(gz)) == 0xFF) gx = px, gz = pz, best = hypot(x - px, z - pz);
        if (!partner_route(run, &room, (int)x, (int)z, (int)lround(gx), (int)lround(gz), &wx, &wz))
            wx = (int)lround(gx), wz = (int)lround(gz);
    } else {
        wx = (int)lround(gx), wz = (int)lround(gz);
    }
    const double dist = best, to_player = hypot(x - px, z - pz);
    int facing = w[PE_RE_MEMBER_CDIR_Y] & 4095;
    const int goal_dir = heading_to(x, z, gx, gz), player_dir = heading_to(x, z, px, pz);
    const int way_dir = heading_to(x, z, wx, wz);      /* Dest_x, Dest_z: walking and running steer here */
    const int behind = off_course(facing, goal_dir, 0x400);
    const unsigned u = run->partner_life_u < 3 ? run->partner_life_u : 0;
    double speed = 0;
    switch (run->partner_routine) {
    case SPL_IDLE:
        if (!run->partner_step) {                          /* Aida_mv00_br / Sherry_mv00_br: D_life_u */
            const int rate = pe_re_scd_partner_life(flags) * 4096 / PE_RE_SPL_MAX_LIFE;
            run->partner_life_u = pe_re_scd_partner_poisoned(flags) || rate < 2000 ? 1 : 0;
            if (rate < 800) run->partner_life_u = 2;
            run->partner_step = 1;
        }
        if (sherry ? dist > 1500 && dist < 8000 : dist > 3000) {
            partner_go(run, behind ? SPL_BACK : SPL_WALK);
            break;
        }
        partner_clip(run, PE_RE_CLIP_SUB0, (unsigned[]){2, 5, 8}[run->partner_life_u]);   /* Pl_taiki_mot */
        break;
    case SPL_WALK:                                         /* Aida_mv01_br, Sherry_mv01_br, then Aida_mv01 */
        if (sherry && dist > 8000) { partner_go(run, SPL_IDLE); break; }
        if (dist < (sherry ? 150 : 300)) { partner_go(run, SPL_AS_PLAYER); break; }
        if (dist > (sherry ? 2000 : 5000)) { partner_go(run, SPL_RUN); break; }
        if (!run->partner_step) run->partner_step = 1, run->partner_timer[1] = 60;
        if (to_player < 1500) {
            if (!--run->partner_timer[1]) { partner_go(run, SPL_TO_PLAYER); break; }
        } else {
            run->partner_timer[1] = 60;
        }
        turn_toward(&facing, way_dir, 0x28);
        partner_clip(run, PE_RE_CLIP_SUB0, (unsigned[]){0, 3, 6}[u]);
        speed = k_walk[row][0];
        break;
    case SPL_RUN:                                          /* Aida_mv02_br, Sherry_mv02_br, then Aida_mv02 */
        if (sherry && dist > 8000) { partner_go(run, SPL_IDLE); break; }
        if (dist < (sherry ? 1000 : 3000)) { partner_go(run, SPL_WALK); break; }
        turn_toward(&facing, way_dir, 0x38);
        partner_clip(run, PE_RE_CLIP_SUB0, (unsigned[]){1, 4, 7}[u]);
        speed = k_run[row][0];
        break;
    case SPL_TO_PLAYER:                                    /* Aida_mv04_br: face the player, then idle */
        if (!off_course(facing, player_dir, 0x50)) { partner_go(run, SPL_IDLE); break; }
        turn_toward(&facing, player_dir, 0x50);
        partner_clip(run, PE_RE_CLIP_SUB0, (unsigned[]){0, 3, 6}[u]);
        break;
    case SPL_AS_PLAYER:                                    /* Aida_mv0a, Sherry_mv06: face the way the player does */
        if (!off_course(facing, pdir, 0x50)) { partner_go(run, SPL_IDLE); break; }
        turn_toward(&facing, pdir, 0xA0);
        partner_clip(run, PE_RE_CLIP_SUB0, (unsigned[]){0, 3, 6}[u]);
        break;
    case SPL_BACK:                                         /* Aida_mv0b, Sherry_mv0b_br, then Aida_mv03 */
        if (!run->partner_step) run->partner_step = 1, run->partner_timer[0] = sherry ? 50 : 60;
        if (run->partner_timer[0]) run->partner_timer[0]--;
        if (dist < (sherry ? 100 : 200)) { partner_go(run, SPL_AS_PLAYER); break; }
        if ((run->partner_timer[0] < 30 && dist > 1000) || !run->partner_timer[0]) {
            partner_go(run, SPL_TO_GOAL);
            break;
        }
        turn_toward(&facing, way_dir, -0x30);              /* its back to the route's point */
        partner_clip(run, PE_RE_CLIP_OWN, (unsigned[]){0, 9, 9}[u]);   /* Pl_backwalk_mot */
        speed = -(double)k_back[row][0];
        break;
    case SPL_TO_GOAL:                                      /* Aida_mv0c_br: face the goal, then walk */
        if (!off_course(facing, goal_dir, 0x50)) { partner_go(run, SPL_WALK); break; }
        turn_toward(&facing, goal_dir, 0xA0);
        partner_clip(run, PE_RE_CLIP_SUB0, (unsigned[]){0, 3, 6}[u]);
        break;
    default:
        partner_go(run, SPL_IDLE);
    }
    /* Aida_mv01 / 02: wading takes a third off (Water above Ground - 500; y grows downward) */
    if (speed && water < w[PE_RE2_MEMBER_GROUND] - 500) speed -= (double)((int)speed / 3);
    w[PE_RE_MEMBER_CDIR_Y] = (int16_t)facing;
    const double yaw = facing * (acos(-1.0) / 2048.0);
    *dx = speed * cos(yaw), *dz = -speed * sin(yaw);
    return 1;
}

/* RE2 mode 0x15 uses Goto01. The operands are a heading and a turn step.
 * Translation from the native turning clip still needs a root-motion sampler. */
int pe_re_actor_destination_step(PeReActorDestination *dest, double *x, double *z, int *facing) {
    if (dest->retail && dest->mode != PE_RE_DEST_TURN) return retail_step(dest, x, z, facing);
    if (dest->mode == PE_RE_DEST_TURN) {
        int direction = dest->x;
        int step = dest->z;
        if (((direction - *facing + 128) & 4095) < 256) return 1;
        if (step < 0) {
            step = -step;
            direction = (direction + 2048) & 4095;
        }
        const int error = (step + direction - *facing) & 4095;
        if (error < 2 * step) *facing = direction;
        else *facing = (int16_t)(*facing + (error <= 2048 ? step : -step));
        return 0;
    }
    const double dx = dest->x - *x, dz = dest->z - *z;
    const double distance = hypot(dx, dz);
    const double speed = dest->mode == 5 ? 135 : dest->mode == 8 ? 38 : 80;
    if (distance > 0) {
        const int direction = (int)lround(atan2(-dz, dx) * (2048.0 / acos(-1.0)));
        *facing = (direction + (dest->mode == 7 || dest->mode == 8 ? 2048 : 0)) & 4095;
    }
    if (distance <= speed) {
        *x = dest->x;
        *z = dest->z;
        return 1;
    }
    *x += dx * speed / distance;
    *z += dz * speed / distance;
    return 0;
}

/* The enemies' and the partner's (work 1, slot PE_RE_ENEMIES_MAX here) scripted walks. */
static void step_enemy_destinations(PeReScdRun *run) {
    for (unsigned slot = 0; slot <= PE_RE_ENEMIES_MAX; slot++) {
        const int partner = slot == PE_RE_ENEMIES_MAX, wn = partner ? 1 : 2 + (int)slot;
        PeReActorDestination *dest = partner ? &run->partner_dest : &run->enemy_dest[slot];
        PeReSceneMotion *clip = partner ? &run->pl_motion[1] : &run->scene[slot];
        int16_t *work = run->works[wn];
        if (!dest->moving || !work[0] || (!partner && run->em_dead[slot]) || run->actor_stopped[wn]) continue;
        double x = work[PE_RE_MEMBER_POS_X], z = work[PE_RE_MEMBER_POS_Z];
        int facing = work[PE_RE_MEMBER_CDIR_Y];
        const int phase = dest->phase;
        if (pe_re_actor_destination_step(dest, &x, &z, &facing)) {
            run->arrived[wn] = dest->arrival;
            dest->moving = 0;
            /* Routine_1 6: the actor's idle loop (Spl_sce06, move 2) until the script moves it again */
            if (dest->retail && clip->routine) *clip = routine_clip(PE_RE_CLIP_SUB0, 2);
        } else if (dest->retail && dest->mode == 5 && dest->phase != phase) {
            *clip = routine_clip(PE_RE_CLIP_SUB0, 1);  /* Spl_sce05 runs once facing the point */
        }
        work[PE_RE_MEMBER_POS_X] = (int16_t)lround(x);
        work[PE_RE_MEMBER_POS_Z] = (int16_t)lround(z);
        work[PE_RE_MEMBER_CDIR_Y] = (int16_t)facing;
    }
}

static void enemy_standins(PeReScdRun *run, PeReFlags *flags, const PeReScdHost *host) {
    const int alligator = flags->work[PE_RE_WORK_STAGE] == 3 && flags->work[PE_RE_WORK_ROOM] == 0x0a;
    const int sewer = flags->work[PE_RE_WORK_STAGE] == 4 && flags->work[PE_RE_WORK_ROOM] == 9;
    const unsigned room = (unsigned)(flags->work[PE_RE_WORK_STAGE] + 1) * 256 + flags->work[PE_RE_WORK_ROOM];
    for (int n = 0; n < 16; n++) {
        int16_t *w = run->works[2 + n];
        int16_t *f = &w[PE_RE_MEMBER_SCE_FREE0];
        int order = 0, frames = 0;
        PeReSceneMotion *motion = &run->scene[n];
        if (run->actor_stopped[2 + n]) continue;
        clip_step(motion);
        /* an enemy routine's clip (start_enemy_routine) plays on: one frame a tick, wrapping as it loops */
        if (motion->active && motion->routine && !motion->direct && motion->elapsed < UINT16_MAX) motion->elapsed++;
        /* a person (0x40 up, e.g. Marvin 0x4A in 2-02) given a scripted move with Type bit 0x200 set: the bit
         * clears once the move has played (about two seconds), which the scene waits for */
        if (w[0] && w[PE_RE_MEMBER_ID] >= 0x40 && (w[PE_RE_MEMBER_TYPE] & 0x200) && motion->direct && motion->active &&
            !motion->routine &&
            motion->ticks >= 60) {
            w[PE_RE_MEMBER_TYPE] &= ~0x200;
            *motion = (PeReSceneMotion){0};
        }
        if (w[0] && w[PE_RE_MEMBER_ID] >= 0x10 && w[PE_RE_MEMBER_ID] < 0x20) {
            if (!motion->direct && !run->enemy_dest[n].owned &&
                (w[PE_RE_MEMBER_ROUTINE0] == 8 || !zombie_rise(run, n))) zombie_scene(run, n);
            continue;
        }
        /* EM2E waits for Sce_free0 before releasing this scripted Ivy. */
        if (w[0] && !run->em_dead[n] && pe_re2_ivy((unsigned)w[PE_RE_MEMBER_ID]) &&
            w[PE_RE_MEMBER_TYPE] == 0x6002 && *f)
            w[PE_RE_MEMBER_TYPE] &= 0x0fff;
        if (w[0] && w[PE_RE_MEMBER_ID] == 0x21 && !run->em_dead[n] && !motion->direct &&
            !(w[PE_RE_MEMBER_TYPE] & 0x4000)) {
            /* EM21.C: crow takeoff and swooping flight toward Aya once alerted. */
            const int16_t *pl = run->works[0];
            const double dx = pl[PE_RE_MEMBER_POS_X] - w[PE_RE_MEMBER_POS_X];
            const double dz = pl[PE_RE_MEMBER_POS_Z] - w[PE_RE_MEMBER_POS_Z];
            const double dist = hypot(dx, dz);
            if (dist < 7500.0) run->em_alerted[n] = 1;
            if (run->em_alerted[n]) {
                start_enemy_routine(motion, 0, 1);
                int dir = w[PE_RE_MEMBER_CDIR_Y];
                const int target_dir = dist > 10.0 ? heading_to(w[PE_RE_MEMBER_POS_X], w[PE_RE_MEMBER_POS_Z],
                                                                pl[PE_RE_MEMBER_POS_X], pl[PE_RE_MEMBER_POS_Z]) : dir;
                if (dist > 10.0) turn_toward(&dir, target_dir, 0x90);
                w[PE_RE_MEMBER_CDIR_Y] = (int16_t)dir;
                if (dist > 600.0 && (((target_dir - dir + 1024) & 4095) < 2048)) {
                    const double yaw = dir * (acos(-1.0) / 2048.0);
                    w[PE_RE_MEMBER_POS_X] += (int16_t)lround(55.0 * cos(yaw));
                    w[PE_RE_MEMBER_POS_Z] -= (int16_t)lround(55.0 * sin(yaw));
                }
                const int target_y = pl[PE_RE_MEMBER_POS_Y] - (dist < 1800.0 ? 700 : 1400);
                const int dy = target_y - w[PE_RE_MEMBER_POS_Y];
                w[PE_RE_MEMBER_POS_Y] += (int16_t)(dy > 45 ? 45 : dy < -45 ? -45 : dy);
            } else {
                start_enemy_routine(motion, 1, 1);
            }
            continue;
        }
        if (w[0] && w[PE_RE_MEMBER_ID] == 0x25 && !run->em_dead[n] && !motion->direct &&
            (w[PE_RE_MEMBER_TYPE] & 0xf) != 0 && !(w[PE_RE_MEMBER_TYPE] & 0x4000)) {
            /* EM25.C: wall/ceiling-mounted spider drops to the floor when Aya approaches (3-02, 6-13). */
            const int16_t *pl = run->works[0];
            const double dist = hypot(pl[PE_RE_MEMBER_POS_X] - w[PE_RE_MEMBER_POS_X],
                                      pl[PE_RE_MEMBER_POS_Z] - w[PE_RE_MEMBER_POS_Z]);
            const int floor_y = pl[PE_RE_MEMBER_POS_Y];
            if (dist < 4500.0 || run->em_alerted[n]) {
                run->em_alerted[n] = 1;
                if (w[PE_RE_MEMBER_POS_Y] < floor_y) {
                    start_enemy_routine(motion, 2, 1);
                    const int ny = w[PE_RE_MEMBER_POS_Y] + 90;
                    w[PE_RE_MEMBER_POS_Y] = (int16_t)(ny > floor_y ? floor_y : ny);
                } else {
                    w[PE_RE_MEMBER_POS_Y] = (int16_t)floor_y;
                    w[PE_RE_MEMBER_TYPE] &= ~0xf;
                    *motion = (PeReSceneMotion){0};
                }
            }
            continue;
        }
        if (w[0] && w[PE_RE_MEMBER_ID] == 0x22) {
            licker_standin(run, n, room);
            continue;
        }
        if (w[0] && w[PE_RE_MEMBER_ID] == 0x2a) {
            mr_x_standin(run, host, n);
            continue;
        }
        if (w[0] && w[PE_RE_MEMBER_ID] == 0x2b && !run->em_dead[n] && !motion->direct) {
            /* EM2B.C: 7-02 Super Tyrant entrance clip while proc 7 prepares the launcher fight. */
            if (*f == 3 && pe_re_scd_running(run, 7)) start_enemy_routine(motion, 1, 1);
            else if (motion->routine) *motion = (PeReSceneMotion){0};
            continue;
        }
        if (w[0] && pe_re_scene_kind((unsigned)w[PE_RE_MEMBER_ID])) {
            if (!motion->direct) scene_tick(motion, w);
            continue;
        }
        if (w[0] && w[PE_RE_MEMBER_ID] == 0x23 && alligator) {
            /* EM23.C Em23_ent, its first routine: on Sce_free0 it locks the camera in the letterbox and plays
             * its own move 6, cutting to camera 0 at frame 0x46 and, as the move ends, to camera 1 (4-0A's
             * proc 3 holds the player until then; no script cuts there) with the body moved to z -0x52DC.
             * Then move 3; at its end the view is let go, it turns a quarter and fights. Both moves carry
             * it by their travel (Mot_play_sp), where the host gives it. */
            PeReEnemyRoutine *r = &run->em_routine[n];
            if (!run->em_dead[n] && r->routine != 0xFF) {
                r->routine = 1;
                if (r->step == 0) {
                    if (!*f) continue;
                    r->step = 1, r->move = 0xFF;
                }
                if (r->step == 1) {
                    pe_re_flag_set(flags, PE_RE_FG_STATUS, PE_RE_STAT_CINESCO, 1);
                    run->camera_lock = 1;                  /* STAT_CAM_LOCK */
                    if (r->move == 6 && r->move_cnt == 0x46) em_cut(run, 0);
                    if (em_play_sp(run, host, n, PE_RE_CLIP_OWN, 6, EM_GUESS_LONG)) {
                        em_cut(run, 1);
                        w[PE_RE_MEMBER_POS_Z] = -0x52DC;
                        r->step = 2;
                    }
                } else if (em_play_sp(run, host, n, PE_RE_CLIP_OWN, 3, EM_GUESS_FRAMES)) {
                    pe_re_flag_set(flags, PE_RE_FG_STATUS, PE_RE_STAT_CINESCO, 0);
                    run->camera_lock = 0;
                    w[PE_RE_MEMBER_CDIR_Y] = (int16_t)(w[PE_RE_MEMBER_CDIR_Y] + 0x400);
                    em_routine_end(run, n);
                }
                continue;
            }
            /* EM23.C: after the damage defeat, return to the unlocked exit view. */
            if (*f && run->em_dead[n] == 1) {
                if (!motion->direct) *motion = (PeReSceneMotion){0};
                run->camera = 8;
                run->camera_lock = 0;
                run->em_dead[n] = 2;
            }
            continue;
        }
        if (w[0] && w[PE_RE_MEMBER_ID] == 0x31) {
            if (*f & 0x10) order = 0x10, frames = 60;              /* out of the pod: about a second */
            else if ((*f & 1) && !(*f & 2)) order = 1, frames = 90; /* out of the shell: a second and a half */
        } else if (w[0] && w[PE_RE_MEMBER_ID] == 0x33 && sewer) {
            /* EM33.C: the 5-09 alternate entrance signals Sce_free1 after unfolding. */
            if (*f == 3 && !(w[PE_RE_MEMBER_SCE_FREE1] & 1)) order = 3, frames = 90;
        } else if (w[0] && w[PE_RE_MEMBER_ID] == 0x36) {
            if (run->em_dead[n] == 1) {
                if (!motion->direct) *motion = (PeReSceneMotion){0};
                *f |= 2, run->em_dead[n] = 2;   /* beaten: it died */
            } else if ((*f & 1) && !run->em_dead[n] && !motion->direct) {
                start_enemy_routine(motion, 1, 1);
            }
            continue;
        } else if (w[0] && w[PE_RE_MEMBER_ID] == 0x34) {
            if (run->em_dead[n] == 1) {
                if (!motion->direct) *motion = (PeReSceneMotion){0};
                *f |= 4, run->em_dead[n] = 2; continue;   /* beaten: it died */
            }
            if ((*f & 1) && !(*f & 2)) order = 1, frames = 120;    /* out: about two seconds */
        }
        if (!order) {
            run->em_busy[n] = 0;
            if (motion->routine && !motion->direct) *motion = (PeReSceneMotion){0};
            continue;
        }
        if (!motion->direct) start_enemy_routine(motion, (w[PE_RE_MEMBER_ID] == 0x31 && order == 1) ? 1u : 0u, 0);
        if (!run->em_busy[n]) run->em_busy[n] = (uint8_t)frames;    /* the order's just come in */
        else if (!--run->em_busy[n]) {
            if (!motion->direct) *motion = (PeReSceneMotion){0};
            if (order == 0x10) *f &= ~0x10;
            else if (order == 3) w[PE_RE_MEMBER_SCE_FREE1] |= 1;
            else {
                *f |= 2;
                run->em_ready[n] = 1;
            }
        }
    }
}

static void step_fades(PeReScdRun *run) {
    for (int i = 0; i < PE_RE_FADES; i++) {                /* MAIN.C System_trans: the tile, then the step */
        PeReFade *f = &run->fade[i];
        f->shown = f->on && f->kido >= 0;
        if (!f->shown) continue;
        const uint8_t level = (uint8_t)(f->kido >> 7);
        f->rgb[0] = f->mask & 4 ? level : 0;
        f->rgb[1] = f->mask & 2 ? level : 0;
        f->rgb[2] = f->mask & 1 ? level : 0;
        f->kido = (int16_t)(f->kido + f->add);             /* past the top it wraps below 0: off */
    }
}

void pe_re_scd_message_closed(PeReFlags *flags, PeReScdRun *run) {
    if (!run->stop_held) return;
    memcpy(flags->bits[PE_RE_FG_STOP], run->stop_keep, 4);
    run->stop_held = 0;
}

int pe_re_scd_effect_start(const PeImpRoomLogic *l, PeReFlags *flags, const PeReScdHost *host, PeReScdRun *run,
                           uint32_t bit, uint32_t dir, const int16_t pos[3]) {
    Vm vm;
    if (!run->ran || !setup(&vm, l, flags, host, run, 0)) return -1;
    const PeReEspHost h = esp_host(&vm);
    const unsigned slot = pe_re_esp_call(&run->esp, &h, PE_RE_ESP_CALL, bit, dir, pe_re_esp_mat(0, 0), pos, NULL);
    return slot == 0xFF ? -1 : (int)slot;
}

void pe_re_scd_effects_step(const PeImpRoomLogic *l, PeReFlags *flags, const PeReScdHost *host, PeReScdRun *run) {
    Vm vm;
    if (!run->ran || !setup(&vm, l, flags, host, run, 0)) return;
    esp_move(&vm);
}

void pe_re_scd_tick(const PeImpRoomLogic *l, PeReFlags *flags, const PeReScdHost *host, PeReScdRun *run) {
    Vm vm;
    if (!run->ran || !setup(&vm, l, flags, host, run, BUDGET_TICK)) return;
    run->ticks++;
    s_g_random = run->esp.random;                          /* what last frame's effects left in G.Random */
    run->movie_request = 0;                              /* a headless caller advances without presentation */
    run->shake_dx = run->shake_dy = 0;                   /* a shake lasts the frame it's asked for */
    if (run->looks.nlines) {                               /* so do line moves */
        memset(run->looks.line_set, 0, sizeof run->looks.line_set);
        run->looks.nlines = 0;
    }
    run->looks.line_on = 0;
    /* STAT_BG_JUST_DRAWN: the game sets it as a new background is drawn and clears it a frame later;
     * here it's kept through one whole tick, so a task scheduled before the setter sees it too */
    if (run->camera != run->bg_camera) run->bg_drawn = 2, run->bg_camera = run->camera;
    if (run->bg_drawn) pe_re_flag_set(flags, PE_RE_FG_STATUS, PE_RE_STAT_BG_JUST_DRAWN, --run->bg_drawn > 0);
    /* STOP_ENEMY_MOVE (bit 29): every enemy's move returns at once, its scripted walk too */
    const int enemies_stopped = pe_re_flag(flags, PE_RE_FG_STOP, 31 - 29);
    if (!enemies_stopped) step_enemy_destinations(run);
    for (int a = 0; a < PE_RE_LOOK_ACTORS; a++) pe_re_scd_neck_step(run, a);   /* the works' moves turn their heads */
    for (int w = 0; w < PE_RE_WORKS; w++)                  /* repeat arrival flags until that actor gets a new order */
        if (run->arrived[w]) pe_re_flag_set(flags, 5, run->arrived[w] - 1, 1);   /* set again after each frame's clear */
    if (!enemies_stopped) enemy_standins(run, flags, host);
    for (int w = 0; w < 2; w++)                            /* the player's and partner's scripted clips */
        if (!run->actor_stopped[w]) clip_step(&run->pl_motion[w]);
    /* SCE0.C Sce_scheduler runs nothing while STOP_ROOM_TRANS (bit 25) is on. Here only while a message
     * holds it, so a stop the engine would clear elsewhere can't leave the scripts stopped for good. */
    if (!(run->stop_held && pe_re_flag(flags, PE_RE_FG_STOP, PE_RE_STOP_EVENTS))) {
        roll_random(flags);                                /* Sce_scheduler rolls it first */
        /* Event_exec(0, 1) normally restarts the every-frame handler. Finish a
         * handler interrupted by a movie before restarting it next frame. */
        if (run->movie_task != 1) exec_task(&vm, 0, 1);
        run->movie_task = 0;
        schedule(&vm);
    }
    player_wade(&vm);                                      /* the player's move, before Esp_move */
    esp_move(&vm);                                         /* MAIN.C: Esp_move every frame */
    work_clr(flags);
    step_fades(run);
    for (int m = 0; m < 2; m++) {                          /* PAD.C SetPadActData: the strongest request */
        uint8_t top = 0;                                   /* past its delay drives the motor */
        for (int i = 0; i < PE_RE_VIB_REQS; i++) {
            PeReVibReq *q = &run->looks.vib[m][i];
            if (!q->on) continue;
            if (q->delay) { q->delay--; continue; }
            if (--q->time == 0) q->on = 0;
            if (q->step) q->pow_cur = (uint16_t)(q->pow_cur + q->step), q->pow = (uint8_t)(q->pow_cur >> 7);
            if (top < q->pow) top = q->pow;
        }
        run->looks.rumble[m] = top;
    }
    for (int w = 0; w < PE_RE_WORKS; w++) {
        if (!run->looks.color_cycle[w].set) continue;
        if (!(run->looks.color_cycle[w].ctr & 0x01) || !run->looks.color_cycle[w].num) continue;
        if (run->looks.color_cycle[w].wait_rem) {
            run->looks.color_cycle[w].wait_rem--;
            continue;
        }
        run->looks.color_cycle[w].wait_rem = run->looks.color_cycle[w].wait;
        const uint8_t num = run->looks.color_cycle[w].num;
        if (run->looks.color_cycle[w].ctr & 0x02) {
            if (run->looks.color_cycle[w].ctr & 0x40) {
                if (run->looks.color_cycle[w].cnt > 0) run->looks.color_cycle[w].cnt--;
                if (run->looks.color_cycle[w].cnt == 0) run->looks.color_cycle[w].ctr &= (uint8_t)~0x40;
            } else {
                if (run->looks.color_cycle[w].cnt + 1 < num) run->looks.color_cycle[w].cnt++;
                if (run->looks.color_cycle[w].cnt + 1 >= num) run->looks.color_cycle[w].ctr |= 0x40;
            }
        } else {
            run->looks.color_cycle[w].cnt = (uint8_t)((run->looks.color_cycle[w].cnt + 1u) % num);
        }
    }
}

int pe_re_scd_rumble(const PeReScdRun *run, int *small, int *large) {
    if (!run || !(run->looks.rumble[0] | run->looks.rumble[1])) return 0;
    if (small) *small = run->looks.rumble[0];
    if (large) *large = run->looks.rumble[1];
    return 1;
}

int pe_re_scd_line(const PeReScdRun *run, unsigned line, int *dx, int *dy) {
    if (!run || line >= PE_RE_LINES || !run->looks.line_set[line]) return 0;
    if (dx) *dx = run->looks.line_dx[line];
    if (dy) *dy = run->looks.line_dy[line];
    return 1;
}

int pe_re_scd_screen_line(const PeReScdRun *run, unsigned line, int *dx, int *dy) {
    if (!run || line >= PE_RE_LINES) return 0;
    int rx = 0, ry = 0, hit = 0;
    if (pe_re_scd_line(run, line, &rx, &ry)) {
        hit = 1;
    }
    if (run->looks.mizu_div > 0) {
        const unsigned band = (unsigned)run->looks.mizu_div * 4u;
        const unsigned start = band < PE_RE_LINES ? PE_RE_LINES - band : 0u;
        if (line >= start) {
            const double phase = run->ticks * 0.14 + (double)(line - start) * 0.25;
            const int ripple = -(int)lround(1.0 + sin(phase));
            if (ripple < 0) rx += ripple, hit = 1;
        }
    }
    if (!hit) return 0;
    if (dx) *dx = rx;
    if (dy) *dy = ry;
    return 1;
}

int pe_re_scd_shadows(const PeReScdRun *run, PeReActorShadow *out, int max) {
    if (!run || !out || max <= 0) return 0;
    int count = 0;
    for (int a = 0; a < PE_RE_LOOK_ACTORS && count < max; a++) {
        const uint8_t *rgb = run->looks.shadow[a].rgb;
        if (!run->looks.shadow[a].set) continue;
        if (!(rgb[0] | rgb[1] | rgb[2])) continue;
        if (run->looks.shadow[a].half_x <= 0 || run->looks.shadow[a].half_z <= 0) continue;
        if (a == 1 && !run->works[1][0]) continue;
        if (a >= 2 && (!run->works[a][0] || run->em_dead[a - 2])) continue;
        int wx = 0, wy = 0, wz = 0, wdir = 0;
        if (!pe_re_scd_world(run, a, &wx, &wy, &wz, &wdir)) continue;
        const double yaw = wdir * (acos(-1.0) / 2048.0);
        const double cs = cos(yaw), sn = sin(yaw);
        const int ox = run->looks.shadow[a].off_x, oz = run->looks.shadow[a].off_z;
        out[count++] = (PeReActorShadow){
            .work = a,
            .r = rgb[0], .g = rgb[1], .b = rgb[2],
            .half_x = run->looks.shadow[a].half_x,
            .half_z = run->looks.shadow[a].half_z,
            .off_x = (int16_t)ox, .off_z = (int16_t)oz,
            .x = (double)wx + ox * cs + oz * sn,
            .y = (double)wy,
            .z = (double)wz - ox * sn + oz * cs,
            .dir = wdir
        };
    }
    return count;
}

int pe_re_scd_scroll(const PeImpRoomLogic *logic, const PeReScdRun *run, const uint8_t **above) {
    if (above) *above = NULL;
    if (!run || !run->looks.scroll_set) return 0;
    /* Swap_Cbuff loads Scrl_y lines from pScrl, then 240 - Scrl_y from the picture; G.Scrl_flg (which
     * would swap the two) is never set, Scrl_h stays 240 and Scrl_ofs_y 0. Outside 0-240 the loads'
     * heights go negative: kept to the screen here. */
    const int rows = run->looks.scroll_y < 0 ? 0 : run->looks.scroll_y > (int)PE_RE_LINES ? (int)PE_RE_LINES
                                                                                          : run->looks.scroll_y;
    uint32_t rdt_size = 0, off = 0, len = 0;
    const uint8_t *rdt = rows && logic ? pe_imp_logic_section(logic, PE_IMP_LOGIC_RDT0, NULL, &rdt_size) : NULL;
    if (rdt && above && !pe_imp_rdt_section(rdt, rdt_size, 15, &off, &len) && len >= PE_RE_SCROLL_PICTURE_BYTES)
        *above = rdt + off;
    return rows;
}

int pe_re_scd_room_light(const PeImpRoomLogic *logic, const PeReScdRun *run, int camera, PeReRoomLight *out) {
    if (!out) return 0;
    memset(out, 0, sizeof *out);
    if (camera < 0 || camera >= 256) return 0;

    /* RDT section 9 (pLight): 40-byte LIGHT_CUT_DATA per camera cut.
     *   0x00 u16 mag[2], 0x04 u8 col[3][3], 0x0D u8 ambient[3], 0x10 s16 pos[3][3], 0x22 u16 l[3]. */
    uint32_t rdt_size = 0, off = 0, len = 0;
    const uint8_t *rdt = logic ? pe_imp_logic_section(logic, PE_IMP_LOGIC_RDT0, NULL, &rdt_size) : NULL;
    if (rdt && !pe_imp_rdt_section(rdt, rdt_size, 9, &off, &len) && (uint32_t)(camera + 1) * 40u <= len) {
        const uint8_t *p = rdt + off + (uint32_t)camera * 40u;
        memcpy(out->ambient, p + 13, 3);
        int any = (out->ambient[0] | out->ambient[1] | out->ambient[2]) != 0;
        for (int k = 0; k < 3; k++) {
            PeReRoomLightSource *s = &out->light[k];
            memcpy(s->rgb, p + 4 + 3 * k, 3);
            s->pos[0] = s16(p + 16 + 6 * k);
            s->pos[1] = s16(p + 18 + 6 * k);
            s->pos[2] = s16(p + 20 + 6 * k);
            s->kido = (uint16_t)le16(p + 34 + 2 * k);
            if (s->kido && (s->rgb[0] | s->rgb[1] | s->rgb[2])) any = 1;
        }
        if (any) out->active = 1;
    }

    if (run) {
        for (int i = 0; i < run->looks.nlight; i++) {
            const PeReLightEdit *e = &run->looks.light[i];
            if ((int)e->cut != camera || e->index >= 3) continue;
            PeReRoomLightSource *s = &out->light[e->index];
            if (e->kind == PE_RE_LIGHT_POS && e->axis < 3) {
                s->pos[e->axis] = e->value;
                out->active = 1;
            } else if (e->kind == PE_RE_LIGHT_KIDO) {
                s->kido = (uint16_t)(e->value > 0 ? e->value : 0);
                out->active = 1;
            } else if (e->kind == PE_RE_LIGHT_COLOR) {
                memcpy(s->rgb, e->rgb, 3);
                out->active = 1;
            }
        }
    }
    return out->active;
}

void pe_re_light_sample(const PeReRoomLight *light, double x, double y, double z, uint8_t rgb[3]) {
    if (!rgb) return;
    if (!light || !light->active) {
        rgb[0] = rgb[1] = rgb[2] = 255;
        return;
    }
    double sum[3] = {light->ambient[0], light->ambient[1], light->ambient[2]};
    for (int k = 0; k < 3; k++) {
        const PeReRoomLightSource *s = &light->light[k];
        if (!s->kido || !(s->rgb[0] | s->rgb[1] | s->rgb[2])) continue;
        const double dx = x - s->pos[0], dy = y - s->pos[1], dz = z - s->pos[2];
        const double dist = sqrt(dx * dx + dy * dy + dz * dz);
        const double radius = (double)s->kido;
        if (dist >= radius) continue;
        const double atten = (radius - dist) / radius;
        for (int c = 0; c < 3; c++) sum[c] += (double)s->rgb[c] * atten;
    }
    for (int c = 0; c < 3; c++) {
        int v = (int)lround(sum[c]);
        if (v < 0) v = 0;
        if (v > 255) v = 255;
        rgb[c] = (uint8_t)v;
    }
}

int pe_re_scd_world_rot(const PeReScdRun *run, int work, int *x, int *y, int *z, int *rx, int *ry, int *rz) {
    if (!run || work < 0 || work >= PE_RE_WORKS) return 0;
    const int16_t *w = run->works[work];
    int place[3] = {w[PE_RE_MEMBER_POS_X], w[PE_RE_MEMBER_POS_Y], w[PE_RE_MEMBER_POS_Z]};
    int16_t rot[3] = {w[14], w[PE_RE_MEMBER_CDIR_Y], w[16]};
    const int parent = run->looks.super[work] ? super_parent((unsigned)run->looks.super[work] & 0xFF) : -1;
    if (parent >= 0 && parent != work && !run->looks.super[parent]) {   /* one level, as the scripts use it */
        const int local[3] = {place[0], place[1], place[2]};
        on_parent(run, parent, local, place);
        const int16_t *p = run->works[parent];
        compose_rot_3d(p[14], p[PE_RE_MEMBER_CDIR_Y], p[16], rot[0], rot[1], rot[2], rot);
    }
    if (x) *x = place[0];
    if (y) *y = place[1];
    if (z) *z = place[2];
    if (rx) *rx = rot[0];
    if (ry) *ry = rot[1];
    if (rz) *rz = rot[2];
    return 1;
}

int pe_re_scd_world(const PeReScdRun *run, int work, int *x, int *y, int *z, int *dir) {
    return pe_re_scd_world_rot(run, work, x, y, z, NULL, dir, NULL);
}


static int clamp_angle(int a, int max) {
    a &= 4095;
    if (a >= 2048) a -= 4096;
    return a < -max ? -max : a > max ? max : a;
}

int pe_re_scd_neck(const PeReScdRun *run, int work, int x, int y, int z, int dir, int16_t *yaw, int16_t *pitch) {
    *yaw = *pitch = 0;
    const int a = look_actor(work);
    if (!run || a < 0 || !run->looks.neck[a].set) return 0;
    const int mode = run->looks.neck[a].mode;
    const int16_t *point = run->looks.neck[a].point;
    int tx, ty, tz;
    if (mode != 1 && mode != 5) return 0;                  /* the other modes aim at no point */
    if (mode == 5 || point[1] == -0x8000) {                /* trace a work: its eyes (0x15: its own) */
        int d;
        if (point[0] == work || point[0] == 0x15) return 0;
        if (!pe_re_scd_world(run, point[0], &tx, &ty, &tz, &d) ||
            (point[0] >= 2 && !run->works[point[0]][0])) return -1;  /* an enemy that isn't there */
        ty -= NECK_EYE_HEIGHT;
    } else {
        tx = point[0], ty = point[1], tz = point[2];
    }
    const double dx = tx - x, dz = tz - z, dy = ty - (y - NECK_EYE_HEIGHT);
    const double flat = sqrt(dx * dx + dz * dz);
    if (flat < 1.0 && fabs(dy) < 1.0) return 0;
    /* facing `dir` points along (cos, -sin) in (x, z): +X forward, as the meshes are drawn */
    const int to = (int)lround(atan2(-dz, dx) * 2048.0 / acos(-1.0));
    *yaw = (int16_t)clamp_angle(to - dir, PE_RE_NECK_YAW_MAX);
    *pitch = (int16_t)clamp_angle((int)lround(atan2(dy, flat) * 2048.0 / acos(-1.0)), PE_RE_NECK_PITCH_MAX);
    return *yaw || *pitch;
}

static int signed12(int a) { a &= 0xFFF; return a >= 0x800 ? a - 0x1000 : a; }

/* EM_SUB.C Rot_neck for look actor `a`, once a frame, with the body's own turn B as Cdir_y (the root
 * part's and the clip's own neck turn taken as 0): the aim as an absolute yaw and a pitch, then each
 * axis turned toward it by Add_dir a frame (Plc_neck's speeds, else 0x60) within L_rot. */
void pe_re_scd_neck_step(PeReScdRun *run, int work) {
    const int a = look_actor(work);
    if (!run || a < 0) return;
    __typeof__(run->looks.neck[0]) *nk = &run->looks.neck[a];
    int x, y, z, body;
    if (!nk->set || !pe_re_scd_world(run, a, &x, &y, &z, &body)) return;
    const int ly = PE_RE_NECK_YAW_MAX, lz = PE_RE_NECK_PITCH_MAX;
    const int sce = (nk->flags & NECK_SCE) != 0;
    int16_t aim_y = 0, aim_z = 0;
    int rot_y = body + nk->turn_y, rot_z = nk->turn_z;     /* no aim: hold */
    if ((nk->flags & NECK_TARGET) && pe_re_scd_neck(run, a, x, y, z, body, &aim_y, &aim_z) >= 0)
        rot_y = body + aim_y, rot_z = aim_z;
    if (nk->flags & NECK_FIXED) rot_y = body + nk->point[1], rot_z = nk->point[2];
    if (nk->flags & NECK_SHAKE) {
        if (!nk->point[2]) nk->point[2] = 1, nk->point[1] = (int16_t)(ly + body - 0x80);
        rot_y = nk->point[1];
    }
    if (nk->flags & NECK_LOCK_YAW) rot_y = body;
    if (nk->flags & NECK_FREEZE_PITCH) rot_z = 0;
    if (!sce && !(nk->flags & NECK_TARGET)) rot_y = body, rot_z = 0;   /* auto: a person looks ahead */
    int add = sce ? (nk->attr & 0xFF) : 0x60;
    if (((rot_y - body + ly) & 0xFFF) > ly * 2) rot_y = (rot_y - body) & 0x800 ? body - ly : body + ly;
    int d = (add + (rot_y - (nk->turn_y + body))) & 0xFFF;
    int turn = nk->turn_y - add;
    if (!(d & 0x800)) turn += add * 2;
    if (d < add * 2) {
        turn = rot_y - body;
        if (nk->flags & NECK_SHAKE) {
            if (--nk->point[0] == 0) nk->flags = NECK_LOCK_YAW | NECK_FREEZE_PITCH;
            nk->point[1] = (int16_t)(2 * body + 0x80 - nk->point[1]);   /* the other side */
        }
    }
    nk->turn_y = (int16_t)signed12(turn);
    if (nk->flags & NECK_NOD) {
        if (!nk->point[2]) nk->point[2] = 1, nk->point[1] = (int16_t)lz;
        rot_z = nk->point[1];
    }
    add = sce ? nk->attr >> 8 : 0x60;
    if (((rot_z + lz) & 0xFFF) > lz * 2) rot_z = rot_z & 0x800 ? -lz : lz;
    d = (add + (rot_z - nk->turn_z)) & 0xFFF;
    turn = nk->turn_z - add;
    if (!(d & 0x800)) turn += add * 2;
    if (d < add * 2) {
        turn = rot_z;
        if (nk->flags & NECK_NOD) {
            if (rot_z) {
                if (--nk->point[0] == 0) nk->flags = NECK_LOCK_YAW | NECK_FREEZE_PITCH;
                nk->point[1] = 0;
            }
            if ((nk->flags & NECK_NOD) && !rot_z) nk->point[1] = (int16_t)lz;
        }
    }
    nk->turn_z = (int16_t)signed12(turn);
}

int pe_re_scd_neck_turn(const PeReScdRun *run, int work, int16_t *yaw, int16_t *pitch) {
    const int a = look_actor(work);
    *yaw = *pitch = 0;
    if (!run || a < 0 || !run->looks.neck[a].set) return 0;
    *yaw = run->looks.neck[a].turn_y, *pitch = run->looks.neck[a].turn_z;
    return *yaw || *pitch;
}

void pe_re_scd_part_edits(const PeReScdRun *run, int work, PeReSceneActor *actor) {
    actor->part_hidden = 0, actor->nedits = 0;
    if (!run || work < 0) return;
    for (int i = 0; i < run->looks.nparts; i++) {
        const PeRePartEdit *e = &run->looks.part_edit[i];
        if (e->work != work || e->part < 0 || e->part >= 32) continue;
        /* Parts_set's field numbers are PARTS_*, not the work's MEMBER_* numbers (SCENARIO.H) */
        if (e->field == PE_RE2_PARTS_BE_FLAG0) {           /* Be_flg's low half: PARTS_BE_PRESENT draws it */
            if (e->value & PE_RE2_PARTS_BE_PRESENT) actor->part_hidden &= ~(1u << e->part);
            else actor->part_hidden |= 1u << e->part;
            continue;
        }
        if (e->field < PE_RE2_PARTS_CDIR_X || e->field > PE_RE2_PARTS_CDIR_Z)
            continue;                                      /* colour, Be_flg's high half: kept, not drawn */
        int k = 0;
        while (k < actor->nedits && actor->edit[k].part != e->part) k++;
        if (k == PE_RE_ACTOR_EDITS) continue;
        if (k == actor->nedits) actor->edit[actor->nedits++] = (PeReActorPartEdit){.part = (uint8_t)e->part};
        PeReActorPartEdit *d = &actor->edit[k];
        const int axis = e->field - PE_RE2_PARTS_CDIR_X;   /* the part's Cdir: its turn, fed to RotMatrix */
        d->rot[axis] = e->value, d->rot_set |= (uint8_t)(1u << axis);
    }
    if (work >= 2 && work - 2 < PE_RE_ENEMIES_MAX) {
        const PeRePartCommand *parts = run->enemy_parts[work - 2];
        for (unsigned p = 0; p < PE_RE_ACTOR_PARTS; p++)
            if (parts[p].action != PE_RE_PART_ATTACHED) actor->part_hidden |= 1u << p;
    }
}

int pe_re_scd_part_fx(const PeReScdRun *run, PeRePartFx *out, int max) {
    int count = 0;
    if (!run || !out || max <= 0) return 0;
    for (unsigned slot = 0; slot < PE_RE_ENEMIES_MAX && count < max; slot++) {
        const int16_t *w = run->works[2 + slot];
        if (!w[0]) continue;
        for (unsigned part = 0; part < PE_RE_ACTOR_PARTS && count < max; part++) {
            const PeRePartCommand *cmd = &run->enemy_parts[slot][part];
            if (cmd->action == PE_RE_PART_ATTACHED) continue;
            out[count++] = (PeRePartFx){
                .seq = cmd->seq, .slot = (uint8_t)slot, .kind = (uint8_t)w[PE_RE_MEMBER_ID],
                .part = (uint8_t)part, .action = cmd->action,
                .rgb = {cmd->rgb[0], cmd->rgb[1], cmd->rgb[2]},
                .heading = cmd->heading, .speed = cmd->speed,
                .vertical_speed = cmd->vertical_speed, .gravity = cmd->gravity, .drag = cmd->drag,
                .spin = {cmd->spin[0], cmd->spin[1], cmd->spin[2]},
                .actor_x = w[PE_RE_MEMBER_POS_X], .actor_y = w[PE_RE_MEMBER_POS_Y],
                .actor_z = w[PE_RE_MEMBER_POS_Z], .actor_dir = w[PE_RE_MEMBER_CDIR_Y]
            };
        }
    }
    return count;
}

int pe_re_scd_door_models(const PeReScdRun *run, PeReDoorModelDraw *out, int max) {
    int count = 0;
    for (int i = 0; run && i < PE_RE_DOOR_MODELS && count < max; i++) {
        const PeReDoorModel *d = &run->looks.door[i];
        const int16_t *w = run->works[work_slot(5, i)];
        if (!d->set || !w[0]) continue;
        int place[3] = {w[PE_RE_MEMBER_POS_X], w[PE_RE_MEMBER_POS_Y], w[PE_RE_MEMBER_POS_Z]};
        int16_t rot[3] = {w[14], w[PE_RE_MEMBER_CDIR_Y], w[16]};
        const int parent = d->attr2 & 0x10 ? work_slot(5, d->attr2 & 15) : -1;
        if (parent >= 0 && parent != work_slot(5, i) && run->works[parent][0]) {   /* on that door's matrix */
            const int local[3] = {place[0], place[1], place[2]};
            on_parent(run, parent, local, place);
            const int16_t *p = run->works[parent];
            compose_rot_3d(p[14], p[PE_RE_MEMBER_CDIR_Y], p[16], rot[0], rot[1], rot[2], rot);
        }
        out[count++] = (PeReDoorModelDraw){
            .index = (uint8_t)i, .model = d->model,
            .x = (int16_t)place[0], .y = (int16_t)place[1], .z = (int16_t)place[2],
            .dir_x = rot[0], .dir_y = rot[1], .dir_z = rot[2],
            .attr2 = d->attr2, .rgb = d->rgb ? d->rgb : (d->attr2 & 0x100 ? 0 : 0x80)
        };
    }
    return count;
}

/* The door file's script: from after the scene's two offsets up to the first thing they point at. */
static int door_script(const uint8_t *scene, uint32_t size, uint32_t *len) {
    if (!scene || size < 10) return 0;
    uint32_t end = size;
    for (int k = 0; k < 2; k++) {
        const uint32_t at = le16(scene + 4 * k) | le16(scene + 4 * k + 2) << 16;
        if (at > 8 && at < end) end = at;
    }
    *len = end - 8;
    return *len >= 2;
}

static int door_setup(Vm *vm, const uint8_t *scene, uint32_t size, PeReFlags *flags, const PeReScdHost *host,
                      PeReScdRun *run, int budget) {
    uint32_t len;
    if (!flags || !door_script(scene, size, &len)) return 0;
    vm->rdt = scene, vm->size = 8 + len, vm->flags = flags, vm->host = host, vm->run = run, vm->budget = budget;
    vm->door = 1;
    return 1;
}

int pe_re_scd_door_start(const uint8_t *scene, uint32_t size, PeReFlags *flags, const PeReScdHost *host,
                         PeReScdRun *out) {
    Vm vm;
    memset(out, 0, sizeof *out);
    pe_re_esp_init(&out->esp);
    out->esp.random = s_g_random;
    out->message = -1;
    if (!door_setup(&vm, scene, size, flags, host, out, BUDGET_ENTRY)) return 0;
    out->sec[1] = 8, out->len[1] = vm.size - 8;                /* Sce.pCScd: the door's script */
    task_start(&out->task[0], proc_start(&vm, 1, 0));          /* Door_init: Event_init(task 10, 0) */
    out->task[0].proc = 0;
    out->ran = out->task[0].status != 0;
    return out->ran;
}

int pe_re_scd_door_tick(const uint8_t *scene, uint32_t size, PeReFlags *flags, const PeReScdHost *host,
                        PeReScdRun *run) {
    Vm vm;
    if (!run->ran || !door_setup(&vm, scene, size, flags, host, run, BUDGET_TICK)) return 0;
    if (!run->task[0].status) return 0;                        /* Door_move: while task 10 runs */
    run->ticks++;
    run->shake_dx = run->shake_dy = 0;
    schedule(&vm);                                             /* Door_scheduler_main */
    for (int i = 0; i < PE_RE_DOOR_MODELS; i++) {              /* Door_Trans, for each drawn door */
        PeReDoorModel *d = &run->looks.door[i];
        if (!d->set || !run->works[work_slot(5, i)][0]) continue;
        if ((d->attr2 & 0x400) && run->door_frames == d->type)  /* DoorSort: at frame Type it changes layer */
            d->attr2 = (uint16_t)((d->attr2 & 0xC0) == 0xC0 ? d->attr2 & 0xFF7F : d->attr2 | 0x80);
        if (!(d->attr2 & 0x100)) continue;                     /* its brightness ramp */
        d->ramp = (uint16_t)((d->ramp + 8) & 0x1FF);
        d->rgb = (uint16_t)(d->ramp & 0x100 ? 0x100 - (d->ramp & 0xFF) : d->ramp & 0xFF);
    }
    step_fades(run);
    run->door_frames++;                                        /* pDoor->Ctr2 */
    return run->task[0].status != 0;
}

int pe_re_scd_color_tint(const PeReScdRun *run, int work, uint8_t rgb[3]) {
    if (rgb) rgb[0] = rgb[1] = rgb[2] = 255;
    if (!run || work < 0 || work >= PE_RE_WORKS) return 0;
    if (!run->looks.color_cycle[work].set) return 0;
    const uint8_t ctr = run->looks.color_cycle[work].ctr;
    const uint8_t num = run->looks.color_cycle[work].num;
    if (!(ctr & 0x01) || !num) return 0;
    const unsigned cnt = run->looks.color_cycle[work].cnt < num ? run->looks.color_cycle[work].cnt : (unsigned)(num - 1);
    const unsigned phase = num > 1 ? cnt * 255u / (unsigned)(num - 1) : 128u;
    const uint8_t pulse = (uint8_t)(144u + (phase * 111u) / 255u);
    const unsigned ch_mask = ctr & 0x1Cu;
    if (rgb) {
        if (!ch_mask) {
            rgb[0] = rgb[1] = rgb[2] = pulse;
        } else {
            rgb[0] = (ch_mask & 0x04u) ? 255u : pulse;
            rgb[1] = (ch_mask & 0x08u) ? 255u : pulse;
            rgb[2] = (ch_mask & 0x10u) ? 255u : pulse;
        }
    }
    return 1;
}

int pe_re_scd_floor_surface(const PeImpRoomLogic *logic, const PeReScdRun *run, double x, double z, int floor) {
    uint32_t rdt_size = 0, off = 0, len = 0;
    const uint8_t *rdt = logic ? pe_imp_logic_section(logic, PE_IMP_LOGIC_RDT0, NULL, &rdt_size) : NULL;
    if (!rdt || pe_imp_rdt_section(rdt, rdt_size, 11, &off, &len) || len < 2) return -1;
    const uint8_t *flr = rdt + off;
    const unsigned count = le16(flr);
    if (!count || 2u + count * 12u > len) return -1;
    for (unsigned i = 0; i < count; i++) {
        const uint8_t *rec = flr + 2u + i * 12u;
        const int rx = s16(rec + 0), rz = s16(rec + 2);
        const unsigned rw = le16(rec + 4), rd = le16(rec + 6);
        unsigned se = le16(rec + 8);
        const unsigned fl = le16(rec + 10);
        if (x < (double)rx || x >= (double)rx + (double)rw || z < (double)rz || z >= (double)rz + (double)rd)
            continue;
        if ((fl & 0xFFu) != 0xFFu && (int)(fl & 0xFFu) != floor) continue;
        if (run && i < sizeof run->looks.floor_set) {
            if (run->looks.floor_set[i] == 1) se &= ~0x80u;
            else if (run->looks.floor_set[i] == 2) se |= 0x80u;
        }
        if (se & 0x80u) continue;
        return (int)(se & 0x7Fu);
    }
    return -1;
}

int pe_re_scd_shake(const PeReScdRun *run, int *dx, int *dy) {
    if (!run || !(run->shake_dx | run->shake_dy)) return 0;
    if (dx) *dx = run->shake_dx;
    if (dy) *dy = run->shake_dy;
    return 1;
}

int pe_re_scd_fade(const PeReScdRun *run, unsigned i, int *blend, uint8_t rgb[3]) {
    if (!run || i >= PE_RE_FADES || !run->fade[i].shown) return 0;
    if (blend) *blend = run->fade[i].blend;
    if (rgb) memcpy(rgb, run->fade[i].rgb, 3);
    return 1;
}

/* TRANS.C's effects, drawn from slot 95 down: a sprite at Pos facing the camera, or (Be_flg 0x200) a
 * quad at m (Hot + Mov) + t turned by Cdir. One that follows its work (esp_follows) is placed from it
 * now; an enemy part's stays in that part's space for the host. */
int pe_re_scd_effects(const PeReScdRun *run, PeReEffect out[PE_RE_EFFECT_MAX]) {
    int count = 0;
    for (int i = PE_RE_ESP_SLOTS - 1; i >= 0; i--) {
        if (!pe_re_esp_shown(&run->esp, (unsigned)i)) continue;
        const PeReEspWork *p = &run->esp.slot[i];
        const unsigned kind = p->pMat.kind, no = p->pMat.no;
        PeReEffect e = {
            .id = p->Id, .type = p->Type, .handle = p->Id2, .tagged = p->Id2 != 0, .scale = (uint8_t)(p->Mag >> 8),
            .attachment = (uint8_t)(kind == PE_RE_ESP_MAT_SLOT ? 0 : kind), .target = (uint8_t)(kind == PE_RE_ESP_MAT_SLOT ? 0 : no),
            .frame = p->Anm_cnt, .mag = p->Mag, .transx = p->Transx, .transy = p->Transy,
            .flat = (p->Be_flg & PE_RE_ESP_FLAT) != 0, .half = (p->Be_flg & PE_RE_ESP_HALF) != 0,
            .abr = (uint8_t)((p->Tpage >> 5) & 3), .routine = p->Routine0,
            .cdir = {p->Cdir_x, p->Cdir_y, p->Cdir_z},
        };
        if (p->tag && p->tag <= sizeof run->esp_common / sizeof *run->esp_common) e.common = run->esp_common[p->tag - 1].effect;
        if (e.flat) {
            const int32_t v[3] = {p->Hot_x + p->Mov_x, p->Hot_y + p->Mov_y, p->Hot_z + p->Mov_z};
            int32_t w[3];
            for (int k = 0; k < 3; k++)
                w[k] = (int32_t)(((int64_t)p->m[k][0] * v[0] + (int64_t)p->m[k][1] * v[1] + (int64_t)p->m[k][2] * v[2]) >> 12) + p->t[k];
            e.x = w[0], e.y = w[1], e.z = w[2];
        } else {
            e.x = p->Pos_x, e.y = p->Pos_y, e.z = p->Pos_z;
        }
        if ((kind & 0xe0) == 0xc0) {
            if (no >= PE_RE_ENEMIES_MAX || !run->works[2 + no][0] || run->em_dead[no]) continue;
        } else if (kind == 3) {
            const int slot = work_slot(3, (int8_t)no);
            if (slot < 0 || !run->works[slot][0] || run->em_dead[no]) continue;
        } else if (esp_follows(kind, no)) {                /* the player's, the partner's, or their body's */
            const int16_t *work = run->works[(kind & 0xe0) == 0xa0 || kind == 2 ? 1 : 0];
            const double yaw = work[PE_RE_MEMBER_CDIR_Y] * (acos(-1.0) / 2048);
            const int x = e.x, z = e.z;
            const int ox = (int)lround(x * cos(yaw) + z * sin(yaw)), oz = (int)lround(z * cos(yaw) - x * sin(yaw));
            if (body_joint(kind) >= 0) {
                e.body_joint = (uint8_t)(body_joint(kind) + 1);
                e.body_off[0] = (int16_t)ox, e.body_off[1] = (int16_t)e.y, e.body_off[2] = (int16_t)oz;
                /* the partner is drawn with RE2's own model: its part is posed as an enemy's, so the
                 * offset stays in the part's own frame (Get_matrix's pSin_parts_ptr[part].Workm) */
                if ((kind & 0xe0) == 0xa0) e.body_off[0] = (int16_t)x, e.body_off[2] = (int16_t)z;
            }
            e.x = work[PE_RE_MEMBER_POS_X] + ox;
            e.y += work[PE_RE_MEMBER_POS_Y];
            e.z = work[PE_RE_MEMBER_POS_Z] + oz;
        }
        out[count++] = e;
    }
    return count;
}

void pe_re_scd_exec(const PeImpRoomLogic *l, PeReScdRun *run, unsigned level, unsigned proc) {
    Vm vm;
    PeReFlags none;
    if (!run->ran || !setup(&vm, l, &none, NULL, run, 0)) return;
    exec_task(&vm, level, proc);
}

int pe_re_scd_running(const PeReScdRun *run, unsigned proc) {
    for (int i = 0; i < PE_RE_TASKS; i++) if (run->task[i].status && run->task[i].proc == (int)proc) return 1;
    return 0;
}

int pe_re_scd_live(const PeReScdRun *r, uint32_t at) {
    if (!r->ran || !at) return 1;                          /* not run, or a store from before ZAT0 */
    for (int i = 0; i < r->nlive; i++) if (r->live[i] == at) return 1;
    return 0;
}
