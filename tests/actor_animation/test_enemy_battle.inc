/* --enemy-battle: a mod decides who fights a battle of imported enemies ("enemy_battle",
 * mods/pe_enemy_import/pe_enemy_battle_api.h). Its roster of two, with slots and places, opens the
 * battle; a clip is refused where it can't be added; one walks at its slot's pace; joiners fill the
 * game's seven enemy places; the list says where each is and whether it stands; its stats are set; the game's targets go in the mod's order and the player's pick is kept;
 * the roster's beaten enemy is told apart from the joiner. Needs test_enemy_control.inc's pack. */
#ifdef PE_MODS
#include "../mods/pe_enemy_import/pe_enemy_battle_api.h"

static int eb_slot_seen[PE_ENEMY_BATTLE_FOES];
static int eb_claim(void *user, int foe, const PeEnemyPack *pack) { (void)user, (void)foe, (void)pack; return 1; }
static int eb_think(void *user, int foe, const PeEnemyFoeView *v) {
    (void)user;
    if ((unsigned)foe < PE_ENEMY_BATTLE_FOES) eb_slot_seen[foe] = v->slot;
    return PE_CONTROL_OWN;                                 /* PE's rules: it walks at its pace */
}
static const PeEnemyController k_eb_watcher = {"watcher", NULL, eb_claim, eb_think, NULL};

static FieldActor *eb_actor(int n) {
    for (FieldActor *a = g_FieldActorListHead; a; a = a->next)
        if (a->type_id == 0xEE && !n--) return a;
    return NULL;
}
#define EB_FAIL(what) do { fprintf(stderr, "enemy battle: line %d: %s\n", __LINE__, what); return 1; } while (0)
#endif

