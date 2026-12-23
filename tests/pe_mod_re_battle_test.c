#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_re_battle.h"
#include "pe_re_tuning.h"
#include "pe_re_melee.h"
#include "pe_re_shop.h"
#include "pe_re_drops.h"
#include "pe_imp_enemy.h"
#include "pe_crowd.h"
#include "re_encounter_rooms.h"
#include "re_host.h"

const ReHost *re_host(void) { return NULL; }

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr); exit(1); } } while (0)

static void test_anchor(void) {
    const PeReBattleBounds host = {{-32768, -32768}, {32767, 32767}};
    const PeReBattleBounds zones = {{-4000, -4000}, {4000, 4000}};
    const PeReBattleBounds room = {{-32000, -8000}, {32000, 8000}};
    PeReBattlePoint anchor;
    CHECK(pe_re_battle_anchor(room, host, zones, 2.865, 8000, &anchor));
    CHECK(anchor.x - 32000 / 2.865 >= host.min.x);
    CHECK(anchor.x + 32000 / 2.865 <= host.max.x);
    CHECK(anchor.z - 8000 / 2.865 >= host.min.z);
    CHECK(anchor.z + 8000 / 2.865 <= zones.min.z - 8000);
    CHECK(!pe_re_battle_anchor(room, host, host, 2.865, 8000, &anchor));
    CHECK(!pe_re_battle_anchor(room, host, zones, 0.5, 8000, &anchor));

    const PeReBattleBounds strip = {{-32768, -4000}, {32767, 4000}};
    CHECK(pe_re_battle_anchor(room, host, strip, 2.865, 8000, &anchor));
    CHECK(anchor.z + 8000 / 2.865 <= strip.min.z - 8000);
}

static void test_round_trip(void) {
    const double scales[] = {2.865, 5.73, 11.46};
    const PeReBattlePoint origin = {-23000, 19000}, anchor = {-18000, 100};
    const PeReBattlePoint room = {31000, -27000};
    for (unsigned i = 0; i < sizeof scales / sizeof *scales; ++i) {
        PeReBattlePoint host = pe_re_battle_to_host(room, origin, anchor, scales[i]);
        host.x = round(host.x * 65536) / 65536;
        host.z = round(host.z * 65536) / 65536;
        const PeReBattlePoint back = pe_re_battle_to_room(host, origin, anchor, scales[i]);
        CHECK(hypot(back.x - room.x, back.z - room.z) < 1);
    }
}

/* T1-4 (S5/D16): battles use size 100's scale, so a foe's distance from Aya in host units, and
 * so every weapon's reach, is the same whatever her size; only the field follows the setting. */
static void test_battle_scale(void) {
    const double person = 3037, aya = 600, k100 = person / aya;
    const int sizes[] = {50, 75, 100, 150, 200};
    const PeReBattlePoint origin = {19959, -370}, anchor = {-18000, 100}, foe = {19959 + 6000, -370 + 4500};
    for (unsigned i = 0; i < sizeof sizes / sizeof *sizes; ++i) {
        const double field = pe_re_battle_room_scale(person, aya, sizes[i], 0);
        const double battle = pe_re_battle_room_scale(person, aya, sizes[i], 1);
        CHECK(fabs(field - k100 * 100 / sizes[i]) < 1e-9);
        CHECK(fabs(battle - k100) < 1e-9);
        const PeReBattlePoint at = pe_re_battle_to_host(foe, origin, anchor, battle);
        CHECK(fabs(hypot(at.x - anchor.x, at.z - anchor.z) - 7500 / k100) < 1e-6);
    }
    CHECK(pe_re_battle_room_scale(person, aya, 0, 0) == pe_re_battle_room_scale(person, aya, 100, 0));
    CHECK(pe_re_battle_room_scale(person, aya, -5, 1) == pe_re_battle_room_scale(person, aya, 100, 1));
    CHECK(pe_re_battle_room_scale(person, 0, 100, 1) == 0 && pe_re_battle_room_scale(0, aya, 100, 0) == 0);
    CHECK(pe_re_battle_room_scale(person, NAN, 100, 1) == 0);
    CHECK(pe_re_battle_room_scale(person, aya, 1, 0) == 40);        /* clamped */
    CHECK(pe_re_battle_room_scale(person, person * 4, 100, 1) == 1);
}

static void test_re2_rules(void) {
    const PeReBattleRules *rules = pe_re_battle_rules("re2");
    CHECK(rules && rules->max_foes == 7 && rules->floor_height == 1800);
    const unsigned kinds[] = {0x10, 0x20, 0x22, 0x24};
    const unsigned delays[] = {36, 24, 30, 30};
    const double ranges[] = {4000, 4600, 5000, 5000};
    for (unsigned i = 0; i < 4; ++i) {
        PeReEnemyPlacement e = {.kind = kinds[i]};
        unsigned delay = rules->alert_ticks;
        double hearing = rules->hearing_radius;
        rules->awareness(&e, &delay, &hearing);
        CHECK(delay == delays[i] && fabs(hearing - ranges[i]) < 0.01);
    }
    CHECK(!pe_re_battle_rules("re1") && !pe_re_battle_rules("re3") && !pe_re_battle_rules(NULL));
    PeReSession s = {0};
    for (unsigned street = 0; street < 2; ++street) {
        s.room = street ? 0 : 4;
        CHECK(rules->encounter_radius(&s) == (street ? 1100 : 1400));
        for (unsigned kind = 0; kind <= UINT8_MAX; ++kind) {
            const uint16_t types[] = {0, 1, 3, 0x4000, 0x8000};
            for (unsigned i = 0; i < sizeof types / sizeof *types; ++i) {
                PeReEnemyPlacement foe = {.kind = (uint8_t)kind, .behaviour = types[i], .killed_flag = 1};
                for (int flagged = 0; flagged < 2; ++flagged) {
                    CHECK(rules->combatant(&s, &foe) == pe_re2_proximity_enemy(&foe, street));
                    CHECK(rules->pursues(&s, &foe) ==
                          (pe_re2_ground_pursuit_kind(kind) && !pe_re2_scene_only_enemy(&foe)));
                    foe.killed_flag = 0xff;
                }
            }
        }
    }
}

static int in_view(const PeReEnemyPlacement *enemy) {
    if (enemy->slot == 9) return -1;
    return enemy->slot != 8;
}

