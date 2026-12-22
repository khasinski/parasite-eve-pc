/* Story packs (pe_re_story.h): what a pack file may say, what it is told when it is wrong, two packs
 * changing one thing, finding people in an import, and the session telling a message in a pack's words.  */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>

#include "pe_imp_logic.h"
#include "pe_re_game_pack.h"
#include "pe_re_rules.h"
#include "pe_re_story.h"

const void *re_host(void) { return NULL; }

static int s_failed;
#define CHECK(x) ((x) ? (void)0 : (void)(s_failed++, printf("%s:%d: %s\n", __FILE__, __LINE__, #x)))

static char s_said[4096];
static int s_problems, s_line;
static void say(void *user, const char *file, int line, const char *what) {
    (void)user;
    s_problems++, s_line = line;
    const size_t at = strlen(s_said);
    snprintf(s_said + at, sizeof s_said - at, "%s:%d %s\n", file, line, what);
}
static int add(const char *pack, const char *text) { return pe_re_story_add(pack, pack, text, strlen(text), say, NULL); }
static void fresh(void) { pe_re_story_begin(), s_problems = s_line = 0, s_said[0] = 0; }

#define STORE "pe-re-story-test"
static const char *made_up_store(void) {
    static const struct { const char *game, *json; } k[] = {
        {"re2", "{\"re2:enemy/em48\": {\"name\": \"Kendo\", \"type\": \"Model\", \"tags\": \"\", \"sources\": []},"
                "\"re2:enemy/em48/moves\": {\"name\": \"Kendo\", \"type\": \"Animation\", \"tags\": \"\", \"sources\": []},"
                "\"re2:enemy/em41\": {\"name\": \"Ada (NPC)\", \"type\": \"Model\", \"tags\": \"\", \"sources\": []},"
                "\"re2:player/ada\": {\"name\": \"Ada\", \"type\": \"Model\", \"tags\": \"\", \"sources\": []}}"},
        {"re1", "{\"re1:player/barry\": {\"name\": \"Barry\", \"type\": \"Model\", \"tags\": \"\", \"sources\": []}}"}};
    for (size_t i = 0; i < 2; i++) {
        char path[128];
        snprintf(path, sizeof path, STORE "/%s", k[i].game);
        SDL_CreateDirectory(path);
        snprintf(path, sizeof path, STORE "/%s/catalog.json", k[i].game);
        if (!SDL_SaveFile(path, k[i].json, strlen(k[i].json))) return NULL;
    }
    return STORE;
}

#define TOP "format = 1\ngame = re2\n"

static void test_reading(const char *store) {
    PeReStoryVoice v;
    PeReSession s = {.game = pe_re_game_named("re2"), .stage = 0, .room = 1};
    char out[200];
    fresh();
    CHECK(add("a", "\xEF\xBB\xBF; a comment\r\nformat = 1\r\ngame = re2\r\nname = Barry's shop\r\n\r\n"
                   "[person Kendo]  ; the shop's owner\r\nlook = re1:barry\r\n"
                   "[text 1-01/13]\r\nsay = It's = Barry's; really.\r\n"
                   "[voice both/1/3]\r\nplay = off\r\nsubtitle = Barry: Stay back!\r\n"
                   "[voice claire/1/3]\r\nsubtitle = Only hers") == 4);
    pe_re_story_end(store, say, NULL);
    CHECK(!s_problems && pe_re_story_rules() == 4);
    CHECK(pe_re_story_look("re2:enemy/em48") && !strcmp(pe_re_story_look("re2:enemy/em48"), "re1:player/barry"));
    CHECK(!pe_re_story_look("re2:enemy/em41"));
    CHECK(!pe_re_story_text(&s, 13, out, sizeof out) && !strcmp(out, "It's = Barry's; really."));
    CHECK(pe_re_story_text(&s, 12, out, sizeof out));
    CHECK(!pe_re_story_voice("re2:voice/0/1/3", &v) && v.mute && !strcmp(v.subtitle, "Barry: Stay back!"));
    CHECK(!pe_re_story_voice("re2:voice/1/1/3", &v) && !v.mute && !strcmp(v.subtitle, "Only hers"));   /* the closer one */
    CHECK(pe_re_story_voice("re2:voice/0/1/4", &v) && pe_re_story_voice("re1:voice/0/1/3", &v) && pe_re_story_voice("", &v));
    s.room = 2;
    CHECK(pe_re_story_text(&s, 13, out, sizeof out));
    s.room = 1;

    /* off: the game as it was, and a new version either way */
    const unsigned on = pe_re_story_version();
    *pe_re_story_switch() = 0;
    CHECK(pe_re_story_version() != on && !pe_re_story_look("re2:enemy/em48"));
    CHECK(pe_re_story_text(&s, 13, out, sizeof out) && pe_re_story_voice("re2:voice/0/1/3", &v));
    *pe_re_story_switch() = 1;
    CHECK(pe_re_story_version() == on);
    if (s_problems) printf("%s", s_said);
}

