/* Story packs on disk (pe_re_story_files.h). */
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_mod_api.h"
#include "../../pe_re_story.h"
#include "pe_re_story_files.h"

enum { STORY_FILE_MAX = 1 << 20 };                 /* a pack file is text: this much is a mistake */
static int s_packs, s_problems;

static void problem(void *user, const char *file, int line, const char *what) {
    (void)user;
    pe_mod_log("pe_re_play", "story pack %s line %d: %s", file, line, what);
    s_problems++;
}

static int by_name(const void *a, const void *b) { return strcmp(*(const char *const *)a, *(const char *const *)b); }

static char **list(const char *folder, const char *pattern, int *count) {
    char **names = SDL_GlobDirectory(folder, pattern, SDL_GLOB_CASEINSENSITIVE, count);
    if (names) qsort(names, (size_t)*count, sizeof *names, by_name);
    else *count = 0;
    return names;
}

void pe_re_story_files_load(void) {
    char root[1100], store[1100], folder[1400], path[1700], shown[300];
    int packs = 0;
    s_packs = s_problems = 0;
    pe_re_story_begin();
    if (pe_mod_path(root, sizeof root, "re_story") || pe_mod_path(store, sizeof store, "import/store")) return;
    pe_re_story_folder(root);
    char **pack = list(root, "*", &packs);
    for (int p = 0; p < packs; p++) {
        SDL_PathInfo info;
        int files = 0;
        if (strchr(pack[p], '/') || pack[p][0] == '.') continue;
        snprintf(folder, sizeof folder, "%s/%s", root, pack[p]);
        if (!SDL_GetPathInfo(folder, &info) || info.type != SDL_PATHTYPE_DIRECTORY) continue;
        char **file = list(folder, "*.txt", &files);
        int took = 0;
        for (int f = 0; f < files; f++) {
            size_t size = 0;
            snprintf(shown, sizeof shown, "%s/%s", pack[p], file[f]);
            snprintf(path, sizeof path, "%s/%s", folder, file[f]);
            if (!SDL_GetPathInfo(path, &info) || info.type != SDL_PATHTYPE_FILE) continue;
            if (info.size > STORY_FILE_MAX) { problem(NULL, shown, 0, "this file is too large to be a pack"); continue; }
            char *text = SDL_LoadFile(path, &size);
            if (!text) { problem(NULL, shown, 0, "it can't be read"); continue; }
            took += pe_re_story_add(pack[p], shown, text, size, problem, NULL);
            SDL_free(text);
        }
        SDL_free(file);
        s_packs += took != 0;
    }
    SDL_free(pack);
    pe_re_story_end(store, problem, NULL);
    if (s_packs || s_problems) pe_mod_log("pe_re_play", "story packs: %d read, %d changes in use, %d problems", s_packs, pe_re_story_rules(), s_problems);
}

void pe_re_story_files_text(char *out, unsigned size) {
    if (!s_packs && !s_problems) snprintf(out, size, "None: a pack is a folder in re_story");
    else snprintf(out, size, "%d pack%s, %d changes, %d problem%s%s", s_packs, s_packs == 1 ? "" : "s", pe_re_story_rules(),
                  s_problems, s_problems == 1 ? "" : "s", s_problems ? " (see pe_mods.log)" : "");
}
