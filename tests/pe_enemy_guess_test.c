/* The enemy profile guesser (mods/import/core/pe_imp_guess.c).
 *   made-up   a two-bone model (a body, an arm on top) with an idle, a walk (the arm swings), a
 *             hurt (a short jolt back), an attack (the arm swings forward), a fall, an empty move
 *             and a second attack the source marks with a hit frame: each role picked, the marked
 *             attack first; the guess builds into a pack; the profile file written, read back,
 *             changed by hand (another walk) and read again; broken ones refused
 *   real      PE_TEST_RE3_PC (the RE3 PC folder): the six monsters with hand-made profiles guessed
 *             too, guess and hand pick printed side by side; each guess builds into a pack, and
 *             Nemesis's and the zombie's deaths are the hand picks.
 *             PE_TEST_RE2_DISC / PE_TEST_RE1_DISC: every enemy model on the disc guessed, built and
 *             loaded back by the game's own loader (packs kept in <PE_TEST_DIR>/enemy-guess-test/
 *             <game>-<id> for the game test, PE_TEST_ENEMY_PACK); every one has an idle, a death
 *             and an attack, or the test says which don't.
 *   PE_GUESS_DUMP=1 prints every move's measurements (for tuning the rules). */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>

#include "pe_enemy_build.h"
#include "pe_enemy_blow.h"
#include "pe_enemy_blows_re2.h"
#include "pe_enemy_jump_re2.h"
#include "pe_imp_guess.h"
#include "pe_imp_fit.h"
#include "pe_enemy_pack.h"
#include "pe_imp.h"
#include "pe_imp_internal.h"
#include "pe_src_re1.h"
#include "pe_src_re2.h"
#include "pe_src_re3.h"

static char s_dir[1024];

static int move_of(const PeImpEnemyProfile *p, const char *name) {
    for (int i = 0; i < PE_IMP_ENEMY_ANIMS && p->anim[i].name; i++)
        if (!strcmp(p->anim[i].name, name)) return p->anim[i].move;
    return -1;
}

/* ---- made-up ---- */
static void quad(PeImpFace *f, const int (*v)[3]) {
    memset(f, 0, sizeof *f);
    for (int j = 0; j < 4; j++) {
        for (int c = 0; c < 3; c++) f->v[j][c] = (int16_t)v[j][c];
        f->uv[j][0] = (uint8_t)(j & 1 ? 7 : 0), f->uv[j][1] = (uint8_t)(j & 2 ? 3 : 0);
    }
    f->page = 0x80;
}

#define PI 3.14159265358979323846
enum { M_IDLE, M_WALK, M_HURT, M_ATTACK, M_DIE, M_EMPTY, M_MARKED, M_MOVES };

static void made_up(PeImpModel *m, PeImpAnimation *a) {
    memset(m, 0, sizeof *m);
    m->bones = 2;
    m->parent = malloc(2 * sizeof *m->parent);
    m->rel = calloc(2, sizeof *m->rel);
    m->pos = calloc(2, sizeof *m->pos);
    m->parent[0] = -1, m->parent[1] = 0;
    m->rel[0][1] = -100, m->pos[0][1] = m->pos[1][1] = -100;   /* the arm's joint on top of the body */
    m->parts = 2;
    m->part = calloc(2, sizeof *m->part);
    static const int body[4][3] = {{-10, 100, 0}, {10, 100, 0}, {-10, 0, 0}, {10, 0, 0}};   /* floor to the joint */
    static const int arm[4][3] = {{-5, 0, 0}, {5, 0, 0}, {-5, -100, 0}, {5, -100, 0}};     /* straight up */
    for (int p = 0; p < 2; p++) {
        m->part[p].quad = calloc(1, sizeof *m->part[p].quad), m->part[p].quads = 1;
        quad(&m->part[p].quad[0], p ? arm : body);
    }
    m->w = 16, m->h = 4, m->pal_rows = 1;
    m->pal = calloc(1, sizeof *m->pal);
    m->image = calloc(64, 1);
    assert(!pe_imp_model_check(m, NULL, 0));

    static const int frames[M_MOVES] = {20, 24, 10, 30, 30, 0, 20};
    memset(a, 0, sizeof *a);
    a->bones = 2, a->fps = 30, a->moves = M_MOVES;
    a->move = calloc(M_MOVES, sizeof *a->move);
    for (int mv = 0; mv < M_MOVES; mv++) {
        const int nf = frames[mv];
        a->move[mv].frames = (uint32_t)nf;
        if (!nf) continue;
        int16_t *d = a->move[mv].data = calloc((size_t)nf * 9, sizeof *d);
        a->move[mv].event = calloc((size_t)nf, sizeof *a->move[mv].event);
        for (int f = 0; f < nf; f++, d += 9) {
            const double t = (double)f / (nf - 1);
            d[1] = -100;                                          /* the root stands where it rests */
            if (mv == M_WALK) d[8] = (int16_t)lround(150 * sin(2 * PI * t));
            if (mv == M_HURT) d[8] = (int16_t)lround(-200 * sin(PI * t));
            if (mv == M_ATTACK) d[8] = (int16_t)lround(600 * sin(PI * t));
            if (mv == M_MARKED) d[6] = (int16_t)lround(500 * sin(PI * t));
            if (mv == M_DIE) d[1] = (int16_t)lround(-100 + 90 * t), d[5] = (int16_t)lround(1024 * t);   /* falls flat */
        }
        if (mv == M_MARKED) a->move[mv].event[10] = PE_IMP_EVENT_HIT;
    }
    assert(!pe_imp_animation_check(a, NULL, 0));
}

static void write_text(const char *path, const char *text) {
    FILE *f = fopen(path, "wb");
    assert(f);
    fputs(text, f);
    fclose(f);
}

