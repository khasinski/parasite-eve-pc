#include "pe_mutation.h"
#include "pe1/battle_runtime.h"
#include "pe1/battle_start.h"
#include "pe1/player_entity.h"
#include "pe1/psyq_gpu.h"
#include "pe1/render_packets.h"
#include "pe1/render_prim.h"

static void draw_dotted_link(RenderNativeTag *ot, RenderColorTilePacket dots[6],
                             int x0, int y0, int x1, int y1,
                             unsigned char r_hi, unsigned char g_hi, unsigned char b_hi,
                             unsigned char r_lo, unsigned char g_lo, unsigned char b_lo)
{
    for (int k = 0; k < 6; ++k) {
        const int px = x0 + ((x1 - x0) * (k + 1)) / 7;
        const int py = y0 + ((y1 - y0) * (k + 1)) / 7;
        if (px < 4 || px > 316 || py < 4 || py > 236)
            continue;
        RenderColorTilePacket *dot = &dots[k];
        const int pulse = ((g_BattleFrameCounter + k * 3) / 4) & 1;
        SetTile(dot);
        dot->r0 = pulse ? r_hi : r_lo;
        dot->g0 = pulse ? g_hi : g_lo;
        dot->b0 = pulse ? b_hi : b_lo;
        dot->x0 = (short)(px - 1);
        dot->y0 = (short)(py - 1);
        dot->w = 2;
        dot->h = 2;
        AddPrim(ot, dot);
    }
}

/* Screen-space PS1-authentic HUD cues for Mitochondrial Mutation:
 *  - Colored outlined trait emblem above each live mutated enemy (gold-rimmed split badge for Apex)
 *  - Expanding orange-red fuse bar on armed Volatile Rupture corpses
 *  - Dotted glowing cyan filament from live Synaptic Catalyst to packmates
 *  - Dotted purple tether from Mitochondrial Siphon to Aya while draining
 *  - Gold overcharge pips above empowered Symbiotic Scavenger
 *  - Dotted violet filament between Bio-Resonant Pair + grace countdown bar
 *  - Status bars for Cellular Shock, Cryo-Chill, and Metabolic Crash */
int pe_mut_on_battle_hud(void *context, void *user)
{
    static RenderColorTilePacket badges[2][PE_MUT_MAX_SLOTS][3];
    static RenderColorTilePacket fuses[2][PE_MUT_MAX_SLOTS][2];
    static RenderColorTilePacket bars[2][PE_MUT_MAX_SLOTS];
    static RenderColorTilePacket pips[2][PE_MUT_MAX_SLOTS][2];
    static RenderColorTilePacket cat_links[2][PE_MUT_MAX_SLOTS][6];
    static RenderColorTilePacket twin_links[2][6];
    static RenderColorTilePacket siphon_links[2][6];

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
                        draw_dotted_link(ot, twin_links[buffer], x, y - 12, px, py,
                                         225, 165, 255, 145, 85, 220);
                        twin_drawn = 1;
                    }
                }
            }

            /* Mitochondrial Siphon purple tether to Aya while draining. */
            if (!siphon_drawn && state->siphon_draining &&
                pe_mut_slot_has_trait(st, PE_MUT_MITO_SIPHON) && g_PlayerEntity) {
                double ax = 0.0, ay = 0.0;
                if (pe_mut_project_world_point(g_PlayerEntity->pos_x, g_PlayerEntity->pos_y,
                                               g_PlayerEntity->pos_z, &ax, &ay)) {
                    draw_dotted_link(ot, siphon_links[buffer], x, y - 12, (int)ax, (int)ay - 12,
                                     245, 130, 255, 160, 50, 200);
                    siphon_drawn = 1;
                }
            }
        }

        /* 2. Draw Volatile Rupture death-swell fuse bar at corpse position. */
        if (st->volatile_armed && st->volatile_max_fuse > 0) {
            double sx = 0.0, sy = 0.0;
            if (pe_mut_project_world_point(st->volatile_x, st->volatile_y, st->volatile_z, &sx, &sy) &&
                sx >= 16.0 && sx <= 304.0 && sy >= 16.0 && sy <= 220.0) {
                const int elapsed = st->volatile_max_fuse - st->volatile_fuse;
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
                        draw_dotted_link(ot, cat_links[buffer][j], cx, cy, ax, ay,
                                         150, 245, 255, 70, 195, 255);
                    }
                }
            }
        }
    }

    pe_mut_casts_draw_hud(state, buffer);

    return 0;
}
