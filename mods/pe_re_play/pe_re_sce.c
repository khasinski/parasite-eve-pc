/* RE2's script scheduler and command functions, from the decompilation's SCE0.C, SCE1.C, SCE2.C and
 * DOOR.C (Bio2/prog), run on RE-Play's tasks. pe_re_sce.h says what comes from the host.
 *
 * Everything below the adapter keeps the decompilation's text: its types are named here, and the few
 * lines that differ say so (HOST:). RE2 trusts its own scripts; here every command goes through
 * Sce_call, which first checks that it lies inside the script and that its counters stay inside the
 * task, and ends the task (as RE-Play's own reader does) when they wouldn't. A command whose function
 * isn't in Sce_jmp_tbl yet runs RE-Play's own handler (pe_re_scd.c step). */
#include "pe_re_sce.h"
#include "pe_re_run_guard.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "pe_re2_decomp.h"
#include "pe_bytes.h"
#include "pe_imp_rdt.h"

typedef void VOID;
typedef uint8_t UCHAR;
typedef int8_t SCHAR;
typedef int8_t CHAR;
typedef int16_t SHORT;
typedef uint16_t USHORT;
typedef int32_t LONG;
typedef uint32_t ULONG;
typedef int INT;
typedef unsigned UINT;
typedef uintptr_t ULONGPTR;
typedef struct { SHORT vx, vy, vz, pad; } SVECTOR;
typedef struct { SHORT x, y, w, h; } RECT;
/* HOST: a MATRIX* names the work it belongs to, as pe_re_esp.c takes it */
typedef PeReEspMat MATRIX;

/* OMA.H AT_DATA */
typedef struct
{
    LONG X, Y, Z;                      // hit box centre
    USHORT W, D;                       // hit box width, depth
    SHORT Ofs_x, Ofs_z, Ofs_y;         // offset from the work's position
    USHORT At_w, At_d, At_h;           // attack box width, depth, height
    SHORT Atw_x, Atw_z;                // attack box offset
} AT_DATA;

/* EM_SUB.H PARTS_W. HOST: only Free[6], part 8's (the neck's) turn speeds, which Plc_neck sets */
typedef struct PARTS_W { USHORT Free[7]; } PARTS_W;

/* EM_SUB.H ENEMY_WORK. HOST: the fields the scripts reach (SCENARIO.H's 44 MEMBER_ numbers), in RE2's
 * order, with the byte each byte field runs into kept beside it: Member_calc works on a SHORT at the
 * member's address, so Routine_3 runs into Id, Id into Sc_id, At_sce_no into Work_no, nFloor into
 * Parts_num, Hokan_flg into Mplay_flg and Damage_cnt into Sce_free0. The rest of RE2's work (its
 * pointers, matrices, timers) isn't here. A view of one of RE-Play's works (PeReScdRun.works, by
 * MEMBER_ number) while a command runs: see Em_load. */
typedef struct
{
    ULONG Be_flg;                      // "being" flag
    UCHAR Routine_0;                   // motion-routine state, byte 0
    UCHAR Routine_1;                   // motion-routine state, byte 1
    UCHAR Routine_2;                   // motion-routine state, byte 2
    UCHAR Routine_3;                   // motion-routine state, byte 3
    UCHAR Id;                          // enemy id number
    UCHAR Sc_id;                       // HOST: not kept
    UCHAR At_obj_no;                   // attached object model
    UCHAR At_sce_no;                   // attached AOT scene id
    UCHAR Work_no;                     // HOST: not kept
    UCHAR At_em_no;                    // HOST: not kept
    ULONG Attribute;                   // model attribute flags
    LONG Pos_x;                        // world position, x
    LONG Pos_y;                        // world position, y
    LONG Pos_z;                        // world position, z
    SHORT Cdir_x;                      // facing, x
    SHORT Cdir_y;                      // facing, y
    SHORT Cdir_z;                      // facing, z
    AT_DATA Atd[4];                    // hit boxes (Atd[0]'s offsets and sizes are kept)
    UCHAR Tpage;                       // HOST: not kept
    UCHAR Clut;                        // HOST: not kept
    UCHAR nFloor;                      // floor number
    UCHAR Parts_num;                   // HOST: not kept
    SHORT Water;                       // HOST: not kept
    USHORT Type;                       // motion sub-type and flags
    SHORT Sca_old_x;                   // previous collision position, x
    SHORT Sca_old_z;                   // previous collision position, z
    SHORT Spd_x;                       // speed, x
    SHORT Spd_y;                       // speed, y
    SHORT Spd_z;                       // speed, z
    UCHAR In_screen;                   // HOST: not kept
    UCHAR Model_Tex_type;              // HOST: not kept
    UCHAR Move_no;                     // HOST: given to RE-Play's motion (PeReSceHost.motion)
    UCHAR Move_cnt;                    // HOST: given to RE-Play's motion
    UCHAR Hokan_flg;                   // interpolation flag
    UCHAR Mplay_flg;                   // HOST: not kept
    USHORT Status_flg;                 // status bits
    SHORT Ground;                      // ground height
    SHORT Dest_x;                      // destination, x
    SHORT Dest_z;                      // destination, z
    USHORT Sce_flg;                    // scripted-movement flags
    USHORT Damage_flg;                 // HOST: not kept
    UCHAR Damage_no;                   // HOST: not kept
    UCHAR Damage_cnt;                  // damage-reaction counter
    SHORT Sce_free0;                   // script scratch word 0
    SHORT Sce_free1;                   // script scratch word 1
    SHORT Sce_free2;                   // script scratch word 2
    SHORT Sce_free3;                   // script scratch word 3
    SHORT Spl_flg;                     // HOST: not kept
    SHORT Parts0_pos_y;                // part 0's y
    ULONG Free[3];                     // HOST: RE2's Free[18]; Free[1] is kept, Free[2] isn't
    SHORT Life;                        // HOST: not kept (the partner's is in the flags' work words)
    SHORT Max_life;                    // HOST: not kept
    SHORT Neck_point_x;                // neck target point, x (HOST: PeReScdRun.looks.neck)
    SHORT Neck_point_y;                // neck target point, y
    SHORT Neck_point_z;                // neck target point, z
    PARTS_W* pSin_parts_ptr;           // HOST: Parts_view; part 8's Free[6] is looks.neck's attr
    ULONG* pEnemy_neck;                // HOST: not kept
    UCHAR Neck_flg;                    // neck-rotation mode bits (HOST: looks.neck's flags)
    UCHAR Set_flg_no;                  // HOST: given to RE-Play's motion
} ENEMY_WORK;

/* the neighbours Member_calc's SHORT reaches, as RE2 lays them out */
_Static_assert(offsetof(ENEMY_WORK, Id) == offsetof(ENEMY_WORK, Routine_3) + 1, "Routine_3, Id");
_Static_assert(offsetof(ENEMY_WORK, At_sce_no) == offsetof(ENEMY_WORK, At_obj_no) + 1, "At_obj_no, At_sce_no");
_Static_assert(offsetof(ENEMY_WORK, Parts_num) == offsetof(ENEMY_WORK, nFloor) + 1, "nFloor, Parts_num");
_Static_assert(offsetof(ENEMY_WORK, Mplay_flg) == offsetof(ENEMY_WORK, Hokan_flg) + 1, "Hokan_flg, Mplay_flg");
_Static_assert(offsetof(ENEMY_WORK, Sce_free0) == offsetof(ENEMY_WORK, Damage_cnt) + 1, "Damage_cnt, Sce_free0");
_Static_assert((offsetof(ENEMY_WORK, Damage_cnt) & 1) == 1, "Damage_cnt's SHORT starts on an odd byte");

/* SCE0.H SCE_TASK. HOST: pWork points at a view of the work (Em_work), and the slot it stands for is
 * kept in PeReScdTask.work (pe_re_scd.c work_slot). */
typedef struct
{
    UCHAR Routine0;                    // current opcode handler index, reset to 0 by Event_init
    UCHAR Status;                      // 0 = task idle, nonzero = running
    SCHAR Sub_ctr;                     // nested Gosub depth, indexes Stack/Ret_addr/Ifel_ctr/Loop_ctr
    UCHAR Task_level;                  // task slot index (room script 0-9, door scene 10-13)
    SCHAR Ifel_ctr[4];                 // per-Sub_ctr nested if/else depth, -1 = no open block
    SCHAR Loop_ctr[4];                 // per-Sub_ctr nested loop depth, -1 = no open loop
    CHAR Loop_if_class[4][4];          // saved Ifel_ctr per loop level, restored when the loop exits
    UCHAR* Data;                       // current script read position
    UCHAR* Lstack[4][4];               // loop body start position per Sub_ctr/Loop_ctr level
    UCHAR* Lbreak[4][4];               // loop exit (break) position per Sub_ctr/Loop_ctr level
    SHORT Lcnt[4][4];                  // remaining iteration count per Sub_ctr/Loop_ctr level
    ULONGPTR Stack[4][8];              // Gosub return-address stack per Sub_ctr level
    ULONGPTR* pS_SP;                   // current write position into Stack
    UCHAR* Ret_addr[4];                // Gosub return address per Sub_ctr level
    ENEMY_WORK* pWork;                 // the work this task drives
    SHORT Spd_x, Spd_y, Spd_z;         // speed, added to the position by Add_speed
    SHORT Dspd_x, Dspd_y, Dspd_z;      // turn speed, added to the facing by Add_speed
    SHORT Aspd_x, Aspd_y, Aspd_z;      // acceleration, added to the speed by Add_aspeed
    SHORT Adspd_x, Adspd_y, Adspd_z;   // turn acceleration
    ULONG R_no_bak;                    // saved Routine_0..3 of pWork, pushed/popped by Plc_stop
} SCE_TASK;

typedef ULONG (*SCE_JMP_FUNC)(SCE_TASK*);

_Static_assert((offsetof(SCE_TASK, Spd_x) & 3) == 0, "Work_set clears the speeds a ULONG at a time");

/* SCE0.H SCENARIO: the parts the functions here use */
static struct
{
    SCE_TASK Sce_task[14];             // the 14 script task slots
    UCHAR* pCScd;                      // current script buffer
    UCHAR Type;                        // 0 = room script, nonzero = door scene script
    UCHAR Cut_old;                     // HOST: PeReScdRun.cut_old, set for each command
} Sce;

/* SCENARIO.H SCE_AOT: the zone record after its opcode and id. HOST: only pointed at here, since
 * RE-Play's zone code reads the records itself (pe_re_zone.c, from the importer's zones). */
typedef struct SCE_AOT SCE_AOT;

/* What the functions read of G and Moji. HOST: Sce_work (and F_atari, the work word before it) are
 * RE-Play's flags->work; Status_flg's voice bit and the message flag come from the host. */
#define F_atari pF_atari[0]
static struct
{
    struct
    {
        SHORT* pF_atari;
        SHORT* Sce_work;
        SHORT* Dummy;                  // HOST: Dummy[0], the partner's life, is the flags' SPL_LIFE work word
        UCHAR Cut_no;                  // HOST: PeReScdRun.camera, set for each command
    } SaveData;
    struct { ULONG Be_flg; } Player;   // HOST: only its address (Splc_ret's neck target)
    ULONG Key;                         // HOST: PeReSceHost.key
    ULONG Key_trg;                     // HOST: PeReSceHost.key_trg
    ULONG Status_flg;                  // HOST: while G_status_load holds it (the STATUS flag group)
    UCHAR Mirror_flg;                  // mirror axis
    SHORT Mirror_pos;                  // mirror plane position
    SHORT Mirror_min;                  // mirror plane minimum
    SHORT Mirror_max;                  // mirror plane maximum
    SHORT Scrl_y;                      // background scroll position y
    SCE_AOT* Sce_aot[PE_RE_SLOTS];     // HOST: a view of PeReScdRun.slot (see Aot_load)
    ULONG nSce_aot;                    // HOST: counted from the view, not kept
} G;

/* FLAG.H */
#define STAT_BG_JUST_DRAWN (1UL << 20)
#define STAT_CAM_LOCK               (1UL << 8)   // Camera Lock On/Off
#define STAT_MIRROR_MATRIX          (1UL << 16)  // Mirror Matrix On/Off (Mirror Reflection)

#define STAT_SUB_PLAYER             (1UL << 28)  // Partner On/Off

/* EM_SUB.H */
#define SCE_FLG_HOLD_STEP   (1UL << 2)   // holds the current sub-player movement step
#define NECK_FLG_LOCK_BODY_YAW   (1UL << 1)  // lock yaw to the body's facing direction
#define NECK_FLG_CUSTOM_TARGET   (1UL << 2)  // aim at the explicit Neck_point_x/y/z point
#define NECK_FLG_FIXED_ANGLE     (1UL << 3)  // use a fixed yaw/pitch taken from Neck_point_y/z
#define NECK_FLG_FREEZE_PITCH    (1UL << 4)  // freeze pitch at the joint's current Cdir_z
#define NECK_FLG_PITCH_TURN_AWAY (1UL << 5)  // one-shot pitch turn-away (a nod)
#define NECK_FLG_YAW_TURN_AWAY   (1UL << 6)  // one-shot yaw turn-away (a shake)
#define NECK_FLG_SCE_SPEED       (1UL << 7)  // use the cutscene turn-rate tables

/* SPL_TBL.H Subpl_walk, Subpl_run, Subpl_back, Subpl_ato, Subpl_dir. HOST: SPL_TBL.H isn't in the
 * decompilation; these are RE-Play's tables (pe_re_scd.c, studied from bio2-ds), 32 rows */
#define Subpl_walk pe_re_subpl_walk
#define Subpl_run pe_re_subpl_run
#define Subpl_back pe_re_subpl_back
#define Subpl_ato pe_re_subpl_ato
#define Subpl_dir pe_re_subpl_dir

/* SCENARIO.H */
#define PLC_FORWARD       4 // walk/run forward
#define PLC_RUN           5 // run
#define PLC_BACKWARD      7 // walk backward
#define PLC_BACKWARD_SLOW 8 // walk backward, slow
#define PLC_NECK_FRONT 0 // face front
#define PLC_NECK_COORD 1 // aim at a coordinate
#define PLC_NECK_ANGLE 2 // aim at an angle
#define PLC_NECK_YES   3 // nod yes
#define PLC_NECK_NO    4 // shake no
#define PLC_NECK_TRACE 5 // track target
#define PLC_NECK_AUTO  6 // automatic
#define PLC_FLG_OR    0 // or
#define PLC_FLG_EQUAL 1 // equal
#define PLC_FLG_XOR   2 // xor
#define PLC_ROT_SCE_FREE0 0 // Sce_free[0]
#define PLC_ROT_SCE_FREE1 1 // Sce_free[1]
#define CMP_EQ  PE_RE2_CMP_EQ
#define CMP_GT  PE_RE2_CMP_GT
#define CMP_GE  PE_RE2_CMP_GE
#define CMP_LT  PE_RE2_CMP_LT
#define CMP_LE  PE_RE2_CMP_LE
#define CMP_NE  PE_RE2_CMP_NE
#define CMP_AND PE_RE2_CMP_AND
#define WORK_TYPE_PLAYER PE_RE2_WORK_TYPE_PLAYER
#define WORK_TYPE_SUB_PLAYER PE_RE2_WORK_TYPE_SUB_PLAYER
#define WORK_TYPE_ENEMY PE_RE2_WORK_TYPE_ENEMY
#define WORK_TYPE_OBJECT PE_RE2_WORK_TYPE_OBJECT
#define WORK_TYPE_DOOR PE_RE2_WORK_TYPE_DOOR
#define MEMBER_BE_FLAG0 PE_RE2_MEMBER_BE_FLAG0
#define MEMBER_BE_FLAG1 PE_RE2_MEMBER_BE_FLAG1
#define MEMBER_ROUTINE0 PE_RE2_MEMBER_ROUTINE0
#define MEMBER_ROUTINE1 PE_RE2_MEMBER_ROUTINE1
#define MEMBER_ROUTINE2 PE_RE2_MEMBER_ROUTINE2
#define MEMBER_ROUTINE3 PE_RE2_MEMBER_ROUTINE3
#define MEMBER_ID PE_RE2_MEMBER_ID
#define MEMBER_TYPE PE_RE2_MEMBER_TYPE
#define MEMBER_AT_OBJ_NO PE_RE2_MEMBER_AT_OBJ_NO
#define MEMBER_AT_SCE_NO PE_RE2_MEMBER_AT_SCE_NO
#define MEMBER_ATTRIBUTE PE_RE2_MEMBER_ATTRIBUTE
#define MEMBER_POS_X PE_RE2_MEMBER_POS_X
#define MEMBER_POS_Y PE_RE2_MEMBER_POS_Y
#define MEMBER_POS_Z PE_RE2_MEMBER_POS_Z
#define MEMBER_CDIR_X PE_RE2_MEMBER_CDIR_X
#define MEMBER_CDIR_Y PE_RE2_MEMBER_CDIR_Y
#define MEMBER_CDIR_Z PE_RE2_MEMBER_CDIR_Z
#define MEMBER_NFLOOR PE_RE2_MEMBER_NFLOOR
#define MEMBER_STATUS_FLAG PE_RE2_MEMBER_STATUS_FLAG
#define MEMBER_GROUND PE_RE2_MEMBER_GROUND
#define MEMBER_DEST_X PE_RE2_MEMBER_DEST_X
#define MEMBER_DEST_Z PE_RE2_MEMBER_DEST_Z
#define MEMBER_SCE_FLAG PE_RE2_MEMBER_SCE_FLAG
#define MEMBER_SCE_FREE0 PE_RE2_MEMBER_SCE_FREE0
#define MEMBER_SCE_FREE1 PE_RE2_MEMBER_SCE_FREE1
#define MEMBER_SCE_FREE2 PE_RE2_MEMBER_SCE_FREE2
#define MEMBER_SCE_FREE3 PE_RE2_MEMBER_SCE_FREE3
#define MEMBER_SPD_X_BYTE PE_RE2_MEMBER_SPD_X_BYTE
#define MEMBER_SPD_X PE_RE2_MEMBER_SPD_X
#define MEMBER_SPD_Y PE_RE2_MEMBER_SPD_Y
#define MEMBER_SPD_Z PE_RE2_MEMBER_SPD_Z
#define MEMBER_HOKAN_FLAG PE_RE2_MEMBER_HOKAN_FLAG
#define MEMBER_OFS_X PE_RE2_MEMBER_OFS_X
#define MEMBER_OFS_Y PE_RE2_MEMBER_OFS_Y
#define MEMBER_OFS_Z PE_RE2_MEMBER_OFS_Z
#define MEMBER_AT_W PE_RE2_MEMBER_AT_W
#define MEMBER_AT_H PE_RE2_MEMBER_AT_H
#define MEMBER_AT_D PE_RE2_MEMBER_AT_D
#define MEMBER_PARTS0_POS_Y PE_RE2_MEMBER_PARTS0_POS_Y
#define MEMBER_SCA_OLD_X PE_RE2_MEMBER_SCA_OLD_X
#define MEMBER_SCA_OLD_Z PE_RE2_MEMBER_SCA_OLD_Z
#define MEMBER_FREE1 PE_RE2_MEMBER_FREE1
#define MEMBER_FREE2 PE_RE2_MEMBER_FREE2
#define MEMBER_DAMAGE_CNT PE_RE2_MEMBER_DAMAGE_CNT

/* ---- the adapter (HOST) ---------------------------------------------------------------------- */

static struct {
    const PeReSce *s;
    UCHAR *base;                       /* the script the task pointers point into: s->script, or the copy */
    ULONG size;
    UCHAR *copy;                       /* the script with Work_copy's writes in it (see Sce_copy) */
    ULONG copy_size;
    ULONG procs;                       /* entries in the procedure table at Sce.pCScd */
    MATRIX mat;                        /* Get_matrix's answer */
    int mat_ok;                        /* whether RE-Play can place an effect on it */
} S;

static SCE_TASK Sce_spare;             /* a level the run doesn't keep (a room's 10-13, a door's 0-9) */

/* The works as RE2's functions see them: Em_work[slot] is a view of PeReScdRun.works[slot], loaded
 * when a command is about to run on it (Em_load) and written back when it has (Em_flush). The last
 * stands for no work (a slot RE-Play doesn't keep): it starts each command zeroed and isn't kept. */
VOID Member_set_branch(ENEMY_WORK* pW, ULONG Member, LONG D0);
LONG Load_member_branch(ENEMY_WORK* pW, ULONG Member);
static ENEMY_WORK Em_work[PE_RE_WORKS + 1];
#define Em_none (&Em_work[PE_RE_WORKS])
static UCHAR Em_loaded[PE_RE_WORKS];

static ENEMY_WORK* Em_of(INT Slot) { return Slot >= 0 && Slot < PE_RE_WORKS ? &Em_work[Slot] : Em_none; }
static INT Em_slot(const ENEMY_WORK* pW) {
    return pW >= Em_work && pW < Em_none ? (INT)(pW - Em_work) : -1;
}

/* The work's 44 members into its view, as Member_set_branch sets them (MEMBER_SPD_X_BYTE is Spd_x's
 * low byte, kept in MEMBER_SPD_X's slot) */
static PARTS_W Parts_view[PE_RE_LOOK_ACTORS + 1][9];   /* the last for a work with no neck kept */

static VOID Em_load(ENEMY_WORK* pW) {
    const INT Slot = Em_slot(pW);
    if (Slot < 0) {
        memset(Em_none, 0, sizeof *Em_none);
        Em_none->pSin_parts_ptr = Parts_view[PE_RE_LOOK_ACTORS];
        return;
    }
    if (Em_loaded[Slot]) return;
    memset(pW, 0, sizeof *pW);
    for (ULONG m = 0; m < PE_RE_MEMBERS; m++)
        if (m != MEMBER_SPD_X_BYTE) Member_set_branch(pW, m, S.s->run->works[Slot][m]);
    /* the neck: RE-Play keeps it for the player, the partner and the 16 enemies (looks.neck) */
    pW->pSin_parts_ptr = Parts_view[Slot < PE_RE_LOOK_ACTORS ? Slot : PE_RE_LOOK_ACTORS];
    memset(pW->pSin_parts_ptr, 0, sizeof Parts_view[0]);
    if (Slot < PE_RE_LOOK_ACTORS) {
        const __typeof__(S.s->run->looks.neck[0])* nk = &S.s->run->looks.neck[Slot];
        pW->Neck_flg = nk->flags;
        pW->Neck_point_x = nk->point[0], pW->Neck_point_y = nk->point[1], pW->Neck_point_z = nk->point[2];
        pW->pSin_parts_ptr[8].Free[6] = nk->attr;
    }
    Em_loaded[Slot] = 1;
}

/* The neck back to looks.neck when a command changed it (it then counts as set by the scripts) */
static VOID Em_neck_keep(INT Slot) {
    const ENEMY_WORK* pW = &Em_work[Slot];
    __typeof__(S.s->run->looks.neck[0])* nk = &S.s->run->looks.neck[Slot];
    const USHORT Attr = pW->pSin_parts_ptr[8].Free[6];
    if (nk->flags == pW->Neck_flg && nk->point[0] == pW->Neck_point_x && nk->point[1] == pW->Neck_point_y &&
        nk->point[2] == pW->Neck_point_z && nk->attr == Attr) return;
    nk->set = 1, nk->flags = pW->Neck_flg, nk->attr = Attr;
    nk->point[0] = pW->Neck_point_x, nk->point[1] = pW->Neck_point_y, nk->point[2] = pW->Neck_point_z;
}

/* And back, as Load_member_branch reads them: a byte member 0-255, a USHORT one 0-65535 (kept as
 * its 16 bits), the LONG ones their low 16 bits */
static VOID Em_flush(VOID) {
    for (INT Slot = 0; Slot < PE_RE_WORKS; Slot++) {
        if (!Em_loaded[Slot]) continue;
        for (ULONG m = 0; m < PE_RE_MEMBERS; m++)
            if (m != MEMBER_SPD_X_BYTE) S.s->run->works[Slot][m] = (int16_t)Load_member_branch(&Em_work[Slot], m);
        if (Slot < PE_RE_LOOK_ACTORS) Em_neck_keep(Slot);
        Em_loaded[Slot] = 0;
    }
}

/* RE-Play moves the player to work 0 when the scripts place it (pe_re_session.c reads player_set) */
static VOID Em_moved(const SCE_TASK* pSce) {
    if (pSce->pWork == &Em_work[0]) S.s->run->player_set = 1;
}

/* G.Status_flg is the STATUS group's first word (RE2's bit b is the group's bit 31 - b), but for
 * STAT_CAM_LOCK, which RE-Play keeps in run->camera_lock */
static ULONG* Flg_load(ULONG No, INT Ck);
static VOID Flg_store(ULONG No);
static VOID G_status_load(VOID) {
    G.Status_flg = Flg_load(PE_RE_FG_STATUS, 0)[0] & ~STAT_CAM_LOCK;
    if (S.s->run->camera_lock) G.Status_flg |= STAT_CAM_LOCK;
}
/* SUB.H LIGHT_CUT_DATA: one camera cut's lights, 40 bytes as RDT section 9 (pLight) holds them */
typedef struct
{
    UCHAR Mag;         // overall light magnitude
    UCHAR Mode[3];     // per-light mode: 0 = point light, else fixed direction
    UCHAR Col[3][3];   // per-light RGB colour
    UCHAR Ambient[3];  // ambient RGB colour
    SHORT Pos[3][3];   // per-light position (point mode) or direction (fixed mode)
    USHORT L[3];       // per-light falloff distance
} LIGHT_CUT_DATA;
_Static_assert(sizeof(LIGHT_CUT_DATA) == 40, "RDT section 9 holds 40 bytes a cut");

