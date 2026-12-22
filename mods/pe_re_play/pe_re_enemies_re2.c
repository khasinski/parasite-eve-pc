/* RE2's enemies in the field: which are listed and how each kind walks to the player (pe_re_game_pack.h
 * pursuer and list_enemy), listed in RE2's game pack (pe_re_game_re2.c). The numbers are RE2's (the EM
 * files named beside them) or RE-Play's own where the field has no RE2 cue, as noted. */
#include <stdint.h>

#include "pe_re_game_re2.h"
#include "re_encounter_rooms.h"

/* EM28.C: the first adult G begins dormant and wakes on Sce_free0. Its Type
 * 1 re-entry placement is already awake. Wait for the room's entrance to end. */
static int adult_g_dormant(const PeReSession *s, const int16_t *work) {
    if (s->stage != 2 || (s->room != 3 && s->room != 9) || work[PE_RE_MEMBER_TYPE] != 0) return 0;
    const unsigned entrance = s->room == 3 ? 16 : 10;
    return !(work[PE_RE_MEMBER_SCE_FREE0] & 1) || pe_re_scd_running(&s->run, entrance) ||
           pe_re_scd_running(&s->run, entrance + 1);
}

int pe_re2_list_enemy(const PeReSession *s, PeReEnemyPlacement *p, const int16_t *work) {
    if (work && p->kind == 0x28 && adult_g_dormant(s, work)) p->behaviour |= 0x4000;
    return !(pe_re2_g_attached_embryo(s->stage, s->room, p) &&
             (!s->run.works[2][0] || s->run.works[2][PE_RE_MEMBER_ID] != 0x28 || s->run.em_dead[0]));
}

PeReEnemyState pe_re2_pursuer(const PeReSession *s, const PeReEnemyPlacement *e, const int16_t *work, PeRePursuer *out) {
    const int dog = e->kind == 0x20;
    const int licker = e->kind == 0x22;
    const int enhanced_licker = e->kind == 0x24;
    const int spider = e->kind == 0x25;
    const int ivy = pe_re2_ivy(e->kind);
    const int zombie = e->kind >= 0x10 && e->kind < 0x20;
    const unsigned type = e->behaviour & 0x3f;
    const PeReZombieMode mode = pe_re_zombie_mode(type, work[PE_RE_MEMBER_ROUTINE0]);
    if (!pe_re2_ground_pursuit_kind(e->kind)) return PE_RE_ENEMY_FAMILY;
    if (zombie) {
        if (mode == PE_RE_ZOMBIE_UNSUPPORTED ||
            (mode == PE_RE_ZOMBIE_SCRIPT && (work[PE_RE_MEMBER_ROUTINE1] < 0 || work[PE_RE_MEMBER_ROUTINE1] > 3)))
            return PE_RE_ENEMY_VARIANT;
        if (mode == PE_RE_ZOMBIE_CORPSE) return PE_RE_ENEMY_CORPSE;
        if (mode == PE_RE_ZOMBIE_FEEDING) return PE_RE_ENEMY_FEEDING;
        if (mode == PE_RE_ZOMBIE_PRONE) return PE_RE_ENEMY_PRONE;
    }
    const int street = pe_re2_opening_street(s->stage, s->room);
    *out = (PeRePursuer){
        .mobile = dog ? type <= 2 || type == 4 || type == 6 || type == 9 :
                  licker ? type == 0 || type == 0x10 || type == 0x11 || type == 0x13 :
                  enhanced_licker ? (type & 0xf) == 0 :
                  spider ? (type & 0xf) == 0 :
                  ivy ? (type & 0xf) <= 3 :
                  mode == PE_RE_ZOMBIE_IDLE || mode == PE_RE_ZOMBIE_PURSUIT || mode == PE_RE_ZOMBIE_CRAWL,
        .held = zombie ? (street ? 0x8000 : 0xc000) : 0xe000,
        .zombie_mode = (int)mode,
        /* EM10: type 6 starts in pursuit. Standing type 0 notices a player in its forward arc or starts
         * after its idle check. */
        .idle_notice = zombie, .idle = mode == PE_RE_ZOMBIE_IDLE,
        .notice_ahead = 5000, .notice_idle = 7500, .idle_ticks = 300,
        .awareness = dog ? 5200 : spider ? 8000 : enhanced_licker ? 3000 : ivy ? 4200 : 3900,
        /* Standard ground variants acquire a target through presentation cues. The field has no RE2 room
         * sound flags, so a close forward arc stands in for enhanced Lickers, Ivy and spiders. */
        .arc_only = enhanced_licker || ivy || spider ? 1600 : 0,
        .radius = dog ? 210 : spider ? 420 : ivy ? 340 : licker || enhanced_licker ? 310 : 240,
        .stop_distance = spider ? 1500 : 1200,
        /* native walking turns toward a target over successive updates */
        .gradual = zombie || enhanced_licker || ivy || spider,
        .turn_near = spider ? 48 : ivy ? 6 : 24,
        .turn_far = spider ? 48 : ivy ? 6 : 8,
        /* EM10: walking into a wall where the scene has it reach (Sce_free0 0xC000), it reaches through */
        .reaches = zombie,
        .unstick = street,                                 /* the prone street placement can overlap a wall */
    };
    return PE_RE_ENEMY_SCRIPTED;
}
