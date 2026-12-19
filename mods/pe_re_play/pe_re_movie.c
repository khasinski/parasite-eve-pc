/* RE2's movie rules. See pe_re_movie.h. Follows MOVIE.C in what it does (read for behaviour,
 * written here independently). */
#include "pe_re_movie.h"

static void mark_skipped(PeReMovieState *m) { m->attr = (m->attr & ~(unsigned)PE_RE_MOVIE_ENDS_WHITE) | PE_RE_MOVIE_ENDS_BLACK; }

int pe_re_movie_begin(PeReMovieState *m, unsigned attr, unsigned cancel) {
    const int skip = (attr & PE_RE_MOVIE_CHAIN) && m->eom == 2;
    m->attr = attr, m->cancel = cancel, m->frame = 0;
    m->eom = skip ? 1 : 0;
    if (skip) mark_skipped(m);
    return skip;
}

int pe_re_movie_frame(PeReMovieState *m, int pressed) {
    if (m->eom) return 0;
    m->frame++;
    if (!pressed || !m->cancel || (!(m->attr & PE_RE_MOVIE_CHAIN) && m->frame < PE_RE_MOVIE_SKIP_FRAMES)) return 0;
    m->eom = 2;
    mark_skipped(m);
    return 1;
}

void pe_re_movie_ended(PeReMovieState *m) {
    if (!m->eom) m->eom = 1;
}

int pe_re_movie_leaves_black(const PeReMovieState *m) {
    return (m->attr & PE_RE_MOVIE_ENDS_BLACK) && !(m->attr & PE_RE_MOVIE_PICTURE_BACK);
}

int pe_re_movie_restores_picture(const PeReMovieState *m) {
    return (m->attr & PE_RE_MOVIE_PICTURE_BACK) != 0;
}
