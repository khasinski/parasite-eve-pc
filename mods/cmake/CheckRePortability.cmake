# Check the portable code without requiring a compiler, Python, or imported discs.
# Per-host forbidden lists can be supplied with -DHOST_RULES="path1;path2" (each file appends to
# PORTABILITY_ENGINE_HEADERS, PORTABILITY_TOKEN_REGEXES, PORTABILITY_HOST_TEXT_REGEXES and
# PORTABILITY_HOST_IDS). Defaults to PortabilityHostPe1.cmake when present.
cmake_minimum_required(VERSION 3.16)
set(mods "${CMAKE_CURRENT_LIST_DIR}/..")
file(GLOB_RECURSE importer "${mods}/import/core/*.c" "${mods}/import/core/*.h" "${mods}/import/model/pe_*.c" "${mods}/import/model/pe_*.h" "${mods}/import/world/*.c" "${mods}/import/world/*.h")
file(GLOB runtime "${mods}/pe_re_play/*.c" "${mods}/pe_re_play/*.h")
file(GLOB_RECURSE readers "${mods}/pe_src_*/*.c" "${mods}/pe_src_*/*.h")
# The import mod's menu and job; its adapter is under pe_import/hosts/.
file(GLOB import_mod "${mods}/pe_import/*.c" "${mods}/pe_import/*.h")
# The contract other mods read about a game being played.
file(GLOB contracts "${mods}/host/re_play_api.h" "${mods}/host/pe_trip_result.*" "${mods}/host/re_field_audio.h"
    "${mods}/host/pe_shared_services.h")
# The mod framework's API, core, F1 rows, panel navigation and portable save container; each host's backend (pe_mod_host.c for PE1) is apart.
file(GLOB framework "${mods}/host/pe_mod_api.h" "${mods}/host/pe_mod_core.*" "${mods}/host/pe_mod_menu.*"
    "${mods}/host/pe_mod_panel_core.*" "${mods}/host/pe_save_core.*" "${mods}/host/pe_tex_types.h" "${mods}/host/pe_tex_api.h" "${mods}/host/pe_tex_mgr.*")

# The Wardrobe's weapon list: shared code inside a host's own mod, so it is named here by file.
file(GLOB weapons "${mods}/pe_wardrobe/pe_weapon_*.c" "${mods}/pe_wardrobe/pe_weapon_*.h")

set(all_engine_headers "")
set(all_token_regexes "")
set(rule_group_count 0)

if(DEFINED HOST_RULES AND NOT HOST_RULES STREQUAL "")
    foreach(rule_file IN LISTS HOST_RULES)
        if(NOT EXISTS "${rule_file}")
            message(FATAL_ERROR "Portability host rules file not found: ${rule_file}")
        endif()
        set(PORTABILITY_ENGINE_HEADERS "")
        set(PORTABILITY_TOKEN_REGEXES "")
        set(PORTABILITY_HOST_TEXT_REGEXES "")
        set(PORTABILITY_HOST_IDS "")
        include("${rule_file}")
        list(APPEND all_engine_headers ${PORTABILITY_ENGINE_HEADERS})
        list(APPEND all_token_regexes ${PORTABILITY_TOKEN_REGEXES})
        set(group_text_${rule_group_count} "${PORTABILITY_HOST_TEXT_REGEXES}")
        set(group_ids_${rule_group_count} "${PORTABILITY_HOST_IDS}")
        math(EXPR rule_group_count "${rule_group_count} + 1")
    endforeach()
elseif(EXISTS "${CMAKE_CURRENT_LIST_DIR}/PortabilityHostPe1.cmake")
    set(PORTABILITY_ENGINE_HEADERS "")
    set(PORTABILITY_TOKEN_REGEXES "")
    set(PORTABILITY_HOST_TEXT_REGEXES "")
    set(PORTABILITY_HOST_IDS "")
    include("${CMAKE_CURRENT_LIST_DIR}/PortabilityHostPe1.cmake")
    list(APPEND all_engine_headers ${PORTABILITY_ENGINE_HEADERS})
    list(APPEND all_token_regexes ${PORTABILITY_TOKEN_REGEXES})
    set(group_text_0 "${PORTABILITY_HOST_TEXT_REGEXES}")
    set(group_ids_0 "${PORTABILITY_HOST_IDS}")
    set(rule_group_count 1)
