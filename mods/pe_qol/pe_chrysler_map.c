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
                             int to_x, int to_y, uint32_t color) {
    if (x == to_x) {
        const int y0 = y < to_y ? y : to_y;
        const int y1 = y < to_y ? to_y : y;
        rect(x - 1, y0, 3, y1 - y0 + 1, color);
    } else {
        const int x0 = x < to_x ? x : to_x;
        const int x1 = x < to_x ? to_x : x;
        rect(x0, y - 1, x1 - x0 + 1, 3, color);
    }
}

/* Crisp 3x5 pixel glyphs for the top-left "FLOOR NN" label (bit 2 = left, bit 0 = right). */
static const uint8_t *pe_chrysler_glyph(char c) {
    static const uint8_t digits[10][5] = {
        {7, 5, 5, 5, 7}, /* 0 */ {2, 6, 2, 2, 7}, /* 1 */
        {7, 1, 7, 4, 7}, /* 2 */ {7, 1, 7, 1, 7}, /* 3 */
        {5, 5, 7, 1, 1}, /* 4 */ {7, 4, 7, 1, 7}, /* 5 */
        {7, 4, 7, 5, 7}, /* 6 */ {7, 1, 1, 1, 1}, /* 7 */
        {7, 5, 7, 5, 7}, /* 8 */ {7, 5, 7, 1, 7}  /* 9 */
    };
    static const uint8_t g_f[5] = {7, 4, 6, 4, 4};
    static const uint8_t g_l[5] = {4, 4, 4, 4, 7};
    static const uint8_t g_o[5] = {7, 5, 5, 5, 7};
    static const uint8_t g_r[5] = {6, 5, 6, 5, 5};
    if (c >= '0' && c <= '9') return digits[c - '0'];
    if (c == 'F') return g_f;
    if (c == 'L') return g_l;
    if (c == 'O') return g_o;
    if (c == 'R') return g_r;
    return NULL;
}

static void pe_chrysler_draw_floor_label(unsigned floor,
                                         void (*rect)(int, int, int, int, uint32_t)) {
    char label[12];
    int len = 0;
    label[len++] = 'F';
    label[len++] = 'L';
    label[len++] = 'O';
    label[len++] = 'O';
    label[len++] = 'R';
    label[len++] = ' ';
    if (floor >= 10) label[len++] = (char)('0' + (floor / 10) % 10);
    label[len++] = (char)('0' + floor % 10);
    int x = 3;
    const int y = 3;
    const uint32_t color = 0xc47cff;
    for (int i = 0; i < len; i++) {
        const uint8_t *g = pe_chrysler_glyph(label[i]);
        if (g) {
            for (int r = 0; r < 5; r++) {
                for (int c = 0; c < 3; c++) {
                    if (g[r] & (1u << (2 - c))) rect(x + c, y + r, 1, 1, color);
                }
            }
        }
        x += (label[i] == ' ') ? 3 : 4;
    }
}

static int pe_chrysler_has_east_link(const FontGlyphTable *table, int grid[GRID_SIZE][GRID_SIZE],
                                     unsigned x, unsigned y, unsigned *out_x) {
    const int i = grid[y][x];
    if (i < 0) return 0;
    const int code = pe_chrysler_code(table, (unsigned)i);
    if (code < 0 || !(s_openings[code] & EAST)) return 0;
    unsigned to = x + 1;
    while (to < GRID_SIZE && grid[y][to] < 0) to++;
    if (to >= GRID_SIZE) return 0;
    const int other = pe_chrysler_code(table, (unsigned)grid[y][to]);
    if (other < 0 || !(s_openings[other] & WEST)) return 0;
    *out_x = to;
    return 1;
}

