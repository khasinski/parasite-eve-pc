/* GitHub Release mod/plugin auto-installer & updater (F1 > Manage mods > Install & update).
 * Desktop-only (PE_PLUGIN_UPDATER=1): uses libcurl, cJSON, and miniz already linked into PE PC.
 * Downloads platform zips from GitHub Releases, requires SHA256SUMS, extracts
 * *.pemod and platform native plugins (*.so / *.dll / *.dylib) into mods/.pending/, and swaps
 * them into mods/ on startup before SDL_LoadObject so locked DLLs update cleanly. */
#include "pe_plugin_updater.h"

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#ifdef _WIN32
#define RECT HostWinRect
#define byte HostWinByte
#define u_long HostWinULong
#ifdef __MINGW32__
#ifndef _BSDTYPES_DEFINED
#define _BSDTYPES_DEFINED
typedef unsigned long HostWinULong;
typedef unsigned long long u_int64;
#endif
#endif
#endif
#include <curl/curl.h>
#ifdef _WIN32
#undef RECT
#undef byte
#undef u_long
#undef DrawText
#undef s_addr
#endif

#include <cJSON.h>
#include <miniz.h>

#include "pe_mod_host.h"
#include "pe_mod_core.h"
#include "pe_imp.h"
#include "pe_mod_menu.h"

#define DEFAULT_REPO "sirebacon/re-play"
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
    if (!strncmp(p, "https://", 8)) p += 8;
    else if (!strncmp(p, "http://", 7)) p += 7;
    if (!strncmp(p, "www.", 4)) p += 4;
    if (!strncmp(p, "github.com/", 11)) p += 11;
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
    if (ends_with_ci(base, ".pemod")) return base;
#if defined(_WIN32)
    if (ends_with_ci(base, ".dll")) return base;
#elif defined(__APPLE__)
    if (ends_with_ci(base, ".dylib")) return base;
#else
    if (ends_with_ci(base, ".so")) return base;
#endif
    return NULL;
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

static int is_replay(const char *owner, const char *repo) {
    return !SDL_strcasecmp(owner, "sirebacon") && !SDL_strcasecmp(repo, "re-play");
}

