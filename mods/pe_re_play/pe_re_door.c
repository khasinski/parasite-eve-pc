/* Going through a door. See pe_re_door.h. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_re_door.h"
#include "pe_re_session.h"
#include "pe_re_music.h"
#include "re_host.h"
#include "pe_mod_api.h"
#include "re_field_audio.h"

#define FADE_OUT 12                       /* frames: the fallback's fade to black */
#define HOLD 45
#define FADE_IN 12                        /* both: the next room's fade in */
#define CLOSE_AT 28                       /* frames into the fallback's hold: the door shuts */
#define DOOR_TICKS 2                      /* the door's frames per ours: it runs at 60 a second, we at 30 */
#define SCENE_MAX 900                     /* our frames: a door script that never ends is cut off at 30 s */
#define CUES 8
#define CUE_TRIES 60                      /* our frames a cue waits for its sound to be ready */

enum { MODE_FADE, MODE_SCENE, MODE_SCENE_IN, MODE_SKIP };
static int s_skip;                        /* the player's door skip (menu): a cut to the next room */

void pe_re_door_skip(int on) { s_skip = on != 0; }

static struct {
    int frame;                            /* -1: idle */
    int mode;
    char game[16];
    PeImpDoor door;
    PeReFlags *flags;
    PeImpRoomLogic *logic;                /* the door file's DoorScene */
    const uint8_t *scene;
    uint32_t size;
    PeReScdRun run;
    int in_frame;                         /* frames into the fade in */
} s = {.frame = -1};

/* The fallback's two sounds, and the scene's cues as they wait to be ready. */
static PeAssetHandle s_wave[2];
static int s_played[2];
static struct { PeAssetHandle h; int tries; } s_cue[CUES];

void pe_re_door_scene_id(const char *game, const PeImpDoor *d, char *out, size_t n) {
    snprintf(out, n, "%s:door/%02x", game, d->texture < 55 ? (unsigned)d->texture : 0u);
}

void pe_re_door_model_id(const char *game, const PeImpDoor *d, char *out, size_t n) {
    snprintf(out, n, "%s:doormodel/%02x", game, d->texture < 55 ? (unsigned)d->texture : 0u);
}

static const PeFieldAudioApi *field_audio(void) {
    const PeFieldAudioApi *audio = pe_service_get(PE_FIELD_AUDIO_SERVICE, PE_FIELD_AUDIO_VERSION);
    if (!audio || audio->struct_size < offsetof(PeFieldAudioApi, play_clip) + sizeof audio->play_clip ||
        !audio->play_clip) return NULL;
    return audio;
}

static void release(void) {
    const PeAssetsApi *a = pe_service_get("assets", 1);
    for (int i = 0; i < 2; i++) {
        if (a && s_wave[i]) a->release(s_wave[i]);
        s_wave[i] = 0, s_played[i] = 0;
    }
    for (int i = 0; i < CUES; i++) {
        if (a && s_cue[i].h) a->release(s_cue[i].h);
        s_cue[i].h = 0;
    }
}

/* The door's sound `wave` (from 1): started now, or as soon as it's ready. */
static void cue(unsigned wave) {
    const PeAssetsApi *a = pe_service_get("assets", 1);
    char id[PE_IMP_ID_MAX];
    if (!a) return;
    for (int i = 0; i < CUES; i++) {
        if (s_cue[i].h) continue;
        pe_re_door_sound_id(s.game, &s.door, wave, id, sizeof id);
        s_cue[i].h = a->acquire_sound(id);
        s_cue[i].tries = CUE_TRIES;
        return;
    }
}

/* The PC file's 16-byte head (EDT0), read as the PS1's DOOR_SND_HEAD cut down: the EDT table, then
 * Vh_offset, which points just past the head at the VAB. Where a word that would be Vh_offset reads 16
 * the table stops before it; otherwise all 16 bytes are taken as table. */
static uint32_t edt_len(const uint8_t *h, uint32_t n) {
    if (n < 16) return n;
    for (uint32_t at = 4; at <= 12; at += 4)
        if ((h[at] | h[at + 1] << 8 | (uint32_t)h[at + 2] << 16 | (uint32_t)h[at + 3] << 24) == 16) return at;
    return 16;
}

unsigned pe_re_door_se_waves(const PeImpRoomLogic *l, unsigned se, uint8_t out[8]) {
    uint32_t el = 0, vl = 0;
    const uint8_t *edt = l ? pe_imp_logic_section(l, PE_IMP_DOOR_EDT0, NULL, &el) : NULL;
    const uint8_t *vh = l ? pe_imp_logic_section(l, PE_IMP_DOOR_VAB0, NULL, &vl) : NULL;
    const unsigned n = pe_re_se_waves(edt, edt_len(edt, el), se, vh, vl, out);
    if (n) return n;
    out[0] = (uint8_t)(se + 1);                         /* no table, or it doesn't name a wave: the old guess */
    return se < 0xFF ? 1 : 0;
}