static void custom_host_balance(const PeImpEnemyMoves *picked, int scale, PeImpEnemyBody body,
                                PeImpEnemyProfile *p, void *user) {
    const int mult = user ? *(const int *)user : 1;
    (void)body;
    p->height = (int)lround(picked->height * scale / 1000.0);
    p->hp = 123 * mult;
    p->exp = 0;
    p->defense = 7;
    p->speed = picked->walk >= 0 ? 11 : 0;
    p->radius = 99;
    for (int k = 0; k < PE_IMP_ENEMY_ATTACKS && p->attack[k].anim; k++) p->attack[k].power = 42 + k;
}

static void test_made_up(void) {
    PeImpModel m;
    PeImpAnimation a;
    PeImpEnemyGuess g;
    char why[200] = "", dir[1100], path[1200];
    made_up(&m, &a);
    int rc = pe_imp_enemy_guess(&m, &a, "Made Up", "enemy/made-up/moves", 3072, 1000, &g, why, sizeof why);
    if (rc) printf("made-up: %s\n", why);
    assert(!rc);
    const PeImpEnemyProfile *p = &g.p;
    printf("made-up: idle %d walk %d hurt %d die %d attack %d attack2 %d; %d tall, hp %d, speed %d\n", move_of(p, "idle"),
           move_of(p, "walk"), move_of(p, "hurt"), move_of(p, "die"), move_of(p, "attack"), move_of(p, "attack2"), p->height,
           p->hp, p->speed);
    assert(move_of(p, "idle") == M_IDLE && move_of(p, "walk") == M_WALK && move_of(p, "hurt") == M_HURT);
    assert(move_of(p, "die") == M_DIE && move_of(p, "attack") == M_MARKED && move_of(p, "attack2") == M_ATTACK);
    assert(!strcmp(p->name, "Made Up") && !strcmp(p->moves, "enemy/made-up/moves") && p->yaw == 3072);
    assert(p->height == 200 && p->hp >= 30 && p->speed > 0 && p->radius >= 180);   /* 200 units at 1:1 */
    assert(p->attack[0].anim && !strcmp(p->attack[0].anim, "attack") && p->attack[1].anim && !p->attack[2].anim);

    PeImpEnemyGuess body;
    assert(!pe_imp_add_enemy_kind("test", 1, "enemy/made-up"));
    assert(!pe_imp_set_enemy_body("test", 1, PE_IMP_ENEMY_CRAWLER));
    assert(pe_imp_enemy_body("test:enemy/made-up-cdemd2") == PE_IMP_ENEMY_CRAWLER);
    assert(pe_imp_enemy_body("other:enemy/made-up") == PE_IMP_ENEMY_UPRIGHT);
    const PeImpEnemyMoveHints no_hints = {.attack = -1, .hurt = -1, .walk = -1, .die = -1};
    const PeImpEnemyMoveHints hints = {.attack = M_ATTACK, .hurt = M_HURT, .walk = M_WALK, .die = M_DIE};
    assert(!pe_imp_enemy_guess_body(&m, &a, NULL, NULL, 0, 190, PE_IMP_ENEMY_CRAWLER, no_hints, &body, why, sizeof why));
    assert(move_of(&body.p, "walk") >= 0 && body.p.speed > 0 && body.p.speed <= 10 && body.p.radius == 45);
    assert(!pe_imp_enemy_guess_body(&m, &a, NULL, NULL, 0, 190, PE_IMP_ENEMY_FLYER, hints, &body, why, sizeof why));
    assert(move_of(&body.p, "attack") == M_ATTACK && move_of(&body.p, "hurt") == M_HURT && move_of(&body.p, "walk") == M_WALK);
    assert(move_of(&body.p, "die") == M_DIE);
    assert(move_of(&body.p, "walk") >= 0 && body.p.speed >= 10 && body.p.radius == 65);
    assert(!pe_imp_enemy_guess_body(&m, &a, NULL, NULL, 0, 190, PE_IMP_ENEMY_FIXED, no_hints, &body, why, sizeof why));
    assert(move_of(&body.p, "walk") < 0 && !body.p.speed && body.p.attack[0].anim);

    {   /* Host-neutral move picking and a non-PE1 battle balance callback. */
        PeImpEnemyMoves picked;
        assert(!pe_imp_enemy_pick_moves(&m, &a, PE_IMP_ENEMY_UPRIGHT, no_hints, &picked, why, sizeof why));
        assert(picked.idle == M_IDLE && picked.walk == M_WALK && picked.hurt == M_HURT &&
               picked.die == M_DIE && picked.attack == M_MARKED && picked.attack2 == M_ATTACK);
        assert(fabs(picked.height - 200.0) < 0.01 && picked.walk_motion > 0.0);
        PeImpEnemyGuess custom;
        int mult = 2;
        assert(!pe_imp_enemy_guess_with(&m, &a, "Custom", "enemy/custom/moves", 1024, 500, PE_IMP_ENEMY_UPRIGHT,
                                        no_hints, custom_host_balance, &mult, &custom, why, sizeof why));
        assert(custom.p.height == 100 && custom.p.hp == 246 && custom.p.exp == 0 && custom.p.defense == 7 &&
               custom.p.speed == 11 && custom.p.radius == 99 &&
               custom.p.attack[0].power == 42 && custom.p.attack[1].power == 43);
        assert(move_of(&custom.p, "idle") == M_IDLE && move_of(&custom.p, "attack") == M_MARKED);
    }

    {   /* the game's own strength, where it gave one, over the height rule; a variant takes its base's */
        PeImpEnemyGuess known = g;
        assert(!pe_imp_enemy_known_strength("test:enemy/made-up", &known.p));    /* none registered: kept */
        assert(known.p.hp == p->hp);
        assert(!pe_imp_add_enemy_strength("test:enemy/made-up", 700, 33) && pe_imp_add_enemy_strength("no-game", 1, 0));
        assert(pe_imp_enemy_known_strength("test:enemy/made-up-cdemd2", &known.p) == 1);
        assert(known.p.hp == 700 && known.p.exp == 117 && known.p.attack[0].power == 33 && known.p.attack[1].power == 33);
        assert(!pe_imp_add_enemy_strength("test:enemy/made-up", 500, 0) && pe_imp_enemy_known_strength("test:enemy/made-up", &known.p));
        assert(known.p.hp == 500 && known.p.attack[0].power == 33);   /* power 0: the attacks keep theirs */
        printf("made-up: known strength hp %d (guessed %d)\n", known.p.hp, p->hp);
    }

    PeEnemyPack pk;
    PeEnemyBuildInfo info;
    rc = pe_enemy_build(&m, &a, p, NULL, 0, "test:enemy/made-up", &pk, &info, why, sizeof why);
    if (rc) printf("made-up build: %s\n", why);
    assert(!rc && pk.anims == 6 && pk.attacks == 2 && pk.role[PE_ANIM_DIE] >= 0 && pk.attack[0].hit == 10);
    char coverage[64];
    pe_enemy_pack_coverage(&pk, 0, coverage, sizeof coverage);
    assert(!strcmp(coverage, "All animation roles covered"));
    pe_enemy_pack_free(&pk);

    /* the profile file: written, read back the same */
    snprintf(dir, sizeof dir, "%s/enemy-guess-test/made-up", s_dir);
    assert(!pe_imp_mkdirs(dir));
    snprintf(path, sizeof path, "%s/profile.json", dir);
    assert(!pe_imp_enemy_profile_save(p, "Guessed from the moves.", path, why, sizeof why));
    PeImpEnemyGuess back;
    rc = pe_imp_enemy_profile_load(path, &back, why, sizeof why);
    if (rc) printf("made-up load: %s\n", why);
    assert(!rc && !strcmp(back.p.name, "Made Up") && !strcmp(back.p.moves, p->moves) && back.p.height == p->height);
    assert(back.p.hp == p->hp && back.p.yaw == 3072 && back.p.speed == p->speed && !back.p.sounds);
    for (int i = 0; i < PE_IMP_ENEMY_ANIMS; i++) {
        assert(!p->anim[i].name == !back.p.anim[i].name);
        if (p->anim[i].name) assert(!strcmp(p->anim[i].name, back.p.anim[i].name) && p->anim[i].move == back.p.anim[i].move);
    }
    assert(!strcmp(back.p.attack[0].anim, "attack") && back.p.attack[0].power == p->attack[0].power && !back.p.attack[2].anim);

    /* changed by hand: the attack's swing as the walk, sounds added */
    write_text(path, "{\"format\": 1, \"name\": \"Hand\", \"moves\": \"enemy/made-up/moves\", \"sounds\": \"sound/x/tone\", "
                     "\"sound_count\": 3, \"hp\": 77, \"height\": 300, \"anims\": {\"idle\": 0, \"walk\": 3, \"swing\": 6}, "
                     "\"attacks\": [{\"anim\": \"swing\", \"power\": 9, \"hit\": 12}], \"behavior\": {\"speed\": 5}}");
    assert(!pe_imp_enemy_profile_load(path, &back, why, sizeof why));
    assert(!strcmp(back.p.name, "Hand") && back.p.hp == 77 && move_of(&back.p, "walk") == 3 && back.p.sound_count == 3);
    assert(!strcmp(back.p.sounds, "sound/x/tone") && back.p.attack[0].power == 9 && back.p.attack[0].hit == 12 && back.p.speed == 5);
    rc = pe_enemy_build(&m, &a, &back.p, NULL, 0, "test:enemy/made-up", &pk, &info, why, sizeof why);
    assert(!rc && pk.anims == 3 && pk.attacks == 1 && pk.attack[0].hit == 12);
    pk.role[PE_ANIM_WALK] = -1;
    pk.attacks = 0;
    pe_enemy_pack_coverage(&pk, 0, coverage, sizeof coverage);
    assert(!strcmp(coverage, "Missing walk, hurt, death, attack"));
    pe_enemy_pack_coverage(&pk, 1u << PE_ANIM_WALK, coverage, sizeof coverage);
    assert(!strcmp(coverage, "Missing hurt, death, attack"));
    assert(pe_enemy_pack_coverage(&pk, 1u << PE_ANIM_WALK | 1u << PE_ANIM_HURT | 1u << PE_ANIM_DIE | 1u << PE_ANIM_ROLES, coverage, sizeof coverage));
    assert(!strcmp(coverage, "No separate clips for walk, hurt, death, attack"));
    pe_enemy_pack_free(&pk);

    /* refused: no idle, an attack naming a missing anim, not a profile */
    write_text(path, "{\"format\": 1, \"anims\": {\"walk\": 1}}");
    assert(pe_imp_enemy_profile_load(path, &back, why, sizeof why) && strstr(why, "idle"));
    write_text(path, "{\"format\": 1, \"anims\": {\"idle\": 0}, \"attacks\": [{\"anim\": \"bite\"}]}");
    assert(pe_imp_enemy_profile_load(path, &back, why, sizeof why) && strstr(why, "bite"));
    write_text(path, "{\"anims\": {\"idle\": 0}}");
    assert(pe_imp_enemy_profile_load(path, &back, why, sizeof why));
    write_text(path, "{\"format\": 1, \"anims\": {\"idle\": \"zero\"}}");
    assert(pe_imp_enemy_profile_load(path, &back, why, sizeof why));

    /* nothing to pick from */
    PeImpAnimation empty = {2, 30, 1, NULL};
    PeImpMove none = {0, NULL, NULL};
    empty.move = &none;
    assert(pe_imp_enemy_guess(&m, &empty, "x", "y", 0, 0, &g, why, sizeof why) == -1);
    pe_imp_animation_free(&a);
    pe_imp_model_free(&m);
}