else()
    # Built-in PE1 fallback when CheckRePortability.cmake is copied standalone.
    list(APPEND all_engine_headers
        "pe1/[^
>\"]+"
        "pe_game\\.h"
        "pe_hooks\\.h"
        "pe_imp_pe\\.h"
        "pe_mod_host\\.h"
        "pe_services\\.h"
    )
    list(APPEND all_token_regexes "^(g_|PE_HOOK_)")
    set(group_text_0 "parasite eve|aya brea|(^|[^a-z])aya([^a-z]|$)")
    set(group_ids_0 "pe1")
    set(rule_group_count 1)
endif()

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
set(include "")
if(all_engine_headers)
    string(JOIN "|" engine_headers_joined ${all_engine_headers})
    set(engine_header "([^
>\"]*/)?(${engine_headers_joined})")
    # Nine groups at most in one regex: CMake 3.22 (Android's) refuses a tenth.
    set(include "#(${directive_space})*include(${directive_space})*[<\"]${engine_header}[>\"]")
endif()

set(errors "")
foreach(file IN LISTS importer runtime readers import_mod contracts framework weapons)
    file(READ "${file}" code)
    file(RELATIVE_PATH path "${mods}" "${file}")
    string(REGEX MATCH "^pe_src_([a-z0-9]+)/" reader "${path}")
    set(reader_game "${CMAKE_MATCH_1}")
    # C splices lines before recognizing tokens. Keep punctuation out of the CMake result list.
    string(REPLACE "\\\n" "" code "${code}")
    string(REGEX REPLACE "[][;]" " " code "${code}")
    # Recognize complete comments and literals before looking for engine tokens inside them.
    if(include)
        string(REGEX MATCHALL "${block_comment}|${line_comment}|${literal}|${include}|[A-Za-z_][A-Za-z_0-9]*" tokens "${code}")
    else()
        string(REGEX MATCHALL "${block_comment}|${line_comment}|${literal}|[A-Za-z_][A-Za-z_0-9]*" tokens "${code}")
    endif()
    # The host game's names belong to its adapter (ReHostGame, the import host): text the player
    # reads in shared code names no host game. A guest reader (pe_src_<game>/) may still name its
    # own game when that game is also listed as a host.
    set(literals "${tokens}")
    list(FILTER literals INCLUDE REGEX "^[\"']")
    foreach(literal_token IN LISTS literals)
        string(TOLOWER "${literal_token}" lower)
        set(host_named FALSE)
        set(gi 0)
        while(gi LESS rule_group_count AND NOT host_named)
            set(g_ids "${group_ids_${gi}}")
            set(g_texts "${group_text_${gi}}")
            set(skip_group FALSE)
            if(reader AND reader_game IN_LIST g_ids)
                set(skip_group TRUE)
            endif()
            if(NOT skip_group)
                foreach(text_rx IN LISTS g_texts)
                    if(lower MATCHES "${text_rx}")
                        set(host_named TRUE)
                        break()
                    endif()
                endforeach()
                if(NOT host_named)
                    foreach(host_id IN LISTS g_ids)
                        string(TOLOWER "\"${host_id}\"" quoted_id)
                        if(lower STREQUAL "${quoted_id}")
                            set(host_named TRUE)
                            break()
                        endif()
                    endforeach()
                endif()
            endif()
            math(EXPR gi "${gi} + 1")
        endwhile()
        if(host_named)
            string(APPEND errors "\n  ${path}: host game named in ${literal_token}")
        endif()
        string(REGEX REPLACE "^[\"'](.*)[\"']$" "\\1" literal_text "${literal_token}")
        if(literal_text IN_LIST host_mods)
            string(APPEND errors "\n  ${path}: host mod named in ${literal_token}")
        endif()
    endforeach()
    set(bad_tokens "")
    foreach(tok IN LISTS tokens)
        if(tok MATCHES "^#")
            list(APPEND bad_tokens "${tok}")
        elseif(NOT tok MATCHES "^(/\\*|//|[\"'])")
            foreach(tok_rx IN LISTS all_token_regexes)
                if(tok MATCHES "${tok_rx}")
                    list(APPEND bad_tokens "${tok}")
                    break()
                endif()
            endforeach()
        endif()
    endforeach()
    list(REMOVE_DUPLICATES bad_tokens)
    foreach(token IN LISTS bad_tokens)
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