static void test_begin(void) {
    enum { count = 14, record_size = 22 };
    const uint8_t slots[count] = {6, 4, 3, 10, 5, 2, 7, 1, 8, 9, 11, 12, 3, 13};
    const uint8_t kinds[count] = {0x10, 0x10, 0x10, 0x47, 0x1f, 0x10, 0x10, 0x10, 0x10, 0x10, 0x2d, 0x10, 0x10, 0x10};
    const uint8_t x[count] = {150, 50, 75, 98, 100, 99, 200, 240, 102, 103, 104, 105, 220, 250};
    uint8_t rdt[1 + count * record_size] = {0};
    PeReSession s = {.game = pe_re_game_named("re2"), .room = 4, .camera = 3, .x = 0};
    s.run.ran = 1;
    s.run.nenemy = count;
    for (int i = 0; i < count; ++i) {
        const unsigned at = 1 + i * record_size;
        s.run.enemy[i] = at;
        rdt[at + 2] = slots[i];
        rdt[at + 3] = kinds[i];
        rdt[at + 6] = slots[i] == 12 ? 1 : 0;
        rdt[at + 9] = slots[i];
        rdt[at + 10] = x[i];
    }
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 1, 0, 4);
    CHECK(builder);
    CHECK(!pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, sizeof rdt));
    s.logic = pe_imp_logic_finish(builder);
    CHECK(s.logic);

    const PeReBattleRules *rules = pe_re_battle_rules("re2");
    PeReBattle battle = {0};
    const PeReEnemyPlacement lead = {.slot = 5, .kind = 0x1f, .killed_flag = 5, .x = 100};
    CHECK(pe_re_battle_begin(&battle, &s, NULL, &lead, in_view) == -1);
    CHECK(!pe_re_battle_begin(&battle, &s, rules, &lead, in_view));
    const uint8_t expected[] = {5, 4, 3, 2, 8, 9, 6};
    CHECK(battle.joined == 7 && battle.initial_count == 7 && battle.camera == 3);
    CHECK(!memcmp(battle.initial_slots, expected, sizeof expected));
    CHECK(battle.waiting_count == 3 && battle.waiting[0] == 7 && battle.waiting[2] == 13);
    uint8_t targets[7];
    CHECK(pe_re_battle_target_order(&battle, targets, 7) == 7);
    CHECK(targets[0] == 4 && targets[6] == 9);
    CHECK(!pe_re_battle_encounter_allowed(&battle));
    CHECK(pe_re_battle_begin(&battle, &s, rules, &lead, in_view) == -1);
    CHECK(!pe_re_battle_step(&battle, &s, 300, 400, 0, in_view, NULL, 0));
    CHECK(battle.phase == PE_RE_BATTLE_RUNNING && battle.aya_x == 300 && battle.aya_z == 400);
    pe_re_battle_foe_moved(&battle, 2, 4, 5);
    CHECK(battle.foe[2].x == 4 && battle.foe[2].z == 5);
    CHECK(pe_re_battle_foe_died(&battle, 2) == 1);   /* a kill counts once: it pays its BP once */
    CHECK(pe_re_battle_foe_died(&battle, 2) == 0);
    CHECK(battle.joined == 6 && battle.foe[2].state == PE_RE_BATTLE_FOE_DEAD);
    pe_re_battle_end(&battle, &s, 0);
    CHECK(pe_re_battle_encounter_allowed(&battle));
    CHECK(!pe_re_battle_begin(&battle, &s, rules, &lead, NULL));
    CHECK(battle.joined == 7);
    free(s.logic);
}

static unsigned view_mask;

static int view(const PeReEnemyPlacement *enemy) {
    return (view_mask & (1u << enemy->slot)) != 0;
}

static void battle_room(PeReSession *s) {
    enum { count = 5, record_size = 22 };
    uint8_t rdt[1 + count * record_size] = {0};
    *s = (PeReSession){.game = pe_re_game_named("re2"), .room = 4};
    s->run.ran = 1;
    s->run.nenemy = count;
    for (unsigned slot = 0; slot < count; ++slot) {
        const unsigned at = 1 + slot * record_size;
        s->run.enemy[slot] = at;
        rdt[at + 2] = (uint8_t)slot;
        rdt[at + 3] = 0x10;
        rdt[at + 9] = (uint8_t)slot;
        int16_t *work = s->run.works[2 + slot];
        work[0] = 1;
        work[PE_RE_MEMBER_ID] = 0x10;
        work[PE_RE_MEMBER_POS_X] = (int16_t)(10 + slot * 100);
        work[PE_RE_MEMBER_NFLOOR] = slot == 3 ? 1 : 0;
    }
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 1, 0, 4);
    CHECK(builder && !pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, sizeof rdt));
    s->logic = pe_imp_logic_finish(builder);
    CHECK(s->logic);
}

static PeReEnemyPlacement lead_at(uint8_t slot, int16_t x) {
    return (PeReEnemyPlacement){.slot = slot, .kind = 0x10, .killed_flag = slot, .x = x};
}

static double small_radius(const PeReSession *s) { (void)s; return 50; }

static int blocked_desk(double x, double z, double tx, double tz) {
    (void)x; (void)z; (void)tz;
    return tx != 550;
}

static void test_player_distance(void) {
    PeReSession s;
    battle_room(&s);
    s.run.works[2][PE_RE_MEMBER_POS_X] = 0;
    s.run.works[3][PE_RE_MEMBER_POS_X] = 550;
    s.run.works[4][PE_RE_MEMBER_POS_X] = 1100;
    s.run.works[5][PE_RE_MEMBER_NFLOOR] = 0;
    s.run.works[5][PE_RE_MEMBER_POS_X] = 1650;
    s.run.works[6][PE_RE_MEMBER_POS_X] = 2200;
    PeReBattle battle = {0};
    const PeReEnemyPlacement lead = lead_at(0, 0);
    const PeReBattleRules *rules = pe_re_battle_rules("re2");
    view_mask = 0x1f;
    CHECK(!pe_re_battle_begin(&battle, &s, rules, &lead, view));
    const uint8_t expected[] = {0, 1, 2};
    CHECK(battle.initial_count == 3 && !battle.waiting_count);
    CHECK(!memcmp(battle.initial_slots, expected, sizeof expected));
    PeReBattleEvent ev[2];
    view_mask = 0;
    for (int tick = 0; tick < 35; ++tick)
        CHECK(!pe_re_battle_step(&battle, &s, 0, 0, 1, view, ev, 2));
    CHECK(battle.alert[3] == 35);
    for (int tick = 0; tick < 100; ++tick)
        CHECK(!pe_re_battle_step(&battle, &s, 0, 0, 0, view, ev, 2));
    CHECK(battle.alert[3] == 35);
    CHECK(pe_re_battle_step(&battle, &s, 0, 0, 1, view, ev, 2) == 2);
    CHECK(ev[0].slot == 3 && ev[1].slot == 4 && !battle.foe[4].visible);

    pe_re_battle_init(&battle);
    battle.reachable = blocked_desk;
    CHECK(!pe_re_battle_begin(&battle, &s, rules, &lead, view));
    CHECK(battle.joined == 2 && battle.foe[1].state == PE_RE_BATTLE_FOE_NONE);
    CHECK(!pe_re_battle_step(&battle, &s, 0, 0, 1, view, ev, 2));
    CHECK(battle.alert[3] == 1 && !battle.alert[1]);
    CHECK(!pe_re_battle_step(&battle, &s, -2000, 0, 1, view, ev, 2));
    CHECK(!battle.alert[3]);
    battle.reachable = NULL;
    CHECK(pe_re_battle_step(&battle, &s, 0, 0, 1, view, ev, 2) == 1 && ev[0].slot == 1);

    PeReBattleRules small = *rules;
    small.game = "fixture";
    small.encounter_radius = small_radius;
    small.alert_radius = 0;
    const PeReBattleRules *providers[] = {rules, &small, &small};
    CHECK(pe_re_battle_lookup(providers, 2, "fixture") == &small);
    CHECK(!pe_re_battle_lookup(providers, 3, "fixture"));
    CHECK(!pe_re_battle_lookup(providers, 2, "unknown"));
    small.game = "re2"; /* exercise contact-only rules against the same room */
    pe_re_battle_init(&battle);
    CHECK(!pe_re_battle_begin(&battle, &s, &small, &lead, view));
    CHECK(battle.initial_count == 1);
    CHECK(pe_re_battle_step(&battle, &s, 500, 0, 1, view, ev, 2) == 1 && ev[0].slot == 1);
    free(s.logic);
}

static int investigation_steps;
static void investigate(PeReSession *s, PeReEnemyPlacement *enemies, int count, double x, double z, int floor) {
    (void)s;
    CHECK(count == 1 && enemies[0].slot == 1 && x == 100 && z == 0 && floor == 0);
    ++investigation_steps;
}