/* ---- real ---- */
static void dump(const char *id, const PeImpModel *m, const PeImpAnimation *a) {
    PeImpMoveLook *look = calloc(a->moves, sizeof *look);
    double h = 0;
    char why[200];
    if (!look || pe_imp_enemy_look(m, a, look, &h, why, sizeof why)) { free(look); return; }
    printf("== %s  height %.0f  bones %u  moves %u\n", id, h, (unsigned)a->bones, (unsigned)a->moves);
    printf("  m   fr  loop  motion start  low   end   +x    -x    +z    -z   hit snd\n");
    for (uint32_t k = 0; k < a->moves; k++) {
        const PeImpMoveLook *l = &look[k];
        if (l->frames)
            printf("  %-3u %3d %5.2f %6.3f %5.2f %5.2f %5.2f %5.2f %5.2f %5.2f %5.2f %3d %3d\n", (unsigned)k, l->frames, l->loop,
                   l->motion, l->start, l->low, l->end, l->reach[0], l->reach[1], l->reach[2], l->reach[3], l->hits, l->sounds);
    }
    free(look);
}

/* Guess `asset` ("re2:enemy/em10"), build it, write it to <dir>/enemy-guess-test/<game>-<id> and
 * load it back. 0 built; 1 built but missing a die or an attack; -1 refused (printed). */
