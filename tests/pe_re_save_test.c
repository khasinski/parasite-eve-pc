/* RE-Play's save section (pe_re_save.c) against golden images of every save version, v1 to v7
 * (tests/pe_re_save_fixtures.h, laid out by tools/re_play_save_fixtures.py from the format notes,
 * not by the encoder). Checks: each version decodes to what it holds, upgrades to the current
 * layout, and saves again without losing a byte; today's encoder writes the v7 image exactly;
 * damaged or wrong-sized saves are refused; random damage never reads out of bounds; the section
 * stays inside the companion store's 2,048 bytes. Host-free, no disc. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_re_save.h"
#include "pe_re_save_fixtures.h"
#include "re_host.h"
#include "pe_re_game_re2.h"

/* The session links in through the game packs (pe_re_game_pack.h); no host here. */
const ReHost *re_host(void) { return NULL; }

static int s_failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c); \
                                  s_failures++; } } while (0)

_Static_assert(PE_RE_SAVE_SIZE <= 2048, "the re_play section must fit the companion store's 2 KB");
_Static_assert(PE_RE_SAVE_SIZE_V4 + 1 + 3 * PE_RE_SAVE_BGM_MAX == PE_RE_SAVE_SIZE,
               "v5's music overrides end the layout");
_Static_assert(PE_RE_SAVE_SIZE_V2 + 2 + 6 * PE_RE_OWNED_WEAPONS == PE_RE_SAVE_SIZE_V3,
               "v3's weapon records end where v4 starts");
_Static_assert(PE_RE_SAVE_SIZE_V1 < PE_RE_SAVE_SIZE_V2 && PE_RE_SAVE_SIZE_V2 < PE_RE_SAVE_SIZE_V3 &&
               PE_RE_SAVE_SIZE_V3 < PE_RE_SAVE_SIZE_V4 && PE_RE_SAVE_SIZE_V4 < PE_RE_SAVE_SIZE_V5 &&
               PE_RE_SAVE_SIZE_V5 == PE_RE_SAVE_SIZE, "each older layout is a prefix of the next");
_Static_assert(PE_RE_SAVE_VERSION == 7, "a new save version needs its own golden image here");

static const PeReSaveFixture *fixture(unsigned version) {
    for (size_t i = 0; i < sizeof pe_re_save_fixtures / sizeof pe_re_save_fixtures[0]; i++)
        if (pe_re_save_fixtures[i].version == version) return &pe_re_save_fixtures[i];
    return NULL;
}

/* The fixture's bytes, the rest of the buffer zero. */
static void unpack(const PeReSaveFixture *f, uint8_t out[PE_RE_SAVE_SIZE]) {
    memset(out, 0, PE_RE_SAVE_SIZE);
    for (unsigned i = 0; i < f->nruns; i++) memcpy(out + f->runs[i].at, f->runs[i].bytes, f->runs[i].n);
}

