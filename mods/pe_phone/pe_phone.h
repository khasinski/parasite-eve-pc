#ifndef PE_PHONE_H
#define PE_PHONE_H

/* Phone Calls (pe_phone): after Aya saves at a phone, "Stay on the line?" and, on Yes, a short
 * call in the game's own dialogue boxes. Bridge findings pe-phone-calls-plan-2026-11-08.md.
 *
 * Each file does one job and talks to the others only through this header:
 *
 *   pe_phone_mod.c      the mod: descriptor, F1 rows, settings
 *   pe_phone_service.c  the call registry ("phonecalls" v1) and this save's heard record
 *   pe_phone_spot.c     spotting a phone save: the phone's question, then save.committed
 *   pe_phone_flow.c     after the save: the question, then the call, page by page
 *   pe_phone_box.c      the game side of showing it: our dialogue box, field lock, pad, font
 *   pe_phone_sound.c    the phone's own sounds: pick up and dial, put down
 *   pe_phone_hold.c     keeping Aya at the phone (receiver at her ear) until the call ends
 *   pe_phone_packs.c    call files: the built-in pe1 pack and the pe_calls folder's packs and *.txt
 *   pe_phone_game.c     game adapters: Parasite Eve's (spotting, sounds, Aya's pose) and a plain one
 *                       for other games that offer a spot (offer_spot)
 *   pe_phone_v2.c       the "phonecalls" v2 service
 *   calls/pe1/          Parasite Eve's own calls, as text anyone can read and change
 *
 * and the pure core (pe_phone_core.h: reading call files, text and pages, the record, picking),
 * which tests link alone. */

#include "pe_phone_core.h"

#define PE_PHONE_MOD_ID "pe_phone"

/* Field action bits (Boot_BuildRenderFlagTable): confirm, cancel, the choice cursor's up and down. */
#define PE_PHONE_PAD_CROSS  0x0100u
#define PE_PHONE_PAD_CIRCLE 0x0400u
#define PE_PHONE_PAD_UP     0x0008u
#define PE_PHONE_PAD_DOWN   0x0020u

/* ---- settings (pe_phone_mod.c) ---- */
enum { PE_PHONE_ASK = 0, PE_PHONE_ALWAYS = 1, PE_PHONE_OFF = 2 };
enum { PE_TONE_MIXED = 0, PE_TONE_SERIOUS = 1, PE_TONE_FUNNY = 2 };
int pe_phone_mode(void);
int pe_phone_unsaved_on(void);                         /* setting: ask after a phone use with no save too */
int pe_phone_tone_mask(void);

/* ---- the registry and the record (pe_phone_service.c) ---- */
void pe_phone_service_register(const char *mod_id);
const PePhoneCallsApi *pe_phone_calls(void);
int pe_phone_calls_count(void);
const PePhoneCall *pe_phone_call_at(int index);
int pe_phone_condition_holds(const char *name);   /* a condition another mod offered holds now */
int pe_phone_condition_known(const char *name);   /* some mod offered it */
int pe_phone_builtin_condition(const char *name, int *holds, int *known);   /* pe_phone_cond.c */
/* A call ended: into this save's records. Chatter and story calls count either way (as v1);
 * a gameplay call only when finished (heard to its last box), so a cut-short one comes back. */
void pe_phone_calls_ended(const PePhoneCall *call, int finished);
/* pick for a game ("pe1" or another's), at the spot's room id */
const PePhoneCall *pe_phone_calls_pick_in(const PePhoneContext *context, const char *game);
const PePhonePoint *pe_phone_point_at(const char *game, int room);   /* [phone]/[point] for this room, or NULL */
const PePhoneKept *pe_phone_kept_record(void);        /* read only */
const char *pe_phone_kept_status(void);               /* for F1: "" fine, else why nothing is kept */
unsigned pe_phone_heard_count(void);
const PePhoneRecord *pe_phone_heard_record(void);    /* read only (pe_phone_state.c) */
void pe_phone_state_register(void);                   /* pe_phone_state.c: live state for test tools */
int pe_phone_story_day(unsigned story);                /* the save screen's Day (1..6) for variable 74 */

