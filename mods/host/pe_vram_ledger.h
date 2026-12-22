#ifndef PE_VRAM_LEDGER_H
#define PE_VRAM_LEDGER_H

/* Who holds which part of the game's own texture memory, and what the game itself loaded there.
 * Host-neutral: a host tells it each image the game uploads, when a battle starts and ends, and when
 * a room or a session ends; mods claim the parts they write over (pe_vram_api.h). It never moves
 * anything: it only says when two writers meet, so a clash shows in the log instead of as scrambled
 * pictures, and it keeps the map of what the game loaded in the current battle.
 *
 * Three kinds of clash, each told once:
 *   "over":   the game loaded an image onto a part a mod holds (the mod's picture is gone). Not for
 *             a patch: a mod that edits the game's own image in place expects the game to load it;
 *   "covers": a mod claimed a part where the game loaded an image during this battle (the game's
 *             picture is gone, unless the mod put it back);
 *   "meets":  a mod claimed a part another mod holds (whichever writes last wins). One owner's own
 *             claims may meet.
 * Mods don't include this. */

#include <stdint.h>

#include "pe_tex_types.h"   /* PeTexScope: the same three scopes as the texture service */
#include "pe_vram_api.h"    /* PE_VRAM_HOLD, PE_VRAM_PATCH */

#define PE_VRAM_CLAIMS 16     /* parts held at once */
#define PE_VRAM_MAP 96        /* images the game loaded in one battle, merged where they touch */
#define PE_VRAM_TOLD 64       /* clashes already told, so each is told once */

typedef struct PeVramRect { int x, y, w, h; } PeVramRect;

/* A clash for the log. `game` is the game's image, or for "meets" the other mod's part, and `other` that
 * mod (else NULL); the strings last until the claim is released. */
typedef void (*PeVramTell)(void *user, const char *kind, const PeVramRect *game, const char *owner,
                           const char *tag, const PeVramRect *claim, const char *other);

typedef struct PeVramClaim {
    uint32_t handle;            /* 0: free */
    PeTexScope scope;
    int kind;                   /* PE_VRAM_HOLD or PE_VRAM_PATCH (pe_vram_api.h) */
    PeVramRect at;
    char owner[32], tag[32];
} PeVramClaim;

typedef struct PeVramLedger {
    PeVramClaim claim[PE_VRAM_CLAIMS];
    PeVramRect map[PE_VRAM_MAP];
    uint32_t told[PE_VRAM_TOLD];
    int map_count, told_count, in_battle;
    uint32_t next, uploads, dropped, clashes, patched;   /* patched: game loads onto a patch */
    PeVramTell tell;
    void *user;
} PeVramLedger;

void pe_vram_ledger_init(PeVramLedger *l, PeVramTell tell, void *user);

/* 1 when the two meet (an empty rectangle meets nothing). */
int pe_vram_overlap(const PeVramRect *a, const PeVramRect *b);

/* A mod's claim: its handle, or 0 when the rectangle is empty or off the 1024 x 512 page, or the
 * ledger is full. Owner and tag are copied (cut to fit). */
uint32_t pe_vram_ledger_claim(PeVramLedger *l, const char *owner, const char *tag, PeVramRect at, PeTexScope scope);
/* The same, saying whether the mod holds its own pixels there or patches the game's image in place. */
uint32_t pe_vram_ledger_claim_as(PeVramLedger *l, const char *owner, const char *tag, PeVramRect at, PeTexScope scope,
                                 int kind);
/* 1 while the claim lives: its scope ending releases it without telling its mod. */
int pe_vram_ledger_live(const PeVramLedger *l, uint32_t handle);
void pe_vram_ledger_release(PeVramLedger *l, uint32_t handle);   /* 0 or released: does nothing */

/* The game put an image at `at`: how many live claims it landed on. */
int pe_vram_ledger_game_upload(PeVramLedger *l, PeVramRect at);

/* A battle started: the map starts empty. It ended: battle claims go, the map stays until the next. */
void pe_vram_ledger_battle(PeVramLedger *l, int on);

/* A room or a session ended: its claims go, and those of shorter scopes. */
void pe_vram_ledger_end(PeVramLedger *l, PeTexScope scope);

/* The current (or last) battle's map: merged rectangles, largest area first is not promised. */
int pe_vram_ledger_map(const PeVramLedger *l, const PeVramRect **out);

#endif
