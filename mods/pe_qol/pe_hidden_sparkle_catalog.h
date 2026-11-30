/* Audited USA field anchors in native world units. For a pickup, native
 * collection bits suppress its cue. Entrances use a zero collection mask. */
static const SparkleSpot s_spots[] = {
    /* M029 -> M030. The transition itself fades out of view. */
    {29, 1, SECRET_ENTRANCE, {1055, -148, 3100, 0}, 540, 0, 0},
    /* Soho gun store. Capacity chest by the entrance, Tool by the display. */
    {95, 3, HIDDEN_ITEM, {1262, -30, -575, 0}, 340, 85, 0x8000u},
    {95, 3, HIDDEN_ITEM, {-407, -120, -793, 0}, 340, 85, 0x4000u},
    /* Soho pharmacy. PE Defense boost hidden on the aisle shelf. */
    {97, 3, HIDDEN_ITEM, {790, -67, 100, 0}, 290, 25, 0x01000000u},
    {.room = -1},
};
