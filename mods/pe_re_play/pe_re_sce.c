/* RE2's script scheduler and command functions, from the decompilation's SCE0.C, SCE1.C, SCE2.C and
 * DOOR.C (Bio2/prog), run on RE-Play's tasks. pe_re_sce.h says what comes from the host.
 *
 * Everything below the adapter keeps the decompilation's text: its types are named here, and the few
 * lines that differ say so (HOST:). RE2 trusts its own scripts; here every command goes through
 * Sce_call, which first checks that it lies inside the script and that its counters stay inside the
 * task, and ends the task (as RE-Play's own reader does) when they wouldn't. A command whose function
 * isn't in Sce_jmp_tbl yet runs RE-Play's own handler (pe_re_scd.c step). */
#include "pe_re_sce.h"

#include <stdlib.h>
#include <string.h>

#include "pe_re2_decomp.h"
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
/* HOST: a MATRIX* names the work it belongs to, as pe_re_esp.c takes it */
typedef PeReEspMat MATRIX;

/* SCE0.H SCE_TASK. HOST: pWork is the work's slot in PeReScdRun.works (pe_re_scd.c work_slot). */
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
    SCHAR pWork;                       // HOST: the work this task drives, as a slot
    SHORT Spd[12];                     // Spd_x .. Adspd_z
    ULONG R_no_bak;                    // saved Routine_0..3 of pWork, pushed/popped by Plc_stop
} SCE_TASK;

typedef ULONG (*SCE_JMP_FUNC)(SCE_TASK*);

/* SCE0.H SCENARIO: the parts the functions here use */
static struct
{
    SCE_TASK Sce_task[14];             // the 14 script task slots
    UCHAR* pCScd;                      // current script buffer
    UCHAR Type;                        // 0 = room script, nonzero = door scene script
} Sce;

/* What the functions read of G and Moji. HOST: Sce_work (and F_atari, the work word before it) are
 * RE-Play's flags->work; Status_flg's voice bit and the message flag come from the host. */
#define F_atari pF_atari[0]
static struct
{
    struct
    {
        SHORT* pF_atari;
        SHORT* Sce_work;
    } SaveData;
} G;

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
    int own;                           /* what's left of this task's budget */
} S;

static SCE_TASK Sce_spare;             /* a level the run doesn't keep (a room's 10-13, a door's 0-9) */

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
    p->pWork = t->work;
    memcpy(p->Spd, t->spd, sizeof p->Spd);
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
    t->work = p->pWork;
    memcpy(t->spd, p->Spd, sizeof t->spd);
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
    Sce_load_all();
    return 1;
}

static VOID Sce_finish(VOID) { Sce_store_all(); }

/* Whether n bytes at p lie inside the script */
static int Sce_in(const UCHAR* p, ULONG n) {
    return p >= S.base && n <= S.size && (ULONG)(p - S.base) <= S.size - n;
}

/* The script's procedure Evt_no, or NULL (RE2 reads its table without looking) */
static UCHAR* Sce_proc(ULONG Evt_no) {
    if (Evt_no >= S.procs) return NULL;
    const ULONG D0 = (ULONG)(Sce.pCScd[2 * Evt_no] | Sce.pCScd[2 * Evt_no + 1] << 8);
    return D0 < S.s->cscd_len ? Sce.pCScd + D0 : NULL;
}

/* Unaligned reads and writes: RE2's records start at any byte here */
static USHORT U16(const UCHAR* p) { return (USHORT)(p[0] | p[1] << 8); }
static SHORT S16(const UCHAR* p) { return (SHORT)U16(p); }
static VOID W16(UCHAR* p, SHORT v) { p[0] = (UCHAR)v, p[1] = (UCHAR)((USHORT)v >> 8); }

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
static VOID Sce_skip(UCHAR Code) {
    if (S.s->host && S.s->host->skipped) S.s->host->skipped(S.s->host->ctx, Code);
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
    register SHORT* pSpd;       // walks the speed words of the task being cleared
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
    pSpd = pTask->Spd;
    i = 12;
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
static SCE_JMP_FUNC Sce_jmp_tbl[PE_RE2_OP_COUNT];

#pragma pack(push, 1)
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

ULONG Sleep(SCE_TASK* pSce)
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
    while (pData < pEnd && pSce->Status && Sce_in(pData, 3) && *S.s->budget > 0)
    {
        Logic_op = ((SCE_COND_REC*)pData)->Logic_op;
        pData += 2;
        pSce->Data = pData;
        (*S.s->budget)--;                                // HOST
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

/* SCE2.C */

/* HOST: the matrix as pe_re_esp.c names it, and whether RE-Play can place an effect on it */
static MATRIX* Get_matrix(SCHAR Work_kind, SCHAR Work_no)
{
    const PeReSceHost* h = S.s->host;
    S.mat = pe_re_esp_mat((UCHAR)Work_kind, (UCHAR)Work_no);
    S.mat_ok = h && h->matrix ? h->matrix(h->ctx, (UCHAR)Work_kind, (UCHAR)Work_no) : 1;
    return &S.mat;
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
        Sce_skip(*pData);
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
        Sce_skip(*pData);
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
    [PE_RE2_OP_SCE_ESPR_ON] = Sce_espr_on,
    [PE_RE2_OP_SCE_ESPR_KILL] = Sce_espr_kill,
    [PE_RE2_OP_SCE_ESPR_CONTROL] = Sce_espr_control,
    [PE_RE2_OP_SCE_ESPR3D_ON] = Sce_espr3d_on,
    [PE_RE2_OP_SCE_ESPR_ON2] = Sce_espr_on2,
    [PE_RE2_OP_SCE_ESPR_KILL2] = Sce_espr_kill2,
    [PE_RE2_OP_SCE_ESPR3D_ON2] = Sce_espr3d_on2,
    [PE_RE2_OP_SCE_ESPR_TASK] = Sce_espr_task,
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
    if (pSce == &Sce_spare || !Sce_mapped(Level) || !h || !h->step) {
        Sce_skip(*pSce->Data);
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
    const ULONG r = Sce_jmp_tbl[Code](pSce);
    return Sce_sound(pSce) ? r : Sce_end(pSce);
}

/* The frame's budget: whether the task may run one more command */
static int Sce_go(VOID) {
    PeReScdRun* r = S.s->run;
    if (*S.s->budget <= 0 || r->movie_request) return 0;
    if (S.own-- <= 0) { r->stopped++; return 0; }
    (*S.s->budget)--;
    return 1;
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
        S.own = S.s->task_budget;                        // HOST: each task's share of the budget
        while (1)
        {
            if (!Sce_go()) break;                        // HOST: out of budget, or a movie asked for
            D0 = Sce_call(pSce);                         // HOST: Sce_jmp_tbl[*pSce->Data](pSce), checked
            pSce = &Sce.Sce_task[Level];                 // HOST: (Work_copy may move the tasks)
            if (D0 == 1)
            {
                continue;
            }
            if (D0 == 2)
            {
                // HOST: the task a movie interrupted, to finish after it
                if (S.s->run->movie_request) S.s->run->movie_task = (unsigned)Level - First + 1;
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

void pe_re_sce_exec(const PeReSce *s, unsigned level, unsigned evt) {
    if (Sce_busy || !Sce_begin(s)) return;
    Sce_busy = 1;
    Event_exec(level, evt);
    Sce_finish();
    Sce_busy = 0;
}
