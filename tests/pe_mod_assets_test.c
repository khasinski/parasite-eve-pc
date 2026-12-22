/* Independent public-service consumer. The Import mod is absent from this executable. */
#include <SDL3/SDL.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pe_mod_host.h"
#include "pe_services.h"
#include "re_field_audio.h"

extern const PeMod pe_mod_pe_assets;
extern int pe_imp_mkdirs(const char *path);

#define STORE "pe-assets-test/import/store"
#define HASH "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"

static const void *s_assets, *s_audio, *s_field_audio;

int pe_mod_path(char *out, size_t n, const char *file)
{
    return snprintf(out, n, "pe-assets-test/%s", file) >= (int)n;
}

int pe_mod_active(const char *owner) { return !strcmp(owner, "pe_assets"); }
void pe_mod_log(const char *mod_id, const char *fmt, ...) { (void)mod_id, (void)fmt; }
void pe_cost_note(int kind, uint32_t n) { (void)kind, (void)n; }

int pe_service_publish(const char *name, int version, const void *api, const char *owner)
{
    assert(version == 1 && pe_mod_active(owner));
    if (!strcmp(name, "assets")) s_assets = api;
    else if (!strcmp(name, "audio")) s_audio = api;
    else if (!strcmp(name, "re_field_audio")) s_field_audio = api;   /* re_field_audio.h: RE rooms' music and voices */
    else return -1;
    return 0;
}

const void *pe_service_get(const char *name, int version)
{
    if (version != 1) return NULL;
    if (!strcmp(name, "assets")) return s_assets;
    if (!strcmp(name, "audio")) return s_audio;
    if (!strcmp(name, "re_field_audio")) return s_field_audio;
    return NULL;
}

static void write_fixture(const char *path, const void *data, size_t size)
{
    FILE *file = fopen(path, "wb");
    assert(file && fwrite(data, 1, size, file) == size);
    assert(!fclose(file));
}

static void put32(unsigned char *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (unsigned char)(v >> 8 * i); }

/* A WAV file of `seconds` / 10 at `rate`, one side or two. */
static void write_wav(const char *path, uint32_t rate, unsigned channels, uint32_t tenths)
{
    const uint32_t bytes = rate / 10 * tenths * channels * 2;
    unsigned char *wav = calloc(1, 44 + bytes);
    assert(wav);
    memcpy(wav, "RIFF", 4), put32(wav + 4, 36 + bytes), memcpy(wav + 8, "WAVEfmt ", 8), put32(wav + 16, 16);
    put32(wav + 20, 1 | channels << 16), put32(wav + 24, rate), put32(wav + 28, rate * channels * 2), put32(wav + 32, channels * 2 | 16 << 16);
    memcpy(wav + 36, "data", 4), put32(wav + 40, bytes);
    write_fixture(path, wav, 44 + bytes);
    free(wav);
}

/* A story pack's recording in the voice slot: it plays as long as it lasts, at any rate, and what can't be played
 * says so at once and leaves what was playing. */
