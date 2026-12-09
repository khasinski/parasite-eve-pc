#ifndef PE_RE_TITLE_H
#define PE_RE_TITLE_H

#include <stdint.h>
#include "re_host.h"

enum {
    RE_TITLE_W = 320,
    RE_TITLE_H = 240,
    RE_TITLE_BAR_Y = 218,
    RE_TITLE_BAR_H = 22,
    RE_TITLE_MAX_GAMES = 8,
    RE_TITLE_MAX_SCENARIOS = 4,

    RE_TITLE_TRANS_DEPART_MS = 230,
    RE_TITLE_TRANS_SWAP_MS   = 400,
    RE_TITLE_TRANS_TOTAL_MS  = 830,
    RE_TITLE_BROWSE_TIMEOUT_MS = 3500,
    RE_TITLE_IDLE_ATTRACT_MS = 30000
};

typedef enum ReTitleState {
    RE_TITLE_STATE_NATIVE = 0,
    RE_TITLE_STATE_BROWSE_SWITCHER,
    RE_TITLE_STATE_TRANSITION,
    RE_TITLE_STATE_RE_MENU,
    RE_TITLE_STATE_RE_SUBMENU,
    RE_TITLE_STATE_RE_ATTRACT
} ReTitleState;

typedef enum ReTitleAction {
    RE_TITLE_ACT_NONE = 0,
    RE_TITLE_ACT_NEW_GAME,
    RE_TITLE_ACT_CONTINUE,
    RE_TITLE_ACT_LOAD_CARD
} ReTitleAction;

typedef struct ReTitleGameDesc {
    const char *id;            /* "pe1", "re2", "re1", "re3" */
    const char *label;         /* "PARASITE EVE", "RESIDENT EVIL 2" */
    const char *title_bgm;     /* e.g. "re2:music/main00", NULL for the host game */
    const char *title_bg_pic;  /* optional native 320x240 TIM background (e.g. "re2:title/bg") */
    const char *title_ui_pic;  /* optional native TIM logo/menu sheet (e.g. "re2:title/ui") */
    const char *backdrop_mov;  /* e.g. "re2:movie/titlel" */
    const char *backdrop_alt;  /* e.g. "re2:movie/titlec" */
    const char *attract_mov;   /* e.g. "re2:movie/titlel" */
    const char *attract_alt;   /* e.g. "re2:movie/titlec" */
    const char *sfx_move;      /* optional imported UI move SFX */
    const char *sfx_confirm;   /* optional imported UI confirm SFX */
    const char *sfx_cancel;    /* optional imported UI cancel SFX */
    const char *theme_primary; /* optional label for primary backdrop (e.g. "LEON") */
    const char *theme_alt;     /* optional label for alt backdrop (e.g. "CLAIRE") */
    const char *scenarios[RE_TITLE_MAX_SCENARIOS]; /* optional new-game submenu entries */
    int scenario_count;        /* 0: New Game launches scenario 0 directly */
    unsigned backdrop_frame;   /* keyframe index to decode for backdrop */
    uint8_t accent[3];         /* RGB accent color */
    int playable;              /* 1 if playable now, 0 if intro-only */
} ReTitleGameDesc;

typedef struct ReTitleResumeInfo {
    int has_continue;
    char continue_hint[64];
} ReTitleResumeInfo;

typedef struct PeReTitle {
    ReTitleGameDesc games[RE_TITLE_MAX_GAMES];
    int game_count;
    int active_game;       /* index in games[], 0 = the host game */
    int browse_game;       /* highlighted game while browsing switcher */
    int target_game;       /* destination during transition */
    int trans_dir;         /* +1 left-to-right, -1 right-to-left */
    int return_to_re;      /* remembers last RE slot across Return-to-Title */

    ReTitleState state;
    unsigned prev_buttons;
    unsigned wait_release_mask;
    unsigned browse_ms;
    unsigned trans_ms;
    int trans_swapped;
    unsigned idle_ms;
    unsigned anim_ms;
    uint32_t intro_seen_mask; /* bit i = 1 once game i's first-visit intro has played/skipped this session */
    int attract_toggle;
    int backdrop_alt;

    int menu_cursor;       /* 0=New Game, 1=Continue, 2=Load Game, 3=Watch Intro */
    int sub_cursor;        /* 0..scenario_count-1 = scenario, scenario_count = Back */
    ReTitleAction pending_action;
    const char *pending_game_id;
    int pending_scenario;
    ReTitleResumeInfo resume;

    int native_snap_valid;
    int re_backdrop_valid;
    int re_backdrop_game;
    int re_backdrop_alt;
    int music_active;
    int native_bar_dirty;

    uint8_t *native_snap;  /* 320*240*3 RGB24 snapshot of the host's native title */
    uint8_t *re_backdrop;  /* 320*240*3 RGB24 decoded backdrop for active RE game */
    uint8_t *frame_buf;    /* 320*240*3 RGB24 scratch composite buffer */
    uint8_t *ui_pal0;      /* optional decoded native UI sheet (palette 0 = silver) */
    uint8_t *ui_pal1;      /* optional decoded native UI sheet (palette 1 = crimson/logo) */
    unsigned ui_w, ui_h;
    int ui_game;
    ReHostGame host_game;  /* channel 0: the host game (pe_re_title_set_host_game) */
} PeReTitle;

void pe_re_title_init(PeReTitle *t);
void pe_re_title_shutdown(PeReTitle *t);
/* The host game's channel (NULL: a plain "host game" entry). Takes effect at the next clear_games. */
void pe_re_title_set_host_game(PeReTitle *t, const ReHostGame *game);
/* Modular game registration: clear resets to the host game only; add_game/add_known append imported games. */
void pe_re_title_clear_games(PeReTitle *t);
int pe_re_title_add_game(PeReTitle *t, const ReTitleGameDesc *desc);
int pe_re_title_add_known(PeReTitle *t, const char *game_id, int playable);
void pe_re_title_set_resume(PeReTitle *t, const ReTitleResumeInfo *info);
void pe_re_title_remember_return(PeReTitle *t, int game_index);
void pe_re_title_remember_game_id(PeReTitle *t, const char *game_id);

/* Advance the title state machine on stage 0/1/2 events. */
void pe_re_title_event(PeReTitle *t, const ReHost *host, ReHostTitleEvent *ev);

/* Consume a launched action (returns RE_TITLE_ACT_NONE if none pending).
 * When non-NULL, out_game_id and out_scenario receive the chosen game id and scenario index. */
ReTitleAction pe_re_title_take_action(PeReTitle *t, const char **out_game_id, int *out_scenario);

#endif