static void test_recovery_and_spacing(void) {
    PeAttackPace pace = {.gap = 24};
    CHECK(pe_attack_ready(&pace, 10));
    pe_attack_started(&pace, 10);
    CHECK(!pe_attack_ready(&pace, 10) && !pe_attack_ready(&pace, 33));
    CHECK(pe_attack_ready(&pace, 34));
    pe_attack_started(&pace, (unsigned)-10);
    CHECK(!pe_attack_ready(&pace, 13) && pe_attack_ready(&pace, 14));
    pace.gap = 0;
    CHECK(pe_attack_ready(&pace, pace.last));
    CHECK(!pe_crowd_clear(0, 0, 10, 0, 5, 0, 2));
    CHECK(pe_crowd_clear(0, 0, 10, 0, 5, 2, 2));
    CHECK(pe_crowd_clear(0, 0, -1, 0, 1, 0, 2));
    CHECK(!pe_crowd_clear(0, 0, 1, 0, 1, 0, 2));
    PeReSession s;
    battle_room(&s);
    PeReBattleRules rules = *pe_re_battle_rules("re2");
    CHECK(rules.victory_ticks == 60);
    rules.max_foes = 1;
    const PeReEnemyPlacement lead = lead_at(0, 10), next = lead_at(1, 110);
    for (unsigned ticks = 0; ticks <= 3; ticks += 3) {
        PeReBattle b = {0};
        rules.victory_ticks = ticks;
        CHECK(!pe_re_battle_begin(&b, &s, &rules, &lead, view));
        pe_re_battle_foe_died(&b, 0);
        pe_re_battle_end(&b, &s, 0);
        CHECK(b.victory_left == ticks);
        for (unsigned i = 0; i < ticks; ++i) {
            CHECK(pe_re_battle_field(&b, &s, &rules, &next, 1, 0, 0, 0) == 2);
            CHECK(!b.field_ready);
        }
        pe_re_battle_field(&b, &s, &rules, &next, 1, 0, 0, 0);
        CHECK(b.field_ready == 2);
    }
    free(s.logic);
}

static void test_actor_transfer(void) {
    PeReSession s;
    battle_room(&s);
    PeReBattle b = {0};
    PeReBattleRules rules = *pe_re_battle_rules("re2");
    rules.max_foes = 2;
    const PeReEnemyPlacement lead = lead_at(0, 10);
    uint8_t order[2];
    CHECK(!pe_re_battle_begin(&b, &s, &rules, &lead, view));
    CHECK(pe_re_battle_handoff(&b, 0, 0) && pe_re_battle_handoff(&b, 1, 0));
    CHECK(b.joined == 2 && !pe_re_battle_target_order(&b, order, 2));
    pe_re_battle_foe_died(&b, 0);
    CHECK(b.joined == 2 && pe_re_battle_handoff(&b, 0, 1));
    CHECK(!pe_re_battle_handoff(&b, 0, 1));
    CHECK(pe_re_battle_target_order(&b, order, 2) == 1 && order[0] == 0);
    CHECK(pe_re_battle_reject(&b, 1) && !b.pending_actors);
    CHECK(!pe_re_battle_handoff(&b, 1, 1));
    PeReBattleEvent event;
    CHECK(pe_re_battle_step(&b, &s, 0, 0, 1, view, &event, 1) == 1);
    CHECK(pe_re_battle_handoff(&b, event.slot, 0));
    pe_re_battle_end(&b, &s, 1);
    CHECK(!b.pending_actors && !pe_re_battle_handoff(&b, event.slot, 1));
    free(s.logic);
}

static void test_field_awareness(void) {
    PeReSession s;
    battle_room(&s);
    const PeReBattleRules *rules = pe_re_battle_rules("re2");
    PeReBattle b = {0};
    PeReEnemyPlacement enemies[] = {lead_at(0, 1700), lead_at(1, 2000), lead_at(2, 550)};
    b.reachable = blocked_desk;
    for (int tick = 0; tick < 35; ++tick) {
        CHECK(pe_re_battle_field(&b, &s, rules, enemies, 3, 0, 0, 0) == 3);
        CHECK(!b.field_ready);
    }
    enemies[1].x = 2600;
    CHECK(pe_re_battle_field(&b, &s, rules, enemies, 3, 0, 0, 0) == 1);
    CHECK(b.field_ready == 1 && !b.alert[1]);
    enemies[0].killed_flag++;
    CHECK(pe_re_battle_field(&b, &s, rules, enemies, 3, 0, 0, 0) == 1);
    CHECK(!b.field_ready && b.alert[0] == 1);
    b.reachable = NULL;
    pe_re_battle_field(&b, &s, rules, enemies, 3, 0, 0, 0);
    CHECK(b.field_ready == 4);
    b.grace[2].frames = 3;
    pe_re_battle_field(&b, &s, rules, enemies, 3, 0, 0, 0);
    CHECK(!b.field_ready);
    ++s.room;
    pe_re_battle_field(&b, &s, rules, enemies, 3, 0, 0, 0);
    CHECK(b.alert[0] == 1 && b.field_ready == 4);
    b.grace[0] = (PeReBattleGrace){.frames = 100, .escapes = 3};
    b.investigating[0] = 50;
    b.alert[0] = 35;
    ++s.run.em_generation[0]; /* same slot, kind and flag, different actor */
    pe_re_battle_field(&b, &s, rules, enemies, 3, 0, 0, 0);
    CHECK(!b.grace[0].frames && !b.grace[0].escapes && !b.investigating[0]);
    CHECK(b.alert[0] == 1 && !(b.field_ready & 1));
    free(s.logic);
}

static void test_noise_and_rejection(void) {
    PeReSession s;
    battle_room(&s);
    PeReBattleRules rules = *pe_re_battle_rules("re2");
    rules.chase_step = investigate;
    rules.investigate_ticks = 3;
    s.run.works[3][PE_RE_MEMBER_POS_X] = 4100; /* exactly at the hearing limit */
    s.run.works[4][PE_RE_MEMBER_POS_X] = 4101;
    s.run.works[6][PE_RE_MEMBER_POS_X] = 6000;
    const PeReEnemyPlacement lead = lead_at(0, 10);
    PeReBattle b = {0};
    PeReBattleEvent ev[2];
    CHECK(!pe_re_battle_begin(&b, &s, &rules, &lead, view));
    CHECK(!pe_re_battle_step(&b, &s, 0, 0, 1, view, ev, 2));
    CHECK(!investigation_steps);
    pe_re_battle_noise(&b, 100, 0);
    CHECK(!pe_re_battle_step(&b, &s, -500, 0, 0, view, ev, 2));
    CHECK(b.sound_pending && !investigation_steps);
    CHECK(!pe_re_battle_step(&b, &s, -500, 0, 1, view, ev, 2));
    CHECK(b.investigating[1] == 2 && s.run.em_alerted[1] && !s.run.em_alerted[2]);
    CHECK(!b.investigating[3] && !b.investigating[4]);
    CHECK(!pe_re_battle_step(&b, &s, -500, 0, 0, view, ev, 2));
    CHECK(b.investigating[1] == 2);
    for (int i = 0; i < 5; ++i) CHECK(!pe_re_battle_step(&b, &s, -500, 0, 1, view, ev, 2));
    CHECK(investigation_steps == 3 && !b.investigating[1] && b.joined == 1);
    rules.chase_step = NULL;
    s.run.works[3][PE_RE_MEMBER_POS_X] = 100;
    CHECK(pe_re_battle_step(&b, &s, 0, 0, 1, view, ev, 2) == 1 && ev[0].slot == 1);
    CHECK(pe_re_battle_reject(&b, 1) && !pe_re_battle_reject(&b, 1));
    CHECK(b.joined == 1 && b.foe[1].state == PE_RE_BATTLE_FOE_LEFT);
    CHECK(!pe_re_battle_step(&b, &s, 0, 0, 1, view, ev, 2));
    pe_re_battle_foe_died(&b, 0);
    CHECK(pe_re_battle_step(&b, &s, 0, 0, 1, view, ev, 2) == 1 && ev[0].kind == PE_RE_BATTLE_EV_END);
    pe_re_battle_end(&b, &s, 0);
    CHECK(!pe_re_battle_begin(&b, &s, &rules, &lead, view));
    CHECK(b.joined == 2 && pe_re_battle_reject(&b, 1));
    CHECK(!pe_re_battle_reject(&b, 255));
    pe_re_battle_end(&b, &s, 0);
    s.run.works[3][PE_RE_MEMBER_POS_X] = 4100;
    rules.chase_step = investigate;
    CHECK(!pe_re_battle_begin(&b, &s, &rules, &lead, view));
    pe_re_battle_noise(&b, 100, 0);
    CHECK(!pe_re_battle_step(&b, &s, 0, 0, 1, view, ev, 2));
    pe_re_battle_foe_died(&b, 0);
    pe_re_battle_end(&b, &s, 0);
    PeReEnemyPlacement listener = lead_at(1, 4100);
    CHECK(pe_re_battle_field(&b, &s, &rules, &listener, 1, 0, 0, 0) == 2);
    CHECK(b.investigating[1] == 2 && !b.field_ready);
    ++s.room;
    CHECK(!pe_re_battle_field(&b, &s, &rules, &listener, 1, 0, 0, 0));
    CHECK(!b.investigating[1]);
    free(s.logic);
}