static int guess_one(const char *store, const char *asset, const char *name, PeImpEnemyGuess *g) {
    char moves[PE_IMP_ID_MAX + 8], why[200] = "", folder[1200];
    const char *colon = strchr(asset, ':');
    PeImpModel m;
    PeImpAnimation a;
    int yaw = 0, scale = 0, rc = -1;
    char game[16];
    snprintf(game, sizeof game, "%.*s", (int)(colon - asset), asset);
    pe_imp_enemy_defaults(game, PE1_PERSON, &yaw, &scale);
    if (pe_imp_enemy_moves_id(asset, moves, sizeof moves)) return -1;
    if (pe_imp_catalog_model(store, asset, &m, why, sizeof why)) { printf("  %-28s model: %s\n", asset, why); return -1; }
    if (pe_imp_catalog_animation(store, moves, &a, why, sizeof why)) {
        printf("  %-28s no moves: %s\n", asset, why);
        pe_imp_model_free(&m);
        return -1;
    }
    if (getenv("PE_GUESS_DUMP")) dump(asset, &m, &a);
    PeEnemyPack pk;
    PeEnemyBuildInfo info;
    if (pe_imp_enemy_guess_body(&m, &a, name, moves + (colon - asset) + 1, yaw, scale,
                                pe_imp_enemy_body(asset), pe_imp_enemy_move_hints(asset), g, why, sizeof why) ||
        pe_enemy_build(&m, &a, &g->p, NULL, 0, asset, &pk, &info, why, sizeof why)) {
        printf("  %-28s refused: %s\n", asset, why);
        goto out;
    }
    snprintf(folder, sizeof folder, "%s/enemy-guess-test/%s-%s", s_dir, game, strrchr(asset, '/') + 1);
    if (pe_enemy_write(&pk, folder, why, sizeof why)) printf("  %-28s write: %s\n", asset, why), assert(0);
    pe_enemy_pack_free(&pk);
    if (pe_enemy_pack_load(&pk, folder, why, sizeof why)) printf("  %-28s load: %s\n", asset, why), assert(0);
    const PeImpEnemyProfile *p = &g->p;
    if (!strcmp(asset, "re2:enemy/em21"))
        assert(move_of(p, "die") == 11 && move_of(p, "land") == 3 && move_of(p, "feed") == 10);
    if (!strcmp(asset, "re2:enemy/em23"))
        assert(move_of(p, "die") == 8 && move_of(p, "canister") == 9 && move_of(p, "finish") == 5);
    if (!strcmp(asset, "re2:enemy/em2a")) {
        assert(move_of(p, "die") == 10 && move_of(p, "grab") == 2 && move_of(p, "finish") == 12);
        assert(move_of(p, "idle") == 0 && move_of(p, "walk") == 8 && strstr(moves, "/sub0"));
        /* These combat clips must use the bank-local numbers; in the merged
         * list move 12 is a 231-frame prone recovery, not the standing swing. */
        assert(pk.attacks == 4 && pk.anim[pk.attack[0].anim].frames == 27);
        assert(pk.anim[pk.attack[1].anim].frames == 27 && pk.anim[pk.attack[2].anim].frames == 78);
        assert(pk.anim[pk.attack[3].anim].frames == 42);
    }
    if (!strncmp(asset, "re2:enemy/em37", 14)) {
        /* G's arm swings (EM37.C Em37_mv03): never the one-frame thrust pose, and the hit and its cue on a
         * frame RE2 lets that swing land on, not where the arm lies out furthest before it rears up. */
        assert(pk.attacks == 2 && pk.attack[0].move == 7 && pk.attack[1].move == 8);
        assert(pk.anim[pk.attack[0].anim].frames == 100 && pk.anim[pk.attack[1].anim].frames == 100);
        assert(pk.attack[0].hit >= 61 && pk.attack[0].hit <= 69);
        assert(pk.attack[1].hit >= 53 && pk.attack[1].hit <= 59);
    }
    if (!strcmp(asset, "re2:enemy/em2b"))
        assert(move_of(p, "die") == -1 && move_of(p, "finish") == 10);
    printf("  %-28s %4d tall  idle %2d walk %2d hurt %2d die %2d attack %2d %2d  (%d triangles, %d skipped)\n", asset,
           p->height, move_of(p, "idle"), move_of(p, "walk"), move_of(p, "hurt"), move_of(p, "die"), move_of(p, "attack"),
           move_of(p, "attack2"), pk.triangles, info.skipped);
    rc = pk.role[PE_ANIM_DIE] >= 0 && pk.attacks ? 0 : 1;
    pe_enemy_pack_free(&pk);
out:
    pe_imp_animation_free(&a);
    pe_imp_model_free(&m);
    return rc;
}

static void scan(const char *store, const char *image, const char *game) {
    PeImpScan sc;
    memset(&sc, 0, sizeof sc);
    int rc = pe_imp_scan(store, image, game, &sc);
    printf("real %s: scanned %d files, %d items, %d refused%s%s\n", game, sc.files_read, sc.items + sc.skipped, sc.refused,
           sc.last_error[0] ? ": " : "", sc.last_error);
    assert(!rc && sc.items + sc.skipped > 0);
}