static void wrong(const char *text, int rules, int problems, int line, const char *about, const char *store) {
    fresh();
    add("bad", text);
    pe_re_story_end(store, say, NULL);
    if (pe_re_story_rules() != rules || s_problems != problems || (line && s_line != line) || !strstr(s_said, about)) {
        printf("for:\n%s\n%d rules, problems:\n%s\n", text, pe_re_story_rules(), s_said);
        CHECK(!"the mistake is told as expected");
    }
}

static void test_mistakes(const char *store) {
    char big[400];
    wrong("[text 1-01/1]\nsay = x\n", 0, 1, 1, "starts with", store);
    wrong("format = 2\ngame = re2\n[text 1-01/1]\nsay = x\n", 0, 2, 3, "format = 2", store);
    wrong("format = 1\ngame = re9\n[text 1-01/1]\nsay = x\n", 0, 2, 3, "re9", store);
    wrong(TOP "[text one]\nsay = x\n[text 1-01/2]\nsay = y\n", 1, 1, 3, "[text one]", store);   /* the next is still read */
    wrong(TOP "[text 0-01/2]\nsay = y\n", 0, 1, 3, "named like", store);
    wrong(TOP "[voice barry/1/2]\nplay = off\n", 0, 1, 3, "barry doesn't play", store);
    wrong(TOP "[voice leon/1/2]\nplay = song.wav\n", 0, 2, 3, "no such file", store);
    wrong(TOP "[text 1-01/2]\n", 0, 1, 3, "changes nothing", store);
    wrong(TOP "[text 1-01/2]\nsaid = y\n[text 1-01/3]\nsay = z", 1, 2, 3, "said isn't a setting", store);
    wrong(TOP "[ghost x]\nsay = y\n", 0, 1, 3, "can change yet", store);
    wrong(TOP "[text 1-01/2\nsay = y\n", 0, 1, 3, "no ]", store);
    wrong(TOP "[text 1-01/2]\nsay\n", 0, 2, 3, "name = value", store);
    wrong(TOP "[person kendo]\nlook = barry\n", 0, 2, 3, "named like re1:barry", store);
    wrong(TOP "[person nobody]\nlook = re1:barry\n", 0, 1, 3, "no person called nobody", store);
    wrong(TOP "[person kendo]\nlook = re1:jill\n", 0, 1, 3, "no person called jill", store);
    wrong(TOP "[person kendo]\nlook = re3:nemesis\n", 0, 1, 3, "re3 isn't imported", store);
    wrong(TOP "[person kendo]\nlook = re1:barry\n", 0, 1, 3, "isn't imported", NULL);
    memset(big, 'x', sizeof big);
    snprintf(big, sizeof big, TOP "[text 1-01/2]\nsay = %.250s", "");
    memset(big + strlen(big), 'x', 230);
    big[strlen(TOP "[text 1-01/2]\nsay = ") + 230] = 0;
    wrong(big, 0, 2, 3, "the most is 199", store);
    wrong("", 0, 0, 0, "", store);
    /* notes: read, then refused as this import has none (that problem is the last) */
    wrong(TOP "[note chris_diary]\ntitle = A\npage = b\nline =\nline = c\n", 0, 1, 3, "notes aren't imported", store);
    wrong(TOP "[note]\npage = b\n", 0, 1, 3, "[note] needs a name", store);
    wrong(TOP "[note a]\nline = b\n", 0, 2, 3, "comes first", store);
    wrong(TOP "[note a]\ntitle = 123456789012345678901234567890123456789012345678\n", 0, 2, 3, "the most is 47", store);
    wrong(TOP "[note a]\npage = 1\nline = 2\nline = 3\nline = 4\nline = 5\nline = 6\nline = 7\nline = 8\nline = 9\nline = 10\n"
          "line = 11\nline = 12\nline = 13\n", 0, 2, 3, "more than 12 lines", store);
    static char pages[4000];
    snprintf(pages, sizeof pages, TOP "[note a]\npage = %0601d\nline = lost with it\npage = %0600d\n", 1, 1);
    wrong(pages, 0, 2, 3, "page 1 is 601 bytes long; the most is 600", store);
    snprintf(pages, sizeof pages, TOP "[note a]\n");
    for (int i = 0; i < 65; i++) strcat(pages, "page =\n");
    wrong(pages, 0, 2, 3, "at most 64 pages", store);
}