/* ---- where a call can start: a game's save point ---- */
typedef struct PePhoneSpot {
    int room;                          /* the room's id in the calls (pe_phone_store_room_id), -1 unknown */
    unsigned story;                    /* Parasite Eve: script variable 74 */
    int day;                           /* Parasite Eve: the save screen's Day (1..6); other games 0 */
    char game[16];                     /* "pe1" */
    char room_name[24];                /* as the game names it: "75", "1-03" */
} PePhoneSpot;

/* ---- game adapters (pe_phone_game.c; the design's 10.3) ----
 * What a call needs from the game it plays in. Parasite Eve's has the phones' sounds and keeps Aya
 * at the phone; a game without its own adapter gets the plain one (no sounds, no pose). Calls only
 * play in their own game (a call's game, from its phones, or "any"). */
typedef struct PePhoneGame {
    const char *id;                                    /* "pe1" */
    int (*settled)(void);                              /* the player is free and nothing else is up */
    void (*sound)(int cue, const PePhoneSpot *spot, int on_phone);
    void (*sound_tick)(void);
    void (*sound_stop)(void);
    int (*held)(void);                                 /* Aya is held at the phone (its own lock holds her) */
    void (*release)(void);                             /* let her go: she puts the phone down */
    void (*pose)(const PePhoneSpot *spot);             /* not held: the phone's own pose for the call */
    void (*hold_tick)(void);
    void (*forget)(void);                              /* room load / loaded save: nothing to undo */
} PePhoneGame;
const PePhoneGame *pe_phone_game(const char *id);      /* its adapter; the plain one for a game without */
void pe_phone_spot_here(PePhoneSpot *out);             /* Parasite Eve: where Aya is now */

/* ---- spotting (pe_phone_spot.c: Parasite Eve's phones) ---- */
void pe_phone_spot_register(const char *mod_id);
void pe_phone_spot_tick(int settled);                  /* every idle frame: room changes, unsaved questions */
int pe_phone_spot_ready(PePhoneSpot *out);             /* a committed phone save is waiting */
void pe_phone_spot_clear(void);
void pe_phone_spot_quiet(int on);                      /* ignore the phone's pages while a call is up */
void pe_phone_spot_inject(void);                       /* debug: as if saved at a phone here */
void pe_phone_spot_status(char *out, unsigned size);   /* the last phone seen, for F1 */

/* ---- the flow (pe_phone_flow.c) ---- */
void pe_phone_flow_register(const char *mod_id);
/* A save at a call point in another game, or by another mod (offer_spot): a call is offered once
 * the field settles, as after a phone save. 0 taken, -1 refused (calls off, or one is up). */
int pe_phone_flow_offer(const PePhoneSpot *spot);
/* PE_PHONE_ASK or PE_PHONE_ALWAYS at the next settled frame; key: that call (NULL: picked as usual) */
void pe_phone_flow_debug(int mode, const char *key);
int pe_phone_flow_busy(void);                          /* the question or a call is up */
int pe_phone_flow_check_calls(void);                   /* every call laid out with the game's font; problems logged */

/* ---- the game side (pe_phone_box.c) ---- */
int pe_phone_font_ready(void);
int pe_phone_font_advance(uint8_t glyph);              /* a PePhoneAdvance with the game's font and name */
int pe_phone_encode_active(uint8_t *out, int cap, const char *utf8);   /* interface_text encode when a pack is active */
int pe_phone_box_show(const uint8_t *text, int style, int lines, int width);   /* 0: no box free */
int pe_phone_box_open(void);                           /* ours, and still showing */
const uint8_t *pe_phone_box_message(void);
int pe_phone_box_any(void);                            /* any dialogue box at all */
int pe_phone_box_choice(void);                         /* the choice cursor's row */
void pe_phone_box_close(void);
void pe_phone_box_forget(void);                        /* room load / loaded save: no box, no lock owed */
void pe_phone_lock(void);
void pe_phone_unlock(void);
void pe_phone_pad_take(void);                          /* PE_HOOK_FRAME: the pad, away from the field */
uint32_t pe_phone_pad_pressed(void);                   /* this frame's presses (ours) */
void pe_phone_pad_give(int cursor);                    /* after the field logic; cursor: up/down for a choice */

