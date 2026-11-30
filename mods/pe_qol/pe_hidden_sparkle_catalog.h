/* Audited USA field anchors in native world units. For a pickup, native
 * collection bits suppress its cue. Entrances use a zero collection mask. */
static const SparkleSpot s_spots[] = {
    /* M029 -> M030. The transition itself fades out of view. */
    {29, 1, SECRET_ENTRANCE, {1055, -148, 3100, 0}, 540, 0, 0, 0, 0},
#include "pe_hidden_pickup_rows.inc"
    {.room = -1},
};