static void test_join_and_target(void) {
    PeReSession s;
    battle_room(&s);
    PeReBattleRules rules = *pe_re_battle_rules("re2");
    rules.max_foes = 2;
    s.x = -1400;
    s.run.works[6][PE_RE_MEMBER_POS_X] = 3000;
    PeReBattle battle = {0};
    const PeReEnemyPlacement lead = lead_at(0, 10);
    PeReBattleEvent ev[2];
    uint8_t slots[2];

    view_mask = 1u << 0 | 1u << 3; /* other floor excluded even if shown */
    CHECK(!pe_re_battle_begin(&battle, &s, &rules, &lead, view));
    CHECK(battle.joined == 1);
    view_mask |= 1u << 1 | 1u << 2;
    CHECK(!pe_re_battle_step(&battle, &s, 0, 0, 1, view, NULL, 0));
    CHECK(battle.joined == 1 && battle.waiting_count == 2);
    CHECK(pe_re_battle_step(&battle, &s, 0, 0, 1, view, ev, 2) == 1);
    CHECK(ev[0].kind == PE_RE_BATTLE_EV_JOIN && ev[0].slot == 1);
    CHECK(battle.joined == 2 && battle.waiting_count == 1 && battle.waiting[0] == 2);
    CHECK(battle.foe[3].state == PE_RE_BATTLE_FOE_NONE);

    s.run.works[6][PE_RE_MEMBER_POS_X] = 410;
    view_mask |= 1u << 4;
    CHECK(!pe_re_battle_step(&battle, &s, 0, 0, 0, view, ev, 2));
    CHECK(battle.waiting_count == 1); /* paused */
    CHECK(!pe_re_battle_step(&battle, &s, 0, 0, 1, view, ev, 2));
    CHECK(battle.waiting_count == 2 && battle.waiting[1] == 4);
    pe_re_battle_foe_died(&battle, 0);
    CHECK(pe_re_battle_step(&battle, &s, 0, 0, 1, view, ev, 2) == 1);
    CHECK(ev[0].kind == PE_RE_BATTLE_EV_JOIN && ev[0].slot == 2);

    pe_re_battle_foe_moved(&battle, 2, 10, 0);
    view_mask &= ~(1u << 2);
    CHECK(!pe_re_battle_step(&battle, &s, 0, 0, 0, view, ev, 2));
    CHECK(pe_re_battle_target_order(&battle, slots, 2) == 2 && slots[0] == 1 && slots[1] == 2);
    view_mask |= 1u << 2;
    CHECK(!pe_re_battle_step(&battle, &s, 0, 0, 0, view, ev, 2));
    CHECK(pe_re_battle_target_order(&battle, slots, 1) == 1 && slots[0] == 2);
    view_mask &= ~((1u << 1) | (1u << 2));
    CHECK(!pe_re_battle_step(&battle, &s, 0, 0, 0, view, ev, 2));
    CHECK(pe_re_battle_target_order(&battle, slots, 2) == 2 && slots[0] == 2 && slots[1] == 1);

    pe_re_battle_foe_died(&battle, 1);
    pe_re_battle_foe_died(&battle, 2);
    CHECK(pe_re_battle_step(&battle, &s, 0, 0, 1, view, ev, 2) == 1);
    CHECK(ev[0].kind == PE_RE_BATTLE_EV_JOIN && ev[0].slot == 4);
    pe_re_battle_foe_died(&battle, 4);
    CHECK(pe_re_battle_step(&battle, &s, 0, 0, 1, view, ev, 2) == 1);
    CHECK(ev[0].kind == PE_RE_BATTLE_EV_END);
    CHECK(!pe_re_battle_step(&battle, &s, 0, 0, 1, view, ev, 2));
    free(s.logic);
}

static const PeRe2RoomCollision *open_room_collision(void) {
    static const PeRe2RoomCollision room = {0};
    return &room;
}

static void test_live_bystander_pursuit(void) {
    PeReSession s;
    battle_room(&s);
    s.collision = open_room_collision;
    s.run.works[3][PE_RE_MEMBER_POS_X] = 3200;
    s.run.works[3][PE_RE_MEMBER_CDIR_Y] = 2048;
    s.run.works[4][PE_RE_MEMBER_POS_X] = 4500;
    s.run.works[6][PE_RE_MEMBER_POS_X] = 6000;
    const PeReEnemyPlacement lead = lead_at(0, 10);
    const PeReBattleRules *rules = pe_re_battle_rules("re2");
    PeReBattle b = {0};
    PeReBattleEvent ev[PE_RE_ENEMIES_MAX];
    CHECK(!pe_re_battle_begin(&b, &s, rules, &lead, view));
    CHECK(b.joined == 1);
    CHECK(!pe_re_battle_step(&b, &s, 0, 0, 0, view, ev, PE_RE_ENEMIES_MAX));
    CHECK(s.run.works[3][PE_RE_MEMBER_POS_X] == 3200);
    CHECK(!pe_re_battle_step(&b, &s, 0, 0, 1, view, ev, PE_RE_ENEMIES_MAX));
    CHECK(s.run.works[3][PE_RE_MEMBER_POS_X] < 3200);
    CHECK(b.foe[1].state == PE_RE_BATTLE_FOE_NONE);
    CHECK(s.run.works[4][PE_RE_MEMBER_POS_X] == 4500);
    CHECK(s.run.works[5][PE_RE_MEMBER_POS_X] == 310);
    CHECK(s.run.works[2][PE_RE_MEMBER_POS_X] == 10);
    for (int tick = 0; tick < 120 && b.joined == 1; ++tick)
        pe_re_battle_step(&b, &s, 0, 0, 1, view, ev, PE_RE_ENEMIES_MAX);
    CHECK(b.joined == 2 && b.foe[1].state == PE_RE_BATTLE_FOE_JOINED);
    free(s.logic);
}

static int chase_calls;

static void test_chase(PeReSession *s, PeReEnemyPlacement *enemies, int count, double x, double z, int floor) {
    CHECK(x == 0 && z == 0 && floor == 0);
    ++chase_calls;
    for (int i = 0; i < count; ++i) {
        CHECK(enemies[i].slot != 0 && enemies[i].slot != 3);
        enemies[i].x -= 20;
        s->run.works[2 + enemies[i].slot][PE_RE_MEMBER_POS_X] = enemies[i].x;
    }
}

