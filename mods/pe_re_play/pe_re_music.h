#ifndef PE_RE_MUSIC_H
#define PE_RE_MUSIC_H

#include <stdint.h>

#include "pe_re_session.h"

/* A game's room music, as RE-Play's music player plays it (listed in its game pack). A room's cue word is
 * the form RE-Play's player reads (RE2's sound banks): the low byte the main bank, the high byte the two
 * sequence sub bank, 0xff for none. */
typedef struct PeReMusicRules {
    /* which of the game's tables plays now (a change picks the room's song again); NULL: always 0 */
    unsigned (*scenario)(const PeReSession *s);
    /* the cue of a room (pe_re_session_music_room) in a table, or 0xffff for none */
    uint16_t (*room_cue)(unsigned scenario, unsigned room);
    /* the song after the ending's results, without the game's prefix ("music/main2a"), or NULL */
    const char *results_song;
} PeReMusicRules;

void pe_re_music_update(PeReSession *session);
void pe_re_music_title(const char *song_id);
void pe_re_music_title_silent(void);
void pe_re_music_title_gain(float gain);
void pe_re_music_sfx(const char *sound_id);
/* The option screen's BGM and SE volumes, 0-100 each (100: full, as RE2 starts). */
void pe_re_music_set_volumes(int bgm, int se);
void pe_re_music_volumes(int *bgm, int *se);
/* An effect's gain at the SE volume. */
float pe_re_music_se_gain(float gain);
void pe_re_music_results(const PeReSession *session);
void pe_re_music_suspend(void);
void pe_re_music_stop(void);

#endif
