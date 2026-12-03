#include <math.h>

#include "pe_mutation.h"
#include "pe1/battle_runtime.h"
#include "pe1/battle_start.h"
#include "pe1/player_entity.h"
#include "pe1/psyq_gpu.h"
#include "pe1/render_packets.h"
#include "pe1/render_prim.h"

#define PE_HUD_VFX_PI 3.14159265358979323846
#define PE_HUD_VFX_QUADS 48

static short hud_clamp_s16(double v, short lo, short hi)
{
    if (v < (double)lo) return lo;
    if (v > (double)hi) return hi;
    return (short)(v + (v >= 0.0 ? 0.5 : -0.5));
}

static void hud_emit_g4(RenderNativeTag *ot, RenderGouraudQuad *quad,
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
    quad->x0 = hud_clamp_s16(sx0, -64, 384); quad->y0 = hud_clamp_s16(sy0, -32, 272);
    quad->x1 = hud_clamp_s16(sx1, -64, 384); quad->y1 = hud_clamp_s16(sy1, -32, 272);
    quad->x2 = hud_clamp_s16(sx2, -64, 384); quad->y2 = hud_clamp_s16(sy2, -32, 272);
    quad->x3 = hud_clamp_s16(sx3, -64, 384); quad->y3 = hud_clamp_s16(sy3, -32, 272);
    AddPrim(ot, quad);
}

/* Feathered PS1 additive energy filament (0,0,0 -> glowing spine -> 0,0,0) + pulse spark. */
static int draw_glow_filament(RenderNativeTag *ot, RenderGouraudQuad *pool, int *pool_idx,
                              int x0, int y0, int x1, int y1,
                              unsigned char r, unsigned char g, unsigned char b)
{
    const double vx = (double)(x1 - x0);
    const double vy = (double)(y1 - y0);
    const double len = sqrt(vx * vx + vy * vy);
    if (len < 4.0 || *pool_idx + 3 > PE_HUD_VFX_QUADS)
        return 0;

    const double nx = -vy / len;
    const double ny = vx / len;
    const double pulse = 0.80 + 0.20 * sin((double)g_BattleFrameCounter * 0.28);
    const double hw = 2.6;
    const u8 cr = (u8)((int)(r * pulse) > 255 ? 255 : (int)(r * pulse));
    const u8 cg = (u8)((int)(g * pulse) > 255 ? 255 : (int)(g * pulse));
    const u8 cb = (u8)((int)(b * pulse) > 255 ? 255 : (int)(b * pulse));

    hud_emit_g4(ot, &pool[(*pool_idx)++],
                (double)x0 - nx * hw, (double)y0 - ny * hw, 0, 0, 0,
                (double)x0,           (double)y0,           cr, cg, cb,
                (double)x1 - nx * hw, (double)y1 - ny * hw, 0, 0, 0,
                (double)x1,           (double)y1,           cr, cg, cb);
    hud_emit_g4(ot, &pool[(*pool_idx)++],
                (double)x0,           (double)y0,           cr, cg, cb,
                (double)x0 + nx * hw, (double)y0 + ny * hw, 0, 0, 0,
                (double)x1,           (double)y1,           cr, cg, cb,
                (double)x1 + nx * hw, (double)y1 + ny * hw, 0, 0, 0);

    const double ux = vx / len;
    const double uy = vy / len;
    const double t = fmod((double)(g_BattleFrameCounter * 2) / 56.0, 1.0);
    const double px = (double)x0 + vx * t;
    const double py = (double)y0 + vy * t;
    hud_emit_g4(ot, &pool[(*pool_idx)++],
                px - ux * 4.5, py - uy * 4.5, 0, 0, 0,
                px - nx * 2.5, py - ny * 2.5, r, g, b,
                px + nx * 2.5, py + ny * 2.5, r, g, b,
                px + ux * 4.5, py + uy * 4.5, 0, 0, 0);
    return 1;
}

