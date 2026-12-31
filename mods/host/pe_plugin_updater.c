/* Mod/plugin auto-installer & updater (F1 > Manage mods > Install & update).
 * Desktop-only (PE_PLUGIN_UPDATER=1): uses libcurl, cJSON, and miniz already linked into PE PC.
 * Downloads GitHub releases or direct HTTPS packages, requires SHA256SUMS, stages
 * *.pemod files into mods/.pending/, and swaps them into mods/ on startup, before the mods load.
 * A package with native code (*.so / *.dll / *.dylib) is refused whole: those are copied in by hand. */
#include "pe_plugin_updater.h"

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>
#include <curl/curl.h>
#include <cJSON.h>
#include <miniz.h>

#include "pe_mod_host.h"
#include "pe_mod_core.h"
#include "pe_imp.h"
#include "pe_mod_menu.h"

#define URL_SIZE 2048
#define SUBPAGE "Install & update"

/* ---- pure helpers (also tested standalone) ---- */

static int valid_slug_char(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
           c == '.' || c == '_' || c == '-';
}

int pe_plugin_updater_parse_repo(const char *input, char *owner, size_t on, char *repo, size_t rn) {
    if (!input || !owner || !repo || on < 2 || rn < 2) return -1;
    while (*input && isspace((unsigned char)*input)) input++;
    const char *p = input;
    if (!SDL_strncasecmp(p, "https://", 8)) p += 8;
    else if (!strncmp(p, "http://", 7)) p += 7;
    if (!strncmp(p, "www.", 4)) p += 4;
    if (!SDL_strncasecmp(p, "github.com/", 11)) p += 11;
    while (*p == '/') p++;

    const char *slash = strchr(p, '/');
    if (!slash || slash == p) return -1;
    size_t olen = (size_t)(slash - p);
    if (olen >= on) return -1;
    for (size_t i = 0; i < olen; i++)
        if (!valid_slug_char(p[i])) return -1;

    const char *r = slash + 1;
    size_t rlen = 0;
    while (r[rlen] && r[rlen] != '/' && r[rlen] != '?' && r[rlen] != '#' &&
           !isspace((unsigned char)r[rlen])) {
        if (!valid_slug_char(r[rlen])) return -1;
        rlen++;
    }
    if (rlen > 4 && !memcmp(r + rlen - 4, ".git", 4)) rlen -= 4;
    if (!rlen || rlen >= rn) return -1;
    if ((olen == 1 && p[0] == '.') || (olen == 2 && p[0] == '.' && p[1] == '.') ||
        (rlen == 1 && r[0] == '.') || (rlen == 2 && r[0] == '.' && r[1] == '.'))
        return -1;

    memcpy(owner, p, olen);
    owner[olen] = 0;
    memcpy(repo, r, rlen);
    repo[rlen] = 0;
    return 0;
}

const char *pe_plugin_updater_platform_suffix(void) {
#if defined(_WIN32) && (defined(_M_X64) || defined(__x86_64__))
    return "-windows.zip";
#elif defined(__APPLE__)
    return "-macos.zip";
#elif defined(__linux__) && defined(__aarch64__)
    return "-linux-arm64.zip";
#elif defined(__linux__) && defined(__x86_64__)
    return "-linux.zip";
#else
    return NULL;
#endif
}

static int ends_with_ci(const char *s, const char *suf) {
    size_t sl = strlen(s), fl = strlen(suf);
    if (sl < fl) return 0;
    for (size_t i = 0; i < fl; i++) {
        int a = tolower((unsigned char)s[sl - fl + i]);
        int b = tolower((unsigned char)suf[i]);
        if (a != b) return 0;
    }
    return 1;
}

const char *pe_plugin_updater_safe_mod_name(const char *entry_name) {
    if (!entry_name || !*entry_name) return NULL;
    if (entry_name[0] == '/' || entry_name[0] == '\\' || strstr(entry_name, "..")) return NULL;
    const char *base = entry_name;
    for (const char *p = entry_name; *p; p++)
        if (*p == '/' || *p == '\\') base = p + 1;
    if (!*base || strchr(entry_name, ':')) return NULL;
    return ends_with_ci(base, ".pemod") ? base : NULL;
}

/* A program for any platform, also a versioned one such as libname.so.1. */
int pe_plugin_updater_is_native(const char *name) {
    if (ends_with_ci(name, ".dll") || ends_with_ci(name, ".dylib") || ends_with_ci(name, ".so")) return 1;
    const char *version = SDL_strcasestr(name, ".so.");
    return version && strspn(version + 4, "0123456789.") == strlen(version + 4);
}

#define MAX_ZIP_BYTES (128u * 1024u * 1024u)

int pe_plugin_updater_sha256_file(const char *path, char hex[65]) {
    SDL_PathInfo info;
    if (!SDL_GetPathInfo(path, &info) || info.type != SDL_PATHTYPE_FILE || !info.size ||
        info.size > MAX_ZIP_BYTES) return -1;
    size_t size = 0;
    uint8_t *data = SDL_LoadFile(path, &size);
    if (!data) return -1;
    int result = size == info.size ? pe_imp_sha256_hex(data, size, hex) : -1;
    SDL_free(data);
    return result;
}

int pe_plugin_updater_find_sha256(const char *sums_text, const char *filename, char hex[65]) {
    if (!sums_text || !filename || !*filename) return -1;
    const char *p = sums_text;
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
        if (!*p) break;
        const char *line_end = strchr(p, '\n');
        size_t len = line_end ? (size_t)(line_end - p) : strlen(p);
        while (len && (p[len - 1] == '\r' || p[len - 1] == ' ' || p[len - 1] == '\t')) len--;
        if (len > 65) {
            int ok = 1;
            for (int i = 0; i < 64; i++)
                if (!isxdigit((unsigned char)p[i])) { ok = 0; break; }
            if (ok && (p[64] == ' ' || p[64] == '\t')) {
                const char *fn = p + 64;
                while (fn < p + len && (*fn == ' ' || *fn == '\t')) fn++;
                if (fn < p + len && *fn == '*') fn++;
                size_t fnlen = (size_t)((p + len) - fn);
                if (fnlen == strlen(filename) && !memcmp(fn, filename, fnlen)) {
                    for (int i = 0; i < 64; i++) hex[i] = (char)tolower((unsigned char)p[i]);
                    hex[64] = 0;
                    return 0;
                }
            }
        }
        p = line_end ? line_end + 1 : p + len;
    }
    return -1;
}

/* The updater publishes a directory only after the whole release has been checked.
 * Keep the old files beside the staged ones until the version record is committed. */
enum { MAX_FILES = 16 };
typedef struct {
    char owner[64], repo[64], tag[64];
    char files[MAX_FILES][128];
    int count;
} Package;

