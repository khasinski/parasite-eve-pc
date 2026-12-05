/* Phone Calls' pure core (mods/pe_phone/pe_phone_core.h) and the game's own call pack, without the
 * game: laying calls out as pages, spotting the save question, the heard record, picking. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_phone.h"

#ifndef PE_PHONE_CALLS_FILE   /* CMake passes the absolute path; by hand, run from the checkout */
#define PE_PHONE_CALLS_FILE "tests/data/pe_phone_pe1_v1.txt"
#endif

#define NAME_W 27   /* "Aya" */

static int adv(uint8_t g) {
    if (g == PE_PHONE_GLYPH_NAME) return NAME_W;
    if (g == PE_PHONE_GLYPH_SPACE) return 4;
    return 8;
}

/* ---- text ---- */

static void test_text_ok(void) {
    assert(pe_phone_text_ok("Hello, {name}! It's 9:30 - 50% off* / ok?"));
    assert(!pe_phone_text_ok("semi; colon"));
    assert(!pe_phone_text_ok("\"quoted\""));
    assert(!pe_phone_text_ok("{nam}"));
    assert(!pe_phone_text_ok(NULL));
}

/* Each line's width without the window margin, and the line count. */
static int page_lines(const PePhonePage *p, int *widest) {
    int lines = 1, w = 0, i, start = p->style == PE_PHONE_WINDOW;
    *widest = 0;
    for (i = start; p->text[i] != 0xFF; ++i) {
        if (p->text[i] == 0xF7) { ++lines; w = 0; if (p->style == PE_PHONE_WINDOW) ++i; continue; }
        w += adv(p->text[i]);
        if (w > *widest) *widest = w;
    }
    return lines;
}

static const PePhoneLine k_long[] = {
    {PE_CALL_AYA, "One two three four five six seven eight nine ten eleven twelve thirteen fourteen fifteen sixteen "
                  "seventeen eighteen nineteen twenty twenty-one twenty-two twenty-three twenty-four twenty-five "
                  "twenty-six twenty-seven twenty-eight twenty-nine thirty."},
    {PE_CALL_CALLER, "Short."},
};
static const PePhoneCall k_long_call = {"test/long", "Test Caller", PE_CALL_SERIOUS, k_long, 2, 1, 0, 0, 0, 0, 0, NULL, 0, 0, NULL};

static void test_script(void) {
    static PePhoneScript s;
    int i, w, wide, ran;
    pe_phone_script_build(&s, &k_long_call, adv);
    assert(s.count >= 5 && s.click == s.count - 1);
    assert(s.pages[0].style == PE_PHONE_BAND && s.pages[0].text[0] == 0x0D);          /* "*dial..." */
    for (i = 1; i < s.click - 1; ++i) {                                               /* Aya's boxes */
        const PePhonePage *p = &s.pages[i];
        assert(p->style == PE_PHONE_BAND);
        assert(p->text[0] == PE_PHONE_GLYPH_NAME);                                    /* the name on every box */
        assert(page_lines(p, &w) <= PE_PHONE_MAX_LINES && p->lines <= PE_PHONE_MAX_LINES);
        assert(w <= PE_PHONE_TEXT_MAX_W && p->width == w);
    }
    {
        const PePhonePage *c = &s.pages[s.click - 1];                                 /* the caller's window */
        uint8_t prefix[16];
        const int n = pe_phone_encode(prefix, sizeof prefix, "Test Caller:");
        assert(c->style == PE_PHONE_WINDOW && c->text[0] == PE_PHONE_GLYPH_SPACE);
        assert(!memcmp(c->text + 1, prefix, (size_t)n));
        assert(page_lines(c, &w) == 1 && c->width == w + 2 * adv(PE_PHONE_GLYPH_SPACE));
    }
    assert(pe_phone_script_problems(&s, &k_long_call, &wide, &ran) == 1 && wide == 0 && ran == s.count - 4);

    pe_phone_script_build(&s, NULL, adv);                                             /* nobody answers */
    assert(s.count == 4 && s.click == 3);
}

static void test_save_question(void) {
    uint8_t m[128];
    int n = pe_phone_encode(m, 100, "Will you save your progress?");
    m[n++] = 0xF7; m[n++] = 0xFB; m[n++] = 0x09; m[n++] = 2;
    n += pe_phone_encode(m + n, 20, "    Yes");
    m[n] = 0xFF;
    assert(pe_phone_save_question(m) == 1);
    memmove(m + 1, m, (size_t)n + 1);
    m[0] = PE_PHONE_GLYPH_NAME;                                                       /* the story save */
    assert(pe_phone_save_question(m) == 2);
    n = pe_phone_encode(m, 100, "Will you save your progress?");
    m[n] = 0xFF;
    assert(pe_phone_save_question(m) == 0);                                           /* no choice */
    assert(pe_phone_save_question(NULL) == 0);

    n = pe_phone_encode(m, 100, "{name}: ...There's a switch...");                   /* the sewer's emergency phone */
    m[n++] = 0xF8; m[n++] = 0xFB; m[n++] = 0x09; m[n++] = 3;
    n += pe_phone_encode(m + n, 30, "    Press the switch.");
    m[n++] = 0xF7;
    n += pe_phone_encode(m + n, 30, "    Use the phone.");
    m[n++] = 0xF7;
    n += pe_phone_encode(m + n, 30, "    Cancel");
    m[n] = 0xFF;
    assert(pe_phone_use_option(m) == 1);
    assert(pe_phone_save_question(m) == 0);
    n = pe_phone_encode(m, 100, "Use the phone.");                                    /* no choice */
    m[n] = 0xFF;
    assert(pe_phone_use_option(m) == -1);
}

/* ---- the record ---- */

static const PePhoneLine k_line[] = {{PE_CALL_CALLER, "Hi."}};
#define CALL(key, tone, w, once, df, dt, prio, after) {key, "X", tone, k_line, 1, w, once, df, dt, 0, 0, NULL, 0, prio, after}

static void test_record(void) {
    static PePhoneCall calls[20];
    static char keys[20][16];
    PePhoneRecord r;
    int i;
    memset(&r, 0, sizeof r);
    for (i = 0; i < 20; ++i) {
        snprintf(keys[i], sizeof keys[i], "t/c%d", i);
        calls[i] = (PePhoneCall)CALL(keys[i], PE_CALL_FUNNY, 1, 1, 0, 0, 0, NULL);
    }
    pe_phone_record_played(&r, &calls[0]);
    pe_phone_record_played(&r, &calls[1]);
    assert(pe_phone_record_recent(&r, "t/c1") == 1 && pe_phone_record_recent(&r, "t/c0") == 2);
    pe_phone_record_played(&r, &calls[0]);                                            /* back to the front */
    assert(pe_phone_record_recent(&r, "t/c0") == 1 && r.last_count == 2);
    for (i = 2; i < 7; ++i) pe_phone_record_played(&r, &calls[i]);
    assert(r.last_count == PE_PHONE_LAST && !pe_phone_record_recent(&r, "t/c1"));     /* the oldest left */
    assert(pe_phone_record_once(&r, "t/c1") && pe_phone_record_heard(&r, "t/c1"));
    for (i = 7; i < 20; ++i) pe_phone_record_played(&r, &calls[i]);
    assert(r.heard_count == PE_PHONE_HEARD && !pe_phone_record_once(&r, "t/c0") && pe_phone_record_once(&r, "t/c19"));
    assert(pe_phone_record_valid(&r));
    r.last_count = 9;
    assert(!pe_phone_record_valid(&r));
    assert(pe_phone_key_hash("") != 0);
}

/* ---- picking ---- */

static int s_warner_on;       /* warner.supplies, as pe_shops would offer it */
static int s_crossovers_on;   /* phone.crossovers, as Phone Calls' own F1 switch offers it */
static int pe_holds(const char *name) {
    return (!strcmp(name, "warner.supplies") && s_warner_on) || (!strcmp(name, "phone.crossovers") && s_crossovers_on);
}

static void test_needs(void) {
    PePhoneCall needy = CALL("t/needy", PE_CALL_SERIOUS, 1, 0, 0, 0, 9, NULL);
    PePhoneContext x = {87, 0xF8, 2, 3};
    PePhoneRecord r;
    memset(&r, 0, sizeof r);
    assert(pe_phone_condition_name_ok("warner.supplies") && pe_phone_condition_name_ok("a_b-1"));
    assert(!pe_phone_condition_name_ok("") && !pe_phone_condition_name_ok("two words") && !pe_phone_condition_name_ok("x;y"));
    assert(!pe_phone_condition_name_ok("abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz01"));   /* 64: too long */
    assert(pe_phone_needs_hold(NULL, NULL) && pe_phone_needs_hold("", NULL) && pe_phone_needs_hold("  ", pe_holds));
    s_warner_on = 0;
    needy.needs = "warner.supplies";
    assert(!pe_phone_fits(&needy, &x, &r, pe_holds) && !pe_phone_fits(&needy, &x, &r, NULL));
    s_warner_on = 1;
    assert(pe_phone_fits(&needy, &x, &r, pe_holds) && !pe_phone_fits(&needy, &x, &r, NULL));
    needy.needs = "warner.supplies nobody.offers";                             /* all must hold */
    assert(!pe_phone_fits(&needy, &x, &r, pe_holds));
    s_warner_on = 0;
}

static void test_pick(void) {
    static const PePhoneCall serious_day2 = CALL("t/s2", PE_CALL_SERIOUS, 1, 0, 2, 3, 0, NULL);
    static const PePhoneCall funny_any = CALL("t/fa", PE_CALL_FUNNY, 3, 0, 0, 0, 0, NULL);
    static const PePhoneCall funny_once = CALL("t/fo", PE_CALL_FUNNY, 1, 1, 0, 0, 0, NULL);
    static const PePhoneCall set_call = CALL("t/set", PE_CALL_SERIOUS, 1, 0, 0, 0, 5, NULL);
    static const PePhoneCall chained = CALL("t/next", PE_CALL_SERIOUS, 1, 0, 0, 0, 0, "t/set");
    const PePhoneCall *all[] = {&serious_day2, &funny_any, &funny_once, &set_call, &chained};
    PePhoneContext x = {87, 0xF8, 2, 3};
    PePhoneRecord r;
    uint32_t roll;
    memset(&r, 0, sizeof r);

    assert(pe_phone_pick(all, 5, &x, &r, pe_holds, 0) == &set_call);                           /* a set call first */
    pe_phone_record_played(&r, &set_call);
    assert(pe_phone_fits(&chained, &x, &r, pe_holds));                                          /* `after` heard */
    x.day = 4;
    assert(!pe_phone_fits(&serious_day2, &x, &r, pe_holds));
    x.day = 2;
    x.tone_mask = 1 << PE_CALL_FUNNY;
    for (roll = 0; roll < 4; ++roll)                                                  /* weights 3 + 1 */
        assert(pe_phone_pick(all, 5, &x, &r, pe_holds, roll) == (roll < 3 ? &funny_any : &funny_once));
    pe_phone_record_played(&r, &funny_once);
    assert(!pe_phone_fits(&funny_once, &x, &r, pe_holds));                                      /* once: heard */
    assert(pe_phone_pick(all, 5, &x, &r, pe_holds, 7) == &funny_any);
    pe_phone_record_played(&r, &funny_any);
    assert(pe_phone_pick(all, 5, &x, &r, pe_holds, 7) == &funny_any);                           /* the only one left */
    x.tone_mask = 1 << PE_CALL_SERIOUS;
    assert(pe_phone_pick(all, 5, &x, &r, pe_holds, 0) == &serious_day2 || pe_phone_pick(all, 5, &x, &r, pe_holds, 0) == &chained);
    pe_phone_record_played(&r, &serious_day2);
    assert(pe_phone_pick(all, 5, &x, &r, pe_holds, 0) == &chained);                             /* not the last five */
    x.tone_mask = 0;
    assert(pe_phone_pick(all, 5, &x, &r, pe_holds, 0) == NULL);
}