/* 3D projected expanding blast ring on the floor for armed Volatile Rupture corpses. */
static int draw_volatile_ring(RenderNativeTag *ot, RenderGouraudQuad *pool, int *pool_idx,
                              int cx, int cy, int cz, double radius_u, double progress)
{
    int drew = 0;
    const int segs = 12;
    const double r_outer = radius_u * (0.45 + 0.55 * progress);
    const double r_inner = r_outer * 0.55;
    const int blink = ((g_BattleFrameCounter / 2) & 1);
    const u8 ri = 255;
    const u8 gi = blink ? 185 : 95;
    const u8 bi = blink ? 75  : 24;

    for (int s = 0; s < segs && *pool_idx < PE_HUD_VFX_QUADS; ++s) {
        const double a0 = (2.0 * PE_HUD_VFX_PI * (double)s) / (double)segs;
        const double a1 = (2.0 * PE_HUD_VFX_PI * (double)(s + 1)) / (double)segs;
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
        hud_emit_g4(ot, &pool[(*pool_idx)++],
                    ix0, iy0, ri, gi, bi,
                    ox0, oy0, 0, 0, 0,
                    ix1, iy1, ri, gi, bi,
                    ox1, oy1, 0, 0, 0);
        drew = 1;
    }
    return drew;
}

/* Screen-space & 3D PS1-authentic HUD cues for Mitochondrial Mutation:
 *  - Colored outlined trait emblem above each live mutated enemy (gold-rimmed split badge for Apex)
 *  - Expanding 3D additive blast ring + fuse bar on armed Volatile Rupture corpses
 *  - Feathered additive glowing filaments for Synaptic Catalyst, Bio-Resonant Pair & Siphon
 *  - Gold overcharge pips above empowered Symbiotic Scavenger
 *  - Status bars for Cellular Shock, Cryo-Chill, and Metabolic Crash */
