#ifndef PE1_BOOT_IMPORT_OVERLAY_H
#define PE1_BOOT_IMPORT_OVERLAY_H
/* Import saves: the settings overlay's third modal panel (after the skip-cutscene prompt and the
 * screenshot note). It draws a CardSession (pe1/card_session.h) and tells main.c which row is
 * where; the session does the work. Desktop builds only (HOST_CARD_IMPORT_UI).
 *
 *   IMPORT SAVES                                  GAME PAUSED
 *   Parasite_Eve.mcd
 *   Memory card (.mcd, .mcr, .srm) · 7 saves found, 7 Parasite Eve
 *   [x] Slot A  PE-01/00:59:59/DAY2               -> Card 1, Slot A
 *   ...                                    (six rows, scrolling)
 *   Put saves on                          < Card 1, then Card 2 >
 *   Import 7 saves
 *   Cancel
 *   [ what happens, in words ]
 *
 * The same panel shows Save history (Settings > Discs): kept versions of each slot and past
 * imports and restores, newest first; Enter restores a version or undoes an operation. */
#if HOST_CARD_IMPORT_UI
#include "pe1/card_session.h"

static void OverlayPaintImport(OverlaySurface *surface, const HostOverlayState *state, const OverlayLayout *layout);

enum {
    IMPORT_PANEL_W = 700,
    IMPORT_HEADER_H = 128,
    IMPORT_LIST_ROWS = 6,
    IMPORT_ACTION_ROWS = 3,
    IMPORT_FOOTER_H = 104,
};

typedef enum ImportAction {
    IMPORT_ACT_NONE = -1,
    IMPORT_ACT_DEST,
    IMPORT_ACT_IMPORT,
    IMPORT_ACT_CANCEL,
    IMPORT_ACT_UNDO,
    IMPORT_ACT_ANOTHER,
    IMPORT_ACT_DONE,
} ImportAction;

typedef struct HostImportUi {
    CardSession session;
    int picking;        /* the system file picker is open */
    int busy;           /* the game is using the cards (refreshed every frame) */
    int return_to;      /* the Discs row to go back to on close; -1: close the overlay */
} HostImportUi;

static HostImportUi s_import;

static int ImportActions(ImportAction out[IMPORT_ACTION_ROWS]) {
    const CardSession *session = &s_import.session;
    int n = 0;
    if (s_import.picking) return 0;
    if (session->phase == CARD_SESSION_HISTORY) {
        out[n++] = IMPORT_ACT_DONE;
    } else if (session->phase == CARD_SESSION_CHOOSE) {
        out[n++] = IMPORT_ACT_DEST;
        out[n++] = IMPORT_ACT_IMPORT;
        out[n++] = IMPORT_ACT_CANCEL;
    } else if (session->phase == CARD_SESSION_RESULT) {
        if (session->op_id[0] && !session->undone) out[n++] = IMPORT_ACT_UNDO;
        out[n++] = IMPORT_ACT_ANOTHER;
        out[n++] = IMPORT_ACT_DONE;
    } else {
        out[n++] = IMPORT_ACT_ANOTHER;
        out[n++] = IMPORT_ACT_DONE;
    }
    return n;
}

/* Selectable rows: the list's rows, then the actions. */
static int ImportRowCount(void) {
    ImportAction actions[IMPORT_ACTION_ROWS];
    return s_import.session.rows + ImportActions(actions);
}

static ImportAction ImportActionAt(int row) {
    ImportAction actions[IMPORT_ACTION_ROWS];
    int n = ImportActions(actions), index = row - s_import.session.rows;
    return index >= 0 && index < n ? actions[index] : IMPORT_ACT_NONE;
}

static int ImportRowOfAction(ImportAction action) {
    ImportAction actions[IMPORT_ACTION_ROWS];
    int n = ImportActions(actions);
    for (int i = 0; i < n; ++i) if (actions[i] == action) return s_import.session.rows + i;
    return n ? s_import.session.rows : 0;
}

