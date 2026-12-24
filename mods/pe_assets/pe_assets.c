/* Catalog preview service. Source parsing stays on the import worker. */
#include <SDL3/SDL.h>
#include <psyz/audio.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pe_imp.h"
#include "pe_imp_seq.h"
#include "pe_imp_xa.h"
#include "pe_imp_akao.h"
#include "pe_mod_host.h"
#include "pe_services.h"

#define MOD_ID "pe_assets"
#define SLOTS 8                                  /* previews, and the records a mod holds */

typedef struct {
    char id[PE_IMP_ID_MAX];
    uint32_t type;
    void *data;
    void *bank;                                      /* an AKAO song's instrument bank */
    SDL_Thread *worker;
    SDL_AtomicInt result;
    unsigned refs;
    PeAssetHandle handle;
} Clip;

static Clip s_clips[SLOTS];
static PeAssetHandle s_next;
static SDL_AudioStream *s_preview;
static SDL_AudioStream *s_music;                 /* the playing song's stream */
static PeImpSeqPlayer *s_player;                 /* used only by s_music's callback once started */
static PeImpXaPlayer *s_xa;                       /* or this, for a streamed song */
static PeImpAkaoPlayer *s_akao;                   /* or this, for a Square sequence */
static SDL_AtomicInt s_music_done;
static unsigned s_rate;
static char s_store[PE_IMP_PATH_MAX];

static void reap(void)
{
    for (unsigned i = 0; i < SLOTS; ++i) {
        Clip *clip = &s_clips[i];
        if (clip->worker && SDL_GetAtomicInt(&clip->result)) {
            SDL_WaitThread(clip->worker, NULL);
            clip->worker = NULL;
        }
        if (!clip->refs && !clip->worker && clip->handle) {
            free(clip->data);
            free(clip->bank);
            memset(clip, 0, sizeof *clip);
        }
    }
}

static Clip *lookup(PeAssetHandle handle)
{
    if (!handle) return NULL;
    for (unsigned i = 0; i < SLOTS; ++i)
        if (s_clips[i].handle == handle && s_clips[i].refs) return &s_clips[i];
    return NULL;
}

static int load_clip(void *arg)
{
    Clip *clip = arg;
    int rc;
    if (clip->type == PE_IMP_SONG) {
        PeImpSong *song;
        rc = pe_imp_catalog_song(s_store, clip->id, &song, NULL, 0);
        clip->data = song;
        if (!rc && song->format == PE_IMP_SONG_AKAO) {   /* and its bank: "<game>:" + the ID in its header */
            char bank[PE_IMP_ID_MAX];
            const char *colon = strchr(clip->id, ':');
            PeImpSong *b = NULL;
            int g = colon ? (int)(colon - clip->id) : 0;
            snprintf(bank, sizeof bank, "%.*s:%.72s", g, clip->id, (const char *)song->payload + 8);
            rc = pe_imp_catalog_song(s_store, bank, &b, NULL, 0);
            if (!rc && b->format != PE_IMP_SONG_AKAO_BANK) rc = -1;
            clip->bank = b;
        }
    } else if (clip->type == PE_IMP_RECORD) {
        PeImpRecord *record;
        rc = pe_imp_catalog_record(s_store, clip->id, NULL, &record, NULL, 0);
        clip->data = record;
    } else {
        PeImpSound *sound;
        rc = pe_imp_catalog_sound(s_store, clip->id, &sound, NULL, 0);
        clip->data = sound;
    }
    SDL_SetAtomicInt(&clip->result, rc ? -1 : 1);
    return 0;
}

static PeAssetHandle acquire(const char *id, uint32_t type)
{
    if (!pe_mod_active(MOD_ID) || !id || !*id || strlen(id) >= PE_IMP_ID_MAX) return 0;
    reap();
    Clip *empty = NULL;
    for (unsigned i = 0; i < SLOTS; ++i) {
        Clip *clip = &s_clips[i];
        if (clip->handle && clip->type == type && !strcmp(clip->id, id)) {
            if (clip->refs == UINT32_MAX) return 0;
            ++clip->refs;
            return clip->handle;
        }
        if (!clip->handle && !empty) empty = clip;
    }
    if (!empty) return 0;
    snprintf(empty->id, sizeof empty->id, "%s", id);
    if (!++s_next) ++s_next;
    empty->handle = s_next;
    empty->refs = 1;
    empty->type = type;
    empty->worker = SDL_CreateThread(load_clip, "pe_asset_clip", empty);
    if (!empty->worker) {
        memset(empty, 0, sizeof *empty);
        return 0;
    }
    return empty->handle;
}

