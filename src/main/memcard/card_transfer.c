/* Export card and the import folder (pe1/card_transfer.h). */
#include "pe1/card_transfer.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct CardExport {
    const char *dir;
    uint8_t *image;
    uint16_t used;      /* slot letters written */
    int count;
    char names[CARD_SLOTS][CARD_NAME_LENGTH + 1];
} CardExport;

static int is_save_name(const char *name) {
    return strlen(name) == CARD_NAME_LENGTH &&
           (Card_ClaimsSlot(name, g_CardProfileUsa.prefix) || Card_ClaimsSlot(name, g_CardProfileJapan.prefix));
}

static SDL_EnumerationResult SDLCALL Export_Entry(void *userdata, const char *dirname, const char *name) {
    CardExport *e = userdata;
    char path[4352];
    size_t size = 0;
    (void)dirname;
    if (!is_save_name(name)) return SDL_ENUM_CONTINUE;
    int letter = name[CARD_NAME_LENGTH - 1] - 'A';
    /* One save per letter, as the game lists them; when two claim one, the lower name, whatever
     * order the folder lists them in. */
    if ((e->used & (1u << letter)) && strcmp(name, e->names[letter]) > 0) return SDL_ENUM_CONTINUE;
    snprintf(path, sizeof(path), "%s%s", e->dir, name);
    uint8_t *block = SDL_LoadFile(path, &size);
    if (block && size == CARD_BLOCK_SIZE && block[0] == 'S' && block[1] == 'C') {
        CardModel_WriteSingle(e->image, letter, name);
        memcpy(e->image + (letter + 1) * CARD_BLOCK_SIZE, block, CARD_BLOCK_SIZE);
        if (!(e->used & (1u << letter))) ++e->count;
        e->used |= (uint16_t)(1u << letter);
        SDL_strlcpy(e->names[letter], name, sizeof(e->names[letter]));
    }
    SDL_free(block);
    return SDL_ENUM_CONTINUE;
}

int CardTransfer_ExportImage(const CardStore *store, int card, uint8_t out[CARD_IMAGE_SIZE]) {
    char dir[4224];
    if (card < 0 || card >= CARD_PORTS) return -1;
    CardModel_Blank(out);
    CardStore_CardDir(store, card, dir, sizeof(dir));
    if (!CardStore_Exists(dir)) return 0;
    CardExport *e = SDL_calloc(1, sizeof(*e));
    if (!e) return -1;
    e->dir = dir;
    e->image = out;
    int count = SDL_EnumerateDirectory(dir, Export_Entry, e) ? e->count : -1;
    SDL_free(e);
    return count;
}

int CardTransfer_InboxDir(const CardStore *store, char *out, size_t size) {
    int n = snprintf(out, size, "%simport%c", store->root, CardStore_Sep(store->root));
    if (n < 0 || (size_t)n >= size) return 0;
    return CardStore_Exists(out) || SDL_CreateDirectory(out);
}

typedef struct CardInbox {
    const char *dir;
    char (*names)[CARD_INBOX_NAME];
    int count, max;
} CardInbox;

static SDL_EnumerationResult SDLCALL Inbox_Entry(void *userdata, const char *dirname, const char *name) {
    CardInbox *in = userdata;
    char path[4352];
    SDL_PathInfo info;
    (void)dirname;
    if (name[0] == '.' || strlen(name) >= CARD_INBOX_NAME || in->count >= in->max) return SDL_ENUM_CONTINUE;
    snprintf(path, sizeof(path), "%s%s", in->dir, name);
    if (!SDL_GetPathInfo(path, &info) || info.type != SDL_PATHTYPE_FILE) return SDL_ENUM_CONTINUE;
    SDL_strlcpy(in->names[in->count++], name, CARD_INBOX_NAME);
    return SDL_ENUM_CONTINUE;
}

static int compare_names(const void *a, const void *b) { return strcmp(a, b); }

int CardTransfer_InboxList(const CardStore *store, char (*names)[CARD_INBOX_NAME], int max) {
    char dir[4224];
    if (max <= 0 || !CardTransfer_InboxDir(store, dir, sizeof(dir))) return 0;
    CardInbox in = {dir, names, 0, max};
    if (!SDL_EnumerateDirectory(dir, Inbox_Entry, &in)) return 0;
    qsort(names, (size_t)in.count, CARD_INBOX_NAME, compare_names);
    return in.count;
}

int CardTransfer_InboxDone(const CardStore *store, const char *name) {
    char dir[4224], from[4352], done[4352], to[4480];
    if (!name || !*name || name[0] == '.' || strchr(name, '/') || strchr(name, '\\') ||
        !CardTransfer_InboxDir(store, dir, sizeof(dir)))
        return 0;
    snprintf(from, sizeof(from), "%s%s", dir, name);
    snprintf(done, sizeof(done), "%simported%c", dir, CardStore_Sep(store->root));
    if (!CardStore_Exists(from) || (!CardStore_Exists(done) && !SDL_CreateDirectory(done))) return 0;
    snprintf(to, sizeof(to), "%s%s", done, name);
    for (int n = 2; CardStore_Exists(to) && n < 1000; ++n) snprintf(to, sizeof(to), "%s%s-%d", done, name, n);
    return !CardStore_Exists(to) && SDL_RenamePath(from, to);
}

int CardTransfer_InInbox(const CardStore *store, const char *path, const char **name) {
    char dir[4224];
    int n = snprintf(dir, sizeof(dir), "%simport%c", store->root, CardStore_Sep(store->root));
    if (!path || n <= 0 || (size_t)n >= sizeof(dir) || strncmp(path, dir, (size_t)n)) return 0;
    const char *rest = path + n;
    if (!*rest || strchr(rest, '/') || strchr(rest, '\\')) return 0;
    if (name) *name = rest;
    return 1;
}
