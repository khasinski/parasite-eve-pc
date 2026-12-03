#include <string.h>

#include "pe_chrysler_map.h"
#include "pe_extension_store.h"
#include "pe1/font.h"
#include "pe1/map_selection.h"

enum { NORTH = 1, WEST = 2, SOUTH = 4, EAST = 8, ALL = 15 };
enum { LAST_FLOOR = 70, GRID_SIZE = 8, SLOT_MAX = 100 };
enum { LIFT_LANDING = 3, LIFT_CAR = 4, STOREROOM = 5, BOSS_FIRST = 6, BOSS_LAST = 8 };

/* Native corridor scripts use actions 20–23 for up, left, down and right.
 * Lift interiors and shared boss templates take their openings from the
 * connecting corridor. Stair exits to another floor are not drawn as links. */
static const uint8_t s_openings[] = {
    SOUTH, SOUTH, NORTH, WEST | EAST, 0, WEST | EAST, ALL, ALL, ALL,
    NORTH | SOUTH, WEST | EAST, SOUTH, NORTH, EAST, WEST, ALL,
    NORTH | WEST | EAST, SOUTH | WEST | EAST, NORTH | SOUTH | WEST,
    NORTH | SOUTH | EAST, WEST | NORTH, NORTH | EAST, WEST | SOUTH, SOUTH | EAST
};

typedef struct ChryslerFloorVisits {
    uint8_t layout_tag;
    uint8_t bits[GRID_SIZE];
} ChryslerFloorVisits;

static ChryslerFloorVisits s_visits[LAST_FLOOR];
static const PeExtensionSection s_section = {
    .key = "pe_qol/chrysler_map", .version = 1, .min_reader = 1,
    .size = sizeof s_visits, .data = s_visits
};
static int s_registered;

static int pe_chrysler_code(const FontGlyphTable *table, unsigned slot) {
    if (slot >= table->slots.count || slot >= SLOT_MAX) return -1;
    const unsigned group = table->slots.indices[slot];
    if (group >= table->groups.count || group >= sizeof table->groups.codes) return -1;
    const unsigned code = table->groups.codes[group];
    return code < sizeof s_openings ? (int)code : -1;
}

static int pe_chrysler_coord(const FontGlyphTable *table, unsigned slot, unsigned *x, unsigned *y) {
    const unsigned col = table->slots.groupKeys[slot], row = table->slots.unknownC9[slot];
    if ((col | row) & 1u || col >= 2 * GRID_SIZE || row >= 2 * GRID_SIZE) return 0;
    *x = col / 2;
    *y = row / 2;
    return 1;
}

static int pe_chrysler_above(const FontGlyphTable *table, unsigned slot) {
    unsigned x, y;
    if (!pe_chrysler_coord(table, slot, &x, &y) || y == 0) return -1;
    for (unsigned i = 0; i < table->slots.count && i < SLOT_MAX; i++) {
        unsigned col, row;
        if (pe_chrysler_coord(table, i, &col, &row) && col == x && row == y - 1)
            return (int)i;
    }
    return -1;
}

static int pe_chrysler_is_boss(int code) {
    return code >= BOSS_FIRST && code <= BOSS_LAST;
}

static int pe_chrysler_boss_door(int upper, int lower) {
    /* Some fixed layouts use the lift-car tile code for the boss doorway. */
    return lower == STOREROOM && (upper == LIFT_CAR || pe_chrysler_is_boss(upper));
}

int pe_chrysler_map_view(int room, PeChryslerMapView *view) {
    const FontGlyphSelectionState *state = &g_FontSelectionState;
    if (!state->active || state->table != &g_FontActiveGlyphTable ||
        state->codeIndex < 2 || state->codeIndex > LAST_FLOOR ||
        state->code >= state->table->codeCount) return 0;
    const int code = pe_chrysler_code(state->table, state->selected);
    unsigned x, y;
    if (code < 0 || !pe_chrysler_coord(state->table, state->selected, &x, &y)) return 0;
    const unsigned band = (state->codeIndex - 1) / 10;
    const s8 *name = g_MapFilenameTable[g_MapSelectIndexTable[band].filename_index[code]].name;
    const int expected = (name[2] - '0') * 100 + (name[3] - '0') * 10 + name[4] - '0';
    int slot = state->selected;
    const int boss = room == 295 || (room >= 434 && room <= 437);
    if (boss && code == STOREROOM) {
        /* Script_EncodeBarcode transfers straight from M294 to the boss
         * without advancing the floor selector from the storeroom tile. */
        slot = pe_chrysler_above(state->table, state->selected);
        if (slot < 0 || !pe_chrysler_boss_door(pe_chrysler_code(state->table, (unsigned)slot), code))
            return 0;
    } else if (room != expected && !(expected == 295 && boss)) return 0;
    *view = (PeChryslerMapView){state->codeIndex, state->code, (unsigned)slot};
    return 1;
}

int pe_chrysler_map_discover(const PeChryslerMapView *view) {
    ChryslerFloorVisits *visits = &s_visits[view->floor - 1];
    unsigned x, y;
    if (!s_registered || !pe_chrysler_coord(&g_FontActiveGlyphTable, view->slot, &x, &y)) return 0;
    const unsigned tag = view->layout + 1;
    const unsigned bit = 1u << x;
    if (visits->layout_tag == tag && (visits->bits[y] & bit)) return 0;
    if (pe_extension_enable(&s_section) != PE_REG_OK) return 0;
    if (visits->layout_tag != tag) {
        memset(visits->bits, 0, sizeof visits->bits);
        visits->layout_tag = (uint8_t)tag;
    }
    visits->bits[y] |= (uint8_t)bit;
    return 1;
}