static int ImportDesignHeight(void) {
    return IMPORT_HEADER_H + IMPORT_LIST_ROWS * OVERLAY_ROW_H + OVERLAY_ACTION_GAP +
           IMPORT_ACTION_ROWS * OVERLAY_ROW_H + IMPORT_FOOTER_H;
}

/* Keeps the selected list row on screen. */
static void ImportScrollTo(HostOverlayState *state) {
    int rows = s_import.session.rows;
    if (state->row < rows) {
        if (state->row < state->scroll) state->scroll = state->row;
        if (state->row >= state->scroll + IMPORT_LIST_ROWS) state->scroll = state->row - IMPORT_LIST_ROWS + 1;
    }
    int most = rows > IMPORT_LIST_ROWS ? rows - IMPORT_LIST_ROWS : 0;
    if (state->scroll > most) state->scroll = most;
    if (state->scroll < 0) state->scroll = 0;
}

/* A selectable row's rectangle in design units; h 0 when the row is scrolled out of view. */
static OverlayRect ImportRowRect(const HostOverlayState *state, int row) {
    float x = (float)(OVERLAY_PAD / 2), w = (float)(IMPORT_PANEL_W - OVERLAY_PAD);
    int rows = s_import.session.rows;
    if (row < rows) {
        int slot = row - state->scroll;
        if (slot < 0 || slot >= IMPORT_LIST_ROWS) return (OverlayRect){0, 0, 0, 0};
        return (OverlayRect){x, (float)(IMPORT_HEADER_H + slot * OVERLAY_ROW_H), w, (float)OVERLAY_ROW_H};
    }
    float top = (float)(IMPORT_HEADER_H + IMPORT_LIST_ROWS * OVERLAY_ROW_H + OVERLAY_ACTION_GAP);
    return (OverlayRect){x, top + (float)((row - rows) * OVERLAY_ROW_H), w, (float)OVERLAY_ROW_H};
}

/* Row under a design-space point: -1 inside the panel but on no row, -2 outside it. */
static int ImportRowAtDesign(const HostOverlayState *state, float x, float y) {
    if (x < 0.0f || x >= (float)IMPORT_PANEL_W || y < 0.0f || y >= (float)ImportDesignHeight()) return -2;
    for (int row = 0, n = ImportRowCount(); row < n; ++row) {
        OverlayRect r = ImportRowRect(state, row);
        if (r.h > 0.0f && x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) return row;
    }
    return -1;
}

/* Cuts text to width with "..." at the end. */
static const char *ImportFit(const char *text, float em, float width, char out[256]) {
    SDL_strlcpy(out, text ? text : "", 256);
    size_t n = strlen(out);
    if (TextWidth(out, em) <= width) return out;
    while (n > 0) {
        out[--n] = '\0';
        if (n + 3 < 256) {
            strcat(out, "...");
            if (TextWidth(out, em) <= width) return out;
            out[n] = '\0';
        }
    }
    return out;
}

static Color ImportToneColor(CardTone tone, int selected) {
    switch (tone) {
    case CARD_TONE_GOOD: return selected ? kLookText : kLookSteel;
    case CARD_TONE_WARN: return kLookRed;
    case CARD_TONE_MUTED: return WithAlpha(kLookDim, 0.9f);
    default: return WithAlpha(kLookText, 0.85f);
    }
}

static void ImportCheckbox(OverlaySurface *surface, float s, float x, float mid, int ticked, int enabled) {
    const int size = (int)(14.0f * s), bx = (int)x, by = (int)(mid - 7.0f * s);
    Color frame = enabled ? WithAlpha(kLookSilver, 0.75f) : WithAlpha(kLookDim, 0.35f);
    LookFrame(surface, bx, by, size, size, frame);
    if (ticked) {
        const int inset = (int)(3.0f * s);
        LookRect(surface, bx + inset, by + inset, size - 2 * inset, size - 2 * inset, enabled ? kLookRed : WithAlpha(kLookRed, 0.5f));
    }
}

