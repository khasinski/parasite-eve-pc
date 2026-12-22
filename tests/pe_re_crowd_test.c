/* T1-5: pursuit and joining against real collision (docs/RE_PLAY_COMBAT_AGGRO.md): every walker gets
 * round furniture when there is a way, a locked door and another floor keep a foe out, a full room fills
 * the battle's places in turn, and a crowd's attacks start apart. Made-up rooms, no disc. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_crowd.h"
#include "pe_imp_enemy.h"
#include "pe_re_battle.h"
#include "re_encounter_rooms.h"
#include "re_host.h"

const ReHost *re_host(void) { return NULL; }

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr); exit(1); } } while (0)

static unsigned s_seed;
static unsigned rnd(unsigned n) { s_seed = s_seed * 1103515245u + 12345u; return (s_seed >> 16) % n; }

static int clear(const PeRe2RoomCollision *r, double radius, double x, double z, double tx, double tz) {
    const int n = (int)(hypot(tx - x, tz - z) / 90) + 1;
    for (int i = 1; i <= n; ++i)
        if (pe_imp_re2_blocked_on(r, 0, x + (tx - x) * i / n, z + (tz - z) * i / n, radius)) return 0;
    return 1;
}

/* The answer worked out another way: a flood over 100-unit cells. The way's length, or -1. */
static double way(const PeRe2RoomCollision *r, double radius, double x, double z, double tx, double tz) {
    enum { G = 81, STEP = 100, HALF = 4000 };
    static short dist[G * G];
    static int queue[G * G];
    static const int dx[] = {1, 0, -1, 0}, dz[] = {0, 1, 0, -1};
    int head = 0, tail = 0;
    memset(dist, -1, sizeof dist);
    queue[tail] = (int)lround((z + HALF) / STEP) * G + (int)lround((x + HALF) / STEP);
    dist[queue[tail++]] = 0;
    while (head < tail) {
        const int at = queue[head++], c = at % G, w = at / G;
        const double ax = c * STEP - HALF, az = w * STEP - HALF;
        if (hypot(ax - tx, az - tz) < 1100 && clear(r, radius, ax, az, tx, tz)) return dist[at] * (double)STEP;
        for (int k = 0; k < 4; ++k) {
            const int cc = c + dx[k], ww = w + dz[k];
            if (cc < 0 || ww < 0 || cc >= G || ww >= G || dist[ww * G + cc] >= 0 ||
                pe_imp_re2_blocked_on(r, 0, cc * STEP - HALF, ww * STEP - HALF, radius)) continue;
            dist[ww * G + cc] = (short)(dist[at] + 1);
            queue[tail++] = ww * G + cc;
        }
    }
    return -1;
}

static void put_box(PeRe2RoomCollision *r, int x0, int z0, int x1, int z1) {
    const unsigned i = r->count++;
    r->entries[i] = (PeRe2Collider){x0, z0, x1, z1, 0, 0, 1, 0x8000, (uint16_t)i};
}

/* 1. Rooms of random furniture. Before the kept way round, 40 of these 1,350 walkers never arrived:
 * they swung between two ways round one desk, or froze where rounding put them inside a corner. The few
 * allowed below are what is left: ways the 400-unit grid misses, and the slowest turners. */