static int valid_tag(const char *tag) {
    return tag && *tag && strlen(tag) < 64 && strcmp(tag, ".") && strcmp(tag, "..") &&
           strspn(tag, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-") == strlen(tag);
}

static int add_file(Package *pkg, const char *name) {
    if (pkg->count >= MAX_FILES || !name || strlen(name) >= sizeof pkg->files[0] ||
        pe_plugin_updater_safe_mod_name(name) != name || !valid_slug_char(*name)) return -1;
    for (const char *p = name; *p; ++p)
        if (!valid_slug_char(*p)) return -1;
    for (int i = 0; i < pkg->count; i++)
        if (!SDL_strcasecmp(name, pkg->files[i])) return -1;
    SDL_strlcpy(pkg->files[pkg->count++], name, sizeof pkg->files[0]);
    return 0;
}

static int read_package(const char *path, Package *pkg) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return -1;
    char line[160], source[140];
    int ok = fgets(line, sizeof line, fp) && sscanf(line, "%139s %63s", source, pkg->tag) == 2 &&
             valid_tag(pkg->tag) && !pe_plugin_updater_parse_repo(source, pkg->owner, sizeof pkg->owner,
                                                                   pkg->repo, sizeof pkg->repo);
    while (ok && fgets(line, sizeof line, fp)) {
        line[strcspn(line, "\r\n")] = 0;
        ok = !add_file(pkg, line);
    }
    if (ferror(fp)) ok = 0;
    fclose(fp);
    return ok && pkg->count ? 0 : -1;
}

static int file_exists(const char *path) {
    SDL_PathInfo info;
    return SDL_GetPathInfo(path, &info) && info.type == SDL_PATHTYPE_FILE;
}

/* Empties and removes one of the updater's own folders. */
static int clear_dir(const char *dir) {
    int count = 0;
    char path[1400];
    SDL_PathInfo info;
    char **names = SDL_GlobDirectory(dir, NULL, 0, &count);
    for (int i = count - 1; i >= 0; i--) {   /* a folder is listed before what it holds */
        snprintf(path, sizeof path, "%s/%s", dir, names[i]);
        SDL_RemovePath(path);
    }
    SDL_free(names);
    SDL_RemovePath(dir);
    return SDL_GetPathInfo(dir, &info) ? -1 : 0;
}

/* Every step that moves a mod's files runs under one of these markers. A .pending without any is what a finished or
 * interrupted operation left, and must not block the next one. */
static int clear_leftovers(const char *mods) {
    static const char *const markers[] = {"ready", "uninstall", "removed"};
    char dir[1100], path[1200];
    SDL_PathInfo info;
    snprintf(dir, sizeof dir, "%s/.pending", mods);
    if (!SDL_GetPathInfo(dir, &info)) return 0;
    for (unsigned i = 0; i < SDL_arraysize(markers); i++) {
        snprintf(path, sizeof path, "%s/%s", dir, markers[i]);
        if (SDL_GetPathInfo(path, &info)) return -1;
    }
    return clear_dir(dir);
}

static int read_installed(const char *mods, Package *pkg);
static int has_file(const Package *pkg, const char *name);

static char s_conflict[128];   /* the file foreign_file found */

/* Whether a file of the package is already in mods without `installed`, the package's own record, listing it: the
 * player's copy or another package's. Installing would replace it for good. */
static int foreign_file(const char *mods, const Package *pkg, const Package *installed) {
    char path[1400];
    for (int i = 0; i < pkg->count; i++) {
        snprintf(path, sizeof path, "%s/%s", mods, pkg->files[i]);
        if (!file_exists(path) || has_file(installed, pkg->files[i])) continue;
        SDL_strlcpy(s_conflict, pkg->files[i], sizeof s_conflict);
        return 1;
    }
    return 0;
}

/* Whether the download is native code or a ZIP that holds any. -1: the ZIP can't be read. */
static int holds_native(const char *file, const char *archive) {
    if (!ends_with_ci(archive, ".zip")) return pe_plugin_updater_is_native(archive);
    mz_zip_archive z = {0};
    if (!mz_zip_reader_init_file(&z, file, 0)) return -1;
    int found = 0;
    for (mz_uint i = 0; !found && i < mz_zip_reader_get_num_files(&z); i++) {
        mz_zip_archive_file_stat st;
        if (!mz_zip_reader_file_stat(&z, i, &st)) found = -1;
        else if (!st.m_is_directory) found = pe_plugin_updater_is_native(st.m_filename);
    }
    mz_zip_reader_end(&z);
    return found;
}

/* -1: failed. -3: a file in mods is not this package's (s_conflict). */
static int stage_release(const char *zip, const char *mods, Package *pkg, const char *archive) {
    char dir[1100], pending[1100], path[1400];
    snprintf(dir, sizeof dir, "%s/.pending-%llu", mods, (unsigned long long)SDL_GetTicksNS());
    snprintf(pending, sizeof pending, "%s/.pending", mods);
    SDL_PathInfo info;
    if (clear_leftovers(mods) || SDL_GetPathInfo(dir, &info) || !SDL_CreateDirectory(dir)) return -1;
    int ok = 1;
    if (!ends_with_ci(archive, ".zip")) {
        ok = !add_file(pkg, archive);
        if (ok) {
            snprintf(path, sizeof path, "%s/%s", dir, archive);
            ok = SDL_CopyFile(zip, path);
        }
    } else {
        mz_zip_archive z = {0};
        if (!mz_zip_reader_init_file(&z, zip, 0)) { SDL_RemovePath(dir); return -1; }
        uint64_t total = 0;
        for (mz_uint i = 0; ok && i < mz_zip_reader_get_num_files(&z); i++) {
            mz_zip_archive_file_stat st;
            if (!mz_zip_reader_file_stat(&z, i, &st)) { ok = 0; break; }
            if (st.m_is_directory) continue;
            const char *name = pe_plugin_updater_safe_mod_name(st.m_filename);
            if (!name) continue;
            if (!st.m_uncomp_size || st.m_uncomp_size > MAX_ZIP_BYTES - total ||
                add_file(pkg, name)) { ok = 0; break; }
            total += st.m_uncomp_size;
            snprintf(path, sizeof path, "%s/%s", dir, name);
            ok = mz_zip_reader_extract_to_file(&z, i, path, 0);
        }
        mz_zip_reader_end(&z);
    }
    snprintf(path, sizeof path, "%s/ready", dir);
    if (ok && pkg->count) {
        FILE *fp = fopen(path, "wb");
        ok = fp != NULL;
        if (fp) {
            ok = fprintf(fp, "%s/%s %s\n", pkg->owner, pkg->repo, pkg->tag) > 0;
            for (int i = 0; ok && i < pkg->count; i++)
                ok = fprintf(fp, "%s\n", pkg->files[i]) > 0;
            if (fclose(fp)) ok = 0;
        }
    } else ok = 0;
    Package installed = {0};
    SDL_strlcpy(installed.owner, pkg->owner, sizeof installed.owner);
    SDL_strlcpy(installed.repo, pkg->repo, sizeof installed.repo);
    if (read_installed(mods, &installed)) installed.count = 0;
    const int foreign = ok && foreign_file(mods, pkg, &installed);
    if (ok && !foreign && SDL_RenamePath(dir, pending)) return 0;
    SDL_RemovePath(path);
    for (int i = 0; i < pkg->count; i++) {
        snprintf(path, sizeof path, "%s/%s", dir, pkg->files[i]);
        SDL_RemovePath(path);
    }
    SDL_RemovePath(dir);
    return foreign ? -3 : -1;
}

