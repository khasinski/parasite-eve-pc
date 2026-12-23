/* An imported room on the field screen. See pe_re_stage.h. Grown from the pe_rooms prototype:
 * PE's own background tiles are skipped (PE_HOOK_FIELD_BACKGROUND stage 0) and the room's picture
 * is drawn behind everything (stage 1), uploaded as a 15-bit image where PE keeps its background
 * pages (320,256)-(639,495), as two textured quads at the far end of the ordering table. The RE2
 * camera (RID) drives the native actor renderer (PE_HOOK_FIELD_CAMERA) and the foreground cutouts
 * are linked at their PRI depths. Movement (PE_HOOK_FIELD_MOVE) walks a separate position in the
 * room's coordinates against its collision (SCA). Desktop only for now. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <psyz/video.h>
#include <psyz/audio.h>
#include <SDL3/SDL.h>

#include "../../pe_re_tex_slots.h"
#include "pe_re_stage.h"
#include "../../pe_re_session.h"
#include "../../pe_re_story.h"
#include "pe_re_story_files.h"
#include "../../pe_re_game_pack.h"
#include "../../pe_re_battle.h"
#include "../../pe_re_card.h"
#include "../../pe_re_scene_object.h"
#include "../../pe_re_walk_axes.h"
#include "../../pe_re_tank.h"
#include "pe_re_box.h"
#include "pe_re_depth_pe1.h"
#include "pe_re_hd.h"

#include "pe_imp.h"
#include "pe_imp_mdec.h"
#include "pe_imp_pictures.h"
#include "pe_imp_pe.h"
#include "pe_actor_texture_pages.h"
#include "pe1/entity_frame_update.h"
#include "pe1/battle_runtime.h"
#include "pe1/battle_start.h"
#include "pe_imp_rdt.h"
#include "pe_imp_room.h"
#include "re_encounter_rooms.h"
#include "pe_mod_host.h"
#include "pe_game.h"
#include "pe1/boot_display.h"
#include "pe1/field_movement.h"
#include "pe1/battle_ailment.h"
#include "pe1/aya.h"
#include "pe1/game_state.h"
#include "pe1/memcard.h"
#include "pe1/geom_state.h"
#include "pe1/pad_state.h"
#include "pe1/player_entity.h"
#include "pe1/psyq_gpu.h"
#include "pe1/render_packets.h"
#include "pe1/render_prim.h"
#include "pe_hooks.h"
#include "pe_model.h"
#include "pe_model_view.h"
#include "pe_tex_api.h"
#include "pe_vram_api.h"

/* Every image put into texture memory and every wait for the drawing counts toward the frame's cost
 * (pe_frame_cost.h). A macro naming itself isn't expanded again, so these call the real ones. */
#include "pe_frame_cost.h"
#define LoadImage(rect, pixels) (pe_cost_note(PE_COST_UPLOAD, 1), LoadImage(rect, pixels))
#define DrawSync(mode) (pe_cost_note(PE_COST_DRAW_WAIT, 1), DrawSync(mode))
#define SDL_OpenAudioDeviceStream(device, spec, callback, user) \
    (pe_cost_note(PE_COST_AUDIO_OPEN, 1), SDL_OpenAudioDeviceStream(device, spec, callback, user))

/* libetc's callback declarations conflict with the native PE callbacks. */
extern long GetVideoMode(void);
enum { PE_RE_PAL = 1 };

#define VRAM_X 320
#define VRAM_Y 256
#define PIC_W 320
#define PIC_H 240
#define FIELD_H 224
#define PIC_TOP ((PIC_H - FIELD_H) / 2)
#define PIC_SPLIT (PIC_W / 2)
#define ROOM_BACKGROUND_OT PE_RE_PE1_BACKDROP
#define FIELD_UI_OT_LAST PE_RE_PE1_UI_LAST
#define RE_PERSON_HEIGHT 3037.0  /* an RE2 person, standing, in room units (Leon's mesh, the model audit) */
#define PE_AYA_BANK 10           /* her day-1 bundle: the model measured for her height */
#define AYA_ROOM_RADIUS 280
#define FIELD_MESH_TRIANGLES 1024
/* One 128-pixel column of an RE2 atlas (one native texture page), halved to 64 8-bit texels = 32 words. */
#define FIELD_TEX_COLUMNS 4
#define FIELD_TEX_COLUMN_WORDS 32
#define FIELD_TEX_WORDS 128
#define FIELD_TEX_HEIGHT 128
#define FIELD_CLUT_ROWS 16
#define FIELD_TEXTURE_SLOTS 11
#define BACKDROP_SETTLE 10       /* frames Aya stands still before the battle's camera is fixed */
#define FIELD_TURN_RADIANS (6.283185307179586 / 4096.0)

typedef struct RoomMaskPacket {
    RenderTexturedQuad quad[2];
    uint16_t depth;
    int16_t shift[2][2];                 /* per draw slot: how far it is moved now (shake, line moves) */
    int16_t scrolled[2];                 /* per draw slot: the background scroll its texture rows follow */
    uint8_t off[2];                      /* per draw slot: scrolled below the screen */
} RoomMaskPacket;

static const char *s_store;
static int s_show, s_foreground = 1, s_view, s_size = 100, s_host_blackout;
/* RE room units per PE unit: Aya is drawn at her own size, the room divided by this, so it sets her
 * size in the room. Measured from her model so she stands as tall as an RE person (pe_re_scale). */
static double s_scale, s_aya_height;
#define RE_UNITS_PER_PE_UNIT s_scale
static RenderTexturedQuad s_quads[2][2];               /* per draw slot: left and right halves */
static RenderTexturedQuad s_curtain_quads[2][2];       /* black, in front of everything */
/* The scripts' screen fades (re_host screen_fade): a blended full-screen tile each, as RE2's
 * System_trans draws them: 0 and 1 over the picture and under the actors, 2 and 3 over everything but the
 * text. */
static struct { int on, blend; u8 r, g, b; } s_fade[4];
static RenderModeTilePacket s_fade_tiles[2][4];
/* The scripts' screen shake (re_host screen_shake): the room picture and its foreground masks move by it
 * for the frame. PE's own Aya and text stay put, and so do the meshes and effects drawn into the room
 * (their projection also decides what's in view). */
static int s_shake[2];
/* The scripts' line moves (re_host screen_lines): RE2 screen line n shows picture row n + dy, moved dx
 * pixels (dx <= 0). The picture is drawn in strips of lines that move alike; each mask moves as its
 * middle line does. */
#define RE_LINES 240
static int s_lines_on;
static int16_t s_line_dx[RE_LINES], s_line_dy[RE_LINES];
static RenderTexturedQuad s_line_quads[2][2 * FIELD_H];
/* The scripts' background scroll (re_host screen_scroll, RE2 Sce_scr_move as Swap_Cbuff loads it): the
 * picture in texture memory is the room's picture moved down s_scroll_rows lines, with the bottom of
 * the room's scroll picture above it. Forgotten (0) whenever the plain picture goes back up, so the
 * next call puts the scroll back. */
static int s_scroll_rows;
static const uint8_t *s_scroll_above;
static uint16_t *s_scroll_pixels;
static void forget_scroll(void) { s_scroll_rows = 0, s_scroll_above = NULL; }
/* Actor floor shadows (re_host set_shadows, RE2 Kage_set): feathered 8-triangle subtractive ovals. */
#define SHADOW_SEGMENTS 8
typedef struct {
    RenderNativeTag tag;
    u8 r0, g0, b0, code;
    s16 x0, y0;
    u8 r1, g1, b1, pad1;
    s16 x1, y1;
    u8 r2, g2, b2, pad2;
    s16 x2, y2;
} ShadowGouraudTri;
typedef struct {
    RenderDrawModePacket mode;
    ShadowGouraudTri tri;
} ShadowTriPacket;
static PeReActorShadow s_shadows[PE_RE_LOOK_ACTORS];
static int s_shadow_count;
static ShadowTriPacket s_shadow_tris[2][PE_RE_LOOK_ACTORS * SHADOW_SEGMENTS];
/* Per-camera room lighting (re_host set_room_light, RDT LIT + Light_*_set(*2)). */
static PeReRoomLight s_room_light;
static RenderLightColor s_saved_room_light;
static int s_room_light_saved;

static void restore_room_light(void) {
    if (s_room_light_saved) {
        g_GeomScroll.state.position.lightTint = s_saved_room_light;
        s_room_light_saved = 0;
    }
}
typedef struct {
    RenderNativeTag tag;
    u8 r, g, b, code;
    s16 x0, y0;
    s16 w, h;
} BlackoutTile;
static BlackoutTile s_blackout_tile[2];

void pe_re_stage_set_blackout(int on) { s_host_blackout = on != 0; }
static int s_shade = 128, s_curtain, s_hold;           /* a door's fade: picture brightness, black, no walking */
static uint16_t *s_original_picture;
/* T0-12: RE-Play's pictures (rooms, movies, the save card, scroll, battles) write over PE's own room
 * picture in the game's texture memory. Each upload of RE-Play's pixels holds that part first, so the
 * log says when the game or another mod writes there too; the hold ends where PE's own pixels go back
 * (pe_vram_api.h). */
static PeVramHold s_picture_hold;
static void picture_upload(RECT *r, void *pixels) {
    pe_vram_hold(&s_picture_hold, "re_play", "room picture", r->x, r->y, r->w, r->h, PE_TEX_SCOPE_SESSION,
                 PE_VRAM_HOLD);
    LoadImage(r, pixels);
}
static void picture_give_back(RECT *r, void *pixels) {
    LoadImage(r, pixels);   /* vram: give back. PE's own pixels, then the hold ends */
    pe_vram_unhold(&s_picture_hold);
}
static struct {
    PeImpMovieStream *stream;
    PeImpMovieStreamInfo info;
    uint8_t *rgb;
    uint16_t *pixels, *native_picture;
    uint32_t start_vblank, frame, hz, sector;
    SDL_AudioStream *audio;
    unsigned audio_rate, audio_channels;
    uint64_t audio_bytes;
    int audio_flushed;
} s_movie;
static uint16_t *s_picture;                            /* the room's picture as uploaded, kept for battles */
/* The room behind a battle: the trip's fight takes place in a PE room, but its picture is
 * swapped for the imported room's and PE's own view matrix for the room's camera, anchored so
 * Aya's place when the battle begins is where she stood in the room. Every native renderer
 * (actors, effects, cursors) reads that matrix, so they agree with the picture. PE's pages
 * and matrix come back when the battle ends. */
static struct {
    int armed, on, still;                              /* still: frames she hasn't moved */
    double room[3];                                    /* where she stood, room units */
    double anchor[3];                                  /* her PE position when the battle began */
    GteMatrix saved_view;
    s32 saved_distance;
    uint16_t *saved_pages;
    RenderLightColor light, saved_light;               /* the room's light (from the shell room), the PE room's */
    s8 tint_level, saved_tint_level;
    u8 shade, light_up, light_down;                    /* Aya's lighting in the room, given to every actor */
    s16 saved_sound_near, saved_sound_far;             /* G4: Akao_Calc3DPan depth bounds during off-map battle */
} s_backdrop;
static struct { int kind; double x, z; } s_marks[PE_RE_STAGE_MARKS];   /* draw_marks */
static RenderColorTrianglePacket s_mark_packets[2][PE_RE_STAGE_MARKS];
/* Electric bolts over the battle (the Sparkshot): host-unit ends, frames left, a jitter seed. */
enum { BOLTS = 4, BOLT_SEGMENTS = 10 };
static struct { double x0, z0, x1, z1; int left; unsigned seed; } s_bolts[BOLTS];
static RenderColorTrianglePacket s_bolt_packets[2][BOLTS][BOLT_SEGMENTS][4];
static unsigned s_bolt_frame;
static RoomMaskPacket *s_masks;
static size_t s_mask_count;
static uint8_t s_mask_groups[16];
static int s_placement_markers;
static int s_placement_meshes;
static int s_placement_idle;
static PeReEnemyPlacement s_placements[PE_RE_ENEMIES_MAX];
static uint32_t s_last_motion[PE_RE_ENEMIES_MAX];
static PeReSceneActor s_scene_actors[16];
static uint32_t s_bystanders, s_investigating;
/* Keep the last walk/idle sample through the victory pose and command menus. */
static struct { uint64_t clock; int moving, valid; } s_field_sample[PE_RE_ENEMIES_MAX];
void pe_re_stage_battle_bystanders(uint32_t slots, uint32_t alerts) {
    s_bystanders = slots;
    s_investigating = alerts;
}
static uint32_t s_hidden_actors;               /* placements out of the shown camera's area, by slot */
static int s_scene_count;
static int s_placement_count;
static RenderColorTrianglePacket s_marker_packets[2][PE_RE_ENEMIES_MAX][2];
static RenderColorTrianglePacket s_placeholder_packets[2][PE_RE_ENEMIES_MAX][2];
static RenderColorTrianglePacket s_mesh_packets[2][PE_RE_ENEMIES_MAX][FIELD_MESH_TRIANGLES];
typedef struct FieldTexturedTriangle {
    RenderNativeTag tag;
    RenderPacketColor color;
    uint16_t x0, y0;
    uint8_t u0, v0;
    uint16_t clut, x1, y1;
    uint8_t u1, v1;
    uint16_t page, x2, y2;
    uint8_t u2, v2;
    uint16_t pad;
} FieldTexturedTriangle;
PE1_STATIC_ASSERT(PE1_OFFSETOF(FieldTexturedTriangle, pad) == sizeof(RenderNativeTag) + 26,
                  field_textured_triangle_layout);
static FieldTexturedTriangle s_tex_packets[2][PE_RE_ENEMIES_MAX][FIELD_MESH_TRIANGLES];
/* Door_model_set's doors: each the room's object model, drawn rigid at its door's place. */
#define DOOR_TRIANGLES 256
/* A catalog model the stage draws rigid (a door, a scene object): read once per asset, its texture
 * uploaded on first draw. */
typedef struct FieldModelSlot {
    char asset[PE_IMP_ID_MAX];
    int loaded, squeezed;                   /* squeezed: attr2 0x2000 has moved its vertices */
    PeImpModel model;
    PeReTexRef texture;
    uint32_t texture_failed;                /* pe_re_tex_failed */
    unsigned first_page, first_palette;
    /* A scene object whose colours swap: its texture held with extra palette rows after its own, row
     * swap_from's 256 colours with the first 16 taken from block k (swap_rows of them); swap_model is
     * `model` with those rows (it shares the rest) */
    uint16_t (*swap_pal)[256];
    PeImpModel swap_model;
    int swap_from, swap_rows;
} FieldModelSlot;
static FieldModelSlot s_door_mesh[PE_RE_DOOR_MODELS];
/* The room's scene objects (ReHost.set_scene_objects): each drawn from its catalog model, kept per key */
#define OBJECT_TRIANGLES 6144
static FieldModelSlot s_object_mesh[PE_RE_SCENE_OBJECTS_MAX];
static PeReSceneObject s_objects[PE_RE_SCENE_OBJECTS_MAX];
static int s_object_count;
static PeReSurfacePiece s_object_pieces[PE_RE_SURFACE_PIECES_MAX];
static int s_object_piece_count;
static PeReDoorModelDraw s_doors[PE_RE_DOOR_MODELS];
static int s_door_count;
static FieldTexturedTriangle s_door_tex_packets[2][PE_RE_DOOR_MODELS][DOOR_TRIANGLES];
/* attr2 0x20 (DOOR.C Door_init's Divp.ndiv 3): each textured triangle drawn as an 8 x 8 grid of smaller
 * ones, each corner placed in the scene and projected, so the texture follows the depth */
#define DOOR_DIV 8
#define DOOR_DIV_PIECES 4096
static FieldTexturedTriangle s_door_div_packets[2][DOOR_DIV_PIECES];
static RenderColorTrianglePacket s_door_packets[2][PE_RE_DOOR_MODELS][DOOR_TRIANGLES];
static FieldTexturedTriangle s_object_tex_packets[2][OBJECT_TRIANGLES];
static RenderColorTrianglePacket s_object_packets[2][OBJECT_TRIANGLES];
enum { PART_FX_TRIANGLES = 128, PART_BURST_SHARDS = 12, PART_BURST_TICKS = 24 };
typedef struct {
    uint32_t seq;
    uint8_t spawned, settled;
    uint8_t slot, kind, part, action;
    uint8_t rgb[3];
    double x, y, z, vx, vy, vz, gravity, drag, floor_y;
    double rot[3], spin[3];
    double age;
    uint32_t last_vblank;
} StagePartFx;
static StagePartFx s_part_fx[PE_RE_PART_FX_MAX];
static int s_part_fx_count;
static FieldTexturedTriangle s_part_tex_packets[2][PE_RE_PART_FX_MAX][PART_FX_TRIANGLES];
static RenderColorTrianglePacket s_part_color_packets[2][PE_RE_PART_FX_MAX][PART_FX_TRIANGLES];
static PeReMirror s_mirror;
enum { MIRROR_TRIANGLES = 128 };
static RenderColorTrianglePacket s_mirror_packets[2][PE_RE_ENEMIES_MAX][MIRROR_TRIANGLES];
enum { FIELD_MESH_KINDS = 256 };
static int s_trace_scene;                      /* PE_TEST_RE_SCENE: log effect starts and scripted clip frames */
/* A model's atlas in the host's texture memory (the "texture_memory" service, pe_tex_api.h), in its
 * extra texture pages, so the game's own VRAM and the room's picture are left alone. The atlas is
 * halved to 8-bit texels, and its 128-pixel columns lie side by side, 32 words each: two to a texture
 * page. Held for PE's room: when it ends the host takes it back, and it is held again when next
 * drawn (field_texture_ready). */
typedef struct FieldTexture {
    PeTexHold hold;
    const PeImpModel *model;                   /* NULL: the slot is free */
    unsigned columns;
    char label[24];
} FieldTexture;

static FieldTexture s_field_textures[FIELD_TEXTURE_SLOTS];
/* Who holds them. Keep a PeReTexRef and ask field_texture_of or field_texture_ready each time: never
 * keep a FieldTexture pointer from one frame to the next, the table is cleared between rooms and fights. */
static PeReTexSlots s_texture_slots;
PE1_STATIC_ASSERT(FIELD_TEXTURE_SLOTS <= PE_RE_TEX_SLOTS_MAX, field_texture_slots_fit);
static uint16_t s_field_words[FIELD_TEX_COLUMNS * FIELD_TEX_COLUMN_WORDS * FIELD_TEX_HEIGHT];
/* Room effects are 4-bit pictures in texture memory too, small ones sharing a page. */
enum { EFFECT_BANK_SIZE = 24, EFFECT_PACKET_MAX = 256 };
static PeReTexRef s_texture_by_kind[FIELD_MESH_KINDS];
static uint8_t s_texture_failed[FIELD_MESH_KINDS];

static struct {
    PeImpModel model;
    int tried;
    int64_t foot_y;
    unsigned first_page, first_palette;
    int32_t legs, own_legs;                    /* looks like another person (a story pack): their legs and its own; else 0 */
    PeImpAnimation moves;
    int16_t ground_y[64];
    uint8_t ground_valid[64];
} s_field_mesh[FIELD_MESH_KINDS];
static struct {
    char asset[PE_IMP_ID_MAX];
    PeImpAnimation moves;
    unsigned kind;                             /* whose body they were loaded for */
} s_actor_bank[PE_RE_ENEMIES_MAX];

static struct {
    GteMatrix view;
    double eye[3], target[3];
    double right_x, right_z;
    int distance;
} s_camera;

static struct {
    PeRe2RoomCollision collision;
    double x, z, y;         /* y: the floor's height (floor n at -1800 n) */
    int yaw;
    int active;
    int ghost;              /* landed where the collision has no free floor: walk freely until clear */
    int floor;              /* the floor whose walls she meets; ramps change it */
    char room_id[PE_IMP_ID_MAX];
} s_walk;
static struct {
    PeImpBuf row;
    PeImpBuf fall_row;
    PeImpBuf land_row;
    unsigned frame, frames, land_frame;
    unsigned fall_start, fall_frames, land_start;
    int reverse, down;
    double x, z;
    double fall_y0, fall_y1;
    int floor;
} s_climb;
static struct {
    char asset[PE_IMP_ID_MAX];
    unsigned move, player, frames, frame;
    int active, loop, reverse, failed;
    PeImpBuf row;
} s_player_clip;

static int s_scene_locked, s_scene_pose, s_scene_reverse;
static unsigned s_scene_frame;

static PeReWalkAxes s_walk_input;   /* which camera's axes the stick walks by (pe_re_walk_axes.h) */

static void free_masks(void) {
    free(s_masks);
    s_masks = NULL;
    s_mask_count = 0;
}

/* RE2 RID stores distance in the upper half of the projection word, in Q7 pixels.
 * Build a right/down/forward basis in the games' shared Y-down convention. */
static void prepare_camera(const PeImpRoomView *view) {
    s_camera.distance = 0;
    if (view->game != PE_IMP_RE2) return;
    int distance = view->projection >> 23;
    double x = (double)view->target[0] - view->eye[0];
    double y = (double)view->target[1] - view->eye[1];
    double z = (double)view->target[2] - view->eye[2];
    double level = hypot(x, z), length = hypot(level, y);
    if (!distance || !length) return;
    double rx = level ? z / level : 1.0, rz = level ? -x / level : 0.0;
    s_camera.right_x = rx;
    s_camera.right_z = rz;
    for (int i = 0; i < 3; i++) s_camera.eye[i] = view->eye[i], s_camera.target[i] = view->target[i];
    double basis[3][3] = {
        {rx, 0, rz},
        {y * rz / length, level / length, -y * rx / length},
        {x / length, y / length, z / length}
    };
    for (int row = 0; row < 3; row++)
        for (int col = 0; col < 3; col++)
            s_camera.view.m[row][col] = (s16)lround(4096 * basis[row][col]);
    s_camera.distance = distance;
}

int pe_re_stage_camera_view(double eye[3], double target[3]) {
    if (!s_camera.distance) return 0;
    for (int i = 0; i < 3; i++) eye[i] = s_camera.eye[i], target[i] = s_camera.target[i];
    return 1;
}

static int blocked_here(double x, double z) {
    return pe_imp_re2_blocked_on(&s_walk.collision, (unsigned)s_walk.floor, x, z, AYA_ROOM_RADIUS);
}

/* Prefer the ground under the middle of the view. Try nearby points on
 * the floor to avoid spawning inside a desk, staircase, or railing. */
static int spawn_on_floor(void) {
    static const int offsets_y[] = {56, 72, 88, 40, 24, 4};
    static const int offsets_x[] = {0, -24, 24, -48, 48, -80, 80};
    const GteMatrix *m = &s_camera.view;
    int fallback = 0;
    double fx = 0, fz = 0;
    for (unsigned i = 0; i < sizeof offsets_y / sizeof *offsets_y; i++) {
        double sy = (double)offsets_y[i] / s_camera.distance;
        double ray_y = (m->m[2][1] + sy * m->m[1][1]) / 4096.0;
        if (fabs(ray_y) < 0.0001) continue;
        double depth = (s_walk.y - s_camera.eye[1]) / ray_y;      /* where the ray meets this floor */
        if (depth < 2200 || depth > 12000 * RE_UNITS_PER_PE_UNIT) continue;
        for (unsigned j = 0; j < sizeof offsets_x / sizeof *offsets_x; j++) {
            double sx = (double)offsets_x[j] / s_camera.distance;
            double x = s_camera.eye[0] + depth * (m->m[2][0] + sy * m->m[1][0] + sx * m->m[0][0]) / 4096.0;
            double z = s_camera.eye[2] + depth * (m->m[2][2] + sy * m->m[1][2] + sx * m->m[0][2]) / 4096.0;
            if (!fallback) fallback = 1, fx = x, fz = z;
            if (blocked_here(x, z)) continue;
            s_walk.x = x;
            s_walk.z = z;
            s_walk.ghost = 0;
            s_walk.yaw = (int)lround(atan2(-s_camera.right_z, s_camera.right_x) * (2048.0 / acos(-1.0)));
            return 1;
        }
    }
    if (!fallback) return 0;
    /* No free floor in view (the collision knows the ground floor only): stand on the first floor
     * point in view and walk without collision until clear, as after a door. */
    s_walk.x = fx, s_walk.z = fz, s_walk.ghost = 1;
    s_walk.yaw = (int)lround(atan2(-s_camera.right_z, s_camera.right_x) * (2048.0 / acos(-1.0)));
    return 1;
}

static void walk_forget(void) { pe_re_walk_axes_reset(&s_walk_input); }   /* the next walk takes the camera on screen */

/* The stick on screen (a pad's buttons as a stick) and the camera on screen: a held stick keeps the
 * axes it walked by through a cut, the new camera's once it is let go or steered well away (the shared
 * rule in pe_re_walk_axes.c). */
static void walk_input(unsigned buttons, int analog_x, int analog_y) {
    double sx = analog_x, sy = analog_y;
    if (!analog_x && !analog_y) {
        sx = (buttons & FIELD_PAD_RIGHT ? 1 : 0) - (buttons & FIELD_PAD_LEFT ? 1 : 0);
        sy = (buttons & FIELD_PAD_DOWN ? 1 : 0) - (buttons & FIELD_PAD_UP ? 1 : 0);
    }
    pe_re_walk_axes_step(&s_walk_input, pe_re_walk_axes_rule(), sx, sy, s_camera.right_x, s_camera.right_z);
}

/* RE2 G.Player.Water, from the session each frame (a water zone sets it, 0 for none). */
static int s_player_water;
void pe_re_stage_set_player_water(int water) { s_player_water = water; }

/* PE walks 4 units a frame and runs 18 (field_movement.h), and the Movement page's fastest walk is three
 * times that, 12. By the step and not the button, since Always run swaps what the button means. */
#define RUN_STEP_MIN 15.0
static int s_player_running;
int pe_re_stage_player_running(void) { return s_player_running; }

/* One step of Aya in the room, dx dz in room units (the water's third already off). */
static void walk_step(double dx, double dz) {
    if (!dx && !dz) return;
    if (s_walk.ghost) {
        s_walk.x += dx, s_walk.z += dz;
        s_walk.ghost = blocked_here(s_walk.x, s_walk.z);
        if (!pe_imp_re2_ground(&s_walk.collision, s_walk.x, s_walk.z, &s_walk.y))
            s_walk.y = -(double)s_walk.floor * PE_RE2_FLOOR_HEIGHT;
    } else {
        pe_imp_re2_walk(&s_walk.collision, &s_walk.floor, &s_walk.x, &s_walk.y,
                        &s_walk.z, dx, dz, AYA_ROOM_RADIUS);
    }
}

/* The menu's tank controls: the playing game's numbers (pe_re_tank.h), NULL walks by the screen. */
static const PeReTankRule *s_tank_rule;
void pe_re_stage_set_tank_walk(const PeReTankRule *rule) {
    if (rule != s_tank_rule) walk_forget();
    s_tank_rule = rule;
}

/* PE's walk step (field_movement.h), the length a step back is a share of. */
#define WALK_STEP 4.0

/* Tank controls: the pad turns her and walks her the way she faces. PE's own step this frame gives the
 * length (walk or run, so Always run still counts); its way, by the screen, is ignored. */
static void tank_move(const FieldActor *aya, unsigned buttons, int analog_x, int analog_y) {
    const double nx = ((double)aya->pos_x - aya->base_x) * RE_UNITS_PER_PE_UNIT / 65536.0;
    const double nz = ((double)aya->pos_z - aya->base_z) * RE_UNITS_PER_PE_UNIT / 65536.0;
    const double native = hypot(nx, nz);
    const Combatant *core = pe_aya_core();
    PeReTankInput in = {
        .up = (buttons & FIELD_PAD_UP) != 0, .down = (buttons & FIELD_PAD_DOWN) != 0,
        .left = (buttons & FIELD_PAD_LEFT) != 0, .right = (buttons & FIELD_PAD_RIGHT) != 0,
        .stick_x = analog_x, .stick_y = analog_y,
        .running = native > RUN_STEP_MIN * RE_UNITS_PER_PE_UNIT,
        .life = core ? core->curHP : g_AyaSaveState.current_hp,
        .life_max = core ? core->maxHP : g_AyaSaveState.max_hp,
        .poisoned = core && (core->stateFlags & AYA_POISON_MASK) == AYA_POISON,
    };
    const PeReTankStep step = pe_re_tank_step(s_tank_rule, &in);
    s_walk.yaw = (s_walk.yaw + step.turn) & 4095;
    double length = 0;
    if (step.move == PE_RE_TANK_WALK || step.move == PE_RE_TANK_RUN) length = native;
    else if (step.move == PE_RE_TANK_BACK) length = -WALK_STEP * RE_UNITS_PER_PE_UNIT * s_tank_rule->back_share;
    if (step.move != PE_RE_TANK_STAND) s_player_running = step.move == PE_RE_TANK_RUN;
    if (!length) return;
    /* Facing 0 is -z, 1024 -x (as s_walk.yaw is read everywhere): forward is (-sin, -cos). */
    const double a = s_walk.yaw * FIELD_TURN_RADIANS;
    double dx = -sin(a) * length, dz = -cos(a) * length;
    if (s_player_water < (int)lround(s_walk.y) - 500) dx -= dx / 3, dz -= dz / 3;
    walk_step(dx, dz);
}

static int on_move(void *ctx, void *user) {
    (void)user;
    const FieldActor *aya = ctx;
    if (aya != g_PlayerEntity) return 0;
    if (s_movie.stream && !s_show) return 1;
    if (!s_show || !s_walk.active) return 0;
    const int free_field = pe_free_field();
    if (!free_field || s_backdrop.armed || pe_re_box_busy() || s_hold || s_scene_locked || s_climb.row.b) {
        walk_forget();
        return free_field;
    }
    int analog_x = g_PadPackets[0].leftX - 128, analog_y = g_PadPackets[0].leftY - 128;
    if ((g_PadPackets[0].header & 0xF000) != 0x7000 || (abs(analog_x) <= 16 && abs(analog_y) <= 16))
        analog_x = analog_y = 0;
    const unsigned buttons = g_FieldPadBits & (FIELD_PAD_UP | FIELD_PAD_DOWN | FIELD_PAD_LEFT | FIELD_PAD_RIGHT);
    if (s_tank_rule) {
        if (analog_x || analog_y || buttons) tank_move(aya, buttons, analog_x, analog_y);
        return 1;
    }
    walk_input(analog_x || analog_y ? 0 : buttons, analog_x, analog_y);
    if (analog_x || analog_y || buttons) {
        /* Recover the native walk/run step in screen axes. The native pad
         * mapping gives physical Up a positive local Z step. */
        double x = ((double)aya->pos_x - aya->base_x) * RE_UNITS_PER_PE_UNIT / 65536.0;
        double z = ((double)aya->pos_z - aya->base_z) * RE_UNITS_PER_PE_UNIT / 65536.0;
        if (x || z) s_player_running = hypot(x, z) > RUN_STEP_MIN * RE_UNITS_PER_PE_UNIT;
        const GteMatrix *basis = &g_GeomScroll.state.position.cameraBasis;
        double right = (basis->m[0][0] * x + basis->m[2][0] * z) / 4096.0;
        double forward = (basis->m[0][2] * x + basis->m[2][2] * z) / 4096.0;
        double dx = right * s_walk_input.right_x - forward * s_walk_input.right_z;
        double dz = right * s_walk_input.right_z + forward * s_walk_input.right_x;
        /* PLAYER.C pl_mv01-03 (walk, run, back): Spd_x - Spd_x / 3 while Water < Ground - 500, Y down.
         * PE's own step stands in for Spd_x, so the third comes off the step. */
        if (s_player_water < (int)lround(s_walk.y) - 500) dx -= dx / 3, dz -= dz / 3;
        if (dx || dz) {
            s_walk.yaw = (int)lround(atan2(-dx, -dz) * (2048.0 / acos(-1.0)));
            walk_step(dx, dz);
        }
    }
    return 1;
}

static void clear_climb(void) {
    free(s_climb.row.b);
    free(s_climb.fall_row.b);
    free(s_climb.land_row.b);
    memset(&s_climb, 0, sizeof s_climb);
}

static void clear_player_clip(void) {
    free(s_player_clip.row.b);
    memset(&s_player_clip, 0, sizeof s_player_clip);
}

static void climb_source_tree(const PeImpModel *model, int bone, int8_t *commands, int *count) {
    commands[(*count)++] = -1;
    commands[(*count)++] = (int8_t)bone;
    for (unsigned child = (unsigned)bone + 1; child < model->bones; child++)
        if (model->parent[child] == bone) climb_source_tree(model, (int)child, commands, count);
    commands[(*count)++] = -2;
}

