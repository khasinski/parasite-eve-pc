/* Runs the standalone RE2 port's script code on the frames a RE-Play route recorded (re2_trace.h) and prints
 * where the two part. Every frame starts from RE-Play's state, so one difference doesn't cause the next.
 * No window, disc or sound: rooms come from the trace, and what loads, draws or sounds is answered here.
 *
 *   re2-trace-oracle <trace>
 *   diff <tab> room <tab> tick <tab> field <tab> before <tab> RE-Play <tab> port <tab> commands run (codes) <tab> the last ones, as task:code@position
 *   ran  <tab> command <tab> times        once a command, at the end
 *   done <tab> frames <tab> frames that differ <tab> frames the port couldn't run */
#include <math.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define main bio2_main                                     /* MAIN.H declares the game's */
#include "def/TYPES.H"
#include <LIBCD.H>
#include <LIBGPU.H>
#include <LIBGS.H>
#include <LIBGTE.H>
#include <LIBSND.H>
#include "MAIN.H"
#include "OM.H"
#include "ROOM.H"
#include "SCE0.H"
#include "SCE1.H"
#include "SCE2.H"
#include "SCE_AT.H"
#include "EM_SUB.H"
#include "MOJIDISP.H"
#include "STATUS.H"
#include "MEM_CARD.H"
#include "def/SCENARIO.H"
#undef main
#include "re2_trace.h"

static RtState s_state, s_before, s_after, s_port, s_given;
static ENEMY_WORK s_em[34];
static PARTS_W s_parts[34][32], s_player_parts[32];
static KAGE_WORK s_shadow[18];                           /* what Kage_set and Aot_reset write to when there is nothing: */
static SCE_AOT s_no_zone[4];                              /* a PlayStation has memory at address 0 */
static UCHAR *s_rdt;
static uint32_t s_rdt_size;
static SCE_JMP_FUNC s_table[143];
static uint32_t s_ran[143];
static struct { uint8_t op, task; uint32_t at; } s_ops[1 << 16];
static unsigned s_nops;
static void *s_escape[5];                                 /* __builtin_setjmp: the PSY-Q headers hide sigsetjmp */
static const char *s_why;

/* ---- what loads, draws or sounds ---- */
ULONGPTR __wrap_Emd_load(ULONG id, ENEMY_WORK *e, ULONGPTR top) { return top; }
ULONGPTR __wrap_PartsWork_set(ENEMY_WORK *e, ULONGPTR top) { e->pSin_parts_ptr = s_parts[e->Work_no % 34]; return top; }
ULONGPTR __wrap_PartsWork_link(ENEMY_WORK *e, ULONGPTR top, ULONG *k, ULONG f) { return top; }
ULONGPTR __wrap_Mirror_model_cp(ENEMY_WORK *e, ULONGPTR top) { return top; }
UCHAR __wrap_Esp_call(ULONG a, LONG b, MATRIX *c, SVECTOR *d) { return 0; }
UCHAR __wrap_Esp_call2(ULONG a, ULONG b, MATRIX *c, SVECTOR *d) { return 0; }
UCHAR __wrap_Esp_call3D(ULONG a, LONG b, MATRIX *c, SVECTOR *d, SVECTOR *e) { return 0; }
UCHAR __wrap_Esp_call3D2(ULONG a, ULONG b, MATRIX *c, SVECTOR *d, SVECTOR *e) { return 0; }
ULONG __wrap_Cd_read(ULONG a, ULONG *b, ULONG c, UCHAR *d) { return 0; }
#define NOTHING(name) VOID __wrap_##name(VOID) {}
NOTHING(Em_bin_load) NOTHING(Sa_dat_set) NOTHING(Weapon_cls) NOTHING(Pl_weapon_ch) NOTHING(Snd_bgm_ctr)
NOTHING(Snd_bgm_tbl_set) NOTHING(Snd_se_stad) NOTHING(Xa_play) NOTHING(Esp_kill) NOTHING(Esp_kill2)
NOTHING(Esp_kill_all) NOTHING(Esp_ctrl) NOTHING(Om_init) NOTHING(Oma_set_ofs) NOTHING(Fade_set) NOTHING(Fade_adjust)
NOTHING(Init_movie_work) NOTHING(line_trans) NOTHING(line_mode_set) NOTHING(line_scr_end)
NOTHING(Sort_item) NOTHING(Set_item) NOTHING(Kage_work_color_set) NOTHING(Pad_vib_set0) NOTHING(Pad_vib_set1)
NOTHING(Pad_vib_fade_set)