/* HOST: ROOM_PTR(G.pRoom, pLight) is the room's light table as RE-Play sees it: RDT section 9 with
 * the run's edits (PeReLooks.light) laid over it, made when a command asks for it. After the command
 * what it changed becomes edits again, so pe_re_scd_room_light draws it: positions, falloffs and
 * colours of lights 0-2, and the ambient colour (as light 3's colour, where Col[3] lies). Mag and
 * Mode aren't drawn by RE-Play and aren't kept. Every cut a byte can name is here, with room past
 * the end for an index past the three lights, which RE2 also writes into what follows. */
#define LIGHT_CUTS 256
#define ROOM_PTR(pR, Member) Room_##Member()
#define Room_pLight Light_load
static struct
{
    LIGHT_CUT_DATA Cut[LIGHT_CUTS];
    UCHAR Spill[1600];                 // Pos + 255 from the last cut reaches 1550 bytes past it
} Light_room;
static LIGHT_CUT_DATA Light_was[LIGHT_CUTS];
static int Light_loaded;

static VOID Light_edit(PeReLightEdit e) {
    PeReLooks* lk = &S.s->run->looks;
    int i = 0;
    while (i < lk->nlight && !(lk->light[i].cut == e.cut && lk->light[i].kind == e.kind &&
                               lk->light[i].index == e.index && lk->light[i].axis == e.axis)) i++;
    if (i < PE_RE_LIGHT_EDITS) {
        lk->light[i] = e;
        if (i == lk->nlight) lk->nlight++;
    }
}

static LIGHT_CUT_DATA* Light_load(VOID) {
    if (Light_loaded) return Light_room.Cut;
    memset(&Light_room, 0, sizeof Light_room);
    uint32_t off = 0, len = 0;
    if (!pe_imp_rdt_section(S.s->script, S.s->size, 9, &off, &len))
        memcpy(Light_room.Cut, S.s->script + off, len < sizeof Light_room.Cut ? len : sizeof Light_room.Cut);
    const PeReLooks* lk = &S.s->run->looks;
    for (int i = 0; i < lk->nlight; i++) {
        const PeReLightEdit* e = &lk->light[i];
        LIGHT_CUT_DATA* c = &Light_room.Cut[e->cut];
        if (e->kind == PE_RE_LIGHT_POS && e->index < 3 && e->axis < 3) c->Pos[e->index][e->axis] = e->value;
        else if (e->kind == PE_RE_LIGHT_KIDO && e->index < 3) c->L[e->index] = (USHORT)e->value;
        else if (e->kind == PE_RE_LIGHT_COLOR && e->index < 4) memcpy(c->Col[e->index], e->rgb, 3);
    }
    memcpy(Light_was, Light_room.Cut, sizeof Light_was);
    Light_loaded = 1;
    return Light_room.Cut;
}

static VOID Light_keep(VOID) {
    if (!Light_loaded) return;
    Light_loaded = 0;
    for (int c = 0; c < LIGHT_CUTS; c++) {
        const LIGHT_CUT_DATA *n = &Light_room.Cut[c], *o = &Light_was[c];
        if (!memcmp(n, o, sizeof *n)) continue;
        for (int k = 0; k < 4; k++) {
            if (memcmp(n->Col[k], o->Col[k], 3)) {   // Col[3] is the ambient colour
                PeReLightEdit e = {.cut = (uint8_t)c, .kind = PE_RE_LIGHT_COLOR, .index = (uint8_t)k};
                memcpy(e.rgb, n->Col[k], 3);
                Light_edit(e);
            }
            if (k == 3) break;
            for (int a = 0; a < 3; a++)
                if (n->Pos[k][a] != o->Pos[k][a])
                    Light_edit((PeReLightEdit){.cut = (uint8_t)c, .kind = PE_RE_LIGHT_POS, .index = (uint8_t)k,
                                               .axis = (uint8_t)a, .value = n->Pos[k][a]});
            if (n->L[k] != o->L[k])
                Light_edit((PeReLightEdit){.cut = (uint8_t)c, .kind = PE_RE_LIGHT_KIDO, .index = (uint8_t)k,
                                           .value = (int16_t)n->L[k]});
        }
    }
}

/* MAIN.H VCUT: a camera switch zone, 20 bytes as RDT section 8 (pVcut) holds them */
typedef struct
{
    UCHAR Be_flg;   // non-zero when this record is active
    UCHAR nFloor;   // floor index this cut boundary applies to, 0xFF for all floors
    UCHAR Fcut;     // "from" cut number
    UCHAR Tcut;     // "to" cut number
    SHORT Xz[4][2]; // boundary quad, x/z pairs
} VCUT;
_Static_assert(sizeof(VCUT) == 20, "RDT section 8 holds 20 bytes a zone");

/* HOST: ROOM_PTR(G.pRoom, pVcut) is the room's switch zones as RE-Play sees them: RDT section 8 with
 * Cut_replace's swaps (PeReScdRun.cut_to) and Cut_be_set's switches (cut_be) laid over it. After the
 * command a changed Be_flg goes back to cut_be. One record past the zones kept ends the table
 * (Fcut 0xFF) and takes what a search or an offset runs past them into. */
#define Room_pVcut Vcut_load
static VCUT Vcut_room[PE_RE_CUT_ZONES + 1];
static UCHAR Vcut_was[PE_RE_CUT_ZONES];
static ULONG Vcut_count;
static int Vcut_loaded;

static VCUT* Vcut_load(VOID) {
    if (Vcut_loaded) return Vcut_room;
    memset(Vcut_room, 0, sizeof Vcut_room);
    Vcut_count = 0;
    uint32_t off = 0, len = 0;
    if (!pe_imp_rdt_section(S.s->script, S.s->size, 8, &off, &len)) {
        Vcut_count = len / sizeof(VCUT) < PE_RE_CUT_ZONES ? len / sizeof(VCUT) : PE_RE_CUT_ZONES;
        memcpy(Vcut_room, S.s->script + off, Vcut_count * sizeof(VCUT));
    }
    const PeReScdRun* r = S.s->run;
    for (ULONG i = 0; i < Vcut_count; i++) {
        if (r->cut_swapped && Vcut_room[i].Fcut != 0xFF) {
            Vcut_room[i].Fcut = r->cut_to[Vcut_room[i].Fcut];
            Vcut_room[i].Tcut = r->cut_to[Vcut_room[i].Tcut];
        }
        if (r->cut_be[i]) Vcut_room[i].Be_flg = (UCHAR)r->cut_be[i];
        Vcut_was[i] = Vcut_room[i].Be_flg;
    }
    Vcut_room[Vcut_count].Fcut = 0xFF;
    Vcut_loaded = 1;
    return Vcut_room;
}

static VOID Vcut_keep(VOID) {
    if (!Vcut_loaded) return;
    Vcut_loaded = 0;
    for (ULONG i = 0; i < Vcut_count; i++)
        if (Vcut_room[i].Be_flg != Vcut_was[i]) S.s->run->cut_be[i] = (uint16_t)(0x100 | Vcut_room[i].Be_flg);
}

static VOID G_status_store(VOID) {
    ULONG* pFlg = Flg_load(PE_RE_FG_STATUS, 0);
    S.s->run->camera_lock = (G.Status_flg & STAT_CAM_LOCK) != 0;
    pFlg[0] = (G.Status_flg & ~STAT_CAM_LOCK) | (pFlg[0] & STAT_CAM_LOCK);
    Flg_store(PE_RE_FG_STATUS);
}

static int Sce_mapped(ULONG Level) {
    return S.s->door ? Level >= 10 && Level < 14 : Level < PE_RE_TASKS;
}

static PeReScdTask* Sce_run_task(ULONG Level) {
    return &S.s->run->task[S.s->door ? Level - 10 : Level];
}

static ULONG Sce_ofs(const void* p) { return (ULONG)((const UCHAR*)p - S.base); }

/* PeReScdTask (positions as offsets) to SCE_TASK (pointers into the script) and back */
static VOID Sce_load(SCE_TASK* p, const PeReScdTask* t, ULONG Level) {
    p->Routine0 = t->routine0, p->Status = t->status, p->Sub_ctr = t->sub, p->Task_level = (UCHAR)Level;
    memcpy(p->Ifel_ctr, t->ifel, 4), memcpy(p->Loop_ctr, t->loop, 4);
    memcpy(p->Loop_if_class, t->loop_if, sizeof p->Loop_if_class);
    p->Data = S.base + t->pc;
    for (int i = 0; i < 4; i++) {
        p->Ret_addr[i] = S.base + t->ret[i];
        for (int j = 0; j < 4; j++)
            p->Lstack[i][j] = S.base + t->lstack[i][j], p->Lbreak[i][j] = S.base + t->lbreak[i][j],
            p->Lcnt[i][j] = t->lcnt[i][j];
        for (int j = 0; j < 8; j++) p->Stack[i][j] = (ULONGPTR)(S.base + t->ifend[i][j]);
    }
    p->pS_SP = &p->Stack[0][0] + (t->sp < 0 ? 0 : t->sp > 32 ? 32 : t->sp);
    p->pWork = Em_of(t->work);
    memcpy(&p->Spd_x, t->spd, sizeof t->spd);
    p->R_no_bak = t->r_no_bak;
}

static VOID Sce_store(PeReScdTask* t, const SCE_TASK* p) {
    t->routine0 = p->Routine0, t->status = p->Status, t->sub = p->Sub_ctr, t->level = p->Task_level;
    memcpy(t->ifel, p->Ifel_ctr, 4), memcpy(t->loop, p->Loop_ctr, 4);
    memcpy(t->loop_if, p->Loop_if_class, sizeof t->loop_if);
    t->pc = Sce_ofs(p->Data);
    for (int i = 0; i < 4; i++) {
        t->ret[i] = Sce_ofs(p->Ret_addr[i]);
        for (int j = 0; j < 4; j++)
            t->lstack[i][j] = Sce_ofs(p->Lstack[i][j]), t->lbreak[i][j] = Sce_ofs(p->Lbreak[i][j]),
            t->lcnt[i][j] = p->Lcnt[i][j];
        for (int j = 0; j < 8; j++) t->ifend[i][j] = Sce_ofs((const void*)p->Stack[i][j]);
    }
    t->sp = (int8_t)(p->pS_SP - &p->Stack[0][0]);
    t->work = (int8_t)Em_slot(p->pWork);
    memcpy(t->spd, &p->Spd_x, sizeof t->spd);
    t->r_no_bak = p->R_no_bak;
}

static VOID Sce_load_all(VOID) {
    for (ULONG l = 0; l < 14; l++)
        if (Sce_mapped(l)) Sce_load(&Sce.Sce_task[l], Sce_run_task(l), l);
        else memset(&Sce.Sce_task[l], 0, sizeof Sce.Sce_task[l]);
}

static VOID Sce_store_all(VOID) {
    for (ULONG l = 0; l < 14; l++)
        if (Sce_mapped(l)) Sce_store(Sce_run_task(l), &Sce.Sce_task[l]);
}

/* RE2 writes Work_copy's value into the script itself. RE-Play's script is read-only (and shared), so
 * the writes are kept in run->patch, and while there are any the tasks run on a copy with them in. */
static int Sce_copy(VOID) {
    const PeReScdRun* r = S.s->run;
    if (S.copy_size < S.s->size) {
        UCHAR* c = realloc(S.copy, S.s->size);
        if (!c) return 0;
        S.copy = c, S.copy_size = S.s->size;
    }
    memcpy(S.copy, S.s->script, S.s->size);
    for (int k = 0; k < PE_RE_PATCHES; k++) {
        const ULONG at = r->patch[k].at;
        if (!at || at >= S.s->size) continue;
        S.copy[at] = (UCHAR)r->patch[k].value;
        if (r->patch[k].wide && at + 1 < S.s->size) S.copy[at + 1] = (UCHAR)((USHORT)r->patch[k].value >> 8);
    }
    return 1;
}

/* Point every task into `base` instead (the same offsets) */
static VOID Sce_rebase(UCHAR* base) {
    Sce_store_all();
    S.base = base;
    Sce.pCScd = S.base + S.s->cscd;
    Sce_load_all();
}

static int Sce_begin(const PeReSce* s) {
    if (!s || !s->run || !s->script || !s->flags) return 0;
    S.s = s;
    S.size = s->size;
    S.base = (UCHAR*)(uintptr_t)s->script;
    if (s->run->npatch && Sce_copy()) S.base = S.copy;
    Sce.Type = (UCHAR)(s->door != 0);
    Sce.pCScd = S.base + s->cscd;
    S.procs = s->cscd_len >= 2 && s->cscd + 2 <= s->size ? (ULONG)(Sce.pCScd[0] | Sce.pCScd[1] << 8) / 2 : 0;
    if (S.procs * 2 > s->cscd_len) S.procs = 0;
    G.SaveData.pF_atari = s->flags->work;
    G.SaveData.Sce_work = s->flags->work + 4;
    G.SaveData.Dummy = s->flags->work + PE_RE_WORK_SPL_LIFE;
    G.Key = s->host ? s->host->key : 0;
    G.Key_trg = s->host ? s->host->key_trg : 0;
    G.Scrl_y = s->run->looks.scroll_y;
    memset(Em_loaded, 0, sizeof Em_loaded);
    Light_loaded = 0;
    Vcut_loaded = 0;
    Sce_load_all();
    return 1;
}

static VOID Sce_finish(VOID) { Em_flush(); Sce_store_all(); }

/* Whether n bytes at p lie inside the script */
static int Sce_in(const UCHAR* p, ULONG n) {
    return p >= S.base && n <= S.size && (ULONG)(p - S.base) <= S.size - n;
}

/* G.Sce_aot: each zone id's record, as a pointer into the script (Aot_set's pSce->Data + 2).
 * HOST: made from PeReScdRun.slot (the record's offset) before each command, and compared after
 * it (Aot_keep). An id that points at another record is set through RE-Play's zone_set
 * (PeReSceHost.aot), which also drops the id's Aot_reset. */
static SCE_AOT* Aot_was[PE_RE_SLOTS];

static VOID Aot_load(VOID) {
    const PeReScdRun* r = S.s->run;
    G.nSce_aot = 0;
    for (ULONG i = 0; i < PE_RE_SLOTS; i++) {
        const ULONG at = r->slot[i];
        G.Sce_aot[i] = at && at + 2 < S.size ? (SCE_AOT*)(S.base + at + 2) : 0;
        if (G.Sce_aot[i]) G.nSce_aot++;
    }
    memcpy(Aot_was, G.Sce_aot, sizeof Aot_was);
}

static VOID Aot_keep(VOID) {
    const PeReSceHost* h = S.s->host;
    for (ULONG i = 0; i < PE_RE_SLOTS; i++) {
        const UCHAR* p = (const UCHAR*)G.Sce_aot[i];
        if (p == (const UCHAR*)Aot_was[i] || !p || !Sce_in(p - 2, 2) || !h || !h->aot) continue;
        Aot_was[i] = (VOID*)p;
        h->aot(h->ctx, i, (uint32_t)(p - 2 - S.base));
    }
}

/* The script's procedure Evt_no, or NULL (RE2 reads its table without looking) */
static UCHAR* Sce_proc(ULONG Evt_no) {
    if (Evt_no >= S.procs) return NULL;
    const ULONG D0 = (ULONG)(Sce.pCScd[2 * Evt_no] | Sce.pCScd[2 * Evt_no + 1] << 8);
    return D0 < S.s->cscd_len ? Sce.pCScd + D0 : NULL;
}

/* Unaligned reads and writes: RE2's records start at any byte here */
static USHORT U16(const UCHAR* p) { return (USHORT)pe_le16(p); }
static SHORT S16(const UCHAR* p) { return pe_le16s(p); }
static VOID W16(UCHAR* p, SHORT v) { pe_put_le16(p, (USHORT)v); }

/* Flg_addr[No]: the group's 256 bits as RE2 keeps them, eight ULONGs with bit 0 at the top of the
 * first. RE-Play keeps bit n in byte n >> 3 at (1 << (n & 7)). */
static ULONG Flg_words[8];
static UCHAR Flg_rev(UCHAR b) {
    b = (UCHAR)((b & 0xF0) >> 4 | (b & 0x0F) << 4);
    b = (UCHAR)((b & 0xCC) >> 2 | (b & 0x33) << 2);
    return (UCHAR)((b & 0xAA) >> 1 | (b & 0x55) << 1);
}
static ULONG* Flg_load(ULONG No, INT Ck) {
    memset(Flg_words, 0, sizeof Flg_words);
    if (No >= PE_RE_FLAG_GROUPS) return Flg_words;
    const UCHAR* b = S.s->flags->bits[No];
    for (int k = 0; k < 32; k++) Flg_words[k >> 2] |= (ULONG)Flg_rev(b[k]) << (24 - 8 * (k & 3));
    /* the voice bit is the host's: its audio says whether a line is playing */
    if (Ck && No == PE_RE_FG_STATUS && S.s->host && S.s->host->voice) {
        const ULONG m = 0x80000000U >> (PE_RE_STAT_XA_VOICE & 0x1F);
        Flg_words[PE_RE_STAT_XA_VOICE >> 5] = S.s->host->voice(S.s->host->ctx)
            ? Flg_words[PE_RE_STAT_XA_VOICE >> 5] | m : Flg_words[PE_RE_STAT_XA_VOICE >> 5] & ~m;
    }
    return Flg_words;
}
static VOID Flg_store(ULONG No) {
    if (No >= PE_RE_FLAG_GROUPS) return;
    UCHAR* b = S.s->flags->bits[No];
    for (int k = 0; k < 32; k++) b[k] = Flg_rev((UCHAR)(Flg_words[k >> 2] >> (24 - 8 * (k & 3))));
}

/* A command stepped over (RE-Play's count of what it doesn't do) */
static VOID Sce_skip(UCHAR Code, unsigned Form) {
    if (S.s->host && S.s->host->skipped) S.s->host->skipped(S.s->host->ctx, Code, Form);
}

/* ESP.C, through pe_re_esp.c */
static ULONG Esp_call_v(int Variant, ULONG Bit, ULONG Dir, MATRIX* pMat, SVECTOR* pSv, SVECTOR* pSv2) {
    const int16_t sv[3] = {pSv->vx, pSv->vy, pSv->vz};
    const int16_t dv[3] = {pSv2 ? pSv2->vx : 0, pSv2 ? pSv2->vy : 0, pSv2 ? pSv2->vz : 0};
    if (!S.s->host || !S.s->host->esp) return 0xFF;
    return pe_re_esp_call(&S.s->run->esp, S.s->host->esp, Variant, Bit, Dir, *pMat, sv, pSv2 ? dv : NULL);
}
static ULONG Esp_call(ULONG Bit, LONG Dir, MATRIX* pMat, SVECTOR* pSv) {
    return Esp_call_v(PE_RE_ESP_CALL, Bit, (ULONG)Dir, pMat, pSv, NULL);
}
static ULONG Esp_call2(ULONG Bit, ULONG Dir, MATRIX* pMat, SVECTOR* pSv) {
    return Esp_call_v(PE_RE_ESP_CALL2, Bit, Dir, pMat, pSv, NULL);
}
static ULONG Esp_call3D(ULONG Bit, LONG Dir, MATRIX* pMat, SVECTOR* pSv, SVECTOR* pSv2) {
    return Esp_call_v(PE_RE_ESP_CALL3D, Bit, (ULONG)Dir, pMat, pSv, pSv2);
}
static ULONG Esp_call3D2(ULONG Bit, ULONG Dir, MATRIX* pMat, SVECTOR* pSv, SVECTOR* pSv2) {
    return Esp_call_v(PE_RE_ESP_CALL3D2, Bit, Dir, pMat, pSv, pSv2);
}
static VOID Esp_kill(ULONG Id, ULONG Type, MATRIX* pMat) { pe_re_esp_kill(&S.s->run->esp, Id, Type, pMat); }
static VOID Esp_kill2(ULONG Id2) { pe_re_esp_kill2(&S.s->run->esp, Id2); }
static VOID Esp_kill_all(VOID) { pe_re_esp_kill_all(&S.s->run->esp); }
static VOID Esp_ctrl(ULONG Id, ULONG Type, USHORT Routine, MATRIX* pMat) {
    pe_re_esp_ctrl(&S.s->run->esp, Id, Type, Routine, pMat);
}

/* Get_matrix's (kind, no) names the same matrix (pe_re_scd.c same_matrix) */
static int Mat_same(unsigned ka, unsigned na, unsigned kb, unsigned nb) {
    ka &= 0xFF, kb &= 0xFF, na &= 0xFF, nb &= 0xFF;
    if (ka != kb) return 0;
    if (ka & 0x80) return (ka & 0x60) != 0x40 || na == nb;
    return ka <= 2 || na == nb;
}

/* The latest 3D sprites, kept for the renderer (PeReLooks.espr3d) */
static VOID Espr3d_seen(const UCHAR* pData, int On2) {
    PeReLooks* lk = &S.s->run->looks;
    if (lk->nespr3d == PE_RE_ESPR3D)
        memmove(lk->espr3d, lk->espr3d + 1, sizeof lk->espr3d - sizeof *lk->espr3d), lk->nespr3d--;
    PeReEspr3d* e = &lk->espr3d[lk->nespr3d++];
    *e = (PeReEspr3d){.on2 = (uint8_t)On2, .arg = pData[1], .kind = pData[4], .target = (int8_t)pData[5],
                      .d0 = U16(pData + 2), .bit = U16(pData + 6), .dir_y = S16(pData + 20)};
    for (int k = 0; k < 3; k++) e->pos[k] = S16(pData + 8 + 2 * k), e->pos2[k] = S16(pData + 14 + 2 * k);
}

/* ---- SCE0.C ---------------------------------------------------------------------------------- */

VOID Event_init(SCE_TASK* pSce, ULONG Evt_no)
{
    UCHAR* pScd;  // base of the current script data
    UCHAR* D1;    // HOST: the event's script, NULL past the table

    pScd = Sce.pCScd;
    D1 = Sce_proc(Evt_no);
    pSce->Status = 1;
    pSce->Routine0 = 0;
    pSce->pS_SP = pSce->Stack[(SCHAR)pSce->Sub_ctr];
    pSce->Ifel_ctr[0] = -1;
    pSce->Loop_ctr[0] = -1;
    pSce->Data = D1 ? D1 : pScd;
    if (!D1) pSce->Status = 0;         // HOST: no such event, as RE-Play's reader has it
}

VOID Event_exec(ULONG Task_level, ULONG Evt_no)
{
    register ULONG* pSpd;       // walks the speed words of the task being cleared
    register ULONG i;           // words left to clear
    register SCE_TASK* pTask;   // task slot chosen for the event

    if (Sce.Type == 0)
    {
        if (Task_level >= 10)
        {
            // first free room-script task 2..9; the last one is reused when all are busy
            Task_level = 2;
            pTask = &Sce.Sce_task[Task_level];

            while (pTask->Status && Task_level != 9)
            {
                Task_level++;
                pTask++;

                if (Task_level >= 10) return;
            }
        }
    }
    else
    {
        if (Task_level >= 14)
        {
            Task_level = 10;
            pTask = &Sce.Sce_task[Task_level];

            for (; pTask->Status && Task_level != 13; pTask++)
            {
                Task_level++;

                if (Task_level >= 14) return;
            }
        }
    }

    pTask = Task_level < 14 ? &Sce.Sce_task[Task_level] : &Sce_spare;   // HOST: past 13 is past the array
    pTask->Sub_ctr = 0;
    // clear Spd_x .. Adspd_z (6 words)
    pSpd = (ULONG*)&pTask->Spd_x;
    i = 6;
    do
    {
        *pSpd++ = 0;
    } while (--i);

    Event_init(pTask, Evt_no);
    if (Task_level < 14 && Sce_mapped(Task_level))    // HOST: which procedure the task started on
        Sce_run_task(Task_level)->proc = (int16_t)Evt_no;
}

/* ---- the command functions ------------------------------------------------------------------- */

static ULONG Sce_call(SCE_TASK* pSce);
static int Sce_go(VOID);
static SCE_JMP_FUNC Sce_jmp_tbl[PE_RE2_OP_COUNT];

#pragma pack(push, 1)
PE_BYTES_VIEW_BEGIN                    // HOST: a view of script bytes, read at any address (pe_bytes.h)
typedef struct { UCHAR Dummy[2]; USHORT Ofs; } SCE_JMP_REC;
typedef struct { UCHAR Dummy[2]; USHORT Sleep_cnt; } SCE_SLEEP_REC;
typedef struct { UCHAR Dummy[2]; SHORT Brk_ofs; SHORT Lcnt; } SCE_FOR_REC;
typedef struct { UCHAR Dummy[2]; SHORT Brk_ofs; } SCE_BRK_REC;
typedef struct { SHORT Logic_op; UCHAR Op; } SCE_COND_REC;
typedef struct { UCHAR Dummy[2]; USHORT Brk_ofs; } SCE_SWITCH_REC;
typedef struct { UCHAR Dummy[2]; USHORT Ofs; SHORT Val; } SCE_CASE_REC;
typedef struct { UCHAR Dummy[4]; SHORT Jmp_ofs; } SCE_GOTO_REC;
typedef struct { UCHAR Dummy[2]; USHORT Bit; } SCE_CK_REC;
typedef struct { UCHAR Dummy[2]; USHORT Cmp_word; SHORT Cmp_val; } SCE_CMP_REC;
typedef struct { UCHAR Dummy[2]; SHORT Set_val; } SCE_SAVE_REC;
typedef struct { UCHAR Dummy[2]; USHORT Cmd_word; SHORT Imm; } SCE_CALC_REC;
typedef struct { UCHAR Dummy[2]; USHORT D0; UCHAR Dummy1[2]; USHORT Bit; SHORT vx, vy, vz; USHORT dir_y; } SCE_ESPR2_REC;
typedef struct { UCHAR Dummy[2]; USHORT D0; UCHAR Dummy1[2]; USHORT Bit; SHORT vx, vy, vz; SHORT Svec2[3]; SHORT dir_y; } SCE_ESPR3D_REC;
typedef struct { UCHAR Dummy[2]; USHORT D0; UCHAR Dummy1[2]; USHORT Bit; SHORT vx, vy, vz; SHORT Svec2[3]; USHORT dir_y; } SCE_ESPR3D2_REC;
typedef struct { UCHAR Dummy[4]; SHORT Dest_x; SHORT Dest_z; } SCE_PLC_DEST_REC;
typedef struct { UCHAR Dummy[2]; SHORT Px; SHORT Py; SHORT Pz; USHORT Attr; } SCE_PLC_NECK_REC;
PE_BYTES_VIEW_END
#pragma pack(pop)