/* ---- call files ---- */

static PePhoneStore s_store;
static int s_problems, s_problem_line;
static char s_problem[256];

static void on_problem(void *user, const char *file, int line, const char *what) {
    (void)user;
    (void)file;
    if (!s_problems++) { s_problem_line = line; snprintf(s_problem, sizeof s_problem, "%s", what); }
    printf("  (expected) %s line %d: %s\n", file, line, what);
}

static int parse(const char *text) {
    s_problems = 0;
    s_problem[0] = 0;
    return pe_phone_parse_calls(&s_store, "test.txt", text, (unsigned)strlen(text), on_problem, NULL);
}

static void test_call_file(void) {
    const PePhoneCall *c;
    pe_phone_store_clear(&s_store);
    assert(parse("# a note\n\n[mine/a]\ncaller = Bob\ntone = funny\nday = 2-4\nrooms = 32, 87\n"
                 "priority = 5\nonce = yes\nweight = 3\nafter = pe1/pizza\nstory = 0x80-0xE8\n"
                 "them: Hi, {name}!\naya: Hello.\r\n") == 1 && s_problems == 0);
    c = &s_store.calls[0].call;
    assert(!strcmp(c->key, "mine/a") && !strcmp(c->caller, "Bob") && c->tone == PE_CALL_FUNNY);
    assert(c->day_from == 2 && c->day_to == 4 && c->room_count == 2 && c->rooms[0] == 32 && c->rooms[1] == 87);
    assert(c->priority == 5 && c->once && c->weight == 3 && !strcmp(c->after, "pe1/pizza"));
    assert(c->story_from == 0x80 && c->story_to == 0xE8 && c->line_count == 2);
    assert(c->lines[0].speaker == PE_CALL_CALLER && !strcmp(c->lines[0].text, "Hi, {name}!"));
    assert(c->lines[1].speaker == PE_CALL_AYA && !strcmp(c->lines[1].text, "Hello."));

    /* defaults: serious, any day, any room, weight 1 */
    assert(parse("[mine/b]\ncaller = X\nthem: Hi.\n") == 1);
    c = &s_store.calls[1].call;
    assert(c->tone == PE_CALL_SERIOUS && !c->day_from && !c->rooms && c->weight == 1 && !c->once);

    /* mistakes: reported with the line, the call left out, the next one still loads */
    assert(parse("[mine/bad]\ncaller = X\nthem: semi; colon\n\n[mine/c]\ncaller = Y\naya: Fine.\n") == 1);
    assert(s_problems == 2 && s_problem_line == 3 && strstr(s_problem, "semi; colon"));
    assert(!strcmp(s_store.calls[s_store.call_count - 1].call.key, "mine/c"));
    assert(parse("[mine/d]\ncaller = X\ntone = loud\nthem: Hi.\n") == 0 && s_problem_line == 3);
    assert(parse("[mine/e]\nthem: Hi.\n") == 0 && strstr(s_problem, "no caller"));
    assert(parse("[mine/f]\ncaller = X\n") == 0 && strstr(s_problem, "no lines"));
    assert(parse("[mine/a]\ncaller = X\nthem: Hi.\n") == 0 && strstr(s_problem, "already used"));
    assert(parse("[no slash]\ncaller = X\nthem: Hi.\n") == 0);
    assert(parse("them: Hi.\n") == 0 && strstr(s_problem, "outside any call"));
    assert(parse("[mine/g]\ncaller = X\nday = 9\nthem: Hi.\n") == 0);
    assert(parse("[mine/h]\ncaller = X\nshout: Hi.\n") == 0);
    assert(parse("[mine/i]\ncaller = X\ncolour = red\nthem: Hi.\n") == 1 && strstr(s_problem, "unknown setting"));   /* kept */
    assert(parse("[mine/n]\ncaller = X\nneeds = warner.supplies, other.thing\nthem: Hi.\n") == 1 && s_problems == 0);
    assert(!strcmp(s_store.calls[s_store.call_count - 1].call.needs, "warner.supplies other.thing"));
    assert(parse("[mine/n2]\ncaller = X\nneeds = no;way\nthem: Hi.\n") == 0 && strstr(s_problem, "condition name"));
}

/* The player's copy of pe1.txt: kept up to date while unedited, never overwritten once edited. */
static void test_copy(void) {
    static const char v1[] = "[pe1/a]\ncaller = A\nthem: One.\n";
    static const char v2[] = "[pe1/a]\ncaller = A\nthem: One.\n\n[pe1/b]\ncaller = B\nthem: Two.\n";
    char file[512], stamp[256];
    int n;
    const unsigned s1 = (unsigned)strlen(v1), s2 = (unsigned)strlen(v2);
    /* written by the game from v1 */
    n = pe_phone_copy_stamp(stamp, (int)sizeof stamp, v1, s1);
    assert(n > 20 && stamp[n - 1] == '\n' && !strncmp(stamp, "# pe1 copy ", 11));
    snprintf(file, sizeof file, "%s%s", stamp, v1);
    assert(pe_phone_copy_state(file, (unsigned)strlen(file), v1, s1) == PE_COPY_CURRENT);
    assert(pe_phone_copy_state(file, (unsigned)strlen(file), v2, s2) == PE_COPY_UPDATE);        /* a newer game */
    /* the player changes a line */
    snprintf(file, sizeof file, "%s%s", stamp, "[pe1/a]\ncaller = A\nthem: Mine now.\n");
    assert(pe_phone_copy_state(file, (unsigned)strlen(file), v1, s1) == PE_COPY_EDITED);
    assert(pe_phone_copy_state(file, (unsigned)strlen(file), v2, s2) == PE_COPY_EDITED_NEWER);
    /* no stamp (a copy from before stamps): the same calls are adopted, anything else is the player's */
    assert(pe_phone_copy_state(v2, s2, v2, s2) == PE_COPY_UPDATE);
    assert(pe_phone_copy_state(v1, s1, v2, s2) == PE_COPY_EDITED_NEWER);
    assert(pe_phone_copy_state("", 0, v2, s2) == PE_COPY_EDITED_NEWER);
    /* the stamp is a comment: the copy reads as the same calls */
    snprintf(file, sizeof file, "%s%s", stamp, v1);
    pe_phone_store_clear(&s_store);
    assert(pe_phone_parse_calls(&s_store, "pe1.txt", file, (unsigned)strlen(file), on_problem, NULL) == 1);
}

/* ---- the game's own pack (calls/pe1.txt) ---- */

static const PePhoneCall *s_pack[PE_PHONE_STORE_CALLS];
static int s_pack_count;

static void load_pe1(void) {
    static char text[256 * 1024];
    FILE *f = fopen(PE_PHONE_CALLS_FILE, "rb");
    size_t n;
    int i;
    assert(f);
    n = fread(text, 1, sizeof text, f);
    fclose(f);
    pe_phone_store_clear(&s_store);
    s_problems = 0;
    assert(pe_phone_parse_calls(&s_store, "pe1.txt", text, (unsigned)n, on_problem, NULL) == s_store.call_count);
    assert(s_problems == 0);
    for (i = 0; i < s_store.call_count; ++i) s_pack[i] = &s_store.calls[i].call;
    s_pack_count = s_store.call_count;
}

static void test_pe1_pack(void) {
    static PePhoneScript s;
    PePhoneRecord r;
    PePhoneContext sewer = {32, 0x68, 1, 3}, park = {87, 0xF8, 2, 3}, carnegie = {1, 0x40, 1, 3};
    int i, k, funny = 0;
    load_pe1();
    assert(s_pack_count == 57);
    memset(&r, 0, sizeof r);
    assert(!strcmp(pe_phone_pick(s_pack, s_pack_count, &sewer, &r, pe_holds, 0)->key, "pe1/sewer_emergency"));
    for (i = 0; i < 64; ++i) {                                                        /* never elsewhere */
        assert(strncmp(pe_phone_pick(s_pack, s_pack_count, &park, &r, pe_holds, (uint32_t)i * 7919u)->key, "pe1/sewer", 9));
        assert(strncmp(pe_phone_pick(s_pack, s_pack_count, &carnegie, &r, pe_holds, (uint32_t)i * 7919u)->key, "pe1/sewer", 9));
    }
    pe_phone_record_played(&r, pe_phone_pick(s_pack, s_pack_count, &sewer, &r, pe_holds, 0));
    assert(strcmp(pe_phone_pick(s_pack, s_pack_count, &sewer, &r, pe_holds, 0)->key, "pe1/sewer_emergency"));   /* once */
    for (i = 0; i < s_pack_count; ++i) {
        const PePhoneCall *c = s_pack[i];
        assert(!strncmp(c->key, "pe1/", 4) && pe_phone_text_ok(c->caller));
        for (k = 0; k < i; ++k) assert(strcmp(c->key, s_pack[k]->key));
        for (k = 0; k < c->line_count; ++k) assert(pe_phone_text_ok(c->lines[k].text));
        assert(c->day_from >= 0 && c->day_to <= 6 && (!c->day_to || c->day_to >= c->day_from));
        pe_phone_script_build(&s, c, adv);
        assert(s.count >= c->line_count + 2 && s.click == s.count - 1);
        funny += c->tone == PE_CALL_FUNNY;
        if (c->priority >= 10) {                     /* set calls: one day, own phones, once */
            assert(c->day_from >= 1 && (!c->day_to || c->day_to == c->day_from));
            assert(c->room_count > 0 && c->once);
            if (c->after) {
                for (k = 0; k < s_pack_count && strcmp(s_pack[k]->key, c->after); ++k) {}
                assert(k < s_pack_count && s_pack[k]->priority > c->priority);   /* chain runs downhill */
                assert(s_pack[k]->tone == c->tone);   /* else Call tone on one side strands the call */
            }
        }
    }
    assert(funny == 21);
}

/* Crossover calls need the Crossover calls switch (phone.crossovers, on by default): off leaves them out. */
static void test_crossovers(void) {
    PePhoneRecord r;
    PePhoneContext x = {1, 0xA0, 2, 3};          /* a phone with no set calls, Day 2 */
    const PePhoneCall *c;
    int i, tagged = 0;
    load_pe1();
    for (i = 0; i < s_pack_count; ++i) {
        const int cross = !strncmp(s_pack[i]->key, "pe1/raccoon_", 12) ||
                          !strncmp(s_pack[i]->key, "pe1/ff_", 7) || !strcmp(s_pack[i]->key, "pe1/dc_regina");
        assert(cross == (s_pack[i]->needs && !strcmp(s_pack[i]->needs, "phone.crossovers")));
        tagged += cross;
    }
    assert(tagged == 13);
    memset(&r, 0, sizeof r);
    for (i = 0; i < 64; ++i) {
        c = pe_phone_pick(s_pack, s_pack_count, &x, &r, pe_holds, (uint32_t)i * 7919u);
        assert(c && strncmp(c->key, "pe1/raccoon_", 12) && strncmp(c->key, "pe1/ff_", 7));
    }
    s_crossovers_on = 1;
    c = pe_phone_pick(s_pack, s_pack_count, &x, &r, pe_holds, 7u);
    assert(c && !strcmp(c->key, "pe1/raccoon_umbrella"));    /* on: the day's crossover comes first */
    s_crossovers_on = 0;
}

