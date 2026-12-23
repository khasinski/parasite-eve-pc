/* RE2's game pack (pe_re_game_pack.h): its rule tables and what it does its own way. RE-Play's own
 * code, written to RE2's behaviour; the numbers and where they come from are noted beside each. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_re_game_re2.h"
#include "pe_re_drops.h"
#include "pe_re_battle_rules.h"
#include "pe_re_computer.h"
#include "pe_re_feedback.h"
#include "pe_re_item_rules.h"
#include "pe_re_map.h"
#include "pe_re_objects.h"
#include "pe_re_question.h"
#include "pe_re_reach.h"
#include "pe_re_reaction.h"
#include "pe_re_rules.h"
#include "pe_re_scd.h"
#include "pe_re_skip.h"
#include "pe_re_tank.h"
#include "pe_re_tuning.h"
#include "re_encounter_rooms.h"

/* Map_o_flg: this floor's map can be turned to (St_room_set), and whether the room still has items. */
static void re2_room_frame(PeReSession *s) {
    const int bit = pe_re2_map_bit(s->stage, s->room);
    pe_re_flag_set(&s->progress.flags, PE_RE_FG_MAP_OPENED, (unsigned)pe_re_map_page(s), 1);
    if (bit >= 0) pe_re2_room_left_set(&s->progress.flags, (unsigned)bit, pe_re_pickups_left(s->logic, &s->run, &s->progress) > 0);
}

/* RE2's partner is enemy code, not room script: in scenario B Sherry collapses in 5-05 (its scene sets
 * Common 0x6D; "She's unconscious...") and lies there, placed as type 0x4F, until Claire comes back
 * for her (Common 0x78). No script clears STAT_SUB_PLAYER (status bit 3) for that, and the lab's lift
 * (6-01) won't run while it's set, so it's kept off here for that stretch. (Inferred from the scripts:
 * the 0x4F enemy's code isn't in the bio2-ds sources read.) */
#define RE2_COMMON 4                                       /* Common_flg's group */
static void re2_partner_tick(PeReSession *s) {
    PeReFlags *f = &s->progress.flags;
    if (!pe_re_flag(f, PE_RE_FG_STATUS, 1)) return;
    if (pe_re_flag(f, RE2_COMMON, 0x6D) && !pe_re_flag(f, RE2_COMMON, 0x78)) pe_re_flag_set(f, PE_RE_FG_STATUS, 3, 0);
}

/* The 4th Survivor: HUNK's run, as Title_game_init sets it up. */
static int re2_extra_scenario(PeReSession *s, const char *store, char *why, size_t n) {
    pe_re_flag_set(&s->progress.flags, 0, 0x1C, 1);        /* SYS_TIMER (System_flg 1 << 3: script bit 0x1C) */
    pe_re_flag_set(&s->progress.flags, PE_RE_FG_STATUS, 6, 1);   /* STAT_SPECIAL_RUN (1 << 25) */
    s->player_id = 12;                                     /* HUNK (To-fu: 13) */
    free(s->logic), s->logic = NULL;                       /* his first room instead: 3-04, as Title_game_init puts him */
    memset(s->progress.flags.bits[PE_RE_FG_MAP], 0, sizeof s->progress.flags.bits[PE_RE_FG_MAP]);
    int16_t *w = s->progress.flags.work;
    w[PE_RE_WORK_STAGE] = 2, w[PE_RE_WORK_ROOM] = 4, w[PE_RE_WORK_CUT] = 3;
    return pe_re_session_enter(s, store, 2, 4, 3, -0x1CFF, -0x5FAC, pe_re_facing_of(0x800), why, n);
}

/* Easy's hint file, there from the start of scenario A (STATUS.C: File_tag_bk[0]). */
static void give_hints(PeReSession *s) {
    if (!pe_re_flag(&s->progress.flags, PE_RE_FG_STATUS, 1))
        pe_re_give(&s->progress, s->player ? PE_RE2_HINTS_CLAIRE : PE_RE2_HINTS_LEON, 1);
}

