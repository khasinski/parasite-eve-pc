/* Operation journal (pe1/card_journal.h). */
#include "pe1/card_journal.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *s_states[] = {"started", "done", "undone", "rolled-back"};
static const char *s_outcomes[] = {"", "removed", "kept", "gone", "returned"};

const char *CardJournal_StateText(CardOpState state) {
    return state >= CARD_OP_STARTED && state <= CARD_OP_ROLLED_BACK ? s_states[state] : "?";
}

const char *CardJournal_OutcomeText(CardOpOutcome outcome) {
    return outcome >= CARD_FILE_ADDED && outcome <= CARD_FILE_RETURNED ? s_outcomes[outcome] : "?";
}

/* Ids are made here, but also come from the command line: digits and '-' only, so one can never
 * name a path outside history/. */
static int valid_id(const char *id) {
    if (!id || strlen(id) < 15 || strlen(id) >= CARD_OP_ID_SIZE || id[8] != '-') return 0;
    for (int i = 0; i < 15; ++i)
        if (i != 8 && (id[i] < '0' || id[i] > '9')) return 0;
    if (id[15]) {
        if (id[15] != '-' || id[16] < '1' || id[16] > '9') return 0;
        for (const char *p = id + 17; *p; ++p) if (*p < '0' || *p > '9') return 0;
    }
    return 1;
}

static int history_dir(const CardStore *store, char *out, size_t size) {
    snprintf(out, size, "%shistory%c", store->root, CardStore_Sep(store->root));
    return CardStore_Exists(out) || SDL_CreateDirectory(out);
}

static void op_path(const CardStore *store, const char *id, const char *file, char *out, size_t size) {
    char sep = CardStore_Sep(store->root);
    snprintf(out, size, "%shistory%c%s%c%s", store->root, sep, id, sep, file);
}

int CardJournal_Save(const CardStore *store, const CardOp *op) {
    char path[4352], source[1024];
    size_t size = 512 + (size_t)op->count * 64 + sizeof(source);
    char *text = SDL_malloc(size);
    if (!text || !valid_id(op->id)) { SDL_free(text); return 0; }
    /* One line per key: a newline in the path would split it. */
    SDL_strlcpy(source, op->source, sizeof(source));
    for (char *p = source; *p; ++p) if (*p == '\n' || *p == '\r') *p = ' ';
    int n = snprintf(text, size, "format %d\nkind %s\nstate %s\ntime %lld\nsource %s\nsource-hash %016llx\n",
                     CARD_JOURNAL_FORMAT, op->kind, CardJournal_StateText(op->state),
                     (long long)op->time, source, (unsigned long long)op->source_hash);
    for (int i = 0; i < op->count && n > 0 && (size_t)n < size; ++i) {
        const CardOpFile *f = &op->files[i];
        n += snprintf(text + n, size - (size_t)n, "%s %d %s %016llx%s%s\n", f->replaced ? "was" : "add", f->card + 1, f->name,
                      (unsigned long long)f->hash, f->outcome ? " " : "", CardJournal_OutcomeText(f->outcome));
    }
    int ok = n > 0 && (size_t)n < size;
    op_path(store, op->id, "op.txt", path, sizeof(path));
    ok = ok && CardStore_WriteAtomic(path, text, (size_t)n);
    SDL_free(text);
    return ok;
}

int CardJournal_Begin(const CardStore *store, CardOp *op) {
    char history[4224], dir[4352];
    SDL_DateTime date;
    if (!history_dir(store, history, sizeof(history))) return 0;
    op->format = CARD_JOURNAL_FORMAT;
    op->state = CARD_OP_STARTED;
    op->time = CardStore_Now();
    if (!SDL_TimeToDateTime((SDL_Time)op->time * SDL_NS_PER_SECOND, &date, false)) return 0;
    for (int copy = 1; copy < 1000; ++copy) {
        int n = snprintf(op->id, sizeof(op->id), "%04d%02d%02d-%02d%02d%02d", date.year, date.month,
                         date.day, date.hour, date.minute, date.second);
        if (copy > 1) snprintf(op->id + n, sizeof(op->id) - (size_t)n, "-%d", copy);
        snprintf(dir, sizeof(dir), "%s%s", history, op->id);
        if (CardStore_Exists(dir)) continue;
        return SDL_CreateDirectory(dir) && CardJournal_Save(store, op);
    }
    return 0;
}

