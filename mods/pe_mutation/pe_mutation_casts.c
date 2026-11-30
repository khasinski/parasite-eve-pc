#include <math.h>
#include <stddef.h>
#include <string.h>

#include "pe_mutation.h"
#include "pe_mod_host.h"
#include "pe1/battle_runtime.h"
#include "pe1/battle_start.h"
#include "pe1/player_entity.h"
#include "pe1/psyq_gpu.h"
#include "pe1/render_packets.h"
#include "pe1/render_prim.h"

/* Data-driven Active Enemy Cast catalog (V1: Mitochondrial Lance, Resonant Guard,
 * and Chrysler EX Forked Lance). Zero native AI edits, zero PS1 RNG pollution,
 * strictly pause-safe (g_BattleModeState == 0), max 1 active cast per battle. */
typedef struct PeMutCastDef {
    PeMutCastKind kind;
    const char *name;
    int windup_frames;
    int active_frames;
    int recovery_frames;
    int cooldown_frames;
    double length_u;
    double half_width_u;
    int aya_dmg_pct;
    int guard_reduction_pct;
    int fracture_frames;
    int fracture_bonus_pct;
} PeMutCastDef;

static const PeMutCastDef s_cast_defs[PE_MUT_CAST_COUNT] = {
    [PE_MUT_CAST_NONE] = {
        .kind = PE_MUT_CAST_NONE,
        .name = "None",
    },
    [PE_MUT_CAST_MITO_LANCE] = {
        .kind = PE_MUT_CAST_MITO_LANCE,
        .name = "Mitochondrial Lance",
        .windup_frames = 50,
        .active_frames = 14,
        .recovery_frames = 45,
        .cooldown_frames = 180,
        .length_u = 950.0,
        .half_width_u = 135.0,
        .aya_dmg_pct = 8,
        .guard_reduction_pct = 0,
        .fracture_frames = 120,
        .fracture_bonus_pct = 25,
    },
    [PE_MUT_CAST_RESONANT_GUARD] = {
        .kind = PE_MUT_CAST_RESONANT_GUARD,
        .name = "Resonant Guard",
        .windup_frames = 55,
        .active_frames = 150,
        .recovery_frames = 0,
        .cooldown_frames = 210,
        .length_u = 0.0,
        .half_width_u = 0.0,
        .aya_dmg_pct = 0,
        .guard_reduction_pct = 25,
        .fracture_frames = 120,
        .fracture_bonus_pct = 25,
    },
    [PE_MUT_CAST_FORKED_LANCE] = {
        .kind = PE_MUT_CAST_FORKED_LANCE,
        .name = "Forked Lance",
        .windup_frames = 54,
        .active_frames = 14,
        .recovery_frames = 45,
        .cooldown_frames = 195,
        .length_u = 950.0,
        .half_width_u = 115.0,
        .aya_dmg_pct = 8,
        .guard_reduction_pct = 0,
        .fracture_frames = 120,
        .fracture_bonus_pct = 25,
    },
    [PE_MUT_CAST_INWARD_BLOOM] = {
        .kind = PE_MUT_CAST_INWARD_BLOOM,
        .name = "Inward Bloom",
        .windup_frames = 50,
        .active_frames = 16,           /* Beat 0 outer pulse; Beat 1 inner warn+pulse follows */
        .recovery_frames = 45,
        .cooldown_frames = 200,
        .length_u = 420.0,             /* outer ring radius */
        .half_width_u = 230.0,         /* inner/outer split boundary */
        .aya_dmg_pct = 8,
        .guard_reduction_pct = 0,
        .fracture_frames = 120,
        .fracture_bonus_pct = 25,
    },
};

#define PE_INWARD_BEAT2_WARN 34
#define PE_INWARD_BEAT2_ACTIVE 14

/* +-24 degree branch vectors for Forked Lance (leaves a clean safe center strip). */
#define PE_FORK_COS 0.9135454576
#define PE_FORK_SIN 0.4067366431
#define PE_CAST_INITIAL_GRACE_FRAMES 60

static const PeMutCastDef *cast_def(PeMutCastKind kind)
{
    if (kind < 0 || kind >= PE_MUT_CAST_COUNT)
        return &s_cast_defs[PE_MUT_CAST_NONE];
    return &s_cast_defs[kind];
}

const char *pe_mut_cast_name(PeMutCastKind kind)
{
    return cast_def(kind)->name;
}

static int slot_is_alive(int slot_idx)
{
    if (slot_idx < 0 || slot_idx >= PE_MUT_MAX_SLOTS)
        return 0;
    const BattleEnemySlot *slot = &g_BattleEnemySlots[slot_idx];
    return slot->active && slot->combatant.hpAlive > 0;
}

static int find_guard_ally(int caster_slot)
{
    int best = -1;
    int best_hp = -1;
    for (int i = 0; i < PE_MUT_MAX_SLOTS; ++i) {
        if (i == caster_slot || !slot_is_alive(i))
            continue;
        const int hp = g_BattleEnemySlots[i].combatant.hpAlive;
        if (hp > best_hp) {
            best_hp = hp;
            best = i;
        }
    }
    return best;
}

static void rotate_dir(double dx, double dz, double c, double s, double *ox, double *oz)
{
    *ox = dx * c - dz * s;
    *oz = dx * s + dz * c;
}

static int point_in_lane(double px, double pz, double ox, double oz,
                         double dx, double dz, double length_u, double half_width_u)
{
    const double rx = px - ox;
    const double rz = pz - oz;
    const double along = rx * dx + rz * dz;
    if (along < -40.0 || along > length_u)
        return 0;
    const double perp = fabs(-rx * dz + rz * dx);
    return perp <= half_width_u;
}