static void test_pursuit_and_grace(void) {
    PeReSession s;
    battle_room(&s);
    PeReBattleRules rules = *pe_re_battle_rules("re2");
    rules.chase_step = test_chase;
    rules.encounter_radius = small_radius;
    PeReBattle battle;
    pe_re_battle_init(&battle);
    CHECK(battle.settings.seconds == 3 && battle.settings.distance == 4000 && battle.settings.halve_on_repeat);
    battle.settings = (PeReBattleSettings){.seconds = 0.1, .distance = 1000, .halve_on_repeat = 1};
    PeReEnemyPlacement lead = lead_at(0, 10);
    const PeReEnemyPlacement other = lead_at(1, 110);
    view_mask = 1;
    CHECK(!pe_re_battle_begin(&battle, &s, &rules, &lead, view));
    CHECK(!pe_re_battle_step(&battle, &s, 0, 0, 0, view, NULL, 0));
    CHECK(!chase_calls && s.run.works[3][PE_RE_MEMBER_POS_X] == 110);
    CHECK(!pe_re_battle_step(&battle, &s, 0, 0, 1, view, NULL, 0));
    CHECK(chase_calls == 1 && s.run.works[3][PE_RE_MEMBER_POS_X] == 90);
    pe_re_battle_foe_moved(&battle, 0, 55.6, -25);
    pe_re_battle_end(&battle, &s, 1);
    CHECK(s.run.works[2][PE_RE_MEMBER_POS_X] == 56 && s.run.works[2][PE_RE_MEMBER_POS_Z] == -25);
    CHECK(s.run.works[3][PE_RE_MEMBER_POS_X] == 90);
    CHECK(battle.phase == PE_RE_BATTLE_GRACE && battle.grace_frames == 6);
    CHECK(!pe_re_battle_encounter_allowed_for(&battle, &s, 0));
    CHECK(pe_re_battle_encounter_allowed_for(&battle, &s, 1));
    CHECK(pe_re_battle_begin(&battle, &s, &rules, &lead, view) == -1);
    CHECK(!pe_re_battle_begin(&battle, &s, &rules, &other, NULL));
    pe_re_battle_foe_died(&battle, 1);
    pe_re_battle_end(&battle, &s, 0);
    CHECK(battle.phase == PE_RE_BATTLE_GRACE);
    for (int frame = 0; frame < 5; ++frame)
        CHECK(!pe_re_battle_step(&battle, &s, 0, 0, 1, view, NULL, 0));
    CHECK(!pe_re_battle_encounter_allowed_for(&battle, &s, 0));
    CHECK(!pe_re_battle_step(&battle, &s, 0, 0, 1, view, NULL, 0));
    CHECK(pe_re_battle_encounter_allowed_for(&battle, &s, 0) && chase_calls == 1);

    lead.x = 56;
    CHECK(!pe_re_battle_begin(&battle, &s, &rules, &lead, NULL));
    pe_re_battle_end(&battle, &s, 1);
    CHECK(battle.grace_frames == 3 && battle.grace[0].distance == 500);
    CHECK(!pe_re_battle_step(&battle, &s, 556, 0, 0, view, NULL, 0));
    CHECK(pe_re_battle_encounter_allowed_for(&battle, &s, 0));

    battle.settings.halve_on_repeat = 0;
    CHECK(!pe_re_battle_begin(&battle, &s, &rules, &lead, NULL));
    pe_re_battle_end(&battle, &s, 1);
    CHECK(battle.grace_frames == 6 && battle.grace[0].distance == 1000);
    s.room++;
    CHECK(pe_re_battle_encounter_allowed_for(&battle, &s, 0));
    CHECK(!pe_re_battle_step(&battle, &s, 0, 0, 0, view, NULL, 0));
    CHECK(battle.phase == PE_RE_BATTLE_IDLE && !battle.grace[0].escapes);

    /* a new session's director keeps the settings and nothing of the battle before (T0-3) */
    CHECK(!pe_re_battle_begin(&battle, &s, &rules, &lead, NULL));
    pe_re_battle_end(&battle, &s, 1);
    CHECK(battle.phase == PE_RE_BATTLE_GRACE && battle.grace_frames > 0 && battle.grace[0].escapes);
    CHECK(!pe_re_battle_begin(&battle, &s, &rules, &other, NULL));
    CHECK(battle.phase != PE_RE_BATTLE_IDLE && battle.room == (uint32_t)s.room);
    pe_re_battle_reset(&battle);
    CHECK(battle.phase == PE_RE_BATTLE_IDLE && !battle.grace_frames && !battle.joined);
    CHECK(!battle.room && !battle.stage);
    for (int i = 0; i < PE_RE_ENEMIES_MAX; ++i)
        CHECK(!battle.grace[i].escapes && !battle.grace[i].distance);
    CHECK(battle.settings.seconds == 0.1 && battle.settings.distance == 1000 && !battle.settings.halve_on_repeat);
    CHECK(pe_re_battle_encounter_allowed_for(&battle, &s, 0) && pe_re_battle_encounter_allowed_for(&battle, &s, 1));
    CHECK(!pe_re_battle_begin(&battle, &s, &rules, &lead, NULL));
    pe_re_battle_end(&battle, &s, 1);
    free(s.logic);
}

static void test_boss_rules(void) {
    const PeReBattleRules *rules = pe_re_battle_rules("re2");
    PeReSession s;
    battle_room(&s);
    PeReBossFight fight;
    CHECK(!rules->boss(&s, &fight));
    s.stage = 6;
    s.room = 2;
    s.run.works[2][PE_RE_MEMBER_ID] = 0x2b;
    s.run.works[2][PE_RE_MEMBER_SCE_FREE0] = 3;
    CHECK(rules->boss(&s, &fight) && fight.lead.slot == 0 &&
          fight.effect == PE_RE_BOSS_LAUNCHER && !fight.needs_choice);
    {
        PeReBattle b;
        pe_re_battle_init(&b);
        CHECK(!pe_re_battle_begin(&b, &s, rules, &fight.lead, view));
        CHECK(b.boss_fight && b.initial_count == 1 && b.initial_slots[0] == 0);
    }
    s.stage = 3;
    s.room = 0x0a;
    s.run.works[2][PE_RE_MEMBER_ID] = 0x23;
    s.run.works[2][PE_RE_MEMBER_SCE_FREE0] = 1;
    CHECK(!rules->boss(&s, &fight)); /* entrance command latched, clip pending */
    s.run.em_routine[0].routine = 0xFF; /* em_routine_end */
    CHECK(rules->boss(&s, &fight) && fight.needs_choice);
    s.run.alligator_chosen = 1;
    CHECK(rules->boss(&s, &fight) && fight.effect == PE_RE_BOSS_STANDARD && !fight.needs_choice);
    pe_re_flag_set(&s.progress.flags, 5, 0, 1);
    CHECK(rules->boss(&s, &fight) && fight.effect == PE_RE_BOSS_CANISTER && !fight.needs_choice);
    s.stage = 2;
    s.room = 3;
    fight.lead = (PeReEnemyPlacement){.kind = 0x28, .slot = 0};
    PeReEnemyPlacement embryo = {.kind = 0x27, .slot = 1, .killed_flag = 0xff};
    CHECK(rules->joins_boss(&s, &fight, &embryo));
    embryo.floor = 1;
    CHECK(!rules->joins_boss(&s, &fight, &embryo));
    embryo.floor = 0;
    embryo.slot = 2;
    CHECK(!rules->joins_boss(&s, &fight, &embryo));
    free(s.logic);
}

/* T0-8: what rides on the boss (pe_imp_enemy_mount_seat: RE2's G arms on its last form, by the importer's
 * mount hints) joins its fight wherever the room parks it; past the seats, or another type, it doesn't. */