/* The title's kits (RE2's item numbers). */
static void re2_new_game_kit(PeReSession *s, unsigned mode) {
    PeReProgress *p = &s->progress;
    if (!(mode & PE_RE_MODE_ARRANGE)) {
        if (mode & PE_RE_MODE_EASY) {
            pe_re_give(p, 0x14, 120);                      /* Item_work[3]: handgun bullets */
            for (int i = 0; i < 3; i++) pe_re_box_add(p, PE_RE2_FIRST_AID_SPRAY, 1);   /* Item_boxwork[1-3]: first aid sprays */
            give_hints(s);
        }
        /* RE-Play: the scenario's own handgun waits in the first box with RE2's starting load
         * (init_item_tbl_Leon 18, Claire's 13); Aya's handgun stays in hand. Arrange has it already. */
        if (s->player) pe_re_box_add(p, 0x03, 13);
        else pe_re_box_add(p, 0x02, 18);
        return;
    }
    /* Arrange (STATUS.C): Item_work[0-1] the SMG with 0xFF rounds, endless, in hand; the easy
     * bullets go */
    p->weapons[0] = (PeReOwnedWeapon){0x0F, 0xFF, 0x1B};
    p->equipped_weapon = 0x0F;
    pe_re_box_add(p, 0x12, 0xFF);                          /* Item_boxwork[0]: the Gatling Gun, 0xFF */
    for (int i = 0; i < 3; i++) pe_re_box_add(p, PE_RE2_FIRST_AID_SPRAY, 1); /* [1-3]: Easy's first aid sprays */
    pe_re_box_add(p, 0x11, 0xFF);                          /* [4]: the Rocket Launcher, 0xFF: endless */
    pe_re_box_add(p, 0x01, 1);                             /* knife */
    if (s->player) pe_re_box_add(p, 0x03, 13);             /* Claire's handgun */
    else pe_re_box_add(p, 0x02, 18);                       /* Leon's */
    pe_re_box_add(p, 0x14, 120);
    give_hints(s);
}

/* Average easy / normal life of each EMxx Init's SYS_ALT_DATA_SET tables (the US game's). */
static int re2_easy_life_percent(unsigned kind) {
    if (kind >= 0x10 && kind <= 0x1F) return 72;           /* EM10: zombies */
    switch (kind) {
    case 0x20: return 74;                                  /* EM20: dog */
    case 0x22: return 84;                                  /* EM22: licker */
    case 0x24: return 118;                                 /* EM24: its US easy table is the higher one */
    case 0x25: return 70;                                  /* EM25: spider */
    case 0x28: return 75;                                  /* EM28: G adult, 450 of 600 */
    case 0x2A: return 78;                                  /* EM2A: Mr. X */
    case 0x2E: return 81;                                  /* EM2E: ivy */
    case 0x30: return 80;                                  /* EM30: G1, 400 of 500 */
    case 0x31: return 86;                                  /* EM31: G2, 600 of 700 */
    case 0x33: return 83;                                  /* EM33: G3, 750 of 900 */
    case 0x34: return 90;                                  /* EM34: 900 of 1000 */
    case 0x36: return 67;                                  /* EM36: G5, 400 of 600 */
    case 0x3A: return 67;                                  /* EM3A: moth, 100 of 150 */
    default: return 100;
    }
}

static double re2_walk_speed(const PeReEnemyPlacement *e, int zombie_mode) {
    if (!pe_re2_ground_pursuit_kind(e->kind)) return 0;
    return e->kind == 0x20 ? 62 : e->kind == 0x22 || e->kind == 0x24 ? 44 : e->kind == 0x25 ? 54 :
           pe_re2_ivy(e->kind) ? 26 : zombie_mode == PE_RE_ZOMBIE_CRAWL ? 12 : 22;
}

static int re2_picks_locks(const PeReSession *s) { return s->player == 1; }   /* Claire's lockpick */

