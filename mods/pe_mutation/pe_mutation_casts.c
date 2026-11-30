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
};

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
    if ((kind == PE_MUT_CAST_MITO_LANCE || kind == PE_MUT_CAST_FORKED_LANCE) &&
        pe_mut_slot_has_trait(st, PE_MUT_VOLATILE_RUPTURE))
        return;

    memset(&st->cast, 0, sizeof st->cast);
    st->cast.kind = kind;
    st->cast.phase = PE_MUT_CAST_READY;
    st->cast.ally_slot = -1;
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
        st->cast.hit_applied = 0;
        battle->cast_active_slot = slot_idx;
        pe_log("mutation", "cast_windup room=%d slot=%d cast=%s ally=%d frames=%d",
               battle->room, slot_idx, def->name, ally, def->windup_frames);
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
    st->cast.hit_applied = 0;
    st->cast.phase = PE_MUT_CAST_WINDUP;
    st->cast.timer = def->windup_frames;
    st->cast.max_timer = def->windup_frames;
    battle->cast_active_slot = slot_idx;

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

    pe_log("mutation", "cast_release room=%d slot=%d cast=%s hit=%d",
           battle->room, slot_idx, def->name, hit);
    if (hit)
        pe_mut_apply_aya_damage(def->aya_dmg_pct, def->name);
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
            if (--st->cast.timer <= 0) {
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

/* ---------------- 3D Projected Floor Telegraph & Tether HUD ---------------- */

static short clamp_coord(double v, short lo, short hi)
{
    if (v < (double)lo) return lo;
    if (v > (double)hi) return hi;
    return (short)(v + (v >= 0.0 ? 0.5 : -0.5));
}

static int project_floor_lane(RenderNativeTag *ot, RenderGouraudQuad *quad,
                              int ox, int oy, int oz, double dx, double dz,
                              double start_u, double end_u, double half_w_u,
                              unsigned char r0, unsigned char g0, unsigned char b0,
                              unsigned char r1, unsigned char g1, unsigned char b1)
{
    const double px = -dz;
    const double pz = dx;
    const int x_nl = ox + (int)((dx * start_u + px * half_w_u) * 65536.0);
    const int z_nl = oz + (int)((dz * start_u + pz * half_w_u) * 65536.0);
    const int x_nr = ox + (int)((dx * start_u - px * half_w_u) * 65536.0);
    const int z_nr = oz + (int)((dz * start_u - pz * half_w_u) * 65536.0);
    const int x_fl = ox + (int)((dx * end_u + px * half_w_u) * 65536.0);
    const int z_fl = oz + (int)((dz * end_u + pz * half_w_u) * 65536.0);
    const int x_fr = ox + (int)((dx * end_u - px * half_w_u) * 65536.0);
    const int z_fr = oz + (int)((dz * end_u - pz * half_w_u) * 65536.0);

    double sx0, sy0, sx1, sy1, sx2, sy2, sx3, sy3;
    if (!pe_mut_project_world_point(x_nl, oy, z_nl, &sx0, &sy0) ||
        !pe_mut_project_world_point(x_nr, oy, z_nr, &sx1, &sy1) ||
        !pe_mut_project_world_point(x_fl, oy, z_fl, &sx2, &sy2) ||
        !pe_mut_project_world_point(x_fr, oy, z_fr, &sx3, &sy3))
        return 0;

    SetPolyG4(quad);
    quad->code |= 2; /* PS1 semi-transparent blend */
    quad->r0 = r0; quad->g0 = g0; quad->b0 = b0;
    quad->r1 = r0; quad->g1 = g0; quad->b1 = b0;
    quad->r2 = r1; quad->g2 = g1; quad->b2 = b1;
    quad->r3 = r1; quad->g3 = g1; quad->b3 = b1;
    quad->x0 = clamp_coord(sx0, -64, 384); quad->y0 = clamp_coord(sy0, -32, 272);
    quad->x1 = clamp_coord(sx1, -64, 384); quad->y1 = clamp_coord(sy1, -32, 272);
    quad->x2 = clamp_coord(sx2, -64, 384); quad->y2 = clamp_coord(sy2, -32, 272);
    quad->x3 = clamp_coord(sx3, -64, 384); quad->y3 = clamp_coord(sy3, -32, 272);
    AddPrim(ot, quad);
    return 1;
}

static void draw_guard_tether(RenderNativeTag *ot, RenderColorTilePacket dots[8],
                              int x0, int y0, int x1, int y1, int is_active)
{
    for (int k = 0; k < 8; ++k) {
        const int px = x0 + ((x1 - x0) * (k + 1)) / 9;
        const int py = y0 + ((y1 - y0) * (k + 1)) / 9;
        if (px < 4 || px > 316 || py < 4 || py > 236)
            continue;
        RenderColorTilePacket *dot = &dots[k];
        const int pulse = ((g_BattleFrameCounter + k * 2) / 3) & 1;
        SetTile(dot);
        if (is_active) {
            dot->r0 = pulse ? 120 : 60;
            dot->g0 = pulse ? 245 : 195;
            dot->b0 = 255;
            dot->w = 3;
            dot->h = 3;
        } else {
            dot->r0 = pulse ? 220 : 120;
            dot->g0 = pulse ? 235 : 185;
            dot->b0 = 255;
            dot->w = 2;
            dot->h = 2;
        }
        dot->x0 = (short)(px - 1);
        dot->y0 = (short)(py - 1);
        AddPrim(ot, dot);
    }
}

void pe_mut_casts_draw_hud(const PeMutBattleState *battle, unsigned buffer)
{
    static RenderGouraudQuad lane_quads[2][4];
    static RenderDrawModePacket lane_tpage[2];
    static RenderColorTilePacket guard_dots[2][8];
    static RenderColorTilePacket cast_bars[2][PE_MUT_MAX_SLOTS][2];
    static RenderColorTilePacket fracture_bars[2][PE_MUT_MAX_SLOTS];

    if (!battle || !battle->active || buffer >= 2 || !D_800B0E38.ordering[buffer])
        return;

    RenderNativeTag *ot_hud = D_800B0E38.ordering[buffer] + 4;
    RenderNativeTag *ot_floor = D_800B0E38.ordering[buffer] + 6;
    int quad_idx = 0;
    int drew_lane = 0;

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

        /* Draw Resonant Guard tether between caster and guarded ally. */
        if (st->cast.kind == PE_MUT_CAST_RESONANT_GUARD && slot_is_alive(st->cast.ally_slot)) {
            const FieldActor *ally = pe_mut_find_actor_for_slot(st->cast.ally_slot);
            if (ally && (ax || ay)) {
                const BattleEntity *am = (const BattleEntity *)ally;
                const int tx = am->renderObject.projected_target_x;
                const int ty = am->renderObject.projected_target_y;
                if (tx || ty)
                    draw_guard_tether(ot_hud, guard_dots[buffer], ax, ay - 10, tx, ty - 10, is_active);
            }
            continue;
        }

        /* Draw 3D projected floor lanes for Mitochondrial Lance / Forked Lance. */
        const double progress = is_active ? 1.0 :
            (st->cast.max_timer > 0 ? 1.0 - (double)st->cast.timer / (double)st->cast.max_timer : 0.0);

        const int branches = (st->cast.kind == PE_MUT_CAST_FORKED_LANCE) ? 2 : 1;
        for (int b = 0; b < branches && quad_idx + 2 <= 4; ++b) {
            double bdx = st->cast.dir_x;
            double bdz = st->cast.dir_z;
            if (branches == 2) {
                const double s = (b == 0) ? PE_FORK_SIN : -PE_FORK_SIN;
                rotate_dir(st->cast.dir_x, st->cast.dir_z, PE_FORK_COS, s, &bdx, &bdz);
            }
            /* Outer warning lane footprint (additive bio-energy glow) */
            if (project_floor_lane(ot_floor, &lane_quads[buffer][quad_idx++],
                                   st->cast.origin_x, st->cast.origin_y, st->cast.origin_z,
                                   bdx, bdz, 0.0, st->cast.length_u, st->cast.half_width_u,
                                   is_active ? 220 : 120, is_active ? 140 : 32, is_active ? 70 : 18,
                                   is_active ? 190 : 85,  is_active ? 80 : 16,  is_active ? 40 : 14))
                drew_lane = 1;
            /* Inner sweeping charge fill */
            if (progress > 0.05) {
                if (project_floor_lane(ot_floor, &lane_quads[buffer][quad_idx++],
                                       st->cast.origin_x, st->cast.origin_y, st->cast.origin_z,
                                       bdx, bdz, 0.0, st->cast.length_u * progress,
                                       st->cast.half_width_u * 0.55,
                                       220, is_active ? 200 : 110, is_active ? 140 : 28,
                                       200, is_active ? 160 : 65,  is_active ? 90 : 20))
                    drew_lane = 1;
            }
        }
    }

    if (drew_lane) {
        /* Set additive semi-transparency (abr=1) before the floor quads in reverse OT order. */
        SetDrawTPage(&lane_tpage[buffer], 0, 1, GetTPage(0, 1, 0, 0));
        AddPrim(ot_floor, &lane_tpage[buffer]);
    }
}