int pe_plugin_updater_stage(const char *zip, const char *sums, const char *archive,
                            const char *owner, const char *repo, const char *tag) {
    char expected[65], actual[65], mods[1024];
    Package pkg = {0};
    if (!archive || !valid_tag(tag) || !valid_tag(owner) || !valid_tag(repo) ||
        pe_plugin_updater_find_sha256(sums, archive, expected) ||
        pe_plugin_updater_sha256_file(zip, actual) || strcmp(expected, actual)) return -1;
    const int native = holds_native(zip, archive);
    if (native) return native > 0 ? -4 : -2;
    if (pe_mod_path(mods, sizeof mods, "mods") || !SDL_CreateDirectory(mods)) return -2;
    SDL_strlcpy(pkg.owner, owner, sizeof pkg.owner);
    SDL_strlcpy(pkg.repo, repo, sizeof pkg.repo);
    SDL_strlcpy(pkg.tag, tag, sizeof pkg.tag);
    const int result = stage_release(zip, mods, &pkg, archive);
    return result == -3 ? -3 : result ? -2 : 0;
}

static int save_installed_tag(const Package *pkg);

static int read_record(const char *path, Package *pkg) {
    char line[160];
    FILE *fp = fopen(path, "rb");
    if (!fp) return -1;
    int ok = fgets(line, sizeof line, fp) != NULL;
    if (ok) {
        line[strcspn(line, "\r\n")] = 0;
        ok = valid_tag(line);
        if (ok) SDL_strlcpy(pkg->tag, line, sizeof pkg->tag);
    }
    while (ok && fgets(line, sizeof line, fp)) {
        line[strcspn(line, "\r\n")] = 0;
        ok = !add_file(pkg, line);
    }
    if (ferror(fp)) ok = 0;
    fclose(fp);
    return ok ? 0 : -1;
}

static void record_path(char *path, size_t size, const char *mods, const Package *pkg) {
    snprintf(path, size, "%s/.installed/%s__%s.ver", mods, pkg->owner, pkg->repo);
}

static int read_installed(const char *mods, Package *pkg) {
    char path[1250];
    record_path(path, sizeof path, mods, pkg);
    return read_record(path, pkg);
}

static int same_file(const char *a, const char *b) {
#if defined(__linux__)
    return !strcmp(a, b);
#else
    return !SDL_strcasecmp(a, b);
#endif
}

static int has_file(const Package *pkg, const char *name) {
    for (int i = 0; i < pkg->count; i++)
        if (same_file(pkg->files[i], name)) return 1;
    return 0;
}

/* Whether another package's record lists the file too. */
static int in_other_package(const char *mods, const Package *pkg, const char *name) {
    char dir[1100], path[1400], own[1250];
    int count = 0, found = 0;
    snprintf(dir, sizeof dir, "%s/.installed", mods);
    record_path(own, sizeof own, mods, pkg);
    char **names = SDL_GlobDirectory(dir, "*.ver", 0, &count);
    for (int i = 0; names && i < count && !found; i++) {
        Package other = {0};
        snprintf(path, sizeof path, "%s/%s", dir, names[i]);
        found = strcmp(path, own) && !read_record(path, &other) && has_file(&other, name);
    }
    SDL_free(names);
    return found;
}

/* A copy that is there whole or not at all. */
static int copy_whole(const char *from, const char *to) {
    char temp[1400];
    snprintf(temp, sizeof temp, "%s.tmp", to);
    if (SDL_CopyFile(from, temp) && SDL_RenamePath(temp, to)) return 0;
    SDL_RemovePath(temp);
    return -1;
}

/* The record of the version being replaced waits in .pending/previous: it names the files the new release dropped,
 * also after the new record is written. */
static int read_previous(const char *dir, Package *previous) {
    char path[1200];
    snprintf(path, sizeof path, "%s/previous", dir);
    return file_exists(path) ? read_record(path, previous) : 0;
}

/* Recover a previous interrupted swap before retrying it. A .new marker records that
 * no prior file existed. A .old file is the original, kept until the whole set commits. */
static int restore_pending(const char *mods, const char *dir, const Package *pkg) {
    char src[1400], dst[1400], old[1400], fresh[1400];
    Package previous = {0};
    if (read_previous(dir, &previous)) return -1;
    for (int i = pkg->count - 1; i >= 0; i--) {
        const char *name = pkg->files[i];
        snprintf(src, sizeof src, "%s/%s", dir, name);
        snprintf(dst, sizeof dst, "%s/%s", mods, name);
        snprintf(old, sizeof old, "%s/%s.old", dir, name);
        snprintf(fresh, sizeof fresh, "%s/%s.new", dir, name);
        if (!file_exists(old) && !file_exists(fresh)) continue;
        if (!file_exists(src) && !SDL_RenamePath(dst, src)) return -1;
        if (file_exists(old) && !SDL_RenamePath(old, dst)) return -1;
        if (file_exists(fresh) && !SDL_RemovePath(fresh)) return -1;
    }
    for (int i = 0; i < previous.count; i++) {
        if (has_file(pkg, previous.files[i])) continue;
        snprintf(dst, sizeof dst, "%s/%s", mods, previous.files[i]);
        snprintf(old, sizeof old, "%s/%s.old", dir, previous.files[i]);
        if (file_exists(old) && !SDL_RenamePath(old, dst)) return -1;
    }
    if (previous.count) {
        snprintf(src, sizeof src, "%s/previous", dir);
        record_path(dst, sizeof dst, mods, pkg);
        if (copy_whole(src, dst)) return -1;
    }
    return 0;
}

/* -1: try again on the next start. -2: a staged file is lost, so it never can; nothing is changed.
 * -3: a file in mods is not this package's (s_conflict); nothing is changed. */
static int install_pending(const char *mods, const char *dir, const Package *pkg) {
    char src[1400], dst[1400], backup[1400], ready[1200];
    Package previous = {0};
    if (restore_pending(mods, dir, pkg)) return -1;
    for (int i = 0; i < pkg->count; i++) {
        SDL_PathInfo info;
        snprintf(src, sizeof src, "%s/%s", dir, pkg->files[i]);
        snprintf(dst, sizeof dst, "%s/%s", mods, pkg->files[i]);
        if (!SDL_GetPathInfo(src, &info) || info.type != SDL_PATHTYPE_FILE || !info.size) return -2;
        if (SDL_GetPathInfo(dst, &info) && info.type != SDL_PATHTYPE_FILE) return -1;
    }
    snprintf(backup, sizeof backup, "%s/previous", dir);
    record_path(dst, sizeof dst, mods, pkg);
    if (!file_exists(backup) && !read_record(dst, &previous) && copy_whole(dst, backup)) return -1;
    previous = (Package){0};
    if (read_previous(dir, &previous)) return -1;
    if (!previous.count) {   /* a record that is there but can't be read says nothing about whose the files are */
        SDL_PathInfo info;
        snprintf(src, sizeof src, "%s/.installed", mods);
        if ((SDL_GetPathInfo(src, &info) && info.type != SDL_PATHTYPE_DIRECTORY) || SDL_GetPathInfo(dst, &info)) return -1;
    }
    if (foreign_file(mods, pkg, &previous)) return -3;   /* copied in since the download */
    for (int i = 0; i < pkg->count; i++) {
        const char *name = pkg->files[i];
        snprintf(src, sizeof src, "%s/%s", dir, name);
        snprintf(dst, sizeof dst, "%s/%s", mods, name);
        if (file_exists(dst)) {
            snprintf(backup, sizeof backup, "%s/%s.old", dir, name);
            if (!SDL_RenamePath(dst, backup)) goto fail;
        } else {
            snprintf(backup, sizeof backup, "%s/%s.new", dir, name);
            FILE *marker = fopen(backup, "wb");
            if (!marker || fclose(marker)) goto fail;
        }
        if (!SDL_RenamePath(src, dst)) goto fail;
    }
    for (int i = 0; i < previous.count; i++) {   /* what this release no longer has */
        const char *name = previous.files[i];
        snprintf(dst, sizeof dst, "%s/%s", mods, name);
        if (has_file(pkg, name) || !file_exists(dst) || in_other_package(mods, pkg, name)) continue;
        snprintf(backup, sizeof backup, "%s/%s.old", dir, name);
        if (!SDL_RenamePath(dst, backup)) goto fail;
    }
    if (save_installed_tag(pkg)) goto fail;
    snprintf(ready, sizeof ready, "%s/ready", dir);
    return SDL_RemovePath(ready) ? 0 : -1;   /* done: the backups are leftovers now */

fail:
    if (restore_pending(mods, dir, pkg)) pe_mod_log(NULL, "mod updater: rollback incomplete");
    return -1;
}

