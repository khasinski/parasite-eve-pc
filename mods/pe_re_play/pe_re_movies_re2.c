/* RE2's movies (pe_re_movie.h), listed in RE2's game pack (pe_re_game_re2.c). */
#include "pe_re_game_re2.h"
#include "pe_re_movie.h"

enum {
    RE2_MOVIE_OPENING_FIRST = 3,
    RE2_MOVIE_B_ENDING = 14,
    RE2_MOVIE_A_OPENING_SECOND = 15,
    RE2_MOVIE_B_OPENING_SECOND = 16,
    RE2_MOVIE_A_ENDING = 17
};

/* OPENING.C selects the second clip by scenario. FILECODE.H maps the clip IDs to each disc. */
static const unsigned s_scenario_a_opening[] = {RE2_MOVIE_OPENING_FIRST, RE2_MOVIE_A_OPENING_SECOND, 0};
static const unsigned s_scenario_b_opening[] = {RE2_MOVIE_OPENING_FIRST, RE2_MOVIE_B_OPENING_SECOND, 0};

/* Entries from Movie_tbl, with its Attribute and Cancel words. The alternate excerpts seek to five
 * sectors per table offset unit. FILECODE.H maps character-specific names. */
static const PeReMovie k_movies[] = {
    [1] = {.asset = "re2:movie/r200", .last_frame = 250, .attr = 0x41, .cancel = 0x09F0},
    [2] = {.asset = "re2:movie/r200", .last_frame = 146, .attr = 0x41, .cancel = 0x09F0},
    [RE2_MOVIE_OPENING_FIRST] = {.asset = "re2:movie/opn1stl", .second_asset = "re2:movie/opn1stc", .attr = 0x41, .cancel = 0x09F0},
    [4] = {.asset = "re2:movie/r10b", .last_frame = 150, .attr = 0x08, .cancel = 0x09F0},
    [5] = {.asset = "re2:movie/r200", .last_frame = 90, .attr = 0x08, .cancel = 0x09F0},
    [6] = {.asset = "re2:movie/r505", .last_frame = 598, .attr = 0x08, .cancel = 0x09F0},
    [7] = {.asset = "re2:movie/r505", .start_sector = 407 * 5, .last_frame = 598, .attr = 0x08, .cancel = 0x09F0},
    [8] = {.asset = "re2:movie/r108l", .second_asset = "re2:movie/r108c", .last_frame = 1326, .attr = 0x08, .cancel = 0x09F0},
    [9] = {.asset = "re2:movie/r109", .last_frame = 676, .attr = 0x08, .cancel = 0x09F0},
    [10] = {.asset = "re2:movie/r204l", .second_asset = "re2:movie/r204c", .last_frame = 500, .attr = 0x08, .cancel = 0x09F0},
    [11] = {.asset = "re2:movie/r409", .second_asset = "re2:movie/r408", .last_frame = 4287, .attr = 0x08, .cancel = 0x09F0},
    [12] = {.asset = "re2:movie/r700l", .second_asset = "re2:movie/r700c", .last_frame = 2125, .second_last_frame = 3043, .attr = 0x41, .cancel = 0},
    [13] = {.asset = "re2:movie/r703l", .second_asset = "re2:movie/r703c", .last_frame = 3115, .second_last_frame = 2345, .attr = 0x0C, .cancel = 0},
    [RE2_MOVIE_B_ENDING] = {.asset = "re2:movie/r704l", .second_asset = "re2:movie/r704c", .last_frame = 9187, .attr = 0x41, .cancel = 0},
    [RE2_MOVIE_A_OPENING_SECOND] = {.asset = "re2:movie/opn2ndl", .second_asset = "re2:movie/opn2ndc", .attr = 0x43, .cancel = 0x09F0},
    [RE2_MOVIE_B_OPENING_SECOND] = {.asset = "re2:movie/opn2ndrl", .second_asset = "re2:movie/opn2ndrc", .attr = 0x43, .cancel = 0x09F0},
    [RE2_MOVIE_A_ENDING] = {.asset = "re2:movie/r704l", .second_asset = "re2:movie/r704c",
                           .start_sector = 4589 * 5, .last_frame = 9247, .silent = 1, .attr = 0x41, .cancel = 0},
};


const PeReMovieList pe_re_movies_re2 = {
    .movies = k_movies,
    .count = sizeof k_movies / sizeof *k_movies,
    .opening = {s_scenario_a_opening, s_scenario_b_opening},
    .ending = {RE2_MOVIE_A_ENDING, RE2_MOVIE_B_ENDING},
};
