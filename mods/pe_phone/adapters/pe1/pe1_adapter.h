#ifndef PE_PHONE_PE1_ADAPTER_H
#define PE_PHONE_PE1_ADAPTER_H

#include "../../pe_phone.h"

/* PE1 text codec (pe1_text.c): pure, also linked by unit tests. */
void pe1_text_register(void);

/* PE1 spotter (pe1_spot.c) */
void pe1_spot_here(PePhoneSpot *out);
void pe1_spot_register(const char *mod_id);
void pe1_spot_tick(int settled);
int pe1_spot_ready(PePhoneSpot *out);
void pe1_spot_clear(void);
void pe1_spot_quiet(int on);
void pe1_spot_inject(void);
void pe1_spot_status(char *out, unsigned size);

/* PE1 box, lock, pad, font (pe1_box.c) */
int pe1_font_ready(void);
int pe1_font_advance(uint8_t glyph);
int pe1_encode_active(uint8_t *out, int cap, const char *utf8);
int pe1_box_show(const uint8_t *text, int style, int lines, int width);
int pe1_box_show_question(const char *prompt, const char *no_label, const char *yes_label);
int pe1_box_question_open(void);
int pe1_box_open(void);
int pe1_box_any(void);
int pe1_box_choice(void);
void pe1_box_close(void);
void pe1_box_forget(void);
void pe1_lock(void);
void pe1_unlock(void);
void pe1_pad_take(void);
uint32_t pe1_pad_pressed(void);
void pe1_pad_give(int cursor);

/* PE1 phone sounds (pe1_sound.c) */
int pe1_sound_base(int room);
void pe1_sound_play(int cue, int room, int on_phone);
void pe1_sound_tick(void);
void pe1_sound_stop(void);

/* PE1 Aya phone-holding pose (pe1_hold.c) */
void pe1_hold_register(const char *mod_id);
int pe1_hold_begin(void);
int pe1_hold_active(void);
void pe1_hold_release(void);
int pe1_hold_pose(int room);
void pe1_hold_tick(void);
void pe1_hold_forget(void);

/* PE1 built-in game-state conditions (pe1_cond.c) */
int pe1_builtin_condition(const char *name, int *holds, int *known);

#endif
