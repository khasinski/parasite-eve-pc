/* The RE2 room script interpreter. See pe_re_scd.h. The handlers follow bio2-ds's SCE1.C in what
 * they do (read for behaviour, written here independently). */
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "pe_re_scd.h"
#include "pe_re_session.h"
#include "pe_re_sce.h"
#include "pe_re2_decomp.h"
#include "pe_re_zone.h"
#include "pe_re_reach.h"
#include "pe_imp_rdt.h"
#include "pe_imp_room.h"
#include "pe_imp_rig.h"
#include "re_encounter_rooms.h"
#include "pe_bytes.h"

/* Opcode numbers come from the decompilation (pe_re2_decomp.h, generated: see docs/RE2_SCRIPT_COMMANDS.md). */
enum {
    OP_NOP = PE_RE2_OP_NOP_00, OP_EVT_END = PE_RE2_OP_EVT_END, OP_EVT_NEXT = PE_RE2_OP_EVT_NEXT, OP_EVT_CHAIN = PE_RE2_OP_EVT_CHAIN, OP_EVT_EXEC = PE_RE2_OP_EVT_EXEC, OP_EVT_KILL = PE_RE2_OP_EVT_KILL,
    OP_IF = PE_RE2_OP_IFEL_CK, OP_ELSE = PE_RE2_OP_ELSE_CK, OP_ENDIF = PE_RE2_OP_ENDIF, OP_SLEEP = PE_RE2_OP_SLEEP, OP_SLEEPING = PE_RE2_OP_SLEEPING, OP_WSLEEP = PE_RE2_OP_WSLEEP,
    OP_WSLEEPING = PE_RE2_OP_WSLEEPING, OP_FOR = PE_RE2_OP_FOR, OP_NEXT = PE_RE2_OP_NEXT, OP_WHILE = PE_RE2_OP_WHILE, OP_EWHILE = PE_RE2_OP_EWHILE, OP_DO = PE_RE2_OP_DO,
    OP_EDWHILE = PE_RE2_OP_EDWHILE, OP_SWITCH = PE_RE2_OP_SWITCH, OP_CASE = PE_RE2_OP_CASE, OP_DEFAULT = PE_RE2_OP_DEFAULT, OP_ESWITCH = PE_RE2_OP_ESWITCH, OP_GOTO = PE_RE2_OP_GOTO,
    OP_GOSUB = PE_RE2_OP_GOSUB, OP_RETURN = PE_RE2_OP_RETURN, OP_BREAK = PE_RE2_OP_BREAK, OP_FOR2 = PE_RE2_OP_FOR2,
    OP_CK = PE_RE2_OP_CK, OP_SET = PE_RE2_OP_SET, OP_CMP = PE_RE2_OP_CMP, OP_SAVE = PE_RE2_OP_SAVE, OP_COPY = PE_RE2_OP_COPY, OP_CALC = PE_RE2_OP_CALC, OP_CALC2 = PE_RE2_OP_CALC2,
    OP_MESSAGE_ON = PE_RE2_OP_MESSAGE_ON, OP_AOT_SET = PE_RE2_OP_AOT_SET, OP_DOOR_AOT_SE = PE_RE2_OP_DOOR_AOT_SET, OP_AOT_RESET = PE_RE2_OP_AOT_RESET, OP_ITEM_AOT_SET = PE_RE2_OP_ITEM_AOT_SET,
    OP_AOT_ON = PE_RE2_OP_AOT_ON, OP_SCE_KEY_CK = PE_RE2_OP_SCE_KEY_CK, OP_SCE_TRG_CK = PE_RE2_OP_SCE_TRG_CK, OP_BGM_TABLE_SET = PE_RE2_OP_SCE_BGMTBL_SET, OP_KEEP_ITEM_CK = PE_RE2_OP_KEEP_ITEM_CK, OP_ITEM_LOST = PE_RE2_OP_SCE_ITEM_LOST,
    OP_ITEM_GET = PE_RE2_OP_SCE_ITEM_GET, OP_ITEM_CK_LOST = PE_RE2_OP_SCE_ITEM_LOST2, OP_CUT_CHG = PE_RE2_OP_CUT_CHG, OP_CUT_OLD = PE_RE2_OP_CUT_OLD,
    OP_CUT_AUTO = PE_RE2_OP_CUT_AUTO, OP_ESPR_ON = PE_RE2_OP_SCE_ESPR_ON, OP_ESPR_KILL = PE_RE2_OP_SCE_ESPR_KILL,
    OP_ESPR_ON2 = PE_RE2_OP_SCE_ESPR_ON2, OP_ESPR_KILL2 = PE_RE2_OP_SCE_ESPR_KILL2,
    OP_PLC_MOTION = PE_RE2_OP_PLC_MOTION, OP_PLC_DEST = PE_RE2_OP_PLC_DEST, OP_PLC_FLG = PE_RE2_OP_PLC_FLG,
    OP_PLC_ROT = PE_RE2_OP_PLC_ROT, OP_PLC_CNT = PE_RE2_OP_PLC_CNT, OP_PLC_STOP = PE_RE2_OP_PLC_STOP, OP_WORK_SET = PE_RE2_OP_WORK_SET, OP_POS_SET = PE_RE2_OP_POS_SET, OP_DIR_SET = PE_RE2_OP_DIR_SET,
    OP_MEMBER_SET = PE_RE2_OP_MEMBER_SET, OP_MEMBER_SET2 = PE_RE2_OP_MEMBER_SET2, OP_MEMBER_COPY = PE_RE2_OP_MEMBER_COPY, OP_MEMBER_CMP = PE_RE2_OP_MEMBER_CMP, OP_MEMBER_CALC = PE_RE2_OP_MEMBER_CALC,
    OP_MEMBER_CALC2 = PE_RE2_OP_MEMBER_CALC2, OP_WORK_COPY = PE_RE2_OP_WORK_COPY, OP_SCA_ID_SET = PE_RE2_OP_SCA_ID_SET, OP_PLC_RET = PE_RE2_OP_PLC_RET,
    OP_SPEED_SET = PE_RE2_OP_SPEED_SET, OP_ADD_SPEED = PE_RE2_OP_ADD_SPEED, OP_ADD_ASPEED = PE_RE2_OP_ADD_ASPEED, OP_OBJ_MODEL_SET = PE_RE2_OP_OBJ_MODEL_SET,
    OP_MOVIE_ON = PE_RE2_OP_MOVIE_ON, OP_SPLC_RET = PE_RE2_OP_SPLC_RET, OP_SPLC_SCE = PE_RE2_OP_SPLC_SCE, OP_SCE_RND = PE_RE2_OP_SCE_RND, OP_CUT_REPLACE = PE_RE2_OP_CUT_REPLACE,
    OP_AOT_SET_4P = PE_RE2_OP_AOT_SET_4P, OP_DOOR_AOT_SET_4P = PE_RE2_OP_DOOR_AOT_SET_4P, OP_ITEM_AOT_SET_4P = PE_RE2_OP_ITEM_AOT_SET_4P,
    OP_CUT_BE_SET = PE_RE2_OP_CUT_BE_SET, OP_ITEM_CMP = PE_RE2_OP_SCE_ITEM_CMP, OP_EM_POS_CK = PE_RE2_OP_SCE_EM_POS_CK, OP_POISON_CK = PE_RE2_OP_POISON_CK,
    OP_BREAK_POINT = PE_RE2_OP_BREAK_POINT, OP_WEAPON_CHG = PE_RE2_OP_WEAPON_CHG, OP_SE_VOL = PE_RE2_OP_SE_VOL, OP_FADE_SET = PE_RE2_OP_SCE_FADE_SET, OP_FADE_ADJUST = PE_RE2_OP_SCE_FADE_ADJUST, OP_SHAKE_ON = PE_RE2_OP_SCE_SHAKE_ON, OP_PLC_HEAL = PE_RE2_OP_PLC_HEAL, OP_POISON_CLR = PE_RE2_OP_POISON_CLR, OP_EVT_NEXT2 = PE_RE2_OP_EVT_NEXT2,
    OP_FLR_SET = PE_RE2_OP_FLR_SET, OP_SUPER_SET = PE_RE2_OP_SUPER_SET, OP_SUPER_RESET = PE_RE2_OP_SUPER_RESET, OP_SUPER_ON = PE_RE2_OP_SUPER_ON, OP_PARTS_SET = PE_RE2_OP_PARTS_SET,
    OP_RBJ_RESET = PE_RE2_OP_RBJ_RESET, OP_PLC_NECK = PE_RE2_OP_PLC_NECK, OP_KAGE_SET = PE_RE2_OP_KAGE_SET, OP_COL_CHG_SET = PE_RE2_OP_COL_CHG_SET, OP_PLC_GUN = PE_RE2_OP_PLC_GUN,
    OP_PLC_GUN_EFF = PE_RE2_OP_PLC_GUN_EFF, OP_LIGHT_POS_SET = PE_RE2_OP_LIGHT_POS_SET, OP_LIGHT_KIDO_SET = PE_RE2_OP_LIGHT_KIDO_SET, OP_LIGHT_COLOR_SET = PE_RE2_OP_LIGHT_COLOR_SET,
    OP_LIGHT_POS_SET2 = PE_RE2_OP_LIGHT_POS_SET2, OP_LIGHT_KIDO_SET2 = PE_RE2_OP_LIGHT_KIDO_SET2, OP_LIGHT_COLOR_SET2 = PE_RE2_OP_LIGHT_COLOR_SET2, OP_MIRROR_SET = PE_RE2_OP_MIRROR_SET,
    OP_SCR_MOVE = PE_RE2_OP_SCE_SCR_MOVE, OP_LINE_START = PE_RE2_OP_SCE_LINE_START, OP_LINE_MAIN = PE_RE2_OP_SCE_LINE_MAIN, OP_LINE_END = PE_RE2_OP_SCE_LINE_END,
    OP_DOOR_MODEL_SET = PE_RE2_OP_DOOR_MODEL_SET, OP_ESPR_CONTROL = PE_RE2_OP_SCE_ESPR_CONTROL, OP_ESPR_TASK = PE_RE2_OP_SCE_ESPR_TASK, OP_ESPR3D_ON = PE_RE2_OP_SCE_ESPR3D_ON,
    OP_ESPR3D_ON2 = PE_RE2_OP_SCE_ESPR3D_ON2, OP_VIB_SET0 = PE_RE2_OP_VIB_SET0, OP_VIB_SET1 = PE_RE2_OP_VIB_SET1, OP_VIB_FADE_SET = PE_RE2_OP_VIB_FADE_SET, OP_ST_MAP_HINT = PE_RE2_OP_ST_MAP_HINT,
};

#define SCRIPT_INIT 16                         /* RDT sections */
#define SCRIPT_MAIN 17

enum { FALSE_COND = 0, CONTINUE = 1, YIELD = 2 };

uint32_t pe_re_scd_skips[256];
uint32_t pe_re_scd_skip_forms[PE_RE_SKIP_FORMS];
uint32_t pe_re_scd_met[256];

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

typedef struct {
    const uint8_t *rdt;
    uint32_t size;
    const PeImpRoomLogic *logic;               /* the room's zones, for Water_ck */
    PeReFlags *flags;
    const PeReScdHost *host;
    PeReScdRun *run;
    int door;                                  /* a door file's script (DOOR.C): tasks 10-13 are run->task[0-3] */
} Vm;

/* SND.C Snd_se_stad: SE `se`'s 4-byte EDT entry (id_check, pan_prog, tone_pri, monopoly; all 0xFF for
 * none) names program pan_prog & 0x7F, tone tone_pri >> 4 and monopoly >> 5 more tones after it; each
 * tone's VagAtr in the VAB header (0x820 + program * 512 + tone * 32) holds its wave, one-based, at +22
 * (the importer's waveNN). Returns how many waves it wrote to `out`. */
unsigned pe_re_se_waves(const uint8_t *edt, uint32_t edt_len, unsigned se, const uint8_t *vh, uint32_t vh_len,
                        uint8_t out[8])
{
    PeReSeTone t[8];
    const unsigned n = pe_re_se_tones(edt, edt_len, se, vh, vh_len, t);
    for (unsigned k = 0; k < n; k++) out[k] = t[k].wave;
    return n;
}

/* VAB tone attributes (32 bytes each, 16 to a program): +2 volume, +4 centre note, +6 lowest note, +22 wave */
unsigned pe_re_se_tones(const uint8_t *edt, uint32_t edt_len, unsigned se, const uint8_t *vh, uint32_t vh_len,
                        PeReSeTone out[8])
{
    if (!edt || !vh || (se + 1) * 4 > edt_len || vh_len < 0x820 || memcmp(vh, "pBAV", 4)) return 0;
    const uint8_t *e = edt + se * 4;
    if (e[0] == 0xFF && e[1] == 0xFF && e[2] == 0xFF && e[3] == 0xFF) return 0;
    const unsigned program = e[1] & 0x7F, waves = pe_le16(vh + 22);
    unsigned tone = e[2] >> 4, n = 0;
    for (unsigned k = 0; k <= (unsigned)(e[3] >> 5) && tone < 16 && n < 8; k++, tone++) {
        const uint32_t at = 0x820 + program * 512 + tone * 32;
        if (at + 24 > vh_len) break;
        const unsigned wave = pe_le16(vh + at + 22);
        if (wave && wave <= waves) {
            const int semis = (int)vh[at + 6] - (int)vh[at + 4];
            out[n++] = (PeReSeTone){(uint8_t)wave, (uint8_t)(vh[at + 2] & 0x7F),
                                    (int8_t)(semis < -48 ? -48 : semis > 48 ? 48 : semis)};
        }
    }
    return n;
}

uint32_t pe_re_door_edt_len(const uint8_t *h, uint32_t n)
{
    if (!h || n < 16) return h ? n : 0;
    for (uint32_t at = 4; at <= 12; at += 4)
        if (pe_le32(h + at) == 16) return at;
    return 16;
}

PeReSeMap pe_re_se_map(const uint8_t *edt, uint32_t edt_len, unsigned se, const uint8_t *vh, uint32_t vh_len)
{
    if (!edt || (se + 1) * 4 > edt_len) return PE_RE_SE_EMPTY;
    const uint8_t *e = edt + se * 4;
    if (e[0] == 0xFF && e[1] == 0xFF && e[2] == 0xFF && e[3] == 0xFF) return PE_RE_SE_EMPTY;
    if (!vh || vh_len < 0x820 || memcmp(vh, "pBAV", 4)) return PE_RE_SE_BROKEN;
    const unsigned program = e[1] & 0x7F, waves = pe_le16(vh + 22);
    unsigned found = 0, missing = 0, tone = e[2] >> 4;
    for (unsigned k = 0; k <= (unsigned)(e[3] >> 5); k++, tone++) {   /* the same walk as pe_re_se_tones */
        const uint32_t at = 0x820 + program * 512 + tone * 32;
        const unsigned wave = tone < 16 && at + 24 <= vh_len ? pe_le16(vh + at + 22) : 0;
        if (wave && wave <= waves) found++;
        else missing++;
    }
    return !found ? PE_RE_SE_BROKEN : missing ? PE_RE_SE_PARTIAL : PE_RE_SE_OK;
}

/* the room's bank (2, ROOM.C's pEdt0 and pVh0: RDT sections 0 and 1) */
static unsigned room_se_tones(const Vm *vm, unsigned se, PeReSeTone out[8])
{
    uint32_t eo, el, vo, vl;
    if (pe_imp_rdt_section(vm->rdt, vm->size, 0, &eo, &el) || pe_imp_rdt_section(vm->rdt, vm->size, 1, &vo, &vl))
        return 0;
    return pe_re_se_tones(vm->rdt + eo, el, se, vm->rdt + vo, vl, out);
}

/* a cue for the host at the two sides' volumes Snd_se_call keys it with */
static void cue_tone(Vm *vm, uint8_t bank, uint8_t wave, unsigned left, unsigned right, int semis) {
    PeReScdRun *r = vm->run;
    if (r->sound_count >= sizeof r->sound_cues) return;
    r->sound_bank[r->sound_count] = bank;
    r->sound_left[r->sound_count] = (uint8_t)left, r->sound_right[r->sound_count] = (uint8_t)right;
    r->sound_semis[r->sound_count] = (int8_t)semis;
    r->sound_cues[r->sound_count++] = wave;
}

/* SND.C Snd_se_call: a flat sound (Snd_se_stad's low byte 0) at its tone's volume on both sides; a 3D one at
 * Snd_se_3D's volumes from the camera now shown, 10 louder for the weapon bank (1). Without the tables
 * or a camera, full on both sides. */
static void sound_sides(Vm *vm, unsigned bank, unsigned flag, const int32_t pos[3], unsigned tone_vol,
                        uint8_t *left, uint8_t *right) {
    if (!flag) { *left = *right = (uint8_t)tone_vol; return; }
    *left = *right = 0x7F;
    const PeReScdHost *h = vm->host;
    const PeReExeTables *t = h && h->exe_tables ? h->exe_tables(h->ctx) : NULL;
    int32_t eye[3], target[3];
    if (!t || !h->camera_view || !h->camera_view(h->ctx, eye, target)) return;
    pe_re_scd_sound_3d(t, h->collision ? h->collision(h->ctx) : NULL, eye, target, pos, flag, left, right);
    if (bank == 1) {
        *left = (uint8_t)(*left + 10 > 0x7F ? 0x7F : *left + 10);
        *right = (uint8_t)(*right + 10 > 0x7F ? 0x7F : *right + 10);
    }
}

/* procedure `proc` of script `script` (0 init, 1 main): where it starts in the room file, or 0 */
static uint32_t proc_start(const Vm *vm, int script, unsigned proc) {
    const uint32_t off = vm->run->sec[script], len = vm->run->len[script];
    if (!off || len < 2) return 0;
    const uint32_t count = pe_le16(vm->rdt + off) / 2;
    if (!count || count * 2 > len || proc >= count) return 0;
    const uint32_t a = pe_le16(vm->rdt + off + 2 * proc);
    return a < len ? off + a : 0;
}

/* work_set's object (WORK_TYPE_*: 1 player, 2 partner, 3 enemy n, 4 scene object n, 5 door n). Enemy n is
 * G.pEnemy[n + 2], so enemy -1 is the partner */