/* Baker's cruiser call doesn't wait on the funny call to Wayne's mom: it plays with serious only. */
static void test_cruiser_serious(void) {
    PePhoneRecord r;
    PePhoneContext x = {276, 0xF8, 6, 1};
    load_pe1();
    memset(&r, 0, sizeof r);
    assert(!strcmp(pe_phone_pick(s_pack, s_pack_count, &x, &r, pe_holds, 7u)->key, "pe1/cruiser_baker"));
    /* Mixed: Baker, Wayne's mom, then Ruth at the precinct, ahead of the day's crossover */
    {
        static const char *const order[] = {"pe1/cruiser_baker", "pe1/cruiser_mom", "pe1/precinct_names", "pe1/raccoon_wesker"};
        int i;
        x.tone_mask = 3;
        s_crossovers_on = 1;
        for (i = 0; i < 4; ++i) {
            const PePhoneCall *c = pe_phone_pick(s_pack, s_pack_count, &x, &r, pe_holds, 7u);
            assert(c && !strcmp(c->key, order[i]));
            pe_phone_record_played(&r, c);
        }
        s_crossovers_on = 0;
    }
}

/* A day's set calls play in order at whichever of its phones Aya uses, then the random pool. */
static void test_set_calls(void) {
    static const char *const park_order[] = {"pe1/park_wall", "pe1/park_zoo"};
    static const int park_rooms[] = {87, 59};
    PePhoneRecord r;
    PePhoneContext x = {0, 0xF8, 2, 3}, hall = {20, 0x40, 1, 3}, hall2 = {20, 0xE0, 2, 3};
    const PePhoneCall *c;
    int i;
    load_pe1();
    memset(&r, 0, sizeof r);
    for (i = 0; i < (int)(sizeof park_order / sizeof park_order[0]); ++i) {
        x.room = park_rooms[i];
        c = pe_phone_pick(s_pack, s_pack_count, &x, &r, pe_holds, 12345u);
        assert(c && !strcmp(c->key, park_order[i]));
        pe_phone_record_played(&r, c);
    }
    c = pe_phone_pick(s_pack, s_pack_count, &x, &r, pe_holds, 12345u);
    assert(c && strncmp(c->key, "pe1/park_", 9));                 /* the chain is done */
    /* Warner sent with supplies (pe_shops offers warner.supplies): Wayne calls first, then the wall update */
    memset(&r, 0, sizeof r);
    s_warner_on = 1;
    x.room = 64;
    c = pe_phone_pick(s_pack, s_pack_count, &x, &r, pe_holds, 12345u);
    assert(c && !strcmp(c->key, "pe1/park_wayne"));
    pe_phone_record_played(&r, c);
    assert(!strcmp(pe_phone_pick(s_pack, s_pack_count, &x, &r, pe_holds, 12345u)->key, "pe1/park_wall"));
    s_warner_on = 0;
    x.tone_mask = 2;                                /* funny only: the zoo call needs no serious call first */
    memset(&r, 0, sizeof r);
    assert(!strcmp(pe_phone_pick(s_pack, s_pack_count, &x, &r, pe_holds, 1u)->key, "pe1/park_zoo"));
    {
        PePhoneContext street = {97, 0xA0, 3, 2}, hospital = {126, 0xC0, 4, 2};
        assert(!strcmp(pe_phone_pick(s_pack, s_pack_count, &street, &r, pe_holds, 1u)->key, "pe1/street_hotel"));
        assert(!strcmp(pe_phone_pick(s_pack, s_pack_count, &hospital, &r, pe_holds, 1u)->key, "pe1/hospital_pharmacy"));
    }
    memset(&r, 0, sizeof r);
    assert(!strcmp(pe_phone_pick(s_pack, s_pack_count, &hall, &r, pe_holds, 7u)->key, "pe1/hall_report"));
    assert(strcmp(pe_phone_pick(s_pack, s_pack_count, &hall2, &r, pe_holds, 7u)->key, "pe1/hall_report"));   /* Day 1 only */
    /* a full once list forgets the oldest: still no repeat, the old day's call can't fit any more */
    memset(&r, 0, sizeof r);
    pe_phone_record_played(&r, pe_phone_pick(s_pack, s_pack_count, &hall, &r, pe_holds, 7u));
    for (i = 0; i < s_pack_count; ++i) if (s_pack[i]->once) pe_phone_record_played(&r, s_pack[i]);
    hall2.room = 20;
    for (i = 0; i < 64; ++i)
        assert(strcmp(pe_phone_pick(s_pack, s_pack_count, &hall2, &r, pe_holds, (uint32_t)i * 7919u)->key, "pe1/hall_report"));
}

/* ---- call files v2 ---- */

static const PePhoneCall *find_call(const char *key) {
    int i;
    for (i = 0; i < pe_phone_store_call_count(&s_store); ++i) {
        const PePhoneCall *c = pe_phone_store_call(&s_store, i);
        if (c && !strcmp(c->key, key)) return c;
    }
    return NULL;
}

static int parse_in(const char *file, const char *pack, const char *text) {
    s_problems = 0;
    s_problem[0] = 0;
    (void)pe_phone_parse_file(&s_store, file, pack, text, (unsigned)strlen(text), on_problem, NULL);
    return s_problems;
}

static int has_room(const PePhoneCall *c, int room) {
    int i;
    for (i = 0; c && c->rooms && i < c->room_count; ++i) if (c->rooms[i] == room) return 1;
    return 0;
}

/* Sections, names across files, defaults and pools. */
static void test_v2_files(void) {
    const PePhoneCall *c;
    pe_phone_store_clear(&s_store);
    /* a call file read before the places it names: names are matched after everything is read */
    assert(parse_in("pe1/day2.txt", "pe1",
        "format = 2\n[defaults]\nday = 2\ntone = serious\n\n"
        "[park_wall]\ncaller = cathy\nkind = story\nphones = central_park\npriority = 11\nonce = yes\nthem: Hi.\naya: Hello.\n\n"
        "[park_wayne]\ncaller = Wayne\nkind = gameplay\nphones = central_park\nneeds = warner.supplies !warner.met\nthem: Armory.\n\n"
        "[museum_chat]\ncaller = Guard\nareas = museum\ntone = funny\nthem: Closed.\n\n"
        "[late]\ncaller = Cathy\nday = any\npool = day3_pool\nthem: Late.\n") == 0);
    assert(parse_in("pe1/places.txt", "pe1",
        "format = 2\n[phone central_park]\nplace = Central Park and the zoo\nrooms = 59 64 75\n"
        "[phone museum_first]\nrooms = 195\n[phone museum_second]\nrooms = 196 237\n"
        "[area museum]\nphones = museum_first museum_second\n[area city]\nareas = museum\nphones = central_park\n") == 0);
    assert(parse_in("pe1/pack.txt", "pe1",
        "format = 2\n[pack pe1]\ntitle = Parasite Eve\n[caller cathy]\nname = Cathy\n"
        "[pool day3_pool]\nday = 3\nweight = 4\n") == 0);
    /* another file adds a room to the same phone */
    assert(parse_in("mine/extra.txt", "mine", "format = 2\n[phone central_park]\nrooms = 87\n") == 0);
    assert(pe_phone_store_resolve(&s_store, on_problem, NULL) == 4 && s_problems == 0);

    c = find_call("pe1/park_wall");
    assert(c && !strcmp(c->caller, "Cathy") && c->kind == PE_CALL_KIND_STORY && c->day_from == 2 && c->once);
    assert(c->room_count == 4 && has_room(c, 59) && has_room(c, 87));        /* rooms from both files */
    c = find_call("pe1/park_wayne");
    assert(c && c->kind == PE_CALL_KIND_GAMEPLAY && !strcmp(c->caller, "Wayne") && !strcmp(c->needs, "warner.supplies !warner.met"));
    c = find_call("pe1/museum_chat");
    assert(c && c->tone == PE_CALL_FUNNY && c->room_count == 3 && has_room(c, 237) && c->kind == PE_CALL_KIND_CHATTER);
    c = find_call("pe1/late");                       /* its own day = any beats the file's 2; the pool's gate makes it 3 */
    assert(c && c->day_from == 3 && c->weight == 4);
    assert(pe_phone_store_point(&s_store, "central_park") && pe_phone_store_area(&s_store, "city"));
    assert(c->kind == PE_CALL_KIND_CHATTER);

    /* picking: gameplay beats story and ignores Call tone; until retires */
    {
        PePhoneRecord r;
        PePhoneContext park = {64, 0xF8, 2, 2};       /* funny only */
        const PePhoneCall *list[8];
        int n = 0, i;
        for (i = 0; i < pe_phone_store_call_count(&s_store); ++i) if (pe_phone_store_call(&s_store, i)) list[n++] = pe_phone_store_call(&s_store, i);
        memset(&r, 0, sizeof r);
        s_warner_on = 1;
        c = pe_phone_pick(list, n, &park, &r, pe_holds, 1u);
        assert(c && !strcmp(c->key, "pe1/park_wayne"));
        s_warner_on = 0;
        c = pe_phone_pick(list, n, &park, &r, pe_holds, 1u);
        assert(!c);                                   /* the story call is serious, and the tone is funny only */
        park.tone_mask = 3;
        c = pe_phone_pick(list, n, &park, &r, pe_holds, 1u);
        assert(c && !strcmp(c->key, "pe1/park_wall"));
    }
}

static void test_v2_mistakes(void) {
    pe_phone_store_clear(&s_store);
    /* format 2: an unknown setting is a mistake, the call left out */
    assert(parse_in("a.txt", NULL, "format = 2\n[m/a]\ncaller = X\ncolour = red\nthem: Hi.\n") > 0 && strstr(s_problem, "unknown setting"));
    /* a setting for a later phase: known, but needs a newer game */
    assert(parse_in("b.txt", NULL, "format = 2\n[m/b]\ncaller = X\ndeliver = keep\nthem: Hi.\n") > 0 && strstr(s_problem, "newer version"));
    assert(parse_in("c.txt", NULL, "[m/c]\ncaller = X\ntext: A letter.\n") > 0 && strstr(s_problem, "newer version"));
    /* an unknown kind of section is skipped whole; the next call still loads */
    assert(parse_in("d.txt", NULL, "[mailbox x]\nfoo = bar\n[m/d]\ncaller = X\nthem: Hi.\n") == 1 && strstr(s_problem, "skipped"));
    /* a newer format: the whole file is left out */
    assert(parse_in("e.txt", NULL, "format = 3\n[m/e]\ncaller = X\nthem: Hi.\n") == 1 && strstr(s_problem, "format 3"));
    /* [defaults] only first; a setting in the wrong section; a call naming another pack in a pack folder */
    assert(parse_in("f.txt", NULL, "[m/f]\ncaller = X\nthem: Hi.\n[defaults]\nday = 2\n") == 1 && strstr(s_problem, "first section"));
    assert(parse_in("g.txt", NULL, "format = 2\n[phone p]\nrooms = 5\nonce = yes\n") > 0 && strstr(s_problem, "can't be used"));
    assert(parse_in("pe1/h.txt", "pe1", "[mine/h]\ncaller = X\nthem: Hi.\n") > 0 && strstr(s_problem, "belongs to its pack"));
    s_problems = 0;
    assert(pe_phone_store_resolve(&s_store, on_problem, NULL) == 2);   /* m/d and m/f */
    assert(find_call("m/d") && find_call("m/f") && !find_call("m/e") && !find_call("m/a"));

    /* names that don't exist, retired keys, a pack switched off */
    pe_phone_store_clear(&s_store);
    parse_in("x/a.txt", "x", "format = 2\n[pack x]\nretired = old\n[old]\ncaller = X\nthem: Hi.\n"
                             "[p1]\ncaller = X\nphones = nowhere\nthem: Hi.\n[p2]\ncaller = X\npool = nopool\nthem: Hi.\n"
                             "[ok]\ncaller = X\nthem: Hi.\n");
    parse_in("y/a.txt", "y", "format = 2\n[pack y]\nenabled = no\n[quiet]\ncaller = X\nthem: Hi.\n");
    s_problems = 0;
    assert(pe_phone_store_resolve(&s_store, on_problem, NULL) == 1 && find_call("x/ok") && !find_call("y/quiet"));
    assert(s_problems == 6);                         /* retired, nowhere, nopool: each with its "left out" */
}

