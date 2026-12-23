/* The PE1 host's gear for every game it knows (hosts/pe1/pe_re_gear*.c), host-free: every weapon a
 * part makes (the game's weapon_recipe) has a gun rule on the plain gun's PE gun, taking the plain
 * gun's ammo, made stronger, so an upgrade always beats the gun it came from; and the boost's sums. */
#include <stdio.h>
#include <string.h>

#include "pe_re_gear.h"
#include "pe_re_item_rules.h"
#include "re_host.h"

const ReHost *re_host(void) { return NULL; }

static int s_fail;
#define CHECK(cond) do { \
    if (!(cond)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); s_fail = 1; } \
} while (0)

static void test_boost(void) {
    const ReWeapon plain = {0}, custom = {.attack_pct = 125, .extra_rounds = 3}, tiny = {.attack_pct = 101};
    uint8_t a[3] = {20, 7, 15};
    pe_re_gear_boost(&plain, a);
    CHECK(a[0] == 20 && a[1] == 7 && a[2] == 15);          /* a plain gun is its PE gun */
    pe_re_gear_boost(&custom, a);
    CHECK(a[0] == 25 && a[1] == 7 && a[2] == 18);          /* 125% Attack, three more rounds */
    uint8_t b[3] = {4, 0, 0};
    pe_re_gear_boost(&tiny, b);
    CHECK(b[0] == 5 && b[2] == 0);                         /* always a step up; no rounds, none added */
    uint8_t c[3] = {250, 0, 254};
    pe_re_gear_boost(&custom, c);
    CHECK(c[0] == 255 && c[2] == 255);                     /* kept within a byte */
}

static void test_upgrades_have_gear(void) {
    int games = 0, upgrades = 0;
    for (unsigned g = 0; pe_re_pe1_gear_at(g); g++) {
        const PeRePe1Gear *gear = pe_re_pe1_gear_at(g);
        CHECK(gear->ammo && gear->ammo->id);
        if (!gear->ammo || !gear->ammo->id) continue;
        games++;
        const PeReItemRules *rules = pe_re_item_rules(gear->ammo->id);
        for (unsigned w = 0; w < gear->nweapons; w++) {
            const ReWeapon *plain = &gear->weapons[w];
            CHECK(pe_re_pe1_gear_weapon(gear->ammo->id, plain->item) == plain);   /* one rule per item */
            for (unsigned part = 1; rules && rules->weapon_recipe && part <= 0xFF; part++) {
                const PeReCombineRecipe *r = rules->weapon_recipe((uint16_t)part, plain->item);
                if (!r) continue;
                upgrades++;
                const ReWeapon *made = pe_re_pe1_gear_weapon(gear->ammo->id, r->result);
                CHECK(made != NULL);
                if (!made) { fprintf(stderr, "  %s: 0x%02X makes 0x%02X, no gear\n", gear->ammo->id,
                                     plain->item, r->result); continue; }
                CHECK(made->base == plain->base && made->ammo_item == plain->ammo_item);
                CHECK(made->attack_pct > 100 && made->attack_pct >= plain->attack_pct);
                uint8_t p[3] = {20, 5, 10}, m[3] = {20, 5, 10};
                pe_re_gear_boost(plain, p);
                pe_re_gear_boost(made, m);
                CHECK(m[0] > p[0] && m[2] >= p[2]);
            }
        }
    }
    CHECK(games >= 1 && upgrades >= 3);                    /* RE2: three parts */
    printf("gear: %d game(s), %d upgrade(s) checked\n", games, upgrades);
}

int main(void) {
    test_boost();
    test_upgrades_have_gear();
    if (s_fail) { fprintf(stderr, "pe_re_gear_pe1_test: FAILED\n"); return 1; }
    puts("pe_re_gear_pe1_test: passed");
    return 0;
}