static void test_furniture(void) {
    static const struct { uint8_t kind; int radius, speed, most_late; const char *name; } walkers[] = {
        {0x10, 240, 22, 2, "zombie"}, {0x20, 210, 62, 0, "dog"}, {0x22, 310, 44, 0, "Licker"},
        {0x24, 310, 44, 3, "enhanced Licker"}, {0x25, 420, 54, 0, "spider"}, {0x2e, 340, 26, 4, "ivy"},
    };
    static PeRe2RoomCollision room;
    static PeReSession s;
    for (size_t k = 0; k < sizeof walkers / sizeof *walkers; ++k) {
        const int radius = walkers[k].radius;
        int rooms = 0, late = 0;
        for (unsigned seed = 1; seed <= 600; ++seed) {
            s_seed = seed * 7919u;
            room.count = 0;
            for (int i = 2 + (int)rnd(6); i > 0; --i) {
                const int w = 200 + (int)rnd(1500), d = 200 + (int)rnd(1500);
                const int x = -2600 + (int)rnd(5200), z = -2600 + (int)rnd(5200);
                put_box(&room, x, z, x + w, z + d);
            }
            const double ax = -1800 + (int)rnd(400), az = -400 + (int)rnd(800);
            const int ex = 1400 + (int)rnd(700), ez = -600 + (int)rnd(1200);
            if (pe_imp_re2_blocked_on(&room, 0, ax, az, radius + 80) ||
                pe_imp_re2_blocked_on(&room, 0, ex, ez, radius + 80)) continue;
            const double length = way(&room, radius + 80, ex, ez, ax, az);
            if (length < 0 || length > 5000) continue;
            ++rooms;
            memset(&s, 0, sizeof s);
            s.game = pe_re_game_named("re2"), s.stage = 1, s.room = 4;
            s.run.works[2][0] = 1, s.run.works[2][PE_RE_MEMBER_ID] = walkers[k].kind, s.run.em_alerted[0] = 1;
            PeReEnemyPlacement e = {.kind = walkers[k].kind, .killed_flag = 1, .x = (int16_t)ex, .z = (int16_t)ez, .dir = 2048};
            int left = (int)(4 * (length + 1500) / walkers[k].speed) + 400;
            for (; left > 0 && s.enemy_state[0] != PE_RE_ENEMY_CLOSE; --left) {
                pe_re_session_chase(&s, &room, &e, 1, ax, az, 0);
                CHECK(!pe_imp_re2_blocked_on(&room, 0, e.x, e.z, radius));
            }
            if (!left) ++late;
        }
        printf("  %s: %d rooms, %d never arrived\n", walkers[k].name, rooms, late);
        CHECK(rooms > 150 && late <= walkers[k].most_late);
    }
}

static PeRe2RoomCollision s_room;
static const PeRe2RoomCollision *live_room(void) { return &s_room; }
static int reachable(double x, double z, double tx, double tz) { return clear(&s_room, 200, x, z, tx, tz); }

static void people(PeReSession *s, int count) {
    enum { SIZE = 22 };
    uint8_t rdt[1 + 16 * SIZE] = {0};
    memset(s, 0, sizeof *s);
    s->game = pe_re_game_named("re2"), s->stage = 1, s->room = 4, s->collision = live_room;
    s->run.ran = 1, s->run.nenemy = count;
    for (int i = 0; i < count; ++i) {
        const unsigned at = 1 + (unsigned)i * SIZE;
        s->run.enemy[i] = at;
        rdt[at + 2] = rdt[at + 9] = (uint8_t)i, rdt[at + 3] = 0x10;
        int16_t *work = s->run.works[2 + i];
        work[0] = 1, work[PE_RE_MEMBER_ID] = 0x10, work[PE_RE_MEMBER_CDIR_Y] = 2048;
        s->run.em_alerted[i] = 1;
    }
    PeImpLogicBuilder *b = pe_imp_logic_begin(PE_IMP_RE2, 1, 0, 4);
    CHECK(b && !pe_imp_logic_add(b, PE_IMP_LOGIC_RDT0, 1, rdt, sizeof rdt));
    s->logic = pe_imp_logic_finish(b);
    CHECK(s->logic);
}

static void put(PeReSession *s, int slot, int x, int z, int floor) {
    int16_t *w = s->run.works[2 + slot];
    w[PE_RE_MEMBER_POS_X] = (int16_t)x, w[PE_RE_MEMBER_POS_Z] = (int16_t)z;
    w[PE_RE_MEMBER_POS_Y] = (int16_t)(-floor * PE_RE2_FLOOR_HEIGHT), w[PE_RE_MEMBER_NFLOOR] = (int16_t)floor;
}

static PeReEnemyPlacement placed(const PeReSession *s, int slot) {
    PeReEnemyPlacement e[PE_RE_ENEMIES_MAX];
    const int n = pe_re_session_enemies(s, e, PE_RE_ENEMIES_MAX);
    for (int i = 0; i < n; ++i) if (e[i].slot == slot) return e[i];
    CHECK(!"placed");
    return (PeReEnemyPlacement){0};
}

/* 2. Contact distance through a locked door, or from the floor above, starts nothing for 20 seconds.
 * The door opened, the one behind it joins; the one upstairs still doesn't. */
