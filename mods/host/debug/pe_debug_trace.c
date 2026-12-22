/* Debug-control trace commands. See docs/DEBUG_CONTROL.md. */
#include "../pe_file_io.h"
#include "pe_debug_internal.h"
#include <stdlib.h>
#include <string.h>
#include "pe_game.h"
#include "pe_mod_host.h"
#include "pe_hooks.h"
#include "pe1/battle_start.h"
#include "pe1/battle_runtime.h"
#include "pe1/game_state.h"
#include "pe1/inventory_state.h"

static int s_trace;
static unsigned s_attack_mask;

static int pe_ctl_trace_attack_windows(void *ctx, void *user) {
    unsigned active = 0;
    (void)ctx; (void)user;
    if (!s_trace || !(g_GameStateFlags & 2)) { s_attack_mask = 0; return 0; }
    for (unsigned i = 0; i < 7; i++) {
        const EnemyCombatant *e = &g_BattleEnemySlots[i].combatant;
        if (g_BattleEnemySlots[i].active && e->hpAlive > 0 && e->effect && e->effect->state == 1)
            active |= 1u << i;
    }
    if (active != s_attack_mask) {
        char path[1100];
        pe_debug_path(path, sizeof path, "battle.jsonl");
        FILE *f = pe_file_open(path, "a");
        if (f) {
            const unsigned opened = active & ~s_attack_mask;
            const FieldActor *p = g_PlayerEntity;
            fprintf(f, "{\"frame\":%u,\"battle_frame\":%d,\"event\":\"enemy_contact_windows\","
                    "\"mask\":%u,\"opened\":%u,\"closed\":%u,\"aya_pos\":[%d,%d],\"actors\":[",
                    pe_debug_frame(), g_BattleFrameCounter, active, opened, s_attack_mask & ~active,
                    p ? p->pos_x : 0, p ? p->pos_z : 0);
            int comma = 0;
            for (const FieldActor *a = g_FieldActorListHead; a && opened; a = a->next) {
                for (unsigned i = 0; i < 7; i++) {
                    if (!(opened & (1u << i)) || (const void *)a->state != &g_BattleEnemySlots[i].combatant)
                        continue;
                    fprintf(f, "%s{\"slot\":%u,\"type\":%u,\"sub\":%u,"
                            "\"action\":%u,\"position\":[%d,%d]}",
                            comma ? "," : "", i, a->type_id, a->sub_id, a->mode, a->pos_x, a->pos_z);
                    comma = 1;
                }
            }
            fputs("]}\n", f);
            fclose(f);
        }
        s_attack_mask = active;
    }
    return 0;
}