/* What the golden save of `version` holds; later fields read as a fresh game's. */
static void check_saved(const PeReSaved *s, unsigned version) {
    const PeReProgress *p = &s->progress;
    CHECK(s->game == pe_re_game_named("re2"));
    CHECK(s->playing == 1 && s->player == 1 && s->stage == 3 && s->room == 0x05 && s->camera == 4);
    CHECK(s->facing == 1234 && s->floor == 2 && s->x == -12345 && s->z == 23456);
    CHECK(p->unlocked[0] == 0x01 && p->unlocked[31] == 0x80 && p->unlocked[1] == 0);
    CHECK(p->held == 3 && p->pocket[0].item == 0x13 && p->pocket[0].count == 15 && p->pocket[1].item == 0x2F &&
          p->pocket[1].count == 1 && p->pocket[2].item == 0x40 && p->pocket[2].count == 2);
    CHECK(p->flags.bits[0][0] == 0xA5 && p->flags.bits[9][31] == 0x5A && p->flags.bits[10][0] == 0x11 &&
          p->flags.bits[35][15] == 0x22);
    for (unsigned bit = 0; bit < 0xE0; bit++)
        CHECK(pe_re_flag(&p->flags, PE_RE_FG_MAP, bit) == (version >= 7 && bit == 0x21));   /* room 2-03 */
    CHECK(pe_re_flag(&p->flags, PE_RE_FG_STATUS, 1));               /* scenario B */
    for (int g = 10; g < PE_RE_FLAG_GROUPS; g++)                     /* only the first 128 bits are kept */
        for (int b = 16; b < 32; b++) CHECK(!p->flags.bits[g][b]);
    for (int g = 36; g < PE_RE_FLAG_GROUPS; g++) CHECK(!p->flags.bits[g][0]);
    if (version >= 2) {
        CHECK(p->boxed == 2 && p->box[0].item == 0x20 && p->box[0].count == 5 && p->box[1].item == 0x31 &&
              p->box[1].count == 1);
        CHECK(p->flags.work[0] == -2 && p->flags.work[0x10] == 77 && p->flags.work[255] == 0x1234);
    } else {
        CHECK(p->boxed == 0 && p->flags.work[0] == 0 && p->flags.work[255] == 0);
    }
    if (version >= 3) {
        CHECK(p->equipped_weapon == 0x02);
        CHECK(p->weapons[0].item == 0x02 && p->weapons[0].loaded == 13 && p->weapons[0].ammo_item == 0x14 &&
              !p->weapons[0].stored);
        if (version >= 6) {      /* the launcher with acid rounds and the gatling gun in the item box */
            CHECK(p->weapons[1].item == 0x09 && p->weapons[1].loaded == 6 && p->weapons[1].ammo_item == 0x1A &&
                  p->weapons[1].stored);
            CHECK(p->weapons[2].item == 0x12 && p->weapons[2].loaded == 0xFF && p->weapons[2].stored);
        } else {                 /* before v6 nothing is stored: every weapon is carried */
            CHECK(p->weapons[1].item == 0x09 && p->weapons[1].loaded == 4 && p->weapons[1].ammo_item == 0x19 &&
                  !p->weapons[1].stored);
            CHECK(p->weapons[2].item == 0x12 && p->weapons[2].loaded == 0xFF && !p->weapons[2].stored);
        }
        CHECK(p->weapons[3].item == 0);
    } else {
        CHECK(p->equipped_weapon == 0 && p->weapons[0].item == 0);
    }
    if (version >= 4) CHECK(p->save_count == 7 && p->save_area == 2);
    else CHECK(p->save_count == 0 && p->save_area == 0);
    int overrides = 0;
    for (int i = 0; i < PE_RE_BGM_ROOMS_MAX; i++) overrides += s->bgm_overridden[i];
    if (version >= 5) {
        CHECK(overrides == 2 && s->bgm_overridden[3] && s->bgm_override[3] == 0x0102 && s->bgm_overridden[141] &&
              s->bgm_override[141] == 0xFFFF);
    } else {
        CHECK(overrides == 0);
    }
}

/* A session standing where `saved` left off, as pe_re_session_resume puts it (without a room). */
static PeReSession *session_from(const PeReSaved *saved) {
    PeReSession *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    s->game = saved->game, s->player = saved->player, s->stage = saved->stage, s->room = saved->room;
    s->camera = saved->camera, s->facing = saved->facing, s->floor = saved->floor, s->x = saved->x, s->z = saved->z;
    s->progress = saved->progress;
    memcpy(s->bgm_override, saved->bgm_override, sizeof s->bgm_override);
    memcpy(s->bgm_overridden, saved->bgm_overridden, sizeof s->bgm_overridden);
    return s;
}

