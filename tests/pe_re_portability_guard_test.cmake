# Run the build's checker against an isolated tree with known good and bad sources.
cmake_minimum_required(VERSION 3.16)
set(fixture "${CMAKE_CURRENT_BINARY_DIR}/re-portability-guard-fixture")
file(MAKE_DIRECTORY "${fixture}/cmake" "${fixture}/pe_re_play/hosts/pe1"
    "${fixture}/import/core" "${fixture}/pe_src_re2" "${fixture}/pe_src_ff7" "${fixture}/pe_import/hosts/pe1"
    "${fixture}/pe_wardrobe")
configure_file("${guard}" "${fixture}/cmake/CheckRePortability.cmake" COPYONLY)
set(check "${CMAKE_COMMAND}" -P "${fixture}/cmake/CheckRePortability.cmake")

file(WRITE "${fixture}/pe_re_play/fixture.c" [=[
/* #include "pe1/in_comment.h"; g_Comment */
const char *example = "escaped quote: \" #include <pe1/in_string.h> g_String";
#include "pe_mod_api.h"
]=])
file(WRITE "${fixture}/pe_re_play/hosts/pe1/fixture.c"
    "#include <pe1/game_state.h>\nint g_PlayerEntity;\n")
file(WRITE "${fixture}/pe_src_re2/fixture.c" "int g_re2_reader;\n")
file(WRITE "${fixture}/pe_src_ff7/fixture.c" "#include \"pe_mod_api.h\"\nint g_ff7_reader;\n")
file(WRITE "${fixture}/import/core/fixture.h" "#include <stdint.h>\n")
file(WRITE "${fixture}/pe_import/fixture.c" "#include \"import_host.h\"\n")
file(WRITE "${fixture}/host/re_play_api.h" "#include <stdint.h>\n")
file(WRITE "${fixture}/pe_import/hosts/pe1/fixture.c"
    "#include \"pe_imp_pe.h\"\n#include <pe1/cdrom.h>\n#include \"pe_services.h\"\nint g_CdImageVolumes;\nint x = PE_HOOK_FRAME;\nconst char *m = \"pe_wardrobe\";\n")
# A host's own mod: shared code mustn't name it; a mod id ending a longer word is fine.
file(WRITE "${fixture}/pe_wardrobe/fixture.c" "int wardrobe;\n")
file(WRITE "${fixture}/pe_import/shared.c" "const char *ok = \"pe_wardrobe_packs\";\n#include \"pe_shared_services.h\"\n")

execute_process(COMMAND ${check} RESULT_VARIABLE result ERROR_VARIABLE diagnostic)
if(NOT result STREQUAL "0")
    message(FATAL_ERROR "Guard rejected portable code or scanned the adapter:\n${diagnostic}")
endif()

file(APPEND "${fixture}/pe_re_play/fixture.c" [=[
# /* comment before directive */ include /* comment before path */ "../pe1/game_state.h"
# include <pe_game.h>
# inc\
lude "pe_hooks.h"
int fixture(void) { return g_PlayerEntity + PE_HOOK_FRAME; }
]=])
file(APPEND "${fixture}/import/core/fixture.h" "extern int g_ImporterEngineGlobal;\n")
file(APPEND "${fixture}/pe_src_re2/fixture.c" "extern int g_ReaderEngineGlobal;\n")
file(APPEND "${fixture}/pe_src_ff7/fixture.c" "#include \"pe_mod_host.h\"\n")
file(APPEND "${fixture}/pe_import/fixture.c" "#include \"pe_imp_pe.h\"\nextern int g_ImportMenuGlobal;\n")
file(APPEND "${fixture}/pe_import/shared.c" "#include \"pe_services.h\"\nstatic const char *const requires[] = {\"pe_wardrobe\", 0};\n")
file(APPEND "${fixture}/host/re_play_api.h" "#include \"pe1/battle_runtime.h\"\n")
file(APPEND "${fixture}/pe_re_play/fixture.c" [=[
const char *back = "Back to Parasite Eve";
const char *who = "Aya walks in";
const char *host_id = "pe1";
]=])

execute_process(COMMAND ${check} RESULT_VARIABLE result ERROR_VARIABLE diagnostic)
if(result STREQUAL "0")
    message(FATAL_ERROR "Guard accepted engine dependencies")
