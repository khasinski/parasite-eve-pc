/* Hold to skip dialogue (issue 246). A dialogue box shows its whole page at once and waits for
 * the action button (Cross) to turn the page or close; holding the chosen button presses it for
 * the player every few frames, as mashing Cross would. It never answers a question: a page that
 * shows choices (its FB 09 command) is left for the player, and so is every box on screen with
 * it. Off by default. */
#include <stddef.h>
#include "pe_hooks.h"
#include "pe_game.h"
#include "pe_mod_host.h"
#include "pe_mod_menu.h"
#include "pe_pages.h"
#include "pe_scene.h"
#include "pe_skip.h"
#include "pe1/field_pad.h"

#define PE_SKIP_ACTION   0x100u   /* the cooked field action edge the boxes read (Cross) */
#define PE_SKIP_INTERVAL 3        /* frames between presses: each page is drawn before the next */

static int s_button;
static unsigned s_held, s_ticks;
static const char *const s_button_names[] = { "Off", "Square", "R1", "L1" };
/* The decoded PS1 pad bits PE_HOOK_PAD_MAP reports (Cross and Circle already swapped). */
static const unsigned s_button_bits[] = { 0, 0x8000u, 0x0800u, 0x0400u };

static int pe_skip_on_pad_map(void *ctx, void *user) {
    const PeHookPadMap *pad = ctx;
    (void)user;
    s_held = pad ? pad->buttons : 0;
    return 0;
}

int pe_skip_held(void) {
    const int count = (int)(sizeof s_button_bits / sizeof s_button_bits[0]);
    return s_button > 0 && s_button < count && (s_held & s_button_bits[s_button]) != 0;
}

static int pe_skip_on_textboxes(void *ctx, void *user) {
    (void)ctx; (void)user;
    if (!pe_skip_held() || !pe_game_loaded() || pe_dialogue_state() != PE_DIALOGUE_PAGE) {
        s_ticks = 0;
        return 0;
    }
    if (++s_ticks >= PE_SKIP_INTERVAL) {
        g_FieldPadPressed |= PE_SKIP_ACTION;
        s_ticks = 0;
    }
    return 0;
}

void pe_dialogue_skip_register(const char *mod_id) {
    pe_menu_register_choice(PE_PAGE_MOVEMENT, "Hold to skip dialogue",
        "Hold this button to turn dialogue pages quickly. Questions still wait for you.",
        &s_button, s_button_names, sizeof s_button_names / sizeof s_button_names[0]);
    pe_hook_add(PE_HOOK_PAD_MAP, pe_skip_on_pad_map, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_TEXTBOXES, pe_skip_on_textboxes, NULL, PE_PRIORITY_LATE, mod_id);
}
