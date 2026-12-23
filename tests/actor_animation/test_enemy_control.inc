/* --enemy-control: a mod fights an imported enemy its own way ("enemy_control",
 * mods/pe_enemy_import/pe_enemy_control.h). A made-up pack joins a battle; a controller that refuses it
 * is passed over, the next claims it, and its think sees the enemy and Aya and acts through the
 * service: a clip, a turn, a step, a lift, a bone's point, its turn spent, exact and floored blows
 * through the game's HP hook, a hold. Then its death clip of choice, a think that goes on once Aya
 * is down with the battle's time stopped, and a defeat of its own; in a second battle, it leaves; in a
 * third, its death holds the pose it was beaten in. */
#include <math.h>
#ifdef PE_MODS
#include "../mods/pe_enemy_import/pe_enemy_control.h"
#include "../mods/pe_enemy_import/hosts/pe1/pe_enemy_battle.h"

static const PeEnemyControlApi *ec_api;
static int ec_refused, ec_claimed, ec_thinks, ec_released, ec_failed, ec_lunge = -1;
static PeEnemyFoeView ec_view;
#define EC_CHECK(cond) do { if (!(cond)) { fprintf(stderr, "enemy control: line %d: %s\n", __LINE__, #cond); ec_failed = 1; } } while (0)

static int ec_refuse(void *user, int foe, const PeEnemyPack *pack) { (void)user, (void)foe, (void)pack; ec_refused++; return 0; }
static int ec_never(void *user, int foe, const PeEnemyFoeView *v) { (void)user, (void)foe, (void)v; ec_failed = 1; return PE_CONTROL_OWN; }
static int ec_claim(void *user, int foe, const PeEnemyPack *pack) {
    (void)user;
    ec_claimed++;
    ec_lunge = pe_enemy_pack_anim(pack, "lunge");
    return foe == 0 && !strcmp(pack->name, "Tester");
}
static void ec_release(void *user, int foe) { (void)user, (void)foe; ec_released++; }

