/* RE2's own script scheduler and command functions, run on RE-Play's tasks (pe_re_sce.c).
 *
 * The decompilation's SCE0.C Sce_scheduler_main and Event_exec, DOOR.C Door_scheduler_main and the
 * command functions in pe_re_sce.c's Sce_jmp_tbl run as their decompiled text. A command whose
 * function isn't in that table yet goes to RE-Play's own handler (pe_re_scd.c step) through
 * PeReSceHost.step, so the two run side by side while commands move over one by one.
 *
 * The tasks stay in PeReScdRun.task, where the rest of RE-Play reads them; for a frame they are
 * turned into RE2's SCE_TASK (script positions become pointers into the script) and back. */
#ifndef PE_RE_SCE_H
#define PE_RE_SCE_H

#include <stdint.h>

#include "pe_re_scd.h"
#include "pe_re_esp.h"

/* What RE2's player motion commands (Plc_motion, Plc_dest, Plc_cnt, Plc_stop, Plc_ret, Splc_ret,
 * Splc_sce) leave in a work beyond the fields RE-Play keeps; RE-Play's motion plays it. Sent after
 * every command run here, with the work's fields already written back. */
typedef struct PeReSceMotion {
    unsigned code;                             /* the command */
    int work;                                  /* its work (PeReScdRun.works), -1 none */
    uint8_t move_no, move_cnt, set_flg_no;     /* ENEMY_WORK Move_no, Move_cnt, Set_flg_no */
} PeReSceMotion;

typedef struct PeReSceHost {
    void *ctx;
    /* RE-Play's own handler for a command not in the table: 0 false (a condition), 1 go on, 2 yield */
    int (*step)(void *ctx, PeReScdTask *t);
    int (*voice)(void *ctx);                   /* G.Status_flg & STAT_XA_VOICE: a voice line is playing */
    int (*talking)(void *ctx);                 /* Moji.Mess_flg & 0x80: a message is on screen */
    /* Get_matrix(kind, no): whether RE-Play can place an effect there (else it is counted as skipped) */
    int (*matrix)(void *ctx, unsigned kind, unsigned no);
    void (*skipped)(void *ctx, unsigned code); /* a command stepped over */
    const PeReEspHost *esp;                    /* ESP.C's view of the room (pe_re_esp.h) */
    uint32_t key, key_trg;                     /* G.Key, G.Key_trg: the keys held, and pressed this frame */
    void (*rnd)(void *ctx);                    /* SCE0.C Sce_rnd_set: rolls Sce_random (Sce.Random_base is RE-Play's) */
    void (*aot)(void *ctx, unsigned id, uint32_t at);  /* G.Sce_aot[id] now points at the zone record at `at` */
    void (*motion)(void *ctx, const PeReSceMotion *m); /* see PeReSceMotion */
    /* Use the session map and the shared effect RNG for first-visit placement.
     * A negative roll means this room has been visited. */
    int (*placement_roll)(void *ctx);
    void (*place)(void *ctx, const uint8_t *record, uint32_t offset);
    const PeReScdHost *scd;                    /* room/inventory/player host callbacks */
    int (*room_object_model)(void *ctx, unsigned slot);
    uint32_t (*floor_records)(void *ctx);
    int (*aot_on_now)(void *ctx, unsigned id);
    void (*item_model)(void *ctx, const uint8_t *ins, int four_point);
    void (*super_set)(void *ctx, int work, uint8_t sup_flg, uint8_t part);
    void (*super_on)(void *ctx, int work, const uint8_t *ins);
    void (*rbj_reset)(void *ctx);
    int (*line_blocked)(void *ctx, unsigned a, unsigned b, uint16_t dist, uint8_t flg);
} PeReSceHost;

typedef struct PeReSce {
    const uint8_t *script;                     /* what PeReScdTask.pc and the other positions count from */
    uint32_t size;
    uint32_t cscd, cscd_len;                   /* Sce.pCScd: the procedure table, and how far it runs */
    int door;                                  /* Sce.Type: a door's scene (tasks 10-13 are run->task[0-3]) */
    PeReScdRun *run;
    PeReFlags *flags;
    const PeReSceHost *host;
    int *budget;                               /* the frame's instruction budget, counted down */
    int task_budget;                           /* each task's share of it */
} PeReSce;

/* SCE0.C Sce_scheduler_main (or DOOR.C Door_scheduler_main for a door): every task in turn until it
 * yields. HOST: within the budgets. */
void pe_re_sce_schedule(const PeReSce *s);

/* SCE0.C Event_exec: start procedure evt on task level (10 and up: the first free 2-9; a door's 14 and
 * up: the first free 10-13). */
void pe_re_sce_exec(const PeReSce *s, unsigned level, unsigned evt);
/* Event_exec from inside a command while the scripts run (nothing outside a run) */
void pe_re_sce_exec_now(unsigned level, unsigned evt);

/* Let go of the memory the runs keep between calls (the script copy Work_copy writes into); the next
 * run takes it again. Nothing while a run is going. */
void pe_re_sce_release(void);

/* Whether RE2's own function handles command `code` here (else RE-Play's step does). */
int pe_re_sce_runs(unsigned code);

#endif