int pe_plugin_updater_stage_uninstall(const char *owner, const char *repo) {
    char mods[1024], dir[1100], marker[1200], temp[1300];
    Package pkg = {0};
    if (!valid_tag(owner) || !valid_tag(repo) || pe_mod_path(mods, sizeof mods, "mods")) return -1;
    SDL_strlcpy(pkg.owner, owner, sizeof pkg.owner);
    SDL_strlcpy(pkg.repo, repo, sizeof pkg.repo);
    if (read_installed(mods, &pkg) || !pkg.count) return -1;
    snprintf(dir, sizeof dir, "%s/.pending", mods);
    if (clear_leftovers(mods) || !SDL_CreateDirectory(dir)) return -1;
    snprintf(marker, sizeof marker, "%s/uninstall", dir);
    char source[140];
    snprintf(source, sizeof source, "%s/%s", owner, repo);
    snprintf(temp, sizeof temp, "%s.tmp", marker);
    if (SDL_SaveFile(temp, source, strlen(source)) && SDL_RenamePath(temp, marker)) return 0;
    clear_dir(dir);
    return -1;
}

/* The version record moves last, so interrupted removals can resume using its file list. */
static int uninstall_package(const char *mods, const char *dir, const char *marker) {
    char committed[1200], record[1250], backup[1200], original[1200];
    snprintf(committed, sizeof committed, "%s/removed", dir);
    snprintf(backup, sizeof backup, "%s/record", dir);
    if (!file_exists(committed)) {
        Package pkg = {0};
        char *source = SDL_LoadFile(marker, NULL);
        if (!source) return -1;
        int invalid = pe_plugin_updater_parse_repo(source, pkg.owner, sizeof pkg.owner, pkg.repo, sizeof pkg.repo);
        SDL_free(source);
        if (invalid) return -1;
        snprintf(record, sizeof record, "%s/.installed/%s__%s.ver", mods, pkg.owner, pkg.repo);
        if (file_exists(backup) && !SDL_RenamePath(backup, record)) return -1;
        if (read_installed(mods, &pkg) || !pkg.count) return -1;
        for (int i = 0; i < pkg.count; i++) {
            SDL_PathInfo info;
            if (in_other_package(mods, &pkg, pkg.files[i])) continue;   /* still in use there */
            snprintf(original, sizeof original, "%s/%s", mods, pkg.files[i]);
            snprintf(backup, sizeof backup, "%s/removed-%d", dir, i);
            if (!SDL_GetPathInfo(original, &info)) continue;
            if (info.type != SDL_PATHTYPE_FILE || file_exists(backup) ||
                !SDL_RenamePath(original, backup)) goto rollback;
        }
        snprintf(backup, sizeof backup, "%s/record", dir);
        if (!SDL_RenamePath(record, backup)) goto rollback;
        if (!SDL_RenamePath(marker, committed)) {
            SDL_RenamePath(backup, record);
            goto rollback;
        }
        goto cleanup;
rollback:
        for (int i = pkg.count - 1; i >= 0; i--) {
            snprintf(original, sizeof original, "%s/%s", mods, pkg.files[i]);
            snprintf(backup, sizeof backup, "%s/removed-%d", dir, i);
            if (file_exists(backup) && !file_exists(original)) SDL_RenamePath(backup, original);
        }
        return -1;
    }
cleanup:
    for (int i = 0; i < MAX_FILES; i++) {
        snprintf(backup, sizeof backup, "%s/removed-%d", dir, i);
        if (file_exists(backup) && !SDL_RemovePath(backup)) return -1;
    }
    snprintf(backup, sizeof backup, "%s/record", dir);
    if (file_exists(backup) && !SDL_RemovePath(backup)) return -1;
    if (!SDL_RemovePath(committed)) return -1;
    SDL_RemovePath(dir);
    return 0;
}

static int pending_failed;

void pe_plugin_updater_apply_pending(void) {
    char mods[1024], dir[1100], path[1200];
    if (pe_mod_path(mods, sizeof mods, "mods")) return;
    snprintf(dir, sizeof dir, "%s/.pending", mods);
    pending_failed = 0;
    snprintf(path, sizeof path, "%s/uninstall", dir);
    char committed[1200];
    snprintf(committed, sizeof committed, "%s/removed", dir);
    if (file_exists(path) || file_exists(committed)) {
        pending_failed = uninstall_package(mods, dir, path);
        if (pending_failed) pe_mod_log(NULL, "mod updater: uninstall failed");
        return;
    }
    snprintf(path, sizeof path, "%s/ready", dir);
    if (!file_exists(path)) {
        int count = 0;
        clear_leftovers(mods);
        char **names = SDL_GlobDirectory(mods, ".pending-*", 0, &count);   /* closed while unpacking */
        for (int i = 0; names && i < count; i++) {
            snprintf(dir, sizeof dir, "%s/%s", mods, names[i]);
            clear_dir(dir);
        }
        SDL_free(names);
        return;
    }
    Package pkg = {0};
    const int result = read_package(path, &pkg) ? -1 : install_pending(mods, dir, &pkg);
    pending_failed = result != 0;
    if (pending_failed) {
        pe_mod_log(NULL, "mod updater: pending installation failed");
        if (result == -2 && SDL_RemovePath(path)) {
            pe_mod_log(NULL, "mod updater: a downloaded file is missing. Install the mod again");
            clear_leftovers(mods);
        }
        if (result == -3 && SDL_RemovePath(path)) {
            pe_mod_log(NULL, "mod updater: %s in mods is not from this mod. Move it away, then install again", s_conflict);
            clear_leftovers(mods);
        }
        return;
    }
    clear_leftovers(mods);
    pe_mod_log(NULL, "mod updater: applied %s/%s %s", pkg.owner, pkg.repo, pkg.tag);
}

