/* Slot history and Restore (pe1/card_history.h). */
#include "pe1/card_history.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* "<YYYYMMDD-HHMMSS>-<nn>-<save name>": sorts by time, nn tells two copies in one second apart. */
#define VERSION_TIME 15
#define VERSION_LENGTH (VERSION_TIME + 4 + CARD_NAME_LENGTH)

static int version_name(const char *file, char name[CARD_NAME_LENGTH + 1]) {
    if (!file || strlen(file) != VERSION_LENGTH || file[8] != '-' || file[VERSION_TIME] != '-' ||
        file[VERSION_TIME + 3] != '-') return 0;
    for (int i = 0; i < VERSION_TIME + 3; ++i)
        if (i != 8 && i != VERSION_TIME && (file[i] < '0' || file[i] > '9')) return 0;
    memcpy(name, file + VERSION_TIME + 4, CARD_NAME_LENGTH + 1);
    return name[CARD_NAME_LENGTH - 1] >= 'A' && name[CARD_NAME_LENGTH - 1] <= 'O';
}

static int64_t version_time(const char *file) {
    SDL_DateTime date;
    SDL_Time time;
    memset(&date, 0, sizeof(date));
    if (sscanf(file, "%4d%2d%2d-%2d%2d%2d", &date.year, &date.month, &date.day, &date.hour, &date.minute,
               &date.second) != 6) return 0;
    return SDL_DateTimeToTime(&date, &time) ? (int64_t)(time / SDL_NS_PER_SECOND) : 0;
}

typedef struct VersionList {
    char (*files)[VERSION_LENGTH + 1];
    int count, max;
} VersionList;

static SDL_EnumerationResult SDLCALL collect_version(void *userdata, const char *dirname, const char *file) {
    VersionList *list = userdata;
    char name[CARD_NAME_LENGTH + 1];
    (void)dirname;
    if (version_name(file, name) && list->count < list->max) memcpy(list->files[list->count++], file, VERSION_LENGTH + 1);
    return SDL_ENUM_CONTINUE;
}

static int SDLCALL compare_files(const void *a, const void *b) {
    return strncmp(a, b, VERSION_TIME + 3);     /* oldest first */
}

/* A slot's kept versions, oldest first. */
static int slot_versions(const char *dir, char (*files)[VERSION_LENGTH + 1], int max) {
    VersionList list = {files, 0, max};
    if (!CardStore_Exists(dir)) return 0;
    SDL_EnumerateDirectory(dir, collect_version, &list);
    SDL_qsort(files, (size_t)list.count, VERSION_LENGTH + 1, compare_files);
    return list.count;
}

static void slot_dir(const char *root, const char *label, int letter, char *out, size_t size) {
    char sep = CardStore_Sep(root);
    snprintf(out, size, "%shistory%cslots%c%s-%c%c", root, sep, sep, label, 'A' + letter, sep);
}