static int work_slot(unsigned kind, int n) {
    switch (kind) {
    case 1: return 0;
    case 2: return 1;
    case 3: return n >= -1 && n < 16 ? 2 + n : -1;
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

static const uint8_t k_dir[32][2] = {   /* Subpl_dir: k_turn as SPL_TBL.H's [row][1] */
    {0, 0x20}, {0, 0x58}, {0, 0x20}, {0, 0x58}, {0, 0x58}, {0, 0x50}, {0, 0x58}, {0, 0x58},
    {0, 0x58}, {0, 0x58}, {0, 0x20}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0x50},
    {0, 0x60}, {0, 0x60}, {0, 0x60}, {0, 0x60}, {0, 0x60}, {0, 0x60}, {0, 0x60}, {0, 0x60},
    {0, 0x60}, {0, 0x60}, {0, 0x60}, {0, 0x60}, {0, 0x60}, {0, 0x60}, {0, 0x58}, {0, 0x50}};
/* SPL_TBL.H's names for them (pe_re_scd.h), for RE2's Plc_dest (pe_re_sce.c); k_side is Subpl_ato */
const uint8_t (*const pe_re_subpl_walk)[2] = k_walk, (*const pe_re_subpl_run)[2] = k_run,
              (*const pe_re_subpl_back)[2] = k_back, (*const pe_re_subpl_ato)[2] = k_side,
              (*const pe_re_subpl_dir)[2] = k_dir;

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

static void task_start(PeReScdTask *t, uint32_t pc) {      /* Event_init */
    t->status = pc != 0;
    t->ifel[0] = -1, t->loop[0] = -1;
    t->sp = (int8_t)(t->sub * 8);                          /* pS_SP = Stack[Sub_ctr] */
    t->work = 0;
    memset(t->spd, 0, sizeof t->spd);
    t->pc = pc;
}

static PeReSce sce_of(Vm *vm, PeReSceHost *h, PeReEspHost *esp);
static void sce_skipped(void *ctx, unsigned code, unsigned form);
static void object_bursts_step(PeReScdRun *run);

static void exec_task(Vm *vm, unsigned level, unsigned proc) {   /* SCE0.C Event_exec (pe_re_sce.c) */
    PeReSceHost h;
    PeReEspHost esp;
    const PeReSce sce = sce_of(vm, &h, &esp);
    pe_re_sce_exec(&sce, level, proc);
}

static void live(Vm *vm, uint32_t at) {
    for (int i = 0; i < vm->run->nlive; i++) if (vm->run->live[i] == at) return;
    if (vm->run->nlive < PE_RE_LIVE_MAX) vm->run->live[vm->run->nlive++] = at;
}

/* SCE2.C Sce_em_set: the fields it gives a new work from its SCE_EM_SET_WORK record (the work cleared first) */
static void em_set_work(int16_t *w, const uint8_t *ins) {
    const int16_t x = pe_le16s(ins + 10), z = pe_le16s(ins + 14);
    w[PE_RE2_MEMBER_BE_FLAG0] = 1, w[PE_RE_MEMBER_ID] = ins[3], w[PE_RE_MEMBER_TYPE] = pe_le16s(ins + 4);
    w[PE_RE_MEMBER_NFLOOR] = ins[6], w[PE_RE2_MEMBER_GROUND] = (int16_t)(-1800 * ins[6]);
    w[PE_RE_MEMBER_POS_X] = x, w[PE_RE_MEMBER_POS_Y] = pe_le16s(ins + 12), w[PE_RE_MEMBER_POS_Z] = z;
    w[PE_RE_MEMBER_CDIR_Y] = pe_le16s(ins + 16);
    w[PE_RE2_MEMBER_SCA_OLD_X] = x, w[PE_RE2_MEMBER_SCA_OLD_Z] = z;
    w[PE_RE2_MEMBER_PARTS0_POS_Y] = 0x1000;
    w[PE_RE2_MEMBER_OFS_Y] = -0x5FA;                       /* Atd[0] */
    w[PE_RE2_MEMBER_AT_W] = 0x1C2, w[PE_RE2_MEMBER_AT_H] = 0x5FA, w[PE_RE2_MEMBER_AT_D] = 0x1C2;
}

/* Which model's sub banks a newly placed work plays, as SCE2.C's Sce_em_set picks them, and the room's
 * "model loaded last" moved on (PeReScdRun.em_last_*). Returns the Ids for sub bank 0 and 1 in `from`
 * (0: its own); clears Model_type's 0x80 when the kind differs, as the game does. The kind is
 * SCE0.C's Em_kind_search as it runs: its table walk stops after the first pair, so Id 0x10 is kind
 * 0x10 and every other Id 0x80. */
static void em_model_subs(PeReScdRun *r, unsigned id, uint8_t *model_type, uint8_t from[2]) {
    if (r->em_last_id && id == r->em_last_id) {            /* the same model again: all of it shared */
        for (int b = 0; b < 2; b++) from[b] = r->em_last_sub[b] == id ? 0 : r->em_last_sub[b];
        return;
    }
    const unsigned kind = id == 0x10 ? 0x10 : 0x80;
    if (kind != r->em_last_kind) *model_type &= 0x7F;
    const int borrow = (*model_type & 0x80) && r->em_last_id;
    for (int b = 0; b < 2; b++) {
        from[b] = borrow && r->em_last_sub[b] != id ? r->em_last_sub[b] : 0;
        r->em_last_sub[b] = (uint8_t)(from[b] ? from[b] : id);
    }
    r->em_last_id = (uint8_t)id, r->em_last_kind = (uint8_t)kind;
}

unsigned pe_re_scd_clip_model(const PeReScdRun *run, unsigned slot, unsigned bank) {
    if (!run || slot >= 16) return 0;
    const unsigned own = (uint8_t)run->works[2 + slot][PE_RE_MEMBER_ID];
    if (bank != PE_RE_CLIP_SUB0 && bank != PE_RE_CLIP_SUB1) return own;
    const unsigned from = run->em_sub_from[slot][bank - PE_RE_CLIP_SUB0];
    return from ? from : own;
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
    r->zone_nothing[id >> 3] &= (uint8_t)~(1u << (id & 7));   /* a new zone takes the id */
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

/* The arc tangent of slope / 4096 in 4096ths of a turn, rounded. RE2 takes it from libgte's catan,
 * Sony's table-driven version, which can land one unit apart from this. */
static long arc_tangent(int64_t slope) {
    return lround(atan((double)slope / 4096.0) * (2048.0 / 3.14159265358979323846));
}

int pe_re_scd_direction(int32_t bx, int32_t bz, int32_t tx, int32_t tz) {
    const int64_t dx = (int64_t)tx - bx, dz = (int64_t)tz - bz;
    if (!dx) return dz > 0 ? 0xC00 : 0x400;
    const int64_t slope = dz * 4096 / dx;                  /* C divides towards 0, as RE2's DIV does */
    return (int)(((dx < 0 ? 0x800 : 0x1000) - arc_tangent(slope)) & 0xFFF);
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

static uint32_t isqrt64(uint64_t v) {                  /* the whole part of the square root */
    uint64_t r = (uint64_t)sqrt((double)v);
    while (r * r > v) r--;
    while ((r + 1) * (r + 1) <= v) r++;
    return (uint32_t)r;
}

void pe_re_scd_sound_3d(const PeReExeTables *t, const PeRe2RoomCollision *room, const int32_t eye[3],
                        const int32_t target[3], const int32_t pos[3], unsigned flag, uint8_t *left, uint8_t *right) {
    *left = *right = 0x7F;
    if (!t || !t->have_sound) return;
    const uint64_t ax = (uint64_t)llabs((long long)eye[0] - pos[0]), ay = (uint64_t)llabs((long long)eye[1] - pos[1]),
                   az = (uint64_t)llabs((long long)eye[2] - pos[2]);
    const uint64_t flat = isqrt64(ax * ax + az * az);      /* the ground distance, squared again whole */
    uint32_t far = isqrt64(ay * ay + flat * flat) / 250;
    if (far > 0x7F) far = 0x7F;
    const int home = pe_re_scd_direction(0, 0, eye[0], eye[2]);
    const int to_sound = pe_re_scd_direction(eye[0], eye[2], pos[0], pos[2]) - home;
    const int to_view = pe_re_scd_direction(eye[0], eye[2], target[0], target[2]) - home;
    int dir = to_sound < to_view ? to_sound - (to_view - 0x1000) : to_sound - to_view;
    int l = 0x7F, r = 0x7F;
    if (dir != 0 && dir != 0x1000 && dir != 0x800) {
        const int right_far = (dir & 0x800) != 0;           /* the sound off the left: the right side drops */
        dir &= 0x7FF;
        if (dir & 0x400) dir = 0x800 - dir;
        const int quiet = t->lrvt[dir / 8];
        if (right_far) r = quiet; else l = quiet;
    }
    if (l > t->panvt[far]) l -= t->panvt[far];
    if (r > t->panvt[far]) r -= t->panvt[far];
    const int above[3] = {pos[0], pos[1] - 1500, pos[2]}, from[3] = {eye[0], eye[1], eye[2]};
    if (flag != 2 && line_blocked(room, from, above, 0x8400, 1)) l = l * 65 / 100, r = r * 65 / 100;
    *left = (uint8_t)(l > 0x7F ? 0x7F : l);
    *right = (uint8_t)(r > 0x7F ? 0x7F : r);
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

/* STAT_XA_VOICE: while a voice line plays, as the host's audio reports it; without audio (headless)
 * whatever the flag holds, so nothing waits on a voice that never plays */
static int voice_playing(const Vm *vm) {
    return vm->run->voice_managed ? vm->run->voice_busy != 0
                                  : pe_re_flag(vm->flags, PE_RE_FG_STATUS, PE_RE_STAT_XA_VOICE);
}

/* An item zone's object model, as the game treats it: once the item's flag is taken the model is
 * put away and its action byte cleared; otherwise the model takes the record's action byte, and
 * action bit 2 puts it away until the item is picked up. RE2 marks "put away" with Be_flg's top bit,
 * which RE-Play's work keeps as 0x8000 (its words hold Be_flg's low half), so a later Obj_model_set
 * still finds the object placed. The zone itself stays: the pickup checks the flag. */
static void item_model(Vm *vm, const uint8_t *ins, int four) {
    const unsigned model = ins[four ? 0x1C : 0x14], action = ins[four ? 0x1D : 0x15];
    const unsigned flag = pe_le16(ins + (four ? 0x1A : 0x12));
    const unsigned group = vm->flags->work[PE_RE_WORK_STAGE] >= 4 ? PE_RE_FG_ITEM2 : PE_RE_FG_ITEM;
    const int taken = pe_re_flag(vm->flags, group, flag);
    PeReScdRun *r = vm->run;
    /* taken when the command runs: the zone is Nothing from here on, whatever the flag does later; not
     * taken: an item zone until the player takes it, even if a script sets the flag after */
    if (taken) r->zone_nothing[ins[1] >> 3] |= (uint8_t)(1u << (ins[1] & 7));
    const int slot = work_slot(4, (int)model);
    if (slot < 0) return;
    if (taken) {
        r->works[slot][0] = (int16_t)0x8000;
        r->looks.item_action[model] = 0;
        return;
    }
    r->looks.item_action[model] = (uint8_t)action;
    if (action & 2) r->works[slot][0] = (int16_t)0x8000;
}

void pe_re_scd_take_item(PeReScdRun *run, unsigned zone_id, unsigned model) {
    if (!run) return;
    if (zone_id < 256) run->zone_nothing[zone_id >> 3] |= (uint8_t)(1u << (zone_id & 7));
    const int slot = work_slot(4, (int)model);
    if (slot < 0) return;
    run->works[slot][0] = (int16_t)0x8000;
    run->looks.item_action[model] = 0;
}

static int step(Vm *vm, PeReScdTask *t);

/* SCE1.C Aot_on calls the zone's handler (SCE_AT.C) inside the command: an event's task starts there,
 * a flag is set for the next command to read, the water surface is set. 1 when it acted; the rest
 * (doors, items, messages, saves, the screens) want the game, and the session acts on them after the
 * frame's scripts, as their handlers' effects take hold then in RE2 too. */
static void aot_stop(Vm *vm) {
    PeReLooks *lk = &vm->run->looks;
    if (!lk->aot_stopped) memcpy(lk->aot_stop_keep, vm->flags->bits[PE_RE_FG_STOP], sizeof lk->aot_stop_keep);
    lk->aot_stopped = 1;
    for (unsigned i = 0; i < 8; i++) pe_re_flag_set(vm->flags, PE_RE_FG_STOP, i, 1);   /* Stop_flg |= 0xFF000000 */
}

void pe_re_scd_aot_stops_release(PeReFlags *flags, PeReScdRun *run) {
    PeReLooks *lk = &run->looks;
    if (!lk->aot_stopped) return;
    memcpy(flags->bits[PE_RE_FG_STOP], lk->aot_stop_keep, sizeof lk->aot_stop_keep);
    lk->aot_stopped = 0;
}

static int aot_on_now(Vm *vm, unsigned id) {
    PeReZoneHit h;
    if (!vm->logic || pe_re_zone_by_id(vm->logic, vm->run, NULL, (uint8_t)id, &h)) return 0;
    switch (h.sce) {
    case PE_RE_ZONE_EVENT:                                 /* Sce_Event: unless Stop_flg 0x2000000 */
        if (!pe_re_flag(vm->flags, PE_RE_FG_STOP, PE_RE_STOP_EVENTS)) pe_re_sce_exec_now(pe_le16(h.data), h.data[3]);
        return 1;
    case PE_RE_ZONE_FLAG:                                  /* Sce_Flg_chg: group, bit (low byte), on or off */
        pe_re_flag_set(vm->flags, pe_le16(h.data), pe_le16(h.data + 2) & 0xFF, h.data[4] | h.data[5]);
        return 1;
    case PE_RE_ZONE_WATER:                                 /* Sce_Water */
        vm->run->player_water = pe_le16s(h.data);
        return 1;
    case PE_RE_ZONE_NOTHING: case PE_RE_ZONE_NORMAL:       /* Nothing, Sce_Normal: nothing to do */
        return 1;
    case PE_RE_ZONE_DOOR: {                                /* Sce_Door: a door that opens stops the game now */
        PeImpDoor d;
        if (h.from != PE_RE_FROM_DOOR || pe_imp_logic_door(vm->logic, h.index, &d)) return 0;
        if (!(d.lock_id & 0x80) || pe_re_flag(vm->flags, PE_RE_FG_KEY, d.lock_id & 0x3Fu)) aot_stop(vm);
        return 0;                                          /* the door itself after the frame */
    }
    case PE_RE_ZONE_SAVE:                                  /* Sce_Save: Stop_bak, then Stop_flg |= 0xFF000000 */
        aot_stop(vm);
        return 0;
    default: return 0;
    }
}

/* Whether object model `n` has a mesh in the room: its entry in the RDT's object model table (section 10,
 * nOmodel at header byte 2; 8 bytes each, the TIM's offset then the TMD's), where a TMD offset of 0 is
 * none, as Obj_model_set reads it. 1 when the room doesn't say (no table, or past its count). */
static int room_object_model(const Vm *vm, unsigned n) {
    uint32_t off, len;
    if (vm->size < 3 || n >= vm->rdt[2] || pe_imp_rdt_section(vm->rdt, vm->size, 10, &off, &len)) return 1;
    if ((uint64_t)off + 8u * n + 8 > vm->size) return 1;
    const uint8_t *e = vm->rdt + off + 8u * n + 4;
    return (e[0] | e[1] | e[2] | e[3]) != 0;
}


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

static void rot_of_matrix(const double r[3][3], int16_t out[3]);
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
    rot_of_matrix(r, out);
}

/* The angles RotMatrix (Rx * Ry * Rz) would build rotation `r` from */
static void rot_of_matrix(const double r[3][3], int16_t out[3]) {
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

/* A point `local` in the frame at `pos` turned by `rot` (Cdir x, y, z) */
static void on_frame(const int pos[3], const int16_t rot[3], const int local[3], int out[3]) {
    if (!rot[0] && !rot[2]) {
        const double yaw = rot[1] * (acos(-1.0) / 2048);
        out[0] = pos[0] + (int)lround(local[0] * cos(yaw) + local[2] * sin(yaw));
        out[1] = pos[1] + local[1];
        out[2] = pos[2] + (int)lround(local[2] * cos(yaw) - local[0] * sin(yaw));
        return;
    }
    double m[3][3];
    rot_matrix_3d(rot[0], rot[1], rot[2], m);
    for (int i = 0; i < 3; i++)
        out[i] = pos[i] + (int)lround(m[i][0] * local[0] + m[i][1] * local[1] + m[i][2] * local[2]);
}
static void on_parent(const PeReScdRun *r, int parent, const int local[3], int out[3]) {
    const int16_t *p = r->works[parent];
    const int pos[3] = {p[PE_RE_MEMBER_POS_X], p[PE_RE_MEMBER_POS_Y], p[PE_RE_MEMBER_POS_Z]};
    const int16_t rot[3] = {p[14], p[PE_RE_MEMBER_CDIR_Y], p[16]};
    on_frame(pos, rot, local, out);
}

/* ROOM.C Replace_rdt, as RE-Play's own steps: the room's moves now loaded go one by one against
 * Rbj_set_flg from its top bit (Flg bit 0 the first), each set bit dropping its move, the word moving
 * up one for every move looked at; the rest stay, in order */
static void rbj_reset(Vm *vm) {
    PeReLooks *lk = &vm->run->looks;
    lk->rbj_resets++;
    if (!lk->rbj_set) {
        uint32_t rdt_size = 0, off = 0, len = 0;
        const uint8_t *rdt = pe_imp_logic_section(vm->logic, PE_IMP_LOGIC_RDT0, NULL, &rdt_size);
        if (!rdt || pe_imp_rdt_section(rdt, rdt_size, 22, &off, &len) || len < 8) return;   /* no moves: nothing */
        const uint8_t *c = rdt + off + 4;
        const uint32_t count = c[0] | (uint32_t)c[1] << 8 | (uint32_t)c[2] << 16 | (uint32_t)c[3] << 24;
        lk->rbj_count = (uint8_t)(count < sizeof lk->rbj_kept ? count : sizeof lk->rbj_kept);
        for (unsigned i = 0; i < lk->rbj_count; i++) lk->rbj_kept[i] = (uint8_t)i;
        lk->rbj_set = 1;
    }
    const unsigned n = lk->rbj_count;
    unsigned kept = 0;
    for (unsigned i = 0; i < n; i++)
        if (!(i < 32 && pe_re_flag(vm->flags, PE_RE_FG_RBJ, i))) lk->rbj_kept[kept++] = lk->rbj_kept[i];
    lk->rbj_count = (uint8_t)kept;
    for (unsigned b = 0; b < 32; b++)                      /* Rbj_set_flg <<= n */
        pe_re_flag_set(vm->flags, PE_RE_FG_RBJ, b, b + n < 32 && pe_re_flag(vm->flags, PE_RE_FG_RBJ, b + n));
}

/* PLAYER.C Player_move's poison, as RE-Play's own steps, once a frame unless the game is stopped
 * (Stop_flg's top bit): while poisoned Poison_down counts down a byte, and the frame it was 0 it goes
 * back to 30 and a point of life goes, never the last. The host's own poison stands for RE2's hit. */
static void poison_step(PeReFlags *flags, const PeReScdHost *host) {
    int16_t *w = flags->work;
    const int host_poison = host && host->poisoned && host->poisoned(host->ctx);
    if (host_poison && !w[PE_RE_WORK_POISON])
        w[PE_RE_WORK_POISON] = (int16_t)PE_RE_POISON_HIT, w[PE_RE_WORK_POISON_DOWN] = 30;
    if (!w[PE_RE_WORK_POISON] || pe_re_flag(flags, PE_RE_FG_STOP, 0)) return;
    const uint8_t down = (uint8_t)w[PE_RE_WORK_POISON_DOWN];
    w[PE_RE_WORK_POISON_DOWN] = down ? (uint8_t)(down - 1) : 30;
    if (!down && !host_poison && host && host->lose_life) host->lose_life(host->ctx);
}

/* How many floor records the room has (RDT section 11's count), which Flr_set checks its number against */
static unsigned floor_records(const Vm *vm) {
    uint32_t rdt_size = 0, off = 0, len = 0;
    const uint8_t *rdt = pe_imp_logic_section(vm->logic, PE_IMP_LOGIC_RDT0, NULL, &rdt_size);
    return rdt && !pe_imp_rdt_section(rdt, rdt_size, 11, &off, &len) && len >= 2 ? pe_le16(rdt + off) : 0;
}

static int world_rot_at(const PeReScdRun *run, int work, int depth, int pos[3], int16_t rot[3]);
/* The frame work `child` on `parent` (Sup_val `val`) is placed in. RE2 hands the child the parent's
 * matrix: a body part's Workm when Sup_no names one (the host's, while it can say), a scene object's
 * Workm (0xC0), which is already on its own parent, else a person's or an enemy's M, its own place and
 * turn, whatever it rides on. */
static void parent_frame(const PeReScdRun *run, int child, unsigned val, int parent, int depth, int pos[3], int16_t rot[3]) {
    if (child >= 0 && (run->looks.super_part[child] & 0x80) && run->part_frame[child].known) {
        for (int k = 0; k < 3; k++) pos[k] = run->part_frame[child].pos[k], rot[k] = run->part_frame[child].rot[k];
        return;
    }
    if ((val & 0xC0) == 0xC0 && world_rot_at(run, parent, depth + 1, pos, rot)) return;
    const int16_t *p = run->works[parent];
    pos[0] = p[PE_RE_MEMBER_POS_X], pos[1] = p[PE_RE_MEMBER_POS_Y], pos[2] = p[PE_RE_MEMBER_POS_Z];
    rot[0] = p[14], rot[1] = p[PE_RE_MEMBER_CDIR_Y], rot[2] = p[16];
}

/* Part `part` of work `work`'s body from the host (part_matrix): its place and turn. 1 when known. */
static int host_part(const PeReScdRun *run, const PeReScdHost *host, int work, unsigned part, int32_t pos[3],
                     int16_t rot[3]) {
    int16_t m[3][3];
    int32_t t[3];
    const int known = host && host->part_matrix && work >= 0 ? host->part_matrix(host->ctx, (unsigned)work, part, m, t) : 0;
    if (known == 1) {
        double r[3][3];
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++) r[i][j] = m[i][j] / 4096.0;
        rot_of_matrix(r, rot);
    } else if (known == 2) {                               /* the place alone: the body's own turn */
        int body[3];
        if (!world_rot_at(run, work, 0, body, rot)) rot[0] = rot[1] = rot[2] = 0;
    } else {
        return 0;
    }
    for (int k = 0; k < 3; k++) pos[k] = t[k];
    return 1;
}

static void refresh_part(PeReScdRun *run, const PeReScdHost *host, int w) {
    const unsigned val = (unsigned)run->looks.super[w] & 0xFF, part = run->looks.super_part[w];
    run->part_frame[w].known = 0;
    if (!run->looks.super[w] || !(part & 0x80)) return;
    run->part_frame[w].known = (uint8_t)host_part(run, host, super_parent(val), part & 0x7F, run->part_frame[w].pos,
                                                  run->part_frame[w].rot);
}

void pe_re_scd_refresh_parts(PeReScdRun *run, const PeReScdHost *host) {
    for (int w = 0; run && w < PE_RE_WORKS; w++) refresh_part(run, host, w);
}

/* The look tables' actor index for a work, -1 for a scene object or a door */
static int look_actor(int work) { return work >= 0 && work < PE_RE_LOOK_ACTORS ? work : -1; }

/* EM_SUB.H NECK_FLG_*, as Plc_neck sets them */
enum { NECK_LOCK_YAW = 2, NECK_TARGET = 4, NECK_FIXED = 8, NECK_FREEZE_PITCH = 0x10, NECK_NOD = 0x20,
       NECK_SHAKE = 0x40, NECK_SCE = 0x80 };
#define NECK_EYE_HEIGHT 2600             /* feet to eyes of an RE person (y down), in room units */

/* A new work's neck (Sce_em_set's Neck_flg): nothing kept from the work it replaces; with `held`, the
 * body's yaw locked, the pitch frozen and the scene's turn speeds (`speed`, yaw in the low byte) */
static void new_neck(PeReScdRun *r, int work, int held, uint16_t speed) {
    const int a = look_actor(work);
    if (a < 0) return;
    memset(&r->looks.neck[a], 0, sizeof r->looks.neck[a]);
    if (held) r->looks.neck[a].set = 1, r->looks.neck[a].flags = NECK_LOCK_YAW | NECK_FREEZE_PITCH | NECK_SCE,
              r->looks.neck[a].attr = speed;
}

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

int pe_re_scd_human_joint(unsigned part) { return part < 32 ? body_joint(0x80 | part) : -1; }

/* ESP.C's effects (pe_re_esp.c) see the room through these; ctx is the Vm. */

static PeReEffectAudit *s_effect_audit;
static int s_effect_last = -1;                 /* the entry the call under way made, for esp_matrix */

void pe_re_scd_effect_audit(PeReEffectAudit *sink) { s_effect_audit = sink, s_effect_last = -1; }

static void effect_seen(const PeImpRoomLogic *logic, unsigned id, unsigned type, unsigned source, PeReEspMat mat) {
    PeReEffectAudit *a = s_effect_audit;
    if (!a) return;
    const PeReEffectSeen e = {(uint8_t)(logic ? logic->player : 0xFF), (uint8_t)(logic ? logic->stage : 0xFF),
                              (uint8_t)(logic ? logic->room : 0xFF), (uint8_t)id, (uint8_t)type, (uint8_t)source,
                              mat.kind, mat.no};
    for (unsigned i = 0; i < a->count; i++)
        if (!memcmp(&a->seen[i], &e, sizeof e)) { s_effect_last = (int)i; return; }
    if (a->count >= PE_RE_EFFECT_AUDIT_MAX) { a->lost++, s_effect_last = -1; return; }
    s_effect_last = (int)a->count;
    a->seen[a->count++] = e;
}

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
            if (spare == n || !vm->host || !vm->host->core_effect || vm->host->core_effect(vm->host->ctx, id, palette, &c)) {
                effect_seen(vm->logic, id, type, PE_RE_EFFECT_NO_ART, (PeReEspMat){0, 0});
                return -1;
            }
            k = spare;
            r->esp_common[k].used = 1, r->esp_common[k].id = (uint8_t)id, r->esp_common[k].palette = (uint8_t)palette;
            r->esp_common[k].effect = c;
        }
        a = r->esp_common[k].effect.sequence;
        tag = k + 1;
    }
    if (!a.frames || !a.frame_count) {
        effect_seen(vm->logic, id, type, PE_RE_EFFECT_NO_ART, (PeReEspMat){0, 0});
        return -1;
    }
    effect_seen(vm->logic, id, type, tag ? PE_RE_EFFECT_COMMON : PE_RE_EFFECT_ROOM, (PeReEspMat){0, 0});
    *out = (PeReEspData){a.frames, a.frame_count, a.moves, a.move_size, (uint16_t)pe_le16(a.frames - 4),
                         (uint16_t)pe_le16(a.frames - 2), (uint16_t)tag};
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
    if (slot < 0) {
        /* the call esp_data just recorded could not be placed */
        if (s_effect_audit && s_effect_last >= 0) {
            const PeReEffectSeen *last = &s_effect_audit->seen[s_effect_last];
            effect_seen(vm->logic, last->id, last->type, PE_RE_EFFECT_NO_PLACE, mat);
        }
        return -1;
    }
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
    const unsigned bank = code >> 24, se = (code >> 16) & 0xFF, flag = code & 0xFF;
    const int32_t at[3] = {pos ? pos[0] : 0, pos ? pos[1] : 0, pos ? pos[2] : 0};
    uint8_t l, r;
    if (bank == 2 || bank == 5) {
        PeReSeTone t[8];
        const unsigned nt = room_se_tones(vm, se, t);
        for (unsigned k = 0; k < nt; k++) {
            sound_sides(vm, bank, flag, at, t[k].vol, &l, &r);
            cue_tone(vm, PE_RE_SOUND_ROOM, t[k].wave, l, r, t[k].semis);
        }
        return;
    }
    uint8_t waves[8], cue = PE_RE_SOUND_ROOM;
    unsigned nw = 0;
    if ((bank == 1 || bank == 4) && vm->host && vm->host->bank_waves)
        nw = vm->host->bank_waves(vm->host->ctx, bank, se, waves, &cue);
    if (nw > 8) nw = 8;
    sound_sides(vm, bank, flag, at, 0x7F, &l, &r);          /* the host's banks don't give their tones' volume */
    for (unsigned k = 0; k < nw; k++) cue_tone(vm, cue, waves[k], l, r, 0);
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

/* G.Random, which EM_SUB.C Rnd steps: seeded once (MAIN.C 0xD2706CA4, kept to its 16 bits) and carried
 * from room to room in the effect pool, which the effects step as well. */
static uint16_t s_g_random = (uint16_t)0xD2706CA4u;

static int placement_roll(void *ctx) {
    Vm *vm = ctx;
    if (!vm->host || !vm->host->first_visit || !vm->host->first_visit(vm->host->ctx)) return -1;
    const int roll = pe_re_esp_rnd(&vm->run->esp);
    s_g_random = vm->run->esp.random;
    return roll;
}

/* The player back to the normal routine (Routine_0 1, the rest 0), as plc_ret and Poison_clr set it:
 * no scripted walk or clip, nothing held or waited on. */
static void release_player(PeReScdRun *r) {
    r->arrived[0] = 0;
    r->actor_stopped[0] = 0;
    r->player_dest.moving = 0;
    r->pl_motion[0] = (PeReSceneMotion){0};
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
    case 0x7a:                                             /* parts_bomb */
    case 0x7b: {                                           /* parts_down */
        /* SCE2.C: pSce->pWork->pSin_parts_ptr + part, on any work. The people and enemies have up to 32
         * parts; a scene object has its one embedded piece, whose drop OM.C never reads (nothing shows) */
        const unsigned part = ins[code == 0x7a ? 2 : 1];
        const int work = t->work;
        const int object = work >= PE_RE_OBJECT_WORK0 && work < PE_RE_OBJECT_WORK0 + PE_RE_OBJECT_WORKS;
        if (work < 0 || work >= PE_RE_WORKS || !vm->run->works[work][0] ||
            (work >= PE_RE_PART_WORKS && !object) || part >= (object ? 1u : (unsigned)PE_RE_ACTOR_PARTS)) {
            sce_skipped(vm, code, PE_RE_SKIP_PARTS);
            t->pc += n;
            return CONTINUE;
        }
        if (object && code == 0x7b) { t->pc += n; return CONTINUE; }
        PeRePartCommand *cmd = object ? &vm->run->object_burst[work - PE_RE_OBJECT_WORK0]
                                      : &vm->run->parts[work][part];
        if (object) vm->run->object_burst_frames[work - PE_RE_OBJECT_WORK0] = 0;
        const uint32_t seq = ++vm->run->part_cmd_seq;
        if (code == 0x7a) {
            *cmd = (PeRePartCommand){
                .seq = seq, .action = PE_RE_PART_BURST, .rgb = {ins[3], ins[4], ins[5]},
                .heading = pe_le16s(ins + 6), .speed = pe_le16s(ins + 8), .drag = pe_le16s(ins + 10),
                .vertical_speed = pe_le16s(ins + 12), .gravity = pe_le16s(ins + 14)
            };
        } else {
            *cmd = (PeRePartCommand){
                .seq = seq, .action = PE_RE_PART_FALL, .heading = pe_le16s(ins + 2), .speed = pe_le16s(ins + 4),
                .vertical_speed = pe_le16s(ins + 6), .gravity = (int8_t)ins[8],
                .spin = {pe_le16s(ins + 10), pe_le16s(ins + 12), pe_le16s(ins + 14)}
            };
        }
        t->pc += n;
        return CONTINUE;
    }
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
    default:
        sce_skipped(vm, code, PE_RE_SKIP_NO_HANDLER);
        t->pc += n;
        return CONTINUE;
    }
}