static void test_boss_riders(void) {
    enum { count = 7, record_size = 22 };
    const uint8_t kinds[count] = {0x36, 0x37, 0x37, 0x37, 0x37, 0x37, 0x37};
    const uint16_t types[count] = {0, 0, 0, 0, 0, 0, 1};
    const uint8_t slots[count] = {0, 1, 2, 3, 4, 5, 6};
    uint8_t rdt[1 + count * record_size] = {0};
    PeReSession s = {.game = pe_re_game_named("re2"), .stage = 6, .room = 4};
    s.run.ran = 1;
    s.run.nenemy = count;
    for (int i = 0; i < count; ++i) {
        const unsigned at = 1 + i * record_size;
        s.run.enemy[i] = at;
        rdt[at + 2] = slots[i];
        rdt[at + 3] = kinds[i];
        rdt[at + 9] = i ? 0xff : 0;
        int16_t *work = s.run.works[2 + slots[i]];
        work[0] = 1;
        work[PE_RE_MEMBER_ID] = kinds[i];
        work[PE_RE_MEMBER_TYPE] = (int16_t)types[i];
        work[PE_RE_MEMBER_POS_X] = (int16_t)(i ? -32000 : 0);   /* 7-04 parks the arms away from G */
        work[PE_RE_MEMBER_NFLOOR] = i ? 3 : 0;
    }
    s.run.works[2][PE_RE_MEMBER_SCE_FREE0] = 1;                /* G's command hands it over */
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 1, 0, 4);
    CHECK(builder && !pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, sizeof rdt));
    s.logic = pe_imp_logic_finish(builder);
    CHECK(s.logic);
    const PeImpEnemyMount none = {0};
    CHECK(!pe_imp_add_enemy_kind("re2", 0x36, "enemy/em36") && !pe_imp_add_enemy_kind("re2", 0x37, "enemy/em37"));
    CHECK(!pe_imp_set_enemy_move_hints("re2", 0x37, (PeImpEnemyMoveHints){.mount = none}));
    const PeReBattleRules *rules = pe_re_battle_rules("re2");
    PeReBossFight fight;
    CHECK(rules->boss(&s, &fight) && fight.lead.kind == 0x36 && fight.lead.slot == 0);
    PeReBattle b;
    pe_re_battle_init(&b);
    CHECK(!pe_re_battle_begin(&b, &s, rules, &fight.lead, view));
    CHECK(b.boss_fight && b.initial_count == 1);               /* no mount hints: G alone */
    pe_re_battle_end(&b, &s, 0);
    PeImpEnemyMoveHints arms = {.mount = {.parent = 0x36, .type_mask = 0xFFF, .part = 2, .seats = 4, .unhurt = 1}};
    CHECK(!pe_imp_set_enemy_move_hints("re2", 0x37, arms));
    CHECK(pe_imp_enemy_mount_seat("re2", 0x37, 0, 1, 0x36, 0) == 0 && pe_imp_enemy_mount_seat("re2", 0x37, 0, 4, 0x36, 0) == 3);
    CHECK(pe_imp_enemy_mount_seat("re2", 0x37, 0, 5, 0x36, 0) < 0 && pe_imp_enemy_mount_seat("re2", 0x37, 1, 2, 0x36, 0) < 0);
    CHECK(pe_imp_enemy_mount_seat("re2", 0x37, 0, 1, 0x28, 0) < 0 && pe_imp_enemy_mount_seat("re2", 0x37, 0, 0, 0x36, 0) < 0);
    pe_re_battle_init(&b);
    CHECK(!pe_re_battle_begin(&b, &s, rules, &fight.lead, view));
    CHECK(b.boss_fight && b.initial_count == 5 && b.initial_slots[0] == 0);
    for (int k = 1; k < 5; ++k) CHECK(b.foe[k].state == PE_RE_BATTLE_FOE_JOINED);
    CHECK(b.foe[5].state == PE_RE_BATTLE_FOE_NONE && b.foe[6].state == PE_RE_BATTLE_FOE_NONE);
    pe_re_battle_end(&b, &s, 0);
    free(s.logic);
}

/* The one melee weapon in a slot of its own (inventory doc 13.3): Attack per preset from the game's pack, an
 * extra bag slot while carried, made when none, the first one kept, and only it locked. */
static void test_melee_slot(void) {
    const int saved = pe_re_tuning_get_preset();
    const int want[PE_RE_TUNING_PRESETS] = {22, 22, 18};   /* the sim's club 22 x baton_scale 1.0, 1.0, 0.8 */
    for (int p = 0; p < PE_RE_TUNING_PRESETS; p++) {
        pe_re_tuning_set_preset(p);
        CHECK(pe_re_melee_attack("re2") == want[p]);
        CHECK(pe_re_tuning_for("re2", p)->melee_attack == want[p]);
    }
    pe_re_tuning_set_preset(PE_RE_TUNING_PE_RPG);
    const uint8_t none[4] = {0, 0, 0, 0}, two[4] = {0, 1, 0, 1};
    PeReMeleePlan plan = pe_re_melee_plan("re2", none, 4);
    CHECK(plan.action == PE_RE_MELEE_MAKE && plan.at == -1 && plan.attack == 22 && plan.extra_slots == 1);
    CHECK(!pe_re_melee_locked(&plan, 0));
    plan = pe_re_melee_plan("re2", NULL, 0);                 /* an empty bag still gets one */
    CHECK(plan.action == PE_RE_MELEE_MAKE && plan.extra_slots == 1);
    plan = pe_re_melee_plan("re2", two, 4);                  /* the first is the slot's; the other is an item */
    CHECK(plan.action == PE_RE_MELEE_KEEP && plan.at == 1 && plan.extra_slots == 1);
    CHECK(pe_re_melee_locked(&plan, 1) && !pe_re_melee_locked(&plan, 3) && !pe_re_melee_locked(&plan, -1));
    plan = pe_re_melee_plan("re3", two, 4);                  /* a game with no melee slot changes nothing */
    CHECK(plan.action == PE_RE_MELEE_OFF && plan.at == -1 && plan.attack == 0 && plan.extra_slots == 0);
    CHECK(!pe_re_melee_locked(&plan, 1) && !pe_re_melee_locked(NULL, 1));
    CHECK(pe_re_melee_attack(NULL) == 0);
    pe_re_tuning_set_preset(saved);
}

/* Inventory build step 4: the HP cut and the level band's lower half (doc 13.4) */
static void test_level_band(void) {
    const PeReCombatTuning *classic = pe_re_tuning_for("re2", PE_RE_TUNING_CLASSIC);
    const PeReCombatTuning *rpg = pe_re_tuning_for("re2", PE_RE_TUNING_PE_RPG);
    const PeReCombatTuning *hard = pe_re_tuning_for("re2", PE_RE_TUNING_SURVIVAL_HARD);
    static const float cut[PE_RE_TUNING_STAGES] = {0.94f, 0.91f, 0.87f, 0.84f, 0.84f, 0.81f, 0.81f, 0.81f};
    for (int st = 0; st < PE_RE_TUNING_STAGES; st++) {
        CHECK(rpg->hp_cut[st] == cut[st] && hard->hp_cut[st] == cut[st] && classic->hp_cut[st] == 0.0f);
        CHECK(classic->expected_level[st] == 0);
    }
    /* the middle of a stage: stage 1 from level 1 to 7, stage 3 from 13 to 18 */
    CHECK(pe_re_tuning_expected_level(rpg, 0) == 4.0f && pe_re_tuning_expected_level(rpg, 2) == 15.5f);
    CHECK(pe_re_tuning_expected_level(rpg, 99) == 33.0f && pe_re_tuning_expected_level(classic, 2) == 0.0f);
    /* RPG: 3 levels either side change nothing, then 5% a level, at most 25%; nothing above the band */
    CHECK(pe_re_tuning_band_scale(rpg, 2, 13) == 1.0f && pe_re_tuning_band_scale(rpg, 2, 30) == 1.0f);
    CHECK(fabsf(pe_re_tuning_band_scale(rpg, 2, 12) - 0.975f) < 1e-5f);
    CHECK(fabsf(pe_re_tuning_band_scale(rpg, 2, 8) - 0.775f) < 1e-5f);
    CHECK(fabsf(pe_re_tuning_band_scale(rpg, 2, 3) - 0.75f) < 1e-5f);
    CHECK(pe_re_tuning_band_scale(rpg, 0, 1) == 1.0f);       /* stage 1's band starts at level 1 */
    CHECK(pe_re_tuning_band_scale(rpg, 2, 0) == 1.0f);       /* level not known: no band */
    /* Hard: narrower (2) and weaker (4% a level, at most 15%); Classic and other games: none */
    CHECK(fabsf(pe_re_tuning_band_scale(hard, 2, 12) - 0.94f) < 1e-5f);
    CHECK(fabsf(pe_re_tuning_band_scale(hard, 2, 3) - 0.85f) < 1e-5f);
    CHECK(pe_re_tuning_band_scale(classic, 2, 3) == 1.0f && pe_re_tuning_band_scale(NULL, 2, 3) == 1.0f);
    CHECK(pe_re_tuning_band_scale(pe_re_tuning_active("re3"), 2, 3) == 1.0f);
    /* together: HP x stage scale x cut x band; EXP never changes with the level (no catch-up) */
    int hp = 0, exp = 0, hp_in = 0, exp_in = 0;
    pe_re_tuning_enemy_stats_at(rpg, 2, 0, 8, 100, 10, &hp, &exp);
    pe_re_tuning_enemy_stats_at(rpg, 2, 0, 16, 100, 10, &hp_in, &exp_in);
    CHECK(hp == 189 && hp_in == 244 && exp == 35 && exp_in == 35);
    pe_re_tuning_enemy_stats_at(rpg, 5, 1, 1, 900, 150, &hp, &exp);  /* bosses too, down to the cap */
    CHECK(hp == 1312 && exp == 43500);
    pe_re_tuning_enemy_stats_at(classic, 5, 1, 1, 900, 150, &hp, &exp);
    CHECK(hp == 900 && exp == 150);
}