static void test_v2_hashes(void) {
    PePhoneLine a[2] = {{PE_CALL_CALLER, "Hello  there."}, {PE_CALL_AYA, " Hi."}};
    PePhoneLine b[2] = {{PE_CALL_CALLER, "Hello there. "}, {PE_CALL_AYA, "Hi."}};
    PePhoneLine d[2] = {{PE_CALL_AYA, "Hello there."}, {PE_CALL_AYA, "Hi."}};
    PePhoneCall ca, cb, cd;
    memset(&ca, 0, sizeof ca);
    ca.lines = a; ca.line_count = 2;
    cb = ca; cb.lines = b;
    cd = ca; cd.lines = d;
    assert(pe_phone_fingerprint(&ca) == pe_phone_fingerprint(&cb));   /* spacing doesn't count */
    assert(pe_phone_fingerprint(&ca) != pe_phone_fingerprint(&cd));   /* the speaker does */
    assert((uint16_t)(pe_phone_key_hash32("pe1/pizza") ^ (pe_phone_key_hash32("pe1/pizza") >> 16)) == pe_phone_key_hash("pe1/pizza"));
}

/* Pools in picking (phase 1b): switches, limits, cooldowns, fallback, share, prefer, boost. */
static PePhonePickPool s_pp[PE_PHONE_STORE_POOLS];
static PePhonePoolCount s_pc[PE_PHONE_STORE_POOLS];
static int s_pool_of[PE_PHONE_STORE_CALLS];
static uint8_t s_level_of[PE_PHONE_STORE_CALLS];
static const PePhoneCall *s_list[PE_PHONE_STORE_CALLS];

/* Every loaded call into s_list and a setup over the store's pools. Returns how many calls. */
static int pool_setup(PePhonePickSetup *s) {
    int i, n = 0;
    memset(s, 0, sizeof *s);
    memset(s_pc, 0, sizeof s_pc);
    s->pool_count = pe_phone_store_pick_pools(&s_store, s_pp, PE_PHONE_STORE_POOLS, &s->prefer, s->boost);
    s->pools = s_pp;
    s->counts = s_pc;
    s->pool_of = s_pool_of;
    s->level_of = s_level_of;
    for (i = 0; i < pe_phone_store_call_count(&s_store); ++i) {
        if (!pe_phone_store_call(&s_store, i)) continue;
        s_list[n] = &s_store.calls[i].call;
        s_pool_of[n] = s_store.calls[i].pool;
        s_level_of[n] = s_store.calls[i].level;
        ++n;
    }
    return n;
}

static int pool_index(const char *name) {
    int i;
    for (i = 0; i < s_store.pool_count; ++i) if (!strcmp(s_store.pools[i].name, name)) return i;
    return -1;
}

static const char *pick_key(const PePhonePickSetup *s, int n, const PePhoneContext *x, const PePhoneRecord *r, uint32_t roll) {
    const int at = pe_phone_pick_at(s_list, n, s, x, r, pe_holds, roll);
    return at >= 0 ? s_list[at]->key : NULL;
}

static void test_v2_pools(void) {
    PePhonePickSetup s;
    PePhoneContext x = {75, 0x90, 2, 3};
    PePhoneRecord r;
    const PePhonePool *pl;
    int n, a = 0, roll;

    /* the settings */
    pe_phone_store_clear(&s_store);
    assert(parse_in("t/pools.txt", "t",
        "format = 2\n[pool general]\nprefer = boost\nboost = phone 4, day 2\n"
        "[pool news]\nshare = 3\nlimit = 1 per day\ncooldown = 2\n"
        "[pool quiet]\nfallback = yes\n"
        "[pool extra]\nswitch = Extra calls\nswitch_default = off\nswitch_help = More calls.\n") == 0);
    pl = pe_phone_store_pool(&s_store, "news");
    assert(pl && pl->share == 3 && pl->limit_per == PE_LIMIT_DAY && pl->limit_count == 1 && pl->cooldown == 2);
    pl = pe_phone_store_pool(&s_store, "general");
    assert(pl && pl->prefer == PE_PREFER_BOOST && pl->boost[PE_LEVEL_PHONE] == 4 && pl->boost[PE_LEVEL_DAY] == 2 && pl->boost[PE_LEVEL_AREA] == 1);
    pl = pe_phone_store_pool(&s_store, "extra");
    assert(pl && !strcmp(pl->switch_label, "Extra calls") && pl->switch_default == 0);
    /* a second definition only adds what the first didn't say */
    assert(parse_in("t/more.txt", "t", "format = 2\n[pool news]\nshare = 9\nfallback = no\n") == 0);
    assert(pe_phone_store_pool(&s_store, "news")->share == 3);
    /* mistakes */
    assert(parse_in("t/bad.txt", "t", "format = 2\n[pool p1]\nprefer = nearest\n") == 2);              /* only in general */
    assert(parse_in("t/bad2.txt", "t", "format = 2\n[pool p2]\nlimit = 2 a day\n") == 2);
    assert(parse_in("t/bad3.txt", "t", "format = 2\n[pool general]\nday = 2\n") == 2);                  /* every call is in it */
    assert(parse_in("t/bad4.txt", "t", "format = 2\n[pool p3]\nshare = 0\n") == 2);
    assert(parse_in("t/bad5.txt", "t", "format = 2\n[pool general]\nboost = phone\n") == 2);

    /* switches, limits, cooldown, fallback */
    pe_phone_store_clear(&s_store);
    assert(parse_in("t/calls.txt", "t",
        "format = 2\n"
        "[pool news]\nlimit = 1 per day\n[pool cool]\ncooldown = 2\n[pool quiet]\nfallback = yes\n[pool extra]\nswitch = Extra\n"
        "[plain]\ncaller = A\nthem: Plain.\n"
        "[news1]\ncaller = A\npool = news\nthem: News.\n"
        "[cool1]\ncaller = A\npool = cool\nthem: Cool.\n"
        "[quiet1]\ncaller = A\npool = quiet\nthem: No answer.\n"
        "[extra1]\ncaller = A\npool = extra\nthem: Extra.\n") == 0);
    (void)pe_phone_store_resolve(&s_store, on_problem, NULL);
    n = pool_setup(&s);
    assert(n == 5);
    memset(&r, 0, sizeof r);
    /* the extra pool switched off: never; the fallback: never while others fit */
    s_pp[pool_index("extra")].on = 0;
    for (roll = 0; roll < 200; ++roll) {
        const char *k = pick_key(&s, n, &x, &r, (uint32_t)roll * 2654435761u);
        assert(k && strcmp(k, "t/extra1") && strcmp(k, "t/quiet1"));
    }
    /* news: one a day */
    pe_phone_pools_played(&s, pool_index("news"), &x);
    assert(!pe_phone_pool_open(&s, pool_index("news"), &x));
    x.day = 3;
    assert(pe_phone_pool_open(&s, pool_index("news"), &x));
    x.day = 2;
    /* cool: two other calls between */
    pe_phone_pools_played(&s, pool_index("cool"), &x);
    for (roll = 0; roll < 100; ++roll) assert(strcmp(pick_key(&s, n, &x, &r, (uint32_t)roll * 2654435761u), "t/cool1"));
    pe_phone_pools_played(&s, -1, &x);
    pe_phone_pools_played(&s, -1, &x);
    for (roll = 0, a = 0; roll < 100; ++roll) a += !strcmp(pick_key(&s, n, &x, &r, (uint32_t)roll * 2654435761u), "t/cool1");
    assert(a > 0);
    /* nothing else fits: the fallback */
    x.tone_mask = 1 << PE_CALL_SERIOUS;
    s_pp[pool_index("news")].on = s_pp[pool_index("cool")].on = 0;
    {
        PePhoneRecord heard = r;
        assert(!strcmp(s_list[0]->key, "t/plain"));                  /* in the general pool */
        pe_phone_record_played(&heard, s_list[0]);                     /* the last one played: still picked */
        assert(!strcmp(pick_key(&s, n, &x, &heard, 1), "t/plain"));
        s_list[0] = NULL;                                              /* gone: only the fallback is left */
        assert(!strcmp(pick_key(&s, n, &x, &heard, 1), "t/quiet1"));
        s_list[0] = &s_store.calls[0].call;
    }

    /* share: a pool of share 3 against general's own calls (one entry of share 1) */
    pe_phone_store_clear(&s_store);
    assert(parse_in("t/share.txt", "t",
        "format = 2\n[pool big]\nshare = 3\n"
        "[g1]\ncaller = A\nthem: G.\n[g2]\ncaller = A\nthem: G.\n[b1]\ncaller = A\npool = big\nthem: B.\n") == 0);
    (void)pe_phone_store_resolve(&s_store, on_problem, NULL);
    n = pool_setup(&s);
    memset(&r, 0, sizeof r);
    x.tone_mask = 3;
    for (roll = 0, a = 0; roll < 4000; ++roll) a += !strcmp(pick_key(&s, n, &x, &r, (uint32_t)roll * 2654435761u + 1), "t/b1");
    assert(a > 2600 && a < 3400);                                       /* about 3 in 4 */

    /* prefer = nearest: a call at this phone always beats everywhere's; boost makes it likelier */
    pe_phone_store_clear(&s_store);
    assert(parse_in("t/near.txt", "t",
        "format = 2\n[pool general]\nprefer = nearest\n"
        "[here]\ncaller = A\nrooms = 75\nthem: Here.\n[any1]\ncaller = A\nthem: Any.\n[any2]\ncaller = A\nthem: Any.\n") == 0);
    (void)pe_phone_store_resolve(&s_store, on_problem, NULL);
    n = pool_setup(&s);
    assert(s.prefer == PE_PREFER_NEAREST);
    for (roll = 0; roll < 100; ++roll) assert(!strcmp(pick_key(&s, n, &x, &r, (uint32_t)roll * 2654435761u), "t/here"));
    x.room = 76;                                                        /* another phone: everywhere's */
    for (roll = 0; roll < 100; ++roll) assert(strcmp(pick_key(&s, n, &x, &r, (uint32_t)roll * 2654435761u), "t/here"));
    x.room = 75;
    s.prefer = PE_PREFER_BOOST;
    s.boost[PE_LEVEL_PHONE] = 4;
    for (roll = 0, a = 0; roll < 4000; ++roll) a += !strcmp(pick_key(&s, n, &x, &r, (uint32_t)roll * 2654435761u + 7), "t/here");
    assert(a > 2800 && a < 3600);                                       /* 4 against 1 */
    s.prefer = PE_PREFER_MIXED;                                         /* mixed: by weight, as before */
    for (roll = 0, a = 0; roll < 3000; ++roll) a += !strcmp(pick_key(&s, n, &x, &r, (uint32_t)roll * 2654435761u + 3), "t/here");
    assert(a > 800 && a < 1200);

    /* format 1 crossover set calls join a crossover pool; chatter with the same needs stays general */
    pe_phone_store_clear(&s_store);
    assert(parse_in("pools (built in)", NULL, "format = 2\n[pool crossover]\nswitch = Crossover calls\n") == 0);
    assert(parse_in("t/v1.txt", NULL,
        "[t/set]\ncaller = A\npriority = 1\nneeds = phone.crossovers\nthem: Set.\n"
        "[t/chat]\ncaller = A\nneeds = phone.crossovers\nthem: Chat.\n") == 0);
    (void)pe_phone_store_resolve(&s_store, on_problem, NULL);
    assert(s_store.calls[0].pool == pool_index("crossover"));
    assert(s_store.calls[1].pool == -1);
}

/* ---- phase 1c: the pe1 pack folder, release updates, upgrading ---- */

#ifndef PE_PHONE_PACK_DIR
#define PE_PHONE_PACK_DIR "mods/pe_phone/calls/pe1"
#endif