static void test_door_and_floor(void) {
    static PeReSession s;
    PeReBattle b;
    PeReBattleEvent ev[4];
    s_room.count = 0;
    put_box(&s_room, 500, -9000, 600, 9000);
    people(&s, 3);
    put(&s, 0, -900, 0, 0), put(&s, 1, 900, 0, 0), put(&s, 2, 0, 300, 1);
    const PeReEnemyPlacement lead = placed(&s, 0);
    pe_re_battle_init(&b);
    b.reachable = reachable;
    CHECK(!pe_re_battle_begin(&b, &s, pe_re_battle_rules("re2"), &lead, NULL) && b.joined == 1);
    for (int tick = 0; tick < 1200; ++tick) CHECK(!pe_re_battle_step(&b, &s, 0, 0, 1, NULL, ev, 4));
    CHECK(!b.alert[1] && !b.alert[2]);
    pe_imp_re2_collision_set_id(&s_room, 0, 0);
    int joined = 0;
    for (int tick = 0; tick < 120; ++tick)
        for (int i = pe_re_battle_step(&b, &s, 0, 0, 1, NULL, ev, 4); i > 0; --i) {
            CHECK(ev[i - 1].kind == PE_RE_BATTLE_EV_JOIN && ev[i - 1].slot == 1);
            ++joined;
        }
    CHECK(joined == 1);
    free(s.logic);
}

/* 3. Sixteen round Aya: the battle never holds more than its places, a death lets the nearest waiting
 * one in, and every one of them gets its turn before the fight ends. */
static void test_full_room(void) {
    static PeReSession s;
    PeReBattle b;
    PeReBattleEvent ev[PE_RE_ENEMIES_MAX];
    s_room.count = 0;
    put_box(&s_room, 9000, 9000, 9100, 9100);
    people(&s, 16);
    for (int i = 0; i < 16; ++i) put(&s, i, (int)((500 + 40 * i) * cos(i)), (int)((500 + 40 * i) * sin(i)), 0);
    const PeReBattleRules *rules = pe_re_battle_rules("re2");
    const PeReEnemyPlacement lead = placed(&s, 0);
    pe_re_battle_init(&b);
    b.reachable = reachable;
    CHECK(!pe_re_battle_begin(&b, &s, rules, &lead, NULL) && b.joined == rules->max_foes);
    int fought = b.joined, ended = 0;
    for (int tick = 0; tick < 4000 && !ended; ++tick) {
        if (tick % 30 == 29)
            for (int i = 0; i < 16; ++i)
                if (b.foe[i].state == PE_RE_BATTLE_FOE_JOINED) {
                    pe_re_battle_foe_died(&b, (uint8_t)i);
                    s.run.em_dead[i] = 1;
                    break;
                }
        const int next = b.waiting_count ? b.waiting[0] : -1;
        const int n = pe_re_battle_step(&b, &s, 0, 0, 1, NULL, ev, PE_RE_ENEMIES_MAX);
        for (int i = 0; i < n; ++i) {
            if (ev[i].kind == PE_RE_BATTLE_EV_END) { ended = 1; continue; }
            CHECK(i || ev[i].slot == next);
            ++fought;
        }
        CHECK(b.joined <= rules->max_foes);
    }
    CHECK(ended && fought == 16);
    free(s.logic);
}

/* 4. Aya's room to react: with every place taken and every charge full at once, attacks start at least
 * the rules' gap apart (0.4 s), whoever has the longest windup. */
static void test_attack_spacing(void) {
    const PeReBattleRules *rules = pe_re_battle_rules("re2");
    PeAttackPace pace = {.gap = rules->attack_gap};
    int charge[PE_RE_ENEMIES_MAX] = {0}, starts[PE_RE_ENEMIES_MAX] = {0}, last = -1;
    CHECK(rules->attack_gap >= 24 && rules->max_foes <= PE_RE_ENEMIES_MAX);
    for (unsigned now = 0; now < 3600; ++now)
        for (int i = 0; i < rules->max_foes; ++i) {
            if (charge[i] < 180) { ++charge[i]; continue; }
            if (!pe_attack_ready(&pace, now)) continue;
            pe_attack_started(&pace, now);
            CHECK(last < 0 || (int)now - last >= 24);
            last = (int)now, charge[i] = 0, ++starts[i];
        }
    for (int i = 0; i < rules->max_foes; ++i) CHECK(starts[i] > 5);
}

int main(void) {
    test_furniture();
    test_door_and_floor();
    test_full_room();
    test_attack_spacing();
    puts("re-play crowding: ok");
    return 0;
}
