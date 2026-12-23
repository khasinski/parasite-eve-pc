#ifndef PE_RE_GAME_PACK_H
#define PE_RE_GAME_PACK_H
/* One place to add a game (T0-22). A game pack lists everything RE-Play needs to know about one source
 * game: its rule tables (items, battles, cues, computers, scene objects, questions, wall arms and window
 * reaches, the player's reactions, the script forms RE-Play skips, tank controls, combat presets) and what
 * it has that shared code would otherwise ask about by the game's name (walk sounds, field encounters,
 * door scenes, a 4th Survivor run, bosses...). Shared code asks the pack what the game has, never which
 * game it is; a build check (cmake/CheckGameNames.cmake) refuses a game name compared in shared code.
 *
 * Adding a game: write its rule tables in its own files, fill one PeReGamePack (RE2's is in
 * pe_re_game_re2.c), and list it in pe_re_game_pack.c's compiled packs, or register it at run time
 * (pe_re_game_pack_register, as the tests do with a made-up game). Anything a pack leaves 0 or NULL the
 * game doesn't have, and shared code goes without it. */
#include <stddef.h>
#include <stdint.h>

#include "pe_re_session.h"

struct PeReItemRules;
struct PeReBattleRules;
struct PeReCueRules;
struct PeReComputerRules;
struct PeReObjectRules;
struct PeReQuestionRules;
struct PeReReachRules;
struct PeReReactRules;
struct PeReSkipRules;
struct PeReTankRule;
struct PeReCombatTuning;
struct PeReMusicRules;
struct PeReMovieList;
struct ReTitleGameDesc;