/* SCE1.C */

ULONG Break_point(SCE_TASK* pSce)
{
    pSce->Data++;
    return 1;
}

ULONG Nop(SCE_TASK* pSce)
{
    pSce->Data++;
    return 1;
}

ULONG Evt_end(SCE_TASK* pSce)
{
    LONG Sub_ctr; // current subroutine nesting level (signed byte); 0 means the top-level script is ending
    UCHAR* D0; // return address popped from Ret_addr for the caller level
    LONG Ifel_ctr; // if/else nesting depth saved for the level being returned to

    Sub_ctr = (SCHAR)pSce->Sub_ctr;
    if (Sub_ctr != 0)
    {
        Sub_ctr--;
        D0 = pSce->Ret_addr[Sub_ctr];
        Ifel_ctr = (SCHAR)pSce->Ifel_ctr[Sub_ctr];
        pSce->Sub_ctr = Sub_ctr;
        pSce->Data = D0;
        pSce->pS_SP = &pSce->Stack[Sub_ctr][Ifel_ctr + 1];
        return 1;
    }
    pSce->Status = 0;
    return 2;
}

ULONG Evt_next(SCE_TASK* pSce)
{
    pSce->Data++;
    return 2;
}

ULONG Evt_chain(SCE_TASK* pSce)
{
    Event_init(pSce, (UINT)pSce->Data[3]);
    return 1;
}

ULONG Evt_exec(SCE_TASK* pSce)
{
    UCHAR* pData; // local alias for the opcode record at the script cursor
    UCHAR Evt_no; // event number to start
    UCHAR Task_level; // task level (slot priority) to start the event on

    pData = pSce->Data;
    Task_level = pData[1];
    Evt_no = pData[3];
    pSce->Data = pData + 4;
    Event_exec((UINT)Task_level, (UINT)Evt_no);
    return 1;
}

ULONG Evt_kill(SCE_TASK* pSce)
{
    Sce.Sce_task[pSce->Data[1]].Status = 0;
    pSce->Data += 2;
    return 1;
}

ULONG Ifel_ck(SCE_TASK* pSce)
{
    UCHAR* pData; // local alias for the opcode record at the script cursor
    ULONGPTR D0; // absolute address of the else/endif target, pushed on the if/else stack

    pData = pSce->Data;
    pSce->Data = pData + 4;
    D0 = (ULONGPTR)pSce->Data + ((SCE_JMP_REC*)pData)->Ofs;
    pSce->Ifel_ctr[(SCHAR)pSce->Sub_ctr]++;
    *pSce->pS_SP++ = D0;
    return 1;
}

ULONG Else_ck(SCE_TASK* pSce)
{
    pSce->pS_SP = pSce->pS_SP + -1;
    pSce->Data = pSce->Data + ((SCE_JMP_REC*)pSce->Data)->Ofs;
    pSce->Ifel_ctr[(SCHAR)pSce->Sub_ctr] = pSce->Ifel_ctr[(SCHAR)pSce->Sub_ctr] - 1;
    return 1;
}

ULONG Endif(SCE_TASK* pSce)
{
    pSce->pS_SP = pSce->pS_SP + -1;
    pSce->Data += 2;
    pSce->Ifel_ctr[(SCHAR)pSce->Sub_ctr] = pSce->Ifel_ctr[(SCHAR)pSce->Sub_ctr] - 1;
    return 1;
}

static ULONG Sleep(SCE_TASK* pSce)
{
    LONG Sub_idx;    // full-width signed index read from the signed Sub_ctr byte
    UCHAR Loop_cnt; // new loop level after pushing the sleep counter
    UCHAR* pData; // local alias for the opcode record at the script cursor

    pData = pSce->Data;
    Sub_idx = (SCHAR)pSce->Sub_ctr;
    pSce->Data = pData + 1;
    Loop_cnt = pSce->Loop_ctr[Sub_idx] + 1;
    pSce->Loop_ctr[Sub_idx] = Loop_cnt;
    pSce->Lcnt[Sub_idx][(SCHAR)Loop_cnt] = ((SCE_SLEEP_REC*)pData)->Sleep_cnt;
    return 1;
}

ULONG Sleeping(register SCE_TASK* pSce)
{
    register ULONG Sub_ctr; // current subroutine nesting level

    Sub_ctr = pSce->Sub_ctr;
    if (--pSce->Lcnt[Sub_ctr][pSce->Loop_ctr[Sub_ctr]] == 0)
    {
        pSce->Data += 3;
        pSce->Loop_ctr[Sub_ctr]--;
    }
    return 2;
}

ULONG Wsleep(SCE_TASK* pSce)
{
    pSce->Loop_ctr[(SCHAR)pSce->Sub_ctr] = pSce->Loop_ctr[(SCHAR)pSce->Sub_ctr] + 1;
    pSce->Data++;
    return 1;
}

ULONG Wsleeping(SCE_TASK* pSce)
{
    // HOST: (G.Status_flg & STAT_XA_VOICE) == 0 && (Moji.Mess_flg & 0x80) == 0, from the host
    const PeReSceHost* h = S.s->host;
    if (!(h && h->voice && h->voice(h->ctx)) && !(h && h->talking && h->talking(h->ctx)))
    {
        pSce->Data++;
        pSce->Loop_ctr[(SCHAR)pSce->Sub_ctr] = pSce->Loop_ctr[(SCHAR)pSce->Sub_ctr] - 1;
    }
    return 2;
}

ULONG For(register SCE_TASK* pSce)
{
    register ULONG D0; // break offset read from the loop header
    register ULONG Sub_ctr; // current subroutine nesting level (sign-extended)
    register ULONG Loop_ctr; // new loop level after the push
    register UCHAR* pData; // local alias for the loop header at the script cursor

    pData = pSce->Data;
    Sub_ctr = (SCHAR)pSce->Sub_ctr;
    if (((SCE_FOR_REC*)pData)->Lcnt != 0)
    {
        Loop_ctr = ++pSce->Loop_ctr[Sub_ctr];
        D0 = ((SCE_FOR_REC*)pData)->Brk_ofs;
        pSce->Lcnt[Sub_ctr][(SCHAR)Loop_ctr] = ((SCE_FOR_REC*)pData)->Lcnt;
        pData += 6;
        pSce->Data = pData;
        pSce->Lbreak[Sub_ctr][(SCHAR)Loop_ctr] = pData + (LONG)D0;
        pSce->Lstack[Sub_ctr][(SCHAR)Loop_ctr] = pData;
        pSce->Loop_if_class[Sub_ctr][(SCHAR)Loop_ctr] = pSce->Ifel_ctr[Sub_ctr];
    }
    else
    {
        D0 = ((SCE_FOR_REC*)pData)->Brk_ofs;
        pSce->Data = pData + (LONG)D0 + 6;
    }
    return 1;
}

ULONG For2(SCE_TASK* pSce)
{
    register ULONG D0; // break offset read from the loop header
    register ULONG Sub_ctr; // current subroutine nesting level
    register ULONG Loop_ctr; // new loop level after the push
    register UCHAR* pData; // local alias for the loop header at the script cursor

    pData = pSce->Data;
    Sub_ctr = pSce->Sub_ctr;
    if ((&G.SaveData.F_atari)[pData[5]])
    {
        Loop_ctr = ++pSce->Loop_ctr[Sub_ctr];
        D0 = ((SCE_BRK_REC*)pData)->Brk_ofs;
        pSce->Lcnt[Sub_ctr][Loop_ctr] = (&G.SaveData.F_atari)[pData[5]];
        pSce->Data = pData += 6;
        pSce->Lbreak[Sub_ctr][Loop_ctr] = pData + (LONG)D0;
        pSce->Lstack[Sub_ctr][Loop_ctr] = pData;
        pSce->Loop_if_class[Sub_ctr][Loop_ctr] = pSce->Ifel_ctr[Sub_ctr];
    }
    else
    {
        D0 = ((SCE_BRK_REC*)pData)->Brk_ofs;
        pSce->Data = pData + (LONG)D0 + 6;
    }
    return 1;
}

ULONG Next(SCE_TASK* pSce)
{
    ULONG Sub_idx; // current subroutine nesting level
    ULONG Loop_idx; // innermost loop level of that subroutine

    Sub_idx = pSce->Sub_ctr;
    Loop_idx = pSce->Loop_ctr[Sub_idx];
    if (--pSce->Lcnt[Sub_idx][Loop_idx])
    {
        pSce->Data = pSce->Lstack[Sub_idx][Loop_idx];
    }
    else
    {
        pSce->Data += 2;
        pSce->Loop_ctr[Sub_idx]--;
    }
    return 1;
}

static ULONG While_main(SCE_TASK* pSce, UCHAR* pData, UCHAR Ofs);

ULONG While(register SCE_TASK* pSce)
{
    register ULONG D0; // break offset read from the loop header
    register ULONG Loop_ctr; // new loop level after the push
    register ULONG Sub_ctr; // current subroutine nesting level
    register UCHAR* pData; // local alias for the loop header at the script cursor

    pData = pSce->Data;
    Sub_ctr = pSce->Sub_ctr;
    Loop_ctr = ++pSce->Loop_ctr[Sub_ctr];
    D0 = ((SCE_BRK_REC*)pData)->Brk_ofs;
    pSce->Lstack[Sub_ctr][Loop_ctr] = pData;
    pData += 4;
    pSce->Data = pData;
    pSce->Lbreak[Sub_ctr][Loop_ctr] = pData + (LONG)D0;
    pSce->Loop_if_class[Sub_ctr][Loop_ctr] = pSce->Ifel_ctr[Sub_ctr];
    if (While_main(pSce, pData, (SCHAR)pData[-3]) != 0)
    {
        return 1;
    }
    else
    {
        pSce->Data = pSce->Lbreak[Sub_ctr][Loop_ctr];
        pSce->Loop_ctr[Sub_ctr]--;
        return 1;
    }
}

ULONG Ewhile(SCE_TASK* pSce)
{
    SCHAR Sub_idx; // current subroutine nesting level (signed byte)

    Sub_idx = pSce->Sub_ctr;
    pSce->Data = pSce->Lstack[Sub_idx][pSce->Loop_ctr[Sub_idx]];
    pSce->Loop_ctr[Sub_idx] = pSce->Loop_ctr[Sub_idx] - 1;
    return 1;
}

ULONG Do(register SCE_TASK* pSce)
{
    register ULONG D0; // break offset read from the loop header
    register ULONG Sub_ctr; // current subroutine nesting level
    register ULONG Loop_ctr; // new loop level after the push
    register UCHAR* pData; // local alias for the loop header at the script cursor

    pData = pSce->Data;
    Sub_ctr = pSce->Sub_ctr;
    Loop_ctr = ++pSce->Loop_ctr[Sub_ctr];
    D0 = ((SCE_BRK_REC*)pData)->Brk_ofs;
    pData += 4;
    pSce->Data = pData;
    pSce->Lstack[Sub_ctr][Loop_ctr] = pData;
    pSce->Lbreak[Sub_ctr][Loop_ctr] = pData + (LONG)D0;
    pSce->Loop_if_class[Sub_ctr][Loop_ctr] = pSce->Ifel_ctr[Sub_ctr];
    return 1;
}

ULONG Edwhile(SCE_TASK* pSce)
{
    ULONG Sub_ctr; // current subroutine nesting level (sign-extended)
    UCHAR* pCmd; // start of this opcode record
    ULONG Ret; // result of the loop condition
    UCHAR* pData; // first condition term, just past the 2-byte opcode

    pCmd = pSce->Data;
    pData = pCmd + 2;
    pSce->Data = pData;
    Sub_ctr = (SCHAR)pSce->Sub_ctr;
    Ret = While_main(pSce, pData, pCmd[1]);
    if (Ret != 0)
    {
        pSce->Data = pSce->Lstack[Sub_ctr][pSce->Loop_ctr[Sub_ctr]];
        return 1;
    }
    else
    {
        pSce->Loop_ctr[Sub_ctr]--;
        return 1;
    }
}

static ULONG While_main(SCE_TASK* pSce, UCHAR* pData, UCHAR Ofs)
{
    SHORT Logic_op; // logic operator joining the current term to the previous result (0 = and, nonzero = or)
    UINT Ret; // accumulated condition result
    UINT Cmd_ret; // result of the condition term just executed
    UCHAR* pEnd; // end of the condition terms

    pEnd = pData + Ofs;
    Ret = Sce_call(pSce);                                // HOST: Sce_jmp_tbl[*pData], checked
    pData = pSce->Data;
    // HOST: and only while the terms stay before the end and the task runs (RE2: pData != pEnd)
    while (pData < pEnd && pSce->Status && Sce_in(pData, 3))
    {
        if (!Sce_go()) break;                            // HOST: a term counts as a command (pe_re_run_guard.h)
        Logic_op = ((SCE_COND_REC*)pData)->Logic_op;
        pData += 2;
        pSce->Data = pData;
        Cmd_ret = Sce_call(pSce);                        // HOST: Sce_jmp_tbl[Op], checked
        pData = pSce->Data;
        if (Logic_op != 0)
        {
            Ret |= Cmd_ret;
        }
        else
        {
            Ret &= Cmd_ret;
        }
    }
    if (pSce->Status && pData != pEnd) pSce->Data = pEnd;   // HOST: past the terms, as RE-Play's reader has it
    return Ret != 0;                                     // HOST: a yield counts as true, as RE-Play has it
}

ULONG Switch(register SCE_TASK* pSce)
{
    register ULONG D0; // break offset, then reused as the case skip offset
    register ULONG D1; // opcode byte of the current record, then the case value
    register ULONG D2; // value of the switched Sce_work variable
    register ULONG Work_no; // index of the switched variable
    register ULONG Sub_ctr; // current subroutine nesting level
    register ULONG Loop_ctr; // new loop level after the push
    register UCHAR* pData; // cursor over the case records

    pData = pSce->Data;
    Sub_ctr = pSce->Sub_ctr;
    Work_no = pData[1];
    D0 = ((SCE_SWITCH_REC*)pData)->Brk_ofs;
    Loop_ctr = ++pSce->Loop_ctr[Sub_ctr];
    pData += 4;
    pSce->Lbreak[Sub_ctr][Loop_ctr] = pData + D0;
    pSce->Loop_if_class[Sub_ctr][Loop_ctr] = pSce->Ifel_ctr[Sub_ctr];
    D2 = (ULONG)(LONG)(&G.SaveData.F_atari)[Work_no];
    while (1)
    {
        if (!Sce_in(pData, 6))                           // HOST: the cases ran off the script
        {
            pSce->Status = 0;
            return 2;
        }
        if ((D1 = *pData) == 21)
        {
            pData += 2;
            break;
        }
        if (D1 == 22)
        {
            pSce->Loop_ctr[Sub_ctr]--;
            pData += 2;
            break;
        }
        D0 = ((SCE_CASE_REC*)pData)->Ofs;
        D1 = (ULONG)(LONG)((SCE_CASE_REC*)pData)->Val;
        pData += 6;
        if (D2 == D1)
        {
            break;
        }
        pData += D0;
    }
    pSce->Data = pData;
    return 1;
}

ULONG Case(SCE_TASK* pSce)
{
    pSce->Data += 6;
    return 1;
}

ULONG Default(SCE_TASK* pSce)
{
    pSce->Data += 2;
    return 1;
}

ULONG Eswitch(SCE_TASK* pSce)
{
    pSce->Loop_ctr[(SCHAR)pSce->Sub_ctr] = pSce->Loop_ctr[(SCHAR)pSce->Sub_ctr] - 1;
    pSce->Data += 2;
    return 1;
}

ULONG Goto(SCE_TASK* pSce)
{
    ULONG Sub_idx; // current subroutine nesting level (sign-extended)
    UCHAR Ifel_val; // if/else depth to restore at the target
    UCHAR Loop_val; // loop level to restore at the target
    LONG Jmp_ofs; // signed jump offset from the record start
    UCHAR* pData; // local alias for the opcode record at the script cursor

    Sub_idx = (SCHAR)pSce->Sub_ctr;
    pData = pSce->Data;
    Ifel_val = pData[1];
    Loop_val = pData[2];
    Jmp_ofs = ((SCE_GOTO_REC*)pData)->Jmp_ofs;
    pSce->Ifel_ctr[Sub_idx] = Ifel_val;
    pSce->pS_SP = pSce->Stack[Sub_idx] + ((SCHAR)Ifel_val + 1);
    pSce->Loop_ctr[Sub_idx] = Loop_val;
    pSce->Data = pData + Jmp_ofs;
    return 1;
}

ULONG Gosub(SCE_TASK* pSce)
{
    register ULONG D0; // index of the target subroutine in the script offset table
    register ULONG Sub_ctr; // subroutine nesting level, incremented for the call
    register UCHAR* pData; // script cursor, then the subroutine table

    pData = pSce->Data;
    Sub_ctr = pSce->Sub_ctr;
    D0 = pData[1];
    pData += 2;
    pSce->Ret_addr[Sub_ctr] = pData;
    Sub_ctr++;
    pSce->Ifel_ctr[Sub_ctr] = -1;
    pSce->Loop_ctr[Sub_ctr] = -1;
    pSce->pS_SP = pSce->Stack[Sub_ctr];
    pData = Sce.pCScd;
    pSce->Data = pData + U16(pData + 2 * D0);           // HOST: ((USHORT*)pData)[D0], unaligned
    pSce->Sub_ctr = Sub_ctr;
    return 1;
}

ULONG Return(SCE_TASK* pSce)
{
    SCHAR Sub_idx; // caller subroutine nesting level

    Sub_idx = (SCHAR)(pSce->Sub_ctr - 1);
    pSce->Sub_ctr = Sub_idx;
    pSce->Data = pSce->Ret_addr[Sub_idx];
    pSce->pS_SP = pSce->Stack[Sub_idx] + ((SCHAR)pSce->Ifel_ctr[Sub_idx] + 1);
    return 1;
}

ULONG Break(SCE_TASK* pSce)
{
    INT Sub_idx; // current subroutine nesting level
    INT Loop_idx; // innermost loop level being left

    Sub_idx = (SCHAR)pSce->Sub_ctr;
    Loop_idx = pSce->Loop_ctr[Sub_idx];
    pSce->Data = pSce->Lbreak[Sub_idx][Loop_idx];
    pSce->Ifel_ctr[Sub_idx] = pSce->Loop_if_class[Sub_idx][Loop_idx];
    pSce->Loop_ctr[Sub_idx] = Loop_idx - 1;
    return 1;
}

ULONG Work_copy(SCE_TASK* pSce)
{
    ULONG Dst_ofs; // byte offset from the end of the record to the destination
    UCHAR* pData; // local alias for the opcode record at the script cursor
    UCHAR D0; // source Sce_work variable number
    UCHAR D2; // nonzero stores a halfword, zero stores a byte

    pData = pSce->Data;
    D0 = pData[1];
    Dst_ofs = pData[2];
    D2 = pData[3];
    pData += 4;
    pSce->Data = pData;
    if (!Sce_in(pData + Dst_ofs, D2 ? 2 : 1)) return 1; // HOST: past the script's end
    if (D2 != 0)
    {
        W16(pData + Dst_ofs, G.SaveData.Sce_work[D0 - 4]);   // HOST: *(SHORT*), unaligned
    }
    else
    {
        pData[Dst_ofs] = (UCHAR)G.SaveData.Sce_work[D0 - 4];
    }
    {
        /* HOST: kept in run->patch, which the next frames' copy is made from (Sce_copy) */
        PeReScdRun* r = S.s->run;
        const ULONG at = Sce_ofs(pData + Dst_ofs);
        int k = (int)((at * 2654435761u) >> 23) & (PE_RE_PATCHES - 1);
        while (r->patch[k].at && r->patch[k].at != at) k = (k + 1) & (PE_RE_PATCHES - 1);
        if (r->patch[k].at == at || (!r->patch[k].at && r->npatch < PE_RE_PATCHES - 1)) {
            if (!r->patch[k].at) r->npatch++;
            r->patch[k].at = at, r->patch[k].value = G.SaveData.Sce_work[D0 - 4], r->patch[k].wide = D2 != 0;
        }
    }
    return 1;
}

ULONG Ck(SCE_TASK* pSce)
{
    UCHAR* pData; // local alias for the opcode record at the script cursor
    LONG D0; // Flg_addr index
    LONG D1; // flag bit selector
    LONG D2; // result (1 when the tested bit is set; inverted when the selector high byte is 0)
    ULONG* pFlg; // flag word containing the tested bit

    pData = pSce->Data;
    D0 = pData[1];
    D1 = ((SCE_CK_REC*)pData)->Bit;
    pSce->Data = pData + 4;
    pFlg = Flg_load(D0, 1) + ((D1 >> 5) & 7);          // HOST: Flg_addr[D0], from RE-Play's flags
    if (*pFlg & (0x80000000U >> (D1 & 0x1F)))
    {
        D2 = 1;
    }
    else
    {
        D2 = 0;
    }
    if ((D1 >> 8) == 0)
    {
        D2 ^= 1;
    }
    return D2;
}

ULONG Set(SCE_TASK* pSce)
{
    UCHAR* pData; // local alias for the opcode record at the script cursor
    UCHAR D0; // Flg_addr index
    LONG D1; // flag bit number
    LONG D2; // operation (0 = clear, 1 = set, 7 = toggle)
    ULONG* pFlg; // flag word containing the bit
    ULONG Top; // mask of the most significant bit, shifted right by Bit
    LONG Bit; // bit position within the flag word

    pData = pSce->Data;
    D0 = pData[1];
    D1 = pData[2];
    D2 = pData[3];
    pSce->Data = pData + 4;
    pFlg = Flg_load(D0, 0) + (D1 >> 5);                // HOST: Flg_addr[D0], from RE-Play's flags
    Bit = D1 & 0x1F;
    Top = 0x80000000U;
    switch (D2)
    {
    case 0:
        *pFlg &= ~(Top >> Bit);
        Flg_store(D0);                                   // HOST: back into RE-Play's flags
        return 1;
    case 1:
        *pFlg |= Top >> Bit;
        Flg_store(D0);                                   // HOST
        return 1;
    case 7:
        *pFlg ^= Top >> Bit;
        Flg_store(D0);                                   // HOST
        return 1;
    }
    return 1;
}

ULONG Cmp(SCE_TASK* pSce)
{
    LONG Cmp_val; // value to compare against
    LONG Var_val; // current value of the Sce_work variable
    UINT Cmp_word; // packed comparison operator (high byte) and variable number (low byte)
    UCHAR* pData; // local alias for the opcode record at the script cursor
    UINT Var_no; // Sce_work variable number (variables start at 4)

    pData = pSce->Data;
    Cmp_word = ((SCE_CMP_REC*)pData)->Cmp_word;
    Cmp_val = ((SCE_CMP_REC*)pData)->Cmp_val;
    pSce->Data = pData + 6;
    Var_no = Cmp_word & 0xFF;
    Var_val = G.SaveData.Sce_work[(INT)Var_no - 4];
    switch (Cmp_word >> 8)
    {
    case PE_RE2_CMP_EQ:
        return (ULONG)(Var_val == Cmp_val);
    case PE_RE2_CMP_GT:
        return (ULONG)(Cmp_val < Var_val);
    case PE_RE2_CMP_GE:
        return (Var_val < Cmp_val) ^ 1;
    case PE_RE2_CMP_LT:
        return (ULONG)(Var_val < Cmp_val);
    case PE_RE2_CMP_LE:
        return (Cmp_val < Var_val) ^ 1;
    case PE_RE2_CMP_NE:
        return (ULONG)(Var_val != Cmp_val);
    case PE_RE2_CMP_AND:
        return (ULONG)((Var_val & Cmp_val) != 0);
    }
    return 0;                                            // HOST: RE2 returns whatever was left in v0
}

ULONG Save(SCE_TASK* pSce)
{
    UCHAR Var_no; // destination Sce_work variable number (variables start at 4)
    LONG Set_val; // value to store
    UCHAR* pData; // local alias for the opcode record at the script cursor

    pData = pSce->Data;
    Var_no = pData[1];
    Set_val = ((SCE_SAVE_REC*)pData)->Set_val;
    pSce->Data = pData + 4;
    G.SaveData.Sce_work[Var_no - 4] = (SHORT)Set_val;
    return 1;
}

ULONG Copy(SCE_TASK* pSce)
{
    UCHAR Dst_no; // destination Sce_work variable number
    UCHAR Src_no; // source Sce_work variable number
    UCHAR* pData; // local alias for the opcode record at the script cursor

    pData = pSce->Data;
    Dst_no = pData[1];
    Src_no = pData[2];
    pSce->Data = pData + 3;
    G.SaveData.Sce_work[Dst_no - 4] = G.SaveData.Sce_work[Src_no - 4];
    return 1;
}

