/* The add-on loader (mods/import/addon) on a made-up add-on, tests/addon/small.pemod (source beside it).
 *   refused      not an add-on; one that asks for a function the game doesn't offer; the same game twice
 *   registered   game, readers, names, weapons and an enemy's tables reach the importer
 *   reading      a model arrives whole; sizes that lie, a bad id and an unknown type are refused
 *   records      a Record arrives as sent; a bad schema, one sent by emit and one from a model reader are refused
 *   broken off   an endless loop and a wild pointer end that read only: the next one works
 *   bad moves    an enemy's clip names, bank and hit windows that aren't allowed are refused
 *   real         with PE_TEST_ADDON=<file.pemod>, that one loads too and its readers refuse rubbish;
 *                PE_TEST_ADDON_DISC, _STORE (an empty folder) and _ASSET ("re2:enemy/em10") import that disc */
#include "../mods/import/core/pe_imp_store.c"

#include <assert.h>
#include <SDL3/SDL.h>

#include "pe_imp_addon.h"
#include "pe_imp_enemy.h"
#include "pe_imp_weapon.h"

static PeImpSink *s_sink;
static char s_why[256];

static void fresh(void) {
    if (s_sink) sink_free(s_sink), free(s_sink);
    s_sink = calloc(1, sizeof *s_sink);
    assert(s_sink);
    s_why[0] = 0;
}
static const PeImpReader *reader(const char *format) {
    for (int i = 0; i < pe_imp_readers(); i++) if (!strcmp(pe_imp_reader(i)->format, format)) return pe_imp_reader(i);
    return NULL;
}
static int feed(const PeImpReader *r, int what) {
    const uint8_t d[2] = {(uint8_t)what, (uint8_t)sizeof *((PeImpPart *)0)->tri};
    fresh();
    return r->read ? r->read(d, 2, "GOOD/A.BIN", s_sink, s_why, sizeof s_why) : r->read_pair(d, 2, NULL, 0, "ODD/A.BIN", s_sink, s_why, sizeof s_why);
}
static const char *file(const char *name) {
    static char path[1024];
    const char *dir = getenv("PE_TEST_ADDON_DIR");
    snprintf(path, sizeof path, "%s/%s", dir ? dir : "tests/addon", name);
    return path;
}

#if PE_IMPORT_WORLD
enum { READERS = 6 };
#else
enum { READERS = 5 };                 /* sounds need the world layer */
#endif

/* small.pemod as another game, with one text in its manifest changed for another as long; its load's result */
static int load_changed(const char *game, const char *from, const char *to) {
    size_t size = 0;
    char *d = SDL_LoadFile(file("small.pemod"), &size), quoted[16];
    const char *out = "pe_mod_addon_changed.pemod";
    int changed = 0;
    snprintf(quoted, sizeof quoted, "\"%s\"", game);
    assert(d && strlen(quoted) == 6 && strlen(from) == strlen(to));
    for (size_t i = 0; i < size; i++) {
        if (i + 6 <= size && !memcmp(d + i, "\"mock\"", 6)) memcpy(d + i, quoted, 6);
        if (i + strlen(from) <= size && !memcmp(d + i, from, strlen(from))) memcpy(d + i, to, strlen(to)), changed++;
    }
    assert(changed == 1 && SDL_SaveFile(out, d, size));
    SDL_free(d);
    PeImpAddonInfo info;
    const int rc = pe_imp_addon_load(out, &info, s_why, sizeof s_why);
    SDL_RemovePath(out);
    return rc;
}
static void bad_moves(void) {
    static const char *const bad[][2] = {
        {"\"name\":\"leap\"", "\"name\":\"../a\""},          /* it names a file */
        {"[11,2,3,5]", "[11,9,3,5]"},                        /* no such use */
        {"\"bank\":\"sub0\"", "\"bank\":\"../b\""},          /* it is part of an ID */
        {"[1,4,6,0,", "[1,6,4,0,"},                          /* a window that ends before it starts */
        {"[7,0,0,9,8,2]", "[999,0,0,9,8]"},                    /* five numbers, not six */
    };
    assert(!load_changed("mo00", "\"name\":\"leap\"", "\"name\":\"jump\"") && !strcmp(pe_imp_enemy_move_hints("mo00:enemy/e6").named[0].name, "jump"));
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        char game[8];
        snprintf(game, sizeof game, "mo%02d", (int)i + 1);
        assert(load_changed(game, bad[i][0], bad[i][1]) && strstr(s_why, "enemy_moves"));
    }
}

