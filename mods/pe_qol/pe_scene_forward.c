/* Fast-forward scenes: while the Hold to skip dialogue button is held, the scripted scene around the
 * dialogue runs faster too (walks, camera moves, the pauses between lines). Nothing is left out: the
 * game runs every frame of the scene, only sooner, so its items, flags and positions are the ones
 * watching it gives. It is back to normal speed for a question, a script that reads the pad, a
 * movie, a battle, a menu, and as soon as Aya can move. */
#include <stddef.h>
#include "pe_hooks.h"
#include "pe_mod_host.h"
#include "pe_mod_menu.h"
#include "pe_mod_state.h"
#include "pe_pages.h"
#include "pe_scene.h"
#include "pe_skip.h"
#include "pe_speed.h"

static int s_choice;   /* Off: it shortens real time but not the game's own clock, which matters in speedruns */
static const char *const s_names[] = { "Off", "2x", "3x", "4x", "6x", "8x" };
static const unsigned s_factors[] = { 1, 2, 3, 4, 6, 8 };
static int s_speed = -1;

static unsigned pe_forward_factor(void) {
    const int count = (int)(sizeof s_factors / sizeof s_factors[0]);
    if (s_choice <= 0 || s_choice >= count || !pe_skip_held()) return 1;
    return pe_scene_state() == PE_SCENE_PLAYING ? s_factors[s_choice] : 1;
}

static int pe_forward_on_frame(void *ctx, void *user) {
    (void)ctx; (void)user;
    pe_speed_want(s_speed, pe_forward_factor());
    return 0;
}

static void pe_forward_state(PeStateWriter *w, void *user) {
    static const char *const scenes[] = { "none", "playing", "asking", "movie" };
    (void)user;
    pe_state_bool(w, "held", pe_skip_held());
    pe_state_text(w, "scene", scenes[pe_scene_state()]);
    pe_state_int(w, "speed", pe_speed_wanted());
}

void pe_scene_forward_register(const char *mod_id) {
    s_speed = pe_speed_open("scene forward");
    if (s_speed < 0 || pe_scene_watch()) {
        pe_mod_log(mod_id, "Fast-forward scenes unavailable: no room for its handlers");
        return;
    }
    pe_menu_register_choice(PE_PAGE_MOVEMENT, "Fast-forward scenes",
        "Holding the skip dialogue button also speeds up the scene. Shown on screen. Off for speedruns.",
        &s_choice, s_names, sizeof s_names / sizeof s_names[0]);
    pe_hook_add(PE_HOOK_FRAME, pe_forward_on_frame, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_mod_state_provider("scene_forward", pe_forward_state, NULL);
}