VOID Calc_branch(ULONG Exp, SHORT* Ans, LONG Num)
{
    LONG Value; // new value to store through Ans

    switch (Exp)
    {
    case PE_RE2_CALC_ADD:
        Value = (USHORT)*Ans + Num;
        break;
    case PE_RE2_CALC_SUB:
        Value = (USHORT)*Ans - Num;
        break;
    case PE_RE2_CALC_MUL:
        *Ans = (SHORT)(*Ans * Num);
        return;
    case PE_RE2_CALC_DIV:
        *Ans = (SHORT)(Num ? *Ans / Num : 0);           // HOST: the R3000 traps on 0 (break 0x1C00)
        return;
    case PE_RE2_CALC_MOD:
        *Ans = (SHORT)(Num ? *Ans % Num : 0);           // HOST: as above
        return;
    case PE_RE2_CALC_OR:
        Value = (USHORT)*Ans | Num;
        break;
    case PE_RE2_CALC_AND:
        Value = (USHORT)*Ans & Num;
        break;
    case PE_RE2_CALC_XOR:
        Value = (USHORT)*Ans ^ Num;
        break;
    case PE_RE2_CALC_NOT:
        Value = ~(USHORT)*Ans;
        break;
    // HOST: the R3000 shifts by the low 5 bits of the count (sllv, srlv, srav); C leaves the rest undefined
    case PE_RE2_CALC_SL:
        Value = (LONG)((ULONG)(USHORT)*Ans << (Num & 31));
        break;
    case PE_RE2_CALC_SR_16BIT:
        Value = (INT)(USHORT)*Ans >> (Num & 31);
        break;
    case PE_RE2_CALC_SR_32BIT:
        Value = (INT)*Ans >> (Num & 31);
        break;
    default:
        return;
    }
    *Ans = (SHORT)Value;
}

ULONG Calc(SCE_TASK* pSce)
{
    LONG Imm; // immediate operand
    USHORT Cmd_word; // packed operation (low byte) and destination variable (high byte)
    UCHAR* pData; // local alias for the opcode record at the script cursor

    pData = pSce->Data;
    Cmd_word = ((SCE_CALC_REC*)pData)->Cmd_word;
    Imm = ((SCE_CALC_REC*)pData)->Imm;
    pSce->Data = pData + 6;
    Calc_branch(Cmd_word & 0xFF, G.SaveData.Sce_work + ((Cmd_word >> 8) - 4), (INT)Imm);
    return 1;
}

ULONG Calc2(SCE_TASK* pSce)
{
    LONG Op_no; // calculation operation number
    LONG Dst_no; // destination Sce_work variable number
    LONG Src_val; // operand read from a Sce_work variable
    UCHAR* pData; // local alias for the opcode record at the script cursor

    pData = pSce->Data;
    Op_no = pData[1];
    Dst_no = pData[2];
    Src_val = G.SaveData.Sce_work[pData[3] - 4];
    pSce->Data = pData + 4;
    Calc_branch(Op_no, G.SaveData.Sce_work + (Dst_no - 4), Src_val);
    return 1;
}

/* MAIN.H's Bg_chg_flg: 1 has Swap_Cbuff draw the new cut's picture. HOST: RE-Play's
 * PeReScdRun.picture_kept is its opposite once a cut has changed; Was_kept is what it was before. */
static struct
{
    UCHAR Bg_chg_flg;
    UCHAR Was_kept;                    // HOST
} Main;

/* HOST: CUT.C Cut_change: RE-Play's camera follows (the session draws it), and
 * STAT_BG_JUST_DRAWN's frames start over (PeReScdRun.bg_drawn) */
static VOID Cut_change(ULONG Cut_no)
{
    PeReScdRun* r = S.s->run;
    Main.Was_kept = (UCHAR)r->picture_kept;
    r->cut_old = Sce.Cut_old;
    r->camera_old = r->camera;
    r->camera = (int)Cut_no;
    S.s->flags->work[PE_RE_WORK_CUT] = (int16_t)Cut_no;   // a script may test it in this same frame
    r->bg_drawn = 2, r->bg_camera = (int)Cut_no;
    r->cut_stale = 0;                                   // the switch zones are searched again (Ccut_search)
}

/* HOST: with Bg_chg_flg cleared, the camera number moved on and the picture and view stay, until a
 * cut that draws its own (kept only if it was kept or the number really moved) */
static VOID Cut_picture(VOID)
{
    PeReScdRun* r = S.s->run;
    r->picture_kept = !Main.Bg_chg_flg && (Main.Was_kept || r->camera_old != r->camera);
}

VOID Cut_chg_main(ULONG Cut_no);

ULONG Cut_chg(SCE_TASK* pSce)
{
    ULONG D0; // cut number in bits 0-6, bit 7 set to clear Bg_chg_flg afterwards
    ULONG* pStatus_flg; // local alias for G.Status_flg

    /*
        The address of G.Status_flg is cached in a local pointer and used both
        before and after the Cut_chg_main call.
    */
    G_status_load();                                     // HOST
    pStatus_flg = &G.Status_flg;
    *pStatus_flg |= STAT_CAM_LOCK;
    D0 = pSce->Data[1];
    Cut_chg_main(D0 & 0x7F);
    *pStatus_flg |= STAT_BG_JUST_DRAWN;
    if ((D0 & 0x80) != 0)
    {
        Main.Bg_chg_flg = 0;
    }
    G_status_store();                                    // HOST
    Cut_picture();                                       // HOST
    pSce->Data += 2;
    return 1;
}

ULONG Cut_old(SCE_TASK* pSce)
{
    G_status_load();                                     // HOST
    Cut_chg_main((UINT)Sce.Cut_old);
    G.Status_flg = (G.Status_flg | STAT_BG_JUST_DRAWN) & ~STAT_CAM_LOCK;
    G_status_store();                                    // HOST
    Cut_picture();                                       // HOST
    pSce->Data++;
    return 1;
}

VOID Cut_chg_main(ULONG Cut_no)
{
    /*
        The previous cut is copied from the SHORT field as a whole halfword before the new
        cut is stored, then kept as only its low byte in Sce.Cut_old.
    */
    Sce.Cut_old = G.SaveData.Cut_no;
    G.SaveData.Cut_no = Cut_no;
    Main.Bg_chg_flg = 1;
    Cut_change(Cut_no);
}

ULONG Aot_set(SCE_TASK* pSce)
{
    SCE_AOT** ppAot; // slot in G.Sce_aot for this AOT number

    ppAot = &G.Sce_aot[pSce->Data[1]];
    if (*ppAot == (SCE_AOT*)0x0)
    {
        G.nSce_aot++;
    }
    *ppAot = (SCE_AOT*)(pSce->Data + 2);
    pSce->Data += 0x14;
    return 1;
}

ULONG Aot_set_4p(SCE_TASK* pSce)
{
    SCE_AOT** ppAot; // slot in G.Sce_aot for this AOT number

    ppAot = &G.Sce_aot[pSce->Data[1]];
    if (*ppAot == (SCE_AOT*)0x0)
    {
        G.nSce_aot++;
    }
    *ppAot = (SCE_AOT*)(pSce->Data + 2);
    // HOST: pSce->Data[3] |= SCE_POINT4; RE-Play's script is read-only, and its zones are told
    // four-cornered by the opcode (pe_imp_rdt.c reads the record that way)
    pSce->Data += 0x1C;
    return 1;
}

ULONG Door_aot_set(SCE_TASK* pSce)
{
    SCE_AOT** ppAot; // slot in G.Sce_aot for this AOT number

    /*
        The address of the Sce_aot slot is formed once and reused for both the
        empty-slot test and the store of the new AOT pointer.
    */
    ppAot = &G.Sce_aot[pSce->Data[1]];
    if (*ppAot == (SCE_AOT*)0x0)
    {
        G.nSce_aot++;
    }
    *ppAot = (SCE_AOT*)(pSce->Data + 2);
    pSce->Data += 0x20;
    return 1;
}

ULONG Door_aot_set_4p(SCE_TASK* pSce)
{
    SCE_AOT** ppAot; // slot in G.Sce_aot for this AOT number

    // The address of the Sce_aot slot is formed once and used for both the NULL test and the store.
    ppAot = &G.Sce_aot[pSce->Data[1]];
    if (*ppAot == (SCE_AOT*)0x0)
    {
        G.nSce_aot++;
    }
    *ppAot = (SCE_AOT*)(pSce->Data + 2);
    // HOST: pSce->Data[3] |= SCE_POINT4; as in Aot_set_4p
    pSce->Data += 0x28;
    return 1;
}

ULONG Cut_be_set(register SCE_TASK* pSce)
{
    register ULONG D0; // from-cut number to find, then the entry offset
    register ULONG Be_val; // Be_flg value to store
    register VCUT* pCcut = ROOM_PTR(G.pRoom, pVcut); // cursor over the room cut table

    D0 = pSce->Data[1];
    while (pCcut->Fcut != D0)
    {
        if (pCcut == &Vcut_room[Vcut_count]) break;      // HOST: RE2 searches on past the table
        pCcut++;
    }

    D0 = pSce->Data[2];
    Be_val = pSce->Data[3];
    pCcut += D0;
    if (pCcut >= &Vcut_room[Vcut_count]) pCcut = &Vcut_room[Vcut_count];   // HOST: not a zone kept
    pCcut->Be_flg = Be_val;

    pSce->Data += 4;
    return 1;
}

ULONG Cut_auto(SCE_TASK* pSce)
{
    G_status_load();                                     // HOST
    if (pSce->Data[1] == 1)
    {
        G.Status_flg &= ~STAT_CAM_LOCK;
    }
    else
    {
        G.Status_flg |= STAT_CAM_LOCK;
    }
    G_status_store();                                    // HOST
    pSce->Data += 2;
    return 1;
}

ULONG Work_set(SCE_TASK* pSce)
{
    UCHAR Kind; // work area kind to select
    UCHAR* pData; // local alias for the opcode record at the script cursor
    INT Idx; // index within the selected kind (signed)

    pData = pSce->Data;
    // The twelve speed fields are cleared as six word stores; each ULONG store below clears two adjacent SHORT fields.
    *(ULONG*)&pSce->Spd_x = 0;
    *(ULONG*)&pSce->Spd_z = 0;
    *(ULONG*)&pSce->Dspd_y = 0;
    *(ULONG*)&pSce->Aspd_x = 0;
    *(ULONG*)&pSce->Aspd_z = 0;
    *(ULONG*)&pSce->Adspd_y = 0;
    Kind = pData[1];
    Idx = (INT)(SCHAR)pData[2];
    pSce->Data = pData + 3;
    // HOST: G.pEnemy[0], [1], [Idx + 2], G.Ob_model + Idx and pDwork[Idx] are RE-Play's work slots
    // 0, 1, 2 + Idx (16 enemies), 18 + Idx (32 objects) and 50 + Idx (14 doors); past those, no work.
    // Enemy -1 is the partner, G.pEnemy[1]: 5-01 moves her that way
    switch (Kind)
    {
    case WORK_TYPE_PLAYER:
        pSce->pWork = Em_of(0);
        break;
    case WORK_TYPE_SUB_PLAYER:
        pSce->pWork = Em_of(1);
        break;
    case WORK_TYPE_ENEMY:
        pSce->pWork = Idx >= -1 && Idx < 16 ? Em_of(Idx + 2) : Em_none;
        break;
    case WORK_TYPE_OBJECT:
        pSce->pWork = Idx >= 0 && Idx < 32 ? Em_of(Idx + 18) : Em_none;
        break;
    case WORK_TYPE_DOOR:
        pSce->pWork = Idx >= 0 && Idx < 14 ? Em_of(Idx + 50) : Em_none;
        break;
    }
    return 1;
}

// Speed record: USHORT value at +2
PE_BYTES_VIEW_BEGIN                    // HOST: a view of script bytes, read at any address (pe_bytes.h)
typedef struct
{
    UCHAR Dummy[2]; // unused opcode/operand bytes, already consumed by index
    USHORT Spd_val; // speed value
} SCE_SPEED_REC;
PE_BYTES_VIEW_END

ULONG Speed_set(SCE_TASK* pSce)
{
    UCHAR Spd_idx; // index of the speed field to set
    USHORT Spd_val; // new speed value
    UCHAR* pData; // local alias for the opcode record at the script cursor

    pData = pSce->Data;
    Spd_idx = pData[1];
    Spd_val = ((SCE_SPEED_REC*)pData)->Spd_val;
    pSce->Data = pData + 4;
    // Spd_x, Spd_y, Spd_z, Dspd_x ... Adspd_z are consecutive SHORTs in SCE_TASK
    if (Spd_idx < 12)                                    // HOST: RE2 writes on past Adspd_z
        ((SHORT*)&pSce->Spd_x)[Spd_idx] = (SHORT)Spd_val;
    return 1;
}

ULONG Add_speed(SCE_TASK* pSce)
{
    ULONG S0; // X speed, then X rotation speed
    ULONG S1; // Y speed, then Y rotation speed
    ULONG S2; // Z speed, then Z rotation speed
    ENEMY_WORK* pEm; // work area being moved

    pEm = pSce->pWork;
    S0 = pSce->Spd_x;
    S1 = pSce->Spd_y;
    S2 = pSce->Spd_z;
    pEm->Pos_x += S0;
    pEm->Pos_y += S1;
    pEm->Pos_z += S2;
    S0 = pSce->Dspd_x;
    S1 = pSce->Dspd_y;
    S2 = pSce->Dspd_z;
    pEm->Cdir_x += S0;
    pEm->Cdir_y += S1;
    pEm->Cdir_z += S2;
    Em_moved(pSce);                                      // HOST
    pSce->Data++;
    return 1;
}

ULONG Add_aspeed(SCE_TASK* pSce)
{
    pSce->Spd_x += pSce->Aspd_x;
    pSce->Spd_y += pSce->Aspd_y;
    pSce->Spd_z += pSce->Aspd_z;
    pSce->Dspd_x += pSce->Adspd_x;
    pSce->Dspd_y += pSce->Adspd_y;
    pSce->Dspd_z += pSce->Adspd_z;
    pSce->Data++;
    return 1;
}

// Pos_set record: SHORT Pos_x at +2, SHORT Pos_y_s and Pos_z_s at +4, +6.
PE_BYTES_VIEW_BEGIN                    // HOST: a view of script bytes, read at any address (pe_bytes.h)
typedef struct
{
    UCHAR Dummy[2]; // unused opcode/operand bytes, already consumed by index
    SHORT Pos_x; // new X position
    SHORT Pos_y_s; // new Y position
    SHORT Pos_z_s; // new Z position
} SCE_POS_REC;
PE_BYTES_VIEW_END

ULONG Pos_set(SCE_TASK* pSce)
{
    LONG S0; // new X position
    LONG S1; // new Y position
    LONG S2; // new Z position
    UCHAR* pData; // local alias for the opcode record at the script cursor
    ENEMY_WORK* pEm; // work area being moved

    pData = pSce->Data;
    pEm = pSce->pWork;
    S0 = ((SCE_POS_REC*)pData)->Pos_x;
    S1 = ((SCE_POS_REC*)pData)->Pos_y_s;
    S2 = ((SCE_POS_REC*)pData)->Pos_z_s;
    pData += 8;
    pEm->Pos_x = S0;
    pEm->Pos_y = S1;
    pEm->Pos_z = S2;
    Em_moved(pSce);                                      // HOST
    pSce->Data = pData;
    return 1;
}

// Dir_set record: SHORT Cdir_x at +2, SHORT Dir_y_s and Dir_z_s at +4, +6.
PE_BYTES_VIEW_BEGIN                    // HOST: a view of script bytes, read at any address (pe_bytes.h)
typedef struct
{
    UCHAR Dummy[2]; // unused opcode/operand bytes, already consumed by index
    SHORT Cdir_x; // new direction X
    SHORT Dir_y_s; // new direction Y
    SHORT Dir_z_s; // new direction Z
} SCE_DIR_REC;
PE_BYTES_VIEW_END

ULONG Dir_set(SCE_TASK* pSce)
{
    LONG Cdir_x;        // Cdir_x read from the record (kept signed; a direct copy loads it unsigned)
    LONG Dir_y_s;       // Cdir_y source, read from the record
    LONG Dir_z_s;       // Cdir_z source, read from the record
    UCHAR* pData; // local alias for the opcode record at the script cursor
    ENEMY_WORK* pEm; // work area being turned

    pData = pSce->Data;
    pEm = pSce->pWork;
    Dir_y_s = ((SCE_DIR_REC*)pData)->Dir_y_s;
    Dir_z_s = ((SCE_DIR_REC*)pData)->Dir_z_s;
    Cdir_x = ((SCE_DIR_REC*)pData)->Cdir_x;
    pEm->Cdir_x = Cdir_x;
    pEm->Cdir_y = Dir_y_s;
    pEm->Cdir_z = Dir_z_s;
    Em_moved(pSce);                                      // HOST
    pSce->Data = pData + 8;
    return 1;
}

// Member_set record: SHORT value at +2
PE_BYTES_VIEW_BEGIN                    // HOST: a view of script bytes, read at any address (pe_bytes.h)
typedef struct
{
    UCHAR Dummy[2]; // unused opcode/operand bytes, already consumed by index
    SHORT D0; // value to store in the member field
} SCE_MEMBER_SET_REC;
PE_BYTES_VIEW_END

ULONG Member_set(SCE_TASK* pSce)
{
    Member_set_branch(pSce->pWork, (UINT)pSce->Data[1], (INT)((SCE_MEMBER_SET_REC*)pSce->Data)->D0);
    Em_moved(pSce);                                      // HOST
    pSce->Data += 4;
    return 1;
}

ULONG Member_set2(SCE_TASK* pSce)
{
    Member_set_branch(pSce->pWork, (UINT)pSce->Data[1], (INT)G.SaveData.Sce_work[pSce->Data[2] - 4]);
    Em_moved(pSce);                                      // HOST
    pSce->Data += 3;
    return 1;
}

VOID Member_set_branch(ENEMY_WORK* pW, ULONG Member, LONG D0)
{
    switch (Member)
    {
    case MEMBER_BE_FLAG0:       *(USHORT*)&pW->Be_flg = D0; break;
    case MEMBER_BE_FLAG1:       *((USHORT*)&pW->Be_flg + 1) = D0; break;
    case MEMBER_ROUTINE0:       pW->Routine_0 = D0; break;
    case MEMBER_ROUTINE1:       pW->Routine_1 = D0; break;
    case MEMBER_ROUTINE2:       pW->Routine_2 = D0; break;
    case MEMBER_ROUTINE3:       pW->Routine_3 = D0; break;
    case MEMBER_ID:             pW->Id = D0; break;
    case MEMBER_TYPE:           pW->Type = D0; break;
    case MEMBER_AT_OBJ_NO:      pW->At_obj_no = D0; break;
    case MEMBER_AT_SCE_NO:      pW->At_sce_no = D0; break;
    case MEMBER_ATTRIBUTE:      pW->Attribute = D0; break;
    case MEMBER_POS_X:          pW->Pos_x = D0; break;
    case MEMBER_POS_Y:          pW->Pos_y = D0; break;
    case MEMBER_POS_Z:          pW->Pos_z = D0; break;
    case MEMBER_CDIR_X:         pW->Cdir_x = D0; break;
    case MEMBER_CDIR_Y:         pW->Cdir_y = D0; break;
    case MEMBER_CDIR_Z:         pW->Cdir_z = D0; break;
    case MEMBER_NFLOOR:         pW->nFloor = D0; break;
    case MEMBER_STATUS_FLAG:    pW->Status_flg = D0; break;
    case MEMBER_GROUND:         pW->Ground = D0; break;
    case MEMBER_DEST_X:         pW->Dest_x = D0; break;
    case MEMBER_DEST_Z:         pW->Dest_z = D0; break;
    case MEMBER_SCE_FLAG:       pW->Sce_flg = D0; break;
    case MEMBER_SCE_FREE0:      pW->Sce_free0 = D0; break;
    case MEMBER_SCE_FREE1:      pW->Sce_free1 = D0; break;
    case MEMBER_SCE_FREE2:      pW->Sce_free2 = D0; break;
    case MEMBER_SCE_FREE3:      pW->Sce_free3 = D0; break;
    case MEMBER_SPD_X_BYTE:     *(UCHAR*)&pW->Spd_x = D0; break;
    case MEMBER_SPD_X:          pW->Spd_x = D0; break;
    case MEMBER_SPD_Y:          pW->Spd_y = D0; break;
    case MEMBER_SPD_Z:          pW->Spd_z = D0; break;
    case MEMBER_HOKAN_FLAG:     pW->Hokan_flg = D0; break;
    case MEMBER_OFS_X:          pW->Atd[0].Ofs_x = D0; break;
    case MEMBER_OFS_Y:          pW->Atd[0].Ofs_y = D0; break;
    case MEMBER_OFS_Z:          pW->Atd[0].Ofs_z = D0; break;
    case MEMBER_AT_W:           pW->Atd[0].At_w = D0; break;
    case MEMBER_AT_H:           pW->Atd[0].At_h = D0; break;
    case MEMBER_AT_D:           pW->Atd[0].At_d = D0; break;
    case MEMBER_PARTS0_POS_Y:   pW->Parts0_pos_y = D0; break;
    case MEMBER_SCA_OLD_X:      pW->Sca_old_x = D0; break;
    case MEMBER_SCA_OLD_Z:      pW->Sca_old_z = D0; break;
    case MEMBER_FREE1:          *(USHORT*)&pW->Free[1] = D0; break;
    case MEMBER_FREE2:          *((USHORT*)&pW->Free[1] + 1) = D0; break;
    case MEMBER_DAMAGE_CNT:     pW->Damage_cnt = D0; break;
    }
}

ULONG Member_copy(SCE_TASK* pSce)
{
    /*
        The SCE record is { opcode, destination, member }. Both operand bytes are read signed; plain
        char is unsigned in this build, so the record pointer is signed char. The destination selects
        Sce_work[Dst_no - 4] directly.
    */
    ULONG Dst_no; // destination Sce_work variable number
    ULONG Mem_no; // member number to read
    SCHAR* pData; // local alias for the opcode record at the script cursor

    pData = (SCHAR*)pSce->Data;
    Dst_no = pData[1];
    Mem_no = pData[2];
    pSce->Data = (UCHAR*)(pData + 3);
    // HOST: a destination past 0x7F reads as a byte, inside RE-Play's 256 work variables
    G.SaveData.Sce_work[(UCHAR)Dst_no - 4] = (SHORT)Load_member_branch(pSce->pWork, Mem_no);
    return 1;
}

// Member_cmp record: USHORT comparison word at +2 and SHORT value at +4.
PE_BYTES_VIEW_BEGIN                    // HOST: a view of script bytes, read at any address (pe_bytes.h)
typedef struct
{
    UCHAR Dummy[2]; // unused opcode/operand bytes, already consumed by index
    USHORT Cmp_word; // comparison operator and variable number, packed
    SHORT Cmp_val; // value to compare against
} SCE_MEMBER_CMP_REC;
PE_BYTES_VIEW_END

ULONG Member_cmp(SCE_TASK* pSce)
{
    INT Cmp_word; // packed comparison operator (high byte) and member number (low byte)
    UCHAR* pData; // local alias for the opcode record at the script cursor
    UINT Mem_val; // current value of the member
    ULONG Ret; // result; also the range-check flag for the operator
    INT Cmp_op; // comparison operator
    UINT Cmp_val; // value to compare against

    pData = pSce->Data;
    Cmp_word = ((SCE_MEMBER_CMP_REC*)pData)->Cmp_word;
    Cmp_val = (UINT)((SCE_MEMBER_CMP_REC*)pData)->Cmp_val;
    pSce->Data = pData + 6;
    Mem_val = Load_member_branch(pSce->pWork, Cmp_word & 0xFF);
    Cmp_op = Cmp_word >> 8;
    Ret = (ULONG)((UINT)Cmp_op < 7);
    if (Ret != 0)
    {
        switch (Cmp_op)
        {
        case CMP_EQ:  return (ULONG)(Mem_val == Cmp_val);
        case CMP_GT:  return (ULONG)((INT)Cmp_val < (INT)Mem_val);
        case CMP_GE:  return ((INT)Mem_val < (INT)Cmp_val) ^ 1;
        case CMP_LT:  return (ULONG)((INT)Mem_val < (INT)Cmp_val);
        case CMP_LE:  return ((INT)Cmp_val < (INT)Mem_val) ^ 1;
        case CMP_NE:  return (ULONG)(Mem_val != Cmp_val);
        case CMP_AND: Ret = (ULONG)((Mem_val & Cmp_val) != 0); break;
        }
    }
    return Ret;
}

