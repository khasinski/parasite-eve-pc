#ifndef PE_RE_GAME_RE2_H
#define PE_RE_GAME_RE2_H
/* RE2's own names: its rule tables, its item numbers and its own numbering of rooms and music. Only RE2's
 * files (the *_re2.c ones), RE2's own screens (the map and option screens) and tests include this; shared
 * code asks the game pack (pe_re_game_pack.h) instead. The numbers are RE2's, from where each notes. */
#include <stddef.h>
#include <stdint.h>

#include "pe_re_battle_rules.h"
#include "pe_re_computer.h"
#include "pe_re_feedback.h"
#include "pe_re_game_pack.h"
#include "pe_re_item_rules.h"
#include "pe_re_movie.h"
#include "pe_re_music.h"
#include "pe_re_objects.h"
#include "pe_re_question.h"
#include "pe_re_reach.h"
#include "pe_re_reaction.h"
#include "pe_re_rules.h"
#include "pe_re_scd.h"
#include "pe_re_session.h"
#include "pe_re_skip.h"
#include "pe_re_tank.h"
#include "pe_re_title.h"
#include "pe_re_tuning.h"

/* ---- the pack and its tables ---- */
extern const PeReGamePack pe_re_game_pack_re2;
extern const PeReItemRules pe_re_item_rules_re2;
extern const PeReBattleRules pe_re_battle_re2_rules;
extern const PeReCueRules pe_re_cue_re2_rules;
extern const PeReComputerRules pe_re_computer_re2_rules;
extern const PeReObjectRules pe_re_objects_re2_rules;
extern const PeReQuestionRules pe_re_question_re2_rules;
extern const PeReReachRules pe_re_reach_re2_rules;
extern const PeReReactRules pe_re_react_re2_rules;
extern const PeReSkipRules pe_re_skip_re2_rules;
extern const struct PeReDropRules pe_re_drops_re2;
extern const PeReTankRule pe_re_tank_re2_rule;
extern const PeReCombatTuning pe_re_tuning_re2_presets[PE_RE_TUNING_PRESETS];
extern const PeReMusicRules pe_re_music_re2_rules;
extern const PeReMovieList pe_re_movies_re2;
extern const ReTitleGameDesc pe_re_title_re2;

/* ---- items (STATUS.C) ---- */
/* readable files: items that go in a book of their own, not a slot (St_file_set) */
#define PE_RE2_FILE_FIRST 0x68
#define PE_RE2_FILE_LAST 0x80
#define PE_RE2_HINTS_LEON 0x7F                     /* Easy's hint files, one for each player */
#define PE_RE2_HINTS_CLAIRE 0x80
#define PE_RE2_INK_RIBBON 0x1E                     /* a typewriter save takes one (SCE_AT.C Save_entrance) */
/* the case: 8 slots at a new game, 10 once Item_flg 0x3F (the Side Pack) is on (STATUS.C St_init, Max_item_num) */
#define PE_RE2_POCKET_SLOTS 8
#define PE_RE2_POCKET_SIDE_PACK 10
#define PE_RE2_SIDE_PACK_FLAG 0x3Fu                /* in Item_flg, RE-Play's PE_RE_FG_ITEM */
/* gun parts, First Aid Spray and herbs (ST_SUB04.C Item_data_tbl, ST_SUB00.C St_com_use_equip) */
#define PE_RE2_HANDGUN_PARTS 0x20
#define PE_RE2_MAGNUM_PARTS 0x21
#define PE_RE2_SHOTGUN_PARTS 0x22
#define PE_RE2_FIRST_AID_SPRAY 0x23
#define PE_RE2_HERB_FIRST 0x26                     /* Green Herb */
#define PE_RE2_HERB_RED 0x27                       /* only mixes: St_com_use_equip can't use it alone */
#define PE_RE2_HERB_LAST 0x2E                      /* Mixed Herb (G+R+B) */
/* two-slot weapons (Set_item: 0x0E to 0x12, the sub machine gun, flamethrower and the rest) */
#define PE_RE2_WIDE_FIRST 0x0Eu
#define PE_RE2_WIDE_LAST 0x12u

/* ---- players ---- */
#define PE_RE2_PLAYER_TOFU 13                      /* Tofu: its steps are its own (pe_re_scd_walk_sound) */
/* The asset of RE2's player moves: 0 Leon, 1 Claire, 12 HUNK. 0, or -1 when it doesn't fit. */
int pe_re2_player_moves(unsigned player, char *out, size_t size);

/* ---- enemies in the field (pe_re_enemies_re2.c) ---- */
PeReEnemyState pe_re2_pursuer(const PeReSession *s, const PeReEnemyPlacement *e, const int16_t *work, PeRePursuer *out);
int pe_re2_list_enemy(const PeReSession *s, PeReEnemyPlacement *p, const int16_t *work);

/* ---- rooms ---- */
/* the music table's rooms (SND.C nroom[]): 142, under PE_RE_BGM_ROOMS_MAX */
enum { PE_RE2_BGM_ROOMS = 142 };
int pe_re2_bgm_room_index(unsigned stage, unsigned room);
/* RE2's own map numbering (SCE0.C Stage_room_to_mapno), which its scripts and map tables use, or -1 */
int pe_re2_map_bit(unsigned stage, unsigned room);
/* Whether RE2 room `bit` (pe_re2_map_bit) had items left when last seen: RE-Play's own, kept in the upper
 * halves of Map_i_flg and Map_o_flg (groups 33 and 35), 32-bit words in the game whose scripts set nothing
 * past bit 0x11. */
int pe_re2_room_left(const PeReFlags *f, unsigned bit);
void pe_re2_room_left_set(PeReFlags *f, unsigned bit, int left);
/* A save from before v7 kept RE2's visited rooms in RE-Play's numbering: into RE2's own (the pack's
 * renumber_old_save). */
void pe_re2_renumber_old_save(PeReFlags *f);
/* Human-readable area name for an RE2 stage (0..6). */
const char *pe_re2_stage_name(unsigned stage);

#endif