static int pe_ctl_trace_event(void *ctx, void *user) {
    char path[1100];
    FILE *f;
    int kind = (int)(intptr_t)user;
    static int hp_before;
    static BattleEntity *hit;
    if (!s_trace) return 0;
    if (kind == PE_HOOK_ENEMY_HIT) {
        hit = ctx;
        hp_before = hit && hit->core ? ((EnemyCombatant *)hit->core)->hp : 0;
        return 0;
    }
    pe_debug_path(path, sizeof path, "battle.jsonl");
    if (!(f = pe_file_open(path, "a"))) return 0;
    fprintf(f, "{\"frame\":%u,\"battle_frame\":%d,", pe_debug_frame(), g_BattleFrameCounter);
    if (kind == PE_HOOK_ENEMY_HIT_END && ctx == hit && hit && hit->core) {
        int hp = ((EnemyCombatant *)hit->core)->hp;
        EnemyCombatant *enemy = hit->core;
        unsigned reaction = (enemy->coreFlags >> 15) & 7;
        fprintf(f, "\"event\":\"enemy_hp_commit\",\"type\":%u,\"sub\":%u,\"before\":%d,\"after\":%d,\"loss\":%d,\"reaction\":%u,\"critical\":%s",
                ((FieldActor *)hit)->type_id, ((FieldActor *)hit)->sub_id, hp_before, hp, hp_before - hp,
                reaction, reaction == 3 && g_ActiveActor && !(g_ActiveActor->stateFlags & 0x180000) ? "true" : "false");
    } else if (kind == PE_HOOK_HP_LOSS) {
        PeHookHpLoss *q = ctx;
        /* Admission, not a commit: native callers can clamp or defer the loss. */
        fprintf(f, "\"event\":\"hp_loss_admitted\",\"before\":%d,\"loss\":%d,\"source\":%u",
                q->current_hp, *q->loss, q->source);
        for (unsigned i = 0; i < 7; i++) {
            if (q->attacker_combatant == &g_BattleEnemySlots[i].combatant) {
                fprintf(f, ",\"attacker_slot\":%u", i);
                break;
            }
        }
    } else if (kind == PE_HOOK_ACTION_MODE) {
        const PeHookActionMode *q = ctx;
        const FieldActor *actor = q->actor;
        fprintf(f, "\"event\":\"action_mode\",\"type\":%u,\"sub\":%u,\"mode\":%d",
                actor->type_id, actor->sub_id, q->mode);
    } else if (kind == PE_HOOK_ENEMY_AI_DECISION) {
        static const char *const decisions[] = {"defer", "return_to_approach", "waypoint", "range_fallback"};
        const PeHookEnemyAiDecision *q = ctx;
        const FieldActor *actor = q->actor;
        const BattleEntity *entity = (const BattleEntity *)actor;
        const unsigned decision = (unsigned)q->kind;
        fprintf(f, "\"event\":\"enemy_ai_decision\",\"decision\":\"%s\",\"room\":%d,"
                   "\"model\":%u,\"type\":%u,\"sub\":%u,\"word\":%u,\"x\":%d,\"z\":%d",
                decision < sizeof decisions / sizeof decisions[0] ? decisions[decision] : "unknown",
                pe_room_number(), entity->modelIndex, actor->type_id, actor->sub_id,
                q->decision_word, q->x, q->z);
    } else if (kind == PE_HOOK_MOVE_RESOLVED) {
        const PeHookMoveResolved *q = ctx;
        const FieldActor *a = q->actor;
        fprintf(f, "\"event\":\"move_resolved\",\"path\":\"%s\",\"type\":%u,\"sub\":%u,"
                "\"from\":[%d,%d],\"requested\":[%d,%d],\"resolved\":[%d,%d]",
                q->path, a->type_id, a->sub_id, q->from_x, q->from_z, q->requested_x, q->requested_z,
                q->resolved_x, q->resolved_z);
    } else if (kind == PE_HOOK_ENEMY_POWER) {
        const PeHookEnemyPower *q = ctx;
        const FieldActor *a = q->actor;
        const FieldActor *p = g_PlayerEntity;
        if (a && p)
            fprintf(f, "\"event\":\"enemy_power_prepared\",\"type\":%u,\"sub\":%u,"
                    "\"action\":%u,\"power\":%d,\"enemy_pos\":[%d,%d],\"aya_pos\":[%d,%d]",
                    a->type_id, a->sub_id, a->mode, q->power, a->pos_x, a->pos_z, p->pos_x, p->pos_z);
        else fputs("\"event\":\"enemy_power_prepared\"", f);
    } else if (kind == PE_HOOK_BATTLE_REWARDS) {
        PeHookRewards *q = ctx;
        int i;
        fprintf(f, "\"event\":\"rewards_offered\",\"exp\":%d,\"drops\":[", q->exp);
        for (i = 0; q->list && i < 10 && q->list[i].id; ++i)
            fprintf(f, "%s{\"id\":%d,\"extra\":%d}", i ? "," : "", q->list[i].id, q->list[i].extra);
        fputc(']', f);
    } else if (kind == PE_HOOK_STEAL_RESULT) {
        PeHookStealResult *q = ctx;
        fprintf(f, "\"event\":\"steal\",\"item\":%d,\"success\":%s", q->item, q->success ? "true" : "false");
    } else {
        fprintf(f, "\"event\":\"%s\"", kind == PE_HOOK_PLAYER_ACTION ? "player_action" : "spell");
    }
    fputs("}\n", f); fclose(f);
    return 0;
}

