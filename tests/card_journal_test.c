/* Save import step 3: the card store's lock and safe writes, the operation journal (undo, crash
 * rollback, newer formats) and the import runner, on real files in a scratch folder.
 * Usage: test-card-journal <save-editor/samples> <empty scratch folder>. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <SDL3/SDL.h>
#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif
#include "pe1/card_import.h"

static char s_samples[4096], s_scratch[4096];

static void path_of(char *out, size_t size, const CardStore *store, const char *a, const char *b) {
    snprintf(out, size, "%s%s%s", store->root, a, b ? b : "");
}

static int exists(const CardStore *store, const char *a, const char *b) {
    char path[4400];
    path_of(path, sizeof(path), store, a, b);
    return CardStore_Exists(path);
}

static int count_saves(const CardStore *store, int card) {
    CardSlots slots;
    int n = 0;
    assert(CardStore_Scan(store, &g_CardProfileUsa, &slots));
    for (int i = 0; i < CARD_SLOTS; ++i) n += slots.used[card][i];
    return n;
}

static void open_store(CardStore *store, const char *name) {
    char dir[4200];
    snprintf(dir, sizeof(dir), "%s/%s", s_scratch, name);
    assert(CardStore_Init(store, dir));
    assert(exists(store, "bu00", NULL) && exists(store, "bu10", NULL));
}

static void load_sample(CardImportSource *source) {
    char path[4200];
    snprintf(path, sizeof(path), "%s/Parasite_Eve_PS1_Sample_Card.srm", s_samples);
    assert(CardImport_Load(path, source) == 1);
    assert(source->format == CARD_FORMAT_RAW && source->count >= 7);
    assert(CardImport_GuessProfile(source) == &g_CardProfileUsa);
}

static void test_lock(void) {
    CardStore store;
    char path[4400];
    open_store(&store, "lock");
    assert(CardStore_Lock(&store) == CARD_LOCK_OK);
    assert(CardStore_Lock(&store) == CARD_LOCK_BUSY);          /* one operation at a time */
    CardStore_Unlock(&store);
    assert(CardStore_Lock(&store) == CARD_LOCK_OK);
    CardStore_Unlock(&store);
    /* A lock left by a crash long ago is taken over; one taken just now is not. */
    path_of(path, sizeof(path), &store, ".lock", NULL);
    assert(SDL_SaveFile(path, "1\n", 2));
    assert(CardStore_Lock(&store) == CARD_LOCK_OK);
    CardStore_Unlock(&store);
    char now[32];
    int n = snprintf(now, sizeof(now), "%lld\n", (long long)CardStore_Now() - 5);
    assert(SDL_SaveFile(path, now, (size_t)n));
    assert(CardStore_Lock(&store) == CARD_LOCK_BUSY);
    CardStore_Unlock(&store);
}