int pe_mut_on_battle_hud(void *context, void *user)
{
    static RenderColorTilePacket badges[2][PE_MUT_MAX_SLOTS][3];
    static RenderColorTilePacket fuses[2][PE_MUT_MAX_SLOTS][2];
    static RenderColorTilePacket bars[2][PE_MUT_MAX_SLOTS];
    static RenderColorTilePacket pips[2][PE_MUT_MAX_SLOTS][2];
    static RenderGouraudQuad hud_vfx[2][PE_HUD_VFX_QUADS];
    static RenderDrawModePacket hud_vfx_tpage[2];

    const unsigned buffer = (unsigned)g_ActiveDrawSlot;
    (void)context;
    (void)user;

    if (!g_pe_mut_enabled || !g_pe_mut_indicators || g_BattleModeState != 0 ||
        buffer >= 2 || !D_800B0E38.ordering[buffer])
        return 0;

    const PeMutBattleState *state = pe_mut_state();
    if (!state->active)
        return 0;

    const PeMutTuning *tuning = pe_mut_tuning();
    RenderNativeTag *ot = D_800B0E38.ordering[buffer] + 4;
    RenderNativeTag *ot_vfx = D_800B0E38.ordering[buffer] + 5;
    int vfx_idx = 0;
    int drew_vfx = 0;

    int twin_drawn = 0;
    int siphon_drawn = 0;

    /* 1. Draw live trait badges, status bars, Scavenger pips, and Volatile fuses. */
    for (int i = 0; i < PE_MUT_MAX_SLOTS; ++i) {
        const PeMutSlotState *st = &state->slots[i];
        const BattleEnemySlot *slot = &g_BattleEnemySlots[i];
        const int alive = slot->active && slot->combatant.hpAlive > 0;

        if (alive) {
            const FieldActor *actor = pe_mut_find_actor_for_slot(i);
            if (!actor)
                continue;
            const BattleEntity *model = (const BattleEntity *)actor;
            const int x = model->renderObject.projected_target_x;
            const int y = model->renderObject.projected_target_y;
            if ((!x && !y) || y < 28)
                continue;

            const int hide_carapace = st->trait == PE_MUT_CALCIFIED_CARAPACE &&
                                      st->secondary_trait == PE_MUT_NONE && st->shattered;
            const int hide_cryo = st->trait == PE_MUT_CRYO_STATIC &&
                                  st->secondary_trait == PE_MUT_NONE && st->cryo_shattered;

            if (st->assigned && !hide_carapace && !hide_cryo) {
                const PeMutTraitConfig *cfg = pe_mut_trait_config(st->trait);
                unsigned char r = cfg->r, g = cfg->g, b = cfg->b;

                if (pe_mut_slot_has_trait(st, PE_MUT_VOLATILE_RUPTURE) && slot->combatant.maxHp > 0 &&
                    (slot->combatant.hpAlive * 100) / slot->combatant.maxHp <= tuning->volatile_pulse_hp_pct) {
                    if ((g_BattleFrameCounter / 4) & 1) {
                        r = 255; g = 230; b = 120;
                    }
                }
                if (pe_mut_slot_has_trait(st, PE_MUT_SYNAPTIC_CATALYST) && st->link_disrupt_frames > 0) {
                    r /= 3; g /= 3; b /= 3;
                }
                if (pe_mut_slot_has_trait(st, PE_MUT_HYPER_FRENZY) && st->frenzy_overdrive) {
                    if ((g_BattleFrameCounter / 3) & 1) {
                        r = 255; g = 90; b = 125;
                    }
                }
                if (pe_mut_slot_has_trait(st, PE_MUT_TWIN_LINK) && st->twin_berserk) {
                    if ((g_BattleFrameCounter / 3) & 1) {
                        r = 255; g = 90; b = 210;
                    }
                }
                if (st->flash_frames > 0) {
                    r = st->flash_r; g = st->flash_g; b = st->flash_b;
                }

                RenderColorTilePacket *tile = badges[buffer][i];
                if (st->secondary_trait != PE_MUT_NONE) {
                    /* Apex dual-trait: left half primary color, right half secondary, gold rim */
                    const PeMutTraitConfig *cfg2 = pe_mut_trait_config(st->secondary_trait);
                    SetTile(&tile[0]);
                    tile[0].r0 = r; tile[0].g0 = g; tile[0].b0 = b;
                    tile[0].x0 = (short)(x - 5);
                    tile[0].y0 = (short)(y - 26);
                    tile[0].w = 5;
                    tile[0].h = 4;
                    AddPrim(ot, &tile[0]);

                    SetTile(&tile[1]);
                    tile[1].r0 = cfg2->r; tile[1].g0 = cfg2->g; tile[1].b0 = cfg2->b;
                    tile[1].x0 = (short)x;
                    tile[1].y0 = (short)(y - 26);
                    tile[1].w = 5;
                    tile[1].h = 4;
                    AddPrim(ot, &tile[1]);

                    SetTile(&tile[2]);
                    tile[2].r0 = 245; tile[2].g0 = 205; tile[2].b0 = 70; /* gold Apex rim */
                    tile[2].x0 = (short)(x - 6);
                    tile[2].y0 = (short)(y - 27);
                    tile[2].w = 12;
                    tile[2].h = 6;
                    AddPrim(ot, &tile[2]);
                } else {
                    SetTile(&tile[0]);
                    tile[0].r0 = r; tile[0].g0 = g; tile[0].b0 = b;
                    tile[0].x0 = (short)(x - 4);
                    tile[0].y0 = (short)(y - 26);
                    tile[0].w = 8;
                    tile[0].h = 4;
                    AddPrim(ot, &tile[0]);

                    SetTile(&tile[1]);
                    tile[1].r0 = 24; tile[1].g0 = 20; tile[1].b0 = 28;
                    tile[1].x0 = (short)(x - 5);
                    tile[1].y0 = (short)(y - 27);
                    tile[1].w = 10;
                    tile[1].h = 6;
                    AddPrim(ot, &tile[1]);
                }

                /* Symbiotic Scavenger overcharge stack pips (1 or 2 bright gold dots). */
                if (pe_mut_slot_has_trait(st, PE_MUT_SYMBIOTIC_SCAVENGER) && st->scavenger_stacks > 0) {
                    const int stacks = st->scavenger_stacks > 2 ? 2 : st->scavenger_stacks;
                    for (int s = 0; s < stacks; ++s) {
                        RenderColorTilePacket *pip = &pips[buffer][i][s];
                        SetTile(pip);
                        pip->r0 = 255; pip->g0 = 230; pip->b0 = 90;
                        pip->x0 = (short)(x - 4 + s * 6);
                        pip->y0 = (short)(y - 31);
                        pip->w = 3;
                        pip->h = 3;
                        AddPrim(ot, pip);
                    }
                }
            }

            /* Secondary status bar: Cellular Shock / Cryo-Chill / Metabolic Crash / Twin grace. */
            if (st->shock_frames > 0) {
                RenderColorTilePacket *bar = &bars[buffer][i];
                const int w = 2 + (12 * st->shock_frames) / tuning->catalyst_shock_frames;
                SetTile(bar);
                bar->r0 = 110; bar->g0 = 215; bar->b0 = 255;
                bar->x0 = (short)(x - w / 2);
                bar->y0 = (short)(y - 18);
                bar->w = (unsigned short)w;
                bar->h = 2;
                AddPrim(ot, bar);
            } else if (st->cryo_chill_frames > 0) {
                RenderColorTilePacket *bar = &bars[buffer][i];
                const int w = 2 + (12 * st->cryo_chill_frames) / tuning->cryo_chill_frames;
                SetTile(bar);
                bar->r0 = 175; bar->g0 = 240; bar->b0 = 255;
                bar->x0 = (short)(x - w / 2);
                bar->y0 = (short)(y - 18);
                bar->w = (unsigned short)w;
                bar->h = 2;
                AddPrim(ot, bar);
            } else if (st->frenzy_crash_frames > 0) {
                RenderColorTilePacket *bar = &bars[buffer][i];
                const int w = 2 + (12 * st->frenzy_crash_frames) / tuning->frenzy_crash_frames;
                SetTile(bar);
                bar->r0 = 255; bar->g0 = 165; bar->b0 = 175;
                bar->x0 = (short)(x - w / 2);
                bar->y0 = (short)(y - 18);
                bar->w = (unsigned short)w;
                bar->h = 2;
                AddPrim(ot, bar);
            } else if (pe_mut_slot_has_trait(st, PE_MUT_TWIN_LINK) && st->twin_grace_frames > 0) {
                RenderColorTilePacket *bar = &bars[buffer][i];
                const int w = 2 + (14 * st->twin_grace_frames) / tuning->twin_grace_frames;
                SetTile(bar);
                bar->r0 = 210; bar->g0 = 135; bar->b0 = 255;
                bar->x0 = (short)(x - w / 2);
                bar->y0 = (short)(y - 18);
                bar->w = (unsigned short)w;
                bar->h = 3;
                AddPrim(ot, bar);
            }

            /* Bio-Resonant Pair violet filament between live twins. */
            if (!twin_drawn && pe_mut_slot_has_trait(st, PE_MUT_TWIN_LINK) &&
                st->twin_partner > i && st->twin_partner < PE_MUT_MAX_SLOTS &&
                g_BattleEnemySlots[st->twin_partner].active &&
                g_BattleEnemySlots[st->twin_partner].combatant.hpAlive > 0) {
                const FieldActor *partner = pe_mut_find_actor_for_slot(st->twin_partner);
                if (partner) {
                    const BattleEntity *pm = (const BattleEntity *)partner;
                    const int px = pm->renderObject.projected_target_x;
                    const int py = pm->renderObject.projected_target_y - 12;
                    if (px || py) {
                        drew_vfx |= draw_glow_filament(ot_vfx, hud_vfx[buffer], &vfx_idx,
                                                       x, y - 12, px, py, 205, 130, 255);
                        twin_drawn = 1;
                    }
                }
            }

            /* Mitochondrial Siphon feathered magenta tether to Aya while draining. */
            if (!siphon_drawn && state->siphon_draining &&
                pe_mut_slot_has_trait(st, PE_MUT_MITO_SIPHON) && g_PlayerEntity) {
                double ax = 0.0, ay = 0.0;
                if (pe_mut_project_world_point(g_PlayerEntity->pos_x, g_PlayerEntity->pos_y,
                                               g_PlayerEntity->pos_z, &ax, &ay)) {
                    drew_vfx |= draw_glow_filament(ot_vfx, hud_vfx[buffer], &vfx_idx,
                                                   x, y - 12, (int)ax, (int)ay - 12, 235, 95, 255);
                    siphon_drawn = 1;
                }
            }
        }

        /* 2. Draw Volatile Rupture 3D expanding blast ring + death-swell fuse bar. */
        if (st->volatile_armed && st->volatile_max_fuse > 0) {
            const int elapsed = st->volatile_max_fuse - st->volatile_fuse;
            const double progress = (double)elapsed / (double)st->volatile_max_fuse;
            drew_vfx |= draw_volatile_ring(ot_vfx, hud_vfx[buffer], &vfx_idx,
                                           st->volatile_x, st->volatile_y, st->volatile_z,
                                           (double)tuning->volatile_blast_radius_u, progress);
            double sx = 0.0, sy = 0.0;
            if (pe_mut_project_world_point(st->volatile_x, st->volatile_y, st->volatile_z, &sx, &sy) &&
                sx >= 16.0 && sx <= 304.0 && sy >= 16.0 && sy <= 220.0) {
                int fill_w = (18 * elapsed) / st->volatile_max_fuse;
                if (fill_w < 2)
                    fill_w = 2;
                if (fill_w > 18)
                    fill_w = 18;
                const int blink = ((g_BattleFrameCounter / 2) & 1);

                RenderColorTilePacket *ft = fuses[buffer][i];
                SetTile(&ft[0]);
                ft[0].r0 = 255;
                ft[0].g0 = blink ? 235 : 85;
                ft[0].b0 = blink ? 140 : 30;
                ft[0].x0 = (short)((int)sx - 9);
                ft[0].y0 = (short)((int)sy - 14);
                ft[0].w = (unsigned short)fill_w;
                ft[0].h = 4;
                AddPrim(ot, &ft[0]);

                SetTile(&ft[1]);
                ft[1].r0 = 40; ft[1].g0 = 15; ft[1].b0 = 10;
                ft[1].x0 = (short)((int)sx - 10);
                ft[1].y0 = (short)((int)sy - 15);
                ft[1].w = 20;
                ft[1].h = 6;
                AddPrim(ot, &ft[1]);
            }
        }
    }

    /* 3. Draw Synaptic Catalyst glowing filaments to live packmates. */
    if (state->catalyst_active) {
        int cat_idx = -1;
        for (int i = 0; i < PE_MUT_MAX_SLOTS; ++i) {
            const PeMutSlotState *st = &state->slots[i];
            if (pe_mut_slot_has_trait(st, PE_MUT_SYNAPTIC_CATALYST) &&
                st->link_disrupt_frames == 0 &&
                g_BattleEnemySlots[i].active && g_BattleEnemySlots[i].combatant.hpAlive > 0) {
                cat_idx = i;
                break;
            }
        }
        if (cat_idx >= 0) {
            const FieldActor *cat_actor = pe_mut_find_actor_for_slot(cat_idx);
            if (cat_actor) {
                const BattleEntity *cm = (const BattleEntity *)cat_actor;
                const int cx = cm->renderObject.projected_target_x;
                const int cy = cm->renderObject.projected_target_y - 12;
                if (cx || cy) {
                    for (int j = 0; j < PE_MUT_MAX_SLOTS; ++j) {
                        if (j == cat_idx)
                            continue;
                        if (!g_BattleEnemySlots[j].active || g_BattleEnemySlots[j].combatant.hpAlive <= 0)
                            continue;
                        const FieldActor *ally = pe_mut_find_actor_for_slot(j);
                        if (!ally)
                            continue;
                        const BattleEntity *am = (const BattleEntity *)ally;
                        const int ax = am->renderObject.projected_target_x;
                        const int ay = am->renderObject.projected_target_y - 12;
                        if (!ax && !ay)
                            continue;
                        drew_vfx |= draw_glow_filament(ot_vfx, hud_vfx[buffer], &vfx_idx,
                                                       cx, cy, ax, ay, 110, 235, 255);
                    }
                }
            }
        }
    }

    if (drew_vfx) {
        SetDrawTPage(&hud_vfx_tpage[buffer], 0, 1, GetTPage(0, 1, 0, 0));
        AddPrim(ot_vfx, &hud_vfx_tpage[buffer]);
    }

    pe_mut_casts_draw_hud(state, buffer);

    return 0;
}
