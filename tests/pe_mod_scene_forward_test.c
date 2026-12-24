/* Fast-forward scenes (pe_qol) with the host's speed requests and scene state: when the game may
 * run fast, and that it can't stay fast. */
#ifdef NDEBUG
#undef NDEBUG /* These runtime checks must also execute in release CI builds. */
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "pe_hooks.h"
#include "pe_mod_host.h"
#include "pe_mod_menu.h"
#include "pe_mod_state.h"
#include "pe_scene.h"
#include "pe_speed.h"
#include "pe1/field_pad.h"
#include "pe1/game_state.h"
#include "pe1/textbox.h"

#define SQUARE 0x8000u

u32 g_FieldPadBits, g_FieldPadPressed;
TextboxEntry g_TextboxEntries[4];
GameStateBlock g_GameStateBlock;
int g_FieldMoveLock;
static int loaded = 1, movie, widget, *skip_button, *forward_choice;
int pe_game_loaded(void) { return loaded; }
int Draw_CheckDrawStatus(void) { return movie; }
int MenuWidget_HasActiveNodes(void) { return widget; }
void pe_mod_log(const char *mod_id, const char *fmt, ...) { (void)mod_id; (void)fmt; }
int pe_mod_state_provider(const char *name, PeModStateFn fn, void *user) { (void)name; (void)fn; (void)user; return 0; }
void pe_state_int(PeStateWriter *w, const char *key, long long value) { (void)w; (void)key; (void)value; }
void pe_state_bool(PeStateWriter *w, const char *key, int value) { (void)w; (void)key; (void)value; }
void pe_state_text(PeStateWriter *w, const char *key, const char *value) { (void)w; (void)key; (void)value; }
int pe_menu_register_choice(const char *page, const char *label, const char *description,
                            int *index, const char *const *names, unsigned count) {
    (void)page; (void)description; (void)names; (void)count;
    if (!strcmp(label, "Fast-forward scenes")) forward_choice = index;
    else skip_button = index;
    return 0;
}

/* Handlers by hook, in the order the host runs them. `mod_off` stops the mod's own, as the host does. */
static struct { int id, priority, mods; PeHookFn fn; } hooks[16];
static int hook_count, mod_off;
int pe_hook_add(int id, PeHookFn fn, void *user, int priority, const char *mod_id) {
    int at = hook_count++;
    (void)user;
    assert(hook_count <= 16);
    for (; at > 0 && hooks[at - 1].priority > priority; --at) hooks[at] = hooks[at - 1];
    hooks[at].id = id; hooks[at].priority = priority; hooks[at].fn = fn;
    hooks[at].mods = !strcmp(mod_id, "pe_qol");
    return 0;
}
static void run(int id, void *ctx) {
    int i;
    for (i = 0; i < hook_count; ++i)
        if (hooks[i].id == id && !(mod_off && hooks[i].mods)) hooks[i].fn(ctx, NULL);
}

static unsigned applied = 1, changes, label = 1;
void pe_speed_label(unsigned speed) { label = speed; }
static void changed(void) { applied = pe_speed_wanted(); ++changes; }
static unsigned frame(unsigned buttons) {
    int run_mask = 0;
    PeHookPadMap pad = {buttons, &run_mask};
    g_FieldPadPressed = 0;
    run(PE_HOOK_PAD_MAP, &pad);
    run(PE_HOOK_FRAME, NULL);
    run(PE_HOOK_TEXTBOXES, NULL);
    assert(applied == pe_speed_wanted() && label == applied);   /* the screen always says so */
    return applied;
}

void pe_dialogue_skip_register(const char *mod_id);
void pe_scene_forward_register(const char *mod_id);

