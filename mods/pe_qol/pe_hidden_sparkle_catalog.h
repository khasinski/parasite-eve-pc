/* Audited USA field anchors in native world units. */
static int soho_capacity_available(void) {
    return (g_ScriptVariableBank[85] & 0x8000u) == 0;
}

static int soho_tool_available(void) {
    return (g_ScriptVariableBank[85] & 0x4000u) == 0;
}

static const SparkleSpot s_spots[] = {
    /* M029 -> M030. The transition itself fades out of view. */
    {29, 1, SECRET_ENTRANCE, {1055, -148, 3100, 0}, 540, NULL},
    /* Capacity chest by the entrance, and Tool at the central display. */
    {95, 3, HIDDEN_ITEM, {1262, -30, -575, 0}, 340, soho_capacity_available},
    {95, 3, HIDDEN_ITEM, {-407, -120, -793, 0}, 340, soho_tool_available},
    {.room = -1},
};