static void cancel_cast(PeMutBattleState *battle, int slot_idx, int enter_cooldown)
{
    PeMutSlotState *st = &battle->slots[slot_idx];
    const PeMutCastDef *def = cast_def(st->cast.kind);
    if (battle->cast_active_slot == slot_idx)
        battle->cast_active_slot = -1;
    st->cast.ally_slot = -1;
    st->cast.hit_applied = 0;
    if (enter_cooldown && def->cooldown_frames > 0) {
        st->cast.phase = PE_MUT_CAST_COOLDOWN;
        st->cast.timer = def->cooldown_frames;
        st->cast.max_timer = def->cooldown_frames;
    } else {
        st->cast.phase = PE_MUT_CAST_READY;
        st->cast.timer = 0;
        st->cast.max_timer = 0;
    }
}

void pe_mut_casts_assign(PeMutBattleState *battle, int slot_idx, PeMutCastKind kind)
{
    if (!battle || slot_idx < 0 || slot_idx >= PE_MUT_MAX_SLOTS || kind == PE_MUT_CAST_NONE)
        return;
    PeMutSlotState *st = &battle->slots[slot_idx];
    /* Guardrail: never stack a damaging cast on a Volatile Rupture slot. */
    if ((kind == PE_MUT_CAST_MITO_LANCE || kind == PE_MUT_CAST_FORKED_LANCE ||
         kind == PE_MUT_CAST_INWARD_BLOOM) &&
        pe_mut_slot_has_trait(st, PE_MUT_VOLATILE_RUPTURE))
        return;

    memset(&st->cast, 0, sizeof st->cast);
    st->cast.kind = kind;
    st->cast.phase = PE_MUT_CAST_READY;
    st->cast.ally_slot = -1;
    pe_mut_codex_record_cast(kind);
    pe_log("mutation", "cast_assign room=%d slot=%d cast=%s",
           battle->room, slot_idx, cast_def(kind)->name);
}

static int try_start_cast(PeMutBattleState *battle, int slot_idx)
{
    if (battle->cast_active_slot >= 0 || battle->battle_ticks < PE_CAST_INITIAL_GRACE_FRAMES)
        return 0;
    if (!g_PlayerEntity || g_PlayerEntity->mode < 4)
        return 0; /* Never start a cast while Aya is in hit-stun. */

    PeMutSlotState *st = &battle->slots[slot_idx];
    if (st->cast.kind == PE_MUT_CAST_NONE || st->cast.phase != PE_MUT_CAST_READY)
        return 0;
    if (!slot_is_alive(slot_idx))
        return 0;

    const FieldActor *caster = pe_mut_find_actor_for_slot(slot_idx);
    if (!caster)
        return 0;

    const PeMutCastDef *def = cast_def(st->cast.kind);

    if (st->cast.kind == PE_MUT_CAST_RESONANT_GUARD) {
        const int ally = find_guard_ally(slot_idx);
        if (ally < 0)
            return 0;
        st->cast.ally_slot = ally;
        st->cast.phase = PE_MUT_CAST_WINDUP;
        st->cast.timer = def->windup_frames;
        st->cast.max_timer = def->windup_frames;
        st->cast.beat = 0;
        st->cast.hit_applied = 0;
        battle->cast_active_slot = slot_idx;
        pe_mut_play_sfx(PE_MUT_SFX_WINDUP);
        pe_log("mutation", "cast_windup room=%d slot=%d cast=%s ally=%d frames=%d",
               battle->room, slot_idx, def->name, ally, def->windup_frames);
        return 1;
    }

    if (st->cast.kind == PE_MUT_CAST_INWARD_BLOOM) {
        const double cx = (double)(caster->pos_x >> 16);
        const double cz = (double)(caster->pos_z >> 16);
        const double ax = (double)(g_PlayerEntity->pos_x >> 16);
        const double az = (double)(g_PlayerEntity->pos_z >> 16);
        const double dist = sqrt((ax - cx) * (ax - cx) + (az - cz) * (az - cz));
        if (dist > def->length_u + 260.0)
            return 0;
        st->cast.origin_x = caster->pos_x;
        st->cast.origin_y = caster->pos_y;
        st->cast.origin_z = caster->pos_z;
        st->cast.length_u = def->length_u;
        st->cast.half_width_u = def->half_width_u;
        st->cast.ally_slot = -1;
        st->cast.beat = 0;
        st->cast.hit_applied = 0;
        st->cast.phase = PE_MUT_CAST_WINDUP;
        st->cast.timer = def->windup_frames;
        st->cast.max_timer = def->windup_frames;
        battle->cast_active_slot = slot_idx;
        pe_mut_play_sfx(PE_MUT_SFX_WINDUP);
        pe_log("mutation", "cast_windup room=%d slot=%d cast=%s dist=%.0f frames=%d",
               battle->room, slot_idx, def->name, dist, def->windup_frames);
        return 1;
    }

    /* Mitochondrial Lance / Forked Lance: lock ground origin & aim at windup onset. */
    const double cx = (double)(caster->pos_x >> 16);
    const double cz = (double)(caster->pos_z >> 16);
    const double ax = (double)(g_PlayerEntity->pos_x >> 16);
    const double az = (double)(g_PlayerEntity->pos_z >> 16);
    const double vx = ax - cx;
    const double vz = az - cz;
    const double dist = sqrt(vx * vx + vz * vz);
    if (dist < 40.0 || dist > def->length_u + 250.0)
        return 0;

    st->cast.origin_x = caster->pos_x;
    st->cast.origin_y = caster->pos_y;
    st->cast.origin_z = caster->pos_z;
    st->cast.dir_x = vx / dist;
    st->cast.dir_z = vz / dist;
    st->cast.length_u = def->length_u;
    st->cast.half_width_u = def->half_width_u;
    st->cast.ally_slot = -1;
    st->cast.beat = 0;
    st->cast.hit_applied = 0;
    st->cast.phase = PE_MUT_CAST_WINDUP;
    st->cast.timer = def->windup_frames;
    st->cast.max_timer = def->windup_frames;
    battle->cast_active_slot = slot_idx;
    pe_mut_play_sfx(PE_MUT_SFX_WINDUP);

    pe_log("mutation", "cast_windup room=%d slot=%d cast=%s dist=%.0f frames=%d",
           battle->room, slot_idx, def->name, dist, def->windup_frames);
    return 1;
}