/* the game's own pools (pe_phone_packs.c reads the same text first) */
static const char k_pools[] = "format = 2\n[pool crossover]\nswitch = Crossover calls\n";
/* pe1's files in the order the game reads them: pack.txt, places.txt, then by name */
static const char *const k_pack_files[] = {"pack.txt", "places.txt", "chatter.txt", "crossover.txt", "day1.txt",
                                           "day2.txt", "day3.txt", "day4.txt", "day5.txt", "day6.txt"};

static char *slurp(const char *path, unsigned *size) {
    FILE *f = fopen(path, "rb");
    char *data;
    long n;
    assert(f);
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    data = (char *)malloc((size_t)n + 1);
    assert(data && fread(data, 1, (size_t)n, f) == (size_t)n);
    fclose(f);
    data[n] = 0;
    *size = (unsigned)n;
    return data;
}

static char *pack_file(const char *name, unsigned *size) {
    char path[600];
    snprintf(path, sizeof path, "%s/%s", PE_PHONE_PACK_DIR, name);
    return slurp(path, size);
}

typedef struct Picker {
    PePhonePickSetup s;
    PePhonePickPool pp[PE_PHONE_STORE_POOLS];
    PePhonePoolCount pc[PE_PHONE_STORE_POOLS];
    int pool_of[PE_PHONE_STORE_CALLS];
    uint8_t level_of[PE_PHONE_STORE_CALLS];
    const PePhoneCall *list[PE_PHONE_STORE_CALLS];
    int n;
} Picker;

static void picker_make(Picker *k, PePhoneStore *st) {
    int i;
    memset(k, 0, sizeof *k);
    k->s.pool_count = pe_phone_store_pick_pools(st, k->pp, PE_PHONE_STORE_POOLS, &k->s.prefer, k->s.boost);
    k->s.pools = k->pp;
    k->s.counts = k->pc;
    k->s.pool_of = k->pool_of;
    k->s.level_of = k->level_of;
    for (i = 0; i < pe_phone_store_call_count(st); ++i) {
        if (!pe_phone_store_call(st, i)) continue;
        k->list[k->n] = &st->calls[i].call;
        k->pool_of[k->n] = st->calls[i].pool;
        k->level_of[k->n] = st->calls[i].level;
        ++k->n;
    }
}

static void picker_switches(Picker *k, PePhoneStore *st) {
    int i;
    for (i = 0; i < st->pool_count; ++i) k->pp[i].on = !st->pools[i].switch_label || s_crossovers_on;
}

static const PePhoneCall *picker_pick(Picker *k, const PePhoneContext *x, const PePhoneRecord *r, uint32_t roll) {
    const int at = pe_phone_pick_at(k->list, k->n, &k->s, x, r, pe_holds, roll);
    return at >= 0 ? k->list[at] : NULL;
}

static void picker_played(Picker *k, const PePhoneCall *c, const PePhoneContext *x, PePhoneRecord *r) {
    int i;
    for (i = 0; i < k->n && k->list[i] != c; ++i) {}
    pe_phone_record_played(r, c);
    pe_phone_pools_played(&k->s, i < k->n ? k->pool_of[i] : -1, x);
}

static PePhoneStore s_old, s_new;
static Picker s_kold, s_knew;

static void load_pack_into(PePhoneStore *st) {
    unsigned i, size;
    pe_phone_store_clear(st);
    s_problems = 0;
    (void)pe_phone_parse_file(st, "pools (built in)", NULL, k_pools, (unsigned)strlen(k_pools), on_problem, NULL);
    for (i = 0; i < sizeof k_pack_files / sizeof k_pack_files[0]; ++i) {
        char shown[64], *text = pack_file(k_pack_files[i], &size);
        snprintf(shown, sizeof shown, "pe1/%s", k_pack_files[i]);
        (void)pe_phone_parse_file(st, shown, "pe1", text, size, on_problem, NULL);
        free(text);
    }
    (void)pe_phone_store_resolve(st, on_problem, NULL);
    assert(s_problems == 0);
}

static int story_day(unsigned story) {
    return story < 0x80 ? 1 : story < 0x138 ? 2 : story < 0x1B0 ? 3 : story < 0x218 ? 4 : story < 0x2D3 ? 5 : 6;
}

/* The pe1 folder plays exactly the calls the old pe1.txt did: at every phone, story value, tone and
 * switch, through ten calls in a row. The one change on purpose: Wayne's Central Park call is now
 * gameplay, so it plays whatever the Call tone. */
static void test_v2_pack_same(void) {
    static const int rooms[] = {1, 20, 32, 42, 59, 64, 75, 87, 97, 99, 112, 126, 138, 154, 163, 176, 184,
                                195, 196, 237, 238, 266, 276, 325, 340};
    unsigned size, story, ri;
    char *v1 = slurp(PE_PHONE_CALLS_FILE, &size);
    int tone, warner, cross, step, calls_old = 0, calls_new = 0, i, picks = 0, wayne = 0;
    pe_phone_store_clear(&s_old);
    s_problems = 0;
    (void)pe_phone_parse_file(&s_old, "pools (built in)", NULL, k_pools, (unsigned)strlen(k_pools), on_problem, NULL);
    (void)pe_phone_parse_file(&s_old, "pe1.txt", NULL, v1, size, on_problem, NULL);
    (void)pe_phone_store_resolve(&s_old, on_problem, NULL);
    assert(s_problems == 0);
    free(v1);
    load_pack_into(&s_new);
    for (i = 0; i < s_old.call_count; ++i) calls_old += pe_phone_store_call(&s_old, i) != NULL;
    for (i = 0; i < s_new.call_count; ++i) calls_new += pe_phone_store_call(&s_new, i) != NULL;
    assert(calls_old == 57 && calls_new == 57);
    picker_make(&s_kold, &s_old);
    picker_make(&s_knew, &s_new);
    for (ri = 0; ri < sizeof rooms / sizeof rooms[0]; ++ri)
        for (story = 0; story < 0x330; story += 0x10)
            for (tone = 1; tone <= 3; ++tone)
                for (warner = 0; warner < 2; ++warner)
                    for (cross = 0; cross < 2; ++cross) {
                        PePhoneRecord ro, rn;
                        PePhoneContext x;
                        x.room = rooms[ri];
                        x.story = story;
                        x.day = story_day(story);
                        x.tone_mask = tone;
                        s_warner_on = warner;
                        s_crossovers_on = cross;
                        memset(&ro, 0, sizeof ro);
                        memset(&rn, 0, sizeof rn);
                        memset(s_kold.pc, 0, sizeof s_kold.pc);
                        memset(s_knew.pc, 0, sizeof s_knew.pc);
                        picker_switches(&s_kold, &s_old);
                        picker_switches(&s_knew, &s_new);
                        for (step = 0; step < 10; ++step) {
                            const uint32_t roll = (uint32_t)(step + 1) * 2654435761u ^ (uint32_t)(rooms[ri] * 40503u + story);
                            const PePhoneCall *a = picker_pick(&s_kold, &x, &ro, roll), *b = picker_pick(&s_knew, &x, &rn, roll);
                            ++picks;
                            if (b && !strcmp(b->key, "pe1/park_wayne") && !(tone & (1 << PE_CALL_SERIOUS))) { ++wayne; break; }
                            /* Intentional v2 fix: pe1/dc_regina is now scoped to areas = museum (195, 196, 237, 238, 340) */
                            if (a && !strcmp(a->key, "pe1/dc_regina") &&
                                x.room != 195 && x.room != 196 && x.room != 237 && x.room != 238 && x.room != 340) break;
                            if (!a || !b) {
                                if (a != b) printf("room %d story 0x%X tone %d: %s / %s\n", x.room, story, tone, a ? a->key : "-", b ? b->key : "-");
                                assert(a == b);
                                break;
                            }
                            if (strcmp(a->key, b->key))
                                printf("room %d story 0x%X tone %d warner %d cross %d step %d: %s / %s\n", x.room, story, tone,
                                       warner, cross, step, a->key, b->key);
                            assert(!strcmp(a->key, b->key));
                            assert(a->line_count == b->line_count && !strcmp(a->caller, b->caller));
                            assert(pe_phone_fingerprint(a) == pe_phone_fingerprint(b));
                            picker_played(&s_kold, a, &x, &ro);
                            picker_played(&s_knew, b, &x, &rn);
                        }
                    }
    s_warner_on = s_crossovers_on = 0;
    assert(picks > 10000 && wayne > 0);
}

static const PePhoneUpdateFile *upd_file(const PePhoneUpdate *u, const char *name) {
    int i;
    for (i = 0; i < u->file_count; ++i) if (!strcmp(u->files[i].name, name)) return &u->files[i];
    return NULL;
}

/* What a release does to the player's copy: the design's 4.11 table, row by row. */
static void test_v2_update(void) {
    static const char base1[] = "format = 2\n\n[defaults]\nday = 1\n\n[a]\ncaller = A\nthem: A one.\n\n# about b\n[b]\ncaller = B\nthem: B one.\n\n"
                                "[c]\ncaller = C\nthem: C.\n\n[e]\ncaller = E\nthem: E.\n\n[x]\ncaller = X\nthem: X one.\n\n[y]\ncaller = Y\nthem: Y one.\n";
    static const char base2[] = "format = 2\n\n[defaults]\nday = 2\n\n[f]\ncaller = F\nthem: F.\n";
    static const char rel1[] = "format = 2\n\n[defaults]\nday = 1\n\n[a]\ncaller = A\nthem: A two.\n\n[d]\ncaller = D\nthem: D new.\n\n# about b\n[b]\ncaller = B\nthem: B one.\n\n"
                               "[x]\ncaller = X\nthem: X two.\n\n[y]\ncaller = Y\nthem: Y two.\n";
    static const char rel2[] = "format = 2\n\n[defaults]\nday = 2\n\n[e]\ncaller = E\nthem: E.\n\n[f]\ncaller = F\nthem: F.\n";
    static const char mine1[] = "format = 2\n\n[defaults]\nday = 1\n\n[a]\ncaller = A\nthem: A one.\n\n# about b\n[b]\ncaller = B\nthem: B, as I wrote it.\n\n"
                                "[c]\ncaller = C\nthem: C.\n\n[e]\ncaller = E\nthem: E.\n\n[x]\ncaller = X\nthem: X, mine.\n\n[p]\ncaller = P\nthem: My own.\n";
    PePhoneText base[2] = {{"day1.txt", base1, sizeof base1 - 1}, {"day2.txt", base2, sizeof base2 - 1}};
    PePhoneText rel[2] = {{"day1.txt", rel1, sizeof rel1 - 1}, {"day2.txt", rel2, sizeof rel2 - 1}};
    PePhoneText mine[2] = {{"day1.txt", mine1, sizeof mine1 - 1}, {"day2.txt", base2, sizeof base2 - 1}};
    PePhoneText again[2];
    static PePhoneUpdate u, v;
    const PePhoneUpdateFile *f1, *f2;
    assert(pe_phone_update(base, 2, mine, 2, rel, 2, "pe1", &u));
    f1 = upd_file(&u, "day1.txt");
    f2 = upd_file(&u, "day2.txt");
    assert(f1 && f1->action == PE_UPDATE_WRITE && f2 && f2->action == PE_UPDATE_WRITE);
    assert(strstr(f1->text, "A two."));                                  /* unchanged by the player: updated */
    assert(strstr(f1->text, "B, as I wrote it.") && strstr(f1->text, "# about b")); /* edited: kept, with its comment */
    assert(!strstr(f1->text, "[c]"));                                   /* unchanged, removed by the release */
    assert(strstr(f1->text, "[d]") && strstr(f1->text, "[d]") > strstr(f1->text, "[a]") &&
           strstr(f1->text, "[d]") < strstr(f1->text, "[b]"));          /* added where the release has it */
    assert(!strstr(f1->text, "[e]") && strstr(f2->text, "[e]"));        /* moved, unedited: moves too */
    assert(strstr(f1->text, "X, mine.") && f1->conflicts && strstr(f1->conflicts, "X two."));   /* both changed */
    assert(!strstr(f1->text, "[y]"));                                   /* deleted by the player: stays deleted */
    assert(strstr(f1->text, "[p]"));                                    /* the player's own */
    assert(u.updated == 1 && u.added == 1 && u.removed == 1 && u.moved == 1 && u.conflicts == 1);
    assert(strstr(u.report, "conflict") && strstr(u.report, "pe1/x"));
    /* a second start with nothing new: nothing changes */
    again[0].name = "day1.txt"; again[0].text = f1->text; again[0].size = f1->size;
    again[1].name = "day2.txt"; again[1].text = f2->text; again[1].size = f2->size;
    assert(pe_phone_update(rel, 2, again, 2, rel, 2, "pe1", &v));
    assert(upd_file(&v, "day1.txt")->action == PE_UPDATE_SAME && upd_file(&v, "day2.txt")->action == PE_UPDATE_SAME);
    assert(!v.updated && !v.added && !v.removed && !v.conflicts);
    pe_phone_update_free(&v);
    /* no base copy: every difference counts as the player's, and nothing is lost */
    assert(pe_phone_update(NULL, 0, mine, 2, rel, 2, "pe1", &v));
    f1 = upd_file(&v, "day1.txt");
    assert(f1 && strstr(f1->text, "B, as I wrote it.") && strstr(f1->text, "A one.") && strstr(f1->text, "[c]"));
    assert(f1->conflicts && strstr(f1->conflicts, "A two."));
    pe_phone_update_free(&v);
    pe_phone_update_free(&u);
    /* a new file in the release; a file the player deleted stays deleted */
    {
        PePhoneText rel3[3] = {{"day1.txt", rel1, sizeof rel1 - 1}, {"day2.txt", rel2, sizeof rel2 - 1}, {"day3.txt", base2, sizeof base2 - 1}};
        assert(pe_phone_update(base, 2, mine, 1, rel3, 3, "pe1", &v));
        assert(!upd_file(&v, "day2.txt") || upd_file(&v, "day2.txt")->action == PE_UPDATE_SAME);
        assert(upd_file(&v, "day3.txt") && upd_file(&v, "day3.txt")->action == PE_UPDATE_WRITE);
        pe_phone_update_free(&v);
    }
}

