/* RE2's effect sprites, ported from the decompilation's ESP.C and ESP_R.C (Bio2/prog). pe_re_esp.h
 * says what comes from the host. The routines below Esp_00 keep the decompilation's text: its
 * types are named here, and the few lines that differ say so (HOST:). */
#include "pe_re_esp.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef void VOID;
typedef uint8_t UCHAR;
typedef int8_t SCHAR;
typedef int8_t CHAR;
typedef int16_t SHORT;
typedef uint16_t USHORT;
typedef int32_t LONG;
typedef uint32_t ULONG;
typedef int INT;
typedef intptr_t LONGPTR;
typedef uintptr_t ULONGPTR;
typedef PeReEspWork ESP_WORK;
typedef struct { LONG vx, vy, vz, pad; } VECTOR;
typedef struct { SHORT vx, vy, vz, pad; } SVECTOR;
typedef struct { SHORT x, y, w, h; } RECT;
typedef struct { UCHAR pGp, nSpr, Time, Twh; SHORT Hotx, Hoty; } SSEQUENCE;     /* ESP.H */
typedef struct { SHORT Off_x, Off_z, R_x, Half_R_z; } ATTACK_WORK;              /* ESP_R.H */
/* the few ENEMY_WORK fields the routines read after a hit, which never comes here */
typedef struct { SHORT X, Y, Z, Ofs_y; } ATD;
typedef struct { UCHAR Id; USHORT Be_flg; SHORT Pos_x, Pos_y, Pos_z; ATD Atd[1]; } ENEMY_WORK;

/* The pool and host of the call under way, and ESP.C's pESP (the slot being run). */
static struct {
    PeReEspPool *pool;
    const PeReEspHost *host;
    PeReEspWork *cur;
} S;
#define pESP (S.cur)
#define Esp (S.pool->slot)

/* What the routines read of G and Game. HOST: G.Player.Type and the head height come from the host;
 * the rest is written after hits that never come here, and nothing reads it back. */
static struct {
    struct {
        UCHAR Type, Damage_cnt, Poison_down;
        USHORT Poison_timer;
        LONG Pos_y;
        ATD Atd[1];
    } Player;
    struct { UCHAR Dummy1[2]; } SaveData;
    VECTOR Wep_hit_pos;
} G;
static struct { UCHAR Plight_flg; } Game;
static LONG Ground_in_flg;

#define MOD_S(res, num, den) ((res) = (num) % (den))        /* def/DIV_CK.H */
#define DIV_U(res, num, den) ((res) = (num) / (den))

/* EM_SUB.C Rnd: the low byte of G.Random's high half... of its 16 bits: c = bits 7-14, the low byte
 * gains c and the high byte becomes c. Rnd_s32 is the same value read as a LONG (0-255). */
static UCHAR Rnd(VOID) {
    const USHORT w = S.pool->random, c = (USHORT)((w >> 7) & 0xFF);
    const UCHAR low = (UCHAR)((w & 0xFF) + c);
    S.pool->random = (USHORT)(low | c << 8);
    return low;
}
#define Rnd_s32() ((LONG)Rnd())

unsigned pe_re_esp_rnd(PeReEspPool *pool) {
    const uint16_t w = pool->random, c = (uint16_t)((w >> 7) & 0xFF);
    const uint8_t low = (uint8_t)((w & 0xFF) + c);
    pool->random = (uint16_t)(low | c << 8);
    return low;
}

/* ESP_WORK+0x14: Free4 and Free5 read as one LONG (ESP_R.H ESP_GROUND_Y) */
#define GROUND_GET(p) ((LONG)((ULONG)(p)->Free4 | (ULONG)(p)->Free5 << 16))
#define GROUND_SET(p, v) do { const ULONG gv_ = (ULONG)(LONG)(v); (p)->Free4 = (USHORT)gv_; (p)->Free5 = (USHORT)(gv_ >> 16); } while (0)
/* *(ULONG*)&p->Routine0 = 0: Routine0, Routine1, Free0 and Free1 */
#define ZERO_RTN(p) ((p)->Routine0 = (p)->Routine1 = (p)->Free0 = (p)->Free1 = 0)
/* (SVECTOR*)&p->Pos_x: the three shorts from there */
#define SV_OF(p, f) (&(SVECTOR){(p)->f##_x, (p)->f##_y, (p)->f##_z, 0})
/* (MATRIX*)&GsIDMATRIX and (MATRIX*)pESP->m */
#define MAT_ID ((PeReEspMat){0, 0})
#define MAT_SLOT(p) ((PeReEspMat){PE_RE_ESP_MAT_SLOT, (UCHAR)((p) - Esp)})
#define FLG_CK_COMMON(bit) (S.host && S.host->flag && S.host->flag(S.host->ctx, 4, (bit)))   /* Common_flg */

static uint32_t rd16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
static uint32_t rd32(const uint8_t *p) { return rd16(p) | rd16(p + 2) << 16; }

/* pAnmseq[i]: frames past the data read as zeros (Time 0, pGp 0: the effect ends), as nothing past
 * the data can be read here. A copy, read at once. */
static SSEQUENCE *ANM(const ESP_WORK *p, ULONG i) {
    static SSEQUENCE s;
    if (!p->anm || i >= p->anm_count) return memset(&s, 0, sizeof s);
    const uint8_t *a = p->anm + i * 8;
    s = (SSEQUENCE){a[0], a[1], a[2], a[3], (SHORT)rd16(a + 4), (SHORT)rd16(a + 6)};
    return &s;
}

/* *(MSEQUENCE*)p = p->pMoveseq[i] (ESP_MSEQ_COPY for i 0): the 24-byte step into offsets 0..0x17 */
static void MSEQ_LOAD(ESP_WORK *p, ULONG i) {
    uint8_t b[24] = {0};
    const uint64_t at = (uint64_t)p->pMoveseq + (uint64_t)i * 24;
    if (p->moves && at + 24 <= p->move_size) memcpy(b, p->moves + at, 24);
    p->Routine0 = b[0], p->Routine1 = b[1], p->Free0 = b[2], p->Free1 = b[3];
    p->Transx = (USHORT)rd16(b + 4), p->Transy = (USHORT)rd16(b + 6);
    p->Add_x = (SCHAR)b[8], p->Add_y = (SCHAR)b[9], p->Add_z = (SCHAR)b[10], p->Free2 = b[11];
    p->Speed_x = (SHORT)rd16(b + 12), p->Speed_y = (SHORT)rd16(b + 14), p->Speed_z = (SHORT)rd16(b + 16);
    p->Free3 = (USHORT)rd16(b + 18), p->Free4 = (USHORT)rd16(b + 20), p->Free5 = (USHORT)rd16(b + 22);
}

/* The game around the effects, through the host. */
static LONG Sca_get_ground(VECTOR *v, LONG r, LONG att, LONG flg) {
    (void)r, (void)att, (void)flg;
    int inside = 0;
    LONG y = INT32_MAX;
    if (S.host && S.host->ground) {
        const int32_t pos[3] = {v->vx, v->vy, v->vz};
        y = S.host->ground(S.host->ctx, pos, &inside);
    }
    Ground_in_flg = inside != 0;
    return y;
}
static LONG Water_ck(LONG x, LONG z) {
    return S.host && S.host->water ? S.host->water(S.host->ctx, x, z) : 0;
}
static VOID Snd_se_stad(ULONG code, const VECTOR *v) {
    if (!S.host || !S.host->sound) return;
    const int32_t pos[3] = {v->vx, v->vy, v->vz};
    S.host->sound(S.host->ctx, code, pos);
}
/* HOST: hits. The host runs the battles, so the effects strike nothing. */
static LONGPTR Pos_em_at_ck(const VECTOR *v, LONG dir, const ATTACK_WORK *aw, LONG flg) {
    (void)v, (void)dir, (void)aw, (void)flg;
    return 0;
}
static void *Pos_pl_at_ck(const VECTOR *v, LONG r, LONG flg) {
    (void)v, (void)r, (void)flg;
    return NULL;
}
static ENEMY_WORK *PL_Hit_em(const void *player) {
    (void)player;
    return NULL;
}
static LONG Oba_ck_em_at(const SVECTOR *v, LONG r, LONG bit) {
    (void)v, (void)r, (void)bit;
    return 0;
}
/* HOST: not reached (they follow a hit) or not kept: the pad's motor, the Spark Shot's flashes */
static VOID Pad_vib_set0(LONG a, LONG b) { (void)a, (void)b; }
static VOID Pad_vib_fade_set(LONG a, LONG b, LONG c, LONG d) { (void)a, (void)b, (void)c, (void)d; }
static VOID Fade_set(LONG a, LONG b, LONG c, LONG d) { (void)a, (void)b, (void)c, (void)d; }
static VOID Fade_adjust(LONG a, LONG b, LONG c, const RECT *r) { (void)a, (void)b, (void)c, (void)r; }
static VOID Fade_off(LONG a) { (void)a; }
static LONG SquareRoot0(LONG a) { return a > 0 ? (LONG)sqrt((double)a) : 0; }
static LONG Snd_se_dir_ck_s32(LONG bx, LONG bz, LONG tx, LONG tz) { (void)bx, (void)bz, (void)tx, (void)tz; return 0; }

/* libgte's rsin/rcos: 4096 is a full turn and 1.0 */
static LONG esp_sin(LONG a) { return (LONG)lround(4096.0 * sin((a & 0xFFF) * (acos(-1.0) / 2048.0))); }
static LONG esp_cos(LONG a) { return esp_sin(a + 0x400); }

PeReEspMat pe_re_esp_mat(unsigned kind, unsigned no) {
    kind &= 0xFF, no &= 0xFF;
    /* SCE2.C Get_matrix: the no picks an enemy (3), an object (4) or an enemy's part (0xC0); the rest
     * name one matrix whatever it is */
    const int numbered = kind & 0x80 ? (kind & 0x60) == 0x40 : kind == 3 || kind == 4 || kind == PE_RE_ESP_MAT_SLOT;
    return (PeReEspMat){(uint8_t)kind, (uint8_t)(numbered ? no : 0)};
}
static int same_mat(PeReEspMat a, PeReEspMat b) { return a.kind == b.kind && a.no == b.no; }

/* *(MATRIX*)pEsp->m = *pmat */
static int get_matrix(PeReEspMat mat, PeReEspMatrix *out) {
    if (mat.kind == 0) {
        *out = (PeReEspMatrix){{{4096, 0, 0}, {0, 4096, 0}, {0, 0, 4096}}, {0, 0, 0}};
        return 0;
    }
    if (mat.kind == PE_RE_ESP_MAT_SLOT) {
        const ESP_WORK *e = &Esp[mat.no < PE_RE_ESP_SLOTS ? mat.no : 0];
        memcpy(out->m, e->m, sizeof out->m);
        memcpy(out->t, e->t, sizeof out->t);
        return 0;
    }
    return S.host && S.host->matrix ? S.host->matrix(S.host->ctx, mat, out) : -1;
}

/* ESP.C Esp_call, Esp_call2, Esp_call3, Esp_call3D and Esp_call3D2 in one: be_flg 0xA003 (0x4000 for
 * Esp_call3), Id2 and DirY from dir_y_id2 for call2 and 3D2, Cdir from dsv for 3D and 3D2. */
static UCHAR esp_call(ULONG bit, ULONG dir, PeReEspMat pmat, const SVECTOR *svec, const SVECTOR *dsv, USHORT be_flg,
                      int has_id2) {
    const ULONG id = bit >> 24, tp = (UCHAR)(bit >> 16);
    PeReEspData d = {0};
    PeReEspMatrix m;
    /* HOST: the game reads pEspdt[id] whether or not it is loaded; here such a call does nothing */
    if (!S.host || !S.host->data || S.host->data(S.host->ctx, id, tp, &d) || !d.frames || !d.frame_count) return 0xFF;
    if (get_matrix(pmat, &m)) return 0xFF;
    /* pMove = pEspmv[id] + its table for type & 7, then the group count; the parent's steps follow
     * the first group's step count */
    ULONG table = 0, nseq = 1;
    if (d.moves && d.move_size >= 16) {
        table = rd16(d.moves + 2 * (tp & 7)) * 4;
        if (table + 4 <= d.move_size) nseq = rd32(d.moves + table) & 0xFFFF;
    }
    if (!nseq) nseq = 1;   /* HOST: a table of no groups would wrap the count */
    const ULONG first = table + 4;

    LONG n = PE_RE_ESP_SLOTS;
    while (n != 0) {
        n--;
        if (Esp[n].Be_flg == 0) goto found;
    }
    return 0xFF;
found:;
    const LONG slot = n;
    ESP_WORK *pEsp = &Esp[slot];
    memset(pEsp, 0, sizeof *pEsp);
    pEsp->Be_flg = be_flg;
    pEsp->Wk_no = 0;
    pEsp->Padd0 = 0;
    pEsp->Id = (UCHAR)id;
    pEsp->Id2 = has_id2 ? (UCHAR)dir : 0;
    pEsp->Type = (UCHAR)tp;
    pEsp->Mov_cnt = 0;
    pEsp->anm = d.frames, pEsp->anm_count = d.frame_count;
    pEsp->Anm_time = ANM(pEsp, 0)->Time;
    pEsp->Anm_cnt = 0;
    pEsp->DirY = has_id2 ? (SHORT)(dir >> 16) : (SHORT)dir;
    pEsp->Mov_x = pEsp->Mov_y = pEsp->Mov_z = 0;
    pEsp->Tpage = d.tpage;
    if (svec) pEsp->Hot_x = svec->vx, pEsp->Hot_y = svec->vy, pEsp->Hot_z = svec->vz;
    pEsp->Clut = (USHORT)(d.clut + (tp >> 3) * 0x40);
    pEsp->Pos_x = pEsp->Pos_y = pEsp->Pos_z = 0;
    pEsp->Mag = (USHORT)bit;
    pEsp->Old_x = pEsp->Old_y = pEsp->Old_z = 0;
    pEsp->Padd1 = 1;
    pEsp->Cdir_x = pEsp->Cdir_y = pEsp->Cdir_z = 0;
    if (dsv) pEsp->Cdir_x = dsv->vx, pEsp->Cdir_y = dsv->vy, pEsp->Cdir_z = dsv->vz;
    pEsp->Padd2 = 0;
    memcpy(pEsp->m, m.m, sizeof m.m);
    memcpy(pEsp->t, m.t, sizeof m.t);
    pEsp->pMat = pmat;
    pEsp->moves = d.moves, pEsp->move_size = d.moves ? d.move_size : 0;
    pEsp->pMoveseq = first + 4;
    pEsp->tag = d.tag;
    MSEQ_LOAD(pEsp, 0);

    /* one child per remaining move group, searching on down from the parent's slot; the body (from
     * Be_flg on) is the parent's, Wk_no the parent and pMoveseq group nseq's steps */
    while (--nseq != 0) {
        const ESP_WORK *pSrc = &Esp[slot];
        while (n != 0) {
            n--;
            if (Esp[n].Be_flg == 0) goto found_child;
        }
        return 0xFE;
found_child:
        pEsp = &Esp[n];
        *pEsp = *pSrc;
        pEsp->Wk_no = (UCHAR)slot;
        ULONG grp = first;
        ULONG j = nseq;
        do {
            j--;
            const ULONG steps = pEsp->moves && grp + 4 <= pEsp->move_size ? rd32(pEsp->moves + grp) & 0xFFFF : 0;
            grp += (steps * 6 + 1) * 4;
        } while (j != 0);
        pEsp->pMoveseq = grp + 4;
        MSEQ_LOAD(pEsp, 0);
    }
    return (UCHAR)slot;
}

static UCHAR Esp_call3(ULONG bit, LONG dir_y, PeReEspMat pmat, const SVECTOR *svec) {
    return esp_call(bit, (ULONG)dir_y, pmat, svec, NULL, 0x4000, 0);
}

static VOID Esp_pos_matrix(VOID);
static VOID Esp_pos(LONG Run_rtn0);
static VOID ESP_RUN(ULONG idx);

