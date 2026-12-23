#ifndef PE_RE_STORY_LIST_H
#define PE_RE_STORY_LIST_H
/* Everything in an imported Resident Evil game a story pack can name (docs/RE_STORY_PACKS.md, R0), written as a
 * pack writes it: room by room and player by player the people, messages and voice lines, then the notes, then the
 * looks its models can lend. Read-only. It holds the game's own text, so it stays on the player's computer. */
#include <stddef.h>

typedef void (*PeReStoryPrint)(void *user, const char *text);   /* a piece of the list, not always a whole line */

/* The games it knows: k from 0, NULL past the last. */
const char *pe_re_story_list_game(int k);
/* `like`: a person's model asset ("<game>:player/<name>"); only named looks with that body are listed. NULL: every one.
 * `lengths`: each voice line's seconds too (slower: it decodes them). 0, or -1: not imported, or not known. */
int pe_re_story_list(const char *store, const char *game, const char *like, int lengths, PeReStoryPrint print, void *user);

#endif
