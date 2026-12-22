/* See pe_hd_host.h. */
#include "pe_hd_host.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_mod_api.h"

#if defined(__has_include)
#if __has_include(<webp/decode.h>)
#include <webp/decode.h>
#define PE_HD_HAVE_WEBP 1
#endif
#endif

#define PE_HD_SIDE_MAX 8192

typedef struct ListCtx {
    void (*each)(void *ctx, const char *name, int is_dir);
    void *ctx;
    const char *dir;
} ListCtx;

static SDL_EnumerationResult list_one(void *user, const char *dirname, const char *fname) {
    ListCtx *l = user;
    char path[PE_HD_PATH_MAX];
    int w = snprintf(path, sizeof path, "%s%s", dirname, fname);
    SDL_PathInfo info;
    if (w > 0 && (size_t)w < sizeof path && SDL_GetPathInfo(path, &info) &&
        (info.type == SDL_PATHTYPE_DIRECTORY || info.type == SDL_PATHTYPE_FILE))
        l->each(l->ctx, fname, info.type == SDL_PATHTYPE_DIRECTORY);
    return SDL_ENUM_CONTINUE;
}

static int fs_list(void *user, const char *dir, void (*each)(void *, const char *, int), void *ctx) {
    (void)user;
    SDL_PathInfo info;
    if (!SDL_GetPathInfo(dir, &info) || info.type != SDL_PATHTYPE_DIRECTORY) return -1;
    ListCtx l = {each, ctx, dir};
    return SDL_EnumerateDirectory(dir, list_one, &l) ? 0 : -1;
}

static char *fs_read(void *user, const char *path, size_t max, size_t *len) {
    (void)user;
    SDL_PathInfo info;
    if (!SDL_GetPathInfo(path, &info) || info.type != SDL_PATHTYPE_FILE || info.size > max) return NULL;
    size_t n = 0;
    char *data = SDL_LoadFile(path, &n);
    if (!data) return NULL;
    if (n > max) {
        SDL_free(data);
        return NULL;
    }
    /* SDL_LoadFile NUL-terminates; hand back malloc'd memory, as PeHdFs says */
    char *copy = malloc(n + 1);
    if (copy) memcpy(copy, data, n), copy[n] = 0;
    SDL_free(data);
    if (copy && len) *len = n;
    return copy;
}

static const PeHdFs s_fs = {NULL, fs_list, fs_read};
const PeHdFs *pe_hd_host_fs(void) { return &s_fs; }

static int s_opened;

int pe_hd_host_open(void) {
    enum { ROOTS = 17 };
    static char store[ROOTS][PE_HD_PATH_MAX];
    const char *roots[ROOTS];
    int count = 0;
    const char *env = SDL_getenv("PE_HD_PACKS");
    if (env && *env) {
        const char *p = env;
        while (*p && count < ROOTS - 1) {
            size_t n = 0;
#ifdef _WIN32
            while (p[n] && p[n] != ';') n++;
#else
            while (p[n] && p[n] != ';' && p[n] != ':') n++;
#endif
            if (n && n < PE_HD_PATH_MAX) {
                memcpy(store[count], p, n);
                store[count][n] = 0;
                for (char *c = store[count]; *c; c++)
                    if (*c == '\\') *c = '/';
                roots[count] = store[count];
                count++;
            }
            p += n;
            if (*p) p++;
        }
    }
    if (pe_mod_path(store[count], sizeof store[count], "hd-packs") == 0) {
        for (char *c = store[count]; *c; c++)
            if (*c == '\\') *c = '/';
        roots[count] = store[count];
        count++;
    }
    int serving = pe_hd_open(&s_fs, roots, count);
    s_opened = 1;
    for (int i = 0; i < pe_hd_pack_count(); i++) {
        const PeHdPackInfo *p = pe_hd_pack_at(i);
        if (p->problem[0])
            pe_mod_log(NULL, "hd packs: %s (%s): left out: %s", p->id, p->root, p->problem);
        else
            pe_mod_log(NULL, "hd packs: %s \"%s\" %s by %s, priority %d, %u files, for %s%s%s", p->id, p->name,
                       p->version, p->author[0] ? p->author : "?", p->priority, p->entries, p->games[0],
                       p->game_count > 1 ? " and " : "", p->game_count > 1 ? p->games[1] : "");
    }
    for (int i = 0; i < pe_hd_problem_count(); i++) pe_mod_log(NULL, "hd packs: %s", pe_hd_problem_at(i));
    return serving;
}