static const char *replay_plugin(void) {
#if defined(_WIN32)
    return "re_play.dll";
#elif defined(__APPLE__)
    return "re_play.dylib";
#else
    return "re_play.so";
#endif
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

static int complete(const Package *pkg) {
    if (!is_replay(pkg->owner, pkg->repo)) return pkg->count > 0;
    int plugin = 0, addon = 0;
    for (int i = 0; i < pkg->count; i++) {
        plugin |= !strcmp(pkg->files[i], replay_plugin());
        addon |= !strcmp(pkg->files[i], "resident-evil.pemod");
    }
    return pkg->count == 2 && plugin && addon;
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
    return ok && complete(pkg) ? 0 : -1;
}

static int file_exists(const char *path) {
    SDL_PathInfo info;
    return SDL_GetPathInfo(path, &info) && info.type == SDL_PATHTYPE_FILE;
}

static int stage_release(const char *zip, const char *mods, Package *pkg) {
    char dir[1100], pending[1100], path[1400];
    snprintf(dir, sizeof dir, "%s/.pending-%llu", mods, (unsigned long long)SDL_GetTicksNS());
    snprintf(pending, sizeof pending, "%s/.pending", mods);
    SDL_PathInfo info;
    if (SDL_GetPathInfo(pending, &info) || SDL_GetPathInfo(dir, &info) || !SDL_CreateDirectory(dir)) return -1;
    mz_zip_archive z = {0};
    if (!mz_zip_reader_init_file(&z, zip, 0)) { SDL_RemovePath(dir); return -1; }
    int ok = 1;
    uint64_t total = 0;
    for (mz_uint i = 0; ok && i < mz_zip_reader_get_num_files(&z); i++) {
        mz_zip_archive_file_stat st;
        if (!mz_zip_reader_file_stat(&z, i, &st)) { ok = 0; break; }
        if (st.m_is_directory) continue;
        const char *name = pe_plugin_updater_safe_mod_name(st.m_filename);
        if (!name) continue;
        if (is_replay(pkg->owner, pkg->repo) && strcmp(name, replay_plugin()) &&
            strcmp(name, "resident-evil.pemod")) continue;
        if (!st.m_uncomp_size || st.m_uncomp_size > MAX_ZIP_BYTES - total ||
            add_file(pkg, name)) { ok = 0; break; }
        total += st.m_uncomp_size;
        snprintf(path, sizeof path, "%s/%s", dir, name);
        ok = mz_zip_reader_extract_to_file(&z, i, path, 0);
    }
    mz_zip_reader_end(&z);
    snprintf(path, sizeof path, "%s/ready", dir);
    if (ok && complete(pkg)) {
        FILE *fp = fopen(path, "wb");
        ok = fp != NULL;
        if (fp) {
            ok = fprintf(fp, "%s/%s %s\n", pkg->owner, pkg->repo, pkg->tag) > 0;
            for (int i = 0; ok && i < pkg->count; i++)
                ok = fprintf(fp, "%s\n", pkg->files[i]) > 0;
            if (fclose(fp)) ok = 0;
        }
    } else ok = 0;
    if (ok && SDL_RenamePath(dir, pending)) return 0;
    SDL_RemovePath(path);
    for (int i = 0; i < pkg->count; i++) {
        snprintf(path, sizeof path, "%s/%s", dir, pkg->files[i]);
        SDL_RemovePath(path);
    }
    SDL_RemovePath(dir);
    return -1;
}

int pe_plugin_updater_stage(const char *zip, const char *sums, const char *archive,
                            const char *owner, const char *repo, const char *tag) {
    char expected[65], actual[65], mods[1024];
    Package pkg = {0};
    if (!valid_tag(tag) || !valid_tag(owner) || !valid_tag(repo) ||
        pe_plugin_updater_find_sha256(sums, archive, expected) ||
        pe_plugin_updater_sha256_file(zip, actual) || strcmp(expected, actual)) return -1;
    if (pe_mod_path(mods, sizeof mods, "mods") || !SDL_CreateDirectory(mods)) return -2;
    SDL_strlcpy(pkg.owner, owner, sizeof pkg.owner);
    SDL_strlcpy(pkg.repo, repo, sizeof pkg.repo);
    SDL_strlcpy(pkg.tag, tag, sizeof pkg.tag);
    return stage_release(zip, mods, &pkg) ? -2 : 0;
}

static int save_installed_tag(const Package *pkg);

/* Recover a previous interrupted swap before retrying it. A .new marker records that
 * no prior file existed. A .old file is the original, kept until the whole set commits. */
static int restore_pending(const char *mods, const char *dir, const Package *pkg) {
    char src[1400], dst[1400], old[1400], fresh[1400];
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
    return 0;
}

static int install_pending(const char *mods, const char *dir, const Package *pkg) {
    char src[1400], dst[1400], backup[1400], ready[1200];
    if (restore_pending(mods, dir, pkg)) return -1;
    for (int i = 0; i < pkg->count; i++) {
        SDL_PathInfo info;
        snprintf(src, sizeof src, "%s/%s", dir, pkg->files[i]);
        snprintf(dst, sizeof dst, "%s/%s", mods, pkg->files[i]);
        if (!SDL_GetPathInfo(src, &info) || info.type != SDL_PATHTYPE_FILE || !info.size ||
            (SDL_GetPathInfo(dst, &info) && info.type != SDL_PATHTYPE_FILE)) return -1;
    }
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
    if (save_installed_tag(pkg)) goto fail;
    snprintf(ready, sizeof ready, "%s/ready", dir);
    if (!SDL_RemovePath(ready)) return -1;
    for (int i = 0; i < pkg->count; i++) {
        snprintf(backup, sizeof backup, "%s/%s.old", dir, pkg->files[i]);
        SDL_RemovePath(backup);
        snprintf(backup, sizeof backup, "%s/%s.new", dir, pkg->files[i]);
        SDL_RemovePath(backup);
    }
    return 0;

fail:
    if (restore_pending(mods, dir, pkg)) pe_mod_log(NULL, "mod updater: rollback incomplete");
    return -1;
}

int pe_plugin_updater_stage_uninstall(void) {
    char mods[1024], dir[1100], marker[1200], version[1200];
    SDL_PathInfo info;
    if (pe_mod_path(mods, sizeof mods, "mods")) return -1;
    snprintf(version, sizeof version, "%s/.installed/sirebacon__re-play.ver", mods);
    if (!file_exists(version)) return -1;
    snprintf(dir, sizeof dir, "%s/.pending", mods);
    if (SDL_GetPathInfo(dir, &info) || !SDL_CreateDirectory(dir)) return -1;
    snprintf(marker, sizeof marker, "%s/uninstall", dir);
    if (SDL_SaveFile(marker, "remove", 6)) return 0;
    SDL_RemovePath(marker);
    SDL_RemovePath(dir);
    return -1;
}

/* Keep the files together until the removal commits. On restart, already moved
 * files are in the pending directory and the remaining files can be moved safely. */
static int uninstall_replay(const char *mods, const char *dir, const char *marker) {
    const char *files[] = { replay_plugin(), "resident-evil.pemod", ".installed/sirebacon__re-play.ver" };
    char original[3][1200], backup[3][1200], committed[1200];
    snprintf(committed, sizeof committed, "%s/removed", dir);
    for (int i = 0; i < 3; i++) {
        snprintf(original[i], sizeof original[i], "%s/%s", mods, files[i]);
        snprintf(backup[i], sizeof backup[i], "%s/removed-%d", dir, i);
    }
    if (file_exists(committed)) goto cleanup;
    for (int i = 0; i < 3; i++) {
        SDL_PathInfo info;
        if (!SDL_GetPathInfo(original[i], &info)) continue;
        if (info.type != SDL_PATHTYPE_FILE || file_exists(backup[i]) ||
            !SDL_RenamePath(original[i], backup[i])) goto rollback;
    }
    if (!SDL_RenamePath(marker, committed)) goto rollback;

cleanup:
    for (int i = 0; i < 3; i++)
        if (file_exists(backup[i]) && !SDL_RemovePath(backup[i])) return -1;
    if (!SDL_RemovePath(committed)) return -1;
    SDL_RemovePath(dir);
    return 0;

rollback:
    for (int i = 2; i >= 0; i--)
        if (file_exists(backup[i]) && !file_exists(original[i]))
            SDL_RenamePath(backup[i], original[i]);
    return -1;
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
        pending_failed = uninstall_replay(mods, dir, path);
        if (pending_failed) pe_mod_log(NULL, "mod updater: RE-Play uninstall failed");
        return;
    }
    snprintf(path, sizeof path, "%s/ready", dir);
    if (!file_exists(path)) return;
    Package pkg = {0};
    pending_failed = read_package(path, &pkg) || install_pending(mods, dir, &pkg);
    if (pending_failed) {
        pe_mod_log(NULL, "mod updater: pending installation failed");
        return;
    }
    SDL_RemovePath(dir);
    pe_mod_log(NULL, "mod updater: applied %s/%s %s", pkg.owner, pkg.repo, pkg.tag);
}

