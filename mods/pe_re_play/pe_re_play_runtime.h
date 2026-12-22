#ifndef PE_RE_PLAY_RUNTIME_H
#define PE_RE_PLAY_RUNTIME_H

/* Host UI bindings. Their storage remains valid for the lifetime of the runtime. */
typedef struct PeRePlayControls {
    int *pick;
    unsigned (*game_count)(void);
    const char *(*game_name)(unsigned);
    int *player;
    int *masks;
    int *size;
    void (*start)(void);
    void (*open_title)(void);
    void (*resume)(void);
    void (*stop)(void);
    int *placement_markers;
    int *placement_meshes;
    int *placement_idle;
    void (*to_door)(void);
    void (*to_pickup)(void);
    void (*to_ramp)(void);
    void (*to_ledge)(void);
    void (*to_message)(void);
    void (*to_item_spot)(void);
    void (*give_use_here)(void);
    void (*to_typewriter)(void);
    void (*give_ribbon)(void);
    void (*to_item_box)(void);
    void (*to_event)(void);
    int *jump_stage;
    int *jump_room;
    void (*to_room)(void);
    int *door_pick;
    void (*to_that_door)(void);
    void (*next_round)(void);           /* Testing: the carried launcher loads its next kind of rounds */
    void (*refresh)(void);
    void (*text_scene)(char *, unsigned);
    void (*text_status)(char *, unsigned);
    void (*text_pocket)(char *, unsigned);
    void (*text_scripts)(char *, unsigned);
    void (*text_enemies)(char *, unsigned);
    int *enemy_debug_slot;
    void (*text_enemy_movement)(char *, unsigned);
    void (*bug_report)(void);          /* write a tester's bug report (the host's folder) */
    int *door_skip;                    /* doors cut straight to the next room: 1, or play as the game does */
    int *tank;                         /* walk by the source game's tank controls: 1, or the host's own */
    int *items_left;                   /* say when a room still has items, and show it on the map: 1, or not */
    int *story;                        /* story packs (pe_re_story.h) change what they name: 1, or not */
    int *map_keys;                     /* name on the map the keys locked doors were found to need: 1, or not */
    int *confirm_pickups;              /* ask before taking an item: 1, or take it at once */
    int *prompts;                      /* the field prompts (what Cross does here): 1, or none */
    int *melee_look;                   /* show the source game's melee weapon (RE2's knife) in the hand: 1, or keep the host's */
    int *tuning_preset;                /* active combat tuning preset (pe_re_tuning.h) */
    unsigned (*tuning_preset_count)(void);
    const char *(*tuning_preset_name)(unsigned);
} PeRePlayControls;

int pe_re_play_init(const char *store);
void pe_re_play_shutdown(void);
const PeRePlayControls *pe_re_play_controls(void);

#endif