static VOID Esp_00(VOID);
static VOID Esp_01(VOID);
static VOID Esp_02(VOID);
static VOID Esp_03(VOID);
static VOID Esp_04(VOID);
static VOID Esp_05(VOID);
static VOID Esp_06(VOID);
static VOID Esp_07(VOID);
static VOID Esp_08(VOID);
static VOID Esp_09(VOID);
static VOID Esp_0a(VOID);
static VOID Esp_0b(VOID);
static VOID Esp_0c(VOID);
static VOID Esp_0d(VOID);
static VOID Esp_0e(VOID);
static VOID Esp_0f(VOID);
static VOID Esp_10(VOID);
static VOID Esp_11(VOID);
static VOID Esp_12(VOID);
static VOID Esp_13(VOID);
static VOID Esp_14(VOID);
static VOID Esp_15(VOID);
static VOID Esp_16(VOID);
static VOID Esp_17(VOID);
static VOID Esp_18(VOID);
static VOID Esp_19(VOID);
static VOID Esp_1a(VOID);
static VOID Esp_1b(VOID);
static VOID Esp_1c(VOID);
static VOID Esp_1d(VOID);
static VOID Esp_1e(VOID);
static VOID Esp_1f(VOID);
static VOID Esp_20(VOID);
static VOID Esp_21(VOID);
static VOID Esp_22(VOID);
static VOID Esp_23(VOID);
static VOID Esp_24(VOID);
static VOID Esp_25(VOID);
static VOID Esp_26(VOID);
static VOID Esp_27(VOID);
static VOID Esp_28(VOID);
static VOID Esp_29(VOID);
static VOID Esp_2a(VOID);
static VOID Esp_2b(VOID);
static VOID Esp_2c(VOID);
static VOID Esp_2d(VOID);
static VOID Esp_2e(VOID);
static VOID Esp_2f(VOID);
static VOID Esp_30(VOID);
static VOID Esp_31(VOID);
static VOID Esp_32(VOID);
static VOID Esp_33(VOID);
static VOID Esp_34(VOID);
static VOID Esp_35(VOID);
static VOID Esp_36(VOID);
static VOID Esp_37(VOID);
static VOID Esp_38(VOID);
static VOID Esp_39(VOID);
static VOID Esp_3a(VOID);
static VOID Esp_3b(VOID);
static VOID Esp_3c(VOID);
static VOID Esp_3d(VOID);
static VOID Esp_3e(VOID);
static VOID Esp_3f(VOID);
static VOID Esp_40(VOID);
static VOID Esp_41(VOID);
static VOID Esp_42(VOID);
static VOID Esp_43(VOID);
static VOID Esp_44(VOID);
static VOID Esp_45(VOID);
static VOID Esp_46(VOID);
static VOID Esp_47(VOID);
static VOID Esp_48(VOID);
static VOID Esp_49(VOID);
static VOID Esp_4a(VOID);
static VOID Esp_4b(VOID);
static VOID Esp_4c(VOID);
static VOID Esp_4d(VOID);
static VOID Esp_4e(VOID);
static VOID Esp_4f(VOID);
static VOID Esp_50(VOID);
static VOID Esp_51(VOID);
static VOID Esp_52(VOID);
static VOID Esp_53(VOID);
static VOID Esp_54(VOID);
static VOID Esp_55(VOID);
static VOID Esp_56(VOID);
static VOID Esp_57(VOID);
static VOID Esp_58(VOID);
static VOID Esp_59(VOID);
static VOID Esp_5a(VOID);
static VOID Esp_5b(VOID);
static VOID Esp_5c(VOID);
static VOID Esp_5d(VOID);
static VOID Esp_5e(VOID);
static VOID Esp_5f(VOID);

/* ESP_R.C */
static VOID Esp_00(VOID)
{
    return;
}

static VOID Esp_01(VOID)
{
    SSEQUENCE* pAnm;   // animation step selected by Anm_cnt (its Time reloads Anm_time)

    pESP->Be_flg = pESP->Free3;
    pESP->Tpage |= pESP->Free4;
    pESP->Anm_cnt = pESP->Free0;
    pAnm = ANM(pESP, pESP->Anm_cnt);
    pESP->Anm_time = pAnm->Time;
    pESP->Mov_cnt += pESP->Free2;
    MSEQ_LOAD(pESP, pESP->Mov_cnt);
}

static VOID Esp_02(VOID)
{
    LONG Anm_off;   // random offset 0..Free5 added to Free0 to pick the animation frame
    UCHAR* pTime;   // Time byte of the chosen animation step

    pESP->Be_flg = pESP->Free3;
    pESP->Tpage |= pESP->Free4;
    // signed remainder of the animation frame, picked from Free0 .. Free0 + Free5
    MOD_S(Anm_off, Rnd_s32(), (LONG)pESP->Free5 + 1);
    pESP->Anm_cnt = (UCHAR)(pESP->Free0 + (CHAR)Anm_off);
    pTime = &ANM(pESP, pESP->Anm_cnt)->Time;
    pESP->Anm_time = *pTime;
    pESP->Mov_cnt += pESP->Free2;
    MSEQ_LOAD(pESP, pESP->Mov_cnt);
}

static VOID Esp_03(VOID)
{
    if (pESP->Free1 != 0)
    {
        pESP->Free1--;
    }
    else
    {
        pESP->Mov_cnt += pESP->Free2;
        MSEQ_LOAD(pESP, pESP->Mov_cnt);
    }
}

static VOID Esp_04(VOID)
{
    if (pESP->Free1 != 0)
    {
        pESP->Free1--;
    }
    else
    {
        Esp_01();
    }
}

static VOID Esp_05(VOID)
{
    LONG water;       // water surface height at the effect (0 = no water)
    LONG ground;      // ground height under the effect (Sca_get_ground)
    UCHAR idx;        // routine index: Free0 when the ground height changed, else Free1
    VECTOR tvec;      // probe position copied from the effect's Pos
    ESP_WORK* pEsp;   // local alias of pESP

    water = Water_ck(pESP->Pos_x, pESP->Pos_z);
    if (water != 0 && water < pESP->Pos_y)
    {
        Esp_call3(pESP->Mag | 0x1A010000, 0, MAT_ID, SV_OF(pESP, Pos));
        pEsp = pESP;
        pEsp->Routine1 = 0;
        pEsp->Routine0 = 0;
        pEsp->Be_flg = 0;
        if (pESP->Id == 0x1D)
        {
            ESP_RUN(pESP->Free0);
        }
    }
    else
    {
        tvec.vx = pESP->Pos_x;
        tvec.vy = pESP->Pos_y;
        tvec.vz = pESP->Pos_z;
        ground = Sca_get_ground(&tvec, 2, 0x2000, 0);
        if (ground < tvec.vy)
        {
            ESP_RUN(pESP->Free0);
        }
        else if (Ground_in_flg != 0)
        {
            idx = (ground != GROUND_GET(pESP)) ? pESP->Free0 : pESP->Free1;
            ESP_RUN(idx);
        }
        else
        {
            GROUND_SET(pESP, ground);
        }
    }
}

static VOID Esp_06(VOID)
{
    ESP_WORK* p = pESP;   // local alias of pESP

    if (p->Free0 != 0)
    {
        p->Free0--;
    }
    else
    {
        p->Routine1 = 0;
        p->Routine0 = 0;
        p->Be_flg = 0;
    }
}

static VOID Esp_07(VOID)
{
    ULONG bits;   // sound code: Free5 in the high half, 1 in the low half
    VECTOR vec;   // sound position copied from the effect's Pos

    pESP->Type += pESP->Free1;
    // the sound bits are formed from Free5 after the position vector is copied
    bits = pESP->Free5;
    vec.vx = pESP->Pos_x;
    vec.vy = pESP->Pos_y;
    vec.vz = pESP->Pos_z;
    bits = (bits << 16) + 1;
    if ((SCHAR)pESP->Padd0 != 0)
    {
        Snd_se_stad(0x31F0001, &vec);
    }
    else
    {
        Snd_se_stad(bits, &vec);
        Game.Plight_flg = 1;
    }
    Esp_01();
}

static VOID Esp_08(VOID)
{
    SSEQUENCE* pAnm;   // animation step selected by Anm_cnt (its Time reloads Anm_time)

    Esp_01();
    pESP->Transx = (USHORT)(pESP->Transx + (Rnd_s32() % 5) * 0x200);
    pESP->Anm_cnt = (UCHAR)(pESP->Anm_cnt + (Rnd_s32() % 2));
    pAnm = ANM(pESP, pESP->Anm_cnt);
    pESP->Anm_time = pAnm->Time;
    pESP->Hot_x += (SCHAR)pESP->Free0;
    pESP->Hot_y += (SCHAR)pESP->Free1;
    pESP->Hot_z += (SCHAR)pESP->Free2;
    pESP->Cdir_x = (SHORT)(pESP->Free3 + (Rnd_s32() % 5) * 3);
    pESP->Cdir_y = (SHORT)(pESP->Free4 + (Rnd_s32() % 5) * 3);
}

static VOID Esp_09(VOID)
{
    pESP->Transx += 0x100;
    Esp_14();
}

static VOID Esp_0a(VOID)
{
    SSEQUENCE* pAnm;   // animation step selected by Anm_cnt (its Time reloads Anm_time)

    pESP->Be_flg = 0x8003;
    pESP->Anm_cnt = (UCHAR)pESP->Free3;
    pAnm = ANM(pESP, pESP->Anm_cnt);
    pESP->Anm_time = pAnm->Time;
    if (pESP->Type != 6)
    {
        pESP->Speed_z = (SHORT)((Rnd_s32() % 4) * 5);
        pESP->Speed_y = (SHORT)(pESP->Speed_y + (Rnd_s32() % 3) * -10);
    }
}

static VOID Esp_0b(VOID)
{
    Esp_01();
    pESP->Add_x = (CHAR)((LONG)(SCHAR)pESP->Add_x * pESP->Mag / 3000);
    pESP->Add_y = (CHAR)((LONG)(SCHAR)pESP->Add_y * pESP->Mag / 3000);
    pESP->Add_z = (CHAR)((LONG)(SCHAR)pESP->Add_z * pESP->Mag / 3000);
    pESP->Speed_x = (SHORT)((LONG)pESP->Speed_x * pESP->Mag / 3000);
    pESP->Speed_y = (SHORT)((LONG)pESP->Speed_y * pESP->Mag / 3000);
    pESP->Speed_z = (SHORT)((LONG)pESP->Speed_z * pESP->Mag / 3000);
}

static VOID Esp_0c(VOID)
{
    ULONG uRet;       // slot returned by Esp_call3 (0xFF = pool full)
    ESP_WORK* pNew;   // slot of the copy just spawned
    ESP_WORK* pEsp;   // local alias of pESP

    if (pESP->Free2 != 0)
    {
        if ((SCHAR)pESP->Padd0 < 10 && pESP->Anm_cnt == pESP->Free0)
        {
            pESP->Padd0++;
            if ((SCHAR)pESP->Padd0 > 5)
            {
                uRet = Esp_call3((ULONG)pESP->Id << 24 | (ULONG)pESP->Type << 16 |
                    (pESP->Mag * 800) / 1000, pESP->DirY, pESP->pMat, SV_OF(pESP, Hot));
            }
            else
            {
                uRet = Esp_call3((ULONG)pESP->Id << 24 | (ULONG)pESP->Type << 16 | pESP->Mag, pESP->DirY, pESP->pMat, SV_OF(pESP, Hot));
            }
            if (uRet < 0xFF)
            {
                pNew = &Esp[uRet];
                pNew->Id2 = pESP->Id2;
                pNew->Padd0 = pESP->Padd0;
            }
        }
        pEsp = pESP;
        if (pEsp->Anm_cnt > 0x12)
        {
            pEsp->Add_y = 0;
            pEsp->Mag = (USHORT)((pEsp->Mag * 0x3D4) / 1000);
        }
        if (pESP->Anm_cnt > 0x14)
        {
            pESP->Speed_y = 0;
        }
    }
    else
    {
        if (pESP->Anm_cnt == pESP->Free0)
        {
            uRet = Esp_call3((ULONG)pESP->Id << 24 | (ULONG)pESP->Type << 16 | pESP->Mag, pESP->DirY, pESP->pMat, SV_OF(pESP, Hot));
            if (uRet < 0xFF)
            {
                pNew = &Esp[uRet];
                pNew->Id2 = pESP->Id2;
                pNew->Padd0 = pESP->Padd0;
            }
        }
    }
}

static VOID Esp_0d(VOID)
{
    pESP->Be_flg = 0xA003;
    pESP->Routine0 = 0;
}

const ATTACK_WORK Esp_aw_0e = { -200, 0, 100, 50 };

static VOID Esp_0e(VOID)
{
    SVECTOR svec;       // spark spawn position (Hot_*), raised and shifted per spark
    VECTOR tvec;        // effect position, then absolute offsets to the target
    ATTACK_WORK Aw;     // attack volume copied from Esp_aw_0e
    ENEMY_WORK* pHit;   // enemy struck by the blast (PL_Hit_em)
    ESP_WORK* pEsp;     // spark slot just spawned
    ESP_WORK* pDone;    // local alias of pESP
    LONG dist;          // distance from the effect to the target
    ULONG extra_z;      // height difference to the target / 5, added to the spark Cdir_z
    LONG dir;           // direction from the effect to the target relative to DirY
    SHORT cdir_z;       // random Cdir_z base for the spark
    ULONG count;        // sparks left to spawn (dist / 0x1B0, at least 1)
    ULONG step_x;       // per-spark x step (height difference / count)
    ULONG bRet;         // slot returned by Esp_call3 (0xFF = pool full)

    Aw = Esp_aw_0e;
    switch (pESP->Free0)
    {
    case 0:
        pESP->Be_flg = pESP->Free3;
        Game.Plight_flg = 1;
        tvec.vx = pESP->Pos_x;
        tvec.vy = pESP->Pos_y;
        tvec.vz = pESP->Pos_z;
        Snd_se_stad(0x1100001, &tvec);
        pHit = PL_Hit_em(&G.Player);
        if (pHit == NULL)   // HOST: no enemy is struck here, so no sparks run to one
        {
            break;
        }
        Pos_em_at_ck((VECTOR*)&pHit->Atd[0], pESP->DirY, &Aw, 0x3000E);
        extra_z = 0;
        if (pHit->Atd[0].Y > tvec.vy)
        {
            extra_z = (pHit->Atd[0].Y - tvec.vy) / 5;
        }
        else if (tvec.vy > pHit->Atd[0].Y)
        {
            extra_z = (tvec.vy - pHit->Atd[0].Y) / 5;
        }
        tvec.vx = abs(pHit->Atd[0].X - pESP->Pos_x);
        tvec.vy = abs(pHit->Atd[0].Y - pESP->Pos_y);
        tvec.vz = abs(pHit->Atd[0].Z - pESP->Pos_z);
        dist = SquareRoot0(tvec.vy * tvec.vy + SquareRoot0(tvec.vx * tvec.vx + tvec.vz * tvec.vz) * SquareRoot0(tvec.vx * tvec.vx + tvec.vz * tvec.vz));
        dir = Snd_se_dir_ck_s32(pESP->Pos_x, pESP->Pos_z, pHit->Atd[0].X, pHit->Atd[0].Z) - pESP->DirY;
        count = (ULONG)dist / 0x1B0;
        svec.vx = pESP->Hot_x;
        svec.vy = pESP->Hot_y;
        svec.vz = pESP->Hot_z;
        if (count == 0)
        {
            count = 1;
        }
        DIV_U(step_x, (ULONG)(pHit->Atd[0].Y - pESP->Pos_y), count);
        do
        {
            count--;
            bRet = Esp_call3(0x6012600, (SHORT)dir, MAT_SLOT(pESP), &svec);
            if (bRet < 0xFF)
            {
                pEsp = &Esp[bRet];
                pEsp->Cdir_x = (SHORT)((Rnd_s32() % 30) * 10 - 150);
                pEsp->Cdir_y = (SHORT)((Rnd_s32() % 50) * 40 - 1000);
                cdir_z = (Rnd_s32() % 20) * 30 + 0x338;
                pEsp->Cdir_z = (Rnd() & 2) ? (SHORT)(cdir_z + (extra_z + 0x800)) : (SHORT)(cdir_z + extra_z);
            }
            else
            {
                count = 0;
            }
            svec.vy += 0x1B0;
            svec.vx -= (SHORT)step_x;
        } while (count != 0);
        Fade_set(0x100, 0, 7, 1);
        Fade_adjust(0, 0x2000, 0x808080, (RECT*)0);
        break;
    case 1:
        Fade_adjust(0, 0x1800, 0x808080, (RECT*)0);
        break;
    case 2:
        Fade_adjust(0, 0x1600, 0x808080, (RECT*)0);
        break;
    case 3:
        Fade_off(0);
        goto next;
    case 4:
        Fade_set(0x100, 0, 7, 1);
        Fade_adjust(0, 0x1400, 0x808080, (RECT*)0);
        break;
    case 5:
        Fade_adjust(0, 0x1200, 0x808080, (RECT*)0);
        break;
    case 6:
        Fade_off(0);
        pDone = pESP;
        pDone->Routine1 = 0;
        pDone->Routine0 = 0;
        pDone->Be_flg = 0;
    case 7:
    default:
        goto next;
    }
next:
    pESP->Free0++;
}

