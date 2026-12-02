/* Import screen state (pe1/card_session.h). */
#include "pe1/card_session.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>

void CardSession_Init(CardSession *session, const CardStore *store, const CardProfile *profile) {
    memset(session, 0, sizeof(*session));
    session->store = *store;
    session->profile = profile;
    session->dest = -1;
}

void CardSession_Free(CardSession *session) {
    CardImport_Free(&session->source);
    SDL_free(session->versions);
    session->versions = NULL;
    session->version_count = session->op_count = 0;
    session->phase = CARD_SESSION_EMPTY;
    session->rows = 0;
}

static void reset(CardSession *session) {
    CardImport_Free(&session->source);
    SDL_free(session->versions);
    session->versions = NULL;
    session->version_count = session->op_count = 0;
    session->phase = CARD_SESSION_EMPTY;
    session->rows = 0;
    session->message[0] = session->op_id[0] = '\0';
    session->undone = 0;
    memset(session->take, 1, sizeof(session->take));
}

static void set_file(CardSession *session, const char *path) {
    const char *base = path ? path : "";
    for (const char *p = base; *p; ++p) if (*p == '/' || *p == '\\') base = p + 1;
    SDL_strlcpy(session->file, base, sizeof(session->file));
}

static int opened(CardSession *session, int loaded) {
    if (loaded <= 0) {
        snprintf(session->message, sizeof(session->message), loaded < 0
                 ? "%s isn't a memory card or save this version can read. Try a .mcd, .mcr, .srm, .gme or .mcs file."
                 : "%s couldn't be read.", session->file);
        CardImport_Free(&session->source);
        return 0;
    }
    session->phase = CARD_SESSION_CHOOSE;
    CardSession_Replan(session);
    return 1;
}

int CardSession_Open(CardSession *session, const char *path) {
    reset(session);
    set_file(session, path);
    return opened(session, CardImport_Load(path, &session->source));
}

int CardSession_OpenBytes(CardSession *session, const uint8_t *bytes, size_t size, const char *name) {
    reset(session);
    set_file(session, name);
    return opened(session, CardImport_LoadBytes(bytes, size, name, &session->source));
}

static int importable(CardVerdict verdict) { return verdict == CARD_OK || verdict == CARD_SKIPPED; }

void CardSession_Replan(CardSession *session) {
    CardChoices choices = {session->take, session->dest};
    CardImport_Plan(&session->store, session->profile, &session->source, &choices, &session->plan);
    session->rows = 0;
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < session->plan.count; ++i)
            if (importable(session->plan.items[i].verdict) == !pass) session->order[session->rows++] = i;
}

static const CardPlanItem *item_at(const CardSession *session, int row) {
    return row >= 0 && row < session->rows ? &session->plan.items[session->order[row]] : NULL;
}

int CardSession_Tickable(const CardSession *session, int row) {
    const CardPlanItem *item = item_at(session, row);
    return session->phase == CARD_SESSION_CHOOSE && item && importable(item->verdict);
}

int CardSession_Ticked(const CardSession *session, int row) {
    const CardPlanItem *item = item_at(session, row);
    return item && item->verdict == CARD_OK;
}

void CardSession_Toggle(CardSession *session, int row) {
    if (!CardSession_Tickable(session, row)) return;
    int candidate = item_at(session, row)->candidate;
    session->take[candidate] = !session->take[candidate];
    CardSession_Replan(session);
}

void CardSession_CycleDest(CardSession *session, int step) {
    if (session->phase != CARD_SESSION_CHOOSE) return;
    session->dest = (session->dest + 1 + (step < 0 ? 2 : 1)) % 3 - 1;
    CardSession_Replan(session);
}

const char *CardSession_DestText(const CardSession *session) {
    return session->dest == 0 ? "Card 1 only" : session->dest == 1 ? "Card 2 only" : "Card 1, then Card 2";
}

void CardSession_Summary(const CardSession *session, char *out, size_t size) {
    int ours = 0;
    for (int i = 0; i < session->plan.count; ++i)
        ours += session->plan.items[i].verdict != CARD_OTHER_GAME;
    if (session->phase == CARD_SESSION_EMPTY && !session->source.candidates) { snprintf(out, size, "%s", session->file); return; }
    snprintf(out, size, "%s \xB7 %d save%s found, %d Parasite Eve", CardCodec_FormatName(session->source.format),
             session->plan.count, session->plan.count == 1 ? "" : "s", ours);
}

