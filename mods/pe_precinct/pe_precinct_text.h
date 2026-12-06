/* Self-contained native PE1 dialogue textbox helper for pe_precinct examine lines
 * and Tactical Training Unit messages (zero coupling to pe_phone). */
#ifndef PE_PRECINCT_TEXT_H
#define PE_PRECINCT_TEXT_H

/* Show an English/ASCII examine line in a centered native PE1 dialogue window.
 * Locks field movement until dismissed with Cross/Circle. Returns 1 if opened. */
int pe_precinct_text_show(const char *text);

/* Returns 1 while a pe_precinct dialogue box is open. */
int pe_precinct_text_open(void);

/* Poll pad input each frame to dismiss the open box cleanly. Returns 1 if active/consumed. */
int pe_precinct_text_tick(unsigned pad_pressed);

/* Force-close the box (e.g. on room change or save load). */
void pe_precinct_text_close(void);

#endif
