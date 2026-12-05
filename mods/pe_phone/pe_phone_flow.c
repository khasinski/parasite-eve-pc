/* After a save-point interaction: "Stay on the line?" and the call, page by page.
 *
 * Game-agnostic: every interaction with the host game (field lock, dialogue box, pad, font,
 * save-point spotter, phone sounds, character pose) goes through the active PePhoneGame adapter
 * registered in pe_phone_game.c. */
#include <stdio.h>
#include <string.h>

#include "pe_mod_host.h"
#include "pe_phone.h"

#define PE_ASK_FREE 8   /* settled frames after the save before asking */

enum { ST_IDLE, ST_ASK, ST_CALL };

static int s_state = ST_IDLE;
static int s_token = -1;
static int s_wait;
static int s_force;                    /* debug: PE_PHONE_ASK or PE_PHONE_ALWAYS whatever the setting, or -1 */
static char s_force_key[64];           /* debug: play this call ("" picks as usual) */
static PePhoneSpot s_spot;
static PePhoneSpot s_offer;            /* offer_spot: waiting for the field to settle */
static int s_offered;
static const PePhoneGame *s_game;      /* the adapter of the call's game */
static const PePhoneCall *s_call;
static int s_page, s_hung_up, s_checked, s_save_left;
static int s_ev_start = -1, s_ev_end = -1, s_ev_ended = -1;
static PePhoneScript s_script;

static int pe_busy(void) { return s_state == ST_ASK || s_state == ST_CALL; }

static const PePhoneGame *pe_host(void) { return pe_phone_game(NULL); }
static const PePhoneGame *pe_adapter(void) { return s_game ? s_game : pe_host(); }

static void pe_to_idle(void) {
    s_state = ST_IDLE;
    s_wait = 0;
    s_force = -1;
    s_force_key[0] = 0;
    s_call = NULL;
    s_save_left = 0;
    pe_host()->spot_quiet(0);
}

/* ended: as v1, the call counts and "phone.call_end" goes out; a reset (room change, load) only
 * says "phone.call_ended", cut short. */
static void pe_announce_end(int finished, const char *how, int ended) {
    PePhoneCallEnded e;
    memset(&e, 0, sizeof e);
    e.struct_size = (uint32_t)sizeof e;
    e.call = s_call;
    e.finished = finished;
    e.how = how;
    e.game = s_spot.game;
    e.room = s_spot.room_name;
    if (ended) {
        pe_phone_calls_ended(s_call, finished);
        pe_event_emit(s_ev_end, (void *)s_call);          /* v1: ctx the call, finished or not */
    }
    pe_event_emit(s_ev_ended, &e);
}

static void pe_reset(const char *why) {
    const PePhoneGame *g = pe_adapter();
    if (pe_busy()) pe_mod_log(PE_PHONE_MOD_ID, "call ended: %s", why);
    if (s_state == ST_CALL && s_call) pe_announce_end(0, why, 0);   /* cut short, not counted (as v1) */
    g->sound_stop();
    g->forget();
    g->box_forget();
    pe_to_idle();
}

/* finished: the call was heard to its last box */
static void pe_end(const char *how, int finished) {
    const PePhoneGame *g = pe_adapter();
    g->box_close();
    g->release();                                         /* No, or a box gone: hang up now */
    g->unlock_field();
    if (s_state == ST_CALL && s_call) pe_announce_end(finished, how, 1);
    pe_log("phone_call", "end=%s key=%s finished=%d", how, s_call ? s_call->key : "-", finished);
    pe_to_idle();
}

static int pe_is_radio(void) { return s_call && s_call->medium && !strcmp(s_call->medium, "radio"); }

static int pe_show_page(int index) {
    const PePhonePage *p = &s_script.pages[index];
    const PePhoneGame *g = pe_adapter();
    const int radio = pe_is_radio();
    s_page = index;
    if (index == 0) {
        if (!radio) g->sound(PE_PHONE_SOUND_DIAL, &s_spot, g->held());
    } else if (index == s_script.click) {                 /* put the phone down */
        const int held = g->held();
        g->release();
        if (!radio) g->sound(PE_PHONE_SOUND_HANG_UP, &s_spot, held);
    } else g->sound_stop();                               /* picked up: no more ringing */
    return g->box_show(p->text, p->style, p->lines, p->width);
}

static int pe_show_question(void) {
    return pe_adapter()->box_show_question("Stay on the line?", "No", "Yes");
}