static int parse_file(const char *value, CardOpFile *f) {
    char name[64] = "", outcome[16] = "";
    unsigned long long hash = 0;
    int card = 0;
    memset(f, 0, sizeof(*f));
    if (sscanf(value, "%d %63s %llx %15s", &card, name, &hash, outcome) < 3) return 0;
    if (card < 1 || card > CARD_PORTS || strlen(name) != CARD_NAME_LENGTH) return 0;
    f->card = card - 1;
    memcpy(f->name, name, CARD_NAME_LENGTH + 1);
    f->hash = hash;
    for (int i = CARD_FILE_REMOVED; i <= CARD_FILE_RETURNED; ++i)
        if (!strcmp(outcome, s_outcomes[i])) f->outcome = (CardOpOutcome)i;
    return 1;
}

int CardJournal_Load(const CardStore *store, const char *id, CardOp *op) {
    char path[4352];
    size_t size = 0;
    memset(op, 0, sizeof(*op));
    op->state = CARD_OP_DONE;
    if (!valid_id(id)) return 0;
    SDL_strlcpy(op->id, id, sizeof(op->id));
    op_path(store, id, "op.txt", path, sizeof(path));
    char *text = SDL_LoadFile(path, &size);
    if (!text) return 0;
    int state_seen = 0;
    for (char *line = text, *next; line && *line; line = next) {
        next = strchr(line, '\n');
        if (next) *next++ = '\0';
        size_t length = strlen(line);
        if (length && line[length - 1] == '\r') line[length - 1] = '\0';
        char *value = strchr(line, ' ');
        if (!value) continue;
        *value++ = '\0';
        if (!strcmp(line, "format")) op->format = atoi(value);
        else if (!strcmp(line, "kind")) SDL_strlcpy(op->kind, value, sizeof(op->kind));
        else if (!strcmp(line, "time")) op->time = strtoll(value, NULL, 10);
        else if (!strcmp(line, "source")) SDL_strlcpy(op->source, value, sizeof(op->source));
        else if (!strcmp(line, "source-hash")) op->source_hash = strtoull(value, NULL, 16);
        else if (!strcmp(line, "state")) {
            for (int i = CARD_OP_STARTED; i <= CARD_OP_ROLLED_BACK; ++i)
                if (!strcmp(value, s_states[i])) { op->state = (CardOpState)i; state_seen = 1; }
        } else if ((!strcmp(line, "add") || !strcmp(line, "was")) && op->count < CARD_PLAN_MAX) {
            if (parse_file(value, &op->files[op->count])) op->files[op->count++].replaced = line[0] == 'w';
        }
    }
    SDL_free(text);
    if (op->format > CARD_JOURNAL_FORMAT) return -1;
    return op->format >= 1 && state_seen && op->kind[0];
}

typedef struct CardIdList {
    char (*ids)[CARD_OP_ID_SIZE];
    int count, max;
} CardIdList;

static SDL_EnumerationResult SDLCALL Card_CollectId(void *userdata, const char *dirname, const char *name) {
    CardIdList *list = userdata;
    (void)dirname;
    if (valid_id(name) && list->count < list->max) SDL_strlcpy(list->ids[list->count++], name, CARD_OP_ID_SIZE);
    return SDL_ENUM_CONTINUE;
}

/* Newest first: by the timestamp, then by the "-N" added when two shared a second. */
static int SDLCALL compare_ids(const void *a, const void *b) {
    const char *x = a, *y = b;
    const char *dx = strchr(x + 9, '-'), *dy = strchr(y + 9, '-');
    size_t bx = dx ? (size_t)(dx - x) : strlen(x), by = dy ? (size_t)(dy - y) : strlen(y);
    int order = strncmp(x, y, bx < by ? bx : by);
    if (order) return -order;
    if (bx != by) return bx < by ? 1 : -1;
    long nx = dx ? strtol(dx + 1, NULL, 10) : 1, ny = dy ? strtol(dy + 1, NULL, 10) : 1;
    return nx == ny ? 0 : nx < ny ? 1 : -1;
}

int CardJournal_List(const CardStore *store, char (*ids)[CARD_OP_ID_SIZE], int max) {
    char history[4224];
    CardIdList list = {ids, 0, max};
    snprintf(history, sizeof(history), "%shistory%c", store->root, CardStore_Sep(store->root));
    if (max <= 0 || !CardStore_Exists(history)) return 0;
    SDL_EnumerateDirectory(history, Card_CollectId, &list);
    SDL_qsort(ids, (size_t)list.count, CARD_OP_ID_SIZE, compare_ids);
    return list.count;
}