static void test_import_undo(void) {
    CardStore store;
    CardImportSource source;
    CardPlan plan, again;
    CardOp op;
    char id[CARD_OP_ID_SIZE], second[CARD_OP_ID_SIZE], ids[8][CARD_OP_ID_SIZE], path[4400];
    open_store(&store, "import");
    load_sample(&source);

    /* The dry run changes nothing. */
    assert(CardImport_Plan(&store, &g_CardProfileUsa, &source, NULL, &plan));
    int expected = plan.imports;
    assert(expected >= 7 && count_saves(&store, 0) == 0);
    assert(!exists(&store, "history", NULL));

    assert(CardImport_Apply(&store, &g_CardProfileUsa, &source, NULL, &plan, id) == CARD_IMPORT_DONE);
    assert(plan.imports == expected && count_saves(&store, 0) == expected);
    assert(!exists(&store, ".lock", NULL));                     /* held only during the operation */
    assert(CardJournal_Load(&store, id, &op) == 1);
    assert(op.state == CARD_OP_DONE && !strcmp(op.kind, "import") && op.count == expected);
    assert(op.source_hash == source.hash && strstr(op.source, "Sample_Card.srm"));
    for (int i = 0; i < op.count; ++i) {
        assert(op.files[i].outcome == CARD_FILE_ADDED && op.files[i].card == 0);
        assert(exists(&store, "bu00/", op.files[i].name));
    }

    /* The same card again: every save is already there, nothing changes, no operation. */
    assert(CardImport_Apply(&store, &g_CardProfileUsa, &source, NULL, &again, second) == CARD_IMPORT_NOTHING);
    for (int i = 0; i < again.count; ++i)
        assert(again.items[i].verdict != CARD_OK);
    assert(CardJournal_List(&store, ids, 8) == 1 && !strcmp(ids[0], id));

    /* The store never overwrites: a used letter is refused, whatever the rest of the name. */
    assert(!CardStore_WriteNew(&store, g_CardProfileUsa.prefix, 0, "BASLUS-006620000001A", source.candidates[0].block));
    assert(!CardStore_WriteNew(&store, g_CardProfileUsa.prefix, 0, "BASLUS-006620000000A.x", source.candidates[0].block));
    assert(!CardStore_WriteNew(&store, g_CardProfileUsa.prefix, 0, "BISLPS-012300000000N", source.candidates[0].block));

    /* The game saves over one of them; undo keeps that one and takes the rest back. */
    const char *changed = op.files[1].name;
    path_of(path, sizeof(path), &store, "bu00/", changed);
    static uint8_t block[CARD_BLOCK_SIZE];
    memcpy(block, source.candidates[0].block, sizeof(block));
    block[0x100] ^= 0xFF;
    assert(SDL_SaveFile(path, block, sizeof(block)));
    /* And the player deletes another by hand. */
    path_of(path, sizeof(path), &store, "bu00/", op.files[2].name);
    assert(SDL_RemovePath(path));

    assert(CardStore_Lock(&store) == CARD_LOCK_OK);
    assert(CardJournal_Undo(&store, id, &op) == CARD_UNDO_OK);
    assert(op.state == CARD_OP_UNDONE);
    assert(op.files[1].outcome == CARD_FILE_KEPT && exists(&store, "bu00/", changed));
    assert(op.files[2].outcome == CARD_FILE_GONE);
    for (int i = 0; i < op.count; ++i) {
        if (i == 1 || i == 2) continue;
        char kept[64];
        assert(op.files[i].outcome == CARD_FILE_REMOVED && !exists(&store, "bu00/", op.files[i].name));
        snprintf(kept, sizeof(kept), "history/%s/bu00-%s", id, op.files[i].name);
        assert(exists(&store, kept, NULL));                     /* moved aside, never deleted */
    }
    assert(count_saves(&store, 0) == 1);
    /* Undone is undone: the record says so, and a second undo is refused. */
    assert(CardJournal_Load(&store, id, &op) == 1 && op.state == CARD_OP_UNDONE &&
           op.files[1].outcome == CARD_FILE_KEPT && op.files[0].outcome == CARD_FILE_REMOVED);
    assert(CardJournal_Undo(&store, id, &op) == CARD_UNDO_NOT_DONE);
    assert(CardJournal_Undo(&store, "20990101-000000", NULL) == CARD_UNDO_NOT_FOUND);
    assert(CardJournal_Undo(&store, "../import", NULL) == CARD_UNDO_NOT_FOUND);
    CardStore_Unlock(&store);

    /* Importing again brings every save back; the kept one is a different save now, so it stays
     * in its slot untouched and its old contents go to the next free letter. */
    assert(CardImport_Apply(&store, &g_CardProfileUsa, &source, NULL, &plan, second) == CARD_IMPORT_DONE);
    assert(strcmp(second, id) && plan.imports == expected && count_saves(&store, 0) == expected + 1);
    path_of(path, sizeof(path), &store, "bu00/", changed);
    size_t size = 0;
    uint8_t *now = SDL_LoadFile(path, &size);
    assert(now && size == CARD_BLOCK_SIZE && !memcmp(now, block, size));
    SDL_free(now);
    assert(CardJournal_List(&store, ids, 8) == 2 && !strcmp(ids[0], second));

    /* Busy while another operation holds the lock: nothing written. */
    assert(CardStore_Lock(&store) == CARD_LOCK_OK);
    assert(CardImport_Apply(&store, &g_CardProfileUsa, &source, NULL, &plan, second) == CARD_IMPORT_BUSY);
    CardStore_Unlock(&store);
    CardImport_Free(&source);
}