void pe_hd_host_ensure(void) {
    if (!s_opened) pe_hd_host_open();
}

static int from_surface(SDL_Surface *s, PeImage *out, char *why, size_t n) {
    if (!s) {
        snprintf(why, n, "%s", SDL_GetError());
        return -1;
    }
    if (s->w <= 0 || s->h <= 0 || s->w > PE_HD_SIDE_MAX || s->h > PE_HD_SIDE_MAX) {
        snprintf(why, n, "picture is %dx%d", s->w, s->h);
        SDL_DestroySurface(s);
        return -1;
    }
    SDL_Surface *rgba = SDL_ConvertSurface(s, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(s);
    if (!rgba) {
        snprintf(why, n, "%s", SDL_GetError());
        return -1;
    }
    out->w = rgba->w, out->h = rgba->h;
    out->rgba = malloc((size_t)out->w * (size_t)out->h * 4);
    if (out->rgba)
        for (int y = 0; y < out->h; y++)
            memcpy(out->rgba + (size_t)y * out->w * 4, (uint8_t *)rgba->pixels + (size_t)y * rgba->pitch,
                   (size_t)out->w * 4);
    SDL_DestroySurface(rgba);
    if (!out->rgba) {
        snprintf(why, n, "out of memory");
        return -1;
    }
    return 0;
}

static int ends_with(const char *s, const char *end) {
    size_t a = strlen(s), b = strlen(end);
    return a >= b && !SDL_strcasecmp(s + a - b, end);
}

int pe_hd_host_load(const char *path, PeImage *out, char *why, size_t n) {
    char dummy[8];
    if (!why || !n) why = dummy, n = sizeof dummy;
    memset(out, 0, sizeof *out);
    if (ends_with(path, ".png")) return from_surface(SDL_LoadPNG(path), out, why, n);
    if (ends_with(path, ".bmp")) return from_surface(SDL_LoadBMP(path), out, why, n);
    if (ends_with(path, ".webp")) {
#ifdef PE_HD_HAVE_WEBP
        size_t len = 0;
        uint8_t *data = SDL_LoadFile(path, &len);
        int w = 0, h = 0;
        if (!data || !WebPGetInfo(data, len, &w, &h) || w <= 0 || h <= 0 || w > PE_HD_SIDE_MAX || h > PE_HD_SIDE_MAX) {
            SDL_free(data);
            snprintf(why, n, "not a readable WebP picture");
            return -1;
        }
        out->rgba = malloc((size_t)w * (size_t)h * 4);
        if (!out->rgba || !WebPDecodeRGBAInto(data, len, out->rgba, (size_t)w * (size_t)h * 4, w * 4)) {
            SDL_free(data);
            free(out->rgba);
            out->rgba = NULL;
            snprintf(why, n, "WebP picture didn't decode");
            return -1;
        }
        SDL_free(data);
        out->w = w, out->h = h;
        return 0;
#else
        snprintf(why, n, "this build reads no WebP pictures");
        return -1;
#endif
    }
    snprintf(why, n, "not a PNG, BMP or WebP picture");
    return -1;
}

const char *pe_hd_host_dump_dir(void) {
    const char *dir = SDL_getenv("PE_HD_DUMP");
    return dir && *dir ? dir : NULL;
}

int pe_hd_host_dump(const char *game, PeHdKind kind, const char *key, const uint8_t *rgba, int w, int h) {
    const char *dir = pe_hd_host_dump_dir();
    char path[PE_HD_PATH_MAX];
    if (!dir || !rgba || w <= 0 || h <= 0) return 0;
    if (pe_hd_dump_path(path, sizeof path, dir, game, kind, key, "png")) return -1;
    SDL_PathInfo info;
    if (SDL_GetPathInfo(path, &info)) return 0;   /* written already: keep it (a maker may have edited it) */
    char folder[PE_HD_PATH_MAX];
    snprintf(folder, sizeof folder, "%s", path);
    char *slash = strrchr(folder, '/');
    if (slash) *slash = 0;
    if (!SDL_CreateDirectory(folder)) return -1;
    SDL_Surface *s = SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_RGBA32, (void *)rgba, w * 4);
    if (!s) return -1;
    int ok = SDL_SavePNG(s, path);
    SDL_DestroySurface(s);
    if (ok) pe_mod_log(NULL, "hd packs: dumped %s", path);
    return ok ? 1 : -1;
}
