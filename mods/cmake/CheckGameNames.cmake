# Check that RE-Play's shared code never asks which game it runs by name (T0-22): what a game has, or
# does its own way, is in its game pack (pe_re_play/pe_re_game_pack.h), so a new game is one pack and
# its own files, not a hunt through the shared code. Refused in shared files:
#   1. a game name compared: strcmp(game, "re2"), strncmp("re3", ...)
#   2. a game looked up by name: pe_re_game_named("re2"), pe_re_game_pack("re2")
#   3. a game name picked: cond ? "re2" : NULL
# Allowed: a game's own files (named *_reN.c or *_reN_*.c), and tables that list games ({"re2", ...},
# .game = "re2"), since those are where a game says what it is.
# Runs without a compiler, like CheckRawReads.cmake. -DROOT=<mods folder> checks another tree.
cmake_minimum_required(VERSION 3.16)
if(DEFINED ROOT)
    set(mods "${ROOT}")
else()
    set(mods "${CMAKE_CURRENT_LIST_DIR}/..")
endif()
file(GLOB_RECURSE shared "${mods}/pe_re_play/*.c")

set(literal [=["[^"\\]*(\\.[^"\\]*)*"]=])
set(block_comment [=[/\*([^*]|\*+[^*/])*\*+/]=])
set(line_comment [=[//[^
]*]=])
set(sp "[ 	\n]*")
set(name [=["re[0-9]+"]=])
set(compared "strn?cmp${sp}\\(([^@\"(){}]|${literal})*${name}")
set(looked_up "pe_re_game_(named|pack)${sp}\\(${sp}${name}")
set(picked "\\?${sp}${name}")

set(errors "")
foreach(file IN LISTS shared)
    get_filename_component(base "${file}" NAME)
    if(base MATCHES "_re[0-9]+(_[A-Za-z0-9_]*)?\\.c$")
        continue()
    endif()
    file(READ "${file}" code)
    file(RELATIVE_PATH path "${mods}" "${file}")
    string(REPLACE "\\\n" "" code "${code}")
    string(REPLACE ";" "@" flat "${code}")
    string(REGEX REPLACE "[][]" " " flat "${flat}")
    string(REGEX MATCHALL "${block_comment}|${line_comment}|${compared}|${looked_up}|${picked}|${literal}" tokens "${flat}")
    foreach(tok IN LISTS tokens)
        if(tok MATCHES "^(/\\*|//|\")")
            continue()
        endif()
        string(REGEX REPLACE "[ 	\n]+" " " shown "${tok}")
        string(APPEND errors "\n  ${path}: ${shown}: ask the game's pack (pe_re_game_pack.h) what the game has")
    endforeach()
endforeach()

if(errors)
    message(FATAL_ERROR "Shared RE-Play code asks which game it is by name:${errors}")
endif()