static void test_re3(const char *store) {
    static const struct { const char *id; const PeImpEnemyProfile *hand; } k[] = {
        {"re3:enemy/nemesis", &g_re3_nemesis}, {"re3:enemy/zombie", &g_re3_zombie}, {"re3:enemy/cerberus", &g_re3_cerberus},
        {"re3:enemy/hunter_beta", &g_re3_hunter}, {"re3:enemy/spider", &g_re3_spider}, {"re3:enemy/drain_deimos", &g_re3_drain_deimos}};
    char image[1200];
    snprintf(image, sizeof image, "%s/rofs1.dat", getenv("PE_TEST_RE3_PC"));
    assert(!pe_imp_add_reader(&g_re3_emd_pc) && !pe_imp_set_naming("re3", g_re3_naming));
    assert(!pe_imp_set_enemy_frame("re3", PE_RE_ENEMY_YAW, PE_RE_PERSON));
    scan(store, image, "re3");
    for (unsigned i = 0; i < sizeof k / sizeof k[0]; i++) {
        PeImpEnemyGuess g;
        const PeImpEnemyProfile *h = k[i].hand;
        assert(guess_one(store, k[i].id, h->name, &g) == 0);
        printf("  %-28s %4d tall  idle %2d walk %2d hurt %2d die %2d   (by hand)\n", "", h->height, move_of(h, "idle"),
               move_of(h, "walk"), move_of(h, "hurt"), move_of(h, "die"));
        if (i < 2) assert(move_of(&g.p, "die") == move_of(h, "die"));
        assert(g.p.height * 2 > h->height && g.p.height < h->height * 3 / 2);   /* RE3's own sizes; the hand ones are by eye */
    }
}

static void test_re2_banks(const char *store, const char *first) {
    const char *other = getenv("PE_TEST_RE2_OTHER_DISC");
    if (!other || !*other) return;
    scan(store, other, "re2");
    scan(store, first, "re2");  /* verify aliases also survive a cached scan */
    static const char *const ids[] = {"re2:enemy/em10-cdemd0", "re2:enemy/em10-cdemd1"};
    static const char *const archives[] = {"CDEMD0.EMS", "CDEMD1.EMS"};
    PeImpAsset *assets = NULL;
    const int count = pe_imp_catalog_assets(store, "re2", &assets);
    const PeImpAsset *bank[2] = {0};
    for (int i = 0; i < count; i++)
        for (int j = 0; j < 2; j++)
            if (!strcmp(assets[i].id, ids[j])) bank[j] = &assets[i];
    assert(bank[0] && bank[1] && strcmp(bank[0]->sha256, bank[1]->sha256));
    for (int j = 0; j < 2; j++) {
        char moves[PE_IMP_ID_MAX], why[200];
        PeImpModel m;
        PeImpAnimation a;
        assert(strstr(bank[j]->path, archives[j]));
        snprintf(moves, sizeof moves, "%s/moves", ids[j]);
        assert(!pe_imp_catalog_model(store, ids[j], &m, why, sizeof why));
        assert(!pe_imp_catalog_animation(store, moves, &a, why, sizeof why));
        assert(m.bones == a.bones && a.moves > 0);
        pe_imp_model_free(&m);
        pe_imp_animation_free(&a);
    }
    free(assets);
    printf("real re2: both campaign enemy aliases retain their own model and moves\n");
}

static void test_disc(const char *store, const char *env, const char *game) {
    const char *image = getenv(env);
    if (!image || !*image) { printf("real %s: skipped (no %s)\n", game, env); return; }
    if (!strcmp(game, "re2")) assert(!pe_re2_enemies_register() && !pe_imp_add_reader(&g_re2_emd_ps1) && !pe_imp_set_naming("re2", g_re2_naming));
    else assert(!pe_imp_add_reader(&g_re1_emd_ps1) && !pe_imp_add_reader(&g_re1_monsters_ps1) && !pe_imp_set_naming("re1", g_re1_naming));
    assert(!pe_imp_set_enemy_frame(game, PE_RE_ENEMY_YAW, PE_RE_PERSON));
    scan(store, image, game);
    if (!strcmp(game, "re2")) test_re2_banks(store, image);
    PeImpAsset *as = NULL;
    int n = pe_imp_catalog_assets(store, game, &as), built = 0, partial = 0, refused = 0;
    for (int i = 0; i < n; i++) {
        PeImpEnemyGuess g;
        if (strcmp(as[i].type, pe_imp_type_name(PE_IMP_MODEL)) || !strstr(as[i].id, ":enemy/")) continue;
        if (!strcmp(game, "re2") && (strstr(as[i].id, "-cdemd0") || strstr(as[i].id, "-cdemd1"))) continue;
        const int rc = guess_one(store, as[i].id, as[i].name, &g);
        if (rc < 0) refused++;
        else if (rc) partial++;
        else built++;
    }
    free(as);
    printf("real %s: %d enemies built with an idle, a death and an attack; %d built missing one; %d refused\n", game, built,
           partial, refused);
    assert(built > 0 && !refused);
}

#include "pe_enemy_animation_audit.inc"

/* The audit's rows for named clips: each says what the source plays it for, a blow's frames are found
 * in its clip and its reach reported there, and a blow whose frames lie past its clip's end is shown. */
/* The shared blow rules: what a blow takes (G2's grab kills a weak Aya, G4's bite leaves a strong one at
 * 100), and when it may land (from..to; a marked blow on its clip's marked frames, or on an old pack's
 * hit frame and the two after it) */
