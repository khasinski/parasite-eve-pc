/* The scripted run through an RE-Play game (tests/pe_re_route_test.c), game by game. The run itself
 * is game-neutral: it walks rooms, takes doors, picks up and uses items, saves and fights through the
 * play session (mods/pe_re_play) and the import store's RoomLogic records. What only one game knows
 * (which disc, how its runs start, which of its items lead on, how its scripts ask questions or wait
 * for the player, what ends it) comes from that game's entry here.
 *
 * Adding a game: one file filling a PeReRouteGame (tests/pe_re_route_re2.c is the first), listed in
 * pe_re_route_games below. Every hook may be NULL unless it says otherwise; a NULL hook means the
 * game has nothing of that kind. */
#ifndef PE_RE_ROUTE_GAME_H
#define PE_RE_ROUTE_GAME_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "pe_re_session.h"

#define PE_RE_ROUTE_GROUPS 8

typedef struct PeReRouteGame {
    const char *game;            /* the session's game id ("re2"): required */
    const char *title;           /* for the report ("RE2") */
    const char *disc_env;        /* the variable naming the player's disc: required */

    /* Its readers and names registered, then the disc scanned into `store`. 0 when it worked. Required. */
    int (*import)(const char *store, const char *disc, char *why, size_t n);
    /* The player (character) the disc plays first, or the one the environment asks for. */
    unsigned (*player)(const char *store, const PeReGame *g);
    /* The run started as the environment asks (another scenario, a side game). 0 when it worked.
     * NULL: pe_re_session_start. */
    int (*start)(PeReSession *s, const char *store, const PeReGame *g, unsigned player, char *why, size_t n);
    /* Who and which scenario is playing, for the report ("Leon A"). */
    void (*describe)(const PeReSession *s, unsigned player, char *out, size_t n);
    /* Story flag groups (pe_re_flag): a bit set in one for the first time counts as progress. */
    int progress_groups[PE_RE_ROUTE_GROUPS], nprogress_groups;
    /* Its ending has started: the run is over. */
    int (*ended)(const PeReSession *s);
    /* A script's question answered: no = 1 for No. Called the frame it is asked. */
    void (*answer)(PeReSession *s, int no);
    /* A computer zone was handed over here: the item its question wants (fetched from the item box
     * when not held), or -1. */
    int (*computer_item)(const PeReSession *s);
    /* The word a computer zone asks for (the one its notes in the game give), or NULL. */
    const char *(*computer_word)(const PeReSession *s);
    /* The item a save uses up (an ink ribbon), 0 for none. */
    unsigned save_item;
    /* Is `item` worth a pocket slot on the way (keys, story items)? The save item is handled apart. */
    int (*leads_on)(unsigned item);
    /* A run that keeps no item box and makes no saves (a side game). */
    int (*no_saves)(const PeReSession *s);
    /* Script bytes `m` (`left` of them): a check that holds the script until the player stands past a
     * line, not met at (x, z). 1 then, with *axis (0 x, 1 z) and *want, a place on the far side. */
    int (*waits_for_player)(const uint8_t *m, uint32_t left, double x, double z, int *axis, int *want);
    /* The command an opcode is, for the coverage report ("Sce_em_set"); NULL or "": its number. */
    const char *(*command_name)(unsigned op);
    /* Where things stand when the run is stuck, beyond what every game shows. */
    void (*status)(const PeReSession *s, FILE *log);
    unsigned stages, rooms;      /* room numbers the lookups by item, door or camera search */
} PeReRouteGame;

/* Every game the run knows, NULL-terminated. */
extern const PeReRouteGame *const pe_re_route_games[];
extern const PeReRouteGame pe_re_route_re2;

#endif