int CardHistory_KeepFile(const char *path) {
    static char files[64][VERSION_LENGTH + 1];
    char root[4096], label[8], name[CARD_NAME_LENGTH + 1], dir[4224], target[4352], newest[4352];
    SDL_DateTime date;
    if (!path) return 0;
    /* <root>/<bu00|bu10>/<save name> */
    size_t length = strlen(path), end = length;
    while (end && path[end - 1] != '/' && path[end - 1] != '\\') --end;
    if (length - end != CARD_NAME_LENGTH || end < 6) return 0;
    memcpy(name, path + end, CARD_NAME_LENGTH + 1);
    if (name[CARD_NAME_LENGTH - 1] < 'A' || name[CARD_NAME_LENGTH - 1] > 'O') return 0;
    size_t start = end - 1;
    while (start && path[start - 1] != '/' && path[start - 1] != '\\') --start;
    if (end - 1 - start != 4 || start >= sizeof(root)) return 0;
    memcpy(label, path + start, 4);
    label[4] = '\0';
    if (strcmp(label, "bu00") && strcmp(label, "bu10")) return 0;
    memcpy(root, path, start);
    root[start] = '\0';

    size_t size = 0;
    uint8_t *block = SDL_LoadFile(path, &size);
    if (!block || size != CARD_BLOCK_SIZE) { SDL_free(block); return 0; }
    slot_dir(root, label, name[CARD_NAME_LENGTH - 1] - 'A', dir, sizeof(dir));
    if (!CardStore_Exists(dir) && !SDL_CreateDirectory(dir)) { SDL_free(block); return 0; }

    int count = slot_versions(dir, files, 64);
    if (count) {
        /* The same save as the newest copy: nothing new to keep. */
        snprintf(newest, sizeof(newest), "%s%s", dir, files[count - 1]);
        size_t kept_size = 0;
        uint8_t *kept = SDL_LoadFile(newest, &kept_size);
        int same = kept && kept_size == size && !memcmp(kept, block, size);
        SDL_free(kept);
        if (same) { SDL_free(block); return 0; }
    }
    int64_t now = CardStore_Now();
    int ok = 0;
    if (SDL_TimeToDateTime((SDL_Time)now * SDL_NS_PER_SECOND, &date, false)) {
        char stamp[VERSION_TIME + 1];
        snprintf(stamp, sizeof(stamp), "%04d%02d%02d-%02d%02d%02d", date.year, date.month, date.day, date.hour,
                 date.minute, date.second);
        /* Within one second, count on from the newest copy so the order holds after pruning. */
        int first = count && !strncmp(files[count - 1], stamp, VERSION_TIME) ? atoi(files[count - 1] + VERSION_TIME + 1) + 1 : 0;
        for (int n = first; n < 100 && !ok; ++n) {
            snprintf(target, sizeof(target), "%s%s-%02d-%s", dir, stamp, n, name);
            if (CardStore_Exists(target)) continue;
            ok = CardStore_WriteAtomic(target, block, size);
            if (!ok) break;
        }
    }
    SDL_free(block);
    if (!ok) {
        SDL_Log("Memory cards: could not keep a copy of %s before it was replaced", path);
        return 0;
    }
    /* Only the newest few per slot. */
    count = slot_versions(dir, files, 64);
    for (int i = 0; i + CARD_HISTORY_KEEP < count; ++i) {
        snprintf(target, sizeof(target), "%s%s", dir, files[i]);
        SDL_RemovePath(target);
    }
    return 1;
}

static int SDLCALL compare_versions(const void *a, const void *b) {
    const CardVersion *x = a, *y = b;
    int order = strncmp(y->file, x->file, VERSION_TIME + 3);       /* newest first */
    if (order) return order;
    return x->card != y->card ? x->card - y->card : x->letter - y->letter;
}

int CardHistory_List(const CardStore *store, const CardProfile *profile, CardVersion *out, int max) {
    static char files[64][VERSION_LENGTH + 1];
    char dir[4224], path[4352];
    int count = 0;
    for (int card = 0; card < CARD_PORTS; ++card) {
        for (int letter = 0; letter < CARD_SLOTS; ++letter) {
            slot_dir(store->root, CardStore_CardLabel(card), letter, dir, sizeof(dir));
            int n = slot_versions(dir, files, 64);
            for (int i = 0; i < n && count < max; ++i) {
                CardVersion *v = &out[count];
                memset(v, 0, sizeof(*v));
                version_name(files[i], v->name);
                if (strncmp(v->name, profile->prefix, CARD_PREFIX_LENGTH) || v->name[CARD_NAME_LENGTH - 1] - 'A' != letter)
                    continue;
                v->card = card;
                v->letter = letter;
                SDL_strlcpy(v->file, files[i], sizeof(v->file));
                v->time = version_time(files[i]);
                snprintf(path, sizeof(path), "%s%s", dir, files[i]);
                size_t size = 0;
                uint8_t *block = SDL_LoadFile(path, &size);
                if (!block || size != CARD_BLOCK_SIZE) { SDL_free(block); continue; }
                v->hash = CardPlan_Hash(block);
                CardModel_SaveTitle(block, v->title, sizeof(v->title));
                SDL_free(block);
                ++count;
            }
        }
    }
    SDL_qsort(out, (size_t)count, sizeof(*out), compare_versions);
    return count;
}

typedef struct SlotFind {
    const char *prefix;
    int letter;
    char name[256];
} SlotFind;

static SDL_EnumerationResult SDLCALL find_slot(void *userdata, const char *dirname, const char *name) {
    SlotFind *find = userdata;
    (void)dirname;
    if (Card_ClaimsSlot(name, find->prefix) && name[CARD_NAME_LENGTH - 1] - 'A' == find->letter &&
        strlen(name) < sizeof(find->name)) {
        SDL_strlcpy(find->name, name, sizeof(find->name));
        return SDL_ENUM_SUCCESS;
    }
    return SDL_ENUM_CONTINUE;
}