const ATTACK_WORK Esp_aw_0f = { -1400, 0, 350, 250 };

static VOID Esp_0f(VOID)
{
    VECTOR tvec;      // probe position copied from the effect's Pos
    ATTACK_WORK Aw;   // attack volume copied from Esp_aw_0f
    LONG ground; // water height first, then the ground height under the effect
    LONGPTR attack; // sum of the two Pos_em_at_ck results (enemy pointers)

    Aw = Esp_aw_0f;
    ground = Water_ck(pESP->Pos_x, pESP->Pos_z);
    if (ground != 0 && ground < pESP->Pos_y)
    {
        pESP->Pos_y += 500;
        Esp_call3(0x1A051C00, pESP->DirY, MAT_ID, SV_OF(pESP, Pos));

        ESP_RUN(pESP->Free0 + (SCHAR)pESP->Padd0);
        return;
    }
    pESP->Free2--;
    tvec.vx = pESP->Pos_x;
    tvec.vy = pESP->Pos_y;
    tvec.vz = pESP->Pos_z;
    ground = Sca_get_ground(&tvec, 2, 0x2000, 0);
    GROUND_SET(pESP, ground - 10);
    tvec.vy += 1000;
    attack = Pos_em_at_ck(&tvec, pESP->DirY, &Aw, (LONG)(SCHAR)pESP->Padd0 + 0x30009);
    tvec.vy -= 2000;
    attack += Pos_em_at_ck(&tvec, pESP->DirY, &Aw, (LONG)(SCHAR)pESP->Padd0 + 0x30009);
    if (attack != 0 || pESP->Free2 == 0)
    {
        pESP->Be_flg |= 0x80;
        G.Wep_hit_pos.vx = pESP->Pos_x;
        G.Wep_hit_pos.vy = pESP->Pos_y;
        G.Wep_hit_pos.vz = pESP->Pos_z;
        ESP_RUN(pESP->Free0 + (SCHAR)pESP->Padd0);
        return;
    }
    if (Ground_in_flg == 0)
    {
        return;
    }
    // two velocity steps around the position update: Speed -= Add, Mov -= Speed, Speed -= Add, then Mov -= Speed / 3
    pESP->Speed_x -= (SCHAR)pESP->Add_x;
    pESP->Speed_y -= (SCHAR)pESP->Add_y;
    pESP->Speed_z -= (SCHAR)pESP->Add_z;
    pESP->Mov_x -= pESP->Speed_x;
    pESP->Mov_y -= pESP->Speed_y;
    pESP->Mov_z -= pESP->Speed_z;
    pESP->Speed_x -= (SCHAR)pESP->Add_x;
    pESP->Speed_y -= (SCHAR)pESP->Add_y;
    pESP->Speed_z -= (SCHAR)pESP->Add_z;
    pESP->Mov_x -= pESP->Speed_x / 3;
    pESP->Mov_y -= pESP->Speed_y / 3;
    pESP->Mov_z -= pESP->Speed_z / 3;
    Esp_pos_matrix();
    ESP_RUN(pESP->Free1 + (SCHAR)pESP->Padd0);
}

static VOID Esp_10(VOID)
{
    VECTOR tvec;   // probe position copied from the effect's Pos
    LONG ground;   // ground height under the effect, stored as ESP_GROUND_Y

    tvec.vx = pESP->Pos_x;
    tvec.vy = pESP->Pos_y;
    tvec.vz = pESP->Pos_z;
    ground = Sca_get_ground(&tvec, 2, 0x2000, 0);
    GROUND_SET(pESP, ground);
    pESP->Routine0 = pESP->Free2;
    pESP->Routine1 = 5;
}

static VOID Esp_11(VOID)
{
    SSEQUENCE* pAnm;   // animation step selected by Anm_cnt (its Time reloads Anm_time)
    LONG r;            // random draw for the Free2 timer (10..12)

    pESP->Padd0 = (CHAR)(G.Player.Type - 9);
    pESP->Routine0 = 0x16;
    pESP->Routine1 = 0x0F;
    pESP->Be_flg = 0xB403;
    pESP->Tpage |= 0x20;
    pESP->Anm_cnt = 0x12;
    pAnm = ANM(pESP, pESP->Anm_cnt);
    pESP->Anm_time = pAnm->Time;
    if ((G.Player.Type & 0x1F) == 9)
    {
        r = Rnd_s32();
        pESP->Free2 = (UCHAR)(r % 3 + 10);
    }
    else
    {
        pESP->Free2 = 15;
    }
    Esp_0f();
}

static VOID Esp_12(VOID)
{
    pESP->Transx += 0x100;
}

static VOID Esp_13(VOID)
{
    ESP_WORK* pEsp;   // local alias of pESP
    SHORT padd1;      // Padd1 read before the decrement

    if (pESP->Padd2 != 0)
    {
        if (pESP->Free5 > 0xF && pESP->Transx > 0x1000)
        {
            Esp_28();
        }
        pESP->Free5++;
    }
    pEsp = pESP;
    switch ((SCHAR)pEsp->Padd0)
    {
    case 0:
        pEsp->Routine0 = 0;
        pEsp->Be_flg = 0;
        break;
    case 1:
        if (pEsp->Padd1 != 0)
        {
            padd1 = pEsp->Padd1;
            pEsp->Padd1 = padd1 - 1;
            pEsp->Transx = (LONG)pEsp->Transx * 0x3DE / 1000;
            pEsp->Transy = (LONG)pEsp->Transy * 0x3D4 / 1000;
        }
        else
        {
            pEsp->Padd0 = 0;
        }
        break;
    case 2:
        if (pEsp->Padd1 != 0)
        {
            padd1 = pEsp->Padd1;
            pEsp->Padd1 = padd1 - 1;
            pEsp->Transx = (LONG)pEsp->Transx * 0x3F1 / 1000;
            pEsp->Transy = (LONG)pEsp->Transy * 0x3EA / 1000;
        }
        else
        {
            pEsp->Padd0 = 1;
            pESP->Padd1 = Rnd_s32() % 11 + 0x5A;
        }
        break;
    case 3:
        if (pEsp->Padd1 != 0)
        {
            padd1 = pEsp->Padd1;
            pEsp->Padd1 = padd1 - 1;
        }
        else
        {
            pEsp->Padd0 = 2;
            pESP->Padd1 = Rnd_s32() % 8 + 0x1E;
        }
        break;
    }
}

static VOID Esp_14(VOID)
{
    VECTOR tvec;   // probe position copied from the effect's Pos

    tvec.vx = pESP->Pos_x;
    tvec.vy = pESP->Pos_y;
    tvec.vz = pESP->Pos_z;
    Sca_get_ground(&tvec, 2, 0x2000, 0);
    if (Ground_in_flg != 0)
    {
        ESP_WORK* pEsp = pESP; // pESP is loaded once for both stores below

        pEsp->Routine0 = 0;
        pEsp->Be_flg = 0;
    }
}

static VOID Esp_15(VOID)
{
    if (pESP->Free0 != 0)
    {
        if ((pESP->Free0 & 1) == 0 && (pESP->Pos_x + pESP->Pos_y + pESP->Pos_z) != 0)
        {
            Esp_call3(((ULONG)pESP->Mag + 0xB00) | 0x3090000, 0, MAT_ID, SV_OF(pESP, Pos));
        }
        pESP->Free0--;
    }
}

static VOID Esp_16(VOID)
{
    // Mag is widened to LONG before the *150/100 scale
    Esp_call3((((LONG)pESP->Mag * 150) / 100) | 0x30B0000, 0, MAT_ID, SV_OF(pESP, Pos));
}

static VOID Esp_17(VOID)
{
    Esp_call3(0x30A1800, 0, MAT_ID, SV_OF(pESP, Pos));
}

const ATTACK_WORK Esp_aw_18 = { -800, 0, 400, 200 };

static VOID Esp_18(VOID)
{
    VECTOR tvec;      // probe position copied from the effect's Pos
    ATTACK_WORK Aw;   // attack volume copied from Esp_aw_18
    ULONGPTR hit;     // Pos_em_at_ck result (nonzero = an enemy was struck)
    ESP_WORK* pEsp; // first bound check
    ESP_WORK* pEsp2; // second bound check

    Aw = Esp_aw_18;
    pEsp = pESP;
    if (pEsp->Pos_x > 32000 || pEsp->Pos_z > 32000)
    {
        pEsp->Routine0 = 0;
        pEsp->Be_flg = 0;
    }
    pEsp2 = pESP;
    if (pEsp2->Pos_x < -32000 || pEsp2->Pos_z < -32000)
    {
        pEsp2->Routine0 = 0;
        pEsp2->Be_flg = 0;
    }
    tvec.vx = pESP->Pos_x;
    tvec.vy = pESP->Pos_y;
    tvec.vz = pESP->Pos_z;
    hit = Pos_em_at_ck(&tvec, pESP->DirY, &Aw, 0x30011);
    if (hit != 0)
    {
        G.Wep_hit_pos.vx = pESP->Pos_x;
        G.Wep_hit_pos.vy = pESP->Pos_y;
        G.Wep_hit_pos.vz = pESP->Pos_z;
        ESP_RUN(pESP->Free0);
    }
    else
    {
        tvec.vy = Sca_get_ground(&tvec, 2, 0x2000, 0);
        GROUND_SET(pESP, tvec.vy - 10);
        hit = Pos_em_at_ck(&tvec, pESP->DirY, &Aw, 0x20011);
        if (hit != 0)
        {
            ESP_RUN(pESP->Free0);
        }
        else
        {
            if (Ground_in_flg == 0)
            {
                return;
            }
            // two velocity steps around the position update
            pESP->Speed_x -= (SCHAR)pESP->Add_x;
            pESP->Speed_y -= (SCHAR)pESP->Add_y;
            pESP->Speed_z -= (SCHAR)pESP->Add_z;
            pESP->Mov_x -= pESP->Speed_x;
            pESP->Mov_y -= pESP->Speed_y;
            pESP->Mov_z -= pESP->Speed_z;
            pESP->Speed_x -= (SCHAR)pESP->Add_x;
            pESP->Speed_y -= (SCHAR)pESP->Add_y;
            pESP->Speed_z -= (SCHAR)pESP->Add_z;
            pESP->Mov_x -= pESP->Speed_x / 3;
            pESP->Mov_y -= pESP->Speed_y / 3;
            pESP->Mov_z -= pESP->Speed_z / 3;
            Esp_pos_matrix();
            ESP_RUN(pESP->Free1);
        }
    }
}

static VOID Esp_19(VOID)
{
    ESP_WORK* pE;   // local alias of pESP
    LONG water;     // water surface height at the effect (0 = no water)

    water = Water_ck(pESP->Pos_x, pESP->Pos_z);
    if (water != 0)
    {
        pE = pESP;
        if (water < pE->Pos_y)
        {
            pE->Routine0 = 0;
            pE->Be_flg = 0;
        }
    }
}

static VOID Esp_1a(VOID)
{
    pESP->Transx = (USHORT)(pESP->Transx + pESP->Free3);
    pESP->Transy = (USHORT)(pESP->Transy + pESP->Free4);
}

static VOID Esp_1b(VOID)
{
    VECTOR tvec;       // probe position copied from the effect's Pos
    LONG ground;       // ground height under the effect (Sca_get_ground)
    SSEQUENCE* pAnm;   // animation step selected by Anm_cnt (its Time reloads Anm_time)
    ESP_WORK* pEsp;    // local alias of pESP
    ESP_WORK* pEsp2;   // second local alias of pESP

    pEsp = pESP;
    pEsp->Be_flg = 0xB003;
    pEsp->Tpage |= 0x20;
    pESP->Anm_cnt = (UCHAR)(Rnd_s32() % 3);
    pAnm = ANM(pESP, pESP->Anm_cnt);
    pESP->Anm_time = pAnm->Time;
    tvec.vx = pESP->Pos_x;
    tvec.vy = pESP->Pos_y;
    tvec.vz = pESP->Pos_z;
    ground = Sca_get_ground(&tvec, 2, 0x2000, 0);
    pEsp2 = pESP;
    GROUND_SET(pEsp2, ground);
    pEsp2->Routine0 = 0x3A;
    pESP->Routine1 = 0x1C;
    pESP->Padd0 = 2;
    pESP->Padd1 = (SHORT)(Rnd_s32() % 3 + 8);
}

static VOID Esp_1c(VOID)
{
    VECTOR tvec;      // probe position copied from the effect's Pos
    LONG ground;      // water height first, then the ground height
    UCHAR idx;        // routine index: Free0 when the ground height changed, else Free1
    ESP_WORK* pEsp;   // local alias of pESP

    ground = Water_ck(pESP->Pos_x, pESP->Pos_z);
    if (ground != 0 && ground < pESP->Pos_y)
    {
        pEsp = pESP;
        pEsp->Routine0 = 0;
        pEsp->Be_flg = 0;
    }
    pEsp = pESP;
    if (pEsp->Speed_x < 0)
    {
        pEsp->Add_x = 0;
        pEsp->Speed_x = 0;
    }
    tvec.vx = pESP->Pos_x;
    tvec.vy = pESP->Pos_y - 900;
    tvec.vz = pESP->Pos_z;
    ground = Sca_get_ground(&tvec, 2, 0x2000, 0);
    tvec.vy += 900;
    if (ground < tvec.vy)
    {
        ESP_RUN(pESP->Free0);
    }
    else
    {
        if (Ground_in_flg != 0)
        {
            idx = (ground != GROUND_GET(pESP)) ? pESP->Free0 : pESP->Free1;
            ESP_RUN(idx);
        }
        GROUND_SET(pESP, ground);
    }
}

static VOID Esp_1d(VOID)
{
    VECTOR tvec;   // probe position copied from the effect's Pos
    UCHAR bRet;    // slot returned by Esp_call3 (0xFF = pool full)

    if (pESP->Speed_x < 1)
    {
        ESP_WORK* pW = pESP;   // local alias of pESP

        pW->Add_x = 0;
        pW->Speed_x = 0;
    }
    else if (pESP->Speed_x > 0x3C && pESP->Free0 % 0xF == 0)
    {
        // Mag is a USHORT, widened to LONG before the <<2/5 scale
        bRet = Esp_call3((((LONG)pESP->Mag << 2) / 5) | 0x5040000, pESP->DirY, MAT_ID, SV_OF(pESP, Pos));
        if (bRet < 0xFF)
        {
            Esp[bRet].Padd2 = 1;
        }
    }
    pESP->Free0++;
    tvec.vx = pESP->Pos_x;
    tvec.vy = pESP->Pos_y - 100;
    tvec.vz = pESP->Pos_z;
    Sca_get_ground(&tvec, 2, 0x2000, 0);
    if (Ground_in_flg != 0)
    {
        ESP_RUN(pESP->Free1);
    }
}

static VOID Esp_1e(VOID)
{
    Esp_02();
    if (pESP->Type == 4)
    {
        pESP->Padd0 = 2;
        pESP->Padd1 = (SHORT)(Rnd_s32() % 8 + 2);
    }
    else
    {
        pESP->Padd0 = 3;
        pESP->Padd1 = (SHORT)((Rnd_s32() % 6) * 50 + 700);
    }
}

static VOID Esp_1f(VOID)
{
    UCHAR bRet;   // slot returned by Esp_call3 (0xFF = pool full)

    if (pESP->Padd1 >= 4)
    {
        if ((SCHAR)pESP->Padd0 != 0)
        {
            if ((SCHAR)pESP->Padd0 < 3)
            {
                bRet = Esp_call3(pESP->Mag | 0xA000000, pESP->DirY, pESP->pMat, SV_OF(pESP, Hot));
                if (bRet < 0xFF)
                {
                    Esp[bRet].Padd0 = pESP->Padd0 + 1;
                }
            }
        }
        else
        {
            bRet = Esp_call3(pESP->Mag | 0xA000000, pESP->DirY, pESP->pMat, SV_OF(pESP, Hot));
            if (bRet < 0xFF)
            {
                Esp[bRet].Padd0 = 1;
                Esp[bRet].Padd1 = 1;
            }
        }
        Esp_10();
        pESP->Routine1 = 0x35;
    }
    else
    {
        pESP->Padd1++;
    }
}