static int ec_think(void *user, int foe, const PeEnemyFoeView *v) {
    (void)user;
    ec_view = *v;
    double at[3];
    const double joint[3] = {0, 0, 0};
    switch (ec_thinks++) {
    case 0:
        EC_CHECK(v->struct_size == sizeof *v && v->pack && !strcmp(v->pack->name, "Tester") && v->form == 0);
        EC_CHECK(v->hp == 321 && v->hp_max == 321 && v->hurt == 0 && v->ready && v->frames == 0);
        EC_CHECK(v->aya_hp == 100 && v->aya_hp_max == 120 && v->aya_dist > 1000 && !v->holding);
        EC_CHECK(ec_api->play(foe, 99, 0) == -1 && ec_api->play(foe + 1, ec_lunge, 0) == -1);
        EC_CHECK(ec_api->play(foe, ec_lunge, 0) == 0);
        EC_CHECK(ec_api->face(foe, 1024) == 0 && ec_api->move(foe, 5, 0) == 0 && ec_api->set_lift(foe, 30) == 0);
        EC_CHECK(ec_api->bone_point(foe, 1, joint, at) == 0 && ec_api->bone_point(foe, 7, joint, at) == -1);
        /* bone 1's joint stands 150 up at rest, 30 more for the lift, over the enemy's feet */
        EC_CHECK(fabs(at[0] - (v->x + 5)) < 1 && fabs(at[2] - v->z) < 1 && at[1] < -170 && at[1] > -190);
        EC_CHECK(ec_api->spend_turn(foe) == 0);
        EC_CHECK(ec_api->strike(foe, 1, 7, 0) == 1 && ec_api->strike(foe, 1, 7, 0) == 0);   /* one on its way */
        EC_CHECK(ec_api->hold(foe, 150) == 0 && ec_api->sound(foe, 0) == -1);
        return PE_CONTROL_DONE;
    case 1:
        EC_CHECK(v->anim == ec_lunge && v->frame >= 0.99 && v->frame <= 1.01 && !v->clip_done && !v->ready);
        EC_CHECK(v->facing == 1024 && v->lift == 30 && v->holding && v->hurt == 0);
        EC_CHECK(ec_api->strike(foe, 1, -1, 60) == 1 && ec_api->hold(foe, 0) == 0);
        return PE_CONTROL_DONE;
    case 2:
        EC_CHECK(v->hurt == 20 && v->hp == 301 && v->clip_done && !v->holding);
        EC_CHECK(ec_api->set_death(foe, 99) == -1 && ec_api->set_death(foe, -1) == 0);
        EC_CHECK(ec_api->think_after_aya(foe, 1) == 0);
        return PE_CONTROL_DONE;
    case 3:   /* Aya is down and the battle's time has stopped: it thinks on */
        EC_CHECK(v->aya_hp == 0 && ec_api->strike(foe, 1, -1, 0) == 0);
        EC_CHECK(ec_api->defeat(foe) == 0);
        return PE_CONTROL_DONE;
    case 4:   /* the second battle */
        EC_CHECK(ec_api->leave(foe) == 0 && ec_api->leave(foe) == -1 && ec_api->defeat(foe) == -1);
        return PE_CONTROL_DONE;
    case 5:   /* the third: a pose held as its death */
        EC_CHECK(ec_api->play(foe, ec_lunge, 0) == 0);
        EC_CHECK(ec_api->set_death_pose(foe, 0) == -1 && ec_api->set_death_pose(foe, 251) == -1);
        EC_CHECK(ec_api->set_death_pose(foe, 5) == 0);
        return PE_CONTROL_DONE;
    case 6:
        EC_CHECK(v->anim == ec_lunge && v->frame >= 0.99 && v->frame <= 1.01);
        EC_CHECK(ec_api->defeat(foe) == 0);
        return PE_CONTROL_DONE;
    default:
        return PE_CONTROL_DONE;
    }
}

static const PeEnemyController k_ec_refuser = {"refuser", NULL, ec_refuse, ec_never, NULL};
static const PeEnemyController k_ec_tester = {"tester", NULL, ec_claim, ec_think, ec_release};

