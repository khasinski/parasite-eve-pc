/* Modular Cut-Content Restoration Framework (owned by pe_qol).
 *
 * Adding a new cut-content restoration (e.g. cut rooms, cut dialogue, cut encounters):
 *   1. Create mods/pe_qol/restored/<feature>/ implementing a `PeRestoredModule`.
 *   2. Reuse the shared primitives below (atomic script patcher, 15-bit POLY_FT4 visual door,
 *      examine hotspots, native PE1 textbox, and room transfer).
 *   3. Register the module in pe_restored.c — CMake picks up new .c files automatically, and
 *      the framework provides its F1 toggle, PE_JAPAN guard, and pe_mod_state namespace. */
#ifndef PE_RESTORED_H
#define PE_RESTORED_H

#include <stddef.h>
#include <stdint.h>

#define PE_RESTORED_PAGE "Restored"
#define PE_RESTORED_MAX_MODULES 16
/* Exact PE1 g_FieldPadPressed bitmasks (matching pe_phone.h & src/main/draw/textbox.c) */
#define PE_RESTORED_BTN_CROSS    0x0100u
#define PE_RESTORED_BTN_CIRCLE   0x0400u
#define PE_RESTORED_BTN_TRIANGLE 0x0800u
#define PE_RESTORED_BTN_UP       0x0008u
#define PE_RESTORED_BTN_DOWN     0x0020u

typedef struct PeStateWriter PeStateWriter;

/* ---- Shared atomic room-script patcher ---- */

typedef struct PeRestoredPatchSite {
    size_t offset;
    uint32_t word_count;
    uint32_t expected[6];
    uint32_t replace_index;
    uint32_t replacement;
} PeRestoredPatchSite;

/* Verify all `count` sites match vanilla (or already-patched) before writing any byte.
 * Returns 1 if patched (or already patched), 0 if any site mismatched or buffer too small. */
int pe_restored_apply_patches(uint8_t *room, size_t size,
                              const PeRestoredPatchSite *sites, unsigned count);

/* ---- Shared doorway & examine primitives ---- */

typedef struct PeRestoredDoor {
    int from_room;
    int to_room;
    uint32_t to_token;
    uint32_t from_var_room;
    int x, y, z;            /* trigger center in PE1 integer world units */
    int radius;             /* horizontal trigger radius */
    int wall_x0, wall_z0;   /* left edge of visual door quad on wall */
    int wall_x1, wall_z1;   /* right edge of visual door quad on wall */
    int wall_y_top;         /* top Y of visual door quad (Y-up negative in PE1) */
    int wall_y_bot;         /* bottom Y of visual door quad */
} PeRestoredDoor;

typedef struct PeRestoredExamine {
    int room;
    int x, z;
    int radius;
    const char *id;         /* pe_lang key suffix: "restored/<id>" */
    const char *text;       /* English fallback text */
    uint32_t flags;         /* module-specific bitflags */
} PeRestoredExamine;

const PeRestoredExamine *pe_restored_find_examine(const PeRestoredExamine *list, unsigned count,
                                                  int room, int x, int z);

/* ---- Shared visual door (15-bit RGB5551 POLY_FT4, zero CLUT conflict) ---- */

void pe_restored_door_upload(int alert_style);
void pe_restored_door_draw(const PeRestoredDoor *door, void *ordering, int slot,
                           int draw_door, int draw_sparkle, int alert_style);

/* ---- Shared native PE1 dialogue textbox & Yes/No prompt ---- */

typedef void (*PeRestoredConfirmFn)(int confirmed, void *user);

int pe_restored_text_show(const char *text);
int pe_restored_confirm(const char *prompt, const char *yes_label, const char *no_label,
                        PeRestoredConfirmFn on_done, void *user);
int pe_restored_text_open(void);
int pe_restored_text_tick(uint32_t pad_pressed);
void pe_restored_text_close(void);

/* ---- Shared room transfer helper ---- */

void pe_restored_transfer(uint32_t token, uint32_t from_var_room, const char *tag);

/* ---- Shared cross-room 3D NPC loader & renderer ---- */

typedef struct PeRestoredNpcSpec {
    const char *name;       /* display/log name, e.g. "Torres" / "Wayne" */
    int donor_map;          /* 1-based PE1 map number containing the NPC (e.g. 52=Torres, 48=Wayne) */
    uint8_t donor_slot;     /* model slot in donor room (e.g. 3=Torres, 2=Wayne) */
    uint8_t disc;           /* 1 or 2 */
    int x, y, z;            /* world position in PE1 integer units */
    int yaw;                /* PS1 angle 0..4095 */
    int talk_radius;        /* Cross-button talk radius */
    const char *dialogue;   /* talk line when Aya presses Cross nearby */
} PeRestoredNpcSpec;

int pe_restored_npc_load(const PeRestoredNpcSpec *spec);
void pe_restored_npc_unload(void);
void pe_restored_npc_draw(void);
int pe_restored_npc_try_talk(int aya_x, int aya_z);
const char *pe_restored_npc_active_name(void);

/* ---- Pluggable Cut-Content Module Contract ---- */

typedef struct PeRestoredModule {
    const char *id;            /* short unique slug, e.g. "precinct_rooms" */
    const char *label;         /* F1 menu toggle label */
    const char *description;   /* F1 menu tooltip */
    int default_enabled;       /* 0 = opt-in in F1, 1 = on by default */
    void (*init)(const char *mod_id, int *enabled_flag);
    void (*on_scene_start)(int room);
    /* Called on free field frames when Cross/pad is pressed (textbox already ticked). */
    void (*on_frame)(int room, uint32_t pad_pressed, int aya_x, int aya_y, int aya_z);
    void (*on_foreground)(int room, void *ordering, int slot);
    void (*on_state)(PeStateWriter *w);
} PeRestoredModule;

/* Register a cut-content module with the framework (called during pe_restored_register). */
int pe_restored_module_add(const PeRestoredModule *mod);

/* Entry point called by pe_qol.c. */
void pe_restored_register(const char *mod_id);

/* Built-in cut-content modules */
extern const PeRestoredModule g_pe_restored_precinct;

#endif