static PeAssetHandle acquire_sound(const char *id) { return acquire(id, PE_IMP_SOUND); }
static PeAssetHandle acquire_song(const char *id) { return acquire(id, PE_IMP_SONG); }
static PeAssetHandle acquire_record(const char *id) { return acquire(id, PE_IMP_RECORD); }

static int status(PeAssetHandle handle)
{
    if (!pe_mod_active(MOD_ID)) return -1;
    reap();
    Clip *clip = lookup(handle);
    return clip ? SDL_GetAtomicInt(&clip->result) : -1;
}

static void release(PeAssetHandle handle)
{
    Clip *clip = lookup(handle);
    if (clip) --clip->refs;
    reap();
}

static int list_assets(const char *game, const char *type, unsigned offset,
                       PeAssetInfo *out, unsigned capacity)
{
    if (!pe_mod_active(MOD_ID) || !game || !*game || strlen(game) > 15 ||
        strlen(game) != strspn(game, "abcdefghijklmnopqrstuvwxyz0123456789-_") ||
        !out || !capacity || capacity > 256)
        return -1;
    PeImpAsset *assets;
    int count = pe_imp_catalog_assets(s_store, game, &assets);
    unsigned written = 0;
    for (int i = 0; i < count && written < capacity; ++i) {
        if (strcmp(assets[i].type, type)) continue;
        const char *colon = strchr(assets[i].id, ':');
        if (colon && !strncmp(colon + 1, "bank/", 5)) continue;   /* instrument banks aren't music */
        if (offset) { --offset; continue; }
        PeAssetInfo *info = &out[written++];
        snprintf(info->id, sizeof info->id, "%s", assets[i].id);
        snprintf(info->name, sizeof info->name, "%s", assets[i].name);
        snprintf(info->tags, sizeof info->tags, "%s", assets[i].tags);
    }
    free(assets);
    return count < 0 ? -1 : (int)written;
}

static int list_sounds(const char *game, unsigned offset, PeAssetInfo *out, unsigned capacity)
{
    return list_assets(game, "Sound", offset, out, capacity);
}

static int list_songs(const char *game, unsigned offset, PeAssetInfo *out, unsigned capacity)
{
    return list_assets(game, "Song", offset, out, capacity);
}

static int song_view(PeAssetHandle handle, PeSongView *out)
{
    if (!out) return -1;
    memset(out, 0, sizeof *out);
    int ready = status(handle);
    if (ready != 1) return ready;
    const Clip *clip = lookup(handle);
    if (clip->type != PE_IMP_SONG) return -1;
    const PeImpSong *song = clip->data;
    if (song->format == PE_IMP_SONG_AKAO) {
        const PeImpSong *bank = clip->bank;
        const uint8_t *bh = bank->payload;
        *out = (PeSongView){.format = PE_SONG_AKAO, .sequence = {song->payload + 80, NULL},
                            .sequence_size = {song->seq_size[0] - 80, 0}, .instruments = bh + 16,
                            .samples = bh + 16 + bank->instrument_size, .instrument_size = bank->instrument_size,
                            .sample_size = bank->sample_size,
                            .sample_base = (uint32_t)bh[4] | (uint32_t)bh[5] << 8 | (uint32_t)bh[6] << 16 | (uint32_t)bh[7] << 24};
        return 1;
    }
    if (song->format == PE_IMP_SONG_PSX_XA) {
        *out = (PeSongView){.format = PE_SONG_PSX_XA, .sequence = {song->payload, NULL},
                            .sequence_size = {song->seq_size[0], 0}, .samples = song->payload + song->seq_size[0],
                            .sample_size = song->sample_size};
        return 1;
    }
    const uint8_t *secondary = song->payload + song->seq_size[0];
    const uint8_t *instruments = secondary + song->seq_size[1];
    *out = (PeSongView){
        .format = PE_SONG_PSX_SEQ_VAB,
        .sequence = {song->payload, song->seq_size[1] ? secondary : NULL},
        .sequence_size = {song->seq_size[0], song->seq_size[1]},
        .instruments = instruments, .samples = instruments + song->instrument_size,
        .instrument_size = song->instrument_size, .sample_size = song->sample_size
    };
    return 1;
}