/* libgte's: 4096 is 1.0, and a full turn. psyz hasn't one, and on Linux the name finds the C library's complex one */
LONG __wrap_catan(LONG v) { return (LONG)lround(atan(v / 4096.0) * (2048 / acos(-1.0))); }

/* A zone a script sets off: doors, items, messages, saves and screens are RE-Play's session's, after the frame */
static int s_zone_left;
static ULONG zone_left(VOID *p) { s_zone_left = 1; return 0; }
static int s_moves_reset;
VOID __wrap_Replace_rdt(VOID) { s_moves_reset = 1; }

/* ---- RE2's flag groups: how many words each has (SCE1.C Flg_addr, MEM_CARD.H) ---- */
static int group_words(int g) {
    static const uint8_t n[RT_GROUPS] = {1, 1, 1, 8, 8, 2, 8, 8, 8, 4, 4, 1, 1, 4, 4, 4, 4, 4, 4, 4,
                                         4, 4, 4, 4, 4, 4, 4, 4, 4, 2, 1, 2, 1, 1, 4, 1, 8, 4, 8, 8};
    return n[g];
}

static uint32_t of(const void *p) { return s_rdt ? (uint32_t)((const UCHAR *)p - s_rdt) : 0; }

static ENEMY_WORK *work_at(int w) {
    return w < 0 || w >= 50 ? NULL : w < 18 ? G.pEnemy[w] : (ENEMY_WORK *)&G.Ob_model[w - 18];
}
static int work_of(const ENEMY_WORK *e) {
    for (int w = 0; w < 50; w++) if (work_at(w) == e) return w;
    return -1;
}
/* a room object is shorter than an enemy: only the fields both have */
static int object_has(int m) {
    switch (m) {
    case MEMBER_STATUS_FLAG: case MEMBER_GROUND: case MEMBER_DEST_X: case MEMBER_DEST_Z: case MEMBER_SCE_FLAG:
    case MEMBER_SCE_FREE0: case MEMBER_SCE_FREE1: case MEMBER_SCE_FREE2: case MEMBER_SCE_FREE3: case MEMBER_SPD_X_BYTE:
    case MEMBER_SPD_X: case MEMBER_SPD_Y: case MEMBER_SPD_Z: case MEMBER_HOKAN_FLAG: case MEMBER_PARTS0_POS_Y:
    case MEMBER_FREE1: case MEMBER_FREE2: case MEMBER_DAMAGE_CNT: return 0;
    default: return 1;
    }
}