/* ---- persistent source & installed version ---- */

static int s_auto_check;
static SDL_AtomicInt s_cancel;
static struct {
    SDL_Mutex *mu;
    SDL_Thread *thread;
    int busy;
    char owner[64], repo[64];
    char installed_tag[64];
    char source[URL_SIZE];
    int direct;
    int check_failed;
    char latest_tag[64];
    char asset_name[128];
    char asset_url[URL_SIZE];
    char sums_url[URL_SIZE];
    char status[160];
    char pending_toast[180];
    int staged;
    int enable_after_install;
    int silent_check;
} s_up;

static void set_status(const char *msg) {
    SDL_LockMutex(s_up.mu);
    snprintf(s_up.status, sizeof s_up.status, "%s", msg);
    SDL_UnlockMutex(s_up.mu);
}

static void queue_toast(const char *msg) {
    SDL_LockMutex(s_up.mu);
    snprintf(s_up.pending_toast, sizeof s_up.pending_toast, "%s", msg);
    SDL_UnlockMutex(s_up.mu);
}

#define NATIVE_REFUSED "This mod has native code. Copy it into mods by hand"

/* -1: not a usable address. -2: a link to native code.
 * A direct download has no repository name. Use the URL digest as a stable local key. */
static int select_source(const char *input) {
    while (isspace((unsigned char)*input)) input++;
    size_t n = strlen(input);
    while (n && isspace((unsigned char)input[n - 1])) n--;
    if (!n || n >= URL_SIZE) return -1;
    char url[URL_SIZE], owner[64], repo[64];
    memcpy(url, input, n);
    url[n] = 0;
    if (strpbrk(url, " \t\r\n\\") || strchr(url, '@')) return -1;
    const int https = !SDL_strncasecmp(url, "https://", 8);
    const int github = !SDL_strncasecmp(url, "https://github.com/", 19) ||
                       !SDL_strncasecmp(url, "github.com/", 11) ||
                       (!strstr(url, "://") && !strchr(url, '.'));
    const char *filename = strrchr(url, '/');
    if (https && filename && pe_plugin_updater_is_native(filename + 1)) return -2;
    const int direct = https && filename && (ends_with_ci(filename, ".zip") ||
                                               pe_plugin_updater_safe_mod_name(filename + 1));
    if (direct) {
        const char *slash = strchr(url + 8, '/');
        if (!slash || slash == url + 8 || strpbrk(url, "?#") || strlen(filename + 1) >= 128 || strstr(slash, "..")) return -1;
        char hash[65];
        if (pe_imp_sha256_hex((const uint8_t *)url, n, hash)) return -1;
        SDL_strlcpy(owner, "web", sizeof owner);
        snprintf(repo, sizeof repo, "%.48s", hash);
    } else {
        if (!github || pe_plugin_updater_parse_repo(url, owner, sizeof owner, repo, sizeof repo)) return -1;
        snprintf(url, sizeof url, "https://github.com/%s/%s", owner, repo);
    }
    SDL_strlcpy(s_up.source, url, sizeof s_up.source);
    SDL_strlcpy(s_up.owner, owner, sizeof s_up.owner);
    SDL_strlcpy(s_up.repo, repo, sizeof s_up.repo);
    s_up.direct = direct;
    s_up.latest_tag[0] = s_up.asset_name[0] = s_up.asset_url[0] = s_up.sums_url[0] = 0;
    s_up.check_failed = 0;
    s_up.installed_tag[0] = 0;
    char mods[1024], path[1200];
    Package pkg = {0};
    SDL_strlcpy(pkg.owner, owner, sizeof pkg.owner);
    SDL_strlcpy(pkg.repo, repo, sizeof pkg.repo);
    if (!pe_mod_path(mods, sizeof mods, "mods") && !read_installed(mods, &pkg)) {
        for (int i = 0; i < pkg.count; i++) {
            snprintf(path, sizeof path, "%s/%s", mods, pkg.files[i]);
            if (!file_exists(path)) return 0;
        }
        SDL_strlcpy(s_up.installed_tag, pkg.tag, sizeof s_up.installed_tag);
    }
    return 0;
}

static void load_source(void) {
    char path[1200], line[URL_SIZE + 1];
    if (pe_mod_path(path, sizeof path, "mods/mod_source.txt")) return;
    FILE *fp = fopen(path, "r");
    if (!fp) return;
    if (fgets(line, sizeof line, fp)) select_source(line);
    fclose(fp);
}

static void save_source(void) {
    char mods[1024], path[1200];
    if (pe_mod_path(mods, sizeof mods, "mods") || !SDL_CreateDirectory(mods)) return;
    snprintf(path, sizeof path, "%s/mod_source.txt", mods);
    SDL_SaveFile(path, s_up.source, strlen(s_up.source));
}

static int save_installed_tag(const Package *pkg) {
    char mods[1024], dir[1100], path[1250], temp[1300];
    if (pe_mod_path(mods, sizeof mods, "mods")) return -1;
    snprintf(dir, sizeof dir, "%s/.installed", mods);
    if (!SDL_CreateDirectory(dir)) return -1;
    snprintf(path, sizeof path, "%s/%s__%s.ver", dir, pkg->owner, pkg->repo);
    snprintf(temp, sizeof temp, "%s.tmp", path);
    FILE *fp = fopen(temp, "wb");
    if (!fp) return -1;
    int ok = fprintf(fp, "%s\n", pkg->tag) > 0;
    for (int i = 0; ok && i < pkg->count; i++)
        ok = fprintf(fp, "%s\n", pkg->files[i]) > 0;
    if (fclose(fp)) ok = 0;
    if (ok && SDL_RenamePath(temp, path)) return 0;
    SDL_RemovePath(temp);
    return -1;
}

/* ---- curl helpers ---- */

typedef struct { char *data; size_t len, cap; } MemBuf;
static size_t write_mem(void *ptr, size_t size, size_t nmemb, void *ud) {
    MemBuf *b = ud;
    size_t add = size * nmemb;
    if (SDL_GetAtomicInt(&s_cancel) || add > 4u * 1024u * 1024u - b->len) return 0;
    if (b->len + add + 1 > b->cap) {
        size_t nc = b->cap ? b->cap * 2 : 8192;
        while (nc < b->len + add + 1) nc *= 2;
        char *p = realloc(b->data, nc);
        if (!p) return 0;
        b->data = p; b->cap = nc;
    }
    memcpy(b->data + b->len, ptr, add);
    b->len += add;
    b->data[b->len] = 0;
    return add;
}

static int curl_get_mem(const char *url, MemBuf *out, char *err, size_t en) {
    memset(out, 0, sizeof *out);
    CURL *c = curl_easy_init();
    if (!c) { snprintf(err, en, "curl init failed"); return -1; }
    curl_easy_setopt(c, CURLOPT_URL, url);
    curl_easy_setopt(c, CURLOPT_USERAGENT, "parasite-eve-pc-mod-updater/1.0");
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, "https");
    curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS_STR, "https");
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(c, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 20L);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, write_mem);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, out);
    CURLcode rc = curl_easy_perform(c);
    long code = 0;
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
    curl_easy_cleanup(c);
    if (rc != CURLE_OK) {
        snprintf(err, en, "network error: %s", curl_easy_strerror(rc));
        free(out->data); memset(out, 0, sizeof *out);
        return -1;
    }
    if (!out->len || code < 200 || code >= 300) {
        snprintf(err, en, "HTTP %ld", code);
        free(out->data); memset(out, 0, sizeof *out);
        return -1;
    }
    return 0;
}