static int record_view(PeAssetHandle handle, PeRecordView *out)
{
    int ready = status(handle);
    if (ready != 1) return ready;
    const Clip *clip = lookup(handle);
    if (clip->type != PE_IMP_RECORD) return -1;
    const PeImpRecord *record = clip->data;
    *out = (PeRecordView){record->schema, record->version, record->size, record->bytes};
    return 1;
}

static int preview_clip(PeAssetHandle handle)
{
    int ready = status(handle);
    if (ready != 1) return ready;
    const Clip *clip = lookup(handle);
    if (clip->type != PE_IMP_SOUND) return -1;
    const PeImpSound *sound = clip->data;
    if (!s_preview || sound->rate != s_rate) {
        SDL_DestroyAudioStream(s_preview);
        SDL_AudioSpec spec = {.format = SDL_AUDIO_S16, .channels = 1, .freq = (int)sound->rate};
        s_preview = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
        if (!s_preview) return -1;
        s_rate = sound->rate;
    }
    if (!SDL_ClearAudioStream(s_preview) ||
        !SDL_SetAudioStreamGain(s_preview, (float)Psyz_AudioGetOutputVolume() / 100.0f) ||
        !SDL_PutAudioStreamData(s_preview, sound->pcm, (int)(sound->frames * sizeof *sound->pcm)) ||
        !SDL_FlushAudioStream(s_preview) || !SDL_ResumeAudioStreamDevice(s_preview)) return -1;
    return 1;
}

/* SDL asks for more of the song: render it on the audio thread */
static void SDLCALL feed_song(void *user, SDL_AudioStream *stream, int additional, int total)
{
    (void)user, (void)total;
    int16_t buf[2 * 1024];
    int frames = additional / 4 + 1;
    while (frames > 0) {
        uint32_t want = frames > 1024 ? 1024 : (uint32_t)frames;
        uint32_t got = s_xa ? pe_imp_xa_render(s_xa, buf, want)
                     : s_akao ? pe_imp_akao_render(s_akao, buf, want) : pe_imp_seq_render(s_player, buf, want);
        if (got) SDL_PutAudioStreamData(stream, buf, (int)(got * 4));
        if (got < want) { SDL_SetAtomicInt(&s_music_done, 1); break; }
        frames -= (int)got;
    }
}

static void stop_song(void)
{
    if (s_music && SDL_WasInit(SDL_INIT_AUDIO)) SDL_DestroyAudioStream(s_music);   /* waits for the callback */
    s_music = NULL;
    pe_imp_seq_close(s_player);
    pe_imp_xa_close(s_xa);
    pe_imp_akao_close(s_akao);
    s_player = NULL, s_xa = NULL, s_akao = NULL;
}

static int play_song(PeAssetHandle handle)
{
    PeSongView view;
    int ready = song_view(handle, &view);
    if (ready != 1) return ready;
    stop_song();
    char why[160] = "";
    if (view.format == PE_SONG_PSX_XA)
        s_xa = pe_imp_xa_open(view.sequence[0], view.sequence_size[0], view.samples, view.sample_size, 0, why, sizeof why);
    else if (view.format == PE_SONG_AKAO)
        s_akao = pe_imp_akao_open(view.sequence[0], view.sequence_size[0], view.instruments, view.instrument_size,
                                  view.samples, view.sample_size, view.sample_base, 0, why, sizeof why);
    else
        s_player = pe_imp_seq_open(view.sequence[0], view.sequence_size[0], view.instruments, view.instrument_size,
                                   view.samples, view.sample_size, 0, why, sizeof why);
    if (!s_player && !s_xa && !s_akao) {
        pe_mod_log(MOD_ID, "song %s not played: %s", lookup(handle)->id, why);
        return -1;
    }
    SDL_SetAtomicInt(&s_music_done, 0);
    SDL_AudioSpec spec = {.format = SDL_AUDIO_S16, .channels = 2, .freq = PE_IMP_SEQ_RATE};   /* both players: 44.1 kHz stereo */
    s_music = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, feed_song, NULL);
    if (!s_music || !SDL_SetAudioStreamGain(s_music, (float)Psyz_AudioGetOutputVolume() / 100.0f) ||
        !SDL_ResumeAudioStreamDevice(s_music)) {
        stop_song();
        return -1;
    }
    return 1;
}