static const char *short_reason(CardVerdict verdict) {
    switch (verdict) {
    case CARD_OTHER_GAME: return "Another game";
    case CARD_OTHER_RELEASE: return "Other release (USA / Japan)";
    case CARD_BAD_LINKS: case CARD_TOO_BIG: case CARD_NOT_A_SAVE: return "Not a usable save";
    case CARD_BAD_NAME: return "Not a slot the game uses";
    case CARD_DAMAGED: return "Damaged";
    case CARD_NO_ROOM: return "No free slot";
    case CARD_SKIPPED: return "Not imported";
    default: return "";
    }
}

static const CardOpFile *undone_file(const CardSession *session, const CardPlanItem *item) {
    for (int i = 0; i < session->undo.count; ++i)
        if (session->undo.files[i].card == item->card && !strcmp(session->undo.files[i].name, item->target))
            return &session->undo.files[i];
    return NULL;
}

static void history_row_text(const CardSession *session, int row, char *label, size_t label_size,
                             char *value, size_t value_size, CardTone *tone);

void CardSession_RowText(const CardSession *session, int row, char *label, size_t label_size,
                         char *value, size_t value_size, CardTone *tone) {
    if (session->phase == CARD_SESSION_HISTORY) { history_row_text(session, row, label, label_size, value, value_size, tone); return; }
    const CardPlanItem *item = item_at(session, row);
    char title[72];
    label[0] = value[0] = '\0';
    *tone = CARD_TONE_MUTED;
    if (!item) return;
    const CardCandidate *c = &session->source.candidates[item->candidate];
    int letter = session->source.format == CARD_FORMAT_RAW || session->source.format == CARD_FORMAT_GME
                     ? 'A' + c->source_slot
                     : strlen(c->name) == CARD_NAME_LENGTH ? c->name[CARD_NAME_LENGTH - 1] : 0;
    if (c->blocks != 1 || !CardModel_SaveTitle(c->block, title, sizeof(title)))
        SDL_strlcpy(title, c->name[0] ? c->name : "(no name)", sizeof(title));
    if (letter >= 'A' && letter <= 'Z') snprintf(label, label_size, "Slot %c  %s", letter, title);
    else snprintf(label, label_size, "%s", title);

    switch (item->verdict) {
    case CARD_OK:
        if (session->phase == CARD_SESSION_RESULT) {
            const CardOpFile *f = session->undone ? undone_file(session, item) : NULL;
            if (f && f->outcome == CARD_FILE_KEPT) {
                snprintf(value, value_size, "Kept: saved over since");
                *tone = CARD_TONE_WARN;
            } else if (session->undone) {
                snprintf(value, value_size, "Taken back");
            } else if (session->op_id[0]) {
                snprintf(value, value_size, "Added: Card %d, Slot %c", item->card + 1, 'A' + item->letter);
                *tone = CARD_TONE_GOOD;
            } else {
                snprintf(value, value_size, "Not imported");
            }
        } else {
            snprintf(value, value_size, "-> Card %d, Slot %c", item->card + 1, 'A' + item->letter);
            *tone = CARD_TONE_GOOD;
        }
        break;
    case CARD_ALREADY_THERE:
        snprintf(value, value_size, "Already on Card %d, Slot %c", item->card + 1, 'A' + item->letter);
        break;
    case CARD_DAMAGED: case CARD_NO_ROOM:
        snprintf(value, value_size, "%s", short_reason(item->verdict));
        *tone = CARD_TONE_WARN;
        break;
    default:
        snprintf(value, value_size, "%s", short_reason(item->verdict));
        break;
    }
}

/* "Card 1, Slots C, D, E" or "Card 1, Slot N and Card 2, Slots A, B". */
static void where(const CardSession *session, char *out, size_t size) {
    size_t n = 0;
    out[0] = '\0';
    for (int card = 0; card < CARD_PORTS; ++card) {
        int count = 0;
        for (int i = 0; i < session->plan.count; ++i)
            count += session->plan.items[i].verdict == CARD_OK && session->plan.items[i].card == card;
        if (!count || n >= size) continue;
        n += (size_t)snprintf(out + n, size - n, "%sCard %d, Slot%s ", n ? " and " : "", card + 1, count > 1 ? "s" : "");
        int first = 1;
        for (int i = 0; i < session->plan.count && n < size; ++i) {
            const CardPlanItem *item = &session->plan.items[i];
            if (item->verdict != CARD_OK || item->card != card) continue;
            n += (size_t)snprintf(out + n, size - n, "%s%c", first ? "" : ", ", 'A' + item->letter);
            first = 0;
        }
    }
}

