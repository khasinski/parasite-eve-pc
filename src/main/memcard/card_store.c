/* Card store (see pe1/card_store.h): step 1 keeps the game's slot list to real saves; step 3 is
 * the lock and the only code that adds or takes away a save for an import, undo or rollback. */
#include "pe1/card_store.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

int Card_ClaimsSlot(const char *name, const char *prefix) {
    return name && prefix && name[0] != '.' && strlen(name) >= CARD_NAME_LENGTH &&
           !strncmp(name, prefix, CARD_PREFIX_LENGTH) &&
           name[CARD_NAME_LENGTH - 1] >= 'A' && name[CARD_NAME_LENGTH - 1] <= 'O';
}

const char *Card_SaveFileProblem(const char *name, const char *prefix, int64_t size) {
    if (!Card_ClaimsSlot(name, prefix)) return NULL;
    if (strlen(name) != CARD_NAME_LENGTH)
        return "its name is longer than a save's, so the game listed it but could not open it";
    if (size == 0x20000 || size == 0x20000 + 0xF40 || size == 0x20000 + 0x80)
        return "it is a whole memory card image, not one save; import it instead of copying it";
    if (size == CARD_SAVE_SIZE + 0x80 || size == CARD_SAVE_SIZE + 0x84)
        return "it is a single save with an emulator's header in front; import it instead of copying it";
    if (size != CARD_SAVE_SIZE) return "it is not the size of a save (8192 bytes)";
    return NULL;
}

/* Names collected first: the folder isn't changed while it is being listed. */
#define CARD_SWEEP_MAX 64
typedef struct CardSweep {
    const char *prefix;
    unsigned count;
    char names[CARD_SWEEP_MAX][256];
} CardSweep;

static SDL_EnumerationResult SDLCALL Card_Collect(void *userdata, const char *dirname, const char *name) {
    CardSweep *sweep = userdata;
    (void)dirname;
    if (Card_ClaimsSlot(name, sweep->prefix) && strlen(name) < sizeof(sweep->names[0]) &&
        sweep->count < CARD_SWEEP_MAX)
        SDL_strlcpy(sweep->names[sweep->count++], name, sizeof(sweep->names[0]));
    return SDL_ENUM_CONTINUE;
}

int CardStore_Exists(const char *path) {
    SDL_PathInfo info;
    return SDL_GetPathInfo(path, &info);
}
#define Card_Exists CardStore_Exists

static void Card_WriteNote(const char *note, const char *from, const char *reason) {
    char text[1536], when[32] = "";
    SDL_Time now;
    SDL_DateTime date;
    if (SDL_GetCurrentTime(&now) && SDL_TimeToDateTime(now, &date, true))
        snprintf(when, sizeof(when), "%04d-%02d-%02d %02d:%02d", date.year, date.month, date.day,
                 date.hour, date.minute);
    int n = snprintf(text, sizeof(text),
        "Moved here from %s%s%s.\n"
        "Why: %s.\n\n"
        "It was in a memory card folder under a save's name, so the game showed it as a broken\n"
        "slot. Nothing was deleted, and your other saves were not changed. To use saves from an\n"
        "emulator memory card (.mcd, .mcr, .srm, .gme, .mcs), import the card instead of copying it.\n",
        from, *when ? " on " : "", when, reason);
    if (n > 0) SDL_SaveFile(note, text, (size_t)n < sizeof(text) ? (size_t)n : sizeof(text) - 1);
}