/* What pe_re_sce.c runs RE2's functions with: RE-Play's own handler for a command still here (step),
 * and the room as the rest of RE-Play sees it. */
static int sce_step(void *ctx, PeReScdTask *t) { return step(ctx, t); }
static int sce_voice(void *ctx) { return voice_playing(ctx); }
static int sce_talking(void *ctx) {                        /* Mess_flg & 0x80: from Message_on until it closes */
    const Vm *vm = ctx;
    if (!vm->host || !vm->host->talking) return 0;           /* nobody shows messages: each is read at once */
    if (vm->run->message >= 0 || vm->run->asking) return 1;   /* not shown yet, or waiting for its answer */
    return vm->host->talking(vm->host->ctx);
}
/* Get_matrix's work: one RE-Play places effects on (pe_re_scd_effects), the identity (0), an enemy (3)
 * or an object (4); an effect on any other isn't started (it counts as skipped) */
static int sce_matrix(void *ctx, unsigned kind, unsigned no) {
    (void)ctx;
    return esp_follows(kind & 0xFF, no & 0xFF) || kind == 0 || kind == 3 || kind == 4;
}
static void sce_skipped(void *ctx, unsigned code, unsigned form) {
    Vm *vm = ctx;
    code &= 0xFF;
    if (form >= PE_RE_SKIP_FORMS) form = PE_RE_SKIP_NO_HANDLER;
    if (!vm->run->skipped++) vm->run->first_skipped = (uint8_t)code;
    if (vm->run->skipped_by_op[code] < 0xFFFF) vm->run->skipped_by_op[code]++;
    if (vm->run->skipped_by_form[form] < 0xFFFF) vm->run->skipped_by_form[form]++;
    pe_re_scd_skips[code]++;
    pe_re_scd_skip_forms[form]++;
}

static void sce_rnd(void *ctx) { roll_random(((Vm *)ctx)->flags); }

/* Host storage for SCE1.C item objects and SCE2.C enemy work. */
static void sce_place(void *ctx, const uint8_t *ins, uint32_t at) {
    Vm *vm = ctx;
    if (*ins == PE_RE2_OP_ITEM_AOT_SET2) {
        zone_set(vm, ins[1], at);
        item_model(vm, ins, 0);
        return;
    }
    PeReScdRun *r = vm->run;
    int k = 0;
    while (k < r->nenemy && vm->rdt[r->enemy[k] + 2] != ins[2]) k++;
    if (k < PE_RE_ENEMIES_MAX) {
        r->enemy[k] = at;
        if (k == r->nenemy) r->nenemy++;
    }
    /* Em_no + 2 is the work (G.pEnemy): -1 is the partner's (Ada, Sherry, Ben...), 0 up the enemies' */
    const int slot = work_slot(3, (int8_t)ins[2]);
    if (slot == 1) {
        int16_t *w = r->works[1];
        memset(w, 0, sizeof r->works[1]);
        r->actor_stopped[1] = r->arrived[1] = 0;
        r->partner_dest = (PeReActorDestination){0}, r->pl_motion[1] = (PeReSceneMotion){0};
        r->partner_model_type = ins[8];
        uint8_t from[2];                               /* the partner is a model loaded in turn too */
        em_model_subs(r, ins[3], &r->partner_model_type, from);
        em_set_work(w, ins);
        /* SPL.C Spl_Init: Type 0x400 makes it the following partner (Routine_0 1, STAT_SUB_PLAYER on, its
         * life from Dummy[0]); else it's the scene's (Routine 4 / 6, Spl_sce06), and Ada, Sherry and
         * their other forms (0x41, 0x43, 0x45, 0x4F) take STAT_SUB_PLAYER off, but only in its first move
         * (partner_first_move): Claire's 4-0A places the scene's Sherry in one script, then asks whether
         * she has a partner in the next and places the one that follows. Either way it stands in
         * its idle loop (sub bank move 2) until its routine or a script moves it. */
        const int follows = (uint16_t)w[PE_RE_MEMBER_TYPE] & 0x400;
        w[PE_RE_MEMBER_ROUTINE0] = follows ? 1 : 4, w[PE_RE_MEMBER_ROUTINE1] = follows ? 0 : 6;
        if (follows) r->partner_flag = 1;
        else if (ins[3] == 0x41 || ins[3] == 0x43 || ins[3] == 0x45 || ins[3] == 0x4F)
            r->partner_flag = -1;
        r->partner_routine = r->partner_step = r->partner_life_u = 0;
        /* a new ENEMY_WORK: no Dest yet, and Root_ck_cnt is its work number (1) & 7, so her first
         * route frame already looks the route up (0 would wait out a whole count of 7) */
        r->partner_way_set = 0, r->partner_route_cnt = 1;
        r->pl_motion[1] = routine_clip(PE_RE_CLIP_SUB0, 2);
        memset(r->parts[1], 0, sizeof r->parts[1]);       /* a new ENEMY_WORK: every part on */
        /* Spl_Init (all but Id 0x4B): the head eased back to straight ahead at 0x60 a frame */
        new_neck(r, 1, ins[3] != 0x4B, 0x6060);
    } else if (slot >= 0) {                            /* SCE_EM_SET_WORK: id, type, floor, position, facing */
        int16_t *w = r->works[slot];
        memset(w, 0, sizeof r->works[slot]);
        ++r->em_generation[slot - 2];
        r->em_routine[slot - 2] = (PeReEnemyRoutine){0};
        r->em_hidden = (uint16_t)(r->em_hidden & ~(1u << (slot - 2)));
        r->em_part_hidden[slot - 2] = 0, r->em_reach[slot - 2] = 0;
        if (r->held_by == slot - 1) r->held_by = 0;       /* a new enemy here lets her go */
        r->em_dead[slot - 2] = r->em_busy[slot - 2] = 0;
        r->em_alerted[slot - 2] = 0;
        r->em_idle_ticks[slot - 2] = 0;
        r->em_ready[slot - 2] = 0;
        r->em_model_type[slot - 2] = ins[8];           /* SCE_EM_SET_WORK.Model_type (DOOR.H) */
        em_model_subs(r, ins[3], &r->em_model_type[slot - 2], r->em_sub_from[slot - 2]);
        r->em_routine[slot - 2] = (PeReEnemyRoutine){0};
        r->scene[slot - 2] = (PeReSceneMotion){0};
        r->enemy_dest[slot - 2] = (PeReActorDestination){0};
        memset(r->parts[slot], 0, sizeof r->parts[slot]);
        r->actor_stopped[slot] = r->arrived[slot] = 0;
        em_set_work(w, ins);
        /* a scene enemy (Type 0x4000) holds its head still until a script turns it; any other
         * starts with no neck turn of the work it replaces */
        new_neck(r, slot, (uint16_t)w[PE_RE_MEMBER_TYPE] & 0x4000, 0);
        if (pe_re_scene_kind(ins[3])) w[PE_RE_MEMBER_ROUTINE0] = ins[3] == 0x2c ? 1 : 2;
    }
}

