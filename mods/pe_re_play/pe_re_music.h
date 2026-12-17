#ifndef PE_RE_MUSIC_H
#define PE_RE_MUSIC_H

#include "pe_re_session.h"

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
void pe_re_music_results(void);
void pe_re_music_suspend(void);
void pe_re_music_stop(void);

#endif
