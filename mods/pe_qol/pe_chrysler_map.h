#ifndef PE_CHRYSLER_MAP_H
#define PE_CHRYSLER_MAP_H

#include <stdint.h>

typedef struct PeChryslerMapView {
    unsigned floor, layout, slot;
} PeChryslerMapView;

typedef struct PeChryslerMapOptions {
    int show_adjacent;   /* draw corridor stubs/links into unvisited reachable neighbors */
    int show_pois;       /* always highlight reachable stairs, lift, storeroom, and boss rooms */
    int reveal_floor;    /* reveal all reachable rooms and corridors on the current floor */
} PeChryslerMapOptions;

int pe_chrysler_map_view(int room, PeChryslerMapView *view);
int pe_chrysler_map_discover(const PeChryslerMapView *view);
void pe_chrysler_map_draw(const PeChryslerMapView *view, const PeChryslerMapOptions *opts,
                          int width, int height,
                          void (*rect)(int, int, int, int, uint32_t));
void pe_chrysler_map_register(void);

#endif
