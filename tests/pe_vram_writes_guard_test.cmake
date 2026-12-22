# Run the texture memory upload checker (T0-12) on a small tree: claimed, given back and frame uploads
# pass; a bare one is named with its file and line.
cmake_minimum_required(VERSION 3.16)
set(fixture "${CMAKE_CURRENT_BINARY_DIR}/vram-writes-guard-fixture")
file(REMOVE_RECURSE "${fixture}")
file(MAKE_DIRECTORY "${fixture}/a" "${fixture}/b")
set(check "${CMAKE_COMMAND}" "-DROOT=${fixture}" -P "${guard}")

file(WRITE "${fixture}/a/ok.c" [=[
#define LoadImage(r, p) (count(), LoadImage(r, p))
/* LoadImage(&r, p) in a comment is fine */
static void put(RECT *r, void *p) {
    pe_vram_hold(&h, "m", "t", r->x, r->y, r->w, r->h, PE_TEX_SCOPE_ROOM, PE_VRAM_HOLD);
    LoadImage(r, p);
}
static void back(RECT *r, void *p) {
    LoadImage(r, p);   /* vram: give back */
}
static void show(RECT *r, void *p) {
    /* vram: frame */
    LoadImage(r, p);
}
]=])
execute_process(COMMAND ${check} RESULT_VARIABLE result ERROR_VARIABLE diagnostic)
if(NOT result STREQUAL "0")
    message(FATAL_ERROR "Guard rejected claimed uploads:\n${diagnostic}")
endif()

file(WRITE "${fixture}/b/bad.c" "static void raw(RECT *r, void *p) {\n    DrawSync(0);\n    LoadImage(r, p);\n}\n")
execute_process(COMMAND ${check} RESULT_VARIABLE result ERROR_VARIABLE diagnostic)
if(result STREQUAL "0")
    message(FATAL_ERROR "Guard missed an unclaimed upload")
endif()
string(FIND "${diagnostic}" "b/bad.c:3: LoadImage(r, p);" at)
if(at EQUAL -1)
    message(FATAL_ERROR "Guard did not name the unclaimed upload:\n${diagnostic}")
endif()
string(FIND "${diagnostic}" "a/ok.c" at)
if(NOT at EQUAL -1)
    message(FATAL_ERROR "Guard named a claimed upload:\n${diagnostic}")
endif()