/* Upgrade call files on the old pe1.txt: it means the same in format 2, and upgrading twice
 * changes nothing. */
static void test_v2_upgrade(void) {
    static PePhoneRoomSet sets[PE_PHONE_STORE_POINTS + PE_PHONE_STORE_AREAS];
    unsigned size, out_size = 0, psize, fit_size = 0;
    char *v1 = slurp(PE_PHONE_CALLS_FILE, &size), *places = pack_file("places.txt", &psize), *report = NULL, *v2, *fit;
    int nsets, i, calls = 0;
    pe_phone_store_clear(&s_store);
    s_problems = 0;
    (void)pe_phone_parse_file(&s_store, "pe1/places.txt", "pe1", places, psize, on_problem, NULL);
    nsets = pe_phone_store_room_sets(&s_store, sets, (int)(sizeof sets / sizeof sets[0]));
    assert(nsets >= 13);
    v2 = pe_phone_upgrade(v1, size, sets, nsets, &report, &out_size);
    assert(v2 && report);
    assert(!strncmp(v2, "format = 2", 10));
    assert(strstr(v2, "phones = central_park") && strstr(v2, "phones = hospital") && strstr(v2, "areas = museum"));
    assert(strstr(v2, "pool = crossover") && !strstr(v2, "phone.crossovers\n"));
    assert(strstr(report, "added kind = story"));
    assert(!pe_phone_upgrade(v2, out_size, sets, nsets, NULL, NULL));       /* already format 2 */
    (void)pe_phone_parse_file(&s_store, "k_pools", NULL, k_pools, (unsigned)strlen(k_pools), on_problem, NULL);
    (void)pe_phone_parse_file(&s_store, "pe1.txt", NULL, v2, out_size, on_problem, NULL);
    (void)pe_phone_store_resolve(&s_store, on_problem, NULL);
    assert(s_problems == 0);
    for (i = 0; i < s_store.call_count; ++i) {
        const PePhoneCall *c = pe_phone_store_call(&s_store, i);
        const PePhoneCall *was = NULL;
        int k;
        if (!c) continue;
        ++calls;
        for (k = 0; k < s_old.call_count; ++k)
            if (pe_phone_store_call(&s_old, k) && !strcmp(s_old.calls[k].call.key, c->key)) was = &s_old.calls[k].call;
        assert(was);                                         /* the same settings once read */
        assert(c->priority == was->priority && c->day_from == was->day_from && c->tone == was->tone &&
               c->once == was->once && c->room_count == was->room_count && c->weight == was->weight);
        assert((c->kind == PE_CALL_KIND_STORY) == (was->priority > 0));
    }
    assert(calls == 57);
    /* a call moved into a file whose [defaults] it didn't set: it keeps its old meaning */
    {
        static const char call[] = "[pe1/x]\ncaller = A\nthem: Hi.\n";
        static const char defaults[] = "[defaults]\nday = 2\nkind = story\ntone = funny\n";
        fit = pe_phone_upgrade_fit(call, sizeof call - 1, defaults, sizeof defaults - 1, &fit_size);
        assert(fit && strstr(fit, "day = any") && strstr(fit, "kind = chatter") && strstr(fit, "tone = serious"));
        assert(strstr(fit, "[pe1/x]") < strstr(fit, "day = any") && strstr(fit, "them: Hi."));
        free(fit);
    }
    free(v1);
    free(v2);
    free(places);
    free(report);
}

/* A broken call is remembered by key, and the game's own version can be read on its own. */
static void test_v2_fallback(void) {
    unsigned size = 0, alone_size = 0;
    char *day2 = pack_file("day2.txt", &size), *alone;
    pe_phone_store_clear(&s_store);
    assert(parse_in("pe1/day2.txt", "pe1", "format = 2\n[defaults]\nday = 2\n\n[precinct_lab]\ncaller = Crime Lab\nday = 9\nthem: Hi.\n") > 0);
    assert(s_store.broken_count == 1 && !strcmp(s_store.broken[0].what, "pe1/precinct_lab"));
    alone = pe_phone_block_alone(day2, size, "pe1", "pe1/precinct_lab", &alone_size);
    assert(alone && strstr(alone, "[defaults]") && strstr(alone, "[precinct_lab]") && !strstr(alone, "[museum_records]"));
    assert(parse_in("pe1/day2.txt (built in)", "pe1", alone) == 0);     /* the same key again: allowed */
    free(alone);
    free(day2);
    /* a broken phone is remembered too */
    assert(parse_in("pe1/places.txt", "pe1", "format = 2\n[phone hall]\nrooms = 20\nsound = loud\n") > 0);
    assert(s_store.broken_count == 2 && !strcmp(s_store.broken[1].what, "phone hall"));
}

static void test_v2_readme(void) {
    unsigned size = 0, i;
    char *text = pe_phone_readme(&size);
    const PePhoneSettingRow *row;
    assert(text && size == strlen(text));
    for (i = 0; (row = pe_phone_setting_at((int)i)) != NULL; ++i) {
        char probe[40];
        snprintf(probe, sizeof probe, "#   %s ", row->name);
        assert(strstr(text, probe));                     /* every setting is explained */
    }
    assert(strstr(text, "Coming in a later version") && strstr(text, "#   does "));
    free(text);
}

/* Phase 1d: the companion record (pe_phone/kept). */
static void test_v2_kept(void) {
    PePhoneKept k;
    PePhonePoolCount c, back;
    uint32_t keys[PE_KEPT_LOG + 4];
    int i, n;

    memset(&k, 0, sizeof k);
    assert(pe_phone_kept_valid(&k));                                   /* nothing kept yet */
    assert(pe_phone_kept_put(&k, PE_KEPT_FINISHED, 0x1234, 0, 0) == 0 && k.magic[0] == 'P' && k.count == 1);
    assert(pe_phone_kept_find(&k, PE_KEPT_FINISHED, 0x1234) == 0 && pe_phone_kept_find(&k, PE_KEPT_POOL, 0x1234) < 0);
    assert(pe_phone_kept_put(&k, PE_KEPT_FINISHED, 0x1234, 7, 9) == 0 && k.count == 1);   /* the same entry */
    assert(pe_phone_kept_put(&k, 99, 0x55, 1, 2) == 1);                /* a newer build's type: kept as it is */
    k.version = 3;
    assert(pe_phone_kept_valid(&k));                                   /* a newer version still reads */
    k.count = PE_KEPT_ENTRIES + 1;
    assert(!pe_phone_kept_valid(&k));
    k.count = 2;

    /* the log: newest first, at most 16, a call heard again moves to the front */
    for (i = 0; i < 20; ++i) pe_phone_kept_log(&k, (uint32_t)(100 + i));
    n = pe_phone_kept_log_list(&k, keys, (int)(sizeof keys / sizeof keys[0]));
    assert(n == PE_KEPT_LOG && keys[0] == 119 && keys[15] == 104);
    pe_phone_kept_log(&k, 110);
    n = pe_phone_kept_log_list(&k, keys, PE_KEPT_LOG);
    assert(n == PE_KEPT_LOG && keys[0] == 110 && keys[1] == 119);

    /* full: the oldest log goes first, then pool counters; finished calls stay */
    for (i = 0; k.count < PE_KEPT_ENTRIES; ++i) assert(pe_phone_kept_put(&k, PE_KEPT_POOL, (uint32_t)(500 + i), 1, 1) >= 0);
    assert(pe_phone_kept_put(&k, PE_KEPT_FINISHED, 0x9999, 0, 0) >= 0 && k.count == PE_KEPT_ENTRIES);
    n = pe_phone_kept_log_list(&k, keys, PE_KEPT_LOG);
    assert(n == PE_KEPT_LOG - 1 && keys[0] == 110);                    /* 105, the oldest, made room */
    for (i = 0; i < PE_KEPT_ENTRIES; ++i) assert(pe_phone_kept_put(&k, PE_KEPT_FINISHED, (uint32_t)(900 + i), 0, 0) >= 0);
    assert(pe_phone_kept_find(&k, PE_KEPT_FINISHED, 0x9999) < 0 || k.count == PE_KEPT_ENTRIES);
    for (i = 0; i < k.count; ++i) assert(k.entry[i].type == PE_KEPT_FINISHED);   /* the rest gave way */
    assert(pe_phone_kept_put(&k, PE_KEPT_LOG_ENTRY, 1, 0, 0) < 0);   /* a log can't push out a finished call */
    pe_phone_kept_drop_type(&k, PE_KEPT_FINISHED);
    assert(k.count == 0);

    /* Reward/action tombstones must survive every later call, even at capacity. */
    pe_phone_kept_clear(&k);
    for (i = 0; i < PE_KEPT_ENTRIES; ++i)
        assert(pe_phone_kept_put(&k, PE_KEPT_ACTIONS, (uint32_t)(1000 + i), 0, 0) >= 0);
    assert(pe_phone_kept_put(&k, PE_KEPT_FINISHED, 9999, 0, 0) < 0);
    assert(pe_phone_kept_put(&k, PE_KEPT_ACTIONS, 9999, 0, 0) < 0);
    pe_phone_kept_log(&k, 9999);
    for (i = 0; i < PE_KEPT_ENTRIES; ++i)
        assert(pe_phone_kept_find(&k, PE_KEPT_ACTIONS, (uint32_t)(1000 + i)) >= 0);
    pe_phone_kept_clear(&k);

    /* pool counters: day, day count, since and total, capped */
    memset(&c, 0, sizeof c);
    c.day = 3; c.day_count = 2; c.since = 5; c.total = 70; c.ever = 1; c.visit_count = 4; c.room = 75;
    pe_phone_kept_pool_save(&k, 0xABCD, &c);
    memset(&back, 0, sizeof back);
    assert(pe_phone_kept_pool_load(&k, 0xABCD, &back) == 1);
    assert(back.day == 3 && back.day_count == 2 && back.since == 5 && back.total == 63 && back.ever && !back.visit_count);
    assert(pe_phone_kept_pool_load(&k, 0xABCE, &back) == 0);
    memset(&c, 0, sizeof c);
    pe_phone_kept_pool_save(&k, 0xABCD, &c);                           /* never played: nothing kept */
    assert(pe_phone_kept_find(&k, PE_KEPT_POOL, 0xABCD) < 0);
}