static VOID Esp_20(VOID)
{
    VECTOR tvec;        // probe position copied from the effect's Pos
    ENEMY_WORK* pAem;   // player or enemy found by Pos_pl_at_ck (0 = none)
    USHORT tx;          // Transx read as a USHORT
    USHORT ty;          // Transy read as a USHORT
    LONG iy;            // ty widened to LONG for the signed divide

    tvec.vx = pESP->Pos_x;
    tvec.vy = pESP->Pos_y;
    tvec.vz = pESP->Pos_z;
    pAem = (ENEMY_WORK*)Pos_pl_at_ck(&tvec, 800, 0x14);
    if (pAem != 0)
    {
        if (pAem->Id < 0x10)
        {
            if ((pESP->Type & 8) != 0)
            {
                G.Player.Damage_cnt |= 0x80;
                G.Player.Poison_timer = 0x1518;
                G.Player.Poison_down = 0x1E;
            }
            Pad_vib_set0(8, 0);
            Pad_vib_fade_set(0xE, 0xB4, 0x3C, 0);
        }
        else if ((pESP->Type & 8) != 0)
        {
            G.SaveData.Dummy1[1] |= 1;
        }
        ESP_RUN(pESP->Free0);
    }
    else
    {
        if ((SCHAR)pESP->Padd0 < 0x14)
        {
            tx = pESP->Transx;
            pESP->Transx = tx + (LONG)tx * 0x26 / 1000;
            pESP->Padd0++;
        }
        else
        {
            pESP->Transx = pESP->Transx;
        }
        ty = pESP->Transy;
        iy = ty;
        pESP->Transy = ty + iy / 200;
    }
}

static VOID Esp_21(VOID)
{
    SSEQUENCE* pAnm;   // animation step selected by Anm_cnt (its Time reloads Anm_time)
    ESP_WORK* pEsp;    // local alias of pESP

    if (pESP->Free1 != 0)
    {
        pESP->Free1--;
        pEsp = pESP;
        if (pEsp->Anm_cnt == 0x12)
        {
            pEsp->Anm_cnt = 0x0B;
            pEsp->Be_flg = 0x8000;
            pAnm = ANM(pESP, pESP->Anm_cnt);
            pESP->Anm_time = pAnm->Time;
        }
    }
    else
    {
        pESP->Be_flg = 0xB803;
        pESP->Free1 = (UCHAR)(Rnd_s32() % 30 + 60);
    }
}

static VOID Esp_22(VOID)
{
    LONG spd;     // new random upward speed of the bounce
    LONG padd1;   // Padd1 as a signed value, negated after the bounce

    if (pESP->Free3 != 0)
    {
        if (pESP->Speed_y < pESP->Padd2)
        {
            pESP->Speed_x = (SHORT)((SCHAR)pESP->Padd1 * (Rnd_s32() % 70 + 50));
            pESP->Speed_z = (SHORT)((SCHAR)pESP->Padd1 * (Rnd_s32() % 50));
            spd = Rnd_s32() % 20 + 40;
            pESP->Free3 = 0;
            pESP->Speed_y = (SHORT)spd;
            padd1 = (SCHAR)pESP->Padd1;
            pESP->Padd1 = (SCHAR)(-padd1);
            pESP->Padd2 = (SHORT)(((SHORT)spd * -3) / 10);
        }
    }
    else if (pESP->Speed_y < 1)
    {
        pESP->Free3 = 1;
    }
}

static VOID Esp_23(VOID)
{
    pESP->Be_flg = pESP->Routine0 = 0;
}

static VOID Esp_24(VOID)
{
    LONG spd;     // new random upward speed of the bounce
    LONG padd1;   // Padd1 as a signed value, negated after the bounce

    pESP->Speed_x = (SHORT)((SCHAR)pESP->Padd1 * (Rnd_s32() % 70 + 50));
    pESP->Speed_z = (SHORT)((SCHAR)pESP->Padd1 * (Rnd_s32() % 50));
    spd = Rnd_s32() % 20 + 40;
    pESP->Speed_y = (SHORT)spd;
    padd1 = (SCHAR)pESP->Padd1;
    pESP->Padd1 = (SCHAR)(-padd1);
    pESP->Pos_x = pESP->Old_x;
    pESP->Pos_y = pESP->Old_y;
    pESP->Pos_z = pESP->Old_z;
    pESP->Padd2 = (SHORT)(((SHORT)spd * -3) / 10);
}

static VOID Esp_25(VOID)
{
    SSEQUENCE* pAnm;   // animation step selected by Anm_cnt (its Time reloads Anm_time)

    ZERO_RTN(pESP);
    {
        ESP_WORK* pEsp = pESP;   // local alias of pESP

        pEsp->Add_y = 0;
        pEsp->Add_x = 0;
    }
    {
        ESP_WORK* pEsp = pESP;   // local alias of pESP

        pEsp->Anm_cnt = 6;
        pEsp->Speed_y = 0;
        pEsp->Speed_x = 0;
    }
    pAnm = ANM(pESP, pESP->Anm_cnt);
    pESP->Anm_time = pAnm->Time;
    pESP->Be_flg &= 0xA001;
}

static VOID Esp_26(VOID)
{
    pESP->Free1 = (pESP->Speed_x = (pESP->Add_x = 0));
}

static VOID Esp_27(VOID)
{
    pESP->Routine0 = 0x54;
    pESP->Routine1 = 0;
    Esp_call3((ULONG)pESP->Mag | 0x14000000, 0, MAT_ID, SV_OF(pESP, Pos));
}

const ATTACK_WORK Esp_aw_28 = { -600, 0, 300, 150 };

static VOID Esp_28(VOID)
{
    VECTOR tvec;      // probe position copied from the effect's Pos
    ATTACK_WORK Aw;   // attack volume copied from Esp_aw_28

    Aw = Esp_aw_28;
    tvec.vx = pESP->Pos_x;
    tvec.vy = pESP->Pos_y - 100;
    tvec.vz = pESP->Pos_z;
    if (Pos_em_at_ck(&tvec, pESP->DirY, &Aw, 0x2002000A) != 0)
    {
        Esp_32();
    }
}

static VOID Esp_29(VOID)
{
    // angles are 0..4080 in steps of 16, taken from Rnd_s32() shifted into the high halfword
    Esp_call3(((ULONG)pESP->Free0 << 16) | 0x9000800, (SHORT)(Rnd_s32() << 4), pESP->pMat, SV_OF(pESP, Hot));
    Esp_call3((((ULONG)pESP->Free0 + 1) << 16) | 0x9001000, (SHORT)(Rnd_s32() << 4), pESP->pMat, SV_OF(pESP, Hot));
    Esp_call3((((ULONG)pESP->Free0 + 2) << 16) | 0x9000C00, (SHORT)(Rnd_s32() << 4), pESP->pMat, SV_OF(pESP, Hot));
    pESP->Routine0 = 0x2A;
}

static VOID Esp_2a(VOID)
{
    Esp_call3((((ULONG)pESP->Free0 + 3) << 16) | 0x9000C00, (SHORT)(Rnd_s32() << 4), pESP->pMat, SV_OF(pESP, Hot));
    Esp_call3((((ULONG)pESP->Free0 + 4) << 16) | 0x9000A00, (SHORT)(Rnd_s32() << 4), pESP->pMat, SV_OF(pESP, Hot));
    pESP->Routine0 = 0;
}

static VOID Esp_2b(VOID)
{
    SSEQUENCE* pAnm;   // animation step selected by Anm_cnt (its Time reloads Anm_time)

    pESP->Routine0 = 0;
    pESP->Routine1 = 0;
    pESP->Pos_y = (SHORT)GROUND_GET(pESP);
    pESP->Anm_cnt = 0x1E;
    pAnm = ANM(pESP, pESP->Anm_cnt);
    pESP->Anm_time = pAnm->Time;
    pESP->Be_flg &= 0xFFFD;
}

static VOID Esp_2c(VOID)
{
    VECTOR vec;   // sound position copied from the effect's Pos
    ULONG code;   // sound code: Free3 in the high half, 1 in the low half

    pESP->Free0 = 0x23;
    pESP->Speed_x = (SHORT)((pESP->Speed_x * 0x3C) / 100);
    pESP->Speed_y = (SHORT)((pESP->Speed_y * -0x28) / 100);
    pESP->Speed_z = (SHORT)((Rnd_s32() % 4) * 3);
    code = ((ULONG)pESP->Free3 << 16) | 1;
    vec.vx = pESP->Pos_x;
    vec.vy = pESP->Pos_y;
    vec.vz = pESP->Pos_z;
    Snd_se_stad(code, &vec);
}

static VOID Esp_2d(VOID)
{
    VECTOR vec;   // sound position copied from the effect's Pos
    ULONG code;   // sound code: Free3 in the high half, 1 in the low half
    LONG spd;     // Speed_x before it is negated

    pESP->Free1 = 0x23;
    spd = pESP->Speed_x;
    pESP->Speed_x = -spd;
    pESP->Speed_z = (SHORT)((Rnd_s32() % 4) * 3);
    code = ((ULONG)pESP->Free3 << 16) | 1;
    vec.vx = pESP->Pos_x;
    vec.vy = pESP->Pos_y;
    vec.vz = pESP->Pos_z;
    Snd_se_stad(code, &vec);
}

static VOID Esp_2e(VOID)
{
    ESP_WORK* pEsp;   // local alias of pESP

    pEsp = pESP;
    pEsp->Add_y = 0;
    pEsp->Free0 = 0;
    pEsp->Speed_y = 0;
    pESP->Routine0 = 0x13;
    pESP->Routine1 = 0x1D;
    pESP->Speed_x = 0xB4;
    pESP->Add_x = (CHAR)(-10 - (Rnd_s32() % 11));
    pESP->Padd1 = (SHORT)((Rnd_s32() % 8) + 0x26);
    pESP->Free3 &= 0xFFFE;
}

typedef struct
{
    ATTACK_WORK Tbl[2]; // two-element ATTACK_WORK table as one 16-byte block, copied whole
} ATTACK_WORK_PAIR;

const ATTACK_WORK Esp_aw_2f[2] =
{
    { -2000, 0, 1000, 500 },   // 0 //
    { -1000, 0, 500, 250 }     // 1 //
};

static VOID Esp_2f(VOID)
{
    VECTOR tvec;       // effect position for the sound and attack probes
    LONG type_raw;     // (Type - 0x0C) * 0xA00, the per-type offset of the spawn codes
    ESP_WORK* pEsp;    // local alias of pESP
    ULONG type_off;    // type_raw masked to 16 bits
    ULONG call_base;   // type_off + 0x1700, base of the first and third spawn codes
    ATTACK_WORK_PAIR Aw; // the whole table is copied to the stack at entry

    memcpy(&Aw, Esp_aw_2f, sizeof Aw);
    switch (pESP->Free3)
    {
    case 0:
        type_raw = (LONG)(pESP->Type - 0x0C) * 0xA00;
        tvec.vx = pESP->Pos_x;
        tvec.vy = pESP->Pos_y;
        tvec.vz = pESP->Pos_z;
        pESP->Be_flg = 0x8400;
        pESP->Routine0 = 0;
        pESP->Routine1 = 0x2F;
        if (pESP->Type == 0x0C)
        {
            Snd_se_stad(0x1110001, &tvec);
            Pos_em_at_ck(&tvec, pESP->DirY, &Aw.Tbl[pESP->Type - 12], 0x10020009);
            tvec.vy += 900;
            Pos_em_at_ck(&tvec, pESP->DirY, &Aw.Tbl[pESP->Type - 12], 0x10020009);
        }
        else
        {
            Snd_se_stad(0x1140001, &tvec);
        }
        if (pESP->Free2 == 0xFF)
        {
            pESP->Pos_y += -0x1D6;
        }
        type_off = (ULONG)type_raw & 0xFFFF;
        call_base = type_off + 0x1700;
        Esp_call3(call_base | 0x31F0000, 0, MAT_ID, SV_OF(pESP, Pos));
        Esp_call3((type_off + 0x1F00) | 0x40C0000, 0, MAT_ID, SV_OF(pESP, Pos));
        Esp_call3(call_base | 0x41D0000, 0, MAT_ID, SV_OF(pESP, Pos));
        pESP->Free3 = 1;
        break;
    case 1:
        pESP->Free3 = 2;
        break;
    case 2:
        pESP->Free3 = 3;
        break;
    case 3:
        pESP->Free3 = 4;
        break;
    case 4:
        if (pESP->Free2 == 0xFF)
        {
            pESP->Pos_y += -600;
        }
        Esp_call3(0x4152700, 0, MAT_ID, SV_OF(pESP, Pos));
        pEsp = pESP;
        pEsp->Routine1 = 0;
        pEsp->Routine0 = 0;
        pEsp->Be_flg = 0;
        break;
    }
}

const ATTACK_WORK Esp_aw_30[2] =
{
    { -1200, 0, 600, 300 },   // 0 //
    { -600, 0, 300, 150 }     // 1 //
};

static VOID Esp_30(VOID)
{
    VECTOR tvec;   // saved t[] translation, restored at the end
    ATTACK_WORK_PAIR Aw; // the whole table is copied to the stack at entry
    ESP_WORK* pEsp;   // local alias of pESP

    memcpy(&Aw, Esp_aw_30, sizeof Aw);
    pEsp = pESP;
    switch (pEsp->Free3)
    {
    case 0:
        // the saved copy of t[] in tvec is restored at the end
        tvec.vx = pEsp->t[0];
        tvec.vy = pEsp->t[1];
        tvec.vz = pEsp->t[2];
        pEsp->t[0] = pEsp->Pos_x;
        pEsp->t[1] = pEsp->Pos_y;
        pEsp->t[2] = pEsp->Pos_z;
        pEsp->Free3 = 1;
        pEsp->Be_flg = 0x8000;
        pEsp->Routine0 = 0;
        pESP->Routine1 = 0x30;
        Snd_se_stad(0x1120001, (VECTOR*)pESP->t);
        if ((pESP->Be_flg & 0x80) == 0)
        {
            Pos_em_at_ck((VECTOR*)pESP->t, pESP->DirY, &Aw.Tbl[0], 0x2000A);
            tvec.vy += 1800;
            Pos_em_at_ck((VECTOR*)pESP->t, pESP->DirY, &Aw.Tbl[0], 0x2000A);
            tvec.vy += 1800;
            Esp_call3(0x40C2800, 0, MAT_SLOT(pESP), NULL);
            Esp_call3(0x41D2700, 0, MAT_SLOT(pESP), NULL);

            {
                UCHAR ret;   // slot of the spark just spawned (0xFF = pool full)

                ret = Esp_call3((((ULONG)(Rnd_s32() % 8)) * 0x300 + 0x1C00) | 0x5050000, (SHORT)(pESP->DirY + Rnd_s32() % 40), MAT_SLOT(pESP), NULL);
                if (ret < 0xFF)
                {
                    Esp[ret].Speed_x += (SHORT)(Rnd_s32() % 25);
                    Esp[ret].Add_y += (CHAR)(Rnd_s32() % 8);
                    Esp[ret].Padd2 = 1;
                }
            }
            {
                UCHAR ret;   // slot of the spark just spawned (0xFF = pool full)

                ret = Esp_call3((((ULONG)(Rnd_s32() % 8)) * 0x300 + 0x1C00) | 0x5050000, (SHORT)(pESP->DirY + Rnd_s32() % 80 + 400), MAT_SLOT(pESP), NULL);
                if (ret < 0xFF)
                {
                    Esp[ret].Speed_x += (SHORT)(Rnd_s32() % 25);
                    Esp[ret].Add_y += (CHAR)(Rnd_s32() % 8);
                    Esp[ret].Padd2 = 1;
                }
            }
            {
                UCHAR ret;   // slot of the spark just spawned (0xFF = pool full)

                ret = Esp_call3((((ULONG)(Rnd_s32() % 8)) * 0x300 + 0x1C00) | 0x5050000, (SHORT)(pESP->DirY + Rnd_s32() % 80 - 400), MAT_SLOT(pESP), NULL);
                if (ret < 0xFF)
                {
                    Esp[ret].Speed_x += (SHORT)(Rnd_s32() % 25);
                    Esp[ret].Add_y += (CHAR)(Rnd_s32() % 8);
                    Esp[ret].Padd2 = 1;
                }
            }
        }
        else
        {
            Pos_em_at_ck((VECTOR*)pESP->t, pESP->DirY, &Aw.Tbl[1], 0x2000A);
            tvec.vy -= 1800;
            Pos_em_at_ck((VECTOR*)pESP->t, pESP->DirY, &Aw.Tbl[1], 0x2000A);
            tvec.vy += 1800;
            Esp_call3(0x40C2800, 0, MAT_SLOT(pESP), NULL);
            Esp_call3(0x41D2700, 0, MAT_SLOT(pESP), NULL);
        }
        pESP->t[0] = tvec.vx;
        pESP->t[1] = tvec.vy;
        pESP->t[2] = tvec.vz;
        break;
    case 1:
        pEsp->Routine1 = 0;
        pEsp->Routine0 = 0;
        pEsp->Be_flg = 0;
        break;
    }
}