static size_t write_file_cb(void *ptr, size_t size, size_t nmemb, void *ud) {
    return fwrite(ptr, 1, size * nmemb, (FILE *)ud);
}
static int progress_cb(void *ud, curl_off_t dltotal, curl_off_t dlnow, curl_off_t ult, curl_off_t uln) {
    (void)ud; (void)ult; (void)uln;
    if (SDL_GetAtomicInt(&s_cancel) || dlnow > MAX_ZIP_BYTES || dltotal > MAX_ZIP_BYTES) return 1;
    if (dltotal > 0) {
        int pct = (int)((dlnow * 100) / dltotal);
        char msg[80];
        snprintf(msg, sizeof msg, "Downloading... %d%%", pct);
        set_status(msg);
    }
    return 0;
}

static int curl_get_file(const char *url, const char *dest, char *err, size_t en) {
    FILE *fp = fopen(dest, "wb");
    if (!fp) { snprintf(err, en, "cannot write temp file"); return -1; }
    CURL *c = curl_easy_init();
    if (!c) { fclose(fp); remove(dest); snprintf(err, en, "curl init failed"); return -1; }
    curl_easy_setopt(c, CURLOPT_URL, url);
    curl_easy_setopt(c, CURLOPT_USERAGENT, "parasite-eve-pc-mod-updater/1.0");
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, "https");
    curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS_STR, "https");
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(c, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 120L);
    curl_easy_setopt(c, CURLOPT_MAXFILESIZE_LARGE, (curl_off_t)MAX_ZIP_BYTES);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, write_file_cb);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, fp);
    curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, progress_cb);
    CURLcode rc = curl_easy_perform(c);
    long code = 0;
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
    curl_easy_cleanup(c);
    int failed = fclose(fp);
    if (failed || rc != CURLE_OK || code < 200 || code >= 300) {
        remove(dest);
        if (failed) snprintf(err, en, "could not write the download");
        else if (rc != CURLE_OK) snprintf(err, en, "download error: %s", curl_easy_strerror(rc));
        else snprintf(err, en, "HTTP %ld", code);
        return -1;
    }
    return 0;
}

/* ---- background check & install workers ---- */

static int query_latest_release(const char *owner, const char *repo,
                                char *tag, size_t tn,
                                char *asset_name, size_t an,
                                char *asset_url, size_t aun,
                                char *sums_url, size_t sun,
                                char *err, size_t en) {
    if (s_up.direct) {
        const char *name = strrchr(s_up.source, '/') + 1;
        SDL_strlcpy(asset_name, name, an);
        SDL_strlcpy(asset_url, s_up.source, aun);
        snprintf(sums_url, sun, "%.*sSHA256SUMS", (int)(name - s_up.source), s_up.source);
        MemBuf sums;
        if (curl_get_mem(sums_url, &sums, err, en)) return -1;
        char hash[65];
        int missing = pe_plugin_updater_find_sha256(sums.data, name, hash);
        free(sums.data);
        if (missing) {
            snprintf(err, en, "No checksum for this download");
            return -1;
        }
        snprintf(tag, tn, "%.16s", hash);
        return 0;
    }
    const char *suffix = pe_plugin_updater_platform_suffix();
    if (!suffix) {
        snprintf(err, en, "Unsupported platform");
        return -1;
    }
    char url[320];
    snprintf(url, sizeof url, "https://api.github.com/repos/%s/%s/releases/latest", owner, repo);
    MemBuf mb;
    if (curl_get_mem(url, &mb, err, en)) return -1;
    cJSON *root = cJSON_Parse(mb.data);
    free(mb.data);
    if (!root) { snprintf(err, en, "invalid JSON from GitHub"); return -1; }

    const cJSON *jtag = cJSON_GetObjectItemCaseSensitive(root, "tag_name");
    const cJSON *assets = cJSON_GetObjectItemCaseSensitive(root, "assets");
    if (!cJSON_IsString(jtag) || !valid_tag(jtag->valuestring) || !cJSON_IsArray(assets)) {
        cJSON_Delete(root);
        snprintf(err, en, "no release assets found");
        return -1;
    }
    snprintf(tag, tn, "%s", jtag->valuestring);
    asset_name[0] = asset_url[0] = sums_url[0] = 0;
    int best = 0, ambiguous = 0;
    const cJSON *a = NULL;
    cJSON_ArrayForEach(a, assets) {
        const cJSON *nm = cJSON_GetObjectItemCaseSensitive(a, "name");
        const cJSON *dl = cJSON_GetObjectItemCaseSensitive(a, "browser_download_url");
        if (!cJSON_IsString(nm) || !cJSON_IsString(dl) ||
            strncmp(dl->valuestring, "https://github.com/", 19) || strlen(dl->valuestring) >= aun ||
            strlen(dl->valuestring) >= sun || strlen(nm->valuestring) >= an) continue;
        if (!strcmp(nm->valuestring, "SHA256SUMS") || !strcmp(nm->valuestring, "SHA256SUMS.txt"))
            snprintf(sums_url, sun, "%s", dl->valuestring);
        else {
            const char *name = nm->valuestring;
            int rank = ends_with_ci(name, suffix) ? 2 : ends_with_ci(name, ".pemod") ? 1 : 0;
            if (!rank && ends_with_ci(name, ".zip") &&
                !ends_with_ci(name, "-windows.zip") && !ends_with_ci(name, "-macos.zip") &&
                !ends_with_ci(name, "-linux.zip") && !ends_with_ci(name, "-linux-arm64.zip")) rank = 1;
            if (!rank || rank < best) continue;
            if (rank == best) { ambiguous = 1; continue; }
            best = rank;
            ambiguous = 0;
            snprintf(asset_name, an, "%s", nm->valuestring);
            snprintf(asset_url, aun, "%s", dl->valuestring);
        }
    }
    cJSON_Delete(root);
    if (ambiguous) {
        snprintf(err, en, "Multiple packages. Paste the exact download URL.");
        return -1;
    }
    if (!asset_url[0]) {
        snprintf(err, en, "No %s asset in %s", suffix, tag);
        return -1;
    }
    if (!sums_url[0]) {
        snprintf(err, en, "Missing SHA256SUMS");
        return -1;
    }
    return 0;
}

