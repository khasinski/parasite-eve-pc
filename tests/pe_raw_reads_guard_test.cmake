# Run the raw-read checker on a small tree: safe reads must pass, each unsafe kind must be named.
cmake_minimum_required(VERSION 3.16)
set(fixture "${CMAKE_CURRENT_BINARY_DIR}/raw-reads-guard-fixture")
file(REMOVE_RECURSE "${fixture}")
file(MAKE_DIRECTORY "${fixture}/pe_re_play" "${fixture}/import/core" "${fixture}/pe_src_re2/world")
set(check "${CMAKE_COMMAND}" "-DROOT=${fixture}" -P "${guard}")

file(WRITE "${fixture}/pe_re_play/fixture.c" [=[
/* *(uint16_t *)(p + 1) in a comment is fine */
const char *s = "*(int *)p and } X_REC; in a string";
typedef struct { unsigned char a; unsigned char b[2]; } OK_REC;
PE_BYTES_VIEW_CHECK(OK_REC, 3);
int own(int *w) { return *(ULONG *)&w[0]; }
]=])
file(WRITE "${fixture}/import/core/fixture.h" "static inline int pe_le16x(int v) { return v; }\n")
file(WRITE "${fixture}/pe_src_re2/world/fixture.c" "int ok;\n")

execute_process(COMMAND ${check} RESULT_VARIABLE result ERROR_VARIABLE diagnostic)
if(NOT result STREQUAL "0")
    message(FATAL_ERROR "Guard rejected safe reads:\n${diagnostic}")
endif()

file(APPEND "${fixture}/pe_re_play/fixture.c" [=[
typedef struct { short a; } BAD_REC;
int bad(const unsigned char *p) { return *(uint16_t *)(p + 3); }
]=])
file(APPEND "${fixture}/pe_src_re2/world/fixture.c"
    "static uint32_t rd32(const uint8_t *p) { return p[0]; }\n")
execute_process(COMMAND ${check} RESULT_VARIABLE result ERROR_VARIABLE diagnostic)
if(result STREQUAL "0")
    message(FATAL_ERROR "Guard missed unsafe reads")
endif()
foreach(expected "raw cast *(uint16_t *)" "BAD_REC is laid over game bytes" "its own byte reader static uint32_t rd32")
    string(FIND "${diagnostic}" "${expected}" at)
    if(at EQUAL -1)
        message(FATAL_ERROR "Guard did not name: ${expected}\n${diagnostic}")
    endif()
endforeach()
string(FIND "${diagnostic}" "OK_REC" at)
if(NOT at EQUAL -1)
    message(FATAL_ERROR "Guard named a checked record:\n${diagnostic}")
endif()