static VOID Esp_31(VOID)
{
    VECTOR tvec;   // effect position for the sound and attack probes
    ATTACK_WORK_PAIR Aw; // the whole table is copied to the stack at entry, as in Esp_30

    memcpy(&Aw, Esp_aw_30, sizeof Aw);
    tvec.vx = pESP->Pos_x;
    tvec.vy = pESP->Pos_y;
    tvec.vz = pESP->Pos_z;
    switch (pESP->Free3)
    {
    case 0:
        pESP->Free3 = 1;
        pESP->Be_flg = 0x8403;
        pESP->Routine0 = 0;
        pESP->Routine1 = 0x31;
        Snd_se_stad(0x1130001, &tvec);
        if (!(pESP->Be_flg & 0x80))
        {
            Pos_em_at_ck(&tvec, pESP->DirY, &Aw.Tbl[0], 0x1002000B);
            tvec.vy += 1800;
            Pos_em_at_ck(&tvec, pESP->DirY, &Aw.Tbl[0], 0x1002000B);
        }
        else
        {
            Pos_em_at_ck(&tvec, pESP->DirY, &Aw.Tbl[1], 0x1002000B);
            tvec.vy += 1800;
            Pos_em_at_ck(&tvec, pESP->DirY, &Aw.Tbl[1], 0x1002000B);
        }
        if (pESP->Free2 == 0xFF)
        {
            pESP->Pos_y -= 470;
            pESP->Speed_x = 0;
            pESP->Speed_y = 240;
            pESP->Add_x = 0;
            pESP->Add_y = 0;
        }
        else
        {
            pESP->Speed_x = 0;
            pESP->Speed_y = 240;
            pESP->Add_x = -23;
            pESP->Add_y = 0;
        }
        Esp_call3(0x30F2000, pESP->DirY, MAT_ID, SV_OF(pESP, Pos));
        Esp_call3(0x40C2000, pESP->DirY, MAT_ID, SV_OF(pESP, Pos));
        Esp_call3(0x41D1800, pESP->DirY, MAT_ID, SV_OF(pESP, Pos));
        break;
    case 1:
        pESP->Free3 = 2;
        if (pESP->Free2 == 0xFF)
        {
            pESP->Pos_y -= 600;
        }
        Esp_call3(0x31F2000, pESP->DirY, MAT_ID, SV_OF(pESP, Pos));
        if (pESP->Free2 == 0xFF)
        {
            pESP->Pos_y -= 470;
        }
        break;
    case 2:
        pESP->Free3 = 3;
        if (pESP->Free2 == 0xFF)
        {
            pESP->Pos_y -= 600;
        }
        Esp_call3(0x3142000, pESP->DirY, MAT_ID, SV_OF(pESP, Pos));
        break;
    case 3:
        pESP->Free3 = 4;
        if (pESP->Free2 == 0xFF)
        {
            pESP->Pos_y -= 600;
        }
        Esp_call3(0x40D2800, pESP->DirY, MAT_ID, SV_OF(pESP, Pos));
        break;
    case 4:
        if (pESP->Free2 == 0xFF)
        {
            pESP->Pos_y -= 600;
        }
        Esp_call3(0x30F2000, pESP->DirY, MAT_ID, SV_OF(pESP, Pos));
        pESP->Be_flg = (pESP->Routine0 = (pESP->Routine1 = 0));
        break;
    }
}

static VOID Esp_32(VOID)
{
    ESP_WORK* pEsp;   // local alias of pESP

    pESP->Free0 = 0x40;
    pEsp = pESP;
    pEsp->Add_x = 0;
    pEsp->Free1 = 0;
    pEsp->Speed_x = 0;
    pESP->Free3 &= 0xFFFD;
}

static VOID Esp_33(VOID)
{
    VECTOR tvec;   // probe position copied from the effect's Pos

    tvec.vx = pESP->Pos_x;
    tvec.vy = pESP->Pos_y;
    tvec.vz = pESP->Pos_z;
    Snd_se_stad(0x3060001, &tvec);
    Esp_call3(0x30F1400, 0, MAT_ID, SV_OF(pESP, Pos));
    {
        ESP_WORK* pEsp = pESP;   // local alias of pESP

        pEsp->Add_y = 0;
        pEsp->Add_x = 0;
    }
    {
        ESP_WORK* pEsp = pESP;   // local alias of pESP

        pEsp->Speed_y = 0;
        pEsp->Speed_x = 0;
        ZERO_RTN(pEsp); // Routine0, Routine1, Free0 and Free1 are one word
    }
}

static VOID Esp_34(VOID)
{
    VECTOR tvec;   // probe position copied from the effect's Pos

    tvec.vx = pESP->Pos_x;
    tvec.vy = pESP->Pos_y;
    tvec.vz = pESP->Pos_z;
    Snd_se_stad(0x3040001, &tvec);
    pESP->Anm_cnt = 0x0D;
    pESP->Anm_time = 2;
    Esp_call3(0x30F2800, 0, MAT_ID, SV_OF(pESP, Pos));
    {
        ESP_WORK* pEsp = pESP;   // local alias of pESP

        pEsp->Add_y = 0;
        pEsp->Add_x = 0;
    }
    {
        ESP_WORK* pEsp = pESP;   // local alias of pESP

        pEsp->Speed_y = 0;
        pEsp->Speed_x = 0;
        pEsp->Be_flg = 0xB001;
        ZERO_RTN(pEsp); // Routine0, Routine1, Free0 and Free1 are one word
    }
}

static VOID Esp_35(VOID)
{
    VECTOR tvec;      // probe position copied from the effect's Pos
    LONG ground;      // water height first, then the ground height
    ENEMY_WORK* pl;   // player or enemy found by Pos_pl_at_ck (0 = none)
    ULONG code;       // sound code (0x3060000 or 0x3160000), or-ed with 1
    UCHAR idx;        // routine index: Free0 when the ground height changed, else Free1

    tvec.vx = pESP->Pos_x;
    tvec.vy = pESP->Pos_y;
    tvec.vz = pESP->Pos_z;
    ground = Water_ck(pESP->Pos_x, pESP->Pos_z);
    if (ground != 0 && ground < pESP->Pos_y)
    {
        ESP_RUN(pESP->Free0);
    }
    else
    {
        ground = Sca_get_ground(&tvec, 2, 0x2000, 0);
        pl = (ENEMY_WORK*)Pos_pl_at_ck(&tvec, 500, 5);
        if (pl != 0)
        {
            code = 0x3060000;
            if (pl->Be_flg & 0x2000)
            {
                code = 0x3160000;
            }
            Snd_se_stad(code | 1, &tvec);
            if (pl->Id <= 0xF)
            {
                Pad_vib_set0(8, 0);
                Pad_vib_fade_set(0xE, 0xB4, 0x3C, 0);
            }
        }
        else if (tvec.vy > ground)
        {
            ESP_RUN(pESP->Free0);
        }
        else
        {
            if (Ground_in_flg != 0)
            {
                idx = (ground != GROUND_GET(pESP)) ? pESP->Free0 : pESP->Free1;
                ESP_RUN(idx);
            }
            GROUND_SET(pESP, ground);
        }
    }
}

static VOID Esp_36(VOID)
{
    Esp_10();
    pESP->Routine1 = 0x38;
    pESP->Cdir_y = (SHORT)pESP->Free3;
}

static VOID Esp_37(VOID)
{
    if ((SCHAR)pESP->Padd0 < 0x14)
    {
        USHORT tx;   // Transx read as a USHORT
        USHORT ty;   // Transy read as a USHORT
        LONG qx;     // tx widened to LONG for the signed divide

        tx = pESP->Transx;
        qx = tx;
        pESP->Transx = (USHORT)(tx - qx / 0x14);
        ty = pESP->Transy;
        pESP->Transy = (USHORT)(ty + ty * 0x5A / 1000);
        pESP->Padd0++;
    }
    else
    {
        USHORT tx;   // Transx read as a USHORT
        USHORT ty;   // Transy read as a USHORT
        LONG qx;     // tx widened to LONG for the signed divide
        LONG qy;     // ty widened to LONG for the signed divide

        tx = pESP->Transx;
        qx = tx;
        pESP->Transx = (USHORT)(tx - qx / 200);
        ty = pESP->Transy;
        qy = ty;
        pESP->Transy = (USHORT)(ty + qy / 100);
    }
}

static VOID Esp_38(VOID)
{
    VECTOR tvec;      // probe position copied from the effect's Pos
    LONG ground;      // water height first, then the ground height
    ENEMY_WORK* pl;   // player or enemy found by Pos_pl_at_ck (0 = none)
    UCHAR idx;        // routine index: Free0 when the ground height changed, else Free1

    tvec.vx = pESP->Pos_x;
    tvec.vy = pESP->Pos_y;
    tvec.vz = pESP->Pos_z;
    pl = (ENEMY_WORK*)Pos_pl_at_ck(&tvec, 600, 0x14);
    if (pl != 0)
    {
        if (pl->Id < 0x10)
        {
            if ((pESP->Type & 8) != 0)
            {
                G.Player.Damage_cnt |= 0x80;
                G.Player.Poison_timer = 0x1518;
                G.Player.Poison_down = 0x1E;
            }
            Pad_vib_set0(8, 0);
            Pad_vib_fade_set(0xE, 0xB4, 0x3C, 0);
        }
        else if ((pESP->Type & 8) != 0)
        {
            G.SaveData.Dummy1[1] |= 1;
        }
        ESP_RUN(pESP->Free0);
    }
    else
    {
        // ground holds the water height first, then the ground probe result
        ground = Water_ck(pESP->Pos_x, pESP->Pos_z);
        if (ground != 0 && ground < pESP->Pos_y)
        {
            Esp_call3(0x30F2800, 0, MAT_ID, SV_OF(pESP, Pos));
            ESP_RUN(pESP->Free0);
        }
        else
        {
            tvec.vx = pESP->Pos_x;
            tvec.vy = pESP->Pos_y + 700;
            tvec.vz = pESP->Pos_z;
            ground = Sca_get_ground(&tvec, 2, 0x2000, 0);
            if (tvec.vy > ground)
            {
                Esp_call3(0x30F2800, 0, MAT_ID, SV_OF(pESP, Pos));
                ESP_RUN(pESP->Free0);
            }
            else
            {
                if (Ground_in_flg != 0)
                {
                    idx = (ground != GROUND_GET(pESP)) ? pESP->Free0 : pESP->Free1;
                    ESP_RUN(idx);
                }
                GROUND_SET(pESP, ground);
            }
        }
    }
}

static VOID Esp_39(VOID)
{
    VECTOR tvec;            // probe position copied from the effect's Pos
    USHORT mag;             // Mag before the 30% growth
    register LONG ground;   // ground height under the effect (Sca_get_ground)
    register LONG water;    // water surface height at the effect (0 = no water)
    LONG trans_x; // Transx widened to int for the signed "/ 10" below

    water = Water_ck(pESP->Pos_x, pESP->Pos_z);
    if (water != 0 && water < pESP->Pos_y)
    {
        pESP->Add_y = 0;
        pESP->Speed_y = 0;
        pESP->Pos_y = (SHORT)water;
    }
    tvec.vx = pESP->Pos_x;
    tvec.vy = pESP->Pos_y;
    tvec.vz = pESP->Pos_z;
    ground = Sca_get_ground(&tvec, 2, 0x2000, 0);
    if (ground < tvec.vy)
    {
        pESP->Add_y = 0;
        pESP->Speed_y = 0;
    }
    if (pESP->Transy > 0x1000)
    {
        pESP->Routine0 = 0;
        pESP->Routine1 = 0x39;
        trans_x = pESP->Transx & 0xFFFF;
        pESP->Transx = (USHORT)(pESP->Transx + trans_x / 10);
        pESP->Transy = (USHORT)(pESP->Transy - (pESP->Transy * 300) / 1000);
    }
    else
    {
        mag = pESP->Mag;
        pESP->Transx = 0x1100;
        pESP->Transy = 0xA00;
        pESP->Mag = (USHORT)(mag + (mag * 0x1E) / 100);
        Esp_34();
    }
}

static VOID Esp_3a(VOID)
{
    LONG r;           // random draw for the Padd1 timer
    ESP_WORK* pEsp;   // local alias of pESP

    pEsp = pESP;
    switch ((SCHAR)pESP->Padd0)
    {
    case 0:
        pEsp->Routine0 = 0;
        pEsp->Be_flg = 0;
        break;
    case 1:
        if (pESP->Padd1 != 0)
        {
            pESP->Padd1--;
            pESP->Transx = (USHORT)(((LONG)pESP->Transx * 0x370) / 1000);
            pESP->Transy = (USHORT)(((LONG)pESP->Transy * 800) / 1000);
        }
        else
        {
            pESP->Padd0 = 0;
        }
        break;
    case 2:
        if (pESP->Padd1 != 0)
        {
            pESP->Padd1--;
            pESP->Transx = (USHORT)(((LONG)pESP->Transx * 0x3F2) / 1000);
            pESP->Transy = (USHORT)(((LONG)pESP->Transy * 0x3EF) / 1000);
        }
        else
        {
            pESP->Padd0 = 1;
            r = Rnd_s32();
            pESP->Padd1 = (SHORT)((r % 2) + 2);
        }
        break;
    }
}

static VOID Esp_3b(VOID)
{
    LONG r;   // random draw for the Padd1 timer

    Esp_02();
    pESP->Padd0 = 2;
    r = Rnd_s32();
    pESP->Padd1 = (SHORT)((r % 4) + 10);
}

static VOID Esp_3c(VOID)
{
    pESP->Mag = (USHORT)(pESP->Mag + 0x87);
}

static VOID Esp_3d(VOID)
{
    VECTOR tvec;   // probe position copied from the effect's Pos
    ATTACK_WORK Aw; // copied from Esp_aw_18 but not read in this routine
    ENEMY_WORK* pl;   // player or enemy found by Pos_pl_at_ck (0 = none)

    Aw = Esp_aw_18;
    (void)Aw;
    if (pESP->Anm_cnt > 5)
    {
        tvec.vx = pESP->Pos_x;
        tvec.vy = pESP->Pos_y;
        tvec.vz = pESP->Pos_z;
        pl = (ENEMY_WORK*)Pos_pl_at_ck(&tvec, 500, 5);
        if (pl != 0)
        {
            Snd_se_stad(0x31D0001, &tvec);
            Esp_call3(0x30F2000, pESP->DirY, MAT_ID, SV_OF(pESP, Pos));
            if (pl->Id < 0x10)
            {
                Pad_vib_set0(8, 0);
                Pad_vib_fade_set(0xE, 0xB4, 0x3C, 0);
            }
        }
    }
}

static VOID Esp_3e(VOID)
{
    SVECTOR svec[3]; // only [0] is used
    LONG count;       // sparks left to spawn (starts at 0x13)
    UCHAR ret;        // slot returned by Esp_call3 (0xFF = pool full)
    ESP_WORK* pNew;   // spark slot just spawned
    ESP_WORK* self;   // local alias of pESP

    Game.Plight_flg = 1;
    svec[0].vx = pESP->Hot_x;
    svec[0].vy = pESP->Hot_y;
    svec[0].vz = pESP->Hot_z;
    count = 0x13;
    do
    {
        count--;
        ret = Esp_call3(0x6042000, pESP->DirY, MAT_SLOT(pESP), &svec[0]);
        if (ret < 0xFF)
        {
            pNew = &Esp[ret];
            pNew->Cdir_y = (SHORT)((Rnd_s32() % 50) * 40 - 1000);
            pNew->Cdir_z = (SHORT)((Rnd_s32() & 2) != 0 ? 0x400 : 0xC00);
        }
        else
        {
            count = 0;
        }
        svec[0].vy += 0x1B0;
    } while (count != 0);
    self = pESP;
    self->Routine1 = 0;
    self->Routine0 = 0;
    self->Be_flg = 0;
}

static VOID Esp_3f(VOID)
{
    VECTOR tvec;   // probe position copied from the effect's Pos

    tvec.vx = pESP->Pos_x;
    tvec.vy = pESP->Pos_y;
    tvec.vz = pESP->Pos_z;
    Sca_get_ground(&tvec, 2, 0x80, 1);
    if (Ground_in_flg != 0)
    {
        pESP->Be_flg &= 0xDFFF;
    }
}

static VOID Esp_40(VOID)
{
    ESP_WORK* p = pESP;   // local alias of pESP

    p->Add_y = 0;
    p->Free0 = 0;
    p->Speed_y = 0;
    p->Pos_y = (SHORT)GROUND_GET(p);
    pESP->Routine1 = 0;
    pESP->Free3 &= 0xFFFE;
}