/* ---- persistent source & installed version ---- */

static int s_auto_check;
static int *s_allow_native;
static SDL_AtomicInt s_cancel;
static struct {
    SDL_Mutex *mu;
    SDL_Thread *thread;
    int busy;
    char owner[64], repo[64];
    char installed_tag[64];
    int manual_install;
    int check_failed;
    char latest_tag[64];
    char asset_name[128];
    char asset_url[512];
    char sums_url[512];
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

static void load_source_and_installed(void) {
    char mods_dir[1024], path[1200];
    if (pe_plugin_updater_parse_repo(DEFAULT_REPO, s_up.owner, sizeof s_up.owner, s_up.repo, sizeof s_up.repo))
        return;
    if (pe_mod_path(mods_dir, sizeof mods_dir, "mods")) return;
    if (snprintf(path, sizeof path, "%s/mod_source.txt", mods_dir) < (int)sizeof path) {
        FILE *fp = fopen(path, "r");
        if (fp) {
            char line[256] = "";
            if (fgets(line, sizeof line, fp)) {
                char o[64], r[64];
                if (!pe_plugin_updater_parse_repo(line, o, sizeof o, r, sizeof r))
                    snprintf(s_up.owner, sizeof s_up.owner, "%s", o),
                    snprintf(s_up.repo, sizeof s_up.repo, "%s", r);
            }
            fclose(fp);
        }
    }
    s_up.installed_tag[0] = 0;
    s_up.manual_install = 0;
    if (snprintf(path, sizeof path, "%s/.installed/%s__%s.ver", mods_dir, s_up.owner, s_up.repo) < (int)sizeof path) {
        FILE *fp = fopen(path, "r");
        if (fp) {
            if (fgets(s_up.installed_tag, sizeof s_up.installed_tag, fp)) {
                size_t l = strlen(s_up.installed_tag);
                while (l && isspace((unsigned char)s_up.installed_tag[l - 1])) s_up.installed_tag[--l] = 0;
            }
            fclose(fp);
        }
    }
    if (is_replay(s_up.owner, s_up.repo)) {
        snprintf(path, sizeof path, "%s/%s", mods_dir, replay_plugin());
        const int plugin = file_exists(path);
        snprintf(path, sizeof path, "%s/resident-evil.pemod", mods_dir);
        const int addon = file_exists(path);
        if (!plugin || !addon) s_up.installed_tag[0] = 0;
        s_up.manual_install = (plugin || addon) && !s_up.installed_tag[0];
    }
}

static void save_source(const char *owner, const char *repo) {
    char mods_dir[1024], path[1200];
    if (pe_mod_path(mods_dir, sizeof mods_dir, "mods")) return;
    SDL_CreateDirectory(mods_dir);
    if (snprintf(path, sizeof path, "%s/mod_source.txt", mods_dir) >= (int)sizeof path) return;
    FILE *fp = fopen(path, "w");
    if (fp) { fprintf(fp, "%s/%s\n", owner, repo); fclose(fp); }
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
        snprintf(err, en, "GitHub HTTP %ld", code);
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
    const char *pin = is_replay(owner, repo) ? SDL_getenv("RE_PLAY_VERSION") : NULL;
    if (pin && !*pin) pin = NULL;
    const char *suffix = pe_plugin_updater_platform_suffix();
    if (!suffix || (pin && !valid_tag(pin))) {
        snprintf(err, en, "%s", suffix ? "Invalid RE_PLAY_VERSION" : "Unsupported platform");
        return -1;
    }
    char url[320];
    snprintf(url, sizeof url, "https://api.github.com/repos/%s/%s/releases/%s%s", owner, repo,
             pin ? "tags/" : "latest", pin ? pin : "");
    MemBuf mb;
    if (curl_get_mem(url, &mb, err, en)) return -1;
    cJSON *root = cJSON_Parse(mb.data);
    free(mb.data);
    if (!root) { snprintf(err, en, "invalid JSON from GitHub"); return -1; }

    const cJSON *jtag = cJSON_GetObjectItemCaseSensitive(root, "tag_name");
    const cJSON *assets = cJSON_GetObjectItemCaseSensitive(root, "assets");
    if (!cJSON_IsString(jtag) || !valid_tag(jtag->valuestring) || (pin && strcmp(pin, jtag->valuestring)) || !cJSON_IsArray(assets)) {
        cJSON_Delete(root);
        snprintf(err, en, "no release assets found");
        return -1;
    }
    snprintf(tag, tn, "%s", jtag->valuestring);
    asset_name[0] = asset_url[0] = sums_url[0] = 0;
    char expected[128];
    snprintf(expected, sizeof expected, "RE-Play-%s%s", tag + (tag[0] == 'v'), suffix);

    const cJSON *a = NULL;
    cJSON_ArrayForEach(a, assets) {
        const cJSON *nm = cJSON_GetObjectItemCaseSensitive(a, "name");
        const cJSON *dl = cJSON_GetObjectItemCaseSensitive(a, "browser_download_url");
        if (!cJSON_IsString(nm) || !cJSON_IsString(dl) ||
            strncmp(dl->valuestring, "https://github.com/", 19) || strlen(dl->valuestring) >= aun ||
            strlen(dl->valuestring) >= sun || strlen(nm->valuestring) >= an) continue;
        if (!strcmp(nm->valuestring, "SHA256SUMS") || !strcmp(nm->valuestring, "SHA256SUMS.txt"))
            snprintf(sums_url, sun, "%s", dl->valuestring);
        else if (is_replay(owner, repo) ? !strcmp(nm->valuestring, expected) : ends_with_ci(nm->valuestring, suffix)) {
            if (*asset_url) {
                cJSON_Delete(root);
                snprintf(err, en, "Multiple matching release archives");
                return -1;
            }
            snprintf(asset_name, an, "%s", nm->valuestring);
            snprintf(asset_url, aun, "%s", dl->valuestring);
        }
    }
    cJSON_Delete(root);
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

    set_status("Checking GitHub releases...");
    char tag[64], aname[128], aurl[512], surl[512], err[128] = "";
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
        char t[180];
        snprintf(t, sizeof t, "Mod update available: %s/%s %s (F1 > Manage mods)", owner, repo, tag);
        queue_toast(t);
    } else if (!silent) {
        char t[180];
        snprintf(t, sizeof t, "%s/%s: %s", owner, repo, up_to_date ? "up to date" : tag);
        queue_toast(t);
    }
    return 0;
}