static void OverlayPaintImport(OverlaySurface *surface, const HostOverlayState *state, const OverlayLayout *layout) {
    Painter painter = {surface, state, layout->scale};
    const CardSession *session = &s_import.session;
    const float s = layout->scale;
    const float panelW = (float)IMPORT_PANEL_W, designH = (float)ImportDesignHeight();
    const float labelX = OverlayLabelX() * s, right = (panelW - (float)OVERLAY_PAD) * s;
    char line[256], fitted[256], label[192], value[96];
    uint8_t *solid;

    const int history = session->phase == CARD_SESSION_HISTORY;

    memset(surface->pixels, 0, (size_t)surface->w * (size_t)surface->h * 4u);
    PaintFrame(&painter, panelW * s, designH * s);
    LookTitle(&painter, panelW, (float)(IMPORT_HEADER_H - 60), history ? "SAVE HISTORY" : "IMPORT SAVES", "GAME PAUSED");
    if (history) {
        int ops = session->rows - session->version_count;
        DrawText(surface, (float)OVERLAY_PAD * s, 92.0f * s, 15.0f * s, "Newest first", kLookText, ALIGN_LEFT);
        snprintf(line, sizeof(line), "%d earlier save%s kept (the last %d per slot) \xB7 %d import%s and restore%s",
                 session->version_count, session->version_count == 1 ? "" : "s", CARD_HISTORY_KEEP,
                 ops, ops == 1 ? "" : "s", ops == 1 ? "" : "s");
        DrawText(surface, (float)OVERLAY_PAD * s, 113.0f * s, 13.0f * s,
                 ImportFit(line, 13.0f * s, (panelW - 2.0f * OVERLAY_PAD) * s, fitted), kLookSteel, ALIGN_LEFT);
    } else if (session->file[0])
        DrawText(surface, (float)OVERLAY_PAD * s, 92.0f * s, 15.0f * s,
                 ImportFit(session->file, 15.0f * s, (panelW - 2.0f * OVERLAY_PAD) * s, fitted), kLookText, ALIGN_LEFT);
    if (session->source.candidates) {
        CardSession_Summary(session, line, sizeof(line));
        DrawText(surface, (float)OVERLAY_PAD * s, 113.0f * s, 13.0f * s,
                 ImportFit(line, 13.0f * s, (panelW - 2.0f * OVERLAY_PAD) * s, fitted), kLookSteel, ALIGN_LEFT);
    }

    /* The list. */
    for (int slot = 0; slot < IMPORT_LIST_ROWS; ++slot) {
        int row = state->scroll + slot;
        if (row >= session->rows) break;
        OverlayRect rect = ImportRowRect(state, row);
        float top = rect.y * s, mid = top + (float)OVERLAY_ROW_H * 0.5f * s, baseline = mid + 5.0f * s;
        int selected = row == state->row;
        CardTone tone;
        LookRowBand(&painter, panelW, top, mid, selected, slot == 0);
        CardSession_RowText(session, row, label, sizeof(label), value, sizeof(value), &tone);
        int tickable = history || CardSession_Tickable(session, row);
        if (!history) ImportCheckbox(surface, s, labelX, mid, CardSession_Ticked(session, row), tickable);
        float valueW = TextWidth(value, 14.0f * s);
        float labelLeft = labelX + (history ? 0.0f : 24.0f * s), labelW = right - valueW - 18.0f * s - labelLeft;
        DrawText(surface, labelLeft, baseline, 15.0f * s, ImportFit(label, 15.0f * s, labelW, fitted),
                 WithAlpha(kLookText, tickable || tone != CARD_TONE_MUTED ? (selected ? 1.0f : 0.85f) : 0.55f), ALIGN_LEFT);
        DrawText(surface, right, baseline, 14.0f * s, value, ImportToneColor(tone, selected), ALIGN_RIGHT);
    }
    if (session->rows > IMPORT_LIST_ROWS) {
        float trackTop = (float)IMPORT_HEADER_H * s, trackH = (float)(IMPORT_LIST_ROWS * OVERLAY_ROW_H) * s;
        float thumbH = trackH * (float)IMPORT_LIST_ROWS / (float)session->rows;
        float thumbTop = trackTop + (trackH - thumbH) * (float)state->scroll / (float)(session->rows - IMPORT_LIST_ROWS);
        LookScrollBar(&painter, (panelW - (float)OVERLAY_PAD / 2.0f - 4.0f) * s, trackTop, trackH, thumbTop, thumbH);
    }
    if (!session->rows && !history) {
        const char *empty = s_import.picking ? "Choose a memory card or save in the window that opened."
                                             : "No file chosen.";
        DrawText(surface, labelX, ((float)IMPORT_HEADER_H + 40.0f) * s, 15.0f * s, empty, WithAlpha(kLookDim, 0.9f), ALIGN_LEFT);
    }

    /* The actions. */
    ImportAction actions[IMPORT_ACTION_ROWS];
    int count = ImportActions(actions);
    for (int i = 0; i < count; ++i) {
        int row = session->rows + i;
        OverlayRect rect = ImportRowRect(state, row);
        float top = rect.y * s, mid = top + (float)OVERLAY_ROW_H * 0.5f * s, baseline = mid + 6.0f * s;
        int selected = row == state->row;
        Color text = WithAlpha(kLookText, selected ? 1.0f : 0.78f);
        LookRowBand(&painter, panelW, top, mid, selected, i == 0);
        switch (actions[i]) {
        case IMPORT_ACT_DEST:
            PaintValueRow(&painter, "Put saves on", CardSession_DestText(session), mid, baseline, selected, 0, text);
            break;
        case IMPORT_ACT_IMPORT: {
            int n = session->plan.imports;
            int ready = n > 0 && !s_import.busy;
            if (n) snprintf(line, sizeof(line), "Import %d save%s", n, n == 1 ? "" : "s");
            else SDL_strlcpy(line, "Import", sizeof(line));
            DrawText(surface, labelX, baseline, 17.0f * s, line,
                     ready ? (selected ? kLookText : WithAlpha(kLookText, 0.9f)) : WithAlpha(kLookDim, 0.6f), ALIGN_LEFT);
            break;
        }
        case IMPORT_ACT_UNDO:
            DrawText(surface, labelX, baseline, 17.0f * s, "Undo this import", text, ALIGN_LEFT);
            break;
        case IMPORT_ACT_ANOTHER:
            DrawText(surface, labelX, baseline, 17.0f * s,
                     session->phase == CARD_SESSION_RESULT ? "Import another file..." : "Choose a file...", text, ALIGN_LEFT);
            break;
        case IMPORT_ACT_CANCEL:
            DrawText(surface, labelX, baseline, 17.0f * s, "Cancel", selected ? kLookRed : text, ALIGN_LEFT);
            break;
        case IMPORT_ACT_DONE:
            DrawText(surface, labelX, baseline, 17.0f * s, session->phase == CARD_SESSION_RESULT ? "Done" : "Close", text, ALIGN_LEFT);
            break;
        default:
            break;
        }
    }

    const char *message = s_import.picking ? "Choose a memory card or save in the window that opened."
                                           : CardSession_Message(&s_import.session, s_import.busy);
    if (history && (!message || !*message)) message = CardSession_HistoryHint(session, state->row);
    LookHelpBox(&painter, panelW, designH - (float)IMPORT_FOOTER_H + 6.0f, (float)(IMPORT_FOOTER_H - 16),
                message && *message ? message : "Drop a memory card or save on the game window, or choose one.",
                session->phase == CARD_SESSION_CHOOSE ? "Up/Down move   Enter tick   Left/Right card   Start import   Esc cancel"
                : history                            ? "Up/Down move   Enter restore or undo   Esc close"
                                                     : "Up/Down move   Enter choose   Esc close");
    solid = surface->pixels + (size_t)(surface->h - 1) * (size_t)surface->w * 4u;
    solid[3] = 255;
}

#endif /* HOST_CARD_IMPORT_UI */
#endif