static void ec_put16(FILE *f, int v) { fputc(v & 255, f); fputc((v >> 8) & 255, f); }
static int ec_write(const char *dir, const char *name, const void *data, size_t n) {
    char path[1400];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    const int ok = fwrite(data, 1, n, f) == n;
    return fclose(f) == 0 && ok;
}
static int ec_anim(const char *dir, const char *name, int frames, const short *data) {
    char path[1400];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    fwrite("PEEA", 1, 4, f);
    ec_put16(f, 1); ec_put16(f, 2); ec_put16(f, frames); ec_put16(f, 0);
    for (int i = 0; i < frames * 9; ++i) ec_put16(f, data[i]);
    return fclose(f) == 0;
}
/* the pack test's two-bone model: a body 100 up, a child joint 50 above it */
static int ec_pack(const char *dir) {
    char path[1400], anims[1400];
    snprintf(anims, sizeof anims, "%s/anims", dir);
    if (!SDL_CreateDirectory(anims)) return 0;
    snprintf(path, sizeof path, "%s/model.bin", dir);
    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    static const int v[4][5] = {{0, -100, 0, 0, 255}, {10, -150, 0, 1, 255}, {10, -150, 0, 0, 1}, {0, 0, 0, 0, 255}};
    fwrite("PEEM", 1, 4, f);
    ec_put16(f, 1); ec_put16(f, 2); ec_put16(f, 4); ec_put16(f, 2); ec_put16(f, 16); ec_put16(f, 8); ec_put16(f, 1); ec_put16(f, 0);
    ec_put16(f, -1); ec_put16(f, 0); ec_put16(f, -100); ec_put16(f, 0);
    ec_put16(f, 0); ec_put16(f, 0); ec_put16(f, -50); ec_put16(f, 0);
    for (int i = 0; i < 4; ++i) {
        ec_put16(f, v[i][0]); ec_put16(f, v[i][1]); ec_put16(f, v[i][2]);
        fputc(v[i][3], f); fputc(v[i][4], f);
    }
    for (int t = 0; t < 2; ++t) {
        ec_put16(f, 0); ec_put16(f, 1 + t); ec_put16(f, 2 + t);
        ec_put16(f, 0); ec_put16(f, 15); ec_put16(f, 3);
        fputc(0, f); fputc(7, f); fputc(4, f); fputc(0, f);
    }
    if (fclose(f)) return 0;
    unsigned char tex[12 + 512 + 16 * 8] = "PEET";
    tex[4] = 1; tex[6] = 16; tex[8] = 8; tex[10] = 1;
    for (int i = 0; i < 256; ++i) tex[12 + 2 * i] = (unsigned char)i, tex[13 + 2 * i] = 0x7C;
    static const short idle[] = {0, -100, 0, 0, 0, 0, 0, 0, 0};
    static const short lunge[] = {0, -100, 0, 0, 0, 0, 0, 0, 0, 0, -100, 0, 0, 0, 0, 0, 0, 0, 0, -100, 0, 0, 0, 0, 0, 0, 0};
    static const char json[] =
        "{\"format\":1,\"name\":\"Tester\",\"hp\":321,\"exp\":1,\"fps\":30,"
        "\"anims\":{\"idle\":\"anims/idle.bin\",\"lunge\":\"anims/lunge.bin\"},"
        "\"attacks\":[{\"anim\":\"lunge\",\"power\":5,\"range\":400}]}";
    return ec_write(dir, "texture.bin", tex, sizeof tex) && ec_anim(dir, "anims/idle.bin", 1, idle) &&
           ec_anim(dir, "anims/lunge.bin", 3, lunge) && ec_write(dir, "enemy.json", json, strlen(json));
}

static FieldActor *ec_foe_actor(void) {
    for (FieldActor *a = g_FieldActorListHead; a; a = a->next)
        if (a->type_id == 0xEE) return a;
    return NULL;
}
static int ec_hp_loss(int hp, int loss) {
    PeHookHpLoss h = {g_PlayerEntity, hp, &loss, 1, NULL};
    PE_HOOK(PE_HOOK_HP_LOSS, &h);
    return loss;
}
#endif

