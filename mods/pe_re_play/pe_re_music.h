#ifndef PE_RE_MUSIC_H
#define PE_RE_MUSIC_H

#include "pe_re_session.h"

void pe_re_music_update(PeReSession *session);
void pe_re_music_title(const char *song_id);
void pe_re_music_title_gain(float gain);
void pe_re_music_sfx(const char *sound_id);
void pe_re_music_results(void);
void pe_re_music_suspend(void);
void pe_re_music_stop(void);

#endif