static void test_blow_rules(void) {
    const PeBlow *grab = NULL, *bite = NULL, *claw = NULL;
    for (const PeBlow *b = pe_re2_g2_blows; b->move >= 0; b++) if (b->move == 5) grab = b;
    for (const PeBlow *b = pe_re2_g4_blows; b->move >= 0; b++) if (b->move == 27) bite = b; else if (b->move == 3) claw = b;
    assert(grab && bite && claw);
    assert(pe_blow_damage(grab, 21) == 15 && pe_blow_damage(grab, 20) == PE_BLOW_KILLS);
    assert(pe_blow_damage(bite, 200) == 100 && pe_blow_damage(bite, 171) == 71 && pe_blow_damage(bite, 170) == 70 &&
           pe_blow_damage(bite, 70) == 70);
    assert(pe_blow_damage(claw, 10) == 15);
    uint16_t ev[8] = {0, 0, PE_ENEMY_EVENT_HIT, PE_ENEMY_EVENT_HIT | 3, 0, 0, 0, 0};
    PeEnemyAnim an = {0};
    an.frames = 8;
    an.event = ev;
    assert(pe_anim_marked(&an));
    assert(!pe_blow_window(claw, &an, 1, 1, 5) && pe_blow_window(claw, &an, 2, 2, 5) && pe_blow_window(claw, &an, 3, 3, 5) &&
           !pe_blow_window(claw, &an, 5, 5, 5) && !pe_blow_window(claw, &an, 8, 8, 5));
    an.event = NULL;   /* an old pack: no marks */
    assert(!pe_anim_marked(&an));
    assert(pe_blow_window(claw, &an, 5, 5, 5) && pe_blow_window(claw, &an, 7, 7, 5) && !pe_blow_window(claw, &an, 4, 4, 5) &&
           !pe_blow_window(claw, &an, 5, 5, -1));
    assert(pe_blow_window(bite, &an, 0, 0, -1) && !pe_blow_window(bite, &an, 1, 1, -1));
}

static void test_audit_named(void) {
    PeImpModel m;
    PeImpAnimation a;
    PeImpEnemyGuess g;
    PeEnemyPack pk;
    PeEnemyBuildInfo info;
    char why[200] = "", line[512];
    made_up(&m, &a);
    PeImpEnemyMoveHints hints = {.attack = M_MARKED, .hurt = M_HURT, .walk = M_WALK, .die = M_DIE,
        .named = {{"leap", M_ATTACK, PE_IMP_CLIP_BLOW, 5, 9}, {"land", M_WALK, PE_IMP_CLIP_TRAVEL},
                  {"late", M_HURT, PE_IMP_CLIP_BLOW, 40, 45}, {"odd", M_EMPTY}}};
    pe_imp_registry_reset();
    assert(!pe_imp_add_enemy_kind("aud", 1, "enemy/made-up") && !pe_imp_set_enemy_move_hints("aud", 1, hints));
    hints = pe_imp_enemy_move_hints("aud:enemy/made-up");
    assert(hints.named[0].use == PE_IMP_CLIP_BLOW && hints.named[0].from == 5 && hints.named[2].to == 45);
    assert(!pe_imp_enemy_guess_body(&m, &a, "Aud", "enemy/made-up/moves", 0, 1000, PE_IMP_ENEMY_UPRIGHT, hints, &g, why,
                                    sizeof why));
    assert(!pe_enemy_build(&m, &a, &g.p, NULL, 0, "aud:enemy/made-up", &pk, &info, why, sizeof why));
    assert(pe_enemy_pack_anim(&pk, "leap") >= 0 && pe_enemy_pack_anim(&pk, "late") >= 0);
    s_audit_out = tmpfile();
    assert(s_audit_out);
    audit_pack("aud:enemy/made-up", &pk);
    rewind(s_audit_out);
    int leap = 0, land = 0, late = 0, odd = 0;
    while (fgets(line, sizeof line, s_audit_out)) {
        char *col[21] = {0};
        int n = 0;
        for (char *c = strtok(line, "\t\n"); c && n < 21; c = strtok(NULL, "\t\n")) col[n++] = c;
        if (n < 20) {   /* a status row: asset, name, status, detail */
            if (n >= 4 && !strcmp(col[2], "named_missing") && !strcmp(col[3], "odd")) odd = 1;
            continue;
        }
        if (!strcmp(col[2], "leap")) {
            /* the attack move swings out and back over 30 frames: its reach on frames 5 to 9 is reported */
            leap = !strcmp(col[19], "named_blow") && atoi(col[6]) >= 5 && atoi(col[6]) <= 9 && atoi(col[9]) >= 0;
        }
        if (!strcmp(col[2], "land")) land = !strcmp(col[19], "named_travel");
        if (!strcmp(col[2], "late")) late = !strcmp(col[19], "named_blow_outside") && atoi(col[6]) == -1;
    }
    fclose(s_audit_out);
    s_audit_out = NULL;
    assert(leap && land && late && odd);
    pe_enemy_pack_free(&pk);
    pe_imp_animation_free(&a);
    pe_imp_model_free(&m);
    pe_imp_registry_reset();
}

/* Reads the audit's rows back: for each row of clip `clip` ("": any; NULL: the status rows) with status
 * `status`, its top column and detail. */
static int audit_rows(FILE *f, const char *clip, const char *status, int top[], char detail[][160], int max) {
    char line[512];
    int n = 0;
    rewind(f);
    while (n < max && fgets(line, sizeof line, f)) {
        char *col[21] = {0};
        int k = 0;
        for (char *c = strtok(line, "\t\n"); c && k < 21; c = strtok(NULL, "\t\n")) col[k++] = c;
        if (k >= 4 && k < 20 && !strcmp(col[2], status) && !clip) {   /* a status row */
            top[n] = 0, snprintf(detail[n++], 160, "%s", col[3]);
        } else if (k >= 20 && clip && (!*clip || !strcmp(col[2], clip)) && !strcmp(col[19], status)) {
            top[n] = atoi(col[13]), snprintf(detail[n++], 160, "%s", k > 20 ? col[20] : "");
        }
    }
    return n;
}

/* T0-8: a rider (PeImpEnemyMount, RE2's G arms on its last form) is audited from each of its seats on its
 * parent's idle pose, lifted as the seat holds it; with no parent pack, or one with no source scale, a
 * mount_unplaced row says so. RE2's own arms ride on G's part 2 with four seats. */