static void test_every_version(void) {
    CHECK(pe_re_game_named("re2") == pe_re_game(1));       /* the save's game byte 2 */
    for (unsigned v = 1; v <= PE_RE_SAVE_VERSION; v++) {
        const PeReSaveFixture *f = fixture(v);
        CHECK(f != NULL);
        if (!f) continue;
        CHECK(f->size == (v == 1 ? PE_RE_SAVE_SIZE_V1 : v == 2 ? PE_RE_SAVE_SIZE_V2 : v == 3 ? PE_RE_SAVE_SIZE_V3
                          : v == 4 ? PE_RE_SAVE_SIZE_V4 : PE_RE_SAVE_SIZE));
        uint8_t old[PE_RE_SAVE_SIZE], now[PE_RE_SAVE_SIZE];
        unpack(f, old);
        for (unsigned i = f->size; i < PE_RE_SAVE_SIZE; i++) CHECK(!old[i]);  /* the image fits its version */

        /* the card's path: an older section is upgraded to today's layout, then decoded */
        PeReSaved saved;
        if (v < PE_RE_SAVE_VERSION) {
            memset(now, 0xCC, sizeof now);
            CHECK(!pe_re_save_upgrade(now, old, f->size, v));
            CHECK(!memcmp(now, old, sizeof now));
            CHECK(pe_re_save_upgrade(now, old, f->size + 1, v) < 0 && (v == 5 || pe_re_save_upgrade(now, old, f->size, v + 1) < 0));   /* v5 and v6: one size */
        } else {
            memcpy(now, old, sizeof now);
            CHECK(pe_re_save_upgrade(now, old, f->size, v) < 0);  /* today's isn't an older layout */
        }
        CHECK(!pe_re_save_decode(now, &saved));
        check_saved(&saved, v);

        /* the raw checkpoint's path: a file of exactly a known size */
        uint8_t raw[PE_RE_SAVE_SIZE];
        unpack(f, raw);
        PeReSaved checkpoint;
        CHECK(!pe_re_save_decode_checkpoint(raw, f->size, &checkpoint));
        check_saved(&checkpoint, v);
        unpack(f, raw);
        CHECK(pe_re_save_decode_checkpoint(raw, f->size - 1, &checkpoint) < 0);
        if (f->size < PE_RE_SAVE_SIZE) CHECK(pe_re_save_decode_checkpoint(raw, f->size + 1, &checkpoint) < 0);

        /* saved again: the old save's bytes come back unchanged, the newer fields after them */
        PeReSession *s = session_from(&saved);
        CHECK(s != NULL);
        if (!s) continue;
        uint8_t again[PE_RE_SAVE_SIZE];
        old[1] |= PE_RE_SAVE_OWN_MAP;                                /* the rooms renumbered, none here before v7 */
        pe_re_save_encode(s, 1, again);
        CHECK(!memcmp(again, old, f->size));
        if (v >= 4) CHECK(again[PE_RE_SAVE_SIZE_V3 + 3] == 1);       /* scenario B, from the flag */
        if (v == PE_RE_SAVE_VERSION) CHECK(!memcmp(again, old, PE_RE_SAVE_SIZE));
        /* a checkpoint on the way in saves the entry progress instead */
        s->entry = s->progress;
        memset(&s->progress, 0, sizeof s->progress);
        pe_re_save_encode_entry(s, 1, again);
        CHECK(!memcmp(again, old, f->size));
        free(s);
    }
}

/* RE2's visited rooms, (stage << 5) | room before v7, come back as the same rooms. */
static void test_visited_rooms(void) {
    static const struct { uint8_t stage, room; } k_been[] = {{0, 0}, {0, 0x1B}, {1, 3}, {2, 0xD}, {3, 0}, {4, 0}, {4, 9}, {5, 0x17}, {6, 4}};
    uint8_t raw[PE_RE_SAVE_SIZE];
    unpack(fixture(6), raw);
    memset(raw + 304 + 32 * PE_RE_FG_MAP, 0, 32);
    for (size_t i = 0; i < sizeof k_been / sizeof *k_been; i++) {
        const int bit = pe_re_map_bit(k_been[i].stage, k_been[i].room);
        raw[304 + 32 * PE_RE_FG_MAP + (bit >> 3)] |= (uint8_t)(1 << (bit & 7));
    }
    PeReSaved saved, twice;
    CHECK(!pe_re_save_decode(raw, &saved));
    PeReSession *s = session_from(&saved);
    CHECK(s != NULL);
    if (!s) return;
    int rooms = 0;
    for (unsigned st = 0; st < 7; st++) rooms += pe_re_session_stage_visited_count(s, st);
    CHECK(rooms == (int)(sizeof k_been / sizeof *k_been));
    for (size_t i = 0; i < sizeof k_been / sizeof *k_been; i++) CHECK(pe_re_session_room_visited(s, k_been[i].stage, k_been[i].room));
    pe_re_save_encode(s, 1, raw);                                    /* renumbered once, not again */
    CHECK(!pe_re_save_decode(raw, &twice) && !memcmp(&twice.progress.flags, &saved.progress.flags, sizeof saved.progress.flags));
    free(s);
}

static void test_no_game(void) {
    uint8_t blank[PE_RE_SAVE_SIZE] = {0};
    PeReSaved saved;
    memset(&saved, 0xCC, sizeof saved);
    CHECK(!pe_re_save_decode(blank, &saved) && !saved.game && !saved.playing && !saved.progress.held);
    PeReSession *s = calloc(1, sizeof *s);
    CHECK(s != NULL);
    if (!s) return;
    uint8_t out[PE_RE_SAVE_SIZE];
    memset(out, 0xCC, sizeof out);
    pe_re_save_encode(s, 1, out);                              /* no game: an empty section */
    CHECK(!memcmp(out, blank, sizeof out));
    free(s);
}