/* Inventory build step 3: the BP shop's prices, bag cap and kill BP per preset (doc 13.3) */
static void test_bp_shop(void) {
    const int saved = pe_re_tuning_get_preset();
    static const int gun[PE_RE_TUNING_PRESETS] = {0, 100, 150}, melee[PE_RE_TUNING_PRESETS] = {0, 50, 75};
    static const int cap[PE_RE_TUNING_PRESETS] = {0, 20, 16};
    for (int p = 0; p < PE_RE_TUNING_PRESETS; p++) {
        pe_re_tuning_set_preset(p);
        CHECK(pe_re_shop_price("re2", PE_RE_BUY_GUN_ATTACK) == gun[p]);
        CHECK(pe_re_shop_price("re2", PE_RE_BUY_MELEE_ATTACK) == melee[p]);
        CHECK(pe_re_shop_price("re2", PE_RE_BUY_CAPACITY) == gun[p]);    /* bag steps cost what gun points do */
        CHECK(pe_re_shop_price("re2", PE_RE_BUY_OTHER) == gun[p]);
        CHECK(pe_re_shop_open("re2") == (p != PE_RE_TUNING_CLASSIC));
        CHECK(pe_re_tuning_for("re2", p)->bag_cap == cap[p]);
        CHECK(pe_re_shop_bag_ok("re2", cap[p]) == (p != PE_RE_TUNING_CLASSIC));
        CHECK(!pe_re_shop_bag_ok("re2", cap[p] + 1));                    /* past the cap, and Classic: never */
        /* kills: the pack's guesses where there's a shop, Hard paying what RPG pays; Classic none */
        CHECK(pe_re_kill_points("re2", 0x10) == (p ? 12 : 0) && pe_re_kill_points("re2", 0x1F) == (p ? 12 : 0));
        CHECK(pe_re_kill_points("re2", 0x22) == (p ? 40 : 0) && pe_re_kill_points("re2", 0x24) == (p ? 60 : 0));
        CHECK(pe_re_kill_points("re2", 0x2A) == (p ? 100 : 0) && pe_re_kill_points("re2", 0x30) == (p ? 400 : 0));
        CHECK(pe_re_kill_points("re2", 0x36) == (p ? 500 : 0));
    }
    pe_re_tuning_set_preset(PE_RE_TUNING_PE_RPG);
    CHECK(pe_re_shop_price("re2", PE_RE_BUY_KINDS) == 0 && pe_re_shop_price("re2", -1) == 0);
    CHECK(pe_re_kill_points("re2", 0x35) == 0 && pe_re_kill_points("re2", -1) == 0);   /* a part: no kill */
    /* a game with no pack has no shop and pays nothing */
    CHECK(!pe_re_shop_open("re3") && pe_re_shop_price("re3", PE_RE_BUY_GUN_ATTACK) == 0);
    CHECK(!pe_re_shop_bag_ok("re3", 10) && pe_re_kill_points("re3", 0x10) == 0);
    CHECK(!pe_re_shop_open(NULL) && pe_re_kill_points(NULL, 0x10) == 0);
    pe_re_tuning_set_preset(saved);
}

/* The rare bullet drop (pe_re_drops.h, inventory design 11.2): per preset how often, only ammo for a gun
 * Aya carries, never anything outside the pack's table; and RE-Play turns the host's extras off. */
static int carried_all(uint16_t item, void *user) { (void)item, (void)user; return 1; }
static int carried_none(uint16_t item, void *user) { (void)item, (void)user; return 0; }
static int carried_one(uint16_t item, void *user) { return item == *(const uint16_t *)user; }
static void test_rare_drop(void) {
    const int saved = pe_re_tuning_get_preset();
    static const unsigned expect_one_in[PE_RE_TUNING_PRESETS] = {0, 30, 60};
    enum { KILLS = 60000 };
    for (int p = 0; p < PE_RE_TUNING_PRESETS; p++) {
        pe_re_tuning_set_preset(p);
        const PeReCombatTuning *t = pe_re_tuning_active("re2");
        CHECK(t->drop_one_in == expect_one_in[p]);
        CHECK(!t->host_rewards && !t->host_shop);        /* no PE extras, no Requisition on any preset */
        uint32_t rng = 1234u + (uint32_t)p;
        unsigned drops = 0, by_item[3] = {0}, rounds = 0;
        for (int k = 0; k < KILLS; k++) {
            PeReDrop d;
            if (!pe_re_drop_roll_game("re2", &rng, carried_all, NULL, &d)) continue;
            drops++, rounds += d.rounds;
            if (d.item == 0x14) { by_item[0]++; CHECK(d.rounds >= 4 && d.rounds <= 8); }
            else if (d.item == 0x15) { by_item[1]++; CHECK(d.rounds >= 2 && d.rounds <= 3); }
            else if (d.item == 0x16) { by_item[2]++; CHECK(d.rounds >= 1 && d.rounds <= 2); }
            else CHECK(!"a drop outside RE2's table");
        }
        if (!expect_one_in[p]) { CHECK(drops == 0); continue; }   /* Classic: RE2 drops nothing */
        const unsigned want = KILLS / expect_one_in[p];
        CHECK(drops > want * 85 / 100 && drops < want * 115 / 100);
        CHECK(by_item[0] > by_item[1] && by_item[1] > by_item[2]);   /* mostly handgun bullets */
        CHECK(by_item[0] * 100 / drops > 55 && by_item[0] * 100 / drops < 78);   /* 6 of 9 */
        /* nothing for a player with no gun; only the carried gun's ammo when she has one gun */
        uint32_t r2 = 99u;
        for (int k = 0; k < 3000; k++) {
            PeReDrop d;
            CHECK(!pe_re_drop_roll_game("re2", &r2, carried_none, NULL, &d));
        }
        const uint16_t magnum = 0x16;
        unsigned only = 0;
        for (int k = 0; k < 6000; k++) {
            PeReDrop d;
            if (pe_re_drop_roll_game("re2", &r2, carried_one, (void *)&magnum, &d)) { only++; CHECK(d.item == magnum); }
        }
        CHECK(only > 0);
    }
    /* a made-up game's table: always, one entry, rounds fixed; a 0 chance or an empty table never */
    static const PeReDropEntry mine[] = {{0x77, 5, 5, 1}};
    const PeReDropRules rules = {mine, 1};
    uint32_t rng = 0;   /* a 0 seed still runs */
    PeReDrop d = {0, 0};
    CHECK(pe_re_drop_roll(&rules, 1, &rng, NULL, NULL, &d) && d.item == 0x77 && d.rounds == 5 && rng != 0);
    CHECK(!pe_re_drop_roll(&rules, 0, &rng, NULL, NULL, &d));
    const PeReDropRules empty = {NULL, 0};
    CHECK(!pe_re_drop_roll(&empty, 1, &rng, NULL, NULL, &d) && !pe_re_drop_roll(NULL, 1, &rng, NULL, NULL, &d));
    /* a game without a pack, or the neutral profile: no drop, no host extras */
    pe_re_tuning_set_preset(PE_RE_TUNING_PE_RPG);
    CHECK(!pe_re_drop_roll_game("re3", &rng, carried_all, NULL, &d) && !pe_re_drop_roll_game(NULL, &rng, carried_all, NULL, &d));
    CHECK(!pe_re_tuning_active("re3")->host_rewards && !pe_re_tuning_active("re3")->host_shop);
    pe_re_tuning_set_preset(saved);
}