static void give(const RtState *s) {
    for (int g = 0; g < RT_GROUPS; g++) {
        if (g == 11) { Moji.Mess_flg = (UCHAR)s->flags[g][0]; continue; }
        memcpy(Flg_addr[g], s->flags[g], 4u * (unsigned)group_words(g));
    }
    for (int i = 0; i < RT_VARS; i++) (&G.SaveData.F_atari)[i] = (SHORT)s->vars[i];
    G.pEnemy[0] = (ENEMY_WORK *)&G.Player;
    for (int w = 1; w < 34; w++) G.pEnemy[w] = &s_em[w];
    G.ppEnemy_end = &G.pEnemy[18];
    for (int w = 0; w < 50; w++) {
        ENEMY_WORK *e = work_at(w);
        for (int m = 0; m < RT_MEMBERS; m++) {
            if (w >= 18 && !object_has(m)) continue;
            if (m == MEMBER_SPD_X_BYTE) continue;           /* the low half of the next */
            Member_set_branch(e, (ULONG)m, s->works[w][m]);
        }
        if (w < 18) e->pSin_parts_ptr = w ? s_parts[w] : s_player_parts, e->pKage_work = (void *)&s_shadow[w];
    }
    for (int i = 0; i < RT_AOTS; i++) G.Sce_aot[i] = s->aot[i] ? (SCE_AOT *)(s_rdt + s->aot[i] + 2) : NULL;
    for (int i = 0; i < RT_TASKS; i++) {
        const RtTask *k = &s->task[i];
        SCE_TASK *t = &Sce.Sce_task[i];
        t->Status = k->status, t->Sub_ctr = k->sub, t->Routine0 = k->routine0, t->Task_level = i;
        t->Data = s_rdt + k->pc, t->R_no_bak = k->r_no_bak, t->pWork = work_at(k->work);
        for (int a = 0; a < 4; a++) {
            t->Ifel_ctr[a] = k->ifel[a], t->Loop_ctr[a] = k->loop[a], t->Ret_addr[a] = s_rdt + k->ret[a];
            for (int b = 0; b < 4; b++) t->Loop_if_class[a][b] = k->loop_if[a][b], t->Lstack[a][b] = s_rdt + k->lstack[a][b],
                t->Lbreak[a][b] = s_rdt + k->lbreak[a][b], t->Lcnt[a][b] = k->lcnt[a][b];
            for (int b = 0; b < 8; b++) t->Stack[a][b] = (ULONGPTR)(s_rdt + k->stack[a][b]);
        }
        t->pS_SP = &t->Stack[0][0] + k->sp;
        for (int a = 0; a < 12; a++) (&t->Spd_x)[a] = k->spd[a];
    }
    Sce.Random_base = s->random_base, Sce.Cut_old = s->cut_old;
    G.Key = s->key, G.Key_trg = s->key_trg;
    G.Player.Poison_down = s->poisoned, G.Player.Poison_timer = s->poisoned ? 100 : 0;
    G.pFree_work = s_rdt + ((s_rdt_size + 63) & ~63u);
    /* the pocket: one slot an item, as many as there are */
    memset(G.SaveData.Item_work, 0, sizeof G.SaveData.Item_work);
    G.SaveData.Max_item_num = 11;
    for (int i = 1, n = 0; i < 256 && n < 11; i++) if (s->has[i]) G.SaveData.Item_work[n].Id = i, G.SaveData.Item_work[n++].Num = 1;
    Cut_change((ULONG)G.SaveData.Cut_no);
}

static void take(RtState *s) {
    *s = s_before;                                        /* what isn't read back stays */
    for (int g = 0; g < RT_GROUPS; g++) {
        if (g == 11) { s->flags[g][0] = (s->flags[g][0] & ~0xFFu) | Moji.Mess_flg; continue; }
        memcpy(s->flags[g], Flg_addr[g], 4u * (unsigned)group_words(g));
    }
    for (int i = 0; i < RT_VARS; i++) s->vars[i] = (&G.SaveData.F_atari)[i];
    for (int w = 0; w < 50; w++)
        for (int m = 0; m < RT_MEMBERS; m++)
            if (w < 18 || object_has(m)) s->works[w][m] = (int16_t)Load_member_branch(work_at(w), (ULONG)m);
    for (int i = 0; i < RT_AOTS; i++) s->aot[i] = G.Sce_aot[i] && G.Sce_aot[i] != s_no_zone ? of(G.Sce_aot[i]) - 2 : 0;
    for (int i = 0; i < RT_TASKS; i++) {
        RtTask *k = &s->task[i];
        const SCE_TASK *t = &Sce.Sce_task[i];
        k->status = t->Status, k->sub = t->Sub_ctr, k->pc = of(t->Data), k->work = work_of(t->pWork);
        k->sp = (int32_t)(t->pS_SP - &t->Stack[0][0]), k->routine0 = t->Routine0, k->r_no_bak = t->R_no_bak;
        for (int a = 0; a < 4; a++) {
            k->ifel[a] = t->Ifel_ctr[a], k->loop[a] = t->Loop_ctr[a], k->ret[a] = of(t->Ret_addr[a]);
            for (int b = 0; b < 4; b++) k->loop_if[a][b] = (int8_t)t->Loop_if_class[a][b], k->lstack[a][b] = of(t->Lstack[a][b]),
                k->lbreak[a][b] = of(t->Lbreak[a][b]), k->lcnt[a][b] = t->Lcnt[a][b];
            for (int b = 0; b < 8; b++) k->stack[a][b] = of((void *)t->Stack[a][b]);
        }
        for (int a = 0; a < 12; a++) k->spd[a] = (&t->Spd_x)[a];
    }
    s->random_base = Sce.Random_base, s->cut_old = Sce.Cut_old;
}

