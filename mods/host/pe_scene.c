/* The field's scripted scenes and dialogue boxes, for mods (pe_scene.h). */
#include <stddef.h>
#include <stdint.h>
#include "pe_hooks.h"
#include "pe_game.h"
#include "pe_mod_host.h"
#include "pe_scene.h"
#include "pe1/boot.h"
#include "pe1/game_state.h"
#include "pe1/menu_widget.h"
#include "pe1/textbox.h"

#define PE_SCENE_SCAN       1024      /* page bytes looked at for a choice before giving up */
#define PE_SCENE_BOX_CHOICE 0x200000  /* the box drew its choices */
#define PE_SCENE_PAUSED     0x0001u   /* g_GameStateFlags */
#define PE_SCENE_BATTLE     0x0002u
#define PE_SCENE_MENU       0x0004u
#define PE_SCENE_LEAVING    0x2000u   /* a room change or the end of the scene */
#define PE_SCENE_HELD       1         /* g_FieldMoveLock: the script took Aya's controls */
/* Scripts that read the pad sleep 3 to 6 frames between polls. */
#define PE_SCENE_PAD_FRAMES 30

static int s_watching, s_pad_frames;

/* 1 when the page box->message points at may ask a question (or can't be read to its end). */
static int pe_page_asks(const TextboxEntry *box) {
    const uint8_t *at = box->message;
    unsigned i;
    if (box->control.flags & PE_SCENE_BOX_CHOICE) return 1;
    if (!at) return 1;
    for (i = 0; i + 1 < PE_SCENE_SCAN; ++i) {
        uint8_t c = at[i];
        if (c == 0xF8 || c == 0xF9 || c == 0xFF) return 0;
        if (c == 0xFB && at[i + 1] == 9) return 1;
    }
    return 1;
}

PeDialogueState pe_dialogue_state(void) {
    PeDialogueState state = PE_DIALOGUE_NONE;
    unsigned i;
    for (i = 0; i < 4; ++i) {
        const TextboxEntry *box = &g_TextboxEntries[i];
        if (!box->state) continue;
        if (pe_page_asks(box)) return PE_DIALOGUE_QUESTION;
        if (box->state != 2) state = PE_DIALOGUE_OPENING;
        else if (state == PE_DIALOGUE_NONE) state = PE_DIALOGUE_PAGE;
    }
    return state;
}

static int pe_scene_on_frame(void *ctx, void *user) {
    (void)ctx; (void)user;
    if (s_pad_frames > 0) --s_pad_frames;
    return 0;
}

static int pe_scene_on_script_pad(void *ctx, void *user) {
    (void)ctx; (void)user;
    s_pad_frames = PE_SCENE_PAD_FRAMES;
    return 0;   /* only watching: the poll goes on */
}

int pe_scene_watch(void) {
    if (s_watching) return 0;
    if (pe_hook_add(PE_HOOK_FRAME, pe_scene_on_frame, NULL, PE_PRIORITY_EARLY, "scene") ||
        pe_hook_add(PE_HOOK_SCRIPT_PAD, pe_scene_on_script_pad, NULL, PE_PRIORITY_EARLY, "scene"))
        return -1;
    s_watching = 1;
    return 0;
}

PeSceneState pe_scene_state(void) {
    if (!pe_game_loaded()) return PE_SCENE_NONE;
    if (Draw_CheckDrawStatus() != 0) return PE_SCENE_MOVIE;
    if (g_GameStateFlags & (PE_SCENE_PAUSED | PE_SCENE_BATTLE | PE_SCENE_MENU | PE_SCENE_LEAVING)) return PE_SCENE_NONE;
    if (MenuWidget_HasActiveNodes() || !(g_FieldMoveLock & PE_SCENE_HELD)) return PE_SCENE_NONE;
    if (s_pad_frames > 0 || pe_dialogue_state() == PE_DIALOGUE_QUESTION) return PE_SCENE_ASKING;
    return PE_SCENE_PLAYING;
}