static void pe_ctl_trace_frame(void) {
    static unsigned bp, exp, level;
    static int was_battle, initialized;
    static int previous_hp;
    int active = !!(g_GameStateFlags & 2);
    Combatant *p = g_PlayerEntity ? (Combatant *)g_PlayerEntity->state : NULL;
    char path[1100];
    FILE *f;
    if (!s_trace) { initialized = 0; return; }
    if (initialized && active && was_battle && p && previous_hp != p->curHP) {
        pe_debug_path(path, sizeof path, "battle.jsonl");
        if ((f = pe_file_open(path, "a"))) {
            fprintf(f, "{\"frame\":%u,\"event\":\"player_hp_changed\",\"before\":%d,\"after\":%u}\n",
                    pe_debug_frame(), previous_hp, p->curHP);
            fclose(f);
        }
    }
    previous_hp = p ? p->curHP : 0;
    if (!initialized || active != was_battle || bp != g_AyaSaveState.bonus_points ||
        exp != g_AyaSaveState.total_exp || level != g_AyaSaveState.level) {
        pe_debug_path(path, sizeof path, "battle.jsonl");
        if ((f = pe_file_open(path, "a"))) {
            fprintf(f, "{\"frame\":%u,\"event\":\"resources\",\"battle\":%s,\"bp\":%u,\"exp\":%u,\"level\":%u}\n",
                    pe_debug_frame(), active ? "true" : "false", g_AyaSaveState.bonus_points,
                    g_AyaSaveState.total_exp, g_AyaSaveState.level + 1);
            fclose(f);
        }
        bp = g_AyaSaveState.bonus_points; exp = g_AyaSaveState.total_exp;
        level = g_AyaSaveState.level; was_battle = active; initialized = 1;
    }
}

static void pe_ctl_trace_on(const char *args) {
    (void)args;
    s_trace = 1;
    s_attack_mask = 0;
    pe_debug_reply("ok %s %s", "trace", "on");
}
static void pe_ctl_trace_off(const char *args) {
    (void)args;
    s_trace = 0;
    pe_debug_reply("ok %s %s", "trace", "off");
}
static void pe_ctl_trace_install(void) {
    static const int events[] = {PE_HOOK_ENEMY_HIT, PE_HOOK_ENEMY_HIT_END, PE_HOOK_HP_LOSS,
        PE_HOOK_BATTLE_REWARDS, PE_HOOK_STEAL_RESULT, PE_HOOK_PLAYER_ACTION, PE_HOOK_SPELL,
        PE_HOOK_MOVE_RESOLVED, PE_HOOK_ENEMY_POWER, PE_HOOK_ACTION_MODE, PE_HOOK_ENEMY_AI_DECISION};
    unsigned i;
    for (i = 0; i < sizeof events / sizeof *events; ++i)
        pe_hook_add(events[i], pe_ctl_trace_event, (void *)(intptr_t)events[i], 10000, "host");
    pe_hook_add(PE_HOOK_BATTLE_UPDATE, pe_ctl_trace_attack_windows, NULL, 10000, "host");
}

static const PeDebugCommand s_commands[] = {
    {"trace on", PE_DEBUG_EXACT, pe_ctl_trace_on},
    {"trace off", PE_DEBUG_EXACT, pe_ctl_trace_off},
};

const PeDebugModule pe_debug_trace_module = {
    "trace", s_commands, sizeof s_commands / sizeof *s_commands, pe_ctl_trace_install, pe_ctl_trace_frame
};