int main(void) {
    static unsigned char plain[] = {0x10, 0x11, 0xF8, 0x12, 0xFF};
    static unsigned char question[] = {0x10, 0xF7, 0xFB, 0x09, 0x02, 0x13, 0xFF};
    static const unsigned blocked[] = {1, 2, 4, 0x2000};   /* pause, battle, menu, leaving */
    unsigned i;
    int other;
    pe_dialogue_skip_register("pe_qol");
    pe_scene_forward_register("pe_qol");
    pe_speed_bind(changed, 8);
    assert(skip_button && forward_choice);

    /* Off by default: a chosen skip button turns pages at normal speed, as before this option. */
    g_FieldMoveLock = 1;
    *skip_button = 1;
    assert(*forward_choice == 0 && frame(SQUARE) == 1 && changes == 0);
    /* On, but no button chosen: never fast. */
    *skip_button = 0;
    *forward_choice = 3;
    assert(frame(0xFFFFu) == 1 && changes == 0);

    /* Held in a scene: 4x at once; released: normal on that very frame. */
    *skip_button = 1;
    assert(frame(SQUARE) == 4 && frame(SQUARE) == 4 && changes == 1);
    assert(frame(0) == 1 && changes == 2);
    assert(frame(0x0800u) == 1);                  /* not the chosen button */

    /* Control back to Aya ends it with the button still down. */
    assert(frame(SQUARE) == 4);
    g_FieldMoveLock = 0;
    assert(frame(SQUARE) == 1 && pe_scene_state() == PE_SCENE_NONE);
    g_FieldMoveLock = 2;                          /* other lock bits aren't the script's */
    assert(frame(SQUARE) == 1);
    g_FieldMoveLock = 1;

    /* Pause, battle, menu, room change, menu widgets, movies, no game. */
    for (i = 0; i < sizeof blocked / sizeof blocked[0]; ++i) {
        assert(frame(SQUARE) == 4);
        g_GameStateFlags = blocked[i];
        assert(frame(SQUARE) == 1 && pe_scene_state() == PE_SCENE_NONE);
        g_GameStateFlags = 0;
    }
    widget = 1; assert(frame(SQUARE) == 1); widget = 0;
    movie = 1; assert(frame(SQUARE) == 1 && pe_scene_state() == PE_SCENE_MOVIE); movie = 0;
    loaded = 0; assert(frame(SQUARE) == 1); loaded = 1;

    /* Pages stay fast and are turned; a question is normal speed and never pressed. */
    g_TextboxEntries[0].state = 2; g_TextboxEntries[0].message = plain;
    assert(frame(SQUARE) == 4 && frame(SQUARE) == 4 && frame(SQUARE) == 4);
    assert(pe_dialogue_state() == PE_DIALOGUE_PAGE);
    g_TextboxEntries[1].state = 1; g_TextboxEntries[1].message = question;   /* still opening */
    for (i = 0; i < 30; ++i) assert(frame(SQUARE) == 1 && !g_FieldPadPressed);
    assert(pe_scene_state() == PE_SCENE_ASKING);
    memset(g_TextboxEntries, 0, sizeof g_TextboxEntries);

    /* A script reading the pad (elevator, keypad): normal until it has stopped for a while. */
    assert(frame(SQUARE) == 4);
    for (i = 0; i < 20; ++i) {
        PeHookScriptPad poll = {0, 0x10, 0};
        run(PE_HOOK_SCRIPT_PAD, &poll);
        assert(!poll.state);
        assert(frame(SQUARE) == 1 && frame(SQUARE) == 1 && frame(SQUARE) == 1);
    }
    for (i = 0; i < 40; ++i) frame(SQUARE);
    assert(applied == 4);

    /* The scene ends, or the mod stops running, while fast: it doesn't stay fast. */
    run(PE_HOOK_SCENE_END, NULL);
    assert(applied == 1 && label == 1);
    assert(frame(SQUARE) == 4);
    mod_off = 1;
    frame(SQUARE);
    assert(frame(SQUARE) == 1);
    mod_off = 0;

    /* A modal panel clears requests without a call; the next frame asks again. */
    assert(frame(SQUARE) == 4);
    i = changes; pe_speed_clear();
    assert(changes == i && pe_speed_wanted() == 1);
    assert(frame(SQUARE) == 4 && changes == i + 1);

    /* Another feature's request: the highest wins, cut to what the host can do. */
    other = pe_speed_open("other");
    pe_speed_want(other, 2); assert(applied == 4);
    pe_speed_want(other, 50); assert(applied == 8);
    pe_speed_want(other, 0); assert(applied == 4);
    pe_speed_want(-1, 8); pe_speed_want(99, 8); assert(applied == 4);

    /* Off, and a damaged setting: page turning alone. */
    *forward_choice = 0; assert(frame(SQUARE) == 1);
    *forward_choice = 99; assert(frame(SQUARE) == 1);
    *forward_choice = 5; assert(frame(SQUARE) == 8);

    assert(pe_speed_open(NULL) == -1);
    while (pe_speed_open("more") >= 0) {}
    puts("scene forward passed");
    return 0;
}
