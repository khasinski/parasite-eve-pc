#ifndef PE_RE_MOVIE_H
#define PE_RE_MOVIE_H
/* RE2's movie rules: which movies a press can stop, when, and what the room shows after one
 * (Bio2/prog MOVIE.C Init_movie_work, Movie_main, Movie_end and Movie_exit, read for behaviour,
 * written here independently). PE-free, so it runs in tests.
 *
 * Each Movie_tbl entry has an Attribute and a Cancel word:
 *   Cancel 0      the movie can't be skipped (the A and B endings, R700 and R703)
 *   Attribute 0x02 one of a chain (the opening's second clip): a press skips it at once, and it is
 *                 skipped by itself when the movie before it was skipped
 *   otherwise     a press skips it once 61 movie frames have played, about two seconds
 *   Attribute 0x40 the background is left black when the movie ends (a skip adds 0x40 too)
 *   Attribute 0x08 the room's picture comes back when the movie ends, whatever else is set
 * So after a movie without 0x08 that ends black, the room's picture stays off (Bg_mode 2: a black
 * tile, cut changes don't redraw) until the next door or room load (GAME.C Set_door) puts it back. */

enum {
    PE_RE_MOVIE_CHAIN = 0x02,
    PE_RE_MOVIE_PICTURE_BACK = 0x08,
    PE_RE_MOVIE_ENDS_BLACK = 0x40,
    PE_RE_MOVIE_ENDS_WHITE = 0x80
};

#define PE_RE_MOVIE_SKIP_FRAMES 61u     /* Movie_main: Frame >= 61, at VSync(2) */

typedef struct PeReMovieState {
    unsigned attr;      /* Vm_disp.Attribute for the movie playing */
    unsigned frame;     /* movie frames played (Vm_work.Frame) */
    unsigned cancel;    /* Movie_tbl Cancel: 0 can't be skipped */
    int eom;            /* 0 playing, 1 ended, 2 skipped; kept from one movie to the next */
} PeReMovieState;

/* Init_movie_work. Returns 1 when the movie is skipped before it starts (a chained movie after a
 * skipped one); the movie then ends as a skip would. */
int pe_re_movie_begin(PeReMovieState *m, unsigned attr, unsigned cancel);
/* One movie frame of Movie_main. `pressed` is the skip button this frame. Returns 1 when this
 * press skips the movie. */
int pe_re_movie_frame(PeReMovieState *m, int pressed);
/* The movie played to its last frame (Play_movie's end of movie). */
void pe_re_movie_ended(PeReMovieState *m);
/* After Movie_end and Movie_exit: 1 when the room's picture stays black. */
int pe_re_movie_leaves_black(const PeReMovieState *m);
/* After Movie_end and Movie_exit: 1 when the room's picture is put back (Bg_mode 0), ending any
 * black an earlier movie left. */
int pe_re_movie_restores_picture(const PeReMovieState *m);


/* A game's movies, by the number its scripts and Movie_tbl use (listed in its game pack). */
typedef struct PeReMovie {
    const char *asset, *second_asset;  /* the second player's own cut, if any (RE2's Claire) */
    unsigned start_sector, last_frame, second_last_frame;
    int silent;
    unsigned attr, cancel;             /* Movie_tbl Attribute and Cancel (above) */
} PeReMovie;

typedef struct PeReMovieList {
    const PeReMovie *movies;           /* by number; an entry with no asset isn't there */
    unsigned count;
    const unsigned *opening[2];        /* a new game's movies, scenario A and B, 0-ended; NULL: none */
    unsigned ending[2];                /* the ending's, A and B; 0: none */
} PeReMovieList;

#endif