static VOID Esp_41(VOID)
{
    SHORT v;           // new random size (Mag minus 0..90)
    SSEQUENCE* pAnm;   // animation step selected by Anm_cnt (its Time reloads Anm_time)

    if (pESP->Free1 != 0)
    {
        pESP->Free1--;
        if (pESP->Free1 == 0)
        {
            pESP->Be_flg |= 0x2003;
            v = (SHORT)(pESP->Mag - (Rnd_s32() % 10) * 10);
            pESP->Transy = (USHORT)v;
            pESP->Transx = (USHORT)v;
        }
    }
    else if (pESP->Anm_cnt == pESP->Free0)
    {
        pESP->Anm_cnt = pESP->Free2;
        pAnm = ANM(pESP, pESP->Anm_cnt);
        pESP->Anm_time = pAnm->Time;
        pESP->Be_flg &= 0xDFFC;
        pESP->Free1 = (UCHAR)(Rnd_s32() % 50 + 50);
    }
}

static VOID Esp_42(VOID)
{
    USHORT tx;   // Transx read as a USHORT
    USHORT ty;   // Transy read as a USHORT
    LONG iy;     // ty widened to LONG for the signed divide

    if ((LONG)G.Player.Pos_y + G.Player.Atd[0].Ofs_y - 1000 < (LONG)pESP->Pos_y)
    {
        ESP_RUN(pESP->Free0);
    }
    else
    {
        if ((SCHAR)pESP->Padd0 < 0x14)
        {
            tx = pESP->Transx;
            pESP->Transx = tx + (LONG)tx * 0x26 / 1000;
            pESP->Padd0++;
        }
        else
        {
            pESP->Transx = pESP->Transx;
        }
        ty = pESP->Transy;
        iy = ty;
        pESP->Transy = ty + iy / 200;
    }
}

static VOID Esp_43(VOID)
{
    LONG water;       // water surface height at the effect (0 = no water)
    LONG ret;         // slot of the splash just spawned (0xFF = pool full)
    ESP_WORK* pEsp;   // local alias of pESP

    water = Water_ck(pESP->Pos_x, pESP->Pos_z);
    pEsp = pESP;
    if (pEsp->Pos_y < water)
    {
        pEsp->Routine1 = 0;
        pEsp->Routine0 = 0;
        pEsp->Be_flg = 0;
        ret = Esp_call3(((LONG)pESP->Mag * 0x8C / 100) | 0xF010000, pESP->DirY, MAT_ID, SV_OF(pESP, Pos));
        if (ret < 0xFF)
        {
            Esp[ret].Free0 = 3;
        }
    }
}

static VOID Esp_44(VOID)
{
    VECTOR tvec;   // probe position copied from the effect's Pos
    register LONG ground; // Oba_ck_em_at hit, Water_ck level and Sca_get_ground result
    SSEQUENCE* pAnm;   // animation step selected by Anm_cnt (its Time reloads Anm_time)
    LONG py;           // Pos_y copy that picks the height-layer bit for Oba_ck_em_at
    LONG rnd_a;        // random draw for the first spark's size
    LONG rnd_b;        // random draw for the first spark's direction
    LONG rnd_c;        // random draw for the second spark's size
    LONG rnd_d;        // random draw for the second spark's direction
    LONG dir_a;        // direction offset of the first spark
    LONG dir_b;        // direction offset of the second spark
    ULONG code_a;      // spawn code of the first spark
    ULONG code_b;      // spawn code of the second spark

    if (pESP->Anm_cnt == 10)
    {
        pESP->Anm_cnt = 6;
        pAnm = ANM(pESP, pESP->Anm_cnt);
        pESP->Anm_time = pAnm->Time;
    }
    py = pESP->Pos_y;
    ground = Oba_ck_em_at(SV_OF(pESP, Pos), 0x96, 1 << (py / -0x708));
    if (ground != 0)
    {
        if (ground == 2)
        {
            Pad_vib_fade_set(4, 0x78, 0x14, 0);
        }
        pESP->Anm_cnt = 0xB;
        pAnm = ANM(pESP, pESP->Anm_cnt);
        pESP->Anm_time = pAnm->Time;
        {
            ESP_WORK* pEsp = pESP;   // local alias of pESP
            ESP_WORK* pEsp2;         // second local alias of pESP

            pEsp->Routine1 = 0;
            pEsp->Routine0 = 0;
            pEsp->Transy = 0x1000;
            pEsp2 = pESP;
            pEsp2->Speed_y = 0;
            pEsp2->Add_y = 0;
        }

        // two sparks at random offsets around DirY
        rnd_a = Rnd_s32();
        code_a = (pESP->Mag + (rnd_a % 8) * 0x80) | 0x1A000000;
        rnd_b = Rnd_s32();
        dir_a = (rnd_b % 10) * 12 - 624;
        Esp_call3(code_a, (SHORT)(pESP->DirY - dir_a), MAT_ID, SV_OF(pESP, Pos));

        rnd_c = Rnd_s32();
        code_b = (pESP->Mag + (rnd_c % 8) * 0x80) | 0x1A000000;
        rnd_d = Rnd_s32();
        dir_b = (rnd_d % 10) * 12 + 0xD90;
        Esp_call3(code_b, (SHORT)(pESP->DirY + dir_b), MAT_ID, SV_OF(pESP, Pos));
    }
    else
    {
        pESP->Transy = (USHORT)(pESP->Transy + 0x78);
        ground = Water_ck(pESP->Pos_x, pESP->Pos_z);
        if (ground != 0 && ground < pESP->Pos_y)
        {
            pESP->Anm_cnt = 0xB;
            pAnm = ANM(pESP, pESP->Anm_cnt);
            pESP->Anm_time = pAnm->Time;
            {
                ESP_WORK* pEsp = pESP;   // local alias of pESP
                ESP_WORK* pEsp2;         // second local alias of pESP

                pEsp->Routine1 = 0;
                pEsp->Routine0 = 0;
                pEsp->Transy = 0x1000;
                pEsp2 = pESP;
                pEsp2->Speed_y = 0;
                pEsp2->Add_y = 0;
            }
        }
        tvec.vx = pESP->Pos_x;
        tvec.vy = pESP->Pos_y;
        tvec.vz = pESP->Pos_z;
        ground = Sca_get_ground(&tvec, 2, 0x2000, 1);
        if (ground < pESP->Pos_y)
        {
            pESP->Anm_cnt = 8;
            pAnm = ANM(pESP, pESP->Anm_cnt);
            pESP->Anm_time = pAnm->Time;
            {
                ESP_WORK* pEsp = pESP;   // local alias of pESP
                ESP_WORK* pEsp2;         // second local alias of pESP

                pEsp->Routine1 = 0;
                pEsp->Routine0 = 0;
                pEsp2 = pESP;
                pEsp2->Add_y = 0;
                pEsp2->Speed_y = 0;
            }
            pESP->Pos_y = (SHORT)ground;
        }
    }
}

static VOID Esp_45(VOID)
{
    UCHAR type;       // Type with the low 3 bits cleared (spark variant base)
    ULONG code1;      // spawn code of the first spark
    ULONG code2;      // spawn code of the second spark
    ULONG code3;      // spawn code of the third spark
    SHORT dir;        // random direction of the spark being spawned
    ESP_WORK* self;   // local alias of pESP

    type = pESP->Type & 0xF8;
    if (pESP->Free0 != 0)
    {
        if (pESP->Free0 != 1)
        {
            return;
        }
    }
    else
    {
        pESP->Be_flg = 0x8002;
        pESP->Free0 = 1;
        pESP->Free1 = 0x5A;
    }
    if (pESP->Free1 != 0)
    {
        // three sparks, each drawing its type random first, then its direction random
        code1 = 0x26000000 | ((Rnd_s32() % 3 + type) << 16) | pESP->Mag;
        dir = (SHORT)(pESP->DirY + (Rnd_s32() % 30) * 400);
        Esp_call3(code1, dir, pESP->pMat, SV_OF(pESP, Hot));
        code2 = 0x26000000 | ((Rnd_s32() % 3 + type) << 16) | pESP->Mag;
        dir = (SHORT)(pESP->DirY + (Rnd_s32() % 30) * 400);
        Esp_call3(code2, dir, pESP->pMat, SV_OF(pESP, Hot));
        code3 = 0x26000000 | ((Rnd_s32() % 3 + type) << 16) | pESP->Mag;
        dir = (SHORT)(pESP->DirY + (Rnd_s32() % 30) * 400);
        Esp_call3(code3, dir, pESP->pMat, SV_OF(pESP, Hot));
        if (pESP->Free1 < 0x41)
        {
            pESP->Mag = (USHORT)((pESP->Mag * 0x3BB) / 1000);
        }
        pESP->Free1--;
    }
    else
    {
        self = pESP;
        self->Routine1 = 0;
        self->Routine0 = 0;
        self->Be_flg = 0;
    }
}

const ATTACK_WORK Esp_aw_46 = { -1400, 0, 400, 200 };

static VOID Esp_46(VOID)
{
    VECTOR tvec;       // probe position copied from the effect's Pos
    ATTACK_WORK Aw;    // attack volume copied from Esp_aw_46
    LONG water;        // water surface height at the effect (0 = no water)
    LONG ground;       // ground height under the effect (Sca_get_ground)
    ULONGPTR hit;      // Pos_em_at_ck result (nonzero = an enemy was struck)
    LONG kind = 0;     // landing outcome: 0 none, 1 ground, 2 enemy hit, 3 water (HOST: 0 where the game reads it unset)
    SSEQUENCE* pAnm;   // animation step selected by Anm_cnt (its Time reloads Anm_time)
    ESP_WORK* pEsp;    // local alias of pESP
    PeReEspMat id_mtx;    // identity matrix for the spawned effects

    Aw = Esp_aw_46;
    pESP->Free0--;
    if (pESP->Free0 == 0)
    {
        pESP->Add_y = (CHAR)-10;
    }
    if (pESP->Free1 != 0)
    {
        if (pESP->Free0 == 3)
        {
            // kind is left unset on this path; the later read sees an uninitialized value
            id_mtx = MAT_ID;
            Esp_call3(0x40C2000, 0, id_mtx, SV_OF(pESP, Pos));
            if (kind == 2)
            {
                Esp_call3((ULONG)((Rnd_s32() % 5) * 100 + 0x2100) | 0x5060000, 0, id_mtx, SV_OF(pESP, Pos));
            }
        }
    }
    else
    {
        tvec.vx = pESP->Pos_x;
        tvec.vy = pESP->Pos_y;
        tvec.vz = pESP->Pos_z;
        kind = 0;
        water = Water_ck(pESP->Pos_x, pESP->Pos_x);
        if (water != 0 && water < pESP->Pos_y)
        {
            pESP->Mag = (USHORT)(pESP->Mag * 0x41 / 100);
            Esp_call3(0x30F2000, 0, MAT_ID, SV_OF(pESP, Pos));
            kind = 3;
        }
        hit = Pos_em_at_ck(&tvec, pESP->DirY, &Aw, 0x20010);
        if (hit != 0)
        {
            G.Wep_hit_pos.vx = pESP->Pos_x;
            G.Wep_hit_pos.vy = pESP->Pos_y;
            G.Wep_hit_pos.vz = pESP->Pos_z;
            kind = 2;
        }
        ground = Sca_get_ground(&tvec, 2, 0x2000, 0);
        if (ground < tvec.vy)
        {
            kind = 1;
        }
        if (Ground_in_flg != 0)
        {
            kind = 1;
            pESP->Mag = (USHORT)(pESP->Mag * 0x46 / 100);
        }
        if (kind != 0)
        {
            pEsp = pESP;
            pEsp->Add_x = 0;
            pEsp->Speed_x = 0;
            pESP->Add_y = 0;
            pESP->Anm_cnt = 0x0C;
            pAnm = ANM(pESP, pESP->Anm_cnt);
            pESP->Anm_time = pAnm->Time;
            pESP->Speed_y = 0x14;
            pESP->Free0 = 6;
            pESP->Free1 = 1;
        }
    }
}

static VOID Esp_47(VOID)
{
    ESP_WORK* pSelf;   // the emitting effect; restored to pESP at the end
    LONG below;        // nonzero when the spawned effect is under the water or ground surface
    ESP_WORK* pCur;    // spawned effect used for the surface comparison
    ESP_WORK* pNew;    // spawned effect that is zeroed on landing
    VECTOR tvec;       // probe position copied from the effect's Pos
    LONG water;        // water surface height at the effect (0 = no water)
    LONG ground;       // ground height under the effect (Sca_get_ground)
    UCHAR ret;         // slot of the spawned effect (0xFF = pool full)
    ULONG flg;         // fast-forward step counter (spawns every 4th step; 0 ends the loop)
    ULONG cnt0;        // number of Esp_pos steps used to age the spawned effect
    UCHAR stop_anm;    // animation frame the landed effect stops on

    Esp_01();
    flg = 1;
    stop_anm = 10;
    pSelf = pESP;
    do
    {
        flg++;
        if ((flg & 3) == 0)
        {
            ret = Esp_call3(((ULONG)pSelf->Mag) | 0x1C020000, pSelf->DirY, MAT_ID, SV_OF(pSelf, Hot));
            if (ret < 0xFF)
            {
                pESP = &Esp[ret];
                cnt0 = flg;
                do
                {
                    Esp_pos(1);
                    pESP->Free3 = 0;
                } while (--cnt0 != 0);
                pESP->Be_flg = 0xB003;
                pESP->Free3 = 6;
                pESP->Routine0 = 0;
                pESP->Routine1 = 0x44;
                tvec.vx = pESP->Pos_x;
                tvec.vy = pESP->Pos_y;
                tvec.vz = pESP->Pos_z;
                water = Water_ck(pESP->Pos_x, pESP->Pos_z);
                ground = Sca_get_ground(&tvec, 2, 0x2000, 1);
                if (water != 0)
                {
                    pCur = pESP;
                    below = water < pCur->Pos_y;
                }
                else
                {
                    pCur = pESP;
                    below = ground < pCur->Pos_y;
                }
                if (below)
                {
                    pCur->Anm_cnt = stop_anm;
                    flg = 0;
                    pNew = pESP;
                    pNew->Routine1 = 0;
                    pNew->Routine0 = 0;
                    pNew->Transy = 0x1000;
                    pESP->Speed_y = 0;
                    pESP->Add_y = 0;
                }
            }
            else
            {
                flg = 0;
            }
        }
    } while (flg != 0);
    pESP = pSelf;
    pSelf->Routine0 = 0x55;
    pSelf->Be_flg = 0x8000;
    pESP->Routine1 = 0;
}

static VOID Esp_48(VOID)
{
    SSEQUENCE* pAnm;   // animation step selected by Anm_cnt (its Time reloads Anm_time)

    Esp_01();
    pESP->Transx = (USHORT)(pESP->Transx + (Rnd_s32() % 5) * 0x200);
    pESP->Anm_cnt = (UCHAR)(pESP->Anm_cnt + Rnd_s32() % 2);
    pAnm = ANM(pESP, pESP->Anm_cnt);
    pESP->Anm_time = pAnm->Time;
    pESP->Cdir_x = (SHORT)(pESP->Free3 + (Rnd_s32() % 5) * 3);
    pESP->Cdir_y = (SHORT)(pESP->Free4 + (Rnd_s32() % 5) * 3);
    pESP->Free0 = 4;
}

static VOID Esp_49(VOID)
{
    if (pESP->Anm_cnt == pESP->Free0)
    {
        pESP->Add_y = -1;
        pESP->Add_x = -3;
        pESP->Speed_x = (SHORT)(pESP->Speed_x / 2);
        pESP->Routine0 = 0;
    }
}

static VOID Esp_4a(VOID)
{
    UCHAR type;       // Type of the effect; its high bits become the spawn type
    LONG n;           // sparks left to spawn
    LONG dir;         // random direction of the spark being spawned
    ULONG code;       // spawn code: Mag with effect id 0x1A
    ESP_WORK* pEsp;   // local alias of pESP

    type = pESP->Type;
    n = 10;
    do
    {
        n--;
        dir = (SHORT)(pESP->DirY + (Rnd_s32() % 30) * 400);
        code = pESP->Mag | 0x1A000000;
        Esp_call3((((ULONG)type & 0xF8) << 16) | code, dir, pESP->pMat, SV_OF(pESP, Hot));
    } while (n != 0);
    pEsp = pESP;
    pEsp->Routine1 = 0;
    pEsp->Routine0 = 0;
    pEsp->Be_flg = 0;
}