LONG Load_member_branch(ENEMY_WORK* pW, ULONG Member)
{
    UINT Ret; // member value; 0 for an unknown member number

    Ret = (UINT)(Member < 0x2C);
    if (Ret != 0)
    {
        switch (Member)
        {
        case MEMBER_BE_FLAG0:       Ret = (UINT)(USHORT)pW->Be_flg; break;
        case MEMBER_BE_FLAG1:       Ret = (UINT)*((USHORT*)&pW->Be_flg + 1); break;
        case MEMBER_ROUTINE0:       Ret = (UINT)pW->Routine_0; break;
        case MEMBER_ROUTINE1:       Ret = (UINT)pW->Routine_1; break;
        case MEMBER_ROUTINE2:       Ret = (UINT)pW->Routine_2; break;
        case MEMBER_ROUTINE3:       Ret = (UINT)pW->Routine_3; break;
        case MEMBER_ID:             Ret = (UINT)pW->Id; break;
        case MEMBER_TYPE:           Ret = (UINT)pW->Type; break;
        case MEMBER_AT_OBJ_NO:      Ret = (UINT)pW->At_obj_no; break;
        case MEMBER_AT_SCE_NO:      Ret = (UINT)pW->At_sce_no; break;
        case MEMBER_ATTRIBUTE:      Ret = pW->Attribute; break;
        case MEMBER_POS_X:          Ret = pW->Pos_x; break;
        case MEMBER_POS_Y:          Ret = pW->Pos_y; break;
        case MEMBER_POS_Z:          Ret = pW->Pos_z; break;
        case MEMBER_CDIR_X:         Ret = (UINT)pW->Cdir_x; break;
        case MEMBER_CDIR_Y:         Ret = (UINT)pW->Cdir_y; break;
        case MEMBER_CDIR_Z:         Ret = (UINT)pW->Cdir_z; break;
        case MEMBER_NFLOOR:         Ret = (UINT)pW->nFloor; break;
        case MEMBER_STATUS_FLAG:    Ret = (UINT)pW->Status_flg; break;
        case MEMBER_GROUND:         Ret = (UINT)pW->Ground; break;
        case MEMBER_DEST_X:         Ret = (UINT)pW->Dest_x; break;
        case MEMBER_DEST_Z:         Ret = (UINT)pW->Dest_z; break;
        case MEMBER_SCE_FLAG:       Ret = (UINT)pW->Sce_flg; break;
        case MEMBER_SCE_FREE0:      Ret = (UINT)pW->Sce_free0; break;
        case MEMBER_SCE_FREE1:      Ret = (UINT)pW->Sce_free1; break;
        case MEMBER_SCE_FREE2:      Ret = (UINT)pW->Sce_free2; break;
        case MEMBER_SCE_FREE3:      Ret = (UINT)pW->Sce_free3; break;
        case MEMBER_SPD_X_BYTE:     Ret = (UINT)(UCHAR)pW->Spd_x; break;
        case MEMBER_SPD_X:          Ret = (UINT)pW->Spd_x; break;
        case MEMBER_SPD_Y:          Ret = (UINT)pW->Spd_y; break;
        case MEMBER_SPD_Z:          Ret = (UINT)pW->Spd_z; break;
        case MEMBER_HOKAN_FLAG:     Ret = (UINT)pW->Hokan_flg; break;
        case MEMBER_OFS_X:          Ret = (UINT)pW->Atd[0].Ofs_x; break;
        case MEMBER_OFS_Y:          Ret = (UINT)pW->Atd[0].Ofs_y; break;
        case MEMBER_OFS_Z:          Ret = (UINT)pW->Atd[0].Ofs_z; break;
        case MEMBER_AT_W:           Ret = (UINT)pW->Atd[0].At_w; break;
        case MEMBER_AT_H:           Ret = (UINT)pW->Atd[0].At_h; break;
        case MEMBER_AT_D:           Ret = (UINT)pW->Atd[0].At_d; break;
        case MEMBER_PARTS0_POS_Y:   Ret = (UINT)pW->Parts0_pos_y; break;
        case MEMBER_SCA_OLD_X:      Ret = (UINT)pW->Sca_old_x; break;
        case MEMBER_SCA_OLD_Z:      Ret = (UINT)pW->Sca_old_z; break;
        case MEMBER_FREE1:          Ret = (UINT)(USHORT)pW->Free[1]; break;
        case MEMBER_FREE2:          Ret = (UINT)*((USHORT*)&pW->Free[1] + 1); break;
        case MEMBER_DAMAGE_CNT:     Ret = (UINT)pW->Damage_cnt; break;
        }
    }
    return Ret;
}

/* HOST: Calc_branch on a member's SHORT, which may start on an odd byte (Routine_1, At_sce_no ...) */
static VOID Calc_member(ULONG Exp, SHORT* Ans, LONG Num)
{
    SHORT D0;
    if (!Ans) return;                                    // a member past MEMBER_DAMAGE_CNT: RE2 writes at 0
    memcpy(&D0, Ans, sizeof D0);
    Calc_branch(Exp, &D0, Num);
    memcpy(Ans, &D0, sizeof D0);
}

SHORT* Load_member_addr_branch(ENEMY_WORK* pW, ULONG Member);

ULONG Member_calc(SCE_TASK* pSce)
{
    LONG Imm; // immediate operand
    USHORT Cmd_word; // packed operation (low byte) and member number (high byte)
    SHORT* Ans; // address of the member being updated

    Cmd_word = ((SCE_CALC_REC*)pSce->Data)->Cmd_word;
    Imm = ((SCE_CALC_REC*)pSce->Data)->Imm;
    Ans = Load_member_addr_branch(pSce->pWork, (UINT)(Cmd_word >> 8));
    Calc_member(Cmd_word & 0xFF, Ans, (INT)Imm);         // HOST: Calc_branch, unaligned
    Em_moved(pSce);                                      // HOST
    pSce->Data += 6;
    return 1;
}

ULONG Member_calc2(SCE_TASK* pSce)
{
    SHORT* Ans; // address of the member being updated

    Ans = Load_member_addr_branch(pSce->pWork, (UINT)pSce->Data[2]);
    Calc_member((UINT)pSce->Data[1], Ans, (INT)G.SaveData.Sce_work[pSce->Data[3] - 4]);   // HOST: as above
    Em_moved(pSce);                                      // HOST
    pSce->Data += 4;
    return 1;
}

SHORT* Load_member_addr_branch(ENEMY_WORK* pW, ULONG Member)
{
    ENEMY_WORK* pAddr; // address of the member; null for an unknown member number

    pAddr = (ENEMY_WORK*)(ULONGPTR)(Member < 0x2C);
    if ((ENEMY_WORK*)(ULONGPTR)(Member < 0x2C) != (ENEMY_WORK*)0x0)
    {
        switch (Member)
        {
        case MEMBER_BE_FLAG0:       pAddr = pW; break;
        case MEMBER_BE_FLAG1:       pAddr = (ENEMY_WORK*)((USHORT*)&pW->Be_flg + 1); break;
        case MEMBER_ROUTINE0:       pAddr = (ENEMY_WORK*)&pW->Routine_0; break;
        case MEMBER_ROUTINE1:       pAddr = (ENEMY_WORK*)&pW->Routine_1; break;
        case MEMBER_ROUTINE2:       pAddr = (ENEMY_WORK*)&pW->Routine_2; break;
        case MEMBER_ROUTINE3:       pAddr = (ENEMY_WORK*)&pW->Routine_3; break;
        case MEMBER_ID:             pAddr = (ENEMY_WORK*)&pW->Id; break;
        case MEMBER_TYPE:           pAddr = (ENEMY_WORK*)&pW->Type; break;
        case MEMBER_AT_OBJ_NO:      pAddr = (ENEMY_WORK*)&pW->At_obj_no; break;
        case MEMBER_AT_SCE_NO:      pAddr = (ENEMY_WORK*)&pW->At_sce_no; break;
        case MEMBER_ATTRIBUTE:      pAddr = (ENEMY_WORK*)&pW->Attribute; break;
        case MEMBER_POS_X:          pAddr = (ENEMY_WORK*)&pW->Pos_x; break;
        case MEMBER_POS_Y:          pAddr = (ENEMY_WORK*)&pW->Pos_y; break;
        case MEMBER_POS_Z:          pAddr = (ENEMY_WORK*)&pW->Pos_z; break;
        case MEMBER_CDIR_X:         pAddr = (ENEMY_WORK*)&pW->Cdir_x; break;
        case MEMBER_CDIR_Y:         pAddr = (ENEMY_WORK*)&pW->Cdir_y; break;
        case MEMBER_CDIR_Z:         pAddr = (ENEMY_WORK*)&pW->Cdir_z; break;
        case MEMBER_NFLOOR:         pAddr = (ENEMY_WORK*)&pW->nFloor; break;
        case MEMBER_STATUS_FLAG:    pAddr = (ENEMY_WORK*)&pW->Status_flg; break;
        case MEMBER_GROUND:         pAddr = (ENEMY_WORK*)&pW->Ground; break;
        case MEMBER_DEST_X:         pAddr = (ENEMY_WORK*)&pW->Dest_x; break;
        case MEMBER_DEST_Z:         pAddr = (ENEMY_WORK*)&pW->Dest_z; break;
        case MEMBER_SCE_FLAG:       pAddr = (ENEMY_WORK*)&pW->Sce_flg; break;
        case MEMBER_SCE_FREE0:      pAddr = (ENEMY_WORK*)&pW->Sce_free0; break;
        case MEMBER_SCE_FREE1:      pAddr = (ENEMY_WORK*)&pW->Sce_free1; break;
        case MEMBER_SCE_FREE2:      pAddr = (ENEMY_WORK*)&pW->Sce_free2; break;
        case MEMBER_SCE_FREE3:      pAddr = (ENEMY_WORK*)&pW->Sce_free3; break;
        case MEMBER_SPD_X_BYTE:
        case MEMBER_SPD_X:
        default:                    pAddr = (ENEMY_WORK*)&pW->Spd_x; break;
        case MEMBER_SPD_Y:          pAddr = (ENEMY_WORK*)&pW->Spd_y; break;
        case MEMBER_SPD_Z:          pAddr = (ENEMY_WORK*)&pW->Spd_z; break;
        case MEMBER_HOKAN_FLAG:     pAddr = (ENEMY_WORK*)&pW->Hokan_flg; break;
        case MEMBER_OFS_X:          pAddr = (ENEMY_WORK*)&pW->Atd[0].Ofs_x; break;
        case MEMBER_OFS_Y:          pAddr = (ENEMY_WORK*)&pW->Atd[0].Ofs_y; break;
        case MEMBER_OFS_Z:          pAddr = (ENEMY_WORK*)&pW->Atd[0].Ofs_z; break;
        case MEMBER_AT_W:           pAddr = (ENEMY_WORK*)&pW->Atd[0].At_w; break;
        case MEMBER_AT_H:           pAddr = (ENEMY_WORK*)&pW->Atd[0].At_h; break;
        case MEMBER_AT_D:           pAddr = (ENEMY_WORK*)&pW->Atd[0].At_d; break;
        case MEMBER_PARTS0_POS_Y:   pAddr = (ENEMY_WORK*)&pW->Parts0_pos_y; break;
        case MEMBER_SCA_OLD_X:      pAddr = (ENEMY_WORK*)&pW->Sca_old_x; break;
        case MEMBER_SCA_OLD_Z:      pAddr = (ENEMY_WORK*)&pW->Sca_old_z; break;
        case MEMBER_FREE1:          pAddr = (ENEMY_WORK*)&pW->Free[1]; break;
        case MEMBER_FREE2:          pAddr = (ENEMY_WORK*)((USHORT*)&pW->Free[1] + 1); break;
        case MEMBER_DAMAGE_CNT:     pAddr = (ENEMY_WORK*)&pW->Damage_cnt; break;
        }
    }
    return (SHORT*)pAddr;
}

/* SCE0.C Sce_rnd_set. HOST: Sce.Random_base and G.SaveData.Sce_random are RE-Play's (the flags' random
 * work), so the roll is the host's; RE-Play never runs the extra battle (SYS_EX_BATTLE, Rnd_u32) */
static VOID Sce_rnd_set(VOID)
{
    if (S.s->host && S.s->host->rnd) S.s->host->rnd(S.s->host->ctx);
}

ULONG Sce_rnd(SCE_TASK* pSce)
{
    pSce->Data++;
    Sce_rnd_set();
    return 1;
}

/* SCE2.C */

/* HOST: the matrix as pe_re_esp.c names it, and whether RE-Play can place an effect on it */
static MATRIX* Get_matrix(SCHAR Work_kind, SCHAR Work_no)
{
    const PeReSceHost* h = S.s->host;
    S.mat = pe_re_esp_mat((UCHAR)Work_kind, (UCHAR)Work_no);
    S.mat_ok = h && h->matrix ? h->matrix(h->ctx, (UCHAR)Work_kind, (UCHAR)Work_no) : 1;
    return &S.mat;
}

/* SCE1.C Item_aot_set2 and SCE2.C Sce_em_set2 draw once on the
 * first visit. The alternate flag keeps a placement, the main one hides it. */
static void Placement_roll(unsigned main, unsigned ex, unsigned bit, unsigned rate) {
    const PeReSceHost *h = S.s->host;
    const int r = h && h->placement_roll ? h->placement_roll(h->ctx) : -1;
    if (r >= 0) pe_re_flag_set(S.s->flags, (unsigned)r * 100 / 256 < rate ? ex : main, bit, 1);
}

static void Place_work(UCHAR *p) {
    const PeReSceHost *h = S.s->host;
    /* The host replaces the work. Discard the cached view before it does. */
    Em_flush();
    if (h && h->place) h->place(h->ctx, p, Sce_ofs(p));
    else Sce_skip(*p, PE_RE_SKIP_PLACE);
}

static ULONG Item_aot_set2(SCE_TASK *task) {
    UCHAR *p = task->Data;
    const unsigned late = S.s->flags->work[PE_RE_WORK_STAGE] >= 4;
    Placement_roll(late ? PE_RE_FG_ITEM2 : PE_RE_FG_ITEM, PE_RE_FG_EX0 + late, U16(p + 18), p[22]);
    Place_work(p);
    task->Data += 24;
    return 1;
}

static ULONG Place_enemy(SCE_TASK *task, int extended) {
    UCHAR *p = task->Data;
    PeReFlags *flags = S.s->flags;
    const unsigned late = flags->work[PE_RE_WORK_STAGE] >= 3 || pe_re_flag(flags, PE_RE_FG_STATUS, 6);
    const unsigned group = PE_RE_FG_ENEMY + late;
    if (extended) Placement_roll(group, PE_RE_FG_EX0 + 2 + late, p[9], p[22]);
    if (p[9] == 0xff || !pe_re_flag(flags, group, p[9])) Place_work(p);
    task->Data += extended ? 24 : 22;
    return 1;
}

static ULONG Sce_em_set(SCE_TASK *task) { return Place_enemy(task, 0); }
static ULONG Sce_em_set2(SCE_TASK *task) { return Place_enemy(task, 1); }

/* SCE1.C Dir_ck and EM_SUB.C Goto00_ck. Direction_ck uses the shared
 * 4096-step calculation for the narrowed coordinates. */
static ULONG Dir_ck(SCE_TASK *task) {
    const UCHAR *p = task->Data;
    const ENEMY_WORK *w = task->pWork;
    task->Data += 8;
    const int dir = pe_re_scd_direction((SHORT)w->Pos_x, (SHORT)w->Pos_z, S16(p + 2), S16(p + 4));
    const int add = S16(p + 6);
    return ((dir - w->Cdir_y + add) & 4095) < 2 * add;
}

/* SCE2.C Mizu_div_set. The host builds the primitives when drawing the water. */
static ULONG Mizu_div_set(SCE_TASK *task) {
    S.s->run->looks.mizu_div = task->Data[1];
    task->Data += 2;
    return 1;
}

/* SCE2.C Sce_bgm_control packs the bytes before SND.C splits the nibbles.
 * Recorded songs have no separate per-program mixer. */
static ULONG Sce_bgm_control(SCE_TASK *task) {
    const UCHAR *p = task->Data;
    const ULONG code = ((ULONG)p[1] << 28) | ((ULONG)p[2] << 24) | ((ULONG)p[3] << 16) |
                       ((ULONG)p[4] << 8) | p[5];
    const unsigned ch = code >> 28, cmd = (code >> 24) & 15;
    PeReScdRun *run = S.s->run;
    task->Data += 6;
    if (ch >= 3) { Sce_skip(*p, PE_RE_SKIP_MUSIC_CHANNEL); return 1; }
    if (cmd >= 1 && cmd <= 5) {
        run->bgm_command[ch] = (UCHAR)cmd;
        ++run->bgm_revision[ch];
    }
    if (p[4] && !p[3]) run->bgm_volume[ch != 0] = p[4];
    return 1;
}

/* SCE2.C Se_on. Use the same sound banks and spatial mixing as ESP.C.
 * Door bank 0 stays queued until the door player reads its own VAB. */
static ULONG Se_on(SCE_TASK* pSce)
{
    const UCHAR *p = pSce->Data;
    const unsigned bank = p[1], no = p[5];
    const PeReEspHost *audio = S.s->host ? S.s->host->esp : NULL;
    PeReScdRun *run = S.s->run;
    pSce->Data += 12;
    if (!bank) {
        if (S.s->door && run->door_se_count < sizeof run->door_se)
            run->door_se[run->door_se_count++] = p[2];
        return 1;
    }
    if (!audio || !audio->sound || (bank != 1 && bank != 2 && bank != 4 && bank != 5)) {
        Sce_skip(*p, PE_RE_SKIP_SOUND);
        return 1;
    }
    ENEMY_WORK *w = Em_none;
    switch (p[4]) {
    case WORK_TYPE_PLAYER: w = Em_of(0); break;
    case WORK_TYPE_SUB_PLAYER: w = Em_of(1); break;
    case WORK_TYPE_ENEMY: if (no < 16 || no == 0xFF) w = Em_of(2 + (SCHAR)no); break;   // -1: the partner
    case WORK_TYPE_OBJECT: if (no < 32) w = Em_of(18 + no); break;
    }
    Em_load(w);
    const int32_t pos[3] = {w->Pos_x + S16(p + 6), w->Pos_y + S16(p + 8), w->Pos_z + S16(p + 10)};
    audio->sound(audio->ctx, (bank << 24) | ((unsigned)p[2] << 16) | p[3], pos);
    return 1;
}

ULONG Sce_espr_on(SCE_TASK* pSce)
{
    register UCHAR* pData;    // script record being decoded (pSce->Data)
    register ULONG D0;    // sprite kind bits (record +2)
    register LONG D1;    // record +4 work selector, then reused for the Esp_call flag bits at +6
    SVECTOR Svec;    // sprite position offset
    MATRIX* pMat;    // matrix the sprite is attached to

    pData = pSce->Data;
    D0 = U16(pData + 2);                                 // HOST: *(USHORT*), unaligned (and below)
    D1 = U16(pData + 4);
    pMat = Get_matrix((SCHAR)(D1 & 0xFF), (SCHAR)(D1 >> 8));
    D1 = U16(pData + 6);
    Svec.vx = (SHORT)U16(pData + 8);
    Svec.vy = (SHORT)U16(pData + 10);
    Svec.vz = (SHORT)U16(pData + 12);
    // HOST: an effect RE-Play can't place or doesn't have is counted as skipped
    if (!S.mat_ok || Esp_call((D0 << 24) | ((D0 >> 8) << 16) | (ULONG)D1, S16(pData + 14), pMat, &Svec) == 0xFF)
        Sce_skip(*pData, PE_RE_SKIP_EFFECT);
    pSce->Data = pData + 16;
    return 1;
}

ULONG Sce_espr_on2(SCE_TASK* pSce)
{
    register UCHAR* pData;    // script record being decoded (pSce->Data)
    register ULONG D0;    // sprite kind bits (record +2)
    register LONG D1;    // record +4 work selector, then reused for the Esp_call2 flag bits
    ULONG Arg;    // Esp_call2 flag word
    SVECTOR Svec;    // sprite position offset
    MATRIX* pMat;    // matrix the sprite is attached to

    pData = pSce->Data;
    D0 = ((SCE_ESPR2_REC*)pData)->D0;
    D1 = U16(pData + 4);
    pMat = Get_matrix((SCHAR)(D1 & 0xFF), (SCHAR)(D1 >> 8));
    D1 = ((SCE_ESPR2_REC*)pData)->Bit;
    Arg = (D0 << 24) | ((D0 >> 8) << 16) | (ULONG)D1;
    Svec.vx = (SHORT)(USHORT)((SCE_ESPR2_REC*)pData)->vx;
    Svec.vy = (SHORT)(USHORT)((SCE_ESPR2_REC*)pData)->vy;
    Svec.vz = (SHORT)(USHORT)((SCE_ESPR2_REC*)pData)->vz;
    // HOST: as in Sce_espr_on
    if (!S.mat_ok || Esp_call2(Arg, ((ULONG)((SCE_ESPR2_REC*)pData)->dir_y << 16) | ((SCE_ESPR2_REC*)pData)->Dummy[1],
                               pMat, &Svec) == 0xFF)
        Sce_skip(*pData, PE_RE_SKIP_EFFECT);
    pSce->Data = pData + 16;
    return 1;
}

ULONG Sce_espr3d_on(SCE_TASK* pSce)
{
    UCHAR* pData;    // script record being decoded (pSce->Data)
    ULONG D0;    // sprite kind bits (record +2)
    INT Mat;    // halfword at +4: low byte work kind, high byte work number
    ULONG Arg;    // Esp_call3D flag word
    MATRIX* pMat;    // matrix the sprite is attached to
    SVECTOR Svec;    // first sprite position
    SVECTOR Svec2;    // second sprite position

    pData = pSce->Data;
    D0 = ((SCE_ESPR3D_REC*)pData)->D0;
    Mat = S16(pData + 4);                                // HOST: (SHORT)((USHORT*)pData)[2], unaligned
    pMat = Get_matrix((SCHAR)Mat, (SCHAR)(Mat >> 8));
    Arg = (D0 << 24) | ((D0 >> 8) << 16) | ((SCE_ESPR3D_REC*)pData)->Bit;
    Svec.vx = ((SCE_ESPR3D_REC*)pData)->vx;
    Svec.vy = ((SCE_ESPR3D_REC*)pData)->vy;
    Svec.vz = ((SCE_ESPR3D_REC*)pData)->vz;
    Svec2.vx = ((SCE_ESPR3D_REC*)pData)->Svec2[0];
    Svec2.vy = ((SCE_ESPR3D_REC*)pData)->Svec2[1];
    Svec2.vz = ((SCE_ESPR3D_REC*)pData)->Svec2[2];
    Espr3d_seen(pData, 0);                               // HOST: kept for the renderer
    if (S.mat_ok)                                        // HOST: one RE-Play can place
        Esp_call3D(Arg, ((SCE_ESPR3D_REC*)pData)->dir_y, pMat, &Svec, &Svec2);
    pSce->Data = pData + 22;
    return 1;
}

ULONG Sce_espr3d_on2(SCE_TASK* pSce)
{
    UCHAR* pData;    // script record being decoded (pSce->Data)
    ULONG D0;    // sprite kind bits (record +2)
    INT Mat;    // halfword at +4: low byte work kind, high byte work number
    ULONG Arg;    // Esp_call3D2 flag word
    MATRIX* pMat;    // matrix the sprite is attached to
    SVECTOR Svec;    // first sprite position
    SVECTOR Svec2;    // second sprite position

    pData = pSce->Data;
    D0 = ((SCE_ESPR3D2_REC*)pData)->D0;
    Mat = S16(pData + 4);                                // HOST: as in Sce_espr3d_on
    pMat = Get_matrix((SCHAR)Mat, (SCHAR)(Mat >> 8));
    Arg = (D0 << 24) | ((D0 >> 8) << 16) | ((SCE_ESPR3D2_REC*)pData)->Bit;
    Svec.vx = ((SCE_ESPR3D2_REC*)pData)->vx;
    Svec.vy = ((SCE_ESPR3D2_REC*)pData)->vy;
    Svec.vz = ((SCE_ESPR3D2_REC*)pData)->vz;
    Svec2.vx = ((SCE_ESPR3D2_REC*)pData)->Svec2[0];
    Svec2.vy = ((SCE_ESPR3D2_REC*)pData)->Svec2[1];
    Svec2.vz = ((SCE_ESPR3D2_REC*)pData)->Svec2[2];
    Espr3d_seen(pData, 1);                               // HOST
    if (S.mat_ok)                                        // HOST
        Esp_call3D2(Arg, ((ULONG)((SCE_ESPR3D2_REC*)pData)->dir_y << 16) | pData[1], pMat, &Svec, &Svec2);
    pSce->Data = pData + 22;
    return 1;
}

ULONG Sce_espr_kill(SCE_TASK* pSce)
{
    UCHAR* pData;    // script record being decoded (pSce->Data)
    MATRIX* pMat;    // matrix whose sprites are killed

    pData = pSce->Data;
    pMat = Get_matrix((SCHAR)pData[3], (SCHAR)pData[4]);
    Esp_kill(pSce->Data[1], pSce->Data[2], pMat);
    pSce->Data += 5;
    return 1;
}

ULONG Sce_espr_kill2(SCE_TASK* pSce)
{
    Esp_kill2((ULONG)pSce->Data[1]);
    pSce->Data += 2;
    return 1;
}

ULONG Sce_espr_task(SCE_TASK* pSce)
{
    UCHAR* pData;    // script record being decoded (pSce->Data)
    MATRIX* pMat;    // matrix whose sprites are killed
    ULONG Kind;    // work kind byte (record +1), WORK_TYPE_ALL kills every sprite

    pData = pSce->Data;
    Kind = pData[1];
    if (Kind != PE_RE2_WORK_TYPE_ALL)
    {
        pMat = Get_matrix((SCHAR)Kind, (SCHAR)pData[2]);
        // HOST: the loop over Esp[0..0x5F] clearing Routine1, Routine0 and Be_flg where pMat matches
        pe_re_esp_kill_on(&S.s->run->esp, *pMat);
    }
    else
    {
        Esp_kill_all();
    }
    {
        /* HOST: the renderer's record of 3D sprites loses those too */
        PeReLooks* lk = &S.s->run->looks;
        int kept = 0;
        for (int i = 0; i < lk->nespr3d; i++)
            if (Kind != PE_RE2_WORK_TYPE_ALL && !Mat_same(lk->espr3d[i].kind, (UCHAR)lk->espr3d[i].target, pData[1], pData[2]))
                lk->espr3d[kept++] = lk->espr3d[i];
        lk->nespr3d = kept;
    }
    pSce->Data += 3;
    return 1;
}

ULONG Sce_espr_control(SCE_TASK* pSce)
{
    UCHAR* pData;    // script record being decoded (pSce->Data)
    MATRIX* pMat;    // matrix the control command applies to

    pData = pSce->Data;
    memcpy(S.s->run->looks.espr_ctrl, pData + 1, 5);    // HOST: the last one, kept for the renderer
    S.s->run->looks.espr_ctrls++;
    pMat = Get_matrix((SCHAR)pData[4], (SCHAR)pData[5]);
    Esp_ctrl(pData[1], pData[2], (USHORT)pData[3], pMat);
    pSce->Data = pData + 6;
    return 1;
}