typedef struct PeReGamePack {
    const char *game;                              /* the store's game id: "re2" */

    /* ---- rule tables (NULL: the game has none) ---- */
    const struct PeReItemRules *items;
    const struct PeReBattleRules *battle;
    const struct PeReCueRules *cues;
    const struct PeReComputerRules *computers;
    const struct PeReObjectRules *objects;
    const struct PeReQuestionRules *questions;
    const struct PeReReachRules *reaches;
    const struct PeReReactRules *reactions;
    const struct PeReSkipRules *skips;
    const struct PeReTankRule *tank;
    const struct PeReCombatTuning *tuning;         /* PE_RE_TUNING_PRESETS of them; NULL: neutral numbers */
    const struct PeReMusicRules *music;            /* RE-Play's music player plays its rooms' music */
    const struct PeReMovieList *movies;            /* the movies its scripts, openings and endings play */
    const struct ReTitleGameDesc *title;           /* its entry on the title screen (pe_re_title.h) */

    /* ---- what the game has (0 or NULL: it doesn't) ---- */
    int walk_sounds;                               /* floors sound under the player's steps */
    int field_encounters;                          /* the room's enemies meet the player in the field */
    int field_chase;                               /* field enemies walk to the player on the room's floor */
    int door_scenes;                               /* a door plays its own scene file */
    unsigned rdt_moves;                            /* the room file's section of scripted moves, 0: none */
    uint16_t drawer_key;                           /* the key a locked drawer takes, 0: drawers don't lock */
    uint16_t map_key_first;                        /* the keys the map can name beside a locked door */
    uint8_t map_keys;
    uint16_t melee_item;                           /* the melee weapon a script can put in the hand, 0: none */
    const char *player_names[2];                   /* the two players' names ("Leon", "Claire") */
    /* the players' model assets, without the game's "<game>:" prefix (and the extra player's) */
    const char *player_assets[2];
    const char *extra_player_asset;
    unsigned extra_player;                         /* the extra scenario's player (RE2's HUNK, 12), 0: none */
    const char *extra_player_name;

    /* ---- what the game does its own way (NULL: nothing) ---- */
    /* the bit a room's visit sets, in the game's own numbering; NULL: RE-Play's (pe_re_map_bit) */
    int (*map_bit)(unsigned stage, unsigned room);
    /* each frame in a room, before its zones: what the room tells the map (RE2's Map_o_flg) */
    void (*room_frame)(PeReSession *s);
    /* each script tick: the partner's own rules */
    void (*partner_tick)(PeReSession *s);
    /* the extra scenario (RE2's 4th Survivor), once the session has started: 0, or -1 with why */
    int (*extra_scenario)(PeReSession *s, const char *store, char *why, size_t n);
    /* the title's Easy and Arrange kits, after the flags are set */
    void (*new_game_kit)(PeReSession *s, unsigned mode);
    /* an enemy's life on Easy, as a percent of Normal's */
    int (*easy_life_percent)(unsigned kind);
    /* how far an enemy walks a tick when it chases on foot (0: it doesn't), by its zombie mode
     * (PeReZombieMode) */
    double (*walk_speed)(const PeReEnemyPlacement *e, int zombie_mode);
    /* a script may let the player open a locked drawer without its key (Claire's lockpick) */
    int (*picks_locks)(const PeReSession *s);
    /* bosses: the slot a room's scripts have released to fight now, or -1 */
    int (*ready_boss)(const PeReSession *s);
    int (*alligator)(const PeReSession *s, unsigned slot);
    int (*final_boss)(const PeReSession *s, unsigned slot);
    /* the weapon model the hand shows ("re2:weapon/pl00w02"), 0, or -1: none */
    int (*weapon_look)(unsigned player, uint16_t item, uint16_t ammo_item, char *out, size_t n);
    /* the archive the game's enemies load from, by player; NULL: the host's own */
    const char *(*enemy_archive)(unsigned player);
    int (*boss_kind)(int kind);                    /* a boss: its fight isn't an ordinary encounter */
    int (*decap_kind)(int kind);                   /* a head can be shot off */
    /* how an enemy walks to the player in the field: PE_RE_ENEMY_SCRIPTED and *out when it does, else why
     * it stays (PE_RE_ENEMY_FAMILY: not a kind that does). Needs field_chase. */
    PeReEnemyState (*pursuer)(const PeReSession *s, const PeReEnemyPlacement *e, const int16_t *work, PeRePursuer *out);
    /* an enemy as the room lists it (work: its script's, or NULL): 0 leaves it out; it may change its
     * behaviour bits */
    int (*list_enemy)(const PeReSession *s, PeReEnemyPlacement *p, const int16_t *work);
    /* the room's place in the game's music table (under PE_RE_BGM_ROOMS_MAX), or -1; NULL: rooms have no
     * music of their own a script can change */
    int (*music_room)(unsigned stage, unsigned room);
    /* a save from before RE-Play kept the game's own map numbering (PE_RE_SAVE_OWN_MAP): renumber it */
    void (*renumber_old_save)(PeReFlags *f);
    /* the player whose steps are its own (RE2's Tofu) */
    int (*tofu_steps)(unsigned player);
    /* the asset of a player's moves: 0, or -1 when it doesn't fit; NULL: the host's own */
    int (*player_moves)(unsigned player, char *out, size_t size);
    /* the BP a kill of this enemy kind pays where the preset has a BP shop (pe_re_shop.h), 0: none; NULL:
     * kills pay no BP */
    int (*kill_points)(int kind);
    /* the rare ammo a kill can drop (pe_re_drops.h); how often is the preset's drop_one_in. NULL: none */
    const struct PeReDropRules *drops;
} PeReGamePack;

/* A player's name in what RE-Play says: the pack's, or "Player 1" and "Player 2". */
const char *pe_re_player_name(const PeReGamePack *pack, unsigned player);
/* The pack of a game, by its id, or NULL: no pack (RE-Play knows nothing of its own about it). */
const PeReGamePack *pe_re_game_pack(const char *game);
/* The pack of the session's game, or NULL. */
const PeReGamePack *pe_re_session_pack(const PeReSession *s);
/* The game the title opens: the first compiled pack. */
const PeReGamePack *pe_re_game_pack_first(void);
/* Add a pack at run time (a game outside this tree, or a test's made-up game): 0, or -1 for no id, an id
 * already known, or no room. */
int pe_re_game_pack_register(const PeReGamePack *pack);
void pe_re_game_pack_unregister(const char *game);


#endif