/* Phase 1d: calls play only in their own game; other games' rooms by name; finished gameplay calls. */
static void test_v2_games(void) {
    PePhonePickSetup s;
    PePhoneContext x = {75, 0x90, 2, 3};
    PePhoneRecord r;
    PePhoneKept k;
    int n, id, i;
    const char *key;

    pe_phone_store_clear(&s_store);
    assert(parse_in("g/places.txt", "g",
        "format = 2\n[phone rpd]\ngame = re2\nplace = the RPD\nrooms = 1-03 1-04\n[phone park]\nrooms = 75\n") == 0);
    assert(parse_in("g/calls.txt", "g",
        "format = 2\n"
        "[pe_chat]\ncaller = A\nthem: Parasite Eve.\n"
        "[rpd_call]\ncaller = B\nphones = rpd\nthem: Raccoon City.\n"
        "[everywhere]\ncaller = C\ngame = any\nweight = 1\nthem: Anywhere.\n"
        "[wayne]\ncaller = Wayne\nkind = gameplay\nphones = park\nthem: Supplies.\n"
        "[after_wayne]\ncaller = Wayne\nkind = story\npriority = 5\nafter = g/wayne\nphones = park\nthem: Again.\n") == 0);
    assert(pe_phone_store_resolve(&s_store, on_problem, NULL) == 5);
    id = pe_phone_store_room_id(&s_store, "re2", "1-03");
    assert(id >= PE_PHONE_ROOM_NAMED && pe_phone_store_room_id(&s_store, "re2", "1-04") == id + 1);
    assert(pe_phone_store_room_id(&s_store, "re2", "2-01") < 0 && pe_phone_store_room_id(&s_store, "pe1", "75") == 75);
    assert(pe_phone_store_room_id(&s_store, NULL, "1-03") < 0);
    assert(parse_in("g/bad.txt", "g", "format = 2\n[phone bad]\ngame = re2\nrooms = 1;03\n[c]\ncaller = A\nphones = bad\nthem: x.\n") > 0);
    s_problems = 0;
    assert(pe_phone_store_resolve(&s_store, on_problem, NULL) == 0 && s_problems > 0);   /* its call has no phone */

    n = pool_setup(&s);
    memset(&r, 0, sizeof r);
    memset(&k, 0, sizeof k);
    s.kept = &k;
    /* Parasite Eve, at the park: Wayne's gameplay call first */
    assert(!strcmp(pick_key(&s, n, &x, &r, 1), "g/wayne"));
    /* finished (the kept record): it doesn't come back, and calls after it can play */
    assert(pe_phone_kept_put(&k, PE_KEPT_FINISHED, pe_phone_key_hash32("g/wayne"), 0, 0) >= 0);
    assert(!strcmp(pick_key(&s, n, &x, &r, 1), "g/after_wayne"));
    memset(&k, 0, sizeof k);
    /* never another game's call in Parasite Eve; "any" can */
    x.room = 20;
    for (i = 1; i < 60; ++i) {
        key = pick_key(&s, n, &x, &r, (uint32_t)i);
        assert(key && (!strcmp(key, "g/pe_chat") || !strcmp(key, "g/everywhere")));
    }
    /* at the RPD in RE2: its call, or "any"; never Parasite Eve's */
    s.game = "re2";
    x.room = id;
    x.day = 0;
    x.story = 0;
    for (i = 1; i < 60; ++i) {
        key = pick_key(&s, n, &x, &r, (uint32_t)i);
        assert(key && (!strcmp(key, "g/rpd_call") || !strcmp(key, "g/everywhere")));
    }
    x.room = 20;                                                       /* RE2, not at a phone: only "any" */
    assert(!strcmp(pick_key(&s, n, &x, &r, 3), "g/everywhere"));
}

static unsigned s_test_prog = 0;
static int test_prog_read(const char *name, unsigned *val) {
    if (!strcmp(name, "re2.flag")) { *val = s_test_prog; return 1; }
    return 0;
}

static void test_v2_progress_and_mediums(void) {
    static const char src[] =
        "format = 2\n"
        "[point radio_post]\n"
        "rooms = 75\n"
        "accepts = radio call\n"
        "per_save = 2\n"
        "\n"
        "[by_story]\n"
        "caller = Daniel\n"
        "kind = story\n"
        "priority = 10\n"
        "progress = pe1.story 0x80-0x90\n"
        "them: Story range.\n"
        "\n"
        "[by_day]\n"
        "caller = Daniel\n"
        "kind = story\n"
        "priority = 5\n"
        "progress = pe1.day 2-3\n"
        "them: Day range.\n"
        "\n"
        "[by_custom]\n"
        "caller = Leon\n"
        "game = re2\n"
        "kind = story\n"
        "priority = 10\n"
        "progress = re2.flag 3-5\n"
        "them: Custom progress.\n"
        "\n"
        "[radio_msg]\n"
        "caller = Dispatch\n"
        "medium = radio\n"
        "kind = story\n"
        "priority = 1\n"
        "them: Radio chatter.\n"
        "\n"
        "[phone_msg]\n"
        "caller = Daniel\n"
        "kind = story\n"
        "priority = 20\n"
        "them: Phone call.\n";
    PePhonePickSetup s;
    PePhoneContext x = {75, 0x88, 2, (1 << PE_CALL_SERIOUS) | (1 << PE_CALL_FUNNY)};
    PePhoneRecord r;
    PePhoneScript sc;
    const PePhonePoint *pt;
    const PePhoneCall *c;
    int n;

    pe_phone_store_clear(&s_store);
    s_problems = 0;
    assert(parse_in("p/test.txt", "p", src) == 0);
    assert(pe_phone_store_resolve(&s_store, on_problem, NULL) == 5 && s_problems == 0);
    pt = pe_phone_store_point(&s_store, "radio_post");
    assert(pt && pt->per_save == 2 && pt->accepts && !strcmp(pt->accepts, "radio call"));

    n = pool_setup(&s);
    memset(&r, 0, sizeof r);
    /* accepts = "radio call": radio_msg wins before phone_msg even though phone_msg has higher priority */
    s.accepts = pt->accepts;
    assert(!strcmp(pick_key(&s, n, &x, &r, 1), "p/radio_msg"));
    /* radio script uses *static...* / *static* instead of *dial...* / *click* */
    c = pe_phone_store_call(&s_store, 3);
    assert(c && c->medium && !strcmp(c->medium, "radio"));
    pe_phone_script_build(&sc, c, adv);
    assert(sc.count == 3 && sc.click == 2);
    /* default accepts ("call"): phone_msg wins, radio_msg is excluded */
    s.accepts = NULL;
    assert(!strcmp(pick_key(&s, n, &x, &r, 1), "p/phone_msg"));
    pe_phone_record_played(&r, pe_phone_store_call(&s_store, 4));
    /* progress = pe1.story 0x80-0x90 */
    assert(!strcmp(pick_key(&s, n, &x, &r, 1), "p/by_story"));
    x.story = 0x50;
    assert(!strcmp(pick_key(&s, n, &x, &r, 1), "p/by_day"));
    x.day = 5;
    assert(pick_key(&s, n, &x, &r, 1) == NULL);
    /* custom progress = re2.flag 3-5 */
    s.game = "re2";
    s.progress = test_prog_read;
    s_test_prog = 2;
    assert(pick_key(&s, n, &x, &r, 1) == NULL);
    s_test_prog = 4;
    assert(!strcmp(pick_key(&s, n, &x, &r, 1), "p/by_custom"));
}

static int test_action_known(const char *name) {
    return !strcmp(name, "warner.arrive") || !strcmp(name, "bp.grant");
}

static void test_v2_actions_group_ask(void) {
    static const char src[] =
        "format = 2\n"
        "[with_action]\n"
        "caller = Wayne\n"
        "kind = gameplay\n"
        "priority = 20\n"
        "ask = no\n"
        "does = warner.arrive park, bp.grant 50\n"
        "them: Come by the armory.\n"
        "\n"
        "[missing_action]\n"
        "caller = Wayne\n"
        "kind = gameplay\n"
        "priority = 30\n"
        "does = unknown.op 1\n"
        "them: Never plays.\n"
        "\n"
        "[grp_a]\n"
        "caller = Daniel\n"
        "kind = story\n"
        "priority = 10\n"
        "group = park_intro\n"
        "them: First variant.\n"
        "\n"
        "[grp_b]\n"
        "caller = Daniel\n"
        "kind = story\n"
        "priority = 5\n"
        "group = park_intro\n"
        "them: Second variant.\n";
    PePhonePickSetup s;
    PePhoneContext x = {75, 0x90, 2, (1 << PE_CALL_SERIOUS) | (1 << PE_CALL_FUNNY)};
    PePhoneRecord r;
    PePhoneKept k;
    const PePhoneCall *c;
    int n;

    pe_phone_store_clear(&s_store);
    s_problems = 0;
    assert(parse_in("p/p2.txt", "p", src) == 0);
    assert(pe_phone_store_resolve(&s_store, on_problem, NULL) == 4 && s_problems == 0);

    c = find_call("p/with_action");
    assert(c && c->ask_no == 1 && c->does && !strcmp(c->does, "warner.arrive park, bp.grant 50"));
    assert(pe_phone_does_known(c->does, test_action_known) == 1);
    assert(pe_phone_does_known("unknown.op 1", test_action_known) == 0);

    n = pool_setup(&s);
    memset(&r, 0, sizeof r);
    memset(&k, 0, sizeof k);
    pe_phone_kept_clear(&k);
    s.kept = &k;
    s.action_known = test_action_known;

    /* missing_action has higher priority (30) but its action isn't offered -> with_action (20) wins */
    assert(!strcmp(pick_key(&s, n, &x, &r, 1), "p/with_action"));
    assert(pe_phone_kept_put(&k, PE_KEPT_FINISHED, pe_phone_key_hash32("p/with_action"), 0, 0) >= 0);

    /* grp_a plays; recording PE_KEPT_GROUP for "park_intro" blocks grp_b as well */
    assert(!strcmp(pick_key(&s, n, &x, &r, 1), "p/grp_a"));
    assert(pe_phone_kept_put(&k, PE_KEPT_GROUP, pe_phone_key_hash32("park_intro"), 0, 0) >= 0);
    assert(pick_key(&s, n, &x, &r, 1) == NULL);

    /* Phase 2 built-in condition names (including heard.<pack/name> with slash) parse cleanly */
    assert(pe_phone_condition_name_ok("heard.pe1/park_wayne"));
    assert(pe_phone_condition_name_ok("aya.hp.low"));
    assert(pe_phone_condition_name_ok("aya.ammo.low"));
    assert(pe_phone_condition_name_ok("aya.has.medicine_1"));
    assert(pe_phone_condition_name_ok("bp.over.500"));
    assert(pe_phone_condition_name_ok("playthrough.first"));
    assert(pe_phone_condition_name_ok("playthrough.ex"));
}