static int re2_alligator(const PeReSession *s, unsigned slot) {
    return s->stage == 3 && s->room == 0x0a && slot == 0 &&
           s->run.works[2][0] && s->run.works[2][PE_RE_MEMBER_ID] == 0x23 && !s->run.em_dead[0];
}

static int re2_final_boss(const PeReSession *s, unsigned slot) {   /* the Tyrant on the train platform */
    return s->stage == 6 && s->room == 2 && slot == 0 &&
           s->run.works[2][0] && s->run.works[2][PE_RE_MEMBER_ID] == 0x2b && !s->run.em_dead[0];
}

/* The room scripts release these bosses from their parked state before the battle starts. See the
 * enemy stand-ins in pe_re_scd.c. */
static int re2_ready_boss(const PeReSession *s) {
    const int alligator = s->stage == 3 && s->room == 0x0a;
    const int sewer = s->stage == 4 && s->room == 9;
    const int lift = s->stage == 5 && s->room == 0x17;
    const int tyrant = s->stage == 6 && s->room == 2;
    const int train = s->stage == 6 && s->room == 4;
    if (!alligator && !sewer && !lift && !tyrant && !train) return -1;
    const int16_t *work = s->run.works[2];
    if (!work[0] || s->run.em_dead[0]) return -1;
    const unsigned kind = (unsigned)work[PE_RE_MEMBER_ID];
    const unsigned command = (uint16_t)work[PE_RE_MEMBER_SCE_FREE0];
    /* 4-0A calls proc 11 from proc 2 to set the entrance command. Let proc 2
     * finish releasing the player, and EM23's entrance play out, before the host
     * takes over for the battle. */
    if (alligator && kind == 0x23 && command && s->run.em_routine[0].routine == 0xFF &&
        !pe_re_scd_running(&s->run, 2) && !s->run.scene[0].active) return 0;
    if (sewer && kind == 0x31 && (command & 4)) return 0;
    if (sewer && kind == 0x33 && command == 3 && (work[PE_RE_MEMBER_SCE_FREE1] & 1)) return 0;
    if (lift && kind == 0x34 && s->run.em_ready[0]) return 0;
    /* EM2B.C: the platform entrance's last command hands the Tyrant over to combat. */
    if (tyrant && kind == 0x2b && command == 3 && !pe_re_scd_running(&s->run, 7)) return 0;
    if (train && kind == 0x36 && (command & 1) && !(command & 2) &&
        !(work[PE_RE_MEMBER_TYPE] & 0x8000)) return 0;
    return -1;
}

static int re2_weapon_look(unsigned player, uint16_t item, uint16_t ammo_item, char *out, size_t n) {
    if (!item || item > 0x13) return -1;
    if (item == 0x09 && ammo_item == 0x19) item = 0x0A;          /* the launcher with flame rounds */
    else if (item == 0x09 && ammo_item == 0x1A) item = 0x0B;     /* ... with acid rounds */
    const unsigned pl = player < 11 ? (player & 1) : player;
    if (pl > 15) return -1;
    snprintf(out, n, "re2:weapon/pl%02xw%02x", pl, (unsigned)item);
    return 0;
}

/* bio2-ds EM_SET.C, Emd_load_file: Leon (including HUNK) and Claire use different enemy archives. */
static const char *re2_enemy_archive(unsigned player) { return player == 1 ? "cdemd1" : "cdemd0"; }

static int re2_boss_kind(int kind) {        /* alligator, G adult, Mr. X, Tyrant, G1 to G5 and their parts */
    return kind == 0x23 || kind == 0x28 || kind == 0x2A || kind == 0x2B || (kind >= 0x30 && kind <= 0x37);
}

static int re2_decap_kind(int kind) { return kind >= 0x10 && kind <= 0x1F; }   /* zombies */

static int re2_tofu_steps(unsigned player) { return player == PE_RE2_PLAYER_TOFU; }