/* ---- the comparison ---- */
static const char *room_name(const RtHead *h) {
    static char s[16];
    snprintf(s, sizeof s, "%x-%02X", (unsigned)h->stage + 1, (unsigned)h->room);
    return s;
}
static int s_frame_differs;
static void differ(const RtHead *h, const char *field, int64_t before, int64_t ours, int64_t port) {
    static char ops[1024];
    size_t n = 0;
    s_frame_differs = 1;
    ops[0] = 0;
    for (unsigned i = s_nops > 40 ? s_nops - 40 : 0; i < s_nops && n + 24 < sizeof ops; i++)
        n += (size_t)snprintf(ops + n, sizeof ops - n, "%s%u:%02X@%X", n ? " " : "", s_ops[i].task, s_ops[i].op, s_ops[i].at);
    char codes[143 * 3 + 1] = "";
    uint8_t ran[143] = {0};
    for (unsigned i = 0; i < s_nops; i++) ran[s_ops[i].op] = 1;
    for (unsigned c = 0, at = 0; c < 143; c++) if (ran[c]) at += (unsigned)sprintf(codes + at, at ? " %02X" : "%02X", c);
    printf("diff\t%s\t%u\t%s\t%lld\t%lld\t%lld\t%s\t%s\n", room_name(h), h->tick, field, (long long)before, (long long)ours, (long long)port, codes, ops);
}

static void compare(const RtHead *h) {
    const RtState *b = &s_before, *o = &s_after, *p = &s_port;
    char f[64];
#define SAME(x, ...) do { if (o->x != p->x) { snprintf(f, sizeof f, __VA_ARGS__); differ(h, f, b->x, o->x, p->x); } } while (0)
    for (int g = 0; g < RT_GROUPS; g++)
        for (int w = 0; w < group_words(g); w++) {
            if (g == 10 || (g == 5 && w == 1)) continue;  /* Use_flg, Room_flg[1]: cleared as the frame ends */
            if ((g == 2 && s_zone_left) || (g == 30 && s_moves_reset)) continue;   /* what was answered here sets them */
            const uint32_t d = o->flags[g][w] ^ p->flags[g][w];
            for (int bit = 0; bit < 32; bit++) {
                const uint32_t m = 0x80000000u >> bit;
                if (g == 11 && !(m & 0xFF)) continue;
                if (d & m) snprintf(f, sizeof f, "flag %d:%02X", g, w * 32 + bit), differ(h, f, !!(b->flags[g][w] & m), !!(o->flags[g][w] & m), !!(p->flags[g][w] & m));
            }
        }
    for (int i = 4; i < RT_VARS; i++) SAME(vars[i], "var %02X", i);   /* 0-3 are cleared as the frame ends */
    for (int w = 0; w < 50; w++)
        for (int m = 0; m < RT_MEMBERS; m++) {
            if (m == MEMBER_AT_OBJ_NO || m == MEMBER_AT_SCE_NO || (w >= 18 && !object_has(m))) continue;
            if (!o->works[w][MEMBER_BE_FLAG0] && !p->works[w][MEMBER_BE_FLAG0] && m > MEMBER_BE_FLAG1) continue;
            int16_t ours = (int16_t)o->works[w][m], port = (int16_t)p->works[w][m];
            if (ours == port) continue;
            if (port == (int16_t)s_given.works[w][m]) port = (int16_t)b->works[w][m];   /* untouched: its field may be a byte */
            if (m <= MEMBER_BE_FLAG1) {                   /* RE-Play keeps "put away", Be_flg's top bit, as 0x8000 of the low half */
                const uint32_t away = (uint16_t)p->works[w][MEMBER_BE_FLAG1] >> 15;
                if (m == MEMBER_BE_FLAG1) port &= 0x7FFF, ours &= 0x7FFF;
                else port = (int16_t)((uint16_t)port | away << 15);
            }
            if (ours != port) snprintf(f, sizeof f, "work %d member %d", w, m), differ(h, f, b->works[w][m], ours, port);
        }
    for (int i = 0; i < RT_AOTS; i++) SAME(aot[i], "zone %d", i);
    for (int i = 0; i < RT_TASKS; i++) {
        SAME(task[i].status, "task %d status", i);
        if (!o->task[i].status || !p->task[i].status) continue;
        SAME(task[i].pc, "task %d position", i);
        SAME(task[i].sub, "task %d sub", i);
        SAME(task[i].sp, "task %d stack", i);
        SAME(task[i].work, "task %d work", i);
        const int s = o->task[i].sub & 3;
        SAME(task[i].ifel[s], "task %d ifs", i);
        SAME(task[i].loop[s], "task %d loops", i);
        for (int l = 0; l <= o->task[i].loop[s] && l < 4; l++) SAME(task[i].lcnt[s][l], "task %d count %d", i, l);
        for (int k = 0; k < 12; k++) SAME(task[i].spd[k], "task %d speed %d", i, k);
    }
    SAME(random_base, "random");
    SAME(cut_old, "camera before");
}

