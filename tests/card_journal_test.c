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
#include "pe1/card_session.h"
#include "pe1/card_history.h"
#include "pe1/card_transfer.h"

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
    const char *made[] = {"20260101-000000-2", "20251231-235959", "20260101-000000-10", "20260101-000000", "notes", "1", "-", "123456789012345", "20260101-000000-"};
    path_of(path, sizeof(path), &store, "history", NULL);
    assert(SDL_CreateDirectory(path));
    for (unsigned i = 0; i < sizeof made / sizeof made[0]; ++i) {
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

/* The import screen's state, driven as the overlay drives it. */
static void test_session(void) {
    static CardSession session;
    CardStore store;
    char path[4200], label[160], value[80];
    CardTone tone;
    open_store(&store, "session");
    snprintf(path, sizeof(path), "%s/Parasite_Eve_PS1_Sample_Card.srm", s_samples);

    CardSession_Init(&session, &store, &g_CardProfileUsa);
    assert(CardSession_Open(&session, path) && session.phase == CARD_SESSION_CHOOSE);
    assert(!strcmp(session.file, "Parasite_Eve_PS1_Sample_Card.srm"));
    CardSession_Summary(&session, label, sizeof(label));
    assert(strstr(label, "Memory card") && strstr(label, "7 saves found, 7 Parasite Eve"));
    assert(session.rows == 7 && session.plan.imports == 7);
    CardSession_RowText(&session, 0, label, sizeof(label), value, sizeof(value), &tone);
    assert(!strcmp(label, "Slot A  PE-01/00:59:59/DAY2") && !strcmp(value, "-> Card 1, Slot A") && tone == CARD_TONE_GOOD);
    assert(strstr(CardSession_Message(&session, 0), "7 saves will go to Card 1, Slots A, B, C, D, E, F, G"));
    assert(strstr(CardSession_Message(&session, 1), "Close its Save or Load screen"));

    /* Untick the first; send the rest to Card 2 only. */
    CardSession_Toggle(&session, 0);
    assert(session.plan.imports == 6 && !CardSession_Ticked(&session, 0) && CardSession_Tickable(&session, 0));
    CardSession_RowText(&session, 0, label, sizeof(label), value, sizeof(value), &tone);
    assert(!strcmp(value, "Not imported"));
    CardSession_CycleDest(&session, 1);
    assert(session.dest == 0);
    CardSession_CycleDest(&session, 1);
    assert(session.dest == 1 && !strcmp(CardSession_DestText(&session), "Card 2 only"));
    assert(strstr(CardSession_Message(&session, 0), "6 saves will go to Card 2, Slots B, C, D, E, F, G"));
    CardSession_CycleDest(&session, -1);
    CardSession_CycleDest(&session, -1);
    CardSession_CycleDest(&session, -1);
    assert(session.dest == 1);

    assert(CardSession_Import(&session) == CARD_IMPORT_DONE && session.phase == CARD_SESSION_RESULT);
    assert(strstr(session.message, "6 saves imported into Card 2, Slots B, C, D, E, F, G"));
    assert(count_saves(&store, 1) == 6 && !CardSession_Tickable(&session, 1));
    CardSession_RowText(&session, 0, label, sizeof(label), value, sizeof(value), &tone);
    assert(!strcmp(value, "Not imported"));
    CardSession_RowText(&session, 1, label, sizeof(label), value, sizeof(value), &tone);
    assert(!strcmp(value, "Added: Card 2, Slot B") && tone == CARD_TONE_GOOD);

    assert(CardSession_Undo(&session) && strstr(session.message, "Import undone: 6 saves taken back"));
    assert(count_saves(&store, 1) == 0 && !CardSession_Undo(&session));
    CardSession_RowText(&session, 1, label, sizeof(label), value, sizeof(value), &tone);
    assert(!strcmp(value, "Taken back"));

    /* A file that isn't a card. */
    assert(!CardSession_OpenBytes(&session, (const uint8_t *)"hello", 5, "C:\\Saves\\notes.txt"));
    assert(session.phase == CARD_SESSION_EMPTY && strstr(session.message, "notes.txt isn't a memory card"));

    /* The other release's saves. */
    CardSession_Init(&session, &store, &g_CardProfileJapan);
    assert(CardSession_Open(&session, path) && session.plan.imports == 0);
    assert(strstr(CardSession_Message(&session, 0), "other release of Parasite Eve (North American)"));
    CardSession_RowText(&session, 0, label, sizeof(label), value, sizeof(value), &tone);
    assert(!strcmp(value, "Other release (USA / Japan)") && tone == CARD_TONE_MUTED);
    CardSession_Free(&session);

    /* Card 1 full of other saves: nothing fits there. */
    static uint8_t block[CARD_BLOCK_SIZE];
    CardImportSource source;
    load_sample(&source);
    for (int letter = 0; letter < CARD_SLOTS; ++letter) {
        char name[32];
        memcpy(block, source.candidates[0].block, sizeof(block));
        block[0x300] ^= (uint8_t)(0x40 | letter);
        snprintf(name, sizeof(name), "BASLUS-006620000000%c", 'A' + letter);
        assert(CardStore_WriteNew(&store, g_CardProfileUsa.prefix, 0, name, block));
    }
    CardImport_Free(&source);
    CardSession_Init(&session, &store, &g_CardProfileUsa);
    session.dest = 0;
    assert(CardSession_Open(&session, path) && session.dest == 0 && session.plan.imports == 0);
    assert(strstr(CardSession_Message(&session, 0), "Card 1 is full"));
    CardSession_RowText(&session, 0, label, sizeof(label), value, sizeof(value), &tone);
    assert(!strcmp(value, "No free slot") && tone == CARD_TONE_WARN);
    CardSession_CycleDest(&session, 1);
    assert(session.plan.imports == 7 && strstr(CardSession_Message(&session, 0), "Card 2, Slots A"));
    CardSession_Free(&session);
}

static int same_file(const CardStore *store, const char *rel, const uint8_t *bytes) {
    char path[4400];
    size_t size = 0;
    path_of(path, sizeof(path), store, rel, NULL);
    uint8_t *now = SDL_LoadFile(path, &size);
    int same = now && size == CARD_BLOCK_SIZE && !memcmp(now, bytes, size);
    SDL_free(now);
    return same;
}

/* Slot history: a copy before every replace, ten per slot; Restore as an undoable operation. */
static void test_history(void) {
    CardStore store;
    CardImportSource source;
    static CardPlan plan;
    static CardVersion versions[CARD_HISTORY_MAX];
    static uint8_t block[CARD_BLOCK_SIZE], before[CARD_BLOCK_SIZE];
    static CardOp op;
    char id[CARD_OP_ID_SIZE], path[4400];
    open_store(&store, "history");
    load_sample(&source);
    assert(CardImport_Apply(&store, &g_CardProfileUsa, &source, NULL, &plan, id) == CARD_IMPORT_DONE);
    path_of(path, sizeof(path), &store, "bu00/BASLUS-006620000000A", NULL);

    /* The game saves over Slot A twelve times: each old version is kept, the oldest two drop off,
     * and keeping the same bytes twice makes one copy. */
    assert(!CardHistory_KeepFile("/nowhere/bu00/BASLUS-006620000000A"));
    assert(CardHistory_KeepFile(path) && !CardHistory_KeepFile(path));
    for (int i = 1; i <= 12; ++i) {
        memcpy(block, source.candidates[0].block, sizeof(block));
        block[0x400] = (uint8_t)i;
        assert(SDL_SaveFile(path, block, sizeof(block)));
        if (i < 12) assert(CardHistory_KeepFile(path));
    }
    int count = CardHistory_List(&store, &g_CardProfileUsa, versions, CARD_HISTORY_MAX);
    assert(count == CARD_HISTORY_KEEP);
    for (int i = 0; i < count; ++i) {
        assert(versions[i].card == 0 && versions[i].letter == 0 && !strcmp(versions[i].name, "BASLUS-006620000000A"));
        assert(versions[i].time > 0 && !strcmp(versions[i].title, "PE-01/00:59:59/DAY2"));
        if (i) assert(strcmp(versions[i - 1].file, versions[i].file) > 0);     /* newest first */
    }
    assert(CardHistory_List(&store, &g_CardProfileJapan, versions + 0, 1) == 0);
    count = CardHistory_List(&store, &g_CardProfileUsa, versions, CARD_HISTORY_MAX);

    /* Restoring what the slot already holds changes nothing. */
    memcpy(before, block, sizeof(before));
    path_of(path, sizeof(path), &store, "bu00/BASLUS-006620000000A", NULL);
    size_t newest_size = 0;
    char newest_path[4400];
    snprintf(newest_path, sizeof(newest_path), "%shistory/slots/bu00-A/%s", store.root, versions[0].file);
    uint8_t *newest_bytes = SDL_LoadFile(newest_path, &newest_size);
    assert(newest_bytes && SDL_SaveFile(path, newest_bytes, newest_size));
    SDL_free(newest_bytes);
    assert(CardHistory_Restore(&store, &g_CardProfileUsa, &versions[0], NULL) == CARD_RESTORE_SAME);
    assert(SDL_SaveFile(path, before, sizeof(before)));

    /* Restore the oldest kept version (the game's 2nd save). What was there is kept first. */
    memcpy(before, block, sizeof(before));                       /* the 12th save, in the slot now */
    CardVersion oldest = versions[count - 1];
    assert(CardHistory_Restore(&store, &g_CardProfileUsa, &oldest, id) == CARD_RESTORE_OK && id[0]);
    memcpy(block, source.candidates[0].block, sizeof(block));
    block[0x400] = 2;
    assert(same_file(&store, "bu00/BASLUS-006620000000A", block));
    count = CardHistory_List(&store, &g_CardProfileUsa, versions, CARD_HISTORY_MAX);
    assert(count == CARD_HISTORY_KEEP);
    char newest[4400];
    snprintf(newest, sizeof(newest), "history/slots/bu00-A/%s", versions[0].file);
    assert(same_file(&store, newest, before));                   /* the replaced save, kept */
    assert(CardJournal_Load(&store, id, &op) == 1 && !strcmp(op.kind, "restore") && op.count == 2);
    assert(!op.files[0].replaced && op.files[1].replaced);

    /* The restored version left the ten (the replaced save took a place); it lives in the slot. */
    for (int i = 0; i < count; ++i) assert(versions[i].hash != CardPlan_Hash(block));

    /* Undo puts the 12th save back. */
    assert(CardStore_Lock(&store) == CARD_LOCK_OK);
    assert(CardJournal_Undo(&store, id, &op) == CARD_UNDO_OK);
    CardStore_Unlock(&store);
    assert(op.files[0].outcome == CARD_FILE_REMOVED && op.files[1].outcome == CARD_FILE_RETURNED);
    assert(same_file(&store, "bu00/BASLUS-006620000000A", before));

    /* Into an empty slot: keep B, take it away by hand, restore it. */
    path_of(path, sizeof(path), &store, "bu00/BASLUS-006620000000B", NULL);
    assert(CardHistory_KeepFile(path) && SDL_RemovePath(path));
    count = CardHistory_List(&store, &g_CardProfileUsa, versions, CARD_HISTORY_MAX);
    CardVersion b = versions[0];
    int found = 0;
    for (int i = 0; i < count; ++i) if (versions[i].letter == 1) { b = versions[i]; ++found; }
    assert(found == 1);
    assert(CardHistory_Restore(&store, &g_CardProfileUsa, &b, id) == CARD_RESTORE_OK);
    assert(same_file(&store, "bu00/BASLUS-006620000000B", source.candidates[1].block));
    assert(CardJournal_Load(&store, id, &op) == 1 && op.count == 1);

    /* Busy, and a version that isn't there. */
    assert(CardStore_Lock(&store) == CARD_LOCK_OK);
    assert(CardHistory_Restore(&store, &g_CardProfileUsa, &b, NULL) == CARD_RESTORE_BUSY);
    CardStore_Unlock(&store);
    CardVersion missing = b;
    strcpy(missing.file, "20000101-000000-00-BASLUS-006620000000B");
    assert(CardHistory_Restore(&store, &g_CardProfileUsa, &missing, NULL) == CARD_RESTORE_NOT_FOUND);
    assert(!exists(&store, ".lock", NULL));
    CardImport_Free(&source);
}

/* The row whose label contains text, or -1. */
static int history_row(const CardSession *session, const char *text) {
    char label[192], value[96];
    CardTone tone;
    for (int row = 0; row < session->rows; ++row) {
        CardSession_RowText(session, row, label, sizeof(label), value, sizeof(value), &tone);
        if (strstr(label, text)) return row;
    }
    return -1;
}

/* Save history as the screen shows it: versions and operations newest first, restore and undo. */
static void test_history_session(void) {
    static CardSession session;
    static CardPlan plan;
    static uint8_t block[CARD_BLOCK_SIZE];
    CardStore store;
    CardImportSource source;
    CardTone tone;
    char id[CARD_OP_ID_SIZE], path[4400], label[192], value[96];
    open_store(&store, "history-session");
    CardSession_Init(&session, &store, &g_CardProfileUsa);
    assert(CardSession_OpenHistory(&session) && session.phase == CARD_SESSION_HISTORY && session.rows == 0);
    assert(strstr(CardSession_Message(&session, 0), "Nothing here yet"));
    assert(!CardSession_HistoryActivate(&session, 0) && !*CardSession_HistoryHint(&session, 0));

    /* An import, then the game saves over Slot A. */
    load_sample(&source);
    assert(CardImport_Apply(&store, &g_CardProfileUsa, &source, NULL, &plan, id) == CARD_IMPORT_DONE);
    path_of(path, sizeof(path), &store, "bu00/BASLUS-006620000000A", NULL);
    assert(CardHistory_KeepFile(path));
    memcpy(block, source.candidates[0].block, sizeof(block));
    block[0x400] ^= 0x5A;
    assert(SDL_SaveFile(path, block, sizeof(block)));

    assert(CardSession_OpenHistory(&session) && session.rows == 2 && session.version_count == 1);
    CardSession_RowText(&session, 0, label, sizeof(label), value, sizeof(value), &tone);
    assert(!strcmp(label, "Card 1, Slot A  PE-01/00:59:59/DAY2") && !strncmp(value, "Kept ", 5));
    CardSession_RowText(&session, 1, label, sizeof(label), value, sizeof(value), &tone);
    assert(!strcmp(label, "Imported 7 saves from Parasite_Eve_PS1_Sample_Card.srm") && tone == CARD_TONE_GOOD);
    assert(strstr(CardSession_HistoryHint(&session, 0), "Card 1, Slot A"));
    assert(strstr(CardSession_HistoryHint(&session, 1), "undoes this import"));
    assert(strstr(CardSession_Message(&session, 1), "Close its Save or Load screen"));
    CardSession_RowText(&session, 2, label, sizeof(label), value, sizeof(value), &tone);
    assert(!label[0] && !value[0]);

    /* Enter on the kept version restores it; the game's save goes to the top of the list. */
    assert(CardSession_HistoryActivate(&session, 0));
    assert(strstr(session.message, "Restored Card 1, Slot A"));
    assert(same_file(&store, "bu00/BASLUS-006620000000A", source.candidates[0].block));
    assert(session.version_count == 2 && session.rows == 4);
    int restore = history_row(&session, "Restored an earlier save to Card 1, Slot A");
    assert(restore >= 0);

    /* The version now in the slot: nothing to do. */
    int same = -1;
    for (int row = 0; row < session.rows; ++row)
        if (session.history[row] >= 0 && session.versions[session.history[row]].hash == CardPlan_Hash(source.candidates[0].block)) same = row;
    assert(same >= 0 && !CardSession_HistoryActivate(&session, same) && strstr(session.message, "already holds this save"));

    /* Undo the restore: the game's save is back. Then undo the import: Slot A was saved over, so
     * it stays; the other six go. */
    restore = history_row(&session, "Restored an earlier save");
    assert(CardSession_HistoryActivate(&session, restore) && strstr(session.message, "Undone: the cards are back"));
    assert(same_file(&store, "bu00/BASLUS-006620000000A", block));
    restore = history_row(&session, "Restored an earlier save");
    CardSession_RowText(&session, restore, label, sizeof(label), value, sizeof(value), &tone);
    assert(tone == CARD_TONE_MUTED && strstr(value, "undone"));
    session.message[0] = '\0';
    assert(!CardSession_HistoryActivate(&session, restore) && !session.message[0]);    /* nothing to do */
    assert(strstr(CardSession_HistoryHint(&session, restore), "was undone"));
    int import = history_row(&session, "Imported 7 saves");
    assert(CardSession_HistoryActivate(&session, import) && strstr(session.message, "1 save was kept"));
    assert(count_saves(&store, 0) == 1 && same_file(&store, "bu00/BASLUS-006620000000A", block));

    /* An operation still being written (another window, or one a crash will roll back) isn't listed. */
    static CardOp started;
    memset(&started, 0, sizeof(started));
    SDL_strlcpy(started.kind, "import", sizeof(started.kind));
    SDL_strlcpy(started.source, "/elsewhere/in-flight.mcd", sizeof(started.source));
    assert(CardJournal_Begin(&store, &started));
    int rows = session.rows;
    assert(CardSession_OpenHistory(&session) && session.rows == rows && history_row(&session, "in-flight") < 0);

    /* Busy. */
    assert(CardStore_Lock(&store) == CARD_LOCK_OK);
    assert(!CardSession_HistoryActivate(&session, history_row(&session, "Card 1, Slot A")));
    assert(strstr(session.message, "busy"));
    CardStore_Unlock(&store);
    CardSession_Free(&session);
    assert(!session.versions);
    CardImport_Free(&source);
}

/* Export card: a raw card with each save at its own letter, that imports back the same. */
static void test_export(void) {
    static uint8_t image[CARD_IMAGE_SIZE], block[CARD_BLOCK_SIZE];
    static CardPlan plan;
    CardStore store, other;
    CardImportSource source, back;
    CardCandidate found[CARD_SLOTS];
    CardFormat format;
    char id[CARD_OP_ID_SIZE], path[4400];
    open_store(&store, "export");
    assert(CardTransfer_ExportImage(&store, 0, image) == 0 && CardModel_IsImage(image));
    assert(CardTransfer_ExportImage(&store, 2, image) == -1 && CardTransfer_ExportImage(&store, -1, image) == -1);

    load_sample(&source);
    assert(CardImport_Apply(&store, &g_CardProfileUsa, &source, NULL, &plan, id) == CARD_IMPORT_DONE);
    /* Card 2: one save in Slot C, a Japanese save in Slot F, and things that aren't saves. */
    memcpy(block, source.candidates[0].block, sizeof(block));
    block[0x500] ^= 0x33;
    assert(CardStore_WriteNew(&store, g_CardProfileUsa.prefix, 1, "BASLUS-006620000000C", block));
    assert(CardStore_WriteNew(&store, g_CardProfileJapan.prefix, 1, "BISLPS-012300000000F", source.candidates[1].block));
    path_of(path, sizeof(path), &store, "bu10/BASLUS-006620000001C", NULL);
    assert(SDL_SaveFile(path, source.candidates[2].block, CARD_BLOCK_SIZE));   /* a second Slot C */
    path_of(path, sizeof(path), &store, "bu10/notes.txt", NULL);
    assert(SDL_SaveFile(path, "hi", 2));
    path_of(path, sizeof(path), &store, "bu10/BASLUS-006620000000D", NULL);
    assert(SDL_SaveFile(path, block, 100));                      /* wrong size */
    path_of(path, sizeof(path), &store, "bu10/BASLUS-006620000000E", NULL);
    memset(block, 0, sizeof(block));
    assert(SDL_SaveFile(path, block, sizeof(block)));            /* no save header */

    assert(CardTransfer_ExportImage(&store, 0, image) == 7);
    assert(CardCodec_Read(image, sizeof(image), "card.mcd", found, CARD_SLOTS, &format) == 7 && format == CARD_FORMAT_RAW);
    for (int i = 0; i < 7; ++i) {
        assert(found[i].source_slot == i && found[i].frame_ok && found[i].blocks == 1);
        assert(found[i].name[CARD_NAME_LENGTH - 1] == 'A' + i);
        assert(!memcmp(found[i].block, source.candidates[i].block, CARD_BLOCK_SIZE));
    }
    assert(CardTransfer_ExportImage(&store, 1, image) == 2);
    assert(CardCodec_Read(image, sizeof(image), "card.mcd", found, CARD_SLOTS, &format) == 2);
    assert(found[0].source_slot == 2 && !strcmp(found[0].name, "BASLUS-006620000000C"));
    assert(found[1].source_slot == 5 && !strcmp(found[1].name, "BISLPS-012300000000F"));

    /* Round trip: Card 1's export imports into an empty store at the same letters. */
    assert(CardTransfer_ExportImage(&store, 0, image) == 7);
    open_store(&other, "export-back");
    assert(CardImport_LoadBytes(image, sizeof(image), "Parasite_Eve_Card1.mcd", &back) == 1);
    assert(CardImport_Apply(&other, &g_CardProfileUsa, &back, NULL, &plan, id) == CARD_IMPORT_DONE && plan.imports == 7);
    for (int i = 0; i < 7; ++i) {
        char rel[64];
        assert(plan.items[i].card == 0 && plan.items[i].letter == i && !strcmp(plan.items[i].target, source.candidates[i].name));
        snprintf(rel, sizeof(rel), "bu00/%s", plan.items[i].target);
        assert(same_file(&other, rel, source.candidates[i].block));
    }
    CardImport_Free(&back);
    CardImport_Free(&source);
}

/* The import folder: listed by name, skipping folders and dot files; done files move aside. */
static void test_inbox(void) {
    static char names[CARD_INBOX_MAX][CARD_INBOX_NAME];
    CardStore store;
    char dir[4224], path[4400];
    const char *name = NULL;
    open_store(&store, "inbox");
    assert(!exists(&store, "import", NULL));
    assert(CardTransfer_InboxList(&store, names, CARD_INBOX_MAX) == 0 && exists(&store, "import", NULL));
    assert(CardTransfer_InboxDir(&store, dir, sizeof(dir)) && strstr(dir, "import/"));
    path_of(path, sizeof(path), &store, "import/b.mcd", NULL); assert(SDL_SaveFile(path, "b", 1));
    path_of(path, sizeof(path), &store, "import/a.srm", NULL); assert(SDL_SaveFile(path, "a", 1));
    path_of(path, sizeof(path), &store, "import/.DS_Store", NULL); assert(SDL_SaveFile(path, "x", 1));
    path_of(path, sizeof(path), &store, "import/sub", NULL); assert(SDL_CreateDirectory(path));
    assert(CardTransfer_InboxList(&store, names, CARD_INBOX_MAX) == 2);
    assert(!strcmp(names[0], "a.srm") && !strcmp(names[1], "b.mcd"));
    assert(CardTransfer_InboxList(&store, names, 1) == 1);

    path_of(path, sizeof(path), &store, "import/a.srm", NULL);
    assert(CardTransfer_InInbox(&store, path, &name) && !strcmp(name, "a.srm"));
    path_of(path, sizeof(path), &store, "import/sub/a.srm", NULL);
    assert(!CardTransfer_InInbox(&store, path, &name));
    path_of(path, sizeof(path), &store, "import/", NULL);
    assert(!CardTransfer_InInbox(&store, path, &name));
    path_of(path, sizeof(path), &store, "bu00/a.srm", NULL);
    assert(!CardTransfer_InInbox(&store, path, &name) && !CardTransfer_InInbox(&store, NULL, &name));

    /* Imported: moved to import/imported/, keeping a file of the same name that went before. */
    assert(CardTransfer_InboxDone(&store, "a.srm") && exists(&store, "import/imported/a.srm", NULL));
    assert(!exists(&store, "import/a.srm", NULL) && !CardTransfer_InboxDone(&store, "a.srm"));
    path_of(path, sizeof(path), &store, "import/a.srm", NULL); assert(SDL_SaveFile(path, "a2", 2));
    assert(CardTransfer_InboxDone(&store, "a.srm") && exists(&store, "import/imported/a.srm-2", NULL));
    assert(!CardTransfer_InboxDone(&store, "../bu00") && !CardTransfer_InboxDone(&store, "sub/x") &&
           !CardTransfer_InboxDone(&store, ".DS_Store") && !CardTransfer_InboxDone(&store, ""));
    assert(CardTransfer_InboxList(&store, names, CARD_INBOX_MAX) == 1 && !strcmp(names[0], "b.mcd"));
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
    test_session();
    test_history();
    test_history_session();
    test_export();
    test_inbox();
    puts("card journal: ok");
    return 0;
}