/* Recordings: only a WAV file in the pack's own folder, and "off" and a file each undo the other. */
static void test_recordings(const char *store) {
    static const char wav[] = "RIFF\0\0\0\0WAVEfmt ";
    PeReStoryVoice v;
    SDL_CreateDirectory(STORE "/packs/bad");
    CHECK(SDL_SaveFile(STORE "/packs/bad/line.WAV", wav, sizeof wav) && SDL_SaveFile(STORE "/packs/bad/fake.wav", "OggS", 4));
    CHECK(SDL_SaveFile(STORE "/packs/beside.wav", wav, sizeof wav));
    wrong(TOP "[voice leon/1/2]\nplay = line.WAV\n", 0, 2, 3, "no such file", store);     /* no folder told yet */
    pe_re_story_folder(STORE "/packs");
    wrong(TOP "[voice leon/1/2]\nplay = line.WAV\n", 1, 0, 0, "", store);
    CHECK(!pe_re_story_voice("re2:voice/0/1/2", &v) && !v.mute && v.recording && !strcmp(v.recording, STORE "/packs/bad/line.WAV"));
    wrong(TOP "[voice leon/1/2]\nplay = line.WAV\nplay = off\n", 1, 0, 0, "", store);
    CHECK(!pe_re_story_voice("re2:voice/0/1/2", &v) && v.mute && !v.recording);
    wrong(TOP "[voice leon/1/2]\nplay = off\nplay = line.WAV\n", 1, 0, 0, "", store);
    CHECK(!pe_re_story_voice("re2:voice/0/1/2", &v) && !v.mute && v.recording);
    wrong(TOP "[voice leon/1/2]\nplay = fake.wav\nsubtitle = Kept\n", 1, 1, 4, "isn't a WAV file inside", store);
    CHECK(!pe_re_story_voice("re2:voice/0/1/2", &v) && !v.mute && !v.recording && !strcmp(v.subtitle, "Kept"));
    wrong(TOP "[voice leon/1/2]\nplay = ../beside.wav\n", 0, 2, 3, "own folder", store);
    wrong(TOP "[voice leon/1/2]\nplay = ..\\beside.wav\n", 0, 2, 3, "own folder", store);
    wrong(TOP "[voice leon/1/2]\nplay = line.mp3\n", 0, 2, 3, "a .wav file", store);
    wrong(TOP "[voice leon/1/2]\nplay = .wav\n", 0, 2, 3, "a .wav file", store);
    pe_re_story_folder(NULL);
}