/* One damaged field at a time on the v7 image: each must be refused. */
static void test_refused(void) {
    uint8_t good[PE_RE_SAVE_SIZE];
    unpack(fixture(PE_RE_SAVE_VERSION), good);
    PeReSaved saved;
    CHECK(!pe_re_save_decode(good, &saved));
    struct { const char *what; unsigned at; uint8_t value; } cases[] = {
        {"an unknown game", 0, 0x7F},
        {"a third player", 2, 2},
        {"an empty weapon slot with rounds", 1810 + 6 * 3 + 2, 5},
        {"an empty weapon slot with an ammo item", 1810 + 6 * 3 + 4, 0x19},
        {"more than 999 rounds", 1810 + 3, 0x04},               /* loaded 0x040D */
        {"the same weapon twice", 1810 + 6 * 2, 0x09},          /* the gatling's slot made a second launcher */
        {"an equipped weapon not owned", 1808, 0x05},
        {"an equipped weapon in the item box", 1808, 0x12},
        {"more music overrides than fit", 1958, PE_RE_SAVE_BGM_MAX + 1},
        {"a music override for a room past the table", 1959, PE_RE_BGM_ROOMS_MAX},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        uint8_t bad[PE_RE_SAVE_SIZE];
        memcpy(bad, good, sizeof bad);
        bad[cases[i].at] = cases[i].value;
        if (pe_re_save_decode(bad, &saved) != -1) {
            fprintf(stderr, "a save with %s was taken\n", cases[i].what);
            s_failures++;
        }
    }
    /* sizes and versions the card or a checkpoint file may not carry */
    uint8_t raw[PE_RE_SAVE_SIZE];
    const unsigned sizes[] = {0, 16, PE_RE_SAVE_SIZE_V1 - 1, PE_RE_SAVE_SIZE_V2 + 2, PE_RE_SAVE_SIZE_V4 - 1,
                              PE_RE_SAVE_SIZE - 1};
    for (size_t i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
        memcpy(raw, good, sizeof raw);
        CHECK(pe_re_save_decode_checkpoint(raw, sizes[i], &saved) < 0);
    }
    uint8_t up[PE_RE_SAVE_SIZE];
    CHECK(pe_re_save_upgrade(up, good, PE_RE_SAVE_SIZE_V1, 0) < 0);
    CHECK(pe_re_save_upgrade(up, good, PE_RE_SAVE_SIZE_V1, 2) < 0);
    CHECK(pe_re_save_upgrade(up, good, PE_RE_SAVE_SIZE, 8) < 0);
    CHECK(pe_re_save_upgrade(up, good, PE_RE_SAVE_SIZE + 2, 6) < 0);
}

/* Random damage to every version's image: decoding answers 0 or -1, and what it takes stays in bounds. */
static void test_damage(void) {
    uint32_t seed = 0x5EED5A7Eu;
    unsigned taken = 0, refused = 0;
    for (unsigned v = 1; v <= PE_RE_SAVE_VERSION; v++) {
        uint8_t good[PE_RE_SAVE_SIZE];
        unpack(fixture(v), good);
        for (int round = 0; round < 4000; round++) {
            uint8_t bad[PE_RE_SAVE_SIZE];
            memcpy(bad, good, sizeof bad);
            seed = seed * 1664525u + 1013904223u;
            const unsigned flips = 1 + (seed >> 28);
            for (unsigned k = 0; k < flips; k++) {
                seed = seed * 1664525u + 1013904223u;
                const unsigned at = (seed >> 8) % PE_RE_SAVE_SIZE;
                seed = seed * 1664525u + 1013904223u;
                bad[at] = (uint8_t)(seed >> 24);
            }
            PeReSaved saved;
            const int r = pe_re_save_decode(bad, &saved);
            CHECK(r == 0 || r == -1);
            if (r) { refused++; continue; }
            taken++;
            CHECK(saved.progress.held >= 0 && saved.progress.held <= PE_RE_POCKET_MAX);
            CHECK(saved.progress.boxed >= 0 && saved.progress.boxed <= PE_RE_BOX_MAX);
            CHECK(saved.player <= 1 && saved.facing >= 0 && saved.facing < 4096 && saved.floor >= 0 && saved.floor < 16);
            if (!saved.game) continue;
            PeReSession *s = session_from(&saved);               /* what was taken saves again */
            if (!s) continue;
            uint8_t again[PE_RE_SAVE_SIZE];
            pe_re_save_encode(s, 1, again);
            PeReSaved twice;
            CHECK(!pe_re_save_decode(again, &twice));
            free(s);
        }
    }
    CHECK(taken > 0 && refused > 0);
    printf("damaged saves: %u taken, %u refused\n", taken, refused);
}

int main(void) {
    test_every_version();
    test_visited_rooms();
    test_no_game();
    test_refused();
    test_damage();
    if (s_failures) {
        fprintf(stderr, "%d check(s) failed\n", s_failures);
        return 1;
    }
    printf("RE-Play saves: v1 to v%d golden images, upgrades, saving again, refusals: all pass\n", PE_RE_SAVE_VERSION);
    return 0;
}