const char *CardSession_Message(CardSession *session, int busy) {
    if (session->phase == CARD_SESSION_HISTORY && busy)
        return "The game is using the memory cards. Close its Save or Load screen, then restore.";
    if (session->phase != CARD_SESSION_CHOOSE) return session->message;
    const CardPlan *plan = &session->plan;
    int ours = 0, there = 0, full = 0, ticked_off = 0, other_release = 0;
    for (int i = 0; i < plan->count; ++i) {
        CardVerdict v = plan->items[i].verdict;
        ours += v != CARD_OTHER_GAME && v != CARD_OTHER_RELEASE;
        other_release += v == CARD_OTHER_RELEASE;
        there += v == CARD_ALREADY_THERE;
        full += v == CARD_NO_ROOM;
        ticked_off += v == CARD_SKIPPED;
    }
    if (busy) {
        snprintf(session->message, sizeof(session->message),
                 "The game is using the memory cards. Close its Save or Load screen, then import.");
    } else if (plan->imports) {
        char at[96];
        where(session, at, sizeof(at));
        snprintf(session->message, sizeof(session->message), "%d save%s will go to %s. Nothing on your cards is replaced.%s",
                 plan->imports, plan->imports == 1 ? "" : "s", at, full ? " Some don't fit: the cards are full." : "");
    } else if (full) {
        snprintf(session->message, sizeof(session->message),
                 "%s full. Free a slot in the game's Load screen, or undo an older import.",
                 session->dest < 0 ? "Card 1 and Card 2 are" : session->dest ? "Card 2 is" : "Card 1 is");
    } else if (ticked_off) {
        snprintf(session->message, sizeof(session->message), "Nothing is ticked.");
    } else if (there && there == ours) {
        snprintf(session->message, sizeof(session->message), "These saves are already on your memory cards.");
    } else if (!ours && other_release) {
        snprintf(session->message, sizeof(session->message),
                 "Nothing to import: these are saves for the other release of Parasite Eve (%s).",
                 session->profile == &g_CardProfileUsa ? "Japanese" : "North American");
    } else if (!ours) {
        char title[72] = "";
        for (int i = 0; i < session->source.count && !title[0]; ++i)
            if (session->source.candidates[i].blocks >= 1)
                CardModel_SaveTitle(session->source.candidates[i].block, title, sizeof(title));
        snprintf(session->message, sizeof(session->message), "Nothing to import: no Parasite Eve (%s) saves here.%s%s%s",
                 session->profile->release, title[0] ? " It holds saves such as \"" : "", title, title[0] ? "\"." : "");
    } else {
        snprintf(session->message, sizeof(session->message), "Nothing here can be imported; each row says why.");
    }
    return session->message;
}

CardImportStatus CardSession_Import(CardSession *session) {
    CardChoices choices = {session->take, session->dest};
    if (session->phase != CARD_SESSION_CHOOSE) return CARD_IMPORT_NOTHING;
    CardImportStatus status = CardImport_Apply(&session->store, session->profile, &session->source, &choices,
                                               &session->plan, session->op_id);
    if (status == CARD_IMPORT_BUSY) {
        snprintf(session->message, sizeof(session->message), "The memory cards are busy. Try again in a moment.");
        return status;
    }
    if (status == CARD_IMPORT_NOTHING) {
        session->rows = 0;
        CardSession_Replan(session);
        CardSession_Message(session, 0);
        return status;
    }
    session->phase = CARD_SESSION_RESULT;
    session->rows = 0;
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < session->plan.count; ++i)
            if (importable(session->plan.items[i].verdict) == !pass) session->order[session->rows++] = i;
    if (status == CARD_IMPORT_DONE) {
        char at[96];
        where(session, at, sizeof(at));
        snprintf(session->message, sizeof(session->message), "%d save%s imported into %s. Load %s from the game's Load screen.",
                 session->plan.imports, session->plan.imports == 1 ? "" : "s", at, session->plan.imports == 1 ? "it" : "them");
    } else {
        session->op_id[0] = '\0';
        snprintf(session->message, sizeof(session->message),
                 "The import failed and was taken back. Your memory cards are as they were.");
    }
    return status;
}