static void pe_start_call_with(const PePhoneCall *picked) {
    const PePhoneGame *g = pe_adapter();
    PePhoneContext x;
    x.room = s_spot.room;
    x.story = s_spot.story;
    x.day = s_spot.day;
    x.tone_mask = pe_phone_tone_mask();
    pe_phone_calls_where(&x);                             /* the pools count a forced call here too */
    s_call = picked ? picked : (s_force_key[0] ? pe_phone_calls()->find(s_force_key) : pe_phone_calls_pick_in(&x, s_spot.game));
    pe_phone_script_build_ex(&s_script, s_call, g->font_advance, g->encode_active);
    s_hung_up = 0;
    if (!pe_show_page(0)) { pe_end("no box free", 0); return; }
    s_state = ST_CALL;
    if (s_call) pe_event_emit(s_ev_start, (void *)s_call);
    pe_log("phone_call", "key=%s game=%s room=%s story=0x%X day=%d boxes=%d", s_call ? s_call->key : "-",
           s_spot.game, s_spot.room_name, x.story, x.day, s_script.count);
}

static void pe_start_call(void) { pe_start_call_with(NULL); }

static void pe_begin(void) {
    const int mode = s_force >= 0 ? s_force : pe_phone_mode();
    const PePhonePoint *pt = pe_phone_point_at(s_spot.game, s_spot.room);
    const PePhoneGame *g;
    pe_host()->spot_clear();
    s_offered = 0;
    s_game = g = pe_phone_game(s_spot.game);
    if (mode == PE_PHONE_OFF || !g->player_ready()) { g->release(); pe_to_idle(); return; }
    s_save_left = pt && pt->per_save > 1 ? pt->per_save : 1;
    pe_host()->spot_quiet(1);
    if (!g->held()) {                                     /* held: the phone's own lock holds the player */
        g->lock_field();
        g->pose(&s_spot);                                 /* a phone that let go: put pose on again */
    }
    if (mode == PE_PHONE_ALWAYS) { pe_start_call(); return; }
    {
        /* ask = no on a gameplay call skips "Stay on the line?" (Off still wins above) */
        PePhoneContext x;
        const PePhoneCall *peek;
        x.room = s_spot.room; x.story = s_spot.story; x.day = s_spot.day; x.tone_mask = pe_phone_tone_mask();
        peek = s_force_key[0] ? pe_phone_calls()->find(s_force_key) : pe_phone_calls_pick_in(&x, s_spot.game);
        if (peek && peek->kind == PE_CALL_KIND_GAMEPLAY && peek->ask_no) {
            pe_start_call_with(peek);
            return;
        }
    }
    if (!pe_show_question()) { pe_end("no box free", 0); return; }
    s_state = ST_ASK;
}

static void pe_step_ask(void) {
    const PePhoneGame *g = pe_adapter();
    const uint32_t pressed = g->pad_pressed();
    if (!g->box_question_open()) { pe_end("question closed", 0); return; }
    if (pressed & PE_PHONE_PAD_CROSS) {
        const int yes = g->box_choice() == 1;
        g->box_close();
        if (yes) pe_start_call();
        else pe_end("no", 0);
    } else if (pressed & PE_PHONE_PAD_CIRCLE) {
        pe_end("no", 0);
    }
}

static void pe_step_call(void) {
    const PePhoneGame *g = pe_adapter();
    const uint32_t pressed = g->pad_pressed();
    if (!g->box_open()) { pe_end("box closed", 0); return; }
    if (pressed & PE_PHONE_PAD_CROSS) {
        if (s_page + 1 < s_script.count) {
            if (!pe_show_page(s_page + 1)) pe_end("no box free", 0);
        } else if (!s_hung_up && s_save_left > 1 && !s_force_key[0]) {
            /* point allows more than one message per save: finish this one and pick the next */
            PePhoneContext x;
            const PePhoneCall *next;
            g->box_close();
            if (s_call) pe_announce_end(1, "done", 1);
            pe_log("phone_call", "end=done key=%s finished=1", s_call ? s_call->key : "-");
            --s_save_left;
            x.room = s_spot.room; x.story = s_spot.story; x.day = s_spot.day; x.tone_mask = pe_phone_tone_mask();
            next = pe_phone_calls_pick_in(&x, s_spot.game);
            if (next) { pe_start_call_with(next); return; }
            g->release();
            g->unlock_field();
            pe_to_idle();
        } else {
            pe_end(s_hung_up ? "hung up" : "done", !s_hung_up);
        }
    } else if ((pressed & PE_PHONE_PAD_CIRCLE) && s_page < s_script.click) {
        s_hung_up = 1;
        if (!pe_show_page(s_script.click)) pe_end("no box free", 0);
    }
}

/* Right after the pad is read, before any field logic: while our boxes are up, the pad is ours. */
static int pe_on_frame(void *ctx, void *user) {
    (void)ctx;
    (void)user;
    if (pe_busy()) pe_adapter()->pad_take();
    return 0;
}

