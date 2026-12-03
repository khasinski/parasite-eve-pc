#ifndef PE_CHRYSLER_MAP_H
#define PE_CHRYSLER_MAP_H

#include <stdint.h>

typedef struct PeChryslerMapView {
    unsigned floor, layout, slot;
} PeChryslerMapView;

int pe_chrysler_map_view(int room, PeChryslerMapView *view);
int pe_chrysler_map_discover(const PeChryslerMapView *view);
void pe_chrysler_map_draw(const PeChryslerMapView *view, int width, int height,
                         void (*rect)(int, int, int, int, uint32_t));
void pe_chrysler_map_register(void);

#endif