static VOID Esp_4b(VOID)
{
    register UCHAR ret;        // slot of the copy just spawned (0xFF = pool full)
    register ESP_WORK* pNew;   // slot of the copy just spawned (the Esp_call3 result is also cast to a pointer)

    if (FLG_CK_COMMON(0x76))
    {
        if (++pESP->Free4 >= 0x5B)
        {
            pESP->Be_flg = (pESP->Routine0 = (pESP->Routine1 = 0));
        }
        else if (!(pESP->Free3 % 5))
        {
            // Transx decays to 80%
            pESP->Transx = (pESP->Transx * 80) / 100;
            ret = Esp_call3((pESP->Id << 24) | 0x10000 | pESP->Mag, pESP->DirY, pESP->pMat, SV_OF(pESP, Hot));
            if (ret < 0xFF)
            {
                pNew = &Esp[ret];
                pNew->Be_flg = 0xB803;
                pNew->Transx = pESP->Transx;
            }
        }
    }
    else
    {
        pESP->Be_flg = 0x8000;
        if (!(pESP->Free3 % 5))
        {
            ret = Esp_call3((pESP->Id << 24) | 0x10000 | pESP->Mag, pESP->DirY, pESP->pMat, SV_OF(pESP, Hot));
            if (ret < 0xFF)
            {
                Esp[ret].Be_flg = 0xB803;
            }
        }
    }
    pESP->Free3++;
}

static VOID Esp_4c(VOID)
{
    VECTOR tvec;      // probe position copied from the effect's Pos
    ENEMY_WORK* pl;   // player or enemy found by Pos_pl_at_ck (0 = none)

    tvec.vx = pESP->Pos_x;
    tvec.vy = pESP->Pos_y;
    tvec.vz = pESP->Pos_z;
    pl = (ENEMY_WORK*)Pos_pl_at_ck(&tvec, 300, 5);
    if (pl != 0)
    {
        if (pl->Id < 0x10)
        {
            G.Player.Poison_timer = 0x1518;
            G.Player.Poison_down = 0x1E;
            Pad_vib_set0(8, 0);
            Pad_vib_fade_set(0xE, 0xB4, 0x3C, 0);
        }
        else
        {
            G.SaveData.Dummy1[1] |= 1;
        }
        Esp_call3(0x30F2000, pESP->DirY, MAT_ID, SV_OF(pESP, Pos));
    }
}

static VOID Esp_4d(VOID)
{
    SVECTOR svec;     // spawn position (Hot_*), raised after each ring of sparks
    UCHAR type;       // Type with the low 3 bits cleared (spark variant base)
    ULONG code1;      // spawn code of spark 1
    ULONG code2;      // spawn code of spark 2
    ULONG code3;      // spawn code of spark 3
    ULONG code4;      // spawn code of spark 4
    ULONG code5;      // spawn code of spark 5
    ULONG code6;      // spawn code of spark 6
    LONG a1;          // random draw for the size jitter of spark 1
    LONG a2;          // random draw for the size jitter of spark 2
    LONG a3;          // random draw for the size jitter of spark 3
    LONG a4;          // random draw for the size jitter of spark 4
    LONG a5;          // random draw for the size jitter of spark 5
    LONG a6;          // random draw for the size jitter of spark 6
    SHORT dir;        // spark direction (DirY plus or minus a random step)
    USHORT mag;       // Mag reread for each spark
    LONG m15;         // Mag as LONG for the /15 height lift between rings
    LONG step;        // random direction step of the spark being spawned
    ESP_WORK* self;   // local alias of pESP

    type = (ULONG)pESP->Type & 0xF8;
    svec.vx = pESP->Hot_x;
    svec.vy = pESP->Hot_y;
    svec.vz = pESP->Hot_z;

    a1 = Rnd_s32();
    mag = pESP->Mag;
    code1 = 0x1A000000 | (type << 16) | (ULONG)((LONG)(mag * 0x3C) / 100 + (a1 % 8) * 0x80);
    step = (Rnd_s32() % 10) * 12 - 624;
    dir = (SHORT)(pESP->DirY - step);
    Esp_call3(code1, dir, pESP->pMat, &svec);
    a2 = Rnd_s32();
    mag = pESP->Mag;
    code2 = 0x1A000000 | (type << 16) | (ULONG)((LONG)(mag * 0x3C) / 100 + (a2 % 8) * 0x80);
    step = (Rnd_s32() % 10) * 12 + 0xD90;
    dir = (SHORT)(pESP->DirY + step);
    Esp_call3(code2, dir, pESP->pMat, &svec);
    m15 = pESP->Mag;
    svec.vy += (SHORT)(m15 / 15);

    a3 = Rnd_s32();
    mag = pESP->Mag;
    code3 = 0x1A000000 | (type << 16) | (ULONG)((LONG)(mag * 0x50) / 100 + (a3 % 8) * 0x80);
    step = (Rnd_s32() % 10) * 12 - 624;
    dir = (SHORT)(pESP->DirY - step);
    Esp_call3(code3, dir, pESP->pMat, &svec);
    a4 = Rnd_s32();
    mag = pESP->Mag;
    code4 = 0x1A000000 | (type << 16) | (ULONG)((LONG)(mag * 0x50) / 100 + (a4 % 8) * 0x80);
    step = (Rnd_s32() % 10) * 12 + 0xD90;
    dir = (SHORT)(pESP->DirY + step);
    Esp_call3(code4, dir, pESP->pMat, &svec);
    m15 = pESP->Mag;
    svec.vy += (SHORT)(m15 / 15);

    a5 = Rnd_s32();
    mag = pESP->Mag;
    code5 = 0x1A000000 | (type << 16) | (ULONG)((LONG)mag + (a5 % 8) * 0x80);
    step = (Rnd_s32() % 10) * 12 - 624;
    dir = (SHORT)(pESP->DirY - step);
    Esp_call3(code5, dir, pESP->pMat, &svec);
    a6 = Rnd_s32();
    mag = pESP->Mag;
    code6 = 0x1A000000 | (type << 16) | (ULONG)((LONG)mag + (a6 % 8) * 0x80);
    step = (Rnd_s32() % 10) * 12 + 0xD90;
    dir = (SHORT)(pESP->DirY + step);
    Esp_call3(code6, dir, pESP->pMat, &svec);

    self = pESP;
    self->Routine1 = 0;
    self->Routine0 = 0;
    self->Be_flg = 0;
}

static VOID Esp_4e(VOID)
{
    Esp_02();
    pESP->Add_x = (CHAR)((LONG)(SCHAR)pESP->Add_x * pESP->Mag / 3000);
    pESP->Add_y = (CHAR)((LONG)(SCHAR)pESP->Add_y * pESP->Mag / 3000);
    pESP->Add_z = (CHAR)((LONG)(SCHAR)pESP->Add_z * pESP->Mag / 3000);
    pESP->Speed_x = (SHORT)((LONG)pESP->Speed_x * pESP->Mag / 3000);
    pESP->Speed_y = (SHORT)((LONG)pESP->Speed_y * pESP->Mag / 3000);
    pESP->Speed_z = (SHORT)((LONG)pESP->Speed_z * pESP->Mag / 3000);
}

static VOID Esp_4f(VOID)
{
    VECTOR tvec;      // probe position (Old_*), then the current Pos
    SVECTOR tsvec;    // offset of the effect from the player's position
    ENEMY_WORK* pl;   // player or enemy found by Pos_pl_at_ck (0 = none)
    ESP_WORK* pEsp;   // local alias of pESP

    if ((SCHAR)pESP->Padd0 == 3)
    {
        pESP->Transx = (USHORT)((pESP->Transx * 0x5D) / 100);
        pESP->Transy = (USHORT)((pESP->Transy * 0x62) / 100);
    }
    else
    {
        pESP->Transx = (USHORT)((pESP->Transx * 0x67) / 100);
        tvec.vx = pESP->Old_x;
        tvec.vy = pESP->Old_y;
        tvec.vz = pESP->Old_z;
        pl = (ENEMY_WORK*)Pos_pl_at_ck(&tvec, 600, 5);
        if (pl != 0)
        {
            if ((SCHAR)pESP->Padd0 == 0)
            {
                pESP->Padd0 |= 0x80;
                tvec.vx = pESP->Pos_x;
                tvec.vy = pESP->Pos_y;
                tvec.vz = pESP->Pos_z;
                Snd_se_stad(0x31D0001, &tvec);
                tsvec.vx = (SHORT)((SHORT)tvec.vx - (SHORT)pl->Pos_x);
                tsvec.vy = (SHORT)((SHORT)tvec.vy - (SHORT)pl->Pos_y);
                tsvec.vz = (SHORT)((SHORT)tvec.vz - (SHORT)pl->Pos_z);
                Esp_call3(0x30F1000, 0, MAT_ID, &tsvec);   // HOST: (MATRIX*)&pl->M; not reached, as no one is hit here
            }
            pEsp = pESP;
            pEsp->Routine1 = 0;
            pEsp->Routine0 = 0;
            pEsp->Be_flg = 0;
            if (pl->Id < 0x10)
            {
                Pad_vib_set0(8, 0);
                Pad_vib_fade_set(0xE, 0xB4, 0x3C, 0);
            }
        }
    }
}

static VOID Esp_50(VOID)
{
    VECTOR tvec;       // probe position copied from the effect's Pos
    VECTOR mov;        // copied from Mov_* but never read (unused stack slot)
    SSEQUENCE* pAnm;   // animation step selected by Anm_cnt (its Time reloads Anm_time)

    pESP->Transx = 0x1000;
    pESP->Transy = 0x1000;
    pESP->Anm_cnt = 10;
    pAnm = ANM(pESP, pESP->Anm_cnt);
    pESP->Anm_time = pAnm->Time;
    pESP->Speed_x = 0;
    pESP->Add_x = 0;
    pESP->Speed_y = 0;
    pESP->Add_y = 0;
    pESP->Routine1 = 0;

    switch (pESP->Padd0 & 0x7F)
    {
    case 0:
        pESP->Padd0 = 3;
        pESP->Cdir_z = 0;
        if ((SCHAR)pESP->Padd0 & 0x80)
        {
            return;
        }
        tvec.vx = pESP->Pos_x;
        tvec.vy = pESP->Pos_y;
        tvec.vz = pESP->Pos_z;
        mov.vx = pESP->Mov_x; // copied but never read
        mov.vy = pESP->Mov_y;
        mov.vz = pESP->Mov_z;
        (void)mov;
        Snd_se_stad(0x31D0001, &tvec);
        Esp_call3(0x4091800, pESP->DirY, MAT_ID, SV_OF(pESP, Pos));
        return;
    case 1:
        pESP->Padd0 = 3;
        pESP->Cdir_x = 0x400;
        pESP->Cdir_y = 0x800;
        pESP->Cdir_z = 0;
        break;
    case 2:
        pESP->Padd0 = 3;
        pESP->Cdir_x = 0xC00;
        pESP->Cdir_y = 0x800;
        pESP->Cdir_z = 0;
        break;
    default:
        return;
    }
}

static VOID Esp_51(VOID)
{
    UCHAR ret;        // slot returned by Esp_call3 (0xFF = pool full)
    ESP_WORK* pNew;   // slot of the effect just spawned

    Esp_01();
    pESP->Cdir_y = 0x800;
    pESP->Cdir_z = 0x82;
    ret = Esp_call3(((ULONG)pESP->Id << 24) | ((ULONG)pESP->Type << 16) | pESP->Mag, pESP->DirY, pESP->pMat, SV_OF(pESP, Hot));
    if (ret < 0xFF)
    {
        pNew = &Esp[ret];
        pNew->Routine0 = 1;
        pNew->Padd0 = 1;
        pNew->Cdir_x = 0x400;
        pNew->Cdir_y = 0x768;
        pNew->Cdir_z = 0xFC4;
    }
    ret = Esp_call3(((ULONG)pESP->Id << 24) | ((ULONG)pESP->Type << 16) | pESP->Mag, pESP->DirY, pESP->pMat, SV_OF(pESP, Hot));
    if (ret < 0xFF)
    {
        pNew = &Esp[ret];
        pNew->Routine0 = 1;
        pNew->Padd0 = 2;
        pNew->Cdir_x = 0xC00;
        pNew->Cdir_y = 0x898;
        pNew->Cdir_z = 0xFC4;
    }
}

static VOID Esp_52(VOID)
{
    ULONG tp;          // Type with the low 3 bits cleared (variant base for the spawn codes)
    ESP_WORK* self;    // local alias of pESP
    ESP_WORK* pEsp0;   // local alias of pESP

    tp = (ULONG)pESP->Type & 0xF8;
    switch (pESP->Free0)
    {
    case 0:
        pEsp0 = pESP;
        pEsp0->Free0 = 1;
        pEsp0->Be_flg = 0x8002;
        pESP->Free3 = pESP->Hot_y;
        Esp_call3(0x1A000000 | ((tp | 1) << 16) | (((LONG)pESP->Mag * 0xB4) / 100), (SHORT)(pESP->DirY + (Rnd_s32() % 30) * 400), pESP->pMat, SV_OF(pESP, Hot));
        pESP->Hot_y = (SHORT)(pESP->Hot_y - (SHORT)(((LONG)pESP->Mag * 300) / 0x1000));
        Esp_call3(0x1A000000 | ((tp | 1) << 16) | (((LONG)pESP->Mag * 0x96) / 100), (SHORT)(pESP->DirY + (Rnd_s32() % 30) * 400), pESP->pMat, SV_OF(pESP, Hot));
        pESP->Hot_y = (SHORT)(pESP->Hot_y - (SHORT)(((LONG)pESP->Mag * 0x122) / 0x1000));
        Esp_call3(0x1A000000 | ((tp | 1) << 16) | (((LONG)pESP->Mag * 0x78) / 100), (SHORT)(pESP->DirY + (Rnd_s32() % 30) * 400), pESP->pMat, SV_OF(pESP, Hot));
        break;
    case 1:
        pESP->Free0 = 2;
        pESP->Hot_y = (SHORT)(pESP->Hot_y - (SHORT)(((LONG)pESP->Mag * 0x104) / 0x1000));
        Esp_call3(0x1A000000 | ((tp | 1) << 16) | (((LONG)pESP->Mag * 0x73) / 100), (SHORT)(pESP->DirY + (Rnd_s32() % 30) * 400), pESP->pMat, SV_OF(pESP, Hot));
        pESP->Hot_y = (SHORT)(pESP->Hot_y - (SHORT)(((LONG)pESP->Mag * 0xE6) / 0x1000));
        Esp_call3(0x1A000000 | ((tp | 1) << 16) | (ULONG)pESP->Mag, (SHORT)(pESP->DirY + (Rnd_s32() % 30) * 400), pESP->pMat, SV_OF(pESP, Hot));
        break;
    case 2:
        pESP->Free0 = 3;
        pESP->Hot_y = (SHORT)(pESP->Hot_y - (SHORT)(((LONG)pESP->Mag * 0xBE) / 0x1000));
        Esp_call3(0x1A000000 | ((tp | 1) << 16) | (((LONG)pESP->Mag * 0x5A) / 100), (SHORT)(pESP->DirY + (Rnd_s32() % 30) * 400), pESP->pMat, SV_OF(pESP, Hot));
        break;
    case 3:
        pESP->Free0 = 4;
        pESP->Hot_y = (SHORT)(pESP->Hot_y + (SHORT)(((LONG)pESP->Mag * 0xBE) / 0x1000));
        Esp_call3(0x1A000000 | ((tp | 1) << 16) | (((LONG)pESP->Mag * 0x5A) / 100), (SHORT)(pESP->DirY + (Rnd_s32() % 30) * 400), pESP->pMat, SV_OF(pESP, Hot));
        pESP->Hot_y = (SHORT)(pESP->Hot_y + (SHORT)(((LONG)pESP->Mag * 0xE6) / 0x1000));
        Esp_call3(0x1A000000 | ((tp | 1) << 16) | (((LONG)pESP->Mag * 0x69) / 100), (SHORT)(pESP->DirY + (Rnd_s32() % 30) * 400), pESP->pMat, SV_OF(pESP, Hot));
        break;
    case 4:
        pESP->Hot_y = (SHORT)(pESP->Hot_y + (SHORT)(((LONG)pESP->Mag * 0x104) / 0x1000));
        Esp_call3(0x1A000000 | (((UCHAR)tp + 1) << 16) | (((LONG)pESP->Mag * 0x6E) / 100), (SHORT)(pESP->DirY + (Rnd_s32() % 30) * 400), pESP->pMat, SV_OF(pESP, Hot));
        pESP->Hot_y = (SHORT)(pESP->Hot_y + (SHORT)(((LONG)pESP->Mag * 0x122) / 0x1000));
        Esp_call3(0x1A000000 | (((UCHAR)tp + 1) << 16) | (((LONG)pESP->Mag * 0x8C) / 100), (SHORT)(pESP->DirY + (Rnd_s32() % 30) * 400), pESP->pMat, SV_OF(pESP, Hot));
        pESP->Hot_y = (SHORT)(pESP->Hot_y + (SHORT)(((LONG)pESP->Mag * 300) / 0x1000));
        Esp_call3(0x1A000000 | (((UCHAR)tp + 1) << 16) | (((LONG)pESP->Mag * 0xAA) / 100), (SHORT)(pESP->DirY + (Rnd_s32() % 30) * 400), pESP->pMat, SV_OF(pESP, Hot));
        Esp_call3(0x1A000000 | (((UCHAR)tp + 4) << 16) | (ULONG)pESP->Mag, pESP->DirY, pESP->pMat, SV_OF(pESP, Hot));
        self = pESP;
        self->Routine1 = 0;
        self->Routine0 = 0;
        self->Be_flg = 0;
        break;
    }
}

