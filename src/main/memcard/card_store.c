/* Card store, step 1: keep the game's slot list to real saves (see pe1/card_store.h). */
#include "pe1/card_store.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>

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

static int Card_Exists(const char *path) {
    SDL_PathInfo info;
    return SDL_GetPathInfo(path, &info);
}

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