static int check_worker(void *ud) {
    (void)ud;
    char owner[64], repo[64], installed[64];
    int silent = 0;
    SDL_LockMutex(s_up.mu);
    snprintf(owner, sizeof owner, "%s", s_up.owner);
    snprintf(repo, sizeof repo, "%s", s_up.repo);
    snprintf(installed, sizeof installed, "%s", s_up.installed_tag);
    silent = s_up.silent_check;
    s_up.check_failed = 0;
    s_up.latest_tag[0] = s_up.asset_name[0] = 0;
    s_up.asset_url[0] = s_up.sums_url[0] = 0;
    SDL_UnlockMutex(s_up.mu);

    set_status("Checking for updates...");
    char tag[64], aname[128], aurl[URL_SIZE], surl[URL_SIZE], err[128] = "";
    if (query_latest_release(owner, repo, tag, sizeof tag, aname, sizeof aname,
                             aurl, sizeof aurl, surl, sizeof surl, err, sizeof err)) {
        char msg[160];
        snprintf(msg, sizeof msg, "Check failed: %s", err);
        set_status(msg);
        if (!silent) queue_toast(msg);
        SDL_LockMutex(s_up.mu);
        s_up.check_failed = 1;
        s_up.busy = 0;
        SDL_UnlockMutex(s_up.mu);
        return 0;
    }

    SDL_LockMutex(s_up.mu);
    snprintf(s_up.latest_tag, sizeof s_up.latest_tag, "%s", tag);
    snprintf(s_up.asset_name, sizeof s_up.asset_name, "%s", aname);
    snprintf(s_up.asset_url, sizeof s_up.asset_url, "%s", aurl);
    snprintf(s_up.sums_url, sizeof s_up.sums_url, "%s", surl);
    const int up_to_date = installed[0] && !strcmp(installed, tag);

    if (up_to_date)
        snprintf(s_up.status, sizeof s_up.status, "Up to date (%s)", tag);
    else if (installed[0])
        snprintf(s_up.status, sizeof s_up.status, "Update available: %s (installed: %s)", tag, installed);
    else
        snprintf(s_up.status, sizeof s_up.status, "Latest: %s (ready to install)", tag);
    s_up.busy = 0;
    SDL_UnlockMutex(s_up.mu);

    if (!up_to_date && installed[0]) {
        char t[256];
        snprintf(t, sizeof t, "Mod update available: %.80s %.60s (F1 > Manage mods)", aname, tag);
        queue_toast(t);
    } else if (!silent) {
        char t[256];
        snprintf(t, sizeof t, "%.100s: %.60s", aname, up_to_date ? "up to date" : tag);
        queue_toast(t);
    }
    return 0;
}

static int install_worker(void *ud) {
    (void)ud;
    char owner[64], repo[64], tag[64], aname[128], aurl[URL_SIZE], surl[URL_SIZE], err[128] = "";
    SDL_LockMutex(s_up.mu);
    snprintf(owner, sizeof owner, "%s", s_up.owner);
    snprintf(repo, sizeof repo, "%s", s_up.repo);
    snprintf(tag, sizeof tag, "%s", s_up.latest_tag);
    snprintf(aname, sizeof aname, "%s", s_up.asset_name);
    snprintf(aurl, sizeof aurl, "%s", s_up.asset_url);
    snprintf(surl, sizeof surl, "%s", s_up.sums_url);
    SDL_UnlockMutex(s_up.mu);

    char mods_dir[1024], zip_path[1200];
    if (pe_mod_path(mods_dir, sizeof mods_dir, "mods") || !SDL_CreateDirectory(mods_dir)) {
        set_status("Install failed: cannot create mods folder");
        SDL_LockMutex(s_up.mu); s_up.busy = 0; SDL_UnlockMutex(s_up.mu);
        return 0;
    }
    snprintf(zip_path, sizeof zip_path, "%s/.download.zip", mods_dir);

    set_status("Downloading release...");
    if (curl_get_file(aurl, zip_path, err, sizeof err)) {
        char msg[160];
        snprintf(msg, sizeof msg, "Download failed: %s", err);
        set_status(msg); queue_toast(msg);
        SDL_LockMutex(s_up.mu); s_up.busy = 0; SDL_UnlockMutex(s_up.mu);
        return 0;
    }

    set_status("Checking and unpacking the download...");
    MemBuf sums;
    const int fetched = !curl_get_mem(surl, &sums, err, sizeof err);
    int result = -1;
    if (fetched) {
        char hash[65];
        if (!SDL_GetAtomicInt(&s_cancel) && (!s_up.direct ||
            (!pe_plugin_updater_find_sha256(sums.data, aname, hash) && !strncmp(tag, hash, 16))))
            result = pe_plugin_updater_stage(zip_path, sums.data, aname, owner, repo, tag);
        free(sums.data);
    }
    SDL_RemovePath(zip_path);
    if (result) {
        char conflict[200];
        snprintf(conflict, sizeof conflict, "%s is already in mods. Move it away first", s_conflict);
        const char *message = !fetched ? "Could not download SHA256SUMS" :
                              result == -1 ? "Download does not match its SHA-256" :
                              result == -3 ? conflict :
                              result == -4 ? NATIVE_REFUSED :
                              "Incomplete archive or staging error";
        set_status(message);
        queue_toast(message);
        SDL_LockMutex(s_up.mu);
        s_up.busy = 0;
        SDL_UnlockMutex(s_up.mu);
        return 0;
    }

    SDL_LockMutex(s_up.mu);
    snprintf(s_up.latest_tag, sizeof s_up.latest_tag, "%s", tag);
    SDL_strlcpy(s_up.asset_name, aname, sizeof s_up.asset_name);
    s_up.staged = 1;
    snprintf(s_up.status, sizeof s_up.status, "Staged %s. Restart PE to install.", tag);
    s_up.busy = 0;
    SDL_UnlockMutex(s_up.mu);

    char msg[256];
    snprintf(msg, sizeof msg, "%.90s %.60s ready. Restart PE to install.", aname, tag);
    queue_toast(msg);
    return 0;
}

/* ---- F1 menu callbacks ---- */

static void start_worker(SDL_ThreadFunction fn, const char *name) {
    SDL_LockMutex(s_up.mu);
    if (!s_up.source[0]) { SDL_UnlockMutex(s_up.mu); pe_toast("Paste a mod URL first"); return; }
    if (s_up.busy || s_up.staged) { SDL_UnlockMutex(s_up.mu); pe_toast("Finish the current update or restart PE"); return; }
    s_up.busy = 1;
    SDL_Thread *old = s_up.thread;
    s_up.thread = NULL;
    SDL_UnlockMutex(s_up.mu);
    if (old) SDL_WaitThread(old, NULL);
    SDL_Thread *t = SDL_CreateThread(fn, name, NULL);
    SDL_LockMutex(s_up.mu);
    if (t) s_up.thread = t;
    else {
        s_up.busy = 0;
        SDL_strlcpy(s_up.status, "Could not start the updater", sizeof s_up.status);
    }
    SDL_UnlockMutex(s_up.mu);
}

static void text_status(char *out, unsigned size) {
    SDL_LockMutex(s_up.mu);
    snprintf(out, size, "%s", s_up.status[0] ? s_up.status : "Ready");
    SDL_UnlockMutex(s_up.mu);
}

static void text_installed(char *out, unsigned size) {
    SDL_LockMutex(s_up.mu);
    const char *version = s_up.installed_tag[0] ? s_up.installed_tag : "None";
    SDL_strlcpy(out, version, size);
    SDL_UnlockMutex(s_up.mu);
}