/* HOST: MAIN.C Fade_set and Fade_adjust onto run->fade, which RE-Play's renderer draws (Hrate's
 * blend, the mask, the step and the brightness; the tile and its draw mode are the renderer's) */
static VOID Fade_set(USHORT A0, SHORT Add, ULONG Mask, ULONG Pri)
{
    PeReFade* pF;
    (VOID)Pri;
    if ((UCHAR)A0 >= PE_RE_FADES) return;
    pF = &S.s->run->fade[(UCHAR)A0];
    pF->on = 1;
    pF->add = Add;
    pF->blend = (UCHAR)((A0 >> 8) & 3);
    pF->mask = (UCHAR)Mask;
    pF->kido = Add < 0 ? (SHORT)(Add - 0x8000) : 0;
}
static VOID Fade_adjust(ULONG No, ULONG Kido, ULONG Rgb, RECT* Rect)
{
    (VOID)Rgb, (VOID)Rect;
    if (No >= PE_RE_FADES) return;
    S.s->run->fade[No].kido = (SHORT)Kido;
    S.s->run->fade[No].on = 1;
}
static SHORT Fade_spare;

/* HOST: LINE_SCR.C line_mode_set, line_trans and line_scr_end onto run->looks: which lines move this
 * frame and from where, for RE-Play's renderer (the move primitives and their chain are its) */
static VOID line_mode_set(ULONG Ot_no, ULONG Prio)
{
    PeReLooks* lk = &S.s->run->looks;
    lk->line_on = 1, lk->line_ot = (UCHAR)Ot_no, lk->line_prio = (SHORT)Prio;
}
static VOID line_trans(LONG Line_no, LONG Slide_ofs, LONG Copy_ofs, LONG Draw_ofs)
{
    PeReLooks* lk = &S.s->run->looks;
    (VOID)Draw_ofs;
    if ((Slide_ofs | Copy_ofs) != 0 && Slide_ofs <= 0 && Line_no >= 0 && Line_no < PE_RE_LINES)
    {
        if (!lk->line_set[Line_no]) lk->nlines++;
        lk->line_set[Line_no] = 1, lk->line_dx[Line_no] = (SHORT)Slide_ofs, lk->line_dy[Line_no] = (SHORT)Copy_ofs;
    }
}
static VOID line_scr_end(VOID) {}

/* HOST: PAD.C Pad_vib_set0, Pad_vib_set1 and Pad_vib_fade_set onto run->looks.vib, for the host's
 * pad (the small motor, then the large one) */
static PeReVibReq* Pad_vib_req(INT Motor, LONG Time)
{
    if (!Time) return NULL;
    for (INT i = 0; i < PE_RE_VIB_REQS; i++)
        if (!S.s->run->looks.vib[Motor][i].on) return &S.s->run->looks.vib[Motor][i];
    return NULL;
}
static VOID Pad_vib_set0(LONG Time, LONG Attr)
{
    PeReVibReq* q = Pad_vib_req(0, Time);
    if (q) *q = (PeReVibReq){.on = 1, .time = (SHORT)Time, .delay = (SHORT)Attr, .pow = 1};
}
static VOID Pad_vib_set1(LONG Time, LONG Pow, LONG Attr)
{
    PeReVibReq* q = Pad_vib_req(1, Time);
    if (q) *q = (PeReVibReq){.on = 1, .time = (SHORT)Time, .delay = (SHORT)Attr, .pow = (UCHAR)Pow};
}
static VOID Pad_vib_fade_set(LONG Time, LONG Start, LONG End, LONG Attr)
{
    PeReVibReq* q = Pad_vib_req(1, Time);
    if (q) *q = (PeReVibReq){.on = 1, .time = (SHORT)Time, .delay = (SHORT)Attr,
                             .step = (SHORT)((End - Start) * 0x80 / Time), .pow_cur = (USHORT)(Start << 7)};
}

// Plc_flg's script record
PE_BYTES_VIEW_BEGIN                    // HOST: a view of script bytes, read at any address (pe_bytes.h)
typedef struct
{
    UCHAR Dummy[2];    // unused
    USHORT Val;         // value to set/OR/XOR into Sce_flg
} SCE_PLC_FLG_REC;
PE_BYTES_VIEW_END
// Plc_rot's script record (Val is kept signed)
PE_BYTES_VIEW_BEGIN                    // HOST: a view of script bytes, read at any address (pe_bytes.h)
typedef struct
{
    UCHAR Dummy[2];    // unused
    SHORT Val;          // value to store into Sce_free0 or Sce_free1
} SCE_PLC_ROT_REC;
PE_BYTES_VIEW_END
// Sce_key_ck and Sce_trg_ck's script record
PE_BYTES_VIEW_BEGIN                    // HOST: a view of script bytes, read at any address (pe_bytes.h)
typedef struct
{
    UCHAR Dummy[2];    // unused
    USHORT Mask;        // pad key mask to test
} SCE_KEY_REC;
PE_BYTES_VIEW_END
// Sce_fade_set's script record
PE_BYTES_VIEW_BEGIN                    // HOST: a view of script bytes, read at any address (pe_bytes.h)
typedef struct
{
    UCHAR Dummy[4];    // unused
    SHORT Add;          // fade adjust, sign-extended
} SCE_FADE_REC;
PE_BYTES_VIEW_END
// Sce_fade_adjust's script record
PE_BYTES_VIEW_BEGIN                    // HOST: a view of script bytes, read at any address (pe_bytes.h)
typedef struct
{
    UCHAR Dummy[2];    // unused
    SHORT Kido;         // fade intensity
} SCE_FADE_ADJ_REC;
PE_BYTES_VIEW_END
// Sce_line_start's script record
PE_BYTES_VIEW_BEGIN                    // HOST: a view of script bytes, read at any address (pe_bytes.h)
typedef struct
{
    UCHAR Dummy[2];    // unused
    USHORT Prio;        // line_mode_set priority
} SCE_LINE_START_REC;
PE_BYTES_VIEW_END
// Sce_line_main's script record
PE_BYTES_VIEW_BEGIN                    // HOST: a view of script bytes, read at any address (pe_bytes.h)
typedef struct
{
    UCHAR Dummy[2];    // unused
    SHORT Slide_ofs;    // line_trans slide offset
    SHORT Copy_ofs;     // line_trans copy offset
} SCE_LINE_MAIN_REC;
PE_BYTES_VIEW_END
// Sce_scr_move's script record (Scrl_y is kept signed)
PE_BYTES_VIEW_BEGIN                    // HOST: a view of script bytes, read at any address (pe_bytes.h)
typedef struct
{
    UCHAR Dummy[2];    // unused
    SHORT Scrl_y;       // new vertical scroll offset
} SCE_SCR_MOVE_REC;
PE_BYTES_VIEW_END
// Mirror_set's script record (fields are kept signed)
PE_BYTES_VIEW_BEGIN                    // HOST: a view of script bytes, read at any address (pe_bytes.h)
typedef struct
{
    UCHAR Dummy[2];    // unused
    SHORT Mirror_pos;   // mirror plane position
    SHORT Mirror_min;   // mirror plane minimum
    SHORT Mirror_max;   // mirror plane maximum
} SCE_MIRROR_REC;
PE_BYTES_VIEW_END
// Vib_set0 and Vib_set1's script record
PE_BYTES_VIEW_BEGIN                    // HOST: a view of script bytes, read at any address (pe_bytes.h)
typedef struct
{
    UCHAR Dummy[2];    // unused
    USHORT Time;         // rumble duration
    USHORT Attr;         // rumble attribute
} SCE_VIB_REC;
PE_BYTES_VIEW_END
// Vib_fade_set's script record
PE_BYTES_VIEW_BEGIN                    // HOST: a view of script bytes, read at any address (pe_bytes.h)
typedef struct
{
    UCHAR Dummy[4];    // unused
    USHORT Time;         // ramp duration
    USHORT Attr;         // ramp attribute
} SCE_VIB_FADE_REC;
PE_BYTES_VIEW_END

ULONG Plc_gun(SCE_TASK* pSce)
{
    UCHAR* pData;    // script record being decoded (pSce->Data)
    ENEMY_WORK* pEm;    // work being commanded
    UINT Rout;    // new Routine word

    pEm = pSce->pWork;
    pData = pSce->Data;
    Rout = ((UINT)pData[1] << 8) | 4;
    pEm->Sce_free0 = 0;
    pEm->Sce_free1 = 0;
    *(ULONG*)&pEm->Routine_0 = Rout; // stores the four Routine bytes as one word
    pSce->Data += 2;
    return 1;
}

ULONG Plc_gun_eff(SCE_TASK* pSce)
{
    /*
        writes a small stack frame with nine dead stores, in this order,
        and never reads it back. The stores are real volatile writes; the
        0x25D, 0x91 and -0x32 values are loaded into registers ahead of them.
    */
    volatile ULONG Dead[3];    // dead stack frame: written, never read
    ULONG v25d;    // constant 0x25D, loaded with inline asm ahead of its stores
    ULONG k91;    // constant 0x91, loaded with inline asm ahead of its stores
    ULONG k32;    // constant -0x32, loaded with inline asm ahead of its stores

    Dead[0] = 0x8C;
    v25d = 0x25D;
    k91 = 0x91;
    Dead[1] = v25d;
    Dead[1] = 0x1F4;
    Dead[2] = 0;
    Dead[2] = -0x19;
    Dead[1] = 0x109;
    k32 = -0x32;
    Dead[0] = k91;
    Dead[0] = k91;
    Dead[2] = k32;
    pSce->Data++;
    return 1;
}

ULONG Plc_motion(SCE_TASK* pSce)
{
    UCHAR* pData;    // script record being decoded (pSce->Data)
    ENEMY_WORK* pEm;    // work being commanded
    UINT Move_no;    // motion number (record +2)
    USHORT Flg;    // initial Sce_flg value (record +3)
    UINT Mode;    // routine selector (record +1)

    pData = pSce->Data;
    pEm = pSce->pWork;
    // reads the three record bytes before the first store, and reloads pSce->Data for the advance
    Move_no = pData[2];
    Flg = pData[3];
    Mode = pData[1];
    pEm->Move_cnt = 0;
    pEm->Sce_free0 = 0;
    pEm->Sce_free1 = 0;
    *(ULONG*)&pEm->Routine_0 = (Mode << 8) | 4; // stores the four Routine bytes as one word
    pEm->Move_no = Move_no;
    pEm->Sce_flg = Flg;
    pSce->Data += 4;
    return 1;
}

ULONG Plc_dest(SCE_TASK* pSce)
{
    UCHAR* pData;    // script record being decoded (pSce->Data)
    ENEMY_WORK* pEm;    // work being commanded
    UINT Id;    // work Id; selects the Subpl speed table row
    UINT Mode;    // movement routine (record +2)
    UINT Rout;    // new Routine word
    UCHAR Set_no;    // flag number stored into Set_flg_no (record +3)

    pEm = pSce->pWork;
    pData = pSce->Data;
    Id = (UINT)pEm->Id;
    Mode = (UINT)pData[2];
    if (((pEm->Sce_flg & SCE_FLG_HOLD_STEP) == 0) || (pEm->Routine_1 != Mode))
    {
        Rout = (Mode << 8) | 4;
        *(ULONG*)&pEm->Routine_0 = Rout; // stores the four Routine bytes as one word
    }
    // HOST: RE2 reads past its tables for an Id with no row (0x10-0x3F, 0x60 up); Sce_free0 stays
    if ((Id < 0x10 ? Id + 0x10 : Id - 0x40) >= 32) goto No_row;
    if (Id < 0x10)
    {
        switch (Mode)
        {
        case PLC_FORWARD:
        case 0x12:
            pEm->Sce_free0 = (USHORT)Subpl_walk[Id + 0x10][1];
            break;
        case PLC_RUN:
            pEm->Sce_free0 = (USHORT)Subpl_run[Id + 0x10][1];
            break;
        case PLC_BACKWARD:
            pEm->Sce_free0 = (USHORT)Subpl_back[Id + 0x10][1];
            break;
        case PLC_BACKWARD_SLOW:
            pEm->Sce_free0 = (USHORT)Subpl_ato[Id + 0x10][1];
            break;
        case 9:
            pEm->Sce_free0 = (USHORT)Subpl_dir[Id + 0x10][1];
            break;
        }
    }
    else
    {
        switch (Mode)
        {
        case PLC_FORWARD:
        case 0x12:
            pEm->Sce_free0 = (USHORT)Subpl_walk[Id - 0x40][1];
            break;
        case PLC_RUN:
            pEm->Sce_free0 = (USHORT)Subpl_run[Id - 0x40][1];
            break;
        case PLC_BACKWARD:
            pEm->Sce_free0 = (USHORT)Subpl_back[Id - 0x40][1];
            break;
        case PLC_BACKWARD_SLOW:
            pEm->Sce_free0 = (USHORT)Subpl_ato[Id - 0x40][1];
            break;
        case 9:
            pEm->Sce_free0 = (USHORT)Subpl_dir[Id - 0x40][1];
            break;
        }
    }
No_row:
    Set_no = pData[3];
    pEm->Sce_flg = 0;
    pEm->Sce_free1 = 0;
    pEm->Set_flg_no = Set_no;
    pEm->Dest_x = ((SCE_PLC_DEST_REC*)pData)->Dest_x;
    pEm->Dest_z = ((SCE_PLC_DEST_REC*)pData)->Dest_z;
    pEm->Sce_free2 = pEm->Dest_x;
    pEm->Sce_free3 = pEm->Dest_z;
    pSce->Data = pData + 8;
    return 1;
}

ULONG Plc_neck(SCE_TASK* pSce)
{
    ENEMY_WORK* pEm;    // work being commanded
    PARTS_W* pParts;    // part 8 (neck) of the work
    ULONG Mode;    // neck mode (record +1)
    LONG Px;    // neck target x, or work type for PLC_NECK_TRACE
    LONG Py;    // neck target y, or enemy number for PLC_NECK_TRACE
    LONG Pz;    // neck target z
    LONG Attr;    // part-8 attribute halfword, sign-extended

    pEm = pSce->pWork;
    Mode = pSce->Data[1];
    pParts = pEm->pSin_parts_ptr + 8;
    pEm->Neck_flg = NECK_FLG_SCE_SPEED;
    Px = ((SCE_PLC_NECK_REC*)pSce->Data)->Px;
    Py = ((SCE_PLC_NECK_REC*)pSce->Data)->Py;
    Pz = ((SCE_PLC_NECK_REC*)pSce->Data)->Pz;
    // the USHORT field is read through a SHORT lvalue, so it stays sign-extended
    Attr = (SHORT)((SCE_PLC_NECK_REC*)pSce->Data)->Attr;   // HOST: read through the view, not a SHORT*

    // case bodies are laid out as FRONT, ANGLE, YES, NO, COORD/TRACE, AUTO
    switch (Mode)
    {
    case PLC_NECK_FRONT:
        pEm->Neck_flg |= NECK_FLG_LOCK_BODY_YAW | NECK_FLG_FREEZE_PITCH;
        break;
    case PLC_NECK_ANGLE:
        pEm->Neck_flg |= NECK_FLG_FIXED_ANGLE;
        break;
    case PLC_NECK_YES:
        pEm->Neck_flg |= NECK_FLG_LOCK_BODY_YAW | NECK_FLG_FIXED_ANGLE | NECK_FLG_PITCH_TURN_AWAY;
        break;
    case PLC_NECK_NO:
        pEm->Neck_flg |= NECK_FLG_FIXED_ANGLE | NECK_FLG_FREEZE_PITCH | NECK_FLG_YAW_TURN_AWAY;
        break;
    case PLC_NECK_COORD:
    case PLC_NECK_TRACE:
        pEm->Neck_flg |= NECK_FLG_CUSTOM_TARGET;
        break;
    case PLC_NECK_AUTO:
        pEm->Neck_flg = 0;
        break;
    }
    pEm->Neck_point_x = Px;
    pEm->Neck_point_y = Py;
    pEm->Neck_point_z = Pz;
    if (Mode == PLC_NECK_TRACE)
    {
        // Px is a work type (Py the enemy number); convert it to a G.pEnemy[] index
        switch (pEm->Neck_point_x)
        {
        case WORK_TYPE_PLAYER:
            pEm->Neck_point_x = 0;
            break;
        case WORK_TYPE_SUB_PLAYER:
            pEm->Neck_point_x = 1;
            break;
        default:
            pEm->Neck_point_x = pEm->Neck_point_y + 2;
            break;
        }
        pEm->Neck_point_y = -0x8000;
    }
    // stores the attribute halfword of part 8 as two bytes
    ((UCHAR*)&pParts->Free[6])[0] = (UCHAR)Attr;
    ((UCHAR*)&pParts->Free[6])[1] = (UCHAR)((ULONG)Attr >> 8);
    pSce->Data += 10;
    return 1;
}

ULONG Plc_ret(SCE_TASK* pSce)
{
    ENEMY_WORK* pEm;    // work being returned to its default routine

    pEm = pSce->pWork;
    *(UINT*)&pEm->Routine_0 = 0x1; // Routine_0 1, Routine_1 0, Routine_2 0, Routine_3 0, as one word store
    if (pEm->Id < 0x10)
    {
        pEm->Type &= 0xFFF;
    }
    pEm->Neck_flg = 0;
    pEm->Type &= 0xAFFF;
    pSce->Data++;
    return 1;
}

ULONG Plc_stop(SCE_TASK* pSce)
{
    ULONG Rout;    // current Routine word (four bytes read as one)

    // reads and writes the four Routine bytes as one word
    Rout = *(ULONG*)&pSce->pWork->Routine_0;
    if (Rout == 0x1404)
    {
        // restore the saved routine word
        *(ULONG*)&pSce->pWork->Routine_0 = pSce->R_no_bak;
    }
    else
    {
        // save the current routine word, then set the 0x1404 stop marker
        pSce->R_no_bak = Rout;
        *(ULONG*)&pSce->pWork->Routine_0 = 0x1404;
    }
    pSce->Data++;
    return 1;
}

ULONG Plc_flg(SCE_TASK* pSce)
{
    UCHAR* pData;    // script record being decoded (pSce->Data)
    ENEMY_WORK* pEm;    // work whose Sce_flg is modified
    USHORT Val;    // value to set/OR/XOR into Sce_flg

    pData = pSce->Data;
    Val = ((SCE_PLC_FLG_REC*)pData)->Val;
    if (pSce->pWork == Em_none) Sce_skip(*pData, PE_RE_SKIP_NO_WORK);       // HOST: no work RE-Play keeps (it counts it)
    /*
        the operation is tested against EQUAL, OR and XOR first, and the
        three bodies run after the tests (OR, EQUAL, XOR), OR and XOR
        sharing the final store; a switch or an if chain lays the code out
        differently.
    */
    if (pData[1] == PLC_FLG_EQUAL) goto equal;
    if (pData[1] == PLC_FLG_OR) goto or;
    if (pData[1] == PLC_FLG_XOR) goto xor;
    goto done;
or:
    pEm = pSce->pWork;
    pEm->Sce_flg |= Val;
    goto done;
equal:
    pSce->pWork->Sce_flg = Val;
    goto done;
xor:
    pEm = pSce->pWork;
    pEm->Sce_flg ^= Val;
done:
    pSce->Data += 4;
    return 1;
}

ULONG Plc_rot(SCE_TASK* pSce)
{
    UCHAR* pData;    // script record being decoded (pSce->Data)

    pData = pSce->Data;
    if (pSce->pWork == Em_none) Sce_skip(*pData, PE_RE_SKIP_NO_WORK);       // HOST: as Plc_flg
    // branches on the kind byte like a switch, and reloads pSce->Data for the advance
    switch (pData[1])
    {
    case PLC_ROT_SCE_FREE0:
        pSce->pWork->Sce_free0 = ((SCE_PLC_ROT_REC*)pData)->Val;
        break;
    case PLC_ROT_SCE_FREE1:
        pSce->pWork->Sce_free1 = ((SCE_PLC_ROT_REC*)pData)->Val;
        break;
    }
    pSce->Data += 4;
    return 1;
}

ULONG Plc_cnt(SCE_TASK* pSce)
{
    pSce->pWork->Move_cnt = pSce->Data[1];
    pSce->Data += 2;
    return 1;
}

ULONG Splc_ret(SCE_TASK* pSce)
{
    ENEMY_WORK* pEw;    // sub-player work

    pEw = pSce->pWork;
    *(UINT*)&pEw->Routine_0 = 0x1; // Routine_0 1, Routine_1 0, Routine_2 0, Routine_3 0, as one word store
    pEw->pEnemy_neck = &G.Player.Be_flg;
    pEw->Neck_flg = 0;
    pEw->Type = (pEw->Type & 0xAFFF) | 0x400;
    G_status_load();                                     // HOST
    G.Status_flg |= STAT_SUB_PLAYER;
    G_status_store();                                    // HOST
    // Life is written before Max_life
    pEw->Life = G.SaveData.Dummy[0];
    pEw->Max_life = 200;
    if ((pEw->Id == 0x45) || (pEw->Id == 0x4F))
    {
        *(USHORT*)&pEw->Free[2] &= 0xDFFF;
    }
    pSce->Data++;
    return 1;
}

ULONG Splc_sce(SCE_TASK* pSce)
{
    ENEMY_WORK* pEw;    // sub-player work

    pEw = pSce->pWork;
    *(UINT*)&pEw->Routine_0 = 0x604; // Routine_0 4, Routine_1 6, Routine_2 0, Routine_3 0, as one word store
    pEw->Neck_flg = NECK_FLG_LOCK_BODY_YAW | NECK_FLG_FREEZE_PITCH | NECK_FLG_SCE_SPEED;
    pEw->pEnemy_neck = &pEw->Be_flg;
    pEw->Type = (pEw->Type | 0x5000) & 0xFBFF;
    G_status_load();                                     // HOST
    G.Status_flg &= ~STAT_SUB_PLAYER;
    G_status_store();                                    // HOST
    pEw->Life = -1;
    pEw->Max_life = -1;
    pSce->Data++;
    return 1;
}

ULONG Sce_key_ck(SCE_TASK* pSce)
{
    UCHAR* pData;    // script record being decoded (pSce->Data)
    ULONG Res;    // result when the key test passes (record +1)
    ULONG Ret;    // return value
    ULONG Mask;    // pad key mask to test

    pData = pSce->Data;
    Res = pData[1];
    Mask = ((SCE_KEY_REC*)pData)->Mask;
    pSce->Data = pData + 4;
    if ((G.Key & Mask) != 0)
    {
        Ret = Res;
    }
    else
    {
        Ret = Res ^ 1;
    }
    return Ret;
}

ULONG Sce_trg_ck(SCE_TASK* pSce)
{
    UCHAR* pData;    // script record being decoded (pSce->Data)
    ULONG Res;    // result when the key test passes (record +1)
    ULONG Mask;    // pad key mask to test

    pData = pSce->Data;
    Res = pData[1];
    Mask = ((SCE_KEY_REC*)pData)->Mask;
    pSce->Data = pData + 4;
    if ((G.Key_trg & Mask) == 0)
    {
        return Res ^ 1;
    }
    return Res;
}

ULONG Sce_fade_set(SCE_TASK* pSce)
{
    UCHAR* pData;    // script record being decoded (pSce->Data)
    UINT Idx;    // fade channel index (record +1)
    SHORT Add;    // fade adjust amount, signed
    USHORT Add_u;    // Add reinterpreted as unsigned
    SHORT* pFade;    // intensity of the fade channel just set
    RECT Rc;    // full-screen rectangle (320x240) for Fade_adjust

    pData = pSce->Data;
    Idx = pData[1];
    Add = ((SCE_FADE_REC*)pData)->Add;
    Add_u = (USHORT)Add;
    Rc.w = 0x140;
    Rc.x = 0;
    Rc.y = 0;
    Rc.h = 0xF0;
    Fade_set((USHORT)(Idx | (pData[2] << 8)), Add, pData[3], 7);
    Fade_adjust(pData[1], 0, 0, &Rc);
    pFade = Idx < PE_RE_FADES ? &S.s->run->fade[Idx].kido : &Fade_spare;   // HOST: Main.Fade[Idx].Kido
    if (Add != 0)
    {
        if (Add < 1)
        {
            *pFade = (SHORT)(Add_u - 0x8000);
        }
        else
        {
            *pFade = 0;
        }
    }
    pSce->Data = pData + 6;
    return 1;
}

ULONG Sce_fade_adjust(SCE_TASK* pSce)
{
    UCHAR* pData;    // script record being decoded (pSce->Data)

    pData = pSce->Data;
    Fade_adjust(pData[1], ((SCE_FADE_ADJ_REC*)pData)->Kido, 0, NULL);
    pSce->Data = pData + 4;
    return 1;
}

ULONG Sce_line_start(SCE_TASK* pSce)
{
    line_mode_set((UINT)pSce->Data[1], (UINT)((SCE_LINE_START_REC*)pSce->Data)->Prio);
    pSce->Data += 4;
    return 1;
}

ULONG Sce_line_main(SCE_TASK* pSce)
{
    UCHAR* pData;    // script record being decoded (pSce->Data)

    pData = pSce->Data;
    // HOST: Main.pDb->Draw.ofs[1], the back buffer's offset, is the renderer's (0 here)
    line_trans((UINT)pData[1], (INT)((SCE_LINE_MAIN_REC*)pData)->Slide_ofs, (INT)((SCE_LINE_MAIN_REC*)pData)->Copy_ofs, 0);
    pSce->Data += 6;
    return 1;
}

ULONG Sce_line_end(SCE_TASK* pSce)
{
    line_scr_end();
    pSce->Data++;
    return 1;
}

