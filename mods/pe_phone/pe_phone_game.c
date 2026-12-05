/* Game adapter registry (the design's 10.3): what a call needs from the game it plays in.
 *
 * Game-agnostic: the active game (pe1, pe2, ...) registers its adapter at mod init via
 * pe_phone_game_register_builtin() -> pe_phone_game_register(). Another game that offers a spot
 * through phonecalls v2 (offer_spot) without its own adapter gets the plain fallback, which reuses
 * the host game's dialogue box/pad/font with no phone sounds and no character pose. */
#include <stddef.h>
#include <string.h>

#include "pe_phone.h"

#define PE_PHONE_MAX_GAMES 8

static const PePhoneGame *s_games[PE_PHONE_MAX_GAMES];
static int s_game_count;

static void plain_init(const char *mod_id) { (void)mod_id; }
static int plain_zero(void) { return 0; }
static int plain_adv(uint8_t g) { (void)g; return 12; }
static int plain_encode(uint8_t *out, int cap, const char *s) { return pe_phone_encode(out, cap, s); }
static int plain_show(const uint8_t *t, int st, int l, int w) { (void)t; (void)st; (void)l; (void)w; return 0; }
static int plain_show_q(const char *p, const char *n, const char *y) { (void)p; (void)n; (void)y; return 0; }
static void plain_spot_here(PePhoneSpot *out) { if (out) memset(out, 0, sizeof *out); }
static void plain_spot_tick(int settled) { (void)settled; }
static int plain_spot_ready(PePhoneSpot *out) { (void)out; return 0; }
static void plain_spot_quiet(int on) { (void)on; }
static void plain_spot_status(char *out, unsigned size) { if (out && size) out[0] = 0; }
static uint32_t plain_pad(void) { return 0; }
static void plain_pad_give(int cursor) { (void)cursor; }
static void plain_sound(int cue, const PePhoneSpot *spot, int on_phone) { (void)cue; (void)spot; (void)on_phone; }
static void plain_pose(const PePhoneSpot *spot) { (void)spot; }
static void plain_none(void) {}
static int plain_cond(const char *name, int *holds, int *known) { (void)name; (void)holds; (void)known; return 0; }

static PePhoneGame s_plain = {
    "plain",
    plain_init,
    plain_zero,
    plain_zero,
    plain_zero,
    plain_zero,
    plain_zero,
    plain_spot_here,
    plain_spot_tick,
    plain_spot_ready,
    plain_none,
    plain_spot_quiet,
    plain_none,
    plain_spot_status,
    plain_zero,
    plain_adv,
    plain_encode,
    plain_show,
    plain_show_q,
    plain_zero,
    plain_zero,
    plain_zero,
    plain_none,
    plain_none,
    plain_none,
    plain_none,
    plain_none,
    plain_pad,
    plain_pad_give,
    plain_sound,
    plain_none,
    plain_none,
    plain_zero,
    plain_none,
    plain_pose,
    plain_none,
    plain_none,
    plain_cond,
};

static void pe_sync_plain(const PePhoneGame *host) {
    if (!host) return;
    if (host->game_loaded) s_plain.game_loaded = host->game_loaded;
    if (host->scene_token) s_plain.scene_token = host->scene_token;
    if (host->player_ready) s_plain.player_ready = host->player_ready;
    if (host->settled) s_plain.settled = host->settled;
    if (host->ready_while_held) s_plain.ready_while_held = host->ready_while_held;
    if (host->font_ready) s_plain.font_ready = host->font_ready;
    if (host->font_advance) s_plain.font_advance = host->font_advance;
    if (host->encode_active) s_plain.encode_active = host->encode_active;
    if (host->box_show) s_plain.box_show = host->box_show;
    if (host->box_show_question) s_plain.box_show_question = host->box_show_question;
    if (host->box_question_open) s_plain.box_question_open = host->box_question_open;
    if (host->box_open) s_plain.box_open = host->box_open;
    if (host->box_choice) s_plain.box_choice = host->box_choice;
    if (host->box_close) s_plain.box_close = host->box_close;
    if (host->box_forget) s_plain.box_forget = host->box_forget;
    if (host->lock_field) s_plain.lock_field = host->lock_field;
    if (host->unlock_field) s_plain.unlock_field = host->unlock_field;
    if (host->pad_take) s_plain.pad_take = host->pad_take;
    if (host->pad_pressed) s_plain.pad_pressed = host->pad_pressed;
    if (host->pad_give) s_plain.pad_give = host->pad_give;
}

void pe_phone_game_register(const PePhoneGame *game) {
    int i;
    if (!game || !game->id || !*game->id) return;
    for (i = 0; i < s_game_count; ++i) {
        if (!strcmp(s_games[i]->id, game->id)) {
            s_games[i] = game;
            if (i == 0) pe_sync_plain(game);
            return;
        }
    }
    if (s_game_count >= PE_PHONE_MAX_GAMES) return;
    s_games[s_game_count++] = game;
    if (s_game_count == 1) {
        pe_phone_set_default_game(game->id);
        pe_sync_plain(game);
    }
}

const PePhoneGame *pe_phone_game(const char *id) {
    int i;
    if (!id || !*id) return s_game_count ? s_games[0] : &s_plain;
    for (i = 0; i < s_game_count; ++i)
        if (!strcmp(s_games[i]->id, id)) return s_games[i];
    return &s_plain;
}