static void resolve_lane_hit(PeMutBattleState *battle, int slot_idx)
{
    PeMutSlotState *st = &battle->slots[slot_idx];
    if (st->cast.hit_applied || !g_PlayerEntity)
        return;
    st->cast.hit_applied = 1;

    const PeMutCastDef *def = cast_def(st->cast.kind);
    const double ox = (double)(st->cast.origin_x >> 16);
    const double oz = (double)(st->cast.origin_z >> 16);
    const double ax = (double)(g_PlayerEntity->pos_x >> 16);
    const double az = (double)(g_PlayerEntity->pos_z >> 16);

    int hit = 0;
    if (st->cast.kind == PE_MUT_CAST_FORKED_LANCE) {
        double lx, lz, rx, rz;
        rotate_dir(st->cast.dir_x, st->cast.dir_z, PE_FORK_COS, PE_FORK_SIN, &lx, &lz);
        rotate_dir(st->cast.dir_x, st->cast.dir_z, PE_FORK_COS, -PE_FORK_SIN, &rx, &rz);
        hit = point_in_lane(ax, az, ox, oz, lx, lz, st->cast.length_u, st->cast.half_width_u) ||
              point_in_lane(ax, az, ox, oz, rx, rz, st->cast.length_u, st->cast.half_width_u);
    } else {
        hit = point_in_lane(ax, az, ox, oz, st->cast.dir_x, st->cast.dir_z,
                            st->cast.length_u, st->cast.half_width_u);
    }

    pe_mut_play_sfx(PE_MUT_SFX_RELEASE);
    pe_log("mutation", "cast_release room=%d slot=%d cast=%s hit=%d",
           battle->room, slot_idx, def->name, hit);
    if (hit)
        pe_mut_apply_aya_damage(def->aya_dmg_pct, def->name);
}

static void resolve_bloom_beat(PeMutBattleState *battle, int slot_idx, int beat)
{
    PeMutSlotState *st = &battle->slots[slot_idx];
    if (!g_PlayerEntity)
        return;
    const PeMutCastDef *def = cast_def(st->cast.kind);
    const double ox = (double)(st->cast.origin_x >> 16);
    const double oz = (double)(st->cast.origin_z >> 16);
    const double ax = (double)(g_PlayerEntity->pos_x >> 16);
    const double az = (double)(g_PlayerEntity->pos_z >> 16);
    const double dist = sqrt((ax - ox) * (ax - ox) + (az - oz) * (az - oz));

    const double r_min = (beat == 0) ? st->cast.half_width_u : 0.0;
    const double r_max = (beat == 0) ? st->cast.length_u : st->cast.half_width_u;
    const int in_ring = (dist >= r_min && dist <= r_max);
    const int hit = in_ring && !st->cast.hit_applied;

    pe_mut_play_sfx(PE_MUT_SFX_RELEASE);
    pe_log("mutation", "cast_release room=%d slot=%d cast=%s beat=%d hit=%d",
           battle->room, slot_idx, def->name, beat, hit);
    if (hit) {
        st->cast.hit_applied = 1;
        pe_mut_apply_aya_damage(def->aya_dmg_pct, def->name);
    }
}