/* SE `se` of the door file's bank (Se_on(0, se), Snd_se_stad(se << 16)) */
static void cue_se(unsigned se) {
    uint8_t waves[8];
    const unsigned n = pe_re_door_se_waves(s.logic, se, waves);
    for (unsigned k = 0; k < n; k++) cue(waves[k]);
}

static void play_cues(void) {
    const PeAssetsApi *a = pe_service_get("assets", 1);
    const PeFieldAudioApi *audio = field_audio();
    for (int i = 0; i < CUES; i++) {
        if (!s_cue[i].h) continue;
        const int played = audio ? audio->play_clip(s_cue[i].h, pe_re_music_se_gain(1.0f)) : -1;
        if (played == 0 && --s_cue[i].tries > 0) continue;          /* still being prepared */
        if (a) a->release(s_cue[i].h);                            /* started or not to be: done with it */
        s_cue[i].h = 0;
    }
}

static void scene_off(void) {
    const ReHost *h = re_host();
    if (RE_HOST_HAS(h, door_scene)) h->door_scene(0, NULL, 0);
    for (unsigned i = 0; RE_HOST_HAS(h, screen_fade) && i < PE_RE_FADES; i++) h->screen_fade(i, -1, 0, 0, 0);
    free(s.logic);
    s.logic = NULL, s.scene = NULL, s.size = 0;
}

/* The door file's scene, when there is one to play. */
static int scene_begin(const char *store) {
    const ReHost *h = re_host();
    char id[PE_IMP_ID_MAX], why[160] = "";
    if (!store || !s.flags || strcmp(s.game, "re2") || (s.door.animation & 0x7F) == 6 || !RE_HOST_HAS(h, door_scene))
        return 0;
    pe_re_door_scene_id(s.game, &s.door, id, sizeof id);
    if (pe_imp_catalog_doorscene(store, id, &s.logic, why, sizeof why) || !s.logic) {
        pe_mod_log("pe_re_play", "door: no scene for %s (%s); fading instead", id, why[0] ? why : "not imported");
        s.logic = NULL;
        return 0;
    }
    s.scene = pe_imp_logic_section(s.logic, PE_IMP_DOOR_SCN0, NULL, &s.size);
    int16_t *w = s.flags->work;                                  /* Door_init: DSce_work */
    w[12] = (int16_t)(s.door.animation & 0x7F), w[13] = 1;
    w[14] = (int16_t)(s.door.animation & 0x80), w[15] = (int16_t)s.door.texture;
    if (!s.scene || !pe_re_scd_door_start(s.scene, s.size, s.flags, NULL, &s.run)) {
        pe_mod_log("pe_re_play", "door: %s has no script; fading instead", id);
        free(s.logic);
        s.logic = NULL, s.scene = NULL;
        return 0;
    }
    pe_mod_log("pe_re_play", "door: playing %s (type %u)", id, (unsigned)s.door.animation);
    return 1;
}

void pe_re_door_begin(const char *game, const char *store, const PeImpDoor *door, PeReFlags *flags) {
    const PeAssetsApi *a = pe_service_get("assets", 1);
    char id[PE_IMP_ID_MAX];
    pe_re_door_cancel();
    snprintf(s.game, sizeof s.game, "%s", game ? game : "");
    s.door = *door;
    s.flags = flags;
    s.frame = 0, s.in_frame = 0;
    if (s_skip) {                                         /* no scene and no sounds: black, then the next room */
        s.mode = MODE_SKIP;
        re_host()->room_fade(0, 1, 1);
        return;
    }
    s.mode = scene_begin(store) ? MODE_SCENE : MODE_FADE;
    if (s.mode == MODE_FADE) {
        for (int i = 0; a && i < 2; i++) {               /* prepared on a worker while the room dims */
            pe_re_door_sound_id(s.game, door, (unsigned)i + 1, id, sizeof id);
            s_wave[i] = a->acquire_sound(id);
        }
        re_host()->room_fade(128, 0, 1);
    } else {
        re_host()->room_fade(0, 1, 1);                    /* Set_door: Bg_set_mode(2): black at once */
    }
}

static void play(int i) {
    const PeFieldAudioApi *audio = field_audio();
    if (s_played[i] || !s_wave[i] || !audio) return;
    const int played = audio->play_clip(s_wave[i], pe_re_music_se_gain(1.0f));
    if (played != 0) s_played[i] = 1;
    if (played > 0) pe_mod_log("pe_re_play", "door: wave %d playing", i + 1);
}

