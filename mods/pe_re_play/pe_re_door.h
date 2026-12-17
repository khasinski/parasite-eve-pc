#ifndef PE_RE_DOOR_H
#define PE_RE_DOOR_H
/* Going through a door.
 *
 * RE2 as the game plays it (bio2-ds GAME.C Set_door and DOOR.C, read for what they do): the room goes to
 * black and the door file's own scene plays in its place while the next room loads underneath. The scene
 * is the door file's script (DoorScene SCN0), run on the room script interpreter as tasks 10-13
 * (pe_re_scd_door_start / pe_re_scd_door_tick) at the game's 60 frames a second. Its Door_model_set places
 * the door file's own models (the importer's "doormodel/<nn>", one part per model number), its moves and
 * turns open them, and its Se_on plays the file's sounds. The host draws them from the door's fixed camera
 * (ReHost.door_scene). DSce_work (work 12-15) holds what Door_init gives the script: Door_type & 0x7F, 1
 * until the next room is up, Door_type & 0x80, Dtex_type. When task 10 ends, Door_exit: black at once, the
 * closing sound when a model asked for it (attr2 0x800), then the next room fades in.
 *
 * The fallback, for another game, a door with no scene (Door_type 6, DOOR_NONE, or none imported) or a host
 * without door_scene: the room fades to black, the door's first two sounds play over a beat of black while
 * the next room goes up, and it fades in.
 *
 * Sounds: the door file's bank is the importer's sound/door<nn>, its waves numbered from 1. Se_on names a
 * sound by its number in the bank's EDT table (SND.C Snd_se_stad), and the closing sound is SE 1. The PS1
 * file starts with that table (DOOR.H DOOR_SND_HEAD); the PC's keeps 16 bytes there (the importer's EDT0),
 * read the same way: entry, program, tones, waves from the VAB header. Where a door has no EDT0 (imported
 * before it was kept) or its entry names no wave, sound n falls back to wave n + 1. The PC layout is read
 * from the PS1 code, not yet checked against the disc; listed in tools/re2_command_status.tsv. */
#include "pe_imp_logic.h"
#include "pe_re_scd.h"

typedef enum { PE_RE_DOOR_IDLE, PE_RE_DOOR_RUNNING, PE_RE_DOOR_SWAP } PeReDoorStep;

/* `store` is the catalog's root (NULL: the fallback only), `flags` the game's (the door's script reads
 * and writes them, as in the game). */
void pe_re_door_begin(const char *game, const char *store, const PeImpDoor *door, PeReFlags *flags);
/* Once a frame (30 a second) while busy: PE_RE_DOOR_SWAP once, at black (show the next room now); RUNNING
 * otherwise; IDLE when done. Drives the stage's fade (room_fade) and the door scene (door_scene). */
PeReDoorStep pe_re_door_step(void);
int pe_re_door_busy(void);
int pe_re_door_scene_playing(void);      /* the door file's scene is up (not the fallback) */
void pe_re_door_cancel(void);
/* The player's door skip (not RE2's): on, a door is a cut to black and the next room's fade in, with no
 * scene and no sounds. Off by default; takes effect at the next door. */
void pe_re_door_skip(int on);            /* drop it at once: no fade, sounds released, the scene gone */
/* The waves SE `se` of a door file's bank plays (see Sounds above); the n + 1 fallback when `l` has no
 * table that names one. */
unsigned pe_re_door_se_waves(const PeImpRoomLogic *l, unsigned se, uint8_t out[8]);

/* The door file's scene and model ids in the store, "re2:door/0a" and "re2:doormodel/0a" for Dtex_type
 * 10. 55 and up reuse DOOR00, as the door sounds do. */
void pe_re_door_scene_id(const char *game, const PeImpDoor *d, char *out, size_t n);
void pe_re_door_model_id(const char *game, const PeImpDoor *d, char *out, size_t n);

#endif