/* BP a kill pays (inventory doc 13.3). RE2 has no BP, so these are RE-Play's guesses, worked back from what
 * the plan needs (a full RPG clear about 4,500 BP, bosses a big share); a disc run replaces them. Kinds the
 * doc doesn't price (crows, roaches, the moth, G2, G4) are guesses beside their neighbours. */
static int re2_kill_points(int kind) {
    if (kind >= 0x10 && kind <= 0x1F) return 12;           /* EM10: zombies */
    switch (kind) {
    case 0x20: return 15;                                  /* dog */
    case 0x21: return 5;                                   /* crow */
    case 0x22: return 40;                                  /* licker */
    case 0x23: return 250;                                 /* alligator */
    case 0x24: return 60;                                  /* the evolved licker */
    case 0x25: return 35;                                  /* giant spider */
    case 0x28: return 250;                                 /* G adult */
    case 0x29: return 2;                                   /* roaches */
    case 0x2A: return 100;                                 /* Mr. X, each time he goes down (once a stage) */
    case 0x2B: return 400;                                 /* Super Tyrant */
    case 0x2E: return 40;                                  /* ivy */
    case 0x30: return 400;                                 /* G1 */
    case 0x31: return 450;                                 /* G2 */
    case 0x33: return 500;                                 /* G3 */
    case 0x34: return 500;                                 /* G4 */
    case 0x36: return 500;                                 /* G5 */
    case 0x3A: return 60;                                  /* the moth */
    default: return 0;                                     /* parts, wall arms, embryos: no kill of their own */
    }
}

const PeReGamePack pe_re_game_pack_re2 = {
    .game = "re2",
    .items = &pe_re_item_rules_re2,
    .battle = &pe_re_battle_re2_rules,
    .cues = &pe_re_cue_re2_rules,
    .computers = &pe_re_computer_re2_rules,
    .objects = &pe_re_objects_re2_rules,
    .questions = &pe_re_question_re2_rules,
    .reaches = &pe_re_reach_re2_rules,
    .reactions = &pe_re_react_re2_rules,
    .skips = &pe_re_skip_re2_rules,
    .tank = &pe_re_tank_re2_rule,
    .tuning = pe_re_tuning_re2_presets,
    .music = &pe_re_music_re2_rules,
    .movies = &pe_re_movies_re2,
    .title = &pe_re_title_re2,

    .walk_sounds = 1,
    .field_encounters = 1,
    .field_chase = 1,
    .door_scenes = 1,
    .rdt_moves = 22,                                       /* Rbj_set's records (RDT section 22) */
    .drawer_key = 0x1F,                                    /* the small key */
    .map_key_first = 0x58, .map_keys = 15,                 /* door keys 0x58 to 0x66: 4 bits a mark */
    .melee_item = 0x01,                                    /* the knife */
    .player_names = {"Leon", "Claire"},
    .player_assets = {"player/leon", "player/claire"},
    .extra_player_asset = "player/hunk",
    .extra_player = 12, .extra_player_name = "HUNK",

    .map_bit = pe_re2_map_bit,
    .room_frame = re2_room_frame,
    .partner_tick = re2_partner_tick,
    .extra_scenario = re2_extra_scenario,
    .new_game_kit = re2_new_game_kit,
    .easy_life_percent = re2_easy_life_percent,
    .walk_speed = re2_walk_speed,
    .picks_locks = re2_picks_locks,
    .ready_boss = re2_ready_boss,
    .alligator = re2_alligator,
    .final_boss = re2_final_boss,
    .weapon_look = re2_weapon_look,
    .enemy_archive = re2_enemy_archive,
    .boss_kind = re2_boss_kind,
    .decap_kind = re2_decap_kind,
    .music_room = pe_re2_bgm_room_index,
    .renumber_old_save = pe_re2_renumber_old_save,
    .tofu_steps = re2_tofu_steps,
    .player_moves = pe_re2_player_moves,
    .kill_points = re2_kill_points,
    .drops = &pe_re_drops_re2,
    .pursuer = pe_re2_pursuer,
    .list_enemy = pe_re2_list_enemy,
};