static PeReDoorStep fallback_step(int f) {
    if (f < FADE_OUT) {
        re_host()->room_fade(128 - 128 * (f + 1) / FADE_OUT, 0, 1);
        return PE_RE_DOOR_RUNNING;
    }
    if (f < FADE_OUT + HOLD) {
        re_host()->room_fade(0, 1, 1);
        if (f - FADE_OUT < CLOSE_AT) play(0);              /* waits for it to be ready, a little */
        else play(1);
        return f == FADE_OUT ? PE_RE_DOOR_SWAP : PE_RE_DOOR_RUNNING;
    }
    if (f < FADE_OUT + HOLD + FADE_IN) {
        re_host()->room_fade(128 * (f - FADE_OUT - HOLD + 1) / FADE_IN, 0, 1);
        return PE_RE_DOOR_RUNNING;
    }
    pe_re_door_cancel();
    return PE_RE_DOOR_IDLE;
}

static void show_scene(void) {
    const ReHost *h = re_host();
    PeReDoorModelDraw doors[PE_RE_DOOR_MODELS];
    const int n = pe_re_scd_door_models(&s.run, doors, PE_RE_DOOR_MODELS);
    for (int i = 0; i < n; i++) {
        pe_re_door_model_id(s.game, &s.door, doors[i].asset, sizeof doors[i].asset);
        doors[i].z_scale = s.flags->work[4];             /* G.SaveData.Sce_work[0], for attr2 0x2000 */
    }
    h->door_scene(1, n ? doors : NULL, n);
    for (unsigned i = 0; RE_HOST_HAS(h, screen_fade) && i < PE_RE_FADES; i++) {
        int blend;
        uint8_t rgb[3];
        if (pe_re_scd_fade(&s.run, i, &blend, rgb)) h->screen_fade(i, blend, rgb[0], rgb[1], rgb[2]);
        else h->screen_fade(i, -1, 0, 0, 0);
    }
}

static PeReDoorStep scene_step(int f) {
    if (s.mode == MODE_SCENE_IN) {                       /* Set_door after the door: the room fades in */
        play_cues();
        const int k = ++s.in_frame;
        re_host()->room_fade(128 * k / FADE_IN, 0, 1);
        if (k < FADE_IN) return PE_RE_DOOR_RUNNING;
        re_host()->room_fade(128, 0, 0);
        s.frame = -1;                                    /* the cues keep their sounds until done or the next door */
        return PE_RE_DOOR_IDLE;
    }
    if (f > 0) s.flags->work[13] = 0;                    /* Door_move: the next room is up (STAT_DOOR_LOAD clear) */
    int running = 1;
    for (int t = 0; t < DOOR_TICKS && running; t++) {
        running = pe_re_scd_door_tick(s.scene, s.size, s.flags, NULL, &s.run);
        for (unsigned i = 0; i < s.run.door_se_count && i < sizeof s.run.door_se; i++) cue_se(s.run.door_se[i]);
        s.run.door_se_count = 0;
    }
    play_cues();
    re_host()->room_fade(0, 1, 1);
    if (running && f < SCENE_MAX) {
        show_scene();
        return f == 0 ? PE_RE_DOOR_SWAP : PE_RE_DOOR_RUNNING;
    }
    if (running) pe_mod_log("pe_re_play", "door: the scene ran %d frames without ending; cut off", f);
    if (s.run.door_close_sound) cue_se(1);                  /* Door_exit: Snd_se_stad(0x10000), the bank's SE 1 */
    play_cues();
    scene_off();                                         /* Door_exit: black at once (Fade_adjust) */
    s.mode = MODE_SCENE_IN, s.in_frame = 0;
    return f == 0 ? PE_RE_DOOR_SWAP : PE_RE_DOOR_RUNNING;
}

/* The door skipped: the next room goes up at black on the first frame and fades in. */
static PeReDoorStep skip_step(int f) {
    if (f == 0) {
        re_host()->room_fade(0, 1, 1);
        return PE_RE_DOOR_SWAP;
    }
    if (f < FADE_IN) {
        re_host()->room_fade(128 * f / FADE_IN, 0, 1);
        return PE_RE_DOOR_RUNNING;
    }
    pe_re_door_cancel();
    return PE_RE_DOOR_IDLE;
}

PeReDoorStep pe_re_door_step(void) {
    if (s.frame < 0) return PE_RE_DOOR_IDLE;
    const int f = s.frame++;
    return s.mode == MODE_SKIP ? skip_step(f) : s.mode == MODE_FADE ? fallback_step(f) : scene_step(f);
}

int pe_re_door_busy(void) { return s.frame >= 0; }

int pe_re_door_scene_playing(void) { return s.frame >= 0 && s.mode == MODE_SCENE; }

void pe_re_door_cancel(void) {
    const int had_scene = s.logic != NULL;
    s.frame = -1;
    if (had_scene) scene_off();
    s.mode = MODE_FADE;
    release();
    re_host()->room_fade(128, 0, 0);
}