/* ---- running ---- */
static ULONG probe(SCE_TASK *t) {
    const unsigned op = *t->Data;
    if (op >= 143) { s_why = "a command past the table"; __builtin_longjmp(s_escape, 1); }
    s_ran[op]++;
    if (s_nops < sizeof s_ops / sizeof *s_ops) s_ops[s_nops].op = op, s_ops[s_nops].task = t - Sce.Sce_task, s_ops[s_nops++].at = of(t->Data);
    else { s_why = "a task that never yields"; __builtin_longjmp(s_escape, 1); }
    if (op == 0x23 && t->Data[2] < 4) {                   /* Cmp: its unsigned index wraps only on a 32-bit computer */
        const UCHAR *d = t->Data;
        const LONG v = (&G.SaveData.F_atari)[d[2]], n = *(const SHORT *)(d + 4);
        t->Data += 6;
        switch (d[3]) {
        case 0: return v == n; case 1: return v > n; case 2: return v >= n; case 3: return v < n;
        case 4: return v <= n; case 5: return v != n; default: return (v & n) != 0;
        }
    }
    const int zone = (SCHAR)t->Data[1];
    if (op == 0x46 && zone >= 0 && zone < RT_AOTS && !G.Sce_aot[zone]) G.Sce_aot[zone] = s_no_zone;
    const ULONG done = s_table[op](t);
    if (op == 0x17) t->pS_SP = t->Stack[t->Sub_ctr & 3] + (SCHAR)(t->Ifel_ctr[t->Sub_ctr & 3] + 1);   /* Goto: 0xFF is -1, not slot 256 */
    return done;
}
static void crashed(int sig) { s_why = sig == SIGFPE ? "division" : "bad address"; __builtin_longjmp(s_escape, 1); }

static void room(const uint8_t *d, uint32_t size) {
    s_rdt = Free_work_base, s_rdt_size = size;
    memset(s_rdt, 0, 0x100000);
    memcpy(s_rdt, d, size);
    G.pFree_work_head = s_rdt, G.pRoom = (ROOM_WORK *)s_rdt;
    for (ULONG *p = &G.pRoom->pEdt0; p < (ULONG *)G.pRoom->Cut; p++) if (*p) *p += PTR_ADR32(s_rdt);
    for (int i = 0; i < G.pRoom->nOmodel; i++) {
        ROOM_PTR(G.pRoom, pOmodel)[i].Tim_adr += PTR_ADR32(s_rdt);
        ROOM_PTR(G.pRoom, pOmodel)[i].Tmd_adr += PTR_ADR32(s_rdt);
    }
    memset(s_em, 0, sizeof s_em), memset(s_parts, 0, sizeof s_parts), memset(G.Ob_model, 0, sizeof G.Ob_model);
    memset(&G.Player, 0, sizeof G.Player);
    G.pObj_work_end = G.Ob_model;
}

