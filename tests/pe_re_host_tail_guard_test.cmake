# Run the ReHost tail checker (T2-8) on a small tree: checked reads pass, an unchecked read of a member
# appended after bind_lifecycle is named with its file and line, and a member before it needs no check.
cmake_minimum_required(VERSION 3.16)
set(fixture "${CMAKE_CURRENT_BINARY_DIR}/re-host-tail-guard-fixture")
file(REMOVE_RECURSE "${fixture}")
file(MAKE_DIRECTORY "${fixture}/core/hosts")
set(check "${CMAKE_COMMAND}" "-DROOT=${fixture}/core" "-DHEADER=${fixture}/re_host.h" -P "${guard}")

file(WRITE "${fixture}/re_host.h" [=[
typedef struct ReHost {
    uint32_t struct_size;
    void (*say)(const char *text);   /* (*not_a_member)(void) in a comment */
    void (*bind_lifecycle)(void);
    int (*late_hook)(int a);
    void (*later_hook)(void);
} ReHost;
]=])
file(WRITE "${fixture}/core/ok.c" [=[
static void a(void) {
    const ReHost *host = re_host();
    host->say("always there");
    if (RE_HOST_HAS(host, late_hook)) {
        int n = 0;
        n = host->late_hook(1);
    }
}
static void b(const ReHost *h) {
    if (h->struct_size < offsetof(ReHost, later_hook) + sizeof h->later_hook) return;
    h->later_hook();
}
static void c(void) {
    re_host()->later_hook();   /* host: later_hook checked by the caller */
}
static void other(Thing *t) { t->late_hook = 0; }
]=])
file(WRITE "${fixture}/core/hosts/host.c" "void x(const ReHost *host) { host->late_hook(0); }\n")
execute_process(COMMAND ${check} RESULT_VARIABLE result ERROR_VARIABLE diagnostic)
if(NOT result STREQUAL "0")
    message(FATAL_ERROR "Guard rejected checked reads:\n${diagnostic}")
endif()

file(WRITE "${fixture}/core/bad.c" [=[
static void checked(const ReHost *host) {
    if (RE_HOST_HAS(host, late_hook)) host->late_hook(0);
}
static void unchecked(void) {
    const ReHost *host = re_host();
    if (host->late_hook) host->late_hook(2);
}
]=])
execute_process(COMMAND ${check} RESULT_VARIABLE result ERROR_VARIABLE diagnostic)
if(result STREQUAL "0")
    message(FATAL_ERROR "Guard missed an unchecked tail read")
endif()
string(FIND "${diagnostic}" "bad.c:6: late_hook" at)
if(at EQUAL -1)
    message(FATAL_ERROR "Guard did not name the unchecked read:\n${diagnostic}")
endif()
foreach(clean "ok.c" "host.c" "bad.c:2")
    string(FIND "${diagnostic}" "${clean}" at)
    if(NOT at EQUAL -1)
        message(FATAL_ERROR "Guard named a checked read (${clean}):\n${diagnostic}")
    endif()
endforeach()