static void test_audit_mount(void) {
    PeImpModel m;
    PeImpAnimation a;
    PeImpEnemyGuess g;
    PeEnemyPack rider, parent, standing;
    PeEnemyBuildInfo info;
    char why[200] = "", detail[8][160];
    int top[8], base_top[8];
    made_up(&m, &a);
    PeImpEnemyMoveHints hints = {.attack = M_MARKED, .hurt = M_HURT, .walk = M_WALK, .die = M_DIE};
    pe_imp_registry_reset();
    assert(!pe_imp_add_enemy_kind("aud", 1, "enemy/standing") && !pe_imp_set_enemy_move_hints("aud", 1, hints));
    assert(!pe_imp_add_enemy_kind("aud", 2, "enemy/parent") && !pe_imp_set_enemy_move_hints("aud", 2, hints));
    hints.mount = (PeImpEnemyMount){.parent = 2, .part = 0, .seats = 2, .unhurt = 1, .seat = {{0, -400, 0}, {100, -800, 0}}};
    assert(!pe_imp_add_enemy_kind("aud", 3, "enemy/rider") && !pe_imp_set_enemy_move_hints("aud", 3, hints));
    assert(pe_imp_enemy_mount_seat("aud", 3, 0, 2, 2, 0) == 1 && pe_imp_enemy_mount_seat("aud", 3, 0, 3, 2, 0) < 0);
    const char *ids[3] = {"aud:enemy/standing", "aud:enemy/parent", "aud:enemy/rider"};
    PeEnemyPack *packs[3] = {&standing, &parent, &rider};
    for (int i = 0; i < 3; i++) {
        assert(!pe_imp_enemy_guess_body(&m, &a, "Aud", "enemy/made-up/moves", 0, 1000, PE_IMP_ENEMY_UPRIGHT,
                                        pe_imp_enemy_move_hints(ids[i]), &g, why, sizeof why));
        assert(!pe_enemy_build(&m, &a, &g.p, NULL, 0, ids[i], packs[i], &info, why, sizeof why));
    }
    assert(parent.source_scale > 0);
    s_audit_out = tmpfile();
    assert(s_audit_out);
    audit_pack_on(ids[0], &standing, NULL);
    const int base = audit_rows(s_audit_out, "", "attack", base_top, detail, 8);
    assert(base == standing.attacks && !detail[0][0]);
    fclose(s_audit_out);
    s_audit_out = tmpfile();
    audit_pack_on(ids[2], &rider, &parent);
    const int seated = audit_rows(s_audit_out, "", "attack", top, detail, 8);
    assert(seated == 2 * rider.attacks);
    int lifts[2];
    for (int k = 0; k < 2; k++) {
        char want[32];
        snprintf(want, sizeof want, "Mounted: seat %d on ", k);
        assert(!strncmp(detail[k * rider.attacks], want, strlen(want)));
        const char *up = strrchr(detail[k * rider.attacks], ',');
        assert(up && sscanf(up, ", %d up", &lifts[k]) == 1 && lifts[k] > 0);
        assert(top[k * rider.attacks] == base_top[0] - lifts[k]);   /* its body from the floor, raised by the seat */
    }
    assert(lifts[1] > lifts[0]);                                        /* the higher seat holds it higher */
    fclose(s_audit_out);
    s_audit_out = tmpfile();
    audit_pack_on(ids[2], &rider, NULL);
    assert(audit_rows(s_audit_out, NULL, "mount_unplaced", top, detail, 8) == 1 && strstr(detail[0], "0x2"));
    assert(!audit_rows(s_audit_out, "", "attack", top, detail, 8));
    fclose(s_audit_out);
    s_audit_out = tmpfile();
    parent.source_scale = 0;                                            /* a pack built before it was kept */
    audit_pack_on(ids[2], &rider, &parent);
    assert(audit_rows(s_audit_out, NULL, "mount_unplaced", top, detail, 8) == 2 && strstr(detail[0], "re-import"));
    fclose(s_audit_out);
    s_audit_out = NULL;
    for (int i = 0; i < 3; i++) pe_enemy_pack_free(packs[i]);
    pe_imp_animation_free(&a);
    pe_imp_model_free(&m);
    pe_imp_registry_reset();
    assert(!pe_re2_enemies_register());
    const PeImpEnemyMount arms = pe_imp_enemy_move_hints("re2:enemy/em37").mount;
    assert(arms.parent == 0x36 && arms.part == 2 && arms.seats == 4 && arms.unhurt && arms.seat[1][0] == 1615 &&
           arms.seat[2][2] == 2495);
    pe_imp_registry_reset();
}

