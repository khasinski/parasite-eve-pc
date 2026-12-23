#ifndef PE_RE_STORY_H
#define PE_RE_STORY_H
/* Story packs (docs/RE_STORY_PACKS.md): text files that change who is in an imported game and what they
 * say. This holds the packs' rules and answers four questions, each asked where the game's own data is
 * read: what a message says, how a voice line plays, whose model a person wears, what a note says. With no answer the
 * original is used, so a missing or wrong pack changes nothing. Host-free: the host reads the files and
 * hands their text over. Names no game: people, rooms and voices are named by the pack's `game`. */
#include <stddef.h>
#include <stdint.h>

#include "pe_imp.h"
#include "pe_re_session.h"

/* Where a pack is wrong, or loses to another: said once each while loading. */
typedef void (*PeReStoryProblem)(void *user, const char *file, int line, const char *what);

/* Loading: begin (forgets every rule), add each file (packs in order: a later one wins), then end, which
 * finds the people and looks the rules name in the import `store`. add: how many rules it took. */
void pe_re_story_begin(void);
int pe_re_story_add(const char *pack, const char *file, const char *text, size_t size, PeReStoryProblem say, void *user);
/* The folder packs are in, for the recordings they name; NULL: none can be used. Before the first add. */
void pe_re_story_folder(const char *path);
void pe_re_story_end(const char *store, PeReStoryProblem say, void *user);
int pe_re_story_rules(void);                       /* how many are in use */
int pe_re_story_pack_rules(const char *pack);      /* and of one pack */
/* After end: what only shows in play otherwise. Messages and voices the game doesn't have, looks that can't be
 * worn (`drawable`: the host's own limits, or NULL). Slower: it opens rooms and models. How many problems. */
int pe_re_story_check(const char *store, int (*drawable)(const PeImpModel *), PeReStoryProblem say, void *user);
/* What a file says of its pack above its first change: "" where it doesn't. */
void pe_re_story_about(const char *text, size_t size, char *name, size_t name_size, char *author, size_t author_size);

/* A name as packs write it: "Ada (NPC)" is ada_npc. */
void pe_re_story_slug(const char *name, char *out, size_t n);
/* The model in the import's `list` a pack calls `name`: an asset ID after its colon, the last part of one, or its
 * name. `group` ("enemy/") keeps to one kind; NULL: people, then the rest. 0 with its ID, or -1. */
int pe_re_story_find_model(const PeImpAsset *list, int n, const char *name, const char *group, char *out);
int *pe_re_story_switch(void);                     /* the menu's on/off; on at first */
/* Changes whenever an answer may: what was built from an older one is built again. */
unsigned pe_re_story_version(void);

/* Message `index` of the session's room: 0 with a pack's words in out, or -1 (PeReSession.retell). */
int pe_re_story_text(const PeReSession *s, uint32_t index, char *out, size_t n);

typedef struct {
    int mute;                                      /* plays silent, so the scene keeps its time */
    const char *subtitle;                          /* "" for none */
    const char *recording;                         /* a WAV file to play in its place; NULL: none */
} PeReStoryVoice;
/* How voice `id` ("<game>:voice/<player>/<group>/<track>") plays: 0, or -1 as it is. */
int pe_re_story_voice(const char *id, PeReStoryVoice *out);

/* Page `page` (from 0) of the note that is item `item` of the session's game, its lines ending in \n, with
 * how many pages it has now. NULL: its pages are the game's own (PeReMenuHostInfo.note). */
const char *pe_re_story_note(const PeReSession *s, uint16_t item, int page, int *pages);
/* What that note is called: 0, or -1 as the game has it (pe_re_item_renamer). */
int pe_re_story_note_title(const char *game, uint16_t item, char *out, size_t n);

/* The model asset person `id` ("<game>:enemy/em48") wears instead, or NULL. */
const char *pe_re_story_look(const char *id);
/* Can `look` play `person`'s moves? It needs the same bones in the same order. 0, or -1 with why. */
int pe_re_story_fits(const PeImpModel *person, const PeImpModel *look, char *why, size_t n);
/* The two's legs, hips to sole standing straight: not the hips' height at rest, as some people are kept
 * lying down. */
void pe_re_story_legs(const PeImpModel *person, const PeImpModel *look, int32_t *own, int32_t *worn);
/* `moves` made for legs `from` long, played on legs `to` long: the hips go up or down to keep the feet on
 * the floor. */
void pe_re_story_fit_moves(PeImpAnimation *moves, int32_t from, int32_t to);

/* A subtitle: up while its voice plays, and long enough to read when that is short. */
void pe_re_caption_start(PeReCaption *c, const char *text);
void pe_re_caption_tick(PeReCaption *c, int voice_busy);   /* once a frame */

#endif