static void re2_rotation(const int16_t angle[3], PeM3 out) {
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

static void climb_source_angles(const int16_t *sample, unsigned bones, int angles[][3]) {
    /* Convert RE2's XYZ Euler order and align RE2 +X with PE -Z. */
    const PeM3 basis = {{0, 0, 1}, {0, 1, 0}, {-1, 0, 0}};
    for (unsigned i = 0; i < bones; i++) {
        PeM3 rotation;
        re2_rotation(sample + 3 + 3 * i, rotation);
        if (i == 0) pe_imp_mm(basis, rotation, rotation);
        pe_imp_to_yxz(rotation, angles[i]);
    }
}

/* The game of the room shown: its id is the part of the room's id before ':' ("" before any room). */
static const char *room_game(char *out, size_t size) {
    const char *colon = strchr(s_walk.room_id, ':');
    const size_t n = colon ? (size_t)(colon - s_walk.room_id) : 0;
    snprintf(out, size, "%.*s", (int)(n < size ? n : size - 1), s_walk.room_id);
    return out;
}

static int retarget_re2_row(const char *asset, unsigned move_index, unsigned player,
                            unsigned expected_frames, PeImpBuf *out_row, unsigned *out_frames) {
    if (!g_PlayerEntity || !g_PlayerEntity->action_data) return 0;
    const RenderObjectEntity *aya = &g_PlayerEntity->render_object;
    RenderAnimationDataHeader *pose = g_PlayerEntity->action_data;
    if (!aya->header || !aya->matrix_commands || !aya->parts ||
        aya->header->part_count > PE_IMP_PARTS_MAX || pose->last_bone_index >= aya->header->part_count) return 0;
    const int parts = aya->header->part_count;
    /* Live room Aya can use a different mesh and skeleton than the model viewer. */
    const unsigned channels = 3 + 3 * (pose->last_bone_index + 1u);
    const PeImpBuf idle_row = {(uint8_t *)pose, sizeof *pose + channels * 4 * ((pose->frame_count >> 1) + 1u)};
    PeImpFrame idle;
    if (pe_imp_anim_frame(&idle_row, 0, (s16)g_PlayerEntity->anim.parts.integer, &idle)) return 0;

    char game[16], model_id[PE_IMP_ID_MAX];
    const PeReGamePack *pack = pe_re_game_pack(room_game(game, sizeof game));
    const char *player_asset = !pack ? NULL : pack->extra_player_asset && player == pack->extra_player ?
                               pack->extra_player_asset : pack->player_assets[player ? 1 : 0];
    if (!player_asset) return 0;
    snprintf(model_id, sizeof model_id, "%s:%s", game, player_asset);
    char why[160];
    PeImpModel model = {0};
    PeImpAnimation animation = {0};
    int (*packed)[3] = NULL;
    double (*root)[3] = NULL;
    int ok = 0;
    if (pe_imp_catalog_model(s_store, model_id, &model, why, sizeof why) ||
        pe_imp_catalog_animation(s_store, asset, &animation, why, sizeof why)) {
        pe_mod_log("pe_re_play", "player clip asset %s: %s", asset, why);
        goto done;
    }
    static const int16_t parent[] = {-1, 0, 1, 2, 3, 1, 5, 6, 0, 0, 9, 10, 0, 12, 13};
    if (model.bones != sizeof parent / sizeof *parent || memcmp(model.parent, parent, sizeof parent) ||
        animation.bones != model.bones || move_index >= animation.moves) goto done;
    const PeImpMove *move = &animation.move[move_index];
    if (!move->frames || (expected_frames && move->frames != expected_frames)) goto done;
    const unsigned nframes = move->frames;
    int8_t commands[3 * PE_IMP_PARTS_MAX];
    PeImpMd from = {.parts = model.bones, .cmds = commands};
    PeImpMd to = {.parts = parts, .ncmds = aya->header->matrix_command_bytes, .cmds = aya->matrix_commands};
    for (unsigned i = 0; i < model.bones; i++) {
        if (model.parent[i] >= (int)i) goto done;
        if (model.parent[i] == -1) climb_source_tree(&model, i, commands, &from.ncmds);
        if (i < model.parts) from.ptab[i].vc = model.part[i].tris + model.part[i].quads;
    }
    for (int i = 0; i < parts; i++) to.ptab[i].vc = aya->parts[i].vertex_count;
    /* RE2 has no separate pelvis bone and its head branches from the root.
     * Use the shared PE chain decoder for Aya and the verified RE2 layout. */
    PeImpChain chains[CH_COUNT];
    PeImpMap map;
    if (pe_imp_chains(&to, chains)) {
        pe_mod_log("pe_re_play", "retarget target does not have the expected Aya bone chains");
        goto done;
    }
    for (int i = 0; i < PE_IMP_PARTS_MAX; i++) map.map[i] = -1;
    map.map[chains[CH_ROOT].p[0]] = 0;
    map.map[chains[CH_CHEST].p[0]] = 0;
    map.map[chains[CH_PELVIS].p[0]] = 1;
    map.map[chains[CH_HEAD].p[chains[CH_HEAD].n - 1]] = 8;
    static const unsigned limbs[] = {CH_ARMA, CH_ARMB, CH_LEGA, CH_LEGB};
    /* In RE2's human skeleton, legs (2..4, 5..7) branch from pelvis (1),
     * and arms (9..11, 12..14) branch from chest/root (0). */
    static const int first[] = {9, 12, 2, 5};
    for (unsigned i = 0; i < 4; i++) {
        const PeImpChain *chain = &chains[limbs[i]];
        const int skip = i < 2 && chain->n > 3;
        const int expected_root = i < 2 ? 0 : 1; /* arms branch from chest (0), legs from pelvis (1) */
        for (int bone = 0; bone < 3 && bone + skip < chain->n; bone++) {
            const int src = first[i] + bone;
            if (bone == 0 && model.parent[src] != expected_root) {
                pe_mod_log("pe_re_play", "retarget bone %d parent %d != expected %d",
                           src, model.parent[src], expected_root);
                goto done;
            }
            map.map[chain->p[bone + skip]] = src;
        }
    }
    packed = calloc((size_t)nframes * (size_t)parts, sizeof *packed);
    root = calloc(nframes, sizeof *root);
    if (!packed || !root) goto done;
    int input[PE_IMP_PARTS_MAX][3];
    PeM3 source_rest[PE_IMP_PARTS_MAX], target_rest[PE_IMP_PARTS_MAX];
    uint8_t source_has[PE_IMP_PARTS_MAX], target_has[PE_IMP_PARTS_MAX];
    PeImpCorr correction = {0};
    /* Use the opening pose to calibrate each joint against the live PE
     * skeleton. RE2 and PE meshes use different axes for the same bones. */
    climb_source_angles(move->data, model.bones, input);
    pe_imp_world_rotations(&from, input, model.bones, source_rest, source_has);
    pe_imp_world_rotations(&to, idle.ang, idle.n, target_rest, target_has);
    for (int i = 0; i < parts; i++) {
        int source = map.map[i];
        if (source < 0 || !source_has[source] || !target_has[i]) continue;
        PeM3 inverse;
        pe_imp_transpose(source_rest[source], inverse);
        pe_imp_mm(inverse, target_rest[i], correction.m[i]);
        correction.has[i] = 1;
    }
    for (unsigned f = 0; f < nframes; f++) {
        const int16_t *sample = move->data + f * (3 + 3 * model.bones);
        climb_source_angles(sample, model.bones, input);
        pe_imp_retarget_world(&from, input, model.bones, &to, &map, idle.ang, idle.n,
                              &correction, NULL, packed + f * parts);
        for (int k = 0; k < 3; k++) root[f][k] = idle.tr[k];
        /* RE2 faces local +X and Aya faces local -Z. */
        root[f][0] += (sample[2] - move->data[2]) / s_scale;
        root[f][1] += (sample[1] - move->data[1]) / s_scale;
        root[f][2] -= (sample[0] - move->data[0]) / s_scale;
    }
    const uint16_t hit[] = {pose->object_value74, pose->object_value76, pose->object_value78, pose->object_value7c};
    ok = !pe_imp_encode_row(nframes, root, packed, parts, hit, out_row);
    if (ok && out_frames) *out_frames = nframes;
done:
    free(packed);
    free(root);
    pe_imp_model_free(&model);
    pe_imp_animation_free(&animation);
    return ok;
}

static int climb_row(const char *asset, unsigned player, unsigned *out_frames) {
    /* The human one-level climb in pl_mv08 uses room move 6 (typically 50 frames, landing at 29). */
    return retarget_re2_row(asset, 6, player, 0, &s_climb.row, out_frames);
}

static int climb_surface(const PeRe2Collider *c, int floor) {
    const int top = ((c->type >> 6) & 31) * PE_RE2_FLOOR_HEIGHT + (c->type >> 11) * 100;
    return c->shape == 9 && (c->id & 0x8000) && (c->floors & (1u << floor)) &&
           top == (floor + 1) * PE_RE2_FLOOR_HEIGHT;
}

static int climb_down_zone(const PeRe2Collider *c, int floor) {
    return c->shape == 10 && (c->id & 0x8000) && (c->floors & (1u << floor));
}

/* Check if (x, z) stands in front of box c's near edge when facing cardinal dir (0:+X, 1024:-Z, 2048:-X, 3072:+Z).
 * On match, writes a landing point inside c on `dest_floor` clear of walls. */
static int climb_into_box(const PeRe2Collider *c, double x, double z, int dir, unsigned dest_floor,
                          int allow_deep_offsets, double *land_x, double *land_z) {
    const double reach = AYA_ROOM_RADIUS + 420.0;
    const double perp_pad = 150.0;
    double dist, edge, depth, perp, p0, p1;
    int horiz, sign;
    if (dir == 0) { horiz = 1; sign = 1; edge = c->x0; depth = c->x1 - c->x0; dist = c->x0 - x; perp = z; p0 = c->z0; p1 = c->z1; }
    else if (dir == 2048) { horiz = 1; sign = -1; edge = c->x1; depth = c->x1 - c->x0; dist = x - c->x1; perp = z; p0 = c->z0; p1 = c->z1; }
    else if (dir == 1024) { horiz = 0; sign = -1; edge = c->z1; depth = c->z1 - c->z0; dist = z - c->z1; perp = x; p0 = c->x0; p1 = c->x1; }
    else { horiz = 0; sign = 1; edge = c->z0; depth = c->z1 - c->z0; dist = c->z0 - z; perp = x; p0 = c->x0; p1 = c->x1; }
    if (dist < -120.0 || dist > reach || perp < p0 - perp_pad || perp > p1 + perp_pad) return 0;
    double lp = perp;
    if (p1 - p0 >= 2.0 * AYA_ROOM_RADIUS) lp = fmin(p1 - AYA_ROOM_RADIUS, fmax(p0 + AYA_ROOM_RADIUS, lp));
    else lp = (p0 + p1) * 0.5;
    static const double extra[] = {120.0, 260.0, 420.0};
    const int tries = allow_deep_offsets ? 3 : 2;
    for (int t = 0; t < tries; t++) {
        double inset = AYA_ROOM_RADIUS + extra[t];
        if (depth > 0.0 && inset > depth * 0.5 && !allow_deep_offsets) inset = depth * 0.5;
        const double along = edge + sign * inset;
        const double lx = horiz ? along : lp, lz = horiz ? lp : along;
        if (!pe_imp_re2_blocked_on(&s_walk.collision, dest_floor, lx, lz, AYA_ROOM_RADIUS)) {
            *land_x = lx, *land_z = lz;
            return 1;
        }
    }
    return 0;
}

/* Fallback for elevated shape-9 platforms without an adjacent shape-10 drop-off box:
 * check if (x, z) stands on c facing off its far edge, landing cleanly outside c on floor - 1. */
static int climb_off_box(const PeRe2Collider *c, double x, double z, int dir, unsigned dest_floor,
                         double *land_x, double *land_z) {
    const double pad = AYA_ROOM_RADIUS + 200.0;
    if (x < c->x0 - pad || x > c->x1 + pad || z < c->z0 - pad || z > c->z1 + pad) return 0;
    double dist, edge, perp, p0, p1;
    int horiz, sign;
    if (dir == 0) { horiz = 1; sign = 1; edge = c->x1; dist = c->x1 - x; perp = z; p0 = c->z0; p1 = c->z1; }
    else if (dir == 2048) { horiz = 1; sign = -1; edge = c->x0; dist = x - c->x0; perp = z; p0 = c->z0; p1 = c->z1; }
    else if (dir == 1024) { horiz = 0; sign = -1; edge = c->z0; dist = z - c->z0; perp = x; p0 = c->x0; p1 = c->x1; }
    else { horiz = 0; sign = 1; edge = c->z1; dist = c->z1 - z; perp = x; p0 = c->x0; p1 = c->x1; }
    if (dist < -200.0 || dist > AYA_ROOM_RADIUS + 480.0 || perp < p0 - 150.0 || perp > p1 + 150.0) return 0;
    static const double extra[] = {120.0, 260.0, 420.0};
    for (int t = 0; t < 3; t++) {
        const double along = edge + sign * (AYA_ROOM_RADIUS + extra[t]);
        const double lx = horiz ? along : perp, lz = horiz ? perp : along;
        if (!pe_imp_re2_blocked_on(&s_walk.collision, dest_floor, lx, lz, AYA_ROOM_RADIUS)) {
            *land_x = lx, *land_z = lz;
            return 1;
        }
    }
    return 0;
}

int pe_re_stage_climb(int pressed, const char *asset, unsigned player) {
    if (s_climb.row.b) {
        ++s_climb.frame;
        if (s_climb.down && !s_climb.reverse) {
            if (s_climb.frame == s_climb.fall_start) {
                s_walk.x = s_climb.x, s_walk.z = s_climb.z, s_walk.floor = s_climb.floor;
                s_walk.y = s_climb.fall_y0;
            } else if (s_climb.frame > s_climb.fall_start && s_climb.frame < s_climb.land_start && s_climb.fall_frames) {
                const double t = (double)(s_climb.frame - s_climb.fall_start) / (double)s_climb.fall_frames;
                s_walk.y = s_climb.fall_y0 + (s_climb.fall_y1 - s_climb.fall_y0) * (t * t);
            } else if (s_climb.frame == s_climb.land_start) {
                s_walk.y = s_climb.fall_y1;
            }
        } else if (s_climb.frame == s_climb.land_frame) {
            s_walk.x = s_climb.x, s_walk.z = s_climb.z, s_walk.floor = s_climb.floor;
            s_walk.y = -(double)s_walk.floor * PE_RE2_FLOOR_HEIGHT;
        }
        if (s_climb.frame < s_climb.frames) return 1;
        s_walk.x = s_climb.x, s_walk.z = s_climb.z, s_walk.floor = s_climb.floor;
        s_walk.y = -(double)s_walk.floor * PE_RE2_FLOOR_HEIGHT;
        clear_climb();
        return 2;
    }
    if (!pressed || !*asset || !s_show || !s_walk.active || s_hold || s_walk.floor < 0 || s_walk.floor >= 31) return 0;
    const int dir = (s_walk.yaw + 1024 + 512) & 0xc00;
    double landing_x = 0.0, landing_z = 0.0;
    /* 1. Climb UP onto an adjacent elevated platform (floor -> floor + 1). */
    for (unsigned i = 0; i < s_walk.collision.count; i++) {
        const PeRe2Collider *c = &s_walk.collision.entries[i];
        if (!climb_surface(c, s_walk.floor)) continue;
        if (!climb_into_box(c, s_walk.x, s_walk.z, dir, (unsigned)s_walk.floor + 1, 0, &landing_x, &landing_z)) continue;
        unsigned nframes = 0;
        if (!climb_row(asset, player, &nframes) || !nframes) {
            clear_climb();                         /* a row made with no frames would read as climbing */
            pe_mod_log("pe_re_play", "cannot retarget climb %s move 6 for player %u", asset, player);
            return 0;
        }
        s_walk.yaw = pe_re_facing_of(dir);
        s_climb.x = landing_x, s_climb.z = landing_z, s_climb.floor = s_walk.floor + 1;
        s_climb.frames = nframes * 2u;
        s_climb.land_frame = (nframes == 50u ? 29u : (nframes * 29u / 50u)) * 2u;
        s_climb.reverse = 0;
        s_climb.down = 0;
        walk_forget();
        pe_mod_log("pe_re_play", "climb %s move 6 (%u frames): floor %d to %d", asset, nframes, s_walk.floor, s_climb.floor);
        return 1;
    }
    /* 2. Climb DOWN off an elevated platform (floor -> floor - 1). */
    if (s_walk.floor > 0) {
        int found = 0;
        for (unsigned i = 0; i < s_walk.collision.count && !found; i++) {
            const PeRe2Collider *c = &s_walk.collision.entries[i];
            if (climb_down_zone(c, s_walk.floor) &&
                climb_into_box(c, s_walk.x, s_walk.z, dir, (unsigned)(s_walk.floor - 1), 1, &landing_x, &landing_z))
                found = 1;
        }
        for (unsigned i = 0; i < s_walk.collision.count && !found; i++) {
            const PeRe2Collider *c = &s_walk.collision.entries[i];
            if (climb_surface(c, s_walk.floor - 1) &&
                climb_off_box(c, s_walk.x, s_walk.z, dir, (unsigned)(s_walk.floor - 1), &landing_x, &landing_z))
                found = 1;
        }
        if (found) {
            unsigned jump_frames = 0, fall_frames_anim = 0, land_frames = 0;
            if (retarget_re2_row(asset, 7, player, 0, &s_climb.row, &jump_frames) && jump_frames >= 2) {
                retarget_re2_row(asset, 8, player, 0, &s_climb.fall_row, &fall_frames_anim);
                retarget_re2_row(asset, 9, player, 0, &s_climb.land_row, &land_frames);
                /* Move 7 frames 0..N-2 step off the ledge; at N-1 RE2 snaps to floor - 1 mid-air,
                 * falls smoothly to floor - 1, then plays move 9 (landing crouch -> stand). */
                const unsigned step_off = (jump_frames - 1u) * 2u;
                const unsigned drop_ticks = 12u;
                const unsigned land_ticks = land_frames ? land_frames * 2u : 0u;
                s_walk.yaw = pe_re_facing_of(dir);
                s_climb.x = landing_x, s_climb.z = landing_z, s_climb.floor = s_walk.floor - 1;
                s_climb.down = 1;
                s_climb.reverse = 0;
                s_climb.fall_start = step_off;
                s_climb.fall_frames = drop_ticks;
                s_climb.land_start = step_off + drop_ticks;
                s_climb.frames = s_climb.land_start + land_ticks;
                s_climb.fall_y0 = -(double)s_walk.floor * PE_RE2_FLOOR_HEIGHT + 476.0;
                s_climb.fall_y1 = -(double)s_climb.floor * PE_RE2_FLOOR_HEIGHT;
                walk_forget();
                pe_mod_log("pe_re_play", "climb down %s move 7+%s9: floor %d to %d",
                           asset, s_climb.fall_row.b ? "8+" : "", s_walk.floor, s_climb.floor);
                return 1;
            }
            clear_climb();                         /* move 7 may have been made, too short to use */
            unsigned nframes = 0;
            if (!climb_row(asset, player, &nframes) || !nframes) {
                clear_climb();
                pe_mod_log("pe_re_play", "cannot retarget climb down %s for player %u", asset, player);
                return 0;
            }
            /* Reversing move 6 steps backwards off the ledge, so face toward the ledge. */
            s_walk.yaw = pe_re_facing_of((dir + 2048) & 4095);
            s_climb.x = landing_x, s_climb.z = landing_z, s_climb.floor = s_walk.floor - 1;
            s_climb.frames = nframes * 2u;
            s_climb.land_frame = (nframes == 50u ? 21u : (nframes * 21u / 50u)) * 2u;
            s_climb.reverse = 1;
            s_climb.down = 1;
            walk_forget();
            pe_mod_log("pe_re_play", "climb down %s move 6 (rev): floor %d to %d", asset, s_walk.floor, s_climb.floor);
            return 1;
        }
    }
    return 0;
}

/* PE's room scripts draw her at a size of their own (FieldActor.move_speed, 0x1000 whole: the Carnegie
 * Hall lobby's is 0.8), and that would come along into every RE room. Whole here, the room's back after. */
#define WHOLE_SIZE 0x1000
static unsigned short s_host_actor_size;    /* the PE room's, 0 none kept */
static void whole_size(void) {
    FieldActor *aya = g_PlayerEntity;
    if (!aya || !s_show || aya->move_speed == WHOLE_SIZE) return;
    s_host_actor_size = aya->move_speed;
    aya->move_speed = WHOLE_SIZE;
}
static void host_size_back(void) {
    if (s_host_actor_size && g_PlayerEntity) g_PlayerEntity->move_speed = s_host_actor_size;
    s_host_actor_size = 0;
}

static int on_player_scene_render(void *ctx, void *user) {
    (void)user;
    const PeHookActorDraw *draw = ctx;
    FieldActor *aya = draw->actor;
    if (aya && aya == g_PlayerEntity) whole_size();
    const int clip = !s_climb.row.b && s_player_clip.active && s_player_clip.row.b;
    if ((!s_climb.row.b && !clip && !s_scene_locked) || !aya || aya != g_PlayerEntity) return 0;
    RenderAnimationDataHeader *row = NULL;
    unsigned frame = 0;
    if (s_climb.row.b) {
        if (s_climb.down && !s_climb.reverse && s_climb.frame >= s_climb.land_start && s_climb.land_row.b) {
            row = (RenderAnimationDataHeader *)s_climb.land_row.b;
            frame = (s_climb.frame - s_climb.land_start) / 2;
        } else if (s_climb.down && !s_climb.reverse && s_climb.frame >= s_climb.fall_start) {
            if (s_climb.fall_row.b) {
                row = (RenderAnimationDataHeader *)s_climb.fall_row.b;
                frame = ((s_climb.frame - s_climb.fall_start) / 2) % (row->frame_count ? row->frame_count : 1);
            } else {
                row = (RenderAnimationDataHeader *)s_climb.row.b;
                frame = row->frame_count > 1 ? row->frame_count - 2 : 0;
            }
        } else {
            row = (RenderAnimationDataHeader *)s_climb.row.b;
            frame = s_climb.frame / 2;
            if (s_climb.down && !s_climb.reverse && row->frame_count > 1 && frame >= row->frame_count - 1)
                frame = row->frame_count - 2;
            if (frame >= row->frame_count) frame = row->frame_count - 1;
            if (s_climb.reverse) frame = row->frame_count - 1 - frame;
        }
        if (row && frame >= row->frame_count) frame = row->frame_count - 1;
    } else if (clip) {
        row = (RenderAnimationDataHeader *)s_player_clip.row.b;
        frame = s_player_clip.loop ? s_player_clip.frame % row->frame_count :
                s_player_clip.frame < row->frame_count ? s_player_clip.frame : row->frame_count - 1;
        if (s_player_clip.reverse) frame = row->frame_count - 1 - frame;
    } else {
        row = g_GameState.bank_rows[0][s_scene_pose];
        if (row && row->frame_count) {
            frame = (s_scene_frame / 2) % row->frame_count;
            if (s_scene_reverse) frame = row->frame_count - 1 - frame;
        }
    }
    RenderObjectEntity *object = &aya->render_object;
    if (!row || !row->frame_count || !object->header || row->last_bone_index >= object->header->part_count) return 0;
    uint32_t *view = (uint32_t *)draw->view;
    Render_InitRoomPrimState(object);
    Anim_BuildRotationMatrices(object, row, frame);
    Render_TransformVertices(object);
    Render_TransformSkinnedVertices(object, view);
    Render_TransformMorphVertices(object, view);
    PeModelTextures_Actor(aya);
    Render_DrawEntity(object, view);
    return 1;
}

/* Aya's battle moves against the imported room's walls, not the PE room's under it: once she has
 * settled, the PE room's floor checks leave her (flag 0x80, Entity_UpdateList), and each frame her
 * step, taken into the room by the backdrop's mapping, slides along the room's collision as her
 * field walk does. Otherwise the PE room's own floor bounded her battle, a different shape. */
static struct { int on, own_flag; double x, z; } s_battle_walk;
static const PeImpRoomLogic *s_logic;   /* the shown room's logic: its camera zones, for a battle's camera */

static void battle_walk_off(void) {
    if (s_battle_walk.on && g_PlayerEntity && !s_battle_walk.own_flag) g_PlayerEntity->flags &= ~0x80u;
    /* she stays where the battle left her in the room (it may have taken her into another camera) */
    if (s_battle_walk.on) s_walk.x = s_battle_walk.x, s_walk.z = s_battle_walk.z;
    s_battle_walk.on = 0;
}

/* The battle's camera follows her across the room's camera zones, as her field walk does
 * (docs/RE_PLAY_BATTLES.md, D6; the director takes this decision over in phase 4's hookup). */
/* A camera that couldn't be drawn isn't read, decoded and logged again every frame while Aya stays in it */
static PeCostGate s_battle_camera_gate;
static void battle_follow(void) {
    if (!s_logic) return;
    const double x = s_battle_walk.on ? s_battle_walk.x : s_walk.x, z = s_battle_walk.on ? s_battle_walk.z : s_walk.z;
    const int camera = pe_re_camera_at(s_logic, s_view, s_walk.floor, x, z);
    if (camera == s_view) return;
    const uint64_t key = pe_cost_gate_key(s_walk.room_id, (uint32_t)camera);
    if (!pe_cost_gate_open(&s_battle_camera_gate, key)) return;
    const int from = s_view;
    const int ok = !pe_re_stage_battle_camera(camera);
    pe_cost_gate_result(&s_battle_camera_gate, key, ok);
    if (ok) pe_mod_log(NULL, "re play: battle camera %d -> %d", from, camera);
}

static void battle_walk(FieldActor *aya) {
    const double k = RE_UNITS_PER_PE_UNIT;
    const double x = s_backdrop.room[0] + (aya->pos_x / 65536.0 - s_backdrop.anchor[0]) * k;
    const double z = s_backdrop.room[2] + (aya->pos_z / 65536.0 - s_backdrop.anchor[2]) * k;
    if (!s_battle_walk.on) {
        s_battle_walk.on = 1, s_battle_walk.own_flag = (aya->flags & 0x80) != 0;
        aya->flags |= 0x80;
        s_battle_walk.x = x, s_battle_walk.z = z;
        return;
    }
    const double dx = x - s_battle_walk.x, dz = z - s_battle_walk.z;
    if (dx == 0 && dz == 0) return;
    double wx = s_battle_walk.x, wz = s_battle_walk.z;
    pe_imp_re2_slide_on(&s_walk.collision, (unsigned)s_walk.floor, &wx, &wz, dx, dz, AYA_ROOM_RADIUS);
    s_battle_walk.x = wx, s_battle_walk.z = wz;
    if (wx != x || wz != z) {                         /* a wall: where the slide left her */
        aya->pos_x = (int)lround((s_backdrop.anchor[0] + (wx - s_backdrop.room[0]) / k) * 65536.0);
        aya->pos_z = (int)lround((s_backdrop.anchor[2] + (wz - s_backdrop.room[2]) / k) * 65536.0);
    }
}

/* PE's drop shadows (an actor's flag 0x400 turns its shadow off) lie on the host room's floor, not
 * the room in the picture: a dark patch under Aya and the enemies. Off for every actor while the
 * battle is in front of the room; the ones this turned off get theirs back after it. */
#define SHADOWLESS_MAX 32
static const FieldActor *s_shadowless[SHADOWLESS_MAX];
static int s_shadowless_n;

static void shadows_off(void) {
    for (FieldActor *a = g_FieldActorListHead; a; a = a->next) {
        if (a->flags & 0x400) continue;
        if (s_shadowless_n >= SHADOWLESS_MAX) return;
        a->flags |= 0x400;
        s_shadowless[s_shadowless_n++] = a;
    }
}

static void shadows_back(void) {
    for (FieldActor *a = g_FieldActorListHead; a; a = a->next)
        for (int i = 0; i < s_shadowless_n; i++)
            if (s_shadowless[i] == a) { a->flags &= ~0x400u; break; }
    s_shadowless_n = 0;
}

/* PE turns the pad into a direction from its camera's base angles, which the host room's scripts set
 * for the host's cameras. In battle the picture is the room's camera: up is into its picture. Through a
 * camera cut the angles follow the shared rule the field walk uses (pe_re_walk_axes.c): a held stick
 * keeps its heading, the new camera's applies once it is let go or steered well away. The host's angles
 * come back after the battle. */
static struct { int saved, on; u16 digital, analog; PeReWalkAxes axes; } s_battle_angle;

static void battle_angles(void) {
    GeomScrollCoordinates *c = &g_GeomScroll.state.position;
    if (!s_battle_angle.saved) {
        s_battle_angle.digital = c->baseAngleDigital, s_battle_angle.analog = c->baseAngleAnalog;
        s_battle_angle.saved = 1;
        pe_re_walk_axes_reset(&s_battle_angle.axes);
    }
    if (!s_camera.distance) return;
    double sx = 0, sy = 0;
    const int ax = (int)g_PadPackets[0].leftX - 128, ay = (int)g_PadPackets[0].leftY - 128;
    if ((g_PadPackets[0].header & 0xF000) == 0x7000 && (abs(ax) > 48 || abs(ay) > 48)) sx = ax, sy = ay;
    else {
        sx = (g_FieldPadBits & FIELD_PAD_RIGHT ? 1 : 0) - (g_FieldPadBits & FIELD_PAD_LEFT ? 1 : 0);
        sy = (g_FieldPadBits & FIELD_PAD_DOWN ? 1 : 0) - (g_FieldPadBits & FIELD_PAD_UP ? 1 : 0);
    }
    pe_re_walk_axes_step(&s_battle_angle.axes, pe_re_walk_axes_rule(), sx, sy, s_camera.right_x, s_camera.right_z);
    const PeReWalkAxes *a = &s_battle_angle.axes;
    const u16 yaw = (u16)((int)lround(atan2(-a->right_z, a->right_x) * (2048.0 / acos(-1.0))) & 4095);
    c->baseAngleDigital = c->baseAngleAnalog = yaw;
    s_battle_angle.on = 1;
}

static void battle_angles_back(void) {
    if (!s_battle_angle.saved) return;
    g_GeomScroll.state.position.baseAngleDigital = s_battle_angle.digital;
    g_GeomScroll.state.position.baseAngleAnalog = s_battle_angle.analog;
    s_battle_angle.saved = s_battle_angle.on = 0;
}

static void clear_field_texture(void);
static void free_door_meshes(void);

static GteMatrix backdrop_view_matrix(void) {
    GteMatrix v = s_camera.view;
    const double delta[3] = {
        (s_backdrop.room[0] - s_camera.eye[0]) / RE_UNITS_PER_PE_UNIT - s_backdrop.anchor[0],
        (s_backdrop.room[1] - s_camera.eye[1]) / RE_UNITS_PER_PE_UNIT - s_backdrop.anchor[1],
        (s_backdrop.room[2] - s_camera.eye[2]) / RE_UNITS_PER_PE_UNIT - s_backdrop.anchor[2]
    };
    for (int row = 0; row < 3; row++) {
        const s16 *m = v.m[row];
        v.t[row] = (s32)lround((m[0] * delta[0] + m[1] * delta[1] + m[2] * delta[2]) / 4096.0);
    }
    return v;
}

static void pe_re_scale(void);

static uint32_t s_backdrop_claim;   /* the picture's place in the game's texture memory, in battle */

static void backdrop_off(int restore) {
    battle_walk_off();
    battle_angles_back();
    if (!s_backdrop.on) return;
    shadows_back();
    if (restore) {
        GeomScrollCoordinates *c = &g_GeomScroll.state.position;
        if (c->matrixWords) *(GteMatrix *)c->matrixWords = s_backdrop.saved_view;
        if (c->projectionDistance) *c->projectionDistance = s_backdrop.saved_distance;
        c->lightTint = s_backdrop.saved_light, c->meshTintLevel = s_backdrop.saved_tint_level;
        g_GameState.bank_value_f8 = s_backdrop.saved_sound_near;
        g_GameState.bank_value_fa = s_backdrop.saved_sound_far;
        /* the room stays up through a battle: its current camera's picture (the battle may have
         * changed camera); else what the battle covered */
        const uint16_t *pages = s_show && s_picture ? s_picture : s_backdrop.saved_pages;
        if (pages) {
            RECT r = {VRAM_X, VRAM_Y, PIC_W, PIC_H};
            DrawSync(0);
            /* PE's own picture goes back only when the field never put one of RE-Play's there */
            if (pages == s_picture || s_original_picture) picture_upload(&r, (void *)pages);
            else picture_give_back(&r, (void *)pages);
            DrawSync(0);
            forget_scroll();
        }
    }
    free(s_backdrop.saved_pages);
    s_backdrop.saved_pages = NULL;
    pe_vram_release(&s_backdrop_claim);   /* the game's own pixels are back */
    s_backdrop.on = 0;
    pe_re_scale();
    s_bystanders = s_investigating = 0;
    memset(s_marks, 0, sizeof s_marks);
}

static void backdrop_on(const FieldActor *aya) {
    GeomScrollCoordinates *c = &g_GeomScroll.state.position;
    RECT r = {VRAM_X, VRAM_Y, PIC_W, PIC_H};
    if (!c->matrixWords || !c->projectionDistance || !s_picture) return;
    s_backdrop.anchor[0] = aya->pos_x / 65536.0;
    s_backdrop.anchor[1] = aya->pos_y / 65536.0;
    s_backdrop.anchor[2] = aya->pos_z / 65536.0;
    /* An off-map battle started in place (pe_anchor_battle) already placed Aya at her anchor. */
    s_backdrop.still = (aya->flags & 0x80) ? BACKDROP_SETTLE : 0;
    s_backdrop.saved_view = *(GteMatrix *)c->matrixWords;
    s_backdrop.saved_distance = *c->projectionDistance;
    s_backdrop.saved_light = c->lightTint, s_backdrop.saved_tint_level = c->meshTintLevel;
    s_backdrop.saved_sound_near = g_GameState.bank_value_f8;
    s_backdrop.saved_sound_far = g_GameState.bank_value_fa;
    /* G4: immediately publish the anchored RE2 view matrix and PE's standard 3D audio depth range
     * so Akao_Calc3DPan projects positional battle sounds accurately from frame 0 at the anchor. */
    *(GteMatrix *)c->matrixWords = backdrop_view_matrix();
    *c->projectionDistance = s_camera.distance;
    g_GameState.bank_value_f8 = 0x100;
    g_GameState.bank_value_fa = 0x800;
    /* T0-7: the picture writes over the game's own texture memory for the battle; the log says if
     * the battle loaded an image there or loads one there later (pe_vram_api.h) */
    pe_vram_release(&s_backdrop_claim);
    s_backdrop_claim = pe_vram_claim("re_play", "battle room picture", VRAM_X, VRAM_Y, PIC_W, PIC_H, PE_TEX_SCOPE_BATTLE);
    DrawSync(0);
    if ((s_backdrop.saved_pages = malloc(PIC_W * PIC_H * sizeof *s_backdrop.saved_pages)) != NULL) {
        StoreImage(&r, s_backdrop.saved_pages);
        DrawSync(0);
    }
    picture_upload(&r, s_picture);
    DrawSync(0);
    forget_scroll();
    s_backdrop.on = 1;
    pe_re_scale();
}

/* During the battle: the room's camera as PE's own, the screen held where the picture is; the
 * actors drawn through the same view (`out`). */
static void backdrop_camera(PeHookFieldCamera *out) {
    GeomScrollCoordinates *c = &g_GeomScroll.state.position;
    const GteMatrix v = backdrop_view_matrix();
    *(GteMatrix *)c->matrixWords = v;
    *(GteMatrix *)out->matrix = v;
    out->distance = s_camera.distance;
    out->player_only = 0;
    *c->projectionDistance = s_camera.distance;
    c->screenOffsetX = 160, c->screenOffsetY = 112;
    c->lightTint = s_backdrop.light, c->meshTintLevel = s_backdrop.tint_level;   /* lit as she was in the room */
    for (FieldActor *a = g_FieldActorListHead; a; a = a->next) {   /* not by the PE room's light zones */
        a->render_object.shade = s_backdrop.shade;
        a->render_object.lightPositiveY = s_backdrop.light_up;
        a->render_object.lightNegativeY = s_backdrop.light_down;
    }
}

int pe_re_stage_backdrop_arm(void) {
    if (!s_show || !s_walk.active || !s_picture || !s_camera.distance) return 0;
    backdrop_off(1);
    s_backdrop.room[0] = s_walk.x, s_backdrop.room[1] = s_walk.y, s_backdrop.room[2] = s_walk.z;
    s_backdrop.light = g_GeomScroll.state.position.lightTint;
    s_backdrop.tint_level = g_GeomScroll.state.position.meshTintLevel;
    if (g_PlayerEntity) {
        s_backdrop.shade = g_PlayerEntity->render_object.shade;
        s_backdrop.light_up = g_PlayerEntity->render_object.lightPositiveY;
        s_backdrop.light_down = g_PlayerEntity->render_object.lightNegativeY;
    }
    s_backdrop.armed = 1;
    return 1;
}

void pe_re_stage_backdrop_release(void) {
    backdrop_off(1);
    s_backdrop.armed = 0;
}

int pe_re_stage_backdrop_shown(void) { return s_backdrop.on; }

static int on_camera(void *ctx, void *user) {
    (void)user;
    PeHookFieldCamera *camera = ctx;
    const FieldActor *aya = camera->player;
    if (s_backdrop.armed) {
        const int battle = aya && pe_in_battle();
        if (battle && !s_backdrop.on) backdrop_on(aya);
        else if (!battle && s_backdrop.on) backdrop_off(1);
        if (s_backdrop.on) {
            shadows_off();                             /* joiners too, as they come */
            battle_angles();
            /* PE walks her to her battle place first (in a warped PE fight): follow her until she
             * stands still, but never drag the anchor once the player is moving her with the pad.
             * Her entry run can pause before it starts; until the battle clock runs (it starts when
             * the entry ends) she has not settled, or the room's walls would end the run short and
             * the entry would wait for her forever. */
            if (s_backdrop.still < BACKDROP_SETTLE) {
                const int pad_move = !(g_FieldMoveLock & 1) &&
                    ((g_FieldPadBits & (FIELD_PAD_UP | FIELD_PAD_DOWN | FIELD_PAD_LEFT | FIELD_PAD_RIGHT)) ||
                     ((g_PadPackets[0].header & 0xF000) == 0x7000 &&
                      (abs((int)g_PadPackets[0].leftX - 128) > 16 || abs((int)g_PadPackets[0].leftY - 128) > 16)));
                if (pad_move) {
                    s_backdrop.still = BACKDROP_SETTLE;
                } else {
                    const double x = aya->pos_x / 65536.0, y = aya->pos_y / 65536.0, z = aya->pos_z / 65536.0;
                    const int moved = x != s_backdrop.anchor[0] || y != s_backdrop.anchor[1] || z != s_backdrop.anchor[2];
                    s_backdrop.anchor[0] = x, s_backdrop.anchor[1] = y, s_backdrop.anchor[2] = z;
                    s_backdrop.still = moved || !g_BattleFrameCounter ? 0 : s_backdrop.still + 1;
                }
            }
            if (s_backdrop.still >= BACKDROP_SETTLE && s_walk.collision.count) {
                battle_walk((FieldActor *)aya);
                battle_follow();
            }
            backdrop_camera(camera);
            return 1;
        }
    }
    if (!s_show || !s_camera.distance || !aya || !s_walk.active) return 0;
    /* Only the render changes position. The native player stays at the
     * host location for its floor, contact checks, and save data. */
    double delta[3] = {
        (s_walk.x - s_camera.eye[0]) / RE_UNITS_PER_PE_UNIT - aya->pos_x / 65536.0,
        (s_walk.y - s_camera.eye[1]) / RE_UNITS_PER_PE_UNIT - aya->pos_y / 65536.0,
        (s_walk.z - s_camera.eye[2]) / RE_UNITS_PER_PE_UNIT - aya->pos_z / 65536.0
    };
    for (int row = 0; row < 3; row++) {
        const s16 *m = s_camera.view.m[row];
        s_camera.view.t[row] = (s32)lround((m[0] * delta[0] + m[1] * delta[1] + m[2] * delta[2]) / 4096.0);
    }
    camera->player_only = 1;
    camera->player_yaw = s_walk.yaw;
    *(GteMatrix *)camera->matrix = s_camera.view;
    camera->distance = s_camera.distance;
    if (s_room_light.active) {
        uint8_t rgb[3];
        if (!s_room_light_saved) {
            s_saved_room_light = g_GeomScroll.state.position.lightTint;
            s_room_light_saved = 1;
        }
        pe_re_light_sample(&s_room_light, s_walk.x, s_walk.y - 900.0, s_walk.z, rgb);
        g_GeomScroll.state.position.lightTint = (RenderLightColor){rgb[0], rgb[1], rgb[2]};
    } else if (s_room_light_saved) {
        restore_room_light();
    }
    return 1;
}

/* The right half begins at x=480 in VRAM, on the texture page at x=448.
 * Rectangles use the same texels and crop for the backdrop and the masks. */
static void picture_quad(RenderTexturedQuad *q, int x0, int y0, int x1, int y1) {
    memset(q, 0, sizeof *q);
    q->tag.length = 9;
    q->color.bytes.r = q->color.bytes.g = q->color.bytes.b = 128;
    q->color.bytes.code = 0x2C;
    int page_offset = x0 < PIC_SPLIT ? 0 : 128;
    q->tpage = (u16)(((VRAM_X + page_offset) / 64) | (VRAM_Y / 256) << 4 | 2 << 7);
    q->x0 = q->x2 = (u16)x0;
    q->x1 = q->x3 = (u16)x1;
    q->y0 = q->y1 = (u16)(y0 - PIC_TOP);
    q->y2 = q->y3 = (u16)(y1 - PIC_TOP);
    q->u0 = q->u2 = (u8)(x0 - page_offset);
    q->u1 = q->u3 = (u8)(x1 - page_offset);
    q->v0 = q->v1 = (u8)y0;
    q->v2 = q->v3 = (u8)y1;
}

/* A mask pixel's ordering step (pe_re_depth.h); ROOM_BACKGROUND_OT when it is behind the backdrop. */
static int mask_bucket(uint16_t pri_depth) {
    const PeReDepth d = pe_re_depth_pe1(RE_UNITS_PER_PE_UNIT);
    const int step = pe_re_depth_mask_step(&d, pri_depth, PE_RE_MASK_UNIT_RE2);
    return step < 0 ? ROOM_BACKGROUND_OT : step;
}

/* Group adjacent opaque pixels at the same depth into rectangles once per view.
 * Sample the background at the cutout coordinates so the mask is seamless when
 * no actor covers it, and needs no separate VRAM pages. */
static int build_masks(const PeImpImageSet *set, const PeImpRoomView *view, RoomMaskPacket **out, size_t *count) {
    if (!s_camera.distance || !view->mask_count) return 1;
    uint16_t *depths = malloc(PIC_W * PIC_H * sizeof *depths);
    if (!depths) return -1;
    int rc = pe_imp_room_foreground_depth_groups(set, (uint32_t)s_view, view, s_mask_groups, depths);
    size_t capacity = 0;
    if (rc) goto done;
    for (int y = PIC_TOP; y < PIC_TOP + FIELD_H; y++) {
        for (int x = 0; x < PIC_W; x++) {
            uint16_t depth = depths[y * PIC_W + x];
            int bucket = mask_bucket(depth);
            if (bucket >= ROOM_BACKGROUND_OT) continue;
            int edge = x < PIC_SPLIT ? PIC_SPLIT : PIC_W;
            int end_x = x + 1, end_y = y + 1;
            while (end_x < edge && depths[y * PIC_W + end_x] == depth) end_x++;
            size_t width = (size_t)(end_x - x) * sizeof *depths;
            while (end_y < PIC_TOP + FIELD_H && !memcmp(depths + y * PIC_W + x, depths + end_y * PIC_W + x, width))
                end_y++;
            if (*count == capacity) {
                size_t next = capacity ? capacity * 2 : 128;
                RoomMaskPacket *packets = realloc(*out, next * sizeof *packets);
                if (!packets) {
                    free(*out);
                    *out = NULL;
                    *count = 0;
                    rc = -1;
                    goto done;
                }
                *out = packets;
                capacity = next;
            }
            RoomMaskPacket *packet = &(*out)[(*count)++];
            picture_quad(&packet->quad[0], x, y, end_x, end_y);
            packet->quad[1] = packet->quad[0];
            memset(packet->shift, 0, sizeof packet->shift);
            memset(packet->scrolled, 0, sizeof packet->scrolled);
            memset(packet->off, 0, sizeof packet->off);
            packet->depth = (uint16_t)bucket;
            for (int row = y; row < end_y; row++) memset(depths + row * PIC_W + x, 0xff, width);
            x = end_x - 1;
        }
    }
done:
    free(depths);
    return rc;
}

/* Aya's standing height in PE units, from her model's first idle frame (once). */
static double aya_height(void) {
    if (s_aya_height <= 0) {
        PeModelSource src;
        PeViewFit fit;
        memset(&src, 0, sizeof src);
        src.kind = PE_MODEL_SKIN, src.map = PE_AYA_BANK;
        const PeModel *m = pe_model_load(&src);
        s_aya_height = m && pe_model_fit(m, &fit) && fit.y1 - fit.y0 > 50 ? fit.y1 - fit.y0 : 600;
        pe_mod_log(NULL, "re play: Aya stands %.0f PE units tall", s_aya_height);
    }
    return s_aya_height;
}

/* S5/D16: battles use size 100's scale whatever her size (pe_re_battle_room_scale). */
static void pe_re_scale(void) {
    s_scale = pe_re_battle_room_scale(RE_PERSON_HEIGHT, aya_height(), s_size, s_backdrop.on);
}

static void clear_effects(void);


/* The decoded picture into VRAM, kept for a battle backdrop, with its foreground masks. Takes `pix`. */
static void install_picture(const uint8_t *rgb, uint16_t *pix, const PeImpImageSet *set, const PeImpRoomView *view) {
    for (int i = 0; i < PIC_W * PIC_H; i++) {
        unsigned r = rgb[i * 3] >> 3, g = rgb[i * 3 + 1] >> 3, b = rgb[i * 3 + 2] >> 3;
        uint16_t v = (uint16_t)(r | g << 5 | b << 10);
        pix[i] = v ? v : 0x8000;                    /* 0 would be see-through: keep black opaque */
    }
    RECT r = {VRAM_X, VRAM_Y, PIC_W, PIC_H};
    DrawSync(0);
    /* PE's own room picture, put back by pe_re_stage_hide. Kept even while the screen is blacked out:
     * a game started from the title is, and can still be stopped into PE's room. */
    if (!s_show && !s_original_picture && (s_original_picture = malloc(PIC_W * PIC_H * sizeof *s_original_picture))) {
        StoreImage(&r, s_original_picture);
        DrawSync(0);
    }
    picture_upload(&r, pix);
    DrawSync(0);                                     /* retires packets for the previous view */
    forget_scroll();                                 /* Bg_draw puts the whole picture up first */
    free(s_picture);
    s_picture = pix;                                 /* kept for a battle backdrop */
    pe_re_hd_picture(s_walk.room_id, s_view, pix, PIC_W, PIC_H, VRAM_X, VRAM_Y);   /* its HD version, if a pack has it */
    free_masks();
    build_masks(set, view, &s_masks, &s_mask_count);
}

int pe_re_stage_show(const char *room_id, const PeImpRoomLogic *logic, int camera, int floor, int place, double x,
                     double z, int facing, char *why, size_t n) {
    s_logic = logic;
    if (strcmp(room_id, s_walk.room_id)) {
        clear_effects();
        clear_field_texture();
        pe_cost_place(room_id);                      /* each room's frame cost reported on its own */
    }
    PeImpImageSet *set = NULL;
    pe_re_scale();
    int rc = -1;
    uint32_t size = 0;
    if (!s_store || pe_imp_catalog_imageset(s_store, room_id, &set, why, n)) {
        if (why && n && !*why) snprintf(why, n, "%s isn't imported", room_id);
        return -1;
    }
    const uint8_t *frame = pe_imp_imageset_frame(set, (uint32_t)camera, &size);
    uint8_t *rgb = malloc(PIC_W * PIC_H * 3);
    uint16_t *pix = malloc(PIC_W * PIC_H * 2);
    PeImpRoomView view;
    if (!frame) snprintf(why, n, "%s has no camera %d (%u views)", room_id, camera, set->count);
    else if (!rgb || !pix) snprintf(why, n, "out of memory");
    else if (set->width != PIC_W || set->height != PIC_H) snprintf(why, n, "not a 320 x 240 room picture");
    else if (pe_imp_room_view(set, (uint32_t)camera, &view) || view.game != PE_IMP_RE2)
        snprintf(why, n, "only RE2 cameras are drawn so far");
    else if (pe_imp_mdec_decode(frame, size, PIC_W, PIC_H, rgb, why, n)) {}
    else {
        const int camera_only = s_walk.active && place && camera != s_view &&
                                !strcmp(room_id, s_walk.room_id) && floor == s_walk.floor &&
                                x == s_walk.x && z == s_walk.z;
        s_view = camera;
        prepare_camera(&view);
        uint32_t coll = 0;
        const uint8_t *data = logic ? pe_imp_logic_section(logic, PE_IMP_LOGIC_COLL, NULL, &coll) : NULL;
        if (!s_camera.distance) snprintf(why, n, "camera %d has no projection", camera);
        else if (!camera_only && (!data || pe_imp_re2_collision_all(data, coll, &s_walk.collision)) &&
                 pe_imp_re2_image_collision(set, &s_walk.collision))
            snprintf(why, n, "%s has no collision", room_id);
        else if (!place && !spawn_on_floor()) snprintf(why, n, "no free floor in camera %d", camera);
        else {
            if (!camera_only) {
                walk_forget();
                s_walk.floor = floor;
                s_walk.y = -(double)floor * PE_RE2_FLOOR_HEIGHT;
                if (place) {                                 /* a door's landing point: clear of walls */
                    s_walk.x = x, s_walk.z = z, s_walk.yaw = facing;
                    s_walk.ghost = !pe_re_free_spot(&s_walk.collision, floor, &s_walk.x, &s_walk.z, AYA_ROOM_RADIUS, 2000);
                } else {
                    s_walk.ghost = 0;
                }
            }
            snprintf(s_walk.room_id, sizeof s_walk.room_id, "%s", room_id);
            install_picture(rgb, pix, set, &view);
            pix = NULL;
            s_walk.active = 1;
            s_show = 1;
            whole_size();
            rc = 0;
        }
    }
    free(rgb);
    free(pix);
    free(set);
    return rc;
}

/* G3: another camera of the shown room in battle: its picture, foreground masks and view. Aya, the
 * collision and the backdrop's saved pages are left as they are. 0, or -1 (logged). */
int pe_re_stage_battle_camera(int camera) {
    char why[160] = "";
    PeImpImageSet *set = NULL;
    PeImpRoomView view;
    uint32_t size = 0;
    int rc = -1;
    if (!s_backdrop.on || !s_show || camera == s_view) return -1;
    if (pe_imp_catalog_imageset(s_store, s_walk.room_id, &set, why, sizeof why)) {
        pe_mod_log(NULL, "re play: battle camera %d: %s", camera, why);
        return -1;
    }
    const uint8_t *frame = pe_imp_imageset_frame(set, (uint32_t)camera, &size);
    uint8_t *rgb = malloc(PIC_W * PIC_H * 3);
    uint16_t *pix = malloc(PIC_W * PIC_H * 2);
    if (frame && rgb && pix && set->width == PIC_W && set->height == PIC_H &&
        !pe_imp_room_view(set, (uint32_t)camera, &view) && view.game == PE_IMP_RE2 &&
        !pe_imp_mdec_decode(frame, size, PIC_W, PIC_H, rgb, why, sizeof why)) {
        const int old_view = s_view;
        s_view = camera;
        prepare_camera(&view);
        if (s_camera.distance) {
            install_picture(rgb, pix, set, &view);
            pix = NULL;
            rc = 0;
        } else {
            s_view = old_view;                        /* no projection: keep the one we have */
            snprintf(why, sizeof why, "camera %d has no projection", camera);
        }
    }
    if (rc) pe_mod_log(NULL, "re play: battle camera %d: %s", camera, why[0] ? why : "not drawable");
    free(rgb);
    free(pix);
    free(set);
    return rc;
}

static void upload_movie_picture(uint16_t *pixels) {
    RECT rect = {VRAM_X, VRAM_Y, PIC_W, PIC_H};
    DrawSync(0);
    picture_upload(&rect, pixels);
    DrawSync(0);
}

/* The STR header describes the visible rectangle. MDEC decodes complete blocks. */
static unsigned movie_stride(unsigned size) { return (size + 15) & ~15u; }

enum { MOVIE_LOOKAHEAD_SECTORS = 75u };

static void pump_movie_audio(PeImpMovieStream *stream, SDL_AudioStream *audio, unsigned channels,
                             uint64_t *bytes_pushed, int *flushed) {
    if (!stream || !audio || !channels || *flushed) return;
    int16_t buf[4096];
    const uint32_t max_frames = (uint32_t)(sizeof buf / (channels * sizeof buf[0]));
    int eof = 0;
    for (;;) {
        uint32_t got = pe_imp_movie_stream_read_audio(stream, buf, max_frames, &eof);
        if (got) {
            const int bytes = (int)(got * channels * sizeof(int16_t));
            if (SDL_PutAudioStreamData(audio, buf, bytes)) *bytes_pushed += (uint64_t)bytes;
        }
        if (eof) {
            SDL_FlushAudioStream(audio);
            *flushed = 1;
            break;
        }
        if (got < max_frames) break;
    }
}

static int draw_movie_frame(const uint8_t *data, uint32_t size, uint32_t frame) {
    const unsigned mw = s_movie.info.width, mh = s_movie.info.height;
    char why[160] = "";
    if (pe_imp_mdec_decode(data, size, movie_stride(mw), movie_stride(mh), s_movie.rgb, why, sizeof why)) {
        pe_mod_log(NULL, "RE2 movie frame %u: %s", (unsigned)frame, why);
        return 0;
    }
    /* Fit the source in the PE field viewport, with opaque black bars. */
    const unsigned width = mw * FIELD_H > mh * PIC_W ? PIC_W : mw * FIELD_H / mh;
    const unsigned height = mw * FIELD_H > mh * PIC_W ? mh * PIC_W / mw : FIELD_H;
    const unsigned left = (PIC_W - width) / 2, top = (PIC_H - height) / 2;
    for (unsigned i = 0; i < PIC_W * PIC_H; i++) s_movie.pixels[i] = 0x8000;
    for (unsigned y = 0; y < height; y++) {
        for (unsigned x = 0; x < width; x++) {
            const uint8_t *rgb = s_movie.rgb + 3 * ((y * mh / height) * movie_stride(mw) + x * mw / width);
            uint16_t pixel = (uint16_t)((rgb[0] >> 3) | (rgb[1] >> 3) << 5 | (rgb[2] >> 3) << 10);
            s_movie.pixels[(top + y) * PIC_W + left + x] = pixel ? pixel : 0x8000;
        }
    }
    upload_movie_picture(s_movie.pixels);
    s_movie.frame = frame;
    return 1;
}

static void clear_movie(void) {
    if (s_movie.audio) SDL_DestroyAudioStream(s_movie.audio);
    pe_imp_movie_stream_close(s_movie.stream);
    free(s_movie.rgb);
    free(s_movie.pixels);
    free(s_movie.native_picture);
    memset(&s_movie, 0, sizeof s_movie);
}

static void start_movie_audio(void) {
    const char *clock = SDL_getenv("PSYZ_AUDIO_CLOCK");
    if (clock && !strcmp(clock, "video")) return;    /* deterministic headless playback */
    if (!s_movie.info.audio_rate || !s_movie.info.audio_channels) return;
    s_movie.audio_rate = s_movie.info.audio_rate;
    s_movie.audio_channels = s_movie.info.audio_channels;
    SDL_AudioSpec spec = {SDL_AUDIO_S16, (int)s_movie.audio_channels, (int)s_movie.audio_rate};
    SDL_AudioStream *stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
    if (stream && SDL_SetAudioStreamGain(stream, (float)Psyz_AudioGetOutputVolume() / 100.0f) &&
        SDL_ResumeAudioStreamDevice(stream)) {
        s_movie.audio = stream;
        s_movie.audio_bytes = 0;
        s_movie.audio_flushed = 0;
        pump_movie_audio(s_movie.stream, s_movie.audio, s_movie.audio_channels,
                         &s_movie.audio_bytes, &s_movie.audio_flushed);
    } else if (stream) {
        SDL_DestroyAudioStream(stream);
    }
}

int pe_re_stage_movie_start(const char *asset, unsigned start_sector, unsigned last_frame, int silent) {
    char why[160] = "";
    if (s_movie.stream || s_backdrop.on || (!s_show && !pe_free_field())) return 0;
    /* RE2's movie player sets its CD-XA filter to file 1, channel 1. */
    const unsigned xa_file = silent ? 0u : 1u;
    const unsigned xa_chan = silent ? 0u : 1u;
    if (pe_imp_catalog_movie_open(s_store, asset, start_sector, last_frame, xa_file, xa_chan,
                                  &s_movie.stream, why, sizeof why)) {
        pe_mod_log(NULL, "%s: %s", asset, why);
        return 0;
    }
    pe_imp_movie_stream_info(s_movie.stream, &s_movie.info);
    s_movie.rgb = malloc((size_t)movie_stride(s_movie.info.width) * movie_stride(s_movie.info.height) * 3);
    s_movie.pixels = malloc(PIC_W * PIC_H * sizeof *s_movie.pixels);
    if (!s_show) s_movie.native_picture = malloc(PIC_W * PIC_H * sizeof *s_movie.native_picture);
    if (!s_movie.rgb || !s_movie.pixels || (!s_show && !s_movie.native_picture)) {
        clear_movie();
        return 0;
    }
    if (s_movie.native_picture) {
        /* A scenario opening owns only the field texture until it finishes. */
        RECT rect = {VRAM_X, VRAM_Y, PIC_W, PIC_H};
        DrawSync(0);
        StoreImage(&rect, s_movie.native_picture);
        DrawSync(0);
    }
    const uint8_t *fdata = NULL;
    uint32_t fsize = 0, fidx = 0;
    int got_first = s_movie.info.has_sector_timing
        ? pe_imp_movie_stream_frame_at(s_movie.stream,
                                       s_movie.info.first_frame_sector - s_movie.info.start_sector,
                                       &fdata, &fsize, &fidx)
        : pe_imp_movie_stream_next_frame(s_movie.stream, &fdata, &fsize, &fidx);
    if (!got_first || !draw_movie_frame(fdata, fsize, fidx)) {
        clear_movie();
        return 0;
    }
    if (s_movie.info.has_sector_timing && s_movie.info.first_frame_sector > s_movie.info.start_sector) {
        for (unsigned i = 0; i < PIC_W * PIC_H; i++) s_movie.pixels[i] = 0x8000;
        upload_movie_picture(s_movie.pixels);
        s_movie.frame = UINT32_MAX;
    }
    if (!silent) start_movie_audio();
    s_movie.hz = GetVideoMode() == PE_RE_PAL ? 50 : 60;
    s_movie.start_vblank = (uint32_t)Psyz_VideoVSync(-1);
    return 1;
}

int pe_re_stage_movie_tick(void) {
    if (!s_movie.stream) return 0;
    const uint32_t now = (uint32_t)Psyz_VideoVSync(-1);
    const uint32_t elapsed = now - s_movie.start_vblank;
    if (!s_movie.info.has_sector_timing) {
        /* Older MOV1 imports have frame order only. */
        const uint64_t target = (uint64_t)elapsed * 15 / s_movie.hz;
        if (target == s_movie.frame) return 1;
        const uint8_t *fdata = NULL;
        uint32_t fsize = 0, fidx = s_movie.frame;
        while (fidx < target) {
            if (!pe_imp_movie_stream_next_frame(s_movie.stream, &fdata, &fsize, &fidx)) return 0;
        }
        return fdata ? draw_movie_frame(fdata, fsize, fidx) : 1;
    }

    uint32_t sector = (uint32_t)((uint64_t)elapsed * PE_IMP_MOVIE_SECTOR_HZ / s_movie.hz);
    if (s_movie.audio) {
        const int queued = SDL_GetAudioStreamQueued(s_movie.audio);
        if (queued >= 0 && (uint64_t)queued <= s_movie.audio_bytes) {
            /* The stream reports queued source bytes, before device resampling. */
            const uint64_t frames = (s_movie.audio_bytes - (uint64_t)queued) /
                                    (s_movie.audio_channels * sizeof(int16_t));
            sector = (uint32_t)(frames / (s_movie.audio_rate / PE_IMP_MOVIE_SECTOR_HZ));
        } else {
            SDL_DestroyAudioStream(s_movie.audio);
            s_movie.audio = NULL;
            s_movie.start_vblank = now - s_movie.sector * s_movie.hz / PE_IMP_MOVIE_SECTOR_HZ;
            sector = s_movie.sector;
        }
    }
    if (sector < s_movie.sector) sector = s_movie.sector;
    s_movie.sector = sector;
    if (!pe_imp_movie_stream_pump(s_movie.stream, sector, MOVIE_LOOKAHEAD_SECTORS)) return 0;
    pump_movie_audio(s_movie.stream, s_movie.audio, s_movie.audio_channels,
                     &s_movie.audio_bytes, &s_movie.audio_flushed);
    const uint8_t *fdata = NULL;
    uint32_t fsize = 0, fidx = 0;
    if (!pe_imp_movie_stream_frame_at(s_movie.stream, sector, &fdata, &fsize, &fidx)) return 1;
    return fidx == s_movie.frame || draw_movie_frame(fdata, fsize, fidx);
}

void pe_re_stage_movie_stop(void) {
    if (!s_movie.stream) return;
    if (s_movie.native_picture) upload_movie_picture(s_movie.native_picture);
    else if (s_show && s_picture) upload_movie_picture(s_picture);
    forget_scroll();
    clear_movie();
}

/* ---- Title screen RGB24 (320x240) movie keyframe & attract playback ---- */
typedef struct {
    PeImpMovieStream *stream;
    PeImpMovieStreamInfo info;
    uint8_t *rgb;
    SDL_AudioStream *audio;
    uint64_t audio_bytes;
    int audio_flushed;
    unsigned audio_rate, audio_channels;
    uint32_t frame, sector;
    unsigned elapsed_ms;
} TitleMovieState;

static TitleMovieState s_title_movie;

static void fit_mdec_to_rgb24(unsigned mw, unsigned mh, const uint8_t *src_rgb, uint8_t *dst_320x240) {
    const unsigned stride = movie_stride(mw);
    const unsigned out_w = 320, out_h = 240;
    const unsigned width = mw * out_h > mh * out_w ? out_w : mw * out_h / mh;
    const unsigned height = mw * out_h > mh * out_w ? mh * out_w / mw : out_h;
    const unsigned left = (out_w - width) / 2, top = (out_h - height) / 2;
    memset(dst_320x240, 0, out_w * out_h * 3);
    for (unsigned y = 0; y < height; ++y) {
        const unsigned sy = y * mh / height;
        uint8_t *dst_row = dst_320x240 + ((top + y) * out_w + left) * 3;
        const uint8_t *src_row = src_rgb + sy * stride * 3;
        for (unsigned x = 0; x < width; ++x) {
            const uint8_t *sp = src_row + (x * mw / width) * 3;
            dst_row[x * 3 + 0] = sp[0];
            dst_row[x * 3 + 1] = sp[1];
            dst_row[x * 3 + 2] = sp[2];
        }
    }
}

int pe_re_stage_title_movie_frame(const char *asset, unsigned frame_index, uint8_t *rgb24_320x240) {
    if (!asset || !rgb24_320x240 || !s_store[0]) return 0;
    PeImpMovieStream *stream = NULL;
    char why[160] = "";
    if (pe_imp_catalog_movie_open(s_store, asset, 0, 0, 0, 0, &stream, why, sizeof why) || !stream) {
        pe_imp_movie_stream_close(stream);
        return 0;
    }
    PeImpMovieStreamInfo info;
    pe_imp_movie_stream_info(stream, &info);
    const uint8_t *fdata = NULL, *last_data = NULL;
    uint32_t fsize = 0, last_size = 0, fidx = 0;
    while (pe_imp_movie_stream_next_frame(stream, &fdata, &fsize, &fidx)) {
        last_data = fdata;
        last_size = fsize;
        if (fidx >= frame_index) break;
    }
    int ok = 0;
    if (last_data && last_size) {
        const unsigned sw = movie_stride(info.width), sh = movie_stride(info.height);
        uint8_t *tmp = malloc((size_t)sw * sh * 3);
        if (tmp && !pe_imp_mdec_decode(last_data, last_size, sw, sh, tmp, why, sizeof why)) {
            fit_mdec_to_rgb24(info.width, info.height, tmp, rgb24_320x240);
            ok = 1;
        }
        free(tmp);
    }
    pe_imp_movie_stream_close(stream);
    return ok;
}

void pe_re_stage_title_movie_stop(void) {
    if (s_title_movie.audio) SDL_DestroyAudioStream(s_title_movie.audio);
    pe_imp_movie_stream_close(s_title_movie.stream);
    free(s_title_movie.rgb);
    memset(&s_title_movie, 0, sizeof s_title_movie);
}

int pe_re_stage_title_movie_start(const char *asset) {
    pe_re_stage_title_movie_stop();
    if (!asset || !s_store[0]) return 0;
    char why[160] = "";
    if (pe_imp_catalog_movie_open(s_store, asset, 0, 0, 1, 1, &s_title_movie.stream, why, sizeof why) ||
        !s_title_movie.stream) {
        pe_re_stage_title_movie_stop();
        return 0;
    }
    pe_imp_movie_stream_info(s_title_movie.stream, &s_title_movie.info);
    s_title_movie.rgb = malloc((size_t)movie_stride(s_title_movie.info.width) *
                               movie_stride(s_title_movie.info.height) * 3);
    if (!s_title_movie.rgb) {
        pe_re_stage_title_movie_stop();
        return 0;
    }
    s_title_movie.frame = UINT32_MAX;
    s_title_movie.sector = 0;
    s_title_movie.elapsed_ms = 0;

    const char *clock = SDL_getenv("PSYZ_AUDIO_CLOCK");
    if ((!clock || strcmp(clock, "video") != 0) &&
        s_title_movie.info.audio_rate && s_title_movie.info.audio_channels) {
        s_title_movie.audio_rate = s_title_movie.info.audio_rate;
        s_title_movie.audio_channels = s_title_movie.info.audio_channels;
        SDL_AudioSpec spec = {SDL_AUDIO_S16, (int)s_title_movie.audio_channels, (int)s_title_movie.audio_rate};
        SDL_AudioStream *stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
        if (stream && SDL_SetAudioStreamGain(stream, (float)Psyz_AudioGetOutputVolume() / 100.0f) &&
            SDL_ResumeAudioStreamDevice(stream)) {
            s_title_movie.audio = stream;
            pump_movie_audio(s_title_movie.stream, s_title_movie.audio, s_title_movie.audio_channels,
                             &s_title_movie.audio_bytes, &s_title_movie.audio_flushed);
        } else if (stream) {
            SDL_DestroyAudioStream(stream);
        }
    }
    return 1;
}

int pe_re_stage_title_movie_tick(uint8_t *rgb24_320x240, unsigned dt_ms) {
    if (!s_title_movie.stream || !rgb24_320x240) return 0;
    s_title_movie.elapsed_ms += dt_ms;

    if (!s_title_movie.info.has_sector_timing) {
        uint32_t target = (uint32_t)((uint64_t)s_title_movie.elapsed_ms * 15u / 1000u);
        if (target == s_title_movie.frame) return 1;
        const uint8_t *fdata = NULL;
        uint32_t fsize = 0, fidx = s_title_movie.frame == UINT32_MAX ? 0 : s_title_movie.frame;
        while (s_title_movie.frame == UINT32_MAX || fidx < target) {
            if (!pe_imp_movie_stream_next_frame(s_title_movie.stream, &fdata, &fsize, &fidx)) return 0;
            if (s_title_movie.frame == UINT32_MAX && fidx == target) break;
        }
        if (fdata) {
            char why[160] = "";
            if (pe_imp_mdec_decode(fdata, fsize, movie_stride(s_title_movie.info.width),
                                   movie_stride(s_title_movie.info.height), s_title_movie.rgb, why, sizeof why))
                return 0;
            fit_mdec_to_rgb24(s_title_movie.info.width, s_title_movie.info.height,
                              s_title_movie.rgb, rgb24_320x240);
            s_title_movie.frame = fidx;
        }
        return 1;
    }

    uint32_t sector = (uint32_t)((uint64_t)s_title_movie.elapsed_ms * PE_IMP_MOVIE_SECTOR_HZ / 1000u);
    if (s_title_movie.audio && s_title_movie.audio_rate > 0) {
        const int queued = SDL_GetAudioStreamQueued(s_title_movie.audio);
        if (queued >= 0 && (uint64_t)queued <= s_title_movie.audio_bytes) {
            const uint64_t played_frames = (s_title_movie.audio_bytes - (uint64_t)queued) /
                                           (s_title_movie.audio_channels * sizeof(int16_t));
            sector = (uint32_t)(played_frames / (s_title_movie.audio_rate / PE_IMP_MOVIE_SECTOR_HZ));
        }
    }
    if (sector < s_title_movie.sector) sector = s_title_movie.sector;
    s_title_movie.sector = sector;
    if (!pe_imp_movie_stream_pump(s_title_movie.stream, sector, MOVIE_LOOKAHEAD_SECTORS)) return 0;
    pump_movie_audio(s_title_movie.stream, s_title_movie.audio, s_title_movie.audio_channels,
                     &s_title_movie.audio_bytes, &s_title_movie.audio_flushed);
    const uint8_t *fdata = NULL;
    uint32_t fsize = 0, fidx = 0;
    if (pe_imp_movie_stream_frame_at(s_title_movie.stream, sector, &fdata, &fsize, &fidx) &&
        fidx != s_title_movie.frame) {
        char why[160] = "";
        if (pe_imp_mdec_decode(fdata, fsize, movie_stride(s_title_movie.info.width),
                               movie_stride(s_title_movie.info.height), s_title_movie.rgb, why, sizeof why))
            return 0;
        fit_mdec_to_rgb24(s_title_movie.info.width, s_title_movie.info.height,
                          s_title_movie.rgb, rgb24_320x240);
        s_title_movie.frame = fidx;
    }
    return 1;
}

static uint16_t tim_u16(const uint8_t *p) { return (uint16_t)(p[0] | (unsigned)p[1] << 8); }
static uint32_t tim_u32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* `palette_row` counts the TIM's CLUT rows; with `vram_y` >= 0 the row is the one the TIM puts at VRAM
 * (256, `vram_y`), where a sprite's CLUT word 0x10 | y << 6 reads it (0 when the TIM has no such row). */
static int decode_picture(const char *asset, unsigned palette_row, int vram_y, uint8_t **out_rgba,
                          unsigned *out_w, unsigned *out_h) {
    if (!asset || !out_rgba || !out_w || !out_h || !s_store[0]) return 0;
    *out_rgba = NULL;
    *out_w = *out_h = 0;
    PeImpRoomLogic *pics = NULL;
    char why[160] = "";
    if (pe_imp_catalog_pictures(s_store, asset, &pics, why, sizeof why) || !pics) return 0;
    uint32_t tim_sz = 0;
    const uint8_t *tim = pe_imp_picture_tim(pics, 0, &tim_sz);
    if (!tim || tim_sz < 20 || tim_u32(tim) != 0x10u) {
        free(pics);
        return 0;
    }
    const uint32_t flags = tim_u32(tim + 4);
    const unsigned bpp = flags & 3u;
    uint32_t off = 8;
    const uint8_t *clut = NULL;
    unsigned cw = 0, ch = 0;
    if (flags & 8u) {
        if (off + 12 > tim_sz) { free(pics); return 0; }
        const uint32_t cbnum = tim_u32(tim + off);
        cw = tim_u16(tim + off + 8);
        ch = tim_u16(tim + off + 10);
        if (off + cbnum > tim_sz || cbnum < 12 + cw * ch * 2u) { free(pics); return 0; }
        if (vram_y >= 0) {
            const int row = vram_y - (int)tim_u16(tim + off + 6);
            if (tim_u16(tim + off + 4) != 256 || row < 0 || row >= (int)ch) { free(pics); return 0; }
            palette_row = (unsigned)row;
        }
        clut = tim + off + 12;
        off += cbnum;
    }
    if (off + 12 > tim_sz) { free(pics); return 0; }
    const uint32_t pbnum = tim_u32(tim + off);
    const unsigned pw = tim_u16(tim + off + 8);
    const unsigned ph = tim_u16(tim + off + 10);
    if (off + pbnum > tim_sz || !pw || !ph) { free(pics); return 0; }
    const unsigned real_w = pw * (bpp == 0 ? 4u : bpp == 1 ? 2u : 1u);
    const uint8_t *pix = tim + off + 12;
    uint8_t *rgba = malloc((size_t)real_w * ph * 4u);
    if (!rgba) { free(pics); return 0; }

    if (bpp == 2) {
        for (unsigned i = 0; i < real_w * ph; ++i) {
            const uint16_t c = tim_u16(pix + i * 2u);
            rgba[i * 4 + 0] = (uint8_t)(((c & 31u) * 255u) / 31u);
            rgba[i * 4 + 1] = (uint8_t)((((c >> 5) & 31u) * 255u) / 31u);
            rgba[i * 4 + 2] = (uint8_t)((((c >> 10) & 31u) * 255u) / 31u);
            rgba[i * 4 + 3] = 255;
        }
    } else if (clut && cw > 0 && ch > 0 && (bpp == 0 || bpp == 1)) {
        const unsigned row = palette_row < ch ? palette_row : 0;
        const uint8_t *pal = clut + (size_t)row * cw * 2u;
        for (unsigned y = 0; y < ph; ++y) {
            for (unsigned x = 0; x < real_w; ++x) {
                unsigned idx = 0;
                if (bpp == 1) {
                    idx = pix[y * real_w + x];
                } else {
                    const uint8_t b = pix[y * (real_w / 2u) + (x / 2u)];
                    idx = (x & 1u) ? (b >> 4) : (b & 15u);
                }
                const uint16_t c = idx < cw ? tim_u16(pal + idx * 2u) : 0;
                uint8_t *dst = rgba + ((size_t)y * real_w + x) * 4u;
                dst[0] = (uint8_t)(((c & 31u) * 255u) / 31u);
                dst[1] = (uint8_t)((((c >> 5) & 31u) * 255u) / 31u);
                dst[2] = (uint8_t)((((c >> 10) & 31u) * 255u) / 31u);
                dst[3] = (c == 0) ? 0 : (c & 0x8000u) ? 128 : 255;   /* 128: the STP bit, see-through when blended */
            }
        }
    } else {
        free(rgba);
        free(pics);
        return 0;
    }
    free(pics);
    *out_rgba = rgba;
    *out_w = real_w;
    *out_h = ph;
    return 1;
}

int pe_re_stage_title_picture(const char *asset, unsigned palette_row, uint8_t **out_rgba,
                              unsigned *out_w, unsigned *out_h) {
    return decode_picture(asset, palette_row, -1, out_rgba, out_w, out_h);
}

/* RE2's typewriter save screen (pe_re_card.h) in place of PE's card dialog: PE's dialog still runs
 * (cards, files, writing, errors and the RE2 save safeguards) with its own boxes hidden
 * (Menu_SetRe2CardArt), and the screen is drawn as one picture in the room picture's VRAM, over the
 * field. Without the imported background or font, PE's dialog shows as before. */
static struct {
    int on;
    PeReCardArt art;
    uint16_t frame[PE_RE_CARD_W * PE_RE_CARD_H];
    uint16_t saved[PIC_W * PIC_H];             /* the room picture under it */
    PeReCardView last;
    int drawn;
    unsigned tick;
    int title;                                 /* on the title screen (pe_re_stage_title_card) */
    int mark;                                  /* Ident_sel: -1 none (loading), 0 Original, 1 Arrange */
    int mark_pulse, mark_step;                 /* Card_blink_head */
    int blink_cnt, cursor_prev;                /* Card_access: Blink_phase = blink_cnt >> 4 */
    int panel;                                 /* Bg_kido */
    RenderTexturedQuad quads[2][2];
} *s_card;

static void link_quad(RenderNativeTag *entry, RenderTexturedQuad *quad);

static void card_close(void) {
    if (!s_card) return;
    if (s_card->on) {
        RECT r = {VRAM_X, VRAM_Y, PIC_W, PIC_H};
        DrawSync(0);
        if (s_original_picture || s_backdrop.on) picture_upload(&r, s_card->saved);
        else picture_give_back(&r, s_card->saved);
        DrawSync(0);
    }
    Menu_SetRe2CardArt(0);
    pe_re_card_art_free(&s_card->art);
    free(s_card);
    s_card = NULL;
}

/* RE2's message font in colour `col`: the left 256 columns of COMMON/DATA/TEX.TIM, where MOJIDISP.C's
 * moji_trans reads the letters (VRAM page 28). TEX.TIM carries the common effects too, so it's imported
 * as "effects/core-palette". ST<n>_FONT.TIM isn't it: that is the kanji page beside it. */
/* RE2's save screen is shown only for RE2's rooms (pe_re_stage_card_open), so its pictures are RE2's. */
static const char *card_id(char *out, size_t size, const char *asset) {
    snprintf(out, size, "re2:%s", asset);
    return out;
}

static int card_font(int col, uint8_t **out_rgba, unsigned *out_w, unsigned *out_h) {
    enum { FONT_W = 256 };
    char id[PE_IMP_ID_MAX];
    uint8_t *p = NULL;
    unsigned w = 0, h = 0;
    if (!decode_picture(card_id(id, sizeof id, "effects/core-palette"), 0, 0x1E0 + 2 * col, &p, &w, &h)) return 0;
    if (w < FONT_W) {
        free(p);
        return 0;
    }
    for (unsigned y = 1; y < h; y++) memmove(p + (size_t)y * FONT_W * 4, p + (size_t)y * w * 4, FONT_W * 4);
    uint8_t *cut = realloc(p, (size_t)FONT_W * h * 4);
    *out_rgba = cut ? cut : p, *out_w = FONT_W, *out_h = h;
    return 1;
}

/* The pictures and the screen's state; `title`: shown on the title (no room picture to keep); `mark`:
 * Card_blink_head's "Original" (0) or "Arrange" (1), -1 for none. */
static int card_art_open(int title, int mark) {
    card_close();
    uint8_t *bg = NULL, *font = NULL;
    unsigned bw = 0, bh = 0, fw = 0, fh = 0;
    char id[PE_IMP_ID_MAX];
    if (!pe_re_stage_title_picture(card_id(id, sizeof id, "card/bg"), 0, &bg, &bw, &bh) ||
        !card_font(0, &font, &fw, &fh) ||
        !(s_card = calloc(1, sizeof *s_card)) ||
        pe_re_card_art_init(&s_card->art, bg, bw, bh, font, fw, fh)) {
        if (s_card) pe_mod_log(NULL, "re play: the RE2 save screen's pictures aren't the ones RE2 uses");
        free(bg);
        free(font);
        free(s_card);
        s_card = NULL;
        return 0;                                                   /* PE's card screen */
    }
    free(bg);
    /* Mess_print's colours: CLUT word ((Attr & 0xF0) << 3) | 0x7810, VRAM row 0x1E0 + 2 x colour. */
    for (int col = 1; col < PE_RE_CARD_COLOURS; col++) {
        uint8_t *rgba = NULL;
        unsigned w = 0, h = 0;
        if (card_font(col, &rgba, &w, &h) && pe_re_card_art_colour(&s_card->art, col, rgba, w, h))
            free(rgba);
    }
    s_card->title = title;
    s_card->mark = mark, s_card->mark_step = 1, s_card->cursor_prev = -1;   /* Cardaccess_init */
    if (!title) {
        RECT r = {VRAM_X, VRAM_Y, PIC_W, PIC_H};
        DrawSync(0);
        StoreImage(&r, s_card->saved);
        DrawSync(0);
        s_card->on = 1;
    }
    Menu_SetRe2CardArt(1);
    return 1;
}

int pe_re_stage_card_open(int arrange) {
    card_close();
    if (strncmp(s_walk.room_id, "re2:", 4)) return 0;            /* RE2's screen for RE2's rooms */
    return card_art_open(0, arrange ? 1 : 0);
}

/* One frame of MEM_CARD.C's counters: the cursor's blink (blink_cnt, back to 0 when the cursor moves),
 * the mark's bob (Mark_pulse, turning at 0 and 15) and the file panel's brightness (Bg_kido, 3 a frame
 * to 0x1E while the files show, else 0). */
static void card_step(const Re2CardView *native) {
    const int cursor = native->port * 16 + native->cursor;
    if (cursor != s_card->cursor_prev) s_card->blink_cnt = 0;
    s_card->blink_cnt = (s_card->blink_cnt + 1) & 0x1F;
    s_card->cursor_prev = cursor;
    if (native->port >= 0) {
        s_card->mark_pulse += s_card->mark_step;
        if (s_card->mark_pulse == 0x0F || s_card->mark_pulse == 0) s_card->mark_step = -s_card->mark_step;
        s_card->panel = s_card->panel + 3 > 0x1E ? 0x1E : s_card->panel + 3;
    } else {
        s_card->panel = 0;
    }
}

static void card_view(const Re2CardView *native, PeReCardView *v) {
    memset(v, 0, sizeof *v);
    v->port = native->port, v->cursor = native->cursor, v->top = native->top, v->busy = native->busy;
    v->load = native->load;
    v->blink = (int)(s_card->tick >> 4 & 1);
    v->cursor_blink = s_card->blink_cnt >> 4;
    v->panel = s_card->panel;
    v->mark = native->load ? -1 : s_card->mark;
    v->mark_pulse = s_card->mark_pulse;
    v->full = native->port >= 0;
    for (int i = 0; native->port >= 0 && i < PE_RE_CARD_FILES; i++) {
        PeReCardFile *f = &v->files[i];
        const MemCardSaveSlot *slot = MemCard_GetSlot((unsigned)native->port, i);
        const char *where = MemCard_GetImportedLocation((unsigned)native->port, i);
        if (!slot || slot->state == MEMCARD_SLOT_EMPTY) {
            v->full = 0;                                            /* a free block */
            continue;
        }
        if (slot->state != MEMCARD_SLOT_OCCUPIED) { f->state = PE_RE_CARD_UNUSABLE; continue; }
        if (!where) { f->state = PE_RE_CARD_OTHER; continue; }
        f->state = PE_RE_CARD_REPLAY;
        f->player = MemCard_GetImportedPlayer((unsigned)native->port, i) == 1;
        if (!strncmp(where, "RE2 ", 4)) where += 4;
        snprintf(f->place, sizeof f->place, "%s", where);
        Re2SaveInfo info;
        if (MemCard_GetImportedSaveInfo((unsigned)native->port, i, &info))
            f->known = 1, f->scenario_b = info.scenario_b, f->area = info.area, f->count = info.count;
        f->easy = (uint8_t)(MemCard_GetImportedEasy((unsigned)native->port, i) == 1);
    }
}

/* The card screen this frame: 1 while it's up (the room isn't drawn), 0 once PE's dialog has closed. */
static int card_frame(PeHookFieldBackground *b) {
    Re2CardView native;
    if (!Menu_GetRe2CardView(&native)) {
        card_close();
        return 0;
    }
    if (b->stage == 0) return 1;
    if (b->slot < 0 || b->slot > 1 || !b->ordering) return 1;
    PeReCardView v;
    s_card->tick++;
    card_step(&native);
    card_view(&native, &v);
    if (!s_card->drawn || memcmp(&v, &s_card->last, sizeof v)) {
        pe_re_card_draw(&s_card->art, &v, s_card->frame);
        RECT r = {VRAM_X, VRAM_Y, PIC_W, PIC_H};
        DrawSync(0);
        picture_upload(&r, s_card->frame);
        DrawSync(0);
        s_card->last = v, s_card->drawn = 1;
    }
    RenderTexturedQuad *q = s_card->quads[b->slot];
    picture_quad(&q[0], 0, PIC_TOP, PIC_SPLIT, PIC_TOP + FIELD_H);
    picture_quad(&q[1], PIC_SPLIT, PIC_TOP, PIC_W, PIC_TOP + FIELD_H);
    link_quad(&((RenderNativeTag *)b->ordering)[0], &q[0]);        /* in front of the whole field */
    link_quad(&((RenderNativeTag *)b->ordering)[0], &q[1]);
    return 1;
}

/* RE2's load screen on the title. The title's card dialog runs over a still picture that PE's menu
 * code uploads every frame (Draw_SetPresentImage: 320 x 204 at screen line 11); RE-Play's picture takes
 * its place. The card picture sits as it does over a room (its line 8 at the top of the screen), so
 * its lines 19 to 222 show, and the screen's top 11 and bottom 9 lines stay black. */
#define TITLE_PIC_LINES 0xCC
#define TITLE_PIC_FIRST (PIC_TOP + 11)
void Draw_SetPresentImage(void *image);
static uint16_t s_title_pic[PIC_W * TITLE_PIC_LINES];

int pe_re_stage_title_card(void) {
    Re2CardView native;
    if (!Menu_GetRe2CardView(&native) || !native.load) {
        if (s_card && s_card->title) card_close();
        return 0;
    }
    if (!s_card) {
        if (!card_art_open(1, -1)) return -1;
    } else if (!s_card->title) {
        return 0;
    }
    PeReCardView v;
    s_card->tick++;
    card_step(&native);
    card_view(&native, &v);
    if (!s_card->drawn || memcmp(&v, &s_card->last, sizeof v)) {
        pe_re_card_draw(&s_card->art, &v, s_card->frame);
        memcpy(s_title_pic, &s_card->frame[TITLE_PIC_FIRST * PIC_W], sizeof s_title_pic);
        s_card->last = v, s_card->drawn = 1;
    }
    Draw_SetPresentImage(s_title_pic);
    return 1;
}

/* Move a quad's screen corners (the screen shake); its texture stays as it was. */
static void shift_quad(RenderTexturedQuad *q, int dx, int dy) {
    if (!dx && !dy) return;
    q->x0 = (u16)(q->x0 + dx), q->x1 = (u16)(q->x1 + dx), q->x2 = (u16)(q->x2 + dx), q->x3 = (u16)(q->x3 + dx);
    q->y0 = (u16)(q->y0 + dy), q->y1 = (u16)(q->y1 + dy), q->y2 = (u16)(q->y2 + dy), q->y3 = (u16)(q->y3 + dy);
}

/* How RE2 screen line `line` moves on screen this frame (copying from dy lines down moves it up). */
static void line_move(int line, int *dx, int *dy) {
    *dx = *dy = 0;
    if (!s_lines_on || line < 0 || line >= RE_LINES) return;
    *dx = s_line_dx[line], *dy = -s_line_dy[line];
}

/* A slot's foreground masks to (dx, dy) from where they were built, each also by the line move at its
 * middle row when `lines` is set. */
static void shift_masks(int slot, int dx, int dy, int lines, int scroll) {
    for (size_t i = 0; i < s_mask_count; i++) {
        RoomMaskPacket *m = &s_masks[i];
        RenderTexturedQuad *q = &m->quad[slot];
        /* the last picture row it samples, as built (texture rows are 8 bits: they wrap) */
        const int bottom = ((q->v2 > q->v0 ? q->v2 : q->v0) - m->scrolled[slot]) & 0xFF;
        if (scroll != m->scrolled[slot]) {                 /* its picture rows sit `scroll` lower in VRAM now */
            const int by = scroll - m->scrolled[slot];
            q->v0 = (u8)(q->v0 + by), q->v1 = (u8)(q->v1 + by), q->v2 = (u8)(q->v2 + by), q->v3 = (u8)(q->v3 + by);
            m->scrolled[slot] = (int16_t)scroll;
        }
        m->off[slot] = bottom + scroll > 255;              /* past the page: below the screen anyway */
        int tx = dx, ty = dy + scroll;
        if (lines && s_lines_on) {
            int lx, ly;
            const int mid = ((int16_t)m->quad[slot].y0 + (int16_t)m->quad[slot].y2) / 2 - m->shift[slot][1] + PIC_TOP;
            line_move(mid, &lx, &ly);
            tx += lx, ty += ly;
        }
        shift_quad(&m->quad[slot], tx - m->shift[slot][0], ty - m->shift[slot][1]);
        m->shift[slot][0] = (int16_t)tx, m->shift[slot][1] = (int16_t)ty;
    }
}

static void link_quad(RenderNativeTag *entry, RenderTexturedQuad *quad);

/* The picture in strips for the line moves (and the shake on top), into `ordering`'s background. */
static void link_line_strips(RenderNativeTag *ordering, int slot, u8 shade) {
    int n = 0;
    for (int line = PIC_TOP; line < PIC_TOP + FIELD_H;) {
        int dx, dy;
        line_move(line, &dx, &dy);
        const int src = line - dy < 0 ? 0 : line - dy >= PIC_H ? PIC_H - 1 : line - dy;
        int end = line + 1;
        while (end < PIC_TOP + FIELD_H) {                  /* lines moving alike, from rows in a run */
            int ex, ey;
            line_move(end, &ex, &ey);
            if (ex != dx || end - ey != src + (end - line) || end - ey >= PIC_H) break;
            end++;
        }
        for (int half = 0; half < 2; half++) {
            RenderTexturedQuad *q = &s_line_quads[slot][n++];
            picture_quad(q, half ? PIC_SPLIT : 0, line, half ? PIC_W : PIC_SPLIT, end);
            q->v0 = q->v1 = (u8)src;                       /* rows src.. for screen lines line.. */
            q->v2 = q->v3 = (u8)(src + (end - line));
            q->color.bytes.r = q->color.bytes.g = q->color.bytes.b = shade;
            shift_quad(q, dx + s_shake[0], s_shake[1]);
            link_quad(&ordering[ROOM_BACKGROUND_OT], q);
        }
        line = end;
    }
}

static void link_quad(RenderNativeTag *entry, RenderTexturedQuad *quad) {
    quad->tag.address = entry->address;
    entry->address = (uintptr_t)quad;
}

/* A script's fade `i` as a blended full-screen tile, put first in `entry`'s list (drawn before what
 * the entry already holds). */
static void link_fade(RenderNativeTag *entry, int slot, int i) {
    if (!s_fade[i].on) return;
    RenderModeTilePacket *p = &s_fade_tiles[slot][i];
    memset(p, 0, sizeof *p);
    SetDrawTPage(&p->mode, 0, 1, GetTPage(0, s_fade[i].blend, 0, 0));
    SetTile(&p->tile);
    MargePrim(&p->mode, &p->tile);
    SetSemiTrans(&p->tile, 1);
    p->tile.r0 = s_fade[i].r, p->tile.g0 = s_fade[i].g, p->tile.b0 = s_fade[i].b;
    p->tile.x0 = 0, p->tile.y0 = 0, p->tile.w = PIC_W, p->tile.h = FIELD_H;
    p->mode.tag.address = entry->address;
    entry->address = (uintptr_t)p;
}

static int project_field_point(double x, double y, double z, double screen[3]) {
    const double relative[] = {x - s_camera.eye[0], y - s_camera.eye[1], z - s_camera.eye[2]};
    double view[3] = {0};
    for (int row = 0; row < 3; row++)
        for (int col = 0; col < 3; col++)
            view[row] += s_camera.view.m[row][col] * relative[col] / 4096.0;
    const PeReDepth d = pe_re_depth_pe1(RE_UNITS_PER_PE_UNIT);
    const double depth = pe_re_depth_at(&d, view[2]);
    if (depth < 1 || depth >= ROOM_BACKGROUND_OT) return 0;
    screen[0] = PIC_W / 2 + s_camera.distance * view[0] / view[2];
    screen[1] = FIELD_H / 2 + s_camera.distance * view[1] / view[2];
    screen[2] = depth;
    return fabs(screen[0]) < 1024 && fabs(screen[1]) < 1024;
}

/* A person standing at x, z on floor height y is in the picture: their feet or their chest is. */
int pe_re_stage_in_view(double x, double y, double z) {
    if (!s_show || !s_camera.distance) return 0;
    for (int i = 0; i < 2; i++) {
        double screen[3];
        if (project_field_point(x, y - 1500.0 * i, z, screen) && screen[0] >= 0 && screen[0] < PIC_W &&
            screen[1] >= 0 && screen[1] < FIELD_H)
            return 1;
    }
    return 0;
}

/* The texture `ref` holds, NULL once it has been let go */
static FieldTexture *field_texture_of(PeReTexRef ref) {
    const int slot = pe_re_tex_slot(&s_texture_slots, ref);
    return slot < 0 ? NULL : &s_field_textures[slot];
}

static void release_field_texture_ref(PeReTexRef *ref) {
    FieldTexture *texture = field_texture_of(*ref);
    if (texture) {
        pe_tex_drop(&texture->hold);
        memset(texture, 0, sizeof *texture);
        pe_re_tex_drop(&s_texture_slots, *ref);
    }
    *ref = (PeReTexRef){0, 0};
}

static void release_field_texture(unsigned kind) {
    if (kind >= FIELD_MESH_KINDS) return;
    release_field_texture_ref(&s_texture_by_kind[kind]);
    s_texture_failed[kind] = 0;
}

static void free_field_mesh(unsigned kind) {
    release_field_texture(kind);
    pe_imp_model_free(&s_field_mesh[kind].model);
    pe_imp_animation_free(&s_field_mesh[kind].moves);
    memset(&s_field_mesh[kind], 0, sizeof s_field_mesh[kind]);
}

/* Let every texture go. Whoever still has a reference finds it gone and uploads again. */
static void clear_field_texture(void) {
    for (int i = 0; i < FIELD_TEXTURE_SLOTS; i++)
        if (s_field_textures[i].model) pe_tex_drop(&s_field_textures[i].hold);
    memset(s_field_textures, 0, sizeof s_field_textures);
    pe_re_tex_clear(&s_texture_slots);
    memset(s_texture_failed, 0, sizeof s_texture_failed);
}

static int ledge_camera(void) {
    PeImpImageSet *set = NULL;
    char why[160];
    if (pe_imp_catalog_imageset(s_store, s_walk.room_id, &set, why, sizeof why)) return s_view;
    PeImpRoomView current;
    if (pe_imp_room_view(set, (uint32_t)s_view, &current)) {
        free(set);
        return s_view;
    }
    int best = s_view;
    double score = HUGE_VAL;
    const double yaw = s_walk.yaw * FIELD_TURN_RADIANS;
    for (uint32_t i = 0; i < set->count; i++) {
        PeImpRoomView view;
        if (pe_imp_room_view(set, i, &view)) continue;
        prepare_camera(&view);
        double start[3], end[3];
        if (!s_camera.distance ||
            !project_field_point(s_walk.x, s_walk.y - 1000, s_walk.z, start) ||
            !project_field_point(s_walk.x - 1000 * sin(yaw), s_walk.y - 2800,
                                 s_walk.z - 1000 * cos(yaw), end)) continue;
        const double distance = fmax(hypot(start[0] - PIC_W / 2, start[1] - FIELD_H / 2),
                                     hypot(end[0] - PIC_W / 2, end[1] - FIELD_H / 2));
        if (distance < score) best = (int)i, score = distance;
    }
    prepare_camera(&current);
    free(set);
    return best;
}

int pe_re_stage_to_ledge(int *camera) {
    if (!s_walk.active || s_climb.row.b || s_walk.floor < 0 || s_walk.floor >= 31) return 0;
    const double margin = AYA_ROOM_RADIUS + 40;
    for (unsigned i = 0; i < s_walk.collision.count; i++) {
        const PeRe2Collider *c = &s_walk.collision.entries[i];
        if (!climb_surface(c, s_walk.floor)) continue;
        const double mid_x = (c->x0 + c->x1) / 2.0, mid_z = (c->z0 + c->z1) / 2.0;
        const double x[] = {c->x0 - margin, mid_x, c->x1 + margin, mid_x};
        const double z[] = {mid_z, c->z1 + margin, mid_z, c->z0 - margin};
        static const int dx[] = {1, 0, -1, 0}, dz[] = {0, -1, 0, 1};
        for (int dir = 0; dir < 4; dir++) {
            if (blocked_here(x[dir], z[dir]) || pe_imp_re2_blocked_on(&s_walk.collision,
                (unsigned)s_walk.floor + 1, x[dir] + 1000 * dx[dir], z[dir] + 1000 * dz[dir], AYA_ROOM_RADIUS)) continue;
            s_walk.x = x[dir], s_walk.z = z[dir], s_walk.yaw = pe_re_facing_of(dir * 1024);
            s_walk.ghost = 0;
            walk_forget();
            *camera = ledge_camera();
            return 1;
        }
    }
    return 0;
}

static const PeReSceneActor *scene_actor_for(const PeReEnemyPlacement *p) {
    for (int i = 0; i < s_scene_count; i++)
        if (s_scene_actors[i].slot == p->slot && s_scene_actors[i].kind == p->kind) return &s_scene_actors[i];
    return NULL;
}

static int show_placement_mesh(const PeReEnemyPlacement *p) {
    /* Show every live placed actor (enemies, bosses, and NPCs >= 0x40) once placement meshes
     * are enabled; Be_flg and hide_outside_camera handle despawned and off-camera actors. */
    if (scene_actor_for(p)) return 1;
    if (s_placement_meshes == PE_RE_MESH_OFF) return p->kind == PE_RE_KENDO || pe_re_scene_kind(p->kind);
    return 1;
}

/* Hold `texture`'s model atlas in texture memory: 1, or 0 (logged) when there's no room. */
static int field_texture_hold(FieldTexture *texture) {
    const PeImpModel *model = texture->model;
    const int words = (int)texture->columns * FIELD_TEX_COLUMN_WORDS, rows = (int)(model->h + 1) / 2;
    memset(s_field_words, 0, sizeof s_field_words);
    for (unsigned y = 0; y < model->h; y += 2)
        for (unsigned x = 0; x < model->w; x += 2)
            s_field_words[(y / 2) * words + x / 4] |= (uint16_t)model->image[y * model->w + x] << (8 * ((x / 2) & 1));
    const PeTexRequest request = {
        .struct_size = sizeof request, .owner = "pe_re_play", .tag = texture->label, .scope = PE_TEX_SCOPE_ROOM,
        .bpp = PE_TEX_8BPP, .tex_w = words, .tex_h = rows, .pixels = s_field_words,
        .clut_count = (int)model->pal_rows, .cluts = &model->pal[0][0],
    };
    if (!pe_tex_hold(&texture->hold, &request)) {
        pe_mod_log("pe_re_play", "No texture memory for %s (%ux%u atlas): %s", texture->label, (unsigned)model->w,
                   (unsigned)model->h, pe_tex_why_not());
        return 0;
    }
    pe_mod_log("pe_re_play", "%s texture in texture memory: page word 0x%04x, palette word 0x%04x", texture->label,
               texture->hold.at.tpage, texture->hold.at.clut_base);
    return 1;
}

/* `model`'s atlas in a free slot, held in texture memory. No reference (logged) when it doesn't fit. */
static int field_texture_fits(const PeImpModel *model) {
    return model->w <= FIELD_TEX_WORDS * 4 && model->h <= FIELD_TEX_HEIGHT * 2 && model->pal_rows && model->pal_rows <= FIELD_CLUT_ROWS;
}

static PeReTexRef upload_model_texture(const PeImpModel *model, const char *label) {
    const PeReTexRef none = {0, 0};
    if (!field_texture_fits(model)) {
        pe_mod_log("pe_re_play", "%s texture exceeds the field atlas dimensions", label);
        return none;
    }
    PeReTexRef ref = pe_re_tex_take(&s_texture_slots, FIELD_TEXTURE_SLOTS);
    FieldTexture *texture = field_texture_of(ref);
    if (!texture) {
        pe_mod_log("pe_re_play", "No field texture slot for %s", label);
        return none;
    }
    *texture = (FieldTexture){.model = model, .columns = (model->w + 127) / 128};
    snprintf(texture->label, sizeof texture->label, "%s", label);
    if (!field_texture_hold(texture)) release_field_texture_ref(&ref);
    return ref;
}

/* `ref`'s texture, in texture memory. When the host has taken it back (PE's room ended), it is held
 * again. NULL when it has been let go or is refused; `ref` is then none. */
static FieldTexture *field_texture_ready(PeReTexRef *ref) {
    FieldTexture *texture = field_texture_of(*ref);
    if (texture && (pe_tex_held(&texture->hold) || field_texture_hold(texture))) return texture;
    release_field_texture_ref(ref);
    return NULL;
}

static void prepare_field_texture(void) {
    for (int i = 0; i < s_placement_count; i++) {
        const PeReEnemyPlacement *placement = &s_placements[i];
        if (!show_placement_mesh(placement)) continue;
        const unsigned kind = placement->kind;
        const PeImpModel *model = &s_field_mesh[kind].model;
        if (field_texture_of(s_texture_by_kind[kind]) && !field_texture_ready(&s_texture_by_kind[kind]))
            s_texture_failed[kind] = 1;
        if (field_texture_of(s_texture_by_kind[kind]) || s_texture_failed[kind] || !model->parts) continue;
        char label[16];
        snprintf(label, sizeof label, "EM%02x", kind);
        s_texture_by_kind[kind] = upload_model_texture(model, label);
        s_texture_failed[kind] = !field_texture_of(s_texture_by_kind[kind]);
    }
}

static int field_rig_supported(const PeImpModel *model) {
    for (uint32_t b = 0; b < model->bones; b++)
        if (model->parent[b] >= (int)b || (b && model->parent[b] < 0)) return 0;
    for (uint32_t p = 0; p < model->parts && p < model->bones; p++)
        if (model->part[p].tri_skin || model->part[p].quad_skin) return 0;
    return model->bones != 0;
}

static void load_field_moves(unsigned kind, const PeImpModel *model) {
    if (!field_rig_supported(model)) return;
    char id[PE_IMP_ID_MAX], why[160], game[16];
    PeImpAnimation animation = {0};
    snprintf(id, sizeof id, "%s:enemy/em%02x/moves", room_game(game, sizeof game), kind);
    if (pe_imp_catalog_animation(s_store, id, &animation, why, sizeof why)) return;
    if (animation.bones == model->bones) {
        pe_re_story_fit_moves(&animation, s_field_mesh[kind].own_legs, s_field_mesh[kind].legs);
        s_field_mesh[kind].moves = animation;
        return;
    }
    pe_imp_animation_free(&animation);
}

/* A story pack's look for `kind`, in place of `model`: the moves, the number and what the scripts do stay the
 * person's own. One that can't be worn leaves `model` as it is, and says why in the log. */
static void wear_look(unsigned kind, const char *id, PeImpModel *model) {
    const char *look = pe_re_story_look(id);
    PeImpModel other = {0};
    char why[160] = "";
    if (!look) return;
    if (pe_imp_catalog_model(s_store, look, &other, why, sizeof why) || pe_re_story_fits(model, &other, why, sizeof why) ||
        (!field_texture_fits(&other) && snprintf(why, sizeof why, "its picture is too large"))) {
        pe_mod_log("pe_re_play", "story pack: %s can't look like %s: %s", id, look, why);
        pe_imp_model_free(&other);
        return;
    }
    pe_re_story_legs(model, &other, &s_field_mesh[kind].own_legs, &s_field_mesh[kind].legs);
    pe_imp_model_free(model);
    *model = other;
    pe_mod_log("pe_re_play", "story pack: %s looks like %s", id, look);
}

static unsigned s_story;                       /* the packs everyone was dressed by (pe_re_story_version) */
static void reload_field_meshes(void);
static void load_field_meshes(void) {
    if (s_story != pe_re_story_version()) {        /* they changed: everyone is dressed again */
        s_story = pe_re_story_version();
        reload_field_meshes();
        return;
    }
    int wanted[FIELD_MESH_KINDS] = {0};
    for (int i = 0; i < s_placement_count; i++) {
        const unsigned kind = s_placements[i].kind;
        if (show_placement_mesh(&s_placements[i])) wanted[kind] = 1;
    }
    for (unsigned kind = 0; kind < FIELD_MESH_KINDS; kind++) {
        PeImpModel *model = &s_field_mesh[kind].model;
        if (!wanted[kind]) {
            if (s_field_mesh[kind].tried) free_field_mesh(kind);
            continue;
        }
        if (s_field_mesh[kind].tried) continue;
        s_field_mesh[kind].tried = 1;
        char id[PE_IMP_ID_MAX], why[160] = "", game[16];
        snprintf(id, sizeof id, "%s:enemy/em%02x", room_game(game, sizeof game), kind);
        if (pe_imp_catalog_model(s_store, id, model, why, sizeof why)) continue;
        wear_look(kind, id, model);
        int64_t foot = INT64_MIN;
        unsigned first_page = 16, first_palette = 512;
        for (uint32_t b = 0; b < model->parts && b < model->bones; b++) {
            const PeImpPart *part = &model->part[b];
            for (int quad = 0; quad < 2; quad++) {
                const PeImpFace *faces = quad ? part->quad : part->tri;
                const uint32_t count = quad ? part->quads : part->tris;
                const int offset = (quad ? part->quad_skin : part->tri_skin) ? 0 : model->pos[b][1];
                for (uint32_t i = 0; i < count; i++) {
                    const unsigned page = faces[i].page & 15u, palette = faces[i].clut >> 6;
                    if (page < first_page) first_page = page;
                    if (palette < first_palette) first_palette = palette;
                    for (int v = 0; v < 3 + quad; v++) {
                        const int64_t y = (int64_t)faces[i].v[v][1] + offset;
                        if (y > foot) foot = y;
                    }
                }
            }
        }
        s_field_mesh[kind].foot_y = foot == INT64_MIN ? 0 : foot;
        s_field_mesh[kind].first_page = first_page;
        s_field_mesh[kind].first_palette = first_palette;
        load_field_moves(kind, model);
    }
}

static void clear_actor_banks(void) {
    for (unsigned i = 0; i < PE_RE_ENEMIES_MAX; i++) {
        s_actor_bank[i].asset[0] = 0;
        pe_imp_animation_free(&s_actor_bank[i].moves);
    }
}

static const PeImpAnimation *field_actor_moves(const PeReSceneActor *scene, const PeImpModel *model,
                                               const PeImpAnimation *stock) {
    /* a person's bank clip numbers its moves within that bank (scene->bank holds it); other clips
     * index the actor's whole move list, or the room's past its end */
    const int banked = !scene->room_clip && scene->clip_bank >= PE_RE_CLIP_OWN && scene->clip_bank <= PE_RE_CLIP_SUB1;
    if (!scene->direct || (!scene->room_clip && !banked && scene->move < stock->moves)) return stock;
    if (!scene->bank[0] || scene->slot >= PE_RE_ENEMIES_MAX || !field_rig_supported(model)) return scene->room_clip ? NULL : stock;
    const unsigned slot = scene->slot;
    if (strcmp(s_actor_bank[slot].asset, scene->bank) || s_actor_bank[slot].kind != scene->kind) {
        char why[160];
        pe_imp_animation_free(&s_actor_bank[slot].moves);
        snprintf(s_actor_bank[slot].asset, sizeof s_actor_bank[slot].asset, "%s", scene->bank);
        s_actor_bank[slot].kind = scene->kind;
        if (!pe_imp_catalog_animation(s_store, scene->bank, &s_actor_bank[slot].moves, why, sizeof why))
            pe_re_story_fit_moves(&s_actor_bank[slot].moves, s_field_mesh[scene->kind].own_legs, s_field_mesh[scene->kind].legs);
        else
            pe_mod_log("pe_re_play", "Scene actor %u EM%02x could not load %s: %s", slot, scene->kind, scene->bank, why);
    }
    const PeImpAnimation *room = &s_actor_bank[slot].moves;
    if (room->bones == model->bones && scene->move < room->moves) return room;
    return scene->room_clip ? NULL : stock;
}

/* Placements are independent of imported models: this replaces the renderer's cache only. */
static void reload_field_meshes(void) {
    clear_actor_banks();
    clear_player_clip();
    free_door_meshes();
    clear_field_texture();
    for (unsigned kind = 0; kind < FIELD_MESH_KINDS; kind++)
        if (s_field_mesh[kind].tried) free_field_mesh(kind);
    load_field_meshes();
}

static int on_import_published(void *ctx, void *user) {
    (void)ctx;
    (void)user;
    reload_field_meshes();
    return 0;
}

typedef struct FieldBonePose {
    double r[3][3], t[3];
} FieldBonePose;

static struct {
    double x, y, z, cs, sn;
    double rm[3][3];                       /* the body's whole turn as drawn (cs, sn: its yaw alone) */
    uint32_t drawn;                        /* the vblank it was last drawn on */
    unsigned bones;
    FieldBonePose pose[PE_IMP_MODEL_BONES_MAX];
} s_effect_pose[PE_RE_ENEMIES_MAX + 1];   /* the enemies' slots, then the partner's (placement slot 0xFF) */
#define PARTNER_POSE PE_RE_ENEMIES_MAX

/* RE2's human rig (15 bones: players, zombies, the people): bone 8 is the head with the neck. */
#define HUMAN_RIG_BONES 15
#define HUMAN_RIG_HEAD 8

static const PeReActorPartEdit *part_edit(const PeReSceneActor *scene, uint32_t bone) {
    for (int i = 0; scene && i < scene->nedits; i++)
        if (scene->edit[i].part == bone) return &scene->edit[i];
    return NULL;
}

/* Does the scene actor change its bones (Plc_neck, Parts_set)? Then it is posed even standing still. */
static int scene_edits_pose(const PeReSceneActor *scene) {
    return scene && (scene->nedits || scene->neck_yaw || scene->neck_pitch);
}

/* `frame` NULL: the rest pose (no turns). `scene` places the root and EM3F's parts; `edits`' head turn
 * and part edits apply in every pose. */
static void field_pose(const PeImpModel *model, const int16_t *frame, const int16_t *first,
                       const PeReSceneActor *scene, const PeReSceneActor *edits, FieldBonePose *pose) {
    const int human = model->bones == HUMAN_RIG_BONES;
    for (uint32_t b = 0; b < model->bones; b++) {
        int16_t angle[3] = {0, 0, 0};
        if (frame) memcpy(angle, frame + 3 + 3 * b, sizeof angle);
        const PeReActorPartEdit *edit = part_edit(edits, b);
        for (int k = 0; edit && k < 3; k++)
            if (edit->rot_set & (1u << k)) angle[k] = edit->rot[k];
        PeM3 rotation;
        re2_rotation(angle, rotation);
        if (edits && human && b == HUMAN_RIG_HEAD && (edits->neck_yaw || edits->neck_pitch)) {
            /* Plc_neck: the head turned on its own frame (yaw about its up, pitch about its side) */
            const int16_t neck[3] = {0, edits->neck_yaw, edits->neck_pitch};
            PeM3 turn, turned;
            re2_rotation(neck, turn);
            for (int r = 0; r < 3; r++)
                for (int c = 0; c < 3; c++)
                    turned[r][c] = rotation[r][0] * turn[0][c] + rotation[r][1] * turn[1][c] +
                                   rotation[r][2] * turn[2][c];
            memcpy(rotation, turned, sizeof turned);
        }
        for (int r = 0; r < 3; r++) {
            if (b == 0) {
                memcpy(pose[b].r[r], rotation[r], sizeof rotation[r]);
                /* Field simulation supplies horizontal displacement. Use the clip's own root Y
                 * (relative to the floor in RE2 EMR animations) so crouched, crawling, and lying
                 * poses rest on the floor instead of floating at bind-pose standing height. */
                pose[b].t[r] = !frame ? model->pos[0][r] :
                               scene ? frame[r] : (r == 1 ? (double)frame[r] : model->pos[0][r]);
                continue;
            }
            const FieldBonePose *parent = &pose[model->parent[b]];
            pose[b].t[r] = parent->t[r];
            for (int c = 0; c < 3; c++) {
                int offset = edit && (edit->pos_set & (1u << c)) ? edit->pos[c] : model->rel[b][c];
                if (scene && scene->kind == 0x3f && c == 1) {
                    const int part = b == 1 ? 0 : b == 2 ? 1 : b >= 4 && b <= 10 && !(b & 1) ? 2 : -1;
                    if (part >= 0) offset = (scene->absolute_parts ? 0 : offset) + scene->part_y[part];
                }
                pose[b].t[r] += parent->r[r][c] * offset;
                pose[b].r[r][c] = parent->r[r][0] * rotation[0][c] + parent->r[r][1] * rotation[1][c] +
                                  parent->r[r][2] * rotation[2][c];
            }
        }
    }
}

static unsigned face_colour(const PeImpModel *model, const PeImpFace *face, const int corners[3],
                            unsigned first_page, unsigned first_palette) {
    unsigned sum[3] = {0}, pixels = 0;
    const unsigned page = (face->page & 15u) - first_page, palette = (face->clut >> 6) - first_palette;
    if (palette >= model->pal_rows) return 0;
    for (int i = 0; i < 3; i++) {
        const unsigned u = face->uv[corners[i]][0] + 128u * page;
        const unsigned v = face->uv[corners[i]][1];
        if (u >= model->w || v >= model->h) continue;
        const unsigned pixel = model->pal[palette][model->image[v * model->w + u]];
        if (!pixel) continue;
        for (int c = 0; c < 3; c++) sum[c] += (pixel >> (5 * c)) & 31;
        pixels++;
    }
    if (!pixels) return 0;
    return 0x10000u | (sum[0] / pixels) | (sum[1] / pixels) << 5 | (sum[2] / pixels) << 10;
}

/* Kendo's routine (SPL.C Spl_mv48 -> Spl_chenge02): once his Type has bit 0x100, these parts take the
 * texture page two on from his first and the palette row two on (his third atlas column and palette). */
static int kendo_alternate_part(const PeReEnemyPlacement *p, unsigned part) {
    static const uint16_t parts = 1u << 0 | 1u << 1 | 1u << 2 | 1u << 3 | 1u << 5 | 1u << 6 | 1u << 9 | 1u << 10 |
                                  1u << 12 | 1u << 13;
    return p->kind == PE_RE_KENDO && !s_field_mesh[p->kind].legs && (p->behaviour & 0x100) && part < 16 && (parts >> part & 1);
}

/* Where a face's texels are: its page word, and what to add to its (halved) u and v. */
typedef struct {
    unsigned page, u, v;
} FieldFacePlace;

static int field_face_texture(const PeImpModel *model, const PeImpFace *face, const int corners[3],
                              unsigned first_page, unsigned first_palette, const FieldTexture *texture, unsigned *clut,
                              FieldFacePlace *place, int alternate, unsigned *u_shift_out) {
    unsigned column = (face->page & 15u) - first_page;
    unsigned palette = (face->clut >> 6) - first_palette;
    if (alternate && texture->columns > 2 && model->pal_rows > 2) column = 2, palette = 2;
    /* Support 8-bit 256-pixel pages whose U coordinates spill into the adjacent 128px column (e.g. EM36). */
    unsigned u_shift = 0;
    unsigned max_u = 128;
    if (face->uv[corners[0]][0] >= 128 && face->uv[corners[1]][0] >= 128 && face->uv[corners[2]][0] >= 128) {
        u_shift = 128;
        column += 1;
    } else if (column + 1 < texture->columns) {
        /* The atlas's columns lie side by side, so u = 0..255 reads on into the next one. */
        max_u = 256;
    }
    if (column >= texture->columns || palette >= model->pal_rows) return 0;
    for (int i = 0; i < 3; i++) {
        const unsigned u = face->uv[corners[i]][0] - u_shift, v = face->uv[corners[i]][1];
        if (u >= max_u || column * 128 + u >= model->w || v >= model->h)
            return 0;
    }
    const PeTexPlacement *at = &texture->hold.at;
    /* 8-bit: a column is 32 words, half a texture page */
    place->page = pe_tex_face_page(at, 0x80u, (int)(column / 2));
    place->u = at->u_offset + (column & 1u) * 64u;
    place->v = at->v_offset;
    *clut = pe_tex_face_clut(at, (int)palette, 0);
    if (u_shift_out) *u_shift_out = u_shift;
    return 1;
}

static void draw_shadows(RenderNativeTag *ordering, int slot, unsigned shade,
                         const PeReActorShadow *shadows, int count) {
    static const double k_cos[SHADOW_SEGMENTS] = {1.0, 0.70710678, 0.0, -0.70710678, -1.0, -0.70710678, 0.0, 0.70710678};
    static const double k_sin[SHADOW_SEGMENTS] = {0.0, 0.70710678, 1.0, 0.70710678, 0.0, -0.70710678, -1.0, -0.70710678};
    int used = 0;
    const int cap = PE_RE_LOOK_ACTORS * SHADOW_SEGMENTS;
    for (int i = 0; i < count && used < cap; i++) {
        const PeReActorShadow *sh = &shadows[i];
        const double cx = sh->x;
        const double cy = (sh->work == 0 && s_walk.active && !s_backdrop.on) ? s_walk.y : sh->y;
        const double cz = sh->z;
        double center[3];
        if (!project_field_point(cx, cy, cz, center)) continue;
        const double yaw = sh->dir * FIELD_TURN_RADIANS;
        const double cs = cos(yaw), sn = sin(yaw);
        double rim[SHADOW_SEGMENTS][3];
        int rim_ok[SHADOW_SEGMENTS];
        for (int k = 0; k < SHADOW_SEGMENTS; k++) {
            const double lx = (double)sh->half_x * k_cos[k];
            const double lz = (double)sh->half_z * k_sin[k];
            rim_ok[k] = project_field_point(cx + lx * cs + lz * sn, cy, cz - lx * sn + lz * cs, rim[k]);
        }
        const u8 cr = (u8)((unsigned)sh->r * shade / 128u);
        const u8 cg = (u8)((unsigned)sh->g * shade / 128u);
        const u8 cb = (u8)((unsigned)sh->b * shade / 128u);
        if (!(cr | cg | cb)) continue;
        for (int k = 0; k < SHADOW_SEGMENTS && used < cap; k++) {
            const int next = (k + 1) % SHADOW_SEGMENTS;
            if (!rim_ok[k] || !rim_ok[next]) continue;
            const double *a = center, *b = rim[k], *c = rim[next];
            if ((a[0] < 0 && b[0] < 0 && c[0] < 0) || (a[0] >= PIC_W && b[0] >= PIC_W && c[0] >= PIC_W) ||
                (a[1] < 0 && b[1] < 0 && c[1] < 0) || (a[1] >= FIELD_H && b[1] >= FIELD_H && c[1] >= FIELD_H)) continue;
            int bucket = (int)((a[2] + b[2] + c[2]) / 3.0) + 2;
            if (bucket <= FIELD_UI_OT_LAST) bucket = FIELD_UI_OT_LAST + 1;
            if (bucket >= ROOM_BACKGROUND_OT) bucket = ROOM_BACKGROUND_OT - 1;
            ShadowTriPacket *p = &s_shadow_tris[slot][used++];
            memset(p, 0, sizeof *p);
            SetDrawTPage(&p->mode, 0, 1, GetTPage(0, 2, 0, 0)); /* abr = 2: subtractive (B - F) */
            p->tri.tag.length = 6;
            p->tri.code = 0x32;                                /* semi-transparent POLY_G3 */
            p->tri.r0 = cr; p->tri.g0 = cg; p->tri.b0 = cb;
            p->tri.x0 = (s16)lround(a[0]); p->tri.y0 = (s16)lround(a[1]);
            p->tri.x1 = (s16)lround(b[0]); p->tri.y1 = (s16)lround(b[1]);
            p->tri.x2 = (s16)lround(c[0]); p->tri.y2 = (s16)lround(c[1]);
            MargePrim(&p->mode, &p->tri);
            p->mode.tag.address = ordering[bucket].address;
            ordering[bucket].address = (uintptr_t)p;
        }
    }
}

/* PE's native shadow sits on the host map. Project a contact shadow onto
 * the imported floor instead, using the same anchor as backdrop_view_matrix.
 * PLAYER.C initializes Kage9 with a 500 by 600 half-extent for Leon. */
static void draw_battle_shadow(RenderNativeTag *ordering, int slot) {
    const FieldActor *aya = g_PlayerEntity;
    if (!aya || !s_camera.distance || (aya->flags & 0x20000040) || (g_GameState.flags & 0x40000)) return;
    const double k = RE_UNITS_PER_PE_UNIT;
    const PeReActorShadow shadow = {
        .x = s_backdrop.room[0] + (aya->pos_x / 65536.0 - s_backdrop.anchor[0]) * k,
        .y = s_backdrop.room[1],
        .z = s_backdrop.room[2] + (aya->pos_z / 65536.0 - s_backdrop.anchor[2]) * k,
        .dir = aya->rot_y,
        .half_x = 500, .half_z = 600,
        .r = 48, .g = 48, .b = 48
    };
    draw_shadows(ordering, slot, 128, &shadow, 1);
}

static void free_model_slot(FieldModelSlot *m) {
    release_field_texture_ref(&m->texture);
    free(m->swap_pal);
    pe_imp_model_free(&m->model);
    memset(m, 0, sizeof *m);
}

static void free_door_mesh(int i) { free_model_slot(&s_door_mesh[i]); }

static void free_object_meshes(void);
static void free_door_meshes(void) {
    free_object_meshes();
    s_door_count = 0;
    s_part_fx_count = 0;
    s_mirror = (PeReMirror){0};
    for (int i = 0; i < PE_RE_DOOR_MODELS; i++) free_door_mesh(i);
}

/* Slot `m`'s model, loaded when its asset changes (logged once, as `what` `i`, when it can't be). */
static void load_model_slot(FieldModelSlot *m, const char *asset, const char *what, int i) {
    if (!strcmp(m->asset, asset)) return;
    free_model_slot(m);
    snprintf(m->asset, sizeof m->asset, "%s", asset);
    char why[160] = "";
    PeImpModel *model = &m->model;
    if (pe_imp_catalog_model(s_store, asset, model, why, sizeof why)) {
        pe_mod_log("pe_re_play", "%s %d: no %s (%s)", what, i, asset, why);
        return;
    }
    unsigned first_page = 16, first_palette = 512;
    for (uint32_t b = 0; b < model->parts && b < model->bones; b++)
        for (int quad = 0; quad < 2; quad++) {
            const PeImpFace *faces = quad ? model->part[b].quad : model->part[b].tri;
            const uint32_t count = quad ? model->part[b].quads : model->part[b].tris;
            for (uint32_t f = 0; f < count; f++) {
                if ((faces[f].page & 15u) < first_page) first_page = faces[f].page & 15u;
                if ((unsigned)(faces[f].clut >> 6) < first_palette) first_palette = faces[f].clut >> 6;
            }
        }
    m->first_page = first_page, m->first_palette = first_palette;
    m->loaded = 1;
}

/* Door `i`'s model, loaded when its asset changes. */
static void load_door_mesh(int i, const char *asset) { load_model_slot(&s_door_mesh[i], asset, "Door model", i); }

/* Slot `m`'s texture, uploaded on its first draw (and again if it was let go, or the texture memory took
 * it back). Every catalog model drawn rigid gets its texture here. Good for this frame only. */
static const FieldTexture *model_slot_texture(FieldModelSlot *m, const char *what, int i) {
    if (field_texture_of(m->texture) && !field_texture_ready(&m->texture))
        m->texture_failed = pe_re_tex_failure(&s_texture_slots);
    if (!field_texture_of(m->texture) && !pe_re_tex_failed(&s_texture_slots, m->texture_failed)) {
        char label[32];
        snprintf(label, sizeof label, "%s %d", what, i);
        m->texture = upload_model_texture(m->swap_pal ? &m->swap_model : &m->model, label);
        if (!field_texture_of(m->texture)) m->texture_failed = pe_re_tex_failure(&s_texture_slots);
    }
    return field_texture_of(m->texture);
}

/* Get slot `m`'s swapped colours ready for object `o` (pe_re_scene_object.h): its texture held again
 * with a palette row for each block, as many as texture memory's palette rows leave room for. The
 * palette row of block `block` (counted as the texture's rows), or -1 when it isn't ready. */
static int model_slot_swap_row(FieldModelSlot *m, const PeReSceneObject *o, unsigned block) {
    const PeImpModel *model = &m->model;
    const int from = (int)o->swap_row;
    if (!model->pal || from >= (int)model->pal_rows) return -1;
    int want = o->swap_blocks;
    if (want > FIELD_CLUT_ROWS - (int)model->pal_rows) want = FIELD_CLUT_ROWS - (int)model->pal_rows;
    if (want <= 0) return -1;
    if (!m->swap_pal || m->swap_from != from || m->swap_rows != want) {
        uint16_t (*pal)[256] = malloc(sizeof *pal * (model->pal_rows + (uint32_t)want));
        if (!pal) return -1;
        memcpy(pal, model->pal, sizeof *pal * model->pal_rows);
        for (int k = 0; k < want; k++) {
            memcpy(pal[model->pal_rows + k], model->pal[from], sizeof *pal);
            memcpy(pal[model->pal_rows + k], &model->pal[from][16 * k], 16 * sizeof(uint16_t));
        }
        release_field_texture_ref(&m->texture);
        m->texture_failed = 0;
        free(m->swap_pal);
        m->swap_pal = pal, m->swap_from = from, m->swap_rows = want;
        m->swap_model = *model;
        m->swap_model.pal = pal, m->swap_model.pal_rows = model->pal_rows + (uint32_t)want;
    }
    return (int)block < m->swap_rows ? (int)(model->pal_rows + block) : -1;
}

static void draw_door_models(RenderNativeTag *ordering, int slot, unsigned shade) {
    static const int split[2][3] = {{0, 1, 2}, {1, 3, 2}};
    for (int d = 0; d < s_door_count; d++) {
        const PeReDoorModelDraw *door = &s_doors[d];
        const int i = door->index;
        if (i >= PE_RE_DOOR_MODELS || !s_door_mesh[i].loaded) continue;
        const PeImpModel *model = &s_door_mesh[i].model;
        const FieldTexture *texture = model_slot_texture(&s_door_mesh[i], "door model", i);
        const int16_t angle[3] = {door->dir_x, door->dir_y, door->dir_z};
        PeM3 rm;
        re2_rotation(angle, rm);
        uint8_t lit[3] = {255, 255, 255};
        if (s_room_light.active) pe_re_light_sample(&s_room_light, door->x, door->y - 900.0, door->z, lit);
        const u8 tr = (u8)((unsigned)lit[0] * shade / 255u), tg = (u8)((unsigned)lit[1] * shade / 255u),
                 tb = (u8)((unsigned)lit[2] * shade / 255u);
        int emitted = 0;
        for (uint32_t b = 0; b < model->parts && b < model->bones; b++) {
            const PeImpPart *part = &model->part[b];
            static const int32_t zero[3] = {0};
            for (int quad = 0; quad < 2; quad++) {
                const PeImpFace *faces = quad ? part->quad : part->tri;
                const uint32_t count = quad ? part->quads : part->tris;
                const int32_t *offset = (quad ? part->quad_skin : part->tri_skin) ? zero : model->pos[b];
                for (uint32_t j = 0; j < count && emitted < DOOR_TRIANGLES; j++) {
                    const PeImpFace *f = &faces[j];
                    double screen[4][3];
                    int visible = 0;
                    for (int k = 0; k < 3 + quad; k++) {
                        double mesh[3];
                        for (int a = 0; a < 3; a++) mesh[a] = (double)f->v[k][a] + offset[a];
                        const double rx = rm[0][0] * mesh[0] + rm[0][1] * mesh[1] + rm[0][2] * mesh[2];
                        const double ry = rm[1][0] * mesh[0] + rm[1][1] * mesh[1] + rm[1][2] * mesh[2];
                        const double rz = rm[2][0] * mesh[0] + rm[2][1] * mesh[1] + rm[2][2] * mesh[2];
                        if (project_field_point(door->x + rx, door->y + ry, door->z + rz, screen[k])) visible |= 1 << k;
                    }
                    for (int t = 0; t <= quad && emitted < DOOR_TRIANGLES; t++) {
                        const int *v = split[t];
                        if ((visible & (t ? 14 : 7)) != (t ? 14 : 7)) continue;
                        const double *a = screen[v[0]], *e = screen[v[1]], *c = screen[v[2]];
                        if ((a[0] < 0 && e[0] < 0 && c[0] < 0) || (a[0] >= PIC_W && e[0] >= PIC_W && c[0] >= PIC_W) ||
                            (a[1] < 0 && e[1] < 0 && c[1] < 0) || (a[1] >= FIELD_H && e[1] >= FIELD_H && c[1] >= FIELD_H)) continue;
                        const int depth = (int)((a[2] + e[2] + c[2]) / 3);
                        const int bucket = depth <= FIELD_UI_OT_LAST ? FIELD_UI_OT_LAST + 1 : depth;
                        unsigned clut, u_shift = 0;
                        FieldFacePlace place;
                        if (texture && field_face_texture(model, f, v, s_door_mesh[i].first_page, s_door_mesh[i].first_palette,
                                                          texture, &clut, &place, 0, &u_shift)) {
                            const unsigned u_offset = place.u, v_offset = place.v;
                            FieldTexturedTriangle *packet = &s_door_tex_packets[slot][i][emitted++];
                            *packet = (FieldTexturedTriangle){
                                .color.bytes = {tr, tg, tb, 0x24},
                                .x0 = (uint16_t)(int)lround(a[0]), .y0 = (uint16_t)(int)lround(a[1]),
                                .x1 = (uint16_t)(int)lround(e[0]), .y1 = (uint16_t)(int)lround(e[1]),
                                .x2 = (uint16_t)(int)lround(c[0]), .y2 = (uint16_t)(int)lround(c[1]),
                                .u0 = u_offset + (f->uv[v[0]][0] - u_shift) / 2, .v0 = v_offset + f->uv[v[0]][1] / 2, .clut = clut,
                                .u1 = u_offset + (f->uv[v[1]][0] - u_shift) / 2, .v1 = v_offset + f->uv[v[1]][1] / 2,
                                .page = (uint16_t)place.page,
                                .u2 = u_offset + (f->uv[v[2]][0] - u_shift) / 2, .v2 = v_offset + f->uv[v[2]][1] / 2
                            };
                            packet->tag.length = 7;
                            packet->tag.address = ordering[bucket].address;
                            ordering[bucket].address = (uintptr_t)packet;
                            continue;
                        }
                        const unsigned rgb = face_colour(model, f, v, s_door_mesh[i].first_page, s_door_mesh[i].first_palette);
                        if (!rgb) continue;
                        RenderColorTrianglePacket *packet = &s_door_packets[slot][i][emitted++];
                        *packet = (RenderColorTrianglePacket){
                            .color.bytes = {(u8)((rgb & 31) * 8 * tr / 128), (u8)(((rgb >> 5) & 31) * 8 * tg / 128),
                                            (u8)(((rgb >> 10) & 31) * 8 * tb / 128), 0x20},
                            .x0 = (uint16_t)(int)lround(a[0]), .y0 = (uint16_t)(int)lround(a[1]),
                            .x1 = (uint16_t)(int)lround(e[0]), .y1 = (uint16_t)(int)lround(e[1]),
                            .x2 = (uint16_t)(int)lround(c[0]), .y2 = (uint16_t)(int)lround(c[1])
                        };
                        packet->tag.length = 4;
                        packet->tag.address = ordering[bucket].address;
                        ordering[bucket].address = (uintptr_t)packet;
                    }
                }
            }
        }
    }
}

/* ---- scene objects (ReHost.set_scene_objects): any game's placed room models ---- */

void pe_re_stage_set_scene_objects(const PeReSceneObject *objects, int count, const PeReSurfacePiece *pieces,
                                   int npieces) {
    if (!objects || count <= 0) count = 0, npieces = 0;
    if (count > PE_RE_SCENE_OBJECTS_MAX) count = PE_RE_SCENE_OBJECTS_MAX;
    if (!pieces || npieces <= 0) npieces = 0;
    if (npieces > PE_RE_SURFACE_PIECES_MAX) npieces = PE_RE_SURFACE_PIECES_MAX;
    if (count) memcpy(s_objects, objects, (size_t)count * sizeof *objects);
    if (npieces) memcpy(s_object_pieces, pieces, (size_t)npieces * sizeof *pieces);
    s_object_count = count, s_object_piece_count = npieces;
}

static void free_object_meshes(void) {
    s_object_count = s_object_piece_count = 0;
    for (int i = 0; i < PE_RE_SCENE_OBJECTS_MAX; i++) free_model_slot(&s_object_mesh[i]);
}

/* The model slot an object is kept in: by its key, so one that comes and goes isn't read again */
static FieldModelSlot *object_slot(const PeReSceneObject *o, int index) {
    FieldModelSlot *m = &s_object_mesh[(o->key < PE_RE_SCENE_OBJECTS_MAX ? o->key : (unsigned)index) % PE_RE_SCENE_OBJECTS_MAX];
    if (o->asset[0]) load_model_slot(m, o->asset, "Scene object", (int)o->key);
    return m;
}

/* Face `n` of a model, counted part by part, triangles then quads (pe_re_scene_object.h), and its part */
static const PeImpFace *model_face(const PeImpModel *model, unsigned n, uint32_t *part, int *quad) {
    for (uint32_t b = 0; b < model->parts; b++) {
        if (n < model->part[b].tris) { *part = b, *quad = 0; return &model->part[b].tri[n]; }
        n -= model->part[b].tris;
        if (n < model->part[b].quads) { *part = b, *quad = 1; return &model->part[b].quad[n]; }
        n -= model->part[b].quads;
    }
    return NULL;
}

/* An object's corner in the room: its rotation (4096 for 1.0) and place */
static void object_point(const PeReSceneObject *o, const double v[3], double out[3]) {
    for (int a = 0; a < 3; a++)
        out[a] = o->pos[a] + (o->rot[a][0] * v[0] + o->rot[a][1] * v[1] + o->rot[a][2] * v[2]) / 4096.0;
}

/* One triangle of an object, its corners already on screen: textured from the model's page, else in
 * the face's colour; half see-through in the face's own page blend with `blend`. 1 when linked. */
static int object_triangle(RenderNativeTag *ordering, int slot, int *used, FieldModelSlot *m, const PeImpFace *f,
                           const int v[3], double screen[][3], const u8 tint[3], int blend, int index, int clut_row) {
    const double *a = screen[v[0]], *e = screen[v[1]], *c = screen[v[2]];
    if ((a[0] < 0 && e[0] < 0 && c[0] < 0) || (a[0] >= PIC_W && e[0] >= PIC_W && c[0] >= PIC_W) ||
        (a[1] < 0 && e[1] < 0 && c[1] < 0) || (a[1] >= FIELD_H && e[1] >= FIELD_H && c[1] >= FIELD_H)) return 0;
    if (*used >= OBJECT_TRIANGLES) return 0;
    const int depth = (int)((a[2] + e[2] + c[2]) / 3);
    int bucket = depth <= FIELD_UI_OT_LAST ? FIELD_UI_OT_LAST + 1 : depth;
    if (bucket >= ROOM_BACKGROUND_OT) bucket = ROOM_BACKGROUND_OT - 1;
    blend = blend || (f->page & PE_IMP_FACE_BLEND);
    unsigned clut, u_shift = 0;
    FieldFacePlace place;
    const FieldTexture *texture = model_slot_texture(m, "Scene object", index);
    if (texture && field_face_texture(&m->model, f, v, m->first_page, m->first_palette, texture, &clut, &place, 0,
                                      &u_shift)) {
        if (clut_row >= 0) clut = pe_tex_face_clut(&texture->hold.at, clut_row, 0);
        FieldTexturedTriangle *packet = &s_object_tex_packets[slot][(*used)++];
        *packet = (FieldTexturedTriangle){
            .color.bytes = {tint[0], tint[1], tint[2], (u8)(blend ? 0x26 : 0x24)},
            .x0 = (uint16_t)(int)lround(a[0]), .y0 = (uint16_t)(int)lround(a[1]),
            .x1 = (uint16_t)(int)lround(e[0]), .y1 = (uint16_t)(int)lround(e[1]),
            .x2 = (uint16_t)(int)lround(c[0]), .y2 = (uint16_t)(int)lround(c[1]),
            .u0 = place.u + (f->uv[v[0]][0] - u_shift) / 2, .v0 = place.v + f->uv[v[0]][1] / 2, .clut = clut,
            .u1 = place.u + (f->uv[v[1]][0] - u_shift) / 2, .v1 = place.v + f->uv[v[1]][1] / 2,
            .page = (uint16_t)(place.page | (blend ? (f->page & 0x60u) : 0u)),
            .u2 = place.u + (f->uv[v[2]][0] - u_shift) / 2, .v2 = place.v + f->uv[v[2]][1] / 2
        };
        packet->tag.length = 7;
        packet->tag.address = ordering[bucket].address;
        ordering[bucket].address = (uintptr_t)packet;
        return 1;
    }
    const unsigned rgb = face_colour(&m->model, f, v, m->first_page, m->first_palette);
    if (!rgb) return 0;
    RenderColorTrianglePacket *packet = &s_object_packets[slot][(*used)++];
    *packet = (RenderColorTrianglePacket){
        .color.bytes = {(u8)((rgb & 31) * 8 * tint[0] / 128), (u8)(((rgb >> 5) & 31) * 8 * tint[1] / 128),
                        (u8)(((rgb >> 10) & 31) * 8 * tint[2] / 128), (u8)(blend ? 0x22 : 0x20)},
        .x0 = (uint16_t)(int)lround(a[0]), .y0 = (uint16_t)(int)lround(a[1]),
        .x1 = (uint16_t)(int)lround(e[0]), .y1 = (uint16_t)(int)lround(e[1]),
        .x2 = (uint16_t)(int)lround(c[0]), .y2 = (uint16_t)(int)lround(c[1])
    };
    packet->tag.length = 4;
    packet->tag.address = ordering[bucket].address;
    ordering[bucket].address = (uintptr_t)packet;
    return 1;
}

/* The room's scene objects as the shared code sent them: each model rigid at its place, lit by the room
 * (or not, when unlit) times its colour, leaving out the faces it names; then the pieces drawn in place
 * of faces, each sorted on its own. Every triangle goes in at its own depth among the actors. */
/* Face `f` of object `o` with its swapped texture block (PE_RE_SOBJ_SWAP_TEXELS) into `out`: 1 when it
 * is on the model's first page, wholly inside the block, and the block it reads is in the picture */
static int object_swap_texels(const FieldModelSlot *m, const PeReSceneObject *o, const PeImpFace *f, int corners,
                              PeImpFace *out) {
    if ((f->page & 15u) != m->first_page || !(o->tex_du | o->tex_dv)) return 0;
    for (int k = 0; k < corners; k++) {
        const unsigned u = f->uv[k][0], v = f->uv[k][1];
        if (u >= o->tex_w || v >= o->tex_h || u + o->tex_du > 255u || v + o->tex_dv > 255u ||
            v + o->tex_dv >= m->model.h) return 0;
    }
    *out = *f;
    for (int k = 0; k < corners; k++)
        out->uv[k][0] = (uint8_t)(f->uv[k][0] + o->tex_du), out->uv[k][1] = (uint8_t)(f->uv[k][1] + o->tex_dv);
    return 1;
}

static void draw_scene_objects(RenderNativeTag *ordering, int slot, unsigned shade) {
    static const int split[2][3] = {{0, 1, 2}, {1, 3, 2}};
    int used = 0;
    for (int i = 0; i < s_object_count; i++) {
        const PeReSceneObject *o = &s_objects[i];
        FieldModelSlot *m = object_slot(o, i);
        if (!m->loaded) continue;
        uint8_t lit[3] = {255, 255, 255};
        if (!(o->flags & PE_RE_SOBJ_UNLIT) && s_room_light.active)
            pe_re_light_sample(&s_room_light, o->light_at[0], o->light_at[1], o->light_at[2], lit);
        u8 tint[3];
        const int burst = (o->flags & PE_RE_SOBJ_BURST) != 0;   /* breaking apart: at its burst colour */
        for (int k = 0; k < 3; k++) {
            const unsigned t = (unsigned)lit[k] * shade / 255u * (burst ? o->burst_rgb[k] : o->rgb[k]) / 128u;
            tint[k] = (u8)(t > 255 ? 255 : t);
        }
        const int blend = (o->flags & PE_RE_SOBJ_BLEND) != 0;
        const int clut_row = (o->flags & PE_RE_SOBJ_SWAP_COLOURS) ? model_slot_swap_row(m, o, o->swap_block) : -1;
        const PeImpModel *model = &m->model;
        uint32_t face = 0;
        for (uint32_t b = 0; b < model->parts; b++) {
            const PeImpPart *part = &model->part[b];
            static const int32_t zero[3] = {0};
            for (int quad = 0; quad < 2; quad++) {
                const PeImpFace *faces = quad ? part->quad : part->tri;
                const uint32_t count = quad ? part->quads : part->tris;
                const int32_t *offset = (quad ? part->quad_skin : part->tri_skin) || b >= model->bones ? zero : model->pos[b];
                for (uint32_t j = 0; j < count; j++, face++) {
                    if (pe_re_scene_face_hidden(o, face)) continue;
                    const PeImpFace *f = &faces[j];
                    PeImpFace swapped;
                    if ((o->flags & PE_RE_SOBJ_SWAP_TEXELS) && object_swap_texels(m, o, f, 3 + quad, &swapped)) f = &swapped;
                    double screen[4][3];
                    int visible = 0;
                    double off[3] = {offset[0], offset[1], offset[2]};
                    if (burst)                             /* the face flies off along its own normal */
                        for (int a = 0; a < 3; a++) off[a] += (double)(f->n[0][a] >> 10) * o->burst_push;
                    for (int k = 0; k < 3 + quad; k++) {
                        const double local[3] = {(double)f->v[k][0] + off[0], (double)f->v[k][1] + off[1],
                                                 (double)f->v[k][2] + off[2]};
                        double world[3];
                        object_point(o, local, world);
                        if (project_field_point(world[0], world[1], world[2], screen[k])) visible |= 1 << k;
                    }
                    for (int t = 0; t <= quad; t++)
                        if ((visible & (t ? 14 : 7)) == (t ? 14 : 7))
                            object_triangle(ordering, slot, &used, m, f, split[t], screen, tint, blend, (int)o->key, clut_row);
                }
            }
        }
    }
    for (int i = 0; i < s_object_piece_count; i++) {
        const PeReSurfacePiece *p = &s_object_pieces[i];
        if (p->object >= s_object_count) continue;
        const PeReSceneObject *o = &s_objects[p->object];
        FieldModelSlot *m = object_slot(o, p->object);
        uint32_t part;
        int quad;
        const PeImpFace *at = m->loaded ? model_face(&m->model, p->face, &part, &quad) : NULL;
        if (!at) continue;
        PeImpFace f = *at;                                 /* the face's page and colours, the piece's texels */
        memcpy(f.uv, p->uv, sizeof f.uv);
        double screen[4][3];
        int visible = 0;
        for (int k = 0; k < 4; k++) {
            const double local[3] = {p->v[k][0], p->v[k][1], p->v[k][2]};
            double world[3];
            object_point(o, local, world);
            if (project_field_point(world[0], world[1], world[2], screen[k])) visible |= 1 << k;
        }
        u8 tint[3];
        for (int k = 0; k < 3; k++) tint[k] = (u8)((unsigned)shade * p->rgb[k] / 128u);
        for (int t = 0; t < 2; t++)
            if ((visible & (t ? 14 : 7)) == (t ? 14 : 7))
                object_triangle(ordering, slot, &used, m, &f, split[t], screen, tint, p->blend, (int)o->key, -1);
    }
}

/* A door's scene (pe_re_door; RE2 DOOR.C): black in place of the room, and the door file's own models
 * seen from the door's fixed camera. */
#define DOOR_EYE_X 10000.0               /* DOOR.C Door_camera: the eye at x 10000 looking at the origin */
#define DOOR_SCREEN 290.0                /* Door_init: SetGeomScreen(0x122) */
static int s_door_scene;
static PeReDoorModelDraw s_scene_doors[PE_RE_DOOR_MODELS];
static int s_scene_door_count;
static BlackoutTile s_door_black[2];
typedef struct { uintptr_t packet; uint32_t key; } DoorSceneTri;
static DoorSceneTri s_door_tris[PE_RE_DOOR_MODELS * DOOR_TRIANGLES + DOOR_DIV_PIECES];

/* The room camera's basis (prepare_camera) for that eye: right +z, down +y, forward -x. */
static int project_door_point(const double p[3], double screen[3]) {
    const double forward = DOOR_EYE_X - p[0];
    if (forward < 1) return 0;
    screen[0] = PIC_W / 2 + DOOR_SCREEN * p[2] / forward;
    screen[1] = FIELD_H / 2 + DOOR_SCREEN * p[1] / forward;
    screen[2] = forward;
    return fabs(screen[0]) < 1024 && fabs(screen[1]) < 1024;
}

void pe_re_stage_door_scene(int on, const PeReDoorModelDraw *doors, int count) {
    s_door_scene = on != 0;
    if (!on)                                     /* the next door loads its file again, unsqueezed */
        for (int i = 0; i < PE_RE_DOOR_MODELS; i++) if (s_door_mesh[i].squeezed) free_door_mesh(i);
    if (!on || !doors || count <= 0) {
        s_scene_door_count = 0;
        return;
    }
    if (count > PE_RE_DOOR_MODELS) count = PE_RE_DOOR_MODELS;
    memcpy(s_scene_doors, doors, (size_t)count * sizeof *doors);
    s_scene_door_count = count;
    for (int d = 0; d < count; d++) {
        const int i = doors[d].index;
        if (i >= PE_RE_DOOR_MODELS || !doors[d].asset[0]) continue;
        load_door_mesh(i, doors[d].asset);
        if (!(doors[d].attr2 & 0x2000) || !s_door_mesh[i].loaded || doors[d].model >= s_door_mesh[i].model.parts) continue;
        pe_re_door_squeeze(&s_door_mesh[i].model.part[doors[d].model], doors[d].z_scale);   /* DoorSort, this frame */
        s_door_mesh[i].squeezed = 1;
    }
}

static int door_tri_order(const void *a, const void *b) {
    const uint32_t ka = ((const DoorSceneTri *)a)->key, kb = ((const DoorSceneTri *)b)->key;
    return ka < kb ? -1 : ka > kb;
}

/* Door_Trans and DoorSort: each door's model `model` (its triangle object; DoorSort draws no quads),
 * rotated by its angles at its place, front faces only, lit by the door's three lights over an ambient
 * of 0x44 (0x88 with attr2 0x1000), times its colour (0x80 as made). Drawn after the black, far to near,
 * attr2's layer first: 0x40 (G.pOt2, drawn before G.pOt1), then 0x80 (G.pOt1's far band), then the rest. */
static void draw_door_scene(RenderNativeTag *ordering, int slot) {
    static const double light[3][3] = {{400, 800, -500}, {-1800, -1000, -2700}, {3500, 6700, 1200}};
    static const int corner[3] = {0, 1, 2};
    int used = 0, pieces = 0;
    for (int d = 0; d < s_scene_door_count; d++) {
        const PeReDoorModelDraw *door = &s_scene_doors[d];
        const int i = door->index;
        if (i >= PE_RE_DOOR_MODELS || !s_door_mesh[i].loaded) continue;
        const PeImpModel *model = &s_door_mesh[i].model;
        if (door->model >= model->parts) continue;
        const FieldTexture *texture = model_slot_texture(&s_door_mesh[i], "door model", i);
        const int16_t angle[3] = {door->dir_x, door->dir_y, door->dir_z};
        PeM3 rm;
        re2_rotation(angle, rm);
        const double ambient = (door->attr2 & 0x1000 ? 0x88 : 0x44) * 16.0;
        const unsigned layer = door->attr2 & 0xC0;
        const uint32_t rank = layer == 0x40 ? 0 : layer == 0x80 ? 1 : 2;
        const PeImpPart *part = &model->part[door->model];
        int emitted = 0;
        for (uint32_t j = 0; j < part->tris && emitted < DOOR_TRIANGLES; j++) {
            const PeImpFace *f = &part->tri[j];
            double screen[3][3], corners[3][3], lit = 0;
            int visible = 1;
            for (int k = 0; k < 3 && visible; k++) {
                double *world = corners[k], normal[3] = {0}, length = 0;
                for (int a = 0; a < 3; a++) {
                    world[a] = rm[a][0] * f->v[k][0] + rm[a][1] * f->v[k][1] + rm[a][2] * f->v[k][2];
                    normal[a] = rm[a][0] * f->n[k][0] + rm[a][1] * f->n[k][1] + rm[a][2] * f->n[k][2];
                    length += normal[a] * normal[a];
                }
                world[0] += door->x, world[1] += door->y, world[2] += door->z;
                visible = project_door_point(world, screen[k]);
                length = sqrt(length);
                double sum = ambient;                     /* gte_ncct: BK + LCM (all 1600) x the lights */
                for (int l = 0; length > 0 && l < 3; l++) {
                    const double dot = (light[l][0] * normal[0] + light[l][1] * normal[1] + light[l][2] * normal[2]) / length;
                    if (dot > 0) sum += 1600.0 * dot / 4096.0;
                }
                lit += sum / 3.0;
            }
            if (!visible) continue;
            const double *a = screen[0], *e = screen[1], *c = screen[2];
            if ((e[0] - a[0]) * (c[1] - a[1]) - (e[1] - a[1]) * (c[0] - a[0]) < 0) continue;   /* gte_nclip: a back face */
            if ((a[0] < 0 && e[0] < 0 && c[0] < 0) || (a[0] >= PIC_W && e[0] >= PIC_W && c[0] >= PIC_W) ||
                (a[1] < 0 && e[1] < 0 && c[1] < 0) || (a[1] >= FIELD_H && e[1] >= FIELD_H && c[1] >= FIELD_H)) continue;
            const double depth = (a[2] + e[2] + c[2]) / 3;
            if (depth < 256) continue;                    /* DoorSort links none with its OTZ under 64 */
            const double tint = door->rgb * lit / 4096.0;
            const u8 tone = (u8)(tint > 255 ? 255 : tint < 0 ? 0 : tint);
            const uint32_t far = depth >= 65535 ? 0 : 65535u - (uint32_t)depth;
            const uint32_t key = rank << 16 | far;        /* the order they're drawn in */
            unsigned clut, u_shift = 0;
            FieldFacePlace place;
            if (texture && field_face_texture(model, f, corner, s_door_mesh[i].first_page, s_door_mesh[i].first_palette,
                                              texture, &clut, &place, 0, &u_shift)) {
                const unsigned u_offset = place.u, v_offset = place.v;
                if (door->attr2 & 0x20) {                 /* DivideGT3: the grid, each piece at the face's depth */
                    double grid[DOOR_DIV + 1][DOOR_DIV + 1][3], uv[DOOR_DIV + 1][DOOR_DIV + 1][2];
                    int shown[DOOR_DIV + 1][DOOR_DIV + 1];
                    for (int r = 0; r <= DOOR_DIV; r++)
                        for (int q = 0; q + r <= DOOR_DIV; q++) {
                            const double wb = (double)q / DOOR_DIV, wc = (double)r / DOOR_DIV, wa = 1 - wb - wc;
                            double at[3];
                            for (int a = 0; a < 3; a++) at[a] = wa * corners[0][a] + wb * corners[1][a] + wc * corners[2][a];
                            for (int a = 0; a < 2; a++) uv[r][q][a] = wa * f->uv[0][a] + wb * f->uv[1][a] + wc * f->uv[2][a];
                            shown[r][q] = project_door_point(at, grid[r][q]);
                        }
                    for (int r = 0; r < DOOR_DIV; r++)
                        for (int q = 0; q + r < DOOR_DIV; q++)
                            for (int half = 0; half < 2 && (!half || q + r + 1 < DOOR_DIV); half++) {
                                /* (q, r), (q + 1, r), (q, r + 1); the second half (q + 1, r), (q + 1, r + 1),
                                 * (q, r + 1) fills the square's other side, turning the same way */
                                const int pq[3] = {half ? q + 1 : q, q + 1, q};
                                const int pr[3] = {r, half ? r + 1 : r, r + 1};
                                if (pieces >= DOOR_DIV_PIECES) break;
                                if (!shown[pr[0]][pq[0]] || !shown[pr[1]][pq[1]] || !shown[pr[2]][pq[2]]) continue;
                                const double *g0 = grid[pr[0]][pq[0]], *g1 = grid[pr[1]][pq[1]], *g2 = grid[pr[2]][pq[2]];
                                if ((g0[0] < 0 && g1[0] < 0 && g2[0] < 0) || (g0[0] >= PIC_W && g1[0] >= PIC_W && g2[0] >= PIC_W) ||
                                    (g0[1] < 0 && g1[1] < 0 && g2[1] < 0) || (g0[1] >= FIELD_H && g1[1] >= FIELD_H && g2[1] >= FIELD_H)) continue;
                                const double *t0 = uv[pr[0]][pq[0]], *t1 = uv[pr[1]][pq[1]], *t2 = uv[pr[2]][pq[2]];
                                FieldTexturedTriangle *packet = &s_door_div_packets[slot][pieces++];
                                *packet = (FieldTexturedTriangle){
                                    .color.bytes = {tone, tone, tone, 0x24},
                                    .x0 = (uint16_t)(int)lround(g0[0]), .y0 = (uint16_t)(int)lround(g0[1]),
                                    .x1 = (uint16_t)(int)lround(g1[0]), .y1 = (uint16_t)(int)lround(g1[1]),
                                    .x2 = (uint16_t)(int)lround(g2[0]), .y2 = (uint16_t)(int)lround(g2[1]),
                                    .u0 = u_offset + (unsigned)lround((t0[0] - u_shift) / 2), .v0 = v_offset + (unsigned)lround(t0[1] / 2),
                                    .clut = clut,
                                    .u1 = u_offset + (unsigned)lround((t1[0] - u_shift) / 2), .v1 = v_offset + (unsigned)lround(t1[1] / 2),
                                    .page = (uint16_t)place.page,
                                    .u2 = u_offset + (unsigned)lround((t2[0] - u_shift) / 2), .v2 = v_offset + (unsigned)lround(t2[1] / 2)
                                };
                                packet->tag.length = 7;
                                s_door_tris[used].packet = (uintptr_t)packet, s_door_tris[used++].key = key;
                            }
                    emitted++;
                    continue;
                }
                FieldTexturedTriangle *packet = &s_door_tex_packets[slot][i][emitted++];
                *packet = (FieldTexturedTriangle){
                    .color.bytes = {tone, tone, tone, 0x24},
                    .x0 = (uint16_t)(int)lround(a[0]), .y0 = (uint16_t)(int)lround(a[1]),
                    .x1 = (uint16_t)(int)lround(e[0]), .y1 = (uint16_t)(int)lround(e[1]),
                    .x2 = (uint16_t)(int)lround(c[0]), .y2 = (uint16_t)(int)lround(c[1]),
                    .u0 = u_offset + (f->uv[0][0] - u_shift) / 2, .v0 = v_offset + f->uv[0][1] / 2, .clut = clut,
                    .u1 = u_offset + (f->uv[1][0] - u_shift) / 2, .v1 = v_offset + f->uv[1][1] / 2,
                    .page = (uint16_t)place.page,
                    .u2 = u_offset + (f->uv[2][0] - u_shift) / 2, .v2 = v_offset + f->uv[2][1] / 2
                };
                packet->tag.length = 7;
                s_door_tris[used].packet = (uintptr_t)packet, s_door_tris[used++].key = key;
                continue;
            }
            const unsigned rgb = face_colour(model, f, corner, s_door_mesh[i].first_page, s_door_mesh[i].first_palette);
            if (!rgb) continue;
            RenderColorTrianglePacket *packet = &s_door_packets[slot][i][emitted++];
            *packet = (RenderColorTrianglePacket){
                .color.bytes = {(u8)((rgb & 31) * 8 * tone / 128 > 255 ? 255 : (rgb & 31) * 8 * tone / 128),
                                (u8)(((rgb >> 5) & 31) * 8 * tone / 128 > 255 ? 255 : ((rgb >> 5) & 31) * 8 * tone / 128),
                                (u8)(((rgb >> 10) & 31) * 8 * tone / 128 > 255 ? 255 : ((rgb >> 10) & 31) * 8 * tone / 128), 0x20},
                .x0 = (uint16_t)(int)lround(a[0]), .y0 = (uint16_t)(int)lround(a[1]),
                .x1 = (uint16_t)(int)lround(e[0]), .y1 = (uint16_t)(int)lround(e[1]),
                .x2 = (uint16_t)(int)lround(c[0]), .y2 = (uint16_t)(int)lround(c[1])
            };
            packet->tag.length = 4;
            s_door_tris[used].packet = (uintptr_t)packet, s_door_tris[used++].key = key;
        }
    }
    /* one bucket in front of the room and Aya; a bucket draws its last-linked first, so the black goes in
     * last and the triangles nearest-drawn first */
    RenderNativeTag *bucket = &ordering[FIELD_UI_OT_LAST + 1];
    qsort(s_door_tris, (size_t)used, sizeof *s_door_tris, door_tri_order);
    for (int k = used - 1; k >= 0; k--) {
        RenderNativeTag *tag = (RenderNativeTag *)s_door_tris[k].packet;
        tag->address = bucket->address;
        bucket->address = s_door_tris[k].packet;
    }
    BlackoutTile *t = &s_door_black[slot];
    t->tag.length = 3;
    t->r = t->g = t->b = 0;
    t->code = 0x60;                                    /* opaque solid black TILE */
    t->x0 = 0, t->y0 = 0, t->w = PIC_W, t->h = FIELD_H;
    t->tag.address = bucket->address;
    bucket->address = (uintptr_t)t;
}

/* Small high-contrast shapes at the actor's depth. Foreground masks
 * still cover them, and a field enemy never gets a target arrow. */
static void draw_awareness(RenderNativeTag *ordering, int slot, int index, int alert,
                           double x, double y, double z) {
    static const int8_t brackets[][4] = {
        {-6,-4,2,9}, {5,-4,2,9}, {-4,-4,2,2}, {-4,3,2,2}, {3,-4,2,2}, {3,3,2,2}
    };
    static const int8_t ring[][4] = {
        {-1,-4,3,1}, {-1,4,3,1}, {-4,-1,1,3}, {4,-1,1,3},
        {-3,-3,2,2}, {2,-3,2,2}, {-3,2,2,2}, {2,2,2,2}
    };
    static BlackoutTile tiles[2][PE_RE_ENEMIES_MAX][2][8];
    if (!alert && (!g_BattleModeState || g_BattleTargetCount <= 0)) return;
    double screen[3];
    if (!project_field_point(x, y - 1800, z, screen) || screen[0] < 8 || screen[0] >= PIC_W - 8 ||
        screen[1] < 7 || screen[1] >= FIELD_H - 42) return;
    const int8_t (*shape)[4] = alert ? brackets : ring;
    RenderNativeTag *bucket = &ordering[(int)fmax(FIELD_UI_OT_LAST + 1, screen[2])];
    for (int outline = 0; outline < 2; ++outline) {
        for (int i = 0; i < (alert ? 6 : 8); ++i) {
            BlackoutTile *t = &tiles[slot][index][outline][i];
            t->tag.length = 3;
            t->code = 0x60;
            t->r = outline ? 0 : (alert ? 255 : 215);
            t->g = outline ? 0 : (alert ? 145 : 230);
            t->b = outline ? 0 : (alert ? 25 : 245);
            t->x0 = (s16)lround(screen[0]) + shape[i][0] - outline;
            t->y0 = (s16)lround(screen[1]) + shape[i][1] - outline;
            t->w = shape[i][2] + 2 * outline;
            t->h = shape[i][3] + 2 * outline;
            t->tag.address = bucket->address;
            bucket->address = (uintptr_t)t;
        }
    }
}

/* Ground-standing field poses: compute once per (kind, move_index) how far frame 0's lowest vertex
 * sits from y = 0, so shared-animation models (e.g. EM13 female zombies, EM4A Marvin, crawling/feeding
 * zombies) rest cleanly on the floor while preserving each clip's vertical walk/crawl bounce. */
static double field_ground_offset(unsigned kind, unsigned index, const PeImpModel *model, const PeImpMove *move) {
    if (kind >= FIELD_MESH_KINDS || index >= 64 || kind == 0x21 || kind == 0x2d || kind == 0x2f ||
        kind == 0x4b || pe_re_scene_kind(kind) || !model || model->bones <= 1 || !move || !move->frames) return 0.0;
    if (!s_field_mesh[kind].ground_valid[index]) {
        FieldBonePose p0[PE_IMP_MODEL_BONES_MAX];
        field_pose(model, move->data, move->data, NULL, NULL, p0);
        double bot = -1e9;
        for (uint32_t b = 0; b < model->parts && b < model->bones; b++) {
            const PeImpPart *part = &model->part[b];
            for (int quad = 0; quad < 2; quad++) {
                const PeImpFace *faces = quad ? part->quad : part->tri;
                const uint32_t count = quad ? part->quads : part->tris;
                for (uint32_t j = 0; j < count; j++)
                    for (int k = 0; k < 3 + quad; k++) {
                        const double my = p0[b].t[1] + p0[b].r[1][0] * faces[j].v[k][0] +
                                          p0[b].r[1][1] * faces[j].v[k][1] + p0[b].r[1][2] * faces[j].v[k][2];
                        if (my > bot) bot = my;
                    }
            }
        }
        s_field_mesh[kind].ground_y[index] = bot > -1e8 ? (int16_t)lround(bot) : 0;
        s_field_mesh[kind].ground_valid[index] = 1;
    }
    return (double)s_field_mesh[kind].ground_y[index];
}

static void draw_placement_meshes(RenderNativeTag *ordering, int slot, unsigned shade) {
    static const int split[2][3] = {{0, 1, 2}, {1, 3, 2}};
    const uint64_t vblanks = (uint32_t)Psyz_VideoVSync(-1);
    s_effect_pose[PARTNER_POSE].bones = 0;               /* posed again below while the partner is drawn */
    for (int i = 0; i < s_placement_count; i++) {
        const PeReEnemyPlacement *p = &s_placements[i];
        if (!show_placement_mesh(p)) continue;
        if (s_backdrop.on) {
            if (p->slot >= 32 || !(s_bystanders & (1u << p->slot)) ||
                !pe_re_in_camera_area(s_logic, NULL, s_view, p->x, p->z)) continue;
        } else if (p->slot < 32 && s_hidden_actors >> p->slot & 1) continue;
        const PeReSceneActor *scene = scene_actor_for(p);
        if (!scene && pe_re_scene_kind(p->kind)) continue;
        const PeImpModel *model = &s_field_mesh[p->kind].model;
        const double world_x = scene ? scene->x : p->x;
        double world_y = scene && !scene->field_pose ? scene->y : p->y - (double)s_field_mesh[p->kind].foot_y;
        const double world_z = scene ? scene->z : p->z;
        const int alerted = p->slot < 32 && (s_investigating & (1u << p->slot));
        if ((s_backdrop.on || alerted) && model->parts)
            draw_awareness(ordering, slot, i, alerted, world_x, p->y, world_z);
        /* Imported meshes and Cdir_y already share RE2's +X forward axis.
         * Only Aya's native PE model needs pe_re_facing_of's quarter-turn. */
        const double angle = (scene ? scene->dir : p->dir) * FIELD_TURN_RADIANS;
        const double cs = cos(angle), sn = sin(angle);
        const int has_3d_rot = scene && (scene->dir_x || scene->dir_z);
        double rm[3][3] = {{cs, 0.0, sn}, {0.0, 1.0, 0.0}, {-sn, 0.0, cs}};
        if (has_3d_rot) {
            const double rx = scene->dir_x * FIELD_TURN_RADIANS;
            const double rz = scene->dir_z * FIELD_TURN_RADIANS;
            const double sx = sin(rx), cx = cos(rx), sz = sin(rz), cz = cos(rz);
            rm[0][0] = cz * cs;
            rm[0][1] = -sz * cs;
            rm[0][2] = sn;
            rm[1][0] = sz * cx + cz * sn * sx;
            rm[1][1] = cz * cx - sz * sn * sx;
            rm[1][2] = -cs * sx;
            rm[2][0] = sz * sx - cz * sn * cx;
            rm[2][1] = cz * sx + sz * sn * cx;
            rm[2][2] = cs * cx;
        }
        FieldBonePose pose[PE_IMP_MODEL_BONES_MAX];
        const PeImpAnimation *moves = &s_field_mesh[p->kind].moves;
        if (scene) moves = field_actor_moves(scene, model, moves);
        int animated = 0;
        if (scene && !scene->destination_pose) {
            if (moves && scene->move < moves->moves) {
                const PeImpMove *move = &moves->move[scene->move];
                if (move->frames) {
                    /* the scripts tick at 30 Hz, one sequence frame a tick at normal speed (two when doubled) */
                    const unsigned step = scene->direct ? scene->start_frame + scene->frame : scene->frame;
                    /* a direct clip holds its last frame unless the script asked it to loop (Sce_flg 0x04) */
                    unsigned frame = (scene->field_pose && !scene->direct) || (scene->direct && scene->loop) ?
                        step % move->frames : step < move->frames ? step : move->frames - 1;
                    if (scene->reverse) frame = move->frames - 1 - frame;
                    static uint16_t traced[PE_RE_ENEMIES_MAX];
                    const uint16_t key = (uint16_t)(scene->move << 8 | (frame & 0xff));
                    if (s_trace_scene && scene->direct && slot == 0 && p->slot < PE_RE_ENEMIES_MAX && traced[p->slot] != key) {
                        traced[p->slot] = key;
                        pe_mod_log("pe_re_play", "clip: EM%02x slot %u move %u frame %u of %u%s%s", p->kind, p->slot,
                                   scene->move, frame, (unsigned)move->frames, scene->loop ? ", loops" : "",
                                   scene->reverse ? ", reversed" : "");
                    }
                    world_y = scene->y;
                    field_pose(model, move->data + frame * (3u + 3u * model->bones), move->data,
                               scene->field_pose && !scene->room_clip ? NULL : scene, scene, pose);
                    animated = 1;
                }
            }
        } else if ((s_placement_idle || scene) && moves && moves->moves) {
            const unsigned type = p->behaviour & 0x3f;
            const int zombie = p->kind >= 0x10 && p->kind < 0x20;
            const PeReZombieMode mode = zombie ? pe_re_zombie_mode(type, 0) : PE_RE_ZOMBIE_UNSUPPORTED;
            if (!s_backdrop.on || !g_BattleModeState || !s_field_sample[i].valid) {
                s_field_sample[i].clock = vblanks;
                s_field_sample[i].moving = s_last_motion[i] && (uint32_t)vblanks - s_last_motion[i] <= 3;
                s_field_sample[i].valid = 1;
            }
            const int moving = s_field_sample[i].moving;
            /* EM10.C uses move 0 as one of the zombie walk cycles. EM20.C uses move 2 for the dog's run. */
            unsigned index = 0;
            if (p->kind == 0x20) index = moving ? 2 : 0;
            else if (p->kind == 0x24 || pe_re2_ivy(p->kind)) index = moving ? 1 : 0;
            else if (p->kind == 0x25 && !(type & 0xf)) index = moving ? 2 : 0;
            else if (zombie) {
                if (mode == PE_RE_ZOMBIE_CRAWL) index = moving ? 13 : 14;
                else if (type == 2 || type == 5) index = 0x1f;
                else if (type == 4 || type == 7) index = 0x1e;
                else if (type == 8) index = 0x1a;
            }
            if (index < moves->moves && moves->move[index].frames) {
                const PeImpMove *move = &moves->move[index];
                const int animate = moving || (zombie &&
                                               (mode == PE_RE_ZOMBIE_IDLE || mode == PE_RE_ZOMBIE_PURSUIT));
                const unsigned frame = animate ? (s_field_sample[i].clock * moves->fps / 60 + 7u * p->slot) % move->frames : 0;
                world_y = p->y - field_ground_offset(p->kind, index, model, move);
                field_pose(model, move->data + frame * (3u + 3u * model->bones), move->data, NULL, scene, pose);
                animated = 1;
            }
        }
        if (!animated && scene_edits_pose(scene)) {
            field_pose(model, NULL, NULL, scene, scene, pose);
            animated = 1;
        }
        if (p->slot < PE_RE_ENEMIES_MAX || p->slot == 0xFF) {
            if (!animated) {
                for (unsigned bone = 0; bone < model->bones; bone++) {
                    pose[bone] = (FieldBonePose){.r = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
                    for (int axis = 0; axis < 3; axis++) pose[bone].t[axis] = model->pos[bone][axis];
                }
            }
            const unsigned actor = p->slot == 0xFF ? PARTNER_POSE : p->slot;
            s_effect_pose[actor].x = world_x;
            s_effect_pose[actor].y = world_y;
            s_effect_pose[actor].z = world_z;
            s_effect_pose[actor].cs = cs;
            s_effect_pose[actor].sn = sn;
            memcpy(s_effect_pose[actor].rm, rm, sizeof rm);
            s_effect_pose[actor].drawn = (uint32_t)vblanks;
            s_effect_pose[actor].bones = model->bones;
            memcpy(s_effect_pose[actor].pose, pose, model->bones * sizeof pose[0]);
        }
        uint8_t lit[3] = {255, 255, 255};
        if (s_room_light.active) pe_re_light_sample(&s_room_light, world_x, world_y - 900.0, world_z, lit);
        const u8 tr = (u8)((unsigned)lit[0] * shade / 255u);
        const u8 tg = (u8)((unsigned)lit[1] * shade / 255u);
        const u8 tb = (u8)((unsigned)lit[2] * shade / 255u);
        int emitted = 0;
        for (uint32_t b = 0; b < model->parts && b < model->bones; b++) {
            if (scene && b < 32 && (scene->part_hidden >> b & 1)) continue;   /* Parts_set: Be_flg off */
            const PeImpPart *part = &model->part[b];
            static const int32_t zero[3] = {0};
            for (int quad = 0; quad < 2; quad++) {
                const PeImpFace *faces = quad ? part->quad : part->tri;
                const uint32_t count = quad ? part->quads : part->tris;
                const int32_t *offset = (quad ? part->quad_skin : part->tri_skin) ? zero : model->pos[b];
                for (uint32_t j = 0; j < count && emitted < FIELD_MESH_TRIANGLES; j++) {
                    const PeImpFace *f = &faces[j];
                    double screen[4][3];
                    int visible = 0;
                    for (int k = 0; k < 3 + quad; k++) {
                        double mesh[3];
                        for (int a = 0; a < 3; a++)
                            mesh[a] = animated ? pose[b].t[a] + pose[b].r[a][0] * f->v[k][0] +
                                      pose[b].r[a][1] * f->v[k][1] + pose[b].r[a][2] * f->v[k][2] :
                                      (double)f->v[k][a] + offset[a];
                        const double rx = rm[0][0] * mesh[0] + rm[0][1] * mesh[1] + rm[0][2] * mesh[2];
                        const double ry = rm[1][0] * mesh[0] + rm[1][1] * mesh[1] + rm[1][2] * mesh[2];
                        const double rz = rm[2][0] * mesh[0] + rm[2][1] * mesh[1] + rm[2][2] * mesh[2];
                        if (project_field_point(world_x + rx, world_y + ry, world_z + rz, screen[k])) visible |= 1 << k;
                    }
                    for (int t = 0; t <= quad && emitted < FIELD_MESH_TRIANGLES; t++) {
                        const int *v = split[t];
                        if ((visible & (t ? 14 : 7)) != (t ? 14 : 7)) continue;
                        const double *a = screen[v[0]], *d = screen[v[1]], *c = screen[v[2]];
                        if ((a[0] < 0 && d[0] < 0 && c[0] < 0) || (a[0] >= PIC_W && d[0] >= PIC_W && c[0] >= PIC_W) ||
                            (a[1] < 0 && d[1] < 0 && c[1] < 0) || (a[1] >= FIELD_H && d[1] >= FIELD_H && c[1] >= FIELD_H)) continue;
                        const int depth = (int)((a[2] + d[2] + c[2]) / 3);
                        const int bucket = depth <= FIELD_UI_OT_LAST ? FIELD_UI_OT_LAST + 1 : depth;
                        unsigned clut;
                        FieldFacePlace place;
                        const unsigned first_page = s_field_mesh[p->kind].first_page;
                        const unsigned first_palette = s_field_mesh[p->kind].first_palette;
                        const FieldTexture *texture = field_texture_of(s_texture_by_kind[p->kind]);
                        unsigned u_shift = 0;
                        if (texture && field_face_texture(model, f, v, first_page, first_palette, texture, &clut, &place,
                                                          kendo_alternate_part(p, b), &u_shift)) {
                            const unsigned u_offset = place.u, v_offset = place.v;
                            FieldTexturedTriangle *packet = &s_tex_packets[slot][i][emitted++];
                            *packet = (FieldTexturedTriangle){
                                .color.bytes = {tr, tg, tb, 0x24},
                                .x0 = (uint16_t)(int)lround(a[0]), .y0 = (uint16_t)(int)lround(a[1]),
                                .x1 = (uint16_t)(int)lround(d[0]), .y1 = (uint16_t)(int)lround(d[1]),
                                .x2 = (uint16_t)(int)lround(c[0]), .y2 = (uint16_t)(int)lround(c[1]),
                                .u0 = u_offset + (f->uv[v[0]][0] - u_shift) / 2, .v0 = v_offset + f->uv[v[0]][1] / 2, .clut = clut,
                                .u1 = u_offset + (f->uv[v[1]][0] - u_shift) / 2, .v1 = v_offset + f->uv[v[1]][1] / 2,
                                .page = (uint16_t)place.page,
                                .u2 = u_offset + (f->uv[v[2]][0] - u_shift) / 2, .v2 = v_offset + f->uv[v[2]][1] / 2
                            };
                            packet->tag.length = 7;
                            packet->tag.address = ordering[bucket].address;
                            ordering[bucket].address = (uintptr_t)packet;
                            continue;
                        }
                        if (texture) {
                            static uint8_t warned_untex[FIELD_MESH_KINDS];
                            if (!warned_untex[p->kind]) {
                                warned_untex[p->kind] = 1;
                                pe_mod_log("pe_re_play", "EM%02x part %u face fell back to untextured (page %u clut %u)",
                                           p->kind, b, f->page & 15u, f->clut >> 6);
                            }
                        }
                        const unsigned rgb = face_colour(model, f, v, first_page, first_palette);
                        if (!rgb) continue;
                        RenderColorTrianglePacket *packet = &s_mesh_packets[slot][i][emitted++];
                        *packet = (RenderColorTrianglePacket){
                            .color.bytes = {(u8)((rgb & 31) * 8 * tr / 128), (u8)(((rgb >> 5) & 31) * 8 * tg / 128),
                                            (u8)(((rgb >> 10) & 31) * 8 * tb / 128), 0x20},
                            .x0 = (uint16_t)(int)lround(a[0]), .y0 = (uint16_t)(int)lround(a[1]),
                            .x1 = (uint16_t)(int)lround(d[0]), .y1 = (uint16_t)(int)lround(d[1]),
                            .x2 = (uint16_t)(int)lround(c[0]), .y2 = (uint16_t)(int)lround(c[1])
                        };
                        packet->tag.length = 4;
                        packet->tag.address = ordering[bucket].address;
                        ordering[bucket].address = (uintptr_t)packet;
                    }
                }
            }
        }
    }
}

/* Project a placement with the same fixed camera and ordering depth as the field actors. */
static void link_field_triangle(RenderNativeTag *entry, RenderColorTrianglePacket *packet) {
    packet->tag.length = 4;
    packet->tag.address = entry->address;
    entry->address = (uintptr_t)packet;
}

static void draw_part_fx(RenderNativeTag *ordering, int slot, unsigned shade) {
    static const int split[2][3] = {{0, 1, 2}, {1, 3, 2}};
    const uint32_t vblanks = (uint32_t)Psyz_VideoVSync(-1);
    for (int i = 0; i < s_part_fx_count; i++) {
        StagePartFx *pf = &s_part_fx[i];
        if (!pf->spawned) {
            if (pf->slot < PE_RE_ENEMIES_MAX && pf->part < s_effect_pose[pf->slot].bones) {
                const FieldBonePose *bp = &s_effect_pose[pf->slot].pose[pf->part];
                const double cs = s_effect_pose[pf->slot].cs, sn = s_effect_pose[pf->slot].sn;
                pf->x = s_effect_pose[pf->slot].x + cs * bp->t[0] + sn * bp->t[2];
                pf->y = s_effect_pose[pf->slot].y + bp->t[1];
                pf->z = s_effect_pose[pf->slot].z - sn * bp->t[0] + cs * bp->t[2];
                pf->floor_y = s_effect_pose[pf->slot].y;
            }
            pf->spawned = 1;
            pf->last_vblank = vblanks;
            if (s_trace_scene)
                pe_mod_log("pe_re_play", "part_fx: EM%02x slot %u part %u action %u at (%.0f,%.0f,%.0f)",
                           pf->kind, pf->slot, pf->part, pf->action, pf->x, pf->y, pf->z);
        }
        double dt = (double)(vblanks - pf->last_vblank) * 0.5;
        if (dt < 0.0) dt = 0.0;
        if (dt > 2.0) dt = 2.0;
        pf->last_vblank = vblanks;

        if (pf->action == PE_RE_PART_BURST) {
            pf->age += dt;
            if (pf->age >= PART_BURST_TICKS) continue;
            const double fade = 1.0 - pf->age / PART_BURST_TICKS;
            const double size = 55.0 * (0.4 + 0.6 * fade);
            const u8 cr = (u8)((unsigned)(pf->rgb[0] < 128 ? pf->rgb[0] * 2 : 255) * shade / 255u * fade);
            const u8 cg = (u8)((unsigned)(pf->rgb[1] < 128 ? pf->rgb[1] * 2 : 255) * shade / 255u * fade);
            const u8 cb = (u8)((unsigned)(pf->rgb[2] < 128 ? pf->rgb[2] * 2 : 255) * shade / 255u * fade);
            const double t = pf->age;
            const double damp = pf->drag > 0 ? 1.0 / (1.0 + 0.015 * pf->drag * t) : 1.0;
            int emitted = 0;
            for (int k = 0; k < PART_BURST_SHARDS && emitted < PART_FX_TRIANGLES; k++) {
                const double fan = ((k - PART_BURST_SHARDS / 2) * 0.28);
                const double dir = atan2(-pf->vz, pf->vx) + fan;
                const double spd = hypot(pf->vx, pf->vz) * (0.55 + 0.12 * (k % 5)) * damp;
                const double lift = pf->vy - 35.0 * (1 + (k % 4));
                double sx = pf->x + cos(dir) * spd * t;
                double sz = pf->z - sin(dir) * spd * t;
                double sy = pf->y + lift * t + 0.5 * pf->gravity * t * t;
                if (sy > pf->floor_y) sy = pf->floor_y;
                double p0[3], p1[3], p2[3];
                const double a0 = dir + t * 0.35 + k * 0.9;
                if (!project_field_point(sx + cos(a0) * size, sy - size * 0.7, sz - sin(a0) * size, p0)) continue;
                if (!project_field_point(sx - cos(a0) * size, sy + size * 0.5, sz + sin(a0) * size, p1)) continue;
                if (!project_field_point(sx - sin(a0) * size * 0.8, sy + size * 0.2, sz - cos(a0) * size * 0.8, p2)) continue;
                const int depth = (int)((p0[2] + p1[2] + p2[2]) / 3.0);
                const int bucket = depth <= FIELD_UI_OT_LAST ? FIELD_UI_OT_LAST + 1 : depth;
                RenderColorTrianglePacket *pkt = &s_part_color_packets[slot][i][emitted++];
                *pkt = (RenderColorTrianglePacket){
                    .color.bytes = {cr, cg, cb, 0x20},
                    .x0 = (uint16_t)(int)lround(p0[0]), .y0 = (uint16_t)(int)lround(p0[1]),
                    .x1 = (uint16_t)(int)lround(p1[0]), .y1 = (uint16_t)(int)lround(p1[1]),
                    .x2 = (uint16_t)(int)lround(p2[0]), .y2 = (uint16_t)(int)lround(p2[1])
                };
                link_field_triangle(&ordering[bucket], pkt);
            }
            continue;
        }

        if (!pf->settled && dt > 0.0) {
            pf->x += pf->vx * dt;
            pf->z += pf->vz * dt;
            pf->y += pf->vy * dt;
            pf->vy += pf->gravity * dt;
            for (int a = 0; a < 3; a++) pf->rot[a] += pf->spin[a] * dt;
            if (pf->y >= pf->floor_y) {
                pf->y = pf->floor_y;
                pf->vx *= 0.35;
                pf->vz *= 0.35;
                pf->vy = 0.0;
                for (int a = 0; a < 3; a++) pf->spin[a] *= 0.2;
                if (fabs(pf->vx) + fabs(pf->vz) < 4.0) pf->settled = 1;
            }
        }
        const PeImpModel *model = &s_field_mesh[pf->kind].model;
        if (!model->parts || pf->part >= model->parts) continue;
        const PeImpPart *part = &model->part[pf->part];
        const double rx = pf->rot[0] * FIELD_TURN_RADIANS;
        const double ry = pf->rot[1] * FIELD_TURN_RADIANS;
        const double rz = pf->rot[2] * FIELD_TURN_RADIANS;
        const double sx = sin(rx), cx = cos(rx), sy = sin(ry), cy = cos(ry), sz = sin(rz), cz = cos(rz);
        const double rm[3][3] = {
            {cz * cy, -sz * cy, sy},
            {sz * cx + cz * sy * sx, cz * cx - sz * sy * sx, -cy * sx},
            {sz * sx - cz * sy * cx, cz * sx + sz * sy * cx, cy * cx}
        };
        uint8_t lit[3] = {255, 255, 255};
        if (s_room_light.active) pe_re_light_sample(&s_room_light, pf->x, pf->y, pf->z, lit);
        const u8 tr = (u8)((unsigned)lit[0] * shade / 255u);
        const u8 tg = (u8)((unsigned)lit[1] * shade / 255u);
        const u8 tb = (u8)((unsigned)lit[2] * shade / 255u);
        const unsigned first_page = s_field_mesh[pf->kind].first_page;
        const unsigned first_palette = s_field_mesh[pf->kind].first_palette;
        if (field_texture_of(s_texture_by_kind[pf->kind]) && !field_texture_ready(&s_texture_by_kind[pf->kind]))
            s_texture_failed[pf->kind] = 1;
        const FieldTexture *texture = field_texture_of(s_texture_by_kind[pf->kind]);
        int emitted = 0;
        for (int quad = 0; quad < 2; quad++) {
            const PeImpFace *faces = quad ? part->quad : part->tri;
            const uint32_t count = quad ? part->quads : part->tris;
            for (uint32_t j = 0; j < count && emitted < PART_FX_TRIANGLES; j++) {
                const PeImpFace *f = &faces[j];
                double screen[4][3];
                int visible = 0;
                for (int k = 0; k < 3 + quad; k++) {
                    const double mx = f->v[k][0], my = f->v[k][1], mz = f->v[k][2];
                    const double wx = pf->x + rm[0][0] * mx + rm[0][1] * my + rm[0][2] * mz;
                    const double wy = pf->y + rm[1][0] * mx + rm[1][1] * my + rm[1][2] * mz;
                    const double wz = pf->z + rm[2][0] * mx + rm[2][1] * my + rm[2][2] * mz;
                    if (project_field_point(wx, wy, wz, screen[k])) visible |= 1 << k;
                }
                for (int t = 0; t <= quad && emitted < PART_FX_TRIANGLES; t++) {
                    const int *v = split[t];
                    if ((visible & (t ? 14 : 7)) != (t ? 14 : 7)) continue;
                    const double *a = screen[v[0]], *d = screen[v[1]], *c = screen[v[2]];
                    if ((a[0] < 0 && d[0] < 0 && c[0] < 0) || (a[0] >= PIC_W && d[0] >= PIC_W && c[0] >= PIC_W) ||
                        (a[1] < 0 && d[1] < 0 && c[1] < 0) || (a[1] >= FIELD_H && d[1] >= FIELD_H && c[1] >= FIELD_H)) continue;
                    const int depth = (int)((a[2] + d[2] + c[2]) / 3.0);
                    const int bucket = depth <= FIELD_UI_OT_LAST ? FIELD_UI_OT_LAST + 1 : depth;
                    unsigned clut, u_shift = 0;
                    FieldFacePlace place;
                    if (texture && field_face_texture(model, f, v, first_page, first_palette, texture, &clut, &place, 0, &u_shift)) {
                        const unsigned u_offset = place.u, v_offset = place.v;
                        FieldTexturedTriangle *pkt = &s_part_tex_packets[slot][i][emitted++];
                        *pkt = (FieldTexturedTriangle){
                            .color.bytes = {tr, tg, tb, 0x24},
                            .x0 = (uint16_t)(int)lround(a[0]), .y0 = (uint16_t)(int)lround(a[1]),
                            .x1 = (uint16_t)(int)lround(d[0]), .y1 = (uint16_t)(int)lround(d[1]),
                            .x2 = (uint16_t)(int)lround(c[0]), .y2 = (uint16_t)(int)lround(c[1]),
                            .u0 = u_offset + (f->uv[v[0]][0] - u_shift) / 2, .v0 = v_offset + f->uv[v[0]][1] / 2, .clut = clut,
                            .u1 = u_offset + (f->uv[v[1]][0] - u_shift) / 2, .v1 = v_offset + f->uv[v[1]][1] / 2,
                            .page = (uint16_t)place.page,
                            .u2 = u_offset + (f->uv[v[2]][0] - u_shift) / 2, .v2 = v_offset + f->uv[v[2]][1] / 2
                        };
                        pkt->tag.length = 7;
                        pkt->tag.address = ordering[bucket].address;
                        ordering[bucket].address = (uintptr_t)pkt;
                        continue;
                    }
                    const unsigned rgb = face_colour(model, f, v, first_page, first_palette);
                    if (!rgb) continue;
                    RenderColorTrianglePacket *pkt = &s_part_color_packets[slot][i][emitted++];
                    *pkt = (RenderColorTrianglePacket){
                        .color.bytes = {(u8)((rgb & 31) * 8 * tr / 128), (u8)(((rgb >> 5) & 31) * 8 * tg / 128),
                                        (u8)(((rgb >> 10) & 31) * 8 * tb / 128), 0x20},
                        .x0 = (uint16_t)(int)lround(a[0]), .y0 = (uint16_t)(int)lround(a[1]),
                        .x1 = (uint16_t)(int)lround(d[0]), .y1 = (uint16_t)(int)lround(d[1]),
                        .x2 = (uint16_t)(int)lround(c[0]), .y2 = (uint16_t)(int)lround(c[1])
                    };
                    link_field_triangle(&ordering[bucket], pkt);
                }
            }
        }
    }
}

static void draw_placement_markers(RenderNativeTag *ordering, int slot, unsigned shade) {
    for (int i = 0; i < s_placement_count; i++) {
        const PeReEnemyPlacement *p = &s_placements[i];
        if (p->kind >= 0x40) continue;     /* people are outside encounter placement testing */
        double screen[3];
        if (!project_field_point(p->x, p->y, p->z, screen)) continue;
        const double x = screen[0], y = screen[1], depth = screen[2];
        if (x < 5 || x >= PIC_W - 5 || y < 5 || y >= FIELD_H - 5) continue;
        const int sx = (int)lround(x), sy = (int)lround(y);
        const int bucket = depth <= FIELD_UI_OT_LAST ? FIELD_UI_OT_LAST + 1 : (int)depth;
        const int placeholder_ok = s_placement_meshes == PE_RE_MESH_ALL ||
                                   (s_placement_meshes == PE_RE_MESH_ENCOUNTERS &&
                                    ((p->kind >= 0x10 && p->kind < 0x20) || pe_re2_proximity_enemy(p, 0)));
        if (placeholder_ok && show_placement_mesh(p) && !s_field_mesh[p->kind].model.parts &&
            !(p->slot < 32 && (s_hidden_actors >> p->slot & 1))) {
            double head[3];
            if (project_field_point(p->x, p->y - 2000, p->z, head)) {
                const int height = (int)lround(y - head[1]);
                if (height > 4) {
                    const int width = height < 64 ? 3 + height / 5 : 15;
                    RenderColorTrianglePacket *body = s_placeholder_packets[slot][i];
                    body[0] = (RenderColorTrianglePacket){
                        .color.bytes = {240 * shade / 128, 160 * shade / 128, 48 * shade / 128, 0x20},
                        .x0 = sx, .y0 = sy - height, .x1 = sx - width, .y1 = sy - height / 2,
                        .x2 = sx + width, .y2 = sy - height / 2
                    };
                    body[1] = body[0];
                    body[1].color.bytes.r /= 2;
                    body[1].color.bytes.g /= 2;
                    body[1].y0 = sy;
                    link_field_triangle(&ordering[bucket], &body[0]);
                    link_field_triangle(&ordering[bucket], &body[1]);
                }
            }
        }
        if (!s_placement_markers) continue;
        RenderColorTrianglePacket *top = &s_marker_packets[slot][i][0];
        RenderColorTrianglePacket *bottom = &s_marker_packets[slot][i][1];
        *top = (RenderColorTrianglePacket){
            .color.bytes = {255 * shade / 128, 40 * shade / 128, 195 * shade / 128, 0x20},
            .x0 = sx - 5, .y0 = sy, .x1 = sx, .y1 = sy - 4, .x2 = sx + 5, .y2 = sy
        };
        *bottom = *top;
        bottom->y1 = sy + 4;
        link_field_triangle(&ordering[bucket], bottom);
        link_field_triangle(&ordering[bucket], top);
    }
}

static const PeImpRoomLogic *s_effect_room;
static PeReEffect s_effects[PE_RE_EFFECT_MAX];
static int s_effect_count;
typedef struct {
    PeImpRe2RoomEffect asset;
    const uint8_t *common_palette;
    unsigned u_origin, v_origin;
    uint8_t *frame_data;
    const uint16_t *pixels, *colours;          /* kept, to hold them again after the host took them back */
    unsigned width, height, words, palette_count;   /* width in texels, 0: not drawn */
    PeTexHold hold;
    uint8_t id;
} EffectTexture;
static EffectTexture s_effect_textures[EFFECT_BANK_SIZE];
static unsigned s_effect_texture_count;
static RenderTexturedQuad s_effect_packets[2][EFFECT_PACKET_MAX];

static void clear_effects(void) {
    for (unsigned i = 0; i < s_effect_texture_count; i++) {
        pe_tex_drop(&s_effect_textures[i].hold);
        free(s_effect_textures[i].frame_data);
    }
    s_effect_texture_count = 0;
    s_effect_room = NULL;
    s_effect_count = 0;
}

static unsigned effect_word(const uint8_t *p) {
    return p[0] | (unsigned)p[1] << 8;
}

/* Hold an effect's picture in texture memory: 1, or 0 (logged) when there's no room. */
static int effect_texture_hold(EffectTexture *texture) {
    const PeTexRequest request = {
        .struct_size = sizeof request, .owner = "pe_re_play", .tag = "room effect", .scope = PE_TEX_SCOPE_ROOM,
        .flags = PE_TEX_FLAG_ALLOW_SUBPAGE, .bpp = PE_TEX_4BPP, .tex_w = (int)texture->words,
        .tex_h = (int)texture->height, .pixels = texture->pixels, .clut_count = (int)texture->palette_count,
        .cluts = texture->colours,
    };
    if (!pe_tex_hold(&texture->hold, &request)) {
        pe_mod_log("pe_re_play", "No texture memory for room effect 0x%02x: %s", texture->id, pe_tex_why_not());
        return 0;
    }
    if (s_trace_scene)
        pe_mod_log("pe_re_play", "Effect %02x in texture memory: %ux%u, page word 0x%04x at %u,%u, palette word 0x%04x",
                   texture->id, texture->words, texture->height, texture->hold.at.tpage, texture->hold.at.u_offset,
                   texture->hold.at.v_offset, texture->hold.at.clut_base);
    return 1;
}

static void load_effect_texture(EffectTexture *texture, const PeImpRoomLogic *logic, const PeReEffect *effect) {
    static uint16_t cropped[64 * PE_TEX_PAGE_H];
    const uint8_t *colours_bytes, *pixel_bytes;
    unsigned w, h, palettes;
    if (effect->common.page) {
        texture->asset = effect->common.sequence;
        unsigned left = 256, top = 256, right = 0, bottom = 0;
        for (unsigned i = 0; i < texture->asset.frame_count; i++) {
            PeImpRe2EffectFrame frame;
            if (pe_imp_re2_effect_frame(&texture->asset, i, &frame) || !frame.time || frame.time == 0xff) break;
            for (unsigned j = 0; j < frame.sprite_count; j++) {
                PeImpRe2EffectSprite sprite;
                if (pe_imp_re2_effect_sprite(&texture->asset, frame.first_sprite + j, &sprite)) continue;
                if (sprite.u < left) left = sprite.u;
                if (sprite.v < top) top = sprite.v;
                if (sprite.u + frame.size > right) right = sprite.u + frame.size;
                if (sprite.v + frame.size > bottom) bottom = sprite.v + frame.size;
            }
        }
        if (top >= bottom || left >= right) return;
        left &= ~3u;
        right = right >= 256 ? 256 : (right + 4) & ~3u;
        bottom = bottom >= 256 ? 256 : bottom + 1;
        w = (right - left) / 4;
        h = bottom - top;
        if (h > PE_TEX_PAGE_H) return;
        for (unsigned row = 0; row < h; row++) {
            const uint8_t *source = effect->common.page + (top + row) * 256 + left / 2;
            for (unsigned col = 0; col < w; col++) cropped[row * w + col] = effect_word(source + col * 2);
        }
        texture->u_origin = left;
        texture->v_origin = top;
        palettes = 1;
        pixel_bytes = (const uint8_t *)cropped;
        colours_bytes = effect->common.palette;
    } else {
        uint32_t size = 0;
        const uint8_t *rdt = pe_imp_logic_section(logic, PE_IMP_LOGIC_RDT0, NULL, &size);
        if (pe_imp_re2_room_effect(rdt, size, texture->id, &texture->asset)) return;
        const uint8_t *tim = texture->asset.tim;
        const unsigned clut_size = effect_word(tim + 8);
        if (tim[4] != 8 || clut_size < 44 || clut_size > texture->asset.tim_size - 20) return;
        const uint8_t *image = tim + 8 + clut_size;
        w = effect_word(image + 8), h = effect_word(image + 10);
        palettes = (clut_size - 12) / 32;
        pixel_bytes = image + 12;
        colours_bytes = tim + 20;
    }
    if (!w || w > 64 || !h || h > PE_TEX_PAGE_H || !palettes || palettes > PE_TEX_PALETTES_MAX) return;
    const size_t frames = texture->asset.frame_count * 8, sprites = texture->asset.sprite_count * 4;
    const size_t pixel_bytes_count = (size_t)w * h * sizeof(uint16_t);
    texture->frame_data = malloc(frames + sprites + pixel_bytes_count + palettes * 16 * sizeof(uint16_t));
    if (!texture->frame_data) return;
    memcpy(texture->frame_data, texture->asset.frames, frames);
    memcpy(texture->frame_data + frames, texture->asset.sprites, sprites);
    texture->asset.frames = texture->frame_data;
    texture->asset.sprites = texture->frame_data + frames;
    texture->asset.tim = NULL;
    uint16_t *saved_pixels = (uint16_t *)(texture->frame_data + frames + sprites);
    uint16_t *colours = saved_pixels + w * h;
    memcpy(saved_pixels, pixel_bytes, pixel_bytes_count);
    for (unsigned c = 0; c < palettes * 16; c++) {
        const unsigned rgb = effect_word(colours_bytes + c * 2);
        colours[c] = effect->common.page ? rgb : rgb ? rgb | 0x8000 : 0;
    }
    texture->pixels = saved_pixels;
    texture->colours = colours;
    texture->words = w;
    texture->height = h;
    texture->palette_count = palettes;
    if (effect_texture_hold(texture)) texture->width = w * 4;
}

static EffectTexture *effect_texture(const PeReEffect *effect) {
    for (unsigned i = 0; i < s_effect_texture_count; i++)
        if (s_effect_textures[i].id == effect->id && s_effect_textures[i].common_palette == effect->common.palette)
            return &s_effect_textures[i];
    return NULL;
}

void pe_re_stage_set_effects(const PeImpRoomLogic *logic, const PeReEffect *effects, int count) {
    if (logic != s_effect_room) {
        clear_effects();
        s_effect_room = logic;
    }
    for (int i = 0; i < count; i++) {
        if (effect_texture(&effects[i]) || s_effect_texture_count == EFFECT_BANK_SIZE) continue;
        EffectTexture *texture = &s_effect_textures[s_effect_texture_count++];
        *texture = (EffectTexture){.id = effects[i].id, .common_palette = effects[i].common.palette};
        load_effect_texture(texture, logic, &effects[i]);
        if (!texture->width) pe_mod_log("pe_re_play", "Cannot upload room effect 0x%02x", texture->id);
    }
    memcpy(s_effects, effects, (size_t)count * sizeof *effects);
    s_effect_count = count;
}

/* Where Aya's bone for `joint` (PE_JOINT_*, her part by g_pe1_skeleton) is in the RE room, from her
 * last drawn pose: her part matrices are in PE's world, and the room is drawn as if her origin stood
 * at the walker's place (on_camera), so a part keeps its offset from her origin, scaled. */
static int aya_joint_room(int joint, double out[3]) {
    const FieldActor *aya = g_PlayerEntity;
    if (!s_show || !s_walk.active || !aya || joint < 0 || joint >= PE_JOINTS) return 0;
    const RenderObjectEntity *object = &aya->render_object;
    const int bone = g_pe1_skeleton.bone[joint];
    if (!object->header || !object->matrices || bone < 0 || bone >= object->header->part_count) return 0;
    const RenderMatrix *m = &object->matrices[bone];
    const double k = RE_UNITS_PER_PE_UNIT;
    out[0] = s_walk.x + k * (m->translation[0] - aya->pos_x / 65536.0);
    out[1] = s_walk.y + k * (m->translation[1] - aya->pos_y / 65536.0);
    out[2] = s_walk.z + k * (m->translation[2] - aya->pos_z / 65536.0);
    return 1;
}

/* ReHost.part_matrix: part `part` of a work's body as last drawn. The partner and the enemies are RE2's
 * own meshes, posed part by part (s_effect_pose), so the part's whole matrix is known; the player is Aya,
 * whose bones lie on other axes, so only the place of her joint for that RE2 part is (2). */
int pe_re_stage_part_matrix(unsigned work, unsigned part, double r[3][3], double t[3]) {
    if (work == 0) {
        const int joint = pe_re_scd_human_joint(part);
        return joint >= 0 && aya_joint_room(joint, t) ? 2 : 0;
    }
    const unsigned actor = work == 1 ? PARTNER_POSE : work - 2;
    if (actor > PARTNER_POSE || (work >= 2 && actor >= PE_RE_ENEMIES_MAX)) return 0;
    const uint32_t now = (uint32_t)Psyz_VideoVSync(-1);
    if (!s_show || part >= s_effect_pose[actor].bones || now - s_effect_pose[actor].drawn > 8) return 0;
    const FieldBonePose *joint = &s_effect_pose[actor].pose[part];
    const double (*rm)[3] = s_effect_pose[actor].rm;
    const double origin[3] = {s_effect_pose[actor].x, s_effect_pose[actor].y, s_effect_pose[actor].z};
    for (int i = 0; i < 3; i++) {
        t[i] = origin[i];
        for (int k = 0; k < 3; k++) t[i] += rm[i][k] * joint->t[k];
        for (int j = 0; j < 3; j++)
            r[i][j] = rm[i][0] * joint->r[0][j] + rm[i][1] * joint->r[1][j] + rm[i][2] * joint->r[2][j];
    }
    return 1;
}

/* `v`, in the space of a posed part, turned into the room by the part and its body's turn */
static void turn_by_part(double v[3], const FieldBonePose *joint, double cs, double sn) {
    double local[3];
    for (int row = 0; row < 3; row++)
        local[row] = joint->r[row][0] * v[0] + joint->r[row][1] * v[1] + joint->r[row][2] * v[2];
    v[0] = cs * local[0] + sn * local[2], v[1] = local[1], v[2] = -sn * local[0] + cs * local[2];
}

static void draw_mirror_actors(RenderNativeTag *ordering, int slot, unsigned shade);
static void draw_effects(RenderNativeTag *ordering, int slot, unsigned shade) {
    unsigned emitted = 0;
    for (int i = 0; i < s_effect_count; i++) {
        const PeReEffect *e = &s_effects[i];
        if (e->hidden) continue;
        EffectTexture *texture = effect_texture(e);
        if (!texture || !texture->width) continue;
        if (!pe_tex_held(&texture->hold) && !effect_texture_hold(texture)) {
            texture->width = 0;                      /* the host took it back and has no room now */
            continue;
        }
        const PeTexPlacement *at = &texture->hold.at;
        double screen[3];
        double x = e->x, y = e->y, z = e->z;
        double axis[2][3] = {{e->ax[0], e->ax[1], e->ax[2]}, {e->ay[0], e->ay[1], e->ay[2]}};   /* flat ones' x and y */
        if ((e->attachment & 0xe0) == 0xc0) {
            const unsigned actor = e->target, part = e->attachment & 31;
            if (actor >= PE_RE_ENEMIES_MAX || part >= s_effect_pose[actor].bones) continue;
            const FieldBonePose *joint = &s_effect_pose[actor].pose[part];
            double local[3];
            for (int row = 0; row < 3; row++)
                local[row] = joint->t[row] + joint->r[row][0] * x + joint->r[row][1] * y + joint->r[row][2] * z;
            const double cs = s_effect_pose[actor].cs, sn = s_effect_pose[actor].sn;
            x = s_effect_pose[actor].x + cs * local[0] + sn * local[2];
            y = s_effect_pose[actor].y + local[1];
            z = s_effect_pose[actor].z - sn * local[0] + cs * local[2];
            for (int k = 0; k < 2; k++) turn_by_part(axis[k], joint, cs, sn);
        } else if ((e->attachment & 0xe0) == 0xa0 && (e->attachment & 31) < s_effect_pose[PARTNER_POSE].bones) {
            /* on the partner's body: its own RE2 part, as drawn this frame */
            const FieldBonePose *joint = &s_effect_pose[PARTNER_POSE].pose[e->attachment & 31];
            const double ox = e->body_off[0], oy = e->body_off[1], oz = e->body_off[2];
            double local[3];
            for (int row = 0; row < 3; row++)
                local[row] = joint->t[row] + joint->r[row][0] * ox + joint->r[row][1] * oy + joint->r[row][2] * oz;
            const double cs = s_effect_pose[PARTNER_POSE].cs, sn = s_effect_pose[PARTNER_POSE].sn;
            x = s_effect_pose[PARTNER_POSE].x + cs * local[0] + sn * local[2];
            y = s_effect_pose[PARTNER_POSE].y + local[1];
            z = s_effect_pose[PARTNER_POSE].z - sn * local[0] + cs * local[2];
            for (int k = 0; k < 2; k++) turn_by_part(axis[k], joint, cs, sn);
        } else if (e->body_joint && (e->attachment & 0xe0) == 0x80) {
            /* on the player's body: Aya's own bone for that joint (else her origin, as sent) */
            double bone[3];
            if (aya_joint_room(e->body_joint - 1, bone))
                x = bone[0] + e->body_off[0], y = bone[1] + e->body_off[1], z = bone[2] + e->body_off[2];
        }
        const int projected = project_field_point(x, y, z, screen);
        if (s_trace_scene && e->frame == 0 && slot == 0)
            pe_mod_log("pe_re_play", "effect 0x%02x type 0x%02x %s%s, attachment 0x%02x target %u at %.0f,%.0f,%.0f: %s %.0f,%.0f",
                       e->id, e->type, e->common.page ? "common" : "room", e->flat ? " flat" : "", e->attachment, e->target, x, y, z,
                       projected ? "screen" : "not projected", projected ? screen[0] : 0.0, projected ? screen[1] : 0.0);
        if (!projected) continue;
        /* TRANS.C: the frame the effect's routines left in Anm_cnt */
        PeImpRe2EffectFrame frame;
        if (pe_imp_re2_effect_frame(&texture->asset, e->frame, &frame) || !frame.sprite_count) continue;
        /* TRANS.C: Esp_trans_main (facing the camera) Mag * Transx * H / (16 * SZ) over 0x10000 pixels a
         * texel; Esp_trans_3d (flat in the scene) Mag * (H >> 4) * Transx >> 24 room units a texel, along
         * axis, each corner then seen for itself. H is the cut's projection distance, SZ the depth.
         * Neither draws one nearer than 512. */
        const double sz = screen[2] * 4 * RE_UNITS_PER_PE_UNIT, proj = s_camera.distance;
        if (sz < 512) continue;
        const double size = e->flat ? ((int)proj >> 4) / 16777216.0 : proj / (16.0 * 65536.0 * sz);
        const double scale_x = size * e->mag * e->transx, scale_y = size * e->mag * e->transy;
        const unsigned palette = e->type >> 3;
        for (unsigned n = 0; n < frame.sprite_count && emitted < EFFECT_PACKET_MAX; n++) {
            PeImpRe2EffectSprite sprite;
            if (pe_imp_re2_effect_sprite(&texture->asset, frame.first_sprite + n, &sprite)) continue;
            if (sprite.u < texture->u_origin || sprite.v < texture->v_origin) continue;
            sprite.u -= texture->u_origin;
            sprite.v -= texture->v_origin;
            if (sprite.u >= texture->width || sprite.v >= texture->height) continue;
            /* the texels across: one fewer when flat or over twice the size, so the next picture's edge
             * doesn't show; the sprite itself keeps its full size. No RE2 routine reads the frame's
             * Hotx and Hoty (they're 0 in every room). */
            unsigned w = frame.size, h = frame.size;
            if (e->flat || scale_x >= 2) w--;
            if (e->flat || scale_y >= 2) h--;
            if (sprite.u + w >= texture->width) w = texture->width - 1 - sprite.u;
            if (sprite.v + h >= texture->height) h = texture->height - 1 - sprite.v;
            if (!frame.size || !w || !h) continue;
            int px[4], py[4];                             /* top left, top right, bottom left, bottom right */
            double near_depth = screen[2];
            int seen = 1;
            for (int k = 0; k < 4 && seen; k++) {
                const double dx = (sprite.x + (k & 1 ? frame.size : 0)) * scale_x;
                const double dy = (sprite.y + (k & 2 ? frame.size : 0)) * scale_y;
                double corner[3] = {screen[0] + dx, screen[1] + dy, screen[2]};
                if (e->flat)
                    seen = project_field_point(x + (axis[0][0] * dx + axis[1][0] * dy) / 4096,
                                               y + (axis[0][1] * dx + axis[1][1] * dy) / 4096,
                                               z + (axis[0][2] * dx + axis[1][2] * dy) / 4096, corner);
                if (!k) near_depth = corner[2];             /* sorted by its first corner */
                px[k] = (int)lround(corner[0]), py[k] = (int)lround(corner[1]);
            }
            if (!seen) continue;
            int left = px[0], right = px[0], top = py[0], bottom = py[0];
            for (int k = 1; k < 4; k++) {
                if (px[k] < left) left = px[k];
                if (px[k] > right) right = px[k];
                if (py[k] < top) top = py[k];
                if (py[k] > bottom) bottom = py[k];
            }
            if (right <= 0 || bottom <= 0 || left >= PIC_W || top >= FIELD_H || right == left || bottom == top) continue;
            RenderTexturedQuad *q = &s_effect_packets[slot][emitted++];
            *q = (RenderTexturedQuad){0};
            q->tag.length = 9;
            q->color.bytes.r = q->color.bytes.g = q->color.bytes.b = shade;
            /* TRANS.C: semi-transparent (0x2E) with its Tpage's blend when Be_flg has 0x1000, else
             * opaque (0x2C, its colour 0 still clear) */
            q->color.bytes.code = e->half ? 0x2e : 0x2c;
            q->tpage = pe_tex_face_page(at, (unsigned)e->abr << 5, 0);
            q->clut = pe_tex_face_clut(at, palette < texture->palette_count ? (int)palette : 0, 0);
            q->x0 = px[0], q->x1 = px[1], q->x2 = px[2], q->x3 = px[3];
            q->y0 = py[0], q->y1 = py[1], q->y2 = py[2], q->y3 = py[3];
            q->u0 = q->u2 = at->u_offset + sprite.u;
            q->u1 = q->u3 = at->u_offset + sprite.u + w;
            q->v0 = q->v1 = at->v_offset + sprite.v;
            q->v2 = q->v3 = at->v_offset + sprite.v + h;
            const int depth = (int)near_depth;
            link_quad(&ordering[depth > FIELD_UI_OT_LAST ? depth : FIELD_UI_OT_LAST + 1], q);
        }
    }
}
/* Battle marks (docs/RE_PLAY_BATTLES.md): the chosen target, drawn only while it is off the picture, as
 * an arrow at the picture's edge toward it (D10); and a joining enemy's cue, over it, or at the edge
 * while it is out of the picture (D19). Positions are PE's (host units), taken into the room. */

static void draw_marks(RenderNativeTag *ordering, int slot) {
    const double k = RE_UNITS_PER_PE_UNIT, cx = PIC_W / 2.0, cy = FIELD_H / 2.0;
    /* Keep the off-screen target arrow above PE's bottom battle HUD (~32 px high). */
    const double hud_top = 10.0, hud_bottom = FIELD_H - 42.0;
    const double hud_cy = (hud_top + hud_bottom) * 0.5, hud_hy = (hud_bottom - hud_top) * 0.5;
    if (!s_camera.distance) return;
    for (int i = 0; i < PE_RE_STAGE_MARKS; i++) {
        if (!s_marks[i].kind) continue;
        const int danger = s_marks[i].kind == PE_RE_MARK_WINDUP;
        const int cue = danger || s_marks[i].kind == PE_RE_MARK_CUE;
        const double x = s_backdrop.room[0] + (s_marks[i].x - s_backdrop.anchor[0]) * k;
        const double y = s_backdrop.room[1];
        const double z = s_backdrop.room[2] + (s_marks[i].z - s_backdrop.anchor[2]) * k;
        if (!cue && pe_re_stage_in_view(x, y, z)) continue;
        /* Use head height for the arrow's bearing, above the battle HUD. */
        const double point[3] = {x, y - (cue ? 1800.0 : 3000.0), z};
        double view[3] = {0};
        for (int row = 0; row < 3; row++)
            for (int col = 0; col < 3; col++)
                view[row] += s_camera.view.m[row][col] * (point[col] - s_camera.eye[col]) / 4096.0;
        double dx = view[0], dy = view[1];
        if (view[2] > 1) dx = s_camera.distance * view[0] / view[2], dy = s_camera.distance * view[1] / view[2];
        const int on = view[2] > 1 && fabs(dx) < cx - 4 && fabs(dy) < cy - 4;
        double ex, ey, ux, uy;                          /* where, and which way the arrow points */
        if (cue && on) {
            ex = cx + dx, ey = fmin(hud_bottom, cy + dy - 8), ux = 0, uy = 1;
        } else {
            const double len = sqrt(dx * dx + dy * dy);
            if (len < 1e-6) continue;
            ux = dx / len, uy = dy / len;
            const double tx = fabs(ux) > 1e-6 ? (cx - 10) / fabs(ux) : 1e9;
            const double ty = fabs(uy) > 1e-6 ? hud_hy / fabs(uy) : 1e9;
            const double t = tx < ty ? tx : ty;
            ex = cx + ux * t, ey = hud_cy + uy * t;
        }
        /* A larger, longer point remains distinguishable without colour. */
        const double tip = danger ? 10 : 6, wing = danger ? 7 : 5;
        RenderColorTrianglePacket *p = &s_mark_packets[slot][i];
        *p = (RenderColorTrianglePacket){
            .color.bytes = {cue ? 255 : 250, danger ? 85 : cue ? 210 : 60, cue ? 40 : 60, 0x20},
            .x0 = (u16)lround(ex + ux * tip), .y0 = (u16)lround(ey + uy * tip),
            .x1 = (u16)lround(ex - ux * 4 - uy * wing), .y1 = (u16)lround(ey - uy * 4 + ux * wing),
            .x2 = (u16)lround(ex - ux * 4 + uy * wing), .y2 = (u16)lround(ey - uy * 4 - ux * wing),
        };
        link_field_triangle(&ordering[FIELD_UI_OT_LAST + 1], p);
    }
}

/* A jagged arc from Aya to a foe, chest high: a white core over a blue glow, its kinks re-rolled every
 * two frames and largest mid-way, as RE2's Sparkshot crackles. Drawn over the battle like the marks. */
static void draw_bolts(RenderNativeTag *ordering, int slot) {
    const double k = RE_UNITS_PER_PE_UNIT;
    s_bolt_frame++;
    for (int b = 0; b < BOLTS; b++) {
        if (s_bolts[b].left <= 0) continue;
        s_bolts[b].left--;
        double end[2][3];
        const double hx[2] = {s_bolts[b].x0, s_bolts[b].x1}, hz[2] = {s_bolts[b].z0, s_bolts[b].z1};
        int ok = 1;
        for (int e = 0; e < 2 && ok; e++)
            ok = project_field_point(s_backdrop.room[0] + (hx[e] - s_backdrop.anchor[0]) * k, s_backdrop.room[1] - 1500.0,
                                     s_backdrop.room[2] + (hz[e] - s_backdrop.anchor[2]) * k, end[e]);
        if (!ok) continue;
        const double dx = end[1][0] - end[0][0], dy = end[1][1] - end[0][1];
        const double len = sqrt(dx * dx + dy * dy);
        if (len < 2) continue;
        const double px = -dy / len, py = dx / len;            /* across the bolt, on screen */
        unsigned rng = s_bolts[b].seed * 2654435761u + (s_bolt_frame / 2) * 40503u;
        double pts[BOLT_SEGMENTS + 1][2];
        for (int s = 0; s <= BOLT_SEGMENTS; s++) {
            const double t = (double)s / BOLT_SEGMENTS;
            rng = rng * 1664525u + 1013904223u;
            const double jitter = (s == 0 || s == BOLT_SEGMENTS) ? 0 : ((rng >> 8) % 1000 / 500.0 - 1.0) * 9.0 * sin(t * 3.14159265);
            pts[s][0] = end[0][0] + dx * t + px * jitter;
            pts[s][1] = end[0][1] + dy * t + py * jitter;
        }
        for (int s = 0; s < BOLT_SEGMENTS; s++) {
            for (int layer = 0; layer < 2; layer++) {             /* 0 the core, 1 the glow */
                const double w = layer ? 3.5 : 1.2;
                RenderColorTrianglePacket *q = s_bolt_packets[slot][b][s] + layer * 2;
                const double ax = pts[s][0], ay = pts[s][1], bx = pts[s + 1][0], by = pts[s + 1][1];
                for (int h = 0; h < 2; h++) {
                    q[h] = (RenderColorTrianglePacket){0};
                    q[h].color.bytes.r = layer ? 90 : 230;
                    q[h].color.bytes.g = layer ? 150 : 240;
                    q[h].color.bytes.b = 255;
                    q[h].color.bytes.code = layer ? 0x22 : 0x20;   /* the glow semi-transparent */
                }
                q[0].x0 = (u16)lround(ax + px * w), q[0].y0 = (u16)lround(ay + py * w);
                q[0].x1 = (u16)lround(ax - px * w), q[0].y1 = (u16)lround(ay - py * w);
                q[0].x2 = (u16)lround(bx + px * w), q[0].y2 = (u16)lround(by + py * w);
                q[1].x0 = (u16)lround(ax - px * w), q[1].y0 = (u16)lround(ay - py * w);
                q[1].x1 = (u16)lround(bx + px * w), q[1].y1 = (u16)lround(by + py * w);
                q[1].x2 = (u16)lround(bx - px * w), q[1].y2 = (u16)lround(by - py * w);
            }
            /* linked core first: the list draws from its head, so the glow lands under the core */
            for (int h = 0; h < 2; h++) link_field_triangle(&ordering[FIELD_UI_OT_LAST + 1], &s_bolt_packets[slot][b][s][h]);
            for (int h = 2; h < 4; h++) link_field_triangle(&ordering[FIELD_UI_OT_LAST + 1], &s_bolt_packets[slot][b][s][h]);
        }
    }
}

void pe_re_stage_battle_bolt(double x0, double z0, double x1, double z1, int frames) {
    static unsigned seed;
    if (!s_backdrop.on) return;
    int at = 0;
    for (int b = 1; b < BOLTS; b++)
        if (s_bolts[b].left < s_bolts[at].left) at = b;          /* a free one, or the oldest */
    s_bolts[at].x0 = x0, s_bolts[at].z0 = z0, s_bolts[at].x1 = x1, s_bolts[at].z1 = z1;
    s_bolts[at].left = frames > 0 ? frames : 1;
    s_bolts[at].seed = ++seed;
}

static int on_background(void *ctx, void *user) {
    (void)user;
    PeHookFieldBackground *b = ctx;
    if (s_card && !s_card->title && card_frame(b)) return 1;            /* RE2's save screen in place of PE's */
    if (s_door_scene) {                                /* a door's scene in place of the room */
        if (b->stage == 0) return 1;
        if (b->slot < 0 || b->slot > 1 || !b->ordering) return 1;
        RenderNativeTag *ordering = b->ordering;
        for (int i = 0; i < 4; i++) {                  /* the door script's fades, over its models */
            if (!s_fade[i].on) continue;
            RenderModeTilePacket *p = &s_fade_tiles[b->slot][i];
            memset(p, 0, sizeof *p);
            SetDrawTPage(&p->mode, 0, 1, GetTPage(0, s_fade[i].blend, 0, 0));
            SetTile(&p->tile);
            MargePrim(&p->mode, &p->tile);
            SetSemiTrans(&p->tile, 1);
            p->tile.r0 = s_fade[i].r, p->tile.g0 = s_fade[i].g, p->tile.b0 = s_fade[i].b;
            p->tile.x0 = 0, p->tile.y0 = 0, p->tile.w = PIC_W, p->tile.h = FIELD_H;
            p->mode.tag.address = ordering[FIELD_UI_OT_LAST + 1].address;
            ordering[FIELD_UI_OT_LAST + 1].address = (uintptr_t)p;
        }
        draw_door_scene(ordering, b->slot);
        return 1;
    }
    if (s_backdrop.on) {                               /* a battle in front of the room's picture */
        if (b->stage == 0) return 1;
        if (b->slot < 0 || b->slot > 1 || !b->ordering) return 0;
        RenderTexturedQuad *quads = s_quads[b->slot];
        picture_quad(&quads[0], 0, PIC_TOP, PIC_SPLIT, PIC_TOP + FIELD_H);
        picture_quad(&quads[1], PIC_SPLIT, PIC_TOP, PIC_W, PIC_TOP + FIELD_H);
        for (int k = 0; k < 2; k++) quads[k].color.bytes.r = quads[k].color.bytes.g = quads[k].color.bytes.b = 128;
        pe_re_hd_begin(b->slot, 1);                    /* the room picture's HD version, when a pack has it */
        pe_re_hd_link(&((RenderNativeTag *)b->ordering)[ROOM_BACKGROUND_OT], b->slot, &quads[0]);
        pe_re_hd_link(&((RenderNativeTag *)b->ordering)[ROOM_BACKGROUND_OT], b->slot, &quads[1]);
        draw_battle_shadow((RenderNativeTag *)b->ordering, b->slot);
        if (s_bystanders && s_placement_meshes) {
            prepare_field_texture();
            draw_placement_meshes((RenderNativeTag *)b->ordering, b->slot, 128);
        }
        /* D8: the room's effects and its foreground in front of the battle, as in the field (the
         * effects and the enemy packs are both in texture memory, so neither overwrites the other) */
        draw_effects((RenderNativeTag *)b->ordering, b->slot, 128);
        if (s_foreground) shift_masks(b->slot, 0, 0, 0, 0);   /* a battle's picture doesn't shake or scroll */
        if (s_foreground)
            for (size_t i = 0; i < s_mask_count; i++) {
                if (s_masks[i].off[b->slot]) continue;
                RenderTexturedQuad *m = &s_masks[i].quad[b->slot];
                m->color.bytes.r = m->color.bytes.g = m->color.bytes.b = 128;
                pe_re_hd_link(&((RenderNativeTag *)b->ordering)[s_masks[i].depth], b->slot, m);
            }
        draw_marks((RenderNativeTag *)b->ordering, b->slot);
        draw_bolts((RenderNativeTag *)b->ordering, b->slot);
        return 1;
    }
    if (!s_show && !s_movie.stream) {
        if (!s_host_blackout) return 0;
        if (b->stage == 0) return 1;                   /* skip host room tiles (e.g. Central Park) */
        if (b->slot < 0 || b->slot > 1 || !b->ordering) return 1;
        RenderNativeTag *ordering = b->ordering;
        BlackoutTile *t = &s_blackout_tile[b->slot];
        t->tag.length = 3;
        t->r = t->g = t->b = 0;
        t->code = 0x60;                                /* opaque solid black TILE */
        t->x0 = 0;
        t->y0 = 0;
        t->w = PIC_W;
        t->h = FIELD_H;
        t->tag.address = ordering[FIELD_UI_OT_LAST + 1].address;
        ordering[FIELD_UI_OT_LAST + 1].address = (uintptr_t)t;
        return 1;
    }
    if (b->stage == 0) return 1;                       /* skip the PE room's own tiles */
    if (b->slot < 0 || b->slot > 1 || !b->ordering) return 0;
    RenderNativeTag *ordering = b->ordering;
    RenderTexturedQuad *quads = s_quads[b->slot];
    if (s_movie.stream) {
        picture_quad(&quads[0], 0, PIC_TOP, PIC_SPLIT, PIC_TOP + FIELD_H);
        picture_quad(&quads[1], PIC_SPLIT, PIC_TOP, PIC_W, PIC_TOP + FIELD_H);
        link_quad(&ordering[0], &quads[0]);
        link_quad(&ordering[0], &quads[1]);
        return 1;
    }
    const u8 shade = (u8)(s_shade < 0 ? 0 : s_shade > 128 ? 128 : s_shade);   /* the texture times shade / 128 */
    picture_quad(&quads[0], 0, PIC_TOP, PIC_SPLIT, PIC_TOP + FIELD_H);
    picture_quad(&quads[1], PIC_SPLIT, PIC_TOP, PIC_W, PIC_TOP + FIELD_H);
    for (int k = 0; k < 2; k++) quads[k].color.bytes.r = quads[k].color.bytes.g = quads[k].color.bytes.b = shade;
    for (int k = 0; k < 2; k++) shift_quad(&quads[k], s_shake[0], s_shake[1]);
    /* System_trans puts fades 0 and 1 in the background's ordering (pOt2): over the picture, under the
     * actors and masks. Linked ahead of the picture, they draw after it; 0 last, as AddPrim stacks them. */
    for (int i = 0; i < 2; i++) link_fade(&ordering[ROOM_BACKGROUND_OT], b->slot, i);
    /* HD pieces only for the picture as installed: line moves and scrolling draw other texels there */
    pe_re_hd_begin(b->slot, !s_lines_on && !s_scroll_rows);
    if (s_lines_on) {
        link_line_strips(ordering, b->slot, shade);
    } else {
        pe_re_hd_link(&ordering[ROOM_BACKGROUND_OT], b->slot, &quads[0]);
        pe_re_hd_link(&ordering[ROOM_BACKGROUND_OT], b->slot, &quads[1]);
    }
    memset(s_effect_pose, 0, sizeof s_effect_pose);
    if (s_shadow_count > 0 && !s_hold) draw_shadows(ordering, b->slot, shade, s_shadows, s_shadow_count);
    if (s_door_count > 0 && !s_hold) draw_door_models(ordering, b->slot, shade);
    if (s_object_count > 0 && !s_hold) draw_scene_objects(ordering, b->slot, shade);
    if ((s_placement_meshes || s_scene_count) && !s_hold) {
        prepare_field_texture();
        draw_placement_meshes(ordering, b->slot, shade);
        if (s_mirror.on) draw_mirror_actors(ordering, b->slot, shade);
    }
    if (s_part_fx_count > 0 && !s_hold) draw_part_fx(ordering, b->slot, shade);
    if (!s_hold) draw_effects(ordering, b->slot, shade);
    if ((s_placement_markers || s_placement_meshes) && !s_hold) draw_placement_markers(ordering, b->slot, shade);
    if (s_foreground) {
        shift_masks(b->slot, s_shake[0], s_shake[1], 1, s_scroll_rows);
        for (size_t i = 0; i < s_mask_count; i++) {
            if (s_masks[i].off[b->slot]) continue;
            RenderTexturedQuad *m = &s_masks[i].quad[b->slot];
            m->color.bytes.r = m->color.bytes.g = m->color.bytes.b = shade;
            pe_re_hd_link(&ordering[s_masks[i].depth], b->slot, m);
        }
    }
    for (int i = 2; i < 4; i++) link_fade(&ordering[FIELD_UI_OT_LAST + 1], b->slot, i);   /* over everything */
    if (s_curtain) {                                   /* the picture's texels at colour 0: black, Aya too */
        RenderTexturedQuad *c = s_curtain_quads[b->slot];
        picture_quad(&c[0], 0, PIC_TOP, PIC_SPLIT, PIC_TOP + FIELD_H);
        picture_quad(&c[1], PIC_SPLIT, PIC_TOP, PIC_W, PIC_TOP + FIELD_H);
        for (int k = 0; k < 2; k++) {
            c[k].color.bytes.r = c[k].color.bytes.g = c[k].color.bytes.b = 0;
            link_quad(&ordering[FIELD_UI_OT_LAST + 1], &c[k]);
        }
    }
    return 1;
}

/* PE loaded another room of its own: its pages are already in VRAM, so just stop. */
static int on_scene(void *ctx, void *user) {
    (void)ctx, (void)user;
    card_close();
    s_door_scene = 0, s_scene_door_count = 0;
    clear_movie();
    backdrop_off(0);                                   /* a new room's pages and camera are coming */
    s_room_light.active = 0;
    s_room_light_saved = 0;                            /* PE's new room sets its own lightTint */
    clear_climb();
    s_shadow_count = 0;
    free_door_meshes();
    clear_player_clip();
    clear_effects();
    clear_field_texture();
    if (s_masks) DrawSync(0);
    free_masks();
    free(s_original_picture);
    s_original_picture = NULL;
    s_host_actor_size = 0;                             /* PE's new room sets hers */
    s_show = s_walk.active = 0;
    return 0;
}

void pe_re_stage_hide(void) {
    s_door_scene = 0, s_scene_door_count = 0;
    pe_re_stage_movie_stop();
    clear_actor_banks();
    pe_re_stage_scene_controls(0, 0);
    s_shade = 128, s_curtain = s_hold = 0;
    memset(s_fade, 0, sizeof s_fade);
    s_shake[0] = s_shake[1] = 0;
    s_lines_on = 0;
    forget_scroll();
    free(s_scroll_pixels);
    s_scroll_pixels = NULL;
    s_shadow_count = 0;
    free_door_meshes();
    s_room_light.active = 0;
    restore_room_light();
    clear_climb();
    clear_player_clip();
    clear_effects();
    clear_field_texture();
    if (s_original_picture) {
        RECT r = {VRAM_X, VRAM_Y, PIC_W, PIC_H};
        DrawSync(0);
        picture_give_back(&r, s_original_picture);
        DrawSync(0);
        free(s_original_picture);
        s_original_picture = NULL;
    }
    free_masks();
    pe_re_hd_clear();
    host_size_back();
    s_show = s_walk.active = 0;
}

int pe_re_stage_active(void) { return s_show && s_walk.active; }
void pe_re_stage_set_placement_markers(int on) { s_placement_markers = on; }
void pe_re_stage_set_placement_idle(int on) { s_placement_idle = on; }
void pe_re_stage_set_placement_meshes(int on) {
    if (s_placement_meshes == on) return;
    s_placement_meshes = on;
    clear_field_texture();
    load_field_meshes();
}
void pe_re_stage_set_room_light(const PeReRoomLight *light) {
    if (!light || !light->active) {
        s_room_light.active = 0;
        restore_room_light();
        return;
    }
    s_room_light = *light;
}

void pe_re_stage_set_door_models(const PeReDoorModelDraw *doors, int count) {
    if (!doors || count <= 0) {
        s_door_count = 0;
        return;
    }
    if (count > PE_RE_DOOR_MODELS) count = PE_RE_DOOR_MODELS;
    memcpy(s_doors, doors, (size_t)count * sizeof *doors);
    s_door_count = count;
    for (int d = 0; d < count; d++)
        if (doors[d].index < PE_RE_DOOR_MODELS && doors[d].asset[0]) load_door_mesh(doors[d].index, doors[d].asset);
}

static void draw_mirror_actors(RenderNativeTag *ordering, int slot, unsigned shade) {
    if (!s_mirror.on) return;
    static const int split[2][3] = {{0, 1, 2}, {1, 3, 2}};
    const unsigned mshade = shade * 3u / 5u;
    const int z_plane = (s_mirror.flg & 1) != 0;
    for (int i = 0; i < s_placement_count && i < PE_RE_ENEMIES_MAX; i++) {
        const PeReEnemyPlacement *p = &s_placements[i];
        if (!show_placement_mesh(p) || (p->slot < 32 && s_hidden_actors >> p->slot & 1)) continue;
        const PeReSceneActor *scene = scene_actor_for(p);
        if (!scene && pe_re_scene_kind(p->kind)) continue;
        const double ox = scene ? scene->x : p->x;
        const double oy = scene && !scene->field_pose ? scene->y : p->y - (double)s_field_mesh[p->kind].foot_y;
        const double oz = scene ? scene->z : p->z;
        const double span = z_plane ? ox : oz;
        if (span < s_mirror.min || span > s_mirror.max) continue;
        const double wx = z_plane ? ox : 2.0 * s_mirror.pos - ox;
        const double wz = z_plane ? 2.0 * s_mirror.pos - oz : oz;
        const int odir = scene ? scene->dir : p->dir;
        const double angle = (z_plane ? (-odir & 4095) : ((2048 - odir) & 4095)) * FIELD_TURN_RADIANS;
        const double cs = cos(angle), sn = sin(angle);
        const PeImpModel *model = &s_field_mesh[p->kind].model;
        const unsigned first_page = s_field_mesh[p->kind].first_page;
        const unsigned first_palette = s_field_mesh[p->kind].first_palette;
        int emitted = 0;
        for (uint32_t b = 0; b < model->parts && b < model->bones && emitted < MIRROR_TRIANGLES; b++) {
            if (scene && b < 32 && (scene->part_hidden >> b & 1)) continue;
            const PeImpPart *part = &model->part[b];
            for (int quad = 0; quad < 2 && emitted < MIRROR_TRIANGLES; quad++) {
                const PeImpFace *faces = quad ? part->quad : part->tri;
                const uint32_t count = quad ? part->quads : part->tris;
                for (uint32_t j = 0; j < count && emitted < MIRROR_TRIANGLES; j++) {
                    const PeImpFace *f = &faces[j];
                    double screen[4][3];
                    int visible = 0;
                    for (int k = 0; k < 3 + quad; k++) {
                        const double mx = (double)f->v[k][0] + model->pos[b][0];
                        const double my = (double)f->v[k][1] + model->pos[b][1];
                        const double mz = (double)f->v[k][2] + model->pos[b][2];
                        if (project_field_point(wx + cs * mx + sn * mz, oy + my, wz - sn * mx + cs * mz, screen[k]))
                            visible |= 1 << k;
                    }
                    for (int t = 0; t <= quad && emitted < MIRROR_TRIANGLES; t++) {
                        const int *v = split[t];
                        if ((visible & (t ? 14 : 7)) != (t ? 14 : 7)) continue;
                        const double *a = screen[v[0]], *d = screen[v[1]], *c = screen[v[2]];
                        if ((a[0] < 0 && d[0] < 0 && c[0] < 0) || (a[0] >= PIC_W && d[0] >= PIC_W && c[0] >= PIC_W) ||
                            (a[1] < 0 && d[1] < 0 && c[1] < 0) || (a[1] >= FIELD_H && d[1] >= FIELD_H && c[1] >= FIELD_H)) continue;
                        const unsigned rgb = face_colour(model, f, v, first_page, first_palette);
                        if (!rgb) continue;
                        const int depth = (int)((a[2] + d[2] + c[2]) / 3.0);
                        const int bucket = depth <= FIELD_UI_OT_LAST ? FIELD_UI_OT_LAST + 1 : depth;
                        RenderColorTrianglePacket *pkt = &s_mirror_packets[slot][i][emitted++];
                        *pkt = (RenderColorTrianglePacket){
                            .color.bytes = {(u8)((rgb & 31) * 8 * mshade / 255u),
                                            (u8)(((rgb >> 5) & 31) * 8 * mshade / 255u),
                                            (u8)(((rgb >> 10) & 31) * 8 * mshade / 255u), 0x20},
                            .x0 = (uint16_t)(int)lround(a[0]), .y0 = (uint16_t)(int)lround(a[1]),
                            .x1 = (uint16_t)(int)lround(d[0]), .y1 = (uint16_t)(int)lround(d[1]),
                            .x2 = (uint16_t)(int)lround(c[0]), .y2 = (uint16_t)(int)lround(c[1])
                        };
                        link_field_triangle(&ordering[bucket], pkt);
                    }
                }
            }
        }
    }
}

void pe_re_stage_set_mirror(const PeReMirror *mirror) {
    s_mirror = mirror ? *mirror : (PeReMirror){0};
}

void pe_re_stage_set_part_fx(const PeRePartFx *fx, int count) {
    if (!fx || count <= 0) {
        s_part_fx_count = 0;
        return;
    }
    if (count > PE_RE_PART_FX_MAX) count = PE_RE_PART_FX_MAX;
    StagePartFx next[PE_RE_PART_FX_MAX];
    int next_count = 0;
    for (int i = 0; i < count; i++) {
        int found = -1;
        for (int j = 0; j < s_part_fx_count; j++)
            if (s_part_fx[j].seq == fx[i].seq) { found = j; break; }
        if (found >= 0) {
            next[next_count++] = s_part_fx[found];
            continue;
        }
        const double yaw = fx[i].heading * FIELD_TURN_RADIANS;
        next[next_count++] = (StagePartFx){
            .seq = fx[i].seq, .slot = fx[i].slot, .kind = fx[i].kind,
            .part = fx[i].part, .action = fx[i].action,
            .rgb = {fx[i].rgb[0], fx[i].rgb[1], fx[i].rgb[2]},
            .x = fx[i].actor_x, .y = fx[i].actor_y - 900.0, .z = fx[i].actor_z,
            .vx = cos(yaw) * fx[i].speed, .vy = fx[i].vertical_speed, .vz = -sin(yaw) * fx[i].speed,
            .gravity = fx[i].gravity ? (double)fx[i].gravity : 18.0, .drag = fx[i].drag,
            .floor_y = fx[i].actor_y,
            .rot = {0.0, fx[i].actor_dir, 0.0},
            .spin = {fx[i].spin[0], fx[i].spin[1], fx[i].spin[2]}
        };
    }
    memcpy(s_part_fx, next, (size_t)next_count * sizeof *next);
    s_part_fx_count = next_count;
}

void pe_re_stage_set_shadows(const PeReActorShadow *shadows, int count) {
    if (!shadows || count <= 0) {
        s_shadow_count = 0;
        return;
    }
    if (count > PE_RE_LOOK_ACTORS) count = PE_RE_LOOK_ACTORS;
    memcpy(s_shadows, shadows, (size_t)count * sizeof *shadows);
    s_shadow_count = count;
}

void pe_re_stage_set_placements(const PeReEnemyPlacement *placements, int count) {
    const uint32_t now = (uint32_t)Psyz_VideoVSync(-1);
    int changed = count != s_placement_count;
    for (int i = 0; i < count; i++) {
        const PeReEnemyPlacement *old = &s_placements[i], *next = &placements[i];
        if (i >= s_placement_count || old->slot != next->slot || old->kind != next->kind ||
            old->killed_flag != next->killed_flag) {
            changed = 1;
            s_field_sample[i].valid = 0;
            s_last_motion[i] = 0;
            continue;
        }
        if (show_placement_mesh(old) != show_placement_mesh(next)) changed = 1;
        if (old->x != next->x || old->z != next->z) s_last_motion[i] = now;
    }
    if (changed) memset(s_texture_failed, 0, sizeof s_texture_failed);
    s_placement_count = count;
    if (count) memcpy(s_placements, placements, (size_t)count * sizeof *placements);
    if (!count) s_scene_count = 0;
    if (changed || s_story != pe_re_story_version()) load_field_meshes();
}
void pe_re_stage_set_hidden_actors(uint32_t slots) { s_hidden_actors = slots; }
void pe_re_stage_set_scene_actors(const PeReSceneActor *actors, int count) {
    if (count > PE_RE_ENEMIES_MAX) count = PE_RE_ENEMIES_MAX;
    int changed = count != s_scene_count;
    for (int i = 0; i < count && !changed; i++)
        changed = s_scene_actors[i].slot != actors[i].slot || s_scene_actors[i].kind != actors[i].kind;
    if (count) memcpy(s_scene_actors, actors, (size_t)count * sizeof *actors);
    s_scene_count = count;
    if (changed || s_story != pe_re_story_version()) {     /* or the packs did, with everybody standing still */
        memset(s_texture_failed, 0, sizeof s_texture_failed);
        load_field_meshes();
    }
}
void pe_re_stage_player(double *x, double *z, int *facing) { *x = s_walk.x, *z = s_walk.z, *facing = s_walk.yaw; }
int pe_re_stage_floor(void) { return s_walk.floor; }

/* Testing: stand at the foot of the room's next slope or stairs, just outside it. */
int pe_re_stage_to_ramp(void) {
    static unsigned s_next;
    for (unsigned k = 0; k < s_walk.collision.count; k++) {
        const unsigned i = (s_next + k) % s_walk.collision.count;
        const PeRe2Collider *c = &s_walk.collision.entries[i];
        if (c->shape != 11 && c->shape != 12) continue;
        double x = (c->x0 + c->x1) / 2.0, z = (c->z0 + c->z1) / 2.0;
        switch ((c->type >> 4) & 3) {                   /* the bottom end, a body's width outside */
        case 0: x = c->x0 - AYA_ROOM_RADIUS; break;
        case 1: x = c->x1 + AYA_ROOM_RADIUS; break;
        case 2: z = c->z0 - AYA_ROOM_RADIUS; break;
        default: z = c->z1 + AYA_ROOM_RADIUS; break;
        }
        uint32_t f = c->floors;
        int low = 0;
        if (c->shape == 12) for (; f && !(f & 1) && low < 31; low++, f >>= 1) {}
        else low = ((c->type >> 6) & 0x1F) - 1;
        s_walk.floor = low < 0 ? 0 : low;
        s_walk.y = -(double)s_walk.floor * PE_RE2_FLOOR_HEIGHT;
        pe_re_stage_place(x, z);
        s_next = i + 1;
        return 1;
    }
    return 0;
}
void pe_re_stage_face(int facing) { s_walk.yaw = facing & 4095; }
int pe_re_stage_blocked(double x, double z) { return blocked_here(x, z); }
const PeRe2RoomCollision *pe_re_stage_collision(void) { return &s_walk.collision; }
void pe_re_stage_collision_id(unsigned slot, unsigned id) {
    pe_imp_re2_collision_set_id(&s_walk.collision, slot, id);
    /* A scene can enable a collider around Aya after placing her. Let her walk out. */
    if (s_walk.active && (id & 0x8000) && blocked_here(s_walk.x, s_walk.z))
        s_walk.ghost = 1;
}
void pe_re_stage_place(double x, double z) {
    s_walk.x = x, s_walk.z = z;
    s_walk.ghost = blocked_here(x, z);
}
const char *pe_re_stage_store(void) { return s_store; }
void pe_re_stage_set_height(double y) { s_walk.y = y; }
void pe_re_stage_set_masks(int on) { s_foreground = on; }

void pe_re_stage_set_mask_groups(const uint8_t groups[16]) {
    if (!s_show || !memcmp(groups, s_mask_groups, sizeof s_mask_groups)) return;
    PeImpImageSet *set = NULL;
    char why[160];
    if (pe_imp_catalog_imageset(s_store, s_walk.room_id, &set, why, sizeof why)) return;
    PeImpRoomView view;
    if (!pe_imp_room_view(set, (uint32_t)s_view, &view)) {
        memcpy(s_mask_groups, groups, sizeof s_mask_groups);
        DrawSync(0);
        free_masks();
        build_masks(set, &view, &s_masks, &s_mask_count);
    }
    free(set);
}
void pe_re_stage_set_player_clip(const char *asset, unsigned move, unsigned player, unsigned frame, int loop,
                                 int reverse) {
    if (!asset || !*asset || !s_show || !s_walk.active) {
        s_player_clip.active = 0;
        return;
    }
    if (strcmp(s_player_clip.asset, asset) || s_player_clip.move != move || s_player_clip.player != player) {
        clear_player_clip();
        snprintf(s_player_clip.asset, sizeof s_player_clip.asset, "%s", asset);
        s_player_clip.move = move;
        s_player_clip.player = player;
        if (!retarget_re2_row(asset, move, player, 0, &s_player_clip.row, &s_player_clip.frames)) {
            s_player_clip.failed = 1;
            return;
        }
    }
    if (s_player_clip.failed || !s_player_clip.row.b) {
        s_player_clip.active = 0;
        return;
    }
    s_player_clip.frame = frame;
    s_player_clip.loop = loop;
    s_player_clip.reverse = reverse;
    s_player_clip.active = 1;
}

void pe_re_stage_scene_controls(int locked, int move_mode) {
    /* The PE field banks already have Aya's standing, walking and running poses. */
    const int pose = !move_mode ? 21 : move_mode == 5 ? 23 : 22;
    const int reverse = move_mode == 7 || move_mode == 8;   /* Plc_dest's back steps (SPL_SCE.C Spl_sce07/08) */
    s_scene_frame = locked && s_scene_locked && pose == s_scene_pose && reverse == s_scene_reverse ? s_scene_frame + 1 : 0;
    s_scene_locked = locked;
    s_scene_pose = pose;
    s_scene_reverse = reverse;
    if (locked && s_movie.stream && !s_show) g_FieldPadPressed = 0;
    else if (locked) g_FieldPadPressed &= ~0x80u;  /* the native Aya inventory shortcut */
}
void pe_re_stage_fade(int shade, int curtain, int hold) { s_shade = shade, s_curtain = curtain, s_hold = hold; }

void pe_re_stage_screen_shake(int dx, int dy) { s_shake[0] = dx, s_shake[1] = dy; }

/* Swap_Cbuff's two loads: screen lines 0 .. rows-1 from the scroll picture's last `rows` lines, the rest
 * from the picture's first 240 - rows. A colour of 0 is kept black and opaque, as in install_picture. */
void pe_re_stage_screen_scroll(int rows, const uint8_t *above) {
    rows = rows < 0 ? 0 : rows > PIC_H ? PIC_H : rows;
    if (!rows) above = NULL;
    if (!s_show || !s_picture || s_backdrop.on || s_movie.stream) return;
    if (rows == s_scroll_rows && above == s_scroll_above) return;
    RECT r = {VRAM_X, VRAM_Y, PIC_W, PIC_H};
    if (rows && !s_scroll_pixels && !(s_scroll_pixels = malloc(PIC_W * PIC_H * sizeof *s_scroll_pixels))) return;
    if (rows) {
        for (int y = 0; y < rows; y++)
            for (int x = 0; x < PIC_W; x++) {
                const uint8_t *p = above ? above + 2 * ((size_t)(PIC_H - rows + y) * PIC_W + x) : NULL;
                const uint16_t v = p ? (uint16_t)(p[0] | p[1] << 8) : 0;
                s_scroll_pixels[y * PIC_W + x] = v ? v : 0x8000;
            }
        memcpy(s_scroll_pixels + rows * PIC_W, s_picture, (size_t)(PIC_H - rows) * PIC_W * sizeof *s_scroll_pixels);
    }
    DrawSync(0);
    picture_upload(&r, rows ? s_scroll_pixels : s_picture);
    DrawSync(0);
    s_scroll_rows = rows, s_scroll_above = above;
}

void pe_re_stage_screen_lines(const int16_t *dx, const int16_t *dy) {
    s_lines_on = dx && dy;
    if (!s_lines_on) return;
    memcpy(s_line_dx, dx, sizeof s_line_dx);
    memcpy(s_line_dy, dy, sizeof s_line_dy);
}

/* The scripts' pad vibration on every open gamepad: the DualShock's small motor (on or off) as SDL's
 * high-frequency one, the large (0-255) as its low-frequency one. Each frame renews a short rumble, so
 * it stops by itself if frames stop coming; one 0, 0 call ends it at once. */
void pe_re_stage_rumble(int small, int large) {
    static int s_running;
    if (!small && !large && !s_running) return;
    s_running = small || large;
    int count = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&count);
    for (int i = 0; ids && i < count; i++) {
        SDL_Gamepad *pad = SDL_GetGamepadFromID(ids[i]);
        if (pad) SDL_RumbleGamepad(pad, (Uint16)(large * 257), small ? 0xC000 : 0, s_running ? 100 : 0);
    }
    SDL_free(ids);
}

void pe_re_stage_screen_fade(unsigned layer, int blend, uint8_t r, uint8_t g, uint8_t b) {
    if (layer >= 4) return;
    s_fade[layer].on = blend >= 0 && blend <= 3;
    s_fade[layer].blend = blend, s_fade[layer].r = r, s_fade[layer].g = g, s_fade[layer].b = b;
}
void pe_re_stage_set_size(int percent) { if (percent != s_size) s_size = percent, pe_re_scale(); }
/* The battle roster asks for its conversion before the backdrop is up. */
double pe_re_stage_scale(void) { return pe_re_battle_room_scale(RE_PERSON_HEIGHT, aya_height(), s_size, 1); }

void pe_re_stage_init(const char *mod_id, const char *store) {
    s_trace_scene = SDL_getenv("PE_TEST_RE_SCENE") != NULL;
    pe_re_ammo_register();                     /* RE2's ammo types, when "ammo_types" is up */
    s_store = store, s_scale = 3;
    pe_re_story_files_check_with(field_texture_fits);
    memset(s_mask_groups, 0xff, sizeof s_mask_groups);
    pe_imp_mdec_set_table(MdecDiag_ExpandDecoderTable);
    pe_hook_add(PE_HOOK_FIELD_BACKGROUND, on_background, NULL, PE_PRIORITY_LATE, mod_id);
    pe_hook_add(PE_HOOK_FIELD_CAMERA, on_camera, NULL, PE_PRIORITY_LATE, mod_id);
    pe_hook_add(PE_HOOK_FIELD_MOVE, on_move, NULL, PE_PRIORITY_LATE, mod_id);
    pe_hook_add(PE_HOOK_ACTOR_RENDER, on_player_scene_render, NULL, PE_PRIORITY_LATE, mod_id);
    pe_hook_add(PE_HOOK_SCENE_START, on_scene, NULL, PE_PRIORITY_LATE, mod_id);
    pe_hook_add(pe_event_id(PE_EVENT_IMPORT_PUBLISHED), on_import_published, NULL, PE_PRIORITY_NORMAL, mod_id);
}

void pe_re_stage_shutdown(void) {
    pe_re_stage_movie_stop();
    pe_re_stage_title_movie_stop();
    clear_actor_banks();
    s_show = s_walk.active = 0;
    clear_climb();
    s_shadow_count = 0;
    free_door_meshes();
    clear_player_clip();
    clear_effects();
    clear_field_texture();
    for (unsigned kind = 0; kind < FIELD_MESH_KINDS; kind++)
        if (s_field_mesh[kind].tried) free_field_mesh(kind);
    free_masks();
    free(s_original_picture);
    s_original_picture = NULL;
    backdrop_off(0);
    s_backdrop.armed = 0;
    pe_re_hd_clear();
    free(s_picture);
    s_picture = NULL;
}

/* The backdrop's mapping: room = room_at_start + (host - anchor) * k, with the anchor where Aya
 * settled for the battle (backdrop_camera uses the same). */
void pe_re_stage_battle_mark(int id, int kind, double x, double z) {
    if (id < 0 || id >= PE_RE_STAGE_MARKS) return;
    s_marks[id].kind = s_backdrop.on ? kind : 0, s_marks[id].x = x, s_marks[id].z = z;
}

int pe_re_stage_battle_point(int to_room, double x, double z, double *out_x, double *out_z) {
    const double k = RE_UNITS_PER_PE_UNIT;
    if (!s_backdrop.on || !(k > 0)) return -1;
    if (to_room) {
        *out_x = s_backdrop.room[0] + (x - s_backdrop.anchor[0]) * k;
        *out_z = s_backdrop.room[2] + (z - s_backdrop.anchor[2]) * k;
    } else {
        *out_x = s_backdrop.anchor[0] + (x - s_backdrop.room[0]) / k;
        *out_z = s_backdrop.anchor[2] + (z - s_backdrop.room[2]) / k;
    }
    return 0;
}