static int song_playing(void)
{
    if (s_music && SDL_GetAtomicInt(&s_music_done) && !SDL_GetAudioStreamQueued(s_music)) stop_song();
    return s_music != NULL;
}

static const PeAssetsApi k_assets = {
    sizeof(PeAssetsApi), list_sounds, acquire_sound, status, release,
    list_songs, acquire_song, song_view, acquire_record, record_view
};
/* ---- effects: a few voices, each its own stream on the default device (SDL mixes them) ---- */
#define VOICES 6
static struct { SDL_AudioStream *stream; uint32_t rate, started; } s_voice[VOICES];
static uint32_t s_effects;

static int play_effect(const int16_t *pcm, uint32_t frames, uint32_t rate, float volume)
{
    if (!pcm || !frames || rate < 8000 || rate > 48000 || frames > rate * 10) return -1;
    int v = 0;
    for (int i = 0; i < VOICES; ++i) {               /* a free voice, else the one started first */
        if (!s_voice[i].stream || !SDL_GetAudioStreamQueued(s_voice[i].stream)) { v = i; break; }
        if (s_voice[i].started < s_voice[v].started) v = i;
    }
    if (s_voice[v].stream && s_voice[v].rate != rate) {
        SDL_DestroyAudioStream(s_voice[v].stream);
        s_voice[v].stream = NULL;
    }
    if (!s_voice[v].stream) {
        SDL_AudioSpec spec = {.format = SDL_AUDIO_S16, .channels = 1, .freq = (int)rate};
        if (!(s_voice[v].stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL))) return -1;
        s_voice[v].rate = rate;
    }
    if (volume < 0) volume = 0;
    if (volume > 1) volume = 1;
    s_voice[v].started = ++s_effects;
    if (!SDL_ClearAudioStream(s_voice[v].stream) ||
        !SDL_SetAudioStreamGain(s_voice[v].stream, volume * (float)Psyz_AudioGetOutputVolume() / 100.0f) ||
        !SDL_PutAudioStreamData(s_voice[v].stream, pcm, (int)(frames * sizeof *pcm)) ||
        !SDL_FlushAudioStream(s_voice[v].stream) || !SDL_ResumeAudioStreamDevice(s_voice[v].stream)) return -1;
    return 1;
}

static void stop_effects(void)
{
    for (int i = 0; i < VOICES; ++i) {
        if (s_voice[i].stream && SDL_WasInit(SDL_INIT_AUDIO)) SDL_DestroyAudioStream(s_voice[i].stream);
        s_voice[i].stream = NULL;
    }
}

static const PeAudioApi k_audio = {sizeof(PeAudioApi), preview_clip, play_song, stop_song, song_playing,
                                   play_effect, stop_effects};

static int init(void)
{
    if (pe_mod_path(s_store, sizeof s_store, "import/store")) return 1;
    return pe_service_publish("assets", 1, &k_assets, MOD_ID) ||
           pe_service_publish("audio", 1, &k_audio, MOD_ID);
}

static void shutdown(void)
{
    stop_song();
    stop_effects();
    /* SDL also destroys all audio streams when the audio subsystem quits. */
    if (s_preview && SDL_WasInit(SDL_INIT_AUDIO))
        SDL_DestroyAudioStream(s_preview);
    s_preview = NULL;
    for (unsigned i = 0; i < SLOTS; ++i) {
        if (s_clips[i].worker) SDL_WaitThread(s_clips[i].worker, NULL);
        free(s_clips[i].data);
        free(s_clips[i].bank);
    }
    memset(s_clips, 0, sizeof s_clips);
}

const PeMod pe_mod_pe_assets = {MOD_ID, "Imported asset services", "0.1", NULL, init, shutdown};