static void text_available(char *out, unsigned size) {
    SDL_LockMutex(s_up.mu);
    const char *version = s_up.latest_tag[0] ? s_up.latest_tag :
                          s_up.busy ? "Checking..." : s_up.check_failed ? "Check failed" : "Not checked";
    SDL_strlcpy(out, version, size);
    SDL_UnlockMutex(s_up.mu);
}

static void text_source(char *out, unsigned size) {
    SDL_LockMutex(s_up.mu);
    SDL_strlcpy(out, s_up.source[0] ? s_up.source : "No source selected", size);
    SDL_UnlockMutex(s_up.mu);
}

static void act_paste_url(void) {
    char *clip = SDL_GetClipboardText();
    if (!clip || !*clip) {
        SDL_free(clip);
        pe_toast("Copy a mod URL first");
        return;
    }
    SDL_LockMutex(s_up.mu);
    const int locked = s_up.busy || s_up.staged;
    const int invalid = !locked && select_source(clip);
    SDL_free(clip);
    if (!locked && !invalid) {
        save_source();
        s_up.silent_check = 0;
    }
    SDL_UnlockMutex(s_up.mu);
    if (locked) { pe_toast("Finish the current update or restart PE"); return; }
    if (invalid == -2) { pe_toast(NATIVE_REFUSED); return; }
    if (invalid) { pe_toast("Use a GitHub repo or HTTPS mod download URL"); return; }
    start_worker(check_worker, "pe_mod_check");
}

static void act_check(void) {
    SDL_LockMutex(s_up.mu);
    s_up.silent_check = 0;
    SDL_UnlockMutex(s_up.mu);
    start_worker(check_worker, "pe_mod_check");
}

static void act_install(void) {
    char title[256], help[256];
    SDL_LockMutex(s_up.mu);
    const int busy = s_up.busy || s_up.staged;
    const int selected = s_up.source[0] != 0;
    const int checked = s_up.latest_tag[0] != 0;
    const char *version = s_up.latest_tag;
    const char *name = s_up.direct ? strrchr(s_up.source, '/') + 1 : s_up.repo;
    snprintf(title, sizeof title, "%s %.120s %.60s?", s_up.installed_tag[0] ? "Update" : "Install", name, version);
    snprintf(help, sizeof help, "Source: %.135s. The checksum shows the download is intact, not who made it. Only install mods you trust.", s_up.source);
    SDL_UnlockMutex(s_up.mu);
    if (!selected) { pe_toast("Paste a mod URL first"); return; }
    if (busy) { pe_toast("Mod updater is busy"); return; }
    if (!checked) { pe_toast("Check for updates first"); return; }
    if (pe_menu_confirm(title, help) != 1) return;
    const int enable = !pe_mod_core_all(0) &&
        pe_menu_confirm("Enable mods after download?", "This enables all selected mods on restart.") == 1;
    SDL_LockMutex(s_up.mu);
    s_up.enable_after_install = enable;
    SDL_UnlockMutex(s_up.mu);
    start_worker(install_worker, "pe_mod_install");
}

static void act_uninstall(void) {
    SDL_LockMutex(s_up.mu);
    const int busy = s_up.busy || s_up.staged;
    SDL_UnlockMutex(s_up.mu);
    if (busy) { pe_toast("Finish the pending operation first"); return; }
    if (!s_up.source[0]) { pe_toast("Paste a mod URL first"); return; }
    char title[180];
    snprintf(title, sizeof title, "Uninstall %.120s on restart?", s_up.direct ? strrchr(s_up.source, '/') + 1 : s_up.repo);
    if (pe_menu_confirm(title, "Removes the files recorded for this source. Your saves stay in place.") != 1) return;
    if (pe_plugin_updater_stage_uninstall(s_up.owner, s_up.repo)) {
        pe_toast("Could not stage removal. Check for a PE-managed installation.");
        return;
    }
    SDL_LockMutex(s_up.mu);
    s_up.staged = 1;
    SDL_UnlockMutex(s_up.mu);
    set_status("Removal staged. Restart PE.");
}

static void updater_tick(void) {
    if (!s_up.mu) return;
    char toast[180] = "";
    SDL_LockMutex(s_up.mu);
    const int enable = s_up.staged && s_up.enable_after_install;
    if (enable) s_up.enable_after_install = 0;
    if (s_up.pending_toast[0]) {
        snprintf(toast, sizeof toast, "%s", s_up.pending_toast);
        s_up.pending_toast[0] = 0;
    }
    SDL_UnlockMutex(s_up.mu);
    if (enable) {
        pe_mod_core_request_all(1);
        pe_mod_manage_refresh();
        pe_menu_save_settings();
    }
    if (toast[0]) pe_toast(toast);
}

void pe_plugin_updater_shutdown(void) {
    if (!s_up.mu) return;
    SDL_SetAtomicInt(&s_cancel, 1);
    if (s_up.thread) SDL_WaitThread(s_up.thread, NULL);
    if (s_up.staged && s_up.enable_after_install) updater_tick();
    SDL_DestroyMutex(s_up.mu);
    memset(&s_up, 0, sizeof s_up);
    curl_global_cleanup();
}

void pe_plugin_updater_register_menu(void) {
    if (s_up.mu || curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) return;
    s_up.mu = SDL_CreateMutex();
    if (!s_up.mu) { curl_global_cleanup(); return; }
    SDL_SetAtomicInt(&s_cancel, 0);
    load_source();
    if (pending_failed) {
        s_up.staged = 1;
        set_status("Pending operation failed. Check the mods folder and restart PE.");
    } else set_status(s_up.source[0] ? "Ready to check for updates" : "Paste a mod URL to begin");

    pe_menu_begin(PE_MENU_MANAGE);
    pe_menu_page(SUBPAGE, "Install, update or remove mods. Restart PE to apply changes.", 10);
    pe_menu_register_info(SUBPAGE, "Installed", "Version or checksum for this source.", text_installed);
    pe_menu_register_info(SUBPAGE, "Available", "Version or checksum from the last check.", text_available);
    pe_menu_register_info(SUBPAGE, "Status", "Current download or update check state.", text_status);
    pe_menu_register_info(SUBPAGE, "Source", "Selected mod URL.", text_source);
    pe_menu_register_action(SUBPAGE, "Paste mod URL",
                            "Paste a GitHub repository or a direct HTTPS link to a ZIP or .pemod. Mods with native code are refused.",
                            act_paste_url);
    pe_menu_register_action(SUBPAGE, "Check for updates",
                            "Check the selected source for a new version.", act_check);
    pe_menu_register_action(SUBPAGE, "Install / Update",
                            "Downloads the selected release and compares it with its checksum. Restart PE to install.", act_install);
    pe_menu_register_action(SUBPAGE, "Uninstall mod",
                            "Remove the selected mod on restart.", act_uninstall);
    pe_menu_register_toggle_key(SUBPAGE, "mods.auto_check", "Check at startup",
                                "Check the selected source in the background when the game starts.",
                                &s_auto_check, NULL);
    pe_menu_register_tick(updater_tick);
    pe_menu_begin(0);

    if (s_auto_check && s_up.source[0] && !pending_failed) {
        SDL_LockMutex(s_up.mu);
        s_up.silent_check = 1;
        SDL_UnlockMutex(s_up.mu);
        start_worker(check_worker, "pe_mod_autocheck");
    }
}