static int native_enemy_battle(void) {
#ifndef PE_MODS
    puts("enemy battle: a build without mods has no imported enemies");
    return 77;
#else
    const char *root = "/tmp/pe-enemy-battle-test";
    char pack[512];
    snprintf(pack, sizeof pack, "%s/pe_enemies/tester", root);
    if (!SDL_CreateDirectory(pack) || !ec_pack(pack)) EB_FAIL("can't write the pack");
    {
        char settings[600];
        snprintf(settings, sizeof settings, "%s/pe_mods.ini", root);
        FILE *f = fopen(settings, "w");
        if (!f) return 1;
        fputs("Manage mods/All mods=1\nManage mods/Enemy import=1\n", f);
        fclose(f);
    }
    PeHookInit init = {0, "/tmp/pe-enemy-battle-test/parasite-eve.toml"};
    pe_host_init(&init);
    if (!pe_mod_is_running("pe_enemy_import")) { puts("enemy battle: pe_enemy_import isn't in this build"); return 77; }
    const PeEnemyBattleApi *bt = pe_service_get(PE_ENEMY_BATTLE, PE_ENEMY_BATTLE_VERSION);
    const PeEnemyControlApi *ctl = pe_service_get(PE_ENEMY_CONTROL, PE_ENEMY_CONTROL_VERSION);
    if (!bt || bt->struct_size != sizeof *bt || !ctl || ctl->add_controller(&k_eb_watcher)) EB_FAIL("no service");

    static FieldActor actors[10], aya;
    static Combatant ayc;
    static BattleAttributes attributes;
    FieldActor *saved_free = g_EntityFreeListHead, *saved_live = g_FieldActorListHead, *saved_player = g_PlayerEntity;
    static CollisionDatabase no_floors;
    CollisionDatabase *saved_collision = g_CollisionDb;
    g_CollisionDb = &no_floors;
    memset(actors, 0, sizeof actors);
    for (int i = 0; i < 9; i++) actors[i].next = &actors[i + 1];
    for (int i = 0; i < PE_ENEMY_BATTLE_FOES; i++) eb_slot_seen[i] = -2;
    memset(&aya, 0, sizeof aya);
    memset(&ayc, 0, sizeof ayc);
    ayc.curHP = 100, ayc.maxHP = 120, ayc.attributes = &attributes;
    aya.state = (FieldActorState *)&ayc;
    aya.pos_x = 1000 << 16, aya.pos_z = -500 << 16;
    g_EntityFreeListHead = &actors[0];
    g_FieldActorListHead = &aya;
    g_PlayerEntity = &aya;
    memset(g_BattleEnemySlots, 0, sizeof g_BattleEnemySlots);
    const u32 saved_flags = g_GameStateFlags;
    g_GameStateFlags = 0, g_BattleModeState = 0, g_BattleEnemyEscapeFlag = 1;

    /* ---- the roster ---- */
    if (bt->add("tester", 4, 1, 0, 0, 0) != -1) EB_FAIL("an add before begin_roster");
    if (bt->start_here(2) != -1) EB_FAIL("a battle here with no roster");
    if (bt->begin_roster(1) || bt->active()) EB_FAIL("begin_roster");
    if (bt->add("../tester", 4, 1, 0, 0, 0) != -1 || bt->add("missing", 4, 1, 0, 0, 0) != -1 || bt->add("", 4, 1, 0, 0, 0) != -1)
        EB_FAIL("a bad pack name was taken");
    if (bt->add("tester", 4, 1, 2000, 0, 0) != 0 || bt->add("tester", 9, 1, 0, -2000, 0) != 1) EB_FAIL("add");
    if (bt->set_pace(4, 12.5) || bt->set_pace(32, 1) != -1 || bt->set_pace(-1, 1) != -1 || bt->set_pace(4, -1) != -1)
        EB_FAIL("set_pace");
    /* (a clip from the import store: none here; pe_enemy_build_test covers the clip itself) */
    if (bt->add_clip(2, "test:enemy/tester/moves", 0, "busy") != -1 || bt->add_clip(-1, "test:enemy/tester/moves", 0, "busy") != -1 ||
        bt->add_clip(0, "test:enemy/missing/moves", 0, "busy") != -1 || bt->add_clip(0, "", 0, "busy") != -1 ||
        bt->add_clip(0, "test:enemy/tester/moves", 0, "") != -1)
        EB_FAIL("add_clip refusals");

    for (int i = 0; i < 12 && !eb_actor(1); i++) PE_HOOK(PE_HOOK_BATTLE_UPDATE, NULL);
    FieldActor *a0 = eb_actor(0), *a1 = eb_actor(1);
    if (!a0 || !a1 || !bt->active()) EB_FAIL("the roster didn't join");
    if (bt->begin_roster(1) != -1 || bt->add("tester", 1, 0, 0, 0, 0) != -1) EB_FAIL("a roster changed during the battle");
    if (bt->add_clip(0, "test:enemy/tester/moves", 0, "busy") != -1) EB_FAIL("a clip added during the battle");
    /* the actor list has the newest first: find each by where it stands */
    if (a0->pos_x < a1->pos_x) { FieldActor *t = a0; a0 = a1; a1 = t; }
    if (abs(a0->pos_x - (3000 << 16)) > 2 || abs(a0->pos_z - (-500 << 16)) > 2) EB_FAIL("roster 0 isn't where it was put");
    if (abs(a1->pos_x - (1000 << 16)) > 2 || abs(a1->pos_z - (-2500 << 16)) > 2) EB_FAIL("roster 1 isn't where it was put");

    PeEnemyBattleFoe foes[PE_ENEMY_BATTLE_FOES + 1];
    if (bt->foes(foes, 4) != 2 || foes[0].foe != 0 || foes[0].slot != 4 || foes[1].slot != 9 || foes[0].alive != 1 ||
        foes[1].alive != 1 || fabs(foes[0].x - 3000) > 0.01 || fabs(foes[1].z + 2500) > 0.01 || foes[0].winding_up)
        EB_FAIL("foes");
    if (bt->foes(foes, 1) != 1) EB_FAIL("foes past max");

    /* a frame of PE's rules: each walks to Aya, slot 4 at its own pace, slot 9 at its pack's (10) */
    PE_HOOK(PE_HOOK_BATTLE_UPDATE, NULL);
    if (eb_slot_seen[0] != 4 || eb_slot_seen[1] != 9) EB_FAIL("the controller's view has no slots");
    if (bt->foes(foes, 4) != 2 || fabs(foes[0].x - (3000 - 12.5)) > 0.05 || fabs(foes[1].z - (-2500 + 10)) > 0.05)
        EB_FAIL("paces");

    /* stats */
    EnemyCombatant *c0 = (EnemyCombatant *)a0->state;
    if (bt->set_stats(0, 500, 77) || c0->hpAlive != 500 || c0->hpAliveCap != 500 || c0->hpMirror != 77) EB_FAIL("set_stats");
    if (bt->set_stats(3, 5, 5) != -1 || bt->set_stats(0, 0, 5) != -1) EB_FAIL("set_stats refusals");

    /* a joiner */
    if (bt->join("../tester", 12, 1000, 1000) != -1) EB_FAIL("a bad join was taken");
    if (bt->join("tester", 12, 1000, 1000) != 2) EB_FAIL("join");
    FieldActor *a2 = NULL;
    for (FieldActor *a = g_FieldActorListHead; a; a = a->next)
        if (a->type_id == 0xEE && a != a0 && a != a1) a2 = a;
    if (!a2 || abs(a2->pos_z - (1000 << 16)) > 2) EB_FAIL("the joiner isn't where it was put");
    if (bt->foes(foes, 4) != 3 || foes[2].slot != 12 || foes[2].alive != 1) EB_FAIL("foes with the joiner");
    for (int slot = 13; slot < 13 + PE_ENEMY_BATTLE_FOES - 3; slot++)   /* the game's seven places fill */
        if (bt->join("tester", slot, 1000 + 300 * (slot - 12), 1000) != slot - 10) EB_FAIL("a joiner up to seven");
    if (bt->join("tester", 20, 0, 0) != -1) EB_FAIL("an eighth joined");
    if (bt->foes(foes, PE_ENEMY_BATTLE_FOES + 1) != PE_ENEMY_BATTLE_FOES || foes[6].slot != 16 || foes[6].alive != 1)
        EB_FAIL("foes with seven");

    /* the game's targets in the mod's order */
    memset(g_BattleTargetList, 0, sizeof g_BattleTargetList);
    g_BattleTargetList[0].actor = (BattleEntity *)a0;
    g_BattleTargetList[1].actor = (BattleEntity *)a1;
    g_BattleTargetList[2].actor = (BattleEntity *)a2;
    g_BattleTargetCount = 3, g_BattleTargetIndex = 1;
    const int first[] = {12, 4};
    bt->order_targets(first, 2);                           /* a new list: 12, 4, then 9; on the first */
    if (g_BattleTargetList[0].actor != (BattleEntity *)a2 || g_BattleTargetList[1].actor != (BattleEntity *)a0 ||
        g_BattleTargetList[2].actor != (BattleEntity *)a1 || g_BattleTargetIndex != 0) EB_FAIL("target order");
    g_BattleTargetIndex = 2;                               /* the player picks slot 9 */
    const int nine[] = {9};
    bt->order_targets(nine, 1);                            /* the same list: the pick is kept */
    if (g_BattleTargetList[0].actor != (BattleEntity *)a1 || g_BattleTargetIndex != 0) EB_FAIL("the pick wasn't kept");
    double tx, tz;
    if (bt->chosen_target(&tx, &tz) != -1) EB_FAIL("a target while no one picks");
    g_BattleModeState = 1;
    if (bt->chosen_target(&tx, &tz) || fabs(tx - a1->pos_x / 65536.0) > 0.01 || fabs(tz - a1->pos_z / 65536.0) > 0.01)
        EB_FAIL("chosen_target");
    g_BattleModeState = 0;
    g_BattleTargetCount = 0;

    /* roster 1 and the joiner are beaten: only the roster's counts */
    ((EnemyCombatant *)a1->state)->hpAlive = 0;
    ((EnemyCombatant *)a2->state)->hpAlive = 0;
    PE_HOOK(PE_HOOK_BATTLE_UPDATE, NULL);
    if (bt->defeated() != 2u) EB_FAIL("defeated");
    if (bt->foes(foes, 4) != 4 || foes[0].alive != 1 || foes[1].alive != -2 || foes[2].alive != -2 || foes[3].alive != 1)
        EB_FAIL("foes beaten");
    if (bt->set_stats(1, 50, 1) != -1) EB_FAIL("stats for a beaten enemy");

    g_EntityFreeListHead = saved_free, g_FieldActorListHead = saved_live, g_PlayerEntity = saved_player;
    g_CollisionDb = saved_collision;
    g_GameStateFlags = saved_flags, g_BattleEnemyEscapeFlag = 0;
    puts("Enemy battle: a mod's roster opens the battle where it says, at its paces; joiners, targets and the beaten through the service");
    return 0;
#endif
}