int CardJournal_Revert(const CardStore *store, CardOp *op, CardOpState to) {
    char keep[4352], file[64];
    for (int i = 0; i < op->count; ++i) {
        CardOpFile *f = &op->files[i];
        if (f->replaced || f->outcome != CARD_FILE_ADDED) continue;
        snprintf(file, sizeof(file), "%s-%s", CardStore_CardLabel(f->card), f->name);
        op_path(store, op->id, file, keep, sizeof(keep));
        /* A second undo of the same name (restore of a restore) needs its own file. */
        for (int copy = 2; CardStore_Exists(keep) && copy < 100; ++copy) {
            snprintf(file, sizeof(file), "%s-%s-%d", CardStore_CardLabel(f->card), f->name, copy);
            op_path(store, op->id, file, keep, sizeof(keep));
        }
        switch (CardStore_TakeIfSame(store, f->card, f->name, f->hash, keep)) {
        case CARD_TAKE_MOVED: f->outcome = CARD_FILE_REMOVED; break;
        case CARD_TAKE_GONE: f->outcome = CARD_FILE_GONE; break;
        case CARD_TAKE_CHANGED: f->outcome = CARD_FILE_KEPT; break;
        default:
            /* Left as "added": the record stays as it was, so it can be tried again. */
            SDL_Log("Memory cards: could not take %s %s back for operation %s",
                    CardStore_CardLabel(f->card), f->name, op->id);
            CardJournal_Save(store, op);
            return 0;
        }
    }
    /* Then the saves it replaced go back, where nothing else holds their slot now. */
    for (int i = 0; i < op->count; ++i) {
        CardOpFile *f = &op->files[i];
        if (!f->replaced || f->outcome != CARD_FILE_ADDED) continue;
        snprintf(file, sizeof(file), "was-%s-%s", CardStore_CardLabel(f->card), f->name);
        op_path(store, op->id, file, keep, sizeof(keep));
        size_t size = 0;
        uint8_t *block = SDL_LoadFile(keep, &size);
        char prefix[CARD_PREFIX_LENGTH + 1];
        SDL_strlcpy(prefix, f->name, sizeof(prefix));
        if (block && size == CARD_BLOCK_SIZE && CardPlan_Hash(block) == f->hash &&
            CardStore_WriteNew(store, prefix, f->card, f->name, block))
            f->outcome = CARD_FILE_RETURNED;
        else if (!block)
            f->outcome = CARD_FILE_GONE;
        else
            f->outcome = CARD_FILE_KEPT;    /* the slot is taken: it stays in the operation's folder */
        SDL_free(block);
    }
    op->state = to;
    return CardJournal_Save(store, op);
}

unsigned CardJournal_Recover(const CardStore *store) {
    static char ids[256][CARD_OP_ID_SIZE];
    unsigned recovered = 0;
    CardOp *op = SDL_malloc(sizeof(*op));
    if (!op) return 0;
    int count = CardJournal_List(store, ids, 256);
    for (int i = 0; i < count; ++i) {
        if (CardJournal_Load(store, ids[i], op) != 1 || op->state != CARD_OP_STARTED) continue;
        SDL_Log("Memory cards: operation %s (%s) was interrupted; taking its saves back", op->id, op->kind);
        if (CardJournal_Revert(store, op, CARD_OP_ROLLED_BACK)) ++recovered;
    }
    SDL_free(op);
    return recovered;
}

CardUndoResult CardJournal_Undo(const CardStore *store, const char *id, CardOp *out) {
    CardOp *op = out ? out : SDL_malloc(sizeof(*op));
    CardUndoResult result;
    if (!op) return CARD_UNDO_FAILED;
    int loaded = CardJournal_Load(store, id, op);
    if (loaded < 0) result = CARD_UNDO_NEWER;
    else if (!loaded) result = CARD_UNDO_NOT_FOUND;
    else if (op->state != CARD_OP_DONE) result = CARD_UNDO_NOT_DONE;
    else result = CardJournal_Revert(store, op, CARD_OP_UNDONE) ? CARD_UNDO_OK : CARD_UNDO_FAILED;
    if (op != out) SDL_free(op);
    return result;
}