static void test_crash_rollback(void) {
    CardStore store;
    CardImportSource source;
    static CardOp op, read;
    open_store(&store, "crash");
    load_sample(&source);
    /* An import that died after writing two of three saves: the record still says "started". */
    assert(CardStore_Lock(&store) == CARD_LOCK_OK);
    memset(&op, 0, sizeof(op));
    strcpy(op.kind, "import");
    strcpy(op.source, "crash.mcd");
    const char *names[3] = {"BASLUS-006620000000A", "BASLUS-006620000000B", "BASLUS-006620000000C"};
    for (int i = 0; i < 3; ++i) {
        op.files[i].card = 1;
        strcpy(op.files[i].name, names[i]);
        op.files[i].hash = CardPlan_Hash(source.candidates[i].block);
    }
    op.count = 3;
    assert(CardJournal_Begin(&store, &op));
    assert(CardStore_WriteNew(&store, g_CardProfileUsa.prefix, 1, names[0], source.candidates[0].block));
    assert(CardStore_WriteNew(&store, g_CardProfileUsa.prefix, 1, names[1], source.candidates[1].block));
    CardStore_Unlock(&store);
    assert(count_saves(&store, 1) == 2);

    /* The next operation rolls it back first. */
    assert(CardStore_Lock(&store) == CARD_LOCK_OK);
    assert(CardJournal_Recover(&store) == 1);
    assert(count_saves(&store, 1) == 0);
    assert(CardJournal_Load(&store, op.id, &read) == 1 && read.state == CARD_OP_ROLLED_BACK);
    assert(read.files[0].outcome == CARD_FILE_REMOVED && read.files[2].outcome == CARD_FILE_GONE);
    assert(CardJournal_Recover(&store) == 0);                    /* once only */
    assert(CardJournal_Undo(&store, op.id, NULL) == CARD_UNDO_NOT_DONE);

    /* An import rolls back a crashed operation before it plans. */
    op.state = CARD_OP_STARTED;
    op.count = 1;
    op.files[0].outcome = CARD_FILE_ADDED;
    assert(CardJournal_Begin(&store, &op));
    assert(CardStore_WriteNew(&store, g_CardProfileUsa.prefix, 1, names[0], source.candidates[0].block));
    CardStore_Unlock(&store);
    CardChoices card1 = {NULL, 0};
    static CardPlan plan;
    char id[CARD_OP_ID_SIZE];
    assert(CardImport_Apply(&store, &g_CardProfileUsa, &source, &card1, &plan, id) == CARD_IMPORT_DONE);
    assert(count_saves(&store, 1) == 0 && plan.items[0].verdict == CARD_OK && plan.items[0].card == 0);
    assert(CardJournal_Load(&store, op.id, &read) == 1 && read.state == CARD_OP_ROLLED_BACK);
    assert(CardStore_Lock(&store) == CARD_LOCK_OK);

    /* A record from a newer version is listed but never acted on. */
    char path[4400];
    snprintf(path, sizeof(path), "%shistory/20990101-000000", store.root);
    assert(SDL_CreateDirectory(path));
    strcat(path, "/op.txt");
    const char *newer = "format 2\nkind import\nstate started\nadd 2 BASLUS-006620000000A 0\n";
    assert(SDL_SaveFile(path, newer, strlen(newer)));
    assert(CardJournal_Load(&store, "20990101-000000", &read) == -1 && read.format == 2);
    assert(CardJournal_Recover(&store) == 0);
    assert(CardJournal_Undo(&store, "20990101-000000", NULL) == CARD_UNDO_NEWER);
    CardStore_Unlock(&store);
    CardImport_Free(&source);
}

