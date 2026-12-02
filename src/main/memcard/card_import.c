/* Import runner (pe1/card_import.h). */
#include "pe1/card_import.h"

#include <SDL3/SDL.h>
#include <string.h>

static uint64_t hash_bytes(const uint8_t *bytes, size_t size) {
    uint64_t hash = 0xCBF29CE484222325ull;
    for (size_t i = 0; i < size; ++i) hash = (hash ^ bytes[i]) * 0x100000001B3ull;
    return hash;
}

int CardImport_LoadBytes(const uint8_t *bytes, size_t size, const char *name, CardImportSource *source) {
    memset(source, 0, sizeof(*source));
    if (name) SDL_strlcpy(source->path, name, sizeof(source->path));
    if (!bytes) return 0;
    source->candidates = SDL_calloc(CARD_PLAN_MAX, sizeof(CardCandidate));
    if (!source->candidates) return 0;
    source->hash = hash_bytes(bytes, size);
    source->count = CardCodec_Read(bytes, size, name, source->candidates, CARD_PLAN_MAX, &source->format);
    if (source->count < 0) { source->count = 0; return -1; }
    return 1;
}

int CardImport_Load(const char *path, CardImportSource *source) {
    size_t size = 0;
    void *bytes = path ? SDL_LoadFile(path, &size) : NULL;
    int result = CardImport_LoadBytes(bytes, size, path, source);
    SDL_free(bytes);
    return result;
}

void CardImport_Free(CardImportSource *source) {
    SDL_free(source->candidates);
    source->candidates = NULL;
    source->count = 0;
}

const CardProfile *CardImport_GuessProfile(const CardImportSource *source) {
    int usa = 0, japan = 0;
    for (int i = 0; i < source->count; ++i) {
        const char *name = source->candidates[i].name;
        usa += !strncmp(name, g_CardProfileUsa.prefix, 12);
        japan += !strncmp(name, g_CardProfileJapan.prefix, 12);
    }
    return japan && !usa ? &g_CardProfileJapan : &g_CardProfileUsa;
}

int CardImport_Plan(const CardStore *store, const CardProfile *profile, const CardImportSource *source,
                    const CardChoices *choices, CardPlan *plan) {
    CardSlots slots;
    int ok = CardStore_Scan(store, profile, &slots);
    CardPlan_Make(profile, source->candidates, source->count, &slots, choices, plan);
    return ok;
}

CardImportStatus CardImport_Apply(const CardStore *store, const CardProfile *profile,
                                  const CardImportSource *source, const CardChoices *choices,
                                  CardPlan *plan, char op_id[CARD_OP_ID_SIZE]) {
    char dir[4224];
    CardImportStatus status = CARD_IMPORT_FAILED;
    if (op_id) op_id[0] = '\0';
    CardLockResult lock = CardStore_Lock(store);
    if (lock != CARD_LOCK_OK) return lock == CARD_LOCK_BUSY ? CARD_IMPORT_BUSY : CARD_IMPORT_FAILED;
    CardOp *op = SDL_calloc(1, sizeof(*op));
    if (!op) goto out;

    CardJournal_Recover(store);
    /* As the game does when it lists a card: files that only look like saves leave the list. */
    for (int card = 0; card < CARD_PORTS; ++card) {
        CardStore_CardDir(store, card, dir, sizeof(dir));
        Card_QuarantineSweep(dir, CardStore_CardLabel(card), profile->prefix);
    }
    /* Against the cards as they are now, not as they were when the player looked. */
    if (!CardImport_Plan(store, profile, source, choices, plan)) goto out;
    if (!plan->imports) { status = CARD_IMPORT_NOTHING; goto out; }

    SDL_strlcpy(op->kind, "import", sizeof(op->kind));
    SDL_strlcpy(op->source, source->path, sizeof(op->source));
    op->source_hash = source->hash;
    for (int i = 0; i < plan->count; ++i) {
        const CardPlanItem *item = &plan->items[i];
        if (item->verdict != CARD_OK) continue;
        CardOpFile *f = &op->files[op->count++];
        f->card = item->card;
        memcpy(f->name, item->target, sizeof(f->name));
        f->hash = CardPlan_Hash(source->candidates[item->candidate].block);
        f->outcome = CARD_FILE_ADDED;
    }
    if (!CardJournal_Begin(store, op)) goto out;

    for (int i = 0, k = 0; i < plan->count; ++i) {
        const CardPlanItem *item = &plan->items[i];
        if (item->verdict != CARD_OK) continue;
        if (!CardStore_WriteNew(store, profile->prefix, item->card, item->target,
                                source->candidates[item->candidate].block)) {
            SDL_Log("Memory cards: could not add %s to %s; taking this import back",
                    item->target, CardStore_CardLabel(item->card));
            /* Saves not yet written count as gone; written ones are taken back. */
            for (int j = k; j < op->count; ++j) op->files[j].outcome = CARD_FILE_GONE;
            CardJournal_Revert(store, op, CARD_OP_ROLLED_BACK);
            goto out;
        }
        ++k;
    }
    op->state = CARD_OP_DONE;
    if (!CardJournal_Save(store, op)) {
        CardJournal_Revert(store, op, CARD_OP_ROLLED_BACK);
        goto out;
    }
    if (op_id) SDL_strlcpy(op_id, op->id, CARD_OP_ID_SIZE);
    status = CARD_IMPORT_DONE;
out:
    SDL_free(op);
    CardStore_Unlock(store);
    return status;
}
