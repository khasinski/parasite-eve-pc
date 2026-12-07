/* Exercise the actual catalog writer at its commit boundary. */
#include <assert.h>
#include "../mods/host/pe_file_io.h"
static int fail_replace, fail_flush, fail_close;
static int commit_replace(const char *a, const char *b) {
    return fail_replace ? 0 : pe_profile_replace(a, b);
}
static int commit_flush(FILE *f) { return fail_flush ? 0 : pe_profile_flush(f); }
static int commit_close(FILE *f) { int rc = fclose(f); return fail_close ? EOF : rc; }
#define pe_profile_replace commit_replace
#define pe_profile_flush commit_flush
#define fclose commit_close
#include "../mods/host/import/pe_imp_store.c"
#undef pe_profile_replace
#undef pe_profile_flush
#undef fclose
static void seed(void) {
    FILE *f = pe_file_open("catalog.json", "wb");
    assert(f && fwrite("OLD", 1, 3, f) == 3 && !fclose(f));
}
static void check(const char *want) {
    char text[16] = {0};
    FILE *f = pe_file_open("catalog.json", "rb");
    assert(f && fread(text, 1, sizeof text - 1, f) == strlen(want));
    assert(!fclose(f) && !strcmp(text, want));
    assert(!pe_file_open("catalog.json.tmp", "rb"));
}
int main(void) {
    Catalog empty = {0};
    for (int fault = 0; fault < 3; ++fault) {
        seed(); fail_replace = fault == 0; fail_flush = fault == 1; fail_close = fault == 2;
        assert(cat_save(&empty, "catalog.json") == -1);
        check("OLD");
    }
    fail_replace = fail_flush = fail_close = 0;
    assert(!cat_save(&empty, "catalog.json")); check("{\n}\n");
    assert(!pe_file_remove("catalog.json"));
    puts("Catalog commit: previous data preserved on flush/close/replace failure");
    return 0;
}
