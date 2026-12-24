#ifndef PE_SPEED_H
#define PE_SPEED_H

/* Game speed for mods: a mod asks for the game to run faster while something is going on.
 *
 * Only the pacing changes (Psyz_VideoSetSpeed): every game frame still runs, one by one, so scripts,
 * actors and timers do exactly what they do at normal speed.
 *
 *   static int s_speed;
 *   s_speed = pe_speed_open("my feature");                 in the mod's init
 *   pe_speed_want(s_speed, busy ? 4 : 1);                  every field frame (PE_HOOK_FRAME)
 *
 * A request holds only while it is renewed: one that isn't asked again in a field frame ends with
 * the next, and all of them end with the scene. So a mod that stops (turned off, or standing aside for another)
 * can't leave the game running fast. The highest speed wins, the player's own Fast forward included.
 * While a mod's request runs, a label on the game's picture says so (pe_speed_label.c). */

/* From a mod's init. The request's id, or -1 (no name, or no room left). */
int pe_speed_open(const char *name);
/* Ask for `factor` times normal speed for this field frame; 0 or 1 ends the request now. Factors past
 * the most the host can do are cut to it. */
void pe_speed_want(int id, unsigned factor);
/* The highest speed asked for now; 1 when none is. */
unsigned pe_speed_wanted(void);

/* The label for `speed`; 1 takes it away. Called by pe_speed.c. */
void pe_speed_label(unsigned speed);

/* ---- the game host's side (src/main/boot/main.c, the Mods panel) ---- */
/* `changed` runs when pe_speed_wanted() changes. Without a host bound here requests are kept but do nothing. */
void pe_speed_bind(void (*changed)(void), unsigned most);
/* Ends every request without calling `changed`: a modal panel opens, or focus was lost. A mod that
 * still wants one asks again on the next field frame. */
void pe_speed_clear(void);

#endif