static int native_enemy_control(void) {
#ifndef PE_MODS
    puts("enemy control: a build without mods has no imported enemies");
    return 77;
#else
    const char *root = "/tmp/pe-enemy-control-test";
    char pack[512];
    snprintf(pack, sizeof pack, "%s/pe_enemies/tester", root);
    if (!SDL_CreateDirectory(pack) || !ec_pack(pack)) { fputs("enemy control: can't write the pack\n", stderr); return 1; }
    {   /* Enemy import is off by default */
        char settings[600];
        snprintf(settings, sizeof settings, "%s/pe_mods.ini", root);
        FILE *f = fopen(settings, "w");
        if (!f) return 1;
        fputs("Manage mods/All mods=1\nManage mods/Enemy import=1\n", f);
        fclose(f);
    }
    PeHookInit init = {0, "/tmp/pe-enemy-control-test/parasite-eve.toml"};
    pe_host_init(&init);
    if (!pe_mod_is_running("pe_enemy_import")) { puts("enemy control: pe_enemy_import isn't in this build"); return 77; }
    ec_api = pe_service_get(PE_ENEMY_CONTROL, PE_ENEMY_CONTROL_VERSION);
    if (!ec_api || ec_api->struct_size != sizeof *ec_api) { fputs("enemy control: no service\n", stderr); return 1; }
    static const PeEnemyController no_think = {"broken", NULL, ec_refuse, NULL, NULL};
    if (ec_api->add_controller(NULL) != -1 || ec_api->add_controller(&no_think) != -1 ||
        ec_api->add_controller(&k_ec_refuser) || ec_api->add_controller(&k_ec_tester)) return 1;
    if (pe_enemy_choice_count() != 2 || strcmp(pe_enemy_choice_name(1), "Tester")) { fputs("enemy control: pack not listed\n", stderr); return 1; }

    /* a field with Aya in it, a free actor for the enemy, the enemy places free */
    static FieldActor actors[4], aya;
    static Combatant ayc;
    static BattleAttributes attributes;
    FieldActor *saved_free = g_EntityFreeListHead, *saved_live = g_FieldActorListHead, *saved_player = g_PlayerEntity;
    static CollisionDatabase no_floors;                    /* a room without floors: none found */
    CollisionDatabase *saved_collision = g_CollisionDb;
    g_CollisionDb = &no_floors;
    memset(actors, 0, sizeof actors);
    for (int i = 0; i < 3; i++) actors[i].next = &actors[i + 1];
    memset(&aya, 0, sizeof aya);
    memset(&ayc, 0, sizeof ayc);
    ayc.curHP = 100, ayc.maxHP = 120, ayc.attributes = &attributes;
    aya.state = (FieldActorState *)&ayc;
    g_EntityFreeListHead = &actors[0];
    g_FieldActorListHead = &aya;
    g_PlayerEntity = &aya;
    memset(g_BattleEnemySlots, 0, sizeof g_BattleEnemySlots);
    const u32 saved_flags = g_GameStateFlags;
    g_GameStateFlags = 0, g_BattleModeState = 0, g_BattleEnemyEscapeFlag = 1;

    pe_enemy_battle_arm(1, 1, 0);
    for (int i = 0; i < 12 && !ec_foe_actor(); i++) PE_HOOK(PE_HOOK_BATTLE_UPDATE, NULL);
    FieldActor *a = ec_foe_actor();
    if (!a || !a->state) { fputs("enemy control: the enemy didn't join\n", stderr); return 1; }
    EnemyCombatant *core = (EnemyCombatant *)a->state;
    if (ec_refused != 1 || ec_claimed != 1 || ec_lunge < 0) return 1;
    const int x0 = a->pos_x;
    core->curHP = 0x2328;                                  /* its time bar full */
    if (ec_api->play(0, ec_lunge, 0) != -1) return 1;       /* outside its think: nothing */

    PE_HOOK(PE_HOOK_BATTLE_UPDATE, NULL);                   /* think 0 */
    if (ec_thinks != 1 || (a->rot_y & 0xFFF) != 1024 || abs(a->pos_x - x0 - 5 * 65536) > 2 || core->curHP != 0) return 1;
    if (!(core->coreFlags & 0x80000000u) || core->effect->power < 4) return 1;   /* raised to reach the hook */
    if (abs(aya.pos_x - a->pos_x - 150 * 65536) > 65536 || abs(aya.pos_z - a->pos_z) > 65536) return 1;   /* held */
    if (ec_hp_loss(100, 50) != 7) return 1;                 /* the exact blow */
    core->coreFlags &= 0x7FFFFFFFu;                         /* as the game does once it has taken the blow */

    PE_HOOK(PE_HOOK_BATTLE_UPDATE, NULL);                   /* think 1 */
    if (ec_thinks != 2 || ec_hp_loss(100, 50) != 40) return 1;   /* she lives through it: left at its floor */
    core->coreFlags &= 0x7FFFFFFFu;
    core->hpAlive -= 20;

    PE_HOOK(PE_HOOK_BATTLE_UPDATE, NULL);                   /* think 2 */
    if (ec_thinks != 3) return 1;
    if (ec_api->set_death(0, ec_lunge) || ec_api->defeat(0) != -1) return 1;   /* set_death works outside think */
    ayc.curHP = 0;                                          /* Aya is down, the battle's time stopped */
    g_BattleModeState = 1;
    PE_HOOK(PE_HOOK_BATTLE_UPDATE, NULL);                   /* think 3: it defeats itself */
    if (ec_thinks != 4 || ec_released != 1 || core->hpAlive != 0 || core->previousHP != 0) return 1;
    if (ec_view.aya_hp != 0 || core->deathAnimFrame != 3) return 1;   /* the lunge (3 frames) as its death */
    PE_HOOK(PE_HOOK_BATTLE_UPDATE, NULL);                   /* dying: no think */
    if (ec_thinks != 4) return 1;

    /* a second battle: it leaves, unbeaten */
    g_BattleModeState = 0;
    ayc.curHP = 100;
    PE_HOOK(PE_HOOK_FRAME, NULL);                           /* out of battle: the first one ends */
    a->flags |= 0x10;
    g_FieldActorListHead = &aya;                            /* (the game would have freed it) */
    aya.next = NULL;
    memset(g_BattleEnemySlots, 0, sizeof g_BattleEnemySlots);
    g_GameStateFlags = 2;
    pe_enemy_battle_arm(1, 1, 0);
    for (int i = 0; i < 12 && !ec_foe_actor(); i++) PE_HOOK(PE_HOOK_BATTLE_UPDATE, NULL);
    FieldActor *b = ec_foe_actor();
    if (!b || !b->state || ec_claimed != 2) { fputs("enemy control: no second enemy\n", stderr); return 1; }
    const int live = g_BattleLiveEnemyCount;
    PE_HOOK(PE_HOOK_BATTLE_UPDATE, NULL);                   /* think 4: it leaves */
    if (ec_thinks != 5 || ec_released != 2 || !(b->flags & 0x10) || b->state || g_BattleLiveEnemyCount != live - 1) return 1;

    /* a third battle: beaten on the lunge's frame 1, that pose holds for 5 frames */
    g_GameStateFlags = 0;
    PE_HOOK(PE_HOOK_FRAME, NULL);                           /* out of battle: the second one ends */
    g_FieldActorListHead = &aya;
    aya.next = NULL;
    memset(g_BattleEnemySlots, 0, sizeof g_BattleEnemySlots);
    g_GameStateFlags = 2;
    pe_enemy_battle_arm(1, 1, 0);
    for (int i = 0; i < 12 && !ec_foe_actor(); i++) PE_HOOK(PE_HOOK_BATTLE_UPDATE, NULL);
    FieldActor *c = ec_foe_actor();
    if (!c || !c->state || ec_claimed != 3) { fputs("enemy control: no third enemy\n", stderr); return 1; }
    EnemyCombatant *cc = (EnemyCombatant *)c->state;
    PE_HOOK(PE_HOOK_BATTLE_UPDATE, NULL);                   /* think 5: the lunge, and its death pose */
    PE_HOOK(PE_HOOK_BATTLE_UPDATE, NULL);                   /* think 6: beaten */
    if (ec_thinks != 7 || ec_released != 3 || cc->hpAlive != 0 || cc->deathAnimFrame != 5) return 1;
    if (c->anim.fixed != 1 << 16) return 1;                 /* the first of its 5 frames */
    for (int i = 0; i < 6; i++) PE_HOOK(PE_HOOK_BATTLE_UPDATE, NULL);
    if (ec_thinks != 7 || c->anim.fixed != 5 << 16) return 1;   /* held at its last, for the fade */

    g_EntityFreeListHead = saved_free, g_FieldActorListHead = saved_live, g_PlayerEntity = saved_player;
    g_CollisionDb = saved_collision;
    g_GameStateFlags = saved_flags, g_BattleEnemyEscapeFlag = 0;
    if (ec_failed) return 1;
    puts("Enemy control: a mod's controller claims an imported enemy, sees it and Aya, and fights through the service");
    return 0;
#endif
}