unsigned Card_QuarantineSweep(const char *card_dir, const char *label, const char *prefix) {
    CardSweep sweep;
    char quarantine[4096], from[4352], target[4608], note[4640];
    unsigned moved = 0;
    if (!card_dir || !*card_dir || !label || !prefix) return 0;
    size_t length = strlen(card_dir);
    char separator = card_dir[length - 1];
    if (separator != '/' && separator != '\\') return 0;

    /* The quarantine folder sits beside the card folders: <parent>/quarantine. */
    size_t parent = length - 1;
    while (parent > 0 && card_dir[parent - 1] != '/' && card_dir[parent - 1] != '\\') --parent;
    if (snprintf(quarantine, sizeof(quarantine), "%.*squarantine", (int)parent, card_dir) >=
        (int)sizeof(quarantine)) return 0;

    memset(&sweep, 0, sizeof(sweep));
    sweep.prefix = prefix;
    if (!SDL_EnumerateDirectory(card_dir, Card_Collect, &sweep)) return 0;

    for (unsigned i = 0; i < sweep.count; ++i) {
        const char *name = sweep.names[i];
        SDL_PathInfo info;
        snprintf(from, sizeof(from), "%s%s", card_dir, name);
        if (!SDL_GetPathInfo(from, &info) || info.type != SDL_PATHTYPE_FILE) continue;
        const char *reason = Card_SaveFileProblem(name, prefix, info.size);
        if (!reason) continue;

        if (!Card_Exists(quarantine) && !SDL_CreateDirectory(quarantine)) {
            SDL_Log("Memory cards: could not create %s: %s", quarantine, SDL_GetError());
            return moved;
        }
        int found = 0;
        for (int copy = 1; copy < 100 && !found; ++copy) {
            if (copy == 1) snprintf(target, sizeof(target), "%s%c%s-%s", quarantine, separator, label, name);
            else snprintf(target, sizeof(target), "%s%c%s-%s-%d", quarantine, separator, label, name, copy);
            snprintf(note, sizeof(note), "%s.txt", target);
            found = !Card_Exists(target) && !Card_Exists(note);
        }
        if (!found || !SDL_RenamePath(from, target)) {
            SDL_Log("Memory cards: could not move %s aside (%s); it may still show as a broken slot",
                    from, found ? SDL_GetError() : "quarantine is full");
            continue;
        }
        Card_WriteNote(note, from, reason);
        SDL_Log("Memory cards: moved %s to %s: %s", from, target, reason);
        ++moved;
    }
    return moved;
}

/* ---- Step 3 ---- */

int64_t CardStore_Now(void) {
    SDL_Time now;
    return SDL_GetCurrentTime(&now) ? (int64_t)(now / SDL_NS_PER_SECOND) : 0;
}

int CardStore_CreateExclusive(const char *path, const void *data, size_t size) {
    int ok;
#ifdef _WIN32
    wchar_t *wide = (wchar_t *)SDL_iconv_string("UTF-16LE", "UTF-8", path, SDL_strlen(path) + 1);
    int fd = wide ? _wopen(wide, _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY, _S_IREAD | _S_IWRITE) : -1;
    SDL_free(wide);
    if (fd < 0) return 0;
    ok = _write(fd, data, (unsigned)size) == (int)size;
    ok = _close(fd) == 0 && ok;
#else
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0644);
    if (fd < 0) return 0;
    ok = write(fd, data, size) == (ssize_t)size;
    ok = close(fd) == 0 && ok;
#endif
    if (!ok) SDL_RemovePath(path);
    return ok;
}

int CardStore_WriteAtomic(const char *path, const void *data, size_t size) {
    char temp[4224];
    if (snprintf(temp, sizeof(temp), "%s.tmp", path) >= (int)sizeof(temp)) return 0;
    if (!SDL_SaveFile(temp, data, size)) return 0;
    if (SDL_RenamePath(temp, path)) return 1;
    SDL_RemovePath(temp);
    return 0;
}