static void test_combat_tuning(void) {
    const int saved = pe_re_tuning_get_preset();
    CHECK(pe_re_tuning_preset_count() == PE_RE_TUNING_PRESETS);
    CHECK(strcmp(pe_re_tuning_preset_name(PE_RE_TUNING_CLASSIC), "Classic RE2") == 0);
    CHECK(strcmp(pe_re_tuning_preset_name(PE_RE_TUNING_PE_RPG), "RPG Balanced") == 0);
    CHECK(strcmp(pe_re_tuning_preset_name(PE_RE_TUNING_SURVIVAL_HARD), "Survival Hard") == 0);

    /* Unknown games get a neutral 1.0x profile even when RPG preset is selected. */
    pe_re_tuning_set_preset(PE_RE_TUNING_PE_RPG);
    const PeReCombatTuning *other = pe_re_tuning_active("re3");
    int hp = 0, exp = 0;
    pe_re_tuning_enemy_stats(other, 5, 1, 500, 80, &hp, &exp);
    CHECK(hp == 500 && exp == 80 && pe_re_tuning_hearing_scale(other, 0) == 1.0f);

    /* Classic RE2 leaves RE2 life, EXP, ammo, and headshots vanilla. */
    const PeReCombatTuning *classic = pe_re_tuning_for("re2", PE_RE_TUNING_CLASSIC);
    pe_re_tuning_enemy_stats(classic, 5, 1, 900, 150, &hp, &exp);
    CHECK(hp == 900 && exp == 150 && classic->attack_gap_ticks == 0 && pe_re_tuning_hearing_scale(classic, 0) == 1.0f);
    int hs = 0, decap = 0;
    CHECK(pe_re_tuning_eval_headshot(classic, PE_RE_WCLASS_SHOTGUN, 0, 1, 40, 80, 0, 0, 20, &hs, &decap) == 20);
    CHECK(!hs && !decap);

    /* Parasite Eve RPG: St 1 slows EXP + tighter hearing; St 6 boosts EXP for Liberate + scales boss HP. */
    const PeReCombatTuning *rpg = pe_re_tuning_for("re2", PE_RE_TUNING_PE_RPG);
    /* with the HP cut for PE gun upgrades BP doesn't buy back (inventory doc 13.4): 0.94 at stage 1, 0.81 at 6 */
    pe_re_tuning_enemy_stats(rpg, 0, 0, 80, 13, &hp, &exp);
    CHECK(hp == 113 && exp == 3);
    pe_re_tuning_enemy_stats(rpg, 5, 1, 900, 150, &hp, &exp);
    CHECK(hp == 1750 && exp == 43500);
    CHECK(pe_re_tuning_hearing_scale(rpg, 0) < 0.6f && rpg->attack_gap_ticks == 42);
    CHECK(pe_re_tuning_ammo_count(rpg, 15) == 15);

    /* Headshot hit, miss, boss cap, and zombie decapitation. */
    CHECK(pe_re_tuning_eval_headshot(rpg, PE_RE_WCLASS_HANDGUN, 0, 1, 120, 120, 50, 0, 30, &hs, &decap) == 30 && !hs);
    CHECK(pe_re_tuning_eval_headshot(rpg, PE_RE_WCLASS_HANDGUN, 0, 1, 120, 120, 5, 99, 30, &hs, &decap) == 56 && hs && !decap);
    CHECK(pe_re_tuning_eval_headshot(rpg, PE_RE_WCLASS_SHOTGUN, 0, 1, 80, 120, 5, 10, 30, &hs, &decap) == 80 && hs && decap);
    /* Bosses cap the headshot bonus at 65% and can never be decapitated. */
    CHECK(pe_re_tuning_eval_headshot(rpg, PE_RE_WCLASS_RIFLE, 1, 1, 100, 1000, 5, 0, 100, &hs, &decap) == 181 && hs && !decap);

    /* Survival Hard: 0.8x ammo pickup scaling (min 1) and tighter attack_gap. */
    const PeReCombatTuning *hard = pe_re_tuning_for("re2", PE_RE_TUNING_SURVIVAL_HARD);
    CHECK(pe_re_tuning_ammo_count(hard, 15) == 12 && pe_re_tuning_ammo_count(hard, 1) == 1);
    CHECK(hard->attack_gap_ticks == 30);

    /* Ammo carry cap (inventory doc 5.3): RE2's one case slot (Item_max: 250 handgun bullets, 240 bolts) times
     * the preset, never above PE's 999; a pickup that doesn't fit stays whole. */
    static const struct { int preset, bullets, bolts; } k_caps[] = {
        {PE_RE_TUNING_CLASSIC, 250, 240}, {PE_RE_TUNING_PE_RPG, 500, 480}, {PE_RE_TUNING_SURVIVAL_HARD, 250, 240},
    };
    for (size_t i = 0; i < sizeof k_caps / sizeof *k_caps; i++) {
        pe_re_tuning_set_preset(k_caps[i].preset);
        CHECK(pe_re_ammo_carry_cap("re2", 0x14) == k_caps[i].bullets && pe_re_ammo_carry_cap("re2", 0x1D) == k_caps[i].bolts);
        CHECK(pe_re_ammo_fits("re2", 0x14, k_caps[i].bullets - 15, 15) && !pe_re_ammo_fits("re2", 0x14, k_caps[i].bullets - 14, 15));
        CHECK(!pe_re_ammo_fits("re2", 0x14, k_caps[i].bullets + 1, 0));
    }
    CHECK(pe_re_ammo_carry_cap("re3", 0x14) == PE_RE_AMMO_CEILING);        /* a game that gives no stack size */
    CHECK(pe_re_tuning_ammo_cap(NULL, 250) == PE_RE_AMMO_CEILING && pe_re_tuning_ammo_cap(rpg, 0) == PE_RE_AMMO_CEILING);
    CHECK(pe_re_tuning_ammo_cap(rpg, 900) == PE_RE_AMMO_CEILING);          /* 2 x 900 is past 999 */

    pe_re_tuning_set_preset(saved);
}

int main(void) {
    test_anchor();
    test_round_trip();
    test_battle_scale();
    test_re2_rules();
    test_begin();
    test_player_distance();
    test_join_and_target();
    test_recovery_and_spacing();
    test_actor_transfer();
    test_field_awareness();
    test_noise_and_rejection();
    test_pursuit_and_grace();
    test_live_bystander_pursuit();
    test_boss_rules();
    test_boss_riders();
    test_combat_tuning();
    test_melee_slot();
    test_bp_shop();
    test_level_band();
    test_rare_drop();
    puts("RE battle T1-T4, T6-T11 and combat tuning passed");
    return 0;
}