static void test_play_file(void)
{
    const PeFieldAudioApi *field = pe_service_get("re_field_audio", 1);
    assert(field && field->struct_size == sizeof *field && field->play_file);
    write_wav("pe-assets-test/mono.wav", 11025, 1, 4);
    write_wav("pe-assets-test/stereo.wav", 48000, 2, 3);
    write_wav("pe-assets-test/long.wav", 8000, 1, 10 * PE_FIELD_FILE_SECONDS);
    write_fixture("pe-assets-test/broken.wav", "RIFF\x10\0\0\0WAVEfmt ", 16);
    const struct { const char *path; uint64_t least; } k[] = {{"pe-assets-test/mono.wav", 350}, {"pe-assets-test/stereo.wav", 250}};
    for (int i = 0; i < 2; i++) {
        const uint64_t from = SDL_GetTicks();
        assert(field->play_file(PE_FIELD_DIALOGUE, k[i].path, 1.0f) == 1 && field->song_active(PE_FIELD_DIALOGUE));
        while (field->song_active(PE_FIELD_DIALOGUE) && SDL_GetTicks() < from + 5000) SDL_Delay(1);
        const uint64_t took = SDL_GetTicks() - from;
        if (took < k[i].least - 100 || took >= 5000) printf("%s took %d ms\n", k[i].path, (int)took);
        assert(took >= k[i].least - 100 && took < 5000);
    }
    assert(field->play_file(PE_FIELD_DIALOGUE, "pe-assets-test/mono.wav", 0.0f) == 1);
    assert(field->play_file(PE_FIELD_DIALOGUE, "pe-assets-test/long.wav", 1.0f) == -1);
    assert(field->play_file(PE_FIELD_DIALOGUE, "pe-assets-test/broken.wav", 1.0f) == -1);
    assert(field->play_file(PE_FIELD_DIALOGUE, "pe-assets-test/missing.wav", 1.0f) == -1);
    assert(field->play_file(PE_FIELD_DIALOGUE, "pe-assets-test", 1.0f) == -1 && field->play_file(99, k[0].path, 1.0f) == -1);
    assert(field->song_active(PE_FIELD_DIALOGUE));
    field->stop_song(PE_FIELD_DIALOGUE);
    assert(!field->song_active(PE_FIELD_DIALOGUE));
}

int main(void)
{
    assert(SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy"));
    assert(SDL_Init(SDL_INIT_AUDIO));
    assert(!pe_imp_mkdirs(STORE "/sample/" HASH "/0"));
    static const char catalog[] =
        "{\"sample:sound/test\":{\"name\":\"Generated pulse\",\"type\":\"Sound\",\"tags\":\"test\","
        "\"sources\":[{\"sha256\":\"" HASH "\",\"item\":\"0\",\"platform\":\"pc\"}]}}";
    static const unsigned char pcm[] = {'P','C','M','1',0x44,0xac,0,0,4,0,0,0,0,0,0,0x20,0,0xe0,0,0};
    write_fixture(STORE "/sample/catalog.json", catalog, sizeof catalog - 1);
    write_fixture(STORE "/sample/" HASH "/0/sound.bin", pcm, sizeof pcm);

    assert(!pe_mod_pe_assets.init());
    const PeAssetsApi *assets = pe_service_get("assets", 1);
    const PeAudioApi *audio = pe_service_get("audio", 1);
    assert(assets && assets->struct_size >= sizeof *assets && audio && audio->struct_size >= sizeof *audio);
    PeAssetInfo info;
    assert(assets->list_sounds("sample", 0, &info, 1) == 1);
    assert(assets->list_sounds("sample", 1, &info, 1) == 0);
    assert(!strcmp(info.id, "sample:sound/test"));

    PeAssetHandle first = assets->acquire_sound(info.id);
    PeAssetHandle second = assets->acquire_sound(info.id);
    assert(first && first == second);
    assets->release(first);
    uint64_t deadline = SDL_GetTicks() + 2000;
    int rc;
    while ((rc = assets->status(second)) == 0 && SDL_GetTicks() < deadline) SDL_Delay(1);
    assert(rc == 1 && audio->preview_clip(second) == 1);
    assets->release(second);
    assert(assets->status(second) == -1);

    PeAssetHandle missing = assets->acquire_sound("sample:sound/missing");
    assert(missing);
    deadline = SDL_GetTicks() + 2000;
    while ((rc = assets->status(missing)) == 0 && SDL_GetTicks() < deadline) SDL_Delay(1);
    assert(rc == -1 && audio->preview_clip(missing) == -1);
    assets->release(missing);
    test_play_file();
    /* PsyZ's window-close path can tear down SDL before the mod host fallback. */
    SDL_Quit();
    pe_mod_pe_assets.shutdown();
    pe_mod_pe_assets.shutdown();
    return 0;
}
