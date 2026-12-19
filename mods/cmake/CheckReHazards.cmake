# Mistakes that compile, pass on made-up data and only show in play, each found once the hard way:
#   1. An asset ID without a '/' ("exetables"): pe_imp_emit refuses it, so the disc's scan fails.
#   2. A pointer into RE-Play's field texture table kept between frames: it dangles once the table is
#      cleared (a fight, a new room). Keep a PeReTexRef (pe_re_tex_slots.h).
#   3. An RE2 sound asked for by a wave number worked out in code: RE2 numbers sounds through a bank's
#      table (pe_re_se_tones), so an invented number plays some other sound.
#   4. A thread that reads the import catalog and never calls pe_imp_catalog_release: what it read and the
#      discs it opened are kept per thread, so each one leaks (13 MB and an open file for every sound).
# -DSOURCES=<files> checks those instead (the test of this check).
cmake_minimum_required(VERSION 3.16)
set(mods "${CMAKE_CURRENT_LIST_DIR}/..")
if(NOT DEFINED SOURCES)
    file(GLOB_RECURSE SOURCES "${mods}/import/*.[ch]" "${mods}/pe_src_*/*.[ch]" "${mods}/pe_re_play/*.[ch]" "${mods}/pe_import/*.[ch]"
        "${mods}/pe_assets/*.[ch]" "${mods}/pe_enemy_import/*.[ch]")
endif()
set(problems "")
foreach(file IN LISTS SOURCES)
    file(READ "${file}" text)
    string(REPLACE ";" "," text "${text}")               # CMake's list separator
    string(REGEX MATCHALL "pe_imp_emit(_alias)?\\([^\"()]*\"[^\"]*\"" emits "${text}")
    foreach(call IN LISTS emits)
        string(REGEX REPLACE "^[^\"]*\"([^\"]*)\"$" "\\1" id "${call}")
        # the literal is the ID only where the argument before it isn't one (a buffer's name)
        string(REGEX REPLACE "\"[^\"]*\"$" "" before "${call}")
        string(REGEX MATCHALL "," commas "${before}")
        list(LENGTH commas count)
        set(want 2)
        if(call MATCHES "^pe_imp_emit_alias")
            set(want 1)
        endif()
        if(count EQUAL want AND NOT id MATCHES "/")
            string(APPEND problems "\n  ${file}: asset ID \"${id}\" has no '/'")
        endif()
    endforeach()
    string(REGEX MATCHALL "\"(re[123]|dc1|ff[78]):[a-z0-9_.-]+\"" lookups "${text}")
    foreach(id IN LISTS lookups)
        string(APPEND problems "\n  ${file}: asset ID ${id} has no '/'")
    endforeach()
    if(text MATCHES "static FieldTexture \\*s_[a-z_]+" OR text MATCHES "\n    (const )?struct FieldTexture \\*[a-z_]+,")
        string(APPEND problems "\n  ${file}: keeps a FieldTexture pointer between frames (\"${CMAKE_MATCH_0}\"): use PeReTexRef")
    endif()
    if(text MATCHES "SDL_CreateThread" AND text MATCHES "pe_imp_catalog_[a-z]+\\(" AND NOT text MATCHES "pe_imp_catalog_release\\(")
        string(APPEND problems "\n  ${file}: a thread reads the catalog and never calls pe_imp_catalog_release")
    endif()
    if(text MATCHES "wave *= *[0-9]+u? *\\+")
        string(APPEND problems "\n  ${file}: works out a wave number (\"${CMAKE_MATCH_0}\"): look it up in the bank's table")
    endif()
endforeach()
if(problems)
    message(FATAL_ERROR "RE-Play hazards:${problems}")
endif()
list(LENGTH SOURCES count)
message(STATUS "No known hazards in ${count} files")