static void pe_chrysler_link(void (*rect)(int, int, int, int, uint32_t), int x, int y,
                             int to_x, int to_y) {
    if (x == to_x) rect(x - 1, y, 3, to_y - y + 1, 0x6d7a86);
    else rect(x, y - 1, to_x - x + 1, 3, 0x6d7a86);
}

void pe_chrysler_map_draw(const PeChryslerMapView *view, int width, int height,
                         void (*rect)(int, int, int, int, uint32_t)) {
    const FontGlyphTable *table = &g_FontActiveGlyphTable;
    const ChryslerFloorVisits *visits = &s_visits[view->floor - 1];
    int grid[GRID_SIZE][GRID_SIZE];
    int left = GRID_SIZE, top = GRID_SIZE, right = 0, bottom = 0;
    unsigned count = table->slots.count;
    if (count > SLOT_MAX) count = SLOT_MAX;
    for (unsigned y = 0; y < GRID_SIZE; y++)
        for (unsigned x = 0; x < GRID_SIZE; x++) grid[y][x] = -1;
    for (unsigned i = 0; i < count; i++) {
        unsigned col, row;
        if (pe_chrysler_code(table, i) < 0 || !pe_chrysler_coord(table, i, &col, &row)) continue;
        const int x = (int)col, y = (int)row;
        grid[y][x] = (int)i;
        if (x < left) left = x;
        if (x > right) right = x;
        if (y < top) top = y;
        if (y > bottom) bottom = y;
    }

    /* Fit the whole floor so discovery never changes the zoom or centre. */
    const int cols = right - left, rows = bottom - top;
    if (cols < 0 || rows < 0) return;
    enum { MARGIN = 3, MAX_TILE = 7, MAX_STEP = 14 };
    int step = MAX_STEP;
    if (cols && (width - 2 * MARGIN - MAX_TILE) / cols < step)
        step = (width - 2 * MARGIN - MAX_TILE) / cols;
    if (rows && (height - 2 * MARGIN - MAX_TILE) / rows < step)
        step = (height - 2 * MARGIN - MAX_TILE) / rows;
    if (step < 5) return;
    const int origin_x = (width - cols * step) / 2 - left * step;
    const int origin_y = (height - rows * step) / 2 - top * step;
    const int tile = step >= 11 ? MAX_TILE : 5;
    const int radius = tile / 2;

    const int stored = visits->layout_tag == view->layout + 1;
    for (unsigned y = 0; y < GRID_SIZE; y++) {
        for (unsigned x = 0; x < GRID_SIZE; x++) {
            const int i = grid[y][x];
            if (i < 0 || !stored || !(visits->bits[y] & (1u << x))) continue;
            const int code = pe_chrysler_code(table, (unsigned)i);
            const unsigned open = s_openings[code];
            const int px = origin_x + step * (int)x, py = origin_y + step * (int)y;
            if (open & EAST) {
                unsigned to = x + 1;
                while (to < GRID_SIZE && grid[y][to] < 0) to++;
                if (to < GRID_SIZE && (visits->bits[y] & (1u << to)) &&
                    (s_openings[pe_chrysler_code(table, (unsigned)grid[y][to])] & WEST))
                    pe_chrysler_link(rect, px, py, origin_x + step * (int)to, py);
            }
            if ((open & SOUTH) || code == LIFT_CAR) {
                unsigned to = y + 1;
                while (to < GRID_SIZE && grid[to][x] < 0) to++;
                if (to < GRID_SIZE && (visits->bits[to] & (1u << x))) {
                    const int other = pe_chrysler_code(table, (unsigned)grid[to][x]);
                    const int door = to == y + 1 &&
                        (pe_chrysler_boss_door(code, other) ||
                         (code == LIFT_CAR && other == LIFT_LANDING));
                    if (door || ((open & SOUTH) && (s_openings[other] & NORTH)))
                        pe_chrysler_link(rect, px, py, px, origin_y + step * (int)to);
                }
            }
        }
    }
    for (unsigned y = 0; y < GRID_SIZE; y++) {
        for (unsigned x = 0; x < GRID_SIZE; x++) {
            const int i = grid[y][x], active = i == (int)view->slot;
            if (i < 0 || (!active && (!stored || !(visits->bits[y] & (1u << x))))) continue;
            const int code = pe_chrysler_code(table, (unsigned)i);
            uint32_t fill = 0x354755;
            if (code <= 2) fill = 0x286552;                /* stairs */
            else if (code <= LIFT_CAR) fill = 0x4277a5;    /* elevator */
            else if (code == STOREROOM) fill = 0x76638e;   /* storeroom */
            if (pe_chrysler_is_boss(code) ||
                (y + 1 < GRID_SIZE && grid[y + 1][x] >= 0 &&
                 pe_chrysler_boss_door(code, pe_chrysler_code(table, (unsigned)grid[y + 1][x]))))
                fill = 0x9e4e49;
            const int px = origin_x + step * (int)x - radius;
            const int py = origin_y + step * (int)y - radius;
            rect(px, py, tile, tile, active ? 0xffef9b : 0x8b99a4);
            rect(px + 1, py + 1, tile - 2, tile - 2, fill);
        }
    }
}

void pe_chrysler_map_register(void) {
    s_registered = pe_extension_register(&s_section) == 0;
}