static void sce_aot(void *ctx, unsigned id, uint32_t at) { zone_set((Vm *)ctx, (uint8_t)id, at); }

/* After RE2's own Plc_motion, Plc_dest, Plc_cnt, Plc_stop, Plc_ret, Splc_ret and Splc_sce have set the
 * work's fields (pe_re_sce.c), RE-Play's motion follows them: the clip a work plays, its walk to a
 * point, its stop. A motion RE-Play can't play is counted as skipped (the fields are still RE2's). */
static void sce_motion(void *ctx, const PeReSceMotion *m) {
    Vm *vm = ctx;
    PeReScdRun *r = vm->run;
    const int work = m->work;
    if (work < 0 || work >= PE_RE_WORKS) return;
    int16_t *w = r->works[work];
    const unsigned mode = (uint8_t)w[PE_RE_MEMBER_ROUTINE1];
    switch (m->code) {
    case PE_RE2_OP_PLC_MOTION: {                                  /* Spl_Scenario's clip: mode -> bank, Sce_flg -> loop and speed */
        const uint8_t rec[4] = { PE_RE2_OP_PLC_MOTION, (uint8_t)mode, m->move_no, (uint8_t)w[PE_RE_MEMBER_SCE_FLAGS] };
        if ((work == 0 || work == 1) && clip_mode_ok(mode)) {
            r->pl_motion[work] = scripted_clip(rec, 1);
            r->actor_stopped[work] = 0;
            r->arrived[work] = 0;
            if (work == 0) r->player_dest.moving = 0;      /* the clip replaces a walk (Routine_1) */
            else r->partner_dest = (PeReActorDestination){0};
            return;
        }
        /* the other modes only for people (0x40 up), whose scripted move clears Type bit 0x200 when it's
         * played (enemy_standins) */
        if (!enemy_work(work) || (mode && (uint16_t)w[PE_RE_MEMBER_ID] < 0x40) || !clip_mode_ok(mode)) {
            sce_skipped(vm, m->code, PE_RE_SKIP_MOTION);
            return;
        }
        r->scene[work - 2] = scripted_clip(rec, (uint16_t)w[PE_RE_MEMBER_ID] >= 0x40);
        r->actor_stopped[work] = 0;
        r->arrived[work] = 0;
        r->enemy_dest[work - 2] = (PeReActorDestination){0};
        return;
    }
    case PE_RE2_OP_PLC_CNT: {                                     /* Move_cnt: the clip's start frame */
        PeReSceneMotion *c = work < 2 ? &r->pl_motion[work] : enemy_work(work) ? &r->scene[work - 2] : NULL;
        if (!c || !c->direct) { sce_skipped(vm, m->code, PE_RE_SKIP_MOTION); return; }
        c->start_frame = m->move_cnt;
        c->elapsed = 0;
        return;
    }
    case PE_RE2_OP_PLC_STOP:                                      /* the routine word at 0x1404: held */
        r->actor_stopped[work] = (uint8_t)(w[PE_RE_MEMBER_ROUTINE0] == 4 && mode == 0x14 &&
                                           !w[PE_RE_MEMBER_ROUTINE1 + 1] && !w[PE_RE_MEMBER_ROUTINE1 + 2]);
        return;
    case PE_RE2_OP_PLC_DEST: {                                    /* a walk to Dest_x, Dest_z; Set_flg_no on arrival */
        const int16_t x = w[PE_RE_MEMBER_DEST_X], z = w[PE_RE_MEMBER_DEST_Z];
        const int partner = work == 1;
        const int scenario_turn = mode == PE_RE_DEST_TURN && (partner ||
            (enemy_work(work) && (uint16_t)w[PE_RE_MEMBER_ID] >= 0x40));
        if (work == 0 || scenario_turn || ((partner || enemy_work(work)) && walking_mode(mode))) {
            PeReActorDestination *dest = work == 0 ? &r->player_dest : partner ? &r->partner_dest : &r->enemy_dest[work - 2];
            PeReSceneMotion *clip = partner ? &r->pl_motion[1] : work ? &r->scene[work - 2] : NULL;
            *dest = (PeReActorDestination){.moving = 1, .owned = 1, .mode = (uint8_t)mode,
                                           .arrival = (uint16_t)(m->set_flg_no + 1), .x = x, .z = z};
            const int id = (uint16_t)w[PE_RE_MEMBER_ID];
            /* People (0x40 up), the partner and the player walk as RE2's scenario routine does (Subpl rows:
             * Id + 0x10 under 0x10, Id - 0x40 for people); zombies keep the shared step. */
            if (work == 0) retail_walk(dest, r->player_row ? r->player_row : -1);
            else if (id >= 0x40) retail_walk(dest, id - 0x40);
            else if (partner && id < 0x10) retail_walk(dest, id + 0x10);
            r->arrived[work] = 0;
            r->actor_stopped[work] = 0;
            if (clip && clip->direct) *clip = (PeReSceneMotion){0};
            if (clip && dest->retail) *clip = walk_clip(dest->mode);   /* Spl_sce04-09: the walk, or 07/08's back step */
            if (work == 0) r->pl_motion[0] = (PeReSceneMotion){0};
        } else if (work > 0) {
            /* RE-Play has no routine for this mode: the work is put at the point, and arrives */
            if (x || z) w[PE_RE_MEMBER_POS_X] = x, w[PE_RE_MEMBER_POS_Z] = z;
            r->arrived[work] = (uint16_t)(m->set_flg_no + 1);
        }
        return;
    }
    case PE_RE2_OP_PLC_RET:                                       /* back to normal: no more arrival flag */
        r->arrived[work] = 0;
        r->actor_stopped[work] = 0;
        if (work == 0) release_player(r);
        if (work == 1) {                                   /* Routine_0 1: Spl_Auto, which idles until it follows */
            r->partner_dest = (PeReActorDestination){0};
            r->partner_routine = r->partner_step = 0;
            r->pl_motion[1] = routine_clip(PE_RE_CLIP_SUB0, 2);
        }
        if (enemy_work(work)) {
            r->enemy_dest[work - 2] = (PeReActorDestination){0};
            if (r->scene[work - 2].direct) r->scene[work - 2] = (PeReSceneMotion){0};
        }
        return;
    case PE_RE2_OP_SPLC_RET: case PE_RE2_OP_SPLC_SCE:                    /* the partner stands in its idle loop until it moves */
        if (work == 1) {
            r->partner_routine = r->partner_step = 0;
            if (!r->pl_motion[1].active || r->pl_motion[1].routine)
                r->pl_motion[1] = routine_clip(PE_RE_CLIP_SUB0, 2);   /* Spl_sce06 / Aida_mv00 */
        }
        return;
    }
}

static int sce_room_object_model(void *ctx, unsigned slot) { return room_object_model(ctx, slot); }
static uint32_t sce_floor_records(void *ctx) { return floor_records(ctx); }
static int sce_aot_on_now(void *ctx, unsigned id) { return aot_on_now(ctx, id); }
static void sce_item_model(void *ctx, const uint8_t *ins, int four_point) { item_model(ctx, ins, four_point); }
static void sce_super_set(void *ctx, int work, uint8_t sup_flg, uint8_t part) {
    Vm *vm = ctx;
    const int parent = super_parent(sup_flg);
    const int on = parent >= 0 && parent != work;
    vm->run->looks.super[work] = on ? (int16_t)(0x100 | sup_flg) : 0;
    vm->run->looks.super_part[work] = on && (sup_flg & 0xC0) != 0xC0 && (part & 0x80) ? part : 0;
    if (part) refresh_part(vm->run, vm->host, work);
}
static void sce_super_on(void *ctx, int work, const uint8_t *ins) {
    Vm *vm = ctx;
    const int parent = super_parent(ins[2]);
    const int local[3] = {pe_le16s(ins + 4), pe_le16s(ins + 6), pe_le16s(ins + 8)};
    int place[3] = {local[0], local[1], local[2]}, ppos[3] = {0, 0, 0};
    int16_t prot[3] = {0, 0, 0};
    if (parent >= 0) {
        int32_t part_pos[3];
        if ((ins[2] & 0xC0) != 0xC0 && (ins[3] & 0x80) && host_part(vm->run, vm->host, parent, ins[3] & 0x7F, part_pos, prot))
            for (int k = 0; k < 3; k++) ppos[k] = part_pos[k];
        else
            parent_frame(vm->run, -1, ins[2], parent, 0, ppos, prot);
        on_frame(ppos, prot, local, place);
    }
    for (int k = 0; k < 3; k++) vm->run->works[work][PE_RE_MEMBER_POS_X + k] = (int16_t)place[k];
    double l[3][3], pm[3][3], d[3];
    rot_matrix_3d(pe_le16s(ins + 10), pe_le16s(ins + 12), pe_le16s(ins + 14), l);
    rot_matrix_3d(prot[0], prot[1], prot[2], pm);
    for (int i = 0; i < 3; i++) d[i] = 1000.0 * (pm[i][0] * l[0][0] + pm[i][1] * l[1][0] + pm[i][2] * l[2][0]);
    const long dx = lround(d[0]), dy = lround(d[1]), dz = lround(d[2]);
    const int yaw = rot_3d(dx, dz), pitch = rot_3d(lround(sqrt((double)(dx * dx + dz * dz))), -dy);
    vm->run->works[work][14] = 0;
    vm->run->works[work][PE_RE_MEMBER_CDIR_Y] = (int16_t)yaw;
    vm->run->works[work][16] = (int16_t)(((pitch - 0x400) & 0xFFF) + 0x400);
}
static void sce_rbj_reset(void *ctx) { rbj_reset(ctx); }
static int sce_line_blocked(void *ctx, unsigned a, unsigned b, uint16_t dist, uint8_t flg) {
    Vm *vm = ctx;
    const PeRe2RoomCollision *room = vm->host && vm->host->collision ? vm->host->collision(vm->host->ctx) : NULL;
    if (a >= 2 + PE_RE_ENEMIES_MAX || b >= 2 + PE_RE_ENEMIES_MAX) return 0;
    const int16_t *p = vm->run->works[a], *q = vm->run->works[b];
    const int pa[3] = {p[PE_RE_MEMBER_POS_X], p[PE_RE_MEMBER_POS_Y], p[PE_RE_MEMBER_POS_Z]};
    const int pb[3] = {q[PE_RE_MEMBER_POS_X], q[PE_RE_MEMBER_POS_Y], q[PE_RE_MEMBER_POS_Z]};
    return line_blocked(room, pa, pb, dist, flg);
}

static PeReSce sce_of(Vm *vm, PeReSceHost *h, PeReEspHost *esp) {
    *esp = esp_host(vm);
    *h = (PeReSceHost){vm, sce_step, sce_voice, sce_talking, sce_matrix, sce_skipped, esp,
                       vm->host ? vm->host->key : 0, vm->host ? vm->host->key_trg : 0, sce_rnd, sce_aot, sce_motion,
                       placement_roll, sce_place, vm->host, sce_room_object_model, sce_floor_records, sce_aot_on_now,
                       sce_item_model, sce_super_set, sce_super_on, sce_rbj_reset, sce_line_blocked};
    return (PeReSce){.script = vm->rdt, .size = vm->size, .cscd = vm->run->sec[1], .cscd_len = vm->run->len[1],
                     .door = vm->door, .run = vm->run, .flags = vm->flags, .host = h};
}

/* SCE0.C Sce_scheduler_main, or DOOR.C Door_scheduler_main in a door: every task in order, each until
 * it yields, as RE2's own text (pe_re_sce.c) */
static void schedule(Vm *vm) {
    PeReSceHost h;
    PeReEspHost esp;
    const PeReSce sce = sce_of(vm, &h, &esp);
    pe_re_sce_schedule(&sce);
}
static void color_init(PeReScdRun *run);
static void work_clr(PeReFlags *f) {                       /* Sce_work_clr */
    for (int i = PE_RE_WORK_F_ATARI; i <= PE_RE_WORK_GET_ID; i++) f->work[i] = -1;
    memset(f->bits[PE_RE_FG_USE], 0, sizeof f->bits[PE_RE_FG_USE]);
    memset(&f->bits[5][4], 0, 4);                          /* Room_flg[1]: script bits 32-63 */
}

static int setup(Vm *vm, const PeImpRoomLogic *l, PeReFlags *flags, const PeReScdHost *host, PeReScdRun *run) {
    uint32_t size = 0;
    if (!l || l->game != PE_IMP_RE2) return 0;
    const uint8_t *rdt = pe_imp_logic_section(l, PE_IMP_LOGIC_RDT0, NULL, &size);
    if (!rdt) return 0;
    vm->rdt = rdt, vm->size = size, vm->flags = flags, vm->host = host, vm->run = run;
    vm->logic = l;
    vm->door = 0;
    return 1;
}

float pe_re_scd_effect_gain(const PeReScdRun *run) {
    return run && run->se_scaled ? run->se_percent / 100.0f : 1.0f;
}

static PeReScdTrace s_trace;
void pe_re_scd_trace(PeReScdTrace fn) { s_trace = fn; }
/* The partner placed this frame moves for the first time once the scripts are done (GAME.C: Sce_scheduler, then
 * the enemies): Spl_Init's STAT_SUB_PLAYER */
static void partner_first_move(PeReFlags *flags, PeReScdRun *run) {
    if (run->partner_flag) pe_re_flag_set(flags, PE_RE_FG_STATUS, 3, run->partner_flag > 0);
    run->partner_flag = 0;
}

static void trace(const Vm *vm, PeReScdTracePoint at) {
    if (s_trace) s_trace(at, vm->rdt, vm->size, vm->flags, vm->host, vm->run, s_random_base);
}

