# Check the portable code without requiring a compiler, Python, or imported discs.
cmake_minimum_required(VERSION 3.16)
set(mods "${CMAKE_CURRENT_LIST_DIR}/..")
file(GLOB_RECURSE importer "${mods}/import/core/*.c" "${mods}/import/core/*.h")
file(GLOB runtime "${mods}/pe_re_play/*.c" "${mods}/pe_re_play/*.h")
file(GLOB_RECURSE readers "${mods}/pe_src_*/*.c" "${mods}/pe_src_*/*.h")
# The import mod's menu and job; its adapter is under pe_import/hosts/.
file(GLOB import_mod "${mods}/pe_import/*.c" "${mods}/pe_import/*.h")
# The contract other mods read about a game being played.
file(GLOB contracts "${mods}/host/re_play_api.h" "${mods}/host/pe_trip_result.*" "${mods}/host/re_field_audio.h"
    "${mods}/host/pe_shared_services.h")
# The mod framework's API, core and F1 rows; each host's backend (pe_mod_host.c for PE1) is apart.
file(GLOB framework "${mods}/host/pe_mod_api.h" "${mods}/host/pe_mod_core.*" "${mods}/host/pe_mod_menu.*")

# Every other mod folder is a host's own mod (PE1's wardrobe, economy...). Shared and guest code
# never names one: not in its requires, not to ask whether it runs. What it needs from a host goes
# through the host's adapter or a service in pe_shared_services.h.
file(GLOB mod_dirs LIST_DIRECTORIES true "${mods}/pe_*")
set(host_mods "")
foreach(dir IN LISTS mod_dirs)
    get_filename_component(name "${dir}" NAME)
    if(IS_DIRECTORY "${dir}" AND NOT name MATCHES "^(pe_import|pe_re_play|pe_src_.*)$")
        list(APPEND host_mods "${name}")
    endif()
endforeach()

# Older CMake (including Android's) can compile at most nine capture groups.
set(literal [=["[^"\\]*(\\.[^"\\]*)*"|'[^'\\]*(\\.[^'\\]*)*']=])
set(block_comment [=[/\*([^*]|\*+[^*/])*\*+/]=])
set(line_comment [=[//[^
]*]=])
set(directive_space "[ 	]|${block_comment}")
set(engine_header [=[([^
>"]*/)?(pe1/[^
>"]+|pe_game\.h|pe_hooks\.h|pe_imp_pe\.h|pe_mod_host\.h|pe_services\.h)]=])
set(include "#(${directive_space})*include(${directive_space})*[<\"]${engine_header}[>\"]")
set(errors "")
foreach(file IN LISTS importer runtime readers import_mod contracts framework)
    file(READ "${file}" code)
    file(RELATIVE_PATH path "${mods}" "${file}")
    # C splices lines before recognizing tokens. Keep punctuation out of the CMake result list.
    string(REPLACE "\\\n" "" code "${code}")
    string(REGEX REPLACE "[][;]" " " code "${code}")
    # Recognize complete comments and literals before looking for engine tokens inside them.
    string(REGEX MATCHALL "${block_comment}|${line_comment}|${literal}|${include}|[A-Za-z_][A-Za-z_0-9]*" tokens "${code}")
    # The host game's names belong to its adapter (ReHostGame, the import host): text the player
    # reads in shared code names no host game.
    set(literals "${tokens}")
    list(FILTER literals INCLUDE REGEX "^[\"']")
    foreach(literal_token IN LISTS literals)
        string(TOLOWER "${literal_token}" lower)
        if(lower MATCHES "parasite eve|aya brea|(^|[^a-z])aya([^a-z]|$)" OR lower STREQUAL "\"pe1\"")
            string(APPEND errors "\n  ${path}: host game named in ${literal_token}")
        endif()
        string(REGEX REPLACE "^[\"'](.*)[\"']$" "\\1" literal_text "${literal_token}")
        if(literal_text IN_LIST host_mods)
            string(APPEND errors "\n  ${path}: host mod named in ${literal_token}")
        endif()
    endforeach()
    list(FILTER tokens INCLUDE REGEX "^(#|g_|PE_HOOK_)")
    list(REMOVE_DUPLICATES tokens)
    string(REGEX MATCH "^pe_src_([a-z0-9]+)/" reader "${path}")
    set(reader_game "${CMAKE_MATCH_1}")
    foreach(token IN LISTS tokens)
        # Disc reader descriptors and naming tables are portable globals in the source mods.
        if(reader AND token MATCHES "^g_${reader_game}_")
            continue()
        endif()
        string(APPEND errors "\n  ${path}: ${token}")
    endforeach()
endforeach()

if(errors)
    message(FATAL_ERROR "Portable RE code depends on a game engine:${errors}")
endif()