static void test_order_and_sweep(void) {
    CardStore store;
    CardImportSource source;
    CardPlan plan;
    char ids[8][CARD_OP_ID_SIZE], path[4400], id[CARD_OP_ID_SIZE];
    open_store(&store, "order");
    const char *made[] = {"20260101-000000-2", "20251231-235959", "20260101-000000-10", "20260101-000000", "notes"};
    path_of(path, sizeof(path), &store, "history", NULL);
    assert(SDL_CreateDirectory(path));
    for (int i = 0; i < 5; ++i) {
        path_of(path, sizeof(path), &store, "history/", made[i]);
        assert(SDL_CreateDirectory(path));
    }
    assert(CardJournal_List(&store, ids, 8) == 4);
    assert(!strcmp(ids[0], "20260101-000000-10") && !strcmp(ids[1], "20260101-000000-2"));
    assert(!strcmp(ids[2], "20260101-000000") && !strcmp(ids[3], "20251231-235959"));

    /* A card image copied in under a save's name holds Slot A until the import sweeps it. */
    load_sample(&source);
    char card_path[4200];
    snprintf(card_path, sizeof(card_path), "%s/Parasite_Eve_PS1_Sample_Card.srm", s_samples);
    size_t size = 0;
    void *card = SDL_LoadFile(card_path, &size);
    assert(card);
    path_of(path, sizeof(path), &store, "bu00/", "BASLUS-006620000000A.mcd");
    assert(SDL_SaveFile(path, card, size));
    SDL_free(card);
    assert(CardStore_LetterUsed(&store, 0, g_CardProfileUsa.prefix, 0));
    assert(CardImport_Apply(&store, &g_CardProfileUsa, &source, NULL, &plan, id) == CARD_IMPORT_DONE);
    assert(!CardStore_Exists(path) && exists(&store, "quarantine/bu00-BASLUS-006620000000A.mcd", NULL));
    assert(exists(&store, "bu00/BASLUS-006620000000A", NULL));
    CardImport_Free(&source);

    /* Not a card: refused before anything is planned. */
    assert(CardImport_LoadBytes((const uint8_t *)"hello", 5, "x.mcd", &source) == -1);
    CardImport_Free(&source);
}

/* A write that fails part way: what was written is taken back, and the operation says so. */
static void test_failed_write(void) {
#ifndef _WIN32
    CardStore store;
    CardImportSource source;
    static CardPlan plan;
    static CardOp op;
    static uint8_t block[CARD_BLOCK_SIZE];
    char name[32], dir[4300], ids[4][CARD_OP_ID_SIZE], id[CARD_OP_ID_SIZE];
    if (geteuid() == 0) return;                 /* root writes through a read-only folder */
    open_store(&store, "failed");
    load_sample(&source);
    /* Card 1 has room for two of the seven; the rest would go to Card 2, which can't be written. */
    for (int letter = 0; letter < 13; ++letter) {
        memcpy(block, source.candidates[0].block, sizeof(block));
        block[0x200] ^= (uint8_t)(0x80 | letter);
        snprintf(name, sizeof(name), "BASLUS-006620000000%c", 'A' + letter);
        assert(CardStore_WriteNew(&store, g_CardProfileUsa.prefix, 0, name, block));
    }
    CardStore_CardDir(&store, 1, dir, sizeof(dir));
    assert(chmod(dir, 0555) == 0);
    CardImportStatus status = CardImport_Apply(&store, &g_CardProfileUsa, &source, NULL, &plan, id);
    assert(chmod(dir, 0755) == 0);
    assert(status == CARD_IMPORT_FAILED && !id[0]);
    assert(count_saves(&store, 0) == 13 && count_saves(&store, 1) == 0);
    assert(CardJournal_List(&store, ids, 4) == 1 && CardJournal_Load(&store, ids[0], &op) == 1);
    assert(op.state == CARD_OP_ROLLED_BACK && op.count == source.count && plan.imports == source.count);
    int removed = 0;
    for (int i = 0; i < op.count; ++i) {
        removed += op.files[i].outcome == CARD_FILE_REMOVED;
        assert(op.files[i].outcome == CARD_FILE_REMOVED || op.files[i].outcome == CARD_FILE_GONE);
    }
    assert(removed == 2 && !exists(&store, ".lock", NULL));
    CardImport_Free(&source);
#endif
}

int main(int argc, char **argv) {
    assert(argc == 3);
    snprintf(s_samples, sizeof(s_samples), "%s", argv[1]);
    snprintf(s_scratch, sizeof(s_scratch), "%s", argv[2]);
    assert(SDL_CreateDirectory(s_scratch));
    test_lock();
    test_import_undo();
    test_crash_rollback();
    test_order_and_sweep();
    test_failed_write();
    puts("card journal: ok");
    return 0;
}
