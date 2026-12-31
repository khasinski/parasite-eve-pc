#ifndef PE_HOST_FILE_IO_H
#define PE_HOST_FILE_IO_H
/* Private platform boundary for checked, staged profile writes. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
/* PsyQ also owns RECT. Do not expose Win32's rectangle typedef to game code. */
#ifndef RECT
#define RECT PeFileWinRect
#define PE_FILE_OWN_RECT_MACRO
#endif
#include <windows.h>
/* Win32 aliases collide with PsyQ GPU/text entry points. */
#undef LoadImage
#undef DrawText
#ifdef PE_FILE_OWN_RECT_MACRO
#undef RECT
#undef PE_FILE_OWN_RECT_MACRO
#endif
#include <io.h>
#include <direct.h>
#include <wchar.h>
/* Paths at the host boundary are UTF-8, independently of the Windows ACP.
 * Absolute extended paths also support long names and UNC shares. */
static inline wchar_t *pe_file_wide(const char *path) {
    int n = path ? MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, NULL, 0) : 0;
    if (!n) { errno = EINVAL; return NULL; }
    wchar_t *input = malloc((size_t)n * sizeof *input);
    if (!input) return NULL;
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, input, n)) {
        free(input); errno = EINVAL; return NULL;
    }
    for (wchar_t *c = input; *c; ++c) if (*c == L'/') *c = L'\\';
    if (!wcsncmp(input, L"\\\\?\\", 4)) return input;
    DWORD len = GetFullPathNameW(input, 0, NULL, NULL);
    if (!len) { free(input); errno = EINVAL; return NULL; }
    wchar_t *full = malloc(((size_t)len + 8) * sizeof *full);
    if (!full) { free(input); return NULL; }
    DWORD got = GetFullPathNameW(input, len, full + 8, NULL);
    free(input);
    if (!got || got >= len) { free(full); errno = EINVAL; return NULL; }
    if (full[8] == L'\\' && full[9] == L'\\') {
        memmove(full + 8, full + 10, (wcslen(full + 10) + 1) * sizeof *full);
        memcpy(full, L"\\\\?\\UNC\\", 8 * sizeof *full);
    } else {
        memmove(full + 4, full + 8, (wcslen(full + 8) + 1) * sizeof *full);
        memcpy(full, L"\\\\?\\", 4 * sizeof *full);
    }
    return full;
}
static inline FILE *pe_file_open(const char *path, const char *mode) {
    wchar_t *wide = pe_file_wide(path), wmode[16];
    size_t i = 0;
    if (!wide) return NULL;
    while (mode[i] && i + 1 < sizeof wmode / sizeof *wmode) {
        wmode[i] = (unsigned char)mode[i]; ++i;
    }
    wmode[i] = 0;
    FILE *f = mode[i] ? NULL : _wfopen(wide, wmode);
    free(wide);
    return f;
}
static inline int pe_file_remove(const char *path) {
    wchar_t *wide = pe_file_wide(path);
    if (!wide) return -1;
    int rc = _wremove(wide); free(wide); return rc;
}
static inline int pe_file_mkdir(const char *path) {
    wchar_t *wide = pe_file_wide(path);
    if (!wide) return -1;
    int rc = _wmkdir(wide); free(wide); return rc;
}
static inline int pe_file_rmdir(const char *path) {
    wchar_t *wide = pe_file_wide(path);
    if (!wide) return -1;
    int rc = _wrmdir(wide); free(wide); return rc;
}
static inline int pe_file_private_mkdir(const char *path) { return pe_file_mkdir(path); }
/* Held until fclose. The persistent lock inode must never be unlinked. */
static inline int pe_file_lock_stream(FILE *f) {
    OVERLAPPED at = {0};
    return LockFileEx((HANDLE)_get_osfhandle(_fileno(f)),
        LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &at) != 0;
}
static inline unsigned long pe_profile_process(void) { return GetCurrentProcessId(); }
static inline int pe_profile_target_ok(const char *p) {
    wchar_t *wide = pe_file_wide(p);
    if (!wide) return 0;
    DWORD a = GetFileAttributesW(wide), error = GetLastError();
    free(wide);
    return a == INVALID_FILE_ATTRIBUTES ? error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND :
        !(a & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_READONLY));
}
static inline int pe_profile_flush(FILE *f) { return !ferror(f) && !fflush(f) && !_commit(_fileno(f)); }
static inline int pe_file_move(const char *a, const char *b, DWORD flags) {
    wchar_t *wa = pe_file_wide(a), *wb = pe_file_wide(b);
    int ok = wa && wb && MoveFileExW(wa, wb, flags);
    free(wa); free(wb); return ok;
}
static inline int pe_file_publish_new(const char *a,const char *b) {
    return pe_file_move(a,b,MOVEFILE_WRITE_THROUGH);
}
static inline int pe_profile_replace(const char *a, const char *b) {
    return pe_file_move(a,b,MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}
#else
#include <unistd.h>
#include <sys/stat.h>
#include <fcntl.h>
/* Some POSIX libcs hide fileno in strict C11 unless the including program
 * selected feature macros before its first system header. Its POSIX prototype
 * is stable; do not change the caller's global feature selection here. */
extern int fileno(FILE *stream);
static inline FILE *pe_file_open(const char *p, const char *mode) { return fopen(p, mode); }
static inline int pe_file_remove(const char *p) { return remove(p); }
static inline int pe_file_mkdir(const char *p) { return mkdir(p, 0755); }
static inline int pe_file_private_mkdir(const char *p) { return mkdir(p, 0700); }
static inline int pe_file_rmdir(const char *p) { return rmdir(p); }
static inline int pe_file_lock_stream(FILE *f) {
    struct flock lock = {0};
    lock.l_type = F_WRLCK;
    lock.l_whence = SEEK_SET;
    lock.l_len = 1;
    return fcntl(fileno(f), F_SETLK, &lock) == 0;
}
static inline unsigned long pe_profile_process(void) { return (unsigned long)getpid(); }
static inline int pe_profile_target_ok(const char *p) {
    struct stat s;
    return stat(p, &s) == 0 ? S_ISREG(s.st_mode) : errno == ENOENT;
}
static inline int pe_profile_flush(FILE *f) { return !ferror(f) && !fflush(f) && !fsync(fileno(f)); }
static inline int pe_profile_replace(const char *a, const char *b) { return !rename(a, b); }
/* Gives `a` the name `b`, never over an existing file. A hard link does both in one step, but
 * exFAT, FAT, and some network and Android storage have none: there the name is checked first. */
static inline int pe_file_publish_new(const char *a, const char *b) {
    struct stat s;
    if (!link(a, b)) { unlink(a); return 1; }
    if (errno == EEXIST || !stat(b, &s) || errno != ENOENT) return 0;
    return !rename(a, b);
}
#endif
/* Close exactly once; a successful close alone does not clear an earlier write error. */
static inline int pe_file_close_written(FILE *f) {
    int flushed = pe_profile_flush(f);
    int closed = fclose(f);
    return flushed && !closed;
}
#endif
