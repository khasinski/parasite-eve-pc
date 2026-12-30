/* Exercise the shared filesystem contract, without SDL or retail assets. */
#include <assert.h>
#include <string.h>
#ifdef TEST_NO_HARD_LINKS
/* A volume without hard links (exFAT, FAT, some network storage). */
#include <errno.h>
#include <unistd.h>
#define link(a, b) ((void)(a), (void)(b), errno = EPERM, -1)
#endif
#include "../mods/host/pe_file_io.h"
#ifdef _WIN32
#define TEST_RMDIR(p) _rmdir(p)
#else
#define TEST_RMDIR(p) rmdir(p)
#endif
static void write_text(const char *p, const char *text) {
    FILE *f = pe_file_open(p, "wb");
    assert(f && fwrite(text, 1, strlen(text), f) == strlen(text));
    assert(pe_profile_flush(f));
    assert(!fclose(f));
}
static void check(const char *p, const char *text) {
    char b[16] = {0};
    FILE *f = pe_file_open(p, "rb");
    assert(f && fread(b, 1, sizeof b - 1, f) == strlen(text));
    assert(!fclose(f) && !strcmp(b, text));
}
int main(void) {
    /* Explicit UTF-8 bytes: unaffected by compiler/source/console code pages. */
    const char *dir = "files-za\xc5\xbc\xc3\xb3\xc5\x82\xc4\x87-\xe6\x97\xa5\xe6\x9c\xac space";
    char a[512], b[512];
    assert(!pe_file_mkdir(dir));
    snprintf(a, sizeof a, "%s/old.dat", dir);
    snprintf(b, sizeof b, "%s/new.dat", dir);
    write_text(a, "OLD"); write_text(b, "NEW");
    assert(pe_profile_target_ok(a));
    assert(!pe_profile_target_ok(dir));
    assert(!pe_file_publish_new(b, a)); /* never overwrites an existing file */
    check(a, "OLD"); check(b, "NEW");
    assert(!pe_profile_replace(b, dir)); /* failed commit preserves both files */
    check(a, "OLD"); check(b, "NEW");
    assert(pe_profile_replace(b, a)); check(a, "NEW");
    assert(pe_file_publish_new(a, b)); check(b, "NEW"); /* a free name: published, `a` is gone */
    assert(!pe_file_open(a, "rb"));
    assert(pe_profile_replace(b, a));
    assert(!pe_file_open(b, "rb"));
    assert(!pe_file_remove(a));
#ifdef _WIN32
    wchar_t *wide = pe_file_wide(dir);
    assert(wide && !wcsncmp(wide, L"\\\\?\\", 4));
    assert(!_wrmdir(wide)); free(wide);
    assert(!pe_file_wide("bad-\xff"));
    wide = pe_file_wide("\\\\server\\share\\a");
    assert(wide && !wcscmp(wide, L"\\\\?\\UNC\\server\\share\\a")); free(wide);
#else
    assert(!TEST_RMDIR(dir));
#endif
    /* Extended paths must work for every operation, not just conversion. */
    char nested[1024] = "long-path";
    size_t ends[5];
    assert(!pe_file_mkdir(nested));
    for (int i = 0; i < 5; ++i) {
        ends[i] = strlen(nested);
        strcat(nested, "/abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij");
        assert(!pe_file_mkdir(nested));
    }
    char from[1200], to[1200];
    snprintf(from, sizeof from, "%s/from", nested);
    snprintf(to, sizeof to, "%s/to", nested);
    write_text(from, "LONG");
    assert(pe_profile_replace(from, to)); check(to, "LONG");
    assert(!pe_file_remove(to));
    for (int i = 4; i >= 0; --i) {
        assert(!pe_file_rmdir(nested)); nested[ends[i]] = 0;
    }
    assert(!pe_file_rmdir(nested));
#ifdef _WIN32
    printf("Windows ACP=%u; ", (unsigned)GetACP());
#endif
    puts("UTF-8 file I/O and long paths: passed");
    return 0;
}