void pe_mut_casts_update(PeMutBattleState *battle)
{
    if (!battle || !battle->active)
        return;

    battle->battle_ticks++;

    for (int i = 0; i < PE_MUT_MAX_SLOTS; ++i) {
        PeMutSlotState *st = &battle->slots[i];
        if (st->fracture_frames > 0)
            st->fracture_frames--;

        if (!g_pe_mut_active_casts || st->cast.kind == PE_MUT_CAST_NONE)
            continue;

        if (!slot_is_alive(i)) {
            if (st->cast.phase != PE_MUT_CAST_READY)
                cancel_cast(battle, i, 0);
            continue;
        }

        const PeMutCastDef *def = cast_def(st->cast.kind);

        switch (st->cast.phase) {
        case PE_MUT_CAST_READY:
            try_start_cast(battle, i);
            break;

        case PE_MUT_CAST_WINDUP:
            if (st->cast.kind == PE_MUT_CAST_RESONANT_GUARD && !slot_is_alive(st->cast.ally_slot)) {
                cancel_cast(battle, i, 1);
                break;
            }
            if (--st->cast.timer <= 0) {
                st->cast.phase = PE_MUT_CAST_ACTIVE;
                st->cast.timer = def->active_frames;
                st->cast.max_timer = def->active_frames;
                if (st->cast.kind == PE_MUT_CAST_MITO_LANCE ||
                    st->cast.kind == PE_MUT_CAST_FORKED_LANCE) {
                    resolve_lane_hit(battle, i);
                } else if (st->cast.kind == PE_MUT_CAST_INWARD_BLOOM) {
                    resolve_bloom_beat(battle, i, 0);
                } else if (st->cast.kind == PE_MUT_CAST_RESONANT_GUARD) {
                    pe_log("mutation", "cast_guard_active room=%d slot=%d ally=%d frames=%d",
                           battle->room, i, st->cast.ally_slot, def->active_frames);
                }
            }
            break;

        case PE_MUT_CAST_ACTIVE:
            if (st->cast.kind == PE_MUT_CAST_RESONANT_GUARD && !slot_is_alive(st->cast.ally_slot)) {
                cancel_cast(battle, i, 1);
                break;
            }
            if (st->cast.kind == PE_MUT_CAST_INWARD_BLOOM && st->cast.beat == 1 &&
                st->cast.timer == PE_INWARD_BEAT2_ACTIVE) {
                resolve_bloom_beat(battle, i, 1);
            }
            if (--st->cast.timer <= 0) {
                if (st->cast.kind == PE_MUT_CAST_INWARD_BLOOM && st->cast.beat == 0) {
                    st->cast.beat = 1;
                    st->cast.timer = PE_INWARD_BEAT2_WARN + PE_INWARD_BEAT2_ACTIVE;
                    st->cast.max_timer = st->cast.timer;
                    break;
                }
                if (battle->cast_active_slot == i)
                    battle->cast_active_slot = -1;
                if (def->recovery_frames > 0) {
                    st->cast.phase = PE_MUT_CAST_RECOVERY;
                    st->cast.timer = def->recovery_frames;
                    st->cast.max_timer = def->recovery_frames;
                } else {
                    st->cast.phase = PE_MUT_CAST_COOLDOWN;
                    st->cast.timer = def->cooldown_frames;
                    st->cast.max_timer = def->cooldown_frames;
                    st->cast.ally_slot = -1;
                }
            }
            break;

        case PE_MUT_CAST_RECOVERY:
            if (--st->cast.timer <= 0) {
                st->cast.phase = PE_MUT_CAST_COOLDOWN;
                st->cast.timer = def->cooldown_frames;
                st->cast.max_timer = def->cooldown_frames;
            }
            break;

        case PE_MUT_CAST_COOLDOWN:
            if (--st->cast.timer <= 0) {
                st->cast.phase = PE_MUT_CAST_READY;
                st->cast.timer = 0;
                st->cast.max_timer = 0;
            }
            break;
        }
    }
}

void pe_mut_casts_on_enemy_damage(PeMutBattleState *battle, int slot_idx,
                                  int *damage, int ordinary)
{
    if (!battle || !battle->active || !damage || *damage <= 0 ||
        slot_idx < 0 || slot_idx >= PE_MUT_MAX_SLOTS)
        return;

    PeMutSlotState *st = &battle->slots[slot_idx];

    /* 1. Resonant Guard ward: if another live enemy is actively guarding this slot,
     * reduce incoming damage by 25% (encouraging shooting the caster to snap the tether). */
    if (g_pe_mut_active_casts) {
        for (int i = 0; i < PE_MUT_MAX_SLOTS; ++i) {
            if (i == slot_idx || !slot_is_alive(i))
                continue;
            const PeMutSlotState *caster = &battle->slots[i];
            if (caster->cast.kind == PE_MUT_CAST_RESONANT_GUARD &&
                caster->cast.phase == PE_MUT_CAST_ACTIVE &&
                caster->cast.ally_slot == slot_idx) {
                const int red = cast_def(PE_MUT_CAST_RESONANT_GUARD)->guard_reduction_pct;
                int reduced = (*damage * (100 - red)) / 100;
                if (reduced < 1)
                    reduced = 1;
                *damage = reduced;
                break;
            }
        }
    }

    /* 2. Consume Fracture counter-opening (+25% bonus hit). */
    if (st->fracture_frames > 0 && ordinary) {
        int bonus = (*damage * 25) / 100;
        if (bonus < 1)
            bonus = 1;
        *damage += bonus;
        st->fracture_frames = 0;
        st->flash_frames = 20;
        st->flash_r = 120; st->flash_g = 245; st->flash_b = 255;
        pe_mut_play_sfx(PE_MUT_SFX_SHATTER);
        pe_log("mutation", "cast_fracture_consume room=%d slot=%d bonus=%d total=%d",
               battle->room, slot_idx, bonus, *damage);
        pe_toast("Fracture Hit! +25%");
    }

    /* 3. Interrupt active cast during WINDUP (or Resonant Guard during ACTIVE). */
    if (!g_pe_mut_active_casts || st->cast.kind == PE_MUT_CAST_NONE)
        return;

    const int can_interrupt =
        st->cast.phase == PE_MUT_CAST_WINDUP ||
        (st->cast.kind == PE_MUT_CAST_RESONANT_GUARD && st->cast.phase == PE_MUT_CAST_ACTIVE);

    if (can_interrupt) {
        const PeMutCastKind kind = st->cast.kind;
        const PeMutCastDef *def = cast_def(kind);
        const int ally = st->cast.ally_slot;
        cancel_cast(battle, slot_idx, 1);
        pe_mut_play_sfx(PE_MUT_SFX_SHATTER);

        if (kind == PE_MUT_CAST_RESONANT_GUARD && ally >= 0 && slot_is_alive(ally)) {
            PeMutSlotState *ally_st = &battle->slots[ally];
            ally_st->fracture_frames = def->fracture_frames;
            ally_st->flash_frames = 24;
            ally_st->flash_r = 120; ally_st->flash_g = 245; ally_st->flash_b = 255;
            pe_log("mutation", "cast_interrupt room=%d slot=%d cast=%s shared_fracture_ally=%d",
                   battle->room, slot_idx, def->name, ally);
            pe_toast("Guard Broken! Ally Fractured!");
        } else {
            st->fracture_frames = def->fracture_frames;
            st->flash_frames = 24;
            st->flash_r = 120; st->flash_g = 245; st->flash_b = 255;
            pe_log("mutation", "cast_interrupt room=%d slot=%d cast=%s fracture=%d",
                   battle->room, slot_idx, def->name, def->fracture_frames);
            pe_toast("Cast Interrupted! Fractured!");
        }
    }
}