endif()
foreach(expected IN ITEMS pe1/game_state.h pe_game.h pe_hooks.h g_PlayerEntity PE_HOOK_FRAME
        g_ImporterEngineGlobal g_ReaderEngineGlobal pe_imp_pe.h g_ImportMenuGlobal pe1/battle_runtime.h
        "pe_src_ff7/fixture.c: #include \"pe_mod_host.h\""
        "Back to Parasite Eve" "Aya walks in" "pe1"
        "pe_import/shared.c: #include \"pe_services.h\"" "pe_import/shared.c: host mod named in \"pe_wardrobe\"")
    string(FIND "${diagnostic}" "${expected}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "Guard missed ${expected}:\n${diagnostic}")
    endif()
endforeach()

# A second host supplies its own forbidden list via -DHOST_RULES without editing CheckRePortability.cmake.
set(fixture2 "${CMAKE_CURRENT_BINARY_DIR}/re-portability-second-host-fixture")
file(REMOVE_RECURSE "${fixture2}")
file(MAKE_DIRECTORY "${fixture2}/cmake" "${fixture2}/import/core" "${fixture2}/pe_re_play/hosts/re2pc"
    "${fixture2}/pe_src_re2")
configure_file("${guard}" "${fixture2}/cmake/CheckRePortability.cmake" COPYONLY)
set(host2_rules "${fixture2}/cmake/PortabilityHostRe2Pc.cmake")
file(WRITE "${host2_rules}" [=[
list(APPEND PORTABILITY_ENGINE_HEADERS
    "re2pc/[^\n>\"]+"
    "bio2_engine\\.h"
)
list(APPEND PORTABILITY_TOKEN_REGEXES "^(g_bio2_|R2_HOOK_)")
list(APPEND PORTABILITY_HOST_TEXT_REGEXES "bio2 host|raccoon host|resident evil 2")
list(APPEND PORTABILITY_HOST_IDS "re2pc" "re2")
]=])
file(WRITE "${fixture2}/import/core/clean.c" "#include <stdint.h>\nint ok(void) { return 0; }\n")
# A guest reader for re2 is allowed to name its own guest game even when re2 is listed as a host.
file(WRITE "${fixture2}/pe_src_re2/reader.c"
    "const char *game_id = \"re2\";\nconst char *game_name = \"Resident Evil 2\";\n")
file(WRITE "${fixture2}/pe_re_play/hosts/re2pc/adapter.c"
    "#include \"re2pc/engine.h\"\nint g_bio2_state = R2_HOOK_FRAME;\n")

execute_process(COMMAND "${CMAKE_COMMAND}" "-DHOST_RULES=${host2_rules}" -P "${fixture2}/cmake/CheckRePortability.cmake"
    RESULT_VARIABLE result2 ERROR_VARIABLE diagnostic2)
if(NOT result2 STREQUAL "0")
    message(FATAL_ERROR "Second-host guard rejected clean code, its guest reader, or scanned its adapter:\n${diagnostic2}")
endif()

file(APPEND "${fixture2}/import/core/clean.c" [=[
#include "re2pc/camera.h"
#include "bio2_engine.h"
const char *label = "Back to Bio2 Host";
const char *hid = "re2pc";
int leak(void) { return g_bio2_room + R2_HOOK_UPDATE; }
]=])

execute_process(COMMAND "${CMAKE_COMMAND}" "-DHOST_RULES=${host2_rules}" -P "${fixture2}/cmake/CheckRePortability.cmake"
    RESULT_VARIABLE result2 ERROR_VARIABLE diagnostic2)
if(result2 STREQUAL "0")
    message(FATAL_ERROR "Second-host guard accepted second-host engine dependencies")
endif()
foreach(expected IN ITEMS re2pc/camera.h bio2_engine.h g_bio2_room R2_HOOK_UPDATE "Back to Bio2 Host" "re2pc")
    string(FIND "${diagnostic2}" "${expected}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "Second-host guard missed ${expected}:\n${diagnostic2}")
    endif()
endforeach()

# Multiple host rule files can be enforced together in one pass: pe_src_re2 still rejects PE1 names
# and RE2 engine headers even though it may name its own guest game.
get_filename_component(guard_dir "${guard}" DIRECTORY)
set(pe1_rules "${guard_dir}/PortabilityHostPe1.cmake")
file(APPEND "${fixture2}/import/core/clean.c" "\n#include \"pe_game.h\"\n")
file(APPEND "${fixture2}/pe_src_re2/reader.c"
    "\n#include \"re2pc/camera.h\"\nconst char *other = \"Parasite Eve\";\n")
execute_process(COMMAND "${CMAKE_COMMAND}" "-DHOST_RULES=${pe1_rules};${host2_rules}" -P "${fixture2}/cmake/CheckRePortability.cmake"
    RESULT_VARIABLE result_both ERROR_VARIABLE diagnostic_both)
if(result_both STREQUAL "0")
    message(FATAL_ERROR "Combined guard accepted mixed host dependencies")
endif()
foreach(expected IN ITEMS pe_game.h bio2_engine.h g_bio2_room
        "pe_src_re2/reader.c: #include \"re2pc/camera.h\""
        "pe_src_re2/reader.c: host game named in \"Parasite Eve\"")
    string(FIND "${diagnostic_both}" "${expected}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "Combined guard missed ${expected}:\n${diagnostic_both}")
    endif()
endforeach()