int main(int argc, char **argv) {
    if (argc > 1) return enemy_animation_audit(argc, argv);
    {
        char id[PE_IMP_ID_MAX];
        assert(!pe_re2_enemies_register());
        assert(!pe_imp_enemy_moves_id("re2:enemy/em2a", id, sizeof id) && !strcmp(id, "re2:enemy/em2a/sub0"));
        assert(!pe_imp_enemy_moves_id("re2:enemy/em2a-cdemd1", id, sizeof id) &&
               !strcmp(id, "re2:enemy/em2a-cdemd1/sub0"));
        assert(!pe_imp_enemy_moves_id("re2:enemy/em22-cdemd0", id, sizeof id) &&
               !strcmp(id, "re2:enemy/em22-cdemd0/moves"));
        assert(pe_imp_enemy_moves_id("re2:enemy/em2a", id, 4) == -1);
        /* G's fourth form: its jump's clips are named, not attacks (EM34.C Em34_mv05); the moth's flight
         * lands by touch (EM3A.C Bodyatck_ck) */
        const PeImpEnemyMoveHints g4 = pe_imp_enemy_move_hints("re2:enemy/em34");
        assert(g4.attack == 0 && g4.more_attacks[0] == 26 && g4.more_attacks[1] == 3 && g4.more_attacks[2] == 4 &&
               !g4.touch[0]);
        static const struct { const char *name; int move; } jump[] = {{"leap_start", 6}, {"leap", 13}, {"leap_fall", 14}, {"leap_land", 15}};
        for (int i = 0; i < 4; i++)
            assert(g4.named[i].name && !strcmp(g4.named[i].name, jump[i].name) && g4.named[i].move == jump[i].move);
        /* every named clip says what it is for, and a blow's frames are the battle's own: a jumping
         * kind's bites (pe_enemy_jump_re2.c) open on the frames its named clips give, in the clip
         * the jump plays in that phase, and each named blow of a jump is one of its bites */
        for (unsigned kind = 0x20; kind < 0x40; kind++) {
            char asset[32];
            snprintf(asset, sizeof asset, "re2:enemy/em%02x", kind);
            const PeImpEnemyMoveHints h = pe_imp_enemy_move_hints(asset);
            for (int i = 0; i < PE_IMP_ENEMY_NAMED && h.named[i].name; i++) {
                assert(h.named[i].use > PE_IMP_CLIP_UNSAID && h.named[i].use <= PE_IMP_CLIP_DEATH);
                if (h.named[i].use != PE_IMP_CLIP_BLOW) assert(!h.named[i].from && !h.named[i].to);
            }
            const PeJump *jump_of = kind == 0x22 || kind == 0x24 ? &pe_re2_licker_jump : kind == 0x34 ? &pe_re2_g4_jump : NULL;
            for (int i = 0; i < PE_IMP_ENEMY_NAMED && h.named[i].name; i++) {
                if (h.named[i].use != PE_IMP_CLIP_BLOW || strncmp(h.named[i].name, "leap", 4)) continue;
                assert(jump_of);   /* a jump's blow, on a kind that jumps */
                int found = 0;
                for (int k = 0; k < PE_JUMP_BITES && jump_of->bite[k].phase; k++) {
                    const PeJumpBite *b = &jump_of->bite[k];
                    if (strcmp(pe_jump_clip_name(b->phase), h.named[i].name)) continue;
                    found = 1;
                    if (b->to < b->from) assert(h.named[i].to < h.named[i].from);
                    else assert(h.named[i].from == b->from && h.named[i].to == b->to);
                }
                assert(found);
            }
            for (int k = 0; jump_of && k < PE_JUMP_BITES && jump_of->bite[k].phase; k++) {
                int found = 0;
                for (int i = 0; i < PE_IMP_ENEMY_NAMED && h.named[i].name; i++)
                    found |= h.named[i].use == PE_IMP_CLIP_BLOW && !strcmp(h.named[i].name, pe_jump_clip_name(jump_of->bite[k].phase));
                assert(found);
            }
        }
        /* every RE2 blow the battle plays from a named clip (pe_enemy_blows_re2.c) has that clip in the
         * importer's hints, for the same move, as a blow: one landing on the frames RE2 marks says so
         * (to before from), any other has the battle's own frames */
        {
            static const struct { const char *asset; const PeBlow *blows; } g_kinds[] = {
                {"re2:enemy/em30", pe_re2_g1_blows}, {"re2:enemy/em31", pe_re2_g2_blows}, {"re2:enemy/em34", pe_re2_g4_blows}};
            int named = 0;
            for (unsigned k = 0; k < sizeof g_kinds / sizeof g_kinds[0]; k++) {
                const PeImpEnemyMoveHints h = pe_imp_enemy_move_hints(g_kinds[k].asset);
                for (const PeBlow *b = g_kinds[k].blows; b->move >= 0; b++) {
                    if (!b->clip) continue;
                    int found = 0;
                    for (int i = 0; i < PE_IMP_ENEMY_NAMED && h.named[i].name; i++) {
                        if (strcmp(h.named[i].name, b->clip)) continue;
                        found = 1;
                        assert(h.named[i].move == b->move && h.named[i].use == PE_IMP_CLIP_BLOW);
                        if (b->marked) assert(h.named[i].to < h.named[i].from);
                        else assert(h.named[i].from == b->from && h.named[i].to == b->to);
                    }
                    assert(found);
                    assert(b->reach > 0);   /* the battle starts a named blow by its own reach */
                    named++;
                }
            }
            assert(named == 3);   /* G1's catch, G2's grab, G4's bite */
        }
        /* Mr. X's swing at a weakened Aya (Em2a_att_c): its frames as the battle's blow for move 2 */
        const PeImpEnemyMoveHints mr_x = pe_imp_enemy_move_hints("re2:enemy/em2a");
        assert(!strcmp(mr_x.named[0].name, "grab") && mr_x.named[0].use == PE_IMP_CLIP_BLOW &&
               mr_x.named[0].from == 0x38 && mr_x.named[0].to == 0x3B);
        const PeImpEnemyMoveHints moth = pe_imp_enemy_move_hints("re2:enemy/em3a");
        assert(moth.attack == 4 && moth.touch[0] == 4 && !moth.touch[1]);
        pe_imp_registry_reset();
    }
    test_audit_named();
    test_blow_rules();
    test_audit_mount();
    {   /* the guest's frame and the host's man: RE in PE1 stays 190 per mille, as before the split */
        int yaw = 0, scale = 0;
        assert(!pe_imp_set_enemy_frame("rex", PE_RE_ENEMY_YAW, PE_RE_PERSON));
        assert(!pe_imp_enemy_defaults("rex", PE1_PERSON, &yaw, &scale) && yaw == PE_RE_ENEMY_YAW && scale == 190);
        assert(!pe_imp_enemy_defaults("rex", 2900, &yaw, &scale) && scale == 1000);   /* a host at RE's size */
        assert(pe_imp_enemy_defaults("none", PE1_PERSON, &yaw, &scale) == -1);
    }
    setvbuf(stdout, NULL, _IONBF, 0);
    const char *base = getenv("PE_TEST_DIR");
    char store[1100];
    snprintf(s_dir, sizeof s_dir, "%s", base && *base ? base : ".");
    test_made_up();
    printf("made-up: ok\n");
    snprintf(store, sizeof store, "%s/enemy-guess-test/store", s_dir);
    if (getenv("PE_TEST_RE3_PC") && *getenv("PE_TEST_RE3_PC")) test_re3(store);
    else printf("real re3: skipped (no PE_TEST_RE3_PC)\n");
    test_disc(store, "PE_TEST_RE2_DISC", "re2");
    test_disc(store, "PE_TEST_RE1_DISC", "re1");
    printf("ok\n");
    return 0;
}