/* ---------------- 3D Projected PS1 Additive Bio-Energy VFX ---------------- */

#define PE_VFX_PI 3.14159265358979323846
#define PE_VFX_RING_SEGS 12
#define PE_VFX_MAX_QUADS 40

static short clamp_coord(double v, short lo, short hi)
{
    if (v < (double)lo) return lo;
    if (v > (double)hi) return hi;
    return (short)(v + (v >= 0.0 ? 0.5 : -0.5));
}

static unsigned char clamp_u8(int v)
{
    if (v < 0) return 0;
    if (v > 255) return 255;
    return (unsigned char)v;
}

/* Emit one semi-transparent Gouraud quad with per-vertex RGB (under PS1 abr=1
 * additive blending, RGB(0,0,0) is completely transparent for smooth feathered glow). */
static void emit_g4_screen(RenderNativeTag *ot, RenderGouraudQuad *quad,
                           double sx0, double sy0, u8 r0, u8 g0, u8 b0,
                           double sx1, double sy1, u8 r1, u8 g1, u8 b1,
                           double sx2, double sy2, u8 r2, u8 g2, u8 b2,
                           double sx3, double sy3, u8 r3, u8 g3, u8 b3)
{
    SetPolyG4(quad);
    quad->code |= 2; /* PS1 semi-transparent flag */
    quad->r0 = r0; quad->g0 = g0; quad->b0 = b0;
    quad->r1 = r1; quad->g1 = g1; quad->b1 = b1;
    quad->r2 = r2; quad->g2 = g2; quad->b2 = b2;
    quad->r3 = r3; quad->g3 = g3; quad->b3 = b3;
    quad->x0 = clamp_coord(sx0, -64, 384); quad->y0 = clamp_coord(sy0, -32, 272);
    quad->x1 = clamp_coord(sx1, -64, 384); quad->y1 = clamp_coord(sy1, -32, 272);
    quad->x2 = clamp_coord(sx2, -64, 384); quad->y2 = clamp_coord(sy2, -32, 272);
    quad->x3 = clamp_coord(sx3, -64, 384); quad->y3 = clamp_coord(sy3, -32, 272);
    AddPrim(ot, quad);
}

static int emit_world_strip(RenderNativeTag *ot, RenderGouraudQuad *quad,
                            int ox, int oy, int oz, double dx, double dz,
                            double start_u, double end_u,
                            double near_l, double near_r, double far_l, double far_r,
                            u8 rl0, u8 gl0, u8 bl0, u8 rr0, u8 gr0, u8 br0,
                            u8 rl1, u8 gl1, u8 bl1, u8 rr1, u8 gr1, u8 br1)
{
    const double px = -dz;
    const double pz = dx;
    const int x0 = ox + (int)((dx * start_u + px * near_l) * 65536.0);
    const int z0 = oz + (int)((dz * start_u + pz * near_l) * 65536.0);
    const int x1 = ox + (int)((dx * start_u + px * near_r) * 65536.0);
    const int z1 = oz + (int)((dz * start_u + pz * near_r) * 65536.0);
    const int x2 = ox + (int)((dx * end_u   + px * far_l)  * 65536.0);
    const int z2 = oz + (int)((dz * end_u   + pz * far_l)  * 65536.0);
    const int x3 = ox + (int)((dx * end_u   + px * far_r)  * 65536.0);
    const int z3 = oz + (int)((dz * end_u   + pz * far_r)  * 65536.0);

    double sx0, sy0, sx1, sy1, sx2, sy2, sx3, sy3;
    if (!pe_mut_project_world_point(x0, oy, z0, &sx0, &sy0) ||
        !pe_mut_project_world_point(x1, oy, z1, &sx1, &sy1) ||
        !pe_mut_project_world_point(x2, oy, z2, &sx2, &sy2) ||
        !pe_mut_project_world_point(x3, oy, z3, &sx3, &sy3))
        return 0;

    emit_g4_screen(ot, quad,
                   sx0, sy0, rl0, gl0, bl0,
                   sx1, sy1, rr0, gr0, br0,
                   sx2, sy2, rl1, gl1, bl1,
                   sx3, sy3, rr1, gr1, br1);
    return 1;
}