int CardStore_Init(CardStore *store, const char *dir) {
    char card[4224];
    size_t length = dir ? strlen(dir) : 0;
    if (!length) return 0;
    char sep = CardStore_Sep(dir);
    int has_sep = dir[length - 1] == '/' || dir[length - 1] == '\\';
    int n = has_sep
                ? snprintf(store->root, sizeof(store->root), "%s", dir)
                : snprintf(store->root, sizeof(store->root), "%s%c", dir, sep);
    if (n < 0 || n >= (int)sizeof(store->root) - 32) return 0;
    if (!CardStore_Exists(store->root) && !SDL_CreateDirectory(store->root)) return 0;
    for (int i = 0; i < CARD_PORTS; ++i) {
        CardStore_CardDir(store, i, card, sizeof(card));
        if (!CardStore_Exists(card) && !SDL_CreateDirectory(card)) return 0;
    }
    return 1;
}

const char *CardStore_CardLabel(int card) { return card ? "bu10" : "bu00"; }

void CardStore_CardDir(const CardStore *store, int card, char *out, size_t size) {
    snprintf(out, size, "%s%s%c", store->root, CardStore_CardLabel(card), CardStore_Sep(store->root));
}

CardLockResult CardStore_Lock(const CardStore *store) {
    char path[4160], text[32];
    snprintf(path, sizeof(path), "%s.lock", store->root);
    for (int attempt = 0; attempt < 2; ++attempt) {
        int64_t now = CardStore_Now();
        int n = snprintf(text, sizeof(text), "%lld\n", (long long)now);
        if (CardStore_CreateExclusive(path, text, (size_t)n)) return CARD_LOCK_OK;

        SDL_PathInfo info;
        if (!SDL_GetPathInfo(path, &info)) continue;   /* released meanwhile: try again */
        size_t size = 0;
        char *held = SDL_LoadFile(path, &size);
        long long when = held ? strtoll(held, NULL, 10) : 0;
        SDL_free(held);
        /* Being written this instant has no time yet: judge it by the file's own time. */
        if (when <= 0) when = (long long)(info.modify_time / SDL_NS_PER_SECOND);
        if (now - when <= CARD_LOCK_STALE_SECONDS && when - now <= CARD_LOCK_STALE_SECONDS)
            return CARD_LOCK_BUSY;
        SDL_Log("Memory cards: taking over a lock left at %lld (now %lld)", when, (long long)now);
        if (!SDL_RemovePath(path)) return CARD_LOCK_ERROR;
    }
    return CARD_LOCK_BUSY;
}

void CardStore_Unlock(const CardStore *store) {
    char path[4160];
    snprintf(path, sizeof(path), "%s.lock", store->root);
    SDL_RemovePath(path);
}

typedef struct CardScan {
    const CardProfile *profile;
    CardSlots *slots;
    int card, letter, found;      /* letter >= 0: only look for that letter (LetterUsed) */
} CardScan;

static SDL_EnumerationResult SDLCALL Card_ScanEntry(void *userdata, const char *dirname, const char *name) {
    CardScan *scan = userdata;
    char path[4352];
    if (!Card_ClaimsSlot(name, scan->profile->prefix)) return SDL_ENUM_CONTINUE;
    int letter = name[CARD_NAME_LENGTH - 1] - 'A';
    if (scan->letter >= 0) {
        if (letter != scan->letter) return SDL_ENUM_CONTINUE;
        scan->found = 1;
        return SDL_ENUM_SUCCESS;
    }
    scan->slots->used[scan->card][letter] = 1;
    scan->slots->hash[scan->card][letter] = 0;
    snprintf(path, sizeof(path), "%s%s", dirname, name);
    size_t size = 0;
    uint8_t *block = strlen(name) == CARD_NAME_LENGTH ? SDL_LoadFile(path, &size) : NULL;
    if (block && size == CARD_BLOCK_SIZE)
        CardPlan_NoteExisting(scan->slots, scan->profile, scan->card, name, block);
    SDL_free(block);
    return SDL_ENUM_CONTINUE;
}