static int install_worker(void *ud) {
    (void)ud;
    char owner[64], repo[64], tag[64], aname[128], aurl[512], surl[512], err[128] = "";
    SDL_LockMutex(s_up.mu);
    snprintf(owner, sizeof owner, "%s", s_up.owner);
    snprintf(repo, sizeof repo, "%s", s_up.repo);
    snprintf(tag, sizeof tag, "%s", s_up.latest_tag);
    snprintf(aname, sizeof aname, "%s", s_up.asset_name);
    snprintf(aurl, sizeof aurl, "%s", s_up.asset_url);
    snprintf(surl, sizeof surl, "%s", s_up.sums_url);
    SDL_UnlockMutex(s_up.mu);

    if (!aurl[0] || !surl[0]) {
        set_status("Checking latest release...");
        if (query_latest_release(owner, repo, tag, sizeof tag, aname, sizeof aname,
                                 aurl, sizeof aurl, surl, sizeof surl, err, sizeof err)) {
            char msg[160];
            snprintf(msg, sizeof msg, "Install failed: %s", err);
            set_status(msg); queue_toast(msg);
            SDL_LockMutex(s_up.mu); s_up.busy = 0; SDL_UnlockMutex(s_up.mu);
            return 0;
        }
    }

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

    set_status("Verifying SHA-256 and staging files...");
    MemBuf sums;
    const int fetched = !curl_get_mem(surl, &sums, err, sizeof err);
    int result = -1;
    if (fetched) {
        if (!SDL_GetAtomicInt(&s_cancel))
            result = pe_plugin_updater_stage(zip_path, sums.data, aname, owner, repo, tag);
        free(sums.data);
    }
    SDL_RemovePath(zip_path);
    if (result) {
        const char *message = !fetched ? "Could not download SHA256SUMS" :
                              result == -1 ? "SHA-256 verification failed" :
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
    s_up.staged = 1;
    snprintf(s_up.status, sizeof s_up.status, "Staged %s. Restart PE to install.", tag);
    s_up.busy = 0;
    SDL_UnlockMutex(s_up.mu);

    char msg[180];
    snprintf(msg, sizeof msg, "%s/%s %s ready. Restart PE to install.", owner, repo, tag);
    queue_toast(msg);
    return 0;
}

/* ---- F1 menu callbacks ---- */

static void start_worker(SDL_ThreadFunction fn, const char *name) {
    SDL_LockMutex(s_up.mu);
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
    const char *version = s_up.installed_tag[0] ? s_up.installed_tag :
                          s_up.manual_install ? "Unknown version" : "None";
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
    snprintf(out, size, "%s/%s", s_up.owner, s_up.repo);
    SDL_UnlockMutex(s_up.mu);
}

static void act_paste_url(void) {
    char *clip = SDL_GetClipboardText();
    if (!clip || !*clip) {
        if (clip) SDL_free(clip);
        pe_toast("Clipboard is empty — copy a GitHub repo URL first");
        return;
    }
    char o[64], r[64];
    if (pe_plugin_updater_parse_repo(clip, o, sizeof o, r, sizeof r)) {
        SDL_free(clip);
        pe_toast("Clipboard is not a GitHub repo URL (e.g. github.com/owner/repo)");
        return;
    }
    SDL_free(clip);
    SDL_LockMutex(s_up.mu);
    const int locked = s_up.busy || s_up.staged;
    SDL_UnlockMutex(s_up.mu);
    if (locked) { pe_toast("Finish the current update or restart PE"); return; }
    save_source(o, r);
    SDL_LockMutex(s_up.mu);
    snprintf(s_up.owner, sizeof s_up.owner, "%s", o);
    snprintf(s_up.repo, sizeof s_up.repo, "%s", r);
    s_up.latest_tag[0] = s_up.asset_url[0] = s_up.sums_url[0] = 0;
    s_up.silent_check = 0;
    SDL_UnlockMutex(s_up.mu);
    SDL_LockMutex(s_up.mu);
    load_source_and_installed();
    SDL_UnlockMutex(s_up.mu);
    start_worker(check_worker, "pe_mod_check");
}

static void act_check(void) {
    SDL_LockMutex(s_up.mu);
    s_up.silent_check = 0;
    SDL_UnlockMutex(s_up.mu);
    start_worker(check_worker, "pe_mod_check");
}

static void act_install(void) {
    char title[220], help[220];
    SDL_LockMutex(s_up.mu);
    const int busy = s_up.busy || s_up.staged;
    const char *pin = is_replay(s_up.owner, s_up.repo) ? SDL_getenv("RE_PLAY_VERSION") : NULL;
    const char *selected = s_up.latest_tag[0] ? s_up.latest_tag : pin && *pin ? pin : "latest";
    snprintf(title, sizeof title, "%s %s/%s %s?", s_up.installed_tag[0] ? "Update" : "Install",
             s_up.owner, s_up.repo, selected);
    snprintf(help, sizeof help,
             "PE verifies SHA256SUMS and installs on restart. Only install native programs you trust. After an update, rescan your discs in Import.");
    SDL_UnlockMutex(s_up.mu);
    if (busy) { pe_toast("Mod updater is busy"); return; }
    if (pe_menu_confirm(title, help) != 1) return;
    const int enable = (!*s_allow_native || !pe_mod_core_all(0)) &&
        pe_menu_confirm("Enable mods and native plugins after download?",
                        "This allows all enabled mods and native programs in the mods folder to run on restart. "
                        "Only enable them if you trust all of them.") == 1;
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
    if (pe_menu_confirm("Uninstall RE-Play on restart?",
                        "Removes the RE-Play plugin and Resident Evil add-on installed by PE. "
                        "Your imported games and saves stay in place.") != 1) return;
    if (pe_plugin_updater_stage_uninstall()) {
        pe_toast("Could not stage removal. Check for a PE-managed installation.");
        return;
    }
    SDL_LockMutex(s_up.mu);
    s_up.staged = 1;
    SDL_UnlockMutex(s_up.mu);
    set_status("RE-Play removal staged. Restart PE.");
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
        *s_allow_native = 1;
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

void pe_plugin_updater_register_menu(int *allow_native) {
    if (s_up.mu || curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) return;
    s_up.mu = SDL_CreateMutex();
    if (!s_up.mu) { curl_global_cleanup(); return; }
    SDL_SetAtomicInt(&s_cancel, 0);
    s_allow_native = allow_native;
    load_source_and_installed();
    if (pending_failed) {
        s_up.staged = 1;
        set_status("Pending operation failed. Check the mods folder and restart PE.");
    } else set_status("Ready to check for a release");

    pe_menu_begin(PE_MENU_MANAGE);
    pe_menu_page(SUBPAGE, "Install RE-Play or check GitHub for updates. Restart PE to apply a verified release.", 10);
    pe_menu_register_info(SUBPAGE, "Installed", "Version installed for this repository.", text_installed);
    pe_menu_register_info(SUBPAGE, "Available", "Release found by the last check for this platform.", text_available);
    pe_menu_register_info(SUBPAGE, "Status", "Current download or update check state.", text_status);
    pe_menu_register_info(SUBPAGE, "GitHub repo", "Repository checked for releases (default: sirebacon/re-play).", text_source);
    pe_menu_register_action(SUBPAGE, "Paste GitHub URL",
                            "Reads a GitHub repo URL from your clipboard (e.g. https://github.com/sirebacon/re-play) and checks it.",
                            act_paste_url);
    pe_menu_register_action(SUBPAGE, "Check for updates",
                            "Queries GitHub Releases for the latest version.", act_check);
    pe_menu_register_action(SUBPAGE, "Install / Update",
                            "Downloads the selected release and verifies SHA256SUMS. Restart PE to install.", act_install);
    pe_menu_register_action(SUBPAGE, "Uninstall RE-Play",
                            "Remove a PE-managed RE-Play installation on restart.", act_uninstall);
    pe_menu_register_toggle_key(SUBPAGE, "mods.auto_check", "Check at startup",
                                "Automatically check GitHub Releases in the background when the game starts.",
                                &s_auto_check, NULL);
    pe_menu_register_tick(updater_tick);
    pe_menu_begin(0);

    if (s_auto_check && !pending_failed) {
        SDL_LockMutex(s_up.mu);
        s_up.silent_check = 1;
        SDL_UnlockMutex(s_up.mu);
        start_worker(check_worker, "pe_mod_autocheck");
    }
}