/* 3D projected feathered additive floor ring (inner bright rim -> outer 0,0,0 glow). */
static int draw_floor_ring(RenderNativeTag *ot, RenderGouraudQuad *pool, int *pool_idx,
                           int cx, int cy, int cz, double r_inner, double r_outer,
                           u8 ri, u8 gi, u8 bi, u8 ro, u8 go, u8 bo)
{
    int drew = 0;
    const double spin = (double)(g_BattleFrameCounter & 255) * (PE_VFX_PI / 128.0);
    for (int s = 0; s < PE_VFX_RING_SEGS && *pool_idx < PE_VFX_MAX_QUADS; ++s) {
        const double a0 = spin + (2.0 * PE_VFX_PI * (double)s) / (double)PE_VFX_RING_SEGS;
        const double a1 = spin + (2.0 * PE_VFX_PI * (double)(s + 1)) / (double)PE_VFX_RING_SEGS;
        const double c0 = cos(a0), s0 = sin(a0);
        const double c1 = cos(a1), s1 = sin(a1);

        double ix0, iy0, ox0, oy0, ix1, iy1, ox1, oy1;
        if (!pe_mut_project_world_point(cx + (int)(c0 * r_inner * 65536.0), cy,
                                        cz + (int)(s0 * r_inner * 65536.0), &ix0, &iy0) ||
            !pe_mut_project_world_point(cx + (int)(c0 * r_outer * 65536.0), cy,
                                        cz + (int)(s0 * r_outer * 65536.0), &ox0, &oy0) ||
            !pe_mut_project_world_point(cx + (int)(c1 * r_inner * 65536.0), cy,
                                        cz + (int)(s1 * r_inner * 65536.0), &ix1, &iy1) ||
            !pe_mut_project_world_point(cx + (int)(c1 * r_outer * 65536.0), cy,
                                        cz + (int)(s1 * r_outer * 65536.0), &ox1, &oy1))
            continue;

        emit_g4_screen(ot, &pool[(*pool_idx)++],
                       ix0, iy0, ri, gi, bi,
                       ox0, oy0, ro, go, bo,
                       ix1, iy1, ri, gi, bi,
                       ox1, oy1, ro, go, bo);
        drew = 1;
    }
    return drew;
}

/* Feathered 4-strip additive PS1 plasma lane (soft outer aura + glowing spearhead core). */
static int draw_feathered_lane(RenderNativeTag *ot, RenderGouraudQuad *pool, int *pool_idx,
                               int ox, int oy, int oz, double dx, double dz,
                               double length_u, double half_w_u, double progress, int is_active)
{
    int drew = 0;
    const double pulse = 0.84 + 0.16 * sin((double)g_BattleFrameCounter * 0.35);
    const double core_w = half_w_u * (is_active ? 0.42 : 0.28);
    const double tip_w = half_w_u * 0.72;
    const double tip_core = core_w * 0.45;

    const u8 mr0 = clamp_u8((int)((is_active ? 225 : 135) * pulse));
    const u8 mg0 = clamp_u8((int)((is_active ? 120 : 42)  * pulse));
    const u8 mb0 = clamp_u8((int)((is_active ? 55  : 18)  * pulse));
    const u8 mr1 = clamp_u8((int)((is_active ? 160 : 80)  * pulse));
    const u8 mg1 = clamp_u8((int)((is_active ? 65  : 20)  * pulse));
    const u8 mb1 = clamp_u8((int)((is_active ? 28  : 10)  * pulse));

    /* Left feathered glow wing: outer 0,0,0 -> inner warm crimson-amber */
    if (*pool_idx < PE_VFX_MAX_QUADS) {
        drew |= emit_world_strip(ot, &pool[(*pool_idx)++], ox, oy, oz, dx, dz,
                                 0.0, length_u, -half_w_u, -core_w, -tip_w, -tip_core,
                                 0, 0, 0, mr0, mg0, mb0,
                                 0, 0, 0, mr1, mg1, mb1);
    }
    /* Right feathered glow wing: inner warm crimson-amber -> outer 0,0,0 */
    if (*pool_idx < PE_VFX_MAX_QUADS) {
        drew |= emit_world_strip(ot, &pool[(*pool_idx)++], ox, oy, oz, dx, dz,
                                 0.0, length_u, core_w, half_w_u, tip_core, tip_w,
                                 mr0, mg0, mb0, 0, 0, 0,
                                 mr1, mg1, mb1, 0, 0, 0);
    }
    /* Center base aura connecting the two wings seamlessly */
    if (*pool_idx < PE_VFX_MAX_QUADS) {
        drew |= emit_world_strip(ot, &pool[(*pool_idx)++], ox, oy, oz, dx, dz,
                                 0.0, length_u, -core_w, core_w, -tip_core, tip_core,
                                 mr0, mg0, mb0, mr0, mg0, mb0,
                                 mr1, mg1, mb1, mr1, mg1, mb1);
    }
    /* Sweeping incandescent inner core (tapered energy spearhead) */
    if (progress > 0.04 && *pool_idx + 2 <= PE_VFX_MAX_QUADS) {
        const double sweep_len = length_u * progress;
        const double cw = core_w * (is_active ? 1.15 : 0.85);
        const u8 cr0 = clamp_u8((int)((is_active ? 255 : 230) * pulse));
        const u8 cg0 = clamp_u8((int)((is_active ? 240 : 175) * pulse));
        const u8 cb0 = clamp_u8((int)((is_active ? 190 : 85)  * pulse));
        const u8 cr1 = clamp_u8((int)((is_active ? 245 : 195) * pulse));
        const u8 cg1 = clamp_u8((int)((is_active ? 165 : 85)  * pulse));
        const u8 cb1 = clamp_u8((int)((is_active ? 80  : 24)  * pulse));

        drew |= emit_world_strip(ot, &pool[(*pool_idx)++], ox, oy, oz, dx, dz,
                                 0.0, sweep_len, -cw, 0.0, -cw * 0.25, 0.0,
                                 0, 0, 0, cr0, cg0, cb0,
                                 0, 0, 0, cr1, cg1, cb1);
        drew |= emit_world_strip(ot, &pool[(*pool_idx)++], ox, oy, oz, dx, dz,
                                 0.0, sweep_len, 0.0, cw, 0.0, cw * 0.25,
                                 cr0, cg0, cb0, 0, 0, 0,
                                 cr1, cg1, cb1, 0, 0, 0);
    }
    return drew;
}

