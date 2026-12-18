/* A test's scratch folder, emptied before the test fills it: folders under the build directory outlive a
 * run, and a store scanned from another disc (PE_TEST_RE2_DISC 1 then 2) would add that disc's files. */
#ifndef PE_TEST_TREE_H
#define PE_TEST_TREE_H

#include <SDL3/SDL.h>
#include <stdio.h>

static void pe_test_remove_tree(const char *path) {
    SDL_PathInfo info;
    if (!SDL_GetPathInfo(path, &info)) return;
    if (info.type == SDL_PATHTYPE_DIRECTORY) {
        int count = 0;
        char **list = SDL_GlobDirectory(path, NULL, 0, &count);
        for (int i = 0; list && i < count; ++i) {
            char child[1200];
            snprintf(child, sizeof child, "%s/%s", path, list[i]);
            pe_test_remove_tree(child);
        }
        SDL_free(list);
    }
    SDL_RemovePath(path);
}

#endif