static VOID Esp_53(VOID)
{
    ESP_WORK* self;   // local alias of pESP
    LONG water;       // water surface height at the effect (0 = no water)

    water = Water_ck(pESP->Pos_x, pESP->Pos_z);
    if (water != 0 && water < pESP->Pos_y)
    {
        Esp_call3((ULONG)pESP->Mag | 0x1A050000, pESP->DirY, MAT_ID, SV_OF(pESP, Pos));
    }
    self = pESP;
    self->Routine1 = 0;
    self->Routine0 = 0;
    self->Be_flg = 0;
}

static VOID Esp_54(VOID)
{
    ESP_WORK* self;   // local alias of pESP

    self = pESP;
    self->Routine1 = 0;
    self->Routine0 = 0;
    self->Be_flg = 0;
    Esp_call3((ULONG)pESP->Mag | 0x14000000, 0, MAT_ID, SV_OF(pESP, Pos));
}

static VOID Esp_55(VOID)
{
    if ((pESP->Free3 & 3) == 0)
    {
        Esp_call3((ULONG)pESP->Mag | 0x1C020000, pESP->DirY, MAT_ID, SV_OF(pESP, Hot));
    }
    pESP->Free3++;
}

static VOID Esp_56(VOID)
{
    ESP_WORK* pEsp;   // local alias of pESP

    switch (pESP->Free0)
    {
    case 0:
        Esp_call3((ULONG)pESP->Mag | 0x2060000, (SHORT)(pESP->DirY + (Rnd_s32() % 30) * 400), pESP->pMat, SV_OF(pESP, Hot));
        break;
    case 1:
    case 3:
        Esp_call3((ULONG)pESP->Mag | 0x2060000, (SHORT)(pESP->DirY + (Rnd_s32() % 30) * 400), pESP->pMat, SV_OF(pESP, Hot));
        Esp_call3((ULONG)pESP->Mag | 0x2060000, (SHORT)(pESP->DirY + (Rnd_s32() % 30) * 400), pESP->pMat, SV_OF(pESP, Hot));
        break;
    case 6:
        Esp_call3((ULONG)pESP->Mag | 0x2060000, (SHORT)(pESP->DirY + (Rnd_s32() % 30) * 400), pESP->pMat, SV_OF(pESP, Hot));
        pEsp = pESP;
        pEsp->Routine1 = 0;
        pEsp->Routine0 = 0;
        pEsp->Be_flg = 0;
        break;
    case 2:
    case 4:
    case 5:
    default:
        break;
    }
    pESP->Free0++;
}

static VOID Esp_57(VOID)
{
    VECTOR tvec;       // probe position copied from the effect's Pos
    LONG level;        // water height first, then the ground height
    SSEQUENCE* pAnm;   // animation step selected by Anm_cnt (its Time reloads Anm_time)

    level = Water_ck(pESP->Pos_x, pESP->Pos_z);
    if (level != 0 && level < pESP->Pos_y)
    {
        pESP->Anm_cnt = 8;
        pAnm = ANM(pESP, pESP->Anm_cnt);
        pESP->Anm_time = pAnm->Time;
        pESP->Routine0 = pESP->Routine1 = 0;
        pESP->Speed_y = pESP->Add_y = 0;
        pESP->Pos_y = level;
    }
    else
    {
        tvec.vx = pESP->Pos_x;
        tvec.vy = pESP->Pos_y;
        tvec.vz = pESP->Pos_z;
        level = Sca_get_ground(&tvec, 2, 0x2000, 1);
        if (level < pESP->Pos_y)
        {
            pESP->Anm_cnt = 8;
            pAnm = ANM(pESP, pESP->Anm_cnt);
            pESP->Anm_time = pAnm->Time;
            pESP->Routine0 = pESP->Routine1 = 0;
            pESP->Speed_y = pESP->Add_y = 0;
            pESP->Pos_y = level;
        }
    }
}

static VOID Esp_58(VOID)
{
}

static VOID Esp_59(VOID)
{
}

static VOID Esp_5a(VOID)
{
}

static VOID Esp_5b(VOID)
{
}

static VOID Esp_5c(VOID)
{
}

static VOID Esp_5d(VOID)
{
}

static VOID Esp_5e(VOID)
{
}

static VOID Esp_5f(VOID)
{
}

/* ESP.C Esp_tblj */
static VOID (*const Esp_tblj[96])(VOID) = {
    Esp_00, Esp_01, Esp_02, Esp_03, Esp_04, Esp_05, Esp_06, Esp_07, Esp_08, Esp_09, Esp_0a, Esp_0b,
    Esp_0c, Esp_0d, Esp_0e, Esp_0f, Esp_10, Esp_11, Esp_12, Esp_13, Esp_14, Esp_15, Esp_16, Esp_17,
    Esp_18, Esp_19, Esp_1a, Esp_1b, Esp_1c, Esp_1d, Esp_1e, Esp_1f, Esp_20, Esp_21, Esp_22, Esp_23,
    Esp_24, Esp_25, Esp_26, Esp_27, Esp_28, Esp_29, Esp_2a, Esp_2b, Esp_2c, Esp_2d, Esp_2e, Esp_2f,
    Esp_30, Esp_31, Esp_32, Esp_33, Esp_34, Esp_35, Esp_36, Esp_37, Esp_38, Esp_39, Esp_3a, Esp_3b,
    Esp_3c, Esp_3d, Esp_3e, Esp_3f, Esp_40, Esp_41, Esp_42, Esp_43, Esp_44, Esp_45, Esp_46, Esp_47,
    Esp_48, Esp_49, Esp_4a, Esp_4b, Esp_4c, Esp_4d, Esp_4e, Esp_4f, Esp_50, Esp_51, Esp_52, Esp_53,
    Esp_54, Esp_55, Esp_56, Esp_57, Esp_58, Esp_59, Esp_5a, Esp_5b, Esp_5c, Esp_5d, Esp_5e, Esp_5f,
};
/* ESP_TBLJ_CALL; HOST: an index past the table runs nothing (the game would jump into other data) */
static VOID ESP_RUN(ULONG idx) {
    if (idx < 96) Esp_tblj[idx]();
}

/* ESP.C Esp_pos_matrix: Old = Pos, then Pos from Mov and Hot through the matrix (gte rtv0: each row
 * times the vector, >> 12, then cut to a SHORT) */
static VOID rot(const SHORT m[3][3], LONG x, LONG y, LONG z, LONG out[3]) {
    for (int r = 0; r < 3; r++)
        out[r] = (LONG)(((int64_t)m[r][0] * x + (int64_t)m[r][1] * y + (int64_t)m[r][2] * z) >> 12);
}
static VOID Esp_pos_matrix(VOID) {
    LONG v[3];
    if ((pESP->Be_flg & 0x800) != 0) {
        PeReEspMatrix m;
        if (!get_matrix(pESP->pMat, &m)) {
            memcpy(pESP->m, m.m, sizeof m.m);
            memcpy(pESP->t, m.t, sizeof m.t);
        }
    }
    pESP->Old_x = pESP->Pos_x;
    pESP->Old_y = pESP->Pos_y;
    pESP->Old_z = pESP->Pos_z;
    if (pESP->Be_flg & 0x400) {
        const SVECTOR tmp = {(SHORT)(pESP->Hot_x + pESP->Mov_x), (SHORT)(pESP->Hot_y + pESP->Mov_y),
                             (SHORT)(pESP->Hot_z + pESP->Mov_z), 0};
        rot((const SHORT(*)[3])pESP->m, tmp.vx, tmp.vy, tmp.vz, v);
        pESP->Pos_x = (SHORT)(pESP->t[0] + v[0]);
        pESP->Pos_y = (SHORT)(pESP->t[1] + v[1]);
        pESP->Pos_z = (SHORT)(pESP->t[2] + v[2]);
    } else {
        /* RotMatrixY(DirY) on GsIDMATRIX */
        const LONG c = esp_cos(pESP->DirY), s = esp_sin(pESP->DirY);
        const SHORT ry[3][3] = {{(SHORT)c, 0, (SHORT)s}, {0, 4096, 0}, {(SHORT)-s, 0, (SHORT)c}};
        rot(ry, pESP->Mov_x, pESP->Mov_y, pESP->Mov_z, v);
        pESP->Pos_x = (SHORT)v[0];
        pESP->Pos_y = (SHORT)v[1];
        pESP->Pos_z = (SHORT)v[2];
        rot((const SHORT(*)[3])pESP->m, pESP->Hot_x, pESP->Hot_y, pESP->Hot_z, v);
        pESP->Pos_x = (SHORT)(pESP->Pos_x + (pESP->t[0] + v[0]));
        pESP->Pos_y = (SHORT)(pESP->Pos_y + (pESP->t[1] + v[1]));
        pESP->Pos_z = (SHORT)(pESP->Pos_z + (pESP->t[2] + v[2]));
    }
}

/* ESP.C Esp_pos */
static VOID Esp_pos(LONG Run_rtn0) {
    SSEQUENCE *pAnm;
    if (Run_rtn0 != 0) ESP_RUN(pESP->Routine0);
    Esp_pos_matrix();
    ESP_RUN(pESP->Routine1);
    if ((pESP->Be_flg & 2) != 0) {
        pESP->Mov_x = (SHORT)(pESP->Mov_x + pESP->Speed_x);
        pESP->Mov_y = (SHORT)(pESP->Mov_y + pESP->Speed_y);
        pESP->Mov_z = (SHORT)(pESP->Mov_z + pESP->Speed_z);
        pESP->Speed_x = (SHORT)(pESP->Speed_x + (SCHAR)pESP->Add_x);
        pESP->Speed_y = (SHORT)(pESP->Speed_y + (SCHAR)pESP->Add_y);
        pESP->Speed_z = (SHORT)(pESP->Speed_z + (SCHAR)pESP->Add_z);
    }
    if ((pESP->Be_flg & 1) != 0) {
        if (pESP->Anm_time == 0) {
            pESP->Anm_cnt = (UCHAR)(pESP->Anm_cnt + (pESP->Be_flg & 1));
            pAnm = ANM(pESP, pESP->Anm_cnt);
            if (pAnm->Time == 0) {
                if (pAnm->pGp == 0) pESP->Be_flg = pESP->Routine0 = pESP->Routine1 = 0;
            } else if (pAnm->Time == 0xFF) {
                pESP->Anm_cnt = pAnm->pGp;
                pAnm = ANM(pESP, pESP->Anm_cnt);
            }
            pESP->Anm_time = pAnm->Time;
        }
        pESP->Anm_time = (UCHAR)(pESP->Anm_time - 1);
    }
}

static void enter(PeReEspPool *pool, const PeReEspHost *host) {
    S.pool = pool, S.host = host, S.cur = pool->slot;
    unsigned type = 0;
    int32_t head = 0;
    if (host && host->player) host->player(host->ctx, &type, &head);
    memset(&G, 0, sizeof G);
    G.Player.Type = (UCHAR)type;
    G.Player.Pos_y = head;
}

void pe_re_esp_init(PeReEspPool *pool) {
    memset(pool, 0, sizeof *pool);
    pool->random = (uint16_t)0xD2706CA4u;   /* MAIN.C: G.Random = 0xD2706CA4, kept to its 16 bits */
}

unsigned pe_re_esp_call(PeReEspPool *pool, const PeReEspHost *host, int variant, uint32_t bit, uint32_t dir,
                        PeReEspMat mat, const int16_t svec[3], const int16_t dsv[3]) {
    enter(pool, host);
    const SVECTOR sv = {svec ? svec[0] : 0, svec ? svec[1] : 0, svec ? svec[2] : 0, 0};
    const SVECTOR dv = {dsv ? dsv[0] : 0, dsv ? dsv[1] : 0, dsv ? dsv[2] : 0, 0};
    const int threed = variant == PE_RE_ESP_CALL3D || variant == PE_RE_ESP_CALL3D2;
    return esp_call(bit, dir, mat, svec ? &sv : NULL, threed ? &dv : NULL,
                    variant == PE_RE_ESP_CALL3 ? 0x4000 : 0xA003,
                    variant == PE_RE_ESP_CALL2 || variant == PE_RE_ESP_CALL3D2);
}

/* ESP.C Esp_kill, Esp_kill2, Esp_kill_all, Esp_ctrl; SCE2.C Sce_espr_task's loop */
void pe_re_esp_kill(PeReEspPool *pool, unsigned id, unsigned type, const PeReEspMat *mat) {
    for (int i = 0; i < PE_RE_ESP_SLOTS; i++) {
        PeReEspWork *e = &pool->slot[i];
        if (e->Id == (id & 0xFF) && e->Type == (type & 0xFF) && (!mat || same_mat(e->pMat, *mat)))
            e->Routine1 = e->Routine0 = 0, e->Be_flg = 0;
    }
}
void pe_re_esp_kill2(PeReEspPool *pool, unsigned id2) {
    for (int i = 0; i < PE_RE_ESP_SLOTS; i++)
        if (pool->slot[i].Id2 == id2) pool->slot[i].Be_flg = pool->slot[i].Routine0 = pool->slot[i].Routine1 = 0;
}
void pe_re_esp_kill_all(PeReEspPool *pool) {
    for (int i = 0; i < PE_RE_ESP_SLOTS; i++)
        pool->slot[i].Routine1 = pool->slot[i].Routine0 = 0, pool->slot[i].Be_flg = 0;
}
void pe_re_esp_ctrl(PeReEspPool *pool, unsigned id, unsigned type, unsigned routine, const PeReEspMat *mat) {
    for (int i = 0; i < PE_RE_ESP_SLOTS; i++) {
        PeReEspWork *e = &pool->slot[i];
        if (e->Id == (id & 0xFF) && e->Type == (type & 0xFF) && (!mat || same_mat(e->pMat, *mat)))
            e->Routine0 = (uint8_t)routine;
    }
}
void pe_re_esp_kill_on(PeReEspPool *pool, PeReEspMat mat) {
    for (int i = 0; i < PE_RE_ESP_SLOTS; i++)
        if (same_mat(pool->slot[i].pMat, mat)) pool->slot[i].Routine1 = pool->slot[i].Routine0 = 0, pool->slot[i].Be_flg = 0;
}

/* ESP.C Esp_move */
static int paused_runs(UCHAR id, int pass1) {
    return id == 0x1A || id == 0x1C || id == 0x28 || id == 0x15 || id == 0x16 || (pass1 && id == 1);
}
void pe_re_esp_move(PeReEspPool *pool, const PeReEspHost *host, int paused) {
    enter(pool, host);
    ESP_WORK *const pBeg = Esp, *const pEnd = &Esp[PE_RE_ESP_SLOTS];
    /* pass 1: a running slot whose parent is gone ends, then runs Routine0 */
    for (pESP = pBeg; pESP < pEnd; ++pESP) {
        if (paused && !paused_runs(pESP->Id, 1)) continue;
        ESP_WORK *pEsp = pESP;
        if ((pEsp->Be_flg & 0x8000) != 0) {
            if (pEsp->Wk_no != 0 && Esp[pEsp->Wk_no].Be_flg == 0) pEsp->Routine1 = pEsp->Routine0 = 0, pEsp->Be_flg = 0;
            ESP_RUN(pESP->Routine0);
        }
    }
    /* pass 2: one started by Esp_call3 begins (0xA003, Routine0); a running one moves (Esp_pos) */
    for (pESP = pBeg; pESP < pEnd; ++pESP) {
        if (paused && !paused_runs(pESP->Id, 0)) continue;
        if ((pESP->Be_flg & 0x4000) != 0) {
            pESP->Be_flg = 0xA003;
            ESP_RUN(pESP->Routine0);
        }
        if ((pESP->Be_flg & 0x8000) != 0) Esp_pos(0);
    }
}

int pe_re_esp_shown(const PeReEspPool *pool, unsigned i) {
    if (i >= PE_RE_ESP_SLOTS) return 0;
    const PeReEspWork *e = &pool->slot[i];
    if ((e->Be_flg & 0xA000) != 0xA000 || !e->anm || e->Anm_cnt >= e->anm_count) return 0;
    return e->anm[e->Anm_cnt * 8 + 1] != 0;
}