static int pe_chrysler_has_south_link(const FontGlyphTable *table, int grid[GRID_SIZE][GRID_SIZE],
                                      unsigned x, unsigned y, unsigned *out_y) {
    const int i = grid[y][x];
    if (i < 0) return 0;
    const int code = pe_chrysler_code(table, (unsigned)i);
    if (code < 0 || (!(s_openings[code] & SOUTH) && code != LIFT_CAR)) return 0;
    unsigned to = y + 1;
    while (to < GRID_SIZE && grid[to][x] < 0) to++;
    if (to >= GRID_SIZE) return 0;
    const int other = pe_chrysler_code(table, (unsigned)grid[to][x]);
    if (other < 0) return 0;
    const int door = to == y + 1 &&
        (pe_chrysler_boss_door(code, other) || (code == LIFT_CAR && other == LIFT_LANDING));
    if (!door && !((s_openings[code] & SOUTH) && (s_openings[other] & NORTH))) return 0;
    *out_y = to;
    return 1;
}

static int pe_chrysler_is_poi(const FontGlyphTable *table, int grid[GRID_SIZE][GRID_SIZE],
                              unsigned x, unsigned y) {
    const int i = grid[y][x];
    if (i < 0) return 0;
    const int code = pe_chrysler_code(table, (unsigned)i);
    if (code < 0) return 0;
    if (code <= STOREROOM || pe_chrysler_is_boss(code)) return 1;
    if (y + 1 < GRID_SIZE && grid[y + 1][x] >= 0 &&
        pe_chrysler_boss_door(code, pe_chrysler_code(table, (unsigned)grid[y + 1][x])))
        return 1;
    return 0;
}

/* Mark only rooms reachable from Aya's active cell so inaccessible/disconnected rooms are excluded. */
static void pe_chrysler_mark_reachable(const FontGlyphTable *table, int grid[GRID_SIZE][GRID_SIZE],
                                       unsigned start_x, unsigned start_y,
                                       uint8_t reachable[GRID_SIZE][GRID_SIZE]) {
    uint8_t qx[GRID_SIZE * GRID_SIZE], qy[GRID_SIZE * GRID_SIZE];
    unsigned head = 0, tail = 0;
    memset(reachable, 0, GRID_SIZE * GRID_SIZE);
    if (start_x >= GRID_SIZE || start_y >= GRID_SIZE || grid[start_y][start_x] < 0) return;
    reachable[start_y][start_x] = 1;
    qx[tail] = (uint8_t)start_x;
    qy[tail] = (uint8_t)start_y;
    tail++;
    while (head < tail) {
        const unsigned x = qx[head], y = qy[head];
        unsigned to;
        head++;
        if (pe_chrysler_has_east_link(table, grid, x, y, &to) && !reachable[y][to]) {
            reachable[y][to] = 1;
            qx[tail] = (uint8_t)to; qy[tail] = (uint8_t)y; tail++;
        }
        if (pe_chrysler_has_south_link(table, grid, x, y, &to) && !reachable[to][x]) {
            reachable[to][x] = 1;
            qx[tail] = (uint8_t)x; qy[tail] = (uint8_t)to; tail++;
        }
        /* Check reverse links from west/north neighbors. */
        for (unsigned wx = 0; wx < x; wx++) {
            if (pe_chrysler_has_east_link(table, grid, wx, y, &to) && to == x && !reachable[y][wx]) {
                reachable[y][wx] = 1;
                qx[tail] = (uint8_t)wx; qy[tail] = (uint8_t)y; tail++;
            }
        }
        for (unsigned ny = 0; ny < y; ny++) {
            if (pe_chrysler_has_south_link(table, grid, x, ny, &to) && to == y && !reachable[ny][x]) {
                reachable[ny][x] = 1;
                qx[tail] = (uint8_t)x; qy[tail] = (uint8_t)ny; tail++;
            }
        }
    }
}

