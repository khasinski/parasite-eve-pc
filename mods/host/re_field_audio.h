#ifndef RE_FIELD_AUDIO_H
#define RE_FIELD_AUDIO_H

#include "pe_shared_services.h"

#define PE_FIELD_AUDIO_SERVICE "re_field_audio"
#define PE_FIELD_AUDIO_VERSION 1
#define PE_FIELD_FILE_SECONDS 120

enum {
    PE_FIELD_MUSIC_MAIN, PE_FIELD_MUSIC_SUB_FIRST, PE_FIELD_MUSIC_SUB_SECOND,
    PE_FIELD_DIALOGUE, PE_FIELD_AUDIO_SLOTS
};

/* Replaceable output for imported play. Handles come from the assets service.
 * Play callbacks return 1 once started, 0 while the asset is pending, and -1
 * for unavailable audio. The caller may release the handle after either
 * terminal result. Pausing preserves stream positions and leaves native audio
 * running. Each one-shot effect may play alongside the current sequences. */
typedef struct PeFieldAudioApi {
    uint32_t struct_size;
    int (*play_song)(unsigned slot, PeAssetHandle handle, unsigned sequence, unsigned loops);
    void (*stop_song)(unsigned slot);
    void (*pause_songs)(int paused);
    int (*play_clip)(PeAssetHandle handle, float gain);
    int (*song_active)(unsigned slot);
    void (*set_song_gain)(unsigned slot, float gain);
    /* play_clip as a PS1 voice keys it: `left` and `right` the two sides' gains (0 to 1) and `pitch` times
     * the clip's own rate (1 for as stored), as a voice keyed at another note plays its wave faster or
     * slower. Check struct_size before calling. */
    int (*play_clip_voice)(PeAssetHandle handle, float left, float right, float pitch);
    /* play_song from its first sample at `gain` (0: silent, but as long as ever). Check struct_size. */
    int (*play_song_at)(unsigned slot, PeAssetHandle handle, unsigned sequence, unsigned loops, float gain);
    /* A WAV file of any rate, once, in a slot like a song: 1 once started, -1 when it can't be read or is over
     * PE_FIELD_FILE_SECONDS long. Check struct_size. */
    int (*play_file)(unsigned slot, const char *path, float gain);
} PeFieldAudioApi;

#endif