// Light_pos_set and Light_pos_set2's script record (Val is kept signed)
PE_BYTES_VIEW_BEGIN                    // HOST: a view of script bytes, read at any address (pe_bytes.h)
typedef struct
{
    UCHAR Dummy[4];    // unused
    USHORT Val;         // new axis position
} SCE_LIGHT_POS_REC;
PE_BYTES_VIEW_END

// Light_kido_set's script record
PE_BYTES_VIEW_BEGIN                    // HOST: a view of script bytes, read at any address (pe_bytes.h)
typedef struct
{
    UCHAR Dummy[2];    // unused
    USHORT Val;         // new light intensity
} SCE_LIGHT_KIDO_REC;
PE_BYTES_VIEW_END

// Light_kido_set2's script record
PE_BYTES_VIEW_BEGIN                    // HOST: a view of script bytes, read at any address (pe_bytes.h)
typedef struct
{
    UCHAR Dummy[4];    // unused
    USHORT Val;         // new light intensity
} SCE_LIGHT_KIDO2_REC;
PE_BYTES_VIEW_END

ULONG Light_pos_set(SCE_TASK* pSce)
{
    UCHAR* pData;    // script record being decoded (pSce->Data)
    UCHAR Axis;    // light axis selector (record +3)
    SHORT (*pPos_work)[3];    // light position triple being edited

    pData = pSce->Data;
    pPos_work = ROOM_PTR(G.pRoom, pLight)[G.SaveData.Cut_no].Pos + pData[2];
    Axis = pData[3];
    // 12 is tested first, then 11 or 13, with the bodies placed after the compares
    switch (Axis)
    {
    case MEMBER_POS_X:
        (*pPos_work)[0] = ((SCE_LIGHT_POS_REC*)pData)->Val;
        break;
    case MEMBER_POS_Y:
        (*pPos_work)[1] = ((SCE_LIGHT_POS_REC*)pData)->Val;
        break;
    case MEMBER_POS_Z:
        (*pPos_work)[2] = ((SCE_LIGHT_POS_REC*)pData)->Val;
        break;
    }
    pSce->Data = pData + 6;
    return 1;
}

ULONG Light_kido_set(SCE_TASK* pSce)
{
    UCHAR* pData;    // script record being decoded (pSce->Data)

    pData = pSce->Data;
    ROOM_PTR(G.pRoom, pLight)[G.SaveData.Cut_no].L[pData[1]] = ((SCE_LIGHT_KIDO_REC*)pData)->Val;
    pSce->Data = pData + 4;
    return 1;
}

ULONG Light_color_set(SCE_TASK* pSce)
{
    UCHAR* pData;    // script record being decoded (pSce->Data)
    UCHAR (*pCol)[3];    // light colour triple being edited

    pData = pSce->Data;
    pCol = ROOM_PTR(G.pRoom, pLight)[G.SaveData.Cut_no].Col + pData[1];
    (*pCol)[0] = pData[2];
    (*pCol)[1] = pData[3];
    (*pCol)[2] = pData[4];
    pSce->Data = pData + 6;
    return 1;
}

ULONG Light_pos_set2(SCE_TASK* pSce)
{
    UCHAR* pData;    // script record being decoded (pSce->Data)
    UCHAR Axis;    // light axis selector (record +3)
    SHORT (*pPos_work)[3];    // light position triple being edited

    pData = pSce->Data;
    pPos_work = ROOM_PTR(G.pRoom, pLight)[pData[1]].Pos + pData[2];
    Axis = pData[3];
    // 12 is tested first, then 11 or 13, as in Light_pos_set
    switch (Axis)
    {
    case MEMBER_POS_X:
        (*pPos_work)[0] = ((SCE_LIGHT_POS_REC*)pData)->Val;
        break;
    case MEMBER_POS_Y:
        (*pPos_work)[1] = ((SCE_LIGHT_POS_REC*)pData)->Val;
        break;
    case MEMBER_POS_Z:
        (*pPos_work)[2] = ((SCE_LIGHT_POS_REC*)pData)->Val;
        break;
    }
    pSce->Data = pData + 6;
    return 1;
}

ULONG Light_kido_set2(SCE_TASK* pSce)
{
    UCHAR* pData;    // script record being decoded (pSce->Data)

    pData = pSce->Data;
    ROOM_PTR(G.pRoom, pLight)[pData[2]].L[pData[3]] = ((SCE_LIGHT_KIDO2_REC*)pData)->Val;
    pSce->Data = pData + 6;
    return 1;
}

ULONG Light_color_set2(SCE_TASK* pSce)
{
    UCHAR* pData;    // script record being decoded (pSce->Data)
    UCHAR (*pCol)[3];    // light colour triple being edited

    pData = pSce->Data;
    pCol = ROOM_PTR(G.pRoom, pLight)[pData[1]].Col + pData[2];
    (*pCol)[0] = pData[3];
    (*pCol)[1] = pData[4];
    (*pCol)[2] = pData[5];
    pSce->Data = pData + 6;
    return 1;
}

ULONG Sce_scr_move(SCE_TASK* pSce)
{
    G.Scrl_y = ((SCE_SCR_MOVE_REC*)pSce->Data)->Scrl_y;
    S.s->run->looks.scroll_set = 1, S.s->run->looks.scroll_y = G.Scrl_y;   // HOST: for the renderer
    pSce->Data += 4;
    return 1;
}

ULONG Mirror_set(SCE_TASK* pSce)
{
    G_status_load();                                     // HOST
    G.Status_flg |= STAT_MIRROR_MATRIX;
    G.Mirror_flg = pSce->Data[1];
    G.Mirror_pos = ((SCE_MIRROR_REC*)pSce->Data)->Mirror_pos;
    G.Mirror_min = ((SCE_MIRROR_REC*)pSce->Data)->Mirror_min;
    G.Mirror_max = ((SCE_MIRROR_REC*)pSce->Data)->Mirror_max;
    G_status_store();                                    // HOST: and the mirror, for the renderer
    S.s->run->looks.mirror = (PeReMirror){.on = 1, .flg = G.Mirror_flg, .pos = G.Mirror_pos,
                                          .min = G.Mirror_min, .max = G.Mirror_max};
    pSce->Data += 8;
    return 1;
}

ULONG Vib_set0(SCE_TASK* pSce)
{
    Pad_vib_set0(((SCE_VIB_REC*)pSce->Data)->Time, ((SCE_VIB_REC*)pSce->Data)->Attr);
    pSce->Data += 6;
    return 1;
}

ULONG Vib_set1(SCE_TASK* pSce)
{
    UCHAR* pData;    // script record being decoded (pSce->Data)

    pData = pSce->Data;
    Pad_vib_set1(((SCE_VIB_REC*)pData)->Time, pData[1], ((SCE_VIB_REC*)pData)->Attr);
    pSce->Data += 6;
    return 1;
}

ULONG Vib_fade_set(SCE_TASK* pSce)
{
    UCHAR* pData;    // script record being decoded (pSce->Data)

    pData = pSce->Data;
    Pad_vib_fade_set(((SCE_VIB_FADE_REC*)pData)->Time, pData[2], pData[3], ((SCE_VIB_FADE_REC*)pData)->Attr);
    pSce->Data += 8;
    return 1;
}

ULONG Message_on(SCE_TASK* pSce)
{
    const UCHAR* d = pSce->Data;
    PeReScdRun* r = S.s->run;
    const unsigned stop = pe_le16(d + 4);
    r->message = d[2], r->messages++;
    PeReLooks* lk = &r->looks;
    /* After an Aot_on door or typewriter in the same frame, "before" is before that one's stops: they end
     * with the frame (pe_re_scd_aot_stops_release), and this message's go on past it */
    if (!r->stop_held) memcpy(r->stop_keep, lk->aot_stopped ? lk->aot_stop_keep : S.s->flags->bits[PE_RE_FG_STOP], 4);
    r->stop_held = 1;
    for (unsigned b = 0; b < 16; b++)
        if (stop >> b & 1)
        {
            pe_re_flag_set(S.s->flags, PE_RE_FG_STOP, 15 - b, 1);
            if (lk->aot_stopped) lk->aot_stop_keep[(15 - b) >> 3] |= (uint8_t)(1u << ((15 - b) & 7));
        }
    pe_re_scd_mess_flg_set(S.s->flags, 0x80);          /* MOJIDISP.C Mess_set: Mess_flg = 0x80, the answer 0 */
    pSce->Data += 6;
    return 1;
}

ULONG Sca_id_set(SCE_TASK* pSce)
{
    const UCHAR* d = pSce->Data;
    S.s->run->sca_id[(d[1] + 1) & 0xFF] = (uint16_t)((pe_le16(d + 2) & 0xFF80) | 1);
    S.s->run->sca_changed = 1;
    pSce->Data += 4;
    return 1;
}

ULONG Col_chg_set(SCE_TASK* pSce)
{
    const UCHAR* d = pSce->Data;
    const int slot = Em_slot(pSce->pWork);
    if (slot >= 0 && S.s->run->looks.color_cycle[slot].set)
    {
        PeReLooks* lk = &S.s->run->looks;
        lk->color_cycle[slot].set = 1;
        lk->color_cycle[slot].ctr = (uint8_t)(d[1] | (lk->color_cycle[slot].ctr & 0xC0));
        lk->color_cycle[slot].cnt = d[2], lk->color_cycle[slot].wait = d[3];
        lk->color_cycle[slot].num = d[4];
    }
    pSce->Data += 5;
    return 1;
}

ULONG Aot_reset(SCE_TASK* pSce)
{
    const UCHAR* d = pSce->Data;
    PeReScdRun* r = S.s->run;
    if (r->nreset < PE_RE_RESETS_MAX)
    {
        PeReReset* rs = &r->reset[r->nreset++];
        rs->id = d[1], rs->sce = d[2], rs->sat = d[3];
        memcpy(rs->data, d + 4, sizeof rs->data);
    }
    r->zone_nothing[d[1] >> 3] &= (uint8_t)~(1u << (d[1] & 7));
    pSce->Data += 10;
    return 1;
}

ULONG Cut_replace(SCE_TASK* pSce)
{
    const UCHAR* d = pSce->Data;
    PeReScdRun* r = S.s->run;
    if (!r->cut_swapped)
        for (int k = 0; k < 256; k++) r->cut_to[k] = r->cut_from[k] = (uint8_t)k;
    r->cut_swapped = 1;
    const uint8_t a = d[1], b = d[2];
    const int cam = r->camera & 0xFF;
    const uint8_t block = pe_re_scd_cut_stale(r, r->camera) ? r->cut_block : r->cut_from[cam];
    for (int k = 0; k < 256; k++)
    {
        if (r->cut_to[k] == a) r->cut_to[k] = b;
        else if (r->cut_to[k] == b) r->cut_to[k] = a;
    }
    for (int k = 0; k < 256; k++) r->cut_from[r->cut_to[k]] = (uint8_t)k;
    const uint8_t named = r->cut_to[block];
    if (named == a)
    {
        if (r->camera != b) r->camera_old = r->camera, r->camera = b, r->picture_kept = 0;
        r->cut_stale = 0;
    }
    else if (named != cam)
    {
        r->cut_stale = 1, r->cut_block = block, r->cut_stale_camera = r->camera;
    }
    else
    {
        r->cut_stale = 0;
    }
    pSce->Data += 3;
    return 1;
}

ULONG Door_model_set(SCE_TASK* pSce)
{
    const UCHAR* d = pSce->Data;
    Em_flush();
    if (d[1] < PE_RE_DOOR_MODELS)
    {
        PeReDoorModel* dm = &S.s->run->looks.door[d[1]];
        const uint16_t ramp = dm->ramp;
        *dm = (PeReDoorModel){.set = 1, .id = d[2], .type = d[3], .be = d[4], .model = d[5],
                              .attr2 = (uint16_t)pe_le16(d + 6), .attr = pe_le16s(d + 8), .ramp = ramp, .rgb = 0x80};
        int16_t* w = S.s->run->works[50 + d[1]];
        w[0] = d[4];
        if (dm->attr2 & 0x800) S.s->run->door_close_sound = 1;
        for (int k = 0; k < 3; k++)
        {
            dm->pos[k] = pe_le16s(d + 10 + 2 * k), dm->dir[k] = pe_le16s(d + 16 + 2 * k);
            w[PE_RE_MEMBER_POS_X + k] = dm->pos[k], w[14 + k] = dm->dir[k];
        }
    }
    pSce->Data += 22;
    return 1;
}

ULONG Sce_shake_on(SCE_TASK* pSce)
{
    const UCHAR* d = pSce->Data;
    const int slide = (int8_t)d[1], copy = (int8_t)d[2];
    if ((slide | copy) && slide >= 0)
        S.s->run->shake_dx = (int8_t)-slide, S.s->run->shake_dy = (int8_t)-copy;
    pSce->Data += 3;
    return 1;
}

ULONG Kage_set(SCE_TASK* pSce)
{
    const UCHAR* d = pSce->Data;
    const int a = d[1] == 1 ? 0 : d[1] == 2 ? 1 :
                  d[1] == 3 && (int8_t)d[2] >= 0 && (int8_t)d[2] < 16 ? 2 + (int8_t)d[2] : -1;
    if (a >= 0 && a < PE_RE_LOOK_ACTORS)
    {
        PeReLooks* lk = &S.s->run->looks;
        lk->shadow[a].set = 1;
        memcpy(lk->shadow[a].rgb, d + 3, 3);
        lk->shadow[a].half_x = pe_le16s(d + 6), lk->shadow[a].half_z = pe_le16s(d + 8);
        lk->shadow[a].off_x = pe_le16s(d + 10), lk->shadow[a].off_z = pe_le16s(d + 12);
    }
    pSce->Data += 14;
    return 1;
}

ULONG Parts_set(SCE_TASK* pSce)
{
    const UCHAR* d = pSce->Data;
    PeReLooks* lk = &S.s->run->looks;
    const int slot = Em_slot(pSce->pWork);
    if (slot >= 0)
    {
        const PeRePartEdit e = {(uint8_t)slot, (int8_t)d[2], (int8_t)d[3], pe_le16s(d + 4)};
        int i = 0;
        while (i < lk->nparts && !(lk->part_edit[i].work == e.work && lk->part_edit[i].part == e.part &&
                                   lk->part_edit[i].field == e.field)) i++;
        if (i < PE_RE_PART_EDITS)
        {
            lk->part_edit[i] = e;
            if (i == lk->nparts) lk->nparts++;
        }
    }
    pSce->Data += 6;
    return 1;
}

ULONG Movie_on(SCE_TASK* pSce)
{
    S.s->run->movie_request = 1u + pSce->Data[1];
    pSce->Data += 2;
    return 1;
}

ULONG Se_vol(SCE_TASK* pSce)
{
    S.s->run->se_scaled ^= 1;
    if (S.s->run->se_scaled) S.s->run->se_percent = pSce->Data[1];
    pSce->Data += 2;
    return 1;
}

ULONG St_map_hint(SCE_TASK* pSce)
{
    S.s->run->looks.map_hint = (uint8_t)(pSce->Data[1] + 1);
    S.s->run->looks.map_hints++;
    S.s->run->looks.map_phase = 1;
    memcpy(S.s->run->looks.map_stop, S.s->flags->bits[PE_RE_FG_STOP], 4);
    pSce->Data += 2;
    return 1;
}

ULONG Evt_next2(SCE_TASK* pSce)
{
    S.s->flags->work[PE_RE_WORK_SPL_LIFE] = (int16_t)PE_RE_SPL_MAX_LIFE;
    S.s->flags->work[PE_RE_WORK_SPL_STATE] = (int16_t)0x8000;
    pSce->Data += 1;
    return 1;
}

ULONG Keep_Item_ck(SCE_TASK* pSce)
{
    const UCHAR item = pSce->Data[1];
    const PeReScdHost* scd = S.s->host ? S.s->host->scd : NULL;
    pSce->Data += 2;
    return scd && scd->has && scd->has(scd->ctx, item) ? 1 : 0;
}

ULONG Sce_Item_lost(SCE_TASK* pSce)
{
    const UCHAR item = pSce->Data[1];
    const PeReScdHost* scd = S.s->host ? S.s->host->scd : NULL;
    if (scd && scd->lose) scd->lose(scd->ctx, item, 0);
    pSce->Data += 2;
    return 1;
}

ULONG Sce_Item_lost2(SCE_TASK* pSce)
{
    const UCHAR* d = pSce->Data;
    const PeReScdHost* scd = S.s->host ? S.s->host->scd : NULL;
    if (scd && scd->lose && d[2]) scd->lose(scd->ctx, d[1], d[2]);
    pSce->Data += 3;
    return 1;
}

ULONG Sce_Item_get(SCE_TASK* pSce)
{
    const UCHAR* d = pSce->Data;
    const PeReScdHost* scd = S.s->host ? S.s->host->scd : NULL;
    if (scd && scd->give) scd->give(scd->ctx, d[1], d[2]);
    pSce->Data += 3;
    return 1;
}

ULONG Sce_Item_cmp(SCE_TASK* pSce)
{
    const UCHAR* d = pSce->Data;
    const PeReScdHost* scd = S.s->host ? S.s->host->scd : NULL;
    int num = scd && scd->equipped_count ? scd->equipped_count(scd->ctx) : -1;
    if (num < 0) num = 1;
    const int n = (uint8_t)num, op = d[1], val = d[2];
    int ok = 1;
    switch (op)
    {
    case 0: ok = val == n; break;
    case 1: ok = val < n; break;
    case 2: ok = !(n < val); break;
    case 3: ok = n < val; break;
    case 4: ok = !(val < n); break;
    case 5: ok = val != n; break;
    case 6: ok = (val & n) != 0; break;
    default: ok = 1; break;
    }
    pSce->Data += 3;
    return ok ? 1 : 0;
}

ULONG Weapon_chg(SCE_TASK* pSce)
{
    const UCHAR item = pSce->Data[1];
    const PeReScdHost* scd = S.s->host ? S.s->host->scd : NULL;
    Em_flush();
    int16_t* type = &S.s->run->works[0][PE_RE_MEMBER_TYPE];
    *type = (int16_t)(((uint16_t)*type & 0xF000) | item);
    if (scd && scd->equip) scd->equip(scd->ctx, item);
    pSce->Data += 2;
    return 1;
}

ULONG Plc_heal(SCE_TASK* pSce)
{
    const PeReScdHost* scd = S.s->host ? S.s->host->scd : NULL;
    S.s->run->heals++;
    S.s->flags->work[PE_RE_WORK_POISON] = S.s->flags->work[PE_RE_WORK_POISON_DOWN] = 0;
    if (scd && scd->heal) scd->heal(scd->ctx);
    pSce->Data += 1;
    return 1;
}

ULONG Poison_ck(SCE_TASK* pSce)
{
    const PeReScdHost* scd = S.s->host ? S.s->host->scd : NULL;
    pSce->Data += 1;
    return S.s->flags->work[PE_RE_WORK_POISON] || (scd && scd->poisoned && scd->poisoned(scd->ctx)) ? 1 : 0;
}

ULONG Poison_clr(SCE_TASK* pSce)
{
    const PeReScdHost* scd = S.s->host ? S.s->host->scd : NULL;
    PeReScdRun* r = S.s->run;
    r->arrived[0] = 0;
    r->actor_stopped[0] = 0;
    r->player_dest.moving = 0;
    r->pl_motion[0] = (PeReSceneMotion){0};
    S.s->flags->work[PE_RE_WORK_POISON] = S.s->flags->work[PE_RE_WORK_POISON_DOWN] = 0;
    if (scd && scd->cure_poison) scd->cure_poison(scd->ctx);
    pSce->Data += 1;
    return 1;
}

ULONG Sce_bgmtbl_set(SCE_TASK* pSce)
{
    const UCHAR* d = pSce->Data;
    const PeReScdHost* scd = S.s->host ? S.s->host->scd : NULL;
    const uint16_t cue = (uint16_t)((d[4] | d[6]) | (d[5] | d[7]) << 8);
    if (!d[3] || (scd && scd->set_room_bgm && scd->set_room_bgm(scd->ctx, d[3] - 1u, d[2], cue)))
        Sce_skip(PE_RE2_OP_SCE_BGMTBL_SET, PE_RE_SKIP_MUSIC_TABLE);
    pSce->Data += 8;
    return 1;
}

ULONG Obj_model_set(SCE_TASK* pSce)
{
    const UCHAR* d = pSce->Data;
    const PeReSceHost* h = S.s->host;
    Em_flush();
    if (d[1] < 32)
    {
        const int slot = 18 + d[1];
        int16_t* w = S.s->run->works[slot];
        w[0] = w[0] ? 0 : (int16_t)((pe_le16(d + 10) | 1) & ~(pe_le16s(d + 12) & 0x20 ? 1 : 0));
        w[PE_RE_MEMBER_ID] = d[2], w[PE_RE_MEMBER_NFLOOR] = d[6], w[PE_RE_MEMBER_TYPE] = (int16_t)pe_le16(d + 8);
        w[PE_RE2_MEMBER_ATTRIBUTE] = pe_le16s(d + 12);
        for (int k = 0; k < 3; k++)
        {
            w[PE_RE_MEMBER_POS_X + k] = pe_le16s(d + 14 + 2 * k), w[14 + k] = pe_le16s(d + 20 + 2 * k);
            w[PE_RE2_MEMBER_OFS_X + k] = pe_le16s(d + 26 + 2 * k), w[PE_RE2_MEMBER_AT_W + k] = pe_le16s(d + 32 + 2 * k);
        }
        if (h && h->super_set) h->super_set(h->ctx, slot, d[7], 0);
        if (h && h->room_object_model && !h->room_object_model(h->ctx, d[1])) w[0] = 0;
        if (d[3] & 0xC0)
            S.s->run->looks.color_cycle[slot] = (PeReColorCycle){.set = 1, .ctr = d[3], .wait = d[4], .num = d[5]};
    }
    pSce->Data += 38;
    return 1;
}

ULONG Flr_set(SCE_TASK* pSce)
{
    const UCHAR* d = pSce->Data;
    const PeReSceHost* h = S.s->host;
    const uint32_t count = h && h->floor_records ? h->floor_records(h->ctx) : 0;
    if (d[1] < count && d[1] < sizeof S.s->run->looks.floor_set)
        S.s->run->looks.floor_set[d[1]] = d[2] == 1 ? 1 : 2;
    pSce->Data += 3;
    return 1;
}

ULONG Aot_on(SCE_TASK* pSce)
{
    const UCHAR id = pSce->Data[1];
    const PeReSceHost* h = S.s->host;
    Em_flush();
    Aot_keep();
    pSce->Data += 2;
    Sce_store_all();
    if (!(h && h->aot_on_now && h->aot_on_now(h->ctx, id)) && S.s->run->naot_on < PE_RE_AOT_ON_MAX)
        S.s->run->aot_on[S.s->run->naot_on++] = id;
    Sce_load_all();
    return 1;
}

ULONG Item_aot_set(SCE_TASK* pSce)
{
    const UCHAR* d = pSce->Data;
    const PeReSceHost* h = S.s->host;
    Em_flush();
    if (d[1] < PE_RE_SLOTS) G.Sce_aot[d[1]] = (VOID*)(d + 2);
    Aot_keep();
    if (h && h->item_model) h->item_model(h->ctx, d, 0);
    pSce->Data += 22;
    return 1;
}

ULONG Item_aot_set_4p(SCE_TASK* pSce)
{
    const UCHAR* d = pSce->Data;
    const PeReSceHost* h = S.s->host;
    Em_flush();
    if (d[1] < PE_RE_SLOTS) G.Sce_aot[d[1]] = (VOID*)(d + 2);
    Aot_keep();
    if (h && h->item_model) h->item_model(h->ctx, d, 1);
    pSce->Data += 30;
    return 1;
}

ULONG Super_set(SCE_TASK* pSce)
{
    const UCHAR* d = pSce->Data;
    const PeReSceHost* h = S.s->host;
    const int slot = Em_slot(pSce->pWork);
    Em_flush();
    if (slot >= 0)
    {
        if (h && h->super_set) h->super_set(h->ctx, slot, d[2], d[3]);
        for (int k = 0; k < 3; k++)
        {
            S.s->run->works[slot][PE_RE_MEMBER_POS_X + k] = pe_le16s(d + 4 + 2 * k);
            S.s->run->works[slot][14 + k] = pe_le16s(d + 10 + 2 * k);
        }
    }
    pSce->Data += 16;
    return 1;
}

ULONG Super_reset(SCE_TASK* pSce)
{
    const UCHAR* d = pSce->Data;
    const int slot = Em_slot(pSce->pWork);
    Em_flush();
    if (slot >= 0)
    {
        int place[3];
        if (pe_re_scd_world(S.s->run, slot, &place[0], &place[1], &place[2], NULL))
            for (int k = 0; k < 3; k++) S.s->run->works[slot][PE_RE_MEMBER_POS_X + k] = (int16_t)place[k];
        S.s->run->looks.super[slot] = 0, S.s->run->looks.super_part[slot] = 0;
        for (int k = 0; k < 3; k++) S.s->run->works[slot][14 + k] = pe_le16s(d + 2 + 2 * k);
    }
    pSce->Data += 8;
    return 1;
}

ULONG Super_on(SCE_TASK* pSce)
{
    const UCHAR* d = pSce->Data;
    const PeReSceHost* h = S.s->host;
    const int slot = Em_slot(pSce->pWork);
    Em_flush();
    if (slot >= 0 && h && h->super_on) h->super_on(h->ctx, slot, d);
    pSce->Data += 16;
    return 1;
}

ULONG Rbj_reset(SCE_TASK* pSce)
{
    const PeReSceHost* h = S.s->host;
    if (h && h->rbj_reset) h->rbj_reset(h->ctx);
    pSce->Data += 1;
    return 1;
}