int CardStore_Scan(const CardStore *store, const CardProfile *profile, CardSlots *slots) {
    char dir[4224];
    int ok = 1;
    memset(slots, 0, sizeof(*slots));
    for (int card = 0; card < CARD_PORTS; ++card) {
        CardScan scan = {profile, slots, card, -1, 0};
        CardStore_CardDir(store, card, dir, sizeof(dir));
        if (CardStore_Exists(dir) && !SDL_EnumerateDirectory(dir, Card_ScanEntry, &scan)) ok = 0;
    }
    return ok;
}

int CardStore_LetterUsed(const CardStore *store, int card, const char *prefix, int letter) {
    char dir[4224];
    CardProfile profile = {prefix, ""};
    CardScan scan = {&profile, NULL, card, letter, 0};
    CardStore_CardDir(store, card, dir, sizeof(dir));
    if (!CardStore_Exists(dir)) return 0;
    if (!SDL_EnumerateDirectory(dir, Card_ScanEntry, &scan)) return 1;   /* unsure: treat as used */
    return scan.found;
}

int CardStore_WriteNew(const CardStore *store, const char *prefix, int card, const char *name,
                       const uint8_t block[CARD_BLOCK_SIZE]) {
    static unsigned s_counter;
    char dir[4224], temp[4352], target[4352];
    if (card < 0 || card >= CARD_PORTS || !Card_ClaimsSlot(name, prefix) ||
        strlen(name) != CARD_NAME_LENGTH || strchr(name, '/') || strchr(name, '\\')) return 0;
    CardStore_CardDir(store, card, dir, sizeof(dir));
    if (!CardStore_Exists(dir) && !SDL_CreateDirectory(dir)) return 0;
    if (CardStore_LetterUsed(store, card, prefix, name[CARD_NAME_LENGTH - 1] - 'A')) return 0;
    snprintf(target, sizeof(target), "%s%s", dir, name);
    /* Dot-named: the game's listing and the quarantine sweep both skip it. */
    snprintf(temp, sizeof(temp), "%s.pe-import-%lld-%u.tmp", dir, (long long)CardStore_Now(), ++s_counter);
    if (!SDL_SaveFile(temp, block, CARD_BLOCK_SIZE)) return 0;
    /* Publish atomically without replacing a file created after the slot scan. */
#ifdef _WIN32
    wchar_t *wide_temp = (wchar_t *)SDL_iconv_string("UTF-16LE", "UTF-8", temp, SDL_strlen(temp) + 1);
    wchar_t *wide_target = (wchar_t *)SDL_iconv_string("UTF-16LE", "UTF-8", target, SDL_strlen(target) + 1);
    int published = wide_temp && wide_target && MoveFileExW(wide_temp, wide_target, MOVEFILE_WRITE_THROUGH);
    SDL_free(wide_temp);
    SDL_free(wide_target);
#else
    int published = link(temp, target) == 0;
#endif
    if (!published) {
        SDL_RemovePath(temp);
        return 0;
    }
#ifndef _WIN32
    SDL_RemovePath(temp);
#endif
    return 1;
}

CardTakeResult CardStore_TakeIfSame(const CardStore *store, int card, const char *name,
                                    uint64_t hash, const char *to_path) {
    char dir[4224], path[4352];
    if (card < 0 || card >= CARD_PORTS || !name || strchr(name, '/') || strchr(name, '\\'))
        return CARD_TAKE_ERROR;
    CardStore_CardDir(store, card, dir, sizeof(dir));
    snprintf(path, sizeof(path), "%s%s", dir, name);
    if (!CardStore_Exists(path)) return CARD_TAKE_GONE;
    size_t size = 0;
    uint8_t *block = SDL_LoadFile(path, &size);
    if (!block) return CARD_TAKE_ERROR;
    int same = size == CARD_BLOCK_SIZE && CardPlan_Hash(block) == hash;
    SDL_free(block);
    if (!same) return CARD_TAKE_CHANGED;
    if (CardStore_Exists(to_path) || !SDL_RenamePath(path, to_path)) return CARD_TAKE_ERROR;
    return CARD_TAKE_MOVED;
}
