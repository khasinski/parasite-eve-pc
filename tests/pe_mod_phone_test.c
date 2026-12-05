/* Phone Calls' pure core (mods/pe_phone/pe_phone_core.h) and the game's own call pack, without the
 * game: laying calls out as pages, spotting the save question, the heard record, picking. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "pe_phone.h"

#ifndef PE_PHONE_CALLS_FILE   /* CMake passes the absolute path; by hand, run from the checkout */
#define PE_PHONE_CALLS_FILE "mods/pe_phone/calls/pe1.txt"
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
    assert(!pe_phone_condition_name_ok("abcdefghijklmnopqrstuvwxyz0123456"));   /* 33: too long */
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
    assert(parse_in("b.txt", NULL, "format = 2\n[m/b]\ncaller = X\ndoes = warner.arrive\nthem: Hi.\n") > 0 && strstr(s_problem, "newer version"));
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

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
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
    puts("pe_phone: all checks passed");
    return 0;
}