static void test_v2_report_and_checks(void) {
    static const char bad_src[] =
        "format = 2\n"
        "[loop_a]\n"
        "caller = A\n"
        "after = p/loop_b\n"
        "them: A.\n"
        "\n"
        "[loop_b]\n"
        "caller = B\n"
        "after = p/loop_a\n"
        "them: B.\n"
        "\n"
        "[missing_after]\n"
        "caller = C\n"
        "after = p/nope\n"
        "them: C.\n"
        "\n"
        "[non_phone]\n"
        "caller = D\n"
        "rooms = 351\n"
        "them: D.\n"
        "\n"
        "[bad_ops]\n"
        "caller = E\n"
        "needs = no.such.cond\n"
        "does = no.such.act 1\n"
        "them: E.\n";
    char *rep;
    unsigned sz = 0;
    int bad;

    /* Real pe1 pack report: builds cleanly and includes Day 2 Central Park + percentages */
    load_pack_into(&s_store);
    rep = pe_phone_report_build(&s_store, &sz);
    assert(rep && sz > 200);
    assert(strstr(rep, "Day 2") != NULL);
    assert(strstr(rep, "pe1/park_wayne") != NULL);
    assert(strstr(rep, "%") != NULL);
    free(rep);

    /* Extended checks catch after cycles, missing after, non-phone room 351, unknown cond & action */
    pe_phone_store_clear(&s_store);
    s_problems = 0;
    assert(parse_in("p/chk.txt", "p", bad_src) == 0);
    assert(pe_phone_store_resolve(&s_store, on_problem, NULL) == 5 && s_problems == 0);
    s_problems = 0;
    bad = pe_phone_check_store(&s_store, pe_holds, test_action_known, on_problem, NULL);
    assert(bad == 6 && s_problems == 6);
}

static void test_v2_languages(void) {
    static const char en_src[] =
        "format = 2\n"
        "[caller cathy]\n"
        "name = Cathy\n"
        "[phone park]\n"
        "place = Central Park\n"
        "rooms = 75\n"
        "[pool fun]\n"
        "switch = Funny calls\n"
        "switch_help = Silly lines\n"
        "\n"
        "[joke]\n"
        "caller = cathy\n"
        "phones = park\n"
        "them: English pun line one.\n"
        "aya: English punchline two.\n"
        "\n"
        "[short_adapt]\n"
        "caller = Daniel\n"
        "them: Line one.\n"
        "aya: Line two.\n"
        "them: Line three.\n"
        "\n"
        "[untouched]\n"
        "caller = cathy\n"
        "them: Stays English.\n"
        "\n"
        "[broken_tr]\n"
        "caller = Daniel\n"
        "them: Fallback to English.\n";
    static PePhoneLangOverlay ov;
    char tr_src[2048];
    const PePhoneCall *c_joke, *c_short, *c_untouched, *c_broken;
    const PePhonePoint *pt;
    const PePhonePool *pl;
    uint32_t fp_joke;
    int applied, bad;

    pe_phone_store_clear(&s_store);
    s_problems = 0;
    assert(parse_in("p/en.txt", "p", en_src) == 0);
    assert(pe_phone_store_resolve(&s_store, on_problem, NULL) == 4 && s_problems == 0);

    c_joke = find_call("p/joke");
    assert(c_joke && c_joke->line_count == 2);
    fp_joke = pe_phone_fingerprint(c_joke);

    /* French/adapted overlay:
     * - [joke] adapts 2 English lines into 3 localized UTF-8 lines with different speaker order (matching fp)
     * - [short_adapt] adapts 3 English lines into 1 localized line with stale fp (still plays!)
     * - [broken_tr] has 0 lines -> rejected, English stays intact
     * - [untouched] is not translated -> stays English (caller name still updates via [caller cathy]!) */
    snprintf(tr_src, sizeof tr_src,
             "[caller cathy]\n"
             "name = Catherine\n"
             "[phone park]\n"
             "place = Parc Central\n"
             "[pool fun]\n"
             "switch = Appels dr\xC3\xB4les\n"
             "switch_help = Lignes amusantes\n"
             "\n"
             "[joke]\n"
             "english = %08x\n"
             "them: Blague adapt\xC3\xA9""e, premi\xC3\xA8re partie.\n"
             "them: Deuxi\xC3\xA8me partie sans \xC3\xA9quivalent litt\xC3\xA9ral.\n"
             "aya: {name} comprend tr\xC3\xA8s bien !\n"
             "\n"
             "[short_adapt]\n"
             "english = deadbeef\n"
             "caller = Daniel (FR)\n"
             "them: Une seule ligne adapt\xC3\xA9""e.\n"
             "\n"
             "[broken_tr]\n"
             "caller = Nobody\n",
             fp_joke);

    pe_phone_lang_clear(&ov);
    s_problems = 0;
    assert(pe_phone_lang_parse(&ov, "fr/p/en.txt", "p", tr_src, (unsigned)strlen(tr_src), on_problem, NULL) == 2);
    assert(s_problems == 1); /* broken_tr had no lines */

    s_problems = 0;
    applied = pe_phone_lang_apply(&s_store, &ov, on_problem, NULL);
    assert(applied == 2 && s_problems == 1); /* short_adapt stale warning */

    c_joke = find_call("p/joke");
    assert(c_joke && c_joke->line_count == 3);
    assert(c_joke->lines[0].speaker == PE_CALL_CALLER && c_joke->lines[1].speaker == PE_CALL_CALLER && c_joke->lines[2].speaker == PE_CALL_AYA);
    assert(!strcmp(c_joke->caller, "Catherine"));

    c_short = find_call("p/short_adapt");
    assert(c_short && c_short->line_count == 1 && !strcmp(c_short->caller, "Daniel (FR)"));

    c_untouched = find_call("p/untouched");
    assert(c_untouched && c_untouched->line_count == 1 && !strcmp(c_untouched->lines[0].text, "Stays English."));
    assert(!strcmp(c_untouched->caller, "Catherine")); /* [caller cathy] translated */

    c_broken = find_call("p/broken_tr");
    assert(c_broken && c_broken->line_count == 1 && !strcmp(c_broken->lines[0].text, "Fallback to English."));

    pt = pe_phone_store_point(&s_store, "park");
    assert(pt && pt->place && !strcmp(pt->place, "Parc Central"));
    pl = pe_phone_store_pool(&s_store, "fun");
    assert(pl && pl->switch_label && !strcmp(pl->switch_label, "Appels dr\xC3\xB4les"));

    /* Extended Check calls flags the 1 stale translation (short_adapt) */
    s_problems = 0;
    bad = pe_phone_check_store(&s_store, NULL, NULL, on_problem, NULL);
    assert(bad == 1 && s_problems == 1);
}

static void test_v2_disc(void) {
    static const char src[] =
        "format = 2\n"
        "[d1_call]\n"
        "caller = Daniel\n"
        "kind = story\n"
        "disc = 1\n"
        "priority = 10\n"
        "them: Disc one line.\n"
        "\n"
        "[d2_reward]\n"
        "caller = Wayne\n"
        "kind = gameplay\n"
        "disc = 2\n"
        "ask = no\n"
        "priority = 16\n"
        "them: Disc two reward.\n";
    PePhonePickSetup s;
    PePhoneContext x = {75, 0x90, 2, (1 << PE_CALL_SERIOUS) | (1 << PE_CALL_FUNNY)};
    PePhoneRecord r;
    const PePhoneCall *c;
    int n;

    pe_phone_store_clear(&s_store);
    s_problems = 0;
    assert(parse_in("p/disc.txt", "p", src) == 0);
    assert(pe_phone_store_resolve(&s_store, on_problem, NULL) == 2 && s_problems == 0);

    c = find_call("p/d2_reward");
    assert(c && c->disc == 2 && c->ask_no == 1 && pe_phone_call_level(c) == PE_LEVEL_DISC);

    n = pool_setup(&s);
    memset(&r, 0, sizeof r);
    /* Day 2 -> Disc 1 derived automatically */
    assert(!strcmp(pick_key(&s, n, &x, &r, 1), "p/d1_call"));
    /* Day 4 -> Disc 2 derived automatically */
    x.day = 4;
    assert(!strcmp(pick_key(&s, n, &x, &r, 1), "p/d2_reward"));
    /* Explicit s.disc override */
    s.disc = 1;
    assert(!strcmp(pick_key(&s, n, &x, &r, 1), "p/d1_call"));
}

extern void pe1_text_register(void);

static void test_pe2_port_ready(void) {
    static const char src[] =
        "format = 2\n"
        "[pack pe2]\n"
        "\n"
        "[phone dryfield_motel]\n"
        "rooms = dryfield_motel\n"
        "place = Dryfield Motel\n"
        "\n"
        "[pierce_checkin]\n"
        "caller = Pierce\n"
        "phones = dryfield_motel\n"
        "progress = pe2.chapter 1-3\n"
        "them: Aya, you made it to Dryfield.\n"
        "aya: Barely. The place is crawling with ANMCs.\n"
        "\n"
        "[bad_chapter]\n"
        "caller = Pierce\n"
        "phones = dryfield_motel\n"
        "progress = pe2.chapter 1-9\n"
        "them: Out of range.\n";
    PePhonePickSetup s;
    PePhoneContext x = {0, 0, 2, (1 << PE_CALL_SERIOUS) | (1 << PE_CALL_FUNNY)};
    PePhoneRecord r;
    PePhoneScript script;
    const PePhoneCall *c;
    int n, room_id;

    /* Switch core to PE2 mode: portable ASCII codec, pe2 default game, pe2.chapter 1..5 */
    pe_phone_text_set_codec(NULL);
    pe_phone_set_default_game("pe2");
    pe_phone_progress_clear();
    pe_phone_progress_register("pe2.chapter", 1, 5, PE_PROGRESS_DAY);

    pe_phone_store_clear(&s_store);
    s_problems = 0;
    assert(parse_in("pe2/dryfield.txt", "pe2", src) == 0);
    /* pierce_checkin resolves cleanly; bad_chapter rejected for exceeding pe2.chapter max 5 */
    assert(pe_phone_store_resolve(&s_store, on_problem, NULL) == 1 && s_problems == 2);

    room_id = pe_phone_store_room_id(&s_store, "pe2", "dryfield_motel");
    assert(room_id >= PE_PHONE_ROOM_NAMED);
    x.room = room_id;

    n = pool_setup(&s);
    memset(&r, 0, sizeof r);
    /* Day/chapter 2 fits 1-3; chapter 4 does not */
    assert(!strcmp(pick_key(&s, n, &x, &r, 1), "pe2/pierce_checkin"));
    x.day = 4;
    assert(pick_key(&s, n, &x, &r, 1) == NULL);

    /* Portable ASCII codec lays out pages without PE1's charset */
    c = find_call("pe2/pierce_checkin");
    assert(c != NULL);
    pe_phone_script_build(&script, c, adv);
    assert(script.count == 4);
    assert(strstr((const char *)script.pages[1].text, "Pierce:") != NULL);

    /* Restore PE1 defaults */
    pe_phone_progress_clear();
    pe_phone_set_default_game("pe1");
    pe1_text_register();
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pe1_text_register();
    test_text_ok();
    test_script();
    test_save_question();
    test_record();
    test_needs();
    test_copy();
    test_pick();
    test_call_file();
    test_pe1_pack();
    test_set_calls();
    test_crossovers();
    test_cruiser_serious();
    test_v2_files();
    test_v2_mistakes();
    test_v2_hashes();
    test_v2_pools();
    test_v2_pack_same();
    test_v2_update();
    test_v2_upgrade();
    test_v2_fallback();
    test_v2_readme();
    test_v2_kept();
    test_v2_games();
    test_v2_progress_and_mediums();
    test_v2_actions_group_ask();
    test_v2_report_and_checks();
    test_v2_languages();
    test_v2_disc();
    test_pe2_port_ready();
    puts("pe_phone: all checks passed");
    return 0;
}
