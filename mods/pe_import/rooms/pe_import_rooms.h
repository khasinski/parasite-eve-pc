#ifndef PE_IMPORT_ROOMS_H
#define PE_IMPORT_ROOMS_H
/* F1 > Import > Rooms (pe_import_rooms.c), built with PE_IMPORT_WORLD only: pe_import.c guards every call
 * with PE_IMPORT_WORLD. */
#include <SDL3/SDL.h>

/* The store folder, the page's job state (0 idle), how to open a folder, and the page's own
 * catalog refresh, which notes each game with rooms. 1 if the rooms folder can't be had. */
int pe_import_rooms_init(const char *store, SDL_AtomicInt *state, void (*open_path)(const char *dir),
                         void (*listed)(void));
void pe_import_rooms_reset(void);                      /* the catalog is being listed again */
void pe_import_rooms_note_game(const char *game);       /* a game with room backgrounds */
void pe_import_rooms_register_page(void);

#endif