ULONG Sce_em_pos_ck(SCE_TASK* pSce)
{
    const UCHAR* d = pSce->Data;
    const PeReSceHost* h = S.s->host;
    Em_flush();
    const int blocked = h && h->line_blocked && h->line_blocked(h->ctx, d[1], d[2], pe_le16(d + 4), d[3]);
    pSce->Data += 6;
    return blocked ? 0 : 1;
}

/* SCE0.C Sce_jmp_tbl: the functions that run here. HOST: a gap is a command RE-Play's own handler
 * (pe_re_scd.c step) still does; tools/re2_decomp_tables.py reads this table. */
static SCE_JMP_FUNC Sce_jmp_tbl[PE_RE2_OP_COUNT] =
{
    [PE_RE2_OP_NOP_00] = Nop,
    [PE_RE2_OP_EVT_END] = Evt_end,
    [PE_RE2_OP_EVT_NEXT] = Evt_next,
    [PE_RE2_OP_EVT_CHAIN] = Evt_chain,
    [PE_RE2_OP_EVT_EXEC] = Evt_exec,
    [PE_RE2_OP_EVT_KILL] = Evt_kill,
    [PE_RE2_OP_IFEL_CK] = Ifel_ck,
    [PE_RE2_OP_ELSE_CK] = Else_ck,
    [PE_RE2_OP_ENDIF] = Endif,
    [PE_RE2_OP_SLEEP] = Sleep,
    [PE_RE2_OP_SLEEPING] = Sleeping,
    [PE_RE2_OP_WSLEEP] = Wsleep,
    [PE_RE2_OP_WSLEEPING] = Wsleeping,
    [PE_RE2_OP_FOR] = For,
    [PE_RE2_OP_NEXT] = Next,
    [PE_RE2_OP_WHILE] = While,
    [PE_RE2_OP_EWHILE] = Ewhile,
    [PE_RE2_OP_DO] = Do,
    [PE_RE2_OP_EDWHILE] = Edwhile,
    [PE_RE2_OP_SWITCH] = Switch,
    [PE_RE2_OP_CASE] = Case,
    [PE_RE2_OP_DEFAULT] = Default,
    [PE_RE2_OP_ESWITCH] = Eswitch,
    [PE_RE2_OP_GOTO] = Goto,
    [PE_RE2_OP_GOSUB] = Gosub,
    [PE_RE2_OP_RETURN] = Return,
    [PE_RE2_OP_BREAK] = Break,
    [PE_RE2_OP_FOR2] = For2,
    [PE_RE2_OP_BREAK_POINT] = Break_point,
    [PE_RE2_OP_WORK_COPY] = Work_copy,
    [PE_RE2_OP_NOP_1E] = Nop,
    [PE_RE2_OP_NOP_1F] = Nop,
    [PE_RE2_OP_NOP_20] = Nop,
    [PE_RE2_OP_CK] = Ck,
    [PE_RE2_OP_SET] = Set,
    [PE_RE2_OP_CMP] = Cmp,
    [PE_RE2_OP_SAVE] = Save,
    [PE_RE2_OP_COPY] = Copy,
    [PE_RE2_OP_CALC] = Calc,
    [PE_RE2_OP_CALC2] = Calc2,
    [PE_RE2_OP_ITEM_AOT_SET2] = Item_aot_set2,
    [PE_RE2_OP_SCE_EM_SET] = Sce_em_set,
    [PE_RE2_OP_SCE_EM_SET2] = Sce_em_set2,
    [PE_RE2_OP_DIR_CK] = Dir_ck,
    [PE_RE2_OP_SCE_BGM_CONTROL] = Sce_bgm_control,
    [PE_RE2_OP_MIZU_DIV_SET] = Mizu_div_set,
    [PE_RE2_OP_SE_ON] = Se_on,
    [PE_RE2_OP_SCE_ESPR_ON] = Sce_espr_on,
    [PE_RE2_OP_SCE_ESPR_KILL] = Sce_espr_kill,
    [PE_RE2_OP_SCE_ESPR_CONTROL] = Sce_espr_control,
    [PE_RE2_OP_SCE_ESPR3D_ON] = Sce_espr3d_on,
    [PE_RE2_OP_SCE_ESPR_ON2] = Sce_espr_on2,
    [PE_RE2_OP_SCE_ESPR_KILL2] = Sce_espr_kill2,
    [PE_RE2_OP_SCE_ESPR3D_ON2] = Sce_espr3d_on2,
    [PE_RE2_OP_SCE_ESPR_TASK] = Sce_espr_task,
    [PE_RE2_OP_SCE_RND] = Sce_rnd,
    [PE_RE2_OP_LIGHT_POS_SET] = Light_pos_set,
    [PE_RE2_OP_LIGHT_KIDO_SET] = Light_kido_set,
    [PE_RE2_OP_LIGHT_COLOR_SET] = Light_color_set,
    [PE_RE2_OP_LIGHT_POS_SET2] = Light_pos_set2,
    [PE_RE2_OP_LIGHT_KIDO_SET2] = Light_kido_set2,
    [PE_RE2_OP_LIGHT_COLOR_SET2] = Light_color_set2,
    [PE_RE2_OP_CUT_CHG] = Cut_chg,
    [PE_RE2_OP_CUT_OLD] = Cut_old,
    [PE_RE2_OP_CUT_AUTO] = Cut_auto,
    [PE_RE2_OP_CUT_BE_SET] = Cut_be_set,
    [PE_RE2_OP_PLC_MOTION] = Plc_motion,
    [PE_RE2_OP_PLC_DEST] = Plc_dest,
    [PE_RE2_OP_PLC_NECK] = Plc_neck,
    [PE_RE2_OP_PLC_RET] = Plc_ret,
    [PE_RE2_OP_PLC_CNT] = Plc_cnt,
    [PE_RE2_OP_PLC_STOP] = Plc_stop,
    [PE_RE2_OP_SPLC_RET] = Splc_ret,
    [PE_RE2_OP_SPLC_SCE] = Splc_sce,
    [PE_RE2_OP_AOT_SET] = Aot_set,
    [PE_RE2_OP_DOOR_AOT_SET] = Door_aot_set,
    [PE_RE2_OP_AOT_SET_4P] = Aot_set_4p,
    [PE_RE2_OP_DOOR_AOT_SET_4P] = Door_aot_set_4p,
    [PE_RE2_OP_WORK_SET] = Work_set,
    [PE_RE2_OP_SPEED_SET] = Speed_set,
    [PE_RE2_OP_ADD_SPEED] = Add_speed,
    [PE_RE2_OP_ADD_ASPEED] = Add_aspeed,
    [PE_RE2_OP_POS_SET] = Pos_set,
    [PE_RE2_OP_DIR_SET] = Dir_set,
    [PE_RE2_OP_MEMBER_SET] = Member_set,
    [PE_RE2_OP_MEMBER_SET2] = Member_set2,
    [PE_RE2_OP_MEMBER_COPY] = Member_copy,
    [PE_RE2_OP_MEMBER_CMP] = Member_cmp,
    [PE_RE2_OP_MEMBER_CALC] = Member_calc,
    [PE_RE2_OP_MEMBER_CALC2] = Member_calc2,
    [PE_RE2_OP_PLC_FLG] = Plc_flg,
    [PE_RE2_OP_PLC_ROT] = Plc_rot,
    [PE_RE2_OP_PLC_GUN] = Plc_gun,
    [PE_RE2_OP_PLC_GUN_EFF] = Plc_gun_eff,
    [PE_RE2_OP_SCE_KEY_CK] = Sce_key_ck,
    [PE_RE2_OP_SCE_TRG_CK] = Sce_trg_ck,
    [PE_RE2_OP_SCE_FADE_SET] = Sce_fade_set,
    [PE_RE2_OP_SCE_FADE_ADJUST] = Sce_fade_adjust,
    [PE_RE2_OP_SCE_LINE_START] = Sce_line_start,
    [PE_RE2_OP_SCE_LINE_MAIN] = Sce_line_main,
    [PE_RE2_OP_SCE_LINE_END] = Sce_line_end,
    [PE_RE2_OP_SCE_SCR_MOVE] = Sce_scr_move,
    [PE_RE2_OP_MIRROR_SET] = Mirror_set,
    [PE_RE2_OP_VIB_SET0] = Vib_set0,
    [PE_RE2_OP_VIB_SET1] = Vib_set1,
    [PE_RE2_OP_VIB_FADE_SET] = Vib_fade_set,
    [PE_RE2_OP_MESSAGE_ON] = Message_on,
    [PE_RE2_OP_SCA_ID_SET] = Sca_id_set,
    [PE_RE2_OP_COL_CHG_SET] = Col_chg_set,
    [PE_RE2_OP_AOT_RESET] = Aot_reset,
    [PE_RE2_OP_CUT_REPLACE] = Cut_replace,
    [PE_RE2_OP_DOOR_MODEL_SET] = Door_model_set,
    [PE_RE2_OP_SCE_SHAKE_ON] = Sce_shake_on,
    [PE_RE2_OP_KAGE_SET] = Kage_set,
    [PE_RE2_OP_PARTS_SET] = Parts_set,
    [PE_RE2_OP_MOVIE_ON] = Movie_on,
    [PE_RE2_OP_SE_VOL] = Se_vol,
    [PE_RE2_OP_ST_MAP_HINT] = St_map_hint,
    [PE_RE2_OP_EVT_NEXT2] = Evt_next2,
    [PE_RE2_OP_KEEP_ITEM_CK] = Keep_Item_ck,
    [PE_RE2_OP_SCE_ITEM_LOST] = Sce_Item_lost,
    [PE_RE2_OP_SCE_ITEM_LOST2] = Sce_Item_lost2,
    [PE_RE2_OP_SCE_ITEM_GET] = Sce_Item_get,
    [PE_RE2_OP_SCE_ITEM_CMP] = Sce_Item_cmp,
    [PE_RE2_OP_WEAPON_CHG] = Weapon_chg,
    [PE_RE2_OP_PLC_HEAL] = Plc_heal,
    [PE_RE2_OP_POISON_CK] = Poison_ck,
    [PE_RE2_OP_POISON_CLR] = Poison_clr,
    [PE_RE2_OP_SCE_BGMTBL_SET] = Sce_bgmtbl_set,
    [PE_RE2_OP_OBJ_MODEL_SET] = Obj_model_set,
    [PE_RE2_OP_FLR_SET] = Flr_set,
    [PE_RE2_OP_AOT_ON] = Aot_on,
    [PE_RE2_OP_ITEM_AOT_SET] = Item_aot_set,
    [PE_RE2_OP_ITEM_AOT_SET_4P] = Item_aot_set_4p,
    [PE_RE2_OP_SUPER_SET] = Super_set,
    [PE_RE2_OP_SUPER_RESET] = Super_reset,
    [PE_RE2_OP_SUPER_ON] = Super_on,
    [PE_RE2_OP_RBJ_RESET] = Rbj_reset,
    [PE_RE2_OP_SCE_EM_POS_CK] = Sce_em_pos_ck,
};

int pe_re_sce_runs(unsigned code) {
    return code < PE_RE2_OP_COUNT && Sce_jmp_tbl[code] != NULL;
}

/* ---- the checks (HOST) ------------------------------------------------------------------------ */

static int Sce_sp(const SCE_TASK* p) { return (int)(p->pS_SP - &p->Stack[0][0]); }

/* The task's counters as RE2's arrays hold them */
static int Sce_sound(const SCE_TASK* p) {
    if (p->Sub_ctr < 0 || p->Sub_ctr > 3) return 0;
    const int i = p->Ifel_ctr[p->Sub_ctr], l = p->Loop_ctr[p->Sub_ctr], sp = Sce_sp(p);
    return i >= -1 && i <= 7 && l >= -1 && l <= 3 && sp >= 0 && sp <= 32;
}

/* Whether the command at Data keeps the task's counters in range (RE2 doesn't look). */
static int Sce_fits(const SCE_TASK* p, UCHAR Code) {
    const UCHAR* d = p->Data;
    const int s = p->Sub_ctr, i = p->Ifel_ctr[s], l = p->Loop_ctr[s], sp = Sce_sp(p);
    switch (Code) {
    case PE_RE2_OP_IFEL_CK: return i < 7 && sp < 32;
    case PE_RE2_OP_ELSE_CK: case PE_RE2_OP_ENDIF: return i >= 0 && sp > 0;
    case PE_RE2_OP_SLEEP: case PE_RE2_OP_WSLEEP: case PE_RE2_OP_FOR: case PE_RE2_OP_FOR2:
    case PE_RE2_OP_WHILE: case PE_RE2_OP_DO: case PE_RE2_OP_SWITCH: return l < 3;
    case PE_RE2_OP_SLEEPING: case PE_RE2_OP_WSLEEPING: case PE_RE2_OP_NEXT: case PE_RE2_OP_EWHILE:
    case PE_RE2_OP_EDWHILE: case PE_RE2_OP_ESWITCH: case PE_RE2_OP_BREAK: return l >= 0;
    case PE_RE2_OP_GOSUB: return s < 3 && Sce_proc(d[1]);
    case PE_RE2_OP_RETURN: return s > 0;
    case PE_RE2_OP_GOTO: return (SCHAR)d[1] >= -1 && (SCHAR)d[1] <= 7 && (SCHAR)d[2] >= -1 && (SCHAR)d[2] <= 3;
    case PE_RE2_OP_EVT_KILL: return d[1] < 14;
    default: return 1;
    }
}

static ULONG Sce_end(SCE_TASK* pSce);

/* A command that doesn't fit: what RE-Play's own reader did with it, so a script RE2 would have run
 * off its arrays goes on as it did before (the counter that has no room is left as it is). */
static ULONG Sce_unfit(SCE_TASK* pSce, UCHAR Code) {
    UCHAR* d = pSce->Data;
    const int s = pSce->Sub_ctr;
    switch (Code) {
    case PE_RE2_OP_IFEL_CK: pSce->Data += 4; return 1;            /* no room for the block: its body runs */
    case PE_RE2_OP_ELSE_CK: pSce->Data += U16(d + 2); return 1;   /* nothing open to close */
    case PE_RE2_OP_ENDIF: pSce->Data += 2; return 1;
    case PE_RE2_OP_SLEEP: case PE_RE2_OP_WSLEEP: pSce->Data += 1; return 1;
    case PE_RE2_OP_FOR: case PE_RE2_OP_FOR2: pSce->Data += 6 + S16(d + 2); return 1;   /* the loop is skipped */
    case PE_RE2_OP_SLEEPING: pSce->Data += 3; return 2;
    case PE_RE2_OP_WSLEEPING: pSce->Data += 1; return 2;
    case PE_RE2_OP_NEXT: case PE_RE2_OP_EWHILE: case PE_RE2_OP_ESWITCH: case PE_RE2_OP_BREAK:
        pSce->Data += 2; return 1;
    case PE_RE2_OP_EDWHILE: pSce->Data += 2 + d[1]; return 1;
    case PE_RE2_OP_GOSUB: pSce->Data += 2; return 1;
    case PE_RE2_OP_RETURN: pSce->Status = 0; return 2;            /* as Evt_end at the top */
    case PE_RE2_OP_GOTO: {
        const SCHAR i = (SCHAR)d[1] < -1 ? -1 : (SCHAR)d[1] > 7 ? 7 : (SCHAR)d[1];
        const SCHAR l = (SCHAR)d[2] < -1 ? -1 : (SCHAR)d[2] > 3 ? 3 : (SCHAR)d[2];
        pSce->Ifel_ctr[s] = i, pSce->Loop_ctr[s] = l;
        pSce->pS_SP = pSce->Stack[s] + (i + 1);
        pSce->Data = d + S16(d + 4);
        return 1;
    }
    case PE_RE2_OP_EVT_KILL: pSce->Data += 2; return 1;
    default: return Sce_end(pSce);                                /* While, Do, Switch: the task ends */
    }
}

static ULONG Sce_end(SCE_TASK* pSce) {
    pSce->Status = 0;
    return 2;
}

/* RE-Play's own handler for a command not in the table, on the same task */
static ULONG Sce_step(SCE_TASK* pSce) {
    const ULONG Level = (ULONG)(pSce - Sce.Sce_task);
    const PeReSceHost* h = S.s->host;
    Em_flush();                                               /* the handler reads and writes the works */
    if (pSce == &Sce_spare || !Sce_mapped(Level) || !h || !h->step) {
        Sce_skip(*pSce->Data, PE_RE_SKIP_NO_TASK);
        pSce->Data += pe_imp_scd_size(PE_IMP_RE2, *pSce->Data);
        return 1;
    }
    Sce_store_all();
    const int r = h->step(h->ctx, Sce_run_task(Level));
    Sce_load_all();
    return r == 0 ? 0 : r == 1 ? 1 : 2;
}

/* One command: Sce_jmp_tbl[*pSce->Data](pSce), once it is checked. */
static ULONG Sce_call(SCE_TASK* pSce) {
    if (!Sce_sound(pSce) || !Sce_in(pSce->Data, 1)) return Sce_end(pSce);
    const UCHAR Code = *pSce->Data;
    const ULONG n = pe_imp_scd_size(PE_IMP_RE2, Code);
    if (!n || !Sce_in(pSce->Data, n)) return Sce_end(pSce);   /* unreadable: the task ends */
    pe_re_scd_met[Code]++;                                    /* HOST: diagnostics, for tests */
    if (Code >= PE_RE2_OP_COUNT || !Sce_jmp_tbl[Code]) {
        const ULONG r = Sce_step(pSce);
        return Sce_sound(pSce) ? r : Sce_end(pSce);
    }
    if (!Sce_fits(pSce, Code)) {
        const ULONG r = Sce_unfit(pSce, Code);
        return Sce_sound(pSce) && Sce_in(pSce->Data, 1) ? r : Sce_end(pSce);
    }
    if (Code == PE_RE2_OP_WORK_COPY && S.base != S.copy) {    /* its write needs a copy of the script */
        if (!Sce_copy()) return Sce_end(pSce);
        const ptrdiff_t at = pSce - Sce.Sce_task;
        Sce_rebase(S.copy);
        pSce = &Sce.Sce_task[at];
    }
    S.s->run->executed++;
    if (!pSce->pWork) pSce->pWork = Em_none;                  /* a task RE-Play doesn't keep */
    Em_load(pSce->pWork);
    G.SaveData.Cut_no = (UCHAR)S.s->run->camera;
    Sce.Cut_old = (UCHAR)S.s->run->cut_old;
    Aot_load();
    const ULONG r = Sce_jmp_tbl[Code](pSce);
    Aot_keep();
    const ENEMY_WORK* pEm = pSce->pWork;
    const PeReSceMotion Motion = {Code, Em_slot(pEm), pEm->Move_no, pEm->Move_cnt, pEm->Set_flg_no};
    Em_flush();
    Light_keep();
    Vcut_keep();
    if (S.s->host && S.s->host->motion) S.s->host->motion(S.s->host->ctx, &Motion);   /* RE-Play's motion follows */
    return Sce_sound(pSce) ? r : Sce_end(pSce);
}

/* Whether the task may run one more command: until it yields, as RE2 runs it, unless it has run far past
 * anything a script runs between two yields (pe_re_run_guard.h) */
static int Sce_go(VOID) { return pe_re_run_step(&S.s->run->guard); }

/* HOST: a task that never yields would hang RE2 for good; here it ends, counted, and where it stood is
 * kept for the report (its position in the script, its level). */
static VOID Sce_hung(SCE_TASK* pSce, ULONG Level) {
    PeReScdRun* r = S.s->run;
    r->stopped++;
    r->hung_at = Sce_in(pSce->Data, 1) ? (uint32_t)(pSce->Data - S.base) : 0;
    r->hung_level = (uint8_t)Level;
    Sce_end(pSce);
}

/* ---- the schedulers ---------------------------------------------------------------------------- */

/* SCE0.C Sce_scheduler_main, and DOOR.C Door_scheduler_main: tasks First to Last - 1 */
static VOID Sce_scheduler_levels(ULONG First, ULONG Last)
{
    ULONG D0;           // opcode handler result: 1 = run next opcode, 2 = yield
    ULONG Level;        // task level being run
    SCE_TASK* pSce;     // task slot being run

    for (Level = First; Level < Last; Level++)
    {
        pSce = &Sce.Sce_task[Level];
        if (pSce->Status == 0)
        {
            continue;
        }
        pe_re_run_start(&S.s->run->guard);               // HOST: the task runs until it yields
        while (1)
        {
            if (!Sce_go()) { Sce_hung(pSce, Level); break; }   // HOST: it never yields (pe_re_run_guard.h)
            D0 = Sce_call(pSce);                         // HOST: Sce_jmp_tbl[*pSce->Data](pSce), checked
            pSce = &Sce.Sce_task[Level];                 // HOST: (Work_copy may move the tasks)
            if (D0 == 1)
            {
                continue;
            }
            if (D0 == 2)
            {
                break;
            }
            if ((SCHAR)pSce->Ifel_ctr[(SCHAR)pSce->Sub_ctr] < 0)
            {
                break;
            }
            if (Sce_sp(pSce) <= 0) { Sce_end(pSce); break; }   // HOST: nothing to pop
            pSce->pS_SP--;
            pSce->Data = (UCHAR*)*pSce->pS_SP;
            pSce->Ifel_ctr[(SCHAR)pSce->Sub_ctr]--;
        }
        S.s->run->waiting += pSce->Status != 0;          // HOST: tasks still running
    }
}

/* The state above is the one room's, as RE2's is: a call made while another runs is refused. */
static int Sce_busy;

void pe_re_sce_schedule(const PeReSce *s) {
    if (Sce_busy || !Sce_begin(s)) return;
    Sce_busy = 1;
    s->run->waiting = 0;
    if (s->door) Sce_scheduler_levels(10, 14);          /* DOOR.C Door_scheduler_main */
    else Sce_scheduler_levels(0, 10);                    /* SCE0.C Sce_scheduler_main */
    Sce_finish();
    Sce_busy = 0;
}

/* HOST: an event started by a command, inside the run (Aot_on through SCE_AT.C Sce_Event). RE-Play's
 * commands run on PeReScdRun's tasks (Sce_step), so the event is made there too. */
void pe_re_sce_exec_now(unsigned level, unsigned evt) {
    if (!Sce_busy) return;
    Sce_load_all();
    Event_exec(level, evt);
    Sce_store_all();
}

void pe_re_sce_exec(const PeReSce *s, unsigned level, unsigned evt) {
    if (Sce_busy || !Sce_begin(s)) return;
    Sce_busy = 1;
    Event_exec(level, evt);
    Sce_finish();
    Sce_busy = 0;
}

void pe_re_sce_release(void) {
    if (Sce_busy) return;
    free(S.copy);
    S.copy = NULL, S.copy_size = 0;
}

/* HOST: every record above is a byte-aligned view of its command's bytes (pe_bytes.h), read wherever
 * the command starts; the command's length is checked against the script before it runs. */
PE_BYTES_VIEW_CHECK(SCE_JMP_REC, 4);
PE_BYTES_VIEW_CHECK(SCE_SLEEP_REC, 4);
PE_BYTES_VIEW_CHECK(SCE_FOR_REC, 6);
PE_BYTES_VIEW_CHECK(SCE_BRK_REC, 4);
PE_BYTES_VIEW_CHECK(SCE_COND_REC, 3);
PE_BYTES_VIEW_CHECK(SCE_SWITCH_REC, 4);
PE_BYTES_VIEW_CHECK(SCE_CASE_REC, 6);
PE_BYTES_VIEW_CHECK(SCE_GOTO_REC, 6);
PE_BYTES_VIEW_CHECK(SCE_CK_REC, 4);
PE_BYTES_VIEW_CHECK(SCE_CMP_REC, 6);
PE_BYTES_VIEW_CHECK(SCE_SAVE_REC, 4);
PE_BYTES_VIEW_CHECK(SCE_CALC_REC, 6);
PE_BYTES_VIEW_CHECK(SCE_ESPR2_REC, 16);
PE_BYTES_VIEW_CHECK(SCE_ESPR3D_REC, 22);
PE_BYTES_VIEW_CHECK(SCE_ESPR3D2_REC, 22);
PE_BYTES_VIEW_CHECK(SCE_PLC_DEST_REC, 8);
PE_BYTES_VIEW_CHECK(SCE_PLC_NECK_REC, 10);
PE_BYTES_VIEW_CHECK(SCE_SPEED_REC, 4);
PE_BYTES_VIEW_CHECK(SCE_POS_REC, 8);
PE_BYTES_VIEW_CHECK(SCE_DIR_REC, 8);
PE_BYTES_VIEW_CHECK(SCE_MEMBER_SET_REC, 4);
PE_BYTES_VIEW_CHECK(SCE_MEMBER_CMP_REC, 6);
PE_BYTES_VIEW_CHECK(SCE_PLC_FLG_REC, 4);
PE_BYTES_VIEW_CHECK(SCE_PLC_ROT_REC, 4);
PE_BYTES_VIEW_CHECK(SCE_KEY_REC, 4);
PE_BYTES_VIEW_CHECK(SCE_FADE_REC, 6);
PE_BYTES_VIEW_CHECK(SCE_FADE_ADJ_REC, 4);
PE_BYTES_VIEW_CHECK(SCE_LINE_START_REC, 4);
PE_BYTES_VIEW_CHECK(SCE_LINE_MAIN_REC, 6);
PE_BYTES_VIEW_CHECK(SCE_SCR_MOVE_REC, 4);
PE_BYTES_VIEW_CHECK(SCE_MIRROR_REC, 8);
PE_BYTES_VIEW_CHECK(SCE_VIB_REC, 6);
PE_BYTES_VIEW_CHECK(SCE_VIB_FADE_REC, 8);
PE_BYTES_VIEW_CHECK(SCE_LIGHT_POS_REC, 6);
PE_BYTES_VIEW_CHECK(SCE_LIGHT_KIDO_REC, 4);
PE_BYTES_VIEW_CHECK(SCE_LIGHT_KIDO2_REC, 6);