int CardSession_Undo(CardSession *session) {
    if (session->phase != CARD_SESSION_RESULT || !session->op_id[0] || session->undone) return 0;
    CardLockResult lock = CardStore_Lock(&session->store);
    if (lock != CARD_LOCK_OK) {
        snprintf(session->message, sizeof(session->message), "The memory cards are busy. Try Undo again in a moment.");
        return 0;
    }
    CardUndoResult result = CardJournal_Undo(&session->store, session->op_id, &session->undo);
    CardStore_Unlock(&session->store);
    if (result != CARD_UNDO_OK) {
        snprintf(session->message, sizeof(session->message), "Undo didn't work; nothing was changed.");
        return 0;
    }
    int removed = 0, kept = 0;
    for (int i = 0; i < session->undo.count; ++i) {
        removed += session->undo.files[i].outcome == CARD_FILE_REMOVED;
        kept += session->undo.files[i].outcome == CARD_FILE_KEPT;
    }
    session->undone = 1;
    if (kept) snprintf(session->message, sizeof(session->message),
                       "Import undone: %d save%s taken back. %d kept, because the game saved over %s since.",
                       removed, removed == 1 ? "" : "s", kept, kept == 1 ? "it" : "them");
    else snprintf(session->message, sizeof(session->message), "Import undone: %d save%s taken back. Your cards are as they were.",
                  removed, removed == 1 ? "" : "s");
    return 1;
}

/* ---- Save history ---- */

static void when(int64_t time, char *out, size_t size) {
    static const char *months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    SDL_DateTime date;
    if (time <= 0 || !SDL_TimeToDateTime((SDL_Time)time * SDL_NS_PER_SECOND, &date, true) || date.month < 1 || date.month > 12) {
        snprintf(out, size, "earlier");
        return;
    }
    snprintf(out, size, "%d %s %02d:%02d", date.day, months[date.month - 1], date.hour, date.minute);
}

int CardSession_OpenHistory(CardSession *session) {
    static char ids[CARD_SESSION_OPS][CARD_OP_ID_SIZE];
    static CardOp op;
    reset(session);
    session->phase = CARD_SESSION_HISTORY;
    SDL_strlcpy(session->file, "Save history", sizeof(session->file));
    session->versions = SDL_calloc(CARD_HISTORY_MAX, sizeof(CardVersion));
    if (!session->versions) return 0;
    session->version_count = CardHistory_List(&session->store, session->profile, session->versions, CARD_HISTORY_MAX);
    int count = CardJournal_List(&session->store, ids, CARD_SESSION_OPS);
    for (int i = 0; i < count; ++i) {
        if (CardJournal_Load(&session->store, ids[i], &op) != 1 || op.state == CARD_OP_STARTED) continue;
        CardSessionOp *o = &session->ops[session->op_count++];
        SDL_strlcpy(o->id, op.id, sizeof(o->id));
        SDL_strlcpy(o->kind, op.kind, sizeof(o->kind));
        o->state = op.state;
        o->time = op.time;
        o->count = 0;
        o->card = o->letter = -1;
        for (int f = 0; f < op.count; ++f) {
            if (op.files[f].replaced) continue;
            if (!o->count++ && strlen(op.files[f].name) == CARD_NAME_LENGTH) {
                o->card = op.files[f].card;
                o->letter = op.files[f].name[CARD_NAME_LENGTH - 1] - 'A';
            }
        }
        const char *base = op.source;
        for (const char *p = op.source; *p; ++p) if (*p == '/' || *p == '\\') base = p + 1;
        SDL_strlcpy(o->source, base, sizeof(o->source));
    }
    /* Newest first: both lists already are, so merge them. */
    int v = 0, o = 0;
    session->rows = 0;
    while (v < session->version_count || o < session->op_count) {
        int take_version = o >= session->op_count ||
                           (v < session->version_count && session->versions[v].time >= session->ops[o].time);
        session->history[session->rows++] = take_version ? v++ : -1 - o++;
    }
    if (!session->rows)
        snprintf(session->message, sizeof(session->message),
                 "Nothing here yet. When the game saves over a slot, the old save is kept here, and so is every import.");
    return 1;
}