static void test_two_packs(const char *store) {
    PeReSession s = {.game = pe_re_game_named("re2"), .stage = 0, .room = 1};
    char out[200];
    fresh();
    add("first", TOP "[text 1-01/1]\nsay = first\n[text 1-01/2]\nsay = kept\n[person kendo]\nlook = re1:barry\n");
    add("second", TOP "[text 1-01/1]\nsay = second\n[person em48]\nlook = re2:ada_npc\n");
    pe_re_story_end(store, say, NULL);
    CHECK(s_problems == 2 && strstr(s_said, "first:3 pack second changes this too, at second line 3"));
    CHECK(!pe_re_story_text(&s, 1, out, sizeof out) && !strcmp(out, "second"));
    CHECK(!pe_re_story_text(&s, 2, out, sizeof out) && !strcmp(out, "kept"));
    CHECK(!strcmp(pe_re_story_look("re2:enemy/em48"), "re2:enemy/em41"));
    CHECK(pe_re_story_rules() == 3);
}

/* Damaged files: whatever is in one, reading ends and stays inside it (run with the sanitizers in CI). */
static void test_damaged(const char *store) {
    static const char good[] = TOP "[person kendo]\nlook = re1:barry\n[text 1-01/1]\nsay = x\n[voice both/1/3]\nplay = off\n"
                               "[note a]\ntitle = t\npage = p\nline = l\npage = q\n";
    unsigned seed = 7;
    for (int round = 0; round < 3000; round++) {
        char *text = malloc(sizeof good);          /* no NUL after it: it is given by its size */
        const size_t n = (seed = seed * 1103515245u + 12345u) % sizeof good;
        if (!text) return;
        memcpy(text, good, sizeof good);
        for (int k = 0; k < 6 && n; k++) {
            seed = seed * 1103515245u + 12345u;
            text[(seed >> 8) % n] = "[]=/:;\n\0-9\xff "[(seed >> 3) % 12];
        }
        char *exact = malloc(n ? n : 1);
        if (exact) memcpy(exact, text, n), pe_re_story_begin(), pe_re_story_add("d", "d", exact, n, NULL, NULL);
        pe_re_story_end(store, NULL, NULL);
        free(exact), free(text);
    }
}

/* The example in the docs reads without a word of complaint. */
static void test_example(const char *store) {
    size_t size = 0;
    char *text = SDL_LoadFile(PE_RE_STORY_EXAMPLE, &size);
    PeReStoryVoice v;
    CHECK(text);
    if (!text) return;
    fresh();
    CHECK(pe_re_story_add("barry", "pack.txt", text, size, say, NULL) == 10 && !s_problems);
    pe_re_story_end(store, say, NULL);             /* the made-up import has no notes; mod-re-ui-draw tries it on a disc's */
    CHECK(s_problems == 1 && strstr(s_said, "notes aren't imported") && pe_re_story_rules() == 9 && pe_re_story_look("re2:enemy/em48"));
    CHECK(!pe_re_story_voice("re2:voice/1/1/6", &v) && v.mute && v.subtitle[0] && pe_re_story_voice("re2:voice/1/1/2", &v));
    if (s_problems != 1) printf("%s", s_said);
    SDL_free(text);
}

static int put(PeReSession *s, int message) {
    s->run.message = message;
    s->said[0] = 0;
    return pe_re_session_tick(s) == PE_RE_SAID;
}

static void test_session(const char *store) {
    static PeReSession s;
    static const char text[] = "The case is broken.\0\0Take it?@01";
    PeImpLogicBuilder *b = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 1);
    pe_imp_logic_add(b, PE_IMP_LOGIC_TEXT, 3, text, sizeof text);
    s.game = pe_re_game_named("re2"), s.room = 1;
    s.logic = pe_imp_logic_finish(b);
    fresh();
    add("a", TOP "[text 1-01/0]\nsay = It is fine.\n[text 1-01/1]\nsay = Not shown\n[text 1-01/2]\nsay = Do you want it?\n");
    pe_re_story_end(store, say, NULL);
    CHECK(put(&s, 0) && !strcmp(s.said, "The case is broken."));      /* nobody asked: the game's own */
    s.retell = pe_re_story_text;
    CHECK(put(&s, 0) && !strcmp(s.said, "It is fine."));
    CHECK(!put(&s, 1) && !s.said[0]);                                  /* blank on the disc: no box to hold up a scene */
    CHECK(put(&s, 2) && !strcmp(s.said, "Do you want it?") && s.question.asks);   /* its answers stay */
    free(s.logic);
}