/* Every frame, before the boxes draw (after the field logic). */
static int pe_on_textboxes(void *ctx, void *user) {
    const PePhoneGame *host = pe_host();
    int token;
    (void)ctx;
    (void)user;
    if (!host->game_loaded()) return 0;
    token = host->scene_token();
    if (token != s_token) { s_token = token; pe_reset("room changed"); s_offered = 0; pe_phone_calls_new_visit(); }
    pe_adapter()->sound_tick();
    if (pe_busy()) pe_adapter()->hold_tick();
    if (pe_phone_packs_pending() && !pe_busy()) (void)pe_phone_packs_load();   /* packs mods added at their init */
    if (!s_checked && host->font_ready() && !pe_busy()) {
        s_checked = 1;
        (void)pe_phone_flow_check_calls();
    }
    switch (s_state) {
    case ST_ASK: pe_step_ask(); break;
    case ST_CALL: pe_step_call(); break;
    default: {
        const int settled = host->settled();
        const int ready = host->held() ? host->ready_while_held() : settled;
        int waiting;
        host->spot_tick(settled);
        waiting = host->spot_ready(&s_spot);
        if (!waiting && s_offered) {                      /* another game's or mod's save point */
            s_spot = s_offer;
            waiting = pe_phone_game(s_offer.game)->settled();
            if (!waiting) { s_wait = 0; break; }
        }
        if (waiting && ready) { if (++s_wait >= PE_ASK_FREE) pe_begin(); }
        else s_wait = 0;
        break;
    }
    }
    pe_adapter()->pad_give(s_state == ST_ASK);            /* the field logic has run: hand the pad back */
    return 0;
}

static int pe_on_reset(void *ctx, void *user) {
    (void)ctx;
    (void)user;
    pe_reset("save loaded or new game");
    return 0;
}

static void pe_check_log(void *user, const char *file, int line, const char *what) {
    (void)user;
    pe_mod_log(PE_PHONE_MOD_ID, "%s line %d: %s", file ? file : "?", line, what);
}

int pe_phone_flow_check_calls(void) {
    const PePhoneGame *host = pe_host();
    int bad = 0, i, n = pe_phone_calls_count();
    if (!host->font_ready()) return -1;
    if (pe_busy()) return -1;                             /* s_script is showing */
    for (i = 0; i < n; ++i) {
        const PePhoneCall *c = pe_phone_call_at(i);
        int wide, ran;
        pe_phone_script_build_ex(&s_script, c, host->font_advance, host->encode_active);
        if (pe_phone_script_problems(&s_script, c, &wide, &ran)) {
            ++bad;
            pe_mod_log(PE_PHONE_MOD_ID, "call %s: %d box(es) too wide, %d line(s) ran on into another box", c->key, wide, ran);
        }
    }
    bad += pe_phone_check_store(pe_phone_packs_store(), pe_phone_condition_known, pe_phone_action_known, pe_check_log, NULL);
    s_script.count = 0;
    pe_mod_log(PE_PHONE_MOD_ID, "checked %d calls: %d need a look", n, bad);
    return bad;
}

void pe_phone_flow_debug(int mode, const char *key) {
    const PePhoneGame *host = pe_host();
    if (!host->game_loaded()) { pe_toast("Phone: only in a game"); return; }
    if (pe_busy()) return;
    host->spot_inject();
    s_force = mode;
    snprintf(s_force_key, sizeof s_force_key, "%s", key ? key : "");
    s_wait = 0;
}

int pe_phone_flow_busy(void) { return pe_busy(); }

int pe_phone_flow_offer(const PePhoneSpot *spot) {
    if (!spot || pe_busy() || pe_phone_mode() == PE_PHONE_OFF || !pe_host()->game_loaded()) return -1;
    s_offer = *spot;
    s_offered = 1;
    s_wait = 0;
    pe_log("phone", "offered game=%s room=%s story=0x%X day=%d", spot->game, spot->room_name, spot->story, spot->day);
    return 0;
}

void pe_phone_flow_register(const char *mod_id) {
    s_force = -1;
    s_ev_start = pe_event_id("phone.call_start");
    s_ev_end = pe_event_id("phone.call_end");
    s_ev_ended = pe_event_id("phone.call_ended");
    pe_hook_add(PE_HOOK_FRAME, pe_on_frame, NULL, PE_PRIORITY_LATE, mod_id);   /* after other mods read the pad */
    pe_hook_add(PE_HOOK_TEXTBOXES, pe_on_textboxes, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_SAVE_READ, pe_on_reset, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_NEW_GAME, pe_on_reset, NULL, PE_PRIORITY_NORMAL, mod_id);
}