/* ---- the phone's own sounds (pe_phone_sound.c) ---- */
enum { PE_PHONE_SOUND_DIAL = 0, PE_PHONE_SOUND_HANG_UP = 1 };
int pe_phone_sounds_on(void);                          /* setting (pe_phone_mod.c) */
int pe_phone_sound_base(int room);                     /* the room's phone sound base id; 0: not a save phone's room */
void pe_phone_sound_play(int cue, int room, int on_phone);   /* pick up + dial, or put down;
                                                        on_phone: she never put it down (no pick-up,
                                                        and the game plays its own put-down) */
void pe_phone_sound_tick(void);                        /* every frame: steps and stops */
void pe_phone_sound_stop(void);

/* ---- keeping Aya on the phone (pe_phone_hold.c) ---- */
void pe_phone_hold_register(const char *mod_id);
int pe_phone_hold_begin(void);                         /* at the save: hold Aya at her ear if the phone waits */
int pe_phone_hold_active(void);
void pe_phone_hold_release(void);                      /* she puts the phone down, the game's own way */
int pe_phone_hold_pose(int room);                      /* not held: the phone's own pose for the call */
void pe_phone_hold_tick(void);                         /* every frame: puts a pose on once the lock settled */
void pe_phone_hold_forget(void);                       /* room load / loaded save: nothing to undo */

/* ---- call files (pe_phone_packs.c; how they're written: README.txt, made by pe_phone_readme) ---- */
int pe_phone_packs_load(void);                         /* (re)read the packs and .txt files in pe_calls; problems */
int pe_phone_packs_problems(void);
int pe_phone_packs_fallbacks(void);                    /* the game's own calls used in place of broken edits */
const char *pe_phone_packs_update_status(void);        /* what the last release update did */
int pe_phone_packs_old_pe1(void);                      /* an edited old pe1.txt plays instead of pe1/ */
/* Upgrade call files: every format 1 file in pe_calls to format 2 (an old pe1.txt into pe1/).
 * Returns the files looked at (-1: no folder); *upgraded how many changed. */
int pe_phone_packs_upgrade(int *upgraded);
int pe_phone_packs_write_report(void);                 /* writes pe_calls/report.txt; 1 ok */
int pe_phone_packs_open_folder(void);
/* phonecalls v2 add_file: a mod's pack file (copied), read at the next load. -1 refused (logged). */
int pe_phone_packs_add_file(const char *pack, const char *file, const char *text, const char *who);
int pe_phone_packs_pending(void);                      /* files added since the last load */                  /* the pe_calls folder in the system's file browser */
const PePhoneStore *pe_phone_packs_store(void);        /* what the files said (pools, phones...) */
/* pe_phone_service.c: a call from a file, its pool (index in the pools below, -1 general) and level */
int pe_phone_calls_add_loaded(const PePhoneCall *call, int pool, int level, int translated);
void pe_phone_calls_drop_loaded(void);                 /* forget every call and pool from a file (before a reload) */
/* The files' pools, with names (by the same index); their counters start again. */
void pe_phone_calls_set_pools(const PePhonePickPool *pools, const char *const *names, int count, int prefer, const int *boost);
int pe_phone_calls_pool_at(const char *name);          /* a pool's index, -1 none */
void pe_phone_calls_where(const PePhoneContext *x);    /* where a call is about to play (a forced one too) */
void pe_phone_calls_new_visit(void);                   /* a room change: per-visit limits start again */
/* pe_phone_mod.c: a pool's F1 switch (pool.<name>); 1 for a pool without one */
int pe_phone_switch_on(const char *pool);

/* ---- phonecalls v2 (pe_phone_v2.c) ---- */
void pe_phone_v2_publish(const char *mod_id);
int pe_phone_action_known(const char *name);           /* a mod offered this action */
void pe_phone_actions_run(const char *does);           /* run comma-separated "name [arg]" actions */

#endif