void pe_re_scd_run(const PeImpRoomLogic *l, PeReFlags *flags, const PeReScdHost *host, PeReScdRun *out) {
    Vm vm;
    memset(out, 0, sizeof *out);
    pe_re_esp_init(&out->esp);
    out->esp.random = s_g_random;
    out->message = -1;
    out->camera = out->camera_old = out->cut_old = out->bg_camera = flags ? flags->work[PE_RE_WORK_CUT] : 0;
    /* Sce work initialization enables every group in each fixed camera. */
    for (unsigned camera = 0; camera < PE_RE_PRI_CAMERAS; camera++)
        memset(flags->bits[PE_RE_FG_PRI + camera], 0xff, 16);
    memset(flags->bits[PE_RE_FG_RBJ], 0, 4);               /* ROOM.C Set_room: Rbj_set_flg = 0 */
    if (!setup(&vm, l, flags, host, out)) return;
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
    trace(&vm, PE_RE_TRACE_ENTER);
    roll_random(flags);
    work_clr(flags);
    flags->work[PE_RE_WORK_DEF_EM_SET] = flags->work[PE_RE_WORK_DEF_AOT_SET] = -1;   /* Sce_work_clr_set */
    task_start(&out->task[0], proc_start(&vm, 0, 0));      /* Event_exec(0, 0) on the init script */
    out->task[0].proc = -1;
    task_start(&out->task[1], proc_start(&vm, 1, 0));      /* Event_exec(1, 0) on the main script */
    schedule(&vm);
    trace(&vm, PE_RE_TRACE_ENTERED);
    partner_first_move(flags, out);
    color_init(out);
    esp_move(&vm);
    out->cut_stale = 0;                                    /* GAME.C: Cut_check(1) after Set_room finds the */
}                                                          /* camera's switch zones again (Cut_change) */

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
            if (run->parts[2 + slot][p].action != PE_RE_PART_ATTACHED) { has_part_fx = 1; break; }
        const int destination_pose = (run->enemy_dest[slot].owned || has_part_fx) && !motion->active;
        const int field_pose = destination_pose ||
                               (motion->active && (motion->direct || motion->routine || (kind >= 0x10 && kind < 0x20)));
        if (!work[0] || run->em_dead[slot] || (!field_pose && !pe_re_scene_kind(kind))) continue;
        PeReSceneActor *actor = &out[count++];
        int wx = work[PE_RE_MEMBER_POS_X], wy = work[PE_RE_MEMBER_POS_Y], wz = work[PE_RE_MEMBER_POS_Z];
        int wrx = work[14], wry = work[PE_RE_MEMBER_CDIR_Y], wrz = work[16];
        pe_re_scd_world_rot(run, 2 + (int)slot, &wx, &wy, &wz, &wrx, &wry, &wrz);
        *actor = (PeReSceneActor){
            .slot = (uint8_t)slot, .kind = (uint8_t)kind, .move = motion->move,
            .frame = (uint16_t)(!motion->direct && motion->reverse ?
                               scene_frames(kind, motion->move) - 1 - motion->elapsed : motion->elapsed),
            .direct = motion->direct, .start_frame = motion->start_frame, .destination_pose = destination_pose,
            .room_clip = motion->direct && (motion->bank == PE_RE_CLIP_LEGACY ? (work[PE_RE_MEMBER_SCE_FLAGS] & 8) != 0 :
                                            motion->bank == PE_RE_CLIP_ROOM),
            .loop = motion->direct && motion->loop,
            /* a routine's clips play forward unless it runs one backwards (an enemy routine's Joint_move); 07/08
             * step back with clips of their own (SPL_SCE.C) */
            .reverse = motion->direct && (motion->routine ? motion->reverse : (work[PE_RE_MEMBER_SCE_FLAGS] & 0x80) != 0),
            .clip_bank = motion->direct ? motion->bank : PE_RE_CLIP_LEGACY,
            .clip_kind = (uint8_t)pe_re_scd_clip_model(run, slot, motion->direct ? motion->bank : PE_RE_CLIP_LEGACY),
            .own_from_player = (run->em_model_type[slot] & 0x40) != 0,
            .x = (int16_t)wx, .y = (int16_t)wy, .z = (int16_t)wz,
            .dir = (int16_t)wry, .dir_x = (int16_t)wrx, .dir_z = (int16_t)wrz,
            .field_pose = field_pose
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
        *actor = (PeReSceneActor){
            .slot = 0xFF, .kind = (uint8_t)pw[PE_RE_MEMBER_ID], .move = pm->move, .frame = pm->elapsed,
            .direct = pm->direct, .start_frame = pm->start_frame, .destination_pose = !pm->active,
            .room_clip = pm->direct && pm->bank == PE_RE_CLIP_ROOM, .loop = pm->direct && pm->loop,
            .reverse = pm->direct && !pm->routine && (pw[PE_RE_MEMBER_SCE_FLAGS] & 0x80) != 0,
            .clip_bank = pm->direct ? pm->bank : PE_RE_CLIP_LEGACY,
            .clip_kind = (uint8_t)pw[PE_RE_MEMBER_ID],
            .own_from_player = (run->partner_model_type & 0x40) != 0,
            .x = (int16_t)wx, .y = (int16_t)wy, .z = (int16_t)wz,
            .dir = (int16_t)wry, .dir_x = (int16_t)wrx, .dir_z = (int16_t)wrz,
            .field_pose = 1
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
        m->elapsed = r->move_cnt, m->reverse = 0;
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
/* A step in the model's frame turned by a facing into the room (RotMatrixY, ApplyMatrixSV). */
static void em_turn_xz(int facing, const int16_t in[3], int32_t out[3]) {
    const double a = (int16_t)facing * (acos(-1.0) / 2048.0);
    const int32_t c = (int32_t)lround(cos(a) * 4096), sn = (int32_t)lround(sin(a) * 4096);
    out[0] = (c * in[0] + sn * in[2]) >> 12, out[1] = in[1], out[2] = (c * in[2] - sn * in[0]) >> 12;
}
/* EM_SUB.C Add_speedXZ: the step turned by the body's facing (Cdir_y + muki; RotMatrix, ApplyMatrixSV). */
static void em_add_speed_xz(PeReScdRun *run, int slot, const int16_t spd[3], int muki) {
    int16_t *w = run->works[2 + slot];
    int32_t d[3];
    if (!spd[0] && !spd[2]) return;
    em_turn_xz(w[PE_RE_MEMBER_CDIR_Y] + muki, spd, d);
    w[PE_RE_MEMBER_POS_X] = (int16_t)(w[PE_RE_MEMBER_POS_X] + d[0]);
    w[PE_RE_MEMBER_POS_Z] = (int16_t)(w[PE_RE_MEMBER_POS_Z] + d[2]);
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
    run->cut_stale = 0;                                    /* Ccut_search finds the camera's switch zones again */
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
    int floor_y = (int16_t)(-1800 * w[PE_RE_MEMBER_NFLOOR]);
    if (room == 0x10b && slot == 0 && type == 0x4011) proc = 13;
    else if (room == 0x204 && slot == 1 && type == 0x4510) proc = 9;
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

/* A feeding zombie placed by the room (Type 8, outside a scenario routine): the field's stand-in loop,
 * flattened EM10/EM1F move 26 (kneeling feed). The scripted orders (Routine_0 8) are zombie_scenario's. */
static void zombie_scene(PeReScdRun *run, int slot) {
    int16_t *work = run->works[2 + slot];
    PeReSceneMotion *motion = &run->scene[slot];
    const PeReZombieMode mode = pe_re_zombie_mode(work[PE_RE_MEMBER_TYPE], work[PE_RE_MEMBER_ROUTINE0]);
    if (mode != PE_RE_ZOMBIE_FEEDING || run->em_dead[slot]) {
        *motion = (PeReSceneMotion){0};
        return;
    }
    if (!motion->active || motion->direct || motion->move != 26) *motion = (PeReSceneMotion){.active = 1, .move = 26};
    else motion->elapsed++;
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

/* The travel to frame Move_cnt of the routine's move (the same three words Spd_get reads), or 0. */
static int em_null_get(PeReScdRun *run, const PeReScdHost *host, int slot, unsigned bank, int16_t out[3]) {
    const PeReEnemyRoutine *r = &run->em_routine[slot];
    return host && host->clip_speed && host->clip_speed(host->ctx, (unsigned)slot, bank, r->move, r->move_cnt, out) == 1;
}
/* EM_SUB.C Set_base_pos: the base a move's travel is laid from, so that this frame stays where the body
 * stands now. Without the host's travel the base is where it stands. */
static void em_set_base(PeReScdRun *run, const PeReScdHost *host, int slot, unsigned bank) {
    int16_t *w = run->works[2 + slot], sv[3] = {0, 0, 0};
    int32_t d[3] = {0, 0, 0};
    if (em_null_get(run, host, slot, bank, sv)) em_turn_xz(w[PE_RE_MEMBER_CDIR_Y], sv, d);
    for (int k = 0; k < 3; k++) run->em_routine[slot].base[k] = (int16_t)(w[PE_RE_MEMBER_POS_X + k] - d[k]);
}
/* EM_SUB.C Null_pos_set: the body at its base plus the move's travel to this frame, turned by its facing
 * and `turn`. Without the host's travel it stays put. */
static void em_null_pos(PeReScdRun *run, const PeReScdHost *host, int slot, unsigned bank, int turn) {
    int16_t *w = run->works[2 + slot], sv[3];
    int32_t d[3];
    if (!em_null_get(run, host, slot, bank, sv)) return;
    em_turn_xz(w[PE_RE_MEMBER_CDIR_Y] + turn, sv, d);
    for (int k = 0; k < 3; k++) w[PE_RE_MEMBER_POS_X + k] = (int16_t)(run->em_routine[slot].base[k] + d[k]);
}
/* em_joint with the move played back to front (Joint_move's Late_flg high half), as the host draws it. */
static int em_joint_back(PeReScdRun *run, const PeReScdHost *host, int slot, unsigned bank, unsigned move, unsigned guess) {
    const int end = em_joint(run, host, slot, bank, move, guess);
    if (run->scene[slot].routine) run->scene[slot].reverse = 1;
    return end;
}
static void em_goto(int16_t *w, int x, int z, int step) {          /* EM_SUB.C Goto00 */
    int facing = w[PE_RE_MEMBER_CDIR_Y];
    turn_toward(&facing, heading_to(w[PE_RE_MEMBER_POS_X], w[PE_RE_MEMBER_POS_Z], x, z), step);
    w[PE_RE_MEMBER_CDIR_Y] = (int16_t)facing;
}

/* A zombie's scenario routine (Routine_0 8), RE-Play's own code for what EM10_S0.C's Em10_sce00-04 do,
 * on the zombie's sub bank 0 (the moves EM10.C hands its scenario routines) unless named. Routine_1 is
 * the script's order and Routine_2 the routine's step, both the work's own (a script restarts an order
 * by zeroing Routine_2). Moves count from the bank's start, as the game numbers them.
 * 0 stands: move 0, looping. 1 walks to Dest: its own walk (own bank; RE2 picks one of a few walks at
 *   random as the zombie starts, RE-Play its first), turning 0x24 a frame, carried by the move's travel.
 * 2 grabs the work in Sce_free3: move 10 toward it (travel read every other frame, the frames between
 *   moving a quarter as far sideways) until frame 17 or the move's end; then move 24 from a base the two
 *   share, and the victim, if an enemy work (a person), is handed this zombie's sub bank 1 and its
 *   Routine set to 4, 0x20 (taken_person). When move 24 ends: order 3 at step 2.
 * 3 feeds on it: move 21 backwards from a random early frame, turning toward it, then by turns a move
 *   of 18, 19 and 20 picked at random forwards, and one backwards from frame 3.
 * 4 falls dead: move 2 from frame 10; at its end Routine_0 7, the last frame held (RE2's dead routine,
 *   which fades the body, isn't followed).
 * Not done: the sounds, blood and part effects, and Be_flg/Damage_cnt bits these set. */
static void zombie_scenario(PeReScdRun *run, const PeReScdHost *host, int slot) {
    int16_t *w = run->works[2 + slot], *step = &w[PE_RE2_MEMBER_ROUTINE2];
    PeReEnemyRoutine *r = &run->em_routine[slot];
    const int target = w[PE_RE_MEMBER_SCE_FREE3];
    int16_t *t = target >= 0 && target < PE_RE_WORKS && target != 2 + slot && run->works[target][0] ?
                 run->works[target] : NULL;
    const unsigned sub0 = PE_RE_CLIP_SUB0;
    int16_t spd[3];
    if (run->em_dead[slot]) return;
    switch (w[PE_RE_MEMBER_ROUTINE1]) {
    case 0:
        if (!*step) em_set_move(r, sub0, 0, 0), *step = 1;
        em_joint(run, host, slot, sub0, 0, EM_GUESS_FRAMES);
        return;
    case 1:
        if (!*step) em_set_move(r, PE_RE_CLIP_OWN, 0, 0), *step = 1;
        em_goto(w, w[PE_RE_MEMBER_DEST_X], w[PE_RE_MEMBER_DEST_Z], 0x24);
        em_spd_get(run, host, slot, PE_RE_CLIP_OWN, r->move, spd);
        em_joint(run, host, slot, PE_RE_CLIP_OWN, r->move, EM_GUESS_FRAMES);
        em_add_speed_xz(run, slot, spd, 0);
        return;
    case 2:
        if (!t) return;
        switch (*step) {
        case 0:
            em_set_move(r, sub0, 10, 0), *step = 1;
            em_goto(w, t[PE_RE_MEMBER_POS_X], t[PE_RE_MEMBER_POS_Z], 0x400);
            r->timer = 0;
            /* fall through */
        case 1:
            if (++r->timer & 1) em_spd_get(run, host, slot, sub0, 10, r->spd);
            else r->spd[0] = (int16_t)(r->spd[0] >> 2);
            *step = (int16_t)(*step + em_joint(run, host, slot, sub0, 10, EM_GUESS_FRAMES));
            em_add_speed_xz(run, slot, r->spd, 0);
            if (r->move_cnt == 17) *step = 2;
            return;
        case 2:
            em_set_move(r, sub0, 24, 0), *step = 3;
            em_set_base(run, host, slot, sub0);
            if (target >= 2) {                             /* the victim takes the grab's moves */
                const int v = target - 2;
                const unsigned model = pe_re_scd_clip_model(run, (unsigned)slot, PE_RE_CLIP_SUB1);
                t[PE_RE_MEMBER_ROUTINE0] = 4, t[PE_RE_MEMBER_ROUTINE1] = 0x20;
                t[PE_RE2_MEMBER_ROUTINE2] = t[PE_RE2_MEMBER_ROUTINE3] = 0;
                run->em_routine[v] = (PeReEnemyRoutine){.routine = 0xFF, .move = 0xFF};
                memcpy(run->em_routine[v].base, r->base, sizeof r->base);
                run->em_sub_from[v][1] = (uint8_t)(model == (uint8_t)t[PE_RE_MEMBER_ID] ? 0 : model);
                run->enemy_dest[v] = (PeReActorDestination){0};   /* its pose stays till its routine runs */
                run->actor_stopped[target] = 0;
            }
            /* fall through */
        case 3:
            em_null_pos(run, host, slot, sub0, 0);
            *step = (int16_t)(*step + em_joint(run, host, slot, sub0, 24, EM_GUESS_FRAMES));
            return;
        default:
            w[PE_RE_MEMBER_ROUTINE0] = 8, w[PE_RE_MEMBER_ROUTINE1] = 3, *step = 2;
            return;
        }
    case 3: {
        const unsigned roll = pe_re_esp_rnd(&run->esp) & 7, feed = 18 + roll % 3;
        switch (*step) {
        case 0:
            *step = 1;
            em_set_move(r, sub0, 21, roll);
            /* fall through */
        case 1:
            if (t) em_goto(w, t[PE_RE_MEMBER_POS_X], t[PE_RE_MEMBER_POS_Z], 0x10);
            *step = (int16_t)(*step + em_joint_back(run, host, slot, sub0, r->move, EM_GUESS_FRAMES));
            return;
        case 2:
            *step = 3;
            em_set_move(r, sub0, feed, 0);
            /* fall through */
        case 3:
            *step = (int16_t)(*step + em_joint(run, host, slot, sub0, r->move, EM_GUESS_FRAMES));
            return;
        default:
            em_set_move(r, sub0, feed, 3), *step = 1;
            return;
        }
    }
    case 4:
        switch (*step) {
        case 0:
            em_set_move(r, sub0, 2, 10), *step = 1;
            new_neck(run, 2 + slot, 0, 0);
            /* fall through */
        case 1:
            *step = (int16_t)(*step + em_joint(run, host, slot, sub0, 2, EM_GUESS_FRAMES));
            return;
        default:
            w[PE_RE_MEMBER_ROUTINE0] = 7, w[PE_RE_MEMBER_ROUTINE1] = 0, *step = 0;
            return;
        }
    default:
        return;
    }
}

/* A person a zombie grabbed (Routine 4, 0x20): RE-Play's own code for what SPL_SCE.C's Spl_sce20 does.
 * It plays move 13 of the sub bank 1 the grabber handed it, head straight, laid from the base the two
 * share by the move's travel turned half a turn from its facing; at the move's end it holds the last
 * frame. Not done: its blood effects and the darkening of its parts near the end. */
static void taken_person(PeReScdRun *run, const PeReScdHost *host, int slot) {
    int16_t *w = run->works[2 + slot], *step = &w[PE_RE2_MEMBER_ROUTINE2];
    PeReEnemyRoutine *r = &run->em_routine[slot];
    if (run->em_dead[slot] || *step > 1 || *step < 0) return;
    if (!*step) {
        em_set_move(r, PE_RE_CLIP_SUB1, 13, 0), *step = 1;
        run->scene[slot] = (PeReSceneMotion){0};           /* the routine's clip replaces a script's */
        new_neck(run, 2 + slot, 0, 0);
    }
    em_null_pos(run, host, slot, PE_RE_CLIP_SUB1, 0x800);
    *step = (int16_t)(*step + em_joint(run, host, slot, PE_RE_CLIP_SUB1, 13, EM_GUESS_LONG * 2));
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
    const unsigned n = pe_le16(rdt + off);
    if (!n || n > PE_RE_ROUTE_AREAS || 4u + 12u * n > len) return 0;
    out->n = n;
    for (unsigned i = 0; i < n; i++) {
        const uint8_t *e = rdt + off + 4 + 12 * i;
        out->a[i] = (RouteArea){pe_le16s(e), pe_le16s(e + 2), pe_le16s(e + 4), pe_le16s(e + 6), (uint16_t)pe_le16(e + 10)};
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
        /* Claire 2-1B proc 33 can order the partner work before its model
         * is active. Proc 44 waits for that walk's arrival bit. */
        if (!dest->moving || run->actor_stopped[wn]) continue;
        if (!partner && (!work[0] || run->em_dead[slot])) continue;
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

/* Enemies that come at the player through the room (pe_re_reach.h): the wall arms, zombies climbing in
 * through a window, zombies reaching through one. RE-Play's own code, written to how RE2's EM2D and
 * EM10 behave; each game's kinds and numbers are its rules there. */

/* EM_SUB.C Goto00_ck / Goto01_ck: this frame's turn toward `dir`, or 0 once the facing is within twice
 * `step` of it. */
static int turn_by(int facing, int dir, int step) {
    const unsigned err = (unsigned)(step + dir - facing) & 0xFFFu;
    if ((int)err < 2 * step) return 0;
    return err > 0x800 ? -step : step;
}

/* a sound from the enemy's own bank, for the caller */
static void em_sound(PeReScdRun *run, int bank, unsigned se) {
    if (bank < 0 || bank > 0xFF || run->em_se_count >= sizeof run->em_se / sizeof *run->em_se) return;
    run->em_se[run->em_se_count].bank = (uint8_t)bank, run->em_se[run->em_se_count].se = (uint8_t)se;
    run->em_se_count++;
}

static void em_show(PeReScdRun *run, int slot, int on) {
    if (on) run->em_hidden = (uint16_t)(run->em_hidden & ~(1u << slot));
    else run->em_hidden = (uint16_t)(run->em_hidden | (1u << slot));
}

/* One frame forward along the facing, and up or down (EM_SUB.C Add_speedXYZ's straight case). */
static void fly_step(int16_t *w, int forward, int up) {
    const double yaw = w[PE_RE_MEMBER_CDIR_Y] * (acos(-1.0) / 2048.0);
    w[PE_RE_MEMBER_POS_X] = (int16_t)(w[PE_RE_MEMBER_POS_X] + lround(forward * cos(yaw)));
    w[PE_RE_MEMBER_POS_Z] = (int16_t)(w[PE_RE_MEMBER_POS_Z] - lround(forward * sin(yaw)));
    w[PE_RE_MEMBER_POS_Y] = (int16_t)(w[PE_RE_MEMBER_POS_Y] + up);
}
/* The scene's own way in for a flyer (PeReFlyInRule). 1 while the scene has it; 0 once it is free (or
 * was never placed for one), when it flies as any of its kind, awake. */
static int fly_in(PeReScdRun *run, const PeReScdHost *host, int slot, const PeReFlyInRule *a) {
    int16_t *w = run->works[2 + slot];
    PeReEnemyRoutine *r = &run->em_routine[slot];
    int16_t *f0 = &w[PE_RE_MEMBER_SCE_FREE0];
    if (!r->routine) {
        const unsigned form = (unsigned)w[PE_RE_MEMBER_TYPE] & a->form_mask;
        if (!((uint16_t)w[PE_RE_MEMBER_TYPE] & a->held) ||
            (form != a->perch_form && form != a->rush_form && form != a->crash_form)) {
            r->routine = 0xFF;
            return 0;
        }
        r->routine = (uint8_t)(1 + form), r->step = 0, r->timer = 0, r->move = 0xFF;
    }
    if (r->routine == 0xFF) return 0;
    const unsigned form = r->routine - 1u;
    if (form == a->perch_form) {
        em_joint(run, host, slot, a->bank, a->perch_move, EM_GUESS_FRAMES);
        if (!((uint16_t)*f0 & a->perch_release)) return 1;
        *f0 = 0;
    } else if (form == a->rush_form) {
        switch (r->step) {
        case 0:
            em_joint(run, host, slot, a->bank, a->perch_move, EM_GUESS_FRAMES);
            if (!((uint16_t)*f0 & a->rush_release)) return 1;
            *f0 = 0, r->step = 1, r->timer = a->rush_frames[0], r->move_cnt = 0;
            em_sound(run, a->sound_bank, a->se_wing);
            /* fall through */
        case 1: case 2: {
            const int16_t *p = a->rush_point[r->step - 1];
            int dir = w[PE_RE_MEMBER_CDIR_Y];
            turn_toward(&dir, heading_to(w[PE_RE_MEMBER_POS_X], w[PE_RE_MEMBER_POS_Z], p[0], p[1]), a->rush_turn);
            w[PE_RE_MEMBER_CDIR_Y] = (int16_t)dir;
            fly_step(w, a->rush_speed, a->rush_climb);
            em_joint(run, host, slot, a->bank, a->fly_move, EM_GUESS_FRAMES);
            if (--r->timer) return 1;
            if (r->step == 1) {
                r->step = 2, r->timer = a->rush_frames[1];
                em_sound(run, a->sound_bank, a->se_wing);
                return 1;
            }
            break;
        }
        }
    } else {
        switch (r->step) {
        case 0:
            em_show(run, slot, 0);
            if (!((uint16_t)*f0 & a->crash_release)) return 1;
            *f0 = 0, r->step = 1, r->timer = a->crash_frames, r->move_cnt = 0;
            r->spd[0] = a->crash_speed;
            em_show(run, slot, 1);
            /* fall through */
        default:
            fly_step(w, r->spd[0], 0);
            r->spd[0] = (int16_t)(r->spd[0] - a->crash_slow);
            em_joint(run, host, slot, a->bank, a->fly_move, EM_GUESS_FRAMES);
            if (--r->timer) return 1;
            break;
        }
    }
    w[PE_RE_MEMBER_TYPE] = (int16_t)((uint16_t)w[PE_RE_MEMBER_TYPE] & ~a->held);
    run->em_alerted[slot] = 1;
    em_routine_end(run, slot);
    return 0;
}

/* Where the arm's hand is now (its part's place as the host draws it), else taken as `hand_ahead` in
 * front of the body. */
static void arm_hand(const PeReScdRun *run, const PeReScdHost *host, int slot, const PeReWallArmRule *a,
                     int32_t *hx, int32_t *hz) {
    const int16_t *w = run->works[2 + slot];
    const unsigned side = ((unsigned)w[PE_RE_MEMBER_TYPE] & a->side_bit) ? 1u : 0u;
    int16_t m[3][3];
    int32_t t[3];
    if (host && host->part_matrix &&
        host->part_matrix(host->ctx, (unsigned)(2 + slot), (unsigned)(a->arm_part[side] + a->hand), m, t) > 0) {
        *hx = t[0], *hz = t[2];
        return;
    }
    const int16_t ahead[3] = {a->hand_ahead, 0, 0};
    int32_t d[3];
    em_turn_xz(w[PE_RE_MEMBER_CDIR_Y], ahead, d);
    *hx = w[PE_RE_MEMBER_POS_X] + d[0], *hz = w[PE_RE_MEMBER_POS_Z] + d[2];
}

enum { ARM_IN = 1, ARM_REACH, ARM_SWING, ARM_HOLD, ARM_PULL, ARM_WAIT, ARM_GONE };

static void arm_go(PeReEnemyRoutine *r, unsigned routine) {
    r->routine = (uint8_t)routine, r->step = 0;
}

/* coming out: its sound from the second time on, at most once in se_out_gap frames among all of them */
static void arm_out(PeReScdRun *run, int slot, const PeReWallArmRule *a) {
    em_show(run, slot, 1);
    if (!run->em_home[slot].out_before) { run->em_home[slot].out_before = 1; return; }
    if (run->out_se_gap) return;
    em_sound(run, a->sound_bank, a->se_out);
    run->out_se_gap = a->se_out_gap;
}

static void arm_home(PeReScdRun *run, int slot) {
    int16_t *w = run->works[2 + slot];
    w[PE_RE_MEMBER_POS_X] = run->em_home[slot].x, w[PE_RE_MEMBER_POS_Z] = run->em_home[slot].z;
}

static void wall_arm(PeReScdRun *run, const PeReScdHost *host, int slot, const PeReWallArmRule *a) {
    int16_t *w = run->works[2 + slot];
    PeReEnemyRoutine *r = &run->em_routine[slot];
    const int16_t *pl = run->works[0];
    if (run->em_dead[slot]) {                              /* beaten: gone into its wall */
        em_show(run, slot, 0);
        if (run->held_by == slot + 1) run->held_by = 0;
        return;
    }
    if (!r->routine) {                                     /* as it's placed: hidden in the wall */
        const unsigned side = ((unsigned)w[PE_RE_MEMBER_TYPE] & a->side_bit) ? 1u : 0u;
        *r = (PeReEnemyRoutine){.routine = ARM_IN, .move = 0xFF};
        r->timer = (uint8_t)(pe_re_esp_rnd(&run->esp) & a->wait_mask);
        run->em_home[slot].x = w[PE_RE_MEMBER_POS_X], run->em_home[slot].z = w[PE_RE_MEMBER_POS_Z];
        run->em_home[slot].dir = w[PE_RE_MEMBER_CDIR_Y], run->em_home[slot].out_before = 0;
        run->em_part_hidden[slot] = a->arm_parts >= 32 ? 0 :
            (((1u << a->arm_parts) - 1u) << a->arm_part[side ^ 1u]);
        em_show(run, slot, 0);
        run->hold_cooldown = 0, run->out_se_gap = 0;   /* each arm's start clears the room's two counts */
    }
    if (w[PE_RE_MEMBER_TYPE] & 0x10) {                    /* the arm with type bit 0x10 counts them down */
        if (run->hold_cooldown) run->hold_cooldown--;
        if (run->out_se_gap) run->out_se_gap--;
    }
    const double near = hypot((double)pl[PE_RE_MEMBER_POS_X] - w[PE_RE_MEMBER_POS_X],
                              (double)pl[PE_RE_MEMBER_POS_Z] - w[PE_RE_MEMBER_POS_Z]);
    int32_t hx, hz;
    /* what sends it on, before this frame's step */
    switch (r->routine) {
    case ARM_IN: {
        const int wide = turn_by(w[PE_RE_MEMBER_CDIR_Y],
                                 pe_re_scd_direction(w[PE_RE_MEMBER_POS_X], w[PE_RE_MEMBER_POS_Z],
                                                     pl[PE_RE_MEMBER_POS_X], pl[PE_RE_MEMBER_POS_Z]), a->out_arc);
        const int narrow = turn_by(w[PE_RE_MEMBER_CDIR_Y],
                                   pe_re_scd_direction(w[PE_RE_MEMBER_POS_X], w[PE_RE_MEMBER_POS_Z],
                                                       pl[PE_RE_MEMBER_POS_X], pl[PE_RE_MEMBER_POS_Z]), a->burst_arc);
        if (near < a->out_range && !wide && r->step >= 2) {
            arm_go(r, ARM_REACH);
            arm_out(run, slot, a);
            arm_home(run, slot);
        } else if (near < a->burst_range && !narrow && r->step == 2) {
            r->step = 3;
            em_set_move(r, a->bank, a->burst_move, 0);     /* the move from its start, now with travel */
            arm_out(run, slot, a);
        }
        break;
    }
    case ARM_REACH:
        arm_hand(run, host, slot, a, &hx, &hz);
        if (hypot((double)pl[PE_RE_MEMBER_POS_X] - hx, (double)pl[PE_RE_MEMBER_POS_Z] - hz) < a->swing_range)
            arm_go(r, ARM_SWING);
        break;
    case ARM_SWING:
        arm_hand(run, host, slot, a, &hx, &hz);
        if (hypot((double)pl[PE_RE_MEMBER_POS_X] - hx, (double)pl[PE_RE_MEMBER_POS_Z] - hz) < a->grab_range &&
            r->move_cnt >= a->grab_frame && !run->hold_cooldown) {
            if (!run->held_by) arm_go(r, ARM_HOLD), run->held_by = (uint8_t)(slot + 1);
            else arm_go(r, ARM_WAIT);                     /* another has her: it waits */
        }
        break;
    default: break;
    }
    /* this frame's step */
    switch (r->routine) {
    case ARM_IN:
        switch (r->step) {
        case 0: {
            em_set_move(r, a->bank, a->burst_move, 0);
            em_joint(run, host, slot, a->bank, a->burst_move, EM_GUESS_FRAMES);
            r->step = 1;
            w[PE_RE_MEMBER_CDIR_Y] = run->em_home[slot].dir;
            arm_home(run, slot);
            const int16_t back[3] = {a->inset, 0, 0};
            em_add_speed_xz(run, slot, back, 0x800);
        }   /* fall through */
        case 1:
            if (r->timer-- == 0) r->step = 2;
            return;
        case 3:
            if (em_joint(run, host, slot, a->bank, a->burst_move, EM_GUESS_FRAMES)) {
                arm_go(r, ARM_REACH);
                arm_home(run, slot);
                return;
            }
            if (r->move_cnt < a->burst_steps) {
                const int16_t on[3] = {a->burst_step, 0, 0};
                em_add_speed_xz(run, slot, on, 0);
            }
            return;
        default: return;                                   /* 2: waiting for her */
        }
    case ARM_REACH:
        if (!r->step) {
            em_set_move(r, a->bank, a->reach_move[pe_re_esp_rnd(&run->esp) & 1], 0);
            r->step = 1;
            r->timer = (uint8_t)((pe_re_esp_rnd(&run->esp) & a->reach_mask) + a->reach_min);
            if (pe_re_esp_rnd(&run->esp) & 1) em_sound(run, a->sound_bank, a->se_reach[pe_re_esp_rnd(&run->esp) & 1]);
        }
        {   /* turned toward her, but no further from its wall's own facing than reach_limit either side */
            int dir = w[PE_RE_MEMBER_CDIR_Y] +
                      turn_by(w[PE_RE_MEMBER_CDIR_Y],
                              pe_re_scd_direction(w[PE_RE_MEMBER_POS_X], w[PE_RE_MEMBER_POS_Z],
                                                  pl[PE_RE_MEMBER_POS_X], pl[PE_RE_MEMBER_POS_Z]), a->reach_turn);
            const int home = run->em_home[slot].dir;
            if (dir > home + a->reach_limit) dir = home + a->reach_limit;
            if (dir < home - a->reach_limit) dir = home - a->reach_limit;
            w[PE_RE_MEMBER_CDIR_Y] = (int16_t)dir;
        }
        em_joint(run, host, slot, a->bank, r->move, EM_GUESS_FRAMES);
        if (r->timer-- == 0) arm_go(r, ARM_PULL);
        return;
    case ARM_SWING:
        switch (r->step) {
        case 0: em_set_move(r, a->bank, a->swing_move, 0); r->step = 1; /* fall through */
        case 1: {
            int dir = w[PE_RE_MEMBER_CDIR_Y];
            turn_toward(&dir, pe_re_scd_direction(w[PE_RE_MEMBER_POS_X], w[PE_RE_MEMBER_POS_Z],
                                                  pl[PE_RE_MEMBER_POS_X], pl[PE_RE_MEMBER_POS_Z]), a->swing_turn);
            w[PE_RE_MEMBER_CDIR_Y] = (int16_t)dir;
            r->step = (uint8_t)(r->step + em_joint(run, host, slot, a->bank, a->swing_move, EM_GUESS_FRAMES));
            return;
        }
        default: arm_go(r, ARM_PULL); return;
        }
    case ARM_HOLD:
        switch (r->step) {
        case 0: {                                          /* she's taken to the hand and held */
            em_set_move(r, a->bank, a->hold_move, 0);
            r->step = 1;
            arm_hand(run, host, slot, a, &hx, &hz);
            int16_t *me = run->works[0];
            me[PE_RE_MEMBER_POS_X] = (int16_t)hx, me[PE_RE_MEMBER_POS_Z] = (int16_t)hz;
            run->player_set = 1;
            run->held_by = (uint8_t)(slot + 1);
            pe_re_scd_vibrate(run, 0, 4, 0);
            pe_re_scd_vibrate(run, 1, 4, 0xFA);
            run->hold_left = a->hold_time;
            return;
        }
        case 1: {
            if (!r->move_cnt) {                            /* each time the move starts over */
                pe_re_scd_vibrate(run, 0, 2, 0);
                pe_re_scd_vibrate(run, 1, 2, 0xFA);
                em_sound(run, a->sound_bank, a->se_hold[pe_re_esp_rnd(&run->esp) & 1]);
            }
            em_joint(run, host, slot, a->bank, a->hold_move, EM_GUESS_FRAMES);
            const int pressed = host && (host->key_trg & a->free_keys) ? 1 : 0;
            run->hold_left = (int16_t)(run->hold_left - (pressed * 2 + 1));
            if (run->hold_left < 0) r->step = 2, run->held_by = 0;   /* she's free */
            return;
        }
        default:
            run->hold_cooldown = a->cooldown;
            arm_go(r, ARM_PULL);
            return;
        }
    case ARM_PULL: {
        if (!r->step) {
            em_set_move(r, a->bank, a->pull_move, 0);
            r->step = 1;
            em_sound(run, a->sound_bank, a->se_pull);
        }
        if (em_joint(run, host, slot, a->bank, a->pull_move, EM_GUESS_FRAMES)) {
            em_show(run, slot, 0);                         /* back in the wall, for good */
            arm_go(r, ARM_GONE);
        }
        const int16_t back[3] = {a->pull_step, 0, 0};
        em_add_speed_xz(run, slot, back, 0x800);
        return;
    }
    case ARM_WAIT:
        switch (r->step) {
        case 0: em_set_move(r, a->bank, a->hold_move, 0); r->step = 1; return;
        case 1:
            em_joint(run, host, slot, a->bank, a->hold_move, EM_GUESS_FRAMES);
            if (!run->held_by) r->step = 2;
            return;
        default: arm_go(r, ARM_REACH); return;
        }
    default: return;                                       /* gone */
    }
}

/* A zombie come in through a window (EM10's type 0x0A, routine 0xF01): on the room's move until the
 * scene lets it go, then that move played with its travel; at its end it walks after her. 1 while it
 * has the zombie. */
static int zombie_break_in(PeReScdRun *run, const PeReScdHost *host, int slot, const PeReBreakInRule *b) {
    int16_t *w = run->works[2 + slot];
    PeReEnemyRoutine *r = &run->em_routine[slot];
    if (!b || run->em_dead[slot] || r->routine == 0xFF) return 0;
    if (!r->routine) *r = (PeReEnemyRoutine){.routine = 1, .move = 0xFF};
    if (!r->step) {                                        /* held on the move's first frame */
        em_set_move(r, PE_RE_CLIP_ROOM, b->move, 0);
        em_joint(run, host, slot, PE_RE_CLIP_ROOM, b->move, EM_GUESS_FRAMES);
        if (w[PE_RE_MEMBER_SCE_FREE0] & b->release) {
            r->step = 1;
            em_set_move(r, PE_RE_CLIP_ROOM, b->move, 0);
        }
        return 1;
    }
    if (em_walk(run, host, slot, b->move, EM_GUESS_LONG)) {
        w[PE_RE_MEMBER_TYPE] = (int16_t)(((uint16_t)w[PE_RE_MEMBER_TYPE] & ~(unsigned)(b->type_mask | b->held)) | b->then);
        em_routine_end(run, slot);
    }
    return 1;
}

/* A zombie reaching through a window (EM10 routine 0xA01, Em10_mv0c): turned toward where Sce_free0
 * says on its own walk, then the room's moves in turn for a while; then it walks again. r->base[0] keeps
 * which moves (Timer2). */
static void zombie_window_reach(PeReScdRun *run, const PeReScdHost *host, int slot, const PeReWindowReachRule *q) {
    int16_t *w = run->works[2 + slot];
    PeReEnemyRoutine *r = &run->em_routine[slot];
    const unsigned f0 = (uint16_t)w[PE_RE_MEMBER_SCE_FREE0];
    if (!q || run->em_dead[slot]) { run->em_reach[slot] = 0; return; }
    if (run->em_reach[slot] == 1) run->em_reach[slot] = 2, *r = (PeReEnemyRoutine){.routine = 1, .move = 0xFF};
    w[PE_RE_MEMBER_SCE_FREE1] = (int16_t)((uint16_t)w[PE_RE_MEMBER_SCE_FREE1] | q->reaching);
    switch (r->step) {
    case 0:
        em_set_move(r, PE_RE_CLIP_OWN, q->turn_move, pe_re_esp_rnd(&run->esp) & 3);
        r->step = 1;
        r->base[0] = (int16_t)((f0 & q->wide) ? (pe_re_esp_rnd(&run->esp) & 1) + 1 : 0);
        /* fall through */
    case 1: {
        em_joint(run, host, slot, PE_RE_CLIP_OWN, q->turn_move, EM_GUESS_FRAMES);
        const int d = turn_by(w[PE_RE_MEMBER_CDIR_Y], (int)(f0 & q->dir_mask), q->turn);
        w[PE_RE_MEMBER_CDIR_Y] = (int16_t)(w[PE_RE_MEMBER_CDIR_Y] + d);
        if (!d) r->step = 2;
        return;
    }
    case 2:
        em_set_move(r, PE_RE_CLIP_ROOM, q->base[r->base[0] % 3] + (pe_re_esp_rnd(&run->esp) & 1),
                    pe_re_esp_rnd(&run->esp) & q->frame_mask);
        r->step = 3;
        r->timer = (uint8_t)((pe_re_esp_rnd(&run->esp) & q->mask) + q->min);
        /* fall through */
    case 3:
        if (em_joint(run, host, slot, PE_RE_CLIP_ROOM, r->move, EM_GUESS_FRAMES))
            em_set_move(r, PE_RE_CLIP_ROOM, q->base[r->base[0] % 3] + (pe_re_esp_rnd(&run->esp) & 1),
                        pe_re_esp_rnd(&run->esp) & q->frame_mask);
        if (r->timer-- == 0) r->step = 4;
        return;
    default:
        run->em_reach[slot] = 0;
        em_routine_end(run, slot);
        return;
    }
}

static void enemy_standins(PeReScdRun *run, PeReFlags *flags, const PeReScdHost *host,
                           const PeReReachRules *reach) {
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
        if (w[0] && w[PE_RE_MEMBER_ID] >= 0x40 && w[PE_RE_MEMBER_ROUTINE0] == 4 && w[PE_RE_MEMBER_ROUTINE1] == 0x20) {
            taken_person(run, host, n);                   /* a zombie has it (Spl_sce20) */
            continue;
        }
        if (w[0] && w[PE_RE_MEMBER_ID] >= 0x10 && w[PE_RE_MEMBER_ID] < 0x20) {
            /* a script's own clip comes first; then the scenario routine, rising, or the field's stand-in */
            if (!(motion->direct && !motion->routine) && !run->enemy_dest[n].owned) {
                if (w[PE_RE_MEMBER_ROUTINE0] == 8) zombie_scenario(run, host, n);
                else if (zombie_break_in(run, host, n, pe_re_break_in(reach, (unsigned)w[PE_RE_MEMBER_ID],
                                                                      (uint16_t)w[PE_RE_MEMBER_TYPE]))) {}
                else if (run->em_reach[n]) zombie_window_reach(run, host, n,
                                                               pe_re_window_reach(reach, (unsigned)w[PE_RE_MEMBER_ID]));
                else if (!zombie_rise(run, n)) zombie_scene(run, n);
            }
            continue;
        }
        if (w[0] && !(motion->direct && !motion->routine)) {
            const PeReWallArmRule *arm = pe_re_wall_arm(reach, (unsigned)w[PE_RE_MEMBER_ID]);
            if (arm) { wall_arm(run, host, n, arm); continue; }
        }
        /* EM2E waits for Sce_free0 before releasing this scripted Ivy. */
        if (w[0] && !run->em_dead[n] && pe_re2_ivy((unsigned)w[PE_RE_MEMBER_ID]) &&
            w[PE_RE_MEMBER_TYPE] == 0x6002 && *f)
            w[PE_RE_MEMBER_TYPE] &= 0x0fff;
        const PeReFlyInRule *flyer = w[0] && !run->em_dead[n] ? pe_re_fly_in(reach, (unsigned)w[PE_RE_MEMBER_ID]) : NULL;
        if (flyer && !(motion->direct && !motion->routine) && fly_in(run, host, n, flyer)) continue;
        if (w[0] && w[PE_RE_MEMBER_ID] == 0x21 && !run->em_dead[n] && !motion->direct &&
            !(w[PE_RE_MEMBER_TYPE] & 0x4000)) {
            /* EM21.C: crow takeoff and swooping flight toward Aya once alerted (awake within the game's
             * wake range, Em21_br_wait_i; RE-Play's own guess where the game has no rule). */
            const int16_t *pl = run->works[0];
            const double dx = pl[PE_RE_MEMBER_POS_X] - w[PE_RE_MEMBER_POS_X];
            const double dz = pl[PE_RE_MEMBER_POS_Z] - w[PE_RE_MEMBER_POS_Z];
            const double dist = hypot(dx, dz);
            if (dist <= (flyer ? (double)flyer->wake_range : 7500.0)) run->em_alerted[n] = 1;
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
        if (w[0] && (w[PE_RE_MEMBER_ID] == 0x24 || w[PE_RE_MEMBER_ID] == 0x22) && !run->em_dead[n] && !motion->direct &&
            (w[PE_RE_MEMBER_TYPE] & 0xf) == 2 && !(w[PE_RE_MEMBER_TYPE] & 0x4000)) {
            /* EM22/EM24: ceiling-vent Lickers (6-05 EM24, HUNK 2-04 EM22) start parked above the room
             * and drop to the floor when Aya approaches, then pursue on the ground. */
            const int16_t *pl = run->works[0];
            const double dist = hypot(pl[PE_RE_MEMBER_POS_X] - w[PE_RE_MEMBER_POS_X],
                                      pl[PE_RE_MEMBER_POS_Z] - w[PE_RE_MEMBER_POS_Z]);
            const int floor_y = (int16_t)(-1800 * w[PE_RE_MEMBER_NFLOOR]);
            if (dist < 4500.0 || run->em_alerted[n]) {
                run->em_alerted[n] = 1;
                if (w[PE_RE_MEMBER_POS_Y] < floor_y - 3600)
                    w[PE_RE_MEMBER_POS_Y] = (int16_t)(floor_y - 3600);
                if (w[PE_RE_MEMBER_POS_Y] < floor_y) {
                    start_enemy_routine(motion, 0, 1);
                    const int ny = w[PE_RE_MEMBER_POS_Y] + 180;
                    w[PE_RE_MEMBER_POS_Y] = (int16_t)(ny > floor_y ? floor_y : ny);
                } else {
                    w[PE_RE_MEMBER_POS_Y] = (int16_t)floor_y;
                    w[PE_RE_MEMBER_TYPE] &= ~0xf;
                    *motion = (PeReSceneMotion){0};
                }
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
                    continue;  /* Em23_ent starts move 6 on the next tick. */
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

/* Mess_flg is a byte at a word's start, so a script's Ck reads it as that word's low byte: its bit k is
 * the group's bit 31 - k (Ck tests 0x80000000 >> bit) */
unsigned pe_re_scd_mess_flg(const PeReFlags *flags) {
    unsigned v = 0;
    for (unsigned k = 0; k < 8; k++) v |= (unsigned)pe_re_flag(flags, PE_RE2_FLAG_MESSAGE, 31 - k) << k;
    return v;
}
void pe_re_scd_mess_flg_set(PeReFlags *flags, unsigned value) {
    for (unsigned k = 0; k < 8; k++) pe_re_flag_set(flags, PE_RE2_FLAG_MESSAGE, 31 - k, value >> k & 1);
}

void pe_re_scd_message_closed(PeReFlags *flags, PeReScdRun *run) {
    run->asking = 0;
    pe_re_scd_mess_flg_set(flags, pe_re_scd_mess_flg(flags) & 0x7Fu);   /* down, whatever held it */
    if (!run->stop_held) return;
    memcpy(flags->bits[PE_RE_FG_STOP], run->stop_keep, 4);
    run->stop_held = 0;
}

void pe_re_scd_message_answer(PeReFlags *flags, PeReScdRun *run, unsigned answer) {
    pe_re_scd_mess_flg_set(flags, (pe_re_scd_mess_flg(flags) & 0xF0u) | (answer & 0xFu));
    pe_re_scd_message_closed(flags, run);
}

int pe_re_scd_effect_start(const PeImpRoomLogic *l, PeReFlags *flags, const PeReScdHost *host, PeReScdRun *run,
                           uint32_t bit, uint32_t dir, const int16_t pos[3]) {
    Vm vm;
    if (!run->ran || !setup(&vm, l, flags, host, run)) return -1;
    const PeReEspHost h = esp_host(&vm);
    const unsigned slot = pe_re_esp_call(&run->esp, &h, PE_RE_ESP_CALL, bit, dir, pe_re_esp_mat(0, 0), pos, NULL);
    return slot == 0xFF ? -1 : (int)slot;
}

void pe_re_scd_effects_step(const PeImpRoomLogic *l, PeReFlags *flags, const PeReScdHost *host, PeReScdRun *run) {
    Vm vm;
    if (!run->ran || !setup(&vm, l, flags, host, run)) return;
    esp_move(&vm);
}

/* St_map_hint's way to the map, as GAME.C's door demo takes it (RE-Play's own steps): once no message
 * is up and fade 0 is done, every stop from bit 24 up goes on and the screen fades to black (Fade_set
 * 0x200, 0x1800: subtracted, 0x1800 a frame); black held, the stops off and the map opens, and the room
 * waits; after it the player is back to normal control, the stops but bit 28 go on, it fades back in
 * (-0x1800 a frame), and then the stops are as the command found them. */
static int fade_done(const PeReFade *f) { return !f->on || f->kido < 0; }   /* MAIN.C Fade_status */
static void fade_set(PeReFade *f, int16_t add) {                            /* MAIN.C Fade_set(0x200, add, 7) */
    f->on = 1, f->add = add, f->blend = 2, f->mask = 7, f->kido = add < 0 ? (int16_t)(add - 0x8000) : 0;
}
static void stops_from_24(PeReFlags *flags, uint32_t high) {                /* Stop_flg |= high */
    for (unsigned bit = 24; bit < 32; bit++)
        if (high >> bit & 1) pe_re_flag_set(flags, PE_RE_FG_STOP, 31 - bit, 1);
}
static int map_hint_step(PeReFlags *flags, const PeReScdHost *host, PeReScdRun *run) {
    PeReLooks *lk = &run->looks;
    PeReFade *f = &run->fade[0];
    const int talking = host && host->talking && host->talking(host->ctx);
    switch (lk->map_phase) {
    case 1:
        if (talking || run->message >= 0 || !fade_done(f)) return 0;
        stops_from_24(flags, 0xFF000000u);
        fade_set(f, 0x1800);
        lk->map_phase = 2;
        return 0;
    case 2:
        if (!fade_done(f)) return 0;
        fade_set(f, 0), f->kido = 0x7FFF;                  /* ROOM_SWAP: held black */
        memset(flags->bits[PE_RE_FG_STOP], 0, 4);
        if (host && host->map_hint) host->map_hint(host->ctx, lk->map_hint - 1u);
        lk->map_phase = 3, lk->map_wait = 1;               /* the map opens after this frame */
        return 1;
    case 3:
        if (lk->map_wait) { lk->map_wait--; return 1; }
        if (talking) return 1;
        release_player(run);                               /* Routine 0: Player_move starts her afresh */
        for (int i = 0; i < 4; i++) lk->map_stop[i] |= flags->bits[PE_RE_FG_STOP][i];   /* Stop_bak |= Stop_flg */
        stops_from_24(flags, 0xEF000000u);
        fade_set(f, -0x1800);
        lk->map_phase = 4;
        return 0;
    case 4:
        if (!fade_done(f)) return 0;
        memcpy(flags->bits[PE_RE_FG_STOP], lk->map_stop, 4);
        lk->map_phase = 0;
        return 0;
    default:
        return 0;
    }
}

/* OM.C Tex_ctr's step for one Cc_parts slot, RE-Play's own code to its behaviour: the block is cnt / wait
 * (cnt a byte); step 0 shows block num; 1 counts up and stops on the last block; 2 counts round; 3 counts
 * up, then hands over to 4, which counts down and back to 3. A colour change wraps 2 to 0 and turns 4
 * round at 0, a texture change (whose block 0 is the page's own, drawn over) wraps to wait and turns
 * round at wait. Any other step leaves the block shown. A wait of 0 stops it (the game would divide by
 * nothing). */
static void color_step(PeReColorCycle *c) {
    if (!c->set || !(c->ctr & 0xC0)) return;
    const int colour = (c->ctr & 0x80) != 0;
    const unsigned mode = c->ctr & (colour ? 0x7F : 0xBF), wait = c->wait;
    const uint32_t span = (uint32_t)c->num * wait;
    if (mode == 0) { c->frame = c->num; return; }
    if (mode > 4 || !wait) return;
    if (mode == 4) c->cnt--;
    c->frame = (uint8_t)(c->cnt / wait);
    switch (mode) {
    case 1:
        if (c->cnt != span - 1) c->cnt++;
        break;
    case 2:
        if (++c->cnt == span) c->cnt = (uint8_t)(colour ? 0 : wait);
        break;
    case 3:
        if (++c->cnt == span) c->cnt = (uint8_t)(c->cnt - wait), c->ctr = colour ? 0x84 : 0x44;
        break;
    case 4:
        if (c->cnt == (colour ? 0 : wait)) c->cnt = (uint8_t)(c->cnt + wait), c->ctr = colour ? 0x83 : 0x43;
        break;
    }
}

/* SCE0.C Sce_col_chg_init, after the room's first scheduler pass: a texture change starts a block on
 * (OM.C Tex_chg_init: num + 1, cnt = wait), as the page's own first block is about to be drawn over. RE2
 * skips one whose object has the same texture page as the slot before it; the page isn't known here, so
 * every one starts. */
static void color_init(PeReScdRun *run) {
    for (int w = 0; w < PE_RE_WORKS; w++) {
        PeReColorCycle *c = &run->looks.color_cycle[w];
        if (!c->set || c->inited) continue;
        c->inited = 1;
        if (!(c->ctr & 0x80) && (c->ctr & 0x40)) c->num++, c->cnt = c->wait;
    }
}

void pe_re_scd_tick(const PeImpRoomLogic *l, PeReFlags *flags, const PeReScdHost *host, PeReScdRun *run) {
    Vm vm;
    if (!run->ran || !setup(&vm, l, flags, host, run)) return;
    if (map_hint_step(flags, host, run)) return;           /* the status screen has the game */
    run->ticks++;
    poison_step(flags, host);
    s_g_random = run->esp.random;                          /* what last frame's effects left in G.Random */
    run->movie_request = 0;                              /* a headless caller advances without presentation */
    run->shake_dx = run->shake_dy = 0;                   /* a shake lasts the frame it's asked for */
    if (run->looks.nlines) {                               /* so do line moves */
        memset(run->looks.line_set, 0, sizeof run->looks.line_set);
        run->looks.nlines = 0;
    }
    run->looks.line_on = 0;
    pe_re_scd_refresh_parts(run, host);                    /* where the parts works ride on are now */
    object_bursts_step(run);                               /* bursting objects go after 30 frames */
    /* STAT_BG_JUST_DRAWN: the game sets it as a new background is drawn and clears it a frame later;
     * here it's kept through one whole tick, so a task scheduled before the setter sees it too */
    if (run->camera != run->bg_camera) run->bg_drawn = 2, run->bg_camera = run->camera;
    if (run->bg_drawn) pe_re_flag_set(flags, PE_RE_FG_STATUS, PE_RE_STAT_BG_JUST_DRAWN, --run->bg_drawn > 0);
    /* STOP_ENEMY_MOVE (bit 29): every enemy's move returns at once, its scripted walk too */
    const int enemies_stopped = pe_re_flag(flags, PE_RE_FG_STOP, 31 - 29);
    if (!enemies_stopped) step_enemy_destinations(run);
    for (int a = 0; a < PE_RE_LOOK_ACTORS; a++) pe_re_scd_neck_step(run, a);   /* the works' moves turn their heads */
    for (int w = 0; w < PE_RE_WORKS; w++)                  /* who arrived: again only while no script has run since */
        if (run->arrived[w]) pe_re_flag_set(flags, 5, run->arrived[w] - 1, 1);
    {
        const PeReGame *game = l ? pe_re_game_imported_as(l->game) : NULL;
        if (!enemies_stopped) enemy_standins(run, flags, host, pe_re_reach_rules(game ? game->game : NULL));
    }
    for (int w = 0; w < 2; w++)                            /* the player's and partner's scripted clips */
        if (!run->actor_stopped[w]) clip_step(&run->pl_motion[w]);
    /* SCE0.C Sce_scheduler runs nothing while STOP_ROOM_TRANS (bit 25) is on. Here only while a message
     * holds it, so a stop the engine would clear elsewhere can't leave the scripts stopped for good. */
    if (!(run->stop_held && pe_re_flag(flags, PE_RE_FG_STOP, PE_RE_STOP_EVENTS))) {
        trace(&vm, PE_RE_TRACE_FRAME);
        /* SPL_SCE.C sets Set_flg_no once, as the walk ends, and each frame only under HOLD_STEP */
        for (int w = 0; w < PE_RE_WORKS; w++)
            if (!(run->works[w][PE_RE_MEMBER_SCE_FLAGS] & 4)) run->arrived[w] = 0;
        roll_random(flags);                                /* Sce_scheduler rolls it first */
        /* Event_exec(0, 1) normally restarts the every-frame handler. Finish a
         * handler interrupted by a movie before restarting it next frame. */
        exec_task(&vm, 0, 1);
        schedule(&vm);
        trace(&vm, PE_RE_TRACE_FRAME_DONE);
        partner_first_move(flags, run);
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
    if (!pe_re_flag(flags, PE_RE_FG_STOP, 31 - 27))       /* OM.C Om_move (Tex_ctr first) waits on Stop_flg bit 27 */
        for (int w = 0; w < PE_RE_WORKS; w++) color_step(&run->looks.color_cycle[w]);
    /* With no host to show it (a caller stepping the scripts alone), a message is read in the frame it's put up,
     * as RE-Play always had it: Mess_flg goes down here, and Wsleeping doesn't wait (sce_talking). */
    if (!(host && host->talking) && !run->asking && (pe_re_scd_mess_flg(flags) & 0x80u))
        pe_re_scd_mess_flg_set(flags, pe_re_scd_mess_flg(flags) & 0x7Fu);
}

int pe_re_scd_vibrate(PeReScdRun *run, int motor, int frames, int pow) {
    if (!run || motor < 0 || motor > 1 || frames <= 0) return -1;
    for (int i = 0; i < PE_RE_VIB_REQS; i++) {
        PeReVibReq *q = &run->looks.vib[motor][i];
        if (q->on) continue;
        *q = (PeReVibReq){.on = 1, .time = (int16_t)frames, .pow = (uint8_t)(motor ? pow : 1)};
        return 0;
    }
    return -1;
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
    /* Mizu_div_set moves no lines: in RE2 its count only limits how many water cells wading bodies part
     * a frame (MIZU_SYS.C), which the scene objects carry (pe_re_objects.c) */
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
            s->pos[0] = pe_le16s(p + 16 + 6 * k);
            s->pos[1] = pe_le16s(p + 18 + 6 * k);
            s->pos[2] = pe_le16s(p + 20 + 6 * k);
            s->kido = (uint16_t)pe_le16(p + 34 + 2 * k);
            if (s->kido && (s->rgb[0] | s->rgb[1] | s->rgb[2])) any = 1;
        }
        if (any) out->active = 1;
    }

    if (run) {
        for (int i = 0; i < run->looks.nlight; i++) {
            const PeReLightEdit *e = &run->looks.light[i];
            if ((int)e->cut != camera || e->index > 3) continue;
            if (e->index == 3) {                           /* Col[3]: the ambient colour */
                if (e->kind == PE_RE_LIGHT_COLOR) memcpy(out->ambient, e->rgb, 3), out->active = 1;
                continue;
            }
            PeReRoomLightSource *s = &out->light[e->index];
            if (e->kind == PE_RE_LIGHT_POS && e->axis < 3) {
                s->pos[e->axis] = e->value;
                out->active = 1;
            } else if (e->kind == PE_RE_LIGHT_KIDO) {
                s->kido = (uint16_t)e->value;                  /* L is a USHORT */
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

/* A work's place and turn in the room: on its parent's frame when it rides one (objects on objects as
 * deep as 4) */
static int world_rot_at(const PeReScdRun *run, int work, int depth, int pos[3], int16_t rot[3]) {
    if (!run || work < 0 || work >= PE_RE_WORKS || depth > 4) return 0;
    const int16_t *w = run->works[work];
    pos[0] = w[PE_RE_MEMBER_POS_X], pos[1] = w[PE_RE_MEMBER_POS_Y], pos[2] = w[PE_RE_MEMBER_POS_Z];
    rot[0] = w[14], rot[1] = w[PE_RE_MEMBER_CDIR_Y], rot[2] = w[16];
    const unsigned val = (unsigned)run->looks.super[work] & 0xFF;
    const int parent = run->looks.super[work] ? super_parent(val) : -1;
    if (parent >= 0 && parent != work) {
        int ppos[3];
        int16_t prot[3];
        parent_frame(run, work, val, parent, depth, ppos, prot);
        const int local[3] = {pos[0], pos[1], pos[2]};
        on_frame(ppos, prot, local, pos);
        compose_rot_3d(prot[0], prot[1], prot[2], rot[0], rot[1], rot[2], rot);
    }
    return 1;
}

int pe_re_scd_world_rot(const PeReScdRun *run, int work, int *x, int *y, int *z, int *rx, int *ry, int *rz) {
    int place[3];
    int16_t rot[3];
    if (!world_rot_at(run, work, 0, place, rot)) return 0;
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
    const int16_t *point = run->looks.neck[a].point;
    int tx, ty, tz;
    if (!(run->looks.neck[a].flags & NECK_TARGET)) return 0;   /* Plc_neck's COORD and TRACE aim at a point */
    if (point[1] == -0x8000) {                             /* trace a work: its eyes (0x15: its own) */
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
    if (work >= 2 && work < 18) actor->part_hidden |= run->em_part_hidden[work - 2];   /* its own code's (EM2D) */
    if (work < PE_RE_PART_WORKS) {
        const PeRePartCommand *parts = run->parts[work];
        for (unsigned p = 0; p < PE_RE_ACTOR_PARTS; p++)
            if (parts[p].action != PE_RE_PART_ATTACHED) actor->part_hidden |= 1u << p;
    }
}

static PeRePartFx part_fx_of(const PeReScdRun *run, int work, unsigned part, const PeRePartCommand *cmd) {
    const int16_t *w = run->works[work];
    return (PeRePartFx){
                .seq = cmd->seq, .slot = (uint8_t)(enemy_work(work) ? work - 2 : PE_RE_PART_NO_SLOT),
                .kind = (uint8_t)w[PE_RE_MEMBER_ID], .work = (uint8_t)work,
                .part = (uint8_t)part, .action = cmd->action,
                .rgb = {cmd->rgb[0], cmd->rgb[1], cmd->rgb[2]},
                .heading = cmd->heading, .speed = cmd->speed,
                .vertical_speed = cmd->vertical_speed, .gravity = cmd->gravity, .drag = cmd->drag,
                .spin = {cmd->spin[0], cmd->spin[1], cmd->spin[2]},
                .actor_x = w[PE_RE_MEMBER_POS_X], .actor_y = w[PE_RE_MEMBER_POS_Y],
                .actor_z = w[PE_RE_MEMBER_POS_Z], .actor_dir = w[PE_RE_MEMBER_CDIR_Y]
    };
}

/* Every part flying off or falling, by work: the player, the partner, the enemies. A scene object's
 * burst is drawn with the object itself (pe_re_scd_object_bursting, the scene-object list). */
int pe_re_scd_part_fx(const PeReScdRun *run, PeRePartFx *out, int max) {
    int count = 0;
    if (!run || !out || max <= 0) return 0;
    for (int work = 0; work < PE_RE_PART_WORKS && count < max; work++) {
        if (!run->works[work][0]) continue;
        for (unsigned part = 0; part < PE_RE_ACTOR_PARTS && count < max; part++)
            if (run->parts[work][part].action != PE_RE_PART_ATTACHED)
                out[count++] = part_fx_of(run, work, part, &run->parts[work][part]);
    }
    return count;
}

const PeRePartCommand *pe_re_scd_object_bursting(const PeReScdRun *run, int object, int *frame) {
    if (!run || object < 0 || object >= PE_RE_OBJECT_WORKS || run->object_burst[object].action != PE_RE_PART_BURST ||
        !run->works[PE_RE_OBJECT_WORK0 + object][0]) return NULL;
    if (frame) *frame = run->object_burst_frames[object];
    return &run->object_burst[object];
}

/* OM.C: a bursting object is drawn as its flying pieces, Free Cnt0 counted up each frame it's drawn; at
 * 30 the object's Be_flg goes to 0. Here counted each frame (OM counts the frames the object was drawn,
 * so one off the camera's view would take longer there). */
static void object_bursts_step(PeReScdRun *run) {
    for (int n = 0; n < PE_RE_OBJECT_WORKS; n++) {
        if (run->object_burst[n].action != PE_RE_PART_BURST) continue;
        int16_t *w = run->works[PE_RE_OBJECT_WORK0 + n];
        if (!w[0]) { run->object_burst[n] = (PeRePartCommand){0}; continue; }   /* taken away otherwise */
        if (++run->object_burst_frames[n] < PE_RE_OBJECT_BURST_FRAMES) continue;
        w[0] = 0;
        run->object_burst[n] = (PeRePartCommand){0};
        run->object_burst_frames[n] = 0;
        run->object_bursts_done++;
    }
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

static int16_t squeezed(int16_t z, int scale) {
    const int32_t p = (int32_t)z * scale;
    const int32_t q = p >= 0 ? p / 256 : -((-p + 255) / 256);   /* rounded down, as the PS1's shift */
    return (int16_t)(uint16_t)q;
}

void pe_re_door_squeeze(PeImpPart *part, int scale) {
    if (!part || !part->tri || scale == 256) return;
    const uint32_t corners = part->tris * 3;
    uint16_t *uses = calloc(corners ? corners : 1, sizeof *uses);
    if (!uses) return;
    for (uint32_t a = 0; a < corners; a++) {              /* before any moves: how many triangles share it */
        const int16_t *va = part->tri[a / 3].v[a % 3];
        for (uint32_t b = 0; b < corners; b++) {
            const int16_t *vb = part->tri[b / 3].v[b % 3];
            if (va[0] == vb[0] && va[1] == vb[1] && va[2] == vb[2]) uses[a]++;
        }
    }
    for (uint32_t a = 0; a < corners; a++) {
        int16_t *z = &part->tri[a / 3].v[a % 3][2];
        for (unsigned k = 0; k < uses[a]; k++) *z = squeezed(*z, scale);
    }
    free(uses);
}

/* The door file's script: from after the scene's two offsets up to the first thing they point at. */
static int door_script(const uint8_t *scene, uint32_t size, uint32_t *len) {
    if (!scene || size < 10) return 0;
    uint32_t end = size;
    for (int k = 0; k < 2; k++) {
        const uint32_t at = pe_le16(scene + 4 * k) | pe_le16(scene + 4 * k + 2) << 16;
        if (at > 8 && at < end) end = at;
    }
    *len = end - 8;
    return *len >= 2;
}

static int door_setup(Vm *vm, const uint8_t *scene, uint32_t size, PeReFlags *flags, const PeReScdHost *host,
                      PeReScdRun *run) {
    uint32_t len;
    if (!flags || !door_script(scene, size, &len)) return 0;
    vm->rdt = scene, vm->size = 8 + len, vm->flags = flags, vm->host = host, vm->run = run;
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
    if (!door_setup(&vm, scene, size, flags, host, out)) return 0;
    out->sec[1] = 8, out->len[1] = vm.size - 8;                /* Sce.pCScd: the door's script */
    task_start(&out->task[0], proc_start(&vm, 1, 0));          /* Door_init: Event_init(task 10, 0) */
    out->task[0].proc = 0;
    out->ran = out->task[0].status != 0;
    return out->ran;
}

int pe_re_scd_door_tick(const uint8_t *scene, uint32_t size, PeReFlags *flags, const PeReScdHost *host,
                        PeReScdRun *run) {
    Vm vm;
    if (!run->ran || !door_setup(&vm, scene, size, flags, host, run)) return 0;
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

int pe_re_scd_color_frame(const PeReScdRun *run, int work, unsigned *frame) {
    if (frame) *frame = 0;
    if (!run || work < 0 || work >= PE_RE_WORKS || !run->looks.color_cycle[work].set) return PE_RE_CC_NONE;
    const PeReColorCycle *c = &run->looks.color_cycle[work];
    if (frame) *frame = c->frame;
    if (c->ctr & 0x80) return PE_RE_CC_COLOUR;
    if (!(c->ctr & 0x40)) return PE_RE_CC_NONE;
    return (c->ctr & 0xBF) == 0 ? PE_RE_CC_TEXTURE_VRAM : PE_RE_CC_TEXTURE;
}

int pe_re_scd_floor_surface(const PeImpRoomLogic *logic, const PeReScdRun *run, double x, double z, int floor) {
    uint32_t rdt_size = 0, off = 0, len = 0;
    const uint8_t *rdt = logic ? pe_imp_logic_section(logic, PE_IMP_LOGIC_RDT0, NULL, &rdt_size) : NULL;
    if (!rdt || pe_imp_rdt_section(rdt, rdt_size, 11, &off, &len) || len < 2) return -1;
    const uint8_t *flr = rdt + off;
    const unsigned count = pe_le16(flr);
    if (!count || 2u + count * 12u > len) return -1;
    /* As SCE_AT.C Floor_check: the last record first; a record whose floor word has 0x80 (Flr_set's
     * switch) is passed over, the rest must name this floor in its low 7 bits, and the box takes its
     * far edges too (MAIN.C Hit_ck_box) */
    const long px = lround(x), pz = lround(z);
    for (unsigned i = count; i-- > 0;) {
        const uint8_t *rec = flr + 2u + i * 12u;
        unsigned fl = pe_le16(rec + 10);
        if (run && i < sizeof run->looks.floor_set) {
            if (run->looks.floor_set[i] == 1) fl &= ~0x80u;
            else if (run->looks.floor_set[i] == 2) fl |= 0x80u;
        }
        if ((fl & 0x80u) || (int)(fl & 0x7Fu) != floor) continue;
        if ((unsigned long)(px - pe_le16s(rec + 0)) > pe_le16(rec + 4) || (unsigned long)(pz - pe_le16s(rec + 2)) > pe_le16(rec + 6))
            continue;
        return rec[8];
    }
    return -1;
}

unsigned pe_re_scd_walk_se(const PeImpRoomLogic *logic, const PeReScdRun *run, double x, double z, int floor,
                           int water, int running) {
    const int type = water ? PE_RE_WALK_WATER : pe_re_scd_floor_surface(logic, run, x, z, floor);
    return ((type < 0 ? PE_RE_WALK_FLOOR_NONE : (unsigned)type) & 0x7Fu) + (running ? 1u : 0u);
}

int pe_re_scd_walk_sound(const PeImpRoomLogic *l, PeReFlags *flags, const PeReScdHost *host, PeReScdRun *run,
                         const int32_t pos[3], int floor, int running, int tofu) {
    Vm vm;
    if (!run->ran || !setup(&vm, l, flags, host, run)) return 0;
    uint8_t left, right;
    if (tofu && !run->player_water) {
        uint8_t waves[8], code = 0;
        const unsigned se = PE_RE_WALK_TOFU + (running ? 1u : 0u);
        if (!host || !host->bank_waves || !host->bank_waves(host->ctx, 4, se, waves, &code)) return 0;
        sound_sides(&vm, 4, 1, pos, 0x7F, &left, &right);
        cue_tone(&vm, code, waves[0], left, right, 0);
        return 1;
    }
    const unsigned se = pe_re_scd_walk_se(l, run, pos[0], pos[2], floor, run->player_water, running);
    uint32_t eo, el, vo, vl;
    if (pe_imp_rdt_section(vm.rdt, vm.size, 0, &eo, &el) || pe_imp_rdt_section(vm.rdt, vm.size, 1, &vo, &vl) ||
        (se + 1) * 4 > el) return 0;
    /* one tone: unlike Snd_se_stad, Snd_se_walk doesn't start the entry's extra ones (monopoly >> 5) */
    uint8_t entry[4];
    memcpy(entry, vm.rdt + eo + se * 4, 4);
    if (entry[0] == 0xFF && entry[1] == 0xFF && entry[2] == 0xFF && entry[3] == 0xFF) return 0;
    entry[3] &= 0x1F;
    PeReSeTone t[8];
    if (!pe_re_se_tones(entry, sizeof entry, 0, vm.rdt + vo, vl, t)) return 0;
    sound_sides(&vm, 2, 1, pos, t[0].vol, &left, &right);
    /* Rnd_s32() % 2 on the note. The tick's parity here: drawing from the game's random numbers would
     * change what the scripts roll. */
    cue_tone(&vm, PE_RE_SOUND_ROOM, t[0].wave, left, right, t[0].semis + (int)(run->ticks & 1));
    return 1;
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
        };
        if (p->tag && p->tag <= sizeof run->esp_common / sizeof *run->esp_common) e.common = run->esp_common[p->tag - 1].effect;
        if (e.flat) {
            const int32_t v[3] = {p->Hot_x + p->Mov_x, p->Hot_y + p->Mov_y, p->Hot_z + p->Mov_z};
            int32_t w[3];
            for (int k = 0; k < 3; k++)
                w[k] = (int32_t)(((int64_t)p->m[k][0] * v[0] + (int64_t)p->m[k][1] * v[1] + (int64_t)p->m[k][2] * v[2]) >> 12) + p->t[k];
            e.x = w[0], e.y = w[1], e.z = w[2];
            double turn[3][3];
            rot_matrix_3d(p->Cdir_x, p->Cdir_y, p->Cdir_z, turn);
            for (int k = 0; k < 3; k++) {
                e.ax[k] = (int16_t)lround(p->m[k][0] * turn[0][0] + p->m[k][1] * turn[1][0] + p->m[k][2] * turn[2][0]);
                e.ay[k] = (int16_t)lround(p->m[k][0] * turn[0][1] + p->m[k][1] * turn[1][1] + p->m[k][2] * turn[2][1]);
            }
        } else {
            e.x = p->Pos_x, e.y = p->Pos_y, e.z = p->Pos_z;
        }
        if ((kind & 0xe0) == 0xc0) {
            if (no >= PE_RE_ENEMIES_MAX || !run->works[2 + no][0] || run->em_dead[no]) continue;
        } else if (kind == 3) {
            const int slot = work_slot(3, (int8_t)no);
            if (slot < 0 || !run->works[slot][0] || (slot >= 2 && run->em_dead[slot - 2])) continue;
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
            if ((kind & 0xe0) != 0xa0)                      /* flat ones lie along the body's turn too */
                for (int k = 0; k < 2; k++) {
                    int16_t *a = k ? e.ay : e.ax;
                    const double vx = a[0], vz = a[2];
                    a[0] = (int16_t)lround(vx * cos(yaw) + vz * sin(yaw));
                    a[2] = (int16_t)lround(vz * cos(yaw) - vx * sin(yaw));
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
    if (!run->ran || !setup(&vm, l, &none, NULL, run)) return;
    exec_task(&vm, level, proc);
}

int pe_re_scd_running(const PeReScdRun *run, unsigned proc) {
    for (int i = 0; i < PE_RE_TASKS; i++) if (run->task[i].status && run->task[i].proc == (int)proc) return 1;
    return 0;
}

int pe_re_scd_zone_nothing(const PeReScdRun *r, unsigned id) {
    return r && r->ran && id < PE_RE_SLOTS && (r->zone_nothing[id >> 3] >> (id & 7) & 1);
}

int pe_re_scd_room_move_kept(const PeReScdRun *r, unsigned index) {
    if (!r || !r->looks.rbj_set) return 1;
    for (unsigned i = 0; i < r->looks.rbj_count; i++) if (r->looks.rbj_kept[i] == index) return 1;
    return 0;
}

int pe_re_scd_cut_stale(const PeReScdRun *r, int camera) {
    return r && r->ran && r->cut_stale && r->cut_stale_camera == camera;
}

int pe_re_scd_live(const PeReScdRun *r, uint32_t at) {
    if (!r->ran || !at) return 1;                          /* not run, or a store from before ZAT0 */
    for (int i = 0; i < r->nlive; i++) if (r->live[i] == at) return 1;
    return 0;
}
