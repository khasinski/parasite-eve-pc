# Run the game-name checker (mods/cmake/CheckGameNames.cmake) on a small tree: tables, comments, strings
# and a game's own files must pass; each way of asking which game it is must be named.
cmake_minimum_required(VERSION 3.16)
set(fixture "${CMAKE_CURRENT_BINARY_DIR}/game-names-guard-fixture")
file(REMOVE_RECURSE "${fixture}")
file(MAKE_DIRECTORY "${fixture}/pe_re_play/hosts/pe1")
set(check "${CMAKE_COMMAND}" "-DROOT=${fixture}" -P "${guard}")

file(WRITE "${fixture}/pe_re_play/fixture.c" [=[
/* strcmp(game, "re2") in a comment is fine */
// so is pe_re_game_named("re2")
static const char *s = "strcmp(game, \"re2\") in a string";
static const Game k_games[] = {{"re1", 1}, {"re2", 2}};
static const Rules r = {.game = "re2"};
int same(const char *a, const char *b) { return !strcmp(a, b); }
/* pe_re2_room_left and "re2:player/leon" in a comment are fine */
#include "pe_re2_decomp.h"
int op = PE_RE2_OP_GOTO + PE_RE2_MEMBER_POS_X, my_pe_re2_count;
]=])
file(WRITE "${fixture}/pe_re_play/pe_re_things_dc1.h" "int k_dc1_table; int pe_re2_mine(void);\n")
file(WRITE "${fixture}/pe_re_play/re2_rooms.c" "const char *id = \"re2:player/leon\";\n")
file(WRITE "${fixture}/pe_re_play/pe_re_game_re2.c" "int mine(const char *g) { return !strcmp(g, \"re2\"); }\n")
file(WRITE "${fixture}/pe_re_play/pe_re2_rooms_re3.c" "int also(const char *g) { return !strcmp(g, \"re3\"); }\n")
file(WRITE "${fixture}/pe_re_play/hosts/pe1/host.c" "int ok;\n")

execute_process(COMMAND ${check} RESULT_VARIABLE result ERROR_VARIABLE diagnostic)
if(NOT result STREQUAL "0")
    message(FATAL_ERROR "Guard refused game-neutral code:\n${diagnostic}")
endif()

file(APPEND "${fixture}/pe_re_play/fixture.c" [=[
int a(const S *s) { return s->game && !strcmp(s->game->game,
                                              "re2"); }
const G *b(void) { return pe_re_game_named("re3"); }
const char *c(int x) { return x ? "re2" : NULL; }
int e(void) { return pe_re2_room_left(1) + PE_RE2_INK_RIBBON + k_re2_types[0]; }
static const char *f = "re2:player/leon", *g = "re2.handgun";
]=])
file(WRITE "${fixture}/pe_re_play/hosts/pe1/host.c" "int d(const char *g) { return strncmp(\"re1\", g, 3); }\n")
execute_process(COMMAND ${check} RESULT_VARIABLE result ERROR_VARIABLE diagnostic)
if(result STREQUAL "0")
    message(FATAL_ERROR "Guard missed a game asked for by name")
endif()
foreach(expected "fixture.c: strcmp(s->game->game, \"re2\"" "pe_re_game_named(\"re3\"" "? \"re2\""
                 "host.c: strncmp(\"re1\"" "fixture.c: pe_re2_room_left:" "fixture.c: PE_RE2_INK_RIBBON:"
                 "fixture.c: k_re2_types:" "fixture.c: \"re2:player/leon\":" "fixture.c: \"re2.handgun\":")
    string(FIND "${diagnostic}" "${expected}" at)
    if(at EQUAL -1)
        message(FATAL_ERROR "Guard did not name: ${expected}\n${diagnostic}")
    endif()
endforeach()
foreach(unexpected "pe_re_game_re2.c" "pe_re2_rooms_re3.c" "strcmp(a, b)" "PE_RE2_OP_GOTO" "PE_RE2_MEMBER"
                   "my_pe_re2_count" "pe_re2_decomp.h" "pe_re_things_dc1.h" "re2_rooms.c")
    string(FIND "${diagnostic}" "${unexpected}" at)
    if(NOT at EQUAL -1)
        message(FATAL_ERROR "Guard named allowed code (${unexpected}):\n${diagnostic}")
    endif()
endforeach()