void pe_chrysler_map_draw(const PeChryslerMapView *view, const PeChryslerMapOptions *opts,
                          int width, int height,
                          void (*rect)(int, int, int, int, uint32_t)) {
    const FontGlyphTable *table = &g_FontActiveGlyphTable;
    const ChryslerFloorVisits *visits = &s_visits[view->floor - 1];
    const int show_adjacent = opts && opts->show_adjacent;
    const int show_pois = opts && opts->show_pois;
    const int reveal_floor = opts && opts->reveal_floor;
    int grid[GRID_SIZE][GRID_SIZE];
    uint8_t reachable[GRID_SIZE][GRID_SIZE];
    int left = GRID_SIZE, top = GRID_SIZE, right = 0, bottom = 0;
    unsigned active_x = GRID_SIZE, active_y = GRID_SIZE;
    unsigned count = table->slots.count;
    if (count > SLOT_MAX) count = SLOT_MAX;
    for (unsigned y = 0; y < GRID_SIZE; y++)
        for (unsigned x = 0; x < GRID_SIZE; x++) grid[y][x] = -1;
    for (unsigned i = 0; i < count; i++) {
        unsigned col, row;
        if (pe_chrysler_code(table, i) < 0 || !pe_chrysler_coord(table, i, &col, &row)) continue;
        grid[row][col] = (int)i;
        if (i == view->slot) { active_x = col; active_y = row; }
    }

    pe_chrysler_draw_floor_label(view->floor, rect);
    pe_chrysler_mark_reachable(table, grid, active_x, active_y, reachable);

    for (unsigned y = 0; y < GRID_SIZE; y++) {
        for (unsigned x = 0; x < GRID_SIZE; x++) {
            if (grid[y][x] < 0 || !reachable[y][x]) continue;
            if ((int)x < left) left = (int)x;
            if ((int)x > right) right = (int)x;
            if ((int)y < top) top = (int)y;
            if ((int)y > bottom) bottom = (int)y;
        }
    }

    /* Fit the whole reachable floor below the top-left floor label so discovery never shifts zoom. */
    const int cols = right - left, rows = bottom - top;
    if (cols < 0 || rows < 0) return;
    enum { MARGIN = 3, TOP_MARGIN = 10, MAX_TILE = 7, MAX_STEP = 14 };
    int step = MAX_STEP;
    if (cols && (width - 2 * MARGIN - MAX_TILE) / cols < step)
        step = (width - 2 * MARGIN - MAX_TILE) / cols;
    if (rows && (height - TOP_MARGIN - MARGIN - MAX_TILE) / rows < step)
        step = (height - TOP_MARGIN - MARGIN - MAX_TILE) / rows;
    if (step < 5) return;
    const int origin_x = (width - cols * step) / 2 - left * step;
    const int origin_y = TOP_MARGIN + ((height - TOP_MARGIN - MARGIN) - rows * step) / 2 - top * step;
    const int tile = step >= 11 ? MAX_TILE : 5;
    const int radius = tile / 2;

    const int stored = visits->layout_tag == view->layout + 1;
    uint8_t tile_drawn[GRID_SIZE][GRID_SIZE];
    memset(tile_drawn, 0, sizeof tile_drawn);
    for (unsigned y = 0; y < GRID_SIZE; y++) {
        for (unsigned x = 0; x < GRID_SIZE; x++) {
            if (grid[y][x] < 0 || !reachable[y][x]) continue;
            const int active = grid[y][x] == (int)view->slot;
            const int visited = active || (stored && (visits->bits[y] & (1u << x)));
            if (visited || reveal_floor || (show_pois && pe_chrysler_is_poi(table, grid, x, y))) {
                tile_drawn[y][x] = visited ? 2 : 1;
            }
        }
    }

    /* Pass 1: corridor links (visited-to-visited, revealed, or adjacent unexplored stubs). */
    for (unsigned y = 0; y < GRID_SIZE; y++) {
        for (unsigned x = 0; x < GRID_SIZE; x++) {
            if (grid[y][x] < 0 || !reachable[y][x]) continue;
            const int px = origin_x + step * (int)x, py = origin_y + step * (int)y;
            const int vis_a = tile_drawn[y][x] == 2;
            unsigned to;
            if (pe_chrysler_has_east_link(table, grid, x, y, &to) && reachable[y][to]) {
                const int vis_b = tile_drawn[y][to] == 2;
                const int tx = origin_x + step * (int)to;
                if (vis_a && vis_b) {
                    pe_chrysler_link(rect, px, py, tx, py, 0x6d7a86);
                } else if (reveal_floor) {
                    pe_chrysler_link(rect, px, py, tx, py, 0x3d4a56);
                } else if (show_adjacent && (vis_a || vis_b)) {
                    if (tile_drawn[y][x] && tile_drawn[y][to]) {
                        pe_chrysler_link(rect, px, py, tx, py, 0x526272);
                    } else if (vis_a) {
                        pe_chrysler_link(rect, px, py, px + ((tx - px) * 2) / 3, py, 0x526272);
                    } else {
                        pe_chrysler_link(rect, tx - ((tx - px) * 2) / 3, py, tx, py, 0x526272);
                    }
                }
            }
            if (pe_chrysler_has_south_link(table, grid, x, y, &to) && reachable[to][x]) {
                const int vis_b = tile_drawn[to][x] == 2;
                const int ty = origin_y + step * (int)to;
                if (vis_a && vis_b) {
                    pe_chrysler_link(rect, px, py, px, ty, 0x6d7a86);
                } else if (reveal_floor) {
                    pe_chrysler_link(rect, px, py, px, ty, 0x3d4a56);
                } else if (show_adjacent && (vis_a || vis_b)) {
                    if (tile_drawn[y][x] && tile_drawn[to][x]) {
                        pe_chrysler_link(rect, px, py, px, ty, 0x526272);
                    } else if (vis_a) {
                        pe_chrysler_link(rect, px, py, px, py + ((ty - py) * 2) / 3, 0x526272);
                    } else {
                        pe_chrysler_link(rect, px, ty - ((ty - py) * 2) / 3, px, ty, 0x526272);
                    }
                }
            }
        }
    }

    /* Pass 2: room tiles (active gold, visited bright, unvisited POI / revealed dimmed). */
    for (unsigned y = 0; y < GRID_SIZE; y++) {
        for (unsigned x = 0; x < GRID_SIZE; x++) {
            if (!tile_drawn[y][x]) continue;
            const int i = grid[y][x], active = i == (int)view->slot;
            const int visited = tile_drawn[y][x] == 2;
            const int code = pe_chrysler_code(table, (unsigned)i);
            uint32_t fill = visited ? 0x354755 : 0x222e3a;
            uint32_t outline = active ? 0xffef9b : (visited ? 0x8b99a4 : 0x525f6b);
            if (code <= 2) {
                fill = 0x286552;                /* stairs */
                if (!active && !visited) outline = 0x55a888;
            } else if (code <= LIFT_CAR) {
                fill = 0x4277a5;                /* elevator */
                if (!active && !visited) outline = 0x74a9d8;
            } else if (code == STOREROOM) {
                fill = 0x76638e;                /* storeroom */
                if (!active && !visited) outline = 0xa98fc9;
            }
            if (pe_chrysler_is_boss(code) ||
                (y + 1 < GRID_SIZE && grid[y + 1][x] >= 0 &&
                 pe_chrysler_boss_door(code, pe_chrysler_code(table, (unsigned)grid[y + 1][x])))) {
                fill = 0x9e4e49;                /* boss */
                if (!active && !visited) outline = 0xd97d77;
            }
            const int px = origin_x + step * (int)x - radius;
            const int py = origin_y + step * (int)y - radius;
            rect(px, py, tile, tile, outline);
            rect(px + 1, py + 1, tile - 2, tile - 2, fill);
        }
    }
}

void pe_chrysler_map_register(void) {
    s_registered = pe_extension_register(&s_section) == 0;
}