static void history_row_text(const CardSession *session, int row, char *label, size_t label_size,
                             char *value, size_t value_size, CardTone *tone) {
    char at[32];
    label[0] = value[0] = '\0';
    *tone = CARD_TONE_NORMAL;
    if (row < 0 || row >= session->rows) return;
    int index = session->history[row];
    if (index >= 0) {
        const CardVersion *v = &session->versions[index];
        when(v->time, at, sizeof(at));
        snprintf(label, label_size, "Card %d, Slot %c  %s", v->card + 1, 'A' + v->letter, v->title[0] ? v->title : v->name);
        snprintf(value, value_size, "Kept %s", at);
        return;
    }
    const CardSessionOp *o = &session->ops[-1 - index];
    when(o->time, at, sizeof(at));
    if (!strcmp(o->kind, "import"))
        snprintf(label, label_size, "Imported %d save%s from %s", o->count, o->count == 1 ? "" : "s", o->source);
    else if (!strcmp(o->kind, "restore") && o->card >= 0 && o->letter >= 0 && o->letter < CARD_SLOTS)
        snprintf(label, label_size, "Restored an earlier save to Card %d, Slot %c", o->card + 1, 'A' + o->letter);
    else
        snprintf(label, label_size, "%s (%s)", o->kind, o->source);
    if (o->state == CARD_OP_DONE) { snprintf(value, value_size, "%s", at); *tone = CARD_TONE_GOOD; }
    else { snprintf(value, value_size, "%s, %s", CardJournal_StateText(o->state), at); *tone = CARD_TONE_MUTED; }
}

const char *CardSession_HistoryHint(const CardSession *session, int row) {
    static char hint[200];
    if (session->phase != CARD_SESSION_HISTORY || row < 0 || row >= session->rows) return "";
    int index = session->history[row];
    if (index >= 0) {
        const CardVersion *v = &session->versions[index];
        snprintf(hint, sizeof(hint), "Enter puts this save back in Card %d, Slot %c. What's there now is kept here first, so you can switch back.",
                 v->card + 1, 'A' + v->letter);
    } else if (session->ops[-1 - index].state == CARD_OP_DONE) {
        snprintf(hint, sizeof(hint), "Enter undoes this %s. Saves the game has written since are left alone.", session->ops[-1 - index].kind);
    } else {
        snprintf(hint, sizeof(hint), "This %s was %s.", session->ops[-1 - index].kind, CardJournal_StateText(session->ops[-1 - index].state));
    }
    return hint;
}

int CardSession_HistoryActivate(CardSession *session, int row) {
    char message[sizeof(session->message)];
    if (session->phase != CARD_SESSION_HISTORY || row < 0 || row >= session->rows) return 0;
    int index = session->history[row], ok = 0;
    if (index >= 0) {
        CardVersion v = session->versions[index];
        switch (CardHistory_Restore(&session->store, session->profile, &v, NULL)) {
        case CARD_RESTORE_OK:
            snprintf(message, sizeof(message), "Restored Card %d, Slot %c. The save it replaced is at the top of this list.",
                     v.card + 1, 'A' + v.letter);
            ok = 1;
            break;
        case CARD_RESTORE_SAME: snprintf(message, sizeof(message), "Card %d, Slot %c already holds this save.", v.card + 1, 'A' + v.letter); break;
        case CARD_RESTORE_BUSY: snprintf(message, sizeof(message), "The memory cards are busy. Try again in a moment."); break;
        default: snprintf(message, sizeof(message), "That save couldn't be restored; nothing was changed."); break;
        }
    } else {
        CardSessionOp o = session->ops[-1 - index];
        if (o.state != CARD_OP_DONE) return 0;
        CardLockResult lock = CardStore_Lock(&session->store);
        if (lock != CARD_LOCK_OK) {
            snprintf(message, sizeof(message), "The memory cards are busy. Try again in a moment.");
        } else {
            CardJournal_Recover(&session->store);
            CardUndoResult result = CardJournal_Undo(&session->store, o.id, &session->undo);
            CardStore_Unlock(&session->store);
            int kept = 0;
            for (int i = 0; i < session->undo.count; ++i) kept += session->undo.files[i].outcome == CARD_FILE_KEPT;
            if (result == CARD_UNDO_OK && kept)
                snprintf(message, sizeof(message), "Undone. %d save%s kept, because the game saved over %s since.", kept, kept == 1 ? " was" : "s were", kept == 1 ? "it" : "them");
            else if (result == CARD_UNDO_OK)
                snprintf(message, sizeof(message), "Undone: the cards are back as they were before this %s.", o.kind);
            else
                snprintf(message, sizeof(message), "This %s couldn't be undone; nothing was changed.", o.kind);
            ok = result == CARD_UNDO_OK;
        }
    }
    CardSession_OpenHistory(session);
    SDL_strlcpy(session->message, message, sizeof(session->message));
    return ok;
}