CardRestoreResult CardHistory_Restore(const CardStore *store, const CardProfile *profile,
                                      const CardVersion *version, char op_id[CARD_OP_ID_SIZE]) {
    char dir[4224], path[4352], card_dir[4224], current[4352], aside[4352], file[64];
    CardRestoreResult result = CARD_RESTORE_FAILED;
    uint8_t *block = NULL, *now = NULL;
    CardOp *op = NULL;
    if (op_id) op_id[0] = '\0';
    if (!version || version->card < 0 || version->card >= CARD_PORTS || version->letter < 0 ||
        version->letter >= CARD_SLOTS) return CARD_RESTORE_NOT_FOUND;
    CardLockResult lock = CardStore_Lock(store);
    if (lock != CARD_LOCK_OK) return lock == CARD_LOCK_BUSY ? CARD_RESTORE_BUSY : CARD_RESTORE_FAILED;
    CardJournal_Recover(store);
    const char *label = CardStore_CardLabel(version->card);
    CardStore_CardDir(store, version->card, card_dir, sizeof(card_dir));
    Card_QuarantineSweep(card_dir, label, profile->prefix);

    /* The version, as kept. */
    char name[CARD_NAME_LENGTH + 1];
    slot_dir(store->root, label, version->letter, dir, sizeof(dir));
    snprintf(path, sizeof(path), "%s%s", dir, version->file);
    size_t size = 0;
    if (!version_name(version->file, name) || strcmp(name, version->name) ||
        !(block = SDL_LoadFile(path, &size)) || size != CARD_BLOCK_SIZE) {
        result = CARD_RESTORE_NOT_FOUND;
        goto out;
    }

    /* What the slot holds now. */
    SlotFind find = {profile->prefix, version->letter, ""};
    SDL_EnumerateDirectory(card_dir, find_slot, &find);
    size_t now_size = 0;
    if (find.name[0]) {
        snprintf(current, sizeof(current), "%s%s", card_dir, find.name);
        now = SDL_LoadFile(current, &now_size);
        if (now && now_size == size && !memcmp(now, block, size)) { result = CARD_RESTORE_SAME; goto out; }
        if (!now || now_size != CARD_BLOCK_SIZE || strlen(find.name) != CARD_NAME_LENGTH) goto out;
    }

    if (!(op = SDL_calloc(1, sizeof(*op)))) goto out;
    SDL_strlcpy(op->kind, "restore", sizeof(op->kind));
    snprintf(op->source, sizeof(op->source), "history/slots/%s-%c/%s", label, 'A' + version->letter, version->file);
    op->source_hash = CardPlan_Hash(block);
    op->files[op->count++] = (CardOpFile){version->card, "", op->source_hash, CARD_FILE_ADDED, 0};
    SDL_strlcpy(op->files[0].name, version->name, sizeof(op->files[0].name));
    if (now) {
        op->files[op->count] = (CardOpFile){version->card, "", CardPlan_Hash(now), CARD_FILE_ADDED, 1};
        SDL_strlcpy(op->files[op->count++].name, find.name, sizeof(op->files[0].name));
    }
    if (!CardJournal_Begin(store, op)) goto out;

    /* The save being replaced: kept as a version, then moved into the operation's folder. */
    if (now) {
        CardHistory_KeepFile(current);
        snprintf(file, sizeof(file), "was-%s-%s", label, find.name);
        char sep = CardStore_Sep(store->root);
        snprintf(aside, sizeof(aside), "%shistory%c%s%c%s", store->root, sep, op->id, sep, file);
        if (!SDL_RenamePath(current, aside)) {
            op->files[1].outcome = CARD_FILE_KEPT;
            op->files[0].outcome = CARD_FILE_GONE;
            op->state = CARD_OP_ROLLED_BACK;
            CardJournal_Save(store, op);
            goto out;
        }
    }
    if (!CardStore_WriteNew(store, profile->prefix, version->card, version->name, block)) {
        op->files[0].outcome = CARD_FILE_GONE;
        CardJournal_Revert(store, op, CARD_OP_ROLLED_BACK);
        goto out;
    }
    op->state = CARD_OP_DONE;
    if (!CardJournal_Save(store, op)) { CardJournal_Revert(store, op, CARD_OP_ROLLED_BACK); goto out; }
    if (op_id) SDL_strlcpy(op_id, op->id, CARD_OP_ID_SIZE);
    result = CARD_RESTORE_OK;
out:
    SDL_free(op);
    SDL_free(now);
    SDL_free(block);
    CardStore_Unlock(store);
    return result;
}