static void need(void *p, size_t n, FILE *f) {
    if (n && fread(p, 1, n, f) != n) { printf("broken\tthe trace ends early\n"); exit(2); }
}
static void changes(FILE *f, RtState *out) {
    uint32_t n, at[2];
    need(&n, sizeof n, f);
    while (n--) {
        need(at, sizeof at, f);
        if (at[0] > sizeof s_state || at[1] > sizeof s_state - at[0]) { printf("broken\ta change outside the state\n"); exit(2); }
        need((uint8_t *)&s_state + at[0], at[1], f);
    }
    *out = s_state;
}

int main(int argc, char **argv) {
    FILE *f = argc == 2 ? fopen(argv[1], "rb") : NULL;
    char magic[8];
    if (!f) { fprintf(stderr, "usage: re2-trace-oracle <trace>\n"); return 2; }
    need(magic, 8, f);
    if (memcmp(magic, RT_MAGIC, 8)) { printf("broken\tnot a trace\n"); return 2; }
    memcpy(s_table, Sce_jmp_tbl, sizeof s_table);
    for (int i = 0; i < 143; i++) Sce_jmp_tbl[i] = (SCE_JMP_FUNC)probe;
    for (int i = 0; i < 15; i++)
        if (i != 5 && i != 6 && i != 7) Sce_at_jump_tbl[i] = (void *)zone_left;
    struct sigaction sa = {.sa_handler = crashed, .sa_flags = SA_NODEFER};
    sigaction(SIGSEGV, &sa, NULL), sigaction(SIGBUS, &sa, NULL), sigaction(SIGFPE, &sa, NULL);
    Main.pDb = &Main.Db[0];                                /* Sce_shake_on reads the drawing environment */
    unsigned long frames = 0, differing = 0, failed = 0;
    RtHead h;
    while (fread(&h, 1, sizeof h, f) == sizeof h) {
        if (h.kind == RT_ROOM) {
            uint8_t *d = h.size < 0x100000 ? malloc(h.size + 1) : NULL;
            if (!d) { printf("broken\troom size\n"); return 2; }
            need(d, h.size, f), room(d, h.size), free(d);
            continue;
        }
        changes(f, &s_before), changes(f, &s_after);
        frames++, s_nops = 0, s_why = NULL, s_frame_differs = 0, s_zone_left = s_moves_reset = 0;
        if (__builtin_setjmp(s_escape)) {
            failed++;
            printf("fail\t%s\t%u\t%s\t%02X@%X\n", room_name(&h), h.tick, s_why, s_nops ? s_ops[s_nops - 1].op : 0, s_nops ? s_ops[s_nops - 1].at : 0);
            continue;
        }
        give(&s_before);
        take(&s_given);
        Sce_rnd_set();
        Sce.Type = 0;
        if (h.kind == RT_ENTER) {                         /* SCE0.C Sce_scheduler_set, without what it draws */
            Sce_work_clr();
            Sce_work_clr_set();
            Sce.pCScd = (UCHAR *)ROOM_PTR(G.pRoom, pScdx);
            Event_exec(0, 0);
            Sce.pCScd = (UCHAR *)ROOM_PTR(G.pRoom, pScd);
            Event_exec(1, 0);
        } else {                                          /* Sce_scheduler */
            Sce.pCScd = (UCHAR *)ROOM_PTR(G.pRoom, pScd);
            Event_exec(0, 1);
        }
        Sce_scheduler_main();
        take(&s_port);
        compare(&h);
        differing += s_frame_differs;
    }
    for (int i = 0; i < 143; i++) if (s_ran[i]) printf("ran\t%02X\t%u\n", i, s_ran[i]);
    printf("done\t%lu\t%lu\t%lu\n", frames, differing, failed);
    fflush(stdout);
    _Exit(0);
}