/* Continuous feathered additive cyan bio-tether + traveling energy pulse sparks. */
static int draw_energy_tether(RenderNativeTag *ot, RenderGouraudQuad *pool, int *pool_idx,
                              double x0, double y0, double x1, double y1, int is_active)
{
    const double vx = x1 - x0;
    const double vy = y1 - y0;
    const double len = sqrt(vx * vx + vy * vy);
    if (len < 4.0)
        return 0;

    const double nx = -vy / len;
    const double ny = vx / len;
    const double pulse = 0.82 + 0.18 * sin((double)g_BattleFrameCounter * 0.30);
    const double half_w = is_active ? 4.5 : 3.0;

    const u8 cr = clamp_u8((int)((is_active ? 130 : 90)  * pulse));
    const u8 cg = clamp_u8((int)((is_active ? 245 : 210) * pulse));
    const u8 cb = clamp_u8((int)(255 * pulse));

    int drew = 0;
    /* Two feathered strips (0,0,0 -> bright cyan spine -> 0,0,0) */
    if (*pool_idx + 2 <= PE_VFX_MAX_QUADS) {
        emit_g4_screen(ot, &pool[(*pool_idx)++],
                       x0 - nx * half_w, y0 - ny * half_w, 0, 0, 0,
                       x0,               y0,               cr, cg, cb,
                       x1 - nx * half_w, y1 - ny * half_w, 0, 0, 0,
                       x1,               y1,               cr, cg, cb);
        emit_g4_screen(ot, &pool[(*pool_idx)++],
                       x0,               y0,               cr, cg, cb,
                       x0 + nx * half_w, y0 + ny * half_w, 0, 0, 0,
                       x1,               y1,               cr, cg, cb,
                       x1 + nx * half_w, y1 + ny * half_w, 0, 0, 0);
        drew = 1;
    }

    /* Three traveling bio-energy pulse diamonds gliding from caster -> ally */
    const double ux = vx / len;
    const double uy = vy / len;
    for (int k = 0; k < 3 && *pool_idx < PE_VFX_MAX_QUADS; ++k) {
        const double t = fmod(((double)(g_BattleFrameCounter * 2) / 60.0) + (double)k / 3.0, 1.0);
        const double px = x0 + vx * t;
        const double py = y0 + vy * t;
        const double sl = is_active ? 6.0 : 4.5;
        const double sw = is_active ? 3.5 : 2.5;
        emit_g4_screen(ot, &pool[(*pool_idx)++],
                       px - ux * sl, py - uy * sl, 0, 0, 0,
                       px - nx * sw, py - ny * sw, 170, 250, 255,
                       px + nx * sw, py + ny * sw, 170, 250, 255,
                       px + ux * sl, py + uy * sl, 0, 0, 0);
        drew = 1;
    }
    return drew;
}

