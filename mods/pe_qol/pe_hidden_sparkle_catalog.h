/* Audited USA field anchors in native world units. For a pickup, native
 * collection bits suppress its cue. An entrance uses the bit that opens it, or
 * a zero mask when it is always open. */
static const SparkleSpot s_spots[] = {
    /* M029 -> M030. The transition itself fades out of view. */
    {29, 1, SECRET_ENTRANCE, {1055, -148, 3100, 0}, 540, 0, 0, 0, 0},
    /* M016: the cracked storeroom wall. Inspecting it breaks a hole Aya can
     * crawl through, which sets the bit; the open hole then shows itself. */
    {16, 1, SECRET_ENTRANCE, {-700, -170, 1010, 0}, 420, 24, 0x00800000u, 0, 0},
#include "pe_hidden_pickup_rows.inc"
    {.room = -1},
};
