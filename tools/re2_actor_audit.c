/* Systemic audit of RE2 rooms, NPCs/scripted actors, placement heights, and rendered mesh grounding.
 *
 * Build against a configured build-linux directory:
 *   cc -O2 -Imods/host -Imods/import/core -Imods/import/world -Imods/pe_re_play -Imods/pe_src_re2 \
 *     tools/re2_actor_audit.c \
 *     build-linux/mods/CMakeFiles/pe-import-core.dir/import/core/*.o \
 *     build-linux/mods/CMakeFiles/pe-import-world.dir/import/world/pe_imp_{logic,room,rdt,items,pictures,movie,world_types}.c.o \
 *     build-linux/mods/CMakeFiles/pe-re-play-core.dir/pe_re_play/pe_re_{scd,sce,session,config,esp,objects,zone,rules}.c.o \
 *     build-linux/mods/CMakeFiles/test-mod-re-session.dir/pe_src_re2/world/pe_src_re2_logic.c.o \
 *     build-linux/mods/CMakeFiles/pe-mods.dir/pe_src_re2/pe_src_re2_emd.c.o \
 *     build-linux/mods/CMakeFiles/test-mod-re-session.dir/pe_src_re2/pe_src_re2_pld.c.o \
 *     build-linux/mods/CMakeFiles/pe-mods.dir/pe_src_re2/world/pe_src_re2_objects.c.o \
 *     build-linux/mods/CMakeFiles/pe-mods.dir/pe_src_re2/pe_src_re2_moves.c.o \
 *     -lm -o build-linux/re2-actor-audit
 *
 * Run against an imported store directory (containing re2/catalog.json):
 *   build-linux/re2-actor-audit <path-to-import-store>
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp.h"
#include "pe_re_scd.h"
#include "pe_re_session.h"
#include "re_encounter_rooms.h"

const void *re_host(void) { return NULL; }

#define FIELD_TURN_RADIANS (3.14159265358979323846 / 2048.0)

typedef double M3[3][3];
typedef struct {
    M3 r;
    double t[3];
} BonePose;

static void re2_rotation(const int16_t angle[3], M3 out) {
    const double sx = sin(angle[0] * FIELD_TURN_RADIANS), cx = cos(angle[0] * FIELD_TURN_RADIANS);
    const double sy = sin(angle[1] * FIELD_TURN_RADIANS), cy = cos(angle[1] * FIELD_TURN_RADIANS);
    const double sz = sin(angle[2] * FIELD_TURN_RADIANS), cz = cos(angle[2] * FIELD_TURN_RADIANS);
    const double rotation[3][3] = {
        {cy * cz, -cy * sz, sy},
        {sx * sy * cz + cx * sz, cx * cz - sx * sy * sz, -sx * cy},
        {sx * sz - cx * sy * cz, cx * sy * sz + sx * cz, cx * cy}
    };
    memcpy(out, rotation, sizeof rotation);
}

static int rig_ok(const PeImpModel *m) {
    for (uint32_t b = 0; b < m->bones; b++)
        if (m->parent[b] >= (int)b || (b && m->parent[b] < 0)) return 0;
    for (uint32_t p = 0; p < m->parts && p < m->bones; p++)
        if (m->part[p].tri_skin || m->part[p].quad_skin) return 0;
    return m->bones != 0;
}

static void eval_pose(const PeImpModel *model, const int16_t *frame, BonePose *pose) {
    for (uint32_t b = 0; b < model->bones; b++) {
        int16_t angle[3] = {0, 0, 0};
        if (frame) memcpy(angle, frame + 3 + 3 * b, sizeof angle);
        M3 rotation;
        re2_rotation(angle, rotation);
        for (int r = 0; r < 3; r++) {
            if (b == 0) {
                memcpy(pose[b].r[r], rotation[r], sizeof rotation[r]);
                pose[b].t[r] = !frame ? model->pos[0][r] : (r == 1 ? (double)frame[r] : model->pos[0][r]);
                continue;
            }
            const BonePose *parent = &pose[model->parent[b]];
            pose[b].t[r] = parent->t[r];
            for (int c = 0; c < 3; c++) {
                const int offset = model->rel[b][c];
                pose[b].t[r] += parent->r[r][c] * offset;
                pose[b].r[r][c] = parent->r[r][0] * rotation[0][c] + parent->r[r][1] * rotation[1][c] +
                                  parent->r[r][2] * rotation[2][c];
            }
        }
    }
}

static void mesh_y_bounds(const PeImpModel *model, const BonePose *pose, int animated, double world_y,
                          double *out_top_y, double *out_bot_y) {
    double top = 1e9, bot = -1e9;
    for (uint32_t b = 0; b < model->parts && b < model->bones; b++) {
        const PeImpPart *part = &model->part[b];
        static const int32_t zero[3] = {0};
        for (int quad = 0; quad < 2; quad++) {
            const PeImpFace *faces = quad ? part->quad : part->tri;
            const uint32_t count = quad ? part->quads : part->tris;
            const int32_t *offset = (quad ? part->quad_skin : part->tri_skin) ? zero : model->pos[b];
            for (uint32_t j = 0; j < count; j++) {
                const PeImpFace *f = &faces[j];
                for (int k = 0; k < 3 + quad; k++) {
                    double my = animated ? pose[b].t[1] + pose[b].r[1][0] * f->v[k][0] +
                                           pose[b].r[1][1] * f->v[k][1] + pose[b].r[1][2] * f->v[k][2]
                                         : (double)f->v[k][1] + offset[1];
                    my += world_y;
                    if (my < top) top = my;
                    if (my > bot) bot = my;
                }
            }
        }
    }
    *out_top_y = top;
    *out_bot_y = bot;
}

static double compute_foot_y(const PeImpModel *model) {
    int64_t foot = INT64_MIN;
    for (uint32_t b = 0; b < model->parts && b < model->bones; b++) {
        const PeImpPart *part = &model->part[b];
        for (int quad = 0; quad < 2; quad++) {
            const PeImpFace *faces = quad ? part->quad : part->tri;
            const uint32_t count = quad ? part->quads : part->tris;
            const int offset = (quad ? part->quad_skin : part->tri_skin) ? 0 : model->pos[b][1];
            for (uint32_t i = 0; i < count; i++)
                for (int v = 0; v < 3 + quad; v++) {
                    const int64_t y = (int64_t)faces[i].v[v][1] + offset;
                    if (y > foot) foot = y;
                }
        }
    }
    return foot == INT64_MIN ? 0.0 : (double)foot;
}

static int is_ground_standing_kind(unsigned kind, const PeImpModel *model) {
    return kind != 0x21 && kind != 0x2d && kind != 0x2f && kind != 0x4b &&
           !pe_re_scene_kind(kind) && model && model->bones > 1;
}

static unsigned pick_move_index(unsigned kind, unsigned behaviour, int moving) {
    const unsigned type = behaviour & 0x3f;
    const int zombie = kind >= 0x10 && kind < 0x20;
    const PeReZombieMode mode = zombie ? pe_re_zombie_mode(type, 0) : PE_RE_ZOMBIE_UNSUPPORTED;
    unsigned index = 0;
    if (kind == 0x20) index = moving ? 2 : 0;
    else if (kind == 0x24 || pe_re2_ivy(kind)) index = moving ? 1 : 0;
    else if (kind == 0x25 && !(type & 0xf)) index = moving ? 2 : 0;
    else if (zombie) {
        if (mode == PE_RE_ZOMBIE_CRAWL) index = moving ? 13 : 14;
        else if (type == 2 || type == 5) index = 0x1f;
        else if (type == 4 || type == 7) index = 0x1e;
        else if (type == 8) index = 0x1a;
    }
    return index;
}

typedef struct {
    PeImpModel model;
    PeImpAnimation moves;
    double foot_y;
    int loaded;
    int has_model;
    int has_moves;
} CachedKind;

static CachedKind s_kinds[256];

static CachedKind *get_kind(const char *store, unsigned kind) {
    CachedKind *c = &s_kinds[kind];
    if (c->loaded) return c;
    c->loaded = 1;
    char id[64], why[160];
    snprintf(id, sizeof id, "re2:enemy/em%02x", kind);
    if (!pe_imp_catalog_model(store, id, &c->model, why, sizeof why)) {
        c->has_model = 1;
        c->foot_y = compute_foot_y(&c->model);
        if (rig_ok(&c->model)) {
            snprintf(id, sizeof id, "re2:enemy/em%02x/moves", kind);
            if (!pe_imp_catalog_animation(store, id, &c->moves, why, sizeof why) &&
                c->moves.bones == c->model.bones)
                c->has_moves = 1;
        }
    }
    return c;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: %s <import-store-dir>\n", argv[0]);
        return 2;
    }
    extern int pe_imp_world_types_register(void);
    extern const PeImpReader g_re2_logic_ps1, g_re2_emd_ps1;
    pe_imp_world_types_register();
    pe_imp_add_reader(&g_re2_logic_ps1);
    pe_imp_add_reader(&g_re2_emd_ps1);
    const char *store = argv[1];

    const PeReGame *game = pe_re_game_named("re2");
    int rooms_scanned = 0, total_placements = 0;
    int missing_models = 0, y_floor_mismatches = 0, float_or_sink = 0, bad_move_idx = 0;
    int em24_drop_ok = 0, em24_drop_fail = 0;
    int seen_combo[256][64] = {{0}};

    const struct {
        const char *name;
        uint32_t pl;
        int scen_b;
        int hunk;
    } scenarios[] = {
        {"LeonA",   0, 0, 0},
        {"LeonB",   0, 1, 0},
        {"ClaireA", 1, 0, 0},
        {"ClaireB", 1, 1, 0},
        {"HUNK",    0, 0, 1},
    };

    printf("=== PART 1: ALL-SCENARIO ROOM PLACEMENT & HEIGHT / FLOOR AUDIT ===\n");
    for (unsigned sc = 0; sc < sizeof scenarios / sizeof scenarios[0]; sc++) {
        const uint32_t pl = scenarios[sc].pl;
        int sc_rooms = 0, sc_placements = 0;
        for (uint32_t st = 0; st < 7; st++) {
            for (uint32_t rm = 0; rm < 64; rm++) {
                char lid[PE_IMP_ID_MAX], why[160] = "";
                PeImpRoomLogic *rl = NULL;
                pe_re_logic_id("re2", st, rm, pl, lid, sizeof lid);
                if (pe_imp_catalog_roomlogic(store, lid, &rl, why, sizeof why)) continue;
                rooms_scanned++;
                sc_rooms++;

                PeReSession sess = {.game = game, .stage = st, .room = rm, .player = pl, .logic = rl};
                sess.progress.flags.work[PE_RE_WORK_STAGE] = (int16_t)st;
                sess.progress.flags.work[PE_RE_WORK_ROOM] = (int16_t)rm;
                pe_re_flag_set(&sess.progress.flags, PE_RE_FG_STATUS, 0, pl != 0);
                pe_re_flag_set(&sess.progress.flags, PE_RE_FG_STATUS, 1, scenarios[sc].scen_b);
                if (scenarios[sc].hunk) {
                    pe_re_flag_set(&sess.progress.flags, 0, 0x1C, 1);
                    pe_re_flag_set(&sess.progress.flags, PE_RE_FG_STATUS, 6, 1);
                }
                pe_re_scd_run(rl, &sess.progress.flags, NULL, &sess.run);
                for (int t = 0; t < 60; t++)
                    pe_re_scd_tick(rl, &sess.progress.flags, NULL, &sess.run);

                PeReEnemyPlacement enemies[PE_RE_ENEMIES_MAX];
                int n = pe_re_session_enemies(&sess, enemies, PE_RE_ENEMIES_MAX);
                for (int i = 0; i < n; i++) {
                    const PeReEnemyPlacement *p = &enemies[i];
                    total_placements++;
                    sc_placements++;
                    CachedKind *ck = get_kind(store, p->kind);
                    seen_combo[p->kind][p->behaviour & 0x3f]++;

                    if (!ck->has_model) {
                        missing_models++;
                        printf("  [MISSING MODEL] %s %u-%02X slot=%u EM%02X type=0x%04X pos=(%d,%d,%d)\n",
                               scenarios[sc].name, st + 1, rm, p->slot, p->kind, p->behaviour, p->x, p->y, p->z);
                    }

                    /* Verify ceiling-vent EM22/EM24 (type & 0xf == 2, non-0x4000) drops cleanly to floor on approach. */
                    if ((p->kind == 0x24 || p->kind == 0x22) && (p->behaviour & 0xf) == 2 &&
                        !(p->behaviour & 0x4000) && p->slot < 16) {
                        sess.run.works[0][PE_RE_MEMBER_POS_X] = p->x;
                        sess.run.works[0][PE_RE_MEMBER_POS_Z] = p->z;
                        for (int t = 0; t < 40; t++)
                            pe_re_scd_tick(rl, &sess.progress.flags, NULL, &sess.run);
                        const int16_t *w = sess.run.works[2 + p->slot];
                        const int exp_y = -1800 * w[PE_RE_MEMBER_NFLOOR];
                        if (w[PE_RE_MEMBER_POS_Y] == exp_y && (w[PE_RE_MEMBER_TYPE] & 0xf) == 0) {
                            em24_drop_ok++;
                        } else {
                            em24_drop_fail++;
                            printf("  [LICKER DROP FAIL] %s %u-%02X slot=%u EM%02X y=%d (exp=%d) type=0x%04X\n",
                                   scenarios[sc].name, st + 1, rm, p->slot, p->kind, w[PE_RE_MEMBER_POS_Y], exp_y, (uint16_t)w[PE_RE_MEMBER_TYPE]);
                        }
                    }

                    const int expected_y = -1800 * (int)p->floor;
                    const int dy = (int)p->y - expected_y;
                    const int parked = (p->x >= 20000 || p->x <= -20000 || p->z >= 20000 || p->z <= -20000);
                    if (dy != 0 && !parked && p->kind != 0x21 && p->kind != 0x2d && p->kind != 0x2f &&
                        p->kind != 0x25 && p->kind != 0x29 && !pe_re_scene_kind(p->kind) &&
                        !((p->kind == 0x24 || p->kind == 0x22) && (p->behaviour & 0xf) == 2 && !(p->behaviour & 0x4000))) {
                        y_floor_mismatches++;
                        printf("  [Y!=FLOOR] %s %u-%02X slot=%u EM%02X type=0x%04X floor=%u y=%d (exp=%d, dy=%+d) pos=(%d,%d)\n",
                               scenarios[sc].name, st + 1, rm, p->slot, p->kind, p->behaviour, p->floor, p->y, expected_y, dy,
                               p->x, p->z);
                    }
                }
                free(rl);
            }
        }
        printf("  Scenario %-8s: %3d rooms, %3d placements\n", scenarios[sc].name, sc_rooms, sc_placements);
    }

    printf("\n=== PART 2: RENDERED MESH GROUNDING AUDIT (WITH field_ground_offset) ===\n");
    printf("%-6s %-6s %-6s %-6s %-8s %-8s %-8s %-10s\n",
           "KIND", "TYPE", "COUNT", "MOVE", "RAW_BOT", "FIX_TOP", "FIX_BOT", "STATUS");
    for (unsigned kind = 0; kind < 256; kind++) {
        for (unsigned type = 0; type < 64; type++) {
            if (!seen_combo[kind][type]) continue;
            CachedKind *ck = &s_kinds[kind];
            if (!ck->has_model || !is_ground_standing_kind(kind, &ck->model)) continue;
            const unsigned idx = pick_move_index(kind, type, 0);
            int animated = 0;
            double raw_top = 0, raw_bot = 0, fix_top = 0, fix_bot = 0;
            BonePose pose[PE_IMP_MODEL_BONES_MAX];
            if (ck->has_moves && idx < ck->moves.moves && ck->moves.move[idx].frames) {
                const int16_t *frame = ck->moves.move[idx].data;
                eval_pose(&ck->model, frame, pose);
                animated = 1;
                mesh_y_bounds(&ck->model, pose, 1, 0.0, &raw_top, &raw_bot);
                mesh_y_bounds(&ck->model, pose, 1, -lround(raw_bot), &fix_top, &fix_bot);
            } else {
                if (ck->has_moves && idx >= ck->moves.moves) bad_move_idx++;
                mesh_y_bounds(&ck->model, pose, 0, -ck->foot_y, &fix_top, &fix_bot);
            }
            const char *status = "OK";
            if (!animated) status = "NO_ANIM";
            else if (fix_bot < -10.0 || fix_bot > 10.0) { status = "OFF_FLOOR"; float_or_sink++; }
            if (strcmp(status, "OK") != 0 || fabs(raw_bot) > 150.0) {
                printf("EM%02X   0x%02X   %-6d %-6u %-8.0f %-8.0f %-8.0f %-10s\n",
                       kind, type, seen_combo[kind][type], idx, raw_bot, fix_top, fix_bot, status);
            }
        }
    }

    printf("\n=== SUMMARY ===\n");
    printf("Rooms scanned: %d, placements: %d\n", rooms_scanned, total_placements);
    printf("Missing models: %d, EM24 drops OK/FAIL: %d/%d, Off-floor ground poses: %d, Bad move idx: %d\n",
           missing_models, em24_drop_ok, em24_drop_fail, float_or_sink, bad_move_idx);
    return (missing_models || em24_drop_fail || float_or_sink || bad_move_idx) ? 1 : 0;
}