void pe_mut_casts_draw_hud(const PeMutBattleState *battle, unsigned buffer)
{
    static RenderGouraudQuad vfx_quads[2][PE_VFX_MAX_QUADS];
    static RenderDrawModePacket vfx_tpage[2];
    static RenderColorTilePacket cast_bars[2][PE_MUT_MAX_SLOTS][2];
    static RenderColorTilePacket fracture_bars[2][PE_MUT_MAX_SLOTS];

    if (!battle || !battle->active || buffer >= 2 || !D_800B0E38.ordering[buffer])
        return;

    RenderNativeTag *ot_hud = D_800B0E38.ordering[buffer] + 4;
    RenderNativeTag *ot_vfx = D_800B0E38.ordering[buffer] + 6;
    int quad_idx = 0;
    int drew_vfx = 0;

    for (int i = 0; i < PE_MUT_MAX_SLOTS; ++i) {
        const PeMutSlotState *st = &battle->slots[i];
        if (!slot_is_alive(i))
            continue;

        const FieldActor *actor = pe_mut_find_actor_for_slot(i);
        if (!actor)
            continue;
        const BattleEntity *model = (const BattleEntity *)actor;
        const int ax = model->renderObject.projected_target_x;
        const int ay = model->renderObject.projected_target_y;

        /* Draw cyan Fracture indicator bar when enemy is fractured. */
        if (st->fracture_frames > 0 && (ax || ay) && ay >= 28) {
            RenderColorTilePacket *fb = &fracture_bars[buffer][i];
            int w = (st->fracture_frames * 16) / 120;
            if (w < 3) w = 3;
            if (w > 16) w = 16;
            SetTile(fb);
            fb->r0 = 110; fb->g0 = 245; fb->b0 = 255;
            fb->x0 = (short)(ax - w / 2);
            fb->y0 = (short)(ay - 33);
            fb->w = (u16)w;
            fb->h = 2;
            AddPrim(ot_hud, fb);
        }

        if (!g_pe_mut_active_casts || st->cast.kind == PE_MUT_CAST_NONE)
            continue;

        const int is_windup = st->cast.phase == PE_MUT_CAST_WINDUP;
        const int is_active = st->cast.phase == PE_MUT_CAST_ACTIVE;
        if (!is_windup && !is_active)
            continue;

        /* Draw windup progress bar above caster. */
        if (is_windup && st->cast.max_timer > 0 && (ax || ay) && ay >= 28) {
            const int pct = 100 - (st->cast.timer * 100) / st->cast.max_timer;
            int w = (pct * 18) / 100;
            if (w < 2) w = 2;
            if (w > 18) w = 18;
            RenderColorTilePacket *cb = cast_bars[buffer][i];
            SetTile(&cb[0]);
            cb[0].r0 = 255; cb[0].g0 = (u8)(210 - (pct * 140) / 100); cb[0].b0 = 55;
            cb[0].x0 = (short)(ax - 9);
            cb[0].y0 = (short)(ay - 36);
            cb[0].w = (u16)w;
            cb[0].h = 3;
            AddPrim(ot_hud, &cb[0]);

            SetTile(&cb[1]);
            cb[1].r0 = 24; cb[1].g0 = 16; cb[1].b0 = 20;
            cb[1].x0 = (short)(ax - 10);
            cb[1].y0 = (short)(ay - 37);
            cb[1].w = 20;
            cb[1].h = 5;
            AddPrim(ot_hud, &cb[1]);
        }

        /* Resonant Guard: feathered additive cyan beam + protective 3D ward ring on ally. */
        if (st->cast.kind == PE_MUT_CAST_RESONANT_GUARD && slot_is_alive(st->cast.ally_slot)) {
            const FieldActor *ally = pe_mut_find_actor_for_slot(st->cast.ally_slot);
            if (ally && (ax || ay)) {
                const BattleEntity *am = (const BattleEntity *)ally;
                const int tx = am->renderObject.projected_target_x;
                const int ty = am->renderObject.projected_target_y;
                if (tx || ty) {
                    drew_vfx |= draw_energy_tether(ot_vfx, vfx_quads[buffer], &quad_idx,
                                                   (double)ax, (double)(ay - 10),
                                                   (double)tx, (double)(ty - 10), is_active);
                }
                const double ring_pulse = 0.85 + 0.15 * sin((double)g_BattleFrameCounter * 0.25);
                const u8 rr = clamp_u8((int)((is_active ? 90  : 55)  * ring_pulse));
                const u8 rg = clamp_u8((int)((is_active ? 225 : 155) * ring_pulse));
                const u8 rb = clamp_u8((int)((is_active ? 255 : 210) * ring_pulse));
                drew_vfx |= draw_floor_ring(ot_vfx, vfx_quads[buffer], &quad_idx,
                                            ally->pos_x, ally->pos_y, ally->pos_z,
                                            is_active ? 115.0 : 95.0,
                                            is_active ? 215.0 : 170.0,
                                            rr, rg, rb, 0, 0, 0);
            }
            continue;
        }

        /* Inward Bloom: 2-beat concentric emerald bio-ring (outer band -> inner core). */
        if (st->cast.kind == PE_MUT_CAST_INWARD_BLOOM) {
            const double pulse = 0.85 + 0.15 * sin((double)g_BattleFrameCounter * 0.35);
            if (is_windup || (is_active && st->cast.beat == 0)) {
                const int flash = is_active && st->cast.beat == 0;
                const u8 r_in = clamp_u8((int)((flash ? 175 : 55)  * pulse));
                const u8 g_in = clamp_u8((int)((flash ? 255 : 215) * pulse));
                const u8 b_in = clamp_u8((int)((flash ? 140 : 65)  * pulse));
                drew_vfx |= draw_floor_ring(ot_vfx, vfx_quads[buffer], &quad_idx,
                                            st->cast.origin_x, st->cast.origin_y, st->cast.origin_z,
                                            st->cast.half_width_u, st->cast.length_u,
                                            r_in, g_in, b_in, 0, 0, 0);
            } else if (is_active && st->cast.beat == 1) {
                const int flash = st->cast.timer <= PE_INWARD_BEAT2_ACTIVE;
                const u8 r_in = clamp_u8((int)((flash ? 210 : 75)  * pulse));
                const u8 g_in = clamp_u8((int)((flash ? 255 : 235) * pulse));
                const u8 b_in = clamp_u8((int)((flash ? 170 : 80)  * pulse));
                drew_vfx |= draw_floor_ring(ot_vfx, vfx_quads[buffer], &quad_idx,
                                            st->cast.origin_x, st->cast.origin_y, st->cast.origin_z,
                                            25.0, st->cast.half_width_u,
                                            r_in, g_in, b_in, 0, 0, 0);
            }
            continue;
        }

        /* Mitochondrial Lance / Forked Lance: caster charge ring + feathered plasma lanes. */
        const double progress = is_active ? 1.0 :
            (st->cast.max_timer > 0 ? 1.0 - (double)st->cast.timer / (double)st->cast.max_timer : 0.0);

        drew_vfx |= draw_floor_ring(ot_vfx, vfx_quads[buffer], &quad_idx,
                                    st->cast.origin_x, st->cast.origin_y, st->cast.origin_z,
                                    65.0, 140.0 + progress * 45.0,
                                    is_active ? 255 : 210, is_active ? 200 : 110, is_active ? 110 : 35,
                                    0, 0, 0);

        const int branches = (st->cast.kind == PE_MUT_CAST_FORKED_LANCE) ? 2 : 1;
        for (int b = 0; b < branches; ++b) {
            double bdx = st->cast.dir_x;
            double bdz = st->cast.dir_z;
            if (branches == 2) {
                const double s = (b == 0) ? PE_FORK_SIN : -PE_FORK_SIN;
                rotate_dir(st->cast.dir_x, st->cast.dir_z, PE_FORK_COS, s, &bdx, &bdz);
            }
            drew_vfx |= draw_feathered_lane(ot_vfx, vfx_quads[buffer], &quad_idx,
                                            st->cast.origin_x, st->cast.origin_y, st->cast.origin_z,
                                            bdx, bdz, st->cast.length_u, st->cast.half_width_u,
                                            progress, is_active);
        }
    }

    if (drew_vfx) {
        /* Set additive semi-transparency (abr=1) before all VFX quads in reverse OT order. */
        SetDrawTPage(&vfx_tpage[buffer], 0, 1, GetTPage(0, 1, 0, 0));
        AddPrim(ot_vfx, &vfx_tpage[buffer]);
    }
}