int main(void) {
    PeImpAddonInfo info;
    assert(pe_imp_addon_load(file("nothing.pemod"), &info, s_why, sizeof s_why) && *s_why);
    assert(pe_imp_addon_load(file("small.c"), &info, s_why, sizeof s_why) && strstr(s_why, "not an add-on"));
    assert(pe_imp_addon_load(file("asks.pemod"), &info, s_why, sizeof s_why) && strstr(s_why, "env.system"));
    assert(!pe_imp_game_added("mock") && !pe_imp_readers());

    if (pe_imp_addon_load(file("small.pemod"), &info, s_why, sizeof s_why)) { puts(s_why); return 1; }
    assert(!strcmp(info.name, "Mock") && !strcmp(info.version, "1.2") && info.readers == READERS);
    assert(pe_imp_game_added("mock") && !strcmp(pe_imp_game_title("mock"), "Mock Game"));
    assert(pe_imp_addon_load(file("small.pemod"), &info, s_why, sizeof s_why) && strstr(s_why, "already"));
    assert(pe_imp_readers() == READERS);

    const char *id, *name = "a";
    pe_imp_rename("mock", "player/a", &id, &name);
    assert(!strcmp(id, "player/ann") && !strcmp(name, "Ann"));
    PeImpWeaponInfo w;
    assert(!pe_imp_weapon_info("mock:weapon/gun", &w) && w.uses == 1 && w.traits == 2 && w.part == 0 && w.hands == 2 &&
           w.owner_height == 5 && w.grip[0] == 6 && w.grip[2] == 8 && w.droop == 9);
    assert(pe_imp_weapon_info("mock:player/a", &w) && pe_imp_weapon_info("mock:wx", &w));
    const PeImpEnemyStart *st = pe_imp_enemy_starts("mock:enemy/e5");
    assert(st && !strcmp(st[0].name, "lying") && st[1].wake_move == 6 && !st[2].name);
    assert(pe_imp_enemy_move_hints("mock:enemy/e5").attack == 1 && pe_imp_enemy_move_hints("mock:enemy/e5").attack_frames == 10);
    assert(!pe_imp_enemy_move_hints("mock:enemy/e5").named[0].name && !pe_imp_enemy_move_hints("mock:enemy/e5").bank);
    const PeImpEnemyMoveHints e6 = pe_imp_enemy_move_hints("mock:enemy/e6");   /* the rest of the hints */
    assert(e6.die == 4 && e6.more_attacks[0] == 7 && e6.hurt_back == 9 && e6.hurt_alt == 8 && e6.idle_move_plus_one == 2);
    assert(e6.named[0].name && !strcmp(e6.named[0].name, "leap") && e6.named[0].move == 11 && e6.named[0].use == PE_IMP_CLIP_BLOW &&
           e6.named[0].from == 3 && e6.named[0].to == 5 && !e6.named[1].name);
    assert(e6.hit_window[0].move == 1 && e6.hit_window[0].from == 4 && e6.hit_window[0].to == 6 && !e6.hit_window[1].to);
    assert(e6.touch[0] == 3 && !e6.touch[1] && e6.bank && !strcmp(e6.bank, "sub0"));

    const PeImpReader *good = reader("good"), *odd = reader("odd"), *spin = reader("spin"), *wild = reader("wild");
    assert(good && odd && spin && wild && good->version == 1003);
    assert(!feed(good, 0) && s_sink->items == 2 && s_sink->objects == 1 && !strcmp(s_sink->item[1].id, "player/b"));
    const PeImpModel *m = s_sink->item[0].obj;
    assert(m->bones == 1 && m->parts == 1 && m->part[0].tris == 1 && m->w == 4 && m->h == 4);
    assert(!feed(odd, 0) && s_sink->items == 2);
    for (int what = 1; what <= 3; what++) assert(feed(good, what) && !s_sink->items);
    assert(feed(good, 5) && !s_sink->items);                      /* its reader makes models only */
#if PE_IMPORT_WORLD
    const PeImpReader *snd = reader("snd");
    assert(snd && !feed(snd, 2) && s_sink->items == 1 && ((PeImpSound *)s_sink->item[0].obj)->pcm[1] == 2);
    assert(feed(snd, 3) && !s_sink->items);
#endif
    const PeImpReader *rec = reader("rec");
    assert(rec && rec->produces == PE_IMP_RECORD && !feed(rec, 0) && s_sink->items == 1 && s_sink->item[0].type == PE_IMP_RECORD);
    const PeImpRecord *record = s_sink->item[0].obj;
    assert(!strcmp(s_sink->item[0].id, "room/r1") && !strcmp(record->schema, "mock.room") && record->version == 3 &&
           record->size == 5 && !memcmp(record->bytes, "room\7", 5) && !pe_imp_record_check(record));
    assert(feed(rec, 1) && !s_sink->items);                       /* "Mock Room" isn't a schema name */
    assert(feed(rec, 2) && !s_sink->items);                       /* records come by emit_record only */
    assert(feed(good, 6) && !s_sink->items);                      /* its reader makes models only */
    assert(feed(good, 9) && !strcmp(s_why, "nothing in it"));
    assert(odd->find_companion && odd->find_companion(NULL, "ODD/A.BIN") == -1);     /* it says file 7 of an absent disc */

    assert(feed(good, 4) && !s_sink->items && strstr(s_why, "stopped"));
    assert(!feed(good, 0) && s_sink->items == 2);
    assert(feed(wild, 0) && strstr(s_why, "stopped"));
    assert(!feed(good, 0) && s_sink->items == 2);
    assert(feed(spin, 0) && strstr(s_why, "stopped"));
    assert(!feed(good, 0) && s_sink->items == 2);

    const char *real = getenv("PE_TEST_ADDON");
    if (real) {
        const int from = pe_imp_readers();
        if (pe_imp_addon_load(real, &info, s_why, sizeof s_why)) { printf("%s: %s\n", real, s_why); return 1; }
        static uint8_t junk[300000];
        for (uint32_t i = 0; i < sizeof junk; i++) junk[i] = (uint8_t)(i * 2654435761u >> 13);
        for (int i = from; i < pe_imp_readers(); i++) {
            const PeImpReader *r = pe_imp_reader(i);
            fresh();
            const int rc = r->read ? r->read(junk, sizeof junk, "A/B.BIN", s_sink, s_why, sizeof s_why)
                                   : r->read_pair(junk, sizeof junk, junk, 1000, "A/B.BIN", s_sink, s_why, sizeof s_why);
            printf("  %s %s %s: %d %s\n", r->game, r->platform, r->format, rc, s_why);
            assert(!strstr(s_why, "stopped"));
        }
        const char *disc = getenv("PE_TEST_ADDON_DISC"), *store = getenv("PE_TEST_ADDON_STORE");
        if (disc && store) {                         /* the whole way: scanned, cataloged, decoded again from the disc */
            PeImpScan sc;
            memset(&sc, 0, sizeof sc);
            const int rc = pe_imp_scan(store, disc, NULL, &sc);
            const char *colon = getenv("PE_TEST_ADDON_ASSET");
            char game[16];
            snprintf(game, sizeof game, "%.*s", colon ? (int)strcspn(colon, ":") : 0, colon ? colon : "");
            PeImpAsset *list = NULL;
            const int count = pe_imp_catalog_assets(store, game, &list);
            PeImpModel model;
            printf("  scan %d %s, %d assets of %s\n", rc, sc.last_error, count, game);
            for (int i = 0; i < count && i < 4; i++) printf("  %s %s\n", list[i].type, list[i].id);
            if (pe_imp_catalog_model(store, colon, &model, s_why, sizeof s_why)) { printf("%s\n", s_why); return 1; }
            printf("  %s: %u bones, %u parts\n", colon, (unsigned)model.bones, (unsigned)model.parts);
            pe_imp_model_free(&model), free(list);
        }
        printf("%s %s: %d readers\n", info.name, info.version, info.readers);
    }
    bad_moves();
    sink_free(s_sink), free(s_sink);
    puts("Import add-ons: ok");
    return 0;
}