static void test_caption(void) {
    PeReCaption c = {0};
    pe_re_caption_start(&c, "Wait!");
    for (int i = 0; i < 300; i++) pe_re_caption_tick(&c, 1);
    CHECK(!strcmp(c.text, "Wait!"));                                   /* as long as the voice */
    pe_re_caption_tick(&c, 0);
    CHECK(!c.text[0]);
    pe_re_caption_start(&c, "Wait!");
    for (int i = 0; i < 20; i++) pe_re_caption_tick(&c, 0);
    CHECK(c.text[0]);                                                  /* a short voice: time to read */
    pe_re_caption_start(&c, "");
    CHECK(!c.text[0] && !c.left);                                      /* the next line has none */
}

static void test_fit(void) {
    int16_t parent[3] = {-1, 0, 1}, other_parent[3] = {-1, 0, 0};
    int32_t pos[3][3] = {{0, -1910, 0}, {0, -1100, 0}, {0, -100, 0}}, lying[3][3] = {{0, -90, 0}, {600, -90, 0}, {900, -90, 0}};
    int32_t rel[3][3] = {{0, -1910, 0}, {0, 810, 0}, {0, 1000, 0}}, short_rel[3][3] = {{0, -90, 0}, {50, 405, 0}, {0, 400, 60}};
    PeImpFace sole = {.v = {{0, 90, 0}}}, small_sole = {.v = {{0, 45, 0}}};
    PeImpPart feet[3] = {[2] = {.tri = &sole, .tris = 1}}, small_feet[3] = {[2] = {.tri = &small_sole, .tris = 1}};
    PeImpModel person = {.bones = 3, .parent = parent, .pos = pos, .rel = rel, .parts = 3, .part = feet};
    PeImpModel look = {.bones = 3, .parent = parent, .pos = lying, .rel = short_rel, .parts = 3, .part = small_feet};
    char why[100];
    int32_t own = 0, worn = 0;
    pe_re_story_legs(&person, &look, &own, &worn);                     /* kept lying down: still half as long */
    CHECK(own == 1900 && worn == 850);
    CHECK(!pe_re_story_fits(&person, &look, why, sizeof why));
    look.parent = other_parent;
    CHECK(pe_re_story_fits(&person, &look, why, sizeof why) && strstr(why, "joined"));
    look.parent = parent, look.bones = 2;
    CHECK(pe_re_story_fits(&person, &look, why, sizeof why) && strstr(why, "2 bones"));
    int16_t data[2 * 12] = {5, -1800, 7, 100}, *second = data + 12;
    second[1] = -200, second[4] = 33;
    PeImpMove move = {.frames = 2, .data = data};
    PeImpAnimation moves = {.bones = 3, .moves = 1, .move = &move};
    pe_re_story_fit_moves(&moves, own, worn);
    CHECK(data[0] == 5 && data[1] == -805 && data[2] == 7 && data[3] == 100 && second[1] == -89 && second[4] == 33);
    pe_re_story_fit_moves(&moves, 0, 0);
    CHECK(data[1] == -805);
}

int main(void) {
    const char *store = made_up_store();
    if (!store) return printf("can't write the made-up import\n"), 1;
    test_reading(store);
    test_mistakes(store);
    test_recordings(store);
    test_two_packs(store);
    test_damaged(store);
    test_example(store);
    test_session(store);
    test_caption();
    test_fit();
    pe_re_story_begin();
    printf("%s\n", s_failed ? "FAILED" : "story packs: passed");
    return s_failed != 0;
}
