/* Compare the mounted ranges with the USA executable, then exercise an actual
 * DropField controller across a room transition and back. */
static int original_room_archive(void)
{
    const char *path = getenv("PE_TEST_DISC");
    if (!path || !*path) return getenv("PE_REQUIRE_GAME_ASSETS") ? 1 : 77;
    PeDisc disc = {0};
    PeDiscFile exe, archive;
    if (!SDL_Init(SDL_INIT_EVENTS) || !pe_disc_open(&disc, path)) return 1;
    ResetGraph(0);
    CdRom_BindImage(&disc, NULL);
    if (Asset_OpenPeImage() || !pe_disc_find(&disc, "PE.IMG", &archive) ||
        !(pe_disc_find(&disc, "SLUS_006.62", &exe) || pe_disc_find(&disc, "SLUS_006.68", &exe))) return 1;

    for (int i = 0; i < SCENE_ROOM_COUNT; ++i) {
        u32 row[2];
        PeRoomExtents ranges;
        if (!pe_disc_read(&disc, &exe, 0x800 + 0x93378 - 0x10000 + i * sizeof(row),
                          row, sizeof(row))) return 1;
        unsigned scratch = row[1] & 255, textures = (row[1] >> 8) & 4095, room = row[1] >> 20;
        u32 first = archive.sector + row[0];
        if (PeImage_FindRoom(i, &ranges) != (room != 0)) return 1;
        if (room && (ranges.scratch.lba != first || ranges.scratch.sectors != scratch ||
            ranges.textures.lba != first + scratch || ranges.textures.sectors != textures ||
            ranges.room.lba != first + scratch + textures || ranges.room.sectors != room)) return 1;
    }

    Boot_InitGameState();
    D_8009CDC8 = 'm';
    fx_image_io = 1;
    u32 token = Text_ParseBase32Id((signed char *)"m0348i");
    if (Scene_LoadRoom(token)) return 1;
    FieldFxState script = {0};
    RoomDropFieldState effect = {0};
    RoomDropFieldEntity entity = {0};
    FieldActor actor = {0};
    RenderMatrix matrices[6] = {0};
    g_FieldFxScriptState = &script;
    entity.prefix.actor = &actor;
    actor.render_object.matrices = matrices;
    g_RoomDropFieldSpawnData[0](&entity, NULL, &effect);
    if (g_RoomDropFieldSpinSprite.code != 0x22 || effect.link != &actor) return 1;
    memset(g_RoomDropFieldRings, 0xa5, sizeof(g_RoomDropFieldRings));
    if (Scene_LoadRoom(Text_ParseBase32Id((signed char *)"m0010i")) || Scene_LoadRoom(token)) return 1;
    RoomFxSpritePacket *sprites[] = {
        &g_RoomDropFieldSpinSprite, &g_RoomDropFieldDoubleSprite, &g_RoomDropFieldModelSprite,
        &g_RoomDropFieldDropSprite, &g_RoomDropFieldQuadSprite, &g_RoomDropFieldMotionSprite,
        &g_RoomDropFieldParticleSprite
    };
    const u8 clear_sprite[sizeof(*sprites[0])] = {0};
    const u8 clear_rings[sizeof(g_RoomDropFieldRings)] = {0};
    for (unsigned i = 0; i < sizeof(sprites) / sizeof(*sprites); ++i)
        if (memcmp(sprites[i], clear_sprite, sizeof(clear_sprite))) return 1;
    if (g_RoomDropFieldModel || memcmp(g_RoomDropFieldRings, clear_rings, sizeof(clear_rings))) return 1;
    CdRom_BindImage(NULL, NULL);
    pe_disc_close(&disc);
    puts("450 room directory records and M348 -> M010 -> M348 DropField reset passed");
    return 0;
}
